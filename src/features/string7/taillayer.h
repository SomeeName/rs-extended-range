#pragma once
#include "features/nslot/nslot.h"
#include "model/slots.h"
#include <cstddef>
#include <cstdint>

// The noteway draw layer of a note tail (TL1). The game draws the highest layer first, so a lower layer is in front.
// Stock layer = (string + kTailBase) * kTailStep, so each string toward the low E side is in front of its neighbor.
namespace rsxrtl {
constexpr uint32_t kTailBase = 0x14;  // the stock `add cx,14h` at 0x5325CA
constexpr uint32_t kTailStep = 2;     // the stock `add cx,cx` at 0x5325CE
constexpr uint32_t kFirstExtra = uint32_t(rsxrns::kExtraSlot);
constexpr size_t kBassLowCount = sizeof rsxr::kBassLowSlots / sizeof *rsxr::kBassLowSlots;

// How many strings a slot sits outside the low E, or 0. On guitar string 6 is 1 and string 7 is 2. On an extended
// bass the low extras count in kBassLowSlots order, so slot 4 (low B) is 1 and slot 6 (low F#) 2. The high C sits on
// the thin side, where the stock rule already puts it behind the G.
constexpr uint32_t BelowLowE(uint32_t s, bool bass) {
    if (!bass) {
        return s >= kFirstExtra ? s - kFirstExtra + 1 : 0;
    }

    for (size_t i = 0; i < kBassLowCount; ++i) {
        if (uint32_t(rsxr::kBassLowSlots[i]) == s) {
            return uint32_t(i + 1);
        }
    }

    return 0;
}

// The stock layer of slot `s`, the formula at 0x5325C6.
constexpr uint32_t StockLayer(uint32_t s) {
    return (s + kTailBase) * kTailStep;
}

// The tail layer by the string's place on the highway. Strings that are not outside the low E keep the game's value.
constexpr uint32_t TailLayer(uint32_t s, bool bass) {
    const uint32_t below = BelowLowE(s, bass);

    return below == 0 ? StockLayer(s) : (kTailBase - below) * kTailStep;
}

constexpr uint32_t kLowE = 0;
constexpr uint32_t kHighE = rsxr::kStockGuitarStrings - 1;
constexpr uint32_t kBassG = rsxr::kStockBassStrings - 1;
constexpr uint32_t kBassLowB = uint32_t(rsxr::kBassLowSlots[0]);
constexpr uint32_t kBassHighC = uint32_t(rsxr::kBassHighSlots[0]);

static_assert(TailLayer(kLowE, false) == 40 && TailLayer(kHighE, false) == 50, "stock guitar tail layers");
static_assert(TailLayer(kLowE, true) == 40 && TailLayer(kBassG, true) == 46, "stock bass tail layers");
static_assert(TailLayer(kFirstExtra, false) + kTailStep == TailLayer(kLowE, false), "7th string in front of the low E");
static_assert(TailLayer(kFirstExtra + 1, false) + kTailStep == TailLayer(kFirstExtra, false),
              "8th in front of the 7th");
static_assert(TailLayer(kBassLowB, true) == TailLayer(kFirstExtra, false), "the bass low B like the guitar's 7th");
static_assert(TailLayer(kBassHighC, true) == StockLayer(kBassHighC), "the bass high C keeps its stock layer");
static_assert(TailLayer(kBassLowB, false) == StockLayer(kBassLowB), "a guitar's B string keeps its stock layer");
}  // namespace rsxrtl
