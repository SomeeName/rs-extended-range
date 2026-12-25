#pragma once
#include <windows.h>
#include <cstdint>

// Changes page protection without the ntdll export that VMProtect hooks. It makes the WOW64 syscall directly, with the
// number read from ntdll.dll on disk. Falls back to VirtualProtect under Wine or without a syscall number.
bool Rsxr_Protect(void* addr, size_t len, DWORD newProt, DWORD* oldProt);
const char* Rsxr_ProtectMethod();
// Tests. Calls touching [lo, hi) fail until reset with (0, 0). A nonzero protection restricts the new protection.
void Rsxr_ProtectInjectFailure(uintptr_t lo, uintptr_t hi, DWORD protection = 0);
// The syscall number from ntdll.dll on disk. 0 under Wine or when unknown.
DWORD Rsxr_ProtectSyscallNumber();
