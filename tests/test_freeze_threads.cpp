#include "platform/freeze.h"
#include "platform/isolate.h"
#include "test.h"
#include <windows.h>
#include <cstdio>
#include <string>

namespace {
struct Worker {
    volatile LONG stop = 0, count = 0, childCount = 0, spawn = 0;
    HANDLE thread = nullptr, child = nullptr;
    DWORD tid = 0;

    static DWORD WINAPI Child(void* p) {
        auto& w = *static_cast<Worker*>(p);

        while (!InterlockedCompareExchange(&w.stop, 0, 0)) {
            InterlockedIncrement(&w.childCount);
            Sleep(0);
        }

        return 0;
    }

    static DWORD WINAPI Run(void* p) {
        auto& w = *static_cast<Worker*>(p);

        while (!InterlockedCompareExchange(&w.stop, 0, 0)) {
            if (InterlockedExchange(&w.spawn, 0)) {
                w.child = CreateThread(nullptr, 0, Child, p, 0, nullptr);
            }
            InterlockedIncrement(&w.count);
            Sleep(0);
        }

        return 0;
    }

    Worker() { thread = rsxrtest::Must(CreateThread(nullptr, 0, Run, this, 0, &tid), "CreateThread"); }

    ~Worker() {
        InterlockedExchange(&stop, 1);
        CHECK_EQ(WaitForSingleObject(thread, 5000), WAIT_OBJECT_0);
        CloseHandle(thread);

        if (child) {
            CHECK_EQ(WaitForSingleObject(child, 5000), WAIT_OBJECT_0);
            CloseHandle(child);
        }
    }

    bool Moves() {
        const LONG before = InterlockedCompareExchange(&count, 0, 0);
        const ULONGLONG end = GetTickCount64() + 5000;

        while (GetTickCount64() < end) {
            if (InterlockedCompareExchange(&count, 0, 0) != before) {
                return true;
            }

            Sleep(1);
        }

        return false;
    }
};

Worker* g_target = nullptr;
bool g_spawnChild = false;
volatile LONG g_contextCalls = 0, g_suspendCalls = 0;

struct Hooks {
    explicit Hooks(Worker& w) {
        g_target = &w;
        g_spawnChild = false;
        InterlockedExchange(&g_contextCalls, 0);
        InterlockedExchange(&g_suspendCalls, 0);
        Rsxr_FreezeSetTiming(150, 2000);
    }

    ~Hooks() {
        const ULONGLONG end = GetTickCount64() + 6000;

        while (Rsxr_FreezeReaderBusy() && GetTickCount64() < end) {
            Sleep(1);
        }

        CHECK(!Rsxr_FreezeReaderBusy());
        if (Rsxr_FreezeReaderBusy()) {
            std::abort();  // a still-running reader must not outlive its fixture
        }

        Rsxr_FreezeSetTestHooks(nullptr, nullptr);
        Rsxr_FreezeSetTiming(0, 0);
        g_target = nullptr;
    }
};

void Count(void* p) {
    ++*static_cast<int*>(p);
}

int FailContext(void* h, unsigned long tid, void* c) {
    if (tid == g_target->tid) {
        SetLastError(ERROR_ACCESS_DENIED);
        return FALSE;
    }

    return GetThreadContext(static_cast<HANDLE>(h), static_cast<CONTEXT*>(c));
}

unsigned long FailSuspend(void* h, unsigned long tid) {
    if (tid == g_target->tid) {
        SetLastError(ERROR_ACCESS_DENIED);
        return DWORD(-1);
    }

    return SuspendThread(static_cast<HANDLE>(h));
}

// Never confirms the target's suspension until the coordinator gives up on the attempt.
int StallContext(void* h, unsigned long tid, void* c) {
    const ULONGLONG end = GetTickCount64() + 5000;

    while (tid == g_target->tid && !Rsxr_FreezeAbortedForTests() && GetTickCount64() < end) {
        Sleep(1);
    }

    return GetThreadContext(static_cast<HANDLE>(h), static_cast<CONTEXT*>(c));
}

std::string Describe(const RsxrFreezeStats& st) {
    char line[1024];

    Rsxr_FreezeDescribe(st, line, sizeof line);

    return line;
}

// The line of a freeze that the target's failing thread call stopped with ERROR_ACCESS_DENIED.
std::string RefusedText() {
    char line[160];

    std::snprintf(line, sizeof line,
                  "freeze: FAILED - thread %lu could not be suspended or read (error 5); nothing written",
                  g_target->tid);

    return line;
}

// The first context read completes only after the coordinator releases the target. The target can then create a
// new runnable child that the freeze's first enumeration missed.
int ReleaseContext(void* h, unsigned long tid, void* c) {
    if (tid == g_target->tid && InterlockedIncrement(&g_contextCalls) == 1) {
        // Acknowledge the asynchronous initial suspension before asking the target to create anything.
        if (!GetThreadContext(static_cast<HANDLE>(h), static_cast<CONTEXT*>(c))) {
            return FALSE;
        }

        const LONG before = InterlockedCompareExchange(&g_target->count, 0, 0);
        const ULONGLONG end = GetTickCount64() + 5000;

        if (g_spawnChild) {
            InterlockedExchange(&g_target->spawn, 1);
        }

        while (GetTickCount64() < end) {
            const bool ready = g_spawnChild ? InterlockedCompareExchange(&g_target->childCount, 0, 0) != 0
                                            : InterlockedCompareExchange(&g_target->count, 0, 0) != before;
            if (ready || Rsxr_FreezeAbortedForTests()) {
                break;
            }

            Sleep(1);
        }
    }

    return GetThreadContext(static_cast<HANDLE>(h), static_cast<CONTEXT*>(c));
}

unsigned long FailResuspend(void* h, unsigned long tid) {
    if (tid == g_target->tid && InterlockedIncrement(&g_suspendCalls) > 1) {
        SetLastError(ERROR_ACCESS_DENIED);
        return DWORD(-1);
    }

    return SuspendThread(static_cast<HANDLE>(h));
}

struct ChildProbe {
    Worker* worker;
    LONG before = 0, after = 0;
};

void WatchChild(void* p) {
    auto& probe = *static_cast<ChildProbe*>(p);

    probe.before = InterlockedCompareExchange(&probe.worker->childCount, 0, 0);
    const ULONGLONG end = GetTickCount64() + 20;

    while (GetTickCount64() < end) {
    }
    probe.after = InterlockedCompareExchange(&probe.worker->childCount, 0, 0);
}
}  // namespace

TIMING_TEST(freeze_refuses_a_live_thread_with_an_unreadable_context) {
    Worker w;
    Hooks hooks(w);

    CHECK(w.Moves());
    Rsxr_FreezeSetTestHooks(nullptr, FailContext);
    int calls = 0;
    RsxrFreezeStats st;

    CHECK(!Rsxr_RunFrozen(nullptr, 0, Count, &calls, &st, 0));
    CHECK_EQ(calls, 0);
    CHECK(st.controlFailed && !st.timedOut);
    CHECK_EQ(Describe(st), RefusedText());
    CHECK(w.Moves());
}

TIMING_TEST(freeze_refuses_a_live_thread_that_cannot_be_suspended) {
    Worker w;
    Hooks hooks(w);

    CHECK(w.Moves());
    Rsxr_FreezeSetTestHooks(FailSuspend, nullptr);
    int calls = 0;
    RsxrFreezeStats st;

    CHECK(!Rsxr_RunFrozen(nullptr, 0, Count, &calls, &st, 0));
    CHECK_EQ(calls, 0);
    CHECK(st.controlFailed && !st.timedOut);
    CHECK_EQ(Describe(st), RefusedText());
    CHECK(w.Moves());
}

TIMING_TEST(freeze_refuses_a_live_thread_that_cannot_be_resuspended) {
    Worker w;
    Hooks hooks(w);

    CHECK(w.Moves());
    Rsxr_FreezeSetTestHooks(FailResuspend, ReleaseContext);
    int calls = 0;
    RsxrFreezeStats st;

    CHECK(!Rsxr_RunFrozen(nullptr, 0, Count, &calls, &st, 2000));
    CHECK_EQ(calls, 0);
    CHECK_EQ(st.released, 1u);
    CHECK(st.controlFailed && !st.timedOut);
    CHECK_EQ(Describe(st), RefusedText());
    CHECK(w.Moves());
}

TEST(freeze_setup_and_listing_failures_have_their_own_text) {
    RsxrFreezeStats setup, listing;

    setup.setupFailed = true;
    listing.controlFailed = true;
    CHECK_EQ(Describe(setup), std::string("freeze: FAILED - the thread reader could not be set up; nothing written"));
    CHECK_EQ(Describe(listing), std::string("freeze: FAILED - the threads could not be listed; nothing written"));
}

// No thread was found in the site's range, so the log must not name the site as busy.
TIMING_TEST(freeze_stall_names_no_busy_site) {
    Worker w;
    Hooks hooks(w);
    std::string log;
    uint8_t byte = 0;
    RsxrPatchOps ops;

    CHECK(w.Moves());
    Rsxr_FreezeSetTiming(50, 2000);
    Rsxr_FreezeSetTestHooks(nullptr, StallContext);
    ops.count = 1;
    ops.name = [](size_t) {
        return "SITE";
    };
    ops.should = ops.prepare = [](size_t) {
        return true;
    };
    ops.apply = [&](size_t) {
        byte = 1;

        return true;
    };
    ops.range = [&](size_t) {
        const uintptr_t at = reinterpret_cast<uintptr_t>(&byte);

        return RsxrRange{at, at + 1};
    };
    ops.log = [&](const std::string& m) {
        log += m;
    };
    ops.freezeDeadlineMs = 0;
    ops.freezeAttempts = 1;
    std::vector<size_t> written;

    CHECK(Rsxr_PatchIsolated(RsxrGroupPolicy{}, ops, written) == RsxrPatchResult::FreezeTimeout);
    CHECK_EQ(byte, 0);
    CHECK(log.find("thread control kept stalling") != std::string::npos);
    CHECK(log.find("busy site") == std::string::npos);
    CHECK(w.Moves());
}

TIMING_TEST(freeze_holds_a_child_created_by_a_temporarily_released_target) {
    Worker w;
    Hooks hooks(w);

    CHECK(w.Moves());
    g_spawnChild = true;
    Rsxr_FreezeSetTestHooks(nullptr, ReleaseContext);
    ChildProbe probe{&w};
    RsxrFreezeStats st;

    CHECK(Rsxr_RunFrozen(nullptr, 0, WatchChild, &probe, &st, 2000));
    CHECK(st.released >= 1u);
    CHECK_EQ(st.stalls, 0u);  // a temporary release, without a full abort and retry hiding the child
    CHECK(probe.before > 0);
    CHECK_EQ(probe.before, probe.after);
    CHECK(w.Moves());
}
