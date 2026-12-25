// RSMods' own note ramps, painted in place at their first bind. Grey and rainbow rows, what is left alone, the
// private data tag that marks a ramp done, recolor and the log budget.
#include "d3d/swap.h"
#include "swap_fixture.h"
#include "test.h"
#include <algorithm>
#include <string>
#include <vector>

using namespace rsxrswapfix;

namespace {
constexpr unsigned kW = 256, kLinesPerRow = 8;

// An RSMods-like ramp with uniform rows, grey rows 7 and 15 and A8R8G8B8. Rows 0-5 differ from UniformStock.
std::vector<RsxrImage> RsmodsRamp() {
    auto lv = rsxrfix::UniformStock(1);

    for (unsigned y = 0; y < 6 * kLinesPerRow; ++y) {
        for (unsigned x = 0; x < kW; ++x) {
            lv[0].px[size_t(y) * kW + x] ^= 0x00400000u;
        }
    }

    return lv;
}

void CopyRow(RsxrImage& im, unsigned from, unsigned to) {
    for (unsigned k = 0; k < kLinesPerRow; ++k) {
        std::copy_n(&im.px[size_t(from * kLinesPerRow) * kW], kW, &im.px[size_t(to * kLinesPerRow + k) * kW]);
    }
}

// Rainbow notes. RSMods copies string 5's colored rows into rows 6/7 and 14/15.
std::vector<RsxrImage> RainbowRamp() {
    auto lv = RsmodsRamp();

    for (unsigned x = 0; x < kW; ++x) {
        for (unsigned k = 0; k < kLinesPerRow; ++k) {
            lv[0].px[size_t(5 * kLinesPerRow + k) * kW + x] = 0xFF000000u | (x << 16) | ((255 - x) << 8) | 0x40;
            lv[0].px[size_t(13 * kLinesPerRow + k) * kW + x] = 0xFF000000u | (x << 8) | 0x20;
        }
    }

    for (unsigned r : {6u, 7u}) {
        CopyRow(lv[0], 5, r);
    }

    for (unsigned r : {14u, 15u}) {
        CopyRow(lv[0], 13, r);
    }

    return lv;
}

void BeginRsmods(IDirect3DDevice9* dev, bool rsmods = true) {
    RsxrSwapCfg cfg = kCfg;

    cfg.rsmods = rsmods;
    Begin(cfg);
    RsxrSwap_InstallOn(dev);
}
}  // namespace

TEST(d3d_rsmods_ramp_is_painted_in_place_at_its_first_bind) {
    Device d;
    if (!rsxrd3d::Have(d)) {
        return;
    }

    BeginRsmods(d.dev);
    const auto lv = RsmodsRamp();
    IDirect3DTexture9* rsm = rsxrd3d::MakeTex(d.dev, lv, D3DFMT_A8R8G8B8);
    Capturing cap;

    d.dev->SetTexture(1, rsm);  // RSMods binds its ramp after the game's
    CHECK(Bound(d.dev, 1) == static_cast<IDirect3DBaseTexture9*>(rsm));
    const std::vector<RsxrImage> painted = rsxrd3d::ReadTex(rsm);
    const uint32_t rgb8[2] = {rsxrcolour::Colour8(0), rsxrcolour::Colour8(1)};

    CHECK(rsxrd3d::SameImages(painted, Expected(lv)));
    CHECK(!painted.empty() && rsxrfix::BandsHold(painted[0], kCfg.rgb, rgb8));
    CHECK(Logged("ramp: RSMods ramp", "fmt=21 pool=1 levels=1 256x128"));
    CHECK(Logged("grey rows 7/15; painted, read-back ok (C8C8C8 / 00FFFF)"));
    const size_t lines = Lines().size();

    d.dev->SetTexture(1, rsm);  // tagged, so nothing read and nothing logged
    CHECK_EQ(Lines().size(), lines);
    CHECK_EQ(Refs(rsm), 1ul);
    RsxrSwapStats st{};

    RsxrSwap_Stats(&st);
    CHECK_EQ(st.rsmodsPainted, 1u);
    End(d.dev);
    CHECK_EQ(rsm->Release(), 0ul);
}

TEST(d3d_rsmods_rainbow_ramp_gets_the_extra_strings_own_colours) {
    Device d;
    if (!rsxrd3d::Have(d)) {
        return;
    }

    BeginRsmods(d.dev);
    const auto lv = RainbowRamp();
    IDirect3DTexture9* rsm = rsxrd3d::MakeTex(d.dev, lv, D3DFMT_A8R8G8B8);
    Capturing cap;

    d.dev->SetTexture(1, rsm);
    CHECK(Logged("rows 7/15 follow string 5 (rainbow); painted"));
    CHECK(rsxrd3d::SameImages(rsxrd3d::ReadTex(rsm), Expected(lv)));
    End(d.dev);
    CHECK_EQ(rsm->Release(), 0ul);
}

TEST(d3d_rsmods_ramp_without_rsmods_or_on_another_stage_is_untouched) {
    Device d;
    if (!rsxrd3d::Have(d)) {
        return;
    }

    const auto lv = RsmodsRamp();

    for (bool rsmods : {false, true}) {
        BeginRsmods(d.dev, rsmods);
        IDirect3DTexture9* rsm = rsxrd3d::MakeTex(d.dev, lv, D3DFMT_A8R8G8B8);

        d.dev->SetTexture(rsmods ? 0 : 1, rsm);
        CHECK(rsxrd3d::SameImages(rsxrd3d::ReadTex(rsm), lv));
        End(d.dev);
        CHECK_EQ(rsm->Release(), 0ul);
    }
}

TEST(d3d_rsmods_non_ramp_textures_are_left_alone_and_read_once) {
    Device d;
    if (!rsxrd3d::Have(d)) {
        return;
    }

    BeginRsmods(d.dev);
    auto lv = RsmodsRamp();

    lv[0].px[size_t(60) * kW + 3] = 0xFF102030u;  // row 7's point line is neither grey nor row 5's
    IDirect3DTexture9* odd = rsxrd3d::MakeTex(d.dev, lv, D3DFMT_A8R8G8B8);
    IDirect3DTexture9* x8 = rsxrd3d::MakeTex(d.dev, RsmodsRamp());  // X8R8G8B8 is not RSMods' format
    Capturing cap;

    d.dev->SetTexture(1, odd);
    d.dev->SetTexture(1, x8);
    CHECK(Logged("not a note ramp; not painted: rows 7/15 are neither grey nor string 5's"));
    const size_t lines = Lines().size();

    d.dev->SetTexture(1, odd);
    CHECK_EQ(Lines().size(), lines);
    CHECK(rsxrd3d::SameImages(rsxrd3d::ReadTex(odd), lv));
    CHECK(rsxrd3d::SameImages(rsxrd3d::ReadTex(x8), RsmodsRamp()));
    RsxrSwapStats st{};

    RsxrSwap_Stats(&st);
    CHECK_EQ(st.rsmodsLeft, 1u);
    End(d.dev);
    odd->Release();
    x8->Release();
}

TEST(d3d_rsmods_ramp_is_painted_again_after_a_colour_change) {
    Device d;
    if (!rsxrd3d::Have(d)) {
        return;
    }

    BeginRsmods(d.dev);
    const auto lv = RsmodsRamp();
    IDirect3DTexture9* rsm = rsxrd3d::MakeTex(d.dev, lv, D3DFMT_A8R8G8B8);
    RsxrSwapCfg next = kCfg;

    d.dev->SetTexture(1, rsm);
    next.rgb[0] = 0x00FF00;
    RsxrSwap_RequestRecolour(next.rgb);
    d.dev->SetTexture(1, rsm);
    CHECK(rsxrd3d::SameImages(rsxrd3d::ReadTex(rsm), Expected(lv, next)));
    End(d.dev);
    CHECK_EQ(rsm->Release(), 0ul);
}

TEST(d3d_rsmods_ramp_lines_stop_after_the_log_budget) {
    Device d;
    if (!rsxrd3d::Have(d)) {
        return;
    }

    constexpr unsigned kRamps = 60;  // more than the budget, rainbow notes make 180

    BeginRsmods(d.dev);
    std::vector<IDirect3DTexture9*> ramps;
    Capturing cap;

    for (unsigned i = 0; i < kRamps; ++i) {
        ramps.push_back(rsxrd3d::MakeTex(d.dev, RsmodsRamp(), D3DFMT_A8R8G8B8));
        d.dev->SetTexture(1, ramps.back());
    }

    CHECK(Logged("further RSMods ramp lines not logged"));
    CHECK(Lines().size() < kRamps);
    CHECK(rsxrd3d::SameImages(rsxrd3d::ReadTex(ramps.back()), Expected(RsmodsRamp())));
    End(d.dev);

    for (auto* t : ramps) {
        t->Release();
    }
}
