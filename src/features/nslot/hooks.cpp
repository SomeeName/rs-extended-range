#include "features/nslot/hooks.h"
#include "features/extras/extras.h"
#include "features/nslot/nslot.h"
#include "platform/log.h"
#include "platform/safecopy.h"
#include <windows.h>
#include <cstdarg>
#include <cstdio>
#include <cstring>
#include <memory>
#include <new>

extern "C" __declspec(dllexport) RsxrNsEntry g_rsxr_ns[kRsxrNsEntries] = {};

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

SRWLOCK g_lock = SRWLOCK_INIT;  // writers only (loader thread, song destructor); readers are lock-free
volatile long g_logLines = 0;   // lines written by Log, for the whole process (never reset)

using namespace rsxrnslot;

uint8_t* Alloc(RsxrAllocKind kind, size_t n) {
    uint8_t* p = n ? static_cast<uint8_t*>(HeapAlloc(GetProcessHeap(), HEAP_ZERO_MEMORY, n)) : nullptr;

    if (p) {
        RsxrAlloc_Inc(kind);
    }

    return p;
}

void Free(RsxrAllocKind kind, uintptr_t p) {
    if (!p) {
        return;
    }

    HeapFree(GetProcessHeap(), 0, reinterpret_cast<void*>(p));
    RsxrAlloc_Dec(kind);
}

RsxrNsEntry* FindLocked(uintptr_t song) {
    for (auto& e : g_rsxr_ns) {
        if (e.song == song) {
            return &e;
        }
    }

    return nullptr;
}

// Writer lock held. Preserve song/origCn so a failed post-process can retry.
void DropArraysLocked(RsxrNsEntry* e) {
    // Unpublish first (readers compare the begin pointers), then free.
    InterlockedExchange(reinterpret_cast<volatile LONG*>(&e->tplBegin), 0);
    InterlockedExchange(reinterpret_cast<volatile LONG*>(&e->cnBegin), 0);
    MemoryBarrier();
    Free(kAkNsT8, e->t8);
    Free(kAkNsC8, e->c8);
    e->t8 = e->c8 = 0;
    e->tplCount = e->cnCount = 0;
}

void ClearLocked(RsxrNsEntry* e) {
    DropArraysLocked(e);
    e->origCn = 0;
    e->song = 0;
}

struct SongView {
    Vec tpl, cn, tuning, levels;
    uint8_t capo = 0;
    int16_t tun[16] = {};
    int n = 0;
};

bool ReadSong(const void* song, SongView* v) {
    if (!ReadVec(song, kSongTemplates, &v->tpl) || !ReadVec(song, kSongChordNotes, &v->cn) ||
        !ReadVec(song, kSongTuning, &v->tuning) || !ReadVec(song, kSongLevels, &v->levels) ||
        !Rsxr_SafeCopy(&v->capo, static_cast<const uint8_t*>(song) + kSongCapo, 1)) {
        return false;
    }

    // A stock vector may fit in the address space while its larger T8/C8 array does not.
    // Reject partial records and validate counts before the 32-bit allocation products.
    const size_t templates = v->tpl.end - v->tpl.begin, chordNotes = v->cn.end - v->cn.begin;
    if (templates % kTplSize || chordNotes % kCnSize || templates / kTplSize > SIZE_MAX / kT8Size ||
        chordNotes / kCnSize > SIZE_MAX / kC8Size || (v->tuning.end - v->tuning.begin) % 2 ||
        (v->levels.end - v->levels.begin) % kLevelSize) {
        return false;
    }

    v->n = static_cast<int>((v->tuning.end - v->tuning.begin) / 2);
    if (v->n > 16) {
        v->n = 16;
    }

    return v->n == 0 ||
           Rsxr_SafeCopy(v->tun, reinterpret_cast<const void*>(v->tuning.begin), static_cast<size_t>(v->n) * 2);
}

// Extended columns of template t: the extension block, or empty when no block is present.
void ExtCols(const rsxrext::Block* b, uint32_t t, Col ext[2]) {
    ext[0] = ext[1] = Col();
    if (!b) {
        return;
    }

    for (int i = 0; i < 2; ++i) {
        int f, g;

        if (b->TemplateColumn(t, kExtraSlot + i, &f, &g)) {
            ext[i] = Col{f, g};
        }
    }
}

// Builds (or rebuilds in place) the T8 array of a song. Returns the number of templates with an
// extended column.
int BuildTemplates(RsxrNsEntry* e, const SongView& v, const rsxrext::Block* b) {
    const uint32_t count = static_cast<uint32_t>((v.tpl.end - v.tpl.begin) / kTplSize);
    // Called with the writer lock held: failure must return normally so the caller unlocks.
    std::unique_ptr<uint8_t[]> stock(new (std::nothrow) uint8_t[static_cast<size_t>(count) * kTplSize + 1]);
    if (!stock) {
        return -1;
    }
    if (count && !Rsxr_SafeCopy(stock.get(), reinterpret_cast<const void*>(v.tpl.begin), count * kTplSize)) {
        return -1;
    }

    // Unpublish before any write. A rebuild with the same count rewrites the records in place, and the lock-free
    // readers must not see them half written.
    InterlockedExchange(reinterpret_cast<volatile LONG*>(&e->tplBegin), 0);

    if (!e->t8 || e->tplCount != count) {
        Free(kAkNsT8, e->t8);
        e->t8 = reinterpret_cast<uintptr_t>(Alloc(kAkNsT8, static_cast<size_t>(count) * kT8Size));
        e->tplCount = count;
        if (count && !e->t8) {
            return -1;
        }
    }

    int ext = 0;

    for (uint32_t t = 0; t < count; ++t) {
        const uint8_t* tpl = stock.get() + t * kTplSize;
        Col c[2];

        ExtCols(b, t, c);
        uint8_t* out = reinterpret_cast<uint8_t*>(e->t8) + t * kT8Size;

        BuildT8(tpl, c, v.tun, v.n, v.capo, out);
        if (out[kT8Used] & kT8UsedExtra) {
            ++ext;
        }
    }

    MemoryBarrier();
    InterlockedExchange(reinterpret_cast<volatile LONG*>(&e->tplBegin), static_cast<LONG>(v.tpl.begin));

    return ext;
}

// The first note that uses a ChordNotes record Fixup appended (index >= origCn), and its chord (-1: none found).
struct User {
    uint32_t noteMask = 0;
    int32_t chord = -1;
};

// One pass over every level's notes: users[r - origCn] for each appended record r < count. Stops at the first
// unreadable note vector or note (the records not found by then keep chord -1).
void FindUsers(const SongView& v, uint32_t origCn, uint32_t count, User* users) {
    const size_t levels = (v.levels.end - v.levels.begin) / kLevelSize;

    for (size_t l = 0; l < levels; ++l) {
        Vec notes;
        if (!ReadVec(reinterpret_cast<const void*>(v.levels.begin + l * kLevelSize), kLevelNotes, &notes)) {
            return;
        }

        for (uintptr_t p = notes.begin; p + kNoteSize <= notes.end; p += kNoteSize) {
            int32_t ids[2];
            uint32_t mask;
            if (!Rsxr_SafeCopy(ids, reinterpret_cast<const void*>(p + kNoteChordIds), 8) ||
                !Rsxr_SafeCopy(&mask, reinterpret_cast<const void*>(p + kNoteMask), 4)) {
                return;
            }

            const uint32_t r = static_cast<uint32_t>(ids[1]);

            if (ids[0] >= 0 && ids[1] >= 0 && r >= origCn && r < count && users[r - origCn].chord < 0) {
                users[r - origCn] = User{mask, ids[0]};
            }
        }
    }
}

void Log(const char* fmt, ...) {
    if (!RsxrLog_Upto(&g_logLines, 400)) {
        return;
    }

    char buf[600];
    va_list a;

    va_start(a, fmt);
    std::vsnprintf(buf, sizeof buf, fmt, a);
    va_end(a);
    RsxrLog("%s", buf);
}

// ChordNotes record r loaded with the song: the strings 6/7 technique of the extension block's CHNT section.
// Returns how many of the two carry a technique.
int BlockTech(const rsxrext::Block& block, uint32_t r, Tech* t, const Tech** tp) {
    int fromBlock = 0;

    for (int i = 0; i < 2; ++i) {
        const int c = block.Column(kExtraSlot + i);
        const size_t at = static_cast<size_t>(r) * block.strings.size() + static_cast<size_t>(c);
        if (c < 0 || at >= block.tech.size()) {
            continue;
        }

        const rsxrext::Tech& x = block.tech[at];

        t[i].mask = x.mask;
        t[i].slideTo = x.slideTo;
        t[i].slideUnpitchTo = x.slideUnpitchTo;
        t[i].vibrato = x.vibrato;
        t[i].bends = x.bends.empty() ? nullptr : x.bends.data();
        t[i].bendCount = static_cast<int>(x.bends.size());
        tp[i] = &t[i];
        fromBlock += x.mask != 0;
    }

    return fromBlock;
}

// ChordNotes record r added by Fixup: the strings 6/7 technique synthesized from its user note and chord template.
// Returns how many were synthesized.
int SynthTech(const RsxrNsEntry& e, const User& u, uint8_t capo, Tech* t, const Tech** tp) {
    if (u.chord < 0 || static_cast<uint32_t>(u.chord) >= e.tplCount) {
        return 0;
    }

    const int8_t* f = reinterpret_cast<const int8_t*>(e.t8 + u.chord * kT8Size + kT8Frets);
    int synth = 0;

    for (int i = 0; i < 2; ++i) {
        t[i].mask = SynthMask(u.noteMask, f[kExtraSlot + i], capo);

        if (t[i].mask) {
            tp[i] = &t[i];
            ++synth;
        }
    }

    return synth;
}

// The outcome of FillC8Locked: on failure the scratch buffers were not allocated or record `bad` was unreadable.
struct C8Fill {
    bool ok = true, noScratch = false;
    uint32_t bad = 0;
    int fromBlock = 0, synth = 0;
};

// Builds C8 record by record from the song's ChordNotes and the strings 6/7 technique. Caller holds g_lock.
C8Fill FillC8Locked(RsxrNsEntry* e, const SongView& v, const rsxrext::Block* block, uint32_t count) {
    C8Fill out;
    std::unique_ptr<uint8_t[]> rec(new (std::nothrow) uint8_t[kCnSize]);

    if (!rec) {
        out.ok = false;
        out.noScratch = true;
        return out;
    }

    // Appended records' users, found in one pass before the loop (not one note scan per record under g_lock).
    const uint32_t appended = count > e->origCn ? count - e->origCn : 0;
    std::unique_ptr<User[]> users(appended ? new (std::nothrow) User[appended] : nullptr);

    if (appended && !users) {
        out.ok = false;
        out.noScratch = true;
        return out;
    }

    if (appended) {
        FindUsers(v, e->origCn, count, users.get());
    }

    for (uint32_t r = 0; r < count; ++r) {
        if (!Rsxr_SafeCopy(rec.get(), reinterpret_cast<const void*>(v.cn.begin + r * kCnSize), kCnSize)) {
            out.ok = false;
            out.bad = r;
            return out;
        }

        Tech t[2];
        const Tech* tp[2] = {nullptr, nullptr};

        if (r < e->origCn && block && block->hasChordNotes) {
            out.fromBlock += BlockTech(*block, r, t, tp);
        } else if (r >= e->origCn && users) {
            out.synth += SynthTech(*e, users[r - e->origCn], v.capo, t, tp);
        }

        BuildC8(rec.get(), tp[0], tp[1], reinterpret_cast<uint8_t*>(e->c8) + r * kC8Size);
    }

    return out;
}

// Replaces the C8 array of a locked entry with one built for `count` ChordNotes records and publishes it. On a failure
// it writes the reason into `why` and returns false, and the caller then drops both arrays.
bool BuildC8Locked(RsxrNsEntry* e, const SongView& v, const rsxrext::Block* block, uint32_t count, C8Fill* fill,
                   char (&why)[64]) {
    InterlockedExchange(reinterpret_cast<volatile LONG*>(&e->cnBegin), 0);
    Free(kAkNsC8, e->c8);
    e->c8 = reinterpret_cast<uintptr_t>(Alloc(kAkNsC8, static_cast<size_t>(count) * kC8Size));
    e->cnCount = count;

    if (count && !e->c8) {
        std::snprintf(why, sizeof why, "C8 allocation failed");
        return false;
    }

    if (!count) {
        return true;
    }

    *fill = FillC8Locked(e, v, block, count);

    // An incomplete array must never reach the lock-free redirect readers. Both arrays stay unpublished, and a later
    // post-process can retry.
    if (!fill->ok) {
        if (fill->noScratch) {
            std::snprintf(why, sizeof why, "scratch allocation failed");
        } else {
            std::snprintf(why, sizeof why, "ChordNotes record %u unreadable", fill->bad);
        }

        return false;
    }

    MemoryBarrier();
    InterlockedExchange(reinterpret_cast<volatile LONG*>(&e->cnBegin), static_cast<LONG>(v.cn.begin));

    return true;
}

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

    for (const auto& e : g_rsxr_ns) {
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
    for (const auto& e : g_rsxr_ns) {
        if (begin && e.*k.begin == begin && e.*k.array && id < e.*k.count) {
            return static_cast<uint32_t>(e.*k.array) + id * k.size;
        }
    }

    return 0;
}

}  // namespace

void RsxrNs_OnSngLoaded(void* song) {
    try {
        if (!song) {
            return;
        }

        SongView v;

        if (!ReadSong(song, &v)) {
            AcquireSRWLockExclusive(&g_lock);
            if (auto* e = FindLocked(reinterpret_cast<uintptr_t>(song))) {
                ClearLocked(e);
            }
            ReleaseSRWLockExclusive(&g_lock);
            Log("nslot: SNG %p load refused: unreadable, partial, or oversized vectors; T8/C8 unpublished", song);
            return;
        }

        const auto block = RsxrExt_Find(song);

        AcquireSRWLockExclusive(&g_lock);
        RsxrNsEntry* e = FindLocked(reinterpret_cast<uintptr_t>(song));

        if (e) {
            ClearLocked(e);  // a recycled song object
        } else {
            e = FindLocked(0);
        }

        if (!e) {
            ReleaseSRWLockExclusive(&g_lock);
            Log("nslot: SNG %p: no free registry slot (%d songs live); using empty chords", song, kRsxrNsEntries);
            return;
        }

        e->song = reinterpret_cast<uintptr_t>(song);
        e->origCn = static_cast<uint32_t>((v.cn.end - v.cn.begin) / kCnSize);
        const int ext = BuildTemplates(e, v, block.get());

        if (ext < 0) {
            DropArraysLocked(e);
        }

        // The entry may change once the lock is released: log from copies.
        const uint32_t tplCount = e->tplCount, origCn = e->origCn;
        void* const t8 = reinterpret_cast<void*>(e->t8);

        ReleaseSRWLockExclusive(&g_lock);

        if (ext < 0) {
            Log("nslot: SNG %p load failed: template copy/allocation failed; T8 unpublished", song);
            return;
        }

        Log("nslot: SNG %p: %u templates -> T8 %p (%d with a 7th/8th-string column, from %s), %u tuning entries, "
            "capo %u, %u ChordNotes, tid %lu",
            song, tplCount, t8, ext, block ? "the extension block" : "nothing", v.n, v.capo, origCn,
            GetCurrentThreadId());
    } catch (...) {
    }
}

extern "C" void __cdecl RsxrNs_OnPostProcessed(void* song) {
    try {
        if (!song) {
            return;
        }

        SongView v;

        if (!ReadSong(song, &v)) {
            AcquireSRWLockExclusive(&g_lock);
            if (auto* e = FindLocked(reinterpret_cast<uintptr_t>(song))) {
                DropArraysLocked(e);
            }
            ReleaseSRWLockExclusive(&g_lock);
            Log("nslot: SNG %p post-process refused: unreadable, partial, or oversized vectors; T8/C8 unpublished",
                song);
            return;
        }

        const auto block = RsxrExt_Find(song);

        AcquireSRWLockExclusive(&g_lock);
        RsxrNsEntry* e = FindLocked(reinterpret_cast<uintptr_t>(song));

        if (!e) {
            ReleaseSRWLockExclusive(&g_lock);
            return;
        }

        const int ext = BuildTemplates(e, v, block.get());  // PostProcess rewrote names / capo frets
        const uint32_t count = static_cast<uint32_t>((v.cn.end - v.cn.begin) / kCnSize);
        C8Fill fill;
        char why[64] = "template copy/allocation failed";

        if (ext < 0 || !BuildC8Locked(e, v, block.get(), count, &fill, why)) {
            DropArraysLocked(e);
            ReleaseSRWLockExclusive(&g_lock);
            Log("nslot: SNG %p post-process failed: %s; T8/C8 unpublished", song, why);
            return;
        }

        // The entry may change once the lock is released: log from copies.
        const uint32_t origCn = e->origCn;
        void* const c8 = reinterpret_cast<void*>(e->c8);

        ReleaseSRWLockExclusive(&g_lock);
        Log("nslot: SNG %p post-processed: T8 re-synced (%d with an extended column), %u ChordNotes (%u loaded, %u "
            "added by Fixup) -> C8 %p (%d extended technique entries from the block, %d synthesized), tid %lu",
            song, ext, count, origCn, count > origCn ? count - origCn : 0, c8, fill.fromBlock, fill.synth,
            GetCurrentThreadId());
    } catch (...) {
    }
}

extern "C" void __cdecl RsxrNs_OnSongFree(void* song) {
    kRsxrNsSongFreed(song);  // the chord diagrams drop what they keep for the song

    try {
        if (!song) {
            return;
        }

        AcquireSRWLockExclusive(&g_lock);
        RsxrNsEntry* e = FindLocked(reinterpret_cast<uintptr_t>(song));

        if (e) {
            ClearLocked(e);
        }
        ReleaseSRWLockExclusive(&g_lock);
        // The thread that runs the SNG_Song destructor (SF1) - main (closed) or a loader (real).
        Log("nslot: SNG %p freed tid %lu%s", song, GetCurrentThreadId(), e ? " (had T8/C8)" : "");
    } catch (...) {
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

const uint8_t* RsxrNs_T8ForStockTpl(const void* tpl) {
    const uintptr_t p = reinterpret_cast<uintptr_t>(tpl);

    for (const auto& e : g_rsxr_ns) {
        if (e.tplBegin && e.t8 && p >= e.tplBegin && p < e.tplBegin + e.tplCount * kTplSize &&
            (p - e.tplBegin) % kTplSize == 0) {
            return reinterpret_cast<const uint8_t*>(e.t8 + (p - e.tplBegin) / kTplSize * kT8Size);
        }
    }

    return nullptr;
}

const uint8_t* RsxrNs_T8ForSong(const void* song, uint32_t id) {
    for (const auto& e : g_rsxr_ns) {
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

int RsxrNs_LiveSongs() {
    int n = 0;

    for (const auto& e : g_rsxr_ns) {
        n += e.song != 0;
    }

    return n;
}

extern "C" void __cdecl RsxrNs_OnEvalBuilt(uint8_t* eval, const uint8_t* tpl, const uint8_t* cn) {
    if (!eval) {
        return;
    }

    // Every template / ChordNotes pointer at play time is a T8 / C8 (TP*/CP*); anything else gets the
    // empty tails rather than bytes past a stock record.
    rsxrns::WriteEvalTails(eval, tpl ? RsxrNs_AsT8(tpl) : nullptr, cn ? RsxrNs_AsC8(cn) : nullptr);
}

extern "C" void __cdecl RsxrNs_Shift8(int32_t* out8, const int32_t* arr6, const uint8_t* tpl, int shift) {
    std::memcpy(out8, arr6, 6 * 4);
    const uint8_t* t8 = tpl ? RsxrNs_AsT8(tpl) : nullptr;

    for (int s = 6; s < 8; ++s) {
        int32_t m = -1;

        if (t8) {
            std::memcpy(&m, t8 + rsxrns::kT8Midi + 4 * s, 4);
        }
        out8[s] = m < 0 ? -1 : m + shift;
    }
}
