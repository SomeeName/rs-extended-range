#pragma once
#include <cstdint>

// The layout that leads from the game's DetectInput manager to the pitch detector of an input. The manager holds one
// entry per input, and each entry points to its detector. The callers keep their own rule for which input ids they
// accept and their own way of reading game memory.

namespace rsxr {
constexpr uint32_t kDetectInputFirst = 0x10;   // manager: the entry of input 0
constexpr uint32_t kDetectInputSecond = 0x14;  // manager: the entry of the second input (input id 2)
constexpr uint32_t kDetectInputDetector = 4;   // entry: the input's detector

// The manager offset of the entry for the first input or for the second one.
constexpr uint32_t DetectInputEntry(bool first) {
    return first ? kDetectInputFirst : kDetectInputSecond;
}
}  // namespace rsxr
