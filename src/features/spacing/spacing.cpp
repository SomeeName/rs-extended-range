// The spacing factor each instrument was built with. RsxrGs_AttachSpaced records it.
#include "features/spacing/spacing.h"
#include "model/slots.h"
#include <windows.h>

namespace {
constexpr int kSlots = int(rsxr::kStringCapacity);

struct Entry {
    const uint8_t* info;
    float k;
};

Entry g_entries[kSlots] = {};
unsigned g_next = 0;
SRWLOCK g_lock = SRWLOCK_INIT;
volatile bool g_any = false;  // a factor was recorded, so with stock spacing no reader takes the lock
}  // namespace

void RsxrSpacing_Record(const uint8_t* info, float k) {
    if (!info) {
        return;
    }

    AcquireSRWLockExclusive(&g_lock);

    for (Entry& e : g_entries) {
        if (e.info == info) {
            e.k = k;
            ReleaseSRWLockExclusive(&g_lock);
            return;
        }
    }

    Entry& e = g_entries[g_next++ % kSlots];

    e = {info, k};
    g_any = true;
    ReleaseSRWLockExclusive(&g_lock);
}

void RsxrSpacing_Forget(const uint8_t* info) {
    if (!info) {
        return;
    }

    AcquireSRWLockExclusive(&g_lock);

    for (Entry& e : g_entries) {
        if (e.info == info) {
            e.k = 1.0f;
        }
    }

    ReleaseSRWLockExclusive(&g_lock);
}

float RsxrSpacing_Factor(const uint8_t* info) {
    if (!info || !g_any) {
        return 1.0f;
    }

    float k = 1.0f;

    AcquireSRWLockShared(&g_lock);

    for (const Entry& e : g_entries) {
        if (e.info == info) {
            k = e.k;
            break;
        }
    }

    ReleaseSRWLockShared(&g_lock);

    return k;
}
