// The hook table list, the group lookup over it, the groups as isolate's policy, and the song-setup table.
#include "features/arrangements/arrangements.h"
#include "features/chords/chords.h"
#include "features/clite/clite.h"
#include "features/colours/colours.h"
#include "features/diagrams/diagrams.h"
#include "features/extras/extras.h"
#include "features/fretgrid/fretgrid.h"
#include "features/frets/frets.h"
#include "features/headstock/headstock.h"
#include "features/menuload/menuload.h"
#include "features/native/native.h"
#include "features/nextgrid/nextgrid.h"
#include "features/nslot/nslot.h"
#include "features/pitch/pitch.h"
#include "features/psarc/psarc.h"
#include "features/publish/publish.h"
#include "features/scene/scene.h"
#include "features/songload/songload.h"
#include "features/string7/string7.h"
#include "features/strings/strings.h"
#include "features/tones/tones.h"
#include "features/tuner/tuner.h"
#include "hook_rules.h"
#include "platform/isolate.h"
#include "platform/safecopy.h"
#include <cstring>
#include <iterator>

namespace {
// clang-format off: the RSXR_PRIVATE_* macros expand to table entries (src/features/extras/extras.h)
const RsxrHookTable* const kTables[] = {
    &kRsxrColourRefHooks,
    RSXR_PRIVATE_DIAG_HOOKS
    &kRsxrCliteHooks,
    &kRsxrPsarcHooks,
    &kRsxrTunerHooks,
    &kRsxrTunerCoreHooks,
    &kRsxrTunerFilterHooks,
    &kRsxrTunerLabelHooks,
    &kRsxrColourHooks,
    &kRsxrGlowHooks,
    &kRsxrChordHooks,
    &kRsxrDiagramHooks,
    &kRsxrHeadstockHooks,
    &kRsxrHeadstockCoreHooks,
    &kRsxrPublishHooks,
    &kRsxrFretgridHooks,
    &kRsxrNextgridHooks,
    &kRsxrFretHooks,
    &kRsxrStringsHooks,
    &kRsxrSceneHooks,
    &kRsxrString7Hooks,
    &kRsxrPitchHooks,
    &kRsxrPitchCoreHooks,
    &kRsxrNslotHooks,
    &kRsxrChordFrameHooks,
    RSXR_PRIVATE_TEST_HOOKS
    &kRsxrArrangementHooks,
    &kRsxrNslotEightHooks,
    &kRsxrMenuLoadHooks,
    &kRsxrSongLoadHooks,
    &kRsxrNativeHooks,
    &kRsxrToneHooks,
    RSXR_PRIVATE_HOOKS  // the private extras
};
// clang-format on
constexpr size_t kTableCount = std::size(kTables);

template <void (*F)()>
void NoArgs(void*, void*, const RsxrInt16Vec*) {
    F();
}

void AllocSongStart(void*, void*, const RsxrInt16Vec*) {
    RsxrAlloc_Snapshot("song start");  // leak audit ([debug] alloc_stats)
}

// The per-song work of the features, in the order song setup runs it.
// clang-format off: one row per line
const RsxrSongHook kSongHooks[] = {
    {RsxrSongStep::Tuning, &NoArgs<&RsxrChord_OnSong>},  // chord statistics, frame marks
    {RsxrSongStep::Reset, &NoArgs<&RsxrDiag_Reset>},
    {RsxrSongStep::Reset, &NoArgs<&RsxrNeck_ResetLog>},
    {RsxrSongStep::Reset, &NoArgs<&RsxrString7_ResetLog>},
    {RsxrSongStep::Reset, &NoArgs<&RsxrFrets_ResetLog>},
    {RsxrSongStep::Reset, &NoArgs<&RsxrPitch_ResetBends>},
    {RsxrSongStep::Reset, &NoArgs<&RsxrHead_ResetLog>},
    {RsxrSongStep::Reset, &NoArgs<&RsxrSubharm_LogSong>},  // reads outside the game's subharmonic rows
    {RsxrSongStep::Detector, &RsxrSong_WidenDetector},  // C-lite detector width
    {RsxrSongStep::Done, &NoArgs<&RsxrRamp_LogStats>},
    {RsxrSongStep::Done, &AllocSongStart},
};
// clang-format on

// The per-guitar work. The edited headstock model comes before the peg, which reads the peg locators it moved.
void (*const kGuitarFrame[])(const RsxrGuitarFrame&) = {
    [](const RsxrGuitarFrame& f) { RsxrFrets_Frame(f.guitar, f.extended); },      // F2: the fret bars
    [](const RsxrGuitarFrame& f) { RsxrAsset_HeadFrame(f.guitar, f.extended); },  // the edited headstock model
    [](const RsxrGuitarFrame& f) { RsxrHead_Width(f.guitar, f.extended); },       // [neck] spacing_*
    [](const RsxrGuitarFrame& f) { RsxrHead_Frame(f.guitar, f.want); },           // the added tuning peg
    [](const RsxrGuitarFrame& f) { RsxrGs_Frame(f.guitar, f.gs); },               // the added string objects
};

void (*const kGuitarGone[])(const uint8_t*) = {
    &RsxrAsset_ForgetGuitar,
    &RsxrFrets_Forget,
    [](const uint8_t* guitar) { RsxrPublish_GridForget(guitar); },
};

// The song's strings end first, before anything else can use its address again.
void SongFreed(void* song) {
    RsxrPitch_SongFreed(song);
    RsxrDiagram_Drop(song);
}

void (*const kStringsFreed[])(const uint8_t*) = {
    &RsxrAsset_ForgetStrings,
    // Only here, inside the guitar's destructor: a replaced guitar that something still holds keeps its larger grid.
    [](const uint8_t* gs) {
        const uint8_t* guitar = nullptr;

        Rsxr_SafeCopyZero(&guitar, gs, sizeof guitar);
        rsxrfg::ForgetGuitar(guitar);
    },
};

RsxrGroup OfSite(const char* id) {
    const RsxrHook* h = Rsxr_FindHook(id);

    return Rsxr_Group(h ? Rsxr_FeatureOf(*h) : RsxrFeature::Core);
}

bool IsUnit(RsxrGroup g) {
    return Rsxr_IsSevenUnit(RsxrFeature(g));
}

bool Disable(RsxrGroup g) {
    return Rsxr_DisableFeature(RsxrFeature(g));
}

bool Disabled(RsxrGroup g) {
    return Rsxr_FeatureDisabled(RsxrFeature(g));
}

const char* Name(RsxrGroup g) {
    return Rsxr_FeatureName(RsxrFeature(g));
}
}  // namespace

const RsxrHook* Rsxr_FindHook(const char* id) {
    return Rsxr_FindHookIn(kTables, kTableCount, id);
}

RsxrFeature Rsxr_FeatureOf(const RsxrHook& h) {
    if (h.ref && !h.gates) {
        return RsxrFeature::Core;  // data references are shared with the core; a gated one serves only its feature
    }

    const RsxrHookTable* t = Rsxr_TableOf(kTables, kTableCount, h);

    return t ? RsxrFeature(t->group) : RsxrFeature::Core;  // a feature's own table names its group
}

const RsxrGroupPolicy kRsxrGroups = {size_t(RsxrFeature::Count), &OfSite, &IsUnit, &Disable, &Disabled, &Name};
const RsxrPlainHost kRsxrPlainHost = {&Rsxr_FindHook, &kRsxrGroups,
                                      [](const char* by) { Rsxr_SetFeatureHandledBy(RsxrFeature::Psarc, by); }};
const RsxrSongHooks kRsxrSongHooks = {kSongHooks, std::size(kSongHooks)};
void(__cdecl* const kRsxrGsFreed)(void* gs) = &Rsxr_GuitarStringsFreed;
void (*const kRsxrNsSongFreed)(void* song) = &SongFreed;
const RsxrGuitarHooks kRsxrGuitarHooks = {kGuitarFrame,           std::size(kGuitarFrame), kGuitarGone,
                                          std::size(kGuitarGone), kStringsFreed,           std::size(kStringsFreed)};
