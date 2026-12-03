"""TSUM and TFLT, the song list's tuning sort and tuning filter (issue #327, features/tuner/hooks_wrap.cpp), against the
game's original bytes (midhook_stock.py). These sites are new, so there is no frozen stub to compare with.

TSUM wraps the entry of 0x56D0B0 (Tuning JSON, int* sum, key string; cdecl). The body after the replayed prologue is a
stand-in (`mov eax,1234h; mov esp,ebp; pop ebp; ret`). The helpers are stubbed, so every case must look like the game,
and the recorded helper calls show what the callbacks asked for.

TFLT runs after the call at 0x4ED667 (the string0..5 compare; AL = 0 means the song matches). The callee is a stand-in
that returns a chosen EAX. An extended chart (Rsxr_TnSortKind != 0) turns a match into a mismatch (AL = 1) and keeps
the rest of EAX.
"""

from __future__ import annotations

import pytest

from game_requirements import requires_emu
from emu_harness import DATA, site_va
from midhook_oracle import FLAG_PATTERNS, Case, Helper, Machine, Spec
from midhook_stock import RET_AT, Ref, W, ruled, stock_tests

pytestmark = requires_emu

D = DATA + 0x2000  # scratch objects
ON = (0, 1, 2)  # g_rsxr_tn_on, a noncanonical value included
SEVEN = 0xFC01  # SortPack(kSortSeven, -4, 0)
SPECS: dict[str, tuple[Spec, list[Case]]] = {}

# ---- TSUM: the entry of the row sum and key writer -------------------------------------------------------------------
BODY = bytes.fromhex("B8 34 12 00 00 8B E5 5D C3")
SPECS["TSUM"] = (
    Spec(
        "TSUM",
        6,
        helpers={"Rsxr_TnSortKind": Helper(1), "Rsxr_TnSortPost": Helper(3)},
        flags="free",
        exits=(RET_AT,),
        patch=lambda m: {m.resume: BODY},
    ),
    [
        Case(
            f"on{on}-k{kind:x}",
            stack={0: RET_AT, 4: D + 0x300, 8: D + 0x400, 12: D + 0x500},
            words={"g_rsxr_tn_on": on},
            rets={"Rsxr_TnSortKind": kind},
        )
        for on in ON
        for kind in (0, SEVEN)
    ],
)


# ---- TFLT: after the filter's string0..5 compare ----------------------------------------------------------------------
def tflt_callee(al: int):
    def patch(machine) -> dict:
        return {machine.target: bytes.fromhex(f"B8 {al:02X} 56 34 12 C3")}  # mov eax,123456xxh; ret (flags untouched)

    return patch


TFLT_EAX = 0x12345600
SPECS["TFLT"] = (
    Spec(
        "TFLT",
        5,
        helpers={"Rsxr_TnSortKind": Helper(1)},
        flags="dead",
        exits=("resume",),
        patch=tflt_callee(0),
        call=True,
    ),
    [
        Case(
            f"on{on}-k{kind:x}",
            ebp={-4: D + 0x300},
            stack={0: site_va("TFLT") + 5, 4: D + 0x200},
            words={"g_rsxr_tn_on": on},
            rets={"Rsxr_TnSortKind": kind},
        )
        for on in ON
        for kind in (0, SEVEN)
    ],
)


def tflt_extended(case: Case) -> bool:
    return bool(case.words["g_rsxr_tn_on"] and case.rets["Rsxr_TnSortKind"])


REFS: dict[str, Ref] = {
    "TSUM": Ref(real=False),
    "TFLT": Ref(
        real=False,
        **ruled(
            lambda case: W("regs", regs={"eax": TFLT_EAX | 1}) if tflt_extended(case) else None,
            why="an extended chart never matches a stock six-string filter entry: AL = 1, the rest of EAX kept",
        ),
    ),
}
(
    test_hook_behaves_like_the_stock_bytes,
    test_hook_differs_from_the_stock_bytes_on_purpose,
    test_every_converted_site_has_a_stock_reference_or_a_reason,
) = stock_tests(SPECS, REFS, {})


# ---- the helper calls ---------------------------------------------------------------------------------------------
@pytest.mark.parametrize("index", range(len(SPECS["TSUM"][1])))
def test_tsum_classifies_before_and_moves_the_sum_after(index):
    spec, cases = SPECS["TSUM"]
    case = cases[index]
    machine = Machine(spec)
    calls = machine.run("new", case, FLAG_PATTERNS[0], 0)["calls"]
    on, kind = case.words["g_rsxr_tn_on"], case.rets["Rsxr_TnSortKind"]
    want = []
    if on:
        want.append(("Rsxr_TnSortKind", (D + 0x300,), ()))
        if kind:
            want.append(("Rsxr_TnSortPost", (kind, D + 0x400, D + 0x500), ()))
    assert list(calls) == want


@pytest.mark.parametrize("index", range(len(SPECS["TFLT"][1])))
def test_tflt_reads_the_song_tuning_from_the_frame(index):
    spec, cases = SPECS["TFLT"]
    case = cases[index]
    calls = Machine(spec).run("new", case, FLAG_PATTERNS[0], 0)["calls"]
    want = [("Rsxr_TnSortKind", (D + 0x300,), ())] if case.words["g_rsxr_tn_on"] else []
    assert list(calls) == want
