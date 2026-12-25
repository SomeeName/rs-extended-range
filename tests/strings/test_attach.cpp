#include "features/spacing/spacing.h"
#include "features/strings/strings.h"
#include "model/instrument.h"
#include "platform/seh.h"
#include "test.h"
#include "testutil.h"
#include <windows.h>

namespace {
unsigned g_calls = 0, g_faultAt = 0;

uint32_t __cdecl Attach(uint32_t s, float* out) {
    if (++g_calls == g_faultAt) {
        RaiseException(EXCEPTION_ACCESS_VIOLATION, 0, 0, nullptr);
    }

    out[0] = out[1] = 0.0f;
    out[2] = float(s);

    return 1;
}

bool AttachFaults(uint8_t* info, float* out) {
    __try {
        RsxrGs_AttachSpaced(info, 0, out);
    } __except (Rsxr_FaultFilter(GetExceptionCode())) {
        return true;
    }

    return false;
}
}  // namespace

TEST(strings_spacing_recovers_after_an_attach_fault) {
    const uintptr_t savedAttach = g_rsxr_fn_attach;
    const float savedSpacing = g_rsxr_spacing[2];
    uint8_t info[rsxrgs::kInfoSize] = {1};
    float out[3] = {};

    info[rsxr::kInfoStrings] = 7;
    g_rsxr_fn_attach = uintptr_t(&Attach);
    g_rsxr_spacing[2] = 2.0f;

    for (unsigned faultAt : {1u, 2u, 4u}) {
        g_calls = 0;
        g_faultAt = faultAt;
        CHECK(AttachFaults(info, out));
        g_calls = 0;
        g_faultAt = 0;
        CHECK_EQ(RsxrGs_AttachSpaced(info, 0, out), 1);
        CHECK_EQ(g_calls, 4u);
        CHECK_EQ(out[2], -2.5f);
    }

    RsxrSpacing_Forget(info);
    g_rsxr_fn_attach = savedAttach;
    g_rsxr_spacing[2] = savedSpacing;
}

namespace {
// The stock rows of a guitar run downwards from string 0 at 5.
uint32_t __cdecl StockRows(uint32_t s, float* out) {
    out[0] = 7.0f;
    out[1] = 0.0f;
    out[2] = 5.0f - float(s);

    return s < 6;
}
}  // namespace

// Strings 6 and 7 continue the spacing past string 0, whose neighbor they are.
TEST(strings_spacing_places_the_added_strings_next_to_string_0) {
    rsxrtest::Restore restoreAttach(g_rsxr_fn_attach);
    rsxrtest::Restore restore7(g_rsxr_spacing[2]), restore8(g_rsxr_spacing[3]);
    uint8_t info[rsxrgs::kInfoSize] = {1};

    g_rsxr_fn_attach = uintptr_t(&StockRows);
    g_rsxr_spacing[2] = 2.0f;
    g_rsxr_spacing[3] = 0.5f;

    for (const uint8_t n : {uint8_t(7), uint8_t(8)}) {
        const float spacing = n == 7 ? 2.0f : 0.5f;

        info[rsxr::kInfoStrings] = n;

        for (uint32_t s = 0; s < n; ++s) {
            float out[3] = {};
            // The rows scale about the center of the stock rows at 2.5. Slot 6 is one row above string 0, slot 7 two.
            const float row = s < 6 ? 2.5f - float(s) : float(s) - 2.5f;

            CHECK_EQ(RsxrGs_AttachSpaced(info, s, out), 1);
            CHECK_EQ(out[0], 7.0f);
            CHECK_EQ(out[2], 2.5f + spacing * row);
        }
    }

    RsxrSpacing_Forget(info);
}
