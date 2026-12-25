// Call-in entries written into the native GuitarStrings copies. Each runs a callback with the copy's registers in
// place of one stock instruction or call. Integer-only callbacks use Light mode, the glow read uses Sse because it
// returns an x87 value, and callbacks that reach float or game code use Full.
#include "features/colours/colours.h"
#include "features/nslot/nslot.h"
#include "features/strings/hooks.h"
#include "features/strings/strings.h"
#include "model/instrument.h"
#include "model/stringcolour.h"
#include "platform/log.h"

using RsxrMid::Byte;
using RsxrMid::Dword;
using RsxrMid::Ptr;
using RsxrMid::Push;

extern "C" {
// GSGL 0x544243, after the fldz, with EBX = renderer. Sets ESI = &glow[0] at +0x80 and EDI = -ESI, so the ramp's
// `mov ecx,[eax+esi+0x40]` reads main[k].
__declspec(dllexport) void __cdecl Rsxr_CallIn_GlowSetup(RsxrMid::Context& c) {
    c.esi = Dword(c.ebx + 4) + 0x80;
    c.edi = 0 - c.esi;
}

// The color slot the glow of mesh s reads. An extended bass uses CoopBassSlot. Exported so the call-in's only local
// callee stays Rsxr_GlowFixPtr, which tools/tests/callin_oracle.py checks.
__declspec(dllexport) __declspec(noinline) uint32_t __cdecl RsxrGs_GlowSlot(uint32_t renderer, uint32_t s) {
    const auto* gs = renderer ? Ptr<const uint8_t>(Dword(renderer + 4)) : nullptr;
    const uint8_t* info =
        gs && rsxrgs::IsNative(gs) ? *reinterpret_cast<const uint8_t* const*>(gs + rsxrgs::kInfo) : nullptr;
    const bool bass = info && rsxr::IsBassKind(info[rsxr::kInfoKind]) && rsxr::IsExtendedBass(info[rsxr::kInfoStrings]);

    return rsxrcolour::CoopBassSlot(s, bass, rsxrcolour::BassSongSwap(), rsxrcolour::HighCFromB());
}

// GSGL 0x544384 `mov eax,[ecx+eax*4+0x398]` loads the glow color pointer. ECX is the color manager, EAX is
// mode * 0xA8 + EDX, EDX the mesh index and EBX the renderer. Native colors read state 3 of the native manager, else
// strings 6 and 7 come from g_rsxr_ns_rgb. With g_rsxr_glow_fix strings 0-5 go through Rsxr_GlowFixPtr. Full mode.
__declspec(dllexport) void __cdecl Rsxr_CallIn_GlowColour(RsxrMid::Context& c) {
    const uint32_t modeA8 = c.eax - c.edx;
    const uint32_t s = RsxrGs_GlowSlot(c.ebx, c.edx);

    if (g_rsxr_native_colours) {
        c.eax = Dword(c.ecx + ((modeA8 ? 0xE0u : 0u) + s) * 4 + 0xE30);
    } else if (s >= 6) {
        const uint32_t mode = modeA8 ? 1 : 0;

        c.eax = reinterpret_cast<uintptr_t>(RsxrGs_NsRgb(mode, s, 2));
        return;
    } else {
        c.eax = Dword(c.ecx + (modeA8 + s) * 4 + 0x398);
    }

    if (g_rsxr_glow_fix && s < 6) {
        c.eax = reinterpret_cast<uintptr_t>(Rsxr_GlowFixPtr(Ptr<const float>(c.eax), Ptr(c.ecx), s));
    }
}

// GSGL 0x5443B3 `fld dword [ebx+edx*4+0xAC]` reads glow[mesh]. We point it at the native glow[8] at +0x80, and the
// thunk does the fld after restoring.
__declspec(dllexport) void __cdecl Rsxr_CallIn_GlowRead(RsxrMid::Context& c) {
    (void)RsxrMid::LoadSt0(c, *Ptr<const float>(Dword(c.ebx + 4) + c.edx * 4 + 0x80));
}

// GSHC 0x58E516 `cmp byte [ecx+esi+18h],0` with ECX = s, ESI = headstock and EDI = guitar. String s >= 6 counts as
// loaded while its segment exists.
__declspec(dllexport) void __cdecl Rsxr_CallIn_HsLoaded(RsxrMid::Context& c) {
    if (c.ecx < 6) {
        c.Compare(Byte(c.ecx + c.esi + 0x18), 0, 8);
        return;
    }

    const uint32_t handle = reinterpret_cast<uintptr_t>(RsxrGs_SegHandle(Ptr(c.edi), c.ecx));

    c.Test(handle, handle, 32);
}

// GSHC 0x58E52D loads the segment's color param into ECX. For s >= 6 we load the added segment's handle.
__declspec(dllexport) void __cdecl Rsxr_CallIn_HsSeg(RsxrMid::Context& c) {
    c.ecx = c.ecx < 6 ? Dword(Dword(c.esi + c.ecx * 4 + 0x20) + 0x0C)
                      : reinterpret_cast<uintptr_t>(RsxrGs_SegHandle(Ptr(c.edi), c.ecx));
}

// GSLD 0x59A5E9 calls Rnd_GetStringAttachPoint 0x594530 with ECX = info and cdecl(s, &vec3), returning AL. The stock
// query rejects s > 5, so added strings extrapolate. Stock strings tail-jump into it. Full mode.
__declspec(dllexport) void __cdecl Rsxr_CallIn_Attach(RsxrMid::Context& c) {
    const uint32_t s = Dword(c.esp + 4);

    if ((s & 0xFF) < rsxrgs::StockAttachCount(Ptr<const uint8_t>(c.ecx))) {
        c.jump = g_rsxr_fn_attach;
        return;
    }

    const RsxrMid::GameFcw fcw(c);  // RsxrGs_AttachExt calls the game's attach query twice
    const int spaced = RsxrGs_AttachSpaced(Ptr(c.ecx), s, Ptr<float>(Dword(c.esp + 8)));

    c.eax = spaced >= 0 ? uint32_t(spaced) : uint32_t(RsxrGs_AttachExt(Ptr(c.ecx), s, Ptr<float>(Dword(c.esp + 8))));
}

__declspec(dllexport) uintptr_t g_rsxr_callin_shape_ret = 0;

// GSLD 0x59A15B, 0x59A2EF and 0x59A6A8 call Rnd_FindStringBaseShape 0x5996A0, stdcall(obj, info, s). Added strings
// call it on copied arguments and return to g_rsxr_callin_shape_ret, which sets their atlas row.
__declspec(dllexport) void __cdecl Rsxr_CallIn_Shape(RsxrMid::Context& c) {
    const uint32_t obj = Dword(c.esp + 4), info = Dword(c.esp + 8), s = Dword(c.esp + 12);

    c.jump = g_rsxr_fn_shape;
    // Without the return entry we only run the stock lookup.
    if ((s & 0xFF) < rsxrgs::StockAttachCount(Ptr<const uint8_t>(info)) || !g_rsxr_callin_shape_ret) {
        return;
    }

    Push(c, s);
    Push(c, info);
    Push(c, obj);
    Push(c, g_rsxr_callin_shape_ret);
}

// The added string's shape lookup returned, EAX kept. [esp] is the copy's return address, then obj, info and s, which
// the entry's `ret 0x0C` pops. Full mode, because RsxrGs_ShapeDone stores a float.
__declspec(dllexport) void __cdecl Rsxr_CallIn_ShapeDone(RsxrMid::Context& c) {
    RsxrGs_ShapeDone(Ptr(Dword(c.esp + 4)), Dword(c.esp + 12));
}
}

RsxrMid::CallIn g_rsxr_callin_TP2{&Rsxr_CallIn_TP2, RsxrMid::Mode::Light};
RsxrMid::CallIn g_rsxr_callin_GlowSetup{&Rsxr_CallIn_GlowSetup, RsxrMid::Mode::Light};
RsxrMid::CallIn g_rsxr_callin_GlowColour{&Rsxr_CallIn_GlowColour, RsxrMid::Mode::Full};
RsxrMid::CallIn g_rsxr_callin_GlowRead{&Rsxr_CallIn_GlowRead, RsxrMid::Mode::Sse};
RsxrMid::CallIn g_rsxr_callin_HsLoaded{&Rsxr_CallIn_HsLoaded, RsxrMid::Mode::Light};
RsxrMid::CallIn g_rsxr_callin_HsSeg{&Rsxr_CallIn_HsSeg, RsxrMid::Mode::Light};
RsxrMid::CallIn g_rsxr_callin_Attach{&Rsxr_CallIn_Attach, RsxrMid::Mode::Full};
RsxrMid::CallIn g_rsxr_callin_Shape{&Rsxr_CallIn_Shape, RsxrMid::Mode::Light};
RsxrMid::CallIn g_rsxr_callin_ShapeDone{&Rsxr_CallIn_ShapeDone, RsxrMid::Mode::Full, 12};

bool RsxrGs_PrepareCallIns() {
    g_rsxr_callin_shape_ret = g_rsxr_callin_ShapeDone.Entry();

    return g_rsxr_callin_shape_ret != 0;
}
