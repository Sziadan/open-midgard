#pragma once

#include <algorithm>
#include <array>
#include <cmath>

namespace ro::burst {

struct Point { float x, y; };

// Clockwise in screen space. The valleys leave a continuous band for the digits.
inline constexpr Point outline[] = {
    {-1.00f, 0.06f}, {-0.75f,-0.16f}, {-0.93f,-0.67f}, {-0.56f,-0.46f},
    {-0.47f,-0.87f}, {-0.25f,-0.55f}, {-0.12f,-0.96f}, { 0.07f,-0.53f},
    { 0.43f,-1.00f}, { 0.56f,-0.47f}, { 0.94f,-0.69f}, { 0.76f,-0.10f},
    { 1.00f, 0.19f}, { 0.72f, 0.28f}, { 0.92f, 0.69f}, { 0.50f, 0.51f},
    { 0.28f, 1.00f}, { 0.11f, 0.54f}, {-0.09f, 0.86f}, {-0.25f, 0.52f},
    {-0.63f, 0.92f}, {-0.58f, 0.43f}, {-0.90f, 0.59f}, {-0.73f, 0.23f}
};
inline constexpr int count = std::size(outline);

inline Point halfSize(int textWidth, float zoom)
{
    // Preserve the original 70 x 60 burst proportions for short hits.
    const float extra = (std::max)(0.0f, textWidth - 0.24f * 70 * zoom);
    const float scale = zoom + extra / 210;
    return {0.5f * (std::max)(70 * scale, textWidth + 0.76f * 70 * scale), 30 * scale};
}

// A center fan, a shaded rim and a one-pixel transparent fringe. The rings
// share edges so fading never double-blends adjacent triangles.
inline constexpr int vertexCount = 1 + 3 * count;
constexpr auto makeIndices()
{
    std::array<unsigned short, count * 15> indices{};
    int next = 0;
    for (int i = 0; i < count; ++i) {
        int a = 1 + i, b = 1 + (i + 1) % count;
        indices[next++] = 0;
        indices[next++] = a;
        indices[next++] = b;
        for (int ring = 0; ring < 2; ++ring) {
            indices[next++] = a;
            indices[next++] = a + count;
            indices[next++] = b;
            indices[next++] = b;
            indices[next++] = a + count;
            indices[next++] = b + count;
            a += count;
            b += count;
        }
    }
    return indices;
}

template<class Emit>
void build(Point half, Emit emit)
{
    Point normals[count];
    for (int i = 0; i < count; ++i) {
        const auto a = outline[i], b = outline[(i + 1) % count];
        const float dx = (b.x - a.x) * half.x, dy = (b.y - a.y) * half.y;
        const float length = std::sqrt(dx * dx + dy * dy);
        normals[i] = {dy / length, -dx / length};
    }
    for (int i = 0; i < count; ++i) {
        const auto a = normals[(i + count - 1) % count], b = normals[i];
        // Limit the miter at narrow tips to avoid long translucent tails.
        const float divisor = (std::max)(0.18f, 1 + a.x*b.x + a.y*b.y);
        const Point offset{(a.x + b.x) / divisor, (a.y + b.y) / divisor};
        const Point p{outline[i].x * half.x, outline[i].y * half.y};
        const float bevel = (std::min)(2.5f, half.y * 0.035f);
        emit(i, Point{p.x - offset.x * bevel, p.y - offset.y * bevel},
             p, Point{p.x + offset.x, p.y + offset.y});
    }
}

} // namespace ro::burst
