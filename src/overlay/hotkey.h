#pragma once
// Picks the overlay hotkey so it does not clash with RSMods, whose settings window also defaults to F9.
#include <cstddef>
#include <string>
#include <utility>
#include <vector>

// The [Keybinds] and [Audio Keybindings] entries of RSMods.ini and the settings window switch.
struct RsxrRsmodsKeys {
    std::vector<std::pair<std::string, std::string>> binds;
    bool menuOn = false;  // the settings window's switch. RSMods 1.x has no such window.
};

struct RsxrHotkeyPick {
    int vk = 0;
    std::string conflict;  // RSMods binding that holds the wanted key, "" if none
};

// The keys tried in order when RSMods holds the wanted one. F10 opens the window menu, F12 is Steam's screenshot key.
inline constexpr int kRsxrHotkeyFallbacks[] = {0x75 /* F6 */, 0x76 /* F7 */, 0x77 /* F8 */, 0x7A /* F11 */};

// The keys of the RSMods installed in `gameDir`, which ends with a backslash. Empty without RSMods. A missing switch
// counts as on from RSMods 2.0, like in RSMods itself.
RsxrRsmodsKeys RsxrHotkey_ReadRsmods(const std::wstring& gameDir);
bool RsxrHotkey_IsOn(const std::string& value);
// The keys RSMods acts on, by binding name. The settings window key counts only while its switch is on.
std::vector<std::pair<std::string, int>> RsxrHotkey_RsmodsBound(const RsxrRsmodsKeys& keys);
// The wanted key, or the first fallback no RSMods binding holds. If all are taken, the wanted key.
RsxrHotkeyPick RsxrHotkey_Pick(int wanted, const RsxrRsmodsKeys& keys);
// The key as the settings take it, or "VK 6A" for a key that only has a code.
const char* RsxrHotkey_Name(int vk, char* buf, size_t n);
