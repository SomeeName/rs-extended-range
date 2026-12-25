// TF1 hooks 0x5B26B5 in the tuner camera pose 0x5B2680. EAX = guitar. The stock code sets BL = count - 1, the
// string at the edge opposite string 0. On a 7 or 8 string guitar the extra strings lie beyond string 0, so that
// edge stays string 5 and BL = min(count, 6) - 1. On a 5-string bass, string 4 is the low B next to string 0, so
// BL = 3. Without that the view sat too low and co-op cut off the D and G pegs. Resumes at 0x5B26BD.
// Light mid-hook, integer only. No later code reads the flags.
#include "features/tuner/hooks.h"
#include "model/instrument.h"
#include "platform/build.h"
#include "platform/midhook.h"
#include <cstdint>

using RsxrMid::Dword;

extern "C" __declspec(dllexport) uintptr_t g_rsxr_resume_TF1 = 0;

namespace {
constexpr uint8_t kEdgeStrings = 6;
}  // namespace

extern "C" __declspec(dllexport) void __cdecl Rsxr_Mid_TF1(RsxrMid::Context& c) {
    c.edx = Dword(c.eax + rsxr::kGuitarInfo);
    const auto* info = reinterpret_cast<const uint8_t*>(c.edx);
    const uint8_t count = info[rsxr::kInfoStrings];
    // On a 5-string bass the opposite edge stays the G, string 3.
    const uint8_t edge = rsxr::IsBassKind(info[rsxr::kInfoKind]) && count == 5 ? 4
                         : count > kEdgeStrings                                ? kEdgeStrings
                                                                               : count;

    c.ebx = (c.ebx & 0xFFFFFF00u) | static_cast<uint8_t>(edge - 1);
    c.jump = static_cast<uint32_t>(g_rsxr_resume_TF1);
}

// TF2 hooks 0x5B297F in the same pose, on the path of the overview offset table 0x12EFC68, after the camera's y
// along the neck ([ebp-0x24]) got its offset. ESI = tuner component, but Learn & Play uses EDI (CONFIRMED in both
// images). The stock framing fits six pegs, so the longer in-line headstock of a right-handed 7 or 8 string guitar
// lost its outer pegs off the left edge (CONFIRMED in game 2026-10-29). We pan the camera kPan units towards the tip.
// The same applies to a 5 or 6 string bass. Left-handed views have room. Full mode, the displaced FLD is replayed.
namespace {
constexpr float kPan = 6.0f;  // 6 shows the 8th peg and the high e letter with a margin
}  // namespace

extern "C" __declspec(dllexport) void __cdecl Rsxr_Mid_TF2(RsxrMid::Context& c) {
    const uint32_t component = RsxrBuild_Current() == RsxrBuild::LearnAndPlay ? c.edi : c.esi;
    const uint32_t guitar = Dword(component + rsxrtu::kGuitar);
    const uint32_t info = guitar ? Dword(guitar + rsxr::kGuitarInfo) : 0;
    if (!info) {
        return;
    }

    const auto* i = reinterpret_cast<const uint8_t*>(info);
    const bool guitarClass = !rsxr::IsBassKind(i[rsxr::kInfoKind]);
    const bool lefty = i[rsxr::kInfoLefty] != 0;

    const bool extended =
        guitarClass ? rsxr::IsExtendedGuitar(i[rsxr::kInfoStrings]) : rsxr::IsExtendedBass(i[rsxr::kInfoStrings]);

    if (!lefty && extended) {
        *reinterpret_cast<float*>(c.ebp - 0x24) -= kPan;
    }
}
