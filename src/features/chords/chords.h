#pragma once
#include <cstdint>

struct RsxrHookTable;
struct RsxrSetTable;
// The CL* sites that run the chord loops over eight strings.
extern const RsxrHookTable kRsxrChordHooks;
// B1 and the B2 stub that scale a chord frame over the extra strings.
extern const RsxrHookTable kRsxrChordFrameHooks;

// Chords on extended instruments. The game's own chord code handles detection, gems, tails and the rest over the
// T8/C8 records. This module keeps the arrangement state, the CL* sites and the chord frame span.
// The frame model has a fixed six-string height, so a frame is scaled to cover the extra lanes.
// S4 runs once per player at song setup. It resets the matcher statistics and the chord frame marks.
void RsxrChord_OnSong();

// B1 marks the frame geometry of `chordObj` (template at +0x30) on highway `player` (guitar at +0x37C) when the
// instrument is extended. B2 fills g_rsxr_box_scale and g_rsxr_box_trans for a marked frame and returns 1, or 0 for
// the stock span. Kind and string count come from the highway's InstrumentInfo +0 and +0xB, so co-op players differ.
extern "C" __declspec(dllexport) void __cdecl RsxrChord_OnBoxGeom(void* geom, const void* chordObj, const void* player);
extern "C" __declspec(dllexport) int __cdecl RsxrChord_BoxScale(const void* geom);
// BA1 and BA2 give a chord's accent piece the chord frame's string-axis span on an extended instrument.
extern "C" __declspec(dllexport) void __cdecl RsxrChord_OnAccentPiece(void* entity, const void* player);
extern "C" __declspec(dllexport) float g_rsxr_box_scale[3];
extern "C" __declspec(dllexport) float g_rsxr_box_trans[3];
// Sets g_rsxr_match_misses from [chords] wide_misses at startup.
void RsxrChord_Configure();

// The [chords] settings table. Its apply hook takes live changes from the overlay.
extern const RsxrSetTable kRsxrChordSettings;
struct RsxrUiTable;
extern const RsxrUiTable kRsxrChordUi;

// Writes the CL* sites at startup when native strings are on.
void RsxrChord_StartLoops(bool nativeStrings);

// Number of CL* sites written, 0 when the Chords group fails.
extern "C" {
__declspec(dllexport) extern uintptr_t g_rsxr_native_chordloops;
// The native main or ghost object of added string s, or 0 without a native owner, active slot or usable model.
__declspec(dllexport) uint8_t* __cdecl RsxrChordLoops_Target(uint8_t* owner, uint32_t s, uint32_t ghost);
}
