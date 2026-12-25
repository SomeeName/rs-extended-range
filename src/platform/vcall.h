#pragma once
#include <cstdint>
#include <excpt.h>

// Calls the virtual method at byte offset `offset` of `obj`'s vtable inside an __try. On a fault that `Filter`
// accepts it returns R(). The caller checks `obj` for null first.
//   void* d = Rsxr_GuardedVCall<Rsxr_FaultFilter, void*>(p, 0x5c);
template <int (*Filter)(unsigned long), class R, class... A>
R Rsxr_GuardedVCall(void* obj, int offset, A... args) {
    using Method = R(__thiscall*)(void*, A...);

    __try {
        return reinterpret_cast<Method>((*reinterpret_cast<uintptr_t**>(obj))[offset / 4])(obj, args...);
    } __except (Filter(GetExceptionCode())) {
        return R();
    }
}

// The same for a void method. Returns false on a fault that `Filter` accepts, so the caller knows if it ran to the end.
template <int (*Filter)(unsigned long), class... A>
bool Rsxr_TryVCall(void* obj, int offset, A... args) {
    using Method = void(__thiscall*)(void*, A...);

    __try {
        reinterpret_cast<Method>((*reinterpret_cast<uintptr_t**>(obj))[offset / 4])(obj, args...);
    } __except (Filter(GetExceptionCode())) {
        return false;
    }

    return true;
}
