"""Stock references of hooks that were mid-hooks from the start, so that no frozen stub exists to compare them with: the
game's original bytes against the hooked path (midhook_stock.py). Where a hook only calls a C helper, the helper is
stubbed and its arguments are checked."""

from __future__ import annotations

import struct

import pefile
import pytest
from unicorn.x86_const import (
    UC_X86_REG_EAX,
    UC_X86_REG_EBX,
    UC_X86_REG_ECX,
    UC_X86_REG_EDI,
    UC_X86_REG_ESI,
)

from emu_common import DLL
from emu_harness import CODE, CS, DATA, site_va
from game_requirements import requires_emu
from midhook_oracle import FLAG_PATTERNS, Case, Helper, Machine, Spec, Sym
from midhook_stock import Ref, W, assert_want, ruled, stock_differences, stock_tests

pytestmark = requires_emu

D = DATA + 0x2000  # scratch objects
SPECS: dict[str, tuple[Spec, list[Case]]] = {}
REFS: dict[str, Ref] = {}


def register(ref: Ref, spec: Spec, cases: list[Case]):
    SPECS[spec.sid] = (spec, cases)
    REFS[spec.sid] = ref


def dword(value: int) -> bytes:
    return struct.pack("<I", value & 0xFFFFFFFF)


def number(case: Case, key: str) -> int:
    """The decimal value after `key` in a case id such as `s6-count8`."""
    return int(next(part.removeprefix(key) for part in case.id.split("-") if part.startswith(key)))


def ret(sid: str) -> int:
    return site_va(sid) + 5


def callee(code: str):
    """patch: the called game function is replaced with `code`."""
    return lambda machine: {machine.target: bytes.fromhex(code)}


# ---- FX1 0x55D7D2 / FX2 0x55DB5B: the ChordNotes fix-up of a level (EBP frame, song = [ebp+8]). No song of the emulator
# has an extension block, so both leave the stock result alone. -----------------------------------------------------------
register(
    Ref(),
    Spec("FX1", 7, exits=("resume",)),
    [Case(f"flag{flag}", ebp={8: D, -0x9A0: flag << 16}) for flag in (0, 1)],
)
register(
    Ref(),
    Spec("FX2", 6, exits=("resume", ("resume", -0x16))),
    [
        Case(
            f"record{record}",
            regs={UC_X86_REG_EBX: D, UC_X86_REG_ESI: D + 0x1000 + 0x948 * record},
            ebp={-0x9A8: D + 0x800, -0x9A4: D + 0x900},
            mem={D: bytes(0x200), D + 0xAC: dword(D + 0x1000), D + 0x800: dword(0x2), D + 0x914: dword(3)},
        )
        for record in (0, 1)
    ],
)

# ---- BA1-BA4: the accent pieces of a chord frame, after the call that made or turned one (highway = [ebp+0Ch]) --------
HIGHWAY, PIECE, COMPONENT = D + 0x100, D + 0x200, D + 0x300
register(
    Ref(real=False),
    Spec("BA1", 5, helpers={"RsxrChord_OnAccentPiece": Helper(2)}, patch=callee("8B 44 24 04 C3"), call=True),
    [
        Case(
            f"component{int(component > 0)}",
            ebp={0x0C: HIGHWAY},
            stack={0: ret("BA1"), 4: component},  # the stand-in returns its argument
            mem={COMPONENT + 0x74: dword(PIECE)},
        )
        for component in (0, COMPONENT)
    ],
)
for sid in ("BA2", "BA3", "BA4"):
    register(
        Ref(real=False),
        Spec(sid, 5, helpers={"RsxrChord_OnAccentPiece": Helper(2)}, patch=callee("31 C0 C3"), call=True),
        [Case("piece", ebp={0x0C: HIGHWAY}, stack={0: ret(sid), 4: PIECE, 8: D + 0x400})],
    )

# ---- PSS1 0x59C636: the seats of pegs 7/8 (PegSet = [ebp+8]) ---------------------------------------------------------
register(
    Ref(real=False),
    Spec("PSS1", 6, pushed=4, helpers={"Rsxr_PegSetPlace": Helper(1)}),
    [Case("pegset", ebp={8: D})],
)

# ---- PSN3 0x5B09D2: the named-colour dispatch of the tuner's peg loop (`ret 4`), skipped for a NULL slot --------------
CALLED = D + 0x700
register(
    Ref(
        **ruled(
            lambda c: W("mem", "writes", at={"mem0": (0, dword(0))}) if c.id == "null" else None,
            "a peg without a locator has no slot: the call, which would read it, is skipped",
        )
    ),
    # mov dword [CALLED],1; ret 4
    Spec("PSN3", 5, patch=callee("C7 05" + CALLED.to_bytes(4, "little").hex() + "01 00 00 00 C2 04 00"), call=True),
    [
        Case(name, stack={0: ret("PSN3"), 4: slot}, mem={CALLED: dword(0)})
        for name, slot in (("slot", D + 0x300), ("null", 0))
    ],
)

# ---- PBH 0x7E3F7D: the bend read of a note (AL = read ok). Only the low B (string 4) of an extended bass is held. ----
NOTE = D + 0x500
register(
    Ref(),
    Spec("PBH", 5, patch=callee("B8 00 56 34 12 0A 44 24 08 C3"), call=True),  # mov eax,12345600h; or al,[esp+8]; ret
    [
        Case(
            f"channel{channel}-s{string}-ok{ok}",
            ebp={-0x7C: channel, -0x78: NOTE, -0x44: 0x3F800000, -0x5C: 0x41200000},
            stack={0: ret("PBH"), 4: channel, 8: ok},
            mem={NOTE: bytes(0x10) + bytes([string]) + bytes(7)},
        )
        for channel in (0, 1, 2)
        for string in (0, 4, 5)
        for ok in (0, 1)
    ],
)

# ---- TF2 0x5B297F: the tuner camera's place along the neck, [ebp-24h] (ESI = the tuner component) ---------------------
GUITAR_OFFSET = 0x2C
PAN = 6.0


def pans(c: Case) -> bool:
    extra = number(c, "count") in ((5, 6) if number(c, "kind") == 2 else (7, 8))
    return extra and not number(c, "lefty") and not c.id.endswith("noguitar")


def tf2(kind: int, count: int, lefty: int, guitar: bool = True) -> Case:
    return Case(
        f"kind{kind}-count{count}-lefty{lefty}" + ("" if guitar else "-noguitar"),
        regs={UC_X86_REG_EAX: 0, UC_X86_REG_ESI: D},
        ebp={-0x24: struct.unpack("<I", struct.pack("<f", 10.0))[0]},
        mem={
            D: bytes(0x40),
            D + GUITAR_OFFSET: dword(D + 0x100 if guitar else 0),
            D + 0x100: bytes(0x24) + dword(D + 0x200),
            D + 0x200: bytes([kind]) + bytes(8) + bytes([lefty, 0, count]) + bytes(4),
        },
    )


register(
    Ref(
        **ruled(
            lambda c: W("ebp_area", at={"ebp_area": (0xDC, struct.pack("<f", 10.0 - PAN))}) if pans(c) else None,
            "a right-handed guitar or bass with extra strings: the camera moves towards the tip of the longer headstock",
        )
    ),
    Spec("TF2", 6),
    [tf2(k, n, lefty) for k, counts in ((1, (6, 7, 8)), (2, (4, 5, 6))) for n in counts for lefty in (0, 1)]
    + [tf2(1, 8, 0, guitar=False)],
)

# ---- GT 0x5B2AD5: the base note of string EAX for the tuner's tolerance ----------------------------------------------
register(
    Ref(
        **ruled(
            lambda c: W("regs", regs={"eax": {6: 35, 7: 30}[number(c, "s")]}) if number(c, "s") >= 6 else None,
            "strings 6 and 7 get their own open notes B1 and F#1 (stock reads past its six entries)",
        )
    ),
    Spec("GT", 7),
    [Case(f"s{s}", regs={UC_X86_REG_EAX: s}) for s in range(8)],
)

# ---- TE1 0x5B6EB3 / TE2 0x5B69F6: "tuner needed", one string of the six ([ebp-20h]); without extra keys as stock ------
register(
    Ref(),
    Spec("TE1", 5, exits=("resume", "target")),
    [
        Case(
            f"index{index}-{'equal' if equal else 'differs'}",
            regs={UC_X86_REG_EAX: 3, UC_X86_REG_EBX: 0, UC_X86_REG_EDI: 0},
            ebp={-0x28: 3 if equal else 4, -0x20: index},
        )
        for index in (0, 4, 5)
        for equal in (True, False)
    ],
)
register(
    Ref(
        **ruled(
            lambda c: W("regs", regs={"eax": number(c, "index")}) if c.id.endswith("differs") else None,
            "the hook loads [ebp-20h] at both exits; the stock exit for a difference sets EAX before it reads it",
        )
    ),
    Spec("TE2", 7, exits=("resume", "target")),
    [
        Case(
            f"index{index}-{'equal' if equal else 'differs'}",
            regs={UC_X86_REG_EAX: 3, UC_X86_REG_EDI: 3 if equal else 4, UC_X86_REG_EBX: 0},
            ebp={0x0C: 0, -0x20: index},
        )
        for index in (0, 4, 5)
        for equal in (True, False)
    ],
)

# ---- LN1 0x55FA91: `lea edx,[esi+esi*8]; add eax,edi` before `cmp [eax+edx*8+4],cl` (EAX = string, ESI = template id)
TEMPLATES, T8 = D + 0x1000, D + 0x2000
T8_SIZE, T8_FRETS = 0x80, 0x48


def linked(c: Case):
    string, template = number(c, "s"), number(c, "id")
    if string < 6:
        return None
    # the address the game reads next, EAX + EDX * 8 + 4, is the fret in the T8 record
    return W("regs", regs={"eax": T8 + template * T8_SIZE + T8_FRETS + string - 4 - template * 72})


register(
    Ref(**ruled(linked, "strings 6/7 compare the fret of the T8 record; stock reads the template's fingers")),
    Spec("LN1", 5),
    [
        Case(
            f"s{s}-id{template}",
            regs={UC_X86_REG_EAX: s, UC_X86_REG_ESI: template, UC_X86_REG_EDI: TEMPLATES},
            mem={Sym("g_rsxr_ns"): struct.pack("<8I", TEMPLATES, 4, T8, 0, 0, 0, 0, 0)},
        )
        for s in range(8)
        for template in (0, 3)
    ],
)

# ---- LC1 0x55C151: `cmp byte [ebp-9],0; jne` after the six linkNext columns; without an extension block as stock ------
register(
    Ref(),
    Spec("LC1", 6, exits=("resume", ("resume", 0x19))),
    [Case(f"linked{linked}", ebp={-0x0C: linked << 24, -0x2C: D}) for linked in (0, 1, 0xFF)],
)

(
    test_hook_behaves_like_the_stock_bytes,
    test_hook_differs_from_the_stock_bytes_on_purpose,
    test_every_converted_site_has_a_stock_reference_or_a_reason,
) = stock_tests(SPECS, REFS, {})


@pytest.mark.parametrize(
    "sid,case_id,want",
    [
        ("BA1", "component0", []),
        ("BA1", "component1", [("RsxrChord_OnAccentPiece", (PIECE, HIGHWAY))]),
        *((sid, "piece", [("RsxrChord_OnAccentPiece", (PIECE, HIGHWAY))]) for sid in ("BA2", "BA3", "BA4")),
        ("PSS1", "pegset", [("Rsxr_PegSetPlace", (D,))]),
    ],
)
def test_helper_calls(sid, case_id, want):
    spec, cases = SPECS[sid]
    state = Machine(spec).run("new", next(c for c in cases if c.id == case_id), FLAG_PATTERNS[0], 0)
    assert [(name, args) for name, args, _ in state["calls"]] == want


# ---- COAT 0x64637C / COAS 0x6474DF: the co-op arrangement list (features/arrangements/coop.cpp) ----------------------
PAGE, RECORDS, RECORD_SIZE = D, D + 0x800, 0xFC
PAGE_VTABLE = 0x11B4DD0
FOCUS_STEPS = (PAGE_VTABLE + 0xDC, PAGE_VTABLE + 0xE0)
WIN32 = {  # stand-ins of the calls that replace the page's vtable entries
    # mov eax,[esp+8]; mov dword [eax+10h],MEM_COMMIT; mov dword [eax+14h],PAGE_READWRITE; mov eax,1Ch; ret 0Ch
    b"VirtualQuery": "8B 44 24 08 C7 40 10 00 10 00 00 C7 40 14 04 00 00 00 B8 1C 00 00 00 C2 0C 00",
    # mov eax,[esp+10h]; mov dword [eax],PAGE_READWRITE; mov eax,1; ret 10h
    b"VirtualProtect": "8B 44 24 10 C7 00 04 00 00 00 B8 01 00 00 00 C2 10 00",
    b"InitOnceExecuteOnce": "B8 01 00 00 00 C2 10 00",  # mov eax,1; ret 10h
    b"FlushInstructionCache": "B8 01 00 00 00 C2 0C 00",  # mov eax,1; ret 0Ch
    b"GetCurrentProcess": "83 C8 FF C3",  # or eax,-1; ret
}


def co_op_page(count: int, selected: int = 0) -> dict:
    vector = struct.pack("<4I", RECORDS, RECORDS + RECORD_SIZE * count, 0, selected)
    return {PAGE + 0x370: vector}


def win32(machine) -> dict:
    """Memory with the WIN32 stand-ins and the DLL's import slots pointing at them."""
    out = {}
    imports = [i for d in pefile.PE(str(DLL)).DIRECTORY_ENTRY_IMPORT for i in d.imports]
    for n, (name, code) in enumerate(WIN32.items()):
        out[CODE + 0x7100 + 0x40 * n] = bytes.fromhex(code)
        out |= {i.address: dword(CODE + 0x7100 + 0x40 * n) for i in imports if i.name == name}
    assert len(out) == 2 * len(WIN32), "an import of the DLL is gone"
    return out


@pytest.mark.parametrize(
    "count,selected,index,row",
    [
        (8, 7, 0, None),  # the list fits
        (12, 0, 0, 0),
        (12, 7, 0, 0),
        (12, 8, 0, 100),  # the window starts at record 1, so record 0 is below the panel
        (12, 11, 0, 100),
        (12, 11, 5, None),  # no window yet: record 0 of the page sets it
    ],
)
def test_coat_moves_records_outside_the_window_below_the_panel(count, selected, index, row):
    """ST0 is the entry's row. Nothing but ST0 and the page class's vtable differs from the stock bytes."""
    case = Case("page", stack={0x18: PAGE, 0x38: index, 0x3C: 1}, mem=co_op_page(count, selected))
    machine = Machine(Spec("COAT", 6, patch=win32), real_helpers=True)
    differences = stock_differences(machine, case)
    stock, new = differences.pop("writes")
    assert stock == () and {a & ~3 for a, _ in new} == {PAGE_VTABLE, *FOCUS_STEPS}
    if row is None:
        assert not differences
        return
    assert set(differences) == {"fpu"}
    before, after = differences["fpu"]
    assert before[1:4] == after[1:4] and long_double(after[0]) == row  # the tag word differs for a zero


def long_double(register: tuple[int, int]) -> float:
    """The value of an x87 register (positive numbers only)."""
    mantissa, exponent = register
    return mantissa * 2.0 ** (exponent - 16383 - 63) if mantissa else 0.0


def log_function(machine, callback: str, text: bytes) -> int:
    """RsxrLog, which the DLL does not export: what `callback` calls after pushing the address of `text`."""
    start = machine.emu.exports[callback]
    pushed = False
    for insn in CS.disasm(machine.emu.read(start, 0x400), start):
        value = int(insn.op_str, 16) if insn.op_str.startswith("0x") else 0
        if insn.mnemonic == "push" and value > start & 0xFF000000:
            pushed = pushed or machine.emu.read(value, len(text)) == text
        elif insn.mnemonic == "call" and pushed:
            return value
    raise AssertionError(f"{callback} does not log {text!r}")


@pytest.mark.parametrize(
    "focus,want", [(b"arrangement5", 5), (b"arrangement2", 2), (b"arrangement12", 2), (b"cancel", 2), (b"", 2)]
)
def test_coas_selects_the_focused_record(focus, want):
    """The select handler stores record ECX (2, from the list position) of 12, or the one the focused entry names."""
    text = PAGE + 0x1FC
    string = focus.ljust(16, b"\0") + struct.pack("<2I", text + len(focus), text + 0x10)
    case = Case("page", regs={UC_X86_REG_EBX: PAGE, UC_X86_REG_ECX: 2}, mem={**co_op_page(12), text: string})
    machine = Machine(
        Spec("COAS", 6, patch=lambda m: {log_function(m, "Rsxr_Mid_COAS", b"arrangements: co-op select"): b"\xc3"}),
        real_helpers=True,
    )
    differences = stock_differences(machine, case)
    if want == 2:
        assert not differences
        return
    rule = W("mem", "writes", at={"mem0": (0x0C, dword(want))})
    assert_want(differences, rule, machine)
