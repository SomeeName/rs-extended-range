// Inspect refuses what cannot be painted. PaintInPlace writes only the band lines and reads back.
#include "d3d/swap_texio.h"
#include "d3d_fixture.h"
#include "ramp_fixture.h"
#include "test.h"
#include <cstdio>
#include <cstring>
#include <string>
#include <vector>

namespace {
const uint32_t kRgb[2] = {0xC8C8C8, 0x00FFFF};

unsigned ChangedLines(const std::vector<RsxrImage>& a, const std::vector<RsxrImage>& b) {
    unsigned n = 0;

    for (size_t k = 0; k < a.size(); ++k) {
        for (unsigned y = 0; y < a[k].h; ++y) {
            n += std::memcmp(&a[k].px[size_t(y) * a[k].w], &b[k].px[size_t(y) * a[k].w], size_t(a[k].w) * 4) != 0;
        }
    }

    return n;
}
}  // namespace

TEST(d3d_paint_in_place_writes_only_the_band_lines) {
    rsxrd3d::Device d;
    if (!rsxrd3d::Have(d)) {
        return;
    }

    const auto lv = rsxrfix::Stock(9);
    IDirect3DTexture9* t = rsxrd3d::MakeTex(d.dev, lv);
    rsxrswap::Inspection in;
    char why[200] = {};

    CHECK(rsxrswap::Inspect(t, in, why, sizeof why));
    CHECK(in.read && in.levels == 9 && in.lv.size() == 9);
    rsxrswap::PaintReport rep;

    CHECK(rsxrswap::PaintInPlace(t, in, kRgb, rep, why, sizeof why));
    const uint32_t rgb8[2] = {rsxrcolour::Colour8(0), rsxrcolour::Colour8(1)};
    const auto want = RsxrRamp_Build(lv, kRgb, rgb8);

    CHECK(rsxrd3d::SameImages(rsxrd3d::ReadTex(t), want.levels));
    CHECK_EQ(rep.customLevels, want.customLevels);
    CHECK_EQ(rep.lines, ChangedLines(lv, want.levels));
    CHECK(rep.lines > 0);
    t->Release();
}

TEST(d3d_paint_in_place_paints_the_given_colours) {
    rsxrd3d::Device d;
    if (!rsxrd3d::Have(d)) {
        return;
    }

    IDirect3DTexture9* t = rsxrd3d::MakeTex(d.dev, rsxrfix::UniformStock(1));
    const uint32_t rgb8[2] = {rsxrcolour::Colour8(0), rsxrcolour::Colour8(1)};
    rsxrswap::Inspection in;
    rsxrswap::PaintReport rep;
    char why[200] = {};

    CHECK(rsxrswap::Inspect(t, in, why, sizeof why));
    CHECK(rsxrswap::PaintInPlace(t, in, kRgb, rep, why, sizeof why));
    CHECK_EQ(rep.lines, 8u);  // two lines for each of the two strings and colour modes
    const std::vector<RsxrImage> painted = rsxrd3d::ReadTex(t);

    CHECK(!painted.empty() && rsxrfix::BandsHold(painted[0], kRgb, rgb8));
    t->Release();
}

TEST(d3d_inspect_refuses_a_size_or_format_it_cannot_paint) {
    rsxrd3d::Device d;
    if (!rsxrd3d::Have(d)) {
        return;
    }

    IDirect3DTexture9* tiny = nullptr;
    IDirect3DTexture9* dxt = nullptr;

    CHECK(SUCCEEDED(d.dev->CreateTexture(16, 8, 1, 0, D3DFMT_X8R8G8B8, D3DPOOL_MANAGED, &tiny, nullptr)));
    CHECK(SUCCEEDED(d.dev->CreateTexture(256, 128, 1, 0, D3DFMT_DXT5, D3DPOOL_MANAGED, &dxt, nullptr)));
    if (!tiny || !dxt) {
        return;
    }

    rsxrswap::Inspection in;
    char why[200] = {};

    CHECK(!rsxrswap::Inspect(tiny, in, why, sizeof why));
    CHECK_EQ(std::string(why), std::string("level 0 is not 256x128"));
    CHECK(!in.read);
    rsxrswap::Inspection in2;

    CHECK(!rsxrswap::Inspect(dxt, in2, why, sizeof why));
    CHECK_EQ(std::string(why), std::string("DXT ramps are not painted"));
    char desc[320];

    rsxrswap::Describe(in2, desc, sizeof desc);
    CHECK_EQ(std::string(desc), std::string("fmt=894720068 pool=1 levels=1 256x128 usage=00000000"));
    tiny->Release();
    dxt->Release();
}

TEST(d3d_describe_names_rows_7_and_15_with_their_spread) {
    rsxrd3d::Device d;
    if (!rsxrd3d::Have(d)) {
        return;
    }

    IDirect3DTexture9* t = rsxrd3d::MakeTex(d.dev, rsxrfix::UniformStock(1));
    rsxrswap::Inspection in;
    char why[200] = {}, desc[320] = {};

    CHECK(rsxrswap::Inspect(t, in, why, sizeof why));
    rsxrswap::Describe(in, desc, sizeof desc);
    CHECK_EQ(std::string(desc),
             std::string("fmt=22 pool=1 levels=1 256x128 usage=00000000; row 7 (lines 56-63): R 0-255 "
                         "G 0-255 B 0-255 spread 0/0/0; row 15 (lines 120-127): R 0-255 G 0-255 "
                         "B 0-255 spread 0/0/0"));
    t->Release();
}
