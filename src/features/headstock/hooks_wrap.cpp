// The headstock's Wrap mid-hooks (ARCHITECTURE.md section 14 "Wrap placement").
#include "features/headstock/hooks.h"

extern "C" {
// PSN2 is the call of the named-color dispatch 0x59BF80 at 0x5B08F6, EAX = name, ECX = player, [esp+4] = slot or
// NULL, ret 4. EBX = peg index and ESI = session are callee-saved. Before, a NULL slot skips the call instead of
// dereferencing it. After, index >= 6 adds Rsxr_PegNamed. Full mode, once per tuner selection.
__declspec(dllexport) void __cdecl Rsxr_Mid_PSN2Before(RsxrMid::Context& c) {
    if (RsxrMid::Frame(c, kRsxrWrapPSN2).Arg(0) == 0) {
        RsxrMid::WrapReturn(c, kRsxrWrapPSN2, c.eax);
    }
}

// PSN3 is the same call at 0x5B09D2 in the tuner's per-peg loop 0x5B0960. A NULL slot, a peg without a locator on the
// model, skips the call. No after part.
__declspec(dllexport) void __cdecl Rsxr_Mid_PSN3Before(RsxrMid::Context& c) {
    if (RsxrMid::Frame(c, kRsxrWrapPSN3).Arg(0) == 0) {
        RsxrMid::WrapReturn(c, kRsxrWrapPSN3, c.eax);
    }
}

__declspec(dllexport) void __cdecl Rsxr_Mid_PSN2(RsxrMid::Context& c) {
    if (c.ebx >= 6) {
        Rsxr_PegNamed(RsxrMid::Ptr(c.esi), c.ebx);
    }
}
}
