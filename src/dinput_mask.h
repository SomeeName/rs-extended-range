#pragma once
#include <windows.h>

struct DIDEVICEOBJECTDATA;  // dinput.h

// Hides the game's DirectInput mouse and keyboard input while the F9 overlay uses them (overlay/capture.h). The
// DirectInput wrapper (dinput_wrap.cpp) records the game's devices here and passes every read through the masks.

// Records `dev` as the game's mouse (`mouse`) or keyboard; nullptr forgets it.
void RsxrDinputMask_SetDevice(bool mouse, void* dev);
// Whether a keyboard device is recorded.
bool RsxrDinputMask_HasKeyboard();
// Clears what the overlay owns from a GetDeviceState result of `cb` bytes read from `dev`.
void RsxrDinputMask_State(void* dev, DWORD cb, void* data);
// Drops the events the overlay owns from out[0..n) read from `dev`; returns the number kept.
DWORD RsxrDinputMask_Events(void* dev, DIDEVICEOBJECTDATA* out, DWORD n);
