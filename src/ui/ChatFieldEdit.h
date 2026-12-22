#pragma once
#include "ChatText.h"
#include "FieldCursor.h"

namespace ro::chat {
// Wait for a complete character before replacing a selection.
inline bool EditFieldByte(std::string& input, int& cursor, std::string& pending, char byte,
                          std::size_t limit, bool* selected = nullptr)
{
    const auto unit = CollectInputByte(pending, byte);
    if (byte != '\b' && (unit.empty() || CleanInput(unit, 1, limit).empty())) return false;
    if (selected && *selected) {
        input.clear();
        cursor = 0;
        *selected = false;
    }
    if (byte == '\b') return EditFieldKey(input, cursor, VK_BACK);
    if (input.size() + unit.size() > limit) return false;
    InsertFieldText(input, cursor, unit);
    return true;
}
}
