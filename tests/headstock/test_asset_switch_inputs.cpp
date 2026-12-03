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

TEST(asset_inputs_invalid_switch_does_not_enable_headstock) {
    for (const char* key : {"headstocks", "headstock7"}) {
        for (const auto& value : std::vector<std::string>{"-1", "2", "1junk", std::string(1000, '9')}) {
            InputConfigure("[assets]\r\n" + std::string(key) + "=" + value + "\r\n");
            CHECK_EQ(g_rsxr_asset_on, uintptr_t(0));
            CHECK(InputLogged("invalid integer"));
        }
    }
}

// headstocks was called headstock7 until 1.0.0-beta.7: the old name still counts while the new one is not set.
TEST(asset_inputs_switch_old_name) {
    const auto read = [](const std::string& text) {
        const auto p = InputIni(text);
        const int v = RsxrAsset_ReadSwitch(p.c_str());

        std::filesystem::remove(p);

        return v;
    };

    CHECK_EQ(read("[assets]\r\n"), 1);
    CHECK_EQ(read("[assets]\r\nheadstock7=0\r\n"), 0);
    CHECK_EQ(read("[assets]\r\nheadstocks=0\r\n"), 0);
    CHECK_EQ(read("[assets]\r\nheadstock7=0\r\nheadstocks=1\r\n"), 1);
    CHECK_EQ(read("[assets]\r\nheadstock7=1\r\nheadstocks=0\r\n"), 0);
    CHECK_EQ(read("[assets]\r\nheadstocks=junk\r\n"), 0);

    InputConfigure("[assets]\r\nheadstock7=0\r\n");
    CHECK_EQ(g_rsxr_asset_on, uintptr_t(0));
}

// RSMods.ini: [Toggle Switches] Headstock = on (any case) is RSMods' Remove Headstock option.
TEST(asset_inputs_rsmods_remove_headstock) {
    const auto removes = [](const std::string& text) {
        const auto p = InputIni(text);
        const bool v = RsxrAsset_RsmodsRemovesHeadstock(p.c_str());

        std::filesystem::remove(p);

        return v;
    };

    CHECK(removes("[Toggle Switches]\r\nHeadstock = on\r\nRemoveHeadstockWhen = song\r\n"));
    CHECK(removes("[Toggle Switches]\r\nHeadstock=ON\r\n"));
    CHECK(!removes("[Toggle Switches]\r\nHeadstock = off\r\n"));
    CHECK(!removes("[Toggle Switches]\r\n"));
    CHECK(!removes("[Other]\r\nHeadstock = on\r\n"));
    CHECK(!RsxrAsset_RsmodsRemovesHeadstock(nullptr));
    CHECK(!RsxrAsset_RsmodsRemovesHeadstock(L""));
}
