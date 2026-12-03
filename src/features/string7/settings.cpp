// The 7-string look's settings: [neck] string7_line (overlay and template) and their startup read.
#include "platform/settings.h"
#include "features/string7/string7.h"
#include "features/strings/strings.h"
#include "platform/config.h"
#include "platform/log.h"
#include "platform/uilayout.h"
#include <cstdio>
#include <iterator>

namespace {
using T = RsxrSetType;
using W = RsxrSetWhen;

RsxrString7Config g_config;

void Read(const wchar_t* iniPath) {
    g_config = RsxrString7_ReadIni(iniPath);
}

const RsxrSetDef kDefs[] = {
    {"neck.string7_line", L"neck", L"string7_line", T::Bool, W::Restart, "1", 0, 1, "7th string line",
     "Shows the string lines of the extra strings. Applies after a restart.", nullptr},
};
}  // namespace

const RsxrSetTable kRsxrString7Settings = {kDefs, int(std::size(kDefs)), Read};

namespace {
bool LiveLine(char* buf, size_t n) {
    RsxrGsStats gs{};

    RsxrGs_Stats(&gs);
    std::snprintf(buf, n, "%d native GuitarStrings", gs.native);

    return g_rsxr_string7_on != 0;
}

using U = RsxrUiTab;
using K = RsxrUiKind;

const RsxrUiItem kUi[] = {
    RsxrUiPlayerSection("Guitar"),
    RsxrUiPlayer("neck.string7_line", "Extra strings on the neck",
                 "Draws the extra strings across the neck. Applies after a restart."),
    {U::Status, K::OnOff, "7th string line", LiveLine},
};
}  // namespace

const RsxrUiTable kRsxrString7Ui = {kUi, int(std::size(kUi))};

const RsxrString7Config& RsxrString7_Config() {
    return g_config;
}

RsxrString7Config RsxrString7_ReadIni(const wchar_t* iniPath) {
    RsxrString7Config c;
    if (!iniPath) {
        return c;
    }

    c.string7LineRaw = RsxrSet_ReadTableInt(kRsxrString7Settings, "neck.string7_line", iniPath);
    c.string7Line = c.string7LineRaw != 0;

    return c;
}

void RsxrString7_Configure() {
    g_rsxr_string7_on = g_config.string7Line ? 1 : 0;
}

void RsxrString7_LogConfig() {
    RsxrLog("config: [neck] string7_line=%d -> 7th string line %s", g_config.string7LineRaw,
            g_config.string7Line ? "ON"
                                 : "off (N1 / N21 request stock counts, N12 keeps string 6 out of the SNG mask)");
}
