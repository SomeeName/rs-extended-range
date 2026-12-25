#pragma once
#include <cstddef>
#include <cstdint>

// Reads a detour that another program may have put at the start of a site, E9 rel32, E8 rel32 or FF 25 [abs32].
// The startup code uses it to name the other program at a site that did not resolve or was not written.

enum class RsxrBranchKind : uint8_t {
    None,  // none of the branches below
    Jmp,
    Call,
    JmpIndirect,  // `target` is the address of the pointer the jump reads
};

struct RsxrBranch {
    RsxrBranchKind kind = RsxrBranchKind::None;
    uintptr_t target = 0;
};

// `p` holds `n` bytes of code that run at address `at`.
RsxrBranch Rsxr_DecodeBranch(const uint8_t* p, size_t n, uintptr_t at);
const char* Rsxr_BranchName(RsxrBranchKind kind);
