// Mid-hooks that make the stock FretGrid and GuitarStrings code follow the native string count at InstrumentInfo
// +0xB. Bounds that were a hard 6 read the count, the build covers strings 0-7, and attach point, finger and edge
// queries cover the native strings. Written only with the publication ports.
// Light where the site runs per cell or note with an integer helper. PUBGP (site R1) is SSE, because it runs per gem
// and cell and its helper computes floats. The rest are full.
#include "features/publish/hooks.h"
#include "features/publish/publish.h"
#include "features/strings/strings.h"
#include "model/instrument.h"
#include "model/slots.h"
#include "platform/midhook.h"
#include <cstdint>

using RsxrMid::Byte;
using RsxrMid::Context;
using RsxrMid::Dword;
using RsxrMid::Ptr;

extern "C" {
__declspec(dllexport) uintptr_t g_rsxr_resume_PUBGS = 0, g_rsxr_target_PUBGS = 0;
__declspec(dllexport) uintptr_t g_rsxr_resume_PUBGE1 = 0, g_rsxr_target_PUBGE1 = 0;
__declspec(dllexport) uintptr_t g_rsxr_resume_PUBGE2 = 0, g_rsxr_target_PUBGE2 = 0;
__declspec(dllexport) uintptr_t g_rsxr_resume_PUBGC = 0, g_rsxr_resume_PUBGO = 0, g_rsxr_resume_PUBGB = 0;
__declspec(dllexport) uintptr_t g_rsxr_resume_PUBEDGE = 0;
}

namespace {
uint32_t WithLow8(uint32_t reg, uint32_t low) {
    return (reg & ~0xFFu) | (low & 0xFF);
}

// `cmp string, byte [info+0Bh]; jae target`, then the resume. The flags are the compare's, as in stock.
void BoundGuard(Context& c, uint32_t string, uint32_t info, uintptr_t resume, uintptr_t target) {
    const uint32_t count = Byte(info + rsxr::kInfoStrings);

    c.Compare(string, count, 8);
    c.jump = static_cast<uint32_t>((string & 0xFF) >= count ? target : resume);
}
}  // namespace

// PUBGS 0x5903BD, PUBGE1 0x7E3488 and PUBGE2 0x7E367D compare the string against the published count, not 6.
extern "C" __declspec(dllexport) void __cdecl Rsxr_Mid_PUBGS(Context& c) {
    BoundGuard(c, c.eax, c.edi, g_rsxr_resume_PUBGS, g_rsxr_target_PUBGS);
}

extern "C" __declspec(dllexport) void __cdecl Rsxr_Mid_PUBGE1(Context& c) {
    BoundGuard(c, c.edx, c.esi, g_rsxr_resume_PUBGE1, g_rsxr_target_PUBGE1);
}

// PUBGE2 also displaces the following `cmp byte [esi+8],0`, whose flags the `je 0x7E368A` at the resume reads, so the
// hook repeats that compare on the accepted path. CONFIRMED by a run of the stock bytes (test_publish_grid_emu.py).
// HYPOTHESIS: InstrumentInfo +8 is a direction flag of the fret offset ECX passed to 0x58E6E0.
extern "C" __declspec(dllexport) void __cdecl Rsxr_Mid_PUBGE2(Context& c) {
    BoundGuard(c, c.ebx, c.esi, g_rsxr_resume_PUBGE2, g_rsxr_target_PUBGE2);
    if (c.jump == static_cast<uint32_t>(g_rsxr_resume_PUBGE2)) {
        c.Compare(Byte(c.esi + 8), 0, 8);
    }
}

// PUBGC 0x58F8AF in Rnd_FretGrid_Build 0x58F8A0 caps the string count of the stock prefix traversal at 6, so the
// stock loops keep their six-string shape and PUBGB builds the extra cells. The flags of `cmp cl,6` are dead.
extern "C" __declspec(dllexport) void __cdecl Rsxr_Mid_PUBGC(Context& c) {
    const uint32_t count = Byte(c.eax + rsxr::kInfoStrings);

    c.ecx = WithLow8(c.ecx, count > 6 ? 6 : count);
    c.edx = WithLow8(c.edx, Byte(c.eax + 0x0C));
    c.jump = static_cast<uint32_t>(g_rsxr_resume_PUBGC);
}

// PUBGO 0x58FCF6 fills all eight world columns before the active count is published. A bass with four or five strings
// fills only those. A 6-string bass fills eight too, and the count check of GetCellPos keeps cells 6/7 unused.
extern "C" __declspec(dllexport) void __cdecl Rsxr_Mid_PUBGO(Context& c) {
    const uint32_t count = Byte(c.eax + rsxr::kInfoStrings);

    c.edx = WithLow8(c.edx, count < 6 ? count : 8);
    c.Compare32(c.esp, 0x24);
    c.esp -= 0x24;
    c.jump = static_cast<uint32_t>(g_rsxr_resume_PUBGO);
}

// PUBGB 0x58FA25 `mov eax,2`, the complete exit of Rnd_FretGrid_Build, with [ebp+8] grid and [ebp+0xC] guitar.
// RsxrPublish_GridBuild builds cells 6/7 and returns 2, or not ready while the strings load. Flags are dead.
extern "C" __declspec(dllexport) void __cdecl Rsxr_Mid_PUBGB(Context& c) {
    const RsxrMid::GameFcw fcw(c);  // game code runs below: the game's x87 control word

    c.eax = static_cast<uint32_t>(RsxrPublish_GridBuild(Ptr(Dword(c.ebp + 8)), Ptr(Dword(c.ebp + 0x0C))));
    c.jump = static_cast<uint32_t>(g_rsxr_resume_PUBGB);
}

// PUBGA hooks Rnd_GetStringAttachPoint 0x594530. With [neck] spacing_* every string is scaled, else added strings go
// to RsxrGs_AttachExt. Only the low byte of the string may be compared, because Rnd_GuitarStrings_Load pushes a dword
// with stale upper bytes. A dword compare hung the song load. CONFIRMED, tests/pubfix run5.
extern "C" __declspec(dllexport) void __cdecl Rsxr_Mid_PUBGA(Context& c) {
    const RsxrMid::GameFcw fcw(c);  // game code runs below: the game's x87 control word

    const uint32_t s = Byte(c.esp + 4);
    const int spaced = RsxrGs_AttachSpaced(Ptr(c.ecx), s, Ptr<float>(Dword(c.esp + 8)));

    if (spaced >= 0) {
        RsxrMid::Return(c, static_cast<uint32_t>(spaced));
        return;
    }

    // Stock strings use the stock code, RsxrGs_AttachExt answers the added ones, and the capacity and above get 0.
    if (s < rsxr::kStockBassStrings ||
        (s < rsxr::kStringCapacity && s < rsxrgs::StockAttachCount(Ptr<const uint8_t>(c.ecx)))) {
        return;
    }

    const uint32_t point =
        s < rsxr::kStringCapacity
            ? static_cast<uint32_t>(RsxrGs_AttachExt(Ptr(c.ecx), Dword(c.esp + 4), Ptr<float>(Dword(c.esp + 8))))
            : 0;

    RsxrMid::Return(c, point);
}

// PUBGF 0x58CF90, the finger-span function, stdcall with the template, the span out pointer and EDI = finger. With
// the ports on, RsxrPublish_FingerSpan scans physical ranks for T8 templates and the stock way for stock ones.
extern "C" __declspec(dllexport) void __cdecl Rsxr_Mid_PUBGF(Context& c) {
    if (!g_rsxr_native_publish) {
        return;
    }

    const int span = RsxrPublish_FingerSpan(Ptr<const uint8_t>(Dword(c.esp + 4)), c.edi, Ptr<int>(Dword(c.esp + 8)));

    RsxrMid::Return(c, static_cast<uint32_t>(span), 8);
}

// PUBFA 0x58CDC0, the neck finger marker entry. AL is the string, ECX the template, EDI the owner. The stock loop
// anchored a barre over low B and E on the E. With the ports it uses the lowest physical string and notes bass markers.
extern "C" __declspec(dllexport) void __cdecl Rsxr_Mid_PUBFA(Context& c) {
    if (!g_rsxr_native_publish) {
        return;
    }

    c.eax =
        WithLow8(c.eax, RsxrPublish_FingerAnchor(Ptr<const uint8_t>(c.ecx), c.eax & 0xFF, Ptr<const uint8_t>(c.edi)));
}

// PUBBC 0x58C7DC in the finger marker update 0x58C690, where the barre clip is re-seeked after a span change. [EBP+8]
// is the owner, EBX the marker, [ESP+0x14] the clip duration. RsxrPublish_BarreFit fits it to an extended neck.
extern "C" __declspec(dllexport) void __cdecl Rsxr_Mid_PUBBC(Context& c) {
    if (!g_rsxr_native_publish) {
        return;
    }

    RsxrPublish_BarreFit(Ptr<const uint8_t>(Dword(c.ebp + 8)), Ptr<uint8_t>(c.ebx), Ptr<float>(c.esp + 0x14));
}

// PUBEDGE 0x7E72D0 in the string-action function 0x7E7140, EAX = info, CL = first. The stock edge `first ? 0 :
// count-1` becomes RsxrPublish_Edge, the physical rank of the first or last string. Flags are dead.
extern "C" __declspec(dllexport) void __cdecl Rsxr_Mid_PUBEDGE(Context& c) {
    c.eax = RsxrPublish_Edge(Ptr(c.eax), c.ecx & 0xFF);
    c.jump = static_cast<uint32_t>(g_rsxr_resume_PUBEDGE);
}

// PUBGP replaces Rnd_FretGrid_GetCellPos 0x58FE00 at site R1. AL is the fret, ECX out, the stack holds grid, k and
// string, `ret 0Ch`. Strings below the built count are answered from the native cells, the rest get 0.
extern "C" __declspec(dllexport) void __cdecl Rsxr_Mid_PUBGP(Context& c) {
    const uint32_t grid = Dword(c.esp + 4), k = Dword(c.esp + 8), string = Dword(c.esp + 12);

    c.eax = uint32_t(RsxrPublish_GridPos(Ptr(grid), c.eax, k, string, Ptr<float>(c.ecx)));
    RsxrMid::Ret(c, 12);
}
