#include "platform/ntprotect_unhook.h"
#include "platform/log.h"
#include "platform/protect.h"
#include <cstdint>
#include <cstring>
#include <winternl.h>

namespace {
struct LdrDllLoaded {
    ULONG flags;
    const UNICODE_STRING* fullName;
    const UNICODE_STRING* baseName;
    PVOID base;
    ULONG size;
};

using LdrNotify = VOID(CALLBACK*)(ULONG reason, const LdrDllLoaded* data, PVOID context);
using LdrRegister = NTSTATUS(NTAPI*)(ULONG flags, LdrNotify fn, PVOID context, PVOID* cookie);
constexpr ULONG kLoaded = 1;

const wchar_t* g_name = nullptr;
DWORD g_ssn = 0;
volatile LONG g_done = 0;

FARPROC NtdllExport(const char* name) {
    const HMODULE ntdll = GetModuleHandleW(L"ntdll.dll");

    return ntdll ? GetProcAddress(ntdll, name) : nullptr;
}

// Swaps the first 5 bytes in one 8-byte exchange, so no thread can run half a jump.
void Unhook() {
    auto* fn = reinterpret_cast<uint8_t*>(NtdllExport("NtProtectVirtualMemory"));

    if (!fn || (reinterpret_cast<uintptr_t>(fn) & 7) != 0) {
        RsxrLog("rs asio: NtProtectVirtualMemory not found or not aligned - left as it is");
        return;
    }

    if (fn[0] != 0xE9 || fn[5] != 0xBA) {
        RsxrLog("rs asio: NtProtectVirtualMemory is not redirected (%02X) - nothing to do", fn[0]);
        return;
    }

    DWORD old = 0;

    if (!Rsxr_Protect(fn, 8, PAGE_EXECUTE_READWRITE, &old)) {
        RsxrLog("rs asio: could not make NtProtectVirtualMemory writable - RS ASIO may fail to patch the game");
        return;
    }

    auto* slot = reinterpret_cast<volatile LONG64*>(fn);
    const LONG64 cur = *slot;
    LONG64 want = cur;
    uint8_t* w = reinterpret_cast<uint8_t*>(&want);

    w[0] = 0xB8;
    std::memcpy(w + 1, &g_ssn, 4);
    const bool ok = InterlockedCompareExchange64(slot, want, cur) == cur;

    Rsxr_Protect(fn, 8, old, &old);
    FlushInstructionCache(GetCurrentProcess(), fn, 8);
    RsxrLog("rs asio: %s VMProtect's jump in NtProtectVirtualMemory (syscall %lX) so RS ASIO can patch the game",
            ok ? "removed" : "could not remove", g_ssn);
}

VOID CALLBACK OnLoad(ULONG reason, const LdrDllLoaded* data, PVOID) {
    if (reason != kLoaded || !data || !data->baseName || InterlockedCompareExchange(&g_done, 0, 0)) {
        return;
    }

    const UNICODE_STRING& n = *data->baseName;

    if (CompareStringOrdinal(n.Buffer, n.Length / 2, g_name, -1, TRUE) == CSTR_EQUAL &&
        InterlockedExchange(&g_done, 1) == 0) {
        Unhook();
    }
}
}  // namespace

void Rsxr_UnhookNtProtectOnLoad(const wchar_t* dllName) {
    g_name = dllName;
    g_ssn = Rsxr_ProtectSyscallNumber();
    const auto reg = reinterpret_cast<LdrRegister>(NtdllExport("LdrRegisterDllNotification"));
    PVOID cookie = nullptr;

    if (!g_ssn || !reg || reg(0, OnLoad, nullptr, &cookie) < 0) {
        RsxrLog("rs asio: no DLL-load notification - RS ASIO may fail to patch the Learn & Play build");
    }
}
