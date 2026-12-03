#pragma once
#include <windows.h>

// VMProtect in the Learn & Play build replaces the start of ntdll!NtProtectVirtualMemory with a jump to its own
// guard, and the guard refuses the protection changes RS ASIO needs to patch the game (no ASIO input, "cable
// removed"). This registers a DLL-load notification: when `dllName` loads, before its DllMain runs, the original
// `mov eax, <syscall number>` goes back. RSXR itself does not need it (Rsxr_Protect makes the syscall directly).
// Call from DllMain.
void Rsxr_UnhookNtProtectOnLoad(const wchar_t* dllName);
