#pragma once
#include "features/colours/colours.h"
#include "platform/freeze.h"
#include <windows.h>

// The color feature's state. The switches and palette that other code reads by name stay exports, because the
// emulator tests and the stubs bind them by symbol.
namespace rsxrcolour {
// A raw dword store into the manager. UV floats and indices are copied as bits.
inline void PutBits(uint8_t* mgr, uint32_t off, uint32_t bits) {
    *reinterpret_cast<uint32_t*>(mgr + off) = bits;
}

struct State {
    // Startup writes plain storage under the freeze and logs it only after every thread resumes.
    const char* patchReason = "none";
    const char* patchRange = "none";
    RsxrFrozenRefusal patchRefusal{};
    SRWLOCK paletteLock = SRWLOCK_INIT;
    uint32_t pendingPalette[2] = {kRsxrDefaultColour, kRsxrDefaultColour};
    bool palettePending = false;
    // Only the extra RGB values are owned here. Stock source-list pointers are never copied, replaced or freed.
    // Static storage survives teardown, rebuild and mode switches.
    float rgb[2][kStates][2][3] = {};
    uint32_t fallback7[2] = {kRsxrDefaultColour, kRsxrDefaultColour};  // CMFALL: string 6's color per mode
    // In an extended-bass song slot 4 shows string 6's colors and slot 5 shows the stock slot 4. We keep the stock
    // entries the swap replaced and the values it wrote. The next Publish restores an entry only while it still holds
    // the swap's value, because the game's build may rewrite slots 0 to 5 in between.
    volatile LONG bassLowB = 0;
    // [color] bass_high_c_b
    volatile LONG highCFromB = 1;
    bool bassSwapped = false;
    uint8_t* swappedMgr = nullptr;  // the manager whose slot 4 is swapped
    // [0] is slot 4, the low B, and [1] is slot 5, the high C.
    float* savedPtr[2][2][kStates] = {};
    uint32_t savedUV[2][2][kStates] = {};
    float* swappedPtr[2][2][kStates] = {};
    uint32_t swappedUV[2][2][kStates] = {};
    // The eighth string's color per mode as 0xRRGGBB.
    volatile uint32_t rgb8[2] = {kRsxrDefaultColour7, kRsxrDefaultColour7};

    // Publication, see hooks_publish.cpp.
    void* volatile built = nullptr;
    volatile LONG dirty = 0;
    volatile DWORD cmTid = 0;  // manager thread from CMINIT or CMBUILD, 0 for none yet
    LONG loggedFault = 0, loggedForeign = 0;
    unsigned publishFailures = 0;  // manager thread: quarantine after three consecutive faults, until CMBUILD
    void* volatile loggedInit = nullptr;
    void* volatile loggedBuild = nullptr;

    // What rsxrrsmods::Init found.
    rsxrrsmods::Installed rsmods;

    // The corrected glow colours Rsxr_GlowFixPtr hands out (render thread).
    float glow[2][6][3] = {};

    // The ramp candidate table (rampstate.cpp).
    RsxrCand cands[kRsxrMaxCands] = {};
    volatile LONG candCount = 0;
    SRWLOCK addLock = SRWLOCK_INIT;  // serializes the table's writers
    volatile LONG paints = 0, paintFails = 0, faults = 0;
};

extern State g_colour;
void ApplyPendingPalette();  // manager thread, or startup before CMINIT establishes it; releases lock before game reads
}  // namespace rsxrcolour
