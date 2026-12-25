// Finds RSMods in the installed XInput proxy without running it, and reads the color settings of its RSMods.ini.
#include "features/colours/state.h"
#include "platform/peimage.h"
#include "platform/rsmods_id.h"
#include <windows.h>
#include <cstring>
#include <cwchar>
#include <string>

namespace rsxrrsmods {
namespace {
using rsxrcolour::g_colour;

std::wstring ReadValue(const wchar_t* section, const wchar_t* key, const wchar_t* path) {
    wchar_t value[256] = {};
    const DWORD n = GetPrivateProfileStringW(section, key, L"", value, 256, path);

    return n < 255 ? std::wstring(value, n) : std::wstring(1, L'\x01');
}

// The system XInput DLL (or an unrelated proxy with the same filename) must not opt us in.
bool IsRsmods(HMODULE module) {
    return module && Rsxr_ModuleVersionNamesRsmods(module);
}

// The named export of a module mapped by LoadLibraryEx as an image resource (sections at their RVAs).
bool HasExport(HMODULE module, const char* name) {
    if (!module) {
        return false;
    }

    // A data-file handle is the image base with its low bits set.
    const auto base = reinterpret_cast<const unsigned char*>(reinterpret_cast<uintptr_t>(module) & ~uintptr_t(3));
    const IMAGE_NT_HEADERS32* nt = RsxrPe_CheckedNt(base);
    if (!nt || nt->OptionalHeader.NumberOfRvaAndSizes <= IMAGE_DIRECTORY_ENTRY_EXPORT) {
        return false;
    }

    const auto& dir = nt->OptionalHeader.DataDirectory[IMAGE_DIRECTORY_ENTRY_EXPORT];
    if (!dir.VirtualAddress || dir.VirtualAddress >= nt->OptionalHeader.SizeOfImage) {
        return false;
    }

    const DWORD size = nt->OptionalHeader.SizeOfImage;
    if (size - dir.VirtualAddress < sizeof(IMAGE_EXPORT_DIRECTORY)) {
        return false;
    }

    const auto exports = reinterpret_cast<const IMAGE_EXPORT_DIRECTORY*>(base + dir.VirtualAddress);
    if (exports->AddressOfNames >= size || exports->NumberOfNames > (size - exports->AddressOfNames) / sizeof(DWORD)) {
        return false;
    }

    const auto names = reinterpret_cast<const DWORD*>(base + exports->AddressOfNames);
    const size_t length = std::strlen(name) + 1;

    for (DWORD i = 0; i < exports->NumberOfNames; ++i) {
        if (names[i] < size && size - names[i] >= length &&
            !std::memcmp(reinterpret_cast<const char*>(base + names[i]), name, length)) {
            return true;
        }
    }

    return false;
}

// Rocksmith Audio Bridge, an RSMods build without a version resource, exports this next to the XInput functions.
constexpr char kAudioBridgeExport[] = "RSMods_BridgeDriverLog";

HMODULE MapProxy(const wchar_t* proxyPath) {
    return LoadLibraryExW(proxyPath, nullptr, LOAD_LIBRARY_AS_DATAFILE | LOAD_LIBRARY_AS_IMAGE_RESOURCE);
}
}  // namespace

Colour Read(const wchar_t* iniPath, bool loaded) {
    if (!loaded || !iniPath || !*iniPath) {
        return {};
    }
    if (_wcsicmp(ReadValue(L"Toggle Switches", L"ExtendedRange", iniPath).c_str(), L"on")) {
        return {};
    }

    const auto mode = ReadValue(L"Toggle Switches", L"CustomStringColors", iniPath);
    if (mode.empty() || mode == L"0" || mode == L"1") {
        // ExtendedRangeMode.hpp colorsNormal[0]: {0, 0.7764706, 0.5568628}.
        return {true, 0x00C68E};
    }
    if (mode != L"2") {
        return {};
    }

    const auto text = ReadValue(L"String Colors", L"string0_CB", iniPath);
    uint32_t rgb = kString0CbDefault;

    return text.empty() || Rsxr_ParseRgb(text.c_str(), &rgb) ? Colour{true, rgb} : Colour{};
}

NoteMode ReadNoteMode(const wchar_t* iniPath) {
    if (!iniPath || !*iniPath) {
        return NoteMode::SameAsStrings;
    }

    // RSMods 2.0 stores the mode as a number, 0 when missing. The custom palette only applies while the
    // SeparateNoteColors toggle is on.
    const auto text = ReadValue(L"Mod Settings", L"SeparateNoteColorsMode", iniPath);
    wchar_t* end = nullptr;
    const long value = std::wcstol(text.c_str(), &end, 10);

    if (text.empty() || *end || value < long(NoteMode::SameAsStrings) || value > long(NoteMode::Custom)) {
        return NoteMode::SameAsStrings;
    }

    const auto mode = NoteMode(value);
    const bool on = !_wcsicmp(ReadValue(L"Toggle Switches", L"SeparateNoteColors", iniPath).c_str(), L"on");

    return mode == NoteMode::Custom && !on ? NoteMode::SameAsStrings : mode;
}

Colour ReadNote(const wchar_t* iniPath, bool loaded) {
    // The same gate as Read: the low B follows RSMods only while its Extended Range is on.
    if (!loaded || !iniPath || !*iniPath ||
        _wcsicmp(ReadValue(L"Toggle Switches", L"ExtendedRange", iniPath).c_str(), L"on") ||
        ReadNoteMode(iniPath) != NoteMode::Custom) {
        return {};
    }

    // Read takes string0_CB for the low B, and the note palette's counterpart is note0_CB.
    const auto text = ReadValue(L"String Colors", L"note0_CB", iniPath);
    uint32_t rgb = kNote0CbDefault;

    return text.empty() || Rsxr_ParseRgb(text.c_str(), &rgb) ? Colour{true, rgb} : Colour{};
}

const Colour& Gem(const Colour& string, const Colour& note) {
    return note.valid ? note : string;
}

void Resolve(const Colour& colour, bool enabled, uint32_t (&rgb)[2]) {
    if (enabled && colour.valid) {
        rgb[0] = rgb[1] = colour.rgb;
    }
}

bool ReadCustomGlow(const wchar_t* iniPath) {
    if (!iniPath || !*iniPath) {
        return false;
    }

    return std::wcstol(ReadValue(L"Toggle Switches", L"CustomStringColors", iniPath).c_str(), nullptr, 10) == 2;
}

bool Identify(const wchar_t* proxyPath) {
    if (!proxyPath || !*proxyPath) {
        return false;
    }

    // Check the proxy as resource data. RSMods may not be loaded yet when d3d9 is, and the system XInput DLL can
    // share its name.
    const HMODULE module = MapProxy(proxyPath);
    const bool identified = IsRsmods(module) || HasExport(module, kAudioBridgeExport);

    if (module) {
        FreeLibrary(module);
    }

    return identified;
}

std::wstring IniIn(const std::wstring& dir) {
    if (dir.empty() || !Identify((dir + L"xinput1_3.dll").c_str())) {
        return {};
    }

    return dir + L"RSMods.ini";
}

Installed ReadInstalled(const std::wstring& dir) {
    const std::wstring ini = IniIn(dir);
    if (ini.empty()) {
        return {};
    }

    return {true, ReadCustomGlow(ini.c_str()), Read(ini.c_str(), true), ReadNote(ini.c_str(), true)};
}

void Init() {
    wchar_t path[MAX_PATH] = {};
    const DWORD n = GetModuleFileNameW(nullptr, path, MAX_PATH);
    const std::wstring filename(path, n < MAX_PATH ? n : 0);

    g_colour.rsmods = ReadInstalled(filename.substr(0, filename.find_last_of(L"\\/") + 1));
}

bool Present() {
    return g_colour.rsmods.present;
}

bool CustomGlow() {
    return g_colour.rsmods.customGlow;
}

const Colour& Cached() {
    return g_colour.rsmods.string;
}

const Colour& CachedGem() {
    return Gem(g_colour.rsmods.string, g_colour.rsmods.note);
}
}  // namespace rsxrrsmods
