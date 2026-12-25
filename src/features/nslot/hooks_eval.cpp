// Mid-hooks of the N-slot chord detection that read or fill the tracker's Play_NoteEval. Light mode, except PL1
// (calls the float pluck copy) and BT1 (its memcpy uses SSE), which are full. tools/tests/test_midhook_nslot.py checks
// them against the old naked stubs.
#include "features/nslot/nslot.h"
#include "features/nslot/tracker.h"
#include "features/string7/string7.h"
#include "model/instrument.h"
#include "platform/midhook.h"
#include <cstdint>

using RsxrMid::Context;
using RsxrMid::Dword;

extern "C" {
__declspec(dllexport) uintptr_t g_rsxr_resume_WC2 = 0, g_rsxr_resume_CS1 = 0;
__declspec(dllexport) uintptr_t g_rsxr_resume_PL1 = 0, g_rsxr_resume_CC3 = 0, g_rsxr_resume_CH3 = 0;
}

namespace {
constexpr uint32_t kNoSlot = 0xFFFFFFFF;             // no eval slot
constexpr uint32_t kTrackerEvals = 8;                // tracker +8 = evals[0]
constexpr uint32_t kPl1Edi = rsxrns::kTplFrets + 6;  // PL1: EDI = record + 0x0A, past the stock frets[5]

void Store32(uint32_t address, uint32_t value) {
    *reinterpret_cast<volatile uint32_t*>(address) = value;
}

void Store16(uint32_t address, uint16_t value) {
    *reinterpret_cast<volatile uint16_t*>(address) = value;
}
}  // namespace

// WC2 0x87632F in the whole-chord update 0x8762D0, EDI = eval, frame grown by 0x20 in WC1. The matcher calls get the
// eval's midi[8] (+0x284) copied to EBP-0x44 instead of the stock six targets at EBP-0x20. Does `lea esi,[...];
// mov eax,ebx` with ESI = the new array and continues at the BassAdj call 0x87633A.
extern "C" __declspec(dllexport) void __cdecl Rsxr_Mid_WC2(Context& c) {
    const uint32_t targets = c.ebp - 0x44;

    for (uint32_t i = 0; i < rsxrns::kSlots; ++i) {
        Store32(targets + 4 * i, Dword(c.edi + rsxrns::kEvMidi8 + 4 * i));
    }

    c.esi = targets;
    c.eax = c.ebx;
    c.jump = static_cast<uint32_t>(g_rsxr_resume_WC2);
}

// CS1 0x87443D in Play_Eval_ClearState 0x874350, EAX = eval, ECX = 0, EDX = -1. After the replayed `mov
// [eax+0xC1C],cx` the tails get the stock clear's registers, and strings 6/7 get no child evals (+0xC1E = 0xFFFF).
extern "C" __declspec(dllexport) void __cdecl Rsxr_Mid_CS1(Context& c) {
    using namespace rsxrns;
    const uint32_t eval = c.eax;

    Store16(eval + kEvChild67, 0xFFFF);
    Store32(eval + kEvMidi67, c.edx);
    Store32(eval + kEvMidi67 + 4, c.edx);
    Store32(eval + kEvMask67, c.ecx);
    Store32(eval + kEvMask67 + 4, c.ecx);
    Store32(eval + kEvFret67, c.edx);   // frets, fingers
    Store32(eval + kEvSlide67, c.edx);  // slideTo, slideUnpitchTo
    Store32(eval + kEvVib67, c.ecx);
    Store32(eval + kEvVib67 + 4, c.ecx);
}

// CC3 0x87488E in 0x8747F0, EDX = C8, ECX = string. `test dword [edx+ecx*4],0x1000` reads C8 mask[8] (+0x948)
// instead. The following `seta` reads the flags.
extern "C" __declspec(dllexport) void __cdecl Rsxr_Mid_CC3(Context& c) {
    c.Test(Dword(c.edx + c.ecx * 4 + rsxrns::kC8Mask), 0x1000, 32);
    c.jump = static_cast<uint32_t>(g_rsxr_resume_CC3);
}

// CH3 0x874D9C in Play_Tracker_AddNoteOrChord 0x874AB0 stores a child eval slot (EAX) for chord string [EBP-0xE0C].
// Strings 0-5 run the replay. Strings 6/7 store into the byte at parent eval +0xC1E + (string - 6), skipped when the
// parent got no slot, where stock would write in front of the pool. Flags as from `cmp [ebp-0xE00],-1`.
extern "C" __declspec(dllexport) void __cdecl Rsxr_Mid_CH3(Context& c) {
    const uint32_t string = Dword(c.ebp - 0xE0C);
    const uint32_t parent = Dword(c.ebp - 0xE00);

    if (string < 6) {
        return;
    }

    c.Compare32(parent, kNoSlot);
    c.jump = static_cast<uint32_t>(g_rsxr_resume_CH3);
    if (parent == kNoSlot || string >= uint32_t(rsxrns::kSlots)) {
        return;  // fail closed
    }

    c.edx = c.ebx + c.edx * 4 + kTrackerEvals + rsxrns::kEvChild67 - 6;  // the byte of strings 6/7
    *reinterpret_cast<volatile uint8_t*>(c.edx + string) = static_cast<uint8_t>(c.eax);
}

// PL1 0x7E2EFE in the chord pluck 0x7E2DE0, after its six-string loop, EDI = T8 + 0x0A, [EBP+8] = session. String 6
// (frets[6] = [EDI+0x44]) is plucked like a single note through Rsxr_String7Pluck, string 7 through
// Rsxr_String7PluckString. Stock rejects strings 6/7. No register changes, so the replayed `mov al,[ebp-0x10]; cmp
// al,0xFF` keeps EAX's upper bytes.
extern "C" __declspec(dllexport) void __cdecl Rsxr_Mid_PL1(Context& c) {
    const RsxrMid::GameFcw fcw(c);  // game code runs below with the game's x87 control word

    const uint8_t fret6 = *reinterpret_cast<const uint8_t*>(c.edi + rsxrns::kT8Frets + 6 - kPl1Edi);
    const uint8_t fret7 = *reinterpret_cast<const uint8_t*>(c.edi + rsxrns::kT8Frets + 7 - kPl1Edi);

    if (fret6 == 0xFF && fret7 == 0xFF) {
        return;
    }

    void* strings =
        reinterpret_cast<void*>(Dword(Dword(Dword(c.ebp + 8) + rsxr::kSessionGuitar) + rsxr::kGuitarStrings));

    if (fret6 != 0xFF) {
        Rsxr_String7Pluck(strings, fret6, fret6 ? fret6 : 1);
    }
    if (fret7 != 0xFF) {
        Rsxr_String7PluckString(strings, 7, fret7, fret7 ? fret7 : 1);
    }
}

// BT1 at the epilogue 0x874340 of Play_Eval_Build 0x874180, EBX = EAX = eval, [EBP+0x14] = template, [EBP+0x18] =
// ChordNotes, either may be NULL. Calls RsxrNs_OnEvalBuilt, then the epilogue with `ret 0x14` replays. Full mode,
// because memcpy uses SSE.
extern "C" __declspec(dllexport) void __cdecl Rsxr_Mid_BT1(RsxrMid::Context& c) {
    RsxrNs_OnEvalBuilt(RsxrMid::Ptr(c.ebx), RsxrMid::Ptr<const uint8_t>(RsxrMid::Dword(c.ebp + 0x14)),
                       RsxrMid::Ptr<const uint8_t>(RsxrMid::Dword(c.ebp + 0x18)));
}

// AG1-AG3 hook the entries of the three unrolled child queries 0x875780 (an empty child fails the chord), 0x875A10 and
// 0x875C90 (empty skipped), ESI = parent eval, EDI = tracker. The callback answers for the whole function over eight
// strings and returns to the caller with AL = result, other registers as on entry. Light mode.
namespace {
void Aggregate(RsxrMid::Context& c, int field, int zeroOnEmpty, uint32_t stringPtr) {
    const uint8_t r = RsxrNs_Aggregate(RsxrMid::Ptr<const uint8_t>(c.esi), RsxrMid::Ptr<const uint8_t>(c.edi), field,
                                       zeroOnEmpty, RsxrMid::Ptr<const uint8_t>(stringPtr));

    c.eax = (c.eax & ~0xFFu) | r;
    RsxrMid::Ret(c);
}
}  // namespace

extern "C" __declspec(dllexport) void __cdecl Rsxr_Mid_AG1(RsxrMid::Context& c) {
    Aggregate(c, 0x56, 1, 0);
}

extern "C" __declspec(dllexport) void __cdecl Rsxr_Mid_AG2(RsxrMid::Context& c) {
    Aggregate(c, 0x54, 0, c.edx);
}

extern "C" __declspec(dllexport) void __cdecl Rsxr_Mid_AG3(RsxrMid::Context& c) {
    Aggregate(c, 0x55, 0, c.edx);
}
