// TL1 sets the draw layer of a note tail on the extra strings (issue #614).
//
// Rnd_NoteTail_CreateMesh gives every tail the layer (string + 0x14) * 2 (0x5325C6-0x5325D4, CONFIRMED), so low E is
// 40 up to high e at 50. The noteway view 0x534B30 draws the highest layer first, so a lower layer is in front.
// Strings 6 and 7 got 52 and 54 and were drawn behind every stock string, so a bent 7th-string tail was hidden by the
// low E's. They sit outside the low E, so they continue the rule the other way with 38 and 36. CONFIRMED by a code
// scan that no other path uses layers 36-39.
//
// An extended bass puts its low B in slot 4, which got 48 and was drawn behind every bass string. With the bass slot
// layout on, the low B gets 38. The high C in slot 5 keeps the stock 50. HYPOTHESIS: nothing at 0x5325D1 tells a bass
// track's tail from a guitar track's, so a per-track choice would need another hook.
//
// Light mid-hook at `push edi` with the stock layer in CX. It replays `push edi; mov esi,eax; mov [eax+0x20],cx`.
#include "features/nslot/nslot.h"
#include "features/string7/string7.h"
#include "features/string7/taillayer.h"
#include "platform/midhook.h"
#include <windows.h>
#include <cstdint>

namespace {
constexpr uint32_t kTailString = 0x29;  // [EBX+0x29], u8 string of the tail
constexpr uint32_t kLowWord = 0xFFFFu;
}  // namespace

// 1 while this song's tails use the extended bass slot layout. Exported for the emulator tests.
extern "C" __declspec(dllexport) volatile uint32_t g_rsxr_tail_bass = 0;

void RsxrString7_SetBassTails(bool on) {
    InterlockedExchange(reinterpret_cast<volatile LONG*>(&g_rsxr_tail_bass), on ? 1 : 0);
}

// 0x5325D1, EBX = the tail's note info, CX = the stock layer about to be stored at [EAX+0x20].
extern "C" __declspec(dllexport) void __cdecl Rsxr_Mid_TL1(RsxrMid::Context& c) {
    const uint32_t s = RsxrMid::Byte(c.ebx + kTailString);
    const bool bass = g_rsxr_tail_bass != 0;

    if (rsxrtl::BelowLowE(s, bass) == 0 || s >= uint32_t(rsxrns::kSlots)) {
        return;
    }

    c.ecx = (c.ecx & ~kLowWord) | rsxrtl::TailLayer(s, bass);
}
