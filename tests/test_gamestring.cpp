#include "model/gamestring.h"
#include "test.h"
#include <cstring>

TEST(game_string_reader_preserves_length_and_bounds) {
    uint32_t s[6] = {};
    char out[8];
    const uint32_t address = uint32_t(uintptr_t(s));

    std::memcpy(s, "ab\0cd", 5);
    s[4] = address + 5;
    s[5] = address + 0x10;
    size_t length = 0;

    CHECK(rsxr::ReadGameString(s, out, sizeof out, false, &length));
    CHECK_EQ(length, size_t(5));
    CHECK(std::memcmp(out, "ab\0cd\0", 6) == 0);
    CHECK(!rsxr::ReadGameString(s, out, 5));
    CHECK_EQ(out[0], 0);
    CHECK(rsxr::ReadGameString(s, out, 4, true, &length));
    CHECK_EQ(length, size_t(3));
    CHECK(std::memcmp(out, "ab\0\0", 4) == 0);
    CHECK(!rsxr::ReadGameString(s, nullptr, 0));
    CHECK(!rsxr::ReadGameString(nullptr, out, sizeof out));
    CHECK_EQ(out[0], 0);
    s[4] = address - 1;
    CHECK(!rsxr::ReadGameString(s, out, sizeof out));
}

TEST(game_string_clear_empties_inline_and_heap_strings) {
    uint32_t s[6] = {};
    char heap[16] = "1:001:00";
    char out[16];
    const uint32_t address = uint32_t(uintptr_t(s));

    std::memcpy(s, "1:00", 5);
    s[4] = address + 4;
    s[5] = address + 0x10;
    CHECK(rsxr::ClearGameString(s));
    CHECK_EQ(s[4], address);
    CHECK(rsxr::ReadGameString(s, out, sizeof out));
    CHECK_EQ(out[0], 0);

    s[0] = uint32_t(uintptr_t(heap));
    s[4] = s[0] + 8;
    s[5] = s[0] + 16;
    CHECK(rsxr::ClearGameString(s));
    CHECK_EQ(s[4], s[0]);
    CHECK_EQ(heap[0], 0);

    s[4] = s[0] - 1;
    CHECK(!rsxr::ClearGameString(s));
    CHECK(!rsxr::ClearGameString(nullptr));
}
