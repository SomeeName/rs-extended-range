#include "d3d/hookutil.h"
#include "d3d/sehread.h"
#include "d3d/texlist.h"
#include "platform/log.h"
#include "platform/patch.h"
#include <windows.h>
#include <cstdarg>
#include <cstdio>

namespace rsxrd3d {
void LogQuiet(const char* fmt, ...) {
    char buf[512];
    va_list ap;

    va_start(ap, fmt);
    std::vsnprintf(buf, sizeof buf, fmt, ap);
    va_end(ap);

    try {
        RsxrLog("%s", buf);
    } catch (...) {
    }
}

void ModuleName(const void* a, char* out, size_t n) {
    HMODULE m = nullptr;
    char path[MAX_PATH] = {};

    if (!a ||
        !GetModuleHandleExA(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
                            static_cast<LPCSTR>(a), &m) ||
        !GetModuleFileNameA(m, path, MAX_PATH)) {
        std::snprintf(out, n, "no module");
        return;
    }

    const char* base = path;

    for (const char* p = path; *p; ++p) {
        if (*p == '\\' || *p == '/') {
            base = p + 1;
        }
    }

    std::snprintf(out, n, "%s", base);
}

namespace {
uintptr_t SlotAddr(void* const* vt, unsigned slot) {
    return reinterpret_cast<uintptr_t>(&vt[slot]);
}

// Like Rsxr_WritePtrPair for one slot. On failure the old value goes back, so the slot never looks hooked.
bool WriteOne(uintptr_t at, uintptr_t value) {
    uintptr_t old = 0;
    const RsxrWriteResult wrote = Rsxr_WritePtrAtomic(at, value, &old);

    if (!wrote && wrote.written) {
        Rsxr_WritePtrAtomic(at, old, nullptr);
    }

    return wrote;
}

// The table's memory may belong to something else by now, so only our own thunk is replaced.
void RestoreOne(uintptr_t at, uintptr_t thunk, uintptr_t orig) {
    uintptr_t now = 0;

    if (RsxrSehReader{}.Read(at, &now, sizeof now) && now == thunk) {
        Rsxr_WritePtrAtomic(at, orig, nullptr);
    }
}
}  // namespace

bool VtSlotPair::Ours(void* const* vt) const {
    return reinterpret_cast<uintptr_t>(vt[lo]) == thunk.lo &&
           (Single() || reinterpret_cast<uintptr_t>(vt[lo + 1]) == thunk.hi);
}

VtInstall VtSlotPair::Precheck(const void* device, void* const* vt, bool installed, const void* hookedVt) const {
    if (Ours(vt)) {
        return VtInstall::Done;
    }

    if (installed) {
        LogQuiet("%s: device %p has another vtable %p (hooked %p): not hooked", tag, device,
                 static_cast<const void*>(vt), hookedVt);
        return VtInstall::Refused;
    }

    return VtInstall::New;
}

bool VtSlotPair::Write(const void* device, void** vt) const {
    unsigned failed = 0;

    if (Single() ? WriteOne(SlotAddr(vt, lo), thunk.lo)
                 : Rsxr_WritePtrPair(SlotAddr(vt, lo), thunk.lo, thunk.hi, &failed)) {
        return true;
    }

    LogQuiet("%s: device %p vtable %p: cannot write slot %u - not hooked", tag, device, static_cast<const void*>(vt),
             lo + failed);

    return false;
}

void VtSlotPair::Restore(void** vt, SlotValues orig) const {
    if (!Single()) {
        RestoreOne(SlotAddr(vt, lo + 1), thunk.hi, orig.hi);
    }
    RestoreOne(SlotAddr(vt, lo), thunk.lo, orig.lo);
}

void VtSlotPair::Recheck(const void* device, void** vt, SlotValues orig, const RsxrMemReader& mem,
                         bool* foreignLogged) const {
    uintptr_t slots[2] = {};
    if (!mem.Read(SlotAddr(vt, lo), slots, Single() ? sizeof slots[0] : sizeof slots)) {
        return;
    }

    if (slots[0] == thunk.lo && slots[1] == thunk.hi) {
        return;
    }

    if ((slots[0] == orig.lo || slots[0] == thunk.lo) && (slots[1] == orig.hi || slots[1] == thunk.hi)) {
        const bool ok = Write(device, vt);

        if (Single()) {
            LogQuiet("%s: device %p: slot %u was reset to d3d9's entry point - %s", tag, device, lo,
                     ok ? "hooked again" : "re-hook FAILED");
        } else {
            LogQuiet("%s: device %p: slots %u/%u were reset to d3d9's entry points - %s", tag, device, lo, lo + 1,
                     ok ? "hooked again" : "re-hook FAILED");
        }
        return;
    }

    if (!*foreignLogged) {
        *foreignLogged = true;

        if (Single()) {
            LogQuiet("%s: device %p: slot %u now %08X (not ours, not d3d9's): left alone", tag, device, lo,
                     unsigned(slots[0]));
        } else {
            LogQuiet("%s: device %p: slots %u/%u now %08X/%08X (not ours, not d3d9's): left alone", tag, device, lo,
                     lo + 1, unsigned(slots[0]), unsigned(slots[1]));
        }
    }
}

VtInstall VtHook::Begin(const VtSlotPair& slots, void* device) {
    void** const table = *static_cast<void***>(device);
    const VtInstall start = slots.Precheck(device, table, installed, vt);
    if (start != VtInstall::New) {
        return start;
    }

    orig = {reinterpret_cast<uintptr_t>(table[slots.lo]),
            slots.Single() ? 0 : reinterpret_cast<uintptr_t>(table[slots.lo + 1])};
    dev = device;
    vt = table;

    return start;
}

bool VtHook::Finish(const VtSlotPair& slots) {
    if (!slots.Write(dev, vt)) {
        dev = nullptr;
        vt = nullptr;
        return false;
    }

    installed = true;

    return true;
}

void VtHook::Recheck(const VtSlotPair& slots, const RsxrMemReader& mem) {
    if (!installed || !vt) {
        return;
    }

    slots.Recheck(dev, vt, orig, mem, &foreignLogged);
}

void VtHook::Uninstall(const VtSlotPair& slots) {
    if (vt) {
        slots.Restore(vt, orig);
    }

    vt = nullptr;
    dev = nullptr;
    orig = {};
    installed = false;
}
}  // namespace rsxrd3d
