#include "bytes.h"
#include "features/pitch/pitch.h"
#include "features/tuner/hooks.h"
#include "features/tuner/tuner.h"
#include "model/instrument.h"
#include "test.h"
#include "testutil.h"

namespace {
using rsxrtest::Put;

uint8_t* g_detector = nullptr;

void* __fastcall FakeGetDetector(uint32_t, void*) {
    return g_detector;
}
}  // namespace

// The detector starts at the instrument's stock range. The tuner lowers it to the session's lowest string.
TEST(tuner8_low_range_covers_guitars_and_extended_basses) {
    struct Case {
        int instrument;
        uint8_t count;
        int stock, lowest, want;
    };

    rsxrtest::Restore restoreTuner(g_rsxr_native_tuner), restoreGet(g_rsxr_fn_getdet), restoreRange(g_rsxr_lowrange);
    uint8_t det[rsxrp::kDetStockSize]{}, input[0x10]{}, matcher[rsxrp::kMatStockSize]{};

    g_rsxr_native_tuner = 1;
    g_detector = det;
    g_rsxr_fn_getdet = reinterpret_cast<uintptr_t>(&FakeGetDetector);
    Put(det, rsxr::kDetOwner, input);
    Put(input, rsxr::kInputMatcher, matcher);
    Put(matcher, rsxr::kMatcherDetector, det);

    for (const Case c : {Case{1, 7, 40, 33, 33}, Case{rsxr::kKindBass, 5, 28, 23, 23},
                         Case{rsxr::kKindBass, 4, 28, 26, 28}}) {  // a stock bass keeps the game's range
        for (const uintptr_t on : {uintptr_t(1), uintptr_t(0)}) {
            uint8_t s[rsxrtu::kSessionSize]{};

            g_rsxr_lowrange = on;
            RsxrTuner8_InitSession(s);
            Put(s, rsxrtu::kMagicOff, uint32_t(rsxrtu::kMagic));
            Put(s, rsxrtu::kNative, uint8_t(1));
            Put(s, rsxrtu::kCount, uint8_t(c.count));
            Put(s, rsxrtu::kTuned, uint8_t(c.count));

            for (int i = 0; i < c.count; ++i) {
                Put(s, rsxrtu::kOpen + 4 * i, int32_t(c.lowest + 5 * i));
            }

            Put(det, rsxr::kDetInstrument, c.instrument);
            Put(det, rsxr::kDetLowestOpen, c.stock);
            RsxrTu8_OnSelect(s, 0);
            CHECK_EQ(rsxrtuner::UncheckedRead<int>(det, rsxr::kDetLowestOpen), on ? c.want : c.stock);
            RsxrTuner8_FreeSessionSize(s);
        }
    }
}
