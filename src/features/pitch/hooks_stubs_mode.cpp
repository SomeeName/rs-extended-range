// Naked stub S1 of the song's 7-string mode, the expected pitch of string 6. It's exported so the Unicorn tests
// can run it.
#include "features/pitch/pitch.h"
#include <cstdint>

extern "C" __declspec(dllexport) uintptr_t g_rsxr_target_S1 = 0;

// S1 is the new target of the guitar JA (string > 5) in 0x873F80. EAX = -1, ECX = tuning, ESI = string.
// g_rsxr_target_S1 = 0x874020 (add eax,[ebp+8]; pop ebp; ret).
// It stays asm because it's a rel32 branch target, which no mid-hook serves. It's also hot, and its helper
// Rsxr_Base6 isn't light-safe, so a full-mode entry would cost too much and a light one isn't allowed.
extern "C" __declspec(dllexport) __declspec(naked) void Rsxr_Stub_S1() {
    __asm {
        cmp esi, 6
        jne s1_out
        push ecx
        push edx
        push ecx
        call Rsxr_Base6
        add esp, 4
        pop edx
        pop ecx
        cmp eax, 80000000h
        jne s1_out
        or eax, -1
    s1_out:
        jmp g_rsxr_target_S1
    }
}
