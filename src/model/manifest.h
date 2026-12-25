#pragma once
#include "model/gamestring.h"
#include "platform/seh.h"
#include <windows.h>
#include <cstdint>

// Reads a key of a game JSON object through the game's own vtable, as 0x56C950, 0x889C50 and 0x5B84DC do.
// Object vtable +0x14 finds the node, node vtable +0x50 gives the number object, the double is at +8.
namespace rsxr {
using JsonFind = void*(__thiscall*)(void* self, const char* name);
using JsonNum = uint8_t*(__thiscall*)(void* self);

// False on a missing key, a non-number or any fault.
inline bool JsonNumber(void* obj, const char* key, double* out) {
    __try {
        if (!obj) {
            return false;
        }

        void** vt = *static_cast<void***>(obj);
        void* node = reinterpret_cast<JsonFind>(vt[0x14 / 4])(obj, key);
        if (!node) {
            return false;
        }

        void** nvt = *static_cast<void***>(node);
        uint8_t* num = reinterpret_cast<JsonNum>(nvt[0x50 / 4])(node);
        if (!num) {
            return false;
        }

        *out = *reinterpret_cast<const double*>(num + 8);
        return true;
    } __except (Rsxr_FaultFilter(GetExceptionCode())) {
        return false;
    }
}

// The object under a key, or nullptr. Object vtable +0x18 finds the node and node vtable +0x5C gives the object, as
// 0x56C3C8 reads "Tuning". The parent keeps the reference.
inline void* JsonObject(void* obj, const char* key) {
    __try {
        if (!obj) {
            return nullptr;
        }

        void** vt = *static_cast<void***>(obj);
        void* node = reinterpret_cast<JsonFind>(vt[0x18 / 4])(obj, key);
        if (!node) {
            return nullptr;
        }

        void** nvt = *static_cast<void***>(node);

        return reinterpret_cast<JsonNum>(nvt[0x5C / 4])(node);
    } __except (Rsxr_FaultFilter(GetExceptionCode())) {
        return nullptr;
    }
}

// The text under a key, as 0x8899F0 reads it: node vtable +0x60 gives the string object, with a pointer to the game's
// string at +8. False on a missing key, another type, a text that doesn't fit or any fault.
inline bool JsonString(void* obj, const char* key, char* out, size_t cap) {
    __try {
        if (!obj) {
            return false;
        }

        void** vt = *static_cast<void***>(obj);
        void* node = reinterpret_cast<JsonFind>(vt[0x14 / 4])(obj, key);
        if (!node) {
            return false;
        }

        void** nvt = *static_cast<void***>(node);
        uint8_t* text = reinterpret_cast<JsonNum>(nvt[0x60 / 4])(node);

        return text && ReadGameString(*reinterpret_cast<const void* const*>(text + 8), out, cap);
    } __except (Rsxr_FaultFilter(GetExceptionCode())) {
        return false;
    }
}

// A number in (-25, 25), truncated as the stock readers do (0xF5B0D0).
inline bool JsonOffset(void* obj, const char* key, int* out, double* raw = nullptr) {
    double d = 0.0;
    if (!JsonNumber(obj, key, &d) || !(d > -25.0 && d < 25.0)) {
        return false;
    }

    *out = static_cast<int>(d);
    if (raw) {
        *raw = d;
    }

    return true;
}

inline bool HasOffset(void* obj, const char* key) {
    int unused = 0;

    return JsonOffset(obj, key, &unused);
}
}  // namespace rsxr
