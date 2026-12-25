"""TL1: Rnd_NoteTail_CreateMesh stores each tail's draw layer, (string + 14h) * 2, into its layer property (+20h).

The noteway view draws the highest layer first, so a lower layer is in front. Stock strings keep their layer; strings
6/7 get the layers one and two steps below the low E's, so their tails draw in front of it. The test runs the
compute-and-store sequence 0x5325C6-0x5325D8 on the stock and the patched image. An extended bass (5 or 6 strings,
g_rsxr_tail_bass = 1) has its low B in slot 4, outside the low E, so it gets the 7th string's layer; its high C (slot 5)
sits past the G and keeps the stock layer.
"""

from __future__ import annotations

import struct

import pytest
from unicorn.x86_const import UC_X86_REG_EAX, UC_X86_REG_EBX, UC_X86_REG_ESI

from emu_harness import DATA, EXT_REGS, Emu, site_va
from game_requirements import requires_emu

pytestmark = requires_emu

START = 0x5325C6  # movzx ecx, byte [ebx+29h]
END = 0x5325D8  # after `mov [eax+20h],cx`
SITE = 0x5325D1

INFO = DATA + 0x52000  # note info, +29h string
PROP = DATA + 0x52100  # layer property, +20h u16 layer
PROP_SIZE, GUARD = 0x28, 0x80  # the bytes checked before and after it
TAIL_STRING, LAYER = 0x29, 0x20
TAIL_BASE, TAIL_STEP = 0x14, 2
STOCK_STRINGS = range(6)
LOW_E, STRING7, STRING8 = 0, 6, 7
BASS_STOCK = range(4)  # E A D G
BASS_LOW_B, BASS_HIGH_C = 4, 5


def set_bass(emu: Emu, on: bool) -> None:
    emu.uc.mem_write(emu.exports["g_rsxr_tail_bass"], struct.pack("<I", int(on)))


def layer(emu: Emu, s: int, bass: bool = False) -> int:
    set_bass(emu, bass)
    info = bytearray(0x40)
    info[TAIL_STRING] = s
    emu.uc.mem_write(INFO, bytes(info))
    emu.uc.mem_write(PROP - GUARD, b"\xaa" * (2 * GUARD + PROP_SIZE))
    emu.run(START, END, {**EXT_REGS, UC_X86_REG_EBX: INFO, UC_X86_REG_EAX: PROP})
    assert emu.uc.reg_read(UC_X86_REG_ESI) == PROP
    around = emu.read(PROP - GUARD, 2 * GUARD + PROP_SIZE)
    at = GUARD + LAYER
    assert around[:at] + around[at + 2 :] == b"\xaa" * (len(around) - 2), "a write outside the layer"
    return struct.unpack("<H", around[at : at + 2])[0]


def test_tl1_site_is_before_the_layer_store():
    assert site_va("TL1") == SITE


@pytest.mark.parametrize("s", STOCK_STRINGS)
def test_tl1_leaves_stock_layers(emus, s):
    stock_e, patched_e = emus
    assert layer(patched_e, s) == layer(stock_e, s) == (s + TAIL_BASE) * TAIL_STEP


def test_tl1_stock_layers_were_behind_the_low_e(emus):
    """The bug: stock gives strings 6/7 layers above every stock string, so they draw behind the low E."""
    stock_e, _ = emus
    assert layer(stock_e, STRING7) > layer(stock_e, LOW_E)


def test_tl1_extra_strings_draw_in_front_of_the_low_e(emus):
    _, patched_e = emus
    low_e = layer(patched_e, LOW_E)
    assert layer(patched_e, STRING7) == low_e - TAIL_STEP
    assert layer(patched_e, STRING8) == low_e - 2 * TAIL_STEP


@pytest.mark.parametrize("bass", [False, True])
@pytest.mark.parametrize("s", BASS_STOCK)
def test_tl1_leaves_stock_bass_layers(emus, s, bass):
    """A stock 4-string bass (layout off) and the stock strings of an extended bass keep the game's layers."""
    stock_e, patched_e = emus
    assert layer(patched_e, s, bass) == layer(stock_e, s) == (s + TAIL_BASE) * TAIL_STEP


def test_tl1_guitar_slots_4_5_keep_stock_layers(emus):
    stock_e, patched_e = emus
    for s in (BASS_LOW_B, BASS_HIGH_C):
        assert layer(patched_e, s) == layer(stock_e, s)


def test_tl1_bass5_low_b_draws_in_front_of_the_low_e(emus):
    stock_e, patched_e = emus
    assert layer(stock_e, BASS_LOW_B) > layer(stock_e, LOW_E)  # the bug: stock puts it behind every bass string
    assert layer(patched_e, BASS_LOW_B, True) == layer(patched_e, LOW_E, True) - TAIL_STEP
    assert layer(patched_e, BASS_LOW_B, True) == layer(patched_e, STRING7)


def test_tl1_bass6_layers_follow_the_highway(emus):
    """B E A D G C, thickest first: each string nearer the outside (the low B) draws in front."""
    stock_e, patched_e = emus
    order = [BASS_LOW_B, *BASS_STOCK, BASS_HIGH_C]
    layers = [layer(patched_e, s, True) for s in order]
    assert layers == sorted(layers) and len(set(layers)) == len(layers)
    assert layer(patched_e, BASS_HIGH_C, True) == layer(stock_e, BASS_HIGH_C)
