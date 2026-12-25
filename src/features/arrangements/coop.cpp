// The co-op arrangement list hooks COAT and COAS. The co-op song page (vtable 0x11B4DD0, builder 0x645F50) shows
// every record in one column, and only about nine fit the panel (CONFIRMED in game). The movie doesn't handle added
// or removed nodes, so COAT only moves each entry's SortOrder, below the panel when it is outside the window.
// Enter selects by the focus position in the list at page +0x380, which is in record order only at the top. So COAS
// takes the record from the focused entry's name ("arrangement<N>") instead.
//   COAT 0x64637C after the FILD of the entry's SortOrder (ST0, [esp+0x18] = page, [esp+0x38] = record index).
//   COAS 0x6474DF in the select handler, the store of the selected record (ECX) to page (EBX) +0x37C.
// The length formatter 0x5C5060 appends "M:SS" to summary +0x94 (CONFIRMED, 0x5C53FF), so Rebuild empties it first.
#include "features/arrangements/arrangements.h"
#include "features/arrangements/coop_state.h"
#include "features/arrangements/menu.h"
#include "model/gamestring.h"
#include "platform/build.h"
#include "platform/log.h"
#include "platform/midhook.h"
#include "platform/patch.h"

using RsxrMid::Context;
using RsxrMid::Dword;
using namespace rsxrmenu;
using rsxrarr::PageState;

extern "C" __declspec(dllexport) uintptr_t g_rsxr_resume_COAT = 0, g_rsxr_resume_COAS = 0;

namespace {
constexpr RsxrVA kPageVtable{0x011B4DD0};  // constructor 0x645D73
// CONFIRMED 0x645E00: vtable slot 0 is the scalar deleting destructor, thiscall(page, flags), ret 4.
constexpr RsxrVA kDestroy{0x645E00};
constexpr uint32_t kRecords = 0x370;
constexpr uint32_t kSelected = 0x37C;
constexpr uint32_t kPage = 0x18;
constexpr uint32_t kRecordIndex = 0x38;
constexpr double kHiddenRow = 100;  // rows from here on are below the panel
constexpr uint32_t kSummary = 0x2C0;
constexpr uint32_t kSummaryLength = 0x94;  // a game string (0x5C5060)

// One window per list page. In co-op each player has a page, so one must not take over the other's scrolling.
struct State {
    rsxrarr::PageStates states;
    bool rebuilding = false;
    bool focusHooked = false;
    bool lifetimeHooked = false;
};

State g_coop;

PageState* Find(uint32_t page) {
    return g_coop.states.Find(page);
}

uint32_t __fastcall Destroy(uint32_t page, void*, uint32_t flags) {
    using Destructor = uint32_t(__thiscall*)(uint32_t, uint32_t);

    g_coop.states.Retire(page);

    return reinterpret_cast<Destructor>(uintptr_t(kDestroy))(page, flags);
}

uint32_t Count(uint32_t page) {
    return RecordCount(page + kRecords);
}

bool Windowed(uint32_t count) {
    return count > rsxrarr::kCoopRows;
}

void Rebuild(PageState& st) {
    ClearRecords(st.page + kRecords);
    if (!rsxr::ClearGameString(reinterpret_cast<void*>(uintptr_t(st.page + kSummary + kSummaryLength)))) {
        RsxrLog("arrangements: co-op list %08X song length not cleared", st.page);
    }
    g_coop.rebuilding = true;
    RunBuilder(st.page, st.spareFocus);
    g_coop.rebuilding = false;
}

int ListPosition(uint32_t page, uint32_t record) {
    const uint32_t begin = Dword(page + kFocusIds);
    const uint32_t end = Dword(page + kFocusIds + 4);
    char id[64];

    for (uint32_t s = begin; s < end; s += kStringSize) {
        ReadString(s, id, sizeof id);
        if (rsxrarr::CoopFocusIndex(id) == int(record)) {
            return int((s - begin) / kStringSize);
        }
    }

    return -1;
}

// A focus step of `steps` records, negative is up. The stock steps walk the focus id list, which is in record order
// only at the top (CONFIRMED in game). So we scroll onto the target record, then step the list distance.
void Step(uint32_t page, int steps) {
    char focus[64];

    ReadFocus(page, focus, sizeof focus);

    const int index = rsxrarr::CoopFocusIndex(focus);
    const uint32_t count = Count(page);
    PageState* st = Find(page);
    int moves = steps;

    if (st && Windowed(count) && index >= 0 && uint32_t(index) < count) {
        const uint32_t target = rsxrarr::CoopStep(uint32_t(index), count, steps);
        const uint32_t offset = rsxrarr::CoopWindowFor(st->offset, count, target);
        const int from = ListPosition(page, uint32_t(index));
        const int to = ListPosition(page, target);

        if (offset != st->offset) {
            RsxrLog("arrangements: co-op list %08X scrolled to %u of %u", page, offset, count);
            st->offset = offset;
            Rebuild(*st);
        }

        if (from >= 0 && to >= 0) {
            moves = to - from;
        }
    }

    if (moves > 0) {
        reinterpret_cast<FocusStep>(uintptr_t(kStockFocusDown))(page, moves);
    } else if (moves < 0) {
        reinterpret_cast<FocusStep>(uintptr_t(kStockFocusUp))(page, -moves);
    }
}

void __fastcall FocusUp(uint32_t page, void*, int steps) {
    Step(page, -steps);
}

void __fastcall FocusDown(uint32_t page, void*, int steps) {
    Step(page, steps);
}

void HookFocus() {
    if (!g_coop.lifetimeHooked) {
        g_coop.lifetimeHooked =
            Dword(kPageVtable) == kDestroy && Rsxr_WritePtrAtomic(kPageVtable, uintptr_t(&Destroy), nullptr);
    }

    HookFocusStepsOnce(&g_coop.focusHooked, kPageVtable, uintptr_t(&FocusUp), uintptr_t(&FocusDown), "co-op ", "");
}
}  // namespace

// COAT 0x64637C. A page entry build moves the window over the selected record, then each entry gets its row.
extern "C" __declspec(dllexport) void __cdecl Rsxr_Mid_COAT(Context& c) {
    const uint32_t page = Dword(c.esp + kPage);
    const uint32_t index = Dword(c.esp + kRecordIndex);
    const uint32_t count = Count(page);

    HookFocus();

    if (index == 0 && !g_coop.rebuilding && g_coop.lifetimeHooked) {
        if (PageState* st = g_coop.states.Claim(page)) {
            st->offset = rsxrarr::CoopWindowFor(0, count, Dword(page + kSelected));
        }
    }

    const PageState* st = Find(page);

    if (!st || !Windowed(count)) {
        return;
    }

    const double row =
        rsxrarr::CoopInWindow(index, count, st->offset) ? double(index - st->offset) : kHiddenRow + index;

    if (!c.SetSt0(row)) {
        RsxrLog("arrangements: co-op SortOrder of record %u not set (no ST0)", index);
    }
}

// COAS 0x6474DF, the select handler's store. Selects the record named by the focused entry.
extern "C" __declspec(dllexport) void __cdecl Rsxr_Mid_COAS(Context& c) {
    char focus[64];

    ReadFocus(c.ebx, focus, sizeof focus);

    const int index = rsxrarr::CoopFocusIndex(focus);

    if (index >= 0 && uint32_t(index) < Count(c.ebx) && uint32_t(index) != c.ecx) {
        RsxrLog("arrangements: co-op select %s -> record %d (list position gave %u)", focus, index, c.ecx);
        c.ecx = uint32_t(index);
    }
}
