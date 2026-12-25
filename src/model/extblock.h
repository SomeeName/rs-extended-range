#pragma once
#include "model/slots.h"
#include <cstddef>
#include <cstdint>
#include <vector>

// The SNG extension block follows the stock MetaData inside the zlib stream, so a stock game never sees it.
namespace rsxrext {

// Size of the stock SNG chord template record, which Parse's `templates` counts.
constexpr uint32_t kTemplateSize = 0x48;

constexpr uint32_t kHeaderSize = 16;
constexpr uint32_t kSectionHeader = 12;
constexpr uint16_t kVersion = 1;
constexpr uint16_t kSectionVersion = 1;
constexpr uint16_t kFlagCritical = 1;
constexpr int kMaxStrings = rsxr::kMaxFormatStrings;
constexpr int kMaxFret = 24;
constexpr int kMaxFinger = 4;
constexpr int kMaxBends = 32;
constexpr int kInstrumentGuitar = 0;
constexpr int kInstrumentBass = 1;  // 5 or 6 strings, no columns, six tuning entries
constexpr int kMinBassStrings = 5;
constexpr int kMaxBassStrings = 6;

struct Bend {
    float time;
    float step;
    uint32_t reserved;
};

struct Tech {
    uint32_t mask = 0;
    int8_t slideTo = -1;
    int8_t slideUnpitchTo = -1;
    int16_t vibrato = 0;
    std::vector<Bend> bends;
};

struct Block {
    int instrument = 0;
    int stringCount = 0;
    std::vector<int> strings;
    bool hasTemplates = false;  // absent: every column -1
    bool hasChordNotes = false;
    std::vector<int8_t> fret, finger;  // [template * columns + column]
    std::vector<Tech> tech;            // [chordNotes * columns + column]
    int skipped = 0;

    int Columns() const { return static_cast<int>(strings.size()); }

    int Column(int string) const;
    bool TemplateColumn(uint32_t t, int string, int* fretOut, int* fingerOut) const;
    // SNG_Level_FixupChordNotes 0x55D490 drops a chord note's ChordNotes record and panel bit when no stock string
    // needs them. A played string needs them unless the note mask has bit 8, then only one with a technique bit does.
    bool NeedsChordNotes(uint32_t t, int32_t chordNotes, uint32_t noteMask) const;
};

enum class Status {
    None,  // no bytes after MetaData
    Ok,
    NotBlock,
    Unsupported,
    Invalid,
};
const char* StatusName(Status s);

// Anything but Ok leaves *out unspecified and `why` holds the reason.
Status Parse(const uint8_t* p, size_t n, uint32_t templates, uint32_t chordNotes, uint32_t tuning, Block* out,
             char* why, size_t whyLen);

}  // namespace rsxrext
