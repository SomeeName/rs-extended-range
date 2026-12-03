#pragma once
// Byte emitters shared by the mid-hook entry builders (midhook.cpp, midhook_wrap.cpp). Not part of the hook API.
#include "platform/midhook.h"  // RsxrMid_Thunk, RsxrMid_ThunkLight, RsxrMid_ThunkSse
#include <cstddef>
#include <cstdint>
#include <initializer_list>

namespace RsxrMidEmit {
// The size of the entry every mid-hook starts with (Entry below).
constexpr size_t kEntrySize = 15;

inline void Dword(uint8_t* p, uint32_t v) {
    for (int i = 0; i < 4; ++i) {
        p[i] = uint8_t(v >> (i * 8));
    }
}

// The thunk of a builder's mode argument (0 full, 1 light, 2 sse: RsxrMid::Mode); nullptr for any other value.
inline void (*ThunkFor(int mode))() {
    return mode == 0 ? &RsxrMid_Thunk : mode == 1 ? &RsxrMid_ThunkLight : mode == 2 ? &RsxrMid_ThunkSse : nullptr;
}

// The 15-byte entry every mid-hook starts with: push continuation; push callback; jmp thunk.
inline void Entry(uint8_t* out, uintptr_t va, uintptr_t continuation, uintptr_t callback, void (*thunk)()) {
    out[0] = 0x68;
    Dword(out + 1, uint32_t(continuation));
    out[5] = 0x68;
    Dword(out + 6, uint32_t(callback));
    out[10] = 0xe9;
    Dword(out + 11, uint32_t(uintptr_t(thunk) - (va + kEntrySize)));
}

// A bounded byte writer: a write past the capacity only sets `failed`.
struct Writer {
    uint8_t* out;
    size_t capacity;
    uintptr_t va;
    size_t n = 0;
    bool failed = false;

    bool Room(size_t k) {
        failed = failed || n + k > capacity;

        return !failed;
    }

    void Bytes(std::initializer_list<uint8_t> bytes) {
        if (!Room(bytes.size())) {
            return;
        }

        for (const uint8_t b : bytes) {
            out[n++] = b;
        }
    }

    void Dword(uint32_t v) {
        if (Room(4)) {
            RsxrMidEmit::Dword(out + n, v);
            n += 4;
        }
    }

    uintptr_t Here() const { return va + n; }

    // lea esp, [esp + delta]: moves ESP without touching the flags (nothing for 0).
    void LeaEsp(int32_t delta) {
        if (delta >= -128 && delta <= 127) {
            if (delta) {
                Bytes({0x8d, 0x64, 0x24, uint8_t(delta)});
            }

            return;
        }

        Bytes({0x8d, 0xa4, 0x24});
        Dword(uint32_t(delta));
    }

    // push dword [esp + disp]
    void PushStackDword(uint32_t disp) {
        if (disp <= 127) {
            Bytes({0xff, 0x74, 0x24, uint8_t(disp)});
            return;
        }

        Bytes({0xff, 0xb4, 0x24});
        Dword(disp);
    }

    // call / jmp rel32 (op E8 / E9)
    void Rel32(uint8_t op, uintptr_t target) {
        Bytes({op});
        Dword(uint32_t(target - (Here() + 4)));
    }

    // push next; push callback; jmp thunk: the callback runs with `jump` = the byte after the 15-byte entry.
    void Callback(uintptr_t callback, void (*thunk)()) {
        if (callback && Room(kEntrySize)) {
            RsxrMidEmit::Entry(out + n, Here(), Here() + kEntrySize, callback, thunk);
            n += kEntrySize;
        }
    }
};
}  // namespace RsxrMidEmit
