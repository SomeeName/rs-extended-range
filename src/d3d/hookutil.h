#pragma once
#include <cstddef>
#include <cstdint>

struct RsxrMemReader;  // d3d/texlist.h

// Helpers shared by the device-hook modules. Logging that can't throw into a hook, the module owning an address, and
// the one- or two-slot vtable hook.
namespace rsxrd3d {
// RsxrLog that never throws into the hook.
void LogQuiet(const char* fmt, ...);
void ModuleName(const void* addr, char* out, size_t n);

// One value per slot of a VtSlotPair. hi = 0 hooks slot `lo` alone.
struct SlotValues {
    uintptr_t lo, hi;
};

enum class VtInstall {
    New,      // save the originals and write the thunks
    Done,     // our thunks are already in
    Refused,  // another vtable is already hooked
};

// Two neighboring device vtable slots patched with our hot-patchable thunks. `lo` is written first and restored last.
// `orig` holds d3d9's entry points. With thunk.hi == 0 only slot `lo` is hooked.
struct VtSlotPair {
    const char* tag;
    unsigned lo;
    SlotValues thunk;

    bool Single() const { return thunk.hi == 0; }

    bool Ours(void* const* vt) const;
    // The checks every install starts with.
    VtInstall Precheck(const void* device, void* const* vt, bool installed, const void* hookedVt) const;
    // Writes the thunks. Puts changed slots back and logs if an exchange or protection cleanup fails.
    bool Write(const void* device, void** vt) const;
    // Puts the entry points back into the slots that still hold our thunks.
    void Restore(void** vt, SlotValues orig) const;
    // Repairs pairs that hold only originals and our thunks. Logs once when another module took them.
    void Recheck(const void* device, void** vt, SlotValues orig, const RsxrMemReader& mem, bool* foreignLogged) const;
};

// The state of one VtSlotPair hook. Each device-hook module owns one.
struct VtHook {
    void** vt = nullptr;
    void* dev = nullptr;
    SlotValues orig{};
    volatile bool installed = false;
    bool foreignLogged = false;  // once per run, Uninstall keeps it

    // Starts an install on `device`. For VtInstall::New it saves the device, vtable and entry points, and the caller
    // calls Finish after its own setup.
    VtInstall Begin(const VtSlotPair& slots, void* device);
    // Writes the thunks. On failure it forgets the device.
    bool Finish(const VtSlotPair& slots);
    void Recheck(const VtSlotPair& slots, const RsxrMemReader& mem);
    // Tests. Restores the slots and forgets the device.
    void Uninstall(const VtSlotPair& slots);
};
}  // namespace rsxrd3d
