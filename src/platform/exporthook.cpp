#include "platform/exporthook.h"
#include "platform/patch.h"
#include <cstdint>
#include <cstring>

namespace {
// Writes the bytes like the old local helper did: success means written, even when the old page protection could
// not be restored afterwards.
bool Write(uint8_t* at, const void* bytes, size_t n) {
    return Rsxr_WriteBytes(reinterpret_cast<uintptr_t>(at), bytes, n).written;
}

// Writes a rel32 jump to `dest` at `at` and pads the rest of `length` bytes with nops.
bool JumpTo(uint8_t* at, size_t length, void* dest) {
    return Rsxr_WriteJmp(reinterpret_cast<uintptr_t>(at), length, reinterpret_cast<uintptr_t>(dest)).written;
}
}  // namespace

void* Rsxr_HookExport(HMODULE m, const char* name, void* hook) {
    auto f = reinterpret_cast<uint8_t*>(GetProcAddress(m, name));
    if (!f) {
        return nullptr;
    }

    if (f[0] == 0xFF && f[1] == 0x25) {
        void* orig = **reinterpret_cast<void***>(f + 2);

        return JumpTo(f, 6, hook) ? orig : nullptr;
    }

    if (f[0] == 0x8B && f[1] == 0xFF) {
        for (int i = 1; i <= 5; ++i) {
            if (f[-i] != 0xCC && f[-i] != 0x90) {
                return nullptr;
            }
        }

        const uint8_t back[2] = {0xEB, 0xF9};  // jmp short -7 (to the long jump)

        return JumpTo(f - 5, 5, hook) && Write(f, back, sizeof(back)) ? f + 2 : nullptr;
    }

    static const uint8_t kTeb[6] = {0x64, 0xA1, 0x18, 0x00, 0x00, 0x00};

    if (std::memcmp(f, kTeb, sizeof(kTeb)) == 0) {
        auto t = static_cast<uint8_t*>(VirtualAlloc(nullptr, 16, MEM_COMMIT | MEM_RESERVE, PAGE_EXECUTE_READWRITE));
        if (!t) {
            return nullptr;
        }

        std::memcpy(t, kTeb, sizeof(kTeb));
        // The trampoline memory is already executable and writable, so the jump back to f+6 is stored directly.
        Rsxr_EncodeBranch(t + 6, 0xE9, reinterpret_cast<uintptr_t>(t + 6), reinterpret_cast<uintptr_t>(f + 6));
        return JumpTo(f, 6, hook) ? t : nullptr;
    }

    return nullptr;
}
