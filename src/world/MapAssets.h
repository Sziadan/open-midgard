#pragma once

#include <array>
#include <string>
#include <memory>

class CTexture;
class C3dGround;
class C3dWorldRes;
class AssetReadAhead;

// Only accessed on the renderer thread. A texture reference can survive
// a map cache hit, but never a texture manager reset.
unsigned long long MapTextureGeneration();

void StageFirstMapModels(const C3dWorldRes& world, AssetReadAhead& batch);


// Destinations belong to the map builder and stay stable until finish().
class MapTextureQueue {
public:
    explicit MapTextureQueue(bool masked);
    ~MapTextureQueue();
    void enqueue(const std::string& name, const std::string& path, CTexture*& destination);
    void finish();
private:
    struct State;
    std::unique_ptr<State> state;
};
void WarmMapEnvironment(const C3dGround& ground, int weatherEffect);

inline const std::array<const char*, 3>& MapWeatherTextures(bool fog)
{
    static constexpr std::array<const char*, 3> kFogTextures = {
        "effect\\fog1.tga",
        "effect\\fog2.tga",
        "effect\\fog3.tga",
    };
    static constexpr std::array<const char*, 3> kCloudTextures = {
        "effect\\cloud4.tga",
        "effect\\cloud1.tga",
        "effect\\cloud2.tga",
    };

    return fog ? kFogTextures : kCloudTextures;
}
