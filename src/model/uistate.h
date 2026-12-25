#pragma once
#include "platform/build.h"
#include <cstddef>
#include <cstdint>

// The game's current UI state name, like "MainMenu" or "LearnASong_Game". CONFIRMED by 0x766580, which compares it
// with _stricmp. Global 0x135F62C, +0x28 the state object, +0x8C its name in the 0x4073C0 string layout.
constexpr RsxrVA kUiStateGlobal{0x135F62C};
constexpr uint32_t kUiStateCurrent = 0x28, kUiStateName = 0x8C;

// False with out = "" when there is no state, the memory is unreadable or the name is empty, too long or not
// printable ASCII.
bool RsxrUi_ReadState(uintptr_t global, char* out, size_t cap);
