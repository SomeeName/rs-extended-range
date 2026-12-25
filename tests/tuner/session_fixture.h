#pragma once
// A tuner session with its guitar, laid out like the game's objects.
#include "bytes.h"
#include "features/colours/colours.h"
#include "features/fretgrid/fretgrid.h"
#include "features/strings/strings.h"
#include "features/tuner/hooks.h"
#include "features/tuner/tuner.h"
#include "model/instrument.h"
#include "testutil.h"
#include <cstdint>

namespace rsxrtest {
struct Objects {
    uint8_t session[0x278]{}, action[0x3B0]{}, guitar[0x38]{}, owner[0x38]{};
    uint8_t strings[rsxrgs::kGsSize]{}, info[rsxrgs::kInfoSize]{};

    Objects() {
        Put(session, rsxrtu::kGuitar, guitar);
        Put(action, rsxr::kSessionGuitar, guitar);
        Put(guitar, rsxr::kGuitarStrings, strings);
        Put(guitar, rsxr::kGuitarInfo, info);
        Put(strings, 0, owner);
        Put(owner, rsxr::kGuitarInfo, info);
        Put(strings, rsxrgs::kInfo, info);
        Put(strings, rsxrgs::kGuitar, guitar);
        Put(strings, rsxrgs::kMarkerOff, rsxrgs::kMarker);
        Put(strings, rsxrgs::kMagicOff, rsxrgs::kMagic);
        Put(info, rsxrgs::kInfoMagicOff, rsxrgs::kInfoMagic);
        info[rsxrgs::kInfoActive] = 7;
        info[rsxrgs::kInfoLoaded] = 7;

        for (int s = 0; s < 8; ++s) {
            Put(strings, rsxrgs::kMain + 4 * s, guitar);
        }
    }
};

struct Switches {
    rsxrtest::Restore<uintptr_t> tuner{g_rsxr_native_tuner}, strings{g_rsxr_native_strings},
        fretgrid{g_rsxr_native_fretgrid}, colours{g_rsxr_native_colours}, row{g_rsxr_fg_row};

    Switches() { g_rsxr_fg_row = rsxrfg::kRowNative; }  // the deferred FretGrid layout is written
};

struct Session {
    uint8_t b[rsxrtu::kSessionSize]{};

    Session() {
        g_rsxr_native_tuner = 1;

        for (int s = 0; s < 6; ++s) {
            reinterpret_cast<int32_t*>(b + rsxrtu::kStockOpen)[s] = 40 + 5 * s;
            reinterpret_cast<uint32_t*>(b + rsxrtu::kStockLetters)[2 * s] = 0x1000 + s;
            reinterpret_cast<uint32_t*>(b + rsxrtu::kStockLetters)[2 * s + 1] = 0x2000 + s;
            reinterpret_cast<uint32_t*>(b + rsxrtu::kStockPicks)[s] = 0x3000 + s;
            reinterpret_cast<int32_t*>(b + rsxrtu::kStockLast)[s] = s;
        }

        RsxrTuner8_InitSession(b);
    }

    ~Session() { RsxrTuner8_FreeSessionSize(b); }

    template <class T>
    T& at(uint32_t off) {
        return *reinterpret_cast<T*>(b + off);
    }
};
}  // namespace rsxrtest
