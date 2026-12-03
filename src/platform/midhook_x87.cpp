// The x87 extended-precision maths of RsxrMid::Context (midhook.h): the ST0 accessors on a full-mode FXSAVE image.
#include "platform/midhook.h"
#include <cstring>

// ---- x87 stack of the FXSAVE image (Context::fpu, full mode) ----
// Image layout (Intel SDM vol. 1, FXSAVE): FSW at +2 (TOP in bits 11-13, C1 bit 9), the abridged tag byte at +4 (bit
// i = physical register i valid), ST(i) in stack order at +32 + 16 * i (80 bits each).
namespace {
constexpr size_t kFsw = 2, kTag = 4, kSt = 32, kStride = 16;

// The FXSAVE image of a full-mode context; nullptr in light mode (0) and sse mode (a tagged SseResult pointer).
const uint8_t* Image(uint32_t fpu) {
    return fpu && !(fpu & 1) ? reinterpret_cast<const uint8_t*>(uintptr_t(fpu)) : nullptr;
}

unsigned Top(const uint8_t* image) {
    return (unsigned(image[kFsw]) | unsigned(image[kFsw + 1]) << 8) >> 11 & 7;
}

bool Valid(const uint8_t* image, unsigned st) {
    return (image[kTag] >> ((Top(image) + st) & 7)) & 1;
}

unsigned LeadingZeros(uint64_t v) {
    unsigned n = 0;

    for (; n < 64 && !(v >> 63); ++n) {
        v <<= 1;
    }

    return n;
}

// Exact double -> 80-bit extended (as `fld qword`: a signalling NaN comes back quiet). Integer only.
void ToExtended(double value, uint8_t* extended) {
    uint64_t bits;

    std::memcpy(&bits, &value, sizeof bits);
    const uint32_t sign = uint32_t(bits >> 63) << 15, exponent = uint32_t(bits >> 52) & 0x7ff;
    const uint64_t fraction = bits & ((1ull << 52) - 1);
    uint64_t mantissa = 0;
    uint32_t biased = 0;

    if (exponent == 0x7ff) {
        biased = 0x7fff;
        mantissa = 1ull << 63 | fraction << 11 | (fraction ? 1ull << 62 : 0);
    } else if (exponent) {
        biased = exponent - 1023 + 16383;
        mantissa = 1ull << 63 | fraction << 11;
    } else if (fraction) {  // denormal: normalised, extended has the range
        const unsigned shift = LeadingZeros(fraction << 11);

        biased = 16383 - 1022 - shift;
        mantissa = fraction << 11 << shift;
    }

    std::memcpy(extended, &mantissa, 8);
    const uint16_t top = uint16_t(sign | biased);

    std::memcpy(extended + 8, &top, 2);
}

// 80-bit extended -> double, rounded to nearest even (as `fstp qword` with the FNINIT control word). Integer only.
double FromExtended(const uint8_t* extended) {
    uint64_t mantissa;
    uint16_t top;

    std::memcpy(&mantissa, extended, 8);
    std::memcpy(&top, extended + 8, 2);
    const uint64_t sign = uint64_t(top >> 15) << 63, infinity = 0x7ffull << 52;
    const int biased = top & 0x7fff;
    uint64_t bits = sign;

    if (biased == 0x7fff) {  // infinity, or a NaN: quiet, top 51 payload bits kept
        bits |= infinity | (mantissa << 1 ? 1ull << 51 | (mantissa >> 11 & ((1ull << 52) - 1)) : 0);
    } else if (biased && !(mantissa >> 63)) {
        bits = 0xfff8000000000000ull;  // unnormal: the x87 refuses it (invalid) and stores the default NaN
    } else if (mantissa) {
        const unsigned lz = LeadingZeros(mantissa);
        int exponent = (biased ? biased : 1) - 16383 - int(lz);  // of the leading one
        const uint64_t m = mantissa << lz;
        // 53 bits of a normal result; a denormal one keeps fewer (shift up to 64 + 1 rounds to zero).
        const int shift = exponent >= -1022 ? 11 : 11 + (-1022 - exponent);
        uint64_t fraction = 0;
        uint64_t rest = m, half = 1ull << 63;

        if (shift < 64) {
            fraction = m >> shift;
            rest = m & ((1ull << shift) - 1);
            half = 1ull << (shift - 1);
        } else if (shift > 64) {
            rest = 1, half = 2;  // below half the smallest denormal: zero (rest != 0 never ties)
        }

        if (rest > half || (rest == half && (fraction & 1))) {
            ++fraction;
        }

        if (exponent >= -1022) {
            if (fraction >> 53) {
                fraction >>= 1;
                ++exponent;
            }

            bits |= exponent > 1023 ? infinity : uint64_t(exponent + 1023) << 52 | (fraction & ((1ull << 52) - 1));
        } else {
            bits |= fraction;  // a carry into bit 52 is the smallest normal, as encoded
        }
    }

    double value;

    std::memcpy(&value, &bits, sizeof value);

    return value;
}
}  // namespace

unsigned RsxrMid::Context::FpuDepth() const {
    unsigned depth = 0;

    for (unsigned tags = Image(fpu) ? Image(fpu)[kTag] : 0u; tags; tags &= tags - 1) {
        ++depth;
    }

    return depth;
}

bool RsxrMid::Context::HasSt0() const {
    return Image(fpu) && Valid(Image(fpu), 0);
}

double RsxrMid::Context::St0() const {
    if (!HasSt0()) {
        const uint8_t quietNan[10] = {0, 0, 0, 0, 0, 0, 0, 0xc0, 0xff, 0x7f};

        return FromExtended(quietNan);
    }

    return FromExtended(reinterpret_cast<const uint8_t*>(fpu) + kSt);
}

bool RsxrMid::Context::SetSt0(double value) {
    if (!HasSt0()) {
        return false;
    }

    ToExtended(value, reinterpret_cast<uint8_t*>(fpu) + kSt);

    return true;
}

bool RsxrMid::Context::PushSt0(double value) {
    auto* image = const_cast<uint8_t*>(Image(fpu));
    if (!image || Valid(image, 7)) {
        return false;  // no image, or ST7 is in use: `fld` would overflow the stack
    }

    for (size_t i = kSt + 7 * kStride; i-- > kSt;) {
        image[i + kStride] = image[i];  // ST(i) -> ST(i + 1)
    }

    const unsigned top = (Top(image) + 7) & 7;
    const unsigned fsw = (unsigned(image[kFsw]) | unsigned(image[kFsw + 1]) << 8) & ~0x3a00u;  // TOP and C1

    image[kFsw] = uint8_t(fsw);
    image[kFsw + 1] = uint8_t((fsw | top << 11) >> 8);
    image[kTag] = uint8_t(image[kTag] | 1u << top);
    ToExtended(value, image + kSt);

    return true;
}

namespace {
// The magnitude of a supported 80-bit value as an ordered key (exponent, mantissa): zeros, denormals, normals and
// infinity. false for a NaN or an unnormal (the x87 compares those unordered).
bool Magnitude(const uint8_t* extended, uint16_t& exponent, uint64_t& mantissa, bool& negative) {
    uint16_t top;

    std::memcpy(&mantissa, extended, 8);
    std::memcpy(&top, extended + 8, 2);
    exponent = top & 0x7fff;
    negative = (top >> 15) != 0;

    if (exponent == 0x7fff) {
        return mantissa == 1ull << 63;  // infinity; a NaN or a pseudo-infinity / pseudo-NaN (no integer bit) is not
    }

    if (exponent && !(mantissa >> 63)) {
        return false;  // unnormal
    }

    if (!exponent) {
        exponent = 1;  // a denormal has the smallest normal's exponent and no integer bit
    }

    if (!mantissa) {
        exponent = 0, negative = false;  // +0 == -0
    }

    return true;
}
}  // namespace

int RsxrMid::Context::CompareSt0(float rhs) const {
    if (!HasSt0()) {
        return 2;
    }

    uint8_t right[10];

    ToExtended(double(rhs), right);  // exact, as `fcom m32` widens its operand
    uint16_t le, re;
    uint64_t lm, rm;
    bool ln, rn;

    if (!Magnitude(Image(fpu) + kSt, le, lm, ln) || !Magnitude(right, re, rm, rn)) {
        return 2;
    }

    if (ln != rn) {
        return ln ? -1 : 1;
    }

    const int magnitude = le != re ? (le < re ? -1 : 1) : lm != rm ? (lm < rm ? -1 : 1) : 0;

    return ln ? -magnitude : magnitude;
}
