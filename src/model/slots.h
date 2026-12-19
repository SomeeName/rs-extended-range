#pragma once
#include <cstddef>

#include "model/instrument.h"

// String counts and slot ranges of the instruments. Stock strings keep their indices; the extra strings follow them
// (guitar 6.. = the strings below the low E, bass 4 / 5 / 6 / 7 = low B / high C / low F# / high F, model/tuning.h).
// Limits that differ on purpose (a reader that only knows some strings) name their own constant instead of these.
namespace rsxr {
constexpr unsigned kStockGuitarStrings = 6;
constexpr unsigned kStockBassStrings = 4;

// The number of string slots every enlarged game structure has (fret grid rows, peg slots, chord records, detector
// tails and so on). Each feature derives its layout from this one value. The byte patches in sites.json were generated
// for kPatchedCapacity, so the two must match until the generators take the capacity as a parameter.
constexpr unsigned kStringCapacity = 8;
constexpr unsigned kPatchedCapacity = 8;
static_assert(kStringCapacity == kPatchedCapacity, "sites.json byte patches are generated for kPatchedCapacity");

// The strings the mod plays: guitar up to the capacity, bass up to six until the bass code knows the 7- and 8-string
// bass (issue #552). The tuning tables (model/tuning.h) already describe every slot.
constexpr unsigned kPlayableBassStrings = 6;
constexpr unsigned kMaxGuitarSlots = kStringCapacity < kGuitarTuningSlots ? kStringCapacity : kGuitarTuningSlots;
constexpr unsigned kMaxBassSlots = kPlayableBassStrings;
static_assert(kMaxBassSlots <= kStringCapacity && kMaxBassSlots <= kBassTuningSlots, "bass slots fit the capacity");

// The most strings the chart formats can describe: the extension block's STRS string count and the native manifest's
// "stringI" keys. This is a limit of the formats, which leave room for more strings than the model's slot counts
// above. The parsers accept up to this many strings, while the slot counts are what the mod can play.
constexpr int kMaxFormatStrings = 16;

constexpr unsigned MaxSlots(bool bass) {
    return bass ? kMaxBassSlots : kMaxGuitarSlots;
}

constexpr unsigned StockStrings(bool bass) {
    return bass ? kStockBassStrings : kStockGuitarStrings;
}

// A string count limited to what the instrument can have, from its stock count up to its slot count.
constexpr unsigned ClampStrings(bool bass, unsigned n) {
    return n < StockStrings(bass) ? StockStrings(bass) : n > MaxSlots(bass) ? MaxSlots(bass) : n;
}

// An extended instrument's built string count: guitar 7 up to its slots, bass 5 up to its slots.
constexpr bool IsExtendedGuitar(unsigned count) {
    return count > kStockGuitarStrings && count <= kMaxGuitarSlots;
}

constexpr bool IsExtendedBass(unsigned count) {
    return count > kStockBassStrings && count <= kMaxBassSlots;
}

// A guitar arrangement's string count from its SNG tuning entries: an extended count as given, anything else plays
// stock.
constexpr unsigned GuitarStrings(size_t entries) {
    return IsExtendedGuitar(unsigned(entries)) ? unsigned(entries) : kStockGuitarStrings;
}

// The extra bass strings in slot order: the low ones (B0, F#0) and the high ones (C3, F3), the order a bass adds them.
constexpr int kBassLowSlots[] = {4, 6};
constexpr int kBassHighSlots[] = {5, 7};
static_assert(sizeof kBassLowSlots + sizeof kBassHighSlots == sizeof(int) * (kBassTuningSlots - kStockBassStrings),
              "every extra bass slot is low or high");

// How many of a bass's extra strings are below the low E: one for 5 and 6 strings, two for 7 and 8.
constexpr int BassLowExtras(int count) {
    return (count - int(kStockBassStrings) + 1) / 2;
}

// The game slot of string i of a `count`-string instrument, counted from the thickest string, for every count the
// tuning tables describe (guitar 6 to 10, bass 4 to 8); -1 outside them. NativeSlot limits it to the counts the mod
// plays.
constexpr int SlotOrder(bool bass, int count, int i) {
    const int stockCount = int(StockStrings(bass));
    const int tableCount = int(bass ? kBassTuningSlots : kGuitarTuningSlots);

    if (count < stockCount || count > tableCount || i < 0 || i >= count) {
        return -1;
    }

    if (bass) {
        const int low = BassLowExtras(count);

        if (i < low) {
            return kBassLowSlots[low - 1 - i];
        }

        const int stock = i - low;

        return stock < stockCount ? stock : kBassHighSlots[stock - stockCount];
    }

    const int extra = count - stockCount;  // strings below the low E

    return i < extra ? stockCount + (extra - 1 - i) : i - extra;
}

// The game slot of string i of a native chart, counted from the thickest (docs/NATIVE-FORMAT.md, "String
// numbering"); -1 for a string count the instrument does not have.
constexpr int NativeSlot(bool bass, int count, int i) {
    return count > int(MaxSlots(bass)) ? -1 : SlotOrder(bass, count, i);
}

// The manifest key of a string slot ("RsxrString<slot>"; the stock slots use the game's own keys). A chart lists the
// keys of its extra slots, so the keys present tell the arrangement's string count.
constexpr const char* kSlotKeys[] = {"RsxrString0", "RsxrString1", "RsxrString2", "RsxrString3", "RsxrString4",
                                     "RsxrString5", "RsxrString6", "RsxrString7", "RsxrString8", "RsxrString9"};
static_assert(sizeof kSlotKeys / sizeof *kSlotKeys == kGuitarTuningSlots, "a key for every slot");

// The string count whose extra slots (StockStrings(bass) and up, in the order the instrument adds them) all have their
// manifest key, bit `slot` of `present` set: the stock count when the first extra slot is missing, at most MaxSlots.
// A key past a missing one does not count.
constexpr unsigned CountFromKeys(bool bass, uint32_t present) {
    unsigned n = StockStrings(bass);

    while (n < MaxSlots(bass) && (present >> n & 1u)) {
        ++n;
    }

    return n;
}

// The inverse of NativeSlot: the index, counted from the thickest string, of the string in game slot `slot` of a
// native chart; -1 for a string count the instrument does not have or a slot that count does not use.
constexpr int NativeIndex(bool bass, int count, int slot) {
    for (int i = 0; slot >= 0 && i < count; ++i) {
        if (NativeSlot(bass, count, i) == slot) {
            return i;
        }
    }

    return -1;
}
}  // namespace rsxr
