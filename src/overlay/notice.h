#pragma once

// The startup notices, shown once at the top right of the main menu. No input, render thread only.

void RsxrOverlayNotice_Configure(bool on);
// Notice-only mode, before the first Present. The UI state is not read and the notices show on every screen.
void RsxrOverlayNotice_SetAnywhere();
// Each Present. `dismiss` means the hotkey was pressed. Returns true when the notices are drawn this frame.
bool RsxrOverlayNotice_Update(bool dismiss);
// While true, the hotkey dismisses the notices instead of opening the menu.
bool RsxrOverlayNotice_Visible();
// Call between ImGui::NewFrame and ImGui::Render when Update returned true.
void RsxrOverlayNotice_Draw(int hotkey);
