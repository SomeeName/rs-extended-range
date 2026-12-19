#pragma once
#include <cstddef>
#include <cstdint>

struct RsxrHookTable;
// X_WORLD, X_ROOT and the ClipFade references (data references, group Core): registration.cpp.
extern const RsxrHookTable kRsxrSceneHooks;

// The scene-graph reads: SEH-guarded game-memory helpers (read-only, never throw), shared by the
// native strings, frets, pegs, headstock model, tuner and tuning names.

extern "C" {
__declspec(dllexport) extern uintptr_t g_rsxr_fn_world;  // X_WORLD 0x411130 cdecl() -> world (render service)
__declspec(dllexport) extern uintptr_t g_rsxr_fn_root;   // X_ROOT  0x9BD3F0 ECX = entity, (world) ret 4 -> root node
}

// The game's entity calls (refs, never written). Each pointer is defined and registered by the feature whose failure
// group it belongs to (string7: X_SHOW, X_SETPOS, X_SETROT and X_DETACH; frets: X_SETSCALE; headstock: X_EULER), and
// the calls below wrap them for every feature.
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
// Entity_Show: EAX entity, cdecl(show). Requires a valid entity; does nothing without the resolved callee.
void ShowEntity(uint8_t* entity, uint32_t show);
// Entity_SetTranslation 0x7ADF70: cdecl(entity, &vec3). Requires the resolved callee and a valid entity.
void SetEntityPos(uint8_t* entity, const float* v);
// Entity_SetRotation 0x7AE1A0: cdecl(entity, &euler in degrees). Requires the resolved callee and a valid entity.
void SetEntityRot(uint8_t* entity, const float* e);
// Entity_SetScale 0x7AE2C0: EAX = entity, cdecl(float). Requires the resolved callee and a valid entity.
void SetEntityScale(uint8_t* entity, float k);
// Rnd_Gem_SetScaleTranslate 0x7AFC00 (`fn`, EAX = entity, cdecl scale*, translate*): the gem shader span of an entity.
void SetGemSpan(uint8_t* entity, const float* scale, const float* trans, uintptr_t fn);
// Entity_SetSceneDetached 0x7BF1D0: cdecl(entity, detach, 1). Does nothing without the resolved callee.
void DetachEntity(uint8_t* entity, uint32_t detach);
// X_EULER of a 3x3 rotation, in degrees as Rnd_PegSet_ApplyTransforms 0x59C630 scales it (0x59C67D..0x59C6A5).
// Requires the resolved callee.
void EulerDegrees(const uint8_t* rot, float* e);
// ClipFade: EAX entity, (manager, seconds, 0, 1), ret 10h. Does nothing without entity, callee or manager.
void FadeEntity(uintptr_t fn, uint8_t* entity, float seconds);
// Used by features/frets, headstock and strings:
// the entity's root scene node exactly as Rnd_FindStringBaseShape 0x5996C4..0x5996EE finds it
// (entity +0D8h bit 0 -> +0DCh, else World_GetEntityRootNode 0x9BD3F0), nullptr if unavailable;
uint8_t* EntityRoot(uint8_t* entity);
// whether obj's NiRTTI chain names `kind` (e.g. "NiMesh"); its RTTI and scene-graph name.
bool IsKindOf(const void* obj, const char* kind);
void KindOf(const void* obj, char* out, size_t cap);
void NameOfNode(const void* obj, char* out, size_t cap);
}  // namespace rsxrscene

// The game's ClipFade (refs, never written), used by the native strings and pegs (features/strings,
// features/headstock).
extern "C" {
__declspec(dllexport) extern uintptr_t g_rsxr_fade_mgr;  // X_FADEMGR &ClipFade manager (0x1360480)
__declspec(dllexport) extern uintptr_t
    g_rsxr_fn_fadein;  // X_FADEIN  ClipFade_FadeInEntity 0x824E70 (EAX entity; mgr, s, 0, 1) ret 10h
__declspec(dllexport) extern uintptr_t g_rsxr_fn_fadeout;  // X_FADEOUT ClipFade_FadeOutEntity 0x825000 (same)
}
