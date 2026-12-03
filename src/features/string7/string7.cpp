// The SNG section-mask back-fill of strings 6 and 7 (N13, string7.h). Values in, values out.
#include "features/string7/string7.h"

int RsxrString7_BackfillBit(uint8_t* sections, int count, uint32_t level, uint8_t bit, int* added) {
    int lit = 0;

    if (added) {
        *added = 0;
    }
    if (!sections || count <= 0 || level >= 32) {
        return 0;
    }

    for (int i = count - 1; i > 0; --i) {
        uint8_t& cur = sections[i * 0x58 + 0x34 + level];
        uint8_t& prev = sections[(i - 1) * 0x58 + 0x34 + level];

        if ((cur & bit) && !(prev & bit)) {
            prev = uint8_t(prev | bit);
            if (added) {
                *added += 1;
            }
            --i;
        }
    }

    for (int i = 0; i < count; ++i) {
        lit += (sections[i * 0x58 + 0x34 + level] & bit) ? 1 : 0;
    }

    return lit;
}
