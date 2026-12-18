#pragma once

#include <string>
#include <vector>
#include <cstddef>

#include "platform/WindowsCompat.h"

// Renders NPC script / packet text with ^RRGGBB color switches (six hex digits after ^).
// Say dialog: color persists across lines until the next page (new draw starts at black).
// Menu options: each row starts at default black.

void DrawNpcSayDialogColoredText(HDC hdc, const RECT& textRect, const std::string& text, int verticalOffset = 0, bool utf8 = false);
int MeasureNpcSayDialogColoredTextHeight(HDC hdc, int width, const std::string& text, bool utf8 = false);
void DrawNpcMenuOptionColoredText(HDC hdc, const RECT& textRect, const std::string& text, bool utf8 = false);
std::vector<std::string> SplitSourceColoredRows(const std::string& text, std::size_t rowBytes, bool breakOnNewline,
    int codePage = 0);
std::string WrapItemDescription(const std::string& text);
std::vector<std::string> SplitSkillDescriptionRows(const std::string& line);
std::vector<std::string> SplitNpcSayDialogRows(const std::string& text, std::string& carriedColor);
