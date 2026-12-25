// Mid-hook callbacks of the native GuitarStrings. The free sizes at guitar release and the two section-dimming loops
// at song start and end. tools/tests/test_midhook_cold.py checks them against the old naked stubs. Must not throw.
#include "features/strings/hooks.h"

using RsxrMid::Dword;
using RsxrMid::Push;

extern "C" {
// Link variables of the sites, bound by Rsxr_Startup.
__declspec(dllexport) uintptr_t g_rsxr_target_GSA1 = 0, g_rsxr_resume_GRM3 = 0, g_rsxr_resume_GRM4 = 0,
                                g_rsxr_resume_GSZ1 = 0, g_rsxr_resume_GIZ1 = 0, g_rsxr_resume_GSSS = 0,
                                g_rsxr_target_GSSS = 0, g_rsxr_target_GSSE = 0;
}

// GSZ1 0x59280A `push 0x40; push 3; push esi` at guitar release 0x592770, ESI = GuitarStrings. A native one is
// freed with size 0xB0 and its marker and magic cleared, so a recycled block never looks native.
extern "C" __declspec(dllexport) void __cdecl Rsxr_Mid_GSZ1(RsxrMid::Context& c) {
    uint32_t size = rsxrgs::kStockGsSize;
    uint8_t* const gs = reinterpret_cast<uint8_t*>(c.esi);

    if (rsxrgs::IsNative(gs)) {
        *reinterpret_cast<uint16_t*>(gs + rsxrgs::kMarkerOff) = 0;
        *reinterpret_cast<uint32_t*>(gs + rsxrgs::kMagicOff) = 0;
        size = rsxrgs::kGsSize;
    }

    Push(c, size);
    Push(c, 3);
    Push(c, c.esi);
    c.jump = uint32_t(g_rsxr_resume_GSZ1);
}

// GIZ1 0x592824 `push 0x38; push 3; push esi`, ESI = InstrumentInfo. RsxrGs_InfoFreeSize unregisters a native one
// and returns its size in EAX.
extern "C" __declspec(dllexport) void __cdecl Rsxr_Mid_GIZ1(RsxrMid::Context& c) {
    c.eax = RsxrGs_InfoFreeSize(reinterpret_cast<uint8_t*>(c.esi));
    Push(c, c.eax);
    Push(c, 3);
    Push(c, c.esi);
    c.jump = uint32_t(g_rsxr_resume_GIZ1);
}

// GSSS 0x7DFDBB in Play_Session_OnSongStart 0x7DFB50 `xor al,al; cmp [edx+0x0B],al; jbe 0x7DFDD4`, with ECX =
// GuitarStrings, EDX = info, EBX = session. A loaded native GuitarStrings of this info sets the dimming flag +0x70 on
// all loaded strings and joins at 0x7DFDD4 with EAX = count, ESI = last string and the flags of `cmp edi,eax`.
// Anything else runs the stock span.
extern "C" __declspec(dllexport) void __cdecl Rsxr_Mid_GSSS(RsxrMid::Context& c) {
    const uint8_t* const gs = reinterpret_cast<const uint8_t*>(c.ecx);
    if (!rsxrgs::IsNative(gs) || Dword(c.ecx + rsxrgs::kInfo) != c.edx || gs[rsxrgs::kTailComplete] == 0) {
        return;
    }

    const uint32_t count = *reinterpret_cast<const uint8_t*>(c.edx + rsxrgs::kInfoLoaded);

    for (uint32_t i = 0; i < count; ++i) {
        c.esi = Dword(c.ecx + rsxrgs::kMain + 4 * i);
        *reinterpret_cast<uint8_t*>(c.esi + 0x70) = 1;
    }

    c.eax = count;
    c.Compare32(count, count);
    c.jump = uint32_t(g_rsxr_target_GSSS);
}

// GSSE 0x7E005E in Play_Session_OnSongEnd_ClearStringDimming 0x7E0040 `cmp [edx+0x0B],bl; jbe 0x7E0074`, ECX =
// GuitarStrings, EDX = info, BL = 0. A native one clears +0x70 on all 8 strings and leaves EAX = capacity, EDI = the
// last slot and the flags of `cmp eax,8`.
extern "C" __declspec(dllexport) void __cdecl Rsxr_Mid_GSSE(RsxrMid::Context& c) {
    if (!rsxrgs::IsNative(reinterpret_cast<const uint8_t*>(c.ecx))) {
        return;
    }

    for (uint32_t i = 0; i < rsxr::kStringCapacity; ++i) {
        c.edi = Dword(c.ecx + rsxrgs::kMain + 4 * i);
        if (c.edi) {
            *reinterpret_cast<uint8_t*>(c.edi + 0x70) = uint8_t(c.ebx);
        }
    }

    c.eax = 8;
    c.Compare32(8, 8);
    c.jump = uint32_t(g_rsxr_target_GSSE);
}

// GSA1 is the call of the allocator 0x8F9D40 at 0x592644 in the guitar ctor 0x5925F0, after `push 0x40`, cdecl(size,
// 0). Before placement sets the size to the native 0xB0.
extern "C" __declspec(dllexport) void __cdecl Rsxr_Mid_GSA1(RsxrMid::Context& c) {
    *RsxrMid::Ptr<uint32_t>(c.esp + 4) = rsxrgs::kGsSize;
}

// GRM3 0x541EE5 `mov edx,[ebp+0x10]; fld dword [edx+0x1199D9C]` in Rnd_StringRenderer_Setup 0x541880 loads the
// guitar V row of mesh s, EDX = 4*s. Strings 6/7 load g_rsxr_ns_v instead, since the stock table has six rows. The
// others replay the stock bytes. The flags are those of `cmp edx,0x18`.
extern "C" __declspec(dllexport) void __cdecl Rsxr_Mid_GRM3(RsxrMid::Context& c) {
    const uint32_t row = Dword(c.ebp + 0x10);

    c.Compare32(row, 0x18);
    if (row < 0x18 || row >= 0x18 + 4 * 2 || !c.PushSt0(g_rsxr_ns_v[(row - 0x18) / 4])) {
        return;
    }

    c.edx = row;
    c.jump = uint32_t(g_rsxr_resume_GRM3);
}

// GRM4 0x541EDA `mov ecx,[ebp+0x10]; fld dword [ecx+0x1199D8C]`, the same load for a bass, ECX = 4*s. The stock table
// has four rows and the guitar's follows it, so the low B and the high C would get guitar rows 0 and 1. They load the
// rows of the E and the G instead, like their string objects.
extern "C" __declspec(dllexport) void __cdecl Rsxr_Mid_GRM4(RsxrMid::Context& c) {
    const uint32_t row = Dword(c.ebp + 0x10), s = row / 4;

    if (s < rsxr::kStockBassStrings || s >= rsxr::kPlayableBassStrings || !c.PushSt0(rsxrgs::BassStringRow(s))) {
        return;
    }

    c.ecx = row;
    c.jump = uint32_t(g_rsxr_resume_GRM4);
}
