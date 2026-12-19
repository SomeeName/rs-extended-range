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
#include <vector>

extern "C" __declspec(dllexport) RsxrNsEntry g_rsxr_ns[kRsxrNsEntries] = {};

namespace {

using namespace rsxrns;

SRWLOCK g_lock = SRWLOCK_INIT;  // writers only (loader thread, song destructor); readers are lock-free (see Retire)

volatile long g_logLines = 0;  // lines written by Log, for the whole process (never reset)

using namespace rsxrnslot;

uint8_t* Alloc(RsxrAllocKind kind, size_t n) {
    uint8_t* p = n ? static_cast<uint8_t*>(HeapAlloc(GetProcessHeap(), HEAP_ZERO_MEMORY, n)) : nullptr;

    if (p) {
        RsxrAlloc_Inc(kind);
    }

    return p;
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
    RsxrNsWriteGuard w(e);

    // Unpublish first (readers compare the begin pointers), then retire: a lock-free reader may still hold a record.
    InterlockedExchange(reinterpret_cast<volatile LONG*>(&e->tplBegin), 0);
    InterlockedExchange(reinterpret_cast<volatile LONG*>(&e->cnBegin), 0);
    MemoryBarrier();
    RsxrNs_Retire(kAkNsT8, e->t8);
    RsxrNs_Retire(kAkNsC8, e->c8);
    e->t8 = e->c8 = 0;
    e->tplCount = e->cnCount = 0;
}

void ClearLocked(RsxrNsEntry* e) {
    RsxrNsWriteGuard w(e);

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

    // Every build fills a new array and retires the old one, so a record a reader already holds never changes.
    uint8_t* const t8 = Alloc(kAkNsT8, static_cast<size_t>(count) * kT8Size);

    if (count && !t8) {
        return -1;
    }

    int ext = 0;

    for (uint32_t t = 0; t < count; ++t) {
        const uint8_t* tpl = stock.get() + t * kTplSize;
        Col c[2];

        ExtCols(b, t, c);
        uint8_t* out = t8 + t * kT8Size;

        BuildT8(tpl, c, v.tun, v.n, v.capo, out);
        if (out[kT8Used] & kT8UsedExtra) {
            ++ext;
        }
    }

    RsxrNsWriteGuard w(e);

    InterlockedExchange(reinterpret_cast<volatile LONG*>(&e->tplBegin), 0);
    RsxrNs_Retire(kAkNsT8, e->t8);
    e->t8 = reinterpret_cast<uintptr_t>(t8);
    e->tplCount = count;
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

// The users of the records Fixup appended to the song that is loading, for FX2 (loader thread only). Filled by a
// FindUsers pass when a candidate record has no known user yet. `scanned` is the record count of the last pass, so a
// record whose user is still missing does not start a new pass until Fixup has appended more.
struct FixupUsers {
    uintptr_t song = 0;
    uint32_t scanned = 0;
    std::vector<User> users;  // [record - origCn]
};

FixupUsers g_fixupUsers;
SRWLOCK g_fixupLock = SRWLOCK_INIT;

void ResetFixupUsers(uintptr_t song) {
    AcquireSRWLockExclusive(&g_fixupLock);
    if (g_fixupUsers.song == song) {
        g_fixupUsers = FixupUsers();
    }
    ReleaseSRWLockExclusive(&g_fixupLock);
}

// The first user of appended record r (r >= origCn), chord -1 when none is found. Caller holds g_fixupLock.
User FixupUserLocked(const SongView& v, uintptr_t song, uint32_t origCn, uint32_t r) {
    const uint32_t count = static_cast<uint32_t>((v.cn.end - v.cn.begin) / kCnSize);

    if (g_fixupUsers.song != song) {
        g_fixupUsers = FixupUsers();
        g_fixupUsers.song = song;
    }

    auto& users = g_fixupUsers.users;
    const uint32_t i = r - origCn;

    if ((i >= users.size() || users[i].chord < 0) && count > g_fixupUsers.scanned) {
        users.resize(count - origCn);
        FindUsers(v, origCn, count, users.data());
        g_fixupUsers.scanned = count;
    }

    return i < users.size() ? users[i] : User();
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
    RsxrNsWriteGuard w(e);

    InterlockedExchange(reinterpret_cast<volatile LONG*>(&e->cnBegin), 0);
    RsxrNs_Retire(kAkNsC8, e->c8);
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

}  // namespace

bool RsxrNs_FixupKeepsMatch(const void* song, uint32_t record, uint32_t noteMask, uint32_t chord) {
    const auto block = RsxrExt_Find(song);
    if (!block) {
        return true;  // a stock song: the stock compare decides
    }

    SongView v;
    if (!ReadSong(song, &v)) {
        return true;
    }

    const uintptr_t key = reinterpret_cast<uintptr_t>(song);
    int8_t ext[2] = {-1, -1};
    uint32_t origCn = 0;
    bool known = false;

    AcquireSRWLockShared(&g_lock);

    if (const RsxrNsEntry* e = FindLocked(key)) {
        if (e->t8 && chord < e->tplCount) {
            std::memcpy(ext, reinterpret_cast<const int8_t*>(e->t8 + chord * kT8Size + kT8Frets + kExtraSlot), 2);
            origCn = e->origCn;
            known = true;
        }
    }

    ReleaseSRWLockShared(&g_lock);

    if (!known) {
        return true;
    }

    // The record Fixup would build for this note: strings 6/7 the way SynthTech derives them.
    Tech cur[2], cand[2];
    const Tech* curp[2] = {nullptr, nullptr};
    const Tech* candp[2] = {nullptr, nullptr};

    for (int i = 0; i < 2; ++i) {
        cur[i].mask = SynthMask(noteMask, ext[i], v.capo);
        curp[i] = &cur[i];
    }

    if (record < origCn) {
        if (block->hasChordNotes) {
            BlockTech(*block, record, cand, candp);
        }
    } else {
        AcquireSRWLockExclusive(&g_fixupLock);
        const User u = FixupUserLocked(v, key, origCn, record);

        ReleaseSRWLockExclusive(&g_fixupLock);

        if (u.chord < 0) {
            return false;  // unknown technique: a new record is always correct
        }

        AcquireSRWLockShared(&g_lock);
        const RsxrNsEntry* e = FindLocked(key);
        const bool ok = e && e->t8;

        if (ok) {
            SynthTech(*e, u, v.capo, cand, candp);
        }
        ReleaseSRWLockShared(&g_lock);

        if (!ok) {
            return false;
        }
    }

    return SameExtendedTech(curp, candp);
}

void RsxrNs_OnSngLoaded(void* song) {
    try {
        if (!song) {
            return;
        }

        ResetFixupUsers(reinterpret_cast<uintptr_t>(song));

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

        {
            RsxrNsWriteGuard w(e);

            e->song = reinterpret_cast<uintptr_t>(song);
            e->origCn = static_cast<uint32_t>((v.cn.end - v.cn.begin) / kCnSize);
        }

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
        RsxrNs_RetireSongFree();  // the safe point: frees arrays retired before this free
        RsxrNsEntry* e = FindLocked(reinterpret_cast<uintptr_t>(song));

        if (e) {
            ClearLocked(e);
        }
        ReleaseSRWLockExclusive(&g_lock);
        ResetFixupUsers(reinterpret_cast<uintptr_t>(song));
        // The thread that runs the SNG_Song destructor (SF1) - main (closed) or a loader (real).
        Log("nslot: SNG %p freed tid %lu%s", song, GetCurrentThreadId(), e ? " (had T8/C8)" : "");
    } catch (...) {
    }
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

extern "C" __declspec(dllexport) uintptr_t g_rsxr_resume_FX2 = 0;

namespace {
constexpr uint32_t kFixupNote = 0x9A4;      // [EBP-9A4h]: the note being fixed (chord id at +14h)
constexpr uint32_t kFixupNoteMask = 0x9A8;  // [EBP-9A8h]: pointer to the note's mask
constexpr uint32_t kNoteChord = 0x14;
constexpr uint32_t kNextCandidate = 0x16;  // `add esi,948h` 0x55DB4B, 16h before the resume 0x55DB61
}  // namespace

// FX2 - 0x55DB5B in SNG_Level_FixupChordNotes 0x55D490 (loader thread, once per record found equal), where the stock
// code turns the equal candidate ESI into the note's ChordNotes id. SNG_ChordNotes_Equals 0x552D90 compares the six
// stock strings only, so two chords that differ only on strings 6/7 shared one record and one of them showed the
// other's technique there (issue #582). When strings 6/7 differ, the callback continues the search with the next
// record instead; with no equal record left the stock code appends a new one. Must not throw.
extern "C" __declspec(dllexport) void __cdecl Rsxr_Mid_FX2(RsxrMid::Context& c) {
    using RsxrMid::Dword;

    try {
        const uint32_t cnBegin = Dword(c.ebx + rsxrnslot::kSongChordNotes);
        if (c.esi < cnBegin) {
            return;
        }

        const uint32_t record = (c.esi - cnBegin) / rsxrns::kCnSize;
        const uint32_t noteMask = Dword(Dword(c.ebp - kFixupNoteMask));
        const uint32_t chord = Dword(Dword(c.ebp - kFixupNote) + kNoteChord);

        if (!RsxrNs_FixupKeepsMatch(reinterpret_cast<const void*>(c.ebx), record, noteMask, chord)) {
            c.jump = static_cast<uint32_t>(g_rsxr_resume_FX2 - kNextCandidate);
        }
    } catch (...) {
        // Never let an exception cross into the loader's frames.
    }
}
