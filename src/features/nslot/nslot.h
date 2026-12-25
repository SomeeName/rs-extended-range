#pragma once
#include "model/extblock.h"
#include "model/slots.h"
#include "platform/midhook.h"
#include <cstddef>
#include <cstdint>
#include <memory>

struct RsxrHookTable;
// The N-slot chord sites, group Core.
extern const RsxrHookTable kRsxrNslotHooks;
// Eight strings. The E8* byte patches give 24 N-slot loops an eight-slot bound (docs/ARCHITECTURE.md section 12).
// Always written, except that [neck] string7_line=0 leaves out E8SMb and E8SMc. Every record they index has eight
// slots, so a 6- or 7-string song sees empty slots there.
extern const RsxrHookTable kRsxrNslotEightHooks;
// The mod's subharmonic table for the unchecked readers SB1-SB4 (issue #640). Prepare builds it from X_MTAB at startup
// and logs it. LogSong logs at song start how often the last song read a row outside MIDI 22-93.
void RsxrSubharm_Prepare();
// True once RsxrSubharm_Prepare ran. SB1-SB4 must not be written before, because X_MTAB lies in SB4's bytes.
bool RsxrSubharm_Prepared();
void RsxrSubharm_LogSong();

// Native N-slot chord data. The SNG's chord templates (0x48 bytes) and ChordNotes records (0x948 bytes) have six
// string slots. They are converted once per song into larger records, and the game's stride sites (TP*/CP*) are
// redirected to them. The chord loops that matter are widened in place, so the stock code handles the 7th string
// like strings 0-5.
//
// T8 (template, stride 0x80):
//   +0x00..+0x47  the stock template unchanged, so readers that aren't widened still see a valid record
//   +0x48 int8 frets[8]   +0x50 int8 fingers[8]   +0x58 int32 midi[8]   (-1 = string not in the chord)
//   +0x78 u8 slots, +0x79 u8 used-string mask, +0x7A..+0x7F 0
// C8 (ChordNotes, stride 0x15A8):
//   +0x000..+0x947 the stock record
//   +0x948 u32 mask[8]  +0x968 int8 slideTo[8]  +0x970 int8 slideUnpitchTo[8]  +0x978 int16 vibrato[8]
//   +0x988 BendData32 bends[8]
// Slots 0-5 copy the stock columns. Slots 6 and 7 come from the song's extension block, or stay empty without one.
namespace rsxrns {

constexpr int kSlots = int(rsxr::kStringCapacity);  // record slots
constexpr uint32_t kTplSize = rsxrext::kTemplateSize;
constexpr uint32_t kTplFrets = 0x04, kTplFingers = 0x0A, kTplMidi = 0x10, kTplName = 0x28;  // stock template
// T8 is the stock template, then frets, fingers, midi, slots and used mask, rounded up to 16 bytes.
constexpr uint32_t kT8Frets = kTplSize, kT8Fingers = kT8Frets + kSlots, kT8Midi = kT8Fingers + kSlots;
constexpr uint32_t kT8Slots = kT8Midi + 4 * kSlots, kT8Used = kT8Slots + 1;
constexpr uint32_t kT8Size = (kT8Used + 1 + 15) & ~15u;
static_assert(kSlots != 8 || (kT8Fingers == 0x50 && kT8Midi == 0x58 && kT8Slots == 0x78 && kT8Size == 0x80),
              "T8 layout the byte patches use at capacity 8");
constexpr uint8_t kT8UsedExtra = 0xC0;  // used-mask bits of slots 6 and 7
constexpr int kExtraSlot = 6;           // the 7th string
constexpr uint32_t kCnSize = 0x948;
constexpr uint32_t kCnMask = 0, kCnBends = 0x18, kCnSlideTo = 0x930, kCnSlideUnp = 0x936, kCnVib = 0x93C;  // stock
constexpr uint32_t kBendSize = 0x184;  // 32 x 12-byte values + u32 usedCount
constexpr uint32_t kBendUsed = 0x180;
// C8 is the stock record, then mask, slideTo, slideUnpitchTo, vibrato and bends per slot.
constexpr uint32_t kC8Mask = kCnSize, kC8SlideTo = kC8Mask + 4 * kSlots, kC8SlideUnp = kC8SlideTo + kSlots;
constexpr uint32_t kC8Vib = kC8SlideUnp + kSlots, kC8Bends = kC8Vib + 2 * kSlots;
static_assert(kSlots != 8 || (kC8SlideTo == 0x968 && kC8SlideUnp == 0x970 && kC8Vib == 0x978 && kC8Bends == 0x988),
              "C8 layout the byte patches use at capacity 8");
constexpr uint32_t kC8Size = kC8Bends + kSlots * kBendSize;  // 0x15A8

// One extended column of a template, as authored.
struct Col {
    int fret = -1;  // -1 = not in the chord
    int finger = -1;
};

struct Tech {
    uint32_t mask = 0;
    int8_t slideTo = -1;
    int8_t slideUnpitchTo = -1;
    int16_t vibrato = 0;
    const void* bends = nullptr;  // bendCount x 12-byte values, the stock layout
    int bendCount = 0;
};

// Builds one T8 from a stock template. ext holds strings 6 and 7, tuning the SNG tuning, and capo the capo byte, which
// PostProcessNotes 0x55B4A2 turns into fret 0. Extended frets get the same rule.
void BuildT8(const uint8_t* tpl, const Col ext[2], const int16_t* tuning, int n, uint8_t capo, uint8_t* out);
// Builds one C8 from a stock record. tech6 and tech7 may be nullptr.
void BuildC8(const uint8_t* cn, const Tech* tech6, const Tech* tech7, uint8_t* out);
// Fixup 0x55D490 synthesizes ChordNotes for repeated chords in handshapes. Per string, palm mute (0x40) gives 0x40,
// fret-hand mute (8) gives 0x20000, 0x4000000 stays, and an open string gives 4. The same rule for extended strings.
uint32_t SynthMask(uint32_t noteMask, int fret, uint8_t capo);
// What SNG_ChordNotes_Equals 0x552D90 compares per stock string, for strings 6 and 7. A nullptr is a string without
// technique. Fixup reuses a record only when this holds too (FX2, issue #582).
bool SameExtendedTech(const Tech* const a[2], const Tech* const b[2]);
// SNG_ChordNotes_TestStringMask over a C8's mask[8] (TM1-TM6, light). False when string >= 8, else *bits =
// mask[string] & flag.
bool StringMask8(const uint8_t* c8, uint32_t string, uint32_t flag, uint32_t* bits);

}  // namespace rsxrns

// Registry of the lock-free lookups (hooks_lookup.cpp): stock vector begin -> superset array.
// Published fields are written last (tplBegin / cnBegin); a free slot has song == 0.
struct RsxrNsEntry {
    uintptr_t tplBegin;  // +0 stock template vector begin (song +0x94), 0 = none
    uint32_t tplCount;   // +4
    uintptr_t t8;        // +8
    uintptr_t cnBegin;   // +0x0C stock ChordNotes vector begin (song +0xAC), 0 = none yet
    uint32_t cnCount;    // +10
    uintptr_t c8;        // +14
    uintptr_t song;      // +18 SNG_Song* (0 = free slot)
    uint32_t origCn;     // +0x1C ChordNotes count at load, before Fixup appended
};

constexpr int kRsxrNsEntries = 64;  // the lookups scan all of them
extern "C" __declspec(dllexport) RsxrNsEntry g_rsxr_ns[kRsxrNsEntries];

// XB1, loader thread at the end of SNG_Song_Load. Builds the song's T8 array.
void RsxrNs_OnSngLoaded(void* song);
// PP1, loader thread after SNG_Song_PostProcess. Re-syncs the T8 prefixes and builds the C8 array.
extern "C" __declspec(dllexport) void __cdecl RsxrNs_OnPostProcessed(void* song);
// FX2. Whether Fixup 0x55D490 may reuse ChordNotes `record`, which the stock compare found equal, for a repeated chord
// note. False when strings 6/7 differ from what Fixup would synthesize (issue #582). Without a block or T8 entry it
// keeps the stock answer. Must not throw.
bool RsxrNs_FixupKeepsMatch(const void* song, uint32_t record, uint32_t noteMask, uint32_t chord);
// SF1, song destructor 0x558680. Drops the song's arrays.
extern "C" __declspec(dllexport) void __cdecl RsxrNs_OnSongFree(void* song);
// The T8 or C8 record the pointer points at, or nullptr.
const uint8_t* RsxrNs_AsT8(const void* tpl);
const uint8_t* RsxrNs_AsC8(const void* cn);
// Registered T8 lookup, 0 on a miss. Gameplay readers use RsxrNs_TplRecord's empty fallback instead.
uint32_t RsxrNs_FindTplRecord(uint32_t begin, uint32_t id);
// The T8 record for a pointer into a registered stock template vector, or nullptr.
const uint8_t* RsxrNs_T8ForStockTpl(const void* tpl);
// The T8 record for template `id` of a registered song, or nullptr.
const uint8_t* RsxrNs_T8ForSong(const void* song, uint32_t id);
// The TP* / CP* stride redirects, lock-free and integer only. The song's T8 / C8 record, or an empty immutable one when
// the vector isn't registered or the id is out of range. Widened readers must never get a stock-sized record.
uint32_t RsxrNs_TplRecord(uint32_t begin, uint32_t id);
uint32_t RsxrNs_CnRecord(uint32_t begin, uint32_t id);
// TP2's redirect for the GSDM copy's call.
extern "C" __declspec(dllexport) void __cdecl Rsxr_CallIn_TP2(RsxrMid::Context& c);
// Live songs, for the overlay status line.
int RsxrNs_LiveSongs();
// Unpublished arrays waiting for their deferred free (issue #642). A lock-free reader may still hold a record, so an
// array is freed only after a later song free and at least one second later.
int RsxrNs_RetiredArrays();
// Tests. Replaces the free's clock, nullptr restores GetTickCount64.
void RsxrNs_SetTickForTests(uint64_t (*tick)());
void RsxrNs_FreeRetiredForTests();
// Tests. While on, a freed array is filled with RsxrNs_kPoison and kept. Switching it off frees them.
constexpr uint8_t RsxrNs_kPoison = 0xDD;
void RsxrNs_SetPoisonForTests(bool on);
// A consistent copy of entry `i` for the lock-free readers, or false while a writer changes it.
bool RsxrNs_ReadEntry(int i, RsxrNsEntry* out);

// The tracker's Play_NoteEval (0xC28 bytes, 100 inline slots, can't grow). Its template copy at +0x274 keeps midi[6]
// at +0x284. The copy's name (+0x29C..+0x2BB) is never read once copied, so the N-slot tails live there.
namespace rsxrns {
constexpr uint32_t kEvMidi6 = 0x2C;      // the stock targets the matcher wrappers get
constexpr uint32_t kEvMidi8 = 0x284;     // [0..5] the template copy, [6..7] the tails
constexpr uint32_t kEvMidi67 = 0x29C;    // int32 midi[6], midi[7]
constexpr uint32_t kEvMask67 = 0x2A4;    // u32 ChordNotes mask[6], mask[7]
constexpr uint32_t kEvFret67 = 0x2AC;    // int8 fret[6], fret[7]
constexpr uint32_t kEvFinger67 = 0x2AE;  // int8 finger[6], finger[7]
constexpr uint32_t kEvSlide67 = 0x2B0;   // int8 slideTo[6], slideTo[7]
constexpr uint32_t kEvUnp67 = 0x2B2;     // int8 slideUnpitchTo[6], [7]
constexpr uint32_t kEvVib67 = 0x2B4;     // int16 vibrato[6], vibrato[7]
constexpr uint32_t kEvChild67 = 0xC1E;   // child eval slot of strings 6, 7, 0xFF = none
// BT1. Writes the eval's tails from its T8 / C8.
void WriteEvalTails(uint8_t* eval, const uint8_t* t8, const uint8_t* c8);
// The empty tails. CS1 clears them in place.
void ClearEvalTails(uint8_t* eval);
}  // namespace rsxrns

// Anchor post-processing 0x55DDC0 (issue #596) checks only the six stock columns. These answer the same for the
// extended columns. `chordNotes` is -1 for none.
namespace rsxrns {
// An extended string of chord template `chord` is played and has an unpitched slide without a pitched one.
bool AnchorUnpitchedSlide(const rsxrext::Block& block, uint32_t chord, int32_t chordNotes);
// An extended string of `chord` is played at a fret other than `capo`.
bool AnchorFretted(const rsxrext::Block& block, uint32_t chord, int capo);

// The fret-number pass 0x55C4E4..0x55C5CB (issue #601) marks a note numbered when it is the first under an anchor to
// use a fret, or 3 s after the last one. It checks the six stock frets only. This is the answer for extended columns.
struct FretLabelColumns {
    int maxFret = -1;       // highest extended fret after the capo rule, -1 = none played
    bool usesFret = false;  // an extended string is played at `fret`
};

FretLabelColumns FretLabelExtended(const rsxrext::Block& block, uint32_t chord, int capo, int fret);
}  // namespace rsxrns

// BT1. Play_Eval_Build 0x874180 copied the template and ChordNotes into `eval`.
extern "C" __declspec(dllexport) void __cdecl RsxrNs_OnEvalBuilt(uint8_t* eval, const uint8_t* tpl, const uint8_t* cn);
// AM1. Play_AnalyzeChordMistake 0x8755C0 shifts the chord by `shift` semitones, six targets plus strings 6/7 into out8.
extern "C" __declspec(dllexport) void __cdecl RsxrNs_Shift8(int32_t* out8, const int32_t* arr6, const uint8_t* tpl,
                                                            int shift);

// [chords] wide_misses (0..2, default 2). How many notes of a seven- or eight-note chord may be missing. Smaller chords
// keep the stock rule.
extern "C" __declspec(dllexport) uintptr_t g_rsxr_match_misses;

// How many requests went each way since the last song start.
struct RsxrMatchStats {
    long stock6 = 0;  // compacted, stock body
    long portN = 0;   // seven or eight targets and low chords, the port
    long portHits = 0;
};

RsxrMatchStats RsxrNs_MatchStats(bool reset);

// XB1, loader thread at the end of SNG_Song_Load. song has templates at +0x94, ChordNotes +0xAC and tuning +0x110.
// stream is the body's memory stream with buffer +0x10, position +0x14 and size +0x18.
extern "C" __declspec(dllexport) void __cdecl RsxrExt_OnSngLoaded(void* song, const void* stream);
// The parsed block of a loaded song, or nullptr. Keeps the last few songs.
std::shared_ptr<const rsxrext::Block> RsxrExt_Find(const void* song);
// Leak audit. Blocks kept now, at most 8.
int RsxrExt_StoredBlocks();
// The store behind RsxrExt_OnSngLoaded. nullptr forgets `song`. Otherwise it becomes the newest entry and at the cap
// the oldest goes, never the song just loaded.
void RsxrExt_Store(const void* song, std::shared_ptr<const rsxrext::Block> b);
constexpr int kRsxrExtKeep = 8;

// Called first when a song is freed, so other features drop what they keep for it. Set in src/registry.cpp.
extern void (*const kRsxrNsSongFreed)(void* song);
