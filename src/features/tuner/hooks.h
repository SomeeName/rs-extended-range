#pragma once
#include "features/tuner/tuner.h"
#include "model/instrument.h"
#include "model/slots.h"
#include "platform/field.h"
#include "platform/midhook.h"
#include <cstdint>

// Internal header of the tuner feature. Other code includes features/tuner/tuner.h.
//
// Shared hooks (hooks.cpp):
//  - TK hooks 0x5B8480, which reads a tuning's string offsets. We read RsxrString6 and RsxrString7 from the
//    tuning JSON and keep them for that offset array. The key is not named "string6" because the song list reader
//    0x56D0B0 overflows on it.
//  - TS hooks 0x5AF200, which applies a tuning to a tuner session. It hands the targets that need more than the stock
//    code to the native session.
//  - W lowers the wrong-instrument threshold, see below.
//  - AT hooks 0x5B0C20 for the debug setting tuner_autotune, which reports a string as tuned after N seconds.
// W and AT return after one or two global reads while no native session or autotune exists. TK, GT, TE1 and TE2 always
// do their work.
//
// Native tuner session (hooks_session.cpp, hooks_methods.cpp, hooks_copies.cpp, issue #18):
//  - Every UI_PlayerTuner is allocated with 0x380 bytes instead of 0x278. The stock part is unchanged.
//  - A session becomes native at TS when its target has 7 or 8 strings, when its guitar was built with 7 or 8, or for a
//    5 or 6 string bass. Its six-slot arrays move to the larger tail below, and the tail also stores the string count
//    and the tuning order. The order starts at the lowest string, so 7 strings are 6,0,1,2,3,4,5.
//  - For native sessions only, the UI_PlayerTuner methods run as relocated copies (tools/gen_tuner8s.py). Single
//    reads in large functions are mid-hooks. All other sessions run the stock game code.
//  - String indexes stay the game's. String 6 is the 7th string everywhere.
// TU8TD clears the highlight of the extra strings at the teardown 0x5AF080, because the game skips ClearHighlight
// there.
//
// Low range: the wrong-instrument check (W, 0x5B2DDE) warns when the mean of ten detected notes is 34.0 or less.
// That trips on a correctly played A1, G1 or F#1. For a native session the limit becomes min(34, lowest open - 1).
// The detector's lowest open note (+0x11F8) is lowered too. The detector floor of MIDI 24 (0x4DBF73) stays.

extern "C" {
// ---- shared tuner hooks (hooks.cpp)

// Game data, never written.
__declspec(dllexport) extern uintptr_t g_rsxr_tuner_mgr;  // X_TMGR 0x135F5D4, tuner sessions at +0x10 + slot*4
__declspec(dllexport) extern uintptr_t
    g_rsxr_fn_getdet;  // X_GETDET 0x4E8B50, ECX = input id, returns the detector or 0

// The threshold of each live native session. It is rebuilt on every state change, so W only reads plain data.
struct RsxrWrongEnt {
    uint8_t* session;
    int threshold;
};

__declspec(dllexport) extern RsxrWrongEnt g_rsxr_wrong_tab[4];
__declspec(dllexport) extern float g_rsxr_wrong_thr;        // W: the session's threshold
__declspec(dllexport) extern uintptr_t g_rsxr_wrong_const;  // W: address of the game's threshold

// W runs with ESI = session and the mean in ST0, so it may only use integer and SSE code.
__declspec(dllexport) void __cdecl Rsxr_WrongThreshold(uint8_t* session);
__declspec(dllexport) void __cdecl Rsxr_TunerKey(int* offs, void* holder);              // TK
__declspec(dllexport) void __cdecl Rsxr_TunerApply(uint8_t* session, const int* offs);  // TS
__declspec(dllexport) uint32_t __cdecl Rsxr_TunerAutotune(uint8_t* session);            // AT, 1 = tuned
void RsxrTuner_LowerDetectorTo(const uint8_t* session, int lowestOpen);

__declspec(dllexport) void __cdecl Rsxr_Mid_TK(RsxrMid::Context&);
__declspec(dllexport) void __cdecl Rsxr_Mid_W(RsxrMid::Context&);   // full mode, it does an x87 compare
__declspec(dllexport) void __cdecl Rsxr_Mid_GT(RsxrMid::Context&);  // reads the guitar base and resumes
__declspec(dllexport) extern uintptr_t g_rsxr_resume_GT;
__declspec(dllexport) void __cdecl Rsxr_Mid_TE1(RsxrMid::Context&);  // "tuner needed" check for the extra strings
__declspec(dllexport) void __cdecl Rsxr_Mid_TE2(RsxrMid::Context&);  // "retune needed" check for the extra strings
__declspec(dllexport) extern uintptr_t g_rsxr_resume_TE1, g_rsxr_target_TE1, g_rsxr_resume_TE2, g_rsxr_target_TE2;
__declspec(dllexport) void __cdecl Rsxr_Mid_TS(RsxrMid::Context&);
__declspec(dllexport) void __cdecl Rsxr_Mid_TUT(RsxrMid::Context&);

// ---- native session: GuitarStrings reader copies and session copies (hooks_copies.cpp)

__declspec(dllexport) int __cdecl RsxrTuner8_Use(uint32_t kind, uint8_t* reg);
__declspec(dllexport) uintptr_t __cdecl RsxrTuner8_Target(uint32_t kind, uint8_t* reg);
// TU8TD, issue #583. The teardown 0x5AF080 clears the highlight (+0x6D) of the strings below the
// count at InstrumentInfo +0x0B. This clears it on the extra strings, 6 and 7 on a guitar and 4 and 5 on a bass.
__declspec(dllexport) void __cdecl RsxrTuner8_ClearExtraHighlights(uint8_t* session);
// Entry dispatch of a copied method. regs is the stub's PUSHAD frame: regs[0] = EDI ... regs[7] = EAX,
// regs[8] = the stub's slot, regs[9] = the caller's return address, regs[10] = arg 1.
__declspec(dllexport) uintptr_t __cdecl RsxrTuner8_SessTarget(uint32_t index, const uint32_t* regs);

// ---- native session: lifetime and target (hooks_session.cpp)

__declspec(dllexport) void __cdecl RsxrTuner8_InitSession(uint8_t* session);
__declspec(dllexport) int __cdecl RsxrTuner8_HasSession(const uint8_t* session);
__declspec(dllexport) uint32_t __cdecl RsxrTuner8_FreeSessionSize(uint8_t* session);
__declspec(dllexport) extern uintptr_t g_rsxr_resume_TU8FREE;
__declspec(dllexport) int __cdecl RsxrTuner8_IsNative(const uint8_t* session);

// ---- native session: what the copies call, and the mid-hooks (hooks_methods.cpp, hooks_callin.cpp)

// AdvanceC moves curString one step along the tuning order (dir +1 or -1) and returns 0 at the end.
// FirstC returns the first string of the order. The copies call both through the stdcall call-in entries.
__declspec(dllexport) void __cdecl RsxrTu8_OnSelect(uint8_t* session, uint32_t s);
int __stdcall RsxrTu8_AdvanceC(uint8_t* session, int dir);
uint32_t __stdcall RsxrTu8_FirstC(uint8_t* session);
// String labels for the precision tuner. The stock six come from 0x12E8644. Strings 6 and 7, and strings 4 and 5 of an
// extended bass, get their open note.
__declspec(dllexport) extern uintptr_t g_rsxr_tu8_labels[8];

__declspec(dllexport) void __cdecl Rsxr_Mid_TS8F1(RsxrMid::Context& c);   // 5AFB19 mode 0 entry, curString = first
__declspec(dllexport) void __cdecl Rsxr_Mid_TS8F2(RsxrMid::Context& c);   // 5AFD15 capo step, curString = first
__declspec(dllexport) void __cdecl Rsxr_Mid_TS8F3(RsxrMid::Context& c);   // 5B02A7 mode 3 entry, EDI = first
__declspec(dllexport) void __cdecl Rsxr_Mid_TS8RS(RsxrMid::Context& c);   // 5AE76D session reset
__declspec(dllexport) void __cdecl Rsxr_Mid_TU8TD(RsxrMid::Context& c);   // 5AF0D5 teardown
__declspec(dllexport) void __cdecl Rsxr_Mid_TS8DT(RsxrMid::Context& c);   // 5AE360 session destructor
__declspec(dllexport) void __cdecl Rsxr_Mid_TS8WR(RsxrMid::Context& c);   // 5B2D88 wrong-instrument target
__declspec(dllexport) void __cdecl Rsxr_Mid_TS8SN1(RsxrMid::Context& c);  // 5B2E10 tuned sound entry
__declspec(dllexport) void __cdecl Rsxr_Mid_TS8SN2(RsxrMid::Context& c);  // 5B2EA7 tuned sound note
// 5B63E0 and 5B66AD bracket Play_Tuning_ApplyToDetection, which sets the profile's six strings.
// Meanwhile features/pitch keeps the song's strings 6 and 7 in the detector.
__declspec(dllexport) void __cdecl Rsxr_Mid_TS8PA(RsxrMid::Context& c);
__declspec(dllexport) void __cdecl Rsxr_Mid_TS8PZ(RsxrMid::Context& c);

// ---- tuning names (hooks_names.cpp)

// Set before any site is patched. While it is 0, TJ, TU, TUT and TN run the stock code without a C call.
__declspec(dllexport) extern uintptr_t g_rsxr_tn_on;
// Game functions, never written.
__declspec(dllexport) extern uintptr_t g_rsxr_fn_strcon;    // X_STRCON  0x4079D0
__declspec(dllexport) extern uintptr_t g_rsxr_fn_strasg;    // X_STRASG  0x407840
__declspec(dllexport) extern uintptr_t g_rsxr_fn_loc;       // X_LOC     0x7BF420, context *0x135FBFC
__declspec(dllexport) extern uintptr_t g_rsxr_fn_strdtor;   // X_STRDTOR 0x85C810
__declspec(dllexport) extern uintptr_t g_rsxr_fn_vstrins;   // X_VSTRINS 0x417540, string vector insert
__declspec(dllexport) extern uintptr_t g_rsxr_fn_vintgrow;  // X_VINTGROW 0x5C5A50, int vector append
__declspec(dllexport) extern uintptr_t g_rsxr_fn_tnuuid;    // X_TNUUID 0x56C300, tuning name of an arrangement id

// TJ returns 0 for a tuning that isn't extended, else a handle for Rsxr_TnJsonPost.
__declspec(dllexport) uint32_t __cdecl Rsxr_TnJsonPre(void* raw, void* disp, void* json, int cents);
__declspec(dllexport) void __cdecl Rsxr_TnJsonPost(uint32_t handle);
// TU returns a handle, 0 = off. TUT records the tuning and attributes of the current thread's call.
__declspec(dllexport) uint32_t __cdecl Rsxr_TnUuidPre(void* out);
__declspec(dllexport) void __cdecl Rsxr_TnUuidTuning(void* tuning, void* attributes);
__declspec(dllexport) void __cdecl Rsxr_TnUuidPost(uint32_t handle);
// TN returns 1 when it already built the name in out, so the original is skipped. If it returns 0 and sets *post,
// call Rsxr_TnArrayPost after the original to mark an unknown tuning's stock name.
__declspec(dllexport) uint32_t __cdecl Rsxr_TnArrayPre(void* out, const int* offs, uint32_t* post);
__declspec(dllexport) void __cdecl Rsxr_TnArrayPost(void* out, uint32_t post);
// TSUM and TFLT. SortKind classifies a tuning (0 = stock or names off). SortPost moves the row's sum and key
// after 0x56D0B0 wrote the stock ones.
__declspec(dllexport) uint32_t __cdecl Rsxr_TnSortKind(void* json);
__declspec(dllexport) void __cdecl Rsxr_TnSortPost(uint32_t packed, int* sum, void* key);
// TFLL and TFLM, issue #620. Add the extended tunings to the song list's tuning filter, and check a song against
// one of them. FilterMatch returns 1 when the song matches.
__declspec(dllexport) void __cdecl Rsxr_TnFilterAppend(void* menu);
__declspec(dllexport) uint32_t __cdecl Rsxr_TnFilterMatch(void* json, void* attrs, uint32_t id);
// LBREC, LBSA and LBNSP, issue #692. Add the string count of an extended arrangement to its label, a game string. The
// first takes the arrangement's Attributes, the second its id.
__declspec(dllexport) void __cdecl Rsxr_TnLabelAttributes(void* label, void* attributes);
__declspec(dllexport) void __cdecl Rsxr_TnLabelUuid(void* label, void* id);

// Before and after callbacks of the Wrap mid-hooks (hooks_wrap.cpp).
__declspec(dllexport) void __cdecl Rsxr_Mid_TJBefore(RsxrMid::Context& c);
__declspec(dllexport) void __cdecl Rsxr_Mid_TJ(RsxrMid::Context& c);
__declspec(dllexport) void __cdecl Rsxr_Mid_TUBefore(RsxrMid::Context& c);
__declspec(dllexport) void __cdecl Rsxr_Mid_TU(RsxrMid::Context& c);
__declspec(dllexport) void __cdecl Rsxr_Mid_TNBefore(RsxrMid::Context& c);
__declspec(dllexport) void __cdecl Rsxr_Mid_TN(RsxrMid::Context& c);
__declspec(dllexport) void __cdecl Rsxr_Mid_TSUMBefore(RsxrMid::Context& c);
__declspec(dllexport) void __cdecl Rsxr_Mid_TSUM(RsxrMid::Context& c);
__declspec(dllexport) void __cdecl Rsxr_Mid_TFLT(RsxrMid::Context& c);
__declspec(dllexport) extern uintptr_t g_rsxr_target_TFLT;
__declspec(dllexport) void __cdecl Rsxr_Mid_TFLL(RsxrMid::Context& c);
__declspec(dllexport) void __cdecl Rsxr_Mid_TFLM(RsxrMid::Context& c);
__declspec(dllexport) extern uintptr_t g_rsxr_resume_TFLM;
__declspec(dllexport) void __cdecl Rsxr_Mid_LBREC(RsxrMid::Context& c);
__declspec(dllexport) void __cdecl Rsxr_Mid_LBSA(RsxrMid::Context& c);
__declspec(dllexport) void __cdecl Rsxr_Mid_LBNSP(RsxrMid::Context& c);
}

// The session copies' stdcall calls (hooks_callin.cpp).
extern RsxrMid::CallIn g_rsxr_callin_Tu8Advance, g_rsxr_callin_Tu8First;

// Args: TJ gets the tuning JSON and the cent offset, TU none, TN the output and the offsets.
inline constexpr RsxrMid::Wrap kRsxrWrapTJ{2, RsxrMid::Conv::Cdecl};
inline constexpr RsxrMid::Wrap kRsxrWrapTU{0, RsxrMid::Conv::Cdecl};
inline constexpr RsxrMid::Wrap kRsxrWrapTN{2, RsxrMid::Conv::Cdecl};
// TSUM wraps 0x56D0B0. Args: tuning JSON, int* sum, key string.
inline constexpr RsxrMid::Wrap kRsxrWrapTSUM{3, RsxrMid::Conv::Cdecl};

// ---- shared tuner hooks (hooks.cpp)

namespace rsxrtn {
struct Config;
}

namespace rsxrtuner {
struct Key;
}

// Rebuilds the wrong-instrument table and the stubs' fast-path flag.
void RsxrTuner_Refresh();
// The extra strings for the offset array offs, from the keys TK read or from the native session that owns the array.
bool RsxrTuner_KeyFor(const int* offs, rsxrtuner::Key* out);

// ---- tuning names (hooks_names.cpp)

void RsxrTn_Configure(const rsxrtn::Config& c);

// ---- native session (hooks_session.cpp)

extern "C" {
// Sets a native session's target. n is 6, 7 or 8 and extra holds the offsets of strings 6 and 7. bassStrings is
// 5 or 6 for extended bass. Returns false for a stock session. A refused conversion is kept so EnsureNative can retry.
bool RsxrTuner8_Apply(uint8_t* session, const int* offs, int n, const int extra[2], int bassStrings = 0);
// String count of the session's guitar (+0x2C -> +0x24 -> +0x0B), 0 if none is bound yet.
unsigned RsxrTuner8_GuitarCount(const uint8_t* session);
// Makes a stock session native when its guitar has 7 or 8 strings, or retries a deferred target.
// Without this the stock methods index the six-slot arrays with string 6. CONFIRMED crash at 0x5B1EF5 in
// UI_PlayerTuner_SetupPicks, tests/owner-crash1. Called before every method that has a native copy.
bool RsxrTuner8_EnsureNative(uint8_t* session, const char* where);
}
int RsxrTuner8_WrongEntries(RsxrWrongEnt* out, int max);

namespace rsxrtuner {
uint8_t Count(const uint8_t* session);
// The strings the tuner asks for. Emulated Bass leaves out the low B and high C.
uint8_t Tuned(const uint8_t* session);
// The lowest open note among the tuned strings.
int LowestOpen(const uint8_t* session);
// Sets the precision tuner labels of the extra strings from the session's open notes.
void SetLabels(const uint8_t* session);
// The extra strings of the native session whose stock offset array (+0x50) is offs. False when it's no such array.
bool SessionKey(const int* offs, Key* out);
// Whether the player's profile has Emulated Bass on. The switch stays set on guitar charts too.
bool EmulatesBass(uint32_t player);
// Whether every player on the bass path uses Emulated Bass.
bool AllBassesEmulated();
// Drops the tuner_autotune timer of a session, because a new session can get a freed one's address.
void ForgetAutotune(const uint8_t* session);
// Session log, at most 300 lines.
void Log(const char* fmt, const uint8_t* session, int a = 0, int b = 0, int c = 0);

using RsxrMid::Dword;

using rsxrmem::UncheckedRead;

using rsxrmem::UncheckedField;
}  // namespace rsxrtuner

// UI_PlayerTuner layout. The stock object is 0x278 bytes and the native tail follows it.
namespace rsxrtu {
// tools/rsxrlib/capacity.py uses the same formulas.
constexpr uint32_t kCap = rsxr::kStringCapacity;
constexpr uint32_t kStockSize = 0x278;
constexpr uint32_t kMagicOff = 0x278, kMagic = 0x38545552;  // 'RUT8'
constexpr uint32_t kOpen = 0x280;
constexpr uint32_t kOffsets = kOpen + 4 * kCap;
// The peaks stay 0x48 above the targets up to 9 strings. Above that they move right after the offsets.
// The TS8PEK copy of 0x5B0AA0 reads a target kPeaks - kOpen below its peak.
constexpr uint32_t kPeaks = (kOffsets + 4 * kCap > kOpen + 0x48) ? kOffsets + 4 * kCap : kOpen + 0x48;
constexpr uint32_t kLetters = kPeaks + 4 * kCap;
constexpr uint32_t kPicks = kLetters + 8 * kCap;
constexpr uint32_t kLastPick = kPicks + 4 * kCap;
constexpr uint32_t kCount = kLastPick + 4 * kCap;  // u8 string count
constexpr uint32_t kNative = kCount + 1;           // u8 1 = native session
constexpr uint32_t kTuned = kCount + 2;            // u8 strings the tuner asks for, below kCount in Emulated Bass
constexpr uint32_t kExtendedBass = kCount + 3;     // u8 1 = 5 or 6 string bass
constexpr uint32_t kOrder = kCount + 4;            // u8[kCap] tuning order, lowest string first
constexpr uint32_t kSessionSize = (kCount + 4 + kCap + 0xF) & ~0xFu;
static_assert(kOffsets + 4 * kCap <= kPeaks, "the targets and offsets lie below the peaks");
static_assert(kCap != 8 || (kOffsets == 0x2A0 && kPeaks == 0x2C8 && kLetters == 0x2E8 && kPicks == 0x328 &&
                            kLastPick == 0x348 && kCount == 0x368 && kSessionSize == 0x380),
              "capacity 8 keeps the layout the byte patches were generated for");
// Stock session arrays.
constexpr uint32_t kStockOpen = 0x38, kStockOff = 0x50, kStockPeaks = 0x80;
constexpr uint32_t kStockLetters = 0x114, kStockPicks = 0x144, kStockLast = 0x160, kCur = 0x74;
constexpr uint32_t kMode = 0x18;          // tuner mode 0..3
constexpr uint32_t kPlayer = 0x08;        // u32 player index
constexpr uint32_t kDetectorId = 0x0C;    // u32 pitch detector id
constexpr uint32_t kReversePass = 0x22D;  // u8 non-zero in mode 3's reverse pass, which starts at the last string
constexpr uint32_t kGuitar = kTunerSessionGuitar;
using rsxr::kGuitarInfo;
using rsxr::kInfoStrings;
}  // namespace rsxrtu
