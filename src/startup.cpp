#include "startup.h"
#include "d3d/devscan.h"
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
#include "model/notices.h"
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
#include "startup_diag.h"
#include "startup_foreign.h"
#include "startup_notices.h"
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

void ConfigureFeatures(const std::wstring& ini) {
    RsxrDiag_Apply();         // [debug] diagnostics, private extras
    RsxrColour_Configure();   // string 6's colour
    RsxrString7_Configure();  // [neck] string7_line
    RsxrGs_Configure();
    RsxrFg_Configure();
    RsxrTuner8_Configure();
    RsxrPitch_Configure();  // needs MSVCR100's _msize
    rsxrng::Configure(true);
    RsxrHeadstock_Configure(ini.c_str());  // [assets]
    RsxrAlloc_Configure(ini.c_str());
    RsxrChord_Configure();
    RsxrDiagram_Configure(ini.c_str());

    RsxrPrivate_Start(ini.c_str());
    RsxrVariant_ReadIni(ini.c_str());  // [test] force_*

    RsxrTuner_Configure();  // [tuner], [debug] tuner_autotune
}

void LogConfig(const std::wstring& ini, bool found) {
    RsxrLog("config %ls: %s", ini.c_str(), found ? "found" : "not found (defaults)");

    RsxrDiag_LogConfig();  // the private extras
    RsxrColour_LogConfig();
    RsxrString7_LogConfig();
    RsxrColour_LogInvalidText();
}

// The first member of the native 7-string unit whose switch is off, or nullptr. The order comes from hook_rules.cpp.
const char* MissingSevenUnitMember() {
    return Rsxr_FirstMissingUnitMember();
}

void Fail(const char* why) {
    RsxrStartStatus st;

    st.state = RsxrStartState::Failed;
    std::snprintf(st.error, sizeof st.error, "%s", why);
    RsxrStatus_SetStart(st);
    RsxrDiagram_Disable();  // the FileOpener hook then passes every movie through
}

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

// Every setting, before any site is patched, because the stubs read g_rsxr_diag and g_rsxr_fx_rgb.
RsxrColourConfig LoadStartupConfig() {
    const std::wstring ini = Rsxr_IniPath();
    // Every key, read once for the features' startup reads and the overlay. Nothing is applied here.
    const bool found = RsxrSet_InitFromIni(ini.c_str());

    LogConfig(ini, found);
    ConfigureFeatures(ini);
    StartDebugProbes();
    RsxrPublish_ReadIni(ini.c_str());
    RsxrOverlay_Configure(ini.c_str());
    Rsxr_RegisterNotices();

    return RsxrColour_Config();
}

// The exe is VMProtect-packed, so we poll every 50 ms for d3d9.dll, the same signal the CDLC enabler uses. The game
// reads PSARC TOCs from then on, so the plain-PSARC sites must be in place first. The device worker hooks the device
// no earlier than 15 s after the returned tick.
DWORD WaitForGame(RsxrColourConfig& cfg) {
    Rsxr_Retry(1200, 50, [] { return GetModuleHandleW(L"d3d9.dll") != nullptr; });
    if (!GetModuleHandleW(L"d3d9.dll")) {
        RsxrLog("startup: the game did not load d3d9.dll within 60 s - patching anyway (the game may have read some "
                "song files before the PSARC sites were in place)");
    }
    RsxrColour_Start(cfg);  // RSMods' colour and glow

    return GetTickCount();
}

// The supported build's .text section. False after Fail for anything else.
bool FindGameText(GameText& text) {
    const HMODULE exe = GetModuleHandleW(nullptr);
    const DWORD checksum = RsxrPe_Nt(exe)->OptionalHeader.CheckSum;

    RsxrBuild build = RsxrBuild_FromChecksum(checksum);

    // [debug] pretend_unknown_build=1 tests the unsupported-build notice on a supported exe.
    if (RsxrConfig_ReadSwitch(L"debug", L"pretend_unknown_build", false, Rsxr_IniPath().c_str())) {
        RsxrLog("debug: pretend_unknown_build=1 -> the %s exe is handled as an unknown build", RsxrBuild_Name(build));
        build = RsxrBuild::Unknown;
    }

    RsxrStartupDiag_CheckExe(build);  // logs later, from its own thread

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

// Plain PSARC and SNG first, on their own, so a failure there disables only them. Likewise [test] fast and the UI log.
void StartIsolatedFeatures(const GameText& text) {
    const bool lp = RsxrBuild_Current() == RsxrBuild::LearnAndPlay;

    RsxrPlain_StartFromIni(kRsxrPlainHost, Rsxr_IniPath().c_str(), lp ? kRsxrPsarcSitesLp : kRsxrPsarcSites,
                           kRsxrPsarcSiteCount, text.va, text.size);
    RsxrFast_Start(Rsxr_IniPath().c_str(), lp ? kRsxrFastSitesLp : kRsxrFastSites, kRsxrFastSiteCount, text.va,
                   text.size);  // [test] fast
    RsxrUi_Start();             // "ui: OLD -> NEW" for test drivers
}

// [debug] fail_sites=ID,ID,... treats the listed sites as not found. A listed core site makes the start fail.
std::string ReadFailSites() {
    wchar_t failW[512] = {};

    GetPrivateProfileStringW(L"debug", L"fail_sites", L"", failW, 512, Rsxr_IniPath().c_str());

    return RsxrStartup_ParseSites(L"fail_sites", failW);
}

void ForceFailSites(RsxrResolveResult& res, const std::string& ids) {
    if (ids.empty()) {
        return;
    }

    for (auto it = res.resolved.begin(); it != res.resolved.end();) {
        if (ids.find("," + std::string(it->site->id) + ",") == std::string::npos) {
            ++it;
            continue;
        }

        res.failed.push_back(it->site);
        res.errors.push_back(std::string(it->site->id) + ": forced by [debug] fail_sites");
        it = res.resolved.erase(it);
        res.ok = false;
    }
}

// Resolves the main batch's sites. An unresolved site disables its feature group. A site of the core or of the native
// 7-string unit is fatal.
bool ResolveSites(const GameText& text, RsxrResolveResult& res) {
    const DWORD resolveTick = GetTickCount();
    RsxrResolveWatch watch;
    const RsxrSite* sites = RsxrBuild_Current() == RsxrBuild::LearnAndPlay ? kRsxrSitesLp : kRsxrSites;
    const std::string failSites = ReadFailSites();
    const int attempts = Rsxr_Retry(20, 500, [&] {  // .text may still be unpacking
        res = Rsxr_ResolveAll(sites, kRsxrSiteCount, reinterpret_cast<const uint8_t*>(text.va), text.size, text.va);
        ForceFailSites(res, failSites);

        return Rsxr_ResolveSettled(res, watch, kRsxrSiteCount);
    });

    RsxrLog("resolve: %d sites in %lu ms (%d attempt%s)", kRsxrSiteCount, GetTickCount() - resolveTick, attempts,
            attempts == 1 ? "" : "s");

    if (res.ok) {
        return true;
    }

    std::string fatal = "sites not resolved";

    if (!Rsxr_IsolateResolveFailures(
            res, kRsxrGroups, [](const std::string& m) { RsxrLog("%s", m.c_str()); }, &fatal)) {
        RsxrLog("nothing patched");
        Fail(fatal.c_str());
        return false;
    }

    return true;
}

// Binds every stub's variables before any jump to it exists; `hooks[i]` becomes the hook of `res.sites[i]`.
bool PrepareHooks(const RsxrResolveResult& res, std::vector<const RsxrHook*>& hooks) {
    // Build the side store's map here, because inside a game frame its allocation could throw.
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

// [debug] skip_sites=ID,ID,... resolves the listed sites but does not write them, for test bisection.
std::string ReadSkipSites() {
    wchar_t skipW[512] = {};

    GetPrivateProfileStringW(L"debug", L"skip_sites", L"", skipW, 512, Rsxr_IniPath().c_str());

    return RsxrStartup_ParseSites(L"skip_sites", skipW);
}

// The native 7-string unit's startup checks on the still unpatched code. Returns [debug] skip_sites.
std::string ConfigureNativeUnit(DWORD d3d9Tick) {
    RsxrColour_CheckManager(d3d9Tick);  // a manager the game already built keeps the stock layout
    RsxrSubharm_Prepare();              // the readers' own subharmonic table, from the bound X_MTAB
    // If a function copy differs from the generated one, native strings and the whole 7-string unit are off.
    RsxrGs_Prepare();
    RsxrChord_StartLoops(g_rsxr_native_strings != 0);
    // The native tuner needs the GuitarStrings, FretGrid and colour matrix copies made above.
    RsxrTuner8_Prepare();
    // Native 7-string mode needs C-lite and the publication ports, and neither works alone. Both need the native
    // PegSet and tuner, because the stock tuner session keeps six slots per string array and loops to info+0x0B.
    const bool cliteMode = g_rsxr_native_pegset && g_rsxr_native_tuner;

    RsxrPublish_Start(cliteMode);
    // A guitar built with 7 or 8 strings needs the native ports, with every native layout, and the native PegSet.
    RsxrClite_Configure(cliteMode);
    const std::string skip = ReadSkipSites();

    RsxrTuner8_ApplySkip(skip);

    if (!g_rsxr_native_tuner && g_rsxr_clite) {  // a skipped tuner site takes clite and native_publish along
        Rsxr_DisableFeature(RsxrFeature::Clite);
        RsxrLog("clite: off - the native tuner was turned off (a 7-built guitar needs the 8-slot tuner session)");
    }

    return skip;
}

// No legacy fallback. If a unit member is off after the checks above, the main batch is not written at all.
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

constexpr const char* kSubharmSites = ",SB1,SB2,SB3,SB4,";

// The main batch. False after Fail unless every round succeeded.
bool ApplyPatchRounds(const RsxrResolveResult& res, const std::vector<const RsxrHook*>& hooks, const std::string& skip,
                      std::vector<size_t>& written) {
    // X_MTAB lies inside SB4's overwritten bytes, so the subharmonic table must be prepared before they are written.
    // Otherwise bug #640 comes back unnoticed. Out of order, the readers stay stock.
    std::string effectiveSkip = skip;

    if (!RsxrSubharm_Prepared()) {
        RsxrLog("subharmonic table: ORDER ERROR - not prepared before the sites are written; SB1-SB4 are skipped");
        effectiveSkip += kSubharmSites;
    }

    const RsxrPatchResult pr = RsxrStartup_WriteSites(res, hooks, effectiveSkip, written);

    if (pr == RsxrPatchResult::FreezeTimeout) {
        Fail("patching failed (the game threads could not be paused; nothing written, see rsxr.log)");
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

// The failed-site diagnostics run once when startup ends, after patching, because they scan the whole code section.
// Call Flush before RunAfterFailure and RunDeviceWorker, which do not return, so the destructor never runs.
class FailedSiteReport {
public:
    FailedSiteReport(const GameText& text, const RsxrResolveResult& res) : text_(text), res_(res) {}

    FailedSiteReport(const FailedSiteReport&) = delete;
    FailedSiteReport& operator=(const FailedSiteReport&) = delete;

    ~FailedSiteReport() { Flush(); }

    void Flush() {
        if (!done_) {
            done_ = true;
            RsxrStartupDiag_FailedSites(res_.failed, text_.va, text_.size);
        }
    }

private:
    const GameText& text_;
    const RsxrResolveResult& res_;
    bool done_ = false;
};

void ReportStartup(size_t written, size_t resolved, size_t deferred) {
    RsxrLog("%u of %u sites patched, %u FretGrid sites deferred to the first guitar update (memory protection via %s)",
            unsigned(written), unsigned(resolved), unsigned(deferred), Rsxr_ProtectMethod());
    RsxrPlain_LogState(kRsxrPlainHost, "after the main batch");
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

// With the overlay off, a Present hook that only writes back force_colourblind each frame.
void InstallVariantFrame(void* device) {
    RsxrPresentCallbacks cb{};

    cb.onPresent = VariantFrame;
    if (!RsxrPresent_InstallOn(device, cb)) {
        RsxrLog("variant: per-frame colour mode hook not installed");
    }
}

// Where the startup notices go (Rsxr_LogNotices) when the overlay can reach the device.
const char* NoticeWhere() {
    if (!RsxrOverlay_Enabled()) {
        return "log only: [overlay] enabled=0";
    }
    if (!RsxrOverlay_NoticesOn()) {
        return "log only: [overlay] notices=0";
    }

    return "shown once in the main menu";
}

constexpr const char* kNoticeScan = "shown once on screen, if the device scan finds the game's device";

// The ramp painter. Sites written before stay in force whatever happens here. The same worker finds the device for
// the overlay or for the force_colourblind Present hook. DXT ramps are never painted.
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

    Rsxr_LogNotices(NoticeWhere());
    RsxrRamp_RunWorker(sc, d3d9Tick, opts);  // does not return
}

// Binds the data references PrepareHooks did not reach. The device finder needs X_TCS and X_THEAD.
void BindResolvedRefs(const RsxrResolveResult& res) {
    for (const auto& r : res.resolved) {
        const RsxrHook* h = Rsxr_FindHook(r.site->id);

        if (h && h->ref && h->target && !*h->target) {
            *h->target = r.target;
        }
    }
}

// After a failed start the device worker still runs alone, so the overlay can show the notice and its menu. Without a
// resolve no game address can be trusted, so the device scan finds the device through d3d9 alone.
void RunAfterFailure(DWORD d3d9Tick, const RsxrResolveResult* res) {
    const RsxrNoticeRoute route = RsxrNotice_Route(RsxrOverlay_Enabled(), RsxrOverlay_NoticesOn(), res != nullptr);

    if (route == RsxrNoticeRoute::LogOnly) {
        Rsxr_LogNotices(NoticeWhere());
        return;
    }

    if (route == RsxrNoticeRoute::DeviceScan || !res) {
        Rsxr_LogNotices(kNoticeScan);
        RsxrOverlay_SetNoticeOnly();
        RsxrDevScan_Run(d3d9Tick, RsxrOverlay_OnVtable);  // returns only when no device was found
        return;
    }

    Rsxr_LogNotices(NoticeWhere());
    BindResolvedRefs(*res);
    RsxrWorkerOpts opts;

    opts.onDevice = RsxrOverlay_OnDevice;
    opts.recheck = RsxrPresent_Recheck;
    opts.deviceOnly = true;
    RsxrRamp_RunWorker(RsxrSwapCfg{}, d3d9Tick, opts);  // does not return
}
}  // namespace

void Rsxr_Startup() {
    RsxrLog("RS Extended Range (RSXR) %s loaded", RSXR_VERSION);
    RsxrColourConfig cfg = LoadStartupConfig();
    const DWORD d3d9Tick = WaitForGame(cfg);
    GameText text;

    if (!FindGameText(text)) {
        RunAfterFailure(d3d9Tick, nullptr);
        return;
    }

    StartIsolatedFeatures(text);
    RsxrResolveResult res;
    FailedSiteReport report(text, res);
    std::vector<const RsxrHook*> hooks;

    if (!ResolveSites(text, res) || !PrepareHooks(res, hooks)) {
        report.Flush();  // RunAfterFailure may not return
        RunAfterFailure(d3d9Tick, &res);
        return;
    }

    const std::string skip = ConfigureNativeUnit(d3d9Tick);
    std::vector<size_t> written;

    if (!SevenUnitComplete() || !ApplyPatchRounds(res, hooks, skip, written)) {
        report.Flush();  // RunAfterFailure may not return
        RunAfterFailure(d3d9Tick, &res);
        return;
    }

    RsxrClite_Start();
    const size_t deferred = RsxrStartup_DeferFretGrid(res, hooks, skip);
    const RsxrSite* sites = RsxrBuild_Current() == RsxrBuild::LearnAndPlay ? kRsxrSitesLp : kRsxrSites;

    RsxrStartup_CheckHandledElsewhere(sites, kRsxrSiteCount, res, written, text.va, text.size);
    RsxrStartup_LogSites(res, hooks, skip);
    ReportStartup(written.size(), res.sites.size(), deferred);
    report.Flush();  // RunDeviceWorker does not return
    RunDeviceWorker(cfg, d3d9Tick);
}
