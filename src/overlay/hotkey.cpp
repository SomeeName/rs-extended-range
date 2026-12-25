#include "overlay/hotkey.h"
#include "features/colours/colours.h"
#include "overlay/overlaycmd.h"
#include <windows.h>
#include <cctype>
#include <cstdio>
#include <cstring>
#include <iterator>

namespace {
constexpr char kMenuKey[] = "ToggleSettingsMenuKey";
constexpr int kRsmodsMenuDefault = VK_F9;
constexpr int kRsmodsMenuVersion = 2;         // the first RSMods with a settings window, on unless the ini says off
constexpr DWORD kFixedFileInfoOffset = 0x28;  // in a version resource, behind its header and "VS_VERSION_INFO"
constexpr DWORD kMaxIniSection = 16384;       // characters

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

// The major file version of a DLL, read without running it. 0 without a version resource.
int MajorVersion(const std::wstring& dll) {
    const HMODULE module =
        LoadLibraryExW(dll.c_str(), nullptr, LOAD_LIBRARY_AS_DATAFILE | LOAD_LIBRARY_AS_IMAGE_RESOURCE);
    if (!module) {
        return 0;
    }

    const HRSRC resource = FindResourceW(module, MAKEINTRESOURCEW(VS_VERSION_INFO), RT_VERSION);
    const HGLOBAL data = resource ? LoadResource(module, resource) : nullptr;
    const auto* block = data ? static_cast<const unsigned char*>(LockResource(data)) : nullptr;
    VS_FIXEDFILEINFO info{};

    if (block && SizeofResource(module, resource) >= kFixedFileInfoOffset + sizeof info) {
        std::memcpy(&info, block + kFixedFileInfoOffset, sizeof info);
    }
    FreeLibrary(module);

    return info.dwSignature == VS_FFI_SIGNATURE ? HIWORD(info.dwFileVersionMS) : 0;
}

std::string Narrow(const std::wstring& w) {
    char a[256] = {};

    WideCharToMultiByte(CP_UTF8, 0, w.c_str(), -1, a, int(sizeof a), nullptr, nullptr);

    return a;
}
}  // namespace

RsxrRsmodsKeys RsxrHotkey_ReadRsmods(const std::wstring& gameDir) {
    RsxrRsmodsKeys keys;
    const std::wstring ini = rsxrrsmods::IniIn(gameDir);

    if (ini.empty()) {
        return keys;
    }

    std::wstring section(kMaxIniSection, L'\0');

    for (const wchar_t* name : {L"Keybinds", L"Audio Keybindings"}) {
        // "key=value" lines, each with its terminator, then an empty one.
        const DWORD n = GetPrivateProfileSectionW(name, section.data(), kMaxIniSection, ini.c_str());

        for (const wchar_t* line = section.c_str(); n && *line; line += std::wcslen(line) + 1) {
            const wchar_t* eq = std::wcschr(line, L'=');

            if (eq) {
                keys.binds.emplace_back(Narrow(std::wstring(line, eq)), Narrow(eq + 1));
            }
        }
    }

    const bool hasMenu = MajorVersion(gameDir + L"xinput1_3.dll") >= kRsmodsMenuVersion;
    wchar_t on[16] = {};

    GetPrivateProfileStringW(L"Toggle Switches", L"SettingsMenuEnabled", hasMenu ? L"on" : L"", on,
                             DWORD(std::size(on)), ini.c_str());
    keys.menuOn = RsxrHotkey_IsOn(Narrow(on));

    return keys;
}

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
            continue;  // the window is off or RSMods 1.x, so the key does nothing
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
    } else if (const char* name = Rsxr_HotkeyTableName(vk)) {
        std::snprintf(buf, n, "%s", name);
    } else {
        std::snprintf(buf, n, "VK %02X", unsigned(vk));
    }

    return buf;
}
