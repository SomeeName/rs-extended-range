#include "overlay/notice.h"
#include "imgui.h"
#include "model/notices.h"
#include "model/status.h"
#include "model/uistate.h"
#include "overlay/hotkey.h"
#include "platform/log.h"
#include <windows.h>
#include <algorithm>

namespace {
constexpr float kWidthLines = 40.0f, kBackgroundAlpha = 0.85f;
// Keeps the notice clear of the main menu entries, which long translations stretch past the screen middle.
constexpr float kMaxWidthShare = 0.36f;
constexpr size_t kUiNameCap = 64;
const ImVec4 kTitleColour{1.0f, 0.8f, 0.3f, 1.0f};

bool g_on;
bool g_anywhere;  // no UI state: every screen counts as the menu
bool g_visible;
RsxrNoticeShow g_show;
RsxrNoticeList g_list;

void LogPhase(RsxrNoticePhase before) {
    if (before == g_show.phase) {
        return;
    }

    if (g_show.phase == RsxrNoticePhase::Showing) {
        RsxrLog("overlay: %d notice%s shown in the main menu", g_list.count, g_list.count == 1 ? "" : "s");
    } else if (before == RsxrNoticePhase::Showing) {
        RsxrLog("overlay: notices hidden (%s)", g_show.shownMs >= g_show.limitMs ? "time" : "hotkey");
    }
}
}  // namespace

void RsxrOverlayNotice_Configure(bool on) {
    g_on = on;
}

void RsxrOverlayNotice_SetAnywhere() {
    g_anywhere = true;
    g_show.limitMs = kRsxrNoticeAnywhereShowMs;
}

bool RsxrOverlayNotice_Update(bool dismiss) {
    g_visible = false;
    if (!g_on || g_show.phase == RsxrNoticePhase::Done) {
        return false;
    }

    char ui[kUiNameCap];
    RsxrNoticeFrame frame;

    frame.inMenu = g_anywhere || (RsxrUi_ReadState(kUiStateGlobal, ui, sizeof ui) && RsxrNotice_IsMenuState(ui));
    frame.ready = RsxrStatus_Start().state != RsxrStartState::Starting;
    frame.dismiss = dismiss;
    frame.now = GetTickCount();
    if (g_show.phase == RsxrNoticePhase::Waiting && frame.ready && frame.inMenu) {
        RsxrNotice_Collect(g_list);
    }
    frame.count = g_list.count;

    const RsxrNoticePhase before = g_show.phase;

    g_visible = RsxrNotice_Step(g_show, frame);
    LogPhase(before);

    return g_visible;
}

bool RsxrOverlayNotice_Visible() {
    return g_visible;
}

void RsxrOverlayNotice_Draw(int hotkey) {
    const float f = ImGui::GetFontSize();
    const ImGuiViewport* vp = ImGui::GetMainViewport();
    constexpr ImGuiWindowFlags kFlags = ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoInputs |
                                        ImGuiWindowFlags_NoNav | ImGuiWindowFlags_NoFocusOnAppearing |
                                        ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_AlwaysAutoResize;

    const RsxrNoticePlace at = RsxrNotice_Place(vp->Size.x, vp->Size.y);
    const float width = std::min(f * kWidthLines, vp->Size.x * kMaxWidthShare);

    ImGui::SetNextWindowPos(ImVec2(vp->Pos.x + at.x, vp->Pos.y + at.y), ImGuiCond_Always, ImVec2(at.pivotX, at.pivotY));
    ImGui::SetNextWindowSizeConstraints(ImVec2(0, 0), ImVec2(width, vp->Size.y));
    ImGui::SetNextWindowBgAlpha(kBackgroundAlpha);

    if (!ImGui::Begin("###rsxrnotice", nullptr, kFlags)) {
        ImGui::End();
        return;
    }

    ImGui::PushTextWrapPos(width);

    for (int i = 0; i < g_list.count; ++i) {
        if (i) {
            ImGui::Separator();
        }
        ImGui::TextColored(kTitleColour, "%s", g_list.items[i].text);
        ImGui::TextUnformatted(g_list.items[i].action);
    }

    char key[16];

    ImGui::TextDisabled("%s hides this message.", RsxrHotkey_Name(hotkey, key, sizeof key));
    ImGui::PopTextWrapPos();
    ImGui::End();
}
