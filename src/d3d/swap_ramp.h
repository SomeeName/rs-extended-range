#pragma once
#include "d3d/swap.h"
#include "features/colours/colours.h"
#include <windows.h>
#include <d3d9.h>

// The stock color ramps, painted in place on the render thread and again when the color changes.
namespace rsxrswap {
struct RampState {
    RsxrSwapCfg cfg = {{kRsxrDefaultColour, kRsxrDefaultColour}};
    CRITICAL_SECTION* listLock;  // the game's NiTexture list lock
    uintptr_t d3d9Lo, d3d9Hi;
    RsxrSwapValidator validator;  // tests replace the engine revalidation
    volatile bool injectFault;
    volatile LONG recolourReq;  // set by RsxrSwap_RequestRecolour for the render thread
    volatile LONG recolourRgb[2] = {LONG(kRsxrDefaultColour), LONG(kRsxrDefaultColour)};
    // Render thread only.
    uint32_t rgb8[2] = {0xFFFFFFFF, 0xFFFFFFFF};  // the eighth string's colors of the last Recolour
    uint32_t colourGeneration;                    // a ramp painted with older colors is painted again
    RsxrCand* processing;                         // for the fault handler
};

extern RampState g_ramp;

// Render thread, every SetTexture. Paints what is due, never changes the bind.
void OnSet(IDirect3DDevice9* dev, DWORD stage, IDirect3DBaseTexture9* tex);
// After a fault in OnSet, unlocks what a paint left locked and refuses its candidate.
void AfterFault();
// Tests. Clears the request flags and the color generation.
void ResetRamp();
}  // namespace rsxrswap
