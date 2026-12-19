// The registry lookups (issue #642). They run without the writer lock of hooks.cpp on the game's threads: each reads a
// consistent copy of an entry (RsxrNs_ReadEntry) and returns a pointer into an array that stays allocated until a
// later song free (hooks_retire.cpp).
#include "features/nslot/hooks.h"
#include "features/nslot/nslot.h"
#include <windows.h>
#include <cstdint>

namespace {

using namespace rsxrns;

// Redirected pointers can be retained by render objects. Keep the failure records immutable, process-lived and
// constant-initialized: even allocation failure / registry exhaustion must leave every widened reader in bounds.
struct EmptyRecords {
    alignas(4) uint8_t t8[kT8Size] = {}, c8[kC8Size] = {};

    constexpr EmptyRecords() {
        for (uint32_t i = kTplFrets; i < kTplName; ++i) {
            t8[i] = 0xFF;  // stock frets, fingers and MIDI: no chord notes
        }

        for (uint32_t i = kT8Frets; i < kT8Slots; ++i) {
            t8[i] = 0xFF;
        }

        t8[kT8Slots] = 6;

        for (uint32_t i = kCnSlideTo; i < kCnVib; ++i) {
            c8[i] = 0xFF;
        }

        for (uint32_t i = kC8SlideTo; i < kC8Vib; ++i) {
            c8[i] = 0xFF;
        }
    }
};

constexpr EmptyRecords kEmptyRecords;

// The write sequence of each registry entry (a seqlock; g_rsxr_ns keeps its 32-byte layout for the asm lookups). It is
// odd while a writer changes the entry. RsxrNs_ReadEntry reads it before and after the fields and treats a change as
// a miss, so a reader never combines a begin, array and count from different builds. The depth lets the guarded
// writers nest (ClearLocked calls DropArraysLocked); it is only touched under the writer lock.
volatile LONG g_seq[kRsxrNsEntries] = {};
int g_depth[kRsxrNsEntries] = {};

// The fields of one record kind in a registry entry: the stock vector begin, the superset array, its record count and
// the size of one superset record.
struct RecordKind {
    uintptr_t RsxrNsEntry::* begin;
    uintptr_t RsxrNsEntry::* array;
    uint32_t RsxrNsEntry::* count;
    uint32_t size;
};

constexpr RecordKind kTplKind{&RsxrNsEntry::tplBegin, &RsxrNsEntry::t8, &RsxrNsEntry::tplCount, kT8Size};
constexpr RecordKind kCnKind{&RsxrNsEntry::cnBegin, &RsxrNsEntry::c8, &RsxrNsEntry::cnCount, kC8Size};

// The superset record that `ptr` points at inside a registered array of kind `k`, or nullptr.
const uint8_t* AsRecord(const RecordKind& k, const void* ptr) {
    const uintptr_t p = reinterpret_cast<uintptr_t>(ptr);

    for (int i = 0; i < kRsxrNsEntries; ++i) {
        RsxrNsEntry e;

        if (!RsxrNs_ReadEntry(i, &e)) {
            continue;
        }

        const uintptr_t array = e.*k.array;

        if (!(e.*k.begin) || !array) {
            continue;
        }
        if (p >= array && p < array + static_cast<uintptr_t>(e.*k.count) * k.size && (p - array) % k.size == 0) {
            return reinterpret_cast<const uint8_t*>(p);
        }
    }

    return nullptr;
}

// The superset record `id` of the registered stock vector `begin` of kind `k`, or 0 on a miss.
uint32_t FindRecord(const RecordKind& k, uint32_t begin, uint32_t id) {
    if (!begin) {
        return 0;
    }

    for (int i = 0; i < kRsxrNsEntries; ++i) {
        // A cheap first look, then a consistent copy of a matching entry.
        if (*reinterpret_cast<const volatile uintptr_t*>(&(g_rsxr_ns[i].*k.begin)) != begin) {
            continue;
        }

        RsxrNsEntry e;

        if (RsxrNs_ReadEntry(i, &e) && e.*k.begin == begin && e.*k.array && id < e.*k.count) {
            return static_cast<uint32_t>(e.*k.array) + id * k.size;
        }
    }

    return 0;
}

}  // namespace

RsxrNsWriteGuard::RsxrNsWriteGuard(RsxrNsEntry* e) : i_(static_cast<int>(e - g_rsxr_ns)) {
    if (g_depth[i_]++ == 0) {
        InterlockedIncrement(&g_seq[i_]);
    }
}

RsxrNsWriteGuard::~RsxrNsWriteGuard() {
    if (--g_depth[i_] == 0) {
        InterlockedIncrement(&g_seq[i_]);
    }
}

const uint8_t* RsxrNs_AsT8(const void* tpl) {
    return tpl == kEmptyRecords.t8 ? kEmptyRecords.t8 : AsRecord(kTplKind, tpl);
}

const uint8_t* RsxrNs_AsC8(const void* cn) {
    return cn == kEmptyRecords.c8 ? kEmptyRecords.c8 : AsRecord(kCnKind, cn);
}

uint32_t RsxrNs_FindTplRecord(uint32_t begin, uint32_t id) {
    return FindRecord(kTplKind, begin, id);
}

bool RsxrNs_ReadEntry(int i, RsxrNsEntry* out) {
    if (i < 0 || i >= kRsxrNsEntries) {
        return false;
    }

    // Volatile reads keep their order (and are acquire loads on x86), so the fields are read between the two sequence
    // reads, once each.
    const LONG seq = ReadAcquire(&g_seq[i]);

    if (seq & 1) {
        return false;
    }

    const volatile RsxrNsEntry& e = g_rsxr_ns[i];

    out->tplBegin = e.tplBegin;
    out->tplCount = e.tplCount;
    out->t8 = e.t8;
    out->cnBegin = e.cnBegin;
    out->cnCount = e.cnCount;
    out->c8 = e.c8;
    out->song = e.song;
    out->origCn = e.origCn;

    return ReadAcquire(&g_seq[i]) == seq;
}

const uint8_t* RsxrNs_T8ForStockTpl(const void* tpl) {
    const uintptr_t p = reinterpret_cast<uintptr_t>(tpl);

    for (int i = 0; i < kRsxrNsEntries; ++i) {
        RsxrNsEntry e;

        if (!RsxrNs_ReadEntry(i, &e)) {
            continue;
        }
        if (e.tplBegin && e.t8 && p >= e.tplBegin && p < e.tplBegin + e.tplCount * kTplSize &&
            (p - e.tplBegin) % kTplSize == 0) {
            return reinterpret_cast<const uint8_t*>(e.t8 + (p - e.tplBegin) / kTplSize * kT8Size);
        }
    }

    return nullptr;
}

const uint8_t* RsxrNs_T8ForSong(const void* song, uint32_t id) {
    for (int i = 0; i < kRsxrNsEntries; ++i) {
        RsxrNsEntry e;

        if (!RsxrNs_ReadEntry(i, &e)) {
            continue;
        }
        if (e.song == reinterpret_cast<uintptr_t>(song) && e.tplBegin && e.t8 && id < e.tplCount) {
            return reinterpret_cast<const uint8_t*>(e.t8 + id * kT8Size);
        }
    }

    return nullptr;
}

uint32_t RsxrNs_TplRecord(uint32_t begin, uint32_t id) {
    const uint32_t record = RsxrNs_FindTplRecord(begin, id);

    return record ? record : static_cast<uint32_t>(reinterpret_cast<uintptr_t>(kEmptyRecords.t8));
}

uint32_t RsxrNs_CnRecord(uint32_t begin, uint32_t id) {
    const uint32_t record = FindRecord(kCnKind, begin, id);

    return record ? record : static_cast<uint32_t>(reinterpret_cast<uintptr_t>(kEmptyRecords.c8));
}
