#pragma once
#include "platform/sites.h"
#include <cstdint>
#include <string>
#include <vector>

struct RsxrResolved {
    const RsxrSite* site;
    uintptr_t addr;                 // site address
    uintptr_t target;               // original branch/call target, 0 if none
    std::vector<uint8_t> original;  // the `expect` bytes, for restoring
};

struct RsxrResolveResult {
    bool ok;  // true only if every site resolved
    std::vector<RsxrResolved> sites;
    std::vector<std::string> errors;      // "<id>: <reason>"
    std::vector<RsxrResolved> resolved;   // sites that did resolve, kept even when ok is false (per-feature isolation)
    std::vector<const RsxrSite*> failed;  // sites that did not, parallel to errors
};

// The checks every resolve makes before it looks at the bytes at a site: both patterns parse, `expect` has no
// wildcard (it doubles as the rollback bytes), the pattern matches exactly once in [text, text + size), and the site
// with its `expect` bytes lies inside that range. On success *off is the site's offset in text and *expect its
// `expect` bytes; on failure *why is the reason ("bad pattern", "2 matches (need 1)", ...). hist is optional
// (Rsxr_FindAll). It does not compare the bytes at the site with `expect`.
bool Rsxr_LocateSite(const RsxrSite& s, const uint8_t* text, size_t size, const size_t* hist, size_t* off,
                     std::vector<uint8_t>* expect, std::string* why);

// Resolves every site in [text, text + size); textVa is the runtime address of text[0].
RsxrResolveResult Rsxr_ResolveAll(const RsxrSite* sites, int count, const uint8_t* text, size_t size, uintptr_t textVa);

// What the earlier resolve attempts of one start saw, for Rsxr_ResolveSettled. Start each resolve with a fresh one.
struct RsxrResolveWatch {
    std::vector<const RsxrSite*> everResolved;  // sites that resolved in any attempt so far
    size_t lastFailures = 0;                    // new failures of the previous attempt, 0 before the first
};

// Whether to stop retrying the resolve. Retrying only waits for VMProtect to finish unpacking .text, which makes
// most sites fail at once. The rule:
// - every site resolved: stop.
// - more than 1 in 20 sites fail: .text may still be unpacking, so retry (the caller's try limit ends it).
// - a few fail: stop, unless the count shrank since the previous attempt (unpacking was finishing just then). So a
//   start with a few failures on the first attempt stops at once, because unpacking does not look like that.
// A site that resolved in an earlier attempt and fails now does not count as a failure here. Another mod (RSMods)
// hooks such sites while RSXR waits, and counting them would extend the wait and let it hook even more.
// `watch` carries the earlier attempts and is updated.
bool Rsxr_ResolveSettled(const RsxrResolveResult& res, RsxrResolveWatch& watch, int count);
