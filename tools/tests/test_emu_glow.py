"""GLW (0x54438B, stock Rnd_StringRenderer_UpdateGlow) and the GSGL copy's call-in Rsxr_CallIn_GlowColour against the
stock bytes: RSMods' custom colours give a string with an Enabled hue of 0..3 a stale glow (features/colours/colours.h).

With g_rsxr_glow_fix = 0, or an Enabled hue outside 0..3, the hooked code leaves exactly the stock state; with
the switch on and a pure red Enabled colour, the glow RGB copied to [ebp-28h..-20h] is HSL(356, 1, 0.5).
"""

from __future__ import annotations

import struct

import pytest
from unicorn.x86_const import (
    UC_X86_REG_EAX,
    UC_X86_REG_EBP,
    UC_X86_REG_EBX,
    UC_X86_REG_ECX,
    UC_X86_REG_EDI,
    UC_X86_REG_EDX,
    UC_X86_REG_EFLAGS,
    UC_X86_REG_ESI,
    UC_X86_REG_ESP,
    UC_X86_REG_FPSW,
)

from callin_oracle import build_callin
from emu_harness import ALL_REGS, DATA, RET_MAGIC, STACK, Emu, site_va
from game_requirements import requires_emu

pytestmark = requires_emu

LOAD, COPY_END = 0x544384, 0x54439C  # the glow pointer load .. the first instruction after the RGB copy
MGR = DATA + 0x10000
RGB = DATA + 0x20000  # [0] glow, [1] Enabled
REND = DATA + 0x30000  # the renderer (EBX): no GuitarStrings at +4, so no extended bass (#621)
FRAME = STACK + 0x81000
STALE = (0.02, 0.01, 0.0)
RED = (128 / 255, 0.0, 0.0)
GREEN = (0.0, 1.0, 0.0)
FIXED = (1.0, 0.0, 1 - (356 / 60 - 5))  # HSL(356, 1, 0.5)


def floats(emu: Emu, va: int) -> tuple[float, ...]:
    return struct.unpack("<3f", emu.read(va, 12))


def setup(emu: Emu, mode: int, string: int, enabled, native: int, fix: int, glow_rgb=STALE) -> int:
    """A colour manager whose state-3 (glow), state-1 (Enabled) and state-2 (Disabled) pointers for (mode, string) are
    set. The Disabled color is STALE, which RSMods up to 2.0 leaves in the glow."""
    emu.read(MGR, 1)
    emu.uc.mem_write(MGR, bytes(0x1BD0))
    emu.uc.mem_write(MGR + 0x348, struct.pack("<I", mode))
    emu.uc.mem_write(REND, bytes(8))
    emu.uc.mem_write(RGB, struct.pack("<9f", *glow_rgb, *enabled, *STALE))
    stride, glow, ena, dis = (0xE0, 0xE30, 0xDF0, 0xE10) if native else (0xA8, 0x398, 0x368, 0x380)
    index = mode * stride + string
    emu.uc.mem_write(MGR + glow + index * 4, struct.pack("<I", RGB))
    emu.uc.mem_write(MGR + ena + index * 4, struct.pack("<I", RGB + 12))
    emu.uc.mem_write(MGR + dis + index * 4, struct.pack("<I", RGB + 24))
    emu.uc.mem_write(emu.exports["g_rsxr_glow_fix"], struct.pack("<I", fix))
    emu.uc.mem_write(emu.exports["g_rsxr_native_colours"], struct.pack("<I", native))
    return mode * 0xA8 + string  # the copy and the stock code both index with the stock stride


def machine(eax: int, string: int, esp: int) -> dict[int, int]:
    return {
        UC_X86_REG_EAX: eax,
        UC_X86_REG_EBX: REND,
        UC_X86_REG_ECX: MGR,
        UC_X86_REG_EDX: string,
        UC_X86_REG_ESI: 0x222,
        UC_X86_REG_EDI: 0x111,
        UC_X86_REG_EBP: FRAME,
        UC_X86_REG_ESP: esp,
        UC_X86_REG_EFLAGS: 0x202,
    }


def run_stock_path(emu: Emu, mode: int, string: int, enabled, fix: int):
    eax = setup(emu, mode, string, enabled, 0, fix)
    emu.uc.mem_write(FRAME - 0x28, bytes(12))
    regs = machine(eax, string, STACK + 0x80000)
    emu.run(LOAD, COPY_END, regs)
    others = emu.regs(UC_X86_REG_EBX, UC_X86_REG_EDX, UC_X86_REG_ESI, UC_X86_REG_EDI, UC_X86_REG_EBP, UC_X86_REG_ESP)
    return emu.regs(*ALL_REGS), others, floats(emu, FRAME - 0x28)


@pytest.mark.parametrize("mode", [0, 1])
@pytest.mark.parametrize("string", range(6))
@pytest.mark.parametrize("enabled,fix", [(RED, 0), (GREEN, 1), (GREEN, 0)])
def test_glw_is_stock_when_off_or_not_pure_red(emus, mode, string, enabled, fix):
    stock, patched = emus
    assert run_stock_path(stock, mode, string, enabled, fix) == run_stock_path(patched, mode, string, enabled, fix)


@pytest.mark.parametrize("mode", [0, 1])
@pytest.mark.parametrize("string", range(6))
def test_glw_gives_pure_red_its_wrapped_glow(emus, mode, string):
    stock, patched = emus
    _, others_stock, rgb_stock = run_stock_path(stock, mode, string, RED, 1)
    _, others, rgb = run_stock_path(patched, mode, string, RED, 1)
    assert rgb_stock == pytest.approx(STALE, abs=1e-6)
    assert rgb == pytest.approx(FIXED, abs=1e-6)
    assert others == others_stock


def call_glow_colour(emu: Emu, mode: int, string: int, enabled, native: int, fix: int, glow_rgb=STALE):
    eax = setup(emu, mode, string, enabled, native, fix, glow_rgb)
    esp = STACK + 0x80000
    emu.uc.mem_write(esp, struct.pack("<I", RET_MAGIC))
    regs = machine(eax, string, esp)
    fpsw = emu.uc.reg_read(UC_X86_REG_FPSW)
    if not hasattr(emu, "glow_callin"):  # the GSGL copy's call-in entry (RsxrMid::CallIn, full mode)
        emu.glow_callin = build_callin(emu, "GlowColour")
    emu.run(emu.glow_callin, RET_MAGIC, regs)
    kept = emu.regs(UC_X86_REG_EBX, UC_X86_REG_ECX, UC_X86_REG_EDX, UC_X86_REG_ESI, UC_X86_REG_EDI, UC_X86_REG_EBP)
    assert kept == (REND, MGR, string, 0x222, 0x111, FRAME)
    assert emu.uc.reg_read(UC_X86_REG_ESP) == esp + 4
    assert emu.uc.reg_read(UC_X86_REG_FPSW) == fpsw
    pointer = emu.uc.reg_read(UC_X86_REG_EAX)
    return pointer, floats(emu, pointer)


@pytest.mark.parametrize("native", [0, 1])
@pytest.mark.parametrize("mode", [0, 1])
@pytest.mark.parametrize("string", range(6))
def test_gsgl_copy_call_corrects_only_pure_red_with_the_switch(emus, native, mode, string):
    _, patched = emus
    assert call_glow_colour(patched, mode, string, RED, native, 0) == (RGB, pytest.approx(STALE, abs=1e-6))
    assert call_glow_colour(patched, mode, string, GREEN, native, 1) == (RGB, pytest.approx(STALE, abs=1e-6))
    pointer, rgb = call_glow_colour(patched, mode, string, RED, native, 1)
    assert pointer != RGB and rgb == pytest.approx(FIXED, abs=1e-6)
    right = (1.0, 0.02, 0.1)  # newer RSMods versions get the glow right
    assert call_glow_colour(patched, mode, string, RED, native, 1, right) == (RGB, pytest.approx(right, abs=1e-6))


@pytest.mark.parametrize("fix", [0, 1])
@pytest.mark.parametrize("mode", [0, 1])
@pytest.mark.parametrize("string", [6, 7])
def test_gsgl_copy_call_reads_the_extra_strings_own_glow(emus, mode, string, fix):
    """From the native colour table, else from g_rsxr_ns_rgb[mode][string - 6][2]. RSMods never sets these colours."""
    _, patched = emus
    assert call_glow_colour(patched, mode, string, RED, 1, fix) == (RGB, pytest.approx(STALE, abs=1e-6))
    own = patched.exports["g_rsxr_ns_rgb"] + ((mode * 2 + string - 6) * 3 + 2) * 12
    assert call_glow_colour(patched, mode, string, RED, 0, fix)[0] == own


def test_glw_site_is_the_rgb_copy():
    assert site_va("GLW") == 0x54438B
