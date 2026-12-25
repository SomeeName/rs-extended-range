// The deferred FretGrid write and the per-site log lines of startup_sites.cpp.
#include "executable.h"
#include "features/chords/chords.h"
#include "features/clite/clite.h"
#include "features/colours/colours.h"
#include "features/diagrams/diagrams.h"
#include "features/fretgrid/fretgrid.h"
#include "features/headstock/headstock.h"
#include "features/menuload/menuload.h"
#include "features/nextgrid/nextgrid.h"
#include "features/pitch/pitch.h"
#include "features/publish/publish.h"
#include "features/songload/songload.h"
#include "features/strings/strings.h"
#include "features/tones/tones.h"
#include "features/tuner/tuner.h"
#include "generated/sites.generated.h"
#include "hook_rules.h"
#include "logcapture.h"
#include "model/gates.h"
#include "platform/resolve.h"
#include "startup_sites.h"
#include "test.h"
#include "testutil.h"
#include <cstring>

namespace {
// Two deferred FretGrid sites in fake game code, handed over like startup does it.
struct Deferred {
    rsxrtest::Restore<uintptr_t> native{g_rsxr_native_fretgrid}, row{g_rsxr_fg_row};
    rsxrtest::Restore<uintptr_t> tuner{g_rsxr_native_tuner}, publish{g_rsxr_publish_ports}, clite{g_rsxr_clite};
    rsxrtest::ExecPage code;
    RsxrSite sites[2] = {
        {"FGRa", "", 0, "11 12", RsxrKind::Bytes, 2, -1, 0, 0, "21 22"},
        {"FGRb", "", 0, "13 14", RsxrKind::Bytes, 2, -1, 0, 0, "23 24"},
    };
    RsxrHook hook = Rsxr_Site("FGR").Gate(kRsxrGateFretgrid | kRsxrGateFgDeferred);
    RsxrResolveResult resolved{};
    uint8_t guitar[0x40] = {};

    Deferred() {
        Rsxr_ResetFeatureFailures();
        rsxrfg::ConfigureDeferred(true);
        const uint8_t stock[] = {0x11, 0x12, 0x13, 0x14};

        std::memcpy(code.p, stock, sizeof stock);
        resolved.sites = {{&sites[0], code.At(0), 0, {0x11, 0x12}}, {&sites[1], code.At(2), 0, {0x13, 0x14}}};
    }

    ~Deferred() {
        rsxrfg::SetDeferredApply(nullptr);
        Rsxr_ResetFeatureFailures();
    }

    void HandOver() {
        CHECK_EQ(RsxrStartup_DeferFretGrid(resolved, {&hook, &hook}, ","), size_t(2));
        code.Seal();
    }

    void FirstUpdate() {
        uint8_t* grid = guitar;  // registered native, so the update doesn't migrate it

        std::memcpy(guitar + 0x10, &grid, sizeof grid);
        rsxrfg::MarkNative(grid, guitar);
        rsxrfg::OnGuitarUpdate(guitar);
    }

    bool Holds(std::initializer_list<uint8_t> bytes) const { return !std::memcmp(code.p, bytes.begin(), bytes.size()); }
};
}  // namespace

TEST(startup_deferred_sites_are_written_by_the_first_guitar_update) {
    Deferred d;

    d.HandOver();
    CHECK(d.Holds({0x11, 0x12, 0x13, 0x14}));
    d.FirstUpdate();
    CHECK(d.Holds({0x21, 0x22, 0x23, 0x24}));
    CHECK(!Rsxr_FeatureDisabled(RsxrFeature::Fretgrid));
}

TEST(startup_deferred_write_leaves_another_programs_patch_alone) {
    Deferred d;
    rsxrtest::LogCapture log;

    d.HandOver();
    DWORD old;

    VirtualProtect(d.code.p, 4, PAGE_EXECUTE_READWRITE, &old);
    d.code.p[3] = 0xE9;
    VirtualProtect(d.code.p, 4, PAGE_EXECUTE_READ, &old);
    d.FirstUpdate();
    CHECK(d.Holds({0x11, 0x12, 0x13, 0xE9}));
    CHECK(Rsxr_FeatureDisabled(RsxrFeature::Fretgrid));
    CHECK_EQ(g_rsxr_native_fretgrid, uintptr_t(0));
    CHECK_EQ(log.Count("fretgrid: the bytes of FGRb changed after the resolve"), 1);
}

// No stub exists for a deferred hook, so it must not become a jump to nowhere.
TEST(startup_deferred_hook_site_is_refused) {
    Deferred d;

    d.sites[1].kind = RsxrKind::Jmp;
    d.HandOver();
    d.FirstUpdate();
    CHECK(d.Holds({0x11, 0x12, 0x13, 0x14}));
    CHECK(Rsxr_FeatureDisabled(RsxrFeature::Fretgrid));
}

namespace {
// The log line of one site at 0x1000 with the target 0x2000.
std::string SiteLine(const RsxrHook& hook, const char* skip = ",") {
    const RsxrSite site{hook.id, "", 0, "", RsxrKind::Jmp, 5, -1, 4, 5};
    RsxrResolveResult res{};
    rsxrtest::LogCapture log;

    res.sites.push_back({&site, 0x1000, 0x2000, {}});
    RsxrStartup_LogSites(res, {&hook}, skip);

    return rsxrtest::LogLines().empty() ? std::string() : rsxrtest::LogLines()[0];
}

std::string OffLine(const char* what) {
    return std::string("resolved S    at 00001000 (") + what + " off: not patched)";
}
}  // namespace

TEST(startup_log_says_what_happened_to_a_site) {
    rsxrtest::Restore fretgrid(g_rsxr_native_fretgrid);
    const RsxrHook plain = Rsxr_Site("PT1");
    const RsxrHook deferred = Rsxr_Site("FGR1").Gate(kRsxrGateFretgrid | kRsxrGateFgDeferred);

    Rsxr_ResetFeatureFailures();
    g_rsxr_native_fretgrid = 1;
    CHECK_EQ(SiteLine(Rsxr_Ref("RF1", nullptr)), std::string("resolved RF1     at 00001000 -> 00002000"));
    CHECK_EQ(SiteLine(plain), std::string("patched PT1  at 00001000 (original target 00002000)"));
    CHECK_EQ(SiteLine(deferred),
             std::string("deferred FGR1 at 00001000 (written on the game thread by the first guitar update)"));
    CHECK_EQ(SiteLine(Rsxr_Site("FGHK").Gate(kRsxrGateFretgrid)),
             std::string("patched FGHK at 00001000 (original target 00002000)"));

    // The skip list wins over the deferral, and a switch that is off wins over the skip list.
    CHECK_EQ(SiteLine(plain, ",A,PT1,"), std::string("resolved PT1  at 00001000 ([debug] skip_sites: not patched)"));
    CHECK_EQ(SiteLine(deferred, ",FGR1,"), std::string("resolved FGR1 at 00001000 ([debug] skip_sites: not patched)"));
    CHECK_EQ(SiteLine(Rsxr_Site("S").Diag(), ",S,"), OffLine("diagnostics"));

    // Only whole ids match.
    for (const char* skip : {",PT,", ",PT10,", ",XPT1,", ",,", ""}) {
        CHECK_EQ(SiteLine(plain, skip), std::string("patched PT1  at 00001000 (original target 00002000)"));
    }

    CHECK(Rsxr_DisableFeature(RsxrFeature::Diagrams));
    CHECK_EQ(SiteLine(*Rsxr_FindHook("DGM")), std::string("resolved DGM  at 00001000 (group ") +
                                                  Rsxr_FeatureName(RsxrFeature::Diagrams) + " disabled: not patched)");
    Rsxr_ResetFeatureFailures();
}

TEST(startup_log_names_the_switch_that_is_off) {
    rsxrtest::Restore pegs(g_rsxr_native_pegset), fretgrid(g_rsxr_native_fretgrid), diagrams(g_rsxr_diagrams);
    rsxrtest::Restore retry(g_rsxr_menu_retry), load(g_rsxr_song_load_fix), delay(g_rsxr_song_load_delay);
    rsxrtest::Restore tones(g_rsxr_tones);
    const RsxrHook site = Rsxr_Site("S");

    g_rsxr_native_pegset = g_rsxr_native_fretgrid = g_rsxr_diagrams = g_rsxr_menu_retry = g_rsxr_tones = 0;
    g_rsxr_song_load_fix = g_rsxr_song_load_delay = 0;
    CHECK_EQ(SiteLine(site.Gate(kRsxrGatePegs)), OffLine("the native PegSet"));
    CHECK_EQ(SiteLine(site.Gate(kRsxrGateFretgrid)), OffLine("the native FretGrid"));
    CHECK_EQ(SiteLine(site.Gate(kRsxrGateDiagrams)), OffLine("[chords] diagrams7"));
    CHECK_EQ(SiteLine(site.Gate(kRsxrGateMenuLoad)), OffLine("[fixes] menu_retry"));
    CHECK_EQ(SiteLine(site.Gate(kRsxrGateSongLoad)), OffLine("[fixes] song_load"));
    CHECK_EQ(SiteLine(site.Gate(kRsxrGateTones)), OffLine("the extra tone slots"));
    // A switch that is on is not the reason.
    g_rsxr_native_pegset = 1;
    CHECK_EQ(SiteLine(site.Gate(kRsxrGatePegs | kRsxrGateMenuLoad)), OffLine("[fixes] menu_retry"));
    CHECK_EQ(SiteLine(site.Gate(kRsxrGatePegs).Diag()), OffLine("diagnostics"));
    CHECK_EQ(std::string(Rsxr_OffReason(site.Private().Diag(), false, false, true, true)),
             std::string("the private extras"));
}

// A gate without a rule in hook_rules.cpp would never keep a site unwritten.
TEST(startup_every_gate_in_the_hook_tables_can_be_off) {
    rsxrtest::Restore fretgrid(g_rsxr_native_fretgrid), pitch(g_rsxr_native_pitch), next(g_rsxr_native_nextgrid);
    rsxrtest::Restore colours(g_rsxr_native_colours), tuner(g_rsxr_native_tuner), chords(g_rsxr_native_chordloops);
    rsxrtest::Restore publish(g_rsxr_publish_ports), clite(g_rsxr_clite), line(g_rsxr_string7_on);
    rsxrtest::Restore diagrams(g_rsxr_diagrams), glow(g_rsxr_glow_fix), tones(g_rsxr_tones);
    rsxrtest::Restore retry(g_rsxr_menu_retry), load(g_rsxr_song_load_fix), delay(g_rsxr_song_load_delay);
    rsxrtest::Restore filter(g_rsxr_tn_filter), labels(g_rsxr_tn_labels);
    uint32_t used = 0;

    for (int i = 0; i < kRsxrSiteCount; ++i) {
        used |= Rsxr_FindHook(kRsxrSites[i].id)->gates;
    }

    used &= ~(kRsxrGateFgDeferred | kRsxrGateTestVariant);  // a marker, and a private switch
    g_rsxr_native_fretgrid = g_rsxr_native_pitch = g_rsxr_native_nextgrid = g_rsxr_native_colours = 0;
    g_rsxr_native_tuner = g_rsxr_native_chordloops = g_rsxr_publish_ports = g_rsxr_clite = g_rsxr_string7_on = 0;
    g_rsxr_diagrams = g_rsxr_glow_fix = g_rsxr_tones = g_rsxr_menu_retry = 0;
    g_rsxr_song_load_fix = g_rsxr_song_load_delay = g_rsxr_tn_filter = g_rsxr_tn_labels = 0;

    for (uint32_t bit = 1; bit; bit <<= 1) {
        if (used & bit) {
            CHECK(Rsxr_OffReason(Rsxr_Site("S").Gate(bit), true, true, false, false) != nullptr);
        }
    }
}
