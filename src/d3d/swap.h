#pragma once
#include "features/colours/colours.h"
#include <windows.h>
#include <cstdint>
#include <d3d9.h>

// Slot 65 (SetTexture) of the game device's vtable points at our thunk. On the render thread it paints the extra
// strings' band lines (V6 / V7, rows 7 and 15) into the color ramps in place, and always binds what the caller asked
// for. Stock ramps found by file name are painted as soon as the worker finds them. Unnamed NIF ramps and RSMods' note
// ramps are painted at their first bind. A ramp that can't be painted is logged and left as is.
//
//   swap_hook.cpp     the vtable hook
//   swap_ramp.cpp     the stock ramps
//   swap_foreign.cpp  RSMods' own note ramps
//   swap_texio.cpp    texture level reads and the in-place paint with read-back check

struct RsxrSwapCfg {
    uint32_t rgb[2];  // rgb[mode] = 0xRRGGBB
    // RSMods is installed. Its note ramps bound on stage 1 get the bands too.
    bool rsmods = false;
};

void RsxrSwap_Configure(const RsxrSwapCfg&);
// The game's NiTexture list lock and d3d9.dll's image range, for the render thread's revalidation. Set by the worker.
void RsxrSwap_SetEngine(CRITICAL_SECTION* listLock, uintptr_t d3d9Lo, uintptr_t d3d9Hi);
// Patches slot 65 (SetTexture). Idempotent. Logs the slot value, whether the d3d9 body is inline-hooked, and RSMods.
bool RsxrSwap_InstallOn(void* device);
// Worker, every second once hooked. Re-hooks if the runtime restored the d3d9 entry point. A foreign hook is left
// alone, because re-hooking could close a loop through it, and logged once.
void RsxrSwap_Recheck();
// Present callback. The overlay's own binds are not ramps, so nothing is painted while it draws.
void RsxrSwap_SetOverlayDrawing(IDirect3DDevice9* dev, bool drawing);

// RsxrSwap_RequestRecolour and RsxrSwap_Stats are declared in features/colours/colours.h.

// Hot-patchable thunk, first 5 bytes 8B FF 55 8B EC.
extern "C" void Rsxr_Thunk_SetTexture();

// Tests.
void RsxrSwap_UninstallForTests();        // restores the slot, clears the request flags
void RsxrSwap_InjectFaultForTests(bool);  // painting a candidate raises an access violation
// Replaces the engine revalidation. 1 valid with *out set, 0 stale, -1 list lock busy, 2 not a 2D texture.
using RsxrSwapValidator = int (*)(const RsxrCand& c, IDirect3DTexture9** out);
void RsxrSwap_SetValidatorForTests(RsxrSwapValidator);
