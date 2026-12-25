#pragma once
#include "features/colours/colours.h"
#include <cstddef>
#include <cstdint>
#include <d3d9.h>
#include <vector>

// Texture level I/O of the ramp painter. Reads a ramp, paints its band lines in place with a read-back check, and
// describes it in one log line. Render thread only.
namespace rsxrswap {
// Reads every level of `t` into `out`, 32-bit formats only.
bool ReadLevels(IDirect3DTexture9* t, std::vector<RsxrImage>& out, char* why, size_t whyLen);

// A ramp's level 0 description, level count, levels, rows 7 / 15 and RSMods kind.
struct Inspection {
    D3DSURFACE_DESC d{};
    unsigned levels = 0;
    bool read = false;  // lv holds every level
    std::vector<RsxrImage> lv;
    RsxrRowSpread row7{}, row15{};
    RsxrRampKind kind = RsxrRampKind::Other;
};

// Describes `t` and reads its levels when RsxrRamp_Plan accepts it. False with why when it isn't paintable.
bool Inspect(IDirect3DTexture9* t, Inspection& out, char* why, size_t whyLen);
// The middle of the first-sight log line, "fmt=21 pool=1 levels=9 256x128 usage=00000000; row 7: ...".
void Describe(const Inspection& in, char* out, size_t n);

struct PaintReport {
    unsigned customLevels = 0;  // levels below this hold the bands
    unsigned lines = 0;         // band lines written on all levels
};

// Builds and verifies the bands on `in.lv`, writes the changed lines into `t` and reads every level back. A failed
// read-back writes the old lines back. False with why, saying how far the restore got.
bool PaintInPlace(IDirect3DTexture9* t, const Inspection& in, const uint32_t rgb[2], PaintReport& rep, char* why,
                  size_t whyLen);

// After a fault, unlocks the level a read or write left locked.
void UnlockAfterFault();
// Tests. Forgets the locked level without touching it.
void ForgetLocked();
}  // namespace rsxrswap
