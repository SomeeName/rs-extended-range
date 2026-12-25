#include "features/pitch/pitch.h"
#include "features/tuner/hooks.h"
#include "features/tuner/state.h"
#include "features/tuner/tuner.h"
#include "model/tuning.h"
#include "platform/build.h"
#include "platform/seh.h"
#include <windows.h>

// What runs inside the methods of a native session. The copies call the order steps and the selection, and mid-hooks
// cover the stock methods that aren't copied. Game thread only.

namespace {
using rsxrtuner::g_state;
using rsxrtuner::UncheckedField;
using rsxrtuner::UncheckedRead;

using ReleaseFn = void(__thiscall*)(void*);

void ReleaseRef(uint32_t& slot) {
    void* p = reinterpret_cast<void*>(uintptr_t(slot));

    slot = 0;
    if (!p) {
        return;
    }

    __try {
        void** vt = *static_cast<void***>(p);

        reinterpret_cast<ReleaseFn>(vt[2])(p);
    } __except (Rsxr_FaultFilter(GetExceptionCode())) {
    }
}
}  // namespace

// ---- called by the copies ----
extern "C" int __stdcall RsxrTu8_AdvanceC(uint8_t* session, int dir) {
    if (!RsxrTuner8_IsNative(session)) {
        return 0;
    }

    const int to = rsxrtu::Step(session + rsxrtu::kOrder, rsxrtuner::Tuned(session),
                                UncheckedRead<int>(session, rsxrtu::kCur), dir);
    if (to < 0) {
        return 0;
    }

    UncheckedField<int>(session, rsxrtu::kCur) = to;

    return 1;
}

extern "C" uint32_t __stdcall RsxrTu8_FirstC(uint8_t* session) {
    return RsxrTuner8_IsNative(session) ? UncheckedRead<uint8_t>(session, rsxrtu::kOrder) : 0;
}

extern "C" void __cdecl RsxrTu8_OnSelect(uint8_t* session, uint32_t s) {
    __try {
        if (!RsxrTuner8_IsNative(session)) {
            return;
        }

        rsxrtuner::SetLabels(session);
        if (g_rsxr_lowrange) {
            RsxrTuner_LowerDetectorTo(session, rsxrtuner::LowestOpen(session));
        }
        if (s < 8) {
            rsxrtuner::Log("tuner8: session %p selects string %d, target MIDI %d", session, int(s),
                           UncheckedRead<int>(session, rsxrtu::kOpen + 4 * s));
        }
    } __except (Rsxr_FaultFilter(GetExceptionCode())) {
    }
}

// ---- mid-hooks ----
// 5AFB19, mode 0 entry, EBX = session. Replays `mov [ebx+0x74], esi(0); mov esi, ebx`, then selects the first
// string of the order.
extern "C" void __cdecl Rsxr_Mid_TS8F1(RsxrMid::Context& c) {
    uint8_t* s = reinterpret_cast<uint8_t*>(uintptr_t(c.ebx));

    if (RsxrTuner8_IsNative(s)) {
        UncheckedField<int>(s, rsxrtu::kCur) = UncheckedRead<uint8_t>(s, rsxrtu::kOrder);
        c.esi = c.ebx;
        c.jump = Rsxr_GameVA(0x5AFB1E);
    }
}

// 5AFD15, capo step in 0x5AFCF0, EBX = session. Sets curString to the first string of the order, then replays
// `mov edi, [ebx+0x74]; call UI_PlayerTuner_SelectString`.
extern "C" void __cdecl Rsxr_Mid_TS8F2(RsxrMid::Context& c) {
    uint8_t* s = reinterpret_cast<uint8_t*>(uintptr_t(c.ebx));

    if (RsxrTuner8_IsNative(s)) {
        UncheckedField<int>(s, rsxrtu::kCur) = UncheckedRead<uint8_t>(s, rsxrtu::kOrder);
    }
}

// 5B02A7, mode 3 entry in 0x5B0270, ESI = session, EDI = 0 or 5 for the reverse pass. Replays
// `call UI_PlayerTuner_SelectString` with EDI = the first string of the order, or the last one in the reverse pass.
// That's 5 on every guitar. An extended bass ends on its G or high C.
extern "C" void __cdecl Rsxr_Mid_TS8F3(RsxrMid::Context& c) {
    uint8_t* s = reinterpret_cast<uint8_t*>(uintptr_t(c.esi));

    if (!RsxrTuner8_IsNative(s)) {
        return;
    }

    const int n = rsxrtuner::Tuned(s);

    if (!UncheckedRead<uint8_t>(s, rsxrtu::kReversePass)) {
        c.edi = UncheckedRead<uint8_t>(s, rsxrtu::kOrder);
    } else if (n >= 1 && n <= 8) {
        c.edi = UncheckedRead<uint8_t>(s, rsxrtu::kOrder + uint32_t(n - 1));
    }
}

// 5AE76D, session reset in 0x5AE720 after ResetStandard, ESI = session. The tail gets the standard tuning and zero
// peaks too. Then `mov byte [esi+0x196], bl` is replayed.
extern "C" void __cdecl Rsxr_Mid_TS8RS(RsxrMid::Context& c) {
    uint8_t* s = reinterpret_cast<uint8_t*>(uintptr_t(c.esi));
    if (!RsxrTuner8_IsNative(s)) {
        return;
    }

    for (int k = 0; k < 8; ++k) {
        UncheckedField<int>(s, rsxrtu::kOpen + 4 * k) =
            k < 6 ? UncheckedRead<int>(s, rsxrtu::kStockOpen + 4 * k) : rsxr::kGuitarOpenMidi[k];
        UncheckedField<int>(s, rsxrtu::kOffsets + 4 * k) = 0;
        UncheckedField<float>(s, rsxrtu::kPeaks + 4 * k) = 0.0f;
    }
}

// 5AE360, UI_PlayerTuner destructor entry, ECX = session. A native session gives its six entities back to the stock
// arrays, because the stock destructor frees them, and frees strings 6 and 7 itself.
extern "C" void __cdecl Rsxr_Mid_TS8DT(RsxrMid::Context& c) {
    uint8_t* s = reinterpret_cast<uint8_t*>(uintptr_t(c.ecx));
    if (!RsxrTuner8_IsNative(s)) {
        return;
    }

    __try {
        for (int k = 0; k < 8; ++k) {
            uint32_t& pick = UncheckedField<uint32_t>(s, rsxrtu::kPicks + 4 * k);
            uint32_t& l0 = UncheckedField<uint32_t>(s, rsxrtu::kLetters + 8 * k);
            uint32_t& l1 = UncheckedField<uint32_t>(s, rsxrtu::kLetters + 8 * k + 4);

            if (k < 6) {
                UncheckedField<uint32_t>(s, rsxrtu::kStockPicks + 4 * k) = pick;
                UncheckedField<uint32_t>(s, rsxrtu::kStockLetters + 8 * k) = l0;
                UncheckedField<uint32_t>(s, rsxrtu::kStockLetters + 8 * k + 4) = l1;
                pick = l0 = l1 = 0;
            } else {
                ReleaseRef(pick);
                ReleaseRef(l1);
                ReleaseRef(l0);
            }
        }

        UncheckedField<uint8_t>(s, rsxrtu::kNative) = 0;
        rsxrtuner::Log("tuner8: session %p destroyed (native tail released)", s);
    } __except (Rsxr_FaultFilter(GetExceptionCode())) {
    }

    RsxrTuner_Refresh();
}

// 5B2D88 in UI_PlayerTuner_CheckWrongInstrument, ESI = session: `mov ecx, [ebp+8]; mov edx, [esi+ecx*4+0x38]`.
extern "C" void __cdecl Rsxr_Mid_TS8WR(RsxrMid::Context& c) {
    uint8_t* s = reinterpret_cast<uint8_t*>(uintptr_t(c.esi));
    if (!RsxrTuner8_IsNative(s)) {
        return;
    }

    const uint32_t str = *reinterpret_cast<const uint32_t*>(uintptr_t(c.ebp) + 8);

    c.ecx = str;
    c.edx = str < 8 ? UncheckedRead<uint32_t>(s, rsxrtu::kOpen + 4 * str) : 0;
    c.jump = Rsxr_GameVA(0x5B2D8F);
}

// 5B2E10, UI_PlayerTuner_PlayTunedSound entry, ECX = string, [esp+4] = session. Saves the string before the game
// clamps it to the six Wwise colors.
extern "C" void __cdecl Rsxr_Mid_TS8SN1(RsxrMid::Context& c) {
    g_state.soundString = c.ecx;
    g_state.soundSession = *reinterpret_cast<const uint8_t* const*>(uintptr_t(c.esp) + 4);
}

// 5B2EA7 `mov eax, [ebp-0x24]; mov eax, [eax+edi*4+0x38]`. Reads the note name of the real string, because EDI is
// clamped to 5 for the color name.
extern "C" void __cdecl Rsxr_Mid_TS8SN2(RsxrMid::Context& c) {
    uint8_t* s = *reinterpret_cast<uint8_t* const*>(uintptr_t(c.ebp) - 0x24);
    const uint32_t str = g_state.soundString;

    g_state.soundString = 0xFFFFFFFF;
    if (!RsxrTuner8_IsNative(s) || s != g_state.soundSession || str >= 8) {
        return;
    }

    c.eax = UncheckedRead<uint32_t>(s, rsxrtu::kOpen + 4 * str);
    c.jump = Rsxr_GameVA(0x5B2EAE);
}

// 5B63E0 and 5B66AD are the entry and exit of Play_Tuning_ApplyToDetection. In between the profile's six strings go
// to the detector and matcher.
extern "C" void __cdecl Rsxr_Mid_TS8PA(RsxrMid::Context&) {
    g_rsxr_profile_apply = 1;
}

extern "C" void __cdecl Rsxr_Mid_TS8PZ(RsxrMid::Context&) {
    g_rsxr_profile_apply = 0;
}
