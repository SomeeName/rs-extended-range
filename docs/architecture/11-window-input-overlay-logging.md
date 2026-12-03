# 11. Window, input, overlay, logging

Part of the [RS Extended Range architecture](../ARCHITECTURE.md).

These features handle the game window, the F9 overlay and diagnostic output. The test-only controls
are at the end.

| Area | Purpose |
|---|---|
| Console and window | Avoid console-selection stalls and optionally keep the game active in the background. |
| Overlay | Draw settings and status through the game's Direct3D device. |
| Logging | Record patch results, song state and selected diagnostics. |
| Test controls | Observe UI state and select variants for repeatable checks. |

## Console QuickEdit

`[window] console_quickedit_off=1` turns QuickEdit off on the console that the CDLC enabler opens. This
prevents a freeze. With QuickEdit on, a click starts a selection, and every console write then blocks.
RSMods logs to stderr on the game's main thread, so the game freezes until you press Enter.

## Overlay

The F9 overlay uses Dear ImGui 1.92.x, vendored unmodified in `third_party/imgui`. Its code is in
`src/overlay/`. It hooks vtable slots 16 (Reset) and 17 (Present) of the game's device, not EndScene.
(RSMods inline-hooks EndScene and skips its own menu for calls that do not come from the game exe.) The
overlay draws before the game's Present, inside its own BeginScene/EndScene, and then restores the render
target, the depth buffer and the viewport. A fault in its callbacks switches it off.

The mod subclasses the game window at the first Present. While the overlay uses the mouse or the
keyboard, the DirectInput wrapper hides that device's input from the game (`src/dinput_wrap.cpp`,
`src/overlay/capture.h`). This way a click, wheel turn or key press in the overlay does not also reach
the game. The command pipe is described in [DEVELOPMENT.md](../DEVELOPMENT.md).

## Logging

`rsxr.log`, next to the DLL, records patch results, the per-song mode, ramp copies and feature lines.

