// The fret bar Wrap mid-hooks. F1 runs the stock Rnd_FretBars_ApplyTransforms, then Rsxr_FretsAfterApply. IN1 runs
// the stock inlay placement, then Rsxr_InlaysAfter. Full mode, since both helpers use floats.
#include "features/frets/hooks.h"

using RsxrMid::Context;

extern "C" {
// F1 hooks the entry of Rnd_FretBars_ApplyTransforms 0x58FB20. EAX = FretGrid, ECX = guitar, no stack arguments,
// plain `ret`, x87 empty at both ends. The prologue `push ebp; mov ebp,esp; sub esp,0x34` is replayed. After the
// stock function, Rsxr_FretsAfterApply(grid) re-places the bars. Its return registers are kept.
__declspec(dllexport) void __cdecl Rsxr_Mid_F1(Context& c) {
    const RsxrMid::GameFcw fcw(c);  // the game's x87 control word for the game code below

    Rsxr_FretsAfterApply(RsxrMid::Ptr(RsxrMid::Frame(c, kRsxrWrapF1).eax));
}

// IN1 hooks the call of Rnd_Inlays_ApplyTransforms 0x59BA80 at 0x593074. EAX = guitar, [esp+4] = inlay set, `ret 4`.
// Rsxr_InlaysAfter then re-places the inlays. EAX comes back as the guitar, and the caller reloads it at 0x593079.
__declspec(dllexport) void __cdecl Rsxr_Mid_IN1(Context& c) {
    const RsxrMid::GameFcw fcw(c);  // the game's x87 control word for the game code below

    RsxrMid::WrapFrame& f = RsxrMid::Frame(c, kRsxrWrapIN1);

    Rsxr_InlaysAfter(RsxrMid::Ptr(f.eax), RsxrMid::Ptr(f.Arg(0)));
    c.eax = f.eax;
}
}
