// The extension block per loaded song (nslot.h): XB1 hands the SNG body's trailing bytes to the parser
// (model/extblock.h) and keeps the result for the song's T8 / C8 build (hooks.cpp), the chord diagrams and the leak
// audit.
//
// The stock loader SNG_Song_Load 0x558BD0 inflates the whole body (only check: inflated size == header size,
// 0x558DC9), reads the stock sections from a memory stream and returns after MetaData.maxDifficulty (0x55922A)
// without comparing the stream position with its size: trailing bytes are never read (CONFIRMED, static + in
// game). XB1 (0x55922C, before the stream's destructor frees the body) hands us the stream: the bytes between its
// position and size are the block.
#include "features/nslot/hooks.h"
#include "features/nslot/nslot.h"
#include "platform/log.h"
#include "platform/midhook.h"
#include "platform/safecopy.h"
#include <windows.h>
#include <cstdio>
#include <utility>

namespace {

constexpr size_t kMaxTrailing = 16u << 20;
using rsxrnslot::kSongChordNotes;
using rsxrnslot::kSongTemplates;
using rsxrnslot::kSongTuning;
using rsxrnslot::ReadVec;
using rsxrnslot::Vec;

SRWLOCK g_lock = SRWLOCK_INIT;
std::vector<std::pair<const void*, std::shared_ptr<const rsxrext::Block>>> g_store;  // newest last
volatile LONG g_logged = 0;

void Store(const void* song, std::shared_ptr<const rsxrext::Block> b) {
    AcquireSRWLockExclusive(&g_lock);

    for (size_t i = 0; i < g_store.size(); ++i) {
        if (g_store[i].first == song) {
            g_store.erase(g_store.begin() + static_cast<std::ptrdiff_t>(i));
            break;
        }
    }

    if (b) {
        if (g_store.size() >= static_cast<size_t>(kRsxrExtKeep)) {
            g_store.erase(g_store.begin());
        }

        try {
            g_store.emplace_back(song, std::move(b));
        } catch (...) {
            // Allocation failure drops this block; release the lock before returning to the loader.
        }
    }

    ReleaseSRWLockExclusive(&g_lock);
}

void OnLoaded(void* song, const void* stream) {
    const uint8_t* s = static_cast<const uint8_t*>(stream);
    uintptr_t buf = 0;
    uint32_t pos = 0, size = 0;

    Store(song, nullptr);  // a recycled song address never keeps the previous song's block
    if (!Rsxr_SafeCopy(&buf, s + 0x10, 4) || !Rsxr_SafeCopy(&pos, s + 0x14, 4) || !Rsxr_SafeCopy(&size, s + 0x18, 4)) {
        return;
    }

    Vec tv, cv, uv;
    if (!ReadVec(song, kSongTemplates, &tv) || !ReadVec(song, kSongChordNotes, &cv) ||
        !ReadVec(song, kSongTuning, &uv)) {
        return;
    }

    const uint32_t templates = static_cast<uint32_t>((tv.end - tv.begin) / rsxrns::kTplSize);
    const uint32_t chordNotes = static_cast<uint32_t>((cv.end - cv.begin) / rsxrns::kCnSize);
    const uint32_t tuning = static_cast<uint32_t>((uv.end - uv.begin) / 2);
    const bool log = RsxrLog_Upto(&g_logged, 200);

    if (pos > size || size - pos > kMaxTrailing) {
        if (log) {
            RsxrLog("extblock: SNG %p: stream position %u, size %u: not checked", song, pos, size);
        }
        return;
    }

    const size_t n = size - pos;
    std::vector<uint8_t> tail(n);
    if (n && !Rsxr_SafeCopy(tail.data(), reinterpret_cast<const void*>(buf + pos), n)) {
        return;
    }

    auto block = std::make_shared<rsxrext::Block>();
    char why[160];
    const rsxrext::Status st =
        rsxrext::Parse(tail.data(), n, templates, chordNotes, tuning, block.get(), why, sizeof why);

    if (st != rsxrext::Status::Ok) {
        char what[220];

        if (st == rsxrext::Status::None) {
            std::snprintf(what, sizeof what, "no extension block");
        } else if (st == rsxrext::Status::NotBlock) {
            std::snprintf(what, sizeof what, "trailing bytes, no extension block magic: ignored");
        } else {
            std::snprintf(what, sizeof what, "extension block %s (%s): ignored", rsxrext::StatusName(st), why);
        }

        if (log) {
            RsxrLog("extblock: SNG %p: body %u bytes, stock sections end at %u, %zu bytes after MetaData: %s -> "
                    "extra chord columns are empty (%u templates; %u tuning entries)",
                    song, size, pos, n, what, templates, tuning);
        }

        return;
    }

    int ext6 = 0;

    for (uint32_t tp = 0; tp < templates; ++tp) {
        int f, g;

        ext6 += block->TemplateColumn(tp, 6, &f, &g) ? 1 : 0;
    }

    int techs = 0;

    for (const auto& t : block->tech) {
        techs += t.mask || t.slideTo != -1 || t.slideUnpitchTo != -1 || t.vibrato || !t.bends.empty();
    }

    if (log) {
        RsxrLog("extblock: SNG %p: body %u bytes, stock sections end at %u, extension block v%u block %zu bytes: %s, "
                "%d strings, "
                "%d extended column(s), CHDT %s (%u templates, %d with a string-6 column), CHNT %s (%u records, %d "
                "extended technique entries), %d unknown section(s) skipped -> the N-slot chord data reads the block",
                song, size, pos, rsxrext::kVersion, n, block->instrument ? "bass" : "guitar", block->stringCount,
                block->Columns(), block->hasTemplates ? "yes" : "no", templates, ext6,
                block->hasChordNotes ? "yes" : "no", chordNotes, techs, block->skipped);
    }

    Store(song, std::move(block));
}

}  // namespace

extern "C" void __cdecl RsxrExt_OnSngLoaded(void* song, const void* stream) {
    try {
        if (song && stream) {
            OnLoaded(song, stream);
        }
        if (song) {
            RsxrNs_OnSngLoaded(song);  // the native N-slot templates (hooks.cpp)
        }
    } catch (...) {
        // A recycled song must not retain native arrays when the load failed before
        // RsxrNs_OnSngLoaded could invalidate them. Cleanup/logging must not escape either.
        try {
            if (song) {
                RsxrNs_OnSongFree(song);
            }
            RsxrLog("extblock: SNG %p load failed: exception; T8/C8 unpublished", song);
        } catch (...) {
            // Never let an exception cross into the loader's frames.
        }
    }
}

void RsxrExt_Store(const void* song, std::shared_ptr<const rsxrext::Block> b) {
    Store(song, std::move(b));
}

int RsxrExt_StoredBlocks() {
    AcquireSRWLockShared(&g_lock);
    const int n = int(g_store.size());

    ReleaseSRWLockShared(&g_lock);

    return n;
}

std::shared_ptr<const rsxrext::Block> RsxrExt_Find(const void* song) {
    std::shared_ptr<const rsxrext::Block> b;

    AcquireSRWLockShared(&g_lock);

    for (const auto& e : g_store) {
        if (e.first == song) {
            b = e.second;
        }
    }

    ReleaseSRWLockShared(&g_lock);

    return b;
}

// XB1 - 0x55922C at the end of SNG_Song_Load 0x558BD0 (loader thread), after the last MetaData read and
// before the body's memory stream is destroyed: song = [EBP+8], stream = the site's ESP + 14h. A C++ mid-hook
// callback (equivalence against the frozen stub: tools/tests/test_midhook_cold.py); the two stock instructions
// (`lea ecx,[esp+14h]; call 0x9D8B10`) are replayed by the thunk. Must not throw.
extern "C" __declspec(dllexport) void __cdecl Rsxr_Mid_XB1(RsxrMid::Context& c) {
    const RsxrMid::GameFcw fcw(c);  // game code runs below: the game's x87 control word

    RsxrExt_OnSngLoaded(reinterpret_cast<void*>(RsxrMid::Dword(c.ebp + 8)),
                        reinterpret_cast<const void*>(c.esp + 0x14));
}

// FX1 - 0x55D7D2 in SNG_Level_FixupChordNotes 0x55D490 (loader thread, once per chord note and level), before the
// test of the game's "no string needs ChordNotes" flag [EBP-99Eh]. The game sets it from the six stock strings only, so
// a chord on extended strings only lost its chord panel bit and ChordNotes link (issue #518). Clear the flag when an
// extended string needs them (rsxrext::Block::NeedsChordNotes). Must not throw.
extern "C" __declspec(dllexport) void __cdecl Rsxr_Mid_FX1(RsxrMid::Context& c) {
    using RsxrMid::Dword;

    try {
        uint8_t* flag = reinterpret_cast<uint8_t*>(c.ebp - 0x99E);
        if (*flag == 0) {
            return;
        }

        const auto block = RsxrExt_Find(reinterpret_cast<const void*>(Dword(c.ebp + 8)));
        if (!block) {
            return;
        }

        const uint32_t chord = Dword(c.ebp - 0x9C0);
        const int32_t chordNotes = static_cast<int32_t>(Dword(Dword(c.ebp - 0x9C8)));
        const uint32_t mask = Dword(Dword(c.ebp - 0x9B8) + Dword(c.ebp - 0x9A4));

        if (block->NeedsChordNotes(chord, chordNotes, mask)) {
            *flag = 0;
        }
    } catch (...) {
        // Never let an exception cross into the loader's frames.
    }
}

extern "C" {
__declspec(dllexport) uintptr_t g_rsxr_resume_LC1 = 0;
__declspec(dllexport) uintptr_t g_rsxr_fn_linktarget = 0;  // X_LNT: SNG_FindLinkNextTarget 0x55FA20
}

namespace {
constexpr uint32_t kNoteStride = 0x1C8;
constexpr uint32_t kLinkNext = 0x8000000, kSlideUnpitch = 0x400000, kSlide = 0x800, kChild = 0x10000000;
constexpr uintptr_t kLinkedResume = 0x19;  // `jne` past the unlinked-note call: 0x55C170 - 0x55C157

using FindTarget = bool(__thiscall*)(uint32_t next, uint32_t song, uint32_t a2, uint32_t end, uint32_t string,
                                     uint32_t fret, uint16_t* target);

// The fret the stock loop looks for on a linked column: the slide target first, then the template fret.
int LinkFret(const rsxrext::Block& block, const rsxrext::Tech& t, uint32_t chord, int string) {
    if (t.mask & kSlideUnpitch) {
        return t.slideUnpitchTo;
    }
    if (t.mask & kSlide) {
        return t.slideTo;
    }

    int fret = -1, finger = -1;

    return block.TemplateColumn(chord, string, &fret, &finger) ? fret : -1;
}

// Strings 6 / 7 of a chord note with linkNext: the same target search and parent link the stock loop does for
// strings 0..5. Returns whether a target was linked.
bool LinkExtended(const RsxrMid::Context& c, const rsxrext::Block& block) {
    using RsxrMid::Dword;

    const uint32_t note = c.ebx;
    const uint32_t chord = Dword(note + 0x14);
    const int32_t chordNotes = static_cast<int32_t>(Dword(note + 0x18));
    const int columns = block.Columns();

    if (!block.hasChordNotes || chordNotes < 0 ||
        static_cast<size_t>(chordNotes + 1) * static_cast<size_t>(columns) > block.tech.size()) {
        return false;
    }

    bool linked = false;

    for (int col = 0; col < columns; ++col) {
        const rsxrext::Tech& t = block.tech[static_cast<size_t>(chordNotes) * columns + col];
        const int string = block.strings[col];
        const int fret = (t.mask & kLinkNext) ? LinkFret(block, t, chord, string) : -1;

        if (fret < 1 || fret > 0x1A) {
            continue;
        }

        uint16_t target = 0;
        const auto find = reinterpret_cast<FindTarget>(g_rsxr_fn_linktarget);
        if (!find(note + kNoteStride, Dword(c.ebp - 0x2C), Dword(c.ebp - 0x14), Dword(c.ebp - 0x30),
                  static_cast<uint32_t>(string), static_cast<uint32_t>(fret), &target)) {
            continue;
        }

        const uint32_t notes = Dword(c.ebp - 0x18);
        const uint32_t begin = Dword(notes + 0x30), end = Dword(notes + 0x34);
        if (target >= (end - begin) / kNoteStride) {
            continue;
        }

        *reinterpret_cast<uint32_t*>(begin + target * kNoteStride) |= kChild;
        *reinterpret_cast<uint16_t*>(begin + target * kNoteStride + 0x2E) =
            static_cast<uint16_t>((note - begin) / kNoteStride);
        linked = true;
    }

    return linked;
}
}  // namespace

// LC1 - 0x55C151 SNG_Song_PostProcessNotes (loader thread), right after the loop that links a chord note's six
// ChordNotes columns to their linkNext targets (0x55C052..0x55C14B): `cmp byte [ebp-9],0; jne`. The callback also
// links the extended columns from the extension block (issue #514), then takes the branch itself: [ebp-9] set means
// some column was linked. EBX = the note (0x1C8 stride), [ebp-2Ch] the song, [ebp-18h] the notes vector holder.
extern "C" __declspec(dllexport) void __cdecl Rsxr_Mid_LC1(RsxrMid::Context& c) {
    uint8_t* linked = reinterpret_cast<uint8_t*>(c.ebp - 9);

    try {
        if (g_rsxr_fn_linktarget) {
            if (const auto block = RsxrExt_Find(reinterpret_cast<const void*>(RsxrMid::Dword(c.ebp - 0x2C)))) {
                if (LinkExtended(c, *block)) {
                    *linked = 1;
                }
            }
        }
    } catch (...) {
        // Never let an exception cross into the loader's frames.
    }

    c.jump = static_cast<uint32_t>(g_rsxr_resume_LC1 + (*linked ? kLinkedResume : 0));
}
