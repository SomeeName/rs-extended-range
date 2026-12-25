#pragma once
#include <cstddef>

#include "model/instrument.h"

namespace rsxr {
constexpr unsigned kStockGuitarStrings = 6;
constexpr unsigned kStockBassStrings = 4;

// The sites.json byte patches were generated for kPatchedCapacity, so the two must match.
constexpr unsigned kStringCapacity = 8;
constexpr unsigned kPatchedCapacity = 8;
static_assert(kStringCapacity == kPatchedCapacity, "sites.json byte patches are generated for kPatchedCapacity");

// Bass plays up to six strings until the bass code knows 7 and 8 strings (#552).
constexpr unsigned kPlayableBassStrings = 6;
constexpr unsigned kMaxGuitarSlots = kStringCapacity < kGuitarTuningSlots ? kStringCapacity : kGuitarTuningSlots;
constexpr unsigned kMaxBassSlots = kPlayableBassStrings;
static_assert(kMaxBassSlots <= kStringCapacity && kMaxBassSlots <= kBassTuningSlots, "bass slots fit the capacity");

// The most strings the chart formats can describe. The slot counts are what the mod plays.
constexpr int kMaxFormatStrings = 16;

constexpr unsigned MaxSlots(bool bass) {
    return bass ? kMaxBassSlots : kMaxGuitarSlots;
}

constexpr unsigned StockStrings(bool bass) {
    return bass ? kStockBassStrings : kStockGuitarStrings;
}

constexpr unsigned ClampStrings(bool bass, unsigned n) {
    return n < StockStrings(bass) ? StockStrings(bass) : n > MaxSlots(bass) ? MaxSlots(bass) : n;
}

constexpr bool IsExtendedGuitar(unsigned count) {
    return count > kStockGuitarStrings && count <= kMaxGuitarSlots;
}

constexpr bool IsExtendedBass(unsigned count) {
    return count > kStockBassStrings && count <= kMaxBassSlots;
}

// An extended count plays as given, anything else plays stock.
constexpr unsigned GuitarStrings(size_t entries) {
    return IsExtendedGuitar(unsigned(entries)) ? unsigned(entries) : kStockGuitarStrings;
}

// The extra bass strings in slot order, low B0 and F#0, high C3 and F3.
constexpr int kBassLowSlots[] = {4, 6};
constexpr int kBassHighSlots[] = {5, 7};
static_assert(sizeof kBassLowSlots + sizeof kBassHighSlots == sizeof(int) * (kBassTuningSlots - kStockBassStrings),
              "every extra bass slot is low or high");

// Extra strings below the low E: one for 5 and 6 strings, two for 7 and 8.
constexpr int BassLowExtras(int count) {
    return (count - int(kStockBassStrings) + 1) / 2;
}

// The game slot of string i counted from the thickest, for every count the tuning tables describe, else -1.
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

    const int extra = count - stockCount;

    return i < extra ? stockCount + (extra - 1 - i) : i - extra;
}

// SlotOrder limited to the counts the mod plays (docs/NATIVE-FORMAT.md, "String numbering").
constexpr int NativeSlot(bool bass, int count, int i) {
    return count > int(MaxSlots(bass)) ? -1 : SlotOrder(bass, count, i);
}

// Manifest keys of the slots. A chart lists the keys of its extra slots, so they tell the string count.
constexpr const char* kSlotKeys[] = {"RsxrString0", "RsxrString1", "RsxrString2", "RsxrString3", "RsxrString4",
                                     "RsxrString5", "RsxrString6", "RsxrString7", "RsxrString8", "RsxrString9"};
static_assert(sizeof kSlotKeys / sizeof *kSlotKeys == kGuitarTuningSlots, "a key for every slot");

// The string count whose extra slots all have their key bit set in `present`. A key past a missing one does not count.
constexpr unsigned CountFromKeys(bool bass, uint32_t present) {
    unsigned n = StockStrings(bass);

    while (n < MaxSlots(bass) && (present >> n & 1u)) {
        ++n;
    }

    return n;
}

// The inverse of NativeSlot, or -1.
constexpr int NativeIndex(bool bass, int count, int slot) {
    for (int i = 0; slot >= 0 && i < count; ++i) {
        if (NativeSlot(bass, count, i) == slot) {
            return i;
        }
    }

    return -1;
}
}  // namespace rsxr
