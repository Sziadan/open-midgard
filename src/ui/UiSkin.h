#pragma once

#include "UIShopCommon.h"

std::string ReadSelectedUiSkin();
shopui::BitmapPixels LoadUiSkinOverride(const std::string& skin, const char* name, bool transparent = true);
shopui::BitmapPixels LoadUiSkinBitmap(const std::string& skin, const char* name, bool transparent = true);
