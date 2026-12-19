// The SetTexture vtable hook of the ramp painter: patches slot 65 of the game device's vtable with a hot-patchable
// thunk, keeps it in place (Recheck), and runs the render-thread work of swap_ramp.cpp inside an SEH guard. It never
// changes what is bound.
#include "d3d/swap_hook.h"
#include "d3d/hookutil.h"
#include "d3d/swap.h"
#include "d3d/swap_ramp.h"
#include "features/colours/colours.h"
#include "platform/seh.h"
#include "platform/xinputmodule.h"
#include <cstdio>
#include <cstring>

extern "C" HRESULT __stdcall Rsxr_SetTextureHook(IDirect3DDevice9* dev, DWORD stage, IDirect3DBaseTexture9* tex);

// Hot-patchable thunks: the first 5 bytes are relocatable whole instructions, so a trampoline hooker
// (RSMods' MemUtil::TrampHook reads vTable[65] from its dummy device) can hook this slot after us.
extern "C" __declspec(naked) void Rsxr_Thunk_SetTexture() {
    __asm {
        mov edi, edi
        push ebp
        mov ebp, esp
        pop ebp
        jmp Rsxr_SetTextureHook
    }
}

namespace rsxrswap {
HookState g_hook;
}  // namespace rsxrswap

namespace {
using rsxrd3d::LogQuiet;
using rsxrswap::g_hook;
using rsxrswap::kSlotSet;

// One slot (thunk.hi = 0): SetTexture.
const rsxrd3d::VtSlotPair kSlots{"ramp", kSlotSet, {reinterpret_cast<uintptr_t>(&Rsxr_Thunk_SetTexture), 0}};

// d3d9's entry point of slot 65 (SetTexture).
rsxrswap::SetTex OrigSet() {
    return reinterpret_cast<rsxrswap::SetTex>(g_hook.vt.orig.lo);
}

// The destination of the jump at an inline-hooked entry point (E9 / EB / FF25), or 0.
uintptr_t JumpTarget(uintptr_t fn) {
    uint8_t b[6] = {};
    if (!g_hook.mem.Read(fn, b, sizeof b)) {
        return 0;
    }

    if (b[0] == 0xE9) {
        int32_t r;

        std::memcpy(&r, b + 1, 4);
        return fn + 5 + r;
    }

    if (b[0] == 0xEB) {
        return fn + 2 + int8_t(b[1]);
    }

    if (b[0] == 0xFF && b[1] == 0x25) {
        uint32_t slot, dest = 0;

        std::memcpy(&slot, b + 2, 4);
        return g_hook.mem.Read(slot, &dest, 4) ? dest : 0;
    }

    return 0;
}

// Where a d3d9 entry point really goes: "d3d9.dll", or "inline-hooked -> <module>".
void DescribeBody(uintptr_t fn, char* out, size_t n) {
    char mod[MAX_PATH];
    const uintptr_t to = JumpTarget(fn);

    rsxrd3d::ModuleName(reinterpret_cast<const void*>(to ? to : fn), mod, sizeof mod);
    if (to) {
        std::snprintf(out, n, "inline-hooked -> %s", mod);
    } else {
        std::snprintf(out, n, "%s", mod);
    }
}
}  // namespace

extern "C" HRESULT __stdcall Rsxr_SetTextureHook(IDirect3DDevice9* dev, DWORD stage, IDirect3DBaseTexture9* tex) {
    __try {
        rsxrswap::OnSet(dev, stage, tex);
    } __except (Rsxr_FaultFilter(GetExceptionCode())) {
        rsxrswap::AfterFault();
    }

    return OrigSet()(dev, stage, tex);
}

bool RsxrSwap_InstallOn(void* device) {
    if (!device) {
        return false;
    }

    const rsxrd3d::VtInstall start = g_hook.vt.Begin(kSlots, device);
    if (start != rsxrd3d::VtInstall::New) {
        return start == rsxrd3d::VtInstall::Done;
    }

    char bodySet[MAX_PATH + 32];

    DescribeBody(g_hook.vt.orig.lo, bodySet, sizeof bodySet);
    if (!g_hook.vt.Finish(kSlots)) {
        return false;
    }

    LogQuiet("ramp: device %p vtable %p: SetTexture slot %p (body %s) -> hooked; RSMods (xinput1_3.dll) %s", device,
             static_cast<void*>(g_hook.vt.vt), reinterpret_cast<void*>(OrigSet()), bodySet,
             Rsxr_XinputModuleLoaded() ? "present" : "absent");

    return true;
}

void RsxrSwap_Recheck() {
    g_hook.vt.Recheck(kSlots, g_hook.mem);
}

void RsxrSwap_SetOverlayDrawing(IDirect3DDevice9* dev, bool drawing) {
    if (dev == g_hook.vt.dev) {
        g_hook.overlayDrawing = drawing;
    }
}

void RsxrSwap_UninstallForTests() {
    g_hook.vt.Uninstall(kSlots);
    rsxrswap::ResetRamp();
    g_hook.overlayDrawing = false;
}
