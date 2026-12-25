#include "platform/branch.h"
#include <cstring>

namespace {
constexpr uint8_t kOpJmpRel32 = 0xE9;
constexpr uint8_t kOpCallRel32 = 0xE8;
constexpr uint8_t kOpGroup5 = 0xFF;
constexpr uint8_t kModRmJmpAbs = 0x25;  // FF /4 with a 32-bit absolute memory operand
constexpr size_t kRel32Size = 5;        // opcode + rel32
constexpr size_t kJmpAbsSize = 6;       // FF 25 + abs32

uint32_t Dword(const uint8_t* p) {
    uint32_t v;

    std::memcpy(&v, p, sizeof v);

    return v;
}
}  // namespace

RsxrBranch Rsxr_DecodeBranch(const uint8_t* p, size_t n, uintptr_t at) {
    RsxrBranch b;
    if (!p) {
        return b;
    }

    if (n >= kRel32Size && (p[0] == kOpJmpRel32 || p[0] == kOpCallRel32)) {
        b.kind = p[0] == kOpJmpRel32 ? RsxrBranchKind::Jmp : RsxrBranchKind::Call;
        b.target = at + kRel32Size + Dword(p + 1);  // wraps like the CPU does
        return b;
    }

    if (n >= kJmpAbsSize && p[0] == kOpGroup5 && p[1] == kModRmJmpAbs) {
        b.kind = RsxrBranchKind::JmpIndirect;
        b.target = Dword(p + 2);
    }

    return b;
}

const char* Rsxr_BranchName(RsxrBranchKind kind) {
    switch (kind) {
        case RsxrBranchKind::Jmp:
            return "jmp";
        case RsxrBranchKind::Call:
            return "call";
        case RsxrBranchKind::JmpIndirect:
            return "jmp [ptr]";
        default:
            return "none";
    }
}
