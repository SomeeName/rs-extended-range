"""Small stubs: nif handler AL1, tuning names (TJ/TU/TUT/TN), XB1, the open pitch of string 6 (S1)."""

from __future__ import annotations

import struct

import pytest
from unicorn import UC_HOOK_CODE
from unicorn.x86_const import (
    UC_X86_REG_EAX,
    UC_X86_REG_EBX,
    UC_X86_REG_ECX,
    UC_X86_REG_EDI,
    UC_X86_REG_EDX,
    UC_X86_REG_EFLAGS,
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
    site_target,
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


# ---- S1: the "string > 5" branch of the open-pitch function 0x873F80 (features/pitch/hooks_stubs_mode.cpp) ----------


@pytest.mark.parametrize(
    "string,base,want",
    [(6, 35, 35), (6, 0, 0), (6, 0x80000000, 0xFFFFFFFF), (7, 35, 0xFFFFFFFF), (0xFF, 35, 0xFFFFFFFF)],
)
def test_s1_answers_string_6_only(emus, string, base, want):
    """The helper Rsxr_Base6 is replaced: it returns `base` (80000000h: no added string) and dirties ECX / EDX. Only
    string 6 asks it, with the tuning in ECX. Every other register and the stack are as after the stock branch."""
    regs = {**EXT_REGS, UC_X86_REG_EAX: 0xFFFFFFFF, UC_X86_REG_ESI: string, UC_X86_REG_EFLAGS: 0x202}
    branch, target = site_va("S1") - 2, site_target("S1")  # the site is the operand of `0F 87 rel32`
    stock, patched = emus
    helper = patched.exports["Rsxr_Base6"]
    saved, seen = patched.read(helper, 16), []

    def record(uc, address, size, user):
        seen.append(struct.unpack("<I", uc.mem_read(uc.reg_read(UC_X86_REG_ESP) + 4, 4))[0])

    # mov eax, base; mov ecx, 0BAD1h; mov edx, 0BAD2h; ret
    code = b"\xb8" + struct.pack("<I", base) + bytes.fromhex("B9 D1 BA 00 00 BA D2 BA 00 00 C3")
    patched.uc.mem_write(helper, code)
    hook = patched.uc.hook_add(UC_HOOK_CODE, record, begin=helper, end=helper)
    states = []
    try:
        for emu in emus:
            emu.uc.mem_write(EXT_ESP, stack(RET_MAGIC, 3))
            emu.run(branch, target, regs)
            states.append((emu.regs(*ALL_REGS), emu.read(EXT_ESP, 8)))
    finally:
        patched.uc.hook_del(hook)
        patched.uc.mem_write(helper, saved)
    assert seen == ([regs[UC_X86_REG_ECX]] if string == 6 else [])
    (stock_regs, stock_stack), (hook_regs, hook_stack) = states
    assert hook_regs == (want, *stock_regs[1:]) and hook_stack == stock_stack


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
