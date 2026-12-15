#pragma once
#include "platform/WindowsCompat.h"
#include <algorithm>

namespace popupLayout {
// Field, popup and viewport are all in logical client coordinates.
inline POINT place(RECT field, int width, int height, RECT view, bool preferAbove = false)
{
    const int below = view.bottom - field.bottom;
    const int above = field.top - view.top;
    const bool up = preferAbove ? above >= height || above > below
                                : below < height && above > below;
    const LONG x = std::clamp(field.left, view.left, (std::max)(view.left, view.right - width));
    const LONG y = std::clamp(up ? field.top - height : field.bottom,
        view.top, (std::max)(view.top, view.bottom - height));
    return {x, y};
}
}
