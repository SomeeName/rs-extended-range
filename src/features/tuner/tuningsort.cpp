#include "features/tuner/tuningsort.h"
#include "features/tuner/tuningname.h"
#include <cstring>
#include <iterator>

namespace rsxrtn {
namespace {
constexpr int kExtraLimit = 100;

uint32_t Byte(int v) {
    v = v < -kExtraLimit ? -kExtraLimit : v > kExtraLimit ? kExtraLimit : v;

    return uint32_t(uint8_t(int8_t(v)));
}

// How many extra string offsets a kind adds to the sum and the key.
int ExtraCount(uint32_t kind) {
    return kind == kSortSeven ? 1 : kind == kSortEight ? 2 : 0;
}
}  // namespace

uint32_t SortPack(uint32_t kind, int t6, int t7) {
    if (kind == kSortStock || kind > kSortBass6) {
        return 0;
    }

    const int extras = ExtraCount(kind);

    return kind | (extras > 0 ? Byte(t6) << 8 : 0) | (extras > 1 ? Byte(t7) << 16 : 0);
}

uint32_t SortKindOf(uint32_t packed) {
    const uint32_t kind = packed & 0xFF;

    return kind > kSortBass6 ? kSortStock : kind;
}

int SortExtra(uint32_t packed, int index) {
    return index < 0 || index > 1 ? 0 : int(int8_t(uint8_t(packed >> (8 + 8 * index))));
}

int SortSum(uint32_t packed, int stockSum) {
    const uint32_t kind = SortKindOf(packed);
    int sum = stockSum + kSortBase * int(kind);

    for (int i = 0; i < ExtraCount(kind); ++i) {
        sum += SortExtra(packed, i);
    }

    return sum;
}

std::string SortKey(uint32_t packed, const std::string& stockKey) {
    const uint32_t kind = SortKindOf(packed);
    std::string key = stockKey;

    for (int i = 0; i < ExtraCount(kind); ++i) {
        key += '|';
        key += std::to_string(SortExtra(packed, i));
    }

    return key;
}

namespace {
// Common extended tunings, one or two per kind (keep it short: the game's list shows nine rows at a time). Append
// only: a row's position is its filter id.
constexpr int kStd = 0;    // B Standard (7 and 5/6 strings) and F# Standard (8 strings): no offset
constexpr int kTone = -2;  // a whole step down: A Standard, E Standard 8Str, the drop of the lowest string
constexpr FilterEntry kFilters[] = {
    {kSortSeven, {kStd, kStd, kStd, kStd, kStd, kStd, kStd, 0}},             // B Standard 7Str
    {kSortSeven, {kStd, kStd, kStd, kStd, kStd, kStd, kTone, 0}},            // Drop A 7Str
    {kSortSeven, {kTone, kTone, kTone, kTone, kTone, kTone, kTone, 0}},      // A Standard 7Str
    {kSortEight, {kStd, kStd, kStd, kStd, kStd, kStd, kStd, kStd}},          // F# Standard 8Str
    {kSortEight, {kTone, kTone, kTone, kTone, kTone, kTone, kTone, kTone}},  // E Standard 8Str
    {kSortBass5, {kStd, kStd, kStd, kStd, kStd, kStd, 0, 0}},                // B Standard 5Str
    {kSortBass6, {kStd, kStd, kStd, kStd, kStd, kStd, 0, 0}},                // B Standard 6Str
};
constexpr int kBass5 = 5, kBass6 = 6, kGuitar7 = 7, kGuitar8 = 8;
}  // namespace

uint32_t FilterCount() {
    return uint32_t(std::size(kFilters));
}

const FilterEntry* FilterAt(uint32_t index) {
    return index < FilterCount() ? &kFilters[index] : nullptr;
}

const FilterEntry* FilterOf(uint32_t id) {
    return id >= kFilterBase ? FilterAt(id - kFilterBase) : nullptr;
}

int FilterStrings(const FilterEntry& e) {
    switch (e.kind) {
        case kSortSeven:
            return kGuitar7;
        case kSortEight:
            return kGuitar8;
        case kSortBass5:
            return kBass5;
        case kSortBass6:
            return kBass6;
        default:
            return 0;
    }
}

namespace {
const char* NameOf(uint32_t kind, const int t[8]) {
    switch (kind) {
        case kSortSeven:
            return Name7(t);
        case kSortEight:
            return Name8(t);
        case kSortBass5:
            return NameBass(t, kBass5);
        case kSortBass6:
            return NameBass(t, kBass6);
        default:
            return nullptr;
    }
}
}  // namespace

const char* FilterName(const FilterEntry& e) {
    return NameOf(e.kind, e.t);
}

bool FilterMatch(const FilterEntry& e, uint32_t kind, const int t[8]) {
    if (!t || kind != e.kind) {
        return false;
    }

    const char* want = FilterName(e);
    const char* have = NameOf(kind, t);

    return want && have && std::strcmp(want, have) == 0;
}

}  // namespace rsxrtn
