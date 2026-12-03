#pragma once
// The native chart hook callbacks and the XI1 resume address, as registration.cpp declares them. The tests include
// this header, so that a changed signature fails to compile instead of linking against the old one.
#include "platform/midhook.h"
#include <cstdint>

extern "C" {
void Rsxr_Mid_XI1(RsxrMid::Context&);  // hooks.cpp
void Rsxr_Mid_JM1(RsxrMid::Context&);
void Rsxr_Mid_PN1(RsxrMid::Context&);
extern uintptr_t g_rsxr_resume_XI1;
}
