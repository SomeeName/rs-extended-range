#pragma once
// The overlay hotkey next to RSMods' key bindings. RSMods 2.0 opens its in-game settings window with
// [Keybinds] ToggleSettingsMenuKey (default VK_F9, used while [Toggle Switches] SettingsMenuEnabled is on), the same
// key as the overlay's default. Pure logic: overlay.cpp reads RSMods.ini, this picks the key.
#include <cstddef>
#include <string>
#include <utility>
#include <vector>

// What RSMods.ini binds: every Name=Value of [Keybinds] and [Audio Keybindings], and the settings window switch.
struct RsxrRsmodsKeys {
    std::vector<std::pair<std::string, std::string>> binds;
    bool menuOn = false;  // [Toggle Switches] SettingsMenuEnabled is "on" (RSMods 1.x has no such switch)
};

struct RsxrHotkeyPick {
    int vk = 0;            // the key the overlay uses this session
    std::string conflict;  // the RSMods binding that holds the wanted key, without "Key" ("" = none)
};

// The keys tried in order when RSMods holds the wanted one. F10 opens the window menu, F12 is Steam's screenshot key.
inline constexpr int kRsxrHotkeyFallbacks[] = {0x75 /* F6 */, 0x76 /* F7 */, 0x77 /* F8 */, 0x7A /* F11 */};

// A [Toggle Switches] value: true for "on" (any case, surrounding blanks ignored).
bool RsxrHotkey_IsOn(const std::string& value);
// The virtual keys RSMods acts on, with their binding names. The settings window key counts only while its switch is
// on; a missing key with the switch on is RSMods' default, VK_F9.
std::vector<std::pair<std::string, int>> RsxrHotkey_RsmodsBound(const RsxrRsmodsKeys& keys);
// wanted, unless an RSMods binding holds it: then the first fallback no binding holds. All taken: wanted.
RsxrHotkeyPick RsxrHotkey_Pick(int wanted, const RsxrRsmodsKeys& keys);
// "F9", "K", "7", else "VK 2D".
const char* RsxrHotkey_Name(int vk, char* buf, size_t n);
