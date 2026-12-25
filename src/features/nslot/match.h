#pragma once
#include "features/nslot/nslot.h"
#include <cstdint>

// Native N-slot chord matcher. Play_Matcher_DetectChord 0x4E7B30 (stdcall matcher, int32 targets[], tolerance,
// history index, AL = matched) gets an int32[8] from every caller (strings 0-7, -1 = none). MD1 at its entry calls
// RsxrNs_DetectChord, which handles three cases.
//  - Up to six non-negative targets are compacted into out6 without the -1 holes, and the stock body runs on them
//    (returns -1). The stock algorithm ignores the holes, so these chords are judged bit for bit as before.
//  - Seven or eight targets go to rsxrmatch::MatchN, the stock algorithm over n targets (returns 0/1).
//  - A LowChord (two or three notes, the lowest below E1) also uses the port. Its lowest note may match on its
//    fundamental or its octave, where stock allows only the fundamental (returns 0/1).
// docs/ARCHITECTURE.md has the port's derivation.
extern "C" __declspec(dllexport) int __cdecl RsxrNs_DetectChord(const uint8_t* matcher, const int32_t* in8, int tol,
                                                                int hist, int32_t* out6);

namespace rsxrmatch {
constexpr int kMaxTargets = rsxrns::kSlots;

// Addresses bound by Rsxr_Startup from sites.json. X_MSORT, X_MINS1 and X_MINS2 are the std::sort pieces the stock
// matcher calls, X_MCMP is its comparator and X_MTAB is the subharmonic table 0x119A398.
struct Game {
    uintptr_t sort = 0, ins1 = 0, ins2 = 0, cmp = 0, table = 0;
    int misses = 2;     // seven/eight targets: how many may be missing ([chords] wide_misses)
    int lowOctave = 0;  // the special row's target below this MIDI also matches on its octave (0 = stock)
};

// Below E1 (MIDI 28, the lowest note of a stock bass) a string sounds mostly at its octave. In a chord of two or
// three notes the lowest one may also match on its octave, where stock allows only the fundamental.
constexpr int kLowOctave = 28;

// The stock algorithm over up to eight targets. It is pure apart from the game memory it reads (matcher, detector
// history frame, subharmonic table) and the game's sort routines.
int MatchN(const uint8_t* matcher, const int32_t* in, int n, int tol, int hist, const Game& g);
// 0x4E8650: exactly two positive targets and the second is the first + 12 (an octave dyad).
bool OctaveDyad(const int32_t* in, int n);
// Orders an octave dyad on a bass's extra strings the way the game's matcher wants it, lower note first. The low B has
// slot 4, so its note comes after the octave's. Changes nothing in any other chord. True if it swapped the two notes.
bool OrderExtraOctave(int32_t* in, int n);
// Two or three different targets and the lowest is below kLowOctave (the chords the octave rule changes).
bool LowChord(const int32_t* in, int n);
// Compacts the non-negative entries of in[0..n) into out6. False if there are more than six.
bool Compact6(const int32_t* in, int n, int32_t* out6);
// The subharmonic table 0x119A398 has rows of six int32 for MIDI 22-93 only. CONFIRMED: the game's own lookups bound
// it the same way (0x4DFCF0: midi - 22, unsigned compare with 0x47).
constexpr int kTableFirst = 22;
constexpr int kTableRows = 72;
constexpr int kTableColumns = 6;  // the note, then up to five subharmonics (0 = none)
constexpr int kMidiNotes = 128;   // MIDI notes 0-127
// The table row of `midi`. It is the game's row for 22-93 and the note alone ({midi, 0, 0, 0, 0, 0}) for every
// other note 0-127, the same rows the game's matcher reads through the mod's table (subharm.h). Null when `table`
// is not bound or `midi` is outside 0-127.
const int32_t* TableRow(uintptr_t table, int32_t midi);
}  // namespace rsxrmatch

extern "C" __declspec(dllexport) uintptr_t g_rsxr_fn_msort, g_rsxr_fn_mins1, g_rsxr_fn_mins2, g_rsxr_fn_mcmp,
    g_rsxr_matcher_table;
// The port over n targets with the bound game addresses and no SEH frame. Emulator tests compare it with the stock
// 0x4E7B30.
extern "C" __declspec(dllexport) int __cdecl RsxrNs_MatchPort(const uint8_t* matcher, const int32_t* in, int n, int tol,
                                                              int hist);
