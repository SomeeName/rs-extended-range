#pragma once
#include "model/slots.h"
#include "platform/config.h"  // Rsxr_ParseRgb
#include "platform/midhook.h"
#include <cstdint>
#include <string>
#include <vector>

// String colors. This covers the native eight-column ColourManager (CM* sites), the extra strings' color bands in
// the gem ramp textures, and RSMods compatibility, which means its Extended Range color and its pure red glow (GLW).
// The logic is in rgb.cpp, native.cpp, ramp.cpp, rampstate.cpp, rsmods.cpp and glow.cpp. The hooks are in hooks.cpp
// and hooks_publish.cpp, and settings.cpp reads the [color] keys.

struct RsxrHookTable;
struct RsxrSetTable;

// String 6's ramp V per color mode, always kRsxrV6. It is only exported for the tools.
// The RGB array is [mode*3 + channel] from string6_color and string6_color_cb, set before any site is patched.
extern "C" __declspec(dllexport) float g_rsxr_v6[2];
extern "C" __declspec(dllexport) float g_rsxr_fx_rgb[6];
// Data references from ref sites, bound before any site is patched.
extern "C" __declspec(dllexport) uintptr_t g_rsxr_colormgr;      // &g_pRnd_ColorManager (X_CM)
extern "C" __declspec(dllexport) uintptr_t g_rsxr_texlist_cs;    // CRITICAL_SECTION* of the NiTexture list (X_TCS)
extern "C" __declspec(dllexport) uintptr_t g_rsxr_texlist_head;  // &list head (X_THEAD)

// The CM* sites are written only with g_rsxr_native_colours, and GLW only with g_rsxr_glow_fix.
extern const RsxrHookTable kRsxrColourHooks;
extern const RsxrHookTable kRsxrGlowHooks;
// The data references X_CM, X_TCS and X_THEAD.
extern const RsxrHookTable kRsxrColourRefHooks;

// ---- settings (settings.cpp)

// String 6's default color, a medium grey. The lighter C8C8C8 used up to beta.8 glared too much when vibrating.
// It is also an extended bass's low B.
constexpr uint32_t kRsxrDefaultColour = 0xA0A0A0;
// settings.cpp repeats it as ini text for package.ps1, and tests/test_settings.cpp checks that they match.
// The eighth string's default color in both modes.
constexpr uint32_t kRsxrDefaultColour7 = 0xFF66CC;  // pink, used by no stock or Extended Range string

extern const RsxrSetTable kRsxrColourSettings;
// The Colour tab and the gem ramp status rows.
struct RsxrUiTable;
extern const RsxrUiTable kRsxrColourUi;
// Player 0's color mode as "normal", "colourblind" or "unknown". The read is SEH-guarded.
const char* RsxrColour_ModeName();
// The same as 0 or 1. It is 0 while unknown.
uint32_t RsxrColour_Mode();

// [color] as read at startup. Colors are RRGGBB with an optional "#".
// Invalid text is logged and falls back to the default. For string6_color_cb the default is string6_color.
// Values of 255 or more characters are invalid, not truncated.
struct RsxrColourConfig {
    bool colorValid = true;                    // string6_color missing, empty or valid
    uint32_t string6Rgb = kRsxrDefaultColour;  // 0xRRGGBB
    std::wstring string6Raw;                   // for the log
    bool colorCbSet = false;                   // string6_color_cb present and non-empty
    bool colorCbValid = true;                  // string6_color_cb missing, empty or valid
    uint32_t string6RgbCb = kRsxrDefaultColour;
    std::wstring string6CbRaw;
    bool color7Valid = true;  // string7_color missing, empty or valid
    uint32_t string7Rgb = kRsxrDefaultColour7;
    bool color7CbValid = true;  // string7_color_cb missing, empty or valid
    uint32_t string7RgbCb = kRsxrDefaultColour7;
    bool rsmodsExtendedRange = true;  // use RSMods' Extended Range low B when available
    // String 6's note gem colors for the V6 band, set by RsxrColour_Start. They are the string colors, or RSMods'
    // custom note color for the low B.
    uint32_t gem6Rgb = kRsxrDefaultColour;
    uint32_t gem6RgbCb = kRsxrDefaultColour;
};

// Reads [color] from an ini path. nullptr gives the defaults.
RsxrColourConfig RsxrColour_ReadIni(const wchar_t* iniPath);
// The last startup read.
const RsxrColourConfig& RsxrColour_Config();
// At startup, before any site is patched, puts string 6's colors into the palette and turns native colors on.
// The ColourManager check may still turn them off later.
void RsxrColour_Configure();
// LogConfig writes the [color] summary line and LogInvalidText the lines for invalid text.
// Startup writes the [neck] string7_line line between the two.
void RsxrColour_LogConfig();
void RsxrColour_LogInvalidText();

// ---- startup (hooks.cpp)

// Runs after d3d9.dll appeared. It finds RSMods, resolves string 6's string and gem colors into cfg, stores the
// palette and sets g_rsxr_glow_fix.
void RsxrColour_Start(RsxrColourConfig& cfg);
// Runs after the sites are resolved and before any is written. The native layout is only valid for a manager the
// patched ctor builds, so a manager the game already built turns g_rsxr_native_colours off.
void RsxrColour_CheckManager(uint32_t d3d9Tick);
// Called only inside the patch freeze. Refuses an existing or unreadable manager or a stock build in progress.
// The anchors are CM5184F6 (constructor) and CM518AC4 (allocation).
bool RsxrColour_CanPatchFrozen(uintptr_t ctorSite, uintptr_t allocSite);
// Called once per resolved site. Stores addr in *ctorSite for CM5184F6 and in *allocSite for CM518AC4.
void RsxrColour_NoteFreezeAnchor(const char* siteId, uintptr_t addr, uintptr_t* ctorSite, uintptr_t* allocSite);
// Logs the first refusal from CanPatchFrozen after the freeze, since no locks may be taken while frozen.
void RsxrColour_LogPatchRefusal();

// ---- colour text and channels (rgb.cpp)

void Rsxr_RgbToFloats(uint32_t rgb, float out[3]);
// One channel of grey ramp line g recolored to color c around anchor a.
// g <= a gives (c*g + a/2)/a, else c + ((255-c)*(g-a) + (255-a)/2)/(255-a). It is the identity when c == a.
uint8_t Rsxr_Recolor(uint8_t g, uint8_t anchor, uint8_t c);

// ---- the native colour matrix (native.cpp, hooks_publish.cpp)

// The stock layout is CONFIRMED in fretgrid-tables.md section 4. The native layout keeps the stock six-column part
// up to 0xDD0 and appends [2][28][8] RGB pointers at 0xDD0 and UV floats at 0x14D0, for a size of 0x1BD0.
// The stock pointers alias the native RGB values for RSMods. Owned RGB lives as long as the process.
extern "C" __declspec(dllexport) uintptr_t g_rsxr_native_colours;

namespace rsxrcolour {
// The stock manager ends at 0xDD0, with [2][28][6] pointers at 0x350 and UVs at 0x890.
// Each native table is [kModes][kStates][kWidth] dwords, where kWidth is the string capacity.
constexpr uint32_t kModes = 2, kStates = 28, kWidth = rsxr::kStringCapacity;
constexpr uint32_t kTable = kModes * kStates * kWidth * 4;
constexpr uint32_t kPtr = 0xDD0;
constexpr uint32_t kUV = kPtr + kTable;
constexpr uint32_t kSize = kUV + kTable;
static_assert(kWidth != 8 || (kUV == 0x14D0 && kSize == 0x1BD0), "capacity 8 keeps the patched layout");
// In these UV states the extra slots hold the extra strings' own bands V6 and V7 from the first write on.
// In every other state the extra slots copy a stock slot. State 11 is the wire and 14 is an index.
constexpr uint32_t kBandStates[] = {15, 17, 21};

constexpr bool IsBandState(uint32_t state) {
    for (uint32_t s : kBandStates) {
        if (s == state) {
            return true;
        }
    }

    return false;
}

// The V bits CMUV writes into extra slot 6 or 7 of UV row mode * kStates + state when the game writes slot0Bits
// into slot 0. A band state gets the string's own band, any other state gets slot0Bits. The value is constant, so
// code that reads a V once, like tails and markers, never keeps a borrowed row.
uint32_t ExtraUVBits(uint32_t row, uint32_t slot, uint32_t slot0Bits);

// The color manager's colorMode per player, 0 normal and 1 colorblind (0x519680).
constexpr uint32_t kModeOff = 0x348;
constexpr uint32_t kModeStride = 4;
constexpr uint32_t kModePlayers = 2;

constexpr uint32_t ModeOffset(uint32_t player) {
    return kModeOff + kModeStride * player;
}

// mgr is non-null and player is 0 or 1.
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
void Publish(uint8_t* mgr);  // at manager build or palette change, never per query
// Called by the settings overlay. Publishes now on the thread that ran CMBUILD, else defers.
void PublishCurrent();
// Any thread. Only marks the palette as pending and never touches the manager.
void RequestPublish();
// Publishes a pending request into the finished manager. Does nothing on any thread but the one that ran CMBUILD.
void DrainPending();
void ResetThreadForTests();
// The native layout is only valid for a manager the patched ctor builds. ref is &g_pRnd_ColorManager (X_CM).
// Returns null when the game has not built its manager yet, else the existing stock manager.
void* ExistingManager(uintptr_t ref);
// Queues string 6's palette for both modes. After CMINIT only the manager thread applies it, before publication.
// At startup it is applied at once.
void SetPalette(const uint32_t rgb[2]);
// The eighth string's colors. The next Publish uses them.
void SetPalette8(const uint32_t rgb[2]);
uint32_t Colour8(uint32_t mode);
// Turned on while an extended-bass song is set up. Slot 4, the bass's low B, then takes string 6's colors, and slot
// 5, the high C, takes the stock slot 4's colors. The next Publish applies it.
void SetBassLowB(bool on);
// [color] bass_high_c_b. When on, the default, a six-string bass's high C uses a guitar's B string color. When off it
// keeps the high e color of slot 5. The next Publish applies it.
void SetHighCFromB(bool on);
bool HighCFromB();

// Marks that a player's instrument is a five- or six-string bass. The CBUV, CBRGB, CBSTR and CBNFX hooks then give that
// player's low B slot 6, so a guitar player's B string keeps slot 4 in co-op. C-lite sets it when it builds a profile.
void SetBassShift(unsigned player, bool on);

// The color slot of a string for a player whose bass low B is shifted. The low B moves from 4 to 6. With highCFromB
// the high C moves from 5 to 4, unless the song-wide swap already shows the stock slot 4 in slot 5.
// Integer only, because the light-mode getters' hooks call it.
constexpr uint32_t BassSlot(uint32_t string, bool shift, bool songSwap, bool highCFromB = true) {
    return !shift ? string : string == 4 ? 6u : string == 5 && highCFromB && !songSwap ? 4u : string;
}

// True when the song-wide swap is in place in the current manager.
bool BassSongSwap();

// The color states the co-op bass sites read. CONFIRMED: UI_GetChordDiagramStringColor 0x758384 reads state 1 and
// Rnd_StringRenderer_UpdateGlow 0x544384 reads state 3.
constexpr uint32_t kStateEnabled = 1;
constexpr uint32_t kStateDisabled = 2;
constexpr uint32_t kStateGlow = 3;
// An extended bass's added strings, as string and chord diagram column index.
constexpr uint32_t kBassLowB = rsxr::kStockBassStrings;
constexpr uint32_t kBassHighC = rsxr::kStockBassStrings + 1;

// The color slot of a string at a site with no player index, like the string glow and the chord diagram dots.
// With the song-wide swap in place the slot is unchanged. Without it, in co-op with a guitar player, an extended
// bass's strings take their per-player slots.
constexpr uint32_t CoopBassSlot(uint32_t string, bool extendedBass, bool songSwap, bool highCFromB) {
    return extendedBass && !songSwap ? BassSlot(string, true, false, highCFromB) : string;
}

// Packs an RGB as a chord diagram color, like UI_GetChordDiagramStringColor 0x758320 does. Each channel is the low
// byte of round(c * 255). CONFIRMED at 0x7583A2..0x7583C3.
uint32_t DiagramRgb(const float rgb[3]);
// The B_Color and HighE_Color values of an extended bass's chord diagram, for the low B and the high C.
// Returns false and leaves out alone when the swap is in place, so the stock values are right, or a color is missing.
bool BassDiagramColours(const uint8_t* mgr, uint32_t out[2]);
// The same for the game's current color manager.
bool BassDiagramColours(uint32_t out[2]);
// The LowB_Color and LowFs_Color values of a seven- or eight-string guitar diagram, from slots 6 and 7 in state 1.
// These are the highway colors, with RSMods and colorblind mode applied. Returns false when a color is missing.
bool ExtraDiagramColours(const uint8_t* mgr, uint32_t out[2]);
// The same for the game's current color manager.
bool ExtraDiagramColours(uint32_t out[2]);
// The B_Color and HighE_Color values of any other diagram while the song-wide swap is in place, from the stock slots
// 4 and 5. The swap stays until the next song or tuner, so without this a guitar diagram would show the low B's grey
// on its B row. Returns false when the swap is not in place.
bool GuitarDiagramColours(const uint8_t* mgr, uint32_t out[2]);
// The same for the game's current color manager.
bool GuitarDiagramColours(uint32_t out[2]);
}  // namespace rsxrcolour

void __cdecl RsxrColour_CMINIT(RsxrMid::Context& c);
void __cdecl RsxrColour_CMBUILD(RsxrMid::Context& c);
void __cdecl RsxrColour_CMUV(RsxrMid::Context& c);
void __cdecl RsxrColour_CMIX(RsxrMid::Context& c);
void __cdecl RsxrColour_CMFALL(RsxrMid::Context& c);

// ---- the ramp band model (ramp.cpp)

// The ramp model for the extra strings' bands, with no D3D or Windows calls.
// The stock ramps note_gradient_map.dds and gradient_map_additive.dds are 256x128, 16 rows of 8 lines, and the game
// samples row i at V = (2i+1)/32. We paint in place and only change lines that no stock V reads.

struct RsxrImage {
    unsigned w = 0, h = 0;
    std::vector<uint32_t> px;
};  // 0xAARRGGBB, row-major

struct RsxrTap {
    unsigned line;
    unsigned w4;
};  // weight in quarters

// The lines V = num/den reads on a level of height h, with D3D9 texel centers and clamp addressing, in ascending
// order. Bilinear gives the one or two lines with nonzero weight, point gives floor(V*h). The lines are exact.
// w4 is exact when the weight is a multiple of 1/4, else rounded into 1..3 so a nonzero tap never disappears.
std::vector<RsxrTap> RsxrRamp_Taps(unsigned num, unsigned den, unsigned h, bool bilinear);

constexpr unsigned kRsxrRampRows = 16;
// V6 per mode is 57/128 and 121/128.
constexpr unsigned kRsxrV6Num[2] = {57, 121};
constexpr unsigned kRsxrBandDen = 128;  // denominator of both bands, V6 and V7
constexpr float kRsxrV6[2] = {0.4453125f, 0.9453125f};
// V7, the eighth string's band, is 62/128 and 126/128. It sits in rows 7 and 15 past the stock taps. A level with 64
// lines has room for V6 but not for V7.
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

// A copy of stock with only the V6 taps repainted, and with rgb8 also the V7 taps, on each level where they miss every
// protected line. The new lines are Rsxr_Recolor of row kRsxrRow6 at that level. The grey value is the HSL lightness
// (max + min + 1) / 2, and alpha is copied. It stops at the first level where the V6 taps collide, and lower levels
// stay a plain copy.
RsxrRampBuild RsxrRamp_Build(const std::vector<RsxrImage>& stock, const uint32_t rgb[2],
                             const uint32_t* rgb8 = nullptr);

struct RsxrRampCheck {
    bool exact;
    bool v6Pure;
    unsigned changedLines;
    std::string why;
};

// exact means nothing changed outside the V6 taps and, with rgb8, the V7 taps. v6Pure means at least one level is
// painted and every such tap on those levels holds the recolored line. why holds the first problem found, or is empty.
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

// Only a managed 256x128 A8R8G8B8 or X8R8G8B8 texture with no usage bits is painted. Everything else, DXT included,
// is refused.
RsxrRampPlan RsxrRamp_Plan(const RsxrRampDesc& d);

// True when a painted ramp has unpainted mip levels below the painted ones. On a level with 32 lines or fewer the
// stock rows read every line, so a small distant gem would mix the band with rows 6 and 7. The stock and RSMods
// ramps have one level, so we only log it if it ever happens.
bool RsxrRamp_UnpaintedMips(unsigned levels, unsigned customLevels);

struct RsxrRowStats {
    unsigned nonUniformRows;  // rows whose lines differ
};

RsxrRowStats RsxrRamp_RowStats(const RsxrImage& level0);

// Per channel, a row's lowest and highest value and the largest difference between its lines in one column.
// A spread of 0 means an unpainted band in that row samples the same color as the row's own tap.
struct RsxrRowSpread {
    uint8_t lo[3], hi[3], spread[3];
};

RsxrRowSpread RsxrRamp_RowSpread(const RsxrImage& level0, unsigned row);

// What an RSMods note ramp holds in rows 7 and 15, where the bands sit. Only the point lines are checked, because
// the band lines may hold our colors from an earlier paint. FixedGrey is the stock ramp or RSMods' fixed grey.
// FollowsString5 means rows 7 and 15 equal rows 5 and 13, as with RSMods' rainbow notes. Other is never painted.
enum class RsxrRampKind : uint8_t { FixedGrey, FollowsString5, Other };

RsxrRampKind RsxrRamp_Kind(const RsxrImage& level0);
const char* RsxrRamp_KindName(RsxrRampKind k);

// ---- the ramp candidate table (rampstate.cpp)

// The table of stock ramp textures found in the engine's texture list, and counters logged at song setup.
// Texture pointers are only compared, never dereferenced.

// Embedded is an unnamed 256x128 texture of a NIF model, such as the neck targets' outline ramp. It is a candidate by
// size only, so its content is checked first. It is painted at its first bind, not eagerly.
enum class RsxrFamily : uint8_t { Note, Additive, Embedded };
// Pending is found but not painted yet, or needs a repaint after a color change. Busy is being painted by the render
// thread. Painted holds the current colors. Retry failed for now and is tried again at retryAtMs. Retired is a free
// slot with d3d = nullptr.
enum class RsxrCandState : uint8_t { Pending, Painted, Refused, Retry, Busy, Retired };

// The worker adds and retires entries. The render thread changes every other state and may retire too.
struct RsxrCand {
    void* volatile d3d;  // stock IDirect3DBaseTexture9*, compared only and revalidated before any use
    RsxrFamily family;
    volatile RsxrCandState state;
    bool logged;                // painted once, and the line for it was written
    uint32_t colourGeneration;  // colors of the last successful paint
    unsigned retries;
    uint32_t retryAtMs;
    uintptr_t obj;   // engine source texture, for revalidation
    char path[120];  // for the log
};

constexpr int kRsxrMaxCands = 32;
// Writers take a lock and Find is lock-free. Add reuses a Retired slot first, and fills a slot before it publishes
// the d3d pointer.
int RsxrCand_Add(void* d3d, RsxrFamily f, const char* path, uintptr_t obj = 0);  // -1 full; existing index if present
RsxrCand* RsxrCand_Find(const void* d3d);                                        // nullptr if unknown
int RsxrCand_Count();                                                            // slots in use, Retired included
RsxrCand* RsxrCand_At(int i);                                                    // nullptr outside [0, Count)
// Render thread. Moves Pending or Retry to Busy if c still holds d3d.
bool RsxrCand_Claim(RsxrCand* c, const void* d3d);
// Retires c if it still holds d3d. The worker (byOwner false) may retire any live state but Busy. The render thread
// owns Busy entries and may retire any live state.
bool RsxrCand_Retire(RsxrCand* c, const void* d3d, bool byOwner);
// The next Note or Additive candidate to paint before the game binds it, either Pending or due for a retry.
// Embedded candidates wait for their first bind.
RsxrCand* RsxrCand_NextEager(uint32_t nowMs);
// Render thread, after a color change. Sets every Painted entry back to Pending and returns how many.
unsigned RsxrCand_RepaintAll();
// Interlocked counters and the S4 log line. A paint is one in-place paint of a stock or RSMods ramp.
void RsxrRamp_CountPaint(bool ok);
void RsxrRamp_CountFault();
// candidates counts live entries, and pending includes Busy.
void RsxrRamp_LogStats();
// Empties the table and zeroes the counters.
void RsxrCand_ResetForTests();

// Defined by the ramp painter in d3d/swap_ramp.cpp.
// Any thread. The render thread's next SetTexture repaints the bands of every painted stock ramp with these colors.
// RSMods' ramps are repainted at their next bind.
void RsxrSwap_RequestRecolour(const uint32_t rgb[2]);

// Overlay status, render thread. The rsmods counts are RSMods ramps painted and left alone since start.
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
// RSMods 2.0 SeparateNoteColorsMode. The note gems use the string colors, the game's note colors, or RSMods' note
// palette.
enum class NoteMode { SameAsStrings = 0, Default = 1, Custom = 2 };
// RSMods' default for note0_CB, used when the key is missing.
constexpr uint32_t kString0CbDefault = 0xC12A2A;
constexpr uint32_t kNote0CbDefault = 0xC12A2A;
// A missing or invalid value is SameAsStrings, since RSMods 1.x has no such key. Custom also needs
// SeparateNoteColors=on, because RSMods ignores the palette otherwise.
NoteMode ReadNoteMode(const wchar_t* iniPath);
// The low B's note gem color from RSMods' note0_CB. It is valid only when RSMods is loaded, Extended Range is on
// and the mode is Custom. Otherwise the gems keep the string color.
Colour ReadNote(const wchar_t* iniPath, bool loaded);
// The extra strings' gem color, which is note when valid, else string.
const Colour& Gem(const Colour& string, const Colour& note);
void Resolve(const Colour& colour, bool enabled, uint32_t (&rgb)[2]);
// Startup only. Overlay changes use the cached result.
void Init();
const Colour& Cached();
// The color the gem ramps' string 6 band follows. Resolve it like Cached().
const Colour& CachedGem();
// True when the proxy is RSMods, which may bind its own note ramps.
bool Present();
// True if the DLL has RSMods' version resource or Audio Bridge's RSMods_BridgeDriverLog export. It is never run.
bool Identify(const wchar_t* proxyPath);
// dir + "RSMods.ini" when dir's xinput1_3.dll is RSMods, else "". dir ends with a backslash.
std::wstring IniIn(const std::wstring& dir);
// True when RSMods uses custom string colors (CustomStringColors=2).
bool ReadCustomGlow(const wchar_t* iniPath);

// What RSMods' settings next to its proxy ask for. Everything is empty when the proxy is not RSMods.
struct Installed {
    bool present = false;
    bool customGlow = false;
    Colour string;
    Colour note;  // RSMods 2.0's custom note color for the low B
};

// dir ends with a backslash. The proxy is never run.
Installed ReadInstalled(const std::wstring& dir);
// ReadCustomGlow for the installed proxy.
bool CustomGlow();

// Up to 2.0 RSMods derives a custom string's glow as HSL(hue - 4, 1, 0.5) in CollectColors::GetGlowStringColor. For a
// hue of 0..3 its HSL2RGB matches no sextant and returns the color it made just before, the string's Disabled color.
// Newer versions wrap the hue or shade the game's own glow. These are RSMods' own conversions plus the glow with the
// hue wrapped to 356..359.

// RSMods' RGB2HSL hue, truncated to 0..359. False for a grey, where RSMods leaves the hue unset.
bool Hue(const float rgb[3], int* hue);
// RSMods' HSL2RGB. Like RSMods, it leaves out untouched when the hue misses all six sextants.
void HslToRgb(float h, float s, float l, float out[3]);
// The glow RSMods intends, from the string's Enabled, Disabled and glow colors in the color manager. Returns true with
// the wrapped hue when the hue is 0..3 and the glow is a copy of the Disabled color. RSMods' rainbow strings show one
// color in all three states and are left alone. Otherwise returns false and out = glow.
bool CorrectGlow(const float enabled[3], const float disabled[3], const float glow[3], float out[3]);
}  // namespace rsxrrsmods

// 1 when RSMods is the proxy with custom string colors. Only then is GLW written.
extern "C" __declspec(dllexport) uintptr_t g_rsxr_glow_fix;
// The glow color pointer Rnd_StringRenderer_UpdateGlow uses for string s below 6. It is a corrected copy of RSMods'
// glow, or glow itself. Render thread.
extern "C" const float* __cdecl Rsxr_GlowFixPtr(const float* glow, const uint8_t* mgr, uint32_t s);
extern "C" __declspec(dllexport) void __cdecl Rsxr_Mid_GLW(RsxrMid::Context& c);
// CBUV 0x7A8590, CBSTR 0x598120 and CBRGB 0x7A8490 give a bass player's low B its own slot.
extern "C" __declspec(dllexport) void __cdecl Rsxr_Mid_CBUV(RsxrMid::Context& c);
extern "C" __declspec(dllexport) void __cdecl Rsxr_Mid_CBRGB(RsxrMid::Context& c);
// CBNFX 0x40CAD9 in Rnd_NoteFx_Init 0x40CAA0 does the same for the note-hit effects' color.
extern "C" __declspec(dllexport) void __cdecl Rsxr_Mid_CBNFX(RsxrMid::Context& c);
