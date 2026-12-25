#include "features/tuner/tuner.h"
#include "generated/sites.generated.h"
#include "hook_rules.h"
#include "model/gates.h"
#include "model/groups.h"
#include "model/status.h"
#include "platform/isolate.h"
#include "platform/resolve.h"
#include "test.h"
#include "testutil.h"
#include <cstring>

namespace {
const RsxrSite* SiteById(const char* id) {
    for (int i = 0; i < kRsxrSiteCount; ++i) {
        if (!std::strcmp(kRsxrSites[i].id, id)) {
            return &kRsxrSites[i];
        }
    }

    return nullptr;
}
}  // namespace

TEST(tuning_filter_rows_form_one_optional_group) {
    rsxrtest::Restore<uintptr_t> restore(g_rsxr_tn_filter);

    Rsxr_ResetFeatureFailures();

    for (const auto* id : {"X_VSTRINS", "X_VINTGROW", "TFLL", "TFLM"}) {
        const auto* h = Rsxr_FindHook(id);

        CHECK(h);
        if (!h) {
            continue;
        }

        CHECK(Rsxr_FeatureOf(*h) == RsxrFeature::TuningFilter);
        CHECK(h->gates & kRsxrGateTuningFilter);
        g_rsxr_tn_filter = 1;
        CHECK(Rsxr_ShouldPatch(*h, false, false, true, true) == !h->ref);
        g_rsxr_tn_filter = 0;
        CHECK(!Rsxr_ShouldPatch(*h, false, false, true, true));
    }

    g_rsxr_tn_filter = 1;
    CHECK(!Rsxr_IsSevenUnit(RsxrFeature::TuningFilter));
    CHECK(Rsxr_DisableFeature(RsxrFeature::TuningFilter));
    CHECK_EQ(g_rsxr_tn_filter, uintptr_t(0));
    CHECK(!Rsxr_FeatureDisabled(RsxrFeature::Core));
    Rsxr_ResetFeatureFailures();
}

// In beta.9 X_VINTGROW didn't resolve and, as a core ref, stopped all patching. Now it disables only the tuning filter
// entries, and the overlay's status lists that group.
TEST(unresolved_vintgrow_disables_only_the_tuning_filter) {
    rsxrtest::Restore<uintptr_t> restore(g_rsxr_tn_filter);

    Rsxr_ResetFeatureFailures();
    g_rsxr_tn_filter = 1;
    const RsxrSite* grow = SiteById("X_VINTGROW");
    const RsxrSite* core = SiteById("N5");

    CHECK(grow && core);
    if (!grow || !core) {
        return;
    }

    RsxrResolveResult res{false, {}, {"X_VINTGROW: 0 matches (need 1)"}, {RsxrResolved{core, 0x401000, 0, {}}}, {grow}};
    std::vector<std::string> log;

    CHECK(Rsxr_IsolateResolveFailures(res, kRsxrGroups, [&](const std::string& m) { log.push_back(m); }));
    CHECK(res.ok && res.sites.size() == 1);
    CHECK(Rsxr_FeatureDisabled(RsxrFeature::TuningFilter) && !Rsxr_FeatureDisabled(RsxrFeature::Core));
    CHECK(!log.empty() && log[0].find("tuning filter entries DISABLED") != std::string::npos);
    const char* names[kRsxrStatusMaxDisabledGroups] = {};

    CHECK_EQ(RsxrStatus_DisabledGroups(names, kRsxrStatusMaxDisabledGroups), 1);
    CHECK(names[0] && !std::strcmp(names[0], "tuning filter entries"));
    Rsxr_ResetFeatureFailures();
    CHECK_EQ(RsxrStatus_DisabledGroups(names, kRsxrStatusMaxDisabledGroups), 0);
}
