// The deferred free of unpublished T8/C8 arrays (issue #642). The registry lookups in hooks_lookup.cpp walk g_rsxr_ns
// without the lock and hand out pointers into the arrays, so a reader on another thread may still hold a record after
// a writer unpublished its array. Writers therefore retire an array instead of freeing it. It is freed only after a
// later song free AND at least kRetireMs later, whichever comes last.
//
// The game also keeps records it got from GetChord / GetChordNotes (TP1, CP1) in its own objects (trackers, chord
// spawn, the diagram holder), and our helpers read them back later. Each such pointer stands in for a pointer into the
// stock template or ChordNotes vector, which the stock game frees or reallocates at the same points (song destructor,
// reload, Fixup appending to ChordNotes). A game object that used one after that would already read freed memory in
// the stock game. The retired array lives until the next song free plus a second, which is later than that.
#include "features/extras/extras.h"
#include "features/nslot/hooks.h"
#include "features/nslot/nslot.h"
#include "platform/log.h"
#include <windows.h>
#include <cstdint>
#include <cstring>
#include <vector>

namespace {

struct Retired {
    RsxrAllocKind kind;
    uintptr_t p;
    uint32_t songFrees;  // g_songFrees when retired
    uint64_t tick;       // the clock when retired
};

constexpr uint64_t kRetireMs = 1000;
constexpr int kRetireCap = 4 * kRsxrNsEntries;  // T8 + C8 per entry, twice over; beyond that an array is leaked

// The callers already hold the writer lock of hooks.cpp. This lock also covers the test hooks and the count, and it
// is always taken last, so it cannot deadlock.
SRWLOCK g_retireLock = SRWLOCK_INIT;
Retired g_retired[kRetireCap] = {};
int g_retiredCount = 0;
uint32_t g_songFrees = 0;

uint64_t RealTick() {
    return GetTickCount64();
}

uint64_t (*g_tick)() = RealTick;

// Tests: freed arrays are filled with RsxrNs_kPoison and kept until poisoning is switched off, so a late read sees the
// poison instead of a block that was reused for the same bytes.
bool g_poison = false;
std::vector<void*> g_quarantine;
volatile long g_leakLogged = 0;

void FreeArray(RsxrAllocKind kind, uintptr_t array) {
    void* p = reinterpret_cast<void*>(array);

    if (g_poison) {
        const SIZE_T n = HeapSize(GetProcessHeap(), 0, p);

        if (n != static_cast<SIZE_T>(-1)) {
            std::memset(p, RsxrNs_kPoison, n);
        }
        g_quarantine.push_back(p);
    } else {
        HeapFree(GetProcessHeap(), 0, p);
    }

    RsxrAlloc_Dec(kind);
}

void FreeAt(int i) {
    FreeArray(g_retired[i].kind, g_retired[i].p);
    g_retired[i] = g_retired[--g_retiredCount];
}

}  // namespace

void RsxrNs_Retire(RsxrAllocKind kind, uintptr_t array) {
    if (!array) {
        return;
    }

    AcquireSRWLockExclusive(&g_retireLock);

    // When the list is full the oldest entry is dropped and its array leaked, not freed: it may have been retired
    // only milliseconds ago. Filling the list takes about 128 rebuilds without a song free, which the game does not do.
    if (g_retiredCount == kRetireCap) {
        int oldest = 0;

        for (int i = 1; i < g_retiredCount; ++i) {
            if (g_retired[i].tick < g_retired[oldest].tick) {
                oldest = i;
            }
        }

        if (RsxrLog_Once(&g_leakLogged)) {
            RsxrLog("nslot: retire list full (%d arrays without a song free); leaking the oldest", kRetireCap);
        }
        RsxrAlloc_Dec(g_retired[oldest].kind);
        g_retired[oldest] = g_retired[--g_retiredCount];
    }

    const int slot = g_retiredCount;

    if (slot >= 0 && slot < kRetireCap) {
        g_retired[slot] = {kind, array, g_songFrees, g_tick()};
        g_retiredCount = slot + 1;
    }

    ReleaseSRWLockExclusive(&g_retireLock);
}

void RsxrNs_RetireSongFree() {
    AcquireSRWLockExclusive(&g_retireLock);
    ++g_songFrees;
    const uint64_t now = g_tick();

    for (int i = 0; i < g_retiredCount;) {
        const Retired& r = g_retired[i];

        if (r.songFrees != g_songFrees && now - r.tick >= kRetireMs) {
            FreeAt(i);
        } else {
            ++i;
        }
    }

    ReleaseSRWLockExclusive(&g_retireLock);
}

int RsxrNs_RetiredArrays() {
    AcquireSRWLockShared(&g_retireLock);
    const int n = g_retiredCount;

    ReleaseSRWLockShared(&g_retireLock);

    return n;
}

void RsxrNs_SetTickForTests(uint64_t (*tick)()) {
    AcquireSRWLockExclusive(&g_retireLock);
    g_tick = tick ? tick : RealTick;
    ReleaseSRWLockExclusive(&g_retireLock);
}

void RsxrNs_FreeRetiredForTests() {
    AcquireSRWLockExclusive(&g_retireLock);

    while (g_retiredCount) {
        FreeAt(g_retiredCount - 1);
    }

    ReleaseSRWLockExclusive(&g_retireLock);
}

void RsxrNs_SetPoisonForTests(bool on) {
    AcquireSRWLockExclusive(&g_retireLock);
    g_poison = on;

    if (!on) {
        for (void* p : g_quarantine) {
            HeapFree(GetProcessHeap(), 0, p);
        }

        g_quarantine.clear();
    }

    ReleaseSRWLockExclusive(&g_retireLock);
}
