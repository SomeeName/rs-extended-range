#pragma once
#include "model/slots.h"
#include "platform/midhook.h"
#include <cstdint>

struct RsxrHookTable;
// The native FretGrid hooks (group Fretgrid): the FGR<va> layout sites, FGHK and FGCT.
extern const RsxrHookTable kRsxrFretgridHooks;

// Native capacity-8 Rnd_FretGrid, always on with the native 7-string unit.
// Layout, for every FretGrid of the process:
//   cells   +4          26 rows of 4 + 8 * 0x4C = 0x264 (stock 0x1CC). Row byte 0 = row valid. Cell s at
//                       row + 4 + s * 0x4C: +0 valid, +4 three local vec3, +0x28 three world vec3
//   wires   +0x72A0     26 rows of 0xA0 + 8 * 0x30 = 0x220 (stock +0x2EC0, 0x1C0). Strings 6/7 start empty
//   tail    +0x5C40..   unchanged. Owner size 0xA9E0 (stock 0x72A0), allocation and free
// The edits are in-place byte patches from tools/gen_fretgrid.py. They leave the string count at InstrumentInfo
// +0xB alone.
// The publication ports (PUBGB, features/publish) fill the local points of cells 6/7 with FillExtraCells.

extern "C" {
// The native FretGrid is on. Set before any site is patched, cleared when the layout can't be written.
__declspec(dllexport) extern uintptr_t g_rsxr_native_fretgrid;
// The row stride of a FretGrid cell row, 0x1CC stock or 0x264 native. Read by the R1 stub and the C++ readers.
__declspec(dllexport) extern uintptr_t g_rsxr_fg_row;
// FGHK - mid-hook at the Rnd_Guitar per-frame update 0x592AC0, [esp+4] = guitar.
__declspec(dllexport) void __cdecl Rsxr_Mid_FGHK(RsxrMid::Context& c);
// FGCT - mid-hook after the FretGrid ctor in the guitar ctor 0x59267B, eax = grid, esi = guitar. Registers native
// grids.
__declspec(dllexport) void __cdecl Rsxr_Mid_FGCT(RsxrMid::Context& c);
}

namespace rsxrfg {
constexpr uint32_t kCellsOff = 4, kCell = 0x4C, kFrets = 26, kCapacity = rsxr::kStringCapacity, kStock = 6;
constexpr uint32_t kRowStock = kCellsOff + kStock * kCell, kRowNative = kCellsOff + kCapacity * kCell;
static_assert(kRowStock == 0x1CC, "stock fret grid row");
constexpr uint32_t kWireRowStock = 0xA0 + kStock * 0x30, kWireRowNative = 0xA0 + kCapacity * 0x30;
constexpr uint32_t kWireBaseStock = 0x2EC0, kWireBaseNative = 0x72A0;  // native wire rows go behind the stock owner
constexpr uint32_t kSizeStock = 0x72A0, kSizeNative = kWireBaseNative + kFrets * kWireRowNative;
static_assert(kWireRowStock == 0x1C0, "stock fret-wire row");
static_assert(kCellsOff + kFrets * kRowNative <= kWireBaseStock + kFrets * kWireRowStock, "native cell rows fit");
static_assert(kCapacity != 8 || (kRowNative == 0x264 && kWireRowNative == 0x220 && kSizeNative == 0xA9E0),
              "fret grid layout the byte patches use at capacity 8");
constexpr uint32_t kCellLocal = 4, kCellWorld = 0x28;
constexpr uint32_t kCellLocalFloats = (kCellWorld - kCellLocal) / 4;  // the local transform floats before the world one

// Sets the switch and the stride variable at startup and in tests.
void Configure(bool native);
// The switch is on but the layout is not written yet. The stride stays stock until OnGuitarUpdate writes the sites.
void ConfigureDeferred(bool native);
// Startup writes the resolved FGR sites and restores them on failure. Retry means the thread freeze timed out and
// nothing was written. OnGuitarUpdate retries after kApplyRetryMs, kApplyAttempts times, and the last one is final.
enum class ApplyResult { Applied, Failed, Retry };
using ApplyFn = ApplyResult (*)(bool lastAttempt);
constexpr unsigned kApplyAttempts = 5, kApplyRetryMs = 1000;
// Until it is called, OnGuitarUpdate does nothing (FGHK can run before startup finishes the batch).
void SetDeferredApply(ApplyFn apply);
// True while native_fretgrid is on and the deferred layout is still to be written (not failed).
bool LayoutPending();
// Pure migration for tests: builds native grid `fresh` from a stock-size one. Strings 6/7 stay as constructed.
void MigrateGrid(const uint8_t* old, uint8_t* fresh);
// Native-grid registry. Stock-size blocks cannot be sized because the game's allocator is not the CRT's, so a grid
// counts as native only if it was built after the layout write or migrated. An entry stays until ForgetGuitar drops the
// grids of a destroyed guitar. Fixed capacity: exhaustion disables migration, and updates must then skip unregistered
// grids. Nothing here can throw.
constexpr unsigned kRegistryCapacity = 256;
void ResetRegistry() noexcept;
// `guitar` owns the grid. False: not registered (fail-safe: migration is off).
bool MarkNative(const uint8_t* grid, const uint8_t* guitar) noexcept;
void ForgetGuitar(const uint8_t* guitar) noexcept;  // the guitar was destroyed, and its grid with it
bool IsNative(const uint8_t* grid) noexcept;        // registered native layout, even after a failure
bool NeedsMigration(const uint8_t* grid) noexcept;  // non-null and not registered (false after a failure)
unsigned RegistrySize() noexcept;
bool RegistryFailed() noexcept;
void DisableMigration() noexcept;
void InjectRegistryFailure(bool on) noexcept;  // tests only
// FGCT: registers once the layout is written.
void OnGridCreated(const uint8_t* grid, const uint8_t* guitar) noexcept;
// Runs at each guitar update on the game thread. The first call writes the deferred FGR sites and the stride.
// Each guitar whose FretGrid is not registered native gets a native one, once. False means FGHK must skip the update.
bool OnGuitarUpdate(uint8_t* guitar);
// Tests: replace the game allocator/constructor boundary; null restores each game function.
void SetGridAllocatorForTests(void* (*allocate)(uint32_t), void* (*construct)(void*), void (*free)(void*, uint32_t));
// Tests: replace the millisecond clock of the deferred-write retry (GetTickCount); null restores it.
void SetTickSourceForTests(uint32_t (*tick)());

inline uint32_t RowStride() {
    return static_cast<uint32_t>(g_rsxr_fg_row);
}

// Pure: the native-layout cell s of fret row f (grid = the FretGrid base).
inline uint8_t* Cell(uint8_t* grid, uint32_t f, uint32_t s) {
    return grid + kCellsOff + f * kRowNative + 4 + s * kCell;
}

// Pure: the local points of cells 6/7 of the first `frets` rows (native layout), cell6 = 2 * cell0 - cell1 and
// cell7 = 3 * cell0 - 2 * cell1. Only rows whose cells 0 and 1 are valid. Returns the rows filled.
int FillExtraCells(uint8_t* grid, uint32_t frets);
}  // namespace rsxrfg

// At startup, before any site is patched, turns the native FretGrid on with the deferred layout write.
void RsxrFg_Configure();
