#pragma once

#include <vector>
#include <memory>

// Poll from the login thread. Never waits for the background job.
bool WarmSpriteFilter();

// Straight-alpha ARGB, as used for composed in-world sprites.
struct SpriteRegion {
    const unsigned int* pixels = nullptr;
    int width = 0, height = 0;
    std::shared_ptr<const std::vector<unsigned int>> scaled;
};
void UpscaleSpriteRegions(SpriteRegion* regions, int count, int pitch, int scale);

bool CanSplitSpritePixels(const unsigned int* pixels, int width, int height, int pitch, int scale);
