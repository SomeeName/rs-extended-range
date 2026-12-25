#pragma once
#include "platform/midhook.h"
#include <cstddef>
#include <cstdint>

// A patch site's hook record and the hook tables. Startup looks a site up by id and writes it if the app's write
// conditions allow it (src/hook_rules.h).

// A table's failure group. The values are the app's, the platform only stores them.
using RsxrGroup = int;

struct RsxrHook {
    const char* id = nullptr;
    void* stub = nullptr;         // nullptr for ref sites and mid-hooks
    uintptr_t* resume = nullptr;  // site + length, for stubs that jump back (nullptr if unused)
    uintptr_t* target = nullptr;  // original branch or call target, or a ref site's dword
    RsxrMid::Callback callback =
        nullptr;               // generic mid-hook. resume and target stay bound for callbacks that set ctx.jump
    bool diagOnly = false;     // written only with diagnostics=1
    bool ref = false;          // data reference, never written
    bool privateOnly = false;  // private extras, written only when on
    uint32_t gates = 0;        // the app's write switches (model/gates.h)
    RsxrMid::Mode midMode = RsxrMid::Mode::Full;    // Light: no x87/SSE; Sse: SSE, no x87 (midhook.h, *_CALLBACKS)
    RsxrMid::Call midCall = RsxrMid::Call::Before;  // Call sites: callback before or after the callee (midhook.h)
    RsxrMid::Wrap midWrap{};                        // Call::Wrap: argument dwords, cleanup and scratch of the frame
    RsxrMid::Callback midBefore = nullptr;          // Call::Wrap before callback, callback runs after

    bool IsMid() const { return callback || midBefore; }

    // Builders for the registration tables: Rsxr_Mid("ID", &cb).Light().Gate(kRsxrGatePitch).
    constexpr RsxrHook Gate(uint32_t bits) const {
        RsxrHook h = *this;

        h.gates |= bits;

        return h;
    }

    constexpr RsxrHook InMode(RsxrMid::Mode m) const {
        RsxrHook h = *this;

        h.midMode = m;

        return h;
    }

    constexpr RsxrHook Light() const { return InMode(RsxrMid::Mode::Light); }

    constexpr RsxrHook Sse() const { return InMode(RsxrMid::Mode::Sse); }

    constexpr RsxrHook After() const {
        RsxrHook h = *this;

        h.midCall = RsxrMid::Call::After;

        return h;
    }

    constexpr RsxrHook Diag() const {
        RsxrHook h = *this;

        h.diagOnly = true;

        return h;
    }

    constexpr RsxrHook Private() const {
        RsxrHook h = *this;

        h.privateOnly = true;

        return h;
    }
};

// A site that is resolved and bound but has no code of its own (a copy's anchor, a jump or call target).
constexpr RsxrHook Rsxr_Site(const char* id, uintptr_t* resume = nullptr, uintptr_t* target = nullptr) {
    RsxrHook h;

    h.id = id;
    h.resume = resume;
    h.target = target;

    return h;
}

constexpr RsxrHook Rsxr_Mid(const char* id, RsxrMid::Callback cb, uintptr_t* resume = nullptr,
                            uintptr_t* target = nullptr) {
    RsxrHook h = Rsxr_Site(id, resume, target);

    h.callback = cb;

    return h;
}

// A naked stub (frozen; new hooks are mid-hooks).
constexpr RsxrHook Rsxr_Stub(const char* id, void* stub, uintptr_t* resume = nullptr, uintptr_t* target = nullptr) {
    RsxrHook h = Rsxr_Site(id, resume, target);

    h.stub = stub;

    return h;
}

// A data reference: `*target` receives the dword at the site; never written.
constexpr RsxrHook Rsxr_Ref(const char* id, uintptr_t* target) {
    RsxrHook h = Rsxr_Site(id, nullptr, target);

    h.ref = true;

    return h;
}

// A Wrap row (ARCHITECTURE.md section 14). Either callback may be nullptr, not both.
constexpr RsxrHook Rsxr_WrapRow(RsxrHook row, RsxrMid::Wrap wrap, RsxrMid::Callback before, RsxrMid::Callback after,
                                RsxrMid::Mode mode = RsxrMid::Mode::Full) {
    row.midCall = RsxrMid::Call::Wrap;
    row.midWrap = wrap;
    row.midBefore = before;
    row.callback = after;
    row.midMode = mode;

    return row;
}

struct RsxrResolved;
// Outside the freeze. Builds the mid-hook entry of row `h` at its resolved site.
bool Rsxr_PrepareMid(RsxrMid::Hook& mid, const RsxrResolved& r, const RsxrHook& h);

// A feature's hook table. All its hooks belong to `group`. src/registry.cpp lists every table once.
struct RsxrHookTable {
    RsxrGroup group;
    const RsxrHook* hooks;
    size_t count;

    bool Has(const RsxrHook& h) const {
        for (size_t i = 0; i < count; ++i) {
            if (&hooks[i] == &h) {
                return true;
            }
        }

        return false;
    }
};

// The hook with this id in the first of `n` tables that has one; nullptr if none.
const RsxrHook* Rsxr_FindHookIn(const RsxrHookTable* const* tables, size_t n, const char* id);
// The table of `n` that holds `h` (by address); nullptr if none.
const RsxrHookTable* Rsxr_TableOf(const RsxrHookTable* const* tables, size_t n, const RsxrHook& h);
