#pragma once
#include <cstddef>
#include <cstdint>
#include <type_traits>

// Copies n bytes of foreign (game) memory: false instead of a fault, and false for a null source. An access violation
// or a failed page-in counts as a fault; a guard page goes on to its own handler (safecopy.cpp). dst is ours and must
// be valid.
bool Rsxr_SafeCopy(void* dst, const void* src, size_t n);
// Like Rsxr_SafeCopy, but zero-fills dst on a fault (and for a null src, which faults). dst is ours and must be valid.
bool Rsxr_SafeCopyZero(void* dst, const void* src, size_t n);
// Writes n bytes into foreign (game) memory: false instead of a fault (the same faults as Rsxr_SafeCopy).
bool Rsxr_SafeStore(void* dst, const void* src, size_t n);
// Copies the NUL-terminated string at src in foreign (game) memory into out, at most cap - 1 characters, and always
// terminates out when cap is not zero. A fault or a null src ends the copy, and the characters read before it stay.
// Returns the number of characters copied. out is ours and must hold cap bytes.
size_t Rsxr_SafeCopyString(char* out, size_t cap, const void* src);

// Reads a T at base + off in foreign (game) memory; a zero T on a fault (including a null base).
template <class T>
T Rsxr_SafeRead(const void* base, size_t off) {
    static_assert(std::is_trivially_copyable_v<T>, "Rsxr_SafeRead copies raw bytes");
    T v{};

    if (!base) {
        return v;
    }

    Rsxr_SafeCopyZero(&v, reinterpret_cast<const void*>(reinterpret_cast<uintptr_t>(base) + off), sizeof v);

    return v;
}

// Reads a T at base + off in foreign (game) memory into *out. It returns false on a fault, including a null base, and
// *out may then hold part of the bytes. out is ours and must be valid.
template <class T>
bool Rsxr_TryRead(const void* base, size_t off, T* out) {
    static_assert(std::is_trivially_copyable_v<T>, "Rsxr_TryRead copies raw bytes");

    return base &&
           Rsxr_SafeCopy(out, reinterpret_cast<const void*>(reinterpret_cast<uintptr_t>(base) + off), sizeof(T));
}

// Rsxr_TryRead for a game address that is held as an integer.
template <class T>
bool Rsxr_TryRead(uintptr_t addr, T* out) {
    return Rsxr_TryRead(reinterpret_cast<const void*>(addr), 0, out);
}
