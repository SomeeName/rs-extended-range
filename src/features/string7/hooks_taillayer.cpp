// TL1: the draw layer of a note tail on the extra strings (issue #614).
//
// Rnd_NoteTail_CreateMesh gives every tail a layer property whose layer is (string + 14h) * 2 (0x5325C6-0x5325D4,
// CONFIRMED): low E 40, A 42 ... high e 50. The noteway view 0x534B30 draws the highest layer first, so a lower layer
// ends up in front (features/headstock/assetload.h, issue #23). The stock rule puts the low E's tail in front of the
// A's: the strings nearer the outside of the highway are in front. Strings 6 and 7 got 52 and 54 from the same
// formula and were drawn behind every stock string, so a bent 7th-string tail that curves down across the low E was
// hidden by the low E's tail. They sit outside the low E, so they continue the rule the other way: one step lower per
// string past the low E (string 6 = 38, string 7 = 36). CONFIRMED by a scan of the code: no other code path stores a
// constant layer in 30-60 or computes a per-string layer, so 36-39 are free.
//
// An extended bass puts its low B in slot 4 (model/slots.h), the guitar's B string slot, so the stock formula gave it
// 48, behind every bass string, although it sits outside the low E. With the bass slot layout on
// (RsxrString7_SetBassTails, the condition that gives slot 4 the low B's colours) the low B gets the 7th string's 38.
// The high C (slot 5) sits past the G on the thin side and keeps the stock 50. The layout is per song: with a guitar
// player in the song slot 4 is a B string, so every tail keeps the guitar rule, as the colours do. HYPOTHESIS: nothing
// at 0x5325D1 tells a bass track's tail from a guitar track's, so a per-track choice would need another hook.
//
// Light mid-hook (once per tail mesh, integer only; LIGHT_CALLBACKS in tools/tests/emu_harness.py). It runs at
// `push edi` with the stock layer in CX and replays `push edi; mov esi,eax; mov [eax+20h],cx`.
#include "features/nslot/nslot.h"
#include "features/string7/string7.h"
#include "features/string7/taillayer.h"
#include "platform/midhook.h"
#include <windows.h>
#include <cstdint>

namespace {
constexpr uint32_t kTailString = 0x29;  // [EBX+29h]: u8 string of the tail being built
constexpr uint32_t kLowWord = 0xFFFFu;  // CX inside ECX
}  // namespace

// 1 while this song's tails use the extended bass slot layout (RsxrString7_SetBassTails). Exported for the emulator
// tests.
extern "C" __declspec(dllexport) volatile uint32_t g_rsxr_tail_bass = 0;

void RsxrString7_SetBassTails(bool on) {
    InterlockedExchange(reinterpret_cast<volatile LONG*>(&g_rsxr_tail_bass), on ? 1 : 0);
}

// 0x5325D1, EBX = the tail's note info, CX = the stock layer about to be stored at [EAX+20h].
extern "C" __declspec(dllexport) void __cdecl Rsxr_Mid_TL1(RsxrMid::Context& c) {
    const uint32_t s = RsxrMid::Byte(c.ebx + kTailString);
    const bool bass = g_rsxr_tail_bass != 0;

    if (rsxrtl::BelowLowE(s, bass) == 0 || s >= uint32_t(rsxrns::kSlots)) {
        return;
    }

    c.ecx = (c.ecx & ~kLowWord) | rsxrtl::TailLayer(s, bass);
}
