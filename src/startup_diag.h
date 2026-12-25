#pragma once
#include "platform/build.h"
#include <cstddef>
#include <cstdint>
#include <vector>

struct RsxrSite;

// Start-up diagnostics for a game that does not look as expected. They only log and fill model/status.h.

// Hashes the running exe on a background thread and logs a mismatch with the known hash of `build`.
void RsxrStartupDiag_CheckExe(RsxrBuild build);

// One failed site, with the expected bytes at the address the game was loaded at. Exposed for tests.
void RsxrStartupDiag_Site(const RsxrSite& s, const uint8_t* text, size_t size);
// For each failed site, logs the closest pattern match in the code section, the bytes at the site, and where a
// jump or call there goes. Then logs the loaded modules outside the Windows folder. Runs once on its own thread
// and returns at once. Call it after patching, because it scans the whole code section per site.
void RsxrStartupDiag_FailedSites(const std::vector<const RsxrSite*>& failed, uintptr_t textVa, size_t textSize);
