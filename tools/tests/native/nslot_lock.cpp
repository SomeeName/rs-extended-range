#define RSXR_ALLOC_COUNTED  // this test supplies RsxrAlloc_Inc / _Dec (features/extras/extras.h)
#include <windows.h>
#include <cstdlib>
#include <iterator>
#include <new>
#include <cstdio>
static int failArray = -1;  // the array allocation that fails, counted from 0
static bool failedUnderLock = false;
static bool LockHeld();
void* operator new[](size_t n) {
    if (failArray == 0) { failArray = -1; failedUnderLock = LockHeld(); throw std::bad_alloc(); }
    if (failArray > 0) --failArray;
    if (void* p = std::malloc(n ? n : 1)) return p;
    throw std::bad_alloc();
}
void operator delete[](void* p) noexcept { std::free(p); }
#include "platform/safecopy.cpp"  // Rsxr_SafeCopy* (the shared safe-copy helpers)
#include "features/nslot/records.cpp"
#include "features/nslot/hooks.cpp"
#include "features/nslot/hooks_retire.cpp"
#include "features/nslot/hooks_lookup.cpp"
static bool LockHeld() {
    if (!TryAcquireSRWLockExclusive(&g_lock)) return true;
    ReleaseSRWLockExclusive(&g_lock);
    return false;
}
extern "C" uintptr_t g_rsxr_diagrams = 0, g_rsxr_publish_ports = 0;
void RsxrLog(const char*, ...) {}
void RsxrAlloc_Inc(RsxrAllocKind) {}
void RsxrAlloc_Dec(RsxrAllocKind) {}
void (*const kRsxrNsSongFreed)(void* song) = [](void*) {};
std::shared_ptr<const rsxrext::Block> RsxrExt_Find(const void*) { return {}; }
int rsxrext::Block::Column(int) const { return -1; }
bool rsxrext::Block::TemplateColumn(uint32_t, int, int*, int*) const { return false; }
int main(int argc, char**) {
    uint8_t song[0x120] = {}, tpl[rsxrns::kTplSize] = {}, cn[rsxrns::kCnSize] = {};
    uintptr_t tv[2] = {reinterpret_cast<uintptr_t>(tpl), reinterpret_cast<uintptr_t>(std::end(tpl))};
    uintptr_t cv[2] = {reinterpret_cast<uintptr_t>(cn), reinterpret_cast<uintptr_t>(std::end(cn))};
    std::memcpy(song + 0x94, tv, sizeof tv);
    std::memcpy(song + 0xAC, cv, sizeof cv);
    if (argc > 1) {
        RsxrNs_OnSngLoaded(song);
        if (!g_rsxr_ns[0].tplBegin || g_rsxr_ns[0].cnBegin) return 4;
        failArray = 1; // BuildTemplates succeeds, the C8 scratch allocation fails.
        RsxrNs_OnPostProcessed(song);
    } else {
        failArray = 0;
        RsxrNs_OnSngLoaded(song);
    }
    if (!failedUnderLock) {
        std::puts("FAIL: no allocation failed while the nslot lock was held");
        return 3;
    }
    if (LockHeld()) {
        std::puts("FAIL: allocation failure left nslot lock held");
        return 1;
    }
    RsxrNs_OnSngLoaded(song);
    RsxrNs_OnPostProcessed(song);
    if (!g_rsxr_ns[0].tplBegin || !g_rsxr_ns[0].cnBegin) return 2;
    RsxrNs_OnSongFree(song);
    std::puts("PASS: nslot allocation failure releases lock and next load succeeds");
}
