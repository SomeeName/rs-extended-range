// The ColourManager mid-hooks CMUV, CMIX and CMFALL, RSMods' glow fix (GLW) and startup.
#include "features/colours/state.h"
#include "model/groups.h"
#include "platform/build.h"
#include "platform/freeze.h"
#include "platform/log.h"
#include "platform/safecopy.h"
#include <cstring>

extern "C" __declspec(dllexport) uintptr_t g_rsxr_glow_fix = 0;
extern "C" __declspec(dllexport) uintptr_t g_rsxr_colormgr = 0;
extern "C" __declspec(dllexport) uintptr_t g_rsxr_texlist_cs = 0;
extern "C" __declspec(dllexport) uintptr_t g_rsxr_texlist_head = 0;

namespace rsxrcolour {
State g_colour;
}  // namespace rsxrcolour

using rsxrcolour::g_colour;

// ---- startup

void RsxrColour_Start(RsxrColourConfig& cfg) {
    // Check the installed RSMods proxy without depending on its load order, and keep saved colors intact.
    rsxrrsmods::Init();
    uint32_t effectiveRgb[2] = {cfg.string6Rgb, cfg.string6RgbCb};
    uint32_t gemRgb[2] = {cfg.string6Rgb, cfg.string6RgbCb};

    rsxrrsmods::Resolve(rsxrrsmods::Cached(), cfg.rsmodsExtendedRange, effectiveRgb);
    rsxrrsmods::Resolve(rsxrrsmods::CachedGem(), cfg.rsmodsExtendedRange, gemRgb);
    cfg.gem6Rgb = gemRgb[0];
    cfg.gem6RgbCb = gemRgb[1];
    cfg.string6Rgb = effectiveRgb[0];
    cfg.string6RgbCb = effectiveRgb[1];
    rsxrcolour::SetPalette(effectiveRgb);
    const uint32_t rgb8[2] = {cfg.string7Rgb, cfg.string7RgbCb};

    rsxrcolour::SetPalette8(rgb8);  // the eighth string
    RsxrLog("colour: RSMods Extended Range automatic=%d available=%d effective=%06X/%06X", cfg.rsmodsExtendedRange,
            rsxrrsmods::Cached().valid, unsigned(cfg.string6Rgb), unsigned(cfg.string6RgbCb));
    // CachedGem is Cached itself unless RSMods 2.0's custom note colours apply.
    RsxrLog("colour: RSMods custom note colours available=%d note gems=%06X/%06X",
            int(&rsxrrsmods::CachedGem() != &rsxrrsmods::Cached()), unsigned(cfg.gem6Rgb), unsigned(cfg.gem6RgbCb));
    // RSMods up to 2.0 leaves a pure red custom string's glow near black.
    g_rsxr_glow_fix = rsxrrsmods::CustomGlow() ? 1 : 0;
    RsxrLog("colour: RSMods custom glow correction=%u", unsigned(g_rsxr_glow_fix));
}

// The native layout widens the ColourManager from 0xDD0 to 0x1BD0 bytes at creation. The game builds it once,
// about 12 s after launch. A manager that already exists keeps the stock layout, which the eight-column readers
// would misread and a rebuild would overflow, so then the native matrix is refused.
void RsxrColour_CheckManager(uint32_t d3d9Tick) {
    if (!g_rsxr_native_colours) {
        return;
    }

    void* const mgr = rsxrcolour::ExistingManager(g_rsxr_colormgr);

    if (mgr) {
        RsxrLog("colour: the game built its ColourManager (%p) before the sites were written (%.1f s after "
                "d3d9) - native_colours OFF (stock six-column matrix)",
                mgr, (GetTickCount() - d3d9Tick) / 1000.0);
        g_rsxr_native_colours = 0;
    } else {
        RsxrLog("colour: ColourManager not built yet (%.1f s after d3d9) - native 8-column layout from its creation",
                (GetTickCount() - d3d9Tick) / 1000.0);
    }
}

void RsxrColour_NoteFreezeAnchor(const char* siteId, uintptr_t addr, uintptr_t* ctorSite, uintptr_t* allocSite) {
    if (!std::strcmp(siteId, "CM5184F6")) {
        *ctorSite = addr;
    } else if (!std::strcmp(siteId, "CM518AC4")) {
        *allocSite = addr;
    }
}

bool RsxrColour_CanPatchFrozen(uintptr_t ctorSite, uintptr_t allocSite) {
    g_colour.patchRefusal = {};
    g_colour.patchReason = "missing-anchor";
    g_colour.patchRange = "none";
    void* manager = nullptr;

    if (!ctorSite || !allocSite) {
        g_colour.patchRefusal.address = ctorSite;
        g_colour.patchRefusal.value = allocSite;
        return false;
    }

    g_colour.patchRefusal.address = g_rsxr_colormgr;
    g_colour.patchReason = "unreadable-manager-slot";
    if (!g_rsxr_colormgr || !Rsxr_SafeCopy(&manager, reinterpret_cast<const void*>(g_rsxr_colormgr), sizeof manager)) {
        return false;
    }

    if (manager) {
        g_colour.patchReason = "manager-non-null";
        g_colour.patchRefusal.value = reinterpret_cast<uintptr_t>(manager);
        return false;
    }

    // The constructor spans 0x517F70..0x518550 and creation 0x518AC0..0x518AF0. They are anchored to resolved
    // sites so they follow relocation.
    const RsxrRange ctor{ctorSite - (0x5184F6 - 0x517F70), ctorSite + (0x518550 - 0x5184F6)};
    const RsxrRange alloc{allocSite - (0x518AC4 - 0x518AC0), allocSite + (0x518AF0 - 0x518AC4)};

    g_colour.patchRange = "constructor";

    if (Rsxr_FrozenThreadCallsRange(ctor, &g_colour.patchRefusal)) {
        g_colour.patchReason = Rsxr_FrozenReasonName(g_colour.patchRefusal.reason);
        return false;
    }

    g_colour.patchRange = "creation";

    if (Rsxr_FrozenThreadCallsRange(alloc, &g_colour.patchRefusal)) {
        g_colour.patchReason = Rsxr_FrozenReasonName(g_colour.patchRefusal.reason);
        return false;
    }

    g_colour.patchReason = "none";

    return true;
}

void RsxrColour_LogPatchRefusal() {
    const RsxrFrozenRefusal& r = g_colour.patchRefusal;

    RsxrLog("colour: frozen recheck refused reason=%s tid=%lu eip=%08X esp=%08X StackLimit=%08X StackBase=%08X "
            "address=%08X value=%08X range=%s[%08X,%08X) fs=%04lX teb=%08X error=%lu state=%08lX protect=%08lX",
            g_colour.patchReason, r.tid, unsigned(r.eip), unsigned(r.esp), unsigned(r.stackLimit),
            unsigned(r.stackBase), unsigned(r.address), unsigned(r.value), g_colour.patchRange, unsigned(r.range.lo),
            unsigned(r.range.hi), r.fs, unsigned(r.teb), r.error, r.state, r.protect);
}

// ---- ColourManager mid-hooks (CMINIT / CMBUILD: hooks_publish.cpp)

void __cdecl RsxrColour_CMUV(RsxrMid::Context& c) {
    // At 0x518BC0 ST0 equals the bits in [EBP+0x14] and EAX = (mode*28+state)*8.
    // We do the first FST as an integer store and skip it, keeping the x87 stack. Slots 6 and 7 get ExtraUVBits.
    auto* mgr = reinterpret_cast<uint8_t*>(c.ecx);
    const uint32_t bits = *reinterpret_cast<const uint32_t*>(c.ebp + 0x14);
    const uint32_t row = c.eax / rsxrcolour::kWidth;

    rsxrcolour::PutBits(mgr, rsxrcolour::kUV + 4 * c.eax, bits);

    for (uint32_t slot : {6u, 7u}) {
        rsxrcolour::PutBits(mgr, rsxrcolour::kUV + 4 * (c.eax + slot), rsxrcolour::ExtraUVBits(row, slot, bits));
    }

    c.jump = Rsxr_GameVA(0x518BC7);
}

void __cdecl RsxrColour_CMIX(RsxrMid::Context& c) {
    // At 0x518CA4 EDX = mode*28+14. We replace the LEA *3 and ADD *2 with index * the native row width.
    c.eax = c.edx * rsxrcolour::kWidth;
    const uint32_t bits = *reinterpret_cast<const uint32_t*>(c.ebp + 0xC);
    auto* mgr = reinterpret_cast<uint8_t*>(c.ecx);

    for (uint32_t slot : {6u, 7u}) {
        rsxrcolour::PutBits(mgr, rsxrcolour::kUV + 4 * (c.eax + slot), bits);
    }

    c.jump = Rsxr_GameVA(0x518CA9);
}

void __cdecl RsxrColour_CMFALL(RsxrMid::Context& c) {
    // At 0x75835A, a bounded fallback before the guard, so the six-slot stack array is never overrun. The chord
    // diagram color function 0x758320 takes the string in EDX and reads colorMode[0] itself.
    if (c.edx < 6) {
        c.eax = *reinterpret_cast<const uint32_t*>(c.ebp + c.edx * 4 - 0x1C);
    } else if (c.edx == 6) {
        c.eax = g_colour.fallback7[RsxrColour_Mode()];
    } else {
        c.eax = c.edx == 7 ? rsxrcolour::Colour8(RsxrColour_Mode()) : 0;
    }
    c.esp -= 4;
    *reinterpret_cast<uint32_t*>(c.esp) = c.esi;  // replay PUSH ESI
    c.jump = Rsxr_GameVA(0x75835F);
}

// ---- RSMods' glow (GLW)

extern "C" const float* __cdecl Rsxr_GlowFixPtr(const float* glow, const uint8_t* mgr, uint32_t s) {
    if (!g_rsxr_glow_fix || !glow || !mgr || s >= 6) {
        return glow;
    }

    // UpdateGlow reads the mode at [mgr+0x348] and state 3. RSMods writes the user's color into state 1.
    const uint32_t mode = rsxrcolour::ModeOf(mgr, 0);
    const float* enabled = rsxrcolour::GetRGB(mgr, mode, rsxrcolour::kStateEnabled, s);
    const float* disabled = rsxrcolour::GetRGB(mgr, mode, rsxrcolour::kStateDisabled, s);
    if (!enabled || !disabled) {
        return glow;
    }

    // A bass low B in slot 4 has our colors, so its glow is already right. RSMods' formula would turn a reddish
    // near-white like FFF2F2 into a pure red glow.
    const float* own = &g_colour.rgb[0][0][0][0];
    if (enabled >= own && enabled < own + sizeof g_colour.rgb / sizeof(float)) {
        return glow;
    }

    float* out = g_colour.glow[mode][s];

    return rsxrrsmods::CorrectGlow(enabled, disabled, glow, out) ? out : glow;
}

// GLW hooks 0x54438B in Rnd_StringRenderer_UpdateGlow 0x5441A0. EAX is the glow RGB pointer, ECX the color manager
// and EDX the string. We point EAX at a corrected copy when RSMods would make a red string's glow near black.
extern "C" __declspec(dllexport) void __cdecl Rsxr_Mid_GLW(RsxrMid::Context& c) {
    c.eax = reinterpret_cast<uintptr_t>(
        Rsxr_GlowFixPtr(reinterpret_cast<const float*>(c.eax), reinterpret_cast<const uint8_t*>(c.ecx), c.edx));
}
