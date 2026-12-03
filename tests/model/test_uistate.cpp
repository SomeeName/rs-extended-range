#include "model/uistate.h"
#include "test.h"
#include <cstdint>
#include <cstring>

namespace {
// The game's chain in local memory: a global that points to the UI manager, the manager's current state at +28h and
// the state's name at +8Ch, an inline game string (16-byte buffer, end pointer at +10h, +14h pointing at +10h).
struct UiChain {
    uint32_t global = 0;
    uint8_t manager[0x30] = {};
    uint8_t state[0xA8] = {};

    UiChain() {
        global = Addr(manager);
        SetState(Addr(state));
    }

    static uint32_t Addr(const void* p) { return static_cast<uint32_t>(reinterpret_cast<uintptr_t>(p)); }

    void SetState(uint32_t address) { std::memcpy(manager + kUiStateCurrent, &address, 4); }

    void SetName(const char* text, size_t n) {
        uint8_t* s = state + kUiStateName;
        const uint32_t start = Addr(s);
        const uint32_t end = start + static_cast<uint32_t>(n);
        const uint32_t inlineMark = start + 0x10;

        std::memset(s, 0, 0x18);
        std::memcpy(s, text, n);
        std::memcpy(s + 0x10, &end, 4);
        std::memcpy(s + 0x14, &inlineMark, 4);
    }

    uintptr_t Global() const { return reinterpret_cast<uintptr_t>(&global); }
};
}  // namespace

TEST(uistate_reads_the_current_state_name) {
    UiChain ui;
    char out[32] = "x";

    ui.SetName("MainMenu", 8);

    CHECK(RsxrUi_ReadState(ui.Global(), out, sizeof out));
    CHECK(std::strcmp(out, "MainMenu") == 0);
}

TEST(uistate_rejects_a_name_that_does_not_fit_the_buffer) {
    UiChain ui;
    char out[8] = "x";

    ui.SetName("MainMenu", 8);

    CHECK(!RsxrUi_ReadState(ui.Global(), out, sizeof out));
    CHECK_EQ(out[0], 0);
}

TEST(uistate_rejects_a_missing_manager_or_state) {
    UiChain ui;
    char out[32] = "x";

    ui.SetName("Tuner", 5);
    ui.SetState(0);

    CHECK(!RsxrUi_ReadState(ui.Global(), out, sizeof out));
    CHECK_EQ(out[0], 0);
    ui.global = 0;
    CHECK(!RsxrUi_ReadState(ui.Global(), out, sizeof out));
    CHECK(!RsxrUi_ReadState(0, out, sizeof out));
}

TEST(uistate_rejects_empty_and_unprintable_names) {
    UiChain ui;
    char out[32] = "x";

    ui.SetName("", 0);

    CHECK(!RsxrUi_ReadState(ui.Global(), out, sizeof out));
    ui.SetName("Tu\x01ner", 6);
    CHECK(!RsxrUi_ReadState(ui.Global(), out, sizeof out));
    CHECK_EQ(out[0], 0);
}

TEST(uistate_rejects_a_missing_output_buffer) {
    UiChain ui;
    char out[4] = "abc";

    ui.SetName("Tuner", 5);

    CHECK(!RsxrUi_ReadState(ui.Global(), nullptr, 16));
    CHECK(!RsxrUi_ReadState(ui.Global(), out, 0));
    CHECK_EQ(out[0], 'a');
}
