#pragma once

#include "Mode.h"

namespace ro::cursor {

// Ref CMode::DrawMouseCursor uses 24 ms ticks, independent of ACT delays.
constexpr u32 frameDuration(CursorAction action)
{
    switch (action) {
    case CursorAction::Attack: return 20 * 24;
    case CursorAction::Portal: return 10 * 24;
    case CursorAction::Item: return 24;
    case CursorAction::SkillTarget: return 6 * 24;
    case CursorAction::SkillTargetAlt: return 3 * 24;
    default: return 4 * 24;
    }
}

constexpr bool isHand(CursorAction action)
{
    return action == CursorAction::UiHand || action == CursorAction::Item;
}

struct ButtonClock {
    bool down = false;
    u32 pressedAt = 0;

    void update(bool pressed, u32 now)
    {
        if (pressed && !down) pressedAt = now;
        down = pressed;
    }

    u32 elapsed(CursorAction action, u32 start, u32 now) const
    {
        if (!isHand(action)) return now - start;
        if (!down) return 0;
        // Restart if we entered a new hand action during a press.
        return now - pressedAt < now - start ? now - pressedAt : now - start;
    }
};

constexpr int motionIndex(CursorAction action, u32 elapsed, int count)
{
    if (count <= 1) return 0;
    const auto frame = elapsed / frameDuration(action);
    if (action == CursorAction::Talk || isHand(action))
        return frame < static_cast<u32>(count) ? static_cast<int>(frame) : count - 1;
    return static_cast<int>(frame % static_cast<u32>(count));
}

} // namespace ro::cursor
