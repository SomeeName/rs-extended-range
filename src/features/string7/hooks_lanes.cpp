// R2 - note head lane z (0x79E726): `add edx,[ebp+1Ch]; fld dword [ebx+edx+44h]`, EBX = string * 4Ch. A diagnostic
// probe only, written with [debug] diagnostics=1 (the row's Diag()). For strings 0 and 6 it hands D1
// (Rsxr_DiagNoteHead) string [ebp+14h], fret [ebp+18h], open [ebp+10h], the row, the floor z [ebp-30h], the lane z and
// |z - floor| (as the game computes it at 0x79E749). Every string then runs the stock replay: string 6 reads the native
// FretGrid's cell (features/fretgrid), which the build fills.
//
// Sse mode (per note and frame). The logger is integer only and queues its lines; D2, D3 and D5 log them.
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

// |a - b| as float bits (the sign cleared: fabs without CRT / x87).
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
