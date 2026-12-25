// The arrangement list hooks on fake pages. The game functions they call are replaced through the build's address map,
// and a fake builder runs the hooks in the order the game's builder does.
#include "features/arrangements/arrangements.h"
#include "features/arrangements/menu.h"
#include "model/uistate.h"
#include "platform/build.h"
#include "platform/midhook.h"
#include "test.h"
#include "testutil.h"
#include <windows.h>
#define DIRECTINPUT_VERSION 0x0800
#include <cstdio>
#include <cstring>
#include <dinput.h>
#include <string>
#include <vector>

extern "C" uintptr_t g_rsxr_resume_ALTS;
extern "C" void __cdecl Rsxr_Mid_ALTS(RsxrMid::Context&);
extern "C" void __cdecl Rsxr_Mid_ALTL(RsxrMid::Context&);
extern "C" void __cdecl Rsxr_Mid_ALTR(RsxrMid::Context&);
extern "C" void __cdecl Rsxr_Mid_COAT(RsxrMid::Context&);
extern "C" void __cdecl Rsxr_Mid_COAS(RsxrMid::Context&);

using namespace rsxrmenu;

namespace {
constexpr uint32_t kMaxRecords = 16;

uint32_t Addr(const void* p) {
    return uint32_t(reinterpret_cast<uintptr_t>(p));
}

template <typename Fn>
uint32_t Code(Fn* fn) {
    return uint32_t(reinterpret_cast<uintptr_t>(fn));
}

struct Node {
    uint32_t vtable = 0;
    int refs = 0;
};

// A menu page as the hooks see it. `records` is the offset of its record vector.
struct Page {
    alignas(16) uint8_t bytes[0x400] = {};
    uint8_t recordData[kMaxRecords * kRecordSize] = {};
    char focus[64] = "";
    uint32_t count = 0, records = 0;

    uint32_t& At(uint32_t offset) { return *reinterpret_cast<uint32_t*>(bytes + offset); }

    void SetText(uint32_t offset, const char* text) {
        At(offset) = Addr(text);
        At(offset + 0x10) = Addr(text) + uint32_t(std::strlen(text));
        At(offset + 0x14) = At(offset + 0x10) + 1;
    }

    void Focus(const std::string& id) {
        std::snprintf(focus, sizeof focus, "%s", id.c_str());
        SetText(kFocus, focus);
    }

    void FillRecords() {
        At(records) = Addr(recordData);
        At(records + 4) = Addr(recordData) + count * kRecordSize;
    }
};

// The steps the hooks make the game take.
struct Calls {
    unsigned destroyed = 0, removed = 0, keys = 0;
    std::vector<uint32_t> merges;  // into, from, replace
    std::vector<int> steps;        // the stock focus steps, negative is up
    std::vector<std::string> labels;
};

Calls g_calls;
Node g_roots[8];
unsigned g_rootsUsed = 0;
Page g_song, g_coop;
alignas(16) uint32_t g_songVtable[0x40], g_coopVtable[0x40], g_nodeVtable[2];
uint32_t g_uiManager[0x10], g_uiState[0x40], g_uiGlobal;
uint8_t g_siteCode[16];
double g_rows[kMaxRecords];

void __fastcall AddNode(uint32_t node, void*) {
    ++reinterpret_cast<Node*>(uintptr_t(node))->refs;
}

void __fastcall ReleaseNode(uint32_t node, void*) {
    --reinterpret_cast<Node*>(uintptr_t(node))->refs;
}

void __fastcall DestroyRecord(uint32_t, void*) {
    ++g_calls.destroyed;
}

void __fastcall MakeKey(const char*, void*, uint32_t* key) {
    *key = ++g_calls.keys + 0x100;
}

void __fastcall Merge(uint32_t into, void*, uint32_t from, uint32_t replace) {
    g_calls.merges.insert(g_calls.merges.end(), {into, from, replace});
}

bool __stdcall RemoveMember(uint32_t, uint32_t*) {
    ++g_calls.removed;

    return true;
}

void __stdcall SetMember(uint32_t, uint32_t*, uint32_t*) {}

// No node has the asked member.
uint32_t __cdecl FindPath() {
    return 0;
}

void __fastcall StockUp(uint32_t, void*, int steps) {
    g_calls.steps.push_back(-steps);
}

void __fastcall StockDown(uint32_t, void*, int steps) {
    g_calls.steps.push_back(steps);
}

uint32_t __fastcall DestroyPage(uint32_t page, void*, uint32_t) {
    return page;
}

// The Learn a Song builder. A new root, ALTR, then ALTS per record and ALTL per shown one.
void __fastcall BuildSong(uint32_t page, void*) {
    Node& root = g_roots[g_rootsUsed++ % std::size(g_roots)];

    root.vtable = Addr(g_nodeVtable);
    g_song.At(kRoot) = Addr(&root);

    RsxrMid::Context c{};

    c.ebx = page;
    Rsxr_Mid_ALTR(c);
    g_song.FillRecords();
    g_calls.labels.clear();

    for (uint32_t i = 0; i < g_song.count; ++i) {
        uint32_t stack[0x80 / 4] = {};

        stack[0x34 / 4] = i;
        stack[0x6C / 4] = uint32_t(g_calls.labels.size());
        c = {};
        c.ebx = page;
        c.esp = Addr(stack);
        Rsxr_Mid_ALTS(c);

        if (c.jump) {
            CHECK_EQ(c.jump, Addr(g_siteCode + 4) + 0x9F0);  // the game's own skip
            continue;
        }

        const std::string text = "Arr " + std::to_string(i);
        uint32_t label[6] = {
            Addr(text.c_str()), 0, 0, 0, Addr(text.c_str() + text.size()), Addr(text.c_str() + text.size()) + 1};
        char out[64];

        c.edi = Addr(label);
        Rsxr_Mid_ALTL(c);
        ReadString(c.edi, out, sizeof out);
        g_calls.labels.push_back(out);
    }
}

// An FXSAVE image with one value on the x87 stack.
struct Fpu {
    alignas(16) uint8_t image[512] = {};

    Fpu() {
        const uint16_t control = 0x37F, status = 7 << 11;

        std::memcpy(image, &control, sizeof control);
        std::memcpy(image + 2, &status, sizeof status);
        image[4] = 0x80;
    }
};

// The co-op builder. COAT per record, after its SortOrder was loaded.
void __fastcall BuildCoop(uint32_t page, void*) {
    g_coop.FillRecords();

    for (uint32_t i = 0; i < g_coop.count; ++i) {
        uint32_t stack[0x40 / 4] = {};
        Fpu fpu;
        RsxrMid::Context c{};

        stack[0x18 / 4] = page;
        stack[0x38 / 4] = i;
        c.esp = Addr(stack);
        c.fpu = Addr(fpu.image);
        CHECK(c.SetSt0(double(i)));
        Rsxr_Mid_COAT(c);
        g_rows[i] = c.St0();
    }
}

struct FakeGame {
    // Sorted by the September 2022 address.
    const RsxrAddrPair map[12] = {
        {0x4ED6A0, Code(&DestroyRecord)}, {0x5DA290, Code(&StockUp)},       {0x5DA370, Code(&StockDown)},
        {0x645E00, Code(&DestroyPage)},   {0x87C470, Code(&MakeKey)},       {0x880BC0, Code(&Merge)},
        {0x881500, Code(&RemoveMember)},  {0x8816C0, Code(&SetMember)},     {0x889CA0, Code(&FindPath)},
        {0x011B4B28, Addr(g_songVtable)}, {0x011B4DD0, Addr(g_coopVtable)}, {0x135F62C, Addr(&g_uiGlobal)}};
    rsxrtest::Restore<uintptr_t> resume{g_rsxr_resume_ALTS};

    FakeGame() {
        RsxrBuild_Set(RsxrBuild::LearnAndPlay, 0x400000, map, int(std::size(map)));
        g_nodeVtable[0] = Code(&AddNode);
        g_nodeVtable[1] = Code(&ReleaseNode);

        for (uint32_t* vtable : {g_songVtable, g_coopVtable}) {
            if (!vtable[kFocusUp / 4]) {  // the hooks replace the entries once and for good
                vtable[kFocusUp / 4] = Code(&StockUp);
                vtable[kFocusDown / 4] = Code(&StockDown);
            }
        }

        if (!g_coopVtable[0]) {
            g_coopVtable[0] = Code(&DestroyPage);
        }

        g_songVtable[kBuild / 4] = Code(&BuildSong);
        g_coopVtable[kBuild / 4] = Code(&BuildCoop);
        const uint32_t skip = 0x9F0;

        std::memcpy(g_siteCode, &skip, sizeof skip);
        g_rsxr_resume_ALTS = Addr(g_siteCode + 4) + 7;
        g_calls = {};
    }

    ~FakeGame() { RsxrBuild_Set(RsxrBuild::Unknown, 0, nullptr, 0); }
};

// The game opens the Learn a Song page of a song with `count` arrangements, of which `selected` is chosen.
void OpenSong(uint32_t count, uint32_t selected = 0) {
    g_song = {};
    g_song.records = 0x388;
    g_song.count = count;
    g_song.At(0) = Addr(g_songVtable);
    g_song.At(0x3A0) = selected;
    g_song.Focus("Buttons.playSong.States");
    BuildSong(Addr(g_song.bytes), nullptr);
}

void Press(Page& page, uint32_t step, int steps = 1) {
    const uint32_t vtable = page.At(0);

    reinterpret_cast<FocusStep>(uintptr_t(RsxrMid::Dword(vtable + step)))(Addr(page.bytes), steps);
}

void SetUiState(const char* name) {
    const size_t length = std::strlen(name);

    g_uiGlobal = Addr(g_uiManager);
    g_uiManager[kUiStateCurrent / 4] = Addr(g_uiState);
    uint32_t* text = g_uiState + kUiStateName / 4;

    text[0] = Addr(name);
    text[4] = Addr(name + length);
    text[5] = Addr(name + length) + 1;
}

using Labels = std::vector<std::string>;
}  // namespace

TEST(arrangements_page_shows_four_and_scrolls_at_the_edges) {
    const FakeGame game;

    OpenSong(8, 2);
    CHECK(g_calls.labels == Labels({"Arr 0", "Arr 1", "Arr 3", "Arr 4 (+3)"}));

    g_song.Focus("Buttons.altArrangementsP1_slot3.States");
    Press(g_song, kFocusDown);  // not on the last shown entry, so the stock step
    CHECK(g_calls.labels == Labels({"Arr 0", "Arr 1", "Arr 3", "Arr 4 (+3)"}));
    CHECK(g_calls.steps == std::vector<int>({1}));

    const uint32_t shown = g_song.At(kRoot);
    const Node& old = *reinterpret_cast<const Node*>(uintptr_t(shown));

    g_song.At(kFocusLists) = 0x1234;  // the page's own focus list must survive the rebuild
    g_song.Focus("Buttons.altArrangementsP1_slot4.States");
    Press(g_song, kFocusDown);
    CHECK(g_calls.labels == Labels({"Arr 1 (-1) ", "Arr 3 ", "Arr 4 ", "Arr 5 (+2) "}));
    CHECK(g_calls.merges == std::vector<uint32_t>({g_song.At(kRoot), shown, 1}));
    CHECK_EQ(old.refs, 0);  // held only during the rebuild
    CHECK_EQ(g_calls.destroyed, 8u);
    CHECK_EQ(g_calls.removed, 4u);
    CHECK_EQ(g_song.At(kFocusLists), 0x1234u);

    Press(g_song, kFocusDown);
    Press(g_song, kFocusDown);
    CHECK(g_calls.labels == Labels({"Arr 4 (-3) ", "Arr 5 ", "Arr 6 ", "Arr 7 "}));
    g_calls.steps.clear();
    Press(g_song, kFocusDown);  // the end, so the stock step
    CHECK(g_calls.steps == std::vector<int>({1}));

    g_song.Focus("Buttons.altArrangementsP1_slot1.States");
    Press(g_song, kFocusUp);
    CHECK(g_calls.labels == Labels({"Arr 3 (-2) ", "Arr 4 ", "Arr 5 ", "Arr 6 (+1) "}));
}

TEST(arrangements_another_song_starts_at_the_top) {
    const FakeGame game;

    OpenSong(8);
    g_song.Focus("Buttons.altArrangementsP1_slot4.States");
    Press(g_song, kFocusDown);
    CHECK_EQ(g_calls.labels[0], std::string("Arr 2 (-1) "));
    g_calls.merges.clear();
    OpenSong(7);
    CHECK(g_calls.labels == Labels({"Arr 1", "Arr 2", "Arr 3", "Arr 4 (+2)"}));
    CHECK(g_calls.merges.empty());
    OpenSong(5);
    CHECK(g_calls.labels == Labels({"Arr 1", "Arr 2", "Arr 3", "Arr 4"}));
}

TEST(arrangements_page_keys_scroll_the_song_page_only) {
    const FakeGame game;

    OpenSong(8);
    SetUiState("LearnASong_Songs");
    RsxrArr_KeyDown(VK_NEXT);
    CHECK_EQ(g_calls.labels[0], std::string("Arr 1"));
    SetUiState("LearnASong_SongOptions");
    RsxrArr_KeyDown(VK_DOWN);
    CHECK_EQ(g_calls.labels[0], std::string("Arr 1"));
    RsxrArr_KeyDown(VK_NEXT);
    CHECK_EQ(g_calls.labels[0], std::string("Arr 2 (-1) "));
    RsxrArr_KeyDown(VK_PRIOR);
    CHECK_EQ(g_calls.labels[0], std::string("Arr 1 "));
}

TEST(arrangements_page_keys_come_from_directinput_without_the_overlay) {
    const FakeGame game;
    DIDEVICEOBJECTDATA events[3] = {};

    events[0].dwOfs = DIK_DOWN;
    events[0].dwData = 0x80;
    events[1].dwOfs = DIK_NEXT;
    events[1].dwData = 0x80;
    events[2].dwOfs = DIK_NEXT;  // the release
    OpenSong(8);
    SetUiState("LearnASong_SongOptions");
    RsxrArr_DeviceEvents(events, 3);  // the overlay passes the keys on
    CHECK_EQ(g_calls.labels[0], std::string("Arr 1"));
    RsxrArr_UseDeviceKeys();
    RsxrArr_DeviceEvents(events, 3);
    CHECK_EQ(g_calls.labels[0], std::string("Arr 2 (-1) "));
    events[1].dwOfs = DIK_PRIOR;
    RsxrArr_DeviceEvents(events, 3);
    CHECK_EQ(g_calls.labels[0], std::string("Arr 1 "));
    RsxrArr_DeviceEvents(nullptr, 3);
}

namespace {
constexpr uint32_t kCoopSelected = 0x37C;

// The game opens a co-op list. The focus ids are listed in reverse record order.
void OpenCoop(uint32_t count, uint32_t selected) {
    static std::string ids[kMaxRecords];
    static uint32_t list[kMaxRecords][kStringSize / 4];
    static const char length[] = "4:05";

    g_coop = {};
    g_coop.records = 0x370;
    g_coop.count = count;
    g_coop.At(0) = Addr(g_coopVtable);
    g_coop.At(kCoopSelected) = selected;
    g_coop.SetText(0x2C0 + 0x94, length);

    for (uint32_t i = 0; i < count; ++i) {
        ids[i] = "Buttons.arrangement" + std::to_string(count - 1 - i) + ".States";
        list[i][0] = Addr(ids[i].c_str());
        list[i][4] = Addr(ids[i].c_str() + ids[i].size());
        list[i][5] = list[i][4] + 1;
    }

    g_coop.At(kFocusIds) = Addr(list);
    g_coop.At(kFocusIds + 4) = Addr(list) + count * kStringSize;
    BuildCoop(Addr(g_coop.bytes), nullptr);
}

void CloseCoop() {
    using Destructor = uint32_t(__thiscall*)(uint32_t, uint32_t);

    reinterpret_cast<Destructor>(uintptr_t(g_coopVtable[0]))(Addr(g_coop.bytes), 0);
}
}  // namespace

TEST(arrangements_coop_rows_follow_the_window) {
    const FakeGame game;

    OpenCoop(10, 9);  // opens on the selected record, the last one

    for (uint32_t i = 0; i < 10; ++i) {
        CHECK_EQ(g_rows[i], i < 2 ? 100.0 + i : double(i) - 2);
    }

    g_coop.Focus("Buttons.arrangement2.States");
    Press(g_coop, kFocusUp);  // to record 1, which is above the window and later in the focus list
    CHECK_EQ(g_rows[0], 100.0);
    CHECK_EQ(g_rows[1], 0.0);
    CHECK_EQ(g_rows[8], 7.0);
    CHECK_EQ(g_rows[9], 109.0);
    CHECK(g_calls.steps == std::vector<int>({1}));
    CHECK_EQ(g_calls.destroyed, 10u);
    CloseCoop();

    OpenCoop(8, 7);  // fits, so the rows stay as they are
    CHECK_EQ(g_rows[0], 0.0);
    CHECK_EQ(g_rows[7], 7.0);
    CloseCoop();
}

TEST(arrangements_coop_select_takes_the_focused_record) {
    const FakeGame game;
    RsxrMid::Context c{};

    OpenCoop(10, 0);
    c.ebx = Addr(g_coop.bytes);
    c.ecx = 3;  // the position in the focus list
    g_coop.Focus("Buttons.arrangement6.States");
    Rsxr_Mid_COAS(c);
    CHECK_EQ(c.ecx, 6u);
    c.ecx = 3;
    g_coop.Focus("Buttons.back.States");
    Rsxr_Mid_COAS(c);
    CHECK_EQ(c.ecx, 3u);
    g_coop.Focus("Buttons.arrangement10.States");  // no such record
    Rsxr_Mid_COAS(c);
    CHECK_EQ(c.ecx, 3u);
    CloseCoop();
}

TEST(arrangements_page_key_events) {
    CHECK_EQ(rsxrarr::PageKeyOf(DIK_NEXT, 0x80), unsigned(VK_NEXT));
    CHECK_EQ(rsxrarr::PageKeyOf(DIK_PRIOR, 0x80), unsigned(VK_PRIOR));
    CHECK_EQ(rsxrarr::PageKeyOf(DIK_NEXT, 0), 0u);
    CHECK_EQ(rsxrarr::PageKeyOf(DIK_DOWN, 0x80), 0u);
}
