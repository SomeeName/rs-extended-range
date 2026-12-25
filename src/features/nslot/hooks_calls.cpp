// Call-site mid-hooks of the native N-slot chord code. The callback runs at the callee's entry with the game's return
// address at [esp] and the arguments above it. Both run per chord at play time, so they are light mode (integer
// only). Each callback serves several sites that differ only in the callee, which the entry binds.
#include "features/nslot/nslot.h"
#include "platform/midhook.h"
#include <cstdint>

using RsxrMid::Context;

extern "C" {
// The callees, bound by Rsxr_Startup.
__declspec(dllexport) uintptr_t g_rsxr_target_TM1 = 0, g_rsxr_target_TM2 = 0, g_rsxr_target_TM3 = 0;
__declspec(dllexport) uintptr_t g_rsxr_target_TM4 = 0, g_rsxr_target_TM5 = 0, g_rsxr_target_TM6 = 0;
__declspec(dllexport) uintptr_t g_rsxr_target_EV1 = 0, g_rsxr_target_EV2 = 0, g_rsxr_target_EV3 = 0;
__declspec(dllexport) uintptr_t g_rsxr_target_EV4 = 0, g_rsxr_target_EV5 = 0;

// TM1-TM6 replace the calls of SNG_ChordNotes_TestStringMask 0x5581C0 in the neck-target code (0x7A56F0, 0x7A5D50,
// 0x7A6A50). ECX = ChordNotes record (a C8 at play time, tested for NULL by the callers), AL = string,
// [esp+4] = mask flag, `ret 4`. The result is AL = string < 8 && C8 mask[8][string] & flag, as stock does over
// mask[6]. A string past the mask only clears AL. Otherwise EAX = 0/1 and EDX = the masked word, which stock
// clobbers too.
__declspec(dllexport) void __cdecl Rsxr_Mid_TM(Context& c) {
    uint32_t bits = 0;

    if (!rsxrns::StringMask8(reinterpret_cast<const uint8_t*>(c.ecx), c.eax & 0xFF, RsxrMid::Dword(c.esp + 4), &bits)) {
        RsxrMid::Return(c, c.eax & ~0xFFu, 4);
        return;
    }

    c.edx = bits;
    RsxrMid::Return(c, bits != 0 ? 1u : 0u, 4);
}

// EV1-EV5 move an eval's target array from eval+0x2C (six) to eval+0x284 (eight). They hook the calls of the chord
// matcher wrappers that pass eval+0x2C as the first stack argument (0x876A40 and 0x87762F to 0x4E6630, 0x877680 to
// 0x4E6680, 0x876A8A and 0x877730 to 0x4E6A70). The argument becomes the eval's int32[8] at 0x2C + 0x258.
__declspec(dllexport) void __cdecl Rsxr_Mid_EV(Context& c) {
    *reinterpret_cast<uint32_t*>(c.esp + 4) += rsxrns::kEvMidi8 - rsxrns::kEvMidi6;
}
}

static_assert(rsxrns::kEvMidi8 - rsxrns::kEvMidi6 == 0x258, "EV1-EV5: eval+2Ch -> eval+284h");
