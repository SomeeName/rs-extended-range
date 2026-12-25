// Rsxr_HookExport on exports of the test program itself, one per shape it knows.
#include "platform/exporthook.h"
#include "test.h"
#include <windows.h>
#include <cstdint>
#include <cstring>
#include <initializer_list>

// Exported code that the tests fill in. The linker sorts the parts by the name after the $, so the padding lies
// directly before the hot-patch export.
#pragma section(".exphook$a", read, execute)
#pragma section(".exphook$b", read, execute)
#pragma section(".exphook$c", read, execute)
#define CODE_PART(name) RSXR_NO_ASAN __declspec(allocate(name)) __declspec(align(16))
extern "C" {
CODE_PART(".exphook$a") uint8_t g_exportPadding[16] = {};
CODE_PART(".exphook$b") __declspec(dllexport) uint8_t rsxr_test_export_hotpatch[16] = {};
CODE_PART(".exphook$c") __declspec(dllexport) uint8_t rsxr_test_export_indirect[16] = {};
CODE_PART(".exphook$c") __declspec(dllexport) uint8_t rsxr_test_export_teb[16] = {};
}

namespace {
using Fn = uintptr_t(__cdecl*)();

uintptr_t __cdecl Hook() {
    return 7;
}

uintptr_t __cdecl Original() {
    return 5;
}

uintptr_t Call(void* code) {
    return reinterpret_cast<Fn>(code)();
}

void Fill(uint8_t (&code)[16], std::initializer_list<uint8_t> bytes) {
    DWORD old;

    CHECK(VirtualProtect(code, sizeof code, PAGE_EXECUTE_READWRITE, &old));
    std::memset(code, 0xCC, sizeof code);
    std::memcpy(code, bytes.begin(), bytes.size());
    VirtualProtect(code, sizeof code, old, &old);
    FlushInstructionCache(GetCurrentProcess(), code, sizeof code);
}

void* HookExport(const char* name) {
    return Rsxr_HookExport(GetModuleHandleW(nullptr), name, reinterpret_cast<void*>(&Hook));
}
}  // namespace

TEST(exporthook_jump_through_a_slot_gives_the_slots_function) {
    static Fn slot = &Original;
    const auto a = reinterpret_cast<uintptr_t>(&slot);

    Fill(rsxr_test_export_indirect,
         {0xFF, 0x25, uint8_t(a), uint8_t(a >> 8), uint8_t(a >> 16), uint8_t(a >> 24)});  // jmp [slot]
    CHECK_EQ(Call(rsxr_test_export_indirect), uintptr_t(5));
    CHECK(HookExport("rsxr_test_export_indirect") == reinterpret_cast<void*>(&Original));
    CHECK_EQ(Call(rsxr_test_export_indirect), uintptr_t(7));
}

TEST(exporthook_hot_patch_entry_keeps_the_function_behind_its_first_two_bytes) {
    // Read at run time. The compiler may take a compare of two objects as false.
    const uint8_t* const volatile padding = g_exportPadding;
    const uint8_t* const volatile entry = rsxr_test_export_hotpatch;

    CHECK(padding + sizeof g_exportPadding == entry);
    Fill(g_exportPadding, {});
    Fill(rsxr_test_export_hotpatch, {0x8B, 0xFF, 0xB8, 5, 0, 0, 0, 0xC3});  // mov edi,edi / mov eax,5 / ret
    CHECK_EQ(Call(rsxr_test_export_hotpatch), uintptr_t(5));

    void* const original = HookExport("rsxr_test_export_hotpatch");

    CHECK(original == rsxr_test_export_hotpatch + 2);
    CHECK_EQ(Call(rsxr_test_export_hotpatch), uintptr_t(7));
    CHECK(original && Call(original) == 5);
}

TEST(exporthook_hot_patch_entry_without_padding_is_left_alone) {
    // The end of another function, five bytes before the entry.
    Fill(g_exportPadding, {0xCC, 0xCC, 0xCC, 0xCC, 0xCC, 0xCC, 0xCC, 0xCC, 0xCC, 0xCC, 0xCC, 0xC3});
    Fill(rsxr_test_export_hotpatch, {0x8B, 0xFF, 0xB8, 5, 0, 0, 0, 0xC3});
    CHECK(HookExport("rsxr_test_export_hotpatch") == nullptr);
    CHECK_EQ(Call(rsxr_test_export_hotpatch), uintptr_t(5));
    CHECK_EQ(g_exportPadding[12], 0xCC);
}

TEST(exporthook_teb_read_moves_to_a_trampoline) {
    // mov eax, fs:[18h] / add eax, 1 / ret
    Fill(rsxr_test_export_teb, {0x64, 0xA1, 0x18, 0, 0, 0, 0x83, 0xC0, 0x01, 0xC3});
    const uintptr_t teb = reinterpret_cast<uintptr_t>(NtCurrentTeb());

    CHECK_EQ(Call(rsxr_test_export_teb), teb + 1);

    void* const original = HookExport("rsxr_test_export_teb");

    CHECK_EQ(Call(rsxr_test_export_teb), uintptr_t(7));
    CHECK(original && Call(original) == teb + 1);
}

TEST(exporthook_refuses_other_code_and_missing_names) {
    const uint8_t stock[] = {0x55, 0x8B, 0xEC};

    Fill(rsxr_test_export_teb, {0x55, 0x8B, 0xEC});
    CHECK(HookExport("rsxr_test_export_teb") == nullptr);
    CHECK(std::memcmp(rsxr_test_export_teb, stock, sizeof stock) == 0);
    CHECK(HookExport("rsxr_test_export_missing") == nullptr);
}
