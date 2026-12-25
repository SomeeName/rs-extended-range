#include "model/notices.h"
#include "model/groups.h"
#include <cstdio>
#include <cstring>

namespace {
constexpr const char* kMenuState = "MainMenu";
// The window's top-right corner as fractions of the back buffer, below the menu's top-right icons, which end at
// about 14% of the height. The game scales its menu with the height, so this holds at other resolutions.
constexpr float kPlaceRight = 0.96f, kPlaceTop = 0.16f;
constexpr float kPivotRight = 1.0f, kPivotTop = 0.0f;
constexpr const char* kVerifyAndRestart = "Verify the game files in Steam, then restart the PC. If this stays, send "
                                          "rsxr.log (next to Rocksmith2014.exe) with your report.";

RsxrNoticeSource g_sources[kRsxrNoticeSourceMax];
int g_sourceCount;

// Developer switches a player cannot act on.
bool PlayerFacing(RsxrFeature f) {
    return f != RsxrFeature::Core && f != RsxrFeature::Private && f != RsxrFeature::Diag;
}
}  // namespace

bool RsxrNotice_Add(RsxrNoticeList& list, const char* text, const char* action) {
    if (list.count >= kRsxrNoticeMax) {
        return false;
    }

    RsxrNotice& n = list.items[list.count++];

    std::snprintf(n.text, sizeof n.text, "%s", text ? text : "");
    std::snprintf(n.action, sizeof n.action, "%s", action ? action : "");

    return true;
}

void RsxrNotice_FromStart(const RsxrStartStatus& start, bool buildKnown, RsxrNoticeList& list) {
    if (start.state != RsxrStartState::Failed) {
        return;
    }

    if (!buildKnown) {
        RsxrNotice_Add(list, "RS Extended Range is off: this version of Rocksmith 2014 is not supported.",
                       "Learn & Play and the September 2022 build are supported. Verify the game files in Steam, or "
                       "update RS Extended Range.");
        return;
    }

    char text[kRsxrNoticeTextCap];

    std::snprintf(text, sizeof text, "RS Extended Range could not start, so the game runs without it. Reason: %s.",
                  start.error[0] ? start.error : "see rsxr.log");
    RsxrNotice_Add(list, text, kVerifyAndRestart);
}

void RsxrNotice_FromExeCheck(const RsxrExeCheckStatus& exe, bool problems, RsxrNoticeList& list) {
    if (!problems || !exe.done || !exe.known || exe.matches) {
        return;
    }

    RsxrNotice_Add(list, "The Rocksmith 2014 exe is not the one Steam installs: it is changed or damaged.",
                   kVerifyAndRestart);
}

void RsxrNotice_FromFeatures(const RsxrStartStatus& start, const bool* off, int count, RsxrNoticeList& list) {
    if (start.state != RsxrStartState::Patched || !off) {
        return;
    }

    char names[kRsxrNoticeTextCap] = {};
    size_t used = 0;

    for (int i = 0; i < count && i < int(RsxrFeature::Count); ++i) {
        const RsxrFeature f = RsxrFeature(i);

        if (!off[i] || !PlayerFacing(f)) {
            continue;
        }

        const int n = std::snprintf(names + used, sizeof names - used, "%s%s", used ? ", " : "", Rsxr_FeatureName(f));

        used = n < 0 ? used : (used + size_t(n) < sizeof names ? used + size_t(n) : sizeof names - 1);
    }

    if (!used) {
        return;
    }

    char text[kRsxrNoticeTextCap];

    std::snprintf(text, sizeof text,
                  "Some RS Extended Range features are off because the game code they need was "
                  "not found: %s.",
                  names);
    RsxrNotice_Add(list, text, kVerifyAndRestart);
}

bool RsxrNotice_AddSource(RsxrNoticeSource source) {
    if (!source) {
        return false;
    }

    for (int i = 0; i < g_sourceCount; ++i) {
        if (g_sources[i] == source) {
            return true;
        }
    }

    if (g_sourceCount >= kRsxrNoticeSourceMax) {
        return false;
    }

    g_sources[g_sourceCount++] = source;

    return true;
}

void RsxrNotice_Collect(RsxrNoticeList& list) {
    list.count = 0;

    for (int i = 0; i < g_sourceCount; ++i) {
        g_sources[i](list);
    }
}

void RsxrNotice_ClearSourcesForTests() {
    g_sourceCount = 0;
}

bool RsxrNotice_IsMenuState(const char* uiState) {
    return uiState && std::strcmp(uiState, kMenuState) == 0;
}

bool RsxrNotice_Step(RsxrNoticeShow& show, const RsxrNoticeFrame& frame) {
    if (show.phase == RsxrNoticePhase::Waiting) {
        if (!frame.ready || !frame.inMenu) {
            return false;
        }

        show.phase = frame.count > 0 ? RsxrNoticePhase::Showing : RsxrNoticePhase::Done;
    }

    if (show.phase == RsxrNoticePhase::Done) {
        return false;
    }

    if (frame.dismiss) {
        show.phase = RsxrNoticePhase::Done;
        return false;
    }

    if (!frame.inMenu) {
        show.counting = false;  // paused until the player is back in the menu
        return false;
    }

    if (show.counting) {
        show.shownMs += frame.now - show.lastTick;
    }

    show.lastTick = frame.now;
    show.counting = true;

    if (show.shownMs >= show.limitMs) {
        show.phase = RsxrNoticePhase::Done;
        return false;
    }

    return true;
}

RsxrNoticeRoute RsxrNotice_Route(bool overlayOn, bool noticesOn, bool resolved) {
    if (!overlayOn) {
        return RsxrNoticeRoute::LogOnly;
    }

    if (resolved) {
        return RsxrNoticeRoute::GameDevice;
    }

    return noticesOn ? RsxrNoticeRoute::DeviceScan : RsxrNoticeRoute::LogOnly;
}

RsxrNoticePlace RsxrNotice_Place(float width, float height) {
    return {width * kPlaceRight, height * kPlaceTop, kPivotRight, kPivotTop};
}
