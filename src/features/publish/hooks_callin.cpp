// The calls written into the publication preparation copies (tools/gen_publish.py, publish_specs.generated.h): call-in
// entries (RsxrMid::CallIn, docs/ARCHITECTURE.md section 14 "Call-in entries") that run these callbacks with the copy's
// registers (EBP = the copy's game frame) in place of one stock instruction. They replaced the naked
// Rsxr_Call_PubBaseG, _PubBaseB, _PubClassify (frozen at 304b9d3,
// tools/tests/test_midhook_callin2.py). Light: integer only; the classification (once per analysed note, a C helper)
// full.
#include "features/pitch/pitch.h"
#include "features/publish/hooks.h"
#include "model/instrument.h"
#include "platform/midhook.h"

using RsxrMid::Byte;
using RsxrMid::Dword;
using RsxrMid::Ptr;

namespace {
// `sub eax,[table+ecx*4]` with its flags (the stock instruction's, over the native eight-entry table). ECX is not
// bounds-checked, as stock and the old helper (raw read).
void SubBase(RsxrMid::Context& c, const int32_t* table) {
    const uint32_t base = Dword(reinterpret_cast<uintptr_t>(table) + 4 * c.ecx);

    c.Compare32(c.eax, base);
    c.eax -= base;
}
}  // namespace

extern "C" {
// PUBCL 0x8751FC / 0x875205 `sub eax,[ecx*4+12E8050h]` / `[ecx*4+12E8068h]`: the base pitch of string ECX from the
// eight-entry guitar / bass tables of the native pitch.
__declspec(dllexport) void __cdecl Rsxr_CallIn_PubBaseG(RsxrMid::Context& c) {
    SubBase(c, g_rsxr_pitch_gbase);
}

__declspec(dllexport) void __cdecl Rsxr_CallIn_PubBaseB(RsxrMid::Context& c) {
    SubBase(c, g_rsxr_pitch_bbase);
}

// PUBCL 0x87522C (in place of `mov [ebp-3Ch],0`; the copy then jumps to 0x8753D2): EDI = tracker, ESI = record;
// RsxrPublish_Classify picks the string / fret of the played MIDI [ebp-40h] over the published count, its result
// replaces [ebp-38h]. Registers kept; flags kept (the old helper left the C helper's, dead at the copy's jump).
__declspec(dllexport) void __cdecl Rsxr_CallIn_PubClassify(RsxrMid::Context& c) {
    const uint32_t slot = c.ebp - 0x38;

    *Ptr<int>(slot) = RsxrPublish_Classify(Ptr(c.edi), Ptr(c.esi), int(Dword(c.ebp - 0x40)), int(Dword(slot)));
}

// PUBTO 0x4E58EE `movsx ecx,word [esi+44h]; movsx eax,word [eax]` (ESI = matcher, EAX = the detector's openMidi8
// tail, PUBTO's edit at +07h): the tuning and open MIDI of the lowest sounding string over the detector's count,
// not of string 0. The extra pitch tolerance near the bottom of the range then follows a 7th or 8th string. The copy
// runs only where both tails are valid (Tails in hooks.cpp). Flags kept (movsx sets none).
__declspec(dllexport) void __cdecl Rsxr_CallIn_PUBTOLow(RsxrMid::Context& c) {
    const auto* open8 = reinterpret_cast<const int16_t*>(static_cast<uintptr_t>(c.eax));
    const uint8_t* det = Ptr(c.eax - rsxrp::kDetOpen8);
    const auto* tuning8 = reinterpret_cast<const int16_t*>(static_cast<uintptr_t>(c.esi + rsxrp::kMatTuning8));
    const size_t s = rsxrp::LowestSlot(open8, Dword(reinterpret_cast<uintptr_t>(det) + rsxrp::kDetCount));

    c.ecx = static_cast<uint32_t>(static_cast<int32_t>(tuning8[s]));
    c.eax = static_cast<uint32_t>(static_cast<int32_t>(open8[s]));
}
}

RsxrMid::CallIn g_rsxr_callin_PubBaseG{&Rsxr_CallIn_PubBaseG, RsxrMid::Mode::Light};
RsxrMid::CallIn g_rsxr_callin_PubBaseB{&Rsxr_CallIn_PubBaseB, RsxrMid::Mode::Light};
RsxrMid::CallIn g_rsxr_callin_PubClassify{&Rsxr_CallIn_PubClassify, RsxrMid::Mode::Full};
RsxrMid::CallIn g_rsxr_callin_PUBTOLow{&Rsxr_CallIn_PUBTOLow, RsxrMid::Mode::Light};

// ---- the native pitch readers' copies (tools/gen_publish_pitch.py, publish_pitch.generated.h; hooks_pitch.cpp)

extern "C" {
// PUBAC: RsxrPublishPitch_ChordTail(out8 = EBP-94h, template = [EBP-44h], tracker = [EBP-3Ch]) fills out8[6..7] with
// the T8 template's MIDI of strings 6/7 (-1 when the template has none or the detector's count is below the string).
// Registers and flags kept (the old helper's popad kept the registers, the C helper left its flags; the copy's next
// instruction is a `mov`, and the old flags were already the C helper's). Full: per analysed chord, a C helper.
__declspec(dllexport) void __cdecl Rsxr_CallIn_PubChordTail(RsxrMid::Context& c) {
    RsxrPublishPitch_ChordTail(Ptr<int32_t>(c.ebp - 0x94), Ptr<const uint8_t>(Dword(c.ebp - 0x44)),
                               Ptr<const uint8_t>(Dword(c.ebp - 0x3C)));
}

// PUBAN, after its real-detector allocation guard: the inverse pitch (MIDI -> fret) for the tail tuning. ECX = played
// MIDI, EDX = string, ESI = the tail tuning (or 0), [esp+4] = instrument (the caller pops it) -> EAX = ECX = MIDI -
// base[string] (-1 past string 7) - tail[string]. The inverse counterpart of I1, whose stock side-store key stays
// detector+1340h. Flags: the old helper's last `sub` / `test`, rewritten by the caller's `add esp,4` (dead). Light.
__declspec(dllexport) void __cdecl Rsxr_CallIn_ReverseTail(RsxrMid::Context& c) {
    const uint32_t s = c.edx;
    uint32_t fret = c.ecx - (s < rsxr::kStringCapacity ? uint32_t(g_rsxr_pitch_gbase[s]) : 0xFFFFFFFFu);

    if (c.esi) {
        fret -= uint32_t(int32_t(*Ptr<const int16_t>(c.esi + s * 2)));
    }

    c.eax = c.ecx = fret;
}
}

RsxrMid::CallIn g_rsxr_callin_PubChordTail{&Rsxr_CallIn_PubChordTail, RsxrMid::Mode::Full};
RsxrMid::CallIn g_rsxr_callin_ReverseTail{&Rsxr_CallIn_ReverseTail, RsxrMid::Mode::Light};
