#pragma once
#include "model/instrument.h"
#include "model/slots.h"
#include "model/tuning.h"
#include <cstddef>
#include <cstdint>

struct RsxrHookTable;
// Hook sites are listed in registration.cpp. The Pitch group needs the native pitch storage. S1 S3 I1 S4 set the
// song's 7-string mode at detection setup and belong to group Core.
extern const RsxrHookTable kRsxrPitchHooks;
extern const RsxrHookTable kRsxrPitchCoreHooks;

// ---- the song's 7-string mode (hooks_mode.cpp, hooks_stubs_mode.cpp, hooks_mid.cpp, hooks_calls.cpp) ----
// Game layouts, the same in the September 2022 and Learn & Play exes.
namespace rsxr {
constexpr uint32_t kDetInstrument = 0x11EC;  // detector: instrument type, 2 = bass
constexpr uint32_t kDetFloor = 0x11F4;       // detector: raw candidate floor MIDI, reset 0x4DBF73 writes 24
constexpr uint32_t kDetLowestOpen = 0x11F8;  // detector: lowest open MIDI, used by the pitch filter
constexpr uint32_t kDetOwner = 0x1238;       // detector: Play_DetectInput*
constexpr uint32_t kDetTuning = 0x1340;      // detector: int16 tuning[6]
constexpr uint32_t kInputMatcher = 0x8;      // Play_DetectInput: matcher*
constexpr uint32_t kMatcherDetector = 0x4;   // matcher: detector*
constexpr uint32_t kMatcherTuning = 0x44;    // matcher: int16 tuning[6]
}  // namespace rsxr

// Called from the asm stubs, cdecl. No x87 code, because the callers keep values in FPU registers.
// S1: base MIDI of string 6 for this tuning array (35 + t6), or rsxr::kNotActive.
extern "C" __declspec(dllexport) int __cdecl Rsxr_Base6(const void* tuningKey);
// S4: song setup handed the SNG tuning to the detector. Sets or clears 7-string mode.
extern "C" __declspec(dllexport) void __cdecl Rsxr_OnSongTuning(void* session, void* detector,
                                                                const RsxrInt16Vec* tuning);
// S3: Play_Detector_SetTuning just copied the tuning vector in ESI into the detector. A 7-entry vector on a guitar
// detector lowers its lowest open MIDI to 35 + tuning[6], never raises it. With the native storage, RsxrPitch_DetTuned
// also counts the extra strings it keeps for the loaded song.
extern "C" __declspec(dllexport) void __cdecl Rsxr_OnDetectorTuned(void* detector, const RsxrInt16Vec* tuning);
// PT1, PR0 and S4 set up extended bass strings 4 and 5 on the song's detector. They set the open notes, the lowest
// open note and the raw floor (rsxrp::Floor), and put the stock floor back otherwise. Integer only, never throws.
extern "C" __declspec(dllexport) void __cdecl RsxrPitch_BassDetector(uint8_t* det);
// Clears the low B's bend holds of the last song, because a new note may reuse an address.
void RsxrPitch_ResetBends();

// Which song a detector was set up for. Song setup (S4) records it, and freeing the song ends it. Modes without song
// setup, such as Guitarcade, use the same detector later, so the extra strings only count while their song is loaded.
void RsxrPitch_SongLoaded(const uint8_t* det, const void* song);
void RsxrPitch_SongFreed(void* song);  // any thread
// True when the detector's song was freed. False for a detector that never had one.
bool RsxrPitch_SongGone(const uint8_t* det);
// The extended bass strings of the detector's song, 0 for none or when the song is gone.
uint32_t RsxrPitch_BassStrings(const void* det);

// Song setup runs the other features' per-song work from this table. Each step runs its rows in order at one point:
// Tuning after the status panel, Reset after the side store, Detector after the guitar is read, Done after the log.
enum class RsxrSongStep { Tuning, Reset, Detector, Done };

struct RsxrSongHook {
    RsxrSongStep step;
    void (*fn)(void* session, void* detector, const RsxrInt16Vec* tuning);
};

struct RsxrSongHooks {
    const RsxrSongHook* rows;
    size_t count;
};

extern const RsxrSongHooks kRsxrSongHooks;
// Turns the native pitch storage on before patching, if MSVCR100's _msize was found. Otherwise logs and stays off.
void RsxrPitch_Configure();

// ---- state per detector and matcher (sidestore.cpp) ----
// Keyed by the address of the object's 6-entry tuning array, detector + 0x1340 or matcher + 0x44. Thread-safe.
struct RsxrEntry {
    bool active;  // 7-string mode for this object
    int16_t t6;   // tuning offset of string 6 relative to B1
};

void RsxrStore_Set(const void* key, RsxrEntry e);
bool RsxrStore_Get(const void* key, RsxrEntry* out);  // false if never set or inactive
bool RsxrStore_AnyActive();                           // some key is in 7-string mode
// Empties the store. The first call also builds the map, so startup calls it before patching to keep the
// allocation out of game frames.
void RsxrStore_ClearAll();

// Leak audit. Older active entries are dead sessions.
constexpr size_t kRsxrStoreMax = 64;
int RsxrStore_Count();

// ---- native pitch storage (hooks.cpp, pitch.cpp, hooks_mid.cpp, hooks_calls.cpp) ----
//
// The detector and matcher get 8-entry tuning and open-note arrays next to the stock 6-entry ones. The stock code
// still reads and writes its own arrays. PA1 and PA2 grow the allocations, and the reset, SetTuning and constructor
// hooks keep slots 0..5 of the tail equal to the stock array. The expected-pitch ports PE0 and PC1-PC4 read
// strings 6 and 7 from the tail.
//
// Detector, stock 0x13B8 grown to 0x13E0: int16 tuning8 +0x13B8, int16 openMidi8 +0x13C8, active count +0x13D8,
// magic +0x13DC. Matcher, stock 0x58 grown to 0x6C: int16 tuning8 +0x58, magic +0x68.
// We only write a tail when _msize says the block is large enough, and only read tails we wrote. So an object
// allocated before PA1 and PA2 were patched is never overrun.
namespace rsxrp {
constexpr size_t kSlots = rsxr::kStringCapacity;  // entries of the tail arrays
constexpr uint32_t kDetStockSize = 0x13B8;
constexpr uint32_t kDetTuning8 = kDetStockSize;                          // int16 tuning[capacity]
constexpr uint32_t kDetOpen8 = kDetTuning8 + 2 * rsxr::kStringCapacity;  // int16 openMidi[capacity]
constexpr uint32_t kDetCount = kDetOpen8 + 2 * rsxr::kStringCapacity;
constexpr uint32_t kDetMagic = kDetCount + 4;
constexpr uint32_t kDetSize = kDetMagic + 4;
constexpr uint32_t kMatStockSize = 0x58;
constexpr uint32_t kMatTuning8 = kMatStockSize;  // int16 tuning[capacity]
constexpr uint32_t kMatMagic = kMatTuning8 + 2 * rsxr::kStringCapacity;
constexpr uint32_t kMatSize = kMatMagic + 4;
static_assert(rsxr::kStringCapacity != 8 || (kDetOpen8 == 0x13C8 && kDetSize == 0x13E0 && kMatSize == 0x6C),
              "pitch tails the byte patches use at capacity 8");
constexpr uint32_t kMagic = 0x38505852;  // 'RXP8'
constexpr uint32_t kDetOpen6 = 0x134C;   // stock int16 openMidi[6]
// Size of the registry of tailed allocations. CONFIRMED in game 2026-10-18: the peak was 2 objects, one matcher and
// one detector, with 0 evictions. 128 is at least 4 times the peak.
constexpr unsigned kTailedMax = 128;

constexpr uint32_t kTailMatcher = 0;
constexpr uint32_t kTailDetector = 1;

// Where an object keeps its tail.
struct TailLayout {
    uint32_t kind;
    uint32_t size;
    uint32_t magic;
    uint32_t tuning8;
};

constexpr TailLayout kMatTail = {kTailMatcher, kMatSize, kMatMagic, kMatTuning8};
constexpr TailLayout kDetTail = {kTailDetector, kDetSize, kDetMagic, kDetTuning8};
}  // namespace rsxrp

extern "C" {
__declspec(dllexport) extern uintptr_t g_rsxr_native_pitch;  // set before patching
// 1 while Play_Tuning_ApplyToDetection 0x5B63E0 runs, native tuner only. It re-applies the profile's six strings,
// for example around a tuner visit. While the song is loaded, its strings 6 and 7 stay in the tails and the lowest
// open note.
__declspec(dllexport) extern uintptr_t g_rsxr_profile_apply;
__declspec(dllexport) extern uintptr_t g_rsxr_fn_msize;  // MSVCR100 _msize
// Base MIDI per string. The stock constants of 0x873E90 and 0x873F80, plus B1 and F#1 for strings 6 and 7.
__declspec(dllexport) extern const int32_t g_rsxr_pitch_gbase[rsxr::kGuitarTuningSlots];
__declspec(dllexport) extern const int32_t g_rsxr_pitch_bbase[rsxr::kBassTuningSlots];

// Called from the stubs, cdecl. Integer only, because callers keep values in x87 registers. None throws.
__declspec(dllexport) void __cdecl RsxrPitch_DetReset(uint8_t* det);  // PR0
// The string count S4 widened the detector to for a 7 or 8 string song, 0 = stock. PR0 clears it when no song is
// loaded.
__declspec(dllexport) void __cdecl RsxrPitch_SetSongCount(const uint8_t* det, unsigned count);
__declspec(dllexport) unsigned __cdecl RsxrPitch_SongCount(const uint8_t* det);
__declspec(dllexport) void __cdecl RsxrPitch_DetTuned(uint8_t* det, const RsxrInt16Vec* v);  // S3 / PT1
// Moves the raw floor with the lowest open MIDI after every write of it. reset = 1 means the floor was just written
// by the reset. Game thread, never throws.
__declspec(dllexport) void __cdecl RsxrPitch_DetFloor(uint8_t* det, int reset);
// Logs a changed floor. It's a separate export, so the emulator tests can stub it out.
__declspec(dllexport) void __cdecl RsxrPitch_FloorLog(uint8_t* det, int floor, int want, int lowest, int reset);
__declspec(dllexport) void __cdecl RsxrPitch_MatNew(uint8_t* m);                           // PM0
__declspec(dllexport) void __cdecl RsxrPitch_MatTuned(uint8_t* m, const RsxrInt16Vec* v);  // PM1
// PC1-PC4. Returns 1 if obj has a valid tail, meaning we wrote it after _msize confirmed the size and it has the
// magic. kind is kTailMatcher (0) or kTailDetector (1). Safe in light mode, no CRT call and no x87 or SSE.
__declspec(dllexport) int __cdecl RsxrPitch_Tailed(uint8_t* obj, uint32_t kind);
// Empties the registry of tailed allocations, for tests.
void RsxrPitch_ClearTailed();
}

// Pure parts.
namespace rsxrp {
// tuning8 from a vector of n entries. The first min(n, 8) are copied and the rest are 0.
void FillTuning(const int16_t* v, size_t n, int16_t out[kSlots]);
// openMidi8 the way the stock writers compute it. Guitar is base[s] + t[s] with int16 wrap. Bass is base[s] + t[s]
// for s < 4 and the raw t[s] after that.
void FillOpen(const int16_t t[kSlots], bool bass, int16_t out[kSlots]);
// The lowest open MIDI after SetTuning. Starts at string 0 and is lowered by strings 6..n-1 on guitar, never raised.
// Bass stays unchanged.
int Lowest(int stock, const int16_t t[kSlots], size_t n, bool bass);
// The slot of the lowest open string among the first n entries, the first one on a tie. The stock code assumes
// string 0, but extended instruments put the lowest string in a later slot.
size_t LowestSlot(const int16_t open8[kSlots], size_t n);
// The expected pitch 0x873F80 computes over eight entries, with 32-bit wrap. Bass strings 0..3 and other
// instruments' strings 0..7 give tuning8[s] + base[s] + fret. Any other string gives fret - 1.
uint32_t ExpectedPitch8(const int16_t tuning8[kSlots], uint32_t instrument, uint32_t string, uint32_t fret);

// The detector's raw floor. Every MIDI note from it up is checked each frame (0x4DF2B0), and only peaks at or above
// it count. reset is what Play_Detector_Reset wrote, 24 or another mod's value. A song whose lowest string is below
// it gets one semitone below that string, so B0 = 23 gives 22. Never below kMinFloor.
constexpr int kStockFloor = 24;  // Play_Detector_Reset 0x4DBF73
// 0x4DF4D0 reads a note's strength at lag = rate / frequency from a 2048 buffer (+0xDD4), clamped to 2044. At 48 kHz
// (+0xDCC, both CONFIRMED in game) that's 23.5 Hz or MIDI 18.3, so G0 is the lowest string that fits.
// At 44.1 kHz the limit is lower.
constexpr int kMinFloor = 18;
int Floor(int reset, int lowest);
}  // namespace rsxrp
