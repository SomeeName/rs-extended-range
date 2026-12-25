#include "features/songload/songload.h"
#include "model/gates.h"
#include "model/groups.h"
#include <iterator>

extern "C" void Rsxr_Mid_SongLoadStart(RsxrMid::Context&);
extern "C" void Rsxr_Mid_SongBankState(RsxrMid::Context&);
extern "C" void Rsxr_Mid_SongBankResult(RsxrMid::Context&);
extern "C" void Rsxr_Mid_SongBankLast(RsxrMid::Context&);
extern "C" void Rsxr_Mid_SongChartFailed(RsxrMid::Context&);
extern "C" __declspec(dllexport) uintptr_t g_rsxr_song_bank_done;
extern "C" uintptr_t g_rsxr_song_bank_last;

namespace {
const RsxrHook kHooks[] = {
    Rsxr_Mid("SongLoadStart", &Rsxr_Mid_SongLoadStart).Gate(kRsxrGateSongLoad),
    Rsxr_Mid("SongBankState", &Rsxr_Mid_SongBankState).Gate(kRsxrGateSongLoad),
    Rsxr_Mid("SongBankResult", &Rsxr_Mid_SongBankResult).Gate(kRsxrGateSongLoad),
    Rsxr_Mid("SongBankLast", &Rsxr_Mid_SongBankLast, &g_rsxr_song_bank_last).Gate(kRsxrGateSongLoad),
    Rsxr_Mid("SongChartFailed", &Rsxr_Mid_SongChartFailed).Gate(kRsxrGateSongLoad),
    Rsxr_Ref("SongBankDone", &g_rsxr_song_bank_done).Gate(kRsxrGateSongLoad),
};
}

extern const RsxrHookTable kRsxrSongLoadHooks = {Rsxr_Group(RsxrFeature::SongLoad), kHooks, std::size(kHooks)};
