// Wrap-placement mid-hooks of the native N-slot chord code. The callee runs on copies of its arguments, and the
// callbacks read the caller's own.
#include "features/nslot/hooks.h"
#include "features/nslot/match.h"
#include "features/nslot/nslot.h"

extern "C" {
// PP1 builds the T8 and C8 arrays after SNG_Song_PostProcess, at the call 0x569137 on a loader thread. Full mode,
// because the helper allocates and logs. After the stock call, RsxrNs_OnPostProcessed(song) re-syncs the T8 array
// and builds the C8 array. The caller reloads EAX at 0x56913C, so the callee's return value is kept.
__declspec(dllexport) void __cdecl Rsxr_Mid_PP1(RsxrMid::Context& c) {
    RsxrNs_OnPostProcessed(RsxrMid::Ptr<void>(RsxrMid::Frame(c, kRsxrWrapPP1).Arg(0)));
}

// AM1 runs chord-mistake analysis with eight shifted targets. Site 0x87567D in Play_AnalyzeChordMistake 0x8755C0
// calls 0x4E6A70 (stdcall targets, tolerance, two time floats, ESI = matcher) with the chord's six targets shifted
// by EDI semitones. Argument 0 = EBP-0x1C and [EBP-0x44] = the template, a T8. The callee gets an int32[8] in the
// scratch instead, with strings 6/7 of the T8 shifted the same way (RsxrNs_Shift8). Full mode, once per mistake.
__declspec(dllexport) void __cdecl Rsxr_Mid_AM1Before(RsxrMid::Context& c) {
    RsxrMid::WrapFrame& f = RsxrMid::Frame(c, kRsxrWrapAM1);
    int32_t* eight = reinterpret_cast<int32_t*>(RsxrMid::Locals(c));

    RsxrNs_Shift8(eight, RsxrMid::Ptr<const int32_t>(f.Arg(0)),
                  RsxrMid::Ptr<const uint8_t>(RsxrMid::Dword(c.ebp - 0x44)), int(c.edi));
    f.Arg(0) = uint32_t(uintptr_t(eight));
}

// MD1 hooks the entry of Play_Matcher_DetectChord 0x4E7B30 (stdcall matcher, int32 targets[8], tolerance, history
// index, AL = matched, `ret 10h`). RsxrNs_DetectChord compacts up to six targets into the scratch's int32[6] and
// returns -1, so the stock function runs on them with its prologue replayed. Seven or eight targets and
// low chords (match.h) it judges itself and returns 0/1, skipping the stock function. Full mode, a few calls per frame
// at most.
__declspec(dllexport) void __cdecl Rsxr_Mid_MD1Before(RsxrMid::Context& c) {
    const RsxrMid::GameFcw fcw(c);  // game code runs below: the game's x87 control word

    RsxrMid::WrapFrame& f = RsxrMid::Frame(c, kRsxrWrapMD1);
    int32_t* six = reinterpret_cast<int32_t*>(RsxrMid::Locals(c));
    const int judged = RsxrNs_DetectChord(RsxrMid::Ptr<const uint8_t>(f.Arg(0)), RsxrMid::Ptr<const int32_t>(f.Arg(1)),
                                          int(f.Arg(2)), int(f.Arg(3)), six);

    if (judged != -1) {
        RsxrMid::WrapReturn(c, kRsxrWrapMD1, uint32_t(judged));
        return;
    }

    f.Arg(1) = uint32_t(uintptr_t(six));
}
}
