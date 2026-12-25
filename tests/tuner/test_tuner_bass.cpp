// Bass sessions: a real bass, an extended bass and Emulated Bass, where a guitar plays the bass chart.
#include "features/tuner/hooks.h"
#include "features/tuner/state.h"
#include "features/tuner/tuner.h"
#include "json_fixture.h"
#include "model/instrument.h"
#include "platform/build.h"
#include "session_fixture.h"
#include "test.h"
#include "testutil.h"
#include <cstring>
#include <iterator>

namespace {
using rsxrtest::Node;
using rsxrtest::Objects;
using rsxrtest::Put;
using rsxrtest::Session;
using rsxrtest::Switches;

constexpr int kGuitarClass = 1, kBassClass = 2;
bool g_emulated[2];
int g_class[2];

uint8_t __cdecl FakeProfileFlag(uint32_t player, const char* name, uint8_t* value) {
    if (std::strcmp(name, "GuitarSimulated") || player > 1) {
        return 0;
    }

    *value = g_emulated[player] ? 1 : 0;

    return 1;
}

int __cdecl FakeClass(uint32_t player) {
    return player < 2 ? g_class[player] : 0;
}

// Learn & Play passes the player in ECX.
int __fastcall FakeClassLp(uint32_t player) {
    return FakeClass(player);
}

struct Profile {
    rsxrtest::Restore<uintptr_t> flag{rsxrtuner::g_state.profileFlag}, kind{rsxrtuner::g_state.guitarClass};

    Profile() {
        rsxrtuner::g_state.profileFlag = reinterpret_cast<uintptr_t>(&FakeProfileFlag);
        rsxrtuner::g_state.guitarClass = reinterpret_cast<uintptr_t>(&FakeClass);
        Set(false, false, kBassClass, kGuitarClass);
    }

    static void Set(bool emulated1, bool emulated2, int class1, int class2) {
        g_emulated[0] = emulated1;
        g_emulated[1] = emulated2;
        g_class[0] = class1;
        g_class[1] = class2;
    }
};

const int kOffsets[6] = {-1, 0, 0, 1, -2, 2}, kNoExtra[2] = {};

struct Bass : Objects {
    explicit Bass(int strings) {
        info[rsxr::kInfoKind] = rsxr::kKindBass;
        info[0xB] = uint8_t(strings);
    }
};

void CheckOrder(Session& s, const std::vector<int>& want) {
    CHECK_EQ(s.at<uint8_t>(rsxrtu::kTuned), int(want.size()));
    s.at<int>(rsxrtu::kCur) = s.at<uint8_t>(rsxrtu::kOrder);

    for (size_t i = 0; i < want.size(); ++i) {
        CHECK_EQ(s.at<int>(rsxrtu::kCur), want[i]);
        CHECK_EQ(RsxrTu8_AdvanceC(s.b, 1), i + 1 < want.size() ? 1 : 0);
    }
}

void CheckNotes(Session& s, const std::vector<int>& standard) {
    for (size_t i = 0; i < standard.size(); ++i) {
        CHECK_EQ(s.at<int>(rsxrtu::kOpen + 4 * uint32_t(i)), standard[i] + kOffsets[i]);
        CHECK_EQ(s.at<int>(rsxrtu::kOffsets + 4 * uint32_t(i)), kOffsets[i]);
    }
}
}  // namespace

// Emulated Bass on a 5 or 6 string chart asks for the four guitar strings that play it, an octave above the bass.
// The headstock keeps every string with its letter. The switch can change while the tuner is open.
TEST(tuner_emulated_bass_asks_for_the_four_guitar_strings) {
    Switches save;
    Profile profile;

    g_rsxr_native_strings = 1;

    for (int strings : {5, 6}) {
        Session s;
        Bass bass(strings);
        const std::vector<int> all =
            strings == 5 ? std::vector<int>{4, 0, 1, 2, 3} : std::vector<int>{4, 0, 1, 2, 3, 5};

        Put(s.b, rsxrtu::kGuitar, bass.guitar);
        CHECK(RsxrTuner8_Apply(s.b, kOffsets, 6, kNoExtra, strings));
        CHECK_EQ(s.at<uint8_t>(rsxrtu::kCount), strings);
        CheckOrder(s, all);
        CheckNotes(s, {28, 33, 38, 43, 23, 48});
        CHECK_EQ(rsxrtuner::LowestOpen(s.b), 21);

        Profile::Set(true, false, kBassClass, kGuitarClass);
        CHECK(RsxrTuner8_Apply(s.b, kOffsets, 6, kNoExtra, strings));
        CHECK_EQ(s.at<uint8_t>(rsxrtu::kCount), strings);
        CheckOrder(s, {0, 1, 2, 3});
        CheckNotes(s, {40, 45, 50, 55, 23, 48});
        CHECK_EQ(rsxrtuner::LowestOpen(s.b), 39);

        s.at<uint32_t>(rsxrtu::kPlayer) = 1;  // the other player has a real bass
        CHECK(RsxrTuner8_Apply(s.b, kOffsets, 6, kNoExtra, strings));
        CheckOrder(s, all);
        Profile::Set(false, false, kBassClass, kGuitarClass);
    }
}

// A guitar chart ignores the switch, which stays on in the profile.
TEST(tuner_emulated_bass_switch_leaves_guitar_charts_alone) {
    Switches save;
    Profile profile;
    Session s;
    const int extra[2] = {-1, -2};

    Profile::Set(true, true, kGuitarClass, kGuitarClass);
    CHECK(RsxrTuner8_Apply(s.b, kOffsets, 8, extra));
    CheckOrder(s, {7, 6, 0, 1, 2, 3, 4, 5});
    CheckNotes(s, {40, 45, 50, 55, 59, 64});
    CHECK_EQ(s.at<int>(rsxrtu::kOpen + 4 * 7), 28);
}

// A stock bass song on a session that is already native: four strings from the E, with bass or guitar notes.
TEST(tuner_stock_bass_target_on_a_native_session_starts_on_the_e) {
    Switches save;
    Profile profile;
    Session s;
    Bass bass(4);

    CHECK(RsxrTuner8_Apply(s.b, kOffsets, 7, kNoExtra));
    Put(s.b, rsxrtu::kGuitar, bass.guitar);
    CHECK(RsxrTuner8_Apply(s.b, kOffsets, 6, kNoExtra));
    CHECK_EQ(s.at<uint8_t>(rsxrtu::kCount), 4);
    CheckOrder(s, {0, 1, 2, 3});
    CheckNotes(s, {28, 33, 38, 43});

    Profile::Set(true, false, kBassClass, kGuitarClass);
    CHECK(RsxrTuner8_Apply(s.b, kOffsets, 6, kNoExtra));
    CheckOrder(s, {0, 1, 2, 3});
    CheckNotes(s, {40, 45, 50, 55});
}

// A stock session with a 4 string bass stays with the game's code, with and without Emulated Bass.
TEST(tuner_stock_bass_session_stays_stock) {
    Switches save;
    Profile profile;
    Bass bass(4);

    for (bool emulated : {false, true}) {
        Session s;

        Profile::Set(emulated, false, kBassClass, kGuitarClass);
        Put(s.b, rsxrtu::kGuitar, bass.guitar);
        CHECK(!RsxrTuner8_Apply(s.b, kOffsets, 6, kNoExtra));
        CHECK(!RsxrTuner8_IsNative(s.b));
    }
}

TEST(tuner_bass_built_with_another_count_keeps_its_strings) {
    Switches save;
    Profile profile;

    g_rsxr_native_strings = 1;

    for (int built : {5, 6}) {
        for (int chart : {0, 5, 6}) {
            Session s;
            Bass bass(built);

            Put(s.b, rsxrtu::kGuitar, bass.guitar);
            CHECK(RsxrTuner8_Apply(s.b, kOffsets, 6, kNoExtra, chart));
            CHECK_EQ(s.at<uint8_t>(rsxrtu::kCount), built);
            CHECK_EQ(s.at<uint8_t>(rsxrtu::kOrder), 4);
        }
    }
}

// The game's labels of strings 4 and 5 are a guitar's, so a bass gets the names of its own strings.
TEST(tuner_labels_name_the_low_b_and_high_c_of_a_bass) {
    Switches save;
    rsxrtest::Restore restore_stock(rsxrtuner::g_state.stockLabels[0]);
    rsxrtest::Restore restore_stock5(rsxrtuner::g_state.stockLabels[1]);
    Session bass, guitar;
    const auto label = [](int s) {
        return reinterpret_cast<const char*>(g_rsxr_tu8_labels[s]);
    };
    const int standard[6] = {};

    rsxrtuner::g_state.stockLabels[0] = reinterpret_cast<uintptr_t>("B");
    rsxrtuner::g_state.stockLabels[1] = reinterpret_cast<uintptr_t>("E7");
    CHECK(RsxrTuner8_Apply(bass.b, standard, 6, kNoExtra, 6));
    CHECK_EQ(std::string(label(4)), std::string("B"));
    CHECK_EQ(std::string(label(5)), std::string("C"));
    CHECK(RsxrTuner8_Apply(guitar.b, standard, 7, kNoExtra));
    CHECK_EQ(std::string(label(4)), std::string("B"));
    CHECK_EQ(std::string(label(5)), std::string("E7"));
    CHECK_EQ(std::string(label(6)), std::string("B"));
    rsxrtuner::SetLabels(bass.b);
    CHECK_EQ(std::string(label(5)), std::string("C"));
}

// The tuner message passes the session's own offsets (+0x50), which TK never read.
TEST(tuner_name_lookup_knows_the_offsets_of_a_native_session) {
    Switches save;
    rsxrtest::Restore restore_keys(rsxrtuner::g_state.keys);
    rsxrtest::Restore restore_names(g_rsxr_tn_on);
    const int extra[2] = {-3, 4};
    int out[6] = {};
    uint32_t post = 0;
    rsxrtuner::Key k{};

    rsxrtuner::g_state.keys.Clear();
    g_rsxr_tn_on = 1;

    for (int strings : {5, 6, 7, 8}) {
        const bool bass = strings <= 6;
        Session s;
        const int* offs = &s.at<int>(rsxrtu::kStockOff);

        CHECK(!RsxrTuner_KeyFor(offs, &k));  // a stock session has no extra strings
        std::memcpy(&s.at<int>(rsxrtu::kStockOff), kOffsets, sizeof kOffsets);
        CHECK(RsxrTuner8_Apply(s.b, kOffsets, bass ? 6 : strings, extra, bass ? strings : 0));
        CHECK(RsxrTuner_KeyFor(offs, &k));
        CHECK_EQ(k.bass, bass ? strings : 0);
        CHECK_EQ(k.found, !bass);
        CHECK_EQ(k.found7, strings == 8);
        CHECK_EQ(k.t6, bass ? 0 : -3);
        CHECK_EQ(k.t7, strings == 8 ? 4 : 0);
        CHECK(!RsxrTuner_KeyFor(offs + 1, &k));
        CHECK_EQ(Rsxr_TnArrayPre(out, offs, &post), 0u);  // no known name, so the count is added to the game's
        CHECK_EQ(post, uint32_t(strings));
    }

    Session six;  // native with a six-string target

    CHECK(RsxrTuner8_Apply(six.b, kOffsets, 7, kNoExtra));
    CHECK(RsxrTuner8_Apply(six.b, kOffsets, 6, kNoExtra));
    CHECK_EQ(Rsxr_TnArrayPre(out, &six.at<int>(rsxrtu::kStockOff), &post), 0u);
    CHECK_EQ(post, 0u);
}

// TE1 and TE2 count the low B and high C only for a player who tunes them.
TEST(tuner_needed_ignores_the_extra_bass_strings_in_emulated_bass) {
    rsxrtest::Restore restoreResume1(g_rsxr_resume_TE1), restoreTarget1(g_rsxr_target_TE1);
    rsxrtest::Restore restoreResume2(g_rsxr_resume_TE2), restoreTarget2(g_rsxr_target_TE2);
    Profile profile;
    constexpr uint32_t kSame = 0x1000, kDiffers = 0x2000;
    Node low(-2.0), bass5, bass7, stock;
    uint32_t frame[16] = {};

    g_rsxr_resume_TE1 = g_rsxr_resume_TE2 = kSame;
    g_rsxr_target_TE1 = g_rsxr_target_TE2 = kDiffers;
    bass5.members.emplace_back("RsxrString4", &low);
    bass7.members.emplace_back("RsxrString4", &low);
    bass7.members.emplace_back("RsxrString6", &low);

    const auto menu = [&](Node& target, uint32_t string = 5, bool equal = true) {  // TE1
        RsxrMid::Context c{};

        c.ebp = uint32_t(uintptr_t(frame + 12));
        frame[12 - 8] = string;
        c.eax = equal ? frame[12 - 10] : frame[12 - 10] + 1;
        c.ebx = uint32_t(uintptr_t(&target));
        c.edi = uint32_t(uintptr_t(&stock));
        Rsxr_Mid_TE1(c);

        return c.jump;
    };
    const auto song = [&](Node& target) {  // TE2
        RsxrMid::Context c{};

        c.ebp = uint32_t(uintptr_t(frame + 12));
        frame[12 - 8] = 5;
        frame[12 + 3] = uint32_t(uintptr_t(&target));
        c.ebx = uint32_t(uintptr_t(&stock));
        Rsxr_Mid_TE2(c);

        return c.jump;
    };

    CHECK_EQ(menu(bass5), kDiffers);
    CHECK_EQ(song(bass5), kDiffers);
    CHECK_EQ(menu(stock), kSame);
    CHECK_EQ(song(stock), kSame);
    CHECK_EQ(menu(bass5, 4, true), kSame);  // the keys are compared once, after the last string
    CHECK_EQ(menu(bass5, 4, false), kDiffers);

    Profile::Set(true, false, kBassClass, kGuitarClass);
    CHECK_EQ(menu(bass5), kSame);
    CHECK_EQ(song(bass5), kSame);
    CHECK_EQ(menu(bass5, 4, false), kSame);  // the low B in the game's own offsets
    CHECK_EQ(menu(bass5, 5, false), kSame);
    CHECK_EQ(menu(bass5, 3, false), kDiffers);
    CHECK_EQ(menu(stock, 4, false), kDiffers);  // a stock chart is compared as before
    CHECK_EQ(menu(bass7), kDiffers);            // the guitar strings still count
    CHECK_EQ(song(bass7), kDiffers);

    Profile::Set(true, false, kBassClass, kBassClass);  // the second player has a real bass
    CHECK_EQ(menu(bass5), kDiffers);
    CHECK_EQ(song(bass5), kSame);

    Profile::Set(true, true, kBassClass, kBassClass);
    CHECK_EQ(menu(bass5), kSame);

    Profile::Set(true, true, kGuitarClass, kGuitarClass);  // nobody on the bass path yet
    CHECK_EQ(menu(bass5), kDiffers);
}

// Without the game functions nobody counts as emulated.
TEST(tuner_emulated_bass_is_off_without_the_game_functions) {
    Profile profile;

    Profile::Set(true, true, kBassClass, kBassClass);
    CHECK(rsxrtuner::EmulatesBass(0));
    CHECK(rsxrtuner::AllBassesEmulated());
    rsxrtuner::g_state.guitarClass = 0;
    CHECK(!rsxrtuner::AllBassesEmulated());
    rsxrtuner::g_state.profileFlag = 0;
    CHECK(!rsxrtuner::EmulatesBass(0));
}

// The settings are read before the game build is known. The addresses must still be those of the running build.
TEST(tuner_emulated_bass_works_when_the_build_is_known_after_the_settings) {
    Profile profile;

    RsxrTuner_Configure();

    const RsxrAddrPair map[] = {
        {0x594190, uint32_t(reinterpret_cast<uintptr_t>(&FakeClassLp))},
        {0x861F50, uint32_t(reinterpret_cast<uintptr_t>(&FakeProfileFlag))},
    };

    RsxrBuild_Set(RsxrBuild::LearnAndPlay, kRsxrPreferredBase, map, int(std::size(map)));
    Profile::Set(true, false, kBassClass, kGuitarClass);
    CHECK(rsxrtuner::EmulatesBass(0));
    CHECK(rsxrtuner::AllBassesEmulated());
    Profile::Set(false, false, kBassClass, kGuitarClass);
    CHECK(!rsxrtuner::EmulatesBass(0));
    CHECK(!rsxrtuner::AllBassesEmulated());

    RsxrBuild_Set(RsxrBuild::LearnAndPlay, kRsxrPreferredBase, nullptr, 0);  // no such functions in the map
    Profile::Set(true, true, kBassClass, kBassClass);
    CHECK(!rsxrtuner::EmulatesBass(0));
    CHECK(!rsxrtuner::AllBassesEmulated());
    RsxrBuild_Set(RsxrBuild::Unknown, 0, nullptr, 0);
}
