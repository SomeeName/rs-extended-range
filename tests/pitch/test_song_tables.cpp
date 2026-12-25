#include "bytes.h"
#include "features/pitch/pitch.h"
#include "features/tuner/tuner.h"
#include "model/instrument.h"
#include "pitch/tail_fixture.h"
#include "test.h"
#include "testutil.h"
#include <cstdint>
#include <cstring>
#include <vector>

// The per-detector song tables in features/pitch/hooks.cpp hold K = rsxr::kMaxGuitars entries. A full table
// replaces entries in turn, so the K newest detectors survive. Other tests leave stale entries, so each test first
// clears its own addresses and relies only on what holds after at least K inserts.
namespace {
using rsxrtest::Get;
using rsxrtest::MsizeScope;
using rsxrtest::Put;
}  // namespace

TEST(pitch_song_count_table_full_replaces_in_turn_and_keeps_the_newest) {
    constexpr unsigned K = rsxr::kMaxGuitars;
    static const uint8_t dets[2 * K + 1][4] = {};

    for (const auto& d : dets) {
        RsxrPitch_SetSongCount(d, 0);  // clears a stale entry of this address
    }

    for (unsigned i = 0; i < 2 * K; ++i) {
        RsxrPitch_SetSongCount(dets[i], 7);
    }

    for (unsigned i = 0; i < K; ++i) {
        CHECK_EQ(RsxrPitch_SongCount(dets[i]), 0u);
    }

    for (unsigned i = K; i < 2 * K; ++i) {
        CHECK_EQ(RsxrPitch_SongCount(dets[i]), 7u);
    }

    RsxrPitch_SetSongCount(dets[2 * K], 8);  // the next one evicts the oldest (dK), not the newest (d(2K-1))
    CHECK_EQ(RsxrPitch_SongCount(dets[K]), 0u);

    for (unsigned i = K + 1; i < 2 * K; ++i) {
        CHECK_EQ(RsxrPitch_SongCount(dets[i]), 7u);
    }

    CHECK_EQ(RsxrPitch_SongCount(dets[2 * K]), 8u);

    for (const auto& d : dets) {
        RsxrPitch_SetSongCount(d, 0);
    }
}

TEST(pitch_song_tuning_table_full_replaces_in_turn_and_keeps_the_newest) {
    constexpr size_t K = rsxr::kMaxGuitars;
    MsizeScope msize(rsxrp::kDetSize);
    rsxrtest::Restore restore_g_rsxr_native_tuner(g_rsxr_native_tuner);

    g_rsxr_native_tuner = 1;  // a profile re-apply keeps a remembered song's extra strings
    std::vector<std::vector<uint8_t>> dets(2 * K, std::vector<uint8_t>(rsxrp::kDetSize, 0));

    for (auto& det : dets) {
        Put<int>(det, rsxr::kDetLowestOpen, 40);
        RsxrPitch_DetReset(det.data());  // drops a stale song entry of this address (another test)
    }

    const int16_t song[7] = {0, 0, 0, 0, 0, 0, -1};
    const RsxrInt16Vec v7{song, song + 7};

    for (auto& det : dets) {
        RsxrPitch_DetTuned(det.data(), &v7);
        CHECK_EQ(Get<int16_t>(det, rsxrp::kDetTuning8 + 12), -1);
    }

    const int16_t profile[6] = {};
    const RsxrInt16Vec v6{profile, profile + 6};

    // The profile re-apply keeps string 6 only for a detector whose song entry survived.
    for (size_t i = 0; i < dets.size(); ++i) {
        Put<int>(dets[i], rsxr::kDetLowestOpen, 40);
        g_rsxr_profile_apply = 1;
        RsxrPitch_DetTuned(dets[i].data(), &v6);
        g_rsxr_profile_apply = 0;
        CHECK_EQ(Get<int16_t>(dets[i], rsxrp::kDetTuning8 + 12), int16_t(i < K ? 0 : -1));
    }

    for (auto& det : dets) {
        RsxrPitch_DetReset(det.data());
    }
}
