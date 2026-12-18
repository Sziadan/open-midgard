#pragma once

#include "render3d/RenderDevice.h"
#include <tuple>

// Non-owning configuration only. A matching image address alone does not
// imply the same device, format, dimensions or incoming resource state.
struct QtNativeTarget {
    QtUiRenderTargetInfo info{};
    int width = 0, height = 0;
    bool mirrored = false;

    auto key() const {
        return std::tie(info.backend, info.graphicsInstance, info.graphicsPhysicalDevice,
            info.graphicsDevice, info.graphicsQueueOrContext, info.queueFamilyIndex,
            info.colorTarget, info.colorTargetView, info.colorFormat, info.colorImageLayout,
            info.colorTargetState, info.targetSampleCount, info.minimumFeatureLevel,
            info.adapterLuidLow, info.adapterLuidHigh, width, height, mirrored);
    }

    bool matches(const QtNativeTarget& other) const {
        return info.available && other.info.available && info.colorTarget && key() == other.key();
    }
};
