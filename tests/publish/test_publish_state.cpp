#include "bytes.h"
#include "features/pitch/pitch.h"
#include "features/publish/publish.h"
#include "test.h"
#include "testutil.h"
#include <vector>

TEST(song_setup_ends_the_previous_songs_width) {
    rsxrtest::Restore restorePublish(g_rsxr_native_publish);
    const int16_t tuning[8] = {};

    g_rsxr_native_publish = 1;

    for (const size_t n : {size_t(0), size_t(4), size_t(5), size_t(6)}) {
        std::vector<uint8_t> det(rsxrp::kDetSize), session(0x400);
        const RsxrInt16Vec v{tuning, tuning + n};

        rsxrtest::Put<int>(det, rsxr::kDetInstrument, 1);
        RsxrPitch_SetSongCount(det.data(), 7);
        RsxrSong_WidenDetector(session.data(), det.data(), &v);
        CHECK_EQ(RsxrPitch_SongCount(det.data()), 0u);
    }
}

TEST(song_lowest_uses_all_active_strings) {
    const int16_t t[8] = {0, -20, 0, 0, 0, 0, -12, -12};

    CHECK_EQ(rsxrpubstate::Lowest(t, 6), 25);
    CHECK_EQ(rsxrpubstate::Lowest(t, 7), 23);
    CHECK_EQ(rsxrpubstate::Lowest(t, 8), 18);
}

TEST(song_lowest_over_six_strings_is_the_stock_filter) {
    const int16_t t[8] = {-2, 0, 0, 0, 0, 0, -2, -2};

    CHECK_EQ(rsxrpubstate::Lowest(t, 8), 28);
    CHECK_EQ(rsxrpubstate::Lowest(t, 6), 38);
}
