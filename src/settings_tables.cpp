// Every settings table, listed once (platform/settings.h). Each feature owns its table (keys, defaults, overlay
// labels, help, its startup read); this list only orders them.
//
// The order is the order of the keys (RsxrSet_Def, RsxrSet_Save) and of the startup reads, and within each ini section
// the order of the release template (scripts/package.ps1 orders the sections, docs/release/SETTINGS.md follows it):
//   [debug]  diagnostics, tuner_autotune                       -> diag (private), tuner
//   [neck]   string7_line, spacing_*                         -> string7, spacing
// kRsxrRemovedSettings (no keys) follows diag: the removed keys are logged right after [debug] diagnostics is read.
//
// kRsxrUiTables lists every feature's overlay part once (platform/uilayout.h). Its order is the order inside each tab:
//   Status "features"  ramp copy, 7th string line, fret extend, 7th tuning peg, tuner, diagnostics
//   Neck  spacing, headstock    Debug  diag    Window  window, overlay
//   Player (the default tabs)  colour, string7 ("Guitar", with headstock and chords below it; spacing is under Neck),
//   tuner, overlay
#include "features/chords/chords.h"
#include "features/colours/colours.h"
#include "features/console/console.h"
#include "features/extras/extras.h"
#include "features/frets/frets.h"
#include "features/headstock/headstock.h"
#include "features/menuload/menuload.h"
#include "features/psarc/psarc.h"
#include "features/spacing/spacing.h"
#include "features/string7/string7.h"
#include "features/tuner/tuner.h"
#include "overlay/overlay.h"
#include "platform/settings.h"
#include "platform/uilayout.h"
#include "settings_removed.h"
#include <iterator>

// clang-format off: the RSXR_PRIVATE_* macros expand to table entries (src/features/extras/extras.h)
const RsxrSetTable* const kRsxrSettingTables[] = {
    &kRsxrOverlaySettings,
    RSXR_PRIVATE_DIAG_SETTINGS
    &kRsxrRemovedSettings,
    &kRsxrTunerSettings,
    &kRsxrString7Settings,
    &kRsxrSpacingSettings,
    &kRsxrHeadstockSettings,
    &kRsxrColourSettings,
    &kRsxrChordSettings,
    &kRsxrPsarcSettings,
    RSXR_PRIVATE_WINDOW_SETTINGS
    &kRsxrConsoleSettings,
    &kRsxrMenuLoadSettings,
};
// Registered during static initialization, so the store sees every table before its first use, in the DLL, the
// unit tests and the fuzz targets alike.
const bool kRsxrSettingTablesRegistered =
    (RsxrSet_Register(kRsxrSettingTables, int(std::size(kRsxrSettingTables))), true);

const RsxrUiTable* const kRsxrUiTables[] = {
    &kRsxrColourUi,
    &kRsxrString7Ui,
    &kRsxrFretUi,
    &kRsxrSpacingUi,
    &kRsxrHeadstockUi,
    &kRsxrChordUi,
    &kRsxrTunerUi,
    RSXR_PRIVATE_DIAG_UI
    RSXR_PRIVATE_WINDOW_UI
    &kRsxrOverlayUi,
};
// clang-format on
const int kRsxrUiTableCount = int(std::size(kRsxrUiTables));
