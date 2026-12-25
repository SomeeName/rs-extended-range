// The color hooks. The CM* sites are written only with g_rsxr_native_colours, and GLW only with g_rsxr_glow_fix.
#include "features/colours/colours.h"
#include "model/gates.h"
#include "model/groups.h"
#include <array>
#include <iterator>

namespace {
constexpr RsxrHook kColourRows[] = {
#include "features/colours/colour_hooks.generated.h"
    // The per-player bass low-B slot (hooks_bass.cpp), with the CM ports that let slot 6 through the getters.
    Rsxr_Mid("CBUV", &Rsxr_Mid_CBUV).Light(),
    Rsxr_Mid("CBRGB", &Rsxr_Mid_CBRGB).Light(),
    Rsxr_Mid("CBSTR", &Rsxr_Mid_CBUV).Light(),
    Rsxr_Mid("CBNFX", &Rsxr_Mid_CBNFX).Light(),
};
// Every generated color row and the bass ports share this gate. It is applied here so the generated site
// definitions stay unchanged.
constexpr auto kColourHooks = [] {
    std::array<RsxrHook, std::size(kColourRows)> rows{};

    for (size_t i = 0; i < rows.size(); ++i) {
        rows[i] = kColourRows[i].Gate(kRsxrGateColours);
    }

    return rows;
}();
const RsxrHook kGlowHooks[] = {
    // RSMods' custom colors give a pure red string a near-black glow.
    Rsxr_Mid("GLW", &Rsxr_Mid_GLW).Gate(kRsxrGateGlow),
};
// Data references to the color manager and the NiTexture list, used by the ramp painter and the headstock textures.
const RsxrHook kRefHooks[] = {
    Rsxr_Ref("X_CM", &g_rsxr_colormgr),
    Rsxr_Ref("X_TCS", &g_rsxr_texlist_cs),
    Rsxr_Ref("X_THEAD", &g_rsxr_texlist_head),
};
}  // namespace

extern const RsxrHookTable kRsxrColourHooks = {Rsxr_Group(RsxrFeature::Colours), kColourHooks.data(),
                                               kColourHooks.size()};
extern const RsxrHookTable kRsxrGlowHooks = {Rsxr_Group(RsxrFeature::Glow), kGlowHooks, std::size(kGlowHooks)};
extern const RsxrHookTable kRsxrColourRefHooks = {Rsxr_Group(RsxrFeature::Core), kRefHooks, std::size(kRefHooks)};
