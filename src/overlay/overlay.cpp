#include "overlay/overlay.h"
#include "backends/imgui_impl_dx9.h"
#include "backends/imgui_impl_win32.h"
#include "d3d/present.h"
#include "features/arrangements/arrangements.h"
#include "features/extras/extras.h"
#include "imgui.h"
#include "overlay/capture.h"
#include "overlay/hotkey.h"
#include "overlay/notice.h"
#include "overlay/overlaycmd.h"
#include "overlay/ui.h"
#include "platform/config.h"
#include "platform/log.h"
#include "platform/settings.h"
#include "platform/xinputmodule.h"
#include <cstring>
#include <cwchar>
#include <d3d9.h>
#include <string>

extern IMGUI_IMPL_API LRESULT ImGui_ImplWin32_WndProcHandler(HWND hWnd, UINT msg, WPARAM wParam, LPARAM lParam);

namespace {
wchar_t g_ini[MAX_PATH];
bool g_enabled;
bool g_noticeOnly;  // the menu never opens and nothing of the game is read
int g_hotkey = VK_F9;
volatile LONG g_visible;
volatile LONG g_faulted;  // set once the callback guard disabled the overlay
volatile LONG g_toggles;  // hotkey presses not yet handled by the render thread
DWORD g_renderTid, g_wndTid;
HWND g_hwnd;
WNDPROC g_prevProc;
bool g_wndTried;
bool g_imgui;
bool g_imguiFailed;
bool g_deviceObjects;  // ImGui may hold D3D objects
RsxrOverlayUi g_ui;

// Window messages for ImGui, replayed in Present when the window thread is not the render thread.
struct Msg {
    UINT m;
    WPARAM w;
    LPARAM l;
};

constexpr unsigned kMsgCap = 256;
Msg g_msgs[kMsgCap];
unsigned g_msgCount;
SRWLOCK g_msgLock = SRWLOCK_INIT;

bool IsMouseMsg(UINT m) {
    return (m >= WM_MOUSEFIRST && m <= WM_MOUSELAST) || m == WM_MOUSELEAVE;
}

bool IsKeyMsg(UINT m) {
    return m == WM_KEYDOWN || m == WM_KEYUP || m == WM_SYSKEYDOWN || m == WM_SYSKEYUP || m == WM_CHAR;
}

bool ForImGui(UINT m) {
    return IsMouseMsg(m) || IsKeyMsg(m) || m == WM_SETFOCUS || m == WM_KILLFOCUS;
}

void SetVisible(bool on, const char* by) {
    if (on && g_noticeOnly) {
        return;  // the overlay's tabs read game state that an unknown build does not have
    }

    const LONG want = on ? 1 : 0;

    if (InterlockedExchange(&g_visible, want) == want) {
        return;
    }

    if (!on) {
        RsxrOverlay_SetCapture(false, false);
        // Drop queued input and release held keys, whose up messages never reach ImGui while hidden.
        AcquireSRWLockExclusive(&g_msgLock);
        g_msgCount = 0;
        ReleaseSRWLockExclusive(&g_msgLock);

        if (g_imgui) {
            ImGui::GetIO().ClearEventsQueue();
            ImGui::GetIO().ClearInputKeys();
            ImGui::GetIO().ClearInputMouse();
        }
    }

    RsxrLog("overlay: %s (%s)", on ? "shown" : "hidden", by);
}

// Window thread only. The hotkey's WM_KEYDOWN was swallowed, so its WM_CHAR is too. A hotkey without a WM_CHAR,
// like an F key, is cleared at key-up so a later lone WM_CHAR from IME or Alt codes gets through.
bool g_hotkeyChar;

LRESULT PassToGame(HWND h, UINT m, WPARAM w, LPARAM l) {
    if (m == WM_KEYDOWN && !(l & (1 << 30))) {
        RsxrArr_KeyDown(unsigned(w));  // only keys the overlay passed through may page arrangements
    }

    return CallWindowProcW(g_prevProc, h, m, w, l);
}

void OnFault() {
    InterlockedExchange(&g_faulted, 1);
    InterlockedExchange(&g_visible, 0);
    RsxrOverlay_SetCapture(false, false);
    // No ImGui calls or message-queue lock: the fault may have left that state incomplete.
}

LRESULT CALLBACK WndProc(HWND h, UINT m, WPARAM w, LPARAM l) {
    if (g_faulted) {
        return PassToGame(h, m, w, l);
    }

    if (m == WM_CHAR || m == WM_SYSCHAR) {
        if (g_hotkeyChar) {
            g_hotkeyChar = false;
            return 0;
        }
    } else if (m == WM_KEYDOWN || m == WM_SYSKEYDOWN) {
        g_hotkeyChar = int(w) == g_hotkey;
    } else if (m == WM_KEYUP || m == WM_SYSKEYUP) {
        g_hotkeyChar = false;
    }

    if ((m == WM_KEYDOWN || m == WM_SYSKEYDOWN) && int(w) == g_hotkey) {
        if (!(l & (1 << 30))) {
            InterlockedIncrement(&g_toggles);
        }
        return 0;
    }

    if ((m == WM_KEYUP || m == WM_SYSKEYUP) && int(w) == g_hotkey) {
        return 0;
    }

    if (g_visible && g_imgui && ForImGui(m)) {
        if (GetCurrentThreadId() == g_renderTid) {
            ImGui_ImplWin32_WndProcHandler(h, m, w, l);
        } else {
            AcquireSRWLockExclusive(&g_msgLock);
            if (g_visible && !g_faulted && g_msgCount < kMsgCap) {
                g_msgs[g_msgCount++] = {m, w, l};
            }
            ReleaseSRWLockExclusive(&g_msgLock);
        }

        if (IsMouseMsg(m) && m != WM_MOUSEMOVE && RsxrOverlay_WantsMouse()) {
            return 0;
        }
        if (IsKeyMsg(m) && RsxrOverlay_WantsKeys()) {
            return 0;
        }
    }

    return PassToGame(h, m, w, l);
}

void HookWindow(IDirect3DDevice9* dev) {
    g_wndTried = true;
    D3DDEVICE_CREATION_PARAMETERS cp{};
    HWND h = SUCCEEDED(dev->GetCreationParameters(&cp)) ? cp.hFocusWindow : nullptr;

    if (!h || !IsWindow(h)) {
        RsxrLog("overlay: no focus window in the device's creation parameters - no hotkey, no input");
        return;
    }

    g_hwnd = h;
    g_wndTid = GetWindowThreadProcessId(h, nullptr);
    // g_prevProc must be valid before WndProc is installed: the window thread may call it at once.
    g_prevProc = reinterpret_cast<WNDPROC>(GetWindowLongPtrW(h, GWLP_WNDPROC));
    const auto prev =
        reinterpret_cast<WNDPROC>(SetWindowLongPtrW(h, GWLP_WNDPROC, reinterpret_cast<LONG_PTR>(&WndProc)));
    const DWORD err = prev ? 0 : GetLastError();  // before the log line below can change it

    if (prev) {
        g_prevProc = prev;  // someone subclassed in between
    }
    RsxrLog("overlay: window %p subclassed (previous procedure %p%s); window thread %lu, render thread %lu%s",
            static_cast<void*>(h), reinterpret_cast<void*>(g_prevProc),
            Rsxr_XinputModuleLoaded() ? ", RSMods present" : "", g_wndTid, g_renderTid,
            g_wndTid == g_renderTid ? " (same)" : " (different: messages are replayed on the render thread)");
    if (!prev) {
        RsxrLog("overlay: SetWindowLongPtrW failed (%lu) - no hotkey, no input", err);
    }
}

bool InitImGui(IDirect3DDevice9* dev) {
    if (g_imguiFailed) {
        return false;
    }

    IMGUI_CHECKVERSION();
    ImGui::CreateContext();
    ImGuiIO& io = ImGui::GetIO();

    io.IniFilename = nullptr;
    io.LogFilename = nullptr;
    // Never set the game's cursor shape from the render thread. Our own cursor is drawn while the window is focused.
    io.ConfigFlags |= ImGuiConfigFlags_NoMouseCursorChange;
    ImGui::StyleColorsDark();
    const bool ok = g_hwnd && ImGui_ImplWin32_Init(g_hwnd) && ImGui_ImplDX9_Init(dev);

    if (!ok) {
        g_imguiFailed = true;
        RsxrLog("overlay: ImGui init failed (window %p) - overlay off", static_cast<void*>(g_hwnd));
        return false;
    }

    g_imgui = true;
    // Fixed from here on: Configure, the first Present and HookWindow all ran before this.
    g_ui.iniPath = g_ini;
    g_ui.hotkey = g_hotkey;
    g_ui.hwnd = g_hwnd;
    g_ui.renderTid = g_renderTid;
    g_ui.wndTid = g_wndTid;
    RsxrLog("overlay: Dear ImGui %s ready (own context, no imgui.ini)", IMGUI_VERSION);

    return true;
}

void ApplyScale() {
    float s = RsxrSet_Float("overlay.scale");

    if (s > 0.0f && s < 0.5f) {
        s = 0.5f;  // dragging the slider off "Automatic" must not make the menu unreadable
    }

    if (s <= 0.0f) {
        RECT r{};

        GetClientRect(g_hwnd, &r);
        s = float(r.bottom - r.top) / 720.0f;
        s = s < 1.0f ? 1.0f : s > 3.0f ? 3.0f : s;
    }

    if (s == g_ui.appliedScale) {
        return;
    }

    ImGuiStyle& st = ImGui::GetStyle();

    st = ImGuiStyle();
    ImGui::StyleColorsDark(&st);
    st.WindowRounding = 4.0f;
    st.Colors[ImGuiCol_WindowBg].w = 0.93f;
    st.ScaleAllSizes(s);
    st.FontScaleMain = s;
    g_ui.appliedScale = s;
}

void RunCommand(const RsxrCmd& c) {
    switch (c.kind) {
        case RsxrCmdKind::Toggle:
            SetVisible(!g_visible, "pipe");
            RsxrLog("overlay: cmd toggle -> ok");
            break;
        case RsxrCmdKind::Show:
            SetVisible(true, "pipe");
            RsxrLog("overlay: cmd show -> ok");
            break;
        case RsxrCmdKind::Hide:
            SetVisible(false, "pipe");
            RsxrLog("overlay: cmd hide -> ok");
            break;
        case RsxrCmdKind::Tab: {
            const bool ok = RsxrOverlayUi_RequestTab(g_ui, c.key.c_str());

            RsxrLog("overlay: cmd tab %s -> %s", c.key.c_str(), ok ? "ok" : "unknown tab");
            break;
        }
        case RsxrCmdKind::Set: {
            const RsxrSetResult r = RsxrSet_SetText(c.key.c_str(), c.value.c_str());
            const int i = RsxrSet_Find(c.key.c_str());

            RsxrLog("overlay: cmd set %s %s -> %s%s%s", c.key.c_str(), c.value.c_str(), RsxrSet_ResultName(r),
                    i >= 0 ? ", now " : "", i >= 0 ? RsxrSet_Format(i, RsxrSet_State(i).value).c_str() : "");
            break;
        }
        case RsxrCmdKind::Save:
            RsxrOverlayUi_SaveSettings(g_ini, "cmd");
            break;
        case RsxrCmdKind::Status:
            RsxrLog("overlay: cmd status -> visible=%d frames=%lu faults=%lu imgui=%d dirty=%d window=%p",
                    int(g_visible), RsxrPresent_Frames(), RsxrPresent_Faults(), int(g_imgui), RsxrSet_DirtyCount(),
                    static_cast<void*>(g_hwnd));
            break;
    }
}

void ReplayMessages() {
    Msg local[kMsgCap];
    unsigned n = 0;

    AcquireSRWLockExclusive(&g_msgLock);
    n = g_msgCount;
    std::memcpy(local, g_msgs, n * sizeof(Msg));
    g_msgCount = 0;
    ReleaseSRWLockExclusive(&g_msgLock);

    // Known limit: the backend reads Ctrl/Shift/Alt with GetKeyState on this thread, not from the message.
    for (unsigned i = 0; i < n; ++i) {
        ImGui_ImplWin32_WndProcHandler(g_hwnd, local[i].m, local[i].w, local[i].l);
    }
}

// A Reset fails while these exist. ImGui creates them again when it draws.
void ReleaseDeviceObjects() {
    if (g_deviceObjects) {
        ImGui_ImplDX9_InvalidateDeviceObjects();
        g_deviceObjects = false;
    }
}

void Draw(IDirect3DDevice9* dev, bool notice) {
    g_deviceObjects = true;
    ApplyScale();
    ReplayMessages();
    ImGuiIO& io = ImGui::GetIO();

    io.MouseDrawCursor = g_visible && GetForegroundWindow() == g_hwnd;
    ImGui_ImplDX9_NewFrame();
    ImGui_ImplWin32_NewFrame();
    ImGui::NewFrame();
    bool open = true;

    if (g_visible) {
        RsxrOverlayUi_Draw(g_ui, &open);
    }
    if (!open) {
        SetVisible(false, "close button");
    }
    if (notice) {
        RsxrOverlayNotice_Draw(g_hotkey);
    }
    ImGui::EndFrame();
    ImGui::Render();
    RsxrOverlay_SetCapture(g_visible && io.WantCaptureMouse, g_visible && io.WantCaptureKeyboard);

    IDirect3DSurface9* back = nullptr;
    IDirect3DSurface9* rt = nullptr;
    IDirect3DSurface9* ds = nullptr;
    D3DVIEWPORT9 vp{};

    dev->GetViewport(&vp);
    dev->GetRenderTarget(0, &rt);
    dev->GetDepthStencilSurface(&ds);  // ImGui needs no depth, and a smaller surface would make the draw invalid
    const bool other = SUCCEEDED(dev->GetBackBuffer(0, 0, D3DBACKBUFFER_TYPE_MONO, &back)) && back && back != rt;

    if (other) {
        dev->SetRenderTarget(0, back);
    }
    if (ds) {
        dev->SetDepthStencilSurface(nullptr);
    }

    if (SUCCEEDED(dev->BeginScene())) {
        ImGui_ImplDX9_RenderDrawData(ImGui::GetDrawData());
        dev->EndScene();  // RSMods' EndScene hook sees a non-game caller and leaves it alone
    }

    if (ds) {
        dev->SetDepthStencilSurface(ds);
    }
    if (other && rt) {
        dev->SetRenderTarget(0, rt);
    }
    dev->SetViewport(&vp);  // SetRenderTarget resets the viewport, the state block restored the rest
    if (back) {
        back->Release();
    }
    if (rt) {
        rt->Release();
    }
    if (ds) {
        ds->Release();
    }
    // The state block bypasses SetStreamSource, so tell RSMods' SetStreamSource hook the stream 0 stride again.
    IDirect3DVertexBuffer9* vb = nullptr;
    UINT off = 0, stride = 0;

    if (SUCCEEDED(dev->GetStreamSource(0, &vb, &off, &stride))) {
        dev->SetStreamSource(0, vb, off, stride);
        if (vb) {
            vb->Release();
        }
    }
}

void OnPresent(IDirect3DDevice9* dev) {
    if (!g_noticeOnly) {
        RsxrVariant_OnFrame();  // [test] force_colourblind, after this frame's draws
    }

    if (!g_renderTid) {
        g_renderTid = GetCurrentThreadId();
        char key[16];

        RsxrLog("overlay: first Present on thread %lu (hotkey %s = VK %02X)", g_renderTid,
                RsxrHotkey_Name(g_hotkey, key, sizeof key), unsigned(g_hotkey));
    }

    if (!g_wndTried) {
        HookWindow(dev);
    }

    bool dismiss = false;

    for (LONG t = InterlockedExchange(&g_toggles, 0); t > 0; --t) {
        if (RsxrOverlayNotice_Visible() && !g_visible && !dismiss) {
            dismiss = true;  // the first press only hides the notices
        } else {
            SetVisible(!g_visible, "hotkey");
        }
    }

    RsxrCmd c;

    while (RsxrCmd_Pop(&c)) {
        RunCommand(c);
    }

    const bool notice = RsxrOverlayNotice_Update(dismiss);

    if (!g_visible && !notice) {
        ReleaseDeviceObjects();  // d3d9 can drop our Reset hook for up to a second, so hold nothing while hidden
        return;
    }

    if (dev->TestCooperativeLevel() != D3D_OK) {
        return;  // lost: the game resets it first
    }
    if (!g_imgui && !InitImGui(dev)) {
        return;
    }

    Draw(dev, notice);
}

void BeforeReset(IDirect3DDevice9*) {
    ReleaseDeviceObjects();
}

void AfterReset(IDirect3DDevice9*, HRESULT hr) {
    RsxrLog("overlay: device Reset -> %08lX (ImGui objects are recreated at the next frame)", hr);
}

// RSMods 2.0 also uses F9 for its settings window, so take the first free fallback key. RSMods is looked for next to
// rsxr.ini.
void AvoidRsmodsKeys(const wchar_t* iniPath) {
    std::wstring dir(iniPath);

    dir.resize(dir.find_last_of(L"\\/") + 1);  // npos + 1: no folder, no RSMods
    const RsxrHotkeyPick pick = RsxrHotkey_Pick(g_hotkey, RsxrHotkey_ReadRsmods(dir));
    char want[16], use[16];

    if (pick.conflict.empty()) {
        return;
    }

    RsxrHotkey_Name(g_hotkey, want, sizeof want);
    RsxrHotkey_Name(pick.vk, use, sizeof use);

    if (pick.vk == g_hotkey) {
        RsxrLog("overlay: hotkey %s is RSMods' %s key, and RSMods binds F6, F7, F8 and F11 too; keeping %s (set "
                "[overlay] hotkey to choose another)",
                want, pick.conflict.c_str(), want);
        return;
    }

    RsxrLog("overlay: hotkey %s is RSMods' %s key; using %s this session (set [overlay] hotkey to choose another)",
            want, pick.conflict.c_str(), use);
    g_hotkey = pick.vk;
}
}  // namespace

void RsxrOverlay_Configure(const wchar_t* iniPath) {
    wcsncpy_s(g_ini, iniPath, _TRUNCATE);
    g_enabled = RsxrSet_Bool("overlay.enabled");
    const int vk = Rsxr_ParseHotkey(RsxrSet_Text("overlay.hotkey"));

    g_hotkey = vk ? vk : VK_F9;
    if (RsxrSet_Bool("overlay.open")) {
        InterlockedExchange(&g_visible, 1);
    }
    RsxrOverlayNotice_Configure(g_enabled && RsxrSet_Bool("overlay.notices"));
    RsxrLog("config: [overlay] enabled=%d hotkey=%s%s open=%d notices=%d scale=%.2f -> %s", int(g_enabled),
            RsxrSet_Text("overlay.hotkey"), vk ? "" : " (INVALID, F9 used)", int(RsxrSet_Bool("overlay.open")),
            int(RsxrSet_Bool("overlay.notices")), double(RsxrSet_Float("overlay.scale")),
            g_enabled ? "in-game overlay (Present/Reset hooks once the device is found)" : "off (no hooks)");

    if (g_enabled) {
        AvoidRsmodsKeys(iniPath);
    } else {
        RsxrCmd_Refuse("[overlay] enabled=0");
        RsxrArr_UseDeviceKeys();
    }
}

bool RsxrOverlay_Enabled() {
    return g_enabled;
}

bool RsxrOverlay_NoticesOn() {
    return g_enabled && RsxrSet_Bool("overlay.notices");
}

void RsxrOverlay_SetNoticeOnly() {
    g_noticeOnly = true;
    InterlockedExchange(&g_visible, 0);  // [overlay] open=1 does not apply
    RsxrOverlayNotice_SetAnywhere();
    RsxrCmd_Refuse("notice-only mode");
    char key[16];

    RsxrLog("overlay: notice-only mode (no game state is read; %s hides the notices)",
            RsxrHotkey_Name(g_hotkey, key, sizeof key));
}

bool RsxrOverlay_OnVtable(void** vtable) {
    RsxrPresentCallbacks cb{};

    cb.onPresent = OnPresent;
    cb.beforeReset = BeforeReset;
    cb.afterReset = AfterReset;
    cb.onFault = OnFault;

    return RsxrPresent_InstallOnVtable(vtable, cb);
}

void RsxrOverlay_OnDevice(void* device) {
    RsxrPresentCallbacks cb{};

    cb.onPresent = OnPresent;
    cb.beforeReset = BeforeReset;
    cb.afterReset = AfterReset;
    cb.onFault = OnFault;
    if (!RsxrPresent_InstallOn(device, cb)) {
        RsxrLog("overlay: not installed");
    }
}
