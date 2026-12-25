// SF1 drops the T8 and C8 arrays when a song is freed. It is a call site at 0x558686 in the SNG_Song scalar deleting
// destructor 0x558680 (ESI = this), which calls the destructor body 0x5586C0. The callback drops the arrays and jumps
// to the callee with the game's stack. Full mode, because RsxrNs_OnSongFree logs and the destructor also runs on
// loader threads.
#include "features/nslot/nslot.h"
#include "platform/midhook.h"
#include <cstdint>

extern "C" {
__declspec(dllexport) uintptr_t g_rsxr_target_SF1 = 0;

__declspec(dllexport) void __cdecl Rsxr_Mid_SF1(RsxrMid::Context& c) {
    const RsxrMid::GameFcw fcw(c);  // game code runs below: the game's x87 control word

    RsxrNs_OnSongFree(reinterpret_cast<void*>(c.esi));
}
}
