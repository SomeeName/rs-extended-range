#include "dinput_wrap.h"
#include "dinput_mask.h"
#include "dinput_pipe.h"
#include <cstring>
#define DIRECTINPUT_VERSION 0x0800
#include "features/arrangements/arrangements.h"
#include "features/extras/extras.h"
#include "platform/log.h"
#include "platform/vtpatch.h"
#include <dinput.h>

DWORD RsxrDinput_CoopFlags(DWORD devType, DWORD flags, bool background) {
    const DWORD type = GET_DIDEVICE_TYPE(devType);
    if (!background || (type != DI8DEVTYPE_KEYBOARD && type != DI8DEVTYPE_MOUSE)) {
        return flags;
    }

    return (flags & ~DWORD(DISCL_BACKGROUND)) | DISCL_FOREGROUND;
}

namespace {
// vtable slots. IDirectInput8 3 = CreateDevice. IDirectInputDevice8 3 = GetCapabilities, 7 = Acquire,
// 9 = GetDeviceState, 10 = GetDeviceData, 13 = SetCooperativeLevel. A and W interfaces share the layout.
constexpr int kCreateDevice = 3, kGetCaps = 3, kAcquire = 7, kGetState = 9, kGetData = 10, kSetCoop = 13;

using CreateDevice_t = HRESULT(WINAPI*)(void*, REFGUID, void**, LPUNKNOWN);
using GetCaps_t = HRESULT(WINAPI*)(void*, DIDEVCAPS*);
using SetCoop_t = HRESULT(WINAPI*)(void*, HWND, DWORD);
using Acquire_t = HRESULT(WINAPI*)(void*);
using GetState_t = HRESULT(WINAPI*)(void*, DWORD, void*);
using GetData_t = HRESULT(WINAPI*)(void*, DWORD, DIDEVICEOBJECTDATA*, DWORD*, DWORD);

RsxrVtSlot g_create[2], g_coop[2], g_acquire[2], g_state[2], g_data[2];
volatile LONG g_logBudget = 16;

void* volatile g_kbd;
volatile LONG g_stateLogged, g_dataLogged;

void** Vt(void* obj) {
    return *static_cast<void***>(obj);
}

bool Injecting(void* dev) {
    return dev && dev == g_kbd && RsxrWindow_Background();
}

HRESULT WINAPI AcquireHook(void* dev) {
    const auto orig = reinterpret_cast<Acquire_t>(RsxrVt_Orig(g_acquire, Vt(dev)));
    if (!orig) {
        return DIERR_GENERIC;
    }

    const HRESULT hr = orig(dev);

    // Not the foreground window: the real keyboard stays unacquired, the injected one is "acquired".
    return FAILED(hr) && Injecting(dev) ? DI_OK : hr;
}

HRESULT WINAPI GetStateHook(void* dev, DWORD cb, void* data) {
    const auto orig = reinterpret_cast<GetState_t>(RsxrVt_Orig(g_state, Vt(dev)));
    if (!orig) {
        return DIERR_GENERIC;
    }

    HRESULT hr = orig(dev, cb, data);

    if (SUCCEEDED(hr) && data) {
        RsxrDinputMask_State(dev, cb, data);
    }
    if (!Injecting(dev) || !data) {
        return hr;
    }

    if (RsxrLog_Once(&g_stateLogged)) {
        RsxrLog("dinput: the game reads the keyboard with GetDeviceState");
    }

    if (FAILED(hr)) {
        std::memset(data, 0, cb);
        hr = DI_OK;
    }

    RsxrDinputPipe_OrKeys(data, cb);

    return hr;
}

// The page keys of the arrangement list when the overlay is off.
void PassPageKeys(const DIDEVICEOBJECTDATA* out, DWORD n, DWORD flags) {
    if (!(flags & DIGDD_PEEK)) {
        RsxrArr_DeviceEvents(out, n);
    }
}

HRESULT WINAPI GetDataHook(void* dev, DWORD cbObj, DIDEVICEOBJECTDATA* out, DWORD* inOut, DWORD flags) {
    const auto orig = reinterpret_cast<GetData_t>(RsxrVt_Orig(g_data, Vt(dev)));
    if (!orig) {
        return DIERR_GENERIC;
    }
    if (!inOut || (cbObj != sizeof(DIDEVICEOBJECTDATA) && out)) {
        return orig(dev, cbObj, out, inOut, flags);
    }

    if (!Injecting(dev)) {
        const HRESULT stock = orig(dev, cbObj, out, inOut, flags);

        if (SUCCEEDED(stock)) {
            *inOut = RsxrDinputMask_Events(dev, out, *inOut);
            PassPageKeys(out, *inOut, flags);
        }

        return stock;
    }

    if (RsxrLog_Once(&g_dataLogged)) {
        RsxrLog("dinput: the game reads the keyboard with GetDeviceData");
    }
    const DWORD cap = *inOut;
    HRESULT hr = orig(dev, cbObj, out, inOut, flags);
    const DWORD used = SUCCEEDED(hr) ? RsxrDinputMask_Events(dev, out, *inOut) : 0;

    hr = DI_OK;
    *inOut = RsxrDinputPipe_ReadEvents(out, used, cap, (flags & DIGDD_PEEK) != 0);
    PassPageKeys(out, *inOut, flags);

    return hr;
}

HRESULT WINAPI SetCoopHook(void* dev, HWND hwnd, DWORD flags) {
    void** vt = Vt(dev);
    const auto orig = reinterpret_cast<SetCoop_t>(RsxrVt_Orig(g_coop, vt));
    if (!orig) {
        return DIERR_GENERIC;
    }

    DIDEVCAPS caps{};

    caps.dwSize = sizeof(caps);
    const bool known = SUCCEEDED(reinterpret_cast<GetCaps_t>(vt[kGetCaps])(dev, &caps));
    const DWORD out = known ? RsxrDinput_CoopFlags(caps.dwDevType, flags, RsxrWindow_Background()) : flags;
    const HRESULT hr = orig(dev, hwnd, out);

    if (InterlockedDecrement(&g_logBudget) >= 0) {
        RsxrLog("dinput: device type %02X SetCooperativeLevel(%p, %02X%s) -> %08X",
                unsigned(GET_DIDEVICE_TYPE(caps.dwDevType)), static_cast<void*>(hwnd), unsigned(out),
                out != flags ? " (background test driving: foreground only)" : "", unsigned(hr));
    }

    const DWORD type = known ? GET_DIDEVICE_TYPE(caps.dwDevType) : 0;

    if (type == DI8DEVTYPE_MOUSE || type == DI8DEVTYPE_KEYBOARD) {
        // One vtable per interface: the reads of every device go through the hooks below.
        const bool ok = RsxrVt_Patch(g_state, vt, kGetState, reinterpret_cast<void*>(&GetStateHook)) &&
                        RsxrVt_Patch(g_data, vt, kGetData, reinterpret_cast<void*>(&GetDataHook));

        RsxrDinputMask_SetDevice(type == DI8DEVTYPE_MOUSE, ok ? dev : nullptr);
        RsxrLog("dinput: %s %p: hidden from the game while the overlay uses it %s",
                type == DI8DEVTYPE_MOUSE ? "mouse" : "keyboard", dev, ok ? "ON" : "OFF (hook failed)");
    }

    if (type == DI8DEVTYPE_KEYBOARD && RsxrWindow_Background()) {
        const bool ok = RsxrDinputMask_HasKeyboard() &&
                        RsxrVt_Patch(g_acquire, vt, kAcquire, reinterpret_cast<void*>(&AcquireHook));

        if (ok) {
            // Set up once. The device follows the game's latest keyboard, because the game can recreate it.
            RsxrDinputPipe_Start();
            g_kbd = dev;
        }

        RsxrLog("dinput: keyboard %p: injected keys via \\\\.\\pipe\\rsxr %s", dev, ok ? "ON" : "OFF (hook failed)");
    }

    return hr;
}

HRESULT WINAPI CreateDeviceHook(void* di, REFGUID guid, void** out, LPUNKNOWN outer) {
    const auto orig = reinterpret_cast<CreateDevice_t>(RsxrVt_Orig(g_create, Vt(di)));
    if (!orig) {
        return DIERR_GENERIC;
    }

    const HRESULT hr = orig(di, guid, out, outer);

    if (SUCCEEDED(hr) && out && *out &&
        !RsxrVt_Patch(g_coop, Vt(*out), kSetCoop, reinterpret_cast<void*>(&SetCoopHook))) {
        RsxrLog("dinput: cannot hook SetCooperativeLevel - cooperative levels left stock");
    }

    return hr;
}
}  // namespace

void RsxrDinput_Wrap(void* directInput8) {
    if (!directInput8) {
        return;
    }

    if (!RsxrVt_Patch(g_create, Vt(directInput8), kCreateDevice, reinterpret_cast<void*>(&CreateDeviceHook))) {
        RsxrLog("dinput: cannot hook CreateDevice - cooperative levels left stock");
    }
}
