#pragma once
#include <cstdint>

// [debug] veh_log=1 adds a vectored exception handler that logs exceptions with registers, stack and return addresses,
// then passes them on. It logs the first 40 of the process, and 40 more in the game's image [gameLo, gameHi).
void RsxrVehLog_Start(uintptr_t gameLo, uintptr_t gameHi);
// The fault logger for RsxrMid_SetFaultLog. A fault in a hook callback means the site ran without it. The first 20
// are logged, with the callback as an offset into dinput8.dll.
void __cdecl RsxrHookFault_Log(uintptr_t callback, unsigned long code, long count);
