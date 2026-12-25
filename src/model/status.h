#pragma once
#include <cstdint>

#include "model/groups.h"
#include "model/slots.h"

// Status for the overlay panel, copied out by the render thread under an SRW lock without allocation.

enum class RsxrStartState : uint8_t { Starting, Patched, Failed };

struct RsxrStartStatus {
    RsxrStartState state = RsxrStartState::Starting;
    unsigned written = 0, resolved = 0;  // sites written and resolved, all or nothing
    char protect[24] = {};
    char error[160] = {};
};

void RsxrStatus_SetStart(const RsxrStartStatus& s);
RsxrStartStatus RsxrStatus_Start();

// Runs on its own thread, so `done` stays false for about a second.
struct RsxrExeCheckStatus {
    bool done = false;
    bool known = false;    // the build has a known hash
    bool matches = false;  // the exe is the one Steam installs
};

void RsxrStatus_SetExeCheck(bool known, bool matches);
RsxrExeCheckStatus RsxrStatus_ExeCheck();

// Feature groups switched off because a site failed. A core failure is RsxrStartState::Failed instead.
constexpr int kRsxrStatusMaxDisabledGroups = int(RsxrFeature::Count);

void RsxrStatus_AddDisabledGroup(const char* name);
void RsxrStatus_ClearDisabledGroups();
void RsxrStatus_RemoveDisabledGroup(const char* name);
// Returns the total count, which may exceed `max`. Safe on the render thread.
int RsxrStatus_DisabledGroups(const char** names, int max);

struct RsxrSongStatus {
    long songs = 0;
    int entries = 0;  // SNG tuning entries
    int strings = 0;
    bool bass = false;
    bool active = false;
    int t6 = 0;  // low B = MIDI rsxr::kLowB + t6
    int16_t tuning[rsxr::kStringCapacity] = {};
};

void RsxrStatus_SetSong(int entries, int strings, bool bass, bool active, const int16_t* tuning);
RsxrSongStatus RsxrStatus_Song();

struct RsxrStatusRow {
    const char* label;
    char text[96];
    bool on;
};

int RsxrStatus_SongRows(const RsxrSongStatus& s, RsxrStatusRow* rows, int max);
