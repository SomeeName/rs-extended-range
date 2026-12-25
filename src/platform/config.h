#pragma once
#include <cstdint>
#include <string>

// Helpers for every feature's own ini read. Keys, defaults and help text live in each feature's settings table.
// A missing file or key means the feature's default.

constexpr wchar_t kRsxrIniName[] = L"rsxr.ini";

// Profile APIs look up a file name without a folder under Windows, disk APIs in the current directory. The full path is
// the same file for both. Empty means the input is invalid or too long.
std::wstring RsxrConfig_ResolveIniPath(const wchar_t* iniPath);

// The ini every reader uses, as a full path: the host's `iniPath`, or rsxr.ini in `dir` for nullptr. RsxrApi_Init
// calls it once. A path that cannot be resolved is returned as given.
std::wstring RsxrConfig_FindIni(const wchar_t* iniPath, const std::wstring& dir);

// The longest ini value the readers below accept, in characters. kRsxrSetTextMax holds this plus the terminator.
constexpr int kRsxrIniValueMax = 259;

// Missing keys use def. A bad value logs and returns `invalid`. *wasInvalid tells it from a good value equal to it.
int RsxrConfig_ReadInt(const wchar_t* section, const wchar_t* key, int def, const wchar_t* iniPath, int hi = 1,
                       int invalid = 0, bool* wasInvalid = nullptr);

// [debug] log_redact. Only 0 turns it off. Any other bad value keeps it on and sets `invalid`.
bool RsxrConfig_ReadLogRedact(const wchar_t* iniPath, bool* invalid);

// A 0/1 debug switch outside the settings tables. Missing gives def, 1 is on, anything else is off and logged.
bool RsxrConfig_ReadSwitch(const wchar_t* section, const wchar_t* key, bool def, const wchar_t* iniPath);

// The longest accepted [debug] plain_delay_ms. A larger value is invalid, not cut to this.
constexpr int kRsxrPlainDelayMaxMs = 30000;

// The text of a key, "" when missing. A value longer than kRsxrIniValueMax sets *tooLong and is invalid, because a
// cut "C8C8C8   junk" would parse.
std::wstring RsxrConfig_ReadString(const wchar_t* section, const wchar_t* key, const wchar_t* iniPath, bool* tooLong);

// For keys where an empty value is a choice. False when the key is missing. tooLong tells if *out is only a prefix.
bool RsxrConfig_ReadPresent(const wchar_t* section, const wchar_t* key, const wchar_t* iniPath, std::wstring* out,
                            bool* tooLong = nullptr);

// A space or a tab, the only blanks the parsers skip. No byte outside ASCII counts as blank.
inline bool Rsxr_IsBlank(wchar_t ch) {
    return ch == L' ' || ch == L'\t';
}

// "C8C8C8" or "#c8c8c8" with optional blanks, exactly six hex digits. *rgb is untouched on failure.
bool Rsxr_ParseRgb(const wchar_t* text, uint32_t* rgb);

// The same for narrow text. A byte above 0x7F never parses.
bool Rsxr_ParseRgb(const char* text, uint32_t* rgb);
