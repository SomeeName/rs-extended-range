#pragma once
#include <windows.h>
#include <string>

struct RsxrOverlayUi {
    const wchar_t* iniPath = L"";
    int hotkey = 0;
    HWND hwnd = nullptr;
    unsigned long renderTid = 0, wndTid = 0;
    float appliedScale = -1.0f;
    int mainRequest = -1;  // main bar tab to select next frame, a player tab or Advanced
    int tabRequest = -1;   // technical tab inside Advanced
    std::string saveResult;
    bool logFollow = true;
};

// Handles "o tab <name>". Technical tabs like status, colour, neck or log open Advanced. Player tabs use their
// label in lower case with '-' for spaces, and "player-<name>" always means the player tab. False if unknown.
bool RsxrOverlayUi_RequestTab(RsxrOverlayUi& ui, const char* name);
// Saves the settings and logs the result with `source`. Returns the keys written, negative on a write error.
int RsxrOverlayUi_SaveSettings(const wchar_t* iniPath, const char* source);
void RsxrOverlayUi_Draw(RsxrOverlayUi& ui, bool* open);
