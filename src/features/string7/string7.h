#pragma once
#include "features/strings/strings.h"
#include "model/instrument.h"
#include "model/stringcolour.h"
#include <cstdint>
#include <string>

struct RsxrHookTable;
struct RsxrSetTable;
// N1 N5 N12 N13 N18-N21 and the X_* game function references (group Core): registration.cpp.
extern const RsxrHookTable kRsxrString7Hooks;

// The per-guitar 7-string frame behind N5 (Rnd_Guitar_Update, every frame): hooks.cpp. String 6 itself is a stock
// object of the native GuitarStrings (features/strings/strings.h); the stage-1 DLL-owned 7th string object S7 / S7G
// (N2-N4, N6, N7, N10, N11, N14-N17) was removed in 1.0.
//  - A guitar is driven by its build count alone (C-lite with the native publication). Without the publication at
//    runtime (a runtime loss of the Publish group) every guitar gets the stock six-string look; the older per-song
//    rule (S4 marked and armed a guitar) was removed.
//  - N12/N13 put string 6 into the SNG Section.stringMask (Rsxr_String7MaskBackfill), so the stock section dimming
//    covers it; N18-N21 and PL1 reach the native string 6 through Rsxr_String7BendTarget / Rsxr_String7Pluck.

// Game functions and data, bound by Rsxr_Startup from callref/ref sites (never written); the native GuitarStrings,
// pegs, frets and headstock model use them.
extern "C" {
__declspec(dllexport) extern uintptr_t g_rsxr_frame_global;  // X_DT      0x135FBFC (dt float at [[it]+0C0h])
// Some player in 7-string mode at the last song setup (S4). Log/diagnostics only.
__declspec(dllexport) extern volatile long g_rsxr_any7;

// N5 (the per-frame mid-hook, full mode). None throws.
__declspec(dllexport) void __cdecl Rsxr_GuitarFrame(uint8_t* guitar);
// The native GuitarStrings are freed (features/strings/hooks_copies.cpp): forgets the guitar's fret and
// headstock-model state.
__declspec(dllexport) void __cdecl Rsxr_GuitarStringsFreed(void* gs);
// PL1 (chord string 6): plucks the native string 6 (the native copy of the stock pluck). 1 = done.
__declspec(dllexport) int __cdecl Rsxr_String7Pluck(void* gs, uint32_t sngFret, uint32_t fret);
// The same for added string `string` (6 or 7; the native pluck copy checks the active count).
__declspec(dllexport) int __cdecl Rsxr_String7PluckString(void* gs, uint32_t string, uint32_t sngFret, uint32_t fret);
// N13 (integer-only, every level of every SNG load): the stock back-fill for bit 6 of
// Section.stringMask[level] (song = the SNG song: sections at +0F4h/+0F8h, 0x58 bytes each, mask
// bytes at +34h + level). A no-op without string-6 notes.
__declspec(dllexport) void __cdecl Rsxr_String7MaskBackfill(uint8_t* song, uint32_t level);
// The native string 6 of this GuitarStrings, else nullptr.
__declspec(dllexport) uint8_t* __cdecl Rsxr_String7DimTarget(void* gs);
// N19 / N20 (light mid-hooks, integer only, no log): the native string 6 of this GuitarStrings (ghost: its ghost
// string; the callers pass 0), else nullptr. Rsxr_String7BendTarget without the log.
__declspec(dllexport) uint8_t* __cdecl Rsxr_String7BendObject(void* gs, uint32_t ghost);
// N18: the native string 6 the stock string-bend call of 0x7E3700 (Rnd_GuitarString_SetBend 0x598910 from the detected
// bend) acts on, else nullptr. kind: 0 (bend; the only one left, logs the first per song) or 1 (release, no log). The
// arguments stay as the emulator oracle records them (tools/tests/test_midhook_cold.py).
__declspec(dllexport) uint8_t* __cdecl Rsxr_String7BendTarget(void* gs, uint32_t kind, uint32_t fret,
                                                              uint32_t amountBits);
}

namespace rsxrs7 {
using rsxr::kMaxGuitars;  // side table entries (GuitarStrings*)
// The SNG song's section vector (begin at +F4h, end at +F8h) and the size of one section.
constexpr uint32_t kSongSectionsBegin = 0xF4, kSongSectionsEnd = 0xF8, kSectionSize = 0x58;
}  // namespace rsxrs7

// fix/escrebuild: the guitar object `guitar` is gone (released by the game, e.g. a clite rebuild): every per-guitar
// state keyed by its address is dropped WITHOUT touching the object (assetload headstock slot, fret bar slot, grid
// state). Idempotent; null is ignored. Game thread.
void Rsxr_GuitarGone(void* guitar);

// The per-guitar work of the other features runs from a table, the way song setup does (features/pitch/pitch.h), so
// this feature does not include theirs. `frame` rows run every frame for a native guitar, in table order. `gone` rows
// run when a guitar object is gone. `stringsFreed` rows run when its native GuitarStrings are freed, before `gone`.
struct RsxrGuitarFrame {
    uint8_t* guitar;
    uint8_t* gs;    // its native GuitarStrings
    bool extended;  // an extended range guitar or bass
    bool want;      // an extended range guitar, which gets the added strings and peg
};

struct RsxrGuitarHooks {
    void (*const* frame)(const RsxrGuitarFrame&);
    size_t frames;
    void (*const* gone)(const uint8_t* guitar);
    size_t gones;
    void (*const* stringsFreed)(const uint8_t* gs);
    size_t freed;
};

// The table (src/registry.cpp).
extern const RsxrGuitarHooks kRsxrGuitarHooks;
void RsxrString7_ResetLog();  // song setup: the string7 log lines may appear again
// The guitar's native string 6 (Rsxr_String7DimTarget of its GuitarStrings), else nullptr.
uint8_t* RsxrString7_ObjectOf(void* guitar);

// The back-fill of SNG PostProcessNotes 0x55CD30..0x55CE3D for one string bit and one level over
// `count` sections (stride 0x58, mask byte at +34h + level): walking down from the last section, a
// section that uses the string lights it in the section before (one step only). Returns the number
// of sections that use the string after the back-fill; *added = the sections it lit early.
int RsxrString7_BackfillBit(uint8_t* sections, int count, uint32_t level, uint8_t bit, int* added);

// ---- settings (settings.cpp)

// [neck] string7_line.
extern const RsxrSetTable kRsxrString7Settings;
// The 7th string line's player setting and status row (platform/uilayout.h).
struct RsxrUiTable;
extern const RsxrUiTable kRsxrString7Ui;

// [neck] as read at startup.
//   string7_line=0|1         1 (default): the 7th string line on the neck (native strings, features/strings/strings.h).
//                            0: N1 / N21 request the stock instance counts and N12 keeps string 6 out
//                            of the SNG section mask (the sites stay patched).
struct RsxrString7Config {
    int string7LineRaw = 1;
    bool string7Line = true;  // raw != 0
};

// Reads [neck] string7_line from a resolved ini path (nullptr: the default).
RsxrString7Config RsxrString7_ReadIni(const wchar_t* iniPath);
// The last startup read (RsxrSet_ReadIni).
const RsxrString7Config& RsxrString7_Config();
// At startup, before any site is patched: the 7th string line switch (g_rsxr_string7_on) follows the last startup read.
void RsxrString7_Configure();
// The startup log line of [neck] string7_line.
void RsxrString7_LogConfig();

// R2, R3a-R3c, R4, R6 (hooks_lanes.cpp): one coordinate of string 6's lane cell, extrapolated from strings 0 and 1 (2 *
// cell0 - cell1), rounded once to float. Equals the old x87 code's float for finite results (both correctly rounded: 53
// and 64 bits are at least 2 * 24 + 2). Inline: the sse-mode callbacks must not get a float back through ST0.
inline float RsxrString7_ExtrapolateLane(float cell0, float cell1) {
    return float(2.0 * cell0 - cell1);
}
