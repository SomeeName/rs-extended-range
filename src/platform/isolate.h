#pragma once
#include "platform/freeze.h"
#include "platform/hooktable.h"
#include "platform/patch.h"
#include <cstddef>
#include <functional>
#include <string>
#include <vector>

struct RsxrResolveResult;

// A failing site disables only its own feature group. The app defines the groups (kRsxrGroups, src/hook_rules.h).
// A group that cannot be isolated, like the core, still aborts patching.
struct RsxrGroupPolicy {
    size_t count;                         // bounds the patch rounds, one group off per round
    RsxrGroup (*ofSite)(const char* id);  // a site's group; the core group for an id without a hook
    bool (*isUnit)(RsxrGroup);            // its failure aborts like the core's
    bool (*disable)(RsxrGroup);           // marks it failed, false for the core group
    bool (*disabled)(RsxrGroup);
    const char* (*name)(RsxrGroup);
};

// Disables the group of each site that did not resolve. False if one cannot be isolated, and *fatal gets its error.
bool Rsxr_IsolateResolveFailures(RsxrResolveResult& res, const RsxrGroupPolicy& groups,
                                 const std::function<void(const std::string&)>& log, std::string* fatal = nullptr);

struct RsxrPatchOps {
    size_t count = 0;
    std::function<RsxrGroup(size_t)> group;
    std::function<const char*(size_t)> name;
    std::function<bool(size_t)> should;   // re-evaluated every round
    std::function<bool(size_t)> prepare;  // must be idempotent: rounds repeat it
    std::function<RsxrWriteResult(size_t)> apply;
    // Optional. Whether site i still holds the bytes the resolve saw, checked in the freeze before apply. If not,
    // another program patched it, so it fails like a failed write and the other mod's patch is kept.
    std::function<bool(size_t)> intact;
    // Undo apply. True only if the original bytes are back. A false result, or an apply protection-cleanup failure,
    // is unrecoverable. The site stays in `written` and its group is disabled.
    std::function<bool(size_t)> restore;
    std::function<void(const std::string&)> log;
    // Optional. The bytes written for site i. When set, each round runs in one thread freeze, so apply and restore
    // must not allocate, log or take locks.
    std::function<RsxrRange(size_t)> range;
    // Optional check after the freeze and before any write. Same rules as apply. False aborts the batch.
    std::function<bool()> beforeWrite;
    unsigned freezeDeadlineMs = 2000;
    // A freeze that fails is tried freezeAttempts times, freezeRetryMs apart, before the round fails.
    unsigned freezeAttempts = 3;
    unsigned freezeRetryMs = 1000;
};
enum class RsxrPatchResult {
    Ok,                  // `written` lists the written indices
    CoreFailed,          // a Core site failed; everything restored
    PreconditionFailed,  // nothing written in that round
    FreezeTimeout,       // the threads could not be frozen, nothing written
    Unrecoverable,       // a rollback or protection cleanup failed: `written` lists unresolved sites
};
// Prepares all, then writes all. On a failure the round is restored, the group disabled and the round restarted.
RsxrPatchResult Rsxr_PatchIsolated(const RsxrGroupPolicy& groups, const RsxrPatchOps& ops,
                                   std::vector<size_t>& written);
