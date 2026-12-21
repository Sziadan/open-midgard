#pragma once

#include "res/Bitmap.h"
#include <memory>

namespace ro::item {

inline constexpr int MissingItemSize = 24;
inline constexpr char MissingItemPath[] = "data\\texture\\openmidgard\\missing_item.png";

// Decode once on first use, after the client has mounted its game archives.
inline const u32* MissingItemIconPixels()
{
    static const auto icon = [] {
        u32* pixels = nullptr;
        int width = 0, height = 0;
        LoadBgraPixelsFromGameData(MissingItemPath, &pixels, &width, &height);
        std::unique_ptr<u32[]> image(pixels);
        if (width != MissingItemSize || height != MissingItemSize) image.reset();
        return image;
    }();
    return icon.get();
}

} // namespace ro::item
