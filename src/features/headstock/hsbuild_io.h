#pragma once
#include "features/headstock/hsbuild.h"
#include <filesystem>
#include <string>
// In-DLL headstock builder (issue #28). With selfbuild=1 the nif handler calls RsxrAsset_SelfBuild at most once per
// kit, at the first frame load that needs it, when a model is missing or the package changed. Outputs go into the
// [assets] dir, and outputs that differ from the package's manifest hashes are rebuilt. A failure is logged and keeps
// the model files that are there, or the stock model without any.
enum class RsxrHsResult { Cached, Built, Failed };
using RsxrHsTemplateReader = bool (*)(rsxrhs::Bytes& guitar, rsxrhs::Bytes& peg);
// Testable core. replaceDiffering=false writes only missing files, true rewrites stale ones. Paths in protectedFiles
// are never checked or written.
RsxrHsResult RsxrHs_Ensure(const rsxrhs::Bytes& package, const std::filesystem::path& dest, RsxrHsTemplateReader reader,
                           bool replaceDiffering, std::string& note,
                           const std::vector<std::wstring>& protectedFiles = {});
// Every unprotected output in a valid manifest must be a non-empty regular file.
bool RsxrHs_OutputsPresent(const rsxrhs::Bytes& package, const std::filesystem::path& dest,
                           const std::vector<std::wstring>& protectedFiles = {});
// One package next to the DLL per kit, built from the game's files. rsxr_headstock.bin holds the in-line guitar models,
// pegs and shared textures, rsxr_headstock_lh.bin the mirrored guitar models, rsxr_headstock_bass.bin the bass models
// and rsxr_headstock_bass_lh.bin the mirrored bass models. The other kits use Guitar's shared textures, so the caller
// builds Guitar first.
enum class RsxrHsKit { Guitar, GuitarLh, Bass, BassLh };
// The caller has already checked [assets] selfbuild.
bool RsxrAsset_SelfBuild(const wchar_t* dllDirectory, const wchar_t* destDir, RsxrHsKit kit = RsxrHsKit::Guitar,
                         const std::vector<std::wstring>& protectedFiles = {});
// Whether the kit's package differs in size or write time from the one the outputs were last built from, per
// destDir\<package>.stamp, or an output is missing. False without a package.
bool RsxrAsset_PackageChanged(const wchar_t* dllDirectory, const wchar_t* destDir, RsxrHsKit kit,
                              const std::vector<std::wstring>& protectedFiles = {});
