#include "bytes.h"
#include "features/frets/frets.h"
#include "features/frets/hooks.h"
#include "features/scene/scene.h"
#include "model/instrument.h"
#include "model/slots.h"
#include "platform/midhook.h"
#include "test.h"
#include "testutil.h"
#include <windows.h>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <iterator>
#include <vector>

// FRG1 / FRG2 (features/frets/hooks_glow.cpp): the fret range glow's bars are queued by FRG1 and scaled by FRG2 to span
// all strings. With inverted strings the floor (the wires' b ends) lies on the extra strings' side; FRG1 then leaves
// the wire ends alone (ShiftFloor moved them) but must still queue the bars.
namespace {
uint8_t* g_scaledEntity[8] = {};
float g_scaledK[8] = {};
int g_scaleCalls = 0;

void __cdecl RecordScale(uint8_t* entity, float k) {
    if (g_scaleCalls < 8) {
        g_scaledEntity[g_scaleCalls] = entity;
        g_scaledK[g_scaleCalls] = k;
    }

    ++g_scaleCalls;
}

// Entity_SetScale's convention (EAX = entity, cdecl float k), built as machine code: push [esp+4]; push eax;
// call RecordScale; add esp, 8; ret.
uintptr_t FakeSetScale() {
    static uint8_t* code = [] {
        auto* b = rsxrtest::Must(
            static_cast<uint8_t*>(VirtualAlloc(nullptr, 64, MEM_COMMIT | MEM_RESERVE, PAGE_EXECUTE_READWRITE)),
            "VirtualAlloc");
        const uint8_t head[] = {0xFF, 0x74, 0x24, 0x04, 0x50, 0xE8};

        std::memcpy(b, head, sizeof head);
        const int32_t rel = int32_t(reinterpret_cast<uintptr_t>(&RecordScale) - reinterpret_cast<uintptr_t>(b + 10));

        std::memcpy(b + 6, &rel, 4);
        const uint8_t tail[] = {0x83, 0xC4, 0x08, 0xC3};

        std::memcpy(b + 10, tail, sizeof tail);

        return b;
    }();

    return reinterpret_cast<uintptr_t>(code);
}

using rsxrtest::Put;

void PutVec(uint8_t* b, uint32_t off, float x, float y, float z) {
    const float v[3] = {x, y, z};

    std::memcpy(b + off, v, sizeof(v));
}

uint32_t Addr(const void* p) {
    return uint32_t(reinterpret_cast<uintptr_t>(p));
}

// A 7-string guitar (string spacing 2) whose highway floor lies beyond string 0, on the extra string's side
// (inverted), with its frets applied, and the highway frame FRG1 / FRG4 read it from. Another kind and string count
// give the same rig for another instrument, for example a stock bass.
struct GlowRig {
    alignas(4) uint8_t info[0x10] = {};
    alignas(4) uint8_t o0[0x20] = {}, o1[0x20] = {}, gs[0x10] = {};
    std::vector<uint8_t> grid = std::vector<uint8_t>(rsxrfrets::kBars + 26 * rsxrfrets::kBarStride, 0);
    alignas(4) uint8_t guitar[0x40] = {};
    std::vector<uint8_t> player = std::vector<uint8_t>(rsxr::kSessionGuitar + 4, 0);
    uint32_t frame[4] = {};  // [ebp+0Ch] = the highway (player)

    explicit GlowRig(uint8_t kind = 1, uint8_t strings = 7) {
        info[rsxr::kInfoKind] = kind;        // 1 = guitar
        info[rsxr::kInfoStrings] = strings;  // 7 strings: one extra lane
        info[rsxr::kInfoFretBars] = 25;
        PutVec(o0, 0x08, 0, 0, 0);  // string 0 attach (a0) and wire end (w0)
        PutVec(o0, 0x14, 0, 0, 0);
        PutVec(o1, 0x08, 2, 0, 0);  // string 1: spacing 2
        PutVec(o1, 0x14, 2, 0, 0);
        Put<uint8_t*>(gs, 4, o0);
        Put<uint8_t*>(gs, 8, o1);
        uint8_t* bar0 = grid.data() + rsxrfrets::kBars;

        bar0[0] = 1;
        PutVec(bar0, rsxrfrets::kBarBLocal, -10, 0, 0);  // the floor beyond string 0, on the extra string's side
        Put<uint8_t*>(guitar, rsxr::kGuitarStrings, gs);
        Put<uint8_t*>(guitar, rsxr::kGuitarGrid, grid.data());
        Put<uint8_t*>(guitar, rsxr::kGuitarInfo, info);
        Put<uint8_t*>(grid.data(), 0, guitar);
        Rsxr_FretsAfterApply(grid.data());
        Put<uint8_t*>(player.data(), rsxr::kSessionGuitar, guitar);
        frame[3] = Addr(player.data());
    }

    ~GlowRig() {
        RsxrFrets_ResetLog();
        RsxrFrets_Forget(guitar);
    }

    GlowRig(const GlowRig&) = delete;
    GlowRig& operator=(const GlowRig&) = delete;

    RsxrMid::Context At(const uint8_t* fx) const {
        RsxrMid::Context c{};

        c.ebx = Addr(fx);
        c.ebp = Addr(frame);

        return c;
    }
};

// Whatever ShiftFloor did to the floor-side wire ends, FRG1 / FRG4 put them exactly on the floor (#283): the stock
// margin (bar B at -10 = 5 spacings past string 0) plus the one extra lane = 6 spacings of 2.
bool OnFloor(const uint8_t* fx, uint32_t off) {
    float v[3];

    std::memcpy(v, fx + off, sizeof(v));

    return std::fabs(v[0] + 12.0f) < 1e-3f && v[1] == 0.0f && v[2] == 0.0f;
}

// The scale FRG2 / FRG3 give each queued piece: (stock far 5 + 1 lane) * spacing 2 plus the stock margin (5 spacings)
// on both sides, over the stock strings' width plus that margin (#283: the box kept its stock height).
float RigScale() {
    return (6.0f * 2.0f + 20.0f) / (rsxrfrets::kStockStringsWidth + 20.0f);
}
}  // namespace

TEST(frets_glow_bars_are_queued_when_the_floor_is_already_shifted) {
    rsxrtest::Restore restore_g_rsxr_fn_setscale(g_rsxr_fn_setscale);

    g_rsxr_fn_setscale = FakeSetScale();
    g_scaleCalls = 0;
    RsxrFrets_ResetLog();  // no glow bars queued from earlier tests
    GlowRig rig;
    alignas(4) uint8_t entities[5][4] = {};
    alignas(4) uint8_t objs[4][0x14] = {};
    alignas(4) uint8_t box[0x14] = {};
    alignas(4) uint8_t fx[0x80] = {};

    Put<uint32_t>(box, 0x0C, 0xFA400094u);  // the glow's box
    Put<uint8_t*>(box, 0x10, entities[4]);
    Put<uint8_t*>(fx, 0x6C, box);

    for (int i = 0; i < 4; ++i) {
        Put<uint32_t>(objs[i], 0x0C, (i % 2) != 0 ? 0x68058637u : 0xAF25DCE0u);  // the glow's two bar effects
        Put<uint8_t*>(objs[i], 0x10, entities[i]);
        Put<uint8_t*>(fx, 0x70 + 4 * uint32_t(i), objs[i]);
    }

    for (const uint32_t off : {0x10u, 0x1Cu, 0x28u, 0x34u}) {
        PutVec(fx, off, -1, 0, 0);  // past string 0: GlowEnd would move it
    }

    RsxrMid::Context c = rig.At(fx);

    Rsxr_Mid_FRG1(c);

    for (const uint32_t off : {0x10u, 0x1Cu, 0x28u, 0x34u}) {
        CHECK(OnFloor(fx, off));
    }

    // FRG2 scales each queued bar and FRG3 the box.
    const float k = RigScale();

    for (int i = 0; i < 4; ++i) {
        RsxrMid::Context c2{};

        c2.ebx = Addr(objs[i]);
        Rsxr_Mid_FRG2(c2);
    }

    RsxrMid::Context c3{};

    c3.edi = Addr(box);
    Rsxr_Mid_FRG3(c3);
    CHECK_EQ(g_scaleCalls, 5);

    for (int i = 0; i < 5 && i < g_scaleCalls; ++i) {
        CHECK(g_scaledEntity[i] == entities[i]);
        CHECK(std::fabs(g_scaledK[i] - k) < 1e-4f);
    }
}

// FRG4: a single note's effect reads the two frets' wire ends at +28h..+4Ch and shows two bars (+ACh, +B0h) when the
// note is hit. They reach the extra strings like the fret range glow's (#585).
TEST(frets_note_glow_bars_reach_the_extra_strings) {
    rsxrtest::Restore restore_g_rsxr_fn_setscale(g_rsxr_fn_setscale);

    g_rsxr_fn_setscale = FakeSetScale();
    g_scaleCalls = 0;
    RsxrFrets_ResetLog();
    GlowRig rig;
    alignas(4) uint8_t entities[2][4] = {};
    alignas(4) uint8_t objs[2][0x14] = {};
    alignas(4) uint8_t fx[0xB8] = {};

    for (int i = 0; i < 2; ++i) {
        Put<uint32_t>(objs[i], 0x0C, 0xAF25DCE0u);  // both bars use the fret range glow's first bar effect
        Put<uint8_t*>(objs[i], 0x10, entities[i]);
        Put<uint8_t*>(fx, 0xAC + 4 * uint32_t(i), objs[i]);
    }

    for (const uint32_t off : {0x28u, 0x34u, 0x40u, 0x4Cu}) {
        PutVec(fx, off, -1, 0, 0);
    }

    RsxrMid::Context c = rig.At(fx);

    Rsxr_Mid_FRG4(c);

    for (const uint32_t off : {0x28u, 0x34u, 0x40u, 0x4Cu}) {
        CHECK(OnFloor(fx, off));
    }

    for (int i = 0; i < 2; ++i) {
        RsxrMid::Context c2{};

        c2.ebx = Addr(objs[i]);
        Rsxr_Mid_FRG2(c2);
    }

    CHECK_EQ(g_scaleCalls, 2);

    for (int i = 0; i < 2 && i < g_scaleCalls; ++i) {
        CHECK(g_scaledEntity[i] == entities[i]);
        CHECK(std::fabs(g_scaledK[i] - RigScale()) < 1e-4f);
    }
}

namespace {
// A single note's effect with its two bars, as Rnd_NoteFx_Init leaves it for FRG4.
struct NoteFx {
    alignas(4) uint8_t entities[2][4] = {};
    alignas(4) uint8_t objs[2][0x14] = {};
    alignas(4) uint8_t fx[0xB8] = {};

    NoteFx() {
        for (int i = 0; i < 2; ++i) {
            Put<uint32_t>(objs[i], 0x0C, 0xAF25DCE0u);
            Put<uint8_t*>(objs[i], 0x10, entities[i]);
            Put<uint8_t*>(fx, 0xAC + 4 * uint32_t(i), objs[i]);
        }
    }

    void SetUp(const GlowRig& rig) {
        RsxrMid::Context c = rig.At(fx);

        Rsxr_Mid_FRG4(c);
    }

    void Hit(int bar) {
        RsxrMid::Context c{};

        c.ebx = Addr(objs[bar]);
        Rsxr_Mid_FRG2(c);
    }
};
}  // namespace

// #591: notes are set up seconds before they are hit, and a missed note's bars are never shown. However many notes
// wait (many more than the old 128-note queue held, most of them missed), the first note set up still gets its scale
// when it is finally hit.
TEST(frets_note_glow_bars_survive_a_dense_passage_of_missed_notes) {
    rsxrtest::Restore restore_g_rsxr_fn_setscale(g_rsxr_fn_setscale);

    g_rsxr_fn_setscale = FakeSetScale();
    g_scaleCalls = 0;
    RsxrFrets_ResetLog();
    GlowRig rig;
    const int dense = 1000;
    std::vector<NoteFx> notes(dense);

    for (NoteFx& note : notes) {
        note.SetUp(rig);
    }

    notes.front().Hit(0);
    notes.front().Hit(1);
    notes.back().Hit(0);
    CHECK_EQ(g_scaleCalls, 3);
    CHECK(g_scaledEntity[0] == notes.front().entities[0]);
    CHECK(g_scaledEntity[1] == notes.front().entities[1]);
    CHECK(g_scaledEntity[2] == notes.back().entities[0]);

    for (int i = 0; i < 3 && i < g_scaleCalls; ++i) {
        CHECK(std::fabs(g_scaledK[i] - RigScale()) < 1e-4f);
    }
}

// A bar is scaled once (FRG2 / FRG2B see it every time it is shown or moved), and a note effect the game builds again
// at the same address after a miss is scaled when that note is hit.
TEST(frets_note_glow_bars_are_scaled_once_per_setup) {
    rsxrtest::Restore restore_g_rsxr_fn_setscale(g_rsxr_fn_setscale);

    g_rsxr_fn_setscale = FakeSetScale();
    g_scaleCalls = 0;
    RsxrFrets_ResetLog();
    GlowRig rig;
    NoteFx note;

    note.SetUp(rig);
    note.Hit(0);
    note.Hit(0);
    CHECK_EQ(g_scaleCalls, 1);

    for (int missed = 0; missed < 500; ++missed) {
        note.SetUp(rig);
    }

    note.Hit(1);
    note.Hit(1);
    CHECK_EQ(g_scaleCalls, 2);
    CHECK(g_scaledEntity[1] == note.entities[1]);

    // Song setup drops the bars of notes never hit.
    RsxrFrets_ResetLog();
    note.Hit(0);
    CHECK_EQ(g_scaleCalls, 2);
}

// Two-player play with an extended guitar and a stock bass: a missed note's bars on the guitar are freed without being
// shown, and the game builds the bass's next note at the same address. FRG4 records nothing for the stock bass, so it
// must also drop the guitar's old entry, or FRG2 stretches the bass's bars with the guitar's scale. The fret range
// glow's pieces (FRG1) are reused the same way.
TEST(frets_glow_pieces_reused_by_a_stock_instrument_are_not_scaled) {
    rsxrtest::Restore restore_g_rsxr_fn_setscale(g_rsxr_fn_setscale);

    g_rsxr_fn_setscale = FakeSetScale();
    g_scaleCalls = 0;
    RsxrFrets_ResetLog();
    GlowRig guitar;
    GlowRig bass(uint8_t(rsxr::kKindBass), uint8_t(rsxr::StockStrings(true)));
    NoteFx note;

    note.SetUp(guitar);
    note.SetUp(bass);
    note.Hit(0);
    note.Hit(1);
    CHECK_EQ(g_scaleCalls, 0);

    // The range glow keeps its box and four bars at +6Ch..+7Ch.
    const uint32_t rangePieces[] = {0x6Cu, 0x70u, 0x74u, 0x78u, 0x7Cu};
    alignas(4) uint8_t entities[std::size(rangePieces)][4] = {};
    alignas(4) uint8_t objs[std::size(rangePieces)][0x14] = {};
    alignas(4) uint8_t fx[0x80] = {};

    for (size_t i = 0; i < std::size(rangePieces); ++i) {
        Put<uint32_t>(objs[i], 0x0C, 0xAF25DCE0u);
        Put<uint8_t*>(objs[i], 0x10, entities[i]);
        Put<uint8_t*>(fx, rangePieces[i], objs[i]);
    }

    RsxrMid::Context onGuitar = guitar.At(fx);
    RsxrMid::Context onBass = bass.At(fx);

    Rsxr_Mid_FRG1(onGuitar);
    Rsxr_Mid_FRG1(onBass);

    for (auto& obj : objs) {
        RsxrMid::Context c{};

        c.ebx = Addr(obj);
        Rsxr_Mid_FRG2(c);
    }

    CHECK_EQ(g_scaleCalls, 0);

    // The guitar's own next note at that address is still scaled.
    note.SetUp(guitar);
    note.Hit(0);
    CHECK_EQ(g_scaleCalls, 1);
}
