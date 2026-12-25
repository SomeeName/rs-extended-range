#pragma once
#include "features/headstock/assetload.h"
#include "features/headstock/assetload_head.h"
#include "features/headstock/pegset.h"
#include <windows.h>
#include <cstdint>

// Headstock runtime state, one instance (g_head). The asset paths are in ConfigState.
namespace rsxrhead {
constexpr int kRight = 0;
constexpr int kLeft = 1;

// One hand's self-build state.
struct HandState {
    // Startup writes these before hooks, loader threads read them without a lock. sbWanted builds from stock assets.
    bool sbWanted;
    bool sbBassStale;  // bass models built from an older package
    // Locator_Peg_1..n capacity, 7 when the 8-peg model fell back. Loader writes interlocked, PSL1 reads it.
    volatile long modelPegs = 7;
    // Loader threads claim and publish the builds interlocked.
    volatile long sbState;  // 0 untried, 1 running, 2 succeeded, 3 failed
    volatile long sbBass;
};

struct Width {
    uint8_t* guitar;
    uint8_t* root;
    float stock[9];
    float applied;
};

struct State {
    // Counters since startup, interlocked because PSC1 and PSL2 run on loader jobs.
    volatile long ctors, loads7, active7;
    // Log limits, reset at song setup.
    volatile long logCtor, logLoad, logRaise, logNoSlot;
    // Loader threads publish, the game thread consumes.
    LoadRing loads;

    // Game thread only, no lock.
    rsxrasset::Head heads[rsxr::kMaxGuitars];
    Width width[rsxr::kMaxGuitars];
    const uint8_t* lastLetterInfo;
    int lastLetterResult = -1;
    unsigned colourLogs;
    volatile long logNoAlt, logFrame, logLetters;
    volatile long logPegs, logPegAlt, logBind, logSeg7, logLayer, logWidth;

    HandState hands[2];
    // Startup writes these before hooks, loader threads read them without a lock.
    bool sbBass;                           // selfbuild=1, a bass frame builds missing models
    float wood = rsxrasset::kDefaultWood;  // wood texture brightness

    // Loader threads, interlocked.
    volatile long logSeen, logMerged, logMissing, logFail, logLayout, logTex;
    volatile long sbShared;
    volatile long buildSequence;
    // Loader threads. The DDS fault snapshot is unguarded, ddsDead is set interlocked.
    DWORD ddsFaultCode;
    uintptr_t ddsFaultAt;
    // The first handler fault may leave a game lock held, so the handler is never called again.
    volatile long ddsDead;
};

extern State g_head;
}  // namespace rsxrhead
