// TL1 (features/string7/hooks_taillayer.cpp): the note tails of strings 6/7 get the draw layers below the low E's, so
// they draw in front of it (the game draws the highest layer first). With the extended bass slot layout the bass low B
// (slot 4) does the same. The callback runs on a fake note info.
#include "features/nslot/nslot.h"
#include "features/string7/string7.h"
#include "features/string7/taillayer.h"
#include "platform/midhook.h"
#include "test.h"
#include <cstddef>
#include <cstdint>

extern "C" void __cdecl Rsxr_Mid_TL1(RsxrMid::Context& c);

namespace {
constexpr uint32_t kTailString = 0x29;  // note info +29h: u8 string
constexpr uint32_t kHighWord = 0x12340000u;
constexpr uint32_t kLowE = 0, kHighE = 5;
constexpr uint32_t kString7 = rsxrns::kExtraSlot, kString8 = rsxrns::kExtraSlot + 1;
constexpr uint32_t kBassE = 0, kBassG = rsxr::kStockBassStrings - 1;
constexpr uint32_t kBassLowB = rsxr::kBassLowSlots[0], kBassHighC = rsxr::kBassHighSlots[0];

// The bass slot layout for one test, off again afterwards.
struct BassSlots {
    explicit BassSlots(bool on) { RsxrString7_SetBassTails(on); }

    ~BassSlots() { RsxrString7_SetBassTails(false); }
};

// CX after the hook for a tail of string `s`, the stock layer in CX before.
uint32_t Run(uint32_t s) {
    uint8_t info[0x40] = {};
    RsxrMid::Context c{};

    info[kTailString] = uint8_t(s);
    c.ebx = uint32_t(uintptr_t(info));
    c.ecx = kHighWord | ((s + rsxrtl::kTailBase) * rsxrtl::kTailStep);
    Rsxr_Mid_TL1(c);
    CHECK_EQ(c.ecx & ~0xFFFFu, kHighWord);
    CHECK_EQ(c.jump, 0u);

    return c.ecx & 0xFFFFu;
}
}  // namespace

TEST(tl1_stock_strings_keep_the_stock_layer) {
    for (uint32_t s = kLowE; s <= kHighE; ++s) {
        CHECK_EQ(Run(s), (s + rsxrtl::kTailBase) * rsxrtl::kTailStep);
    }
}

TEST(tl1_extra_strings_draw_in_front_of_the_low_e) {
    // Lower layer = drawn later = in front. Each string further outside is one step lower.
    CHECK_EQ(Run(kString7) + rsxrtl::kTailStep, Run(kLowE));
    CHECK_EQ(Run(kString8) + rsxrtl::kTailStep, Run(kString7));
}

TEST(tl1_extra_layers_stay_below_every_stock_layer) {
    for (uint32_t s = kLowE; s <= kHighE; ++s) {
        CHECK(Run(kString7) < Run(s));
        CHECK(Run(kString8) < Run(s));
    }
}

TEST(tl1_below_low_e_counts_from_the_first_extra_string) {
    CHECK_EQ(rsxrtl::BelowLowE(kLowE, false), 0u);
    CHECK_EQ(rsxrtl::BelowLowE(kHighE, false), 0u);
    CHECK_EQ(rsxrtl::BelowLowE(kString7, false), 1u);
    CHECK_EQ(rsxrtl::BelowLowE(kString8, false), 2u);
}

TEST(tl1_slots_past_capacity_keep_the_stock_layer) {
    const uint32_t past = uint32_t(rsxrns::kSlots);

    CHECK_EQ(Run(past), (past + rsxrtl::kTailBase) * rsxrtl::kTailStep);
}

TEST(tl1_stock_bass_keeps_the_stock_layer) {
    // A 4-string bass leaves the bass slot layout off; with it on, the stock bass strings still keep their layers.
    for (const bool on : {false, true}) {
        BassSlots bass(on);

        for (uint32_t s = kBassE; s <= kBassG; ++s) {
            CHECK_EQ(Run(s), rsxrtl::StockLayer(s));
        }
    }
}

TEST(tl1_guitar_b_string_keeps_its_layer_without_the_bass_layout) {
    BassSlots bass(false);

    CHECK_EQ(Run(kBassLowB), rsxrtl::StockLayer(kBassLowB));
    CHECK_EQ(Run(kBassHighC), rsxrtl::StockLayer(kBassHighC));
}

TEST(tl1_bass5_low_b_draws_in_front_of_the_low_e) {
    BassSlots bass(true);

    CHECK_EQ(Run(kBassLowB) + rsxrtl::kTailStep, Run(kBassE));

    for (uint32_t s = kBassE; s <= kBassG; ++s) {
        CHECK(Run(kBassLowB) < Run(s));
    }
}

TEST(tl1_bass6_order_follows_the_highway) {
    // Six-string bass, thickest first: B E A D G C. Each string further outside (towards the low B) is in front.
    BassSlots bass(true);
    const uint32_t order[] = {kBassLowB, kBassE, kBassE + 1, kBassG - 1, kBassG, kBassHighC};

    for (size_t i = 1; i < sizeof order / sizeof *order; ++i) {
        CHECK(Run(order[i - 1]) < Run(order[i]));
    }

    CHECK_EQ(Run(kBassHighC), rsxrtl::StockLayer(kBassHighC));
    CHECK_EQ(Run(kBassLowB), rsxrtl::TailLayer(kString7, false));
}

TEST(tl1_bass_below_low_e_follows_the_bass_low_slots) {
    CHECK_EQ(rsxrtl::BelowLowE(kBassLowB, true), 1u);
    CHECK_EQ(rsxrtl::BelowLowE(uint32_t(rsxr::kBassLowSlots[1]), true), 2u);
    CHECK_EQ(rsxrtl::BelowLowE(kBassHighC, true), 0u);
    CHECK_EQ(rsxrtl::BelowLowE(kBassLowB, false), 0u);
}
