// Stubs of the native next-note grid, written only with it.
#include "features/nextgrid/nextgrid.h"
#include "platform/build.h"
#include <cstdint>

// The grid on the stack of Rnd_NeckTargets_Update 0x7E4870 grows from 6 to 8 time rows. NGP, the probe for the frame
// that grew past one page, stays asm. A probe must touch the stack pages in order before anything is written below
// them, and the mid-hook thunk writes below the site's ESP first.
extern "C" __declspec(dllexport) uintptr_t g_rsxr_resume_NGP = 0;
// The /GS cookie the displaced `mov eax,[__security_cookie]` reads (its address is part of NGP's expected bytes
// `A1 40 B2 25 01`, so the site does not resolve on a build where it differs).
RSXR_GAME_VAR(g_rsxr_cookie_NGP, 0x125B240);

// NGP is a stack probe for the 0x1074-byte frame, at 0x7E4879 in 0x7E4870. It replaces the 5-byte cookie load right
// after the prologue `push ebp / mov ebp,esp / sub esp,0xD34`. The prologue stays stock because RSMods detours those
// 9 bytes, and a jmp of ours there crashed on 2026-10-29. The grown frame is more than one page, so the pages
// below ebp are touched top-down like __chkstk does. The function ends with `mov esp,ebp`, so the epilogue stays.
extern "C" __declspec(dllexport) __declspec(naked) void Rsxr_Stub_NGP() {
    __asm {
        sub esp, 340h
        test dword ptr [ebp - 800h], esp
        test dword ptr [ebp - 1000h], esp
        test dword ptr [esp], esp
        mov eax, dword ptr g_rsxr_cookie_NGP  // displaced cookie load, through a register
        mov eax, dword ptr [eax]
        jmp g_rsxr_resume_NGP
    }
}
