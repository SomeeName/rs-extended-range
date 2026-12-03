#pragma once
#include <windows.h>

// Inline hooks on exported functions of system DLLs. Nothing here knows the game; the window feature uses it on user32.

// Redirects the export to `hook`; returns the address that runs the original, or nullptr.
// Three shapes in SysWOW64\user32.dll (Windows 11): "jmp [win32u slot]" (6 bytes), the
// hot-patch prologue "mov edi,edi" with 5 bytes of padding before the function, and
// "mov eax, fs:[18h]" (GetFocus: 6 position-independent bytes, copied to a trampoline).
void* Rsxr_HookExport(HMODULE m, const char* name, void* hook);
