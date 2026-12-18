#pragma once

#include <algorithm>
#include <cmath>

// Project a clearance in world units so it does not grow with camera distance.
inline float ActorSpriteDepth(float anchorOow, float floorClearance = 1.0f)
{
    constexpr float nearPlane = 10.0f;
    constexpr float farPlane = 1500.0f;
    const float distance = (std::max)(nearPlane, 1.0f / anchorOow - floorClearance);
    return (std::min)(1.0f, (farPlane / (farPlane - nearPlane)) * (distance - nearPlane) / distance);
}

// A horizontal ring above the floor intersects each camera ray sooner
// than the floor does. Scale reciprocal depth by the ratio of the two
// plane distances, without moving the artwork or changing its texture W.
inline float GroundRingDepthScale(float eyeHeight, float ringOffsetY)
{
    return eyeHeight > -ringOffsetY ? (eyeHeight + ringOffsetY) / eyeHeight : 1.0f;
}

// Only depth follows an upright plane through the feet. Screen coordinates
// and texture W stay camera-facing so the artwork is not foreshortened.
struct UprightSpriteDepth {
    float baseY;
    float baseOow;
    float slope;
    float floorSlope;

    UprightSpriteDepth(float y, float oow, float centerY, float focalLength,
        float verticalY, float verticalZ)
        : baseY(y), baseOow(oow)
    {
        // Along world vertical, viewZ * verticalY - viewY * verticalZ is constant.
        // Solving after perspective division makes reciprocal depth linear in Y.
        const float span = focalLength * verticalY - (y - centerY) * verticalZ;
        slope = span > 0.001f ? verticalZ / span : 0.0f;

        // On the horizontal plane through the anchor, viewY * verticalY
        // + viewZ * verticalZ is constant. Its reciprocal depth increases
        // down the screen, even for an actor away from the screen center.
        const float floorSpan = focalLength * verticalZ + (y - centerY) * verticalY;
        floorSlope = floorSpan > 0.001f ? verticalY / floorSpan : 0.0f;
    }

    float at(float screenY) const
    {
        const float height = (std::max)(0.0f, baseY - screenY);
        const float oow = baseOow * (1.0f + height * slope);
        return (std::min)(ActorSpriteDepth(baseOow), ActorSpriteDepth(oow, 0.25f));
    }

    float atActorCorner(float screenY) const
    {
        if (screenY <= baseY || floorSlope <= 0.0f) return at(screenY);

        // Project the toes just in front of the floor. Keep the existing
        // clearance for small overhangs and bound the correction to one
        // walk cell for oversized sprites or a nearly horizontal camera.
        const float floorOow = baseOow * (1.0f + (screenY - baseY) * floorSlope);
        return std::clamp(ActorSpriteDepth(floorOow, 0.5f),
            ActorSpriteDepth(baseOow, 5.0f), ActorSpriteDepth(baseOow));
    }
};

inline float SampleActorShellDepth(float y, float topY, float bottomY,
    float topZ, float bottomZ)
{
    const float t = bottomY != topY ? (y - topY) / (bottomY - topY) : 0.0f;
    const float ownerZ = (std::max)(0.0f,
        topZ + (bottomZ - topZ) * t);
    // Match the owner's depth plane, including beyond its cropped bounds.
    // One representable step puts the shell in front without defeating scene depth.
    return std::nextafter(ownerZ, 0.0f);
}
