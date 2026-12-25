#pragma once
#include <cstddef>
#include <cstdint>
#include <vector>

// Converts a native chart body (docs/NATIVE-FORMAT.md) to the stock layout with an extension block. No wrapper,
// compression or game memory.
namespace rsxrnative {
bool IsNative(const uint8_t* body, size_t size);

enum class Status { Ok, NotNative, Bad, TooSmall };

// On Ok, replaces *out with exactly size bytes. On failure, leaves *out unchanged.
// Input may alias *out. No C++ exception escapes.
Status Convert(const uint8_t* body, size_t size, std::vector<uint8_t>* out, char* why, size_t whyCap);
}  // namespace rsxrnative
