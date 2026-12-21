#pragma once

namespace ro::cursor {
// Scan the cached screen bounds in front-to-back order. Direct picks (even
// invalid ones) take precedence. Only empty space gets proximity assistance.
template<class Entries, class Actor, class Eligible>
const typename Entries::value_type* SkillSnapEntry(const Entries& entries, const Actor* direct,
    int x, int y, float scale, Eligible eligible)
{
    const float radius = 10.f * scale;
    float best = radius * radius;
    const typename Entries::value_type* nearest = nullptr;
    for (auto it = entries.rbegin(); it != entries.rend(); ++it) {
        if (!it->actor) continue;
        if (direct) {
            if (it->actor == direct) return eligible(*direct) ? &*it : nullptr;
            continue;
        }
        const float dx = x < it->left ? it->left - x : x > it->right ? x - it->right : 0.f;
        const float dy = y < it->top ? it->top - y : y > it->bottom ? y - it->bottom : 0.f;
        const float distance = dx * dx + dy * dy;
        if (distance < best && eligible(*it->actor)) {
            nearest = &*it;
            best = distance;
        }
    }
    return nearest;
}
}
