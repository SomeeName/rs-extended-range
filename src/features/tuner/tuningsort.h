#pragma once
#include <cstdint>
#include <string>

// Sorting and filtering songs by tuning with extended charts (issue #327,
// docs/architecture/08-tuner-and-tuning-names.md): the pure part (tuningsort.cpp, tests/tuner). The game side is
// hooks_names.cpp (Rsxr_TnSortKind / Rsxr_TnSortPost) and hooks_wrap.cpp (TSUM, TFLT).
//
// The song list sorts and groups rows by the sum of string0..5 and a key made of the six offsets (0x56D0B0 writes both
// into the row). Extended charts would land in the stock groups, so the sum of an extended chart is moved by a
// fixed base per kind (1000 for 7-string, 2000 for 8-string, 3000 for 5-string bass, 4000 for 6-string bass). Real
// offsets stay within a few octaves, so no extended sum can reach a stock sum or the range of another kind. Guitar
// charts also add the extra strings' offsets to the sum and append them to the key ("|-4"), so their tunings sort
// apart. A bass chart's extra strings are already part of string0..5.

namespace rsxrtn {

enum SortKind : uint32_t {
    kSortStock = 0,
    kSortSeven = 1,
    kSortEight = 2,
    kSortBass5 = 3,
    kSortBass6 = 4,
};

// The sum distance between two kinds.
constexpr int kSortBase = 1000;

// A classification packed into one value: the kind in bits 0-7, the 7th and 8th string offsets (clamped to
// -100..100) in bits 8-15 and 16-23 as signed bytes. 0 means a stock chart. The extra offsets are kept only for the
// guitar kinds that have them.
uint32_t SortPack(uint32_t kind, int t6, int t7);
uint32_t SortKindOf(uint32_t packed);
int SortExtra(uint32_t packed, int index);  // index 0 = the 7th string, 1 = the 8th string

// The row's sum for a chart whose six stock offsets add up to stockSum. A stock chart keeps stockSum.
int SortSum(uint32_t packed, int stockSum);
// The row's key for a chart whose six offsets printed back to back are stockKey. A stock chart keeps stockKey.
std::string SortKey(uint32_t packed, const std::string& stockKey);

}  // namespace rsxrtn
