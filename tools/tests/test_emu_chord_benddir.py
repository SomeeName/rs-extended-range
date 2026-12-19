"""BD5: the chord sustain builder 0x7A7770 counts the bend directions of the chord's bent strings (issue #593).

The vote loop 0x7A7800-0x7A7840 stops at string 6 and reads the stock six-entry mask. BD5 runs after it and adds the
bent strings 6/7 (T8 frets[], C8 mask[]) with string 0's perStringMode, the rule of BD1-BD4. The test runs the whole
loop, from `xor edi,edi` to the store of the vote, on the stock and the patched image.
"""

from __future__ import annotations

import struct

import pytest
from unicorn.x86_const import UC_X86_REG_ECX, UC_X86_REG_EDI, UC_X86_REG_EDX, UC_X86_REG_ESI

from emu_harness import DATA, EXT_EBP, EXT_REGS, Emu, site_va
from game_requirements import requires_emu

pytestmark = requires_emu

LOOP_START = 0x7A77DE  # xor edi,edi; the caller's checks of ECX, ESI and the flags are behind
LOOP_END = 0x7A785C  # after `mov [ebp-1F0h],eax`, the vote
SITE = 0x7A7842

MEM = DATA + 0x50000
TEMPLATE = MEM  # T8 record
CHORD_NOTES = MEM + 0x100  # C8 record
GUITAR = MEM + 0x2000
INFO = MEM + 0x2100

# Stock template / ChordNotes and the N-slot supersets (features/nslot/nslot.h).
TPL_FRETS, T8_FRETS, T8_SLOTS, T8_SIZE = 0x04, 0x48, 0x78, 0x80
CN_MASK, C8_MASK, C8_SIZE = 0x00, 0x948, 0x15A8
STOCK_SLOTS = 6
MASK_BEND = 0x1000
NO_FRET = 0xFF
GUITAR_INFO, INFO_STRING_MODE = 0x24, 0x20
EBP_MODE0, EBP_GUITAR, EBP_VOTE = 0x1BC, 0x1C0, 0x1F0
PSM = [1, 1, 1, 0, 0, 0]  # perStringMode of the menu snapshot guitar (strings 0-2 rotated)


def write_chord(emu: Emu, slots: int, frets: dict[int, int], bent: set[int], mode0: int = PSM[0]):
    tpl = bytearray(T8_SIZE)
    cn = bytearray(C8_SIZE)
    for s in range(8):
        fret = frets.get(s, NO_FRET)
        tpl[T8_FRETS + s] = fret
        if s < STOCK_SLOTS:
            tpl[TPL_FRETS + s] = fret
        mask = MASK_BEND if s in bent else 0
        struct.pack_into("<I", cn, C8_MASK + 4 * s, mask)
        if s < STOCK_SLOTS:
            struct.pack_into("<I", cn, CN_MASK + 4 * s, mask)
    tpl[T8_SLOTS] = slots
    info = bytearray(0x40)
    for s, m in enumerate([mode0] + PSM[1:]):
        struct.pack_into("<I", info, INFO_STRING_MODE + 4 * s, m)
    emu.uc.mem_write(TEMPLATE, bytes(tpl))
    emu.uc.mem_write(CHORD_NOTES, bytes(cn))
    emu.uc.mem_write(INFO, bytes(info))
    emu.uc.mem_write(GUITAR + GUITAR_INFO, struct.pack("<I", INFO))
    emu.uc.mem_write(EXT_EBP - EBP_GUITAR, struct.pack("<I", GUITAR))
    emu.uc.mem_write(EXT_EBP - EBP_VOTE, struct.pack("<I", 0xDEAD))


def vote(emu: Emu, slots: int, frets: dict[int, int], bent: set[int], mode0: int = PSM[0]):
    """(mode-0 count, mode-1 count, vote) after the loop."""
    write_chord(emu, slots, frets, bent, mode0)
    regs = {**EXT_REGS, UC_X86_REG_ECX: CHORD_NOTES, UC_X86_REG_EDX: TEMPLATE, UC_X86_REG_ESI: 0x5151}
    emu.run(LOOP_START, LOOP_END, regs)
    count0 = struct.unpack("<I", emu.read(EXT_EBP - EBP_MODE0, 4))[0]
    count1 = emu.uc.reg_read(UC_X86_REG_EDI)
    return count0, count1, struct.unpack("<I", emu.read(EXT_EBP - EBP_VOTE, 4))[0]


def test_bd5_site_is_after_the_vote_loop():
    assert site_va("BD5") == SITE


# (slots, frets, bent strings): six-string chords, and strings 6/7 present but not bent or not in the chord
STOCK_CASES = [
    (6, {0: 3, 1: 5, 2: 5}, {0}),
    (6, {3: 7, 4: 8, 5: 7}, {4}),
    (6, {0: 3, 4: 5}, {0, 4}),
    (6, {0: 3, 1: 5, 2: 5}, set()),
    (7, {6: 3, 0: 5, 1: 5}, {1}),  # string 6 fretted, not bent
    (8, {0: 5, 1: 5}, {0, 6, 7}),  # strings 6/7 marked bent but not in the chord
    (6, {0: 3, 6: 3}, {6}),  # a stale slot 6 past a six-slot template
]


@pytest.mark.parametrize("slots,frets,bent", STOCK_CASES)
def test_bd5_leaves_six_string_votes_stock(emus, slots, frets, bent):
    stock_e, patched_e = emus
    assert vote(patched_e, slots, frets, bent) == vote(stock_e, slots, frets, bent)


@pytest.mark.parametrize(
    "slots,frets,bent,expected",
    [
        (7, {6: 3, 0: 5, 1: 5}, {6}, (0, 1, 1)),  # only the 7th string bends: the low E's direction
        (8, {7: 3, 6: 3}, {7}, (0, 1, 1)),  # only the 8th string bends
        (8, {7: 3, 6: 3, 4: 5}, {6, 7, 4}, (1, 2, 1)),  # two bass-side strings outvote one treble-side string
        (7, {6: 3, 3: 5}, {6, 3}, (1, 1, 0)),  # a tie, as stock with one string of each mode
    ],
)
def test_bd5_counts_strings_6_and_7(emus, slots, frets, bent, expected):
    _, patched_e = emus
    assert vote(patched_e, slots, frets, bent) == expected


def test_bd5_7th_string_bend_matches_a_low_e_bend(emus):
    """A chord bending only the 7th string votes like the same chord bending only the low E (stock)."""
    stock_e, patched_e = emus
    assert vote(patched_e, 7, {6: 3, 2: 5, 3: 5}, {6}) == vote(stock_e, 6, {0: 3, 2: 5, 3: 5}, {0})


def test_bd5_follows_string_0s_mode(emus):
    """With perStringMode[0] = 0 (the other rotation) the 7th string counts as mode 0."""
    _, patched_e = emus
    assert vote(patched_e, 7, {6: 3}, {6}, mode0=0) == (1, 0, 0)
