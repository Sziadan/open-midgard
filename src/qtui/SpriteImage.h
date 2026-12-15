#pragma once

#include "res/SpriteUpscale.h"
#include <QImage>
#include <QPainter>

namespace ro::qtui {

inline QImage upscaleSpriteImage(const QImage& image, int scale)
{
    if (image.isNull() || scale <= 1) return image;

    // Login panels contain only sprites on a transparent canvas. Keep their
    // layout coordinates but avoid scaling and caching all the empty margins.
    const QImage source = image.convertToFormat(QImage::Format_ARGB32);
    int left = source.width(), top = source.height(), right = -1, bottom = -1;
    for (int y = 0; y < source.height(); ++y) {
        const auto* row = reinterpret_cast<const QRgb*>(source.constScanLine(y));
        for (int x = 0; x < source.width(); ++x) {
            if (!qAlpha(row[x])) continue;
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
    const auto* pixels = reinterpret_cast<const QRgb*>(source.constScanLine(bounds.top())) + bounds.left();
    std::vector<unsigned int> scaled;
    if (!UpscaleSpritePixels(pixels, bounds.width(), bounds.height(),
                             static_cast<int>(source.bytesPerLine()), scale, scaled)) return image;
    const QImage sprite(reinterpret_cast<const uchar*>(scaled.data()),
                        bounds.width() * scale, bounds.height() * scale, QImage::Format_ARGB32);
    QImage result(source.size() * scale, QImage::Format_ARGB32_Premultiplied);
    if (result.isNull()) return image;
    result.fill(Qt::transparent);
    QPainter painter(&result);
    painter.drawImage(bounds.topLeft() * scale, sprite);
    painter.end();
    return result;
}

} // namespace ro::qtui
