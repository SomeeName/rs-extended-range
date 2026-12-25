#pragma once
#include <windows.h>

// Inline hooks on exported functions of system DLLs. The window feature uses it on user32.

// Redirects the export to `hook`. Returns the address that runs the original, or nullptr. It handles the three shapes
// in SysWOW64 user32.dll on Windows 11. That is "jmp [win32u slot]", the hot-patch "mov edi,edi" with 5 bytes of
// padding before it, and "mov eax, fs:[0x18]" (GetFocus), whose 6 bytes are copied to a trampoline.
void* Rsxr_HookExport(HMODULE m, const char* name, void* hook);
