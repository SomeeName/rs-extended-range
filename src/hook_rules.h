#pragma once
#include "model/groups.h"

// The hook groups' state. The app layer defines it because it reads every feature's table and switches.

const RsxrHook* Rsxr_FindHook(const char* id);
RsxrFeature Rsxr_FeatureOf(const RsxrHook& h);
// Marks the group failed. Rsxr_ShouldPatch is then false for its sites, and its runtime switches and those of
// dependent groups are cleared. Returns false and changes nothing for Core. Idempotent.
bool Rsxr_DisableFeature(RsxrFeature f);
bool Rsxr_FeatureDisabled(RsxrFeature f);
// Another mod does the group's job, for example RSMods' Fast Load. The group is disabled like a failed one but
// gets no startup notice. `by` is a static name of the other mod. False for Core.
bool Rsxr_SetFeatureHandledBy(RsxrFeature f, const char* by);
const char* Rsxr_FeatureHandledBy(RsxrFeature f);
const char* Rsxr_FirstMissingUnitMember();
void Rsxr_ResetFeatureFailures();  // tests
// Whether Rsxr_Startup writes the hook's site. Every site is resolved either way, ref sites are never written.
bool Rsxr_ShouldPatch(const RsxrHook& h, bool diagnostics, bool privateOn = false, bool nativePegs = false,
                      bool nativeStrings = false);
// What the log says is off when a switch keeps the site unwritten, nullptr when no switch does. Reads no failure state.
const char* Rsxr_OffReason(const RsxrHook& h, bool diagnostics, bool privateOn, bool nativePegs, bool nativeStrings);
struct RsxrGroupPolicy;
extern const RsxrGroupPolicy kRsxrGroups;
struct RsxrPlainHost;
extern const RsxrPlainHost kRsxrPlainHost;
