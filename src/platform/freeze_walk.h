#pragma once
#include <windows.h>
#include <cstdint>
#include <winternl.h>

// What the walk does with a thread's handle after the visitor. Stop means the visitor closed or kept the handle.
enum class RsxrThreadVisit : uint8_t { Next, NextKept, Stop };

// The walk over this process's threads that the freeze (freeze.cpp) uses. It has no lock of its own.
class RsxrThreadWalk {
public:
    // Finds the system calls. False when there is none to list threads with.
    bool Resolve() {
        if (!getNext_ && !query_) {
            const HMODULE nt = GetModuleHandleW(L"ntdll.dll");

            getNext_ = nt ? reinterpret_cast<NtGetNext>(GetProcAddress(nt, "NtGetNextThread")) : nullptr;
            if (!getNext_) {
                query_ = nt ? reinterpret_cast<NtQuery>(GetProcAddress(nt, "NtQuerySystemInformation")) : nullptr;
            }
        }

        return getNext_ || query_;
    }

    // The first buffer of the fallback. Without the fallback no buffer is needed. Never call it during a walk.
    bool PrepareBuffer() { return getNext_ || EnsureBuffer(bufSize_ ? bufSize_ : kFirstBuffer); }

    // Never call it during a walk.
    bool EnsureBuffer(ULONG want) {
        if (buf_ && bufSize_ >= want) {
            return true;
        }

        if (buf_) {
            VirtualFree(buf_, 0, MEM_RELEASE);
        }
        bufSize_ = (want + 0xFFFF) & ~ULONG(0xFFFF);
        buf_ = static_cast<uint8_t*>(VirtualAlloc(nullptr, bufSize_, MEM_COMMIT | MEM_RESERVE, PAGE_READWRITE));
        if (!buf_) {
            bufSize_ = 0;
        }

        return buf_ != nullptr;
    }

    // Heap-free walk over (tid, handle). Next closes the handle, NextKept leaves it to the visitor, Stop ends the walk.
    // The system-list fallback can exceed the stall limit under load.
    template <class F>
    bool ForEach(F visit, ULONG* needSize) {
        *needSize = 0;

        if (getNext_) {
            HANDLE cur = nullptr;
            bool owned = false;

            for (;;) {
                HANDLE next = nullptr;
                const LONG s = getNext_(GetCurrentProcess(), cur, kThreadAccess, 0, 0, &next);

                if (owned) {
                    CloseHandle(cur);
                }
                if (s < 0 || !next) {
                    return s == kNoMoreEntries;
                }

                // C6001 "*next": a HANDLE is no data pointer; GetThreadId's _In_ makes /analyze want its pointee.
#pragma warning(suppress : 6001)
                const RsxrThreadVisit v = visit(GetThreadId(next), next);

                if (v == RsxrThreadVisit::Stop) {
                    return true;
                }

                cur = next;
                owned = v == RsxrThreadVisit::Next;
            }
        }

        return ForEachId(
            [&](DWORD tid) {
                const HANDLE h = OpenThread(kThreadAccess, FALSE, tid);

                if (!h) {
                    return visit(tid, nullptr) != RsxrThreadVisit::Stop;
                }

                const RsxrThreadVisit v = visit(tid, h);

                if (v == RsxrThreadVisit::Next) {
                    CloseHandle(h);
                }

                return v != RsxrThreadVisit::Stop;
            },
            needSize);
    }

private:
    using NtQuery = LONG(NTAPI*)(ULONG, PVOID, ULONG, PULONG);
    using NtGetNext = LONG(NTAPI*)(HANDLE, HANDLE, ACCESS_MASK, ULONG, ULONG, _Out_ PHANDLE);

    static constexpr LONG kInfoLengthMismatch = LONG(0xC0000004);
    static constexpr LONG kNoMoreEntries = LONG(0x8000001A);
    static constexpr ACCESS_MASK kThreadAccess =
        THREAD_SUSPEND_RESUME | THREAD_GET_CONTEXT | THREAD_QUERY_INFORMATION | SYNCHRONIZE;
    static constexpr ULONG kFirstBuffer = 0x200000;

    // Fallback that calls visit(tid) for this process's threads. False with needSize set if the buffer is too small.
    template <class F>
    bool ForEachId(F visit, ULONG* needSize) {
        ULONG need = 0;
        const LONG s = query_(5 /* SystemProcessInformation */, buf_, bufSize_, &need);

        if (s == kInfoLengthMismatch) {  // some kernels report need = 0, so grow at least 2x
            const ULONG twice = bufSize_ * 2;

            *needSize = need + 0x10000 > twice ? need + 0x10000 : twice;
            if (*needSize > 0x4000000) {
                *needSize = 0;  // give up at 64 MB
            }
            return false;
        }

        if (s < 0) {
            *needSize = 0;
            return false;
        }

        const HANDLE self = reinterpret_cast<HANDLE>(uintptr_t(GetCurrentProcessId()));

        for (const uint8_t* p = buf_;;) {
            const auto* pi = reinterpret_cast<const SYSTEM_PROCESS_INFORMATION*>(p);

            if (pi->UniqueProcessId == self) {
                const auto* ti = reinterpret_cast<const SYSTEM_THREAD_INFORMATION*>(pi + 1);

                for (ULONG i = 0; i < pi->NumberOfThreads; ++i) {
                    if (!visit(static_cast<DWORD>(reinterpret_cast<uintptr_t>(ti[i].ClientId.UniqueThread)))) {
                        break;
                    }
                }

                return true;
            }

            if (!pi->NextEntryOffset) {
                return true;
            }

            p += pi->NextEntryOffset;
        }
    }

    NtGetNext getNext_ = nullptr;  // this process's threads only, preferred
    NtQuery query_ = nullptr;      // fallback for old Wine without NtGetNextThread
    uint8_t* buf_ = nullptr;       // fallback only
    ULONG bufSize_ = 0;
};
