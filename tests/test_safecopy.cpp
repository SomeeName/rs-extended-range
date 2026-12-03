#include "platform/safecopy.h"
#include "test.h"
#include <windows.h>
#include <cstdint>
#include <cstring>

TEST(safe_read_reads_at_offset) {
    const uint8_t bytes[] = {0x11, 0x78, 0x56, 0x34, 0x12};

    CHECK_EQ(Rsxr_SafeRead<uint32_t>(bytes, 1), uint32_t(0x12345678));
    CHECK_EQ(Rsxr_SafeRead<uint8_t>(bytes, 0), uint8_t(0x11));
    CHECK_EQ(Rsxr_SafeRead<uint8_t>(nullptr, size_t(uintptr_t(bytes))), uint8_t(0));
}

TEST_NO_ASAN(safe_read_is_zero_on_a_fault) {
    void* page = rsxrtest::Must(VirtualAlloc(nullptr, 4096, MEM_COMMIT | MEM_RESERVE, PAGE_NOACCESS), "VirtualAlloc");

    CHECK_EQ(Rsxr_SafeRead<uint32_t>(page, 8), uint32_t(0));
    CHECK_EQ(Rsxr_SafeRead<uint32_t>(nullptr, 0), uint32_t(0));
    VirtualFree(page, 0, MEM_RELEASE);
}

TEST(try_read_reports_success) {
    const uint8_t bytes[] = {0x11, 0x78, 0x56, 0x34, 0x12};
    uint32_t v = 0;

    CHECK(Rsxr_TryRead(bytes, 1, &v));
    CHECK_EQ(v, uint32_t(0x12345678));
    CHECK(Rsxr_TryRead(uintptr_t(bytes) + 1, &v));
    CHECK_EQ(v, uint32_t(0x12345678));
    CHECK(!Rsxr_TryRead(nullptr, size_t(uintptr_t(bytes)), &v));
    CHECK(!Rsxr_TryRead(uintptr_t(0), &v));
}

TEST_NO_ASAN(try_read_is_false_on_a_fault) {
    void* page = rsxrtest::Must(VirtualAlloc(nullptr, 4096, MEM_COMMIT | MEM_RESERVE, PAGE_NOACCESS), "VirtualAlloc");
    uint32_t v = 0;

    CHECK(!Rsxr_TryRead(page, 8, &v));
    CHECK(!Rsxr_TryRead(uintptr_t(page), &v));
    VirtualFree(page, 0, MEM_RELEASE);
}

TEST(safe_copy_string_copies_a_short_string) {
    char out[8] = "zzzzzzz";

    CHECK_EQ(Rsxr_SafeCopyString(out, sizeof out, "abc"), size_t(3));
    CHECK_EQ(std::strcmp(out, "abc"), 0);
}

TEST(safe_copy_string_cuts_a_long_string) {
    char out[4] = "zzz";

    CHECK_EQ(Rsxr_SafeCopyString(out, sizeof out, "abcdefgh"), size_t(3));
    CHECK_EQ(std::strcmp(out, "abc"), 0);
}

TEST(safe_copy_string_writes_nothing_for_no_room) {
    char out[2] = "z";

    CHECK_EQ(Rsxr_SafeCopyString(out, 0, "abc"), size_t(0));
    CHECK_EQ(out[0], 'z');
}

TEST_NO_ASAN(safe_copy_string_is_empty_for_an_unreadable_pointer) {
    void* page = rsxrtest::Must(VirtualAlloc(nullptr, 4096, MEM_COMMIT | MEM_RESERVE, PAGE_NOACCESS), "VirtualAlloc");
    char out[8] = "zzzzzzz";

    CHECK_EQ(Rsxr_SafeCopyString(out, sizeof out, page), size_t(0));
    CHECK_EQ(out[0], '\0');
    out[0] = 'z';
    CHECK_EQ(Rsxr_SafeCopyString(out, sizeof out, nullptr), size_t(0));
    CHECK_EQ(out[0], '\0');
    VirtualFree(page, 0, MEM_RELEASE);
}

TEST_NO_ASAN(safe_copy_string_keeps_the_text_before_a_fault) {
    auto* pages = static_cast<char*>(
        rsxrtest::Must(VirtualAlloc(nullptr, 8192, MEM_COMMIT | MEM_RESERVE, PAGE_READWRITE), "VirtualAlloc"));
    DWORD old = 0;
    char out[8] = "zzzzzzz";

    pages[4094] = 'x';
    pages[4095] = 'y';
    CHECK(VirtualProtect(pages + 4096, 4096, PAGE_NOACCESS, &old));
    CHECK_EQ(Rsxr_SafeCopyString(out, sizeof out, pages + 4094), size_t(2));
    CHECK_EQ(std::strcmp(out, "xy"), 0);
    VirtualFree(pages, 0, MEM_RELEASE);
}
