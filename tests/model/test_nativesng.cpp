#include "bytes.h"
#include "model/extblock.h"
#include "model/nativesng.h"
#include "test.h"
#include <algorithm>
#include <cstring>
#include <iterator>

namespace {
using Bytes = std::vector<uint8_t>;
using rsxrnative::Status;

using rsxrtest::Append;
using rsxrtest::Get;
using rsxrtest::Put;

// Hand-specified low-to-high native order for each supported instrument. Never calls converter helpers.
const int kGuitarSlots[] = {7, 6, 0, 1, 2, 3, 4, 5};
const int kBassSlots[] = {4, 0, 1, 2, 3, 5};

struct Song {
    Bytes native, stock;
    std::vector<size_t> counts, bendCounts;
    int instrument, n;
    size_t templates = 0, techniques = 0, masks = 0, noteString = 0, tuning = 0, end = 0;

    int Slot(int i) const { return instrument ? kBassSlots[i + (n == 4 ? 1 : 0)] : kGuitarSlots[i + 8 - n]; }

    int Native(int slot) const {
        for (int i = 0; i < n; ++i) {
            if (Slot(i) == slot) {
                return i;
            }
        }

        return -1;
    }

    void Raw(size_t bytes, unsigned seed) {
        for (size_t i = 0; i < bytes; ++i) {
            const auto v = static_cast<uint8_t>((i + seed) % 251);

            native.push_back(v);
            stock.push_back(v);
        }
    }

    void Count(uint32_t count) {
        counts.push_back(native.size());
        Append(native, count);
        Append(stock, count);
    }

    void Fixed(uint32_t count, size_t stride, unsigned seed) {
        Count(count);
        Raw(count * stride, seed);
    }

    static void Template(Bytes& b, int row, int columns, const Song* song) {
        Append<uint32_t>(b, 0x12340000u + row);

        for (int field = 0; field < 3; ++field) {
            for (int col = 0; col < columns; ++col) {
                const int i = song ? song->Native(col) : col;

                if (field == 2) {
                    Append<int32_t>(b, i < 0 ? -1 : 100 + row * 20 + i);
                } else {
                    Append<int8_t>(b, static_cast<int8_t>(i < 0 ? -1 : field ? (row + i) % 5 : 1 + row + i));
                }
            }
        }

        for (int i = 0; i < 32; ++i) {
            b.push_back(static_cast<uint8_t>(i + row));
        }
    }

    void Technique(Bytes& b, int row, int columns, bool mapped) {
        for (int field = 0; field < 5; ++field) {
            for (int col = 0; col < columns; ++col) {
                const int i = mapped ? Native(col) : col;

                switch (field) {
                    case 0:
                        Append<uint32_t>(b, i < 0 ? 0 : 0x2000 + row * 0x100 + i);
                        break;
                    case 1:
                        for (int bend = 0; bend < 32; ++bend) {
                            Append<float>(b, i < 0 ? 0.0f : row * 10.0f + i + bend * 0.125f);
                            Append<float>(b, i < 0 ? 0.0f : 0.5f + bend);
                            Append<uint32_t>(b, i < 0 ? 0 : 0xA000 + bend);
                        }

                        if (!mapped) {
                            bendCounts.push_back(b.size());
                        }
                        Append<uint32_t>(b, i < 0 ? 0 : row ? 32 : 2);
                        break;
                    case 2:
                    case 3:
                        Append<int8_t>(b, static_cast<int8_t>(i < 0 ? -1 : field * 2 - 2 + row + i));
                        break;
                    case 4:
                        Append<int16_t>(b, static_cast<int16_t>(i < 0 ? 0 : 20 + row + i));
                        break;
                }
            }
        }
    }

    void Sections() {
        Count(2);

        for (int row = 0; row < 2; ++row) {
            Raw(52, 11 + row);
            masks = native.size();

            for (int i = 0; i < 36; ++i) {
                native.push_back(static_cast<uint8_t>((1 << (i % n)) | (1 << ((i + 1) % n))));
                stock.push_back(static_cast<uint8_t>((1 << Slot(i % n)) | (1 << Slot((i + 1) % n))));
            }
        }
    }

    void Levels() {
        Count(2);

        for (int level = 0; level < 2; ++level) {
            Raw(4, level);
            Fixed(2, 28, 17);
            Fixed(1, 12, 18);
            Fixed(1, 20, 19);
            Fixed(2, 20, 20);
            Count(n + 1);

            for (int i = 0; i <= n; ++i) {
                const size_t a = native.size(), b = stock.size();

                Raw(63, 21 + i);
                noteString = a + 16;
                native[a + 16] = static_cast<uint8_t>(i == n ? 255 : i);
                stock[b + 16] = static_cast<uint8_t>(i == n ? 255 : Slot(i));
                Fixed(i % 3, 12, 22);
            }

            Fixed(2, 4, 23);
            Fixed(3, 4, 24);
            Fixed(1, 4, 25);
        }
    }

    Song(int inst, int strings, bool vocals = true, size_t padding = 4096) : instrument(inst), n(strings) {
        native = {'S', 'N', 'X', 'R', 1, static_cast<uint8_t>(inst), static_cast<uint8_t>(n), 0};

        Fixed(2, 16, 1);
        Fixed(1, 44, 2);
        Count(2);
        templates = native.size();

        for (int row = 0; row < 2; ++row) {
            Template(native, row, n, nullptr);
            Template(stock, row, 6, this);
        }

        Count(2);
        techniques = native.size();

        for (int row = 0; row < 2; ++row) {
            Technique(native, row, n, false);
            Technique(stock, row, 6, true);
        }

        Fixed(vocals ? 1 : 0, 60, 3);

        if (vocals) {
            Fixed(2, 32, 4);
            Fixed(1, 144, 5);
            Fixed(2, 44, 6);
        }

        Fixed(2, 24, 7);
        Fixed(1, 16, 8);
        Count(2);
        Raw(4, 9);
        Fixed(3, 4, 10);
        Raw(4, 11);
        Fixed(1, 4, 12);
        Fixed(1, 260, 13);
        Fixed(2, 260, 14);
        Fixed(2, 8, 15);
        Fixed(1, 8, 16);
        Sections();
        Levels();
        Raw(79, 26);
        tuning = native.size();
        counts.push_back(tuning);
        Append<uint32_t>(native, n);
        Append<uint32_t>(stock, inst ? 6 : n);

        for (int i = 0; i < n; ++i) {
            Append<int16_t>(native, static_cast<int16_t>(-7 - i));
        }

        for (int slot = 0; slot < (inst ? 6 : n); ++slot) {
            const int i = Native(slot);

            Append<int16_t>(stock, static_cast<int16_t>(i < 0 ? 0 : -7 - i));
        }

        Raw(12, 27);
        end = native.size();
        native.resize(end + padding, 0);
    }
};

Status Convert(const Bytes& input, Bytes* output, char* why, size_t cap) {
    return rsxrnative::Convert(input.data(), input.size(), output, why, cap);
}

void CheckBlock(const Song& song, const Bytes& out) {
    const size_t tail = song.stock.size();
    const bool extended = song.n > (song.instrument ? 4 : 6);

    if (!extended) {
        CHECK(std::all_of(out.begin() + tail, out.end(), [](uint8_t b) { return b == 0; }));
        return;
    }

    rsxrext::Block block;
    char why[180];

    CHECK(rsxrext::Parse(out.data() + tail, out.size() - tail, 2, 2, song.instrument ? 6 : song.n, &block, why,
                         sizeof why) == rsxrext::Status::Ok);
    CHECK(block.instrument == song.instrument && block.stringCount == song.n && block.skipped == 1);
    CHECK(block.Columns() == (song.instrument ? 0 : song.n - 6));
    CHECK(block.hasTemplates == !song.instrument && block.hasChordNotes == !song.instrument);

    for (int row = 0; row < 2 && !song.instrument; ++row) {
        for (int slot = 6; slot < song.n; ++slot) {
            const int i = song.Native(slot), col = slot - 6;
            const size_t at = row * block.Columns() + col;

            CHECK(block.strings[col] == slot);
            CHECK(block.fret[at] == 1 + row + i && block.finger[at] == (row + i) % 5);
            const auto& tech = block.tech[at];

            CHECK(tech.mask == static_cast<uint32_t>(0x2000 + row * 0x100 + i));
            CHECK(tech.slideTo == 2 + row + i && tech.slideUnpitchTo == 4 + row + i);
            CHECK(tech.vibrato == 20 + row + i && tech.bends.size() == (row ? 32u : 2u));

            for (size_t bend = 0; bend < tech.bends.size(); ++bend) {
                CHECK(tech.bends[bend].time == row * 10.0f + i + bend * 0.125f);
                CHECK(tech.bends[bend].step == 0.5f + bend);
                CHECK(tech.bends[bend].reserved == 0xA000 + bend);
            }
        }
    }

    size_t at = tail + 16;
    const uint32_t sections = Get<uint32_t>(out, tail + 12);

    for (uint32_t s = 0; s < sections; ++s) {
        const uint32_t bytes = Get<uint32_t>(out, at + 8);

        if (s + 1 == sections) {
            CHECK(std::memcmp(out.data() + at, "PAD0", 4) == 0);
            CHECK(Get<uint16_t>(out, at + 6) == 0);
            CHECK(at + 12 + bytes == out.size());
            CHECK(std::all_of(out.begin() + at + 12, out.end(), [](uint8_t b) { return b == 0; }));
        }

        at += 12 + bytes;
    }
}

void CheckSong(int instrument, int n, bool vocals) {
    const Song song(instrument, n, vocals);
    Bytes out{9, 8, 7};
    char why[180] = "old reason";
    const auto status = Convert(song.native, &out, why, sizeof why);

    CHECK(status == Status::Ok);
    if (status != Status::Ok) {
        return;
    }

    CHECK(out.size() == song.native.size() && why[0] == 0);
    // Covers every template and technique column, unused stock columns, both levels, masks, tuning and stock bytes.
    CHECK(std::equal(song.stock.begin(), song.stock.end(), out.begin()));
    CheckBlock(song, out);
}
}  // namespace

TEST(nativesng_guitar_columns_and_tail) {
    CheckSong(0, 6, true);
    CheckSong(0, 7, true);
    CheckSong(0, 8, true);
}

TEST(nativesng_bass_columns_and_tail) {
    CheckSong(1, 4, true);
    CheckSong(1, 5, true);
    CheckSong(1, 6, true);
}

TEST(nativesng_without_vocals) {
    CheckSong(0, 8, false);
    CheckSong(1, 4, false);
}

TEST(nativesng_detection_and_bad_headers) {
    Song song(0, 7);

    CHECK(rsxrnative::IsNative(song.native.data(), song.native.size()));
    CHECK(!rsxrnative::IsNative(nullptr, 4));

    for (size_t size = 0; size < 4; ++size) {
        CHECK(!rsxrnative::IsNative(song.native.data(), size));
    }

    const size_t offsets[] = {4, 5, 6, 7};
    const uint8_t values[] = {2, 2, 17, 1};
    Bytes out{1, 2, 3};
    char why[180];

    for (size_t i = 0; i < std::size(offsets); ++i) {
        auto b = song.native;

        b[offsets[i]] = values[i];
        CHECK(Convert(b, &out, why, sizeof why) == Status::Bad);
        CHECK(std::strstr(why, "byte") != nullptr && why[0] != 0);
        CHECK(out == Bytes({1, 2, 3}));
    }

    song.native[0] = 0;
    CHECK(Convert(song.native, &out, why, sizeof why) == Status::NotNative);
}

TEST(nativesng_rejects_counts_and_nonzero_padding) {
    const Song song(0, 8);
    Bytes out;
    char why[180];

    for (size_t offset : song.counts) {
        auto b = song.native;

        Put<uint32_t>(b, offset, UINT32_MAX);
        CHECK(Convert(b, &out, why, sizeof why) == Status::Bad);
        CHECK(why[0] != 0);
    }

    for (size_t offset : song.bendCounts) {
        auto b = song.native;

        Put<uint32_t>(b, offset, 33);
        CHECK(Convert(b, &out, why, sizeof why) == Status::Bad);
    }

    auto b = song.native;

    b.back() = 1;
    CHECK(Convert(b, &out, why, sizeof why) == Status::Bad);
    Put<uint32_t>(b, song.tuning, 7);
    CHECK(Convert(b, &out, why, sizeof why) == Status::Bad);
}

// The offsets of the strings' fields are written out here: a template is mask, frets, fingers, notes and name, and a
// ChordNotes record has 392 bytes per string before the slides.
TEST(nativesng_rejects_values_out_of_range) {
    const Song song(0, 7);
    const size_t fret = song.templates + 4, finger = fret + 7;
    const size_t slide = song.techniques + 392 * 7, unpitched = slide + 7;

    const struct {
        size_t at;
        uint8_t value;
        bool ok;
        const char* field;
    } cases[] = {
        // Native string 0 is the added one. The other columns go to the stock record as they are.
        {fret, 24, true, ""},
        {fret, 25, false, "extra fret"},
        {fret, 0xFE, false, "extra fret"},
        {fret, 0xFF, true, ""},  // unplayed, its finger is set to -1 below
        {fret + 1, 25, true, ""},
        {finger, 4, true, ""},
        {finger, 5, false, "extra fret/finger"},
        {finger, 0xFE, false, "extra fret/finger"},
        {slide, 24, true, ""},
        {slide, 25, false, "extra slide"},
        {slide, 0xFE, false, "extra slide"},
        {slide + 1, 25, true, ""},
        {unpitched, 24, true, ""},
        {unpitched, 25, false, "extra slide"},
        {unpitched, 0xFE, false, "extra slide"},
        {song.masks, 0x7F, true, ""},
        {song.masks, 0x80, false, "section string mask"},
        {song.masks + 35, 0x80, false, "section string mask"},
        {song.noteString, 6, true, ""},
        {song.noteString, 7, false, "note string index"},
        {song.noteString, 0xFF, true, ""},
        {song.noteString, 0xFE, false, "note string index"},
    };

    for (const auto& c : cases) {
        auto b = song.native;
        Bytes out{1, 2, 3};
        char why[180];

        b[c.at] = c.value;
        if (c.at == fret && c.value == 0xFF) {
            b[finger] = 0xFF;
        }

        CHECK(Convert(b, &out, why, sizeof why) == (c.ok ? Status::Ok : Status::Bad));
        CHECK(std::strstr(why, c.field) != nullptr);
        CHECK_EQ(out == Bytes({1, 2, 3}), !c.ok);
    }

    auto b = song.native;  // a finger on an unplayed added string
    Bytes out;
    char why[180];

    b[fret] = 0xFF;
    b[finger] = 1;
    CHECK(Convert(b, &out, why, sizeof why) == Status::Bad);
}

TEST(nativesng_padding_missing_bytes_and_exact_fit) {
    // Bass-4: 2 templates expand by 24, 2 ChordNotes by 1584, tuning by 4, header removes 8.
    Song song(1, 4, false, 0);
    Bytes out{7};
    char why[180];

    CHECK(Convert(song.native, &out, why, sizeof why) == Status::TooSmall);
    CHECK(std::strstr(why, "1604") != nullptr);
    CHECK(out == Bytes({7}));
    song.native.resize(song.native.size() + 1603, 0);
    CHECK(Convert(song.native, &out, why, sizeof why) == Status::TooSmall);
    CHECK(std::strstr(why, "1 byte") != nullptr);
    song.native.push_back(0);
    CHECK(Convert(song.native, &out, why, sizeof why) == Status::Ok);
    CHECK(out == song.stock);
}

TEST(nativesng_every_truncation_is_safe) {
    for (int instrument = 0; instrument < 2; ++instrument) {
        for (int n = instrument ? 4 : 6; n <= (instrument ? 6 : 8); ++n) {
            const Song song(instrument, n);
            Bytes out;
            char why[180];

            for (size_t size = 0; size < song.native.size(); ++size) {
                const auto s = rsxrnative::Convert(song.native.data(), size, &out, why, sizeof why);

                CHECK(size >= song.end ? s != Status::NotNative && s != Status::Bad : s != Status::Ok);
                if (s == Status::Ok) {
                    CHECK(out.size() == size);
                }
            }
        }
    }
}
