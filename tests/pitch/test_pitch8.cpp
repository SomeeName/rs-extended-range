#include "bytes.h"
#include "features/bass/bass.h"
#include "features/nslot/nslot.h"
#include "features/pitch/pitch.h"
#include "features/pitch/state.h"
#include "pitch/tail_fixture.h"
#include "test.h"
#include "testutil.h"
#include <cstdint>
#include <cstring>
#include <memory>
#include <vector>

// Native 8-entry tuning / open-MIDI storage (features/pitch/pitch.h).
namespace {
using rsxrtest::Get;
using rsxrtest::MsizeScope;
using rsxrtest::Put;
using rsxrtest::TailedScope;
}  // namespace

TEST(pitch8_fill_tuning_copies_up_to_eight_and_zeroes_the_rest) {
    const int16_t v[9] = {-2, 1, 2, 3, 4, 5, -1, 7, 99};
    int16_t t[8];

    rsxrp::FillTuning(v, 6, t);

    for (int i = 0; i < 8; ++i) {
        CHECK_EQ(t[i], i < 6 ? v[i] : 0);
    }

    rsxrp::FillTuning(v, 9, t);

    for (int i = 0; i < 8; ++i) {
        CHECK_EQ(t[i], v[i]);
    }
}

TEST(pitch8_open_midi_is_the_stock_unrolled_formula) {
    const int16_t t[8] = {-2, -1, 0, 1, 2, 3, -1, 4};
    int16_t g[8], b[8];

    rsxrp::FillOpen(t, false, g);
    const int gb[8] = {40, 45, 50, 55, 59, 64, 35, 30};

    for (int i = 0; i < 8; ++i) {
        CHECK_EQ(g[i], gb[i] + t[i]);
    }

    rsxrp::FillOpen(t, true, b);
    const int bb[4] = {28, 33, 38, 43};

    for (int i = 0; i < 8; ++i) {
        CHECK_EQ(b[i], i < 4 ? bb[i] + t[i] : t[i]);  // bass 4/5 raw like 0x4E2590
    }
}

TEST(pitch8_lowest_matches_s3_for_seven_and_extends_to_eight) {
    const int16_t t[8] = {0, 0, 0, 0, 0, 0, -2, -1};

    CHECK_EQ(rsxrp::Lowest(40, t, 6, false), 40);
    CHECK_EQ(rsxrp::Lowest(40, t, 7, false), 33);  // S3: 35 + t6
    CHECK_EQ(rsxrp::Lowest(40, t, 8, false), 29);  // + 30 + t7
    CHECK_EQ(rsxrp::Lowest(20, t, 8, false), 20);
    CHECK_EQ(rsxrp::Lowest(28, t, 8, true), 28);
}

TEST(pitch8_det_tuned_writes_the_tail_only_into_a_grown_block) {
    std::vector<uint8_t> det(rsxrp::kDetSize, 0xCD);

    Put<int>(det, rsxr::kDetInstrument, 1);
    Put<int>(det, rsxr::kDetLowestOpen, 40);
    std::vector<int16_t> v = {0, 0, 0, 0, 0, 0, -2};
    const RsxrInt16Vec vec{v.data(), v.data() + v.size()};

    {
        MsizeScope ms(rsxrp::kDetStockSize);  // allocated before PA1: untouched

        RsxrPitch_DetTuned(det.data(), &vec);
        CHECK_EQ(Get<uint32_t>(det, rsxrp::kDetMagic), 0xCDCDCDCDu);
        CHECK_EQ(Get<int>(det, rsxr::kDetLowestOpen), 40);
    }

    {
        MsizeScope ms(rsxrp::kDetSize);

        RsxrPitch_DetTuned(det.data(), &vec);
        CHECK_EQ(Get<uint32_t>(det, rsxrp::kDetMagic), rsxrp::kMagic);
        CHECK_EQ(Get<uint32_t>(det, rsxrp::kDetCount), 6u);
        CHECK_EQ(Get<int16_t>(det, rsxrp::kDetTuning8 + 12), -2);
        CHECK_EQ(Get<int16_t>(det, rsxrp::kDetTuning8 + 14), 0);
        CHECK_EQ(Get<int16_t>(det, rsxrp::kDetOpen8 + 12), 33);
        CHECK_EQ(Get<int16_t>(det, rsxrp::kDetOpen8 + 14), 30);
        CHECK_EQ(Get<int>(det, rsxr::kDetLowestOpen), 33);
    }

    g_rsxr_fn_msize = 0;  // no _msize: never written
    std::vector<uint8_t> m(rsxrp::kMatSize, 0xCD);

    RsxrPitch_MatNew(m.data());
    CHECK_EQ(Get<uint32_t>(m, rsxrp::kMatMagic), 0xCDCDCDCDu);
}

TEST(pitch8_matcher_tail) {
    std::vector<uint8_t> m(rsxrp::kMatSize, 0xCD);
    MsizeScope ms(rsxrp::kMatSize);

    RsxrPitch_MatNew(m.data());
    CHECK_EQ(Get<uint32_t>(m, rsxrp::kMatMagic), rsxrp::kMagic);

    for (uint32_t i = 0; i < 8; ++i) {
        CHECK_EQ(Get<int16_t>(m, rsxrp::kMatTuning8 + 2 * i), 0);
    }

    std::vector<int16_t> v = {-2, 0, 0, 0, 0, 0, -1, 3};
    const RsxrInt16Vec vec{v.data(), v.data() + v.size()};

    RsxrPitch_MatTuned(m.data(), &vec);

    for (uint32_t i = 0; i < 8; ++i) {
        CHECK_EQ(Get<int16_t>(m, rsxrp::kMatTuning8 + 2 * i), v[i]);
    }
}

// RsxrPitch_Tailed trusts only objects whose tail the DLL wrote and registered after _msize saw the native size.
// A foreign magic, a stock-size block, the other kind or a cleared magic are refused, and the check calls no _msize.
TEST(pitch8_tailed_trusts_only_the_registered_allocations) {
    TailedScope reg;
    std::vector<uint8_t> m(rsxrp::kMatSize, 0), d(rsxrp::kDetSize, 0);
    alignas(8) static uint8_t foreign[rsxrp::kDetSize];  // static storage: never a registered heap block

    std::memcpy(foreign + rsxrp::kMatMagic, &rsxrp::kMagic, 4);
    std::memcpy(foreign + rsxrp::kDetMagic, &rsxrp::kMagic, 4);

    {
        MsizeScope ms(rsxrp::kMatStockSize);  // stock-size block: no tail is written, nothing registered

        RsxrPitch_MatNew(m.data());
        CHECK_EQ(Get<uint32_t>(m, rsxrp::kMatMagic), 0u);
        CHECK_EQ(RsxrPitch_Tailed(m.data(), 0), 0);
    }

    {
        MsizeScope ms(rsxrp::kDetSize);

        CHECK_EQ(RsxrPitch_Tailed(foreign, 0), 0);
        CHECK_EQ(RsxrPitch_Tailed(foreign, 1), 0);
        RsxrPitch_MatNew(m.data());
        RsxrPitch_DetReset(d.data());
    }

    rsxrtest::Restore restore_g_rsxr_fn_msize(g_rsxr_fn_msize);

    g_rsxr_fn_msize = 0;
    CHECK_EQ(RsxrPitch_Tailed(m.data(), 0), 1);
    CHECK_EQ(RsxrPitch_Tailed(d.data(), 1), 1);
    CHECK_EQ(RsxrPitch_Tailed(m.data(), 1), 0);
    CHECK_EQ(RsxrPitch_Tailed(d.data(), 0), 0);
    CHECK_EQ(RsxrPitch_Tailed(nullptr, 0), 0);
    Put<uint32_t>(m, rsxrp::kMatMagic, 0);
    CHECK_EQ(RsxrPitch_Tailed(m.data(), 0), 0);
}

// After kTailedMax + 10 registrations an object written once is gone, and one rewritten in between stays.
TEST(pitch8_tailed_registry_evicts_the_least_recently_written) {
    TailedScope reg;
    MsizeScope ms(rsxrp::kDetSize);
    std::vector<std::vector<uint8_t>> mats(rsxrp::kTailedMax + 10, std::vector<uint8_t>(rsxrp::kMatSize, 0));

    for (size_t i = 0; i < mats.size(); ++i) {
        RsxrPitch_MatNew(mats[i].data());
        if (i > 1) {
            RsxrPitch_MatNew(mats[1].data());
        }
    }

    CHECK_EQ(RsxrPitch_Tailed(mats[0].data(), 0), 0);
    CHECK_EQ(RsxrPitch_Tailed(mats[1].data(), 0), 1);
    CHECK_EQ(RsxrPitch_Tailed(mats.back().data(), 0), 1);
}

// A tailed object freed and its address reused by a stock-size block with the old magic. Whichever DLL writer sees
// it first (PM0, PR0, PM1 / S3 / PT1) finds the block too small and drops the stale entry.
TEST(pitch8_tailed_stale_entry_of_a_reused_address_is_dropped) {
    TailedScope reg;
    alignas(8) static uint8_t block[rsxrp::kDetSize];
    std::vector<int16_t> six = {0, 0, 0, 0, 0, 0};
    const RsxrInt16Vec vec{six.data(), six.data() + six.size()};
    using Writer = void (*)(uint8_t*, uint32_t, const RsxrInt16Vec*);
    const Writer writers[] = {
        [](uint8_t* o, uint32_t kind, const RsxrInt16Vec*) { kind ? RsxrPitch_DetReset(o) : RsxrPitch_MatNew(o); },
        [](uint8_t* o, uint32_t kind, const RsxrInt16Vec* v) {
            kind ? RsxrPitch_DetTuned(o, v) : RsxrPitch_MatTuned(o, v);
        },
    };

    for (uint32_t kind = 0; kind < 2; ++kind) {
        for (const Writer writer : writers) {
            std::memset(block, 0, sizeof block);

            {
                MsizeScope ms(rsxrp::kDetSize);

                writer(block, kind, &vec);
                CHECK_EQ(RsxrPitch_Tailed(block, kind), 1);
            }

            // Freed, and the same address is now a stock-size block with the old magic past it.
            MsizeScope ms(kind ? rsxrp::kDetStockSize : rsxrp::kMatStockSize);

            uint32_t magic = 0;

            std::memcpy(&magic, block + (kind ? rsxrp::kDetMagic : rsxrp::kMatMagic), 4);
            CHECK_EQ(magic, rsxrp::kMagic);
            writer(block, kind, &vec);
            CHECK_EQ(RsxrPitch_Tailed(block, kind), 0);
        }
    }
}

#include "features/tuner/tuner.h"

// With native_tuner, a six-entry profile re-apply (Play_Tuning_ApplyToDetection, TS8PA..TS8PZ) keeps the song's
// strings 6 and 7 in the detector and matcher tails. Without the switch, or outside the re-apply, they are zeroed.
TEST(pitch8_profile_reapply_keeps_the_song_strings_with_native_tuner) {
    MsizeScope msize(rsxrp::kDetSize);
    rsxrtest::Restore restore_g_rsxr_native_tuner(g_rsxr_native_tuner);

    for (int nativeTuner : {0, 1}) {
        g_rsxr_native_tuner = uintptr_t(nativeTuner);
        std::vector<uint8_t> det(rsxrp::kDetSize, 0);

        Put<int>(det, rsxr::kDetLowestOpen, 40);
        RsxrPitch_DetReset(det.data());
        const int16_t song[7] = {0, 0, 0, 0, 0, 0, -1};  // 7-string, low A# (34)
        const RsxrInt16Vec v7{song, song + 7};

        RsxrPitch_DetTuned(det.data(), &v7);
        CHECK_EQ(Get<int16_t>(det, rsxrp::kDetTuning8 + 12), -1);
        CHECK_EQ(Get<int>(det, rsxr::kDetLowestOpen), 34);
        const int16_t profile[6] = {0, 0, 0, 0, 0, 0};
        const RsxrInt16Vec v6{profile, profile + 6};

        Put<int>(det, rsxr::kDetLowestOpen, 40);             // the stock SetTuning: string 0 + 40
        g_rsxr_profile_apply = g_rsxr_native_tuner ? 1 : 0;  // TS8PA (written only with the switch)
        RsxrPitch_DetTuned(det.data(), &v6);
        g_rsxr_profile_apply = 0;  // TS8PZ
        CHECK_EQ(Get<int16_t>(det, rsxrp::kDetTuning8 + 12), nativeTuner ? -1 : 0);
        CHECK_EQ(Get<int>(det, rsxr::kDetLowestOpen), nativeTuner ? 34 : 40);
        // A six-string song (outside the re-apply) replaces it in both modes.
        Put<int>(det, rsxr::kDetLowestOpen, 40);
        RsxrPitch_DetTuned(det.data(), &v6);
        CHECK_EQ(Get<int16_t>(det, rsxrp::kDetTuning8 + 12), 0);
        g_rsxr_profile_apply = g_rsxr_native_tuner ? 1 : 0;
        RsxrPitch_DetTuned(det.data(), &v6);
        g_rsxr_profile_apply = 0;
        CHECK_EQ(Get<int16_t>(det, rsxrp::kDetTuning8 + 12), 0);
        CHECK_EQ(Get<int>(det, rsxr::kDetLowestOpen), 40);
    }
}

namespace {
// A detector and its linked matcher, set up and tuned in the order the game and the hooks do it.
struct SongDetector {
    std::vector<uint8_t> det = std::vector<uint8_t>(rsxrp::kDetSize);
    std::vector<uint8_t> matcher = std::vector<uint8_t>(rsxrp::kMatSize);
    std::vector<uint8_t> song = std::vector<uint8_t>(0x200);
    int stockLowest;

    explicit SongDetector(int instrument) : stockLowest(rsxr::IsBassKind(instrument) ? 28 : 40) {
        Put<int>(det, rsxr::kDetInstrument, instrument);
        Put<int>(det, rsxr::kDetFloor, rsxrp::kStockFloor);
        Put<int>(det, rsxr::kDetLowestOpen, stockLowest);
        Put<void*>(matcher, rsxr::kMatcherDetector, det.data());
        RsxrPitch_MatNew(matcher.data());
        RsxrPitch_DetReset(det.data());
        RsxrPitch_DetFloor(det.data(), 1);
    }

    // Another test's detector can get the same address.
    ~SongDetector() {
        for (auto& s : rsxrp::g_state.songs) {
            s.det = nullptr;
            s.song = nullptr;
        }
    }

    // The song's tuning vector lies inside the song.
    void Setup(std::vector<int16_t>& tuning) {
        auto* v = reinterpret_cast<RsxrInt16Vec*>(song.data() + rsxrbass::kSongTuning);

        *v = {tuning.data(), tuning.data() + tuning.size()};
        Rsxr_OnSongTuning(nullptr, det.data(), v);
        // Stands in for RsxrSong_WidenDetector, which needs a session.
        RsxrPitch_SetSongCount(det.data(), stockLowest == 40 && tuning.size() > 6 ? unsigned(tuning.size()) : 0);
        Tune(*v);
    }

    // Play_Matcher_SetTuning and Play_Detector_SetTuning with their hooks (PM1, then S3 or PT1).
    void Tune(const RsxrInt16Vec& v) {
        RsxrPitch_MatTuned(matcher.data(), &v);
        Put<int>(det, rsxr::kDetLowestOpen, stockLowest);
        Rsxr_OnDetectorTuned(det.data(), &v);
        RsxrPitch_BassDetector(det.data());
        RsxrPitch_DetFloor(det.data(), 0);
    }

    // The profile's six strings, between TS8PA and TS8PZ.
    void Profile() {
        const int16_t standard[6] = {};

        g_rsxr_profile_apply = 1;
        Tune({standard, standard + 6});
        g_rsxr_profile_apply = 0;
    }

    // Opening or closing the tuner: Play_Detector_Reset with its hook PR0, then the profile's six strings.
    void TunerVisit() {
        Put<int>(det, rsxr::kDetLowestOpen, stockLowest);
        Put<int>(det, rsxr::kDetFloor, rsxrp::kStockFloor);
        RsxrPitch_DetReset(det.data());
        RsxrPitch_BassDetector(det.data());
        RsxrPitch_DetFloor(det.data(), 1);
        Profile();
    }

    int Lowest() const { return Get<int>(det, rsxr::kDetLowestOpen); }

    int Floor() const { return Get<int>(det, rsxr::kDetFloor); }
};
}  // namespace

// The tuner and the pause menu apply the profile's six strings while the song is loaded. Guitarcade and other modes do
// the same after the song was freed, on the same detector and without song setup.
TEST(pitch8_a_songs_extra_strings_end_when_the_song_is_freed) {
    MsizeScope msize(rsxrp::kDetSize);
    TailedScope tailed;
    rsxrtest::Restore restoreTuner(g_rsxr_native_tuner), restorePitch(g_rsxr_native_pitch);

    g_rsxr_native_tuner = g_rsxr_native_pitch = 1;

    struct Case {
        size_t strings;
        int lowest;
    };

    for (const Case c : {Case{7, 34}, Case{8, 29}}) {
        SongDetector d(1);
        std::vector<int16_t> tuning(c.strings, 0);
        int other = 0;

        tuning.back() = -1;
        d.Setup(tuning);
        CHECK_EQ(d.Lowest(), c.lowest);
        const uint32_t count = Get<uint32_t>(d.det, rsxrp::kDetCount);
        const int floor = d.Floor();

        RsxrPitch_SongFreed(&other);  // some other song
        d.Profile();
        CHECK_EQ(d.Lowest(), c.lowest);
        CHECK_EQ(d.Floor(), floor);
        CHECK_EQ(Get<uint32_t>(d.det, rsxrp::kDetCount), count);
        CHECK_EQ(Get<int16_t>(d.det, rsxrp::kDetTuning8 + 2 * (c.strings - 1)), -1);
        CHECK_EQ(Get<int16_t>(d.matcher, rsxrp::kMatTuning8 + 2 * (c.strings - 1)), -1);

        // Twice, for opening and closing the tuner.
        for (int visit = 0; visit < 2; ++visit) {
            d.TunerVisit();
            CHECK_EQ(d.Lowest(), c.lowest);
            CHECK_EQ(d.Floor(), floor);
            CHECK_EQ(Get<uint32_t>(d.det, rsxrp::kDetCount), count);
            CHECK_EQ(Get<int16_t>(d.det, rsxrp::kDetTuning8 + 2 * (c.strings - 1)), -1);
        }

        RsxrPitch_SongFreed(d.song.data());
        d.Profile();
        CHECK_EQ(d.Lowest(), 40);
        CHECK_EQ(d.Floor(), rsxrp::kStockFloor);
        CHECK_EQ(Get<uint32_t>(d.det, rsxrp::kDetCount), 6u);
        CHECK_EQ(Get<int16_t>(d.det, rsxrp::kDetTuning8 + 2 * (c.strings - 1)), 0);
        CHECK_EQ(Get<int16_t>(d.matcher, rsxrp::kMatTuning8 + 2 * (c.strings - 1)), 0);

        d.Setup(tuning);  // the next song brings them back
        CHECK_EQ(d.Lowest(), c.lowest);
        d.Profile();
        CHECK_EQ(d.Lowest(), c.lowest);
        RsxrPitch_SongFreed(d.song.data());
        RsxrPitch_DetReset(d.det.data());
    }
}

TEST(pitch8_an_extended_bass_ends_when_the_song_is_freed) {
    MsizeScope msize(rsxrp::kDetSize);
    TailedScope tailed;
    rsxrtest::Restore restoreTuner(g_rsxr_native_tuner), restorePitch(g_rsxr_native_pitch);

    g_rsxr_native_tuner = g_rsxr_native_pitch = 1;
    SongDetector d(rsxr::kKindBass);
    auto block = std::make_shared<rsxrext::Block>();
    std::vector<int16_t> tuning(6, 0);

    block->instrument = rsxrext::kInstrumentBass;
    block->stringCount = 5;
    RsxrExt_Store(d.song.data(), block);
    d.Setup(tuning);
    CHECK_EQ(d.Lowest(), 23);
    CHECK_EQ(d.Floor(), 22);
    d.Profile();
    CHECK_EQ(d.Lowest(), 23);
    CHECK_EQ(RsxrPitch_BassStrings(d.det.data()), 5u);
    d.TunerVisit();
    CHECK_EQ(d.Lowest(), 23);
    CHECK_EQ(d.Floor(), 22);

    RsxrPitch_SongFreed(d.song.data());
    d.Profile();
    CHECK_EQ(d.Lowest(), 28);
    CHECK_EQ(d.Floor(), rsxrp::kStockFloor);
    CHECK_EQ(RsxrPitch_BassStrings(d.det.data()), 0u);

    // Back to a stock bass for the other tests.
    RsxrExt_Store(d.song.data(), nullptr);
    d.Setup(tuning);
    RsxrPitch_SongFreed(d.song.data());
}

TEST(pitch8_a_reset_without_a_loaded_song_drops_the_extra_strings) {
    MsizeScope msize(rsxrp::kDetSize);
    TailedScope tailed;
    rsxrtest::Restore restoreTuner(g_rsxr_native_tuner), restorePitch(g_rsxr_native_pitch);

    g_rsxr_native_tuner = g_rsxr_native_pitch = 1;
    SongDetector d(1);
    std::vector<int16_t> seven(7, 0), six(6, 0);

    d.Setup(seven);
    RsxrPitch_SongFreed(d.song.data());
    d.TunerVisit();
    CHECK_EQ(d.Lowest(), 40);

    d.Setup(seven);
    d.Setup(six);  // a six-string song follows
    d.TunerVisit();
    CHECK_EQ(d.Lowest(), 40);

    d.Setup(seven);
    Put<int>(d.det, rsxr::kDetInstrument, rsxr::kKindBass);  // the detector changes to a bass
    d.stockLowest = 28;
    d.TunerVisit();
    CHECK_EQ(d.Lowest(), 28);
    CHECK_EQ(Get<uint32_t>(d.det, rsxrp::kDetCount), 4u);
}

TEST(pitch8_song_count_survives_the_set_tuning_and_ends_with_the_detector) {
    std::vector<uint8_t> det(rsxrp::kDetSize, 0xCD);

    Put<int>(det, rsxr::kDetInstrument, 1);
    Put<int>(det, rsxr::kDetLowestOpen, 40);
    std::vector<int16_t> v = {0, 0, 0, 0, 0, 0, -2};
    const RsxrInt16Vec vec{v.data(), v.data() + v.size()};
    MsizeScope ms(rsxrp::kDetSize);

    CHECK_EQ(RsxrPitch_SongCount(det.data()), 0u);
    RsxrPitch_SetSongCount(det.data(), 7);  // S4 (RsxrSong_WidenDetector): the song is 7 strings
    CHECK_EQ(RsxrPitch_SongCount(det.data()), 7u);
    RsxrPitch_DetTuned(det.data(), &vec);  // the SetTuning that S4 runs next
    CHECK_EQ(Get<uint32_t>(det, rsxrp::kDetCount), 7u);
    v.resize(6);
    const RsxrInt16Vec six{v.data(), v.data() + v.size()};

    RsxrPitch_DetTuned(det.data(), &six);  // a profile re-apply mid-song keeps it
    CHECK_EQ(Get<uint32_t>(det, rsxrp::kDetCount), 7u);
    RsxrPitch_SetSongCount(det.data(), 0);  // the next S4 of a 6-string song
    RsxrPitch_DetTuned(det.data(), &six);
    CHECK_EQ(Get<uint32_t>(det, rsxrp::kDetCount), 6u);
    RsxrPitch_SetSongCount(det.data(), 8);
    RsxrPitch_DetReset(det.data());  // PR0: a new / reset detector has no song
    CHECK_EQ(RsxrPitch_SongCount(det.data()), 0u);
    CHECK_EQ(Get<uint32_t>(det, rsxrp::kDetCount), 6u);
    Put<int>(det, rsxr::kDetInstrument, 2);
    RsxrPitch_SetSongCount(det.data(), 7);
    RsxrPitch_DetTuned(det.data(), &six);
    CHECK_EQ(Get<uint32_t>(det, rsxrp::kDetCount), 4u);
    RsxrPitch_SetSongCount(det.data(), 0);
}

TEST(pitch8_expected_pitch8_matches_the_raw8_cases) {
    const int16_t t[8] = {-2, 0, 1, 0, 0, 0, -1, 3};

    CHECK(rsxrp::ExpectedPitch8(t, 1, 0, 5) == 40u - 2 + 5);
    CHECK(rsxrp::ExpectedPitch8(t, 1, 6, 0) == 35u - 1);
    CHECK(rsxrp::ExpectedPitch8(t, 0xFF, 7, 2) == 30u + 3 + 2);
    CHECK(rsxrp::ExpectedPitch8(t, 1, 8, 4) == 3u);
    CHECK(rsxrp::ExpectedPitch8(t, 2, 2, 1) == 38u + 1 + 1);
    CHECK(rsxrp::ExpectedPitch8(t, 2, 6, 0) == 0xFFFFFFFFu);
}

TEST(pitch8_lowest_slot_follows_the_lowest_sounding_string) {
    const int16_t six[8] = {40, 45, 50, 55, 59, 64, 0, 0};
    const int16_t seven[8] = {40, 45, 50, 55, 59, 64, 35, 0};
    const int16_t eightDrop[8] = {38, 43, 48, 53, 57, 62, 33, 28};
    const int16_t tie[8] = {35, 45, 50, 55, 59, 64, 35, 0};

    CHECK_EQ(rsxrp::LowestSlot(six, 6), 0u);
    CHECK_EQ(rsxrp::LowestSlot(seven, 6), 0u);
    CHECK_EQ(rsxrp::LowestSlot(seven, 7), 6u);
    CHECK_EQ(rsxrp::LowestSlot(eightDrop, 8), 7u);
    CHECK_EQ(rsxrp::LowestSlot(tie, 7), 0u);
    CHECK_EQ(rsxrp::LowestSlot(eightDrop, 0), 0u);
    CHECK_EQ(rsxrp::LowestSlot(eightDrop, 20), 7u);
}
