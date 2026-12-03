#include "platform/fncopy.h"
#include "platform/build.h"
#include "platform/midhook.h"
#include "platform/pattern.h"
#include <windows.h>
#include <cstdio>
#include <cstring>
#include <vector>

namespace {
const RsxrFnLp* g_lp = nullptr;
int g_lpCount = 0;

const RsxrFnLp* FindLp(const char* id) {
    for (int i = 0; i < g_lpCount; ++i) {
        if (!std::strcmp(g_lp[i].id, id)) {
            return &g_lp[i];
        }
    }

    return nullptr;
}

void AddAt(uint8_t* p, uint32_t add) {
    uint32_t v;

    std::memcpy(&v, p, 4);
    v += add;
    std::memcpy(p, &v, 4);
}

// One executable arena for every copy (about 7 KB of code today).
uint8_t* g_arena = nullptr;
uint32_t g_used = 0;
constexpr uint32_t kArena = 0x10000;

uint8_t* Take(uint32_t n) {
    if (!g_arena) {
        g_arena =
            static_cast<uint8_t*>(VirtualAlloc(nullptr, kArena, MEM_COMMIT | MEM_RESERVE, PAGE_EXECUTE_READWRITE));
        if (!g_arena) {
            return nullptr;
        }
    }

    n = (n + 15u) & ~15u;
    if (g_used + n > kArena) {
        return nullptr;
    }

    uint8_t* p = g_arena + g_used;

    g_used += n;

    return p;
}

// Exactly `len` fixed hex bytes ("8B 74 BB 04", no wildcards) into out.
bool HexBytes(const char* s, int len, uint8_t* out) {
    RsxrPattern p;
    if (!Rsxr_ParsePattern(s, p) || p.bytes.size() != static_cast<size_t>(len)) {
        return false;
    }

    for (const bool w : p.wild) {
        if (w) {
            return false;
        }
    }

    std::memcpy(out, p.bytes.data(), p.bytes.size());

    return true;
}

void Rel32(uint8_t* at, uintptr_t insnEnd, uintptr_t target) {
    const int32_t rel = int32_t(target - insnEnd);

    std::memcpy(at, &rel, 4);
}
}  // namespace

void RsxrFn_SetLp(const RsxrFnLp* table, int count) {
    g_lp = table;
    g_lpCount = table ? count : 0;
}

namespace {
const RsxrCodeLp* g_code = nullptr;
int g_codeCount = 0;
}  // namespace

void RsxrCode_SetLp(const RsxrCodeLp* table, int count) {
    g_code = table;
    g_codeCount = table ? count : 0;
}

uintptr_t RsxrCode_Stock(const char* id, uintptr_t va, unsigned len, unsigned hash, unsigned nRels,
                         const RsxrCodeLp** lp) {
    *lp = nullptr;
    if (RsxrBuild_Current() != RsxrBuild::LearnAndPlay) {
        return RsxrFn_Fnv(reinterpret_cast<const uint8_t*>(va), len) == hash ? va : 0;
    }

    const RsxrCodeLp* o = nullptr;

    for (int i = 0; i < g_codeCount; ++i) {
        if (!std::strcmp(g_code[i].id, id)) {
            o = &g_code[i];
        }
    }

    if (!o || o->nRels != int(nRels) || len > 0x4000) {
        return 0;
    }

    const uint32_t delta = static_cast<uint32_t>(RsxrBuild_Delta());
    const uintptr_t live = o->va + delta;
    std::vector<uint8_t> buf(reinterpret_cast<const uint8_t*>(live), reinterpret_cast<const uint8_t*>(live) + len);

    for (int i = 0; i < o->nRelocs; ++i) {
        if (uint32_t(o->relocs[i]) + 4 > len) {
            return 0;
        }

        AddAt(buf.data() + o->relocs[i], 0u - delta);
    }

    if (RsxrFn_Fnv(buf.data(), len) != o->hash) {
        return 0;
    }

    *lp = o;

    return live;
}

bool RsxrCode_Assemble(uintptr_t stock, unsigned stockLen, const RsxrCodePiece* pieces, unsigned nPieces,
                       const uint8_t* ours, unsigned nOurs, uint8_t* out, unsigned len) {
    unsigned pos = 0;

    for (unsigned i = 0; i < nPieces; ++i) {
        const RsxrCodePiece& p = pieces[i];
        const unsigned limit = p.ours ? nOurs : stockLen;
        if (unsigned(p.off) + p.len > limit || pos + p.len > len) {
            return false;
        }

        const uint8_t* from = p.ours ? ours + p.off : reinterpret_cast<const uint8_t*>(stock) + p.off;

        std::memcpy(out + pos, from, p.len);
        pos += p.len;
    }

    return pos == len;
}

void RsxrCode_PatchLp(const RsxrCodeLp* lp, uint8_t* code, unsigned len) {
    const uint32_t delta = static_cast<uint32_t>(RsxrBuild_Delta());

    for (int i = 0; lp && i < lp->nAbs; ++i) {
        if (uint32_t(lp->abs[i].off) + 4 <= len) {
            const uint32_t v = lp->abs[i].lp + delta;

            std::memcpy(code + lp->abs[i].off, &v, 4);
        }
    }
}

uintptr_t RsxrCode_Target(const RsxrCodeLp* lp, unsigned r, uintptr_t generated) {
    if (!lp || r >= unsigned(lp->nRels) || !lp->rels[r]) {
        return generated;
    }

    return lp->rels[r] + RsxrBuild_Delta();
}

uint32_t RsxrFn_Fnv(const uint8_t* p, uint32_t n) {
    uint32_t h = 0x811C9DC5u;

    for (uint32_t i = 0; i < n; ++i) {
        h = (h ^ p[i]) * 0x01000193u;
    }

    return h;
}

namespace {
// Adds `add` to every Learn & Play image-address field of the function bytes; false when one runs past them.
bool AddRelocs(const RsxrFnLp* lp, uint8_t* buf, uint32_t len, uint32_t add) {
    for (int i = 0; lp && i < lp->nRelocs; ++i) {
        if (uint32_t(lp->relocs[i]) + 4 > len) {
            return false;
        }

        AddAt(buf + lp->relocs[i], add);
    }

    return true;
}

// The expected bytes of edit `e`: the Learn & Play ones where they differ.
const char* LpExpect(const RsxrFnLp* lp, const RsxrFnEdit& e) {
    for (int k = 0; lp && k < lp->nEdits; ++k) {
        if (lp->edits[k].off == e.off) {
            return lp->edits[k].expect;
        }
    }

    return e.expect;
}

// Image addresses the edits left in place get the load offset back.
void RestoreRelocs(const RsxrFnLp* lp, const RsxrFnSpec& spec, uint8_t* buf, uint32_t delta) {
    for (int i = 0; lp && i < lp->nRelocs; ++i) {
        const uint32_t r = lp->relocs[i];
        bool edited = false;

        for (int k = 0; k < spec.nEdits; ++k) {
            const uint32_t o = spec.edits[k].off;

            edited |= r < o + spec.edits[k].len && o < r + 4;
        }

        if (!edited) {
            AddAt(buf + r, delta);
        }
    }
}
}  // namespace

namespace {
// The overlay of `spec` on Learn & Play (nullptr on September 2022) and the checked entry address. Callers pass the
// generated (2022) address; on Learn & Play that means the overlay's address. An error message, or nullptr.
const char* LiveAddress(const RsxrFnSpec& spec, uintptr_t& live, const RsxrFnLp*& lp) {
    const uintptr_t delta = RsxrBuild_Delta();

    lp = nullptr;

    if (RsxrBuild_Current() == RsxrBuild::LearnAndPlay) {
        lp = FindLp(spec.id);
        if (!lp || lp->nRels != spec.nRels) {
            return "no Learn & Play version of this copy";
        }

        if (live == spec.va) {
            live = lp->va + delta;
        }
    }

    return live == (lp ? lp->va + delta : spec.va) ? nullptr : "entry site is not at the generated address";
}
}  // namespace

bool RsxrFn_Build(const RsxrFnSpec& spec, uintptr_t live, uintptr_t* copy, uintptr_t* tramp, char* why, int whyLen) {
    auto fail = [&](const char* m) {
        std::snprintf(why, size_t(whyLen), "%s %s", spec.id, m);

        return false;
    };
    // Learn & Play: the overlay's address, hash and changed edit bytes; image addresses at the preferred base in `buf`
    // until the edits are done.
    const uint32_t delta = static_cast<uint32_t>(RsxrBuild_Delta());
    const RsxrFnLp* lp = nullptr;

    if (const char* m = LiveAddress(spec, live, lp)) {
        return fail(m);
    }

    uint8_t buf[0x800];
    if (spec.len > sizeof buf || spec.entry < 5 || spec.entry > 16) {
        return fail("bad spec");
    }

    const uint8_t* src = reinterpret_cast<const uint8_t*>(live);

    std::memcpy(buf, src, spec.len);

    if (!AddRelocs(lp, buf, spec.len, 0u - delta)) {
        return fail("bad Learn & Play relocs");
    }

    if (RsxrFn_Fnv(buf, spec.len) != (lp ? lp->fnv : spec.fnv)) {
        return fail("live bytes differ from the unpacked exe");
    }

    for (int i = 0; i < spec.nEdits; ++i) {
        const RsxrFnEdit& e = spec.edits[i];
        uint8_t exp[16], wr[16];
        if (uint32_t(e.off) + e.len > spec.len || e.len > 16 || !HexBytes(LpExpect(lp, e), e.len, exp) ||
            std::memcmp(buf + e.off, exp, e.len) != 0) {
            return fail("edit bytes do not match");
        }

        if (e.sym || e.callin) {
            if (e.len < 5) {
                return fail("call edit shorter than 5");
            }

            if (e.callin && !e.callin->Entry()) {
                return fail("call-in entry not built");
            }

            std::memset(buf + e.off, 0x90, e.len);
            buf[e.off] = 0xE8;
        } else {
            if (!HexBytes(e.write, e.len, wr)) {
                return fail("bad edit");
            }

            std::memcpy(buf + e.off, wr, e.len);
        }
    }

    RestoreRelocs(lp, spec, buf, delta);

    uint8_t* c = Take(spec.len);
    uint8_t* t = Take(spec.entry + 5);
    if (!c || !t) {
        return fail("no executable memory");
    }

    std::memcpy(c, buf, spec.len);
    const uintptr_t cb = reinterpret_cast<uintptr_t>(c);

    for (int i = 0; i < spec.nEdits; ++i) {
        const RsxrFnEdit& e = spec.edits[i];

        if (e.sym || e.callin) {
            Rel32(c + e.off + 1, cb + e.off + 5, e.callin ? e.callin->Entry() : reinterpret_cast<uintptr_t>(e.sym));
        }
    }

    for (int i = 0; i < spec.nRels; ++i) {
        const RsxrFnRel& r = spec.rels[i];

        Rel32(c + r.off, cb + r.off + 4, lp ? lp->rels[i] + delta : r.target - spec.va + live);
    }

    std::memcpy(t, src, spec.entry);
    t[spec.entry] = 0xE9;
    Rel32(t + spec.entry + 1, reinterpret_cast<uintptr_t>(t) + spec.entry + 5, live + spec.entry);
    FlushInstructionCache(GetCurrentProcess(), c, spec.len);
    FlushInstructionCache(GetCurrentProcess(), t, spec.entry + 5);
    *copy = cb;
    *tramp = reinterpret_cast<uintptr_t>(t);

    return true;
}
