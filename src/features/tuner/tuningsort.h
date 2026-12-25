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

// The tuning filter of Nonstop Play (issue #620): extra entries for extended tunings after the stock nine (ANY TUNING
// and eight six-string tunings, filter ids 0..8). Each entry has a stable filter id, kFilterBase + its row in the
// table, which the game saves with the profile, so rows are only ever appended. A saved id the game does not list (mod
// removed, names off) makes the game reset the filter to ANY TUNING (0x67C010).
constexpr uint32_t kFilterBase = 100;
// The game side (CONFIRMED, September 2022 exe): the song list menu built by 0x67A630 keeps the filter ids in a
// vector<int> at +2F0h and the labels in a vector of game strings at +2FCh (begin, end, capacity); the filter state
// passed to the per-song check 0x4ED5B0 keeps the selected id at +A8h.
constexpr uint32_t kFilterIdsAt = 0x2F0;
constexpr uint32_t kFilterLabelsAt = 0x2FC;
constexpr uint32_t kFilterSelectedAt = 0xA8;

struct FilterEntry {
    uint32_t kind;  // kSortSeven .. kSortBass6
    int t[8];       // guitar: string0..5, RsxrString6, RsxrString7; bass: string0..5 (the low B is string 4)
};

uint32_t FilterCount();
const FilterEntry* FilterAt(uint32_t index);  // nullptr past the end
// The entry behind a filter id, or nullptr for the stock ids and unknown ones.
const FilterEntry* FilterOf(uint32_t id);
// The entry's string count (7, 8, 5 or 6) and its canonical name (tuningname.h, without the mark).
int FilterStrings(const FilterEntry& e);
const char* FilterName(const FilterEntry& e);
// A song with the classification `kind` and offsets t (same layout as FilterEntry::t) matches the entry when the kind
// is the same and both tunings have the same canonical name. A tuning without a name never matches.
bool FilterMatch(const FilterEntry& e, uint32_t kind, const int t[8]);

}  // namespace rsxrtn
