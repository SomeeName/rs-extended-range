// The native pitch storage's logic (pitch.h): the capacity-entry tuning, open-MIDI and lowest-open values the tails
// hold.
#include "features/pitch/pitch.h"
#include "model/slots.h"

namespace rsxrp {
void FillTuning(const int16_t* v, size_t n, int16_t out[kSlots]) {
    for (size_t i = 0; i < kSlots; ++i) {
        out[i] = i < n ? v[i] : int16_t(0);
    }
}

void FillOpen(const int16_t t[kSlots], bool bass, int16_t out[kSlots]) {
    for (size_t i = 0; i < kSlots; ++i) {
        const int base = bass ? (i < rsxr::kStockBassStrings ? g_rsxr_pitch_bbase[i] : 0) : g_rsxr_pitch_gbase[i];

        out[i] = static_cast<int16_t>(static_cast<uint16_t>(static_cast<uint16_t>(t[i]) + base));
    }
}

int Lowest(int stock, const int16_t t[kSlots], size_t n, bool bass) {
    if (bass) {
        return stock;
    }

    const size_t end = n < kSlots ? n : kSlots;
    int low = stock;

    for (size_t s = rsxr::kStockGuitarStrings; s < end; ++s) {
        const int v = g_rsxr_pitch_gbase[s] + t[s];

        if (v < low) {
            low = v;
        }
    }

    return low;
}

size_t LowestSlot(const int16_t open8[kSlots], size_t n) {
    const size_t end = n < 1 ? 1 : n > kSlots ? kSlots : n;
    size_t low = 0;

    for (size_t s = 1; s < end; ++s) {
        if (open8[s] < open8[low]) {
            low = s;
        }
    }

    return low;
}

int Floor(int reset, int lowest) {
    if (lowest >= reset) {
        return reset;
    }

    const int low = reset < kMinFloor ? reset : kMinFloor;

    return lowest - 1 > low ? lowest - 1 : low;
}

uint32_t ExpectedPitch8(const int16_t tuning8[kSlots], uint32_t instrument, uint32_t string, uint32_t fret) {
    const bool bass = rsxr::IsBassKind(int(instrument));

    // Bass stays at its stock strings here: the extra bass bases come from rsxrbass::ExtraBase.
    if (string >= (bass ? rsxr::kStockBassStrings : rsxr::kMaxGuitarSlots)) {
        return fret - 1;
    }

    const int32_t base = bass ? g_rsxr_pitch_bbase[string] : g_rsxr_pitch_gbase[string];

    return uint32_t(int32_t(tuning8[string])) + uint32_t(base) + fret;
}
}  // namespace rsxrp
