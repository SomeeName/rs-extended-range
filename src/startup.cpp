#include "startup.h"
#include "d3d/present.h"
#include "d3d/worker.h"
#include "features/chords/chords.h"
#include "features/clite/clite.h"
#include "features/colours/colours.h"
#include "features/diagrams/diagrams.h"
#include "features/extras/extras.h"
#include "features/fretgrid/fretgrid.h"
#include "features/headstock/headstock.h"
#include "features/nextgrid/nextgrid.h"
#include "features/nslot/nslot.h"
#include "features/pitch/pitch.h"
#include "features/psarc/psarc.h"
#include "features/publish/publish.h"
#include "features/scene/scene.h"
#include "features/string7/string7.h"
#include "features/strings/strings.h"
#include "features/tuner/tuner.h"
#include "generated/addrmap.generated.h"
#include "generated/sites.generated.h"
#include "hook_rules.h"
#include "host.h"
#include "model/status.h"
#include "overlay/overlay.h"
#include "platform/build.h"
#include "platform/config.h"
#include "platform/fncopy.h"
#include "platform/isolate.h"
#include "platform/log.h"
#include "platform/midhook.h"
#include "platform/peimage.h"
#include "platform/protect.h"
#include "platform/resolve.h"
#include "platform/retry.h"
#include "platform/seh.h"
#include "platform/settings.h"
#include "platform/spinprobe.h"
#include "platform/vehlog.h"
#include "settings_removed.h"
#include "startup_sites.h"
#include "version.h"
#include <windows.h>
#include <cstdio>
#include <cstring>
#include <string>
#include <vector>

namespace {

bool TextSection(HMODULE exe, uintptr_t* va, size_t* size) {
    const IMAGE_SECTION_HEADER* sec = RsxrPe_FindSection(exe, ".text");
    if (!sec) {
        return false;
    }

    *va = reinterpret_cast<uintptr_t>(exe) + sec->VirtualAddress;
    *size = sec->Misc.VirtualSize;

    return true;
}

// The features' startup values, from the loaded settings (RsxrSet_InitFromIni), before any site is patched.
void ConfigureFeatures(const std::wstring& ini) {
    RsxrDiag_Apply();                      // [debug] diagnostics (the private extras, src/features/extras/extras.h)
    RsxrColour_Configure();                // string 6's colour, the native colours switch (features/colours/colours.h)
    RsxrString7_Configure();               // [neck] string7_line (features/string7/string7.h)
    RsxrGs_Configure();                    // features/strings/strings.h
    RsxrFg_Configure();                    // features/fretgrid/fretgrid.h
    RsxrTuner8_Configure();                // features/tuner/tuner.h
    RsxrPitch_Configure();                 // needs MSVCR100's _msize (features/pitch/pitch.h)
    rsxrng::Configure(true);               // mandatory since 1.0
    RsxrHeadstock_Configure(ini.c_str());  // [assets] (features/headstock/headstock.h)
    RsxrAlloc_Configure(ini.c_str());
    RsxrChord_Configure();
    RsxrDiagram_Configure(ini.c_str());

    RsxrPrivate_Start(ini.c_str());    // the private extras (src/features/extras/extras.h)
    RsxrVariant_ReadIni(ini.c_str());  // [test] force_* (the private extras)

    RsxrTuner_Configure();  // [tuner], [debug] tuner_autotune (features/tuner/tuner.h)
}

// The startup config's log lines (the loaded settings).
void LogConfig(const std::wstring& ini, bool found) {
    RsxrLog("config %ls: %s", ini.c_str(), found ? "found" : "not found (defaults)");

    RsxrDiag_LogConfig();  // the private extras
    RsxrColour_LogConfig();
    RsxrString7_LogConfig();
    RsxrColour_LogInvalidText();
}

// The first member of the native 7-string unit whose switch is off, or nullptr when all are on.
// The names and the order come from the group table in hook_rules.cpp.
const char* MissingSevenUnitMember() {
    return Rsxr_FirstMissingUnitMember();
}

void Fail(const char* why) {
    RsxrStartStatus st;

    st.state = RsxrStartState::Failed;
    std::snprintf(st.error, sizeof st.error, "%s", why);
    RsxrStatus_SetStart(st);
    RsxrDiagram_Disable();  // the FileOpener hook (ConfigureFeatures, before the resolve) passes every movie through
}

// The game's code section (filled by FindGameText).
struct GameText {
    uintptr_t va = 0;
    size_t size = 0;
};

// The hook fault logger (always), [debug] veh_log, [debug] spin_probe.
void StartDebugProbes() {
    RsxrMid_SetFaultLog(&RsxrHookFault_Log);

    if (RsxrConfig_ReadSwitch(L"debug", L"veh_log", false, Rsxr_IniPath().c_str())) {
        const HMODULE exe = GetModuleHandleW(nullptr);

        RsxrVehLog_Start(reinterpret_cast<uintptr_t>(exe), RsxrPe_ImageEnd(exe));
        RsxrLog("debug: veh_log=1 -> the first 40 exceptions (plus 40 in the game image) are logged (diagnostic)");
    }

    if (RsxrConfig_ReadSwitch(L"debug", L"spin_probe", false, Rsxr_IniPath().c_str())) {
        RsxrSpinProbe_Start();
    }
}

// Every setting, before any site is patched: the stubs read g_rsxr_diag and g_rsxr_fx_rgb.
RsxrColourConfig LoadStartupConfig() {
    const std::wstring ini = Rsxr_IniPath();
    // Every key, read once: the features' startup reads and the overlay's view (nothing is applied here).
    const bool found = RsxrSet_InitFromIni(ini.c_str());

    LogConfig(ini, found);
    ConfigureFeatures(ini);
    StartDebugProbes();
    RsxrPublish_ReadIni(ini.c_str());
    RsxrOverlay_Configure(ini.c_str());

    return RsxrColour_Config();
}

// The exe is VMProtect-packed; d3d9.dll loading is the signal the CDLC enabler also uses. Polled every 50 ms: the game
// reads PSARC TOCs from then on and the plain-PSARC sites must be in place first. Returns the tick the device worker
// waits from (it hooks the device no earlier than 15 s later).
DWORD WaitForGame(RsxrColourConfig& cfg) {
    Rsxr_Retry(1200, 50, [] { return GetModuleHandleW(L"d3d9.dll") != nullptr; });
    if (!GetModuleHandleW(L"d3d9.dll")) {
        RsxrLog("startup: the game did not load d3d9.dll within 60 s - patching anyway (the game may have read some "
                "song files before the PSARC sites were in place)");
    }
    RsxrColour_Start(cfg);  // RSMods' colour and glow; cfg's string 6 colours become the effective ones

    return GetTickCount();
}

// The supported build's .text section; false (and Fail) for anything else.
bool FindGameText(GameText& text) {
    const HMODULE exe = GetModuleHandleW(nullptr);
    const DWORD checksum = RsxrPe_Nt(exe)->OptionalHeader.CheckSum;

    const RsxrBuild build = RsxrBuild_FromChecksum(checksum);

    if (build == RsxrBuild::Unknown || (build == RsxrBuild::LearnAndPlay && !kRsxrHaveLp)) {
        RsxrLog("unsupported game build - nothing patched. RSXR supports the Steam Remastered September 2022 build "
                "and the Learn & Play build. Verify the game files in Steam or update RSXR. (PE checksum %08X)",
                checksum);
        Fail("unsupported game build (PE checksum)");
        return false;
    }

    RsxrBuild_Set(build, reinterpret_cast<uintptr_t>(exe), kRsxrAddrMapLp, kRsxrAddrMapLpCount);
    RsxrFn_SetLp(kRsxrFnLp, kRsxrFnLpCount);
    RsxrCode_SetLp(kRsxrCodeLp, kRsxrCodeLpCount);
    RsxrLog("game build: %s (PE checksum %08X, image base %p)", RsxrBuild_Name(build), checksum,
            static_cast<void*>(exe));

    if (!TextSection(exe, &text.va, &text.size)) {
        RsxrLog("no .text section - nothing patched");
        Fail("no .text section");
        return false;
    }

    return true;
}

// Plain PSARC / SNG first, on its own (features/psarc/psarc.h): a failure there disables only it. Likewise
// [test] fast and the UI state log.
void StartIsolatedFeatures(const GameText& text) {
    const bool lp = RsxrBuild_Current() == RsxrBuild::LearnAndPlay;

    RsxrPlain_StartFromIni(kRsxrPlainHost, Rsxr_IniPath().c_str(), lp ? kRsxrPsarcSitesLp : kRsxrPsarcSites,
                           kRsxrPsarcSiteCount, text.va, text.size);
    RsxrFast_Start(Rsxr_IniPath().c_str(), lp ? kRsxrFastSitesLp : kRsxrFastSites, kRsxrFastSiteCount, text.va,
                   text.size);  // [test] fast
    RsxrUi_Start();             // log only: "ui: OLD -> NEW" for test drivers
}

// Resolves the main batch's sites. Unresolved sites disable their own feature group; only an unresolved core site is
// fatal (false, after Fail).
bool ResolveSites(const GameText& text, RsxrResolveResult& res) {
    const DWORD resolveTick = GetTickCount();
    std::vector<const RsxrSite*> previous;
    const RsxrSite* sites = RsxrBuild_Current() == RsxrBuild::LearnAndPlay ? kRsxrSitesLp : kRsxrSites;
    const int attempts = Rsxr_Retry(20, 500, [&] {  // .text may still be unpacking
        res = Rsxr_ResolveAll(sites, kRsxrSiteCount, reinterpret_cast<const uint8_t*>(text.va), text.size, text.va);

        const bool settled = Rsxr_ResolveSettled(res, previous, kRsxrSiteCount);

        previous = res.failed;

        return settled;
    });

    RsxrLog("resolve: %d sites in %lu ms (%d attempt%s)", kRsxrSiteCount, GetTickCount() - resolveTick, attempts,
            attempts == 1 ? "" : "s");

    if (res.ok) {
        return true;
    }

    const std::string first = res.errors.empty() ? std::string("sites not resolved") : res.errors.front();

    if (!Rsxr_IsolateResolveFailures(res, kRsxrGroups, [](const std::string& m) { RsxrLog("%s", m.c_str()); })) {
        RsxrLog("nothing patched");
        Fail(first.c_str());
        return false;
    }

    return true;
}

// Binds every stub's variables before any jump to it exists; `hooks[i]` becomes the hook of `res.sites[i]`.
bool PrepareHooks(const RsxrResolveResult& res, std::vector<const RsxrHook*>& hooks) {
    // Construct the side store's map here, on the worker thread: its first use must not be inside
    // a game frame (S4/S1), where the allocation could throw.
    RsxrStore_ClearAll();

    for (const auto& r : res.sites) {
        const RsxrHook* h = Rsxr_FindHook(r.site->id);

        if (!h) {
            RsxrLog("no stub for site %s - nothing patched", r.site->id);
            Fail("a site has no stub");
            return false;
        }

        if (h->resume) {
            *h->resume = r.addr + static_cast<uintptr_t>(r.site->length);
        }
        if (h->target) {
            *h->target = r.target;
        }
        hooks.push_back(h);
    }

    return true;
}

// [debug] skip_sites=ID,ID,... (test bisection): resolved, not written, as ",ID,ID,". Stubs that jump to a skipped
// site's continuation are unaffected; skipping one half of a stub pair is the tester's call.
std::string ReadSkipSites() {
    wchar_t skipW[512] = {};

    GetPrivateProfileStringW(L"debug", L"skip_sites", L"", skipW, 512, Rsxr_IniPath().c_str());

    return RsxrStartup_ParseSkipSites(skipW);
}

// The native 7-string unit's startup checks, from the live (still unpatched) code. Returns [debug] skip_sites.
std::string ConfigureNativeUnit(DWORD d3d9Tick) {
    RsxrColour_CheckManager(d3d9Tick);  // a manager the game already built keeps the stock layout
    RsxrSubharm_Prepare();              // the readers' own subharmonic table, from the bound X_MTAB
    // The native strings: the function copies are built from the live code; if any differs from the generated one,
    // native strings are off (and with them the 7-string unit: nothing patched).
    RsxrGs_Prepare();
    RsxrChord_StartLoops(g_rsxr_native_strings != 0);
    // After the native strings: a failed copy is a missing prerequisite. The native tuner (features/tuner/tuner.h)
    // needs the native GuitarStrings, FretGrid and colour matrix (its copies carry their in-place edits).
    RsxrTuner8_Prepare();
    // Native 7-string mode = C-lite (the guitar is built with the arrangement's count) + the publication ports (that
    // can show it); neither works alone. Both need the native PegSet and the native tuner: the stock tuner session
    // keeps six slots per string array (peaks +80h, letters, picks) and its loops run to info+0Bh
    // (docs/ARCHITECTURE.md).
    const bool cliteMode = g_rsxr_native_pegset && g_rsxr_native_tuner;

    RsxrPublish_Start(cliteMode);
    // C-lite (features/clite/clite.h): a guitar BUILT with 7/8 strings needs the native ports (with all their
    // prerequisites, which include every native layout) and the native PegSet.
    RsxrClite_Configure(cliteMode);
    const std::string skip = ReadSkipSites();

    RsxrTuner8_ApplySkip(skip);

    if (!g_rsxr_native_tuner && g_rsxr_clite) {  // a skipped tuner site: clite (and its native_publish half) go too
        Rsxr_DisableFeature(RsxrFeature::Clite);
        RsxrLog("clite: off - the native tuner was turned off (a 7-built guitar needs the 8-slot tuner session)");
    }

    return skip;
}

// Since 1.0 the native layouts have no legacy fallback (model/groups.h Rsxr_IsSevenUnit): one member that is off after
// the checks above leaves the game stock - nothing of the main batch is written (plain PSARC is separate).
bool SevenUnitComplete() {
    const char* missing = MissingSevenUnitMember();

    if (!missing) {
        return true;
    }

    RsxrLog("7-string support OFF: %s is unavailable (no legacy fallback since 1.0) - nothing patched, the game "
            "stays stock (six strings)",
            missing);
    Fail("native 7-string unit incomplete (see the log)");

    return false;
}

// The subharmonic readers in the skip list's format (",ID,ID,"); see ApplyPatchRounds.
constexpr const char* kSubharmSites = ",SB1,SB2,SB3,SB4,";

// The main batch (startup_sites.h); false (after Fail) unless every round succeeded.
bool ApplyPatchRounds(const RsxrResolveResult& res, const std::vector<const RsxrHook*>& hooks, const std::string& skip,
                      std::vector<size_t>& written) {
    // X_MTAB lies inside SB4's overwritten bytes, so the subharmonic table must be prepared before they are written
    // (a later lookup of X_MTAB fails and the readers' bug #640 comes back unnoticed). Out of order: leave them stock.
    std::string effectiveSkip = skip;

    if (!RsxrSubharm_Prepared()) {
        RsxrLog("subharmonic table: ORDER ERROR - not prepared before the sites are written; SB1-SB4 are skipped");
        effectiveSkip += kSubharmSites;
    }

    const RsxrPatchResult pr = RsxrStartup_WriteSites(res, hooks, effectiveSkip, written);

    if (pr == RsxrPatchResult::FreezeTimeout) {
        Fail("patching failed (a game thread stayed inside a site; nothing written)");
        return false;
    }

    if (pr == RsxrPatchResult::PreconditionFailed) {
        Fail("native 7-string unit incomplete (ColourManager changed before patching; nothing written)");
        return false;
    }

    if (pr == RsxrPatchResult::Unrecoverable) {
        // Some sites could not be restored and stay ours (their groups are disabled); no retries.
        RsxrLog("patching stopped: restart the game and send rsxr.log with your bug report "
                "(UNRECOVERABLE: %u site(s) left written after a failed rollback)",
                unsigned(written.size()));
        Fail("patching failed: restart the game and send rsxr.log (UNRECOVERABLE rollback)");
        return false;
    }

    if (pr != RsxrPatchResult::Ok) {
        Fail("patching failed (core site; restored)");
        return false;
    }

    return true;
}

// The summary line, the plain-PSARC state and the overlay's status board.
void ReportStartup(size_t written, size_t resolved, size_t deferred) {
    RsxrLog("%u of %u sites patched, %u FretGrid sites deferred to the first guitar update (memory protection via %s)",
            unsigned(written), unsigned(resolved), unsigned(deferred), Rsxr_ProtectMethod());
    RsxrPlain_LogState("after the main batch");
    RsxrStartStatus st;

    st.state = RsxrStartState::Patched;
    st.written = unsigned(written);
    st.resolved = unsigned(resolved);
    std::snprintf(st.protect, sizeof st.protect, "%s", Rsxr_ProtectMethod());
    RsxrStatus_SetStart(st);
}

void VariantFrame(IDirect3DDevice9*) {
    RsxrVariant_OnFrame();
}

// With the overlay off, a Present hook whose only callback is the per-frame write-back of force_colourblind (the
// overlay's own Present callback does this while the overlay is on).
void InstallVariantFrame(void* device) {
    RsxrPresentCallbacks cb{};

    cb.onPresent = VariantFrame;
    if (!RsxrPresent_InstallOn(device, cb)) {
        RsxrLog("variant: per-frame colour mode hook not installed");
    }
}

// The ramp painter (D3D hooks). The sites written before stay in force whatever happens here.
// The same worker finds the device for the overlay ([overlay] enabled=1), or for the Present hook of
// force_colourblind when the overlay is off. DXT ramps are never painted.
void RunDeviceWorker(const RsxrColourConfig& cfg, DWORD d3d9Tick) {
    const RsxrSwapCfg sc{{cfg.gem6Rgb, cfg.gem6RgbCb}, rsxrrsmods::Present()};

    RsxrSwap_Configure(sc);
    RsxrWorkerOpts opts;

    if (RsxrOverlay_Enabled()) {
        opts.onDevice = RsxrOverlay_OnDevice;
        opts.recheck = RsxrPresent_Recheck;
    } else if (RsxrVariant_NeedsFrame()) {
        opts.onDevice = InstallVariantFrame;
        opts.recheck = RsxrPresent_Recheck;
    }

    RsxrRamp_RunWorker(sc, d3d9Tick, opts);  // does not return
}
}  // namespace

void Rsxr_Startup() {
    RsxrLog("RS Extended Range (RSXR) %s loaded", RSXR_VERSION);
    RsxrColourConfig cfg = LoadStartupConfig();
    const DWORD d3d9Tick = WaitForGame(cfg);
    GameText text;

    if (!FindGameText(text)) {
        return;
    }

    StartIsolatedFeatures(text);
    RsxrResolveResult res;
    std::vector<const RsxrHook*> hooks;

    if (!ResolveSites(text, res) || !PrepareHooks(res, hooks)) {
        return;
    }

    const std::string skip = ConfigureNativeUnit(d3d9Tick);
    std::vector<size_t> written;

    if (!SevenUnitComplete() || !ApplyPatchRounds(res, hooks, skip, written)) {
        return;
    }

    if (g_rsxr_clite) {
        RsxrClite_Start();
    }

    const size_t deferred = RsxrStartup_DeferFretGrid(res, hooks, skip);

    RsxrStartup_LogSites(res, hooks, skip);
    ReportStartup(written.size(), res.sites.size(), deferred);
    RunDeviceWorker(cfg, d3d9Tick);
}
