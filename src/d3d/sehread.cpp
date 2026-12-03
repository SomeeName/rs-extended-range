#include "d3d/sehread.h"
#include "platform/peimage.h"
#include "platform/seh.h"
#include <cstring>

bool RsxrSehReader::Read(uintptr_t a, void* out, size_t n) const {
    if (a < 0x10000 || a + n < a) {
        return false;
    }

    __try {
        std::memcpy(out, reinterpret_cast<const void*>(a), n);
        return true;
    } __except (Rsxr_FaultFilter(GetExceptionCode())) {
        return false;
    }
}

bool Rsxr_ImageRange(HMODULE mod, uintptr_t* lo, uintptr_t* hi) {
    if (!mod) {
        return false;
    }

    const RsxrSehReader mem{};
    const auto read = [&mem](uintptr_t a, void* out, size_t n) {
        return mem.Read(a, out, n);
    };

    return RsxrPe_ImageRangeRead(reinterpret_cast<uintptr_t>(mod), read, lo, hi);
}
