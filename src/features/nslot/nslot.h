#pragma once
#include "model/extblock.h"
#include "model/slots.h"
#include "platform/midhook.h"
#include <cstddef>
#include <cstdint>
#include <memory>

struct RsxrHookTable;
// The N-slot chord sites (stubs, byte patches and the matcher / tracker references; group Core): registration.cpp.
extern const RsxrHookTable kRsxrNslotHooks;
// Eight strings: the E8* byte patches (group Core), the eight-slot bounds of 24 N-slot loops (render, fingers, section
// masks, tracker; docs/ARCHITECTURE.md section 12). Always written. Every record they index holds eight slots (T8 frets
// / fingers / midi, C8 mask / slideTo / slideUnpitchTo / bends), so a 6- or 7-string song sees empty slots there.
extern const RsxrHookTable kRsxrNslotEightHooks;
// The mod's subharmonic table for the four unchecked readers SB1-SB4 (subharm.h, issue #640). Prepare builds it from
// the bound X_MTAB (startup, before the hooks are written) and logs the result; LogSong (song start) logs how often
// the previous song read a row outside the game's MIDI 22-93 and resets the count.
void RsxrSubharm_Prepare();
// True once RsxrSubharm_Prepare ran (whatever it found). SB1-SB4 must not be written before: X_MTAB lies in SB4's
// bytes.
bool RsxrSubharm_Prepared();
void RsxrSubharm_LogSong();

// Native N-slot chord data. The SNG's chord templates (0x48 bytes, six string
// slots) and ChordNotes records (0x948 bytes, six string slots) are converted once per song into
// relocated "superset" records; the game's own template / ChordNotes stride sites (begin + id * 0x48
// / 0x948) are redirected to them (TP*/CP* sites), and the chord loops that matter are widened in
// place (loop bound 6 -> 7, slot offsets moved to the N-slot arrays below), so the stock code handles
// the 7th string like strings 0-5.
//
// T8 (template superset, stride 0x80):
//   +0x00..+0x47  the stock template, unchanged (u32 flags, int8 frets[6] +4, int8 fingers[6] +0xA,
//                 int32 midi[6] +0x10, char name[32] +0x28): every reader that is not widened still
//                 sees a valid six-column record
//   +0x48 int8 frets[8]   +0x50 int8 fingers[8]   +0x58 int32 midi[8]   (-1 = string not in the chord)
//   +0x78 u8 slots (6, or the arrangement's string count), +0x79 u8 used-string mask, +0x7A..+0x7F 0
// C8 (ChordNotes superset, stride 0x15A8):
//   +0x000..+0x947 the stock record (u32 mask[6], BendData32[6] +0x18 (0x184 each), int8 slideTo[6]
//                 +0x930, int8 slideUnpitchTo[6] +0x936, int16 vibrato[6] +0x93C)
//   +0x948 u32 mask[8]  +0x968 int8 slideTo[8]  +0x970 int8 slideUnpitchTo[8]  +0x978 int16 vibrato[8]
//   +0x988 BendData32 bends[8]
// Slots 0-5 of the N-slot arrays are copies of the stock columns; slots 6 and 7 (7th / 8th string)
// come from the extension block (model/extblock.h, kept per song by hooks_extblock.cpp). Without a block,
// those slots are empty.
namespace rsxrns {

constexpr int kSlots = int(rsxr::kStringCapacity);  // record slots: strings 0..kSlots-1
constexpr int kNative = 7;                          // strings the widened gameplay loops cover (0..6)
                                                    // diagrams7 additionally populates both tails for 8-string diagrams
constexpr uint32_t kTplSize = rsxrext::kTemplateSize;
constexpr uint32_t kTplFrets = 0x04, kTplFingers = 0x0A, kTplMidi = 0x10, kTplName = 0x28;  // stock template
// T8: the stock template, then int8 frets[kSlots], int8 fingers[kSlots], int32 midi[kSlots], u8 slots, u8 used mask,
// rounded up to 16 bytes.
constexpr uint32_t kT8Frets = kTplSize, kT8Fingers = kT8Frets + kSlots, kT8Midi = kT8Fingers + kSlots;
constexpr uint32_t kT8Slots = kT8Midi + 4 * kSlots, kT8Used = kT8Slots + 1;
constexpr uint32_t kT8Size = (kT8Used + 1 + 15) & ~15u;
static_assert(kSlots != 8 || (kT8Fingers == 0x50 && kT8Midi == 0x58 && kT8Slots == 0x78 && kT8Size == 0x80),
              "T8 layout the byte patches use at capacity 8");
constexpr uint8_t kT8UsedExtra = 0xC0;  // the used-string mask bits of slots 6 and 7
constexpr int kExtraSlot = 6;           // the first slot past the stock six (the 7th string)
constexpr uint32_t kCnSize = 0x948;
constexpr uint32_t kCnMask = 0, kCnBends = 0x18, kCnSlideTo = 0x930, kCnSlideUnp = 0x936, kCnVib = 0x93C;  // stock
constexpr uint32_t kBendSize = 0x184;  // BendData32: 32 x 12-byte values + u32 usedCount (+0x180)
constexpr uint32_t kBendUsed = 0x180;
// C8: the stock record, then u32 mask[kSlots], int8 slideTo[kSlots], int8 slideUnpitchTo[kSlots], int16
// vibrato[kSlots], BendData32 bends[kSlots].
constexpr uint32_t kC8Mask = kCnSize, kC8SlideTo = kC8Mask + 4 * kSlots, kC8SlideUnp = kC8SlideTo + kSlots;
constexpr uint32_t kC8Vib = kC8SlideUnp + kSlots, kC8Bends = kC8Vib + 2 * kSlots;
static_assert(kSlots != 8 || (kC8SlideTo == 0x968 && kC8SlideUnp == 0x970 && kC8Vib == 0x978 && kC8Bends == 0x988),
              "C8 layout the byte patches use at capacity 8");
constexpr uint32_t kC8Size = kC8Bends + kSlots * kBendSize;  // 0x15A8

// One extended column (string >= 6) of a template, as authored.
struct Col {
    int fret = -1;  // -1 = not in the chord
    int finger = -1;
};

// One extended string's technique data inside a ChordNotes record.
struct Tech {
    uint32_t mask = 0;
    int8_t slideTo = -1;
    int8_t slideUnpitchTo = -1;
    int16_t vibrato = 0;
    const void* bends = nullptr;  // bendCount x 12-byte values (the stock BendData32 value layout)
    int bendCount = 0;
};

// Builds one T8 from a stock template. ext[0..1] = strings 6 and 7 (fret -1: none); tuning = the
// SNG MetaData tuning (int16 offsets, n entries); capo = SNG capo byte (PostProcessNotes 0x55B4A2
// turns every fret equal to it into 0: applied to the extended frets the same way).
void BuildT8(const uint8_t* tpl, const Col ext[2], const int16_t* tuning, int n, uint8_t capo, uint8_t* out);
// Builds one C8 from a stock record; tech[0..1] = strings 6 and 7 (nullptr: none).
void BuildC8(const uint8_t* cn, const Tech* tech6, const Tech* tech7, uint8_t* out);
// Fixup 0x55D490 synthesizes ChordNotes for repeated chords inside handshapes: per sounding string
// palm mute (note 0x40) -> 0x40, fret-hand mute (note 8) -> 0x20000, note 0x4000000 -> same, open
// (fret 0 or fret == capo != 0xFF) -> 4. The same rule for an extended string of such a record.
uint32_t SynthMask(uint32_t noteMask, int fret, uint8_t capo);
// What SNG_ChordNotes_Equals 0x552D90 compares for one stock string, over strings 6 and 7: the mask, both slide
// targets, vibrato and the bend values. a[i] / b[i] = nullptr is a string without technique (a default Tech).
// Fixup reuses a record only when this holds as well (FX2, issue #582).
bool SameExtendedTech(const Tech* const a[2], const Tech* const b[2]);
// SNG_ChordNotes_TestStringMask over a C8's mask[8] (TM1-TM6; integer only, a light mid-hook calls it): false when
// `string` has no mask slot (>= 8); else true and *bits = mask[string] & flag (the string is set when *bits != 0).
bool StringMask8(const uint8_t* c8, uint32_t string, uint32_t flag, uint32_t* bits);

// SNG_Song_PostProcessNotes' double-stop count (DS1): the frets the count loop reads. `record` =
// RsxrNs_TplRecord(begin, id). A T8 record: its frets[8] over all eight slots (an 8-string chord on the low F# + B +
// one stock string is three notes, not a double stop). A stock record passed directly uses frets[6] at +4 over 6
// strings; redirects of unregistered vectors / invalid ids instead supply an empty T8.
struct FretSpan {
    uint32_t frets;  // address of the first fret
    uint32_t count;  // frets the loop reads
};

FretSpan DoubleStopSpan(uint32_t begin, uint32_t id, uint32_t record);

}  // namespace rsxrns

// Registry read by the redirect stubs (asm, lock-free): stock vector begin -> superset array.
// Published fields are written last (tplBegin / cnBegin); a free slot has song == 0.
struct RsxrNsEntry {
    uintptr_t tplBegin;  // +0  stock template vector begin (song +94h), 0 = none
    uint32_t tplCount;   // +4
    uintptr_t t8;        // +8
    uintptr_t cnBegin;   // +0C stock ChordNotes vector begin (song +0ACh) after PostProcess, 0 = none yet
    uint32_t cnCount;    // +10
    uintptr_t c8;        // +14
    uintptr_t song;      // +18 SNG_Song* (0 = free slot)
    uint32_t origCn;     // +1C ChordNotes count at load (before Fixup appended synthesized records)
};

constexpr int kRsxrNsEntries = 64;  // the lookups (RsxrNs_TplRecord, RsxrNs_CnRecord) scan all of them
extern "C" __declspec(dllexport) RsxrNsEntry g_rsxr_ns[kRsxrNsEntries];

// XB1 (loader thread, end of SNG_Song_Load, after RsxrExt_OnSngLoaded): builds the song's T8 array.
void RsxrNs_OnSngLoaded(void* song);
// PP1 (loader thread, after SNG_Song_PostProcess): re-syncs the T8 prefixes, builds the C8 array.
extern "C" __declspec(dllexport) void __cdecl RsxrNs_OnPostProcessed(void* song);
// FX2 (loader thread, SNG_Level_FixupChordNotes 0x55D490): whether Fixup may reuse ChordNotes `record`, which the
// stock compare found equal over the six stock strings, for a repeated chord note (`noteMask`, template `chord`).
// False when strings 6/7 of the record differ from the ones Fixup would synthesize for the note (issue #582). A song
// without an extension block, or with no T8 entry, keeps the stock answer (true). Must not throw.
bool RsxrNs_FixupKeepsMatch(const void* song, uint32_t record, uint32_t noteMask, uint32_t chord);
// SF1 (song destructor 0x558680, before the stock body): drops the song's arrays.
extern "C" __declspec(dllexport) void __cdecl RsxrNs_OnSongFree(void* song);
// C++ users (tests): the T8 record a template pointer points at (nullptr if the
// pointer is neither inside a registered T8 array nor the process-lived empty fallback).
const uint8_t* RsxrNs_AsT8(const void* tpl);
const uint8_t* RsxrNs_AsC8(const void* cn);
// Registered T8 lookup, or 0 on a miss. TP13 keeps the stock pointer on a miss; DGS validates membership
// before reading widened fields. Gameplay readers must use RsxrNs_TplRecord's empty widened fallback instead.
uint32_t RsxrNs_FindTplRecord(uint32_t begin, uint32_t id);
// The T8 record for a pointer into a registered stock template vector (a caller that bypassed TP13), or nullptr.
const uint8_t* RsxrNs_T8ForStockTpl(const void* tpl);
// The T8 record for template `id` of a registered song, or nullptr when the song has no T8 array or the id is out of
// range.
const uint8_t* RsxrNs_T8ForSong(const void* song, uint32_t id);
// The gameplay TP* / CP* stride redirects (lock-free, integer only: light mid-hooks call them): the song's T8 / C8
// record for template / ChordNotes `id` of the stock vector `begin`, or an immutable, allocation-free empty T8 / C8
// when the vector is not registered or the id is out of range. Widened readers must never receive a stock-sized record.
// Failure omits chord contents (including stock strings); single notes continue. Slots 6/7 are always unused.
uint32_t RsxrNs_TplRecord(uint32_t begin, uint32_t id);
uint32_t RsxrNs_CnRecord(uint32_t begin, uint32_t id);
// TP2's redirect for the GSDM copy's call (a call-in entry the strings feature builds; hooks_records.cpp).
extern "C" __declspec(dllexport) void __cdecl Rsxr_CallIn_TP2(RsxrMid::Context& c);
// Logging of the last builds (overlay status line).
int RsxrNs_LiveSongs();
// Unpublished T8/C8 arrays waiting for their deferred free (issue #642): a lock-free reader may still hold a record,
// so an array is freed only after a later song free (SF1) and at least one second after it was unpublished.
int RsxrNs_RetiredArrays();
// Tests: replace the millisecond clock of the deferred free (nullptr restores GetTickCount64), and free every
// retired array now.
void RsxrNs_SetTickForTests(uint64_t (*tick)());
void RsxrNs_FreeRetiredForTests();
// Tests: while on, a freed T8/C8 array is filled with RsxrNs_kPoison and kept, so a late read is visible. Switching
// it off frees the kept arrays.
constexpr uint8_t RsxrNs_kPoison = 0xDD;
void RsxrNs_SetPoisonForTests(bool on);
// A consistent copy of registry entry `i` for the lock-free readers, or false while a writer changes it (a miss).
// The fields are read once each between two reads of the entry's write sequence (hooks.cpp, WriteGuard).
bool RsxrNs_ReadEntry(int i, RsxrNsEntry* out);

// ---- the tracker's Play_NoteEval (0xC28 bytes, 100 inline slots: it cannot grow). Its template copy
// (+274h) keeps midi[6] at +284h; the copy's name (+29Ch..+2BBh) has no reader once copied, so the
// N-slot tails live there and +284h is a contiguous int32 midi[8]:
namespace rsxrns {
constexpr uint32_t kEvMidi6 = 0x2C;      // int32 midi[6]: the stock target array the matcher wrappers get
constexpr uint32_t kEvMidi8 = 0x284;     // int32 midi[8]: [0..5] the template copy, [6..7] the tails
constexpr uint32_t kEvMidi67 = 0x29C;    // int32 midi[6], midi[7]
constexpr uint32_t kEvMask67 = 0x2A4;    // u32 ChordNotes mask[6], mask[7]
constexpr uint32_t kEvFret67 = 0x2AC;    // int8 fret[6], fret[7]
constexpr uint32_t kEvFinger67 = 0x2AE;  // int8 finger[6], finger[7]
constexpr uint32_t kEvSlide67 = 0x2B0;   // int8 slideTo[6], slideTo[7]
constexpr uint32_t kEvUnp67 = 0x2B2;     // int8 slideUnpitchTo[6], [7]
constexpr uint32_t kEvVib67 = 0x2B4;     // int16 vibrato[6], vibrato[7]
constexpr uint32_t kEvChild67 = 0xC1E;   // u8 child eval slot of strings 6, 7 (0xFF = none)
// Writes the eval's N-slot tails from its T8 / C8 (nullptr: none): Play_Eval_Build's tail (BT1).
void WriteEvalTails(uint8_t* eval, const uint8_t* t8, const uint8_t* c8);
// The empty tails (WriteEvalTails' first step; CS1 in Play_Eval_ClearState clears them in place, hooks_eval.cpp).
void ClearEvalTails(uint8_t* eval);
}  // namespace rsxrns

// ---- anchor post-processing 0x55DDC0 (once per level, SNG_Song_PostProcess; issue #596). Its chord checks read the
// six stock template frets and ChordNotes columns only. These answer the same questions for the extended columns of
// the extension block (anchor.cpp). `chordNotes` is the note's ChordNotes index (-1: none).
namespace rsxrns {
// An extended string of chord template `chord` is played and has an unpitched slide without a pitched one.
bool AnchorUnpitchedSlide(const rsxrext::Block& block, uint32_t chord, int32_t chordNotes);
// An extended string of chord template `chord` is played at a fret other than `capo` (the stock "not open" test).
bool AnchorFretted(const rsxrext::Block& block, uint32_t chord, int capo);

// ---- fret-number pass of SNG_Song_PostProcessNotes (0x55C4E4..0x55C5CB, issue #601). For each fret 0-24 the pass
// marks a note "numbered" (note +4 bit 0, the chord render's fret-number labels) when it is the first under an anchor
// to use that fret, or 3 s after the last marked one. A chord counts when its highest fret is not 0 and one of its
// strings uses the fret, over the six stock template frets only. This is the same answer for the extended columns.
struct FretLabelColumns {
    int maxFret = -1;       // the highest extended fret after the capo rule (-1: no extended string played)
    bool usesFret = false;  // an extended string is played at `fret` (after the capo rule)
};

FretLabelColumns FretLabelExtended(const rsxrext::Block& block, uint32_t chord, int capo, int fret);
}  // namespace rsxrns

// BT1: Play_Eval_Build 0x874180 copied the template / ChordNotes (T8 / C8 or nullptr) into `eval`.
extern "C" __declspec(dllexport) void __cdecl RsxrNs_OnEvalBuilt(uint8_t* eval, const uint8_t* tpl, const uint8_t* cn);
// AM1: Play_AnalyzeChordMistake 0x8755C0 tries the chord shifted by `shift` semitones: its six shifted
// targets (arr6) plus the shifted strings 6/7 of the template (T8) -> out8.
extern "C" __declspec(dllexport) void __cdecl RsxrNs_Shift8(int32_t* out8, const int32_t* arr6, const uint8_t* tpl,
                                                            int shift);

// ---- chord detection over eight targets (match.cpp, internals in match.h) ----
// [chords] wide_misses (0..2, default 2): how many notes of a seven/eight-note chord may be missing
// (stock: 5/6-note chords one, 2-4-note chords none - unchanged). Set at startup.
extern "C" __declspec(dllexport) uintptr_t g_rsxr_match_misses;

// Diagnostics (overlay / log): how many requests went each way since the last song start.
struct RsxrMatchStats {
    long stock6 = 0;  // compacted, stock body
    long portN = 0;   // seven or eight targets, the port
    long portHits = 0;
};

RsxrMatchStats RsxrNs_MatchStats(bool reset);

// ---- the extension block per loaded song (hooks_extblock.cpp; the format and its parser: model/extblock.h) ----
// XB1 (loader thread): end of SNG_Song_Load, stock sections read, body still allocated. `song` =
// SNG_Song (templates +94h, ChordNotes +0ACh, tuning +110h), `stream` = the body's memory stream
// (+10h buffer, +14h position, +18h size).
extern "C" __declspec(dllexport) void __cdecl RsxrExt_OnSngLoaded(void* song, const void* stream);
// The parsed block of a loaded SNG_Song (nullptr: none or not valid). Keeps the last few songs.
std::shared_ptr<const rsxrext::Block> RsxrExt_Find(const void* song);
// Leak audit: parsed blocks kept now (at most 8; the oldest goes when a ninth arrives).
int RsxrExt_StoredBlocks();
// The store behind RsxrExt_OnSngLoaded (exposed for tests): `b` = nullptr forgets `song`; otherwise
// `song` becomes the newest entry and, at the cap of 8, the oldest entry goes. The just-loaded song is
// always the newest entry, so it is never the one dropped.
void RsxrExt_Store(const void* song, std::shared_ptr<const rsxrext::Block> b);
constexpr int kRsxrExtKeep = 8;

// Called first when a song is freed (RsxrNs_OnSongFree), so that other features drop what they keep for it. The
// pointer is set in src/registry.cpp, so this feature does not include theirs.
extern void (*const kRsxrNsSongFreed)(void* song);
