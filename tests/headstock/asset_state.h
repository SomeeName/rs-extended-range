#pragma once
#include "features/headstock/assetload_config.h"
#include "features/headstock/state.h"
#include "testutil.h"
#include <cstdint>

namespace rsxrtest {
// Puts back what RsxrAsset_Configure and the self-builds change, for the tests after this one.
class AssetState {
    static rsxrhead::HandState& Hand(int hand) { return rsxrhead::g_head.hands[hand]; }

    Restore<uintptr_t> on_{g_rsxr_asset_on};
    Restore<rsxrasset::ConfigState> config_{rsxrasset::g_config};
    Restore<rsxrhead::HandState> right_{Hand(rsxrhead::kRight)}, left_{Hand(rsxrhead::kLeft)};
    Restore<bool> bass_{rsxrhead::g_head.sbBass};
    Restore<float> wood_{rsxrhead::g_head.wood};
    Restore<volatile long> shared_{rsxrhead::g_head.sbShared};
};
}  // namespace rsxrtest
