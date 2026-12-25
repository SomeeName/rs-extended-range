#include "startup_notices.h"
#include "hook_rules.h"
#include "model/notices.h"
#include "model/status.h"
#include "platform/build.h"
#include "platform/log.h"

namespace {
void StartSource(RsxrNoticeList& list) {
    RsxrNotice_FromStart(RsxrStatus_Start(), RsxrBuild_Current() != RsxrBuild::Unknown, list);
}

void FeatureSource(RsxrNoticeList& list) {
    bool off[size_t(RsxrFeature::Count)] = {};

    for (size_t i = 0; i < size_t(RsxrFeature::Count); ++i) {
        off[i] = Rsxr_FeatureDisabled(RsxrFeature(i)) && !Rsxr_FeatureHandledBy(RsxrFeature(i));  // another mod's job
    }

    RsxrNotice_FromFeatures(RsxrStatus_Start(), off, int(RsxrFeature::Count), list);
}

// Runs after the start and feature sources: problems = they produced a notice.
void ExeSource(RsxrNoticeList& list) {
    RsxrNotice_FromExeCheck(RsxrStatus_ExeCheck(), list.count > 0, list);
}
}  // namespace

void Rsxr_RegisterNotices() {
    RsxrNotice_AddSource(StartSource);
    RsxrNotice_AddSource(FeatureSource);
    RsxrNotice_AddSource(ExeSource);
}

void Rsxr_LogNotices(const char* where) {
    RsxrNoticeList list;

    RsxrNotice_Collect(list);

    for (int i = 0; i < list.count; ++i) {
        RsxrLog("notice: %s %s (%s)", list.items[i].text, list.items[i].action, where);
    }
}
