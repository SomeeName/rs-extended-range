#include "features/console/console.h"
#include "tempfile.h"
#include "test.h"
#include <string>

TEST(console_quickedit_off_clears_only_quickedit_and_sets_extended_flags) {
    // conhost default 0x1F7 is processed, line, echo, mouse, insert, QuickEdit, extended and auto position.
    CHECK_EQ(RsxrConsole_QuickEditOffMode(0x1F7), DWORD(0x1B7));
    CHECK_EQ(RsxrConsole_QuickEditOffMode(0x1E7), DWORD(0x1A7));
    // Without ENABLE_EXTENDED_FLAGS the QuickEdit bit is ignored, so always set it.
    CHECK_EQ(RsxrConsole_QuickEditOffMode(0x0047), DWORD(0x0087));
    CHECK_EQ(RsxrConsole_QuickEditOffMode(0), DWORD(ENABLE_EXTENDED_FLAGS));
    CHECK_EQ(RsxrConsole_QuickEditOffMode(0x1B7), DWORD(0x1B7));
}

TEST(console_quickedit_off_keeps_its_default_for_an_invalid_value) {
    const std::wstring none = rsxrtest::TempIni(L"qe_none", "[window]\r\nother=1\r\n");

    CHECK(RsxrConsole_QuickEditOffSetting(none.c_str()));  // missing means on
    DeleteFileW(none.c_str());

    const std::wstring off = rsxrtest::TempIni(L"qe_off", "[window]\r\nconsole_quickedit_off=0\r\n");

    CHECK(!RsxrConsole_QuickEditOffSetting(off.c_str()));
    DeleteFileW(off.c_str());

    const std::wstring on = rsxrtest::TempIni(L"qe_on", "[window]\r\nconsole_quickedit_off=1\r\n");

    CHECK(RsxrConsole_QuickEditOffSetting(on.c_str()));
    DeleteFileW(on.c_str());

    for (const char* value : {"2", "-1", "yes", "on", "1x", "", "99999999999"}) {
        const std::wstring p =
            rsxrtest::TempIni(L"qe_bad", (std::string("[window]\r\nconsole_quickedit_off=") + value + "\r\n").c_str());

        CHECK(RsxrConsole_QuickEditOffSetting(p.c_str()));  // invalid stays on, the safe side
        DeleteFileW(p.c_str());
    }
}
