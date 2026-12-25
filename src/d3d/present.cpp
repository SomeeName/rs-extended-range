#include "d3d/present.h"
#include "d3d/hookutil.h"
#include "d3d/sehread.h"
#include "d3d/swap.h"
#include "platform/seh.h"
#include <cstdint>
#include <intrin.h>

extern "C" HRESULT __stdcall Rsxr_PresentHook(IDirect3DDevice9* dev, const RECT* src, const RECT* dst, HWND wnd,
                                              const RGNDATA* dirty);
extern "C" HRESULT __stdcall Rsxr_ResetHook(IDirect3DDevice9* dev, D3DPRESENT_PARAMETERS* pp);

// Hot-patchable thunks, so a trampoline hooker reading these slots can hook them after us.
extern "C" __declspec(naked) void Rsxr_Thunk_Present() {
    __asm {
        mov edi, edi
        push ebp
        mov ebp, esp
        pop ebp
        jmp Rsxr_PresentHook
    }
}

extern "C" __declspec(naked) void Rsxr_Thunk_Reset() {
    __asm {
        mov edi, edi
        push ebp
        mov ebp, esp
        pop ebp
        jmp Rsxr_ResetHook
    }
}

namespace {
using rsxrd3d::LogQuiet;
using rsxrd3d::ModuleName;
constexpr unsigned kSlotReset = 16, kSlotPresent = 17;
using Present_t = HRESULT(__stdcall*)(IDirect3DDevice9*, const RECT*, const RECT*, HWND, const RGNDATA*);
using Reset_t = HRESULT(__stdcall*)(IDirect3DDevice9*, D3DPRESENT_PARAMETERS*);

rsxrd3d::VtHook g_hook;
volatile bool g_dead;  // a callback faulted, no more callbacks
RsxrPresentCallbacks g_cb;
volatile LONG g_frames, g_faults;
const RsxrSehReader g_mem{};
// g_hook.dev points at this vtable holder until the first call through the vtable names the device.
void* g_vtHolder;
const rsxrd3d::VtSlotPair kSlots{
    "overlay",
    kSlotReset,
    {reinterpret_cast<uintptr_t>(&Rsxr_Thunk_Reset), reinterpret_cast<uintptr_t>(&Rsxr_Thunk_Present)}};
static_assert(kSlotPresent == kSlotReset + 1, "VtSlotPair hooks two neighbouring slots");

Reset_t OrigReset() {
    return reinterpret_cast<Reset_t>(g_hook.orig.lo);
}

Present_t OrigPresent() {
    return reinterpret_cast<Present_t>(g_hook.orig.hi);
}

void Fault(const char* where) {
    InterlockedIncrement(&g_faults);
    const bool first = !g_dead;

    g_dead = true;

    if (first && g_cb.onFault) {
        __try {
            g_cb.onFault();
        } __except (Rsxr_FaultFilter(GetExceptionCode())) {
            LogQuiet("overlay: fault while disabling input capture");
        }
    }

    LogQuiet("overlay: fault in the %s callback - overlay drawing OFF for this run", where);
}

void CallPresent(IDirect3DDevice9* dev) {
    __try {
        __try {
            RsxrSwap_SetOverlayDrawing(dev, true);
            g_cb.onPresent(dev);
        } __finally {
            RsxrSwap_SetOverlayDrawing(dev, false);
        }
    } __except (Rsxr_FaultFilter(GetExceptionCode())) {
        Fault("Present");
    }
}

void CallBeforeReset(IDirect3DDevice9* dev) {
    __try {
        g_cb.beforeReset(dev);
    } __except (Rsxr_FaultFilter(GetExceptionCode())) {
        Fault("before-Reset");
    }
}

// Issue #490. The game's own Reset failed with D3DERR_INVALIDCALL once and kept failing. Logs the parameters of the
// first successful and first failed Resets, so the next case shows whether they differ.
void LogReset(HRESULT hr, const D3DPRESENT_PARAMETERS* pp, const void* caller) {
    static volatile LONG s_ok = 0, s_failed = 0;
    volatile LONG* const count = SUCCEEDED(hr) ? &s_ok : &s_failed;

    if (InterlockedIncrement(count) > (SUCCEEDED(hr) ? 1 : 5)) {
        return;
    }

    if (!pp) {
        LogQuiet("overlay: Reset from %p -> %08lX without parameters", caller, hr);
        return;
    }

    LogQuiet("overlay: Reset from %p -> %08lX: %ux%u fmt %u x%u windowed %d swap %u flags %08lX refresh %u interval "
             "%08X depth %d/%u ms %u window %p",
             caller, hr, pp->BackBufferWidth, pp->BackBufferHeight, unsigned(pp->BackBufferFormat), pp->BackBufferCount,
             pp->Windowed, unsigned(pp->SwapEffect), pp->Flags, pp->FullScreen_RefreshRateInHz,
             pp->PresentationInterval, pp->EnableAutoDepthStencil, unsigned(pp->AutoDepthStencilFormat),
             unsigned(pp->MultiSampleType), static_cast<void*>(pp->hDeviceWindow));
}

void CallAfterReset(IDirect3DDevice9* dev, HRESULT hr) {
    __try {
        g_cb.afterReset(dev, hr);
    } __except (Rsxr_FaultFilter(GetExceptionCode())) {
        Fault("after-Reset");
    }
}

// The first Present or Reset through a vtable hooked by RsxrPresent_InstallOnVtable names the device.
void Adopt(IDirect3DDevice9* dev) {
    if (g_hook.dev != &g_vtHolder) {
        return;
    }

    auto* const slot = reinterpret_cast<PVOID volatile*>(&g_hook.dev);

    if (InterlockedCompareExchangePointer(slot, dev, &g_vtHolder) == &g_vtHolder) {
        LogQuiet("overlay: device %p calls through vtable %p: adopted", static_cast<void*>(dev), g_vtHolder);
    }
}
}  // namespace

extern "C" HRESULT __stdcall Rsxr_PresentHook(IDirect3DDevice9* dev, const RECT* src, const RECT* dst, HWND wnd,
                                              const RGNDATA* dirty) {
    InterlockedIncrement(&g_frames);
    Adopt(dev);
    if (dev == g_hook.dev && !g_dead && g_cb.onPresent) {
        CallPresent(dev);
    }

    return OrigPresent()(dev, src, dst, wnd, dirty);
}

extern "C" HRESULT __stdcall Rsxr_ResetHook(IDirect3DDevice9* dev, D3DPRESENT_PARAMETERS* pp) {
    // beforeReset must run even after a fault elsewhere, because our DEFAULT-pool objects would make Reset fail.
    Adopt(dev);
    const bool ours = dev == g_hook.dev;

    if (ours && g_cb.beforeReset) {
        CallBeforeReset(dev);
    }
    const HRESULT hr = OrigReset()(dev, pp);

    if (ours) {
        LogReset(hr, pp, _ReturnAddress());
    }

    if (ours && !g_dead && g_cb.afterReset) {
        CallAfterReset(dev, hr);
    }

    return hr;
}

bool RsxrPresent_InstallOn(void* device, const RsxrPresentCallbacks& cb) {
    if (!device) {
        return false;
    }

    const rsxrd3d::VtInstall start = g_hook.Begin(kSlots, device);
    if (start != rsxrd3d::VtInstall::New) {
        return start == rsxrd3d::VtInstall::Done;
    }

    char modPresent[MAX_PATH], modReset[MAX_PATH];

    ModuleName(reinterpret_cast<void*>(g_hook.orig.hi), modPresent, sizeof modPresent);
    ModuleName(reinterpret_cast<void*>(g_hook.orig.lo), modReset, sizeof modReset);
    g_cb = cb;
    g_dead = false;
    if (!g_hook.Finish(kSlots)) {
        return false;
    }

    LogQuiet("overlay: device %p vtable %p: Present slot %p (%s) Reset slot %p (%s) -> hooked", device,
             static_cast<void*>(g_hook.vt), reinterpret_cast<void*>(OrigPresent()), modPresent,
             reinterpret_cast<void*>(OrigReset()), modReset);

    return true;
}

bool RsxrPresent_InstallOnVtable(void** vtable, const RsxrPresentCallbacks& cb) {
    if (!vtable || g_hook.installed) {
        return false;
    }

    g_vtHolder = vtable;
    if (g_hook.Begin(kSlots, &g_vtHolder) != rsxrd3d::VtInstall::New) {
        return false;
    }

    char modPresent[MAX_PATH];

    ModuleName(reinterpret_cast<void*>(g_hook.orig.hi), modPresent, sizeof modPresent);
    g_cb = cb;
    g_dead = false;
    if (!g_hook.Finish(kSlots)) {
        return false;
    }

    LogQuiet("overlay: vtable %p: Present slot %p (%s) -> hooked, waiting for its device", static_cast<void*>(vtable),
             reinterpret_cast<void*>(OrigPresent()), modPresent);

    return true;
}

bool RsxrPresent_Adopted() {
    return g_hook.installed && g_hook.dev && g_hook.dev != &g_vtHolder;
}

void RsxrPresent_UninstallVtable() {
    if (g_hook.dev != &g_vtHolder) {
        return;  // a device called through it, so it stays
    }

    // Not VtHook::Uninstall, which clears the entry points that a call just inside the thunk still jumps through.
    void** const vt = g_hook.vt;

    if (vt) {
        kSlots.Restore(vt, g_hook.orig);
    }
    g_hook.vt = nullptr;
    g_hook.dev = nullptr;
    g_hook.installed = false;
    LogQuiet("overlay: vtable %p: no Present through it, slots restored", g_vtHolder);
}

void RsxrPresent_Recheck() {
    g_hook.Recheck(kSlots, g_mem);
}

bool RsxrPresent_Installed() {
    return g_hook.installed;
}

unsigned long RsxrPresent_Frames() {
    return static_cast<unsigned long>(g_frames);
}

unsigned long RsxrPresent_Faults() {
    return static_cast<unsigned long>(g_faults);
}

void RsxrPresent_UninstallForTests() {
    g_hook.Uninstall(kSlots);
    g_cb = {};
    g_dead = false;
    g_frames = 0;
    g_faults = 0;
}
