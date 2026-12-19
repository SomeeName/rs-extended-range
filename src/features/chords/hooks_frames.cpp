// B1 - 0x7A2BCA in the chord box builder 0x7A2500, after Rnd_GemGeom_Ctor of the frame (mode 4): EAX = the geometry
// component (or 0), [EBP+8] = chord render object, [EBP+0Ch] = the highway (guitar at +37Ch). RsxrChord_OnBoxGeom
// marks the component of every chord frame of a 7/8-string arrangement (B2 scales the marked ones); the thunk then
// replays `mov esi,[ebp+18h]; push eax; call 0x7A88B0`. Full mode: runs per chord frame built, and the helper uses
// SSE (struct copies, CRT), which the light thunk does not save.
#include "features/chords/chords.h"
#include "platform/midhook.h"

using RsxrMid::Dword;

extern "C" __declspec(dllexport) uintptr_t g_rsxr_target_BA1 = 0, g_rsxr_target_BA2 = 0, g_rsxr_target_BA3 = 0,
                                           g_rsxr_target_BA4 = 0;

extern "C" __declspec(dllexport) void __cdecl Rsxr_Mid_B1(RsxrMid::Context& c) {
    RsxrChord_OnBoxGeom(reinterpret_cast<void*>(c.eax), reinterpret_cast<const void*>(Dword(c.ebp + 8)),
                        reinterpret_cast<const void*>(Dword(c.ebp + 0x0C)));
}

// BA1 / BA2 - the two accent pieces of the chord box builder 0x7A2500, [EBP+0Ch] = the highway. BA1 after the create
// 0x7A23D0 of the start-fret piece (0x7A2BF9, EAX = component, entity at +74h: the piece code after it also exists a
// second time in the builder, the model hashes before it do not). BA2 after Entity_SetRotationEuler of the end-fret
// piece (0x7A2E6E, [ESP] = the entity, the arguments are not popped yet). The span is a shader parameter, so it does
// not matter that BA1 runs before the piece is placed. Full mode: the helper calls the game's span setter.
extern "C" __declspec(dllexport) void __cdecl Rsxr_Mid_BA1(RsxrMid::Context& c) {
    const RsxrMid::GameFcw fcw(c);

    if (c.eax) {
        RsxrChord_OnAccentPiece(reinterpret_cast<void*>(Dword(c.eax + 0x74)),
                                reinterpret_cast<const void*>(Dword(c.ebp + 0x0C)));
    }
}

extern "C" __declspec(dllexport) void __cdecl Rsxr_Mid_BA2(RsxrMid::Context& c) {
    const RsxrMid::GameFcw fcw(c);

    RsxrChord_OnAccentPiece(reinterpret_cast<void*>(Dword(c.esp)), reinterpret_cast<const void*>(Dword(c.ebp + 0x0C)));
}

// BA3 / BA4 - the builder has a second accent block (from 0x7A2E79, other models) with the same two pieces. After its
// Entity_SetRotationEuler calls (0x7A2FD7 start fret, 0x7A3111 end fret) [ESP] = the piece's entity, as at BA2.
extern "C" __declspec(dllexport) void __cdecl Rsxr_Mid_BA3(RsxrMid::Context& c) {
    Rsxr_Mid_BA2(c);
}

extern "C" __declspec(dllexport) void __cdecl Rsxr_Mid_BA4(RsxrMid::Context& c) {
    Rsxr_Mid_BA2(c);
}
