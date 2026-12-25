#include "test.h"
#include <windows.h>
#define DIRECTINPUT_VERSION 0x0800
#include "dinput_pipe.h"
#include "dinput_wrap.h"
#include <algorithm>
#include <dinput.h>
#include <iterator>
#include <string>
#include <vector>

namespace {
volatile LONG g_createCalls = 0;

HRESULT WINAPI CreateFixture(void* di, REFGUID, void**, LPUNKNOWN) {
    RsxrDinput_Wrap(di);  // forwarding must hold no installation lock
    InterlockedIncrement(&g_createCalls);

    return E_FAIL;
}
}  // namespace

TEST(dinput_concurrent_installation_preserves_original_forwarding) {
    static void* vt[4] = {nullptr, nullptr, nullptr, reinterpret_cast<void*>(&CreateFixture)};
    void** object = vt;
    const HANDLE start = rsxrtest::Must(CreateEventW(nullptr, TRUE, FALSE, nullptr), "CreateEvent");

    struct Work {
        HANDLE start;
        void*** object;
    } work{start, &object};

    HANDLE threads[16];
    const LPTHREAD_START_ROUTINE run = [](LPVOID p) -> DWORD {
        const auto& w = *static_cast<Work*>(p);
        if (WaitForSingleObject(w.start, 10000) != WAIT_OBJECT_0) {
            return 1;
        }

        RsxrDinput_Wrap(w.object);
        const auto create = reinterpret_cast<HRESULT(WINAPI*)(void*, REFGUID, void**, LPUNKNOWN)>((*w.object)[3]);

        create(w.object, GUID{}, nullptr, nullptr);

        return 0;
    };

    for (HANDLE& t : threads) {
        t = rsxrtest::Must(CreateThread(nullptr, 0, run, &work, 0, nullptr), "CreateThread");
    }

    SetEvent(start);

    if (WaitForMultipleObjects(16, threads, TRUE, 10000) != WAIT_OBJECT_0) {
        std::printf("FATAL: DirectInput installers did not finish\n");
        std::abort();
    }

    for (HANDLE t : threads) {
        CloseHandle(t);
    }

    CloseHandle(start);
    CHECK_EQ(g_createCalls, 16);
}

TEST(dinput_background_holds_keyboard_and_mouse_to_foreground) {
    const DWORD kb = DI8DEVTYPE_KEYBOARD | (DI8DEVTYPEKEYBOARD_PCENH << 8);

    CHECK_EQ(RsxrDinput_CoopFlags(kb, DISCL_BACKGROUND | DISCL_NONEXCLUSIVE, true),
             DWORD(DISCL_FOREGROUND | DISCL_NONEXCLUSIVE));
    CHECK_EQ(RsxrDinput_CoopFlags(DI8DEVTYPE_MOUSE, DISCL_BACKGROUND | DISCL_EXCLUSIVE, true),
             DWORD(DISCL_FOREGROUND | DISCL_EXCLUSIVE));
    CHECK_EQ(RsxrDinput_CoopFlags(kb, DISCL_FOREGROUND | DISCL_NONEXCLUSIVE, true),
             DWORD(DISCL_FOREGROUND | DISCL_NONEXCLUSIVE));
}

TEST(dinput_leaves_gamepads_and_non_background_mode_stock) {
    CHECK_EQ(RsxrDinput_CoopFlags(DI8DEVTYPE_GAMEPAD, DISCL_BACKGROUND | DISCL_NONEXCLUSIVE, true),
             DWORD(DISCL_BACKGROUND | DISCL_NONEXCLUSIVE));
    CHECK_EQ(RsxrDinput_CoopFlags(DI8DEVTYPE_KEYBOARD, DISCL_BACKGROUND | DISCL_NONEXCLUSIVE, false),
             DWORD(DISCL_BACKGROUND | DISCL_NONEXCLUSIVE));
}

TEST(dinput_parse_key_line_accepts_down_and_up) {
    uint8_t dik = 0;
    bool down = false;

    CHECK(RsxrDinput_ParseKeyLine("k 1E 1", &dik, &down) && dik == 0x1E && down);
    CHECK(RsxrDinput_ParseKeyLine("k 2c 0", &dik, &down) && dik == 0x2C && !down);
}

TEST(dinput_parse_key_line_rejects_bad_lines) {
    uint8_t dik = 7;
    bool down = true;

    CHECK(!RsxrDinput_ParseKeyLine("", &dik, &down));
    CHECK(!RsxrDinput_ParseKeyLine("k 0 1", &dik, &down));
    CHECK(!RsxrDinput_ParseKeyLine("k 100 1", &dik, &down));
    CHECK(!RsxrDinput_ParseKeyLine("k 1E 2", &dik, &down));
    CHECK(!RsxrDinput_ParseKeyLine("k 1E 1 x", &dik, &down));
    CHECK(!RsxrDinput_ParseKeyLine("x 1E 1", &dik, &down));
    CHECK(!RsxrDinput_ParseKeyLine(nullptr, &dik, &down));
    CHECK(dik == 7 && down);
}

TEST(dinput_parse_key_line_rejects_integer_overflow) {
    uint8_t dik = 7;
    bool down = true;

    CHECK(!RsxrDinput_ParseKeyLine("k 100000001 1", &dik, &down));
    CHECK(!RsxrDinput_ParseKeyLine("k 1E 4294967296", &dik, &down));
    CHECK(!RsxrDinput_ParseKeyLine("k 1E 4294967297", &dik, &down));
    CHECK(!RsxrDinput_ParseKeyLine("k 100000000000000000000000000000001 1", &dik, &down));
    CHECK(dik == 7 && down);
}

TEST(dinput_mask_mouse_keeps_movement_and_clears_wheel_and_buttons) {
    DIMOUSESTATE2 s{};

    s.lX = 5;
    s.lY = -3;
    s.lZ = 120;
    s.rgbButtons[0] = 0x80;
    s.rgbButtons[7] = 0x80;
    RsxrDinput_MaskMouseState(&s, sizeof s);
    CHECK(s.lX == 5 && s.lY == -3 && s.lZ == 0);
    CHECK(s.rgbButtons[0] == 0 && s.rgbButtons[7] == 0);

    DIMOUSESTATE v1{};

    v1.rgbButtons[1] = 0x80;
    RsxrDinput_MaskMouseState(&v1, sizeof v1);
    CHECK(v1.rgbButtons[1] == 0);
    RsxrDinput_MaskMouseState(nullptr, sizeof v1);
}

TEST(dinput_overlay_drops_presses_and_the_wheel_only) {
    struct Case {
        bool mouse;
        DWORD ofs, data;
        bool passes;
    };

    constexpr DWORD kKey7 = 0x08;  // DIK_7, the same offset as DIMOFS_Z
    const Case cases[] = {
        {true, DIMOFS_X, 0x80, true},        {true, DIMOFS_Y, 5, true},           {true, DIMOFS_Z, 120, false},
        {true, DIMOFS_Z, 0, false},          {true, DIMOFS_BUTTON0, 0x80, false}, {true, DIMOFS_BUTTON0, 0, true},
        {true, DIMOFS_BUTTON7, 0x80, false}, {false, kKey7, 0x80, false},         {false, kKey7, 0, true},
    };

    for (const Case& c : cases) {
        DIDEVICEOBJECTDATA event{};

        event.dwOfs = c.ofs;
        event.dwData = c.data;
        CHECK_EQ(RsxrDinput_PassesOverlay(c.mouse, event), c.passes);
    }
}

namespace {
// Three events: A down, A up, B down.
void QueueThreeKeys() {
    RsxrDinputPipe_ReadEvents(nullptr, 0, 0, false);
    RsxrDinputPipe_Push(0x1E, true);
    RsxrDinputPipe_Push(0x1E, false);
    RsxrDinputPipe_Push(0x30, true);
}
}  // namespace

TEST(dinput_injected_events_are_appended_up_to_the_capacity) {
    DIDEVICEOBJECTDATA out[4] = {};

    QueueThreeKeys();
    out[0].dwOfs = 0x10;  // an event of the real keyboard
    CHECK_EQ(RsxrDinputPipe_ReadEvents(out, 1, 3, false), DWORD(3));
    CHECK_EQ(out[0].dwOfs, DWORD(0x10));
    CHECK(out[1].dwOfs == 0x1E && out[1].dwData == 0x80);
    CHECK(out[2].dwOfs == 0x1E && out[2].dwData == 0);
    CHECK_EQ(out[2].dwSequence, out[1].dwSequence + 1);
    CHECK_EQ(out[3].dwOfs, DWORD(0));

    // The one that did not fit comes with the next read.
    CHECK_EQ(RsxrDinputPipe_ReadEvents(out, 0, 4, false), DWORD(1));
    CHECK(out[0].dwOfs == 0x30 && out[0].dwData == 0x80);
    CHECK_EQ(RsxrDinputPipe_ReadEvents(out, 0, 4, false), DWORD(0));
    RsxrDinputPipe_Push(0x30, false);
    RsxrDinputPipe_ReadEvents(nullptr, 0, 0, false);
}

TEST(dinput_injected_events_stay_queued_after_a_peek) {
    DIDEVICEOBJECTDATA out[4] = {};

    QueueThreeKeys();
    CHECK_EQ(RsxrDinputPipe_ReadEvents(out, 0, 2, true), DWORD(2));
    CHECK_EQ(RsxrDinputPipe_ReadEvents(nullptr, 0, 0, true), DWORD(3));   // counts all of them
    CHECK_EQ(RsxrDinputPipe_ReadEvents(nullptr, 1, 0, false), DWORD(4));  // and flushes them
    CHECK_EQ(RsxrDinputPipe_ReadEvents(out, 0, 4, true), DWORD(0));
    RsxrDinputPipe_Push(0x30, false);
    RsxrDinputPipe_ReadEvents(nullptr, 0, 0, false);
}

TEST(dinput_injected_keys_are_added_to_the_state) {
    uint8_t keys[256] = {};

    keys[0x10] = 0x80;
    RsxrDinputPipe_Push(0x1E, true);
    RsxrDinputPipe_Push(0x30, true);
    RsxrDinputPipe_OrKeys(keys, 0x30);  // a shorter buffer ends before key 0x30
    CHECK(keys[0x10] == 0x80 && keys[0x1E] == 0x80 && keys[0x30] == 0);
    RsxrDinputPipe_Push(0x1E, false);
    RsxrDinputPipe_Push(0x30, false);
    std::fill(std::begin(keys), std::end(keys), uint8_t(0));
    RsxrDinputPipe_OrKeys(keys, sizeof keys);
    CHECK(keys[0x1E] == 0 && keys[0x30] == 0);
    RsxrDinputPipe_ReadEvents(nullptr, 0, 0, false);
}

// A pipe line longer than the buffer is passed on in parts, and the byte that did not fit starts the next part.
// '\r' is dropped and '\n' ends a line.
TEST(dinput_pipe_lines_keep_the_byte_after_an_overflow) {
    RsxrPipeLineSplitter lines;
    std::vector<std::string> got;
    const auto collect = [&](const char* line) {
        got.emplace_back(line);
    };
    const std::string longLine = "o " + std::string(397, 'x');
    const std::string input = longLine + "Z\r\nk 1E 1\n";

    lines.Feed(input.data(), 2, collect);  // a line may arrive in several reads
    lines.Feed(input.data() + 2, input.size() - 2, collect);
    CHECK_EQ(got.size(), size_t(3));
    CHECK(got[0] == longLine);
    CHECK(got[1] == "Z");
    CHECK(got[2] == "k 1E 1");
}
