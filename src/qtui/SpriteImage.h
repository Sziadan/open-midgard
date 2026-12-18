#pragma once

#include "res/SpriteUpscale.h"
#include <QImage>
#include <QPainter>
#include <array>
#include <chrono>

namespace ro::qtui {

struct PreviewTiming {
    using Clock = std::chrono::steady_clock;
    Clock::time_point last{};
    double prepare = 0, filter = 0, paint = 0, resize = 0;
    double lap() {
        const auto now = Clock::now();
        const auto ms = std::chrono::duration<double, std::milli>(now - last).count();
        last = now;
        return ms;
    }
};

inline QImage upscaleSpriteImage(const QImage& image, int scale, bool separateSlots = false, int* regionCount = nullptr, PreviewTiming* timing = nullptr)
{
    if (image.isNull() || scale <= 1) return image;

    // Login panels contain only sprites on a transparent canvas. Keep their
    // layout coordinates but avoid scaling and caching all the empty margins.
    // Alpha is identical before and after unpremultiplication. Scan first
    // and convert only full rows around the occupied area, preserving pitch
    // and horizontal sampling coordinates.
    const QImage source = image.format() == QImage::Format_ARGB32_Premultiplied
        ? image : image.convertToFormat(QImage::Format_ARGB32);
    std::vector<unsigned char> occupied(separateSlots ? source.width() : 0);
    int left = source.width(), top = source.height(), right = -1, bottom = -1;
    for (int y = 0; y < source.height(); ++y) {
        const auto* row = reinterpret_cast<const QRgb*>(source.constScanLine(y));
        for (int x = 0; x < source.width(); ++x) {
            if (!qAlpha(row[x])) continue;
            if (separateSlots) occupied[x] = 1;
            left = qMin(left, x);
            right = qMax(right, x);
            top = qMin(top, y);
            bottom = y;
        }
    }
    if (right < left) return image;
    // Keep transparent neighbours for the edge-aware filters.
    const QRect bounds = QRect(QPoint(left, top), QPoint(right, bottom))
        .adjusted(-3, -3, 3, 3).intersected(source.rect());
    const QImage strip(source.constScanLine(bounds.top()), source.width(), bounds.height(),
                       source.bytesPerLine(), source.format());
    const QImage straight = strip.convertToFormat(QImage::Format_ARGB32);
    if (straight.isNull()) return image;
    const auto* row = reinterpret_cast<const QRgb*>(straight.constBits());
    const int pitch = static_cast<int>(straight.bytesPerLine());
    std::array<QRect, 3> regions{bounds};
    int count = 1;
    const auto localFilter = [&](const QRect& r) {
        return CanSplitSpritePixels(row + r.left(), r.width(), r.height(), pitch, scale);
    };
    if (separateSlots && localFilter(bounds)) {
        // Leave the same three-pixel neighbourhood on each side as the
        // full canvas. Narrow gaps and overlapping poses stay together.
        int last = left;
        for (int x = left + 1; x <= right && count < 3; ++x) {
            if (!occupied[x]) continue;
            if (x - last > 24) {
                regions[count-1].setRight(last + 3);
                regions[count] = bounds;
                regions[count++].setLeft(x - 3);
            }
            last = x;
        }
        for (int i = 0; i < count; ++i) {
            if (localFilter(regions[i])) continue;
            regions[0] = bounds;
            count = 1;
            break;
        }
    }
    QImage result(source.size() * scale, QImage::Format_ARGB32_Premultiplied);
    if (result.isNull()) return image;
    result.fill(Qt::transparent);
    QPainter painter(&result);
    if (regionCount) *regionCount = count;
    std::array<SpriteRegion, 3> work{};
    for (int i = 0; i < count; ++i) {
        const auto& r = regions[i];
        work[i] = {row + r.left(), r.width(), r.height(), {}};
    }
    if (timing) timing->prepare = timing->lap();
    UpscaleSpriteRegions(work.data(), count, pitch, scale);
    if (timing) timing->filter = timing->lap();
    for (int i = 0; i < count; ++i) {
        const auto& r = regions[i];
        if (!work[i].scaled) return image;
        const QImage sprite(reinterpret_cast<const uchar*>(work[i].scaled->data()),
                            r.width() * scale, r.height() * scale, QImage::Format_ARGB32);
        painter.drawImage(r.topLeft() * scale, sprite);
    }
    painter.end();
    if (timing) timing->paint = timing->lap();
    return result;
}

// Cache the final request, including the Qt resize. Compare the full
// composition so every animation frame, dye and equipment change is visible.
struct PreviewImageCache {
    QImage source, output;
    QSize requested;
    int factor = 0;
    unsigned algorithm = 0;
    Qt::TransformationMode mode = Qt::FastTransformation;

    QImage render(const QImage& image, QSize size, int scale, unsigned filter,
                  Qt::TransformationMode transform, bool& hit, bool separateSlots = false, int* regionCount = nullptr, PreviewTiming* timing = nullptr)
    {
        if (timing) timing->last = PreviewTiming::Clock::now();
        hit = !image.isNull() && factor == scale && algorithm == filter &&
              requested == size && mode == transform && source == image;
        if (hit) return output;
        auto result = upscaleSpriteImage(image, scale, separateSlots, regionCount, timing);
        const bool complete = scale <= 1 || result.size() == image.size() * scale;
        if (timing) timing->last = PreviewTiming::Clock::now();
        if (!result.isNull() && size.isValid() && !size.isEmpty() && result.size() != size)
            result = result.scaled(size, Qt::IgnoreAspectRatio, transform);
        if (timing) timing->resize = timing->lap();
        if (complete && !result.isNull() && image.sizeInBytes() + result.sizeInBytes() <= (8 << 20))
            *this = {image, result, size, scale, filter, transform};
        return result;
    }
};

} // namespace ro::qtui
