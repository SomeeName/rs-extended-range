#pragma once
#include <windows.h>
#include <cstdio>
#include <string>

namespace rsxrtest {
// Writes `content` to %TEMP%\rsxr_test_<tag>_<pid>.ini. The pid keeps parallel runs apart, and each call overwrites
// the file of its tag.
inline std::wstring TempIni(const wchar_t* tag, const char* content) {
    wchar_t dir[MAX_PATH];

    GetTempPathW(MAX_PATH, dir);
    const std::wstring path =
        std::wstring(dir) + L"rsxr_test_" + tag + L"_" + std::to_wstring(GetCurrentProcessId()) + L".ini";
    FILE* f = nullptr;

    _wfopen_s(&f, path.c_str(), L"wb");

    if (f) {
        std::fputs(content, f);
        std::fclose(f);
    }

    return path;
}
}  // namespace rsxrtest
