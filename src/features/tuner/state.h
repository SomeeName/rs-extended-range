#pragma once
#include "features/tuner/tuner8s_ids.generated.h"
#include "features/tuner/tuningname.h"
#include "model/objtable.h"
#include <cstdint>

// The tuner feature's state (internal): everything its hooks keep between calls, in one place. The exported
// g_rsxr_* switches and game references stay separate globals (the stubs and the emulator tests address them by name).
// Game thread only, except the tuning-name log (interlocked) and calls (thread-local).

namespace rsxrtuner {
constexpr int kKeys = 4;       // TK offset arrays / autotune sessions kept at once
constexpr int kSessions = 32;  // registered sessions: four player slots, room for test owners and dtor-flag-0 objects
constexpr int kNameCalls = 8;  // open tuning-name calls (TJ / TU), a handful at most at a time
constexpr int kSessionCopies = RSXR_TU8S_COUNT;  // tools/gen_tuner8s.py

// TK results per offset array (menu+1B8h / +1D0h), consumed by TS and TN.
struct Key {
    bool found;
    int t6;
    double raw;
    bool found7 = false;  // RsxrString7 (the 8th string) next to RsxrString6
    int t7 = 0;
    int bass = 0;  // 5 / 6: RsxrString4 (+ RsxrString5) instead of RsxrString6, an extended bass
};

struct Auto {  // [debug] tuner_autotune per session
    uint8_t* session;
    uint32_t tick;
    int cur;
};

// An open tuning-name call (TJ / TU): Pre fills one, Post consumes it.
struct NameCall {
    bool used;
    uint32_t previous;
    void* raw;
    void* disp;  // TJ display output / TU output
    int cents;
    bool extended;  // TU: TUT saw an extended Tuning (7 / 8 strings or a 5 / 6-string bass)
    int t[8];       // the offsets of string0..5, RsxrString6 and RsxrString7
    bool eight = false;
    int bass = 0;  // 5 / 6: an extended-bass Tuning (RsxrString4 / RsxrString5), t[0..5] its offsets
};

struct Target {
    int count;
    int offsets[6];
    int extra[2];
    int bass;
};

// One registered grown session (hooks_session.cpp). Reset() starts a slot for a new session or clears it. It keeps
// the labels, because g_rsxr_tu8_labels may still point at them.
struct SessionSlot {
    const uint8_t* session;
    char label[2][4];  // the extra strings' labels ("B", "F#", ...); co-op: each player's tuner keeps its own
    bool failed;       // the "could not be made native" line is already logged
    Target pending;    // a refused conversion retains the full TS target until its next method dispatch

    void Reset(const uint8_t* s) {
        session = s;
        failed = false;
        pending = Target{};
    }
};

struct NameCalls {
    NameCall entries[kNameCalls];
    uint32_t top;
};

extern thread_local NameCalls g_nameCalls;

struct State {
    // hooks.cpp
    // By offset array. A full table replaces its entries in turn: two players' tuners in a row must not share an
    // entry (co-op: P2's write evicted P1's key, P1's tuner lost its 7/8-string name).
    rsxr::ObjTable<const int*, Key, kKeys> keys;
    Auto autos[kKeys];
    bool guitarKeySeen;  // a guitar's target was read (TK), at guitarKeyTick
    uint32_t guitarKeyTick;
    // hooks_session.cpp: the registered grown sessions and the session log count
    SessionSlot slots[kSessions];
    int sessionLogs;
    // hooks_methods.cpp: TS8SN1 -> TS8SN2 (game thread, one call)
    uint32_t soundString = 0xFFFFFFFF;
    const uint8_t* soundSession;
    // hooks_copies.cpp: GuitarStrings reader copies (TU8H / TU8C / TU8A) and session method copies (TS8*) with their
    // trampolines (the stock entry bytes + jmp back)
    uintptr_t readerCopy[3], readerTramp[3];
    uintptr_t sessCopy[kSessionCopies], sessTramp[kSessionCopies];
    // hooks_names.cpp: [tuner] names config, the log (each distinct line once: FNV-1a hashes of the last 64), open
    // calls live in g_nameCalls on each calling thread
    rsxrtn::Config names;
    volatile long nameLogs;
    uint32_t nameSeen[64];
    long nameSeenNext;
    // Mode 0 entry (ECX = submode, stack = session, ret 4), a September 2022 address: Rsxr_GameVA at the call.
    uintptr_t enterCheck = 0x5AFAE0;
};

extern State g_state;
}  // namespace rsxrtuner
