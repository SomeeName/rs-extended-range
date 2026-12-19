#pragma once
#include "features/colours/colours.h"
#include <windows.h>
#include <cstdint>
#include <d3d9.h>

// The game device's vtable slot 65 (SetTexture) points at our thunk. It only observes: on the render thread it
// paints the extra strings' band lines (V6 / V7, rows 7 and 15) into the colour ramps themselves, in place, and
// always binds what the caller asked for. Stock ramps found by the worker are painted as soon as they are found (before
// their first bind), RSMods' own note ramps at their first bind. A ramp that cannot be painted is logged and left as it
// is; its bands then show its row 7 / 15. Uses only COM vtables (no d3d9.lib in the DLL).
//
// Parts (each file one job; this header is the public interface of all of them):
//   swap_hook.cpp     the vtable hook: thunk, install / recheck
//   swap_ramp.cpp     the stock ramps: candidate painting, recolour, overlay status
//   swap_foreign.cpp  RSMods' own note ramps
//   swap_texio.cpp    texture level reads, the in-place paint with read-back check, the first-sight log line

struct RsxrSwapCfg {
    uint32_t rgb[2];  // rgb[mode] = 0xRRGGBB
    // RSMods is installed: its own note ramps (custom string colours, Extended Range, rainbow) bound on stage 1 get
    // the bands too (same build + self-check; see swap_foreign.cpp).
    bool rsmods = false;
};

void RsxrSwap_Configure(const RsxrSwapCfg&);
// The game's NiTexture list lock and d3d9.dll's image range, for the render thread's revalidation
// (RsxrTex_Revalidate) before it takes a reference on a candidate. Set by the worker.
void RsxrSwap_SetEngine(CRITICAL_SECTION* listLock, uintptr_t d3d9Lo, uintptr_t d3d9Hi);
// Patches slot 65 (SetTexture) of the device's vtable. Idempotent. Logs the slot value, whether the d3d9 body is
// inline-hooked (first byte E9/EB/FF25 + owning module) and RSMods' presence.
bool RsxrSwap_InstallOn(void* device);
// Worker, every round once hooked: if the slot holds the original d3d9 entry point again (the runtime rewrote its
// vtable copy), patch it again; if someone else replaced it, leave it (a re-hook could close a loop through their
// hook) and log once. Reads are SEH-guarded.
void RsxrSwap_Recheck();
// Present callback, render thread: the overlay's own binds are not ramps; nothing is painted while it draws.
void RsxrSwap_SetOverlayDrawing(IDirect3DDevice9* dev, bool drawing);

// RsxrSwap_RequestRecolour, RsxrSwapStats and RsxrSwap_Stats (overlay and settings) are declared in
// features/colours/colours.h, the feature's public header.

// Hot-patchable thunk (first 5 bytes 8B FF 55 8B EC), the value written into the slot.
extern "C" void Rsxr_Thunk_SetTexture();

// Tests.
void RsxrSwap_UninstallForTests();        // restores the slot, clears the request flags
void RsxrSwap_InjectFaultForTests(bool);  // painting a candidate raises an access violation
// Replaces the engine revalidation: 1 = valid (the validator QIs IDirect3DTexture9 into *out),
// 0 = stale, -1 = list lock busy, 2 = not a 2D texture. nullptr: the engine (default).
using RsxrSwapValidator = int (*)(const RsxrCand& c, IDirect3DTexture9** out);
void RsxrSwap_SetValidatorForTests(RsxrSwapValidator);
