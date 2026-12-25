#include "logcapture.h"
#include "startup_sites.h"
#include "test.h"
#include <string>

TEST(skip_sites_keeps_ascii_ids_and_drops_spaces) {
    rsxrtest::LogCapture log;

    CHECK_EQ(RsxrStartup_ParseSites(L"skip_sites", L""), std::string(",,"));
    CHECK_EQ(RsxrStartup_ParseSites(L"skip_sites", L"TU8A, TS8B"), std::string(",TU8A,TS8B,"));
    CHECK_EQ(RsxrStartup_ParseSites(L"skip_sites", L"A,,B,"), std::string(",A,,B,,"));
    CHECK(rsxrtest::LogLines().empty());
}

TEST(skip_sites_skips_and_logs_a_token_with_a_non_ascii_character) {
    rsxrtest::LogCapture log;

    // The old 7-bit mask turned U+00C1 into the letter A, so this token used to match the site AB.
    CHECK_EQ(RsxrStartup_ParseSites(L"skip_sites", L"N1,\u00C1B,N2"), std::string(",N1,N2,"));
    CHECK_EQ(rsxrtest::LogLines().size(), size_t(1));
    CHECK_EQ(rsxrtest::LogLines().empty() ? std::string() : rsxrtest::LogLines()[0],
             std::string("[debug] skip_sites: \"?B\" has a non-ASCII character and cannot name a site - ignored"));
    // The line names the key the token came from.
    CHECK_EQ(RsxrStartup_ParseSites(L"fail_sites", L"\u00E9"), std::string(","));
    CHECK_EQ(rsxrtest::LogLines().size(), size_t(2));
    CHECK(!rsxrtest::LogLines().empty() && rsxrtest::LogLines().back().rfind("[debug] fail_sites: ", 0) == 0);
}
