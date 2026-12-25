#pragma once
#include <cstdint>

// The path from the game's DetectInput manager to the pitch detector of an input, one entry per input.

namespace rsxr {
constexpr uint32_t kDetectInputFirst = 0x10;
constexpr uint32_t kDetectInputSecond = 0x14;  // input id 2
constexpr uint32_t kDetectInputDetector = 4;

constexpr uint32_t DetectInputEntry(bool first) {
    return first ? kDetectInputFirst : kDetectInputSecond;
}
}  // namespace rsxr
