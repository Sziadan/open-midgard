#pragma once
#include <cstdint>

namespace ro::visual {
// Ref advances these visuals per presented frame with vsync. Use a nominal
// 60 Hz display, independent of both the uncapped renderer and game logic.
struct FrameClock {
    std::uint32_t lastMs = 0;
    unsigned remainder = 0;
    bool started = false;

    unsigned advance(std::uint32_t now) {
        if (!started) {
            started = true;
            lastMs = now;
            return 0;
        }
        // Unsigned elapsed time also handles timeGetTime() rollover.
        const auto scaled = (now - lastMs) * 60ull + remainder;
        lastMs = now;
        remainder = static_cast<unsigned>(scaled % 1000);
        return static_cast<unsigned>(scaled / 1000);
    }
};

struct AuraClock {
    FrameClock clock;
    unsigned layers = 0;

    // Hold the same starting phase across duplicate render frames. Each
    // elapsed reference frame advances once per previously drawn layer.
    void begin(std::uint32_t now, std::uint8_t& phase) {
        phase = static_cast<std::uint8_t>((phase + (clock.advance(now) % 181) * layers) % 181);
        layers = 0;
    }
    unsigned nextLayer(unsigned phase) { return (phase + ++layers) % 181; }
    void pause(std::uint8_t& phase) {
        if (!clock.started) return;
        phase = static_cast<std::uint8_t>((phase + layers) % 181);
        *this = {};
    }
};
}
