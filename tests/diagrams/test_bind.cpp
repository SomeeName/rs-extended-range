#include "features/clite/clite.h"
#include "features/colours/colours.h"
#include "features/diagrams/diagrams.h"
#include "features/nslot/nslot.h"
#include "test.h"
#include "testutil.h"
#include <windows.h>
#include <cstring>
#include <map>
#include <memory>
#include <string>
#include <vector>

extern "C" uintptr_t g_rsxr_dkey, g_rsxr_dnumber, g_rsxr_dset, g_rsxr_ddrop;

namespace {
struct Json {
    uintptr_t* vt;
    int refs = 1;
    double number = -1;
    Json* dictionary = nullptr;
};

uintptr_t vt[24] = {};
Json id, emitted;
std::map<std::string, int> props;

void __fastcall Add(Json* j, void*) {
    ++j->refs;
}

void __fastcall Release(Json* j, void*) {
    --j->refs;
}

void* __fastcall Number(Json* j, void*) {
    return j;
}

void* __fastcall Dictionary(Json* j, void*) {
    return j->dictionary;
}

void* __fastcall Find(Json*, void*, const char* key) {
    return !std::strcmp(key, "ChordId") ? &id : nullptr;
}

void __fastcall Key(const char* text, void*, void** out) {
    *out = const_cast<char*>(text);
}

void __stdcall Set(void*, void** key, void** num) {
    props[static_cast<char*>(*key)] = int(static_cast<Json*>(*num)->number);
}

void __cdecl MakeNumber(void** out, const double* d) {
    emitted = {vt, 1, *d, nullptr};
    *out = &emitted;
}

__declspec(naked) void NumberBridge() {
    __asm lea eax, [esp + 4] __asm push eax __asm push edi __asm call MakeNumber __asm add esp, 8 __asm ret
}

__declspec(naked) void DropKey() {
    __asm ret
}

struct Array {
    uintptr_t pad[4] = {};
    Json** begin;
    Json** end;
};

// Authored extension block: seven strings, CHDT IDs 0/1, string6 fret2/finger1 then mute.
const uint8_t block[] = {'R', 'S', 'X', 'R', 1, 0, 16, 0, 0x4e, 0, 0,    0,   3,   0,   0,   0,   'S', 'T', 'R', 'S',
                         1,   0,   1,   0,   5, 0, 0,  0, 0,    7, 1,    0,   6,   'C', 'H', 'D', 'T', 1,   0,   1,
                         0,   8,   0,   0,   0, 2, 0,  0, 0,    2, 1,    255, 255, 'C', 'H', 'N', 'T', 1,   0,   0,
                         0,   13,  0,   0,   0, 1, 0,  0, 0,    0, 0x20, 0,   0,   255, 255, 0,   0,   0};

void VectorAt(uint8_t* song, int offset, void* begin, size_t len) {
    uintptr_t v[] = {reinterpret_cast<uintptr_t>(begin), reinterpret_cast<uintptr_t>(begin) + len, 0};

    std::memcpy(song + offset, v, sizeof(v));
}
}  // namespace

TEST(diagram_manifest_extblock_binding_is_identity_scoped_and_releases_dictionary) {
    vt[0] = reinterpret_cast<uintptr_t>(&Add);
    vt[1] = reinterpret_cast<uintptr_t>(&Release);
    vt[0x18 / 4] = reinterpret_cast<uintptr_t>(&Find);
    vt[0x54 / 4] = reinterpret_cast<uintptr_t>(&Number);
    vt[0x5c / 4] = reinterpret_cast<uintptr_t>(&Dictionary);
    Json dictA{vt}, dictB{vt}, attrsA{vt}, attrsB{vt}, chord{vt};

    attrsA.dictionary = &dictA;
    attrsB.dictionary = &dictB;
    id = {vt, 1, 0};
    Json nodes[6];
    Json* pointers[6];

    for (int i = 0; i < 6; ++i) {
        nodes[i] = {vt, 1, -1};
        pointers[i] = &nodes[i];
    }

    Array array{{}, pointers, pointers + 6};
    uint8_t song[0x130] = {}, otherSong[0x130] = {}, stream[0x20] = {};
    uint8_t stock[rsxrns::kTplSize * 2] = {};

    std::memset(stock + 4, 255, 12);
    std::memset(stock + rsxrns::kTplSize + 4, 255, 12);
    int16_t tuning[7] = {};
    static uint8_t cn[rsxrns::kCnSize] = {};

    VectorAt(song, 0x94, stock, sizeof(stock));
    VectorAt(song, 0xac, cn, sizeof(cn));
    VectorAt(song, 0x110, tuning, sizeof(tuning));
    uintptr_t tail = reinterpret_cast<uintptr_t>(block);
    uint32_t size = sizeof(block);

    std::memcpy(stream + 0x10, &tail, 4);
    std::memcpy(stream + 0x18, &size, 4);
    RsxrExt_OnSngLoaded(song, stream);
    CHECK(RsxrExt_Find(song) != nullptr);
    uint8_t t8[rsxrns::kT8Size * 2];
    const rsxrns::Col ext[2] = {{2, 1}, {-1, -1}}, none[2];

    rsxrns::BuildT8(stock, ext, tuning, 7, 255, t8);
    rsxrns::BuildT8(stock + rsxrns::kTplSize, none, tuning, 7, 255, t8 + rsxrns::kT8Size);
    rsxrtest::Restore restore_g_rsxr_ns_63_(g_rsxr_ns[63]);

    g_rsxr_ns[63] = {reinterpret_cast<uintptr_t>(stock), 2, reinterpret_cast<uintptr_t>(t8), 0, 0, 0,
                     reinterpret_cast<uintptr_t>(song),  0};
    uintptr_t saved[] = {g_rsxr_dkey, g_rsxr_dnumber, g_rsxr_dset, g_rsxr_ddrop, g_rsxr_diagrams};

    g_rsxr_dkey = reinterpret_cast<uintptr_t>(&Key);
    g_rsxr_dnumber = reinterpret_cast<uintptr_t>(&NumberBridge);
    g_rsxr_dset = reinterpret_cast<uintptr_t>(&Set);
    g_rsxr_ddrop = reinterpret_cast<uintptr_t>(&DropKey);
    g_rsxr_diagrams = 1;
    RsxrDiagram_Bind(song, &attrsA);
    RsxrDiagram_Bind(otherSong, &attrsB);
    CHECK_EQ(dictA.refs, 2);
    CHECK_EQ(dictB.refs, 2);
    props.clear();
    RsxrDiagram_Manifest(&props, &array, &array, &attrsA, &chord, 0);
    CHECK_EQ(props["LowBFret"], 2);
    CHECK_EQ(props["LowB_Finger"], 1);
    CHECK_EQ(emitted.refs, 0);
    props.clear();
    RsxrDiagram_Manifest(&props, &array, &array, &attrsB, &chord, 0);
    CHECK(props.empty());
    // A matching six-column shape in a different arrangement never borrows A's extension.
    id.number = 1;
    props.clear();
    RsxrDiagram_Manifest(&props, &array, &array, &attrsA, &chord, 0);
    CHECK_EQ(props["LowBFret"], -1);
    CHECK(props.count("LowB_Finger") == 0);
    id.number = 2;
    props.clear();
    RsxrDiagram_Manifest(&props, &array, &array, &attrsA, &chord, 0);
    CHECK(props.empty());
    RsxrDiagram_Drop(song);
    RsxrDiagram_Drop(otherSong);
    CHECK_EQ(dictA.refs, 1);
    CHECK_EQ(dictB.refs, 1);
    id.number = 0;
    props.clear();
    RsxrDiagram_Manifest(&props, &array, &array, &attrsA, &chord, 0);
    CHECK(props.empty());
    g_rsxr_dkey = saved[0];
    g_rsxr_dnumber = saved[1];
    g_rsxr_dset = saved[2];
    g_rsxr_ddrop = saved[3];
    g_rsxr_diagrams = saved[4];
    // Clear the synthetic block so recycled stack addresses cannot keep it.
    uint8_t empty[0x20] = {};

    RsxrExt_OnSngLoaded(song, empty);
}

namespace {
int g_faultingReleases = 0;

void __fastcall FaultingAdd(Json*, void*) {
    RaiseException(EXCEPTION_ACCESS_VIOLATION, 0, 0, nullptr);
}

void __fastcall CountedRelease(Json* j, void*) {
    ++g_faultingReleases;
    --j->refs;
}

void* __fastcall OwnDictionary(Json* j, void*) {
    return j->dictionary;
}
}  // namespace

TEST(diagram_bind_skips_a_dictionary_whose_addref_faulted) {
    uintptr_t faultVt[24] = {};

    faultVt[0] = reinterpret_cast<uintptr_t>(&FaultingAdd);
    faultVt[1] = reinterpret_cast<uintptr_t>(&CountedRelease);
    faultVt[0x5c / 4] = reinterpret_cast<uintptr_t>(&OwnDictionary);
    Json dictionary{faultVt}, attributes{faultVt};
    uint8_t song[0x10] = {};
    rsxrtest::Restore restoreDiagrams(g_rsxr_diagrams);

    attributes.dictionary = &dictionary;
    g_rsxr_diagrams = 1;
    g_faultingReleases = 0;
    const int before = RsxrDiagram_Bindings();

    RsxrDiagram_Bind(song, &attributes);
    CHECK_EQ(RsxrDiagram_Bindings(), before);
    RsxrDiagram_Drop(song);
    CHECK_EQ(g_faultingReleases, 0);
    CHECK_EQ(dictionary.refs, 1);
}

// A reloaded song is bound again with a new dictionary. The slot drops its reference to the old one.
TEST(diagram_bind_of_a_bound_song_releases_the_old_dictionary) {
    vt[0] = reinterpret_cast<uintptr_t>(&Add);
    vt[1] = reinterpret_cast<uintptr_t>(&Release);
    vt[0x5c / 4] = reinterpret_cast<uintptr_t>(&Dictionary);
    Json first{vt}, second{vt}, attributes{vt};
    uint8_t song[0x10] = {};
    rsxrtest::Restore restoreDiagrams(g_rsxr_diagrams);

    g_rsxr_diagrams = 1;
    const int before = RsxrDiagram_Bindings();

    attributes.dictionary = &first;
    RsxrDiagram_Bind(song, &attributes);
    CHECK_EQ(first.refs, 2);

    attributes.dictionary = &second;
    RsxrDiagram_Bind(song, &attributes);
    CHECK_EQ(first.refs, 1);
    CHECK_EQ(second.refs, 2);

    RsxrDiagram_Bind(song, &attributes);  // the same dictionary again
    CHECK_EQ(second.refs, 2);
    CHECK_EQ(RsxrDiagram_Bindings(), before + 1);

    RsxrDiagram_Drop(song);
    CHECK_EQ(second.refs, 1);
    CHECK_EQ(RsxrDiagram_Bindings(), before);
}

namespace {
unsigned g_builtForTest = 6;

unsigned BuiltForTest() {
    return g_builtForTest;
}
}  // namespace

// Common Chords pass no attributes. Their six-column shape gets muted rows on a guitar built with 7 or 8 strings and
// nothing on six strings, where a bass also reads as six. A song chord without extension data keeps the stock rows.
TEST(diagram_common_chords_mute_the_extra_rows_of_the_built_guitar) {
    vt[0] = reinterpret_cast<uintptr_t>(&Add);
    vt[1] = reinterpret_cast<uintptr_t>(&Release);
    vt[0x18 / 4] = reinterpret_cast<uintptr_t>(&Find);
    vt[0x54 / 4] = reinterpret_cast<uintptr_t>(&Number);
    vt[0x5c / 4] = reinterpret_cast<uintptr_t>(&Dictionary);
    id = {vt, 1, 0};
    const int frets[6] = {-1, 3, 2, 0, 1, 0};
    Json nodes[6], chord{vt}, dictionary{vt}, attributes{vt};
    Json* pointers[6];

    for (int i = 0; i < 6; ++i) {
        nodes[i] = {vt, 1, double(frets[i])};
        pointers[i] = &nodes[i];
    }

    attributes.dictionary = &dictionary;
    Array array{{}, pointers, pointers + 6};
    rsxrtest::Restore restoreKey(g_rsxr_dkey), restoreNumber(g_rsxr_dnumber), restoreSet(g_rsxr_dset),
        restoreDrop(g_rsxr_ddrop), restoreDiagrams(g_rsxr_diagrams), restoreClite(g_rsxr_clite);

    g_rsxr_dkey = reinterpret_cast<uintptr_t>(&Key);
    g_rsxr_dnumber = reinterpret_cast<uintptr_t>(&NumberBridge);
    g_rsxr_dset = reinterpret_cast<uintptr_t>(&Set);
    g_rsxr_ddrop = reinterpret_cast<uintptr_t>(&DropKey);
    g_rsxr_diagrams = 1;
    rsxrdiagram::SetBuiltStringsForTest(&BuiltForTest);

    for (unsigned n : {6u, 7u, 8u}) {
        g_builtForTest = n;
        props.clear();
        RsxrDiagram_Manifest(&props, &array, &array, nullptr, &chord, 0);

        if (n == 6) {
            CHECK(props.empty());
            continue;
        }

        CHECK_EQ(props["StartFret"], 1);
        CHECK_EQ(props["AFret"], 3);
        CHECK_EQ(props["LowBFret"], -1);
        CHECK(props.count("LowB_Finger") == 0);
        CHECK_EQ(props.count("LowFsFret"), n == 8 ? 1u : 0u);
    }

    props.clear();
    RsxrDiagram_Manifest(&props, &array, &array, &attributes, &chord, 0);
    CHECK(props.empty());

    // The game read. With C-lite off the guitar counts as six strings.
    rsxrdiagram::SetBuiltStringsForTest(nullptr);
    g_rsxr_clite = 0;
    props.clear();
    RsxrDiagram_Manifest(&props, &array, &array, nullptr, &chord, 0);
    CHECK(props.empty());
}

namespace {
using RestoreGlobal = rsxrtest::Restore<uintptr_t>;

// The diagram hooks on the fake dictionary functions, and a native color manager (X_CM) whose state 1 slot s holds
// green (s + 1) / 255. Restores the hook globals and leaves the bass swap off.
struct ColourDiagrams {
    alignas(4) uint8_t mgr[rsxrcolour::kSize] = {};
    uint8_t* current = mgr;
    float rgb[rsxrcolour::kWidth][3] = {};
    Json nodes[6], chord{vt}, dictionary{vt}, attributes{vt};
    Json* pointers[6] = {};
    Array array{};
    RestoreGlobal restoreKey{g_rsxr_dkey}, restoreNumber{g_rsxr_dnumber}, restoreSet{g_rsxr_dset},
        restoreDrop{g_rsxr_ddrop}, restoreDiagrams{g_rsxr_diagrams}, restoreClite{g_rsxr_clite},
        restoreNative{g_rsxr_native_colours}, restoreMgr{g_rsxr_colormgr};

    ColourDiagrams() {
        vt[0] = reinterpret_cast<uintptr_t>(&Add);
        vt[1] = reinterpret_cast<uintptr_t>(&Release);
        vt[0x18 / 4] = reinterpret_cast<uintptr_t>(&Find);
        vt[0x54 / 4] = reinterpret_cast<uintptr_t>(&Number);
        vt[0x5c / 4] = reinterpret_cast<uintptr_t>(&Dictionary);
        id = {vt, 1, 0};

        for (int i = 0; i < 6; ++i) {
            nodes[i] = {vt, 1, 0};
            pointers[i] = &nodes[i];
        }

        attributes.dictionary = &dictionary;
        array = {{}, pointers, pointers + 6};
        g_rsxr_dkey = reinterpret_cast<uintptr_t>(&Key);
        g_rsxr_dnumber = reinterpret_cast<uintptr_t>(&NumberBridge);
        g_rsxr_dset = reinterpret_cast<uintptr_t>(&Set);
        g_rsxr_ddrop = reinterpret_cast<uintptr_t>(&DropKey);
        g_rsxr_diagrams = 1;
        g_rsxr_clite = 0;
        g_rsxr_native_colours = 1;
        g_rsxr_colormgr = reinterpret_cast<uintptr_t>(&current);
        BuildTable();
    }

    ~ColourDiagrams() { Swap(false); }

    // The game's table build points every slot of state 1 at its own color again.
    void BuildTable() {
        for (uint32_t s = 0; s < rsxrcolour::kWidth; ++s) {
            rgb[s][1] = float(s + 1) / 255;
            *reinterpret_cast<float**>(mgr + rsxrcolour::PtrOffset(0, rsxrcolour::kStateEnabled, s)) = rgb[s];
        }
    }

    // Song setup turns the song-wide bass swap on for a solo extended bass, or off.
    void Swap(bool on) {
        rsxrcolour::SetBassLowB(on);
        rsxrcolour::Publish(mgr);
    }

    void Manifest(void* songAttributes) {
        props.clear();
        RsxrDiagram_Manifest(&props, &array, &array, songAttributes, &chord, 0);
    }

    int Colour(uint32_t slot) const { return int(rsxrcolour::DiagramRgb(rgb[slot])); }
};
}  // namespace

// The bass swap is still in place after a five-string bass song. A Common Chords diagram and a bound song without an
// extended-bass block get the stock B and high e colors, and an unbound song chord keeps the stock push.
TEST(diagram_colours_after_a_bass_song_restore_the_stock_b_and_high_e) {
    ColourDiagrams d;
    Json unbound{vt}, unboundDictionary{vt};

    unbound.dictionary = &unboundDictionary;
    d.Swap(true);
    d.Manifest(nullptr);
    CHECK_EQ(props["B_Color"], d.Colour(4));
    CHECK_EQ(props["HighE_Color"], d.Colour(5));

    uint8_t song[16] = {};

    RsxrDiagram_Bind(song, &d.attributes);
    d.Manifest(&d.attributes);
    CHECK_EQ(props["B_Color"], d.Colour(4));
    CHECK_EQ(props["HighE_Color"], d.Colour(5));
    RsxrDiagram_Drop(song);

    d.Manifest(&unbound);
    CHECK(props.count("B_Color") == 0);

    d.Swap(false);
    d.Manifest(nullptr);
    CHECK(props.count("B_Color") == 0 && props.count("HighE_Color") == 0);
}

// A five-string bass song's own diagrams. Solo, with the swap in place, they keep the stock push, which already shows
// the gray low B. In co-op with a guitar player there is no swap, so they get the bass's colors.
TEST(diagram_colours_of_a_bass_song_solo_and_coop) {
    ColourDiagrams d;
    uint8_t bassSong[16] = {};
    auto bassBlock = std::make_shared<rsxrext::Block>();

    bassBlock->instrument = rsxrext::kInstrumentBass;
    bassBlock->stringCount = 5;
    RsxrExt_Store(bassSong, bassBlock);
    RsxrDiagram_Bind(bassSong, &d.attributes);
    rsxrcolour::SetHighCFromB(true);

    d.Swap(true);
    d.Manifest(&d.attributes);
    CHECK(props.count("B_Color") == 0 && props.count("HighE_Color") == 0);

    // Publish points the extra slots at the mod's own palette, and the table build gives them the test colors back.
    d.Swap(false);
    d.BuildTable();
    d.Manifest(&d.attributes);
    CHECK(props.count("B_Color") == 1 && props.count("HighE_Color") == 1);
    CHECK_EQ(props["B_Color"], d.Colour(6));                          // the low B gets string 6's color
    CHECK_EQ(props["HighE_Color"], d.Colour(rsxrcolour::kBassLowB));  // the high C gets the B string's

    RsxrDiagram_Drop(bassSong);
    RsxrExt_Store(bassSong, nullptr);
}
