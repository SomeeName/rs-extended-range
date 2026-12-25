#include "features/tones/game.h"
#include "features/tones/state.h"
#include "features/tones/tones.h"
#include "json_fixture.h"
#include "platform/log.h"
#include "test.h"
#include "testutil.h"
#include <array>
#include <vector>

extern "C" uintptr_t g_rsxr_tone_apply, g_rsxr_tone_manager;
extern "C" uintptr_t g_rsxr_tone_context;
extern "C" void Rsxr_Mid_ToneAutoBefore(RsxrMid::Context&);
extern "C" void Rsxr_Mid_ToneAutoAfter(RsxrMid::Context&);
extern "C" void Rsxr_Mid_ToneLoad(RsxrMid::Context&);
extern "C" void Rsxr_Mid_ToneOtherBefore(RsxrMid::Context&);
extern "C" void Rsxr_Mid_ToneOtherAfter(RsxrMid::Context&);
extern "C" void Rsxr_Mid_ToneRefreshAfter(RsxrMid::Context&);

namespace {
uint32_t g_objects[8]{}, g_players[8]{}, g_calls = 0;

void ApplyObject(RsxrMid::Context& c) {
    if (g_calls < 8) {
        g_objects[g_calls] = RsxrMid::Dword(c.esi);
        g_players[g_calls] = RsxrMid::Dword(c.esp + 8);
    }

    ++g_calls;
    c.eax = 1;
}

RsxrMid::CallIn g_applyObject{&ApplyObject, RsxrMid::Mode::Full, 12};

std::vector<std::string> g_logs;

void CaptureLog(const char* text) {
    g_logs.emplace_back(text);
}

struct Logging {
    Logging() {
        g_logs.clear();
        RsxrLog_SetSink(CaptureLog);
    }

    ~Logging() { RsxrLog_SetSink(nullptr); }
};

size_t Lines(const char* text) {
    size_t count = 0;

    for (const auto& line : g_logs) {
        count += line.find(text) != std::string::npos;
    }

    return count;
}

// One loaded song with the tones E and F and a tone event list, played by player 0.
struct ExtendedSession {
    static constexpr rsxrtones::Identity kId{0xBCDEF, 2, 3, 4};

    struct Event {
        float time;
        uint32_t id;
    };

    rsxrtest::Restore<uintptr_t> tones{g_rsxr_tones}, apply{g_rsxr_tone_apply}, managerRef{g_rsxr_tone_manager};
    tonetest::Node attributes, keyE{"echo"}, keyF{"foxtrot"}, base, toneA, toneE, toneF;
    uint32_t manager = 0x1234;
    uint32_t nodes[2] = {tonetest::Addr(&toneE), tonetest::Addr(&toneF)};
    uint32_t collection[6]{};
    std::array<uint32_t, 256> session{};
    std::array<uint32_t, 64> song{};
    std::vector<Event> events{{1.0f, 0}, {2.0f, 4}, {3.0f, 5}};

    ExtendedSession() {
        g_rsxr_tones = 1;
        g_rsxr_tone_apply = g_applyObject.Entry();
        g_rsxr_tone_manager = tonetest::Addr(&manager);
        attributes.members["Tone_E"] = &keyE;
        attributes.members["Tone_F"] = &keyF;
        toneE.members["Key"] = &keyE;
        toneF.members["Key"] = &keyF;
        collection[4] = tonetest::Addr(nodes);
        collection[5] = collection[4] + sizeof nodes;
        session[0x78 / 4] = Song();
        session[0x228 / 4] = tonetest::Addr(&base);
        session[0x22C / 4] = tonetest::Addr(&toneA);
        std::memcpy(session.data() + 0x68 / 4, kId.data(), sizeof kId);
        song[0xDC / 4] = tonetest::Addr(events.data());
        song[0xE0 / 4] = song[0xDC / 4] + static_cast<uint32_t>(events.size() * sizeof(Event));
        rsxrtones::Capture(tonetest::Addr(&attributes), tonetest::Addr(collection), kId);
        RsxrTones_SongLoaded(Song(), true);
        g_calls = 0;
    }

    ~ExtendedSession() {
        rsxrtones::Capture(0, 0, kId);
        RsxrTones_SongLoaded(Song(), false);
        rsxrtones::Handle(tonetest::Addr(session.data()), false, 0, false);  // drops the last playback state
    }

    uint32_t Song() const { return tonetest::Addr(song.data()); }

    // 0x7DF400 (session, force) returned while the song stood at `time`. The object applied last, 0 for none.
    uint32_t Refresh(float time, uint32_t force) {
        uint32_t stack[7]{};
        RsxrMid::Context c{};

        g_calls = 0;
        std::memcpy(session.data() + 0x3B4 / 4, &time, sizeof time);
        c.esp = tonetest::Addr(stack);
        stack[5] = tonetest::Addr(session.data());
        stack[6] = force;
        Rsxr_Mid_ToneRefreshAfter(c);

        return g_calls == 1 ? g_objects[0] : 0;
    }
};
}  // namespace

TEST(tone_names_use_the_manifest_string_accessor) {
    // 0x8899F0 reads virtual +0x60. +0x64 is left out of this fixture on purpose.
    tonetest::Node attributes, key("Cleanalt");
    char text[256]{};

    attributes.members["Tone_E"] = &key;
    CHECK(rsxrtones::Name(tonetest::Addr(&attributes), "Tone_E", text, sizeof text));
    CHECK(std::strcmp(text, "Cleanalt") == 0);
    CHECK(!rsxrtones::Name(tonetest::Addr(&attributes), "Tone_F", text, sizeof text));
}

TEST(tone_load_hook_resolves_attributes_from_the_parent_arrangement) {
    rsxrtest::Restore<uintptr_t> restore(g_rsxr_tones);
    const Logging logging;
    tonetest::Node parent, attributes, echo("echo"), foxtrot("foxtrot");
    const rsxrtones::Identity id{0x6789, 2, 3, 4};
    std::array<uint32_t, 256> frame{}, session{};
    RsxrMid::Context context{};
    const uint32_t song = 0x6789AB, address = tonetest::Addr(session.data());

    g_rsxr_tones = 1;
    parent.members["Attributes"] = &attributes;
    attributes.members["Tone_E"] = &echo;
    attributes.members["Tone_F"] = &foxtrot;
    context.ebp = tonetest::Addr(frame.data()) + 0x3A0;
    frame[0x3AC / 4] = tonetest::Addr(&parent);  // [EBP+0x0C] is the parent, as at 0x56774C
    std::memcpy(frame.data(), id.data(), sizeof id);
    std::memcpy(reinterpret_cast<uint8_t*>(session.data()) + 0x68, id.data(), sizeof id);
    session[0x78 / 4] = song;
    Rsxr_Mid_ToneLoad(context);
    CHECK_EQ(Lines("extra tones=2 slots=E,F captured"), size_t(1));
    RsxrTones_SongLoaded(song, true);
    CHECK(rsxrtones::Handle(address, true, 4, false));
    CHECK(rsxrtones::Handle(address, true, 5, false));
    parent.members.clear();
    Rsxr_Mid_ToneLoad(context);  // missing Attributes must discard the previous capture
    CHECK(!rsxrtones::Handle(address, true, 4, false));
    RsxrTones_SongLoaded(song, false);
}

TEST(tone_load_decisions_and_first_event_are_bounded_even_when_application_fails) {
    rsxrtest::Restore<uintptr_t> restore(g_rsxr_tones);
    const Logging logging;
    tonetest::Node attributes, extra("missing");
    const rsxrtones::Identity id{0x4567, 2, 3, 4};
    std::array<uint32_t, 256> session{};
    const uint32_t song = 0x456789, address = tonetest::Addr(session.data());
    const float time = 8.25f;

    g_rsxr_tones = 1;
    attributes.members["Tone_E"] = &extra;
    std::memcpy(reinterpret_cast<uint8_t*>(session.data()) + 0x68, id.data(), sizeof id);
    std::memcpy(reinterpret_cast<uint8_t*>(session.data()) + 0x3B4, &time, sizeof time);
    session[0x78 / 4] = song;
    rsxrtones::Capture(tonetest::Addr(&attributes), 0, id);
    RsxrTones_SongLoaded(song, true);

    for (int i = 0; i < 4; ++i) {
        CHECK(rsxrtones::Handle(address, true, 4, false));
    }

    CHECK_EQ(Lines("player=0 extra tones 1 (E), active"), size_t(1));
    CHECK_EQ(Lines("first event raw=4 time=8.250"), size_t(1));
    CHECK_EQ(Lines("id=4 key='missing' rejected"), size_t(1));
    CHECK_EQ(Lines("register player=0 slot=5 key='missing' rejected: missing or ambiguous definition"), size_t(1));
    CHECK(rsxrtones::Handle(address, false, 0, false));
    CHECK(rsxrtones::Handle(address, true, 0, false));
    CHECK_EQ(Lines("id=26 key='' rejected"), size_t(1));
    CHECK_EQ(Lines("id=0 key='' rejected"), size_t(1));
    RsxrTones_SongLoaded(song, true);
    CHECK(rsxrtones::Handle(address, true, 5, false));
    CHECK_EQ(Lines("first event raw="), size_t(2));
    CHECK_EQ(Lines("player=0 extra tones 1 (E), active"), size_t(2));
    CHECK_EQ(Lines("register player=0 slot=5 key='missing' rejected: missing or ambiguous definition"), size_t(2));
    RsxrTones_SongLoaded(song, false);
    CHECK(!rsxrtones::Handle(address, true, 4, false));
    CHECK(!rsxrtones::Handle(address, true, 4, false));
    CHECK_EQ(Lines("rejected: SNG load failed"), size_t(1));
    rsxrtones::Capture(0, 0, id);
}

TEST(tone_inactive_sessions_explain_missing_capture_and_extra_tones) {
    rsxrtest::Restore<uintptr_t> restore(g_rsxr_tones);
    const Logging logging;
    tonetest::Node attributes, extra("Cleanalt");
    const rsxrtones::Identity id{0x5678, 2, 3, 4};
    std::array<uint32_t, 256> session{};
    const uint32_t song = 0x56789A, address = tonetest::Addr(session.data());

    g_rsxr_tones = 1;
    std::memcpy(reinterpret_cast<uint8_t*>(session.data()) + 0x68, id.data(), sizeof id);
    session[0x78 / 4] = song;
    RsxrTones_SongLoaded(song, true);
    CHECK(!rsxrtones::Handle(address, false, 0, false));
    CHECK(!rsxrtones::Handle(address, false, 0, false));
    CHECK_EQ(Lines("rejected: manifest not captured"), size_t(1));
    rsxrtones::Capture(tonetest::Addr(&attributes), 0, id);
    CHECK(!rsxrtones::Handle(address, false, 0, false));
    CHECK_EQ(Lines("player=0 no extra tones"), size_t(1));
    attributes.members["Tone_E"] = &extra;
    rsxrtones::Capture(tonetest::Addr(&attributes), 0, id);
    CHECK(rsxrtones::Handle(address, true, 4, false));  // any chart with an extra name is eligible
    CHECK_EQ(Lines("player=0 extra tones 1 (E), active"), size_t(1));
    g_rsxr_tones = 0;
    CHECK(!rsxrtones::Handle(address, true, 4, false));
    CHECK_EQ(Lines("rejected: feature disabled"), size_t(1));
    g_rsxr_tones = 1;
    rsxrtones::Capture(0, 0, id);
    RsxrTones_SongLoaded(song, false);
}

TEST(tone_definition_lookup_rejects_ambiguous_case_insensitive_keys) {
    tonetest::Node first, second, firstKey("crunch"), secondKey("CRUNCH");

    first.members["Key"] = &firstKey;
    second.members["Key"] = &secondKey;

    uint32_t nodes[] = {tonetest::Addr(&first), tonetest::Addr(&second)};
    uint32_t collection[6]{};

    collection[4] = tonetest::Addr(nodes);
    collection[5] = collection[4] + 4;
    CHECK_EQ(rsxrtones::Definition(tonetest::Addr(collection), "CRUNCH"), tonetest::Addr(&first));
    CHECK_EQ(first.refs, uint32_t(1));
    CHECK(rsxrtones::Reference(tonetest::Addr(&first), false));
    collection[5] += 4;
    CHECK_EQ(rsxrtones::Definition(tonetest::Addr(collection), "crunch"), uint32_t(0));
    first.canonical = false;
    CHECK_EQ(rsxrtones::Definition(tonetest::Addr(collection), "crunch"), uint32_t(0));
    CHECK_EQ(first.refs, uint32_t(0));
    CHECK_EQ(second.refs, uint32_t(0));
}

TEST(tone_state_requires_native_sng_and_discards_replaced_manifest_data) {
    rsxrtest::Restore<uintptr_t> restore(g_rsxr_tones);
    tonetest::Node attributes, extra("missing-definition");
    const rsxrtones::Identity id{0x1234, 2, 3, 4};
    std::array<uint32_t, 256> session{};
    const uint32_t song = 0x123456, address = tonetest::Addr(session.data());

    g_rsxr_tones = 1;
    attributes.members["Tone_E"] = &extra;
    std::memcpy(reinterpret_cast<uint8_t*>(session.data()) + 0x68, id.data(), sizeof id);
    session[0x78 / 4] = song;
    rsxrtones::Capture(tonetest::Addr(&attributes), 0, id);
    RsxrTones_SongLoaded(song, false);
    CHECK(!rsxrtones::Handle(address, true, 4, false));
    RsxrTones_SongLoaded(song, true);
    CHECK(rsxrtones::Handle(address, true, 4, false));  // a missing definition is owned and rejected, never a stock ID
    CHECK(rsxrtones::Handle(address, true, 5, false));  // F must not become the stock sentinel
    CHECK(rsxrtones::Handle(address, true, 1000, false));
    RsxrTones_SongLoaded(song, false);
    CHECK(!rsxrtones::Handle(address, true, 4, false));
    RsxrTones_SongLoaded(song, true);
    rsxrtones::Capture(0, 0, id);  // same arrangement identity, now without native extra fields
    CHECK(!rsxrtones::Handle(address, true, 4, false));
    RsxrTones_SongLoaded(song, false);
}

TEST(tone_players_apply_their_own_definitions_and_reload_resets_selection) {
    rsxrtest::Restore<uintptr_t> restore(g_rsxr_tones), restoreApply(g_rsxr_tone_apply),
        restoreManager(g_rsxr_tone_manager);
    tonetest::Node attributes[2], definitions[2], keys[2]{tonetest::Node("first"), tonetest::Node("second")};
    std::array<uint32_t, 256> sessions[2]{};
    const rsxrtones::Identity ids[2]{{0x2345, 2, 3, 4}, {0x3456, 2, 3, 4}};
    uint32_t manager = 0x1234, nodes[2]{}, collections[2][6]{};
    const uint32_t song = 0x234567;

    g_rsxr_tones = 1;
    g_rsxr_tone_apply = g_applyObject.Entry();
    g_rsxr_tone_manager = reinterpret_cast<uintptr_t>(&manager);
    g_calls = 0;
    CHECK(g_rsxr_tone_apply);

    for (uint32_t i = 0; i < 2; ++i) {
        attributes[i].members["Tone_E"] = &keys[i];
        definitions[i].members["Key"] = &keys[i];
        nodes[i] = tonetest::Addr(&definitions[i]);
        collections[i][4] = tonetest::Addr(&nodes[i]);
        collections[i][5] = collections[i][4] + 4;
        sessions[i][2] = i;
        sessions[i][0x78 / 4] = song;
        sessions[i][0x228 / 4] = nodes[i];  // Base for the before-first-event check
        std::memcpy(reinterpret_cast<uint8_t*>(sessions[i].data()) + 0x68, ids[i].data(), sizeof ids[i]);
        rsxrtones::Capture(tonetest::Addr(&attributes[i]), tonetest::Addr(collections[i]), ids[i]);
        CHECK_EQ(definitions[i].refs, uint32_t(1));
    }

    attributes[1].members["Tone_F"] = &keys[1];
    rsxrtones::Capture(tonetest::Addr(&attributes[1]), tonetest::Addr(collections[1]), ids[1]);

    const uint32_t first = tonetest::Addr(sessions[0].data()), second = tonetest::Addr(sessions[1].data());

    RsxrTones_SongLoaded(song, true);
    CHECK(rsxrtones::Handle(first, true, 4, false));
    CHECK(rsxrtones::Handle(second, true, 4, false));
    CHECK(rsxrtones::Handle(first, true, 4, false));
    CHECK_EQ(g_calls, uint32_t(2));
    CHECK_EQ(g_objects[0], nodes[0]);
    CHECK_EQ(g_players[0], uint32_t(0));
    CHECK_EQ(g_objects[1], nodes[1]);
    CHECK_EQ(g_players[1], uint32_t(1));

    uint32_t raw = 5, stack[7]{};
    RsxrMid::Context context{};

    context.esp = tonetest::Addr(stack);
    context.esi = second;
    context.eax = 1;
    stack[6] = tonetest::Addr(&raw);
    Rsxr_Mid_ToneAutoBefore(context);
    Rsxr_Mid_ToneAutoAfter(context);
    CHECK_EQ(g_calls, uint32_t(3));
    CHECK_EQ(g_objects[2], nodes[1]);
    CHECK_EQ(g_players[2], uint32_t(1));
    CHECK_EQ(raw, rsxrtones::kInvalid);  // stock dispatch must never see F as its no-tone sentinel
    CHECK((context.eax & 0xFF) == 1);
    RsxrTones_SongLoaded(song, true);  // native reload at the same song and session addresses
    CHECK(rsxrtones::Handle(first, true, 4, false));
    CHECK_EQ(g_calls, uint32_t(4));
    CHECK(rsxrtones::Handle(first, false, 0, true));
    CHECK_EQ(g_calls, uint32_t(5));
    CHECK(rsxrtones::Handle(first, true, 5, false));  // undeclared F is rejected, not Base
    CHECK_EQ(g_calls, uint32_t(5));

    for (uint32_t i = 0; i < 2; ++i) {
        rsxrtones::Capture(0, 0, ids[i]);
        CHECK(!rsxrtones::Handle(tonetest::Addr(sessions[i].data()), true, 4, false));
        CHECK_EQ(definitions[i].refs, uint32_t(0));
    }

    RsxrTones_SongLoaded(song, false);
}

TEST(toneplan_playback_honours_replacement_and_reset_without_a_new_timeline_id) {
    rsxrtest::Restore<uintptr_t> restore(g_rsxr_tones), restoreApply(g_rsxr_tone_apply),
        restoreManager(g_rsxr_tone_manager), restoreContext(g_rsxr_tone_context);
    const Logging logging;
    tonetest::Context context;
    tonetest::Node attributes, key("echo"), original, edited, replacement;
    const rsxrtones::Identity id{0xABCDE, 2, 3, 4};
    std::array<uint32_t, 256> session{};
    uint32_t manager = 0x1234, node = tonetest::Addr(&original), collection[6]{};
    const uint32_t song = 0xABCDEF, address = tonetest::Addr(session.data());

    g_rsxr_tones = 1;
    g_rsxr_tone_apply = g_applyObject.Entry();
    g_rsxr_tone_manager = tonetest::Addr(&manager);
    g_rsxr_tone_context = context.Global();
    g_calls = 0;
    attributes.members["Tone_E"] = &key;
    original.members["Key"] = &key;
    edited.members["Key"] = &key;
    replacement.members["Key"] = &key;  // same Key, different object, must still reapply
    collection[4] = tonetest::Addr(&node);
    collection[5] = collection[4] + 4;
    session[0x78 / 4] = song;
    session[0x228 / 4] = node;
    session[0x22C / 4] = node;
    std::memcpy(reinterpret_cast<uint8_t*>(session.data()) + 0x68, id.data(), sizeof id);
    rsxrtones::Capture(tonetest::Addr(&attributes), tonetest::Addr(collection), id);
    RsxrTones_SongLoaded(song, true);
    CHECK(rsxrtones::Handle(address, true, 4, false));
    CHECK_EQ(g_objects[0], node);
    context.players[0].members["LAS_ToneCustomData_ToneE"] = &edited;
    CHECK(rsxrtones::Handle(address, true, 4, false));
    CHECK(rsxrtones::Handle(address, true, 4, false));
    CHECK_EQ(g_calls, 2u);
    CHECK_EQ(g_objects[1], tonetest::Addr(&edited));
    CHECK_EQ(edited.refs, 1u);
    CHECK_EQ(Lines("override slot=E key='echo' applied"), size_t(1));
    context.players[0].members["LAS_ToneCustomData_ToneE"] = &replacement;
    CHECK(rsxrtones::Handle(address, true, 4, false));
    CHECK_EQ(g_objects[2], tonetest::Addr(&replacement));
    CHECK_EQ(edited.refs, 0u);
    context.players[0].members.erase("LAS_ToneCustomData_ToneE");
    CHECK(rsxrtones::Handle(address, true, 4, false));
    CHECK_EQ(g_objects[3], node);
    CHECK_EQ(replacement.refs, 0u);
    CHECK_EQ(Lines("override slot=E key='echo' none"), size_t(2));
    context.players[0].members["LAS_ToneCustomData_ToneBase"] = &edited;
    context.players[0].members["LAS_ToneCustomData_ToneA"] = &replacement;
    CHECK(rsxrtones::Handle(address, false, 0, false));
    CHECK_EQ(g_objects[4], tonetest::Addr(&edited));
    CHECK(rsxrtones::Handle(address, true, 0, false));
    CHECK_EQ(g_objects[5], tonetest::Addr(&replacement));
    RsxrTones_SongLoaded(song, false);
    CHECK(!rsxrtones::Handle(address, true, 0, false));
    CHECK_EQ(replacement.refs, 0u);
    CHECK_EQ(g_calls, 6u);
    context.players[0].members["LAS_ToneCustomData_ToneZ"] = &edited;
    RsxrTones_SongLoaded(song, true);
    CHECK(rsxrtones::Handle(address, true, 25, false));  // unused Z cannot borrow a stale context override
    CHECK_EQ(g_calls, 6u);
    CHECK_EQ(edited.refs, 0u);
    rsxrtones::Capture(0, 0, id);
    CHECK(!rsxrtones::Handle(address, true, 0, false));
    CHECK_EQ(original.refs, 0u);
}

TEST(tone_refresh_applies_the_tone_of_the_last_event_before_the_song_time) {
    ExtendedSession s;

    CHECK_EQ(s.Refresh(2.5f, 0), 0u);  // without force the stock call has set the tone
    CHECK_EQ(s.Refresh(0.5f, 1), tonetest::Addr(&s.base));
    CHECK_EQ(s.Refresh(1.5f, 1), tonetest::Addr(&s.toneA));
    CHECK_EQ(s.Refresh(2.0f, 1), tonetest::Addr(&s.toneA));  // an event counts after its time, as in 0x559DB0
    CHECK_EQ(s.Refresh(2.5f, 1), tonetest::Addr(&s.toneE));
    CHECK_EQ(s.Refresh(2.5f, 1), tonetest::Addr(&s.toneE));  // again, because the stock call may have changed it
    CHECK_EQ(s.Refresh(9.0f, 1), tonetest::Addr(&s.toneF));

    s.song[0xE0 / 4] -= 4;  // not a whole number of events
    CHECK_EQ(s.Refresh(9.0f, 1), 0u);
}

TEST(tone_seek_applies_the_tone_again_and_the_timeline_does_not) {
    ExtendedSession s;
    uint32_t raw = 4, stack[7]{};
    RsxrMid::Context c{};

    c.esp = tonetest::Addr(stack);
    c.esi = c.ebx = tonetest::Addr(s.session.data());
    c.eax = 1;
    stack[6] = tonetest::Addr(&raw);

    for (const uint32_t calls : {1u, 2u}) {
        raw = 4;
        Rsxr_Mid_ToneOtherBefore(c);
        Rsxr_Mid_ToneOtherAfter(c);
        CHECK_EQ(g_calls, calls);
        CHECK_EQ(g_objects[calls - 1], tonetest::Addr(&s.toneE));
        CHECK_EQ(raw, rsxrtones::kInvalid);
    }

    raw = 4;
    Rsxr_Mid_ToneAutoBefore(c);
    Rsxr_Mid_ToneAutoAfter(c);
    CHECK_EQ(g_calls, 2u);
    CHECK_EQ(raw, rsxrtones::kInvalid);
}

TEST(tone_rejected_id_names_no_override_slot) {
    ExtendedSession s;
    const Logging logging;

    CHECK(rsxrtones::Handle(tonetest::Addr(s.session.data()), true, 1000, false));
    CHECK_EQ(Lines("id=1000 key='' rejected"), size_t(1));
    CHECK_EQ(Lines("override slot="), size_t(0));
    CHECK(rsxrtones::Handle(tonetest::Addr(s.session.data()), true, 10, false));  // K is a slot without a tone
    CHECK_EQ(Lines("override slot=K key='' none"), size_t(1));
}
