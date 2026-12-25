// Finds which program holds a feature's sites after the main batch, and the features another mod handles.
#include "startup_foreign.h"
#include "hook_rules.h"
#include "platform/branch.h"
#include "platform/hooktable.h"
#include "platform/log.h"
#include "platform/pattern.h"
#include "platform/resolve.h"
#include "platform/rsmods_id.h"
#include "platform/safecopy.h"
#include <windows.h>
#include <string>

namespace {
// The features another mod may do instead of RSXR, and that mod's feature name for the log.
struct HandledElsewhere {
    RsxrFeature feature;
    const char* by;
};

constexpr HandledElsewhere kHandledElsewhere[] = {
    {RsxrFeature::MenuLoad, "RSMods' Fast Load"},
};

constexpr size_t kBranchBytes = 6;  // the longest branch Rsxr_DecodeBranch reads (FF 25 abs32)

uintptr_t ImageOf(uintptr_t va) {
    MEMORY_BASIC_INFORMATION mbi{};

    if (!VirtualQuery(reinterpret_cast<const void*>(va), &mbi, sizeof mbi) || mbi.Type != MEM_IMAGE) {
        return 0;
    }

    return reinterpret_cast<uintptr_t>(mbi.AllocationBase);
}

// The site's address when its pattern no longer matched: the pattern with the site's own bytes as wildcards (another
// mod's jump sits there), if that matches exactly once. 0 otherwise.
uintptr_t FindChangedSite(const RsxrSite& s, uintptr_t textVa, size_t textSize) {
    RsxrPattern p;

    if (!Rsxr_ParsePattern(s.pattern, p) || s.offset < 0) {
        return 0;
    }

    for (size_t k = size_t(s.offset); k < size_t(s.offset) + size_t(s.length) && k < p.wild.size(); ++k) {
        p.wild[k] = true;
    }

    const std::vector<size_t> hits = Rsxr_FindAll(reinterpret_cast<const uint8_t*>(textVa), textSize, p, 2);

    return hits.size() == 1 ? textVa + hits[0] + size_t(s.offset) : 0;
}

// Who holds the code at `at` that RSXR did not write; logs a jump into another module.
RsxrSiteOwner OwnerAt(const char* id, uintptr_t at) {
    uint8_t code[kBranchBytes] = {};

    if (!at || !Rsxr_SafeCopy(code, reinterpret_cast<const void*>(at), sizeof code)) {
        return RsxrSiteOwner::Stock;
    }

    const RsxrBranch b = Rsxr_DecodeBranch(code, sizeof code, at);
    uintptr_t dest = b.target;

    if (b.kind == RsxrBranchKind::None ||
        (b.kind == RsxrBranchKind::JmpIndirect &&
         !Rsxr_SafeCopy(&dest, reinterpret_cast<const void*>(b.target), sizeof dest))) {
        return RsxrSiteOwner::Stock;
    }

    const uintptr_t image = ImageOf(dest);
    const uintptr_t own = ImageOf(reinterpret_cast<uintptr_t>(&ImageOf));

    if (image == own) {
        return RsxrSiteOwner::Ours;
    }

    const bool rsmods = image && Rsxr_ImageIsRsmods(reinterpret_cast<const void*>(image));

    RsxrLog("site %s: %s at %p to %p (%s)", id, Rsxr_BranchName(b.kind), reinterpret_cast<void*>(at),
            reinterpret_cast<void*>(dest),
            rsmods  ? "RSMods"
            : image ? "another module"
                    : "no module");

    return rsmods ? RsxrSiteOwner::Rsmods : RsxrSiteOwner::Other;
}

RsxrSiteOwner OwnerOf(const RsxrSite& s, const RsxrResolveResult& res, const std::vector<size_t>& written,
                      uintptr_t textVa, size_t textSize) {
    for (size_t i = 0; i < res.sites.size(); ++i) {
        if (res.sites[i].site != &s) {
            continue;
        }

        for (size_t w : written) {
            if (w == i) {
                return RsxrSiteOwner::Ours;
            }
        }

        return OwnerAt(s.id, res.sites[i].addr);  // resolved, not written (changed before the write, or skipped)
    }

    return OwnerAt(s.id, FindChangedSite(s, textVa, textSize));  // its pattern did not match
}

void Check(const HandledElsewhere& h, const RsxrSite* sites, int siteCount, const RsxrResolveResult& res,
           const std::vector<size_t>& written, uintptr_t textVa, size_t textSize) {
    std::vector<RsxrSiteOwner> owners;
    std::string where;

    for (int i = 0; i < siteCount; ++i) {
        const RsxrHook* hook = Rsxr_FindHook(sites[i].id);

        if (!hook || Rsxr_FeatureOf(*hook) != h.feature || sites[i].kind == RsxrKind::Ref ||
            sites[i].kind == RsxrKind::CallRef) {
            continue;
        }

        owners.push_back(OwnerOf(sites[i], res, written, textVa, textSize));

        if (owners.back() == RsxrSiteOwner::Rsmods) {
            where += (where.empty() ? "" : ", ") + std::string(sites[i].id);
        }
    }

    if (!Rsxr_HandledByRsmods(owners.data(), owners.size())) {
        return;
    }

    Rsxr_SetFeatureHandledBy(h.feature, h.by);
    RsxrLog("%s is handled by %s (its hooks are at %s); RSXR's own %s is not installed and is not reported as off",
            Rsxr_FeatureName(h.feature), h.by, where.c_str(), Rsxr_FeatureName(h.feature));
}
}  // namespace

void RsxrStartup_CheckHandledElsewhere(const RsxrSite* sites, int siteCount, const RsxrResolveResult& res,
                                       const std::vector<size_t>& written, uintptr_t textVa, size_t textSize) {
    for (const HandledElsewhere& h : kHandledElsewhere) {
        Check(h, sites, siteCount, res, written, textVa, textSize);
    }
}
