// The native FretGrid hooks, written only with the native FretGrid. The FGR<va> rows are byte patches from
// sites.json that startup defers to the first FGHK call.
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
};
}  // namespace

extern const RsxrHookTable kRsxrFretgridHooks = {Rsxr_Group(RsxrFeature::Fretgrid), kHooks, std::size(kHooks)};
