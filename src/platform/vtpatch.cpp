#include "platform/vtpatch.h"
#include "platform/protect.h"
#include <windows.h>

namespace {
SRWLOCK g_slotsLock = SRWLOCK_INIT;

bool PatchSlotLocked(RsxrVtSlot* slots, size_t n, void** vt, int index, void* hook) {
    for (size_t i = 0; i < n; ++i) {
        if (slots[i].vt == vt) {
            return true;
        }

        if (!slots[i].vt) {
            DWORD old = 0;
            if (!Rsxr_Protect(&vt[index], sizeof(void*), PAGE_READWRITE, &old)) {
                return false;
            }

            slots[i].orig = vt[index];
            slots[i].vt = vt;
            InterlockedExchangePointer(&vt[index], hook);
            Rsxr_Protect(&vt[index], sizeof(void*), old, &old);
            return true;
        }
    }

    return false;
}
}  // namespace

void* RsxrVt_Orig(const RsxrVtSlot* slots, size_t n, void** vt) {
    AcquireSRWLockShared(&g_slotsLock);
    void* orig = nullptr;

    for (size_t i = 0; i < n; ++i) {
        if (slots[i].vt == vt) {
            orig = slots[i].orig;
            break;
        }
    }

    ReleaseSRWLockShared(&g_slotsLock);

    return orig;
}

bool RsxrVt_Patch(RsxrVtSlot* slots, size_t n, void** vt, int index, void* hook) {
    AcquireSRWLockExclusive(&g_slotsLock);
    const bool ok = PatchSlotLocked(slots, n, vt, index, hook);

    ReleaseSRWLockExclusive(&g_slotsLock);

    return ok;
}
