#pragma once
#include "features/frets/frets.h"
#include "model/objtable.h"
#include <unordered_map>

namespace rsxrfretglue {
// Per Rnd_Guitar. A full table replaces its entries in turn.
struct GuitarState {
    bool applied;    // bars re-placed and scaled (by F1 or F2) and not restored since
    int floorMoved;  // spacings moved by this transform; -1 = floor not ready yet
    float halfLen;   // the fret_halflen of that apply (overlay: a change re-applies)
    int verify;      // N5 frames until the node read-back (0 = none pending)
};

struct GlowBar {
    const uint8_t* obj;
    float k;
};

struct State {
    // spin guards the guitar table for hook callbacks and overlay statistics.
    rsxr::ObjTable<const void*, GuitarState, rsxrfrets::kMaxGuitars> guitars;
    volatile long spin = 0;

    // Hook callbacks and song setup access log gates through interlocked operations; no table lock.
    volatile long logApply = 0, logF1 = 0, logVerify = 0, logFail = 0;
    volatile long logFloor = 0, logInlay = 0;
    volatile long logGlow = 0, logGlowBar = 0;

    // Game-thread FRG1/FRG2/FRG3 and song setup own the pending glow pieces and replacement cursor; no lock. Five per
    // glow (box and four bars); a few glows can be pending at once.
    GlowBar glowBars[20] = {};
    int glowNext = 0;
    // FRG4 records two bars for every single note when the note is set up (Rnd_SingleNote_Build), which can be seconds
    // before it is hit, so a dense chart keeps many pending; a missed note's bars are never shown. Keyed by the bar
    // object, so no fixed size can be outrun (#591): FRG2 erases a bar when it scales it, a bar object the game
    // allocates again at the same address replaces the old entry, and song setup clears the rest.
    std::unordered_map<const uint8_t*, float> noteBars;
    volatile long logNoteGlow = 0;
};

extern State g_state;
}  // namespace rsxrfretglue
