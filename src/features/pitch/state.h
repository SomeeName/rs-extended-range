#pragma once
#include "features/bass/bass.h"
#include "features/pitch/pitch.h"
#include "model/objtable.h"
#include <windows.h>
#include <atomic>
#include <optional>
#include <unordered_map>

namespace rsxrp {
struct State {
    // Writers hold tailedLock. Hot readers only acquire the keys.
    std::atomic<uintptr_t> tailed[kTailedMax]{};
    uint32_t tailedAge[kTailedMax]{};
    uint32_t tailedClock = 0;
    long tailedLock = 0;
    bool tailedEvictLogged = false;

    // Owned by the game thread's tuning and reset callbacks, no lock.
    rsxr::ObjTable<const uint8_t*, size_t, rsxr::kMaxGuitars> song;
    rsxr::ObjTable<const uint8_t*, unsigned, rsxr::kMaxGuitars> songCount;
    rsxr::ObjTable<const uint8_t*, int, rsxr::kMaxGuitars> floor;

    // The loaded song each detector was set up for. A loader thread may free the song, so both fields are atomic.
    // Only the game thread takes and changes entries. song = nullptr means the song is gone.
    struct DetectorSong {
        std::atomic<const uint8_t*> det{nullptr};
        std::atomic<const void*> song{nullptr};
    };

    DetectorSong songs[rsxr::kMaxGuitars];
    unsigned nextSong = 0;  // the entry a full table replaces next

    // Owned by the game thread's PBH and song setup, no lock.
    rsxrbass::BendHold bendHold[2];
    long bendLogged = 0;

    // storeLock guards the side store, exclusive writers and shared readers.
    SRWLOCK storeLock = SRWLOCK_INIT;
    std::optional<std::unordered_map<uintptr_t, RsxrEntry>> store;
};

extern State g_state;
}  // namespace rsxrp
