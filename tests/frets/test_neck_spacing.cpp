// The fret bars, highway floor, camera, chord frame and fret glow of each instrument in the game's own geometry.
// The default spacing is pinned to fixed values, and every other [neck] spacing_* must keep the same proportions.
#include "bytes.h"
#include "executable.h"
#include "features/frets/frets.h"
#include "features/frets/hooks.h"
#include "features/scene/scene.h"
#include "features/spacing/spacing.h"
#include "model/instrument.h"
#include "model/slots.h"
#include "platform/midhook.h"
#include "test.h"
#include "testutil.h"
#include <algorithm>
#include <cmath>
#include <cstring>
#include <vector>

namespace {
using rsxrtest::Get;
using rsxrtest::Put;

constexpr float kGuitarGap = 1.608f, kBassGap = 2.68f, kFloorZ = -5.99f, kTopZ = 6.532f, kWorldZ = 100.0f;
constexpr uint32_t kGlowEnds[] = {0x10u, 0x1Cu, 0x28u, 0x34u};
constexpr uint32_t kGlowPieces[] = {0x6Cu, 0x70u, 0x74u, 0x78u, 0x7Cu};

float g_scale;

void __cdecl SetPos(uint8_t* entity, const float* p) {
    std::memcpy(entity, p, 3 * sizeof(float));
}

constexpr float kTolerance = 1e-4f;  // kWorldZ costs the values their last digits

// Everything the mod places across the strings, in z relative to the guitar.
struct Placed {
    float floor, camera, barLo, barHi, frameLo, frameHi, glowLo, glowHi, glowScale;
};

// A guitar as the game builds it, strings across z. Bar 0 spans kFloorZ..kTopZ in both string orders.
struct Rig {
    rsxrtest::Restore<uintptr_t> pos{g_rsxr_fn_setpos}, scale{g_rsxr_fn_setscale};
    // Entity_SetScale: `fld [esp+4]; fstp [g_scale]; ret`
    rsxrtest::Executable setScale{0xD9, 0x44, 0x24, 0x04, 0xD9, 0x1D, 0, 0, 0, 0, 0xC3};
    alignas(4) uint8_t guitar[0x40] = {}, info[0x10] = {}, strings[12] = {}, o0[0x20] = {}, o1[0x20] = {};
    alignas(4) uint8_t entity[12] = {}, glow[0x14] = {}, fx[0x80] = {};
    std::vector<uint8_t> grid = std::vector<uint8_t>(rsxrfrets::kBars + 2 * rsxrfrets::kBarStride);
    std::vector<uint8_t> player = std::vector<uint8_t>(rsxr::kSessionGuitar + 4);
    bool bass;
    int count;
    float gap, string0;  // between neighbouring strings, towards string 0

    Rig(bool isBass, int strings_, bool inverted, float spacing) : bass(isBass), count(strings_) {
        const float stock = bass ? kBassGap : kGuitarGap, side = inverted ? -1.0f : 1.0f;
        const float k = spacing > 0.0f ? spacing / stock : 1.0f, rows = bass ? 3.0f : 5.0f;
        float* const target = &g_scale;

        std::memcpy(setScale.p + 6, &target, sizeof target);
        g_rsxr_fn_setpos = uintptr_t(&SetPos);
        g_rsxr_fn_setscale = uintptr_t(setScale.p);
        gap = side * stock * k;
        string0 = 0.5f * rows * gap;
        info[rsxr::kInfoKind] = bass ? 2 : 1;
        info[rsxr::kInfoStrings] = uint8_t(count);
        info[rsxr::kInfoFretBars] = 1;
        Put(guitar, rsxr::kGuitarInfo, info);
        Put(guitar, rsxr::kGuitarStrings, strings);
        Put(guitar, rsxr::kGuitarGrid, grid.data());
        Put(grid.data(), 0, guitar);
        Put(strings, 4, o0);
        Put(strings, 8, o1);
        Put(o0, 0x10, string0);
        Put(o1, 0x10, string0 - gap);
        Put(o0, 0x1C, string0 + kWorldZ);
        Put(o1, 0x1C, string0 - gap + kWorldZ);

        for (int f = 0; f < 2; ++f) {
            uint8_t* bar = Bar(f);

            bar[0] = 1;
            Put(bar, rsxrfrets::kBarALocal + 8, kTopZ);
            Put(bar, rsxrfrets::kBarBLocal + 8, kFloorZ);
            Put(bar, rsxrfrets::kBarAWorld + 8, kTopZ + kWorldZ);
            Put(bar, rsxrfrets::kBarBWorld + 8, kFloorZ + kWorldZ);
        }

        Put(Bar(0), rsxrfrets::kBarEntity, entity);
        Put(player.data(), rsxr::kSessionGuitar, guitar);
        if (spacing > 0.0f) {
            RsxrSpacing_Record(info, k);
        }
    }

    ~Rig() {
        RsxrSpacing_Forget(info);
        RsxrFrets_ResetLog();
        RsxrFrets_Forget(guitar);
    }

    Rig(const Rig&) = delete;
    Rig& operator=(const Rig&) = delete;

    uint8_t* Bar(int f) { return grid.data() + rsxrfrets::kBars + f * rsxrfrets::kBarStride; }

    float StringZ(int s) const { return string0 - gap * float(s); }

    int LowLanes() const { return count - int(rsxr::StockStrings(bass)) - HighLanes(); }

    int HighLanes() const { return bass && count == 6 ? 1 : 0; }

    // The outer strings, lowest and highest z.
    float Lowest() const { return std::min(StringZ(-LowLanes()), StringZ(StockFar() + HighLanes())); }

    float Highest() const { return std::max(StringZ(-LowLanes()), StringZ(StockFar() + HighLanes())); }

    int StockFar() const { return int(rsxr::StockStrings(bass)) - 1; }

    float Camera() {
        float stack[16] = {};
        RsxrMid::Context c{};

        c.esi = uintptr_t(guitar);
        c.esp = uintptr_t(stack);
        Rsxr_Mid_SC1(c);
        CHECK_EQ(stack[6], stack[9]);
        CHECK_EQ(stack[6], stack[12]);

        return stack[6];
    }

    // One fret range glow, its ends read from the fret bars as they are now.
    void Glow(Placed& p) {
        uint32_t frame[4] = {};
        RsxrMid::Context c{};

        for (size_t i = 0; i < 4; ++i) {
            std::memcpy(fx + kGlowEnds[i], Bar(0) + ((i % 2) ? rsxrfrets::kBarBWorld : rsxrfrets::kBarAWorld), 12);
        }

        for (const uint32_t off : kGlowPieces) {
            Put(fx, off, glow);
        }

        Put(glow, 0x0C, 0xAF25DCE0u);
        Put(glow, 0x10, entity);
        frame[3] = uintptr_t(player.data());
        c.ebx = uintptr_t(fx);
        c.ebp = uintptr_t(frame);
        Rsxr_Mid_FRG1(c);
        CHECK_EQ(Get<float>(fx, 0x18), Get<float>(fx, 0x30));
        CHECK_EQ(Get<float>(fx, 0x24), Get<float>(fx, 0x3C));
        p.glowHi = Get<float>(fx, 0x18) - kWorldZ;
        p.glowLo = Get<float>(fx, 0x24) - kWorldZ;
        g_scale = 1.0f;
        c = {};
        c.ebx = uintptr_t(glow);
        Rsxr_Mid_FRG2(c);
        p.glowScale = g_scale;
    }

    Placed Place() {
        Placed p{};
        rsxrfrets::FrameFit fit{};

        g_scale = 1.0f;
        Put(entity, 8, 0.5f * (kTopZ + kFloorZ) + kWorldZ);
        Rsxr_FretsAfterApply(grid.data());
        const float half = g_scale * 4.61f, mid = Get<float>(entity, 8) - kWorldZ;

        p.barLo = mid - half;
        p.barHi = mid + half;
        p.floor = Get<float>(Bar(0), rsxrfrets::kBarBWorld + 8) - kWorldZ;
        CHECK_EQ(Get<float>(Bar(1), rsxrfrets::kBarBWorld + 8) - kWorldZ, p.floor);
        p.camera = Camera();

        if (LowLanes() + HighLanes() > 0) {
            // The stock frame reaches from the stock floor to the same distance past the centre of the stock strings.
            CHECK(RsxrFrets_ChordFrame(guitar, bass ? 6 : count - 1, &fit));
            p.frameLo = p.floor + fit.shift;
            p.frameHi = p.frameLo + fit.scale * -2.0f * kFloorZ;
        }

        Glow(p);

        return p;
    }
};

struct Pinned {
    bool bass;
    int count;
    bool inverted;
    Placed at;
};

// What the mod did with the default spacing before spacings were followed, so a change here is a change for every
// player.
const Pinned kPinned[] = {
    {false, 6, false, -5.99f, 0.0f, -4.339f, 4.881f, 0.0f, 0.0f, -5.99f, 6.532f, 1.0f},
    {false, 6, true, -5.99f, 0.0f, -4.339f, 4.881f, 0.0f, 0.0f, -5.99f, 6.532f, 1.0f},
    {false, 7, false, -5.99f, 0.0f, -4.339f, 6.489f, -5.99f, 7.598f, -5.99f, 8.13999f, 1.2f},
    {false, 7, true, -7.598f, -1.608f, -6.489f, 4.881f, -7.598f, 5.99f, -7.598f, 6.532f, 1.13422f},
    {false, 8, false, -5.99f, 0.0f, -4.339f, 8.097f, -5.99f, 9.206f, -5.99f, 9.74799f, 1.39999f},
    {false, 8, true, -9.206f, -3.216f, -8.097f, 4.881f, -9.206f, 5.99f, -9.206f, 6.532f, 1.26844f},
    {true, 4, false, -5.99f, 0.0f, -4.339f, 4.881f, 0.0f, 0.0f, -5.99f, 6.532f, 1.0f},
    {true, 4, true, -5.99f, 0.0f, -4.339f, 4.881f, 0.0f, 0.0f, -5.99f, 6.532f, 1.0f},
    {true, 5, false, -5.99f, 0.0f, -4.33901f, 7.56099f, -5.99f, 8.67f, -5.99f, 9.212f, 1.33333f},
    {true, 5, true, -8.67f, -2.68f, -7.56101f, 4.881f, -8.67f, 5.99f, -8.67f, 6.532f, 1.22371f},
    {true, 6, false, -8.67f, -2.68f, -7.019f, 7.561f, -8.67f, 8.67f, -8.67f, 9.212f, 1.66667f},
    {true, 6, true, -8.67f, -2.68f, -7.56101f, 7.56099f, -8.67f, 8.67f, -8.67f, 9.212f, 1.44741f},
};

// The placement with everything across the strings scaled by k.
void CheckPlaced(const Placed& got, const Placed& want, float k) {
    CHECK_NEAR(got.floor, want.floor * k, kTolerance);
    CHECK_NEAR(got.camera, want.floor * k - kFloorZ, kTolerance);
    CHECK_NEAR(got.barLo, want.barLo * k, kTolerance);
    CHECK_NEAR(got.barHi, want.barHi * k, kTolerance);
    CHECK_NEAR(got.frameLo, want.frameLo * k, kTolerance);
    CHECK_NEAR(got.frameHi, want.frameHi * k, kTolerance);
    CHECK_NEAR(got.glowLo, want.glowLo * k, kTolerance);
    CHECK_NEAR(got.glowHi, want.glowHi * k, kTolerance);
    CHECK_NEAR(got.glowScale, want.glowScale * k, kTolerance);
}
}  // namespace

TEST(neck_default_spacing_keeps_its_fixed_placement) {
    for (const Pinned& want : kPinned) {
        Rig rig(want.bass, want.count, want.inverted, 0.0f);

        CheckPlaced(rig.Place(), want.at, 1.0f);
    }
}

TEST(neck_spacing_scales_the_floor_frame_and_glow_with_the_strings) {
    for (const Pinned& want : kPinned) {
        const float stock = want.bass ? kBassGap : kGuitarGap;

        if (want.count == int(rsxr::StockStrings(want.bass))) {
            continue;  // the setting is for extended instruments
        }

        for (const float spacing : {rsxrspacing::kMin, 0.5f, 1.0f, 1.608f, 2.4f, 2.68f, rsxrspacing::kMax}) {
            Rig rig(want.bass, want.count, want.inverted, spacing);
            const Placed p = rig.Place();
            const float k = spacing / stock;

            CheckPlaced(p, want.at, k);
            CHECK(p.frameHi > rig.Highest());
            CHECK_NEAR(rig.Lowest() - p.floor, k * (-0.5f * (want.bass ? 3.0f : 5.0f) * stock - kFloorZ), kTolerance);
        }
    }
}

TEST(neck_spacing_glow_reaches_the_floor_that_is_not_moved_yet) {
    for (const bool inverted : {false, true}) {
        for (const bool bass : {false, true}) {
            for (const float spacing : {0.5f, rsxrspacing::kMax}) {
                Rig moved(bass, bass ? 6 : 8, inverted, spacing), early(bass, bass ? 6 : 8, inverted, spacing);
                const Placed want = moved.Place();
                Placed p{};

                early.Glow(p);  // no transform ran, so the floor ends are the stock ones
                CHECK_NEAR(p.glowLo, want.glowLo, kTolerance);
                CHECK_NEAR(p.glowHi, want.glowHi, kTolerance);
            }
        }
    }
}
