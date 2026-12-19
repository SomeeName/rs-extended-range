#include "features/tuner/hooks.h"
#include "features/colours/colours.h"
#include "features/pitch/pitch.h"
#include "features/tuner/state.h"
#include "features/tuner/tuner.h"
#include "model/instrument.h"
#include "model/manifest.h"
#include "platform/log.h"
#include "platform/safecopy.h"
#include "platform/seh.h"
#include <windows.h>
#include <cstdarg>
#include <cstdio>
#include <intrin.h>
#include <iterator>

// The tuner's shared hooks (TK, TS, W, AT): the manifest key per offset array, the native 8-slot session hand-off
// (hooks_session.cpp), the wrong-instrument threshold and [debug] tuner_autotune. Game thread only.

extern "C" {
__declspec(dllexport) uintptr_t g_rsxr_tuner_auto = 0;
__declspec(dllexport) volatile long g_rsxr_tuner_any = 0;
__declspec(dllexport) uintptr_t g_rsxr_tuner_mgr = 0;
__declspec(dllexport) uintptr_t g_rsxr_lowrange = 0;
__declspec(dllexport) RsxrWrongEnt g_rsxr_wrong_tab[4] = {};
__declspec(dllexport) float g_rsxr_wrong_thr = float(rsxrtuner::kStockWrongThreshold);
__declspec(dllexport) uintptr_t g_rsxr_wrong_const = 0;  // X_WTHR: the address of the game's threshold (34.0)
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

// ---- the manifest key reader: ReadKey over model/manifest.h. tools/tests/test_manifest_readkey.py compiles
// model/manifest.h and this part (from here to the end marker) on its own.
namespace {
// holder = the address of the target tuning's JSON object.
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

    constexpr uint32_t kMgrSessions = 0x10, kMgrSlots = 4;  // the tuner manager's session per player slot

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
        return false;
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
    // The tuner shows the low B before the song setup decides it (bass hooks): without this the first extended-bass
    // tuner kept slot 4 green and the next guitar's tuner kept the last bass song's grey B string.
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
        return;  // not read by TK and nothing published: keep the state
    }

    RsxrTuner8_Apply(session, offs, n, extra, k ? k->bass : 0);
}

// W: called inside pushad with the tuner's x87 stack live (ST0 = the mean). Integer and SSE only
// (a float assignment compiles to movss; no CRT, no logging, no exception frame).
extern "C" void __cdecl Rsxr_WrongThreshold(uint8_t* session) {
    int thr = rsxrtuner::kStockWrongThreshold;

    for (const RsxrWrongEnt& w : g_rsxr_wrong_tab) {
        if (w.session && w.session == session) {
            thr = w.threshold;
        }
    }

    g_rsxr_wrong_thr = static_cast<float>(thr);
}

// W - `fcomp dword [1224C6Ch]` (34.0, its address from ref site X_WTHR) of UI_PlayerTuner_CheckWrongInstrument
// 0x5B2DDE, ST0 = the mean of ten detected notes, ESI = session. Full mode: it reads and edits the x87 stack. With
// [tuner] lowrange=1 and a tuner state the session's threshold decides: the replayed fcomp only yields the order of ST0
// against that constant k and pops it, so ST0 becomes k - 1, k or k + 1 by the exact order of the mean against the
// session's threshold (CompareSt0; exact for any |k| below 2^24). A NaN stays and compares unordered, as with any
// threshold. Otherwise the stock replay.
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

// GT (0x5B2AD5 in UI_PlayerTuner_GetTolerance 0x5B2A80, `mov eax,[eax*4+guitar base]`, EAX = [ebp+10h] = string): the
// guitar base table has six entries, so strings 6 / 7 read the bass table behind it (28 / 33) and the tuner's window
// for a standard 7th / 8th string grew with that false distance (issue #512). The callback does the read itself
// (strings 0..5: the game's table values, model/tuning.h) and resumes after it: strings 6 / 7 take their own standard
// open note.
extern "C" {
__declspec(dllexport) uintptr_t g_rsxr_resume_GT = 0;
}

extern "C" void __cdecl Rsxr_Mid_GT(RsxrMid::Context& c) {
    c.eax = uint32_t(rsxrtuner::ToleranceBase(int(c.eax)));
    c.jump = uint32_t(g_rsxr_resume_GT);
}

// TE1 / TE2 (issue #510): the stock "tuner needed" compares, `cmp a,b; jnz <differs>` at the end of each
// string0..5 iteration ([ebp-20h] = the string). On string 5 the extra strings (RsxrString4..7) of the target are
// compared too, so a song that differs from the last tuning only on its 7th / 8th string still brings up the tuner.
// (A bass chart's extra strings are string4 / string5 themselves; its RsxrString4 / 5 markers hold the same values.)
//  - TE1 0x5B6EB3 in 0x5B6DA0 (Play_Tuner_IsNeeded and the tuner menus): [ebp-28h] vs EAX, EBX = the target tuning,
//    EDI = the profile's current tuning.
//  - TE2 0x5B69F6 in 0x5B68F0 (0x5B7350, "retune needed"): EDI vs EAX (and the next `mov eax,[ebp-20h]`), [ebp+0Ch] =
//  the song's tuning, EBX = the
//    profile's current tuning.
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

bool ExtrasDiffer(void* target, void* profile) {
    rsxrtuner::ExtraKey t[4], p[4];

    ReadExtras(target, t);

    if (!t[0].has && !t[1].has && !t[2].has && !t[3].has) {
        return false;
    }

    ReadExtras(profile, p);

    return rsxrtuner::ExtrasDiffer(t, p);
}

void TuneCompare(RsxrMid::Context& c, bool equal, void* target, void* profile, uintptr_t resume, uintptr_t differs) {
    const bool last = *RsxrMid::Ptr<const int>(c.ebp - 0x20) == 5;

    c.jump = uint32_t(!equal || (last && ExtrasDiffer(target, profile)) ? differs : resume);
}
}  // namespace

extern "C" void __cdecl Rsxr_Mid_TE1(RsxrMid::Context& c) {
    const bool equal = *RsxrMid::Ptr<const uint32_t>(c.ebp - 0x28) == c.eax;

    TuneCompare(c, equal, RsxrMid::Ptr(c.ebx), RsxrMid::Ptr(c.edi), g_rsxr_resume_TE1, g_rsxr_target_TE1);
}

extern "C" void __cdecl Rsxr_Mid_TE2(RsxrMid::Context& c) {
    const bool equal = c.edi == c.eax;
    void* song = *RsxrMid::Ptr<void* const>(c.ebp + 0xC);

    TuneCompare(c, equal, song, RsxrMid::Ptr(c.ebx), g_rsxr_resume_TE2, g_rsxr_target_TE2);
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

// Lowest-open policy (detector +11F8h = string0 + 40 from SetTuning): lowered to the session's lowest
// open note, never raised. Only a guitar detector linked to its matcher (as Rsxr_OnSongTuning checks).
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
    if (rsxr::IsBassKind(UncheckedField<int>(det, rsxr::kDetInstrument))) {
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

// [neck] native_tuner, no manifest key: a count feat/publish published on the session's guitar
// (InstrumentInfo +0Bh 7 / 8) with the 7th / 8th offsets of the detector's tuning8 tail (pitch8).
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

    // The session's first query (or autotune was switched on during it): its interval starts now.
    if (free && session) {
        *free = rsxrtuner::Auto{session, GetTickCount(), UncheckedField<int>(session, rsxrtu::kCur)};
        Log("tuner: [debug] tuner_autotune=%u: session %p string %d reports tuned in %u s", unsigned(g_rsxr_tuner_auto),
            session, free->cur, unsigned(g_rsxr_tuner_auto));
    }

    return 0;
}

void RsxrTuner_Stats(RsxrTunerStats* out) {
    RsxrTunerStats st{};

    for (const RsxrWrongEnt& w : g_rsxr_wrong_tab) {  // the live native sessions (UpdateAny), a snapshot for display
        if (w.session) {
            ++st.sessions;
        }
    }

    st.any = g_rsxr_tuner_any != 0;
    *out = st;
}

// ---- mid-hooks ----
using rsxrtuner::Dword;

// TK - entry of Play_Tuning_ReadStringOffsets 0x5B8480 (ECX = int[6] out, [esp+4] = the holder of the
// target tuning JSON). The native tuner session and the tuning names (TN) need the key per array.
extern "C" __declspec(dllexport) void __cdecl Rsxr_Mid_TK(RsxrMid::Context& c) {
    const RsxrMid::GameFcw fcw(c);  // game code runs below: the game's x87 control word

    Rsxr_TunerKey(reinterpret_cast<int*>(c.ecx), reinterpret_cast<void*>(Dword(c.esp + 4)));
}

// TS - entry of Play_TunerSession_ApplyTuning 0x5AF200 ([esp+4] = session, EDI = the offsets).
extern "C" __declspec(dllexport) void __cdecl Rsxr_Mid_TS(RsxrMid::Context& c) {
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
