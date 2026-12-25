// RSMods note ramps, render thread only. With custom string colors, Extended Range, separate note colors or rainbow
// notes, RSMods binds its own 256x128 ramp on stage 1 after the game bound the stock one. Its rows 7 / 15 hold fixed
// grays, so the extra strings would show that. Each such ramp gets its band lines painted in place at its first bind.
// A private data tag on the texture holds the color generation it was painted with. A new ramp has no tag and a color
// change makes every tag stale, so nothing is cached here and no reference is held.
#include "d3d/swap_foreign.h"
#include "d3d/hookutil.h"
#include "d3d/iids.h"
#include "d3d/swap.h"
#include "d3d/swap_ramp.h"
#include "d3d/swap_texio.h"
#include "features/colours/colours.h"
#include <cstdio>

namespace {
using namespace rsxrswap;
using rsxrd3d::LogQuiet;
constexpr DWORD kRsmodsStage = 1;  // RSMods binds its note ramps on stage 1
// RSMods' ramps are D3DXCreateTexture(256, 128, 1 level, A8R8G8B8, MANAGED).
constexpr UINT kRampW = 256, kRampH = 128;
// First-sight lines logged, then one line saying so. Rainbow notes make 180 ramps.
constexpr unsigned kMaxLogLines = 48;
constexpr size_t kWhyLen = 200, kDescLen = 320;

// {5C0A4E1D-7B2F-4D6A-9E31-2A846F11C358}, our private data on an RSMods ramp.
const GUID kPaintTag = {0x5C0A4E1D, 0x7B2F, 0x4D6A, {0x9E, 0x31, 0x2A, 0x84, 0x6F, 0x11, 0xC3, 0x58}};

struct Tag {
    uint32_t generation;  // colourGeneration of the last attempt
    uint32_t painted;     // 1 painted, 0 left as is
};

struct ForeignState {
    unsigned painted, left, logLines;
} g_foreign;

bool ReadTag(IDirect3DBaseTexture9* tex, Tag* tag) {
    DWORD size = sizeof *tag;

    return SUCCEEDED(tex->GetPrivateData(kPaintTag, tag, &size)) && size == sizeof *tag;
}

void Log(bool first, IDirect3DBaseTexture9* tex, const Inspection& in, bool ok, const char* why) {
    if (!first && ok) {
        return;
    }
    if (g_foreign.logLines > kMaxLogLines) {
        return;
    }

    if (++g_foreign.logLines > kMaxLogLines) {
        LogQuiet("ramp: more than %u RSMods ramps seen (rainbow notes?): further RSMods ramp lines not logged",
                 kMaxLogLines);
        return;
    }

    char desc[kDescLen];

    Describe(in, desc, sizeof desc);
    if (ok) {
        LogQuiet("ramp: RSMods ramp %p: %s; %s; painted, read-back ok (%06X / %06X)", static_cast<void*>(tex), desc,
                 RsxrRamp_KindName(in.kind), unsigned(g_ramp.cfg.rgb[0]), unsigned(g_ramp.cfg.rgb[1]));
    } else {
        LogQuiet("ramp: RSMods ramp %p: %s; %s; not painted: %s", static_cast<void*>(tex), desc,
                 RsxrRamp_KindName(in.kind), why);
    }
}

// Paints t's band lines. False with why when it is not an RSMods note ramp or the paint failed.
bool Paint(IDirect3DTexture9* t, Inspection& in, char* why, size_t whyLen) {
    if (!Inspect(t, in, why, whyLen)) {
        return false;
    }

    if (in.kind == RsxrRampKind::Other) {
        std::snprintf(why, whyLen, "rows 7/15 are neither grey nor string 5's");
        return false;
    }

    PaintReport rep;

    return PaintInPlace(t, in, g_ramp.cfg.rgb, rep, why, whyLen);
}
}  // namespace

namespace rsxrswap {
void OnForeign(DWORD stage, IDirect3DBaseTexture9* tex) {
    if (!g_ramp.cfg.rsmods || stage != kRsmodsStage) {
        return;
    }

    Tag tag{};
    const bool tagged = ReadTag(tex, &tag);

    if (tagged && tag.generation == g_ramp.colourGeneration) {
        return;  // already done with the current colors
    }

    IDirect3DTexture9* t = nullptr;
    if (FAILED(tex->QueryInterface(kRsxrIID_Texture9, reinterpret_cast<void**>(&t))) || !t) {
        return;
    }

    D3DSURFACE_DESC d{};

    // Cheap filter first. A stock ramp the worker hasn't listed yet is not RSMods' and fails the content test.
    if (FAILED(t->GetLevelDesc(0, &d)) || d.Width != kRampW || d.Height != kRampH || d.Format != D3DFMT_A8R8G8B8 ||
        d.Pool != D3DPOOL_MANAGED || d.Usage) {
        t->Release();
        return;
    }

    char why[kWhyLen] = {};
    Inspection in;
    const bool ok = Paint(t, in, why, sizeof why);
    const Tag now{g_ramp.colourGeneration, ok ? 1u : 0u};

    t->SetPrivateData(kPaintTag, &now, sizeof now, 0);
    t->Release();
    if (in.read && in.kind != RsxrRampKind::Other) {
        RsxrRamp_CountPaint(ok);
    }
    if (!tagged) {
        ++(ok ? g_foreign.painted : g_foreign.left);
    }
    Log(!tagged, tex, in, ok, why);
}

unsigned ForeignPainted() {
    return g_foreign.painted;
}

unsigned ForeignLeft() {
    return g_foreign.left;
}

void ResetForeign() {
    g_foreign = {};
}
}  // namespace rsxrswap
