// SB1-SB4: the four unchecked readers of the game's subharmonic table 0x119A398 (issue #640) read the mod's own table
// (subharm.h) instead. Each site is the pair `lea r,[i+i*2-42h]` / `lea r,[r*8+119A398h]` (11 bytes), which makes r
// the address of row i - 22 of the game's table; the hook sets r to row i of the mod's table, which is the same row
// for 22-93 and the note alone outside. Before RsxrSubharm_Prepare built the table, or for an index outside 0-127,
// the stock pair is replayed.
//
// Light mode (per detected note, integer only, LIGHT_CALLBACKS in tools/tests/emu_harness.py). `lea` sets no flags.
#include "features/nslot/subharm.h"
#include "platform/midhook.h"
#include <cstdint>

using RsxrMid::Context;

extern "C" {
__declspec(dllexport) uintptr_t g_rsxr_resume_SB1 = 0, g_rsxr_resume_SB2 = 0, g_rsxr_resume_SB3 = 0,
                                g_rsxr_resume_SB4 = 0;
}

namespace {
// Points `row` at the table row of `note` and skips the stock pair (continue at `resume`); false: replay it.
bool Repoint(Context& c, uint32_t note, uint32_t& row, uintptr_t resume) {
    using namespace rsxrsubharm;
    const uintptr_t base = g_rsxr_subharm_base;

    if (!base || note >= static_cast<uint32_t>(kRows)) {
        return false;
    }

    if (note - static_cast<uint32_t>(kStockFirst) >= static_cast<uint32_t>(kStockRows)) {
        ++g_rsxr_subharm_outside;
    }

    row = static_cast<uint32_t>(base + note * kRowBytes);
    c.jump = static_cast<uint32_t>(resume);

    return true;
}
}  // namespace

// SB1 - 0x4DFD72 (EAX = the note from [edi], EDX = its row).
extern "C" __declspec(dllexport) void __cdecl Rsxr_Mid_SB1(Context& c) {
    Repoint(c, c.eax, c.edx, g_rsxr_resume_SB1);
}

// SB2 - 0x4E05D2 (ESI = the note from [edi], EDX = its row).
extern "C" __declspec(dllexport) void __cdecl Rsxr_Mid_SB2(Context& c) {
    Repoint(c, c.esi, c.edx, g_rsxr_resume_SB2);
}

// SB3 - 0x4E6FF7 (ECX = the note, then its row).
extern "C" __declspec(dllexport) void __cdecl Rsxr_Mid_SB3(Context& c) {
    Repoint(c, c.ecx, c.ecx, g_rsxr_resume_SB3);
}

// SB4 - 0x4E7D11 in the matcher 0x4E7B30 (ECX = the note, then its row).
extern "C" __declspec(dllexport) void __cdecl Rsxr_Mid_SB4(Context& c) {
    Repoint(c, c.ecx, c.ecx, g_rsxr_resume_SB4);
}
