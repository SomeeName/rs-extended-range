// The song load fix's hooks (songload.h). Addresses are September 2022.
#include "features/songload/songload.h"
#include "model/gamestring.h"
#include "platform/log.h"
#include <windows.h>

extern "C" __declspec(dllexport) uintptr_t g_rsxr_song_bank_done = 0;  // the bank callback 0x568E00
extern "C" __declspec(dllexport) uintptr_t g_rsxr_song_bank_last = 0;  // the end of the SongBankLast site, 0x568E2F

namespace {
using rsxrsongload::Bank;

// The load job, 16 bytes.
constexpr uint32_t kJobChart = 8;
constexpr uint32_t kJobMissing = 0xC;  // parts that have not finished yet
// The song entry.
constexpr uint32_t kEntryChartName = 0x24;  // game string
// From the end of the SongBankLast site to the callback's unlock at 0x568E71, the target of the jne before the site.
constexpr uintptr_t kToUnlock = 0x42;

// cdecl, the first two arguments are unused. It takes the manager's lock, counts the bank as finished and completes
// the song if the bank was the last part.
using BankDone = void(__cdecl*)(uint32_t name, uint32_t result, uint32_t job);

// For a bank that will send no callback of its own.
void FinishBankPart(uint32_t job) {
    reinterpret_cast<BankDone>(g_rsxr_song_bank_done)(0, 0, job);
}
}  // namespace

// 0x568D36, main thread, after the game set the count to 1 and before it requests the chart. ESI = the new job.
extern "C" __declspec(dllexport) void Rsxr_Mid_SongLoadStart(RsxrMid::Context& c) {
    if (g_rsxr_song_load_fix) {
        *RsxrMid::Ptr<uint32_t>(c.esi + kJobMissing) = rsxrsongload::kParts;
    }
}

// 0x568D71, main thread. EAX = the bank's state, ESI = the job. The game skips the request if the bank is already
// there.
extern "C" __declspec(dllexport) void Rsxr_Mid_SongBankState(RsxrMid::Context& c) {
    if (g_rsxr_song_load_fix && rsxrsongload::RequestSkipped(Bank(c.eax))) {
        FinishBankPart(c.esi);
    }
}

// 0x568D8E, main thread, after the bank request. EAX = its result, ESI = the job. The job may be gone by now if the
// request was accepted.
extern "C" __declspec(dllexport) void Rsxr_Mid_SongBankResult(RsxrMid::Context& c) {
    if (g_rsxr_song_load_delay) {
        RsxrLog("debug: song load: waiting %u ms after the sound bank request (result %d)",
                unsigned(g_rsxr_song_load_delay), int(c.eax));
        Sleep(DWORD(g_rsxr_song_load_delay));
        RsxrLog("debug: song load: wait over");
    }

    if (!g_rsxr_song_load_fix) {
        return;
    }

    if (!rsxrsongload::RequestAccepted(Bank(c.eax))) {
        FinishBankPart(c.esi);
    }

    // The game counts the bank here if EAX is Loading. It is already counted, so take the other branch, which goes
    // straight to the end of the function. Nothing reads EAX after it.
    c.eax = uint32_t(Bank::Unloaded);
}

// 0x568E29, in the bank callback with the manager's lock held, when the bank was the last part. ESI = the job. Both
// parts are finished here, so a missing chart means that its load failed. The game would crash on it. The job is kept,
// as the game does when the chart is the part that fails last.
extern "C" __declspec(dllexport) void Rsxr_Mid_SongBankLast(RsxrMid::Context& c) {
    if (g_rsxr_song_load_fix && !RsxrMid::Dword(c.esi + kJobChart)) {
        c.jump = uint32_t(g_rsxr_song_bank_last + kToUnlock);
    }
}

// 0x568C44, in the chart callback on a loader thread, each time a chart did not load. ESI = the song entry.
extern "C" __declspec(dllexport) void Rsxr_Mid_SongChartFailed(RsxrMid::Context& c) {
    char name[128];

    if (!g_rsxr_song_load_fix) {
        return;
    }

    if (rsxr::ReadGameString(RsxrMid::Ptr<>(c.esi + kEntryChartName), name, sizeof name, true) && name[0]) {
        RsxrLog("song load: the chart '%s' could not be loaded, so this song cannot start", name);
    } else {
        RsxrLog("song load: a chart without a name was dropped, the song was probably left while it loaded");
    }
}
