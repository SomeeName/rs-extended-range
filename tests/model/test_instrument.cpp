// Instrument predicates and string counts shared by every feature.
#include "model/instrument.h"
#include "model/slots.h"
#include "model/tuning.h"
#include "test.h"
#include <cstring>
#include <iterator>

TEST(model_is_bass_kind_matches_only_the_bass_code) {
    for (int kind : {-1, 0, 1, 3, 255}) {
        CHECK(!rsxr::IsBassKind(kind));
    }

    CHECK(rsxr::IsBassKind(rsxr::kKindBass));
}

// Stock counts and unsupported counts are not extended instruments.
TEST(model_extended_string_counts) {
    struct Row {
        unsigned count;
        bool guitar, bass;
    };

    const Row rows[] = {{0, false, false}, {4, false, false}, {5, false, true},  {6, false, true},
                        {7, true, false},  {8, true, false},  {9, false, false}, {0xFFFFFFFFu, false, false}};

    for (const Row& r : rows) {
        CHECK_EQ(rsxr::IsExtendedGuitar(r.count), r.guitar);
        CHECK_EQ(rsxr::IsExtendedBass(r.count), r.bass);
    }
}

TEST(model_guitar_info_reads_the_info_pointer) {
    uint8_t info[0x10] = {};
    uint8_t guitar[0x40] = {};
    uint8_t* p = info;

    std::memcpy(guitar + rsxr::kGuitarInfo, &p, sizeof p);
    CHECK(rsxr::GuitarInfo(guitar) == info);
    CHECK(rsxr::GuitarInfo(nullptr) == nullptr);
    std::memset(guitar + rsxr::kGuitarInfo, 0, sizeof p);
    CHECK(rsxr::GuitarInfo(guitar) == nullptr);
}

// Each extended bass string sits next to a stock string. B and F# next to the E, C and F next to the G.
TEST(model_bass_neighbour_table) {
    for (unsigned s = 0; s < rsxr::kStockBassStrings; ++s) {
        CHECK_EQ(static_cast<unsigned>(rsxr::kBassNeighbour[s]), s);
    }

    CHECK_EQ(static_cast<unsigned>(rsxr::kBassNeighbour[4]), 0u);
    CHECK_EQ(static_cast<unsigned>(rsxr::kBassNeighbour[5]), 3u);
    CHECK_EQ(static_cast<unsigned>(rsxr::kBassNeighbour[6]), 0u);
    CHECK_EQ(static_cast<unsigned>(rsxr::kBassNeighbour[7]), 3u);
    CHECK_EQ(sizeof rsxr::kBassNeighbour, size_t{rsxr::kBassTuningSlots});
}

// Bass and guitar limits are not swapped, and GuitarStrings rejects corrupt tuning sizes.
TEST(model_slot_limits_and_guitar_strings) {
    CHECK_EQ(rsxr::MaxSlots(false), 8u);
    CHECK_EQ(rsxr::MaxSlots(true), 6u);
    CHECK_EQ(rsxr::StockStrings(false), 6u);
    CHECK_EQ(rsxr::StockStrings(true), 4u);

    const size_t entries[] = {0, 4, 5, 6, 7, 8, 9, 100};
    const unsigned want[] = {6, 6, 6, 6, 7, 8, 6, 6};

    for (size_t i = 0; i < std::size(entries); ++i) {
        CHECK_EQ(rsxr::GuitarStrings(entries[i]), want[i]);
    }
}

// The clamp uses the limits of the right instrument.
TEST(model_clamp_strings) {
    const unsigned counts[] = {0, 3, 4, 5, 6, 7, 8, 9, 255};
    const unsigned bass[] = {4, 4, 4, 5, 6, 6, 6, 6, 6};
    const unsigned guitar[] = {6, 6, 6, 6, 6, 7, 8, 8, 8};

    for (size_t i = 0; i < std::size(counts); ++i) {
        CHECK_EQ(rsxr::ClampStrings(true, counts[i]), bass[i]);
        CHECK_EQ(rsxr::ClampStrings(false, counts[i]), guitar[i]);
    }
}

// NativeIndex is the inverse of NativeSlot and rejects slots the string count does not use.
TEST(model_native_index_inverts_native_slot) {
    for (int bass = 0; bass < 2; ++bass) {
        for (int count = 0; count <= 9; ++count) {
            const bool valid = rsxr::NativeSlot(bass != 0, count, 0) >= 0;

            for (int i = 0; i < count; ++i) {
                const int slot = rsxr::NativeSlot(bass != 0, count, i);

                CHECK_EQ(rsxr::NativeIndex(bass != 0, count, slot), valid ? i : -1);
            }

            CHECK_EQ(rsxr::NativeIndex(bass != 0, count, -1), -1);
            CHECK_EQ(rsxr::NativeIndex(bass != 0, count, count), -1);
        }
    }

    CHECK_EQ(rsxr::NativeIndex(false, 7, 6), 0);
    CHECK_EQ(rsxr::NativeIndex(false, 8, 7), 0);
    CHECK_EQ(rsxr::NativeIndex(true, 5, 4), 0);
}

// Extended open strings sit a fourth below or above their neighbors.
TEST(model_open_midi_of_the_extended_strings) {
    CHECK_EQ(rsxr::kGuitarOpenMidi[6], rsxr::kGuitarOpenMidi[0] - 5);
    CHECK_EQ(rsxr::kGuitarOpenMidi[7], rsxr::kGuitarOpenMidi[6] - 5);
    CHECK_EQ(rsxr::kBassOpenMidi[4], rsxr::kBassOpenMidi[0] - 5);
    CHECK_EQ(rsxr::kBassOpenMidi[5], rsxr::kBassOpenMidi[3] + 5);
    CHECK_EQ(rsxr::kGuitarOpenMidi[8], rsxr::kGuitarOpenMidi[7] - 5);
    CHECK_EQ(rsxr::kGuitarOpenMidi[9], rsxr::kGuitarOpenMidi[8] - 5);
    CHECK_EQ(rsxr::kBassOpenMidi[6], rsxr::kBassOpenMidi[4] - 5);
    CHECK_EQ(rsxr::kBassOpenMidi[7], rsxr::kBassOpenMidi[5] + 5);
}

// For every count, strings counted from the thickest rise in pitch, use each slot below the count once and
// keep the stock strings in their stock slots.
TEST(model_slot_order_follows_the_pitch) {
    for (int bass = 0; bass < 2; ++bass) {
        const int* open = bass ? rsxr::kBassOpenMidi : rsxr::kGuitarOpenMidi;
        const int stock = int(rsxr::StockStrings(bass != 0));
        const int table = int(bass ? rsxr::kBassTuningSlots : rsxr::kGuitarTuningSlots);

        for (int count = stock; count <= table; ++count) {
            unsigned used = 0;
            int last = -1;

            for (int i = 0; i < count; ++i) {
                const int slot = rsxr::SlotOrder(bass != 0, count, i);

                CHECK(slot >= 0 && slot < count);
                CHECK(open[slot] > last);
                last = open[slot];
                used |= 1u << slot;
            }

            CHECK_EQ(used, (1u << count) - 1);
            CHECK_EQ(rsxr::SlotOrder(bass != 0, count, count), -1);
        }

        CHECK_EQ(rsxr::SlotOrder(bass != 0, table + 1, 0), -1);
        CHECK_EQ(rsxr::SlotOrder(bass != 0, stock - 1, 0), -1);
    }

    CHECK_EQ(rsxr::SlotOrder(false, 10, 0), 9);
    CHECK_EQ(rsxr::SlotOrder(false, 10, 3), 6);
    CHECK_EQ(rsxr::SlotOrder(true, 8, 0), 6);
    CHECK_EQ(rsxr::SlotOrder(true, 8, 7), 7);
    CHECK_EQ(rsxr::SlotOrder(true, 7, 6), 5);
}
