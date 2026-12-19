// The game's entity calls, shared by the strings, frets, pegs and headstock glue. The inline assembly keeps the
// register conventions of the callees (EAX or ESI/EDI entity arguments) and their differing stack cleanup.
#include "features/scene/scene.h"

void rsxrscene::ShowEntity(uint8_t* entity, uint32_t show) {
    if (!g_rsxr_fn_show) {
        return;
    }

    __asm {
        push ebx
        push esi
        push edi
        push show
        mov eax, entity
        call dword ptr [g_rsxr_fn_show]
        add esp, 4
        pop edi
        pop esi
        pop ebx
    }
}

void rsxrscene::FadeEntity(uintptr_t fn, uint8_t* entity, float seconds) {
    const uint32_t mgr = g_rsxr_fade_mgr ? *reinterpret_cast<const uint32_t*>(g_rsxr_fade_mgr) : 0;
    if (!fn || !mgr || !entity) {
        return;
    }

    __asm {
        push ebx
        push esi
        push edi
        push 3F800000h
        push 0
        push seconds
        push mgr
        mov eax, entity
        call dword ptr [fn]
        pop edi
        pop esi
        pop ebx
    }
}

void rsxrscene::SetEntityPos(uint8_t* entity, const float* v) {
    using Fn = void(__cdecl*)(uint8_t*, const float*);

    reinterpret_cast<Fn>(g_rsxr_fn_setpos)(entity, v);
}

void rsxrscene::SetEntityRot(uint8_t* entity, const float* e) {
    using Fn = void(__cdecl*)(uint8_t*, const float*);

    reinterpret_cast<Fn>(g_rsxr_fn_setrot)(entity, e);
}

void rsxrscene::SetEntityScale(uint8_t* entity, float k) {
    __asm {
        push ebx
        push esi
        push edi
        push k
        mov eax, entity
        call dword ptr [g_rsxr_fn_setscale]
        add esp, 4
        pop edi
        pop esi
        pop ebx  // ebx / esi / edi are kept across the game's setter
    }
}

void rsxrscene::SetGemSpan(uint8_t* entity, const float* scale, const float* trans, uintptr_t fn) {
    if (!fn) {
        return;
    }

    __asm {
        push ebx
        push esi
        push edi
        push trans
        push scale
        mov eax, entity
        call fn
        add esp, 8
        pop edi
        pop esi
        pop ebx  // ebx / esi / edi are kept across the game's setter
    }
}

void rsxrscene::DetachEntity(uint8_t* entity, uint32_t detach) {
    using Fn = uint32_t(__cdecl*)(uint8_t*, uint32_t, uint32_t);

    if (g_rsxr_fn_detach) {
        reinterpret_cast<Fn>(g_rsxr_fn_detach)(entity, detach, 1);
    }
}

void rsxrscene::EulerDegrees(const uint8_t* rot, float* e) {  // 0x8FCAA0 (radians, then scaled like 0x59C680..)
    constexpr float kRadToDegNeg = -57.2957763671875f;        // 0x12246D8 (double), used by 0x59C67D..0x59C6A5
    float* e0 = e;
    float* e1 = e + 1;
    float* e2 = e + 2;

    __asm {
        push ebx
        push esi
        push edi
        mov esi, rot
        mov edi, e2
        push e1
        push e0
        call dword ptr [g_rsxr_fn_euler]
        pop edi
        pop esi
        pop ebx
    }

    for (int i = 0; i < 3; ++i) e[i] *= kRadToDegNeg;
}
