#include "features/tuner/tuner.h"
#include "model/instrument.h"
#include "model/tuning.h"

// The tuner's pure rules (tests/tuner): the wrong-instrument threshold and the native session's string order.

int rsxrtuner::WrongThreshold(int lowestOpen) {
    return lowestOpen - 1 < kStockWrongThreshold ? lowestOpen - 1 : kStockWrongThreshold;
}

int rsxrtuner::ToleranceBase(int string) {
    return rsxr::kGuitarOpenMidi[unsigned(string) & 7];  // the strings are 0..7 (the native session's count)
}

bool rsxrtuner::ExtrasDiffer(const ExtraKey target[4], const ExtraKey profile[4]) {
    for (int k = 0; k < 4; ++k) {
        if (target[k].has && (!profile[k].has || profile[k].offset != target[k].offset)) {
            return true;
        }
    }

    return false;
}

void rsxrtu::Order(int n, uint8_t out[8], bool bass) {
    for (int i = 0; i < 8; ++i) {
        out[i] = uint8_t(i);
    }

    if (bass && rsxr::IsExtendedBass(n)) {
        static constexpr uint8_t kBass[8] = {4, 0, 1, 2, 3, 5, 6, 7};

        for (int i = 0; i < 8; ++i) {
            out[i] = kBass[i];
        }

        return;
    }

    if (n <= 6) {
        return;
    }

    int k = 0;

    for (int s = n - 1; s >= 6; --s) {
        out[k++] = uint8_t(s);
    }

    for (int s = 0; s < 6; ++s) {
        out[k++] = uint8_t(s);
    }
}

int rsxrtu::Step(const uint8_t* order, int n, int cur, int dir) {
    if (n < 1 || n > 8) {
        return -1;
    }

    for (int r = 0; r < n; ++r) {
        if (order[r] == cur) {
            const int to = r + dir;

            return to >= 0 && to < n ? order[to] : -1;
        }
    }

    return -1;
}

void rsxrtu::Targets(const int* offs, const int extra[2], int open[8], int off[8]) {
    for (int s = 0; s < 8; ++s) {
        off[s] = s < 6 ? offs[s] : extra[s - 6];
        open[s] = rsxr::kGuitarOpenMidi[s] + off[s];
    }
}

const char* rsxrtu::NoteName(int midi) {
    static const char* const kNames[12] = {"C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B"};

    return kNames[((midi % 12) + 12) % 12];
}
