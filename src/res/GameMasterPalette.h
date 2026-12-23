#pragma once

#include <algorithm>
#include <array>

// GM bodies borrow Novice dyes but retain the classic sprite index layout.
// Newer Novice palettes pack their eight-shade ramps at the front and fill
// the old garment slots with magenta. Never modify the shared PAL resource.
inline void AdaptGameMasterPalette(const unsigned int* sprite, std::array<unsigned int, 256>& dye)
{
    if (!std::all_of(dye.begin() + 112, dye.begin() + 136,
                     [](unsigned int color) { return color == 0xffff00ffu; })) return;

    struct Ramp { int source, destination; };
    constexpr Ramp ramps[] = {
        {24, 8}, {72, 72}, {40, 88}, {16, 112}, {56, 120},
        {32, 128}, {64, 168}, {48, 192}, {80, 216}
    };
    const auto compact = dye;
    std::copy_n(sprite, dye.size(), dye.begin());
    for (const auto& ramp : ramps)
        std::copy_n(compact.begin() + ramp.source, 8, dye.begin() + ramp.destination);
}
