#include "startup_diag.h"
#include "model/status.h"
#include "platform/branch.h"
#include "platform/log.h"
#include "platform/pattern.h"
#include "platform/safecopy.h"
#include "platform/sha256.h"
#include "platform/sites.h"
#include <windows.h>
#include <algorithm>
#include <cwchar>
#include <psapi.h>
#include <string>

namespace {
constexpr size_t kMaxDiagnosedSites = 5;  // each one scans the whole code section
constexpr size_t kCloseShare = 2;         // a close match differs in at most 1/kCloseShare of the pattern's bytes
constexpr size_t kMinShownBytes = 6;      // enough for the longest branch Rsxr_DecodeBranch reads (FF 25 abs32)
constexpr size_t kMaxShownBytes = 12;     // keeps a log line short
constexpr DWORD kPathCapacity = 1024;     // wide characters for a module path

// "E9 12 34 56 78"
std::string Hex(const uint8_t* p, size_t n) {
    static const char kDigits[] = "0123456789ABCDEF";
    std::string s;

    for (size_t i = 0; i < n; ++i) {
        if (i) {
            s += ' ';
        }

        s += kDigits[p[i] >> 4];
        s += kDigits[p[i] & 0xF];
    }

    return s;
}

// The image-relative address, which is the same on every start (Learn & Play loads at a random base).
uintptr_t ExeRelative(uintptr_t va) {
    return va - reinterpret_cast<uintptr_t>(GetModuleHandleW(nullptr));
}

// The device path of the image that contains `address`, or "" when none does. It asks the kernel and takes no loader
// lock. Another mod may suspend this thread while it hooks, and a suspended thread holding the loader lock would stop
// every thread that loads a DLL.
std::wstring MappedFile(const void* address) {
    wchar_t path[kPathCapacity] = {};
    const DWORD len = K32GetMappedFileNameW(GetCurrentProcess(), const_cast<void*>(address), path, kPathCapacity);

    return len && len < kPathCapacity ? std::wstring(path, len) : std::wstring();
}

const wchar_t* FileName(const std::wstring& path) {
    const size_t slash = path.rfind(L'\\');

    return slash == std::wstring::npos ? path.c_str() : path.c_str() + slash + 1;
}

// The file name of the module that contains `va`, or a note when no module does (memory another program allocated).
std::wstring ModuleOf(uintptr_t va) {
    MEMORY_BASIC_INFORMATION mbi{};

    if (!VirtualQuery(reinterpret_cast<const void*>(va), &mbi, sizeof mbi) || mbi.Type != MEM_IMAGE) {
        return L"no module (allocated memory)";
    }

    const std::wstring path = MappedFile(mbi.AllocationBase);

    return path.empty() ? std::wstring(L"an unnamed image") : std::wstring(FileName(path));
}

void LogBranch(const char* id, const uint8_t* p, size_t n, uintptr_t at) {
    const RsxrBranch b = Rsxr_DecodeBranch(p, n, at);
    uintptr_t dest = b.target;

    if (b.kind == RsxrBranchKind::None) {
        return;
    }

    if (b.kind == RsxrBranchKind::JmpIndirect &&
        !Rsxr_SafeCopy(&dest, reinterpret_cast<const void*>(b.target), sizeof dest)) {
        RsxrLog("site diag: %s: %s at exe+%06X, pointer %p unreadable", id, Rsxr_BranchName(b.kind),
                unsigned(ExeRelative(at)), reinterpret_cast<void*>(b.target));
        return;
    }

    RsxrLog("site diag: %s: %s at exe+%06X to %p in %ls", id, Rsxr_BranchName(b.kind), unsigned(ExeRelative(at)),
            reinterpret_cast<void*>(dest), ModuleOf(dest).c_str());
}

// The first fixed pattern byte that differs at the match, or the pattern's size when none does.
size_t FirstDifference(const RsxrPattern& p, const uint8_t* at) {
    for (size_t k = 0; k < p.bytes.size(); ++k) {
        if (!p.wild[k] && at[k] != p.bytes[k]) {
            return k;
        }
    }

    return p.bytes.size();
}

// The Windows folder as a device path, two levels above kernel32's file.
std::wstring WindowsDevicePath() {
    std::wstring path = MappedFile(reinterpret_cast<const void*>(&GetSystemWindowsDirectoryW));

    for (int level = 0; level < 2; ++level) {
        const size_t slash = path.rfind(L'\\');

        path.resize(slash == std::wstring::npos ? 0 : slash);
    }

    return path.empty() ? path : path + L'\\';
}

// Each loaded module outside the Windows folder, which shows other mods. Takes no loader lock.
void LogModules() {
    const std::wstring windows = WindowsDevicePath();
    MEMORY_BASIC_INFORMATION mbi{};

    RsxrLog("modules outside the Windows folder:");

    for (auto at = reinterpret_cast<const uint8_t*>(0); VirtualQuery(at, &mbi, sizeof mbi); at += mbi.RegionSize) {
        if (mbi.Type != MEM_IMAGE || mbi.AllocationBase != mbi.BaseAddress) {
            continue;  // not the first region of an image
        }

        const std::wstring path = MappedFile(mbi.BaseAddress);

        if (path.empty() || (!windows.empty() && _wcsnicmp(path.c_str(), windows.c_str(), windows.size()) == 0)) {
            continue;
        }

        RsxrLog("module: %ls (%ls)", FileName(path), path.c_str());
    }
}

}  // namespace

void RsxrStartupDiag_Site(const RsxrSite& s, const uint8_t* text, size_t size) {
    RsxrPattern p, expect;

    if (!Rsxr_ParsePattern(s.pattern, p) || !Rsxr_ParsePattern(s.expect, expect) ||
        !Rsxr_ApplyRelocs(s, expect.bytes)) {
        RsxrLog("site diag: %s: its table row does not parse", s.id);
        return;
    }

    RsxrClosestMatch m;

    if (!Rsxr_FindClosest(text, size, p, p.bytes.size() / kCloseShare, m)) {
        RsxrLog("site diag: %s: no place in the game code is close to its pattern", s.id);
        return;
    }

    const uintptr_t site = reinterpret_cast<uintptr_t>(text) + m.offset + size_t(s.offset);
    const size_t want = std::min(std::max(expect.bytes.size(), kMinShownBytes), kMaxShownBytes);
    uint8_t found[kMaxShownBytes] = {};
    const size_t shown = std::min(expect.bytes.size(), want);

    if (!Rsxr_SafeCopy(found, reinterpret_cast<const void*>(site), want)) {
        RsxrLog("site diag: %s: closest match at exe+%06X is unreadable", s.id, unsigned(ExeRelative(site)));
        return;
    }

    RsxrLog("site diag: %s: closest match at exe+%06X (%u of %u pattern bytes differ), found %s, expected %s", s.id,
            unsigned(ExeRelative(site)), unsigned(m.mismatches), unsigned(m.fixed), Hex(found, shown).c_str(),
            Hex(expect.bytes.data(), shown).c_str());
    LogBranch(s.id, found, want, site);

    // A detour often starts before the site, at the first byte the other program changed.
    const size_t diff = FirstDifference(p, text + m.offset);
    const uintptr_t at = reinterpret_cast<uintptr_t>(text) + m.offset + diff;
    uint8_t there[kMinShownBytes] = {};

    if (diff < p.bytes.size() && at != site && Rsxr_SafeCopy(there, reinterpret_cast<const void*>(at), sizeof there)) {
        LogBranch(s.id, there, sizeof there, at);
    }
}

namespace {
struct FailedSitesJob {
    std::vector<const RsxrSite*> failed;
    uintptr_t textVa;
    size_t textSize;
};

void RunFailedSites(const FailedSitesJob& job) {
    const auto* text = reinterpret_cast<const uint8_t*>(job.textVa);

    for (size_t i = 0; i < job.failed.size() && i < kMaxDiagnosedSites; ++i) {
        RsxrStartupDiag_Site(*job.failed[i], text, job.textSize);
    }

    if (job.failed.size() > kMaxDiagnosedSites) {
        RsxrLog("site diag: %u more failed sites not shown", unsigned(job.failed.size() - kMaxDiagnosedSites));
    }

    LogModules();
}

DWORD WINAPI FailedSitesThread(void* param) {
    const FailedSitesJob* job = static_cast<FailedSitesJob*>(param);

    RunFailedSites(*job);
    delete job;

    return 0;
}

DWORD WINAPI CheckExeThread(void* param) {
    const RsxrBuild build = RsxrBuild(reinterpret_cast<uintptr_t>(param));
    const RsxrSha256* known = RsxrBuild_KnownExeSha256(build);
    wchar_t path[kPathCapacity] = {};
    RsxrSha256 hash;
    const DWORD len = GetModuleFileNameW(nullptr, path, kPathCapacity);

    if (!len || len >= kPathCapacity || !Rsxr_Sha256File(path, hash)) {
        RsxrLog("exe check: the game exe could not be read (error %lu)", GetLastError());
        RsxrStatus_SetExeCheck(false, false);
        return 0;
    }

    char hex[kRsxrSha256HexSize] = {};

    Rsxr_Sha256Hex(hash, hex);

    if (!known) {
        RsxrLog("exe check: SHA-256 %s (no known hash for this build)", hex);
        RsxrStatus_SetExeCheck(false, false);
        return 0;
    }

    const bool matches = Rsxr_Sha256Equal(hash, *known);

    RsxrStatus_SetExeCheck(true, matches);

    if (matches) {
        RsxrLog("exe check: SHA-256 %s, the unmodified %s exe", hex, RsxrBuild_Name(build));
        return 0;
    }

    char want[kRsxrSha256HexSize] = {};

    Rsxr_Sha256Hex(*known, want);
    RsxrLog("exe check: SHA-256 %s differs from the %s exe Steam installs (%s)", hex, RsxrBuild_Name(build), want);
    RsxrLog("exe check: the game exe is modified or damaged. Verify the game files in Steam (Properties > Installed "
            "Files > Verify integrity of game files) and restart the PC.");

    return 0;
}
}  // namespace

void RsxrStartupDiag_CheckExe(RsxrBuild build) {
    const HANDLE t = CreateThread(nullptr, 0, &CheckExeThread, reinterpret_cast<void*>(uintptr_t(build)), 0, nullptr);

    if (!t) {
        RsxrLog("exe check: not started (error %lu)", GetLastError());
        return;
    }

    SetThreadPriority(t, THREAD_PRIORITY_BELOW_NORMAL);  // patching comes first
    CloseHandle(t);
}

void RsxrStartupDiag_FailedSites(const std::vector<const RsxrSite*>& failed, uintptr_t textVa, size_t textSize) {
    static bool started = false;

    if (failed.empty() || started) {
        return;
    }

    started = true;
    auto* job = new FailedSitesJob{failed, textVa, textSize};
    const HANDLE t = CreateThread(nullptr, 0, &FailedSitesThread, job, 0, nullptr);

    if (!t) {
        RsxrLog("site diag: not started (error %lu)", GetLastError());
        delete job;
        return;
    }

    SetThreadPriority(t, THREAD_PRIORITY_BELOW_NORMAL);  // the game and the device worker come first
    CloseHandle(t);
}
