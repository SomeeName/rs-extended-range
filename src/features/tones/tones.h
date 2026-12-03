#pragma once
#include "platform/hooktable.h"

extern const RsxrHookTable kRsxrToneHooks;
extern uintptr_t g_rsxr_tones;

// Called at XI1 for every SNG load, stock or native. Each load gets a generation, also at reused addresses.
// accepted is false when the loader rejects the chart.
void RsxrTones_SongLoaded(uint32_t song, bool accepted);
