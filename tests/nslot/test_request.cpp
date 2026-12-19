// rsxrreq: the capacity-sized target and pair arrays of the detection request (RQT1, RQT2, RQP) and the Lua binding
// (LUT), and the frame offsets RQF and LUF reserve.
#include "features/nslot/request.h"
#include "test.h"
#include <cstring>

using namespace rsxrreq;

namespace {
struct T8 {
    uint8_t bytes[rsxrns::kT8Size];

    T8() { std::memset(bytes, 0xCD, sizeof bytes); }

    void Midi(uint32_t string, int32_t value) { std::memcpy(bytes + rsxrns::kT8Midi + 4 * string, &value, 4); }
};
}  // namespace

TEST(request_frame_offsets_follow_the_capacity) {
    CHECK(kReqTargets == 0x38 + 12 * kSlots);
    CHECK(kReqPairs == 0x38 + 8 * kSlots);
    CHECK(kLuaTargets == 0x24 + 4 * kSlots);
    CHECK(kReqTargets % 4 == 0 && kLuaTargets % 4 == 0);
}

TEST(request_bass_octave_needs_path_2_and_the_flag) {
    CHECK(BassOctave(2, 1));
    CHECK(BassOctave(2, 0x80));
    CHECK(!BassOctave(2, 0));
    CHECK(!BassOctave(1, 1));
    CHECK(!BassOctave(3, 1));
}

TEST(request_targets_copy_every_string_and_keep_minus_one) {
    T8 t;
    int32_t out[kSlots + 1];

    for (uint32_t i = 0; i < kSlots; ++i) {
        t.Midi(i, i % 3 == 1 ? kNone : int32_t(40 + i));
    }

    out[kSlots] = 0x5A5A;
    RequestTargets(t.bytes, false, out);

    for (uint32_t i = 0; i < kSlots; ++i) {
        CHECK(out[i] == (i % 3 == 1 ? kNone : int32_t(40 + i)));
    }

    CHECK(out[kSlots] == 0x5A5A);  // nothing past the capacity

    RequestTargets(t.bytes, true, out);

    for (uint32_t i = 0; i < kSlots; ++i) {
        CHECK(out[i] == (i % 3 == 1 ? kNone : int32_t(52 + i)));
    }
}

TEST(request_pairs_hold_string_and_fret_or_minus_one) {
    T8 t;
    int32_t out[2 * kSlots + 1];
    const uint8_t frets[] = {0, 0xFF, 25, 26, 5, 0x80, 12, 3, 7, 0xFF};

    for (uint32_t i = 0; i < kSlots; ++i) {
        t.bytes[rsxrns::kT8Frets + i] = frets[i % sizeof frets];
    }

    out[2 * kSlots] = 0x5A5A;
    RequestPairs(t.bytes, out);

    for (uint32_t i = 0; i < kSlots; ++i) {
        const uint8_t fret = frets[i % sizeof frets];
        const bool played = fret < 0x1A;

        CHECK(out[2 * i] == (played ? int32_t(i) : kNone));
        CHECK(out[2 * i + 1] == (played ? int32_t(fret) : kNone));
    }

    CHECK(out[2 * kSlots] == 0x5A5A);
}

TEST(request_lua_targets_extend_the_six_with_minus_one) {
    const int32_t six[6] = {40, 45, -1, 55, 0, 64};
    int32_t out[kSlots + 1];

    out[kSlots] = 0x5A5A;
    LuaTargets(six, out);

    for (uint32_t i = 0; i < kSlots; ++i) {
        CHECK(out[i] == (i < 6 ? six[i] : kNone));
    }

    CHECK(out[kSlots] == 0x5A5A);
}
