#include "logcapture.h"
#include "platform/build.h"
#include "platform/sites.h"
#include "startup_diag.h"
#include "test.h"

// Learn & Play is loaded at a random address, and the table has the site's image address for 0x400000.
TEST(site_diag_logs_the_expected_bytes_for_the_load_address) {
    const uint8_t text[] = {0x90, 0x90, 0xA1, 0x00, 0x10, 0x50, 0x00, 0x55, 0x8B, 0xED, 0x90, 0x90, 0x90};
    const RsxrSite site{"S1", "90 90 A1 ?? ?? ?? ?? 55 8B EC", 2, "A1 00 10 40 00", RsxrKind::Jmp, 5, -1, 0, 0, "",
                        "1"};
    rsxrtest::LogCapture log;

    RsxrBuild_Set(RsxrBuild::LearnAndPlay, 0x500000, nullptr, 0);
    RsxrStartupDiag_Site(site, text, sizeof text);
    RsxrBuild_Set(RsxrBuild::Unknown, 0, nullptr, 0);

    CHECK_EQ(log.Count("found A1 00 10 50 00, expected A1 00 10 50 00"), 1);
    CHECK_EQ(log.Count("(1 of 6 pattern bytes differ)"), 1);
}
