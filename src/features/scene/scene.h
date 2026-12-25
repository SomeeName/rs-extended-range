#pragma once
#include <cstddef>
#include <cstdint>

struct RsxrHookTable;
extern const RsxrHookTable kRsxrSceneHooks;

// SEH-guarded, read-only game memory helpers that never throw. Shared by the native strings, frets, pegs, headstock,
// tuner and tuning names.

extern "C" {
__declspec(dllexport) extern uintptr_t g_rsxr_fn_world;  // X_WORLD 0x411130, cdecl, returns the world
__declspec(dllexport) extern uintptr_t g_rsxr_fn_root;   // X_ROOT 0x9BD3F0, ECX = entity, world on the stack, ret 4
}

// The game's entity calls, never written. Each pointer is registered by the feature whose failure group it belongs
// to, and the wrappers below serve every feature.
extern "C" {
__declspec(dllexport) extern uintptr_t
    g_rsxr_fn_detach;  // X_DETACH  0x7BF1D0 cdecl(entity, detach, flag): Entity_SetSceneDetached
__declspec(dllexport) extern uintptr_t g_rsxr_fn_show;      // X_SHOW    0x7AE370 EAX=entity, cdecl(show)
__declspec(dllexport) extern uintptr_t g_rsxr_fn_setpos;    // X_SETPOS  0x7ADF70 cdecl(entity, &vec3)
__declspec(dllexport) extern uintptr_t g_rsxr_fn_setrot;    // X_SETROT  0x7AE1A0 cdecl(entity, &euler)
__declspec(dllexport) extern uintptr_t g_rsxr_fn_setscale;  // X_SETSCALE 0x7AE2C0 EAX = entity, cdecl(float)
__declspec(dllexport) extern uintptr_t
    g_rsxr_fn_euler;  // X_EULER 0x8FCAA0 ESI = &rotate 3x3, EDI = &e[2], (&e[0], &e[1]) ret 8
}

namespace rsxrscene {
// Entity_Show, EAX = entity, cdecl(show). Does nothing without the resolved callee.
void ShowEntity(uint8_t* entity, uint32_t show);
// Entity_SetTranslation 0x7ADF70, cdecl(entity, &vec3).
void SetEntityPos(uint8_t* entity, const float* v);
// Entity_SetRotation 0x7AE1A0, cdecl(entity, &euler in degrees).
void SetEntityRot(uint8_t* entity, const float* e);
// Entity_SetScale 0x7AE2C0, EAX = entity, cdecl(float).
void SetEntityScale(uint8_t* entity, float k);
// Rnd_Gem_SetScaleTranslate 0x7AFC00, EAX = entity, cdecl(scale*, translate*). Sets the gem shader span of an entity.
void SetGemSpan(uint8_t* entity, const float* scale, const float* trans, uintptr_t fn);
// Entity_SetSceneDetached 0x7BF1D0, cdecl(entity, detach, 1). Does nothing without the resolved callee.
void DetachEntity(uint8_t* entity, uint32_t detach);
// X_EULER of a 3x3 rotation, in degrees scaled like Rnd_PegSet_ApplyTransforms 0x59C630 does it.
void EulerDegrees(const uint8_t* rot, float* e);
// ClipFade, EAX = entity, args (manager, seconds, 0, 1), ret 0x10. Does nothing without entity, callee or manager.
void FadeEntity(uintptr_t fn, uint8_t* entity, float seconds);
// The entity's root scene node, found like Rnd_FindStringBaseShape 0x5996C4 does it. That's entity +0xDC if bit 0 of
// +0xD8 is set, else World_GetEntityRootNode 0x9BD3F0. nullptr if unavailable.
uint8_t* EntityRoot(uint8_t* entity);
// Whether obj's NiRTTI chain names kind, such as "NiMesh". KindOf and NameOfNode return its RTTI and scene name.
bool IsKindOf(const void* obj, const char* kind);
void KindOf(const void* obj, char* out, size_t cap);
void NameOfNode(const void* obj, char* out, size_t cap);
}  // namespace rsxrscene

// The game's ClipFade, never written. Used by the native strings and pegs.
extern "C" {
__declspec(dllexport) extern uintptr_t g_rsxr_fade_mgr;  // X_FADEMGR, address of the ClipFade manager 0x1360480
__declspec(dllexport) extern uintptr_t
    g_rsxr_fn_fadein;  // X_FADEIN ClipFade_FadeInEntity 0x824E70, EAX = entity, args (mgr, s, 0, 1), ret 0x10
__declspec(dllexport) extern uintptr_t g_rsxr_fn_fadeout;  // X_FADEOUT ClipFade_FadeOutEntity 0x825000 (same)
}
