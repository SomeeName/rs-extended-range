// Every settings table, listed once. The order is that of the keys and startup reads, and within each ini section
// that of the release template. kRsxrRemovedSettings follows diag, so removed keys are logged right after it.
// kRsxrUiTables lists every feature's overlay part once, in the order inside each tab.
#include "features/chords/chords.h"
#include "features/colours/colours.h"
#include "features/console/console.h"
#include "features/extras/extras.h"
#include "features/frets/frets.h"
#include "features/headstock/headstock.h"
#include "features/menuload/menuload.h"
#include "features/psarc/psarc.h"
#include "features/songload/songload.h"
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
    &kRsxrSongLoadSettings,
};
// Registered during static initialization, so the store sees every table before first use in the DLL and tests.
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
