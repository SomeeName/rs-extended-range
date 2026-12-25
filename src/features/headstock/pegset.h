#pragma once
#include "features/colours/colours.h"
#include "features/headstock/headstock.h"
#include "model/instrument.h"
#include "model/slots.h"
#include <cstdint>

// The headstock's tuning pegs as a native N-slot PegSet (docs/ARCHITECTURE.md), its layout and logic without game
// calls. The PegSet (Rnd_Headstock +0x0C) is allocated, built, loaded and destroyed with capacity 8. Every stock
// per-slot operation iterates the active count word [PegSet+4], so peg 7 is one more stock slot. That covers
// placement 0x59C630, render layer 0x59C6E0, fades 0x59C800 / 0x59C8C0, locator binding 0x59C980, mesh preparation
// 0x59CBC0, knob highlight 0x543150, glow quads 0x544610, color reset 0x5B0960 and select 0x5B0880, and the precision
// widget 0x5B4DE0.
//
// Layout:
//   +0 pool id, +4 u16 active count, +6/+7 fade in/out requested, +8 loaded,
//   +0x0C slots[8] x 0x28 (stock 6; +0 taken, +4 entity, +8 locator NiPointer, +0x0C owning pointer,
//        +0x10 rgb, +0x1C named color index, +0x20/+0x24 message scalars),
//   +0x14C pegColor[8] x 0x10 (stock 6 at +0xFC, moved by PSC1),
//   +0x1CC tail: u8 capacity, u8 loaded count, u8 color player, u8 reserved, +0x1D0 magic. Size 0x1D4.
// Every PegSet is native while the Pegs group is written. The batch writes PSA1 and PSC1 before the first PegSet
// exists (CONFIRMED rsxr.log, batch at 4.03 s, first PegSet at 19.4 s). The magic is for diagnostics only.
//
// The active count is 6 for a 6-string guitar (peg 7 loaded but culled), the string count for a bass, and 7 or 8 for
// a guitar built with 7 or 8 strings. Raising it shows the extra pegs, placed and faded by the stock functions. It
// never goes back down, since a guitar's string count is fixed. A model without Locator_Peg_7 has no 7th peg.

namespace rsxrhead {
using rsxr::kGuitarHead;
constexpr uint32_t kHeadFrame = 0x04;  // Rnd_Headstock frame entity
constexpr uint32_t kHeadPegs = 0x0C;   // Rnd_Headstock PegSet*
constexpr uint32_t kPegCount = 0x04;
constexpr uint32_t kPegFadedIn = 0x06;
constexpr uint32_t kPegFadedOut = 0x07;
constexpr uint32_t kPegLoaded = 0x08;
constexpr uint32_t kSlots = 0x0C;
constexpr uint32_t kSlotStride = 0x28;
constexpr uint32_t kSlotEntity = 0x04;
constexpr uint32_t kSlotLocator = 0x08;
constexpr uint32_t kSlotRgb = 0x10;
constexpr uint32_t kSlotNamed = 0x1C;
constexpr int kStockSlots = 6;
constexpr int kCapacity = int(rsxr::kStringCapacity);

constexpr uint32_t kStockColours = 0xFC;  // pegColor[6] x 0x10, where the stock ctor writes it
constexpr uint32_t kColours = 0x14C;      // pegColor[8] x 0x10
constexpr uint32_t kColourStride = 0x10;
constexpr uint32_t kTail = 0x1CC;              // u8 capacity, u8 loaded, u8 color player, u8 reserved
constexpr uint32_t kColourPlayer = kTail + 2;  // player of the last color selection
constexpr uint32_t kMagicOff = 0x1D0;
constexpr uint32_t kMagic = 0x50585352;  // "RSXP"
constexpr uint32_t kSize = 0x1D4;

// Peg load queue. PSL2 produces on a loader job, N5 consumes on the game thread. Entries hold copied diagnostic values,
// never a PegSet. A short lock and a generation per entry keep late producers off newer laps.
struct LoadRec {
    uintptr_t ps;
    uint32_t loaded;
    uint32_t slot6;
};

class LoadRing {
public:
    enum Result { Empty = 0, Got = 1, Dropped = 2 };

    long Reserve();                          // producer step 1
    void Publish(long n, const LoadRec& r);  // producer step 2, publishes the index last

    void Push(const LoadRec& r) { Publish(Reserve(), r); }

    Result Pop(LoadRec& out);  // Dropped means one record was lost, call again

    long DroppedCount() const { return dropped_; }

private:
    struct Entry {
        volatile long spin;
        volatile long seq;
        LoadRec rec;
    };

    volatile long reserve_ = 0;
    long done_ = 0, dropped_ = 0;
    Entry ring_[8] = {};
};

// Native while the Pegs group is written. Never dereferences the PegSet.
inline bool IsNative(const uint8_t* pegset) noexcept {
    return pegset && g_rsxr_native_pegset;
}

inline uint8_t* Slot(uint8_t* pegset, int s) {
    return pegset + kSlots + uint32_t(s) * kSlotStride;
}

// LT0. The record an empty tuner-letter slot s borrows, the first taken slot starting at slot 3 for string 5 (a bass's
// high C) and at slot 0 otherwise. 0 when none is taken.
inline uint32_t LetterSeat(const uint8_t* pegset, uint32_t s) {
    const unsigned count = pegset ? *reinterpret_cast<const uint16_t*>(pegset + kPegCount) : 0;
    const unsigned first = s == 5 ? rsxr::kBassNeighbour[5] : 0;

    for (unsigned i = 0; i < count; ++i) {
        const uint8_t* slot = pegset + kSlots + (first + i) % count * kSlotStride;

        if (*slot) {
            return static_cast<uint32_t>(reinterpret_cast<uintptr_t>(slot));
        }
    }

    return 0;
}

// PSC1's body without game calls. Slots 6/7 take slot 0's defaults, pegColor[0..5] moves to +0x14C, [6]/[7] = [0].
void InitTail(uint8_t* pegset);
// PSL1's load count. A 6-string guitar on a native PegSet loads pegLoad (7). More strings load at most modelPegs, since
// an 8th peg on a model without Locator_Peg_8 has nowhere to sit. A stock PegSet loads stock.
uint32_t LoadCount(uint32_t strings, bool native, bool headOn, uint32_t pegLoad, uint32_t modelPegs, int kind);
// The active count N5 raises a native PegSet to, six plus each consecutive extra slot that is taken, has its entity
// and sits on a locator.
unsigned ReadyCount(uint8_t* pegset);
// Stock frames have locators for their stock pegs only. On an in-line frame, where the `n` locators are evenly spaced
// on one line, `step` is one more peg past the tip. False for 3+3 or 2+2 frames and for n < 2.
bool InLineStep(const float (*pos)[3], int n, float step[3]);
// Whether the `n` locators have world positions. Before the first scene update they all sit at one point.
bool LocatorsPlaced(const float (*pos)[3], int n);
// PSL2. loaded = the active count after the stock load, and a guitar that loaded 7 starts with 6 active.
unsigned LoadedCounts(uint8_t* pegset);

// The color manager's colorMode[player] (0x519680), 0 normal, 1 color-blind.
inline uint32_t ColourMode(const uint8_t* mgr, uint32_t player) {
    return rsxrcolour::ModeOf(mgr, player);
}

// The tuner session (0x5B0880 / 0x5B0960, ESI), its guitar and player.
constexpr uint32_t kSessionGuitar = rsxr::kTunerSessionGuitar;
constexpr uint32_t kSessionPlayer = 0x08;
// The named color of a string beyond six, the selected knob tint of 0x5B0880. It is the [color] string6 color scaled
// like string 0's named color is to its lit color. The brightest channel is capped at kPegPeak so the pass's doubling
// keeps the hue.
constexpr float kPegPeak = 0.5f;
bool NamedColour(const uint8_t* colorMgr, uint32_t player, const float* fxRgb, float out[3]);
}  // namespace rsxrhead
