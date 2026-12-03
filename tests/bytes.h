#pragma once
// Byte-buffer helpers for the native tests. They read and write values at byte offsets through memcpy, so a fake game
// object can hold a field at any alignment without undefined behaviour.
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <vector>

namespace rsxrtest {
// Writes v at base + off.
template <class T>
void Put(void* base, size_t off, T v) {
    std::memcpy(static_cast<uint8_t*>(base) + off, &v, sizeof v);
}

// Writes v at offset off of a byte vector. The caller sizes the vector.
template <class T>
void Put(std::vector<uint8_t>& b, size_t off, T v) {
    Put(b.data(), off, v);
}

// Reads a T from base + off.
template <class T>
T Get(const void* base, size_t off) {
    T v;

    std::memcpy(&v, static_cast<const uint8_t*>(base) + off, sizeof v);

    return v;
}

// Reads a T from offset off of a byte vector.
template <class T>
T Get(const std::vector<uint8_t>& b, size_t off) {
    return Get<T>(b.data(), off);
}

// Appends the bytes of v to the end of b.
template <class T>
void Append(std::vector<uint8_t>& b, T v) {
    const size_t at = b.size();

    b.resize(at + sizeof v);
    std::memcpy(b.data() + at, &v, sizeof v);
}
}  // namespace rsxrtest
