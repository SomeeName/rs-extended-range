#pragma once
// C-lite's hook callbacks and the tuner bass base address, as registration.cpp declares them. The tests include this
// header, so that a changed signature fails to compile instead of linking against the old one.
#include "platform/midhook.h"
#include <cstdint>

extern "C" {
void Rsxr_Mid_GKC(RsxrMid::Context&);  // hooks.cpp
void Rsxr_Mid_GKB(RsxrMid::Context&);
void Rsxr_Mid_GKE(RsxrMid::Context&);
void Rsxr_Mid_GKM(RsxrMid::Context&);
void Rsxr_Mid_GKL(RsxrMid::Context&);
void Rsxr_Mid_GKT(RsxrMid::Context&);
void Rsxr_Mid_GKH1(RsxrMid::Context&);
void Rsxr_Mid_GKH2(RsxrMid::Context&);
extern uintptr_t g_rsxr_tuner_bassbase;
}
