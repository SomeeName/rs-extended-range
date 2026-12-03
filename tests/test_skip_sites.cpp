#include "platform/log.h"
#include "startup_sites.h"
#include "test.h"
#include <string>
#include <vector>

namespace {
std::vector<std::string>& Lines() {
    static std::vector<std::string> v;

    return v;
}

void Capture(const char* msg) {
    Lines().push_back(msg);
}

struct Capturing {
    Capturing() {
        Lines().clear();
        RsxrLog_SetSink(Capture);
    }

    ~Capturing() { RsxrLog_SetSink(nullptr); }
};
}  // namespace

TEST(skip_sites_keeps_ascii_ids_and_drops_spaces) {
    Capturing log;

    CHECK_EQ(RsxrStartup_ParseSkipSites(L""), std::string(",,"));
    CHECK_EQ(RsxrStartup_ParseSkipSites(L"TU8A, TS8B"), std::string(",TU8A,TS8B,"));
    CHECK_EQ(RsxrStartup_ParseSkipSites(L"A,,B,"), std::string(",A,,B,,"));
    CHECK(Lines().empty());
}

TEST(skip_sites_skips_and_logs_a_token_with_a_non_ascii_character) {
    Capturing log;

    // The old 7-bit mask turned U+00C1 into the letter A, so this token used to match the site AB.
    CHECK_EQ(RsxrStartup_ParseSkipSites(L"N1,\u00C1B,N2"), std::string(",N1,N2,"));
    CHECK_EQ(Lines().size(), size_t(1));
    CHECK_EQ(Lines().empty() ? std::string() : Lines()[0],
             std::string("[debug] skip_sites: \"?B\" has a non-ASCII character and cannot name a site - ignored"));
    CHECK_EQ(RsxrStartup_ParseSkipSites(L"\u00E9"), std::string(","));
}
