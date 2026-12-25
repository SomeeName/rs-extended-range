#pragma once
#include "features/headstock/assetload.h"
#include "features/headstock/pegset.h"
#include "features/scene/scene.h"
#include "model/instrument.h"
#include "platform/log.h"
#include "platform/safecopy.h"
#include <cstdint>
#include <intrin.h>

// Scene-graph helpers of the assetload modules. NiAVObject and NiNode offsets of the 2022 build, guarded reads and
// the lookups of rsxr_alt and of named nodes.
namespace rsxrasset {
constexpr uint32_t kFlags = 0x20;       // NiAVObject u16 flags, bit 0 APP_CULLED
constexpr uint32_t kChildren = 0xD8;    // NiNode children base pointer
constexpr uint32_t kChildSlots = 0xDC;  // u16 slot count (max size)
constexpr uint32_t kName = 0x10;        // NiObjectNET name, NiFixedString handle = char*
constexpr uint32_t kRefCount = 4;

using rsxr::kGuitarHead;
using rsxr::kGuitarInfo;
using rsxr::kGuitarStrings;
using rsxrhead::kHeadFrame;
constexpr uint32_t kInfoInverted = 8;  // InstrumentInfo: InvertGuitarStrings
constexpr uint32_t kInfoLefty = 9;
constexpr uint32_t kInfoInline = 0x0A;
using rsxr::kInfoStrings;

inline void SetCulled(uint8_t* node, bool culled) {
    uint16_t f = Rsxr_SafeRead<uint16_t>(node, kFlags);
    const uint16_t want = uint16_t(culled ? (f | 1u) : (f & ~1u));

    if (want != f) {
        Rsxr_SafeStore(node + kFlags, &want, sizeof want);
    }
}

// NiPointer-style reference counting. No destructor runs here.
inline void AddRef(void* obj) {
    _InterlockedIncrement(reinterpret_cast<volatile long*>(static_cast<uint8_t*>(obj) + kRefCount));
}

inline void DropRef(void* obj) {
    _InterlockedDecrement(reinterpret_cast<volatile long*>(static_cast<uint8_t*>(obj) + kRefCount));
}

// Whether obj is a scene node or mesh. Effects stay.
inline bool IsNodeOrMesh(const uint8_t* obj) {
    return rsxrscene::IsKindOf(obj, "NiNode") || rsxrscene::IsKindOf(obj, "NiMesh");
}

// Calls fn(child) for every non-null child in the first 32 slots of an NiNode, until fn returns false.
template <class Fn>
void EachChild(const uint8_t* node, Fn fn) {
    const unsigned slots = Rsxr_SafeRead<uint16_t>(node, kChildSlots);
    uint8_t** kids = Rsxr_SafeRead<uint8_t**>(node, kChildren);

    for (unsigned i = 0; kids && i < slots && i < 32; ++i) {
        uint8_t* c = Rsxr_SafeRead<uint8_t*>(kids, 4 * i);

        if (c && !fn(c)) {
            return;
        }
    }
}

// The top object of a loaded nif resource, or nullptr.
uint8_t* TopObject(const void* res);
// X_FIXSTR 0x91CBF0, guarded. The NiFixedString handle (+1 ref) for `text`, nullptr on a fault.
const char* MakeFixedString(const char* text);
// The rsxr_alt node, breadth-first in the first 3 levels below `root`.
uint8_t* FindAlt(uint8_t* root, const char* altName = kAltName);
// The node named `want`, depth-first, at most 256 nodes.
uint8_t* FindByName(uint8_t* root, const char* want);
// Renames a node. The old name reference leaks.
void Rename(uint8_t* node, const char* to);
}  // namespace rsxrasset
