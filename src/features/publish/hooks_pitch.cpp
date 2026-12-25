// The guarded pitch readers PUBNL, PUBAN and PUBAC as native copies, their call-ins, and the PUBZ0-PUBZ6 sites.
#include "features/nslot/nslot.h"
#include "features/pitch/pitch.h"
#include "features/publish/hooks.h"
#include "model/instrument.h"
#include "platform/build.h"
#include "platform/fncopy.h"
#include "platform/log.h"
#include "platform/midhook.h"
#include "platform/patch.h"
#include <windows.h>
#include <climits>
#include <cstring>
#include <iterator>

extern "C" {
#define PAIR(id)                                                                                                       \
    __declspec(dllexport) uintptr_t g_rsxr_pitchcopy_##id = 0;                                                         \
    __declspec(dllexport) uintptr_t g_rsxr_pitchtramp_##id = 0;
PAIR(PUBNL)
PAIR(PUBAN)
PAIR(PUBAC)
#undef PAIR
}

namespace {
struct PitchRel {
    unsigned off;
    uintptr_t target;
    RsxrMid::CallIn* callin = nullptr;  // a call-in entry (hooks_callin.cpp) instead of target
};

// A rel target the generated table marks for the expected-pitch call entry built at run time (g_tailPitchCall).
constexpr uintptr_t kTailPitchCall = 1;

struct PitchSpec {
    const char* id;
    uintptr_t va;
    unsigned stockLen, hash, entry;
    const RsxrCodePiece* pieces;  // the copy from the live stock function and our bytes (platform/fncopy.h)
    unsigned nPieces;
    const unsigned char* ours;
    unsigned nOurs, len;
    const PitchRel* rels;
    unsigned nrels;
};

#include "features/publish/publish_pitch.generated.h"

using rsxrpubhooks::Pair;
using rsxrpubhooks::UncheckedRead;

// The detector of a pitch reader's object. A matcher holds it at +4. A tracker holds it at +4 of the detect-input
// object at tracker+0x4C19C, CONFIRMED at 0x875430. That object holds the matcher at +8.
uint8_t* Detector(uint8_t* object, unsigned kind) {
    if (!object) {
        return nullptr;
    }

    if (kind) {
        object = UncheckedRead<uint8_t*>(object, rsxrpubhooks::kTrackerInput);
        if (!object) {
            return nullptr;
        }
    }

    return UncheckedRead<uint8_t*>(object, rsxr::kMatcherDetector);
}

bool Eligible(uint8_t* d) {
    if (!g_rsxr_publish_ports || !RsxrPitch_Tailed(d, rsxrp::kTailDetector)) {
        return false;
    }

    const unsigned n = UncheckedRead<unsigned>(d, rsxrp::kDetCount);

    return n >= 6 && n <= 8 && !rsxr::IsBassKind(UncheckedRead<int>(d, rsxr::kDetInstrument));
}

const Pair pairs[] = {{&g_rsxr_pitchcopy_PUBNL, &g_rsxr_pitchtramp_PUBNL},
                      {&g_rsxr_pitchcopy_PUBAN, &g_rsxr_pitchtramp_PUBAN},
                      {&g_rsxr_pitchcopy_PUBAC, &g_rsxr_pitchtramp_PUBAC}};

void Relative(unsigned char* p, uintptr_t target) {
    int32_t r = int32_t(target - reinterpret_cast<uintptr_t>(p + 4));

    std::memcpy(p, &r, 4);
}

// The expected pitch 0x873F80 computes, over an eight-entry tuning. ECX is the tuning, EDX the instrument, ESI the
// string, [esp+4] the fret. Returns EAX = pitch and EDX = instrument - 2 as stock does. A null tuning gives 0.
void TailPitch(RsxrMid::Context& c, const int16_t* tuning8) {
    if (!tuning8) {
        RsxrMid::Return(c, 0);
        return;
    }

    const uint32_t instrument = c.edx;

    c.edx = instrument - 2;
    RsxrMid::Return(c, rsxrp::ExpectedPitch8(tuning8, instrument, c.esi, RsxrMid::Dword(c.esp + 4)));
}

RsxrMid::Hook g_tailPitchCall;
}  // namespace

extern "C" {
// The PUBAN copy's call of 0x873F80, which passes the detector's tuning8 tail +0x13B8 in ECX. Light.
__declspec(dllexport) void __cdecl Rsxr_Mid_PubTailPitch(RsxrMid::Context& c) {
    TailPitch(c, RsxrMid::Ptr<const int16_t>(c.ecx));
}

// PUBZ0-PUBZ6 are the calls and tail jumps of 0x873F80 with the all-zero standard tuning 0x1199D2C in ECX. At each
// one [esp] is the return address and [esp+4] the fret. With the ports, guitar strings 6/7 get the pitch over the
// eight-entry zero tuning g_rsxr_publish_zero8, and everything else runs the stock function. ECX keeps the caller's
// pointer. CONFIRMED dead at all 7 continuations. PUBZ0 returns, PUBZ1-3 are tail jumps of 0x48DC00 whose caller
// 0x77EA61 never reads ECX, PUBZ4 and PUBZ6 rewrite ECX, and PUBZ5 pops it. Light, integer only.
__declspec(dllexport) uintptr_t g_rsxr_target_PUBZ0 = 0, g_rsxr_target_PUBZ4 = 0, g_rsxr_target_PUBZ5 = 0,
                                g_rsxr_target_PUBZ6 = 0;

__declspec(dllexport) void __cdecl Rsxr_Mid_PUBZ(RsxrMid::Context& c) {
    if (!g_rsxr_publish_ports || c.esi < 6 || c.esi > 7 || c.edx == 2) {
        return;
    }

    TailPitch(c, g_rsxr_publish_zero8);
}
}

extern "C" {
__declspec(dllexport) const int16_t g_rsxr_publish_zero8[8] = {};
}

namespace {
// The light call entry of the PUBAN copy's expected-pitch call at `call` (E8 rel32, its callee 0x873F80 never runs).
uintptr_t TailPitchEntry(const unsigned char* call) {
    if (!g_tailPitchCall.Entry()) {
        constexpr RsxrVA kExpectedPitch{0x873F80};
        const uintptr_t site = reinterpret_cast<uintptr_t>(call);
        uint8_t bytes[5];

        Rsxr_EncodeBranch(bytes, 0xe8, site, kExpectedPitch);
        if (!g_tailPitchCall.PrepareCall(site, bytes, 5, &Rsxr_Mid_PubTailPitch, RsxrMid::Mode::Light)) {
            return 0;
        }
    }

    return g_tailPitchCall.Entry();
}
}  // namespace

bool RsxrPublishPitch_BuildCopies() {
    // Dedicated builder, because the stack and branch edits vary in length and the 3 KB matcher does not fit fncopy's
    // 0x800 buffer. The stock bytes are checked against the hash first.
    static_assert(std::size(kPitchSpecs) == std::size(pairs), "one copy pair per pitch reader");

    for (size_t k = 0; k < std::size(kPitchSpecs); ++k) {
        const auto& s = kPitchSpecs[k];

        const RsxrCodeLp* lp = nullptr;
        const uintptr_t stock = RsxrCode_Stock(s.id, s.va, s.stockLen, s.hash, s.nrels, &lp);

        if (!stock) {
            RsxrLog("native_publish: pitch reader %s bytes differ", s.id);
            return false;
        }

        auto p = static_cast<unsigned char*>(
            VirtualAlloc(nullptr, s.len + s.entry + 5, MEM_COMMIT | MEM_RESERVE, PAGE_EXECUTE_READWRITE));
        if (!p) {
            return false;
        }

        if (!RsxrCode_Assemble(stock, s.stockLen, s.pieces, s.nPieces, s.ours, s.nOurs, p, s.len)) {
            RsxrLog("native_publish: pitch reader %s pieces do not fit", s.id);
            VirtualFree(p, 0, MEM_RELEASE);
            return false;
        }

        RsxrCode_PatchLp(lp, p, s.len);

        for (unsigned r = 0; r < s.nrels; ++r) {
            uintptr_t target = s.rels[r].callin ? 0 : RsxrCode_Target(lp, r, s.rels[r].target);

            if (s.rels[r].callin && !(target = s.rels[r].callin->Entry())) {
                RsxrLog("native_publish: pitch reader %s: no call-in entry", s.id);
                VirtualFree(p, 0, MEM_RELEASE);
                return false;
            }

            if (target == kTailPitchCall && !(target = TailPitchEntry(p + s.rels[r].off - 1))) {
                RsxrLog("native_publish: pitch reader %s: no expected-pitch entry", s.id);
                VirtualFree(p, 0, MEM_RELEASE);
                return false;
            }

            Relative(p + s.rels[r].off, target);
        }

        auto t = p + s.len;

        std::memcpy(t, reinterpret_cast<void*>(stock), s.entry);
        Rsxr_EncodeBranch(t + s.entry, 0xe9, reinterpret_cast<uintptr_t>(t + s.entry), stock + s.entry);
        FlushInstructionCache(GetCurrentProcess(), p, s.len + s.entry + 5);
        *pairs[k].copy = reinterpret_cast<uintptr_t>(p);
        *pairs[k].tramp = reinterpret_cast<uintptr_t>(t);
    }

    return true;
}

extern "C" uintptr_t __cdecl RsxrPublishPitch_Target(unsigned kind, uint8_t* object) {
    if (kind >= 3) {
        return 0;
    }

    return *pairs[kind].copy && Eligible(Detector(object, kind)) ? *pairs[kind].copy : *pairs[kind].tramp;
}

extern "C" void __cdecl RsxrPublishPitch_ChordTail(int32_t* out, const uint8_t* tpl, const uint8_t* tracker) {
    const uint8_t* t8 = tpl ? RsxrNs_AsT8(tpl) : nullptr;
    auto det = Detector(const_cast<uint8_t*>(tracker), 1);
    const unsigned n = det ? UncheckedRead<unsigned>(det, rsxrp::kDetCount) : 6;

    for (unsigned s = 6; s < 8; ++s) {
        out[s] = t8 && s < n ? UncheckedRead<int32_t>(t8, rsxrns::kT8Midi + 4 * s) : -1;
    }
}
