#pragma once
#include <cstddef>

namespace rsxr {
// The game's 32-bit string. Data is inline at +0 while +0x14 == this+0x10, otherwise +0 is a pointer. +0x10 is the
// end. False and an empty buffer on a fault or oversize value. Always terminated when out and cap are valid.
bool ReadGameString(const void* string, char* out, size_t cap, bool truncate = false, size_t* length = nullptr);

// Empties a game string in place like the game's own clear, keeping the buffer. False on a fault or invalid string.
bool ClearGameString(void* string);
}  // namespace rsxr
