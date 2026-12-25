#pragma once
#include "features/tuner/tuner8s_ids.generated.h"
#include "features/tuner/tuningname.h"
#include "model/objtable.h"
#include <cstdint>

// What the tuner hooks keep between calls. The exported g_rsxr_* globals stay separate, because the stubs and the
// emulator tests use them by name. Game thread only, except the name log and the name calls.

namespace rsxrtuner {
constexpr int kKeys = 4;       // offset arrays and autotune sessions kept at once
constexpr int kSessions = 32;  // four player slots plus room for tests and leaked objects
constexpr int kNameCalls = 8;  // open TJ and TU calls
constexpr int kSessionCopies = RSXR_TU8S_COUNT;
constexpr int kFirstLabel = 4;  // the first string whose precision tuner label can be ours

// What TK read for one offset array. TS and TN use it.
struct Key {
    bool found;
    int t6;
    double raw;
    bool found7 = false;  // RsxrString7 is present too
    int t7 = 0;
    int bass = 0;  // 5 or 6 for an extended bass
};

struct Auto {  // tuner_autotune state of one session
    uint8_t* session;
    uint32_t tick;
    int cur;
};

// An open TJ or TU call. Pre fills it and Post uses it.
struct NameCall {
    bool used;
    uint32_t previous;
    void* raw;
    void* disp;
    int cents;
    bool extended;  // TU: TUT saw an extended tuning
    int t[8];
    bool eight = false;
    int bass = 0;          // 5 or 6 for an extended bass
    int labelStrings = 0;  // TU: the string count for the arrangement label, 0 = stock label
};

struct Target {
    int count;
    int offsets[6];
    int extra[2];
    int bass;
};

// One registered session. Reset() keeps the labels, because g_rsxr_tu8_labels may still point at them.
struct SessionSlot {
    const uint8_t* session;
    char label[8 - kFirstLabel][4];  // labels of strings 4..7, per session for co-op
    bool failed;                     // the failure is already logged
    Target pending;                  // a refused target, retried at the next method call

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
    // By offset array. A full table replaces entries in turn, so two players' tuners never share one. Sharing made
    // P1's tuner lose its extended name in co-op.
    rsxr::ObjTable<const int*, Key, kKeys> keys;
    Auto autos[kKeys];
    bool guitarKeySeen;
    uint32_t guitarKeyTick;
    SessionSlot slots[kSessions];
    int sessionLogs;
    // Passed from TS8SN1 to TS8SN2.
    uint32_t soundString = 0xFFFFFFFF;
    const uint8_t* soundSession;
    // Copies and trampolines of the GuitarStrings readers and the session methods.
    uintptr_t readerCopy[3], readerTramp[3];
    uintptr_t sessCopy[kSessionCopies], sessTramp[kSessionCopies];
    // The name log writes each line once. nameSeen holds FNV-1a hashes of the last 64 lines.
    rsxrtn::Config names;
    volatile long nameLogs;
    uint32_t nameSeen[64];
    long nameSeenNext;
    // Mode 0 entry, ECX = submode, stack = session, ret 4. A September 2022 address, mapped with Rsxr_GameVA.
    uintptr_t enterCheck = 0x5AFAE0;
    // Game functions that read a player's profile, set at startup. September 2022 addresses, mapped with Rsxr_GameVA.
    // 0 = none, and then nobody counts as emulated.
    uintptr_t profileFlag = 0, guitarClass = 0;
    uintptr_t stockLabels[6 - kFirstLabel] = {};  // the game's labels of strings 4 and 5
};

extern State g_state;
}  // namespace rsxrtuner
