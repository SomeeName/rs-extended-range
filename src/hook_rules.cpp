// The groups' failure state, the unit cascade and the write conditions (hook_rules.h): which site Rsxr_Startup
// writes, given the features' switches.
#include "hook_rules.h"
#include "features/chords/chords.h"
#include "features/clite/clite.h"
#include "features/colours/colours.h"
#include "features/diagrams/diagrams.h"
#include "features/extras/extras.h"
#include "features/fretgrid/fretgrid.h"
#include "features/frets/frets.h"
#include "features/headstock/headstock.h"
#include "features/menuload/menuload.h"
#include "features/nextgrid/nextgrid.h"
#include "features/pitch/pitch.h"
#include "features/psarc/psarc.h"
#include "features/publish/publish.h"
#include "features/scene/scene.h"
#include "features/string7/string7.h"
#include "features/strings/strings.h"
#include "features/tones/tones.h"
#include "features/tuner/tuner.h"
#include "model/gates.h"

namespace {
bool g_featureOff[size_t(RsxrFeature::Count)] = {};

static_assert(size_t(RsxrFeature::Count) <= 32, "a prerequisite mask has one bit per feature group");

constexpr uint32_t Bit(RsxrFeature f) {
    return 1u << unsigned(f);
}

// The native layouts the tuner session copies its edits from, and the five layouts the publication ports need.
constexpr uint32_t kTunerNeeds = Bit(RsxrFeature::Strings) | Bit(RsxrFeature::Fretgrid) | Bit(RsxrFeature::Colours);
constexpr uint32_t kPublishNeeds = kTunerNeeds | Bit(RsxrFeature::Pitch) | Bit(RsxrFeature::Nextgrid);

// The runtime switches a group's failure clears (read by its stubs / callbacks); a group without a row has none.
// unitName is the readable name of a member of the native 7-string unit (nullptr for other groups). The members come
// first, in the order the startup check names a missing one. needs holds the Bit of every group whose switch must be
// on for this one. The C-lite and publication rules that take the other half along are written out in
// Rsxr_DisableFeature instead.
struct GroupSwitches {
    RsxrFeature group;
    uintptr_t* a;
    uintptr_t* b;  // or nullptr
    const char* unitName;
    uint32_t needs;
};

const GroupSwitches kGroupSwitches[] = {
    {RsxrFeature::Colours, &g_rsxr_native_colours, nullptr, "the native colours (8-column ColourManager)", 0},
    {RsxrFeature::Pegs, &g_rsxr_native_pegset, nullptr, "the native PegSet", 0},
    {RsxrFeature::Strings, &g_rsxr_native_strings, nullptr, "the native GuitarStrings", 0},
    {RsxrFeature::Fretgrid, &g_rsxr_native_fretgrid, nullptr, "the native FretGrid", 0},
    {RsxrFeature::Pitch, &g_rsxr_native_pitch, nullptr, "the native pitch storage", 0},
    {RsxrFeature::Nextgrid, &g_rsxr_native_nextgrid, nullptr, "the native next-note grid", 0},
    {RsxrFeature::Tuner, &g_rsxr_native_tuner, nullptr, "the native tuner session", kTunerNeeds},
    {RsxrFeature::Publish, &g_rsxr_publish_ports, &g_rsxr_native_publish, "the native publication ports",
     kPublishNeeds},
    {RsxrFeature::Clite, &g_rsxr_clite, nullptr, "C-lite (the guitar build with 7/8 strings)", 0},
    {RsxrFeature::Diagrams, &g_rsxr_diagrams, nullptr, nullptr, 0},
    {RsxrFeature::Chords, &g_rsxr_native_chordloops, nullptr, nullptr, Bit(RsxrFeature::Strings)},
    {RsxrFeature::Glow, &g_rsxr_glow_fix, nullptr, nullptr, 0},
    {RsxrFeature::MenuLoad, &g_rsxr_menu_retry, nullptr, nullptr, 0},
    {RsxrFeature::Tones, &g_rsxr_tones, nullptr, nullptr, 0},
    {RsxrFeature::TuningFilter, &g_rsxr_tn_filter, nullptr, nullptr, 0},
};

bool SwitchesOn(const GroupSwitches& g) {
    return *g.a && (!g.b || *g.b);
}

// Whether every group that `f` needs has its switches on. nativeStrings stands in for the native strings switch,
// because Rsxr_ShouldPatch takes that one as a parameter.
bool NeedsOn(RsxrFeature f, bool nativeStrings) {
    uint32_t needs = 0;

    for (const GroupSwitches& g : kGroupSwitches) {
        if (g.group == f) {
            needs = g.needs;
        }
    }

    for (const GroupSwitches& g : kGroupSwitches) {
        if (!(needs & Bit(g.group))) {
            continue;
        }

        if (g.group == RsxrFeature::Strings ? !nativeStrings : !SwitchesOn(g)) {
            return false;
        }
    }

    return true;
}

// Marks one group failed and clears its switches (no cascade).
void MarkOff(RsxrFeature f) {
    g_featureOff[size_t(f)] = true;

    for (const GroupSwitches& g : kGroupSwitches) {
        if (g.group != f) {
            continue;
        }

        *g.a = 0;

        if (g.b) {
            *g.b = 0;
        }
    }
}
}  // namespace

const char* Rsxr_FirstMissingUnitMember() {
    for (const GroupSwitches& g : kGroupSwitches) {
        if (g.unitName && !SwitchesOn(g)) {
            return g.unitName;
        }
    }

    return nullptr;
}

bool Rsxr_FeatureDisabled(RsxrFeature f) {
    return size_t(f) < size_t(RsxrFeature::Count) && g_featureOff[size_t(f)];
}

void Rsxr_ResetFeatureFailures() {
    for (auto& b : g_featureOff) {
        b = false;
    }
}

bool Rsxr_DisableFeature(RsxrFeature f) {
    if (f == RsxrFeature::Core || size_t(f) >= size_t(RsxrFeature::Count)) {
        return false;
    }

    MarkOff(f);

    // Native 7-string mode is both halves: C-lite (the guitar is built with the count) and the native_publish
    // ports (the layouts that can show it). One half failing takes the other with it: a half cannot stand alone.
    if (f == RsxrFeature::Clite && g_rsxr_publish_ports) {
        MarkOff(RsxrFeature::Publish);
    }

    if (f == RsxrFeature::Publish && g_rsxr_clite) {
        MarkOff(RsxrFeature::Clite);
    }

    // The native tuner session carries copies of the GuitarStrings / FretGrid / colour edits: without any of them it
    // must go too (its switch only; the Tuner group itself stays).
    if (!NeedsOn(RsxrFeature::Tuner, g_rsxr_native_strings != 0)) {
        g_rsxr_native_tuner = 0;
    }

    // A guitar built with 7 needs the native PegSet: GKC writes peg request 7/8 and the stock
    // Rnd_PegSet_Load 0x59C4D0 would loop over it on the six-slot stock layout. Any loss of Pegs (startup config or a
    // runtime isolation after the initial configuration) takes clite and the ports with it before the next round.
    if (!g_rsxr_native_pegset && (g_rsxr_clite || g_rsxr_publish_ports)) {
        MarkOff(RsxrFeature::Clite);
        MarkOff(RsxrFeature::Publish);
    }

    // A guitar built with 7 needs the native 8-slot tuner session (docs/ARCHITECTURE.md): the stock
    // session's per-string arrays have six slots and its loops run to info+0Bh. clite goes, and native_publish with it.
    if (!g_rsxr_native_tuner && g_rsxr_clite) {
        MarkOff(RsxrFeature::Clite);

        if (g_rsxr_publish_ports) {
            MarkOff(RsxrFeature::Publish);
        }
    }

    // native_publish needs all five native layouts (rsxrpub::PortsEnabled); chordloops needs native_strings.
    if (g_rsxr_publish_ports && !NeedsOn(RsxrFeature::Publish, g_rsxr_native_strings != 0)) {
        MarkOff(RsxrFeature::Publish);

        if (g_rsxr_clite) {  // ... and without the ports a guitar built with 7 strings has nothing to show it
            MarkOff(RsxrFeature::Clite);
        }
    }

    if (g_rsxr_native_chordloops && !NeedsOn(RsxrFeature::Chords, g_rsxr_native_strings != 0)) {
        MarkOff(RsxrFeature::Chords);
    }

    return true;
}

// Parameters are switches the tests vary; other switches are owned by their features. Every
// write condition comes from registration metadata, so site renames do not alter patch selection.
bool Rsxr_ShouldPatch(const RsxrHook& h, bool diagnostics, bool privateOn, bool nativePegs, bool nativeStrings) {
    if (g_featureOff[size_t(Rsxr_FeatureOf(h))]) {
        return false;
    }
    if ((h.gates & kRsxrGateTones) && !g_rsxr_tones) {
        return false;
    }
    if ((h.gates & kRsxrGateString7Line) && !g_rsxr_string7_on) {
        return false;
    }
    if ((h.gates & kRsxrGateMenuLoad) && !g_rsxr_menu_retry) {
        return false;
    }
    if ((h.gates & kRsxrGateTuningFilter) && !g_rsxr_tn_filter) {
        return false;
    }
    if ((h.gates & kRsxrGateTuner) && (!g_rsxr_native_tuner || !NeedsOn(RsxrFeature::Tuner, nativeStrings))) {
        return false;
    }
    if ((h.gates & kRsxrGatePublish) && !g_rsxr_publish_ports) {
        return false;
    }
    if ((h.gates & kRsxrGateClite) && !g_rsxr_clite) {
        return false;
    }
    if ((h.gates & kRsxrGateNoClite) && g_rsxr_clite) {
        return false;
    }
    if ((h.gates & kRsxrGateNoPublish) && g_rsxr_publish_ports) {
        return false;
    }
    if ((h.gates & kRsxrGateChordloops) &&
        (!g_rsxr_native_chordloops || !NeedsOn(RsxrFeature::Chords, nativeStrings))) {
        return false;
    }
    if ((h.gates & kRsxrGateColours) && !g_rsxr_native_colours) {
        return false;
    }
    if ((h.gates & kRsxrGateTestVariant) && !RsxrVariant_Any()) {
        return false;
    }
    if ((h.gates & kRsxrGateGlow) && !g_rsxr_glow_fix) {
        return false;
    }
    if ((h.gates & kRsxrGateDiagrams) && !g_rsxr_diagrams) {
        return false;
    }
    if ((h.gates & kRsxrGatePegs) && !nativePegs) {
        return false;
    }
    if ((h.gates & kRsxrGateStrings) && !nativeStrings) {
        return false;
    }
    if ((h.gates & kRsxrGateFretgrid) && !g_rsxr_native_fretgrid) {
        return false;
    }
    if ((h.gates & kRsxrGatePitch) && !g_rsxr_native_pitch) {
        return false;
    }
    if ((h.gates & kRsxrGateNextgrid) && !g_rsxr_native_nextgrid) {
        return false;
    }

    return !h.ref && (diagnostics || !h.diagOnly) && (privateOn || !h.privateOnly);
}
