#pragma once
#include "d3d/hookutil.h"
#include "d3d/sehread.h"
#include <windows.h>
#include <d3d9.h>

// The ramp painter's hooked device. The other parts read it and never touch the vtable.
namespace rsxrswap {
constexpr unsigned kSlotSet = 65;  // SetTexture
using SetTex = HRESULT(__stdcall*)(IDirect3DDevice9*, DWORD, IDirect3DBaseTexture9*);

struct HookState {
    rsxrd3d::VtHook vt;   // orig.lo is d3d9's SetTexture
    bool overlayDrawing;  // render thread, the overlay's binds are not ramps
    const RsxrSehReader mem{};
};

extern HookState g_hook;
}  // namespace rsxrswap
