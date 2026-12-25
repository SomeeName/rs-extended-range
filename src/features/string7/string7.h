#pragma once
#include "features/strings/strings.h"
#include "model/instrument.h"
#include "model/stringcolour.h"
#include <cstdint>
#include <string>

struct RsxrHookTable;
struct RsxrSetTable;
extern const RsxrHookTable kRsxrString7Hooks;

// N5 runs the per-guitar frame from Rnd_Guitar_Update. A guitar shows the string count it was built with. Without
// native publication every guitar keeps the stock six-string look. N12 and N13 add strings 6 and 7 to the SNG section
// string mask so the stock section dimming covers them.

extern "C" {
__declspec(dllexport) extern uintptr_t g_rsxr_frame_global;  // X_DT 0x135FBFC, dt float at [[it]+0xC0]
// Some player used seven strings at the last song setup. For the log.
__declspec(dllexport) extern volatile long g_rsxr_any7;

// N5, a Full mode mid-hook. None of these throw.
__declspec(dllexport) void __cdecl Rsxr_GuitarFrame(uint8_t* guitar);
// Forgets the guitar's fret and headstock model state when its native GuitarStrings are freed.
__declspec(dllexport) void __cdecl Rsxr_GuitarStringsFreed(void* gs);
// PL1 plucks the native string 6 for a chord. Returns 1 when done.
__declspec(dllexport) int __cdecl Rsxr_String7Pluck(void* gs, uint32_t sngFret, uint32_t fret);
// The same for string 6 or 7. The native pluck copy checks the active count.
__declspec(dllexport) int __cdecl Rsxr_String7PluckString(void* gs, uint32_t string, uint32_t sngFret, uint32_t fret);
// N13 runs the stock back-fill for bits 6 and 7 of Section.stringMask[level] on every SNG load. Sections sit at +0xF4
// and +0xF8, 0x58 bytes each, with the mask byte at +0x34 + level. Integer only.
__declspec(dllexport) void __cdecl Rsxr_String7MaskBackfill(uint8_t* song, uint32_t level);
// The native string 6 of this GuitarStrings, else nullptr.
__declspec(dllexport) uint8_t* __cdecl Rsxr_String7DimTarget(void* gs);
// N19 and N20, Light mode with no log. The native string 6, or its ghost, else nullptr.
__declspec(dllexport) uint8_t* __cdecl Rsxr_String7BendObject(void* gs, uint32_t ghost);
// N18 returns the native string 6 that the bend call of 0x7E3700 to Rnd_GuitarString_SetBend 0x598910 acts on.
// kind 0 is a bend and logs the first per song, 1 is a release. The arguments match the emulator oracle.
__declspec(dllexport) uint8_t* __cdecl Rsxr_String7BendTarget(void* gs, uint32_t kind, uint32_t fret,
                                                              uint32_t amountBits);
}

namespace rsxrs7 {
using rsxr::kMaxGuitars;
constexpr uint32_t kSongSectionsBegin = 0xF4, kSongSectionsEnd = 0xF8, kSectionSize = 0x58;
}  // namespace rsxrs7

// The game released a guitar object, for example in a C-lite rebuild. Drops all per-guitar state keyed by its
// address without touching the object. Safe to repeat, and null is ignored. Game thread.
void Rsxr_GuitarGone(void* guitar);

// Other features' per-guitar work runs from this table, so this feature does not include theirs. frame rows run
// every frame for a native guitar. stringsFreed rows run when its GuitarStrings are freed, then gone rows when the
// guitar is gone.
struct RsxrGuitarFrame {
    uint8_t* guitar;
    uint8_t* gs;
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

extern const RsxrGuitarHooks kRsxrGuitarHooks;
void RsxrString7_ResetLog();  // at song setup, so the log lines appear again
// Whether this song's note tails use the extended bass layout with the low B in slot 4. Set with the colors' low B.
void RsxrString7_SetBassTails(bool on);
// The guitar's native string 6, else nullptr.
uint8_t* RsxrString7_ObjectOf(void* guitar);

// The back-fill of SNG PostProcessNotes 0x55CD30..0x55CE3D for one string bit and level. Walking down from the
// last section, a section that uses the string also lights it in the section before, one step only. Returns how
// many sections use the string afterwards, and *added holds how many were lit early.
int RsxrString7_BackfillBit(uint8_t* sections, int count, uint32_t level, uint8_t bit, int* added);
// How many sections have any of the bits set.
int RsxrString7_SectionsWith(const uint8_t* sections, int count, uint32_t level, uint8_t bits);

extern const RsxrSetTable kRsxrString7Settings;
struct RsxrUiTable;
extern const RsxrUiTable kRsxrString7Ui;

// [neck] string7_line, 1 by default, shows the extra string lines on the neck. With 0, the frame hides them and strings
// 6 and 7 stay out of the section mask. The string instances are requested and loaded either way.
struct RsxrString7Config {
    int string7LineRaw = 1;
    bool string7Line = true;
};

// Reads [neck] string7_line from an ini path, nullptr gives the default.
RsxrString7Config RsxrString7_ReadIni(const wchar_t* iniPath);
const RsxrString7Config& RsxrString7_Config();
// Sets g_rsxr_string7_on from the last startup read, before any site is patched.
void RsxrString7_Configure();
void RsxrString7_LogConfig();
