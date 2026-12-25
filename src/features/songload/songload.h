#pragma once
#include "platform/hooktable.h"
#include "platform/settings.h"
#include <cstdint>

// Fixes a crash of the stock game while a song loads. The game requests a song's chart and its sound bank together
// and counts the parts that are still missing. It counts the sound bank only after it was requested, so a bank that
// loads very fast could finish a song that has no chart yet. With the fix both parts are counted from the start.
// docs/ARCHITECTURE.md, "Song load fix".

extern const RsxrHookTable kRsxrSongLoadHooks;
extern const RsxrSetTable kRsxrSongLoadSettings;
extern "C" __declspec(dllexport) uintptr_t g_rsxr_song_load_fix;  // [fixes] song_load
extern uintptr_t g_rsxr_song_load_delay;                          // [debug] song_load_delay_ms, 0 = off

// The longest accepted [debug] song_load_delay_ms. A larger value is invalid, not cut to this.
constexpr int kRsxrSongLoadDelayMaxMs = 10000;

namespace rsxrsongload {
// The bank manager's state of a sound bank, also the result of a bank request.
enum class Bank : int32_t { Failed = -1, Unloaded = 0, Unloading = 1, Loading = 2, Loaded = 3 };

// The parts of a song that are counted, the chart and the sound bank.
constexpr uint32_t kParts = 2;

// The game sends no bank request for a bank in one of these states, so no callback will come for it.
constexpr bool RequestSkipped(Bank state) {
    return state == Bank::Loading || state == Bank::Loaded;
}

// A request was accepted only with this result. Any other result means that no callback will come.
constexpr bool RequestAccepted(Bank result) {
    return result == Bank::Loading;
}
}  // namespace rsxrsongload
