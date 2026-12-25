#pragma once
#include "model/slots.h"
#include "model/switches.h"
#include <cstdint>
#include <string>

// The tuner for 7 and 8 string guitar and 5 and 6 string bass. This is the only tuner header that code outside
// src/features/tuner/ includes.
//
// It has three parts. The shared hooks in hooks.cpp read the extra string keys and set the wrong-instrument limit.
// The pre-song tuner opens before song setup, so these keys are the only early source. The native session in
// hooks_session.cpp and friends runs relocated copies of the UI_PlayerTuner methods. tuningname.cpp and
// hooks_names.cpp show extended tuning names.

struct RsxrSetTable;

extern "C" {
__declspec(dllexport) extern uintptr_t g_rsxr_tuner_auto;  // [debug] tuner_autotune seconds, 0 = off
// Non-zero while a native session exists or autotune is on. When it is 0, W runs the stock check.
__declspec(dllexport) extern volatile long g_rsxr_tuner_any;
__declspec(dllexport) extern uintptr_t g_rsxr_lowrange;  // [tuner] lowrange
}

// ---- settings (settings.cpp)

extern const RsxrSetTable kRsxrTunerSettings;
struct RsxrUiTable;
extern const RsxrUiTable kRsxrTunerUi;

// [tuner] and [debug] tuner_autotune as read at startup.
//   lowrange=1 (default) lowers the wrong-instrument limit of a native session to its lowest string, so Drop A, A and
//     G Standard don't warn. 0 keeps the stock 34. Stock sessions always use the stock limit.
//   names=1 (default) shows the names of extended tunings in the song list, song pages and tuner. 0 shows the stock
//     names.
//   name_prefix and name_suffix are put around such a name. The suffix defaults to "7Str", giving "B Standard 7Str",
//     and "8Str", "5Str" or "6Str" on the other instruments. Each is ASCII and at most 31 characters, else the default
//     is used and logged.
//   [debug] tuner_autotune=N reports a string as tuned N seconds (1..30) after it was selected.
//     It's for test driving without a guitar. 0 (default) is off.
struct RsxrTunerConfig {
    int tunerLowRangeRaw = 1;
    bool tunerLowRange = true;
    int tunerAutotune = 0;  // seconds, 0 = off, clamped to 0..30
    int tunerNamesRaw = 1;
    bool tunerNames = true;
    std::string namePrefix;
    std::string nameSuffix = "7Str";
    bool nameAffixValid = true;  // false if one of them was invalid and got its default
};

// Reads the settings from an ini path. nullptr gives the defaults.
RsxrTunerConfig RsxrTuner_ReadIni(const wchar_t* iniPath);
const RsxrTunerConfig& RsxrTuner_Config();
// Printable ASCII, at most 31 characters.
bool Rsxr_ValidNameAffix(const std::wstring& text);

// ---- startup (hooks.cpp, hooks_copies.cpp)

// Applies and logs the settings. Runs before any site is patched.
void RsxrTuner_Configure();
// Turns the native tuner on before any site is patched. The checks after site resolve may still turn it off.
void RsxrTuner8_Configure();
// Builds the session copies from the live code. Returns false and turns native_tuner off on failure.
bool RsxrTuner8_BuildCopies();
// The native tuner needs the native strings, FretGrid and colors, because their copies carry in-place edits.
// If any of them or our own copies fail, native_tuner is turned off.
void RsxrTuner8_Prepare();
// skip is [debug] skip_sites as ",ID,...,". Skipping any TU8 or TS8 site turns native_tuner off, because the
// grown session, its copies and its mid-hooks only work together.
void RsxrTuner8_ApplySkip(const std::string& skip);

// Overlay status.
struct RsxrTunerStats {
    int sessions;
    bool any;
};

void RsxrTuner_Stats(RsxrTunerStats* out);

// kRsxrTunerHooks is the native session, group Tuner. kRsxrTunerCoreHooks holds the shared hooks and tuning names in
// group Core, where any failure aborts patching.
struct RsxrHookTable;
extern const RsxrHookTable kRsxrTunerHooks;
extern const RsxrHookTable kRsxrTunerCoreHooks;
// The extended entries of the tuning filter, an optional group.
extern const RsxrHookTable kRsxrTunerFilterHooks;
// 1 until the TuningFilter group fails. It gates the group's rows.
extern uintptr_t g_rsxr_tn_filter;
// The string count in the arrangement labels, an optional group with its own switch, 1 until the group fails.
extern const RsxrHookTable kRsxrTunerLabelHooks;
extern uintptr_t g_rsxr_tn_labels;

// ---- logic (tuner.cpp), no Win32 and no game state

namespace rsxrtuner {
// The game's wrong-instrument limit, a MIDI mean of 34.0 (X_WTHR).
constexpr int kStockWrongThreshold = 34;

// min(34, lowestOpen - 1).
int WrongThreshold(int lowestOpen);

// The base note UI_PlayerTuner_GetTolerance uses for a string. Strings 0..5 use the game's table. For strings 6 and 7
// we return their standard open note, because the game's table has bass notes behind the guitar ones.
int ToleranceBase(int string);

// One of the keys RsxrString4..7 of a tuning JSON.
struct ExtraKey {
    bool has = false;
    int offset = 0;
};

// The stock "tuner needed" checks 0x5B6DA0 and 0x5B68F0 compare strings 0..5 only. The extra strings differ when the
// target has a key that the profile's tuning lacks or has with another offset. A key only the profile has doesn't
// count, for example a six-string song after a seven-string one.
bool ExtrasDiffer(const ExtraKey target[4], const ExtraKey profile[4]);

// Whether color slot 4 gets string 6's grey for an extended bass's low B. Not if a guitar target was read within
// the last second, because co-op reads both players' targets together.
constexpr bool BassLowB(bool extendedBass, bool guitarSeen, uint32_t sinceGuitarMs) {
    return extendedBass && (!guitarSeen || sinceGuitarMs > 1000);
}
}  // namespace rsxrtuner

namespace rsxrtu {
using rsxr::kTunerSessionGuitar;

// The tuning order of n strings. The strings above 6 come first, lowest first, then 0..5. An extended bass starts
// on its low B (string 4), then E A D G, then the high C (string 5).
void Order(int n, uint8_t out[8], bool bass = false);
// The next or previous string in the order, or -1.
int Step(const uint8_t* order, int n, int cur, int dir);

// A session goes native for a 7 or 8 string target, or when its guitar has more than six strings, so the stock
// six-slot arrays are never used on such a guitar. An extended bass goes native too, because only the native order
// starts on its low B.
constexpr bool GoesNative(int n, bool wasNative, unsigned guitarCount, bool bass = false) {
    return n > 6 || wasNative || guitarCount > 6 || (bass && rsxr::IsExtendedBass(guitarCount));
}

// Open MIDI notes of every slot from the six offsets and the extra two.
void Targets(const int* offs, const int extra[2], int open[8], int off[8]);
// Label text of an extra string, such as "B" or "F#".
const char* NoteName(int midi);
}  // namespace rsxrtu
