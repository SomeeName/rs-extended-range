#include "features/fretgrid/fretgrid.h"
#include "features/pitch/pitch.h"
#include "features/strings/strings.h"
#include "features/tuner/hooks.h"
#include "features/tuner/state.h"
#include "features/tuner/tuner.h"
#include "model/instrument.h"
#include "model/tuning.h"
#include "platform/build.h"
#include "platform/log.h"
#include "platform/safecopy.h"
#include "platform/seh.h"
#include <windows.h>
#include <algorithm>
#include <cstdio>
#include <cstring>

// Lifetime and target of the native tuner session. It registers the grown 0x380 sessions, moves the arrays into the
// tail at TS, and makes stock sessions native when their guitar has 7 or 8 strings. Game thread only.

extern "C" __declspec(dllexport) uintptr_t g_rsxr_native_tuner = 0;
extern "C" __declspec(dllexport) uintptr_t g_rsxr_tu8_labels[8] = {};

void RsxrTuner8_Configure() {
    g_rsxr_native_tuner = 1;
}

namespace {
using rsxrtuner::g_state;
using rsxrtuner::kSessions;
using rsxrtuner::UncheckedField;
using rsxrtuner::UncheckedRead;

// InstrumentInfo of the session's guitar (+0x2C -> +0x24), or null. Callers guard with SEH.
const uint8_t* SessionInfo(const uint8_t* session) {
    const uint8_t* g = UncheckedRead<uint8_t*>(session, rsxrtu::kGuitar);

    return g ? UncheckedRead<uint8_t*>(g, rsxrtu::kGuitarInfo) : nullptr;
}

// InstrumentInfo +0 is 2 for a bass, also in Emulated Bass.
bool GuitarIsBass(const uint8_t* session) {
    if (!session) {
        return false;
    }

    __try {
        const uint8_t* info = SessionInfo(session);

        return info && rsxr::IsBassKind(UncheckedRead<uint8_t>(info, rsxr::kInfoKind));
    } __except (Rsxr_FaultFilter(GetExceptionCode())) {
        return false;
    }
}
}  // namespace

void rsxrtuner::Log(const char* fmt, const uint8_t* session, int a, int b, int c) {
    constexpr int kMaxLogs = 300;  // session lines per run

    if (g_state.sessionLogs >= kMaxLogs) {
        return;
    }

    ++g_state.sessionLogs;
    RsxrLog(fmt, session, a, b, c);
}

// ---- the session registry ----
namespace {
// Registry slot of a session, or -1.
int SlotOf(const uint8_t* session) {
    if (!session) {
        return -1;
    }

    for (int slot = 0; slot < kSessions; ++slot) {
        if (g_state.slots[slot].session == session) {
            return slot;
        }
    }

    return -1;
}

// Registry slot of a registered grown session with the magic, or -1. Callers guard with SEH.
int GrownSlot(const uint8_t* session) {
    const int slot = SlotOf(session);

    return slot >= 0 && UncheckedRead<uint32_t>(session, rsxrtu::kMagicOff) == rsxrtu::kMagic ? slot : -1;
}
}  // namespace

extern "C" int __cdecl RsxrTuner8_HasSession(const uint8_t* session) {
    return SlotOf(session) >= 0 ? 1 : 0;
}

extern "C" void __cdecl RsxrTuner8_InitSession(uint8_t* session) {
    if (!session) {
        return;
    }

    // Only TU8INIT calls this, right after the 0x380 allocation. Never probe past an unregistered stock object.
    bool registered = RsxrTuner8_HasSession(session) != 0;

    if (!registered) {
        for (int slot = 0; slot < kSessions; ++slot) {
            if (!g_state.slots[slot].session) {
                g_state.slots[slot].Reset(session);
                rsxrtuner::ForgetAutotune(session);
                registered = true;
                break;
            }
        }
    }

    if (!registered) {
        RsxrLog("tuner8: session registry exhausted - no tail initialized");
        return;
    }

    // Nothing reads the tail until TS makes the session native and fills it.
    std::memset(session + rsxrtu::kStockSize, 0, rsxrtu::kSessionSize - rsxrtu::kStockSize);

    for (int s = 0; s < 8; ++s) {
        reinterpret_cast<int32_t*>(session + rsxrtu::kLastPick)[s] = -2;  // as 5AE0E9
    }

    *reinterpret_cast<uint32_t*>(session + rsxrtu::kMagicOff) = rsxrtu::kMagic;
}

extern "C" uint32_t __cdecl RsxrTuner8_FreeSessionSize(uint8_t* session) {
    const int slot = SlotOf(session);

    if (slot >= 0) {
        g_state.slots[slot].Reset(nullptr);
        return rsxrtu::kSessionSize;
    }

    return rsxrtu::kStockSize;
}

// ---- native sessions ----
extern "C" int __cdecl RsxrTuner8_IsNative(const uint8_t* session) {
    if (!RsxrTuner8_HasSession(session)) {
        return 0;
    }

    return UncheckedRead<uint32_t>(session, rsxrtu::kMagicOff) == rsxrtu::kMagic &&
                   UncheckedRead<uint8_t>(session, rsxrtu::kNative)
               ? 1
               : 0;
}

uint8_t rsxrtuner::Count(const uint8_t* session) {
    return UncheckedRead<uint8_t>(session, rsxrtu::kCount);
}

uint8_t rsxrtuner::Tuned(const uint8_t* session) {
    return UncheckedRead<uint8_t>(session, rsxrtu::kTuned);
}

int rsxrtuner::LowestOpen(const uint8_t* session) {
    const int n = Tuned(session);
    int low = 127;

    for (int s = 0; s < n && s < 8; ++s) {
        low = (std::min)(low, UncheckedRead<int>(session, rsxrtu::kOpen + 4 * s));
    }

    return low;
}

void rsxrtuner::SetLabels(const uint8_t* session) {  // game thread, from SelectString and TS
    const int slot = SlotOf(session);

    if (slot < 0) {
        return;
    }

    const bool bass = UncheckedRead<uint8_t>(session, rsxrtu::kExtendedBass) != 0;

    for (int s = kFirstLabel; s < 8; ++s) {
        const int k = s - kFirstLabel;

        // The game's own text is for a guitar's B and high e, which a bass doesn't have.
        if (s < 6 && !bass) {
            g_rsxr_tu8_labels[s] = g_state.stockLabels[k];
            continue;
        }

        char* label = g_state.slots[slot].label[k];
        const int midi = UncheckedRead<int>(session, rsxrtu::kOpen + 4 * s);

        std::snprintf(label, sizeof g_state.slots[0].label[0], "%s", rsxrtu::NoteName(midi));
        g_rsxr_tu8_labels[s] = reinterpret_cast<uintptr_t>(label);
    }
}

bool rsxrtuner::SessionKey(const int* offs, Key* out) {
    for (const SessionSlot& slot : g_state.slots) {
        const uint8_t* s = slot.session;

        if (!s || reinterpret_cast<const uint8_t*>(offs) != s + rsxrtu::kStockOff || !RsxrTuner8_IsNative(s)) {
            continue;
        }

        const int n = Count(s);

        *out = Key{};

        if (UncheckedRead<uint8_t>(s, rsxrtu::kExtendedBass)) {
            out->bass = n;
        } else {
            out->found = n >= 7;
            out->found7 = n >= 8;
            out->t6 = out->found ? UncheckedRead<int>(s, rsxrtu::kOffsets + 4 * 6) : 0;
            out->t7 = out->found7 ? UncheckedRead<int>(s, rsxrtu::kOffsets + 4 * 7) : 0;
            out->raw = out->t6;
        }

        return true;
    }

    return false;
}

int RsxrTuner8_WrongEntries(RsxrWrongEnt* out, int max) {
    int n = 0;

    for (const rsxrtuner::SessionSlot& slot : g_state.slots) {
        const uint8_t* s = slot.session;

        if (s && n < max && RsxrTuner8_IsNative(s)) {
            out[n++] = RsxrWrongEnt{const_cast<uint8_t*>(s), rsxrtuner::WrongThreshold(rsxrtuner::LowestOpen(s))};
        }
    }

    return n;
}

namespace {
// Copies values and moves entity pointers, so each pointer has exactly one owner.
void Migrate(uint8_t* session) {
    for (int s = 0; s < 6; ++s) {
        UncheckedField<int>(session, rsxrtu::kOpen + 4 * s) = UncheckedRead<int>(session, rsxrtu::kStockOpen + 4 * s);
        UncheckedField<int>(session, rsxrtu::kOffsets + 4 * s) = UncheckedRead<int>(session, rsxrtu::kStockOff + 4 * s);
        UncheckedField<float>(session, rsxrtu::kPeaks + 4 * s) =
            UncheckedRead<float>(session, rsxrtu::kStockPeaks + 4 * s);
        UncheckedField<int>(session, rsxrtu::kLastPick + 4 * s) =
            UncheckedRead<int>(session, rsxrtu::kStockLast + 4 * s);

        for (int k = 0; k < 2; ++k) {
            uint32_t& from = UncheckedField<uint32_t>(session, rsxrtu::kStockLetters + 8 * s + 4 * k);

            UncheckedField<uint32_t>(session, rsxrtu::kLetters + 8 * s + 4 * k) = from;
            from = 0;
        }

        uint32_t& pick = UncheckedField<uint32_t>(session, rsxrtu::kStockPicks + 4 * s);

        UncheckedField<uint32_t>(session, rsxrtu::kPicks + 4 * s) = pick;
        pick = 0;
    }

    for (int s = 6; s < 8; ++s) {
        UncheckedField<float>(session, rsxrtu::kPeaks + 4 * s) = 0.0f;
        UncheckedField<int>(session, rsxrtu::kLastPick + 4 * s) = -2;
        UncheckedField<uint32_t>(session, rsxrtu::kLetters + 8 * s) = 0;
        UncheckedField<uint32_t>(session, rsxrtu::kLetters + 8 * s + 4) = 0;
        UncheckedField<uint32_t>(session, rsxrtu::kPicks + 4 * s) = 0;
    }
}

// Whether a session can go native now. The copies read GuitarStrings main[8] (+0x40) and the native count, and
// TS8PKS and TS8PKP use the native FretGrid row stride. Logs a refusal.
bool CanGoNative(const uint8_t* session, const uint8_t* guitar, bool was, int n) {
    // The guitar must have a native GuitarStrings. Every guitar built with native_strings=1 has one.
    if (guitar && !rsxrgs::IsNative(UncheckedRead<uint8_t*>(guitar, rsxr::kGuitarStrings)) && !was) {
        rsxrtuner::Log("tuner8: session %p guitar %08X has no native GuitarStrings - %d-string target -> stock tuner",
                       session, int(reinterpret_cast<uintptr_t>(guitar)), n);
        return false;
    }

    // Wait until the deferred FretGrid layout is written. Until then the session stays on the stock tuner.
    if (!was && rsxrfg::RowStride() != rsxrfg::kRowNative) {
        rsxrtuner::Log("tuner8: session %p - FretGrid layout not written yet - %d-string target -> stock tuner",
                       session, n);
        return false;
    }

    return true;
}

// What a session tunes.
struct Plan {
    int strings;        // strings on the headstock
    int tuned;          // strings the tuner asks for
    int firstBassNote;  // slots from here to 5 hold bass notes, all others guitar notes
    bool extendedBass;
};

// Fills the open notes and offsets of all eight slots, the counts, the order and the native flag.
void WriteTarget(uint8_t* session, const int* offs, const int extra[2], const Plan& plan) {
    int open[8], off[8];

    rsxrtu::Targets(offs, extra, open, off);

    for (int s = plan.firstBassNote; s < 6; ++s) {
        open[s] = rsxr::kBassOpenMidi[s] + off[s];
    }

    for (int s = 0; s < 8; ++s) {
        UncheckedField<int>(session, rsxrtu::kOpen + 4 * s) = open[s];
        UncheckedField<int>(session, rsxrtu::kOffsets + 4 * s) = off[s];
    }

    UncheckedField<uint8_t>(session, rsxrtu::kCount) = uint8_t(plan.strings);
    UncheckedField<uint8_t>(session, rsxrtu::kTuned) = uint8_t(plan.tuned);
    UncheckedField<uint8_t>(session, rsxrtu::kExtendedBass) = plan.extendedBass ? 1 : 0;
    rsxrtu::Order(plan.tuned, session + rsxrtu::kOrder, plan.extendedBass);
    UncheckedField<uint8_t>(session, rsxrtu::kNative) = 1;
}

// n is the string count of the song's keys, 6 without any. On an extended bass the count the bass was built with wins,
// and the song's bass count is used while no guitar is bound yet.
//
// In Emulated Bass a guitar plays strings 0..3 an octave higher, so those four get the guitar notes, like in the game's
// own function 0x5AF200. The low B and high C keep their peg letters, but the tuner doesn't ask for them.
Plan MakePlan(const uint8_t* session, int n, int bassStrings, unsigned built) {
    const bool bassGuitar = GuitarIsBass(session);
    const bool builtExtended = bassGuitar && rsxr::IsExtendedBass(built);
    Plan plan{n, n, 6, rsxr::IsExtendedBass(bassStrings) || builtExtended};

    if (plan.extendedBass) {
        plan.strings = builtExtended ? int(built) : bassStrings;
    } else if (bassGuitar && n <= 6) {
        plan.strings = rsxr::kStockBassStrings;
    } else {
        return plan;
    }

    const bool emulated = rsxrtuner::EmulatesBass(UncheckedRead<uint32_t>(session, rsxrtu::kPlayer));

    plan.tuned = emulated ? int(rsxr::kStockBassStrings) : plan.strings;
    plan.firstBassNote = emulated ? int(rsxr::kStockBassStrings) : 0;

    return plan;
}

// Keeps the target in pending until the next method call. Returns false when the arrays can't be read.
bool KeepPending(rsxrtuner::Target& pending, const int* offs, const int extra[2], int n, bool extBass) {
    if (!Rsxr_SafeCopyZero(pending.offsets, offs, sizeof pending.offsets) ||
        !Rsxr_SafeCopyZero(pending.extra, extra, sizeof pending.extra)) {
        return false;
    }

    pending.count = n;
    pending.bass = extBass ? n : 0;

    return true;
}
}  // namespace

bool RsxrTuner8_Apply(uint8_t* session, const int* offs, int n, const int extra[2], int bassStrings) {
    if (!session || !offs || (!g_rsxr_native_tuner && !RsxrTuner8_IsNative(session))) {
        return false;
    }

    __try {
        const int slot = GrownSlot(session);

        if (slot < 0) {
            if (n > 6 || bassStrings) {
                rsxrtuner::Log(
                    "tuner8: session %p is not a grown 380h session - %d-string target (extended bass %d) -> "
                    "stock tuner",
                    session, n, bassStrings);
            }

            return false;
        }

        const bool was = UncheckedRead<uint8_t>(session, rsxrtu::kNative) != 0;
        auto& pending = g_state.slots[slot].pending;

        pending = rsxrtuner::Target{};
        const unsigned built = RsxrTuner8_GuitarCount(session);
        // Made before Migrate, so a fault while reading the guitar leaves the session untouched.
        const Plan plan = MakePlan(session, n, bassStrings, built);

        n = plan.strings;
        // A 6-string target on a stock session runs the game's code, unless the guitar has 7 or 8 strings.
        // The stock methods loop to the string count over six-slot arrays.
        if (!rsxrtu::GoesNative(n, was, plan.extendedBass ? unsigned(n) : built, plan.extendedBass)) {
            return false;
        }

        if (n < 1 || n > 8) {
            return false;
        }

        if (!KeepPending(pending, offs, extra, n, plan.extendedBass) ||
            !CanGoNative(session, UncheckedRead<uint8_t*>(session, rsxrtu::kGuitar), was, n)) {
            return false;
        }

        if (n <= 6 && !was) {
            rsxrtuner::Log("tuner8: session %p - %d-string target on a guitar built with %d strings -> native session",
                           session, n, int(built));
        }

        if (!was) {
            Migrate(session);
        }
        WriteTarget(session, offs, extra, plan);
        pending = rsxrtuner::Target{};
        rsxrtuner::SetLabels(session);
        RsxrTuner_Refresh();
        rsxrtuner::Log("tuner8: session %p is a native %d-string tuner session, first string %d, lowest open MIDI %d",
                       session, n, UncheckedRead<uint8_t>(session, rsxrtu::kOrder), rsxrtuner::LowestOpen(session));
        if (plan.tuned < plan.strings) {
            rsxrtuner::Log("tuner8: session %p - Emulated Bass, only strings 0 to %d are tuned", session,
                           plan.tuned - 1);
        }
        return true;
    } __except (Rsxr_FaultFilter(GetExceptionCode())) {
        return false;
    }
}

unsigned RsxrTuner8_GuitarCount(const uint8_t* session) {
    if (!session) {
        return 0;
    }

    __try {
        const uint8_t* info = SessionInfo(session);

        return info ? UncheckedRead<uint8_t>(info, rsxrtu::kInfoStrings) : 0u;
    } __except (Rsxr_FaultFilter(GetExceptionCode())) {
        return 0;
    }
}

bool RsxrTuner8_EnsureNative(uint8_t* session, const char* where) {
    if (RsxrTuner8_IsNative(session)) {
        return true;
    }
    if (!g_rsxr_native_tuner || !session) {
        return false;
    }

    __try {
        const int slot = GrownSlot(session);

        if (slot < 0) {
            return false;
        }

        const rsxrtuner::Target pending = g_state.slots[slot].pending;

        if (pending.count) {
            if (!RsxrTuner8_Apply(session, pending.offsets, pending.count, pending.extra, pending.bass)) {
                return false;
            }

            if (UncheckedRead<uint32_t>(session, rsxrtu::kMode) <= 3) {
                // A stock mode already selected string 0. Restart the pass through the mode entry, so TS8F1 picks
                // the new lowest string and SelectString redoes the tolerance and detector setup.
                using EnterCheckFn = void(__thiscall*)(uintptr_t, uint8_t*);

                reinterpret_cast<EnterCheckFn>(Rsxr_GameVA(uint32_t(g_state.enterCheck)))(0, session);
            }

            return true;
        }

        const unsigned built = RsxrTuner8_GuitarCount(session);
        if (built <= 6) {
            return false;
        }

        int offs[6];

        for (int s = 0; s < 6; ++s) {
            offs[s] = UncheckedRead<int>(session, rsxrtu::kStockOff + 4 * s);
        }

        const int extra[2] = {0, 0};

        if (RsxrTuner8_Apply(session, offs, 6, extra)) {
            RsxrLog("tuner8: session %p was a stock session on a guitar built with %u strings - native before %s",
                    session, built, where ? where : "?");
            return true;
        }

        if (!g_state.slots[slot].failed) {  // one failure line per session
            g_state.slots[slot].failed = true;
            RsxrLog(
                "tuner8: session %p on a guitar built with %u strings could NOT be made native before %s - the stock "
                "six-slot tuner runs: REPORT THIS",
                session, built, where ? where : "?");
        }
    } __except (Rsxr_FaultFilter(GetExceptionCode())) {
    }

    return false;
}
