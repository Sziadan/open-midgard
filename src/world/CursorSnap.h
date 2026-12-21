#pragma once

namespace ro::cursor {
enum class SnapActor { None, Monster, Companion };

// Keep the initial center relative to the actor's feet. Animated sprite
// bounds still decide what the mouse hits, but no longer drive the cursor.
struct ActorSnapAnchor {
    unsigned gid = 0;
    float offsetX = 0, offsetY = 0, depthScale = 0;
};

// Pets share the wild monster's job. Older packets can mark them through head type alone.
template<class Actor>
inline bool IsPetActor(const Actor& actor) {
    return !actor.m_isPc && (actor.m_objectType == 7
        || (actor.m_objectType != 9 && actor.m_job > 1000 && actor.m_job < 4000 && actor.m_headType == 100));
}

struct PickRect { float left, top, right, bottom; };

// Ref Item::SetRenderInfo (34), GameActor::SetRenderInfo (40): integer
// half-padding grows small pick records without inflating large sprites.
inline PickRect ExpandPickRect(PickRect rect, float screenXFactor, int minimum) {
    const int size = static_cast<int>(screenXFactor * minimum);
    const int width = static_cast<int>(rect.right - rect.left);
    const int height = static_cast<int>(rect.bottom - rect.top);
    if (width < size) {
        const int padding = (size - width) / 2;
        rect.left -= padding; rect.right += padding;
    }
    if (height < size) {
        const int padding = (size - height) / 2;
        rect.top -= padding; rect.bottom += padding;
    }
    return rect;
}
}
