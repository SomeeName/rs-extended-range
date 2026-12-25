#include "features/psarc/psarc.h"
#include "features/publish/publish.h"
#include "hook_rules.h"
#include "platform/config.h"
#include "platform/log.h"
#include "platform/settings.h"
#include "settings_removed.h"
#include "tempfile.h"
#include "test.h"
#include "testutil.h"
#include <windows.h>
#include <cwchar>
#include <string>
#include <vector>

TEST(config_find_ini_uses_rsxr_name) {
    CHECK(RsxrConfig_FindIni(nullptr, L"C:\\Game\\") == L"C:\\Game\\rsxr.ini");
    CHECK(RsxrConfig_FindIni(L"C:\\Other\\my.ini", L"C:\\Game\\") == L"C:\\Other\\my.ini");
    CHECK(RsxrConfig_FindIni(L"", L"C:\\Game\\").empty());  // not resolvable, stays as given
}

// RsxrConfig_ReadPresent tells a missing key from an empty one. RsxrConfig_ReadInt and RsxrRemoved_ReadIni build on it.
TEST(config_read_present_tells_missing_from_empty_and_present) {
    const std::wstring p = rsxrtest::TempIni(L"present", "[s]\r\nempty=\r\nset=1\r\nspaced= 7 \r\n");
    std::wstring v = L"unchanged";

    CHECK(!RsxrConfig_ReadPresent(L"s", L"missing", p.c_str(), &v));
    CHECK(v == L"unchanged");
    CHECK(!RsxrConfig_ReadPresent(L"other", L"set", p.c_str(), &v));
    CHECK(RsxrConfig_ReadPresent(L"s", L"empty", p.c_str(), &v));
    CHECK(v.empty());
    CHECK(RsxrConfig_ReadPresent(L"s", L"set", p.c_str(), &v));
    CHECK(v == L"1");
    CHECK(RsxrConfig_ReadPresent(L"s", L"spaced", p.c_str(), &v));
    CHECK(v == L"7");  // the API trims the value
    CHECK(!RsxrConfig_ReadPresent(L"s", L"set", LR"(Z:\does\not\exist\rsxr.ini)", &v));

    // Missing gives the default, empty is invalid (0), present gives the value.
    CHECK_EQ(RsxrConfig_ReadInt(L"s", L"missing", 1, p.c_str()), 1);
    CHECK_EQ(RsxrConfig_ReadInt(L"s", L"empty", 1, p.c_str()), 0);
    CHECK_EQ(RsxrConfig_ReadInt(L"s", L"set", 0, p.c_str()), 1);
    CHECK_EQ(RsxrConfig_ReadInt(L"s", L"spaced", 0, p.c_str(), 9), 7);
    DeleteFileW(p.c_str());
}

TEST(config_removed_keys_count_empty_values_and_skip_missing_ones) {
    const std::wstring none = rsxrtest::TempIni(L"removed_none", "[debug]\r\ndiagnostics=1\r\n");

    CHECK_EQ(RsxrRemoved_ReadIni(none.c_str()), 0);
    DeleteFileW(none.c_str());
    const std::wstring empty = rsxrtest::TempIni(L"removed_empty", "[color]\r\nramp_swap=\r\n");

    CHECK_EQ(RsxrRemoved_ReadIni(empty.c_str()), 1);  // present without a value still counts
    DeleteFileW(empty.c_str());
    CHECK_EQ(RsxrRemoved_ReadIni(nullptr), 0);
}

// The debug switches outside the settings tables take 0 and 1 only. Anything else counts as off, except for
// [debug] log_redact and [window] console_quickedit_off, which keep the safe on state.
static std::string Narrow(const wchar_t* text) {
    std::string out;

    for (; *text; ++text) {
        out += char(*text);
    }

    return out;
}

TEST(config_debug_switches_accept_only_zero_and_one) {
    struct Key {
        const wchar_t* section;
        const wchar_t* key;
        bool def;
    };

    // The last two are no real keys. They show that a default of on doesn't hide a bad value.
    const Key keys[] = {{L"debug", L"veh_log", false},
                        {L"debug", L"spin_probe", false},
                        {L"debug", L"publish_trace", false},
                        {L"debug", L"example_on", true},
                        {L"window", L"example_on", true}};
    const char* const bad[] = {"2", "-1", "7", "yes", "on", "1x", "", "99999999999"};

    for (const Key& k : keys) {
        const std::wstring none = rsxrtest::TempIni(L"switch_none", "[x]\r\nother=1\r\n");

        CHECK_EQ(RsxrConfig_ReadSwitch(k.section, k.key, k.def, none.c_str()), k.def);
        DeleteFileW(none.c_str());

        for (int want = 0; want <= 1; ++want) {
            std::string body = std::string("[") + (k.section == std::wstring(L"debug") ? "debug" : "window") + "]\r\n";

            body += Narrow(k.key) + "=" + char('0' + want) + "\r\n";
            const std::wstring p = rsxrtest::TempIni(L"switch_valid", body.c_str());

            CHECK_EQ(RsxrConfig_ReadSwitch(k.section, k.key, k.def, p.c_str()), want == 1);
            DeleteFileW(p.c_str());
        }

        for (const char* value : bad) {
            std::string body = std::string("[") + (k.section == std::wstring(L"debug") ? "debug" : "window") + "]\r\n";

            body += Narrow(k.key) + "=" + value + "\r\n";
            const std::wstring p = rsxrtest::TempIni(L"switch_bad", body.c_str());

            CHECK(
                !RsxrConfig_ReadSwitch(k.section, k.key, k.def, p.c_str()));  // fails closed, even for a default of on
            DeleteFileW(p.c_str());
        }
    }
}

TEST(config_log_redact_stays_on_for_an_invalid_value) {
    for (const char* value : {"2", "-1", "no", "", "1x"}) {
        const std::wstring p =
            rsxrtest::TempIni(L"redact_bad", (std::string("[debug]\r\nlog_redact=") + value + "\r\n").c_str());
        bool invalid = false;

        CHECK(RsxrConfig_ReadLogRedact(p.c_str(), &invalid));
        CHECK(invalid);
        DeleteFileW(p.c_str());
    }

    const std::wstring off = rsxrtest::TempIni(L"redact_off", "[debug]\r\nlog_redact=0\r\n");
    bool invalid = true;

    CHECK(!RsxrConfig_ReadLogRedact(off.c_str(), &invalid));
    CHECK(!invalid);
    DeleteFileW(off.c_str());
    CHECK(RsxrConfig_ReadLogRedact(LR"(Z:\does\not\exist\rsxr.ini)", &invalid));
    CHECK(!invalid);
}

TEST(config_plain_delay_is_zero_to_the_cap) {
    struct Case {
        const char* value;
        int want;
    };

    const Case cases[] = {{"0", 0},     {"250", 250}, {"30000", kRsxrPlainDelayMaxMs},
                          {"30001", 0}, {"-5", 0},    {"abc", 0},
                          {"3e3", 0},   {"", 0}};

    for (const Case& c : cases) {
        const std::wstring p =
            rsxrtest::TempIni(L"plain_delay", (std::string("[debug]\r\nplain_delay_ms=") + c.value + "\r\n").c_str());

        CHECK_EQ(RsxrConfig_ReadInt(L"debug", L"plain_delay_ms", 0, p.c_str(), kRsxrPlainDelayMaxMs), c.want);
        DeleteFileW(p.c_str());
    }
}

namespace {
std::vector<std::string> g_lines;

void KeepLine(const char* msg) {
    g_lines.emplace_back(msg);
}
}  // namespace

// The shipped read of [debug] plain_delay_ms. A delay that is accepted is logged before the wait.
TEST(config_plain_delay_is_read_by_the_plain_archive_start) {
    rsxrtest::Restore restoreProvider(g_rsxr_plain_psarc);

    struct Case {
        const char* line;
        const char* logged;  // nullptr when nothing is delayed
    };

    const Case cases[] = {
        {"", nullptr}, {"plain_delay_ms=30001\r\n", nullptr}, {"plain_delay_ms=20\r\n", "plain_delay_ms=20 "}};

    for (const Case& c : cases) {
        const std::wstring p =
            rsxrtest::TempIni(L"plain_start", (std::string("[psarc]\r\nplain=0\r\n[debug]\r\n") + c.line).c_str());
        bool delayed = false;

        RsxrSet_InitFromIni(p.c_str());
        g_lines.clear();
        RsxrLog_SetSink(KeepLine);
        RsxrPlain_StartFromIni(kRsxrPlainHost, p.c_str(), nullptr, 0, 0, 0);
        RsxrLog_SetSink(nullptr);

        for (const std::string& line : g_lines) {
            const bool delay = line.find("plain PSARC starts late") != std::string::npos;

            delayed = delayed || delay;
            CHECK(!delay || (c.logged && line.find(c.logged) != std::string::npos));
        }

        CHECK_EQ(delayed, c.logged != nullptr);
        CHECK_EQ(g_rsxr_plain_psarc, uintptr_t(RsxrPlainProvider::Off));
        DeleteFileW(p.c_str());
    }

    RsxrSet_ResetForTests();
}

TEST(config_publish_trace_reads_zero_and_one_only) {
    const uintptr_t saved = g_rsxr_publish_trace;

    for (const char* value : {"1", "0", "2", "on"}) {
        const std::wstring p =
            rsxrtest::TempIni(L"publish_trace", (std::string("[debug]\r\npublish_trace=") + value + "\r\n").c_str());

        RsxrPublish_ReadIni(p.c_str());
        CHECK_EQ(g_rsxr_publish_trace != 0, std::string(value) == "1");
        DeleteFileW(p.c_str());
    }

    g_rsxr_publish_trace = saved;
}
