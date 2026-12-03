#pragma once
#include <cstdint>

// The switches of the native layouts that more than one feature reads. Each one is defined by its own feature and set
// by startup before any site is patched (src/hook_rules.cpp clears them when a group fails). They are declared here so
// that a feature that only reads another feature's switch does not have to include that feature.
extern "C" {
// The native GuitarStrings. A startup check may clear it.
__declspec(dllexport) extern uintptr_t g_rsxr_native_strings;
// The native next-note grid.
__declspec(dllexport) extern uintptr_t g_rsxr_native_nextgrid;
// The native 8-slot tuner session, a member of the native 7-string unit since 1.0 (no ini switch). It is cleared only
// when a startup check refuses it (then nothing is patched) or the unit loses a prerequisite.
__declspec(dllexport) extern uintptr_t g_rsxr_native_tuner;
// The publication ports are requested and all prerequisites are met (the ports are built and their sites written).
__declspec(dllexport) extern uintptr_t g_rsxr_publish_ports;
// The ports are on and publication is ready: a guitar shows the string count it was built with.
__declspec(dllexport) extern uintptr_t g_rsxr_native_publish;
}
