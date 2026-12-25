// Entry and storage mid-hooks of the native tuner, and the tuner_autotune hook AT. They run in full mode, which is
// fine at a few calls per frame.
//   TU8H TU8C TU8A  entry dispatch of three GuitarStrings readers, native copy or original
//   TU8TD           teardown 0x5AF080, clears the highlight of the extra strings
//   TS8*            entry dispatch of the 21 UI_PlayerTuner method copies
//   TU8INIT         end of the session constructor, sets up the larger storage
//   TU8FREE         sized deleting destructor, passes the real size (0x380 for a registered session)
//   AT              UI_PlayerTuner_IsStringTuned entry, reports "tuned" N seconds after selection (tests only)
// An entry dispatch keeps the entry stack and the registers and continues in the copy or the trampoline.
// Flags are dead at a call boundary, except for AT, whose stock path replays a compare the function reads.
#include "features/tuner/hooks.h"
#include "features/tuner/tuner.h"
#include "features/tuner/tuner8s_ids.generated.h"
#include "platform/midhook.h"
#include <cstdint>

using RsxrMid::Context;
using RsxrMid::Dword;
using RsxrMid::Ptr;

extern "C" __declspec(dllexport) uintptr_t g_rsxr_resume_TU8FREE = 0;

namespace {
void ReaderEntry(Context& c, uint32_t kind, uint32_t object) {
    c.jump = static_cast<uint32_t>(RsxrTuner8_Target(kind, Ptr(object)));
}

// The register frame RsxrTuner8_SessTarget reads, laid out like the old stub's PUSHAD frame:
// EDI ESI EBP ESP EBX EDX ECX EAX, the slot, the return address, the entry's [esp+4].
void SessionEntry(Context& c, uint32_t index) {
    const RsxrMid::GameFcw fcw(c);  // deferred conversion can re-enter the game's tuner mode
    const uint8_t* selection = index == 0 && RsxrTuner8_HasSession(Ptr(c.esi)) ? Ptr(c.esi) : nullptr;
    const bool wasNative = selection && RsxrTuner8_IsNative(selection);
    const int previous = selection ? rsxrtuner::UncheckedRead<int>(selection, rsxrtu::kCur) : 0;
    const uint32_t regs[11] = {c.edi, c.esi, c.ebp, c.esp - 4,    c.ebx,           c.edx,
                               c.ecx, c.eax, 0,     Dword(c.esp), Dword(c.esp + 4)};

    c.jump = static_cast<uint32_t>(RsxrTuner8_SessTarget(index, regs));
    if (selection && !wasNative && RsxrTuner8_IsNative(selection) &&
        rsxrtuner::UncheckedRead<int>(selection, rsxrtu::kCur) != previous) {
        // Recovery selected the new first string; do not immediately reselect the stale stock argument.
        c.edi = uint32_t(rsxrtuner::UncheckedRead<int>(selection, rsxrtu::kCur));
    }
}
}  // namespace

// TU8H 0x5B0770: session in EAX, string on the stack (`ret 4`).
extern "C" __declspec(dllexport) void __cdecl Rsxr_Mid_TU8H(Context& c) {
    ReaderEntry(c, 0, c.eax);
}

// TU8C 0x5B0810: session in ESI (`ret`).
extern "C" __declspec(dllexport) void __cdecl Rsxr_Mid_TU8C(Context& c) {
    ReaderEntry(c, 1, c.esi);
}

// TU8TD hooks 0x5AF0D5 in the teardown 0x5AF080, after it cleared the highlight of the stock strings. ESI = session.
// We clear the extra strings too, then the replayed `mov eax,[esi+0x2C]; mov edi,[eax+0xC]` runs.
extern "C" __declspec(dllexport) void __cdecl Rsxr_Mid_TU8TD(Context& c) {
    RsxrTuner8_ClearExtraHighlights(Ptr(c.esi));
}

// TU8A 0x7E7140: StringAction in ECX (`ret 8`).
extern "C" __declspec(dllexport) void __cdecl Rsxr_Mid_TU8A(Context& c) {
    ReaderEntry(c, 2, c.ecx);
}

// TS8*: one callback per entry site, the spec index selects the method.
#define RSXR_TS8_ENTRY(ID, IDX)                                                                                        \
    extern "C" __declspec(dllexport) void __cdecl Rsxr_Mid_##ID(Context& c) {                                          \
        SessionEntry(c, IDX);                                                                                          \
    }
RSXR_TU8S_SPECS(RSXR_TS8_ENTRY)
#undef RSXR_TS8_ENTRY

// TU8INIT hooks 0x5AE305, the constructor's common return. ESI = session and the x87 stack is empty. We set up the
// native storage, then the replay keeps the stock return value.
extern "C" __declspec(dllexport) void __cdecl Rsxr_Mid_TU8INIT(Context& c) {
    RsxrTuner8_InitSession(Ptr(c.esi));
}

// TU8FREE hooks 0x5AE341 `push 0x278`, the size of the sized free after the destructor. ESI = session.
// We push the real size instead and keep EAX and EDX.
extern "C" __declspec(dllexport) void __cdecl Rsxr_Mid_TU8FREE(Context& c) {
    RsxrMid::Push(c, RsxrTuner8_FreeSessionSize(Ptr(c.esi)));
    c.jump = static_cast<uint32_t>(g_rsxr_resume_TU8FREE);
}

// AT hooks UI_PlayerTuner_IsStringTuned 0x5B0C20. ESI = session, 3 stack args, `ret 0xC`. With tuner_autotune=N
// it returns AL = 1 N seconds after selection, with the flags of `test eax,eax`. Otherwise the replayed
// `push ebp; mov ebp,esp; push ecx; cmp byte [esi+0x98],0` runs with exact flags.
extern "C" __declspec(dllexport) void __cdecl Rsxr_Mid_AT(Context& c) {
    if (!g_rsxr_tuner_auto) {
        return;
    }

    const uint32_t tuned = Rsxr_TunerAutotune(Ptr(c.esi));

    if (!tuned) {
        return;
    }

    RsxrMid::Return(c, (c.eax & ~0xFFu) | 1, 0x0C);
    c.Test(tuned, tuned, 32);
}
