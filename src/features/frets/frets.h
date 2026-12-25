#pragma once
#include <cstdint>
#include <string>

#include "model/instrument.h"

struct RsxrHookTable;
struct RsxrSetTable;
// The fret bar hooks F1, IN1 and the X_SETSCALE reference, in group Core.
extern const RsxrHookTable kRsxrFretHooks;

// Fret wires across the extra strings.
//
// Each fret bar is a MeshGuitarFretBarNormal instance, 25 per guitar at FretGrid +0x5C40, 0x38 bytes each (+0x1C a
// world, +0x28 b world, +0x34 entity). Rnd_FretBars_ApplyTransforms 0x58FB20 centres each bar between its locators,
// and the mesh is only about 4.6 long each way, so a 7th string lies outside it.
// On instruments built with extra strings (InstrumentInfo +0x0B: guitar 7/8, bass 5/6) we shift each bar towards the
// added low strings and scale it. Its far end stays, or moves one spacing out for the high C of a 6-string bass, and
// the other end passes the outer string by the wider stock margin. Inverted strings (InstrumentInfo +8) keep the stock
// bar centred at +0.27, so there a 7-string's bars grow by d + 0.54.
// The bottom wire ends b form the highway floor, where the time axis (0x4B2C90), fret numbers (0x4B1C00), chord
// frames and note stems sit. b moves out by one spacing per extra string on its side. With [neck] spacing_* the stock
// bar and floor are first scaled with the strings. Only Entity_SetTranslation 0x7ADF70, Entity_SetScale 0x7AE2C0 and
// the world ends of b are written, never the local locators. F1 at the 0x58FB20 entry applies after the stock body,
// and F2 in N5 applies per frame when F1 could not yet.

extern "C" {
__declspec(dllexport) extern uintptr_t g_rsxr_frets_on;  // 0 only in the emulator tests
// F1, after the stock body of 0x58FB20, cdecl inside pushad. Returns at once for a stock instrument.
__declspec(dllexport) void __cdecl Rsxr_FretsAfterApply(uint8_t* grid);
// IN1, after Rnd_Inlays_ApplyTransforms 0x59BA80. Moves the inlays of an extended instrument to the strings' centre.
__declspec(dllexport) void __cdecl Rsxr_InlaysAfter(uint8_t* guitar, uint8_t* inlays);
}

// Entity_SetScale 0x7AE2C0 through X_SETSCALE, a no-op if it did not resolve. The finger marker barres use it too.
void RsxrFrets_SetScale(uint8_t* entity, float k);

namespace rsxrfrets {
constexpr float kHalfLen = 4.61f;  // half bar length estimate (bound radius 4.638)
using rsxr::kGuitarGrid;           // FretGrid*, 0x593043: EAX = [edi+0x10]
using rsxr::kGuitarStrings;
constexpr uint32_t kBars = rsxr::kGridTail;  // FretGrid fretBar[26], 0x38 each
constexpr uint32_t kBarStride = 0x38;
constexpr uint32_t kBarALocal = 0x04;  // the fretbar locators as read (0x58F7F0)
constexpr uint32_t kBarBLocal = 0x10;
constexpr uint32_t kBarAWorld = 0x1C;
constexpr uint32_t kBarBWorld = 0x28;
constexpr uint32_t kBarEntity = 0x34;
constexpr int kMaxBars = 26;
using rsxr::kMaxGuitars;
constexpr int kVerifyFrames = 30;

struct Extend {
    float shift[3];  // added to each bar's stock midpoint
    float scale;     // uniform
    float spacing;   // d = |attach0 - attach1|
};

// Pure. a0 and a1 are the string 0 and 1 attach points, so lefty and inverted layouts work by themselves. far is the
// stock far string (5, bass 3) and farLanes the strings beyond it. False for a degenerate spacing or half length.
bool Compute(const float a0[3], const float a1[3], const float mid[3], float halfLen, int lanes, Extend* out,
             int far = 5, int farLanes = 0);
// [neck] spacing_* scales the strings by k about the centre of strings 0..far, but not the fret bars. Moves a stock
// point p the same way across the strings. a0 and a1 are the scaled strings. moved gets the step.
void ScaleWithStrings(const float a0[3], const float a1[3], int far, float k, float p[3], float moved[3]);
// Highway floor. True with out = lanes * (a0 - a1) when b lies beyond string 0 on string 6's side.
bool FloorShift(const float w0[3], const float w1[3], const float b[3], int lanes, float out[3]);
// The floor for lanes beyond either stock outer string. It moves out on whichever side it lies so the outer lane
// stays above it. Returns the spacings moved, 0 if none were needed, -1 for degenerate spacing.
int FloorMove(const float a0[3], const float a1[3], const float b[3], int nearLanes, int far, int farLanes,
              float out[3]);
// Fret range glow (FRG1). Moves a wire end beyond string 0 `lanes` spacings further out. False if p did not move.
bool GlowEnd(const float w0[3], const float w1[3], int lanes, float p[3]);
// True if p lies on string 0's side of the centre of strings 0..far.
bool OnString0Side(const float w0[3], const float w1[3], int far, const float p[3]);
// GlowEnd on the floor side. Puts an end beyond string 0 exactly `beyond` spacings past it, moved or not.
bool GlowEndAt(const float w0[3], const float w1[3], float beyond, float p[3]);
// The glow bars and box are sized for the stock strings. Returns the uniform scale that makes one span `lanes`
// spacings plus `margin` on both sides, up to kMaxGlowStretch. spacing and margin are scaled by k ([neck] spacing_*).
constexpr float kStockStringsWidth = 8.04f;
constexpr float kMaxGlowStretch = 4.0f;  // above the 3.5 of 8 strings at the widest spacing
float GlowStretch(int lanes, float spacing, float margin, float k);

// A chord frame is one model whose origin edge sits on the floor b and which extends H = 5d + 2m towards the lanes.
// HYPOTHESIS: the model is symmetric about lanes 0-5, which the verified 1.134 = (6d + 2m) / (5d + 2m) assumed.
// The origin edge stays on the floor, because a frame moved with the floor floated above the fret numbers. Only the
// far edge moves, by `scale` on H. `shift` moves the origin edge out where it would not cover the outermost lane.
// floorLanes is how far FloorMove moved the floor on b's side. b is scaled with the strings, and so is the frame height
// `scale` refers to. False for degenerate geometry.
struct FrameFit {
    float scale;
    float shift;
    float origin;  // diagnostics, origin edge along the string axis
    float margin;
    float spacing;
    float bLocal[3], bWorld[3], a0[3];  // diagnostics
};

// A 5/6-string bass passes top 6, since its low B lies one lane beyond string 0 like a 7th string.
bool ChordFrame(const float a0[3], const float a1[3], const float b[3], int floorLanes, int top, FrameFit* out,
                int far = 5, int farLanes = 0);
}  // namespace rsxrfrets

// B2 runs ChordFrame for a Rnd_Guitar. False when its strings or bars are missing.
bool RsxrFrets_ChordFrame(const uint8_t* guitar, int top, rsxrfrets::FrameFit* out);

// F2, from N5 every frame. `extended` guitars get their bars and floor if F1 could not place them yet.
void RsxrFrets_Frame(uint8_t* guitar, bool extended);
void RsxrFrets_Forget(const uint8_t* guitar);
// Song setup. Re-arms the log lines and drops glow bars FRG2 has not scaled yet.
void RsxrFrets_ResetLog();

struct RsxrFretsStats {
    int guitars, applied;
};

void RsxrFrets_Stats(RsxrFretsStats* out);

// ---- overlay (settings.cpp)

struct RsxrUiTable;
extern const RsxrUiTable kRsxrFretUi;
