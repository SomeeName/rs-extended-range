#include "asset_state.h"
#include "features/headstock/assetload.h"
#include "platform/log.h"
#include "test.h"
#include <windows.h>
#include <filesystem>
#include <fstream>
#include <string>
#include <vector>

namespace {
std::vector<std::string> inputLogs;

void InputLog(const char* s) {
    inputLogs.emplace_back(s);
}

std::filesystem::path InputIni(const std::string& text) {
    wchar_t temp[MAX_PATH]{};

    GetTempPathW(MAX_PATH, temp);
    const auto p =
        std::filesystem::path(temp) / ("rsxr_asset_inputs_" + std::to_string(GetCurrentProcessId()) + ".ini");
    std::ofstream out(p, std::ios::binary);

    out << text;

    return p;
}

bool InputLogged(const std::string& part) {
    for (const auto& s : inputLogs) {
        if (s.find(part) != std::string::npos) {
            return true;
        }
    }

    return false;
}

void InputConfigure(const std::string& text) {
    const auto p = InputIni(text);

    inputLogs.clear();
    RsxrLog_SetSink(InputLog);
    RsxrAsset_Configure(p.c_str());
    RsxrLog_SetSink(nullptr);
    std::filesystem::remove(p);
}
}  // namespace

// The removed switches no longer turn the mod's headstock off. The log says so.
TEST(asset_inputs_removed_switches_are_ignored) {
    const rsxrtest::AssetState state;

    for (const char* key : {"headstocks", "headstock7", "follow_rsmods_headstock"}) {
        InputConfigure("[assets]\r\n" + std::string(key) + "=0\r\n");
        CHECK_EQ(g_rsxr_asset_on, uintptr_t(1));
        CHECK(InputLogged("no longer used"));
    }
}

// RSMods.ini [Toggle Switches] Headstock = on, in any case, is RSMods' Remove Headstock option. RemoveHeadstockWhen
// says when it applies, by default per song.
TEST(asset_inputs_rsmods_remove_headstock) {
    const auto mode = [](const std::string& text) {
        const auto p = InputIni(text);
        const RsmodsHead v = RsxrAsset_RsmodsHeadstock(p.c_str());

        std::filesystem::remove(p);

        return v;
    };

    CHECK(mode("[Toggle Switches]\r\nHeadstock = on\r\nRemoveHeadstockWhen = song\r\n") == RsmodsHead::kInSong);
    CHECK(mode("[Toggle Switches]\r\nHeadstock=ON\r\n") == RsmodsHead::kInSong);
    CHECK(mode("[Toggle Switches]\r\nHeadstock=on\r\nRemoveHeadstockWhen=Startup\r\n") == RsmodsHead::kAlways);
    CHECK(mode("[Toggle Switches]\r\nHeadstock=on\r\nRemoveHeadstockWhen=manual\r\n") == RsmodsHead::kShown);
    CHECK(mode("[Toggle Switches]\r\nHeadstock = off\r\nRemoveHeadstockWhen=startup\r\n") == RsmodsHead::kShown);
    CHECK(mode("[Toggle Switches]\r\n") == RsmodsHead::kShown);
    CHECK(mode("[Other]\r\nHeadstock = on\r\n") == RsmodsHead::kShown);
    CHECK(RsxrAsset_RsmodsHeadstock(nullptr) == RsmodsHead::kShown);
    CHECK(RsxrAsset_RsmodsHeadstock(L"") == RsmodsHead::kShown);
}

TEST(asset_rsmods_hides_like_rsmods) {
    CHECK(RsxrAsset_RsmodsHides(RsmodsHead::kAlways, true) && RsxrAsset_RsmodsHides(RsmodsHead::kAlways, false));
    CHECK(RsxrAsset_RsmodsHides(RsmodsHead::kInSong, false) && !RsxrAsset_RsmodsHides(RsmodsHead::kInSong, true));
    CHECK(!RsxrAsset_RsmodsHides(RsmodsHead::kShown, false) && !RsxrAsset_RsmodsHides(RsmodsHead::kShown, true));
}
