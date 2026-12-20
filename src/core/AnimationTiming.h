#pragma once

#include <algorithm>
#include <cmath>
#include <cstdint>

namespace ro::animation {
constexpr std::uint32_t tickMs = 24;

// Keep the fractional tick across draws. A long pause must not cause an
// unbounded burst of effect emissions on resume.
inline int consumeTicks(std::uint32_t& carry, std::uint32_t elapsed, int limit)
{
    const auto total = static_cast<std::uint64_t>(carry) + elapsed;
    carry = total % tickMs;
    return (std::min)(static_cast<int>(total / tickMs), limit);
}

// Actor passes also refresh interpolated positions between logic ticks.
// All effects and their children share one step count during that pass.
inline thread_local int actorTicks = -1;
struct ActorPass {
    int previous = actorTicks;
    explicit ActorPass(int count) { actorTicks = count; }
    ~ActorPass() { actorTicks = previous; }
    ActorPass(const ActorPass&) = delete;
    ActorPass& operator=(const ActorPass&) = delete;
};

inline float cameraBlend(std::uint32_t elapsed)
{
    return 1.0f - std::pow(0.9f, static_cast<float>(elapsed) / tickMs);
}

// Sum the reference's successive increments without counting repeated draws.
inline float cumulativeSteps(float age)
{
    const float whole = std::floor(age);
    return (whole + 1.0f) * (age - whole * 0.5f);
}

inline std::uint32_t fadeAmount(std::uint32_t elapsed)
{
    const auto steps = (std::min)(elapsed / 16u, 23u);
    return steps * (steps + 1u) / 2u;
}
} // namespace ro::animation
