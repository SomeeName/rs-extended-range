#pragma once
#include <windows.h>

// Whether a module named xinput1_3.dll is loaded, which is how RSMods ships. It does not check that it is RSMods.
inline bool Rsxr_XinputModuleLoaded() {
    return GetModuleHandleW(L"xinput1_3.dll") != nullptr;
}
