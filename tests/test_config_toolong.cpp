// RsxrConfig_ReadString's tooLong flag at the kRsxrIniValueMax limit.
#include "platform/config.h"
#include "platform/settings.h"
#include "tempfile.h"
#include "test.h"
#include <windows.h>
#include <string>

namespace {
constexpr size_t kMax = size_t(kRsxrIniValueMax);

bool TooLongFor(size_t len, size_t* got) {
    const std::string content = "[S]\nk=" + std::string(len, 'a') + "\n";
    const std::wstring ini = rsxrtest::TempIni(L"toolong", content.c_str());
    bool tooLong = false;
    const std::wstring v = RsxrConfig_ReadString(L"S", L"k", ini.c_str(), &tooLong);

    DeleteFileW(ini.c_str());
    *got = v.size();

    return tooLong;
}
}  // namespace

TEST(config_readstring_values_up_to_the_limit_are_not_too_long) {
    size_t got = 0;

    CHECK(!TooLongFor(1, &got));
    CHECK_EQ(got, size_t(1));
    CHECK(!TooLongFor(kMax - 1, &got));
    CHECK_EQ(got, kMax - 1);
    CHECK(!TooLongFor(kMax, &got));
    CHECK_EQ(got, kMax);
}

TEST(config_readstring_values_over_the_limit_are_flagged) {
    size_t got = 0;

    CHECK(TooLongFor(kMax + 1, &got));
    CHECK(got > kMax);
    CHECK(TooLongFor(kMax + 50, &got));
}

// The settings table keeps a text of the longest length the ini readers accept, and rejects one more character.
TEST(config_and_settings_share_one_length_limit) {
    const int row = RsxrSet_Find("assets.dir");

    CHECK(row >= 0);

    for (const size_t len : {kMax, kMax + 1}) {
        const std::string value(len, 'a');
        const std::wstring ini = rsxrtest::TempIni(L"settings_limit", ("[assets]\ndir=" + value + "\n").c_str());

        CHECK(RsxrSet_InitFromIni(ini.c_str()));
        CHECK_EQ(std::string(RsxrSet_Text("assets.dir")), len == kMax ? value : std::string(RsxrSet_Def(row).def));
        DeleteFileW(ini.c_str());
    }

    RsxrSet_InitFromIni(nullptr);  // back to the features' defaults
    RsxrSet_ResetToDefaults();
}
