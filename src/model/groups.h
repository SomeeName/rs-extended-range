#pragma once
#include "platform/hooktable.h"

// Feature groups for failure isolation. A failing site disables only its own group, but a Core failure aborts patching.
enum class RsxrFeature {
    Core,
    Colours,
    Pegs,
    Strings,
    Fretgrid,
    Pitch,
    Nextgrid,
    Diagrams,
    Private,
    Diag,
    Publish,
    Chords,
    Tuner,
    Psarc,
    Clite,
    Glow,
    MenuLoad,
    Tones,
    TuningFilter,       // TFLL, TFLM and the two calls they use
    ArrangementLabels,  // LBREC, LBSA, LBNSP and the lookup X_TNUUID
    SongLoad,           // the crash while a song loads
    Count
};

constexpr RsxrGroup Rsxr_Group(RsxrFeature f) {
    return RsxrGroup(f);
}

const char* Rsxr_FeatureName(RsxrFeature f);
// The native 7-string unit has no legacy fallback, so a member failing at startup leaves the game stock.
// A loss at runtime only clears the switches the stubs read.
bool Rsxr_IsSevenUnit(RsxrFeature f);
