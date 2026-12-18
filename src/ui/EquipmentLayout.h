#pragma once
#include <algorithm>
#include <array>

namespace equipmentLayout {
struct Appearance {
    int job, hair, lower, middle, upper, hairColor, clothesColor, sex;
};
inline constexpr int width = 624;
inline constexpr int miniHeight = 17;
inline constexpr int headerHeight = 33;
inline constexpr int cardWidth = 232;
inline constexpr int iconSize = 32;
inline constexpr int nameWidth = 178;
inline constexpr int leftX = 8;
inline constexpr int rightX = width - leftX - cardWidth;
inline constexpr int centerX = leftX + cardWidth + 8;
inline constexpr int centerWidth = width - 2 * centerX;
inline constexpr std::array<int, 11> rows{{0,1,3,4,0,1,2,3,4,2,5}};
inline constexpr std::array<bool, 11> left{{true,true,true,true,false,false,false,false,false,true,false}};
inline constexpr std::array<const char*, 11> labels{{"Upper headgear", "Lower headgear", "Garment", "Accessory 1",
    "Middle headgear", "Armor", "Weapon / Shield", "Shoes", "Accessory 2", "Weapon", "Ammunition"}};
struct Rect { int x=0,y=0,width=0,height=0; };
// Index from the right: close, minimize/restore, layout toggle.
inline Rect TitleButton(int windowWidth, bool slim, int index) {
    if (slim) return {windowWidth - 18 - 17 * index, 2, 15, 13};
    return {windowWidth - 25 - 23 * index, 6, 19, 20};
}

struct Layout {
    int width=equipmentLayout::width;
    int height=0;
    std::array<Rect,11> cards{},icons{},names{};
    Rect preview,removeOption,visibility;
};
inline Layout Build(const std::array<int,11>& nameHeights = {}, bool compact=false) {
    Layout result;
    if (compact) result.width = 256;
    const int columnWidth = compact ? 38 : cardWidth;
    const int gap = compact ? 3 : 5;
    std::array<int,6> heights{};
    heights.fill(compact ? columnWidth : 48);
    if (!compact) {
        for (int i = 0; i < 11; ++i)
            heights[rows[i]] = (std::max)(heights[rows[i]], nameHeights[i] + 26);
    }
    std::array<int,6> tops{};
    const int top = (compact ? miniHeight : headerHeight) + 8;
    int y = top;
    for (int row = 0; row < 6; ++row) {
        tops[row] = y;
        y += heights[row] + gap;
    }
    const int bottom = y - gap;
    result.height = bottom + 8;
    for (int i = 0; i < 11; ++i) {
        const int x = left[i] ? leftX : result.width - leftX - columnWidth;
        const int rowY = tops[rows[i]], height = heights[rows[i]];
        const int iconX = compact ? x + 3 : left[i] ? x + 7 : x + columnWidth - 7 - iconSize;
        result.cards[i] = {x, rowY, columnWidth, height};
        result.icons[i] = {iconX, rowY + (height - iconSize) / 2, iconSize, iconSize};
        if (!compact) result.names[i] = {left[i] ? x + 47 : x + 7, rowY + 20, nameWidth, height - 26};
    }
    const int middle = compact ? leftX + columnWidth + 8 : centerX;
    const int span = result.width - 2 * middle;
    result.preview = {middle, top, span, bottom - top - 60};
    result.removeOption = {middle, bottom - 54, span, 24};
    result.visibility = {middle, bottom - 24, span, 24};
    return result;
}
}
