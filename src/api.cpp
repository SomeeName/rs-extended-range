// The host interface (include/rsxr_api.h): the paths, the log sink and the start of RSXR. The dinput8 proxy
// (dllmain.cpp) is the first host; docs/PORTING-RSMODS.md describes others.
#include "dinput_wrap.h"
#include "features/console/console.h"
#include "features/extras/extras.h"
#include "host.h"
#include "platform/build.h"
#include "platform/config.h"
#include "platform/log.h"
#include "platform/ntprotect_unhook.h"
#include "rsxr_api.h"
#include "startup.h"
#include "version.h"
#include <windows.h>
#include <cstring>
#include <string>

namespace {
struct HostState {
    std::wstring dir;  // set by RsxrApi_Init before any other thread reads it
    std::wstring ini;
    RsxrApiLogSink sink = nullptr;
    void* sinkUser = nullptr;
    volatile long started = 0;
};

HostState g_host;

// The folder of `mod` with a trailing separator; empty when the path cannot be read in full.
std::wstring FolderOf(HMODULE mod) {
    std::wstring path(32768, L'\0');
    const DWORD n = GetModuleFileNameW(mod, path.data(), DWORD(path.size()));

    if (n == 0 || n >= path.size()) {
        return std::wstring();  // failed or truncated: the ini and log fall back to relative names
    }

    path.resize(n);

    return path.substr(0, path.find_last_of(L"\\/") + 1);
}

std::wstring WithSeparator(const wchar_t* dir) {
    std::wstring s = dir;

    if (!s.empty() && s.back() != L'\\' && s.back() != L'/') {
        s += L'\\';
    }

    return s;
}

bool IsLearnAndPlay() {
    const auto exe = reinterpret_cast<const uint8_t*>(GetModuleHandleW(nullptr));
    const auto nt =
        reinterpret_cast<const IMAGE_NT_HEADERS32*>(exe + reinterpret_cast<const IMAGE_DOS_HEADER*>(exe)->e_lfanew);

    return RsxrBuild_FromChecksum(nt->OptionalHeader.CheckSum) == RsxrBuild::LearnAndPlay;
}

void HostSink(const char* msg) {
    if (g_host.sink) {
        g_host.sink(g_host.sinkUser, msg);
    }
}

DWORD WINAPI Worker(LPVOID) {
    Rsxr_Startup();

    return 0;
}

// The fields of `cfg` that the host's version of RsxrHostConfig has; the rest stay zero.
RsxrHostConfig ReadConfig(const RsxrHostConfig* cfg) {
    RsxrHostConfig c = {};
    const size_t n = cfg->size < sizeof c ? cfg->size : sizeof c;

    memcpy(&c, cfg, n);

    return c;
}
}  // namespace

const std::wstring& Rsxr_ModuleDir() {
    static const std::wstring dir = [] {
        HMODULE self = nullptr;

        GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
                           reinterpret_cast<LPCWSTR>(&Rsxr_ModuleDir), &self);

        return FolderOf(self);
    }();

    return dir;
}

const std::wstring& Rsxr_HostDir() {
    return g_host.dir;
}

const std::wstring& Rsxr_IniPath() {
    return g_host.ini;
}

extern "C" int __cdecl RsxrApi_Init(const RsxrHostConfig* cfg) {
    if (!cfg || cfg->size < sizeof(unsigned int) || _InterlockedExchange(&g_host.started, 1) != 0) {
        return 0;
    }

    const RsxrHostConfig c = ReadConfig(cfg);

    if (c.dir) {
        g_host.dir = WithSeparator(c.dir);
    } else {
        g_host.dir = c.module ? FolderOf(static_cast<HMODULE>(c.module)) : Rsxr_ModuleDir();
    }

    g_host.ini = c.ini_path ? std::wstring(c.ini_path) : RsxrConfig_FindIni(g_host.dir);
    g_host.sink = c.log_sink;
    g_host.sinkUser = c.log_user;

    if (g_host.sink) {
        RsxrLog_SetSink(HostSink);
    }

    const wchar_t* ini = g_host.ini.c_str();

    // [debug] log_redact=0 keeps user, profile path and computer name in the log (our own debugging only).
    // An invalid value keeps redaction on, because the log may be shared. The log is not open yet when the read
    // reports it, so it is logged again below.
    bool redactInvalid = false;

    RsxrLog_Open(g_host.dir + L"rsxr.log",
                 RsxrConfig_ReadInt(L"debug", L"log_redact", 1, ini, 1, 1, &redactInvalid) != 0);
    if (redactInvalid) {
        RsxrLog("config: [debug] log_redact in rsxr.ini is not 0 or 1; keeping the log redacted until fixed");
    }
    if (IsLearnAndPlay()) {
        Rsxr_UnhookNtProtectOnLoad(L"RS_ASIO.dll");  // before RS ASIO loads; see ntprotect_unhook.h
    }

    // Here, not on the worker: the hooks must be in place before the game creates its window.
    RsxrWindow_Install(ini);
    RsxrConsole_Start(ini);  // own thread; [window] console_quickedit_off
    const HANDLE t = CreateThread(nullptr, 0, Worker, nullptr, 0, nullptr);

    if (t) {
        CloseHandle(t);
    }

    return 1;
}

extern "C" void __cdecl RsxrApi_OnDirectInput8(void* directInput8) {
    if (directInput8) {
        RsxrDinput_Wrap(directInput8);
    }
}

extern "C" void __cdecl RsxrApi_Shutdown(void) {
    if (g_host.sink) {
        RsxrLog_SetSink(nullptr);  // takes the log lock, so no line is still on its way to the host
        g_host.sink = nullptr;
    }
}

extern "C" unsigned int __cdecl RsxrApi_ApiVersion(void) {
    return RSXR_API_VERSION;
}

extern "C" const char* __cdecl RsxrApi_Version(void) {
    return RSXR_VERSION;
}
