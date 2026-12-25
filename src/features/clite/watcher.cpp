// C-lite rebuild timing, a log-only watcher thread and clock helpers.
#include "features/clite/clite_internal.h"
#include "model/instrument.h"
#include "platform/log.h"
#include "platform/seh.h"
#include <windows.h>

namespace rsxrclite::internal {
using namespace rsxrclite;
volatile long g_lines = 0;
volatile LONG64 g_selQpc = 0;          // QPC of the last GKT rebuild request
volatile long g_rebuilds[2] = {0, 0};  // per player, finished GKT rebuilds
LARGE_INTEGER g_freq{};

double MsSince(LONG64 t0) {
    LARGE_INTEGER now;

    QueryPerformanceCounter(&now);

    return g_freq.QuadPart ? double(now.QuadPart - t0) * 1000.0 / double(g_freq.QuadPart) : 0.0;
}

LONG64 Now() {
    LARGE_INTEGER n;

    QueryPerformanceCounter(&n);

    return n.QuadPart;
}

Snap Read(uintptr_t mgr, unsigned slot) {
    Snap s;

    __try {
        s.holder = UncheckedRead<uintptr_t>(mgr + kMgrSlots + slot * 4);
        if (!s.holder) {
            return s;
        }

        s.guitar = UncheckedRead<uintptr_t>(s.holder + kHolderGuitar);
        const uintptr_t st = UncheckedRead<uintptr_t>(s.holder + kHolderState);

        s.state = st ? UncheckedRead<int>(st + kStateReady) : -1;
        const uintptr_t prof = UncheckedRead<uintptr_t>(s.holder + kHolderProfile);

        if (prof) {
            s.count = UncheckedRead<uint8_t>(prof + kProfileCount);
            s.type = UncheckedRead<int>(prof + kProfileType);
        }

        if (s.guitar) {
            const uintptr_t info = UncheckedRead<uintptr_t>(s.guitar + kGuitarInfo);

            if (info) {
                s.count =
                    s.count * 100 + UncheckedRead<uint8_t>(info + rsxr::kInfoStrings);  // profile*100 + info (log only)
            }
        }
    } __except (Rsxr_FaultFilter(GetExceptionCode())) {
        s.state = -2;
    }

    return s;
}

namespace {
DWORD WINAPI Watcher(void*) {
    Snap last[2];
    LONG64 born[2] = {0, 0};
    bool readyLogged[2] = {true, true};
    bool slowLogged[2] = {true, true};
    long seenRebuilds[2] = {0, 0};

    while (g_lines < kLogCap) {
        Sleep(5);
        const uintptr_t mgr = g_rsxr_clite_mgr;
        if (!mgr || !g_rsxr_clite) {
            continue;
        }

        // A rebuild usually reuses the old guitar's address, so a finished rebuild counts as a new guitar here.
        for (unsigned i = 0; i < 2; ++i) {
            const long rebuilds = g_rebuilds[i];
            const bool rebuilt = rebuilds != seenRebuilds[i];

            seenRebuilds[i] = rebuilds;
            const Snap s = Read(mgr, i);
            // A rebuild is identified by the guitar object. The holder and profile can stay while the guitar
            // is rebuilt.
            const bool holderNew = s.holder != last[i].holder;
            const bool guitarNew = (s.guitar && s.guitar != last[i].guitar) || (rebuilt && s.guitar);

            if ((holderNew || guitarNew) && s.holder) {
                slowLogged[i] = false;
            }

            if (s.holder && !readyLogged[i] && !slowLogged[i] && s.state != 3 && MsSince(born[i]) > 10000.0) {
                slowLogged[i] = true;  // a guitar that never finishes loading holds the song in state 1

                if (RsxrLog_Upto(&g_lines, kLogCap)) {
                    RsxrLog("clite: slot %u guitar %08X NOT ready 10 s after it appeared (state %d, count "
                            "profile*100+info %d)",
                            i, unsigned(s.guitar), s.state, s.count);
                }
            }

            if (holderNew || guitarNew) {
                if (holderNew || rebuilt || !born[i]) {
                    born[i] = Now();
                }
                readyLogged[i] = false;
                const LONG64 sel = g_selQpc;

                if (RsxrLog_Upto(&g_lines, kLogCap)) {
                    RsxrLog("clite: slot %u %s %08X (guitar %08X, profile type %d, count profile*100+info %d, "
                            "state %d)%s%.1f ms after the last clite request",
                            i, holderNew ? "new guitar holder" : "new guitar in holder", unsigned(s.holder),
                            unsigned(s.guitar), s.type, s.count, s.state, sel ? ", " : " - ", sel ? MsSince(sel) : 0.0);
                }
            }

            if (s.holder && !readyLogged[i] && s.state == 3) {
                readyLogged[i] = true;
                const LONG64 sel = g_selQpc;

                if (RsxrLog_Upto(&g_lines, kLogCap)) {
                    RsxrLog("clite: slot %u guitar %08X READY (state 3) %.1f ms after the holder appeared%s%.1f ms "
                            "after the last clite request; count profile*100+info %d, type %d",
                            i, unsigned(s.guitar), MsSince(born[i]), sel ? ", " : " - ", sel ? MsSince(sel) : 0.0,
                            s.count, s.type);
                }
            }

            last[i] = s;
        }
    }

    return 0;
}
}  // namespace

void StartWatcher() {
    QueryPerformanceFrequency(&g_freq);
    if (HANDLE h = CreateThread(nullptr, 0, &Watcher, nullptr, 0, nullptr)) {
        CloseHandle(h);
    }
}
}  // namespace rsxrclite::internal
