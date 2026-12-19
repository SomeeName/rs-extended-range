// Anchor post-processing 0x55DDC0 (loader thread, called once per level by SNG_Song_PostProcess 0x559FD0), issue #596.
// For an anchor that starts where a note's slide ends, the function decides whether the anchor is removed or its
// start moves to the next fretted note. Its three chord loops read only the six stock template frets and ChordNotes
// columns. The T8 records do not exist yet, so these hooks read the extended columns from the extension block (like
// LC1) and feed the answer into the stock flow. Without a block (stock charts) each hook only replays the bytes it
// covers.
#include "features/nslot/hooks.h"
#include "features/nslot/nslot.h"
#include "platform/midhook.h"

extern "C" {
__declspec(dllexport) uintptr_t g_rsxr_resume_AP1 = 0, g_rsxr_resume_AP2 = 0, g_rsxr_resume_AP3 = 0;
__declspec(dllexport) uintptr_t g_rsxr_target_AP3 = 0;
__declspec(dllexport) uintptr_t g_rsxr_resume_FN1 = 0, g_rsxr_target_FN1 = 0;
}

namespace {
using RsxrMid::Dword;

// Frame of 0x55DDC0 (CONFIRMED static, the same in all three loops).
constexpr uint32_t kSong = 0x10C;        // [ebp-10Ch] the song
constexpr uint32_t kSlideEnds = 0xE1;    // [ebp-E1h] byte: the anchor sits at the end of an unpitched slide
constexpr uint32_t kCapo = 0xE2;         // [ebp-E2h] byte: the capo fret ("open" = this fret)
constexpr uint32_t kNoteCursor = 0x134;  // [ebp-134h] loop 2: the note's +14h (chord id)
constexpr uint32_t kLowByte = 0xFF;
constexpr uint32_t kStockStrings = 6;  // the stock loop bound (`cmp cl,6`)
// AP3 re-entry: from the loop top (the jb target) to the loop body's x87 compare `fld st(0)` (0x55EE3A -> 0x55EE50).
constexpr uintptr_t kTopToCompare = 0x16;

std::shared_ptr<const rsxrext::Block> SongBlock(const RsxrMid::Context& c) {
    return RsxrExt_Find(reinterpret_cast<const void*>(Dword(c.ebp - kSong)));
}

uint8_t* FrameByte(const RsxrMid::Context& c, uint32_t offset) {
    return reinterpret_cast<uint8_t*>(c.ebp - offset);
}
}  // namespace

// AP1 - 0x55E3A7, before loop 1 (0x55E3B0..0x55E3E8): "a string of this chord has an unpitched slide without a
// pitched one" sets [ebp-E1h]. Replays `mov esi,[ebp-10Ch]; xor cl,cl`. EBX = chord id, EDX = ChordNotes index.
extern "C" __declspec(dllexport) void __cdecl Rsxr_Mid_AP1(RsxrMid::Context& c) {
    try {
        if (const auto block = SongBlock(c)) {
            if (rsxrns::AnchorUnpitchedSlide(*block, c.ebx, static_cast<int32_t>(c.edx))) {
                *FrameByte(c, kSlideEnds) = 1;
            }
        }
    } catch (...) {
        // Never let an exception cross into the loader's frames.
    }

    c.esi = Dword(c.ebp - kSong);
    c.ecx &= ~kLowByte;
    c.jump = static_cast<uint32_t>(g_rsxr_resume_AP1);
}

// AP2 - 0x55EAA8, before loop 2 (0x55EAB0..0x55EAC7): a chord string fretted other than the capo clears [ebp-E1h].
// Replays `xor al,al` (and the 6-byte nop after it). The chord id is at the note cursor [ebp-134h].
extern "C" __declspec(dllexport) void __cdecl Rsxr_Mid_AP2(RsxrMid::Context& c) {
    try {
        if (const auto block = SongBlock(c)) {
            if (rsxrns::AnchorFretted(*block, Dword(Dword(c.ebp - kNoteCursor)), *FrameByte(c, kCapo))) {
                *FrameByte(c, kSlideEnds) = 0;
            }
        }
    } catch (...) {
        // Never let an exception cross into the loader's frames.
    }

    c.eax &= ~kLowByte;
    c.jump = static_cast<uint32_t>(g_rsxr_resume_AP2);
}

// AP3 - 0x55EE67, the back edge of loop 3 (`cmp cl,6; jb` to 0x55EE3A): for each string fretted other than the capo,
// the body compares the first-fretted-note time (x87 ST0) with -1 and on a match leaves for 0x55EFC2. When the stock
// strings end (cl = 6) and an extended string is fretted, the callback runs that compare once more: it re-enters the
// body at the compare with cl = 6, whose `inc cl` brings it back here with cl = 7, which leaves the loop.
extern "C" __declspec(dllexport) void __cdecl Rsxr_Mid_AP3(RsxrMid::Context& c) {
    const uint32_t column = c.ecx & kLowByte;

    if (column < kStockStrings) {
        c.jump = static_cast<uint32_t>(g_rsxr_target_AP3);
        return;
    }

    c.ecx = (c.ecx & ~kLowByte) | kStockStrings;
    c.jump = static_cast<uint32_t>(g_rsxr_resume_AP3);

    if (column > kStockStrings) {
        return;
    }

    try {
        const auto block = SongBlock(c);

        if (block && rsxrns::AnchorFretted(*block, c.ebx, *FrameByte(c, kCapo))) {
            c.jump = static_cast<uint32_t>(g_rsxr_target_AP3 + kTopToCompare);
        }
    } catch (...) {
        // Never let an exception cross into the loader's frames.
    }
}

// ---- FN1: the fret-number pass of SNG_Song_PostProcessNotes 0x55B430 (issue #601) ----------------------------------
// For each fret f = [ebp-9] (0-24) the pass walks a level's notes. A chord note under the current anchor is marked
// "numbered" (`or [esi+4],1` at 0x55C5B5, the chord render's fret-number labels) when its highest template fret is not
// 0 (0x55C568..0x55C584) and one of its strings uses f (0x55C586..0x55C598). Both loops read the six stock frets
// only, so a chord fretted only on string 6 or 7 never matched. The T8 records are not used here: the capo rule
// 0x55B4A2 has just rewritten the stock frets, and the extended columns come from the extension block.
namespace {
constexpr uint32_t kFnSong = 0x2C;  // [ebp-2Ch] the song (the pass reads its template vector at +94h)
constexpr uint32_t kFnFret = 0x09;  // [ebp-9] byte: the fret f
// From the resume (`xor al,al` at 0x55C589) to the marking block `fld [esi+0Ch]` (0x55C5A9), the stock loop's match
// target. Pinned by the FN1 pattern, which covers both.
constexpr uintptr_t kResumeToMark = 0x20;
}  // namespace

// FN1 - 0x55C582, after the max-fret loop (CL = the highest stock fret, 0xFF: none): replays `test cl,cl; jz 0x55C5BF;
// mov cl,[ebp-9]`. ESI = the note (chord id at +14h). With a block: the highest fret over all columns decides the
// skip, and an extended column at f marks the note at once; otherwise the stock loop compares the stock frets with f.
extern "C" __declspec(dllexport) void __cdecl Rsxr_Mid_FN1(RsxrMid::Context& c) {
    int highest = static_cast<int>(c.ecx & kLowByte);
    const uint32_t fret = *FrameByte(c, kFnFret);
    bool marks = false;

    if (highest == static_cast<int>(kLowByte)) {
        highest = -1;  // no stock string played
    }

    try {
        const auto song = reinterpret_cast<const uint8_t*>(Dword(c.ebp - kFnSong));

        if (const auto block = RsxrExt_Find(song)) {
            const auto ext = rsxrns::FretLabelExtended(*block, Dword(c.esi + rsxrnslot::kNoteChordIds),
                                                       song[rsxrnslot::kSongCapo], static_cast<int>(fret));

            highest = ext.maxFret > highest ? ext.maxFret : highest;
            marks = ext.usesFret;
        }
    } catch (...) {
        // Never let an exception cross into the loader's frames.
    }

    if (highest == 0) {
        c.jump = static_cast<uint32_t>(g_rsxr_target_FN1);
        return;
    }

    c.ecx = (c.ecx & ~kLowByte) | fret;
    c.jump = static_cast<uint32_t>(marks ? g_rsxr_resume_FN1 + kResumeToMark : g_rsxr_resume_FN1);
}
