// The mod's subharmonic table (subharm.h): the builder, its startup preparation and the per-song log line.
#include "features/nslot/subharm.h"
#include "features/nslot/nslot.h"
#include "platform/log.h"
#include "platform/safecopy.h"

extern "C" {
__declspec(dllexport) uintptr_t g_rsxr_subharm_base = 0;
__declspec(dllexport) uint32_t g_rsxr_subharm_outside = 0;
}

namespace rsxrsubharm {
bool Build(const Row* stock, Row* out) {
    for (int i = 0; i < kStockRows; ++i) {
        if (stock[i][0] != kStockFirst + i) {
            return false;
        }
    }

    for (int note = 0; note < kRows; ++note) {
        const int stockRow = note - kStockFirst;
        const bool inStock = stockRow >= 0 && stockRow < kStockRows;

        for (int col = 0; col < kColumns; ++col) {
            out[note][col] = inStock ? stock[stockRow][col] : (col == 0 ? note : 0);
        }
    }

    return true;
}
}  // namespace rsxrsubharm

namespace {
rsxrsubharm::Row g_table[rsxrsubharm::kRows] = {};
bool g_prepared = false;
}  // namespace

bool RsxrSubharm_Prepared() {
    return g_prepared;
}

void RsxrSubharm_Prepare() {
    using namespace rsxrsubharm;
    Row stock[kStockRows] = {};

    // Once only. The X_MTAB pattern lies inside SB4's overwritten bytes (sites.json), so a lookup made after SB4 is
    // written fails; a repeated call then must not replace what the first call found.
    if (g_prepared) {
        RsxrLog("subharmonic table: already prepared (%s)",
                g_rsxr_subharm_base ? "the mod's table is in use" : "the stock readers stay");
        return;
    }

    g_prepared = true;

    if (!g_rsxr_matcher_table) {
        RsxrLog("subharmonic table: the game's table was not found - the stock readers stay");
        return;
    }

    if (!Rsxr_SafeCopy(stock, reinterpret_cast<const void*>(g_rsxr_matcher_table), sizeof stock) ||
        !Build(stock, g_table)) {
        RsxrLog("subharmonic table: the game's table at %08X is not the expected one - the stock readers stay",
                static_cast<unsigned>(g_rsxr_matcher_table));
        return;
    }

    g_rsxr_subharm_base = reinterpret_cast<uintptr_t>(&g_table[0]);
    RsxrLog("subharmonic table: %d rows (MIDI %d-%d from the game, the rest the note alone)", kRows, kStockFirst,
            kStockFirst + kStockRows - 1);
}

void RsxrSubharm_LogSong() {
    const uint32_t outside = g_rsxr_subharm_outside;

    if (!outside) {
        return;
    }

    g_rsxr_subharm_outside = 0;
    RsxrLog("subharmonic table: %u reads of a row outside MIDI %d-%d since the last song start", outside,
            rsxrsubharm::kStockFirst, rsxrsubharm::kStockFirst + rsxrsubharm::kStockRows - 1);
}
