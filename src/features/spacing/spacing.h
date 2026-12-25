#pragma once
#include <cstdint>

// String spacing of extended instruments, the distance between neighboring strings in world units. 0 is the stock
// spacing, 1.608 on guitar and 2.680 on bass. A stock 4-string bass and 6-string guitar are both 8.04 wide, while
// a 6-string bass at stock spacing is 13.4 wide.
//
// Every string position comes from Rnd_GetStringAttachPoint 0x594530 (CONFIRMED callers 0x594DC8, 0x594F36,
// 0x59A5E9). Its entry hook PUBGA answers with RsxrGs_AttachSpaced, which scales the stock point about the center
// of the stock rows. Fret bars, highway floor, chord frames and fret glow are stock geometry, so their code scales them
// by RsxrSpacing_Factor.

struct RsxrSetTable;
struct RsxrUiTable;

namespace rsxrspacing {
constexpr float kMin = 0.1f;  // smallest spacing other than 0
constexpr float kMax = 4.0f;

// The spacing setting of an extended instrument, 0 = stock. bass means InstrumentInfo +0 == 2 and count is the
// build count at +0x0B.
inline float Target(const float set[4], bool bass, uint32_t count) {
    if (bass) {
        return count == 5 ? set[0] : count == 6 ? set[1] : 0.0f;
    }

    return count == 7 ? set[2] : count == 8 ? set[3] : 0.0f;
}

inline float OrStock(float v) {
    return v >= kMin ? v : 0.0f;
}

// p' = c + k (p - c).
inline void Scale(const float c[3], float k, float p[3]) {
    for (int i = 0; i < 3; ++i) {
        p[i] = c[i] + k * (p[i] - c[i]);
    }
}

// Parses an ini value. Empty or below kMin is stock (0). Returns false for text that isn't a number.
bool Parse(const wchar_t* text, float* out);
}  // namespace rsxrspacing

extern "C" {
// bass5, bass6, guitar7, guitar8. Read when the instrument is built.
__declspec(dllexport) extern float g_rsxr_spacing[4];
}

// The factor an InstrumentInfo's attach points were scaled by, new over stock spacing. Recorded at the build and
// read by the neck geometry, the barre markers and the headstock, which narrows its frame so its strings meet the neck
// strings at the nut.
void RsxrSpacing_Record(const uint8_t* info, float k);
float RsxrSpacing_Factor(const uint8_t* info);
// Resets a recorded info to 1 for a stock build. Does nothing if there's no entry.
void RsxrSpacing_Forget(const uint8_t* info);

extern const RsxrSetTable kRsxrSpacingSettings;
extern const RsxrUiTable kRsxrSpacingUi;
