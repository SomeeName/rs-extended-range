#pragma once
// Dear ImGui build options for the overlay. The vendored third_party/imgui is upstream v1.92.9b, unmodified.

#define IMGUI_DISABLE_OBSOLETE_FUNCTIONS
// No imgui.ini, since RSMods' own ImGui already writes one into the game folder. No file logging.
#define IMGUI_DISABLE_FILE_FUNCTIONS
#define IMGUI_DISABLE_WIN32_DEFAULT_IME_FUNCTIONS
#define IMGUI_DISABLE_DEFAULT_SHELL_FUNCTIONS
// No XInput, because the win32 backend would load xinput1_3.dll, which is RSMods in the game folder.
#define IMGUI_IMPL_WIN32_DISABLE_GAMEPAD
#define IMGUI_DISABLE_DEBUG_TOOLS
