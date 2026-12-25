#pragma once
#include "d3d/texlist.h"
#include <windows.h>
#include <cstdint>

// Reads game memory under __try, so a freed texture returns false. Addresses below 64 KB are refused. No allocation.
struct RsxrSehReader : RsxrMemReader {
    bool Read(uintptr_t a, void* out, size_t n) const override;
};

// [*lo, *hi) of `mod` as loaded. False if unreadable.
bool Rsxr_ImageRange(HMODULE mod, uintptr_t* lo, uintptr_t* hi);
