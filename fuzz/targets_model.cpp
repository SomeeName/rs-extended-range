// Fuzz target: the extension block (model/extblock.h).
#include "extblock_example.h"
#include "fuzz.h"
#include "model/extblock.h"
#include <cstring>
#include <iterator>

namespace rsxrfuzz {
namespace {
constexpr const auto& kExample = rsxrtest::kExtblockExample;
}  // namespace

// [templates % 16][chordNotes % 16][tuning % 10][block bytes...]
int Extblock(const uint8_t* d, size_t n) {
    if (n < 3) {
        return 0;
    }

    const uint32_t templates = d[0] % 16, chordNotes = d[1] % 16, tuning = d[2] % 10;
    rsxrext::Block b;
    char why[160];

    if (rsxrext::Parse(d + 3, n - 3, templates, chordNotes, tuning, &b, why, sizeof why) != rsxrext::Status::Ok) {
        return 0;
    }

    // An accepted block must hold together for its readers (features/nslot, features/diagrams).
    for (uint32_t t = 0; t <= templates; ++t) {
        for (int s = -1; s <= rsxrext::kMaxStrings; ++s) {
            int fret = 0, finger = 0;

            b.TemplateColumn(t, s, &fret, &finger);
            b.Column(s);
        }
    }

    volatile size_t sink = 0;

    for (const rsxrext::Tech& t : b.tech) {
        for (const rsxrext::Bend& e : t.bends) {
            sink = sink + size_t(e.reserved);
        }
    }

    return 0;
}

Seeds ExtblockSeeds() {
    std::vector<uint8_t> s = {2, 1, 7};

    s.insert(s.end(), kExample, std::end(kExample));
    Seeds out = {s};

    out.push_back(std::vector<uint8_t>(s.begin(), s.begin() + 3 + 16));  // header only
    out.push_back({0, 0, 7, 'R', 'S', 'X', 'R'});

    return out;
}
}  // namespace rsxrfuzz
