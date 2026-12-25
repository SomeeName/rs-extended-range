// The main batch of Rsxr_Startup: the site writers, the isolated patch rounds, the deferred FretGrid sites and the log.
#include "startup_sites.h"
#include "features/colours/colours.h"
#include "features/extras/extras.h"
#include "features/fretgrid/fretgrid.h"
#include "features/headstock/headstock.h"
#include "features/nextgrid/nextgrid.h"
#include "features/pitch/pitch.h"
#include "features/strings/strings.h"
#include "generated/sites.generated.h"
#include "hook_rules.h"
#include "model/gates.h"
#include "platform/build.h"
#include "platform/freeze.h"
#include "platform/hooktable.h"
#include "platform/log.h"
#include "platform/midhook.h"
#include "platform/patch.h"
#include "platform/pattern.h"
#include "platform/resolve.h"
#include <windows.h>
#include <cstring>

namespace {

// Runs inside a thread freeze. `bytes` was parsed beforehand (WriteBytesFor) and is empty for a site without bytes.
RsxrWriteResult WriteReplacement(const RsxrResolved& r, const std::vector<uint8_t>& bytes) {
    if (bytes.empty() || bytes.size() != r.original.size()) {
        return false;
    }

    return Rsxr_WriteBytes(r.addr, bytes.data(), bytes.size());
}

// Runs inside a thread freeze, so no allocation and no logging.
RsxrWriteResult Apply(const RsxrResolved& r, const RsxrHook& h, uintptr_t midEntry, const std::vector<uint8_t>& bytes) {
    const uintptr_t stub = h.IsMid() ? midEntry : reinterpret_cast<uintptr_t>(h.stub);

    switch (r.site->kind) {
        case RsxrKind::Jmp:
            return Rsxr_WriteJmp(r.addr, static_cast<size_t>(r.site->length), stub);
        case RsxrKind::JmpAtomic8:
            return Rsxr_WriteJmpAtomic8(r.addr, stub);
        case RsxrKind::Rel32:
            return Rsxr_WriteRel32(r.addr, r.addr + 4, stub, true);
        case RsxrKind::Call:
            return Rsxr_WriteRel32(r.addr + 1, r.addr + 5, stub, false);
        case RsxrKind::Bytes:
            return WriteReplacement(r, bytes);
        case RsxrKind::Ref:
        case RsxrKind::CallRef:
            return true;  // never written, Rsxr_ShouldPatch excludes them anyway
    }

    return false;
}

// Runs outside the freeze. A Bytes site's replacement bytes, or empty for other sites and unparsable text.
std::vector<uint8_t> WriteBytesFor(const RsxrResolved& r) {
    if (r.site->kind != RsxrKind::Bytes) {
        return {};
    }

    RsxrPattern w;
    if (!Rsxr_ParsePattern(r.site->write, w) || w.bytes.size() != r.original.size() ||
        !Rsxr_ApplyRelocs(*r.site, w.bytes)) {
        return {};
    }

    return w.bytes;
}

// The bytes a site's apply or restore touch. The original bytes cover every kind's write.
RsxrRange RangeOf(const RsxrResolved& r) {
    return {r.addr, r.addr + r.original.size()};
}

// The FGR layout sites wait here until the first FGHK call writes them on the game thread. All are Bytes sites. A hook
// cannot be deferred, because no stub is prepared for it.
struct DeferredSite {
    RsxrResolved r;
    std::vector<uint8_t> bytes;
};

// Runs inside the freeze. Whether the site still holds the bytes the resolve saw.
bool Intact(const RsxrResolved& r) {
    return std::memcmp(reinterpret_cast<const void*>(r.addr), r.original.data(), r.original.size()) == 0;
}

std::vector<DeferredSite> g_deferredFg;
std::vector<RsxrRange> g_deferredRanges;

struct DeferredRound {
    size_t n;           // sites written before the failure (== size: all), or the changed site
    bool changed;       // site n no longer held its original bytes, nothing written
    size_t unrestored;  // rollbacks that failed the read-back
    size_t firstBad;    // index of the first of them
};

void WriteDeferred(void* p) {  // inside the freeze
    DeferredRound& d = *static_cast<DeferredRound*>(p);
    size_t n = 0;
    bool failedWritten = false, cleanupFailed = false;

    // Another program may have patched a site since the resolve. Its patch stays, and the layout needs every site.
    for (size_t i = 0; i < g_deferredFg.size(); ++i) {
        if (!Intact(g_deferredFg[i].r)) {
            d.n = i;
            d.changed = true;
            return;
        }
    }

    for (; n < g_deferredFg.size(); ++n) {
        const RsxrWriteResult result = WriteReplacement(g_deferredFg[n].r, g_deferredFg[n].bytes);

        if (!result) {
            failedWritten = result.written;
            cleanupFailed = !result.protectionRestored;
            break;
        }
    }

    d.n = n;
    if (n == g_deferredFg.size()) {
        return;
    }

    for (size_t j = 0; j < n + (failedWritten ? 1u : 0u); ++j) {
        const bool restored = Rsxr_RestoreBytes(g_deferredFg[j].r.addr, g_deferredFg[j].r.original.data(),
                                                g_deferredFg[j].r.original.size());

        if ((!restored || (j == n && cleanupFailed)) && d.unrestored++ == 0) {
            d.firstBad = j;
        }
    }

    if (cleanupFailed && !failedWritten && d.unrestored++ == 0) {
        d.firstBad = n;
    }
}

// The game's main thread, first guitar update. The other threads are frozen while the FGR sites change.
rsxrfg::ApplyResult ApplyDeferredFg(bool lastAttempt) {
    DeferredRound d{};
    RsxrFreezeStats st;
    const bool ran = Rsxr_RunFrozen(g_deferredRanges.data(), g_deferredRanges.size(), &WriteDeferred, &d, &st);
    char line[512];

    Rsxr_FreezeDescribe(st, line, sizeof line);
    RsxrLog("fretgrid: %s (%u deferred sites, game thread %lu)", line, unsigned(g_deferredFg.size()),
            GetCurrentThreadId());

    if (!ran) {
        if (!lastAttempt && !st.tooMany) {
            return rsxrfg::ApplyResult::Retry;  // nothing written, the game thread tries again later
        }

        Rsxr_DisableFeature(RsxrFeature::Fretgrid);
        return rsxrfg::ApplyResult::Failed;
    }

    if (d.n == g_deferredFg.size()) {
        return rsxrfg::ApplyResult::Applied;
    }

    if (d.changed) {
        RsxrLog("fretgrid: the bytes of %s changed after the resolve: another program patched it - no deferred site "
                "written, feature fretgrid DISABLED",
                g_deferredFg[d.n].r.site->id);
    } else if (d.unrestored) {  // never retried, FGHK writes once
        RsxrLog("fretgrid: UNRECOVERABLE %s (+%u more): restoring bytes or page protection failed after %s could not "
                "be written - feature fretgrid DISABLED",
                g_deferredFg[d.firstBad].r.site->id, unsigned(d.unrestored - 1), g_deferredFg[d.n].r.site->id);
    } else {
        RsxrLog("fretgrid: writing %s failed - the %u sites already written were restored",
                g_deferredFg[d.n].r.site->id, unsigned(d.n));
    }

    // Only the Fretgrid group fails, with what depends on its layout: native_publish and native_tuner.
    Rsxr_DisableFeature(RsxrFeature::Fretgrid);

    return rsxrfg::ApplyResult::Failed;
}

bool Writes(const RsxrHook& h) {
    return Rsxr_ShouldPatch(h, RsxrDiag_On() != 0, RsxrPrivate_SitesOn(), g_rsxr_native_pegset != 0,
                            g_rsxr_native_strings != 0);
}

const char* OffReason(const RsxrHook& h) {
    return Rsxr_OffReason(h, RsxrDiag_On() != 0, RsxrPrivate_SitesOn(), g_rsxr_native_pegset != 0,
                          g_rsxr_native_strings != 0);
}

bool Skipped(const std::string& skip, const char* id) {
    return skip.size() > 2 && skip.find("," + std::string(id) + ",") != std::string::npos;
}

// FretGrid rows marked kRsxrGateFgDeferred are written later on the game thread, not in the main batch.
bool DeferredFg(const RsxrHook& h) {
    return (h.gates & kRsxrGateFretgrid) && (h.gates & kRsxrGateFgDeferred);
}
}  // namespace

std::string RsxrStartup_ParseSites(const wchar_t* key, const wchar_t* text) {
    std::string skip = ",";
    std::string token;
    bool ascii = true;

    for (const wchar_t* c = text;; ++c) {
        if (*c && *c != L',') {
            if (*c != L' ') {
                ascii = ascii && *c < 0x80;
                token += *c < 0x80 ? char(*c) : '?';
            }

            continue;
        }

        if (ascii) {
            skip += token;
            skip += ",";
        } else {
            RsxrLog("[debug] %ls: \"%s\" has a non-ASCII character and cannot name a site - ignored", key,
                    token.c_str());
        }

        if (!*c) {
            break;
        }

        token.clear();
        ascii = true;
    }

    return skip;
}

// Prepares every enabled hook before any site is written. Mid-hook stubs live for the whole process, because a
// rollback must never free code a thread could still run. A failing site disables its own group, and the round
// restarts without it. A failure in the core or the native 7-string unit aborts everything.
RsxrPatchResult RsxrStartup_WriteSites(const RsxrResolveResult& res, const std::vector<const RsxrHook*>& hooks,
                                       const std::string& skip, std::vector<size_t>& written) {
    static RsxrMid::Hook midHooks[kRsxrSiteCount];
    RsxrPatchOps ops;
    std::vector<std::vector<uint8_t>> writeBytes(res.sites.size());
    uintptr_t colourCtor = 0, colourAlloc = 0;

    for (const RsxrResolved& r : res.sites) {
        RsxrColour_NoteFreezeAnchor(r.site->id, r.addr, &colourCtor, &colourAlloc);
    }

    ops.count = res.sites.size();
    ops.group = [&](size_t i) {
        return Rsxr_Group(Rsxr_FeatureOf(*hooks[i]));
    };
    ops.name = [&](size_t i) {
        return res.sites[i].site->id;
    };
    ops.log = [](const std::string& m) {
        RsxrLog("%s", m.c_str());
    };
    ops.should = [&](size_t i) {
        if (!Writes(*hooks[i])) {
            return false;
        }

        if (Skipped(skip, res.sites[i].site->id)) {
            RsxrLog("site %s skipped ([debug] skip_sites)", res.sites[i].site->id);
            return false;
        }

        return !DeferredFg(*hooks[i]);
    };
    ops.prepare = [&](size_t i) {
        if (res.sites[i].site->kind == RsxrKind::Bytes) {  // parsed here, apply runs inside the freeze
            if (writeBytes[i].empty()) {
                writeBytes[i] = WriteBytesFor(res.sites[i]);
            }
            if (writeBytes[i].empty()) {
                return false;
            }
        }

        if (!hooks[i]->IsMid() || midHooks[i].Entry()) {
            return true;
        }

        return Rsxr_PrepareMid(midHooks[i], res.sites[i], *hooks[i]);
    };
    // Inside the freeze, right before the write. Another mod such as RSMods may have patched the site after the
    // resolve. Its patch is left alone and only this site's feature goes off.
    ops.intact = [&](size_t i) {
        return Intact(res.sites[i]);
    };
    ops.apply = [&](size_t i) {
        return Apply(res.sites[i], *hooks[i], midHooks[i].Entry(), writeBytes[i]);
    };
    ops.range = [&](size_t i) {
        return RangeOf(res.sites[i]);
    };
    ops.beforeWrite = [&] {
        return !g_rsxr_native_colours || RsxrColour_CanPatchFrozen(colourCtor, colourAlloc);
    };
    // Every round runs under a thread freeze; a restore is verified by a read-back.
    ops.restore = [&](size_t i) {
        const RsxrResolved& r = res.sites[i];

        return Rsxr_RestoreBytes(r.addr, r.original.data(), r.original.size());
    };

    const RsxrPatchResult result = Rsxr_PatchIsolated(kRsxrGroups, ops, written);

    if (result == RsxrPatchResult::PreconditionFailed) {
        g_rsxr_native_colours = 0;
        RsxrColour_LogPatchRefusal();
        RsxrLog("colour: stock ColourManager exists, is being built or could not be checked under the patch freeze "
                "- native_colours OFF; native 7-string unit has no fallback, main batch not written");
    }

    return result;
}

// The deferred FretGrid sites. The final round's feature state decides.
size_t RsxrStartup_DeferFretGrid(const RsxrResolveResult& res, const std::vector<const RsxrHook*>& hooks,
                                 const std::string& skip) {
    g_deferredFg.clear();

    for (size_t i = 0; i < res.sites.size(); ++i) {
        if (DeferredFg(*hooks[i]) && Writes(*hooks[i]) && !Skipped(skip, res.sites[i].site->id)) {
            g_deferredFg.push_back({res.sites[i], WriteBytesFor(res.sites[i])});
        }
    }

    g_deferredRanges.clear();

    for (const DeferredSite& d : g_deferredFg) {
        g_deferredRanges.push_back(RangeOf(d.r));
    }

    rsxrfg::SetDeferredApply(g_deferredFg.empty() ? nullptr : &ApplyDeferredFg);

    return g_deferredFg.size();
}

void RsxrStartup_LogSites(const RsxrResolveResult& res, const std::vector<const RsxrHook*>& hooks,
                          const std::string& skip) {
    for (size_t i = 0; i < res.sites.size(); ++i) {
        const RsxrResolved& r = res.sites[i];
        const RsxrHook& h = *hooks[i];

        if (h.ref) {
            RsxrLog("resolved %-7s at %08X -> %08X", r.site->id, unsigned(r.addr), unsigned(r.target));
        } else if (Writes(h) && Skipped(skip, r.site->id)) {
            RsxrLog("resolved %-4s at %08X ([debug] skip_sites: not patched)", r.site->id, unsigned(r.addr));
        } else if (DeferredFg(h) && Writes(h)) {
            RsxrLog("deferred %-4s at %08X (written on the game thread by the first guitar update)", r.site->id,
                    unsigned(r.addr));
        } else if (Writes(h)) {
            RsxrLog("patched %-4s at %08X (original target %08X)", r.site->id, unsigned(r.addr), unsigned(r.target));
        } else if (Rsxr_FeatureDisabled(Rsxr_FeatureOf(h))) {
            RsxrLog("resolved %-4s at %08X (group %s disabled: not patched)", r.site->id, unsigned(r.addr),
                    Rsxr_FeatureName(Rsxr_FeatureOf(h)));
        } else {
            RsxrLog("resolved %-4s at %08X (%s off: not patched)", r.site->id, unsigned(r.addr), OffReason(h));
        }
    }
}
