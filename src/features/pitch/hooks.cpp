#include "features/bass/bass.h"
#include "features/pitch/pitch.h"
#include "features/pitch/pitch_internal.h"
#include "features/pitch/state.h"
#include "model/instrument.h"
#include "model/switches.h"
#include "model/tuning.h"
#include "platform/log.h"
#include <windows.h>
#include <intrin.h>

extern "C" {
uintptr_t g_rsxr_profile_apply = 0;  // set by TS8PA and TS8PZ
uintptr_t g_rsxr_native_pitch = 0;
uintptr_t g_rsxr_fn_msize = 0;
// All slots of the tuning tables. The readers index only the strings the song has.
static_assert(rsxr::kGuitarTuningSlots == 10 && rsxr::kBassTuningSlots == 8, "list every slot of the tuning tables");
const int32_t g_rsxr_pitch_gbase[rsxr::kGuitarTuningSlots] = {
    rsxr::kGuitarOpenMidi[0], rsxr::kGuitarOpenMidi[1], rsxr::kGuitarOpenMidi[2], rsxr::kGuitarOpenMidi[3],
    rsxr::kGuitarOpenMidi[4], rsxr::kGuitarOpenMidi[5], rsxr::kGuitarOpenMidi[6], rsxr::kGuitarOpenMidi[7],
    rsxr::kGuitarOpenMidi[8], rsxr::kGuitarOpenMidi[9]};
// All bass strings including the extended ones. rsxrbass::ExtraBase limits those to extended-bass songs.
const int32_t g_rsxr_pitch_bbase[rsxr::kBassTuningSlots] = {
    rsxr::kBassOpenMidi[0], rsxr::kBassOpenMidi[1], rsxr::kBassOpenMidi[2], rsxr::kBassOpenMidi[3],
    rsxr::kBassOpenMidi[4], rsxr::kBassOpenMidi[5], rsxr::kBassOpenMidi[6], rsxr::kBassOpenMidi[7]};
}

rsxrp::State rsxrp::g_state;

void RsxrPitch_Configure() {
    g_rsxr_native_pitch = 1;

    // The detector and matcher come from MSVCR100's operator new, and its _msize tells whether a block was grown.
    HMODULE crt = GetModuleHandleW(L"MSVCR100.dll");

    g_rsxr_fn_msize = crt ? reinterpret_cast<uintptr_t>(GetProcAddress(crt, "_msize")) : 0;

    if (!g_rsxr_fn_msize) {
        g_rsxr_native_pitch = 0;
        RsxrLog("pitch8: MSVCR100 _msize not found - the native 8-entry tuning storage is unavailable");
    }
}

namespace {
using rsxrp::g_state;
using rsxrp::State;
using rsxrp::UncheckedField;

using MsizeFn = size_t(__cdecl*)(void*);

// Whether the CRT block of p holds at least size bytes. False without _msize, which keeps the stock behavior.
bool Holds(uint8_t* p, uint32_t size) {
    return p && g_rsxr_fn_msize && reinterpret_cast<MsizeFn>(g_rsxr_fn_msize)(p) >= size;
}

bool Bass(uint8_t* det) {
    return rsxr::IsBassKind(UncheckedField<int>(det, rsxr::kDetInstrument));
}

// Registry of the objects whose tail we wrote, after Holds saw the grown block size. RsxrPitch_Tailed reads it
// instead of calling _msize, so the hot readers make no CRT call and run no x87 or SSE code. Each entry is the
// object's address, with bit 0 set for a detector. Writers take a spin lock and readers don't. A writer that finds
// a stock-size block drops a stale entry at that address. When the table is full, the least recently written entry
// goes. Live objects are rewritten on every tuning change, so that's a dead one. It's logged once.
using rsxrp::kTailedMax;

static_assert(std::atomic<uintptr_t>::is_always_lock_free);

uintptr_t TailedKey(const uint8_t* obj, uint32_t kind) {
    return reinterpret_cast<uintptr_t>(obj) | (kind != rsxrp::kTailMatcher ? 1u : 0u);
}

void LockTailed() {
    while (_InterlockedExchange(&g_state.tailedLock, 1)) {
    }
}

void UnlockTailed() {
    _InterlockedExchange(&g_state.tailedLock, 0);
}

// Writes the magic that marks a valid tail and records the object.
void MarkTailed(uint8_t* obj, uint32_t kind) {
    UncheckedField<uint32_t>(obj, kind != rsxrp::kTailMatcher ? rsxrp::kDetMagic : rsxrp::kMatMagic) = rsxrp::kMagic;
    const uintptr_t key = TailedKey(obj, kind);

    LockTailed();
    unsigned slot = 0;

    for (unsigned i = 0; i < kTailedMax; ++i) {
        if (g_state.tailed[i].load(std::memory_order_relaxed) == key) {
            slot = i;
            break;
        }

        if (g_state.tailedAge[i] < g_state.tailedAge[slot]) {
            slot = i;
        }
    }

    const uintptr_t previous = g_state.tailed[slot].load(std::memory_order_relaxed);
    const bool evicted = previous && previous != key;
    const bool logEviction = evicted && !g_state.tailedEvictLogged;

    g_state.tailedEvictLogged = g_state.tailedEvictLogged || evicted;
    g_state.tailed[slot].store(key, std::memory_order_release);
    g_state.tailedAge[slot] = ++g_state.tailedClock;
    UnlockTailed();

    if (logEviction) {  // only full-mode writers
        RsxrLog("pitch8: the registry of tailed allocations is full (%u), the least recently written entry goes",
                kTailedMax);
    }
}

// A new or reset object in a block without the tail, allocated before PA1 and PA2 were patched. Drops a stale entry
// of a freed object at the same address.
void ForgetTailed(const uint8_t* obj, uint32_t kind) {
    const uintptr_t key = TailedKey(obj, kind);

    LockTailed();

    for (unsigned i = 0; i < kTailedMax; ++i) {
        if (g_state.tailed[i].load(std::memory_order_relaxed) == key) {
            g_state.tailed[i].store(0, std::memory_order_release);
            g_state.tailedAge[i] = 0;
        }
    }

    UnlockTailed();
}

bool Remembered(const uint8_t* obj, uint32_t kind) {
    const uintptr_t key = TailedKey(obj, kind);

#pragma loop(no_vector)
    for (unsigned i = 0; i < kTailedMax; ++i) {
        if (g_state.tailed[i].load(std::memory_order_acquire) == key) {
            return true;
        }
    }

    return false;
}

void Put8(uint8_t* dst, const int16_t t[rsxrp::kSlots]) {  // plain stores, no CRT call
    for (size_t i = 0; i < rsxrp::kSlots; ++i) {
        reinterpret_cast<int16_t*>(dst)[i] = t[i];
    }
}

void WriteDet(uint8_t* det, const int16_t t[rsxrp::kSlots]) {
    const bool bass = Bass(det);
    int16_t open[rsxrp::kSlots];

    rsxrp::FillOpen(t, bass, open);
    Put8(det + rsxrp::kDetTuning8, t);
    Put8(det + rsxrp::kDetOpen8, open);
    // Stock 6, or 4 on bass. A 7 or 8 count that S4 set for the song survives the SetTuning that S4 runs after it.
    const unsigned song = bass ? 0 : RsxrPitch_SongCount(det);

    UncheckedField<uint32_t>(det, rsxrp::kDetCount) = song ? song : bass ? 4 : 6;
    MarkTailed(det, rsxrp::kTailDetector);
}
}  // namespace

void RsxrPitch_SongLoaded(const uint8_t* det, const void* song) {
    State::DetectorSong* slot = nullptr;

    for (State::DetectorSong& s : g_state.songs) {
        if (s.det.load(std::memory_order_relaxed) == det) {
            slot = &s;
            break;
        }

        if (!slot && !s.song.load(std::memory_order_relaxed)) {  // free, or its song is gone
            slot = &s;
        }
    }

    if (!slot) {
        slot = &g_state.songs[g_state.nextSong];
        g_state.nextSong = (g_state.nextSong + 1) % rsxr::kMaxGuitars;
    }

    slot->song.store(song, std::memory_order_relaxed);
    slot->det.store(det, std::memory_order_release);
}

void RsxrPitch_SongFreed(void* song) {
    for (State::DetectorSong& s : g_state.songs) {
        const void* expected = song;

        s.song.compare_exchange_strong(expected, nullptr, std::memory_order_acq_rel);
    }
}

namespace {
const State::DetectorSong* SongOf(const uint8_t* det) {
    for (const State::DetectorSong& s : g_state.songs) {
        if (det && s.det.load(std::memory_order_acquire) == det) {
            return &s;
        }
    }

    return nullptr;
}
}  // namespace

bool RsxrPitch_SongGone(const uint8_t* det) {
    const State::DetectorSong* s = SongOf(det);

    return s && !s->song.load(std::memory_order_acquire);
}

uint32_t RsxrPitch_BassStrings(const void* det) {
    return RsxrPitch_SongGone(static_cast<const uint8_t*>(det)) ? 0 : RsxrBass_DetectorStrings(det);
}

namespace {
// The song's 7 or 8 entry tuning per object, from S4. It's kept through a six-entry profile re-apply.
// The value is the kept entry count. A full table replaces its entries in turn.
// t is the new vector's tuning8 with n entries. gone says that the song was freed. Returns the entry count the tail
// keeps.
size_t KeepSong(const uint8_t* obj, const int16_t* tail, int16_t t[rsxrp::kSlots], size_t n, bool gone) {
    const size_t* kept = g_state.song.Find(obj);

    if (kept && gone) {  // the song was freed, so its strings don't belong to this mode
        g_state.song.Erase(obj);
        kept = nullptr;
    }

    if (n > rsxr::kStockGuitarStrings) {  // a song with extra strings, remember it
        const size_t keep = n > rsxrp::kSlots ? rsxrp::kSlots : n;

        g_state.song.Put(obj, keep);
        return keep;
    }

    // The profile's six strings: the song's extra strings stay while the native tuner is on.
    if (g_rsxr_profile_apply && kept && g_rsxr_native_tuner) {
        for (size_t s = rsxr::kStockGuitarStrings; s < *kept; ++s) {
            t[s] = tail[s];
        }

        return *kept;
    }

    if (kept && !g_rsxr_profile_apply) {
        g_state.song.Erase(obj);  // a six-string song replaces it
    }

    return n;
}

// Whether the object's block is large enough for its tail. A stock-size block drops a stale registry entry.
bool HoldsTail(uint8_t* obj, const rsxrp::TailLayout& tail) {
    if (!Holds(obj, tail.size)) {
        ForgetTailed(obj, tail.kind);
        return false;
    }

    return true;
}

// KeepSong for the new tuning t. The song's extra strings come from the object's tail, or from t if it has none.
size_t KeepTail(uint8_t* obj, const rsxrp::TailLayout& tail, int16_t t[rsxrp::kSlots], size_t n, bool gone) {
    const bool tailed = UncheckedField<uint32_t>(obj, tail.magic) == rsxrp::kMagic;

    return KeepSong(obj, tailed ? reinterpret_cast<const int16_t*>(obj + tail.tuning8) : t, t, n, gone);
}
}  // namespace

extern "C" void __cdecl RsxrPitch_SetSongCount(const uint8_t* det, unsigned count) {
    if (!det) {
        return;
    }

    if (count) {
        g_state.songCount.Put(det, count);
    } else {
        g_state.songCount.Erase(det);
    }
}

extern "C" unsigned __cdecl RsxrPitch_SongCount(const uint8_t* det) {
    const unsigned* count = g_state.songCount.Find(det);

    return count ? *count : 0;
}

namespace {
// The floor Play_Detector_Reset wrote for each detector, so a lowered floor can go back to it, even another mod's.
// A detector first seen after its reset records its floor then, because we only write floors after recording them.
// Game thread only. A full table replaces entries round robin, so a live detector's record can be lost.
int ResetFloorOf(uint8_t* det, bool reset) {
    int* r = g_state.floor.Find(det);
    const int current = UncheckedField<int>(det, rsxr::kDetFloor);

    if (r) {
        if (reset) {
            *r = current;
        }

        return *r;
    }

    // Not recorded outside a reset. The record may have been evicted after we lowered this floor, so don't take the
    // current floor below the stock one.
    return g_state.floor.Put(det, reset || current >= rsxrp::kStockFloor ? current : rsxrp::kStockFloor);
}
}  // namespace

extern "C" void __cdecl RsxrPitch_DetFloor(uint8_t* det, int reset) {
    if (!det) {
        return;
    }

    const int resetFloor = ResetFloorOf(det, reset != 0);
    int& floor = UncheckedField<int>(det, rsxr::kDetFloor);
    const int lowest = UncheckedField<int>(det, rsxr::kDetLowestOpen);
    const int want = rsxrp::Floor(resetFloor, lowest);

    if (floor == want) {
        return;
    }

    RsxrPitch_FloorLog(det, floor, want, lowest, resetFloor);
    floor = want;
}

extern "C" __declspec(noinline) void __cdecl RsxrPitch_FloorLog(uint8_t* det, int floor, int want, int lowest,
                                                                int reset) {
    constexpr uint32_t kLagRate = 0xDCC;    // float rate used to compute a pitch's lag
    constexpr uint32_t kLagLength = 0xDD4;  // int lag buffer length, 0x4DF4D0 clamps the lag to length - 4

    RsxrLog("pitch: detector %p floor %d -> %d (lowest open %d, reset floor %d; lag rate %d, buffer %d)", det, floor,
            want, lowest, reset, int(UncheckedField<float>(det, kLagRate)), UncheckedField<int>(det, kLagLength));
}

namespace {
// How many strings of a loaded guitar song a reset detector keeps, 0 for none.
size_t KeptAtReset(uint8_t* det) {
    const State::DetectorSong* s = SongOf(det);

    if (!s || !s->song.load(std::memory_order_acquire) || Bass(det)) {
        return 0;
    }

    const size_t* kept = g_state.song.Find(det);

    return kept && UncheckedField<uint32_t>(det, rsxrp::kDetMagic) == rsxrp::kMagic ? *kept : 0;
}
}  // namespace

extern "C" void __cdecl RsxrPitch_DetReset(uint8_t* det) {
    const bool holds = HoldsTail(det, rsxrp::kDetTail);
    // The game also resets the detector when the player opens or closes the tuner during a song. CONFIRMED: 0x4E8EB0,
    // called by the tuner's modes and UI_PlayerTuner_Teardown.
    const size_t kept = holds ? KeptAtReset(det) : 0;

    if (!kept) {
        g_state.song.Erase(det);
        RsxrPitch_SetSongCount(det, 0);
    }

    if (!holds) {
        return;
    }

    int16_t t[rsxrp::kSlots] = {};  // the stock reset zeroes tuning[6] first and derives openMidi from it

    for (size_t s = rsxr::kStockGuitarStrings; s < kept; ++s) {
        t[s] = UncheckedField<int16_t>(det, rsxrp::kDetTuning8 + 2 * uint32_t(s));
    }

    WriteDet(det, t);

    if (kept) {
        int& lowest = UncheckedField<int>(det, rsxr::kDetLowestOpen);

        lowest = rsxrp::Lowest(lowest, t, kept, false);
    }
}

extern "C" void __cdecl RsxrPitch_DetTuned(uint8_t* det, const RsxrInt16Vec* v) {
    if (!HoldsTail(det, rsxrp::kDetTail)) {
        return;
    }

    size_t n = static_cast<size_t>(v->end - v->begin);
    int16_t t[rsxrp::kSlots];

    const bool gone = RsxrPitch_SongGone(det);

    if (gone) {
        RsxrPitch_SetSongCount(det, 0);
    }

    rsxrp::FillTuning(v->begin, n, t);
    n = KeepTail(det, rsxrp::kDetTail, t, n, gone);
    WriteDet(det, t);
    int& lowest = UncheckedField<int>(det, rsxr::kDetLowestOpen);

    lowest = rsxrp::Lowest(lowest, t, n, Bass(det));
}

void RsxrPitch_ClearTailed() {
    LockTailed();

    for (unsigned i = 0; i < kTailedMax; ++i) {
        g_state.tailed[i].store(0, std::memory_order_release);
        g_state.tailedAge[i] = 0;
    }

    g_state.tailedEvictLogged = false;
    UnlockTailed();
}

extern "C" int __cdecl RsxrPitch_Tailed(uint8_t* obj, uint32_t kind) {
    const uint32_t magic = kind != rsxrp::kTailMatcher ? rsxrp::kDetMagic : rsxrp::kMatMagic;

    return obj && Remembered(obj, kind) && UncheckedField<uint32_t>(obj, magic) == rsxrp::kMagic ? 1 : 0;
}

extern "C" void __cdecl RsxrPitch_MatNew(uint8_t* m) {
    g_state.song.Erase(m);

    if (!HoldsTail(m, rsxrp::kMatTail)) {
        return;
    }

    const int16_t zero[rsxrp::kSlots] = {};

    Put8(m + rsxrp::kMatTuning8, zero);  // the stock constructor zeroes tuning[6] (+0x44)
    MarkTailed(m, rsxrp::kTailMatcher);
}

extern "C" void __cdecl RsxrPitch_MatTuned(uint8_t* m, const RsxrInt16Vec* v) {
    if (!HoldsTail(m, rsxrp::kMatTail)) {
        return;
    }

    int16_t t[rsxrp::kSlots];
    const size_t n = static_cast<size_t>(v->end - v->begin);

    rsxrp::FillTuning(v->begin, n, t);
    KeepTail(m, rsxrp::kMatTail, t, n, RsxrPitch_SongGone(UncheckedField<const uint8_t*>(m, rsxr::kMatcherDetector)));
    Put8(m + rsxrp::kMatTuning8, t);
    MarkTailed(m, rsxrp::kTailMatcher);
}
