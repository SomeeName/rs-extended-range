// The alternate arrangement list hooks ALTS, ALTL and ALTR (arrangements.h).
#include "features/arrangements/arrangements.h"
#include "features/arrangements/menu.h"
#include "model/gamestring.h"
#include "model/uistate.h"
#include "platform/build.h"
#include "platform/log.h"
#include "platform/midhook.h"
#include "platform/patch.h"
#include "platform/safecopy.h"
#include "platform/seh.h"
#include <windows.h>
#define DIRECTINPUT_VERSION 0x0800
#include <cstring>
#include <dinput.h>

using RsxrMid::Context;
using RsxrMid::Dword;
using namespace rsxrmenu;

extern "C" __declspec(dllexport) uintptr_t g_rsxr_resume_ALTS = 0, g_rsxr_target_ALTL = 0, g_rsxr_target_ALTR = 0;

namespace {
constexpr uint32_t kSiteLength = 7;      // lea eax,[esp+0x10C]
constexpr uint32_t kRecordIndex = 0x34;  // ALTS [esp+0x34]
constexpr uint32_t kFilledSlots = 0x6C;  // ALTS [esp+0x6C]
constexpr uint32_t kRecords = 0x388;
constexpr uint32_t kRecordsP2 = 0x394;
constexpr uint32_t kSlotParent = rsxrmenu::kPageNode;
RSXR_GAME_VAR(g_findPath, 0x889CA0);
constexpr RsxrVA kSetMember{0x8816C0};  // stdcall (node, key*, node**)
constexpr uint32_t kPlaynexts = 3;
constexpr uint32_t kSelected = 0x3A0;
constexpr uint32_t kSlotCounter = 0x3A4;   // incremented per slot by the builder, reset on page entry
constexpr RsxrVA kPageVtable{0x011B4B28};  // constructor 0x63D3FD

struct State {
    uint32_t page = 0;
    rsxrarr::AltWindow window;
    uint32_t building = 0;  // slot (1..4) the builder fills now, 0 outside a shown record
    uint32_t shown = 0;     // inside Rebuild, the root on screen, merged by ALTR
    uint32_t spareFocus[kFocusListDwords] = {};
    bool focusHooked = false;
};

struct Label {
    const char* begin;
    char inline_[12];
    const char* end;
    const char* capacityEnd;
    char text[200];
};

State g_alt;
Label g_label;
bool g_deviceKeys;  // set once at startup

void MakeKey(const char* name, uint32_t& key) {
    using Make = void(__fastcall*)(const char*, void*, uint32_t*);

    reinterpret_cast<Make>(uintptr_t(kMakeKey))(name, nullptr, &key);
}

// The key of slot `slot`, made once and kept. Never dropped, because the drop 0x87C3D0 takes ESI.
uint32_t* SlotKey(uint32_t slot) {
    static uint32_t keys[rsxrarr::kAltSlots] = {};
    uint32_t& key = keys[slot - 1];

    if (!key) {
        char name[32];

        wsprintfA(name, "altArrangementsP1_slot%u", slot);
        MakeKey(name, key);
    }

    return &key;
}

uint32_t* StatesKey() {
    static uint32_t key = 0;

    if (!key) {
        MakeKey("States", key);
    }

    return &key;
}

bool FocusIsSlot(uint32_t page, uint32_t slot) {
    char want[48];
    char focus[64];

    wsprintfA(want, "Buttons.altArrangementsP1_slot%u.States", slot);
    ReadFocus(page, focus, sizeof focus);

    return std::strcmp(focus, want) == 0;
}

// 0x889CA0 (ECX = node, EAX = dotted path) returns the borrowed node at `path`, or 0. Inline asm because of EAX.
uint32_t FindPath(uint32_t node, const char* path) {
    uint32_t found = 0;

    if (!node) {
        return 0;
    }

    __asm {
        mov ecx, node
        mov eax, path
        mov edx, dword ptr g_findPath
        call edx
        mov found, eax
    }

    return found;
}

// The focus setter 0x5C89B0 refuses a move without "Buttons.<id>.States", but the builder writes the recommendation
// buttons without it (CONFIRMED in game, arrow Up stuck after a scroll). So take each States node before the build ...
void TakePlaynextStates(uint32_t buttons, uint32_t (&states)[kPlaynexts]) {
    using Remove = bool(__stdcall*)(uint32_t, uint32_t*);

    for (uint32_t i = 0; i < kPlaynexts; ++i) {
        char path[32];

        wsprintfA(path, "playnext_slot%u", i + 1);
        const uint32_t button = FindPath(buttons, path);

        states[i] = FindPath(button, "States");

        if (states[i]) {
            AddRef(states[i]);
            reinterpret_cast<Remove>(uintptr_t(kRemoveMember))(button, StatesKey());
        }
    }
}

// ... and give it to the new button (0x8816C0 references and re-parents it).
void GivePlaynextStates(uint32_t buttons, uint32_t (&states)[kPlaynexts]) {
    using Set = void(__stdcall*)(uint32_t, uint32_t*, uint32_t*);

    for (uint32_t i = 0; i < kPlaynexts; ++i) {
        char path[32];

        wsprintfA(path, "playnext_slot%u", i + 1);
        const uint32_t button = FindPath(buttons, path);

        if (button && states[i] && !FindPath(button, "States")) {
            reinterpret_cast<Set>(uintptr_t(kSetMember))(button, StatesKey(), &states[i]);
        }
        Release(states[i]);
    }
}

// Re-runs the builder so the movie shows the change. The movie redraws an entry only when its node is new, so the
// shown slots are removed first, ALTR merges the old song header into the fresh clone and the builder adds the slots.
void Rebuild(uint32_t page) {
    using Remove = bool(__stdcall*)(uint32_t, uint32_t*);

    ClearRecords(page + kRecords);
    ClearRecords(page + kRecordsP2);
    Field(page + kSlotCounter) = 0;

    for (uint32_t slot = 1; slot <= rsxrarr::kAltSlots; ++slot) {
        if (*SlotKey(slot)) {
            reinterpret_cast<Remove>(uintptr_t(kRemoveMember))(Dword(page + kSlotParent), SlotKey(slot));
        }
    }

    uint32_t states[kPlaynexts] = {};

    TakePlaynextStates(Dword(page + kSlotParent), states);
    // Not RunBuilder, because the old root is released while the built focus lists are still swapped in.
    using Build = void(__thiscall*)(uint32_t);

    SwapFocusLists(page, g_alt.spareFocus);
    g_alt.shown = Dword(page + kRoot);
    AddRef(g_alt.shown);
    reinterpret_cast<Build>(uintptr_t(Dword(Dword(page) + kBuild)))(page);
    Release(g_alt.shown);
    g_alt.shown = 0;
    SwapFocusLists(page, g_alt.spareFocus);
    GivePlaynextStates(Dword(page + kSlotParent), states);
}

// Moves the window one step and rebuilds. The movie redraws only on a focus move (CONFIRMED), so the focus steps back.
bool ScrollStep(uint32_t page, bool down, const char* by) {
    const uint32_t offset = rsxrarr::Scroll(g_alt.window.offset, g_alt.window.alternates, down, !down);

    RsxrLog("arrangements: %s, offset %u -> %u of %u alternates", by, g_alt.window.offset, offset,
            g_alt.window.alternates);
    if (offset == g_alt.window.offset) {
        return false;
    }

    char before[64];
    char moved[64];
    const auto up = reinterpret_cast<FocusStep>(uintptr_t(kStockFocusUp));
    const auto downStep = reinterpret_cast<FocusStep>(uintptr_t(kStockFocusDown));

    g_alt.window.offset = offset;
    Rebuild(page);
    ReadFocus(page, before, sizeof before);
    up(page, 1);
    ReadFocus(page, moved, sizeof moved);

    downStep(page, 1);
    if (std::strcmp(before, moved) == 0) {
        up(page, 1);
    }

    return true;
}

// Down on the last shown alternate or Up on the first scrolls the window, anything else is the stock step.
void __fastcall FocusUp(uint32_t page, void*, int steps) {
    if (!(FocusIsSlot(page, 1) && ScrollStep(page, false, "Up"))) {
        reinterpret_cast<FocusStep>(uintptr_t(kStockFocusUp))(page, steps);
    }
}

void __fastcall FocusDown(uint32_t page, void*, int steps) {
    if (!(FocusIsSlot(page, rsxrarr::kAltSlots) && ScrollStep(page, true, "Down"))) {
        reinterpret_cast<FocusStep>(uintptr_t(kStockFocusDown))(page, steps);
    }
}

void HookFocusSteps() {
    HookFocusStepsOnce(&g_alt.focusHooked, kPageVtable, uintptr_t(&FocusUp), uintptr_t(&FocusDown), "",
                       "; PageUp / PageDown still scroll");
}
}  // namespace

// ALTS 0x63E868 replays the LEA for a record in the window while a slot is free. Otherwise it joins the stock skip to
// the loop latch 0x63F258, which reloads every register it reads.
extern "C" __declspec(dllexport) void __cdecl Rsxr_Mid_ALTS(Context& c) {
    const uint32_t index = Dword(c.esp + kRecordIndex);
    const uint32_t selected = Dword(c.ebx + kSelected);
    const uint32_t count = RecordCount(c.ebx + kRecords);
    const uint32_t filled = Dword(c.esp + kFilledSlots);

    g_alt.window.alternates = count > 0 ? count - 1 : 0;

    if (index < count && rsxrarr::AltInWindow(index, selected, g_alt.window.offset) && rsxrarr::AltSlotFits(filled)) {
        g_alt.building = filled + 1;
        return;
    }

    const uint32_t site = static_cast<uint32_t>(g_rsxr_resume_ALTS) - kSiteLength;

    g_alt.building = 0;
    c.jump = site + Dword(site - 4);
}

// ALTL 0x63E9A0, before 0x882810 sets an entry's label from EDI. Appends the hidden count to the edge labels.
extern "C" __declspec(dllexport) void __cdecl Rsxr_Mid_ALTL(Context& c) {
    char tag[16];

    rsxrarr::LabelTag(g_alt.building, g_alt.window.offset, g_alt.window.alternates, tag, sizeof tag);
    // The movie skips an entry whose text is unchanged (CONFIRMED in game), so a rebuild's labels end in a space.
    if (g_alt.shown) {
        lstrcatA(tag, rsxrarr::kRedrawPad);
    }
    if (!tag[0]) {
        return;
    }

    const size_t tagLen = std::strlen(tag);
    size_t keep = 0;

    rsxr::ReadGameString(RsxrMid::Ptr(c.edi), g_label.text, sizeof g_label.text - tagLen, true, &keep);

    std::memcpy(g_label.text + keep, tag, tagLen + 1);
    g_label.begin = g_label.text;
    g_label.end = g_label.text + keep + tagLen;
    g_label.capacityEnd = g_label.text + sizeof g_label.text - 1;
    c.edi = uint32_t(uintptr_t(&g_label));
}

// ALTR 0x63E6D3, after 0x5C6C40 took a new root (EBX = page), before any slot is built. A scroll rebuild merges the old
// root's members into the new one. Any other build is the game opening the page (0x63DBB0 -> 0x5D9580).
extern "C" __declspec(dllexport) void __cdecl Rsxr_Mid_ALTR(Context& c) {
    using Merge = void(__thiscall*)(uint32_t, uint32_t, uint32_t);

    const uint32_t page = c.ebx;
    const bool scrolling = g_alt.shown != 0;

    g_alt.window.BeginBuild(scrolling);

    if (!scrolling) {
        HookFocusSteps();
        g_alt.page = page;
        return;
    }

    const uint32_t root = Dword(page + kRoot);

    if (root && root != g_alt.shown) {
        reinterpret_cast<Merge>(uintptr_t(kMerge))(root, g_alt.shown, 1);
    }
}

// PageDown and PageUp scroll the Learn a Song page.
void RsxrArr_KeyDown(unsigned vk) {
    if (vk != VK_NEXT && vk != VK_PRIOR) {
        return;
    }

    char ui[64];
    uint32_t vtable = 0;
    const uint32_t page = g_alt.page;

    if (!RsxrUi_ReadState(kUiStateGlobal, ui, sizeof ui) || std::strcmp(ui, "LearnASong_SongOptions") != 0 || !page ||
        !Rsxr_SafeCopy(&vtable, reinterpret_cast<const void*>(uintptr_t(page)), sizeof vtable) ||
        vtable != kPageVtable) {
        return;
    }

    __try {  // the page can go away before the builder runs
        ScrollStep(page, vk == VK_NEXT, vk == VK_NEXT ? "PageDown" : "PageUp");
    } __except (Rsxr_FaultFilter(GetExceptionCode())) {
        // A fault leaves `shown` set. We leave the dead page alone, since touching it is what faulted.
        g_alt.page = 0;
        g_alt.shown = 0;
    }
}

unsigned rsxrarr::PageKeyOf(uint32_t offset, uint32_t data) {
    constexpr uint32_t kDown = 0x80;

    if (!(data & kDown)) {
        return 0;
    }

    return offset == DIK_NEXT ? VK_NEXT : offset == DIK_PRIOR ? VK_PRIOR : 0;
}

void RsxrArr_UseDeviceKeys() {
    g_deviceKeys = true;
}

void RsxrArr_DeviceEvents(const DIDEVICEOBJECTDATA* events, unsigned n) {
    if (!g_deviceKeys || !events) {
        return;
    }

    for (unsigned i = 0; i < n; ++i) {
        if (const unsigned vk = rsxrarr::PageKeyOf(events[i].dwOfs, events[i].dwData)) {
            RsxrArr_KeyDown(vk);
        }
    }
}
