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

// Whether another resolve attempt can still help. Retrying waits for VMProtect to unpack .text, when most sites fail.
// Once at most 1 in 20 sites fails and an attempt fails exactly the sites the previous one failed (`previous`), the
// failures are not unpacking (a site another mod hooked first, e.g. RSMods): retrying only delays the patch past the
// game's start-up (its ColourManager), so the caller stops and isolates them.
bool Rsxr_ResolveSettled(const RsxrResolveResult& res, const std::vector<const RsxrSite*>& previous, int count);
