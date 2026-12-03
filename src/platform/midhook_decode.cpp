// The x86 instruction decoder of the mid-hook relocator (midhook.cpp, RelocateImpl).
#include "platform/midhook_decode.h"
#include <array>

using RsxrMidDecode::Instruction;

namespace {
// Operand form of a whitelisted opcode. regs: the ModRM.reg values (bit mask) the form allows; 0 = rejected.
// ImmV is an operand-sized immediate (2 bytes after a 66 prefix), Moffs a 4-byte address (never resized).
enum Flag : uint8_t { Modrm = 1, Imm8 = 2, ImmV = 4, Moffs = 8, MemOnly = 16, No66 = 32 };

struct Form {
    uint8_t flags = 0, regs = 0;
};

constexpr Form Op(uint8_t flags = 0, uint8_t regs = 0xff) {
    return {flags, regs};
}

// One-byte opcodes. Relative branches and RET are DecodeTransfer's; everything not listed is rejected.
constexpr std::array<Form, 256> OneByteForms() {
    std::array<Form, 256> t{};

    for (int op = 0; op <= 0x3d; ++op) {
        const int column = op & 7;  // ALU r/m,reg (0-3), AL,imm8 (4), eAX,imm (5)

        if (column <= 5) {
            t[op] = column <= 3 ? Op(Modrm) : Op(column == 4 ? Imm8 : ImmV);
        }
    }

    for (int op = 0x40; op <= 0x5f; ++op) {
        t[op] = Op();  // INC/DEC/PUSH/POP registers
    }

    for (int op = 0xb0; op <= 0xbf; ++op) {
        t[op] = Op(op < 0xb8 ? Imm8 : ImmV);  // MOV reg,imm
    }

    for (int op = 0x84; op <= 0x8b; ++op) {
        t[op] = Op(Modrm);  // TEST, XCHG, MOV r/m
    }

    t[0x8d] = Op(Modrm | MemOnly);         // LEA
    t[0x90] = Op();                        // NOP
    t[0x68] = Op(ImmV);                    // PUSH imm
    t[0x6a] = Op(Imm8);                    // PUSH imm8
    t[0x69] = Op(Modrm | ImmV);            // IMUL r,r/m,imm
    t[0x6b] = Op(Modrm | Imm8);            // IMUL r,r/m,imm8
    t[0x80] = t[0x83] = Op(Modrm | Imm8);  // ALU r/m,imm8
    t[0x81] = Op(Modrm | ImmV);            // ALU r/m,imm
    t[0xa1] = t[0xa3] = Op(Moffs);         // MOV eAX,[moffs] / [moffs],eAX
    t[0xa8] = Op(Imm8);                    // TEST AL,imm8
    t[0xa9] = Op(ImmV);                    // TEST eAX,imm
    t[0xc6] = Op(Modrm | Imm8, 1);         // MOV r/m8,imm8 (/0)
    t[0xc7] = Op(Modrm | ImmV, 1);         // MOV r/m,imm (/0)
    t[0xf6] = Op(Modrm | Imm8, 1);         // TEST r/m8,imm8 (/0)
    t[0xf7] = Op(Modrm | ImmV, 1);         // TEST r/m,imm (/0)
    t[0xfe] = Op(Modrm, 3);                // INC/DEC r/m8 (/0 /1)
    // x87 D9 memory forms FLD(0) FST(2) FSTP(3) FLDCW(5) FNSTCW(7) (CMUV 00518BC0 stores with FST). Register forms,
    // FLDENV/FNSTENV(4,6) and the reserved /1 stay rejected.
    t[0xd9] = Op(Modrm | MemOnly | No66, 0xad);
    // x87 D8 memory form FCOMP m32 (/3; W 005B2DDE compares with a constant): a memory operand is position
    // independent in 32-bit code. The other D8 forms stay rejected.
    t[0xd8] = Op(Modrm | MemOnly | No66, 0x08);

    return t;
}

constexpr std::array<Form, 256> kOneByte = OneByteForms();

// 0F xx: MOVZX/MOVSX, SETcc (/0, byte operand) and IMUL r,r/m. Jcc rel32 is DecodeTransfer's.
constexpr Form TwoByteForm(uint8_t op) {
    if (op == 0xb6 || op == 0xb7 || op == 0xbe || op == 0xbf || op == 0xaf) {
        return Op(Modrm);
    }

    return op >= 0x90 && op <= 0x9f ? Op(Modrm | No66, 1) : Form{};
}

// Relative CALL/JMP/Jcc and RET, without prefixes; false when the bytes are none of them (or cut).
bool DecodeTransfer(const uint8_t* p, size_t n, Instruction& d) {
    const uint8_t op = p[0];
    const bool shortJcc = op >= 0x70 && op <= 0x7f;
    size_t rel = 1, relSize = 1, emitted = shortJcc ? 6 : 5;

    if (op == 0xc3 || op == 0xc2) {
        if (op == 0xc2 && n < 3) {
            return false;
        }

        d.op = op;
        d.ret = true;  // RET / RET imm16: position independent; only valid as the LAST stolen instruction
        d.size = d.emitted = op == 0xc2 ? 3 : 1;
        return true;
    }

    if (op == 0xe8 || op == 0xe9) {
        relSize = 4;
    } else if (op == 0x0f && n >= 2 && (p[1] & 0xf0) == 0x80) {
        rel = 2;
        relSize = 4;
        emitted = 6;
    } else if (op != 0xeb && !shortJcc) {
        return false;
    }

    if (rel + relSize > n) {
        return false;
    }

    d.op = op;
    d.rel = rel;
    d.relSize = int(relSize);
    d.condition = p[rel - 1] & 15;
    d.size = rel + relSize;
    d.emitted = emitted;

    return true;
}

// Length of ModRM + SIB + displacement, 0 when the form forbids this ModRM or the bytes are cut.
size_t ModrmLength(const uint8_t* p, size_t n, Form form) {
    if (!n) {
        return 0;
    }

    const uint8_t m = p[0], mod = m >> 6, rm = m & 7;
    size_t length = 1;

    if (!((form.regs >> ((m >> 3) & 7)) & 1) || (mod == 3 && (form.flags & MemOnly))) {
        return 0;
    }

    if (mod != 3 && rm == 4) {
        if (n < 2) {
            return 0;
        }

        length += (mod == 0 && (p[1] & 7) == 5) ? 5 : 1;  // SIB, disp32 without base
    }

    if (mod == 0 && rm == 5) {
        length += 4;  // absolute disp32: no RIP-relative form in 32-bit code
    }

    return length + (mod == 1 ? 1 : mod == 2 ? 4 : 0);
}
}  // namespace

uint32_t RsxrMidDecode::ReadDword(const uint8_t* p) {
    return uint32_t(p[0]) | (uint32_t(p[1]) << 8) | (uint32_t(p[2]) << 16) | (uint32_t(p[3]) << 24);
}

// Deliberate whitelist, not a general disassembler: the forms above, optionally behind one operand-size prefix 66
// (not on transfers, x87 or SETcc). No other prefix, LOOP/JCXZ, far or indirect transfers, environment-save or
// EIP-observing instructions.
bool RsxrMidDecode::Decode(const uint8_t* p, size_t n, Instruction& d) {
    if (!n) {
        return false;
    }
    if (DecodeTransfer(p, n, d)) {
        return true;
    }

    const bool osz = p[0] == 0x66;
    size_t pos = osz ? 1 : 0;

    if (pos >= n) {
        return false;
    }

    const uint8_t op = p[pos++];
    Form form = kOneByte[op];

    if (op == 0x0f) {
        if (pos >= n) {
            return false;
        }

        form = TwoByteForm(p[pos++]);
    }

    if (!form.regs || (osz && (form.flags & No66))) {
        return false;
    }

    if (form.flags & Modrm) {
        const size_t length = ModrmLength(p + pos, n - pos, form);
        if (!length) {
            return false;
        }

        pos += length;
    }

    pos += (form.flags & Imm8) ? 1 : (form.flags & ImmV) ? (osz ? 2 : 4) : (form.flags & Moffs) ? 4 : 0;
    if (pos > n || pos > 15) {
        return false;
    }

    d.op = op;
    d.size = d.emitted = pos;

    return true;
}
