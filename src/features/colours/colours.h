#pragma once
#include "model/slots.h"
#include "platform/config.h"  // Rsxr_ParseRgb
#include "platform/midhook.h"
#include <cstdint>
#include <string>
#include <vector>

// String colours: the native eight-column ColourManager (CM* sites), string 6's own colour band in the gem ramp
// textures (painted in place by d3d/swap_*.cpp), RSMods compatibility (its Extended Range colour, its
// pure red glow, GLW).
//
// Files: rgb.cpp (colour text and channels), native.cpp (the eight-column layout and its publication into a
// manager), ramp.cpp (the ramp band model), rampstate.cpp (the ramp candidate table), rsmods.cpp
// (finding RSMods and reading RSMods.ini), glow.cpp (RSMods' glow conversions) are the logic, tests/colours;
// hooks.cpp (the CM* and GLW mid-hooks, startup), hooks_publish.cpp (which thread may write the manager) are the
// glue; state.h (the feature's state); registration.cpp (the hook tables src/registry.cpp looks the sites up in);
// settings.cpp (the [color] keys and their startup read).

struct RsxrHookTable;
struct RsxrSetTable;

// String 6's own ramp row: V per colour mode, the constant kRsxrV6 from load on (never written; kept as an export for
// the tools). RGB [mode*3 + channel] from [color] string6_color / string6_color_cb, set by Rsxr_Startup before any
// site is patched.
extern "C" __declspec(dllexport) float g_rsxr_v6[2];
extern "C" __declspec(dllexport) float g_rsxr_fx_rgb[6];
// Data references (ref sites, never written), bound by Rsxr_Startup before any site is patched.
extern "C" __declspec(dllexport) uintptr_t g_rsxr_colormgr;      // &g_pRnd_ColorManager (X_CM)
extern "C" __declspec(dllexport) uintptr_t g_rsxr_texlist_cs;    // CRITICAL_SECTION* of the NiTexture list (X_TCS)
extern "C" __declspec(dllexport) uintptr_t g_rsxr_texlist_head;  // &list head (X_THEAD)

// The CM* sites (group Colours, written only with g_rsxr_native_colours) and GLW (group Glow, only with
// g_rsxr_glow_fix).
extern const RsxrHookTable kRsxrColourHooks;
extern const RsxrHookTable kRsxrGlowHooks;
// X_CM X_TCS X_THEAD (data references, group Core).
extern const RsxrHookTable kRsxrColourRefHooks;

// ---- settings (settings.cpp)

// String 6's default colour: a medium grey (owner's choice), 0xRRGGBB. It was the lighter C8C8C8 up to beta.8, whose
// vibration glared brighter than the stock strings. It is also a five- or six-string bass's low B.
constexpr uint32_t kRsxrDefaultColour = 0xA0A0A0;
// The settings table (settings.cpp) repeats it as ini text, because scripts/package.ps1 reads that text for the
// generated rsxr.ini; tests/test_settings.cpp checks that the two match.
// String 7's (the eighth string's) default colours, normal / colourblind: both pink.
constexpr uint32_t kRsxrDefaultColour7 = 0xFF66CC;  // pink: no stock, colourblind or Extended Range string uses it

// [color]: string6_color, string6_color_cb, string7_color, string7_color_cb, rsmods_extended_range.
extern const RsxrSetTable kRsxrColourSettings;
// The Colour tab and the gem ramp status rows (platform/uilayout.h).
struct RsxrUiTable;
extern const RsxrUiTable kRsxrColourUi;
// The colour manager's mode for player 0: "normal", "colourblind" or "unknown" (overlay, SEH-guarded read).
const char* RsxrColour_ModeName();
// The same as 0 (normal) or 1 (colourblind); 0 while unknown.
uint32_t RsxrColour_Mode();

// [color] as read at startup.
//   string6_color=RRGGBB     string 6's colour (default A0A0A0; "#" prefix allowed). Invalid text
//                            (also any value of 255 or more characters, never truncated):
//                            the default, logged.
//   string6_color_cb=RRGGBB  the same in colourblind mode (default: string6_color; invalid text:
//                            string6_color, logged).
//   string7_color=RRGGBB     string 7's (the eighth string's) colour (default FF66CC); invalid: the default, logged.
//   string7_color_cb=RRGGBB  the same in colourblind mode (default FF66CC); invalid: the default, logged.
// The gem ramps are always painted; DXT1/DXT5 ramps are refused (left as they are).
struct RsxrColourConfig {
    bool colorValid = true;                    // string6_color missing, empty or valid
    uint32_t string6Rgb = kRsxrDefaultColour;  // 0xRRGGBB
    std::wstring string6Raw;                   // the text as read (for the log)
    bool colorCbSet = false;                   // string6_color_cb present and non-empty
    bool colorCbValid = true;                  // string6_color_cb missing, empty or valid
    uint32_t string6RgbCb = kRsxrDefaultColour;
    std::wstring string6CbRaw;
    bool color7Valid = true;  // string7_color missing, empty or valid
    uint32_t string7Rgb = kRsxrDefaultColour7;
    bool color7CbValid = true;  // string7_color_cb missing, empty or valid
    uint32_t string7RgbCb = kRsxrDefaultColour7;
    bool rsmodsExtendedRange = true;  // [color] rsmods_extended_range: use RSMods ER low B when available
    // String 6's note gem colours (the gem ramps' V6 band), set by RsxrColour_Start: string6Rgb / string6RgbCb, or
    // RSMods' custom note colour for the low B (rsxrrsmods::CachedGem).
    uint32_t gem6Rgb = kRsxrDefaultColour;
    uint32_t gem6RgbCb = kRsxrDefaultColour;
};

// Reads [color] from a resolved ini path (nullptr: the defaults).
RsxrColourConfig RsxrColour_ReadIni(const wchar_t* iniPath);
// The last startup read (RsxrSet_ReadIni).
const RsxrColourConfig& RsxrColour_Config();
// At startup, before any site is patched: string 6's colours from the last startup read go into the palette, and the
// native colours switch goes on (mandatory since 1.0; the ColourManager check may still refuse it later).
void RsxrColour_Configure();
// The startup log of [color]: LogConfig writes the string6_color / string6_color_cb summary line, LogInvalidText the
// detail lines for invalid text. Startup writes the [neck] string7_line line between the two.
void RsxrColour_LogConfig();
void RsxrColour_LogInvalidText();

// ---- startup (hooks.cpp)

// After d3d9.dll appeared: finds RSMods (rsxrrsmods::Init), resolves string 6's effective colours into
// cfg.string6Rgb / string6RgbCb and its note gem colours into cfg.gem6Rgb / gem6RgbCb ([color]
// rsmods_extended_range), stores the palette and sets g_rsxr_glow_fix.
void RsxrColour_Start(RsxrColourConfig& cfg);
// After the sites are resolved, before any is written: the native layout is valid only for a manager the patched
// ctor builds, so a manager the game already built turns g_rsxr_native_colours off. d3d9Tick: for the log.
void RsxrColour_CheckManager(uint32_t d3d9Tick);
// Inside the successful patch freeze only: refuse an existing/unreadable manager or an in-flight stock build.
// The two resolved anchors are CM5184F6 (constructor) and CM518AC4 (creation allocation).
bool RsxrColour_CanPatchFrozen(uintptr_t ctorSite, uintptr_t allocSite);
// Picks those two anchors from the resolved sites: called once per resolved site, it stores `addr` in *ctorSite for
// CM5184F6 and in *allocSite for CM518AC4, and leaves both unchanged for any other site.
void RsxrColour_NoteFreezeAnchor(const char* siteId, uintptr_t addr, uintptr_t* ctorSite, uintptr_t* allocSite);
// After the freeze only: describe the first refusal saved by CanPatchFrozen (no locks taken while frozen).
void RsxrColour_LogPatchRefusal();

// ---- colour text and channels (rgb.cpp)

// out = {R, G, B} / 255.0f.
void Rsxr_RgbToFloats(uint32_t rgb, float out[3]);
// One channel of the grey ramp line g recoloured to colour c around anchor a:
// g <= a: (c*g + a/2)/a; else c + ((255-c)*(g-a) + (255-a)/2)/(255-a). Identity when c == a.
uint8_t Rsxr_Recolor(uint8_t g, uint8_t anchor, uint8_t c);

// ---- the native colour matrix (native.cpp, hooks_publish.cpp)

// CONFIRMED stock layout: section 4 fretgrid-tables.md. Native compact layout:
// prefix/source lists/modes unchanged; stock six-column ABI retained through DD0h.
// Appended [2][28][8] RGB pointers at DD0h and UV floats at 14D0h; size 1BD0h.
// Stock pointer entries alias the native RGB values for RSMods. Owned RGB has process lifetime.
extern "C" __declspec(dllexport) uintptr_t g_rsxr_native_colours;

namespace rsxrcolour {
// The stock manager ends at DD0h (its [2][28][6] pointers at 350h and UVs at 890h); the native tables are
// [kModes][kStates][kWidth] dwords each, kWidth = the string capacity.
constexpr uint32_t kModes = 2, kStates = 28, kWidth = rsxr::kStringCapacity;
constexpr uint32_t kTable = kModes * kStates * kWidth * 4;
constexpr uint32_t kPtr = 0xDD0;
constexpr uint32_t kUV = kPtr + kTable;
constexpr uint32_t kSize = kUV + kTable;
static_assert(kWidth != 8 || (kUV == 0x14D0 && kSize == 0x1BD0), "capacity 8 keeps the patched layout");
// The texture-row (UV) states: their extra slots hold the extra strings' own bands V6 / V7 from the first write on
// (CMUV, PublishExtraUV). Every other state's extra slots copy a stock slot (11 wire, 14 an index).
constexpr uint32_t kBandStates[] = {15, 17, 21};

constexpr bool IsBandState(uint32_t state) {
    for (uint32_t s : kBandStates) {
        if (s == state) {
            return true;
        }
    }

    return false;
}

// The V bits CMUV writes into extra slot `slot` (6 or 7) of UV row `row` = mode * kStates + state, when the game
// writes `slot0Bits` into slot 0: the string's own band (kRsxrV6 / kRsxrV7 of that mode) in a band state, else
// slot0Bits. Constant, so whatever reads a V once (tails, markers) can never keep a borrowed row.
uint32_t ExtraUVBits(uint32_t row, uint32_t slot, uint32_t slot0Bits);

// The colour manager's colorMode[2] per player (0x519680; 0 normal, 1 colour-blind): one uint32 per player,
// player 0 at kModeOff.
constexpr uint32_t kModeOff = 0x348;
constexpr uint32_t kModeStride = 4;
constexpr uint32_t kModePlayers = 2;

// The offset of colorMode[player] in the colour manager.
constexpr uint32_t ModeOffset(uint32_t player) {
    return kModeOff + kModeStride * player;
}

// The colour manager's colorMode[player]. mgr is non-null and player is 0 or 1.
inline uint32_t ModeOf(const uint8_t* mgr, uint32_t player) {
    return *reinterpret_cast<const uint32_t*>(mgr + ModeOffset(player));
}

inline uint32_t Width() {
    return g_rsxr_native_colours ? kWidth : 6;
}

inline uint32_t PtrOffset(uint32_t mode, uint32_t state, uint32_t slot = 0) {
    return (g_rsxr_native_colours ? kPtr : 0x350) + 4 * ((mode * kStates + state) * Width() + slot);
}

inline uint32_t UVOffset(uint32_t mode, uint32_t state, uint32_t slot = 0) {
    return (g_rsxr_native_colours ? kUV : 0x890) + 4 * ((mode * kStates + state) * Width() + slot);
}

const float* GetRGB(const uint8_t* mgr, uint32_t mode, uint32_t state, uint32_t slot);
void Publish(uint8_t* mgr);  // manager build / configured palette publication, never per query
// Settings overlay (Present thread): publishes now when called on the manager's (CMBUILD) thread, else defers.
void PublishCurrent();
// Any thread (the ramp worker, StoreV6): only marks the configured palette as pending; never touches the manager.
void RequestPublish();
bool PublishPending();
// Game thread (CMBUILD, FGHK, the SetTexture hook): publishes a pending request into the finished manager.
// A no-op on any thread other than the one that ran CMBUILD.
void DrainPending();
void ResetThreadForTests();
// Patch time: the native layout is only valid for a manager the patched ctor builds.
// ref = &g_pRnd_ColorManager (X_CM). Null when the game has not built its manager yet (native OK),
// else the stock 6-column manager that already exists (native_colours must stay off).
void* ExistingManager(uintptr_t ref);
// Queues a complete string 6 palette (mode 0 normal, 1 colourblind). After CMINIT only the manager thread
// applies it to g_rsxr_fx_rgb and the fallback colours, before publication; startup applies it immediately.
void SetPalette(const uint32_t rgb[2]);
// String 7's (the eighth string's) colour from rgb[mode] = 0xRRGGBB; the next Publish uses it.
void SetPalette8(const uint32_t rgb[2]);
// The eighth string's colour in `mode` (0 normal, 1 colourblind) as 0xRRGGBB.
uint32_t Colour8(uint32_t mode);
// An extended-bass song is set up (on) or not: on, colour slot 4 (the bass's low B, otherwise a guitar's B string)
// takes string 6's colours like a seven-string guitar's low B, and slot 5 (the high C, otherwise a guitar's high e)
// takes the stock slot 4's colours. The next Publish applies it (requested here).
void SetBassLowB(bool on);
// [color] bass_high_c_b: on (the default), a six-string bass's high C uses a guitar's B string colour; off, it keeps
// slot 5, a guitar's high e colour. The next Publish applies it (requested here).
void SetHighCFromB(bool on);
// The setting as last set. Any thread, a plain read.
bool HighCFromB();

// Per player (0 / 1, the colour manager's player index): the player's instrument is a bass built with 5 / 6 strings.
// The CBUV / CBRGB / CBSTR hooks then give that player's string 4 (the low B) colour slot 6 (string 6's colours), so a
// guitar player's B string keeps slot 4 in co-op. Set by C-lite when it builds a player's guitar or bass profile.
void SetBassShift(unsigned player, bool on);

// The colour slot of `string` for a player whose bass low B is shifted (`shift`): the low B 4 -> 6, and with
// `highCFromB` the high C 5 -> 4 (a guitar's B string) unless the song-wide swap already shows the stock slot 4 in slot
// 5
// (`songSwap`, an extended-bass song without a guitar player). Every other string keeps its own slot. Integer only:
// the light-mode getters' hooks call it.
constexpr uint32_t BassSlot(uint32_t string, bool shift, bool songSwap, bool highCFromB = true) {
    return !shift ? string : string == 4 ? 6u : string == 5 && highCFromB && !songSwap ? 4u : string;
}

// The song-wide swap is in place in the current manager (native.cpp). Any thread, a plain read.
bool BassSongSwap();

// The colour states the co-op bass sites read (CONFIRMED: UI_GetChordDiagramStringColor 0x758384 reads state 1,
// Rnd_StringRenderer_UpdateGlow 0x544384 state 3).
constexpr uint32_t kStateEnabled = 1;
constexpr uint32_t kStateGlow = 3;
// An extended bass's added strings: the low B and the high C (string and chord-diagram column index).
constexpr uint32_t kBassLowB = rsxr::kStockBassStrings;
constexpr uint32_t kBassHighC = rsxr::kStockBassStrings + 1;

// The colour slot of `string` at a site with no player index (the string glow, the chord-diagram dots, #621) whose
// instrument is known to be an extended bass (`extendedBass`). With the song-wide swap in place (solo bass, or no
// guitar player) the slot stays as it is, so those cases read exactly what they read before; without it (co-op with a
// guitar player) the bass's strings take their per-player slots (BassSlot).
constexpr uint32_t CoopBassSlot(uint32_t string, bool extendedBass, bool songSwap, bool highCFromB) {
    return extendedBass && !songSwap ? BassSlot(string, true, false, highCFromB) : string;
}

// A chord diagram's colour value from an RGB, packed as UI_GetChordDiagramStringColor 0x758320 does (CONFIRMED
// 0x7583A2..0x7583C3 over 0x511FD0): 0xRRGGBB, each channel the low byte of round(c * 255).
uint32_t DiagramRgb(const float rgb[3]);
// The B_Color / HighE_Color values of an extended bass's chord diagram in colour manager `mgr` (player 0's mode, as
// the stock push reads): out[0] the low B, out[1] the high C (CoopBassSlot). False when the stock push is already
// right (the song-wide swap is in place) or a colour is missing (no native manager); out is then untouched.
bool BassDiagramColours(const uint8_t* mgr, uint32_t out[2]);
// The same for the game's current colour manager (X_CM).
bool BassDiagramColours(uint32_t out[2]);
// The LowB_Color / LowFs_Color values of a 7- or 8-string guitar diagram in colour manager `mgr`: out[0] slot 6 (the
// 7th string), out[1] slot 7 (the 8th string), state 1 of player 0's mode, as the stock push reads slots 0 to 5. These
// are the colours the highway uses, with RSMods' Extended Range colour and colour-blind mode applied (#Publish).
// False when a colour is missing (no native manager); out is then untouched.
bool ExtraDiagramColours(const uint8_t* mgr, uint32_t out[2]);
// The same for the game's current colour manager (X_CM).
bool ExtraDiagramColours(uint32_t out[2]);
// The B_Color / HighE_Color values of a diagram that is not an extended bass's while the song-wide swap is in place in
// colour manager `mgr` (#626): out[0] the stock slot 4 (a guitar's B string), out[1] the stock slot 5 (the high e),
// state 1 of player 0's mode, as the stock push reads. The swap stays after an extended-bass song until the next song
// or tuner sets it up, so without this a guitar diagram drawn in between shows the low B's grey on its B row and the B
// string's colour on its high e row. False when the swap is not in place in `mgr`; out is then untouched.
bool GuitarDiagramColours(const uint8_t* mgr, uint32_t out[2]);
// The same for the game's current colour manager (X_CM).
bool GuitarDiagramColours(uint32_t out[2]);
}  // namespace rsxrcolour

void __cdecl RsxrColour_CMINIT(RsxrMid::Context& c);
void __cdecl RsxrColour_CMBUILD(RsxrMid::Context& c);
void __cdecl RsxrColour_CMUV(RsxrMid::Context& c);
void __cdecl RsxrColour_CMIX(RsxrMid::Context& c);
void __cdecl RsxrColour_CMFALL(RsxrMid::Context& c);

// ---- the ramp band model (ramp.cpp)

// Ramp model for string 6's own colour band. Pure: no D3D, no Windows.
// The stock colour ramps (note_gradient_map.dds / gradient_map_additive.dds) are 256x128, 16 rows
// of 8 lines; the game samples row i at V = (2i+1)/32. The ramp is painted in place: only lines that no
// stock V ever reads change, at V6 below.

struct RsxrImage {
    unsigned w = 0, h = 0;
    std::vector<uint32_t> px;
};  // 0xAARRGGBB, row-major

struct RsxrTap {
    unsigned line;
    unsigned w4;
};  // weight in quarters

// Taps of V = num/den on a level of height h, D3D9 texel centres (c = V*h - 0.5), clamp addressing.
// bilinear: the 1-2 lines with nonzero weight; point: floor(V*h). Exact rational arithmetic, lines
// ascending. The line set is always exact; w4 is exact whenever the weight is a multiple of 1/4
// (every stock V on h >= 8, V6 on h >= 32), otherwise rounded into 1..3 so a nonzero tap never
// disappears.
std::vector<RsxrTap> RsxrRamp_Taps(unsigned num, unsigned den, unsigned h, bool bilinear);

constexpr unsigned kRsxrRampRows = 16;
// V6 per mode (copy layout, D3): mode 0 = 57/128 = 0.4453125, mode 1 = 121/128 = 0.9453125.
constexpr unsigned kRsxrV6Num[2] = {57, 121};
constexpr unsigned kRsxrBandDen = 128;  // denominator of both bands, V6 and V7
constexpr float kRsxrV6[2] = {0.4453125f, 0.9453125f};
// V7 (the eighth string's band) per mode: 62/128 and 126/128, in row 7 / 15 beyond the stock taps (lines 61-62 and
// 125-126 at height 128); painted with [color] string7_color whenever V6 is.
constexpr unsigned kRsxrV7Num[2] = {62, 126};
constexpr float kRsxrV7[2] = {0.484375f, 0.984375f};
constexpr uint8_t kRsxrAnchor[2] = {0x90, 0x4C};  // D8, HYPOTHESIS (RSMods anchor table)
constexpr unsigned kRsxrRow6[2] = {7, 15};        // the row the custom band is recoloured from

// Lines of a level that any stock V (2i+1)/32, i = 0..15, reads with point or bilinear filtering.
std::vector<bool> RsxrRamp_Protected(unsigned h);

struct RsxrRampBuild {
    std::vector<RsxrImage> levels;  // same sizes as the stock levels
    unsigned customLevels = 0;      // levels 0..customLevels-1 hold the pure custom colour at V6 (both modes)
};

// Copy of `stock` with only the V6 taps (both modes, point + bilinear) repainted, on every level where
// they avoid all protected lines; content = Rsxr_Recolor of the stock row kRsxrRow6[mode] at that level
// (its point line; per texel the grey value is the HSL lightness (max + min + 1) / 2 of R, G, B, which is the
// channel itself on a grey row; the alpha byte is copied from that line). rgb[mode] = 0xRRGGBB. With rgb8 the V7 taps
// are repainted the same way in rgb8[mode] (the eighth string). Stops at the first level where they collide (everything
// below that level stays a pure copy).
RsxrRampBuild RsxrRamp_Build(const std::vector<RsxrImage>& stock, const uint32_t rgb[2],
                             const uint32_t* rgb8 = nullptr);

struct RsxrRampCheck {
    bool exact;
    bool v6Pure;
    unsigned changedLines;
    std::string why;
};

// exact: every protected line of every level is identical to stock and nothing else outside the V6 taps
// changed; v6Pure: customLevels >= 1 and on levels < customLevels every V6 tap holds the recoloured
// line. why: the first problem found (empty if none).
RsxrRampCheck RsxrRamp_Verify(const std::vector<RsxrImage>& stock, const RsxrRampBuild& b, const uint32_t rgb[2],
                              const uint32_t* rgb8 = nullptr);

// D3DFORMAT / D3DPOOL / D3DUSAGE values used by the policy.
constexpr uint32_t kRsxrFmtA8R8G8B8 = 21, kRsxrFmtX8R8G8B8 = 22;
constexpr uint32_t kRsxrFmtDxt1 = 0x31545844, kRsxrFmtDxt5 = 0x35545844;  // MAKEFOURCC('D','X','T','1'/'5')
constexpr uint32_t kRsxrPoolManaged = 1;

enum class RsxrRampVerdict { Paint, Refuse };

struct RsxrRampDesc {
    uint32_t format;
    unsigned w, h, levels;
    uint32_t pool;
    uint32_t usage;
};

struct RsxrRampPlan {
    RsxrRampVerdict verdict;
    const char* why;
};

// 256x128 level 0, >= 1 level; A8R8G8B8 (21)/X8R8G8B8 (22) -> Paint (in place, lines of the same format);
// pool != MANAGED (1) -> Refuse; any usage bit (RENDERTARGET, DYNAMIC, AUTOGENMIPMAP, ...) -> Refuse; anything else,
// DXT1/DXT5 too -> Refuse.
RsxrRampPlan RsxrRamp_Plan(const RsxrRampDesc& d);

// True when a painted ramp has mip levels below the painted ones (levels customLevels..levels-1), the case the release
// notes call distant gems blending colours (#634). The bands can only be painted on the top levels: on a level with 32
// lines or fewer the stock rows read every line, so the lower levels keep the stock blend and a gem drawn small enough
// to sample them would mix the band with rows 6 / 7. The stock and RSMods ramps have one level, so this is not
// expected to happen; the log line says so if it ever does. customLevels == 0 (nothing painted) is never a warning.
bool RsxrRamp_UnpaintedMips(unsigned levels, unsigned customLevels);
uint64_t RsxrRamp_Hash(const std::vector<RsxrImage>& levels);  // FNV-1a 64 over sizes + texels

// nonUniformRows: rows (h/16 lines each) whose lines are not all identical; grey7/grey15: every texel
// of that row has R == G == B.
struct RsxrRowStats {
    unsigned nonUniformRows;
    bool grey7, grey15;
};

RsxrRowStats RsxrRamp_RowStats(const RsxrImage& level0);  // for the log

// One row's lines (h/16 of them) per channel R, G, B: the lowest and highest value over the whole row, and the
// largest difference between its lines in any one column (0: the row is uniform over its lines, so a band inside it
// that is not painted samples the same colour as the row's own tap).
struct RsxrRowSpread {
    uint8_t lo[3], hi[3], spread[3];
};

RsxrRowSpread RsxrRamp_RowSpread(const RsxrImage& level0, unsigned row);

// What an RSMods note ramp (256x128 A8R8G8B8 MANAGED, bound on stage 1) holds in rows 7 / 15, the rows the bands sit
// in, judged on the rows' point lines only (the band lines may hold our colours from an earlier paint). FixedGrey: grey
// rows 7 and 15 (the stock ramps; RSMods' fixed 909090 / 4C4C4C with custom colours, Extended Range, separate note
// colours). FollowsString5: rows 7 / 15 equal rows 5 / 13 (rainbow notes: RSMods copies string 5's hue into its extra
// rows). Other: neither; such a texture is never painted.
enum class RsxrRampKind : uint8_t { FixedGrey, FollowsString5, Other };

RsxrRampKind RsxrRamp_Kind(const RsxrImage& level0);
const char* RsxrRamp_KindName(RsxrRampKind k);

// ---- the ramp candidate table (rampstate.cpp)

// The candidate table (stock ramp textures found in the engine's texture list) and counters logged at song setup.
// Pure bookkeeping: no D3D calls, candidates' texture pointers are compared, never dereferenced.

// Embedded: an unnamed 256x128 texture of a NIF model (the neck targets' outline ramp), a candidate by size only;
// processing checks its content and refuses what is not a ramp. It is painted at its first bind, not eagerly.
enum class RsxrFamily : uint8_t { Note, Additive, Embedded };
// Pending: found by the worker, not painted (yet, or again after a colour change). Busy: the render thread is
// painting it (Claim). Painted: its band lines hold the current colours (no reference is held). Refused: left as it
// is. Retry: painting failed transiently, again at retryAtMs. Retired: free slot (stale entry; d3d = nullptr).
enum class RsxrCandState : uint8_t { Pending, Painted, Refused, Retry, Busy, Retired };

struct RsxrCand {        // written by the worker (Pending, Retire) and the render thread (rest)
    void* volatile d3d;  // stock IDirect3DBaseTexture9* (raw: compare only; revalidated before any use)
    RsxrFamily family;
    volatile RsxrCandState state;
    bool logged;                // render thread: the first-sight line was written
    uint32_t colourGeneration;  // render thread: the colours of the last successful paint
    unsigned retries;
    uint32_t retryAtMs;
    uintptr_t obj;   // engine source texture it was found on (revalidation)
    char path[120];  // platform filename, for the log
};

constexpr int kRsxrMaxCands = 32;
// Writers (Add, Claim, Retire, ResetForTests) are serialised by a lock; Find is lock-free. Add reuses a
// Retired slot before appending; a slot's fields are written before its d3d pointer is published.
int RsxrCand_Add(void* d3d, RsxrFamily f, const char* path, uintptr_t obj = 0);  // -1 full; existing index if present
RsxrCand* RsxrCand_Find(const void* d3d);                                        // nullptr if unknown (no deref of d3d)
int RsxrCand_Count();                                                            // slots in use (Retired included)
RsxrCand* RsxrCand_At(int i);                                                    // nullptr outside [0, Count)
// Render thread: Pending/Retry -> Busy iff c still holds d3d. False: leave it alone.
bool RsxrCand_Claim(RsxrCand* c, const void* d3d);
// -> Retired (d3d = nullptr, slot reusable) iff c still holds d3d. byOwner = false (the worker): any live state but
// Busy (nothing holds a reference, so a Painted entry can go at once). byOwner = true (the render thread, which owns
// Busy entries): any live state. True if retired.
bool RsxrCand_Retire(RsxrCand* c, const void* d3d, bool byOwner);
// The next candidate the render thread paints before the game binds it (#538): a gem ramp family
// (Note, Additive), Pending, or Retry with retryAtMs reached at nowMs. nullptr: none. Embedded candidates wait for
// their first bind (they are candidates by size only).
RsxrCand* RsxrCand_NextEager(uint32_t nowMs);
// Render thread, after a colour change: every Painted entry back to Pending, so it is painted again with the new
// colours (eagerly, or at its next bind for Embedded). Returns how many.
unsigned RsxrCand_RepaintAll();
// Counters (Interlocked) and the S4 log line. A paint is one in-place paint of a ramp (stock or RSMods), ok or failed.
void RsxrRamp_CountPaint(bool ok);
void RsxrRamp_CountFault();
// "ramp stats: paints=%u paint-failures=%u faults=%u candidates %u (painted %u, refused %u, retry %u, pending %u)";
// candidates = live entries (Retired excluded), pending includes Busy.
void RsxrRamp_LogStats();
// Tests: empties the table and zeroes the counters (no log line).
void RsxrCand_ResetForTests();

// What the ramp painter (d3d/swap_*.cpp, app layer) provides to the colour settings and the overlay; defined in
// d3d/swap_ramp.cpp.
// Overlay ([color] string6_color / _cb live, any thread): the render thread's next SetTexture on the
// hooked device paints the bands of every painted stock ramp again with these colours (same build and
// self-check as the first paint); RSMods' ramps are painted again at their next bind.
void RsxrSwap_RequestRecolour(const uint32_t rgb[2]);

// Overlay status (render thread). rsmodsPainted / rsmodsLeft: RSMods ramps painted / left as they are, since start.
struct RsxrSwapStats {
    bool installed;
    unsigned painted, refused, retry, pending;
    unsigned rsmodsPainted, rsmodsLeft;
    uint32_t rgb[2];
};

void RsxrSwap_Stats(RsxrSwapStats* out);

// ---- RSMods (rsmods.cpp, glow.cpp)

namespace rsxrrsmods {
struct Colour {
    bool valid = false;
    uint32_t rgb = 0;
};

Colour Read(const wchar_t* iniPath, bool loaded);
// RSMods 2.0 "Separate Note Colors", [Mod Settings] SeparateNoteColorsMode: the note gems of strings 1-6 use the
// string colours, the game's own note colours, or RSMods' note palette ([String Colors] noteN_N / noteN_CB).
enum class NoteMode { SameAsStrings = 0, Default = 1, Custom = 2 };
// RSMods' default for note0_CB (its defaultStrColorsCB[0]), used when the key is missing.
constexpr uint32_t kNote0CbDefault = 0xC12A2A;
// The effective mode: a missing, unreadable or out-of-range value is SameAsStrings (RSMods 1.x has no such key), and
// Custom needs [Toggle Switches] SeparateNoteColors=on (RSMods ignores the custom palette otherwise).
NoteMode ReadNoteMode(const wchar_t* iniPath);
// The low B's note gem colour from RSMods' note palette: valid only when `loaded`, Extended Range is on (as in Read)
// and the mode is Custom; then note0_CB (the counterpart of the string0_CB that Read takes), kNote0CbDefault when
// missing, invalid when unreadable. Otherwise invalid: the gems keep the string colour (Read), as before RSMods 2.0.
Colour ReadNote(const wchar_t* iniPath, bool loaded);
// The colour for the extra strings' note gems: `note` when valid, else `string`.
const Colour& Gem(const Colour& string, const Colour& note);
// Inspect an installed proxy's resources without executing it, then read its adjacent INI.
Colour ReadProxy(const wchar_t* proxyPath);
void Resolve(const Colour& colour, bool enabled, uint32_t (&rgb)[2]);
// Startup only. Overlay changes use the cached policy.
void Init();
const Colour& Cached();
// Gem(Cached(), Init's ReadNote): what the gem ramps' string 6 band follows (Resolve it like Cached()).
const Colour& CachedGem();
// The proxy found by Init is RSMods (whatever its settings): RSMods may bind its own note ramps (d3d/swap.h,
// d3d/swap_foreign.cpp paints them in place).
bool Present();
// True if the DLL at proxyPath identifies as RSMods (resource data only, never executed): RSMods' version resource,
// or the RSMods_BridgeDriverLog export of Rocksmith Audio Bridge (an RSMods build without a version resource).
bool Identify(const wchar_t* proxyPath);
// dir + "RSMods.ini" when dir's xinput1_3.dll is RSMods (Identify), else "". dir ends with a backslash.
std::wstring IniIn(const std::wstring& dir);
// True if the DLL at path exports name (resource data only, never executed).
bool ProxyExports(const wchar_t* path, const char* name);
// True if the DLL at proxyPath is Rocksmith Audio Bridge (its RSMods_BridgeDriverLog export).
bool IsAudioBridge(const wchar_t* proxyPath);
// RSMods.ini (read only): custom string colours (CustomStringColors=2) not shaded from the game's own colours
// (UseExactColors not on, when exactColours: the RSMods build has that option), i.e. RSMods derives each string's
// glow from its colour (below).
bool ReadCustomGlow(const wchar_t* iniPath, bool exactColours = true);
// Init's answer for the installed proxy: Present() and ReadCustomGlow of the RSMods.ini next to it.
bool CustomGlow();

// RSMods' custom string colours derive a string's glow from its Enabled colour as HSL(hue - 4, 1, 0.5)
// (CollectColors::GetGlowStringColor). For a hue of 0..3 (pure red) the hue goes negative, its HSL2RGB
// matches no sextant and keeps a stale colour, so that string's glow outline is near black. These are
// RSMods' own conversions, float for float, plus the corrected glow with the hue wrapped to 356..359.

// RSMods' RGB2HSL hue (int, truncated, 0..359). False for a grey (RSMods leaves the hue unset).
bool Hue(const float rgb[3], int* hue);
// RSMods' HSL2RGB. Leaves out untouched when the hue falls outside its six sextants (the bug).
void HslToRgb(float h, float s, float l, float out[3]);
// The glow RSMods intends for `enabled`: true and out = HSL((hue - 4 + 360) % 360, 1, 0.5) when
// `custom` (RSMods' custom string colours are in effect) and the hue is 0..3; else false, out = glow.
bool CorrectGlow(bool custom, const float enabled[3], const float glow[3], float out[3]);
}  // namespace rsxrrsmods

// Startup (RsxrColour_Start): 1 when RSMods is the proxy with its custom string colours on and not shaded
// from the game's colours (rsxrrsmods::CustomGlow); the GLW site is written and Rsxr_CallIn_GlowColour
// corrects only then.
extern "C" __declspec(dllexport) uintptr_t g_rsxr_glow_fix;
// The glow colour pointer Rnd_StringRenderer_UpdateGlow uses for string `s` (< 6) of colour manager `mgr`:
// a corrected copy of RSMods' glow (see above), else `glow` itself. Render thread.
extern "C" const float* __cdecl Rsxr_GlowFixPtr(const float* glow, const uint8_t* mgr, uint32_t s);
extern "C" __declspec(dllexport) void __cdecl Rsxr_Mid_GLW(RsxrMid::Context& c);
// CBUV 0x7A8590 (also CBSTR 0x598120) / CBRGB 0x7A8490 (hooks_bass.cpp): the per-player bass low-B slot (SetBassShift).
extern "C" __declspec(dllexport) void __cdecl Rsxr_Mid_CBUV(RsxrMid::Context& c);
extern "C" __declspec(dllexport) void __cdecl Rsxr_Mid_CBRGB(RsxrMid::Context& c);
// CBNFX 0x40CAD9 in Rnd_NoteFx_Init 0x40CAA0 (hooks_bass.cpp): the same remap for the note-hit effects' colour.
extern "C" __declspec(dllexport) void __cdecl Rsxr_Mid_CBNFX(RsxrMid::Context& c);
