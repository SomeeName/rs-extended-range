#pragma once
#include "features/tuner/tuner.h"
#include "model/instrument.h"
#include "platform/build.h"
#include <cstdint>

// C-lite makes the string count a property of the guitar build. A 7-string arrangement gets a guitar built with 7
// strings through the game's own "profile changed, rebuild" path, the one guitar and bass switching uses. Nothing
// changes the count of an existing guitar. It also needs the native ports, else nothing is patched. Sites:
//  - GKC 0x593CC0 in Rnd_GuitarProfile_Load 0x593B00 replaces the stock writes of 6 to +0x38 and of the peg word
//    to +0x3A with our counts. GKB 0x593D33 does the same in the bass branch.
//  - GKE 0x596341 in Rnd_GuitarProfile_Equals 0x596290 (ESI, EDI = profiles) reports profiles with different counts
//    as not equal by jumping to 0x596558.
//  - GKM 0x595ECB in Rnd_Guitar_RebuildIfProfileChanged 0x595EA0 (EBX = guitar manager, [EBP+0xC] = player)
//    remembers the manager and the player whose profile is loaded next.
//  - GKL 0x77CE9F in GetGuitarStringCount 0x77CE50 (Lua) returns the build count for a guitar.
//  - GKT 0x5B6098 in Play_Tuning_SetPlayerTargetTuning 0x5B6030 (ESI = player, [EBP+8] = tuning JSON) picks the
//    count from the manifest keys. On song select it calls Rnd_Guitar_EnsureForPlayer 0x596030 like the route
//    buttons 0x597C80 do. On a mode entry it rebuilds a 7/8-string guitar back to 6 and a 5/6-string bass back to 4.
//  - GKH1 0x58E1BA and GKH2 0x58E36D in Rnd_Headstock_LoadStringMeshes 0x58E090 cap the loop at 6. The Headstock
//    object has six param slots, so with 7 the stock loop read past it and crashed (CONFIRMED, crash2.mdmp).
// The count stays with the guitar for its whole life (InstrumentInfo +0x0B, copied from the profile at the build).
namespace rsxrclite {
unsigned Desired(uint32_t present);
// Bass build count from the manifest keys. Stock is 4, RsxrString4 adds a low B and RsxrString5 a high C.
unsigned BassDesired(uint32_t present);
unsigned BassCountFor(unsigned desired, unsigned player);

// Peg word at +0x3A, stock 0x19180006 or 0x19180004. The low byte is the count.
constexpr uint32_t PegWord(unsigned n) {
    return 0x19180000u | (n & 0xFFu);
}

// Peg pool count GKC writes. At least 7 with the native PegSet.
unsigned PegCount(unsigned n, bool nativePegset);
unsigned BuildCountOf(uintptr_t mgr, unsigned player);
// The count GKC writes into `player`'s guitar profile, set by GKT from their tuning. Unknown players get 6.
unsigned BuildCountFor(unsigned desired, unsigned player);
// True when `ret` is a mode entry and slot 1's guitar is built with 7/8. A mode entry stores only player 0's
// tuning, and Session Mode's harmony code indexes 6-element arrays with the count.
bool NormaliseSlot1(uint32_t ret, unsigned slot1Count);
bool AllowedCaller(uint32_t ret);

// A guitar built with 7/8 strings stays so until the next rebuild, and Session Mode's harmony scoring (0x4435F0,
// 0x444C30, 0x445740) indexes [6][26] arrays with the count (CONFIRMED static). These are the return addresses of the
// target tuning stores (0x5B6030) at each mode entry, where GKT rebuilds the guitar to 6. The tuner and song option
// stores (0x7400B3, 0x742B24, 0x742C09, 0x69A7AF) and the tuner cancel (0x74236F, a crash) are left out on purpose,
// because a rebuild there could free the guitar under a running song or tuner.
struct ModeEntryRet {
    RsxrVA ret;
    const char* name;
};

constexpr ModeEntryRet kRetModeEntries[] = {
    {RsxrVA{0x60726C}, "Guitarcade"},     // 0x606F10
    {RsxrVA{0x60C7D5}, "Guitarcade"},     // 0x60C580
    {RsxrVA{0x613928}, "Lessons"},        // 0x613700, GE_Song_LessonSongId
    {RsxrVA{0x6DBD09}, "Session Mode"},   // pre-session tuner 0x6DBBF0
    {RsxrVA{0x6DBD63}, "Session Mode"},   // same
    {RsxrVA{0x6F44BE}, "Session Mode"},   // StartSession 0x6F4390
    {RsxrVA{0x6F44FA}, "Session Mode"},   // same
    {RsxrVA{0x73D904}, "Technique hub"},  // 0x73D7D0, GE_TechniqueHub
};
const char* ModeEntry(uint32_t ret);
// The count GKT rebuilds the guitar with, 0 for no rebuild. Song select rebuilds when `want` differs from `was`.
// A mode entry rebuilds a 7/8-string guitar back to `stock`. Nothing rebuilds while a tuner holds the guitar.
unsigned RebuildTarget(uint32_t ret, uint32_t player, unsigned want, unsigned was, bool tunerLive = false,
                       bool songLive = false, unsigned stock = 6);
// A failed neck (RsxrPublish_NeckFailed) stays marked until the guitar is freed, so the next store rebuilds it at
// the same count. At most kMaxNeckRetries rebuilds in a row per player, reset by a healthy neck.
constexpr unsigned kMaxNeckRetries = 3;
unsigned BuiltCountForRebuild(unsigned was, bool neckFailed, unsigned retries);
// The game keeps a guitar whose profiles compare equal (0x595EA0, CONFIRMED), so a retry at the same count needs a
// one-shot force flag that GKT sets around the rebuild. Only forced rebuilds the game really ran count as retries.
bool ForceNeckRebuild(bool neckFailed, unsigned target, unsigned was);
bool ProfilesDiffer(unsigned a, unsigned b, bool force);
unsigned NeckRetriesAfter(unsigned retries, bool neckFailed, bool forced, bool rebuilt);
// The tuning list screen "TuningOptionsMenu" (vtable 0x11C2418) stores the picked tuning before it opens the tuner.
// GKT rebuilds that player's guitar there, but never while a tuner holds a guitar or a song is loaded (owner-crash1).
// HYPOTHESIS: the song's pause menu might reach this screen too. Nothing proves that it can't, so the song guard stays.
constexpr RsxrVA kRetTunerMenu[] = {RsxrVA{0x745E46}, RsxrVA{0x745EC3}};
bool TunerMenu(uint32_t ret);
// Tuner manager global (vtable 0x11ACB10). 0x5B5850 walks 4 player tuners at +0x10, and each live tuner's guitar at
// +0x2C is transformed every frame by 0x5B0660 (CONFIRMED static).
constexpr RsxrVA kTunerMgrGlobal{0x135F5D4};
constexpr uint32_t kTunerMgrSlots = 0x10, kTunerGuitar = rsxrtu::kTunerSessionGuitar;
constexpr unsigned kTunerSlotCount = 4;
// Number of player tuners in `mgr` holding a guitar. An unreadable manager counts as one, so nothing rebuilds.
unsigned TunersHolding(uintptr_t mgr, uintptr_t* guitar = nullptr);
bool TunerHolds(uintptr_t guitar);

// Loop count for GKH1/GKH2, capped at the stock string_size nodes, 6 on a guitar and 4 on a bass. A 5/6-string
// bass otherwise waits forever for string_size_5 (CONFIRMED loadstep trace).
constexpr unsigned HeadstockLoopCount(unsigned n, unsigned instrument = 1) {
    const unsigned stock = rsxr::IsBassKind(int(instrument & 0xFFu)) ? 4u : 6u;

    return (n & 0xFFu) > stock ? stock : (n & 0xFFu);
}

constexpr RsxrVA kGKH1Resume{0x58E1BF}, kGKH2Resume{0x58E373};
constexpr RsxrVA kGKCResume{0x593CCB}, kGKBResume{0x593D3E};
constexpr RsxrVA kGKENotEqual{0x596558};
constexpr RsxrVA kEnsureForPlayer{0x596030}, kGuitarAttach{0x4B24F0};
constexpr RsxrVA kRetSetFromManifest{0x697A24};  // after `call 0x5B6030` at 0x697A1F
// Guitar manager: +0x0C profile loader, +0x10/+0x14 per-player holder (0x20 bytes, 0x4B2110).
// Holder: +0x04 Rnd_Guitar, +0x08 profile, +0x10 load state, ready when +0x28 == 3.
constexpr uint32_t kMgrSlots = 0x10, kHolderGuitar = 0x04, kHolderProfile = 0x08, kHolderState = 0x10,
                   kStateReady = 0x28, kProfileCount = 0x38, kProfileType = 0x18;
constexpr uint32_t kProfilePegWord = 0x3A;
using rsxr::kGuitarInfo;
}  // namespace rsxrclite

// The GK* hooks (registration.cpp), group Clite.
struct RsxrHookTable;
extern const RsxrHookTable kRsxrCliteHooks;

extern "C" {
__declspec(dllexport) extern uintptr_t g_rsxr_clite;
__declspec(dllexport) extern uintptr_t g_rsxr_clite_desired[2];  // per player, count GKC writes
__declspec(dllexport) extern uintptr_t g_rsxr_clite_bass[2];     // per player, count GKB writes
__declspec(dllexport) extern uintptr_t g_rsxr_clite_mgr;
}
void RsxrClite_Start();
// Turns C-lite on when requested and the native ports are ready. Runs at startup before any site is written.
void RsxrClite_Configure(bool requested);
