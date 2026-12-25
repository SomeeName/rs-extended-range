#include "d3d/hookutil.h"
#include "d3d/texlist.h"
#include "platform/protect.h"
#include "test.h"
#include <windows.h>
#include <cstring>

namespace {
struct Slots : RsxrMemReader {
    uintptr_t values[2] = {0x1000, 0x2000};

    bool Read(uintptr_t, void* out, size_t n) const override {
        if (n != sizeof values) {
            return false;
        }

        std::memcpy(out, values, n);

        return true;
    }
};
}  // namespace

TEST(d3d_recheck_rolls_back_when_the_second_slot_write_fails) {
    SYSTEM_INFO info{};

    GetSystemInfo(&info);
    auto* pages = static_cast<uint8_t*>(VirtualAlloc(nullptr, 2 * info.dwPageSize, MEM_RESERVE, PAGE_NOACCESS));

    CHECK(pages != nullptr);
    if (!pages) {
        return;
    }

    CHECK(VirtualAlloc(pages, info.dwPageSize, MEM_COMMIT, PAGE_READWRITE) == pages);
    auto** vt = reinterpret_cast<void**>(pages + info.dwPageSize - sizeof(void*));
    Slots mem;
    const rsxrd3d::VtSlotPair slots{"test", 0, {0x3000, 0x4000}};
    bool foreign = false;

    vt[0] = reinterpret_cast<void*>(mem.values[0]);
    slots.Recheck(nullptr, vt, {mem.values[0], mem.values[1]}, mem, &foreign);
    CHECK(vt[0] == reinterpret_cast<void*>(mem.values[0]));
    CHECK(!foreign);
    // Once the second slot becomes writable, the same check must recover.
    CHECK(VirtualAlloc(pages + info.dwPageSize, info.dwPageSize, MEM_COMMIT, PAGE_READWRITE) ==
          pages + info.dwPageSize);
    vt[1] = reinterpret_cast<void*>(mem.values[1]);
    slots.Recheck(nullptr, vt, {mem.values[0], mem.values[1]}, mem, &foreign);
    CHECK(slots.Ours(vt));
    CHECK(VirtualFree(pages, 0, MEM_RELEASE));
}

TEST(d3d_vt_hook_installs_rechecks_and_uninstalls_one_device) {
    auto** vt = static_cast<void**>(VirtualAlloc(nullptr, 4096, MEM_COMMIT | MEM_RESERVE, PAGE_READWRITE));

    CHECK(vt != nullptr);
    if (!vt) {
        return;
    }

    void** otherVt = vt + 8;
    void* device = &vt;  // a device is a pointer to its vtable
    void* other = &otherVt;
    const rsxrd3d::VtSlotPair slots{"test", 2, {0x3000, 0x4000}};
    Slots mem;
    rsxrd3d::VtHook hook;

    vt[2] = reinterpret_cast<void*>(mem.values[0]);
    vt[3] = reinterpret_cast<void*>(mem.values[1]);
    CHECK(hook.Begin(slots, device) == rsxrd3d::VtInstall::New);
    CHECK(hook.orig.lo == mem.values[0] && hook.orig.hi == mem.values[1]);
    CHECK(hook.Finish(slots));
    CHECK(hook.installed && hook.dev == device && hook.vt == vt);
    CHECK(slots.Ours(vt));
    CHECK(hook.Begin(slots, device) == rsxrd3d::VtInstall::Done);
    CHECK(hook.Begin(slots, other) == rsxrd3d::VtInstall::Refused);
    // The reader reports d3d9's entry points, so the slots are written again.
    vt[2] = reinterpret_cast<void*>(mem.values[0]);
    vt[3] = reinterpret_cast<void*>(mem.values[1]);
    hook.Recheck(slots, mem);
    CHECK(slots.Ours(vt));
    CHECK(!hook.foreignLogged);
    hook.Uninstall(slots);
    CHECK(vt[2] == reinterpret_cast<void*>(mem.values[0]) && vt[3] == reinterpret_cast<void*>(mem.values[1]));
    CHECK(!hook.installed && !hook.dev && !hook.vt);
    CHECK(VirtualFree(vt, 0, MEM_RELEASE));
}

// The page can't be made read-only again after the write. The slot must not look hooked, or the next install would
// report success without knowing the device.
TEST(d3d_single_slot_write_is_undone_when_its_protection_stays_open) {
    auto** vt = static_cast<void**>(VirtualAlloc(nullptr, 4096, MEM_COMMIT | MEM_RESERVE, PAGE_READWRITE));

    CHECK(vt != nullptr);
    if (!vt) {
        return;
    }

    void* device = &vt;
    void* const original = reinterpret_cast<void*>(0x1000);
    const rsxrd3d::VtSlotPair slots{"test", 2, {0x3000, 0}};
    const uintptr_t at = reinterpret_cast<uintptr_t>(&vt[2]);
    rsxrd3d::VtHook hook;
    DWORD old = 0;

    vt[2] = original;
    CHECK(VirtualProtect(vt, 4096, PAGE_READONLY, &old));
    CHECK(hook.Begin(slots, device) == rsxrd3d::VtInstall::New);
    Rsxr_ProtectInjectFailure(at, at + sizeof(uintptr_t), PAGE_READONLY);
    CHECK(!hook.Finish(slots));
    Rsxr_ProtectInjectFailure(0, 0);
    CHECK(vt[2] == original);
    CHECK(!hook.installed && !hook.dev);
    CHECK(hook.Begin(slots, device) == rsxrd3d::VtInstall::New);  // so the next round really hooks it
    CHECK(hook.Finish(slots));
    CHECK(hook.installed && hook.dev == device);
    CHECK(VirtualFree(vt, 0, MEM_RELEASE));
}

TEST(d3d_restore_leaves_slots_that_are_not_ours_alone) {
    auto** vt = static_cast<void**>(VirtualAlloc(nullptr, 4096, MEM_COMMIT | MEM_RESERVE, PAGE_READWRITE));

    CHECK(vt != nullptr);
    if (!vt) {
        return;
    }

    const rsxrd3d::VtSlotPair pair{"test", 0, {0x3000, 0x4000}}, single{"test", 4, {0x3000, 0}};
    void* const foreign = reinterpret_cast<void*>(0x5000);

    CHECK(pair.Write(nullptr, vt) && single.Write(nullptr, vt));
    vt[1] = foreign;
    vt[4] = foreign;
    pair.Restore(vt, {0x1000, 0x2000});
    single.Restore(vt, {0x1000, 0});
    CHECK(vt[0] == reinterpret_cast<void*>(0x1000));
    CHECK(vt[1] == foreign);
    CHECK(vt[4] == foreign);

    DWORD old = 0;

    CHECK(VirtualProtect(vt, 4096, PAGE_NOACCESS, &old));
    pair.Restore(vt, {0x1000, 0x2000});  // memory that can't be read is no reason to fault
    CHECK(VirtualFree(vt, 0, MEM_RELEASE));
}
