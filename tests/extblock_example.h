#pragma once
#include <cstdint>

// The extension block from docs/architecture/extension-block.md "Example" (rsxr-chart tests/test_extblock.py
// EXAMPLE_HEX): 7 strings, two templates (string 6 fret 2 finger 1; none), one ChordNotes record (string 6 mask
// SUSTAIN). The unit tests and the fuzz seeds share it.
namespace rsxrtest {
inline constexpr uint8_t kExtblockExample[] = {
    'R', 'S', 'X', 'R', 1, 0, 16, 0, 0x4E, 0,    0,    0,    3,    0,    0,    0,   'S', 'T', 'R', 'S',
    1,   0,   1,   0,   5, 0, 0,  0, 0,    7,    1,    0,    6,    'C',  'H',  'D', 'T', 1,   0,   1,
    0,   8,   0,   0,   0, 2, 0,  0, 0,    2,    1,    0xFF, 0xFF, 'C',  'H',  'N', 'T', 1,   0,   0,
    0,   13,  0,   0,   0, 1, 0,  0, 0,    0x00, 0x20, 0,    0,    0xFF, 0xFF, 0,   0,   0,
};
}  // namespace rsxrtest
