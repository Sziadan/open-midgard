#pragma once

namespace ro::item {
// Ref CItem::Render uses zoom 1 for the body, with CRenderer::GetPixelRatio.
// Keep the previous screen size as a readability floor at distant zooms.
inline constexpr float GroundItemScale(float hpc, float oow)
{
    const float projected = oow * hpc * 0.14285715f;
    return projected > 1.6f ? projected : 1.6f;
}
}
