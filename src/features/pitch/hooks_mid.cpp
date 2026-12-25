// Mid-hooks of the pitch feature. PM0, PR0 and PM1 set up the tails when a matcher is created, a detector is reset
// and a matcher gets a tuning. PT1 and S3 cover the two exits of Play_Detector_SetTuning, and I1 the inverse pitch
// of guitar string 6 and bass strings 4 and 5. Callbacks must not throw.
#include "features/bass/bass.h"
#include "features/pitch/pitch.h"
#include "model/instrument.h"
#include "platform/midhook.h"

extern "C" __declspec(dllexport) uintptr_t g_rsxr_resume_PM0 = 0;

// PM0 hooks 0x4EADDD `mov dword [eax+0x40],-1` in Play_DetectInput_Init. EAX = new matcher, ST0 = the fldz stored
// next. We do the store ourselves so RsxrPitch_MatNew sees the finished stock fields, and skip the replay.
extern "C" __declspec(dllexport) void __cdecl Rsxr_Mid_PM0(RsxrMid::Context& c) {
    *reinterpret_cast<uint32_t*>(c.eax + 0x40) = 0xFFFFFFFFu;
    RsxrPitch_MatNew(reinterpret_cast<uint8_t*>(c.eax));
    c.jump = uint32_t(g_rsxr_resume_PM0);
}

// PR0 hooks 0x4DC07B `mov eax,[ebx+0x11F0]` in Play_Detector_Reset 0x4DBF20, after the open-note writers.
// EBX = detector. The replay runs afterwards.
extern "C" __declspec(dllexport) void __cdecl Rsxr_Mid_PR0(RsxrMid::Context& c) {
    RsxrPitch_DetReset(reinterpret_cast<uint8_t*>(c.ebx));
    RsxrPitch_BassDetector(reinterpret_cast<uint8_t*>(c.ebx));
    RsxrPitch_DetFloor(reinterpret_cast<uint8_t*>(c.ebx), 1);
}

// PM1 hooks 0x4E85E5 in Play_Matcher_SetTuning 0x4E85A0, after the six-entry copy loop. ESI = matcher,
// EDX = vector, EBX still pushed. Then `mov eax,[esi+4]; pop ebx; test eax,eax` is replayed for the following je.
extern "C" __declspec(dllexport) void __cdecl Rsxr_Mid_PM1(RsxrMid::Context& c) {
    RsxrPitch_MatTuned(reinterpret_cast<uint8_t*>(c.esi), reinterpret_cast<const RsxrInt16Vec*>(c.edx));
}

// The two exits of Play_Detector_SetTuning 0x4E2590 are `mov [eax+0x1356],<reg16>; ret`. EAX = detector,
// ESI = the tuning vector it just copied. They're jmp_atomic8 sites, so the callback does the store, calls the helper
// and returns for the function.
namespace {
// The displaced store of the last tuning entry.
void StoreLastEntry(const RsxrMid::Context& c, uint32_t entry) {
    *reinterpret_cast<uint16_t*>(c.eax + 0x1356) = uint16_t(entry);
}

const RsxrInt16Vec* Tuning(const RsxrMid::Context& c) {
    return reinterpret_cast<const RsxrInt16Vec*>(c.esi);
}
}  // namespace

// PT1 0x4E26BA is the bass exit and S3 0x4E263B the guitar exit. SetTuning takes the bass exit exactly when the
// detector's instrument (+0x11EC) is 2, so we pick the register by that field. Rsxr_OnDetectorTuned fills the tail
// and lowers the lowest open note for a 7-entry guitar tuning.
extern "C" __declspec(dllexport) void __cdecl Rsxr_Mid_DetTuned(RsxrMid::Context& c) {
    auto* det = reinterpret_cast<uint8_t*>(c.eax);

    StoreLastEntry(c, rsxr::IsBassKind(*reinterpret_cast<const int*>(det + rsxr::kDetInstrument)) ? c.edx : c.ecx);
    Rsxr_OnDetectorTuned(det, Tuning(c));
    RsxrPitch_BassDetector(det);
    RsxrPitch_DetFloor(det, 0);
    RsxrMid::Ret(c);
}

// ---- the song's 7-string mode ----
extern "C" __declspec(dllexport) uintptr_t g_rsxr_resume_I1 = 0;

// I1 hooks 0x874056 in Play_MidiToFret, which maps a played note back to a fret for the mistake feedback. It replays
// `sub eax,2; jz bass` with EAX = instrument, ECX = MIDI, EDX = string, ESI = detector tuning. The stock code reads
// past the six entries for string 6. For string 6 of an active 7-string song we return fret = MIDI - (35 + t6) in
// ECX and EAX and resume at the stock `pop ebp; ret`. Without an active song EAX = kNotActive and the stock code runs.
namespace {
// I1 on an extended bass. Strings 4 and 5 would read past the stock four-entry bass table and give a wrong fret.
// We return fret = MIDI - (base + tuning[string]) like for string 6. Returns false for other strings.
bool BassFret(RsxrMid::Context& c) {
    const int base = rsxrbass::ExtraBase(c.edx, g_rsxr_bass_strings);

    if (base == rsxrbass::kNoBase || !c.esi) {
        return false;
    }

    c.ecx -= uint32_t(base + reinterpret_cast<const int16_t*>(c.esi)[c.edx]);
    c.eax = c.ecx;
    c.jump = uint32_t(g_rsxr_resume_I1) + 0x0D;

    return true;
}
}  // namespace

extern "C" __declspec(dllexport) void __cdecl Rsxr_Mid_I1(RsxrMid::Context& c) {
    if (rsxr::IsBassKind(int(c.eax))) {
        BassFret(c);
        return;
    }

    if (c.edx != 6 || !c.esi) {
        return;
    }

    const int base = Rsxr_Base6(reinterpret_cast<const void*>(c.esi));

    if (base == rsxr::kNotActive) {
        c.eax = uint32_t(rsxr::kNotActive);
        c.jump = uint32_t(g_rsxr_resume_I1);
        return;
    }

    c.ecx -= uint32_t(base);
    c.eax = c.ecx;
    c.jump = uint32_t(g_rsxr_resume_I1) + 0x0D;
}

// PE0 replaces the expected-pitch function 0x873E90. EAX = instrument, EDX = string, [esp+4] = fret,
// [esp+8] = tuning vector, plain ret. Bass strings 0..3 use the bass table, guitar strings 0..7 the eight-entry table,
// and extended bass strings 4 and 5 use 23 and 48. Anything else gets base -1. We return tuning[string] + base + fret
// with ECX = base like the stock code. A string past the vector goes to the stock failure path 0x873F09 with the
// stock frame. Light mode, integer only.
extern "C" __declspec(dllexport) uintptr_t g_rsxr_resume_PE0 = 0;

extern "C" __declspec(dllexport) void __cdecl Rsxr_Mid_PE0(RsxrMid::Context& c) {
    const uint32_t string = c.edx;
    const bool bass = rsxr::IsBassKind(int(c.eax));
    uint32_t base = 0xFFFFFFFFu;

    // Bass strings 4 and 5 only in an extended-bass song, else -1 like any string past the table.
    if (!bass && string <= 7) {
        base = uint32_t(g_rsxr_pitch_gbase[string]);
    } else if (bass && (string <= 3 || rsxrbass::ExtraBase(string, g_rsxr_bass_strings) != rsxrbass::kNoBase)) {
        base = uint32_t(g_rsxr_pitch_bbase[string]);
    }

    const uint32_t vector = RsxrMid::Dword(c.esp + 8);
    const uint32_t begin = RsxrMid::Dword(vector);
    const uint32_t count = uint32_t(int32_t(RsxrMid::Dword(vector + 4) - begin) >> 1);

    c.ecx = base;

    if (string < count) {
        c.eax = uint32_t(int32_t(*RsxrMid::Ptr<const int16_t>(begin + 2 * string))) + base + RsxrMid::Dword(c.esp + 4);
        RsxrMid::Ret(c);
        return;
    }

    c.eax = begin;
    RsxrMid::Push(c, c.ebp);
    c.ebp = c.esp;
    c.jump = uint32_t(g_rsxr_resume_PE0) + 0x73;
}
