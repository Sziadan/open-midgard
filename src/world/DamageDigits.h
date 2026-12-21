#pragma once

#include "res/Texture.h"
#if RO_ENABLE_QT6_UI
#include <QImage>
#include <QPainter>
#include <QPainterPath>
#endif
#include <cmath>
#include <cstring>

namespace ro::digits {

// ResolveDigitScale ranges from 1.8 to 4.8. Cache each integer height once
// so the animation samples texels 1:1, even with point filtering enabled.
constexpr int minHeight = 20, maxHeight = 53, cellWidth = 44;
constexpr int rowTop(int h) { return (h - minHeight) * (minHeight + h - 1) / 2; }
// Miss always renders at unit zoom. Reserve one native-size row below the digits.
constexpr int missTop = rowTop(maxHeight + 1), missWidth = 64, missHeight = 26;
inline int height(float scale) { return int(std::lround(11 * scale)); }
inline int width(int h) { return (h * 32 + 22) / 44; }

#if RO_ENABLE_QT6_UI
// Draw the same shapes on every platform without depending on installed fonts.
// The centerlines sit in a 32 x 44 box with room for the outline and shadow.
inline QPainterPath stroke(int digit)
{
    QPainterPath p;
    switch (digit) {
    case 0:
        p.addRoundedRect(QRectF(7, 7, 18, 28), 9, 9);
        break;
    case 1:
        p.moveTo(10, 13); p.lineTo(18, 7); p.lineTo(18, 35);
        p.moveTo(11, 35); p.lineTo(24, 35);
        break;
    case 2:
        p.moveTo(7, 14); p.cubicTo(9, 3, 25, 5, 25, 15);
        p.cubicTo(25, 22, 10, 27, 7, 35); p.lineTo(25, 35);
        break;
    case 3:
        p.moveTo(8, 11); p.cubicTo(14, 3, 25, 7, 24, 14);
        p.quadTo(24, 20, 15, 20); p.cubicTo(32, 19, 26, 43, 7, 32);
        break;
    case 4:
        p.moveTo(21, 35); p.lineTo(21, 7); p.lineTo(7, 26); p.lineTo(26, 26);
        break;
    case 5:
        p.moveTo(24, 7); p.lineTo(9, 7); p.lineTo(8, 20);
        p.cubicTo(29, 11, 32, 44, 7, 33);
        break;
    case 6:
        p.moveTo(23, 9); p.cubicTo(14, 3, 7, 10, 7, 25);
        p.addEllipse(QRectF(7, 18, 18, 17));
        break;
    case 7:
        p.moveTo(7, 7); p.lineTo(25, 7); p.lineTo(12, 35);
        break;
    case 8:
        p.addEllipse(QRectF(8, 7, 16, 13));
        p.addEllipse(QRectF(7, 20, 18, 15));
        break;
    case 9:
        p = QTransform(-1, 0, 0, -1, 32, 42).map(stroke(6));
        break;
    }
    return p;
}

inline QPainterPath missStroke()
{
    QPainterPath p;
    p.moveTo(7, 35); p.lineTo(7, 7); p.lineTo(19, 24);
    p.lineTo(31, 7); p.lineTo(31, 35);
    p.moveTo(43, 16); p.lineTo(43, 35);
    p.moveTo(43, 7); p.lineTo(43, 7.5);
    for (int x : {54, 79}) {
        p.moveTo(x + 16, 17);
        p.cubicTo(x + 8, 12, x, 15, x, 20);
        p.cubicTo(x, 26, x + 17, 23, x + 17, 30);
        p.cubicTo(x + 17, 36, x + 7, 37, x, 33);
    }
    return p;
}

inline CTexture* atlas()
{
    static CTexture texture;
    static const bool ready = [] {
        QImage image(10 * cellWidth, missTop + missHeight, QImage::Format_ARGB32);
        if (image.isNull()) return false;
        image.fill(Qt::transparent);
        QPainter painter(&image);
        painter.setRenderHint(QPainter::Antialiasing);
        QLinearGradient fill(0, 6, 0, 38);
        fill.setColorAt(0, Qt::white);
        fill.setColorAt(0.55, Qt::white);
        fill.setColorAt(1, QColor(211, 222, 243));
        const QPen edge(QColor(21, 23, 39), 10.5, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin);
        const QPen body(fill, 6.3, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin);
        const auto paint = [&](const QPainterPath& path, int x, int y, double sx, double sy) {
            painter.resetTransform();
            painter.translate(x, y);
            painter.scale(sx, sy);
            painter.strokePath(path.translated(0, 1.5), edge);
            painter.strokePath(path, edge);
            painter.strokePath(path, body);
        };
        for (int digit = 0; digit < 10; ++digit) {
            const auto path = stroke(digit);
            for (int h = minHeight; h <= maxHeight; ++h)
                paint(path, digit * cellWidth, rowTop(h), width(h) / 32.0, h / 44.0);
        }
        paint(missStroke(), 0, missTop, missWidth / 103.0, missHeight / 44.0);
        painter.end();
        std::strcpy(texture.m_texName, "__world_sprite__damage");
        if (!texture.Create(image.width(), image.height(), PF_A8R8G8B8, false)) return false;
        texture.Update(0, 0, image.width(), image.height(),
            reinterpret_cast<unsigned int*>(image.bits()), true, image.bytesPerLine());
        return true;
    }();
    return ready ? &texture : nullptr;
}

#else
inline CTexture* atlas() { return nullptr; }
#endif

} // namespace ro::digits
