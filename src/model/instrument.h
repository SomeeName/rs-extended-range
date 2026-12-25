#pragma once
#include <cstdint>

#include "model/tuning.h"

// The game's instrument layout as offsets, shared by all features.
namespace rsxr {
constexpr int kMaxGuitars = 8;              // guitars alive at once, for co-op, menus and the tuner
constexpr uint32_t kSessionGuitar = 0x37C;  // play session / player: Rnd_Guitar*
// The tuner players hold the same Rnd_Guitar* at the same offset.
constexpr uint32_t kTunerSessionGuitar = 0x2C;
constexpr uint32_t kGuitarStrings = 0x0C;  // Rnd_Guitar: GuitarStrings*
constexpr uint32_t kGuitarGrid = 0x10;
constexpr uint32_t kGuitarHead = 0x18;    // Rnd_Guitar: Rnd_Headstock*
constexpr uint32_t kGuitarInfo = 0x24;    // Rnd_Guitar: InstrumentInfo*
constexpr uint32_t kInfoKind = 0x00;      // InstrumentInfo: u8 instrument kind
constexpr uint32_t kInfoLefty = 0x09;     // InstrumentInfo: u8 non-zero = left-handed
constexpr uint32_t kInfoStrings = 0x0B;   // InstrumentInfo: u8 built string count (PSL1)
constexpr uint32_t kInfoFrets = 0x0C;     // InstrumentInfo: u8 fret rows, <= 26
constexpr uint32_t kInfoFretBars = 0x0D;  // InstrumentInfo: u8 fret bar count (25)
// InstrumentInfo: u32 bend direction per stock string, 1 for strings 0-2 and 0 for 3-5.
constexpr uint32_t kInfoStringMode = 0x20;
constexpr uint32_t kGridTail = 0x5C40;  // FretGrid tail, fretBar[26] x 0x38 first
// Instrument code for a bass in the detector and InstrumentInfo.
constexpr int kKindBass = 2;

constexpr bool IsBassKind(int kind) {
    return kind == kKindBass;
}

// Plain read, the caller guards faults.
inline uint8_t* GuitarInfo(const void* guitar) {
    return guitar ? *reinterpret_cast<uint8_t* const*>(static_cast<const uint8_t*>(guitar) + kGuitarInfo) : nullptr;
}

// The stock string each bass string sits next to. Low B and F# sit next to E, high C and F next to G.
constexpr uint8_t kBassNeighbour[kBassTuningSlots] = {0, 1, 2, 3, 0, 3, 0, 3};
}  // namespace rsxr
