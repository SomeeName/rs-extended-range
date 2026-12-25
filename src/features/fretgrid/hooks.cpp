// Game glue for the native FretGrid. It writes the deferred layout, replaces grids and runs FGHK and FGCT.
#include "features/colours/colours.h"
#include "features/fretgrid/fretgrid.h"
#include "model/instrument.h"
#include "platform/build.h"
#include "platform/log.h"
#include "platform/seh.h"
#include <windows.h>

extern "C" {
__declspec(dllexport) uintptr_t g_rsxr_native_fretgrid = 0;
__declspec(dllexport) uintptr_t g_rsxr_fg_row = 0x1CC;
}

namespace rsxrfg {
void Configure(bool native) {
    g_rsxr_native_fretgrid = native ? 1 : 0;
    g_rsxr_fg_row = native ? kRowNative : kRowStock;
}

void ConfigureDeferred(bool native) {
    g_rsxr_native_fretgrid = native ? 1 : 0;
    g_rsxr_fg_row = kRowStock;
}
}  // namespace rsxrfg

void RsxrFg_Configure() {
    rsxrfg::ConfigureDeferred(true);
}

namespace rsxrfg {

namespace {
ApplyFn g_apply = nullptr;
bool g_applied = false, g_failed = false;
unsigned g_attempts = 0;  // deferred writes tried
DWORD g_retryAt = 0;      // Now() of the next try after a Retry
// Set last by SetDeferredApply once startup has the deferred sites. The game thread can reach OnGuitarUpdate before
// that and must wait. CONFIRMED in A_try3_stuck.log, where an early update turned native_fretgrid off and stalled.
volatile long g_ready = 0;
int g_migrated = 0;
// Faults in OnGuitarUpdate after the layout write. After kMigrateFaults, guitar updates stay skipped, because the
// stride variable alone cannot undo the layout patches and other guitars may already have native grids.
constexpr int kMigrateFaults = 3;
int g_migrateFaults = 0;

// Game allocator: operator new 0x8F9D40 (cdecl size, flags), constructor 0x58F090 (stdcall this, returns this),
// sized free through the allocator object 0x91FFA0 (vtable +8: ecx = allocator, stack ptr, 3, size; ret 0Ch).
RSXR_GAME_VAR(g_gameNew, 0x8F9D40);
RSXR_GAME_VAR(g_gameCtor, 0x58F090);
RSXR_GAME_VAR(g_gameAllocator, 0x91FFA0);

void* GameNew(uint32_t nbytes) {
    void* r;

    __asm {
        push 0
        push nbytes
        mov eax, dword ptr g_gameNew
        call eax
        add esp, 8
        mov r, eax
    }

    return r;
}

void* GameCtor(void* mem) {
    void* r;

    __asm {
        push mem
        mov eax, dword ptr g_gameCtor
        call eax
        mov r, eax
    }

    return r;
}

void GameFree(void* p, uint32_t nbytes) {
    __asm {
        mov eax, dword ptr g_gameAllocator
        call eax
        mov ecx, dword ptr [eax]
        mov eax, dword ptr [ecx]
        mov edx, dword ptr [eax + 8]
        push nbytes
        push 3
        push p
        call edx
    }
}

void* (*g_allocate)(uint32_t) = GameNew;
void* (*g_construct)(void*) = GameCtor;
void (*g_free)(void*, uint32_t) = GameFree;
uint32_t (*g_tick)() = nullptr;  // SetTickSourceForTests; null = GetTickCount

uint32_t Now() {
    return g_tick ? g_tick() : GetTickCount();
}

}  // namespace

void SetGridAllocatorForTests(void* (*allocate)(uint32_t), void* (*construct)(void*), void (*free)(void*, uint32_t)) {
    g_allocate = allocate ? allocate : GameNew;
    g_construct = construct ? construct : GameCtor;
    g_free = free ? free : GameFree;
}

void SetTickSourceForTests(uint32_t (*tick)()) {
    g_tick = tick;
}

void OnGridCreated(const uint8_t* grid, const uint8_t* guitar) noexcept {
    if (!g_applied || g_failed) {
        return;
    }

    if (!MarkNative(grid, guitar)) {
        // Safe policy: an unregistered native grid would be migrated as if stock-size. Never migrate again.
        DisableMigration();
        RsxrLog("fretgrid: registering native grid %p failed - migration disabled", grid);
    }
}

void SetDeferredApply(ApplyFn apply) {
    g_apply = apply;
    g_applied = g_failed = false;
    g_attempts = 0;
    g_migrateFaults = 0;
    ResetRegistry();
    _InterlockedExchange(&g_ready, 1);
}

bool LayoutPending() {
    return g_rsxr_native_fretgrid && !g_failed && g_rsxr_fg_row != kRowNative;
}

bool OnGuitarUpdate(uint8_t* guitar) {
    if (g_failed || !guitar || !g_ready) {
        return !g_applied;  // the native patches still need a compatible grid
    }

    __try {
        if (!g_applied) {
            if (!g_apply) {  // the Fretgrid group was disabled at startup
                g_failed = true;
                g_rsxr_native_fretgrid = 0;
                RsxrLog("fretgrid: no deferred sites - native layout off");
                return true;
            }

            if (g_attempts && int(Now() - g_retryAt) < 0) {
                return true;  // the stock layout stays until the next try
            }

            const ApplyResult a = g_apply(g_attempts + 1 >= kApplyAttempts);

            ++g_attempts;

            if (a == ApplyResult::Retry && g_attempts < kApplyAttempts) {
                g_retryAt = Now() + kApplyRetryMs;
                RsxrLog("fretgrid: native layout not written yet (thread freeze timed out) - attempt %u of %u, next "
                        "in %u ms",
                        g_attempts, kApplyAttempts, kApplyRetryMs);
                return true;
            }

            if (a != ApplyResult::Applied) {
                g_failed = true;
                g_rsxr_native_fretgrid = 0;
                RsxrLog("fretgrid: native layout NOT applied (a site could not be written; restored)");
                return true;
            }

            g_applied = true;
            g_rsxr_fg_row = kRowNative;
            RsxrLog("fretgrid: native layout written on the game thread (guitar %p, first update)", guitar);
        }

        uint8_t** slot = reinterpret_cast<uint8_t**>(guitar + rsxr::kGuitarGrid);
        uint8_t* old = *slot;
        if (RegistryFailed() && !IsNative(old)) {
            return false;  // an unregistered grid may still be stock-size
        }

        if (NeedsMigration(old)) {
            uint8_t* fresh = static_cast<uint8_t*>(g_allocate(kSizeNative));
            if (!fresh) {
                return false;
            }

            g_construct(fresh);
            MigrateGrid(old, fresh);
            *slot = fresh;
            MarkNative(fresh, guitar);
            g_free(old, kSizeStock);
            ++g_migrated;
            RsxrLog("fretgrid: guitar %p: stock-size FretGrid %p replaced by native %p (%d so far)", guitar, old, fresh,
                    g_migrated);
        }
    } __except (Rsxr_FaultFilter(GetExceptionCode())) {
        if (!g_applied) {
            RsxrLog("fretgrid: OnGuitarUpdate faulted before the layout switch (guitar %p) - native layout off",
                    guitar);
            g_failed = true;
            g_rsxr_native_fretgrid = 0;
        } else if (++g_migrateFaults < kMigrateFaults) {
            RsxrLog("fretgrid: OnGuitarUpdate faulted (guitar %p, %d of %d) - tried again on the next update", guitar,
                    g_migrateFaults, kMigrateFaults);
        } else {
            RsxrLog("fretgrid: OnGuitarUpdate faulted %d times (guitar %p) - grid migration stopped", kMigrateFaults,
                    guitar);
            g_failed = true;
        }

        return !g_applied;
    }

    return true;
}
}  // namespace rsxrfg

extern "C" __declspec(dllexport) void __cdecl Rsxr_Mid_FGHK(RsxrMid::Context& c) {
    const RsxrMid::GameFcw fcw(c);  // the game's x87 control word for game code

    rsxrcolour::DrainPending();  // a publish requested by another thread
    if (!rsxrfg::OnGuitarUpdate(*reinterpret_cast<uint8_t**>(c.esp + 4))) {
        RsxrMid::Ret(c, 4);  // stdcall(guitar): skip all native grid access
    }
}

extern "C" __declspec(dllexport) void __cdecl Rsxr_Mid_FGCT(RsxrMid::Context& c) {
    // No C++ exception may reach the game's constructor frame. OnGridCreated is noexcept, this is the last guard.
    try {
        rsxrfg::OnGridCreated(RsxrMid::Ptr(c.eax), RsxrMid::Ptr(c.esi));
    } catch (...) {
        rsxrfg::DisableMigration();
    }
}
