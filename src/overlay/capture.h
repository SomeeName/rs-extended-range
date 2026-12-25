#pragma once

// True while the visible overlay uses the mouse or keyboard. The render thread sets it each frame and clears it
// when the overlay is hidden. The DirectInput wrapper reads it to hide that input from the game. Any thread.
void RsxrOverlay_SetCapture(bool mouse, bool keys);
bool RsxrOverlay_WantsMouse();
bool RsxrOverlay_WantsKeys();
