#pragma once
#include <windows.h>
#include <d3d9.h>

// RSMods' own note ramps (swap_foreign.cpp): painted in place at their first bind.
namespace rsxrswap {
// Render thread, a bind of `tex` that is not a stock candidate: on stage 1, with RSMods present, an RSMods note ramp
// not yet painted with the current colours gets its band lines painted now, before the draw that follows the bind.
void OnForeign(DWORD stage, IDirect3DBaseTexture9* tex);
// Overlay status: RSMods ramps painted / left as they are since start.
unsigned ForeignPainted();
unsigned ForeignLeft();
// Tests: zero the counters and the log budget.
void ResetForeign();
}  // namespace rsxrswap
