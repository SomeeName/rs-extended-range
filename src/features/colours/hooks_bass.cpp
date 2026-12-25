// Per player, an extended bass's low B gets color slot 6 and a six-string bass's high C gets slot 4. We hook the
// three getters that turn a string index into a color (CONFIRMED in bass-lowb-slot.md) and remap the string. A guitar
// player's B string keeps slot 4 in co-op. HYPOTHESIS: the color manager's player index is C-lite's load player.
// The hooks run in light mode, so everything they call is integer only.
#include "features/colours/colours.h"
#include <windows.h>
#include <cmath>

namespace {
volatile LONG g_shift[2] = {};

bool Shifted(uint32_t player) {
    return player < 2 && g_shift[player] != 0;
}

// Remaps a string index in a register's low byte and keeps the rest.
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

// CBUV hooks Rnd_Gem_GetColorUV 0x7A8590 for gems, and CBSTR hooks Rnd_GuitarString_GetStateColor 0x598120 for
// the string lines. EAX is the player and CL the string.
extern "C" __declspec(dllexport) void __cdecl Rsxr_Mid_CBUV(RsxrMid::Context& c) {
    c.ecx = RemapLowByte(c.ecx, c.eax);
}

// CBNFX hooks 0x40CAD9 in Rnd_NoteFx_Init 0x40CAA0, the note-hit flash, fret bars and sparks. EAX is the player
// and EDX the string. The function reads the state 13 color inline, so CBRGB never sees it. EDX is dead after that
// read, since 0x40CB09 overwrites it.
extern "C" __declspec(dllexport) void __cdecl Rsxr_Mid_CBNFX(RsxrMid::Context& c) {
    c.edx = RemapLowByte(c.edx, c.eax);
}

// CBRGB hooks Rnd_Gem_GetColorRGB 0x7A8490. ECX is the player and the string is the byte at [esp+8].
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
