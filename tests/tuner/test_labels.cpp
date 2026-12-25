// The string count in the arrangement labels (issue #692), with fake JSON objects and game functions.
#include "features/native/native.h"
#include "features/tuner/hooks.h"
#include "features/tuner/tuner.h"
#include "features/tuner/tuningname.h"
#include "hook_rules.h"
#include "json_fixture.h"
#include "model/gates.h"
#include "model/groups.h"
#include "platform/midhook.h"
#include "test.h"
#include "testutil.h"
#include <cstring>
#include <string>
#include <vector>

namespace {
using rsxrtest::g_assign;
using rsxrtest::GameString;
using rsxrtest::Node;
using rsxrtest::Song;
using rsxrtest::TextNode;

// 0x56C300 with our TU and TUT hooks: here the id is the song itself.
void* __fastcall FakeTuningName(Song* song, void* out) {
    const uint32_t handle = Rsxr_TnUuidPre(out);

    Rsxr_TnUuidTuning(&song->tuning, &song->attributes);
    Rsxr_TnUuidPost(handle);

    return out;
}

struct GameFunctions {
    rsxrtest::Restore<uintptr_t> on{g_rsxr_tn_on}, assign{g_rsxr_fn_strasg}, name{g_rsxr_fn_tnuuid};

    GameFunctions() {
        g_rsxr_tn_on = 1;
        g_rsxr_fn_strasg = g_assign.Entry();
        g_rsxr_fn_tnuuid = reinterpret_cast<uintptr_t>(&FakeTuningName);
    }
};

std::string FromAttributes(const char* stock, Song& song) {
    GameString label(stock);

    Rsxr_TnLabelAttributes(&label, &song.attributes);

    return label.Read();
}

std::string FromId(const char* stock, Song& song) {
    GameString label(stock);

    Rsxr_TnLabelUuid(&label, &song);

    return label.Read();
}

// One arrangement of a header file (HSAN).
std::string Entry(const char* song, const char* name, const char* rest) {
    return std::string("\"") + song + name + "\": {\"Attributes\": {\"SongKey\": \"" + song +
           "\", \"ArrangementName\": \"" + name + "\"" + rest + "}}";
}

const char kStockTuning[] = ", \"Tuning\": {\"string0\": 0, \"string1\": 0, \"string2\": 0, \"string3\": 0, "
                            "\"string4\": 0, \"string5\": 0}";
const char kNativeBass5[] = ", \"ExtendedRange\": {\"Version\": 1}, \"Tuning\": {\"string0\": 0, \"string1\": 0, "
                            "\"string2\": 0, \"string3\": 0, \"string4\": 0}";

// The game parses a header file with these entries.
void Parse(const std::vector<std::string>& entries) {
    std::string text = "{\"Entries\": {";

    for (const std::string& e : entries) {
        text += (&e == entries.data() ? "" : ", ") + e;
    }

    text += "}, \"InsertRoot\": \"Static.Songs.Headers\"}";

    const char* cursor = text.c_str();

    RsxrNative_OnJson(&cursor);
}
}  // namespace

TEST(label_with_count_appends_the_string_count) {
    CHECK(rsxrtn::LabelWithCount("Bass", 5, rsxrtn::CountStyle::Full) == "Bass (5 str)");
    CHECK(rsxrtn::LabelWithCount("Bass", 5, rsxrtn::CountStyle::Short) == "Bass (5)");
    CHECK(rsxrtn::LabelWithCount("Alternate Lead", 8, rsxrtn::CountStyle::Full) == "Alternate Lead (8 str)");
    CHECK(rsxrtn::LabelWithCount("Bass", 0, rsxrtn::CountStyle::Full) == "Bass");
    CHECK(rsxrtn::LabelWithCount("", 7, rsxrtn::CountStyle::Full).empty());
}

TEST(labels_of_extended_arrangements_show_the_count_of_the_chart) {
    const GameFunctions game;
    Song bass5({"RsxrString4"}), bass6({"RsxrString4", "RsxrString5"});
    Song guitar7({"RsxrString6"}), guitar8({"RsxrString6", "RsxrString7"});

    CHECK(FromAttributes("Bonus Bass", bass5) == "Bonus Bass (5 str)");
    CHECK(FromAttributes("Bass", bass6) == "Bass (6 str)");
    CHECK(FromAttributes("Rhythm", guitar7) == "Rhythm (7 str)");
    CHECK(FromAttributes("Lead", guitar8) == "Lead (8 str)");
    CHECK(FromId("Bass", bass5) == "Bass (5)");
    CHECK(FromId("Lead", guitar8) == "Lead (8)");
}

TEST(labels_of_stock_arrangements_and_failed_reads_stay_stock) {
    const GameFunctions game;
    Song stock({}), guitar8({"RsxrString6", "RsxrString7"});

    CHECK(FromAttributes("Lead", stock) == "Lead");
    CHECK(FromId("Lead", guitar8) == "Lead (8)");
    CHECK(FromId("Lead", stock) == "Lead");  // not the count of the lookup before it

    GameString label("Lead");
    Node empty;
    void* const bad = reinterpret_cast<void*>(uintptr_t(0x10));

    for (void* attributes : {static_cast<void*>(nullptr), static_cast<void*>(&empty), bad}) {
        Rsxr_TnLabelAttributes(&label, attributes);
    }

    Rsxr_TnLabelUuid(&label, nullptr);
    CHECK(label.Read() == "Lead");
    Rsxr_TnLabelAttributes(nullptr, &guitar8.attributes);
    Rsxr_TnLabelAttributes(bad, &guitar8.attributes);

    g_rsxr_fn_strasg = 0;
    CHECK(FromAttributes("Lead", guitar8) == "Lead");
    g_rsxr_fn_tnuuid = 0;
    CHECK(FromId("Lead", guitar8) == "Lead");
}

TEST(labels_of_stock_arrangements_show_the_count_next_to_an_extended_one) {
    const GameFunctions game;
    Song lead({}, "MixedA", "Lead"), rhythm({}, "MixedA", "Rhythm"), combo({}, "MixedA", "Combo");
    Song bass({}, "MixedA", "Bass"), bass5({"RsxrString4"}, "MixedA", "Bass");

    CHECK(FromAttributes("Lead", lead) == "Lead");  // no header file read yet
    Parse({Entry("MixedA", "Lead", kStockTuning), Entry("MixedA", "Bass", kNativeBass5)});

    CHECK(FromAttributes("Lead", lead) == "Lead (6 str)");
    CHECK(FromAttributes("Bonus Rhythm", rhythm) == "Bonus Rhythm (6 str)");
    CHECK(FromAttributes("Alternate Lead", combo) == "Alternate Lead (6 str)");
    CHECK(FromAttributes("Bass", bass) == "Bass (4 str)");
    CHECK(FromAttributes("Alternate Bass", bass5) == "Alternate Bass (5 str)");
    CHECK(FromId("Lead", lead) == "Lead (6)");
    CHECK(FromId("Bass", bass) == "Bass (4)");
    CHECK(FromId("Bass", bass5) == "Bass (5)");
}

TEST(labels_of_songs_without_an_extended_arrangement_stay_stock) {
    const GameFunctions game;
    Song lead({}, "StockA", "Lead"), bass({}, "StockA", "Bass");

    Parse({Entry("StockA", "Lead", kStockTuning), Entry("StockA", "Bass", kStockTuning)});
    CHECK(FromAttributes("Lead", lead) == "Lead");
    CHECK(FromAttributes("Bass", bass) == "Bass");
    CHECK(FromId("Bass", bass) == "Bass");

    // Two songs in one header file, only the first has an extended arrangement.
    Song mixed({}, "TwoA", "Lead"), other({}, "TwoB", "Lead");

    Parse({Entry("TwoA", "Lead", kStockTuning), Entry("TwoA", "Bass", kNativeBass5),
           Entry("TwoB", "Lead", kStockTuning)});
    CHECK(FromAttributes("Lead", mixed) == "Lead (6 str)");
    CHECK(FromAttributes("Lead", other) == "Lead");
    CHECK(FromId("Lead", other) == "Lead");
}

TEST(labels_of_vocals_and_unreadable_arrangements_stay_stock_in_a_mixed_song) {
    const GameFunctions game;

    Parse({Entry("MixedB", "Vocals", ""), Entry("MixedB", "Bass", kNativeBass5)});

    for (const char* name : {"Vocals", "JVocals", "ShowLights", ""}) {
        Song song({}, "MixedB", name);

        CHECK(FromAttributes("Lead", song) == "Lead");
        CHECK(FromId("Lead", song) == "Lead");
    }

    for (size_t missing = 0; missing < 3; ++missing) {  // Tuning, SongKey, ArrangementName
        Song song({}, "MixedB", "Lead");

        song.attributes.members.erase(song.attributes.members.begin() + missing);
        CHECK(FromAttributes("Lead", song) == "Lead");
    }

    Song song({}, "MixedB", "Lead");

    song.tuning.members.pop_back();
    CHECK(FromAttributes("Lead", song) == "Lead");
}

TEST(arrangement_label_rows_form_one_optional_group) {
    rsxrtest::Restore<uintptr_t> restore(g_rsxr_tn_labels);

    Rsxr_ResetFeatureFailures();

    for (const auto* id : {"X_TNUUID", "LBREC", "LBSA", "LBNSP"}) {
        const auto* h = Rsxr_FindHook(id);

        CHECK(h);
        if (!h) {
            continue;
        }

        CHECK(Rsxr_FeatureOf(*h) == RsxrFeature::ArrangementLabels);
        CHECK(h->gates & kRsxrGateArrangementLabels);
        g_rsxr_tn_labels = 1;
        CHECK(Rsxr_ShouldPatch(*h, false, false, true, true) == !h->ref);
        g_rsxr_tn_labels = 0;
        CHECK(!Rsxr_ShouldPatch(*h, false, false, true, true));
    }

    CHECK(!Rsxr_IsSevenUnit(RsxrFeature::ArrangementLabels));
}
