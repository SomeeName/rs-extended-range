#pragma once
#include "d3d/swap.h"
#include "features/colours/colours.h"
#include <windows.h>
#include <d3d9.h>

// The stock colour ramps (swap_ramp.cpp): candidates found by the worker are painted in place on the render thread,
// and painted again when the colour changes.
namespace rsxrswap {
struct RampState {
    RsxrSwapCfg cfg = {{kRsxrDefaultColour, kRsxrDefaultColour}};
    CRITICAL_SECTION* listLock;   // the game's NiTexture list lock
    uintptr_t d3d9Lo, d3d9Hi;     // d3d9.dll's image
    RsxrSwapValidator validator;  // tests: replaces the engine revalidation
    volatile bool injectFault;
    volatile LONG recolourReq;  // RsxrSwap_RequestRecolour -> the render thread (OnSet)
    volatile LONG recolourRgb[2] = {LONG(kRsxrDefaultColour), LONG(kRsxrDefaultColour)};
    // Render thread only.
    uint32_t rgb8[2] = {0xFFFFFFFF, 0xFFFFFFFF};  // the eighth string's colours of the last Recolour (none yet)
    uint32_t colourGeneration;  // counts colour changes; a ramp painted with older colours is painted again
    RsxrCand* processing;       // the candidate Process works on (fault handler)
};

extern RampState g_ramp;

// Render thread, every SetTexture on the hooked device: paints what is due. Never changes the bind.
void OnSet(IDirect3DDevice9* dev, DWORD stage, IDirect3DBaseTexture9* tex);
// After a fault inside OnSet: unlock what a paint left locked, refuse the candidate it worked on.
void AfterFault();
// Tests: clears the request flags and the colour generation.
void ResetRamp();
}  // namespace rsxrswap
