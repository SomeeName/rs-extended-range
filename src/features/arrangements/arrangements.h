#pragma once
#include "platform/hooktable.h"
#include <cstdint>

// Songs with more than five arrangements. The Learn a Song page (las_songoptions.gfx) has four "other arrangements"
// buttons. The page builder 0x63E6B0 formats a slot name for every alternate without a bound, and slot 5 or more
// crashes the renderer (misaligned MULPS at 0xCBCBC9). So ALTS shows a window of four alternates that arrow keys,
// the mouse wheel and PageUp/PageDown scroll. ALTL marks the edge entries.
// A scroll re-runs the builder on a fresh clone of the view definition. ALTR merges the old song header into it, and
// the page keeps its own focus lists because Play looks the focus up in them. When the game itself runs the builder,
// ALTR moves the window to the top. This has to happen before the slots are built, because the game fills the focus
// lists from them and a later rebuild doesn't change those lists.
//   ALTR 0x63E6D3 after 0x5C6C40 took the new definition root (EBX = page, root at +0x1A0).
//   ALTL 0x63E9A0 replaces the call 0x882810 that sets an entry's label from the game string in EDI.
//   ALTS 0x63E868 in the alternate loop (EBX = page, +0x388 record vector with stride 0xFC, +0x3A0 selected index,
//        [esp+0x34] = record index, [esp+0x6C] = slots filled). A hidden record skips to the loop latch.

namespace rsxrarr {
constexpr uint32_t kAltSlots = 4;

inline bool AltSlotFits(uint32_t filled) {
    return filled < kAltSlots;
}

// Whether record `index` is one of the alternates shown from scroll position `offset`. The selected record is skipped.
inline bool AltInWindow(uint32_t index, uint32_t selected, uint32_t offset) {
    if (index == selected) {
        return false;
    }

    const uint32_t rank = index > selected ? index - 1 : index;

    return rank >= offset && rank - offset < kAltSlots;
}

// The scroll position after one input. It moves while alternates remain beyond the window.
inline uint32_t Scroll(uint32_t offset, uint32_t alternates, bool down, bool up) {
    if (down && offset + kAltSlots < alternates) {
        return offset + 1;
    }
    if (up && offset > 0) {
        return offset - 1;
    }

    return offset;
}

// The scroll window of the page being shown.
struct AltWindow {
    uint32_t offset = 0;
    uint32_t alternates = 0;

    // Call at the start of every build. Only a build started by a scroll keeps the position.
    void BeginBuild(bool scrolling) {
        if (!scrolling) {
            *this = {};
        }
    }
};

// Edge markers " (-N)" and " (+N)" count the alternates above and below the window. RSMods 2.0's Learn a Song movie
// parses them out of the label to draw a scroll bar, so keep the format as it is (tests/arrangements pins it).
constexpr char kMarkerAbove = '-';
constexpr char kMarkerBelow = '+';
constexpr char kMarkerFormat[] = " (%c%u)";

// A rebuild appends this space to every label so the movie redraws it. RSMods' parser skips it.
constexpr char kRedrawPad[] = " ";

void EdgeMarker(char sign, uint32_t count, char* out, size_t n);

// The marker for alternate slot `slot` (1..kAltSlots), or "". At most `n` bytes including the terminator.
void LabelTag(uint32_t slot, uint32_t offset, uint32_t alternates, char* out, size_t n);

// The co-op arrangement list has one column with room for about nine. Longer lists show a scrolling window.
constexpr uint32_t kCoopRows = 8;

inline bool CoopInWindow(uint32_t index, uint32_t count, uint32_t offset) {
    return count <= kCoopRows || (index >= offset && index - offset < kCoopRows);
}

uint32_t CoopWindowFor(uint32_t offset, uint32_t count, uint32_t selected);

// The record a focus step of `steps` moves to, stopping at the ends. Negative is up.
inline uint32_t CoopStep(uint32_t index, uint32_t count, int steps) {
    const int target = int(index) + steps;

    return target < 0 ? 0 : uint32_t(target) >= count ? count - 1 : uint32_t(target);
}

int CoopFocusIndex(const char* focus);

// VK_NEXT or VK_PRIOR if a DirectInput event (dwOfs, dwData) is PageDown or PageUp going down, else 0. No mouse or
// gamepad object has the offset of these two keys.
unsigned PageKeyOf(uint32_t offset, uint32_t data);
}  // namespace rsxrarr

extern const RsxrHookTable kRsxrArrangementHooks;

// A key press from the game's window procedure, on the main thread. PageDown and PageUp scroll.
void RsxrArr_KeyDown(unsigned vk);

struct DIDEVICEOBJECTDATA;  // dinput.h
// Without the overlay no window procedure passes the keys on, so take them from the DirectInput events the game reads.
void RsxrArr_UseDeviceKeys();
// The `n` events a GetDeviceData call of the game returned, on the main thread. Ignored before RsxrArr_UseDeviceKeys.
void RsxrArr_DeviceEvents(const DIDEVICEOBJECTDATA* events, unsigned n);
