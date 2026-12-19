#include "overlay/hotkey.h"
#include "overlay/overlaycmd.h"
#include <windows.h>
#include <cctype>
#include <cstdio>

namespace {
constexpr char kMenuKey[] = "ToggleSettingsMenuKey";
constexpr int kRsmodsMenuDefault = VK_F9;

bool SameText(const std::string& a, const char* b) {
    size_t i = 0;

    for (; i < a.size() && b[i]; ++i) {
        if (std::toupper(static_cast<unsigned char>(a[i])) != std::toupper(static_cast<unsigned char>(b[i]))) {
            return false;
        }
    }

    return i == a.size() && !b[i];
}

std::string ShortName(const std::string& name) {
    const size_t n = name.size();

    return n > 3 && name.compare(n - 3, 3, "Key") == 0 ? name.substr(0, n - 3) : name;
}

const std::string* Holder(int vk, const std::vector<std::pair<std::string, int>>& bound) {
    for (const auto& b : bound) {
        if (b.second == vk) {
            return &b.first;
        }
    }

    return nullptr;
}
}  // namespace

bool RsxrHotkey_IsOn(const std::string& value) {
    size_t b = 0, e = value.size();

    while (b < e && std::isspace(static_cast<unsigned char>(value[b]))) {
        ++b;
    }

    while (e > b && std::isspace(static_cast<unsigned char>(value[e - 1]))) {
        --e;
    }

    return SameText(value.substr(b, e - b), "on");
}

std::vector<std::pair<std::string, int>> RsxrHotkey_RsmodsBound(const RsxrRsmodsKeys& keys) {
    std::vector<std::pair<std::string, int>> bound;
    bool menuListed = false;

    for (const auto& kv : keys.binds) {
        const bool menu = SameText(kv.first, kMenuKey);

        menuListed |= menu;
        if (menu && !keys.menuOn) {
            continue;  // the window is off (or RSMods 1.x): the key does nothing
        }

        const int vk = Rsxr_ParseHotkey(kv.second.c_str());

        if (vk) {
            bound.emplace_back(ShortName(kv.first), vk);
        }
    }

    if (!menuListed && keys.menuOn) {
        bound.emplace_back(ShortName(kMenuKey), kRsmodsMenuDefault);
    }

    return bound;
}

RsxrHotkeyPick RsxrHotkey_Pick(int wanted, const RsxrRsmodsKeys& keys) {
    const auto bound = RsxrHotkey_RsmodsBound(keys);
    const std::string* holder = Holder(wanted, bound);
    RsxrHotkeyPick pick;

    pick.vk = wanted;
    if (!holder) {
        return pick;
    }

    pick.conflict = *holder;

    for (const int vk : kRsxrHotkeyFallbacks) {
        if (vk != wanted && !Holder(vk, bound)) {
            pick.vk = vk;
            break;
        }
    }

    return pick;
}

const char* RsxrHotkey_Name(int vk, char* buf, size_t n) {
    if (vk >= VK_F1 && vk <= VK_F24) {
        std::snprintf(buf, n, "F%d", vk - VK_F1 + 1);
    } else if ((vk >= 'A' && vk <= 'Z') || (vk >= '0' && vk <= '9')) {
        std::snprintf(buf, n, "%c", char(vk));
    } else {
        std::snprintf(buf, n, "VK %02X", unsigned(vk));
    }

    return buf;
}
