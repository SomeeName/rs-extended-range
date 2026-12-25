// The fret range glow (FRG1-FRG3) and a single note's fret bars (FRG4), extended over the extra strings.
#include "features/frets/hooks.h"
#include "features/frets/state.h"
#include "features/scene/scene.h"
#include "features/spacing/spacing.h"
#include "model/instrument.h"
#include "platform/log.h"
#include "platform/seh.h"
#include <windows.h>
#include <algorithm>
#include <cmath>
#include <intrin.h>
#include <iterator>

using namespace rsxrfrets;
using namespace rsxrfretglue;

namespace {
// Where a glow keeps the world wire ends it reads and the bar and box objects the game centres between them.
struct GlowLayout {
    uint32_t ends[4];
    uint32_t pieces[5];
    size_t pieceCount;
    void (*record)(const uint8_t* obj, float k);
    const char* name;
    volatile long* log;
};

// What GlowEndsRaw knows of the guitar. The floor end of bar 0 is scaled with the strings.
struct GlowFloor {
    int lanes, stockFar, farLanes;
    float k;           // [neck] spacing_* over the stock spacing
    int moved;         // FloorMoved
    bool nearString0;  // the floor lies beyond string 0
    float margin;      // the stock floor end beyond string 0, in spacings
};

GlowFloor FloorOf(const uint8_t* guitar, const float* a0, const float* a1, const float* stockFloor) {
    GlowFloor g{ExtraLanes(guitar),
                StockFar(guitar),
                FarLanes(guitar),
                RsxrSpacing_Factor(rsxr::GuitarInfo(guitar)),
                FloorMoved(guitar),
                false,
                0.0f};
    float b[3] = {stockFloor[0], stockFloor[1], stockFloor[2]}, unused[3], len2 = 0.0f, pb = 0.0f;

    if (g.k != 1.0f) {
        ScaleWithStrings(a0, a1, g.stockFar, g.k, b, unused);
    }

    g.nearString0 = FloorShift(a0, a1, b, g.lanes, unused);

    for (int i = 0; i < 3; ++i) {
        const float u = a0[i] - a1[i];

        len2 += u * u;
        pb += (b[i] - a0[i]) * u;
    }

    g.margin = len2 > 1e-6f ? pb / len2 : 0.0f;

    return g;
}

// Moves one wire end past the extra strings. On the floor's side it goes exactly to the floor, whether ShiftFloor has
// moved it yet or not. Adding lanes to an unmoved end left an 8-string's glow two lanes short (#283). The other side
// needs its own lanes. Returns the moves made.
int MoveGlowEnd(const GlowFloor& g, const float* w0, const float* w1, float* end) {
    float f0[3], f1[3], unused[3];
    int moved = 0;

    // The game's ends are stock except for a floor end that ShiftFloor has already scaled.
    if (g.k != 1.0f && (g.moved < 0 || OnString0Side(w0, w1, g.stockFar, end) != g.nearString0)) {
        ScaleWithStrings(w0, w1, g.stockFar, g.k, end, unused);
    }

    if (g.nearString0) {
        moved += g.margin > 0.0f && GlowEndAt(w0, w1, g.margin + float(g.lanes), end) ? 1 : 0;
    } else {
        moved += GlowEnd(w0, w1, g.lanes, end) ? 1 : 0;
    }

    if (g.moved > 0 && !g.nearString0) {
        return moved;  // the floor side already has its far lane
    }

    for (int i = 0; i < 3; ++i) {
        f0[i] = w0[i] + float(g.stockFar) * (w1[i] - w0[i]);
        f1[i] = w0[i] + float(g.stockFar - 1) * (w1[i] - w0[i]);
    }

    return moved + (GlowEnd(f0, f1, g.farLanes, end) ? 1 : 0);
}

void GlowEndsRaw(uint8_t* fx, const uint8_t* player, const GlowLayout& layout) {
    uint8_t* guitar = *reinterpret_cast<uint8_t* const*>(player + rsxr::kSessionGuitar);
    const int lanes = ExtraLanes(guitar);
    if (lanes < 1) {
        return;
    }

    const float *a0, *a1, *w0, *w1;
    uint8_t* grid = UncheckedField<uint8_t*>(guitar, kGuitarGrid);
    if (!grid || !*Bar(grid, 0) || !Attach(guitar, &a0, &a1, &w0, &w1)) {
        return;
    }

    const GlowFloor floor = FloorOf(guitar, a0, a1, reinterpret_cast<const float*>(Bar(grid, 0) + kBarBLocal));
    int moved = 0;

    for (const uint32_t off : layout.ends) {
        moved += MoveGlowEnd(floor, w0, w1, reinterpret_cast<float*>(fx + off));
    }

    // The pieces keep their stock size between the wire ends. FRG2, FRG2B and FRG3 scale each once its entity exists.
    float d = 0.0f;

    for (int i = 0; i < 3; ++i) {
        d += (w0[i] - w1[i]) * (w0[i] - w1[i]);
    }

    d = std::sqrt(d);
    const float k = GlowStretch(floor.stockFar + lanes + floor.farLanes, d, floor.margin * d, floor.k);

    if (k != 1.0f) {
        for (size_t i = 0; i < layout.pieceCount; ++i) {
            if (const uint8_t* obj = UncheckedField<uint8_t*>(fx, layout.pieces[i])) {
                layout.record(obj, k);
            }
        }
    }

    if (RsxrLog_Once(layout.log)) {
        RsxrLog("frets %s %p of guitar %p: %d of 4 wire ends moved %d string spacing(s) past string 0, bars x%.3f",
                layout.name, fx, guitar, moved, lanes, double(k));
    }
}

// The glow pieces live in a ring, since FRG2 and FRG3 scale them within a few frames and few glows are pending.
void RecordRangePiece(const uint8_t* obj, float k) {
    g_state.glowBars[g_state.glowNext] = {obj, k};
    g_state.glowNext = (g_state.glowNext + 1) % int(std::size(g_state.glowBars));
}

// A note's bars, keyed by bar object so any number of notes can wait for their hit.
void RecordNoteBar(const uint8_t* obj, float k) {
    g_state.noteBars.insert_or_assign(obj, k);
}

// Drops what FRG1 or FRG4 recorded for a piece. The game can build a later piece at the address of a freed one, and
// without this FRG2 would stretch it with the wrong instrument's scale.
void ForgetPiece(const uint8_t* obj) {
    for (GlowBar& bar : g_state.glowBars) {
        if (bar.obj == obj) {
            bar = {};
        }
    }

    g_state.noteBars.erase(obj);
}

void ForgetPieces(uint8_t* fx, const GlowLayout& layout) {
    for (size_t i = 0; i < layout.pieceCount; ++i) {
        if (const uint8_t* obj = UncheckedField<uint8_t*>(fx, layout.pieces[i])) {
            ForgetPiece(obj);
        }
    }
}

void GlowEndsGuarded(const RsxrMid::Context& c, const GlowLayout& layout) {
    uint8_t* fx = reinterpret_cast<uint8_t*>(c.ebx);
    const uint8_t* player = *reinterpret_cast<const uint8_t* const*>(c.ebp + 0x0C);
    if (!g_rsxr_frets_on || !fx || !player) {
        return;
    }

    __try {
        ForgetPieces(fx, layout);
        GlowEndsRaw(fx, player, layout);
    } __except (Rsxr_FaultFilter(GetExceptionCode())) {
    }
}
}  // namespace

// FRG1 hooks 0x40DCCD in Rnd_FretRangeFx_Init 0x40DA40, after its four Rnd_FretGrid_GetFretWireEnd calls. EBX is the
// effect, [EBP+0x0C] the highway with the guitar at +0x37C. The effect keeps the world wire ends of the low fret at
// +0x10/+0x1C and the high fret at +0x28/+0x34, its box at +0x6C and its four bars at +0x70..+0x7C. We move the ends
// out so the glow reaches the extra strings. The thunk replays `fld [0x13610C8]`.
extern "C" __declspec(dllexport) void __cdecl Rsxr_Mid_FRG1(RsxrMid::Context& c) {
    static const GlowLayout kRange = {{0x10u, 0x1Cu, 0x28u, 0x34u},
                                      {0x6Cu, 0x70u, 0x74u, 0x78u, 0x7Cu},
                                      5,
                                      &RecordRangePiece,
                                      "FRG1: fret range glow",
                                      &g_state.logGlow};

    GlowEndsGuarded(c, kRange);
}

// FRG4 hooks 0x40CE7D in Rnd_NoteFx_Init 0x40CAA0, after its four Rnd_FretGrid_GetFretWireEnd calls. EBX is the
// note's effect with world wire ends at +0x28/+0x34 and +0x40/+0x4C. Its two hit bars at +0xAC and +0xB0 are fixed
// like FRG1. The thunk replays `fld [0x13610C8]`.
extern "C" __declspec(dllexport) void __cdecl Rsxr_Mid_FRG4(RsxrMid::Context& c) {
    static const GlowLayout kNote = {{0x28u, 0x34u, 0x40u, 0x4Cu}, {0xACu, 0xB0u},      2, &RecordNoteBar,
                                     "FRG4: note fret glow",       &g_state.logNoteGlow};

    GlowEndsGuarded(c, kNote);
}

namespace {
// Takes the scale recorded for a glow piece so it is applied once. False if FRG1 or FRG4 did not record it.
bool TakeRecorded(const uint8_t* obj, float* k) {
    for (GlowBar& bar : g_state.glowBars) {
        if (bar.obj == obj) {
            *k = bar.k;
            bar = {};
            return true;
        }
    }

    const auto it = g_state.noteBars.find(obj);

    if (it == g_state.noteBars.end()) {
        return false;
    }

    *k = it->second;
    g_state.noteBars.erase(it);

    return true;
}

void GlowBarRaw(uint8_t* obj) {
    float k = 0.0f;

    if (!TakeRecorded(obj, &k)) {
        return;
    }

    const uint32_t hash = UncheckedField<uint32_t>(obj, 0x0C);
    uint8_t* entity = UncheckedField<uint8_t*>(obj, 0x10);

    // The glow's two bar effects and its box (FRG1), and a note's two bars (FRG4, the first of these effects).
    if (entity && (hash == 0xAF25DCE0u || hash == 0x68058637u || hash == 0xFA400094u)) {
        rsxrscene::SetEntityScale(entity, k);
        if (RsxrLog_Once(&g_state.logGlowBar)) {
            RsxrLog("frets FRG2: glow piece %p (effect %08X) scaled x%.3f", obj, hash, double(k));
        }
    }
}
}  // namespace

// FRG2 hooks 0x40BAE3 in the glow effect update 0x40B8D0 after a bar is placed, FRG2B its twin 0x40BC60 after a bar
// moved. EBX is the effect, +0x10 the entity. Entity_SetScale is used because the effect's scale at +0x14 does not
// change its size. The thunks replay `mov eax, [ebx+0x10]` and `push 1`.
static void GlowBarGuarded(uint32_t reg) {
    uint8_t* obj = reinterpret_cast<uint8_t*>(reg);
    if (!g_rsxr_frets_on || !obj) {
        return;
    }

    __try {
        GlowBarRaw(obj);
    } __except (Rsxr_FaultFilter(GetExceptionCode())) {
    }
}

extern "C" __declspec(dllexport) void __cdecl Rsxr_Mid_FRG2(RsxrMid::Context& c) {
    GlowBarGuarded(c.ebx);
}

// FRG3 hooks 0x40C5E7 in the fret range box update 0x40C590 after its entity is first placed. EDI is the box, +0x10
// the entity. The thunk replays `movzx eax, byte [edi+0x18]` and `push eax`.
extern "C" __declspec(dllexport) void __cdecl Rsxr_Mid_FRG3(RsxrMid::Context& c) {
    GlowBarGuarded(c.edi);
}

void rsxrfretglue::ResetGlow() {
    std::fill(std::begin(g_state.glowBars), std::end(g_state.glowBars), GlowBar{});
    g_state.noteBars.clear();
    _InterlockedExchange(&g_state.logNoteGlow, 0);
    _InterlockedExchange(&g_state.logGlow, 0);
    _InterlockedExchange(&g_state.logGlowBar, 0);
}
