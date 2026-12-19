"""SB1-SB4, the four unchecked readers of the game's subharmonic table 0x119A398 (issue #640,
features/nslot/hooks_subharm.cpp), against the built DLL in Unicorn.

Each site is the `lea` pair that makes a register the address of row note - 22 of the game's table. With the mod's
table built (g_rsxr_subharm_base set), the hook makes it row `note` of the mod's table instead and continues after the
pair; every other register and the flags stay as the stock pair leaves them. Before the table is built, or for an
index outside 0-127, the hook replays the stock pair. Reads of a row outside the game's 22-93 are counted.
"""

from __future__ import annotations

import pytest
from unicorn.x86_const import UC_X86_REG_EAX, UC_X86_REG_ECX, UC_X86_REG_EDX, UC_X86_REG_ESI

from emu_harness import ALL_REGS, DATA
from game_requirements import requires_emu
from midhook_oracle import FLAG_PATTERNS, Case, Machine, Spec

pytestmark = requires_emu

LENGTH = 11  # the two `lea` instructions
ROW_BYTES = 6 * 4  # rsxrsubharm::kRowBytes
ROWS = 128  # rsxrsubharm::kRows
STOCK_FIRST, STOCK_LAST = 22, 93  # the game's rows
BASE = DATA + 0x800  # a stand-in for the mod's table (only its address is used)
# site -> (index register, row register)
SITES = {
    "SB1": (UC_X86_REG_EAX, UC_X86_REG_EDX),
    "SB2": (UC_X86_REG_ESI, UC_X86_REG_EDX),
    "SB3": (UC_X86_REG_ECX, UC_X86_REG_ECX),
    "SB4": (UC_X86_REG_ECX, UC_X86_REG_ECX),
}
NOTES = (19, 20, 21, 22, 93, 100)
MACHINES: dict[str, Machine] = {}


def machine(sid: str) -> Machine:
    if sid not in MACHINES:
        MACHINES[sid] = Machine(Spec(sid, LENGTH))
    return MACHINES[sid]


def run(sid: str, which: str, note: int, base: int) -> dict:
    index, _ = SITES[sid]
    case = Case(
        f"{sid}-{note}",
        regs={index: note & 0xFFFFFFFF},
        words={"g_rsxr_subharm_base": base, "g_rsxr_subharm_outside": 0},
    )
    return machine(sid).run(which, case, FLAG_PATTERNS[0], 0)


def outside_count(sid: str) -> int:
    m = machine(sid)
    return int.from_bytes(m.emu.read(m.emu.exports["g_rsxr_subharm_outside"], 4), "little")


@pytest.mark.parametrize("sid", sorted(SITES))
@pytest.mark.parametrize("note", NOTES)
def test_the_row_register_points_at_the_mods_row(sid, note):
    _, row = SITES[sid]
    new = run(sid, "new", note, BASE)
    outside = outside_count(sid)  # before the stock run resets the word
    stock = run(sid, "stock", note, BASE)
    at = ALL_REGS.index(row)
    assert new["regs"][at] == BASE + note * ROW_BYTES
    assert [v for i, v in enumerate(new["regs"]) if i != at] == [v for i, v in enumerate(stock["regs"]) if i != at]
    assert new["flags"] == stock["flags"]
    assert new["eip"] == stock["eip"]
    assert outside == int(not STOCK_FIRST <= note <= STOCK_LAST)


@pytest.mark.parametrize("sid", sorted(SITES))
@pytest.mark.parametrize(("note", "base"), ((40, 0), (19, 0), (ROWS, BASE), (-1, BASE)))
def test_no_table_or_an_index_outside_replays_the_stock_pair(sid, note, base):
    new = run(sid, "new", note, base)
    outside = outside_count(sid)
    stock = run(sid, "stock", note, base)
    assert (new["regs"], new["flags"], new["eip"]) == (stock["regs"], stock["flags"], stock["eip"])
    assert outside == 0
