#pragma once
// Native chart hook callbacks. The tests include this header, so a changed signature fails to compile.
#include "platform/midhook.h"
#include <cstdint>

extern "C" {
void Rsxr_Mid_XI1(RsxrMid::Context&);  // hooks.cpp
void Rsxr_Mid_JM1(RsxrMid::Context&);
void Rsxr_Mid_PN1(RsxrMid::Context&);
extern uintptr_t g_rsxr_resume_XI1;
}
