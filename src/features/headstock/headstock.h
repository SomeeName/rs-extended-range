#pragma once
#include <cstdint>

// The extended headstock (docs/ARCHITECTURE.md section 5). The only header code outside this folder includes.
//
// The tuning pegs are a native 8-slot PegSet (pegset.h). Pegs 7 and 8 are extra stock slots. Peg 7 is loaded for every
// 6-string guitar, and the extra pegs are active on a guitar built with 7 or 8 strings.
// The headstock model (assetload.h). The stock frame's nif carries our in-line model as a culled rsxr_alt child, shown
// on a guitar that shows the 7th string. The model is built in the DLL from the user's own stock assets.

struct RsxrHookTable;
struct RsxrSetTable;

extern "C" {
__declspec(dllexport) extern uintptr_t g_rsxr_head_on;  // 1 loads peg 7, 0 only in the emulator tests
// The native PegSet. Set by Rsxr_Startup before any site is patched, cleared only by a failing startup check.
__declspec(dllexport) extern uintptr_t g_rsxr_native_pegset;
__declspec(dllexport) extern uintptr_t g_rsxr_asset_on;  // 1 after startup, 0 when an [assets] value was truncated
// LT1. The in-line byte (+0x0A) for the letter rule. 1 for a guitar showing the in-line headstock on a 3+3 frame, else
// info's own byte.
__declspec(dllexport) int __cdecl RsxrAsset_LetterInline(const uint8_t* info);
}

extern const RsxrHookTable kRsxrHeadstockHooks;
extern const RsxrHookTable kRsxrHeadstockCoreHooks;

namespace rsxrhead {
constexpr float kRaiseFadeIn = 0.75f;  // the stock fade-in duration (0x5AEB50)
}

// [assets] headstock7_file(_lh), headstock8_file(_lh), headstock7_wood, dir, suffix.
extern const RsxrSetTable kRsxrHeadstockSettings;
// The headstock's player settings, the extra tuning pegs status row and its Neck section (platform/uilayout.h).
struct RsxrUiTable;
extern const RsxrUiTable kRsxrHeadstockUi;

// Applies the native PegSet switch and the [assets] keys before any site is patched, and logs them.
void RsxrHeadstock_Configure(const wchar_t* iniPath);

// The pegs. want means the guitar was built with 7/8 strings.
void RsxrHead_Frame(uint8_t* guitar, bool want);
// Every N5 frame. With a [neck] spacing_* factor for this extended instrument, the headstock frame is narrowed and the
// pegs follow.
void RsxrHead_Width(uint8_t* guitar, bool extended);
void RsxrHead_ForgetWidth(const uint8_t* guitar);  // forgets without dereferencing the old frame
// The model. want means the guitar shows the 7th string this frame.
void RsxrAsset_HeadFrame(uint8_t* guitar, bool want);

// Overlay status, counted since startup.
struct RsxrHeadStats {
    int pegsets, loaded7, active7;
};

void RsxrHead_Stats(RsxrHeadStats* out);
void RsxrHead_ResetLog();
// Frees the per-guitar model state of the guitar whose strings are `gs`.
void RsxrAsset_ForgetStrings(const uint8_t* gs);
// The same by the guitar's address, without reading the guitar.
void RsxrAsset_ForgetGuitar(const uint8_t* guitar);
int RsxrAsset_LiveHeads();
// The color param of string_size_<string + 1> for string 6 or 7 while the guitar shows the edited model, or nullptr.
uint8_t* RsxrAsset_SegColour(uint8_t* guitar, uint32_t string);
