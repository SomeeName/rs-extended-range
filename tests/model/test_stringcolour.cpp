#include "model/stringcolour.h"
#include "test.h"

TEST(stringcolour_dim_keeps_the_hue_and_sets_the_max_channel) {
    const float rgb[3] = {1.0f, 0.5f, 0.0f};
    float out[3] = {};

    RsxrString7_DimColour(rgb, rsxrs7::kDefaultDim, out);

    CHECK_NEAR(out[0], rsxrs7::kDefaultDim, 1e-6);
    CHECK_NEAR(out[1], rsxrs7::kDefaultDim * 0.5f, 1e-6);
    CHECK_NEAR(out[2], 0.0f, 1e-6);
}

TEST(stringcolour_dim_and_glow_keep_black_black) {
    const float black[3] = {0.0f, 0.0f, 0.0f};
    float dim[3] = {1.0f, 1.0f, 1.0f};
    float glow[3] = {1.0f, 1.0f, 1.0f};

    RsxrString7_DimColour(black, 0.3f, dim);
    RsxrString7_GlowColour(black, glow);

    for (int i = 0; i < 3; ++i) {
        CHECK_EQ(dim[i], 0.0f);
        CHECK_EQ(glow[i], 0.0f);
    }
}

TEST(stringcolour_glow_scales_the_max_channel_to_one) {
    const float grey[3] = {200.0f / 255.0f, 200.0f / 255.0f, 200.0f / 255.0f};
    const float blue[3] = {0.1f, 0.4f, 0.8f};
    float out[3] = {};

    RsxrString7_GlowColour(grey, out);

    for (int i = 0; i < 3; ++i) {
        CHECK_NEAR(out[i], 1.0f, 1e-6);
    }

    RsxrString7_GlowColour(blue, out);
    CHECK_NEAR(out[0], 0.125f, 1e-6);
    CHECK_NEAR(out[1], 0.5f, 1e-6);
    CHECK_NEAR(out[2], 1.0f, 1e-6);
}
