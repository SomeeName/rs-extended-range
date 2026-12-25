#pragma once
#include <cstdint>

// Native layout switches read by more than one feature, declared here so readers need not include the owner.
extern "C" {
__declspec(dllexport) extern uintptr_t g_rsxr_native_strings;
__declspec(dllexport) extern uintptr_t g_rsxr_native_nextgrid;
// No ini switch. Cleared when a startup check refuses it or a prerequisite is lost.
__declspec(dllexport) extern uintptr_t g_rsxr_native_tuner;
__declspec(dllexport) extern uintptr_t g_rsxr_publish_ports;
__declspec(dllexport) extern uintptr_t g_rsxr_native_publish;
}
