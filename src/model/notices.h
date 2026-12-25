#pragma once
#include "model/status.h"
#include <cstdint>

// Startup notices the overlay shows once in the main menu when the mod does not fully work.

constexpr int kRsxrNoticeMax = 4;
constexpr int kRsxrNoticeTextCap = 192;

struct RsxrNotice {
    char text[kRsxrNoticeTextCap];
    char action[kRsxrNoticeTextCap];
};

struct RsxrNoticeList {
    RsxrNotice items[kRsxrNoticeMax];
    int count = 0;
};

// Appends a notice and returns false when the list is full. Long texts are cut.
bool RsxrNotice_Add(RsxrNoticeList& list, const char* text, const char* action);

// One notice when the start failed. buildKnown is false when the PE checksum matched no supported build.
void RsxrNotice_FromStart(const RsxrStartStatus& start, bool buildKnown, RsxrNoticeList& list);

// Shown only together with other problems, otherwise the exe mismatch goes to rsxr.log only.
void RsxrNotice_FromExeCheck(const RsxrExeCheckStatus& exe, bool problems, RsxrNoticeList& list);

// Only after a successful start, and without the core and developer-only groups.
void RsxrNotice_FromFeatures(const RsxrStartStatus& start, const bool* off, int count, RsxrNoticeList& list);

// Register sources before the overlay can draw.
using RsxrNoticeSource = void (*)(RsxrNoticeList& list);
constexpr int kRsxrNoticeSourceMax = 8;

bool RsxrNotice_AddSource(RsxrNoticeSource source);  // a source added twice runs once
void RsxrNotice_Collect(RsxrNoticeList& list);
void RsxrNotice_ClearSourcesForTests();

bool RsxrNotice_IsMenuState(const char* uiState);

// Shown in the main menu for kRsxrNoticeShowMs or until dismissed. Without the game's UI state they show on every
// screen for longer, because the intro comes before the menu.
constexpr uint32_t kRsxrNoticeShowMs = 20000;
constexpr uint32_t kRsxrNoticeAnywhereShowMs = 60000;

enum class RsxrNoticeRoute : uint8_t {
    LogOnly,
    GameDevice,  // the hotkey opens the menu, whether notices are on or not
    DeviceScan,  // no resolve, so the device is found without game code and only notices are drawn
};

RsxrNoticeRoute RsxrNotice_Route(bool overlayOn, bool noticesOn, bool resolved);

// Top right, below the main menu's corner icons, so it covers no menu entry.
struct RsxrNoticePlace {
    float x, y, pivotX, pivotY;
};

RsxrNoticePlace RsxrNotice_Place(float width, float height);

enum class RsxrNoticePhase : uint8_t { Waiting, Showing, Done };

struct RsxrNoticeShow {
    RsxrNoticePhase phase = RsxrNoticePhase::Waiting;
    uint32_t shownMs = 0;
    uint32_t lastTick = 0;
    bool counting = false;  // lastTick is valid
    uint32_t limitMs = kRsxrNoticeShowMs;
};

struct RsxrNoticeFrame {
    bool ready = false;
    int count = 0;  // the caller collects while Waiting in the menu
    bool inMenu = false;
    bool dismiss = false;
    uint32_t now = 0;  // GetTickCount, wrap-safe
};

bool RsxrNotice_Step(RsxrNoticeShow& show, const RsxrNoticeFrame& frame);
