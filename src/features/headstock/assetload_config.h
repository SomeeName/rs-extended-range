#pragma once
#include "features/headstock/assetload.h"
#include <string>
#include <vector>

// The asset paths; the scalar settings and the build state live in rsxrhead::State (state.h).
namespace rsxrasset {
// One hand's model files, indexed by rsxrhead::kRight / kLeft.
struct HandFiles {
    // Startup initializes; a loader build owner writes, published by rsxrhead::HandState::sbState (interlocked).
    std::wstring fileMain;  // in-line model (7 or 8 pegs); "" = the edited-file rule only
    // Startup writes; loader threads then read without a lock. Second model (rsxr_alt5) for seven strings.
    std::wstring fileFewer;
};

struct ConfigState {
    // Startup writes before hooks are installed; loader threads then read without a lock.
    std::wstring dir;                      // model folder; the default is relative to the DLL's folder
    std::wstring suffix = kDefaultSuffix;  // edited-file rule: <dir>\<base><suffix>.nif
    HandFiles hands[2];                    // [kRight] the in-line model, [kLeft] the left-handed in-line model
    // Startup writes; loader builds then read without a lock.
    std::wstring sbDllDir;
    std::vector<std::wstring> sbProtected;  // explicit paths: dependency builds must never write them
    std::wstring rsmodsIni;                 // RSMods.ini when RSMods is the installed proxy, else ""
};

extern ConfigState g_config;

// Settles one hand's in-line model (rsxrhead::kRight / kLeft): fileMain stays when its file exists, else the 7-peg
// fileFewer takes its place, else fileMain is cleared. The hand's modelPegs follows. An empty fileMain (the key set to
// none) stays empty. Returns whether the hand has a model.
bool ResolveModel(int hand);
}  // namespace rsxrasset
