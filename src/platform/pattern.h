#pragma once
#include <cstddef>
#include <cstdint>
#include <vector>

struct RsxrPattern {
    std::vector<uint8_t> bytes;
    std::vector<bool> wild;
};

// "8B ?? 0C" -> bytes/wildcards. False on an empty pattern or a bad token.
bool Rsxr_ParsePattern(const char* text, RsxrPattern& out);
// Offsets of matches in [data, data + size), overlapping, ascending, at most maxHits. hist from Rsxr_ByteHistogram
// only makes it faster.
std::vector<size_t> Rsxr_FindAll(const uint8_t* data, size_t size, const RsxrPattern& p, size_t maxHits = 4,
                                 const size_t* hist = nullptr);
void Rsxr_ByteHistogram(const uint8_t* data, size_t size, size_t hist[256]);

// The closest place for a pattern without an exact match. Diagnostics only, a slow full scan.
struct RsxrClosestMatch {
    size_t offset = 0;
    size_t mismatches = 0;  // fixed pattern bytes that differ there
    size_t fixed = 0;       // non-wildcard bytes in the pattern
};

// The first offset where the fewest fixed bytes differ, at most maxMismatches. False when none is that close.
bool Rsxr_FindClosest(const uint8_t* data, size_t size, const RsxrPattern& p, size_t maxMismatches,
                      RsxrClosestMatch& out);
