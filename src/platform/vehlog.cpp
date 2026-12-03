#include "platform/vehlog.h"
#include "platform/log.h"
#include "platform/seh.h"
#include <windows.h>
#include <cstdio>
#include <intrin.h>

extern "C" IMAGE_DOS_HEADER __ImageBase;

namespace {
// Exceptions that are no fault: a thread name for the debugger, a C++ throw, and the packer's breaks and single steps.
constexpr DWORD kThreadNameException = 0x406D1388;
constexpr DWORD kCppException = 0xE06D7363;
constexpr DWORD kBreakpoint = 0x80000003;
constexpr DWORD kSingleStep = 0x80000004;
constexpr DWORD kAccessViolation = 0xC0000005;
// The number of exceptions logged per budget (one budget for the game's image, one for everything else).
constexpr long kLineBudget = 40;
// The stack dwords printed with the registers, and the most dwords that the return address scan reads.
constexpr size_t kStackDump = 12;
constexpr size_t kStackScan = 4096;
// The size of the return address line, and the length after which the scan adds no more entries.
constexpr int kReturnBufSize = 1400;
constexpr int kReturnBufFill = 1300;
// The number of hook faults that are logged; later ones are only counted.
constexpr long kHookFaultsLogged = 20;

// [debug] veh_log=1 (diagnostic): the first exceptions of every thread are logged by a vectored
// handler (it runs before the frame-based handlers and their chain check), then passed on.
volatile long g_vehLines = 0, g_vehGameLines = 0;  // own budget for faults in the game's image (the real crashes)
DWORD g_vehTls = TLS_OUT_OF_INDEXES;               // per thread: VehLog is running (set while it probes memory)
uintptr_t g_gameLo = 0, g_gameHi = 0;              // the game's image (SizeOfImage), set before VehLog is added

// The dwords of this thread's stack from esp up to its base (0: esp is not on it), at most `cap`. A vectored handler
// sees its own faults before its __except does, so VehLog never reads past the stack (it used to read 16 KB above
// esp, faulted at the stack top and recursed).
size_t StackDwords(uintptr_t esp, size_t cap) {
    const NT_TIB* tib = reinterpret_cast<const NT_TIB*>(NtCurrentTeb());
    const uintptr_t lo = reinterpret_cast<uintptr_t>(tib->StackLimit), hi = reinterpret_cast<uintptr_t>(tib->StackBase);

    if (esp < lo || esp >= hi) {
        return 0;
    }

    const size_t n = (hi - esp) / 4;

    return n < cap ? n : cap;
}

LONG VehLogBody(EXCEPTION_POINTERS* ep);

LONG CALLBACK VehLog(EXCEPTION_POINTERS* ep) {
    const DWORD code = ep->ExceptionRecord->ExceptionCode;
    if (code == kThreadNameException || code == kCppException || code == DBG_PRINTEXCEPTION_C || code == kBreakpoint ||
        code == kSingleStep) {
        return EXCEPTION_CONTINUE_SEARCH;  // thread names, C++ throws, the packer's break / single steps
    }

    const DWORD lastError = GetLastError();

    if (g_vehTls == TLS_OUT_OF_INDEXES || TlsGetValue(g_vehTls)) {
        SetLastError(lastError);
        return EXCEPTION_CONTINUE_SEARCH;  // a fault of VehLog's own probes: its __except handles it, no recursion
    }

    TlsSetValue(g_vehTls, reinterpret_cast<void*>(1));
    const LONG r = VehLogBody(ep);

    TlsSetValue(g_vehTls, nullptr);
    SetLastError(lastError);

    return r;
}

LONG VehLogBody(EXCEPTION_POINTERS* ep) {
    const DWORD code = ep->ExceptionRecord->ExceptionCode;
    const uintptr_t at = reinterpret_cast<uintptr_t>(ep->ExceptionRecord->ExceptionAddress);
    const bool inGame = at >= g_gameLo && at < g_gameHi;
    if (_InterlockedIncrement(&(inGame ? g_vehGameLines : g_vehLines)) > kLineBudget) {
        return EXCEPTION_CONTINUE_SEARCH;
    }

    const CONTEXT* c = ep->ContextRecord;
    uint32_t st[kStackDump] = {};
    const size_t top = StackDwords(c->Esp, kStackDump);

    __try {
        for (size_t i = 0; i < top; ++i) {
            st[i] = reinterpret_cast<const uint32_t*>(c->Esp)[i];
        }
    } __except (Rsxr_FaultFilter(GetExceptionCode())) {
    }

    RsxrLog("veh: thread %lu code %08lX at %08lX (info %08lX %08lX) eax %08lX ebx %08lX ecx %08lX edx %08lX esi %08lX "
            "edi %08lX ebp %08lX esp %08lX | %08X %08X %08X %08X %08X %08X %08X %08X %08X %08X %08X %08X",
            GetCurrentThreadId(), code, reinterpret_cast<unsigned long>(ep->ExceptionRecord->ExceptionAddress),
            ep->ExceptionRecord->NumberParameters > 0
                ? static_cast<unsigned long>(ep->ExceptionRecord->ExceptionInformation[0])
                : 0ul,
            ep->ExceptionRecord->NumberParameters > 1
                ? static_cast<unsigned long>(ep->ExceptionRecord->ExceptionInformation[1])
                : 0ul,
            c->Eax, c->Ebx, c->Ecx, c->Edx, c->Esi, c->Edi, c->Ebp, c->Esp, st[0], st[1], st[2], st[3], st[4], st[5],
            st[6], st[7], st[8], st[9], st[10], st[11]);

    if (code == kAccessViolation) {
        // Stack walk by scan: every dword above ESP that points just behind a call instruction (E8 rel32,
        // FF /2 with a 2, 3 or 6 byte operand) in an executable module: the return addresses, as module+offset.
        char buf[kReturnBufSize];
        int n = 0;
        const uintptr_t self = reinterpret_cast<uintptr_t>(&__ImageBase);

        const size_t words = StackDwords(c->Esp, kStackScan);

        __try {
            for (size_t i = 0; i < words && n < kReturnBufFill; ++i) {
                const uint32_t v = reinterpret_cast<const uint32_t*>(c->Esp)[i];
                HMODULE m = nullptr;
                if (v < 0x10000 || !GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS |
                                                           GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
                                                       reinterpret_cast<LPCWSTR>(uintptr_t(v)), &m)) {
                    continue;
                }

                const uint8_t* p = reinterpret_cast<const uint8_t*>(uintptr_t(v));
                bool call = false;

                if (v - reinterpret_cast<uintptr_t>(m) < 0x1000) {
                    continue;  // the PE header page: no call before it (and p[-6] could leave the image)
                }

                __try {
                    call = p[-5] == 0xE8 || (p[-2] == 0xFF && (p[-1] & 0x38) == 0x10) ||
                           (p[-3] == 0xFF && (p[-2] & 0x38) == 0x10) || (p[-6] == 0xFF && (p[-5] & 0x38) == 0x10);
                } __except (Rsxr_FaultFilter(GetExceptionCode())) {
                }

                if (!call) {
                    continue;
                }

                const uintptr_t base = reinterpret_cast<uintptr_t>(m);
                const char* tag = base == g_gameLo ? "game" : base == self ? "rsxr" : "mod";

                const int k = std::snprintf(buf + n, sizeof buf - size_t(n), " [+%X]%s:%08X", unsigned(i * 4), tag,
                                            unsigned(base == g_gameLo ? v : v - base));

                if (k < 0 || k >= int(sizeof buf) - n) {
                    break;
                }

                n += k;
            }
        } __except (Rsxr_FaultFilter(GetExceptionCode())) {
        }

        buf[n < int(sizeof buf) ? n : int(sizeof buf) - 1] = 0;
        RsxrLog("veh: return addresses (game = absolute, rsxr/mod = offset in the module):%s", buf);
    }

    return EXCEPTION_CONTINUE_SEARCH;
}
}  // namespace

void RsxrVehLog_Start(uintptr_t gameLo, uintptr_t gameHi) {
    g_gameLo = gameLo;
    g_gameHi = gameHi;
    g_vehTls = TlsAlloc();
    // Diagnostic only: VehLog calls RsxrLog, which allocates inside the exception handler.
    AddVectoredExceptionHandler(1, VehLog);
}

void __cdecl RsxrHookFault_Log(uintptr_t callback, unsigned long code, long count) {
    if (count > kHookFaultsLogged) {
        return;
    }

    RsxrLog("hook fault: callback dinput8+%06lX failed with exception %08lX and was skipped; the game went on without "
            "it (fault %ld%s)",
            static_cast<unsigned long>(callback - reinterpret_cast<uintptr_t>(&__ImageBase)), code, count,
            count == kHookFaultsLogged ? ", later faults are only counted" : "");
}
