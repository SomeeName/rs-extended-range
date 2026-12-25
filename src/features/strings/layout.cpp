// The native GuitarStrings and InstrumentInfo layout.
#include "features/strings/strings.h"
#include "model/instrument.h"
#include "model/slots.h"
#include "model/switches.h"
#include "platform/safecopy.h"
#include <algorithm>
#include <cstring>

using namespace rsxrgs;

// Called from mid-hooks without an SEH frame, so both reads are guarded. A fault means not native.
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
    UncheckedField<uint8_t>(gs, kTailShown) = 0;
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
        // C-lite. +0x0B is the build count, 4 to 6 for a bass and 6 to 8 for a guitar, and stays so. A guitar
        // preloads all 8 string objects and shows its build count. A bass loads and shows exactly its build count.
        if (rsxr::IsBassKind(UncheckedRead<uint8_t>(info, rsxr::kInfoKind))) {
            const uint8_t n = uint8_t(rsxr::ClampStrings(true, stock));

            UncheckedField<uint8_t>(info, kInfoLoaded) = UncheckedField<uint8_t>(info, kInfoActive) = n;

            // perStringMode (+0x20 + 4 * string) is the bend direction. A stock bass never sets entries 4 and 5, so
            // the low B bent the wrong way. The low B bends like the E, the high C like the G.
            for (int s = int(rsxr::StockStrings(true)); s < n; ++s) {
                UncheckedField<uint32_t>(info, kInfoStringMode + 4 * s) =
                    UncheckedRead<uint32_t>(info, kInfoStringMode + 4 * rsxr::kBassNeighbour[s]);
            }

            return;
        }

        UncheckedField<uint8_t>(info, kInfoLoaded) = stock == 4 ? 4 : uint8_t(rsxr::MaxSlots(false));
        UncheckedField<uint8_t>(info, kInfoActive) = stock == 4 ? 4 : uint8_t(rsxr::ClampStrings(false, stock));
        // A zero mode for the extra strings (+0x38 and up) would be one no stock string has, so mirror string 0's.
        // HYPOTHESIS: no unguarded reader found, this keeps any reader on a valid value. Once per guitar info.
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

    // Without the publication ports the guitar loads and shows the count it was built with.
    const uint8_t count = std::min(stock, uint8_t(kCapacity));

    UncheckedField<uint8_t>(info, kInfoLoaded) = UncheckedField<uint8_t>(info, kInfoActive) = count;
}
