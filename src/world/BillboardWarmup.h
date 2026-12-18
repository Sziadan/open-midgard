#pragma once

#include <chrono>

// A decaying estimate lets speculative work resume after an expensive
// device allocation. Required frames always bypass this budget.
struct BillboardUploadBudget {
    int reserveUs = 100;
    bool uploaded = false;
    bool deferNext = false;
    std::chrono::microseconds beginFrame() {
        uploaded = false;
        const auto reserve = std::chrono::microseconds(deferNext ? 1000 : reserveUs);
        deferNext = false;
        reserveUs = 100 + (reserveUs - 100) * 7 / 8;
        return reserve;
    }
    void observe(std::chrono::microseconds elapsed) {
        uploaded = true;
        // Leave the next frame free after a costly device allocation.
        if (elapsed.count() >= 750) deferNext = true;
        if (elapsed.count() > reserveUs)
            reserveUs = elapsed.count() >= 1000 ? 1000 : int(elapsed.count());
    }
};
inline thread_local BillboardUploadBudget billboardUploadBudget;


// Render-thread diagnostics for the actor currently being built.
inline thread_local const char* billboardFrameSource = "other";

struct BillboardWarmupProgress {
    int motionCount = 0;
    int nextMotion = 0;
    int remaining = 0;

    void Start(int count, int currentMotion)
    {
        motionCount = count;
        nextMotion = (currentMotion + 1) % count;
        remaining = count - (currentMotion >= 0 ? 1 : 0);
    }

    int Next()
    {
        if (remaining <= 0) {
            return -1;
        }
        const int motion = nextMotion;
        nextMotion = (nextMotion + 1) % motionCount;
        --remaining;
        return motion;
    }
};
