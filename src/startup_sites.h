#pragma once
#include "platform/isolate.h"
#include <cstddef>
#include <string>
#include <vector>

// The main batch. `hooks[i]` is the hook of `res.sites[i]`, and `skip` is [debug] skip_sites as ",ID,...,".
struct RsxrHook;
struct RsxrResolveResult;

// The text of [debug] skip_sites or fail_sites as ",ID,ID," without spaces. A token with a non-ASCII character cannot
// name a site, so it is left out and logged with the key.
std::string RsxrStartup_ParseSites(const wchar_t* key, const wchar_t* text);
// Prepares and writes every site the features' switches enable. `written` gets the written ones.
RsxrPatchResult RsxrStartup_WriteSites(const RsxrResolveResult& res, const std::vector<const RsxrHook*>& hooks,
                                       const std::string& skip, std::vector<size_t>& written);
// After the main batch, hands the enabled FretGrid layout sites to the first guitar update. Returns their count.
size_t RsxrStartup_DeferFretGrid(const RsxrResolveResult& res, const std::vector<const RsxrHook*>& hooks,
                                 const std::string& skip);
// One log line per site: resolved, deferred, patched, or why not.
void RsxrStartup_LogSites(const RsxrResolveResult& res, const std::vector<const RsxrHook*>& hooks,
                          const std::string& skip);
