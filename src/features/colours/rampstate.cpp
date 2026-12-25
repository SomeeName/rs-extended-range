// The ramp candidate table. It lists the stock ramp textures found in the engine's texture list.
#include "features/colours/state.h"
#include "model/groups.h"
#include "platform/log.h"
#include <windows.h>
#include <cstring>

namespace {
using rsxrcolour::g_colour;
}  // namespace

int RsxrCand_Add(void* d3d, RsxrFamily f, const char* path, uintptr_t obj) {
    if (!d3d) {
        return -1;
    }

    // Copy the game's file name before taking the lock. A fault while reading it is caught by RsxrMid_Guard further
    // up and must not leave addLock held.
    char name[sizeof g_colour.cands[0].path] = {};

    for (size_t i = 0; path && path[i] && i < sizeof name - 1; ++i) {
        name[i] = path[i];
    }

    AcquireSRWLockExclusive(&g_colour.addLock);
    const LONG n = g_colour.candCount;
    int idx = -1, freeSlot = -1;

    for (LONG i = 0; i < n; ++i) {
        if (g_colour.cands[i].d3d == d3d) {
            idx = int(i);
            break;
        }

        if (freeSlot < 0 && g_colour.cands[i].state == RsxrCandState::Retired) {
            freeSlot = int(i);
        }
    }

    if (idx < 0 && (freeSlot >= 0 || n < kRsxrMaxCands)) {
        const int slot = freeSlot >= 0 ? freeSlot : int(n);
        RsxrCand& c = g_colour.cands[slot];

        c.d3d = nullptr;  // a reused slot: unpublished while it is rewritten
        c.family = f;
        c.state = RsxrCandState::Pending;
        c.logged = false;
        c.colourGeneration = 0;
        c.retries = 0;
        c.retryAtMs = 0;
        c.obj = obj;
        std::memcpy(c.path, name, sizeof c.path);
        // Publish with full barriers, so the fields are visible before the pointer and the count.
        InterlockedExchangePointer(const_cast<void**>(&c.d3d), d3d);
        if (slot == int(n)) {
            InterlockedExchange(&g_colour.candCount, n + 1);
        }
        idx = slot;
    }

    ReleaseSRWLockExclusive(&g_colour.addLock);

    return idx;
}

RsxrCand* RsxrCand_Find(const void* d3d) {
    if (!d3d) {
        return nullptr;
    }

    const LONG n = g_colour.candCount;

    for (LONG i = 0; i < n; ++i) {
        if (g_colour.cands[i].d3d == d3d) {
            return &g_colour.cands[i];
        }
    }

    return nullptr;
}

int RsxrCand_Count() {
    return int(g_colour.candCount);
}

RsxrCand* RsxrCand_At(int i) {
    return i >= 0 && i < int(g_colour.candCount) ? &g_colour.cands[i] : nullptr;
}

bool RsxrCand_Claim(RsxrCand* c, const void* d3d) {
    if (!c || !d3d) {
        return false;
    }

    AcquireSRWLockExclusive(&g_colour.addLock);
    const bool ok = c->d3d == d3d && (c->state == RsxrCandState::Pending || c->state == RsxrCandState::Retry);

    if (ok) {
        c->state = RsxrCandState::Busy;
    }
    ReleaseSRWLockExclusive(&g_colour.addLock);

    return ok;
}

bool RsxrCand_Retire(RsxrCand* c, const void* d3d, bool byOwner) {
    if (!c || !d3d) {
        return false;
    }

    AcquireSRWLockExclusive(&g_colour.addLock);
    const RsxrCandState s = c->state;
    const bool ok = c->d3d == d3d && s != RsxrCandState::Retired && (byOwner || s != RsxrCandState::Busy);

    if (ok) {
        InterlockedExchangePointer(const_cast<void**>(&c->d3d), nullptr);  // Find stops matching first
        c->state = RsxrCandState::Retired;
        c->obj = 0;
    }

    ReleaseSRWLockExclusive(&g_colour.addLock);

    return ok;
}

RsxrCand* RsxrCand_NextEager(uint32_t nowMs) {
    const LONG n = g_colour.candCount;

    for (LONG i = 0; i < n; ++i) {
        RsxrCand& c = g_colour.cands[i];
        const RsxrCandState s = c.state;
        if (!c.d3d || c.family == RsxrFamily::Embedded) {
            continue;
        }

        if (s == RsxrCandState::Pending || (s == RsxrCandState::Retry && int32_t(nowMs - c.retryAtMs) >= 0)) {
            return &c;
        }
    }

    return nullptr;
}

unsigned RsxrCand_RepaintAll() {
    unsigned n = 0;

    AcquireSRWLockExclusive(&g_colour.addLock);

    for (LONG i = 0; i < g_colour.candCount; ++i) {
        if (g_colour.cands[i].d3d && g_colour.cands[i].state == RsxrCandState::Painted) {
            g_colour.cands[i].state = RsxrCandState::Pending;
            ++n;
        }
    }

    ReleaseSRWLockExclusive(&g_colour.addLock);

    return n;
}

void RsxrRamp_CountPaint(bool ok) {
    InterlockedIncrement(ok ? &g_colour.paints : &g_colour.paintFails);
}

void RsxrRamp_CountFault() {
    InterlockedIncrement(&g_colour.faults);
}

void RsxrRamp_LogStats() {
    constexpr unsigned kCandStates = unsigned(RsxrCandState::Retired) + 1;
    unsigned st[kCandStates] = {};  // indexed by RsxrCandState
    const LONG n = g_colour.candCount;

    for (LONG i = 0; i < n; ++i) {
        const unsigned s = unsigned(g_colour.cands[i].state);

        if (s < kCandStates) {
            ++st[s];
        }
    }

    st[unsigned(RsxrCandState::Pending)] += st[unsigned(RsxrCandState::Busy)];
    const unsigned live = unsigned(n) - st[unsigned(RsxrCandState::Retired)];

    RsxrLog("ramp stats: paints=%u paint-failures=%u faults=%u candidates %u (painted %u, refused %u, retry %u, "
            "pending %u)",
            unsigned(g_colour.paints), unsigned(g_colour.paintFails), unsigned(g_colour.faults), live,
            st[unsigned(RsxrCandState::Painted)], st[unsigned(RsxrCandState::Refused)],
            st[unsigned(RsxrCandState::Retry)], st[unsigned(RsxrCandState::Pending)]);
}

void RsxrCand_ResetForTests() {
    AcquireSRWLockExclusive(&g_colour.addLock);
    InterlockedExchange(&g_colour.candCount, 0);
    std::memset(g_colour.cands, 0, sizeof g_colour.cands);
    ReleaseSRWLockExclusive(&g_colour.addLock);
    InterlockedExchange(&g_colour.paints, 0);
    InterlockedExchange(&g_colour.paintFails, 0);
    InterlockedExchange(&g_colour.faults, 0);
}
