#pragma once
#include "model/slots.h"
#include "model/switches.h"
#include "platform/field.h"
#include <cstdint>

// Native N-slot GuitarStrings. Each added string is one more stock string object and ghost, owned by the
// GuitarStrings and driven by the stock string loops.
//
// The guitar ctor 0x5925F0 allocates the larger objects at sites GSA1, GSC1 and GIA1.
// GuitarStrings grows from 0x40 to kGsSize. The stock main[0..5] at +4 and ghost[0..5] at +0x1C stay valid
// aliases. The native main[8] is at +0x40, ghost[8] at +0x60, glow[8] at +0x80 and the tail at +0xA0. The marker
// 'RX' sits in stock padding at +0x3A and the magic at +0xAC.
// InstrumentInfo grows from 0x38 to kInfoSize, with the active count at +0x40, the loaded count at +0x41 and the
// magic at +0x44. The stock count at +0x0B holds the build count, 7 or 8 on an extended guitar and 5 or 6 on an
// extended bass. RefreshBuildCounts caps it at 6 when the native strings are incomplete.
// The stock loops are copied with their array offsets and count byte moved. Their GS* entry hooks run the copy for
// a native GuitarStrings and the stock code otherwise.
// A guitar loads all 8 strings, and its active count is the build count (6, 7 or 8). A bass loads and shows its build
// count. Without the publication ports both counts follow the count at +0x0B.

extern "C" {
// string7 defines and registers these. They are declared here because the native strings use them.
__declspec(dllexport) extern uintptr_t g_rsxr_fn_alloc;    // X_ALLOC   0x8F9D40 cdecl(size, 0)
__declspec(dllexport) extern uintptr_t g_rsxr_fn_strctor;  // X_STRCTOR 0x598220 ESI=this, EAX=kind
__declspec(dllexport) extern uintptr_t g_rsxr_fn_shape;    // X_SHAPE   0x5996A0 stdcall(obj, info, s)
__declspec(dllexport) extern uintptr_t g_rsxr_string7_on;  // [neck] string7_line
__declspec(dllexport) extern uintptr_t g_rsxr_fn_attach;   // X_ATTACH 0x594530 ECX = info, cdecl(s, &vec3) -> AL
// Strings 6 and 7 as [mode][string - 6][state 1 lit, 2 dimmed, 3 glow][rgb]. Only the glow entry is still read,
// by Rsxr_CallIn_GlowColour. The lit and dimmed colors come from the native color matrix.
__declspec(dllexport) extern float g_rsxr_ns_rgb[2 * 2 * 3 * 3];
// The atlas row v_positionString of the seventh and eighth strings, for 0x541880 (GRM3).
__declspec(dllexport) extern float g_rsxr_ns_v[2];

// Called from the stubs, cdecl, never throw. RsxrGs_Use returns 1 to run the native copy. reg is the GuitarStrings,
// or the renderer or context the kind names. a1 and a2 are the first two stack arguments.
__declspec(dllexport) int __cdecl RsxrGs_Use(uint32_t kind, uint8_t* reg, uint32_t a1, uint32_t a2);
// GSC1 gives a GuitarStrings the stock ctor just built the native layout. NULL does nothing. Returns gs.
__declspec(dllexport) uint8_t* __cdecl RsxrGs_Construct(uint8_t* guitar, uint8_t* gs);
// GIA1, called for an InstrumentInfo allocated with kInfoSize, before its stock ctor.
__declspec(dllexport) void __cdecl RsxrGs_InfoAllocated(uint8_t* info);
// GIZ1 returns the free size of an InstrumentInfo and unregisters a native one.
__declspec(dllexport) uint32_t __cdecl RsxrGs_InfoFreeSize(uint8_t* info);
// 1 for an InstrumentInfo with the native tail. Check it before you read the tail or write the publication to it. A
// stock info ends at 0x38, so an unchecked access touches other memory.
__declspec(dllexport) int __cdecl RsxrGs_InfoNative(const uint8_t* info);
// Each loaded extra slot has an entity and the stock loaded-model flag at +0x50.
__declspec(dllexport) int __cdecl RsxrGs_ExtraReady(uint8_t* guitar);
__declspec(dllexport) int __cdecl RsxrGs_ExtraWhy(uint8_t* guitar);
// Entry dispatch for the GS* mid-hooks and string7's chord pluck. Returns the native copy or the trampoline.
__declspec(dllexport) uintptr_t __cdecl RsxrGs_Target(uint32_t kind, uint8_t* reg, uint32_t a1, uint32_t a2);
// GRM1, the number of main strings 0x541880 collects meshes for.
__declspec(dllexport) uint32_t __cdecl RsxrGs_MeshCount(uint8_t* gs);
// The headstock segment color handle of string s >= 6 from the edited model, or nullptr.
__declspec(dllexport) uint8_t* __cdecl RsxrGs_SegHandle(uint8_t* guitar, uint32_t s);
// The attach point of an added string, extrapolated from strings 0 and 1. Returns 1 when written.
__declspec(dllexport) int __cdecl RsxrGs_AttachExt(uint8_t* info, uint32_t s, float* out);
// The stock attach point scaled about the center of the stock rows to the instrument's [neck] spacing_* setting.
// Returns -1 with no setting, for a nested query or when one of its own attach queries fails, so the caller answers as
// stock. Else 0 or 1 like the stock query.
__declspec(dllexport) int __cdecl RsxrGs_AttachSpaced(uint8_t* info, uint32_t s, float* out);
// Sets the added string's atlas row after the stock 0x5996A0. Called for s >= 6, or 4 and 5 on a bass.
__declspec(dllexport) void __cdecl RsxrGs_ShapeDone(uint8_t* obj, uint32_t s);
}

enum RsxrGsKind : uint32_t {
    kGsFree,
    kGsBind,
    kGsUnload,
    kGsLoad,
    kGsFadeOut,
    kGsFadeIn,
    kGsXform,
    kGsWorld,
    kGsUpdate,
    kGsReset,
    kGsPluck,
    kGsVib,
    kGsInitCol,
    kGsDim,
    kGsGlow,
    kGsHeadCol,
    kGsKinds
};

namespace rsxrgs {
constexpr uint32_t kStockGsSize = 0x40;
// Three [kStringCapacity] dword arrays after the stock 0x40 bytes. tools/gen_fncopy.py uses the same formulas.
constexpr uint32_t kMain = kStockGsSize;
constexpr uint32_t kGhost = kMain + 4 * rsxr::kStringCapacity;
constexpr uint32_t kGlow = kGhost + 4 * rsxr::kStringCapacity;
constexpr uint32_t kTail = kGlow + 4 * rsxr::kStringCapacity;  // four u8 fields
static_assert(rsxr::kStringCapacity != 8 || (kGhost == 0x60 && kGlow == 0x80 && kTail == 0xA0),
              "capacity 8 keeps the patched layout");
static_assert(kGhost - kMain <= 0x80, "GSFR reads main at a disp8 below ghost");
constexpr uint32_t kTailShown = kTail + 0;      // the count the last frame showed, 0 before the first
constexpr uint32_t kTailLoadGen = kTail + 1;    // counts the loads of the added strings
constexpr uint32_t kTailCulledGen = kTail + 2;  // load generation the frame hooks last handled
constexpr uint32_t kTailComplete = kTail + 3;   // 1 when every added string object exists
constexpr uint32_t kGuitar = 0xA4;
constexpr uint32_t kInfo = 0xA8;
constexpr uint32_t kMagicOff = 0xAC;
constexpr uint32_t kGsSize = 0xB0;
constexpr uint32_t kGsFadedOut = 0x38;   // u8, non-zero once the stock strings faded out
constexpr uint32_t kGsFadedIn = 0x39;    // u8, non-zero once the stock strings faded in
constexpr uint32_t kMarkerOff = 0x3A;    // u16 in stock padding
constexpr uint16_t kMarker = 0x5852;     // "RX"
constexpr uint32_t kMagic = 0x47585352;  // "RSXG"
constexpr int kCapacity = int(rsxr::kStringCapacity);
constexpr int kStock = 6;
constexpr uint32_t kStockInfoSize = 0x38;
// InstrumentInfo perStringMode holds the bend direction as a u32 per string at +0x20. The native tail extends it to
// the capacity, then holds the counts and the magic.
constexpr uint32_t kInfoStringMode = 0x20;
constexpr uint32_t kInfoActive = kInfoStringMode + 4 * rsxr::kStringCapacity;
constexpr uint32_t kInfoLoaded = kInfoActive + 1;
constexpr uint32_t kInfoMagicOff = kInfoActive + 4;
constexpr uint32_t kInfoSize = kInfoMagicOff + 4;
static_assert(rsxr::kStringCapacity != 8 || (kInfoActive == 0x40 && kInfoLoaded == 0x41 && kInfoSize == 0x48),
              "InstrumentInfo tail the byte patches use at capacity 8");
static_assert(kInfoLoaded < 0x80, "the relocated loops read the counts at a disp8");
constexpr uint32_t kInfoMagic = 0x49585352;  // "RSXI"
constexpr uint32_t kObjEntity = 0x04;        // string object: its scene entity, null while unloaded
constexpr uint32_t kObjHighlight = 0x6D;     // string object: u8, tuner highlight read by 0x544261
constexpr uint32_t kObjLoaded = 0x50;        // string object: u8, non-zero once the string is loaded

using rsxrmem::UncheckedField;

using rsxrmem::UncheckedRead;

bool IsNative(const uint8_t* gs);

inline uint8_t* Child(const uint8_t* gs, int s, bool ghost) {
    return *reinterpret_cast<uint8_t* const*>(gs + (ghost ? kGhost : kMain) + 4 * s);
}

// Turns the stock ctor's layout into the native one, given the two added objects of each kind.
void InitTail(uint8_t* gs, uint8_t* guitar, uint8_t* info, uint8_t* const extraMain[2], uint8_t* const extraGhost[2]);
// Sets the loaded and active counts from the build count at +0x0B. A guitar loads all 8 strings, a bass its build
// count.
void RefreshCounts(uint8_t* info);

// Rnd_GetStringAttachPoint 0x594530 answers strings below this count from the skeleton, and added strings
// extrapolate. A bass has 4. CONFIRMED by a crash where bass string 4 read a missing entry.
inline uint32_t StockAttachCount(const uint8_t* info) {
    return rsxr::StockStrings(info && rsxr::IsBassKind(info[rsxr::kInfoKind]));
}

// The near and far stock strings an extended bass string continues from. The low B uses 0 and 1, the high C 3 and 2.
inline void BassAttachRows(uint32_t s, uint32_t* nearRow, uint32_t* farRow) {
    *nearRow = rsxr::kBassNeighbour[s == 4 ? 4 : 5];
    *farRow = *nearRow == 0 ? 1u : 2u;
}

// The atlas row of an extended bass string. The low B reuses the E row and the high C the G row.
// CONFIRMED: Rnd_VPositionBass 0x1199D8C holds 0.0, 0.1, 0.2 and 0.3.
inline float BassStringRow(uint32_t s) {
    return s == 4 ? 0.0f : 0.3f;
}

// a0 + (s - 5) * (a0 - a1) continues the spacing of strings 0 and 1. The headstock segment string_size_7 ends at
// this point, so the neck string and its segment meet like the stock ones.
inline void ExtrapolateAttach(const float a0[3], const float a1[3], uint32_t s, float out[3]) {
    const float k = float(int(s) - 5);

    for (int i = 0; i < 3; ++i) {
        out[i] = a0[i] + k * (a0[i] - a1[i]);
    }
}
}  // namespace rsxrgs

// Called by N5 every frame. With native publication the guitar shows its build count. False when not native.
bool RsxrGs_Frame(uint8_t* guitar, uint8_t* gs);
// String s >= 6 if it is active and has its model and shader params, else nullptr.
uint8_t* RsxrGs_Active(uint8_t* gs, int s, bool ghost);
// Turns native strings on at startup. RsxrGs_Prepare may still turn them off.
void RsxrGs_Configure();
bool RsxrGs_BuildCopies();
// Builds the copies before any site is written. A copy that differs from the generated one turns native strings off.
void RsxrGs_Prepare();

struct RsxrGsStats {
    int native;  // native GuitarStrings alive now
};

void RsxrGs_Stats(RsxrGsStats* out);

struct RsxrHookTable;
extern const RsxrHookTable kRsxrStringsHooks;

// Called when a native GuitarStrings is freed, so other features drop their per-guitar state. Set by src/registry.cpp.
extern void(__cdecl* const kRsxrGsFreed)(void* gs);
