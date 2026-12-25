#pragma once
#include <windows.h>
#include <cstdint>

struct DIDEVICEOBJECTDATA;  // dinput.h

// Patches the game's DirectInput vtables and logs each device's cooperative level. With [window] background=1
// the keyboard and mouse are held to DISCL_FOREGROUND. The game window is never in front while test-driven, and
// GetFocus reports it anyway, so this keeps the owner's real input in other windows away from the game.
void RsxrDinput_Wrap(void* directInput8);

// Background test driving. The game's keyboard also returns keys injected through the pipe, and it reports
// itself acquired while the real keyboard is not.

bool RsxrDinput_ParseKeyLine(const char* line, uint8_t* dik, bool* down);

DWORD RsxrDinput_CoopFlags(DWORD devType, DWORD flags, bool background);

// While the F9 overlay uses the mouse or keyboard, the game's mouse reports no buttons and no wheel and its
// keyboard no keys, so overlay input does not also reach the game. In buffered events only the presses are dropped: a
// dropped release would leave a key down that was held when the overlay opened.

void RsxrDinput_MaskMouseState(void* state, DWORD cb);
bool RsxrDinput_PassesOverlay(bool mouse, const DIDEVICEOBJECTDATA& event);
