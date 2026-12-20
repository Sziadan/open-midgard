#pragma once

#include <array>
#include <cstddef>

namespace ro::scene {
// Render thread only. The scope restores the previous pass on failed
// overlay setup as well as on success.
enum class Pass { Opaque, Ground, Actor, Effects, Overlay, Count };
inline Pass pass = Pass::Overlay;
// Optional non-blocking hint only. The normal frame wait remains authoritative.
bool PriorFrameBusy();
// Before an external writer modifies a texture sampled by the previous frame.
bool BeginPendingTransfers();
// Only set around the first draw of the paired GPU comparison fixture.
inline bool referenceCapture = false;
struct PassScope {
    Pass previous = pass;
    ~PassScope() { pass = previous; }
};
// A strip (0,1,2,3) reverses winding on the second triangle. Preserve
// both the diagonal and the original provoking vertex for each triangle.
inline constexpr std::size_t maxFaces = 1024;
inline constexpr auto quadIndices = [] {
    std::array<unsigned short, maxFaces * 6> out{};
    for (std::size_t i = 0; i < maxFaces; ++i) {
        const auto v = static_cast<unsigned short>(i * 4);
        out[i*6] = v;     out[i*6+1] = v+1; out[i*6+2] = v+2;
        out[i*6+3] = v+1; out[i*6+4] = v+3; out[i*6+5] = v+2;
    }
    return out;
}();
static_assert(maxFaces * 4 <= 65536);
}
