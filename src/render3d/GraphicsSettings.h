#pragma once

#include "RenderBackend.h"

#include <vector>

enum class WindowMode {
    Windowed = 0,
    Fullscreen,
    BorderlessFullscreen,
};

enum class AntiAliasingMode {
    None = 0,
    FXAA,
    SMAA,
};

enum class SmaaPreset {
    High = 0,
};

enum class SpriteFilterMode {
    Smooth = 0,
    Sharp,
};

enum class TextureUpscaleAlgorithm {
    Automatic = 0,
    Xbrz,
};

struct GraphicsSettings {
    int width;
    int height;
    WindowMode windowMode;
    int textureUpscaleFactor;
    TextureUpscaleAlgorithm textureUpscaleAlgorithm;
    int anisotropicLevel;
    AntiAliasingMode antiAliasing;
    bool verticalSync;
    bool ssaoEnabled;
    bool confusionWaves;
    SpriteFilterMode spriteFilter;
    int frameLimit;
    int renderScalePercent;

    // Zero map overrides follow the existing texture settings in older INIs.
    int mapUpscale = 0;
    int mapAlgorithm = 0;
    int mapMipmaps = 0;
    int mapSharpness = 1;
    int sharpening = 0;
    int aoQuality = 1;
    int aoStrength = 100;
    int fogStrength = 100;
    int objectOpacity = 60;
    int shadowStyle = 0;
    int bloom = 0;
    int gammaPercent = 100;
    int contrast = 100;
    int vibrancy = 0;
    int damageNumberTheme = 0;

    int mapFactor() const { return mapUpscale ? mapUpscale : textureUpscaleFactor; }
    TextureUpscaleAlgorithm mapFilter() const {
        return mapAlgorithm ? static_cast<TextureUpscaleAlgorithm>(mapAlgorithm - 1) : textureUpscaleAlgorithm;
    }
    bool needsColorPass() const {
        return sharpening || bloom || gammaPercent != 100 || contrast != 100 || vibrancy;
    }
};

struct GraphicsControl {
    const char* key;
    int GraphicsSettings::*field;
    int minimum, maximum, step;
    bool restart;
};
inline constexpr GraphicsControl graphicsControls[] = {
    {"MapUpscale", &GraphicsSettings::mapUpscale, 0, 4, 1, true},
    {"MapAlgorithm", &GraphicsSettings::mapAlgorithm, 0, 2, 1, true},
    {"MapMipmaps", &GraphicsSettings::mapMipmaps, 0, 1, 1, true},
    {"MapSharpness", &GraphicsSettings::mapSharpness, 0, 2, 1, true},
    {"Sharpening", &GraphicsSettings::sharpening, 0, 3, 1, false},
    {"SSAOQuality", &GraphicsSettings::aoQuality, 0, 3, 1, false},
    {"SSAOStrength", &GraphicsSettings::aoStrength, 0, 100, 5, false},
    {"FogStrength", &GraphicsSettings::fogStrength, 0, 100, 5, false},
    {"ObjectOpacity", &GraphicsSettings::objectOpacity, 20, 100, 5, false},
    {"ShadowStyle", &GraphicsSettings::shadowStyle, 0, 2, 1, true},
    {"Bloom", &GraphicsSettings::bloom, 0, 3, 1, false},
    {"GammaPercent", &GraphicsSettings::gammaPercent, 70, 150, 5, false},
    {"Contrast", &GraphicsSettings::contrast, 75, 125, 5, false},
    {"Vibrancy", &GraphicsSettings::vibrancy, 0, 100, 5, false},
    {"DamageNumberTheme", &GraphicsSettings::damageNumberTheme, 0, 1, 1, false},
};

GraphicsSettings LoadGraphicsSettings();
bool SaveGraphicsSettings(const GraphicsSettings& settings);
GraphicsSettings GetDefaultGraphicsSettings();
const GraphicsSettings& GetCachedGraphicsSettings();
void RefreshGraphicsSettingsCache();
void SanitizeGraphicsSettings(GraphicsSettings* settings);

bool DoesBackendSupportWindowMode(RenderBackendType backend, WindowMode mode);
bool DoesBackendSupportResolutionSelection(RenderBackendType backend);
bool DoesBackendSupportTextureUpscaling(RenderBackendType backend);
bool DoesBackendSupportSsao(RenderBackendType backend);
bool DoesBackendSupportAnisotropicFiltering(RenderBackendType backend);
bool DoesBackendSupportAntiAliasing(RenderBackendType backend);
bool DoesBackendSupportRenderScale(RenderBackendType backend);
void GetSceneRenderSize(int windowWidth, int windowHeight, int* outWidth, int* outHeight);
bool GraphicsSettingsUseOffscreenScene(RenderBackendType backend);
std::vector<AntiAliasingMode> GetSupportedAntiAliasingModesForBackend(RenderBackendType backend);
bool DoesBackendSupportAntiAliasingMode(RenderBackendType backend, AntiAliasingMode mode);
AntiAliasingMode GetEffectiveAntiAliasingModeForBackend(RenderBackendType backend, AntiAliasingMode requestedMode);
SmaaPreset GetDefaultSmaaPreset();
const char* GetSmaaPresetName(SmaaPreset preset);
void ClampGraphicsSettingsToBackend(RenderBackendType backend, GraphicsSettings* settings);
WindowMode GetEffectiveWindowModeForBackend(RenderBackendType backend, WindowMode requestedMode);
bool GraphicsSettingsRequireRestart(const GraphicsSettings& current, const GraphicsSettings& pending);
