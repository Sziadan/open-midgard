#pragma once

#include <cstdint>

// RSM playback uses integer keyframe units per reference frame. Keep the
// fractional tick remainder, even when a distant model skips pose updates.
class ModelAnimationClock {
public:
    void start(std::uint32_t now) {
        if (!started) {
            last = now;
            started = true;
        }
    }

    int sample(std::uint32_t now, int frame, int type, int length, float speed) {
        start(now);
        const auto elapsed = now - last; // unsigned millisecond clock wraps
        last = now;
        const auto scaled = elapsed * 60ull + remainder;
        remainder = scaled % 1000;
        const auto ticks = scaled / 1000;
        if (!ticks || length <= 0 || speed <= 0 || !(speed <= 100.0f)) return frame;
        // Ref/3dActor.cpp OnProcess truncates on every step, then either
        // wraps or keeps the last reachable pose before the end.
        const auto step = static_cast<unsigned>(speed * 100.0);
        if (!step) return frame;
        if (type == 2) return static_cast<int>((frame + ticks * step) % length);
        if (type == 1 && frame < length) {
            const unsigned remaining = (length - 1 - frame) / step;
            return frame + static_cast<int>((ticks < remaining ? ticks : remaining) * step);
        }
        return frame;
    }

private:
    std::uint32_t last = 0;
    unsigned remainder = 0;
    bool started = false;
};
