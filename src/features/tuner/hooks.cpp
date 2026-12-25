#include "features/tuner/hooks.h"
#include "features/colours/colours.h"
#include "features/pitch/pitch.h"
#include "features/tuner/state.h"
#include "features/tuner/tuner.h"
#include "model/instrument.h"
#include "model/manifest.h"
#include "platform/build.h"
#include "platform/log.h"
#include "platform/safecopy.h"
#include "platform/seh.h"
#include <windows.h>
#include <cstdarg>
#include <cstdio>
#include <intrin.h>
#include <iterator>

// Shared tuner hooks TK, TS, W and AT. Game thread only.

extern "C" {
__declspec(dllexport) uintptr_t g_rsxr_tuner_auto = 0;
__declspec(dllexport) volatile long g_rsxr_tuner_any = 0;
__declspec(dllexport) uintptr_t g_rsxr_tuner_mgr = 0;
__declspec(dllexport) uintptr_t g_rsxr_lowrange = 0;
__declspec(dllexport) RsxrWrongEnt g_rsxr_wrong_tab[4] = {};
__declspec(dllexport) float g_rsxr_wrong_thr = float(rsxrtuner::kStockWrongThreshold);
__declspec(dllexport) uintptr_t g_rsxr_wrong_const = 0;  // X_WTHR, address of the game's 34.0
__declspec(dllexport) uintptr_t g_rsxr_fn_getdet = 0;
}

rsxrtuner::State rsxrtuner::g_state;

namespace {
using rsxrtn::kKey;
using rsxrtuner::g_state;
using rsxrtuner::Key;
using rsxrtuner::UncheckedField;

void UpdateAny() {
    long any = g_rsxr_tuner_auto ? 1 : 0;

    for (RsxrWrongEnt& w : g_rsxr_wrong_tab) {
        w = RsxrWrongEnt{};
    }

    if (RsxrTuner8_WrongEntries(g_rsxr_wrong_tab, int(std::size(g_rsxr_wrong_tab)))) {
        any = 1;
    }
    _InterlockedExchange(&g_rsxr_tuner_any, any);
}

__declspec(noinline) void Log(const char* fmt, ...) {
    try {
        char buf[512];
        va_list ap;

        va_start(ap, fmt);
        vsnprintf(buf, sizeof buf, fmt, ap);
        va_end(ap);
        RsxrLog("%s", buf);
    } catch (...) {
    }
}
}  // namespace

// ---- manifest key reader. tools/tests/test_manifest_readkey.py compiles this part, up to the end marker,
// on its own.
namespace {
// holder is the address of the target tuning's JSON object.
bool ReadKey(void* holder, int* t6, double* raw, const char* key = kKey) {
    void* obj = nullptr;

    __try {
        obj = holder ? *static_cast<void**>(holder) : nullptr;
    } __except (Rsxr_FaultFilter(GetExceptionCode())) {
        return false;
    }

    return rsxr::JsonOffset(obj, key, t6, raw);
}
}  // namespace

// ---- end of the manifest key reader (test_manifest_readkey.py)

namespace {
bool SessionAlive(const uint8_t* session) {
    uint8_t* mgr = g_rsxr_tuner_mgr ? *reinterpret_cast<uint8_t**>(g_rsxr_tuner_mgr) : nullptr;
    if (!mgr) {
        return false;
    }

    constexpr uint32_t kMgrSessions = 0x10, kMgrSlots = 4;  // session of each player slot

    for (uint32_t i = 0; i < kMgrSlots; ++i) {
        if (UncheckedField<uint8_t*>(mgr, kMgrSessions + i * 4) == session) {
            return true;
        }
    }

    return false;
}
}  // namespace

bool RsxrTuner_KeyFor(const int* offs, Key* out) {
    *out = Key{};

    const Key* k = offs ? g_state.keys.Find(offs) : nullptr;
    if (!k) {
        return offs && rsxrtuner::SessionKey(offs, out);
    }

    *out = *k;

    // RsxrString7 counts only next to RsxrString6, and an extended bass only without it.
    if (k->found) {
        out->bass = 0;
    } else {
        out->found7 = false;
    }

    return true;
}

namespace {
void ResetAll() {
    g_state.keys.Clear();

    for (rsxrtuner::Auto& a : g_state.autos) {
        a = rsxrtuner::Auto{};
    }

    UpdateAny();
}

void PublishedTarget(const uint8_t* session, int* n, int extra[2]);
}  // namespace

// ---- stub entry points ----
extern "C" void __cdecl Rsxr_TunerKey(int* offs, void* holder) {
    if (!offs) {
        return;
    }

    Key k{false, 0, 0.0};

    k.found = ReadKey(holder, &k.t6, &k.raw);
    double raw7 = 0.0;

    if (k.found) {
        k.found7 = ReadKey(holder, &k.t7, &raw7, rsxrtn::kKey8);
    } else if (int b = 0; ReadKey(holder, &b, &raw7, rsxrtn::kKeyBass4)) {
        k.bass = ReadKey(holder, &b, &raw7, rsxrtn::kKeyBass5) ? 6 : 5;
    }
    // The tuner shows the low B before song setup decides it. Without this the first extended-bass tuner kept slot 4
    // green, and the next guitar tuner kept the last bass song's grey B string.
    const uint32_t now = GetTickCount();

    rsxrcolour::SetBassLowB(rsxrtuner::BassLowB(k.bass != 0, g_state.guitarKeySeen, now - g_state.guitarKeyTick));

    if (!k.bass) {
        g_state.guitarKeySeen = true;
        g_state.guitarKeyTick = now;
    }

    const Key* old = g_state.keys.Find(offs);
    const bool changed = !old || old->found != k.found || old->t6 != k.t6 || old->found7 != k.found7 ||
                         old->t7 != k.t7 || old->bass != k.bass;

    g_state.keys.Put(offs, k);

    if (changed) {
        Log("tuner: target tuning read into %p: %s", offs,
            k.found  ? (k.found7 ? "manifest keys RsxrString6 and RsxrString7 present (8-string arrangement)"
                                 : "manifest key RsxrString6 present (7-string arrangement)")
            : k.bass ? "extended bass (RsxrString4)"
                     : "no RsxrString6 (6-string)");
    }
}

extern "C" void __cdecl Rsxr_TunerApply(uint8_t* session, const int* offs) {
    if (!session || !offs || (!g_rsxr_native_tuner && !RsxrTuner8_IsNative(session))) {
        return;  // isolation stops new migrations; existing sessions retain their tail ownership
    }

    const Key* k = g_state.keys.Find(offs);

    int n = !k || !k->found ? 6 : k->found7 ? 8 : 7;
    int extra[2] = {k && k->found ? k->t6 : 0, k && k->found7 ? k->t7 : 0};

    if (!k) {
        PublishedTarget(session, &n, extra);
    }
    if (!k && n <= 6) {
        return;  // TK read nothing and nothing was published, keep the state
    }

    RsxrTuner8_Apply(session, offs, n, extra, k ? k->bass : 0);
}

// W runs inside pushad with the x87 stack live and ST0 = the mean. Integer and SSE code only, so no CRT,
// no logging and no exception frame.
extern "C" void __cdecl Rsxr_WrongThreshold(uint8_t* session) {
    int thr = rsxrtuner::kStockWrongThreshold;

    for (const RsxrWrongEnt& w : g_rsxr_wrong_tab) {
        if (w.session && w.session == session) {
            thr = w.threshold;
        }
    }

    g_rsxr_wrong_thr = static_cast<float>(thr);
}

// W hooks the `fcomp dword [0x1224C6C]` (34.0) at 0x5B2DDE in UI_PlayerTuner_CheckWrongInstrument.
// ST0 = mean of ten detected notes, ESI = session. The replayed fcomp only orders ST0 against the constant k, so we
// set ST0 to k - 1, k or k + 1 by how the mean compares to the session's threshold. A NaN stays unordered.
extern "C" void __cdecl Rsxr_Mid_W(RsxrMid::Context& c) {
    if (!g_rsxr_lowrange || !g_rsxr_tuner_any || !g_rsxr_wrong_const) {
        return;
    }

    Rsxr_WrongThreshold(RsxrMid::Ptr(c.esi));
    const int order = c.CompareSt0(g_rsxr_wrong_thr);

    if (order != 2) {
        const double k = *RsxrMid::Ptr<const float>(uint32_t(g_rsxr_wrong_const));

        static_cast<void>(c.SetSt0(k + order));  // cannot fail: CompareSt0 found ST0
    }
}

// GT hooks 0x5B2AD5 in UI_PlayerTuner_GetTolerance, a read of the guitar base table with EAX = string.
// The table has six entries, so strings 6 and 7 read bass notes behind it and got a too wide window (issue #512).
// We do the read ourselves and give strings 6 and 7 their standard open note.
extern "C" {
__declspec(dllexport) uintptr_t g_rsxr_resume_GT = 0;
}

extern "C" void __cdecl Rsxr_Mid_GT(RsxrMid::Context& c) {
    c.eax = uint32_t(rsxrtuner::ToleranceBase(int(c.eax)));
    c.jump = uint32_t(g_rsxr_resume_GT);
}

// ---- Emulated Bass ----
// Emulated Bass is the profile property GuitarSimulated. The game combines it with the player's instrument class.
bool rsxrtuner::EmulatesBass(uint32_t player) {
    // 0x861F50, the same on both builds. Returns whether the property exists.
    using ProfileFlagFn = uint8_t(__cdecl*)(uint32_t player, const char* name, uint8_t* value);

    const uintptr_t read = Rsxr_GameVA(uint32_t(g_state.profileFlag));

    if (!read) {
        return false;
    }

    __try {
        uint8_t value = 0;

        return reinterpret_cast<ProfileFlagFn>(read)(player, "GuitarSimulated", &value) && value;
    } __except (Rsxr_FaultFilter(GetExceptionCode())) {
        return false;
    }
}

namespace {
// 0x594190. Returns 1 for a guitar and 2 for a bass. The player is a stack argument on September 2022 and in ECX on
// Learn & Play.
bool OnBassPath(uint32_t player) {
    using StackFn = int(__cdecl*)(uint32_t player);
    using RegisterFn = int(__fastcall*)(uint32_t player);

    const uintptr_t read = Rsxr_GameVA(uint32_t(g_state.guitarClass));

    if (!read) {
        return false;
    }

    __try {
        const int kind = RsxrBuild_Current() == RsxrBuild::LearnAndPlay ? reinterpret_cast<RegisterFn>(read)(player)
                                                                        : reinterpret_cast<StackFn>(read)(player);

        return rsxr::IsBassKind(kind);
    } __except (Rsxr_FaultFilter(GetExceptionCode())) {
        return false;
    }
}
}  // namespace

bool rsxrtuner::AllBassesEmulated() {
    constexpr uint32_t kPlayers = 2;
    bool any = false;

    for (uint32_t player = 0; player < kPlayers; ++player) {
        if (!OnBassPath(player)) {
            continue;
        }
        if (!EmulatesBass(player)) {
            return false;
        }

        any = true;
    }

    return any;
}

// TE1 and TE2 hook the end of each string step in the stock "tuner needed" checks, issue #510. [ebp-0x20] holds the
// string. On string 5 we also compare the extra keys, so a song that differs only on its 7th or 8th string still
// brings up the tuner.
//  - TE1 0x5B6EB3 in 0x5B6DA0 compares [ebp-0x28] with EAX. EBX = target tuning, EDI = profile tuning.
//  - TE2 0x5B69F6 in 0x5B68F0 compares EDI with EAX. [ebp+0xC] = song tuning, EBX = profile tuning of player 0.
// In Emulated Bass the tuner doesn't ask for an extended bass's low B and high C, so they don't count. TE1 can't tell
// its player, so they count while any player on the bass path has a real bass.
extern "C" {
__declspec(dllexport) uintptr_t g_rsxr_resume_TE1 = 0, g_rsxr_target_TE1 = 0;
__declspec(dllexport) uintptr_t g_rsxr_resume_TE2 = 0, g_rsxr_target_TE2 = 0;
}

namespace {
constexpr const char* kExtraKeys[4] = {rsxrtn::kKeyBass4, rsxrtn::kKeyBass5, rsxrtn::kKey, rsxrtn::kKey8};

void ReadExtras(void* obj, rsxrtuner::ExtraKey out[4]) {
    for (int k = 0; k < 4; ++k) {
        out[k] = rsxrtuner::ExtraKey{};
        out[k].has = obj && rsxr::JsonOffset(obj, kExtraKeys[k], &out[k].offset);
    }
}

// Whether the target asks for a retune at this string. equal is the game's own compare.
bool StringDiffers(int string, bool equal, void* target, void* profile, bool (*emulated)()) {
    if (string < rsxr::kStockBassStrings) {
        return !equal;
    }

    rsxrtuner::ExtraKey t[4], p[4];

    ReadExtras(target, t);

    if ((t[0].has || t[1].has) && emulated()) {
        t[0] = t[1] = rsxrtuner::ExtraKey{};
        equal = true;
    }

    if (string < 5 || !equal || (!t[0].has && !t[1].has && !t[2].has && !t[3].has)) {
        return !equal;
    }

    ReadExtras(profile, p);

    return rsxrtuner::ExtrasDiffer(t, p);
}

void TuneCompare(RsxrMid::Context& c, bool equal, void* target, void* profile, bool (*emulated)(), uintptr_t resume,
                 uintptr_t differs) {
    const RsxrMid::GameFcw fcw(c);  // the JSON and profile reads run game code
    const int string = *RsxrMid::Ptr<const int>(c.ebp - 0x20);

    c.jump = uint32_t(StringDiffers(string, equal, target, profile, emulated) ? differs : resume);
}

bool FirstPlayerEmulated() {
    return rsxrtuner::EmulatesBass(0);
}
}  // namespace

extern "C" void __cdecl Rsxr_Mid_TE1(RsxrMid::Context& c) {
    const bool equal = *RsxrMid::Ptr<const uint32_t>(c.ebp - 0x28) == c.eax;

    TuneCompare(c, equal, RsxrMid::Ptr(c.ebx), RsxrMid::Ptr(c.edi), &rsxrtuner::AllBassesEmulated, g_rsxr_resume_TE1,
                g_rsxr_target_TE1);
}

extern "C" void __cdecl Rsxr_Mid_TE2(RsxrMid::Context& c) {
    const bool equal = c.edi == c.eax;
    void* song = *RsxrMid::Ptr<void* const>(c.ebp + 0xC);

    TuneCompare(c, equal, song, RsxrMid::Ptr(c.ebx), &FirstPlayerEmulated, g_rsxr_resume_TE2, g_rsxr_target_TE2);
    c.eax = *RsxrMid::Ptr<const uint32_t>(c.ebp - 0x20);  // the displaced `mov eax,[ebp-20h]`
}

namespace {
using GetDetectorFn = void*(__fastcall*)(uint32_t id, void* edx);

void* GetDetector(uint32_t id) {
    __try {
        return g_rsxr_fn_getdet ? reinterpret_cast<GetDetectorFn>(g_rsxr_fn_getdet)(id, nullptr) : nullptr;
    } __except (Rsxr_FaultFilter(GetExceptionCode())) {
        return nullptr;
    }
}

// Lowers the detector's lowest open note (+0x11F8) to the session's lowest, and never raises it. Only for a detector
// that is linked to its matcher, and on a bass only with extra strings.
void LowerDetectorTo(const uint8_t* session, int low) {
    uint8_t* det = static_cast<uint8_t*>(GetDetector(Rsxr_SafeRead<uint32_t>(session, rsxrtu::kDetectorId)));
    if (!det) {
        return;
    }

    uint8_t* input = UncheckedField<uint8_t*>(det, rsxr::kDetOwner);
    uint8_t* matcher = input ? UncheckedField<uint8_t*>(input, rsxr::kInputMatcher) : nullptr;
    if (!matcher || UncheckedField<uint8_t*>(matcher, rsxr::kMatcherDetector) != det) {
        return;
    }
    if (rsxr::IsBassKind(UncheckedField<int>(det, rsxr::kDetInstrument)) &&
        rsxrtuner::Count(session) <= rsxr::kStockBassStrings) {
        return;
    }

    int& cur = UncheckedField<int>(det, rsxr::kDetLowestOpen);
    if (low >= cur) {
        return;
    }

    Log("tuner: low range: detector %p lowest open %d -> %d, wrong-instrument threshold %d", det, cur, low,
        rsxrtuner::WrongThreshold(low));
    cur = low;
    RsxrPitch_DetFloor(det, 0);
}

// native_tuner without a manifest key. Uses a string count of 7 or 8 published on the session's guitar and the
// extra offsets from the detector's tuning8 tail.
void PublishedTarget(const uint8_t* session, int* n, int extra[2]) {
    __try {
        const int published = int(RsxrTuner8_GuitarCount(session));
        if (published < 7 || published > 8 || published <= *n) {
            return;
        }

        uint8_t* det = static_cast<uint8_t*>(GetDetector(Rsxr_SafeRead<uint32_t>(session, rsxrtu::kDetectorId)));
        const bool tail = det && RsxrPitch_Tailed(det, rsxrp::kTailDetector);

        for (int s = *n; s < published; ++s) {
            extra[s - 6] = tail ? Rsxr_SafeRead<int16_t>(det, rsxrp::kDetTuning8 + 2 * uint32_t(s)) : 0;
        }

        Log("tuner: native tuner: no manifest key for %d strings, the guitar's published count %d (offsets %s)", *n,
            published, tail ? "from the detector's tuning8" : "0: no detector tail");
        *n = published;
    } __except (Rsxr_FaultFilter(GetExceptionCode())) {
    }
}
}  // namespace

extern "C" void RsxrTuner_LowerDetectorTo(const uint8_t* session, int lowestOpen) {
    LowerDetectorTo(session, lowestOpen);
}

void RsxrTuner_Refresh() {
    UpdateAny();
}

void rsxrtuner::ForgetAutotune(const uint8_t* session) {
    for (Auto& a : g_state.autos) {
        if (a.session == session) {
            a = Auto{};
        }
    }
}

extern "C" uint32_t __cdecl Rsxr_TunerAutotune(uint8_t* session) {
    if (!g_rsxr_tuner_auto) {
        return 0;
    }

    rsxrtuner::Auto* free = nullptr;

    for (rsxrtuner::Auto& x : g_state.autos) {
        if (x.session != session) {
            if (!free && (!x.session || !SessionAlive(x.session))) {
                free = &x;
            }
            continue;
        }

        const uint32_t now = GetTickCount();
        const int cur = Rsxr_SafeRead<int>(session, rsxrtu::kCur);

        if (cur != x.cur) {
            x.cur = cur;
            x.tick = now;
            return 0;
        }

        if (now - x.tick < uint32_t(g_rsxr_tuner_auto) * 1000u) {
            return 0;
        }

        x.tick = now;  // once per interval
        Log("tuner: [debug] tuner_autotune: string %d reported tuned", x.cur);
        return 1;
    }

    // First query of the session, or autotune was turned on during it. The interval starts now.
    if (free && session) {
        *free = rsxrtuner::Auto{session, GetTickCount(), UncheckedField<int>(session, rsxrtu::kCur)};
        Log("tuner: [debug] tuner_autotune=%u: session %p string %d reports tuned in %u s", unsigned(g_rsxr_tuner_auto),
            session, free->cur, unsigned(g_rsxr_tuner_auto));
    }

    return 0;
}

void RsxrTuner_Stats(RsxrTunerStats* out) {
    RsxrTunerStats st{};

    for (const RsxrWrongEnt& w : g_rsxr_wrong_tab) {  // snapshot of the live native sessions
        if (w.session) {
            ++st.sessions;
        }
    }

    st.any = st.sessions || g_rsxr_tuner_auto;
    *out = st;
}

// ---- mid-hooks ----
using rsxrtuner::Dword;

// TK hooks 0x5B8480, Play_Tuning_ReadStringOffsets. ECX = int[6] out, [esp+4] = holder of the tuning JSON.
// The native session and TN need the keys per array.
extern "C" __declspec(dllexport) void __cdecl Rsxr_Mid_TK(RsxrMid::Context& c) {
    const RsxrMid::GameFcw fcw(c);  // game code runs below, so use the game's x87 control word

    Rsxr_TunerKey(reinterpret_cast<int*>(c.ecx), reinterpret_cast<void*>(Dword(c.esp + 4)));
}

// TS hooks 0x5AF200, Play_TunerSession_ApplyTuning. [esp+4] = session, EDI = offsets.
extern "C" __declspec(dllexport) void __cdecl Rsxr_Mid_TS(RsxrMid::Context& c) {
    const RsxrMid::GameFcw fcw(c);  // the profile read runs game code

    Rsxr_TunerApply(reinterpret_cast<uint8_t*>(Dword(c.esp + 4)), reinterpret_cast<const int*>(c.edi));
}

// ---- startup ----
void RsxrTuner_Configure() {
    const RsxrTunerConfig& c = RsxrTuner_Config();

    g_rsxr_lowrange = c.tunerLowRange ? 1 : 0;
    RsxrLog("config: [tuner] lowrange=%d -> %s", c.tunerLowRangeRaw,
            c.tunerLowRange
                ? "7-string tuner: wrong-instrument threshold and detector lowest open follow the lowest string"
                : "stock (wrong-instrument threshold 34)");
    g_rsxr_tuner_auto = static_cast<uintptr_t>(c.tunerAutotune);
    // The game build isn't known yet, so these stay September 2022 addresses until they are used.
    g_state.profileFlag = 0x861F50;
    g_state.guitarClass = 0x594190;
    ResetAll();
    RsxrLog("config: [debug] tuner_autotune=%d%s", c.tunerAutotune,
            c.tunerAutotune ? " s (TEST DRIVING: strings report tuned by themselves)" : " (off)");
    rsxrtn::Config tn;

    tn.on = c.tunerNames;
    std::snprintf(tn.prefix, sizeof tn.prefix, "%s", c.namePrefix.c_str());
    std::snprintf(tn.suffix, sizeof tn.suffix, "%s", c.nameSuffix.c_str());
    RsxrTn_Configure(tn);
    g_rsxr_tn_on = c.tunerNames ? 1 : 0;
    const int b0[7] = {0, 0, 0, 0, 0, 0, 0};

    RsxrLog("config: [tuner] names=%d name_prefix=\"%s\" name_suffix=\"%s\"%s -> %s", c.tunerNamesRaw, tn.prefix,
            tn.suffix, c.nameAffixValid ? "" : " (INVALID text replaced by the default)",
            c.tunerNames ? ("extended tuning names, e.g. \"" + rsxrtn::KnownDisplay(b0, tn, 0, false) + "\"").c_str()
                         : "stock tuning names");
}
