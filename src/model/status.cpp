#include "model/status.h"
#include "model/slots.h"
#include "model/tuning.h"
#include <windows.h>
#include <cstdio>
#include <iterator>

namespace {
SRWLOCK g_lock = SRWLOCK_INIT;
RsxrStartStatus g_start;
RsxrSongStatus g_song;
RsxrExeCheckStatus g_exe;
const char* g_disabled[kRsxrStatusMaxDisabledGroups] = {};
int g_disabledCount = 0;
}  // namespace

void RsxrStatus_SetStart(const RsxrStartStatus& s) {
    AcquireSRWLockExclusive(&g_lock);
    g_start = s;
    ReleaseSRWLockExclusive(&g_lock);
}

RsxrStartStatus RsxrStatus_Start() {
    AcquireSRWLockShared(&g_lock);
    const RsxrStartStatus s = g_start;

    ReleaseSRWLockShared(&g_lock);

    return s;
}

void RsxrStatus_SetExeCheck(bool known, bool matches) {
    AcquireSRWLockExclusive(&g_lock);
    g_exe.done = true;
    g_exe.known = known;
    g_exe.matches = known && matches;
    ReleaseSRWLockExclusive(&g_lock);
}

RsxrExeCheckStatus RsxrStatus_ExeCheck() {
    AcquireSRWLockShared(&g_lock);
    const RsxrExeCheckStatus s = g_exe;

    ReleaseSRWLockShared(&g_lock);

    return s;
}

void RsxrStatus_AddDisabledGroup(const char* name) {
    AcquireSRWLockExclusive(&g_lock);
    bool seen = false;

    for (int i = 0; i < g_disabledCount; ++i) {
        seen = seen || g_disabled[i] == name;
    }

    if (name && !seen && g_disabledCount < kRsxrStatusMaxDisabledGroups) {
        g_disabled[g_disabledCount++] = name;
    }

    ReleaseSRWLockExclusive(&g_lock);
}

void RsxrStatus_ClearDisabledGroups() {
    AcquireSRWLockExclusive(&g_lock);
    g_disabledCount = 0;
    ReleaseSRWLockExclusive(&g_lock);
}

void RsxrStatus_RemoveDisabledGroup(const char* name) {
    AcquireSRWLockExclusive(&g_lock);
    int kept = 0;

    for (int i = 0; i < g_disabledCount; ++i) {
        if (g_disabled[i] != name) {
            g_disabled[kept++] = g_disabled[i];
        }
    }

    g_disabledCount = kept;
    ReleaseSRWLockExclusive(&g_lock);
}

int RsxrStatus_DisabledGroups(const char** names, int max) {
    AcquireSRWLockShared(&g_lock);
    const int count = g_disabledCount;

    for (int i = 0; i < count && i < max; ++i) {
        names[i] = g_disabled[i];
    }

    ReleaseSRWLockShared(&g_lock);

    return count;
}

void RsxrStatus_SetSong(int entries, int strings, bool bass, bool active, const int16_t* tuning) {
    AcquireSRWLockExclusive(&g_lock);
    g_song.songs += 1;
    g_song.entries = entries;
    g_song.strings = strings;
    g_song.bass = bass;
    g_song.active = active;
    g_song.t6 = active && tuning && entries > 6 ? tuning[6] : 0;

    for (int i = 0; i < int(std::size(g_song.tuning)); ++i) {
        g_song.tuning[i] = tuning && i < entries ? tuning[i] : 0;
    }

    ReleaseSRWLockExclusive(&g_lock);
}

RsxrSongStatus RsxrStatus_Song() {
    AcquireSRWLockShared(&g_lock);
    const RsxrSongStatus s = g_song;

    ReleaseSRWLockShared(&g_lock);

    return s;
}

int RsxrStatus_SongRows(const RsxrSongStatus& s, RsxrStatusRow* rows, int max) {
    int n = 0;
    auto add = [&](const char* label, bool on, const char* fmt, auto... args) {
        if (n < max) {
            rows[n].label = label;
            rows[n].on = on;
            std::snprintf(rows[n].text, sizeof rows[n].text, fmt, args...);
            ++n;
        }
    };

    if (!s.songs) {
        add("last song setup", false, "%s", "none yet");
        return n;
    }

    const bool extra = unsigned(s.strings) > rsxr::StockStrings(s.bass);

    if (s.active) {
        add("extra strings", true, "ON (low B = MIDI %d, t6 = %d)", rsxr::kLowB + s.t6, s.t6);
    } else {
        add("extra strings", extra, "%s", extra ? "ON" : "off");
    }
    add("strings", false, "%d (%d SNG tuning entries%s)", s.strings, s.entries, s.bass ? ", bass" : "");
    char tun[64] = {};
    size_t len = 0;

    for (int k = 0; k < s.entries && k < int(std::size(s.tuning)) && len + 8 < sizeof tun; ++k) {
        len += size_t(std::snprintf(tun + len, sizeof tun - len, "%s%d", k ? " " : "", int(s.tuning[k])));
    }

    add("tuning offsets", false, "%s", tun);
    add("song setups", false, "%ld this run", s.songs);

    return n;
}
