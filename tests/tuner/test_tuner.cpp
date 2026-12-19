#include "features/tuner/hooks.h"
#include "features/tuner/state.h"
#include "features/tuner/tuner.h"
#include "test.h"
#include "testutil.h"
#include <windows.h>

// Low range (W): the guitar wrong-instrument threshold is min(34, lowest open - 1). The B-phase rules (Next,
// ReverseWantsB) went with the six-slot tuner in 1.0; the native session computes its lowest open (hooks_session.cpp).
TEST(tuner_lowrange_threshold_follows_the_lowest_open_note) {
    CHECK_EQ(rsxrtuner::WrongThreshold(35), 34);  // B Standard 7 (B1): stock 34
    CHECK_EQ(rsxrtuner::WrongThreshold(33), 32);  // Drop A / A Standard: A1
    CHECK_EQ(rsxrtuner::WrongThreshold(31), 30);  // G Standard: G1
    CHECK_EQ(rsxrtuner::WrongThreshold(30), 29);  // later 8-string F#1
    CHECK_EQ(rsxrtuner::WrongThreshold(40), 34);  // never above stock
}

// GT (issue #512): the tolerance base of strings 6 / 7 is their own standard open note, not the bass table.
TEST(tuner_tolerance_base_of_the_extra_strings_is_their_standard_note) {
    CHECK_EQ(rsxrtuner::ToleranceBase(6), 35);  // 7th string: B1, not the bass E1 behind the table
    CHECK_EQ(rsxrtuner::ToleranceBase(7), 30);  // 8th string: F#1, not the bass A1
    CHECK_EQ(rsxrtuner::ToleranceBase(0), 40);  // the six stock strings: the game's table
    CHECK_EQ(rsxrtuner::ToleranceBase(5), 64);
}

// TE1 / TE2 (issue #510): only a key the target has can make the extra strings differ.
TEST(tuner_needed_when_only_an_extra_string_differs) {
    using rsxrtuner::ExtraKey;
    const ExtraKey none[4] = {};
    const ExtraKey b7[4] = {{}, {}, {true, 0}, {}};     // B Standard 7: RsxrString6 = 0
    const ExtraKey a7[4] = {{}, {}, {true, -2}, {}};    // its 7th string down to A
    const ExtraKey bass5[4] = {{true, 0}, {}, {}, {}};  // 5-string bass low B

    CHECK(!rsxrtuner::ExtrasDiffer(none, none));  // six-string songs: the stock compare decides
    CHECK(!rsxrtuner::ExtrasDiffer(b7, b7));
    CHECK(rsxrtuner::ExtrasDiffer(a7, b7));     // only the 7th string changed
    CHECK(rsxrtuner::ExtrasDiffer(b7, none));   // last tuned without a 7th string
    CHECK(!rsxrtuner::ExtrasDiffer(none, b7));  // a six-string song after a seven-string one
    CHECK(rsxrtuner::ExtrasDiffer(bass5, none));
}

TEST(tuner_bass_low_b_grey_unless_a_guitar_target_came_with_it) {
    CHECK(rsxrtuner::BassLowB(true, false, 0));        // single player extended bass
    CHECK(rsxrtuner::BassLowB(true, true, 60000));     // a bass song after a guitar song
    CHECK(!rsxrtuner::BassLowB(true, true, 3));        // co-op: the guitar's target read in the same burst
    CHECK(!rsxrtuner::BassLowB(false, false, 60000));  // a guitar (or a 4-string bass) keeps slot 4 green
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
