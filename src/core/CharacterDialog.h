#pragma once

#include <algorithm>
#include <string_view>

namespace ro {
enum class CharacterDeleteChoice { Close, Immediate, Reserve, Cancel, Confirm };

inline bool IsCompactDeleteBirthDate(std::string_view value)
{
    return value.size() == 6 &&
        std::all_of(value.begin(), value.end(), [](char c) { return c >= '0' && c <= '9'; });
}
}
