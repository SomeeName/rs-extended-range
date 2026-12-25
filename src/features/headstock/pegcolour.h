#pragma once
#include <cstdint>

namespace rsxrpegcolour {
// For the native, loaded PegSet only, and the caller verifies ownership. Keeps the copied named colors current after
// an external palette or mode change. Animation scalars are untouched.
unsigned Refresh(uint8_t* pegset, const uint8_t* manager, uint32_t player);
// The [mode * 3 + channel] palette an extra peg's named color comes from (rsxrhead::NamedColour), written into buf.
// Peg index 6, the 7th string, uses g_rsxr_fx_rgb and index 7, the 8th string, uses rsxrcolour::Colour8.
const float* ExtraPalette(uint32_t index, float buf[6]);
}  // namespace rsxrpegcolour
