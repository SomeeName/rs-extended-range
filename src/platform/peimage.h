#pragma once
#include <windows.h>
#include <cstdint>
#include <cstring>

// PE header helpers for a module mapped as an image or a raw PE file in memory. The unchecked ones trust the image;
// the caller decides whether to check signatures or to read under SEH.

// The NT headers of `image`, found through the DOS header's e_lfanew. No signature check.
inline const IMAGE_NT_HEADERS32* RsxrPe_Nt(const void* image) {
    const auto dos = static_cast<const IMAGE_DOS_HEADER*>(image);

    return reinterpret_cast<const IMAGE_NT_HEADERS32*>(static_cast<const uint8_t*>(image) + dos->e_lfanew);
}

// The NT headers of `image` when both the DOS and the NT signature match, else nullptr. The reads are not guarded, so a
// caller that may see unmapped memory wraps the call in __try.
inline const IMAGE_NT_HEADERS32* RsxrPe_CheckedNt(const void* image) {
    if (static_cast<const IMAGE_DOS_HEADER*>(image)->e_magic != IMAGE_DOS_SIGNATURE) {
        return nullptr;
    }

    const IMAGE_NT_HEADERS32* nt = RsxrPe_Nt(image);

    return nt->Signature == IMAGE_NT_SIGNATURE ? nt : nullptr;
}

// One past the last byte of a loaded image: its base plus SizeOfImage. No signature check.
inline uintptr_t RsxrPe_ImageEnd(const void* image) {
    return reinterpret_cast<uintptr_t>(image) + RsxrPe_Nt(image)->OptionalHeader.SizeOfImage;
}

// The section header whose name is `name` (at most 8 characters, compared with its terminating zero when shorter), or
// nullptr. No signature check.
inline const IMAGE_SECTION_HEADER* RsxrPe_FindSection(const void* image, const char* name) {
    const IMAGE_NT_HEADERS32* nt = RsxrPe_Nt(image);
    const IMAGE_SECTION_HEADER* sec = IMAGE_FIRST_SECTION(nt);
    const size_t len = std::strlen(name);
    const size_t cmp = len < IMAGE_SIZEOF_SHORT_NAME ? len + 1 : IMAGE_SIZEOF_SHORT_NAME;

    for (WORD i = 0; i < nt->FileHeader.NumberOfSections; ++i) {
        if (std::memcmp(sec[i].Name, name, cmp) == 0) {
            return &sec[i];
        }
    }

    return nullptr;
}

// [*lo, *hi) = the image at `base` as loaded, with both headers copied through `read(address, out, size)` (a fault-safe
// reader that returns false when it cannot read) and both signatures checked. False if a read or a check fails.
template <class Read>
bool RsxrPe_ImageRangeRead(uintptr_t base, Read&& read, uintptr_t* lo, uintptr_t* hi) {
    IMAGE_DOS_HEADER dos{};
    IMAGE_NT_HEADERS32 nt{};
    if (!read(base, &dos, sizeof dos) || dos.e_magic != IMAGE_DOS_SIGNATURE) {
        return false;
    }
    if (!read(base + uint32_t(dos.e_lfanew), &nt, sizeof nt) || nt.Signature != IMAGE_NT_SIGNATURE) {
        return false;
    }

    *lo = base;
    *hi = base + nt.OptionalHeader.SizeOfImage;

    return true;
}
