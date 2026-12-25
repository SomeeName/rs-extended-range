#pragma once
// The x86 instruction decoder of the mid-hook relocator. Not part of the hook API.
#include <cstddef>
#include <cstdint>

namespace RsxrMidDecode {
struct Instruction {
    size_t input = 0, output = 0, size = 0, emitted = 0, rel = 0;
    int relSize = 0;
    uint8_t op = 0, condition = 0;
    bool ret = false;
};

uint32_t ReadDword(const uint8_t* p);

// Decodes one whitelisted instruction. False when the bytes are not one.
bool Decode(const uint8_t* p, size_t n, Instruction& d);
}  // namespace RsxrMidDecode
