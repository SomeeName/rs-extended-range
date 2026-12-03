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
    // A Drop G 7-string: string0..5 at -2 (sum -12), the 7th string at -4.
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
    // Offsets up to two octaves on every string: each kind's sums stay inside its own window around its base.
    const int lo = -24 * 8, hi = 24 * 8;

    for (uint32_t kind = kSortSeven; kind <= kSortBass6; ++kind) {
        const uint32_t low = SortPack(kind, -24, -24), high = SortPack(kind, 24, 24);

        CHECK(SortSum(low, -24 * 6) >= int(kind) * kSortBase + lo);
        CHECK(SortSum(high, 24 * 6) <= int(kind) * kSortBase + hi);
        CHECK(hi < kSortBase / 2);
    }
}
