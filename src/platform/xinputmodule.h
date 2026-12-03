#pragma once
#include <windows.h>

// Whether any module named xinput1_3.dll is loaded in the process. RSMods ships as that file, so this answers
// "is RSMods loaded right now". It does not check that the file is RSMods; the colours feature does that for startup.
inline bool Rsxr_XinputModuleLoaded() {
    return GetModuleHandleW(L"xinput1_3.dll") != nullptr;
}
