#pragma once
#include <cstdint>

namespace rsxr {
constexpr int kLowB = 35;  // B1: base MIDI of string index 6
// Open-string base MIDI per slot. Guitar adds B1, F#1, C#1, G#0 below the low E. Bass adds low B0 (slot 4),
// high C3 (5), low F#0 (6) and high F3 (7), in that order as the string count grows.
constexpr unsigned kGuitarTuningSlots = 10;
constexpr unsigned kBassTuningSlots = 8;
constexpr int kGuitarOpenMidi[kGuitarTuningSlots] = {40, 45, 50, 55, 59, 64, kLowB, 30, 25, 20};
constexpr int kBassOpenMidi[kBassTuningSlots] = {28, 33, 38, 43, 23, 48, 18, 53};
constexpr int kNotActive = INT32_MIN;  // Rsxr_Base6 when not in 7-string mode
}  // namespace rsxr

// The game's std::vector<int16> (MSVC 2010): begin at +0, end at +4.
struct RsxrInt16Vec {
    const int16_t* begin;
    const int16_t* end;
};
