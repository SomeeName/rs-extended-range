// BD5 (features/string7/hooks_benddir.cpp): the chord sustain's bend direction vote counts the bent strings 6/7 with
// string 0's perStringMode (issue #593). The callback runs on a fake frame of the chord sustain builder 0x7A7770.
#include "features/nslot/nslot.h"
#include "model/instrument.h"
#include "platform/midhook.h"
#include "test.h"
#include <cstdint>
#include <cstring>
#include <vector>

extern "C" void __cdecl Rsxr_Mid_BD5(RsxrMid::Context& c);

namespace {
constexpr uint32_t kMode0Count = 0x1BC, kGuitar = 0x1C0, kFrets = 0x1C4;  // the builder's frame, below EBP
constexpr uint32_t kFrameSize = 0x200;
constexpr uint32_t kMaskBend = 0x1000;
constexpr uint8_t kUnused = 0xFF;
constexpr uint32_t kBass = 1, kTreble = 0;  // perStringMode values
constexpr uint32_t kStockMode1 = 2;         // EDI after the stock loop in these tests: two strings of mode 1
constexpr uint32_t kStockMode0 = 1;
constexpr int kString7 = rsxrns::kExtraSlot, kString8 = rsxrns::kExtraSlot + 1;

struct Chord {
    std::vector<uint8_t> tpl = std::vector<uint8_t>(rsxrns::kT8Size, 0);
    std::vector<uint8_t> notes = std::vector<uint8_t>(rsxrns::kC8Size, 0);
    uint8_t info[0x40] = {};
    uint8_t guitar[0x40] = {};
    uint8_t frame[kFrameSize] = {};

    Chord(uint8_t slots, uint32_t mode0) {
        std::memset(tpl.data() + rsxrns::kT8Frets, kUnused, rsxrns::kSlots);
        tpl[rsxrns::kT8Slots] = slots;
        std::memcpy(info + rsxr::kInfoStringMode, &mode0, 4);
        const uint32_t infoPtr = uint32_t(uintptr_t(info));

        std::memcpy(guitar + rsxr::kGuitarInfo, &infoPtr, 4);
        Put(kGuitar, uint32_t(uintptr_t(guitar)));
        Put(kFrets, uint32_t(uintptr_t(tpl.data() + rsxrns::kT8Frets)));
        Put(kMode0Count, kStockMode0);
    }

    void Put(uint32_t below, uint32_t v) { std::memcpy(frame + kFrameSize - below, &v, 4); }

    uint32_t Get(uint32_t below) const {
        uint32_t v = 0;

        std::memcpy(&v, frame + kFrameSize - below, 4);

        return v;
    }

    void Play(int s, uint8_t fret, bool bent) {
        tpl[rsxrns::kT8Frets + s] = fret;
        const uint32_t mask = bent ? kMaskBend : 0;

        std::memcpy(notes.data() + rsxrns::kC8Mask + 4 * s, &mask, 4);
    }

    // The counts after the hook: {mode 0, mode 1}.
    void Run(uint32_t& mode0, uint32_t& mode1) {
        RsxrMid::Context c{};

        c.ebp = uint32_t(uintptr_t(frame + kFrameSize));
        c.ecx = uint32_t(uintptr_t(notes.data()));
        c.edi = kStockMode1;
        Rsxr_Mid_BD5(c);
        mode0 = Get(kMode0Count);
        mode1 = c.edi;
    }
};
}  // namespace

TEST(bd5_six_string_chord_keeps_the_stock_counts) {
    Chord chord(6, kBass);

    chord.Play(kString7, 3, true);  // a stale slot past a six-slot template
    uint32_t m0 = 0, m1 = 0;

    chord.Run(m0, m1);
    CHECK_EQ(m0, kStockMode0);
    CHECK_EQ(m1, kStockMode1);
}

TEST(bd5_unbent_or_unused_extra_strings_add_nothing) {
    Chord chord(8, kBass);

    chord.Play(kString7, 3, false);
    chord.Play(kString8, kUnused, true);
    uint32_t m0 = 0, m1 = 0;

    chord.Run(m0, m1);
    CHECK_EQ(m0, kStockMode0);
    CHECK_EQ(m1, kStockMode1);
}

TEST(bd5_bent_7th_and_8th_strings_take_string_0s_mode) {
    Chord bass(8, kBass);

    bass.Play(kString7, 3, true);
    bass.Play(kString8, 3, true);
    uint32_t m0 = 0, m1 = 0;

    bass.Run(m0, m1);
    CHECK_EQ(m0, kStockMode0);
    CHECK_EQ(m1, kStockMode1 + 2);

    Chord treble(7, kTreble);

    treble.Play(kString7, 3, true);
    treble.Play(kString8, 3, true);  // past the seven-slot template
    treble.Run(m0, m1);
    CHECK_EQ(m0, kStockMode0 + 1);
    CHECK_EQ(m1, kStockMode1);
}
