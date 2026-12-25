"""Seventh-string line requests, per-guitar update, SNG string mask (N12/N13) and fret bar (F1) without a 7-string guitar."""

from __future__ import annotations

import struct

import pytest
from unicorn.x86_const import (
    UC_X86_REG_EAX,
    UC_X86_REG_EBX,
    UC_X86_REG_ECX,
    UC_X86_REG_EDI,
    UC_X86_REG_ESI,
    UC_X86_REG_ESP,
)

from emu_harness import (
    ALL_REGS,
    DATA,
    Emu,
    RET_MAGIC,
    EXT_ESP,
    EXT_MEM,
    EXT_REGS,
    run_ext_site,
    set_ext,
    site_target,
    site_va,
    stack,
)
from game_requirements import requires_emu

pytestmark = requires_emu


@pytest.mark.parametrize("count", [4, 6])
def test_n1_string_line_request_count(emus, ext_state, count):
    profile = bytearray(0x40)
    profile[0x38] = count
    stock, patched = run_ext_site(emus, "N1", {UC_X86_REG_EAX: EXT_MEM}, {EXT_MEM: bytes(profile)})
    assert stock[0][0] == count
    assert patched == stock  # without the publication ports the request count stays
    assert stock[3][:8] == stack(1, 0x0C0C)  # push ecx; push 1


@pytest.mark.parametrize("sid,reg,idx", [("N1", UC_X86_REG_EAX, 0), ("N21", UC_X86_REG_ECX, 2)])
@pytest.mark.parametrize("ports", [0, 1])
@pytest.mark.parametrize("count", [4, 6, 7, 8])
def test_n1_n21_request_capacity_with_publish_ports(emus, sid, reg, idx, ports, count):
    """native_publish ports: profile counts 6 and 7 ([neck] clite builds 7) request the 8-slot capacity
    (a pool of 7 left string slot 7 without an entity: detail 15, the guitar never finished loading)."""
    _, patched = emus
    addr = patched.exports["g_rsxr_publish_ports"]
    saved = patched.read(addr, 4)
    patched.uc.mem_write(addr, struct.pack("<I", ports))
    try:
        set_ext(patched, 1, 0)
        profile = bytearray(0x40)
        profile[0x38] = count
        regs = {reg: EXT_MEM} if sid == "N1" else {UC_X86_REG_ECX: EXT_MEM, UC_X86_REG_EAX: 0xA0A0}
        stock, out = run_ext_site(emus, sid, regs, {EXT_MEM: bytes(profile)})
        want = 8 if ports and count in (6, 7) else count
        assert stock[0][idx] == count and out[0][idx] == want
    finally:
        patched.uc.mem_write(addr, saved)


@pytest.mark.parametrize("next_ptr", [0, EXT_MEM + 0x600], ids=["je", "jne"])
@pytest.mark.parametrize("gs", [0, EXT_MEM + 0x180, EXT_MEM + 0x700], ids=["no-strings", "recorded", "unknown"])
def test_n5_update_without_a_7th_string_is_stock(emus, ext_state, gs, next_ptr):
    guitar = bytearray(0x40)
    struct.pack_into("<I", guitar, 0x0C, gs)
    struct.pack_into("<I", guitar, 0x18, next_ptr)
    stock, patched = run_ext_site(
        emus, "N5", {UC_X86_REG_EBX: EXT_MEM + 0x500}, {EXT_MEM + 0x500: bytes(guitar)}, flags=True
    )
    assert patched == stock
    assert stock[0][0] == next_ptr


# ---- 7th string highlight: N12/N13 (SNG string mask) ----


def run_mask_site(emu: Emu, sid: str, until: int, regs: dict[int, int]):
    emu.run(site_va(sid), until, {**EXT_REGS, UC_X86_REG_EAX: 0xA0A0, **regs})
    return emu.regs(*ALL_REGS), emu.fpu_top()


def run_at(emu: Emu, va: int, until: int, regs: dict[int, int]):
    emu.run(va, until, {**EXT_REGS, UC_X86_REG_EAX: 0xA0A0, **regs})
    return emu.regs(*ALL_REGS), emu.fpu_top()


@pytest.mark.parametrize("string", list(range(8)) + [0xFF])
def test_n12_string_mask_forward(emus, string):
    """0x55CC71 (`cmp cl,6; jae skip` in PostProcessNotes): the byte site N12 makes it `cmp cl,8` ([neck] string7_line
    on), so strings 6 and 7 (eight strings) also go on to the stock mask write (va + 5); others as stock."""
    stock, patched = emus
    va = site_va("N12") - 2  # the site is the compare's immediate
    skip = va + 5 + 0x1A  # the stock `jae` target
    regs = {UC_X86_REG_ECX: 0x1200 | string}
    a = run_at(stock, va, va + 5 if string < 6 else skip, regs)
    b = run_at(patched, va, va + 5 if string < 8 else skip, regs)
    assert a[0] == b[0]  # registers equal at the respective exit


SONG = DATA + 0xD000  # fake SNG song: sections vector at +0F4h/+0F8h
SECTIONS = DATA + 0xD200


def write_song(emu: Emu, masks: list[int], level: int):
    sec = bytearray(0x58 * len(masks))
    for i, m in enumerate(masks):
        sec[i * 0x58 + 0x34 + level] = m
    emu.uc.mem_write(SECTIONS, bytes(sec))
    song = bytearray(0x100)
    struct.pack_into("<II", song, 0xF4, SECTIONS, SECTIONS + len(sec))
    emu.uc.mem_write(SONG, bytes(song))


@pytest.mark.parametrize(
    "masks, filled",
    [
        ([0x01, 0x00, 0x05, 0x00], [0x01, 0x00, 0x05, 0x00]),  # stock song: no bit 6 or 7
        ([0x00, 0x00, 0x40, 0x00, 0x40], [0x00, 0x40, 0x40, 0x40, 0x40]),  # string 6 lit one section early
        ([0x40, 0x00, 0x00], [0x40, 0x00, 0x00]),
        ([0x00, 0x00, 0x80, 0x00, 0x80], [0x00, 0x80, 0x80, 0x80, 0x80]),  # string 7 (the 8th) the same way
        ([0x00, 0x40, 0x80], [0x40, 0xC0, 0x80]),  # each on its own
    ],
    ids=["stock", "two", "first", "eighth", "both"],
)
@pytest.mark.parametrize("string", [0, 3, 5, 6])
def test_n13_string_mask_backfill(emus, ext_state, masks, filled, string):
    """0x55CE3A (bound of the back-fill loop, CL already incremented): CL < 6 loops on (target); after
    string 5 (CL = 6) the stock continuation va + 9, and the patched DLL first back-fills bits 6 and
    7 for level EDI. Registers and FPU depth as stock."""
    stock, patched = emus
    va = site_va("N13")
    level = 3
    until = site_target("N13") if string < 6 else va + 9
    regs = {UC_X86_REG_ECX: 0x1300 | string, UC_X86_REG_ESI: SONG, UC_X86_REG_EDI: level}
    out = []
    for emu in emus:
        write_song(emu, masks, level)
        out.append(
            (
                run_mask_site(emu, "N13", until, regs),
                [emu.read(SECTIONS + i * 0x58 + 0x34 + level, 1)[0] for i in range(len(masks))],
            )
        )
    assert out[1][0] == out[0][0]
    assert out[0][1] == masks
    on = ext_state[0]
    assert out[1][1] == (filled if string == 6 and on else masks)


FRETS_MEM = DATA + 0x20000  # guitar / info / FretGrid for the F1 test (the grid is 0x72A0 bytes)


def set_frets(emu: Emu, on: int):
    emu.uc.mem_write(emu.exports["g_rsxr_frets_on"], struct.pack("<I", on))


@pytest.mark.parametrize(
    "on,built",
    [(1, 0), (1, 4), (1, 6), (1, 5), (1, 9), (0, 0), (0, 7), (0, 8)],
    ids=["count-unknown", "bass", "six", "five", "nine", "off", "off-7", "off-8"],
)
def test_f1_fret_bar_transforms_without_a_7_string_guitar_are_stock(emus, on, built):
    """No guitar was built with 7/8 strings (info +0Bh; every 6-string / bass guitar): F1
    runs the stock body of 0x58FB20 as a subroutine and Rsxr_FretsAfterApply returns at once. Zero fret bars
    (info +0Dh = 0) keep the stock body away from the game's entity setters; it still runs its prologue, the
    count check and the epilogue, so registers, stack and memory must match stock after the `ret`."""
    va = site_va("F1")
    guitar, info, grid = FRETS_MEM, FRETS_MEM + 0x100, FRETS_MEM + 0x1000
    g = bytearray(0x40)
    struct.pack_into("<I", g, 0x10, grid)
    struct.pack_into("<I", g, 0x24, info)
    inf = bytearray(0x40)
    inf[0x0B] = built
    mem = {
        guitar: bytes(g),
        info: bytes(inf),
        grid: stack(guitar) + bytes(0x7300 - 4),
        EXT_ESP: stack(RET_MAGIC, 0x5A5A5A5A),
    }
    _, patched = emus
    set_frets(patched, on)
    out = []
    try:
        for emu in emus:
            for a, b in mem.items():
                emu.uc.mem_write(a, b)
            emu.run(va, RET_MAGIC, {**EXT_REGS, UC_X86_REG_EAX: grid, UC_X86_REG_ECX: guitar})
            esp = emu.uc.reg_read(UC_X86_REG_ESP)
            out.append(
                (
                    emu.regs(*ALL_REGS),
                    emu.fpu_top(),
                    emu.read(esp - 0x10, 0x20),
                    {a: emu.read(a, len(b)) for a, b in mem.items() if a != EXT_ESP},
                )
            )
    finally:
        set_frets(patched, 1)
    stock, patched_out = out
    assert patched_out[0] == stock[0] and patched_out[1] == stock[1] and patched_out[3] == stock[3]
    assert stock[0][0] == guitar and stock[0][7] == EXT_ESP + 4  # EAX = [grid]; ret popped RET_MAGIC
