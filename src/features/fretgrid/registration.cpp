// The native FretGrid's hooks (group Fretgrid): looked up by src/registry.cpp (Rsxr_FindHook). Every row carries
// kRsxrFgNative: written only with the native FretGrid (Rsxr_ShouldPatch). The FGR<va> rows are in-place byte patches
// (null stub; the bytes come from sites.json) that startup defers to the first FGHK call on the game thread; FGCT /
// FGHK / FGRB are mid-hooks (hooks.cpp, hooks_build.cpp; FGRB is not written with the native publication ports).
#include "features/fretgrid/fretgrid.h"
#include "model/gates.h"
#include "model/groups.h"
#include <iterator>

namespace {
const RsxrHook kHooks[] = {
#define RSXR_FGR(id) Rsxr_Site(#id).Gate(kRsxrGateFretgrid).Gate(kRsxrGateFgDeferred)
#include "features/fretgrid/sites.generated.inc"
#undef RSXR_FGR
    Rsxr_Mid("FGCT", &Rsxr_Mid_FGCT).Gate(kRsxrGateFretgrid),
    Rsxr_Mid("FGHK", &Rsxr_Mid_FGHK).Gate(kRsxrGateFretgrid),
    Rsxr_Mid("FGRB", &Rsxr_Mid_FGRB).Gate(kRsxrGateNoPublish).Gate(kRsxrGateFretgrid).Gate(kRsxrGateFgDeferred),
};
}  // namespace

extern const RsxrHookTable kRsxrFretgridHooks = {Rsxr_Group(RsxrFeature::Fretgrid), kHooks, std::size(kHooks)};
