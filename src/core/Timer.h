#pragma once

#include <cstdint>

namespace ro::timer {

// Order nearby timestamps on a wrapping clock, less than half a cycle apart.
constexpr std::int32_t TickDelta(std::uint32_t tick, std::uint32_t origin)
{
    const std::uint32_t delta = tick - origin;
    return delta < 0x80000000u ? static_cast<std::int32_t>(delta)
        : static_cast<std::int32_t>(static_cast<std::int64_t>(delta) - 0x100000000LL);
}

}
//===========================================================================
// Timer.h  –  Frame-timing utilities
// Clean C++17 rewrite.
//===========================================================================

// Initialize the frame timer.
// freq – target frames per second (typically 60).
void InitTimer(unsigned int freq);

// Reset the frame timer base to the current time.
void ResetTimer();

// Return the number of frames that should be processed this update.
// Returns 1 when frame-skipping is disabled (g_frameskip == 0).
unsigned long GetSkipFrameCount();

// Set by the game-mode update to the number of logic steps this frame.
// Effect processing uses it the way CGameMode::OnUpdate writes g_isSkipFrame.
extern int g_isSkipFrame;

// Returns 1 (stub: was originally meant to suppress scene rendering
// if behind schedule, but the original implementation always returned 1).
int SkipSceneRendering();
