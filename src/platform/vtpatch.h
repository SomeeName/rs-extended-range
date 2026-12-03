#pragma once
#include <cstddef>

// Single vtable slots patched once per vtable, for interfaces whose objects share one vtable (the DirectInput hooks
// in dinput_wrap.cpp). Each table of RsxrVtSlot entries records the vtables patched at one slot index and the
// pointer each one held before. One lock guards all tables.
struct RsxrVtSlot {
    void** vt;
    void* orig;
};

// The pointer that slot held in `vt` before it was patched through `slots` (`n` entries), or null.
void* RsxrVt_Orig(const RsxrVtSlot* slots, size_t n, void** vt);

// Replaces vt[index] with `hook` once per vtable and records the old pointer in `slots`. Returns true when the
// vtable was patched before or is patched now, and false when the table is full or the protection change fails.
bool RsxrVt_Patch(RsxrVtSlot* slots, size_t n, void** vt, int index, void* hook);

template <size_t N>
void* RsxrVt_Orig(const RsxrVtSlot (&slots)[N], void** vt) {
    return RsxrVt_Orig(slots, N, vt);
}

template <size_t N>
bool RsxrVt_Patch(RsxrVtSlot (&slots)[N], void** vt, int index, void* hook) {
    return RsxrVt_Patch(slots, N, vt, index, hook);
}
