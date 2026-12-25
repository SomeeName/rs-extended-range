#include "model/groups.h"
#include "model/notices.h"
#include "test.h"
#include <cstdio>
#include <cstring>
#include <utility>

namespace {
RsxrStartStatus Start(RsxrStartState state, const char* error = "") {
    RsxrStartStatus s;

    s.state = state;
    std::snprintf(s.error, sizeof s.error, "%s", error);

    return s;
}

bool Has(const RsxrNotice& n, const char* part) {
    return std::strstr(n.text, part) || std::strstr(n.action, part);
}

RsxrNoticeFrame Frame(uint32_t now, bool inMenu, int count = 1, bool dismiss = false) {
    RsxrNoticeFrame f;

    f.ready = true;
    f.count = count;
    f.inMenu = inMenu;
    f.dismiss = dismiss;
    f.now = now;

    return f;
}

constexpr uint32_t kFrameMs = 16;
}  // namespace

TEST(notices_unsupported_build_names_the_supported_builds) {
    RsxrNoticeList l;

    RsxrNotice_FromStart(Start(RsxrStartState::Failed, "unsupported game build (PE checksum)"), false, l);
    CHECK_EQ(l.count, 1);
    CHECK(Has(l.items[0], "not supported") && Has(l.items[0], "Learn & Play") && Has(l.items[0], "September 2022"));
}

TEST(notices_failed_start_gives_the_reason_and_what_to_do) {
    RsxrNoticeList l;

    RsxrNotice_FromStart(Start(RsxrStartState::Failed, "patching failed (core site; restored)"), true, l);
    CHECK_EQ(l.count, 1);
    CHECK(Has(l.items[0], "could not start") && Has(l.items[0], "patching failed (core site; restored)"));
    CHECK(Has(l.items[0], "Verify the game files in Steam"));
}

TEST(notices_none_while_starting_or_after_a_good_start) {
    RsxrNoticeList l;

    RsxrNotice_FromStart(Start(RsxrStartState::Starting), true, l);
    RsxrNotice_FromStart(Start(RsxrStartState::Patched), true, l);
    CHECK_EQ(l.count, 0);
}

TEST(notices_features_off_lists_only_player_facing_groups) {
    bool off[size_t(RsxrFeature::Count)] = {};
    RsxrNoticeList l;

    off[size_t(RsxrFeature::Core)] = true;
    off[size_t(RsxrFeature::Private)] = true;
    off[size_t(RsxrFeature::Diag)] = true;
    RsxrNotice_FromFeatures(Start(RsxrStartState::Patched), off, int(RsxrFeature::Count), l);
    CHECK_EQ(l.count, 0);

    off[size_t(RsxrFeature::MenuLoad)] = true;
    off[size_t(RsxrFeature::Tones)] = true;
    RsxrNotice_FromFeatures(Start(RsxrStartState::Patched), off, int(RsxrFeature::Count), l);
    CHECK_EQ(l.count, 1);
    CHECK(Has(l.items[0], "menu loading retry, 26 tone slots."));
    CHECK(!Has(l.items[0], "core") && !Has(l.items[0], "[debug]"));
}

TEST(notices_features_off_is_silent_after_a_failed_start) {
    bool off[size_t(RsxrFeature::Count)] = {};
    RsxrNoticeList l;

    off[size_t(RsxrFeature::MenuLoad)] = true;
    RsxrNotice_FromFeatures(Start(RsxrStartState::Failed, "x"), off, int(RsxrFeature::Count), l);
    RsxrNotice_FromFeatures(Start(RsxrStartState::Patched), nullptr, int(RsxrFeature::Count), l);
    CHECK_EQ(l.count, 0);
}

TEST(notices_changed_exe_only_together_with_another_problem) {
    RsxrExeCheckStatus exe;

    exe.done = true;
    exe.known = true;
    exe.matches = false;

    RsxrNoticeList quiet;

    RsxrNotice_FromExeCheck(exe, false, quiet);
    CHECK(quiet.count == 0);

    RsxrNoticeList shown;

    RsxrNotice_FromExeCheck(exe, true, shown);
    CHECK(shown.count == 1);
    CHECK(Has(shown.items[0], "Verify the game files"));

    exe.matches = true;
    RsxrNoticeList same;

    RsxrNotice_FromExeCheck(exe, true, same);
    CHECK(same.count == 0);
}

TEST(notices_list_is_bounded) {
    RsxrNoticeList l;

    for (int i = 0; i < kRsxrNoticeMax; ++i) {
        CHECK(RsxrNotice_Add(l, "t", "a"));
    }

    CHECK(!RsxrNotice_Add(l, "t", "a"));
    CHECK_EQ(l.count, kRsxrNoticeMax);
}

namespace {
void SourceA(RsxrNoticeList& l) {
    RsxrNotice_Add(l, "a", "do a");
}

void SourceB(RsxrNoticeList& l) {
    RsxrNotice_Add(l, "b", "do b");
}
}  // namespace

TEST(notices_sources_run_in_order_once_each) {
    RsxrNotice_ClearSourcesForTests();
    CHECK(!RsxrNotice_AddSource(nullptr));
    CHECK(RsxrNotice_AddSource(SourceA) && RsxrNotice_AddSource(SourceB) && RsxrNotice_AddSource(SourceA));
    RsxrNoticeList l;

    RsxrNotice_Add(l, "stale", "");
    RsxrNotice_Collect(l);
    CHECK_EQ(l.count, 2);
    CHECK(!std::strcmp(l.items[0].text, "a") && !std::strcmp(l.items[1].text, "b"));
    RsxrNotice_ClearSourcesForTests();
}

TEST(notices_only_the_main_menu_counts_as_menu) {
    CHECK(RsxrNotice_IsMenuState("MainMenu"));
    CHECK(!RsxrNotice_IsMenuState("LearnASong_Game"));
    CHECK(!RsxrNotice_IsMenuState("MainMenuX"));
    CHECK(!RsxrNotice_IsMenuState(""));
    CHECK(!RsxrNotice_IsMenuState(nullptr));
}

TEST(notices_wait_for_the_start_and_the_menu) {
    RsxrNoticeShow s;
    RsxrNoticeFrame f = Frame(0, true);

    f.ready = false;
    CHECK(!RsxrNotice_Step(s, f));
    CHECK(!RsxrNotice_Step(s, Frame(0, false)));
    CHECK(s.phase == RsxrNoticePhase::Waiting);
    CHECK(RsxrNotice_Step(s, Frame(0, true)));
    CHECK(s.phase == RsxrNoticePhase::Showing);
}

TEST(notices_none_to_show_ends_at_once) {
    RsxrNoticeShow s;

    CHECK(!RsxrNotice_Step(s, Frame(0, true, 0)));
    CHECK(s.phase == RsxrNoticePhase::Done);
    CHECK(!RsxrNotice_Step(s, Frame(kFrameMs, true, 1)));
}

TEST(notices_hide_after_the_show_time_in_the_menu) {
    RsxrNoticeShow s;
    uint32_t t = 0;

    CHECK(RsxrNotice_Step(s, Frame(t, true)));
    t += kRsxrNoticeShowMs - kFrameMs;
    CHECK(RsxrNotice_Step(s, Frame(t, true)));
    t += kFrameMs;
    CHECK(!RsxrNotice_Step(s, Frame(t, true)));
    CHECK(s.phase == RsxrNoticePhase::Done);
}

TEST(notices_pause_outside_the_menu_and_never_show_there) {
    RsxrNoticeShow s;
    const uint32_t half = kRsxrNoticeShowMs / 2;

    CHECK(RsxrNotice_Step(s, Frame(0, true)));
    CHECK(RsxrNotice_Step(s, Frame(half, true)));
    CHECK(!RsxrNotice_Step(s, Frame(half + kFrameMs, false)));                         // in a song: hidden
    CHECK(!RsxrNotice_Step(s, Frame(half + 10 * kRsxrNoticeShowMs, false)));           // the song's time does not count
    CHECK(RsxrNotice_Step(s, Frame(half + 10 * kRsxrNoticeShowMs + kFrameMs, true)));  // back in the menu
    CHECK(s.shownMs == half);
}

TEST(notices_dismiss_ends_them_for_good) {
    RsxrNoticeShow s;

    CHECK(RsxrNotice_Step(s, Frame(0, true)));
    CHECK(!RsxrNotice_Step(s, Frame(kFrameMs, true, 1, true)));
    CHECK(!RsxrNotice_Step(s, Frame(2 * kFrameMs, true)));
    CHECK(s.phase == RsxrNoticePhase::Done);
}

TEST(notices_tick_wrap_counts_the_real_time) {
    RsxrNoticeShow s;
    const uint32_t before = 0xFFFFFFFFu - kFrameMs + 1;

    CHECK(RsxrNotice_Step(s, Frame(before, true)));
    CHECK(RsxrNotice_Step(s, Frame(kFrameMs, true)));
    CHECK_EQ(s.shownMs, 2 * kFrameMs);
}

TEST(notices_route_after_a_failed_start) {
    CHECK(RsxrNotice_Route(false, true, true) == RsxrNoticeRoute::LogOnly);
    CHECK(RsxrNotice_Route(true, false, true) == RsxrNoticeRoute::GameDevice);  // F9 still opens the menu
    CHECK(RsxrNotice_Route(true, false, false) == RsxrNoticeRoute::LogOnly);
    CHECK(RsxrNotice_Route(true, true, true) == RsxrNoticeRoute::GameDevice);
    CHECK(RsxrNotice_Route(true, true, false) == RsxrNoticeRoute::DeviceScan);  // unsupported build, no code section
}

TEST(notices_anywhere_limit_replaces_the_menu_limit) {
    RsxrNoticeShow s;
    uint32_t t = 0;

    s.limitMs = kRsxrNoticeAnywhereShowMs;
    CHECK(RsxrNotice_Step(s, Frame(t, true)));
    t += kRsxrNoticeShowMs + kFrameMs;
    CHECK(RsxrNotice_Step(s, Frame(t, true)));  // past the menu limit, still shown
    t += kRsxrNoticeAnywhereShowMs - kRsxrNoticeShowMs;
    CHECK(!RsxrNotice_Step(s, Frame(t, true)));
    CHECK(s.phase == RsxrNoticePhase::Done);
}

TEST(notices_place_top_right_below_the_corner_icons) {
    for (const auto& size : {std::pair<float, float>{1920.0f, 1080.0f}, {1280.0f, 720.0f}, {1024.0f, 768.0f}}) {
        const RsxrNoticePlace p = RsxrNotice_Place(size.first, size.second);

        CHECK(p.pivotX == 1.0f && p.pivotY == 0.0f);
        CHECK(p.x > size.first * 0.9f && p.x < size.first);
        CHECK(p.y > size.second * 0.14f && p.y < size.second * 0.25f);  // below the icons, above the middle
    }
}
