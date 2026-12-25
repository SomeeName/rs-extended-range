#include "features/publish/publish.h"
#include "features/scene/scene.h"
#include "features/string7/string7.h"
#include "features/strings/strings.h"
#include "model/instrument.h"
#include "platform/log.h"
#include "platform/safecopy.h"
#include <cstring>
#include <intrin.h>

// The per-guitar frame behind N5 (Rnd_Guitar_Update), the SNG string-mask back-fill (N13) and the string-6 targets of
// the bend (N18-N20) and pluck (PL1) hooks. The paths a stock song takes use no Win32 calls, no C++ exception frames
// and no RAII, because the emulator tests run them as-is.

extern "C" {
__declspec(dllexport) uintptr_t g_rsxr_fn_alloc = 0;
__declspec(dllexport) uintptr_t g_rsxr_fn_strctor = 0;
__declspec(dllexport) uintptr_t g_rsxr_fn_shape = 0;
__declspec(dllexport) uintptr_t g_rsxr_fn_show = 0;
__declspec(dllexport) uintptr_t g_rsxr_fn_detach = 0;
__declspec(dllexport) uintptr_t g_rsxr_fn_setpos = 0;
__declspec(dllexport) uintptr_t g_rsxr_fn_setrot = 0;
__declspec(dllexport) uintptr_t g_rsxr_frame_global = 0;
__declspec(dllexport) uintptr_t g_rsxr_string7_on = 1;
__declspec(dllexport) volatile long g_rsxr_any7 = 0;
// The native copy of the pluck function, 0 when not built.
extern __declspec(dllexport) uintptr_t g_rsxr_fncopy_GSPK;
}

namespace {
constexpr uint8_t kString6Bit = 1 << 6, kString7Bit = 1 << 7;  // in Section.stringMask
volatile long g_logMask = 0, g_logBend = 0;

__declspec(noinline) void S7LogBend(uint32_t fret, uint32_t amountBits, const uint8_t* obj) {
    try {
        float amount;

        memcpy(&amount, &amountBits, 4);
        RsxrLog(
            "string7 bend: string-6 bend on the 7th string (fret %u, amount %.3f, string %p; stock SetBend 0x598910; "
            "first this song)",
            fret & 0xFF, amount, obj);
    } catch (...) {
    }
}
}  // namespace

// N13's once-per-song line. Exported so the emulator tests can neutralize it.
extern "C" __declspec(dllexport) __declspec(noinline) void __cdecl Rsxr_String7LogMask(uint32_t level, int used,
                                                                                       int added, int sections) {
    try {
        RsxrLog("string7 highlight: SNG string mask bits 6/7 (N12/N13): strings 6/7 used in %d of %d sections at level "
                "%u (%d bits lit one section early by the back-fill)",
                used, sections, level, added);
    } catch (...) {
    }
}

uint8_t* RsxrString7_ObjectOf(void* guitar) {
    if (!g_rsxr_string7_on || !guitar) {
        return nullptr;
    }

    return Rsxr_String7DimTarget(Rsxr_SafeRead<uint8_t*>(static_cast<const uint8_t*>(guitar), rsxr::kGuitarStrings));
}

extern "C" void __cdecl Rsxr_String7MaskBackfill(uint8_t* song, uint32_t level) {
    if (!g_rsxr_string7_on || !song || level >= 32) {
        return;
    }

    uint8_t* b = Rsxr_SafeRead<uint8_t*>(song, rsxrs7::kSongSectionsBegin);
    uint8_t* e = Rsxr_SafeRead<uint8_t*>(song, rsxrs7::kSongSectionsEnd);
    if (!b || e <= b) {
        return;
    }

    const int n = int(uint32_t(e - b) / rsxrs7::kSectionSize);
    int added6 = 0, added7 = 0;
    const int used6 = RsxrString7_BackfillBit(b, n, level, kString6Bit, &added6);
    const int used7 = RsxrString7_BackfillBit(b, n, level, kString7Bit, &added7);

    // Stock songs without notes on the extra strings return here, without a Win32 call.
    if ((used6 || used7) && RsxrLog_Upto(&g_logMask, 1)) {
        Rsxr_String7LogMask(level, RsxrString7_SectionsWith(b, n, level, kString6Bit | kString7Bit), added6 + added7,
                            n);
    }
}

extern "C" uint8_t* __cdecl Rsxr_String7DimTarget(void* gs) {
    if (!g_rsxr_string7_on || !gs || !g_rsxr_native_strings || !rsxrgs::IsNative(static_cast<uint8_t*>(gs))) {
        return nullptr;
    }

    return RsxrGs_Active(static_cast<uint8_t*>(gs), 6, false);
}

// Not inlined, because the emulator oracle (test_midhook_cold.py) records the calls of it.
extern "C" __declspec(noinline) uint8_t* __cdecl Rsxr_String7BendObject(void* gs, uint32_t ghost) {
    // N18-N21 extend the stock bound to string 6 of a native GuitarStrings.
    if (!gs || !g_rsxr_native_strings || !rsxrgs::IsNative(static_cast<uint8_t*>(gs))) {
        return nullptr;
    }

    return RsxrGs_Active(static_cast<uint8_t*>(gs), 6, ghost != 0);
}

extern "C" uint8_t* __cdecl Rsxr_String7BendTarget(void* gs, uint32_t kind, uint32_t fret, uint32_t amountBits) {
    uint8_t* obj = Rsxr_String7BendObject(gs, 0);

    if (obj && kind == 0 && RsxrLog_Once(&g_logBend)) {
        S7LogBend(fret, amountBits, obj);
    }

    return obj;
}

void RsxrString7_ResetLog() {
    _InterlockedExchange(&g_logMask, 0);
    _InterlockedExchange(&g_logBend, 0);
}

// C-lite. The string count is the guitar's build count (InstrumentInfo +0x0B), so the 7th string line, wider fret
// bars, 7th peg and edited headstock model all follow from it, with no song state to switch back. Without the
// publication every guitar gets the stock six-string look. Game thread (N5).
namespace {
void NativeFrame(uint8_t* guitar, uint8_t* gs, bool published) {
    uint8_t* info = Rsxr_SafeRead<uint8_t*>(gs, rsxrgs::kInfo);
    const uint8_t n = published && RsxrGs_InfoNative(info) ? Rsxr_SafeRead<uint8_t>(info, rsxr::kInfoStrings) : 0;
    const bool bass = RsxrGs_InfoNative(info) && rsxr::IsBassKind(Rsxr_SafeRead<uint8_t>(info, rsxr::kInfoKind));
    const bool want = !bass && rsxr::IsExtendedGuitar(n);
    const bool extended =
        want || (bass && rsxr::IsExtendedBass(n));  // an extended bass gets a lower floor and the edited headstock

    const RsxrGuitarFrame frame = {guitar, gs, extended, want};

    // Frets, headstock model, headstock width, peg and strings, in table order.
    for (size_t i = 0; i < kRsxrGuitarHooks.frames; ++i) {
        kRsxrGuitarHooks.frame[i](frame);
    }
}
}  // namespace

extern "C" void __cdecl Rsxr_GuitarFrame(uint8_t* guitar) {
    if (!guitar) {
        return;
    }

    uint8_t* const gs = Rsxr_SafeRead<uint8_t*>(guitar, rsxr::kGuitarStrings);

    // Only a native GuitarStrings is touched. The publication needs native_strings, so this is no new gate.
    if (gs && g_rsxr_native_strings && rsxrgs::IsNative(gs)) {
        NativeFrame(guitar, gs, g_rsxr_native_publish != 0);
    }
}

extern "C" int __cdecl Rsxr_String7Pluck(void* gs, uint32_t sngFret, uint32_t fret) {
    return Rsxr_String7PluckString(gs, 6, sngFret, fret);
}

extern "C" int __cdecl Rsxr_String7PluckString(void* gs, uint32_t string, uint32_t sngFret, uint32_t fret) {
    if (!g_rsxr_string7_on || !gs || (string != 6 && string != 7)) {
        return 0;
    }

    if (g_rsxr_native_strings && rsxrgs::IsNative(static_cast<uint8_t*>(gs))) {
        // PL1 plucks chord strings 6/7 through the GSPK dispatch, which runs the native copy. It is asm because it
        // takes AL, EDX and stack arguments. `gs` must not be an asm operand, since `push gs` pushes the GS register.
        // Only the native copy may run, because the stock trampoline knows only strings 0-5.
        const void* const strings = gs;
        const uint8_t s = uint8_t(string);
        const uintptr_t pluck = RsxrGs_Target(kGsPluck, static_cast<uint8_t*>(gs), uint32_t(uintptr_t(gs)), fret);

        if (!pluck || pluck != g_rsxr_fncopy_GSPK) {
            return 0;
        }

        __asm {
            push ebx
            push esi
            push edi
            push fret
            push strings
            mov edx, sngFret
            mov al, s
            call pluck
            pop edi
            pop esi
            pop ebx
        }

        return 1;
    }

    return 0;
}

void Rsxr_GuitarGone(void* guitar) {
    if (!guitar) {
        return;
    }

    const uint8_t* g = static_cast<const uint8_t*>(guitar);

    for (size_t i = 0; i < kRsxrGuitarHooks.gones; ++i) {
        kRsxrGuitarHooks.gone[i](g);
    }
}

extern "C" void __cdecl Rsxr_GuitarStringsFreed(void* gs) {
    if (!gs) {
        return;
    }

    // The guitar's headstock-model slot, for the leak audit.
    for (size_t i = 0; i < kRsxrGuitarHooks.freed; ++i) {
        kRsxrGuitarHooks.stringsFreed[i](static_cast<const uint8_t*>(gs));
    }

    // 0x592770 frees the guitar, then its strings. Drop its fret bar and headstock-model slots so a later guitar at the
    // same address can't inherit them (leaks2).
    void* guitar = nullptr;

    Rsxr_SafeCopyZero(&guitar, gs, sizeof guitar);
    Rsxr_GuitarGone(guitar);
}
