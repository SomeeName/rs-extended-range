// The ports' prerequisites and the played-note classification over the published count.
#include "features/publish/publish.h"
#include "features/pitch/pitch.h"
#include "model/slots.h"
#include <cstring>

namespace rsxrpub {
unsigned Missing(unsigned mask) {
    return kPrerequisites & ~mask;
}

bool PortsEnabled(bool requested, unsigned mask) {
    return requested && Missing(mask) == 0;
}

int Classify(uint8_t* r, const int16_t* t, unsigned n, int midi, int initial) {
    if (!r || !t || n < rsxr::kStockGuitarStrings || n > rsxr::kMaxGuitarSlots) {
        return initial;
    }

    const unsigned original = r[0xC0];
    const int fret = r[0xC1];

    for (unsigned s = 0; s < n; ++s) {
        if (s == original) {
            continue;
        }

        // Unsigned arithmetic reproduces the game's 32-bit ADD/SUB, including wrap.
        const uint32_t expected = uint32_t(g_rsxr_pitch_gbase[s]) + uint32_t(int(t[s])) + uint32_t(fret);
        const int32_t delta = int32_t(uint32_t(midi) - expected);
        const int32_t distance = delta < 0 ? int32_t(0u - uint32_t(delta)) : delta;

        if (distance <= 2) {  // signed abs(INT32_MIN) wraps just like CDQ/XOR/SUB in the game
            const int string = int(s);
            const int f = delta == 0 ? fret : int32_t(uint32_t(fret) + uint32_t(delta));
            const int clamped = f < 0 ? 0 : f;

            std::memcpy(r + 0x18, &string, 4);
            std::memcpy(r + 0x14, &clamped, 4);
            return delta == 0 ? 2 : 1;
        }

        if (initial != 7) {
            break;
        }
    }

    return initial;
}
}  // namespace rsxrpub
