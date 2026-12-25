#pragma once
#include <cstddef>
#include <cstdint>

// Code patches under a thread freeze, the way Detours does it.
//
// Rsxr_RunFrozen suspends every other thread, checks that none is inside a range about to be written, calls fn,
// flushes the instruction cache and resumes. A thread exactly at lo counts as outside, because it will fetch the new
// bytes. If a thread is inside, it resumes all, sleeps 1 ms and retries until deadlineMs, then gives up without
// calling fn. Only the calling thread runs. Audio threads are suspended too, which costs at most one audio buffer.
//
// fn must not allocate, log, load libraries or wait on locks, because a suspended thread may hold the heap, loader,
// CRT or log lock. Prepare before and log after. Rsxr_Protect, FlushInstructionCache, Interlocked* and memcpy are safe.
//
// Trampolines are never freed or rewritten, so a thread inside one is harmless. Return addresses into a rewritten
// range are not checked, as in Detours. Threads created after the last listing start in RtlUserThreadStart, never
// inside a game site.
//
// In WoW64, SuspendThread and GetThreadContext on a thread of the same process can block forever. WoW64 waits,
// without a deadline, for the target to reach a safe point, and a thread we hold suspended never gets there. So a
// separate reader thread makes these calls and the calling thread watches it. If GetThreadContext stalls for stallMs,
// only that target is resumed and read again, at most 8 times per attempt. If the stall goes on, or SuspendThread or
// the listing stalls, every thread is resumed, nothing is written and the attempt is retried until deadlineMs. A reader
// that does not return within graceMs is wedged. Then this call and all later ones fail until it returns.
// Stalls are recorded in RsxrFreezeStats::events.
struct RsxrRange {
    uintptr_t lo, hi;  // [lo, hi)
};

// The endpoints are excluded on purpose.
inline bool Rsxr_FreezeRangeBusy(const RsxrRange& range, uintptr_t eip) {
    return eip > range.lo && eip < range.hi;
}

struct RsxrFreezeStats {
    static constexpr unsigned kMaxThreads = 1024;  // the fixed thread table
    unsigned threads = 0;                          // suspended in the successful (or last) attempt
    unsigned skipped = 0;                          // exiting threads in the last listing, not suspended
    unsigned retries = 0;                          // attempts that found a thread inside a range
    double frozenMs = 0;  // first SuspendThread .. last ResumeThread of the attempt that ran fn
    double totalMs = 0;   // including the retries
    bool timedOut = false;
    bool tooMany = false;           // more threads than the fixed table holds (fn not called)
    bool setupFailed = false;       // no reader thread, event or list buffer (fn not called)
    bool controlFailed = false;     // a thread could not be suspended or read, or the listing failed (fn not called)
    unsigned long failedTid = 0;    // the thread of controlFailed, 0 for the listing
    unsigned long failedError = 0;  // its GetLastError
    unsigned long busyTid = 0;
    uintptr_t busyEip = 0;
    size_t busyRange = 0;       // index into ranges of the last conflict, valid when busyTid is set
    unsigned stalls = 0;        // attempts abandoned after a stall
    unsigned released = 0;      // targets resumed alone to reach their WoW64 safe point
    bool lastWasStall = false;  // the last failed attempt was a stall
    bool wedged = false;        // the reader did not return within graceMs
    bool readerBusy = false;    // refused because the reader is still blocked
    unsigned graceMs = 0;

    struct Event {
        char op;  // 'S' SuspendThread, 'C' GetThreadContext, 'L' listing, 0 pickup
        unsigned long tid;
        float waitMs;     // time without progress before the resume, counted anew once the target was released
        float releaseMs;  // time until the reader returned, -1 if it did not
    };

    static constexpr unsigned kMaxEvents = 8;
    Event events[kMaxEvents] = {};
    unsigned nEvents = 0;  // at most kMaxEvents, stalls counts all
};

using RsxrFrozenFn = void (*)(void* ctx);

// Don't call it while holding a lock other threads need. Calls are serialized by an internal lock.
bool Rsxr_RunFrozen(const RsxrRange* ranges, size_t n, RsxrFrozenFn fn, void* ctx, RsxrFreezeStats* st,
                    unsigned deadlineMs = 2000);

// Call only from fn. Checks whether a held thread is in the range, by EIP or by a return address on its stack.
// Unlike the patch check it includes lo, because a constructor at its entry is already running.
// Anything it cannot verify returns true, and callers must then refuse the write.
enum class RsxrFrozenReason {
    None,
    NoFs,
    SelectorFailure,
    TibMismatch,
    EspOutside,
    Unaligned,
    Unreadable,
    GuardPage,
    AllocationBoundary,
    ShortRegion,
    CopyFailed,
    Eip,
    ReturnAddress
};

// Filled inside the freeze and logged after the resume. address and value identify what failed.
struct RsxrFrozenRefusal {
    RsxrFrozenReason reason = RsxrFrozenReason::None;
    unsigned long tid = 0, fs = 0, error = 0, state = 0, protect = 0;
    uintptr_t eip = 0, esp = 0, stackLimit = 0, stackBase = 0, teb = 0;
    uintptr_t address = 0, value = 0;
    RsxrRange range{};
};

bool Rsxr_FrozenThreadCallsRange(const RsxrRange& range, RsxrFrozenRefusal* refusal = nullptr);
const char* Rsxr_FrozenReasonName(RsxrFrozenReason reason);

// One log line, for example "freeze: 63 threads suspended for 0.41 ms, 0 retries (0 skipped)".
void Rsxr_FreezeDescribe(const RsxrFreezeStats& st, char* out, size_t cap);

// Tests. Thread ids of this process, including our own.
size_t Rsxr_FreezeListThreads(unsigned long* out, size_t cap);

// Tests. Replace the reader's thread calls, nullptr for the real ones, and the stall and grace times. The defaults
// are 250 ms and 2000 ms. Not safe during a freeze.
using RsxrFreezeSuspendFn = unsigned long (*)(void* thread, unsigned long tid);
using RsxrFreezeContextFn = int (*)(void* thread, unsigned long tid, void* context /* CONTEXT* */);
void Rsxr_FreezeSetTestHooks(RsxrFreezeSuspendFn suspend, RsxrFreezeContextFn context);
void Rsxr_FreezeSetTiming(unsigned stallMs, unsigned graceMs);
// Tests. True while a wedged reader call has not returned.
bool Rsxr_FreezeReaderBusy();
// Tests. True once the running attempt was abandoned.
bool Rsxr_FreezeAbortedForTests();
// Tests. Pauses completion publication. Set only while the reader is idle.
void Rsxr_FreezeSetCompletionHookForTests(void (*hook)());
