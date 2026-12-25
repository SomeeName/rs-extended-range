// Call-in entries written into the tuner copies. They run these callbacks with the copy's registers.
#include "features/publish/publish.h"
#include "features/tuner/hooks.h"
#include "platform/midhook.h"

using RsxrMid::Dword;
using RsxrMid::Ptr;

extern "C" {
// TU8A 0x7E72D0, 13 bytes, EAX = InstrumentInfo, CL = first. Returns the edge string in EAX and keeps the other
// registers and the flags.
__declspec(dllexport) void __cdecl Rsxr_CallIn_PubEdge(RsxrMid::Context& c) {
    c.eax = RsxrPublish_EdgeCopy(Ptr(c.eax), c.ecx & 0xFF);
}

// stdcall (session, dir), `ret 8`. Keeps ECX and EDX, because the copies hold values there across the step.
__declspec(dllexport) void __cdecl Rsxr_CallIn_Tu8Advance(RsxrMid::Context& c) {
    c.eax = uint32_t(RsxrTu8_AdvanceC(Ptr(Dword(c.esp + 4)), int(Dword(c.esp + 8))));
}

// stdcall (session), `ret 4`. Keeps ECX and EDX.
__declspec(dllexport) void __cdecl Rsxr_CallIn_Tu8First(RsxrMid::Context& c) {
    c.eax = RsxrTu8_FirstC(Ptr(Dword(c.esp + 4)));
}
}

RsxrMid::CallIn g_rsxr_callin_PubEdge{&Rsxr_CallIn_PubEdge, RsxrMid::Mode::Full};
RsxrMid::CallIn g_rsxr_callin_Tu8Advance{&Rsxr_CallIn_Tu8Advance, RsxrMid::Mode::Full, 8};
RsxrMid::CallIn g_rsxr_callin_Tu8First{&Rsxr_CallIn_Tu8First, RsxrMid::Mode::Full, 4};
