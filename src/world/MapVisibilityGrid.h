#pragma once

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <map>
#include <utility>
#include <vector>

namespace ro {

// Conservative broad phase for immutable scenery. Animated objects always
// reach the existing per-actor test. IDs are the original map load indices.
class MapVisibilityGrid {
    struct Cell {
        float low[3], high[3], radius;
        std::vector<size_t> ids;
    };
    std::map<std::pair<float, float>, Cell> cells;
    std::vector<size_t> dynamicIds;
    mutable std::vector<size_t> candidates;
    size_t size = 0;

    template<class Matrix>
    static bool overlaps(const Cell& cell, const Matrix& view, float hpc, float vpc,
                         float ox, float oy, float width, float height, float padding,
                         float nearZ, float farZ)
    {
        // Bound each clip coordinate with the same operation order as the
        // narrow phase. Never project a box spanning the camera plane.
        const auto bound = [&](int axis, bool upper) {
            const auto term = [&](int i) {
                const float f = view.m[i][axis];
                return (upper == (f >= 0) ? cell.high[i] : cell.low[i]) * f;
            };
            return term(0) + term(1) + term(2) + view.m[3][axis];
        };
        const float z0 = bound(2, false), z1 = bound(2, true);
        if (z1 < nearZ - cell.radius || z0 > farZ + cell.radius) return false;
        if (!(z0 > 0) || !std::isfinite(z1)) return true;
        const float radius = (std::max)(padding,
            cell.radius * ((std::max)(std::fabs(hpc), std::fabs(vpc)) / z0));
        const auto outside = [&](int axis, float scale, float offset, float extent) {
            const float lo = bound(axis, scale < 0) * scale;
            const float hi = bound(axis, scale >= 0) * scale;
            return offset + lo / (lo < 0 ? z0 : z1) > extent + radius
                || offset + hi / (hi < 0 ? z1 : z0) < -radius;
        };
        return !outside(0, hpc, ox, width) && !outside(1, vpc, oy, height);
    }

public:
    void add(float x, float y, float z, float radius, bool animated)
    {
        const size_t id = size++;
        if (animated || !std::isfinite(x) || !std::isfinite(y) || !std::isfinite(z)
            || !std::isfinite(radius)) {
            dynamicIds.push_back(id);
            return;
        }
        auto& cell = cells[{std::floor(x / 256.f), std::floor(z / 256.f)}];
        const float pos[] = {x, y, z};
        for (int i = 0; i < 3; ++i) {
            cell.low[i] = cell.ids.empty() ? pos[i] : (std::min)(cell.low[i], pos[i]);
            cell.high[i] = cell.ids.empty() ? pos[i] : (std::max)(cell.high[i], pos[i]);
        }
        cell.radius = (std::max)(cell.radius, radius);
        cell.ids.push_back(id);
    }

    template<class Matrix>
    const std::vector<size_t>* query(size_t count, const Matrix& view, float hpc, float vpc,
                                    float ox, float oy, float width, float height, float padding,
                                    float nearZ, float farZ) const
    {
        // The linear scan wins on small maps and when almost everything is in view.
        if (count != size || size < 512 || cells.size() > size / 3) return nullptr;
        candidates = dynamicIds;
        for (const auto& pair : cells) {
            const Cell& cell = pair.second;
            if (overlaps(cell, view, hpc, vpc, ox, oy, width, height, padding, nearZ, farZ))
                candidates.insert(candidates.end(), cell.ids.begin(), cell.ids.end());
            if (candidates.size() > size / 3) return nullptr;
        }
        std::sort(candidates.begin(), candidates.end());
        return &candidates;
    }
};
} // namespace ro
