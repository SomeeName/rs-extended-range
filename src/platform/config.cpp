#include "platform/config.h"
#include "platform/log.h"
#include <windows.h>
#include <cerrno>
#include <cwchar>
#include <cwctype>

namespace {
// GetPrivateProfileString returns nSize - 1 both for an exact fit and a cut value, so the buffer is one larger.
constexpr DWORD kReadSize = kRsxrIniValueMax + 2;

// The text of [section] key, or `fallback` if missing. *tooLong means it was cut to a prefix.
std::wstring Read(const wchar_t* section, const wchar_t* key, const wchar_t* fallback, const wchar_t* iniPath,
                  bool* tooLong) {
    wchar_t buf[kReadSize] = {};
    const DWORD n = GetPrivateProfileStringW(section, key, fallback, buf, kReadSize, iniPath);

    *tooLong = n > DWORD(kRsxrIniValueMax);

    return std::wstring(buf, n);
}

int HexDigit(wchar_t ch) {  // ASCII only, iswxdigit depends on the locale
    if (ch >= L'0' && ch <= L'9') {
        return ch - L'0';
    }
    if (ch >= L'a' && ch <= L'f') {
        return ch - L'a' + 10;
    }
    if (ch >= L'A' && ch <= L'F') {
        return ch - L'A' + 10;
    }

    return -1;
}
}  // namespace

std::wstring RsxrConfig_FindIni(const wchar_t* iniPath, const std::wstring& dir) {
    const std::wstring given = iniPath ? std::wstring(iniPath) : dir + kRsxrIniName;
    const std::wstring full = RsxrConfig_ResolveIniPath(given.c_str());

    return full.empty() ? given : full;
}

int RsxrConfig_ReadInt(const wchar_t* section, const wchar_t* key, int def, const wchar_t* iniPath, int hi, int invalid,
                       bool* wasInvalid) {
    if (wasInvalid) {
        *wasInvalid = false;
    }

    std::wstring text;
    bool tooLong = false;
    if (!RsxrConfig_ReadPresent(section, key, iniPath, &text, &tooLong)) {
        return def;
    }

    const wchar_t* buf = text.c_str();
    wchar_t* end = nullptr;

    errno = 0;
    const long v = std::wcstol(buf, &end, 10);

    while (std::iswspace(*end)) {
        ++end;
    }

    const bool number = !tooLong && end != buf && !text.empty() && !*end && errno != ERANGE;

    if (!number || v < 0 || v > hi) {
        RsxrLog("config: [%ls] %ls in rsxr.ini %s (a whole number from 0 to %d); using %d until fixed "
                "(invalid integer)",
                section, key, number ? "is out of range" : "is not a whole number", hi, invalid);
        if (wasInvalid) {
            *wasInvalid = true;
        }

        return invalid;
    }

    return int(v);
}

bool RsxrConfig_ReadLogRedact(const wchar_t* iniPath, bool* invalid) {
    return RsxrConfig_ReadInt(L"debug", L"log_redact", 1, iniPath, 1, 1, invalid) != 0;
}

bool RsxrConfig_ReadSwitch(const wchar_t* section, const wchar_t* key, bool def, const wchar_t* iniPath) {
    return RsxrConfig_ReadInt(section, key, def ? 1 : 0, iniPath) != 0;
}

std::wstring RsxrConfig_ReadString(const wchar_t* section, const wchar_t* key, const wchar_t* iniPath, bool* tooLong) {
    return Read(section, key, L"", iniPath, tooLong);
}

bool RsxrConfig_ReadPresent(const wchar_t* section, const wchar_t* key, const wchar_t* iniPath, std::wstring* out,
                            bool* tooLong) {
    bool cut = false;
    std::wstring text = Read(section, key, L"\x01", iniPath, &cut);
    if (text.size() == 1 && text[0] == 1) {
        return false;
    }

    *out = std::move(text);
    if (tooLong) {
        *tooLong = cut;
    }

    return true;
}

std::wstring RsxrConfig_ResolveIniPath(const wchar_t* iniPath) {
    if (!iniPath || !*iniPath) {
        return {};
    }

    const DWORD need = GetFullPathNameW(iniPath, 0, nullptr, nullptr);
    if (!need || need > 32768) {
        return {};
    }

    std::wstring path(need, L'\0');
    const DWORD n = GetFullPathNameW(iniPath, need, &path[0], nullptr);
    if (!n || n >= need) {
        return {};
    }

    path.resize(n);

    return path;
}

bool Rsxr_ParseRgb(const wchar_t* t, uint32_t* rgb) {
    if (!t) {
        return false;
    }

    while (Rsxr_IsBlank(*t)) {
        ++t;
    }

    if (*t == L'#') {
        ++t;
    }
    uint32_t v = 0;
    int n = 0;

    for (; *t && !Rsxr_IsBlank(*t); ++t, ++n) {
        const int d = HexDigit(*t);
        if (d < 0 || n >= 6) {
            return false;
        }

        v = v * 16 + static_cast<uint32_t>(d);
    }

    while (Rsxr_IsBlank(*t)) {
        ++t;
    }

    if (n != 6 || *t) {
        return false;
    }

    *rgb = v;

    return true;
}

bool Rsxr_ParseRgb(const char* t, uint32_t* rgb) {
    if (!t) {
        return false;
    }

    std::wstring w;

    for (; *t; ++t) {
        w.push_back(wchar_t(static_cast<unsigned char>(*t)));
    }

    return Rsxr_ParseRgb(w.c_str(), rgb);
}
