// Fits the finger marker barres to an extended neck's string gap. The stock clip ends at six guitar strings.
#include "features/frets/frets.h"
#include "features/publish/hooks.h"
#include "features/spacing/spacing.h"
#include "model/instrument.h"
#include "platform/seh.h"
#include <windows.h>

namespace {
constexpr float kGuitarGap = 1.608f;  // the stock string gaps (features/spacing)
constexpr float kBassGap = 2.68f;
constexpr float kClipGap = 1.608f;  // the barre clip at its end spans five guitar gaps (8.04, the stock neck width)

// The neck's string gap of an extended instrument, from owner +0x6C, or 0 otherwise.
float ExtendedGap(const uint8_t* owner) {
    const uint8_t* player = owner ? *reinterpret_cast<const uint8_t* const*>(owner + 0x6C) : nullptr;
    const uint8_t* guitar = player ? *reinterpret_cast<const uint8_t* const*>(player + rsxr::kSessionGuitar) : nullptr;
    const uint8_t* info = rsxr::GuitarInfo(guitar);

    if (!info) {
        return 0.0f;
    }

    const bool bass = rsxr::IsBassKind(info[rsxr::kInfoKind]);

    if (info[rsxr::kInfoStrings] <= (bass ? 4 : 6)) {
        return 0.0f;
    }

    return (bass ? kBassGap : kGuitarGap) * RsxrSpacing_Factor(info);
}

void BarreFit(const uint8_t* owner, uint8_t* const* marker, float* duration) {
    const float gap = ExtendedGap(owner);

    if (!(gap > 0.0f)) {
        return;
    }

    const int span = *reinterpret_cast<const int*>(reinterpret_cast<const uint8_t*>(marker) + 0x1C);

    *duration *= rsxrpubgrid::BarreClipScale(span, gap, kClipGap);

    const float k = rsxrpubgrid::BarreEntityScale(span, gap, kClipGap);

    for (int i = 1; i <= 2; ++i) {
        RsxrFrets_SetScale(marker[i], k);
    }
}
}  // namespace

// Called from the marker update 0x58C690 when the span changed. Marker +0x4 and +0x8 are the capsules, +0x1C the span.
// On an extended instrument the clip is seeked to the barre's real length, and the capsule grows past the clip's end.
extern "C" void __cdecl RsxrPublish_BarreFit(const uint8_t* owner, uint8_t* marker, float* duration) {
    __try {
        if (owner && marker && duration) {
            BarreFit(owner, reinterpret_cast<uint8_t* const*>(marker), duration);
        }
    } __except (Rsxr_FaultFilter(GetExceptionCode())) {
    }
}
