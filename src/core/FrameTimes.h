#pragma once
#include <algorithm>
#include <array>
#include <chrono>
#include <cstddef>

namespace ro {
// Render thread only. Keep timings for the current frame, including time
// between iterations that is invisible to the rendering counters.
struct FrameTrace {
    using Clock = std::chrono::steady_clock;
    enum Stage { Loop, Events, Setup, Network, Update, Windows, Preflight, Begin,
                 Overlay, World, Draw, Present, Tail, Count };
    Clock::time_point last{};
    double ms[Count]{};
    bool active = false;
    bool loading = false;
    int packets = 0;

    void start(Clock::time_point previous) {
        active = previous != Clock::time_point{};
        if (!active) return;
        std::fill_n(ms, Count, 0.0);
        loading = false;
        packets = 0;
        last = previous;
        mark(Loop);
    }
    void mark(Stage stage) {
        if (!active) return;
        const auto now = Clock::now();
        ms[stage] += std::chrono::duration<double, std::milli>(now - last).count();
        last = now;
    }
};
inline FrameTrace frameTrace;

struct FrameTimes {
    static constexpr unsigned capacity = 2048;
    std::array<double, capacity> ms;
    unsigned count = 0;
    double sum = 0;
    unsigned over8 = 0, over16 = 0, over33 = 0;

    bool add(double elapsed) {
        ms[count++] = elapsed;
        sum += elapsed;
        over8 += elapsed > 1000.0 / 120;
        over16 += elapsed > 1000.0 / 60;
        over33 += elapsed > 1000.0 / 30;
        return count == capacity;
    }

    template<class Report>
    void flush(Report report) {
        if (!count) return;
        std::sort(ms.begin(), ms.begin() + count);
        // Nearest rank, including partial windows at map changes and shutdown.
        const auto rank = [&](unsigned permille) {
            return ms[(count * permille + 999) / 1000 - 1];
        };
        report(count, sum / count, rank(500), rank(950), rank(990), rank(999),
               ms[count - 1], over8, over16, over33);
        count = over8 = over16 = over33 = 0;
        sum = 0;
    }
};
}
