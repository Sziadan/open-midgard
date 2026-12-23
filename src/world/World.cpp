#include "core/AnimationTiming.h"
#include "world/GroundItemScale.h"
#include "world/MapAssets.h"
#include "render3d/GraphicsSettings.h"
#include <chrono>
#include "../core/AssetReadAhead.h"
#if !RO_PLATFORM_WINDOWS
#include "core/MapDirectoryCache.h"
#endif
#include "World.h"
#include "EffectTool.h"
#include <memory>
#include "GroundProjection.h"
#include "render/SceneBatch.h"
#include <atomic>
#include "core/WorkerPool.h"
#include "BillboardWarmup.h"
#include "core/SettingsIni.h"
#include "ui/UIRechargeGage.h"
#include "ActorSpriteDepth.h"
#include "world/CursorSnap.h"
#include "world/GameActor.h"
#include "ui/UIChatRoomEntry.h"
#include "ui/UiScale.h"
#include "world/ActorTint.h"
#include "world/MsgEffect.h"
#include "world/3dActor.h"
#include "world/Gr2Monster.h"
#include "world/MapLighting.h"
#include "world/RagEffect.h"
#include "gamemode/GameMode.h"
#include "gamemode/View.h"
#include "DebugLog.h"
#include "render/Prim.h"
#include "render/Renderer.h"
#include "render/DC.h"
#include "render3d/Device.h"
#include "render3d/RenderDevice.h"
#include "core/File.h"
#include "core/ClientInfoLocale.h"
#include "core/GuildFlagTexture.h"
#include "core/Timer.h"
#include "res/ActRes.h"
#include "res/GndRes.h"
#include "res/ModelRes.h"
#include "res/Res.h"
#include "res/Sprite.h"
#include "res/Texture.h"
#include "res/WorldRes.h"
#include "session/Session.h"
#include "session/MapActorId.h"
#include "main/WinMain.h"
#include "ui/UIPcGage.h"

#include <mmsystem.h>
#include <windows.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <deque>
#include <list>
#include "res/MapScale.h"
#include <cctype>
#include <iterator>
#include <map>
#include <string>
#include <vector>

CWorld g_world;

namespace {
double WorldNowMs()
{
    if (!DebugLogEnabled(DebugLogPerformance)) return 0.0;
    static LARGE_INTEGER freq = [] {
        LARGE_INTEGER value{};
        QueryPerformanceFrequency(&value);
        return value;
    }();
    LARGE_INTEGER now{};
    QueryPerformanceCounter(&now);
    return static_cast<double>(now.QuadPart) * 1000.0 / static_cast<double>(freq.QuadPart);
}

constexpr int kSceneGraphMaxLevel = 2;
constexpr float kNearPlane = 10.0f;
constexpr float kGroundSubmitNearPlane = 80.0f;
constexpr float kAttrTileDepthBias = 0.0010f;
constexpr float kMapObjectDepthBiasStep = 0.000010f;
constexpr unsigned int kMapObjectDepthBiasSlots = 8u;
constexpr float kPlayerBillboardWorldHeightScale = 2.0f;
constexpr float kNonPcBillboardScaleAnchorY = 110.0f;
constexpr int kActorLabelBaseYOffset = 4;
constexpr int kPlayerLabelBaseYOffset = 22;

bool IsCompanionLabelActor(const CGameActor* actor)
{
    if (!actor) {
        return false;
    }
    const int job = actor->m_job;
    return actor->m_objectType == 9 || (job >= 6001 && job <= 6047);
}

int ResolveActorLabelBaseYOffset(const CGameActor* actor)
{
    // Homunculus/mercenary use the same under-feet gap as the local player so
    // player-style HP/SP bars and hover names clear the sprite.
    if (actor && (actor->m_isPc || IsCompanionLabelActor(actor))) {
        return kPlayerLabelBaseYOffset;
    }
    return kActorLabelBaseYOffset;
}
constexpr int kActorSpeechBubbleHeadGapPx = 26;
constexpr int kActorSpeechBubbleMinOffsetPx = 88;
constexpr int kActorSpeechBubbleMaxOffsetPx = 164;
constexpr unsigned short kGroundQuadIndices[6] = { 0, 1, 2, 0, 2, 3 };
constexpr bool kSubmitGroundSideFaces = true;
constexpr bool kDebugGroundFlatColors = false;
constexpr bool kDebugGroundCanonicalUvs = false;
constexpr bool kDebugGroundTestTexture = false;
constexpr bool kRejectOversizedGroundFaces = false;
constexpr bool kLogGnd = false;
constexpr bool kLogGround = false;
constexpr unsigned int kGroundLightmapUpscaleFactor = 2u;
constexpr int kLightmapEdge = 8;
constexpr int kLightmapAtlasEdge = 256;
constexpr float kPortalBaseHeightOffset = 0.05f;
constexpr int kPortalAuraParticleCount = 36;
constexpr int kPortalWindParticleCount = 24;
constexpr int kPortalRingSegments = 32;
constexpr float kPortalGroundDepthBias = 0.0002f;
constexpr float kFixedEffectBaseHeightOffset = 0.0f;
constexpr float kBackgroundObjectCullNearZ = kNearPlane;
constexpr float kBackgroundObjectCullFarZ = 6000.0f;
constexpr float kBackgroundObjectCullPadding = 32.0f;
constexpr float kBackgroundTinyPropCullNearZ = 250.0f;
constexpr float kBackgroundTinyPropCullFarZ = 900.0f;
constexpr float kBackgroundTinyPropMinProjectedRadiusNear = 18.0f;
constexpr float kBackgroundTinyPropMinProjectedRadiusFar = 36.0f;
constexpr float kBackgroundSmallPropCullNearZ = 600.0f;
constexpr float kBackgroundSmallPropCullFarZ = 1400.0f;
constexpr float kBackgroundSmallPropMinProjectedRadiusNear = 10.0f;
constexpr float kBackgroundSmallPropMinProjectedRadiusFar = 18.0f;
constexpr float kBackgroundMediumPropCullNearZ = 900.0f;
constexpr float kBackgroundMediumPropCullFarZ = 1800.0f;
constexpr float kBackgroundMediumPropMinProjectedRadiusNear = 6.0f;
constexpr float kBackgroundMediumPropMinProjectedRadiusFar = 12.0f;
constexpr u32 kBackgroundAnimNearInterval = 1;
constexpr u32 kBackgroundAnimMidInterval = 2;
constexpr u32 kBackgroundAnimFarInterval = 4;
constexpr u32 kBackgroundAnimVeryFarInterval = 8;
constexpr float kSkyboxActorScale = 30.0f;
constexpr float kSkyboxCameraHeightOffset = 1200.0f;
constexpr float kSkyboxAnimSpeed = 0.033333335f;
constexpr float kBackgroundAnimNearDistance = 30.0f;
constexpr float kBackgroundAnimMidDistance = 60.0f;
constexpr float kBackgroundAnimFarDistance = 120.0f;
constexpr u32 kWaterDefaultColor = 0x90FFFFFFu;
constexpr float kWaterTexUvScale = 0.25f;
constexpr u32 kWaterAnimationTicksPerSecond = 60;
constexpr int kLightmapsPerAtlasRow = kLightmapAtlasEdge / kLightmapEdge;
constexpr int kLightmapsPerAtlas = kLightmapsPerAtlasRow * kLightmapsPerAtlasRow;
constexpr float kGroundCullWidthFactor = 6.0f;
constexpr float kGroundCullHeightFactor = 6.0f;
constexpr int kGroundCullMarginTiles = 14;
constexpr int kLiquidDrawDistanceScale = 2;
constexpr int kJobWarpNpc = 0x2D;
constexpr int kJobWarpPortal = 0x80;
constexpr int kJobPreWarpPortal = 0x81;
constexpr float kActorShadowPixelRatioScale = 0.14285715f;
constexpr float kActorShadowSortBias = 0.00001f;

enum class PortalVisualStyle {
    Ready,
    WarpZone,
    Portal,
};

bool ContainsIgnoreCaseAscii(const char* text, const char* needle)
{
    if (!text || !needle || !*needle) {
        return false;
    }

    const size_t needleLength = std::strlen(needle);
    for (const char* cursor = text; *cursor; ++cursor) {
        size_t matchLength = 0;
        while (matchLength < needleLength) {
            const unsigned char textCh = static_cast<unsigned char>(cursor[matchLength]);
            if (!textCh) {
                return false;
            }

            const unsigned char needleCh = static_cast<unsigned char>(needle[matchLength]);
            const unsigned char foldedText = static_cast<unsigned char>(std::tolower(textCh));
            const unsigned char foldedNeedle = static_cast<unsigned char>(std::tolower(needleCh));
            if (foldedText != foldedNeedle) {
                break;
            }

            ++matchLength;
        }

        if (matchLength == needleLength) {
            return true;
        }
    }

    return false;
}

bool IsMonsterLikeHoverActor(const CGameActor* actor)
{
    if (!actor || actor->m_isPc != 0) {
        return false;
    }

    const int job = actor->m_job;
    return job >= 1000 && (job < 6001 || job > 6047);
}

bool IsUntargetableDeadHoverActor(const CGameActor* actor)
{
    if (!actor || actor->m_isPc != 0) {
        return false;
    }

    return actor->m_stateId == kGameActorDeathStateId;
}

float ComputePointToRectDistanceSq(float x, float y, float left, float top, float right, float bottom)
{
    const float dx = x < left ? (left - x) : (x > right ? (x - right) : 0.0f);
    const float dy = y < top ? (top - y) : (y > bottom ? (y - bottom) : 0.0f);
    return dx * dx + dy * dy;
}

vector3d NormalizeVec3(const vector3d& value);
vector3d ScaleVec3(const vector3d& value, float scale);
vector3d AddVec3(const vector3d& a, const vector3d& b);
vector3d CrossVec3(const vector3d& a, const vector3d& b);
bool ProjectPoint(const CRenderer& renderer, const matrix& viewMatrix, const vector3d& point, tlvertex3d* outVertex);
void SubmitScreenSpaceBillboard(const tlvertex3d& anchor,
    CTexture* texture,
    float centerOffsetX,
    float centerOffsetY,
    float width,
    float height,
    unsigned int color,
    D3DBLEND destBlend,
    float alphaSortKey,
    int renderFlags);
bool GetGroundItemScreenRect(const matrix& viewMatrix,
    const CItem& item,
    RECT* outRect,
    int* outCenterX,
    int* outTopY,
    int* outLabelY,
    float* outDepth)
{
    if (outRect) {
        std::memset(outRect, 0, sizeof(*outRect));
    }
    if (outCenterX) {
        *outCenterX = 0;
    }
    if (outTopY) {
        *outTopY = 0;
    }
    if (outLabelY) {
        *outLabelY = 0;
    }
    if (outDepth) {
        *outDepth = 1.0f;
    }

    if (!item.m_isVisible) {
        return false;
    }

    CItem* mutableItem = const_cast<CItem*>(&item);
    if (!mutableItem->EnsureBillboardTexture()
        || item.m_billboardTextureWidth <= 0
        || item.m_billboardTextureHeight <= 0) {
        return false;
    }

    // Cursor and label queries may repeat before the next renderer frame.
    // Camera, drop motion and the composed frame can still change in between.
    const auto position = item.GetBillboardPosition();
    auto& cache = item.m_projection;
    const bool current = cache.valid && cache.frame == g_renderer.m_curFrame
        && cache.position.x == position.x && cache.position.y == position.y && cache.position.z == position.z
        && cache.offsetX == g_renderer.m_xoffset && cache.offsetY == g_renderer.m_yoffset
        && cache.hpc == g_renderer.m_hpc && cache.vpc == g_renderer.m_vpc
        && cache.screenScale == g_renderer.m_screenXFactor
        && cache.width == item.m_billboardTextureWidth && cache.height == item.m_billboardTextureHeight
        && cache.anchorX == item.m_billboardAnchorX && cache.anchorY == item.m_billboardAnchorY
        && cache.opaque.left == item.m_billboardOpaqueBounds.left
        && cache.opaque.top == item.m_billboardOpaqueBounds.top
        && cache.opaque.right == item.m_billboardOpaqueBounds.right
        && cache.opaque.bottom == item.m_billboardOpaqueBounds.bottom
        && std::memcmp(cache.view.m, viewMatrix.m, sizeof(viewMatrix.m)) == 0;
    if (!current) {
        tlvertex3d projectedBase{};
        if (!ProjectPoint(g_renderer, viewMatrix, position, &projectedBase)) {
            return false;
        }

        const float itemScale = ro::item::GroundItemScale(g_renderer.m_hpc, projectedBase.oow);
        const float scaledAnchorX = static_cast<float>(item.m_billboardAnchorX) * itemScale;
        const float scaledAnchorY = static_cast<float>(item.m_billboardAnchorY) * itemScale;
        const float scaledWidth = static_cast<float>(item.m_billboardTextureWidth) * itemScale;
        const float scaledHeight = static_cast<float>(item.m_billboardTextureHeight) * itemScale;
        float left = projectedBase.x - scaledAnchorX;
        float top = projectedBase.y - scaledAnchorY;
        float right = left + scaledWidth;
        float bottom = top + scaledHeight;
        // Ignore transparent composition padding when anchoring labels/picking.
        const auto& opaque = item.m_billboardOpaqueBounds;
        if (opaque.right > opaque.left && opaque.bottom > opaque.top) {
            right = left + opaque.right * itemScale;
            bottom = top + opaque.bottom * itemScale;
            left += opaque.left * itemScale;
            top += opaque.top * itemScale;
        }
        if (!std::isfinite(left) || !std::isfinite(top) || !std::isfinite(right) || !std::isfinite(bottom)) {
            return false;
        }

        cache.frame = g_renderer.m_curFrame;
        cache.view = viewMatrix;
        cache.position = position;
        cache.offsetX = g_renderer.m_xoffset;
        cache.offsetY = g_renderer.m_yoffset;
        cache.hpc = g_renderer.m_hpc;
        cache.vpc = g_renderer.m_vpc;
        cache.screenScale = g_renderer.m_screenXFactor;
        cache.width = item.m_billboardTextureWidth;
        cache.height = item.m_billboardTextureHeight;
        cache.anchorX = item.m_billboardAnchorX;
        cache.anchorY = item.m_billboardAnchorY;
        cache.opaque = opaque;
        cache.rect = {
            static_cast<LONG>(std::lround(left)), static_cast<LONG>(std::lround(top)),
            static_cast<LONG>(std::lround(right)), static_cast<LONG>(std::lround(bottom))
        };
        cache.centerX = static_cast<int>(std::lround((left + right) * 0.5f));
        cache.depth = projectedBase.z;
        cache.pick = ro::cursor::ExpandPickRect(
            {static_cast<float>(cache.rect.left), static_cast<float>(cache.rect.top),
             static_cast<float>(cache.rect.right), static_cast<float>(cache.rect.bottom)}, cache.screenScale, 34);
        cache.valid = true;
    }
    if (outRect) *outRect = cache.rect;
    if (outCenterX) *outCenterX = cache.centerX;
    if (outTopY) *outTopY = cache.rect.top;
    if (outLabelY) *outLabelY = cache.rect.top;
    if (outDepth) *outDepth = cache.depth;
    return true;
}
float GroundCoordX(int x, int width, float zoom);
float GroundCoordZ(int y, int height, float zoom);

bool IsPortalLikeEffect(const C3dWorldRes::effectSrcInfo& effect)
{
    return effect.type == 80
        || effect.type == 81
        || ContainsIgnoreCaseAscii(effect.name, "portal")
        || ContainsIgnoreCaseAscii(effect.name, "warp");
}

bool IsPortalActorJob(int job)
{
    return job == kJobWarpNpc
        || job == kJobWarpPortal
        || job == kJobPreWarpPortal;
}

float ResolveFixedEffectRadius(const C3dWorldRes::effectSrcInfo& effect)
{
    const float paramRadius = (std::max)(std::fabs(effect.param[0]), std::fabs(effect.param[1]));
    if (IsPortalLikeEffect(effect) && paramRadius > 0.0f) {
        return (std::max)(4.0f, paramRadius * 0.4f);
    }

    if (paramRadius > 0.0f) {
        return (std::max)(0.9f, paramRadius * 0.05f);
    }

    return IsPortalLikeEffect(effect) ? 6.0f : 3.5f;
}

float ResolveFixedEffectHeight(const C3dWorldRes::effectSrcInfo& effect)
{
    if (effect.type == 44) {
        return 6.0f;
    }

    if (IsPortalLikeEffect(effect)) {
        return 4.0f;
    }

    return 2.5f;
}

COLORREF ResolveFixedEffectColor(const C3dWorldRes::effectSrcInfo& effect)
{
    if (IsPortalLikeEffect(effect)) {
        return RGB(86, 196, 255);
    }

    switch (effect.type % 4) {
    case 0: return RGB(255, 196, 86);
    case 1: return RGB(140, 226, 255);
    case 2: return RGB(196, 132, 255);
    default: return RGB(255, 142, 112);
    }
}

unsigned int PackPortalColor(unsigned int alpha, COLORREF color)
{
    return (alpha << 24)
        | (static_cast<unsigned int>(GetRValue(color)) << 16)
        | (static_cast<unsigned int>(GetGValue(color)) << 8)
        | static_cast<unsigned int>(GetBValue(color));
}

float WrapUnit(float value)
{
    value = std::fmod(value, 1.0f);
    if (value < 0.0f) {
        value += 1.0f;
    }
    return value;
}

CTexture* GetPortalParticleTexture(bool cloudTexture)
{
    static CTexture* glowTexture = nullptr;
    static CTexture* cloud = nullptr;

    CTexture*& texture = cloudTexture ? cloud : glowTexture;
    if (texture) {
        return texture;
    }

    constexpr int kTextureSize = 64;
    std::vector<unsigned int> pixels(static_cast<size_t>(kTextureSize) * static_cast<size_t>(kTextureSize), 0u);
    for (int y = 0; y < kTextureSize; ++y) {
        for (int x = 0; x < kTextureSize; ++x) {
            const float fx = (static_cast<float>(x) + 0.5f) / static_cast<float>(kTextureSize) * 2.0f - 1.0f;
            const float fy = (static_cast<float>(y) + 0.5f) / static_cast<float>(kTextureSize) * 2.0f - 1.0f;
            const float radius = std::sqrt(fx * fx + fy * fy);
            const float angle = std::atan2(fy, fx);

            float alpha = 0.0f;
            if (cloudTexture) {
                const float swirl = 0.5f + 0.5f * std::sin(angle * 3.0f + radius * 10.0f);
                const float plume = (std::max)(0.0f, 1.0f - radius);
                alpha = plume * plume * (0.45f + 0.55f * swirl);
            } else {
                const float core = (std::max)(0.0f, 1.0f - radius);
                const float ring = (std::max)(0.0f, 1.0f - std::fabs(radius - 0.58f) * 3.0f);
                alpha = (std::max)(core * core * core, ring * 0.85f);
            }

            const unsigned int alphaByte = static_cast<unsigned int>((std::min)(255.0f, alpha * 255.0f));
            pixels[static_cast<size_t>(y) * static_cast<size_t>(kTextureSize) + static_cast<size_t>(x)]
                = (alphaByte << 24)
                | (alphaByte << 16)
                | (alphaByte << 8)
                | alphaByte;
        }
    }

    texture = g_texMgr.CreateTexture(kTextureSize, kTextureSize, pixels.data(), PF_A8R8G8B8, false);
    return texture;
}

CTexture* GetPortalAuraTexture()
{
    static CTexture* auraTexture = nullptr;
    if (auraTexture) {
        return auraTexture;
    }

    constexpr int kTextureSize = 64;
    std::vector<unsigned int> pixels(static_cast<size_t>(kTextureSize) * static_cast<size_t>(kTextureSize), 0u);
    for (int y = 0; y < kTextureSize; ++y) {
        for (int x = 0; x < kTextureSize; ++x) {
            const float fx = (static_cast<float>(x) + 0.5f) / static_cast<float>(kTextureSize) * 2.0f - 1.0f;
            const float fy = (static_cast<float>(y) + 0.5f) / static_cast<float>(kTextureSize) * 2.0f - 1.0f;
            const float radius = std::sqrt(fx * fx + fy * fy);
            const float angle = std::atan2(fy, fx);
            const float streak = 0.5f + 0.5f * std::sin(angle * 6.0f + radius * 14.0f);
            const float core = (std::max)(0.0f, 1.0f - radius);
            const float alpha = core * core * (0.35f + 0.65f * streak);
            const unsigned int alphaByte = static_cast<unsigned int>((std::min)(255.0f, alpha * 255.0f));
            pixels[static_cast<size_t>(y) * static_cast<size_t>(kTextureSize) + static_cast<size_t>(x)]
                = (alphaByte << 24)
                | (alphaByte << 16)
                | (alphaByte << 8)
                | alphaByte;
        }
    }

    auraTexture = g_texMgr.CreateTexture(kTextureSize, kTextureSize, pixels.data(), PF_A8R8G8B8, false);
    return auraTexture;
}

// A light core stays visible in shadow while the dark keyline keeps it
// readable on pale stone. Mirror a rounded L into each corner of the tile.
CTexture* GetHoverTileTexture(const tlvertex3d* verts)
{
    // Keep detail close to the projected tile size. A single high-resolution
    // mask loses its outline to undersampling at the far end of the zoom range.
    const auto lengthSquared = [&](int i) {
        const float dx = verts[i].x - verts[0].x;
        const float dy = verts[i].y - verts[0].y;
        return dx * dx + dy * dy;
    };
    const float span = (std::max)(lengthSquared(1), lengthSquared(2));
    const int level = span < 22 * 22 ? 0 : span < 40 * 40 ? 1 : span < 85 * 85 ? 2 : 3;
    static CTexture* textures[4]{};
    auto& texture = textures[level];
    if (texture) return texture;

    const int size = 16 << level;
    const float radius = level == 0 ? 1.5f : level == 1 ? 2.0f : 3.0f;
    const float arm = size * 0.26f;
    std::vector<unsigned int> pixels(size * size);
    for (int y = 0; y < size; ++y) {
        for (int x = 0; x < size; ++x) {
            const float dx = (std::min)(x, size - 1 - x) + 0.5f;
            const float dy = (std::min)(y, size - 1 - y) + 0.5f;
            const float across = (std::min)(dx, dy) - radius;
            const float along = (std::max)(dx, dy);
            const float end = along - std::clamp(along, radius, arm);
            const float distance = std::sqrt(across * across + end * end);
            const float core = std::clamp(0.5f + radius * 0.44f - distance, 0.0f, 1.0f);
            const float cover = std::clamp(0.5f + radius - distance, 0.0f, 1.0f);
            const auto alpha = static_cast<unsigned>((190 + 52 * core) * cover);
            const auto red = static_cast<unsigned>(22 + 166 * core);
            const auto green = static_cast<unsigned>(55 + 185 * core);
            const auto blue = static_cast<unsigned>(89 + 166 * core);
            pixels[y * size + x] = (alpha << 24) | (red << 16) | (green << 8) | blue;
        }
    }
    texture = g_texMgr.CreateTexture(size, size, pixels.data(), PF_A8R8G8B8, false);
    return texture;
}

CTexture* GetPortalRingTexture()
{
    static CTexture* ringTexture = nullptr;
    if (ringTexture) {
        return ringTexture;
    }

    constexpr int kTextureSize = 128;
    std::vector<unsigned int> pixels(static_cast<size_t>(kTextureSize) * static_cast<size_t>(kTextureSize), 0u);
    for (int y = 0; y < kTextureSize; ++y) {
        for (int x = 0; x < kTextureSize; ++x) {
            const float fx = (static_cast<float>(x) + 0.5f) / static_cast<float>(kTextureSize) * 2.0f - 1.0f;
            const float fy = (static_cast<float>(y) + 0.5f) / static_cast<float>(kTextureSize) * 2.0f - 1.0f;
            const float radius = std::sqrt(fx * fx + fy * fy);
            const float angle = std::atan2(fy, fx);
            const float ring = (std::max)(0.0f, 1.0f - std::fabs(radius - 0.68f) * 10.0f);
            const float innerGlow = (std::max)(0.0f, 1.0f - std::fabs(radius - 0.48f) * 8.0f) * 0.35f;
            const float streak = 0.55f + 0.45f * std::sin(angle * 8.0f + radius * 18.0f);
            const float alpha = (ring + innerGlow) * streak;
            const unsigned int alphaByte = static_cast<unsigned int>((std::min)(255.0f, alpha * 255.0f));
            pixels[static_cast<size_t>(y) * static_cast<size_t>(kTextureSize) + static_cast<size_t>(x)]
                = (alphaByte << 24)
                | (alphaByte << 16)
                | (alphaByte << 8)
                | alphaByte;
        }
    }

    ringTexture = g_texMgr.CreateTexture(kTextureSize, kTextureSize, pixels.data(), PF_A8R8G8B8, false);
    return ringTexture;
}

CTexture* GetEffectTexture(const char* path)
{
    if (!path || !*path) {
        return nullptr;
    }

    static std::map<std::string, CTexture*> cache;
    static std::map<std::string, bool> loggedMissing;
    const std::string key(path);
    const auto it = cache.find(key);
    if (it != cache.end()) {
        return it->second;
    }

    CTexture* texture = g_texMgr.GetTexture(path, false);
    if (texture == &CTexMgr::s_dummy_texture) {
        texture = nullptr;
    }
    if (!texture && !loggedMissing[key]) {
        DbgError("[World] missing effect texture '%s'\n", path);
        loggedMissing[key] = true;
    }
    cache.emplace(key, texture);
    return texture;
}

CTexture* GetAngelWingTexture()
{
    return GetEffectTexture("data\\texture\\effect\\wing003.bmp");
}

CTexture* GetJobLevelTexture()
{
    return GetEffectTexture("data\\texture\\effect\\explosive_1_128.bmp");
}

void SetDebugTextureName(CTexture* texture, const char* name)
{
    if (!texture || !name || name[0] == '\0') {
        return;
    }

    std::strncpy(texture->m_texName, name, sizeof(texture->m_texName) - 1);
    texture->m_texName[sizeof(texture->m_texName) - 1] = '\0';
}

CTexture* CreateProceduralArrowProjectileTexture()
{
    constexpr int kWidth = 64;
    constexpr int kHeight = 16;
    std::vector<unsigned int> pixels(static_cast<size_t>(kWidth) * static_cast<size_t>(kHeight), 0u);
    for (int y = 0; y < kHeight; ++y) {
        for (int x = 0; x < kWidth; ++x) {
            float alpha = 0.0f;
            const float fy = static_cast<float>(y - kHeight / 2);
            if (x >= 8 && x < 44 && std::fabs(fy) <= 1.5f) {
                alpha = 0.85f;
            }
            if (x >= 42) {
                const float tip = static_cast<float>(x - 42) / 21.0f;
                const float maxOffset = 6.0f * (1.0f - tip);
                if (std::fabs(fy) <= maxOffset) {
                    alpha = 1.0f;
                }
            }
            if (x < 12 && std::fabs(fy) <= 3.0f) {
                alpha = (std::max)(alpha, 0.55f);
            }
            if (alpha <= 0.0f) {
                continue;
            }
            const unsigned int a = static_cast<unsigned int>(alpha * 255.0f);
            const unsigned int color = (a << 24) | 0x00F2E3C4u;
            pixels[static_cast<size_t>(y) * static_cast<size_t>(kWidth) + static_cast<size_t>(x)] = color;
        }
    }

    CTexture* texture = g_texMgr.CreateTexture(kWidth, kHeight, pixels.data(), PF_A8R8G8B8, false);
    SetDebugTextureName(texture, "__projectile_arrow__");
    return texture;
}

CTexture* CreateProceduralStoneProjectileTexture()
{
    constexpr int kSize = 32;
    std::vector<unsigned int> pixels(static_cast<size_t>(kSize) * static_cast<size_t>(kSize), 0u);
    const float center = (static_cast<float>(kSize) - 1.0f) * 0.5f;
    for (int y = 0; y < kSize; ++y) {
        for (int x = 0; x < kSize; ++x) {
            const float dx = static_cast<float>(x) - center;
            const float dy = static_cast<float>(y) - center;
            const float radius = std::sqrt(dx * dx + dy * dy);
            if (radius > 11.5f) {
                continue;
            }
            const float edge = (std::max)(0.0f, 1.0f - (radius / 11.5f));
            const unsigned int alpha = static_cast<unsigned int>((0.35f + edge * 0.65f) * 255.0f);
            const unsigned int shade = static_cast<unsigned int>(150.0f + edge * 70.0f);
            const unsigned int pixel = (alpha << 24) | (shade << 16) | (shade << 8) | (shade - 10);
            pixels[static_cast<size_t>(y) * static_cast<size_t>(kSize) + static_cast<size_t>(x)] = pixel;
        }
    }

    CTexture* texture = g_texMgr.CreateTexture(kSize, kSize, pixels.data(), PF_A8R8G8B8, false);
    SetDebugTextureName(texture, "__projectile_stone__");
    return texture;
}

CTexture* GetArrowProjectileTexture()
{
    static CTexture* texture = nullptr;
    static bool resolved = false;
    if (resolved) {
        return texture;
    }

    resolved = true;
    texture = CreateProceduralArrowProjectileTexture();
    if (!texture) {
        const char* candidates[] = {
            "data\\texture\\effect\\icearrow.tga",
            "data\\texture\\effect\\throw.bmp",
            "data\\texture\\effect\\spear.bmp",
            "data\\texture\\effect\\line.bmp",
        };
        for (const char* candidate : candidates) {
            texture = GetEffectTexture(candidate);
            if (texture) {
                break;
            }
        }
    }
    return texture;
}

CTexture* GetStoneProjectileTexture()
{
    static CTexture* texture = nullptr;
    static bool resolved = false;
    if (resolved) {
        return texture;
    }

    resolved = true;
    texture = CreateProceduralStoneProjectileTexture();
    if (!texture) {
        const char* candidates[] = {
            "data\\texture\\effect\\stone.tga",
            "data\\texture\\effect\\stone.bmp",
            "data\\texture\\effect\\stone64.bmp",
            "data\\texture\\effect\\throw.bmp",
        };
        for (const char* candidate : candidates) {
            texture = GetEffectTexture(candidate);
            if (texture) {
                break;
            }
        }
    }
    return texture;
}

struct ActorShadowResource {
    CTexture* texture = nullptr;
    float left = 0.0f;
    float top = 0.0f;
    float right = 0.0f;
    float bottom = 0.0f;
    unsigned int color = 0xFFFFFFFFu;
    float angle = 0.0f;
};

void UnpremultiplyShadowPixels(std::vector<unsigned int>& pixels)
{
    for (unsigned int& pixel : pixels) {
        const unsigned int alpha = (pixel >> 24) & 0xFFu;
        if (alpha == 0u || alpha == 255u) {
            continue;
        }

        unsigned int red = (pixel >> 16) & 0xFFu;
        unsigned int green = (pixel >> 8) & 0xFFu;
        unsigned int blue = pixel & 0xFFu;
        red = (std::min)(255u, (red * 255u + alpha / 2u) / alpha);
        green = (std::min)(255u, (green * 255u + alpha / 2u) / alpha);
        blue = (std::min)(255u, (blue * 255u + alpha / 2u) / alpha);
        pixel = (alpha << 24) | (red << 16) | (green << 8) | blue;
    }
}

bool FindOpaqueShadowBounds(const unsigned int* pixels, int width, int height, tagRECT* outBounds)
{
    if (!pixels || width <= 0 || height <= 0 || !outBounds) {
        return false;
    }

    int minX = width;
    int minY = height;
    int maxX = -1;
    int maxY = -1;
    for (int y = 0; y < height; ++y) {
        for (int x = 0; x < width; ++x) {
            const unsigned int alpha = (pixels[static_cast<size_t>(y) * static_cast<size_t>(width) + static_cast<size_t>(x)] >> 24) & 0xFFu;
            if (alpha == 0u) {
                continue;
            }
            minX = (std::min)(minX, x);
            minY = (std::min)(minY, y);
            maxX = (std::max)(maxX, x);
            maxY = (std::max)(maxY, y);
        }
    }

    if (maxX < minX || maxY < minY) {
        return false;
    }

    outBounds->left = minX;
    outBounds->top = minY;
    outBounds->right = maxX + 1;
    outBounds->bottom = maxY + 1;
    return true;
}

const ActorShadowResource* GetActorShadowResource()
{
    static ActorShadowResource s_shadowResource;
    static bool s_attemptedLoad = false;
    if (s_attemptedLoad) {
        return s_shadowResource.texture ? &s_shadowResource : nullptr;
    }
    s_attemptedLoad = true;

    CActRes* shadowAct = g_resMgr.GetAs<CActRes>("data\\sprite\\shadow.act");
    CSprRes* shadowSpr = g_resMgr.GetAs<CSprRes>("data\\sprite\\shadow.spr");
    const CMotion* shadowMotion = shadowAct ? shadowAct->GetMotion(0, 0) : nullptr;
    if (!shadowAct || !shadowSpr || !shadowMotion || shadowMotion->sprClips.empty()) {
        return nullptr;
    }

    const CSprClip& shadowClip = shadowMotion->sprClips[0];
    const SprImg* shadowImage = shadowSpr->GetSprite(shadowClip.clipType, shadowClip.sprIndex);
    if (!shadowImage) {
        return nullptr;
    }

    const int imageWidth = (std::max)(1, shadowImage->width);
    const int imageHeight = (std::max)(1, shadowImage->height);
    std::vector<unsigned int> pixels(static_cast<size_t>(imageWidth) * static_cast<size_t>(imageHeight), 0x00000000u);

    for (int y = 0; y < imageHeight; ++y) {
        for (int x = 0; x < imageWidth; ++x) {
            unsigned int srcColor = 0x00000000u;
            if (shadowClip.clipType == 0) {
                if (shadowImage->indices.empty()) {
                    continue;
                }
                const unsigned char index = shadowImage->indices[static_cast<size_t>(y) * static_cast<size_t>(imageWidth) + static_cast<size_t>(x)];
                if (index == 0u) {
                    continue;
                }
                srcColor = shadowSpr->m_pal[index];
            } else {
                if (shadowImage->rgba.empty()) {
                    continue;
                }
                srcColor = shadowImage->rgba[static_cast<size_t>(y) * static_cast<size_t>(imageWidth) + static_cast<size_t>(x)];
                if (((srcColor >> 24) & 0xFFu) == 0u) {
                    continue;
                }
            }

            const unsigned int srcA = (srcColor >> 24) & 0xFFu;
            const unsigned int srcR = (srcColor >> 16) & 0xFFu;
            const unsigned int srcG = (srcColor >> 8) & 0xFFu;
            const unsigned int srcB = srcColor & 0xFFu;
            const unsigned int outA = srcA * static_cast<unsigned int>(shadowClip.a) / 255u;
            const unsigned int outR = srcR * static_cast<unsigned int>(shadowClip.r) / 255u;
            const unsigned int outG = srcG * static_cast<unsigned int>(shadowClip.g) / 255u;
            const unsigned int outB = srcB * static_cast<unsigned int>(shadowClip.b) / 255u;
            pixels[static_cast<size_t>(y) * static_cast<size_t>(imageWidth) + static_cast<size_t>(x)] =
                (outA << 24) | (outR << 16) | (outG << 8) | outB;
        }
    }

    tagRECT opaqueBounds{};
    if (!FindOpaqueShadowBounds(pixels.data(), imageWidth, imageHeight, &opaqueBounds)) {
        return nullptr;
    }

    const int croppedWidth = (std::max)(1, static_cast<int>(opaqueBounds.right - opaqueBounds.left));
    const int croppedHeight = (std::max)(1, static_cast<int>(opaqueBounds.bottom - opaqueBounds.top));
    std::vector<unsigned int> croppedPixels(static_cast<size_t>(croppedWidth) * static_cast<size_t>(croppedHeight));
    for (int y = 0; y < croppedHeight; ++y) {
        const unsigned int* srcRow = pixels.data()
            + static_cast<size_t>(opaqueBounds.top + y) * static_cast<size_t>(imageWidth)
            + static_cast<size_t>(opaqueBounds.left);
        unsigned int* dstRow = croppedPixels.data() + static_cast<size_t>(y) * static_cast<size_t>(croppedWidth);
        std::memcpy(dstRow, srcRow, static_cast<size_t>(croppedWidth) * sizeof(unsigned int));
    }

    if (GetCachedGraphicsSettings().shadowStyle != 0) {
        // Feather the authored alpha once, preserving the original footprint.
        // The separable kernel samples transparent pixels past the crop.
        std::vector<unsigned> scratch(croppedPixels.size());
        for (int axis = 0; axis < 2; ++axis) {
            for (int y = 0; y < croppedHeight; ++y) {
                for (int x = 0; x < croppedWidth; ++x) {
                    constexpr unsigned kernel[] = {1, 4, 6, 4, 1};
                    unsigned alpha = 0;
                    for (int k = -2; k <= 2; ++k) {
                        const int u = x + (axis ? 0 : k), v = y + (axis ? k : 0);
                        if (u >= 0 && u < croppedWidth && v >= 0 && v < croppedHeight)
                            alpha += (croppedPixels[v * croppedWidth + u] >> 24) * kernel[k+2];
                    }
                    const int index = y * croppedWidth + x;
                    scratch[index] = (croppedPixels[index] & 0x00ffffffu) | (((alpha + 8) / 16) << 24);
                }
            }
            croppedPixels.swap(scratch);
        }
    }

    s_shadowResource.texture = new CTexture();
    if (!s_shadowResource.texture) {
        return nullptr;
    }
    if (!s_shadowResource.texture->Create(croppedWidth, croppedHeight, PF_A8R8G8B8, false)) {
        delete s_shadowResource.texture;
        s_shadowResource.texture = nullptr;
        return nullptr;
    }

    s_shadowResource.texture->Update(0,
        0,
        croppedWidth,
        croppedHeight,
        croppedPixels.data(),
        true,
        croppedWidth * static_cast<int>(sizeof(unsigned int)));
    const int drawLeft = shadowClip.x - imageWidth / 2;
    const int drawTop = shadowClip.y - imageHeight / 2;
    s_shadowResource.left = static_cast<float>(drawLeft + opaqueBounds.left);
    s_shadowResource.top = static_cast<float>(drawTop + opaqueBounds.top);
    s_shadowResource.right = static_cast<float>(drawLeft + opaqueBounds.right);
    s_shadowResource.bottom = static_cast<float>(drawTop + opaqueBounds.bottom);
    s_shadowResource.color = (static_cast<unsigned int>(shadowClip.a) << 24)
        | (static_cast<unsigned int>(shadowClip.r) << 16)
        | (static_cast<unsigned int>(shadowClip.g) << 8)
        | static_cast<unsigned int>(shadowClip.b);
    s_shadowResource.angle = static_cast<float>(shadowClip.angle);
    return &s_shadowResource;
}

float DepthFromOow(float oow)
{
    if (oow <= 0.0f || !std::isfinite(oow)) {
        return 1.0f;
    }
    const float clipZ = 1.0f / oow;
    const float depth = (1500.0f / (1500.0f - kNearPlane)) * (clipZ - kNearPlane) * oow;
    return (std::min)(1.0f, (std::max)(0.0f, depth));
}

float ComputeShadowScreenSlope(const matrix& viewMatrix, const vector3d& groundPos, float zoom, const tlvertex3d& projectedGround)
{
    vector3d screenVerticalDir{
        -viewMatrix.m[2][0],
        0.0f,
        viewMatrix.m[0][0]
    };
    const float dirLength = std::sqrt(screenVerticalDir.x * screenVerticalDir.x + screenVerticalDir.z * screenVerticalDir.z);
    if (dirLength <= 0.0001f || zoom <= 0.0f) {
        return 0.0f;
    }
    screenVerticalDir.x /= dirLength;
    screenVerticalDir.z /= dirLength;

    const vector3d samplePos{
        groundPos.x + screenVerticalDir.x * zoom,
        groundPos.y,
        groundPos.z + screenVerticalDir.z * zoom
    };
    tlvertex3d projectedSample{};
    if (!ProjectPoint(g_renderer, viewMatrix, samplePos, &projectedSample)) {
        return 0.0f;
    }

    const float deltaY = projectedSample.y - projectedGround.y;
    if (std::fabs(deltaY) <= 0.001f) {
        return 0.0f;
    }

    const float baseClipZ = 1.0f / projectedGround.oow;
    const float sampleClipZ = 1.0f / projectedSample.oow;
    return -(sampleClipZ - baseClipZ) / deltaY;
}

void SubmitScreenSpacePerspectiveSprite(float left,
    float top,
    float right,
    float bottom,
    float oowBottom,
    float oowTop,
    float angleDegrees,
    CTexture* texture,
    unsigned int color,
    D3DBLEND destBlend,
    int renderFlags)
{
    if (!texture || right <= left || bottom <= top || oowBottom <= 0.0f || oowTop <= 0.0f) {
        return;
    }

    RPFace* face = g_renderer.BorrowNullRP();
    if (!face) {
        return;
    }

    face->primType = D3DPT_TRIANGLESTRIP;
    face->verts = face->m_verts;
    face->numVerts = 4;
    face->indices = nullptr;
    face->numIndices = 0;
    face->tex = texture;
    face->mtPreset = 0;
    face->cullMode = D3DCULL_NONE;
    face->srcAlphaMode = D3DBLEND_SRCALPHA;
    face->destAlphaMode = destBlend;
    face->alphaSortKey = (std::min)(oowBottom, oowTop);

    if (std::fabs(angleDegrees) <= 0.001f) {
        face->m_verts[0].x = left + 0.5f;
        face->m_verts[0].y = top + 0.5f;
        face->m_verts[1].x = right + 0.5f;
        face->m_verts[1].y = top + 0.5f;
        face->m_verts[2].x = left + 0.5f;
        face->m_verts[2].y = bottom + 0.5f;
        face->m_verts[3].x = right + 0.5f;
        face->m_verts[3].y = bottom + 0.5f;
    } else {
        const float radians = angleDegrees * (3.14159265f / 180.0f);
        const float cs = std::cos(radians);
        const float sn = std::sin(radians);
        const float halfWidth = (right - left) * 0.5f;
        const float halfHeight = (bottom - top) * 0.5f;
        const float centerX = left + halfWidth;
        const float centerY = top + halfHeight;

        const float x1cs = -halfWidth * cs;
        const float x1sn = -halfWidth * sn;
        const float x2cs = halfWidth * cs;
        const float x2sn = halfWidth * sn;
        const float ysn = -sn * halfHeight;
        const float ycs = cs * halfHeight;
        const float negYcs = -ycs;

        face->m_verts[0].x = x1cs - ysn + centerX + 0.5f;
        face->m_verts[0].y = negYcs + x1sn + centerY + 0.5f;
        face->m_verts[1].x = x2cs - ysn + centerX + 0.5f;
        face->m_verts[1].y = negYcs + x2sn + centerY + 0.5f;
        face->m_verts[2].x = x1cs + sn * halfHeight + centerX + 0.5f;
        face->m_verts[2].y = ycs + x1sn + centerY + 0.5f;
        face->m_verts[3].x = x2cs + sn * halfHeight + centerX + 0.5f;
        face->m_verts[3].y = ycs + x2sn + centerY + 0.5f;
    }

    const float maxU = (texture != nullptr && texture->m_w > 0 && texture->m_surfaceUpdateWidth > 0)
        ? static_cast<float>(texture->m_surfaceUpdateWidth) / static_cast<float>(texture->m_w)
        : 1.0f;
    const float maxV = (texture != nullptr && texture->m_h > 0 && texture->m_surfaceUpdateHeight > 0)
        ? static_cast<float>(texture->m_surfaceUpdateHeight) / static_cast<float>(texture->m_h)
        : 1.0f;
    face->m_verts[0].z = DepthFromOow(oowTop);
    face->m_verts[0].oow = oowTop;
    face->m_verts[0].tu = 0.0f;
    face->m_verts[0].tv = 0.0f;
    face->m_verts[0].color = color;
    face->m_verts[0].specular = 0xFF000000u;

    face->m_verts[1].z = DepthFromOow(oowTop);
    face->m_verts[1].oow = oowTop;
    face->m_verts[1].tu = maxU;
    face->m_verts[1].tv = 0.0f;
    face->m_verts[1].color = color;
    face->m_verts[1].specular = 0xFF000000u;

    face->m_verts[2].z = DepthFromOow(oowBottom);
    face->m_verts[2].oow = oowBottom;
    face->m_verts[2].tu = 0.0f;
    face->m_verts[2].tv = maxV;
    face->m_verts[2].color = color;
    face->m_verts[2].specular = 0xFF000000u;

    face->m_verts[3].z = DepthFromOow(oowBottom);
    face->m_verts[3].oow = oowBottom;
    face->m_verts[3].tu = maxU;
    face->m_verts[3].tv = maxV;
    face->m_verts[3].color = color;
    face->m_verts[3].specular = 0xFF000000u;

    g_renderer.AddRP(face, renderFlags);
}

void SubmitScreenSpaceRotatedQuad(const tlvertex3d& anchor,
    CTexture* texture,
    float dirX,
    float dirY,
    float length,
    float width,
    unsigned int color,
    D3DBLEND destBlend,
    float alphaSortKey,
    int renderFlags = 1)
{
    if (!texture || length <= 0.0f || width <= 0.0f) {
        return;
    }

    const float dirLenSq = dirX * dirX + dirY * dirY;
    if (!std::isfinite(dirLenSq) || dirLenSq <= 1.0e-6f) {
        SubmitScreenSpaceBillboard(anchor,
            texture,
            0.0f,
            0.0f,
            length,
            width,
            color,
            destBlend,
            alphaSortKey,
            renderFlags);
        return;
    }

    const float invDirLen = 1.0f / std::sqrt(dirLenSq);
    const float axisX = dirX * invDirLen;
    const float axisY = dirY * invDirLen;
    const float perpX = -axisY;
    const float perpY = axisX;
    const float halfLength = length * 0.5f;
    const float halfWidth = width * 0.5f;

    RPFace* face = g_renderer.BorrowNullRP();
    if (!face) {
        return;
    }

    face->primType = D3DPT_TRIANGLESTRIP;
    face->verts = face->m_verts;
    face->numVerts = 4;
    face->indices = nullptr;
    face->numIndices = 0;
    face->tex = texture;
    face->mtPreset = 0;
    face->cullMode = D3DCULL_NONE;
    face->srcAlphaMode = D3DBLEND_SRCALPHA;
    face->destAlphaMode = destBlend;
    face->alphaSortKey = alphaSortKey;

    const float centerX = anchor.x;
    const float centerY = anchor.y;
    const float alongX = axisX * halfLength;
    const float alongY = axisY * halfLength;
    const float acrossX = perpX * halfWidth;
    const float acrossY = perpY * halfWidth;

    face->m_verts[0] = { centerX - alongX - acrossX, centerY - alongY - acrossY, anchor.z, anchor.oow, color, 0xFF000000u, 0.0f, 0.0f };
    face->m_verts[1] = { centerX + alongX - acrossX, centerY + alongY - acrossY, anchor.z, anchor.oow, color, 0xFF000000u, 1.0f, 0.0f };
    face->m_verts[2] = { centerX - alongX + acrossX, centerY - alongY + acrossY, anchor.z, anchor.oow, color, 0xFF000000u, 0.0f, 1.0f };
    face->m_verts[3] = { centerX + alongX + acrossX, centerY + alongY + acrossY, anchor.z, anchor.oow, color, 0xFF000000u, 1.0f, 1.0f };

    g_renderer.AddRP(face, renderFlags);
}

float ResolveActorShadowZoom(const CPc& actor)
{
    if (!actor.m_isPc) {
        // Non-player entries from Ref/Session.cpp::InitShadowFactorWithJob.
        // Resolve by the current class so spawn and 01B0 use the same scale.
        switch (actor.m_job) {
        case 111: case 1025: case 1030: case 1037:
        case 1078: case 1079: case 1080: case 1081:
        case 1082: case 1083: case 1084: case 1085: case 1127: case 1685:
            return 0.0f;
        case 1070:
            return 0.1f;
        case 1047: case 1048:
            return 0.2f;
        case 1008: case 1049: case 1050: case 1051:
            return 0.3f;
        case 1004: case 1005: case 1007: case 1011: case 1035: case 1042:
        case 1091: case 1167: case 1174: case 1175: case 1686:
            return 0.5f;
        case 1401:
            return 1.6f;
        case 1040: case 1365: case 1785: case 1885: case 1916:
            return 2.0f;
        }
    }
    return actor.m_shadowZoom > 0.0f ? actor.m_shadowZoom : 1.0f;
}

bool ComputeActorShadowRect(const CWorld::BillboardScreenEntry& entry,
    const matrix& viewMatrix,
    float zoom,
    const ActorShadowResource& shadow,
    float* outLeft,
    float* outTop,
    float* outRight,
    float* outBottom,
    float* outBottomOow,
    float* outTopOow,
    float* outAngle)
{
    const CPc* actor = entry.actor;
    if (!actor || actor->m_shadowOn == 0 || !outLeft || !outTop || !outRight || !outBottom || !outBottomOow || !outTopOow || !outAngle) {
        return false;
    }

    const float shadowZoom = ResolveActorShadowZoom(*actor);
    if (zoom == 0.0f || shadowZoom == 0.0f) {
        return false;
    }

    vector3d groundPos = actor->m_pos;
    if (g_world.m_attr) {
        groundPos.y = g_world.m_attr->GetHeight(groundPos.x, groundPos.z);
    }

    tlvertex3d projectedGround{};
    if (!ProjectPoint(g_renderer, viewMatrix, groundPos, &projectedGround)) {
        return false;
    }

    const float pixelRatio = projectedGround.oow * g_renderer.m_hpc * kActorShadowPixelRatioScale;
    const float scale = zoom * shadowZoom * pixelRatio;
    const float left = static_cast<float>(actor->m_sprShift) + projectedGround.x + shadow.left * scale;
    const float top = projectedGround.y + shadow.top * scale;
    const float right = static_cast<float>(actor->m_sprShift) + projectedGround.x + shadow.right * scale + 1.0f;
    const float bottom = projectedGround.y + shadow.bottom * scale + 1.0f;
    if (!std::isfinite(left) || !std::isfinite(top) || !std::isfinite(right) || !std::isfinite(bottom) || right <= left || bottom <= top) {
        return false;
    }

    const float shadowSlope = ComputeShadowScreenSlope(viewMatrix, groundPos, zoom, projectedGround);
    const float baseClipZ = 1.0f / projectedGround.oow;
    const float bottomClipZ = baseClipZ - (bottom - projectedGround.y) * shadowSlope;
    const float topClipZ = baseClipZ - (top - projectedGround.y) * shadowSlope;
    if (bottomClipZ <= kGroundSubmitNearPlane || topClipZ <= kGroundSubmitNearPlane) {
        return false;
    }

    *outLeft = left;
    *outTop = top;
    *outRight = right;
    *outBottom = bottom;
    *outBottomOow = 1.0f / bottomClipZ + kActorShadowSortBias;
    *outTopOow = 1.0f / topClipZ + kActorShadowSortBias;
    *outAngle = shadow.angle;
    return true;
}

void RenderCachedActorShadow(const CWorld::BillboardScreenEntry& entry, const matrix& viewMatrix, float zoom)
{
    const ActorShadowResource* shadow = GetActorShadowResource();
    const CPc* actor = entry.actor;
    if (!shadow || !shadow->texture || !actor || actor->m_shadowOn == 0) {
        return;
    }

    const float actorZoom = actor->m_zoom > 0.0f ? actor->m_zoom : 1.0f;
    const float shadowZoom = ResolveActorShadowZoom(*actor);
    if (actorZoom <= 0.0f || shadowZoom <= 0.0f) {
        return;
    }

    vector3d groundPos = actor->m_pos;
    if (g_world.m_attr) {
        groundPos.y = g_world.m_attr->GetHeight(groundPos.x, groundPos.z);
    }

    tlvertex3d projectedGround{};
    if (!ProjectPoint(g_renderer, viewMatrix, groundPos, &projectedGround)) {
        return;
    }

    const float spriteWidth = (std::max)(1.0f, shadow->right - shadow->left);
    const float spriteHeight = (std::max)(1.0f, shadow->bottom - shadow->top);
    const float worldScale = actorZoom * shadowZoom * kActorShadowPixelRatioScale;
    const float halfWidth = spriteWidth * 0.5f * worldScale;
    const float halfDepth = spriteHeight * 0.5f * worldScale;
    if (halfWidth <= 0.0f || halfDepth <= 0.0f) {
        return;
    }

    vector3d quad[4] = {
        vector3d{ groundPos.x - halfWidth, groundPos.y, groundPos.z - halfDepth },
        vector3d{ groundPos.x + halfWidth, groundPos.y, groundPos.z - halfDepth },
        vector3d{ groundPos.x - halfWidth, groundPos.y, groundPos.z + halfDepth },
        vector3d{ groundPos.x + halfWidth, groundPos.y, groundPos.z + halfDepth },
    };

    u32 shadowColor = shadow->color;
    if (GetCachedGraphicsSettings().shadowStyle == 2) {
        if (g_world.m_attr) {
            for (auto& corner : quad) {
                const float y = g_world.m_attr->GetHeight(corner.x, corner.z);
                // Do not stretch a shadow across cliffs.
                if (std::fabs(y - groundPos.y) <= halfWidth) corner.y = y;
            }
        }
        if (g_world.m_ground) {
            float r, g, b;
            g_world.m_ground->GetActorLightIntensity(groundPos.x, groundPos.z, r, g, b);
            const float light = std::clamp((r + g + b) / 3.0f, 0.0f, 1.0f);
            const unsigned alpha = unsigned((shadowColor >> 24) * (0.55f + 0.45f * light));
            shadowColor = (shadowColor & 0x00ffffffu) | (alpha << 24);
        }
    }
    RPFace* face = g_renderer.BorrowNullRP();
    if (!face) {
        return;
    }

    face->primType = D3DPT_TRIANGLESTRIP;
    face->verts = face->m_verts;
    face->numVerts = 4;
    face->indices = nullptr;
    face->numIndices = 0;
    face->tex = shadow->texture;
    face->mtPreset = 3;
    face->cullMode = D3DCULL_NONE;
    face->srcAlphaMode = D3DBLEND_SRCALPHA;
    face->destAlphaMode = D3DBLEND_INVSRCALPHA;
    face->alphaSortKey = projectedGround.oow;

    for (int index = 0; index < 4; ++index) {
        if (!ProjectPoint(g_renderer, viewMatrix, quad[index], &face->m_verts[index])) {
            return;
        }
        // Keep the shadow just above its ground quad, behind the actor's feet.
        face->m_verts[index].z = ActorSpriteDepth(face->m_verts[index].oow, 0.1f);
        face->m_verts[index].color = shadowColor;
        face->m_verts[index].specular = 0xFF000000u;
    }

    const float tu1 = (shadow->texture->m_w > 0)
        ? static_cast<float>(shadow->texture->m_updateWidth) / static_cast<float>(shadow->texture->m_w)
        : 1.0f;
    const float tv1 = (shadow->texture->m_h > 0)
        ? static_cast<float>(shadow->texture->m_updateHeight) / static_cast<float>(shadow->texture->m_h)
        : 1.0f;
    face->m_verts[0].tu = 0.0f;
    face->m_verts[0].tv = 0.0f;
    face->m_verts[1].tu = tu1;
    face->m_verts[1].tv = 0.0f;
    face->m_verts[2].tu = 0.0f;
    face->m_verts[2].tv = tv1;
    face->m_verts[3].tu = tu1;
    face->m_verts[3].tv = tv1;

    ++g_renderer.m_shadowFaces;
    g_renderer.AddRP(face, 1);
}

void SubmitTexturedBillboard(const vector3d& center,
    const matrix& viewMatrix,
    CTexture* texture,
    float width,
    float height,
    unsigned int color,
    D3DBLEND destBlend,
    float alphaSortKey,
    float depthBias,
    int renderFlags = 1)
{
    if (!texture || width <= 0.0f || height <= 0.0f) {
        return;
    }

    vector3d renderUp = NormalizeVec3(ScaleVec3(g_renderer.m_eyeUp, -1.0f));
    vector3d renderRight = NormalizeVec3(g_renderer.m_eyeRight);
    if (std::fabs(renderUp.x) < 0.0001f && std::fabs(renderUp.y) < 0.0001f && std::fabs(renderUp.z) < 0.0001f) {
        renderUp = vector3d{ 0.0f, -1.0f, 0.0f };
    }
    if (std::fabs(renderRight.x) < 0.0001f && std::fabs(renderRight.y) < 0.0001f && std::fabs(renderRight.z) < 0.0001f) {
        renderRight = vector3d{ 1.0f, 0.0f, 0.0f };
    }

    tlvertex3d baseVert{};
    if (!ProjectPoint(g_renderer, viewMatrix, center, &baseVert)) {
        return;
    }

    const float halfWidth = width * 0.5f;
    const float halfHeight = height * 0.5f;
    const vector3d worldVerts[4] = {
        AddVec3(AddVec3(center, ScaleVec3(renderUp, halfHeight)), ScaleVec3(renderRight, -halfWidth)),
        AddVec3(AddVec3(center, ScaleVec3(renderUp, halfHeight)), ScaleVec3(renderRight, halfWidth)),
        AddVec3(AddVec3(center, ScaleVec3(renderUp, -halfHeight)), ScaleVec3(renderRight, -halfWidth)),
        AddVec3(AddVec3(center, ScaleVec3(renderUp, -halfHeight)), ScaleVec3(renderRight, halfWidth)),
    };

    RPFace* face = g_renderer.BorrowNullRP();
    if (!face) {
        return;
    }

    face->primType = D3DPT_TRIANGLESTRIP;
    face->verts = face->m_verts;
    face->numVerts = 4;
    face->indices = nullptr;
    face->numIndices = 0;
    face->tex = texture;
    face->mtPreset = 0;
    face->cullMode = D3DCULL_NONE;
    face->srcAlphaMode = D3DBLEND_SRCALPHA;
    face->destAlphaMode = destBlend;
    face->alphaSortKey = alphaSortKey;

    for (int index = 0; index < 4; ++index) {
        if (!ProjectPoint(g_renderer, viewMatrix, worldVerts[index], &face->m_verts[index])) {
            return;
        }
        if (depthBias > 0.0f) {
            face->m_verts[index].z = (std::max)(0.0f, baseVert.z - depthBias);
        } else {
            face->m_verts[index].oow = baseVert.oow;
        }
        face->m_verts[index].color = color;
        face->m_verts[index].specular = 0xFF000000u;
    }

    face->m_verts[0].tu = 0.0f;
    face->m_verts[0].tv = 0.0f;
    face->m_verts[1].tu = 1.0f;
    face->m_verts[1].tv = 0.0f;
    face->m_verts[2].tu = 0.0f;
    face->m_verts[2].tv = 1.0f;
    face->m_verts[3].tu = 1.0f;
    face->m_verts[3].tv = 1.0f;

    g_renderer.AddRP(face, renderFlags);
}

void SubmitScreenSpaceBillboard(const tlvertex3d& anchor,
    CTexture* texture,
    float centerOffsetX,
    float centerOffsetY,
    float width,
    float height,
    unsigned int color,
    D3DBLEND destBlend,
    float alphaSortKey,
    int renderFlags = 1)
{
    if (!texture || width <= 0.0f || height <= 0.0f) {
        return;
    }

    RPFace* face = g_renderer.BorrowNullRP();
    if (!face) {
        return;
    }

    const float centerX = anchor.x + centerOffsetX;
    const float centerY = anchor.y + centerOffsetY;
    const float halfWidth = width * 0.5f;
    const float halfHeight = height * 0.5f;

    face->primType = D3DPT_TRIANGLESTRIP;
    face->verts = face->m_verts;
    face->numVerts = 4;
    face->indices = nullptr;
    face->numIndices = 0;
    face->tex = texture;
    face->mtPreset = 0;
    face->cullMode = D3DCULL_NONE;
    face->srcAlphaMode = D3DBLEND_SRCALPHA;
    face->destAlphaMode = destBlend;
    face->alphaSortKey = alphaSortKey;

    face->m_verts[0] = { centerX - halfWidth, centerY - halfHeight, anchor.z, anchor.oow, color, 0xFF000000u, 0.0f, 0.0f };
    face->m_verts[1] = { centerX + halfWidth, centerY - halfHeight, anchor.z, anchor.oow, color, 0xFF000000u, 1.0f, 0.0f };
    face->m_verts[2] = { centerX - halfWidth, centerY + halfHeight, anchor.z, anchor.oow, color, 0xFF000000u, 0.0f, 1.0f };
    face->m_verts[3] = { centerX + halfWidth, centerY + halfHeight, anchor.z, anchor.oow, color, 0xFF000000u, 1.0f, 1.0f };

    g_renderer.AddRP(face, renderFlags);
}

void RenderPortalGroundDisc(const vector3d& center,
    const matrix& viewMatrix,
    CTexture* texture,
    COLORREF tintColor,
    float radius,
    unsigned int alpha,
    float alphaSortKey,
    float depthBias,
    int renderFlags = 1)
{
    if (!texture || radius <= 0.0f) {
        return;
    }

    const vector3d quad[4] = {
        vector3d{ center.x - radius, center.y, center.z - radius },
        vector3d{ center.x + radius, center.y, center.z - radius },
        vector3d{ center.x - radius, center.y, center.z + radius },
        vector3d{ center.x + radius, center.y, center.z + radius },
    };

    RPFace* face = g_renderer.BorrowNullRP();
    if (!face) {
        return;
    }

    face->primType = D3DPT_TRIANGLESTRIP;
    face->verts = face->m_verts;
    face->numVerts = 4;
    face->indices = nullptr;
    face->numIndices = 0;
    face->tex = texture;
    face->mtPreset = 0;
    face->cullMode = D3DCULL_NONE;
    face->srcAlphaMode = D3DBLEND_SRCALPHA;
    face->destAlphaMode = D3DBLEND_ONE;
    face->alphaSortKey = alphaSortKey;

    for (int index = 0; index < 4; ++index) {
        if (!ProjectPoint(g_renderer, viewMatrix, quad[index], &face->m_verts[index])) {
            return;
        }
        if (depthBias > 0.0f) {
            face->m_verts[index].z = (std::max)(0.0f, face->m_verts[index].z - depthBias);
        }
        face->m_verts[index].color = PackPortalColor(alpha, tintColor);
        face->m_verts[index].specular = 0xFF000000u;
    }

    face->m_verts[0].tu = 0.0f;
    face->m_verts[0].tv = 0.0f;
    face->m_verts[1].tu = 1.0f;
    face->m_verts[1].tv = 0.0f;
    face->m_verts[2].tu = 0.0f;
    face->m_verts[2].tv = 1.0f;
    face->m_verts[3].tu = 1.0f;
    face->m_verts[3].tv = 1.0f;

    g_renderer.AddRP(face, renderFlags);
}

void RenderPortalParticleRibbon(const vector3d& center,
    const matrix& viewMatrix,
    CTexture* texture,
    COLORREF tintColor,
    unsigned int maxAlpha,
    int particleCount,
    float orbitRadius,
    float maxHeight,
    float baseAngleDegrees,
    float sweepDegrees,
    float angularSpeedDegrees,
    float cycleSeconds,
    float timeSeconds,
    float phaseOffset,
    float sizeStart,
    float sizeEnd,
    float alphaSortBase,
    float depthBias,
    bool easeInOut,
    float radialJitter,
    int renderFlags = 1)
{
    if (!texture || particleCount <= 0 || cycleSeconds <= 0.0f) {
        return;
    }

    for (int particleIndex = 0; particleIndex < particleCount; ++particleIndex) {
        const float seed = (static_cast<float>(particleIndex) + 0.5f) / static_cast<float>(particleCount);
        const float life = WrapUnit(timeSeconds / cycleSeconds + seed + phaseOffset * 0.071f);
        float fade = std::sin(life * 3.14159265f);
        if (easeInOut) {
            fade *= fade;
        }
        if (fade <= 0.02f) {
            continue;
        }

        const float angleDegrees = baseAngleDegrees
            + sweepDegrees * life
            + angularSpeedDegrees * timeSeconds
            + static_cast<float>((particleIndex * 37) % 360) * 0.15f;
        const float angleRadians = angleDegrees * (3.14159265f / 180.0f);
        const float radiusPulse = orbitRadius
            * (0.92f + 0.08f * std::sin(timeSeconds * 2.6f + static_cast<float>(particleIndex) * 0.61f))
            + radialJitter * std::sin(timeSeconds * 3.1f + static_cast<float>(particleIndex) * 1.17f);
        const float height = maxHeight * life;
        const vector3d particleCenter = {
            center.x + std::cos(angleRadians) * radiusPulse,
            center.y - height,
            center.z + std::sin(angleRadians) * radiusPulse
        };
        const float size = sizeStart + (sizeEnd - sizeStart) * life;
        const unsigned int alpha = static_cast<unsigned int>((std::min)(255.0f, static_cast<float>(maxAlpha) * fade));
        SubmitTexturedBillboard(particleCenter,
            viewMatrix,
            texture,
            size,
            size,
            PackPortalColor(alpha, tintColor),
            D3DBLEND_ONE,
            alphaSortBase + 0.00001f * static_cast<float>(particleIndex),
            depthBias,
            renderFlags);
    }
}

void RenderPortalRingPulse(const vector3d& center,
    const matrix& viewMatrix,
    COLORREF tintColor,
    float baseRadius,
    float maxExpansion,
    float cycleSeconds,
    float timeSeconds,
    float cycleOffset,
    unsigned int peakAlpha,
    float alphaSortKey,
    float depthBias,
    int renderFlags = 1)
{
    const float life = WrapUnit(timeSeconds / cycleSeconds + cycleOffset);
    float fade = 0.0f;
    if (life < 0.15f) {
        fade = life / 0.15f;
    } else {
        fade = 1.0f - (life - 0.15f) / 0.85f;
    }
    fade = (std::max)(0.0f, fade);
    if (fade <= 0.01f) {
        return;
    }

    vector3d pulseCenter = center;
    pulseCenter.y -= life * 0.08f;
    RenderPortalGroundDisc(pulseCenter,
        viewMatrix,
        GetPortalRingTexture(),
        tintColor,
        baseRadius + maxExpansion * life,
        static_cast<unsigned int>((std::min)(255.0f, static_cast<float>(peakAlpha) * fade)),
        alphaSortKey,
        depthBias,
        renderFlags);
}

void RenderPortalEffectAtPosition(const vector3d& sourcePos,
    const matrix& viewMatrix,
    COLORREF ringColor,
    float radius,
    float bandHeight,
    float timeSeconds,
    float phaseOffset,
    bool snapToGround,
    PortalVisualStyle style)
{
    auto submitQuad = [&](const vector3d (&quad)[4],
                          unsigned int color0,
                          unsigned int color1,
                          D3DBLEND destBlend,
                          float alphaSortKey,
                          float depthBias,
                          int renderFlags) {
        RPFace* face = g_renderer.BorrowNullRP();
        if (!face) {
            return;
        }

        face->primType = D3DPT_TRIANGLESTRIP;
        face->verts = face->m_verts;
        face->numVerts = 4;
        face->indices = nullptr;
        face->numIndices = 0;
        face->tex = nullptr;
        face->mtPreset = 0;
        face->cullMode = D3DCULL_NONE;
        face->srcAlphaMode = D3DBLEND_SRCALPHA;
        face->destAlphaMode = destBlend;
        face->alphaSortKey = alphaSortKey;

        for (int index = 0; index < 4; ++index) {
            if (!ProjectPoint(g_renderer, viewMatrix, quad[index], &face->m_verts[index])) {
                return;
            }
            if (depthBias > 0.0f) {
                face->m_verts[index].z = (std::max)(0.0f, face->m_verts[index].z - depthBias);
            }
            face->m_verts[index].color = index >= 2 ? color1 : color0;
            face->m_verts[index].specular = 0xFF000000u;
            face->m_verts[index].tu = (index == 0 || index == 2) ? 0.0f : 1.0f;
            face->m_verts[index].tv = (index <= 1) ? 0.0f : 1.0f;
        }

        g_renderer.AddRP(face, renderFlags);
    };

    vector3d center = sourcePos;
    if (snapToGround && g_world.m_attr) {
        center.y = g_world.m_attr->GetHeight(center.x, center.z) - kPortalBaseHeightOffset;
    } else {
        center.y -= kPortalBaseHeightOffset;
    }

    tlvertex3d centerVert{};
    if (!ProjectPoint(g_renderer, viewMatrix, center, &centerVert)) {
        return;
    }

    const float pulse = radius * 0.08f * std::sin(timeSeconds * 3.4f + phaseOffset);
    const float outerRadius = radius + pulse;
    const float innerRadius = outerRadius * 0.7f;
    const float rotation = timeSeconds * 2.55f + phaseOffset * 0.35f;
    const unsigned int ringColorBottom = PackPortalColor(208u, ringColor);
    const unsigned int ringColorTop = PackPortalColor(104u, ringColor);

    const float outerHaloRadius = outerRadius * 1.28f;
    const float outerHaloInnerRadius = outerHaloRadius * 0.83f;
    const float portalScale = radius / 5.0f;

    int auraGroupCount = 3;
    int auraParticleCount = kPortalAuraParticleCount;
    int windGroupCount = 4;
    int windParticleCount = kPortalWindParticleCount;
    float ringAlphaScale = 1.0f;
    float glowAlphaScale = 1.0f;
    float portalRadiusScale = 1.0f;
    float windRadiusScale = 1.0f;
    bool renderWarpDisc = false;
    unsigned int pulseAlpha = 220u;
    const int emissiveRenderFlags = 1 | 2;

    switch (style) {
    case PortalVisualStyle::Ready:
        auraParticleCount = 0;
        windGroupCount = 0;
        windParticleCount = 0;
        ringAlphaScale = 0.6f;
        glowAlphaScale = 0.98f;
        portalRadiusScale = 0.92f;
        pulseAlpha = 110u;
        break;
    case PortalVisualStyle::WarpZone:
        auraGroupCount = 0;
        auraParticleCount = 0;
        windGroupCount = 4;
        windParticleCount = 22;
        ringAlphaScale = 1.0f;
        glowAlphaScale = 1.28f;
        portalRadiusScale = 1.08f;
        windRadiusScale = 1.18f;
        renderWarpDisc = true;
        pulseAlpha = 180u;
        break;
    case PortalVisualStyle::Portal:
    default:
        auraParticleCount = 36;
        windParticleCount = 24;
        ringAlphaScale = 1.25f;
        glowAlphaScale = 1.45f;
        pulseAlpha = 255u;
        break;
    }

    if (renderWarpDisc) {
        vector3d discCenter = center;
        discCenter.y -= 0.08f;
        RenderPortalGroundDisc(discCenter,
            viewMatrix,
            GetPortalParticleTexture(false),
            ringColor,
            radius * 3.0f,
            76u,
            centerVert.oow - 0.0002f,
            kPortalGroundDepthBias,
            emissiveRenderFlags);
    }

    SubmitTexturedBillboard(center,
        viewMatrix,
        GetPortalParticleTexture(false),
        outerRadius * 3.4f,
        outerRadius * 2.7f,
        PackPortalColor(static_cast<unsigned int>((std::min)(255.0f, 182.0f * glowAlphaScale)), ringColor),
        D3DBLEND_ONE,
        centerVert.oow - 0.00015f,
        kPortalGroundDepthBias,
        emissiveRenderFlags);

    if (style != PortalVisualStyle::WarpZone) {
        RenderPortalRingPulse(center,
            viewMatrix,
            ringColor,
            outerRadius * 0.55f * portalRadiusScale,
            outerRadius * 0.52f * portalRadiusScale,
            0.78f,
            timeSeconds,
            0.00f + phaseOffset * 0.03f,
            pulseAlpha,
            centerVert.oow - 0.00012f,
            kPortalGroundDepthBias,
            emissiveRenderFlags);
        RenderPortalRingPulse(center,
            viewMatrix,
            ringColor,
            outerRadius * 0.55f * portalRadiusScale,
            outerRadius * 0.52f * portalRadiusScale,
            0.78f,
            timeSeconds,
            0.33f + phaseOffset * 0.03f,
            pulseAlpha,
            centerVert.oow - 0.00010f,
            kPortalGroundDepthBias,
            emissiveRenderFlags);
        RenderPortalRingPulse(center,
            viewMatrix,
            ringColor,
            outerRadius * 0.55f * portalRadiusScale,
            outerRadius * 0.52f * portalRadiusScale,
            0.78f,
            timeSeconds,
            0.66f + phaseOffset * 0.03f,
            pulseAlpha,
            centerVert.oow - 0.00008f,
                kPortalGroundDepthBias,
                emissiveRenderFlags);
    }

    const float auraDistances[3] = { 4.0f, 3.0f, 2.0f };
    const float auraHeights[3] = { 7.8f, 6.0f, 4.6f };
    for (int group = 0; group < auraGroupCount; ++group) {
        RenderPortalParticleRibbon(center,
            viewMatrix,
            GetPortalAuraTexture(),
            ringColor,
            static_cast<unsigned int>((std::min)(255.0f, 176.0f * ringAlphaScale)),
            auraParticleCount,
            auraDistances[group] * portalScale * portalRadiusScale,
            auraHeights[group] * portalScale,
            360.0f * static_cast<float>(group) / 3.0f,
            360.0f,
            30.0f + static_cast<float>(group) * 6.0f,
            2.7f - static_cast<float>(group) * 0.18f,
            timeSeconds,
            phaseOffset + static_cast<float>(group) * 0.19f,
                outerRadius * 0.34f,
                outerRadius * 0.12f,
            centerVert.oow + 0.00012f * static_cast<float>(group),
            0.0f,
            true,
                outerRadius * 0.14f,
            emissiveRenderFlags);
    }

    const float windDistances[4] = { 9.0f, 7.5f, 6.0f, 4.5f };
    const float windHeights[4] = { 1.5f, 3.5f, 5.5f, 7.5f };
    const float windRotStarts[4] = { 0.0f, 90.0f, 180.0f, 270.0f };
    for (int group = 0; group < windGroupCount; ++group) {
        RenderPortalParticleRibbon(center,
            viewMatrix,
            GetPortalParticleTexture(true),
            RGB(210, 240, 255),
            style == PortalVisualStyle::WarpZone ? 144u : 132u,
            windParticleCount,
            windDistances[group] * portalScale * windRadiusScale,
            windHeights[group] * portalScale,
            windRotStarts[group],
            30.0f,
            style == PortalVisualStyle::WarpZone ? (58.0f - static_cast<float>(group) * 3.0f) : (46.0f - static_cast<float>(group) * 3.0f),
            style == PortalVisualStyle::WarpZone ? (1.65f + static_cast<float>(group) * 0.08f) : (2.2f + static_cast<float>(group) * 0.12f),
            timeSeconds,
            phaseOffset + static_cast<float>(group) * 0.13f,
                outerRadius * (style == PortalVisualStyle::WarpZone ? 0.36f : 0.44f),
                outerRadius * (style == PortalVisualStyle::WarpZone ? 0.14f : 0.18f),
            centerVert.oow + 0.00025f + 0.00012f * static_cast<float>(group),
            0.0f,
            false,
                outerRadius * 0.22f,
            emissiveRenderFlags);
    }

    for (int segment = 0; segment < kPortalRingSegments; ++segment) {
        const float angle0 = -rotation * 0.65f + (2.0f * 3.14159265f * static_cast<float>(segment) / static_cast<float>(kPortalRingSegments));
        const float angle1 = -rotation * 0.65f + (2.0f * 3.14159265f * static_cast<float>(segment + 1) / static_cast<float>(kPortalRingSegments));
        const vector3d haloQuad[4] = {
            vector3d{ center.x + std::cos(angle0) * outerHaloInnerRadius, center.y - 0.02f, center.z + std::sin(angle0) * outerHaloInnerRadius },
            vector3d{ center.x + std::cos(angle1) * outerHaloInnerRadius, center.y - 0.02f, center.z + std::sin(angle1) * outerHaloInnerRadius },
            vector3d{ center.x + std::cos(angle0) * outerHaloRadius, center.y - 0.02f, center.z + std::sin(angle0) * outerHaloRadius },
            vector3d{ center.x + std::cos(angle1) * outerHaloRadius, center.y - 0.02f, center.z + std::sin(angle1) * outerHaloRadius },
        };
        submitQuad(haloQuad,
            PackPortalColor(static_cast<unsigned int>(92.0f * ringAlphaScale), ringColor),
            PackPortalColor(static_cast<unsigned int>(16.0f * ringAlphaScale), ringColor),
            D3DBLEND_ONE,
            centerVert.oow - 0.0001f,
            kPortalGroundDepthBias,
            emissiveRenderFlags);
    }

    for (int segment = 0; segment < kPortalRingSegments; ++segment) {
        const float angle0 = rotation + (2.0f * 3.14159265f * static_cast<float>(segment) / static_cast<float>(kPortalRingSegments));
        const float angle1 = rotation + (2.0f * 3.14159265f * static_cast<float>(segment + 1) / static_cast<float>(kPortalRingSegments));
        const vector3d ringQuad[4] = {
            vector3d{ center.x + std::cos(angle0) * innerRadius, center.y, center.z + std::sin(angle0) * innerRadius },
            vector3d{ center.x + std::cos(angle1) * innerRadius, center.y, center.z + std::sin(angle1) * innerRadius },
            vector3d{ center.x + std::cos(angle0) * outerRadius, center.y, center.z + std::sin(angle0) * outerRadius },
            vector3d{ center.x + std::cos(angle1) * outerRadius, center.y, center.z + std::sin(angle1) * outerRadius },
        };
        submitQuad(ringQuad,
            PackPortalColor(static_cast<unsigned int>(208.0f * ringAlphaScale), ringColor),
            PackPortalColor(static_cast<unsigned int>(104.0f * ringAlphaScale), ringColor),
            D3DBLEND_ONE,
            centerVert.oow,
            kPortalGroundDepthBias,
            emissiveRenderFlags);
    }
}

bool DoesWorldPositionCoverAttrCell(const C3dAttr& attr, const vector3d& pos, float radius, int attrX, int attrY);

struct PreparedEmitter : effecttool::Emitter {
    float cullRadius;
    vector3d right{}, down{};
    mutable CTexture* cachedTexture = nullptr;
    mutable unsigned long long generation = 0;

    explicit PreparedEmitter(const effecttool::Emitter& source)
        : Emitter(source), cullRadius(source.bounds())
    {
        if (!fixed) return;
        const auto rotate = [](vector3d v, vector3d angles) {
            auto turn = [](float& a, float& b, float degrees) {
                const float angle = degrees * 0.01745329252f;
                const float x = a*std::cos(angle) - b*std::sin(angle);
                b = a*std::sin(angle) + b*std::cos(angle);
                a = x;
            };
            turn(v.y,v.z,angles.x);
            turn(v.z,v.x,angles.y);
            turn(v.x,v.y,angles.z);
            return v;
        };
        right = rotate({1,0,0},angles);
        down = rotate({0,1,0},angles);
    }

    CTexture* resolve() const
    {
        if (generation != MapTextureGeneration()) {
            cachedTexture = g_texMgr.GetTexture(texture.c_str(),false);
            generation = MapTextureGeneration();
        }
        if (cachedTexture && cachedTexture != &CTexMgr::s_dummy_texture)
            cachedTexture->m_timeStamp = GetTickCount();
        return cachedTexture;
    }
};

struct ParticleStats {
    unsigned frames = 0, emitters = 0, candidates = 0, drawn = 0;
    double ms = 0;
};
thread_local ParticleStats particles;

// Evaluate from elapsed time so off-screen emitters need no updates.
void RenderToolEmitter(const PreparedEmitter& e, const matrix& view, float seconds)
{
    CTexture* texture = e.resolve();
    if (!texture || texture == &CTexMgr::s_dummy_texture) return;
    const auto right = e.fixed ? e.right : vector3d{view.m[0][0],view.m[1][0],view.m[2][0]};
    const auto down = e.fixed ? e.down : vector3d{view.m[0][1],view.m[1][1],view.m[2][1]};

    // Stagger the slots of a bounded particle pool. Each generation gets its
    // own deterministic seed without consuming gameplay's random stream.
    for (int slot = 0; slot < e.count; ++slot) {
        unsigned seed = e.seed*0x9e3779b9u + unsigned(slot)*0x85ebca6bu;
        auto sample = [&](float a, float b) {
            seed ^= seed << 13;
            seed ^= seed >> 17;
            seed ^= seed << 5;
            return a + (b-a)*float(seed >> 8)*(1.0f/16777216.0f);
        };
        float age = 0, fade = 1;
        if (!e.permanent) {
            const float rate = sample(e.rate[0], e.rate[1]);
            const float life = sample(e.life[0], e.life[1]);
            if (rate < 0.0001f || life <= 0) continue;
            const float period = std::max(life, e.count/rate);
            const float phase = seconds/period + float(slot)/e.count;
            age = (phase - std::floor(phase))*period;
            if (age >= life) continue;
            seed ^= unsigned(std::floor(phase))*0x27d4eb2du;
            fade = std::min(1.0f, std::min(age,life-age)*4.0f/life);
        }
        auto offset = [&](float radius, float a, float b, float gravity) {
            return sample(-radius,radius) + e.speed*age*(sample(a,b) + 0.5f*gravity*age);
        };
        const vector3d center = AddVec3(e.pos, {
            offset(e.radius.x,e.dir1.x,e.dir2.x,e.gravity.x),
            offset(e.radius.y,e.dir1.y,e.dir2.y,e.gravity.y),
            offset(e.radius.z,e.dir1.z,e.dir2.z,e.gravity.z)});
        const float half = sample(e.size[0],e.size[1])*0.5f;
        const vector3d dx = ScaleVec3(right,half*e.scale[0]);
        const vector3d dy = ScaleVec3(down,half*e.scale[1]);
        tlvertex3d vertices[4]{};
        // Wide smoke volumes can straddle the frustum while most of their
        // particles lie entirely outside it. Reject only a shared clip edge.
        unsigned outside = 15;
        int i = 0;
        for (; i < 4; ++i) {
            const auto corner = AddVec3(AddVec3(center,ScaleVec3(dx,i&1 ? 1.f : -1.f)),
                ScaleVec3(dy,i&2 ? 1.f : -1.f));
            if (!ProjectPoint(g_renderer,view,corner,&vertices[i])) break;
            const auto& v = vertices[i];
            outside &= (v.x < -1 ? 1u : 0u) | (v.x > g_renderer.m_width+1 ? 2u : 0u)
                | (v.y < -1 ? 4u : 0u) | (v.y > g_renderer.m_height+1 ? 8u : 0u);
        }
        if (i != 4 || outside) continue;
        // Defer color, specular and UV work until all clip tests pass.
        auto channel = [&](int i) {
            const float factor = i == 3 || e.src != D3DBLEND_SRCALPHA ? fade : 1.0f;
            return unsigned(std::clamp(e.color[i]*factor,0.0f,255.0f));
        };
        const unsigned color = (channel(3)<<24) | (channel(0)<<16) | (channel(1)<<8) | channel(2);
        for (int j = 0; j < 4; ++j) {
            vertices[j].color = color;
            vertices[j].tu = float(j&1);
            vertices[j].tv = float(j>>1);
        }
        RPFace* face = g_renderer.BorrowNullRP();
        if (!face) return;
        face->primType = D3DPT_TRIANGLESTRIP;
        face->verts = face->m_verts;
        face->numVerts = 4;
        face->indices = nullptr;
        face->numIndices = 0;
        face->tex = texture;
        face->mtPreset = 0;
        face->cullMode = D3DCULL_NONE;
        // SRCALPHASAT = min(srcAlpha, 1-dstAlpha) on the opaque world target.
        face->srcAlphaMode = e.src == 11 ? D3DBLEND_ZERO : D3DBLEND(e.src);
        face->destAlphaMode = D3DBLEND(e.dest);
        face->alphaSortKey = 0;
        std::copy(vertices,vertices+4,face->m_verts);
        g_renderer.AddRP(face,1|4|(e.depth ? 0 : 8));
        ++particles.drawn;
    }
}

class CFixedWorldEffect : public CAbleToMakeEffect {
public:
    explicit CFixedWorldEffect(const C3dWorldRes::effectSrcInfo& source, const effecttool::Emitter* tool = nullptr)
        : m_source(source)
        , m_spawnTick(timeGetTime())
        , m_effect(nullptr)
        , m_useEmitter(source.type >= 0)
        , m_emitFrames(std::isfinite(source.emitSpeed) ? static_cast<int>((std::max)(0.0f, (std::min)(source.emitSpeed, 1000000.0f))) : 0)
        , m_processCnt(0)
        , m_emitted(false)
    {
        m_pos = source.pos;
        if (tool) {
            m_tool = std::make_unique<PreparedEmitter>(*tool);
            return;
        }
        if (m_useEmitter) {
            m_processCnt = m_emitFrames - (rand() % 24);
        } else {
            m_effect = CreateWorldRagEffect(source);
        }
    }

    ~CFixedWorldEffect() override
    {
        delete m_effect;
    }

    u8 OnProcess() override
    {
        if (m_tool) return 1;
        if (m_useEmitter) {
            CGameMode* mode = g_modeMgr.GetCurrentGameMode();
            if (!mode || !mode->m_view || !mode->m_world || !mode->m_world->m_player || !g_isSkipFrame) return 1;
            const vector3d& playerPos = mode->m_world->m_player->m_pos;
            const float dx = playerPos.x - m_source.pos.x;
            const float dz = playerPos.z - m_source.pos.z;
            if (!g_session.m_isEffectOn || dx * dx + dz * dz >= 130.0f * 130.0f) {
                if (m_emitted) DetachEffects();
                m_emitted = false;
                m_processCnt = m_emitFrames;
                return 1;
            }
            // Ref CEffectMaker: positive intervals repeat; zero launches once
            // while in range. Use the real effect id, not the RSW editor label.
            if ((m_emitFrames == 0 && !m_emitted)
                || (m_emitFrames > 0 && m_processCnt >= m_emitFrames)) {
                m_processCnt = 0;
                if (CRagEffect* effect = LaunchEffect(m_source.type, vector3d{}, 0.0f)) {
                    const vector3d params[2] = {
                        vector3d{ m_source.param[0], m_source.param[1], m_source.param[2] },
                        vector3d{ m_source.param[3], 0.0f, 0.0f }
                    };
                    effect->SendMsg(effect,
                        46,
                        reinterpret_cast<msgparam_t>(params),
                        0,
                        0);
                    m_emitted = true;
                }
            }
            ++m_processCnt;
            return 1;
        }

        if (m_effect) {
            return m_effect->OnProcess();
        }
        return 1;
    }

    bool IsPortalLike() const
    {
        return IsPortalLikeEffect(m_source);
    }

    bool CoversAttrCell(const C3dAttr& attr, int attrX, int attrY) const
    {
        return IsPortalLike() && DoesWorldPositionCoverAttrCell(attr, m_source.pos, ResolveFixedEffectRadius(m_source), attrX, attrY);
    }

    bool ResolveCullSphere(vector3d* outCenter, float* outRadius) const
    {
        if (!outCenter || !outRadius) {
            return false;
        }

        if (m_tool) {
            *outCenter = m_tool->pos;
            *outRadius = m_tool->cullRadius;
            return true;
        }
        if (!m_useEmitter && m_effect && m_effect->ResolveCullSphere(outCenter, outRadius)) {
            return true;
        }

        const float baseRadius = ResolveFixedEffectRadius(m_source);
        const float height = ResolveFixedEffectHeight(m_source);
        *outCenter = m_source.pos;
        *outRadius = std::sqrt(baseRadius * baseRadius + height * height);
        return true;
    }

    void Render(matrix* viewMatrix) override
    {
        if (m_tool && viewMatrix && g_session.m_isEffectOn) {
            const bool sample = DebugLogEnabled(DebugLogPerformance);
            const double start = sample ? WorldNowMs() : 0;
            RenderToolEmitter(*m_tool,*viewMatrix,float(DWORD(timeGetTime()-m_spawnTick))*0.001f);
            if (sample) {
                ++particles.emitters;
                particles.candidates += m_tool->count;
                particles.ms += WorldNowMs() - start;
            }
        }
        if (m_useEmitter) {
            return;
        }

        if (m_effect) {
            m_effect->Render(viewMatrix);
            return;
        }

        if (!viewMatrix) {
            return;
        }

        auto packColor = [](unsigned int alpha, COLORREF color) -> unsigned int {
            return (alpha << 24)
                | (static_cast<unsigned int>(GetRValue(color)) << 16)
                | (static_cast<unsigned int>(GetGValue(color)) << 8)
                | static_cast<unsigned int>(GetBValue(color));
        };

        auto submitQuad = [&](const vector3d (&quad)[4],
                              unsigned int color0,
                              unsigned int color1,
                              D3DBLEND destBlend,
                              float alphaSortKey) {
            RPFace* face = g_renderer.BorrowNullRP();
            if (!face) {
                return;
            }

            face->primType = D3DPT_TRIANGLESTRIP;
            face->verts = face->m_verts;
            face->numVerts = 4;
            face->indices = nullptr;
            face->numIndices = 0;
            face->tex = nullptr;
            face->mtPreset = 0;
            face->cullMode = D3DCULL_NONE;
            face->srcAlphaMode = D3DBLEND_SRCALPHA;
            face->destAlphaMode = destBlend;
            face->alphaSortKey = alphaSortKey;

            for (int index = 0; index < 4; ++index) {
                if (!ProjectPoint(g_renderer, *viewMatrix, quad[index], &face->m_verts[index])) {
                    return;
                }
                face->m_verts[index].color = index >= 2 ? color1 : color0;
                face->m_verts[index].specular = 0xFF000000u;
                face->m_verts[index].tu = (index == 0 || index == 2) ? 0.0f : 1.0f;
                face->m_verts[index].tv = (index <= 1) ? 0.0f : 1.0f;
            }

            g_renderer.AddRP(face, 1);
        };

        vector3d center = m_source.pos;
        const DWORD elapsed = timeGetTime() - m_spawnTick;
        const float timeSeconds = static_cast<float>(elapsed) * 0.001f;
        const bool portalLike = IsPortalLikeEffect(m_source);
        const float baseRadius = ResolveFixedEffectRadius(m_source);
        const COLORREF ringColor = ResolveFixedEffectColor(m_source);
        if (!portalLike) {
            vector3d center = m_source.pos;
            if (g_world.m_attr) {
                center.y = g_world.m_attr->GetHeight(center.x, center.z) + kFixedEffectBaseHeightOffset;
            }

            tlvertex3d centerVert{};
            if (!ProjectPoint(g_renderer, *viewMatrix, center, &centerVert)) {
                return;
            }

            const float bandHeight = ResolveFixedEffectHeight(m_source);
            const float pulse = baseRadius * 0.05f * std::sin(timeSeconds * 2.1f);
            const float outerRadius = baseRadius + pulse;
            const float innerRadius = outerRadius * 0.6f;
            const float rotation = timeSeconds * 0.9f;
            const unsigned int ringColorBottom = packColor(144u, ringColor);
            const unsigned int ringColorTop = packColor(48u, ringColor);

            for (int segment = 0; segment < kPortalRingSegments; ++segment) {
                const float angle0 = rotation + (2.0f * 3.14159265f * static_cast<float>(segment) / static_cast<float>(kPortalRingSegments));
                const float angle1 = rotation + (2.0f * 3.14159265f * static_cast<float>(segment + 1) / static_cast<float>(kPortalRingSegments));
                const vector3d ringQuad[4] = {
                    vector3d{ center.x + std::cos(angle0) * innerRadius, center.y, center.z + std::sin(angle0) * innerRadius },
                    vector3d{ center.x + std::cos(angle1) * innerRadius, center.y, center.z + std::sin(angle1) * innerRadius },
                    vector3d{ center.x + std::cos(angle0) * outerRadius, center.y, center.z + std::sin(angle0) * outerRadius },
                    vector3d{ center.x + std::cos(angle1) * outerRadius, center.y, center.z + std::sin(angle1) * outerRadius },
                };
                submitQuad(ringQuad, ringColorBottom, ringColorTop, D3DBLEND_INVSRCALPHA, centerVert.oow);
            }
            return;
        }

        RenderPortalEffectAtPosition(m_source.pos,
            *viewMatrix,
            ringColor,
            baseRadius,
            ResolveFixedEffectHeight(m_source),
            timeSeconds,
            0.0f,
            true,
            PortalVisualStyle::Portal);
    }

private:
    C3dWorldRes::effectSrcInfo m_source;
    std::unique_ptr<PreparedEmitter> m_tool;
    DWORD m_spawnTick;
    CRagEffect* m_effect;
    bool m_useEmitter;
    int m_emitFrames;
    int m_processCnt;
    bool m_emitted;
};

vector3d LerpVec3(const vector3d& a, const vector3d& b, float t)
{
    return vector3d{
        a.x + (b.x - a.x) * t,
        a.y + (b.y - a.y) * t,
        a.z + (b.z - a.z) * t,
    };
}

class CWorldProjectile : public CGameObject {
public:
    CWorldProjectile(const vector3d& startPos,
        const vector3d& targetPos,
        u32 targetGid,
        WorldProjectileVisual visual,
        float travelFrames,
        float delayFrames)
        : m_startPos(ResolveAnchorPosition(startPos))
        , m_currentPos(ResolveAnchorPosition(startPos))
        , m_lastPos(ResolveAnchorPosition(startPos))
        , m_snapshotTargetPos(ResolveAnchorPosition(targetPos))
        , m_targetPos(ResolveAnchorPosition(targetPos))
        , m_targetGid(targetGid)
        , m_visual(visual)
        , m_travelFrames((std::max)(1.0f, travelFrames))
        , m_delayFrames((std::max)(0.0f, delayFrames))
        , m_startTick(timeGetTime())
    {
    }

    u8 OnProcess() override
    {
        const u32 now = timeGetTime();
        const float elapsedFrames = static_cast<float>(now - m_startTick) / 24.0f;
        if (elapsedFrames < m_delayFrames) {
            return 1;
        }

        if (!m_initializedTravel) {
            vector3d resolvedTarget{};
            if (ResolveLiveTargetPosition(&resolvedTarget)) {
                m_targetPos = resolvedTarget;
            }
            m_currentPos = m_startPos;
            m_lastPos = m_startPos;
            m_initializedTravel = true;
        }

        const float travelElapsed = elapsedFrames - m_delayFrames;
        const float progress = (std::min)(1.0f, (std::max)(0.0f, travelElapsed / m_travelFrames));
        m_lastPos = m_currentPos;
        m_currentPos = LerpVec3(m_startPos, m_targetPos, progress);
        return progress < 1.0f ? 1 : 0;
    }

    void Render(matrix* viewMatrix) override
    {
        if (!viewMatrix || !m_initializedTravel) {
            return;
        }

        CTexture* texture = ResolveTexture();
        if (!texture) {
            if (!m_loggedTextureFailure) {
                DbgLog("[Projectile] render skipped visual=%d reason=no-texture start=(%.2f,%.2f,%.2f) target=(%.2f,%.2f,%.2f)\n",
                    static_cast<int>(m_visual),
                    m_startPos.x,
                    m_startPos.y,
                    m_startPos.z,
                    m_targetPos.x,
                    m_targetPos.y,
                    m_targetPos.z);
                m_loggedTextureFailure = true;
            }
            return;
        }

        tlvertex3d anchor{};
        if (!ProjectPoint(g_renderer, *viewMatrix, m_currentPos, &anchor)) {
            if (!m_loggedProjectionFailure) {
                DbgLog("[Projectile] render skipped visual=%d reason=project-fail pos=(%.2f,%.2f,%.2f) target=(%.2f,%.2f,%.2f)\n",
                    static_cast<int>(m_visual),
                    m_currentPos.x,
                    m_currentPos.y,
                    m_currentPos.z,
                    m_targetPos.x,
                    m_targetPos.y,
                    m_targetPos.z);
                m_loggedProjectionFailure = true;
            }
            return;
        }

        vector3d dirTarget = m_targetPos;
        const float frameDeltaSq = SquareDistance2d(m_currentPos, m_lastPos);
        if (frameDeltaSq > 1.0e-4f) {
            dirTarget = vector3d{
                m_currentPos.x + (m_currentPos.x - m_lastPos.x),
                m_currentPos.y + (m_currentPos.y - m_lastPos.y),
                m_currentPos.z + (m_currentPos.z - m_lastPos.z),
            };
        }

        tlvertex3d dirAnchor{};
        float dirX = 1.0f;
        float dirY = 0.0f;
        if (ProjectPoint(g_renderer, *viewMatrix, dirTarget, &dirAnchor)) {
            dirX = dirAnchor.x - anchor.x;
            dirY = dirAnchor.y - anchor.y;
        }

        const float screenSpeed = std::sqrt((std::max)(0.0f, dirX * dirX + dirY * dirY));
        const float baseLength = m_visual == WorldProjectileVisual::Arrow ? 24.0f : 18.0f;
        const float baseWidth = m_visual == WorldProjectileVisual::Arrow ? 7.0f : 13.0f;
        const float length = baseLength + (std::min)(12.0f, screenSpeed * 0.2f);
        const unsigned int mainColor = m_visual == WorldProjectileVisual::Arrow ? 0xF0FFFFFFu : 0xE8FFFFFFu;
        const unsigned int trailColor = m_visual == WorldProjectileVisual::Arrow ? 0x70D8C8A0u : 0x70FFFFFFu;

        if (screenSpeed > 2.0f) {
            tlvertex3d trailAnchor = anchor;
            trailAnchor.x -= dirX * 0.2f;
            trailAnchor.y -= dirY * 0.2f;
            SubmitScreenSpaceRotatedQuad(trailAnchor,
                texture,
                dirX,
                dirY,
                length * 1.45f,
                baseWidth * 0.9f,
                trailColor,
                D3DBLEND_ONE,
                anchor.oow - 0.0001f,
                1 | 4 | 8);
        }

        SubmitScreenSpaceRotatedQuad(anchor,
            texture,
            dirX,
            dirY,
            length,
            baseWidth,
            mainColor,
            D3DBLEND_INVSRCALPHA,
            anchor.oow,
            1 | 4 | 8);

        if (!m_loggedFirstRender) {
            DbgLog("[Projectile] render visual=%d pos=(%.2f,%.2f,%.2f) target=(%.2f,%.2f,%.2f) screen=(%.1f,%.1f) speed=%.2f\n",
                static_cast<int>(m_visual),
                m_currentPos.x,
                m_currentPos.y,
                m_currentPos.z,
                m_targetPos.x,
                m_targetPos.y,
                m_targetPos.z,
                anchor.x,
                anchor.y,
                screenSpeed);
            m_loggedFirstRender = true;
        }
    }

    bool ResolveCullSphere(vector3d* outCenter, float* outRadius) const
    {
        if (!outCenter || !outRadius) {
            return false;
        }

        const vector3d start = m_initializedTravel ? m_currentPos : m_startPos;
        const vector3d end = m_initializedTravel ? m_targetPos : m_snapshotTargetPos;
        *outCenter = vector3d{
            (start.x + end.x) * 0.5f,
            (start.y + end.y) * 0.5f,
            (start.z + end.z) * 0.5f,
        };
        const float dx = end.x - start.x;
        const float dy = end.y - start.y;
        const float dz = end.z - start.z;
        const float halfDistance = std::sqrt(dx * dx + dy * dy + dz * dz) * 0.5f;
        *outRadius = halfDistance + (m_visual == WorldProjectileVisual::Arrow ? 12.0f : 16.0f);
        return true;
    }

private:
    static vector3d ResolveAnchorPosition(const vector3d& pos)
    {
        vector3d adjusted = pos;
        adjusted.y -= 10.0f;
        return adjusted;
    }

    static float SquareDistance2d(const vector3d& a, const vector3d& b)
    {
        const float dx = a.x - b.x;
        const float dz = a.z - b.z;
        return dx * dx + dz * dz;
    }

    bool ResolveLiveTargetPosition(vector3d* outTargetPos) const
    {
        if (!outTargetPos || m_targetGid == 0) {
            return false;
        }

        if (g_world.m_player && g_world.m_player->m_gid == m_targetGid) {
            *outTargetPos = ResolveAnchorPosition(g_world.m_player->m_pos);
            return true;
        }

        for (CGameActor* actor : g_world.m_actorList) {
            if (actor && actor->m_gid == m_targetGid) {
                *outTargetPos = ResolveAnchorPosition(actor->m_pos);
                return true;
            }
        }

        return false;
    }

    CTexture* ResolveTexture() const
    {
        return m_visual == WorldProjectileVisual::Arrow
            ? GetArrowProjectileTexture()
            : GetStoneProjectileTexture();
    }

    vector3d m_startPos{};
    vector3d m_currentPos{};
    vector3d m_lastPos{};
    vector3d m_snapshotTargetPos{};
    vector3d m_targetPos{};
    u32 m_targetGid = 0;
    WorldProjectileVisual m_visual = WorldProjectileVisual::Arrow;
    float m_travelFrames = 8.0f;
    float m_delayFrames = 0.0f;
    u32 m_startTick = 0;
    bool m_initializedTravel = false;
    bool m_loggedFirstRender = false;
    bool m_loggedTextureFailure = false;
    bool m_loggedProjectionFailure = false;
};

class CLevelUpEffect : public CGameObject {
public:
    CLevelUpEffect(CGameActor* actor, u32 effectId)
        : m_actor(actor)
        , m_origin(actor ? actor->m_pos : vector3d{})
        , m_spawnTick(timeGetTime())
        , m_effectId(effectId)
    {
    }

    u8 OnProcess() override
    {
        return (timeGetTime() - m_spawnTick) < ResolveLifeMs() ? 1 : 0;
    }

    void Render(matrix* viewMatrix) override
    {
        if (!viewMatrix) {
            return;
        }

        const DWORD elapsed = timeGetTime() - m_spawnTick;
        const float timeSeconds = static_cast<float>(elapsed) * 0.001f;
        if (timeSeconds <= 0.0f) {
            return;
        }

        const float totalLife = static_cast<float>(ResolveLifeMs()) * 0.001f;
        const float normalized = (std::min)(1.0f, timeSeconds / totalLife);
        const float fadeOut = normalized < 0.72f ? 1.0f : (1.0f - (normalized - 0.72f) / 0.28f);
        if (fadeOut <= 0.0f) {
            return;
        }

        tlvertex3d anchor{};
        if (!ResolveProjectedAnchor(*viewMatrix, &anchor)) {
            return;
        }

        switch (m_effectId) {
        case 158:
            RenderJobLevel(anchor, normalized, fadeOut, false);
            break;
        case 337:
            RenderJobLevel(anchor, normalized, fadeOut, true);
            break;
        case 338:
            RenderSuperAngel(anchor, normalized, fadeOut, false);
            break;
        case 582:
            RenderSuperAngel(anchor, normalized, fadeOut, true);
            break;
        case 371:
        default:
            RenderAngel(anchor, normalized, fadeOut);
            break;
        }
    }

    void OnActorDeleted(const CGameActor* actor) override
    {
        if (!actor || m_actor != actor) {
            return;
        }

        m_origin = m_actor->m_pos;
        m_actor = nullptr;
    }

private:
    DWORD ResolveLifeMs() const
    {
        switch (m_effectId) {
        case 158:
            return 1500u;
        case 337:
            return 1650u;
        case 338:
        case 582:
            return 1800u;
        case 371:
        default:
            return 1700u;
        }
    }

    bool ResolveProjectedAnchor(const matrix& viewMatrix, tlvertex3d* outAnchor) const
    {
        if (!outAnchor) {
            return false;
        }

        const vector3d base = m_actor ? m_actor->m_pos : m_origin;
        if (!ProjectPoint(g_renderer, viewMatrix, base, outAnchor)) {
            return false;
        }

        // Ref CRagEffect::ProcessEZ2STR uses the actor's projected position with a default y offset of -80.
        outAnchor->y -= 80.0f;
        return true;
    }

    float ResolveFadeAlpha(float fadeOut, float maxAlpha) const
    {
        return static_cast<float>(static_cast<unsigned int>(maxAlpha * fadeOut));
    }

    void RenderAngel(const tlvertex3d& anchor, float normalized, float fadeOut) const
    {
        const COLORREF glowColor = RGB(255, 236, 168);
        const COLORREF wingColor = RGB(255, 250, 236);
        const unsigned int alpha = static_cast<unsigned int>(ResolveFadeAlpha(fadeOut, 210.0f));
        const int renderFlags = 1 | 4 | 8;
        const float risePx = normalized * 10.0f;

        CTexture* wingTexture = GetAngelWingTexture();
        if (!wingTexture) {
            wingTexture = GetPortalAuraTexture();
        }

        if (wingTexture) {
            for (int side = -1; side <= 1; side += 2) {
                SubmitScreenSpaceBillboard(anchor,
                    wingTexture,
                    static_cast<float>(side) * (54.0f + normalized * 8.0f),
                    risePx - 6.0f,
                    wingTexture == GetPortalAuraTexture() ? 150.0f : 118.0f,
                    wingTexture == GetPortalAuraTexture() ? 206.0f : 166.0f,
                    PackPortalColor(static_cast<unsigned int>(alpha * 0.95f), wingColor),
                    D3DBLEND_ONE,
                    0.0f,
                    renderFlags);
            }
        }

        SubmitScreenSpaceBillboard(anchor,
            GetPortalParticleTexture(false),
            0.0f,
            risePx - 2.0f,
            118.0f + normalized * 22.0f,
            228.0f + normalized * 34.0f,
            PackPortalColor(static_cast<unsigned int>(alpha * 0.8f), wingColor),
            D3DBLEND_ONE,
            0.0f,
            renderFlags);

        SubmitScreenSpaceBillboard(anchor,
            GetPortalRingTexture(),
            0.0f,
            risePx + 38.0f,
            136.0f + normalized * 20.0f,
            34.0f + normalized * 6.0f,
            PackPortalColor(static_cast<unsigned int>(alpha * 0.7f), glowColor),
            D3DBLEND_ONE,
            0.0f,
            renderFlags);

        for (int sparkIndex = 0; sparkIndex < 8; ++sparkIndex) {
            const float seed = (static_cast<float>(sparkIndex) + 0.5f) / 8.0f;
            const float angle = seed * 6.2831853f;
            SubmitScreenSpaceBillboard(anchor,
                GetPortalParticleTexture((sparkIndex & 1) != 0),
                std::cos(angle) * (16.0f + normalized * 30.0f),
                risePx - (18.0f + normalized * 44.0f + seed * 12.0f),
                18.0f,
                34.0f,
                PackPortalColor(static_cast<unsigned int>(alpha * (0.3f + 0.5f * (1.0f - seed))), glowColor),
                D3DBLEND_ONE,
                0.0f,
                renderFlags);
        }
    }

    void RenderEntry(const tlvertex3d& anchor, float normalized, float fadeOut) const
    {
        const COLORREF glowColor = RGB(255, 214, 144);
        const unsigned int alpha = static_cast<unsigned int>(ResolveFadeAlpha(fadeOut, 185.0f));
        const int renderFlags = 1 | 4 | 8;
        const float risePx = normalized * 10.0f;

        if (CTexture* burstTexture = GetJobLevelTexture()) {
            SubmitScreenSpaceBillboard(anchor,
                burstTexture,
                0.0f,
                risePx,
                112.0f + normalized * 40.0f,
                112.0f + normalized * 40.0f,
                PackPortalColor(static_cast<unsigned int>(alpha * 0.95f), RGB(255, 248, 220)),
                D3DBLEND_ONE,
                0.0f,
                renderFlags);
        }

        for (int index = 0; index < 10; ++index) {
            const float seed = (static_cast<float>(index) + 0.5f) / 10.0f;
            const float angle = seed * 6.2831853f + normalized * 5.0f;
            SubmitScreenSpaceBillboard(anchor,
                GetPortalParticleTexture((index & 1) != 0),
                std::cos(angle) * (18.0f + normalized * 38.0f),
                risePx - (14.0f + normalized * 26.0f),
                22.0f,
                30.0f,
                PackPortalColor(static_cast<unsigned int>(alpha * (0.4f + 0.5f * (1.0f - seed))), glowColor),
                D3DBLEND_ONE,
                0.0f,
                renderFlags);
        }
    }

    void RenderJobLevel(const tlvertex3d& anchor, float normalized, float fadeOut, bool advanced) const
    {
        const COLORREF glowColor = advanced ? RGB(255, 188, 112) : RGB(255, 214, 144);
        const COLORREF coreColor = advanced ? RGB(255, 242, 220) : RGB(255, 248, 232);
        const unsigned int alpha = static_cast<unsigned int>(ResolveFadeAlpha(fadeOut, advanced ? 210.0f : 190.0f));
        const int renderFlags = 1 | 4 | 8;
        const float risePx = normalized * 10.0f;

        SubmitScreenSpaceBillboard(anchor,
            GetPortalRingTexture(),
            0.0f,
            risePx + 12.0f,
            (advanced ? 154.0f : 140.0f) + normalized * 22.0f,
            38.0f,
            PackPortalColor(static_cast<unsigned int>(alpha * 0.46f), glowColor),
            D3DBLEND_ONE,
            0.0f,
            renderFlags);

        if (CTexture* burstTexture = GetJobLevelTexture()) {
            const float size = (advanced ? 156.0f : 136.0f) + normalized * 30.0f;
            SubmitScreenSpaceBillboard(anchor,
                burstTexture,
                0.0f,
                risePx - 4.0f,
                size,
                size,
                PackPortalColor(static_cast<unsigned int>(alpha * 0.98f), coreColor),
                D3DBLEND_ONE,
                0.0f,
                renderFlags);
        }

        for (int index = 0; index < 6; ++index) {
            const float seed = (static_cast<float>(index) + 0.5f) / 6.0f;
            const float angle = seed * 6.2831853f + normalized * 2.8f;
            SubmitScreenSpaceBillboard(anchor,
                GetPortalParticleTexture((index & 1) != 0),
                std::cos(angle) * (22.0f + normalized * 26.0f),
                risePx - (12.0f + normalized * 24.0f + seed * 10.0f),
                20.0f,
                28.0f,
                PackPortalColor(static_cast<unsigned int>(alpha * (0.38f + 0.4f * (1.0f - seed))), glowColor),
                D3DBLEND_ONE,
                0.0f,
                renderFlags);
        }
    }

    void RenderSuperAngel(const tlvertex3d& anchor, float normalized, float fadeOut, bool taekwonVariant) const
    {
        const COLORREF glowColor = taekwonVariant ? RGB(255, 206, 116) : RGB(255, 236, 180);
        const COLORREF accentColor = taekwonVariant ? RGB(255, 164, 92) : RGB(196, 236, 255);
        const unsigned int alpha = static_cast<unsigned int>(ResolveFadeAlpha(fadeOut, taekwonVariant ? 220.0f : 210.0f));
        const int renderFlags = 1 | 4 | 8;
        const float risePx = normalized * 12.0f;

        CTexture* wingTexture = GetAngelWingTexture();
        if (!wingTexture) {
            wingTexture = GetPortalAuraTexture();
        }

        if (wingTexture) {
            for (int wingIndex = 0; wingIndex < 4; ++wingIndex) {
                const float side = (wingIndex < 2) ? -1.0f : 1.0f;
                const float row = (wingIndex % 2 == 0) ? 0.0f : 1.0f;
                SubmitScreenSpaceBillboard(anchor,
                    wingTexture,
                    side * (46.0f + row * 24.0f + normalized * 8.0f),
                    risePx - (8.0f + row * 32.0f),
                    wingTexture == GetPortalAuraTexture() ? (122.0f + row * 20.0f) : (94.0f + row * 14.0f),
                    wingTexture == GetPortalAuraTexture() ? (168.0f + row * 30.0f) : (136.0f + row * 24.0f),
                    PackPortalColor(static_cast<unsigned int>(alpha * 0.85f), taekwonVariant ? accentColor : glowColor),
                    D3DBLEND_ONE,
                    0.0f,
                    renderFlags);
            }
        }

        SubmitScreenSpaceBillboard(anchor,
            GetPortalParticleTexture(false),
            0.0f,
            risePx - 10.0f,
            112.0f + normalized * 20.0f,
            192.0f + normalized * 24.0f,
            PackPortalColor(static_cast<unsigned int>(alpha * 0.78f), glowColor),
            D3DBLEND_ONE,
            0.0f,
            renderFlags);

        SubmitScreenSpaceBillboard(anchor,
            GetPortalRingTexture(),
            0.0f,
            risePx + 44.0f,
            150.0f + normalized * 18.0f,
            36.0f,
            PackPortalColor(static_cast<unsigned int>(alpha * 0.72f), taekwonVariant ? accentColor : glowColor),
            D3DBLEND_ONE,
            0.0f,
            renderFlags);

        for (int orbIndex = 0; orbIndex < 12; ++orbIndex) {
            const float seed = (static_cast<float>(orbIndex) + 0.5f) / 12.0f;
            const float angle = seed * 6.2831853f;
            SubmitScreenSpaceBillboard(anchor,
                GetPortalParticleTexture((orbIndex & 1) != 0),
                std::cos(angle) * (18.0f + seed * 26.0f + normalized * 24.0f),
                risePx - (18.0f + normalized * 40.0f + seed * 14.0f),
                18.0f,
                26.0f,
                PackPortalColor(static_cast<unsigned int>(alpha * (0.4f + 0.45f * (1.0f - seed))), (orbIndex % 2) == 0 ? glowColor : accentColor),
                D3DBLEND_ONE,
                0.0f,
                renderFlags);
        }
    }

    CGameActor* m_actor;
    vector3d m_origin;
    DWORD m_spawnTick;
    u32 m_effectId;
};

vector3d NormalizeVec3(const vector3d& value);
vector3d ScaleVec3(const vector3d& value, float scale);
vector3d AddVec3(const vector3d& a, const vector3d& b);
bool ProjectPoint(const CRenderer& renderer, const matrix& viewMatrix, const vector3d& point, tlvertex3d* outVertex);

float MaxBackgroundActorScale(const C3dActor& actor)
{
    return (std::max)(
        std::fabs(actor.m_scale.x),
        (std::max)(std::fabs(actor.m_scale.y), std::fabs(actor.m_scale.z)));
}

bool IsWorldSphereVisible(const vector3d& worldPos, float worldRadius, const matrix& viewMatrix)
{
    const float radius = (std::max)(1.0f, worldRadius);
    const float clipX = worldPos.x * viewMatrix.m[0][0]
        + worldPos.y * viewMatrix.m[1][0]
        + worldPos.z * viewMatrix.m[2][0]
        + viewMatrix.m[3][0];
    const float clipY = worldPos.x * viewMatrix.m[0][1]
        + worldPos.y * viewMatrix.m[1][1]
        + worldPos.z * viewMatrix.m[2][1]
        + viewMatrix.m[3][1];
    const float clipZ = worldPos.x * viewMatrix.m[0][2]
        + worldPos.y * viewMatrix.m[1][2]
        + worldPos.z * viewMatrix.m[2][2]
        + viewMatrix.m[3][2];

    if (!std::isfinite(clipZ) || clipZ < (kBackgroundObjectCullNearZ - radius) || clipZ > (kBackgroundObjectCullFarZ + radius)) {
        return false;
    }

    const float projectedX = g_renderer.m_xoffset + clipX * g_renderer.m_hpc / clipZ;
    const float projectedY = g_renderer.m_yoffset + clipY * g_renderer.m_vpc / clipZ;
    const float projectedRadius = (std::max)(
        kBackgroundObjectCullPadding,
        radius * ((std::max)(std::fabs(g_renderer.m_hpc), std::fabs(g_renderer.m_vpc)) / clipZ));

    return projectedX >= -projectedRadius
        && projectedX <= static_cast<float>(g_renderer.m_width) + projectedRadius
        && projectedY >= -projectedRadius
        && projectedY <= static_cast<float>(g_renderer.m_height) + projectedRadius;
}

bool IsBackgroundActorVisible(const C3dActor& actor,
    const matrix& viewMatrix,
    float* outProjectedRadius = nullptr,
    float* outClipZ = nullptr)
{
    const float worldRadius = (std::max)(1.0f, actor.m_boundRadius * (std::max)(1.0f, MaxBackgroundActorScale(actor)));
    const float clipX = actor.m_pos.x * viewMatrix.m[0][0]
        + actor.m_pos.y * viewMatrix.m[1][0]
        + actor.m_pos.z * viewMatrix.m[2][0]
        + viewMatrix.m[3][0];
    const float clipY = actor.m_pos.x * viewMatrix.m[0][1]
        + actor.m_pos.y * viewMatrix.m[1][1]
        + actor.m_pos.z * viewMatrix.m[2][1]
        + viewMatrix.m[3][1];
    const float clipZ = actor.m_pos.x * viewMatrix.m[0][2]
        + actor.m_pos.y * viewMatrix.m[1][2]
        + actor.m_pos.z * viewMatrix.m[2][2]
        + viewMatrix.m[3][2];

    if (outClipZ) {
        *outClipZ = clipZ;
    }
    if (!std::isfinite(clipZ) || clipZ < (kBackgroundObjectCullNearZ - worldRadius) || clipZ > (kBackgroundObjectCullFarZ + worldRadius)) {
        return false;
    }

    const float projectedX = g_renderer.m_xoffset + clipX * g_renderer.m_hpc / clipZ;
    const float projectedY = g_renderer.m_yoffset + clipY * g_renderer.m_vpc / clipZ;
    const float projectedRadius = (std::max)(
        kBackgroundObjectCullPadding,
        worldRadius * ((std::max)(std::fabs(g_renderer.m_hpc), std::fabs(g_renderer.m_vpc)) / clipZ));

    if (outProjectedRadius) {
        *outProjectedRadius = projectedRadius;
    }

    return projectedX >= -projectedRadius
        && projectedX <= static_cast<float>(g_renderer.m_width) + projectedRadius
        && projectedY >= -projectedRadius
        && projectedY <= static_cast<float>(g_renderer.m_height) + projectedRadius;
}

bool ShouldRenderBackgroundActor(const C3dActor& actor, const matrix& viewMatrix)
{
    float projectedRadius = 0.0f;
    float clipZ = 0.0f;
    if (!IsBackgroundActorVisible(actor, viewMatrix, &projectedRadius, &clipZ)) {
        return false;
    }

    auto shouldCullByScreenSize = [](const C3dActor& candidate, float candidateProjectedRadius, float candidateClipZ) {
        if (candidate.m_animType != 0 || candidateClipZ <= 0.0f) {
            return false;
        }

        float nearZ = 0.0f;
        float farZ = 0.0f;
        float minProjectedRadiusNear = 0.0f;
        float minProjectedRadiusFar = 0.0f;
        if (candidate.m_boundRadius <= 24.0f) {
            nearZ = kBackgroundTinyPropCullNearZ;
            farZ = kBackgroundTinyPropCullFarZ;
            minProjectedRadiusNear = kBackgroundTinyPropMinProjectedRadiusNear;
            minProjectedRadiusFar = kBackgroundTinyPropMinProjectedRadiusFar;
        } else if (candidate.m_boundRadius <= 48.0f) {
            nearZ = kBackgroundSmallPropCullNearZ;
            farZ = kBackgroundSmallPropCullFarZ;
            minProjectedRadiusNear = kBackgroundSmallPropMinProjectedRadiusNear;
            minProjectedRadiusFar = kBackgroundSmallPropMinProjectedRadiusFar;
        } else if (candidate.m_boundRadius <= 72.0f) {
            nearZ = kBackgroundMediumPropCullNearZ;
            farZ = kBackgroundMediumPropCullFarZ;
            minProjectedRadiusNear = kBackgroundMediumPropMinProjectedRadiusNear;
            minProjectedRadiusFar = kBackgroundMediumPropMinProjectedRadiusFar;
        } else {
            return false;
        }

        if (candidateClipZ < nearZ) {
            return false;
        }

        const float t = (std::min)(1.0f,
            (std::max)(0.0f, (candidateClipZ - nearZ) / (farZ - nearZ)));
        const float minProjectedRadius = minProjectedRadiusNear
            + (minProjectedRadiusFar - minProjectedRadiusNear) * t;
        return candidateProjectedRadius < minProjectedRadius;
    };

    if (shouldCullByScreenSize(actor, projectedRadius, clipZ)) {
        return false;
    }

    return true;
}

bool ResolveGameObjectCullSphere(const CGameObject& object, vector3d* outCenter, float* outRadius)
{
    if (!outCenter || !outRadius) {
        return false;
    }

    if (const CFixedWorldEffect* effect = dynamic_cast<const CFixedWorldEffect*>(&object)) {
        return effect->ResolveCullSphere(outCenter, outRadius);
    }

    if (const CRagEffect* effect = dynamic_cast<const CRagEffect*>(&object)) {
        return effect->ResolveCullSphere(outCenter, outRadius);
    }

    if (const CWorldProjectile* projectile = dynamic_cast<const CWorldProjectile*>(&object)) {
        return projectile->ResolveCullSphere(outCenter, outRadius);
    }

    return false;
}

bool ShouldRenderGameObject(const CGameObject& object, const matrix& viewMatrix)
{
    vector3d center{};
    float radius = 0.0f;
    if (!ResolveGameObjectCullSphere(object, &center, &radius)) {
        return true;
    }
    return IsWorldSphereVisible(center, radius, viewMatrix);
}

u32 ResolveBackgroundActorUpdateInterval(const C3dActor& actor,
    const vector3d* focusPos,
    const matrix* viewMatrix)
{
    if (viewMatrix && ShouldRenderBackgroundActor(actor, *viewMatrix)) {
        return 1;
    }

    if (!focusPos) {
        return kBackgroundAnimVeryFarInterval;
    }

    const float dx = actor.m_pos.x - focusPos->x;
    const float dz = actor.m_pos.z - focusPos->z;
    const float distanceSq = dx * dx + dz * dz;
    if (distanceSq <= kBackgroundAnimNearDistance * kBackgroundAnimNearDistance) {
        return kBackgroundAnimNearInterval;
    }
    if (distanceSq <= kBackgroundAnimMidDistance * kBackgroundAnimMidDistance) {
        return kBackgroundAnimMidInterval;
    }
    if (distanceSq <= kBackgroundAnimFarDistance * kBackgroundAnimFarDistance) {
        return kBackgroundAnimFarInterval;
    }
    return kBackgroundAnimVeryFarInterval;
}

u32 ResolveActorRenderColor(const CPc& actor, u32 visibilityAlpha)
{
    const u32 tint = actor.GetRenderTint();
    return ro::actor::ResolveBillboardColor(visibilityAlpha,
        static_cast<u8>(tint >> 24), static_cast<u8>(tint >> 16),
        static_cast<u8>(tint >> 8), static_cast<u8>(tint),
        actor.m_isSingleColor != 0, actor.m_colorOfSingleColor);
}

bool RenderCachedBillboard(const CWorld::BillboardScreenEntry& entry, bool localPlayer)
{
    CPc* actor = entry.actor;
    const u32 now = timeGetTime();
    if (!actor || Gr2MonsterModel(actor->m_job) || !actor->ShouldDrawSprite(now) || !actor->m_billboardTexture) {
        return false;
    }

    u32 alpha = 255u;
    if (actor->IsHideFadeActive(now)) {
        alpha = (std::min)(alpha, actor->GetHideFadeAlpha(now));
    }

    if (actor->m_vanishTime != 0) {
        const auto ticksRemaining = ro::timer::TickDelta(actor->m_vanishTime, now);
        if (ticksRemaining < 0) {
            return false;
        }

        const u32 fadeAlpha = static_cast<u32>(ticksRemaining) >> 1;
        alpha = (std::min)(alpha, (std::min)(255u, fadeAlpha));
    }

    float lightRed = 1.0f;
    float lightGreen = 1.0f;
    float lightBlue = 1.0f;
    if (g_world.m_ground) {
        g_world.m_ground->GetActorLightIntensity(actor->m_pos.x, actor->m_pos.z, lightRed, lightGreen, lightBlue);
    }
    const u32 billboardColor = ro::actor::ApplyLightIntensity(
        ResolveActorRenderColor(*actor, alpha),
        lightRed,
        lightGreen,
        lightBlue);

    RPFace* face = g_renderer.BorrowNullRP();
    if (!face) {
        return false;
    }

    face->primType = D3DPT_TRIANGLESTRIP;
    face->verts = face->m_verts;
    face->numVerts = 4;
    face->indices = nullptr;
    face->numIndices = 0;
    face->tex = actor->m_billboardTexture;
    face->mtPreset = kSpriteTextureMode;
    face->cullMode = D3DCULL_NONE;
    face->srcAlphaMode = D3DBLEND_SRCALPHA;
    face->destAlphaMode = D3DBLEND_INVSRCALPHA;
    face->alphaSortKey = 0.0f;

    tlvertex3d* verts = face->m_verts;
    for (int index = 0; index < 4; ++index) {
        verts[index].x = entry.renderX[index];
        verts[index].y = entry.renderY[index];
    }
    for (int index = 0; index < 4; ++index) {
        verts[index].z = entry.renderZ[index];
        verts[index].oow = entry.renderOow[index];
        verts[index].color = billboardColor;
        verts[index].specular = 0xFF000000u;
    }

    for (int index = 0; index < 4; ++index) {
        verts[index].tu = entry.renderU[index];
        verts[index].tv = entry.renderV[index];
    }

    face->alphaSortKey = entry.depthKey;

    // Ref/Pc.cpp:7363-7374 alternates an extra RF_EFFECT draw of layer 5.
    // Tick at the reference display cadence, independent of render FPS.
    const bool weaponVisible = (actor->m_BodyLight & actor->m_cachedLightMask & 4)
        && actor->m_lightLayerTextures[CPc::weaponLayer];
    if (weaponVisible) {
        actor->m_BodyFlag ^= actor->m_weaponFlashClock.advance(now) & 1u;
    } else {
        actor->m_weaponFlashClock = {};
        actor->m_BodyFlag = 0;
    }
    const bool flashWeapon = weaponVisible && actor->m_BodyFlag == 0;
    // Ref/Pc.cpp:7376-7408 expands each eligible sprite layer 0..4 for
    // m_BodyLight bit 0x8 and suppresses this pass for bits 0x10000/0x20000.
    const bool showAura = (actor->m_BodyLight & actor->m_cachedLightMask & 8) == 8
        && (actor->m_BodyLight & 0x10000) != 0x10000
        && (actor->m_BodyLight & 0x20000) != 0x20000;
    if (!showAura) actor->m_auraClock.pause(actor->m_BodySin);
    if (showAura || flashWeapon) {
        float cameraDistance = 0.0f;
        if (CGameMode* mode = g_modeMgr.GetCurrentGameMode()) {
            if (mode->m_view != nullptr) {
                cameraDistance = mode->m_view->GetTargetCameraDistance();
            }
        }
        if (cameraDistance > 0.0f) {
            if (showAura) actor->m_auraClock.begin(now, actor->m_BodySin);
            const tagRECT& actorBounds = actor->m_billboardOpaqueBounds;
            const float actorWidth = static_cast<float>((std::max<LONG>)(1, actorBounds.right - actorBounds.left));
            const float actorHeight = static_cast<float>((std::max<LONG>)(1, actorBounds.bottom - actorBounds.top));
            for (int layer = 0; layer < CPc::lightLayerCount; ++layer) {
                const bool weapon = layer == CPc::weaponLayer;
                if (weapon ? !flashWeapon : !showAura) continue;
                CTexture* texture = actor->m_lightLayerTextures[layer];
                const tagRECT& bounds = actor->m_lightLayerBounds[layer];
                if (!texture || bounds.right <= bounds.left || bounds.bottom <= bounds.top) {
                    continue;
                }

                // Ref/Pc.cpp:7376-7408 advances the pulse once per eligible layer.
                const float pulse = weapon ? 0.0f : g_sinTable[actor->m_auraClock.nextLayer(actor->m_BodySin)];
                const float expansion = weapon ? 0.0f : 400.0f / cameraDistance * (pulse * 1.5f + 5.0f);

                const float leftRatio = (static_cast<float>(bounds.left) - static_cast<float>(actorBounds.left)) / actorWidth;
                const float rightRatio = (static_cast<float>(bounds.right) - static_cast<float>(actorBounds.left)) / actorWidth;
                const float topRatio = (static_cast<float>(bounds.top) - static_cast<float>(actorBounds.top)) / actorHeight;
                const float bottomRatio = (static_cast<float>(bounds.bottom) - static_cast<float>(actorBounds.top)) / actorHeight;
                // TEST_BODY_BEGIN assumptio_interpolate
                const auto interpolate = [&](float topLeft, float topRight, float bottomLeft, float bottomRight, float x, float y) {
                    const float topValue = topLeft + (topRight - topLeft) * x;
                    const float bottomValue = bottomLeft + (bottomRight - bottomLeft) * x;
                    return topValue + (bottomValue - topValue) * y;
                };
                // TEST_BODY_END assumptio_interpolate
                const float x[4] = {
                    interpolate(entry.renderX[0], entry.renderX[1], entry.renderX[2], entry.renderX[3], leftRatio, topRatio),
                    interpolate(entry.renderX[0], entry.renderX[1], entry.renderX[2], entry.renderX[3], rightRatio, topRatio),
                    interpolate(entry.renderX[0], entry.renderX[1], entry.renderX[2], entry.renderX[3], leftRatio, bottomRatio),
                    interpolate(entry.renderX[0], entry.renderX[1], entry.renderX[2], entry.renderX[3], rightRatio, bottomRatio),
                };
                const float y[4] = {
                    interpolate(entry.renderY[0], entry.renderY[1], entry.renderY[2], entry.renderY[3], leftRatio, topRatio),
                    interpolate(entry.renderY[0], entry.renderY[1], entry.renderY[2], entry.renderY[3], rightRatio, topRatio),
                    interpolate(entry.renderY[0], entry.renderY[1], entry.renderY[2], entry.renderY[3], leftRatio, bottomRatio),
                    interpolate(entry.renderY[0], entry.renderY[1], entry.renderY[2], entry.renderY[3], rightRatio, bottomRatio),
                };
                if (RPFace* aura = g_renderer.BorrowNullRP()) {
                    aura->primType = D3DPT_TRIANGLESTRIP;
                    aura->verts = aura->m_verts;
                    aura->numVerts = 4;
                    aura->indices = nullptr;
                    aura->numIndices = 0;
                    aura->tex = texture;
                    aura->mtPreset = kSpriteTextureMode;
                    aura->cullMode = D3DCULL_NONE;
                    aura->srcAlphaMode = D3DBLEND_SRCALPHA;
                    aura->destAlphaMode = D3DBLEND_ONE;
                    aura->alphaSortKey = entry.depthKey;
                    const float widthScale = texture->m_w > 0 && texture->m_surfaceUpdateWidth > 0
                        ? static_cast<float>(texture->m_surfaceUpdateWidth) / static_cast<float>(texture->m_w)
                            / static_cast<float>((std::max)(1, actor->m_lightLayerWidth))
                        : 0.0f;
                    const float heightScale = texture->m_h > 0 && texture->m_surfaceUpdateHeight > 0
                        ? static_cast<float>(texture->m_surfaceUpdateHeight) / static_cast<float>(texture->m_h)
                            / static_cast<float>((std::max)(1, actor->m_lightLayerHeight))
                        : 0.0f;
                    const float u[4] = { bounds.left * widthScale, bounds.right * widthScale, bounds.left * widthScale, bounds.right * widthScale };
                    const float v[4] = { bounds.top * heightScale, bounds.top * heightScale, bounds.bottom * heightScale, bounds.bottom * heightScale };
                    // TEST_BODY_BEGIN assumptio_vertices
                    // Soften only Assumptio's additive light. Preserve the actor's
                    // tint, alpha coverage and depth through the whole pulse.
                    const float glowIntensity = weapon ? 1.0f : 0.90f;
                    const auto auraColor = ro::actor::ApplyLightIntensity(
                        billboardColor, glowIntensity, glowIntensity, glowIntensity);
                    const float screenHeight = entry.renderY[2] - entry.renderY[0];
                    // Separate quads can round in opposite directions both in
                    // clip space and on the rasterizer's subpixel grid. Allow
                    // four depth steps near Z=1 plus one subpixel of slope.
                    const float slope = std::fabs(screenHeight) > 0.0001f
                        ? std::fabs((entry.renderZ[2] - entry.renderZ[0]) / screenHeight) : 0.0f;
                    const float depthAllowance = (std::min)(0.0000009f, 4.0f * 0x1p-24f + slope / 256.0f);
                    for (int index = 0; index < 4; ++index) {
                        tlvertex3d& auraVert = aura->m_verts[index];
                        const float layerX = (index % 2) ? rightRatio : leftRatio;
                        const float layerY = (index < 2) ? topRatio : bottomRatio;
                        auraVert.x = x[index] + ((index % 2) ? expansion : -expansion);
                        auraVert.y = y[index] + ((index < 2) ? -expansion : expansion);
                        // Follow the actor's depth plane at the expanded Y.
                        const float depthY = std::fabs(screenHeight) > 0.0001f
                            ? (auraVert.y - entry.renderY[0]) / screenHeight : layerY;
                        auraVert.oow = interpolate(entry.renderOow[0], entry.renderOow[1], entry.renderOow[2], entry.renderOow[3], layerX, depthY);
                        const float playerDepth = (std::max)(0.0f,
                            interpolate(entry.renderZ[0], entry.renderZ[1], entry.renderZ[2], entry.renderZ[3], layerX, depthY));
                        auraVert.z = (std::max)(0.0f, playerDepth - depthAllowance);
                        auraVert.color = auraColor;
                        auraVert.specular = 0xFF000000u;
                        auraVert.tu = u[index];
                        auraVert.tv = v[index];
                    }
                    // TEST_BODY_END assumptio_vertices
                    // Keep the Ref AlphaOP blend, but interleave this actor-bound
                    // glow with depth-sorted translucent scene sprites. The late
                    // global AlphaOP pass paints it over foreground alpha geometry
                    // that does not write depth.
                    g_renderer.AddRP(aura, 1 | 4 | 0x10);
                }
            }
        }
    }

    // RF_SPRITE (RF_ALPHA | RF_DEPTHWRITE). The body is drawn into the depth
    // buffer before RF_EFFECT primitives, so the far side of an aura ring
    // fails the depth test where it passes behind the character.
    g_renderer.AddActorSprite(face, entry.baseY, localPlayer);
    // Ref/Pc.cpp sets m_BeZero after finishing its sprite layers; the next
    // effect step clears frame-transient m_BodyLight bits before replaying effects.
    actor->m_BeZero = 1;
    return true;
}

struct BillboardBasis { vector3d up, right; };

BillboardBasis CurrentBillboardBasis()
{
    vector3d renderUp = NormalizeVec3(ScaleVec3(g_renderer.m_eyeUp, -1.0f));
    vector3d renderRight = NormalizeVec3(g_renderer.m_eyeRight);
    if (std::fabs(renderUp.x) < 0.0001f && std::fabs(renderUp.y) < 0.0001f && std::fabs(renderUp.z) < 0.0001f) {
        renderUp = vector3d{ 0.0f, -1.0f, 0.0f };
    }
    if (std::fabs(renderRight.x) < 0.0001f && std::fabs(renderRight.y) < 0.0001f && std::fabs(renderRight.z) < 0.0001f) {
        renderRight = vector3d{ 1.0f, 0.0f, 0.0f };
    }

    return {renderUp, renderRight};
}

bool BuildBillboardRenderEntry(CPc* actor,
    const matrix& viewMatrix,
    float cameraLongitude,
    float zoom,
    CWorld::BillboardScreenEntry* outEntry,
    bool picking = false,
    bool boundsOnly = false,
    const BillboardBasis& basis = CurrentBillboardBasis())
{
    if (!actor || !outEntry) {
        return false;
    }

    if (!actor->ShouldDrawSprite(timeGetTime())) {
        return false;
    }
    if(actor->m_job==111) {
        // HIDDEN_NPC is an interaction hotspot for map-authored objects such
        // as castle levers. It has no sprite and must not submit a shadow.
        if(!picking)return false;
        tlvertex3d base{};
        if(!ProjectPoint(g_renderer,viewMatrix,actor->m_pos,&base))return false;
        float left=base.x-6,right=base.x+6,top=base.y-6,bottom=base.y+6;
        const float tile=(std::max)(1.0f,zoom);
        const float halfX=(std::max)(1,actor->m_xSize)*tile*0.5f;
        const float halfZ=(std::max)(1,actor->m_ySize)*tile*0.5f;
        for(int x:{-1,1})for(int z:{-1,1}) {
            vector3d corner{actor->m_pos.x+x*halfX,actor->m_pos.y,actor->m_pos.z+z*halfZ};tlvertex3d projected{};
            if(ProjectPoint(g_renderer,viewMatrix,corner,&projected)) {
                left=(std::min)(left,projected.x);right=(std::max)(right,projected.x);
                top=(std::min)(top,projected.y);bottom=(std::max)(bottom,projected.y);
            }
        }
        *outEntry={};outEntry->actor=actor;
        outEntry->left=left;outEntry->top=top;outEntry->right=right;outEntry->bottom=bottom;
        outEntry->baseX=base.x;outEntry->baseY=base.y;outEntry->baseZ=base.z;outEntry->baseOow=base.oow;
        outEntry->screenY=base.y;outEntry->depthKey=base.oow;outEntry->labelX=base.x;outEntry->labelY=base.y+kActorLabelBaseYOffset;
        return true;
    }
    if (Gr2MonsterModel(actor->m_job)) {
        RECT bounds{};tlvertex3d base{};
        if (!GetGr2MonsterBounds(actor->m_gid,&bounds) || !ProjectPoint(g_renderer,viewMatrix,actor->m_pos,&base)) return false;
        *outEntry={};outEntry->actor=actor;
        outEntry->left=bounds.left;outEntry->top=bounds.top;outEntry->right=bounds.right;outEntry->bottom=bounds.bottom;
        outEntry->baseX=base.x;outEntry->baseY=base.y;outEntry->baseZ=base.z;outEntry->baseOow=base.oow;
        outEntry->screenY=base.y;outEntry->depthKey=base.oow;
        outEntry->labelX=base.x;outEntry->labelY=base.y+kActorLabelBaseYOffset;
        return true;
    }
    if (!actor->EnsureBillboardTexture(cameraLongitude) || !actor->m_billboardTexture) {
        return false;
    }

    const float textureWidth = static_cast<float>((std::max)(1, actor->m_billboardTextureWidth));
    const float textureHeight = static_cast<float>((std::max)(1, actor->m_billboardTextureHeight));
    const float anchorX = static_cast<float>(actor->m_billboardAnchorX);
    const float anchorY = static_cast<float>((std::max)(1, actor->m_billboardAnchorY));
    if (textureWidth <= 0.0f || textureHeight <= 0.0f) {
        return false;
    }

    const int opaqueLeftPx = actor->m_billboardOpaqueBounds.left;
    const int opaqueTopPx = actor->m_billboardOpaqueBounds.top;
    const int opaqueRightPx = actor->m_billboardOpaqueBounds.right;
    const int opaqueBottomPx = actor->m_billboardOpaqueBounds.bottom;

    float leftPixels = 0.0f;
    float topPixels = 0.0f;
    float rightPixels = textureWidth;
    float bottomPixels = textureHeight;
    if (opaqueRightPx > opaqueLeftPx && opaqueBottomPx > opaqueTopPx) {
        leftPixels = static_cast<float>(opaqueLeftPx);
        topPixels = static_cast<float>(opaqueTopPx);
        rightPixels = static_cast<float>(opaqueRightPx);
        bottomPixels = static_cast<float>(opaqueBottomPx);
    }
    if (actor->m_isPc == 0) {
        bottomPixels = (std::max)(bottomPixels, anchorY + 1.0f);
    }

    // Effects 420–423 and their release phases drive the legacy actor pixel ratio.
    float bodyScale = 1.0f;
    if (actor->m_BodyLight & 0x10) {
        bodyScale *= actor->m_BodySin3 >= 45
            ? 0.5f
            : 0.5f + 0.25f * (g_sinTable[90 + 4 * actor->m_BodySin3] + 1.0f);
    }
    if (actor->m_BodyLight & 0x400) {
        bodyScale *= actor->m_BodySin4 >= 45
            ? 1.5f
            : 1.5f - 0.25f * (g_sinTable[90 + 4 * actor->m_BodySin4] + 1.0f);
    }

    const float worldHeight = zoom * kPlayerBillboardWorldHeightScale;
    const float scaleAnchorY = actor->m_isPc != 0
        ? anchorY
        : kNonPcBillboardScaleAnchorY;
    const float unitsPerPixel = worldHeight * bodyScale / (std::max)(1.0f, scaleAnchorY);
    const float leftUnits = (anchorX - leftPixels) * unitsPerPixel;
    const float rightUnits = (rightPixels - anchorX) * unitsPerPixel;
    const float topUnits = (anchorY - topPixels) * unitsPerPixel;
    const float bottomUnits = (bottomPixels - anchorY) * unitsPerPixel;

    const auto& renderUp = basis.up;
    const auto& renderRight = basis.right;
    tlvertex3d projectedBase{};
    if (!ProjectPoint(g_renderer, viewMatrix, actor->m_pos, &projectedBase)) {
        return false;
    }

    const vector3d renderVerts[4] = {
        AddVec3(AddVec3(actor->m_pos, ScaleVec3(renderUp, topUnits)), ScaleVec3(renderRight, -leftUnits)),
        AddVec3(AddVec3(actor->m_pos, ScaleVec3(renderUp, topUnits)), ScaleVec3(renderRight, rightUnits)),
        AddVec3(AddVec3(actor->m_pos, ScaleVec3(renderUp, -bottomUnits)), ScaleVec3(renderRight, -leftUnits)),
        AddVec3(AddVec3(actor->m_pos, ScaleVec3(renderUp, -bottomUnits)), ScaleVec3(renderRight, rightUnits)),
    };

    tlvertex3d projectedRenderVerts[4]{};
    float renderMinX = projectedBase.x;
    float renderMinY = projectedBase.y;
    float renderMaxX = projectedBase.x;
    float renderMaxY = projectedBase.y;
    for (int index = 0; index < 4; ++index) {
        if (!ProjectPoint(g_renderer, viewMatrix, renderVerts[index], &projectedRenderVerts[index])) {
            return false;
        }
        const tlvertex3d& projected = projectedRenderVerts[index];
        renderMinX = (std::min)(renderMinX, projected.x);
        renderMinY = (std::min)(renderMinY, projected.y);
        renderMaxX = (std::max)(renderMaxX, projected.x);
        renderMaxY = (std::max)(renderMaxY, projected.y);
    }

    outEntry->actor = actor;
    outEntry->screenY = projectedBase.y;
    outEntry->depthKey = projectedBase.oow;
    outEntry->left = renderMinX;
    outEntry->top = renderMinY;
    outEntry->right = renderMaxX;
    outEntry->bottom = renderMaxY;
    outEntry->labelX = (renderMinX + renderMaxX) * 0.5f;
    outEntry->labelY = renderMaxY;
    outEntry->baseX = projectedBase.x;
    outEntry->baseY = projectedBase.y;
    outEntry->baseOow = projectedBase.oow;
    // Hover uses exactly these projected bounds, including the
    // feet. Texture coordinates and per-corner depth are draw-only work.
    if (boundsOnly) return true;

    const float textureUScale = (actor->m_billboardTexture->m_w > 0 && actor->m_billboardTexture->m_surfaceUpdateWidth > 0)
        ? static_cast<float>(actor->m_billboardTexture->m_surfaceUpdateWidth) / static_cast<float>(actor->m_billboardTexture->m_w)
        : 1.0f;
    const float textureVScale = (actor->m_billboardTexture->m_h > 0 && actor->m_billboardTexture->m_surfaceUpdateHeight > 0)
        ? static_cast<float>(actor->m_billboardTexture->m_surfaceUpdateHeight) / static_cast<float>(actor->m_billboardTexture->m_h)
        : 1.0f;
    const float u0 = (leftPixels / textureWidth) * textureUScale;
    const float v0 = (topPixels / textureHeight) * textureVScale;
    const float u1 = (rightPixels / textureWidth) * textureUScale;
    const float v1 = (bottomPixels / textureHeight) * textureVScale;

    const UprightSpriteDepth spriteDepth(projectedBase.y, projectedBase.oow,
        g_renderer.m_yoffset, g_renderer.m_vpc, viewMatrix.m[1][1], viewMatrix.m[1][2]);
    for (int index = 0; index < 4; ++index) {
        const tlvertex3d& projected = projectedRenderVerts[index];
        outEntry->renderX[index] = projected.x;
        outEntry->renderY[index] = projected.y;
        outEntry->renderZ[index] = spriteDepth.atActorCorner(projected.y);
        outEntry->renderOow[index] = projectedBase.oow;
    }
    outEntry->renderU[0] = u0;
    outEntry->renderV[0] = v0;
    outEntry->renderU[1] = u1;
    outEntry->renderV[1] = v0;
    outEntry->renderU[2] = u0;
    outEntry->renderV[2] = v1;
    outEntry->renderU[3] = u1;
    outEntry->renderV[3] = v1;

    outEntry->baseZ = spriteDepth.at(projectedBase.y);
    return true;
}

bool CompareBillboardRenderEntry(const CWorld::BillboardScreenEntry& lhs, const CWorld::BillboardScreenEntry& rhs)
{
    if (lhs.screenY != rhs.screenY) {
        return lhs.screenY < rhs.screenY;
    }
    return lhs.depthKey > rhs.depthKey;
}

std::string ToLowerAscii(std::string value)
{
    std::transform(value.begin(), value.end(), value.begin(), [](unsigned char ch) {
        return static_cast<char>(std::tolower(ch));
    });
    return value;
}

std::string NormalizeSlashPath(std::string value)
{
    std::replace(value.begin(), value.end(), '/', '\\');
    return value;
}

std::string BaseNameOfPath(const std::string& path)
{
    const std::string normalized = NormalizeSlashPath(path);
    const size_t slash = normalized.find_last_of('\\');
    if (slash == std::string::npos) {
        return normalized;
    }
    return normalized.substr(slash + 1);
}

const std::map<std::string, std::string>& GetResNameTableAliasesWorld()
{
    static bool s_loaded = false;
    static std::map<std::string, std::string> s_aliases;
    if (s_loaded) {
        return s_aliases;
    }

    s_loaded = true;

    int size = 0;
    unsigned char* bytes = g_fileMgr.GetData("data\\resnametable.txt", &size);
    if (!bytes || size <= 0) {
        delete[] bytes;
        return s_aliases;
    }

    std::string text(reinterpret_cast<const char*>(bytes), static_cast<size_t>(size));
    delete[] bytes;

    size_t lineStart = 0;
    while (lineStart < text.size()) {
        size_t lineEnd = text.find_first_of("\r\n", lineStart);
        if (lineEnd == std::string::npos) {
            lineEnd = text.size();
        }

        std::string line = text.substr(lineStart, lineEnd - lineStart);
        lineStart = text.find_first_not_of("\r\n", lineEnd);
        if (lineStart == std::string::npos) {
            lineStart = text.size();
        }

        if (line.empty() || (line.size() >= 2 && line[0] == '/' && line[1] == '/')) {
            continue;
        }

        const size_t firstHash = line.find('#');
        const size_t secondHash = firstHash == std::string::npos ? std::string::npos : line.find('#', firstHash + 1);
        if (firstHash == std::string::npos || secondHash == std::string::npos || firstHash == 0 || secondHash <= firstHash + 1) {
            continue;
        }

        std::string key = NormalizeSlashPath(line.substr(0, firstHash));
        std::string value = NormalizeSlashPath(line.substr(firstHash + 1, secondHash - firstHash - 1));
        if (!key.empty() && !value.empty()) {
            s_aliases[ToLowerAscii(key)] = value;
        }
    }

    return s_aliases;
}

std::string ResolveAliasNameWorld(const std::string& candidate)
{
    if (candidate.empty()) {
        return std::string();
    }

    const auto& aliases = GetResNameTableAliasesWorld();
    const std::string normalized = ToLowerAscii(NormalizeSlashPath(candidate));
    const auto it = aliases.find(normalized);
    if (it != aliases.end()) {
        return it->second;
    }

    const std::string candidateBase = ToLowerAscii(BaseNameOfPath(normalized));
    // The alias table is immutable. Preserve the first basename match.
    static const auto byBase = [&] {
        std::map<std::string, std::string> index;
        for (const auto& entry : aliases)
            index.emplace(ToLowerAscii(BaseNameOfPath(entry.first)), entry.second);
        return index;
    }();
    const auto match = byBase.find(candidateBase);
    return match == byBase.end() ? std::string{} : match->second;
}

std::string ResolveExistingPathWorld(const std::string& candidate, const std::vector<std::string>& directPrefixes)
{
    if (candidate.empty()) {
        return std::string();
    }

    const std::string normalized = NormalizeSlashPath(candidate);
    if (g_fileMgr.IsDataExist(normalized.c_str())) {
        return normalized;
    }

    for (const std::string& prefix : directPrefixes) {
        const std::string prefixed = NormalizeSlashPath(prefix + normalized);
        if (g_fileMgr.IsDataExist(prefixed.c_str())) {
            return prefixed;
        }
    }

    return std::string();
}

const std::vector<std::string>& GetDataNamesByExtensionWorld(const char* ext)
{
    static std::map<std::string, std::vector<std::string>> s_byExt;
    const std::string key = ToLowerAscii(ext ? ext : "");
    auto it = s_byExt.find(key);
    if (it != s_byExt.end()) {
        return it->second;
    }

    std::vector<std::string> names;
    g_fileMgr.CollectDataNamesByExtension(key.c_str(), names);
    auto inserted = s_byExt.emplace(key, std::move(names));
    return inserted.first->second;
}

std::string ResolveDataPathWorld(const std::string& fileName, const char* ext, const std::vector<std::string>& directPrefixes)
{
    if (fileName.empty()) {
        return std::string();
    }

    const std::string normalizedName = NormalizeSlashPath(fileName);
    for (const std::string& prefix : directPrefixes) {
        const std::string candidate = NormalizeSlashPath(prefix + normalizedName);
        if (g_fileMgr.IsDataExist(candidate.c_str())) {
            return candidate;
        }

        const std::string alias = ResolveAliasNameWorld(candidate);
        if (!alias.empty()) {
            const std::string resolvedAlias = ResolveExistingPathWorld(alias, directPrefixes);
            if (!resolvedAlias.empty()) {
                return resolvedAlias;
            }
        }
    }

    const std::string directAlias = ResolveAliasNameWorld(normalizedName);
    if (!directAlias.empty()) {
        const std::string resolvedDirectAlias = ResolveExistingPathWorld(directAlias, directPrefixes);
        if (!resolvedDirectAlias.empty()) {
            return resolvedDirectAlias;
        }
    }

    const std::string wantedBase = ToLowerAscii(BaseNameOfPath(normalizedName));
    const std::string wantedStem = wantedBase.rfind('.') != std::string::npos
        ? wantedBase.substr(0, wantedBase.rfind('.'))
        : wantedBase;
    const auto& knownNames = GetDataNamesByExtensionWorld(ext);
    for (const std::string& known : knownNames) {
        if (ToLowerAscii(BaseNameOfPath(known)) == wantedBase) {
            return known;
        }
    }

    for (const std::string& known : knownNames) {
        const std::string knownLower = ToLowerAscii(known);
        if (knownLower.find(wantedStem) != std::string::npos) {
            return known;
        }
    }

    for (const std::string& prefix : directPrefixes) {
        const std::string alias = ResolveAliasNameWorld(prefix + normalizedName);
        if (!alias.empty()) {
            const std::string aliasBase = ToLowerAscii(BaseNameOfPath(alias));
            if (aliasBase == wantedBase || aliasBase.find(wantedStem) != std::string::npos) {
                const std::string resolvedAlias = ResolveExistingPathWorld(alias, directPrefixes);
                if (!resolvedAlias.empty()) {
                    return resolvedAlias;
                }
            }
        }
    }

    return std::string();
}

// Keep the read window open across model boundaries. Only request slots
// reached by the original subtree walk. Destinations stay stable until
// finish(), and decode, texture creation and upload retain first-use order.
class TextureReadWindow {
    struct Slot {
        std::string name, path;
        CTexture** target;
    };
    const bool masked;
    MapTextureQueue& queue;
    AssetReadAhead reads;
    std::deque<Slot> pending;
    size_t coldRequests = 0;

    void consume() {
        auto& next = pending.front();
        queue.enqueue(next.name, next.path, *next.target);
        pending.pop_front();
    }
public:
    TextureReadWindow(bool mask, MapTextureQueue& jobs) : masked(mask), queue(jobs) {}
    size_t coldCount() const { return coldRequests; }

    void add(const std::string& name, CTexture*& target) {
        if (pending.size() == AssetReadAhead::capacity) consume();
        std::string path;
        const auto key = (masked ? "@mk:" : "@ck:") + name;
        if (!g_texMgr.m_texTable.count(key.c_str()) && !g_texMgr.m_missingTexTable.count(key)) {
            ++coldRequests;
            path = ResolveTexturePath(name.c_str());
            if (!path.empty() && !g_resMgr.IsLoaded(path.c_str())) reads.request(path);
        }
        pending.push_back({name, std::move(path), &target});
    }
    void submit() {
        while (!pending.empty()) consume();
    }
};

template<class Index>
void BindMapTextures(const std::vector<std::string>& names, const std::vector<Index>& materialSlots,
    std::vector<CTexture*>& textures, bool masked)
{
    MapTextureQueue jobs(masked);
    TextureReadWindow window(masked, jobs);
    for (auto slot : materialSlots) window.add(names[slot], textures[slot]);
    window.submit();
    jobs.finish();
}

std::string ResolveWaterTexturePath(int waterSet, int frameIndex)
{
    char fileName[32] = {};
    std::snprintf(fileName, sizeof(fileName), "water%d%02d.jpg", waterSet, frameIndex);

    static const char* const kWaterFolderKor =
        "data\\texture\\"
        "\xBF\xF6\xC5\xCD"
        "\\";
    const std::vector<std::string> prefixes = {
        kWaterFolderKor,
        "data\\texture\\water\\",
        "texture\\water\\",
        ""
    };
    return ResolveDataPathWorld(fileName, ".jpg", prefixes);
}

u32 ResolveWaterColor(const C3dGround& ground, int waterSet)
{
    if (waterSet == 4) {
        const u8 r = static_cast<u8>((std::max)(0.0f, (std::min)(255.0f, ground.m_ambientCol.x * 255.0f)));
        const u8 g = static_cast<u8>((std::max)(0.0f, (std::min)(255.0f, ground.m_ambientCol.y * 255.0f)));
        const u8 b = static_cast<u8>((std::max)(0.0f, (std::min)(255.0f, ground.m_ambientCol.z * 255.0f)));
        // Ref/3dGround.cpp: lava (set 4) is opaque and uses ambient tint.
        return 0xFF000000u | (static_cast<u32>(r) << 16) | (static_cast<u32>(g) << 8) | static_cast<u32>(b);
    }

    return kWaterDefaultColor;
}

CTexture* UpdateGroundWater(GroundWater& ground, u32 now)
{
    if (ground.m_lastWaterAnimTick == 0) {
        ground.m_lastWaterAnimTick = now;
    }

    const u32 elapsedMs = now - ground.m_lastWaterAnimTick;
    ground.m_lastWaterAnimTick = now;

    const unsigned long long scaledElapsed = static_cast<unsigned long long>(elapsedMs) * kWaterAnimationTicksPerSecond;
    ground.m_waterAnimAccumulator += static_cast<u32>(scaledElapsed);
    const u32 waterSteps = ground.m_waterAnimAccumulator / 1000u;
    ground.m_waterAnimAccumulator %= 1000u;

    const int texAnimCycle = (std::max)(1, ground.m_texAnimCycle);
    const int totalFrames = 32 * texAnimCycle;
    if (waterSteps > 0) {
        ground.m_waterCnt = (ground.m_waterCnt + static_cast<int>(waterSteps % static_cast<u32>(totalFrames))) % totalFrames;

        long long waterOffset = static_cast<long long>(ground.m_waterOffset)
            + static_cast<long long>(ground.m_waveSpeed) * static_cast<long long>(waterSteps);
        waterOffset %= 360;
        if (waterOffset > 180) {
            waterOffset -= 360;
        }
        if (waterOffset < -180) {
            waterOffset += 360;
        }
        ground.m_waterOffset = static_cast<int>(waterOffset);
    }

    const int frameIndex = (ground.m_waterCnt / texAnimCycle) % 32;
    std::string texturePath = ResolveWaterTexturePath(ground.m_waterSet, frameIndex);
    CTexture* texture = texturePath.empty() ? nullptr : g_texMgr.GetTexture(texturePath.c_str(), false);
    if ((!texture || texture == &CTexMgr::s_dummy_texture) && ground.m_waterSet >= 0) {
        texturePath = ResolveWaterTexturePath(ground.m_waterSet % 6, frameIndex);
        texture = texturePath.empty() ? nullptr : g_texMgr.GetTexture(texturePath.c_str(), false);
    }
    ground.m_waterTex = (texture == &CTexMgr::s_dummy_texture) ? nullptr : texture;
    return ground.m_waterTex;
}

bool BuildWaterQuadHeights(const GroundWater& ground,
    int tileX,
    int tileY,
    float* outH0,
    float* outH1,
    float* outH2,
    float* outH3)
{
    if (!outH0 || !outH1 || !outH2 || !outH3) {
        return false;
    }

    if (ground.m_waveHeight == 0.0f) {
        *outH0 = ground.m_waterLevel;
        *outH1 = ground.m_waterLevel;
        *outH2 = ground.m_waterLevel;
        *outH3 = ground.m_waterLevel;
        return true;
    }

    const int diagonal = tileX + tileY;
    const int waterOffset = ground.m_waterOffset;
    const int pitch = ground.m_wavePitch;
    *outH1 = GetSin(waterOffset + pitch * diagonal) * ground.m_waveHeight + ground.m_waterLevel;
    *outH0 = GetSin(waterOffset + pitch * (tileX + tileY - 1)) * ground.m_waveHeight + ground.m_waterLevel;
    *outH3 = GetSin(waterOffset + pitch * (tileX + tileY + 1)) * ground.m_waveHeight + ground.m_waterLevel;
    *outH2 = *outH1;
    return true;
}

void SubmitWaterQuad(C3dGround& ground,
    const matrix& viewMatrix,
    int tileX,
    int tileY,
    const CGroundCell& cell)
{
    const auto& water = ground.WaterAt(tileX, tileY);
    if (!water.m_waterTex) {
        return;
    }

    float h0 = water.m_waterLevel;
    float h1 = water.m_waterLevel;
    float h2 = water.m_waterLevel;
    float h3 = water.m_waterLevel;
    if (!BuildWaterQuadHeights(water, tileX, tileY, &h0, &h1, &h2, &h3)) {
        return;
    }

    if (!(cell.h[0] > h1 || cell.h[1] > h1 || cell.h[2] > h1 || cell.h[3] > h1)) {
        return;
    }

    const float x0 = GroundCoordX(tileX, ground.m_width, ground.m_zoom);
    const float x1 = GroundCoordX(tileX + 1, ground.m_width, ground.m_zoom);
    const float z0 = GroundCoordZ(tileY, ground.m_height, ground.m_zoom);
    const float z1 = GroundCoordZ(tileY + 1, ground.m_height, ground.m_zoom);
    const vector3d waterVerts[4] = {
        vector3d{ x0, h0, z0 },
        vector3d{ x1, h1, z0 },
        vector3d{ x0, h2, z1 },
        vector3d{ x1, h3, z1 },
    };

    // Cull the liquid surface itself, not the terrain underneath it. Deep
    // water/magma beds can be offscreen while their surface is still visible.
    const float minHeight=(std::min)((std::min)(h0,h1),(std::min)(h2,h3));
    const float maxHeight=(std::max)((std::max)(h0,h1),(std::max)(h2,h3));
    const float halfX=(x1-x0)*0.5f,halfZ=(z1-z0)*0.5f,halfY=(maxHeight-minHeight)*0.5f;
    const vector3d center{(x0+x1)*0.5f,(minHeight+maxHeight)*0.5f,(z0+z1)*0.5f};
    if(!IsWorldSphereVisible(center,std::sqrt(halfX*halfX+halfZ*halfZ+halfY*halfY),viewMatrix))return;

    RPFace* face = g_renderer.BorrowNullRP();
    if (!face) {
        return;
    }

    face->primType = D3DPT_TRIANGLESTRIP;
    face->verts = face->m_verts;
    face->numVerts = 4;
    face->indices = nullptr;
    face->numIndices = 0;
    face->tex = water.m_waterTex;
    face->mtPreset = 0;
    face->cullMode = D3DCULL_NONE;
    face->srcAlphaMode = D3DBLEND_SRCALPHA;
    face->destAlphaMode = D3DBLEND_INVSRCALPHA;
    face->alphaSortKey = 0.0f;

    const u32 color = ResolveWaterColor(ground, water.m_waterSet);
    for (int i = 0; i < 4; ++i) {
        if (!ProjectPoint(g_renderer, viewMatrix, waterVerts[i], &face->m_verts[i])) {
            return;
        }
        face->m_verts[i].color = color;
        face->m_verts[i].specular = 0xFF000000u;
    }

    const float baseU = static_cast<float>(tileX & 3);
    const float baseV = static_cast<float>(tileY & 3);
    face->m_verts[0].tu = baseU * kWaterTexUvScale;
    face->m_verts[0].tv = baseV * kWaterTexUvScale;
    face->m_verts[1].tu = (baseU + 1.0f) * kWaterTexUvScale;
    face->m_verts[1].tv = baseV * kWaterTexUvScale;
    face->m_verts[2].tu = baseU * kWaterTexUvScale;
    face->m_verts[2].tv = (baseV + 1.0f) * kWaterTexUvScale;
    face->m_verts[3].tu = (baseU + 1.0f) * kWaterTexUvScale;
    face->m_verts[3].tv = (baseV + 1.0f) * kWaterTexUvScale;

    face->alphaSortKey = face->m_verts[0].oow;
    ++g_renderer.m_waterFaces;
    g_renderer.AddRP(face, 1);
}

u32 DebugGroundColor(int textureId)
{
    static const u32 kColors[] = {
        0xFFFF4040u,
        0xFF40FF40u,
        0xFF4080FFu,
        0xFFFFFF40u,
        0xFFFF8040u,
        0xFF40FFFFu,
        0xFFFF40FFu,
        0xFFFFC040u,
        0xFF80FF40u,
        0xFF40C0FFu,
    };

    if (textureId < 0) {
        return 0xFFFF00FFu;
    }
    return kColors[static_cast<size_t>(textureId) % (sizeof(kColors) / sizeof(kColors[0]))];
}

float GroundCoordX(int x, int width, float zoom)
{
    return (static_cast<float>(x) - static_cast<float>(width) * 0.5f) * zoom;
}

float GroundCoordZ(int y, int height, float zoom)
{
    return (static_cast<float>(y) - static_cast<float>(height) * 0.5f) * zoom;
}

vector3d AttrCoord(int x, int y, int width, int height, float zoom, float cellHeight)
{
    return vector3d{
        GroundCoordX(x, width, zoom),
        cellHeight,
        GroundCoordZ(y, height, zoom)
    };
}

int GroundTileFromWorldX(float worldX, int width, float zoom)
{
    if (zoom <= 0.0f) {
        return 0;
    }
    return static_cast<int>(std::floor(worldX / zoom + static_cast<float>(width) * 0.5f));
}

int GroundTileFromWorldZ(float worldZ, int height, float zoom)
{
    if (zoom <= 0.0f) {
        return 0;
    }
    return static_cast<int>(std::floor(worldZ / zoom + static_cast<float>(height) * 0.5f));
}

bool DoesWorldPositionCoverAttrCell(const C3dAttr& attr, const vector3d& pos, float radius, int attrX, int attrY)
{
    if (attrX < 0 || attrY < 0 || attrX >= attr.m_width || attrY >= attr.m_height) {
        return false;
    }

    const float zoom = static_cast<float>(attr.m_zoom);
    if (zoom <= 0.0f) {
        return false;
    }

    const int centerTileX = GroundTileFromWorldX(pos.x, attr.m_width, zoom);
    const int centerTileY = GroundTileFromWorldZ(pos.z, attr.m_height, zoom);
    const int tileRadius = (std::max)(0, static_cast<int>(std::ceil((std::max)(0.0f, radius) / zoom)));
    return std::abs(attrX - centerTileX) <= tileRadius && std::abs(attrY - centerTileY) <= tileRadius;
}

int ClampInt(int value, int minValue, int maxValue)
{
    return (std::max)(minValue, (std::min)(maxValue, value));
}

vector2d ComputeGroundUvScale(const CTexture* texture)
{
    if (!texture) {
        return vector2d{ 1.0f, 1.0f };
    }

    unsigned int contentWidth = texture->m_surfaceUpdateWidth > 0 ? texture->m_surfaceUpdateWidth : texture->m_w;
    unsigned int contentHeight = texture->m_surfaceUpdateHeight > 0 ? texture->m_surfaceUpdateHeight : texture->m_h;
    if (contentWidth == 0 || contentHeight == 0) {
        return vector2d{ 1.0f, 1.0f };
    }

    const unsigned int surfaceWidth = texture->m_w;
    const unsigned int surfaceHeight = texture->m_h;
    if (surfaceWidth == 0 || surfaceHeight == 0) {
        return vector2d{ 1.0f, 1.0f };
    }

    return vector2d{
        static_cast<float>(contentWidth) / static_cast<float>(surfaceWidth),
        static_cast<float>(contentHeight) / static_cast<float>(surfaceHeight)
    };
}

void ResetNodeState(SceneGraphNode& node)
{
    node.m_parent = nullptr;
    for (SceneGraphNode*& child : node.m_child) {
        child = nullptr;
    }
    node.m_aabb.min = vector3d{ 0.0f, 0.0f, 0.0f };
    node.m_aabb.max = vector3d{ 0.0f, 0.0f, 0.0f };
    node.m_center = vector3d{ 0.0f, 0.0f, 0.0f };
    node.m_halfSize = vector3d{ 0.0f, 0.0f, 0.0f };
    node.m_needUpdate = 1;
    node.m_actorList.clear();
    node.m_ground = nullptr;
    SetRect(&node.m_groundArea, 0, 0, 0, 0);
    node.m_attr = nullptr;
    SetRect(&node.m_attrArea, 0, 0, 0, 0);
}

RECT ComputeGroundArea(const SceneGraphNode& node, const C3dGround& ground)
{
    RECT area{};
    const int left = GroundTileFromWorldX(node.m_aabb.min.x, ground.m_width, ground.m_zoom);
    const int right = GroundTileFromWorldX(node.m_aabb.max.x, ground.m_width, ground.m_zoom);
    const int top = GroundTileFromWorldZ(node.m_aabb.min.z, ground.m_height, ground.m_zoom);
    const int bottom = GroundTileFromWorldZ(node.m_aabb.max.z, ground.m_height, ground.m_zoom);
    const int areaLeft = ClampInt(left, 0, ground.m_width);
    const int areaTop = ClampInt(top, 0, ground.m_height);
    area.left = areaLeft;
    area.right = ClampInt((std::max)(areaLeft + 1, right + 1), 0, ground.m_width);
    area.top = areaTop;
    area.bottom = ClampInt((std::max)(areaTop + 1, bottom + 1), 0, ground.m_height);
    return area;
}

RECT ComputeAttrArea(const SceneGraphNode& node, const C3dAttr& attr)
{
    RECT area{};
    const float zoom = static_cast<float>(attr.m_zoom);
    const int left = GroundTileFromWorldX(node.m_aabb.min.x, attr.m_width, zoom);
    const int right = GroundTileFromWorldX(node.m_aabb.max.x, attr.m_width, zoom);
    const int top = GroundTileFromWorldZ(node.m_aabb.min.z, attr.m_height, zoom);
    const int bottom = GroundTileFromWorldZ(node.m_aabb.max.z, attr.m_height, zoom);
    const int areaLeft = ClampInt(left, 0, attr.m_width);
    const int areaTop = ClampInt(top, 0, attr.m_height);
    area.left = areaLeft;
    area.right = ClampInt((std::max)(areaLeft + 1, right + 1), 0, attr.m_width);
    area.top = areaTop;
    area.bottom = ClampInt((std::max)(areaTop + 1, bottom + 1), 0, attr.m_height);
    return area;
}

bool ContainsPointXZ(const SceneGraphNode& node, float x, float z)
{
    return x >= node.m_aabb.min.x && x <= node.m_aabb.max.x && z >= node.m_aabb.min.z && z <= node.m_aabb.max.z;
}

void ComputeHeightRangeFromAttr(const C3dAttr& attr, float* outMinY, float* outMaxY)
{
    if (!outMinY || !outMaxY || attr.m_cells.empty()) {
        return;
    }

    bool firstHeight = true;
    for (const CAttrCell& cell : attr.m_cells) {
        const float heights[4] = { cell.h1, cell.h2, cell.h3, cell.h4 };
        for (float height : heights) {
            if (firstHeight) {
                *outMinY = *outMaxY = height;
                firstHeight = false;
            } else {
                *outMinY = (std::min)(*outMinY, height);
                *outMaxY = (std::max)(*outMaxY, height);
            }
        }
    }
}

bool ReadAttrI32(const unsigned char* buffer, size_t size, size_t* offset, int* outValue)
{
    if (!offset || !outValue || *offset + sizeof(int) > size) {
        return false;
    }
    std::memcpy(outValue, buffer + *offset, sizeof(int));
    *offset += sizeof(int);
    return true;
}

bool ReadAttrF32(const unsigned char* buffer, size_t size, size_t* offset, float* outValue)
{
    if (!offset || !outValue || *offset + sizeof(float) > size) {
        return false;
    }
    std::memcpy(outValue, buffer + *offset, sizeof(float));
    *offset += sizeof(float);
    return true;
}

vector3d SubtractVec3(const vector3d& a, const vector3d& b)
{
    return vector3d{ a.x - b.x, a.y - b.y, a.z - b.z };
}

float DotVec3(const vector3d& a, const vector3d& b)
{
    return a.x * b.x + a.y * b.y + a.z * b.z;
}

float ClampUnitFloat(float value)
{
    return (std::max)(0.0f, (std::min)(1.0f, value));
}

vector3d CrossVec3(const vector3d& a, const vector3d& b)
{
    return vector3d{
        a.y * b.z - a.z * b.y,
        a.z * b.x - a.x * b.z,
        a.x * b.y - a.y * b.x
    };
}

vector3d NormalizeVec3(const vector3d& value)
{
    const float lengthSq = DotVec3(value, value);
    if (lengthSq <= 1.0e-12f) {
        return vector3d{ 0.0f, 1.0f, 0.0f };
    }

    const float invLength = 1.0f / std::sqrt(lengthSq);
    return vector3d{ value.x * invLength, value.y * invLength, value.z * invLength };
}

vector3d ScaleVec3(const vector3d& value, float scale)
{
    return vector3d{ value.x * scale, value.y * scale, value.z * scale };
}

vector3d AddVec3(const vector3d& a, const vector3d& b)
{
    return vector3d{ a.x + b.x, a.y + b.y, a.z + b.z };
}

vector3d TransformPoint(const matrix& m, const vector3d& point)
{
    return vector3d{
        point.x * m.m[0][0] + point.y * m.m[1][0] + point.z * m.m[2][0] + m.m[3][0],
        point.x * m.m[0][1] + point.y * m.m[1][1] + point.z * m.m[2][1] + m.m[3][1],
        point.x * m.m[0][2] + point.y * m.m[1][2] + point.z * m.m[2][2] + m.m[3][2]
    };
}

bool ProjectPoint(const CRenderer& renderer, const matrix& viewMatrix, const vector3d& point, tlvertex3d* outVertex)
{
    if (!outVertex) {
        return false;
    }

    if (!std::isfinite(point.x) || !std::isfinite(point.y) || !std::isfinite(point.z)) {
        return false;
    }

    const float clipZ = point.x * viewMatrix.m[0][2]
        + point.y * viewMatrix.m[1][2]
        + point.z * viewMatrix.m[2][2]
        + viewMatrix.m[3][2];
    if (!std::isfinite(clipZ) || clipZ <= kGroundSubmitNearPlane) {
        return false;
    }

    const float oow = 1.0f / clipZ;
    const float projectedX = point.x * viewMatrix.m[0][0]
        + point.y * viewMatrix.m[1][0]
        + point.z * viewMatrix.m[2][0]
        + viewMatrix.m[3][0];
    const float projectedY = point.x * viewMatrix.m[0][1]
        + point.y * viewMatrix.m[1][1]
        + point.z * viewMatrix.m[2][1]
        + viewMatrix.m[3][1];

    if (!std::isfinite(oow) || !std::isfinite(projectedX) || !std::isfinite(projectedY)) {
        return false;
    }

    outVertex->x = renderer.m_xoffset + projectedX * renderer.m_hpc * oow;
    outVertex->y = renderer.m_yoffset + projectedY * renderer.m_vpc * oow;
    const float depth = (1500.0f / (1500.0f - kNearPlane)) * ((1.0f / oow) - kNearPlane) * oow;
    if (!std::isfinite(outVertex->x) || !std::isfinite(outVertex->y) || !std::isfinite(depth)) {
        return false;
    }
    outVertex->z = (std::min)(1.0f, (std::max)(0.0f, depth));
    outVertex->oow = oow;
    outVertex->specular = 0xFF000000u;
    return true;
}

bool IsUsableSkyTexture(CTexture* texture)
{
    return texture && texture != &CTexMgr::s_dummy_texture && texture->m_pddsSurface;
}

vector3d RotateSkyPointY(const vector3d& point, float degrees)
{
    const float radians = degrees * 3.14159265f / 180.0f;
    const float sine = std::sin(radians);
    const float cosine = std::cos(radians);
    return vector3d{
        point.x * cosine - point.z * sine,
        point.y,
        point.z * cosine + point.x * sine
    };
}

bool SubmitSkyQuadFace(const matrix& viewMatrix,
    const vector3d& cameraPos,
    const vector3d* localVertices,
    const int (&indices)[4],
    float loopRotationDegrees,
    CTexture* texture)
{
    if (!IsUsableSkyTexture(texture)) {
        return false;
    }

    RPFace* face = g_renderer.BorrowNullRP();
    if (!face) {
        return false;
    }

    static const float kSkyUv[4][2] = {
        { 0.0f, 1.0f },
        { 1.0f, 1.0f },
        { 1.0f, 0.0f },
        { 0.0f, 0.0f },
    };

    for (int index = 0; index < 4; ++index) {
        const vector3d rotated = RotateSkyPointY(localVertices[indices[index]], loopRotationDegrees);
        const vector3d worldPoint = AddVec3(cameraPos, rotated);
        tlvertex3d projected{};
        if (!ProjectPoint(g_renderer, viewMatrix, worldPoint, &projected)) {
            return false;
        }

        projected.color = 0xFFFFFFFFu;
        projected.tu = kSkyUv[index][0];
        projected.tv = kSkyUv[index][1];
        face->m_verts[index] = projected;
    }

    face->primType = D3DPT_TRIANGLEFAN;
    face->verts = face->m_verts;
    face->numVerts = 4;
    face->indices = nullptr;
    face->numIndices = 0;
    face->tex = texture;
    face->mtPreset = 0;
    face->cullMode = D3DCULL_NONE;
    face->srcAlphaMode = D3DBLEND_SRCALPHA;
    face->destAlphaMode = D3DBLEND_INVSRCALPHA;
    face->alphaSortKey = 0.0f;
    g_renderer.AddRP(face, 1);
    return true;
}

bool RenderSkyFallbackFaces(const matrix& viewMatrix, const vector3d& cameraPos, float cameraLongitude, float cameraLatitude)
{
    static const char* const kSkyTextureNames[] = {
        "effect\\skybox_front.bmp",
        "effect\\skybox_back.bmp",
        "effect\\skybox_left.bmp",
        "effect\\skybox_right.bmp",
        "effect\\skybox_top.bmp",
    };

    static const vector3d kSkyVertices[8] = {
        { -1250.0f, -450.0f, 1250.0f },
        { 1250.0f, -450.0f, 1250.0f },
        { -1250.0f, 650.0f, 1250.0f },
        { 1250.0f, 650.0f, 1250.0f },
        { -1250.0f, -450.0f, -1250.0f },
        { 1250.0f, -450.0f, -1250.0f },
        { -1250.0f, 650.0f, -1250.0f },
        { 1250.0f, 650.0f, -1250.0f },
    };
    static const int kBackIndices[4] = { 0, 1, 2, 3 };
    static const int kFrontIndices[4] = { 4, 5, 6, 7 };
    static const int kRightIndices[4] = { 1, 3, 5, 7 };
    static const int kLeftIndices[4] = { 0, 2, 4, 6 };
    static const int kTopIndices[4] = { 0, 1, 4, 5 };

    // Ref/Skybox.cpp advances 0.1 degrees before submitting the first face.
    static ro::visual::FrameClock skyClock;
    static unsigned tenths = 1;
    tenths = (tenths + skyClock.advance(timeGetTime())) % 3600;
    const float s_loopRotationDegrees = tenths * 0.1f;

    // Advance rotation even while the optional sky is absent. Only cache
    // misses already recorded by the texture manager, never a culled face.
    if (g_texMgr.skyFacesMissing) return false;
    // A stock archive can omit the entire optional sky. Probe without
    // issuing five failing texture loads. Preserve partial and loose overrides.
    if (std::none_of(std::begin(kSkyTextureNames),std::end(kSkyTextureNames),[](const char* name) {
            const auto key = std::string("@ck:") + name;
            return g_texMgr.m_texTable.count(key.c_str()) ||
                (!g_texMgr.m_missingTexTable.count(key) && !ResolveTexturePath(name).empty());
        })) {
        g_texMgr.skyFacesMissing = true;
        return false;
    }
    CTexture* textures[std::size(kSkyTextureNames)] = {};
    for (size_t index = 0; index < std::size(kSkyTextureNames); ++index) {
        textures[index] = g_texMgr.GetTexture(kSkyTextureNames[index], false);
    }

    if (std::none_of(std::begin(textures), std::end(textures), IsUsableSkyTexture)) {
        g_texMgr.skyFacesMissing = std::all_of(std::begin(kSkyTextureNames), std::end(kSkyTextureNames),
            [](const char* name) { return g_texMgr.m_missingTexTable.count(std::string("@ck:") + name) != 0; });
    }

    float relativeLongitude = cameraLongitude - s_loopRotationDegrees;
    while (relativeLongitude < 0.0f) {
        relativeLongitude += 360.0f;
    }
    while (relativeLongitude >= 360.0f) {
        relativeLongitude -= 360.0f;
    }

    int submittedFaces = 0;
    if (relativeLongitude < 90.0f || relativeLongitude > 270.0f) {
        submittedFaces += SubmitSkyQuadFace(viewMatrix, cameraPos, kSkyVertices, kBackIndices, s_loopRotationDegrees, textures[1]) ? 1 : 0;
    }
    if (relativeLongitude >= 90.0f && relativeLongitude < 270.0f) {
        submittedFaces += SubmitSkyQuadFace(viewMatrix, cameraPos, kSkyVertices, kFrontIndices, s_loopRotationDegrees, textures[0]) ? 1 : 0;
    }
    if (relativeLongitude < 180.0f) {
        submittedFaces += SubmitSkyQuadFace(viewMatrix, cameraPos, kSkyVertices, kRightIndices, s_loopRotationDegrees, textures[3]) ? 1 : 0;
    } else {
        submittedFaces += SubmitSkyQuadFace(viewMatrix, cameraPos, kSkyVertices, kLeftIndices, s_loopRotationDegrees, textures[2]) ? 1 : 0;
    }
    if (cameraLatitude > -11.0f) {
        submittedFaces += SubmitSkyQuadFace(viewMatrix, cameraPos, kSkyVertices, kTopIndices, s_loopRotationDegrees, textures[4]) ? 1 : 0;
    }

    static bool loggedFallbackActive = false;
    static bool loggedFallbackMissing = false;
    if (submittedFaces > 0) {
        if (!loggedFallbackActive) {
            loggedFallbackActive = true;
            DbgLog("[World] skybox fallback active faces=%d\n", submittedFaces);
        }
        return true;
    }

    if (!loggedFallbackMissing) {
        loggedFallbackMissing = true;
        DbgError("[World] skybox fallback textures unresolved\n");
    }
    return false;
}

u32 ModulateColor(u32 color, const vector3d& light)
{
    const unsigned int r = (color >> 16) & 0xFFu;
    const unsigned int g = (color >> 8) & 0xFFu;
    const unsigned int b = color & 0xFFu;

    const unsigned int outR = static_cast<unsigned int>((std::min)(255.0f, r * light.x));
    const unsigned int outG = static_cast<unsigned int>((std::min)(255.0f, g * light.y));
    const unsigned int outB = static_cast<unsigned int>((std::min)(255.0f, b * light.z));
    return 0xFF000000u | (outR << 16) | (outG << 8) | outB;
}

u32 ResolveSurfaceColor(const CGroundSurface& surface)
{
    const u32 color = surface.color & 0x00FFFFFFu;
    if (color == 0) {
        return 0xFFC8C8C8u;
    }
    return 0xFF000000u | color;
}

void Unpack5BitChannel(const ColorChannel& channel, std::array<u8, 64>* outValues)
{
    if (!outValues) {
        return;
    }

    for (int i = 0; i < 64; ++i) {
        const int bitOffset = i * 5;
        const int byteOffset = bitOffset / 8;
        const int bitShift = bitOffset % 8;

        u8 unpacked = 0;
        if (bitShift >= 4) {
            unpacked = static_cast<u8>(
                ((channel.m_buffer[byteOffset] & static_cast<u8>(0xF8u >> bitShift)) << bitShift)
                | ((channel.m_buffer[byteOffset + 1] & static_cast<u8>(0xF8u << (8 - bitShift))) >> (8 - bitShift)));
        } else {
            unpacked = static_cast<u8>((channel.m_buffer[byteOffset] & static_cast<u8>(0xF8u >> bitShift)) << bitShift);
        }

        (*outValues)[static_cast<size_t>(i)] = unpacked;
    }
}

bool BuildLmInfo(const CGndRes& gnd, int index, CLMInfo* outInfo)
{
    if (!outInfo || index < 0 || index >= gnd.m_numLightmap) {
        return false;
    }

    std::memset(outInfo, 0, sizeof(*outInfo));
    if (!gnd.m_lminfoRaw.empty()) {
        const size_t offset = static_cast<size_t>(index) * sizeof(CLMInfo);
        if (offset + sizeof(CLMInfo) > gnd.m_lminfoRaw.size()) {
            return false;
        }
        std::memcpy(outInfo, gnd.m_lminfoRaw.data() + offset, sizeof(CLMInfo));
        return true;
    }

    if (index >= static_cast<int>(gnd.m_lmindex.size())) {
        return false;
    }

    const LMIndex& lmIndex = gnd.m_lmindex[static_cast<size_t>(index)];
    const int channelIds[4] = { lmIndex.a, lmIndex.r, lmIndex.g, lmIndex.b };
    for (int channelId : channelIds) {
        if (channelId < 0 || channelId >= static_cast<int>(gnd.m_colorchannel.size())) {
            return false;
        }
    }

    std::array<u8, 64> channels[4];
    Unpack5BitChannel(gnd.m_colorchannel[static_cast<size_t>(lmIndex.a)], &channels[0]);
    Unpack5BitChannel(gnd.m_colorchannel[static_cast<size_t>(lmIndex.r)], &channels[1]);
    Unpack5BitChannel(gnd.m_colorchannel[static_cast<size_t>(lmIndex.g)], &channels[2]);
    Unpack5BitChannel(gnd.m_colorchannel[static_cast<size_t>(lmIndex.b)], &channels[3]);

    u8* intensity = &outInfo->idata[0][0];
    u8* surface = &outInfo->sdata[0][0][0];
    for (int i = 0; i < 64; ++i) {
        const int dst = (i / 8) + 8 * (i % 8);
        intensity[dst] = channels[0][static_cast<size_t>(i)];
        surface[dst * 3 + 0] = channels[1][static_cast<size_t>(i)];
        surface[dst * 3 + 1] = channels[2][static_cast<size_t>(i)];
        surface[dst * 3 + 2] = channels[3][static_cast<size_t>(i)];
    }
    return true;
}

u32 PackColor(u8 a, u8 r, u8 g, u8 b)
{
    return (static_cast<u32>(a) << 24)
        | (static_cast<u32>(r) << 16)
        | (static_cast<u32>(g) << 8)
        | static_cast<u32>(b);
}

vector3d UnpackSurfaceColor(u32 color)
{
    if (color == 0u) {
        return vector3d{ 1.0f, 1.0f, 1.0f };
    }

    return vector3d{
        static_cast<float>((color >> 16) & 0xFFu) / 255.0f,
        static_cast<float>((color >> 8) & 0xFFu) / 255.0f,
        static_cast<float>(color & 0xFFu) / 255.0f
    };
}

u32 MakeGroundVertexColor(u32 surfaceColor)
{
    const vector3d baseColor = UnpackSurfaceColor(surfaceColor);
    return PackColor(
        255,
        static_cast<u8>(ClampUnitFloat(baseColor.x) * 255.0f + 0.5f),
        static_cast<u8>(ClampUnitFloat(baseColor.y) * 255.0f + 0.5f),
        static_cast<u8>(ClampUnitFloat(baseColor.z) * 255.0f + 0.5f));
}

vector3d ComputeGroundEnvDiff(const vector3d& ambientCol, const vector3d& diffuseCol)
{
    return ro::lighting::Environment(ambientCol,diffuseCol);
}

u32 MakeGroundVertexColor(u32 surfaceColor, const vector3d& envDiff)
{
    const vector3d baseColor = UnpackSurfaceColor(surfaceColor);
    return PackColor(
        255,
        static_cast<u8>(ClampUnitFloat(baseColor.x * envDiff.x) * 255.0f + 0.5f),
        static_cast<u8>(ClampUnitFloat(baseColor.y * envDiff.y) * 255.0f + 0.5f),
        static_cast<u8>(ClampUnitFloat(baseColor.z * envDiff.z) * 255.0f + 0.5f));
}

u32 ShadeGroundCornerColor(u32 surfaceColor, const vector3d& envDiff)
{
    return PackColor(
        255,
        static_cast<u8>(ClampUnitFloat(((surfaceColor >> 16) & 0xFFu) / 255.0f * envDiff.x) * 255.0f + 0.5f),
        static_cast<u8>(ClampUnitFloat(((surfaceColor >> 8) & 0xFFu) / 255.0f * envDiff.y) * 255.0f + 0.5f),
        static_cast<u8>(ClampUnitFloat((surfaceColor & 0xFFu) / 255.0f * envDiff.z) * 255.0f + 0.5f));
}

u32 TopSurfaceColorAt(const C3dGround& ground, int x, int y)
{
    const CGroundCell* cell = ground.GetCell(x, y);
    if (!cell) {
        return 0;
    }
    const CGroundSurface* surface = ground.GetSurface(cell->topSurfaceId);
    if (!surface) {
        return 0;
    }
    return surface->color;
}

u32 SampleLmIntensity(const CLMInfo& lminfo, int y, int x)
{
    return PackColor(
        lminfo.idata[y][x],
        lminfo.sdata[y][x][0],
        lminfo.sdata[y][x][1],
        lminfo.sdata[y][x][2]);
}

CTexture* GetDebugGroundTestTexture()
{
    static CTexture* s_debugTexture = nullptr;
    if (s_debugTexture) {
        return s_debugTexture;
    }

    constexpr int kSize = 64;
    std::vector<unsigned int> pixels(static_cast<size_t>(kSize) * static_cast<size_t>(kSize));
    for (int y = 0; y < kSize; ++y) {
        for (int x = 0; x < kSize; ++x) {
            const bool major = ((x / 16) + (y / 16)) % 2 == 0;
            const bool minor = ((x / 4) + (y / 4)) % 2 == 0;
            unsigned long color = major ? 0xFFFFF0F0u : 0xFF101010u;
            if (minor) {
                color = major ? 0xFF20C020u : 0xFFC02020u;
            }
            pixels[static_cast<size_t>(y) * static_cast<size_t>(kSize) + static_cast<size_t>(x)] = color;
        }
    }

    s_debugTexture = g_texMgr.CreateTexture(kSize, kSize, pixels.data(), PF_A8R8G8B8, false);
    if (s_debugTexture) {
        std::strncpy(s_debugTexture->m_texName, "__debug_ground_checker__", sizeof(s_debugTexture->m_texName) - 1);
        s_debugTexture->m_texName[sizeof(s_debugTexture->m_texName) - 1] = '\0';
    }
    return s_debugTexture;
}
}

CLightmapMgr::CLightmapMgr()
    : m_numLightmaps(0), m_numLmSurfaces(0)
{
}

CLightmapMgr::~CLightmapMgr()
{
    Reset();
}

void CLightmapMgr::Reset()
{
    for (CTexture* surface : m_lmSurfaces) {
        delete surface;
    }
    m_lmSurfaces.clear();
    m_lightmaps.clear();
    m_numLightmaps = 0;
    m_numLmSurfaces = 0;
}

namespace {
// Key on every input consumed by BuildLmInfo. A reload under the same
// filename cannot reuse stale terrain lighting. No renderer handles are
// retained: metadata is copied before its surface pointers are assigned.
struct GroundLighting {
    u8 minor;
    std::vector<unsigned char> raw;
    std::vector<LMIndex> indices;
    std::vector<ColorChannel> channels;
    std::vector<CLightmapMgr::CLightmap> metadata;
    std::vector<ro::maptex::PackedAtlas> atlases;
    size_t bytes;

    template<class T>
    static bool equal(const std::vector<T>& lhs, const std::vector<T>& rhs) {
        return lhs.size() == rhs.size() && (lhs.empty() ||
            std::memcmp(lhs.data(), rhs.data(), lhs.size() * sizeof(T)) == 0);
    }
    bool matches(const CGndRes& gnd) const {
        return minor == gnd.m_verMinor && metadata.size() == size_t(gnd.m_numLightmap)
            && equal(raw, gnd.m_lminfoRaw) && equal(indices, gnd.m_lmindex)
            && equal(channels, gnd.m_colorchannel);
    }
};
}

bool CLightmapMgr::Create(const CGndRes& gnd)
{
    Reset();
    if (gnd.m_numLightmap <= 0) {
        return true;
    }

    m_lightmaps.resize(static_cast<size_t>(gnd.m_numLightmap));
    m_numLightmaps = gnd.m_numLightmap;
    const int atlasCount = (gnd.m_numLightmap + kLightmapsPerAtlas - 1) / kLightmapsPerAtlas;
    m_lmSurfaces.reserve(static_cast<size_t>(atlasCount));

    // The 256px atlases are always enlarged to 512px by CTexture::Create.
    static_assert(kLightmapAtlasEdge == 256 && kGroundLightmapUpscaleFactor == 2);
    static const size_t budget = size_t(std::clamp(
        LoadSettingsIniInt("Graphics", "LightmapCacheMiB", 128), 0, 512)) << 20;
    static size_t used = 0;
    static std::list<GroundLighting> recent;
    auto match = std::find_if(recent.begin(), recent.end(),
        [&](const GroundLighting& entry) { return entry.matches(gnd); });
    constexpr size_t atlasBytes = size_t(kLightmapAtlasEdge) * kLightmapAtlasEdge * 4 * 4;
    std::vector<ro::maptex::Result> prepared(atlasCount);
    bool hit = match != recent.end();
    if (hit) {
        ro::WorkerPool::instance().rows(atlasCount, 1, [&](int first, int last) {
            for (int i = first; i < last; ++i)
                prepared[i] = match->atlases[i].restore(atlasBytes / sizeof(unsigned));
        });
        if (std::find(prepared.begin(), prepared.end(), nullptr) != prepared.end()) {
            used -= match->bytes;
            recent.erase(match);
            hit = false;
        }
    }
    if (hit) {
        recent.splice(recent.begin(), recent, match);
        m_lightmaps = match->metadata;
    }
    const size_t metadataBytes = m_lightmaps.size() * sizeof(CLightmap)
        + gnd.m_lminfoRaw.size() + gnd.m_lmindex.size() * sizeof(LMIndex)
        + gnd.m_colorchannel.size() * sizeof(ColorChannel);
    const size_t rawCost = metadataBytes + atlasCount * atlasBytes;
    size_t cost = hit ? match->bytes : rawCost;
    // Compress already uploaded atlases while the next tiles are generated.
    // Each task owns its pixels, even on an early graphics allocation failure.
    using Atlas = ro::maptex::PackedAtlas;
    std::vector<std::future<Atlas>> pending;
    if (!hit && rawCost <= budget) pending.resize(atlasCount);
    // Terrain reads have finished. Keep compression off the row workers
    // when the CPU can support both pools and the foreground thread.
    const bool separate = !pending.empty() && std::thread::hardware_concurrency() >= 6;
    auto& compression = separate ? ro::WorkerPool::archiveReads() : ro::WorkerPool::instance();
    const double generationStart = WorldNowMs();
    int submitted = 0, atlasDiskHits = 0;
    // Build independent atlases in bounded groups. Only the render thread
    // creates and uploads textures, in the original order.
    constexpr int groupSize = 6;
    std::array<ro::maptex::Hit, groupSize> atlasHits{};
    const auto prepareAtlas = [&](int atlasIndex) {
        ro::maptex::Pixels atlasPixels(size_t(kLightmapAtlasEdge) * kLightmapAtlasEdge, 0xFFFFFFFFu);
        const int atlasStart = atlasIndex * kLightmapsPerAtlas;
        const int atlasEnd = (std::min)(atlasStart + kLightmapsPerAtlas, gnd.m_numLightmap);

        for (int lightmapIndex = atlasStart; lightmapIndex < atlasEnd; ++lightmapIndex) {
            CLMInfo lminfo{};
            if (!BuildLmInfo(gnd, lightmapIndex, &lminfo)) {
                continue;
            }

            const int atlasLocalIndex = lightmapIndex - atlasStart;
            const int atlasU = atlasLocalIndex % kLightmapsPerAtlasRow;
            const int atlasV = atlasLocalIndex / kLightmapsPerAtlasRow;
            const int baseX = atlasU * kLightmapEdge;
            const int baseY = atlasV * kLightmapEdge;

            for (int y = 0; y < kLightmapEdge; ++y) {
                for (int x = 0; x < kLightmapEdge; ++x) {
                    const size_t pixelIndex = static_cast<size_t>(baseY + y) * static_cast<size_t>(kLightmapAtlasEdge)
                        + static_cast<size_t>(baseX + x);
                    atlasPixels[pixelIndex] = SampleLmIntensity(lminfo, y, x);
                }
            }

            CLightmap& lightmap = m_lightmaps[static_cast<size_t>(lightmapIndex)];
            lightmap.surface = nullptr;
            lightmap.brightObj[0] = lminfo.sdata[4][4][0];
            lightmap.brightObj[1] = lminfo.sdata[4][4][1];
            lightmap.brightObj[2] = lminfo.sdata[4][4][2];
            lightmap.intensity[0] = SampleLmIntensity(lminfo, 1, 1);
            lightmap.intensity[1] = SampleLmIntensity(lminfo, 1, 5);
            lightmap.intensity[2] = SampleLmIntensity(lminfo, 5, 1);
            lightmap.intensity[3] = SampleLmIntensity(lminfo, 5, 5);

            const float u0 = static_cast<float>(baseX + 1) / static_cast<float>(kLightmapAtlasEdge);
            const float u1 = static_cast<float>(baseX + 7) / static_cast<float>(kLightmapAtlasEdge);
            const float v0 = static_cast<float>(baseY + 1) / static_cast<float>(kLightmapAtlasEdge);
            const float v1 = static_cast<float>(baseY + 7) / static_cast<float>(kLightmapAtlasEdge);
            lightmap.coor[0] = vector2d{ u0, v0 };
            lightmap.coor[1] = vector2d{ u1, v0 };
            lightmap.coor[2] = vector2d{ u0, v1 };
            lightmap.coor[3] = vector2d{ u1, v1 };
        }
        prepared[atlasIndex] = ro::maptex::PrepareLightmap(atlasPixels, kLightmapAtlasEdge,
            kGroundLightmapUpscaleFactor, atlasHits[atlasIndex % groupSize]);
    };
    for (int atlasIndex = 0; atlasIndex < atlasCount; ++atlasIndex) {
        if (!hit && atlasIndex % groupSize == 0) {
            const int count = (std::min)(groupSize, atlasCount - atlasIndex);
            ro::WorkerPool::instance().rows(count, 1, [&](int first, int last) {
                for (int i = first; i < last; ++i) prepareAtlas(atlasIndex + i);
            });
        }
        CTexture* atlasTexture = new CTexture();
        if (!atlasTexture) {
            Reset();
            return false;
        }
        char atlasName[64]{};
        std::snprintf(atlasName, sizeof(atlasName), "__lightmap_atlas_%d__", atlasIndex);
        std::strncpy(atlasTexture->m_texName, atlasName, sizeof(atlasTexture->m_texName) - 1);
        atlasTexture->m_texName[sizeof(atlasTexture->m_texName) - 1] = '\0';
        if (!atlasTexture->Create(kLightmapAtlasEdge, kLightmapAtlasEdge, PF_A4R4G4B4, true, kGroundLightmapUpscaleFactor)) {
            delete atlasTexture;
            Reset();
            return false;
        }
        auto pixels = std::move(prepared[atlasIndex]);
        if (!hit && atlasHits[atlasIndex % groupSize] == ro::maptex::Hit::Disk) ++atlasDiskHits;
        if (!pixels) {
            delete atlasTexture;
            Reset();
            return false;
        }
        ro::maptex::UploadLightmap(*atlasTexture, *pixels, kLightmapAtlasEdge);
        if (!pending.empty()) {
            pending[atlasIndex] = compression.trySubmit([pixels]() mutable {
                Atlas atlas;
                atlas.store(std::move(pixels));
                return atlas;
            });
            if (!pending[atlasIndex].valid()) prepared[atlasIndex] = std::move(pixels);
            else ++submitted;
        }
        m_lmSurfaces.push_back(atlasTexture);
    }

    std::vector<Atlas> packed;
    const double drainStart = WorldNowMs();
    int overlapped = 0;
    if (!pending.empty()) {
        packed.resize(atlasCount);
        for (int i = 0; i < atlasCount; ++i) {
            if (!pending[i].valid()) continue;
            if (pending[i].wait_for(std::chrono::seconds(0)) == std::future_status::ready) ++overlapped;
            packed[i] = pending[i].get();
        }
        // A busy or single-threaded pool can decline speculative work.
        if (std::any_of(prepared.begin(), prepared.end(), [](const auto& p){ return bool(p); }))
            ro::WorkerPool::instance().rows(atlasCount, 1, [&](int first, int last) {
                for (int i = first; i < last; ++i)
                    if (prepared[i]) packed[i].store(std::move(prepared[i]));
            });
        cost = metadataBytes + packed.capacity() * sizeof(ro::maptex::PackedAtlas);
        for (const auto& atlas : packed) cost += atlas.bytes();
    }
    const double drainEnd = WorldNowMs();
    if (!hit && cost <= budget) {
        while (used + cost > budget || recent.size() >= 64) {
            used -= recent.back().bytes;
            recent.pop_back();
        }
        recent.push_front({gnd.m_verMinor, gnd.m_lminfoRaw, gnd.m_lmindex, gnd.m_colorchannel,
                           m_lightmaps, std::move(packed), cost});
        used += cost;
    }
    if (DebugLogEnabled(DebugLogPerformance))
        DbgAlways("[GroundLightingPerf] hit=%d atlases=%d bytes=%zu retained=%zu raw=%zu ready=%d drain=%.3fms generateUpload=%.3fms submitted=%d separate=%d diskHits=%d\n",
                  int(hit), atlasCount, cost, used, rawCost, overlapped, drainEnd - drainStart,
                  drainStart - generationStart, submitted, int(separate), atlasDiskHits);

    m_numLmSurfaces = static_cast<int>(m_lmSurfaces.size());
    for (int lightmapIndex = 0; lightmapIndex < m_numLightmaps; ++lightmapIndex) {
        const int atlasIndex = lightmapIndex / kLightmapsPerAtlas;
        if (atlasIndex >= 0 && atlasIndex < m_numLmSurfaces) {
            m_lightmaps[static_cast<size_t>(lightmapIndex)].surface = m_lmSurfaces[static_cast<size_t>(atlasIndex)];
        }
    }

    return true;
}

const CLightmapMgr::CLightmap* CLightmapMgr::GetLightmap(int index) const
{
    if (index < 0 || index >= m_numLightmaps || m_lightmaps.empty()) {
        return nullptr;
    }
    return &m_lightmaps[static_cast<size_t>(index)];
}

SceneGraphNode::SceneGraphNode()
{
    ResetNodeState(*this);
}

SceneGraphNode::~SceneGraphNode()
{
    ClearChildren();
}

void SceneGraphNode::ClearChildren()
{
    for (SceneGraphNode*& child : m_child) {
        delete child;
        child = nullptr;
    }
}

void SceneGraphNode::Build(int level, int maxLevel)
{
    m_center.x = (m_aabb.min.x + m_aabb.max.x) * 0.5f;
    m_center.z = (m_aabb.min.z + m_aabb.max.z) * 0.5f;
    m_center.y = 0.0f;
    m_halfSize = vector3d{
        (m_aabb.max.x - m_aabb.min.x) * 0.5f,
        (m_aabb.max.y - m_aabb.min.y) * 0.5f,
        (m_aabb.max.z - m_aabb.min.z) * 0.5f
    };
    m_needUpdate = 0;

    if (level >= maxLevel) {
        return;
    }

    const struct {
        float minX;
        float maxX;
        float minZ;
        float maxZ;
    } quadrants[4] = {
        { m_aabb.min.x, m_center.x, m_aabb.min.z, m_center.z },
        { m_center.x, m_aabb.max.x, m_aabb.min.z, m_center.z },
        { m_aabb.min.x, m_center.x, m_center.z, m_aabb.max.z },
        { m_center.x, m_aabb.max.x, m_center.z, m_aabb.max.z },
    };

    for (int i = 0; i < 4; ++i) {
        if (!m_child[i]) {
            m_child[i] = new SceneGraphNode();
        }
        SceneGraphNode* child = m_child[i];
        child->m_parent = this;
        child->m_aabb.min = vector3d{ quadrants[i].minX, m_aabb.min.y, quadrants[i].minZ };
        child->m_aabb.max = vector3d{ quadrants[i].maxX, m_aabb.max.y, quadrants[i].maxZ };
        child->Build(level + 1, maxLevel);
    }
}

void SceneGraphNode::InsertGround(C3dGround* ground, int level, int maxLevel)
{
    m_ground = ground;
    if (ground) {
        m_groundArea = ComputeGroundArea(*this, *ground);
    } else {
        SetRect(&m_groundArea, 0, 0, 0, 0);
    }

    if (level >= maxLevel) {
        return;
    }

    for (SceneGraphNode* child : m_child) {
        if (child) {
            child->InsertGround(ground, level + 1, maxLevel);
        }
    }
}

void SceneGraphNode::InsertAttr(C3dAttr* attr, int level, int maxLevel)
{
    m_attr = attr;
    if (attr) {
        m_attrArea = ComputeAttrArea(*this, *attr);
    } else {
        SetRect(&m_attrArea, 0, 0, 0, 0);
    }

    if (level >= maxLevel) {
        return;
    }

    for (SceneGraphNode* child : m_child) {
        if (child) {
            child->InsertAttr(attr, level + 1, maxLevel);
        }
    }
}

void SceneGraphNode::InsertActor(CGameActor* actor, float x, float z)
{
    if (!actor) {
        return;
    }

    for (SceneGraphNode* child : m_child) {
        if (child && ContainsPointXZ(*child, x, z)) {
            child->InsertActor(actor, x, z);
            return;
        }
    }

    if (std::find(m_actorList.begin(), m_actorList.end(), actor) == m_actorList.end()) {
        m_actorList.push_back(actor);
    }
}

bool SceneGraphNode::RemoveActor(CGameActor* actor)
{
    if (!actor) {
        return false;
    }

    const auto it = std::find(m_actorList.begin(), m_actorList.end(), actor);
    if (it != m_actorList.end()) {
        m_actorList.erase(it);
        return true;
    }

    for (SceneGraphNode* child : m_child) {
        if (child && child->RemoveActor(actor)) {
            return true;
        }
    }

    return false;
}

std::vector<CGameActor*>* SceneGraphNode::GetActorList(float x, float z)
{
    return &FindLeaf(x, z)->m_actorList;
}

const std::vector<CGameActor*>* SceneGraphNode::GetActorList(float x, float z) const
{
    return &FindLeaf(x, z)->m_actorList;
}

SceneGraphNode* SceneGraphNode::FindLeaf(float x, float z)
{
    for (SceneGraphNode* child : m_child) {
        if (child && ContainsPointXZ(*child, x, z)) {
            return child->FindLeaf(x, z);
        }
    }
    return this;
}

const SceneGraphNode* SceneGraphNode::FindLeaf(float x, float z) const
{
    for (const SceneGraphNode* child : m_child) {
        if (child && ContainsPointXZ(*child, x, z)) {
            return child->FindLeaf(x, z);
        }
    }
    return this;
}

C3dAttr::C3dAttr()
{
    Reset();
}

C3dAttr::~C3dAttr() = default;

bool C3dAttr::LoadFromBuffer(const char* fName, const unsigned char* buffer, int size)
{
    (void)fName;
    Reset();
    if (!buffer || size < 14 || std::memcmp(buffer, "GRAT", 4) != 0) {
        return false;
    }

    if (buffer[4] != 1 || buffer[5] > 3) {
        return false;
    }

    size_t offset = 6;
    if (!ReadAttrI32(buffer, static_cast<size_t>(size), &offset, &m_width)
        || !ReadAttrI32(buffer, static_cast<size_t>(size), &offset, &m_height)
        || m_width <= 0 || m_height <= 0) {
        return false;
    }

    const size_t cellCount = static_cast<size_t>(m_width) * static_cast<size_t>(m_height);
    if (cellCount > (size - offset) / 20u) {
        return false;
    }

    m_cells.resize(cellCount);
    if (buffer[5] == 3) m_waterTiles.resize(cellCount);
    for (size_t i = 0; i < cellCount; ++i) {
        CAttrCell cell{};
        if (!ReadAttrF32(buffer, static_cast<size_t>(size), &offset, &cell.h1)
            || !ReadAttrF32(buffer, static_cast<size_t>(size), &offset, &cell.h2)
            || !ReadAttrF32(buffer, static_cast<size_t>(size), &offset, &cell.h3)
            || !ReadAttrF32(buffer, static_cast<size_t>(size), &offset, &cell.h4)
            || !ReadAttrI32(buffer, static_cast<size_t>(size), &offset, &cell.flag)) {
            return false;
        }
        if (buffer[5] == 3) {
            m_waterTiles[i] = (u32(cell.flag) & 0x80000000u) != 0;
            cell.flag &= 0x7fffffff;
        }
        m_cells[i] = cell;
    }

    return true;
}

CRes* C3dAttr::Clone()
{
    return new C3dAttr();
}

const CAttrCell* C3dAttr::GetCell(int x, int y) const
{
    if (x < 0 || x >= m_width || y < 0 || y >= m_height) {
        return nullptr;
    }
    const auto index = static_cast<size_t>(y) * static_cast<size_t>(m_width) + static_cast<size_t>(x);
    return index < m_cells.size() ? &m_cells[index] : nullptr;
}

void C3dAttr::Reset()
{
    m_width = 0;
    m_height = 0;
    m_zoom = 5;
    m_cells.clear();
    m_waterTiles.clear();
}

float C3dAttr::GetHeight(float x, float z) const
{
    if (m_width <= 0 || m_height <= 0 || m_zoom <= 0 || m_cells.empty()) {
        return 0.0f;
    }

    const float zoom = static_cast<float>(m_zoom);
    const float localX = static_cast<float>(m_width) * zoom * 0.5f + x;
    const float localZ = static_cast<float>(m_height) * zoom * 0.5f + z;
    const int cellX = static_cast<int>(localX / zoom);
    const int cellZ = static_cast<int>(localZ / zoom);
    if (cellX < 0 || cellX >= m_width || cellZ < 0 || cellZ >= m_height) {
        return 0.0f;
    }

    const CAttrCell& cell = m_cells[static_cast<size_t>(cellZ) * static_cast<size_t>(m_width) + static_cast<size_t>(cellX)];
    const float fx = localX - static_cast<float>(cellX) * zoom;
    const float fz = localZ - static_cast<float>(cellZ) * zoom;
    const float left = (cell.h3 - cell.h1) * fz / zoom + cell.h1;
    const float right = (cell.h4 - cell.h2) * fz / zoom + cell.h2;
    return fx * (right - left) / zoom + left;
}

// Ground geometry is immutable after AssignGnd. Invalidate even when a
// replacement terrain reuses the same address (including worker builds).
static std::atomic<unsigned long long> terrainRevision{0};

C3dGround::~C3dGround()
{
    ++terrainRevision;
    m_lightmapMgr.Reset();
}

bool C3dGround::AssignGnd(const CGndRes& gnd, const vector3d& lightDir, const vector3d& diffuseCol, const vector3d& ambientCol)
{
    ++terrainRevision;
    waterZones.clear();
    m_waterSpans.clear();
    using Clock = std::chrono::steady_clock;
    const bool profiling = DebugLogEnabled(DebugLogPerformance);
    auto last = Clock::now();
    const auto elapsed = [&] {
        const auto now = Clock::now();
        const auto ms = std::chrono::duration<double, std::milli>(now - last).count();
        last = now;
        return ms;
    };
    m_attr = nullptr;
    m_width = gnd.m_width;
    m_height = gnd.m_height;
    m_zoom = gnd.m_zoom;
    m_numSurfaces = gnd.m_numSurface;
    m_isNewVer = gnd.m_newVer ? 1 : 0;
    m_waterLevel = 0.0f;
    m_texAnimCycle = 3;
    m_wavePitch = 50;
    m_waveSpeed = 2;
    m_waterSet = 0;
    m_waveHeight = 1.0f;
    m_waterTex = nullptr;
    m_pBumpMap = nullptr;
    m_waterCnt = 0;
    m_waterOffset = 0;
    m_lastWaterAnimTick = 0;
    m_waterAnimAccumulator = 0;
    m_waterType = 0;
    m_waterAnimSpeed = 3;
    m_lightDir = lightDir;
    m_diffuseCol = diffuseCol;
    m_ambientCol = ambientCol;
    m_textureNames = gnd.m_texNameTable;
    m_surfaces.clear();
    m_cells.clear();
    m_actorLmRgb.clear();
    m_lightmapMgr.Reset();

    if (m_width <= 0 || m_height <= 0) {
        return false;
    }

    const size_t cellCount = static_cast<size_t>(m_width) * static_cast<size_t>(m_height);
    m_cells.resize(cellCount);
    ro::WorkerPool::instance().rows(m_height, 32, [&](int first, int last) {
        for (int y = first; y < last; ++y) {
            for (int x = 0; x < m_width; ++x) {
                const GndCellFmt17* srcCell = gnd.GetCell(x, y);
                if (!srcCell) {
                    continue;
                }

                CGroundCell& dstCell = m_cells[static_cast<size_t>(y) * static_cast<size_t>(m_width) + static_cast<size_t>(x)];
                for (int i = 0; i < 4; ++i) {
                    dstCell.h[i] = srcCell->height[i];
                }
                dstCell.topSurfaceId = srcCell->topSurfaceId;
                dstCell.frontSurfaceId = srcCell->frontSurfaceId;
                dstCell.rightSurfaceId = srcCell->rightSurfaceId;

                const float x0 = GroundCoordX(x, m_width, m_zoom);
                const float x1 = GroundCoordX(x + 1, m_width, m_zoom);
                const float z0 = GroundCoordZ(y, m_height, m_zoom);
                const float z1 = GroundCoordZ(y + 1, m_height, m_zoom);

                dstCell.watervert[0] = vector3d{ x0, 0.0f, z0 };
                dstCell.watervert[1] = vector3d{ x1, 0.0f, z0 };
                dstCell.watervert[2] = vector3d{ x0, 0.0f, z1 };
                dstCell.watervert[3] = vector3d{ x1, 0.0f, z1 };
            }
        }
    });

    // Neighbor heights are immutable after the first pass. Compute the exact
    // side-inclusive culling sphere once, before publishing any map geometry.
    ro::WorkerPool::instance().rows(m_height, 32, [&](int first, int last) {
        for (int y = first; y < last; ++y) {
            for (int x = 0; x < m_width; ++x) {
                auto* cell = &m_cells[static_cast<size_t>(y) * m_width + x];
                const float x0 = cell->watervert[0].x;
                const float x1 = cell->watervert[1].x;
                const float z0 = cell->watervert[0].z;
                const float z1 = cell->watervert[2].z;

                float minHeight = (std::min)((std::min)(cell->h[0], cell->h[1]), (std::min)(cell->h[2], cell->h[3]));
                float maxHeight = (std::max)((std::max)(cell->h[0], cell->h[1]), (std::max)(cell->h[2], cell->h[3]));
                if (cell->frontSurfaceId >= 0 && y < m_height - 1) {
                    if (const CGroundCell* frontNeighbor = GetCell(x, y + 1)) {
                        minHeight = (std::min)(minHeight, (std::min)(frontNeighbor->h[0], frontNeighbor->h[1]));
                        maxHeight = (std::max)(maxHeight, (std::max)(frontNeighbor->h[0], frontNeighbor->h[1]));
                    }
                }
                if (cell->rightSurfaceId >= 0 && x < m_width - 1) {
                    if (const CGroundCell* rightNeighbor = GetCell(x + 1, y)) {
                        minHeight = (std::min)(minHeight, (std::min)(rightNeighbor->h[0], rightNeighbor->h[2]));
                        maxHeight = (std::max)(maxHeight, (std::max)(rightNeighbor->h[0], rightNeighbor->h[2]));
                    }
                }

                cell->cullCenterY = (minHeight + maxHeight) * 0.5f;
                const float tileHalfWidth = std::fabs(x1 - x0) * 0.5f;
                const float tileHalfDepth = std::fabs(z1 - z0) * 0.5f;
                const float tileHalfHeight = (maxHeight - minHeight) * 0.5f;
                cell->cullRadius = std::sqrt(
                    tileHalfWidth * tileHalfWidth
                    + tileHalfDepth * tileHalfDepth
                    + tileHalfHeight * tileHalfHeight);
            }
        }
    });

    const double cellsMs = elapsed();
    // Load only referenced textures, in first-use order. Each texture can
    // be shared by thousands of ground surfaces.
    std::vector<CTexture*> groundTextures(m_textureNames.size(), nullptr);
    std::vector<bool> seen(m_textureNames.size());
    std::vector<size_t> usedTextures;
    for (int i = 0; i < m_numSurfaces; ++i) {
        const auto* surface = gnd.GetSurface(i);
        if (!surface) continue;
        const size_t id = static_cast<size_t>(surface->textureId);
        if (id < seen.size() && !seen[id]) {
            seen[id] = true;
            usedTextures.push_back(id);
        }
    }
    BindMapTextures(m_textureNames, usedTextures, groundTextures, false);

    const double texturesMs = elapsed();
    std::vector<vector2d> scales;
    scales.reserve(groundTextures.size());
    for (auto* tex : groundTextures) scales.push_back(ComputeGroundUvScale(tex));
    const auto defaultScale = ComputeGroundUvScale(nullptr);
    m_surfaces.resize(static_cast<size_t>(m_numSurfaces));
    ro::WorkerPool::instance().rows(m_numSurfaces, 8192, [&](int first, int lastIndex) {
        for (int surfaceIndex = first; surfaceIndex < lastIndex; ++surfaceIndex) {
            const GndSurfaceFmt* srcSurface = gnd.GetSurface(surfaceIndex);
            if (!srcSurface) {
                continue;
            }

            CGroundSurface& dstSurface = m_surfaces[static_cast<size_t>(surfaceIndex)];
            dstSurface.textureId = srcSurface->textureId;
            dstSurface.lightmapId = srcSurface->lightmapId;
            dstSurface.color = srcSurface->color;
            dstSurface.tex = nullptr;
            dstSurface.lmtex = nullptr;
            if (srcSurface->textureId >= 0 && srcSurface->textureId < static_cast<int>(m_textureNames.size())) {
                dstSurface.tex = groundTextures[static_cast<size_t>(srcSurface->textureId)];
            }

            const auto id = static_cast<size_t>(srcSurface->textureId);
            const vector2d uvScale = id < scales.size() ? scales[id] : defaultScale;

            for (int i = 0; i < 4; ++i) {
                dstSurface.lmuv[i] = vector2d{ 0.0f, 0.0f };
            }

            for (int vertexIndex = 0; vertexIndex < 4; ++vertexIndex) {
                dstSurface.vertex[vertexIndex].uv.x = srcSurface->u[vertexIndex] * uvScale.x;
                dstSurface.vertex[vertexIndex].uv.y = srcSurface->v[vertexIndex] * uvScale.y;
            }
        }
    });

    const double surfacesMs = elapsed();
    if (!m_lightmapMgr.Create(gnd)) {
        return false;
    }

    const double atlasMs = elapsed();
    ro::WorkerPool::instance().rows(m_numSurfaces, 8192, [&](int first, int lastIndex) {
        for (int i = first; i < lastIndex; ++i) {
            auto& surface = m_surfaces[i];
            const CLightmapMgr::CLightmap* lightmap = m_lightmapMgr.GetLightmap(surface.lightmapId);
            if (!lightmap) {
                continue;
            }
            surface.lmtex = lightmap->surface;
            for (int vertexIndex = 0; vertexIndex < 4; ++vertexIndex) {
                surface.lmuv[vertexIndex] = lightmap->coor[vertexIndex];
            }
        }
    });

    ro::WorkerPool::instance().rows(static_cast<int>(m_cells.size()), 8192, [&](int first, int lastIndex) {
        for (int i = first; i < lastIndex; ++i) {
            auto& cell = m_cells[i];
            cell.cellColor[0] = 0;
            cell.cellColor[1] = 0;
            cell.cellColor[2] = 0;
            if (cell.topSurfaceId < 0 || cell.topSurfaceId >= m_numSurfaces) {
                continue;
            }
            const CLightmapMgr::CLightmap* lightmap = m_lightmapMgr.GetLightmap(
                m_surfaces[static_cast<size_t>(cell.topSurfaceId)].lightmapId);
            if (!lightmap) {
                continue;
            }
            for (int channel = 0; channel < 3; ++channel) {
                const int doubled = static_cast<int>(lightmap->brightObj[channel]) * 2;
                cell.cellColor[channel] = static_cast<u8>(doubled > 255 ? 255 : doubled);
            }
        }
    });

    if (profiling)
        DbgAlways("[GroundBuildPerf] cells=%.3fms textures=%.3fms surfaces=%.3fms atlas=%.3fms links=%.3fms\n",
            cellsMs, texturesMs, surfacesMs, atlasMs, elapsed());

    static bool loggedGroundTexturePointers = false;
    if (!loggedGroundTexturePointers) {
        loggedGroundTexturePointers = true;
        int validTextureCount = 0;
        int dummyTextureCount = 0;
        int nullTextureCount = 0;
        int lightmapTextureCount = 0;
        for (const CGroundSurface& surface : m_surfaces) {
            if (!surface.tex) {
                ++nullTextureCount;
            } else if (surface.tex == &CTexMgr::s_dummy_texture) {
                ++dummyTextureCount;
            } else {
                ++validTextureCount;
            }

            if (surface.lmtex) {
                ++lightmapTextureCount;
            }
        }

        if constexpr (kLogGnd) {
            DbgLog("[GND] surface-textures valid=%d dummy=%d null=%d lm=%d dummyPtr=%p\n",
                validTextureCount,
                dummyTextureCount,
                nullTextureCount,
                lightmapTextureCount,
                static_cast<void*>(&CTexMgr::s_dummy_texture));
        }

        const int sampleCount = (std::min)(m_numSurfaces, 12);
        for (int i = 0; i < sampleCount; ++i) {
            const CGroundSurface& surface = m_surfaces[static_cast<size_t>(i)];
            if constexpr (kLogGnd) {
                DbgLog("[GND] surface[%d] textureId=%d tex=%p pdds=%p lmId=%d lmTex=%p\n",
                    i,
                    surface.textureId,
                    static_cast<void*>(surface.tex),
                    surface.tex ? static_cast<void*>(surface.tex->m_pddsSurface) : nullptr,
                    surface.lightmapId,
                    static_cast<void*>(surface.lmtex));
            }
        }

        int loggedMissingTerrainNames = 0;
        for (const CGroundSurface& surface : m_surfaces) {
            if (surface.tex != &CTexMgr::s_dummy_texture) {
                continue;
            }
            if (surface.textureId < 0 || surface.textureId >= static_cast<int>(m_textureNames.size())) {
                continue;
            }

            DbgError("[GND] unresolved terrain texture id=%d name='%s'\n",
                surface.textureId,
                m_textureNames[static_cast<size_t>(surface.textureId)].c_str());
            ++loggedMissingTerrainNames;
            if (loggedMissingTerrainNames >= 12) {
                break;
            }
        }
    }

    for (int y = 0; y < m_height; ++y) {
        for (int x = 0; x < m_width; ++x) {
            const CGroundCell& cell = m_cells[static_cast<size_t>(y) * static_cast<size_t>(m_width) + static_cast<size_t>(x)];
            if (cell.topSurfaceId < 0 || cell.topSurfaceId >= m_numSurfaces) {
                continue;
            }

            CGroundSurface& surface = m_surfaces[static_cast<size_t>(cell.topSurfaceId)];
            const float x0 = GroundCoordX(x, m_width, m_zoom);
            const float x1 = GroundCoordX(x + 1, m_width, m_zoom);
            const float z0 = GroundCoordZ(y, m_height, m_zoom);
            const float z1 = GroundCoordZ(y + 1, m_height, m_zoom);

            surface.vertex[0].wvert = vector3d{ x0, cell.h[0], z0 };
            surface.vertex[1].wvert = vector3d{ x1, cell.h[1], z0 };
            surface.vertex[2].wvert = vector3d{ x0, cell.h[2], z1 };
            surface.vertex[3].wvert = vector3d{ x1, cell.h[3], z1 };
        }
    }

    static bool loggedTextureUsage = false;
    if (!loggedTextureUsage) {
        loggedTextureUsage = true;

        if constexpr (kLogGnd) {
            DbgLog("[GND] texture-count=%d surface-count=%d cell-count=%d\n",
                static_cast<int>(m_textureNames.size()),
                m_numSurfaces,
                m_width * m_height);
        }

        const int textureNameLogCount = (std::min)(static_cast<int>(m_textureNames.size()), 12);
        for (int i = 0; i < textureNameLogCount; ++i) {
            if constexpr (kLogGnd) {
                DbgLog("[GND] texture[%d]='%s'\n", i, m_textureNames[static_cast<size_t>(i)].c_str());
            }
        }

        std::vector<int> usedTextureIds;
        std::vector<unsigned char> usedFlags(m_textureNames.size(), 0);
        for (const CGroundCell& cell : m_cells) {
            if (cell.topSurfaceId < 0 || cell.topSurfaceId >= m_numSurfaces) {
                continue;
            }

            const CGroundSurface& surface = m_surfaces[static_cast<size_t>(cell.topSurfaceId)];
            if (surface.textureId < 0 || surface.textureId >= static_cast<int>(usedFlags.size())) {
                continue;
            }

            if (!usedFlags[static_cast<size_t>(surface.textureId)]) {
                usedFlags[static_cast<size_t>(surface.textureId)] = 1;
                usedTextureIds.push_back(surface.textureId);
            }
        }

        if constexpr (kLogGnd) {
            DbgLog("[GND] unique-top-texture-ids=%d\n", static_cast<int>(usedTextureIds.size()));
        }
        const int usedTextureLogCount = (std::min)(static_cast<int>(usedTextureIds.size()), 12);
        for (int i = 0; i < usedTextureLogCount; ++i) {
            const int textureId = usedTextureIds[static_cast<size_t>(i)];
            const char* textureName = (textureId >= 0 && textureId < static_cast<int>(m_textureNames.size()))
                ? m_textureNames[static_cast<size_t>(textureId)].c_str()
                : "(out-of-range)";
            if constexpr (kLogGnd) {
                DbgLog("[GND] used-top-texture[%d]=id:%d name='%s'\n", i, textureId, textureName);
            }
        }
    }

    BuildGroundCornerColors();
    return true;
}

void C3dGround::BuildGroundCornerColors()
{
    // Preserve authored corner colors; weather tint is applied in FlushGround
    // so changing night/day lighting does not leave stale baked terrain colors.
    const vector3d envDiff{1,1,1};
    for (CGroundSurface& surface : m_surfaces) {
        const u32 shaded = ShadeGroundCornerColor(surface.color, envDiff);
        for (int corner = 0; corner < 4; ++corner) {
            surface.cornerColor[corner] = shaded;
        }
    }

    for (int y = 0; y < m_height; ++y) {
        for (int x = 0; x < m_width; ++x) {
            const CGroundCell* cell = GetCell(x, y);
            if (!cell) {
                continue;
            }

            if (cell->topSurfaceId >= 0 && cell->topSurfaceId < m_numSurfaces) {
                CGroundSurface& surface = m_surfaces[static_cast<size_t>(cell->topSurfaceId)];
                const int sourceX[4] = { x, x + 1, x, x + 1 };
                const int sourceY[4] = { y, y, y + 1, y + 1 };
                for (int corner = 0; corner < 4; ++corner) {
                    surface.cornerColor[corner] = ShadeGroundCornerColor(
                        TopSurfaceColorAt(*this, sourceX[corner], sourceY[corner]),
                        envDiff);
                }
            }

            if (cell->frontSurfaceId >= 0 && cell->frontSurfaceId < m_numSurfaces && y < m_height - 1) {
                CGroundSurface& surface = m_surfaces[static_cast<size_t>(cell->frontSurfaceId)];
                const u32 south = ShadeGroundCornerColor(TopSurfaceColorAt(*this, x, y + 1), envDiff);
                const u32 southEast = ShadeGroundCornerColor(TopSurfaceColorAt(*this, x + 1, y + 1), envDiff);
                surface.cornerColor[0] = south;
                surface.cornerColor[1] = southEast;
                surface.cornerColor[2] = south;
                surface.cornerColor[3] = southEast;
            }

            if (cell->rightSurfaceId >= 0 && cell->rightSurfaceId < m_numSurfaces && x < m_width - 1) {
                CGroundSurface& surface = m_surfaces[static_cast<size_t>(cell->rightSurfaceId)];
                const u32 east = ShadeGroundCornerColor(TopSurfaceColorAt(*this, x + 1, y), envDiff);
                const u32 southEast = ShadeGroundCornerColor(TopSurfaceColorAt(*this, x + 1, y + 1), envDiff);
                surface.cornerColor[0] = southEast;
                surface.cornerColor[1] = east;
                surface.cornerColor[2] = southEast;
                surface.cornerColor[3] = east;
            }
        }
    }
}

const GroundWater& C3dGround::WaterAt(int x, int y) const
{
    if (waterZones.empty()) return *this;
    const size_t col = size_t(x) * waterColumns / m_width;
    const size_t row = size_t(y) * waterRows / m_height;
    return waterZones[row * waterColumns + col];
}

void C3dGround::SetWaterInfo(float waterLevel, int waterType, int waterAnimSpeed, int wavePitch, int waveSpeed, float waveHeight)
{
    // SubmitWaterQuad tests the diagonal's height against each corner.
    // Even the lowest possible wave cannot reach cells outside these spans.
    // Keep interior gaps and the exact per-frame comparison in SubmitWaterQuad.
    float lowest = waterLevel;
    for (int angle = 0; angle < 360; ++angle)
        lowest = (std::min)(lowest, GetSin(angle) * waveHeight + waterLevel);
    for (const auto& zone : waterZones)
        lowest = (std::min)(lowest, zone.m_waterLevel - std::abs(zone.m_waveHeight));
    m_waterSpans.assign(m_height, WaterSpan{m_width, -1});
    for (int y = 0; y < m_height; ++y) {
        auto& span = m_waterSpans[y];
        for (int x = 0; x < m_width; ++x) {
            const auto* cell = GetCell(x, y);
            if (cell && (cell->h[0] > lowest || cell->h[1] > lowest ||
                         cell->h[2] > lowest || cell->h[3] > lowest)) {
                span.first = (std::min)(x, span.first);
                span.last = x;
            }
        }
    }
    m_waterLevel = waterLevel;
    m_texAnimCycle = (std::max)(1, waterAnimSpeed);
    m_wavePitch = wavePitch;
    m_waveHeight = waveHeight;
    m_waveSpeed = waveSpeed % 360;
    m_waterSet = waterType;
    m_waterType = waterType;
    m_waterAnimSpeed = waterAnimSpeed;
    m_waterTex = nullptr;
    m_waterCnt = 0;
    m_waterOffset = 0;
    m_lastWaterAnimTick = 0;
    m_waterAnimAccumulator = 0;
}

const CGroundCell* C3dGround::GetCell(int x, int y) const
{
    if (x < 0 || y < 0 || x >= m_width || y >= m_height || m_cells.empty()) {
        return nullptr;
    }
    return &m_cells[static_cast<size_t>(y) * static_cast<size_t>(m_width) + static_cast<size_t>(x)];
}

const CGroundSurface* C3dGround::GetSurface(int index) const
{
    if (index < 0 || index >= m_numSurfaces || m_surfaces.empty()) {
        return nullptr;
    }
    return &m_surfaces[static_cast<size_t>(index)];
}

namespace {

void SampleGatLightmap(const C3dGround& ground, int gatX, int gatY, int& shadow, int& red, int& green, int& blue)
{
    shadow = 255;
    red = 255;
    green = 255;
    blue = 255;
    if (gatX < 0 || gatY < 0 || ground.m_width <= 0 || ground.m_height <= 0
        || gatX / 2 >= ground.m_width || gatY / 2 >= ground.m_height) {
        return;
    }

    const CGroundCell* cell = ground.GetCell(gatX / 2, gatY / 2);
    if (!cell) {
        return;
    }
    const CGroundSurface* surface = ground.GetSurface(cell->topSurfaceId);
    if (!surface) {
        return;
    }
    const CLightmapMgr::CLightmap* lightmap = ground.m_lightmapMgr.GetLightmap(surface->lightmapId);
    if (!lightmap) {
        return;
    }

    int corner = 3;
    const bool oddX = (gatX & 1) != 0;
    const bool oddY = (gatY & 1) != 0;
    if (!oddX && !oddY) {
        corner = 0;
    } else if (oddX && !oddY) {
        corner = 1;
    } else if (!oddX && oddY) {
        corner = 2;
    }

    const u32 packed = lightmap->intensity[corner];
    shadow = static_cast<int>((packed >> 24) & 0xFFu);
    red = static_cast<int>((packed >> 16) & 0xFFu);
    green = static_cast<int>((packed >> 8) & 0xFFu);
    blue = static_cast<int>(packed & 0xFFu);
}

float GatCellAverageHeight(const C3dAttr& attr, int gatX, int gatY)
{
    if (gatX < 0 || gatY < 0 || gatX >= attr.m_width || gatY >= attr.m_height) {
        return 0.0f;
    }
    const CAttrCell& cell = attr.m_cells[static_cast<size_t>(gatY) * static_cast<size_t>(attr.m_width) + static_cast<size_t>(gatX)];
    return (cell.h1 + cell.h2 + cell.h3 + cell.h4) * 0.25f;
}

float MapObjectDepthBias(const C3dActor& actor, size_t actorIndex)
{
    const unsigned int qx = static_cast<unsigned int>(static_cast<int>(std::floor(actor.m_pos.x)));
    const unsigned int qy = static_cast<unsigned int>(static_cast<int>(std::floor(actor.m_pos.y)));
    const unsigned int qz = static_cast<unsigned int>(static_cast<int>(std::floor(actor.m_pos.z)));
    const unsigned int hash = qx * 73856093u
        ^ qy * 19349663u
        ^ qz * 83492791u
        ^ static_cast<unsigned int>(actorIndex) * 2654435761u;
    return kMapObjectDepthBiasStep * static_cast<float>((hash % kMapObjectDepthBiasSlots) + 1u);
}

float GroundCellTopHeight(const C3dGround& ground, int cellX, int cellY)
{
    const CGroundCell* cell = ground.GetCell(cellX, cellY);
    if (!cell) {
        return 0.0f;
    }
    return (std::max)(cell->h[0], (std::max)(cell->h[1], (std::max)(cell->h[2], cell->h[3])));
}

} // namespace

void C3dGround::BuildActorLightIntensities()
{
    m_actorLmRgb.clear();
    if (m_isNewVer == 0 || !m_attr || m_attr->m_width <= 0 || m_attr->m_height <= 0 || m_lightmapMgr.m_numLightmaps <= 0) {
        return;
    }

    const int gatWidth = m_attr->m_width;
    const int gatHeight = m_attr->m_height;
    m_actorLmRgb.assign(static_cast<size_t>(gatWidth) * static_cast<size_t>(gatHeight) * 3u, 1.0f);

    constexpr int kNeighbor[5][2] = {
        { 0, 0 },
        { 0, -1 },
        { 0, 1 },
        { 1, 0 },
        { -1, 0 },
    };
    constexpr float kShadowScale = 0.00078431371f;
    constexpr float kColorScale = 0.0015625f;

    // Neighbours read immutable atlas data. Every row writes its own RGB
    // triples and uses the same five samples in the same arithmetic order.
    ro::WorkerPool::instance().rows(gatHeight, 16, [&](int first, int last) {
        for (int gatY = first; gatY < last; ++gatY) {
            for (int gatX = 0; gatX < gatWidth; ++gatX) {
                const float gatHeightValue = GatCellAverageHeight(*m_attr, gatX, gatY);
                const float topHeight = GroundCellTopHeight(*this, gatX / 2, gatY / 2);
                float red = 1.0f;
                float green = 1.0f;
                float blue = 1.0f;
                if (gatHeightValue >= topHeight - 2.5f) {
                    int shadowSum = 0;
                    int redSum = 0;
                    int greenSum = 0;
                    int blueSum = 0;
                    for (const auto& offset : kNeighbor) {
                        int shadow = 255;
                        int sampleRed = 255;
                        int sampleGreen = 255;
                        int sampleBlue = 255;
                        SampleGatLightmap(*this, gatX + offset[0], gatY + offset[1], shadow, sampleRed, sampleGreen, sampleBlue);
                        shadowSum += shadow;
                        redSum += sampleRed;
                        greenSum += sampleGreen;
                        blueSum += sampleBlue;
                    }

                    const float shadow = static_cast<float>(shadowSum) * kShadowScale;
                    red = static_cast<float>(redSum) * kColorScale + shadow;
                    green = static_cast<float>(greenSum) * kColorScale + shadow;
                    blue = static_cast<float>(blueSum) * kColorScale + shadow;
                    const float maxChannel = (std::max)(red, (std::max)(green, blue));
                    if (maxChannel > 1.0f) {
                        red /= maxChannel;
                        green /= maxChannel;
                        blue /= maxChannel;
                    }
                }

                const size_t index = (static_cast<size_t>(gatY) * static_cast<size_t>(gatWidth) + static_cast<size_t>(gatX)) * 3u;
                m_actorLmRgb[index] = red;
                m_actorLmRgb[index + 1] = green;
                m_actorLmRgb[index + 2] = blue;
            }
        }
    });
}

void C3dGround::GetActorLightIntensity(float worldX, float worldZ, float& red, float& green, float& blue) const
{
    red = 1.0f;
    green = 1.0f;
    blue = 1.0f;
    if (!ro::lighting::g_lightmapsEnabled || m_actorLmRgb.empty()
        || !m_attr || m_attr->m_zoom <= 0 || m_attr->m_width <= 0 || m_attr->m_height <= 0) {
        return;
    }

    const float zoom = static_cast<float>(m_attr->m_zoom);
    const int gatX = static_cast<int>(std::floor(static_cast<double>(m_attr->m_width) * 0.5 + static_cast<double>(worldX / zoom)));
    const int gatY = static_cast<int>(std::floor(static_cast<double>(m_attr->m_height) * 0.5 + static_cast<double>(worldZ / zoom)));
    if (gatX < 0 || gatY < 0 || gatX >= m_attr->m_width || gatY >= m_attr->m_height) {
        return;
    }

    const size_t index = (static_cast<size_t>(gatY) * static_cast<size_t>(m_attr->m_width) + static_cast<size_t>(gatX)) * 3u;
    if (index + 2 >= m_actorLmRgb.size()) {
        return;
    }
    red = m_actorLmRgb[index];
    green = m_actorLmRgb[index + 1];
    blue = m_actorLmRgb[index + 2];
}

void C3dGround::GetBrightObjColor(float worldX, float worldZ, int& red, int& green, int& blue) const
{
    red = 0;
    green = 0;
    blue = 0;
    if (m_isNewVer == 0 || m_width <= 0 || m_height <= 0 || m_zoom <= 0.0f) {
        return;
    }

    const int cellX = GroundTileFromWorldX(worldX, m_width, m_zoom);
    const int cellY = GroundTileFromWorldZ(worldZ, m_height, m_zoom);
    const CGroundCell* cell = GetCell(cellX, cellY);
    if (!cell) {
        return;
    }
    red = cell->cellColor[0];
    green = cell->cellColor[1];
    blue = cell->cellColor[2];
}

void C3dGround::RenderAttrTile(const matrix& viewMatrix, int attrX, int attrY, u32 color) const
{
    if (!m_attr) {
        return;
    }

    if (attrX < 0 || attrY < 0 || attrX >= m_attr->m_width || attrY >= m_attr->m_height) {
        return;
    }

    const CGroundCell* groundCell = GetCell(attrX / 2, attrY / 2);
    if (!groundCell || groundCell->topSurfaceId < 0) {
        return;
    }

    const CGroundSurface* topSurface = GetSurface(groundCell->topSurfaceId);
    if (!topSurface) {
        return;
    }

    const CAttrCell& attrCell = m_attr->m_cells[static_cast<size_t>(attrY) * static_cast<size_t>(m_attr->m_width) + static_cast<size_t>(attrX)];
    vector3d worldVerts[4] = {
        topSurface->vertex[0].wvert,
        topSurface->vertex[1].wvert,
        topSurface->vertex[2].wvert,
        topSurface->vertex[3].wvert,
    };

    worldVerts[0].y = attrCell.h1;
    worldVerts[1].y = attrCell.h2;
    worldVerts[2].y = attrCell.h3;
    worldVerts[3].y = attrCell.h4;

    const float leftX = worldVerts[0].x;
    const float rightX = worldVerts[1].x;
    const float topZ = worldVerts[0].z;
    const float bottomZ = worldVerts[2].z;
    for (int i = 0; i < 4; ++i) {
        if (attrX & 1) {
            if (worldVerts[i].x < rightX) {
                worldVerts[i].x = (rightX - worldVerts[i].x) * 0.5f + worldVerts[i].x;
            }
        } else if (worldVerts[i].x > leftX) {
            worldVerts[i].x = worldVerts[i].x - (worldVerts[i].x - leftX) * 0.5f;
        }

        if (attrY & 1) {
            if (worldVerts[i].z < bottomZ) {
                worldVerts[i].z = (bottomZ - worldVerts[i].z) * 0.5f + worldVerts[i].z;
            }
        } else if (worldVerts[i].z > topZ) {
            worldVerts[i].z = worldVerts[i].z - (worldVerts[i].z - topZ) * 0.5f;
        }
    }

    RPFace* face = g_renderer.BorrowNullRP();
    if (!face) return;
    face->primType = D3DPT_TRIANGLESTRIP;
    face->verts = face->m_verts;
    face->numVerts = 4;
    face->indices = nullptr;
    face->numIndices = 0;
    face->mtPreset = kClampedGroundTextureMode;
    face->cullMode = D3DCULL_NONE;
    face->srcAlphaMode = D3DBLEND_SRCALPHA;
    face->destAlphaMode = D3DBLEND_INVSRCALPHA;
    face->alphaSortKey = 0.0f;

    tlvertex3d* verts = face->m_verts;
    for (int i = 0; i < 4; ++i) {
        if (!ProjectPoint(g_renderer, viewMatrix, worldVerts[i], &verts[i])) {
            return;
        }
        verts[i].z = (std::max)(0.0f, verts[i].z - kAttrTileDepthBias);
        verts[i].tu = static_cast<float>(i & 1);
        verts[i].tv = static_cast<float>(i >> 1);
        verts[i].color = color;
        verts[i].specular = 0xFF000000u;
    }

    face->tex = GetHoverTileTexture(verts);
    if (!face->tex) return;
    // Keep the marker on the terrain, beneath every actor regardless of depth bias.
    g_renderer.AddRP(face, kGroundDecalFlag);
}

void C3dGround::RenderGroundTile(const matrix& viewMatrix, int attrX, int attrY, u32 color, CTexture* texture,
    const vector2d uv[4], bool groundDecal) const
{
    if (!m_attr || !texture || !uv || texture->m_w == 0 || texture->m_h == 0) {
        return;
    }
    if (attrX < 0 || attrY < 0 || attrX >= m_attr->m_width || attrY >= m_attr->m_height) {
        return;
    }

    const CGroundCell* groundCell = GetCell(attrX / 2, attrY / 2);
    if (!groundCell || groundCell->topSurfaceId < 0) {
        return;
    }
    const CGroundSurface* topSurface = GetSurface(groundCell->topSurfaceId);
    if (!topSurface) {
        return;
    }

    const CAttrCell& attrCell = m_attr->m_cells[static_cast<size_t>(attrY) * static_cast<size_t>(m_attr->m_width) + static_cast<size_t>(attrX)];
    vector3d worldVerts[4] = {
        topSurface->vertex[0].wvert,
        topSurface->vertex[1].wvert,
        topSurface->vertex[2].wvert,
        topSurface->vertex[3].wvert,
    };
    worldVerts[0].y = attrCell.h1;
    worldVerts[1].y = attrCell.h2;
    worldVerts[2].y = attrCell.h3;
    worldVerts[3].y = attrCell.h4;

    const float leftX = worldVerts[0].x;
    const float rightX = worldVerts[1].x;
    const float topZ = worldVerts[0].z;
    const float bottomZ = worldVerts[2].z;
    for (int i = 0; i < 4; ++i) {
        if (attrX & 1) {
            if (worldVerts[i].x < rightX) {
                worldVerts[i].x = (rightX - worldVerts[i].x) * 0.5f + worldVerts[i].x;
            }
        } else if (worldVerts[i].x > leftX) {
            worldVerts[i].x = worldVerts[i].x - (worldVerts[i].x - leftX) * 0.5f;
        }

        if (attrY & 1) {
            if (worldVerts[i].z < bottomZ) {
                worldVerts[i].z = (bottomZ - worldVerts[i].z) * 0.5f + worldVerts[i].z;
            }
        } else if (worldVerts[i].z > topZ) {
            worldVerts[i].z = worldVerts[i].z - (worldVerts[i].z - topZ) * 0.5f;
        }
    }

    RPFace* face = g_renderer.BorrowNullRP();
    if (!face) {
        return;
    }
    face->primType = D3DPT_TRIANGLESTRIP;
    face->verts = face->m_verts;
    face->numVerts = 4;
    face->indices = nullptr;
    face->numIndices = 0;
    face->tex = texture;
    face->mtPreset = kClampedGroundTextureMode;
    face->cullMode = D3DCULL_NONE;
    face->srcAlphaMode = D3DBLEND_SRCALPHA;
    face->destAlphaMode = D3DBLEND_INVSRCALPHA;
    face->alphaSortKey = 0.0f;

    tlvertex3d* verts = face->m_verts;
    for (int i = 0; i < 4; ++i) {
        if (!ProjectPoint(g_renderer, viewMatrix, worldVerts[i], &verts[i])) {
            return;
        }
        // Ground targeting overlays need the same clearance as ground VFX
        // over biased RSW floors. Leave the model/GND depth relationship intact.
        verts[i].z = (std::max)(0.0f, verts[i].z - 0.0006f);
        verts[i].color = color;
        verts[i].specular = 0xFF000000u;
    }

    const float uAdjust = static_cast<float>(texture->m_updateWidth) / static_cast<float>(texture->m_w);
    const float vAdjust = static_cast<float>(texture->m_updateHeight) / static_cast<float>(texture->m_h);
    for (int i = 0; i < 4; ++i) {
        verts[i].tu = uAdjust * uv[i].x;
        verts[i].tv = vAdjust * uv[i].y;
    }
    g_renderer.AddRP(face, groundDecal ? kGroundDecalFlag : 1);
}

namespace {
struct TerrainRange {
    int minTileX, maxTileX, minTileY, maxTileY, focusTileX, focusTileY;
};

TerrainRange GroundRange(const C3dGround& ground)
{
    const int m_width = ground.m_width, m_height = ground.m_height;
    const float m_zoom = ground.m_zoom;
    int minTileX = 0;
    int maxTileX = m_width - 1;
    int minTileY = 0;
    int maxTileY = m_height - 1;

    int focusTileX = -1;
    int focusTileY = -1;
    if (g_world.m_player) {
        focusTileX = GroundTileFromWorldX(g_world.m_player->m_pos.x, m_width, m_zoom);
        focusTileY = GroundTileFromWorldZ(g_world.m_player->m_pos.z, m_height, m_zoom);
    } else if (g_session.m_playerPosX >= 0 && g_session.m_playerPosY >= 0) {
        focusTileX = g_session.m_playerPosX;
        focusTileY = g_session.m_playerPosY;
    }

    if (focusTileX >= 0 && focusTileY >= 0) {
        const float zoom = (std::max)(1.0f, m_zoom);
        const int halfSpanX = (std::max)(24,
            static_cast<int>(std::ceil(static_cast<float>(g_renderer.m_width) / (zoom * kGroundCullWidthFactor))) + kGroundCullMarginTiles);
        const int halfSpanY = (std::max)(24,
            static_cast<int>(std::ceil(static_cast<float>(g_renderer.m_height) / (zoom * kGroundCullHeightFactor))) + kGroundCullMarginTiles);
        minTileX = (std::max)(0, focusTileX - halfSpanX);
        maxTileX = (std::min)(m_width - 1, focusTileX + halfSpanX);
        minTileY = (std::max)(0, focusTileY - halfSpanY);
        maxTileY = (std::min)(m_height - 1, focusTileY + halfSpanY);
    }

    return {minTileX, maxTileX, minTileY, maxTileY, focusTileX, focusTileY};
}

struct ProjectedTile {
    int x, y;
    tlvertex3d corners[4];
    bool projected;
};

struct TerrainProjection {
    const C3dGround* owner = nullptr;
    bool reference = false;
    unsigned long long revision = 0;
    matrix camera{};
    TerrainRange range{};
    int width = 0, height = 0, offsetX = 0, offsetY = 0;
    float hpc = 0, vpc = 0;
    struct Band {
        std::vector<ProjectedTile> tiles;
        int missing = 0;
    } bands[2];

    bool matches(const C3dGround& ground, const matrix& view, const TerrainRange& r) const
    {
        return owner == &ground && reference == ro::scene::referenceCapture && revision == terrainRevision.load() &&
            width == g_renderer.m_width && height == g_renderer.m_height &&
            offsetX == g_renderer.m_xoffset && offsetY == g_renderer.m_yoffset &&
            hpc == g_renderer.m_hpc && vpc == g_renderer.m_vpc &&
            range.minTileX == r.minTileX && range.maxTileX == r.maxTileX &&
            range.minTileY == r.minTileY && range.maxTileY == r.maxTileY &&
            std::memcmp(&camera, &view, sizeof(matrix)) == 0;
    }
};

TerrainProjection& ProjectTerrain(const C3dGround& ground, const matrix& view,
                                  const TerrainRange& range, bool early)
{
    static thread_local TerrainProjection cache;
    if (cache.matches(ground, view, range)) return cache;
    const bool profile = DebugLogEnabled(DebugLogPerformance);
    const auto start = profile ? std::chrono::steady_clock::now() : std::chrono::steady_clock::time_point{};
    cache.owner = nullptr;
    cache.revision = terrainRevision.load();
    const bool reference = ro::scene::referenceCapture;
    cache.reference = reference;
    cache.camera = view;
    cache.range = range;
    cache.width = g_renderer.m_width;
    cache.height = g_renderer.m_height;
    cache.offsetX = g_renderer.m_xoffset;
    cache.offsetY = g_renderer.m_yoffset;
    cache.hpc = g_renderer.m_hpc;
    cache.vpc = g_renderer.m_vpc;
    const int left = range.minTileX, right = range.maxTileX;
    const int top = range.minTileY, bottom = range.maxTileY;
    // Workers read only immutable cells and projection parameters. No
    // renderer queues, lighting, water, textures or device calls here.
    const auto project = [&](TerrainProjection::Band& band, int first, int last) {
        for (int y = first; y < last; ++y) {
            const CGroundCell* previous = nullptr;
            for (int x = left; x <= right; ++x) {
                const auto* cell = ground.GetCell(x, y);
                if (!cell || !ground.GetSurface(cell->topSurfaceId)) {
                    ++band.missing;
                    continue;
                }
                const float x0 = cell->watervert[0].x, x1 = cell->watervert[1].x;
                const float z0 = cell->watervert[0].z, z1 = cell->watervert[2].z;
                const vector3d center{(x0+x1)*0.5f, cell->cullCenterY, (z0+z1)*0.5f};
                if (!IsWorldSphereVisible(center, cell->cullRadius, view)) continue;
                // Only join exact shared corners. Slopes with a height step
                // and gaps in the visible range still project independently.
                const bool adjacent = previous && band.tiles.back().x == x-1
                    && band.tiles.back().projected && !reference;
                const size_t index = band.tiles.size();
                auto& tile = band.tiles.emplace_back();
                tile.x = x;
                tile.y = y;
                tile.projected = true;
                for (int i = 0; i < 4; ++i) {
                    const vector3d point{i & 1 ? x1 : x0, cell->h[i], i & 2 ? z1 : z0};
                    if (adjacent && !(i & 1) && previous->h[i+1] == point.y
                        && previous->watervert[1].x == point.x && previous->watervert[i].z == point.z) {
                        tile.corners[i] = band.tiles[index-1].corners[i+1];
                        continue;
                    }
                    if (!ProjectPoint(g_renderer, view, point, &tile.corners[i])) {
                        tile.projected = false;
                        break;
                    }
                }
                previous = cell;
            }
        }
    };
    for (auto& band : cache.bands) {
        band.tiles.clear();
        band.missing = 0;
    }
    const int split = top + (bottom + 1 - top) / 2;
    std::future<void> worker;
    if (early && (right-left+1) * (bottom-top+1) >= 8192) {
        // Pass a pointer into this thread's cache, not the worker's TLS.
        worker = ro::WorkerPool::instance().trySubmit([&, second = &cache.bands[1]] {
            project(*second, split, bottom+1);
        });
    }
    const bool parallel = worker.valid();
    try {
        project(cache.bands[0], top, parallel ? split : bottom+1);
    } catch (...) {
        if (parallel) worker.wait();
        throw;
    }
    if (parallel) worker.get();
    cache.owner = &ground;
    if (profile) {
        static double totalMs = 0;
        static unsigned samples = 0, parallelCount = 0, beforeFence = 0;
        totalMs += std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now()-start).count();
        parallelCount += parallel;
        beforeFence += early;
        if (++samples == 120) {
            DbgLog("[GroundPrepPerf] scans=%u beforeFence=%u parallel=%u avg=%.3fms\n",
                   samples, beforeFence, parallelCount, totalMs / samples);
            samples = parallelCount = beforeFence = 0;
            totalMs = 0;
        }
    }
    return cache;
}
} // namespace

void PrepareGroundProjection(const C3dGround& ground, const matrix& view)
{
    if (ground.m_width > 0 && ground.m_height > 0 && !ground.m_cells.empty())
        ProjectTerrain(ground, view, GroundRange(ground), true);
}

void C3dGround::FlushGround(const matrix& viewMatrix)
{
    if (m_width <= 0 || m_height <= 0 || m_cells.empty()) {
        return;
    }

    const u32 waterNow = timeGetTime();
    if (waterZones.empty()) UpdateGroundWater(*this, waterNow);
    for (auto& zone : waterZones) UpdateGroundWater(zone, waterNow);
    const vector3d environment=ComputeGroundEnvDiff(m_ambientCol,m_diffuseCol);

    const auto range = GroundRange(*this);
    const int minTileX = range.minTileX, maxTileX = range.maxTileX;
    const int minTileY = range.minTileY, maxTileY = range.maxTileY;
    const int focusTileX = range.focusTileX, focusTileY = range.focusTileY;
    const auto& terrain = ProjectTerrain(*this, viewMatrix, range, false);
    const int scanWidth = (std::max)(0, maxTileX - minTileX + 1);
    const int scanHeight = (std::max)(0, maxTileY - minTileY + 1);
    g_renderer.m_vertBuffer.reserve(g_renderer.m_vertBuffer.size() + static_cast<size_t>(scanWidth) * static_cast<size_t>(scanHeight) * 4u);

    const int totalCells = scanWidth * scanHeight;
    int missingSurface = terrain.bands[0].missing + terrain.bands[1].missing;
    int submittedFaces = 0;
    int texturedFaces = 0;
    int clippedFaces = 0;
    int offscreenFaces = 0;
    int viewportFaces = 0;
    int oversizedFaces = 0;
    int submittedTopFaces = 0;
    int submittedFrontFaces = 0;
    int submittedRightFaces = 0;
    std::vector<unsigned char> viewportTextureFlags;
    if constexpr (kLogGround) viewportTextureFlags.resize(m_textureNames.size());
    std::vector<int> viewportTextureIds;
    bool capturedSample = false;
    tlvertex3d sampleVerts[4]{};
    const CGroundSurface* sampleSurfaceInfo = nullptr;
    static bool loggedSubmittedGroundTexture = false;

    auto submitSurface = [&](const CGroundSurface* surface, const vector3d* worldVerts, int* submittedCounter, const ProjectedTile& tile, int side = 0) {
        if (!surface) {
            ++missingSurface;
            return;
        }

        CTexture* diffuseTexture = surface->tex;
        if (kDebugGroundTestTexture) {
            diffuseTexture = GetDebugGroundTestTexture();
        }

        const bool useLightmap = ro::lighting::g_lightmapsEnabled && !kDebugGroundFlatColors && surface->lmtex != nullptr;
        RPLmQuadFace* lmFace = useLightmap ? g_renderer.BorrowLmQuadRP() : nullptr;
        RPFace* face = useLightmap ? nullptr : g_renderer.BorrowNullRP();
        tlvertex3d* verts = nullptr;
        lmtlvertex3d* lmVerts = nullptr;
        if (useLightmap) {
            lmVerts = lmFace->m_lmverts;
            lmFace->lmverts = lmFace->m_lmverts;
        } else {
            verts = g_renderer.BorrowVerts(4);
        }
        // Side faces share their upper edge with the tile. If the top was
        // clipped, project the side independently as before.
        bool visible = side || tile.projected;
        for (int i = 0; visible && i < 4; ++i) {
            tlvertex3d projected{};
            if (!side) projected = tile.corners[i];
            else if (tile.projected && i < 2 && !ro::scene::referenceCapture)
                projected = tile.corners[side == 1 ? i + 2 : 3 - 2*i];
            else if (!ProjectPoint(g_renderer, viewMatrix, worldVerts[i], &projected)) {
                visible = false;
                break;
            }

            tlvertex3d* dstVert = useLightmap ? &lmVerts[i].vert : &verts[i];
            *dstVert = projected;

            if (kDebugGroundFlatColors) {
                dstVert->color = DebugGroundColor(surface->textureId);
            } else {
                dstVert->color = ro::lighting::Tint(surface->cornerColor[i],environment);
            }
            if (kDebugGroundCanonicalUvs || kDebugGroundTestTexture) {
                static const float kCanonicalU[4] = { 0.0f, 1.0f, 0.0f, 1.0f };
                static const float kCanonicalV[4] = { 1.0f, 1.0f, 0.0f, 0.0f };
                dstVert->tu = kCanonicalU[i];
                dstVert->tv = kCanonicalV[i];
            } else {
                dstVert->tu = surface->vertex[i].uv.x;
                dstVert->tv = surface->vertex[i].uv.y;
            }

            if (useLightmap) {
                lmVerts[i].tu2 = surface->lmuv[i].x;
                lmVerts[i].tv2 = surface->lmuv[i].y;
            }
        }

        if (!visible) {
            ++clippedFaces;
            return;
        }

        ++submittedFaces;
        if (submittedCounter) {
            ++(*submittedCounter);
        }

        const tlvertex3d* boundsVerts = useLightmap ? &lmVerts[0].vert : verts;
        float minX = boundsVerts[0].x;
        float maxX = boundsVerts[0].x;
        float minY = boundsVerts[0].y;
        float maxY = boundsVerts[0].y;
        for (int i = 1; i < 4; ++i) {
            minX = (std::min)(minX, boundsVerts[i].x);
            maxX = (std::max)(maxX, boundsVerts[i].x);
            minY = (std::min)(minY, boundsVerts[i].y);
            maxY = (std::max)(maxY, boundsVerts[i].y);
        }

        const float faceWidth = maxX - minX;
        const float faceHeight = maxY - minY;
        if (faceWidth > static_cast<float>(g_renderer.m_width) * 2.0f
            || faceHeight > static_cast<float>(g_renderer.m_height) * 2.0f) {
            ++oversizedFaces;
            if (kRejectOversizedGroundFaces) {
                return;
            }
        }

        const bool intersectsViewport = maxX >= 0.0f
            && minX <= static_cast<float>(g_renderer.m_width)
            && maxY >= 0.0f
            && minY <= static_cast<float>(g_renderer.m_height);
        if (!intersectsViewport) {
            ++offscreenFaces;
            return;
        }

        ++viewportFaces;
        if constexpr (kLogGround) if (surface->textureId >= 0 && surface->textureId < static_cast<int>(viewportTextureFlags.size())
            && !viewportTextureFlags[static_cast<size_t>(surface->textureId)]) {
            viewportTextureFlags[static_cast<size_t>(surface->textureId)] = 1;
            viewportTextureIds.push_back(surface->textureId);
        }

        if constexpr (kLogGround) if (!capturedSample) {
            capturedSample = true;
            sampleSurfaceInfo = surface;
            for (int i = 0; i < 4; ++i) {
                sampleVerts[i] = boundsVerts[i];
            }
            if constexpr (kLogGround) if (!loggedSubmittedGroundTexture) {
                loggedSubmittedGroundTexture = true;
                DbgLog("[Ground] sample-submit textureId=%d tex=%p pdds=%p dummy=%d lm=%d lmTex=%p useLightmap=%d color=%08X\n",
                    surface->textureId,
                    static_cast<void*>(diffuseTexture),
                    diffuseTexture ? static_cast<void*>(diffuseTexture->m_pddsSurface) : nullptr,
                    diffuseTexture == &CTexMgr::s_dummy_texture ? 1 : 0,
                    surface->lightmapId,
                    static_cast<void*>(surface->lmtex),
                    useLightmap ? 1 : 0,
                    surface->color);
            }
        }

        if (useLightmap) {
            lmFace->primType = D3DPT_TRIANGLESTRIP;
            lmFace->numVerts = 4;
            lmFace->indices = nullptr;
            lmFace->numIndices = 0;
            lmFace->tex = diffuseTexture == &CTexMgr::s_dummy_texture ? nullptr : diffuseTexture;
            lmFace->tex2 = surface->lmtex;
            if (lmFace->tex) {
                ++texturedFaces;
            }
            g_renderer.AddLmRP(reinterpret_cast<RPLmFace*>(lmFace), 0x800);
        } else {
            face->primType = D3DPT_TRIANGLESTRIP;
            face->verts = verts;
            face->numVerts = 4;
            face->indices = nullptr;
            face->numIndices = 0;
            face->tex = kDebugGroundFlatColors ? nullptr : (diffuseTexture == &CTexMgr::s_dummy_texture ? nullptr : diffuseTexture);
            if (face->tex) {
                ++texturedFaces;
            }
            face->mtPreset = kDebugGroundFlatColors ? 2 : 0;
            face->srcAlphaMode = D3DBLEND_ONE;
            face->destAlphaMode = D3DBLEND_ZERO;
            g_renderer.AddRP(face, 0x800);
        }
    };

    // Liquids need a wider scan than terrain, especially with a zoomed-out
    // camera. Keep their visibility independent of the submerged ground and
    // missing top surfaces; SubmitWaterQuad checks actual liquid coverage.
    const int liquidMinX=focusTileX>=0?(std::max)(0,focusTileX-(focusTileX-minTileX)*kLiquidDrawDistanceScale):minTileX;
    const int liquidMaxX=focusTileX>=0?(std::min)(m_width-1,focusTileX+(maxTileX-focusTileX)*kLiquidDrawDistanceScale):maxTileX;
    const int liquidMinY=focusTileY>=0?(std::max)(0,focusTileY-(focusTileY-minTileY)*kLiquidDrawDistanceScale):minTileY;
    const int liquidMaxY=focusTileY>=0?(std::min)(m_height-1,focusTileY+(maxTileY-focusTileY)*kLiquidDrawDistanceScale):maxTileY;
    if(m_waterTex || !waterZones.empty())for(int y=liquidMinY;y<=liquidMaxY;++y) {
        const WaterSpan span = (ro::scene::referenceCapture || m_waterSpans.empty()) ? WaterSpan{liquidMinX, liquidMaxX} : m_waterSpans[y];
        const int right = (std::min)(liquidMaxX, span.last);
        for(int x=(std::max)(liquidMinX, span.first); x<=right; ++x) {
            if(const CGroundCell* cell=GetCell(x,y))SubmitWaterQuad(*this,viewMatrix,x,y,*cell);
        }
    }

    // Consume bands in the original row-major order. Side walls, water and
    // all material/lighting decisions remain on the rendering thread.
    for (const auto& band : terrain.bands) {
        for (const auto& tile : band.tiles) {
            const int x = tile.x, y = tile.y;
            const CGroundCell* cell = GetCell(x, y);
            submitSurface(GetSurface(cell->topSurfaceId), nullptr, &submittedTopFaces, tile);
            const float x0 = cell->watervert[0].x;
            const float x1 = cell->watervert[1].x;
            const float z0 = cell->watervert[0].z;
            const float z1 = cell->watervert[2].z;
            if (kSubmitGroundSideFaces && cell->frontSurfaceId >= 0 && y < m_height - 1) {
                const CGroundCell* frontNeighbor = GetCell(x, y + 1);
                const float frontH0 = frontNeighbor ? frontNeighbor->h[0] : cell->h[2];
                const float frontH1 = frontNeighbor ? frontNeighbor->h[1] : cell->h[3];
                const vector3d frontVerts[4] = {
                    vector3d{ x0, cell->h[2], z1 },
                    vector3d{ x1, cell->h[3], z1 },
                    vector3d{ x0, frontH0, z1 },
                    vector3d{ x1, frontH1, z1 },
                };
                submitSurface(GetSurface(cell->frontSurfaceId), frontVerts, &submittedFrontFaces, tile, 1);
            }

            if (kSubmitGroundSideFaces && cell->rightSurfaceId >= 0 && x < m_width - 1) {
                const CGroundCell* rightNeighbor = GetCell(x + 1, y);
                const float rightH0 = rightNeighbor ? rightNeighbor->h[0] : cell->h[1];
                const float rightH2 = rightNeighbor ? rightNeighbor->h[2] : cell->h[3];
                const vector3d rightVerts[4] = {
                    vector3d{ x1, cell->h[3], z1 },
                    vector3d{ x1, cell->h[1], z0 },
                    vector3d{ x1, rightH2, z1 },
                    vector3d{ x1, rightH0, z0 },
                };
                submitSurface(GetSurface(cell->rightSurfaceId), rightVerts, &submittedRightFaces, tile, 2);
            }
        }
    }

    static bool loggedGroundStats = false;
    if constexpr (kLogGround) if (!loggedGroundStats) {
        loggedGroundStats = true;
        DbgLog("[Ground] tiles=%d missing=%d clipped=%d offscreen=%d oversized=%d submitted=%d textured=%d top=%d front=%d right=%d size=%dx%d zoom=%.2f screen=%dx%d hpc=%.2f vpc=%.2f\n",
            totalCells,
            missingSurface,
            clippedFaces,
            offscreenFaces,
            oversizedFaces,
            submittedFaces,
            texturedFaces,
            submittedTopFaces,
            submittedFrontFaces,
            submittedRightFaces,
            m_width,
            m_height,
            m_zoom,
            g_renderer.m_width,
            g_renderer.m_height,
            g_renderer.m_hpc,
            g_renderer.m_vpc);
        DbgLog("[Ground] viewport-intersecting faces=%d\n", viewportFaces);
        DbgLog("[Ground] viewport-texture-ids=%d\n", static_cast<int>(viewportTextureIds.size()));
        const int viewportTextureLogCount = (std::min)(static_cast<int>(viewportTextureIds.size()), 12);
        for (int i = 0; i < viewportTextureLogCount; ++i) {
            const int textureId = viewportTextureIds[static_cast<size_t>(i)];
            const char* textureName = (textureId >= 0 && textureId < static_cast<int>(m_textureNames.size()))
                ? m_textureNames[static_cast<size_t>(textureId)].c_str()
                : "(out-of-range)";
            DbgLog("[Ground] viewport-texture[%d]=id:%d name='%s'\n", i, textureId, textureName);
        }

        if (g_world.m_player) {
            const int playerGroundX = GroundTileFromWorldX(g_world.m_player->m_pos.x, m_width, m_zoom);
            const int playerGroundY = GroundTileFromWorldZ(g_world.m_player->m_pos.z, m_height, m_zoom);
            DbgLog("[Ground] player-ground-cell=(%d,%d) player-world=(%.2f,%.2f,%.2f)\n",
                playerGroundX,
                playerGroundY,
                g_world.m_player->m_pos.x,
                g_world.m_player->m_pos.y,
                g_world.m_player->m_pos.z);

            tlvertex3d projectedPlayer{};
            if (ProjectPoint(g_renderer, viewMatrix, g_world.m_player->m_pos, &projectedPlayer)) {
                DbgLog("[Ground] player-projected=(%.1f,%.1f,z=%.3f,oow=%.6f)\n",
                    projectedPlayer.x,
                    projectedPlayer.y,
                    projectedPlayer.z,
                    projectedPlayer.oow);
            } else {
                DbgLog("[Ground] player-projected=clipped\n");
            }

            for (int sampleY = playerGroundY - 2; sampleY <= playerGroundY + 2; ++sampleY) {
                for (int sampleX = playerGroundX - 2; sampleX <= playerGroundX + 2; ++sampleX) {
                    const CGroundCell* sampleCell = GetCell(sampleX, sampleY);
                    if (!sampleCell || sampleCell->topSurfaceId < 0 || sampleCell->topSurfaceId >= m_numSurfaces) {
                        continue;
                    }

                    const CGroundSurface* sampleSurface = GetSurface(sampleCell->topSurfaceId);
                    if (!sampleSurface) {
                        continue;
                    }

                    const int textureId = sampleSurface->textureId;
                    const char* textureName = (textureId >= 0 && textureId < static_cast<int>(m_textureNames.size()))
                        ? m_textureNames[static_cast<size_t>(textureId)].c_str()
                        : "(out-of-range)";
                    DbgLog("[Ground] nearby-cell=(%d,%d) topSurface=%d textureId=%d name='%s'\n",
                        sampleX,
                        sampleY,
                        sampleCell->topSurfaceId,
                        textureId,
                        textureName);

                    const CTexture* sampleTexture = sampleSurface->tex;
                    const unsigned int texWidth = sampleTexture ? sampleTexture->m_w : 0;
                    const unsigned int texHeight = sampleTexture ? sampleTexture->m_h : 0;
                    const unsigned int updateWidth = sampleTexture ? sampleTexture->m_updateWidth : 0;
                    const unsigned int updateHeight = sampleTexture ? sampleTexture->m_updateHeight : 0;
                    DbgLog("[Ground] nearby-cell-uv=(%d,%d) texSize=%ux%u update=%ux%u uv=((%.6f,%.6f),(%.6f,%.6f),(%.6f,%.6f),(%.6f,%.6f))\n",
                        sampleX,
                        sampleY,
                        texWidth,
                        texHeight,
                        updateWidth,
                        updateHeight,
                        sampleSurface->vertex[0].uv.x, sampleSurface->vertex[0].uv.y,
                        sampleSurface->vertex[1].uv.x, sampleSurface->vertex[1].uv.y,
                        sampleSurface->vertex[2].uv.x, sampleSurface->vertex[2].uv.y,
                        sampleSurface->vertex[3].uv.x, sampleSurface->vertex[3].uv.y);
                }
            }
        } else {
            DbgLog("[Ground] player-ground-cell unavailable session-cell=(%d,%d)\n", g_session.m_playerPosX, g_session.m_playerPosY);
        }

        if (capturedSample) {
            DbgLog("[Ground] sample quad screen verts: (%.1f,%.1f,z=%.3f,oow=%.6f) (%.1f,%.1f,z=%.3f,oow=%.6f) (%.1f,%.1f,z=%.3f,oow=%.6f) (%.1f,%.1f,z=%.3f,oow=%.6f)\n",
                sampleVerts[0].x, sampleVerts[0].y, sampleVerts[0].z, sampleVerts[0].oow,
                sampleVerts[1].x, sampleVerts[1].y, sampleVerts[1].z, sampleVerts[1].oow,
                sampleVerts[2].x, sampleVerts[2].y, sampleVerts[2].z, sampleVerts[2].oow,
                sampleVerts[3].x, sampleVerts[3].y, sampleVerts[3].z, sampleVerts[3].oow);
            if (sampleSurfaceInfo) {
                const CTexture* sampleTexture = sampleSurfaceInfo->tex;
                const unsigned int texWidth = sampleTexture ? sampleTexture->m_w : 0;
                const unsigned int texHeight = sampleTexture ? sampleTexture->m_h : 0;
                const unsigned int updateWidth = sampleTexture ? sampleTexture->m_updateWidth : 0;
                const unsigned int updateHeight = sampleTexture ? sampleTexture->m_updateHeight : 0;
                DbgLog("[Ground] sample quad uv texSize=%ux%u update=%ux%u uv=((%.6f,%.6f),(%.6f,%.6f),(%.6f,%.6f),(%.6f,%.6f))\n",
                    texWidth,
                    texHeight,
                    updateWidth,
                    updateHeight,
                    sampleSurfaceInfo->vertex[0].uv.x, sampleSurfaceInfo->vertex[0].uv.y,
                    sampleSurfaceInfo->vertex[1].uv.x, sampleSurfaceInfo->vertex[1].uv.y,
                    sampleSurfaceInfo->vertex[2].uv.x, sampleSurfaceInfo->vertex[2].uv.y,
                    sampleSurfaceInfo->vertex[3].uv.x, sampleSurfaceInfo->vertex[3].uv.y);
            }
        }
    }
}

void CWorld::BeginMapTerrainLoad()
{
    m_attr = nullptr;
    m_mapCellTypes.clear();
    m_waitingForMapTerrain = true;
}

void CWorld::SetMapTerrain(C3dAttr* attr)
{
    if (!m_waitingForMapTerrain && m_attr == attr) {
        return;
    }
    m_attr = attr;
    if (!m_waitingForMapTerrain || !attr) {
        m_mapCellTypes.clear();
    } else {
        for (auto update = m_mapCellTypes.begin(); update != m_mapCellTypes.end();) {
            const auto [x, y] = update->first;
            const CAttrCell* cell = attr->GetCell(x, y);
            if (!cell || cell->flag == update->second) {
                update = m_mapCellTypes.erase(update);
            } else {
                ++update;
            }
        }
    }
    m_waitingForMapTerrain = false;
}

void CWorld::ApplyMapCellType(int x, int y, int type)
{
    if (x < 0 || y < 0 || type < 0 || type > 6) {
        return;
    }
    const std::pair<int, int> position{x, y};
    if (m_waitingForMapTerrain) {
        m_mapCellTypes.insert_or_assign(position, type);
        return;
    }
    const CAttrCell* cell = m_attr ? m_attr->GetCell(x, y) : nullptr;
    if (!cell) {
        return;
    }
    if (cell->flag == type) {
        m_mapCellTypes.erase(position);
    } else {
        m_mapCellTypes.insert_or_assign(position, type);
    }
}

int CWorld::GetMapCellType(int x, int y) const
{
    const CAttrCell* cell = m_attr ? m_attr->GetCell(x, y) : nullptr;
    if (!cell) {
        return 1;
    }
    const auto delta = m_mapCellTypes.find({x, y});
    return delta == m_mapCellTypes.end() ? cell->flag : delta->second;
}

bool CWorld::IsMapCellWalkable(int x, int y) const
{
    const int type = GetMapCellType(x, y);
    return type >= 0 && type <= 6 && type != 1 && type != 5;
}

CWorld::CWorld() 
    : m_curMode(nullptr), m_ground(nullptr), m_player(nullptr), m_attr(nullptr)
    , m_bgObjCount(0), m_bgObjThread(0), m_isPKZone(0), m_isSiegeMode(0)
    , m_isBattleFieldMode(0), m_isEventPVPMode(0)
    , m_bgLightDir{ 0.0f, 1.0f, 0.0f }, m_bgDiffuseCol{ 1.0f, 1.0f, 1.0f }, m_bgMaxDiffuseCol{ 1.0f, 1.0f, 1.0f }, m_bgAmbientCol{ 0.3f, 0.3f, 0.3f }, m_bgEnvDiffuseCol{ 1.0f, 1.0f, 1.0f }, m_isNightMode(false)
    , m_skyActor(nullptr), m_skyLoadAttempted(false)
    , m_billboardFrameZoom(0.0f)
    , m_billboardActorFingerprint(0)
    , m_billboardFrameCombinedKey(0)
    , m_billboardCachedCombinedKey(0)
    , m_billboardFrameCacheValid(false), m_billboardFrameCacheDirty(true)
    , m_lastRenderStats{}
    , m_Calculated(nullptr)
    , m_actorUpdateCursor(m_actorList.end())
    , m_actorUpdateActive(false)
{
}

CWorld::~CWorld()
{
    ClearSky();
    ClearFixedObjects();
    ClearBackgroundObjects();
    ClearGround();
}

void CWorld::ClearGround()
{
    delete m_ground;
    m_ground = nullptr;
    InvalidateBillboardFrameCache();
    ResetSceneGraph();
}

void CWorld::ClearBackgroundObjects()
{
    for (C3dActor* actor : m_bgObjList) {
        delete actor;
    }
    m_scenery = {};
    m_bgObjList.clear();
    m_backgroundGrid = {};
    m_bgObjCount = 0;
}

void CWorld::ClearSky()
{
    delete m_skyActor;
    m_skyActor = nullptr;
    m_skyLoadAttempted = false;
}

bool CWorld::EnsureSkyActor()
{
    if (m_skyActor) {
        return true;
    }
    if (m_skyLoadAttempted) {
        return false;
    }

    m_skyLoadAttempted = true;
    const std::string skyModelPath = ResolveDataPathWorld("skybox.rsm", ".rsm", {
        "",
        "data\\",
        "model\\",
        "data\\model\\"
    });
    if (skyModelPath.empty()) {
        DbgLog("[World] optional skybox model absent name='skybox.rsm'\n");
        return false;
    }

    C3dModelRes* modelRes = g_resMgr.GetAs<C3dModelRes>(skyModelPath.c_str());
    if (!modelRes) {
        DbgError("[World] skybox model load failed path='%s'\n", skyModelPath.c_str());
        return false;
    }

    C3dActor* skyActor = new C3dActor();
    if (!skyActor) {
        return false;
    }
    if (!skyActor->AssignModel(*modelRes)) {
        DbgError("[World] skybox assign failed path='%s'\n", skyModelPath.c_str());
        delete skyActor;
        return false;
    }

    skyActor->m_scale = vector3d{ kSkyboxActorScale, kSkyboxActorScale, kSkyboxActorScale };
    skyActor->m_animSpeed = kSkyboxAnimSpeed;
    skyActor->m_animType = 2; // Ref sky uses the looping C3dActor default.
    skyActor->m_forceDoubleSided = true;
    skyActor->SetFrame(0);
    skyActor->UpdateVertexColor(
        vector3d{ 0.0f, 1.0f, 0.0f },
        vector3d{ 1.0f, 1.0f, 1.0f },
        vector3d{ 1.0f, 1.0f, 1.0f });
    m_skyActor = skyActor;
    return true;
}

void CWorld::ClearFixedObjects(bool preserveAttachedActorEffects)
{
    std::list<CGameObject*> preservedObjects;

    // Skills are owned by m_gameObjectList; this list is only their lookup index.
    // Neither full teardown nor attached-effect preservation retains skills.
    // Drop the index before deleting objects so a later map/character cannot
    // expose freed skill actors to packet lookups or Qt speech-bubble queries.
    m_skillList.clear();

    for (CGameObject* object : m_gameObjectList) {
        if (!object) {
            continue;
        }

        if (preserveAttachedActorEffects) {
            if (CMsgEffect* msgEffect = dynamic_cast<CMsgEffect*>(object)) {
                if (msgEffect->m_masterActor && !msgEffect->m_removedFromOwner) {
                    preservedObjects.push_back(object);
                    continue;
                }
            }
        }

        delete object;
    }
    m_gameObjectList.swap(preservedObjects);

    for (CItem* item : m_itemList) {
        delete item;
    }
    m_itemList.clear();
}

void CWorld::NotifyActorDeleted(const CGameActor* actor)
{
    if (!actor) {
        return;
    }

    for (CGameObject* object : m_gameObjectList) {
        if (!object) {
            continue;
        }
        object->OnActorDeleted(actor);
    }
}

void CWorld::ResetSceneGraph()
{
    m_rootNode.ClearChildren();
    ResetNodeState(m_rootNode);
    m_rootNode.m_attr = m_attr;
    if (m_attr) {
        SetRect(&m_rootNode.m_attrArea, 0, 0, m_attr->m_width, m_attr->m_height);
    }
    m_Calculated = nullptr;
}

void CWorld::InvalidateBillboardFrameCache()
{
    m_billboardFrameEntries.clear();
    m_billboardFrameEntryByGid.clear();
    m_billboardFrameCacheValid = false;
    m_billboardFrameCacheDirty = true;
}

void CWorld::SyncBillboardFrameCacheKey(u64 viewSnapTag)
{
    u64 combined = 1469598103934665603ull;
    combined ^= viewSnapTag;
    combined *= 1099511628211ull;
    combined ^= m_billboardActorFingerprint;
    combined *= 1099511628211ull;
    m_billboardFrameCombinedKey = combined;
}

void CWorld::UpdateBillboardActorFingerprint()
{
    u64 h = 1469598103934665603ull;
    auto mix = [&h](u64 x) {
        h ^= x;
        h *= 1099511628211ull;
    };
    auto mixActor = [&](CGameActor* a) {
        if (!a || !a->m_isVisible) {
            return;
        }
        CPc* pc = dynamic_cast<CPc*>(a);
        if (!pc || IsPortalActorJob(pc->m_job)) {
            return;
        }
        // Match coarse billboard tagging: 0.5 * pos → ~2 world-unit buckets so
        // walking does not invalidate the cache every frame.
        mix(static_cast<u64>(static_cast<u32>(std::lround(a->m_pos.x * 0.5f))));
        mix(static_cast<u64>(static_cast<u32>(std::lround(a->m_pos.z * 0.5f))));
        mix(static_cast<u64>(a->m_gid));
        mix(static_cast<u64>(static_cast<u32>(a->m_isMoving)));
        mix(static_cast<u64>(static_cast<u32>(a->m_curAction)));
        const auto scaleFlags = a->m_BodyLight & 0x41C;
        if (scaleFlags) {
            mix(scaleFlags);
            mix((scaleFlags & 0x10) ? a->m_BodySin3 : 0);
            mix((scaleFlags & 0x400) ? a->m_BodySin4 : 0);
        }
    };
    for (CGameActor* actor : m_actorList) {
        if (actor && actor != m_player) {
            mixActor(actor);
        }
    }
    m_billboardActorFingerprint = h;
}

void CWorld::EnsureBillboardFrameCache(const matrix& viewMatrix, float cameraLongitude) const
{
    (void)cameraLongitude;
    const float zoom = m_ground ? m_ground->m_zoom : static_cast<float>(m_attr ? m_attr->m_zoom : 5);
    if (!m_billboardFrameCacheDirty
        && m_billboardFrameCacheValid
        && m_billboardFrameCombinedKey == m_billboardCachedCombinedKey
        && m_billboardFrameZoom == zoom) {
        return;
    }

    m_billboardFrameEntries.clear();
    m_billboardFrameEntryByGid.clear();
    m_billboardFrameEntries.reserve(m_actorList.size());
    const auto basis = CurrentBillboardBasis();

    auto enqueueActor = [&](CGameActor* actor) {
        if (!actor || !actor->m_isVisible) {
            return;
        }

        CPc* pc = dynamic_cast<CPc*>(actor);
        if (!pc || IsPortalActorJob(pc->m_job)) {
            return;
        }

        BillboardScreenEntry entry{};
        if (!BuildBillboardRenderEntry(pc, viewMatrix, cameraLongitude, zoom, &entry, true, true, basis)) {
            return;
        }

        m_billboardFrameEntries.push_back(entry);
    };

    for (CGameActor* actor : m_actorList) {
        if (!actor || actor == m_player) {
            continue;
        }
        enqueueActor(actor);
    }

    std::stable_sort(m_billboardFrameEntries.begin(), m_billboardFrameEntries.end(), CompareBillboardRenderEntry);
    m_billboardCachedCombinedKey = m_billboardFrameCombinedKey;
    m_billboardFrameZoom = zoom;
    m_billboardFrameCacheValid = true;
    m_billboardFrameCacheDirty = false;
}

const CWorld::BillboardScreenEntry* CWorld::FindBillboardFrameEntryByGid(u32 gid) const
{
    // Ordinary hover only needs reverse draw order. Allocate the GID
    // index on demand for callers that actually look up an entry.
    if (m_billboardFrameEntryByGid.empty()) {
        for (size_t index = 0; index < m_billboardFrameEntries.size(); ++index) {
            const BillboardScreenEntry& entry = m_billboardFrameEntries[index];
            if (entry.actor) {
                m_billboardFrameEntryByGid[entry.actor->m_gid] = index;
            }
        }
    }
    const auto it = m_billboardFrameEntryByGid.find(gid);
    if (it == m_billboardFrameEntryByGid.end()) {
        return nullptr;
    }
    const size_t index = it->second;
    if (index >= m_billboardFrameEntries.size()) {
        return nullptr;
    }
    return &m_billboardFrameEntries[index];
}

void CWorld::RebuildSceneGraph()
{
    ResetSceneGraph();

    if (!m_ground && !m_attr) {
        return;
    }

    float minY = 0.0f;
    float maxY = 0.0f;
    bool hasHeightRange = false;
    float zoom = 5.0f;
    int width = 0;
    int height = 0;

    if (m_ground) {
        zoom = m_ground->m_zoom;
        width = m_ground->m_width;
        height = m_ground->m_height;
        for (const CGroundCell& cell : m_ground->m_cells) {
            for (float cellHeight : cell.h) {
                if (!hasHeightRange) {
                    minY = maxY = cellHeight;
                    hasHeightRange = true;
                } else {
                    minY = (std::min)(minY, cellHeight);
                    maxY = (std::max)(maxY, cellHeight);
                }
            }
        }
    } else if (m_attr) {
        zoom = static_cast<float>(m_attr->m_zoom);
        width = m_attr->m_width;
        height = m_attr->m_height;
        ComputeHeightRangeFromAttr(*m_attr, &minY, &maxY);
        hasHeightRange = !m_attr->m_cells.empty();
    }

    if (!hasHeightRange) {
        minY = -10.0f;
        maxY = 10.0f;
    }

    const float halfWidth = width * zoom * 0.5f;
    const float halfDepth = height * zoom * 0.5f;
    m_rootNode.m_aabb.min = vector3d{ -halfWidth, minY, -halfDepth };
    m_rootNode.m_aabb.max = vector3d{ halfWidth, maxY, halfDepth };
    m_rootNode.Build(0, kSceneGraphMaxLevel);
    m_rootNode.InsertGround(m_ground, 0, kSceneGraphMaxLevel);
    m_rootNode.InsertAttr(m_attr, 0, kSceneGraphMaxLevel);
    for (CGameActor* actor : m_actorList) {
        if (actor) {
            m_rootNode.InsertActor(actor, actor->m_pos.x, actor->m_pos.z);
        }
    }
    m_Calculated = &m_rootNode;
}

void CWorld::UpdateCalculatedNodeForTile(int tileX, int tileY)
{
    if (!m_ground && !m_attr) {
        m_Calculated = nullptr;
        return;
    }

    const float zoom = m_ground ? m_ground->m_zoom : static_cast<float>(m_attr ? m_attr->m_zoom : 5);
    const int width = m_ground ? m_ground->m_width : (m_attr ? m_attr->m_width : 0);
    const int height = m_ground ? m_ground->m_height : (m_attr ? m_attr->m_height : 0);
    const float worldX = GroundCoordX(tileX, width, zoom) + zoom * 0.5f;
    const float worldZ = GroundCoordZ(tileY, height, zoom) + zoom * 0.5f;
    m_Calculated = m_rootNode.FindLeaf(worldX, worldZ);
}

void CWorld::RegisterActor(CGameActor* actor)
{
    if (!actor) {
        return;
    }

    if (std::find(m_actorList.begin(), m_actorList.end(), actor) == m_actorList.end()) {
        m_actorList.push_back(actor);
    }

    if (m_rootNode.m_child[0] || m_rootNode.m_child[1] || m_rootNode.m_child[2] || m_rootNode.m_child[3]) {
        m_rootNode.InsertActor(actor, actor->m_pos.x, actor->m_pos.z);
    }
    InvalidateBillboardFrameCache();
}

void CWorld::UnregisterActor(CGameActor* actor)
{
    if (!actor) {
        return;
    }

    m_rootNode.RemoveActor(actor);
    if (m_actorUpdateActive) {
        // UpdateActors() is walking m_actorList. If the cursor points at the
        // node we are about to erase (the actor after the one whose
        // ProcessState() triggered this), step past it so the loop resumes on
        // a live node.
        while (m_actorUpdateCursor != m_actorList.end() && *m_actorUpdateCursor == actor) {
            ++m_actorUpdateCursor;
        }
    }
    m_actorList.remove(actor);
    InvalidateBillboardFrameCache();
}

std::vector<CGameActor*>* CWorld::GetActorsAtWorldPos(float x, float z)
{
    if (!(m_rootNode.m_child[0] || m_rootNode.m_child[1] || m_rootNode.m_child[2] || m_rootNode.m_child[3])) {
        return &m_rootNode.m_actorList;
    }
    return m_rootNode.GetActorList(x, z);
}

const std::vector<CGameActor*>* CWorld::GetActorsAtWorldPos(float x, float z) const
{
    if (!(m_rootNode.m_child[0] || m_rootNode.m_child[1] || m_rootNode.m_child[2] || m_rootNode.m_child[3])) {
        return &m_rootNode.m_actorList;
    }
    return m_rootNode.GetActorList(x, z);
}

bool CWorld::BuildGroundFromGnd(const CGndRes& gnd,
    const vector3d& lightDir,
    const vector3d& diffuseCol,
    const vector3d& ambientCol,
    float waterLevel,
    int waterType,
    int waterAnimSpeed,
    int wavePitch,
    int waveSpeed,
    float waveHeight)
{
#if !RO_PLATFORM_WINDOWS
    ro::MapDirectoryCache directoryCache;
#endif
    ClearGround();
    m_bgLightDir = lightDir;
    m_bgDiffuseCol = diffuseCol;
    m_bgMaxDiffuseCol = diffuseCol;
    m_bgAmbientCol = ambientCol;

    C3dGround* ground = new C3dGround();
    if (!ground) {
        return false;
    }

    if (!ground->AssignGnd(gnd, lightDir, diffuseCol, ambientCol)) {
        delete ground;
        return false;
    }

    ground->m_attr = m_attr;
    const double lightingStart = WorldNowMs();
    ground->BuildActorLightIntensities();
    if (DebugLogEnabled(DebugLogPerformance))
        DbgAlways("[ActorLightingPerf] build=%.3fms\n", WorldNowMs() - lightingStart);
    if (!gnd.waterZones.empty()) {
        const auto& first = gnd.waterZones.front();
        waterLevel = first.level;
        waterType = first.type;
        waterAnimSpeed = first.cycle;
        wavePitch = int(first.pitch);
        waveSpeed = int(first.speed);
        waveHeight = first.height;
        if (gnd.waterZones.size() > 1) {
            ground->waterColumns = gnd.waterColumns;
            ground->waterRows = gnd.waterRows;
            for (const auto& src : gnd.waterZones) {
                auto& zone = ground->waterZones.emplace_back();
                zone.m_waterLevel = src.level;
                zone.m_waterType = zone.m_waterSet = src.type;
                zone.m_wavePitch = int(src.pitch);
                zone.m_waveSpeed = int(src.speed) % 360;
                zone.m_waveHeight = src.height;
                zone.m_texAnimCycle = (std::max)(1, src.cycle);
            }
        }
    }
    ground->SetWaterInfo(waterLevel, waterType, waterAnimSpeed, wavePitch, waveSpeed, waveHeight);
    m_ground = ground;
    DbgLog("[World] applied map lighting dir=(%.3f,%.3f,%.3f) diffuse=(%.3f,%.3f,%.3f) ambient=(%.3f,%.3f,%.3f) waterLevel=%.2f waterType=%d\n",
        lightDir.x,
        lightDir.y,
        lightDir.z,
        diffuseCol.x,
        diffuseCol.y,
        diffuseCol.z,
        ambientCol.x,
        ambientCol.y,
        ambientCol.z,
        waterLevel,
        waterType);

    RebuildSceneGraph();
    return true;
}

void WarmMapEnvironment(const C3dGround& ground, int weatherEffect)
{
    // Do not call UpdateGroundWater or the cloud emitter here. Those
    // advance the simulation clock and random sequence respectively.
    std::vector<std::string> names;
    const auto water = ResolveWaterTexturePath(ground.m_waterSet, 0);
    if (!water.empty()) names.push_back(water);
    if (weatherEffect) {
        const auto& weather = MapWeatherTextures(weatherEffect == 515);
        names.insert(names.end(), weather.begin(), weather.end());
    }
    std::vector<size_t> order;
    for (size_t i = 0; i < names.size(); ++i) order.push_back(i);
    std::vector<CTexture*> textures(names.size());
    BindMapTextures(names, order, textures, false);
}

static std::string ResolveMapModel(const char* name)
{
    // Cache the ordered search, not file existence. Loose overrides may
    // appear or disappear between warps, including ahead of an alias.
    static const std::vector<std::string> prefixes = {"", "data\\", "model\\", "data\\model\\"};
    struct Search {
        std::vector<std::string> paths;
        std::string archiveFallback;
    };
    static std::map<std::string, Search> searches;
    if (!name || !*name) return {};
    if (searches.size() >= 8192) searches.clear();
    auto [it, inserted] = searches.try_emplace(name);
    auto& search = it->second;
    if (inserted) {
        const auto normalized = NormalizeSlashPath(name);
        const auto add = [&](const std::string& path) {
            if (std::find(search.paths.begin(), search.paths.end(), path) == search.paths.end())
                search.paths.push_back(path);
        };
        for (const auto& prefix : prefixes) {
            const auto candidate = NormalizeSlashPath(prefix + normalized);
            add(candidate);
            const auto alias = NormalizeSlashPath(ResolveAliasNameWorld(candidate));
            if (!alias.empty())
                for (const auto& base : prefixes) add(NormalizeSlashPath(base + alias));
        }
    }
    for (const auto& path : search.paths)
        if (g_fileMgr.IsDataExist(path.c_str())) return path;
    // Keep the original fuzzy lookup and its exact precedence for unusual names.
    if (search.archiveFallback.empty())
        search.archiveFallback = ResolveDataPathWorld(name,
            std::strlen(name) >= 5 && !_stricmp(name + std::strlen(name) - 5, ".rsm2") ? "rsm2" : "rsm", prefixes);
    return search.archiveFallback;
}

void StageFirstMapModels(const C3dWorldRes& world, AssetReadAhead& batch)
{
    std::set<std::string> seen;
    for (const auto* info : world.m_3dActors) {
        if (!info || !*info->modelName || !seen.emplace(info->modelName).second) continue;
        const auto path = ResolveMapModel(info->modelName);
        if (!path.empty() && !g_resMgr.IsLoaded(path.c_str())) batch.request(path);
        if (seen.size() == AssetReadAhead::capacity) break;
    }
}

bool CWorld::BuildBackgroundObjects(const C3dWorldRes& worldRes,
    const vector3d& lightDir,
    const vector3d& diffuseCol,
    const vector3d& ambientCol)
{
    return AppendBackgroundObjects(
        worldRes,
        0,
        static_cast<size_t>(-1),
        lightDir,
        diffuseCol,
        ambientCol,
        nullptr,
        true);
}

// A single loading transition owns the binding vectors until the last
// upload. No thread-local file lookup scope survives a return to the UI.
struct BackgroundBuild {
    struct ModelBinding {
        C3dModelRes* model = nullptr;
        std::map<std::string, const C3dNodeRes*> roots;
        std::vector<bool> requested;
        std::vector<CTexture*> textures;
    };
    struct Instance {
        std::unique_ptr<C3dActor> actor;
        const C3dNodeRes* root;
        const ModelBinding* binding;
    };
    const unsigned long long generation = g_resMgr.UnloadGeneration();
    std::map<std::string, std::string> modelPaths;
    std::map<std::string, ModelBinding> bindings;
    std::vector<Instance> instances;
#if !RO_PLATFORM_WINDOWS
    ro::MapDirectoryCache::Snapshot directories;
#endif
    double pathsMs = 0, resourcesMs = 0, materialsMs = 0, elapsedMs = 0;
    // Destroy the queue first on cancellation. Its destructor joins workers
    // without publishing textures into a discarded world.
    MapTextureQueue jobs{true};
};

bool CWorld::AppendBackgroundObjects(const C3dWorldRes& worldRes,
    size_t startIndex,
    size_t maxActors,
    const vector3d& lightDir,
    const vector3d& diffuseCol,
    const vector3d& ambientCol,
    size_t* outNextIndex,
    bool clearExisting,
    std::shared_ptr<BackgroundBuild>* progress)
{
    // Keep ownership local until a complete slice can be resumed.
    std::shared_ptr<BackgroundBuild> owner;
    if (progress) owner = std::move(*progress);
    if (progress && (!owner || owner->generation != g_resMgr.UnloadGeneration())) {
        // Borrowed model and bitmap pointers expired between frames.
        startIndex = 0;
        clearExisting = true;
    }
    if (!owner || clearExisting) owner = std::make_shared<BackgroundBuild>();
    auto& build = *owner;
#if !RO_PLATFORM_WINDOWS
    ro::MapDirectoryCache directoryCache(&build.directories);
#endif
    if (clearExisting) {
        ClearBackgroundObjects();
        build.instances.reserve(worldRes.m_3dActors.size());
    }

    m_bgLightDir = lightDir;
    m_bgDiffuseCol = diffuseCol;
    m_bgMaxDiffuseCol = diffuseCol;
    m_bgAmbientCol = ambientCol;

    using Clock = std::chrono::steady_clock;
    const bool profile = DebugLogEnabled(DebugLogPerformance);
    const auto started = Clock::now();
    auto last = started;
    auto& pathsMs = build.pathsMs;
    auto& resourcesMs = build.resourcesMs;
    auto& materialsMs = build.materialsMs;
    double assignMs = 0, lightingMs = 0;
    const auto mark = [&](double& ms) {
        if (!profile) return;
        const auto now = Clock::now();
        ms += std::chrono::duration<double, std::milli>(now - last).count();
        last = now;
    };
    std::map<std::string, bool> unresolvedModelNames;
    std::map<std::string, bool> failedModelLoads;

    auto& modelPaths = build.modelPaths;
    std::vector<const std::string*> orderedModels;
    std::set<const std::string*> seenModels;
    size_t index = 0;
    for (const auto* actorInfo : worldRes.m_3dActors) {
        if (index++ < startIndex) continue;
        if (index - startIndex > maxActors) break;
        if (!actorInfo || !actorInfo->modelName[0]) continue;
        auto [it, inserted] = modelPaths.try_emplace(actorInfo->modelName);
        if (inserted) it->second = ResolveMapModel(actorInfo->modelName);
        if (!seenModels.insert(&it->second).second || build.bindings.count(it->second)) continue;
        if (!it->second.empty()) orderedModels.push_back(&it->second);
    }
    mark(pathsMs);
    auto& bindings = build.bindings;
    auto& instances = build.instances;
    TextureReadWindow materialQueue(true, build.jobs);
    AssetReadAhead models;
    size_t nextModel = 0, queuedModels = 0;
    size_t actorIndex = 0;
    size_t processed = 0;
    for (const C3dWorldRes::actorInfo* actorInfo : worldRes.m_3dActors) {
        if (actorIndex < startIndex) {
            ++actorIndex;
            continue;
        }
        // Dense models can require dozens of new upload jobs in a single
        // actor. Yield between actors while keeping each binding intact.
        if (processed >= maxActors || (outNextIndex && materialQueue.coldCount() >= 20)) {
            break;
        }

        ++processed;
        ++actorIndex;

        if (!actorInfo || !actorInfo->modelName[0]) {
            continue;
        }

        const auto& modelPath = modelPaths.at(actorInfo->modelName);
        const bool firstUse = nextModel < orderedModels.size() && orderedModels[nextModel] == &modelPath;
        if (firstUse) {
            const auto end = (std::min)(nextModel + AssetReadAhead::capacity, orderedModels.size());
            while (queuedModels < end) {
                const auto& path = *orderedModels[queuedModels++];
                if (!g_resMgr.IsLoaded(path.c_str())) models.request(path);
            }
            ++nextModel;
        }
        if (modelPath.empty()) {
            if (unresolvedModelNames.emplace(actorInfo->modelName, true).second) {
                DbgError("[World] background object model unresolved raw='%s' name='%s'\n", actorInfo->modelName, actorInfo->name);
            }
            continue;
        }

        if (failedModelLoads.find(modelPath) != failedModelLoads.end()) {
            continue;
        }

        auto& binding = bindings[modelPath];
        if (!binding.model) {
            binding.model = g_resMgr.GetAs<C3dModelRes>(modelPath.c_str());
            if (!binding.model) {
                if (failedModelLoads.emplace(modelPath, true).second) {
                    DbgError("[World] background object model load failed raw='%s' resolved='%s'\n", actorInfo->modelName, modelPath.c_str());
                }
                continue;
            }
            binding.textures.resize(binding.model->m_materialNames.size());
            binding.requested.resize(binding.textures.size());
        } else {
            binding.model->m_timeStamp = GetTickCount();
        }

        const auto& model = *binding.model;
        auto [rootIt, newRoot] = binding.roots.try_emplace(actorInfo->nodeName, nullptr);
        if (newRoot) {
            rootIt->second = model.m_rsm2 ? model.m_objectList.front() : model.FindNode(actorInfo->nodeName);
            if (!rootIt->second && !model.m_objectList.empty()) rootIt->second = model.m_objectList.front();
            if (!rootIt->second && !model.m_objectList.empty() && !model.m_rootObjList.empty())
                rootIt->second = model.FindNode(model.m_rootObjList.front().c_str());
        }
        const auto* root = rootIt->second;
        if (!root) {
            if (newRoot) DbgError("[World] background object root missing model='%s' node='%s'\n", modelPath.c_str(), actorInfo->nodeName);
            continue;
        }
        mark(resourcesMs);
        if (newRoot) {
            // Visit only slots actually used by this subtree. A different
            // named root may add slots to an already bound model.
            std::vector<size_t> materialSlots;
            auto& seen = binding.requested;
            const auto collect = [&](auto&& visit, const C3dNodeRes& node) -> void {
                for (int slot : node.textureIndices) {
                    if (slot < 0 || static_cast<size_t>(slot) >= seen.size()
                        || seen[slot] || binding.textures[slot]) continue;
                    seen[slot] = true;
                    materialSlots.push_back(slot);
                }
                for (const auto* child : node.child) if (child) visit(visit, *child);
            };
            collect(collect, *root);
            for (size_t slot : materialSlots)
                materialQueue.add(model.m_materialNames[slot], binding.textures[slot]);
        }
        mark(materialsMs);
        instances.push_back({std::make_unique<C3dActor>(), root, &binding});
        auto* actor = instances.back().actor.get();
        actor->m_animSpeed = actorInfo->animSpeed != 0.0f ? actorInfo->animSpeed * (model.m_rsm2 ? 1.0f : 1.0f / 3.0f) : 0.0f;
        actor->m_animType = actorInfo->animType;
        actor->m_pos = actorInfo->pos;
        actor->m_rot = actorInfo->rot;
        actor->m_scale = actorInfo->scale;
        actor->m_blockType = actorInfo->blockType;
        actor->m_isHideCheck = 0;
        actor->m_isMatrixNeedUpdate = 1;
        actor->m_debugModelPath = modelPath;
        actor->m_debugNodeName = actorInfo->nodeName;

        std::strncpy(actor->m_name, actorInfo->name, sizeof(actor->m_name) - 1);
        actor->m_name[sizeof(actor->m_name) - 1] = '\0';
    }
    mark(resourcesMs);
    materialQueue.submit();
    if (progress && actorIndex < worldRes.m_3dActors.size()) {
        mark(materialsMs);
        build.elapsedMs += std::chrono::duration<double, std::milli>(Clock::now() - started).count();
        // Keep the bounded filter window busy while the loading UI draws.
        // Publish the completed instances together in original actor order.
        if (outNextIndex) *outNextIndex = actorIndex;
        *progress = std::move(owner);
        return true;
    }
    build.jobs.finish();
    mark(materialsMs);

    // Every instance owns its nodes, transforms and face colors. Workers
    // only read immutable meshes, texture handles and the finished terrain.
    // Join before publishing any pointers to the scene or its spatial grid.
    auto& pool = ro::WorkerPool::instance();
    const int count = static_cast<int>(instances.size());
    pool.rows(count, 64, [&](int first, int end) {
        for (int i = first; i < end; ++i) {
            auto& item = instances[i];
            if (!item.actor->AssignModel(*item.root, *item.binding->model, &item.binding->textures))
                item.actor.reset();
        }
    });
    mark(assignMs);
    pool.rows(count, 64, [&](int first, int end) {
        for (int i = first; i < end; ++i) {
            auto& actor = instances[i].actor;
            if (actor) actor->UpdateVertexColor(m_bgLightDir, m_bgDiffuseCol, m_bgAmbientCol);
        }
    });
    mark(lightingMs);
    m_bgObjList.reserve(m_bgObjList.size() + instances.size());
    for (auto& item : instances) {
        auto* actor = item.actor.release();
        if (!actor) {
            DbgError("[World] background object assignment failed node='%s'\n", item.root->name.c_str());
            continue;
        }
        m_scenery.valid = false;
        m_bgObjList.push_back(actor);
        m_backgroundGrid.add(actor->m_pos.x, actor->m_pos.y, actor->m_pos.z,
            (std::max)(1.0f, actor->m_boundRadius * (std::max)(1.0f, MaxBackgroundActorScale(*actor))),
            actor->m_animType != 0);
    }

    if (profile) {
        DbgAlways("[MapBuildPerf] objects=%zu models=%zu paths=%.3fms resources=%.3fms materials=%.3fms assign=%.3fms lighting=%.3fms total=%.3fms\n",
            instances.size(), bindings.size(), pathsMs, resourcesMs, materialsMs, assignMs, lightingMs,
            build.elapsedMs + std::chrono::duration<double, std::milli>(Clock::now() - started).count());
    }
    m_bgObjCount = static_cast<int>(m_bgObjList.size());
    if (outNextIndex) {
        *outNextIndex = actorIndex;
    }
    return true;
}

bool CWorld::BuildFixedEffects(const C3dWorldRes& worldRes)
{
    return AppendFixedEffects(worldRes, 0, static_cast<size_t>(-1), nullptr, true);
}

bool CWorld::AppendFixedEffects(const C3dWorldRes& worldRes,
    size_t startIndex,
    size_t maxEffects,
    size_t* outNextIndex,
    bool clearExisting)
{
    if (clearExisting) {
        ClearFixedObjects(true);
    }

    size_t effectIndex = 0;
    size_t processed = 0;
    const auto emitters = effecttool::load(worldRes);
    if (clearExisting) particles = {};
    if (clearExisting && g_session.m_isEffectOn && !emitters.empty()) {
        // Stage unique images during loading, before the first world draw.
        // Keep the normal texture mode and a bounded read-ahead window.
        std::set<std::string> names;
        for (const auto& entry : emitters) names.insert(entry.second.texture);
        for (auto first = names.begin(); first != names.end();) {
            AssetReadAhead reads;
            auto last = first;
            for (size_t i = 0; i < AssetReadAhead::capacity && last != names.end(); ++i, ++last) {
                const auto key = "@ck:" + *last;
                if (g_texMgr.m_texTable.count(key.c_str()) || g_texMgr.m_missingTexTable.count(key)) continue;
                const auto path = ResolveTexturePath(last->c_str());
                if (!path.empty() && !g_resMgr.IsLoaded(path.c_str())) reads.request(path);
            }
            for (; first != last; ++first) g_texMgr.GetTexture(first->c_str(),false);
        }
    }
    size_t requested = 0, attached = 0;
    for (const C3dWorldRes::effectSrcInfo* effectInfo : worldRes.m_particles) {
        if (effectIndex < startIndex) {
            ++effectIndex;
            continue;
        }
        if (processed >= maxEffects) {
            break;
        }

        ++processed;
        ++effectIndex;

        if (!effectInfo) {
            continue;
        }

        if (effectInfo->type == effecttool::effectId) {
            ++requested;
            const auto entry = emitters.find(effectInfo);
            if (entry != emitters.end()) {
                m_gameObjectList.push_back(new CFixedWorldEffect(*effectInfo,&entry->second));
                ++attached;
            }
            continue;
        }

        CFixedWorldEffect* effect = new CFixedWorldEffect(*effectInfo);
        if (!effect) {
            return false;
        }

        m_gameObjectList.push_back(effect);
        DbgLog("[WorldEffect] spawn name='%s' type=%d emit=%.3f pos=(%.2f,%.2f,%.2f) param=(%.2f,%.2f,%.2f,%.2f)\n",
            effectInfo->name,
            effectInfo->type,
            effectInfo->emitSpeed,
            effectInfo->pos.x,
            effectInfo->pos.y,
            effectInfo->pos.z,
            effectInfo->param[0],
            effectInfo->param[1],
            effectInfo->param[2],
            effectInfo->param[3]);
    }

    if (requested) {
        DbgLog("[WorldEffect] map='%s' EffectTool attached=%zu requested=%zu\n",
            worldRes.m_gndFile.c_str(), attached, requested);
    }
    if (outNextIndex) {
        *outNextIndex = effectIndex;
    }
    return true;
}

void CWorld::UpdateGameObjects()
{
    for (auto it = m_gameObjectList.begin(); it != m_gameObjectList.end(); ) {
        CGameObject* object = *it;
        if (!object || object->OnProcess() == 0) {
            if (CSkill* skill = dynamic_cast<CSkill*>(object)) {
                m_skillList.remove(skill);
            }
            delete object;
            it = m_gameObjectList.erase(it);
            continue;
        }
        ++it;
    }
}

CGameActor* CWorld::GetGameActorByAID(u32 aid) const
{
    for (CGameActor* actor : m_actorList) {
        if (actor && actor->m_gid == aid) {
            return actor;
        }
    }
    return nullptr;
}

CSkill* CWorld::GetSkillByAID(u32 aid)
{
    for (CSkill* skill : m_skillList) {
        if (skill != nullptr && skill->m_aid == aid) {
            return skill;
        }
    }
    return nullptr;
}

bool CWorld::RemoveGameObject(CGameObject* object)
{
    if (!object) {
        return false;
    }

    const auto it = std::find(m_gameObjectList.begin(), m_gameObjectList.end(), object);
    if (it == m_gameObjectList.end()) {
        return false;
    }

    if (CSkill* skill = dynamic_cast<CSkill*>(object)) {
        m_skillList.remove(skill);
    }
    m_gameObjectList.erase(it);
    delete object;
    return true;
}

CSkill* CWorld::MakeSkill(int job, int cellX, int cellY)
{
    u32 aid = 199;
    for (const CSkill* skill : m_skillList) {
        if (skill != nullptr && skill->m_aid > aid) {
            aid = skill->m_aid;
        }
    }

    CSkill* skill = new CSkill();
    m_gameObjectList.push_back(skill);
    m_skillList.push_back(skill);
    SkillStandEntry entry;
    entry.job = job;
    entry.aid = aid + 1;
    entry.cellX = cellX;
    entry.cellY = cellY;
    entry.isVisible = 1;
    entry.creatorAid = 1;
    skill->SendMsg(skill, 45, reinterpret_cast<msgparam_t>(&entry), 0, 0);
    return skill;
}

bool CWorld::RemoveSkill(u32 aid)
{
    CSkill* skill = nullptr;
    for (auto it = m_skillList.begin(); it != m_skillList.end(); ++it) {
        if (*it != nullptr && (*it)->m_aid == aid) {
            skill = *it;
            m_skillList.erase(it);
            break;
        }
    }
    if (skill == nullptr) {
        return false;
    }
    m_gameObjectList.remove(skill);
    delete skill;
    return true;
}

bool CWorld::RemoveSkillByJob(int job)
{
    CSkill* skill = nullptr;
    for (auto it = m_skillList.begin(); it != m_skillList.end(); ++it) {
        if (*it != nullptr && (*it)->m_job == job) {
            skill = *it;
            m_skillList.erase(it);
            break;
        }
    }
    if (skill == nullptr) {
        return false;
    }
    m_gameObjectList.remove(skill);
    delete skill;
    return true;
}

void CWorld::RenderGameObjects(const matrix& viewMatrix, u32* outRenderedObjects, u32* outRenderedFixedEffects) const
{
    u32 renderedObjects = 0;
    u32 renderedFixedEffects = 0;
    const double renderStartMs = WorldNowMs();
    for (CGameObject* object : m_gameObjectList) {
        if (!object) {
            continue;
        }
        if (!ShouldRenderGameObject(*object, viewMatrix)) {
            continue;
        }
        renderedObjects += 1;
        if (dynamic_cast<CFixedWorldEffect*>(object)) {
            renderedFixedEffects += 1;
        }
        object->Render(const_cast<matrix*>(&viewMatrix));
    }
    if (outRenderedObjects) {
        *outRenderedObjects = renderedObjects;
    }
    if (outRenderedFixedEffects) {
        *outRenderedFixedEffects = renderedFixedEffects;
    }
    m_lastRenderStats.gameObjectRenderMs = WorldNowMs() - renderStartMs;
    if (++particles.frames >= 120) {
        if (particles.emitters)
            DbgLog("[ParticlePerf] avg emitters=%.1f slots=%.1f submitted=%.1f cpu=%.3fms\n",
                particles.emitters/120., particles.candidates/120., particles.drawn/120., particles.ms/120.);
        particles = {};
    }
}

void CWorld::UpdateBackgroundObjects(const matrix* viewMatrix)
{
    static u32 s_backgroundUpdateFrame = 0;
    static u64 s_profileFrames = 0;
    static u64 s_animatedActors = 0;
    static u64 s_animatedUpdated = 0;
    static u64 s_animatedSkipped = 0;
    static u64 s_staticRelit = 0;
    ++s_backgroundUpdateFrame;
    const u32 animationNow = timeGetTime();

    const vector3d* focusPos = m_player ? &m_player->m_pos : nullptr;
    for (size_t index = 0; index < m_bgObjList.size(); ++index) {
        C3dActor* actor = m_bgObjList[index];
        if (!actor) {
            continue;
        }

        if (actor->m_animType != 0) {
            s_animatedActors += 1;
            actor->m_animationClock.start(animationNow);
            const u32 updateInterval = ResolveBackgroundActorUpdateInterval(*actor, focusPos, viewMatrix);
            if (updateInterval > 1 && ((s_backgroundUpdateFrame + static_cast<u32>(index)) % updateInterval) != 0) {
                s_animatedSkipped += 1;
                continue;
            }
            if (!actor->AdvanceFrame(animationNow) && !actor->m_isMatrixNeedUpdate) continue;
            actor->UpdateVertexColor(m_bgLightDir, m_bgDiffuseCol, m_bgAmbientCol);
            s_animatedUpdated += 1;
        } else if (actor->m_isMatrixNeedUpdate) {
            actor->UpdateVertexColor(m_bgLightDir, m_bgDiffuseCol, m_bgAmbientCol);
            s_staticRelit += 1;
        }
    }

    s_profileFrames += 1;
    if ((s_profileFrames % 120u) == 0) {
        s_animatedActors = 0;
        s_animatedUpdated = 0;
        s_animatedSkipped = 0;
        s_staticRelit = 0;
    }
}

void CWorld::UpdateActors()
{
    UpdateNightLighting();
    UpdateGameObjects();
    BeginEffectStateLogicStep();

    if (!m_itemList.empty()) {
        // Keep a rolling three-pair window for dense drops. Nested reads
        // consume packet-stage jobs first, never processing items out of order.
        AssetReadAhead drops;
        auto it = m_itemList.begin();
        // In steady state visit each resident item just once.
        for (; it != m_itemList.end(); ++it) {
            CItem* item = *it;
            if (!item) continue;
            if (!item->m_actRes || !item->m_sprRes || item->m_resourceGeneration != g_resMgr.UnloadGeneration())
                break;
            item->OnProcess();
        }
        auto next = it;
        for (; it != m_itemList.end(); ++it) {
            CItem* item = *it;
            while (next != m_itemList.end() && AssetReadAhead::hasPairCapacity()) {
                auto* upcoming = *next++;
                if (upcoming) upcoming->StageGroundSpriteFiles();
            }
            if (item) item->OnProcess();
        }
    }

    if (m_player) {
        m_player->ProcessState();
    }

    // UnRegisterPos() only drops the cell map entry. Actual deletion still
    // calls UnregisterActor(), which removes this list node. Keep the next
    // node in a member cursor so that removal cannot walk a freed node.
    m_actorUpdateActive = true;
    for (auto it = m_actorList.begin(); it != m_actorList.end(); ) {
        CGameActor* actor = *it;
        m_actorUpdateCursor = std::next(it);
        if (actor) {
            actor->ProcessState();
        }
        it = m_actorUpdateCursor;
    }
    m_actorUpdateActive = false;
    m_actorUpdateCursor = m_actorList.end();

    UpdateBillboardActorFingerprint();
}

void CWorld::SetNightMode(bool enabled)
{
    m_isNightMode = enabled;
}

void CWorld::UpdateNightLighting()
{
    const int ticks = ro::animation::actorTicks < 0 ? 1 : ro::animation::actorTicks;
    const auto advance = [&](float& channel, float daylight) {
        const float amount = ticks * 0.005f;
        const float ceiling = (std::min)(1.0f, daylight);
        if (m_isNightMode && channel > 0.5f)
            channel = (std::max)(0.5f, channel - amount);
        else if (!m_isNightMode && channel < ceiling)
            channel = (std::min)(ceiling, channel + amount);
    };
    advance(m_bgDiffuseCol.x, m_bgMaxDiffuseCol.x);
    advance(m_bgDiffuseCol.y, m_bgMaxDiffuseCol.y);

    m_bgEnvDiffuseCol.x = 1.0f - (1.0f - m_bgAmbientCol.x) * (1.0f - m_bgDiffuseCol.x);
    m_bgEnvDiffuseCol.y = 1.0f - (1.0f - m_bgAmbientCol.y) * (1.0f - m_bgDiffuseCol.y);
    m_bgEnvDiffuseCol.z = 1.0f - (1.0f - m_bgAmbientCol.z) * (1.0f - m_bgDiffuseCol.z);
    if (m_ground) {
        m_ground->m_diffuseCol = m_bgDiffuseCol;
    }
    vector3d lightDir = m_bgLightDir;
    vector3d diffuse = m_bgDiffuseCol;
    vector3d ambient = m_bgAmbientCol;
    g_renderer.SetLight(&lightDir, &diffuse, &ambient);
}

static float TitlePixelRatio(const tlvertex3d& point)
{
    const float average = g_renderer.m_height * 0.0017447917f;
    return average > 0 ? point.oow * g_renderer.m_hpc * 0.14285715f / average : 1.0f;
}

bool worldBubble::ProjectTip(const matrix& view, const CGameActor& actor, int& x, int& y)
{
    tlvertex3d point{};
    if (!actor.m_isVisible || !ProjectPoint(g_renderer, view, actor.m_pos, &point)) return false;
    x = static_cast<int>(point.x);
    y = TipY(static_cast<int>(point.y), TitlePixelRatio(point));
    return true;
}

void CWorld::ProcessActorChatRoomTitles(const matrix& viewMatrix)
{
    if(!m_player && m_actorList.empty())return;
    const auto update=[&](CGameActor* actor){
        if(!actor)return;
        tlvertex3d point{};
        if(!actor->m_isVisible || !ProjectPoint(g_renderer,viewMatrix,actor->m_pos,&point)){
            if(actor->m_chatTitle)actor->m_chatTitle->SetShow(0);return;
        }
        actor->m_lastTlvertX=static_cast<int>(point.x);actor->m_lastTlvertY=static_cast<int>(point.y);
        actor->m_lastPixelRatio = TitlePixelRatio(point);
        if(!actor->m_chatTitle)return;
        actor->m_chatTitle->PositionAboveOwner();
        actor->m_chatTitle->SetShow(1);
    };
    update(m_player);for(auto* actor:m_actorList)if(actor!=m_player)update(actor);
}

// Gauge updates already own the actor pointer. Avoid a second list walk,
// but keep the precise live projection for moving cameras and animated sprites.
float CWorld::AttackTargetAnchor::Top(u32 target, float baseY, float frameTop, float pixelsPerUnit)
{
    if (pixelsPerUnit <= 0.0f) return frameTop;
    if (gid != target || height <= 0.0f) {
        gid = target;
        height = (baseY - frameTop) / pixelsPerUnit;
    }
    return baseY - height * pixelsPerUnit;
}

static bool ProjectActorMarker(CGameActor* actor, const matrix& viewMatrix, float cameraLongitude,
    float zoom, int* outCenterX, int* outTopY, int* outLabelY, CWorld::AttackTargetAnchor* lockAnchor = nullptr)
{
    if (!actor || !actor->m_isVisible) {
        return false;
    }

    // Once the crest has a height, projecting the feet is sufficient. Avoid
    // rebuilding the animated billboard just to discard its frame bounds.
    const bool anchored = lockAnchor && lockAnchor->gid == actor->m_gid && lockAnchor->height > 0;
    // Foot-anchored labels need only the exact current projection. The
    // pick cache deliberately quantizes motion, so its bounds can lag.
    CPc* pc = (anchored || !outTopY) ? nullptr : dynamic_cast<CPc*>(actor);
    CWorld::BillboardScreenEntry entry{};
    float x, y, depthScale, top;
    const bool hasBounds = pc && BuildBillboardRenderEntry(pc, viewMatrix, cameraLongitude, zoom, &entry);
    if (hasBounds) {
        x = entry.baseX;
        y = entry.baseY;
        depthScale = entry.baseOow;
        top = entry.top;
    } else {
        tlvertex3d base{};
        if (!ProjectPoint(g_renderer, viewMatrix, actor->m_pos, &base)) return false;
        x = base.x;
        y = base.y;
        depthScale = base.oow;
        top = y - 48.0f;
    }

    if (outCenterX) *outCenterX = static_cast<int>(std::lround(x));
    if (outTopY) {
        // Never seed a new lock from the temporary 48px fallback.
        if (lockAnchor && (anchored || hasBounds)) {
            top = lockAnchor->Top(actor->m_gid, y, top, std::fabs(g_renderer.m_vpc) * depthScale);
        }
        *outTopY = static_cast<int>(std::lround(top));
    }
    if (outLabelY) {
        *outLabelY = static_cast<int>(std::lround(y)) + ResolveActorLabelBaseYOffset(actor);
    }
    return true;
}

void CWorld::ProcessActorSkillRechargeGages(const matrix& viewMatrix, float cameraLongitude,
    UIRechargeGage* npcProgressGauge)
{
    if (npcProgressGauge && !m_player) {
        npcProgressGauge->SetShow(0);
    }
    int clientHeight = 480;
    if (g_hMainWnd) {
        RECT clientRect{};
        if (GetClientRect(g_hMainWnd, &clientRect)) {
            clientHeight = clientRect.bottom - clientRect.top;
            if (clientHeight <= 0) {
                clientHeight = 480;
            }
        }
    }

    const float zoom = m_ground ? m_ground->m_zoom : static_cast<float>(m_attr ? m_attr->m_zoom : 5);
    auto updateForActor = [&](CGameActor* actor) {
        if (!actor) {
            return;
        }

        auto* pcActor = dynamic_cast<CPc*>(actor);
        if (!actor->m_skillRechargeGage && !(pcActor && pcActor->m_gage)
            && !(npcProgressGauge && actor == m_player)) return;

        int centerX = 0;
        int topY = 0;
        int labelY = 0;
        if (!ProjectActorMarker(actor, viewMatrix, cameraLongitude, zoom, &centerX, &topY, &labelY)) {
            if (npcProgressGauge && actor == m_player) {
                npcProgressGauge->SetShow(0);
            }
            if (pcActor) {
                if (pcActor->m_gage) {
                    pcActor->m_gage->Move(-100, -100);
                }
            }
            return;
        }

        if (actor->m_skillRechargeGage) {
            actor->ProcessSkillRechargeGageOverlay(centerX, topY);
        }
        if (npcProgressGauge && actor == m_player) {
            const int castGaugeHeight = actor->m_skillRechargeGage ? actor->m_skillRechargeGage->m_h + 2 : 0;
            npcProgressGauge->Move(centerX - npcProgressGauge->m_w / 2,
                topY - npcProgressGauge->m_h - 2 - castGaugeHeight);
            npcProgressGauge->SetShow(1);
        }

        if (pcActor) {
            if (pcActor->m_gage) {
                const float scale = (actor->m_lastPixelRatio > 0.0f) ? actor->m_lastPixelRatio : 1.0f;
                const int yOffset = static_cast<int>((12.0f * static_cast<float>(clientHeight) / 480.0f) * scale);
                pcActor->m_gage->Move(centerX - 30, labelY + yOffset);
            }
        }
    };

    if (m_player) {
        updateForActor(m_player);
    }
    for (CGameActor* actor : m_actorList) {
        if (actor != m_player) updateForActor(actor);
    }
}

void CWorld::RenderSky(const matrix& viewMatrix, const vector3d& cameraPos, float cameraLongitude, float cameraLatitude)
{
    if (!EnsureSkyActor() || !m_skyActor) {
        RenderSkyFallbackFaces(viewMatrix, cameraPos, cameraLongitude, cameraLatitude);
        return;
    }

    m_skyActor->AdvanceFrame();
    m_skyActor->m_pos = vector3d{
        cameraPos.x,
        cameraPos.y + kSkyboxCameraHeightOffset,
        cameraPos.z
    };
    m_skyActor->m_rot = vector3d{ 0.0f, 0.0f, 0.0f };
    m_skyActor->m_isMatrixNeedUpdate = 1;
    m_skyActor->UpdateMatrix();
    m_skyActor->Render(viewMatrix);
}

void CWorld::QueueBattlegroundCampMarkers(const matrix& viewMatrix, u16 localCamp)
{
    if (!localCamp) {
        return;
    }

    // HighPriest.exe 0x6F291C: the CP949 path for the opposing-camp bitmap.
    constexpr char bitmap[] =
        "\xc0\xaf\xc0\xfa\xc0\xce\xc5\xcd\xc6\xe4\xc0\xcc\xbd\xba\\"
        "\xc0\xfc\xc0\xe5\xc0\xfb\xc7\xa5\xbd\xc3.bmp";
    constexpr int hiddenStates = 0x0002 | 0x0004 | 0x0040;
    const bool viewerIsGravity = IsGravityAid(g_session.m_aid);
    const float averagePixelRatio = g_renderer.m_height * 0.0017447917f;
    if (averagePixelRatio <= 0.0f) {
        return;
    }

    CTexture* texture = nullptr;
    for (const auto* actor : m_actorList) {
        if (!actor || actor == m_player || !actor->m_isVisible || !actor->m_camp
            || actor->m_camp == localCamp || IsGravityAid(actor->m_gid)
            || (!viewerIsGravity && (actor->m_effectState & hiddenStates))) {
            continue;
        }
        tlvertex3d point{};
        if (!ProjectPoint(g_renderer, viewMatrix, actor->m_pos, &point)) {
            continue;
        }
        if (!texture) {
            texture = g_texMgr.GetMaskedTexture(bitmap);
            if (!texture || !texture->m_updateWidth || !texture->m_updateHeight) {
                return;
            }
        }

        const float pixelRatio = point.oow * g_renderer.m_hpc * 0.14285715f / averagePixelRatio;
        const float x = static_cast<int>(static_cast<int>(point.x) - (5 * g_renderer.m_width / 640) * pixelRatio);
        const float y = static_cast<int>(static_cast<int>(point.y) - (100 * g_renderer.m_height / 480) * pixelRatio);
        const float width = static_cast<float>(texture->m_updateWidth) / texture->m_upscaleFactor;
        const float height = static_cast<float>(texture->m_updateHeight) / texture->m_upscaleFactor;
        SubmitScreenSpacePerspectiveSprite(x, y, x + width, y + height,
            point.oow, point.oow, 0.0f, texture, 0xFFFFFFFFu, D3DBLEND_INVSRCALPHA, 1 | 8);
    }
}

void CWorld::RenderActors(const matrix& viewMatrix, float cameraLongitude)
{
    ProcessActorChatRoomTitles(viewMatrix);
    if (const auto* mode = g_modeMgr.GetCurrentGameMode(); mode && mode->m_world == this) {
        QueueBattlegroundCampMarkers(viewMatrix, mode->m_battlegroundCamp);
    }
    m_lastRenderStats = RenderDebugStats{};

    u32 renderedObjects = 0;
    u32 renderedFixedEffects = 0;
    RenderGameObjects(viewMatrix, &renderedObjects, &renderedFixedEffects);
    m_lastRenderStats.renderedGameObjects = renderedObjects;
    m_lastRenderStats.renderedFixedEffects = renderedFixedEffects;

    auto ensurePortalActorEffect = [](CPc* pc) {
        if (!pc || !IsPortalActorJob(pc->m_job)) {
            return;
        }

        const int desiredEffectId = pc->m_job == kJobPreWarpPortal
            ? kRagEffectReadyPortal
            : ((pc->m_job == kJobWarpPortal || pc->m_job == kJobWarpNpc) ? 321 : kRagEffectPortal);

        for (CRagEffect* effect : pc->m_effectList) {
            if (effect && effect->GetEffectType() == desiredEffectId) {
                return;
            }
        }

        DbgLog("[World] portal effect bootstrap gid=%u job=%d visible=%d effect=%d pos=(%.2f,%.2f,%.2f)\n",
            pc->m_gid,
            pc->m_job,
            pc->m_isVisible,
            desiredEffectId,
            pc->m_pos.x,
            pc->m_pos.y,
            pc->m_pos.z);
        pc->LaunchEffect(desiredEffectId, vector3d{ 0.0f, 0.0f, 0.0f }, 0.0f);
    };

    const double itemRenderStartMs = WorldNowMs();
    u32 renderedItems = 0;
    for (CItem* item : m_itemList) {
        if (!item) {
            continue;
        }
        item->Render(const_cast<matrix*>(&viewMatrix));
        renderedItems += 1;
    }
    m_lastRenderStats.renderedItems = renderedItems;
    m_lastRenderStats.itemRenderMs = WorldNowMs() - itemRenderStartMs;

    const double portalBootstrapStartMs = WorldNowMs();
    u32 portalBootstrapActors = 0;
    for (CGameActor* actor : m_actorList) {
        if (!actor) {
            continue;
        }
        CPc* pc = dynamic_cast<CPc*>(actor);
        if (pc) {
            portalBootstrapActors += 1;
            ensurePortalActorEffect(pc);
        }
        if (!actor->m_isVisible) {
            continue;
        }
        if (actor == m_player) {
            continue;
        }
        if (!pc) {
            continue;
        }
    }

    if (m_player) {
        CPc* pc = dynamic_cast<CPc*>(m_player);
        if (pc) {
            portalBootstrapActors += 1;
        }
        ensurePortalActorEffect(pc);
    }
    m_lastRenderStats.portalBootstrapActors = portalBootstrapActors;
    m_lastRenderStats.portalBootstrapMs = WorldNowMs() - portalBootstrapStartMs;

    const float zoom = m_ground ? m_ground->m_zoom : static_cast<float>(m_attr ? m_attr->m_zoom : 5);
    // Use exact current-view billboard projections for visible rendering so
    // moving-camera smoothing does not reuse coarse cached quads long enough to
    // visibly "stick then snap" NPC sprites. The shared coarse cache is still
    // kept for hover/label queries where tiny projection error is acceptable.
    auto& renderEntries = m_renderEntries;
    renderEntries.clear();
    renderEntries.reserve(m_actorList.size() + m_gameObjectList.size() + (m_player ? 1u : 0u));
    const double billboardBuildStartMs = WorldNowMs();
    const auto basis = CurrentBillboardBasis();
    const auto uploadReserve = billboardUploadBudget.beginFrame();
    const auto warmupDeadline = std::chrono::steady_clock::now() + std::chrono::milliseconds(1);
    struct ActorPeak {
        double ms = 0;
        u32 gid = 0;
        int job = 0, action = 0, motion = 0;
        const char* source = "none";
    } slowest;

    auto enqueueRenderActor = [&](CGameActor* actor) {
        if (!actor || !actor->ShouldDrawSprite(timeGetTime())) {
            return;
        }

        CPc* pc = dynamic_cast<CPc*>(actor);
        CBlurPC* blur = dynamic_cast<CBlurPC*>(actor);
        if (!pc || (blur != nullptr && !blur->m_renderEligible)
            || (blur == nullptr && IsPortalActorJob(pc->m_job))) {
            return;
        }

        if (Gr2MonsterModel(pc->m_job)) {
            u32 flagVersion = pc->m_emblemVersion > 0 ? static_cast<u32>(pc->m_emblemVersion) : 0;
            CTexture* graffiti = nullptr;
            if (pc->m_job == 722 && pc->m_gdid > 0) {
                const u32 guild = static_cast<u32>(pc->m_gdid);
                if (!flagVersion) {
                    graffiti = GetGuildGraffitiTexture(guild);
                }
                if (auto* mode = g_modeMgr.GetCurrentGameMode(); mode && !graffiti) {
                    flagVersion = PrepareGuildEmblem(*mode, guild, flagVersion);
                }
            }
            const u32 now=timeGetTime();
            u32 alpha=pc->IsHideFadeActive(now)?pc->GetHideFadeAlpha(now):255u;
            if (pc->m_vanishTime != 0) {
                const auto ticksRemaining = ro::timer::TickDelta(pc->m_vanishTime, now);
                const u32 fade = ticksRemaining > 0
                    ? (std::min)(255u, static_cast<u32>(ticksRemaining) >> 1) : 0u;
                alpha = (std::min)(alpha, fade);
            }
            const u32 color=ResolveActorRenderColor(*pc, alpha);
            const Gr2MonsterState state{pc->m_gid,pc->m_job,pc->m_stateId,pc->m_stateStartTick,
                pc->m_pos,pc->m_roty,pc->m_zoom,pc->IsMotionFrozen(),
                color,m_bgLightDir,m_bgDiffuseCol,m_bgAmbientCol,pc->m_modifyFactorOfmotionSpeed2,static_cast<u32>(pc->m_gdid),flagVersion,graffiti};
            if(RenderGr2Monster(state,viewMatrix))m_billboardFrameCacheDirty=true;
        }
        auto& entry = renderEntries.emplace_back();
        billboardFrameSource = "other";
        const double before = billboardBuildStartMs ? WorldNowMs() : 0;
        if (!BuildBillboardRenderEntry(pc, viewMatrix, cameraLongitude, zoom, &entry, false, false, basis))
            renderEntries.pop_back();
        if (before) {
            const double ms = WorldNowMs() - before;
            if (ms > slowest.ms)
                slowest = {ms, pc->m_gid, pc->m_cachedBillboardJob,
                           pc->m_cachedBillboardBodyAction, pc->m_cachedBillboardHeadMotion, billboardFrameSource};
        }
    };

    ResetActorBillboardComposeBudget();
    enqueueRenderActor(m_player);
    const double othersStartMs = WorldNowMs();
    for (CGameActor* actor : m_actorList) {
        if (!actor || actor == m_player) {
            continue;
        }
        enqueueRenderActor(actor);
    }
    for (CGameObject* object : m_gameObjectList) {
        CBlurPC* blur = dynamic_cast<CBlurPC*>(object);
        if (blur != nullptr) {
            enqueueRenderActor(blur);
        }
    }
    const double warmupStartMs = WorldNowMs();
    if (ActorBillboardComposeBudgetRemaining()) {
        bool warmed = false;
        if (m_player) {
            if (CPc* playerPc = dynamic_cast<CPc*>(m_player)) {
                warmed = playerPc->WarmupPlayerBillboardCache();
            }
        }
        // Avoid stacking a speculative allocation on a required upload.
        if (!warmed && !billboardUploadBudget.uploaded) {
            for (const BillboardScreenEntry& entry : renderEntries) {
                if (std::chrono::steady_clock::now() >= warmupDeadline - uploadReserve) break;
                if (entry.actor && entry.actor->WarmupNonPcBillboardCache()) {
                    break;
                }
            }
        }
    }
    const double buildEndMs = WorldNowMs();
    m_lastRenderStats.billboardBuildMs = buildEndMs - billboardBuildStartMs;
    if (buildEndMs != 0.0) {
        struct BuildStats {
            unsigned frames = 0;
            double player = 0, others = 0, warmup = 0, peak = 0;
            size_t peakCount = 0;
            ActorPeak actor;
            double peakWarmup = 0;
        };
        static thread_local BuildStats stats;
        stats.player += othersStartMs - billboardBuildStartMs;
        stats.others += warmupStartMs - othersStartMs;
        stats.warmup += buildEndMs - warmupStartMs;
        if (m_lastRenderStats.billboardBuildMs > stats.peak) {
            stats.peak = m_lastRenderStats.billboardBuildMs;
            stats.peakCount = renderEntries.size();
            stats.actor = slowest;
            stats.peakWarmup = buildEndMs - warmupStartMs;
        }
        if (++stats.frames == 120) {
            DbgLog("[ViewPerfHiRes] billboard build player=%.3fms others=%.3fms warmup=%.3fms peak=%.3fms peakCount=%zu peakWarmup=%.3fms actor=%.3fms gid=%u job=%d action=%d motion=%d cache=%s\n",
                stats.player / stats.frames, stats.others / stats.frames, stats.warmup / stats.frames,
                stats.peak, stats.peakCount, stats.peakWarmup, stats.actor.ms, stats.actor.gid,
                stats.actor.job, stats.actor.action, stats.actor.motion, stats.actor.source);
            stats = {};
        }
    }

    const double billboardSortStartMs = WorldNowMs();
    std::stable_sort(renderEntries.begin(), renderEntries.end(), CompareBillboardRenderEntry);
    m_lastRenderStats.billboardSortMs = WorldNowMs() - billboardSortStartMs;
    m_lastRenderStats.renderedBillboards = static_cast<u32>(renderEntries.size());

    const double billboardRenderStartMs = WorldNowMs();
    static u32 s_attachedActorRenderFrame = 0;
    ++s_attachedActorRenderFrame;
    for (const BillboardScreenEntry& entry : renderEntries) {
        RenderCachedActorShadow(entry, viewMatrix, zoom);
        if (entry.actor && entry.actor->m_cartEffect) {
            static std::map<u32, int> s_cartRenderLoopLogs;
            if (!ro::session::IsLocalMapActor(entry.actor->m_gid) && s_cartRenderLoopLogs[entry.actor->m_gid] < 8) {
                ++s_cartRenderLoopLogs[entry.actor->m_gid];
                DbgLog("[CartEffect] render loop gid=%u actor=%p effect=%p depth=%.4f screenY=%.2f visible=%d\n",
                    static_cast<unsigned int>(entry.actor->m_gid),
                    static_cast<void*>(entry.actor),
                    static_cast<void*>(entry.actor->m_cartEffect),
                    entry.depthKey,
                    entry.screenY,
                    entry.actor->m_isVisible);
            }
            RenderAttachedActorEffectPass(*entry.actor->m_cartEffect,
                const_cast<matrix*>(&viewMatrix),
                entry.depthKey,
                entry.screenY,
                false,
                s_attachedActorRenderFrame);
        }
        RenderCachedBillboard(entry, entry.actor == m_player);
        if (entry.actor && entry.actor->m_iceEffect) {
            RenderFrozenActorEffectPass(*entry.actor->m_iceEffect,
                const_cast<matrix*>(&viewMatrix), entry);
        }
        if (entry.actor && entry.actor->m_cartEffect) {
            RenderAttachedActorEffectPass(*entry.actor->m_cartEffect,
                const_cast<matrix*>(&viewMatrix),
                entry.depthKey,
                entry.screenY,
                true,
                s_attachedActorRenderFrame);
        }
    }
    m_lastRenderStats.billboardRenderMs = WorldNowMs() - billboardRenderStartMs;
}

void CWorld::RenderSiegeEmblems(const matrix& viewMatrix) const
{
    CGameMode* mode = g_modeMgr.GetCurrentGameMode();
    if (!m_isSiegeMode || !mode || mode->m_world != this || g_renderer.m_height <= 0) {
        return;
    }
    const auto draw = [&](const CGameActor* actor) {
        if (!actor || !actor->m_hasSiegeEmblem || actor->m_headType == 100 || actor->m_gdid <= 0
            || !actor->ShouldDrawSprite(timeGetTime())) {
            return;
        }
        tlvertex3d point{};
        if (!ProjectPoint(g_renderer, viewMatrix, actor->m_pos, &point)) {
            return;
        }
        const u32 guild = static_cast<u32>(actor->m_gdid);
        const u32 version = actor->m_emblemVersion > 0 ? static_cast<u32>(actor->m_emblemVersion) : 0;
        if (version && PrepareGuildEmblem(*mode, guild, version) != version) {
            return;
        }
        CTexture* texture = version ? Gr2GuildEmblemTexture(guild, version) : GetGuildGraffitiTexture(guild);
        if (!texture) {
            return;
        }
        RPFace* face = g_renderer.BorrowNullRP();
        if (!face) {
            return;
        }
        const float ratio = point.oow * g_renderer.m_hpc * 0.14285715f / (g_renderer.m_height * 0.0017447917f);
        const float left = static_cast<float>(static_cast<int>(static_cast<int>(point.x) - (5 * g_renderer.m_width / 640) * ratio));
        const float top = static_cast<float>(static_cast<int>(static_cast<int>(point.y) - (100 * g_renderer.m_height / 480) * ratio));
        constexpr float size = static_cast<float>(ro::guild::FlagEmblemSize);
        constexpr float uv = size / ro::guild::FlagTextureSize;
        face->primType = D3DPT_TRIANGLESTRIP;
        face->verts = face->m_verts;
        face->numVerts = 4;
        face->indices = nullptr;
        face->numIndices = 0;
        face->tex = texture;
        face->mtPreset = 3;
        face->cullMode = D3DCULL_NONE;
        face->srcAlphaMode = D3DBLEND_SRCALPHA;
        face->destAlphaMode = D3DBLEND_INVSRCALPHA;
        face->alphaSortKey = 0.0f;
        face->m_verts[0] = {left, top, 0.0f, 1.0f, 0xffffffff, 0xff000000, 0.0f, 0.0f};
        face->m_verts[1] = {left + size, top, 0.0f, 1.0f, 0xffffffff, 0xff000000, uv, 0.0f};
        face->m_verts[2] = {left, top + size, 0.0f, 1.0f, 0xffffffff, 0xff000000, 0.0f, uv};
        face->m_verts[3] = {left + size, top + size, 0.0f, 1.0f, 0xffffffff, 0xff000000, uv, uv};
        g_renderer.AddRP(face, 1 | 8);
    };
    draw(m_player);
    for (const auto* actor : m_actorList) {
        if (actor != m_player) {
            draw(actor);
        }
    }
}

bool CWorld::GetPlayerScreenLabel(const matrix& viewMatrix,
    float cameraLongitude,
    int* outLabelX,
    int* outLabelY) const
{
    (void)cameraLongitude;

    if (outLabelX) {
        *outLabelX = 0;
    }
    if (outLabelY) {
        *outLabelY = 0;
    }

    CPc* pc = dynamic_cast<CPc*>(m_player);
    if (!pc) {
        return false;
    }

    tlvertex3d projectedBase{};
    if (!ProjectPoint(g_renderer, viewMatrix, pc->m_pos, &projectedBase)) {
        return false;
    }

    if (outLabelX) {
        *outLabelX = static_cast<int>(std::lround(projectedBase.x));
    }
    if (outLabelY) {
        *outLabelY = static_cast<int>(std::lround(projectedBase.y)) + kPlayerLabelBaseYOffset;
    }
    return true;
}

bool CWorld::GetActorScreenMarker(const matrix& viewMatrix,
    float cameraLongitude,
    u32 gid,
    int* outCenterX,
    int* outTopY,
    int* outLabelY,
    AttackTargetAnchor* lockAnchor) const
{
    CGameActor* actor = nullptr;
    if (m_player && m_player->m_gid == gid) {
        actor = m_player;
    } else {
        for (CGameActor* entry : m_actorList) {
            if (entry && entry->m_gid == gid) {
                actor = entry;
                break;
            }
        }
    }

    return ProjectKnownActorMarker(viewMatrix, cameraLongitude, actor, outCenterX, outTopY, outLabelY, lockAnchor);
}

bool CWorld::ProjectKnownActorMarker(const matrix& viewMatrix, float cameraLongitude,
    CGameActor* actor, int* outCenterX, int* outTopY, int* outLabelY, AttackTargetAnchor* lockAnchor) const
{
    if (outCenterX) *outCenterX = 0;
    if (outTopY) *outTopY = 0;
    if (outLabelY) *outLabelY = 0;
    const float zoom = m_ground ? m_ground->m_zoom : static_cast<float>(m_attr ? m_attr->m_zoom : 5);
    return ProjectActorMarker(actor, viewMatrix, cameraLongitude, zoom, outCenterX, outTopY, outLabelY, lockAnchor);
}

bool CWorld::GetActorSpeechBubbleAnchor(const matrix& viewMatrix,
    u32 gid,
    int* outCenterX,
    int* outBottomY) const
{
    if (outCenterX) {
        *outCenterX = 0;
    }
    if (outBottomY) {
        *outBottomY = 0;
    }

    CGameActor* actor = nullptr;
    if (m_player && m_player->m_gid == gid) {
        actor = m_player;
    } else {
        for (CGameActor* entry : m_actorList) {
            if (entry && entry->m_gid == gid) {
                actor = entry;
                break;
            }
        }
    }

    if (!actor || !actor->m_isVisible) {
        return false;
    }

    tlvertex3d projectedBase{};
    if (!ProjectPoint(g_renderer, viewMatrix, actor->m_pos, &projectedBase)) {
        return false;
    }

    const int actorSize = actor->m_ySize > 0 ? actor->m_ySize : 5;
    int verticalOffsetPx = 72 + actorSize * 6;
    if (actor->m_isPc) {
        verticalOffsetPx += 6;
    }
    verticalOffsetPx = (std::min)(kActorSpeechBubbleMaxOffsetPx,
        (std::max)(kActorSpeechBubbleMinOffsetPx, verticalOffsetPx));

    if (outCenterX) {
        *outCenterX = static_cast<int>(std::lround(projectedBase.x));
    }
    if (outBottomY) {
        int clearance = verticalOffsetPx + kActorSpeechBubbleHeadGapPx;
        if (actor->m_isPc) {
            // Use the same projection as the player billboard. Keep the usual
            // gap at distance, and raise the bubble only as the head approaches it.
            const float tile = m_ground ? m_ground->m_zoom : (m_attr ? m_attr->m_zoom : 5.0f);
            const float pixels = tile * kPlayerBillboardWorldHeightScale
                * std::fabs(g_renderer.m_vpc) * projectedBase.oow;
            // A stable standing height avoids bobbing with ordinary walk frames.
            // Use cached opaque bounds for taller hats without rebuilding the sprite.
            float fraction = 0.8f;
            if (const auto* pc = dynamic_cast<const CPc*>(actor); pc && pc->m_billboardAnchorY > 0) {
                const auto& bounds = pc->m_billboardOpaqueBounds;
                if (bounds.bottom > bounds.top && bounds.top >= 0)
                    fraction = (std::max)(fraction, 1.0f - float(bounds.top) / pc->m_billboardAnchorY);
            }
            constexpr int closeHeadGapPx = 12;
            clearance = (std::max)(clearance, static_cast<int>(std::ceil(pixels * fraction)) + closeHeadGapPx);
        }
        *outBottomY = static_cast<int>(std::lround(projectedBase.y)) - clearance;
    }
    return true;
}

bool CWorld::GetSkillSpeechBubbleAnchor(const matrix& viewMatrix,
    u32 aid,
    int* outCenterX,
    int* outBottomY) const
{
    if (outCenterX) {
        *outCenterX = 0;
    }
    if (outBottomY) {
        *outBottomY = 0;
    }

    const CSkill* skill = nullptr;
    for (const CSkill* entry : m_skillList) {
        if (entry && entry->m_aid == aid) {
            skill = entry;
            break;
        }
    }
    if (!skill || !skill->m_isVisible) {
        return false;
    }

    tlvertex3d projectedBase{};
    if (!ProjectPoint(g_renderer, viewMatrix, skill->m_pos, &projectedBase)) {
        return false;
    }
    const int screenHeight = g_renderer.m_height;
    const int verticalOffsetPx = (110 * screenHeight) / 480;
    if (outCenterX) {
        *outCenterX = static_cast<int>(std::lround(projectedBase.x));
    }
    if (outBottomY) {
        *outBottomY = static_cast<int>(std::lround(projectedBase.y)) - verticalOffsetPx;
    }
    return true;
}

bool CWorld::FindHoveredActorScreen(const matrix& viewMatrix,
    float cameraLongitude,
    int screenX,
    int screenY,
    CGameActor** outActor,
    int* outLabelX,
    int* outLabelY,
    bool includeLocalPlayer) const
{
    if (outActor) {
        *outActor = nullptr;
    }
    if (outLabelX) {
        *outLabelX = 0;
    }
    if (outLabelY) {
        *outLabelY = 0;
    }

    const float mouseX = static_cast<float>(screenX);
    const float mouseY = static_cast<float>(screenY);

    // Actor-targeted spells must be able to select the caster. Keep this
    // separate from normal movement picking, which excludes the local sprite.
    if (includeLocalPlayer) {
        if (CPc* playerPc = dynamic_cast<CPc*>(m_player)) {
            const float zoom = m_ground ? m_ground->m_zoom : static_cast<float>(m_attr ? m_attr->m_zoom : 5);
            BillboardScreenEntry playerEntry{};
            if (playerPc->m_isVisible && !IsUntargetableDeadHoverActor(playerPc)
                && BuildBillboardRenderEntry(playerPc, viewMatrix, cameraLongitude, zoom, &playerEntry, false, true)
                && mouseX >= playerEntry.left && mouseX <= playerEntry.right
                && mouseY >= playerEntry.top && mouseY <= playerEntry.bottom) {
                if (outActor) *outActor = playerPc;
                if (outLabelX) *outLabelX = static_cast<int>(std::lround(playerEntry.baseX));
                if (outLabelY) *outLabelY = static_cast<int>(std::lround(playerEntry.baseY)) + kActorLabelBaseYOffset;
                return true;
            }
        }
    }

    // The local player is intentionally absent from m_billboardFrameEntries.
    // Ref's actor picker does not give the player's sprite priority over the
    // ground or other pick records, so clicks covered only by our own sprite
    // must fall through to the normal world hit test below.
    EnsureBillboardFrameCache(viewMatrix, cameraLongitude);
    const BillboardScreenEntry* stickyEntry = nullptr;
    CPc* stickyActor = nullptr;
    float stickyDistanceSq = 0.0f;
    bool hasStickyCandidate = false;
    const float maxPadding = static_cast<float>((std::max)(0, static_cast<int>(g_renderer.m_screenXFactor * 40) / 2));
    for (auto it = m_billboardFrameEntries.rbegin(); it != m_billboardFrameEntries.rend(); ++it) {
        // The expanded rectangle contains every exact hit too. Reject distant
        // entries before touching the live actor, preserving reverse draw order.
        // The integer padding on either side cannot exceed half the
        // minimum pick size. Avoid computing an exact rectangle for far hits.
        if (mouseX < it->left - maxPadding || mouseX > it->right + maxPadding
            || mouseY < it->top - maxPadding || mouseY > it->bottom + maxPadding) continue;
        const auto pick = ro::cursor::ExpandPickRect(
            {it->left, it->top, it->right, it->bottom}, g_renderer.m_screenXFactor, 40);
        if (mouseX < pick.left || mouseX > pick.right || mouseY < pick.top || mouseY > pick.bottom) {
            continue;
        }

        CPc* liveActor = it->actor;
        if (!liveActor || !liveActor->m_isVisible
            || (liveActor->IsNpcActor() && !liveActor->m_isVisibleBody)) {
            continue;
        }

        if (IsUntargetableDeadHoverActor(liveActor)) {
            continue;
        }

        if (mouseX >= it->left && mouseX <= it->right && mouseY >= it->top && mouseY <= it->bottom) {
            if (outActor) {
                *outActor = liveActor;
            }
            if (outLabelX) {
                *outLabelX = static_cast<int>(std::lround(it->baseX));
            }
            if (outLabelY) {
                *outLabelY = static_cast<int>(std::lround(it->baseY))
                    + ResolveActorLabelBaseYOffset(liveActor);
            }
            return true;
        }

        // Companions share the sticky expanded pick size Ref uses for class-type 4
        // actors; excluding the 6001-6047 range left small homun sprites hard to hit.
        const bool companionSticky = IsCompanionLabelActor(liveActor);
        if (!IsMonsterLikeHoverActor(liveActor) && !companionSticky) {
            continue;
        }

        const float distanceSq = ComputePointToRectDistanceSq(mouseX, mouseY, it->left, it->top, it->right, it->bottom);
        if (!hasStickyCandidate || distanceSq < stickyDistanceSq) {
            stickyEntry = &(*it);
            stickyActor = liveActor;
            stickyDistanceSq = distanceSq;
            hasStickyCandidate = true;
        }
    }

    if (hasStickyCandidate && stickyEntry && stickyActor) {
        if (outActor) {
            *outActor = stickyActor;
        }
        if (outLabelX) {
            *outLabelX = static_cast<int>(std::lround(stickyEntry->baseX));
        }
        if (outLabelY) {
            *outLabelY = static_cast<int>(std::lround(stickyEntry->baseY))
                + ResolveActorLabelBaseYOffset(stickyActor);
        }
        return true;
    }

    return false;
}

bool CWorld::ResolveCursorSnap(const matrix& viewMatrix, float cameraLongitude,
    int screenX, int screenY, ro::cursor::SnapActor actorKind, bool allowItems,
    ro::cursor::ActorSnapAnchor& anchor, int* outX, int* outY) const
{
    using ro::cursor::SnapActor;
    if (!outX || !outY || (actorKind == SnapActor::None && !allowItems)) return false;
    CGameActor* actor = nullptr;
    if (FindHoveredActorScreen(viewMatrix, cameraLongitude, screenX, screenY, &actor, nullptr, nullptr)) {
        if (actorKind == SnapActor::None || !actor) return false;
        if (actorKind == SnapActor::Monster && ro::cursor::IsPetActor(*actor)) return false;
        const int job = actor->m_job;
        // These companion jobs always produce class-4 picks in the reference.
        if (actorKind == SnapActor::Companion ? job <= 6000 || job >= 6048 : job <= 1000 || job >= 1986) return false;
        for (const auto& entry : m_billboardFrameEntries) {
            if (entry.actor != actor) continue;
            entry.PlaceCursor(viewMatrix, anchor, *outX, *outY);
            return true;
        }
        return false;
    }
    CItem* item = nullptr;
    if (!allowItems || !FindHoveredGroundItemScreen(viewMatrix, screenX, screenY, &item, nullptr, nullptr)) return false;
    RECT rect{};
    if (!GetGroundItemScreenRect(viewMatrix, *item, &rect, nullptr, nullptr, nullptr, nullptr)) return false;
    anchor = {};
    *outX = static_cast<int>((rect.left + rect.right) / 2);
    *outY = static_cast<int>((rect.top + rect.bottom) / 2);
    return true;
}

void CWorld::BillboardScreenEntry::PlaceCursor(const matrix& view, ro::cursor::ActorSnapAnchor& anchor,
    int& x, int& y) const
{
    // Reuse the initial center while it still lies on the picked sprite.
    // Reacquire on a target change or a pose that leaves the anchor outside.
    const float ratio = anchor.depthScale > 0 ? baseOow / anchor.depthScale : 0;
    const float px = baseX + anchor.offsetX * ratio;
    const float py = baseY + anchor.offsetY * ratio;
    if (!anchor.gid || anchor.gid != actor->m_gid || ratio <= 0
        || px < left || px > right || py < top || py > bottom) {
        anchor = {actor->m_gid, (left + right) * 0.5f - baseX,
            (top + bottom) * 0.5f - baseY, baseOow};
    }

    // Picking quantizes actor and camera motion. Project just this actor at
    // draw precision, without rebuilding the billboard or changing the hit.
    tlvertex3d current{};
    const bool live = anchor.depthScale > 0 && ProjectPoint(g_renderer, view, actor->m_pos, &current);
    const float scale = live ? current.oow / anchor.depthScale : 1.0f;
    x = static_cast<int>((live ? current.x : baseX) + anchor.offsetX * scale);
    y = static_cast<int>((live ? current.y : baseY) + anchor.offsetY * scale);
}

bool CWorld::FindHoveredSkillScreen(const matrix& viewMatrix,
    int screenX,
    int screenY,
    CSkill** outSkill) const
{
    if (outSkill) {
        *outSkill = nullptr;
    }

    // Skill units are ground-anchored effects rather than actor billboards.
    // Use a small screen-space target around each visible unit's projected
    // origin so modern skill-target skills can select them without legacy UI.
    const float radius = static_cast<float>((std::max)(12, (24 * g_renderer.m_height) / 480));
    const float radiusSquared = radius * radius;
    const float mouseX = static_cast<float>(screenX);
    const float mouseY = static_cast<float>(screenY);
    float bestDepth = 1.0f;
    float bestDistanceSquared = radiusSquared;
    CSkill* bestSkill = nullptr;
    for (CSkill* skill : m_skillList) {
        if (!skill || !skill->m_isVisible) {
            continue;
        }

        tlvertex3d projected{};
        if (!ProjectPoint(g_renderer, viewMatrix, skill->m_pos, &projected)) {
            continue;
        }
        const float dx = mouseX - projected.x;
        const float dy = mouseY - projected.y;
        const float distanceSquared = dx * dx + dy * dy;
        if (distanceSquared > radiusSquared) {
            continue;
        }
        if (!bestSkill || projected.z < bestDepth
            || (projected.z == bestDepth && distanceSquared < bestDistanceSquared)) {
            bestSkill = skill;
            bestDepth = projected.z;
            bestDistanceSquared = distanceSquared;
        }
    }

    if (outSkill) {
        *outSkill = bestSkill;
    }
    return bestSkill != nullptr;
}

bool CWorld::GetGroundItemScreenMarker(const matrix& viewMatrix,
    u32 aid,
    int* outCenterX,
    int* outTopY,
    int* outLabelY) const
{
    if (outCenterX) {
        *outCenterX = 0;
    }
    if (outTopY) {
        *outTopY = 0;
    }
    if (outLabelY) {
        *outLabelY = 0;
    }

    for (CItem* item : m_itemList) {
        if (!item || item->m_aid != aid) {
            continue;
        }

        return GetGroundItemScreenRect(viewMatrix, *item, nullptr, outCenterX, outTopY, outLabelY, nullptr);
    }

    return false;
}

bool CWorld::FindHoveredGroundItemScreen(const matrix& viewMatrix,
    int screenX,
    int screenY,
    CItem** outItem,
    int* outLabelX,
    int* outLabelY) const
{
    if (outItem) {
        *outItem = nullptr;
    }
    if (outLabelX) {
        *outLabelX = 0;
    }
    if (outLabelY) {
        *outLabelY = 0;
    }

    const POINT mousePoint{ screenX, screenY };
    float bestDepth = 1.0f;
    CItem* bestItem = nullptr;
    int bestLabelX = 0;
    int bestLabelY = 0;
    for (CItem* item : m_itemList) {
        if (!item) {
            continue;
        }

        int centerX = 0;
        int topY = 0;
        float depth = 1.0f;
        if (!GetGroundItemScreenRect(viewMatrix, *item, nullptr, &centerX, &topY, nullptr, &depth)) {
            continue;
        }
        const auto& pick = item->m_projection.pick;
        if (mousePoint.x <= pick.left || mousePoint.x >= pick.right
            || mousePoint.y <= pick.top || mousePoint.y >= pick.bottom) {
            continue;
        }

        if (!bestItem || depth < bestDepth) {
            bestItem = item;
            bestDepth = depth;
            bestLabelX = centerX;
            bestLabelY = topY;
        }
    }

    if (!bestItem) {
        return false;
    }

    if (outItem) {
        *outItem = bestItem;
    }
    if (outLabelX) {
        *outLabelX = bestLabelX;
    }
    if (outLabelY) {
        *outLabelY = bestLabelY;
    }
    return true;
}

bool CWorld::HasWarpAtAttrCell(int attrX, int attrY) const
{
    if (!m_attr || attrX < 0 || attrY < 0 || attrX >= m_attr->m_width || attrY >= m_attr->m_height) {
        return false;
    }

    auto actorCoversCell = [&](const CGameActor* actor) -> bool {
        const CPc* pc = dynamic_cast<const CPc*>(actor);
        if (!pc || !pc->m_isVisible || !IsPortalActorJob(pc->m_job)) {
            return false;
        }

        const float radius = pc->m_job == kJobWarpNpc ? 6.5f : 5.0f;
        return DoesWorldPositionCoverAttrCell(*m_attr, pc->m_pos, radius, attrX, attrY);
    };

    if (actorCoversCell(m_player)) {
        return true;
    }

    for (const CGameActor* actor : m_actorList) {
        if (actorCoversCell(actor)) {
            return true;
        }
    }

    for (const CGameObject* object : m_gameObjectList) {
        const CFixedWorldEffect* effect = dynamic_cast<const CFixedWorldEffect*>(object);
        if (effect && effect->CoversAttrCell(*m_attr, attrX, attrY)) {
            return true;
        }
    }

    return false;
}

void CWorld::SpawnProjectileEffect(const vector3d& startPos,
    const vector3d& targetPos,
    u32 targetGid,
    WorldProjectileVisual visual,
    float travelFrames,
    float delayFrames)
{
    DbgLog("[Projectile] spawn visual=%d start=(%.2f,%.2f,%.2f) target=(%.2f,%.2f,%.2f) targetGid=%u travel=%.2f delay=%.2f\n",
        static_cast<int>(visual),
        startPos.x,
        startPos.y,
        startPos.z,
        targetPos.x,
        targetPos.y,
        targetPos.z,
        static_cast<unsigned int>(targetGid),
        travelFrames,
        delayFrames);
    m_gameObjectList.push_back(new CWorldProjectile(startPos,
        targetPos,
        targetGid,
        visual,
        travelFrames,
        delayFrames));
}

void CWorld::PrepareBackgroundObjects(const matrix& viewMatrix) const
{
    auto& selection = m_scenery;
    if (selection.valid && selection.count == m_bgObjList.size() &&
        selection.width == g_renderer.m_width && selection.height == g_renderer.m_height &&
        selection.x == g_renderer.m_xoffset && selection.y == g_renderer.m_yoffset &&
        selection.hpc == g_renderer.m_hpc && selection.vpc == g_renderer.m_vpc &&
        std::memcmp(&selection.view, &viewMatrix, sizeof(matrix)) == 0) return;

    selection.valid = false;
    selection.view = viewMatrix;
    selection.width = g_renderer.m_width;
    selection.height = g_renderer.m_height;
    selection.x = g_renderer.m_xoffset;
    selection.y = g_renderer.m_yoffset;
    selection.hpc = g_renderer.m_hpc;
    selection.vpc = g_renderer.m_vpc;
    selection.count = m_bgObjList.size();
    selection.indices.clear();
    selection.tiny = 0;
    bool overlap = !ro::scene::referenceCapture && ro::scene::PriorFrameBusy();
    unsigned prepared = 0;
    const auto* candidates = m_backgroundGrid.query(m_bgObjList.size(), viewMatrix,
        g_renderer.m_hpc, g_renderer.m_vpc, g_renderer.m_xoffset, g_renderer.m_yoffset,
        static_cast<float>(g_renderer.m_width), static_cast<float>(g_renderer.m_height),
        kBackgroundObjectCullPadding, kBackgroundObjectCullNearZ, kBackgroundObjectCullFarZ);
    const size_t count = candidates ? candidates->size() : m_bgObjList.size();
    for (size_t index = 0; index < count; ++index) {
        const size_t actorIndex = candidates ? (*candidates)[index] : index;
        const C3dActor* actor = m_bgObjList[actorIndex];
        if (!actor) {
            continue;
        }
        // Animated actors stay in order and are culled at draw time.
        if (actor->m_animType != 0) {
            selection.indices.push_back(actorIndex);
            continue;
        }
        float projectedRadius = 0.0f;
        float clipZ = 0.0f;
        if (!IsBackgroundActorVisible(*actor, viewMatrix, &projectedRadius, &clipZ)) {
            continue;
        }

        if (actor->m_animType == 0 && clipZ > 0.0f) {
            float nearZ = 0.0f;
            float farZ = 0.0f;
            float minProjectedRadiusNear = 0.0f;
            float minProjectedRadiusFar = 0.0f;
            if (actor->m_boundRadius <= 24.0f) {
                nearZ = kBackgroundTinyPropCullNearZ;
                farZ = kBackgroundTinyPropCullFarZ;
                minProjectedRadiusNear = kBackgroundTinyPropMinProjectedRadiusNear;
                minProjectedRadiusFar = kBackgroundTinyPropMinProjectedRadiusFar;
            } else if (actor->m_boundRadius <= 48.0f) {
                nearZ = kBackgroundSmallPropCullNearZ;
                farZ = kBackgroundSmallPropCullFarZ;
                minProjectedRadiusNear = kBackgroundSmallPropMinProjectedRadiusNear;
                minProjectedRadiusFar = kBackgroundSmallPropMinProjectedRadiusFar;
            } else if (actor->m_boundRadius <= 72.0f) {
                nearZ = kBackgroundMediumPropCullNearZ;
                farZ = kBackgroundMediumPropCullFarZ;
                minProjectedRadiusNear = kBackgroundMediumPropMinProjectedRadiusNear;
                minProjectedRadiusFar = kBackgroundMediumPropMinProjectedRadiusFar;
            }

            if (nearZ > 0.0f && clipZ >= nearZ) {
                const float t = (std::min)(1.0f,
                    (std::max)(0.0f, (clipZ - nearZ) / (farZ - nearZ)));
                const float minProjectedRadius = minProjectedRadiusNear
                    + (minProjectedRadiusFar - minProjectedRadiusNear) * t;
                if (projectedRadius < minProjectedRadius) {
                    ++selection.tiny;
                    continue;
                }
            }
        }

        // CPU-only math can run while the previous frame is in flight.
        // Render rechecks the exact camera, projection and node transform.
        if (overlap && actor->m_node) {
            actor->m_node->PrepareProjection(actor->m_wtm, viewMatrix);
            if (++prepared % 16 == 0) overlap = ro::scene::PriorFrameBusy();
        }
        selection.indices.push_back(actorIndex);
    }
    selection.valid = true;
}

void CWorld::RenderBackgroundObjects(const matrix& viewMatrix) const
{
    u32 renderedBackgroundObjects = 0;
    const double renderStartMs = WorldNowMs();
    PrepareBackgroundObjects(viewMatrix);
    for (const size_t actorIndex : m_scenery.indices) {
        const auto* actor = m_bgObjList[actorIndex];
        if (actor->m_animType != 0 && !IsBackgroundActorVisible(*actor, viewMatrix)) continue;
        renderedBackgroundObjects += 1;
        actor->Render(viewMatrix, MapObjectDepthBias(*actor, actorIndex));
    }
    m_lastRenderStats.renderedBackgroundObjects = renderedBackgroundObjects;
    m_lastRenderStats.skippedTinyBackgroundObjects = m_scenery.tiny;
    m_lastRenderStats.backgroundRenderMs = WorldNowMs() - renderStartMs;
}

void LaunchLevelUpEffect(CGameActor* actor, u32 effectId)
{
    if (!actor) {
        return;
    }

    if (!actor->LaunchEffect(static_cast<int>(effectId), vector3d{ 0.0f, 0.0f, 0.0f }, 0.0f)) {
        g_world.m_gameObjectList.push_back(new CLevelUpEffect(actor, effectId));
    }
}
