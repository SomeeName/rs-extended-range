// rsxrsubharm::Build (the mod's 128-row subharmonic table, issue #640).
#include "features/nslot/nslot.h"
#include "features/nslot/subharm.h"
#include "test.h"

using rsxrsubharm::Build;
using rsxrsubharm::kColumns;
using rsxrsubharm::kRows;
using rsxrsubharm::kStockFirst;
using rsxrsubharm::kStockRows;
using rsxrsubharm::Row;

namespace {
constexpr int kStockLast = kStockFirst + kStockRows - 1;
constexpr int32_t kUnset = -7;  // what the output holds before a build

// A game table of the expected shape: row m = {m, m - 19, m - 27, 0, 0, 0} (made up; only the shape matters).
void FillStock(Row* stock) {
    for (int i = 0; i < kStockRows; ++i) {
        const int note = kStockFirst + i;
        const int32_t row[kColumns] = {note, note - 19, note - 27, 0, 0, 0};

        for (int col = 0; col < kColumns; ++col) {
            stock[i][col] = row[col];
        }
    }
}

void FillUnset(Row* out) {
    for (int note = 0; note < kRows; ++note) {
        for (int col = 0; col < kColumns; ++col) {
            out[note][col] = kUnset;
        }
    }
}

bool IsNoteAlone(const Row& row, int note) {
    bool alone = row[0] == note;

    for (int col = 1; col < kColumns; ++col) {
        alone = alone && row[col] == 0;
    }

    return alone;
}
}  // namespace

TEST(subharm_copies_the_game_rows) {
    Row stock[kStockRows] = {};
    Row out[kRows] = {};

    FillStock(stock);
    CHECK(Build(stock, out));

    for (int note = kStockFirst; note <= kStockLast; ++note) {
        for (int col = 0; col < kColumns; ++col) {
            CHECK_EQ(out[note][col], stock[note - kStockFirst][col]);
        }
    }
}

TEST(subharm_rows_outside_the_game_range_are_the_note_alone) {
    Row stock[kStockRows] = {};
    Row out[kRows] = {};

    FillStock(stock);
    CHECK(Build(stock, out));

    for (int note = 0; note < kStockFirst; ++note) {
        CHECK(IsNoteAlone(out[note], note));
    }

    for (int note = kStockLast + 1; note < kRows; ++note) {
        CHECK(IsNoteAlone(out[note], note));
    }
}

TEST(subharm_the_low_notes_of_issue_640_get_rows_of_their_own) {
    Row stock[kStockRows] = {};
    Row out[kRows] = {};

    FillStock(stock);
    CHECK(Build(stock, out));
    CHECK(IsNoteAlone(out[19], 19));  // G0
    CHECK(IsNoteAlone(out[20], 20));
    CHECK(IsNoteAlone(out[21], 21));  // A0
    CHECK_EQ(out[100][0], 100);       // the detector's top note
}

TEST(subharm_rejects_a_table_that_is_not_the_games) {
    Row stock[kStockRows] = {};
    Row out[kRows] = {};

    FillStock(stock);
    FillUnset(out);
    stock[kStockRows - 1][0] = 0;  // the last row does not start with its note
    CHECK(!Build(stock, out));

    for (int note = 0; note < kRows; ++note) {
        CHECK_EQ(out[note][0], kUnset);
    }
}

// X_MTAB lies inside SB4's overwritten bytes: Prepare must run once, before the sites are written, and a later call
// (a lookup that no longer finds X_MTAB) must not undo it.
TEST(subharm_prepare_runs_once_and_a_later_call_keeps_the_table) {
    static Row stock[kStockRows];
    const uintptr_t savedTable = g_rsxr_matcher_table;

    FillStock(stock);
    CHECK(!RsxrSubharm_Prepared());
    CHECK_EQ(g_rsxr_subharm_base, uintptr_t(0));

    g_rsxr_matcher_table = reinterpret_cast<uintptr_t>(&stock[0]);
    RsxrSubharm_Prepare();
    CHECK(RsxrSubharm_Prepared());
    CHECK(g_rsxr_subharm_base != 0);

    const uintptr_t base = g_rsxr_subharm_base;

    g_rsxr_matcher_table = 0;  // X_MTAB not found a second time
    RsxrSubharm_Prepare();
    CHECK(RsxrSubharm_Prepared());
    CHECK_EQ(g_rsxr_subharm_base, base);

    g_rsxr_matcher_table = savedTable;
}
