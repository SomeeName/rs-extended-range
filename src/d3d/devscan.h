#pragma once
#include <windows.h>
#include <cstddef>
#include <cstdint>
#include <vector>

// Finds the game's D3D9 device without game code, for the notice-only overlay after an unsupported build or a missing
// code section. The device worker needs resolved game sites, this doesn't.
//
// A throwaway device of our own, on a hidden window, gives d3d9's device method addresses and is released at once.
// d3d9 10.0.26100 gives each device its own vtable copy in heap memory, older versions share one in d3d9.dll. The scan
// reads committed memory with ReadProcessMemory, so it can't fault, and lists the tables that match the reference.
// Each table in turn gets the Present/Reset hook, and the device is the one that calls Present through it within
// kRsxrDevScanWaitMs. A table nobody calls through gets its slots back.
//
// Writes nothing but the two slots of a d3d9 device vtable. Calls nothing of the game.

constexpr unsigned kRsxrDevSlots = 119;  // IDirect3DDevice9 methods, IUnknown's included
// A table counts as a device vtable when QueryInterface and at least this many slots equal the reference. Other hooks
// may have replaced some slots, and the game's device may be of another kind than ours.
constexpr unsigned kRsxrDevMinMatches = kRsxrDevSlots / 2;

// Slots of `vt` equal to `ref`.
unsigned RsxrDevScan_Matches(const uintptr_t* vt, const uintptr_t* ref);
bool RsxrDevScan_IsDeviceTable(const uintptr_t* vt, const uintptr_t* ref);

// Appends the device tables in `buf` that start below base + `limit`, the part before the overlap, except `skip`.
void RsxrDevScan_FindIn(const uint8_t* buf, size_t size, size_t limit, uintptr_t base, const uintptr_t* ref,
                        uintptr_t skip, std::vector<uintptr_t>& out);

struct RsxrDevRef {
    uintptr_t slots[kRsxrDevSlots] = {};
    uintptr_t ownTable = 0;  // the throwaway device's table, never hooked
    bool shared = false;     // in d3d9.dll's image, shared by all devices of that kind
};

// The throwaway device. False, and logged, when d3d9.dll is not loaded or no device could be created.
bool RsxrDevScan_MakeRef(RsxrDevRef& ref);

struct RsxrDevScanStats {
    size_t bytes = 0;
    unsigned ms = 0;
    unsigned regions = 0;
};

// The device tables found, most likely first.
std::vector<uintptr_t> RsxrDevScan_Find(const RsxrDevRef& ref, RsxrDevScanStats* stats);

constexpr DWORD kRsxrDevScanWaitMs = 3000;

// Runs forever on the startup worker thread. >= kRsxrDevScanDelayMs after d3d9Tick it scans, hooks the tables in turn
// until a device calls Present through one, then rechecks the slots every second. Up to kRsxrDevScanTries scans,
// kRsxrDevScanRetryMs apart. Lowered thread priority while scanning.
constexpr DWORD kRsxrDevScanDelayMs = 15000, kRsxrDevScanRetryMs = 10000;
constexpr unsigned kRsxrDevScanTries = 5;
void RsxrDevScan_Run(DWORD d3d9Tick, bool (*install)(void** vtable));
