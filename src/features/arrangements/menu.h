#pragma once
#include "platform/build.h"
#include <cstdint>

// Helpers shared by the Learn a Song page (hooks.cpp) and the co-op list (coop.cpp). Both pages share one menu class.
namespace rsxrmenu {
constexpr uint32_t kRecordSize = 0xFC;
constexpr uint32_t kRoot = 0x1A0;  // view definition root, a new one per build (0x5C6C40)
constexpr uint32_t kPageNode = 0x1C4;
constexpr uint32_t kFocus = 0x1FC;
constexpr uint32_t kBuild = 0xB0;      // page vtable, the builder (thiscall)
constexpr uint32_t kFocusUp = 0xDC;    // 0x5DA290, arrow Up and the wheel
constexpr uint32_t kFocusDown = 0xE0;  // 0x5DA370, arrow Down and the wheel
constexpr RsxrVA kStockFocusUp{0x5DA290};
constexpr RsxrVA kStockFocusDown{0x5DA370};
constexpr RsxrVA kRemoveMember{0x881500};  // stdcall (node, key*)
constexpr RsxrVA kMakeKey{0x87C470};       // fastcall (text, -, out key*)
constexpr RsxrVA kMerge{0x880BC0};         // merge into this (thiscall; source, replace)

using FocusStep = void(__thiscall*)(uint32_t, int);

uint32_t& Field(uint32_t address);

uint32_t RecordCount(uint32_t vector);

// The builders append the page's records (0x625E70), so empty the vector first as page entry does.
void ClearRecords(uint32_t vector);

// Adds or releases a node reference through its vtable (+0 add, +4 release). Null nodes are ignored.
void AddRef(uint32_t node);
void Release(uint32_t node);

constexpr uint32_t kStringSize = 0x18;
constexpr uint32_t kFocusLists = 0x214;  // focus keys and ids at +0x214 and +0x220
constexpr uint32_t kFocusIds = 0x220;
constexpr uint32_t kFocusListDwords = 6;

void ReadString(uint32_t address, char* out, uint32_t n);

void ReadFocus(uint32_t page, char* out, uint32_t n);

// The builder refills the focus lists from its node names ("arrangement3"), but the page's lists hold the movie's ids
// ("Buttons.arrangement3.States") that the focus steps look up. So the builder gets the `spare` pair and the page
// keeps its own. Call it before and after the build.
void SwapFocusLists(uint32_t page, uint32_t (&spare)[kFocusListDwords]);

void RunBuilder(uint32_t page, uint32_t (&spare)[kFocusListDwords]);

// Points the page vtable's focus steps at `up` and `down` if they still hold the stock steps.
bool HookFocusSteps(uint32_t vtable, uintptr_t up, uintptr_t down);

// HookFocusSteps once per `*hooked` flag. Logs a failure followed by `tail`.
void HookFocusStepsOnce(bool* hooked, uint32_t vtable, uintptr_t up, uintptr_t down, const char* who, const char* tail);
}  // namespace rsxrmenu
