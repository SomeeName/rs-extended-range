#include "features/headstock/assetload_head.h"
#include "features/headstock/assetload_scene.h"
#include "features/headstock/hooks.h"
#include "features/headstock/state.h"
#include "features/string7/string7.h"
#include "platform/log.h"
#include "platform/midhook.h"
#include "platform/safecopy.h"
#include <windows.h>
#include <cstdio>
#include <cstring>

// The edited model's pegs, the PegSet locators, placement and the 3+3 in-line peg swap.

using namespace rsxrasset;
using rsxrhead::g_head;

namespace {
// The PegSet slots' locator pointers (slot +8, bound by 0x59C980) move to the alt's Locator_Peg_<s+1>, so the stock
// placement 0x59C630 puts the pegs and tuner letters on the edited model. The stock binder finds Locator_Peg_7 in
// rsxr_alt itself, since only that model has it.

void SetLocator(uint8_t* slot, uint8_t* node) {  // NiPointer assignment like 0x59CAD0
    uint8_t* cur = Rsxr_SafeRead<uint8_t*>(slot, rsxrhead::kSlotLocator);
    if (!node || cur == node) {
        return;
    }

    AddRef(node);
    Rsxr_SafeStore(slot + rsxrhead::kSlotLocator, &node, sizeof node);
    if (cur) {
        DropRef(cur);  // still held by its tree
    }
}

// 3+3. Each peg is a pool entity with its own clone of peg_bakelite.nif, which carries the in-line peg as a culled
// rsxr_alt. The swap culls the bakelite parts, shows rsxr_alt and renames the bakelite locator_letter and
// Locator_Arrow, so the game's depth-first name lookups (0x5B1A10, 0x5B4DE0) find rsxr_alt's. RestorePegs undoes it
// when the same guitar goes back to the stock headstock. A new guitar gets new clones.
constexpr const char* kLetter = "locator_letter";
constexpr const char* kArrow = "Locator_Arrow";
constexpr const char* kLetterOff = "rsxrs_locator_letter";
constexpr const char* kArrowOff = "rsxrs_Locator_Arrow";

uint8_t* FindOutside(uint8_t* root, uint8_t* alt, const char* want) {  // searches root's children except alt's subtree
    uint8_t* found = nullptr;

    EachChild(root, [&](uint8_t* c) {
        if (c != alt) {
            found = FindByName(c, want);
        }

        return !found;
    });

    return found;
}

// Shows the in-line peg, or the option's own peg. Returns whether the clone has an rsxr_alt.
bool PegShowInline(uint8_t* entity, bool show) {
    uint8_t* eroot = entity ? rsxrscene::EntityRoot(entity) : nullptr;
    uint8_t* alt = eroot ? FindAlt(eroot) : nullptr;
    uint8_t* root = alt ? Rsxr_SafeRead<uint8_t*>(alt, kParent) : nullptr;  // the clone's "Scene Root"
    if (!root) {
        return false;
    }

    EachChild(root, [&](uint8_t* c) {
        if (c == alt || !IsNodeOrMesh(c)) {
            return true;
        }

        char nm[32] = {};

        rsxrscene::NameOfNode(c, nm, sizeof nm);
        if (!std::strcmp(nm, kLetter) || !std::strcmp(nm, kArrow) || !std::strcmp(nm, kLetterOff) ||
            !std::strcmp(nm, kArrowOff)) {
            return true;  // locators are renamed, never culled
        }

        SetCulled(c, show);

        return true;
    });

    SetCulled(alt, !show);
    Rename(FindOutside(root, alt, show ? kLetter : kLetterOff), show ? kLetterOff : kLetter);
    Rename(FindOutside(root, alt, show ? kArrow : kArrowOff), show ? kArrowOff : kArrow);

    return true;
}

bool IsAltNode(const uint8_t* node) {
    char name[16] = {};

    rsxrscene::NameOfNode(node, name, sizeof name);

    return !std::strcmp(name, kAltName);
}
}  // namespace

namespace rsxrasset {
uint8_t* PegSet(const Head& h) {
    uint8_t* head = Rsxr_SafeRead<uint8_t*>(h.guitar, kGuitarHead);

    return head ? Rsxr_SafeRead<uint8_t*>(head, rsxrhead::kHeadPegs) : nullptr;
}

void FindLocators(Head& h) {
    uint8_t* info = Rsxr_SafeRead<uint8_t*>(h.guitar, kGuitarInfo);
    // InstrumentInfo +8 is InvertGuitarStrings (CONFIRMED 0x58ABDB, profile +0x12). The stock binder picks
    // Locator_Invert_Peg_%d by it (0x59CA2B). +9 is lefty, +0x0A in-line.
    const bool invert = info && Rsxr_SafeRead<uint8_t>(info, kInfoInverted) != 0;

    for (int s = 0; s < kSegs + kExtra; ++s) {
        char name[32];

        std::snprintf(name, sizeof name, invert ? "Locator_Invert_Peg_%d" : "Locator_Peg_%d", s + 1);
        uint8_t* loc = FindByName(h.alt, name);

        if (s < kSegs) {
            h.altLoc[s] = loc;
            h.stockLoc[s] = nullptr;
        } else {
            h.altLocX[s - kSegs] = loc;
        }
    }
}

// The stock binder seats slots 6/7 on the first Locator_Peg_7/8 of the frame, which with two merged models may be the
// hidden one's. Every shown frame, a seated extra slot is moved to the shown model's locator.
void KeepExtraLocators(Head& h) {
    uint8_t* pegset = PegSet(h);
    if (!pegset) {
        return;
    }

    const unsigned count = Rsxr_SafeRead<uint16_t>(pegset, rsxrhead::kPegCount);

    for (int e = 0; e < kExtra && kSegs + e < int(count); ++e) {
        uint8_t* slot = rsxrhead::Slot(pegset, kSegs + e);

        if (h.altLocX[e] && Rsxr_SafeRead<uint8_t>(slot, 0) &&
            Rsxr_SafeRead<uint8_t*>(slot, rsxrhead::kSlotLocator) != h.altLocX[e]) {
            SetLocator(slot, h.altLocX[e]);
        }
    }
}

void SwapLocators(Head& h, bool toAlt) {
    uint8_t* pegset = PegSet(h);
    if (!pegset) {
        return;
    }

    const unsigned count = Rsxr_SafeRead<uint16_t>(pegset, rsxrhead::kPegCount);
    int n = 0;

    for (int e = 0; e < kExtra && kSegs + e < int(count); ++e) {
        uint8_t* slot = rsxrhead::Slot(pegset, kSegs + e);

        if (h.altLocX[e] && Rsxr_SafeRead<uint8_t>(slot, 0)) {
            SetLocator(slot, h.altLocX[e]);  // the binder's own choice
            ++n;
        }
    }

    for (int s = 0; s < kSegs && s < int(count); ++s) {
        uint8_t* slot = rsxrhead::Slot(pegset, s);
        if (!Rsxr_SafeRead<uint8_t>(slot, 0)) {
            continue;
        }

        if (toAlt) {
            if (!h.altLoc[s]) {
                continue;
            }

            if (!h.stockLoc[s]) {
                h.stockLoc[s] = Rsxr_SafeRead<uint8_t*>(slot, rsxrhead::kSlotLocator);
            }
            SetLocator(slot, h.altLoc[s]);
        } else {
            SetLocator(slot, h.stockLoc[s]);
        }

        ++n;
    }

    h.locSwapped = toAlt;

    if (RsxrLog_Upto(&g_head.logPegs, 8)) {
        float w7[3] = {};

        if (toAlt && h.altLocX[0]) {
            Rsxr_SafeCopyZero(w7, h.altLocX[0] + 0xA4, sizeof w7);
        }
        RsxrLog("assetload: guitar %p: %d peg locator(s) of PegSet %p moved to the %s model%s (%.3f, %.3f, %.3f)%s",
                h.guitar, n, pegset, toAlt ? "edited" : "stock",
                toAlt ? (h.altLocX[0] ? "; its Locator_Peg_7 (the 7th peg, the B letter) at world"
                                      : "; it has NO Locator_Peg_7")
                      : "",
                double(w7[0]), double(w7[1]), double(w7[2]),
                toAlt && h.altLocX[1] ? "; it has a Locator_Peg_8 (8-string model)" : "");
    }
}

void PlacePegs(Head& h) {
    uint8_t* pegset = PegSet(h);

    if (pegset && Rsxr_SafeRead<uint8_t>(pegset, rsxrhead::kPegLoaded)) {
        rsxrhead::GamePlacePegs(pegset, Rsxr_SafeRead<uint16_t>(pegset, rsxrhead::kPegCount));
    }
}

void InlinePegs(Head& h) {  // every frame while shown on a non-in-line frame
    uint8_t* pegset = PegSet(h);
    if (!pegset || !Rsxr_SafeRead<uint8_t>(pegset, rsxrhead::kPegLoaded)) {
        return;
    }

    int n = 0, swapped = 0;

    for (int s = 0; s < rsxrhead::kCapacity; ++s) {
        uint8_t* slot = rsxrhead::Slot(pegset, s);
        uint8_t* e = Rsxr_SafeRead<uint8_t>(slot, 0) ? Rsxr_SafeRead<uint8_t*>(slot, rsxrhead::kSlotEntity) : nullptr;
        if (!e || h.pegDone[s] == e) {
            continue;
        }

        ++n;

        h.pegDone[s] = e;  // also without a merged peg, logged once

        if (PegShowInline(e, true)) {
            ++swapped;
        }
    }

    if (n && RsxrLog_Upto(&g_head.logPegAlt, 6)) {
        RsxrLog("assetload: guitar %p (non-in-line frame, 3+3): %d of %d peg(s) of PegSet %p show the in-line peg%s",
                h.guitar, swapped, n, pegset,
                swapped ? ""
                        : " - none: peg_bakelite.nif has no merged rsxr_alt (see the "
                          "assetload peg line at its load)");
    }
}

void RestorePegs(Head& h) {
    uint8_t* pegset = PegSet(h);

    for (int s = 0; s < rsxrhead::kCapacity; ++s) {
        uint8_t* slot = pegset ? rsxrhead::Slot(pegset, s) : nullptr;
        uint8_t* e = slot ? Rsxr_SafeRead<uint8_t*>(slot, rsxrhead::kSlotEntity) : nullptr;

        if (e && h.pegDone[s] == e) {
            PegShowInline(e, false);
        }
        h.pegDone[s] = nullptr;
    }
}

// The 2+2 bass pegs are much bigger than the in-line ones and overlap at the in-line spacing, so an extended bass on a
// 2+2 frame draws them smaller (issue #501).
constexpr float kBassPairPegScale = 0.6f;
constexpr uint32_t kNodeScale = 0x7C;  // NiAVObject local scale, as Entity_SetScale 0x7AE2C0 writes it

// The peg entities of the first `count` slots at scale k, written only where it differs.
void ScalePegs(uint8_t* pegset, unsigned count, float k) {
    for (unsigned s = 0; s < count && s < unsigned(rsxrhead::kCapacity); ++s) {
        uint8_t* e = Rsxr_SafeRead<uint8_t*>(rsxrhead::Slot(pegset, int(s)), rsxrhead::kSlotEntity);
        uint8_t* root = e ? rsxrscene::EntityRoot(e) : nullptr;

        if (root && Rsxr_SafeRead<float>(root, kNodeScale) != k) {
            rsxrscene::SetEntityScale(e, k);
        }
    }
}

void BassPairPegs(Head& h) {  // every frame while shown on a 2+2 frame
    uint8_t* pegset = PegSet(h);

    if (pegset && Rsxr_SafeRead<uint8_t>(pegset, rsxrhead::kPegLoaded)) {
        ScalePegs(pegset, Rsxr_SafeRead<uint16_t>(pegset, rsxrhead::kPegCount), kBassPairPegScale);
    }
}
}  // namespace rsxrasset

// PGH1. Whether a peg mesh lies in a 3+3 clone part that PegShowInline hid. The pass draws its mesh list without
// checking the cull flag, so the hidden knob got the selected peg's glow.
extern "C" int __cdecl RsxrAsset_PegMeshHidden(const uint8_t* mesh) {
    const uint8_t* n = mesh;

    for (int depth = 0; n && depth < 16; ++depth) {
        const uint8_t* parent = Rsxr_SafeRead<const uint8_t*>(n, kParent);

        if (Rsxr_SafeRead<uint16_t>(n, kFlags) & 1) {
            bool hidden = IsAltNode(n);

            if (parent && !hidden) {
                EachChild(parent, [&](const uint8_t* c) {
                    hidden = c != n && IsAltNode(c);

                    return !hidden;
                });
            }

            if (hidden) {
                return 1;
            }
        }

        n = parent;
    }

    return 0;
}

// PGH1 0x5431DC in Rnd_StringRenderer_PegHighlightPass 0x543150, EBX = peg mesh, replaces `push 0x0E; fstp
// [ebp-0x10]`. A hidden mesh continues the loop at 0x54338A like the pass's own skips. ECX = index.
extern "C" __declspec(dllexport) void __cdecl Rsxr_Mid_PGH1(RsxrMid::Context& c) {
    if (RsxrAsset_PegMeshHidden(reinterpret_cast<const uint8_t*>(c.ebx))) {
        c.jump = kPGH1Skip;
    }
}
