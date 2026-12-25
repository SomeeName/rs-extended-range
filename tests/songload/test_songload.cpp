#include "features/songload/songload.h"
#include "hook_rules.h"
#include "model/gates.h"
#include "model/groups.h"
#include "platform/log.h"
#include "tempfile.h"
#include "test.h"
#include "testutil.h"
#include <windows.h>
#include <cstring>
#include <string>
#include <vector>

extern "C" uintptr_t g_rsxr_song_bank_done;
extern "C" uintptr_t g_rsxr_song_bank_last;
extern "C" void Rsxr_Mid_SongLoadStart(RsxrMid::Context&);
extern "C" void Rsxr_Mid_SongBankState(RsxrMid::Context&);
extern "C" void Rsxr_Mid_SongBankResult(RsxrMid::Context&);
extern "C" void Rsxr_Mid_SongBankLast(RsxrMid::Context&);
extern "C" void Rsxr_Mid_SongChartFailed(RsxrMid::Context&);

namespace {
struct Job {
    uint32_t manager = 0, entry = 0, chart = 0, missing = 1;
};

uint32_t g_finished = 0;  // the job the fake bank callback was called with

void __cdecl FakeBankDone(uint32_t, uint32_t, uint32_t job) {
    g_finished = job;
}

struct Setup {
    rsxrtest::Restore<uintptr_t> fix{g_rsxr_song_load_fix};
    rsxrtest::Restore<uintptr_t> delay{g_rsxr_song_load_delay};
    rsxrtest::Restore<uintptr_t> done{g_rsxr_song_bank_done};
    rsxrtest::Restore<uintptr_t> last{g_rsxr_song_bank_last};
    Job job;
    RsxrMid::Context c{};

    Setup() {
        g_rsxr_song_load_fix = 1;
        g_rsxr_song_load_delay = 0;
        g_rsxr_song_bank_done = reinterpret_cast<uintptr_t>(&FakeBankDone);
        g_rsxr_song_bank_last = 0x1000;
        g_finished = 0;
        c.esi = Address();
    }

    uint32_t Address() const { return uint32_t(reinterpret_cast<uintptr_t>(&job)); }
};
}  // namespace

TEST(songload_is_optional_and_failure_isolated) {
    rsxrtest::Restore<uintptr_t> fix(g_rsxr_song_load_fix);
    rsxrtest::Restore<uintptr_t> delay(g_rsxr_song_load_delay);

    Rsxr_ResetFeatureFailures();

    for (const char* id : {"SongLoadStart", "SongBankState", "SongBankResult", "SongBankLast", "SongChartFailed"}) {
        const RsxrHook* h = Rsxr_FindHook(id);

        CHECK(h && Rsxr_FeatureOf(*h) == RsxrFeature::SongLoad);

        if (!h) {
            continue;
        }

        g_rsxr_song_load_fix = 1;
        g_rsxr_song_load_delay = 0;
        CHECK(Rsxr_ShouldPatch(*h, false, false, true, true));
        g_rsxr_song_load_fix = 0;
        CHECK(!Rsxr_ShouldPatch(*h, false, false, true, true));
        g_rsxr_song_load_delay = 200;  // the test delay needs its hook without the fix too
        CHECK(Rsxr_ShouldPatch(*h, false, false, true, true));
    }

    g_rsxr_song_load_fix = 1;
    CHECK(!Rsxr_IsSevenUnit(RsxrFeature::SongLoad));
    CHECK(Rsxr_DisableFeature(RsxrFeature::SongLoad));
    CHECK_EQ(g_rsxr_song_load_fix, uintptr_t(0));
    CHECK_EQ(g_rsxr_song_load_delay, uintptr_t(0));
    CHECK(!Rsxr_FeatureDisabled(RsxrFeature::Core));
    Rsxr_ResetFeatureFailures();
}

TEST(songload_counts_both_parts_from_the_start) {
    Setup s;

    Rsxr_Mid_SongLoadStart(s.c);
    CHECK_EQ(s.job.missing, rsxrsongload::kParts);
}

TEST(songload_bank_without_a_request_is_finished_at_once) {
    for (const int state : {-1, 0, 1, 2, 3}) {
        Setup s;

        s.c.eax = uint32_t(state);
        Rsxr_Mid_SongBankState(s.c);
        CHECK_EQ(g_finished, state >= 2 ? s.Address() : 0u);
        CHECK_EQ(s.c.eax, uint32_t(state));
    }
}

TEST(songload_bank_result_never_reaches_the_stock_count) {
    for (const int result : {-1, 0, 1, 2, 3}) {
        Setup s;

        s.c.eax = uint32_t(result);
        Rsxr_Mid_SongBankResult(s.c);
        CHECK_EQ(g_finished, result == 2 ? 0u : s.Address());  // only an accepted request sends the callback itself
        CHECK(s.c.eax != 2u);
    }
}

TEST(songload_bank_last_skips_only_a_missing_chart) {
    Setup s;

    s.c.jump = 0x55;
    s.job.chart = 0x1234;
    Rsxr_Mid_SongBankLast(s.c);
    CHECK_EQ(s.c.jump, 0x55u);
    s.job.chart = 0;
    Rsxr_Mid_SongBankLast(s.c);
    CHECK_EQ(s.c.jump, 0x1042u);
}

TEST(songload_switched_off_changes_nothing) {
    Setup s;

    g_rsxr_song_load_fix = 0;
    s.c.eax = 2;
    s.c.jump = 0x55;
    Rsxr_Mid_SongLoadStart(s.c);
    Rsxr_Mid_SongBankState(s.c);
    Rsxr_Mid_SongBankResult(s.c);
    Rsxr_Mid_SongBankLast(s.c);
    CHECK_EQ(s.job.missing, 1u);
    CHECK_EQ(s.c.eax, 2u);
    CHECK_EQ(s.c.jump, 0x55u);
    CHECK_EQ(g_finished, 0u);
}

TEST(songload_delay_is_zero_to_the_cap) {
    struct Case {
        const char* value;
        uintptr_t want;
    };

    rsxrtest::Restore<uintptr_t> fix(g_rsxr_song_load_fix);
    rsxrtest::Restore<uintptr_t> delay(g_rsxr_song_load_delay);

    for (const Case& c : {Case{"0", 0}, Case{"200", 200}, Case{"10000", kRsxrSongLoadDelayMaxMs}, Case{"10001", 0},
                          Case{"-5", 0}, Case{"abc", 0}}) {
        const std::wstring p = rsxrtest::TempIni(
            L"song_load_delay", (std::string("[debug]\r\nsong_load_delay_ms=") + c.value + "\r\n").c_str());

        kRsxrSongLoadSettings.read(p.c_str());
        CHECK_EQ(g_rsxr_song_load_delay, c.want);
        CHECK_EQ(g_rsxr_song_load_fix, uintptr_t(1));
        DeleteFileW(p.c_str());
    }
}

namespace {
std::vector<std::string> g_lines;

// The log lines of a chart that failed to load, with `name` in its song entry.
std::vector<std::string> ChartFailed(const char* name) {
    uint32_t entry[0x40 / 4] = {};
    uint32_t* text = entry + 0x24 / 4;  // a game string that points to its text
    RsxrMid::Context c{};

    text[0] = uint32_t(reinterpret_cast<uintptr_t>(name));
    text[4] = text[0] + uint32_t(std::strlen(name));
    text[5] = text[4] + 1;
    c.esi = uint32_t(reinterpret_cast<uintptr_t>(entry));
    g_lines.clear();
    RsxrLog_SetSink([](const char* line) { g_lines.push_back(line); });
    Rsxr_Mid_SongChartFailed(c);
    RsxrLog_SetSink(nullptr);

    return g_lines;
}
}  // namespace

TEST(songload_failed_chart_is_named_in_the_log) {
    using Lines = std::vector<std::string>;

    const Setup s;

    CHECK(ChartFailed("test_song_lead") ==
          Lines({"song load: the chart 'test_song_lead' could not be loaded, so this song cannot start"}));
    CHECK(ChartFailed("") ==
          Lines({"song load: a chart without a name was dropped, the song was probably left while it loaded"}));
    g_rsxr_song_load_fix = 0;
    CHECK(ChartFailed("test_song_lead").empty());
}
