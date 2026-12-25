#pragma once
#include <windows.h>
#include <d3d9.h>

// The overlay's frame hook on slots 17 (Present) and 16 (Reset) of the game device's vtable, with hot-patchable
// thunks like swap_hook.cpp. The ramp worker hands the device over.
//
// Why Present and not EndScene: RSMods inline-hooks the d3d9 EndScene body and skips its work when the return
// address lies outside the game exe. A vtable EndScene hook would call that body from our DLL, so RSMods would skip
// its menu for the game's EndScene. RSMods doesn't hook Present. We draw in our own BeginScene/EndScene pair right
// before the game's Present, once per frame.
//
// Callbacks run on the render thread in an SEH guard, and the game's call always goes on to the original. After a
// fault only beforeReset is still called.
struct RsxrPresentCallbacks {
    void (*onPresent)(IDirect3DDevice9* dev);    // before the original Present
    void (*beforeReset)(IDirect3DDevice9* dev);  // before the original Reset
    void (*afterReset)(IDirect3DDevice9* dev, HRESULT hr);
    void (*onFault)() = nullptr;  // first callback fault only. Releases input without ImGui
};

// Patches slots 16 and 17 of `device`'s vtable, Reset first. Idempotent. A second device is refused unless it
// shares the hooked vtable.
bool RsxrPresent_InstallOn(void* device, const RsxrPresentCallbacks& cb);
// For the notice-only overlay. Patches slots 16 and 17 of a vtable found without a device. The device is the first
// one whose Present or Reset runs through it. False when a hook is in.
bool RsxrPresent_InstallOnVtable(void** vtable, const RsxrPresentCallbacks& cb);
// True once a device called through the hooked vtable.
bool RsxrPresent_Adopted();
// Restores the slots of RsxrPresent_InstallOnVtable that still hold our thunks, while no device has called through
// them.
void RsxrPresent_UninstallVtable();
// Worker, every second once hooked. Re-hooks if d3d9 restored its entry points and leaves foreign hooks alone.
void RsxrPresent_Recheck();
// True once Present/Reset are hooked. The worker retries the overlay install while false.
bool RsxrPresent_Installed();
unsigned long RsxrPresent_Frames();
unsigned long RsxrPresent_Faults();

extern "C" void Rsxr_Thunk_Present();
extern "C" void Rsxr_Thunk_Reset();

// Tests. Restores both slots and forgets the device and callbacks.
void RsxrPresent_UninstallForTests();
