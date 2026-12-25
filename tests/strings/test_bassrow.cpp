#include "features/strings/hooks.h"
#include "model/slots.h"
#include "test.h"
#include "testutil.h"
#include <cstdint>

// GRM4, the atlas row 0x541880 gives a bass string's glow and dimming mesh. The game's table has rows for four strings.
TEST(strings_bass_meshes_five_and_six_use_the_e_and_g_rows) {
    rsxrtest::Restore resume(g_rsxr_resume_GRM4);
    uint32_t frame[5] = {};

    g_rsxr_resume_GRM4 = 0x541EE3;

    for (uint32_t s = 0; s < rsxr::kStringCapacity; ++s) {
        RsxrMid::Context c = {};
        alignas(16) uint8_t fpu[0x210] = {};

        *reinterpret_cast<uint16_t*>(fpu) = RsxrMid::kThunkFcw;
        frame[4] = 4 * s;
        c.ebp = uint32_t(uintptr_t(frame));
        c.fpu = uint32_t(uintptr_t(fpu));
        Rsxr_Mid_GRM4(c);
        const bool added = s >= rsxr::kStockBassStrings && s < rsxr::kPlayableBassStrings;

        CHECK_EQ(c.jump, added ? 0x541EE3u : 0u);  // 0 replays the stock load
        CHECK_EQ(c.HasSt0(), added);

        if (added) {
            CHECK_EQ(c.ecx, 4 * s);
            CHECK_EQ(float(c.St0()), s == 4 ? 0.0f : 0.3f);
        }
    }
}
