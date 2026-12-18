#pragma once

namespace ro::fog {
// Ref/Renderer.cpp maps normalized table entries onto the 10..1500 depth range.
constexpr float PlaneDistance(float normalized, float zoomOffset)
{
    return 10.0f + 1490.0f * normalized + zoomOffset;
}

constexpr float referenceDistance = 500.0f;

struct Range {
    float start;
    float end;
};

// Work in normalized map units once at map load. Treat 25% as the start
// of dense fog and ease toward 35%, retaining differences between maps.
// Solve for a later start while retaining the map's full-fog distance.
constexpr Range AdaptRange(float start, float end)
{
    constexpr float focus = (referenceDistance - 10.0f) / 1490.0f;
    constexpr float threshold = 0.25f;
    constexpr float headroom = 0.10f;
    if (start >= focus || end < start) return {start, end};

    // Some tables specify a hard cutoff in front of the player (Veins).
    // Leave room for a gradient behind the player in that case.
    const float farPlane = end > focus ? end : focus + 250.0f / 1490.0f;
    const float amount = end > focus ? (focus - start) / (end - start) : 1.0f;
    if (amount <= threshold) return {start, end};

    const float excess = amount - threshold;
    const float target = threshold + headroom * excess / (headroom + excess);
    return {(focus - target * farPlane) / (1.0f - target), farPlane};
}

// Beyond the default outdoor distance, the camera moves away from the
// subject. Move both fog planes equally, preserving the map's falloff.
constexpr float ZoomOffset(float cameraDistance)
{
    return cameraDistance > referenceDistance ? cameraDistance - referenceDistance : 0.0f;
}
}
