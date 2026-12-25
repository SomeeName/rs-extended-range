#include "model/extendedsongs.h"
#include <functional>
#include <mutex>
#include <set>

namespace rsxr {
namespace {
std::mutex g_mutex;
std::set<std::string, std::less<>> g_songs;
}  // namespace

void AddExtendedSong(const std::string& songKey) {
    try {
        const std::lock_guard lock(g_mutex);

        g_songs.insert(songKey);
    } catch (...) {
        // Out of memory: the song's six-string guitar and four-string bass arrangements keep their stock labels.
    }
}

bool IsExtendedSong(std::string_view songKey) {
    try {
        const std::lock_guard lock(g_mutex);

        return g_songs.find(songKey) != g_songs.end();
    } catch (...) {
        return false;
    }
}
}  // namespace rsxr
