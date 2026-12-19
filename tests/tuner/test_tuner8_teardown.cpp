// The tuner teardown hook TU8TD (issue #583), apart from test_tuner8.cpp for its size.
#include "bytes.h"
#include "features/strings/strings.h"
#include "features/tuner/hooks.h"
#include "features/tuner/state.h"
#include "model/instrument.h"
#include "model/switches.h"
#include "test.h"
#include "testutil.h"
#include <cstdint>

extern "C" void __cdecl Rsxr_Mid_TU8TD(RsxrMid::Context& c);

namespace {
using rsxrtest::Put;

// A session whose guitar has a native GuitarStrings and InstrumentInfo (the checks of RsxrTuner8_Use).
struct Objects {
    rsxrtest::Restore<uintptr_t> strings{g_rsxr_native_strings};
    uint8_t session[0x278]{}, guitar[0x38]{}, owner[0x38]{};
    uint8_t gs[rsxrgs::kGsSize]{}, info[rsxrgs::kInfoSize]{};

    Objects() {
        Put(session, rsxrtu::kGuitar, guitar);
        Put(guitar, rsxr::kGuitarStrings, gs);
        Put(guitar, rsxr::kGuitarInfo, info);
        Put(gs, 0, owner);
        Put(owner, rsxr::kGuitarInfo, info);
        Put(gs, rsxrgs::kInfo, info);
        Put(gs, rsxrgs::kGuitar, guitar);
        Put(gs, rsxrgs::kMarkerOff, rsxrgs::kMarker);
        Put(gs, rsxrgs::kMagicOff, rsxrgs::kMagic);
        Put(info, rsxrgs::kInfoMagicOff, rsxrgs::kInfoMagic);
        info[rsxrgs::kInfoActive] = rsxrgs::kCapacity;
        info[rsxrgs::kInfoLoaded] = rsxrgs::kCapacity;
    }
};
}  // namespace

// Issue #583: the tuner teardown 0x5AF080 clears the highlight of the stock count's strings only. TU8TD clears it on
// the extra native strings (guitar 6 / 7, bass 4 / 5) that have an entity, and leaves every other string to the game.
TEST(tuner8_teardown_clears_the_extra_strings_highlight) {
    Objects o;
    constexpr int kObjSize = 0x110;
    uint8_t objs[rsxrgs::kCapacity][kObjSize]{};
    uint8_t entity[4]{};
    RsxrMid::Context c{};

    g_rsxr_native_strings = 1;
    auto reset = [&](int withoutEntity) {
        for (int s = 0; s < rsxrgs::kCapacity; ++s) {
            Put(o.gs, rsxrgs::kMain + 4 * s, objs[s]);
            Put(objs[s], rsxrgs::kObjEntity, s == withoutEntity ? nullptr : entity);
            objs[s][rsxrgs::kObjHighlight] = 1;
        }
    };

    reset(7);
    c.esi = uint32_t(uintptr_t(o.session));
    Rsxr_Mid_TU8TD(c);

    for (int s = 0; s < 6; ++s) {
        CHECK_EQ(objs[s][rsxrgs::kObjHighlight], 1);  // the game's own loop clears these
    }

    CHECK_EQ(objs[6][rsxrgs::kObjHighlight], 0);
    CHECK_EQ(objs[7][rsxrgs::kObjHighlight], 1);  // no entity: not a loaded string
    CHECK_EQ(c.jump, 0u);                         // the replay runs

    reset(-1);
    o.info[rsxr::kInfoKind] = rsxr::kKindBass;
    RsxrTuner8_ClearExtraHighlights(o.session);
    CHECK_EQ(objs[3][rsxrgs::kObjHighlight], 1);
    CHECK_EQ(objs[4][rsxrgs::kObjHighlight], 0);
    CHECK_EQ(objs[5][rsxrgs::kObjHighlight], 0);
    CHECK_EQ(objs[6][rsxrgs::kObjHighlight], 1);  // past the bass slots

    reset(-1);
    Put(o.gs, rsxrgs::kMarkerOff, uint16_t(0));  // a stock GuitarStrings: nothing to do
    RsxrTuner8_ClearExtraHighlights(o.session);
    CHECK_EQ(objs[4][rsxrgs::kObjHighlight], 1);
    CHECK_EQ(objs[6][rsxrgs::kObjHighlight], 1);
    RsxrTuner8_ClearExtraHighlights(nullptr);
}
