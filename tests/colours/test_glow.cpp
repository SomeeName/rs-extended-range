#include "features/colours/colours.h"
#include "features/colours/state.h"
#include "test.h"
#include <windows.h>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <string>
#include <vector>

namespace {
bool Near(const float* a, float r, float g, float b) {
    return std::fabs(a[0] - r) < 1e-6f && std::fabs(a[1] - g) < 1e-6f && std::fabs(a[2] - b) < 1e-6f;
}

std::wstring GlowIni(const char* content) {
    wchar_t dir[MAX_PATH] = {}, path[MAX_PATH] = {};

    GetTempPathW(MAX_PATH, dir);
    GetTempFileNameW(dir, L"r7g", 0, path);
    FILE* f = nullptr;

    _wfopen_s(&f, path, L"wb");

    if (f) {
        std::fputs(content, f);
        std::fclose(f);
    }

    return path;
}
}  // namespace

TEST(rsmods_glow_hue_matches_rsmods_rgb2hsl) {
    const float red[3] = {128 / 255.0f, 0, 0}, green[3] = {0, 1, 0}, grey[3] = {0.5f, 0.5f, 0.5f};
    const float bluish[3] = {1, 0, 0.01f}, rose[3] = {1, 0.31f, 0.353f};
    int h = -1;

    CHECK(rsxrrsmods::Hue(red, &h) && h == 0);
    CHECK(rsxrrsmods::Hue(green, &h) && h == 120);
    // -0.6 truncates to 0 (RSMods' static_cast<int>), not to 359.
    CHECK(rsxrrsmods::Hue(bluish, &h) && h == 0);
    CHECK(rsxrrsmods::Hue(rose, &h) && h == 357);
    CHECK(!rsxrrsmods::Hue(grey, &h));
}

TEST(rsmods_glow_hsl2rgb_negative_hue_keeps_the_stale_colour) {
    float out[3] = {0.1f, 0.2f, 0.3f};

    // RSMods' glow for hue 0 is HSL(-4, 1, 0.5). There is no sextant, so the previous color stays. That is the bug.
    rsxrrsmods::HslToRgb(-4.0f, 1.0f, 0.5f, out);
    CHECK(Near(out, 0.1f, 0.2f, 0.3f));
    rsxrrsmods::HslToRgb(116.0f, 1.0f, 0.5f, out);
    CHECK(Near(out, 1 - (116 / 60.0f - 1), 1, 0));
}

TEST(rsmods_glow_pure_red_gets_the_wrapped_glow) {
    const float red[3] = {128 / 255.0f, 0, 0}, disabled[3] = {0.15f, 0.01f, 0.01f};
    float out[3] = {};

    // RSMods up to 2.0 leaves the Disabled color it made just before in the glow.
    CHECK(rsxrrsmods::CorrectGlow(red, disabled, disabled, out));
    // HSL(356, 1, 0.5) is sextant 5, (v, min, v - v*fract).
    CHECK(Near(out, 1, 0, 1 - (356 / 60.0f - 5)));
}

// Newer RSMods versions wrap the hue or shade the game's own glow, with UseExactColors in 2.0 already.
TEST(rsmods_glow_keeps_the_glow_rsmods_got_right) {
    const float red[3] = {1, 0, 0}, disabled[3] = {0.15f, 0.01f, 0.01f}, glow[3] = {1, 0.02f, 0.1f};
    const float green[3] = {0, 1, 0}, grey[3] = {0.5f, 0.5f, 0.5f}, hue4[3] = {1, 4 / 60.0f + 1e-4f, 0};
    float out[3] = {};

    CHECK(!rsxrrsmods::CorrectGlow(red, disabled, glow, out));
    CHECK(Near(out, 1, 0.02f, 0.1f));
    // Rainbow strings show one color in all three states.
    CHECK(!rsxrrsmods::CorrectGlow(red, red, red, out));
    CHECK(Near(out, 1, 0, 0));

    // The bug needs a hue of 0..3, so a glow like the Disabled color is meant that way on other strings.
    for (const float* enabled : {green, grey, hue4}) {
        CHECK(!rsxrrsmods::CorrectGlow(enabled, disabled, disabled, out));
        CHECK(Near(out, 0.15f, 0.01f, 0.01f));
    }
}

TEST(rsmods_glow_ini_needs_custom_colours) {
    struct {
        const char* ini;
        bool want;
    } cases[] = {
        {"[Toggle Switches]\r\nCustomStringColors=2\r\n", true},
        {"[Toggle Switches]\r\nCustomStringColors=1\r\n", false},
        {"[Toggle Switches]\r\nCustomStringColors=0\r\n", false},
        {"", false},
    };

    for (const auto& c : cases) {
        const auto p = GlowIni(c.ini);

        CHECK_EQ(rsxrrsmods::ReadCustomGlow(p.c_str()), c.want);
        DeleteFileW(p.c_str());
    }

    CHECK(!rsxrrsmods::ReadCustomGlow(nullptr));
}

TEST(rsmods_glow_pointer_reads_enabled_in_both_layouts) {
    const uintptr_t savedFix = g_rsxr_glow_fix, savedNative = g_rsxr_native_colours;
    std::vector<uint8_t> mgr(rsxrcolour::kSize);
    float red[3] = {128 / 255.0f, 0, 0}, green[3] = {0, 1, 0}, glow[3] = {0.02f, 0.01f, 0};
    float disabled[3] = {0.02f, 0.01f, 0}, right[3] = {1, 0.1f, 0.1f};

    for (uintptr_t native = 0; native < 2; ++native) {
        g_rsxr_native_colours = native;
        std::memset(mgr.data(), 0, mgr.size());
        *reinterpret_cast<uint32_t*>(&mgr[0x348]) = 1;  // colorblind mode
        // State 1 of string 0 is red, string 1 green. Stock 0x368 + mode*0x2A0, native 0xDF0 + mode*0x380.
        const uint32_t enabled0 = rsxrcolour::PtrOffset(1, 1, 0);

        CHECK_EQ(enabled0, native ? 0xDF0u + 0x380u : 0x368u + 0x2A0u);
        *reinterpret_cast<float**>(&mgr[enabled0]) = red;
        *reinterpret_cast<float**>(&mgr[enabled0 + 4]) = green;
        *reinterpret_cast<float**>(&mgr[rsxrcolour::PtrOffset(1, 2, 0)]) = disabled;
        *reinterpret_cast<float**>(&mgr[rsxrcolour::PtrOffset(1, 2, 1)]) = disabled;
        g_rsxr_glow_fix = 0;
        CHECK(Rsxr_GlowFixPtr(glow, mgr.data(), 0) == glow);
        g_rsxr_glow_fix = 1;
        const float* fixed = Rsxr_GlowFixPtr(glow, mgr.data(), 0);

        CHECK(fixed != glow && Near(fixed, 1, 0, 1 - (356 / 60.0f - 5)));
        CHECK(Rsxr_GlowFixPtr(right, mgr.data(), 0) == right);  // not the Disabled color, so RSMods made it
        CHECK(Rsxr_GlowFixPtr(glow, mgr.data(), 1) == glow);
        CHECK(Rsxr_GlowFixPtr(glow, mgr.data(), 6) == glow);  // strings 6 and 7 use RSXR's own colors
        *reinterpret_cast<uint32_t*>(&mgr[0x348]) = 2;
        CHECK(Rsxr_GlowFixPtr(glow, mgr.data(), 0) == glow);
    }

    g_rsxr_glow_fix = savedFix;
    g_rsxr_native_colours = savedNative;
}

TEST(rsmods_glow_skips_the_bass_low_b_slot) {
    const uintptr_t savedFix = g_rsxr_glow_fix, savedNative = g_rsxr_native_colours;
    std::vector<uint8_t> mgr(rsxrcolour::kSize);
    float glow[3] = {1, 0.95f, 0.95f}, disabled[3] = {1, 0.95f, 0.95f};
    // A bass song points slot 4 at the low B's own colors (SwapBassLowB), a white with a red tint, hue 0.
    float* lowB = rsxrcolour::g_colour.rgb[0][1][0];
    const float saved[3] = {lowB[0], lowB[1], lowB[2]};

    lowB[0] = 1;
    lowB[1] = lowB[2] = 0xF2 / 255.0f;
    g_rsxr_native_colours = 1;
    g_rsxr_glow_fix = 1;
    *reinterpret_cast<float**>(&mgr[rsxrcolour::PtrOffset(0, 1, 4)]) = lowB;
    *reinterpret_cast<float**>(&mgr[rsxrcolour::PtrOffset(0, 2, 4)]) = disabled;
    CHECK(Rsxr_GlowFixPtr(glow, mgr.data(), 4) == glow);

    // The same color from RSMods' own table still gets RSMods' glow.
    float own[3] = {lowB[0], lowB[1], lowB[2]};

    *reinterpret_cast<float**>(&mgr[rsxrcolour::PtrOffset(0, 1, 4)]) = own;
    CHECK(Rsxr_GlowFixPtr(glow, mgr.data(), 4) != glow);

    for (int i = 0; i < 3; ++i) {
        lowB[i] = saved[i];
    }

    g_rsxr_glow_fix = savedFix;
    g_rsxr_native_colours = savedNative;
}
