#include "features/colours/colours.h"
#include "ramp_fixture.h"
#include "test.h"
#include <algorithm>
#include <string>

namespace {
using rsxrfix::Stock;
const uint32_t kRgb[2] = {0xC8C8C8, 0x00FFFF};
}  // namespace

TEST(ramp_taps_follow_d3d9_texel_centres) {
    // stock row i on 128 lines: c = 8i + 3.5 -> lines 8i+3, 8i+4 at 1/2 each; point = 8i+4
    const auto b = RsxrRamp_Taps(15, 32, 128, true);  // row 7

    CHECK(b.size() == 2 && b[0].line == 59 && b[0].w4 == 2 && b[1].line == 60 && b[1].w4 == 2);
    const auto p = RsxrRamp_Taps(15, 32, 128, false);

    CHECK(p.size() == 1 && p[0].line == 60);
    const auto l3 = RsxrRamp_Taps(15, 32, 16, true);  // h = 16: c = 7.0 -> one line, weight 1

    CHECK(l3.size() == 1 && l3[0].line == 7 && l3[0].w4 == 4);
}

TEST(ramp_taps_clamp_and_never_drop_a_nonzero_line) {
    const auto lo = RsxrRamp_Taps(1, 32, 8, true);  // c = -0.25: clamp to line 0

    CHECK(lo.size() == 1 && lo[0].line == 0 && lo[0].w4 == 4);
    const auto hi = RsxrRamp_Taps(31, 32, 8, true);  // c = 7.25: clamp to line 7

    CHECK(hi.size() == 1 && hi[0].line == 7 && hi[0].w4 == 4);
    const auto odd = RsxrRamp_Taps(57, 128, 8, true);  // c = 3.0625: weights 15/16, 1/16 (not quarters)

    CHECK(odd.size() == 2 && odd[0].line == 3 && odd[1].line == 4 && odd[1].w4 >= 1);
    CHECK(RsxrRamp_Protected(1).size() == 1 && RsxrRamp_Protected(1)[0]);
}

TEST(ramp_v6_taps_on_level0_and_1) {
    const auto a = RsxrRamp_Taps(57, 128, 128, true);

    CHECK(a.size() == 2 && a[0].line == 56 && a[1].line == 57);
    const auto b = RsxrRamp_Taps(57, 128, 64, true);

    CHECK(b.size() == 1 && b[0].line == 28);
    const auto c = RsxrRamp_Taps(121, 128, 128, true);

    CHECK(c.size() == 2 && c[0].line == 120 && c[1].line == 121);
    CHECK(kRsxrV6[0] == 57.0f / 128.0f && kRsxrV6[1] == 121.0f / 128.0f);
}

// The eighth string's band: V7 = 62/128 and 126/128, lines 61-62 and 125-126 at height 128, clear of every stock
// tap and of V6; at 64 lines it would hit row 7's taps, so only level 0 carries it and V6 keeps level 1.
TEST(ramp_v7_band_for_the_eighth_string) {
    const uint32_t rgb8[2] = {0x00D6B2, 0xFF00FF};
    const auto stock = Stock(9);
    const auto b = RsxrRamp_Build(stock, kRgb, rgb8);
    const auto chk = RsxrRamp_Verify(stock, b, kRgb, rgb8);

    CHECK(chk.exact && chk.v6Pure);
    CHECK_EQ(b.customLevels, 2u);
    CHECK_EQ(chk.changedLines, 2u + 2u + 2u + 2u + 1u + 1u);  // L0: 56,57,120,121 + 61,62,125,126; L1: 28,60
    CHECK(kRsxrV7[0] == 62.0f / 128.0f && kRsxrV7[1] == 126.0f / 128.0f);
    const auto& s0 = stock[0];
    const auto& d0 = b.levels[0];

    CHECK(d0.px[61 * s0.w] != s0.px[61 * s0.w] && d0.px[126 * s0.w] != s0.px[126 * s0.w]);
    CHECK(d0.px[61 * s0.w] != d0.px[57 * s0.w]);  // its own colour, not string 6's
    // Without rgb8 the V7 lines stay stock (6/7-string build unchanged).
    const auto plain = RsxrRamp_Build(stock, kRgb);

    CHECK(plain.levels[0].px[61 * s0.w] == s0.px[61 * s0.w]);
    // A V7 line painted with the wrong colour fails the purity check.
    CHECK(!RsxrRamp_Verify(stock, b, kRgb, kRgb).v6Pure);
}

TEST(ramp_copy_keeps_every_protected_line_at_every_level) {
    for (unsigned levels = 1; levels <= 9; ++levels) {
        const auto stock = Stock(levels);
        const auto b = RsxrRamp_Build(stock, kRgb);
        const auto chk = RsxrRamp_Verify(stock, b, kRgb);

        CHECK(chk.exact);

        for (unsigned k = 0; k < levels; ++k) {
            const auto prot = RsxrRamp_Protected(stock[k].h);

            for (unsigned y = 0; y < stock[k].h; ++y) {
                if (prot[y]) {
                    for (unsigned x = 0; x < stock[k].w; ++x) {
                        CHECK_EQ(b.levels[k].px[y * stock[k].w + x], stock[k].px[y * stock[k].w + x]);
                    }
                }
            }
        }
    }
}

TEST(ramp_custom_band_is_pure_at_v6_on_levels_0_and_1) {
    const auto stock = Stock(9);
    const auto b = RsxrRamp_Build(stock, kRgb);

    CHECK_EQ(b.customLevels, 2u);  // copy layout: 128 and 64 lines; at 32 lines V6 hits row 6's taps
    CHECK(RsxrRamp_Verify(stock, b, kRgb).v6Pure);
    CHECK_EQ(RsxrRamp_Verify(stock, b, kRgb).changedLines, 2u + 2u + 1u + 1u);  // L0: 56,57,120,121; L1: 28,60
}

TEST(ramp_v6_on_a_foreign_16x8_texture_reads_row_7_or_15) {
    for (int m = 0; m < 2; ++m) {
        for (bool bil : {true, false}) {
            for (const auto& t : RsxrRamp_Taps(kRsxrV6Num[m], kRsxrBandDen, 128, bil)) {
                CHECK(t.line / 8 == kRsxrRow6[m]);
            }
        }
    }
}

TEST(ramp_custom_line_is_the_recoloured_stock_row) {
    auto stock = Stock(1);

    for (unsigned y = 56; y < 64; ++y) {
        for (unsigned x = 0; x < 256; ++x) {
            stock[0].px[y * 256 + x] = 0x00909090;  // grey anchor
        }
    }

    const uint32_t rgb[2] = {0xC8C8C8, 0x4C4C4C};
    const auto b = RsxrRamp_Build(stock, rgb);

    CHECK_EQ(b.levels[0].px[56 * 256 + 10], 0x00C8C8C8u);  // anchor -> colour, alpha byte copied
}

TEST(ramp_verify_detects_a_changed_protected_texel) {
    const auto stock = Stock(4);
    auto b = RsxrRamp_Build(stock, kRgb);

    b.levels[2].px[5 * b.levels[2].w + 3] ^= 1;  // at 32 lines every line is a stock tap (c = 2i + 0.5)
    CHECK(!RsxrRamp_Verify(stock, b, kRgb).exact);
    auto c = RsxrRamp_Build(stock, kRgb);

    c.levels[0].px[56 * 256 + 3] ^= 1;  // a stamped line with the wrong content
    const auto chk = RsxrRamp_Verify(stock, c, kRgb);

    CHECK(chk.exact && !chk.v6Pure);
    auto d = RsxrRamp_Build(stock, kRgb);

    d.levels[0].px[0] ^= 1;  // an unprotected, unstamped line (line 0) changed
    CHECK(!RsxrRamp_Verify(stock, d, kRgb).exact);
}

TEST(ramp_plan_policy) {
    // A Swap copy keeps the stock format (MakeCopy uses the stock description; test_d3d_ramp checks it).
    CHECK(RsxrRamp_Plan({22, 256, 128, 1, 1, 0}).verdict == RsxrRampVerdict::Paint);
    CHECK(RsxrRamp_Plan({21, 256, 128, 9, 1, 0}).verdict == RsxrRampVerdict::Paint);   // levels: no limit
    CHECK(RsxrRamp_Plan({22, 256, 128, 1, 0, 0}).verdict == RsxrRampVerdict::Refuse);  // DEFAULT pool
    CHECK(RsxrRamp_Plan({22, 256, 256, 1, 1, 0}).verdict == RsxrRampVerdict::Refuse);  // size
    const uint32_t dxt1 = 0x31545844;                                                  // MAKEFOURCC('D','X','T','1')

    CHECK(RsxrRamp_Plan({dxt1, 256, 128, 1, 1, 0}).verdict == RsxrRampVerdict::Refuse);
    CHECK(RsxrRamp_Plan({23 /*R5G6B5*/, 256, 128, 1, 1, 0}).verdict == RsxrRampVerdict::Refuse);
    CHECK(RsxrRamp_Plan({22, 256, 128, 1, 1, 0x400 /*AUTOGENMIPMAP*/}).verdict == RsxrRampVerdict::Refuse);
    CHECK(RsxrRamp_Plan({22, 256, 128, 0, 1, 0}).verdict == RsxrRampVerdict::Refuse);  // no levels
}

TEST(ramp_hash_and_row_stats) {
    const auto a = Stock(2), b = Stock(2);

    CHECK_EQ(RsxrRamp_Hash(a), RsxrRamp_Hash(b));
    auto c = Stock(2);

    c[1].px[0] ^= 1;
    CHECK(RsxrRamp_Hash(a) != RsxrRamp_Hash(c));
    CHECK_EQ(RsxrRamp_RowStats(a[0]).nonUniformRows, 16u);
    RsxrImage u;  // 16 uniform rows, rows 7 and 15 grey

    u.w = 4;
    u.h = 128;
    u.px.resize(4 * 128);

    for (unsigned y = 0; y < 128; ++y) {
        for (unsigned x = 0; x < 4; ++x) {
            const unsigned row = y / 8;

            u.px[y * 4 + x] = (row == 7 || row == 15) ? 0x00808080u + x : 0x00102030u + x;
        }
    }

    const auto s = RsxrRamp_RowStats(u);

    CHECK(s.nonUniformRows == 0 && !s.grey7 && !s.grey15);  // +x breaks R=G=B

    for (unsigned y = 56; y < 64; ++y) {
        for (unsigned x = 0; x < 4; ++x) {
            u.px[y * 4 + x] = 0x00777777u;
        }
    }

    CHECK(RsxrRamp_RowStats(u).grey7);
}

namespace {
uint32_t Px(uint8_t r, uint8_t g, uint8_t b) {
    return 0xFF000000u | (uint32_t(r) << 16) | (uint32_t(g) << 8) | b;
}

// One 256x128 level, every texel `px`.
RsxrImage Flat(uint32_t px) {
    RsxrImage im;

    im.w = 256;
    im.h = 128;
    im.px.assign(size_t(im.w) * im.h, px);

    return im;
}
}  // namespace

TEST(ramp_row_spread_reports_range_and_line_to_line_difference) {
    RsxrImage im = Flat(Px(0x90, 0x90, 0x90));

    im.px[size_t(57) * im.w + 10] = Px(0x80, 0x90, 0xA0);  // a band line of row 7 differs in column 10
    im.px[size_t(60) * im.w + 11] = Px(0x10, 0x90, 0x90);
    const RsxrRowSpread s7 = RsxrRamp_RowSpread(im, 7);

    CHECK_EQ(unsigned(s7.lo[0]), 0x10u);
    CHECK_EQ(unsigned(s7.hi[0]), 0x90u);
    CHECK_EQ(unsigned(s7.lo[2]), 0x90u);
    CHECK_EQ(unsigned(s7.hi[2]), 0xA0u);
    CHECK_EQ(unsigned(s7.spread[0]), 0x80u);  // column 11: 0x10 against 0x90
    CHECK_EQ(unsigned(s7.spread[1]), 0u);
    CHECK_EQ(unsigned(s7.spread[2]), 0x10u);
    const RsxrRowSpread s15 = RsxrRamp_RowSpread(im, 15);

    CHECK(s15.spread[0] == 0 && s15.spread[1] == 0 && s15.spread[2] == 0);
    CHECK(s15.lo[0] == 0x90 && s15.hi[0] == 0x90);
    const RsxrRowSpread none = RsxrRamp_RowSpread(RsxrImage{}, 7);

    CHECK(none.hi[0] == 0 && none.spread[0] == 0);
}

TEST(ramp_kind_tells_grey_rows_from_rainbow_rows_by_the_point_lines) {
    RsxrImage grey = Flat(Px(0x90, 0x90, 0x90));

    CHECK(RsxrRamp_Kind(grey) == RsxrRampKind::FixedGrey);
    // Our own band lines (coloured) do not change the verdict: a ramp painted before is still recognised.
    grey.px[size_t(57) * grey.w] = Px(0xFF, 0, 0);
    CHECK(RsxrRamp_Kind(grey) == RsxrRampKind::FixedGrey);
    RsxrImage rainbow = Flat(Px(0x20, 0xC0, 0x40));  // every row the same hue: rows 7/15 equal rows 5/13

    CHECK(RsxrRamp_Kind(rainbow) == RsxrRampKind::FollowsString5);
    rainbow.px[size_t(44) * rainbow.w + 7] = Px(1, 2, 3);  // row 5's point line (44) differs from row 7's
    CHECK(RsxrRamp_Kind(rainbow) == RsxrRampKind::Other);
    CHECK(RsxrRamp_Kind(RsxrImage{}) == RsxrRampKind::Other);
    CHECK(std::string(RsxrRamp_KindName(RsxrRampKind::FollowsString5)).find("rainbow") != std::string::npos);
}

TEST(ramp_band_on_a_coloured_row_follows_its_lightness) {
    // A rainbow row: the band takes the configured colour, shaded by the row's HSL lightness ((max + min + 1) / 2).
    std::vector<RsxrImage> lv{Flat(Px(0xFF, 0x00, 0x00))};  // pure red: lightness 0x80
    const uint32_t rgb[2] = {0x00FF00, 0x0000FF};
    const RsxrRampBuild b = RsxrRamp_Build(lv, rgb);
    const uint32_t band = b.levels[0].px[size_t(57) * 256];

    CHECK_EQ(band & 0xFFFFFFu, uint32_t(Rsxr_Recolor(0x80, kRsxrAnchor[0], 0xFF)) << 8);
    CHECK(RsxrRamp_Verify(lv, b, rgb).exact && RsxrRamp_Verify(lv, b, rgb).v6Pure);
    // A grey row: lightness is the grey value itself, as before.
    std::vector<RsxrImage> g{Flat(Px(0x48, 0x48, 0x48))};
    const uint32_t greyBand = RsxrRamp_Build(g, rgb).levels[0].px[size_t(57) * 256];

    CHECK_EQ((greyBand >> 8) & 0xFFu, unsigned(Rsxr_Recolor(0x48, kRsxrAnchor[0], 0xFF)));
}

TEST(ramp_unpainted_mips_warns_only_when_lower_levels_keep_the_stock_blend) {
    CHECK(!RsxrRamp_UnpaintedMips(1, 1));  // the stock and RSMods ramps: one level, painted
    CHECK(!RsxrRamp_UnpaintedMips(2, 2));  // every level painted
    CHECK(RsxrRamp_UnpaintedMips(2, 1));
    CHECK(RsxrRamp_UnpaintedMips(8, 2));   // 256x128 with a full chain: levels 2-7 keep the stock blend
    CHECK(!RsxrRamp_UnpaintedMips(8, 0));  // not painted at all: the refusal is logged elsewhere
    CHECK(!RsxrRamp_UnpaintedMips(0, 0));
    // A one-level ramp as the painter builds it.
    std::vector<RsxrImage> lv{Flat(Px(0x90, 0x90, 0x90))};
    const RsxrRampBuild b = RsxrRamp_Build(lv, kRgb);

    CHECK_EQ(b.customLevels, 1u);
    CHECK(!RsxrRamp_UnpaintedMips(unsigned(lv.size()), b.customLevels));
}
