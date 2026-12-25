#pragma once
#include "features/headstock/assetload.h"
#include <string>
#include <vector>

// The asset paths. Scalar settings and build state are in rsxrhead::State.
namespace rsxrasset {
struct HandFiles {
    // Startup sets it, a loader build owner writes it and publishes through HandState::sbState.
    std::wstring fileMain;  // 7 or 8 pegs, "" for the edited-file rule only
    // Startup writes, loader threads read without a lock. The second model for seven strings.
    std::wstring fileFewer;
};

struct ConfigState {
    // Startup writes these before hooks, loader threads read them without a lock.
    std::wstring dir;                      // the default is relative to the DLL's folder
    std::wstring suffix = kDefaultSuffix;  // edited-file rule: <dir>\<base><suffix>.nif
    HandFiles hands[2];                    // [kRight] in-line model, [kLeft] its left-handed twin
    std::wstring sbDllDir;
    std::vector<std::wstring> sbProtected;  // explicit paths that dependency builds must never write
    std::wstring rsmodsIni;                 // RSMods.ini when RSMods is the installed proxy, else ""
};

extern ConfigState g_config;

// Settles one hand's in-line model. fileMain stays when its file exists, else the 7-peg file takes its place, else it
// is cleared. An empty fileMain stays empty. Returns whether the hand has a model.
bool ResolveModel(int hand);
// Loader threads. The models for the loaded nif `res` when it is a bass frame, built first when needed. A bass frame is
// loaded once and cached before any song sets the string count, so it gets both. Returns the rsxr_alt file, the
// 6-string model when there is one, and sets `fewer` to the rsxr_alt5 file. "" for none.
std::wstring BassModels(const char* name, void* res, std::wstring& fewer);
}  // namespace rsxrasset
