#pragma once
#include <cstdint>

// The tuning of the extended strings, shared by the pitch, publication and colour code.
namespace rsxr {
constexpr int kLowB = 35;  // B1: base MIDI of string index 6
// Open-string base MIDI per string slot, in the standard extended-range tunings. Guitar: E2 A2 D3 G3 B3 E4 in the
// stock slots, then the strings below the low E: B1, F#1, C#1, G#0 (7th to 10th string, a fourth apart).
// Bass: E1 A1 D2 G2 in the stock slots, then low B0 (slot 4), high C3 (5), low F#0 (6) and high F3 (7): a 5-string
// adds the low B, a 6-string the high C, a 7-string the low F#, an 8-string the high F.
constexpr unsigned kGuitarTuningSlots = 10;
constexpr unsigned kBassTuningSlots = 8;
constexpr int kGuitarOpenMidi[kGuitarTuningSlots] = {40, 45, 50, 55, 59, 64, kLowB, 30, 25, 20};
constexpr int kBassOpenMidi[kBassTuningSlots] = {28, 33, 38, 43, 23, 48, 18, 53};
constexpr int kNotActive = INT32_MIN;  // Rsxr_Base6: not in 7-string mode
}  // namespace rsxr

// The game's std::vector<int16> (MSVC 2010): begin at +0, end at +4.
struct RsxrInt16Vec {
    const int16_t* begin;
    const int16_t* end;
};
