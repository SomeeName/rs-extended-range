#include "features/extras/extras.h"
#include "features/headstock/assetload_head.h"
#include "test.h"

namespace {
struct Object {
    void** vtable;
    long refs;
    unsigned destroyed;
};

void __fastcall Destroy(Object* obj, void*) {
    ++obj->destroyed;
}
}  // namespace

TEST(headstock_releases_every_owned_holder_once_and_destroys_last_references) {
    void* vtable[] = {nullptr, reinterpret_cast<void*>(&Destroy)};
    Object shared{vtable, 127, 0}, last{vtable, 1, 0};
    rsxrasset::Head head{};

    for (auto& holder : head.stockHold) {
        for (uintptr_t& p : holder) {
            p = reinterpret_cast<uintptr_t>(&shared);
        }
    }

    for (auto& holder : head.altHold) {
        for (uintptr_t& p : holder) {
            p = reinterpret_cast<uintptr_t>(&shared);
        }
    }

    for (auto& holder : head.paramsX) {
        for (uintptr_t& p : holder) {
            p = reinterpret_cast<uintptr_t>(&shared);
        }
    }

    // 126 owned slots, one of them the last reference to another object.
    head.paramsX[1][8] = reinterpret_cast<uintptr_t>(&last);
    shared.refs = 126;
    rsxrasset::ReleaseParams(head);
    CHECK_EQ(shared.refs, 1L);
    CHECK_EQ(shared.destroyed, 0u);
    CHECK_EQ(last.refs, 0L);
    CHECK_EQ(last.destroyed, 1u);
    rsxrasset::ReleaseParams(head);
    CHECK_EQ(shared.refs, 1L);
    CHECK_EQ(last.destroyed, 1u);
}

// alloc_stats' bindalt is a live count: every bind ends in ReleaseParams (rebind, new frame, slot removal), so
// repeated song loads leave it where it started (it grew by one per load while nothing decremented it).
TEST(headstock_bind_count_goes_back_down_when_the_holders_are_released) {
#if RSXR_PRIVATE  // the allocation counters are private extras
    const long live = RsxrAlloc_Live(kAkAssetBinds);
    const long total = RsxrAlloc_Total(kAkAssetBinds);
#endif
    rsxrasset::Head head{};  // no guitar: BindAlt binds no segment but still marks the head bound

    for (int load = 0; load < 10; ++load) {
        rsxrasset::BindAlt(head);
        CHECK(head.bound);
#if RSXR_PRIVATE
        CHECK_EQ(RsxrAlloc_Live(kAkAssetBinds), live + 1);
#endif
    }

    rsxrasset::ReleaseParams(head);
    CHECK(!head.bound);
#if RSXR_PRIVATE
    CHECK_EQ(RsxrAlloc_Live(kAkAssetBinds), live);
#endif
    rsxrasset::ReleaseParams(head);
#if RSXR_PRIVATE
    CHECK_EQ(RsxrAlloc_Live(kAkAssetBinds), live);
    CHECK_EQ(RsxrAlloc_Total(kAkAssetBinds), total + 10);
#endif
}
