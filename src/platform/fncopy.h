#pragma once
#include <cstdint>

// Relocated copies of whole game functions (tools/gen_fncopy.py): the bytes of
// the unpacked exe with listed same-length instruction edits and calls into this DLL, rel32 branches
// out of the function relocated. Built once at startup from live memory, before any site is written.

namespace RsxrMid {
class CallIn;
}

struct RsxrFnEdit {
    uint16_t off;        // from the function start
    uint8_t len;         // bytes replaced
    const char* expect;  // original bytes ("8B 74 BB 04")
    const char* write;   // same-length replacement, "" for a call edit
    const void* sym;     // call edit: E8 rel32 to sym, NOP-filled to len (nullptr otherwise)
    RsxrMid::CallIn* callin =
        nullptr;  // call edit to a call-in entry (C++ callback, platform/midhook.h) instead of sym
};

struct RsxrFnRel {
    uint16_t off;     // rel32 field in the function
    uint32_t target;  // its absolute target (outside the function)
};

struct RsxrFnSpec {
    const char* id;  // the entry site id (sites.json), e.g. "GSLD"
    uint32_t va;     // function start in the unpacked exe
    uint32_t len;
    uint32_t fnv;    // FNV-1a 32 of the original bytes
    uint32_t entry;  // bytes the entry jmp overwrites (whole instructions, >= 5, no branch)
    const RsxrFnEdit* edits;
    int nEdits;
    const RsxrFnRel* rels;
    int nRels;
};

// The Learn & Play version of one spec (fncopy_lp.json, tools/gen_lp_fncopy.py). Addresses are at the preferred base
// 0x400000; RsxrFn_Build adds the load offset (platform/build.h).
struct RsxrFnLpEdit {
    uint16_t off;        // the edit at this offset
    const char* expect;  // its Learn & Play bytes (an address or a branch in them differs from the 2022 bytes)
};

struct RsxrFnLp {
    const char* id;
    uint32_t va;             // function start
    uint32_t fnv;            // FNV-1a 32 of the bytes with the `relocs` fields at the preferred base
    const uint16_t* relocs;  // offsets of 4-byte image addresses in the function
    int nRelocs;
    const RsxrFnLpEdit* edits;  // only the edits whose bytes differ
    int nEdits;
    const uint32_t* rels;  // the targets of spec.rels, in the same order
    int nRels;
};

// The Learn & Play overlay (startup.cpp passes the generated table; it must stay valid for the process).
void RsxrFn_SetLp(const RsxrFnLp* table, int count);

// The Learn & Play version of one copy that embeds rewritten code (the tuner session copies, the publish pitch
// readers; code_lp.json, tools/gen_lp_code.py). Addresses are at the preferred base 0x400000.
struct RsxrCodeLpAbs {
    uint16_t off;  // a 4-byte image address in the embedded code
    uint32_t lp;   // its Learn & Play value
};

struct RsxrCodeLp {
    const char* id;
    uint32_t va;             // the stock function
    uint32_t hash;           // FNV-1a 32 of its bytes with the `relocs` fields at the preferred base
    const uint16_t* relocs;  // offsets of 4-byte image addresses in the stock function
    int nRelocs;
    const RsxrCodeLpAbs* abs;  // the embedded code's image addresses
    int nAbs;
    const uint32_t* rels;  // the copy's relocation targets in order; 0 keeps the generated (synthetic) target
    int nRels;
};

void RsxrCode_SetLp(const RsxrCodeLp* table, int count);

// The running build's address of the stock function `id` (generated at `va`, `len` bytes, raw FNV `hash`) once its
// live bytes match; 0 when they differ or Learn & Play has no version of the copy. `lp` gets the overlay (nullptr on
// September 2022), `nRels` is the copy's relocation count.
uintptr_t RsxrCode_Stock(const char* id, uintptr_t va, unsigned len, unsigned hash, unsigned nRels,
                         const RsxrCodeLp** lp);

// One piece of a copy that embeds rewritten code (tools/rsxrlib/codecopy.py): `len` bytes of the stock function at
// `off`, or of the copy's own bytes at `off` when `ours` is set. The repository keeps no stock code for these copies.
struct RsxrCodePiece {
    uint16_t off;
    uint16_t len;
    uint8_t ours;
};

// Writes the copy (`len` bytes) into `out` from the checked live stock function at `stock` (`stockLen` bytes, the
// address RsxrCode_Stock returned) and our bytes. False when a piece runs past its source or the pieces do not add up
// to `len`.
bool RsxrCode_Assemble(uintptr_t stock, unsigned stockLen, const RsxrCodePiece* pieces, unsigned nPieces,
                       const uint8_t* ours, unsigned nOurs, uint8_t* out, unsigned len);
// Writes the overlay's image addresses into the copied code (no-op for nullptr).
void RsxrCode_PatchLp(const RsxrCodeLp* lp, uint8_t* code, unsigned len);
// Relocation `r`'s target: the overlay's (plus the load offset) or the generated one.
uintptr_t RsxrCode_Target(const RsxrCodeLp* lp, unsigned r, uintptr_t generated);

uint32_t RsxrFn_Fnv(const uint8_t* p, uint32_t n);
// Builds the copy of `spec` from the live function at `live` (must equal spec.va: the exe has a fixed
// image base) and a trampoline (the entry bytes + jmp live+entry). False (with a reason) when the live
// bytes differ from the generated ones or an edit's bytes do not match; nothing is allocated then.
bool RsxrFn_Build(const RsxrFnSpec& spec, uintptr_t live, uintptr_t* copy, uintptr_t* tramp, char* why, int whyLen);
