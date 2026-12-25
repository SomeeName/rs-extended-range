#include "features/tuner/hooks.h"
#include "features/tuner/state.h"
#include "features/tuner/tuner.h"
#include "platform/settings.h"
#include "session_fixture.h"
#include "test.h"
#include "testutil.h"
#include <windows.h>
#include <cstring>

// The guitar wrong-instrument threshold is min(34, lowest open - 1). The native session computes its lowest open.
TEST(tuner_lowrange_threshold_follows_the_lowest_open_note) {
    CHECK_EQ(rsxrtuner::WrongThreshold(35), 34);  // B Standard 7 (B1), stock 34
    CHECK_EQ(rsxrtuner::WrongThreshold(33), 32);  // Drop A or A Standard, A1
    CHECK_EQ(rsxrtuner::WrongThreshold(31), 30);  // G Standard, G1
    CHECK_EQ(rsxrtuner::WrongThreshold(30), 29);  // 8-string F#1
    CHECK_EQ(rsxrtuner::WrongThreshold(40), 34);  // never above stock
}

// The tolerance base of strings 6 and 7 is their own standard open note, not the bass table.
TEST(tuner_tolerance_base_of_the_extra_strings_is_their_standard_note) {
    CHECK_EQ(rsxrtuner::ToleranceBase(6), 35);  // B1, not the bass E1 behind the table
    CHECK_EQ(rsxrtuner::ToleranceBase(7), 30);  // F#1, not the bass A1
    CHECK_EQ(rsxrtuner::ToleranceBase(0), 40);  // stock strings use the game's table
    CHECK_EQ(rsxrtuner::ToleranceBase(5), 64);
}

// TE1 and TE2. Only a key the target has can make the extra strings differ.
TEST(tuner_needed_when_only_an_extra_string_differs) {
    using rsxrtuner::ExtraKey;
    const ExtraKey none[4] = {};
    const ExtraKey b7[4] = {{}, {}, {true, 0}, {}};     // RsxrString6 = 0
    const ExtraKey a7[4] = {{}, {}, {true, -2}, {}};    // 7th string down to A
    const ExtraKey bass5[4] = {{true, 0}, {}, {}, {}};  // 5-string bass low B

    CHECK(!rsxrtuner::ExtrasDiffer(none, none));  // six-string songs, the stock compare decides
    CHECK(!rsxrtuner::ExtrasDiffer(b7, b7));
    CHECK(rsxrtuner::ExtrasDiffer(a7, b7));     // only the 7th string changed
    CHECK(rsxrtuner::ExtrasDiffer(b7, none));   // last tuned without a 7th string
    CHECK(!rsxrtuner::ExtrasDiffer(none, b7));  // a six-string song after a seven-string one
    CHECK(rsxrtuner::ExtrasDiffer(bass5, none));
}

TEST(tuner_bass_low_b_grey_unless_a_guitar_target_came_with_it) {
    CHECK(rsxrtuner::BassLowB(true, false, 0));        // single player extended bass
    CHECK(rsxrtuner::BassLowB(true, true, 60000));     // a bass song after a guitar song
    CHECK(!rsxrtuner::BassLowB(true, true, 3));        // co-op, the guitar's target read in the same burst
    CHECK(!rsxrtuner::BassLowB(false, false, 60000));  // a guitar or 4-string bass keeps slot 4 green
}

TEST(tuner_autotune_restarts_the_delay_when_the_selected_string_changes) {
    rsxrtest::Restore restore_auto(g_rsxr_tuner_auto);
    rsxrtest::Restore restore_slot(rsxrtuner::g_state.autos[0]);
    uint8_t session[rsxrtu::kStockSize] = {};
    auto& a = rsxrtuner::g_state.autos[0];
    const uint32_t oldTick = GetTickCount() - 30000;

    g_rsxr_tuner_auto = 30;
    a = rsxrtuner::Auto{session, oldTick, 6};
    rsxrtuner::UncheckedField<int>(session, rsxrtu::kCur) = 0;
    CHECK_EQ(Rsxr_TunerAutotune(session), 0u);
    CHECK_EQ(a.cur, 0);
    CHECK(a.tick != oldTick);
    CHECK_EQ(Rsxr_TunerAutotune(session), 0u);
    a.tick = GetTickCount() - 30000;
    CHECK_EQ(Rsxr_TunerAutotune(session), 1u);
    CHECK_EQ(Rsxr_TunerAutotune(session), 0u);
}

// The next session can get the address of a freed one.
TEST(tuner_autotune_starts_over_for_a_new_session_at_the_same_address) {
    rsxrtest::Switches save;
    rsxrtest::Restore restore_auto(g_rsxr_tuner_auto);
    rsxrtest::Restore restore_slot(rsxrtuner::g_state.autos[0]);
    rsxrtest::Session s;
    auto& a = rsxrtuner::g_state.autos[0];

    g_rsxr_tuner_auto = 30;
    a = rsxrtuner::Auto{s.b, GetTickCount() - 30000, 0};
    RsxrTuner8_FreeSessionSize(s.b);
    RsxrTuner8_InitSession(s.b);
    CHECK_EQ(Rsxr_TunerAutotune(s.b), 0u);
}

TEST(tuner_status_is_active_with_autotune_or_a_native_session_only) {
    rsxrtest::Switches save;
    rsxrtest::Restore restore_auto(g_rsxr_tuner_auto);
    const RsxrSetDef* def = nullptr;
    const int offs[6] = {}, extra[2] = {};

    for (int i = 0; i < kRsxrTunerSettings.count; ++i) {
        if (!std::strcmp(kRsxrTunerSettings.defs[i].id, "debug.tuner_autotune")) {
            def = &kRsxrTunerSettings.defs[i];
        }
    }

    CHECK(def != nullptr);
    if (!def) {
        return;
    }

    RsxrSetValue on, off;

    on.i = 5;
    off.i = 0;
    const auto active = [] {
        RsxrTunerStats st{};

        RsxrTuner_Stats(&st);

        return st.any;
    };

    def->apply(on);
    CHECK_EQ(g_rsxr_tuner_any, 1);
    CHECK(active());
    def->apply(off);
    CHECK(!active());

    rsxrtest::Session s;

    CHECK(RsxrTuner8_Apply(s.b, offs, 7, extra));
    def->apply(on);
    def->apply(off);
    CHECK_EQ(g_rsxr_tuner_any, 1);
    CHECK(active());
}
