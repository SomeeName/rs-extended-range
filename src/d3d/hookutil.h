#pragma once
#include <cstddef>
#include <cstdint>

struct RsxrMemReader;  // d3d/texlist.h

// Helpers shared by the device-hook modules (swap_*.cpp, present.cpp, worker.cpp): logging that cannot throw into a
// hook, the module that owns an address (for the install log lines) and the one- or two-slot vtable hook.
namespace rsxrd3d {
// RsxrLog that never throws into the hook (std::string allocation inside RsxrLog).
void LogQuiet(const char* fmt, ...);
// File name of the module that contains `addr`, or "no module".
void ModuleName(const void* addr, char* out, size_t n);

// One value per slot of a VtSlotPair: slot `lo` and slot `lo + 1` (hi = 0: a hook of slot `lo` alone).
struct SlotValues {
    uintptr_t lo, hi;
};

// What an install on a device should do, from VtSlotPair::Precheck.
enum class VtInstall {
    New,      // nothing hooked yet: save the originals and write the thunks
    Done,     // the device's vtable already holds our thunks
    Refused,  // another vtable is already hooked (logged)
};

// Two neighbouring device vtable slots `lo` and `lo + 1` patched with our hot-patchable thunks. `lo` is written
// first and restored last. `orig` holds d3d9's entry points of both slots. Log lines start with `tag`. With
// thunk.hi == 0 only slot `lo` is hooked (Single) and slot `lo + 1` is never read or written.
struct VtSlotPair {
    const char* tag;
    unsigned lo;
    SlotValues thunk;

    bool Single() const { return thunk.hi == 0; }

    bool Ours(void* const* vt) const;
    // The checks every install starts with. `installed` and `hookedVt` describe the vtable hooked before, if any.
    VtInstall Precheck(const void* device, void* const* vt, bool installed, const void* hookedVt) const;
    // Writes both thunks; restores changed slots if either exchange or protection cleanup fails. Logs a failure.
    bool Write(const void* device, void** vt) const;
    void Restore(void** vt, SlotValues orig) const;
    // Repairs pairs containing only originals and our thunks; logs once (`*foreignLogged`) when another
    // module took them.
    void Recheck(const void* device, void** vt, SlotValues orig, const RsxrMemReader& mem, bool* foreignLogged) const;
};

// The state of one VtSlotPair hook: the hooked device and its vtable, d3d9's entry points of both slots, whether the
// thunks are written and whether a foreign hook was logged. Each device-hook module owns one and passes its pair.
struct VtHook {
    void** vt = nullptr;
    void* dev = nullptr;
    SlotValues orig{};
    volatile bool installed = false;
    bool foreignLogged = false;  // once per run: Uninstall keeps it

    // Starts an install on `device`. For VtInstall::New it saves the device, its vtable and both slots' entry
    // points; the caller then sets up its own state and calls Finish.
    VtInstall Begin(const VtSlotPair& slots, void* device);
    // Writes the thunks; on failure forgets the device and returns false.
    bool Finish(const VtSlotPair& slots);
    // Worker: VtSlotPair::Recheck while installed.
    void Recheck(const VtSlotPair& slots, const RsxrMemReader& mem);
    // Tests: restores both slots and forgets the device.
    void Uninstall(const VtSlotPair& slots);
};
}  // namespace rsxrd3d
