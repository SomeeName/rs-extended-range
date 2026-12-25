#pragma once
#include "model/slots.h"
#include <cstdint>

struct RsxrHookTable;
// The native next-note grid hooks. The X_SPAWN and X_ADV3 refs in the table count as group Core.
extern const RsxrHookTable kRsxrNextgridHooks;

// Native capacity-8 next-note grid, a member of the native 7-string unit with no ini switch.
// Rnd_NextNoteGrid is the stack object of Rnd_NeckTargets_Update 0x7E4870, with G as its base. Init 0x7AA0B0,
// Set 0x7AA140, Prune 0x7AA1B0. Register 0x7A5D50 only calls Set.
//   +0      pointer[26][26], row 0x68. Strings 6 and 7 already fit.
//   +0xA90  time[6][26], stock only
//   +0xD00  u16 active string count, +0xD02 u16 fret count, +0xD04..0xD1B time-set tree. Stock has the /GS cookie.
//   +0xD1C  native time[8][26], row 0x68, 0x340 bytes. The grid is 0x105C bytes.
// The frame of 0x7E4870 grows from 0xD34 to 0x1074 through NGP. G = ebp-0x1060, locals ebp-0x1064..-0x1074, tree
// header ebp-0x35C, -0x358, -0x34C. Every edit is in place. The stock loops cover the active string count at
// InstrumentInfo +0x0B. With 6 they stop at row 5 and NG9 spawns row 6. Published as 7 or 8, they enumerate rows 6 and
// 7 themselves and NG9 only releases the tree. The chord side of Register 0x7A5D50 then needs PUBNN1 `cmp cx,8`,
// PUBNN3 and PUBNN4 `cmp byte [ebp-6],8`, and 8-string T8 and C8 arrays. Spawn 0x7A56F0 reads the FretGrid cell of each
// string, so publishing 8 needs the native FretGrid.

#include "model/switches.h"  // g_rsxr_native_nextgrid

namespace rsxrng {
constexpr uint32_t kRowBytes = 0x68;  // 26 cells of 4
constexpr uint32_t kCells = 26, kCapacity = rsxr::kStringCapacity, kStock = 6;
constexpr uint32_t kTimeStock = 0xA90, kTimeNative = 0xD1C;
constexpr uint32_t kTimeBytesStock = kStock * kRowBytes, kTimeBytesNative = kCapacity * kRowBytes;  // 0x270, 0x340
constexpr uint32_t kGridStock = 0xD1C, kGridNative = kTimeNative + kTimeBytesNative;                // 0xD1C, 0x105C
constexpr uint32_t kFrameStock = 0xD34, kFrameNative = kFrameStock + (kGridNative - kGridStock);    // 0xD34, 0x1074
constexpr uint32_t kSetEaxBias = kTimeNative / 4;  // NG1: EAX = s*26+f + 0x347, stock `lea edi,[esi+eax*4]`

void Configure(bool native);  // startup and tests

// Pure: the byte offset of time[s][f] from G (native layout).
inline uint32_t TimeOff(uint32_t s, uint32_t f) {
    return kTimeNative + s * kRowBytes + f * 4;
}

// Pure: whether NG1 stores (s, f) at all: native Set accepts 8 strings and 26 frets.
inline bool SetAccepts(uint32_t s, uint32_t f) {
    return s < kCapacity && f < kCells;
}
}  // namespace rsxrng

// Neck targets for string 6, called by NG9. In the stock layout G = ebp-0xD20, set leftmost +0xD0C, size +0xD14.
namespace rsxrneck {
constexpr uint32_t kRow6Ptr = 0x270;   // notePtr[6][0]
constexpr uint32_t kSetHead = 0xD04;   // set header node (end())
constexpr uint32_t kSetBegin = 0xD0C;  // leftmost node (begin())
constexpr uint32_t kSetSize = 0xD14;
constexpr uint32_t kNodeTime = 0x10;  // float key of a set node
constexpr uint32_t kRowCells = 26;
// In the native layout string 6's times are time row 6 at G+0xD1C+6*0x68, and its pointer row is G+0x270.
constexpr uint32_t kNgRow6Time = 0xD1C + 6 * 0x68;
constexpr uint32_t kStockStrings = rsxr::kStockGuitarStrings;
}  // namespace rsxrneck

// Bound from callref sites that are never written. X_SPAWN is Rnd_NeckTarget_Spawn 0x7A56F0, stdcall, 6 args,
// ret 0x18. X_ADV3 is Rnd_TimeSet_Advance3 0x7AA880, which takes ESI = &iterator and clobbers EAX, ECX, EDX.
extern "C" __declspec(dllexport) uintptr_t g_rsxr_fn_spawn;
extern "C" __declspec(dllexport) uintptr_t g_rsxr_fn_adv3;

extern "C" {
// Called by NG9. Prunes row 6 like Prune 0x7AA1B0 does rows 0-5 and spawns every live cell. Returns the first fret
// >= 1 it spawned, else -1, also when row 6 is empty or the stock loops cover it. No Win32 calls, no exceptions.
__declspec(dllexport) int __cdecl Rsxr_NeckRow6N(uint8_t* grid, void* self, uint32_t dtBits, uint32_t tBits,
                                                 uint32_t fretCount, uint32_t stringCount);
// "neck: ..." log line, once per song (reset by RsxrNeck_ResetLog from song setup).
__declspec(dllexport) void __cdecl Rsxr_NeckLog(int fret);
}
void RsxrNeck_ResetLog();
