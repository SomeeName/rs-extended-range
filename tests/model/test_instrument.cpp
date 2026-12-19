// model/instrument.h and model/slots.h: the instrument predicates and string counts every feature shares.
#include "model/instrument.h"
#include "model/slots.h"
#include "model/tuning.h"
#include "test.h"
#include <cstring>
#include <iterator>

// Catches: a bass check that also matches guitar (0/1) or another instrument code.
TEST(model_is_bass_kind_matches_only_the_bass_code) {
    for (int kind : {-1, 0, 1, 3, 255}) {
        CHECK(!rsxr::IsBassKind(kind));
    }

    CHECK(rsxr::IsBassKind(rsxr::kKindBass));
}

// Catches: a stock (6-string guitar / 4-string bass) or an unsupported count taken for an extended instrument.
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

// Catches: GuitarInfo reading the wrong offset, or dereferencing a null guitar.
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

// Catches: the bass neighbour table pointing an extended string at a missing stock string (>= 4) or a stock string
// away from itself; the low strings (B, F#) must sit next to the E, the high ones (C, F) next to the G.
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

// Catches: swapped bass / guitar limits, and GuitarStrings accepting a corrupt tuning size (0, 9, a bass count).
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

// Catches: a clamp that uses the other instrument's limits or lets a count outside them through.
TEST(model_clamp_strings) {
    const unsigned counts[] = {0, 3, 4, 5, 6, 7, 8, 9, 255};
    const unsigned bass[] = {4, 4, 4, 5, 6, 6, 6, 6, 6};
    const unsigned guitar[] = {6, 6, 6, 6, 6, 7, 8, 8, 8};

    for (size_t i = 0; i < std::size(counts); ++i) {
        CHECK_EQ(rsxr::ClampStrings(true, counts[i]), bass[i]);
        CHECK_EQ(rsxr::ClampStrings(false, counts[i]), guitar[i]);
    }
}

// Catches: a NativeIndex that is not the inverse of NativeSlot, or that accepts a slot the string count does not use.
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

// Catches: an open-MIDI table edit that breaks the extended strings (guitar low B / F#, bass low B / high C), whose
// pitches are a fourth below / above their neighbours.
TEST(model_open_midi_of_the_extended_strings) {
    CHECK_EQ(rsxr::kGuitarOpenMidi[6], rsxr::kGuitarOpenMidi[0] - 5);
    CHECK_EQ(rsxr::kGuitarOpenMidi[7], rsxr::kGuitarOpenMidi[6] - 5);
    CHECK_EQ(rsxr::kBassOpenMidi[4], rsxr::kBassOpenMidi[0] - 5);
    CHECK_EQ(rsxr::kBassOpenMidi[5], rsxr::kBassOpenMidi[3] + 5);
    CHECK_EQ(rsxr::kGuitarOpenMidi[8], rsxr::kGuitarOpenMidi[7] - 5);  // C#1
    CHECK_EQ(rsxr::kGuitarOpenMidi[9], rsxr::kGuitarOpenMidi[8] - 5);  // G#0
    CHECK_EQ(rsxr::kBassOpenMidi[6], rsxr::kBassOpenMidi[4] - 5);      // F#0
    CHECK_EQ(rsxr::kBassOpenMidi[7], rsxr::kBassOpenMidi[5] + 5);      // F3
}

// Catches: a slot order that puts a string out of pitch order. For every count the tuning tables describe, the
// strings counted from the thickest must rise in pitch, use each slot below the count once, and keep the stock
// strings in their stock slots.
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

    CHECK_EQ(rsxr::SlotOrder(false, 10, 0), 9);  // G#0
    CHECK_EQ(rsxr::SlotOrder(false, 10, 3), 6);  // B1
    CHECK_EQ(rsxr::SlotOrder(true, 8, 0), 6);    // F#0
    CHECK_EQ(rsxr::SlotOrder(true, 8, 7), 7);    // F3
    CHECK_EQ(rsxr::SlotOrder(true, 7, 6), 5);    // C3
}
