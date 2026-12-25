#include "platform/freeze_completion.h"
#include "platform/freeze_stack.h"
#include "platform/freeze_walk.h"
#include "platform/protect.h"
#include <windows.h>
#include <algorithm>
#include <cstring>

namespace {
constexpr size_t kMaxThreads = RsxrFreezeStats::kMaxThreads;
constexpr unsigned kMaxResuspends = 8;  // per job, for threads let run to their WoW64 safe point

SRWLOCK g_lock = SRWLOCK_INIT;  // one freeze at a time
RsxrThreadWalk g_walk;          // the reader uses it during a job, its buffer is resized while idle

struct Frozen {
    DWORD tid;
    HANDLE h;
    bool held;  // false when we let it run to its WoW64 safe point
    bool gone;  // termination confirmed, nothing to resume
    RsxrFrozenContext context;
};

// Reader appends during a job; coordinator reads only while idle or under g_table on abort. Neither is suspended.
Frozen g_frozen[kMaxThreads] = {};
size_t g_count = 0;
SRWLOCK g_table = SRWLOCK_INIT;

constexpr unsigned kDefaultStallMs = 250;   // no progress for this long resumes everything. A normal call takes < 1 ms
constexpr unsigned kDefaultGraceMs = 2000;  // then wait this long for the reader
unsigned g_stallMs = kDefaultStallMs;
unsigned g_graceMs = kDefaultGraceMs;
RsxrFreezeSuspendFn g_suspendHook = nullptr;
RsxrFreezeContextFn g_contextHook = nullptr;

HANDLE g_reader = nullptr, g_go = nullptr;
RsxrFreezeCompletion g_completion;
DWORD g_readerTid = 0;
bool g_readerReady = false;    // set once the reader signaled after starting
volatile LONG g_abort = 0;     // the coordinator gave up and resumed the table
volatile LONG g_progress = 0;  // +1 per completed thread-control call
volatile LONG g_curTid = 0;
volatile LONG g_curOp = 0;  // 'S' / 'C'

enum class Suspend { Ok, Grow, TooMany, Failed };

struct Job {
    LONG generation = 0;
    DWORD coordinator = 0;
    const RsxrRange* ranges = nullptr;
    size_t n = 0;
};

struct Result {
    Suspend s = Suspend::Ok;
    unsigned skipped = 0;
    ULONG grow = 0;
    bool busy = false, aborted = false;
    unsigned resuspends = 0;
    DWORD busyTid = 0;
    uintptr_t busyEip = 0;
    size_t busyRange = 0;
    DWORD failedTid = 0, failedError = 0;  // for Suspend::Failed, 0 when no single thread is to blame

    void ThreadFailed(DWORD tid, DWORD error) {
        s = Suspend::Failed;
        failedTid = tid;
        failedError = error;
    }
};

Job g_job;     // written by the coordinator before g_go
Result g_res;  // written by the reader before g_done

DWORD WINAPI Reader(void*);

bool Init() {  // outside the freeze only, under g_lock
    const bool canWalk = g_walk.Resolve();

    Rsxr_ProtectMethod();  // resolves the protect syscall now, never inside a freeze
    if (!g_go) {
        g_go = CreateEventW(nullptr, FALSE, FALSE, nullptr);
    }
    if (!g_completion.done) {
        g_completion.done = CreateEventW(nullptr, FALSE, FALSE, nullptr);
    }
    if (!g_reader && g_go && g_completion.done) {
        g_reader = CreateThread(nullptr, 64 * 1024, Reader, nullptr, STACK_SIZE_PARAM_IS_A_RESERVATION, &g_readerTid);
    }
    // Thread attach once took ~0.4 s at startup (smoke wmi-5), so wait until the reader is ready.
    const HANDLE done = g_completion.done;  // a local the analyser tracks

    if (g_reader && done && !g_readerReady) {
        g_readerReady = WaitForSingleObject(done, 5000) == WAIT_OBJECT_0;
    }
    if (!canWalk || !g_reader || !g_readerReady) {
        return false;
    }

    return Rsxr_FreezeReaderBusy() || g_walk.PrepareBuffer();  // a busy reader still owns the buffer
}

void ResumeAll() {  // coordinator, reader idle
    for (size_t i = 0; i < g_count; ++i) {
        if (g_frozen[i].held && !g_frozen[i].gone) {
            ResumeThread(g_frozen[i].h);
        }
        CloseHandle(g_frozen[i].h);
    }

    g_count = 0;
}

bool AllHeld() {  // coordinator, reader idle
    for (size_t i = 0; i < g_count; ++i) {
        if (!g_frozen[i].held) {
            return false;
        }
    }

    return true;
}

bool Known(DWORD tid) {
    for (size_t i = 0; i < g_count; ++i) {
        if (g_frozen[i].tid == tid) {
            return true;
        }
    }

    return false;
}

double Ms(LARGE_INTEGER a, LARGE_INTEGER b) {
    LARGE_INTEGER f;

    QueryPerformanceFrequency(&f);

    return double(b.QuadPart - a.QuadPart) * 1000.0 / double(f.QuadPart);
}

bool Aborted() {
    return InterlockedCompareExchange(&g_abort, 0, 0) != 0;
}

void Working(DWORD tid, char op) {
    InterlockedExchange(&g_curTid, LONG(tid));
    InterlockedExchange(&g_curOp, op);
}

bool Exited(HANDLE h) {
    return h && WaitForSingleObject(h, 0) == WAIT_OBJECT_0;
}

// The reader lists again after GetThreadContext confirms suspensions. g_table and g_abort undo late suspensions.
Suspend SuspendOthers(DWORD coordinator, Result* res) {
    const DWORD me = GetCurrentThreadId();
    bool full = false, failed = false;

    res->skipped = 0;
    const bool ok = g_walk.ForEach(
        [&](DWORD tid, HANDLE h) {
            if (tid == me || tid == coordinator || Known(tid)) {
                return RsxrThreadVisit::Next;
            }

            if (!h) {
                res->ThreadFailed(tid, GetLastError());  // without a handle we cannot confirm termination
                failed = true;
                return RsxrThreadVisit::Stop;
            }

            if (g_count >= kMaxThreads) {
                full = true;
                CloseHandle(h);
                return RsxrThreadVisit::Stop;
            }

            Working(tid, 'S');
            const DWORD prev = g_suspendHook ? DWORD(g_suspendHook(h, tid)) : SuspendThread(h);  // may block (WoW64)
            const DWORD error = GetLastError();

            InterlockedIncrement(&g_progress);
            AcquireSRWLockExclusive(&g_table);

            if (Aborted()) {
                ReleaseSRWLockExclusive(&g_table);
                if (prev != DWORD(-1)) {
                    ResumeThread(h);
                }
                CloseHandle(h);
                res->aborted = true;
                return RsxrThreadVisit::Stop;
            }

            if (prev == DWORD(-1)) {
                ReleaseSRWLockExclusive(&g_table);

                if (!Exited(h)) {
                    res->ThreadFailed(tid, error);
                    failed = true;
                    CloseHandle(h);
                    return RsxrThreadVisit::Stop;
                }

                ++res->skipped;
                return RsxrThreadVisit::Next;
            }

            g_frozen[g_count] = {tid, h, true, false, {}};
            ++g_count;
            ReleaseSRWLockExclusive(&g_table);

            return RsxrThreadVisit::NextKept;
        },
        &res->grow);
    if (res->aborted || failed) {
        return Suspend::Failed;
    }
    if (!ok) {
        return res->grow ? Suspend::Grow : Suspend::Failed;
    }
    if (full) {
        return Suspend::TooMany;
    }

    return Suspend::Ok;
}

// Reader. GetThreadContext confirms a suspension. A thread released during the call is suspended and read again.
void FindBusy(const RsxrRange* r, size_t n, Result* res) {
    for (size_t i = 0; i < g_count;) {
        if (g_frozen[i].gone) {
            ++i;
            continue;
        }

        CONTEXT c;

        std::memset(&c, 0, sizeof c);
        c.ContextFlags = CONTEXT_CONTROL | CONTEXT_SEGMENTS;
        Working(g_frozen[i].tid, 'C');
        const BOOL got = g_contextHook ? BOOL(g_contextHook(g_frozen[i].h, g_frozen[i].tid, &c))
                                       : GetThreadContext(g_frozen[i].h, &c);  // may block (WoW64)
        const DWORD contextError = GetLastError();

        InterlockedIncrement(&g_progress);

        if (Aborted()) {  // the coordinator resumed the table, so c is stale
            res->aborted = true;
            return;
        }

        AcquireSRWLockExclusive(&g_table);
        const bool held = g_frozen[i].held;

        ReleaseSRWLockExclusive(&g_table);

        if (!held) {  // c was taken while it ran, so suspend and read it again
            if (++res->resuspends > kMaxResuspends) {
                return;  // the coordinator sees it not held and retries
            }

            Working(g_frozen[i].tid, 'S');
            const DWORD prev =
                g_suspendHook ? DWORD(g_suspendHook(g_frozen[i].h, g_frozen[i].tid)) : SuspendThread(g_frozen[i].h);
            const DWORD suspendError = GetLastError();

            InterlockedIncrement(&g_progress);
            AcquireSRWLockExclusive(&g_table);

            if (Aborted()) {  // the coordinator resumed what it held, so this suspension is ours to undo
                ReleaseSRWLockExclusive(&g_table);
                if (prev != DWORD(-1)) {
                    ResumeThread(g_frozen[i].h);
                }
                res->aborted = true;
                return;
            }

            g_frozen[i].gone = prev == DWORD(-1) && Exited(g_frozen[i].h);
            g_frozen[i].held = prev != DWORD(-1) || g_frozen[i].gone;
            ReleaseSRWLockExclusive(&g_table);

            if (prev == DWORD(-1)) {
                if (!g_frozen[i].gone) {
                    res->ThreadFailed(g_frozen[i].tid, suspendError);
                    return;
                }

                ++i;
            }

            continue;
        }

        if (!got) {
            if (!Exited(g_frozen[i].h)) {
                res->ThreadFailed(g_frozen[i].tid, contextError);
                return;
            }

            AcquireSRWLockExclusive(
                &g_table);  // termination confirmed. It runs no user code and the stack scan skips it
            g_frozen[i++].gone = true;
            ReleaseSRWLockExclusive(&g_table);
            continue;
        }

        g_frozen[i].context = RsxrFrozenContext::Capture(g_frozen[i].h, c.Eip, c.Esp, c.SegFs);

        for (size_t k = 0; k < n; ++k) {
            if (Rsxr_FreezeRangeBusy(r[k], c.Eip)) {
                res->busy = true;
                res->busyTid = g_frozen[i].tid;
                res->busyEip = c.Eip;
                res->busyRange = k;
                return;
            }
        }

        ++i;
    }
}

DWORD WINAPI Reader(void*) {
    SetEvent(g_completion.done);  // Init waits for this

    for (;;) {
        WaitForSingleObject(g_go, INFINITE);
        Result res;

        for (unsigned pass = 0; pass < 16; ++pass) {
            const size_t before = g_count;
            const unsigned resuspends = res.resuspends;

            Working(0, 'L');
            res.s = SuspendOthers(g_job.coordinator, &res);
            if (res.aborted || res.s != Suspend::Ok) {
                break;
            }

            FindBusy(g_job.ranges, g_job.n, &res);
            if (res.aborted || res.s != Suspend::Ok || res.busy || res.resuspends > kMaxResuspends ||
                (g_count == before && res.resuspends == resuspends)) {
                break;
            }

            res.s = Suspend::Failed;  // the pass limit must never allow an unvalidated thread set
        }

        if (res.aborted) {  // the coordinator resumed every thread, the handles are ours to close
            AcquireSRWLockExclusive(&g_table);

            for (size_t i = 0; i < g_count; ++i) {
                CloseHandle(g_frozen[i].h);
            }

            g_count = 0;
            ReleaseSRWLockExclusive(&g_table);
        }

        Working(0, 0);
        g_res = res;
        g_completion.Publish(g_job.generation);
    }
}

enum class Run { Done, Stalled, Wedged };

double NowMs() {
    LARGE_INTEGER f, c;

    QueryPerformanceFrequency(&f);
    QueryPerformanceCounter(&c);

    return double(c.QuadPart) * 1000.0 / double(f.QuadPart);
}

Run RunJob(const RsxrRange* ranges, size_t n, RsxrFreezeStats* st, Result* res) {
    g_job.coordinator = GetCurrentThreadId();
    g_job.ranges = ranges;
    g_job.n = n;
    InterlockedExchange(&g_abort, 0);
    g_job.generation = g_completion.Start();
    SetEvent(g_go);
    LONG last = InterlockedCompareExchange(&g_progress, 0, 0);
    double lastT = NowMs();
    bool released = false;  // the GetThreadContext target was let run, once per stall

    for (;;) {
        if (g_completion.Wait(g_job.generation, 2)) {
            *res = g_res;
            return Run::Done;
        }

        const LONG p = InterlockedCompareExchange(&g_progress, 0, 0);
        const double now = NowMs();

        if (p != last) {
            last = p;
            lastT = now;
            released = false;
            continue;
        }

        if (now - lastT < double(g_stallMs)) {
            continue;
        }

        // GetThreadContext stalls while WoW64 waits for the target to reach a safe point, and we hold it. Let only
        // that thread run. The reader suspends and reads it again.
        if (!released && InterlockedCompareExchange(&g_curOp, 0, 0) == 'C') {
            const DWORD tid = DWORD(InterlockedCompareExchange(&g_curTid, 0, 0));

            released = true;
            AcquireSRWLockExclusive(&g_table);

            for (size_t i = 0; i < g_count; ++i) {
                if (g_frozen[i].tid == tid && g_frozen[i].held && !g_frozen[i].gone) {
                    if (ResumeThread(g_frozen[i].h) != DWORD(-1)) {
                        g_frozen[i].held = false;
                        ++st->released;
                    }

                    break;
                }
            }

            ReleaseSRWLockExclusive(&g_table);
            lastT = now;
            continue;
        }

        // The reader is stuck in SuspendThread or GetThreadContext. Release everything we hold.
        RsxrFreezeStats::Event ev{};

        ev.op = char(InterlockedCompareExchange(&g_curOp, 0, 0));
        ev.tid = static_cast<unsigned long>(InterlockedCompareExchange(&g_curTid, 0, 0));
        ev.waitMs = float(now - lastT);
        AcquireSRWLockExclusive(&g_table);
        InterlockedExchange(&g_abort, 1);

        for (size_t i = 0; i < g_count; ++i) {
            if (g_frozen[i].held && !g_frozen[i].gone) {
                ResumeThread(g_frozen[i].h);  // the reader closes them
            }
            g_frozen[i].held = false;
        }

        ReleaseSRWLockExclusive(&g_table);
        const double t1 = NowMs();
        const bool back = g_completion.Wait(g_job.generation, g_graceMs);

        ev.releaseMs = back ? float(NowMs() - t1) : -1.0f;
        ++st->stalls;
        if (st->nEvents < RsxrFreezeStats::kMaxEvents) {
            st->events[st->nEvents++] = ev;
        }
        if (!back) {
            return Run::Wedged;
        }

        // The reader may have finished just before it saw g_abort and left the table open, so close what is left.
        AcquireSRWLockExclusive(&g_table);

        for (size_t i = 0; i < g_count; ++i) {
            CloseHandle(g_frozen[i].h);
        }

        g_count = 0;
        ReleaseSRWLockExclusive(&g_table);
        *res = g_res;
        return Run::Stalled;
    }
}

void WriteFrozen(const RsxrRange* ranges, size_t n, RsxrFrozenFn fn, void* ctx, const LARGE_INTEGER& a,
                 RsxrFreezeStats* st) {
    LARGE_INTEGER b;

    fn(ctx);

    for (size_t k = 0; k < n; ++k) {
        FlushInstructionCache(GetCurrentProcess(), reinterpret_cast<void*>(ranges[k].lo), ranges[k].hi - ranges[k].lo);
    }

    ResumeAll();
    QueryPerformanceCounter(&b);
    st->frozenMs = Ms(a, b);
}

bool FreezeAndRun(const RsxrRange* ranges, size_t n, RsxrFrozenFn fn, void* ctx, RsxrFreezeStats* st,
                  unsigned deadlineMs) {
    const DWORD start = GetTickCount();
    unsigned backoff = 1;

    for (;;) {
        Result res;
        LARGE_INTEGER a;

        QueryPerformanceCounter(&a);
        const Run run = RunJob(ranges, n, st, &res);

        if (run == Run::Wedged) {  // nothing written. The reader keeps the table until it returns
            st->wedged = true;
            st->lastWasStall = true;
            return false;
        }

        if (run == Run::Stalled) {  // everything resumed, the reader closed the handles
            st->lastWasStall = true;

            if (GetTickCount() - start >= deadlineMs) {
                st->timedOut = true;
                return false;
            }

            Sleep(backoff);
            backoff = backoff < 64 ? backoff * 4 : 100;
            continue;
        }

        if (res.s == Suspend::Grow) {
            ResumeAll();

            if (!g_walk.EnsureBuffer(res.grow)) {
                st->setupFailed = true;
                return false;
            }

            continue;
        }

        if (res.s == Suspend::TooMany || res.s == Suspend::Failed) {
            st->tooMany = res.s == Suspend::TooMany;
            st->controlFailed = res.s == Suspend::Failed;
            st->failedTid = res.failedTid;
            st->failedError = res.failedError;
            ResumeAll();
            return false;
        }

        st->threads = unsigned(g_count);
        st->skipped = res.skipped;

        if (!AllHeld()) {  // a thread let run to its safe point kept escaping, so retry
            st->lastWasStall = true;
            ++st->stalls;
            ResumeAll();

            if (GetTickCount() - start >= deadlineMs) {
                st->timedOut = true;
                return false;
            }

            Sleep(backoff);
            backoff = backoff < 64 ? backoff * 4 : 100;
            continue;
        }

        if (!res.busy) {
            WriteFrozen(ranges, n, fn, ctx, a, st);
            return true;
        }

        st->busyTid = res.busyTid;
        st->busyEip = res.busyEip;
        st->busyRange = res.busyRange;
        st->lastWasStall = false;
        ResumeAll();
        ++st->retries;

        if (GetTickCount() - start >= deadlineMs) {
            st->timedOut = true;
            return false;
        }

        Sleep(1);
    }
}
}  // namespace

bool Rsxr_FrozenThreadCallsRange(const RsxrRange& range, RsxrFrozenRefusal* refusal) {
    return std::any_of(g_frozen, g_frozen + g_count,
                       [&](const Frozen& f) { return !f.gone && f.context.CallsRange(range, refusal, f.tid); });
}

bool Rsxr_RunFrozen(const RsxrRange* ranges, size_t n, RsxrFrozenFn fn, void* ctx, RsxrFreezeStats* out,
                    unsigned deadlineMs) {
    RsxrFreezeStats st;

    AcquireSRWLockExclusive(&g_lock);

    if (Rsxr_FreezeReaderBusy()) {  // still blocked from an earlier freeze
        ReleaseSRWLockExclusive(&g_lock);
        st.readerBusy = true;
        if (out) {
            *out = st;
        }
        return false;
    }

    if (!Init()) {
        ReleaseSRWLockExclusive(&g_lock);
        st.setupFailed = true;
        if (out) {
            *out = st;
        }
        return false;
    }

    LARGE_INTEGER t0, b;

    QueryPerformanceCounter(&t0);
    st.graceMs = g_graceMs;
    const bool done = FreezeAndRun(ranges, n, fn, ctx, &st, deadlineMs);

    QueryPerformanceCounter(&b);
    st.totalMs = Ms(t0, b);
    ReleaseSRWLockExclusive(&g_lock);
    if (out) {
        *out = st;
    }

    return done;
}

size_t Rsxr_FreezeListThreads(unsigned long* out, size_t cap) {
    AcquireSRWLockExclusive(&g_lock);
    size_t n = 0;

    if (!Rsxr_FreezeReaderBusy() && Init()) {
        for (int tries = 0; tries < 4; ++tries) {
            n = 0;
            ULONG grow = 0;
            if (g_walk.ForEach(
                    [&](DWORD tid, HANDLE) {
                        if (n < cap) {
                            out[n] = tid;
                        }
                        ++n;

                        return RsxrThreadVisit::Next;
                    },
                    &grow)) {
                break;
            }

            n = 0;
            if (!grow || !g_walk.EnsureBuffer(grow)) {
                break;
            }
        }
    }

    ReleaseSRWLockExclusive(&g_lock);

    return n < cap ? n : cap;
}

void Rsxr_FreezeSetTestHooks(RsxrFreezeSuspendFn suspend, RsxrFreezeContextFn context) {
    g_suspendHook = suspend;
    g_contextHook = context;
}

void Rsxr_FreezeSetTiming(unsigned stallMs, unsigned graceMs) {
    g_stallMs = stallMs ? stallMs : kDefaultStallMs;
    g_graceMs = graceMs ? graceMs : kDefaultGraceMs;
}

bool Rsxr_FreezeReaderBusy() {
    return InterlockedCompareExchange(&g_completion.busy, 0, 0) != 0;
}

bool Rsxr_FreezeAbortedForTests() {
    return Aborted();
}

void Rsxr_FreezeSetCompletionHookForTests(void (*hook)()) {
    g_completion.hook = hook;
}
