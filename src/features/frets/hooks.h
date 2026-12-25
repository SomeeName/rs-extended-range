#pragma once
#include "features/frets/frets.h"
#include "platform/field.h"
#include "platform/midhook.h"
#include <cstdint>

// Wrap frames of F1 (no stack arguments, plain `ret`) and IN1 (the inlay set, `ret 4`).
inline constexpr RsxrMid::Wrap kRsxrWrapF1{0, RsxrMid::Conv::Stdcall};
inline constexpr RsxrMid::Wrap kRsxrWrapIN1{1, RsxrMid::Conv::Stdcall};

extern "C" {
__declspec(dllexport) void __cdecl Rsxr_Mid_F1(RsxrMid::Context& c);
__declspec(dllexport) void __cdecl Rsxr_Mid_IN1(RsxrMid::Context& c);
__declspec(dllexport) void __cdecl Rsxr_Mid_SC1(RsxrMid::Context& c);
__declspec(dllexport) void __cdecl Rsxr_Mid_FRG1(RsxrMid::Context& c);
__declspec(dllexport) void __cdecl Rsxr_Mid_FRG2(RsxrMid::Context& c);
__declspec(dllexport) void __cdecl Rsxr_Mid_FRG3(RsxrMid::Context& c);
__declspec(dllexport) void __cdecl Rsxr_Mid_FRG4(RsxrMid::Context& c);
}

// Fret bar game glue shared by hooks.cpp and hooks_log.cpp. Other code includes frets.h.
namespace rsxrfretglue {
// The spacings the floor was moved out since the last stock transform, -1 until ready.
int FloorMoved(const uint8_t* guitar);
// The floor shift from the stock bar-B locator, the attach points and the string spacing, shared by the floor and SC1.
// Returns the spacings moved out, 0 for stock or frets off, -1 until ready. `out` is the whole shift, zero for stock
// and until ready. Never reads the already moved world end.
int FloorOffset(uint8_t* guitar, uint8_t* grid, float out[3]);

using rsxrmem::UncheckedField;

// Fret bar f of a FretGrid, at +0x5C40 with 0x38 bytes each.
uint8_t* Bar(uint8_t* grid, int f);
// Fret bar count from info +0x0D, at most kMaxBars, 0 without an info.
int BarCount(uint8_t* guitar);
// Local string 0/1 attach points at stringObj[0/1] +8 and world positions at +0x14. w0 and w1 may be null. False
// while the strings are not loaded.
bool Attach(uint8_t* guitar, const float** a0, const float** a1, const float** w0, const float** w1);
// Lanes beyond the stock low string, the stock far string (5, bass 3) and lanes beyond it, 1 for a 6-string bass.
int ExtraLanes(const uint8_t* guitar);
int StockFar(const uint8_t* guitar);
int FarLanes(const uint8_t* guitar);
void ResetGlow();

void LogApply(const char* by, const uint8_t* guitar, const uint8_t* grid, int bars, int set, const rsxrfrets::Extend& x,
              const float* mid0, const float* new0);
void LogFail(const char* why, const uint8_t* guitar);
// Bars 0, 1 and 12 of the guitar: root node, first NiMesh, transforms and bounds along the strings.
void LogReadBack(const char* tag, uint8_t* guitar, uint8_t* grid);
void LogInlay(const uint8_t* guitar, const float* p, float dz, int net);
void LogFloor(const uint8_t* guitar, const float* before, const float* shift, int n);
}  // namespace rsxrfretglue
