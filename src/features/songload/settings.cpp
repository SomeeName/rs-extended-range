// The song load fix's setting and the test delay.
#include "features/songload/songload.h"
#include "platform/config.h"
#include "platform/log.h"
#include <iterator>

extern "C" __declspec(dllexport) uintptr_t g_rsxr_song_load_fix = 1;
uintptr_t g_rsxr_song_load_delay = 0;

namespace {
using T = RsxrSetType;
using W = RsxrSetWhen;
const RsxrSetDef kDefs[] = {
    {"fixes.song_load", L"fixes", L"song_load", T::Bool, W::Restart, "1", 0, 1, "Song loading fix",
     "Stops a rare crash while a song loads. 0: off. Applies after a restart.", nullptr},
};

void Read(const wchar_t* iniPath) {
    g_rsxr_song_load_fix = uintptr_t(RsxrSet_ReadTableInt(kRsxrSongLoadSettings, "fixes.song_load", iniPath));

    // Test only. Makes the game's main thread wait between the bank request and the count, so the bank finishes first.
    const int delay =
        iniPath ? RsxrConfig_ReadInt(L"debug", L"song_load_delay_ms", 0, iniPath, kRsxrSongLoadDelayMaxMs) : 0;

    g_rsxr_song_load_delay = uintptr_t(delay);

    if (delay) {
        RsxrLog("debug: song_load_delay_ms=%d -> every song load waits after its sound bank request (test only)",
                delay);
    }
}
}  // namespace

const RsxrSetTable kRsxrSongLoadSettings = {kDefs, int(std::size(kDefs)), &Read};
