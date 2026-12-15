#pragma once

#include <vector>

// Straight-alpha ARGB, as used for composed in-world sprites.
bool UpscaleSpritePixels(const unsigned int* pixels, int width, int height, int pitch,
                         int scale, std::vector<unsigned int>& output);
