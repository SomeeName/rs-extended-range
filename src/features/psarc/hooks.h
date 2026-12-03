#pragma once
// The plain-PSARC unit's hook callbacks, the SNG decrypt replacement and their site addresses, as registration.cpp
// declares them. The tests include this header, so that a changed signature fails to compile instead of linking
// against the old one.
#include "platform/midhook.h"
#include <cstdint>

extern "C" {
void Rsxr_Mid_PP_TOC(RsxrMid::Context&);  // hooks_mid.cpp
void Rsxr_Mid_PP_SNGF(RsxrMid::Context&);
bool __cdecl Rsxr_Stub_PP_SNGD(const uint8_t*, uint32_t, const char*, uint32_t, uint8_t*, uint32_t);
extern uintptr_t g_rsxr_resume_PP_SNGF, g_rsxr_target_PP_SNGD;
}
