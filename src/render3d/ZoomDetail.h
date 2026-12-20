#pragma once

#include <algorithm>
#include <cmath>

namespace ro::zoom {
// Match the outdoor camera's normal and far positions. Smooth the ramp
// at both ends so scrolling through the default distance has no step.
inline float detail(float distance)
{
    if (!std::isfinite(distance)) return 0.0f;
    const float t = std::clamp((distance - 500.0f) / 200.0f, 0.0f, 1.0f);
    return t * t * (3.0f - 2.0f * t);
}

// Bound the sampler count. Each step is less than 1/32 of a mip level.
constexpr unsigned steps = 8;
inline unsigned bucket(float amount)
{
    return static_cast<unsigned>(amount * steps + 0.5f);
}

inline float bias(int sharpness, unsigned step)
{
    // Respect an explicitly soft map filter and the existing sharpest setting.
    return (1 - sharpness) * 0.45f - (sharpness == 1 ? 0.24f * step / steps : 0.0f);
}

// Only the offline camera sweep runs without a gameplay view.
inline float previewDistance = 500.0f;
}
