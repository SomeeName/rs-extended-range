#include "features/headstock/headstock.h"
#include "features/headstock/pegset.h"
#include "platform/log.h"
#include "test.h"
#include "testutil.h"
#include <cstring>
#include <string>
#include <vector>

// The seats of extra pegs on a frame without locators for them.

using namespace rsxrhead;

namespace {
int refusals;

void CountRefusals(const char* line) {
    refusals += std::strstr(line, "not in line") != nullptr;
}

// A guitar whose PegSet loaded seven pegs on a frame with six locators.
struct Guitar {
    static constexpr uint32_t kWorldPos = 0xA4;

    alignas(4) uint8_t guitar[0x40] = {};
    alignas(4) uint8_t head[0x40] = {};
    alignas(4) uint8_t entity[4] = {};
    alignas(4) uint8_t locators[kStockSlots][0xC0] = {};
    std::vector<uint8_t> pegset = std::vector<uint8_t>(kSize, 0);

    Guitar() {
        Pointer(guitar + kGuitarHead, head);
        Pointer(head + kHeadPegs, pegset.data());
        pegset[kPegLoaded] = 1;
        pegset[kTail + 1] = 7;
        pegset[kPegCount] = 6;

        for (int s = 0; s < 7; ++s) {
            Pointer(Slot(pegset.data(), s) + kSlotEntity, entity);
        }

        for (int s = 0; s < kStockSlots; ++s) {
            Slot(pegset.data(), s)[0] = 1;
            Pointer(Slot(pegset.data(), s) + kSlotLocator, locators[s]);
        }
    }

    static void Pointer(uint8_t* at, uint8_t* to) { std::memcpy(at, &to, sizeof to); }

    void Place(int s, float x, float y) {
        const float pos[3] = {x, y, 0.0f};

        std::memcpy(locators[s] + kWorldPos, pos, sizeof pos);
    }
};
}  // namespace

TEST(headstock_seat_refusal_is_logged_only_for_placed_locators) {
    const rsxrtest::Restore native(g_rsxr_native_pegset);
    Guitar g;

    g_rsxr_native_pegset = 1;
    refusals = 0;
    RsxrLog_SetSink(CountRefusals);
    RsxrHead_Frame(g.guitar, false);  // no world positions yet
    CHECK_EQ(refusals, 0);

    for (int s = 0; s < kStockSlots; ++s) {  // 3+3
        g.Place(s, float(s % 3), s < 3 ? 0.0f : 3.0f);
    }

    RsxrHead_Frame(g.guitar, false);
    RsxrHead_Frame(g.guitar, false);
    RsxrLog_SetSink(nullptr);
    CHECK_EQ(refusals, 1);
    CHECK_EQ(int(Slot(g.pegset.data(), kStockSlots)[0]), 0);
}
