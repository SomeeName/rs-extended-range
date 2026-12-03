// The Wrap placement's entry (ARCHITECTURE.md section 14 "Wrap placement"): the callee runs as a subroutine on copies
// of its stack arguments between an optional before and an after callback, so both see the caller's own arguments.
#include "platform/midhook.h"
#include "platform/midhook_emit.h"

using RsxrMidEmit::Writer;

extern "C" size_t __cdecl RsxrMid_BuildWrap(uint8_t* out, size_t capacity, uintptr_t destVa, uintptr_t callee,
                                            const uint8_t* source, uintptr_t sourceVa, size_t length, uintptr_t before,
                                            uintptr_t after, uint32_t args, uint32_t popBytes, uint32_t locals,
                                            int mode) {
    const bool layoutOk = args <= RsxrMid::kWrapMaxArgs && locals <= RsxrMid::kWrapMaxLocals && locals % 4 == 0 &&
                          (popBytes == 0 || popBytes == 4 * args);
    void (*const thunk)() = RsxrMidEmit::ThunkFor(mode);
    if (!out || !layoutOk || (!before && !after) || (!callee && !source) || !thunk) {
        return 0;
    }

    Writer w{out, capacity, destVa};

    w.Bytes({0x52, 0x51, 0x50, 0x6a, 0x00});  // push edx; push ecx; push eax; push 0 (RsxrMid::WrapFrame)
    w.LeaEsp(-int32_t(locals));
    w.Callback(before, thunk);

    // The copies, last argument first: every push moves ESP by 4, so the same displacement reaches the next one.
    for (uint32_t i = 0; i < args; ++i) {
        w.PushStackDword(locals + 16 + 4 * args);
    }

    const size_t call = w.n;

    w.Rel32(0xe8, callee);  // a function entry's replay is patched in below

    if (!popBytes) {
        w.LeaEsp(int32_t(4 * args));
    }

    w.Callback(after, thunk);
    w.LeaEsp(int32_t(locals + 16));

    if (popBytes) {
        w.Bytes({0xc2, uint8_t(popBytes), uint8_t(popBytes >> 8)});
    } else {
        w.Bytes({0xc3});
    }

    if (w.failed || callee) {
        return w.failed ? 0 : w.n;
    }

    // A function entry: the callee is the relocated prologue and a jump to the rest of the function.
    const uintptr_t replay = w.Here();
    const size_t moved =
        capacity < w.n + 5 ? 0 : RsxrMid_Relocate(out + w.n, capacity - w.n - 5, source, sourceVa, length, replay);
    if (!moved) {
        return 0;
    }

    w.n += moved;
    w.Rel32(0xe9, sourceVa + length);
    RsxrMidEmit::Dword(out + call + 1, uint32_t(replay - (destVa + call + 5)));

    return w.failed ? 0 : w.n;
}
