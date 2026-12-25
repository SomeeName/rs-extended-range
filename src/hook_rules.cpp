// The groups' failure state, the unit cascade and the write condition of each site.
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
#include "features/songload/songload.h"
#include "features/string7/string7.h"
#include "features/strings/strings.h"
#include "features/tones/tones.h"
#include "features/tuner/tuner.h"
#include "model/gates.h"
#include "model/status.h"

namespace {
bool g_featureOff[size_t(RsxrFeature::Count)] = {};
const char* g_handledBy[size_t(RsxrFeature::Count)] = {};

static_assert(size_t(RsxrFeature::Count) <= 32, "a prerequisite mask has one bit per feature group");

constexpr uint32_t Bit(RsxrFeature f) {
    return 1u << unsigned(f);
}

// The native layouts the tuner session copies its edits from, and the five layouts the publication ports need.
constexpr uint32_t kTunerNeeds = Bit(RsxrFeature::Strings) | Bit(RsxrFeature::Fretgrid) | Bit(RsxrFeature::Colours);
constexpr uint32_t kPublishNeeds = kTunerNeeds | Bit(RsxrFeature::Pitch) | Bit(RsxrFeature::Nextgrid);

// The runtime switches a group's failure clears. unitName names a native 7-string unit member, in the order the
// startup check reports them. needs holds the groups that must be on. The C-lite cascade is in Rsxr_DisableFeature.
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
    {RsxrFeature::ArrangementLabels, &g_rsxr_tn_labels, nullptr, nullptr, 0},
    {RsxrFeature::SongLoad, &g_rsxr_song_load_fix, &g_rsxr_song_load_delay, nullptr, 0},
};

bool SwitchesOn(const GroupSwitches& g) {
    return *g.a && (!g.b || *g.b);
}

// Whether every group that `f` needs is on. nativeStrings stands in for the native strings switch.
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
    if (!g_featureOff[size_t(f)]) {
        RsxrStatus_AddDisabledGroup(Rsxr_FeatureName(f));
    }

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

// The two switches the callers of Rsxr_ShouldPatch pass in.
struct Switches {
    bool pegs, strings;
};

// When a gate of model/gates.h lets a site be written. `name` is what the log says is off.
struct GateRule {
    uint32_t gate;
    const char* name;
    bool (*on)(const Switches&);
};

const GateRule kGateRules[] = {
    {kRsxrGateTestVariant, "[test] force_*", [](const Switches&) { return RsxrVariant_Any(); }},
    {kRsxrGatePegs, "the native PegSet", [](const Switches& s) { return s.pegs; }},
    {kRsxrGateStrings, "the native GuitarStrings", [](const Switches& s) { return s.strings; }},
    {kRsxrGateFretgrid, "the native FretGrid", [](const Switches&) { return g_rsxr_native_fretgrid != 0; }},
    {kRsxrGatePitch, "the native pitch storage", [](const Switches&) { return g_rsxr_native_pitch != 0; }},
    {kRsxrGateNextgrid, "the native next-note grid", [](const Switches&) { return g_rsxr_native_nextgrid != 0; }},
    {kRsxrGateColours, "the native colours", [](const Switches&) { return g_rsxr_native_colours != 0; }},
    {kRsxrGateTuner, "the native tuner session",
     [](const Switches& s) { return g_rsxr_native_tuner && NeedsOn(RsxrFeature::Tuner, s.strings); }},
    {kRsxrGateChordloops, "the native chord loops",
     [](const Switches& s) { return g_rsxr_native_chordloops && NeedsOn(RsxrFeature::Chords, s.strings); }},
    {kRsxrGatePublish, "the native publication ports", [](const Switches&) { return g_rsxr_publish_ports != 0; }},
    {kRsxrGateClite, "C-lite", [](const Switches&) { return g_rsxr_clite != 0; }},
    {kRsxrGateString7Line, "[neck] string7_line", [](const Switches&) { return g_rsxr_string7_on != 0; }},
    {kRsxrGateDiagrams, "[chords] diagrams7", [](const Switches&) { return g_rsxr_diagrams != 0; }},
    {kRsxrGateGlow, "RSMods' custom glow", [](const Switches&) { return g_rsxr_glow_fix != 0; }},
    {kRsxrGateTones, "the extra tone slots", [](const Switches&) { return g_rsxr_tones != 0; }},
    {kRsxrGateMenuLoad, "[fixes] menu_retry", [](const Switches&) { return g_rsxr_menu_retry != 0; }},
    {kRsxrGateSongLoad, "[fixes] song_load",
     [](const Switches&) { return g_rsxr_song_load_fix || g_rsxr_song_load_delay; }},
    {kRsxrGateTuningFilter, "the tuning filter", [](const Switches&) { return g_rsxr_tn_filter != 0; }},
    {kRsxrGateArrangementLabels, "the arrangement labels", [](const Switches&) { return g_rsxr_tn_labels != 0; }},
};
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

    for (auto& by : g_handledBy) {
        by = nullptr;
    }

    RsxrStatus_ClearDisabledGroups();
}

bool Rsxr_SetFeatureHandledBy(RsxrFeature f, const char* by) {
    if (!by || !Rsxr_DisableFeature(f)) {
        return false;
    }

    g_handledBy[size_t(f)] = by;
    RsxrStatus_RemoveDisabledGroup(Rsxr_FeatureName(f));

    return true;
}

const char* Rsxr_FeatureHandledBy(RsxrFeature f) {
    return size_t(f) < size_t(RsxrFeature::Count) ? g_handledBy[size_t(f)] : nullptr;
}

bool Rsxr_DisableFeature(RsxrFeature f) {
    if (f == RsxrFeature::Core || size_t(f) >= size_t(RsxrFeature::Count)) {
        return false;
    }

    MarkOff(f);

    // Native 7-string mode needs both C-lite and the native_publish ports. If one half fails, the other goes too.
    if (f == RsxrFeature::Clite && g_rsxr_publish_ports) {
        MarkOff(RsxrFeature::Publish);
    }

    if (f == RsxrFeature::Publish && g_rsxr_clite) {
        MarkOff(RsxrFeature::Clite);
    }

    // The native tuner session copies the GuitarStrings, FretGrid and colour edits, so its switch goes with them.
    if (!NeedsOn(RsxrFeature::Tuner, g_rsxr_native_strings != 0)) {
        g_rsxr_native_tuner = 0;
    }

    // A guitar built with 7 needs the native PegSet. GKC writes peg request 7/8, and the stock Rnd_PegSet_Load
    // 0x59C4D0 would loop over it on the six-slot layout. Any loss of Pegs takes clite and the ports with it.
    if (!g_rsxr_native_pegset && (g_rsxr_clite || g_rsxr_publish_ports)) {
        MarkOff(RsxrFeature::Clite);
        MarkOff(RsxrFeature::Publish);
    }

    // A guitar built with 7 needs the 8-slot tuner session, because the stock one loops to info+0x0B.
    if (!g_rsxr_native_tuner && g_rsxr_clite) {
        MarkOff(RsxrFeature::Clite);

        if (g_rsxr_publish_ports) {
            MarkOff(RsxrFeature::Publish);
        }
    }

    // native_publish needs all five native layouts (rsxrpub::PortsEnabled); chordloops needs native_strings.
    if (g_rsxr_publish_ports && !NeedsOn(RsxrFeature::Publish, g_rsxr_native_strings != 0)) {
        MarkOff(RsxrFeature::Publish);

        if (g_rsxr_clite) {  // without the ports nothing can show a 7-string guitar
            MarkOff(RsxrFeature::Clite);
        }
    }

    if (g_rsxr_native_chordloops && !NeedsOn(RsxrFeature::Chords, g_rsxr_native_strings != 0)) {
        MarkOff(RsxrFeature::Chords);
    }

    return true;
}

const char* Rsxr_OffReason(const RsxrHook& h, bool diagnostics, bool privateOn, bool nativePegs, bool nativeStrings) {
    if (h.privateOnly && !privateOn) {
        return "the private extras";
    }

    const Switches s{nativePegs, nativeStrings};

    for (const GateRule& rule : kGateRules) {
        if ((h.gates & rule.gate) && !rule.on(s)) {
            return rule.name;
        }
    }

    return h.diagOnly && !diagnostics ? "diagnostics" : nullptr;
}

bool Rsxr_ShouldPatch(const RsxrHook& h, bool diagnostics, bool privateOn, bool nativePegs, bool nativeStrings) {
    return !h.ref && !g_featureOff[size_t(Rsxr_FeatureOf(h))] &&
           !Rsxr_OffReason(h, diagnostics, privateOn, nativePegs, nativeStrings);
}
