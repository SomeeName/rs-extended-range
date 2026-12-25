#pragma once
#include <cstddef>

// Single vtable slots patched once per vtable, for interfaces whose objects share one vtable, like DirectInput. Each
// table records the vtables patched at one slot index and their old pointers. One lock guards all tables.
struct RsxrVtSlot {
    void** vt;
    void* orig;
};

// The pointer the slot held in `vt` before it was patched, or null.
void* RsxrVt_Orig(const RsxrVtSlot* slots, size_t n, void** vt);

// Replaces vt[index] with `hook` once per vtable and records the old pointer. False when the table is full or the
// protection change fails.
bool RsxrVt_Patch(RsxrVtSlot* slots, size_t n, void** vt, int index, void* hook);

template <size_t N>
void* RsxrVt_Orig(const RsxrVtSlot (&slots)[N], void** vt) {
    return RsxrVt_Orig(slots, N, vt);
}

template <size_t N>
bool RsxrVt_Patch(RsxrVtSlot (&slots)[N], void** vt, int index, void* hook) {
    return RsxrVt_Patch(slots, N, vt, index, hook);
}
