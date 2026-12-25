#pragma once
#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

struct RsxrHookTable;
// The chord-diagram data hooks DGB, DGM, DGS and TP13 ([chords] diagrams7, group Diagrams), and the X_D* refs, which
// are in group Core.
extern const RsxrHookTable kRsxrDiagramHooks;

// Seven- and eight-row chord diagrams, [chords] diagrams7. After the stock serializers run, the LowB and LowFs
// keys are added, and the three owner movies are swapped for recipes from chord-diagrams\ that draw the extra rows.
namespace rsxrdiagram {
struct Shape {
    int count = 6;
    int frets[8] = {-1, -1, -1, -1, -1, -1, -1, -1};
    int fingers[8] = {-1, -1, -1, -1, -1, -1, -1, -1};
    int capo = 0;
    bool manifest = false;
    // The 7th and 8th strings' colors. Settings defaults until the hooks read the color manager.
    uint32_t colours[2] = {0xA0A0A0, 0xFF66CC};
};

using Put = void (*)(void*, const char*, int);
// Adds or overwrites keys on the already completed stock object; shapes with fewer than 7 strings emit nothing.
void Emit(const Shape& s, Put put, void* ctx);
bool FromT8(const uint8_t* t8, Shape* out);
bool MergeManifestT8(const uint8_t* t8, Shape* shape);
// Common Chords in the Chord Book come from a six-string database, so on a guitar with more strings the extra rows
// are muted. Pads a six-column shape to `strings`. False leaves the shape untouched in any other case.
bool PadMuted(Shape* shape, unsigned strings);

constexpr size_t kMovieLimit = 16 * 1024 * 1024;  // largest movie or recipe accepted
// False leaves out untouched. Only uncompressed owner GFX/FWS movies are supported.
bool SwapMovie(const uint8_t* movie, size_t n, const uint8_t* recipe, size_t rn, uint16_t sprite,
               std::vector<uint8_t>* out);
int MovieTarget(const char* name);
// Swaps the IFile inside a Scaleform File wrapper from FileOpener::OpenFile. On failure *why names the reason.
bool SwapWrapperFile(void* wrapper, const char* url, const char** why);
// Patches the FileOpener vtable slot once it reads `expect`; false = not yet / failed.
bool InstallOpenHook(uintptr_t* slot, uintptr_t expect);
void* OpenHookForTest();
void SetOpenForTest(void* fn);
void SetRecipeForTest(int index, const std::vector<uint8_t>& recipe);
// Replaces the built-guitar string count the Common Chords route reads (null restores the game read).
void SetBuiltStringsForTest(unsigned (*fn)());
}  // namespace rsxrdiagram

extern "C" {
__declspec(dllexport) extern uintptr_t g_rsxr_diagrams;
__declspec(dllexport) void __cdecl RsxrDiagram_Manifest(void* object, void* frets, void* fingers, void* attributes,
                                                        void* chord, int capo);
__declspec(dllexport) void __cdecl RsxrDiagram_Loaded(void** holder, const uint8_t* tpl);
__declspec(dllexport) void __cdecl RsxrDiagram_Bind(void* song, void* attributes);
}
void RsxrDiagram_Drop(void* song);
int RsxrDiagram_Bindings();  // songs with a bound dictionary, for the leak audit
// [chords] diagrams7 and, with it on, the movie recipes ([debug] diagrams_trace). Read at startup.
void RsxrDiagram_Configure(const wchar_t* ini);
// Startup failed: the FileOpener hook (installed before the resolve) passes every movie through from now on.
void RsxrDiagram_Disable();
void RsxrDiagramMovie_Configure(const wchar_t* ini);
