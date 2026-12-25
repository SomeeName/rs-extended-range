// The naked stub B2 for the chord frame span, exported with its link variables for tools/tests/test_emu.py.
#include "features/chords/chords.h"
#include <cstdint>

extern "C" __declspec(dllexport) uintptr_t g_rsxr_target_B2 = 0;
extern "C" __declspec(dllexport) uintptr_t g_rsxr_fn_sst = 0;

// B2 - the call of Rnd_GemGeom_ApplySpan 0x7AEE80 at 0x7A91E4 in Rnd_GemGeom_Build (ECX = component +0x20 vec3,
// EDX = +0x2C vec3, [esp+4] = model entity, caller cleans, EDI = component, x87 empty). A marked component gets the
// span from RsxrChord_BoxScale, set with Rnd_Gem_SetScaleTranslate 0x7AFC00 (EAX = entity) and the entity's vfunc +8.
// Other components get the stock ApplySpan. Stays asm because X_SST takes EAX, which a C++ callback cannot pass.
extern "C" __declspec(dllexport) float g_rsxr_box_scale[3] = {1.0f, 1.0f, 1.0f};
extern "C" __declspec(dllexport) float g_rsxr_box_trans[3] = {0.0f, 0.0f, 0.0f};

extern "C" __declspec(dllexport) __declspec(naked) void Rsxr_Stub_B2() {
    __asm {
        pushad
        push edi
        call RsxrChord_BoxScale
        add esp, 4
        test eax, eax
        popad
        jz b2_stock
        mov eax, [esp+4]
        test eax, eax
        jz b2_done
        push offset g_rsxr_box_trans
        push offset g_rsxr_box_scale
        call g_rsxr_fn_sst
        add esp, 8
        mov ecx, [esp+4]
        mov eax, [ecx]
        call dword ptr [eax+8]
    b2_done:
        ret
    b2_stock:
        jmp g_rsxr_target_B2
    }
}
