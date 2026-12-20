#pragma once
#include "ChatText.h"
#include "core/TextBoundaries.h"

namespace ro::chat {
// Native chat controllers are append-only and may select the whole field.
// Wait for a complete character before replacing a selection.
inline bool EditFieldByte(std::string& input, std::string& pending, char byte,
                          std::size_t limit, bool* selected = nullptr)
{
    const auto unit = CollectInputByte(pending, byte);
    if (byte != '\b' && (unit.empty() || CleanInput(unit, 1, limit).empty())) return false;
    if (selected && *selected) {
        input.clear();
        *selected = false;
    }
    if (byte == '\b') EraseLastCharacter(input);
    else input = CleanInput(input + unit, limit, limit);
    return true;
}
}
