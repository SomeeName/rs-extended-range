"""GRM3 and GRM4 (0x541EE5, 0x541EDA) in Rnd_StringRenderer_Setup 0x541880, the atlas row of each string's glow and
dimming mesh, against the stock bytes.

The bass table 0x1199D8C has four rows and the guitar's 0x1199D9C follows it. The low B and the high C are strings 4 and
5, so the stock code reads guitar rows 0 and 1 for them. The hooks give them the rows of the E and the G.
"""

from __future__ import annotations

import struct

import pytest
from unicorn.x86_const import UC_X86_REG_EAX, UC_X86_REG_EBP, UC_X86_REG_EFLAGS, UC_X86_REG_ESP

from emu_common import sites
from emu_harness import DATA, STACK
from game_requirements import requires_emu

pytestmark = requires_emu

START, JOIN = 0x541ED5, 0x541EF2  # `cmp dword [eax],2` on the instrument kind .. both branches have loaded ST0
FRAME, ESP = STACK + 0x81000, STACK + 0x80000
GUITAR, BASS = 1, 2
BASS_ROWS = (0.0, 0.1, 0.2, 0.3)


def setup_emus(stock, patched):
    """The native string sites are off in the harness."""
    for site in sites():
        if site.id in ("GRM3", "GRM4"):
            patched.write_site(site)


def test_both_loads_are_hooked(emus):
    stock, patched = emus
    for sid, va in (("GRM3", 0x541EE5), ("GRM4", 0x541EDA)):
        assert patched.read(va, 1) == b"\xe9" and stock.read(va, 1) != b"\xe9", sid


def row(emu, kind: int, string: int) -> float:
    emu.read(DATA, 4)
    emu.uc.mem_write(DATA, struct.pack("<I", kind))
    emu.read(FRAME, 4)
    emu.uc.mem_write(FRAME + 0x10, struct.pack("<I", 4 * string))
    top = emu.fpu_top()
    emu.run(
        START,
        JOIN,
        {UC_X86_REG_EAX: DATA, UC_X86_REG_EBP: FRAME, UC_X86_REG_ESP: ESP, UC_X86_REG_EFLAGS: 0x202},
    )
    assert emu.uc.reg_read(UC_X86_REG_ESP) == ESP
    assert emu.fpu_top() == (top - 1) % 8
    return emu.st0()


@pytest.mark.parametrize("string", range(4))
def test_a_four_string_bass_keeps_its_rows(emus, string):
    stock, patched = emus
    assert row(stock, BASS, string) == pytest.approx(BASS_ROWS[string])
    assert row(patched, BASS, string) == row(stock, BASS, string)


@pytest.mark.parametrize("string", range(6))
def test_a_guitar_keeps_its_rows(emus, string):
    stock, patched = emus
    assert row(patched, GUITAR, string) == row(stock, GUITAR, string)


@pytest.mark.parametrize("string,neighbour", [(4, 0), (5, 3)], ids=["low B", "high C"])
def test_the_added_bass_strings_take_their_neighbours_rows(emus, string, neighbour):
    stock, patched = emus
    assert row(stock, BASS, string) == row(stock, GUITAR, string - 4)  # past the bass table
    assert row(patched, BASS, string) == row(stock, BASS, neighbour)
