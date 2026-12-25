// The chord-diagram hooks DGB, DGM, DGS and TP13, written only with g_rsxr_diagrams. The X_D* refs to the game's
// dictionary functions are data references and stay in the Core group.
#include "features/diagrams/diagrams.h"
#include "model/gates.h"
#include "model/groups.h"
#include <iterator>

extern "C" {
void Rsxr_Mid_DGM(RsxrMid::Context&);
void Rsxr_Mid_DGS(RsxrMid::Context&);
void Rsxr_Mid_TP13(RsxrMid::Context&);
void Rsxr_Mid_DGB(RsxrMid::Context&);
extern uintptr_t g_rsxr_resume_TP13;
extern uintptr_t g_rsxr_dkey, g_rsxr_dnumber, g_rsxr_dset, g_rsxr_ddrop;
}

namespace {
const RsxrHook kHooks[] = {
    Rsxr_Mid("DGM", &Rsxr_Mid_DGM).Gate(kRsxrGateDiagrams),
    Rsxr_Mid("DGB", &Rsxr_Mid_DGB).Gate(kRsxrGateDiagrams),
    Rsxr_Mid("DGS", &Rsxr_Mid_DGS).Gate(kRsxrGateDiagrams),
    Rsxr_Mid("TP13", &Rsxr_Mid_TP13, &g_rsxr_resume_TP13).Gate(kRsxrGateDiagrams),
    Rsxr_Ref("X_DKEY", &g_rsxr_dkey),
    Rsxr_Ref("X_DNUMBER", &g_rsxr_dnumber),
    Rsxr_Ref("X_DSET", &g_rsxr_dset),
    Rsxr_Ref("X_DDROP", &g_rsxr_ddrop),
};
}  // namespace

extern const RsxrHookTable kRsxrDiagramHooks = {Rsxr_Group(RsxrFeature::Diagrams), kHooks, std::size(kHooks)};
