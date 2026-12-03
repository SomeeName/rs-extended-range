#pragma once
#include "platform/build.h"
#include <cstddef>
#include <cstdint>

// The game's current UI state ("MainMenu", "LearnASong_Songs", "LearnASong_Game", ...).
// CONFIRMED static (0x766580 compares it with _stricmp against "ProfileSelect", "LearnASong_Game", "Tuner", ...):
// global 0x135F62C -> +28h the current state object -> +8Ch its name, a string with the layout of 0x4073C0:
// +0 the inline buffer or the heap pointer, +10h the end pointer, +14h == &+10h when the text is inline.
constexpr RsxrVA kUiStateGlobal{0x135F62C};
constexpr uint32_t kUiStateCurrent = 0x28, kUiStateName = 0x8C;

// The current state's name of the manager pointed to by `global` into `out` (cap > 0); false (out = "") when
// there is no manager or state, the memory is unreadable or the name is empty, too long or not printable ASCII.
bool RsxrUi_ReadState(uintptr_t global, char* out, size_t cap);
