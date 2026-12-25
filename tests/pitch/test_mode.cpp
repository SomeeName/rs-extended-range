#include "bytes.h"
#include "features/pitch/pitch.h"
#include "features/pitch/state.h"
#include "pitch/tail_fixture.h"
#include "test.h"
#include "testutil.h"
#include <vector>

namespace {
using rsxrtest::Put;

// Fake game objects with the layouts of docs/ARCHITECTURE.md.
struct Player {
    std::vector<uint8_t> det = std::vector<uint8_t>(rsxrp::kDetSize);
    std::vector<uint8_t> input = std::vector<uint8_t>(0x80);
    std::vector<uint8_t> matcher = std::vector<uint8_t>(0x58);

    explicit Player(int instrument) {
        Put<int>(det, rsxr::kDetInstrument, instrument);
        Put<void*>(det, rsxr::kDetOwner, input.data());
        Put<void*>(input, rsxr::kInputMatcher, matcher.data());
        Put<void*>(matcher, rsxr::kMatcherDetector, det.data());
        Put<int>(det, rsxr::kDetLowestOpen, 40);
    }

    // Another test's detector can get the same address.
    ~Player() {
        rsxrp::g_state.song.Erase(det.data());

        for (auto& s : rsxrp::g_state.songs) {
            s.det = nullptr;
            s.song = nullptr;
        }
    }

    Player(const Player&) = delete;
    Player& operator=(const Player&) = delete;

    const void* DetKey() const { return det.data() + rsxr::kDetTuning; }

    const void* MatcherKey() const { return matcher.data() + rsxr::kMatcherTuning; }

    int Lowest() const { return *reinterpret_cast<const int*>(&det[rsxr::kDetLowestOpen]); }

    void Song(std::vector<int16_t> tuning) {
        const RsxrInt16Vec v{tuning.data(), tuning.data() + tuning.size()};

        Rsxr_OnSongTuning(nullptr, det.data(), &v);
    }

    // S3: Play_Detector_SetTuning just ran with this tuning vector (ESI at 0x4E263B).
    void Tuned(std::vector<int16_t> tuning) {
        const RsxrInt16Vec v{tuning.data(), tuning.data() + tuning.size()};

        Rsxr_OnDetectorTuned(det.data(), &v);
    }
};
}  // namespace

TEST(seven_entry_guitar_activates_detector_and_matcher) {
    RsxrStore_ClearAll();
    Player p(1);

    p.Song({0, 0, 0, 0, 0, 0, -2});
    CHECK_EQ(Rsxr_Base6(p.DetKey()), 33);
    CHECK_EQ(Rsxr_Base6(p.MatcherKey()), 33);
}

TEST(six_entries_stay_off) {
    RsxrStore_ClearAll();
    Player p(1);

    p.Song({0, 0, 0, 0, 0, 0});
    CHECK_EQ(Rsxr_Base6(p.DetKey()), rsxr::kNotActive);
}

TEST(bass_never_activates) {
    RsxrStore_ClearAll();
    Player p(2);

    p.Song({0, 0, 0, 0, 0, 0, 0});
    CHECK_EQ(Rsxr_Base6(p.DetKey()), rsxr::kNotActive);
}

TEST(six_entry_song_clears_previous_seven) {
    RsxrStore_ClearAll();
    Player p(1);

    p.Song({0, 0, 0, 0, 0, 0, 0});
    CHECK_EQ(Rsxr_Base6(p.DetKey()), 35);
    p.Song({0, 0, 0, 0, 0, 0});
    CHECK_EQ(Rsxr_Base6(p.DetKey()), rsxr::kNotActive);
    CHECK_EQ(Rsxr_Base6(p.MatcherKey()), rsxr::kNotActive);
}

TEST(two_players_are_independent) {
    RsxrStore_ClearAll();
    Player a(1), b(1);

    a.Song({0, 0, 0, 0, 0, 0, 0});
    b.Song({0, 0, 0, 0, 0, 0});
    CHECK_EQ(Rsxr_Base6(a.DetKey()), 35);
    CHECK_EQ(Rsxr_Base6(b.DetKey()), rsxr::kNotActive);
}

TEST(unknown_key_is_not_active) {
    RsxrStore_ClearAll();
    int x = 0;

    CHECK_EQ(Rsxr_Base6(&x), rsxr::kNotActive);
}

TEST(unlinked_matcher_is_not_registered) {
    RsxrStore_ClearAll();
    Player p(1);

    Put<void*>(p.matcher, rsxr::kMatcherDetector, nullptr);  // matcher does not point back
    p.Song({0, 0, 0, 0, 0, 0, 0});
    CHECK_EQ(Rsxr_Base6(p.DetKey()), 35);
    CHECK_EQ(Rsxr_Base6(p.MatcherKey()), rsxr::kNotActive);
}

TEST(unlinked_matcher_clears_stale_active_entry) {
    RsxrStore_ClearAll();
    Player p(1);

    p.Song({0, 0, 0, 0, 0, 0, 0});
    CHECK_EQ(Rsxr_Base6(p.MatcherKey()), 35);  // active from a previous song
    Put<void*>(p.matcher, rsxr::kMatcherDetector, nullptr);
    p.Song({0, 0, 0, 0, 0, 0, 0});
    CHECK_EQ(Rsxr_Base6(p.DetKey()), 35);
    CHECK_EQ(Rsxr_Base6(p.MatcherKey()), rsxr::kNotActive);
}

namespace {
// The detector tuning tests run with and without the native tails. A detector with a tail has the grown size.
template <class Fn>
void WithAndWithoutTail(Fn run) {
    rsxrtest::Restore restorePitch(g_rsxr_native_pitch);

    for (const bool tail : {false, true}) {
        rsxrtest::MsizeScope msize(tail ? rsxrp::kDetSize : rsxrp::kDetStockSize);
        rsxrtest::TailedScope tailed;

        g_rsxr_native_pitch = tail ? 1 : 0;
        RsxrStore_ClearAll();
        run(tail);
    }
}
}  // namespace

TEST(detector_tuned_lowers_lowest_open_only_for_lower_extra_strings) {
    WithAndWithoutTail([](bool tail) {
        struct Case {
            std::vector<int16_t> tuning;
            int stock, tailed;
        };

        const Case cases[] = {
            {{0, 0, 0, 0, 0, 0}, 40, 40},       {{0, 0, 0, 0, 0, 0, 0}, 35, 35},
            {{0, 0, 0, 0, 0, 0, -2}, 33, 33},   {{0, 0, 0, 0, 0, 0, 10}, 40, 40},  // 45 is above 40, so 40 stays
            {{0, 0, 0, 0, 0, 0, 0, 0}, 40, 30},                                    // eight strings need the tail
        };

        for (const Case& c : cases) {
            Player p(1);

            p.Tuned(c.tuning);
            CHECK_EQ(p.Lowest(), tail ? c.tailed : c.stock);
            CHECK_EQ(RsxrPitch_Tailed(p.det.data(), rsxrp::kTailDetector), tail ? 1 : 0);
        }
    });
}

TEST(detector_tuned_ignores_the_side_store) {
    WithAndWithoutTail([](bool) {
        // A 7-string song leaves the detector's store entry active. A later 6-entry SetTuning outside the tuner must
        // be stock.
        Player p(1);

        p.Song({0, 0, 0, 0, 0, 0, 0});
        p.Tuned({0, 0, 0, 0, 0, 0, 0});  // S4 continues into SetTuning
        CHECK_EQ(Rsxr_Base6(p.DetKey()), 35);
        CHECK_EQ(p.Lowest(), 35);
        Put<int>(p.det, rsxr::kDetLowestOpen, 40);  // the stock SetTuning
        p.Tuned({0, 0, 0, 0, 0, 0});
        CHECK_EQ(p.Lowest(), 40);

        // And the reverse: a 7-entry vector acts even without a song setup.
        RsxrStore_ClearAll();
        Player q(1);

        q.Tuned({0, 0, 0, 0, 0, 0, -1});
        CHECK_EQ(q.Lowest(), 34);
    });
}

TEST(detector_tuned_never_touches_bass) {
    WithAndWithoutTail([](bool) {
        Player p(2);

        p.Tuned({0, 0, 0, 0, 0, 0, 0});
        CHECK_EQ(p.Lowest(), 40);
    });
}
