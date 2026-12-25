#pragma once

enum class RsxrKind {
    Jmp,         // overwrite `length` bytes with E9 rel32 and NOPs, stub jumps back
    JmpAtomic8,  // 5-byte jmp inside one aligned qword, written with one locked exchange
    Rel32,       // a rel32 operand ending at site + 4, retargeted
    Call,        // E8 rel32, retargeted
    Ref,         // data reference, never written. target is the dword at the site
    CallRef,     // code reference, never written. target is the callee of its E8
    Bytes        // in-place patch, `write` replaces `expect` of the same length
};

struct RsxrSite {
    const char* id;
    const char* pattern;  // "8B 75 ?? 0C"
    int offset;           // site = pattern match + offset
    const char* expect;   // bytes at the site before patching, "83 FA 05 77 57"
    RsxrKind kind;
    int length;              // bytes overwritten
    int targetRelAt;         // -1 for none, else the rel field's offset from the site
    int targetRelSize;       // 1 or 4
    int targetInsnEnd;       // end of that branch instruction, from the site
    const char* write = "";  // Bytes kind only
    // Offsets of 4-byte image addresses in `expect` and `write` at the preferred base. Only the Learn & Play table has
    // them.
    const char* relocs = "";
};
