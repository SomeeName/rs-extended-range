#include "features/colours/colours.h"
#include "features/extras/extras.h"
#include "features/headstock/assetload_head.h"
#include "features/headstock/assetload_scene.h"
#include "features/headstock/state.h"
#include "features/string7/string7.h"
#include "model/groups.h"
#include "model/instrument.h"
#include "platform/log.h"
#include "platform/safecopy.h"
#include "platform/seh.h"
#include <windows.h>
#include <cstdio>
#include <cstring>

// The headstock string segments of the edited model, string_size_7 and _8 included. Shader params, color, draw layer.

extern "C" {
__declspec(dllexport) uintptr_t g_rsxr_fn_strparams = 0;
}

using namespace rsxrasset;
using rsxrhead::g_head;

namespace {
const int kInfoGuitar[4] = {1, 0, 0, 0};  // Rnd_SetStringShaderParams reads only info+0, 2 = bass
const int kInfoBass[4] = {rsxr::kKindBass, 0, 0, 0};
constexpr uint32_t kStrShapeFound = 0x50;
constexpr uint32_t kStrColour = 0x38;

// Rnd_SetStringShaderParams 0x5998F0, EAX = param object, cdecl(info, slot, mesh). It releases the mesh once, so we
// AddRef it first like 0x58E2BB does. Points the param object at the segment's extra data so the game's color reaches
// it.
bool BindSegment(void* params, uint8_t* mesh, uint32_t slot, bool bass = false) {
    if (!g_rsxr_fn_strparams || !mesh || !rsxrscene::IsKindOf(mesh, "NiMesh")) {
        return false;
    }

    __try {
        AddRef(mesh);
        const int* info = bass ? kInfoBass : kInfoGuitar;

        __asm {
            push mesh
            push slot
            push info
            mov eax, params
            call dword ptr [g_rsxr_fn_strparams]
            add esp, 0Ch
        }

        return true;
    } __except (Rsxr_FaultFilter(GetExceptionCode())) {
        return false;
    }
}

// Param object fields. 0 g_flickerPhase, 1 g_flickerFade, 2 g_sharpToBlurLerpVal, 3 g_diffuseColor (RGBA
// +0x14..+0x23), 4 v_positionString, 5 g_vertexWidthScale, 6 g_glowScale, 7 g_glowPow, 8 g_glowBrightness.
uint32_t ValueSize(int field) {
    return field == 3 ? 16u : 4u;
}

void SwapRef(uintptr_t* slot, uintptr_t now) {  // NiPointer-style assignment, the old one stays alive
    const uintptr_t old = *slot;
    if (old == now || !now) {
        return;
    }

    AddRef(reinterpret_cast<void*>(now));
    *slot = now;
    if (old) {
        DropRef(reinterpret_cast<void*>(old));
    }
}

// The stock param object of segment s (Rnd_Headstock +0x20 + s*4), or nullptr.
uintptr_t* StockParams(uint8_t* head, int s) {
    return Rsxr_SafeRead<uintptr_t*>(head, kHeadParams + 4u * uint32_t(s));
}

// The bass shader has the four stock rows. The low B takes the E row, the high C the G row.
uint32_t ShaderRow(const Head& h, int s) {
    return uint32_t(!h.bass ? s : rsxr::kBassNeighbour[s]);
}

// Holder destructor 0x58DAB0. Last slot first, decrement +4, vtable +4 when the last reference goes.
void ReleaseHolder(uintptr_t* holder) {
    for (int i = 8; i >= 0; --i) {
        void* obj = reinterpret_cast<void*>(holder[i]);

        holder[i] = 0;
        if (!obj) {
            continue;
        }

        __try {
            if (_InterlockedDecrement(reinterpret_cast<volatile long*>(static_cast<uint8_t*>(obj) + kRefCount)) == 0) {
                using Fn = void(__fastcall*)(void*, void*);
                void* const* vt = *static_cast<void* const* const*>(obj);

                reinterpret_cast<Fn>(vt[1])(obj, nullptr);
            }
        } __except (Rsxr_FaultFilter(GetExceptionCode())) {
        }
    }
}
}  // namespace

namespace rsxrasset {
void ReleaseParams(Head& h) {
    for (auto& holder : h.paramsX) {
        ReleaseHolder(holder);
    }

    for (auto& holder : h.altHold) {
        ReleaseHolder(holder);
    }

    for (auto& holder : h.stockHold) {
        ReleaseHolder(holder);
    }

    std::memset(h.segOk, 0, sizeof h.segOk);
    if (h.bound) {
        RsxrAlloc_Dec(kAkAssetBinds);  // the live count follows the released holders
    }
    h.bound = false;
}

// Once per frame instance. Our own param holders for the alt's segments and a referenced copy of the stock pointers.
void BindAlt(Head& h) {
    ReleaseParams(h);
    uint8_t* head = Rsxr_SafeRead<uint8_t*>(h.guitar, kGuitarHead);
    int n = 0;

    for (int s = 0; head && s < kSegs; ++s) {
        uintptr_t* params = StockParams(head, s);

        h.segOk[s] = false;
        if (!params || !h.altSeg[s]) {
            continue;
        }

        std::memset(h.altHold[s], 0, sizeof h.altHold[s]);
        if (!BindSegment(h.altHold[s], h.altSeg[s], ShaderRow(h, s), h.bass)) {
            continue;
        }

        for (int i = 0; i < 9; ++i) {
            h.stockHold[s][i] = 0;
            uintptr_t p = 0;
            if (!Rsxr_SafeCopyZero(&p, params + i, sizeof p) || !p || !h.altHold[s][i]) {
                continue;
            }

            AddRef(reinterpret_cast<void*>(p));
            h.stockHold[s][i] = p;
        }

        h.segOk[s] = true;
        ++n;
    }

    int extra = 0;

    for (int e = 0; e < kExtra; ++e) {
        if (h.segX[e]) {
            BindSegment(h.paramsX[e], h.segX[e], 0);  // string 0's V row, like the added string lines
            ++extra;
        }
    }

    h.bound = true;
    RsxrAlloc_Inc(kAkAssetBinds);

    if (RsxrLog_Upto(&g_head.logBind, 8)) {
        RsxrLog("assetload: guitar %p: %d of %d headstock string segment(s) of the edited model bound; %d extra "
                "segment(s) (string_size_7/8) bound to their own params",
                h.guitar, n, kSegs, extra);
    }
}

// The game's segment state goes through the six stock param objects. Point them at the alt's extra data or back, and
// carry the values over so nothing resets.
void PointParams(Head& h, bool toAlt) {
    uint8_t* head = Rsxr_SafeRead<uint8_t*>(h.guitar, kGuitarHead);

    for (int s = 0; head && s < kSegs; ++s) {
        uintptr_t* params = StockParams(head, s);
        if (!params || !h.segOk[s]) {
            continue;
        }

        for (int i = 0; i < 9; ++i) {
            const uintptr_t from = toAlt ? h.stockHold[s][i] : h.altHold[s][i];
            const uintptr_t to = toAlt ? h.altHold[s][i] : h.stockHold[s][i];

            if (!to) {  // a slot the game never bound, like a bass's added string
                if (!toAlt && params[i] == from && from) {
                    params[i] = 0;
                    DropRef(reinterpret_cast<void*>(from));
                }

                continue;
            }

            uint8_t v[16];

            if (from && Rsxr_SafeCopyZero(v, reinterpret_cast<uint8_t*>(from) + kColourRgb, ValueSize(i))) {
                Rsxr_SafeStore(reinterpret_cast<uint8_t*>(to) + kColourRgb, v, ValueSize(i));
            }
            SwapRef(params + i, to);
        }

        // 0x58E4F0 colors slot s only when loaded (+0x18 + s). The loader ran at the stock string count, so a
        // 5/6-string bass's added slots stay unloaded there.
        uint8_t* loaded = head + kHeadLoaded + uint32_t(s);

        if (toAlt) {
            h.loadedWas[s] = Rsxr_SafeRead<uint8_t>(head, kHeadLoaded + uint32_t(s));
            const uint8_t one = 1;

            Rsxr_SafeStore(loaded, &one, 1);
        } else {
            Rsxr_SafeStore(loaded, &h.loadedWas[s], 1);
        }
    }

    h.pointed = toAlt;
}

void FindSegments(Head& h) {
    // The stock model is the first NiNode sibling of rsxr_alt, culled or not.
    uint8_t* stock = nullptr;

    EachChild(Rsxr_SafeRead<uint8_t*>(h.alt, kParent), [&](uint8_t* c) {
        if (c != h.alt && rsxrscene::IsKindOf(c, "NiNode")) {
            stock = c;
        }

        return !stock;
    });

    // A bass binds slots 0..count-1 (0x58E090, CONFIRMED), so a 5/6-string bass fits the six stock slots and its names
    // follow the string order. A guitar keeps string_size_<6 - s>.
    const uint8_t* info = Rsxr_SafeRead<const uint8_t*>(h.guitar, kGuitarInfo);
    const int count = info ? Rsxr_SafeRead<uint8_t>(info, kInfoStrings) : 0;

    h.bass = info && rsxr::IsBassKind(Rsxr_SafeRead<uint8_t>(info, rsxr::kInfoKind));

    for (int s = 0; s < kSegs; ++s) {
        char name[24];

        std::snprintf(name, sizeof name, "string_size_%d", h.bass ? BassSegName(s) : kSegs - s);
        const bool used = !h.bass || s < count;

        h.altSeg[s] = used ? FindByName(h.alt, name) : nullptr;
        h.stockSeg[s] = used && stock ? FindByName(stock, name) : nullptr;
    }

    for (int e = 0; e < kExtra; ++e) {
        if (h.bass) {
            h.segX[e] = nullptr;
            continue;
        }

        char name[24];

        std::snprintf(name, sizeof name, "string_size_%d", kSegs + 1 + e);
        h.segX[e] = FindByName(h.alt, name);
    }
}

// An extra segment's color every shown frame without native strings. Copies the 7th string object's color handle
// (+0x38) RGBA onto the segment's g_diffuseColor, like 0x58E4F0 does, so it is lit and dimmed like the 7th string
// line. Without that object it uses the static [color] string6 color, and the 8th segment the 8th string color.
void ColourExtra(Head& h, int e) {
    uint8_t* cd = reinterpret_cast<uint8_t*>(h.paramsX[e][3]);
    if (!cd) {
        return;
    }

    uint8_t* s7 = e == 0 ? RsxrString7_ObjectOf(h.guitar) : nullptr;
    uint8_t* src =
        (s7 && Rsxr_SafeRead<uint8_t>(s7, kStrShapeFound)) ? Rsxr_SafeRead<uint8_t*>(s7, kStrColour) : nullptr;
    uint8_t rgba[16];

    if (src && Rsxr_SafeCopyZero(rgba, src + kColourRgb, sizeof rgba)) {
        Rsxr_SafeStore(cd + kColourRgb, rgba, sizeof rgba);
        if (RsxrLog_Upto(&g_head.logSeg7, 2)) {
            RsxrLog("assetload: guitar %p: string_size_7 follows the 7th string's colour (S7 %p colour %p)", h.guitar,
                    s7, src);
        }
    } else if (e == 0) {
        Rsxr_SafeStore(cd + kColourRgb, g_rsxr_fx_rgb + 3 * RsxrColour_Mode(), 3 * sizeof(float));
    } else {
        float rgb[3];

        Rsxr_RgbToFloats(rsxrcolour::Colour8(RsxrColour_Mode()), rgb);
        Rsxr_SafeStore(cd + kColourRgb, rgb, sizeof rgb);
    }
}

// The 7th segment at the nut (issues #17 and #23). string_size_7 stays as the model has it. Its nut end matches
// string_size_1..6 and lands on the 7th neck string's start, like strings 0-5. An older shear of 0.30 was meant to
// keep the segment behind the nut, but the real cause was the draw layer (CONFIRMED in game by issue #23). The shear
// only left a visible gap at the nut, so it is gone.

// Issues #23 and #623. Every segment of the edited model gets the draw layer the stock loader gave the culled stock
// slot-0 segment, every frame while shown. Only a difference is written. Without it string_size_7 kept the nif's 1
// and drew over the nut, and in reversed order the turned wood drew over all of them.
void LayerSegments(Head& h, const uint8_t* info) {
    uint16_t stock = 0;
    const bool stockHas = rsxrasset::ReadLayer(h.stockSeg[0], rsxrasset::GamePropType, &stock);
    const bool reversed = info && Rsxr_SafeRead<uint8_t>(info, kInfoInverted) != 0;
    const uint16_t layer = rsxrasset::SegmentLayer(stockHas, stock, reversed);

    for (int i = 0; i < kSegs + kExtra; ++i) {
        uint8_t* seg = i < kSegs ? h.altSeg[i] : h.segX[i - kSegs];
        uint16_t was = 0;

        if (!seg) {
            continue;
        }

        const int rc = rsxrasset::SetLayer(seg, layer, rsxrasset::GamePropType, &was);

        if (rc == 1 && RsxrLog_Upto(&g_head.logLayer, 8)) {
            char from[48] = "no stock layer, the loader's rule";

            if (stockHas) {  // h.stockSeg[0]'s name
                std::snprintf(from, sizeof from, "stock string_size_%d's", h.bass ? BassSegName(0) : kSegs);
            }

            RsxrLog("assetload: guitar %p: %s segment %d draw layer %u -> %u (%s; reversed order %u)", h.guitar,
                    i < kSegs ? "slot" : "extra", i < kSegs ? i : i - kSegs, unsigned(was), unsigned(layer), from,
                    unsigned(reversed));
        } else if (rc < 0 && RsxrLog_Upto(&g_head.logLayer, 8)) {
            RsxrLog("assetload: guitar %p: %s segment %d draw layer NOT set (no layer property)", h.guitar,
                    i < kSegs ? "slot" : "extra", i < kSegs ? i : i - kSegs);
        }
    }
}
}  // namespace rsxrasset
