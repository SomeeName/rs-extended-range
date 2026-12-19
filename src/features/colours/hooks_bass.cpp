// An extended bass's low B gets colour slot 6 per player (#170), and a six-string bass's high C slot 4 (#330): the
// three leaf getters that turn a string index into a colour (CONFIRMED, docs/research bass-lowb-slot.md) are hooked at
// their entry and the string argument is remapped for a player whose bass was built with 5 / 6 strings (SetBassShift).
// The CM ports already let slots 6 / 7 through their `cmp edx,6` guards. A guitar player's B string keeps slot 4, so
// co-op no longer shares it. HYPOTHESIS: the colour manager's player index is C-lite's load player (both are local
// co-op player 0 / 1). Light mode: integer only, no calls.
#include "features/colours/colours.h"
#include <windows.h>
#include <cmath>

namespace {
volatile LONG g_shift[2] = {};

bool Shifted(uint32_t player) {
    return player < 2 && g_shift[player] != 0;
}

// A string index in the low byte of a register (CL): the remapped byte, the rest kept.
uint32_t RemapLowByte(uint32_t reg, uint32_t player) {
    return (reg & ~0xFFu) |
           rsxrcolour::BassSlot(reg & 0xFFu, Shifted(player), rsxrcolour::BassSongSwap(), rsxrcolour::HighCFromB());
}
}  // namespace

void rsxrcolour::SetBassShift(unsigned player, bool on) {
    if (player < 2) {
        InterlockedExchange(&g_shift[player], on ? 1 : 0);
    }
}

// CBUV 0x7A8590 Rnd_Gem_GetColorUV entry (notes, sustains, neck targets, chord notes) and CBSTR 0x598120
// Rnd_GuitarString_GetStateColor entry (the string lines): EAX = player, CL = string.
extern "C" __declspec(dllexport) void __cdecl Rsxr_Mid_CBUV(RsxrMid::Context& c) {
    c.ecx = RemapLowByte(c.ecx, c.eax);
}

// CBNFX 0x40CAD9 in Rnd_NoteFx_Init 0x40CAA0, the note-hit effects of a single note (the flash on the note, the fret
// bars and their sparks): EAX = player, EDX = the note's string. The function reads the state-13 colour of
// colorMode[EAX] at slot EDX itself, inline, so CBRGB never sees it (#621). EDX is dead after that read (0x40CB09
// overwrites it).
extern "C" __declspec(dllexport) void __cdecl Rsxr_Mid_CBNFX(RsxrMid::Context& c) {
    c.edx = RemapLowByte(c.edx, c.eax);
}

// CBRGB 0x7A8490 Rnd_Gem_GetColorRGB entry: ECX = player, the string the byte at [esp+8] (the second argument).
extern "C" __declspec(dllexport) void __cdecl Rsxr_Mid_CBRGB(RsxrMid::Context& c) {
    uint8_t* string = reinterpret_cast<uint8_t*>(c.esp + 8);

    *string =
        uint8_t(rsxrcolour::BassSlot(*string, Shifted(c.ecx), rsxrcolour::BassSongSwap(), rsxrcolour::HighCFromB()));
}

uint32_t rsxrcolour::DiagramRgb(const float rgb[3]) {
    constexpr float kChannelMax = 255.0f;
    constexpr uint32_t kByte = 0xFFu, kBits = 8;
    uint32_t v = 0;

    for (int i = 0; i < 3; ++i) {
        v = v << kBits | (uint32_t(std::lrint(rgb[i] * kChannelMax)) & kByte);
    }

    return v;
}

bool rsxrcolour::BassDiagramColours(const uint8_t* mgr, uint32_t out[2]) {
    if (!mgr || BassSongSwap()) {
        return false;
    }

    const uint32_t mode = ModeOf(mgr, 0);
    const bool fromB = HighCFromB();
    const float* lowB = GetRGB(mgr, mode, kStateEnabled, CoopBassSlot(kBassLowB, true, false, fromB));
    const float* highC = GetRGB(mgr, mode, kStateEnabled, CoopBassSlot(kBassHighC, true, false, fromB));

    if (!lowB || !highC) {
        return false;
    }

    out[0] = DiagramRgb(lowB);
    out[1] = DiagramRgb(highC);

    return true;
}

bool rsxrcolour::ExtraDiagramColours(const uint8_t* mgr, uint32_t out[2]) {
    if (!mgr) {
        return false;
    }

    const uint32_t mode = ModeOf(mgr, 0);
    const float* seventh = GetRGB(mgr, mode, kStateEnabled, 6);
    const float* eighth = GetRGB(mgr, mode, kStateEnabled, 7);

    if (!seventh || !eighth) {
        return false;
    }

    out[0] = DiagramRgb(seventh);
    out[1] = DiagramRgb(eighth);

    return true;
}

bool rsxrcolour::ExtraDiagramColours(uint32_t out[2]) {
    return g_rsxr_native_colours &&
           ExtraDiagramColours(static_cast<const uint8_t*>(ExistingManager(g_rsxr_colormgr)), out);
}

bool rsxrcolour::BassDiagramColours(uint32_t out[2]) {
    return g_rsxr_native_colours &&
           BassDiagramColours(static_cast<const uint8_t*>(ExistingManager(g_rsxr_colormgr)), out);
}
