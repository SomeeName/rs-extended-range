// Extended bass glue. Reads the song's mode from its extension block and binds it to the detector at song setup.
#include "features/bass/bass.h"
#include "features/colours/colours.h"
#include "features/nslot/nslot.h"
#include "features/string7/string7.h"
#include "model/instrument.h"
#include "model/slots.h"
#include "platform/log.h"
#include <windows.h>

extern "C" {
__declspec(dllexport) volatile uint32_t g_rsxr_bass_strings = 0;
__declspec(dllexport) rsxrbass::Players g_rsxr_bass_players = {};
}

namespace {
// The song-wide values after a player's setup. The low B uses string 6's grey through color slot 4, the slot of a
// guitar's B string, so with a guitar player in the song slot 4 keeps its own color. The note tails follow the same
// choice. The colors follow the chart, the pitch values only a bass detector.
void Publish() noexcept {
    const uint32_t strings = rsxrbass::MaxStrings(g_rsxr_bass_players);
    const uint32_t chart = rsxrbass::MaxChartStrings(g_rsxr_bass_players);

    InterlockedExchange(reinterpret_cast<volatile LONG*>(&g_rsxr_bass_strings), LONG(strings));
    const bool lowB = chart > rsxr::kStockBassStrings && !rsxrbass::AnyGuitar(g_rsxr_bass_players);

    rsxrcolour::SetBassLowB(lowB);
    RsxrString7_SetBassTails(lowB);  // the low B's note tails draw in front of the low E
}
}  // namespace

uint32_t RsxrBass_OnSong(const void* det, const void* tuning, int detInstrument) noexcept {
    // No game memory is read here: RsxrExt_Find looks the song pointer up in the extension block store.
    const void* song = reinterpret_cast<const uint8_t*>(tuning) - rsxrbass::kSongTuning;
    const auto block = RsxrExt_Find(song);
    const uint32_t strings =
        block ? rsxrbass::SongStrings(true, block->instrument, block->stringCount, detInstrument) : 0;
    const uint32_t chart = block ? rsxrbass::ChartStrings(true, block->instrument, block->stringCount) : 0;

    rsxrbass::SetupPlayer(g_rsxr_bass_players, det, detInstrument, strings, GetTickCount(), chart);
    Publish();

    if (chart && !strings) {
        try {
            RsxrLog("bass: song %p on detector %p: %u-string extended bass chart on a guitar detector (Emulated Bass): "
                    "bass colours, stock pitch",
                    song, det, chart);
        } catch (...) {
            // Diagnostic allocation failures must not interrupt song setup.
        }
    } else if (strings || rsxr::IsBassKind(detInstrument)) {
        try {
            RsxrLog("bass: song %p on detector %p: %s", song, det,
                    strings == 6   ? "6-string extended bass (low B, high C)"
                    : strings == 5 ? "5-string extended bass (low B)"
                                   : "stock 4-string bass");
        } catch (...) {
            // Diagnostic allocation failures must not interrupt song setup.
        }
    }

    return strings;
}

uint32_t RsxrBass_DetectorStrings(const void* det) noexcept {
    return rsxrbass::StringsOf(g_rsxr_bass_players, det);
}
