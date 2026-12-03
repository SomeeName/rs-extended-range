#pragma once
// The pitch feature's hook callbacks and site addresses, as registration.cpp declares them. The tests include this
// header, so that a changed signature fails to compile instead of linking against the old one.
#include "platform/midhook.h"
#include <cstdint>

extern "C" {
void Rsxr_Mid_PE0(RsxrMid::Context&);  // hooks_mid.cpp, light
void Rsxr_Mid_PM0(RsxrMid::Context&);  // hooks_mid.cpp
void Rsxr_Mid_PR0(RsxrMid::Context&);
void Rsxr_Mid_PM1(RsxrMid::Context&);
void Rsxr_Mid_PT1(RsxrMid::Context&);
extern uintptr_t g_rsxr_resume_PM0, g_rsxr_resume_PE0;
extern uintptr_t g_rsxr_target_PC1, g_rsxr_target_PC2, g_rsxr_target_PC3, g_rsxr_target_PC4, g_rsxr_target_PBH;
void Rsxr_Mid_PCM(RsxrMid::Context&);  // hooks_calls.cpp, PC1 / PC2 / PC4
void Rsxr_Mid_PC3(RsxrMid::Context&);
void Rsxr_Mid_PBH(RsxrMid::Context&);  // hooks_calls.cpp, After
void Rsxr_Stub_S1();
void Rsxr_Mid_S3(RsxrMid::Context&);  // hooks_mid.cpp
void Rsxr_Mid_I1(RsxrMid::Context&);
void Rsxr_Mid_S4(RsxrMid::Context&);  // hooks_calls.cpp
extern uintptr_t g_rsxr_target_S1, g_rsxr_resume_I1, g_rsxr_target_S4;
}
