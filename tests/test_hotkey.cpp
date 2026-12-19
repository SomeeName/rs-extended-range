#include "overlay/hotkey.h"
#include "overlay/overlaycmd.h"
#include "test.h"
#include <windows.h>
#include <string>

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
    CHECK_EQ(RsxrHotkey_Pick(int('T'), keys).vk, int('T'));  // every fallback taken: unchanged
}

TEST(hotkey_switch_and_names) {
    CHECK(RsxrHotkey_IsOn(" On "));
    CHECK(!RsxrHotkey_IsOn("off"));
    CHECK(!RsxrHotkey_IsOn(""));
    char buf[16];

    CHECK(std::string(RsxrHotkey_Name(VK_F11, buf, sizeof buf)) == "F11");
    CHECK(std::string(RsxrHotkey_Name('K', buf, sizeof buf)) == "K");
    CHECK(std::string(RsxrHotkey_Name(VK_OEM_3, buf, sizeof buf)) == "VK C0");
}
