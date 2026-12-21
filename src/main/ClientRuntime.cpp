#include "ClientStartup.h"
#include "WinMain.h"
#include "DebugLog.h"
#include "audio/Audio.h"
#include "gamemode/GameMode.h"
#include "gamemode/Mode.h"
#include "qtui/QtUiRuntime.h"
#include "render/Renderer.h"
#include "render3d/GraphicsSettings.h"
#include "render3d/RenderDevice.h"
#include "ui/UiScale.h"
#include "ui/UIWindowMgr.h"
#include <cstdio>
#include <cstdlib>
#include <string>
#if !RO_PLATFORM_WINDOWS
#include "qtui/QtPlatformWindow.h"
#endif

namespace {
RenderBackendType g_activeRenderBackend = RenderBackendType::LegacyDirect3D7;
std::string g_windowTitleStatusSuffix;
int g_windowTitleFps = -1;
DWORD g_windowTitleFpsTick = 0;
unsigned int g_windowTitleFrameCount = 0;

void ApplyMainWindowTitle()
{
    if (!g_hMainWnd) {
        return;
    }

    std::string title = WINDOW_NAME;
    if (!g_windowTitleStatusSuffix.empty()) {
        title += " - ";
        title += g_windowTitleStatusSuffix;
    }
    title += " [";
    title += GetRenderBackendName(g_activeRenderBackend);
    title += "]";
    if (g_windowTitleFps >= 0) {
        char fpsText[32] = {};
        std::snprintf(fpsText, sizeof(fpsText), " - %d FPS", g_windowTitleFps);
        title += fpsText;
    }
#if RO_PLATFORM_WINDOWS
    SetWindowTextA(g_hMainWnd, title.c_str());
#else
    RoQtSetWindowTitle(g_hMainWnd, title.c_str());
#endif
}

} // namespace

void RefreshMainWindowTitle(const char* status)
{
    if (status && *status) {
        g_windowTitleStatusSuffix = status;
    } else {
        g_windowTitleStatusSuffix.clear();
    }
    ApplyMainWindowTitle();
}

void RecordMainWindowFrame()
{
    const DWORD now = GetTickCount();
    if (g_windowTitleFpsTick == 0) {
        g_windowTitleFpsTick = now;
        g_windowTitleFrameCount = 0;
    }

    ++g_windowTitleFrameCount;
    const DWORD elapsed = now - g_windowTitleFpsTick;
    if (elapsed < 1000) {
        return;
    }

    g_windowTitleFps = static_cast<int>((static_cast<unsigned long long>(g_windowTitleFrameCount) * 1000ull + (elapsed / 2ull)) / elapsed);
    g_windowTitleFpsTick = now;
    g_windowTitleFrameCount = 0;
    ApplyMainWindowTitle();
}

RenderBackendType GetActiveRenderBackend()
{
    return g_activeRenderBackend;
}

bool ro::InitClientSystems()
{
    ro::RegisterClientResources();
    if (!CAudio::GetInstance()->Init()) {
        // PlayWave and PlayBGM retry initialization when audio is requested.
        DbgError("[Audio] Device unavailable. Continuing without sound.\n");
    }
    if (!ro::InitializeClientUiAndLua()) return false;

    DbgLog("[Render] Requested backend is '%s'.\n", GetRenderBackendName(GetRequestedRenderBackend()));

    RenderBackendBootstrapResult renderBootstrap{};
    if (!GetRenderDevice().Initialize(g_hMainWnd, &renderBootstrap)) {
        ErrorMsg("3D device initialization failed. The game will exit.");
        return false;
    }

    g_activeRenderBackend = renderBootstrap.backend;
    DbgLog("[Render] Active backend confirmed as '%s'.\n", GetRenderBackendName(g_activeRenderBackend));
    g_windowTitleFps = -1;
    g_windowTitleFpsTick = 0;
    g_windowTitleFrameCount = 0;
    RefreshMainWindowTitle();

    GetRenderDevice().RefreshRenderSize();
    g_renderer.Init();
    g_renderer.SetSize(GetRenderDevice().GetRenderWidth(), GetRenderDevice().GetRenderHeight());
    InitializeQtUiRuntime(g_hMainWnd);
    return true;
}


void ro::DispatchClientPointer(PointerAction action, int x, int y, int delta)
{
    const bool scaled = IsQtUiRuntimeEnabled();
    const int uiX = scaled ? UiScaleRawToLogicalCoordinate(x) : x;
    const int uiY = scaled ? UiScaleRawToLogicalCoordinate(y) : y;
    switch (action) {
    case PointerAction::LeftDown:
    {
        // Ref cancels follow even when a window consumes the click.
        if (auto* mode = g_modeMgr.GetCurrentGameMode()) mode->StopAutoFollow();
        const bool uiHit = g_windowMgr.HasWindowAtPoint(uiX, uiY);
        g_windowMgr.OnLBtnDown(uiX, uiY);
        if (!uiHit) {
            g_modeMgr.SendMsg(CGameMode::GameMsg_LButtonDown, x, y);
        }
        return;
    }

    case PointerAction::LeftUp:
    {
        const bool uiCaptured = (g_windowMgr.m_captureWindow != nullptr);
        const bool uiHit = g_windowMgr.HasWindowAtPoint(uiX, uiY);
        g_windowMgr.OnLBtnUp(uiX, uiY);
        if (!uiCaptured && !uiHit) {
            g_modeMgr.SendMsg(CGameMode::GameMsg_LButtonUp, x, y);
        }
        return;
    }

    case PointerAction::DoubleClick:
        g_windowMgr.OnLBtnDblClk(uiX, uiY);
        return;

    case PointerAction::RightDown:
    {
        const bool uiHit = g_windowMgr.HasWindowAtPoint(uiX, uiY);
        g_windowMgr.OnRBtnDown(uiX, uiY);
        if (!uiHit) {
            g_modeMgr.SendMsg(CGameMode::GameMsg_RButtonDown, x, y);
        }
        return;
    }

    case PointerAction::RightUp:
    {
        const bool uiHit = g_windowMgr.HasWindowAtPoint(uiX, uiY);
        const bool captured = g_windowMgr.m_captureWindow != nullptr;
        g_windowMgr.OnRBtnUp(uiX, uiY);
        if (!captured && !uiHit) {
            g_modeMgr.SendMsg(CGameMode::GameMsg_RButtonUp, x, y);
        }
        return;
    }

    case PointerAction::Move:
    {
        const bool uiCaptured = (g_windowMgr.m_captureWindow != nullptr);
        g_windowMgr.OnMouseMove(uiX, uiY);
        if (!uiCaptured && !g_windowMgr.HasWindowAtPoint(uiX, uiY)) {
            g_modeMgr.SendMsg(CGameMode::GameMsg_MouseMove, x, y);
        }
        return;
    }

    case PointerAction::Wheel:
    {
        if (!g_windowMgr.OnWheel(uiX, uiY, delta)) {
            g_modeMgr.SendMsg(CGameMode::GameMsg_MouseWheel, delta, 0);
        }
        return;
    }

    }
}
