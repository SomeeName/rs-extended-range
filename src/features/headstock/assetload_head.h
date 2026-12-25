#pragma once
#include "features/headstock/pegset.h"
#include <cstdint>

// Per-guitar state of the extended headstock model, game thread, and the segment and peg steps.
namespace rsxrasset {
constexpr int kSegs = 6;                // stock segments, param objects at Rnd_Headstock +0x20 + s*4
constexpr int kExtra = 2;               // strings past six, string_size_7/8 and Locator_Peg_7/8
constexpr uint32_t kHeadLoaded = 0x18;  // u8 loaded flag per segment (0x58E090)
constexpr uint32_t kHeadParams = 0x20;
constexpr uint32_t kColourRgb = 0x14;  // g_diffuseColor RGB floats (0x7AF860)

struct Head {
    uint8_t* guitar;
    uint8_t* root;
    uint8_t* alt;   // the rsxr_alt clone, nullptr if none
    bool altFewer;  // alt is rsxr_alt5, the model for one string fewer
    bool bass;      // a bass, segment names count - s + 6
    uint8_t* sibs[8];
    int nsibs;
    bool applied;
    bool bound;  // the param objects point at the alt's segments
    int frames;
    uint8_t* stockSeg[kSegs];  // slot s -> string_size_<6-s>
    uint8_t* altSeg[kSegs];
    uint8_t* segX[kExtra];         // nullptr when not in the model
    uintptr_t paramsX[kExtra][9];  // our param holders, stock layout
    uintptr_t altHold[kSegs][9];
    uintptr_t stockHold[kSegs][9];  // one reference each, ours
    bool segOk[kSegs];
    uint8_t loadedWas[kSegs];  // loaded flags PointParams(toAlt) replaced
    bool pointed;
    uint8_t* stockLoc[kSegs];  // PegSet slot s: Locator_Peg_<s+1> or _Invert_
    uint8_t* altLoc[kSegs];
    uint8_t* altLocX[kExtra];  // PegSet slots 6 / 7
    bool locSwapped;
    bool onNonInline;                       // not the in-line frame (3+3)
    uint8_t* pegDone[rsxrhead::kCapacity];  // peg entities whose clone shows the merged in-line peg
    bool rsmodsHidden;
};

void FindSegments(Head& h);
void BindAlt(Head& h);        // once per frame instance
void ReleaseParams(Head& h);  // before rebind or slot removal
void PointParams(Head& h, bool toAlt);
void ColourExtra(Head& h, int e);  // follows its string's color without native strings
// Every edited-model segment gets the draw layer of the stock slot-0 segment (issues #23 and #623).
void LayerSegments(Head& h, const uint8_t* info);

// Extra segment e shows only on a guitar built with more than 6 + e strings.
inline bool ExtraShown(int e, unsigned strings) {
    return strings > unsigned(kSegs + e);
}

// The edited bass model's segment for string s. E A D G are string_size_10 .. 7, the low B (string 4) is
// string_size_11 and the high C (string 5) string_size_6, as rsxr-headstock names them.
inline int BassSegName(int s) {
    return s == 4 ? 11 : s == 5 ? 6 : 10 - s;
}

uint8_t* PegSet(const Head& h);  // nullptr before the head has one
void FindLocators(Head& h);
void SwapLocators(Head& h, bool toAlt);
void KeepExtraLocators(Head& h);  // every shown frame, seated extra slots follow the shown model
void PlacePegs(Head& h);
void InlinePegs(Head& h);  // 3+3, the in-line peg in an extended guitar's peg clones
void RestorePegs(Head& h);
void BassPairPegs(Head& h);  // a 2+2 extended bass's big pegs drawn smaller
}  // namespace rsxrasset
