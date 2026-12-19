// The extended-column checks of the anchor post-processing (nslot.h, hooks_anchor.cpp, issue #596) and of the
// fret-number pass in SNG_Song_PostProcessNotes (issue #601).
#include "features/nslot/nslot.h"

namespace {
constexpr int8_t kNoSlide = -1;  // Tech default, the stock 0xFF byte
}  // namespace

namespace rsxrns {

bool AnchorUnpitchedSlide(const rsxrext::Block& block, uint32_t chord, int32_t chordNotes) {
    const int columns = block.Columns();

    if (!block.hasChordNotes || chordNotes < 0 ||
        (static_cast<size_t>(chordNotes) + 1) * static_cast<size_t>(columns) > block.tech.size()) {
        return false;
    }

    for (int col = 0; col < columns; ++col) {
        int fret = -1, finger = -1;
        if (!block.TemplateColumn(chord, block.strings[col], &fret, &finger)) {
            continue;
        }

        const rsxrext::Tech& t = block.tech[static_cast<size_t>(chordNotes) * columns + col];
        if (t.slideUnpitchTo != kNoSlide && t.slideTo == kNoSlide) {
            return true;
        }
    }

    return false;
}

bool AnchorFretted(const rsxrext::Block& block, uint32_t chord, int capo) {
    for (const int string : block.strings) {
        int fret = -1, finger = -1;
        if (block.TemplateColumn(chord, string, &fret, &finger) && fret != capo) {
            return true;
        }
    }

    return false;
}

FretLabelColumns FretLabelExtended(const rsxrext::Block& block, uint32_t chord, int capo, int fret) {
    FretLabelColumns out;

    for (const int string : block.strings) {
        int f = -1, finger = -1;
        if (!block.TemplateColumn(chord, string, &f, &finger)) {
            continue;
        }

        // The stock frets were already rewritten by the capo rule at 0x55B4A2 (a fret equal to the capo becomes 0).
        if (f == capo) {
            f = 0;
        }

        out.maxFret = f > out.maxFret ? f : out.maxFret;
        out.usesFret = out.usesFret || f == fret;
    }

    return out;
}

}  // namespace rsxrns
