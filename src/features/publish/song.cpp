// The lowest open note of a guitar song.
#include "features/pitch/pitch.h"
#include "features/publish/publish.h"
#include "model/slots.h"

int rsxrpubstate::Lowest(const int16_t t[8], unsigned n) {
    if (!n || n > rsxr::kStringCapacity) {
        n = rsxr::kStockGuitarStrings;
    }

    int low = g_rsxr_pitch_gbase[0] + t[0];

    for (unsigned s = 1; s < n; ++s) {
        const int pitch = g_rsxr_pitch_gbase[s] + t[s];

        if (pitch < low) {
            low = pitch;
        }
    }

    return low;
}
