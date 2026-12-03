"""Small stubs: nif handler AL1, tuning names (TJ/TU/TUT/TN), XB1."""

from __future__ import annotations

import struct

import pytest
from unicorn.x86_const import (
    UC_X86_REG_EAX,
    UC_X86_REG_EBX,
    UC_X86_REG_ECX,
    UC_X86_REG_EDI,
    UC_X86_REG_EDX,
    UC_X86_REG_ESI,
    UC_X86_REG_ESP,
)

import private_features
from emu_harness import (
    ALL_REGS,
    Emu,
    RET_MAGIC,
    EXT_EBP,
    EXT_ESP,
    EXT_MEM,
    EXT_REGS,
    entry_calls,
    run_ext_site,
    set_u32,
    site_va,
    stack,
)
from game_requirements import requires_emu

pytestmark = requires_emu


# ---- AL1: entry of the nif memory handler 0x4A8560 (edited headstock model) ----------------


def set_asset(emu: Emu, on: int):
    emu.uc.mem_write(emu.exports["g_rsxr_asset_on"], struct.pack("<I", on))


def test_al1_off_replays_the_stock_prologue(emus):
    """[assets] headstocks=0: `push ebp; mov ebp,esp; mov eax,[0x135FBFC]` exactly as stock, back at
    0x4A8568 with the same registers and stack."""
    _, patched = emus
    set_asset(patched, 0)
    args = stack(RET_MAGIC, EXT_MEM, EXT_MEM + 0x100, 0x200, 0)
    stock, ours = run_ext_site(emus, "AL1", {}, {EXT_ESP: args})
    assert ours == stock


def test_al1_on_tail_jumps_into_the_c_wrapper(emus):
    """headstocks=1: the stub leaves the stack untouched and jumps to Rsxr_NifHandler (cdecl, same
    arguments); Rsxr_NifHandlerStock is the same replayed prologue as the off path."""
    _, patched = emus
    set_asset(patched, 1)
    try:
        esp = EXT_ESP
        patched.uc.mem_write(esp, stack(RET_MAGIC, EXT_MEM, EXT_MEM + 0x100, 0x200, 0))
        va = site_va("AL1")
        patched.run(va, patched.exports["Rsxr_NifHandler"], {**EXT_REGS, UC_X86_REG_ESP: esp})
        assert patched.uc.reg_read(UC_X86_REG_ESP) == esp
        assert patched.read(esp, 4) == stack(RET_MAGIC)
    finally:
        set_asset(patched, 0)
    stock, _ = emus
    for emu, start in ((stock, site_va("AL1")), (patched, patched.exports["Rsxr_NifHandlerStock"])):
        emu.uc.mem_write(EXT_ESP, stack(RET_MAGIC, EXT_MEM, EXT_MEM + 0x100, 0x200, 0))
        emu.run(start, site_va("AL1") + 8, {**EXT_REGS})
    assert patched.regs(*ALL_REGS) == stock.regs(*ALL_REGS)


private_features.extend(__name__, globals())


# ---- TJ / TU / TUT / TN: seven-string tuning names ---------------------------------
# The C side (JSON reads, game string calls, GetCurrentThreadId) needs the game and Win32; it is
# covered by tests/tuner/test_tuningname.cpp (the name table) and in game. Here: TUT's stock path; TJ / TU / TN are
# Wrap mid-hooks, compared with their frozen stubs and the stock bytes in test_midhook_wrap_sites.py.


def set_tn(emu: Emu, on: int):
    set_u32(emu, "g_rsxr_tn_on", on)


def test_tut_off_replays_the_three_instructions(emus):
    """names=0: `mov edx,[edi]; mov eax,[edx]; mov ecx,edi` (the Tuning object's AddRef setup)."""
    _, patched = emus
    set_tn(patched, 0)
    obj = stack(EXT_MEM + 0x40) + bytes(0x3C) + stack(0xABCD1234)
    stock, ours = run_ext_site(emus, "TUT", {UC_X86_REG_EDI: EXT_MEM}, {EXT_MEM: obj})
    assert ours == stock
    assert stock[0][:3] == (0xABCD1234, 0x0B0B, EXT_MEM)  # EAX, EBX, ECX


# ---- XB1: extension block at the end of SNG_Song_Load (core/extblock.h) -----------
def test_xb1_hands_over_song_and_stream_then_replays_the_destructor(emus):
    """One call RsxrExt_OnSngLoaded(song = [EBP+8], stream = site ESP+14h), then the stock
    `lea ecx,[esp+14h]; call 0x9D8B10` (the stream's destructor; +20h set = buffer not owned, so it
    only rewrites the vtables): registers, flags, FPU top and memory equal stock."""
    _, patched = emus
    stream = bytearray(0x24)
    stream[0x10:0x1C] = stack(EXT_MEM + 0x600, 0x40, 0x48)  # buffer, position, size
    stream[0x20] = 1
    mem = {
        EXT_ESP: stack(0x11, 0x22, 0x33, 0x44, 0x55) + bytes(stream) + stack(0x66, 0x77),
        EXT_EBP + 8: stack(EXT_MEM + 0x400),
    }
    with entry_calls(patched, "RsxrExt_OnSngLoaded") as calls:
        stock, ours = run_ext_site(emus, "XB1", {}, mem, flags=True)
    assert ours == stock
    assert len(calls) == 1 and calls[0][1][:2] == (EXT_MEM + 0x400, EXT_ESP + 0x14)
    assert stock[4][EXT_ESP][0x14:0x18] == stack(0x011DD9A8)  # the destructor ran (base vtable)
