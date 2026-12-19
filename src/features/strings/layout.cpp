// The native GuitarStrings / InstrumentInfo layout (strings.h): values in, values out.
#include "features/strings/strings.h"
#include "model/instrument.h"
#include "model/slots.h"
#include "model/switches.h"
#include "platform/safecopy.h"
#include <cstring>

using namespace rsxrgs;

// Called from mid-hooks (no SEH frame) with the game's pointers: both reads are guarded, a fault means "not native".
bool rsxrgs::IsNative(const uint8_t* gs) {
    uint16_t marker = 0;
    uint32_t magic = 0;

    return gs && Rsxr_SafeCopy(&marker, gs + kMarkerOff, sizeof marker) && marker == kMarker &&
           Rsxr_SafeCopy(&magic, gs + kMagicOff, sizeof magic) && magic == kMagic;
}

void rsxrgs::InitTail(uint8_t* gs, uint8_t* guitar, uint8_t* info, uint8_t* const extraMain[2],
                      uint8_t* const extraGhost[2]) {
    for (int s = 0; s < kStock; ++s) {
        UncheckedField<uint8_t*>(gs, kMain + 4 * s) = UncheckedRead<uint8_t*>(gs, 0x04 + 4 * s);
        UncheckedField<uint8_t*>(gs, kGhost + 4 * s) = UncheckedRead<uint8_t*>(gs, 0x1C + 4 * s);
    }

    for (int i = 0; i < 2; ++i) {
        UncheckedField<uint8_t*>(gs, kMain + 4 * (kStock + i)) = extraMain[i];
        UncheckedField<uint8_t*>(gs, kGhost + 4 * (kStock + i)) = extraGhost[i];
    }

    std::memset(gs + kGlow, 0, 4 * kCapacity);
    UncheckedField<uint8_t>(gs, kTailUnwanted) = 0;
    UncheckedField<uint8_t>(gs, kTailLoadGen) = 0;
    UncheckedField<uint8_t>(gs, kTailCulledGen) = 0;
    bool complete = true;

    for (int i = 0; i < 2; ++i) {
        complete = complete && extraMain[i] && extraGhost[i];
    }

    UncheckedField<uint8_t>(gs, kTailComplete) = complete ? 1 : 0;
    UncheckedField<uint8_t*>(gs, kGuitar) = guitar;
    UncheckedField<uint8_t*>(gs, kInfo) = info;
    UncheckedField<uint16_t>(gs, kMarkerOff) = kMarker;
    UncheckedField<uint32_t>(gs, kMagicOff) = kMagic;
}

void rsxrgs::RefreshCounts(uint8_t* info) {
    const uint8_t stock = UncheckedRead<uint8_t>(info, rsxr::kInfoStrings);

    if (g_rsxr_publish_ports) {
        // C-lite: +B is the count the guitar was BUILT with (4 bass, 6, 7 or 8) and stays so; the
        // capacity of 8 string objects is preloaded for every guitar, the active count is the build count.
        // A bass (+0 = 2; 4, or 5 / 6 extended) loads and shows exactly its build count: its attach points end there.
        if (rsxr::IsBassKind(UncheckedRead<uint8_t>(info, rsxr::kInfoKind))) {
            const uint8_t n = uint8_t(rsxr::ClampStrings(true, stock));

            UncheckedField<uint8_t>(info, kInfoLoaded) = UncheckedField<uint8_t>(info, kInfoActive) = n;

            // perStringMode (+20h + 4 * string, the bend direction) of the added strings: a stock bass never sets
            // entries 4 / 5, so the low B bent the wrong way. The low B bends like the E next to it, the high C like
            // the G (rsxr::kBassNeighbour).
            for (int s = int(rsxr::StockStrings(true)); s < n; ++s) {
                UncheckedField<uint32_t>(info, kInfoStringMode + 4 * s) =
                    UncheckedRead<uint32_t>(info, kInfoStringMode + 4 * rsxr::kBassNeighbour[s]);
            }

            return;
        }

        UncheckedField<uint8_t>(info, kInfoLoaded) = stock == 4 ? 4 : uint8_t(rsxr::MaxSlots(false));
        UncheckedField<uint8_t>(info, kInfoActive) = stock == 4 ? 4 : uint8_t(rsxr::ClampStrings(false, stock));
        // The native tail's modes of the extra strings (mode[6] at +38h and up) would be a mode no stock string has
        // when zero: mirror string 0's (the BD1-BD4 hooks do the same; HYPOTHESIS: no unguarded reader found, this
        // keeps any such reader on a valid stock value). Once, when the guitar's info is first refreshed.
        constexpr uint32_t kExtraModes = kInfoStringMode + 4 * rsxr::kStockGuitarStrings;
        bool unset = stock != rsxr::kStockBassStrings;

        for (uint32_t s = rsxr::kStockGuitarStrings; unset && s < rsxr::kStringCapacity; ++s) {
            unset = !UncheckedRead<uint32_t>(info, kInfoStringMode + 4 * s);
        }

        for (uint32_t at = kExtraModes; unset && at < kInfoActive; at += 4) {
            UncheckedField<uint32_t>(info, at) = UncheckedRead<uint32_t>(info, kInfoStringMode);
        }

        return;
    }

    // Without the publication ports nothing is added: the guitar loads the count it was built with.
    uint8_t loaded = stock;

    if (loaded > kCapacity) {
        loaded = kCapacity;
    }
    uint8_t active = UncheckedRead<uint8_t>(info, kInfoActive);
    const uint8_t lo = stock < loaded ? stock : loaded;

    if (active < lo) {
        active = lo;
    }
    if (active > loaded) {
        active = loaded;
    }
    UncheckedField<uint8_t>(info, kInfoLoaded) = loaded;
    UncheckedField<uint8_t>(info, kInfoActive) = active;
}
