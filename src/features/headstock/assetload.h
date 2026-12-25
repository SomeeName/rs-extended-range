#pragma once
#include "features/headstock/headstock.h"
#include "platform/build.h"
#include <cstdint>
#include <string>
#include <vector>

// The extended headstock model (docs/ARCHITECTURE.md, issue #17), the parts headstock.h doesn't export.
//
// A guitar's headstock frame is one entity whose scene graph is a clone of the NIF the resource manager loaded. That
// master is loaded once and cached, so a per-song file swap would never be seen. Both models live in the one master
// instead, and every guitar's frame clone carries them.
//
// AL1 hooks the nif memory handler Res_NifMemHandler 0x4A8560, cdecl(name, buf, size, ctx), whose resource holds the
// NiStream at +0x0C. After the stock load, the extended model is loaded with the same handler and name, so its texture
// names resolve in the stock folder. Its "Scene Root" is renamed rsxr_alt, culled and attached as the last child of
// the stock top object. Every clone of that master then carries both models, and the stock part comes first, so the
// stock name lookups (string_size_%d, Locator_Peg_%d) still bind the stock nodes.
//
// The model is [assets] headstock8_file, by default our brandless 8-peg rsxr_inline8.nif in rsxr\headstock. It
// replaces the right-hand frame of either headstock option, in-line or 3+3. Its extra textures are registered first
// through the game's dds handler (X_DDSH 0x4A81D0) under "<stock folder>/<name>", read through the game's NiFile
// adapter over an in-memory IFile of ours. The 7-peg headstock7_file is merged next to it as rsxr_alt5 for 7-string
// guitars, and is the main model when the 8-peg one is missing. A bass frame gets rsxr_bass6 / rsxr_bass5 the same
// way. The *_lh keys hold the left-handed twins. Otherwise the edited-file rule <dir>\<base><suffix>.nif applies.
//
// N5 runs RsxrAsset_HeadFrame every frame. A guitar that shows more than six strings un-culls rsxr_alt or rsxr_alt5
// and culls its stock siblings, otherwise the reverse. While shown, the six headstock segment param objects
// (Rnd_Headstock +0x20 + s*4) point at rsxr_alt's string_size_<6-s> extra data. string_size_7 and _8 get their own
// params and their string's color every frame, like Rnd_Headstock_UpdateSegmentColours 0x58E4F0 does. The PegSet
// slots' locators point at rsxr_alt's Locator_Peg_<s+1>. All of it is undone when the model is hidden again.
// With a truncated [assets] value g_rsxr_asset_on is 0, AL1 replays stock and nothing is read.

extern "C" {
__declspec(dllexport) extern uintptr_t g_rsxr_fn_fixstr;  // X_FIXSTR 0x91CBF0 NiFixedString create, cdecl(const char*)
// X_STRPARAMS 0x5998F0 Rnd_SetStringShaderParams, EAX = param object, cdecl(info, slot, mesh)
__declspec(dllexport) extern uintptr_t g_rsxr_fn_strparams;
// X_DDSH 0x4A81D0 the nidds stream handler, cdecl(name, NiBinaryStream*, ctx), resource +0x0C = texture
__declspec(dllexport) extern uintptr_t g_rsxr_fn_dds;
// X_NFCTOR 0x49FF90 Res_NiFileAdapter_Ctor (ESI = 0x1C adapter, EDI = IFile*) and X_NFDTOR 0x4A0030 (ECX = adapter).
// The dds handler reads through this NiFile, as Res_ParseFileJob_Load 0x4A7BC4 builds it.
__declspec(dllexport) extern uintptr_t g_rsxr_fn_nfctor;
__declspec(dllexport) extern uintptr_t g_rsxr_fn_nfdtor;
// AL1 replaces the stock handler call with it while g_rsxr_asset_on is set, same cdecl signature.
__declspec(dllexport) void* __cdecl Rsxr_NifHandler(const char* name, const void* buf, uint32_t size, void* ctx);
// Calls the stock handler through the replayed entry bytes of AL1.
__declspec(dllexport) void* __cdecl Rsxr_NifHandlerStock(const char* name, const void* buf, uint32_t size, void* ctx);
}

namespace rsxrasset {
constexpr uint32_t kResStream = 0x0C;        // nif resource (vtable 0x11A3560), +0x0C NiStream*
constexpr uint32_t kResTexture = 0x0C;       // dds resource (0x4AA170), +0x0C NiSourceTexture
constexpr uint32_t kStreamTop = 0x15C;       // NiStream top objects (NiTLargeObjectArray +0x158, +4 base)
constexpr uint32_t kStreamTopCount = 0x164;  // NiStream top object count (0x9ED070 / 0x9EFBE0)
constexpr uint32_t kNodeAttach = 0xA0;       // NiNode vtbl+0xA0 AttachChild(child, bFirstAvail) ret 8 (0x9DFD20)
constexpr uint32_t kParent = 0x24;           // NiAVObject parent (0x9E22F0)
constexpr uint32_t kNiFileSize = 0x1C;       // Res_NiFileAdapter (vtable 0x11A3220), +0x18 IFile*
constexpr const char* kAltName = "rsxr_alt";
// The second model of a frame, for one string fewer. The 5-string bass next to the 6-string one, or the 7-peg guitar
// model next to the 8-peg one.
constexpr const char* kAltNameFewer = "rsxr_alt5";
constexpr RsxrVA kPGH1Skip{0x54338A};  // PGH1: the pass's own next-mesh path (mov eax,[esi+0x10])
// dir is relative to the DLL's folder, the game folder.
constexpr const wchar_t* kDefaultDir = L"rsxr\\headstock\\";
constexpr const wchar_t* kDefaultSuffix = L"_7inline";
// Our own brandless in-line 7-string headstock (rsxr-headstock, MIT). The .nif is built from the user's own stock
// model and is not shipped.
constexpr const wchar_t* kDefaultFile7 = L"rsxr_inline7.nif";
constexpr const wchar_t* kDefaultFile7Lh = L"rsxr_inline7_lh.nif";
// Eight strings use the 8-peg in-line model with Locator_Peg_1..8 and string_size_1..8.
constexpr const wchar_t* kDefaultFile8 = L"rsxr_inline8.nif";
constexpr const wchar_t* kDefaultFile8Lh = L"rsxr_inline8_lh.nif";

// The ini keys and default files of the merged in-line model, 8-peg with eight strings on, else 7-peg.
struct ModelFiles {
    const wchar_t* key;
    const wchar_t* keyLh;
    const wchar_t* file;
    const wchar_t* fileLh;
    uint32_t pegs;  // the pegs a guitar's PegSet can seat on the model
};

inline ModelFiles ModelFilesFor(bool eight) {
    return eight ? ModelFiles{L"headstock8_file", L"headstock8_file_lh", kDefaultFile8, kDefaultFile8Lh, 8}
                 : ModelFiles{L"headstock7_file", L"headstock7_file_lh", kDefaultFile7, kDefaultFile7Lh, 7};
}

// The peg count of a hand's in-line model. 8 when its file exists, else 7 when that one exists, else 0.
inline uint32_t PickModelPegs(bool eightPresent, bool sevenPresent) {
    return eightPresent ? 8u : sevenPresent ? 7u : 0u;
}

constexpr float kDefaultWood = 0.6f;  // [assets] headstock7_wood default. The owner found the wood too bright

// Noteway draw layer (issue #23). GRNoteway3DRenderView_Render 0x534B30 sorts by layer * 100000 + camera depth and
// draws the highest first. The layer is the u16 at +0x20 of the object's NiProperty of type 0xC (vtable 0x11A79B0),
// 1 without one. Stock Rnd_Headstock_LoadStringMeshes 0x58E090 gives string_size_1..6 the layer
// `InvertGuitarStrings ? 0 : 11` (issue #623, CONFIRMED 0x58E1A8..0x58E1B7, the setter call at 0x58E2FC).
// In normal order 11 draws them before the fret bars (layer 10), so the nut covers their ends. string_size_7 kept the
// nif's 1 and drew over the nut (issue #23).
// In reversed order the loader turns the frame 180 degrees, so the wood sits between camera and strings, and layer 0
// draws the strings after the wood.
// The loader never reaches the edited model's segments, so every shown frame they get the layer of the culled stock
// slot-0 segment (SegmentLayer).
constexpr uint32_t kPropList = 0xB8;       // NiAVObject property list, nodes {next, ?, property}
constexpr uint32_t kLayerValue = 0x20;     // layer property: u16 layer
constexpr int kLayerType = 0xC;            // NiProperty vtbl+0x48 type of the layer property
constexpr uint16_t kSegLayerNormal = 11;   // the loader's segment layer in normal order
constexpr uint16_t kSegLayerReversed = 0;  // the same in reversed order

// The layer the stock loader gives string_size_1..6.
inline uint16_t StockSegLayer(bool reversed) {
    return reversed ? kSegLayerReversed : kSegLayerNormal;
}

// The layer for the edited model's segments. The stock slot-0 segment's layer when it has one, else the loader's rule.
inline uint16_t SegmentLayer(bool stockHasLayer, uint16_t stockLayer, bool reversed) {
    return stockHasLayer ? stockLayer : StockSegLayer(reversed);
}

using PropTypeFn = int (*)(const uint8_t* prop);
// The game's own type query (vtbl+0x48, thiscall), -1 on a fault.
int GamePropType(const uint8_t* prop);
// The first property of obj's list of type `type`, nullptr if none or on a fault. At most 64 nodes.
uint8_t* FindProperty(const uint8_t* obj, int type, PropTypeFn typeOf);
// obj's layer into *value. False without a layer property or on a fault.
bool ReadLayer(const uint8_t* obj, PropTypeFn typeOf, uint16_t* value);
// Sets obj's layer. 1 written with *was = old value, 0 already equal, -1 no layer property.
int SetLayer(uint8_t* obj, uint16_t value, PropTypeFn typeOf, uint16_t* was);
}  // namespace rsxrasset

// Startup. Reads [assets] once: the model files of both hands, dir, suffix, headstock7_wood and selfbuild. Also finds
// RSMods.ini and plans the self-builds. An extended instrument always shows the mod's headstock when a model is there.
void RsxrAsset_Configure(const wchar_t* iniPath);
// RSMods' Remove Headstock option in RSMods.ini. RSMods only knows the stock models, so the mod hides its own
// headstock at the same times.
enum class RsmodsHead { kShown, kInSong, kAlways };
RsmodsHead RsxrAsset_RsmodsHeadstock(const wchar_t* rsmodsIni);

// Whether the headstock is hidden the way RSMods hides the stock one. kAlways, or kInSong while no tuner holds it.
inline bool RsxrAsset_RsmodsHides(RsmodsHead mode, bool inTuner) {
    return mode == RsmodsHead::kAlways || (mode == RsmodsHead::kInSong && !inTuner);
}

// The current RSMods setting, kShown when RSMods isn't the proxy. RSMods.ini is read again at most once a second
// when it changed. Game thread.
RsmodsHead RsxrAsset_RsmodsNow();
// The edited file for a game resource name, dir + "foo" + suffix + ".nif". Empty when the name is not a guitar .nif
// or is unsafe.
std::wstring RsxrAsset_EditedPath(const char* name, const std::wstring& dir, const std::wstring& suffix);
// The extended-bass model for a bass frame built with `strings`, "" otherwise. `leftHanded` tells if it is the _lh
// twin.
std::wstring RsxrAsset_BassPath(const char* name, const std::wstring& dir, unsigned strings,
                                bool* leftHanded = nullptr);

// One headstock layout from the game's headstock option whose frame the in-line model replaces. folder is the
// frames' package folder, stockRh/stockLh the stock part under "Scene Root" that Show() culls. The seat is the same in
// every row, so there is no attach transform. peg names the option's own peg model when it isn't in-line (3+3:
// peg_bakelite). The handler merges the in-line peg into it and Show() swaps it per peg.
struct HeadLayout {
    const char* option;
    const char* folder;
    const char* stockRh;
    const char* stockLh;
    const char* peg;
};

extern const HeadLayout kLayouts[];
constexpr int kLayoutCount = 2;
// The row whose folder a game resource .nif is directly in, and whether it is the _lh twin. nullptr if none. The
// handler also checks the stock tree's node names.
const HeadLayout* RsxrAsset_LayoutOf(const char* name, bool* leftHanded);
// The non-in-line peg model of a layout row, like guitar_standard/peg_bakelite.nif.
bool RsxrAsset_IsLayoutPeg(const char* name);
// PGH1. 1 if the peg mesh or an ancestor is culled and is rsxr_alt or its sibling, else 0. Reads only node fields.
extern "C" __declspec(dllexport) int __cdecl RsxrAsset_PegMeshHidden(const uint8_t* mesh);
// Reads a self-built path only after the builder publishes state 2. Before that the string may still change on
// another loader thread, so it returns empty.
std::wstring RsxrAsset_PublishedPath(const std::wstring& path, volatile long* state);
// One owner for build output that several jobs share. The first caller runs `build`, others wait up to waitMs for its
// result instead of writing the same files. state is 0 untried, 1 building, 2 built, 3 failed. Returns whether the
// output is available. Never throws.
bool RsxrAsset_RunOnce(volatile long* state, bool (*build)(void*), void* context, unsigned waitMs);
// headstock7_file value to a path, "" for none/off/0/empty. A relative name is relative to dir.
std::wstring RsxrAsset_ResolveFile(const std::wstring& value, const std::wstring& dir);
// [assets] dir value to a folder. "" gives kDefaultDir, an absolute value is kept, a relative one is relative to
// dllDir.
std::wstring RsxrAsset_ResolveDir(const std::wstring& value, const std::wstring& dllDir);
// Every distinct .dds base name in a NIF's bytes, in order of first appearance. Throws std::length_error above 256.
std::vector<std::string> RsxrAsset_DdsNames(const uint8_t* buf, size_t size);
// "data/assets/x/model.nif" -> "data/assets/x/".
std::string RsxrAsset_FolderOf(const char* name);
// The same for a wide path, "" without a separator.
std::wstring RsxrAsset_FolderOfPath(const std::wstring& path);
// Darkens a DXT1 .dds in place by k (0 < k < 1). Both RGB565 end points of every block are scaled, and a block whose
// end-point order would flip is swapped back with remapped indices, so no block changes mode. False for anything else.
bool RsxrAsset_ScaleDxt1(uint8_t* dds, size_t size, float k);
// Whether headstock7_wood applies to a texture, the wood's base color and not a gloss or normal map.
bool RsxrAsset_IsWoodColour(const std::string& name);
