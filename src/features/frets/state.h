#pragma once
#include "features/frets/frets.h"
#include "model/objtable.h"
#include <unordered_map>

namespace rsxrfretglue {
// Per Rnd_Guitar. A full table replaces its entries in turn.
struct GuitarState {
    bool applied;    // bars re-placed by F1 or F2 since the last stock transform
    int floorMoved;  // spacings moved by this transform; -1 = floor not ready yet
    int verify;      // N5 frames until the node read-back, 0 = none
};

struct GlowBar {
    const uint8_t* obj;
    float k;
};

struct State {
    // Guards the guitar table for hook callbacks and overlay statistics.
    rsxr::ObjTable<const void*, GuitarState, rsxrfrets::kMaxGuitars> guitars;
    volatile long spin = 0;

    // Log gates use interlocked operations, no table lock.
    volatile long logApply = 0, logF1 = 0, logVerify = 0, logFail = 0;
    volatile long logFloor = 0, logInlay = 0;
    volatile long logGlow = 0, logGlowBar = 0;

    // Pending glow pieces, five per glow, owned by the game thread and song setup without a lock.
    GlowBar glowBars[20] = {};
    int glowNext = 0;
    // FRG4 records two bars per note at note setup, seconds before the hit, so many stay pending. Keyed by bar
    // object, so no fixed size can overflow. FRG2 erases scaled bars and song setup clears the rest.
    std::unordered_map<const uint8_t*, float> noteBars;
    volatile long logNoteGlow = 0;
};

extern State g_state;
}  // namespace rsxrfretglue
