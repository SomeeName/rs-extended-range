#include "features/tuner/tuningsort.h"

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

}  // namespace rsxrtn
