"""Old-vs-new equivalence and stock references of the sites converted with the sse mid-hook mode and the FCOMP m32
relocation (stubs frozen at 7f80b7b, tools/tests/fixtures/midhook_7f80b7b.json; R2's logger Rsxr_DiagNoteHead was not
exported there, freeze_stubs.py --map/--local named it):
- R2 (note head lane z): sse mode, now only the D1 probe of [debug] diagnostics. The old stub extrapolated string 6's
  lane; with the native FretGrid the stock read of string 6's cell is right, so the string-6 cases are not compared
  with the frozen stub (frozen=False), only with the stock bytes. The runs end after the game's next `fstp dword`
  (0x79E730), so the float the game keeps is compared.
- W (wrong-instrument threshold): full mode, the replayed `fcomp [34.0]` on a remapped ST0 (Context::CompareSt0).
- R1 (PUBGP, Rnd_FretGrid_GetCellPos replaced whole): sse mode, RsxrPublish_GridPos and `ret 0Ch` (RsxrMid::Ret).
What is compared: midhook_oracle.py and midhook_stock.py.
"""

from __future__ import annotations

import struct

import pytest
from unicorn.x86_const import UC_X86_REG_EAX, UC_X86_REG_EBX, UC_X86_REG_ECX, UC_X86_REG_EDX

from emu_harness import DATA, DLL, HAVE_DIAG, SNAPSHOT
from game_requirements import requires_emu
from midhook_oracle import Case, Helper, Spec, oracle_tests
from midhook_stock import RET_AT, Ref, stock_tests

pytestmark = requires_emu

D = DATA + 0x2000  # scratch objects
ROW = D + 0x100  # a lane cell row: string s's cell at ROW + s * 4Ch
CELL = 0x4C
SPECS: dict[str, tuple[Spec, list[Case]]] = {}
EBP_AREA = 0x100  # EBP - 0x100 is the first byte of the oracle's compared EBP area


def register(spec: Spec, cases: list[Case]):
    SPECS[spec.sid] = (spec, cases)


# (string 0, string 1) coordinates: exact, inexact (the x87 precision flag), overflow to infinity, signed zeros. No
# denormals: an x87 load of one raises DE, which the "sticky" contract does not cover (lane coordinates never are).
LANES = ((1.5, 0.75), (0.1, 0.7), (-3.3, 1e-3), (3e38, -3e38), (-0.0, 0.0), (1e30, 3e30))


def lane_row(at: int, cell0: float, cell1: float) -> bytes:
    """A row with string 0 / 1 coordinates at `at` / `at + 4Ch` and distinct stock values for strings 2-7."""
    raw = bytearray(bytes((i * 29 + 5) & 255 for i in range(0x300)))
    for s in range(8):
        struct.pack_into("<f", raw, at + s * CELL, (cell0, cell1)[s] if s < 2 else 100.0 + s)
    return bytes(raw)


def lane(case: Case) -> tuple[float, float]:
    return LANES[int(case.id.split("-v")[1].split("-")[0])]


# ---- R2: `add edx,[ebp+1Ch]; fld dword [ebx+edx+44h]`, EBX = string * 4Ch; D1 logger with [debug] diagnostics -------
def r2_case(string: int, v: int, diag: int, carry: bool) -> Case:
    edx = 0x80000000 if carry else 8  # the `add` wraps (CF, OF) or not
    return Case(
        f"s{string}-v{v}-d{diag:x}-c{int(carry)}",
        regs={UC_X86_REG_EBX: string * CELL, UC_X86_REG_EDX: edx},
        mem={ROW: lane_row(0x44, *LANES[v])},
        ebp={0x1C: (ROW - edx) & 0xFFFFFFFF, 0x10: 0xAB01, 0x14: 0xCD00 | string, 0x18: 0xEF07, -0x30: 0xC09FAE14},
        words={"g_rsxr_diag": diag} if HAVE_DIAG else {},
        frozen=string != 6,  # the old stub extrapolated string 6; the hook now replays the stock read
    )


register(
    Spec(
        "R2",
        7,
        helpers={"Rsxr_DiagNoteHead": Helper(7, deref=((3, 0x94),))} if HAVE_DIAG else {},
        exits=(("resume", 6),),  # after `mov ebx,[ebp-10h]; fstp dword [ebp-24h]`
        fsw="sticky",
    ),
    [
        r2_case(s, v, d, c)
        for s in (0, 1, 5, 6, 7)
        for v in range(len(LANES))
        for d in ((0, 1, 0x80000000) if HAVE_DIAG else (0,))
        for c in (False, True)
        if c or v < 2
    ],
)

# ---- W: `fcomp dword [1224C6Ch]` (34.0), ST0 = the mean, ESI = session; the session's threshold with lowrange -------
MEAN = D + 0x40
K34 = 0x8800000000000000  # 34.0: mantissa, exponent 4004h
MEANS = {  # name -> (mantissa, sign | exponent) of the 80-bit mean
    "29": (0xE800000000000000, 0x4003),
    "33": (0x8400000000000000, 0x4004),
    "34": (K34, 0x4004),
    "34+ulp": (K34 + 1, 0x4004),  # rounds to 34.0 as a double: the remap must compare exactly
    "34-ulp": (K34 - 1, 0x4004),
    "35.5": (0x8E00000000000000, 0x4004),
    "nan": (0xC000000000000000, 0x7FFF),
    "-inf": (0x8000000000000000, 0xFFFF),
}
THRESHOLDS = {"34": 0x42080000, "30": 0x41F00000, "35.5": 0x420E0000}
SWITCHES = ((1, 1), (0, 1), (1, 0), (2, 0x80000000))  # (lowrange, tuner_any)


def w_case(mean: str, thr: str, switches: tuple[int, int]) -> Case:
    return Case(
        f"m{mean}-t{thr}-l{switches[0]:x}-a{switches[1]:x}",
        regs={UC_X86_REG_EAX: 0x1111},
        mem={MEAN: struct.pack("<QH", *MEANS[mean])},
        words={"g_rsxr_lowrange": switches[0], "g_rsxr_tuner_any": switches[1], "g_rsxr_wrong_thr": THRESHOLDS[thr]},
        x87=bytes.fromhex("DB 2D") + struct.pack("<I", MEAN),  # fld tbyte [MEAN]
    )


register(
    # the old stub's flags are its `cmp` / helper leftovers; `test ah,41h` at the resume rewrites them
    Spec(
        "W",
        6,
        helpers={"Rsxr_WrongThreshold": Helper(1)},
        flags="dead",
        words={"g_rsxr_wrong_const": 0x1224C6C},  # X_WTHR, as Rsxr_Startup binds it
    ),
    [w_case(m, t, s) for m in MEANS for t in THRESHOLDS for s in SWITCHES if t == "34" or s == (1, 1)],
)

# ---- R1 (PUBGP): Rnd_FretGrid_GetCellPos entry (AL = fret, ECX = out, stack: grid, k, string; `ret 0Ch`) -----------
register(
    Spec(
        "R1",
        6,
        stub="Rsxr_Stub_PUBGP",
        helpers={"RsxrPublish_GridPos": Helper(5)},
        flags="dead",  # the old stub's `add esp,20`; a return (flags are not part of the convention)
        exits=(RET_AT,),
    ),
    [
        Case(
            f"r{r}-s{s}",
            regs={UC_X86_REG_EAX: 0x12345600 | 7, UC_X86_REG_ECX: D + 0x600, UC_X86_REG_EDX: 0xD0D0},
            stack={0: RET_AT, 4: D, 8: 2, 12: 0xABCDEF00 | s},
            rets={"RsxrPublish_GridPos": r},
        )
        for r in (0, 1)
        for s in (0, 6, 7)
    ],
)

ALWAYS_CALLS: set[str] = {"R1"}
(
    test_mid_hook_matches_frozen_stub,
    test_dead_flags_are_rewritten_before_any_read,
    test_every_registered_site_calls_its_helper_at_least_once,
) = oracle_tests(SPECS, ALWAYS_CALLS)


REFS: dict[str, Ref] = {
    # stubbed logger: the real one needs the log file (Win32 imports the emulator lacks); it observes only
    "R2": Ref(real=False),
    # Rsxr_WrongThreshold for real on the default state (no session registered): the stock threshold 34
    "W": Ref(),
}
NONE = {
    "R1": "PUBGP replaces the whole function with the native-cell lookup (test_publish_grid_emu.py checks its answers)",
}
# No site here differs from the stock bytes on purpose any more (R2's string-6 lane went with issue #315), so the
# "differs" test would have no cases and is not collected.
(
    test_hook_behaves_like_the_stock_bytes,
    _no_intended_differences,
    test_every_converted_site_has_a_stock_reference_or_a_reason,
) = stock_tests(SPECS, REFS, NONE)


def test_r2_lane_cases_reach_string_six_with_every_value_set():
    """The matrix is not vacuous: string 6 runs with every lane value set (inexact and overflowing ones included)."""
    sixes = {lane(c) for c in SPECS["R2"][1] if c.regs[UC_X86_REG_EBX] == 6 * CELL}
    assert sixes == set(LANES)
