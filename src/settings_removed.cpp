// The keys removed in 1.0 and their startup read.
#include "settings_removed.h"
#include "platform/config.h"
#include "platform/log.h"
#include "platform/settings.h"
#include <iterator>
#include <string>

namespace {
int g_removed = 0;

void ReadRemoved(const wchar_t* iniPath) {
    g_removed = RsxrRemoved_ReadIni(iniPath);
}
}  // namespace

const RsxrSetTable kRsxrRemovedSettings = {nullptr, 0, ReadRemoved};

const RsxrRemovedKey kRsxrRemovedKeys[] = {
    {L"debug", L"string6_as_string0"},
    {L"neck", L"native_colours"},
    {L"neck", L"native_tuner"},
    {L"tuner", L"seven_slot"},
    {L"debug", L"tuner_trace"},
    {L"neck", L"native_pegset"},
    {L"neck", L"peg7_k"},
    {L"neck", L"peg7_offset"},
    {L"neck", L"native_strings"},
    {L"neck", L"string7_draw_fix"},
    {L"debug", L"string7_gpu_diag"},
    {L"neck", L"native_nextgrid"},
    {L"neck", L"native_fretgrid"},
    {L"neck", L"native_pitch"},
    {L"neck", L"native_publish"},
    {L"neck", L"clite"},
    {L"neck", L"eight"},
    {L"neck", L"string7_v"},
    {L"neck", L"fret_extend"},
    {L"neck", L"fret_halflen"},
    {L"neck", L"headstock_peg"},
    {L"color", L"ramp_swap"},
    {L"color", L"allow_inexact"},
    {L"chords", L"frame_scale"},
    {L"chords", L"frame_axis"},
    {L"chords", L"native_chordloops"},
    {L"debug", L"head_stretch"},
    {L"debug", L"head_stretch_mode"},
    {L"debug", L"song_end_log"},
    {L"debug", L"head_cull"},
};
const int kRsxrRemovedKeyCount = int(std::size(kRsxrRemovedKeys));

int RsxrRemoved_ReadIni(const wchar_t* iniPath) {
    int n = 0;
    if (!iniPath) {
        return n;
    }

    for (int i = 0; i < kRsxrRemovedKeyCount; ++i) {
        std::wstring value;
        if (!RsxrConfig_ReadPresent(kRsxrRemovedKeys[i].section, kRsxrRemovedKeys[i].key, iniPath, &value)) {
            continue;
        }

        ++n;
        RsxrLog("config: [%ls] %ls ignored, removed in 1.0", kRsxrRemovedKeys[i].section, kRsxrRemovedKeys[i].key);
    }

    return n;
}

int RsxrRemoved_Count() {
    return g_removed;
}
