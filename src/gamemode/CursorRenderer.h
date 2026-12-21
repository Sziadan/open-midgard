#pragma once

#include "Types.h"

void DrawModeCursor(int cursorActNum, u32 mouseAnimStartTick);
bool DrawModeCursorToHdc(HDC hdc, int cursorActNum, u32 mouseAnimStartTick);
struct ModeCursorFrame {
    u32 elapsed = 0;
    u32 visualToken = 0;
};
bool DrawModeCursorFrameToArgb(unsigned int* dest, int destW, int destH, int x, int y, int cursorActNum, u32 elapsed);
u32 ModeCursorElapsed(int action, u32 start);
void UpdateModeCursorLeftButton(bool down);
void UpdateModeCursorClientPos(int x, int y);
bool GetModeCursorDrawBounds(int cursorActNum, u32 mouseAnimStartTick, RECT* outBounds, ModeCursorFrame& frame);
bool GetModeCursorClientPos(POINT* outPoint);
