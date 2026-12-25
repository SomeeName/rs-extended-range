#include "overlay/hotkey.h"
#include "overlay/overlaycmd.h"
#include "test.h"
#include <windows.h>
#include <algorithm>
#include <cstdio>
#include <iterator>
#include <string>
#include <vector>

namespace {
RsxrRsmodsKeys Rsmods2(const char* menuKey, bool menuOn) {
    RsxrRsmodsKeys keys;

    keys.binds = {{"ToggleLoftKey", "T"}, {"RainbowStringsKey", "V"}, {"ReloadSettingsKey", ""}};
    if (menuKey) {
        keys.binds.emplace_back("ToggleSettingsMenuKey", menuKey);
    }

    keys.menuOn = menuOn;

    return keys;
}

// A game folder with an RSMods of the given major version. The proxy is a copy of the test exe, whose version
// resource names RSMods. It is never run.
class RsmodsFolder {
public:
    explicit RsmodsFolder(uint16_t major) {
        wchar_t tmp[MAX_PATH] = {}, exe[MAX_PATH] = {};

        GetTempPathW(MAX_PATH, tmp);
        dir_ = std::wstring(tmp) + L"rsxr_test_hotkey_" + std::to_wstring(GetCurrentProcessId());
        CreateDirectoryW(dir_.c_str(), nullptr);
        dir_ += L'\\';
        GetModuleFileNameW(nullptr, exe, MAX_PATH);
        ok_ = CopyVersioned(exe, major);
    }

    ~RsmodsFolder() {
        DeleteFileW(Ini().c_str());
        DeleteFileW(Proxy().c_str());
        RemoveDirectoryW(dir_.c_str());
    }

    bool Ok() const { return ok_; }

    void Set(const wchar_t* section, const wchar_t* key, const wchar_t* value) {
        WritePrivateProfileStringW(section, key, value, Ini().c_str());
    }

    RsxrRsmodsKeys Read() const { return RsxrHotkey_ReadRsmods(dir_); }

private:
    std::wstring Ini() const { return dir_ + L"RSMods.ini"; }

    std::wstring Proxy() const { return dir_ + L"xinput1_3.dll"; }

    bool CopyVersioned(const wchar_t* exe, uint16_t major) {
        FILE* f = nullptr;

        if (_wfopen_s(&f, exe, L"rb") || !f) {
            return false;
        }

        std::vector<uint8_t> bytes(1 << 20);
        size_t size = 0;

        while (const size_t n = std::fread(bytes.data() + size, 1, bytes.size() - size, f)) {
            size += n;
            bytes.resize(size + (1 << 20));
        }

        std::fclose(f);
        bytes.resize(size);
        // VS_FIXEDFILEINFO of rsmods_fixture.rc: signature, structure version, then file version 0.0.0.1.
        const uint8_t fixed[] = {0xBD, 0x04, 0xEF, 0xFE, 0, 0, 1, 0, 0, 0, 0, 0, 1, 0, 0, 0};
        const auto at = std::search(bytes.begin(), bytes.end(), std::begin(fixed), std::end(fixed));

        if (at == bytes.end()) {
            return false;
        }

        at[10] = uint8_t(major);

        FILE* copy = nullptr;

        if (_wfopen_s(&copy, Proxy().c_str(), L"wb")) {
            return false;
        }
        if (!copy) {
            return false;
        }

        const bool ok = std::fwrite(bytes.data(), 1, size, copy) == size;

        std::fclose(copy);

        return ok;
    }

    std::wstring dir_;
    bool ok_ = false;
};
}  // namespace

TEST(hotkey_parses_rsmods_names) {
    CHECK_EQ(Rsxr_ParseHotkey("VK_F9"), VK_F9);
    CHECK_EQ(Rsxr_ParseHotkey("vk_f24"), VK_F24);
    CHECK_EQ(Rsxr_ParseHotkey("VK_OEM_PLUS"), VK_OEM_PLUS);
    CHECK_EQ(Rsxr_ParseHotkey("VK_OEM_COMMA"), VK_OEM_COMMA);
    CHECK_EQ(Rsxr_ParseHotkey("VK_OEM_102"), VK_OEM_102);
    CHECK_EQ(Rsxr_ParseHotkey("OEM_7"), VK_OEM_7);
    CHECK_EQ(Rsxr_ParseHotkey("VK_NEXT"), VK_NEXT);
    CHECK_EQ(Rsxr_ParseHotkey("VK_"), 0);
    CHECK_EQ(Rsxr_ParseHotkey("VK_NOPE"), 0);
}

TEST(hotkey_rsmods2_menu_key_moves_the_overlay) {
    const RsxrHotkeyPick pick = RsxrHotkey_Pick(VK_F9, Rsmods2("VK_F9", true));

    CHECK_EQ(pick.vk, VK_F6);
    CHECK(pick.conflict == "ToggleSettingsMenu");
}

TEST(hotkey_rsmods2_default_menu_key_when_missing) {
    CHECK_EQ(RsxrHotkey_Pick(VK_F9, Rsmods2(nullptr, true)).vk, VK_F6);
}

TEST(hotkey_menu_off_or_rsmods1_keeps_f9) {
    const RsxrHotkeyPick off = RsxrHotkey_Pick(VK_F9, Rsmods2("VK_F9", false));

    CHECK_EQ(off.vk, VK_F9);
    CHECK(off.conflict.empty());
    CHECK_EQ(RsxrHotkey_Pick(VK_F9, Rsmods2(nullptr, false)).vk, VK_F9);
    CHECK_EQ(RsxrHotkey_Pick(VK_F9, RsxrRsmodsKeys{}).vk, VK_F9);
}

TEST(hotkey_other_bindings_and_taken_fallbacks) {
    RsxrRsmodsKeys keys = Rsmods2("VK_F2", true);

    CHECK_EQ(RsxrHotkey_Pick(VK_F9, keys).vk, VK_F9);  // RSMods' window moved away from F9
    keys.binds.emplace_back("RRSpeedKey", "vk_f6");
    keys.binds.emplace_back("MasterVolumeKey", "VK_F7");
    const RsxrHotkeyPick pick = RsxrHotkey_Pick(int('T'), keys);

    CHECK_EQ(pick.vk, VK_F8);
    CHECK(pick.conflict == "ToggleLoft");
    keys.binds.emplace_back("RewindKey", "VK_F8");
    keys.binds.emplace_back("LoopStartKey", "VK_F11");
    CHECK_EQ(RsxrHotkey_Pick(int('T'), keys).vk, int('T'));  // every fallback taken, so unchanged
}

TEST(hotkey_switch_and_names) {
    CHECK(RsxrHotkey_IsOn(" On "));
    CHECK(!RsxrHotkey_IsOn("off"));
    CHECK(!RsxrHotkey_IsOn(""));
    char buf[16];

    CHECK(std::string(RsxrHotkey_Name(VK_F11, buf, sizeof buf)) == "F11");
    CHECK(std::string(RsxrHotkey_Name('K', buf, sizeof buf)) == "K");
    CHECK(std::string(RsxrHotkey_Name(VK_MULTIPLY, buf, sizeof buf)) == "VK 6A");  // only settable by its code
}

TEST(hotkey_named_keys_are_shown_by_a_name_the_setting_takes) {
    for (const char* name : {"INSERT", "DELETE", "HOME", "END", "PGUP", "PGDN", "PAUSE", "SCROLL", "NUMLOCK", "OEM_1",
                             "OEM_3", "OEM_102", "OEM_PLUS", "OEM_PERIOD"}) {
        char buf[16];

        CHECK_EQ(std::string(RsxrHotkey_Name(Rsxr_ParseHotkey(name), buf, sizeof buf)), std::string(name));
    }
}

TEST(hotkey_rsmods2_without_the_switch_has_its_menu_on) {
    RsmodsFolder game(2);

    CHECK(game.Ok());
    CHECK_EQ(RsxrHotkey_Pick(VK_F9, game.Read()).vk, VK_F6);  // no RSMods.ini yet
    game.Set(L"Keybinds", L"ToggleLoftKey", L"T");
    CHECK_EQ(RsxrHotkey_Pick(VK_F9, game.Read()).vk, VK_F6);  // an ini from 1.x
    game.Set(L"Toggle Switches", L"SettingsMenuEnabled", L"on");
    CHECK_EQ(RsxrHotkey_Pick(VK_F9, game.Read()).vk, VK_F6);
    game.Set(L"Toggle Switches", L"SettingsMenuEnabled", L"off");
    CHECK_EQ(RsxrHotkey_Pick(VK_F9, game.Read()).vk, VK_F9);
}

TEST(hotkey_rsmods1_keeps_f9_and_its_bindings_are_read) {
    RsmodsFolder game(1);

    CHECK(game.Ok());
    CHECK(!game.Read().menuOn && game.Read().binds.empty());
    CHECK_EQ(RsxrHotkey_Pick(VK_F9, game.Read()).vk, VK_F9);
    game.Set(L"Keybinds", L"ToggleLoftKey", L"VK_F9");
    game.Set(L"Audio Keybindings", L"MasterVolumeKey", L"VK_F6");
    game.Set(L"Other", L"SomeKey", L"VK_F7");
    const RsxrHotkeyPick pick = RsxrHotkey_Pick(VK_F9, game.Read());

    CHECK(pick.conflict == "ToggleLoft");
    CHECK_EQ(pick.vk, VK_F7);  // F6 is taken by the volume key, and [Other] holds no bindings
}

TEST(hotkey_without_rsmods_has_no_bindings) {
    wchar_t tmp[MAX_PATH] = {};

    GetTempPathW(MAX_PATH, tmp);
    CHECK(!RsxrHotkey_ReadRsmods(tmp).menuOn && RsxrHotkey_ReadRsmods(tmp).binds.empty());
    CHECK(RsxrHotkey_ReadRsmods(L"").binds.empty());
}
