#pragma once
#include <windows.h>

// Local IIDs, because the DLL must not import d3d9.dll. test_d3d_hook.cpp checks the value.
constexpr GUID kRsxrIID_Texture9 = {0x85C31227, 0x3DE5, 0x4F00, {0x9B, 0x3A, 0xF1, 0x1A, 0xC3, 0x8C, 0x18, 0xB5}};
