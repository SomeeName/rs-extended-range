// Chord-diagram glue. DGB, DGM and DGS write keys with the game's dictionary functions and bind song dictionaries.
#include "features/clite/clite.h"
#include "features/colours/colours.h"
#include "features/diagrams/diagrams.h"
#include "features/nslot/nslot.h"
#include "model/slots.h"
#include "platform/config.h"
#include "platform/log.h"
#include "platform/safecopy.h"
#include "platform/seh.h"
#include "platform/vcall.h"
#include <windows.h>
#include <algorithm>

extern "C" {
__declspec(dllexport) uintptr_t g_rsxr_dkey = 0, g_rsxr_dnumber = 0, g_rsxr_dset = 0, g_rsxr_ddrop = 0;
}

extern "C" __declspec(dllexport) uintptr_t g_rsxr_diagrams = 0;

void RsxrDiagram_Configure(const wchar_t* ini) {
    g_rsxr_diagrams = RsxrConfig_ReadInt(L"chords", L"diagrams7", 1, ini) != 0;
    RsxrLog("config: [chords] diagrams7=%u (default on)", unsigned(g_rsxr_diagrams));
    RsxrDiagramMovie_Configure(ini);
}

void RsxrDiagram_Disable() {
    g_rsxr_diagrams = 0;
}

namespace {
// RefOp's filter catches access violations only. Widening it would change which faults are swallowed.
int AccessViolationOnly(unsigned long code) {
    return code == EXCEPTION_ACCESS_VIOLATION ? EXCEPTION_EXECUTE_HANDLER : EXCEPTION_CONTINUE_SEARCH;
}

// AddRef (0) or Release (4) through the vtable. Guarded because callers hold g_bindingLock, and a fault caught
// further up would leave it held. False when the call faulted, true for a null object.
bool RefOp(void* p, int offset) {
    if (!p) {
        return true;
    }

    return Rsxr_TryVCall<AccessViolationOnly>(p, offset);
}

struct Binding {
    void* song = nullptr;
    void* dictionary = nullptr;
};

Binding g_bindings[kRsxrNsEntries];
SRWLOCK g_bindingLock = SRWLOCK_INIT;

// Mid-hook callbacks have no SEH frame, so every vtable call and raw read below sits in an __try.
void* Dictionary(void* p) {
    if (!p) {
        return nullptr;
    }

    return Rsxr_GuardedVCall<Rsxr_FaultFilter, void*>(p, 0x5c);
}

// A dictionary node's number object (node vtable +0x54), null for a null node or a fault.
void* NodeNumberObject(void* node) {
    if (!node) {
        return nullptr;
    }

    return Rsxr_GuardedVCall<Rsxr_FaultFilter, void*>(node, 0x54);
}

// The chord's "ChordId" node (chord vtable +0x18), null for a fault.
void* ChordIdNode(void* chord) {
    return Rsxr_GuardedVCall<Rsxr_FaultFilter, void*>(chord, 0x18, "ChordId");
}

// A dictionary node's number (node vtable +0x54, the double at +8) as an integer in [-1, max].
bool NodeNumber(void* node, double max, int* out) {
    void* number = NodeNumberObject(node);
    if (!number) {
        return false;
    }

    double d = 0;
    if (!Rsxr_SafeCopy(&d, static_cast<uint8_t*>(number) + 8, sizeof d)) {
        return false;
    }

    if (!(d >= -1 && d <= max) || d != int(d)) {
        return false;
    }

    *out = int(d);

    return true;
}

bool LoadedManifest(void* attributes, void* chord, rsxrdiagram::Shape* shape) {
    void* dictionary = Dictionary(attributes);
    if (!dictionary || !chord) {
        return false;
    }

    void* node = ChordIdNode(chord);
    int id = -1;
    if (!NodeNumber(node, 0x7fffffff, &id) || id < 0) {
        return false;
    }

    bool ok = false;

    AcquireSRWLockShared(&g_bindingLock);

    for (const auto& b : g_bindings) {
        if (b.dictionary != dictionary) {
            continue;
        }

        const uint8_t* t8 = RsxrNs_T8ForSong(b.song, uint32_t(id));

        if (t8) {
            auto block = RsxrExt_Find(b.song);

            if (block && block->hasTemplates && block->stringCount >= 7 && block->stringCount <= 8) {
                ok = rsxrdiagram::MergeManifestT8(t8, shape);
            }
        }

        break;
    }

    ReleaseSRWLockShared(&g_bindingLock);

    return ok;
}

// CONFIRMED: same key/numeric/dictionary ABI used at 0x757313..0x7573F6.
void GamePut(void* object, const char* text, int value) {
    void* key = nullptr;

    reinterpret_cast<void(__fastcall*)(const char*, void*, void**)>(g_rsxr_dkey)(text, nullptr, &key);
    if (!key) {
        return;
    }

    void* number = nullptr;
    double d = value;

    __asm {
        lea edi,number
        sub esp,8
        fld d
        fstp qword ptr [esp]
        call g_rsxr_dnumber
        add esp,8
    }

    if (number) {
        reinterpret_cast<void(__stdcall*)(void*, void**, void**)>(g_rsxr_dset)(object, &key, &number);
        RefOp(number, 4);
    }

    if (key) {
        __asm mov esi, key __asm call g_rsxr_ddrop
    }
}

// #621: in co-op, the stock push 0x758100 gives an extended bass's diagram the guitar's B and high e colors.
// This overwrites them with the bass's own. CONFIRMED that the push's argument is this diagram object.
void BassColours(void* object, const void* song) {
    if (!object || !song) {
        return;
    }

    const auto block = RsxrExt_Find(song);
    uint32_t rgb[2] = {};

    if (!block || block->instrument != rsxrext::kInstrumentBass ||
        !rsxr::IsExtendedBass(unsigned(block->stringCount)) || !rsxrcolour::BassDiagramColours(rgb)) {
        return;
    }

    GamePut(object, "B_Color", int(rgb[0]));
    GamePut(object, "HighE_Color", int(rgb[1]));
}

// The registered song whose template vector or T8 array holds record `tpl`, or nullptr.
const void* TplSong(const void* tpl) {
    using rsxrns::kT8Size;
    using rsxrns::kTplSize;
    const uintptr_t p = reinterpret_cast<uintptr_t>(tpl);

    for (int i = 0; i < kRsxrNsEntries; ++i) {
        RsxrNsEntry e;

        if (!RsxrNs_ReadEntry(i, &e)) {
            continue;
        }

        const bool stock =
            e.tplBegin && p >= e.tplBegin && p < e.tplBegin + e.tplCount * kTplSize && (p - e.tplBegin) % kTplSize == 0;
        const bool t8 = e.t8 && p >= e.t8 && p < e.t8 + e.tplCount * kT8Size && (p - e.t8) % kT8Size == 0;

        if (e.song && (stock || t8)) {
            return reinterpret_cast<const void*>(e.song);
        }
    }

    return nullptr;
}

// The song bound to the dictionary of `attributes`, or nullptr. RsxrDiagram_Drop runs from the song's destructor.
const void* BoundSong(void* attributes) {
    void* dictionary = Dictionary(attributes);
    const void* song = nullptr;

    if (!dictionary) {
        return nullptr;
    }

    AcquireSRWLockShared(&g_bindingLock);

    for (const auto& b : g_bindings) {
        if (b.dictionary == dictionary) {
            song = b.song;
            break;
        }
    }

    ReleaseSRWLockShared(&g_bindingLock);

    return song;
}

// #626: the bass color swap outlives an extended-bass song, so the stock push 0x758100, CONFIRMED called at 0x757693
// before DGM, gives a guitar diagram wrong B and high e colors. Diagrams with no song or of a bound non-bass song get
// the stock slot 4 and 5 colors back. An unbound song chord keeps the stock push, it may be the extended bass's own.
void GuitarColours(void* object, void* attributes) {
    if (attributes) {
        const void* song = BoundSong(attributes);
        const auto block = song ? RsxrExt_Find(song) : nullptr;

        if (!song || (block && block->instrument == rsxrext::kInstrumentBass &&
                      rsxr::IsExtendedBass(unsigned(block->stringCount)))) {
            return;
        }
    }

    uint32_t rgb[2] = {};

    if (rsxrcolour::GuitarDiagramColours(rgb)) {
        GamePut(object, "B_Color", int(rgb[0]));
        GamePut(object, "HighE_Color", int(rgb[1]));
    }
}

int ArrayCount(void* array) {
    uintptr_t a[6] = {};
    if (!array || !Rsxr_SafeCopy(a, array, sizeof a) || a[5] < a[4] || (a[5] - a[4]) % 4) {
        return 0;
    }

    return int((a[5] - a[4]) / 4);
}

bool ArrayNumber(void* array, int i, int* value) {
    if (i < 0 || i >= ArrayCount(array)) {
        return false;
    }

    const auto begin = Rsxr_SafeRead<uintptr_t>(array, 4 * sizeof(uintptr_t));

    return NodeNumber(Rsxr_SafeRead<void*>(reinterpret_cast<const void*>(begin), size_t(i) * sizeof(void*)), 255,
                      value);
}
}  // namespace

namespace {
// The string count of player 1's built guitar, 7 or 8, else 6.
unsigned BuiltGuitarStrings() {
    return g_rsxr_clite ? rsxrclite::BuildCountOf(g_rsxr_clite_mgr, 0) : rsxr::kStockGuitarStrings;
}

unsigned (*g_builtStrings)() = &BuiltGuitarStrings;
}  // namespace

void rsxrdiagram::SetBuiltStringsForTest(unsigned (*fn)()) {
    g_builtStrings = fn ? fn : &BuiltGuitarStrings;
}

extern "C" void __cdecl RsxrDiagram_Loaded(void** holder, const uint8_t* tpl) {
    if (!g_rsxr_diagrams || !holder || !*holder) {
        return;
    }

    BassColours(*holder, TplSong(tpl));
    rsxrdiagram::Shape shape;
    const uint8_t* t8 = RsxrNs_AsT8(tpl);

    // Some lesson callers pass a stock-vector pointer directly, bypassing TP13.
    if (!t8) {
        t8 = RsxrNs_T8ForStockTpl(tpl);
    }

    if (rsxrdiagram::FromT8(t8, &shape)) {
        rsxrcolour::ExtraDiagramColours(shape.colours);
        rsxrdiagram::Emit(shape, GamePut, *holder);
    }
}

extern "C" void __cdecl RsxrDiagram_Manifest(void* object, void* frets, void* fingers, void* attributes, void* chord,
                                             int capo) {
    if (!g_rsxr_diagrams || !object) {
        return;
    }

    BassColours(object, BoundSong(attributes));
    GuitarColours(object, attributes);
    rsxrdiagram::Shape shape;

    shape.count = std::min(ArrayCount(frets), ArrayCount(fingers));
    if (shape.count < 6 || shape.count > 8) {
        return;
    }

    shape.manifest = true;
    shape.capo = capo;

    for (int i = 0; i < shape.count; ++i) {
        if (!ArrayNumber(frets, i, &shape.frets[i]) || !ArrayNumber(fingers, i, &shape.fingers[i])) {
            return;
        }

        if (shape.frets[i] == 255) {
            shape.frets[i] = -1;
        }
    }

    if (shape.count == int(rsxr::kStockGuitarStrings) && !LoadedManifest(attributes, chord, &shape)) {
        // No attributes means the non-song route 0x757710 (CONFIRMED, it pushes 0 at 0x757799), which shows Common
        // Chords. Song chords without extension data stay six rows, since padding them could hide a real note.
        if (attributes || !rsxrdiagram::PadMuted(&shape, g_builtStrings())) {
            return;
        }
    }

    rsxrcolour::ExtraDiagramColours(shape.colours);
    rsxrdiagram::Emit(shape, GamePut, object);
}

extern "C" void __cdecl RsxrDiagram_Bind(void* song, void* attributes) {
    if (!g_rsxr_diagrams || !song) {
        return;
    }

    void* dictionary = Dictionary(attributes);
    if (!dictionary) {
        return;
    }

    AcquireSRWLockExclusive(&g_bindingLock);
    Binding* slot = nullptr;

    for (auto& b : g_bindings) {
        if (b.song == song) {
            slot = &b;
            break;
        }

        if (!b.song && !slot) {
            slot = &b;
        }
    }

    // A slot keeps only a dictionary whose AddRef went through, so a later Release always has a reference to drop.
    if (slot && RefOp(dictionary, 0)) {
        RefOp(slot->dictionary, 4);
        *slot = {song, dictionary};
    }

    ReleaseSRWLockExclusive(&g_bindingLock);
}

int RsxrDiagram_Bindings() {
    int n = 0;

    AcquireSRWLockShared(&g_bindingLock);

    for (const auto& b : g_bindings) {
        n += b.song != nullptr;
    }

    ReleaseSRWLockShared(&g_bindingLock);

    return n;
}

void RsxrDiagram_Drop(void* song) {
    AcquireSRWLockExclusive(&g_bindingLock);

    for (auto& b : g_bindings) {
        if (b.song == song) {
            RefOp(b.dictionary, 4);
            b = {};
        }
    }

    ReleaseSRWLockExclusive(&g_bindingLock);
}
