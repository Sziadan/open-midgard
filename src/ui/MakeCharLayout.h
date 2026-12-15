#pragma once

// Logical Qt rectangles shared by native hit testing and the preview harness.
// Stat IDs 139..144 increase STR, AGI, VIT, INT, DEX and LUK respectively.
namespace makeCharLayout {
struct Button {
    int id, x, y, width, height;
    const char* label;
};

inline constexpr Button buttons[] = {
    {139, 261,  45, 50, 23, "STR +"},
    {142, 261, 242, 50, 23, "INT +"},
    {140, 182,  87, 50, 23, "AGI +"},
    {144, 340, 200, 50, 23, "LUK +"},
    {141, 340,  87, 50, 23, "VIT +"},
    {143, 182, 200, 50, 23, "DEX +"},
    {161,  21, 143, 24, 24, "<"},
    {160, 141, 143, 24, 24, ">"},
    {213,  23,  71,140, 25, "Change hair color"},
    {118, 414, 308, 76, 26, "Create"},
    {119, 496, 308, 70, 26, "Cancel"}
};
inline constexpr int buttonCount = sizeof(buttons) / sizeof(buttons[0]);
}
