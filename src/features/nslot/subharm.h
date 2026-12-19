#pragma once
// The mod's own subharmonic table (issue #640). The game's table 0x119A398 (X_MTAB) has rows of six int32 for MIDI
// 22-93 only, and four readers index it with the detected note unchecked (SB1-SB4, sites.json): a note at 19-21 reads
// the stock default tunings stored before the table. This table has a row for every MIDI note: rows 22-93 are copied
// from the game's table at startup (never shipped as data), every other row is the note alone with no subharmonics,
// the shape of the game's rows 22 and 23. The four readers are pointed at it (hooks_subharm.cpp).
#include "features/nslot/match.h"
#include <cstdint>

namespace rsxrsubharm {
constexpr int kRows = rsxrmatch::kMidiNotes;           // one row per MIDI note 0-127
constexpr int kColumns = rsxrmatch::kTableColumns;     // the note, then up to five subharmonics (0 = none)
constexpr int kStockFirst = rsxrmatch::kTableFirst;    // the game's first row (MIDI 22)
constexpr int kStockRows = rsxrmatch::kTableRows;      // the game's row count (22-93)
constexpr int kRowBytes = kColumns * sizeof(int32_t);  // the stride the readers' `lea r,[r*8+table]` scale to

using Row = int32_t[kColumns];

// Fills `out` (kRows rows) from the game's rows (`stock`: kStockRows rows, the first for MIDI kStockFirst). Every
// row outside the game's range is {note, 0, 0, 0, 0, 0}. False, with `out` unchanged, when a game row does not
// start with its own note (not the table this was written for).
bool Build(const Row* stock, Row* out);
}  // namespace rsxrsubharm

extern "C" {
// The table's address once RsxrSubharm_Prepare built it, 0 before (the readers then run the stock code).
__declspec(dllexport) extern uintptr_t g_rsxr_subharm_base;
// Reads of a row outside the game's range (notes below 22 or above 93) since the last song start.
__declspec(dllexport) extern uint32_t g_rsxr_subharm_outside;
}
