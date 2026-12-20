#pragma once
#include "MapPixelTypes.h"
#include <functional>
#include "render3d/GraphicsSettings.h"

class CTexture;
namespace ro::maptex {
struct Prepared {
    Pixels source;
    Result scaled;
    Pixels mips;
    Pixels coverage;
    unsigned factor = 1;
    TextureUpscaleAlgorithm algorithm{};
    Hit hit = Hit::Miss;
    double maskMs = 0, filterMs = 0, cacheMs = 0;
};
struct PackedAtlas {
    Result raw;
    std::vector<char> packed;
    size_t bytes() const { return raw ? raw->capacity() * sizeof(unsigned) : packed.capacity(); }
    void store(Result pixels);
    Result restore(size_t count) const;
};
void FilterBillboard(Prepared& job, int width, int height, bool foreground = false);
Result PrepareLightmap(const Pixels& pixels, int edge, unsigned factor, Hit& hit);
bool GroundColor(const unsigned char* data, unsigned length, unsigned& color, Hit& hit,
                 const std::function<bool(unsigned&)>& decode);
void UploadLightmap(CTexture& tex, const Pixels& pixels, int edge);
void StartCache();
void ReportCache();
void FinishCache();
unsigned Factor(int width, int height, bool mapSurface = false);
void Scale(Prepared& job, int width, int height, bool masked);
bool Upload(CTexture& tex, const Prepared& job, int width, int height, bool masked);
}
