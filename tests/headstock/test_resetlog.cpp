#include "features/headstock/headstock.h"
#include "features/headstock/state.h"
#include "test.h"

// RsxrHead_ResetLog (song setup) lets every once-per-song headstock log line appear again.
TEST(headstock_reset_log_clears_every_log_once_flag) {
    rsxrhead::State& h = rsxrhead::g_head;
    volatile long* flags[] = {&h.logCtor, &h.logLoad, &h.logRaise, &h.logNoSlot};
    long saved[4];

    for (int i = 0; i < 4; ++i) {
        saved[i] = *flags[i];
        *flags[i] = 1;
    }

    RsxrHead_ResetLog();

    for (int i = 0; i < 4; ++i) {
        CHECK_EQ(*flags[i], 0L);
        *flags[i] = saved[i];
    }
}
