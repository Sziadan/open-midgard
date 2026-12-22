#pragma once
#include "Types.h"
#include "core/TextBoundaries.h"

namespace ro {
// Native drafts use byte offsets. A negative offset follows the end of a new draft.
inline std::size_t FieldOffset(std::string_view text, int cursor)
{
    return cursor < 0 || static_cast<std::size_t>(cursor) > text.size()
        ? text.size() : static_cast<std::size_t>(cursor);
}

inline bool EditFieldKey(std::string& text, int& cursor, int key, int page = 65001, bool* selected = nullptr)
{
    const auto at = FieldOffset(text, cursor);
    const bool all = selected && *selected;
    switch (key) {
    case VK_HOME: cursor = 0; break;
    case VK_END: cursor = static_cast<int>(text.size()); break;
    case VK_LEFT:
    case VK_BACK: {
        // Scan from a known boundary. A DBCS trail byte can itself look like a lead byte.
        std::size_t before = 0;
        if (!all) {
            for (std::size_t i = 0; i < at; i = NextSourceCharacter(text, i, page))
                before = i;
        }
        if (key == VK_BACK) text.erase(before, all ? text.size() : at - before);
        cursor = static_cast<int>(before);
        break;
    }
    case VK_RIGHT:
        cursor = static_cast<int>(all ? text.size() : NextSourceCharacter(text, at, page));
        break;
    case VK_DELETE:
        if (all) text.clear();
        else text.erase(at, NextSourceCharacter(text, at, page) - at);
        cursor = all ? 0 : static_cast<int>(at);
        break;
    default: return false;
    }
    if (selected) *selected = false;
    return true;
}

inline void InsertFieldText(std::string& text, int& cursor, std::string_view unit)
{
    const auto at = FieldOffset(text, cursor);
    text.insert(at, unit);
    cursor = static_cast<int>(at + unit.size());
}
}
