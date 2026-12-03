// The headstock feature's naked stubs and its link variables (exported, so the emulator tests in tools/tests run them
// and Rsxr_Startup binds the mid-hooks' resume / target). PSA1/PSA2, PSD1/PSD2, PSU1-PSU3, PSM1/PSM2 and PSQ1 are byte
// sites; the other PS* sites, LT1 and AL1 are C++ mid-hooks (hooks_mid.cpp), PSN2 a Wrap mid-hook (hooks_wrap.cpp).
// What stays asm, and why:
//   Rsxr_NifHandlerStock  the callable stock entry of the nif handler for Rsxr_NifHandler (AL1's displaced bytes + a
//   jump
//                        back): a trampoline C code calls, not a site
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
