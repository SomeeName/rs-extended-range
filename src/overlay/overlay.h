#pragma once
#include <windows.h>

// In-game debug and test overlay built on Dear ImGui, hidden until the hotkey, F9 by default. With enabled=0 no
// overlay hooks are installed.
//
// It patches vtable slots 16 and 17 of the game's device, so it needs no d3d9.dll import, and draws in Present with
// its own ImGui context. RSMods has a separate one in xinput1_3.dll.
// The game window is subclassed with CallWindowProcW chaining, so RSMods' subclass keeps working in either order.
// While visible, keys, clicks and the wheel that ImGui wants are hidden from the game, also on the DirectInput side.
// Mouse movement still reaches the game.
// Without resolved game code the overlay runs in notice-only mode and only shows the startup notices.

struct RsxrSetTable;
extern const RsxrSetTable kRsxrOverlaySettings;
struct RsxrUiTable;
extern const RsxrUiTable kRsxrOverlayUi;

// Startup worker, after RsxrSet_InitFromIni.
void RsxrOverlay_Configure(const wchar_t* iniPath);
bool RsxrOverlay_Enabled();
bool RsxrOverlay_NoticesOn();
void RsxrOverlay_OnDevice(void* device);
// Notice-only mode for a start without resolved game code. Nothing of the game is called.
void RsxrOverlay_SetNoticeOnly();
// Device vtable found by the device scan without game code.
bool RsxrOverlay_OnVtable(void** vtable);
