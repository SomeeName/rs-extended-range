#pragma once
#include <windows.h>
#include <d3d9.h>

namespace rsxrswap {
// Render thread, a bind that is not a stock candidate. With RSMods present, an RSMods note ramp on stage 1 not yet
// painted with the current colors gets its band lines now, before the draw.
void OnForeign(DWORD stage, IDirect3DBaseTexture9* tex);
// Overlay status, RSMods ramps painted since start.
unsigned ForeignPainted();
unsigned ForeignLeft();
// Tests. Zeroes the counters and the log budget.
void ResetForeign();
}  // namespace rsxrswap
