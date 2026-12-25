#pragma once
// A stand-in for MSVCR100's _msize and an empty registry of tailed allocations.
#include "features/pitch/pitch.h"
#include "testutil.h"
#include <cstddef>
#include <cstdint>

namespace rsxrtest {
inline size_t g_fakeSize = 0;

inline size_t __cdecl FakeMsize(void*) {
    return g_fakeSize;
}

// Every block has `size` bytes while the scope lives.
struct MsizeScope {
    Restore<uintptr_t> restore{g_rsxr_fn_msize};

    explicit MsizeScope(size_t size) {
        g_fakeSize = size;
        g_rsxr_fn_msize = reinterpret_cast<uintptr_t>(&FakeMsize);
    }
};

struct TailedScope {
    TailedScope() { RsxrPitch_ClearTailed(); }

    ~TailedScope() { RsxrPitch_ClearTailed(); }
};
}  // namespace rsxrtest
