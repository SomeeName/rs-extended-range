// Call-in entries that run callbacks with a preparation copy's registers in place of one stock instruction.
#include "features/pitch/pitch.h"
#include "features/publish/hooks.h"
#include "model/instrument.h"
#include "platform/midhook.h"

using RsxrMid::Byte;
using RsxrMid::Dword;
using RsxrMid::Ptr;

namespace {
// `sub eax,[table+ecx*4]` with its flags, over the native eight-entry table. ECX is not bounds-checked, as in stock.
void SubBase(RsxrMid::Context& c, const int32_t* table) {
    const uint32_t base = Dword(reinterpret_cast<uintptr_t>(table) + 4 * c.ecx);

    c.Compare32(c.eax, base);
    c.eax -= base;
}
}  // namespace

extern "C" {
// PUBCL 0x8751FC and 0x875205 read the base pitch of string ECX from the native eight-entry tables.
__declspec(dllexport) void __cdecl Rsxr_CallIn_PubBaseG(RsxrMid::Context& c) {
    SubBase(c, g_rsxr_pitch_gbase);
}

__declspec(dllexport) void __cdecl Rsxr_CallIn_PubBaseB(RsxrMid::Context& c) {
    SubBase(c, g_rsxr_pitch_bbase);
}

// PUBCL 0x87522C replaces `mov [ebp-3Ch],0`, then the copy jumps to 0x8753D2. EDI is the tracker, ESI the record.
// RsxrPublish_Classify picks the string and fret of the played MIDI [ebp-40h], and its result replaces [ebp-38h].
__declspec(dllexport) void __cdecl Rsxr_CallIn_PubClassify(RsxrMid::Context& c) {
    const uint32_t slot = c.ebp - 0x38;

    *Ptr<int>(slot) = RsxrPublish_Classify(Ptr(c.edi), Ptr(c.esi), int(Dword(c.ebp - 0x40)), int(Dword(slot)));
}

// PUBTO 0x4E58EE reads the tuning of the lowest sounding string instead of string 0, so the low-range pitch
// tolerance follows a 7th or 8th string. ESI is the matcher, EAX the openMidi8 tail.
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

extern "C" {
// PUBAC fills out8[6..7] with the T8 template's MIDI of strings 6 and 7, or -1. Full, per analysed chord.
__declspec(dllexport) void __cdecl Rsxr_CallIn_PubChordTail(RsxrMid::Context& c) {
    RsxrPublishPitch_ChordTail(Ptr<int32_t>(c.ebp - 0x94), Ptr<const uint8_t>(Dword(c.ebp - 0x44)),
                               Ptr<const uint8_t>(Dword(c.ebp - 0x3C)));
}

// PUBAN inverts the pitch for the tail tuning. ECX is the MIDI, EDX the string, ESI the tail or 0.
// Returns EAX = ECX = MIDI - base[string] - tail[string]. The result past string 7 is meaningless, as in stock. Light.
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
