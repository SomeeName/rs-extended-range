#include "platform/midhook.h"
#include "platform/midhook_decode.h"
#include "platform/midhook_emit.h"
#include "platform/seh.h"
#include <windows.h>
#include <intrin.h>

namespace {
using RsxrMidDecode::Decode;
using RsxrMidDecode::Instruction;
using RsxrMidDecode::ReadDword;
using RsxrMidEmit::Dword;
using RsxrMidEmit::kEntrySize;
using RsxrMidEmit::Writer;
}  // namespace

// endsInRet: the last stolen instruction is a RET, so control never falls through to sourceVa+length.
static size_t RelocateImpl(uint8_t* out, size_t capacity, const uint8_t* source, uintptr_t sourceVa, size_t length,
                           uintptr_t destVa, bool* endsInRet) {
    if (endsInRet) {
        *endsInRet = false;
    }
    if (!out || !source || length < 5 || length > 16) {
        return 0;
    }

    Instruction insns[16];
    size_t count = 0, input = 0, output = 0;

    while (input < length) {
        auto& d = insns[count++];

        d.input = input;
        d.output = output;
        if (!Decode(source + input, length - input, d)) {
            return 0;
        }
        if (d.ret && input + d.size != length) {
            return 0;  // code after a RET in the span is dead / not ours
        }

        input += d.size;
        output += d.emitted;
    }

    if (output > capacity) {
        return 0;
    }

    if (endsInRet) {
        *endsInRet = insns[count - 1].ret;
    }

    for (size_t i = 0; i < count; ++i) {
        const auto& d = insns[i];
        const auto* p = source + d.input;
        auto* q = out + d.output;

        if (!d.relSize) {
            for (size_t j = 0; j < d.size; ++j) {
                q[j] = p[j];
            }

            continue;
        }

        const int32_t rel = d.relSize == 1 ? int8_t(p[d.rel]) : int32_t(ReadDword(p + d.rel));
        uintptr_t target = sourceVa + d.input + d.size + rel;
        // Internal CALLs can materialize EIP through a non-adjacent POP too.
        // This small relocator cannot prove their return-address use safe.
        if (d.op == 0xe8 &&
            (target == sourceVa + d.input + d.size || (target >= sourceVa && target < sourceVa + length))) {
            return 0;
        }

        if (target >= sourceVa && target < sourceVa + length) {
            bool found = false;

            for (size_t j = 0; j < count; ++j) {
                if (target == sourceVa + insns[j].input) {
                    target = destVa + insns[j].output;
                    found = true;
                    break;
                }
            }

            if (!found) {
                return 0;  // branch to middle of stolen instruction
            }
        }

        const bool jcc = d.op == 0x0f || (d.op >= 0x70 && d.op <= 0x7f);

        if (jcc) {
            q[0] = 0x0f;
            q[1] = uint8_t(0x80 | d.condition);
        } else {
            q[0] = d.op == 0xe8 ? 0xe8 : 0xe9;
        }

        Dword(q + (jcc ? 2 : 1), uint32_t(target - (destVa + d.output + d.emitted)));
    }

    return output;
}

extern "C" size_t __cdecl RsxrMid_Relocate(uint8_t* out, size_t capacity, const uint8_t* source, uintptr_t sourceVa,
                                           size_t length, uintptr_t destVa) {
    return RelocateImpl(out, capacity, source, sourceVa, length, destVa, nullptr);
}

using RsxrMidEmit::Entry;

static size_t BuildImpl(uint8_t* out, size_t capacity, const uint8_t* source, uintptr_t sourceVa, size_t length,
                        uintptr_t destVa, uintptr_t callback, void (*thunk)()) {
    constexpr size_t entry = RsxrMidEmit::kEntrySize;
    if (!out || !callback || capacity < entry + 5) {
        return 0;
    }

    bool endsInRet = false;
    const size_t replay =
        RelocateImpl(out + entry, capacity - entry - 5, source, sourceVa, length, destVa + entry, &endsInRet);
    if (!replay) {
        return 0;
    }

    Entry(out, destVa, destVa + entry, callback, thunk);
    // A replayed RET leaves the thunk code for good: no jump back (it would be dead bytes).
    if (endsInRet) {
        return entry + replay;
    }

    Writer w{out, capacity, destVa, entry + replay};

    w.Rel32(0xe9, sourceVa + length);

    return w.n;
}

extern "C" size_t __cdecl RsxrMid_Build(uint8_t* out, size_t capacity, const uint8_t* source, uintptr_t sourceVa,
                                        size_t length, uintptr_t destVa, uintptr_t callback) {
    return BuildImpl(out, capacity, source, sourceVa, length, destVa, callback, &RsxrMid_Thunk);
}

extern "C" size_t __cdecl RsxrMid_BuildLight(uint8_t* out, size_t capacity, const uint8_t* source, uintptr_t sourceVa,
                                             size_t length, uintptr_t destVa, uintptr_t callback) {
    return BuildImpl(out, capacity, source, sourceVa, length, destVa, callback, &RsxrMid_ThunkLight);
}

extern "C" size_t __cdecl RsxrMid_BuildSse(uint8_t* out, size_t capacity, const uint8_t* source, uintptr_t sourceVa,
                                           size_t length, uintptr_t destVa, uintptr_t callback) {
    return BuildImpl(out, capacity, source, sourceVa, length, destVa, callback, &RsxrMid_ThunkSse);
}

// Call site entry (ARCHITECTURE.md section 14, "Call sites"). Before: the game's `call` lands on the entry, the
// continuation is the callee. After: the entry calls the callee itself and continues at the site's return address.
extern "C" size_t __cdecl RsxrMid_BuildCall(uint8_t* out, size_t capacity, uintptr_t sourceVa, uintptr_t callee,
                                            uintptr_t destVa, uintptr_t callback, int mode, int after) {
    const size_t call = after ? 9 : 0;
    void (*const thunk)() = RsxrMidEmit::ThunkFor(mode);
    if (!out || !callee || !callback || !thunk || capacity < call + kEntrySize) {
        return 0;
    }

    // After: drop the game's return address (site + 5, pushed again as the continuation) without touching the flags,
    // then call the callee with the game's arguments directly above its return address.
    if (after) {
        Writer w{out, capacity, destVa};

        w.LeaEsp(4);
        w.Rel32(0xe8, callee);
    }

    Entry(out + call, destVa + call, after ? sourceVa + 5 : callee, callback, thunk);

    return call + kEntrySize;
}

// Call-in entry (ARCHITECTURE.md section 14, "Call-in entries"): the call entry with no callee, its continuation the
// `ret` / `ret N` right after it.
extern "C" size_t __cdecl RsxrMid_BuildCallIn(uint8_t* out, size_t capacity, uintptr_t destVa, uintptr_t callback,
                                              int mode, uint32_t argBytes) {
    const size_t ret = argBytes ? 3 : 1;
    if (capacity < kEntrySize + ret || argBytes > 0xfffc || argBytes % 4 ||
        !RsxrMid_BuildCall(out, capacity, 0, destVa + kEntrySize, destVa, callback, mode, 0)) {
        return 0;
    }

    Writer w{out, capacity, destVa, kEntrySize};

    if (argBytes) {
        w.Bytes({0xc2, uint8_t(argBytes), uint8_t(argBytes >> 8)});
    } else {
        w.Bytes({0xc3});
    }

    return w.n;
}

// RsxrMid_Thunk, RsxrMid_ThunkLight and RsxrMid_ThunkSse, the shared thunks every entry above jumps to, are in
// midhook_thunks.asm. They call the callback through RsxrMid_Guard.

namespace {
volatile long g_faults = 0;
RsxrMidFaultLog g_faultLog = nullptr;

// The fault logger formats and writes a file line, which may use x87 and XMM registers. The light and SSE thunks save
// neither (a full-mode thunk restores its FXSAVE image after the guard), so for them the logger runs between an
// FXSAVE and FXRSTOR of its own. Only on a fault: the normal path never gets here.
__declspec(noinline) void ReportFault(uintptr_t callback, unsigned long code, long n, bool keepFpu) {
    const RsxrMidFaultLog log = g_faultLog;
    alignas(16) unsigned char state[512];

    if (!log) {
        return;
    }

    if (keepFpu) {
        _fxsave(state);
    }

    log(callback, code, n);

    if (keepFpu) {
        _fxrstor(state);
    }
}
}  // namespace

// No FPU or SSE code on this path: the light and SSE thunks run callbacks without saving the x87 state (the copies
// are REP MOVSD, the logger is called through a pointer). A skipped callback leaves nothing behind: the Context comes
// back (so `jump` replays the displaced instructions again), an SSE-mode load is dropped (else the thunk's `fld` would
// come on top of the replayed one) and a full-mode FXSAVE image gets back its control words and x87 registers (the
// St0 edits, midhook.h).
extern "C" void __cdecl RsxrMid_Guard(RsxrMid::Callback callback, RsxrMid::Context* c) {
    constexpr size_t kDwords = sizeof(RsxrMid::Context) / 4;
    constexpr size_t kFpuDwords = 160 / 4;  // FXSAVE: FCW/FSW/FTW/... (32 bytes) and ST0-ST7 (8 x 16 bytes)
    unsigned long saved[kDwords];
    unsigned long savedFpu[kFpuDwords];
    unsigned long code = 0;
    unsigned long* const image = c->fpu && !(c->fpu & 1) ? reinterpret_cast<unsigned long*>(c->fpu) : nullptr;

    __movsd(saved, reinterpret_cast<const unsigned long*>(c), kDwords);

    if (image) {
        __movsd(savedFpu, image, kFpuDwords);
    }

    __try {
        callback(*c);
    } __except (Rsxr_FaultFilter(code = GetExceptionCode())) {
        __movsd(reinterpret_cast<unsigned long*>(c), saved, kDwords);

        if (image) {
            __movsd(image, savedFpu, kFpuDwords);
        } else if (c->fpu & 1) {
            reinterpret_cast<RsxrMid::SseResult*>(c->fpu & ~uint32_t(1))->load = 0;
        }

        const long n = InterlockedIncrement(&g_faults);

        ReportFault(reinterpret_cast<uintptr_t>(callback), code, n, !image);
    }
}

void RsxrMid_SetFaultLog(RsxrMidFaultLog log) {
    g_faultLog = log;
}

long RsxrMid_FaultCount() {
    return g_faults;
}

// The most code one hook may build: its entry, relocated bytes and continuation.
static constexpr size_t kHookCodeSize = 256;

// Hook code is packed into shared 64 KB arenas, because Windows hands out address space in 64 KB steps and one
// allocation per hook would take a whole step each. Arenas are never freed, so hook code stays valid for as long as
// any thread could still run it, also after its Hook is destroyed.
namespace {
constexpr size_t kArenaSize = 0x10000;
uint8_t* g_arena = nullptr;
size_t g_arenaUsed = 0;
SRWLOCK g_arenaLock = SRWLOCK_INIT;

// Room for kHookCodeSize bytes in the current arena, or in a new one when they do not fit. Caller holds the lock.
uint8_t* ArenaSlot() {
    if (!g_arena || g_arenaUsed + kHookCodeSize > kArenaSize) {
        auto* arena =
            static_cast<uint8_t*>(VirtualAlloc(nullptr, kArenaSize, MEM_COMMIT | MEM_RESERVE, PAGE_READWRITE));
        if (!arena) {
            return nullptr;
        }

        g_arena = arena;
        g_arenaUsed = 0;
    }

    return g_arena + g_arenaUsed;
}
}  // namespace

// The target of the `call rel32` (E8) instruction at site, whose bytes start at bytes.
static uintptr_t CallTarget(uintptr_t site, const uint8_t* bytes) {
    return site + 5 + int32_t(ReadDword(bytes + 1));
}

template <class Build>
bool RsxrMid::Hook::Emit(Build build) {
    if (code_) {
        return false;
    }

    AcquireSRWLockExclusive(&g_arenaLock);
    uint8_t* const code = ArenaSlot();
    DWORD old;
    // The slot's pages may already hold other hooks that a thread is running, so they stay executable while this
    // hook is written, and are execute-read again afterwards.
    const bool writable = code && VirtualProtect(code, kHookCodeSize, PAGE_EXECUTE_READWRITE, &old);
    const size_t n = writable ? build(code) : 0;
    const bool sealed = writable && VirtualProtect(code, kHookCodeSize, PAGE_EXECUTE_READ, &old);

    // A rejected build leaves its slot free for the next hook; nothing points into it.
    if (n && sealed) {
        g_arenaUsed += (n + 15) & ~size_t(15);
        FlushInstructionCache(GetCurrentProcess(), code, n);
        code_ = code;
    }

    ReleaseSRWLockExclusive(&g_arenaLock);

    return code_ != nullptr;
}

bool RsxrMid::Hook::Prepare(uintptr_t site, const uint8_t* bytes, size_t length, Callback callback, Mode mode) {
    void (*const thunk)() = RsxrMidEmit::ThunkFor(int(mode));
    if (!thunk) {
        return false;
    }

    return Emit([&](uint8_t* code) {
        return BuildImpl(code, kHookCodeSize, bytes, site, length, uintptr_t(code), uintptr_t(callback), thunk);
    });
}

bool RsxrMid::Hook::PrepareCall(uintptr_t site, const uint8_t* bytes, size_t length, Callback callback, Mode mode,
                                Call placement) {
    if (!bytes || length != 5 || bytes[0] != 0xe8) {
        return false;
    }

    const uintptr_t callee = CallTarget(site, bytes);

    return Emit([&](uint8_t* code) {
        return RsxrMid_BuildCall(code, kHookCodeSize, site, callee, uintptr_t(code), uintptr_t(callback), int(mode),
                                 placement == Call::After);
    });
}

bool RsxrMid::Hook::PrepareCallIn(Callback callback, Mode mode, uint16_t argBytes) {
    return Emit([&](uint8_t* code) {
        return RsxrMid_BuildCallIn(code, kHookCodeSize, uintptr_t(code), uintptr_t(callback), int(mode), argBytes);
    });
}

uintptr_t RsxrMid::CallIn::Entry() {
    if (!hook_.Entry() && !hook_.PrepareCallIn(callback_, mode_, argBytes_)) {
        return 0;
    }

    return hook_.Entry();
}

bool RsxrMid::Hook::PrepareWrap(uintptr_t site, const uint8_t* bytes, size_t length, bool callSite, const Wrap& wrap,
                                Callback before, Callback after, Mode mode) {
    if (!bytes || (callSite && (length != 5 || bytes[0] != 0xe8))) {
        return false;
    }

    const uintptr_t callee = callSite ? CallTarget(site, bytes) : 0;

    return Emit([&](uint8_t* code) {
        return RsxrMid_BuildWrap(code, kHookCodeSize, uintptr_t(code), callee, callSite ? nullptr : bytes, site, length,
                                 uintptr_t(before), uintptr_t(after), wrap.args, wrap.PopBytes(), wrap.locals,
                                 int(mode));
    });
}
