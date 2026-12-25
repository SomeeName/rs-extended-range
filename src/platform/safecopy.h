#pragma once
#include <cstddef>
#include <cstdint>
#include <type_traits>

// Copies n bytes of game memory. False instead of a fault or for a null source. A guard page goes on to its own
// handler. dst is ours and must be valid.
bool Rsxr_SafeCopy(void* dst, const void* src, size_t n);
// Like Rsxr_SafeCopy, but zero-fills dst on a fault or a null src.
bool Rsxr_SafeCopyZero(void* dst, const void* src, size_t n);
// Writes n bytes into game memory. False instead of a fault.
bool Rsxr_SafeStore(void* dst, const void* src, size_t n);
// Copies the NUL-terminated string at src in game memory into out, at most cap - 1 characters, and terminates out.
// A fault ends the copy early. Returns the number of characters copied.
size_t Rsxr_SafeCopyString(char* out, size_t cap, const void* src);

// Reads a T at base + off in game memory. A zero T on a fault or a null base.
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

// Reads a T at base + off in game memory into *out. False on a fault or a null base, and *out may then be partial.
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
