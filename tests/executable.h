#pragma once
#include "test.h"
#include <windows.h>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <initializer_list>

namespace rsxrtest {
// Small synthetic callees for game functions with register arguments.
struct Executable {
    uint8_t* p;

    explicit Executable(std::initializer_list<uint8_t> bytes) {
        p = Must(static_cast<uint8_t*>(
                     VirtualAlloc(nullptr, bytes.size(), MEM_COMMIT | MEM_RESERVE, PAGE_EXECUTE_READWRITE)),
                 "VirtualAlloc");
        std::memcpy(p, bytes.begin(), bytes.size());
    }

    ~Executable() { VirtualFree(p, 0, MEM_RELEASE); }

    Executable(const Executable&) = delete;
    Executable& operator=(const Executable&) = delete;
};

// A page that stands in for game code. It starts read-write and filled with int3 (0xCC), the test writes its code,
// and Seal makes it execute-read like the game's own code pages.
struct ExecPage {
    static constexpr size_t kSize = 4096;
    uint8_t* p;

    ExecPage() {
        p = static_cast<uint8_t*>(
            Must(VirtualAlloc(nullptr, kSize, MEM_COMMIT | MEM_RESERVE, PAGE_READWRITE), "VirtualAlloc"));
        std::memset(p, 0xCC, kSize);
    }

    ~ExecPage() { VirtualFree(p, 0, MEM_RELEASE); }

    ExecPage(const ExecPage&) = delete;
    ExecPage& operator=(const ExecPage&) = delete;

    void Seal() {
        DWORD old;

        VirtualProtect(p, kSize, PAGE_EXECUTE_READ, &old);
    }

    int Call(size_t off) { return reinterpret_cast<int(__cdecl*)()>(p + off)(); }

    uintptr_t At(size_t off) const { return reinterpret_cast<uintptr_t>(p + off); }
};

// A zero-filled read-write-execute block for emitted code that the test keeps writing while it runs.
struct CodePage {
    uint8_t* p;

    explicit CodePage(size_t size = 4096) {
        p = static_cast<uint8_t*>(
            Must(VirtualAlloc(nullptr, size, MEM_COMMIT | MEM_RESERVE, PAGE_EXECUTE_READWRITE), "VirtualAlloc"));
    }

    ~CodePage() { VirtualFree(p, 0, MEM_RELEASE); }

    CodePage(const CodePage&) = delete;
    CodePage& operator=(const CodePage&) = delete;
};

// Writes `mov eax, value; ret` at `at`.
inline void EmitReturn(uint8_t* at, uint32_t value) {
    at[0] = 0xB8;
    std::memcpy(at + 1, &value, 4);
    at[5] = 0xC3;
}
}  // namespace rsxrtest
