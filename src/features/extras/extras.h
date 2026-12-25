#pragma once
#include <cstddef>
#include <cstdint>

// Optional private-only extras: maintainer test tools kept out of the public tree and build. With them, private.props
// sets RSXR_PRIVATE=1 and private.h supplies the hooks below. Without them every hook is a no-op and adds no sites.
#ifndef RSXR_PRIVATE
#define RSXR_PRIVATE 0
#endif

struct RsxrSite;

// The allocation types the leak audit counts (RsxrAlloc_Inc / _Dec).
enum RsxrAllocKind : int {
    kAkGuitarStrings,  // native GuitarStrings (kGsSize) - GSC1 .. GSFR / GSZ1
    kAkStringObjs,     // the 4 extra 0x110 string objects per native GuitarStrings
    kAkInfos,          // native InstrumentInfos (registry) - GIA1 .. GIZ1
    kAkNsT8,           // T8 chord template arrays (process heap)
    kAkNsC8,           // C8 ChordNotes arrays (process heap)
    kAkDiagFiles,      // diagram movie IFile replacements (Scaleform may retain them)
    kAkHeadSlots,      // per-guitar headstock-model state slots (assetload g_heads)
    kAkAssetMerges,    // edited headstock models merged (resource kept for the life of the game)
    kAkAssetTextures,  // 7-string headstock textures registered (kept)
    kAkAssetBinds,     // BindAlt's param holders and stock holder refs
    kAkCount
};

#if RSXR_PRIVATE
#include "features/private/private.h"
#else
inline void RsxrPrivate_Start(const wchar_t*) {}  // startup, before patching

inline bool RsxrPrivate_SitesOn() {
    return false;  // whether their privateOnly sites are written
}

inline void RsxrPrivate_OnSongTuning(void*, const int16_t*, int, bool) {}  // a song's tuning (pitch S4)

inline void RsxrPrivate_FuzzText(int, const wchar_t*) {}  // their text parsers (fuzz/)

constexpr int kRsxrPrivateRefSites = 0;  // their ref sites (tests)

// Their tables in the shared lists: none.
#define RSXR_PRIVATE_HOOKS
#define RSXR_PRIVATE_DIAG_HOOKS
#define RSXR_PRIVATE_TEST_HOOKS
#define RSXR_PRIVATE_DIAG_SETTINGS
#define RSXR_PRIVATE_WINDOW_SETTINGS
#define RSXR_PRIVATE_DIAG_UI
#define RSXR_PRIVATE_WINDOW_UI

inline uintptr_t RsxrDiag_On() {
    return 0;
}

inline void RsxrDiag_Apply() {}  // startup: the switch from the settings

inline void RsxrDiag_LogConfig() {}  // startup: its config line

inline void RsxrDiag_Reset() {}  // a new song

inline void RsxrDiag_FlushNoteHeads() {}

inline void Rsxr_DiagNoteHead(uint32_t, uint32_t, uint32_t, const uint8_t*, uint32_t, uint32_t, uint32_t) {}

// The allocation counters: none. A native test that counts them defines RSXR_ALLOC_COUNTED and supplies the two.
#ifdef RSXR_ALLOC_COUNTED
void RsxrAlloc_Inc(RsxrAllocKind kind);
void RsxrAlloc_Dec(RsxrAllocKind kind);
#else
inline void RsxrAlloc_Inc(RsxrAllocKind) {}

inline void RsxrAlloc_Dec(RsxrAllocKind) {}
#endif

inline void RsxrAlloc_Configure(const wchar_t*) {}

inline void RsxrAlloc_Snapshot(const char*) {}

inline void RsxrFast_Start(const wchar_t*, const RsxrSite*, int, uintptr_t, size_t) {}

inline void RsxrUi_Start() {}

inline void RsxrVariant_ReadIni(const wchar_t*) {}

inline void RsxrVariant_OnFrame() {}

inline bool RsxrVariant_Any() {
    return false;  // whether a [test] force_* override is on
}

inline bool RsxrVariant_NeedsFrame() {
    return false;  // whether RsxrVariant_OnFrame has work to do
}

// Background mode off: stock window activation and keyboard cooperative level.
inline void RsxrWindow_Install(const wchar_t*) {}

inline bool RsxrWindow_Background() {
    return false;
}
#endif
