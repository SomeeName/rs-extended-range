#include "features/tuner/tuningsort.h"
#include "test.h"
#include <string>

using namespace rsxrtn;

TEST(tuningsort_stock_keeps_sum_and_key) {
    CHECK_EQ(SortPack(kSortStock, -4, -2), 0u);
    CHECK_EQ(SortSum(0, -12), -12);
    CHECK(SortKey(0, "-2-2-2-2-2-2") == "-2-2-2-2-2-2");
}

TEST(tuningsort_unknown_kind_packs_as_stock) {
    CHECK_EQ(SortPack(9, 1, 1), 0u);
    CHECK_EQ(SortKindOf(0x09), uint32_t(kSortStock));
    CHECK_EQ(SortSum(0x09, 5), 5);
}

TEST(tuningsort_seven_adds_base_and_its_extra_string) {
    // A Drop G 7-string has strings 0..5 at -2 (sum -12) and the 7th string at -4.
    const uint32_t p = SortPack(kSortSeven, -4, 99);

    CHECK_EQ(SortKindOf(p), uint32_t(kSortSeven));
    CHECK_EQ(SortExtra(p, 0), -4);
    CHECK_EQ(SortExtra(p, 1), 0);  // a 7-string chart has no 8th string
    CHECK_EQ(SortSum(p, -12), 1000 - 16);
    CHECK(SortKey(p, "-2-2-2-2-2-2") == "-2-2-2-2-2-2|-4");
}

TEST(tuningsort_eight_adds_both_extra_strings) {
    const uint32_t p = SortPack(kSortEight, -1, 3);

    CHECK_EQ(SortSum(p, 0), 2000 + 2);
    CHECK(SortKey(p, "000000") == "000000|-1|3");
}

TEST(tuningsort_bass_adds_only_the_base) {
    const uint32_t five = SortPack(kSortBass5, -5, -7), six = SortPack(kSortBass6, -5, -7);

    CHECK_EQ(SortSum(five, -2), 3000 - 2);
    CHECK_EQ(SortSum(six, -2), 4000 - 2);
    CHECK(SortKey(five, "-200000") == "-200000");
    CHECK(SortKey(six, "-200000") == "-200000");
}

TEST(tuningsort_extra_offsets_are_clamped) {
    const uint32_t p = SortPack(kSortEight, -500, 500);

    CHECK_EQ(SortExtra(p, 0), -100);
    CHECK_EQ(SortExtra(p, 1), 100);
}

TEST(tuningsort_kinds_never_share_a_sum_range) {
    // Offsets up to two octaves on every string keep each kind's sums inside its own window.
    const int lo = -24 * 8, hi = 24 * 8;

    for (uint32_t kind = kSortSeven; kind <= kSortBass6; ++kind) {
        const uint32_t low = SortPack(kind, -24, -24), high = SortPack(kind, 24, 24);

        CHECK(SortSum(low, -24 * 6) >= int(kind) * kSortBase + lo);
        CHECK(SortSum(high, 24 * 6) <= int(kind) * kSortBase + hi);
        CHECK(hi < kSortBase / 2);
    }
}

// The tuning filter's extended entries.

TEST(tuningfilter_ids_are_stable_and_past_the_stock_ones) {
    CHECK(FilterCount() > 0u);
    CHECK(FilterOf(0) == nullptr);
    CHECK(FilterOf(8) == nullptr);
    CHECK(FilterOf(kFilterBase - 1) == nullptr);
    CHECK(FilterOf(kFilterBase) == FilterAt(0));
    CHECK(FilterOf(kFilterBase + FilterCount()) == nullptr);
    CHECK(FilterAt(FilterCount()) == nullptr);
}

TEST(tuningfilter_every_entry_has_a_name) {
    for (uint32_t i = 0; i < FilterCount(); ++i) {
        CHECK(FilterName(*FilterAt(i)) != nullptr);
        CHECK(FilterStrings(*FilterAt(i)) >= 5);
    }
}

TEST(tuningfilter_first_entries_are_the_common_tunings) {
    CHECK(std::string(FilterName(*FilterOf(kFilterBase))) == "B Standard");
    CHECK_EQ(FilterStrings(*FilterOf(kFilterBase)), 7);
    CHECK(std::string(FilterName(*FilterOf(kFilterBase + 1))) == "Drop A");
    CHECK(std::string(FilterName(*FilterOf(kFilterBase + 2))) == "A Standard");
    CHECK(std::string(FilterName(*FilterOf(kFilterBase + 3))) == "F# Standard");
    CHECK_EQ(FilterStrings(*FilterOf(kFilterBase + 3)), 8);
    CHECK(std::string(FilterName(*FilterOf(kFilterBase + 4))) == "E Standard");
    CHECK(std::string(FilterName(*FilterOf(kFilterBase + 5))) == "B Standard");
    CHECK_EQ(FilterStrings(*FilterOf(kFilterBase + 5)), 5);
    CHECK(std::string(FilterName(*FilterOf(kFilterBase + 6))) == "B Standard");
    CHECK_EQ(FilterStrings(*FilterOf(kFilterBase + 6)), 6);
}

TEST(tuningfilter_matches_kind_and_name) {
    const FilterEntry& b7 = *FilterOf(kFilterBase);
    const int bStd[8] = {};
    const int aStd[8] = {-2, -2, -2, -2, -2, -2, -2, 0};
    const int dropA[8] = {0, 0, 0, 0, 0, 0, -2, 0};

    CHECK(FilterMatch(b7, kSortSeven, bStd));
    CHECK(!FilterMatch(b7, kSortEight, bStd));  // same offsets, other string count
    CHECK(!FilterMatch(b7, kSortBass5, bStd));
    CHECK(!FilterMatch(b7, kSortStock, bStd));
    CHECK(!FilterMatch(b7, kSortSeven, aStd));
    CHECK(!FilterMatch(b7, kSortSeven, dropA));
    CHECK(FilterMatch(*FilterOf(kFilterBase + 1), kSortSeven, dropA));
    CHECK(FilterMatch(*FilterOf(kFilterBase + 2), kSortSeven, aStd));
    CHECK(!FilterMatch(b7, kSortSeven, nullptr));
}

TEST(tuningfilter_unnamed_tunings_never_match) {
    const int odd[8] = {0, 3, -1, 0, 2, 0, 0, 0};

    for (uint32_t i = 0; i < FilterCount(); ++i) {
        CHECK(!FilterMatch(*FilterAt(i), FilterAt(i)->kind, odd));
    }
}

TEST(tuningfilter_bass_entries_match_their_string_count) {
    const int bStd[8] = {};

    CHECK(FilterMatch(*FilterOf(kFilterBase + 5), kSortBass5, bStd));
    CHECK(!FilterMatch(*FilterOf(kFilterBase + 5), kSortBass6, bStd));
    CHECK(FilterMatch(*FilterOf(kFilterBase + 6), kSortBass6, bStd));
}
