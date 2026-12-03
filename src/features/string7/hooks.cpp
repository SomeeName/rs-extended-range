#include "features/publish/publish.h"
#include "features/scene/scene.h"
#include "features/string7/string7.h"
#include "features/strings/strings.h"
#include "model/instrument.h"
#include "platform/log.h"
#include "platform/safecopy.h"
#include <cstring>
#include <intrin.h>

// The per-guitar frame behind N5 (Rnd_Guitar_Update): the hand-off to the native strings / frets / pegs / headstock
// model by the guitar's build count, the SNG string-mask back-fill (N13) and the native string-6 targets of the bend
// (N18-N23) and pluck (PL1) hooks. No Win32 calls, no C++ exception frames and no RAII on the paths a stock song
// takes: the emulator tests run those paths as-is.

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
// The native copy of the pluck function (features/strings/hooks_copies.cpp), 0 when not built.
extern __declspec(dllexport) uintptr_t g_rsxr_fncopy_GSPK;
}

namespace {
// ---- once-per-song log lines ----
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

// N13's once-per-song line (exported so the emulator tests can neutralise it).
extern "C" __declspec(dllexport) __declspec(noinline) void __cdecl Rsxr_String7LogMask(uint32_t level, int used,
                                                                                       int added, int sections) {
    try {
        RsxrLog("string7 highlight: SNG string mask bit 6 (N12/N13): string 6 used in %d of %d sections at level %u "
                "(%d lit one section early by the back-fill)",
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
    int added = 0;
    int used = RsxrString7_BackfillBit(b, n, level, 0x40, &added);

    int added7 = 0;  // string 7 (the eighth string): bit 7

    used += RsxrString7_BackfillBit(b, n, level, 0x80, &added7);
    added += added7;

    // Stock songs (no string-6 notes) return here: no Win32 call on their path.
    if (used && RsxrLog_Upto(&g_logMask, 1)) {
        Rsxr_String7LogMask(level, used, added, n);
    }
}

extern "C" uint8_t* __cdecl Rsxr_String7DimTarget(void* gs) {
    if (!g_rsxr_string7_on || !gs || !g_rsxr_native_strings || !rsxrgs::IsNative(static_cast<uint8_t*>(gs))) {
        return nullptr;
    }

    return RsxrGs_Active(static_cast<uint8_t*>(gs), 6, false);  // the native string 6 (features/strings/strings.h)
}

// Not inlined into Rsxr_String7BendTarget: the emulator oracle (test_midhook_cold.py) records both stubs' calls of it.
extern "C" __declspec(noinline) uint8_t* __cdecl Rsxr_String7BendObject(void* gs, uint32_t ghost) {
    // N18-N21 extend the stock bound to string 6 of a native GuitarStrings' own arrays.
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

// C-lite (features/clite/clite.h): the string count is the guitar's build count (InstrumentInfo +0Bh), so the 7th
// string line, the wider fret bars, the 7th peg and the edited headstock model are all decided by it: no S4
// mark, no tuner mark, no song state, nothing to switch back. This is the whole per-frame driver of a native
// guitar. Without the publication (`published` false: the Publish group was lost at runtime, which takes C-lite with
// it) every guitar gets the stock six-string look. Game thread (N5).
namespace {
void NativeFrame(uint8_t* guitar, uint8_t* gs, bool published) {
    uint8_t* info = Rsxr_SafeRead<uint8_t*>(gs, rsxrgs::kInfo);
    const uint8_t n = published && RsxrGs_InfoNative(info) ? Rsxr_SafeRead<uint8_t>(info, rsxr::kInfoStrings) : 0;
    const bool bass = RsxrGs_InfoNative(info) && rsxr::IsBassKind(Rsxr_SafeRead<uint8_t>(info, rsxr::kInfoKind));
    const bool want = !bass && rsxr::IsExtendedGuitar(n);
    const bool extended = want || (bass && rsxr::IsExtendedBass(n));  // an extended bass: lower floor, edited headstock

    const RsxrGuitarFrame frame = {guitar, gs, extended, want};

    // Frets, headstock model, headstock width, peg and strings, in the order of the table (src/registry.cpp).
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

    // Only a native GuitarStrings is ever touched (the publication needs native_strings, so this is no new gate).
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
        // PL1 (chord strings 6 / 7): the pluck function's entry dispatch (GSPK), i.e. the native copy (checks the
        // active count); asm, as it takes AL / EDX + stack arguments. (`gs` must not be an asm operand: it is the GS
        // register, `push gs` pushed 2Bh.) Only the native copy may run: when the dispatch refuses it answers the
        // stock trampoline, which knows only strings 0-5.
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

    // The guitar's headstock-model slot (leak audit).
    for (size_t i = 0; i < kRsxrGuitarHooks.freed; ++i) {
        kRsxrGuitarHooks.stringsFreed[i](static_cast<const uint8_t*>(gs));
    }

    // The guitar owning these strings (GuitarStrings +0) is being destroyed (0x592770 frees the guitar, then its
    // strings): drop its fret bar and headstock-model slots so a later guitar allocated at the same address
    // cannot inherit them and the slots are free again (leaks2).
    void* guitar = nullptr;

    Rsxr_SafeCopyZero(&guitar, gs, sizeof guitar);
    Rsxr_GuitarGone(guitar);
}
