#pragma once

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>

namespace ro::ssao {

// Conservative bounds for the scene-alpha mask. One bit per tile, packed
// as four uvec4 push constants in vulkan_post_ssao.frag.
struct ActorTiles {
    std::array<std::uint32_t, 16> rows{};

    void include(float left, float top, float right, float bottom,
                 int width, int height, unsigned sceneWidth, unsigned sceneHeight)
    {
        if (width <= 0 || height <= 0 || !sceneWidth || !sceneHeight ||
            !std::isfinite(left) || !std::isfinite(top) ||
            !std::isfinite(right) || !std::isfinite(bottom)) {
            rows.fill(0xffffffffu);
            return;
        }

        // Maximum spiral radius 6 * maximum zoom factor 4, plus one
        // neighboring receiver, linear filtering and rasterization margin.
        constexpr float radius = 28.0f;
        const auto tile = [](float uv, int count) {
            return static_cast<int>(std::clamp(uv * count, 0.0f, float(count - 1)));
        };
        const int x0 = tile(left / width - radius / sceneWidth, 32);
        const int x1 = tile(right / width + radius / sceneWidth, 32);
        const int y0 = tile(top / height - radius / sceneHeight, 16);
        const int y1 = tile(bottom / height + radius / sceneHeight, 16);
        const auto bits = (0xffffffffu << x0) & (0xffffffffu >> (31 - x1));
        for (int y = y0; y <= y1; ++y) rows[y] |= bits;
    }
};

} // namespace ro::ssao
