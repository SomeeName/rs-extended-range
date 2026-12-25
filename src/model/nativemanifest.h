#pragma once
#include <cstddef>
#include <string>
#include <string_view>
#include <vector>

// Rewrites the native manifest form of docs/NATIVE-FORMAT.md into the internal form before the game's JSON parser
// sees it. Pure text in and out.
namespace rsxrnative {
// The longest manifest text RewriteManifest accepts. The native hooks measure the game's buffer with it.
constexpr size_t kMaxManifestText = 16u << 20;

// The top-level member of a shared package's header file that holds the entries of its extended arrangements. The game
// reads only "Entries" and "InsertRoot" there, so without the mod it lists the stock arrangements alone.
constexpr std::string_view kSharedSection = "RsxrEntries";

struct ManifestStats {
    int rewritten = 0;
    int bad = 0;                           // marked native but invalid, made harmless
    int shared = 0;                        // entries moved from the shared section to the entry list
    const char* sectionProblem = nullptr;  // why the shared section was ignored
    // The SongKey of each valid arrangement marked as native. Can repeat.
    std::vector<std::string> extendedSongs;
};

// The length of the JSON value at `text` including a leading BOM, or 0 if it does not end within `limit` or before a
// zero byte. Reads nothing past the closing bracket, since game buffers may not be terminated there.
size_t JsonExtent(const char* text, size_t limit);

// Also moves the entries of a shared section to the entry list, or none of them if one is invalid. False and *out
// untouched when `text` has no native arrangement or is not accepted. An invalid marked arrangement in the entry list
// gets a six-entry Tuning, so stock readers never meet a seventh "stringI" key. *stats is also filled when there was
// nothing to rewrite, as long as the text was accepted. No C++ exception escapes.
bool RewriteManifest(const char* text, size_t size, std::string* out, ManifestStats* stats = nullptr);
}  // namespace rsxrnative
