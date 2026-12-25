#pragma once
#include "features/colours/colours.h"
#include <algorithm>
#include <cstdint>
#include <vector>

namespace rsxrfix {
// Worst-case synthetic stock where every line differs, with 1 to 9 levels.
inline std::vector<RsxrImage> Stock(unsigned levels) {
    std::vector<RsxrImage> v;

    for (unsigned k = 0; k < levels; ++k) {
        RsxrImage im;

        im.w = std::max(1u, 256u >> k);
        im.h = std::max(1u, 128u >> k);
        im.px.resize(size_t(im.w) * im.h);

        for (unsigned y = 0; y < im.h; ++y) {
            for (unsigned x = 0; x < im.w; ++x) {
                im.px[y * im.w + x] = (k << 24) | (y << 12) | x;
            }
        }

        v.push_back(im);
    }

    return v;
}

// Like the game's ramps. 16 rows with identical lines per row, and rows 7 and 15 grey. On smaller levels line i
// belongs to row 16i/h.
inline std::vector<RsxrImage> UniformStock(unsigned levels) {
    std::vector<RsxrImage> v;

    for (unsigned k = 0; k < levels; ++k) {
        RsxrImage im;

        im.w = std::max(1u, 256u >> k);
        im.h = std::max(1u, 128u >> k);
        im.px.resize(size_t(im.w) * im.h);

        for (unsigned y = 0; y < im.h; ++y) {
            const unsigned row = y * 16 / im.h;

            for (unsigned x = 0; x < im.w; ++x) {
                const uint32_t g = (x * 255) / std::max(1u, im.w - 1);
                const uint32_t px =
                    (row == 7 || row == 15) ? (g << 16) | (g << 8) | g : ((row * 16) << 16) | (g << 8) | (255 - g);

                im.px[y * im.w + x] = px;
            }
        }

        v.push_back(im);
    }

    return v;
}

// Whether level 0 of a painted 256x128 ramp with UniformStock's grey rows 7 and 15 shows the extra strings' colours.
// The numbers are written out here, so the check doesn't depend on the code that paints. rgb is string 7's normal and
// colour-blind colour, rgb8 string 8's.
inline bool BandsHold(const RsxrImage& im, const uint32_t rgb[2], const uint32_t rgb8[2]) {
    struct Band {
        unsigned line;    // the first of its two lines
        unsigned column;  // the grey level that is painted in exactly the configured colour
        uint32_t rgb;
    };

    const Band bands[] = {{56, 0x90, rgb[0]}, {61, 0x90, rgb8[0]}, {120, 0x4C, rgb[1]}, {125, 0x4C, rgb8[1]}};

    if (im.w != 256 || im.h != 128) {
        return false;
    }

    for (const Band& b : bands) {
        for (unsigned y = b.line; y < b.line + 2; ++y) {
            if ((im.px[size_t(y) * im.w + b.column] & 0xFFFFFF) != b.rgb) {
                return false;
            }
        }
    }

    return true;
}
}  // namespace rsxrfix
