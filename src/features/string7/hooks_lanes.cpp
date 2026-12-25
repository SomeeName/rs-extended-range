// R2 hooks the note head lane z at 0x79E726 `add edx,[ebp+0x1C]; fld dword [ebx+edx+0x44]`, EBX = string * 0x4C.
// A diagnostic probe, written only with [debug] diagnostics=1. For strings 0 and 6 it hands D1 the string, fret,
// open flag, row, floor z, lane z and |z - floor|. Every string then runs the stock replay.
//
// Sse mode, per note and frame. The logger is integer only and queues its lines.
#include "features/extras/extras.h"
#include "platform/midhook.h"
#include <cstdint>
#include <cstring>

namespace {
constexpr uint32_t kRow = 0x4C;  // one string's lane cell row

float At(uint32_t address) {
    return *reinterpret_cast<const float*>(address);
}

uint32_t Bits(float value) {
    uint32_t bits;

    std::memcpy(&bits, &value, sizeof bits);

    return bits;
}

// |a - b| as float bits, without CRT or x87.
uint32_t AbsDifference(float a, float b) {
    return Bits(a - b) & 0x7fffffffu;
}
}  // namespace

extern "C" __declspec(dllexport) void __cdecl Rsxr_Mid_R2(RsxrMid::Context& c) {
    if (!RsxrDiag_On() || (c.ebx != 0 && c.ebx != 6 * kRow)) {
        return;
    }

    const uint32_t row = c.edx + RsxrMid::Dword(c.ebp + 0x1C);
    const float z = At(row + c.ebx + 0x44);

    Rsxr_DiagNoteHead(RsxrMid::Byte(c.ebp + 0x14), RsxrMid::Byte(c.ebp + 0x18), RsxrMid::Byte(c.ebp + 0x10),
                      RsxrMid::Ptr(row), RsxrMid::Dword(c.ebp - 0x30), Bits(z), AbsDifference(z, At(c.ebp - 0x30)));
}
