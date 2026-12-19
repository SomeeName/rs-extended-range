// The native eight-column colour matrix: its layout in a ColourManager and the publication of the stock pointers
// plus the owned extra-string colours into it.
#include "features/colours/state.h"
#include "model/groups.h"
#include "model/stringcolour.h"
#include "platform/field.h"
#include <algorithm>
#include <cstring>

extern "C" __declspec(dllexport) uintptr_t g_rsxr_native_colours = 0;
extern "C" __declspec(dllexport) float g_rsxr_v6[2] = {kRsxrV6[0], kRsxrV6[1]};
extern "C" __declspec(dllexport) float g_rsxr_fx_rgb[6] = {};

namespace {
using rsxrcolour::g_colour;
using rsxrcolour::kStates;
using rsxrcolour::kWidth;

using rsxrmem::UncheckedField;

float Max(const float* c) {
    return c ? std::max(c[0], std::max(c[1], c[2])) : 0.0f;
}

bool PerString(int state) {
    return state <= 4 || state == 7 || state == 8 || state == 11 || state == 12 || state == 13 || state == 15 ||
           state == 16 || state == 17 || state >= 25;
}

uint32_t NativeUV(uint32_t mode, uint32_t state, uint32_t slot) {
    return rsxrcolour::kUV + 4 * ((mode * kStates + state) * kWidth + slot);
}

// CONFIRMED RSMods GetStringColor uses the stock state*6/mode*168 layout.
// Share the pointers, not RGB snapshots: custom colours and rainbow writes must
// immediately reach the game and must never target another state or mode.
void ShareStockColumns(uint8_t* mgr) {
    for (uint32_t mode = 0; mode < 2; ++mode) {
        for (uint32_t state = 0; state < kStates; ++state) {
            const uint32_t legacy = 4 * ((mode * kStates + state) * 6);

            std::memcpy(mgr + 0x350 + legacy, mgr + rsxrcolour::PtrOffset(mode, state), 6 * 4);
            std::memcpy(mgr + 0x890 + legacy, mgr + rsxrcolour::UVOffset(mode, state), 6 * 4);
        }
    }
}

// The stock strings' mean brightness in the dimmed state 2 (rsxrs7::kDefaultDim without any).
float DimOf(const uint8_t* mgr, uint32_t mode) {
    float dim = rsxrs7::kDefaultDim, total = 0.0f;
    int count = 0;

    for (int s = 0; s < 6; ++s) {
        const float* c = rsxrcolour::GetRGB(mgr, mode, 2, s);

        if (c) {
            total += Max(c);
            ++count;
        }
    }

    if (count && total > 0.0f) {
        dim = total / float(count);
    }

    return dim;
}

// The colour of extra string 6 + extra in `state`: string 0's for a shared state, else string 6's palette (extra 0)
// or string 7's ([color] string7_color, extra 1), dimmed, glowing or scaled like string 0 in that state.
void ExtraColour(const uint8_t* mgr, uint32_t mode, uint32_t state, int extra, float dim, float out[3]) {
    const float* stock = rsxrcolour::GetRGB(mgr, mode, state, 0);
    const float baseline = Max(rsxrcolour::GetRGB(mgr, mode, 1, 0));

    if (stock) {
        std::memcpy(out, stock, 12);
    } else {
        std::memset(out, 0, 12);
    }

    if (!PerString(state)) {
        return;
    }

    float lit[3];

    if (extra == 0) {
        std::memcpy(lit, g_rsxr_fx_rgb + mode * 3, 12);
    } else {
        Rsxr_RgbToFloats(rsxrcolour::Colour8(mode), lit);
    }
    std::memcpy(out, lit, 12);

    if (state == 2) {
        RsxrString7_DimColour(lit, dim, out);
    } else if (state == 3) {
        RsxrString7_GlowColour(lit, out);
    } else if ((state == 0 || state == 4 || state == 7 || state == 8) && baseline > 0.0f) {
        const float scale = Max(stock) / baseline;

        for (int c = 0; c < 3; ++c) {
            out[c] = lit[c] * scale;
        }
    }
}

void PublishExtraRgb(uint8_t* mgr, uint32_t mode, float dim) {
    for (uint32_t state = 0; state < kStates; ++state) {
        for (int extra = 0; extra < 2; ++extra) {
            float* out = g_colour.rgb[mode][state][extra];

            ExtraColour(mgr, mode, state, extra, dim, out);
            // Capacity defaults also exist for shared/unknown states; their
            // existing indices and authored arities are not widened.
            UncheckedField<float*>(mgr, rsxrcolour::PtrOffset(mode, state, 6 + extra)) = out;
        }
    }
}

void PublishExtraUV(uint8_t* mgr, uint32_t mode) {
    // Authored texture rows, never extrapolate UV or change denominators: string 6 always uses its V6 band and
    // string 7 its V7 band, from the first publication on. Until a ramp's bands are painted they show that ramp's
    // row 7 / 15 (the bands lie inside it).
    for (uint32_t state : rsxrcolour::kBandStates) {
        UncheckedField<float>(mgr, NativeUV(mode, state, 6)) = kRsxrV6[mode];
        UncheckedField<float>(mgr, NativeUV(mode, state, 7)) = kRsxrV7[mode];
    }

    // Wire UV denominator 6; scale-marker state14 is an index, not RGB.
    for (uint32_t state : {11u, 14u}) {
        rsxrcolour::PutBits(mgr, NativeUV(mode, state, 6), UncheckedField<uint32_t>(mgr, NativeUV(mode, state, 0)));
        rsxrcolour::PutBits(mgr, NativeUV(mode, state, 7), UncheckedField<uint32_t>(mgr, NativeUV(mode, state, 5)));
    }
}

// Slot 4 shows slot 6 and, with [color] bass_high_c_b, slot 5 shows the stock slot 4 (SetBassLowB): every state's
// pointer and the band states' UV. Called after ShareStockColumns, so the six-column tables RSMods reads keep the stock
// slots 4 and 5, and the high C follows whatever colours RSMods gives a guitar's B string.
void SwapBassLowB(uint8_t* mgr) {
    const bool highC = g_colour.highCFromB != 0;  // [color] bass_high_c_b off: slot 5 keeps the high e's colours

    for (uint32_t mode = 0; mode < 2; ++mode) {
        for (uint32_t state = 0; state < kStates; ++state) {
            for (uint32_t k = 0; k < 2; ++k) {
                g_colour.savedPtr[k][mode][state] =
                    UncheckedField<float*>(mgr, rsxrcolour::PtrOffset(mode, state, 4 + k));
                g_colour.savedUV[k][mode][state] = UncheckedField<uint32_t>(mgr, NativeUV(mode, state, 4 + k));
            }

            if (highC) {
                UncheckedField<float*>(mgr, rsxrcolour::PtrOffset(mode, state, 5)) = g_colour.savedPtr[0][mode][state];
            }
            UncheckedField<float*>(mgr, rsxrcolour::PtrOffset(mode, state, 4)) =
                UncheckedField<float*>(mgr, rsxrcolour::PtrOffset(mode, state, 6));
        }

        for (uint32_t state : rsxrcolour::kBandStates) {
            if (highC) {
                rsxrcolour::PutBits(mgr, NativeUV(mode, state, 5), g_colour.savedUV[0][mode][state]);
            }
            rsxrcolour::PutBits(mgr, NativeUV(mode, state, 4), UncheckedField<uint32_t>(mgr, NativeUV(mode, state, 6)));
        }

        for (uint32_t state = 0; state < kStates; ++state) {
            for (uint32_t k = 0; k < 2; ++k) {
                g_colour.swappedPtr[k][mode][state] =
                    UncheckedField<float*>(mgr, rsxrcolour::PtrOffset(mode, state, 4 + k));
                g_colour.swappedUV[k][mode][state] = UncheckedField<uint32_t>(mgr, NativeUV(mode, state, 4 + k));
            }
        }
    }

    g_colour.bassSwapped = true;
    g_colour.swappedMgr = mgr;
}

// Only entries that still hold what the swap wrote: CONFIRMED the game's table build (0x518D30, CMBUILD) rewrites
// slots 4 and 5 of every state it fills (0x518AF0 writes slots 0 to 5), so after it the saved values are stale.
void RestoreBassSlots(uint8_t* mgr) {
    for (uint32_t k = 0; k < 2; ++k) {
        for (uint32_t mode = 0; mode < 2; ++mode) {
            for (uint32_t state = 0; state < kStates; ++state) {
                float*& ptr = UncheckedField<float*>(mgr, rsxrcolour::PtrOffset(mode, state, 4 + k));

                if (ptr == g_colour.swappedPtr[k][mode][state]) {
                    ptr = g_colour.savedPtr[k][mode][state];
                }

                if (UncheckedField<uint32_t>(mgr, NativeUV(mode, state, 4 + k)) == g_colour.swappedUV[k][mode][state]) {
                    rsxrcolour::PutBits(mgr, NativeUV(mode, state, 4 + k), g_colour.savedUV[k][mode][state]);
                }
            }
        }
    }

    g_colour.bassSwapped = false;
}
}  // namespace

bool rsxrcolour::BassSongSwap() {
    return *static_cast<volatile bool*>(&g_colour.bassSwapped);
}

// Each slot only while its entry still holds what the swap wrote (as RestoreBassSlots): an entry the game's table
// build rewrote since is the stock one already, and the stock push read it.
bool rsxrcolour::GuitarDiagramColours(const uint8_t* mgr, uint32_t out[2]) {
    if (!mgr || !BassSongSwap() || mgr != g_colour.swappedMgr) {
        return false;
    }

    const uint32_t mode = ModeOf(mgr, 0);

    if (mode >= kModes) {
        return false;
    }

    bool any = false;

    for (uint32_t k = 0; k < 2; ++k) {
        const float* saved = g_colour.savedPtr[k][mode][kStateEnabled];

        if (saved && GetRGB(mgr, mode, kStateEnabled, 4 + k) == g_colour.swappedPtr[k][mode][kStateEnabled]) {
            out[k] = DiagramRgb(saved);
            any = true;
        } else if (const float* now = GetRGB(mgr, mode, kStateEnabled, 4 + k)) {
            out[k] = DiagramRgb(now);
        } else {
            return false;
        }
    }

    return any;
}

bool rsxrcolour::GuitarDiagramColours(uint32_t out[2]) {
    return g_rsxr_native_colours &&
           GuitarDiagramColours(static_cast<const uint8_t*>(ExistingManager(g_rsxr_colormgr)), out);
}

void rsxrcolour::SetBassLowB(bool on) {
    if (InterlockedExchange(&g_colour.bassLowB, on ? 1 : 0) != (on ? 1 : 0)) {
        RequestPublish();
    }
}

void rsxrcolour::SetHighCFromB(bool on) {
    if (InterlockedExchange(&g_colour.highCFromB, on ? 1 : 0) != (on ? 1 : 0)) {
        RequestPublish();
    }
}

bool rsxrcolour::HighCFromB() {
    return *static_cast<volatile LONG*>(&g_colour.highCFromB) != 0;
}

const float* rsxrcolour::GetRGB(const uint8_t* mgr, uint32_t mode, uint32_t state, uint32_t slot) {
    if (!mgr || mode >= 2 || state >= kStates || slot >= Width()) {
        return nullptr;
    }

    return *reinterpret_cast<const float* const*>(mgr + PtrOffset(mode, state, slot));
}

void* rsxrcolour::ExistingManager(uintptr_t ref) {
    return ref ? *reinterpret_cast<void* const volatile*>(ref) : nullptr;
}

void rsxrcolour::SetPalette(const uint32_t rgb[2]) {
    AcquireSRWLockExclusive(&g_colour.paletteLock);
    std::memcpy(g_colour.pendingPalette, rgb, sizeof g_colour.pendingPalette);
    g_colour.palettePending = true;
    ReleaseSRWLockExclusive(&g_colour.paletteLock);
    RequestPublish();
    ApplyPendingPalette();
}

void rsxrcolour::ApplyPendingPalette() {
    AcquireSRWLockExclusive(&g_colour.paletteLock);

    if (!g_colour.palettePending || (g_colour.cmTid && g_colour.cmTid != GetCurrentThreadId())) {
        ReleaseSRWLockExclusive(&g_colour.paletteLock);
        return;
    }

    for (int mode = 0; mode < 2; ++mode) {
        Rsxr_RgbToFloats(g_colour.pendingPalette[mode], g_rsxr_fx_rgb + mode * 3);
        g_colour.fallback7[mode] = g_colour.pendingPalette[mode] & 0xFFFFFF;
    }

    g_colour.palettePending = false;
    ReleaseSRWLockExclusive(&g_colour.paletteLock);
}

void rsxrcolour::SetPalette8(const uint32_t rgb[2]) {
    for (int mode = 0; mode < 2; ++mode) {
        g_colour.rgb8[mode] = rgb[mode] & 0xFFFFFF;
    }
}

uint32_t rsxrcolour::Colour8(uint32_t mode) {
    return g_colour.rgb8[mode & 1];
}

void rsxrcolour::Publish(uint8_t* mgr) {
    if (!g_rsxr_native_colours || !mgr) {
        return;
    }

    ApplyPendingPalette();

    if (g_colour.bassSwapped && mgr == g_colour.swappedMgr) {
        RestoreBassSlots(mgr);
    }
    g_colour.bassSwapped = false;  // another manager: its slot 4 is stock, the saved pointers belong to the old one
    ShareStockColumns(mgr);

    for (uint32_t mode = 0; mode < 2; ++mode) {
        PublishExtraRgb(mgr, mode, DimOf(mgr, mode));
        PublishExtraUV(mgr, mode);
    }

    if (g_colour.bassLowB) {
        SwapBassLowB(mgr);
    }
}

uint32_t rsxrcolour::ExtraUVBits(uint32_t row, uint32_t slot, uint32_t slot0Bits) {
    const uint32_t mode = row / kStates, state = row % kStates;
    if (mode >= kModes || !IsBandState(state) || (slot != 6 && slot != 7)) {
        return slot0Bits;
    }

    const float v = slot == 6 ? kRsxrV6[mode] : kRsxrV7[mode];
    uint32_t bits;

    std::memcpy(&bits, &v, sizeof bits);

    return bits;
}
