"""TFLL and TFLM, the tuning filter's extended entries (issue #620, features/tuner/hooks_wrap.cpp), against the built
DLL in Unicorn.

TFLL runs in the song list menu builder 0x67A630 after the last stock filter label: [ebp-58h] = the menu, handed to
Rsxr_TnFilterAppend (a stand-in here) when the tuning names are on. TFLM runs in the per-song check 0x4ED5B0 with the
song's Tuning JSON in EDI: for a filter id of an extended entry (rsxrtn::kFilterBase and up, the state's +A8h) it asks
Rsxr_TnFilterMatch (JSON, the song's attributes, id), puts the answer in BL and continues at the JSON release
(resume + 61h); a stock id leaves the stock code alone.
"""

from __future__ import annotations

import pytest
from unicorn.x86_const import UC_X86_REG_EBX, UC_X86_REG_EDI

from game_requirements import requires_emu
from emu_harness import ALL_REGS, DATA, site_va
from midhook_oracle import FLAG_PATTERNS, Case, Helper, Machine, Spec
from midhook_stock import stock_differences

pytestmark = requires_emu

D = DATA + 0x2000  # scratch objects
ON = (0, 1)
FILTER_BASE = 100  # rsxrtn::kFilterBase
FILTER_COUNT = 7  # rsxrtn::FilterCount()
SELECTED_AT = 0xA8  # rsxrtn::kFilterSelectedAt
RELEASE = 0x61  # TFLM: 0x4ED67C - resume 0x4ED61B
EBX_IN = 0x55AA5500
STATE, SONG, ATTRS, JSON, MENU = D + 0x100, D + 0x200, D + 0x300, D + 0x400, D + 0x500


def dword(v: int) -> bytes:
    return (v & 0xFFFFFFFF).to_bytes(4, "little")


TFLL = Spec("TFLL", 9, helpers={"Rsxr_TnFilterAppend": Helper(1)}, flags="exact")
TFLM = Spec(
    "TFLM",
    9,
    helpers={"Rsxr_TnFilterMatch": Helper(3)},
    flags="exact",
    exits=("resume", ("resume", RELEASE)),
)
IDS = (0, 1, 8, FILTER_BASE - 1, FILTER_BASE, FILTER_BASE + FILTER_COUNT - 1, FILTER_BASE + FILTER_COUNT)


def tflm_case(on: int, fid: int, match: int) -> Case:
    return Case(
        f"on{on}-id{fid}-m{match}",
        regs={UC_X86_REG_EDI: JSON, UC_X86_REG_EBX: EBX_IN},
        ebp={8: STATE, 0xC: SONG},
        mem={STATE + SELECTED_AT: dword(fid), SONG: dword(ATTRS)},
        words={"g_rsxr_tn_on": on},
        rets={"Rsxr_TnFilterMatch": match},
    )


def ours(fid: int) -> bool:
    return FILTER_BASE <= fid < FILTER_BASE + FILTER_COUNT


@pytest.mark.parametrize("on", ON)
def test_tfll_hands_the_menu_over_when_names_are_on(on):
    case = Case(f"on{on}", ebp={-0x58: MENU}, words={"g_rsxr_tn_on": on})
    calls = Machine(TFLL).run("new", case, FLAG_PATTERNS[0], 0)["calls"]
    assert list(calls) == ([("Rsxr_TnFilterAppend", (MENU,), ())] if on else [])


@pytest.mark.parametrize("on", ON)
@pytest.mark.parametrize("fid", IDS)
@pytest.mark.parametrize("match", (0, 1))
def test_tflm_answers_only_for_extended_ids(on, fid, match):
    machine, case = Machine(TFLM), tflm_case(on, fid, match)
    out = machine.run("new", case, FLAG_PATTERNS[0], 0)
    resume = site_va("TFLM") + TFLM.length
    if on and ours(fid):
        assert list(out["calls"]) == [("Rsxr_TnFilterMatch", (JSON, ATTRS, fid), ())]
        assert out["eip"] == resume + RELEASE
        assert out["regs"][ALL_REGS.index(UC_X86_REG_EBX)] == EBX_IN | match  # the answer in BL
    else:
        assert list(out["calls"]) == []
        assert out["eip"] == resume
        assert not stock_differences(machine, case)
