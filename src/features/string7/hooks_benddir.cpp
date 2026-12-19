// BD1-BD4: the four `cmp <string>,6; jae` guards in front of a perStringMode read (info +20h + string*4: 1 for
// strings 0-2, 0 for 3-5; it picks the bend direction). Stock treats string >= 6 as mode 2 (no offset / the other
// branch), so a string-6 bend went the wrong way (issue #14). String 6 now reads perStringMode[0], string 0's
// direction (it sits next to string 0). Every other string runs the replayed `cmp; jae` (strings 0-5 -> the stock
// body at resume, >= 8 -> the stock target). The string-6 path does what the stock body does with index 0 and joins
// the stock code after it. With eight strings string 7 (the eighth string) takes the same path: it sits next to
// string 6.
//
// Light mid-hooks (per gem on the note highway, integer only; LIGHT_CALLBACKS in tools/tests/emu_harness.py). The
// old stubs left the flags of their own `add [esp],n` at the join; no continuation reads them
// (tools/tests/test_midhook_cold.py, contract "free").
#include "features/nslot/nslot.h"
#include "model/instrument.h"
#include "platform/midhook.h"
#include <cstdint>

using RsxrMid::Dword;

extern "C" {
__declspec(dllexport) uintptr_t g_rsxr_resume_BD1 = 0, g_rsxr_target_BD1 = 0;
__declspec(dllexport) uintptr_t g_rsxr_resume_BD2 = 0, g_rsxr_target_BD2 = 0;
__declspec(dllexport) uintptr_t g_rsxr_resume_BD3 = 0, g_rsxr_target_BD3 = 0;
__declspec(dllexport) uintptr_t g_rsxr_resume_BD4 = 0, g_rsxr_target_BD4 = 0;
}

namespace {
constexpr uint32_t kString6 = 6;

// An added string: 6, or 7 (eight strings). Both read string 0's direction.
bool Added(uint32_t s) {
    return s == kString6 || s == kString6 + 1;
}

// The chord sustain builder 0x7A7770's frame (BD5).
constexpr uint32_t kChordMode0Count = 0x1BC;        // [ebp-1BCh]: u32 count of bent strings with perStringMode 0
constexpr uint32_t kChordGuitar = 0x1C0;            // [ebp-1C0h]: Rnd_Guitar*
constexpr uint32_t kChordFrets = 0x1C4;             // [ebp-1C4h]: the template's frets, T8 frets[] (site CT1)
constexpr uint32_t kMaskBend = 0x1000;              // ChordNotes mask: the string bends
constexpr uint8_t kFretUnused = 0xFF;               // template fret: the string is not in the chord
constexpr uint32_t kModeTreble = 0, kModeBass = 1;  // perStringMode values the vote counts

// String 0's perStringMode of an InstrumentInfo.
uint32_t Mode0(uint32_t info) {
    return Dword(info + rsxr::kInfoStringMode);
}
}  // namespace

// 0x79FE9B, CL = string, EAX = info. Body `movzx edx,cl; cmp dword [eax+edx*4+20h],0; jne target`; mode 0
// continues at resume + 0Ah (after the body's jne).
extern "C" __declspec(dllexport) void __cdecl Rsxr_Mid_BD1(RsxrMid::Context& c) {
    const uint32_t s = uint8_t(c.ecx);
    if (!Added(s)) {
        return;
    }

    c.edx = s;
    c.jump = Mode0(c.eax) == 0 ? uint32_t(g_rsxr_resume_BD1) + 0x0A : uint32_t(g_rsxr_target_BD1);
}

// 0x7A663B, CL = string, EAX = info. Body `movzx edx,cl; mov ecx,[eax+edx*4+20h]; jmp`, joins at resume + 0Eh.
extern "C" __declspec(dllexport) void __cdecl Rsxr_Mid_BD2(RsxrMid::Context& c) {
    const uint32_t s = uint8_t(c.ecx);
    if (!Added(s)) {
        return;
    }

    c.edx = s;
    c.ecx = Mode0(c.eax);
    c.jump = uint32_t(g_rsxr_resume_BD2) + 0x0E;
}

// 0x7A6D80, BL = string, EDI = session. Body `mov ecx,[edi+37Ch]; mov edx,[ecx+24h]; movzx eax,bl;
// mov edi,[edx+eax*4+20h]; jmp`, joins at resume + 17h.
extern "C" __declspec(dllexport) void __cdecl Rsxr_Mid_BD3(RsxrMid::Context& c) {
    const uint32_t s = uint8_t(c.ebx);
    if (!Added(s)) {
        return;
    }

    c.ecx = Dword(c.edi + rsxr::kSessionGuitar);
    c.edx = Dword(c.ecx + rsxr::kGuitarInfo);
    c.eax = s;
    c.edi = Mode0(c.edx);
    c.jump = uint32_t(g_rsxr_resume_BD3) + 0x17;
}

// 0x7A764D, BL = string, EAX = guitar. Body `mov edx,[eax+24h]; movzx ecx,bl; mov eax,[edx+ecx*4+20h];
// mov [ebp-18h],eax; jmp`, joins at resume + 20h.
extern "C" __declspec(dllexport) void __cdecl Rsxr_Mid_BD4(RsxrMid::Context& c) {
    const uint32_t s = uint8_t(c.ebx);
    if (!Added(s)) {
        return;
    }

    c.edx = Dword(c.eax + rsxr::kGuitarInfo);
    c.ecx = s;
    c.eax = Mode0(c.edx);
    *reinterpret_cast<uint32_t*>(c.ebp - 0x18) = c.eax;
    c.jump = uint32_t(g_rsxr_resume_BD4) + 0x20;
}

// 0x7A7842, after the vote loop, at `cmp [ebp-1BCh],edi` (replayed after the callback). ECX = ChordNotes (C8 record),
// EDI = mode-1 count. The extra slots run to the template's slot count (T8 +78h), so a six-string chord adds nothing.
extern "C" __declspec(dllexport) void __cdecl Rsxr_Mid_BD5(RsxrMid::Context& c) {
    const uint32_t frets = Dword(c.ebp - kChordFrets);
    uint32_t slots = RsxrMid::Byte(frets - rsxrns::kT8Frets + rsxrns::kT8Slots);

    if (slots > uint32_t(rsxrns::kSlots)) {
        slots = uint32_t(rsxrns::kSlots);
    }

    for (uint32_t s = kString6; s < slots; ++s) {
        if (RsxrMid::Byte(frets + s) == kFretUnused || !(Dword(c.ecx + rsxrns::kC8Mask + 4 * s) & kMaskBend)) {
            continue;
        }

        const uint32_t mode = Mode0(Dword(Dword(c.ebp - kChordGuitar) + rsxr::kGuitarInfo));

        if (mode == kModeTreble) {
            ++*reinterpret_cast<uint32_t*>(c.ebp - kChordMode0Count);
        } else if (mode == kModeBass) {
            ++c.edi;
        }
    }
}
