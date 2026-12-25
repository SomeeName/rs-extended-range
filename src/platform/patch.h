#pragma once
#include <cstddef>
#include <cstdint>

// A failed cleanup can follow a successful write. Callers that roll back must retain both facts.
struct RsxrWriteResult {
    bool written;
    bool protectionRestored;

    RsxrWriteResult(bool changed, bool restored = true) : written(changed), protectionRestored(restored) {}

    operator bool() const { return written && protectionRestored; }
};

// Every writer makes the bytes writable, writes, restores protection and flushes the cache. A precondition failure
// has written == false, a cleanup failure protectionRestored == false.
RsxrWriteResult Rsxr_WriteBytes(uintptr_t at, const void* bytes, size_t len);
// Writes `original` back. True only if a read-back compare matches. Heap-free, so safe inside a thread freeze.
bool Rsxr_RestoreBytes(uintptr_t at, const void* original, size_t len);
// E9 rel32 to dest, NOP-filled to `length` (5..16).
RsxrWriteResult Rsxr_WriteJmp(uintptr_t site, size_t length, uintptr_t dest);
// Encodes a 5-byte rel32 call (E8) or jmp (E9) that will sit at `at` and go to `dest`. Writes nothing at `at`.
void Rsxr_EncodeBranch(uint8_t out[5], uint8_t op, uintptr_t at, uintptr_t dest);
// 5-byte jmp that must lie inside one aligned qword; written with one locked 8-byte exchange.
RsxrWriteResult Rsxr_WriteJmpAtomic8(uintptr_t site, uintptr_t dest);
// Retargets the rel32 operand at relAt of an instruction ending at insnEnd. atomic needs relAt 4-aligned.
RsxrWriteResult Rsxr_WriteRel32(uintptr_t relAt, uintptr_t insnEnd, uintptr_t dest, bool atomic);
// Aligned 4-byte pointer store into possibly read-only data, like a vtable slot, with one interlocked exchange.
// *old gets the previous value even if protection cleanup fails afterwards.
RsxrWriteResult Rsxr_WritePtrAtomic(uintptr_t at, uintptr_t value, uintptr_t* old);
// Two adjacent slots, each exchanged atomically but not as a pair. On failure, changed slots are restored.
bool Rsxr_WritePtrPair(uintptr_t at, uintptr_t first, uintptr_t second, unsigned* failedSlot = nullptr);

// An 8-byte window holding [site, site + n) inside one 64-byte cache line, or false. A locked 8-byte access inside one
// cache line is atomic on P6 and later, aligned or not (Intel SDM vol. 3A "Guaranteed Atomic Operations").
bool Rsxr_CasWindow(uintptr_t site, size_t n, uintptr_t* window);
enum class RsxrCasResult { Written, Mismatch, Unsupported, ProtectFailed, WrittenCleanupFailed, MismatchCleanupFailed };
// Replaces the n bytes at site with `desired` only if they still equal `expect`, using one locked 8-byte
// compare-exchange of the Rsxr_CasWindow window. A running thread sees the old or the new bytes, never a mix.
// The exchange retries if bytes outside the site change concurrently.
RsxrCasResult Rsxr_CasCode(uintptr_t site, const uint8_t* expect, const uint8_t* desired, size_t n);
