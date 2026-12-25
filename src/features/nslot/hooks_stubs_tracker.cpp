// Naked stubs that release the child evals of strings 6/7 (tracker.h). Exported for tools/tests/test_emu.py.
// They stay asm because they call the game's eval release from the tracker's live state and keep its EAX/ECX/EDX.
// A light callback may not call unverified game code, and full mode would run it on a reset x87 state.
#include "features/nslot/nslot.h"
#include <cstdint>

// ---- child evals for strings 6/7 at eval +0xC1E

// RL1 and RL2 release the child evals of strings 6/7 together with their parent. Sites 0x87467B and 0x87470D in the
// eval releases 0x874610 and 0x8746D0, inside `if isChord`. ESI = tracker + slot * 0xC28, the parent eval is at
// ESI + 8, EDI = tracker. The children of strings 6/7 are bytes at ESI + 0xC26/0xC27. They are released like the
// stock six (0x8746D0, stdcall slot, ECX = tracker) and set to 0xFF. Then the stub replays `add esi,0C0Ch` and the
// stock loop.
extern "C" __declspec(dllexport) uintptr_t g_rsxr_resume_RL1 = 0;
extern "C" __declspec(dllexport) uintptr_t g_rsxr_resume_RL2 = 0;
extern "C" __declspec(dllexport) uintptr_t g_rsxr_fn_evrel = 0;
#define RSXR_NS_RELEASE(name, resume)                                                                                  \
    extern "C" __declspec(dllexport) __declspec(naked) void name() {                                                   \
        __asm movzx eax, byte ptr[esi + 0C26h] __asm cmp al, 0FFh __asm je rel_s7 __asm push eax __asm mov ecx,        \
            edi __asm call g_rsxr_fn_evrel __asm mov byte ptr[esi + 0C26h], 0FFh __asm rel_s7                          \
            : __asm movzx eax, byte ptr[esi + 0C27h] __asm cmp al,                                                     \
              0FFh __asm je rel_done __asm push eax __asm mov ecx,                                                     \
              edi __asm call g_rsxr_fn_evrel __asm mov byte ptr[esi + 0C27h], 0FFh __asm rel_done                      \
            : __asm add esi, 0C0Ch __asm jmp resume                                                                    \
    }
RSXR_NS_RELEASE(Rsxr_Stub_RL1, g_rsxr_resume_RL1)
RSXR_NS_RELEASE(Rsxr_Stub_RL2, g_rsxr_resume_RL2)
