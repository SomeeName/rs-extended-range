#include "features/publish/publish.h"
#include "hook_rules.h"
#include "platform/config.h"
#include "test.h"
#include "testutil.h"
#include <cstdint>
#include <cstring>

TEST(publish_missing_each_prerequisite_blocks_ports) {
    for (unsigned m = 0; m < 32; ++m) {
        CHECK_EQ(rsxrpub::Missing(m), 31u & ~m);
        CHECK_EQ(rsxrpub::PortsEnabled(true, m), m == 31);
        CHECK(!rsxrpub::PortsEnabled(false, m));
    }
}

TEST(publish_classification_exact_active_count_and_candidate_order) {
    const int16_t t[8] = {0, 0, 0, 0, 0, 0, -1, -2};
    uint8_t r[0xC2] = {};

    r[0xC0] = 0;
    r[0xC1] = 5;
    CHECK_EQ(rsxrpub::Classify(r, t, 6, 37, 7), 7);
    CHECK_EQ(rsxrpub::Classify(r, t, 7, 39, 7), 2);  // 35 - 1 + 5
    CHECK_EQ(*reinterpret_cast<int*>(r + 0x18), 6);
    CHECK_EQ(*reinterpret_cast<int*>(r + 0x14), 5);
    CHECK_EQ(rsxrpub::Classify(r, t, 8, 33, 7), 2);  // 30 - 2 + 5
    CHECK_EQ(*reinterpret_cast<int*>(r + 0x18), 7);
    CHECK_EQ(rsxrpub::Classify(r, t, 7, 33, 7), 7);  // slot 7 must not be read
    CHECK_EQ(rsxrpub::Classify(r, t, 8, 34, 7), 1);
    CHECK_EQ(*reinterpret_cast<int*>(r + 0x14), 6);
}

TEST(publish_classification_preserves_no_pitch_early_exit_and_clamp) {
    const int16_t t[8] = {};
    uint8_t r[0xC2] = {};

    r[0xC0] = 0;
    r[0xC1] = 0;
    CHECK_EQ(rsxrpub::Classify(r, t, 8, 35, 3), 3);  // first non-skipped failure exits
    CHECK_EQ(rsxrpub::Classify(r, t, 8, 33, 7), 1);
    CHECK_EQ(*reinterpret_cast<int*>(r + 0x18), 6);
    CHECK_EQ(*reinterpret_cast<int*>(r + 0x14), 0);
}

TEST(publish_invalid_count_never_scans_past_capacity) {
    const int16_t t[8] = {};
    uint8_t r[0xC2] = {};

    r[0xC0] = 0;
    CHECK_EQ(rsxrpub::Classify(r, t, 9, 30, 7), 7);
    CHECK_EQ(rsxrpub::Classify(r, t, 0, 30, 7), 7);
}

TEST(publish_nextgrid_guards_follow_the_ports) {
    rsxrtest::Restore restore_g_rsxr_publish_ports(g_rsxr_publish_ports);

    for (const char* id : {"PUBNN1", "PUBNN3", "PUBNN4"}) {
        const auto* port = Rsxr_FindHook(id);

        CHECK(port != nullptr);
        if (!port) {
            continue;
        }

        g_rsxr_publish_ports = 0;
        CHECK(!Rsxr_ShouldPatch(*port, true, true, true, true));
        g_rsxr_publish_ports = 1;
        CHECK(Rsxr_ShouldPatch(*port, false));
    }
}
