#include "features/colours/colours.h"
#include "features/colours/state.h"
#include "platform/settings.h"
#include "platform/uilayout.h"
#include "test.h"
#include "testutil.h"
#include <windows.h>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <string>

namespace {
std::wstring TempIni(const char* content) {
    wchar_t dir[MAX_PATH] = {}, path[MAX_PATH] = {};

    GetTempPathW(MAX_PATH, dir);
    GetTempFileNameW(dir, L"r7c", 0, path);
    FILE* f = nullptr;

    _wfopen_s(&f, path, L"wb");

    if (f) {
        std::fputs(content, f);
        std::fclose(f);
    }

    return path;
}

std::wstring SystemDir() {
    wchar_t dir[MAX_PATH] = {};

    CHECK(GetSystemDirectoryW(dir, MAX_PATH) != 0);

    return std::wstring(dir) + L"\\";
}

// Copies a system DLL to `to` with one export renamed to Audio Bridge's.
void CopyWithBridgeExport(const std::wstring& to) {
    constexpr char kOld[] = "GetFileVersionInfoByHandle", kNew[] = "RSMods_BridgeDriverLog";
    std::ifstream in(std::filesystem::path(SystemDir() + L"version.dll"), std::ios::binary);
    std::string bytes(std::istreambuf_iterator<char>(in), {});
    const size_t at = bytes.find(std::string(kOld, sizeof kOld));

    CHECK(at != std::string::npos);
    if (at != std::string::npos) {
        bytes.replace(at, sizeof kNew, kNew, sizeof kNew);
    }

    std::ofstream(std::filesystem::path(to), std::ios::binary).write(bytes.data(), std::streamsize(bytes.size()));
}
}  // namespace

TEST(rsmods_colour_requires_loaded_mod_enabled_er_and_opt_in) {
    const auto p = TempIni("[Toggle Switches]\r\nExtendedRange=on\r\nCustomStringColors=0\r\n");
    const auto absent = rsxrrsmods::Read(p.c_str(), false);
    const auto present = rsxrrsmods::Read(p.c_str(), true);

    CHECK(!absent.valid);
    CHECK(present.valid);
    CHECK_EQ(present.rgb, 0x00C68Eu);
    uint32_t rgb[2] = {0x112233u, 0x445566u};

    rsxrrsmods::Resolve(present, false, rgb);
    CHECK_EQ(rgb[0], 0x112233u);
    CHECK_EQ(rgb[1], 0x445566u);
    rsxrrsmods::Resolve(present, true, rgb);
    CHECK_EQ(rgb[0], 0x00C68Eu);
    CHECK_EQ(rgb[1], 0x00C68Eu);
    DeleteFileW(p.c_str());
}

TEST(rsmods_colour_reads_custom_low_b_for_both_profile_modes) {
    const auto p = TempIni("[Toggle Switches]\r\nExtendedRange=on\r\nCustomStringColors=2\r\n[String "
                           "Colors]\r\nstring0=ABCDEF\r\nstring0_CB=1234AB\r\n");
    const auto policy = rsxrrsmods::Read(p.c_str(), true);

    CHECK(policy.valid);
    uint32_t rgb[2] = {0xC8C8C8u, 0xC8C8C8u};

    rsxrrsmods::Resolve(policy, true, rgb);
    CHECK_EQ(rgb[0], 0x1234ABu);
    CHECK_EQ(rgb[1], 0x1234ABu);
    DeleteFileW(p.c_str());
}

// RSMods' app only saves the colors a player changed. RSMods itself uses its default red for a missing one.
TEST(rsmods_colour_missing_custom_value_uses_the_rsmods_default) {
    const char* cases[] = {"[Toggle Switches]\r\nExtendedRange=on\r\nCustomStringColors=2\r\n",
                           "[Toggle Switches]\r\nExtendedRange=on\r\nCustomStringColors=2\r\n[String "
                           "Colors]\r\nstring1_CB=123456\r\n"};

    for (const auto content : cases) {
        const auto p = TempIni(content);
        const auto policy = rsxrrsmods::Read(p.c_str(), true);

        CHECK(policy.valid);
        CHECK_EQ(policy.rgb, 0xC12A2Au);
        DeleteFileW(p.c_str());
    }
}

TEST(rsmods_colour_invalid_or_disabled_configuration_preserves_own_palette) {
    const char* cases[] = {"", "[Toggle Switches]\r\nExtendedRange=off\r\n",
                           "[Toggle Switches]\r\nExtendedRange=on\r\nCustomStringColors=3\r\n",
                           "[Toggle Switches]\r\nExtendedRange=on\r\nCustomStringColors=garbage\r\n",
                           "[Toggle Switches]\r\nExtendedRange=on\r\nCustomStringColors=2\r\n[String "
                           "Colors]\r\nstring0_CB=123456junk\r\n"};

    for (const auto content : cases) {
        const auto p = TempIni(content);
        const auto policy = rsxrrsmods::Read(p.c_str(), true);

        CHECK(!policy.valid);
        uint32_t rgb[2] = {0x112233u, 0x445566u};

        rsxrrsmods::Resolve(policy, true, rgb);
        CHECK_EQ(rgb[0], 0x112233u);
        CHECK_EQ(rgb[1], 0x445566u);
        DeleteFileW(p.c_str());
    }

    CHECK(!rsxrrsmods::Read(L"Z:\\missing\\RSMods.ini", true).valid);
}

TEST(rsmods_colour_standard_alternative_uses_same_low_b) {
    const auto p = TempIni(
        "[Toggle Switches]\r\nExtendedRange=on\r\nCustomStringColors=1\r\n[String Colors]\r\nstring0_CB=123456\r\n");
    const auto policy = rsxrrsmods::Read(p.c_str(), true);

    CHECK(policy.valid);
    CHECK_EQ(policy.rgb, 0x00C68Eu);
    DeleteFileW(p.c_str());
}

TEST(rsmods_colour_truncated_custom_value_is_invalid) {
    const std::string content =
        "[Toggle Switches]\r\nExtendedRange=on\r\nCustomStringColors=2\r\n[String Colors]\r\nstring0_CB=123456" +
        std::string(300, ' ') + "junk\r\n";
    const auto p = TempIni(content.c_str());

    CHECK(!rsxrrsmods::Read(p.c_str(), true).valid);
    DeleteFileW(p.c_str());
}

TEST(rsmods_colour_detects_installed_proxy_before_it_is_loaded) {
    // Name the directory by process id. A freed GetTempFileName name can go to a concurrent test process first.
    wchar_t tmp[MAX_PATH] = {};

    GetTempPathW(MAX_PATH, tmp);
    const auto dir = std::wstring(tmp) + L"rsxr_test_rsmods_" + std::to_wstring(GetCurrentProcessId());

    RemoveDirectoryW(dir.c_str());
    CHECK(CreateDirectoryW(dir.c_str(), nullptr));
    const auto proxy = dir + L"\\xinput1_3.dll";
    const auto ini = dir + L"\\RSMods.ini";
    wchar_t exe[MAX_PATH] = {};

    CHECK(GetModuleFileNameW(nullptr, exe, MAX_PATH) != 0);
    // The test exe has a synthetic RSMods version resource. Detection must read the copy without loading code.
    CHECK(CopyFileW(exe, proxy.c_str(), TRUE));
    CHECK(WritePrivateProfileStringW(L"Toggle Switches", L"ExtendedRange", L"on", ini.c_str()));
    CHECK(WritePrivateProfileStringW(L"Toggle Switches", L"CustomStringColors", L"2", ini.c_str()));
    CHECK(WritePrivateProfileStringW(L"String Colors", L"string0_CB", L"00c68e", ini.c_str()));
    CHECK(GetModuleHandleW(proxy.c_str()) == nullptr);
    const auto found = rsxrrsmods::ReadInstalled(dir + L"\\");

    CHECK(found.present && found.customGlow);
    CHECK(found.string.valid && !found.note.valid);
    CHECK_EQ(found.string.rgb, 0x00C68Eu);
    CHECK(GetModuleHandleW(proxy.c_str()) == nullptr);
    // A second read works too, and no data-file handle pins the proxy on disk.
    CHECK(rsxrrsmods::ReadInstalled(dir + L"\\").string.valid);
    CHECK(DeleteFileW(proxy.c_str()));
    // The settings alone count for nothing, and neither does another DLL with the proxy's name.
    CHECK(!rsxrrsmods::ReadInstalled(dir + L"\\").present);
    CHECK(CopyFileW((SystemDir() + L"kernel32.dll").c_str(), proxy.c_str(), TRUE));
    const auto other = rsxrrsmods::ReadInstalled(dir + L"\\");

    CHECK(!other.present && !other.customGlow && !other.string.valid && !other.note.valid);
    CHECK(DeleteFileW(proxy.c_str()));
    // Audio Bridge has no RSMods version resource. Its export identifies it.
    CopyWithBridgeExport(proxy);
    CHECK(rsxrrsmods::ReadInstalled(dir + L"\\").string.valid);
    CHECK(DeleteFileW(proxy.c_str()));
    CHECK(DeleteFileW(ini.c_str()));
    CHECK(RemoveDirectoryW(dir.c_str()));
}

TEST(rsmods_colour_proxy_rejects_missing_or_unidentified_files) {
    CHECK(!rsxrrsmods::Identify(nullptr));
    CHECK(!rsxrrsmods::Identify(L""));
    CHECK(!rsxrrsmods::Identify(L"Z:\\missing\\xinput1_3.dll"));
    CHECK(!rsxrrsmods::ReadInstalled(L"").present);
    const auto file = TempIni("RSMods");  // text with the marker is not a PE proxy

    CHECK(!rsxrrsmods::Identify(file.c_str()));
    CHECK(DeleteFileW(file.c_str()));
    // A system DLL has neither RSMods' version resource nor Audio Bridge's export.
    CHECK(!rsxrrsmods::Identify((SystemDir() + L"kernel32.dll").c_str()));
}

// RSMods 2.0 "Separate Note Colors".
TEST(rsmods_note_mode_parses_rsmods2_keys_and_defaults_to_same_as_strings) {
    using rsxrrsmods::NoteMode;

    struct Case {
        const char* ini;
        NoteMode mode;
    };

    const Case cases[] = {
        {"[Toggle Switches]\r\nExtendedRange=on\r\n", NoteMode::SameAsStrings},  // RSMods 1.x has no keys
        {"[Toggle Switches]\r\nSeparateNoteColors=on\r\n[Mod Settings]\r\nSeparateNoteColorsMode=0\r\n",
         NoteMode::SameAsStrings},
        {"[Toggle Switches]\r\nSeparateNoteColors=on\r\n[Mod Settings]\r\nSeparateNoteColorsMode=1\r\n",
         NoteMode::Default},
        {"[Toggle Switches]\r\nSeparateNoteColors=On\r\n[Mod Settings]\r\nSeparateNoteColorsMode=2\r\n",
         NoteMode::Custom},
        {"[Toggle Switches]\r\nSeparateNoteColors=off\r\n[Mod Settings]\r\nSeparateNoteColorsMode=2\r\n",
         NoteMode::SameAsStrings},
        {"[Mod Settings]\r\nSeparateNoteColorsMode=2\r\n", NoteMode::SameAsStrings},
        {"[Toggle Switches]\r\nSeparateNoteColors=on\r\n[Mod Settings]\r\nSeparateNoteColorsMode=3\r\n",
         NoteMode::SameAsStrings},
        {"[Toggle Switches]\r\nSeparateNoteColors=on\r\n[Mod Settings]\r\nSeparateNoteColorsMode=2x\r\n",
         NoteMode::SameAsStrings},
    };

    for (const auto& c : cases) {
        const auto p = TempIni(c.ini);

        CHECK(rsxrrsmods::ReadNoteMode(p.c_str()) == c.mode);
        DeleteFileW(p.c_str());
    }

    CHECK(rsxrrsmods::ReadNoteMode(nullptr) == NoteMode::SameAsStrings);
    CHECK(rsxrrsmods::ReadNoteMode(L"Z:\\missing\\RSMods.ini") == NoteMode::SameAsStrings);
}

TEST(rsmods_note_colour_custom_mode_takes_note0_cb) {
    const auto p = TempIni("[Toggle Switches]\r\nExtendedRange=on\r\nCustomStringColors=2\r\nSeparateNoteColors=on\r\n"
                           "[Mod Settings]\r\nSeparateNoteColorsMode=2\r\n[String Colors]\r\nstring0_CB=1234AB\r\n"
                           "note0_N=ABCDEF\r\nnote0_CB=56789A\r\n");
    const auto string = rsxrrsmods::Read(p.c_str(), true);
    const auto note = rsxrrsmods::ReadNote(p.c_str(), true);

    CHECK(note.valid);
    CHECK_EQ(note.rgb, 0x56789Au);
    CHECK(!rsxrrsmods::ReadNote(p.c_str(), false).valid);
    // The string keeps string0_CB. Only the gems take the note color.
    uint32_t strings[2] = {0xC8C8C8u, 0xC8C8C8u}, gems[2] = {0xC8C8C8u, 0xC8C8C8u};

    rsxrrsmods::Resolve(string, true, strings);
    rsxrrsmods::Resolve(rsxrrsmods::Gem(string, note), true, gems);
    CHECK_EQ(strings[0], 0x1234ABu);
    CHECK_EQ(strings[1], 0x1234ABu);
    CHECK_EQ(gems[0], 0x56789Au);
    CHECK_EQ(gems[1], 0x56789Au);
    // [color] rsmods_extended_range=0 keeps our own colors for both.
    uint32_t own[2] = {0xC8C8C8u, 0x112233u};

    rsxrrsmods::Resolve(rsxrrsmods::Gem(string, note), false, own);
    CHECK_EQ(own[0], 0xC8C8C8u);
    CHECK_EQ(own[1], 0x112233u);
    DeleteFileW(p.c_str());
}

TEST(rsmods_note_colour_missing_key_uses_rsmods_default_invalid_falls_back) {
    const auto missing = TempIni("[Toggle Switches]\r\nExtendedRange=on\r\nSeparateNoteColors=on\r\n[Mod Settings]\r\n"
                                 "SeparateNoteColorsMode=2\r\n");
    const auto bad = TempIni("[Toggle Switches]\r\nExtendedRange=on\r\nSeparateNoteColors=on\r\n[Mod Settings]\r\n"
                             "SeparateNoteColorsMode=2\r\n[String Colors]\r\nnote0_CB=nothex\r\n");
    const auto m = rsxrrsmods::ReadNote(missing.c_str(), true);
    const auto string = rsxrrsmods::Read(bad.c_str(), true);  // missing CustomStringColors gives the ER default
    const auto b = rsxrrsmods::ReadNote(bad.c_str(), true);

    CHECK(m.valid);
    CHECK_EQ(m.rgb, rsxrrsmods::kNote0CbDefault);
    CHECK(!b.valid);
    CHECK(&rsxrrsmods::Gem(string, b) == &string);
    CHECK_EQ(rsxrrsmods::Gem(string, b).rgb, 0x00C68Eu);
    DeleteFileW(missing.c_str());
    DeleteFileW(bad.c_str());
}

TEST(rsmods_note_colour_other_modes_and_rsmods1_keep_the_string_colour) {
    const char* cases[] = {
        // RSMods 1.x has no note keys.
        "[Toggle Switches]\r\nExtendedRange=on\r\nCustomStringColors=2\r\n[String Colors]\r\nstring0_CB=1234AB\r\n",
        // Same as strings, the default.
        "[Toggle Switches]\r\nExtendedRange=on\r\nSeparateNoteColors=on\r\n[Mod "
        "Settings]\r\nSeparateNoteColorsMode=0\r\n"
        "[String Colors]\r\nnote0_CB=56789A\r\n",
        "[Toggle Switches]\r\nExtendedRange=on\r\nSeparateNoteColors=on\r\n[Mod "
        "Settings]\r\nSeparateNoteColorsMode=1\r\n"
        "[String Colors]\r\nnote0_CB=56789A\r\n",
        // Custom without the toggle, and Custom without Extended Range.
        "[Toggle Switches]\r\nExtendedRange=on\r\nSeparateNoteColors=off\r\n[Mod Settings]\r\n"
        "SeparateNoteColorsMode=2\r\n[String Colors]\r\nnote0_CB=56789A\r\n",
        "[Toggle Switches]\r\nExtendedRange=off\r\nSeparateNoteColors=on\r\n[Mod Settings]\r\n"
        "SeparateNoteColorsMode=2\r\n[String Colors]\r\nnote0_CB=56789A\r\n",
    };

    for (const char* ini : cases) {
        const auto p = TempIni(ini);
        const auto string = rsxrrsmods::Read(p.c_str(), true);
        const auto note = rsxrrsmods::ReadNote(p.c_str(), true);

        CHECK(!note.valid);
        CHECK(&rsxrrsmods::Gem(string, note) == &string);
        DeleteFileW(p.c_str());
    }
}

namespace {
const RsxrUiItem* ColourItem(const char* id) {
    for (int i = 0; i < kRsxrColourUi.count; ++i) {
        const RsxrUiItem& item = kRsxrColourUi.items[i];

        if (item.kind == RsxrUiKind::Setting && !std::strcmp(item.text, id)) {
            return &item;
        }
    }

    return nullptr;
}
}  // namespace

// F9 locks the 7th string colors only while RSMods' string color replaces them. RSMods' separate note color leaves them
// the string, the glow and the tuner (#710).
TEST(rsmods_string_colour_locks_the_seventh_string_colours_and_the_note_colour_does_not) {
    rsxrtest::Restore restoreRsmods(rsxrcolour::g_colour.rsmods);
    auto& rsmods = rsxrcolour::g_colour.rsmods;

    RsxrSet_ResetForTests();

    for (const char* id : {"color.string6_color", "color.string6_color_cb"}) {
        const RsxrUiItem* item = ColourItem(id);

        CHECK(item && item->locked);
        if (!item || !item->locked) {
            continue;
        }

        rsmods = {};
        CHECK(!item->locked());
        rsmods.note = {true, 0x112233};
        CHECK(!item->locked());
        rsmods.string = {true, 0x445566};
        CHECK(item->locked());
        CHECK(RsxrSet_SetText("color.rsmods_extended_range", "0") != RsxrSetResult::Invalid);
        CHECK(!item->locked());
        RsxrSet_ResetForTests();
    }
}
