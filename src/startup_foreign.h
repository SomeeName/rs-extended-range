#pragma once
#include <cstddef>
#include <cstdint>
#include <vector>

// A feature RSXR could not install because another mod already patched the same game code is reported as handled
// by that mod, not as off. Today that is the menu loading retry next to RSMods' Fast Load soft-lock retry.
struct RsxrResolveResult;
struct RsxrSite;

// `written` holds the indices into res.sites that RSXR wrote. The code section is for finding moved sites.
void RsxrStartup_CheckHandledElsewhere(const RsxrSite* sites, int siteCount, const RsxrResolveResult& res,
                                       const std::vector<size_t>& written, uintptr_t textVa, size_t textSize);
