#include "dinput_mask.h"
#include "dinput_wrap.h"
#include <cstdint>
#include <cstring>
#define DIRECTINPUT_VERSION 0x0800
#include "overlay/capture.h"
#include <dinput.h>

void RsxrDinput_MaskMouseState(void* state, DWORD cb) {
    // DIMOUSESTATE / DIMOUSESTATE2: lX, lY, lZ, then the buttons. Movement stays, wheel and buttons go.
    if (state && cb > DIMOFS_Z) {
        std::memset(static_cast<uint8_t*>(state) + DIMOFS_Z, 0, cb - DIMOFS_Z);
    }
}

bool RsxrDinput_IsMouseClickOrWheel(DWORD ofs) {
    return ofs >= DIMOFS_Z;
}

namespace {
// The game's mouse and keyboard: their input is masked while the overlay uses it.
void* volatile g_mouse;
void* volatile g_keyboard;

// The overlay uses the mouse / the keyboard right now, so the game must not see `dev`'s input.
bool OverlayOwns(void* dev, bool* mouse) {
    *mouse = dev == g_mouse;

    if (*mouse) {
        return RsxrOverlay_WantsMouse();
    }

    return dev == g_keyboard && RsxrOverlay_WantsKeys();
}
}  // namespace

void RsxrDinputMask_SetDevice(bool mouse, void* dev) {
    (mouse ? g_mouse : g_keyboard) = dev;
}

bool RsxrDinputMask_HasKeyboard() {
    return g_keyboard != nullptr;
}

void RsxrDinputMask_State(void* dev, DWORD cb, void* data) {
    bool mouse;
    if (!OverlayOwns(dev, &mouse)) {
        return;
    }

    if (mouse) {
        RsxrDinput_MaskMouseState(data, cb);
    } else {
        std::memset(data, 0, cb);
    }
}

DWORD RsxrDinputMask_Events(void* dev, DIDEVICEOBJECTDATA* out, DWORD n) {
    bool mouse;
    if (!out || !OverlayOwns(dev, &mouse)) {
        return n;
    }

    DWORD kept = 0;

    for (DWORD i = 0; i < n; ++i) {
        if (mouse && !RsxrDinput_IsMouseClickOrWheel(out[i].dwOfs)) {
            out[kept++] = out[i];
        }
    }

    return kept;
}
