// Mid-hooks that give the detection request 0x7B8820 and the Lua IsChordBeingPlayed binding 0x402100 target and pair
// arrays of kStringCapacity entries (request.h). RQF and LUF lower ESP before the stock `sub esp,N` runs, which grows
// each frame below the stock locals. The call hooks (Before placement, ARCHITECTURE.md section 14 "Call sites") fill
// the arrays in that frame and swap the array argument of the callee. The stock copy and pair loops still run on the
// stock six-entry arrays, which nothing reads afterwards. Light mode (integer only, LIGHT_CALLBACKS in
// tools/tests/emu_harness.py): every hook runs once per detection request or Lua call.
#include "features/nslot/request.h"
#include "platform/midhook.h"
#include <cstdint>

using RsxrMid::Context;
using RsxrMid::Dword;

extern "C" {
// The callees (bound by Rsxr_Startup; the entries call them directly).
__declspec(dllexport) uintptr_t g_rsxr_target_RQT1 = 0, g_rsxr_target_RQT2 = 0, g_rsxr_target_RQP = 0;
__declspec(dllexport) uintptr_t g_rsxr_target_LUT = 0;
}

namespace {
volatile int32_t* At(uint32_t address) {
    return reinterpret_cast<volatile int32_t*>(address);
}

void SetArg(Context& c, uint32_t offset, uint32_t value) {
    *reinterpret_cast<volatile uint32_t*>(c.esp + offset) = value;
}

// RQT1, RQT2: the request (ESI) is unchanged since the entry, and its T8 is non-NULL on every path to the calls.
void RequestTargets(Context& c) {
    using namespace rsxrreq;
    const uint32_t targets = c.ebp - kReqTargets;
    const bool octave = BassOctave(Dword(c.esi + kReqPath), *reinterpret_cast<const uint8_t*>(c.esi + kReqBass));

    rsxrreq::RequestTargets(reinterpret_cast<const uint8_t*>(Dword(c.esi + kReqTemplate)), octave, At(targets));
    SetArg(c, 4, targets);
}
}  // namespace

extern "C" {
// RQF - 0x7B8823 in Play_NoteJudge_DetectRequest 0x7B8820, the stock `sub esp,38h; mov eax,[cookie]` (replayed):
// ESP drops by kReqExtra first, so the frame holds targets[capacity] at EBP-kReqTargets and pairs[capacity] above
// them. The /GS cookie stays at EBP-4 and the epilogue `mov esp,ebp` frees the extra bytes.
__declspec(dllexport) void __cdecl Rsxr_Mid_RQF(Context& c) {
    c.esp -= rsxrreq::kReqExtra;
}

// RQT1 - 0x7B88C6, the call of the hammer-on/pull-off chord wrapper 0x4E9670 (ECX = matcher, [esp+4] = targets):
// RQT2 - 0x7B8980, the call of the chord wrapper 0x4E9470 ([esp+4] = targets, two floats above). Both get the T8's
// midi[capacity] (bass octave as the stock copy) instead of the stock six at EBP-1Ch.
__declspec(dllexport) void __cdecl Rsxr_Mid_RQT(Context& c) {
    RequestTargets(c);
}

// RQP - 0x7B8942, the call of Play_Matcher_AreStringFretsPlaying 0x4E5870 in the harmonic-chord branch ([esp+4] =
// matcher, [esp+8] = pairs): pairs[capacity] from the T8 frets (ESI's T8, which EDI held for the stock loop) instead
// of the six at EBP-34h. PR3 makes the callee read capacity pairs.
__declspec(dllexport) void __cdecl Rsxr_Mid_RQP(Context& c) {
    using namespace rsxrreq;
    const uint32_t pairs = c.ebp - kReqPairs;

    RequestPairs(reinterpret_cast<const uint8_t*>(Dword(c.esi + kReqTemplate)), At(pairs));
    SetArg(c, 8, pairs);
}

// LUF - 0x402103 in the Lua IsChordBeingPlayed binding 0x402100, the stock `sub esp,24h; mov eax,[cookie]`
// (replayed): ESP drops by kLuaExtra first, so the frame holds targets[capacity] at EBP-kLuaTargets.
__declspec(dllexport) void __cdecl Rsxr_Mid_LUF(Context& c) {
    c.esp -= rsxrreq::kLuaExtra;
}

// LUT - 0x402145, the call of the chord wrapper 0x4E9470 ([esp+4] = the six Lua targets at EBP-20h): the callee gets
// targets[capacity], the six and -1 for the other strings.
__declspec(dllexport) void __cdecl Rsxr_Mid_LUT(Context& c) {
    using namespace rsxrreq;
    const uint32_t targets = c.ebp - kLuaTargets;

    LuaTargets(reinterpret_cast<const int32_t*>(Dword(c.esp + 4)), At(targets));
    SetArg(c, 4, targets);
}
}
