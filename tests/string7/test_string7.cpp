#include "features/publish/publish.h"
#include "features/string7/string7.h"
#include "features/strings/strings.h"
#include "model/instrument.h"
#include "test.h"
#include "testutil.h"
#include <cmath>
#include <cstdint>
#include <cstring>
#include <vector>

namespace {
// The authored dimmed colors are 8-bit and hand-rounded, so they match the relation to 2/255.
bool Near(float a, float b) {
    return std::fabs(a - b) <= 2.0f / 255.0f;
}

float B(int v) {
    return float(v) / 255.0f;
}

// Stock state 1 to state 2 pairs of strings 0-5 in both color modes, from GameColorManager in the menu snapshot.
const int kPairs[12][2] = {
    {0xFF4F5A, 0x4C171B}, {0xE2C102, 0x4C4100}, {0x1DACF9, 0x09364C}, {0xFF9216, 0x4C2A06},
    {0x3FCC0C, 0x174C04}, {0xC825ED, 0x3F0C4C}, {0xC12A2A, 0x4C1010}, {0xA3F400, 0x344C00},
    {0x19ACFC, 0x07344C}, {0xDB7F41, 0x4C2C16}, {0x00C68E, 0x004C36}, {0x7648A8, 0x35204C},
};

void Rgb(int v, float out[3]) {
    out[0] = B((v >> 16) & 0xFF);
    out[1] = B((v >> 8) & 0xFF);
    out[2] = B(v & 0xFF);
}

// The stock back-fill 0x55CD30..0x55CE3D for one string and level, transcribed literally.
void StockBackfill(std::vector<uint8_t>& sec, int count, uint32_t level, uint8_t bit) {
    int i = count - 1;

    while (i > 0) {
        uint8_t& cur = sec[size_t(i) * 0x58 + 0x34 + level];
        uint8_t& prev = sec[size_t(i - 1) * 0x58 + 0x34 + level];

        if ((cur & bit) && !(prev & bit)) {
            prev = uint8_t(prev | bit);
            i -= 1;
        }

        i -= 1;
    }
}
}  // namespace

TEST(s7_dim_colour_matches_the_stock_palette_relation) {
    for (const auto& p : kPairs) {
        float lit[3], want[3], got[3];

        Rgb(p[0], lit);
        Rgb(p[1], want);
        RsxrString7_DimColour(lit, rsxrs7::kDefaultDim, got);

        for (int i = 0; i < 3; ++i) {
            CHECK(Near(got[i], want[i]));
        }
    }
}

TEST(s7_dim_colour_of_the_default_grey_and_black) {
    float grey[3] = {B(0xC8), B(0xC8), B(0xC8)}, out[3];

    RsxrString7_DimColour(grey, rsxrs7::kDefaultDim, out);

    for (float v : out) {
        CHECK(Near(v, B(0x4C)));
    }

    float black[3] = {0.0f, 0.0f, 0.0f};

    RsxrString7_DimColour(black, rsxrs7::kDefaultDim, out);

    for (float v : out) {
        CHECK_EQ(v, 0.0f);
    }
}

TEST(s7_backfill_equals_the_stock_loop) {
    // Every mask pattern over 7 sections, bits 6 and 7 and a stock bit, two levels.
    for (uint32_t level : {0u, 31u}) {
        for (uint8_t bit : {uint8_t(0x40), uint8_t(0x80), uint8_t(0x01)}) {
            for (int pattern = 0; pattern < 128; ++pattern) {
                const int n = 7;
                std::vector<uint8_t> a(size_t(n) * 0x58, 0), b;

                for (int i = 0; i < n; ++i) {
                    if (pattern & (1 << i)) {
                        a[size_t(i) * 0x58 + 0x34 + level] = uint8_t(bit | 0x02);
                    }
                }

                b = a;
                StockBackfill(a, n, level, bit);
                int added = -1;
                const int used = RsxrString7_BackfillBit(b.data(), n, level, bit, &added);

                CHECK(a == b);
                int lit = 0, before = 0;

                for (int i = 0; i < n; ++i) {
                    lit += (b[size_t(i) * 0x58 + 0x34 + level] & bit) ? 1 : 0;
                    before += (pattern >> i) & 1;
                }

                CHECK_EQ(used, lit);
                CHECK_EQ(added, lit - before);
            }
        }
    }
}

TEST(s7_backfill_rejects_bad_input) {
    std::vector<uint8_t> a(0x58 * 2, 0xFF);
    int added = -1;

    CHECK_EQ(RsxrString7_BackfillBit(nullptr, 2, 0, 0x40, &added), 0);
    CHECK_EQ(added, 0);
    CHECK_EQ(RsxrString7_BackfillBit(a.data(), 2, 32, 0x40, &added), 0);  // stock only fills level < 32
    CHECK_EQ(RsxrString7_BackfillBit(a.data(), 0, 0, 0x40, nullptr), 0);
}

TEST(s7_mask_backfill_reads_the_song_sections) {
    // Song +0xF4/+0xF8 are the sections' begin and end. String 6 only in section 2 lights section 1 early.
    std::vector<uint8_t> sec(0x58 * 3, 0);

    sec[2 * 0x58 + 0x34 + 5] = 0x40;
    uint8_t song[0x100] = {};
    uint8_t* b = sec.data();
    uint8_t* e = sec.data() + sec.size();

    std::memcpy(song + 0xF4, &b, 4);
    std::memcpy(song + 0xF8, &e, 4);
    rsxrtest::Restore restore_g_rsxr_string7_on(g_rsxr_string7_on);

    g_rsxr_string7_on = 0;
    Rsxr_String7MaskBackfill(song, 5);
    CHECK_EQ(sec[1 * 0x58 + 0x34 + 5], 0);  // switch off, untouched
    g_rsxr_string7_on = 1;
    Rsxr_String7MaskBackfill(song, 4);
    CHECK_EQ(sec[1 * 0x58 + 0x34 + 4], 0);  // other level, nothing to fill
    Rsxr_String7MaskBackfill(song, 5);
    CHECK_EQ(sec[1 * 0x58 + 0x34 + 5], 0x40);
    CHECK_EQ(sec[0 * 0x58 + 0x34 + 5], 0);

    sec[2 * 0x58 + 0x34 + 7] = 0x80;  // string 7 the same way
    Rsxr_String7MaskBackfill(song, 7);
    CHECK_EQ(sec[1 * 0x58 + 0x34 + 7], 0x80);
    CHECK_EQ(sec[0 * 0x58 + 0x34 + 7], 0);
}

TEST(s7_sections_with_counts_a_section_once) {
    std::vector<uint8_t> sec(0x58 * 4, 0);

    sec[0 * 0x58 + 0x34 + 5] = 0x40;
    sec[1 * 0x58 + 0x34 + 5] = 0x80;
    sec[2 * 0x58 + 0x34 + 5] = 0xC0;
    sec[3 * 0x58 + 0x34 + 5] = 0x3F;
    sec[3 * 0x58 + 0x34 + 6] = 0xC0;  // another level
    CHECK_EQ(RsxrString7_SectionsWith(sec.data(), 4, 5, 0x40), 2);
    CHECK_EQ(RsxrString7_SectionsWith(sec.data(), 4, 5, 0x80), 2);
    CHECK_EQ(RsxrString7_SectionsWith(sec.data(), 4, 5, 0xC0), 3);
}

TEST(s7_glow_colour_is_the_string6_colour_at_full_value) {
    const float grey[3] = {200.0f / 255.0f, 200.0f / 255.0f, 200.0f / 255.0f};
    float out[3];

    RsxrString7_GlowColour(grey, out);
    CHECK(out[0] == 1.0f && out[1] == 1.0f && out[2] == 1.0f);
    const float c[3] = {0.5f, 0.25f, 0.0f};

    RsxrString7_GlowColour(c, out);
    CHECK(out[0] == 1.0f && out[1] == 0.5f && out[2] == 0.0f);
    const float black[3] = {0.0f, 0.0f, 0.0f};

    RsxrString7_GlowColour(black, out);
    CHECK(out[0] == 0.0f && out[1] == 0.0f && out[2] == 0.0f);
}

TEST(s7_targets_need_a_native_guitarstrings) {
    uint8_t gs[rsxrgs::kGsSize] = {};

    CHECK(Rsxr_String7DimTarget(nullptr) == nullptr);
    CHECK(Rsxr_String7DimTarget(gs) == nullptr);
    CHECK(Rsxr_String7BendTarget(gs, 0, 3, 0) == nullptr);
    CHECK(Rsxr_String7BendObject(gs, 1) == nullptr);
    CHECK(Rsxr_String7Pluck(gs, 3, 3) == 0);
}

// The game's own dimming and bend loops end at string 5, so these hooks give them string 6 of a guitar that has one.
TEST(s7_targets_are_string_6_of_a_native_guitarstrings) {
    rsxrtest::Restore restoreStrings(g_rsxr_native_strings), restoreLine(g_rsxr_string7_on),
        restorePorts(g_rsxr_publish_ports);
    uint8_t gs[rsxrgs::kGsSize] = {}, info[rsxrgs::kInfoSize] = {}, objects[4][0x60] = {};
    uint8_t *main[2] = {objects[0], objects[1]}, *ghost[2] = {objects[2], objects[3]};

    g_rsxr_native_strings = g_rsxr_string7_on = g_rsxr_publish_ports = 1;
    RsxrGs_InfoAllocated(info);
    rsxrgs::InitTail(gs, nullptr, info, main, ghost);

    for (uint8_t* object : {objects[0], objects[1], objects[2], objects[3]}) {
        rsxrgs::UncheckedField<uint8_t*>(object, 4) = object;  // its entity
        object[rsxrgs::kObjLoaded] = 1;
    }

    for (const uint8_t n : {uint8_t(6), uint8_t(7), uint8_t(8)}) {
        info[rsxr::kInfoStrings] = n;
        rsxrgs::RefreshCounts(info);
        CHECK(Rsxr_String7DimTarget(gs) == (n > 6 ? objects[0] : nullptr));
        CHECK(Rsxr_String7BendTarget(gs, 0, 3, 0) == (n > 6 ? objects[0] : nullptr));
        CHECK(Rsxr_String7BendObject(gs, 1) == (n > 6 ? objects[2] : nullptr));
    }

    g_rsxr_string7_on = 0;
    CHECK(Rsxr_String7DimTarget(gs) == nullptr);  // the line is off
    CHECK_EQ(RsxrGs_InfoFreeSize(info), rsxrgs::kInfoSize);
}
