#include "features/nslot/nslot.h"
#include "features/scene/scene.h"
#include "features/string7/string7.h"
#include "test.h"
#include <windows.h>
#include <cstdint>
#include <cstring>
#include <memory>

// The cap of the extension block store.

TEST(leaks2_extblock_store_is_capped_oldest_dropped_newest_kept) {
    // The big test saw extBlocks rise by 1 per chord-chart load. 12 loads here.
    static uint8_t songs[12];
    const int base = RsxrExt_StoredBlocks();

    for (int i = 0; i < 12; ++i) {
        RsxrExt_Store(&songs[i], std::make_shared<rsxrext::Block>());
        CHECK(RsxrExt_StoredBlocks() <= kRsxrExtKeep);
        CHECK(RsxrExt_Find(&songs[i]) != nullptr);  // the song just loaded is kept
    }

    CHECK(base <= kRsxrExtKeep);
    CHECK_EQ(RsxrExt_StoredBlocks(), kRsxrExtKeep);

    for (int i = 0; i < 12 - kRsxrExtKeep; ++i) {
        CHECK(RsxrExt_Find(&songs[i]) == nullptr);
    }

    for (int i = 12 - kRsxrExtKeep; i < 12; ++i) {
        CHECK(RsxrExt_Find(&songs[i]) != nullptr);
    }

    // Reloading a kept song moves it to the newest end, so the next load drops songs[5] instead.
    RsxrExt_Store(&songs[4], std::make_shared<rsxrext::Block>());
    CHECK(RsxrExt_Find(&songs[4]) != nullptr);
    CHECK_EQ(RsxrExt_StoredBlocks(), kRsxrExtKeep);
    RsxrExt_Store(&songs[0], std::make_shared<rsxrext::Block>());
    CHECK(RsxrExt_Find(&songs[5]) == nullptr);
    CHECK(RsxrExt_Find(&songs[4]) != nullptr);
    CHECK(RsxrExt_Find(&songs[0]) != nullptr);

    for (int i = 0; i < 12; ++i) {
        RsxrExt_Store(&songs[i], nullptr);
    }

    CHECK(RsxrExt_StoredBlocks() <= base);
}
