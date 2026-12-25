// Mid-hook callbacks of the per-guitar 7-string look. The string-line and ghost-string pool request counts of
// Rnd_Guitar_LoadDependencies and strings 6 and 7 in the SNG section mask (N13). tools/tests/test_midhook_cold.py
// checks them against the old naked stubs. Must not throw.
#include "features/extras/extras.h"
#include "features/publish/publish.h"
#include "features/string7/string7.h"
#include "features/strings/strings.h"
#include "model/instrument.h"
#include "platform/midhook.h"

extern "C" __declspec(dllexport) uintptr_t g_rsxr_resume_N1 = 0, g_rsxr_resume_N21 = 0;

using RsxrMid::Dword;
using RsxrMid::Push;

// N1 0x5965CA `movzx eax,[eax+0x38]; push ecx; push 1` reads the type-4 string-line request count, N21 0x5965E9
// `movzx ecx,[ecx+0x38]; push eax; push 1` the type-2 ghost-string count. With the native_publish ports a count of 6
// or 7 becomes 8, since RefreshCounts preloads all 8 slots of a guitar. A six-string bass gets 8 too, which leaves two
// spare instances in the pool. Other counts stay. The callback does the movzx and both pushes, so it skips the replay.
// Flags are dead.
namespace {
uint32_t RequestCount(uint32_t count) {
    if (count < 6 || count > 7) {
        return count;
    }

    return g_rsxr_publish_ports ? 8 : count;
}
}  // namespace

extern "C" __declspec(dllexport) void __cdecl Rsxr_Mid_N1(RsxrMid::Context& c) {
    c.eax = RequestCount(*reinterpret_cast<const uint8_t*>(c.eax + 0x38));
    Push(c, c.ecx);
    Push(c, 1);
    c.jump = uint32_t(g_rsxr_resume_N1);
}

extern "C" __declspec(dllexport) void __cdecl Rsxr_Mid_N21(RsxrMid::Context& c) {
    c.ecx = RequestCount(*reinterpret_cast<const uint8_t*>(c.ecx + 0x38));
    Push(c, c.eax);
    Push(c, 1);
    c.jump = uint32_t(g_rsxr_resume_N21);
}

// The extra strings' highlight through the stock section dimming. Runs at song load, full mode. Stock songs have no
// notes on strings 6 and 7, so their masks don't change.
namespace {
constexpr uint8_t kString6 = 6;
}  // namespace

// N13 0x55CE3A is the bound `cmp cl,6; jb loop` of the back-fill loop over strings 0-5, with CL = string, EDI = level
// and ESI = SNG song. After string 5, Rsxr_String7MaskBackfill does the same for bits 6 and 7 before the replay falls
// through. The stock body can't be reused for them, because its `cl >= 6` paths skip the level guard and the OR.
extern "C" __declspec(dllexport) void __cdecl Rsxr_Mid_N13(RsxrMid::Context& c) {
    if (uint8_t(c.ecx) >= kString6) {
        Rsxr_String7MaskBackfill(reinterpret_cast<uint8_t*>(c.esi), c.edi);
    }
}

// Per-frame driver and the string-6 bend targets (issue #16). N5 runs once per guitar per frame, N18 once per frame
// per bending note, so full mode fits the budget. N19 and N20 are light. At every site the x87 stack is empty or its
// live slots are left alone.
extern "C" __declspec(dllexport) uintptr_t g_rsxr_resume_N18 = 0, g_rsxr_resume_N19 = 0, g_rsxr_resume_N20 = 0;
// The sites' stock `jae` targets, where a string 6/7 the stock body can't address goes.
extern "C" __declspec(dllexport) uintptr_t g_rsxr_target_N18 = 0, g_rsxr_target_N19 = 0, g_rsxr_target_N20 = 0;

namespace {
constexpr uint8_t kNoFret = 0xFF;
constexpr uint32_t kBend = 0;  // Rsxr_String7BendTarget kind

constexpr uint8_t kStockSlots = 6;  // the stock arrays (+4 main, +0x1C ghost) hold six strings

uint8_t StockCount(uint32_t info) {
    return *reinterpret_cast<const uint8_t*>(info + rsxr::kInfoStrings);
}

// The stock bound `cmp <string>,[info+0x0B]; jae` lets the string through and the stock body can address it.
bool InStockRange(uint8_t string, uint32_t info) {
    return string < kStockSlots && string < StockCount(info);
}

// The stock bound lets the string through but the stock arrays don't hold it. With C-lite +0x0B is the build count,
// so the stock body would index past the six main slots. It must go to the stock target.
bool PastStockSlots(uint8_t string, uint32_t info) {
    return string >= kStockSlots && string < StockCount(info);
}

// The native object of added string 6 or 7, or nullptr. String 6 goes through Rsxr_String7BendTarget for its logs
// and the emulator oracle. String 7 asks the native strings directly.
uint8_t* AddedString(uint32_t gs, uint8_t s) {
    if (s != 7 || !gs) {
        return nullptr;
    }

    return RsxrGs_Active(reinterpret_cast<uint8_t*>(uintptr_t(gs)), 7, false);
}

// The added-string path of N18, with AL = string, ESI = info, ECX = GuitarStrings, DL = fret. For string 6 or 7 with
// a fret, ECX gets its native object, EDX the string, EAX the join address, and it jumps to `join`. A string 6/7 past
// the stock slots without that path goes to `reject`. Anything else runs the replay `cmp al,[esi+0x0B]; jae`.
void BendAdded(RsxrMid::Context& c, uint32_t amountAt, uint32_t join, uintptr_t reject) {
    const uint8_t s = uint8_t(c.eax);

    if (InStockRange(s, c.esi)) {
        return;
    }

    const bool fret = uint8_t(c.edx) != kNoFret;
    uint8_t* const obj =
        !fret    ? nullptr
        : s == 6 ? Rsxr_String7BendTarget(reinterpret_cast<void*>(c.ecx), kBend, uint8_t(c.edx), Dword(amountAt))
                 : AddedString(c.ecx, s);

    if (!obj) {
        if (PastStockSlots(s, c.esi)) {
            c.jump = uint32_t(reject);
        }
        return;
    }

    c.ecx = uint32_t(reinterpret_cast<uintptr_t>(obj));
    c.edx = s;
    c.jump = join;
    c.eax = join;
}

// The added-string path of N19 and N20 (a release). Joins at `join` with the native string 6 or 7 in `reg`. A string
// 6/7 past the stock slots without one goes to `reject`. Anything else runs the replay.
void ReleaseAdded(RsxrMid::Context& c, uint8_t string, uint32_t info, uint32_t gs, uint32_t& reg, uint32_t join,
                  uintptr_t reject) {
    if (InStockRange(string, info)) {
        return;
    }

    const uint32_t obj = uint32_t(reinterpret_cast<uintptr_t>(
        string == 6 ? Rsxr_String7BendObject(reinterpret_cast<void*>(gs), 0) : AddedString(gs, string)));

    if (obj) {
        reg = obj;
        c.jump = join;
    } else if (PastStockSlots(string, info)) {
        c.jump = uint32_t(reject);
    }
}
}  // namespace

// N5 0x592AD4 in Rnd_Guitar_Update, EBX = Rnd_Guitar. Also the target of the `je` when GuitarStrings is null. Runs
// Rsxr_GuitarFrame, then the replay `mov eax,[ebx+0x18]; test eax,eax`. Full mode, since the drivers use x87 and SSE.
extern "C" __declspec(dllexport) void __cdecl Rsxr_Mid_N5(RsxrMid::Context& c) {
    if (RsxrDiag_On()) {
        RsxrDiag_FlushNoteHeads();  // every frame, even when diagnostics started off
    }
    const RsxrMid::GameFcw fcw(c);  // game code runs below with the game's x87 control word

    Rsxr_GuitarFrame(reinterpret_cast<uint8_t*>(c.ebx));
}

// N18 0x7E3FFA in the note update 0x7E3700, single-note bend `cmp al,[esi+0x0B]; jae`. String 6/7 joins at the stock
// `cmp [ecx+4],0` (resume + 0x10), so Rnd_GuitarString_SetBend plays its `bendup_NN` on the native string. Flags dead.
extern "C" __declspec(dllexport) void __cdecl Rsxr_Mid_N18(RsxrMid::Context& c) {
    BendAdded(c, c.ebp - 0x64, uint32_t(g_rsxr_resume_N18) + 0x10, g_rsxr_target_N18);
}

// N19 0x7E4059 (bend release) and N20 0x7E43DB (release of a bend note when it ends, ST0 live), `cmp al,[edx+0x0B];
// jae`. String 6/7 with a native object sets EAX to it and joins at `cmp byte [eax+0xBD],0xFF` (resume + 7). Light.
extern "C" __declspec(dllexport) void __cdecl Rsxr_Mid_N19(RsxrMid::Context& c) {
    ReleaseAdded(c, uint8_t(c.eax), c.edx, c.ecx, c.eax, uint32_t(g_rsxr_resume_N19) + 7, g_rsxr_target_N19);
}

extern "C" __declspec(dllexport) void __cdecl Rsxr_Mid_N20(RsxrMid::Context& c) {
    ReleaseAdded(c, uint8_t(c.eax), c.edx, c.ecx, c.eax, uint32_t(g_rsxr_resume_N20) + 7, g_rsxr_target_N20);
}
