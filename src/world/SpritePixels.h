#pragma once

#include "core/WorkerPool.h"
#include <vector>

namespace ro {
template<class Rect>
bool FindOpaqueBounds(const unsigned int* pixels, int width, int height, Rect* outBounds)
{
    if (!pixels || width <= 0 || height <= 0 || !outBounds) {
        return false;
    }

    int minX = width;
    int minY = height;
    int maxX = -1;
    int maxY = -1;
    for (int y = 0; y < height; ++y) {
        const auto* row = pixels + static_cast<size_t>(y) * width;
        // Interior pixels cannot extend the opaque bounds of this row.
        int left = 0;
        while (left < width && !(row[left] >> 24)) ++left;
        if (left == width) continue;
        int right = width - 1;
        while (right > left && !(row[right] >> 24)) --right;
        minX = (std::min)(minX, left);
        maxX = (std::max)(maxX, right);
        minY = (std::min)(minY, y);
        maxY = y;
    }

    if (maxX < minX || maxY < minY) {
        return false;
    }

    outBounds->left = minX;
    outBounds->top = minY;
    outBounds->right = maxX + 1;
    outBounds->bottom = maxY + 1;
    return true;
}

inline void UnpremultiplySpan(unsigned int* pixels, int count)
{
    for (int i = 0; i < count; ++i) {
        unsigned int& pixel = pixels[i];
        const unsigned int alpha = (pixel >> 24) & 0xFFu;
        if (alpha == 0u || alpha == 0xFFu) {
            continue;
        }
        unsigned int red = (pixel >> 16) & 0xFFu;
        unsigned int green = (pixel >> 8) & 0xFFu;
        unsigned int blue = pixel & 0xFFu;
        red = (std::min)(255u, (red * 255u + alpha / 2u) / alpha);
        green = (std::min)(255u, (green * 255u + alpha / 2u) / alpha);
        blue = (std::min)(255u, (blue * 255u + alpha / 2u) / alpha);
        pixel = (alpha << 24) | (red << 16) | (green << 8) | blue;
    }
}

// Bounds come from FindOpaqueBounds. Outside them alpha is zero, so the
// straight-alpha conversion would leave those pixels unchanged.
template<class Rect>
void UnpremultiplySprite(unsigned int* pixels, int stride, const Rect& bounds)
{
    const int width = bounds.right - bounds.left;
    const int height = bounds.bottom - bounds.top;
    if (width <= 0 || height <= 0) return;
    auto convert = [&](int first, int last) {
        for (int y = first; y < last; ++y)
            UnpremultiplySpan(pixels + static_cast<size_t>(bounds.top + y) * stride + bounds.left, width);
    };
    if (static_cast<size_t>(width) * height < 131072) convert(0, height);
    else WorkerPool::instance().rows(height, 1 + 65535 / width, convert);
}

inline void UnpremultiplyPixels(std::vector<unsigned int>& pixels)
{
    auto convert = [&](int first, int last) {
        UnpremultiplySpan(pixels.data() + first, last - first);
    };
    if (pixels.empty()) return;
    const int count = static_cast<int>(pixels.size());
    if (count < 131072) convert(0, count);
    else WorkerPool::instance().rows(count, 65536, convert);
}
} // namespace ro
