#pragma once
#include "d3d/hookutil.h"
#include "d3d/sehread.h"
#include <windows.h>
#include <d3d9.h>

// The vtable hook of the ramp painter (swap_hook.cpp): which device is hooked. The ramp and RSMods-ramp parts read
// it; they never touch the vtable.
namespace rsxrswap {
constexpr unsigned kSlotSet = 65;  // IDirect3DDevice9 vtable: SetTexture
using SetTex = HRESULT(__stdcall*)(IDirect3DDevice9*, DWORD, IDirect3DBaseTexture9*);

struct HookState {
    rsxrd3d::VtHook vt;   // the device we hooked, its vtable and d3d9's SetTexture (orig.lo)
    bool overlayDrawing;  // render thread: the overlay is drawing, its binds are not ramps
    const RsxrSehReader mem{};
};

extern HookState g_hook;
}  // namespace rsxrswap
