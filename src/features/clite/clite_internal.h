// Private to features/clite: state and helpers shared by hooks.cpp and watcher.cpp.
#pragma once

#include "features/clite/clite.h"
#include "platform/field.h"
#include "platform/log.h"
#include <windows.h>

namespace rsxrclite::internal {
// Cap of the clite log lines. The watcher stops once it is reached.
constexpr long kLogCap = 400;
extern volatile long g_lines;

// Logs while g_lines is below kLogCap.
template <class... A>
void CliteLog(const char* fmt, A... args) {
    if (RsxrLog_Upto(&g_lines, kLogCap)) {
        RsxrLog(fmt, args...);
    }
}

extern volatile LONG64 g_selQpc;
extern volatile uint32_t g_loadPlayer;
extern volatile long g_rebuilds[2];  // per player
extern LARGE_INTEGER g_freq;

double MsSince(LONG64 t0);
LONG64 Now();

using rsxrmem::UncheckedRead;

struct Snap {
    uintptr_t holder = 0, guitar = 0;
    int state = -1;
    int count = -1;
    int type = -1;
};

Snap Read(uintptr_t mgr, unsigned slot);
void Attach(uintptr_t holder);

// Starts the log-only rebuild timing thread (watcher.cpp).
void StartWatcher();
}  // namespace rsxrclite::internal
