#include "features/bass/bass.h"
#include "features/extras/extras.h"
#include "features/pitch/pitch.h"
#include "features/pitch/pitch_internal.h"
#include "features/string7/string7.h"
#include "model/instrument.h"
#include "model/slots.h"
#include "model/status.h"
#include "platform/log.h"
#include "platform/safecopy.h"
#include <windows.h>

namespace {
using rsxrp::UncheckedField;

// Runs the song setup rows of one step, in table order.
void RunSongStep(RsxrSongStep step, void* session, void* det, const RsxrInt16Vec* tuning) {
    for (size_t i = 0; i < kRsxrSongHooks.count; ++i) {
        if (kRsxrSongHooks.rows[i].step == step) {
            kRsxrSongHooks.rows[i].fn(session, det, tuning);
        }
    }
}
}  // namespace

extern "C" int __cdecl Rsxr_Base6(const void* tuningKey) {
    try {
        RsxrEntry e;
        if (!RsxrStore_Get(tuningKey, &e) || !e.active) {
            return rsxr::kNotActive;
        }

        return rsxr::kLowB + e.t6;
    } catch (...) {
        return rsxr::kNotActive;  // no exception may reach the game frames
    }
}

extern "C" void __cdecl Rsxr_OnSongTuning(void* session, void* det, const RsxrInt16Vec* tuning) {
    try {
        const int n = static_cast<int>(tuning->end - tuning->begin);
        const bool bass = rsxr::IsBassKind(UncheckedField<int>(det, rsxr::kDetInstrument));
        const bool active = n == 7 && !bass;
        const RsxrEntry e{active, static_cast<int16_t>(active ? tuning->begin[6] : 0)};
        const uint32_t bassStrings = RsxrBass_OnSong(det, tuning, UncheckedField<int>(det, rsxr::kDetInstrument));

        RsxrPitch_SongLoaded(static_cast<const uint8_t*>(det),
                             reinterpret_cast<const uint8_t*>(tuning) - rsxrbass::kSongTuning);
        RsxrPitch_BassDetector(static_cast<uint8_t*>(det));

        RsxrStore_Set(static_cast<uint8_t*>(det) + rsxr::kDetTuning, e);
        const int strings =
            int(bass ? (bassStrings ? bassStrings : rsxr::kStockBassStrings) : rsxr::GuitarStrings(size_t(n)));

        RsxrStatus_SetSong(n, strings, bass, active, tuning->begin);  // overlay status panel
        // The private extras get the instrument's string count, because an extended bass stores six tuning entries
        // also for five strings.
        RsxrPrivate_OnSongTuning(session, tuning->begin, strings < n ? strings : n, bass);
        RunSongStep(RsxrSongStep::Tuning, session, det, tuning);

        void* input = Rsxr_SafeRead<void*>(det, rsxr::kDetOwner);
        void* matcher = Rsxr_SafeRead<void*>(input, rsxr::kInputMatcher);
        const bool linked = matcher && Rsxr_SafeRead<void*>(matcher, rsxr::kMatcherDetector) == det;

        // Always overwrite a matcher's key, so a stale entry at a reused address can't survive.
        if (matcher) {
            RsxrStore_Set(static_cast<uint8_t*>(matcher) + rsxr::kMatcherTuning, linked ? e : RsxrEntry{false, 0});
        }

        RunSongStep(RsxrSongStep::Reset, session, det, tuning);
        // This session's Rnd_Guitar (session + 0x37C). Its build count decides what it shows, nothing is marked
        // per song. Read for the log line.
        void* guitar = Rsxr_SafeRead<void*>(session, rsxr::kSessionGuitar);

        RunSongStep(RsxrSongStep::Detector, session, det, tuning);
        RsxrPitch_DetFloor(static_cast<uint8_t*>(det), 0);  // the floor follows the song's lowest open string
        InterlockedExchange(&g_rsxr_any7, RsxrStore_AnyActive() ? 1 : 0);  // for logs only
        const uint8_t* ginfo = rsxr::GuitarInfo(guitar);

        RsxrLog("song setup: session=%p detector=%p matcher=%p%s, %d tuning entries%s -> 7-string mode %s (t6=%d); "
                "guitar %p built with %d strings; extended bass %u strings",
                session, det, matcher, linked ? "" : " (not linked, not registered)", n, bass ? ", bass" : "",
                active ? "ON" : "off", e.t6, guitar, ginfo ? int(ginfo[rsxr::kInfoStrings]) : -1, bassStrings);
        RunSongStep(RsxrSongStep::Done, session, det, tuning);
    } catch (...) {
        // Never let an exception cross into the game frames.
    }
}

// Does not read the side store, because its entry stays active after a 7-string song while the tuner reaches this exit
// with a 6-entry vector and no S4. RsxrPitch_DetTuned decides by the loaded song. It can't throw.
extern "C" void __cdecl Rsxr_OnDetectorTuned(void* det, const RsxrInt16Vec* tuning) {
    // Fill the detector's 8-entry tail. It lowers the lowest open note the same way as below.
    if (g_rsxr_native_pitch) {
        RsxrPitch_DetTuned(static_cast<uint8_t*>(det), tuning);
    }
    const uintptr_t bytes = reinterpret_cast<uintptr_t>(tuning->end) - reinterpret_cast<uintptr_t>(tuning->begin);
    if (bytes != 7 * sizeof(int16_t) || rsxr::IsBassKind(UncheckedField<int>(det, rsxr::kDetInstrument))) {
        return;
    }

    int& lowest = UncheckedField<int>(det, rsxr::kDetLowestOpen);

    lowest = rsxrp::Lowest(lowest, tuning->begin, 7, false);  // 35 + t6 when lower
}

// Extended bass on the song's detector. Sets the open notes of strings 4 and 5 and lowers the lowest open note to
// them, and the raw floor follows. The stock +0x1354 and +0x1356 keep the raw offsets. Integer only, no throw.
extern "C" void __cdecl RsxrPitch_BassDetector(uint8_t* det) {
    if (!det || !rsxr::IsBassKind(UncheckedField<int>(det, rsxr::kDetInstrument))) {
        return;
    }

    const uint32_t strings = RsxrPitch_BassStrings(det);

    if (!strings) {
        return;
    }

    const auto* tuning = &UncheckedField<int16_t>(det, rsxr::kDetTuning);
    const bool tailed = RsxrPitch_Tailed(det, rsxrp::kTailDetector) != 0;

    for (uint32_t s = rsxrbass::kStockStrings; s < 6; ++s) {
        const int base = rsxrbass::ExtraBase(s, strings);

        if (base == rsxrbass::kNoBase) {
            continue;
        }

        const auto open = static_cast<int16_t>(base + tuning[s]);

        UncheckedField<int16_t>(det, rsxrp::kDetOpen6 + 2 * s) = open;

        if (tailed) {
            UncheckedField<int16_t>(det, rsxrp::kDetOpen8 + 2 * s) = open;
        }
    }

    int& lowest = UncheckedField<int>(det, rsxr::kDetLowestOpen);

    lowest = rsxrbass::Lowest(lowest, tuning, strings);
}
