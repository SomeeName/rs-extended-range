#include "features/colours/colours.h"
#include "features/headstock/hooks.h"
#include "features/headstock/pegset.h"
#include "test.h"
#include "testutil.h"
#include <cmath>
#include <cstring>
#include <vector>

using namespace rsxrhead;

namespace {
// A PegSet as the stock ctor 0x59C190 leaves it in the native allocation: six slots, pegColor[6]
// at +0FCh (which lies where slots 6/7 go).
std::vector<uint8_t> StockCtorImage() {
    std::vector<uint8_t> m(kSize, 0xCD);

    *reinterpret_cast<uint32_t*>(&m[0]) = 0xFFFFFFFF;
    *reinterpret_cast<uint32_t*>(&m[4]) = 0;
    m[8] = 0;

    for (int s = 0; s < kStockSlots; ++s) {
        uint8_t* sl = &m[kSlots + s * kSlotStride];

        std::memset(sl, 0, 0x10);
        const float rgb[3] = {0.25f, 0.5f, 0.75f}, one = 1.0f;

        std::memcpy(sl + 0x10, rgb, 12);
        *reinterpret_cast<uint32_t*>(sl + 0x1C) = 1;
        std::memcpy(sl + 0x20, &one, 4);
        std::memcpy(sl + 0x24, &one, 4);
    }

    for (int i = 0; i < kStockSlots; ++i) {
        uint8_t* c = &m[kStockColours + i * kColourStride];

        c[0] = 0;

        for (int k = 0; k < 3; ++k) {
            *reinterpret_cast<uint32_t*>(c + 4 + 4 * k) = 0x3F000000u + uint32_t(i * 16 + k);
        }
    }

    return m;
}
}  // namespace

TEST(head_init_tail_gives_slots_6_7_slot_0s_defaults_and_moves_pegcolor) {
    std::vector<uint8_t> m = StockCtorImage();
    std::vector<uint8_t> before = m;

    InitTail(m.data());
    CHECK_EQ(*reinterpret_cast<const uint32_t*>(&m[kMagicOff]), kMagic);  // diagnostic only
    CHECK(std::memcmp(m.data(), before.data(), kStockColours) == 0);      // header + slots 0-5 untouched

    for (int s = kStockSlots; s < kCapacity; ++s) {
        CHECK(std::memcmp(Slot(m.data(), s), Slot(m.data(), 0), kSlotStride) == 0);
    }

    for (int i = 0; i < kCapacity; ++i) {
        CHECK(std::memcmp(&m[kColours + i * kColourStride], &before[kStockColours + (i < 6 ? i : 0) * kColourStride],
                          kColourStride) == 0);
    }

    CHECK_EQ(int(m[kTail]), kCapacity);
    CHECK_EQ(int(m[kTail + 1]), 0);
    CHECK(kColours + kCapacity * kColourStride == kTail);
    CHECK(kSlots + kCapacity * kSlotStride == kColours);
}

TEST(head_letter_seat_borrows_a_taken_slot_for_an_empty_one) {
    alignas(4) uint8_t ps[0x200] = {};
    const auto at = [&](int k) {
        return static_cast<uint32_t>(reinterpret_cast<uintptr_t>(rsxrhead::Slot(ps, k)));
    };

    CHECK_EQ(rsxrhead::LetterSeat(ps, 4), 0u);  // count 0
    *reinterpret_cast<uint16_t*>(ps + 4) = 6;
    CHECK_EQ(rsxrhead::LetterSeat(ps, 4), 0u);  // nothing taken

    for (int k = 0; k < 4; ++k) {
        rsxrhead::Slot(ps, k)[0] = 1;  // a stock 4-peg bass: slots 0-3 taken, 4/5 empty
    }

    CHECK_EQ(rsxrhead::LetterSeat(ps, 4), at(0));  // low B -> the E's peg
    CHECK_EQ(rsxrhead::LetterSeat(ps, 5), at(3));  // high C -> the G's peg
    rsxrhead::Slot(ps, 3)[0] = 0;
    CHECK_EQ(rsxrhead::LetterSeat(ps, 5), at(0));  // wraps round to the first taken slot
    CHECK(rsxrhead::LetterSeat(nullptr, 4) == 0u);
}

// Every PegSet is native while the Pegs group is written: the batch writes PSA1 / PSC1 before the first PegSet is
// constructed. IsNative never reads the PegSet.
TEST(head_native_follows_the_pegs_switch) {
    const uintptr_t saved = g_rsxr_native_pegset;
    const uint8_t* unreadable = reinterpret_cast<const uint8_t*>(uintptr_t(0x20));

    g_rsxr_native_pegset = 1;
    CHECK(IsNative(unreadable));  // no read of the PegSet
    CHECK(!IsNative(nullptr));
    g_rsxr_native_pegset = 0;
    CHECK(!IsNative(unreadable));
    g_rsxr_native_pegset = saved;
}

TEST(head_ctor_converts_every_pegset) {
    std::vector<uint8_t> m = StockCtorImage();

    Rsxr_PegSetCtor(m.data());
    CHECK_EQ(int(m[kTail]), kCapacity);
    CHECK_EQ(*reinterpret_cast<const uint32_t*>(&m[kMagicOff]), kMagic);
    Rsxr_PegSetCtor(nullptr);
}

TEST(head_loaded_counts_keep_the_load_and_start_with_six) {
    std::vector<uint8_t> m = StockCtorImage();

    InitTail(m.data());
    *reinterpret_cast<uint16_t*>(&m[kPegCount]) = 7;
    CHECK_EQ(LoadedCounts(m.data()), 6u);
    CHECK_EQ(int(*reinterpret_cast<uint16_t*>(&m[kPegCount])), 6);
    CHECK_EQ(int(m[kTail + 1]), 7);
    *reinterpret_cast<uint16_t*>(&m[kPegCount]) = 4;  // bass
    CHECK_EQ(LoadedCounts(m.data()), 4u);
    CHECK_EQ(int(m[kTail + 1]), 4);
    *reinterpret_cast<uint16_t*>(&m[kPegCount]) = 6;  // headstock_peg=0
    CHECK_EQ(LoadedCounts(m.data()), 6u);
    CHECK_EQ(int(m[kTail + 1]), 6);
}

TEST(head_named_colour_scales_the_7th_colour_like_string_0s_named_colour) {
    rsxrtest::Restore restore_g_rsxr_native_colours(g_rsxr_native_colours);

    for (uintptr_t enabled : {uintptr_t(0), uintptr_t(1)}) {
        g_rsxr_native_colours = enabled;
        std::vector<uint8_t> mgr(rsxrcolour::kSize, 0);
        const float lit[4] = {0.5f, 0.25f, 0.0f, 1.0f}, named[4] = {1.0f, 0.5f, 0.0f, 1.0f};

        for (uint32_t mode = 0; mode < 2; ++mode) {
            *reinterpret_cast<const float**>(&mgr[rsxrcolour::PtrOffset(mode, 1)]) = lit;
            *reinterpret_cast<const float**>(&mgr[rsxrcolour::PtrOffset(mode, 4)]) = named;
        }

        *reinterpret_cast<uint32_t*>(&mgr[0x348]) = 0;
        *reinterpret_cast<uint32_t*>(&mgr[0x34C]) = 1;
        const float fx[6] = {0.05f, 0.1f, 0.15f, 0.2f, 0.1f, 0.05f};
        float out[3];

        CHECK(NamedColour(mgr.data(), 0, fx, out));
        CHECK(out[0] == 0.1f && out[1] == 0.2f && out[2] == 0.3f);  // x2 = max(named) / max(lit)
        CHECK(NamedColour(mgr.data(), 1, fx, out));
        CHECK(out[0] == 0.4f && out[1] == 0.2f && out[2] == 0.1f);
        const float bright[6] = {0.1f, 0.2f, 0.4f, 0.4f, 0.2f, 0.1f};  // x2 -> 0.8 blue: capped at kPegPeak

        CHECK(NamedColour(mgr.data(), 0, bright, out));
        CHECK(std::fabs(out[0] - 0.125f) < 1e-6f && std::fabs(out[1] - 0.25f) < 1e-6f &&
              std::fabs(out[2] - kPegPeak) < 1e-6f);
        CHECK(!NamedColour(mgr.data(), 2, fx, out));
        CHECK(!NamedColour(nullptr, 0, fx, out));
        *reinterpret_cast<uint32_t*>(&mgr[0x348]) = 2;  // unknown colour mode: stock guard
        CHECK(!NamedColour(mgr.data(), 0, fx, out));
    }
}

TEST(head_tuner_nodes_are_the_arrow_and_the_letter) {
    CHECK(IsTunerNode("Locator_Arrow"));
    CHECK(IsTunerNode("locator_letter"));
    CHECK(IsTunerNode("LETTER_mesh"));
    CHECK(!IsTunerNode("peg_mesh"));
    CHECK(!IsTunerNode(""));
    CHECK(!IsTunerNode(nullptr));
}

TEST(peg_load_ring_is_fifo_and_empty_until_published) {
    LoadRing q;
    LoadRec r{};

    CHECK(q.Pop(r) == LoadRing::Empty);
    q.Push({0x1000, 7, 1});
    q.Push({0x2000, 6, 0});
    CHECK(q.Pop(r) == LoadRing::Got && r.ps == 0x1000 && r.loaded == 7 && r.slot6 == 1);
    CHECK(q.Pop(r) == LoadRing::Got && r.ps == 0x2000 && r.loaded == 6 && r.slot6 == 0);
    CHECK(q.Pop(r) == LoadRing::Empty);
    CHECK(q.DroppedCount() == 0);
}

TEST(peg_load_ring_never_skips_a_reserved_unpublished_slot) {
    // A producer reserved its index but has not published the payload yet (the old code advanced the
    // consumer past the empty slot for good): the consumer waits, then reads the real record once.
    LoadRing q;
    LoadRec r{};
    const long n = q.Reserve();

    CHECK(q.Pop(r) == LoadRing::Empty);
    CHECK(q.Pop(r) == LoadRing::Empty);
    q.Publish(n, {0xB, 7, 1});
    CHECK(q.Pop(r) == LoadRing::Got && r.ps == 0xB);
    CHECK(q.Pop(r) == LoadRing::Empty);
    CHECK_EQ(q.DroppedCount(), 0L);
}

TEST(peg_load_ring_overrun_drops_oldest_and_counts_it) {
    LoadRing q;
    LoadRec r{};

    for (uintptr_t i = 1; i <= 12; ++i) {
        q.Push({i, 7, 1});  // ring holds 8: 1..4 are lost
    }

    uintptr_t first = 0, got = 0;

    while (q.Pop(r) != LoadRing::Empty) {
        if (!first) {
            first = r.ps;
        }
        ++got;
    }

    CHECK_EQ(first, uintptr_t(5));
    CHECK_EQ(got, uintptr_t(8));
    CHECK_EQ(q.DroppedCount(), 4L);
}

TEST(peg_load_ring_delayed_producer_cannot_replace_a_newer_generation) {
    LoadRing q;
    LoadRec r{};
    const long delayed = q.Reserve();

    for (uintptr_t i = 1; i <= 8; ++i) {
        q.Push({i, 7, 1});
    }

    for (uintptr_t i = 1; i <= 7; ++i) {
        CHECK(q.Pop(r) == LoadRing::Got && r.ps == i);
    }

    q.Publish(delayed, {99, 6, 0});
    CHECK(q.Pop(r) == LoadRing::Got && r.ps == 8 && r.loaded == 7 && r.slot6 == 1);
    CHECK(q.Pop(r) == LoadRing::Empty);
    CHECK_EQ(q.DroppedCount(), 1L);
}
