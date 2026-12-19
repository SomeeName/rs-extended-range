#pragma once
#include "features/colours/colours.h"
#include <cstddef>
#include <cstdint>
#include <d3d9.h>
#include <vector>

// Texture level I/O of the ramp painter (stock ramps and RSMods ramps): read a ramp, paint its band lines in place
// with a read-back check, and describe it in one log line. Render thread only.
namespace rsxrswap {
// Reads every level of `t` into `out` (sized to the level count; 32-bit formats only, RsxrRamp_Plan). False: why.
bool ReadLevels(IDirect3DTexture9* t, std::vector<RsxrImage>& out, char* why, size_t whyLen);

// What a ramp is: its level 0 description, level count, levels (when readable), rows 7 / 15 and its RSMods kind.
struct Inspection {
    D3DSURFACE_DESC d{};
    unsigned levels = 0;
    bool read = false;  // lv holds every level
    std::vector<RsxrImage> lv;
    RsxrRowSpread row7{}, row15{};
    RsxrRampKind kind = RsxrRampKind::Other;
};

// Describes `t` and reads its levels when RsxrRamp_Plan accepts it. False (why): not paintable as it is.
bool Inspect(IDirect3DTexture9* t, Inspection& out, char* why, size_t whyLen);
// "fmt=21 pool=1 levels=9 256x128 usage=00000000; row 7: R 0-255 G .. B .. spread 0/0/0; row 15: ..." (the
// first-sight log line's middle part; rows only when read).
void Describe(const Inspection& in, char* out, size_t n);

struct PaintReport {
    unsigned customLevels = 0;  // levels 0..customLevels-1 hold the bands
    unsigned lines = 0;         // band lines written, all levels
};

// RsxrRamp_Build + RsxrRamp_Verify on `in.lv` with rgb (and the eighth string's colours), then the changed lines are
// written into `t` itself and every level is read back and compared with the build. A failed read-back writes the
// old lines back. False: why (the texture is as it was, or as close as the restore could get it, said in why).
bool PaintInPlace(IDirect3DTexture9* t, const Inspection& in, const uint32_t rgb[2], PaintReport& rep, char* why,
                  size_t whyLen);

// After a fault: unlock the level a read or write left locked (SEH-guarded).
void UnlockAfterFault();
// Tests: forget the locked level without touching it.
void ForgetLocked();
}  // namespace rsxrswap
