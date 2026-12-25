#pragma once
#include "test.h"
#include <windows.h>
#include <bcrypt.h>
#include <cstdint>
#include <cstring>
#include <vector>
#pragma comment(lib, "bcrypt.lib")

// A small authored movie and recipes for its one DoInitAction tag, so the swap runs without the game's movies.
namespace rsxrtest {
constexpr size_t kInitTag = 14, kInitTagSize = 5;  // the tag's place in Movie()

inline void Word(std::vector<uint8_t>& b, size_t p, uint32_t n) {
    std::memcpy(b.data() + p, &n, 4);
}

// Uncompressed, with RECT, frame header, DoInitAction for sprite 28 (contentpanel.gfx) and End.
inline std::vector<uint8_t> Movie() {
    std::vector<uint8_t> b = {'F', 'W', 'S', 8, 0, 0, 0, 0, 8, 0, 0, 12, 1, 0, 0xc3, 0x0e, 28, 0, 0, 0, 0};

    Word(b, 4, uint32_t(b.size()));

    return b;
}

inline void Hash(std::vector<uint8_t> bytes, uint8_t* out) {
    CHECK(BCryptHash(BCRYPT_SHA256_ALG_HANDLE, nullptr, 0, bytes.data(), ULONG(bytes.size()), out, 32) >= 0);
}

// A recipe header that replaces the tag by newTag with one operation, whose bytes the caller appends.
inline std::vector<uint8_t> RecipeHeader(const std::vector<uint8_t>& movie, const std::vector<uint8_t>& newTag) {
    std::vector<uint8_t> r(84, 0);
    std::vector<uint8_t> oldTag(movie.begin() + kInitTag, movie.begin() + kInitTag + kInitTagSize);

    std::memcpy(r.data(), "RXDA\1\0\0\0", 8);
    Word(r, 8, uint32_t(oldTag.size()));
    Word(r, 12, uint32_t(newTag.size()));
    Word(r, 16, 1);

    Hash(oldTag, r.data() + 20);
    Hash(newTag, r.data() + 52);

    return r;
}

// One COPY of the whole tag, so the movie stays as it is.
inline std::vector<uint8_t> Recipe(const std::vector<uint8_t>& movie) {
    std::vector<uint8_t> r = RecipeHeader(movie, {movie.begin() + kInitTag, movie.begin() + kInitTag + kInitTagSize});

    r.resize(r.size() + 9, 0);
    Word(r, 89, kInitTagSize);

    return r;
}

// One INSERT of a tag that is a byte longer than Movie()'s.
inline std::vector<uint8_t> GrowingRecipe(const std::vector<uint8_t>& movie) {
    const std::vector<uint8_t> tag = {0xc4, 0x0e, 28, 0, 0, 7};
    std::vector<uint8_t> r = RecipeHeader(movie, tag);

    r.push_back(1);
    r.resize(r.size() + 4, 0);
    Word(r, 85, uint32_t(tag.size()));
    r.insert(r.end(), tag.begin(), tag.end());

    return r;
}

// Movie() after GrowingRecipe.
inline std::vector<uint8_t> GrownMovie() {
    std::vector<uint8_t> b = {'F', 'W', 'S', 8, 0, 0, 0, 0, 8, 0, 0, 12, 1, 0, 0xc4, 0x0e, 28, 0, 0, 7, 0, 0};

    Word(b, 4, uint32_t(b.size()));

    return b;
}
}  // namespace rsxrtest
