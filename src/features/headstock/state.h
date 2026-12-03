#pragma once
#include "features/headstock/assetload.h"
#include "features/headstock/assetload_head.h"
#include "features/headstock/pegset.h"
#include <windows.h>
#include <cstdint>

// Headstock runtime state: one instance (g_head, hooks.cpp). The asset paths are in ConfigState (assetload_config.h /
// assetload_config.cpp).
namespace rsxrhead {
// The index of a hand in the per-hand arrays (HandState, rsxrasset::HandFiles).
constexpr int kRight = 0;
constexpr int kLeft = 1;

// One hand's self-build state, indexed by kRight / kLeft.
struct HandState {
    // Startup writes before hooks; loader threads then read without a lock.
    // selfbuild=1 and no usable model: build from the stock assets on the first frame load.
    bool sbWanted;
    bool sbBassStale;  // bass models built from an older package
    // Startup initializes; loader fallback writes interlocked, PSL1 reads it volatile.
    // Locator_Peg_1..n capacity: 7 when the 8-peg model falls back to the 7-peg one.
    volatile long modelPegs = 7;
    // Loader threads claim / publish the guitar build (and rsxrasset::HandFiles::fileMain) interlocked.
    volatile long sbState;  // 0 untried, 1 running, 2 succeeded, 3 failed
    // Resource-loader threads claim / publish the bass build interlocked.
    volatile long sbBass;
};

struct Width {
    uint8_t* guitar;
    uint8_t* root;
    float stock[9];
    float applied;
};

struct State {
    // Counters since startup (PSC1 / PSL2 run on resource-loader jobs: interlocked).
    volatile long ctors, loads7, active7;
    // Game / loader thread log limits: interlocked by RsxrLog_Upto, reset at song setup.
    volatile long logCtor, logLoad, logRaise, logNoSlot;
    // Loader threads publish; game thread consumes. LoadRing guards records with its per-entry spin locks.
    LoadRing loads;

    // Game thread: per-guitar model, and width caches (no lock).
    rsxrasset::Head heads[rsxr::kMaxGuitars];
    Width width[rsxr::kMaxGuitars];
    const uint8_t* lastLetterInfo;
    int lastLetterResult = -1;
    unsigned colourLogs;
    // Game thread; the peg-swap flag retains its interlocked write and volatile reads.
    volatile long pegSwapEver;
    // Game thread log limits, retaining interlocked RsxrLog_Upto updates.
    volatile long logNoAlt, logFrame, logLetters;
    volatile long logPegs, logPegAlt, logBind, logSeg7, logLayer, logWidth;

    HandState hands[2];
    // Startup writes before hooks; loader threads then read without a lock.
    bool sbBass;                           // selfbuild=1 and headstocks on: a bass frame without models builds them
    float wood = rsxrasset::kDefaultWood;  // model wood colour texture brightness

    // Resource-loader threads: interlocked log limits (no additional lock).
    volatile long logSeen, logMerged, logMissing, logFail, logLayout, logTex;
    // Resource-loader threads claim / publish the shared build through interlocked operations.
    volatile long sbShared;
    // Resource-loader threads: temporary-file sequence incremented interlocked.
    volatile long buildSequence;
    // Resource-loader threads: shared DDS fault snapshot, unguarded as before; ddsDead is set interlocked.
    DWORD ddsFaultCode;
    uintptr_t ddsFaultAt;
    // First handler fault skips AdapterDtor and may leave a game lock held: never call the handler again.
    volatile long ddsDead;
};

extern State g_head;
}  // namespace rsxrhead
