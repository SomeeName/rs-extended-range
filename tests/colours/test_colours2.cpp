#include "features/colours/state.h"
#include "features/publish/publish.h"
#include "features/strings/strings.h"
#include "test.h"
#include "testutil.h"
#include <cmath>
#include <cstdint>
#include <cstring>

namespace {
bool NearRgb(const float* got, float r, float g, float b) {
    return std::fabs(got[0] - r) < 1e-5f && std::fabs(got[1] - g) < 1e-5f && std::fabs(got[2] - b) < 1e-5f;
}
}  // namespace

// The game builds its ColourManager about 12 s after launch. A manager that exists when the CM sites are written
// keeps the stock 6-column layout, so native_colours must be refused.
TEST(colours2_existing_manager_is_detected) {
    void* global = nullptr;

    CHECK(rsxrcolour::ExistingManager(0) == nullptr);
    CHECK(rsxrcolour::ExistingManager(reinterpret_cast<uintptr_t>(&global)) == nullptr);
    int mgr = 0;

    global = &mgr;
    CHECK(rsxrcolour::ExistingManager(reinterpret_cast<uintptr_t>(&global)) == &mgr);
}

// The extra strings' columns exist only in the native table, so the offsets must follow the layout switch.
TEST(colours2_offsets_follow_the_layout_switch) {
    rsxrtest::Restore restoreNative(g_rsxr_native_colours);

    g_rsxr_native_colours = 1;
    CHECK_EQ(rsxrcolour::PtrOffset(0, 1, 6), uint32_t(rsxrcolour::kPtr + 4 * 14));
    CHECK_EQ(rsxrcolour::UVOffset(1, 2, 3), uint32_t(rsxrcolour::kUV + 4 * ((28 + 2) * 8 + 3)));
    g_rsxr_native_colours = 0;
    CHECK_EQ(rsxrcolour::PtrOffset(0, 1, 5), uint32_t(0x350 + 4 * 11));
    CHECK_EQ(rsxrcolour::UVOffset(1, 2, 3), uint32_t(0x890 + 4 * ((28 + 2) * 6 + 3)));
}

// With the native ports a guitar shows the count it was built with (info +0x0B), whatever song or tuner is up.
// Capacity is 8 strings, 4 for bass.
TEST(colours2_active_count_is_the_build_count_with_the_ports) {
    rsxrtest::Restore restore_g_rsxr_publish_ports(g_rsxr_publish_ports);

    g_rsxr_publish_ports = 1;

    struct Case {
        uint8_t built, active, loaded;
    };

    for (const Case c : {Case{6, 6, 8}, Case{7, 7, 8}, Case{8, 8, 8}, Case{4, 4, 4}, Case{5, 6, 8}, Case{9, 8, 8}}) {
        uint8_t info[0x48] = {};

        info[0x0B] = c.built;
        info[0x40] = 6;  // a stale active count does not matter
        rsxrgs::RefreshCounts(info);
        CHECK_EQ(int(info[0x40]), int(c.active));
        CHECK_EQ(int(info[0x41]), int(c.loaded));
    }

    uint8_t info[0x48] = {};

    info[0x0B] = 7;
    info[0x20] = 2;
    rsxrgs::RefreshCounts(info);  // the tail's mode[6] and mode[7] mirror string 0's
    CHECK_EQ(int(info[0x38]), 2);
    CHECK_EQ(int(info[0x3C]), 2);
    uint8_t bass[0x48] = {};

    bass[0x0B] = 4;
    bass[0x20] = 2;
    rsxrgs::RefreshCounts(bass);
    CHECK_EQ(int(bass[0x38]), 0);

    // On an extended bass the low B takes the E's bend direction and the high C the G's. A 4-string bass is unchanged.
    for (const uint8_t n : {uint8_t(4), uint8_t(5), uint8_t(6)}) {
        uint8_t ext[0x48] = {};

        ext[0] = 2;
        ext[0x0B] = n;
        ext[0x20] = 1;          // E
        ext[0x20 + 4 * 3] = 0;  // G
        ext[0x20 + 4 * 4] = 7;  // stale
        ext[0x20 + 4 * 5] = 7;
        rsxrgs::RefreshCounts(ext);
        CHECK_EQ(int(ext[0x20 + 4 * 4]), n >= 5 ? 1 : 7);
        CHECK_EQ(int(ext[0x20 + 4 * 5]), n == 6 ? 0 : 7);
    }
}

// The extra strings' color in every state follows from their lit color: dimmed to the stock strings' mean brightness
// (2), at full value (3), scaled like string 0 (0, 4, 7, 8) or as it is. The states without per-string colors take
// string 0's.
TEST(native_colour_publication_gives_the_extra_strings_their_color_in_every_state) {
    rsxrtest::Restore restoreNative(g_rsxr_native_colours);
    rsxrtest::Restore restore8(rsxrcolour::g_colour.rgb8[0]);

    g_rsxr_native_colours = 1;
    alignas(4) uint8_t mgr[rsxrcolour::kSize] = {};
    float stock[28][6][3] = {}, savedRgb[6];
    const auto scaled = [](int st) {
        return st == 0 || st == 4 || st == 7 || st == 8;
    };

    for (int st = 0; st < 28; ++st) {
        for (int s = 0; s < 6; ++s) {
            // State 2 averages 0.25 over strings of 0.2 and 0.3. String 0 is lit at 0.8 and scaled to 0.4.
            const float v = st == 2 ? ((s % 2) ? 0.3f : 0.2f) : scaled(st) ? 0.4f : 0.8f;

            stock[st][s][0] = v;
            stock[st][s][1] = float(st) / 100;
            *reinterpret_cast<float**>(mgr + rsxrcolour::PtrOffset(0, st, s)) = stock[st][s];
        }
    }

    std::memcpy(savedRgb, g_rsxr_fx_rgb, sizeof savedRgb);
    const float seventh[3] = {0.5f, 0.25f, 0.0f};

    std::memcpy(g_rsxr_fx_rgb, seventh, sizeof seventh);
    rsxrcolour::g_colour.rgb8[0] = 0x006633;  // 0, 0.4, 0.2
    rsxrcolour::Publish(mgr);

    for (int st = 0; st < 28; ++st) {
        const float* s6 = rsxrcolour::GetRGB(mgr, 0, st, 6);
        const float* s7 = rsxrcolour::GetRGB(mgr, 0, st, 7);
        const bool shared = st == 5 || st == 6 || st == 9 || st == 10 || st == 14 || (st >= 18 && st <= 24);

        if (shared) {
            CHECK(NearRgb(s6, 0.8f, float(st) / 100, 0) && NearRgb(s7, 0.8f, float(st) / 100, 0));
        } else if (st == 2) {
            CHECK(NearRgb(s6, 0.25f, 0.125f, 0) && NearRgb(s7, 0, 0.25f, 0.125f));
        } else if (st == 3) {
            CHECK(NearRgb(s6, 1, 0.5f, 0) && NearRgb(s7, 0, 1, 0.5f));
        } else if (scaled(st)) {
            CHECK(NearRgb(s6, 0.25f, 0.125f, 0) && NearRgb(s7, 0, 0.2f, 0.1f));
        } else {
            CHECK(NearRgb(s6, 0.5f, 0.25f, 0) && NearRgb(s7, 0, 0.4f, 0.2f));
        }
    }

    std::memcpy(g_rsxr_fx_rgb, savedRgb, sizeof savedRgb);
}
