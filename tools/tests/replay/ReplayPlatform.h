#pragma once
#include "main/WinMain.h"
#include "qtui/QtPointerMessages.h"
#include <QByteArray>

inline int SetReplayEnvironment(const char* key, const char* value)
{
    return (*value ? qputenv(key, value) : qunsetenv(key)) ? 0 : -1;
}

#if RO_PLATFORM_WINDOWS
using ReplaySocketLength = int;
inline void CloseReplaySocket(SOCKET s) { closesocket(s); }
#else
#include <unistd.h>
#include <sys/socket.h>
using ReplaySocketLength = socklen_t;
inline void CloseReplaySocket(int s) { ::close(s); }
constexpr UINT WM_CHAR = 0x102, WM_KEYDOWN = 0x100, WM_KEYUP = 0x101, WM_SYSKEYDOWN = 0x104;
constexpr WPARAM MK_SHIFT = 4, MK_CONTROL = 8;
constexpr LPARAM MAKELPARAM(int x, int y) { return (x & 0xffff) | ((y & 0xffffu) << 16); }
constexpr WPARAM MAKEWPARAM(int x, int y) { return MAKELPARAM(x, y); }
#endif

#include "qtui/QtPlatformWindow.h"
#include "render3d/RenderDevice.h"
#include <QKeyEvent>
#include <QWindow>
#include <QCoreApplication>

inline HWND CreateReplayWindow(int width, int height)
{
#if RO_PLATFORM_WINDOWS
    return CreateWindowExA(0, "STATIC", "Replay viewport", WS_POPUP, 0, 0, width, height,
                           nullptr, nullptr, GetModuleHandleA(nullptr), nullptr);
#else
    HWND window = nullptr;
    RoQtCreateMainWindow("Replay viewport", width, height, false, WindowProc, &window);
    return window;
#endif
}
inline void DestroyReplayWindow(HWND window)
{
#if RO_PLATFORM_WINDOWS
    DestroyWindow(window);
#else
    RoQtDestroyMainWindow(window);
#endif
}
#if !RO_PLATFORM_WINDOWS
inline void ReplayModifier(int key, bool pressed)
{
    const int qtKey = key == VK_SHIFT ? Qt::Key_Shift : key == VK_CONTROL ? Qt::Key_Control : Qt::Key_Alt;
    QKeyEvent event(pressed ? QEvent::KeyPress : QEvent::KeyRelease, qtKey, Qt::NoModifier);
    QCoreApplication::sendEvent(reinterpret_cast<QWindow*>(g_hMainWnd), &event);
}
#endif
