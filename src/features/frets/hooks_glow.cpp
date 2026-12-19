// The fret range glow (FRG1 / FRG2 / FRG2B / FRG3): the glow that lights the fret wires at both ends of a hand
// position, and the box between them, reach the strings beyond the stock ones, and so do a single note's two fret bars
// (FRG4). Split from hooks.cpp; the bar geometry it reads is there.
#include "features/frets/hooks.h"
#include "features/frets/state.h"
#include "features/scene/scene.h"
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
// Where a glow keeps its pieces: the four fret wire ends it reads (world), the bar (and box) objects that the game
// centres between them, and where FRG2 / FRG3 look the pieces up.
struct GlowLayout {
    uint32_t ends[4];
    uint32_t pieces[5];
    size_t pieceCount;
    void (*record)(const uint8_t* obj, float k);
    const char* name;
    volatile long* log;
};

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

    // The floor's side: the end goes exactly to the floor (the stock margin beyond string 0 plus the extra lanes),
    // whether ShiftFloor has moved this end yet or not; adding lanes to an end it had not moved left an 8-string's
    // glow two lanes short of the floor and its bar one lane short of the 8th string (#283). The other side still
    // needs its own extra lanes.
    const float* b = reinterpret_cast<const float*>(Bar(grid, 0) + kBarBLocal);
    const int stockFar = StockFar(guitar), farLanes = FarLanes(guitar);
    const bool shifted = FloorMoved(guitar) > 0;
    float unused[3];
    const bool nearFloor = FloorShift(a0, a1, b, lanes, unused);
    float f0[3], f1[3], u[3], len2 = 0.0f, pb = 0.0f;
    int moved = 0;

    for (int i = 0; i < 3; ++i) {
        f0[i] = w0[i] + float(stockFar) * (w1[i] - w0[i]);
        f1[i] = w0[i] + float(stockFar - 1) * (w1[i] - w0[i]);
        u[i] = a0[i] - a1[i];
        len2 += u[i] * u[i];
        pb += (b[i] - a0[i]) * u[i];
    }

    const float margin = len2 > 1e-6f ? pb / len2 : 0.0f;  // the stock floor end beyond string 0, in spacings

    for (const uint32_t off : layout.ends) {
        float* end = reinterpret_cast<float*>(fx + off);

        if (nearFloor) {
            moved += margin > 0.0f && GlowEndAt(w0, w1, margin + float(lanes), end) ? 1 : 0;
        } else {
            moved += GlowEnd(w0, w1, lanes, end) ? 1 : 0;
        }
        if (!shifted || nearFloor) {
            moved += GlowEnd(f0, f1, farLanes, end) ? 1 : 0;
        }
    }

    // The pieces keep their stock size, centred between the wire ends; FRG2 / FRG2B (bars) and FRG3 (box) scale each to
    // all strings once its entity exists (#283).
    float d = 0.0f;

    for (int i = 0; i < 3; ++i) {
        d += (w0[i] - w1[i]) * (w0[i] - w1[i]);
    }

    d = std::sqrt(d);
    const float k = GlowStretch(stockFar + lanes + farLanes, d, margin * d);

    if (k > 1.0f) {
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

// The fret range glow's pieces: a ring, since FRG2 / FRG3 scale them within a few frames and only a few glows are
// pending at once.
void RecordRangePiece(const uint8_t* obj, float k) {
    g_state.glowBars[g_state.glowNext] = {obj, k};
    g_state.glowNext = (g_state.glowNext + 1) % int(std::size(g_state.glowBars));
}

// A note's bars: keyed by the bar object, so any number of notes can wait for their hit (#591).
void RecordNoteBar(const uint8_t* obj, float k) {
    g_state.noteBars.insert_or_assign(obj, k);
}

// Drops whatever FRG1 / FRG4 recorded for a piece. The game frees a missed note's bars without showing them and can
// build a later piece at the same address, for example the other player's bars in two-player play with one extended
// and one stock instrument. FRG1 / FRG4 records nothing for a stock instrument, so without this FRG2 would find the
// old entry and stretch that bar with the other instrument's scale.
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

// FRG1 - 0x40DCCD in Rnd_FretRangeFx_Init 0x40DA40, after its four Rnd_FretGrid_GetFretWireEnd calls (EBX = the effect:
// the low fret's wire ends at +10h / +1Ch, the high fret's at +28h / +34h, world; [EBP+0Ch] = the highway, guitar at
// +37Ch). The glow that lights the fret wires at both ends of a chord's or note's hand position on the neck reads the
// stock wire ends; on an instrument with strings beyond string 0 the bars were extended past them, so the glow stopped
// short of the low B / 7th / 8th string. The thunk replays `fld [13610C8h]`; the game then derives the glow's centres
// from the moved ends.
// The effect keeps the low and high fret's two wire ends at +10h / +1Ch and +28h / +34h, its box at +6Ch and its four
// bars at +70h..+7Ch.
extern "C" __declspec(dllexport) void __cdecl Rsxr_Mid_FRG1(RsxrMid::Context& c) {
    static const GlowLayout kRange = {{0x10u, 0x1Cu, 0x28u, 0x34u},
                                      {0x6Cu, 0x70u, 0x74u, 0x78u, 0x7Cu},
                                      5,
                                      &RecordRangePiece,
                                      "FRG1: fret range glow",
                                      &g_state.logGlow};

    GlowEndsGuarded(c, kRange);
}

// FRG4 - 0x40CE7D in Rnd_NoteFx_Init 0x40CAA0, after its four Rnd_FretGrid_GetFretWireEnd calls (EBX = the note's
// effect: the two frets' wire ends at +28h / +34h and +40h / +4Ch, world; [EBP+0Ch] = the highway). Every single note
// gets this effect, and the two bars it shows on the frets around the hand position when the note is hit (+ACh and
// +B0h, effect AF25DCE0, the fret range glow's bar) were centred and sized for the stock strings, so they stopped
// short of the strings beyond string 0 (#585). Same fix as FRG1: the ends move out, and FRG2 / FRG2B scale the bars.
// The thunk replays `fld [13610C8h]`; the game then derives the bars' centres from the moved ends.
extern "C" __declspec(dllexport) void __cdecl Rsxr_Mid_FRG4(RsxrMid::Context& c) {
    static const GlowLayout kNote = {{0x28u, 0x34u, 0x40u, 0x4Cu}, {0xACu, 0xB0u},      2, &RecordNoteBar,
                                     "FRG4: note fret glow",       &g_state.logNoteGlow};

    GlowEndsGuarded(c, kNote);
}

namespace {
// The scale recorded for a glow piece, removed so that it is applied once; false if FRG1 / FRG4 did not record it.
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

// FRG2 - 0x40BAE3 in the glow effect's update 0x40B8D0, after it placed a bar being shown, and FRG2B - 0x40BC60, its
// twin after a bar was moved (the path the fret range glow takes: FRG2 alone never saw a bar). EBX = the effect object:
// +0Ch its effect hash, +10h the entity, created by now. A glow bar FRG1 or FRG4 recorded gets the uniform scale
// that makes it span all strings (Entity_SetScale; the effect's own scale at +14h does not change its size). The thunks
// replay `mov eax, [ebx+10h]` / `push 1`.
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

// FRG3 - 0x40C5E7 in the fret range box's update 0x40C590, right after its entity was first placed (EDI = the box
// object, hash FA400094, +10h the entity). The box FRG1 recorded gets the same uniform scale as the bars: its bones sit
// on the two fret centres, its height is the stock model's (#283). The thunk replays `movzx eax, byte [edi+18h]` /
// `push eax`.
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
