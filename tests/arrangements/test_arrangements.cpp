#include "features/arrangements/arrangements.h"
#include "features/arrangements/coop_state.h"
#include "test.h"
#include <cstring>
#include <string>

TEST(arrangements_alt_slots_stop_at_the_four_authored_buttons) {
    CHECK(rsxrarr::AltSlotFits(0));
    CHECK(rsxrarr::AltSlotFits(3));
    CHECK(!rsxrarr::AltSlotFits(4));
    CHECK(!rsxrarr::AltSlotFits(7));
}

TEST(arrangements_window_at_offset_0_is_the_stock_first_four) {
    // 8 records with 2 selected show alternates 0 1 3 4 and hide 5 6 7.
    CHECK(rsxrarr::AltInWindow(0, 2, 0));
    CHECK(rsxrarr::AltInWindow(1, 2, 0));
    CHECK(!rsxrarr::AltInWindow(2, 2, 0));
    CHECK(rsxrarr::AltInWindow(3, 2, 0));
    CHECK(rsxrarr::AltInWindow(4, 2, 0));
    CHECK(!rsxrarr::AltInWindow(5, 2, 0));
}

TEST(arrangements_window_scrolls_by_alternate_rank) {
    // With 2 selected and offset 3, ranks 3-6 are records 4 5 6 7.
    CHECK(!rsxrarr::AltInWindow(3, 2, 3));
    CHECK(rsxrarr::AltInWindow(4, 2, 3));
    CHECK(rsxrarr::AltInWindow(7, 2, 3));
    CHECK(!rsxrarr::AltInWindow(0, 2, 3));
}

TEST(arrangements_scroll_stays_inside_the_alternates) {
    // 7 alternates allow offsets 0-3.
    CHECK_EQ(rsxrarr::Scroll(0, 7, true, false), 1u);
    CHECK_EQ(rsxrarr::Scroll(3, 7, true, false), 3u);
    CHECK_EQ(rsxrarr::Scroll(2, 7, false, true), 1u);
    CHECK_EQ(rsxrarr::Scroll(0, 7, false, true), 0u);
    CHECK_EQ(rsxrarr::Scroll(0, 4, true, false), 0u);  // four alternates fit
    CHECK_EQ(rsxrarr::Scroll(1, 7, false, false), 1u);
}

TEST(arrangements_next_page_starts_at_the_top) {
    rsxrarr::AltWindow window;

    window.alternates = 7;
    window.offset = 3;
    window.BeginBuild(true);  // a scroll keeps the position
    CHECK_EQ(window.offset, 3u);
    CHECK_EQ(window.alternates, 7u);

    window.BeginBuild(false);  // the game opens a song with 4 arrangements, 0 is selected
    CHECK_EQ(window.offset, 0u);
    CHECK_EQ(window.alternates, 0u);

    for (uint32_t index = 1; index < 4; ++index) {
        CHECK(rsxrarr::AltInWindow(index, 0, window.offset));
    }
}

TEST(arrangements_label_tags_count_the_hidden_alternates) {
    char t[16];

    rsxrarr::LabelTag(4, 0, 7, t, sizeof t);
    CHECK(std::strcmp(t, " (+3)") == 0);
    rsxrarr::LabelTag(1, 0, 7, t, sizeof t);
    CHECK(t[0] == 0);
    rsxrarr::LabelTag(1, 2, 7, t, sizeof t);
    CHECK(std::strcmp(t, " (-2)") == 0);
    rsxrarr::LabelTag(4, 3, 7, t, sizeof t);
    CHECK(t[0] == 0);
    rsxrarr::LabelTag(2, 1, 7, t, sizeof t);
    CHECK(t[0] == 0);
    rsxrarr::LabelTag(4, 0, 4, t, sizeof t);  // everything fits
    CHECK(t[0] == 0);
    rsxrarr::LabelTag(0, 1, 7, t, sizeof t);  // outside a shown record
    CHECK(t[0] == 0);
}

// RSMods 2.0's "More than five arrangements" movie reads the edge markers, so these strings are an interface.
// Leading space, parentheses, sign and decimal count, nothing else.
TEST(arrangements_edge_marker_format_is_pinned_for_rsmods) {
    char t[16];

    CHECK(std::strcmp(rsxrarr::kMarkerFormat, " (%c%u)") == 0);
    CHECK(rsxrarr::kMarkerAbove == '-');
    CHECK(rsxrarr::kMarkerBelow == '+');
    CHECK(std::strcmp(rsxrarr::kRedrawPad, " ") == 0);

    rsxrarr::EdgeMarker(rsxrarr::kMarkerAbove, 2, t, sizeof t);
    CHECK(std::strcmp(t, " (-2)") == 0);
    rsxrarr::EdgeMarker(rsxrarr::kMarkerBelow, 12, t, sizeof t);
    CHECK(std::strcmp(t, " (+12)") == 0);
}

namespace {
// A port of RSMods 2.0's RsmArrReadLabel (las_songoptions.gfx, commit 02c7a74a). It skips trailing spaces, a final
// ')', the last " (" after a non-empty name, a sign and a number, and returns the marker value (0 = none) and name.
int RsmodsReadLabel(const std::string& text, std::string& name) {
    size_t end = text.size();

    while (end > 0 && text[end - 1] == ' ') {
        --end;
    }

    name = text.substr(0, end);
    if (end == 0 || text[end - 1] != ')') {
        return 0;
    }

    const size_t at = text.rfind(" (", end);

    if (at == std::string::npos || at == 0 || (text[at + 2] != '+' && text[at + 2] != '-')) {
        return 0;
    }

    const std::string number = text.substr(at + 3, end - 1 - (at + 3));

    if (number.empty() || number.find_first_not_of("0123456789") != std::string::npos) {
        return 0;
    }

    name = text.substr(0, at);

    return (text[at + 2] == '-' ? -1 : 1) * std::stoi(number);
}

std::string Labelled(const char* name, uint32_t slot, uint32_t offset, uint32_t alternates, bool rebuild) {
    char tag[16];

    rsxrarr::LabelTag(slot, offset, alternates, tag, sizeof tag);

    std::string text = std::string(name) + tag;

    return rebuild ? text + rsxrarr::kRedrawPad : text;
}
}  // namespace

TEST(arrangements_edge_markers_parse_as_rsmods_reads_them) {
    std::string name;

    // 10 alternates at offset 3 have three above and three below. Page entry and a rebuild read the same.
    for (bool rebuild : {false, true}) {
        CHECK_EQ(RsmodsReadLabel(Labelled("Alt. Lead", 1, 3, 10, rebuild), name), -3);
        CHECK(name == "Alt. Lead");
        CHECK_EQ(RsmodsReadLabel(Labelled("Bass (Pick)", 4, 3, 10, rebuild), name), 3);
        CHECK(name == "Bass (Pick)");
        CHECK_EQ(RsmodsReadLabel(Labelled("Rhythm", 2, 3, 10, rebuild), name), 0);
        CHECK(name == "Rhythm");
    }
}

TEST(arrangements_coop_short_lists_are_not_windowed) {
    CHECK_EQ(rsxrarr::CoopWindowFor(3, rsxrarr::kCoopRows, 7), 0u);
    CHECK(rsxrarr::CoopInWindow(7, rsxrarr::kCoopRows, 0));
    CHECK(rsxrarr::CoopInWindow(7, rsxrarr::kCoopRows, 5));
}

TEST(arrangements_coop_window_shows_the_selected_record) {
    // 12 records, 8 rows.
    CHECK_EQ(rsxrarr::CoopWindowFor(0, 12, 3), 0u);
    CHECK_EQ(rsxrarr::CoopWindowFor(0, 12, 11), 4u);
    CHECK_EQ(rsxrarr::CoopWindowFor(4, 12, 1), 1u);
    CHECK_EQ(rsxrarr::CoopWindowFor(9, 12, 5), 4u);   // kept inside the records, then the selection still fits
    CHECK_EQ(rsxrarr::CoopWindowFor(2, 12, 99), 2u);  // no valid selection keeps the offset
}

TEST(arrangements_coop_window_and_step) {
    CHECK(!rsxrarr::CoopInWindow(1, 12, 2));
    CHECK(rsxrarr::CoopInWindow(2, 12, 2));
    CHECK(rsxrarr::CoopInWindow(9, 12, 2));
    CHECK(!rsxrarr::CoopInWindow(10, 12, 2));
    CHECK_EQ(rsxrarr::CoopStep(7, 12, 1), 8u);
    CHECK_EQ(rsxrarr::CoopWindowFor(0, 12, 8), 1u);  // Down below the window scrolls one record
    CHECK_EQ(rsxrarr::CoopStep(11, 12, 1), 11u);
    CHECK_EQ(rsxrarr::CoopStep(0, 12, -1), 0u);
    CHECK_EQ(rsxrarr::CoopStep(4, 12, -1), 3u);
    CHECK_EQ(rsxrarr::CoopWindowFor(4, 12, 3), 3u);
    CHECK_EQ(rsxrarr::CoopStep(2, 12, -5), 0u);
}

TEST(arrangements_coop_focus_index) {
    CHECK_EQ(rsxrarr::CoopFocusIndex("arrangement0"), 0);
    CHECK_EQ(rsxrarr::CoopFocusIndex("Buttons.arrangement11.States"), 11);
    CHECK_EQ(rsxrarr::CoopFocusIndex("Buttons.arrangement.States"), -1);
    CHECK_EQ(rsxrarr::CoopFocusIndex("playSong"), -1);
}

TEST(arrangements_coop_eviction_reuses_both_spare_focus_lists) {
    uint32_t lists[2][12] = {};
    rsxrarr::PageState st;

    st.page = 1;
    st.offset = 4;

    for (uint32_t i = 0; i < 2; ++i) {
        st.spareFocus[3 * i] = uint32_t(uintptr_t(lists[i]));
        st.spareFocus[3 * i + 1] = uint32_t(uintptr_t(lists[i] + 6));
        st.spareFocus[3 * i + 2] = uint32_t(uintptr_t(lists[i] + 12));
    }

    st.Reset(2);
    CHECK_EQ(st.page, 2u);
    CHECK_EQ(st.offset, 0u);
    uint32_t page[0x240 / 4] = {};

    rsxrmenu::SwapFocusLists(uint32_t(uintptr_t(page)), st.spareFocus);

    for (uint32_t i = 0; i < 2; ++i) {
        CHECK_EQ(page[rsxrmenu::kFocusLists / 4 + 3 * i], uint32_t(uintptr_t(lists[i])));
        CHECK_EQ(page[rsxrmenu::kFocusLists / 4 + 3 * i + 1], uint32_t(uintptr_t(lists[i] + 6)));
        CHECK_EQ(page[rsxrmenu::kFocusLists / 4 + 3 * i + 2], uint32_t(uintptr_t(lists[i] + 12)));
    }

    rsxrmenu::SwapFocusLists(uint32_t(uintptr_t(page)), st.spareFocus);
    st.Reset(3);
    CHECK_EQ(st.spareFocus[0], uint32_t(uintptr_t(lists[0])));
    CHECK_EQ(st.spareFocus[3], uint32_t(uintptr_t(lists[1])));
}

TEST(arrangements_coop_reopened_page_keeps_the_other_players_window) {
    rsxrarr::PageStates pages;
    rsxrarr::PageState* a = pages.Claim(1);
    rsxrarr::PageState* b = pages.Claim(2);

    CHECK(a && b && a != b);
    a->offset = 3;
    b->spareFocus[0] = 123;
    pages.Retire(2);
    CHECK(!pages.Find(2));
    rsxrarr::PageState* c = pages.Claim(3);

    CHECK(c == b);
    CHECK(pages.Find(1) == a);
    CHECK_EQ(a->offset, 3u);
    CHECK_EQ(c->offset, 0u);
    CHECK_EQ(c->spareFocus[0], 123u);
    CHECK(!pages.Claim(4));  // never evict either live player
    CHECK(pages.Claim(1) == a);
    pages.Retire(99);  // closing an untracked page changes neither player
    CHECK(pages.Find(1) == a);
    CHECK(pages.Find(3) == c);
}
