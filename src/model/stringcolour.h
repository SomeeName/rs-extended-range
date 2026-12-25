#pragma once

// Derived string colors, shared by the native color matrix and the native strings. RGB in 0..1.
namespace rsxrs7 {
// The added strings' atlas row in the native strings, string 0's row.
constexpr float kDefaultAtlasRow = 0.4f;
constexpr float kDefaultDim = 76.0f / 255.0f;  // 0x4C, the stock dimmed value (state 2)
}  // namespace rsxrs7

// The stock relation between state 1 and state 2 colors: same hue and saturation, max channel = dimValue.
void RsxrString7_DimColour(const float rgb[3], float dimValue, float out[3]);
// String 6's glow color (state 3), the hue at full value and saturation like stock. A grey is only scaled to max
// channel 1.
void RsxrString7_GlowColour(const float rgb[3], float out[3]);
