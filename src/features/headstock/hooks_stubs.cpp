// The headstock's naked stub and link variables, exported for the emulator tests and Rsxr_Startup. The other PS*
// sites are byte sites or mid-hooks. Rsxr_NifHandlerStock stays asm, because it is a trampoline that C code calls.
#include "features/headstock/assetload.h"
#include "features/headstock/hooks.h"
#include "features/headstock/pegset.h"
#include "features/string7/string7.h"
#include <cstdint>

extern "C" __declspec(dllexport) uintptr_t g_rsxr_resume_PSL1 = 0;
extern "C" __declspec(dllexport) uintptr_t g_rsxr_target_PSL2 = 0;
extern "C" __declspec(dllexport) uintptr_t g_rsxr_resume_PSR1 = 0;
extern "C" __declspec(dllexport) uintptr_t g_rsxr_resume_PSN1 = 0;
extern "C" __declspec(dllexport) uintptr_t g_rsxr_resume_LT1 = 0;
extern "C" __declspec(dllexport) uintptr_t g_rsxr_resume_AL1 = 0;

// The stock nif handler for Rsxr_NifHandler: the same replay of AL1's 8 bytes, then 0x4A8568.
extern "C" __declspec(dllexport) __declspec(naked) void* __cdecl Rsxr_NifHandlerStock(const char*, const void*,
                                                                                      uint32_t, void*) {
    __asm {
        push ebp
        mov ebp, esp
        mov eax, dword ptr [g_rsxr_frame_global]
        mov eax, dword ptr [eax]
        jmp g_rsxr_resume_AL1
    }
}
