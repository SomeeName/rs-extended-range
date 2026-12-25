// Call-site mid-hooks of the pitch feature. The callback runs at the callee's entry with the game's return address
// at [esp]. S4 runs once per song setup and PC3 once per mistake, both in full mode. PC2 runs once per tracked note.
// PC1 and PC4 run every frame per tracked note, so they use light mode and integer code only.
#include "features/bass/bass.h"
#include "features/pitch/pitch.h"
#include "features/pitch/state.h"
#include "model/detectinput.h"
#include "model/instrument.h"
#include "platform/build.h"
#include "platform/log.h"
#include "platform/midhook.h"
#include <cstdint>
#include <cstring>

using RsxrMid::Context;
using rsxrp::g_state;

namespace {
// A call of 0x873F80 whose tuning pointer lies in a matcher or detector that may have a tail.
// ECX = int16 tuning*, EDX = instrument, ESI = string, [esp+4] = fret, plain ret.
struct TailedCall {
    uint32_t tuning;  // offset of the stock tuning in its object
    uint32_t kind;    // kTailMatcher or kTailDetector
    uint32_t tail;    // offset of the tuning8 tail
};

constexpr TailedCall kMatcherCall = {rsxr::kMatcherTuning, rsxrp::kTailMatcher, rsxrp::kMatTuning8};
constexpr TailedCall kDetectorCall = {rsxr::kDetTuning, rsxrp::kTailDetector, rsxrp::kDetTuning8};

// Bass strings 4 and 5 of an extended-bass song, which the stock callee rejects with fret - 1. The stock tuning holds
// their offsets, so EAX = base (23 or 48) + tuning[string] + fret.
bool BassPitch(Context& c) {
    const int base = rsxrbass::ExtraBase(c.esi, g_rsxr_bass_strings);

    if (!rsxr::IsBassKind(int(c.edx)) || !c.ecx || base == rsxrbass::kNoBase) {
        return false;
    }

    const auto* tuning = reinterpret_cast<const int16_t*>(c.ecx);

    c.edx = 0;  // instrument - 2
    RsxrMid::Return(c, uint32_t(int32_t(tuning[c.esi]) + base) + RsxrMid::Dword(c.esp + 4));

    return true;
}

// Strings 0..5, a null pointer or an object without tail run the stock callee. For strings 6 and up we compute the
// expected pitch from the tail with the stock register results: EAX = pitch, EDX = instrument - 2, ECX and ESI kept.
void TailedPitch(Context& c, const TailedCall& s) {
    if (BassPitch(c) || c.esi < 6 || !c.ecx) {
        return;
    }

    uint8_t* object = reinterpret_cast<uint8_t*>(c.ecx - s.tuning);

    if (!RsxrPitch_Tailed(object, s.kind)) {
        return;
    }

    const auto* tuning8 = reinterpret_cast<const int16_t*>(object + s.tail);
    const uint32_t instrument = c.edx;

    c.edx = instrument - 2;
    RsxrMid::Return(c, rsxrp::ExpectedPitch8(tuning8, instrument, c.esi, RsxrMid::Dword(c.esp + 4)));
}

// Logs each low B note that bent, with how often the tracker had no pitch or read the bend far too low.
void LogBend(const rsxrbass::BendHold& h) {
    if (!h.valid || h.peak < 0.5f || g_state.bendLogged >= 40) {
        return;
    }

    ++g_state.bendLogged;

    try {  // RsxrLog may throw inside a game frame
        RsxrLog("bass: low B bend held: %u reads, %u without a pitch (longest gap %.2f s), %u far too low; peak %.2f "
                "semitones",
                h.reads, h.missed, double(h.longestGap), h.low, double(h.peak));
    } catch (...) {
    }
}

// Play_GetDetector 0x4E8B50 without its channel table walk. Channel 0 or 2 maps to [[0x135F57C] + 0x10 or 0x14] + 4.
uint32_t DetectorOf(uint32_t channel) {
    const uint32_t root = RsxrMid::Dword(Rsxr_GameVA(0x135F57C));
    const uint32_t entry =
        root && (channel == 0 || channel == 2) ? RsxrMid::Dword(root + rsxr::DetectInputEntry(channel == 0)) : 0;

    return entry ? RsxrMid::Dword(entry + rsxr::kDetectInputDetector) : 0;
}
}  // namespace

void RsxrPitch_ResetBends() {
    g_state.bendHold[0] = {};
    g_state.bendHold[1] = {};
}

extern "C" {
// The callees, bound at startup.
__declspec(dllexport) uintptr_t g_rsxr_target_PC2 = 0, g_rsxr_target_PC3 = 0, g_rsxr_target_S4 = 0;

__declspec(dllexport) uintptr_t g_rsxr_target_PC1 = 0, g_rsxr_target_PC4 = 0, g_rsxr_target_PBH = 0;

// PC1 0x4E54FB in Play_Matcher_IsStringFretPlaying, PC2 0x8742CC in Play_Eval_Build and PC4 0x8768A6 in
// Play_Tracker_Update. The tuning pointer is matcher + 0x44 or null.
__declspec(dllexport) void __cdecl Rsxr_Mid_PCM(Context& c) {
    TailedPitch(c, kMatcherCall);
}

// PC3 0x8754AA in Play_AnalyzeNoteMistake. The tuning pointer is detector + 0x1340.
__declspec(dllexport) void __cdecl Rsxr_Mid_PC3(Context& c) {
    TailedPitch(c, kDetectorCall);
}

// S4 hooks 0x7DF0FC, the song setup call to Play_Detector_SetTuning 0x4E2590. EAX = detector, ESI = SNG tuning
// vector, EBX = session. We set or clear the 7-string mode before the callee runs.
__declspec(dllexport) void __cdecl Rsxr_Mid_S4(Context& c) {
    Rsxr_OnSongTuning(reinterpret_cast<void*>(c.ebx), reinterpret_cast<void*>(c.eax),
                      reinterpret_cast<const RsxrInt16Vec*>(c.esi));
}

// PBH hooks 0x7E3F7D in Rnd_Note_UpdateInProgress, the bend read 0x4EA090. Args: channel [ebp-0x7C], &semitones
// [ebp-0x44], tracker slot [ebp-0x80]. AL = read ok. For the low B of an extended-bass song we bridge the pitch
// tracker's dropouts with rsxrbass::HoldBend. Everything else is unchanged.
__declspec(dllexport) void __cdecl Rsxr_Mid_PBH(Context& c) {
    constexpr uint32_t kChannel = 0x7C;     // [ebp-0x7C]
    constexpr uint32_t kNoteData = 0x78;    // [ebp-0x78]
    constexpr uint32_t kSemitones = 0x44;   // [ebp-0x44], float
    constexpr uint32_t kSongTime = 0x5C;    // [ebp-0x5C], float
    constexpr uint32_t kNoteString = 0x10;  // note data +0x10
    const uint32_t channel = RsxrMid::Dword(c.ebp - kChannel), data = RsxrMid::Dword(c.ebp - kNoteData);

    if (!data || *reinterpret_cast<const uint8_t*>(data + kNoteString) != 4 || (channel != 0 && channel != 2) ||
        RsxrPitch_BassStrings(reinterpret_cast<const void*>(uintptr_t(DetectorOf(channel)))) < 5) {
        return;
    }

    float semis, now;

    std::memcpy(&semis, reinterpret_cast<const void*>(uintptr_t(c.ebp - kSemitones)), 4);
    std::memcpy(&now, reinterpret_cast<const void*>(uintptr_t(c.ebp - kSongTime)), 4);
    rsxrbass::BendHold& hold = g_state.bendHold[channel / 2];

    if (hold.note != reinterpret_cast<const void*>(uintptr_t(data))) {
        LogBend(hold);
    }
    const bool ok =
        rsxrbass::HoldBend(hold, reinterpret_cast<const void*>(uintptr_t(data)), (c.eax & 0xFF) != 0, &semis, now);

    std::memcpy(reinterpret_cast<void*>(uintptr_t(c.ebp - kSemitones)), &semis, 4);
    c.eax = (c.eax & ~0xFFu) | (ok ? 1u : 0u);
}
}
