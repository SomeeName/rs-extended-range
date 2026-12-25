#include "platform/log.h"
#include "test.h"
#include <windows.h>
#include <cstring>
#include <string>

TEST(log_line_has_seconds_millis_and_newline) {
    CHECK_EQ(RsxrLog_Format(12345, "hi"), std::string("[     12.345] hi\n"));
    CHECK_EQ(RsxrLog_Format(0, "x"), std::string("[      0.000] x\n"));
}

TEST(log_previous_path_inserts_previous_before_the_extension) {
    CHECK(RsxrLog_PreviousPath(L"C:\\Games\\rsxr.log") == std::wstring(L"C:\\Games\\rsxr.previous.log"));
    CHECK(RsxrLog_PreviousPath(L"C:\\Games.v2\\rsxr") == std::wstring(L"C:\\Games.v2\\rsxr.previous"));
    CHECK(RsxrLog_PreviousPath(L"rsxr.log") == std::wstring(L"rsxr.previous.log"));
}

TEST(log_before_open_is_a_noop) {
    // Without RsxrLog_Open there is no file, but the line still reaches the tail for the overlay intact.
    char tail[1][240] = {};
    unsigned got = 0;
    const unsigned long before = RsxrLog_Tail(tail, 1, &got);

    RsxrLog("nothing happens %d", 1);  // must not crash without RsxrLog_Open
    CHECK_EQ(RsxrLog_Tail(tail, 1, &got), before + 1);
    CHECK_EQ(got, 1u);
    CHECK(std::strstr(tail[0], "] nothing happens 1\n") != nullptr);
}

namespace {
std::string g_sent;

// The line RsxrLog writes for a wide text.
std::string Logged(const char* fmt, const wchar_t* text) {
    RsxrLog_SetSink([](const char* msg) { g_sent = msg; });
    RsxrLog(fmt, text, 7);
    RsxrLog_SetSink(nullptr);

    return g_sent;
}
}  // namespace

TEST(log_writes_wide_text_as_utf8) {
    CHECK_EQ(Logged("dll %ls, %d", L"D:\\Games\\rsxr.log"), std::string("dll D:\\Games\\rsxr.log, 7"));
    // Accented Latin, Cyrillic, Japanese and an emoji (two UTF-16 units).
    CHECK_EQ(Logged("dll %ls, %d", L"D:\\J\u00F6rg"), std::string("dll D:\\J\xC3\xB6rg, 7"));
    CHECK_EQ(Logged("dll %ls, %d", L"D:\\\u0418\u0432"), std::string("dll D:\\\xD0\x98\xD0\xB2, 7"));
    CHECK_EQ(Logged("dll %ls, %d", L"D:\\\u66F2"), std::string("dll D:\\\xE6\x9B\xB2, 7"));
    CHECK_EQ(Logged("dll %ls, %d", L"D:\\\U0001F3B8"), std::string("dll D:\\\xF0\x9F\x8E\xB8, 7"));
}

TEST(log_never_loses_a_whole_line) {
    const wchar_t half[] = {L'x', wchar_t(0xD83C), L'y', 0};  // half of an emoji can't be written
    const std::string line = Logged("dll %ls, %d", half);

    CHECK(line.find("dll ") != std::string::npos);

    // A cut line never ends in the middle of a character.
    const std::wstring longText(1200, L'\u0418');
    const std::string cut = Logged("%ls %d", longText.c_str());

    CHECK_EQ(cut.size(), size_t(1022));
    CHECK_EQ(cut.substr(1020), std::string("\xD0\x98"));
    CHECK_EQ(Logged("a%ls %d", longText.c_str()).size(), size_t(1023));
    CHECK_EQ(Logged("%.0ls%d", L""), std::string("7"));
}

TEST(redact_hides_a_name_written_from_wide_text) {
    RsxrLogRedactor r;

    r.profiles = {RsxrLog_Utf8(L"C:\\Users\\\u0418\u0432\u0430\u043D")};
    CHECK_EQ(RsxrLog_Redact(Logged("ini %ls, %d", L"C:\\Users\\\u0418\u0432\u0430\u043D\\rsxr.ini"), r),
             std::string("ini %USERPROFILE%\\rsxr.ini, 7"));
}

namespace {
RsxrLogRedactor Me(const char* user = "Lukas") {
    RsxrLogRedactor r;

    r.profiles = {"C:\\Users\\Lukas"};
    r.users = {user};
    r.computers = {"DESKTOP-4F2K"};

    return r;
}
}  // namespace

TEST(redact_profile_prefix_becomes_a_variable) {
    CHECK_EQ(RsxrLog_Redact("config C:\\Users\\Lukas\\Games\\rsxr.ini: found", Me()),
             std::string("config %USERPROFILE%\\Games\\rsxr.ini: found"));
    CHECK_EQ(RsxrLog_Redact("at C:/Users/Lukas/x", Me()), std::string("at %USERPROFILE%/x"));
    CHECK_EQ(RsxrLog_Redact("C:\\Users\\Lukas", Me()), std::string("%USERPROFILE%"));
}

TEST(redact_ignores_case) {
    CHECK_EQ(RsxrLog_Redact("c:\\USERS\\lukas\\a and D:\\LUKAS\\b and \\\\desktop-4f2k\\s", Me()),
             std::string("%USERPROFILE%\\a and D:\\<user>\\b and \\\\<pc>\\s"));
}

TEST(redact_name_and_pc_as_path_segments) {
    CHECK_EQ(RsxrLog_Redact("D:\\backup\\Lukas\\rs.log", Me()), std::string("D:\\backup\\<user>\\rs.log"));
    CHECK_EQ(RsxrLog_Redact("\\\\DESKTOP-4F2K\\share", Me()), std::string("\\\\<pc>\\share"));
    RsxrLogRedactor pc;

    pc.computers = {"DESKTOP-1"};
    CHECK_EQ(RsxrLog_Redact("\\\\DESKTOP-1\\s", pc), std::string("\\\\<pc>\\s"));
    CHECK_EQ(RsxrLog_Redact("d:/games/Lukas/rs", Me()), std::string("d:/games/<user>/rs"));
    CHECK_EQ(RsxrLog_Redact("dir=D:\\Lukas and '\\Lukas' \\Lukas: \\Lukas", Me()),
             std::string("dir=D:\\<user> and '\\<user>' \\<user>: \\<user>"));
}

TEST(redact_profile_path_does_not_swallow_a_longer_folder) {
    CHECK_EQ(RsxrLog_Redact("C:\\Users\\Lukas2\\x", Me()), std::string("C:\\Users\\Lukas2\\x"));
}

TEST(redact_replacements_are_not_matched_again) {
    CHECK_EQ(RsxrLog_Redact("C:\\Users\\Lukas\\a", Me("USER")), std::string("%USERPROFILE%\\a"));
    CHECK_EQ(RsxrLog_Redact("C:\\Users\\Lukas\\a", Me("pro")), std::string("%USERPROFILE%\\a"));
}

TEST(redact_name_outside_a_path_segment_is_log_text) {
    const RsxrLogRedactor r = Me("Max");

    CHECK_EQ(RsxrLog_Redact("max 7 strings", r), std::string("max 7 strings"));
    CHECK_EQ(RsxrLog_Redact("kTailedMax maximum \\maximum\\x a.max Lukasz DESKTOP-4F2K", r),
             std::string("kTailedMax maximum \\maximum\\x a.max Lukasz DESKTOP-4F2K"));
    CHECK_EQ(RsxrLog_Redact("C:\\Users\\Max\\x", r), std::string("C:\\Users\\<user>\\x"));
    CHECK_EQ(RsxrLog_Redact("d:/games/max/rs", r), std::string("d:/games/<user>/rs"));
}

TEST(redact_short_name_is_a_path_segment_like_any_other) {
    const RsxrLogRedactor r = Me("al");

    CHECK_EQ(RsxrLog_Redact("final alpha a.al al", r), std::string("final alpha a.al al"));
    CHECK_EQ(RsxrLog_Redact("D:\\al\\x and D:\\al", r), std::string("D:\\<user>\\x and D:\\<user>"));
    CHECK_EQ(RsxrLog_Redact("D:\\alpha\\x \\final", r), std::string("D:\\alpha\\x \\final"));
    CHECK_EQ(RsxrLog_Redact("\"D:\\al\"", r), std::string("\"D:\\<user>\""));
}

TEST(redact_empty_names_and_empty_redactor_change_nothing) {
    const std::string line = "C:\\Users\\Lukas\\x DESKTOP-4F2K";
    const RsxrLogRedactor none;
    RsxrLogRedactor blanks;

    blanks.profiles = {""};
    blanks.users = {""};
    blanks.computers = {""};

    CHECK_EQ(RsxrLog_Redact(line, none), line);
    CHECK_EQ(RsxrLog_Redact(line, blanks), line);
    CHECK_EQ(RsxrLog_Redact("", Me()), std::string());
}

TEST(redact_current_identity_hides_the_real_profile) {
    char profile[MAX_PATH] = {};

    if (GetEnvironmentVariableA("USERPROFILE", profile, sizeof profile) && profile[0]) {
        const std::string line = std::string("path ") + profile + "\\rsxr.ini";
        const std::string out = RsxrLog_Redact(line, RsxrLog_CurrentIdentity());

        CHECK(out.find(profile) == std::string::npos);
        CHECK(out.find("rsxr.ini") != std::string::npos);
    }
}
