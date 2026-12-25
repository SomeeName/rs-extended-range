#pragma once
#include <string>
#include <string_view>

// The SongKeys of the songs with at least one valid arrangement marked as native. The JM1 hook adds them while the game
// parses manifests and the label hooks look them up. Safe from any thread, and no C++ exception escapes.
namespace rsxr {
void AddExtendedSong(const std::string& songKey);
bool IsExtendedSong(std::string_view songKey);
}  // namespace rsxr
