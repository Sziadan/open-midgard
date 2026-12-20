#pragma once
#include "core/CharacterDialog.h"
#include <cstdint>
#include <functional>
#include <string>
#include <utility>
#include <vector>

class QWindow;

namespace ro::desktop {
using DeleteChoice = ro::CharacterDeleteChoice;
DeleteChoice ChooseDeletion(const std::string& name, const std::string& status, std::string& key);
bool Confirm(const char* title, const std::string& message);
std::string AskName();
void Error(const char* message);
bool BrowseEmblem(const std::string& directory, std::function<void(std::string)> selected);
std::vector<std::pair<int,int>> ScreenModes(QWindow* owner = nullptr);
std::uint16_t InputLanguage();
void InitializeLanguage();
}
