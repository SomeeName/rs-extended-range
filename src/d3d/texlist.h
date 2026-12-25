#pragma once
#include "features/colours/colours.h"
#include "platform/build.h"
#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

// Gamebryo's global NiTexture list. The base constructor links every engine texture into it under
// EnterCriticalSection(X_TCS), with the head at X_THEAD. The addresses are those of the September 2022 build, RsxrVA
// maps them for Learn & Play. test_snapshot_texlist.py pins these.
namespace rsxrtex {                        // CONFIRMED in the snapshot
constexpr RsxrVA kVtSource54{0x011EA2A0};  // Gfx_SourceTexture_CreateFromFile objects
constexpr RsxrVA kVtSource50{0x011E8C58};  // FUN_009eac60 / NIF source textures
constexpr RsxrVA kVtRendData{0x0121A688};  // renderer data of a source texture
constexpr uint32_t kNext = 0x34, kRendData = 0x2C, kFile = 0x3C, kPlatFile = 0x40;
constexpr uint32_t kRdOwner = 0x10, kRdW = 0x14, kRdH = 0x18, kRdFmt = 0x28, kRdD3d = 0x64;
constexpr unsigned kMaxNodes = 8192;
}  // namespace rsxrtex

// Memory access for the walk; returns false instead of faulting (the DLL's reader is SEH-guarded).
struct RsxrMemReader {
    virtual bool Read(uintptr_t a, void* out, size_t n) const = 0;
};

struct RsxrTexFound {
    uintptr_t obj, rd, d3d;
    RsxrFamily family;
    uint32_t fmt;
    char path[120];
};

struct RsxrTexWalk {
    unsigned nodes = 0, sources = 0, nameMatches = 0;
    bool cycleOrCap = false, readFault = false;
    std::vector<RsxrTexFound> found;
    std::vector<std::string> rejects;  // for name matches that fail a check
    uintptr_t anyD3d = 0;              // first valid d3d texture of any name
    std::vector<uint32_t> seen;        // cycle detection scratch table
};

// note_gradient_map.dds is Note, gradient_map_additive.dds is Additive. Compares the base name, ASCII
// case-insensitive.
bool RsxrTex_FamilyOf(const char* filename, RsxrFamily* f);
const char* RsxrTex_FamilyName(RsxrFamily f);
// Walks from *head. The caller holds the game's list lock (X_TCS). d3d9Lo/Hi is d3d9.dll's image for the vtable check.
// Only nodes with a source-texture vtable are examined. A name match goes into `found` only if its renderer data has
// vtable kVtRendData and owner == obj, is 256x128, and has a d3d texture with its vtable in d3d9. Otherwise it gets one
// reject line. readFault or cycleOrCap stop the walk, and what was found before stays valid.
RsxrTexWalk RsxrTex_Walk(const RsxrMemReader& mem, uintptr_t headAddr, uintptr_t d3d9Lo, uintptr_t d3d9Hi);
// Allocates the walk's storage so RsxrTex_WalkInto doesn't allocate under the game's list lock, except one string per
// reject line and more than 64 ramp matches.
void RsxrTex_Prepare(RsxrTexWalk* w);
// RsxrTex_Walk into existing storage, cleared first.
void RsxrTex_WalkInto(const RsxrMemReader& mem, uintptr_t headAddr, uintptr_t d3d9Lo, uintptr_t d3d9Hi, RsxrTexWalk* w);
// Render thread, under the list lock, before taking a reference. True if `obj` is still a ramp texture of family `fam`
// that passes the walk's checks and holds `d3d` at +0x64. Catches an address reused after the engine freed it.
bool RsxrTex_Revalidate(const RsxrMemReader& mem, uintptr_t obj, uintptr_t d3d, RsxrFamily fam, uintptr_t d3d9Lo,
                        uintptr_t d3d9Hi);
