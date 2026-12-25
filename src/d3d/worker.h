#pragma once
#include "d3d/swap.h"
#include "d3d/texlist.h"
#include <windows.h>

// Runs forever on the startup worker thread. Every 2 s until hooked, then every 10 s, it walks the engine's texture
// list under the game's lock, adds ramp candidates and retires stale ones. >= 15 s after d3d9.dll appeared it gets the
// game's device from a listed texture and hooks its vtable. Once hooked, the slots are checked every second, because
// d3d9 rewrites its vtable copy at times. Never throws and never leaves the lock held.
//
// opts.onDevice, which may be nullptr, gets the device right after the ramp hooks, and again on later rounds while
// RsxrPresent_Installed() is false, 5 calls at most. With opts.deviceOnly, after a failed start, only the device is
// found and handed over.
struct RsxrWorkerOpts {
    void (*onDevice)(void* device) = nullptr;
    void (*recheck)() = nullptr;
    bool deviceOnly = false;
};

void RsxrRamp_RunWorker(const RsxrSwapCfg& cfg, DWORD d3d9SeenTick, const RsxrWorkerOpts& opts = RsxrWorkerOpts{});

// After a clean walk, candidates no longer listed leave the table at once, except Busy ones. Nothing holds a reference
// on them, and a dead entry must not match a reused address. Logs one line per retired entry.
void RsxrRamp_Reconcile(const RsxrTexWalk& w);
// Tests. The device validation of a locked walk.
IDirect3DDevice9* RsxrRamp_DeviceOfForTests(uintptr_t tex, uintptr_t lo, uintptr_t hi);
