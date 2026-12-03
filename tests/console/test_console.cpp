#include "features/console/console.h"
#include "test.h"

TEST(console_quickedit_off_clears_only_quickedit_and_sets_extended_flags) {
    // conhost default 0x1F7: processed, line, echo, window, mouse, insert, QuickEdit, extended
    CHECK_EQ(RsxrConsole_QuickEditOffMode(0x1F7), DWORD(0x1B7));
    CHECK_EQ(RsxrConsole_QuickEditOffMode(0x1E7), DWORD(0x1A7));
    // without ENABLE_EXTENDED_FLAGS the QuickEdit bit would be ignored: always set it
    CHECK_EQ(RsxrConsole_QuickEditOffMode(0x0047), DWORD(0x0087));
    CHECK_EQ(RsxrConsole_QuickEditOffMode(0), DWORD(ENABLE_EXTENDED_FLAGS));
    CHECK_EQ(RsxrConsole_QuickEditOffMode(0x1B7), DWORD(0x1B7));
}
