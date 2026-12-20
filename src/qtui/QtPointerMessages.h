#pragma once
#include "QtUiRuntime.h"

// QtPlatformWindow packs client coordinates and button state into these messages.
#if !RO_PLATFORM_WINDOWS
constexpr RoWindowMessage WM_MOUSELEAVE = 0x02A3u;
constexpr RoWindowMessage WM_MOUSEMOVE = 0x0200u;
constexpr RoWindowMessage WM_LBUTTONDOWN = 0x0201u;
constexpr RoWindowMessage WM_LBUTTONUP = 0x0202u;
constexpr RoWindowMessage WM_LBUTTONDBLCLK = 0x0203u;
constexpr RoWindowMessage WM_RBUTTONDOWN = 0x0204u;
constexpr RoWindowMessage WM_RBUTTONUP = 0x0205u;
constexpr RoWindowMessage WM_MOUSEWHEEL = 0x020Au;
constexpr RoWindowMessage WM_CANCELMODE = 0x001Fu;
constexpr RoWindowMessage WM_CAPTURECHANGED = 0x0215u;
constexpr RoWindowWParam MK_LBUTTON = 0x0001u;
constexpr RoWindowWParam MK_RBUTTON = 0x0002u;
#endif
