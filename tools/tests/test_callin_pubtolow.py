"""PUBTOLow (features/publish/hooks_callin.cpp): in the PUBTO copy of the matcher's pitch tolerance 0x4E58E0, the call
that replaces `movsx ecx,word [esi+44h]; movsx eax,word [eax]` loads the tuning (ECX) and open MIDI (EAX) of the
lowest sounding string over the detector's count. A new call-in (no frozen helper): on six strings it must equal the
stock bytes run over the tails, and on seven and eight strings it must pick the lowest slot.
"""

from __future__ import annotations

import struct

import pytest
from unicorn.x86_const import UC_X86_REG_EAX, UC_X86_REG_ECX, UC_X86_REG_EIP, UC_X86_REG_ESI, UC_X86_REG_ESP

from callin_oracle import SITE_AT, build_callin
from emu_harness import DATA, STACK, Emu
from game_requirements import requires_emu

pytestmark = requires_emu

NAMES = {"PUBTOLow"}  # call-ins this module checks (test_midhook_callin2.test_every_callin_has_a_spec)
DET_OPEN8, DET_COUNT, MAT_TUNING8 = 0x13C8, 0x13D8, 0x58  # features/pitch/pitch.h
DET, MAT = DATA + 0x4000, DATA + 0x8000
LENGTH = 7


def run(open8: list[int], tuning8: list[int], count: int, code: bytes | None = None) -> tuple[int, int]:
    emu = Emu(False)
    uc = emu.uc
    if code is None:
        entry = build_callin(emu, "PUBTOLow")
        code = b"\xe8" + struct.pack("<i", entry - (SITE_AT + 5)) + b"\x90" * (LENGTH - 5)
    uc.mem_write(SITE_AT, code.ljust(16, b"\xcc"))
    uc.mem_write(DET + DET_OPEN8, struct.pack("<8h", *open8))
    uc.mem_write(DET + DET_COUNT, struct.pack("<I", count))
    uc.mem_write(MAT + MAT_TUNING8, struct.pack("<8h", *tuning8))
    uc.reg_write(UC_X86_REG_ESP, STACK + 0x80000)
    uc.reg_write(UC_X86_REG_EAX, DET + DET_OPEN8)
    uc.reg_write(UC_X86_REG_ESI, MAT)
    uc.reg_write(UC_X86_REG_ECX, 0x11111111)
    uc.emu_start(SITE_AT, SITE_AT + LENGTH, count=20000)
    assert uc.reg_read(UC_X86_REG_EIP) == SITE_AT + LENGTH
    return uc.reg_read(UC_X86_REG_ECX), uc.reg_read(UC_X86_REG_EAX)


def s32(v: int) -> int:
    return v & 0xFFFFFFFF


# the stock pair over the tails (the copy's own +58h operand): movsx ecx,word [esi+58h]; movsx eax,word [eax]
TAIL_STOCK = bytes.fromhex("0F BF 4E 58 0F BF 00")


@pytest.mark.parametrize("tuning", [[0] * 8, [-2] * 8, [-5, 0, 0, 0, 0, 0, 0, 0], [3, 2, 1, 0, -1, -2, 0, 0]])
def test_six_strings_equal_the_stock_loads(tuning):
    open8 = [40 + t for t in tuning[:1]] + [45, 50, 55, 59, 64, 0, 0]
    assert run(open8, tuning, 6) == run(open8, tuning, 6, TAIL_STOCK)


@pytest.mark.parametrize(
    "open8,tuning,count,slot",
    [
        ([40, 45, 50, 55, 59, 64, 35, 0], [0, 0, 0, 0, 0, 0, 0, 0], 7, 6),
        ([40, 45, 50, 55, 59, 64, 33, 0], [0, 0, 0, 0, 0, 0, -2, 0], 7, 6),
        ([38, 43, 48, 53, 57, 62, 33, 28], [-2, -2, -2, -2, -2, -2, -2, -2], 8, 7),
        ([38, 45, 50, 55, 59, 64, 40, 0], [-2, 0, 0, 0, 0, 0, 5, 0], 7, 0),  # a raised 7th string stays above
        ([40, 45, 50, 55, 59, 64, 35, 30], [0, 0, 0, 0, 0, 0, 0, -5], 6, 0),  # slots past the count are ignored
    ],
)
def test_extended_strings_take_the_lowest_slot(open8, tuning, count, slot):
    assert run(open8, tuning, count) == (s32(tuning[slot]), s32(open8[slot]))
