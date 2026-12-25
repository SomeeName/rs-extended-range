#include "d3d/devscan.h"
#include "d3d/hookutil.h"
#include "d3d/present.h"
#include "d3d/sehread.h"
#include "platform/log.h"
#include "platform/seh.h"
#include <algorithm>
#include <cstring>
#include <d3d9.h>

namespace {
constexpr size_t kTableBytes = kRsxrDevSlots * sizeof(uintptr_t);
constexpr size_t kChunk = size_t(1) << 20;                    // the next chunk overlaps by one table
constexpr size_t kOverlap = kTableBytes - sizeof(uintptr_t);  // a table that starts in a chunk ends in its read
constexpr UINT kRefBackBuffer = 16;                           // the throwaway device's back buffer size
constexpr DWORD kAdoptPollMs = 50, kRecheckMs = 1000;
const wchar_t kRefClass[] = L"rsxr_devscan";

using Create9 = IDirect3D9*(WINAPI*)(UINT);

bool Inside(uintptr_t a, const void* p, size_t n) {
    const auto b = reinterpret_cast<uintptr_t>(p);

    return a >= b && a < b + n;
}

HINSTANCE OwnModule() {
    HMODULE m = nullptr;

    GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
                       reinterpret_cast<LPCWSTR>(&OwnModule), &m);

    return m;
}

IDirect3DDevice9* CreateRefDevice(IDirect3D9* d3d, HWND w) {
    D3DPRESENT_PARAMETERS pp{};

    pp.Windowed = TRUE;
    pp.SwapEffect = D3DSWAPEFFECT_DISCARD;
    pp.BackBufferFormat = D3DFMT_UNKNOWN;
    pp.BackBufferWidth = kRefBackBuffer;
    pp.BackBufferHeight = kRefBackBuffer;
    pp.hDeviceWindow = w;
    // FPU_PRESERVE keeps the game's thread state, NOWINDOWCHANGES keeps d3d9 away from the window.
    const DWORD flags = D3DCREATE_SOFTWARE_VERTEXPROCESSING | D3DCREATE_FPU_PRESERVE | D3DCREATE_NOWINDOWCHANGES;

    for (const D3DDEVTYPE type : {D3DDEVTYPE_HAL, D3DDEVTYPE_NULLREF}) {
        IDirect3DDevice9* dev = nullptr;

        if (SUCCEEDED(d3d->CreateDevice(D3DADAPTER_DEFAULT, type, w, flags, &pp, &dev)) && dev) {
            return dev;
        }
    }

    return nullptr;
}

// Reads `n` bytes at `a`. False when any of them is unreadable.
bool ReadOwn(uintptr_t a, void* out, size_t n) {
    SIZE_T got = 0;

    return ReadProcessMemory(GetCurrentProcess(), reinterpret_cast<LPCVOID>(a), out, n, &got) && got == n;
}

bool Scanned(const MEMORY_BASIC_INFORMATION& m, bool shared, uintptr_t lo, uintptr_t hi) {
    if (m.State != MEM_COMMIT || (m.Protect & (PAGE_GUARD | PAGE_NOACCESS)) || !m.Protect) {
        return false;
    }

    const auto base = reinterpret_cast<uintptr_t>(m.BaseAddress);

    if (shared) {
        return m.Type == MEM_IMAGE && base >= lo && base < hi;
    }

    return m.Type == MEM_PRIVATE && (m.Protect & 0xFF) == PAGE_READWRITE;
}

void ScanRegion(uintptr_t base, size_t size, const RsxrDevRef& ref, std::vector<uint8_t>& buf,
                std::vector<uintptr_t>& out, RsxrDevScanStats& st) {
    const uintptr_t skip = ref.shared ? 0 : ref.ownTable;

    for (size_t at = 0; at < size; at += kChunk) {
        const size_t n = std::min(kChunk + kOverlap, size - at);

        if (n < kTableBytes || !ReadOwn(base + at, buf.data(), n)) {
            continue;
        }

        st.bytes += std::min(kChunk, n);
        RsxrDevScan_FindIn(buf.data(), n, std::min(kChunk, n), base + at, ref.slots, skip, out);
    }
}

// Every second once hooked, because d3d9 rewrites its vtable copy at times.
void RecheckGuarded() {
    __try {
        RsxrPresent_Recheck();
    } __except (Rsxr_FaultFilter(GetExceptionCode())) {
        rsxrd3d::LogQuiet("devscan: fault in the slot recheck");
    }
}

// Hooks the tables in turn; true once a device called Present through one.
bool HookFirstLive(const std::vector<uintptr_t>& tables, const RsxrDevRef& ref, bool (*install)(void** vtable)) {
    for (const uintptr_t t : tables) {
        uintptr_t now[kRsxrDevSlots];

        // Still a device table right before the write. A released device's memory may have been reused.
        if (!ReadOwn(t, now, sizeof now) || !RsxrDevScan_IsDeviceTable(now, ref.slots) ||
            !install(reinterpret_cast<void**>(t))) {
            continue;
        }

        for (DWORD waited = 0; waited < kRsxrDevScanWaitMs; waited += kAdoptPollMs) {
            if (RsxrPresent_Adopted()) {
                return true;
            }

            Sleep(kAdoptPollMs);
        }

        if (RsxrPresent_Adopted()) {
            return true;
        }

        RsxrPresent_UninstallVtable();
    }

    return false;
}

bool TryOnce(bool (*install)(void** vtable)) {
    RsxrDevRef ref;

    if (!RsxrDevScan_MakeRef(ref)) {
        return false;
    }

    RsxrDevScanStats st;
    const HANDLE self = GetCurrentThread();
    const int prio = GetThreadPriority(self);

    SetThreadPriority(self, THREAD_PRIORITY_LOWEST);
    const std::vector<uintptr_t> tables = RsxrDevScan_Find(ref, &st);

    SetThreadPriority(self, prio);

    RsxrLog("devscan: %u device table%s in %u regions (%u MB, %u ms; reference table %08X%s)", unsigned(tables.size()),
            tables.size() == 1 ? "" : "s", st.regions, unsigned(st.bytes >> 20), st.ms, unsigned(ref.ownTable),
            ref.shared ? ", shared in d3d9.dll" : ", own copy");

    return HookFirstLive(tables, ref, install);
}
}  // namespace

unsigned RsxrDevScan_Matches(const uintptr_t* vt, const uintptr_t* ref) {
    unsigned n = 0;

    for (unsigned i = 0; i < kRsxrDevSlots; ++i) {
        n += vt[i] == ref[i] ? 1u : 0u;
    }

    return n;
}

bool RsxrDevScan_IsDeviceTable(const uintptr_t* vt, const uintptr_t* ref) {
    return vt[0] == ref[0] && RsxrDevScan_Matches(vt, ref) >= kRsxrDevMinMatches;
}

void RsxrDevScan_FindIn(const uint8_t* buf, size_t size, size_t limit, uintptr_t base, const uintptr_t* ref,
                        uintptr_t skip, std::vector<uintptr_t>& out) {
    if (size < kTableBytes) {
        return;
    }

    const size_t last = std::min(limit, size - kTableBytes + 1);
    uintptr_t vt[kRsxrDevSlots];

    for (size_t off = 0; off < last; off += sizeof(uintptr_t)) {
        uintptr_t first;

        std::memcpy(&first, buf + off, sizeof first);
        if (first != ref[0] || base + off == skip) {
            continue;
        }

        std::memcpy(vt, buf + off, sizeof vt);
        if (RsxrDevScan_IsDeviceTable(vt, ref)) {
            out.push_back(base + off);
        }
    }
}

bool RsxrDevScan_MakeRef(RsxrDevRef& ref) {
    const HMODULE d3d9 = GetModuleHandleW(L"d3d9.dll");  // the game has it loaded
    const auto create = d3d9 ? reinterpret_cast<Create9>(GetProcAddress(d3d9, "Direct3DCreate9")) : nullptr;

    if (!create) {
        RsxrLog("devscan: d3d9.dll %s - no reference device", d3d9 ? "has no Direct3DCreate9" : "is not loaded");
        return false;
    }

    WNDCLASSW wc{};

    wc.lpfnWndProc = DefWindowProcW;
    wc.hInstance = OwnModule();
    wc.lpszClassName = kRefClass;
    RegisterClassW(&wc);
    // Never shown, so no activation, no taskbar entry and no focus change.
    const HWND w = CreateWindowExW(WS_EX_NOACTIVATE | WS_EX_TOOLWINDOW, kRefClass, L"", WS_POPUP, 0, 0,
                                   int(kRefBackBuffer), int(kRefBackBuffer), nullptr, nullptr, wc.hInstance, nullptr);
    IDirect3D9* const d3d = w ? create(D3D_SDK_VERSION) : nullptr;
    IDirect3DDevice9* const dev = d3d ? CreateRefDevice(d3d, w) : nullptr;
    uintptr_t lo = 0, hi = 0;

    if (dev) {
        const uintptr_t* vt = *reinterpret_cast<uintptr_t* const*>(dev);

        std::memcpy(ref.slots, vt, sizeof ref.slots);
        ref.ownTable = reinterpret_cast<uintptr_t>(vt);
        ref.shared = Rsxr_ImageRange(d3d9, &lo, &hi) && ref.ownTable >= lo && ref.ownTable < hi;
        dev->Release();
    }

    if (d3d) {
        d3d->Release();
    }
    if (w) {
        DestroyWindow(w);
    }
    UnregisterClassW(kRefClass, wc.hInstance);

    if (!dev) {
        RsxrLog("devscan: no reference device (window %p, Direct3D %p)", static_cast<void*>(w),
                static_cast<void*>(d3d));
    }

    return dev != nullptr;
}

std::vector<uintptr_t> RsxrDevScan_Find(const RsxrDevRef& ref, RsxrDevScanStats* stats) {
    RsxrDevScanStats st;
    const DWORD start = GetTickCount();
    std::vector<uintptr_t> out;
    std::vector<uint8_t> buf(kChunk + kOverlap);
    uintptr_t lo = 0, hi = 0;
    SYSTEM_INFO si{};

    Rsxr_ImageRange(GetModuleHandleW(L"d3d9.dll"), &lo, &hi);
    GetSystemInfo(&si);
    auto a = reinterpret_cast<uintptr_t>(si.lpMinimumApplicationAddress);
    const auto end = reinterpret_cast<uintptr_t>(si.lpMaximumApplicationAddress);
    MEMORY_BASIC_INFORMATION m{};

    while (a < end && VirtualQuery(reinterpret_cast<LPCVOID>(a), &m, sizeof m) == sizeof m && m.RegionSize) {
        const auto base = reinterpret_cast<uintptr_t>(m.BaseAddress);

        if (Scanned(m, ref.shared, lo, hi)) {
            ++st.regions;
            ScanRegion(base, m.RegionSize, ref, buf, out, st);
        }

        a = base + m.RegionSize;
    }

    // Copies made by this thread, like the read buffer and stack copies, belong to no device.
    ULONG_PTR stackLo = 0, stackHi = 0;

    GetCurrentThreadStackLimits(&stackLo, &stackHi);
    out.erase(std::remove_if(out.begin(), out.end(),
                             [&](uintptr_t t) {
                                 return Inside(t, buf.data(), buf.size()) || Inside(t, ref.slots, sizeof ref.slots) ||
                                        (t >= stackLo && t < stackHi);
                             }),
              out.end());

    if (ref.shared) {
        const auto own = std::find(out.begin(), out.end(), ref.ownTable);

        if (own != out.end()) {
            std::rotate(out.begin(), own, own + 1);  // the game's device is most likely of our kind
        }
    }

    st.ms = GetTickCount() - start;
    if (stats) {
        *stats = st;
    }

    return out;
}

void RsxrDevScan_Run(DWORD d3d9Tick, bool (*install)(void** vtable)) {
    try {
        const DWORD since = GetTickCount() - d3d9Tick;

        if (since < kRsxrDevScanDelayMs) {
            Sleep(kRsxrDevScanDelayMs - since);
        }

        for (unsigned i = 0; i < kRsxrDevScanTries; ++i) {
            if (TryOnce(install)) {
                for (;;) {
                    Sleep(kRecheckMs);
                    RecheckGuarded();
                }
            }

            Sleep(kRsxrDevScanRetryMs);
        }

        RsxrLog("devscan: no device after %u scans - the notices stay in rsxr.log", kRsxrDevScanTries);
    } catch (...) {
        // std::bad_alloc from the buffers or the log must never end the game's process from this thread.
    }
}
