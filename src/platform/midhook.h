#pragma once
#include <cstddef>
#include <cstdint>

extern "C" {
void __cdecl RsxrMid_Fldcw(uint32_t fcw);  // midhook_thunks.asm: fldcw (RsxrMid::GameFcw)
}

namespace RsxrMid {
// Registers in PUSHAD order. esp is the site's original ESP, not the one PUSHAD saved.
// jump defaults to the relocated replay. Assigning another address skips the replay.
// fpu belongs to the thunk. In full mode it points at the FXSAVE image the thunk restores, in light mode it is 0,
// and in sse mode it is the SseResult block with bit 0 set. Callbacks must not throw.
struct Context {
    uint32_t edi, esi, ebp, esp, ebx, edx, ecx, eax, eflags;
    uint32_t fpu, jump;

    // The game's x87 stack at the site. Only full mode has it. In the other modes FpuDepth is 0 and edits fail.
    // A read rounds the 80-bit ST0 to double. The edits keep TOP and the tag word consistent for FXRSTOR.
    unsigned FpuDepth() const;                 // valid x87 registers (0..8)
    bool HasSt0() const;                       // ST0 holds a value (the stack is not empty)
    double St0() const;                        // ST0, a quiet NaN when !HasSt0()
    [[nodiscard]] bool SetSt0(double value);   // replace ST0 (depth unchanged); false when !HasSt0()
    [[nodiscard]] bool PushSt0(double value);  // like `fld`, false when all 8 are valid
    // Exact `fcom` of ST0 with rhs. Returns -1 below, 0 equal, 1 above, 2 unordered or no ST0.
    int CompareSt0(float rhs) const;

    // Emulates x86 CMP on 8, 16 or 32 bits. Only the arithmetic flags change.
    void Compare(uint32_t lhs, uint32_t rhs, unsigned bits) {
        const uint32_t sign = 1u << (bits - 1);
        const uint32_t mask = bits == 32 ? 0xffffffffu : (1u << bits) - 1;

        lhs &= mask;
        rhs &= mask;
        const uint32_t result = (lhs - rhs) & mask;
        const uint32_t arithmetic = (lhs < rhs ? 1u : 0u) | ParityFlag(result) | ((lhs ^ rhs ^ result) & 0x10) |
                                    (result == 0 ? 0x40u : 0u) | (result & sign ? 0x80u : 0u) |
                                    (((lhs ^ rhs) & (lhs ^ result)) & sign ? 0x800u : 0u);

        eflags = (eflags & ~0x8d5u) | arithmetic;
    }

    void Compare32(uint32_t lhs, uint32_t rhs) { Compare(lhs, rhs, 32); }

    // Emulates x86 TEST on 8, 16 or 32 bits. Only the arithmetic flags change.
    void Test(uint32_t lhs, uint32_t rhs, unsigned bits) {
        const uint32_t mask = bits == 32 ? 0xffffffffu : (1u << bits) - 1;
        const uint32_t result = lhs & rhs & mask;
        const uint32_t arithmetic =
            ParityFlag(result) | (result == 0 ? 0x40u : 0u) | (result & (1u << (bits - 1)) ? 0x80u : 0u);

        eflags = (eflags & ~0x8d5u) | arithmetic;
    }

    // Emulates a 32-bit x86 ADD, for a callback that skips a displaced `add` whose flags are still used.
    uint32_t Add32(uint32_t lhs, uint32_t rhs) {
        const uint32_t result = lhs + rhs;
        const uint32_t arithmetic = (result < lhs ? 1u : 0u) | ParityFlag(result) | ((lhs ^ rhs ^ result) & 0x10) |
                                    (result == 0 ? 0x40u : 0u) | (result & 0x80000000u ? 0x80u : 0u) |
                                    ((lhs ^ result) & (rhs ^ result) & 0x80000000u ? 0x800u : 0u);

        eflags = (eflags & ~0x8d5u) | arithmetic;

        return result;
    }

    // PF (0x4) is set when the low byte has an even number of one bits.
    static uint32_t ParityFlag(uint32_t result) {
        uint32_t parity = result & 0xff;

        parity ^= parity >> 4;
        parity ^= parity >> 2;
        parity ^= parity >> 1;

        return parity & 1 ? 0u : 4u;
    }
};

using Callback = void(__cdecl*)(Context&);

// Full saves all floating-point state with FXSAVE and runs the callback after FNINIT. Any C++ works.
// Light saves no floating-point state. It costs about 25 ns per hit instead of 150 ns, for hot sites. A light
// callback and everything it calls must run no x87, MMX or SSE instruction. That rules out float, CRT math and
// copies the compiler may vectorize. test_midhook_emu.py checks the callbacks in LIGHT_CALLBACKS.
// Sse is light plus XMM0-7 and MXCSR, for hot callbacks with float math. x87 and MMX stay forbidden because the
// game's x87 state is live. So no non-inlined function may return float or double, and x87 results go through
// LoadSt0. SSE_CALLBACKS lists these callbacks for the same check.
enum class Mode : uint8_t { Full, Light, Sse };

// Sse mode block at Context::fpu. After the callback the thunk does `fld dword` of value when load is nonzero.
struct SseResult {
    float value;
    uint32_t load;
};

// Sse mode only. Makes the thunk push value onto the x87 stack after the callback, like a displaced `fld dword`.
// One load per hit. A full stack is not checked, the same as the game's own `fld`.
[[nodiscard]] inline bool LoadSt0(Context& c, float value) {
    if (!(c.fpu & 1)) {
        return false;
    }

    auto* result = reinterpret_cast<SseResult*>(uintptr_t(c.fpu & ~1u));

    result->value = value;
    result->load = 1;

    return true;
}

inline uint32_t Dword(uint32_t address) {
    return *reinterpret_cast<const uint32_t*>(address);
}

inline uint8_t Byte(uint32_t address) {
    return *reinterpret_cast<const uint8_t*>(address);
}

// Casts a register value to a pointer. It does not read memory.
template <class T = uint8_t>
inline T* Ptr(uint32_t value) {
    return reinterpret_cast<T*>(uintptr_t(value));
}

// Pushes onto the saved stack, for callbacks that skip the replay and push a computed value instead.
inline void Push(Context& c, uint32_t value) {
    c.esp -= 4;
    *reinterpret_cast<uint32_t*>(c.esp) = value;
}

// Before runs the callback at the callee's entry, with esp at the return address. After runs the callee first and
// then the callback on its result. Wrap runs the callee on copies of its arguments between two callbacks.
enum class Call : uint8_t { Before, After, Wrap };

// Does what `ret argBytes` does, for a callback that replaces a displaced epilogue.
inline void Ret(Context& c, uint32_t argBytes = 0) {
    c.jump = Dword(c.esp);
    c.esp += 4 + argBytes;
}

// Before placement. Skips the callee as if it had returned value.
inline void Return(Context& c, uint32_t value, uint32_t argBytes = 0) {
    c.eax = value;
    Ret(c, argBytes);
}

// Who pops a wrapped callee's stack arguments. Use Stdcall for thiscall too.
enum class Conv : uint8_t { Stdcall, Cdecl };

// A Wrap site's frame. The hook row and the callbacks share one constant per site.
struct Wrap {
    uint8_t args = 0;
    Conv conv = Conv::Stdcall;
    uint16_t locals = 0;  // a multiple of 4, at most kWrapMaxLocals

    constexpr uint32_t PopBytes() const { return conv == Conv::Cdecl ? 0u : 4u * args; }
};

constexpr unsigned kWrapMaxArgs = 16, kWrapMaxLocals = 256;

// The frame at Context::esp + Wrap::locals. user starts at 0 and lets the before callback pass a value to the after
// callback. Then come the game's registers, its return address and the original arguments.
struct WrapFrame {
    uint32_t user, eax, ecx, edx, ret;

    uint32_t& Arg(unsigned i) { return *reinterpret_cast<uint32_t*>(reinterpret_cast<uintptr_t>(&ret) + 4 + 4 * i); }
};

inline WrapFrame& Frame(const Context& c, const Wrap& w) {
    return *Ptr<WrapFrame>(c.esp + w.locals);
}

// Uninitialized scratch of Wrap::locals bytes, for arguments a before callback builds.
inline uint8_t* Locals(const Context& c) {
    return Ptr(c.esp);
}

// In a Wrap before callback, skips the callee as if it had returned value.
inline void WrapReturn(Context& c, const Wrap& w, uint32_t value) {
    c.eax = value;
    c.esp += w.locals + 16;
    Ret(c, w.PopBytes());
}

static_assert(sizeof(WrapFrame) == 20, "wrap entry ABI");
static_assert(sizeof(Context) == 44 && offsetof(Context, jump) == 40, "thunk ABI");
static_assert(offsetof(Context, esp) == 12 && offsetof(Context, eflags) == 32 && offsetof(Context, fpu) == 36,
              "thunk register/flags ABI");

// The x87 control word after FNINIT, which full mode callbacks run with.
constexpr uint16_t kThunkFcw = 0x37F;

// Restores the game's x87 control word for a scope, so a full mode callback can call game code. The game runs with
// the 24-bit precision D3D9 sets, and its results would differ under the thunk's control word. Other modes skip it.
class GameFcw {
public:
    explicit GameFcw(const Context& c) : saved_(c.fpu && !(c.fpu & 1)) {
        if (saved_) {
            RsxrMid_Fldcw(*reinterpret_cast<const uint16_t*>(uintptr_t(c.fpu)));
        }
    }

    ~GameFcw() {
        if (saved_) {
            RsxrMid_Fldcw(kThunkFcw);
        }
    }

    GameFcw(const GameFcw&) = delete;
    GameFcw& operator=(const GameFcw&) = delete;

private:
    bool saved_;
};

// Holds hook code in a shared arena. It does not patch the site. The code is never freed, so a thread still inside
// it stays safe. Restore the site first so that no new thread enters.
class Hook {
public:
    Hook() = default;
    Hook(const Hook&) = delete;
    Hook& operator=(const Hook&) = delete;
    bool Prepare(uintptr_t site, const uint8_t* bytes, size_t length, Callback callback, Mode mode = Mode::Full);
    // A `call rel32` site. bytes are its five original bytes.
    bool PrepareCall(uintptr_t site, const uint8_t* bytes, size_t length, Callback callback, Mode mode = Mode::Full,
                     Call placement = Call::Before);
    // A Wrap site. Either a `call rel32` or a function entry whose prologue bytes are replayed. Needs a callback.
    bool PrepareWrap(uintptr_t site, const uint8_t* bytes, size_t length, bool callSite, const Wrap& wrap,
                     Callback before, Callback after, Mode mode = Mode::Full);

    // A CallIn entry with no site. It continues with `ret argBytes`.
    bool PrepareCallIn(Callback callback, Mode mode, uint16_t argBytes);

    uintptr_t Entry() const { return reinterpret_cast<uintptr_t>(code_); }

private:
    template <class Build>
    bool Emit(Build build);  // build returns bytes, 0 = rejected

    void* code_ = nullptr;
};

// A call placed in a function copy (fncopy.h). `call Entry()` runs the callback with the copy's registers. If the
// callback leaves jump alone, the copy continues. If it sets jump, execution tail jumps there. Built on the first
// Entry() at startup.
class CallIn {
public:
    constexpr CallIn(Callback callback, Mode mode, uint16_t argBytes = 0)
        : callback_(callback), mode_(mode), argBytes_(argBytes) {}

    CallIn(const CallIn&) = delete;
    CallIn& operator=(const CallIn&) = delete;
    uintptr_t Entry();  // 0 when the entry cannot be built

private:
    Callback callback_;
    Mode mode_;
    uint16_t argBytes_;
    Hook hook_;
};
}  // namespace RsxrMid

// Emitters, also run by the emulator tests. They return bytes emitted or 0. The source must be whole instructions,
// 5 to 16 bytes. Never execute output from a failed call.
extern "C" __declspec(dllexport) size_t __cdecl RsxrMid_Relocate(uint8_t* out, size_t capacity, const uint8_t* source,
                                                                 uintptr_t sourceVa, size_t length, uintptr_t destVa);
extern "C" __declspec(dllexport) size_t __cdecl RsxrMid_Build(uint8_t* out, size_t capacity, const uint8_t* source,
                                                              uintptr_t sourceVa, size_t length, uintptr_t destVa,
                                                              uintptr_t callback);
// Like RsxrMid_Build with the light thunk.
extern "C" __declspec(dllexport) size_t __cdecl RsxrMid_BuildLight(uint8_t* out, size_t capacity, const uint8_t* source,
                                                                   uintptr_t sourceVa, size_t length, uintptr_t destVa,
                                                                   uintptr_t callback);
// Like RsxrMid_Build with the SSE thunk.
extern "C" __declspec(dllexport) size_t __cdecl RsxrMid_BuildSse(uint8_t* out, size_t capacity, const uint8_t* source,
                                                                 uintptr_t sourceVa, size_t length, uintptr_t destVa,
                                                                 uintptr_t callback);
// A call site entry. mode is an RsxrMid::Mode and after selects the After placement. Returns 15, 24 or 0 bytes.
extern "C" __declspec(dllexport) size_t __cdecl RsxrMid_BuildCall(uint8_t* out, size_t capacity, uintptr_t sourceVa,
                                                                  uintptr_t callee, uintptr_t destVa,
                                                                  uintptr_t callback, int mode, int after);
// A CallIn entry followed by `ret argBytes`. Returns 16, 18 or 0 bytes. argBytes must be a multiple of 4 below 0x10000.
extern "C" __declspec(dllexport) size_t __cdecl RsxrMid_BuildCallIn(uint8_t* out, size_t capacity, uintptr_t destVa,
                                                                    uintptr_t callback, int mode, uint32_t argBytes);
// A Wrap site entry. A nonzero callee means a call site. With callee 0 the prologue at source is relocated instead.
// popBytes is 0 or 4 * args. Returns bytes emitted or 0.
extern "C" __declspec(dllexport) size_t __cdecl RsxrMid_BuildWrap(uint8_t* out, size_t capacity, uintptr_t destVa,
                                                                  uintptr_t callee, const uint8_t* source,
                                                                  uintptr_t sourceVa, size_t length, uintptr_t before,
                                                                  uintptr_t after, uint32_t args, uint32_t popBytes,
                                                                  uint32_t locals, int mode);
// The shared thunks in midhook_thunks.asm. Entries jump to them. Never call them from C++.
extern "C" void RsxrMid_Thunk();
extern "C" void RsxrMid_ThunkLight();
extern "C" void RsxrMid_ThunkSse();

// Every thunk calls the callback through this guard. If the callback faults, the Context is restored and the site
// resumes as if the callback had not run. Memory it already wrote stays written. The fault is counted and logged.
extern "C" void __cdecl RsxrMid_Guard(RsxrMid::Callback callback, RsxrMid::Context* c);

// Called only after a fault, outside the exception filter. Set once at startup. With none set, faults are only
// counted. It is a pointer so the light and SSE paths stay free of the logger's code.
using RsxrMidFaultLog = void(__cdecl*)(uintptr_t callback, unsigned long code, long count);
void RsxrMid_SetFaultLog(RsxrMidFaultLog log);
