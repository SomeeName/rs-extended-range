// The stock color ramps. The render thread paints the band lines of each candidate into the ramp after a self-check,
// with a read-back, and again when the color changes. What it can't paint is left as is. No reference is kept.
#include "d3d/swap_ramp.h"
#include "d3d/hookutil.h"
#include "d3d/iids.h"
#include "d3d/swap_foreign.h"
#include "d3d/swap_hook.h"
#include "d3d/swap_texio.h"
#include "d3d/texlist.h"
#include "features/colours/colours.h"
#include "platform/seh.h"
#include <cstdio>
#include <cstring>

namespace rsxrswap {
RampState g_ramp;
}  // namespace rsxrswap

namespace {
using rsxrd3d::LogQuiet;
using namespace rsxrswap;
constexpr unsigned kMaxRetries = 5, kRetryMs = 2000;
constexpr size_t kWhyLen = 200, kDescLen = 320;

// Under the game's list lock, re-check the candidate and take a reference while the engine can't free the texture.
// No C++ objects here, because of SEH.
int EngineAcquire(const RsxrCand& c, IDirect3DTexture9** out) {
    CRITICAL_SECTION* cs = g_ramp.listLock;
    if (!cs || !TryEnterCriticalSection(cs)) {
        return -1;  // never wait on the render thread
    }

    int r = 0;

    __try {
        if (RsxrTex_Revalidate(g_hook.mem, c.obj, reinterpret_cast<uintptr_t>(c.d3d), c.family, g_ramp.d3d9Lo,
                               g_ramp.d3d9Hi)) {
            auto* base = static_cast<IDirect3DBaseTexture9*>(c.d3d);

            r = SUCCEEDED(base->QueryInterface(kRsxrIID_Texture9, reinterpret_cast<void**>(out))) && *out ? 1 : 2;
        }
    } __except (Rsxr_FaultFilter(GetExceptionCode())) {
        r = 0;
    }

    LeaveCriticalSection(cs);

    return r;
}

void Refuse(RsxrCand& c, const char* why) {
    LogQuiet("ramp: %s d3d=%p '%s' left as it is: %s", RsxrTex_FamilyName(c.family), c.d3d, c.path, why);
    c.state = RsxrCandState::Refused;
}

void RetryLater(RsxrCand& c, const char* why) {
    if (++c.retries >= kMaxRetries) {
        char w[kWhyLen];

        std::snprintf(w, sizeof w, "%s (%u tries)", why, c.retries);
        Refuse(c, w);
        return;
    }

    LogQuiet("ramp: retry %s d3d=%p '%s' in %u ms (%u/%u): %s", RsxrTex_FamilyName(c.family), c.d3d, c.path, kRetryMs,
             c.retries, kMaxRetries, why);
    c.retryAtMs = GetTickCount() + kRetryMs;
    c.state = RsxrCandState::Retry;
}

// One line per ramp at its first paint, which the in-game checks read. After that only failures are logged.
void LogFirstSight(RsxrCand& c, const Inspection& in, bool ok, const PaintReport& rep, const char* why) {
    if (c.logged && ok) {
        return;
    }

    char desc[kDescLen];

    Describe(in, desc, sizeof desc);

    if (ok) {
        LogQuiet("ramp: %s d3d=%p '%s': %s; painted levels 0-%u (%u lines), read-back ok", RsxrTex_FamilyName(c.family),
                 c.d3d, c.path, desc, rep.customLevels - 1, rep.lines);

        c.logged = true;

        // Mips below the painted levels would show the stock blend on distant gems (#634). No ramp seen so far has
        // more than one level, and this line is how we would find out.
        if (RsxrRamp_UnpaintedMips(in.levels, rep.customLevels)) {
            LogQuiet("ramp: %s d3d=%p '%s': %ux%u fmt=%u has %u levels; levels %u-%u keep the stock blend, so distant "
                     "gems on the extra strings can mix colours",
                     RsxrTex_FamilyName(c.family), c.d3d, c.path, in.d.Width, in.d.Height, unsigned(in.d.Format),
                     in.levels, rep.customLevels, in.levels - 1);
        }
    } else {
        LogQuiet("ramp: %s d3d=%p '%s': %s; not painted: %s", RsxrTex_FamilyName(c.family), c.d3d, c.path, desc, why);
    }
}

// Render thread, c is claimed. Ends in Painted, Refused, Retry, Retired or back in `prev`.
void Process(RsxrCand& c, RsxrCandState prev) {
    if (g_ramp.injectFault) {
        RaiseException(EXCEPTION_ACCESS_VIOLATION, 0, 0, nullptr);  // simulated fault for tests
    }
    IDirect3DTexture9* t = nullptr;

    const int v = g_ramp.validator ? g_ramp.validator(c, &t) : EngineAcquire(c, &t);

    if (v < 0) {  // list lock busy, retry at the next bind
        c.state = prev;
        return;
    }

    if (v == 0) {
        LogQuiet("ramp: drop stale %s d3d=%p '%s': no longer that engine texture", RsxrTex_FamilyName(c.family), c.d3d,
                 c.path);
        RsxrCand_Retire(&c, c.d3d, true);
        return;
    }

    if (v != 1 || !t) {
        Refuse(c, "not a 2D texture");
        return;
    }

    char why[kWhyLen] = {};
    Inspection in;
    PaintReport rep;
    bool ok = Inspect(t, in, why, sizeof why);

    // Embedded textures are candidates by size only. A color ramp has gray rows 7 / 15 and, before its first paint,
    // rows that are uniform over their lines.
    if (ok && c.family == RsxrFamily::Embedded &&
        (in.kind != RsxrRampKind::FixedGrey || (!c.logged && RsxrRamp_RowStats(in.lv[0]).nonUniformRows))) {
        std::snprintf(why, sizeof why, "not a colour ramp (%s, non-uniform-rows=%u)", RsxrRamp_KindName(in.kind),
                      RsxrRamp_RowStats(in.lv[0]).nonUniformRows);
        ok = false;
    }

    ok = ok && PaintInPlace(t, in, g_ramp.cfg.rgb, rep, why, sizeof why);
    t->Release();
    RsxrRamp_CountPaint(ok);
    LogFirstSight(c, in, ok, rep, why);

    if (!ok) {
        // A failed lock may work later when the device is less busy. Everything else is final.
        if (std::strstr(why, "LockRect")) {
            RetryLater(c, why);
        } else {
            Refuse(c, why);
        }

        return;
    }

    c.colourGeneration = g_ramp.colourGeneration;
    c.retries = 0;
    c.state = RsxrCandState::Painted;
}

void ClaimAndProcess(RsxrCand* c, const void* d3d) {
    const RsxrCandState prev = c->state;
    if (!RsxrCand_Claim(c, d3d)) {
        return;
    }

    g_ramp.processing = c;
    Process(*c, prev);
    g_ramp.processing = nullptr;
}

// Render thread, every SetTexture. Paints a ramp as soon as the worker finds it, not at its first bind, because tails
// take their color row once, when the song creates them (#538).
void ProcessEager() {
    RsxrCand* c = RsxrCand_NextEager(GetTickCount());

    if (c) {
        ClaimAndProcess(c, c->d3d);
    }
}

// Render thread, new colors. Painted stock ramps go back to Pending, RSMods ramps compare their generation at the next
// bind.
void Recolour() {
    InterlockedExchange(&g_ramp.recolourReq, 0);
    const uint32_t rgb[2] = {uint32_t(g_ramp.recolourRgb[0]) & 0xFFFFFF, uint32_t(g_ramp.recolourRgb[1]) & 0xFFFFFF};
    const uint32_t rgb8[2] = {rsxrcolour::Colour8(0), rsxrcolour::Colour8(1)};
    if (rgb[0] == g_ramp.cfg.rgb[0] && rgb[1] == g_ramp.cfg.rgb[1] && rgb8[0] == g_ramp.rgb8[0] &&
        rgb8[1] == g_ramp.rgb8[1]) {
        return;
    }

    g_ramp.cfg.rgb[0] = rgb[0];
    g_ramp.cfg.rgb[1] = rgb[1];
    g_ramp.rgb8[0] = rgb8[0];
    g_ramp.rgb8[1] = rgb8[1];
    ++g_ramp.colourGeneration;
    const unsigned n = RsxrCand_RepaintAll();

    LogQuiet("ramp: new colours %06X / %06X (eighth string %06X / %06X): %u stock ramps to paint again",
             unsigned(rgb[0]), unsigned(rgb[1]), unsigned(rgb8[0]), unsigned(rgb8[1]), n);
}
}  // namespace

namespace rsxrswap {
void OnSet(IDirect3DDevice9* dev, DWORD stage, IDirect3DBaseTexture9* tex) {
    if (dev != g_hook.vt.dev || g_hook.overlayDrawing) {
        return;
    }

    if (g_ramp.recolourReq) {
        Recolour();
    }
    ProcessEager();
    rsxrcolour::DrainPending();  // publishes only on the manager's (CMBUILD) thread
    if (!tex) {
        return;
    }

    RsxrCand* c = RsxrCand_Find(tex);

    if (!c) {
        OnForeign(stage, tex);
        return;
    }

    const RsxrCandState s = c->state;

    if (s == RsxrCandState::Pending || (s == RsxrCandState::Retry && int32_t(GetTickCount() - c->retryAtMs) >= 0)) {
        ClaimAndProcess(c, tex);  // the game binds it now, the draw that follows sees the bands
    }
}

void AfterFault() {
    RsxrRamp_CountFault();
    UnlockAfterFault();
    RsxrCand* c = g_ramp.processing;

    g_ramp.processing = nullptr;
    if (c && c->state == RsxrCandState::Busy) {
        Refuse(*c, "fault while painting");
    }
}

void ResetRamp() {
    g_ramp.colourGeneration = 0;
    g_ramp.rgb8[0] = g_ramp.rgb8[1] = 0xFFFFFFFF;
    ResetForeign();
    g_ramp.injectFault = false;
    g_ramp.recolourReq = 0;
    g_ramp.processing = nullptr;
    ForgetLocked();
}
}  // namespace rsxrswap

void RsxrSwap_Configure(const RsxrSwapCfg& c) {
    g_ramp.cfg = c;
    InterlockedExchange(&g_ramp.recolourRgb[0], LONG(c.rgb[0]));
    InterlockedExchange(&g_ramp.recolourRgb[1], LONG(c.rgb[1]));
}

void RsxrSwap_RequestRecolour(const uint32_t rgb[2]) {
    InterlockedExchange(&g_ramp.recolourRgb[0], LONG(rgb[0] & 0xFFFFFF));
    InterlockedExchange(&g_ramp.recolourRgb[1], LONG(rgb[1] & 0xFFFFFF));
    InterlockedExchange(&g_ramp.recolourReq, 1);  // last, the render thread reads the colors after it
}

void RsxrSwap_SetEngine(CRITICAL_SECTION* listLock, uintptr_t lo, uintptr_t hi) {
    g_ramp.d3d9Lo = lo;
    g_ramp.d3d9Hi = hi;
    g_ramp.listLock = listLock;
}

void RsxrSwap_Stats(RsxrSwapStats* out) {
    RsxrSwapStats st{};

    st.installed = g_hook.vt.installed;
    st.rgb[0] = g_ramp.cfg.rgb[0];
    st.rgb[1] = g_ramp.cfg.rgb[1];
    st.rsmodsPainted = ForeignPainted();
    st.rsmodsLeft = ForeignLeft();

    for (int i = 0; i < RsxrCand_Count(); ++i) {
        const RsxrCand* c = RsxrCand_At(i);
        if (!c || !c->d3d) {
            continue;
        }

        switch (c->state) {
            case RsxrCandState::Painted:
                ++st.painted;
                break;
            case RsxrCandState::Refused:
                ++st.refused;
                break;
            case RsxrCandState::Retry:
                ++st.retry;
                break;
            default:
                ++st.pending;
                break;
        }
    }

    *out = st;
}

void RsxrSwap_InjectFaultForTests(bool on) {
    g_ramp.injectFault = on;
}

void RsxrSwap_SetValidatorForTests(RsxrSwapValidator v) {
    g_ramp.validator = v;
}
