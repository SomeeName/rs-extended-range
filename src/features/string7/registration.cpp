// The per-guitar 7-string look's hooks, looked up by src/registry.cpp (Rsxr_FindHook) and written by the main batch.
// Group Core, as before the move: N1 N5 N12 N13 N18-N21 are base 7-string sites, the X_* rows data references (game
// functions the native strings, pegs, frets and headstock model call), R2 the note head probe of [debug] diagnostics,
// BD1-BD4 string 6's bend direction, BD5 the chord sustain's bend direction vote over strings 6/7,
// TL1 the draw layer of the note tails of strings 6/7.
#include "features/scene/scene.h"
#include "features/string7/string7.h"
#include "model/gates.h"
#include "model/groups.h"
#include <iterator>

extern "C" {
void Rsxr_Mid_N1(RsxrMid::Context&);
void Rsxr_Mid_N21(RsxrMid::Context&);
void Rsxr_Mid_N13(RsxrMid::Context&);
void Rsxr_Mid_N5(RsxrMid::Context&);
void Rsxr_Mid_N18(RsxrMid::Context&);
void Rsxr_Mid_N19(RsxrMid::Context&);
void Rsxr_Mid_N20(RsxrMid::Context&);
extern uintptr_t g_rsxr_resume_N1, g_rsxr_resume_N21;
extern uintptr_t g_rsxr_resume_N18, g_rsxr_resume_N19, g_rsxr_resume_N20;
extern uintptr_t g_rsxr_target_N18, g_rsxr_target_N19, g_rsxr_target_N20;
void Rsxr_Mid_R2(RsxrMid::Context&);   // hooks_lanes.cpp, sse mode
void Rsxr_Mid_BD1(RsxrMid::Context&);  // hooks_benddir.cpp
void Rsxr_Mid_BD2(RsxrMid::Context&);
void Rsxr_Mid_BD3(RsxrMid::Context&);
void Rsxr_Mid_BD4(RsxrMid::Context&);
void Rsxr_Mid_BD5(RsxrMid::Context&);
void Rsxr_Mid_TL1(RsxrMid::Context&);  // hooks_taillayer.cpp
extern uintptr_t g_rsxr_resume_BD1, g_rsxr_target_BD1, g_rsxr_resume_BD2, g_rsxr_target_BD2;
extern uintptr_t g_rsxr_resume_BD3, g_rsxr_target_BD3, g_rsxr_resume_BD4, g_rsxr_target_BD4;
}

namespace {
const RsxrHook kHooks[] = {
    Rsxr_Mid("N1", &Rsxr_Mid_N1, &g_rsxr_resume_N1),
    Rsxr_Mid("N5", &Rsxr_Mid_N5),
    Rsxr_Ref("X_ALLOC", &g_rsxr_fn_alloc),
    Rsxr_Ref("X_STRCTOR", &g_rsxr_fn_strctor),
    Rsxr_Ref("X_SHAPE", &g_rsxr_fn_shape),
    Rsxr_Ref("X_SHOW", &g_rsxr_fn_show),
    Rsxr_Ref("X_SETPOS", &g_rsxr_fn_setpos),
    Rsxr_Ref("X_SETROT", &g_rsxr_fn_setrot),
    Rsxr_Ref("X_DT", &g_rsxr_frame_global),
    Rsxr_Site("N12").Gate(kRsxrGateString7Line),
    Rsxr_Mid("N13", &Rsxr_Mid_N13),
    Rsxr_Mid("N18", &Rsxr_Mid_N18, &g_rsxr_resume_N18, &g_rsxr_target_N18),
    Rsxr_Mid("N19", &Rsxr_Mid_N19, &g_rsxr_resume_N19, &g_rsxr_target_N19).Light(),
    Rsxr_Mid("N20", &Rsxr_Mid_N20, &g_rsxr_resume_N20, &g_rsxr_target_N20).Light(),
    Rsxr_Mid("N21", &Rsxr_Mid_N21, &g_rsxr_resume_N21),
    Rsxr_Ref("X_DETACH", &g_rsxr_fn_detach),
    // note head probe D1, diagnostics only (hooks_lanes.cpp; per note and frame: sse mode)
    Rsxr_Mid("R2", &Rsxr_Mid_R2).Sse().Diag(),
    // string 6's bend direction (hooks_benddir.cpp)
    Rsxr_Mid("BD1", &Rsxr_Mid_BD1, &g_rsxr_resume_BD1, &g_rsxr_target_BD1).Light(),
    Rsxr_Mid("BD2", &Rsxr_Mid_BD2, &g_rsxr_resume_BD2, &g_rsxr_target_BD2).Light(),
    Rsxr_Mid("BD3", &Rsxr_Mid_BD3, &g_rsxr_resume_BD3, &g_rsxr_target_BD3).Light(),
    Rsxr_Mid("BD4", &Rsxr_Mid_BD4, &g_rsxr_resume_BD4, &g_rsxr_target_BD4).Light(),
    // the chord sustain's bend direction vote counts strings 6/7 (issue #593)
    Rsxr_Mid("BD5", &Rsxr_Mid_BD5).Light(),
    // the note tails of strings 6/7 draw in front of the low E's (issue #614)
    Rsxr_Mid("TL1", &Rsxr_Mid_TL1).Light(),
};
}  // namespace

extern const RsxrHookTable kRsxrString7Hooks = {Rsxr_Group(RsxrFeature::Core), kHooks, std::size(kHooks)};
