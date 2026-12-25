#pragma once
#include <windows.h>

// VMProtect in Learn & Play hooks the start of ntdll!NtProtectVirtualMemory, and its guard refuses the protection
// changes RS ASIO needs, so ASIO reports "cable removed". This restores the original `mov eax, <syscall number>`
// when `dllName` loads, before its DllMain runs. Call from DllMain.
void Rsxr_UnhookNtProtectOnLoad(const wchar_t* dllName);
