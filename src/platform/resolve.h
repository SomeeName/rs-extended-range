#pragma once
#include "platform/sites.h"
#include <cstdint>
#include <string>
#include <vector>

struct RsxrResolved {
    const RsxrSite* site;
    uintptr_t addr;
    uintptr_t target;               // original branch/call target, 0 if none
    std::vector<uint8_t> original;  // the `expect` bytes, for restoring
};

struct RsxrResolveResult {
    bool ok;  // true only if every site resolved
    std::vector<RsxrResolved> sites;
    std::vector<std::string> errors;      // "<id>: <reason>"
    std::vector<RsxrResolved> resolved;   // kept even when ok is false
    std::vector<const RsxrSite*> failed;  // sites that did not, parallel to errors
};

// The checks before a resolve looks at a site's bytes. Both patterns parse, `expect` has no wildcard because it is
// also the rollback, the pattern matches exactly once in the text, and the site lies inside it. On failure *why gets
// the reason. It does not compare the site's bytes with `expect`.
bool Rsxr_LocateSite(const RsxrSite& s, const uint8_t* text, size_t size, const size_t* hist, size_t* off,
                     std::vector<uint8_t>* expect, std::string* why);

// Resolves every site in [text, text + size). textVa is the runtime address of text[0].
RsxrResolveResult Rsxr_ResolveAll(const RsxrSite* sites, int count, const uint8_t* text, size_t size, uintptr_t textVa);

// What earlier resolve attempts of one start saw. Start each resolve with a fresh one.
struct RsxrResolveWatch {
    std::vector<const RsxrSite*> everResolved;  // sites that resolved in any attempt
    size_t lastFailures = 0;                    // new failures of the previous attempt
};

// Whether to stop retrying the resolve. Retrying only waits for VMProtect to finish unpacking .text, and then most
// sites fail at once. Stop when every site resolved. Retry while more than 1 in 20 sites fail. With a few failures,
// stop unless the count shrank since the previous attempt.
// A site that resolved earlier and fails now doesn't count. RSMods hooks such sites while RSXR waits, and counting
// them would extend the wait.
bool Rsxr_ResolveSettled(const RsxrResolveResult& res, RsxrResolveWatch& watch, int count);
