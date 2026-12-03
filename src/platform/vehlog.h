#pragma once
#include <cstdint>

// [debug] veh_log=1 (diagnostic): adds a vectored exception handler that logs the first exceptions of every thread
// (the registers, the top of the stack and, for an access violation, the return addresses found on the stack) and then
// passes them on. [gameLo, gameHi) is the game's image: its faults have their own budget, and its addresses are logged
// as they are.
void RsxrVehLog_Start(uintptr_t gameLo, uintptr_t gameHi);
// The fault logger for RsxrMid_SetFaultLog. A fault inside a hook callback (RsxrMid_Guard) means that the site ran
// without the callback. The first 20 are logged, with the callback as an offset into RSXR's dinput8.dll.
void __cdecl RsxrHookFault_Log(uintptr_t callback, unsigned long code, long count);
