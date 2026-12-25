#pragma once
#include "features/headstock/headstock.h"
#include "platform/field.h"
#include "platform/midhook.h"
#include <cstdint>
#include <intrin.h>

// The headstock's game glue. Only for code in src/features/headstock/.

extern "C" {
// Refs bound by Rsxr_Startup before any site is patched.
__declspec(dllexport) extern uintptr_t g_rsxr_fn_pegplace;  // X_PEGPLACE 0x59C630 stdcall(PegSet)
__declspec(dllexport) extern uintptr_t g_rsxr_fn_peglayer;  // X_PEGLAYER 0x59C6E0 stdcall(PegSet)
__declspec(dllexport) extern uintptr_t g_rsxr_pegnames;     // X_PEGNAMES 0x12ED0C0, the six color names
__declspec(dllexport) extern uintptr_t g_rsxr_peg_load;     // PSL1, slots a 6-string guitar loads (7)

// The PegSet glue's log lines. Exported so the emulator tests can replace it with `ret`.
__declspec(dllexport) void __cdecl Rsxr_HeadLog(const char* fmt, const void* a, const void* b, const void* c);
__declspec(dllexport) void __cdecl Rsxr_PegSetCtor(uint8_t* pegset);                 // PSC1
__declspec(dllexport) void __cdecl Rsxr_PegSetLoaded(uint8_t* pegset);               // PSL2
__declspec(dllexport) void __cdecl Rsxr_PegSetPlace(uint8_t* pegset);                // PSS1
__declspec(dllexport) void __cdecl Rsxr_PegNamed(uint8_t* session, uint32_t index);  // PSN2 (index >= 6)

// Mid-hook callbacks, PGH1 is in assetload_pegs.cpp.
__declspec(dllexport) void __cdecl Rsxr_Mid_PSC1(RsxrMid::Context&);
__declspec(dllexport) void __cdecl Rsxr_Mid_PSL1(RsxrMid::Context&);
__declspec(dllexport) void __cdecl Rsxr_Mid_PSL2(RsxrMid::Context&);  // call site, After placement
__declspec(dllexport) void __cdecl Rsxr_Mid_PSS1(RsxrMid::Context&);
__declspec(dllexport) void __cdecl Rsxr_Mid_PSR1(RsxrMid::Context&);
__declspec(dllexport) void __cdecl Rsxr_Mid_PSN1(RsxrMid::Context&);
__declspec(dllexport) void __cdecl Rsxr_Mid_PGH1(RsxrMid::Context&);
__declspec(dllexport) void __cdecl Rsxr_Mid_LT0(RsxrMid::Context&);
__declspec(dllexport) void __cdecl Rsxr_Mid_LT1(RsxrMid::Context&);
__declspec(dllexport) void __cdecl Rsxr_Mid_AL1(RsxrMid::Context&);

// PSN2 is a Wrap site on the named-color dispatch 0x59BF80, ret 4.
__declspec(dllexport) void __cdecl Rsxr_Mid_PSN2Before(RsxrMid::Context&);
__declspec(dllexport) void __cdecl Rsxr_Mid_PSN3Before(RsxrMid::Context&);
__declspec(dllexport) void __cdecl Rsxr_Mid_PSN2(RsxrMid::Context&);

// Link variables of the sites, bound by Rsxr_Startup.
__declspec(dllexport) extern uintptr_t g_rsxr_resume_PSL1, g_rsxr_target_PSL2, g_rsxr_resume_PSR1, g_rsxr_resume_PSN1,
    g_rsxr_resume_LT1, g_rsxr_resume_AL1;
}

inline constexpr RsxrMid::Wrap kRsxrWrapPSN2{1, RsxrMid::Conv::Stdcall};
inline constexpr RsxrMid::Wrap kRsxrWrapPSN3{1, RsxrMid::Conv::Stdcall};  // the same call at 0x5B09D2

// PSN1 sees every selection, also stock six-string tuner sessions.
void RsxrHead_TrackColourPlayer(uint8_t* session);

namespace rsxrhead {
// Game calls. Each returns without calling when its function or object is missing.

void GameShowEntity(uint8_t* entity, uint32_t show);  // 0x7AE370: EAX = entity, cdecl(show)
void GamePegSetCall(uintptr_t fn, uint8_t* pegset);   // 0x59C630 / 0x59C6E0: stdcall(PegSet)
// ClipFade_FadeInEntity 0x824E70 or FadeOutEntity 0x825000 for one peg.
void GameFade(uintptr_t fn, uint8_t* entity, float seconds);
// Does what 0x59C630 does per slot over the first `count` slots. Each taken peg takes its locator's world position and
// rotation. SEH-guarded, false on a fault or a missing function.
bool GamePlacePegs(uint8_t* pegset, unsigned count);

using rsxrmem::UncheckedField;
}  // namespace rsxrhead
