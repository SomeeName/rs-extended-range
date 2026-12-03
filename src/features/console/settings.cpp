// The console's setting: [window] console_quickedit_off (overlay and template).
#include "platform/settings.h"
#include "features/console/console.h"
#include <iterator>

namespace {
using T = RsxrSetType;
using W = RsxrSetWhen;

const RsxrSetDef kConsoleDefs[] = {
    {"window.console_quickedit_off", L"window", L"console_quickedit_off", T::Bool, W::Restart, "1", 0, 1,
     "Console QuickEdit off",
     "A click into the CDLC enabler's console no longer starts a selection that blocks console writes. "
     "Applies after a restart.",
     nullptr},
};
}  // namespace

const RsxrSetTable kRsxrConsoleSettings = {kConsoleDefs, int(std::size(kConsoleDefs)), nullptr};
