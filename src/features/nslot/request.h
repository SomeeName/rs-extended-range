// The capacity-sized arrays of the note detection request (Play_NoteJudge_DetectRequest 0x7B8820) and the Lua
// IsChordBeingPlayed binding (0x402100). Both stock functions keep six targets in their frames. RQF and LUF grow the
// frames below the stock locals by the sizes here, and the call hooks (RQT1, RQT2, RQP, LUT) fill the arrays and pass
// them to the matcher wrappers instead of the six. The frames hold them, so the arrays are per call and per thread
// like the stock ones. Header-only, so the native tests use the same code as the hooks.
#pragma once
#include "features/nslot/nslot.h"
#include <cstdint>

namespace rsxrreq {
constexpr uint32_t kSlots = uint32_t(rsxrns::kSlots);
constexpr int32_t kNone = -1;  // no target, no pair field

// The detection request (ESI in 0x7B8820).
constexpr uint32_t kReqTemplate = 0x1C;  // the T8 (NULL: no note)
constexpr uint32_t kReqPath = 0x24;      // 2 with kReqBass != 0: the bass octave (+12) on every target
constexpr uint32_t kReqBass = 0x28;
constexpr int32_t kBassOctave = 12;
constexpr uint8_t kNoFret = 0x1A;  // stock: a fret byte >= 1Ah is no fret (0FFh = string not played)

// 0x7B8820: stock locals EBP-38h..-1, then RQF's extra frame: targets[kSlots], then pairs[kSlots] (string, fret).
constexpr uint32_t kReqStockFrame = 0x38;
constexpr uint32_t kReqTargetsBytes = 4 * kSlots, kReqPairsBytes = 8 * kSlots;
constexpr uint32_t kReqExtra = kReqTargetsBytes + kReqPairsBytes;
constexpr uint32_t kReqTargets = kReqStockFrame + kReqExtra;    // EBP - kReqTargets
constexpr uint32_t kReqPairs = kReqTargets - kReqTargetsBytes;  // EBP - kReqPairs

// 0x402100: stock locals EBP-24h..-1 (the six Lua targets at EBP-20h), then LUF's targets[kSlots].
constexpr uint32_t kLuaStockFrame = 0x24;
constexpr uint32_t kLuaStockTargets = 6;
constexpr uint32_t kLuaExtra = 4 * kSlots;
constexpr uint32_t kLuaTargets = kLuaStockFrame + kLuaExtra;  // EBP - kLuaTargets

static_assert(kSlots >= kLuaStockTargets, "the stock six fit the capacity");
static_assert(kSlots != 8 || (kReqExtra == 0x60 && kLuaExtra == 0x20), "capacity 8: 96 and 32 extra bytes");

// What the stock copy loop 0x7B8858 does per target: -1 stays, the bass request path adds an octave.
inline bool BassOctave(uint32_t path, uint8_t bass) {
    return path == 2 && bass != 0;
}

// targets[kSlots] from the T8's midi[kSlots] (the volatile stores keep the light-mode callbacks free of SSE).
inline void RequestTargets(const uint8_t* t8, bool octave, volatile int32_t* out) {
    const int32_t* midi = reinterpret_cast<const int32_t*>(t8 + rsxrns::kT8Midi);

    for (uint32_t i = 0; i < kSlots; ++i) {
        const int32_t m = midi[i];

        out[i] = m == kNone ? kNone : (octave ? m + kBassOctave : m);
    }
}

// pairs[kSlots] of (string, fret) from the T8's frets[kSlots], like the stock pair loop 0x7B8916: a string without a
// fret keeps (-1, -1).
inline void RequestPairs(const uint8_t* t8, volatile int32_t* out) {
    for (uint32_t i = 0; i < kSlots; ++i) {
        const uint8_t fret = t8[rsxrns::kT8Frets + i];
        const bool played = fret < kNoFret;

        out[2 * i] = played ? int32_t(i) : kNone;
        out[2 * i + 1] = played ? int32_t(fret) : kNone;
    }
}

// targets[kSlots] of the Lua binding: its six arguments, the other strings -1.
inline void LuaTargets(const int32_t* six, volatile int32_t* out) {
    for (uint32_t i = 0; i < kSlots; ++i) {
        out[i] = i < kLuaStockTargets ? six[i] : kNone;
    }
}
}  // namespace rsxrreq
