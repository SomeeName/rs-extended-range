#pragma once
#include "model/switches.h"
#include <cstddef>
#include <cstdint>

// Native publication makes the stock code follow a guitar that C-lite built with 7 or 8 strings (docs/ARCHITECTURE.md
// sections 3 and 4). It ports three preparation functions, the FretGrid and GuitarStrings code, three pitch readers
// and the song's detector width. This is the only header used outside this folder.

struct RsxrHookTable;
struct RsxrInt16Vec;

extern "C" {
// [debug] publish_trace=1 makes GridBuild log why it is not ready, at most once a second.
__declspec(dllexport) extern uintptr_t g_rsxr_publish_trace;
// 1 after the guitar's GridBuild timed out, so the detector is not widened. Cleared when its grid builds.
__declspec(dllexport) int __cdecl RsxrPublish_NeckFailed(const void* guitar);
void __cdecl RsxrPublish_GridForget(const void* guitar);
__declspec(dllexport) void __cdecl RsxrPublish_GridForgetAll();
// The TU8A copy of StringAction contains the PUBEDGE site, which keeps its edge string over the native count.
__declspec(dllexport) unsigned __cdecl RsxrPublish_EdgeCopy(uint8_t* info, unsigned first);
// S4, on the game thread in native 7-string mode. For a 7 or 8 entry tuning on a guitar built with that many strings
// it sets detector +0x13D8 to the count and +0x11F8 to the lowest open MIDI. The count survives S4's later SetTuning.
// Other songs keep the stock width and are logged.
__declspec(dllexport) void __cdecl RsxrSong_WidenDetector(void* session, void* detector, const RsxrInt16Vec* tuning);
}

void RsxrPublish_ReadIni(const wchar_t* ini);
void RsxrPublish_ReadGridFailCount(const wchar_t* ini);
// Startup. `requested` is the C-lite mode. Checks the prerequisites and builds the ports.
void RsxrPublish_Start(bool requested);

extern const RsxrHookTable kRsxrPublishHooks;

// ---- logic (publish.cpp), for the tests
namespace rsxrpub {
constexpr unsigned kPrerequisites = 31;  // strings, fretgrid, nextgrid, pitch, colours
unsigned Missing(unsigned mask);
bool PortsEnabled(bool requested, unsigned mask);
// Exact scalar form of 0x875240..0x8753D2, with the stock candidate order and early exit. Guitar only, count 6 to 8.
// Writes record +0x14 fret and +0x18 string on a match.
int Classify(uint8_t* record, const int16_t* tuning, unsigned count, int midi, int initial);
}  // namespace rsxrpub

// ---- logic (grid.cpp), for the tests
namespace rsxrpubgrid {
unsigned PhysicalRank(unsigned string, unsigned count);
unsigned PhysicalEdge(unsigned count, bool first, bool bass = false);
// Finger marker ranks. Stock templates keep the stock scan, T8 scans physical ranks, bass has low B in slot 4.
unsigned FingerRank(unsigned string, unsigned count, bool bass);
int FingerSpan(const uint8_t* fingers, unsigned count, unsigned finger, int* span, bool bass = false);
// The string a finger's neck marker is anchored on: the physically lowest string with the same finger as `string`.
unsigned FingerAnchor(const uint8_t* fingers, unsigned count, unsigned string, bool bass = false);
// Barre fit for `span` strings at a string gap. The stock clip ends at five gaps of clipGap.
float BarreClipScale(int span, float gap, float clipGap);
float BarreEntityScale(int span, float gap, float clipGap);
// GridBuild's bounded wait, one entry per grid that reported not ready. WaitStep returns true to give up once `grid`
// has waited limitMs. A changed owner or a poll more than staleMs late starts a fresh entry, because the address of an
// abandoned grid can be reused. `failed` marks a timeout on a 7/8-string guitar. Song setup checks it before widening.
constexpr uint64_t kWaitStaleMs = 10000;

struct WaitEntry {
    const void* grid;
    uint64_t since;
    unsigned calls;
    unsigned reason;
    uint64_t last;
    const void* owner;
    bool failed;
};

bool WaitStep(WaitEntry* table, size_t n, const void* grid, unsigned reason, uint64_t now, uint64_t limitMs,
              const void* owner = nullptr, uint64_t staleMs = kWaitStaleMs);
void WaitDone(WaitEntry* table, size_t n, const void* grid,
              const void* owner = nullptr);  // also drops the owner's entries
void MarkFailed(WaitEntry* table, size_t n, const void* grid);
bool Failed(const WaitEntry* table, size_t n, const void* owner);
int GetCellPos(const uint8_t* grid, unsigned count, unsigned fret, unsigned k, unsigned string, float* out);
}  // namespace rsxrpubgrid

// ---- logic (song.cpp), for the tests
namespace rsxrpubstate {
// The lowest open MIDI of a guitar tuning. An unsupported count reads six strings.
int Lowest(const int16_t tuning[8], unsigned count);
}  // namespace rsxrpubstate
