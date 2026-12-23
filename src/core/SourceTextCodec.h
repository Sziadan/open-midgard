#pragma once

#include <optional>
#include <string>
#include <string_view>

namespace ro {

int SelectedSourceTextCodePage();
void DecodeDataTxt(char* text);
void DecodeSourceResourceText(char* text);
std::optional<std::string> EncodeSourceText(std::string_view utf8, int codePage);
std::optional<std::string> DecodeSourceText(std::string_view bytes, int codePage);
std::optional<std::string> EncodeSourceName(std::string_view displayName);
std::string DecodeSourceName(std::string_view wireName);

}
