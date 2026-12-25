#pragma once
#include <atomic>
#include <cstdint>
#include <shared_mutex>

// Menu movie requests that the game's asset locator rejected because the file wasn't indexed yet. The game drops
// such a request and never asks again, which is the white loading screen hang. We send each rejected request once
// more when the indexer publishes its file. If that never happens, we resend after kFallbackMs, at most kFallbackMax
// times, with a warning.
//
// Ask, Result, NextReplay and Drop run on the game thread. Publish runs on the indexing workers and only sets a flag
// under a shared lock. Ask takes that lock exclusively before it reuses a slot.
namespace rsxrmenu {
enum class Stage : uint8_t { Free, Asked, Rejected };

constexpr uint64_t kFallbackMs = 5000;
constexpr unsigned kFallbackMax = 6;
enum class Why : uint8_t { Published, Fallback };

struct Request {
    std::atomic<Stage> stage{Stage::Free};
    std::atomic<long> published{0};
    uint32_t movie = 0;
    uint64_t owner = 0;
    uint64_t waitingSince = 0;
    unsigned replays = 0, fallbacks = 0;
    char name[64] = {};
};

struct Queue {
    Request items[16];
    std::atomic<long> active{0};
    std::shared_mutex reuse;
    uint32_t next = 0;

    // Before the game's request. The name is the URI's last ':' segment, such as "titlescreen".
    Request* Ask(uint32_t movie, uint64_t owner, const char* uri);
    // After the game's request. Acceptance ends tracking. Returns null for an untracked movie.
    Request* Result(uint32_t movie, bool accepted, uint64_t now);
    // An indexed file such as "titlescreen.gfx", any folder and case. Returns true if a tracked request matches.
    bool Publish(const char* file);
    // Returns a rejected request whose file was published since and clears the flag. Otherwise one that waited
    // kFallbackMs, which restarts its wait. A timestamp later than now never counts as waited.
    Request* NextReplay(uint64_t now, Why& why);
    void Drop(Request& r);
};

bool NameMatchesFile(const char* name, const char* file);
}  // namespace rsxrmenu
