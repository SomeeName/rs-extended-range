// Entry hooks of the 16 copied GuitarStrings functions, and the renderer's mesh collection. Each GS* entry jumps to
// the native copy for a native GuitarStrings, else to the trampoline. GRM1 and GRM2 in Rnd_StringRenderer_Setup
// 0x541880 collect the loaded count of main strings. Full mode, because the dispatch logs and uses SEH.
#include "features/strings/hooks.h"
#include "platform/midhook.h"
#include <cstdint>

using RsxrMid::Context;
using RsxrMid::Dword;

extern "C" __declspec(dllexport) uintptr_t g_rsxr_resume_GRM1 = 0, g_rsxr_resume_GRM2 = 0;

namespace {
enum class Obj : uint8_t { Eax, Edi, Esi, Arg1, None };

void Entry(Context& c, uint32_t kind, Obj where) {
    const uint32_t a1 = Dword(c.esp + 4), a2 = Dword(c.esp + 8);
    uint32_t gs = 0;

    switch (where) {
        case Obj::Eax:
            gs = c.eax;
            break;
        case Obj::Edi:
            gs = c.edi;
            break;
        case Obj::Esi:
            gs = c.esi;
            break;
        case Obj::Arg1:
            gs = a1;
            break;
        case Obj::None:
            break;
    }

    c.jump = static_cast<uint32_t>(RsxrGs_Target(kind, RsxrMid::Ptr(gs), a1, a2));
}
}  // namespace

// ID, kind, where the GuitarStrings is at the entry.
#define RSXR_GS_ENTRY(ID, KIND, WHERE)                                                                                 \
    extern "C" __declspec(dllexport) void __cdecl Rsxr_Mid_##ID(Context& c) {                                          \
        Entry(c, KIND, Obj::WHERE);                                                                                    \
    }
RSXR_GS_ENTRY(GSFR, 0, Eax)    // Rnd_GuitarStrings_Free 0x599D70
RSXR_GS_ENTRY(GSBD, 1, Arg1)   // 0x599E20
RSXR_GS_ENTRY(GSUL, 2, Arg1)   // unload 0x599EA0
RSXR_GS_ENTRY(GSLD, 3, Arg1)   // Rnd_GuitarStrings_Load 0x599F90 (GuitarStrings, context)
RSXR_GS_ENTRY(GSFO, 4, Edi)    // FadeOut 0x59A720
RSXR_GS_ENTRY(GSFI, 5, Edi)    // FadeIn 0x59A820
RSXR_GS_ENTRY(GSXF, 6, Arg1)   // UpdateTransforms 0x59A920
RSXR_GS_ENTRY(GSWD, 7, Edi)    // 0x59AA60
RSXR_GS_ENTRY(GSUP, 8, Esi)    // Update 0x59AAE0
RSXR_GS_ENTRY(GSRS, 9, Edi)    // ResetState 0x59AC20
RSXR_GS_ENTRY(GSPK, 10, Arg1)  // Pluck 0x59AD30
RSXR_GS_ENTRY(GSVB, 11, Arg1)  // 0x59AD80
RSXR_GS_ENTRY(GSIC, 12, Arg1)  // InitColors 0x59ADC0 (GuitarStrings, info)
RSXR_GS_ENTRY(GSDM, 13, None)  // UpdateSectionDimming 0x460550 (stack context)
RSXR_GS_ENTRY(GSGL, 14, None)  // Rnd_StringRenderer_UpdateGlow 0x5441A0 (stack renderer)
RSXR_GS_ENTRY(GSHC, 15, None)  // headstock segment colours 0x58E4F0 (stack headstock, guitar)
#undef RSXR_GS_ENTRY

// GRM1 hooks 0x541D44 `mov dword [ebp-0x14],6`, the main-string mesh countdown, and stores the loaded count instead.
extern "C" __declspec(dllexport) void __cdecl Rsxr_Mid_GRM1(Context& c) {
    const uint32_t gs = Dword(Dword(c.ebp + 8) + 4);

    *reinterpret_cast<uint32_t*>(c.ebp - 0x14) = RsxrGs_MeshCount(RsxrMid::Ptr(gs));
    c.jump = static_cast<uint32_t>(g_rsxr_resume_GRM1);
}

// GRM2 hooks 0x541D54, which loads main[s] with EAX = GuitarStrings and ECX = 4*s. A native one reads the native array.
extern "C" __declspec(dllexport) void __cdecl Rsxr_Mid_GRM2(Context& c) {
    const bool native = rsxrgs::IsNative(RsxrMid::Ptr(c.eax));
    const uint32_t main = Dword(c.ecx + c.eax + (native ? rsxrgs::kMain : 0x04u));

    c.eax = Dword(main + 4);
    c.jump = static_cast<uint32_t>(g_rsxr_resume_GRM2);
}
