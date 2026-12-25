// The extended-column checks of the anchor post-processing.
#include "features/nslot/nslot.h"
#include "test.h"

using namespace rsxrns;

namespace {
constexpr int kSeventh = 6, kEighth = 7;
constexpr int kCapoNone = 0;         // [ebp-E2h] in the anchor pass, which turns 0xFF into 0
constexpr int kSongCapoNone = 0xFF;  // the song's capo byte, which the fret-number pass gets

// An eight-string block with one template for strings 6 and 7 and one ChordNotes record.
rsxrext::Block EightString(int8_t fret6, int8_t fret7) {
    rsxrext::Block b;

    b.stringCount = 8;
    b.strings = {kSeventh, kEighth};
    b.hasTemplates = true;
    b.fret = {fret6, fret7};
    b.finger = {-1, -1};
    b.hasChordNotes = true;
    b.tech.resize(2);

    return b;
}
}  // namespace

TEST(anchor_unpitched_slide_on_an_extended_string) {
    auto b = EightString(5, -1);

    CHECK(!AnchorUnpitchedSlide(b, 0, 0));

    b.tech[0].slideUnpitchTo = 7;
    CHECK(AnchorUnpitchedSlide(b, 0, 0));

    b.tech[0].slideTo = 7;  // a pitched slide too, which the stock test skips
    CHECK(!AnchorUnpitchedSlide(b, 0, 0));
}

TEST(anchor_unpitched_slide_needs_a_played_string_and_a_chordnotes_record) {
    auto b = EightString(-1, 3);

    b.tech[0].slideUnpitchTo = 7;  // string 6 is not played
    CHECK(!AnchorUnpitchedSlide(b, 0, 0));

    b.tech[1].slideUnpitchTo = 1;  // string 7 is played
    CHECK(AnchorUnpitchedSlide(b, 0, 0));
    CHECK(!AnchorUnpitchedSlide(b, 0, -1));  // no ChordNotes record
    CHECK(!AnchorUnpitchedSlide(b, 0, 1));   // past the block's records
    CHECK(!AnchorUnpitchedSlide(b, 1, 0));   // past the block's templates

    b.hasChordNotes = false;
    CHECK(!AnchorUnpitchedSlide(b, 0, 0));
}

TEST(anchor_fretted_ignores_open_unused_and_capo_strings) {
    CHECK(!AnchorFretted(EightString(-1, -1), 0, kCapoNone));
    CHECK(!AnchorFretted(EightString(0, -1), 0, kCapoNone));
    CHECK(AnchorFretted(EightString(0, 2), 0, kCapoNone));
    CHECK(AnchorFretted(EightString(3, -1), 0, kCapoNone));
    CHECK(!AnchorFretted(EightString(3, 3), 0, 3));
    CHECK(AnchorFretted(EightString(3, 0), 0, 3));  // open below a capo is a fret other than the capo
    CHECK(!AnchorFretted(EightString(3, 3), 1, kCapoNone));
}

TEST(anchor_checks_see_nothing_without_extended_columns) {
    rsxrext::Block b;

    CHECK(!AnchorFretted(b, 0, kCapoNone));
    CHECK(!AnchorUnpitchedSlide(b, 0, 0));
}

// The fret-number pass of SNG_Song_PostProcessNotes.
TEST(fret_label_extended_highest_fret_and_match) {
    const auto none = FretLabelExtended(EightString(-1, -1), 0, kSongCapoNone, 5);

    CHECK(none.maxFret == -1);
    CHECK(!none.usesFret);

    const auto seventh = FretLabelExtended(EightString(5, -1), 0, kSongCapoNone, 5);

    CHECK(seventh.maxFret == 5);
    CHECK(seventh.usesFret);

    const auto eighth = FretLabelExtended(EightString(0, 7), 0, kSongCapoNone, 0);

    CHECK(eighth.maxFret == 7);
    CHECK(eighth.usesFret);  // the open string 6 uses fret 0
    CHECK(!FretLabelExtended(EightString(0, 7), 0, kSongCapoNone, 5).usesFret);
}

TEST(fret_label_extended_follows_the_capo_rule) {
    // A fret equal to the capo counts as 0, like the capo rule 0x55B4A2 does for the stock frets.
    const auto atCapo = FretLabelExtended(EightString(3, -1), 0, 3, 3);

    CHECK(atCapo.maxFret == 0);
    CHECK(!atCapo.usesFret);
    CHECK(FretLabelExtended(EightString(3, -1), 0, 3, 0).usesFret);

    const auto above = FretLabelExtended(EightString(3, 5), 0, 3, 5);

    CHECK(above.maxFret == 5);
    CHECK(above.usesFret);
}

TEST(fret_label_extended_sees_nothing_past_the_templates) {
    const auto past = FretLabelExtended(EightString(5, 5), 1, kSongCapoNone, 5);

    CHECK(past.maxFret == -1);
    CHECK(!past.usesFret);
    CHECK(FretLabelExtended(rsxrext::Block{}, 0, kSongCapoNone, 0).maxFret == -1);
}
