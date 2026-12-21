#include "res/CharacterReadAhead.h"
#include <cstdlib>
#include <tuple>
#include <type_traits>
#include "../core/AssetReadAhead.h"
#include "GameActor.h"
#include "world/GroundItemScale.h"
#include "world/SpritePixels.h"
#include "companion_ai/CompanionAiController.h"
#include "ui/UIChatRoomWnd.h"
#include "CorpseState.h"
#include "Gr2Monster.h"
#include "ActorTint.h"
#include "BillboardWarmup.h"
#include "core/WorkerPool.h"
#include "core/AnimationTiming.h"
#include "res/MapScale.h"
#include <chrono>
#include "Emotion.h"
#include "MsgEffect.h"
#include "RagEffect.h"
#include "World.h"
#include "Weather.h"
#include "audio/Audio.h"
#include "core/ClientInfoLocale.h"
#include "core/AssetLoadPerf.h"
#include "gamemode/GameMode.h"
#include "gamemode/Mode.h"
#include "main/WinMain.h"
#include "DebugLog.h"
#include "core/Globals.h"
#include "core/ClientInfoLocale.h"
#include "core/Timer.h"
#include "render/DC.h"
#include "render/Renderer.h"
#include "render3d/Device.h"
#include "render3d/RenderDevice.h"
#include "res/ImfRes.h"
#include "res/PaletteRes.h"
#include "item/Item.h"
#include "item/MissingItemIcon.h"
#include "lua/LuaBridge.h"
#include "main/WinMain.h"
#include "session/Session.h"
#include "pathfinder/PathFinder.h"
#include "ui/UIPcGage.h"
#include "ui/UIRechargeGage.h"
#include "ui/UIWindowMgr.h"

#include <array>
#include <algorithm>
#include <limits>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <map>
#include <memory>
#include <set>
#include <vector>

constexpr int kBillboardComposesPerFrame = 2;
int g_billboardComposeBudget = kBillboardComposesPerFrame;

void ResetActorBillboardComposeBudget()
{
    g_billboardComposeBudget = kBillboardComposesPerFrame;
}

bool ActorBillboardComposeBudgetRemaining()
{
    return g_billboardComposeBudget > 0;
}

bool AllowActorBillboardCompose(bool required)
{
    if (g_billboardComposeBudget <= 0) {
        return required;
    }
    --g_billboardComposeBudget;
    return true;
}

namespace {

// Effects are owned by the world object list. A pointer that is no longer in
// that list has already been deleted; its storage is frequently reused by the
// GL driver, so a virtual call through it jumps into the driver and faults.
bool IsLiveWorldEffect(const CRagEffect* effect)
{
    if (!effect) {
        return false;
    }
    const CGameObject* object = effect;
    const auto& objects = g_world.m_gameObjectList;
    return std::find(objects.begin(), objects.end(), object) != objects.end();
}

void SetTextureDebugName(CTexture* texture, const char* name)
{
    if (!texture || !name || name[0] == '\0') {
        return;
    }

    std::strncpy(texture->m_texName, name, sizeof(texture->m_texName) - 1);
    texture->m_texName[sizeof(texture->m_texName) - 1] = '\0';
}

void SetActorBillboardDebugName(CTexture* texture,
    u32 gid,
    int displayJob,
    int bodyAction,
    int headMotion,
    bool playerStyle)
{
    if (!texture) {
        return;
    }

    std::snprintf(texture->m_texName,
        sizeof(texture->m_texName),
        "__actor_billboard__:gid=%u:job=%d:act=%d:mot=%d:pc=%d",
        static_cast<unsigned int>(gid),
        displayJob,
        bodyAction,
        headMotion,
        playerStyle ? 1 : 0);
    texture->m_texName[sizeof(texture->m_texName) - 1] = '\0';
}

float g_runtimeActorCameraLongitude = 0.0f;

constexpr int kPlayerBillboardComposeWidth = 128;
constexpr int kPlayerBillboardComposeHeight = 128;
constexpr int kPlayerBillboardAnchorX = 64;
constexpr int kPlayerBillboardAnchorY = 110;
constexpr int kSharedPlayerWarmupMotionLimit = 32;
constexpr int kSharedNonPcWarmupMotionLimit = 32;
constexpr int kItemBillboardComposeWidth = 96;
constexpr int kItemBillboardComposeHeight = 96;
constexpr int kItemBillboardAnchorX = 48;
constexpr int kItemBillboardAnchorY = 72;
constexpr bool kLogActLoad = false;
constexpr int kJobWarpNpc = 0x2D;
constexpr int kJobWarpPortal = 0x80;
constexpr int kJobPreWarpPortal = 0x81;
constexpr u32 kRemoteMoveStallLogThresholdMs = 250;
constexpr u32 kRuwachRelaunchTicks = 200;
constexpr u32 kSightRelaunchTicks = 270;
constexpr int kEffectStateRuwachMask = 0x2000;
constexpr int kEffectStateSightMask = 0x0001;
constexpr int kEffectStateHidingMask = 0x0004;
constexpr int kEffectStateSpecialHidingMask = 0x0040;
constexpr int kEffectStateBurrowMask = 0x0002;
constexpr u32 kHideFadeDurationMs = 180;

struct MoveStallTraceState {
    u32 movementStart = 0;
    float lastPosX = 0.0f;
    float lastPosZ = 0.0f;
    u32 lastMoveWallTick = 0;
    u32 lastLogWallTick = 0;
    bool wasStalled = false;
};

std::map<u32, MoveStallTraceState> g_moveStallTraceByGid;
constexpr int kJobHiddenWarpNpc = 0x8B;
constexpr const char* kLegacyMonsterSpriteRoot = "data\\sprite\\\xB8\xF3\xBD\xBA\xC5\xCD\\";
constexpr float kDefaultMotionDelay = 4.0f;
constexpr float kDefaultMotionSpeedFactor = 1.0f;
constexpr float kAttackMotionFactor = 0.0023148148f;
// Ref AVG_ATTACK_SPEED is 432. MAX_ATTACKMT is twice that.
constexpr int kMaxAttackMotionTime = 432 * 2;
constexpr int kMoveStateId = 1;
constexpr int kAttackStateId = kGameActorAttackStateId;
constexpr int kDeathStateId = kGameActorDeathStateId;
constexpr int kSecondAttackStateId = 9;
constexpr int kHitReactionStateId = 4;
constexpr int kStatusKyrie = 19;
constexpr int kStatusParrying = 104;
constexpr int kDeathAction = 64;
constexpr int kDeathMotion = 4;
constexpr int kHitReactionAction = 48;
constexpr int kHitReactionMotion = 5;
constexpr u32 kHitReactionDurationMs = 200;
constexpr float kHitReactionKnockbackDist = 6.0f;
constexpr int kMonsterJobMin = 1000;
constexpr int kMercenaryJobMin = 6001;
constexpr int kMercenaryJobMax = 6047;
constexpr float kItemBillboardDepthBias = 0.00015f;
constexpr float kItemProjectNearPlane = 10.0f;
constexpr float kItemProjectSubmitNearPlane = 80.0f;
constexpr const char* kLegacyItemSpriteRoot = "data\\sprite\\\xBE\xC6\xC0\xCC\xC5\xDB\\";

struct BillboardComposeSurface {
    BillboardComposeSurface(int width, int height)
        : m_width(width), m_height(height), m_pixels(static_cast<size_t>(width) * static_cast<size_t>(height), 0u)
    {
    }

    // Called once after the last blit. The surface owns the upload buffer.
    unsigned int* PrepareUpload(const tagRECT& bounds)
    {
        ro::UnpremultiplySprite(m_pixels.data(), m_width, bounds);
        return m_pixels.data();
    }

    void BltSprite(int x, int y, CSprRes* sprRes, const CMotion* motion, unsigned int* palette)
    {
        BlitMotionToArgb(m_pixels.data(), m_width, m_height, x, y, sprRes, motion, palette);
    }

    std::vector<unsigned> TakePixels() { return std::move(m_pixels); }
    unsigned int* GetImageData() { return m_pixels.data(); }
    const unsigned int* GetImageData() const { return m_pixels.data(); }
    int GetWidth() const { return m_width; }
    int GetHeight() const { return m_height; }

private:
    int m_width = 0;
    int m_height = 0;
    std::vector<unsigned int> m_pixels;
};

#define LOG_ACT_LOAD(...) do { if constexpr (kLogActLoad) { DbgLog(__VA_ARGS__); } } while (0)

float NormalizeAngle360(float angle)
{
    while (angle < 0.0f) {
        angle += 360.0f;
    }
    while (angle >= 360.0f) {
        angle -= 360.0f;
    }
    return angle;
}

int ResolveEightDirectionFromLongitude(float longitude, bool useRoundedDirs)
{
    longitude = NormalizeAngle360(longitude);
    if (useRoundedDirs) {
        if (longitude < 22.5f || longitude > 337.5f) {
            return 0;
        }
        return static_cast<int>((longitude + 22.5f) / 45.0f) & 7;
    }

    return static_cast<int>(longitude / 45.0f) & 7;
}

float ResolveRuntimeActorLongitudeForDirection(float rotationDegrees)
{
    return NormalizeAngle360(-g_runtimeActorCameraLongitude - rotationDegrees);
}

bool ShouldUseRoundedDirectionForActor(const CGameActor* actor)
{
    if (!actor) {
        return false;
    }

    if (actor->m_isPc != 0) {
        return actor->m_baseAction == 0 || actor->m_baseAction == 8 || actor->m_baseAction == 16;
    }

    if (actor->m_job > 45 && actor->m_job < 1000 && actor->m_baseAction == 0) {
        return true;
    }

    if (actor->m_job >= kMercenaryJobMin && actor->m_job <= kMercenaryJobMax) {
        return actor->m_baseAction == 0 || actor->m_baseAction == 8 || actor->m_baseAction == 16;
    }

    return false;
}

bool TryResolveNonPcSpritePaths(const char* spriteRoot, const char* jobName, char* actPath, char* sprPath)
{
    if (!spriteRoot || !jobName || !*jobName || !actPath || !sprPath) {
        return false;
    }

    std::sprintf(actPath, "%s%s.act", spriteRoot, jobName);
    std::sprintf(sprPath, "%s%s.spr", spriteRoot, jobName);
    return g_resMgr.IsExist(actPath) && g_resMgr.IsExist(sprPath);
}

const char* ResolveNonPcSpriteAlias(int job, const char* jobName)
{
    switch (job) {
    case 0x3F8: // JT_ARCHER_SKELETON
    case 0x58C: // JT_G_ARCHER_SKELETON
        return "skel_archer";
    case 0x404: // JT_SOLDIER_SKELETON
    case 0x61A: // JT_G_SOLDIER_SKELETON
        return "skel_soldier";
    case 0x408: // JT_VERIT uses the Vorit stem in the original jobname table.
        return "vorit";
    case 0x41E: // JT_THIEF_BUG__ (job 1054, "Thief Bug Male")
    case 0x648: // JT_G_THIEF_BUG__
        // The job token is a disambiguator. The monster sprite on disk is thief_bug_male.
        return "thief_bug_male";
    default:
        return jobName;
    }
}

float ActorRotationDegreesFromDir(int dir)
{
    return NormalizeAngle360(45.0f * static_cast<float>(dir & 7));
}

bool IsDualWeaponPcJob(int job)
{
    return job == 12 || job == 4013 || job == 4035;
}

int ResolvePcAttackWeaponValue(const CGameActor& actor)
{
    const CPc* pcActor = dynamic_cast<const CPc*>(&actor);
    const bool isPc = actor.m_isPc != 0 && pcActor != nullptr;
    if (!isPc) {
        return 0;
    }

    // Ref stores both hands in m_weapon. Our actor packets may instead
    // supply the off-hand separately, so retain an already packed value.
    int weaponValue = pcActor->m_weapon;

    if (IsDualWeaponPcJob(actor.m_job) && pcActor->m_shield != 0) {
        weaponValue = (pcActor->m_weapon & 0xFFFF) | ((pcActor->m_shield & 0xFFFF) << 16);
    }

    const bool isLocalPlayer = actor.m_gid != 0
        && (actor.m_gid == g_session.m_gid || actor.m_gid == g_session.m_aid);
    if (isLocalPlayer) {
        const int localWeaponValue = g_session.GetCurrentPlayerWeaponValue();
        if (localWeaponValue != 0) {
            return localWeaponValue;
        }
    }

    return weaponValue;
}

int ResolvePcAttackAction(const CGameActor& actor)
{
    const int weaponValue = ResolvePcAttackWeaponValue(actor);
    return g_session.IsSecondAttack(actor.m_job, actor.m_sex, weaponValue) ? 88 : 80;
}

float ResolvePcAttackMotionTiming(const CPc& actor, bool secondAttack)
{
    return g_session.GetPCAttackMotion(
        actor.m_job,
        actor.m_sex,
        ResolvePcAttackWeaponValue(actor),
        secondAttack ? 1 : 0);
}

bool IsMonsterLikeWaveActor(const CGameActor& actor)
{
    return actor.m_job >= kMonsterJobMin
        && (actor.m_job < kMercenaryJobMin || actor.m_job > kMercenaryJobMax);
}

bool ShouldPlayMotionWaveForActor(const CGameActor& actor)
{
    return actor.m_isPc != 0 || IsMonsterLikeWaveActor(actor);
}

u32 ResolveClientInfoActorAid(const CGameActor& actor)
{
    if (actor.m_gid != 0 && (actor.m_gid == g_session.m_gid || actor.m_gid == g_session.m_aid)) {
        return g_session.m_aid != 0 ? g_session.m_aid : actor.m_gid;
    }

    if (const CPc* pc = dynamic_cast<const CPc*>(&actor)) {
        return pc->m_gid;
    }
    return actor.m_gid;
}

bool ShouldUseGameMasterAppearance(const CGameActor& actor)
{
    return actor.m_isPc != 0 && IsGravityAid(ResolveClientInfoActorAid(actor));
}

int ResolveDisplayJob(const CGameActor& actor)
{
    return ShouldUseGameMasterAppearance(actor) ? JT_G_MASTER : actor.m_job;
}

// Ref runtime-wave: 0x555B8E 0x555CCF 0x555E5F. ProcessSound resolves these
// forward and wrapped animation events from the action resource at runtime.
std::string NormalizeWaveEventPath(const char* eventName);

bool QueueActorHitWave(CGameActor& actor, const char* eventName)
{
    if (!eventName || !*eventName) {
        return false;
    }

    const std::string normalized = NormalizeWaveEventPath(eventName);
    if (normalized.empty()) {
        return false;
    }

    std::snprintf(actor.m_hitWaveName, sizeof(actor.m_hitWaveName), "%s", normalized.c_str());
    actor.m_isPlayHitWave = 1;
    return true;
}

CGameActor* ResolveActorByGidForCastRetarget(u32 gid)
{
    CGameMode* gameMode = g_modeMgr.GetCurrentGameMode();
    if (!gameMode || !gameMode->m_world) {
        return nullptr;
    }

    CWorld* world = gameMode->m_world;
    if (gid != 0 && (gid == g_session.m_aid || gid == g_session.m_gid)) {
        return world->m_player;
    }

    for (CGameActor* actor : world->m_actorList) {
        if (actor && actor->m_gid == gid) {
            return actor;
        }
    }

    const auto it = gameMode->m_runtimeActors.find(gid);
    if (it != gameMode->m_runtimeActors.end()) {
        return it->second;
    }

    return nullptr;
}

bool TryPlayQueuedWaveAtActor(const CGameActor& actor, const char* waveName)
{
    CGameMode* mode = g_modeMgr.GetCurrentGameMode();
    if (!mode || !mode->m_world || !mode->m_world->m_player) {
        return false;
    }
    const vector3d& listener = mode->m_world->m_player->m_pos;
    return PlayWave(waveName, actor.m_pos.x - listener.x, 0.0f,
        actor.m_pos.z - listener.z);
}

bool ContainsAsciiCaseSensitive(const char* text, const char* token)
{
    if (!text || !token || !*text || !*token) {
        return false;
    }

    return std::string(text).find(token) != std::string::npos;
}

std::string NormalizeWaveEventPath(const char* eventName)
{
    std::string normalized = eventName ? eventName : "";
    std::replace(normalized.begin(), normalized.end(), '/', '\\');
    return normalized;
}

bool TryPlayActorMotionWave(CGameActor& actor, const char* eventName)
{
    if (!ShouldPlayMotionWaveForActor(actor) || !ContainsAsciiCaseSensitive(eventName, ".wav")) {
        return false;
    }
    if (actor.m_isPc != 0) {
        return QueueActorHitWave(actor, eventName);
    }
    return TryPlayQueuedWaveAtActor(actor, eventName);
}

void PlayMotionWaveEvents(CRenderObject* object, CActRes* actRes, int action, int oldMotion, int newMotion)
{
    if (!object || !actRes || newMotion == oldMotion) {
        return;
    }

    CGameActor* actor = dynamic_cast<CGameActor*>(object);
    if (!actor) {
        return;
    }

    const int motionCount = actRes->GetMotionCount(action);
    if (motionCount <= 0) {
        return;
    }

    auto playRange = [&](int first, int last) {
        for (int motionIndex = first; motionIndex <= last; ++motionIndex) {
            const CMotion* motion = actRes->GetMotion(action, motionIndex);
            if (!motion || motion->eventId < 0) {
                continue;
            }

            const char* eventName = actRes->GetEventName(motion->eventId);
            if (!eventName || !*eventName) {
                continue;
            }

            TryPlayActorMotionWave(*actor, eventName);
        }
    };

    if (newMotion > oldMotion) {
        playRange(oldMotion + 1, newMotion);
        return;
    }

    if (oldMotion + 1 < motionCount) {
        playRange(oldMotion + 1, motionCount - 1);
    }
    playRange(0, newMotion);
}

void ProcessRenderMotionWaveEvents(CRenderObject* object, CActRes* actRes, int action, int motion)
{
    if (!object || !actRes) {
        return;
    }

    const int motionWaveBaseAction = object->m_baseAction;

    const int motionCount = actRes->GetMotionCount(action);
    if (motionCount <= 0) {
        object->m_oldBaseAction = motionWaveBaseAction;
        object->m_oldMotion = 0;
        return;
    }

    const int clampedMotion = (std::max)(0, (std::min)(motion, motionCount - 1));
    if (object->m_oldBaseAction == motionWaveBaseAction && object->m_oldMotion == clampedMotion) {
        return;
    }

    int previousMotion = object->m_oldMotion;
    if (object->m_oldBaseAction != motionWaveBaseAction) {
        previousMotion = 0;
    }
    previousMotion = (std::max)(0, (std::min)(previousMotion, motionCount - 1));

    const bool profile = DebugLogEnabled(DebugLogPerformance);
    const auto start = profile ? std::chrono::steady_clock::now() : std::chrono::steady_clock::time_point{};
    PlayMotionWaveEvents(object, actRes, action, previousMotion, clampedMotion);
    if (profile) {
        const double ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now()-start).count();
        if (ms >= 0.5) {
            const auto* actor = dynamic_cast<CGameActor*>(object);
            DbgAlways("[MotionWavePerf] gid=%u action=%d motion=%d elapsed=%.3fms\n",
                      actor ? actor->m_gid : 0u, action, clampedMotion, ms);
        }
    }
    object->m_oldBaseAction = motionWaveBaseAction;
    object->m_oldMotion = clampedMotion;
}

void ProcessQueuedHitWave(CGameActor& actor)
{
    if (actor.m_isPlayHitWave == 0) {
        return;
    }

    TryPlayQueuedWaveAtActor(actor, actor.m_hitWaveName);
    actor.m_isPlayHitWave = 0;
}

CGameActor* FindAttacker(u32 gid)
{
    if (gid == 0) {
        return nullptr;
    }
    if (g_world.m_player && (g_world.m_player->m_gid == gid || g_session.m_aid == gid)) {
        return g_world.m_player;
    }
    for (CGameActor* entry : g_world.m_actorList) {
        if (entry && entry->m_gid == gid) {
            return entry;
        }
    }
    return nullptr;
}

bool IsPlayerJob(int job)
{
    return (job >= 0 && job < 28) || (job > 4000 && job < 6000);
}

bool IsEventAID(u32 aid)
{
    return g_serviceType == ServiceKorea && aid >= 0x2C8C7D
        && (aid <= 0x2C8C80 || aid == 2919554);
}

bool IsPortalFallbackJob(int job)
{
    return job == kJobWarpNpc
        || job == kJobWarpPortal
        || job == kJobPreWarpPortal;
}

unsigned int PremultiplyArgb(unsigned int color)
{
    const unsigned int alpha = (color >> 24) & 0xFFu;
    if (alpha == 0u || alpha == 0xFFu) {
        return color;
    }

    const unsigned int red = ((color >> 16) & 0xFFu) * alpha / 255u;
    const unsigned int green = ((color >> 8) & 0xFFu) * alpha / 255u;
    const unsigned int blue = (color & 0xFFu) * alpha / 255u;
    return (alpha << 24) | (red << 16) | (green << 8) | blue;
}

void AlphaBlendArgb(unsigned int& dst, unsigned int src)
{
    const unsigned int srcA = (src >> 24) & 0xFFu;
    if (srcA == 0u) {
        return;
    }
    if (srcA == 0xFFu) {
        dst = src;
        return;
    }

    const unsigned int dstA = (dst >> 24) & 0xFFu;
    const unsigned int srcR = (src >> 16) & 0xFFu;
    const unsigned int srcG = (src >> 8) & 0xFFu;
    const unsigned int srcB = src & 0xFFu;
    const unsigned int dstR = (dst >> 16) & 0xFFu;
    const unsigned int dstG = (dst >> 8) & 0xFFu;
    const unsigned int dstB = dst & 0xFFu;

    const unsigned int invA = 255u - srcA;
    const unsigned int outA = srcA + (dstA * invA) / 255u;
    const unsigned int outR = srcR + (dstR * invA) / 255u;
    const unsigned int outG = srcG + (dstG * invA) / 255u;
    const unsigned int outB = srcB + (dstB * invA) / 255u;
    dst = (outA << 24) | (outR << 16) | (outG << 8) | outB;
}

void DrawFilledCircle(unsigned int* pixels, int width, int height, float centerX, float centerY, float radius, unsigned int color)
{
    if (!pixels || width <= 0 || height <= 0 || radius <= 0.0f) {
        return;
    }

    const int minX = (std::max)(0, static_cast<int>(std::floor(centerX - radius - 1.0f)));
    const int maxX = (std::min)(width - 1, static_cast<int>(std::ceil(centerX + radius + 1.0f)));
    const int minY = (std::max)(0, static_cast<int>(std::floor(centerY - radius - 1.0f)));
    const int maxY = (std::min)(height - 1, static_cast<int>(std::ceil(centerY + radius + 1.0f)));

    for (int y = minY; y <= maxY; ++y) {
        for (int x = minX; x <= maxX; ++x) {
            const float dx = (static_cast<float>(x) + 0.5f) - centerX;
            const float dy = (static_cast<float>(y) + 0.5f) - centerY;
            const float dist = std::sqrt(dx * dx + dy * dy);
            if (dist > radius) {
                continue;
            }

            const float coverage = 1.0f - dist / radius;
            const unsigned int scaledAlpha = static_cast<unsigned int>(((color >> 24) & 0xFFu) * coverage);
            if (scaledAlpha == 0u) {
                continue;
            }

            const unsigned int scaledColor = PremultiplyArgb(
                (scaledAlpha << 24) | (color & 0x00FFFFFFu));
            AlphaBlendArgb(pixels[static_cast<size_t>(y) * static_cast<size_t>(width) + static_cast<size_t>(x)], scaledColor);
        }
    }
}

void DrawRing(unsigned int* pixels, int width, int height, float centerX, float centerY, float radius, float thickness, unsigned int color)
{
    if (!pixels || width <= 0 || height <= 0 || radius <= 0.0f || thickness <= 0.0f) {
        return;
    }

    const float innerRadius = (std::max)(0.0f, radius - thickness * 0.5f);
    const float outerRadius = radius + thickness * 0.5f;
    const int minX = (std::max)(0, static_cast<int>(std::floor(centerX - outerRadius - 1.0f)));
    const int maxX = (std::min)(width - 1, static_cast<int>(std::ceil(centerX + outerRadius + 1.0f)));
    const int minY = (std::max)(0, static_cast<int>(std::floor(centerY - outerRadius - 1.0f)));
    const int maxY = (std::min)(height - 1, static_cast<int>(std::ceil(centerY + outerRadius + 1.0f)));

    for (int y = minY; y <= maxY; ++y) {
        for (int x = minX; x <= maxX; ++x) {
            const float dx = (static_cast<float>(x) + 0.5f) - centerX;
            const float dy = (static_cast<float>(y) + 0.5f) - centerY;
            const float dist = std::sqrt(dx * dx + dy * dy);
            if (dist < innerRadius || dist > outerRadius) {
                continue;
            }

            const float distanceToBand = std::fabs(dist - radius);
            const float coverage = 1.0f - distanceToBand / ((std::max)(0.001f, thickness * 0.5f));
            const unsigned int scaledAlpha = static_cast<unsigned int>(((color >> 24) & 0xFFu) * coverage);
            if (scaledAlpha == 0u) {
                continue;
            }

            const unsigned int scaledColor = PremultiplyArgb(
                (scaledAlpha << 24) | (color & 0x00FFFFFFu));
            AlphaBlendArgb(pixels[static_cast<size_t>(y) * static_cast<size_t>(width) + static_cast<size_t>(x)], scaledColor);
        }
    }
}

bool DrawWarpPortalFallback(BillboardComposeSurface& bitmap, const CPc& actor, int* outJob)
{
    if (actor.m_job == kJobHiddenWarpNpc || !IsPortalFallbackJob(actor.m_job)) {
        return false;
    }

    unsigned int* pixels = bitmap.GetImageData();
    const int width = static_cast<int>(bitmap.GetWidth());
    const int height = static_cast<int>(bitmap.GetHeight());
    if (!pixels || width <= 0 || height <= 0) {
        return false;
    }

    const bool preWarp = actor.m_job == kJobPreWarpPortal;
    const unsigned int ringColor = preWarp ? 0xD0FF9A52u : 0xD05AC8FFu;
    const unsigned int glowColor = preWarp ? 0x60FFB874u : 0x605AC8FFu;
    const unsigned int coreColor = preWarp ? 0x409C5A20u : 0x403088D0u;
    const float centerX = static_cast<float>(width) * 0.5f;
    const float centerY = static_cast<float>(height) * 0.76f;

    DrawFilledCircle(pixels, width, height, centerX, centerY - 2.0f, 20.0f, coreColor);
    DrawRing(pixels, width, height, centerX, centerY, 28.0f, 5.0f, glowColor);
    DrawRing(pixels, width, height, centerX, centerY, 24.0f, 3.0f, ringColor);
    DrawRing(pixels, width, height, centerX, centerY, 16.0f, 2.0f, 0x90FFFFFFu);

    for (int band = 0; band < 4; ++band) {
        const float offset = -12.0f + 8.0f * static_cast<float>(band);
        DrawFilledCircle(pixels, width, height, centerX + offset * 0.35f, centerY - 18.0f - std::fabs(offset) * 0.4f, 5.5f, glowColor);
        DrawFilledCircle(pixels, width, height, centerX + offset * 0.25f, centerY - 32.0f - std::fabs(offset) * 0.8f, 3.5f, 0x50FFFFFFu);
    }

    if (outJob) {
        *outJob = actor.m_job;
    }
    return true;
}

int ResolveDirFromRotationDegrees(float rotationDegrees)
{
    return static_cast<int>((NormalizeAngle360(rotationDegrees) + 22.5f) / 45.0f) & 7;
}

float TileToWorldCoordX(const CWorld* world, int tileX)
{
    const int width = world && world->m_attr ? world->m_attr->m_width : (world && world->m_ground ? world->m_ground->m_width : 0);
    const float zoom = world && world->m_attr ? static_cast<float>(world->m_attr->m_zoom) : (world && world->m_ground ? world->m_ground->m_zoom : 5.0f);
    return (static_cast<float>(tileX) - static_cast<float>(width) * 0.5f) * zoom + zoom * 0.5f;
}

float TileToWorldCoordZ(const CWorld* world, int tileY)
{
    const int height = world && world->m_attr ? world->m_attr->m_height : (world && world->m_ground ? world->m_ground->m_height : 0);
    const float zoom = world && world->m_attr ? static_cast<float>(world->m_attr->m_zoom) : (world && world->m_ground ? world->m_ground->m_zoom : 5.0f);
    return (static_cast<float>(tileY) - static_cast<float>(height) * 0.5f) * zoom + zoom * 0.5f;
}

int ResolveDirFromStepDelta(int dx, int dy)
{
    if (dx == 0 && dy < 0) {
        return 0;
    }
    if (dx > 0 && dy < 0) {
        return 1;
    }
    if (dx > 0 && dy == 0) {
        return 2;
    }
    if (dx > 0 && dy > 0) {
        return 3;
    }
    if (dx == 0 && dy > 0) {
        return 4;
    }
    if (dx < 0 && dy > 0) {
        return 5;
    }
    if (dx < 0 && dy == 0) {
        return 6;
    }
    if (dx < 0 && dy < 0) {
        return 7;
    }
    return g_session.m_playerDir & 7;
}

int ClampDamageNumber(int value)
{
    if (value < 0) {
        return 0;
    }
    if (value > 999999) {
        return 999999;
    }
    return value;
}

int CountDamageDigits(int value)
{
    if (value >= 100000) {
        return 6;
    }
    if (value >= 10000) {
        return 5;
    }
    if (value >= 1000) {
        return 4;
    }
    if (value >= 100) {
        return 3;
    }
    if (value >= 10) {
        return 2;
    }
    return 1;
}

CMsgEffect* SpawnDamageNumberEffect(CGameActor& actor, CGameActor* sourceActor, int value, u32 colorArgb, int kind)
{
    CMsgEffect* effect = new CMsgEffect();
    if (!effect) {
        return nullptr;
    }

    effect->m_colorArgb = colorArgb;
    effect->SendMsg(nullptr, 22, static_cast<int>(actor.m_gid), kind, 0);
    effect->SendMsg(nullptr,
        64,
        reinterpret_cast<msgparam_t>(&actor.m_pos),
        value,
        0);
    effect->SendMsg(&actor, 50, 0, 0, 0);

    if (kind == 22) {
        effect->m_zoom = 0.5f;
        effect->m_orgZoom = 0.5f;
    }

    if (sourceActor) {
        const float dx = actor.m_pos.x - sourceActor->m_pos.x;
        const float dz = actor.m_pos.z - sourceActor->m_pos.z;
        const float lengthSq = dx * dx + dz * dz;
        if (lengthSq > 0.0001f) {
            const float invLength = 0.8f / std::sqrt(lengthSq);
            effect->m_destPos.x = dx * invLength;
            effect->m_destPos.z = dz * invLength;
        }
    }

    g_world.m_gameObjectList.push_back(effect);
    actor.m_msgEffectList.push_back(effect);
    actor.m_lastDamageNumberEffect = effect;
    return effect;
}

void SpawnMissEffect(CGameActor& actor)
{
    CMsgEffect* effect = new CMsgEffect();
    if (!effect) {
        return;
    }

    effect->SendMsg(nullptr, 22, static_cast<int>(actor.m_gid), 13, 0);
    effect->m_isVisible = 1;
    effect->m_stateStartTick = timeGetTime();
    effect->m_pos = actor.m_pos;
    effect->m_pos.y -= 12.0f;
    effect->m_orgPos = effect->m_pos;
    effect->m_zoom = 1.0f;
    effect->m_orgZoom = 1.0f;
    effect->m_colorArgb = 0xFFFFFFFFu;
    effect->m_spriteActionIndex = 0;
    effect->m_spriteMotionIndex = 0;
    effect->SendMsg(&actor, 50, 0, 0, 0);

    g_world.m_gameObjectList.push_back(effect);
    actor.m_msgEffectList.push_back(effect);
}

void SpawnCriticalEffect(CGameActor& actor)
{
    CMsgEffect* effect = new CMsgEffect();
    if (!effect) {
        return;
    }

    CMsgEffect* anchorEffect = actor.m_lastDamageNumberEffect;

    effect->SendMsg(nullptr, 22, static_cast<int>(actor.m_gid), 15, 0);
    effect->m_isVisible = 1;
    effect->m_stateStartTick = anchorEffect ? anchorEffect->m_stateStartTick : timeGetTime();
    effect->m_pos = anchorEffect ? anchorEffect->m_pos : actor.m_pos;
    if (!anchorEffect) {
        effect->m_pos.y -= 12.0f;
    }
    effect->m_orgPos = anchorEffect ? anchorEffect->m_orgPos : effect->m_pos;
    effect->m_destPos = anchorEffect ? anchorEffect->m_destPos : vector3d{};
    effect->m_destPos2 = anchorEffect ? anchorEffect->m_destPos2 : vector3d{};
    effect->m_numberValue = anchorEffect ? anchorEffect->m_numberValue : 0;
    effect->m_zoom = 3.0f;
    effect->m_orgZoom = 3.0f;
    effect->m_colorArgb = 0xFFFFFFFFu;
    effect->m_spriteActionIndex = kDamageBurstAction;
    effect->m_spriteMotionIndex = 0;
    effect->SendMsg(&actor, 50, 0, 0, 0);

    g_world.m_gameObjectList.push_back(effect);
    actor.m_msgEffectList.push_back(effect);
    actor.m_lastDamageNumberEffect = nullptr;
}

void SpawnLuckyDodgeEffect(CGameActor& actor)
{
    CMsgEffect* effect = new CMsgEffect();
    if (!effect) {
        return;
    }

    effect->SendMsg(nullptr, 22, static_cast<int>(actor.m_gid), 17, 0);
    effect->m_isVisible = 1;
    effect->m_stateStartTick = timeGetTime();
    effect->m_pos = actor.m_pos;
    effect->m_pos.y -= 12.0f;
    effect->m_orgPos = effect->m_pos;
    effect->m_zoom = 1.0f;
    effect->m_orgZoom = 1.0f;
    effect->m_colorArgb = 0xFFFFFFFFu;
    effect->m_spriteActionIndex = 3;
    effect->m_spriteMotionIndex = 0;
    effect->SendMsg(&actor, 50, 0, 0, 0);

    g_world.m_gameObjectList.push_back(effect);
    actor.m_msgEffectList.push_back(effect);
}

constexpr int kAttachedActorSpriteMsgEffectType = 203;
constexpr const char* kEffectSpriteRoot = "data\\sprite\\\xC0\xCC\xC6\xD1\xC6\xAE\\";

const char* ResolveCartEffectStem(int effectType)
{
    switch (effectType) {
    case 1:
        return "\xBC\xD5\xBC\xF6\xB7\xB9";
    case 0x10:
        return "\xBC\xD5\xBC\xF6\xB7\xB9" "1";
    case 0x11:
        return "\xBC\xD5\xBC\xF6\xB7\xB9" "2";
    case 0x12:
        return "\xBC\xD5\xBC\xF6\xB7\xB9" "3";
    case 0x13:
        return "\xBC\xD5\xBC\xF6\xB7\xB9" "4";
    case 0x15:
        return "\xBD\xB4\xB3\xEB\xBC\xD5\xBC\xF6\xB7\xB9";
    case 0x19:
        return "\xBA\xA3\xC0\xCC\xBA\xF1\xBC\xD5\xBC\xF6\xB7\xB9";
    case 0x1A:
        return "\xBA\xA3\xC0\xCC\xBA\xF1\xBC\xD5\xBC\xF6\xB7\xB9" "1";
    case 0x1B:
        return "\xBA\xA3\xC0\xCC\xBA\xF1\xBC\xD5\xBC\xF6\xB7\xB9" "2";
    case 0x1C:
        return "\xBA\xA3\xC0\xCC\xBA\xF1\xBC\xD5\xBC\xF6\xB7\xB9" "3";
    case 0x1D:
        return "\xBA\xA3\xC0\xCC\xBA\xF1\xBC\xD5\xBC\xF6\xB7\xB9" "4";
    case 0x1E:
        return "\xBA\xA3\xC0\xCC\xBA\xF1\xBD\xB4\xB3\xEB\xBC\xD5\xBC\xF6\xB7\xB9";
    default:
        return nullptr;
    }
}

std::string BuildCartEffectPath(int effectType, const char* extension)
{
    const char* stem = ResolveCartEffectStem(effectType);
    if (!stem || !extension) {
        return {};
    }

    std::string path = kEffectSpriteRoot;
    path += stem;
    path += extension;
    return path;
}

bool IsLiveMsgEffectObject(const CMsgEffect* effect)
{
    if (!effect) {
        return false;
    }

    const auto it = std::find(g_world.m_gameObjectList.begin(), g_world.m_gameObjectList.end(),
        static_cast<const CGameObject*>(effect));
    return it != g_world.m_gameObjectList.end();
}

void DetachOwnedMsgEffect(CGameActor& actor, CMsgEffect* effect)
{
    if (!effect) {
        return;
    }

    actor.DeleteMatchingEffect(effect);
    effect->SendMsg(&actor, 49, 0, 0, 0);
    effect->SendMsg(&actor, 53, 0, 0, 0);
}

void DestroyAttachedMsgEffect(CGameActor& actor, CMsgEffect** effectSlot)
{
    if (!effectSlot || !*effectSlot) {
        return;
    }

    CMsgEffect* effect = *effectSlot;
    DetachOwnedMsgEffect(actor, effect);
    *effectSlot = nullptr;
}

void SpawnCartEffect(CGameActor& actor, int effectType)
{
    const std::string actPath = BuildCartEffectPath(effectType, ".act");
    const std::string sprPath = BuildCartEffectPath(effectType, ".spr");
    if (actPath.empty() || sprPath.empty()) {
        return;
    }

    CActRes* actRes = g_resMgr.GetAs<CActRes>(actPath.c_str());
    CSprRes* sprRes = g_resMgr.GetAs<CSprRes>(sprPath.c_str());
    if (!actRes || !sprRes) {
        DbgError("[CartEffect] resource load failed gid=%u effectType=%d spr='%s' act='%s'\n",
            static_cast<unsigned int>(actor.m_gid),
            effectType,
            sprPath.c_str(),
            actPath.c_str());
        return;
    }

    DestroyAttachedMsgEffect(actor, &actor.m_cartEffect);

    CMsgEffect* effect = new CMsgEffect();
    if (!effect) {
        return;
    }

    effect->SendMsg(nullptr, 22, static_cast<int>(actor.m_gid), kAttachedActorSpriteMsgEffectType, 0);
    effect->m_isVisible = 1;
    effect->m_stateStartTick = timeGetTime();
    effect->m_pos = actor.m_pos;
    effect->m_orgPos = actor.m_pos;
    effect->m_zoom = 1.0f;
    effect->m_orgZoom = 1.0f;
    // Ref cart effects use SetAction(..., 4, 1), so distance-based
    // motion advances at one quarter of the raw cadence.
    effect->m_colorArgb = 0xFFFFFFFFu;
    effect->m_spriteActionIndex = 0;
    effect->m_spriteMotionIndex = 0;
    effect->m_customSpritePath = sprPath;
    effect->m_customActPath = actPath;
    effect->SendMsg(&actor, 50, 0, 0, 0);

    g_world.m_gameObjectList.push_back(effect);
    actor.m_msgEffectList.push_back(effect);
    actor.m_cartEffect = effect;
    DbgLog("[CartEffect] spawn gid=%u effect=%p type=%d pos=(%.2f,%.2f,%.2f) spr='%s' act='%s'\n",
        static_cast<unsigned int>(actor.m_gid),
        static_cast<void*>(effect),
        effectType,
        actor.m_pos.x,
        actor.m_pos.y,
        actor.m_pos.z,
        sprPath.c_str(),
        actPath.c_str());
}

void MakeDamageNumber(CGameActor& actor, CGameActor* sourceActor, int value, u32 colorArgb, int kind)
{
    const int clampedValue = ClampDamageNumber(value);
    if (kind == 22) {
        actor.DeleteTotalNumber(kind);
    }

    SpawnDamageNumberEffect(actor, sourceActor, clampedValue, colorArgb, kind);
}

bool FindActivePathSegment(const CPathInfo& path, u32 now, size_t* outStartIndex)
{
    if (path.m_cells.size() < 2 || !outStartIndex) {
        return false;
    }

    for (size_t index = 1; index < path.m_cells.size(); ++index) {
        if (ro::timer::TickDelta(now, path.m_cells[index].arrivalTime) < 0) {
            *outStartIndex = index - 1;
            return true;
        }
    }

    *outStartIndex = path.m_cells.size() - 2;
    return true;
}

bool InterpolatePathPosition(const CGameActor& actor, u32 now, vector3d* outPos)
{
    if (!outPos || actor.m_path.m_cells.empty()) {
        return false;
    }

    const CWorld* world = &g_world;
    if (actor.m_path.m_cells.size() == 1) {
        const PathCell& cell = actor.m_path.m_cells.front();
        outPos->x = TileToWorldCoordX(world, cell.x);
        outPos->z = TileToWorldCoordZ(world, cell.y);
        outPos->y = world->m_attr ? world->m_attr->GetHeight(outPos->x, outPos->z) : 0.0f;
        return true;
    }

    if (ro::timer::TickDelta(now, actor.m_path.m_cells.back().arrivalTime) >= 0) {
        const PathCell& cell = actor.m_path.m_cells.back();
        outPos->x = TileToWorldCoordX(world, cell.x);
        outPos->z = TileToWorldCoordZ(world, cell.y);
        outPos->y = world->m_attr ? world->m_attr->GetHeight(outPos->x, outPos->z) : 0.0f;
        return true;
    }

    size_t startIndex = 0;
    if (!FindActivePathSegment(actor.m_path, now, &startIndex)) {
        return false;
    }

    const PathCell& startCell = actor.m_path.m_cells[startIndex];
    const PathCell& endCell = actor.m_path.m_cells[startIndex + 1];
    const u32 startTime = startCell.arrivalTime;
    const u32 endTime = endCell.arrivalTime;
    const float duration = static_cast<float>((std::max)(1u, endTime - startTime));
    const float ratio = static_cast<float>(ro::timer::TickDelta(now, startTime)) / duration;
    const float clamped = (std::max)(0.0f, (std::min)(1.0f, ratio));

    const float startX = startIndex == 0 ? actor.m_moveStartPos.x : TileToWorldCoordX(world, startCell.x);
    const float startZ = startIndex == 0 ? actor.m_moveStartPos.z : TileToWorldCoordZ(world, startCell.y);
    const float endX = TileToWorldCoordX(world, endCell.x);
    const float endZ = TileToWorldCoordZ(world, endCell.y);

    outPos->x = startX + (endX - startX) * clamped;
    outPos->z = startZ + (endZ - startZ) * clamped;
    outPos->y = world->m_attr ? world->m_attr->GetHeight(outPos->x, outPos->z) : 0.0f;
    return true;
}

int ResolvePcFacingDir(const CPc* actor)
{
    if (!actor) {
        return g_session.m_playerDir & 7;
    }

    if (std::isfinite(actor->m_roty)) {
        return const_cast<CPc*>(actor)->Get8Dir(actor->m_roty);
    }

    return g_session.m_playerDir & 7;
}

struct SharedNonPcBillboardKey {
    int job = 0;
    int action = 0;
    int motion = 0;

    bool operator<(const SharedNonPcBillboardKey& other) const
    {
        if (job != other.job) {
            return job < other.job;
        }
        if (action != other.action) {
            return action < other.action;
        }
        return motion < other.motion;
    }
};

struct SharedNonPcBillboardValue {
    CTexture* texture = nullptr;
    tagRECT opaqueBounds{};
    int width = 0;
    int height = 0;
    int anchorX = kPlayerBillboardAnchorX;
    int anchorY = kPlayerBillboardAnchorY;
};

struct SharedNonPcBillboardStripKey {
    int job = 0;
    int action = 0;

    bool operator<(const SharedNonPcBillboardStripKey& other) const
    {
        return job != other.job ? job < other.job : action < other.action;
    }
};

std::map<SharedNonPcBillboardKey, SharedNonPcBillboardValue>& GetSharedNonPcBillboardCache()
{
    static std::map<SharedNonPcBillboardKey, SharedNonPcBillboardValue> cache;
    return cache;
}

std::map<SharedNonPcBillboardStripKey, BillboardWarmupProgress>& GetNonPcBillboardWarmupProgress()
{
    static std::map<SharedNonPcBillboardStripKey, BillboardWarmupProgress> progress;
    return progress;
}

struct SharedPlayerBillboardKey {
    int job = 0;
    int sex = 0;
    int head = 0;
    int bodyPalette = 0;
    int headPalette = 0;
    int accessoryBottom = 0;
    int accessoryMid = 0;
    int accessoryTop = 0;
    int weapon = 0;
    int shield = 0;
    int action = 0;
    int motion = 0;

    bool operator<(const SharedPlayerBillboardKey& other) const
    {
        if (job != other.job) {
            return job < other.job;
        }
        if (sex != other.sex) {
            return sex < other.sex;
        }
        if (head != other.head) {
            return head < other.head;
        }
        if (bodyPalette != other.bodyPalette) {
            return bodyPalette < other.bodyPalette;
        }
        if (headPalette != other.headPalette) {
            return headPalette < other.headPalette;
        }
        if (accessoryBottom != other.accessoryBottom) {
            return accessoryBottom < other.accessoryBottom;
        }
        if (accessoryMid != other.accessoryMid) {
            return accessoryMid < other.accessoryMid;
        }
        if (accessoryTop != other.accessoryTop) {
            return accessoryTop < other.accessoryTop;
        }
        if (weapon != other.weapon) {
            return weapon < other.weapon;
        }
        if (shield != other.shield) {
            return shield < other.shield;
        }
        if (action != other.action) {
            return action < other.action;
        }
        return motion < other.motion;
    }
};

using SharedPlayerBillboardValue = SharedNonPcBillboardValue;

bool ResolveCachedNonPcResourcesForActor(CPc& actor, CActRes** outActRes, CSprRes** outSprRes);

using ro::FindOpaqueBounds;

struct NonPcBillboardComposeConfig {
    int width = kPlayerBillboardComposeWidth;
    int height = kPlayerBillboardComposeHeight;
    int anchorX = kPlayerBillboardAnchorX;
    int anchorY = kPlayerBillboardAnchorY;
};

bool ResolveNonPcBillboardMotion(const CPc& actor,
    int bodyAction,
    int motion,
    CActRes** outActRes,
    CSprRes** outSprRes,
    const CMotion** outMotion)
{
    if (!outActRes || !outSprRes || !outMotion) {
        return false;
    }

    *outActRes = nullptr;
    *outSprRes = nullptr;
    *outMotion = nullptr;

    CActRes* actRes = nullptr;
    CSprRes* sprRes = nullptr;
    if (!ResolveCachedNonPcResourcesForActor(const_cast<CPc&>(actor), &actRes, &sprRes) || !actRes || !sprRes) {
        return false;
    }

    int resolvedAction = bodyAction;
    if (actRes->GetMotionCount(resolvedAction) <= 0 && resolvedAction >= 8) {
        resolvedAction -= 8;
    }
    if (actRes->GetMotionCount(resolvedAction) <= 0) {
        resolvedAction = 0;
    }
    if (actRes->GetMotionCount(resolvedAction) <= 0) {
        return false;
    }

    const CMotion* spriteMotion = actRes->GetMotion(resolvedAction, motion);
    if (!spriteMotion) {
        spriteMotion = actRes->GetMotion(resolvedAction, 0);
    }
    if (!spriteMotion) {
        return false;
    }

    *outActRes = actRes;
    *outSprRes = sprRes;
    *outMotion = spriteMotion;
    return true;
}

bool ResolveNonPcBillboardComposeConfig(const CPc& actor,
    int bodyAction,
    int motion,
    NonPcBillboardComposeConfig* outConfig)
{
    if (!outConfig) {
        return false;
    }

    // Humanoid mercs layer head/weapon like PCs (RenderMercenary); use the PC canvas.
    const int displayJob = ResolveDisplayJob(actor);
    if (displayJob >= 6017 && displayJob <= 6046) {
        outConfig->width = kPlayerBillboardComposeWidth;
        outConfig->height = kPlayerBillboardComposeHeight;
        outConfig->anchorX = kPlayerBillboardAnchorX;
        outConfig->anchorY = kPlayerBillboardAnchorY;
        return true;
    }

    CActRes* actRes = nullptr;
    CSprRes* sprRes = nullptr;
    const CMotion* spriteMotion = nullptr;
    if (!ResolveNonPcBillboardMotion(actor, bodyAction, motion, &actRes, &sprRes, &spriteMotion)) {
        return false;
    }

    RECT clipBounds{};
    if (!ComputeMotionClipBounds(sprRes, spriteMotion, &clipBounds)) {
        return false;
    }

    const int clipLeft = static_cast<int>(clipBounds.left);
    const int clipTop = static_cast<int>(clipBounds.top);
    const int clipRight = static_cast<int>(clipBounds.right);
    const int clipBottom = static_cast<int>(clipBounds.bottom);

    const int composeLeft = (std::min)(clipLeft, 0);
    const int composeRight = (std::max)(clipRight, 1);
    const int composeTop = (std::min)(clipTop, 0);
    const int composeBottom = (std::max)(clipBottom, 1);

    outConfig->width = (std::max)(1, composeRight - composeLeft);
    outConfig->height = (std::max)(1, composeBottom - composeTop);
    outConfig->anchorX = -composeLeft;
    outConfig->anchorY = -composeTop;
    return true;
}
bool DrawPcBillboard(BillboardComposeSurface& bitmap,
    const CPc& actor,
    int drawX,
    int drawY,
    int bodyAction,
    int headMotion,
    int* outJob,
    int* outHead,
    int* outSex,
    int* outBodyPalette,
    int* outHeadPalette,
    std::array<BillboardComposeSurface*, CPc::lightLayerCount>* auraLayers = nullptr);

struct SharedPlayerBillboardStripKey {
    int job = 0;
    int sex = 0;
    int head = 0;
    int bodyPalette = 0;
    int headPalette = 0;
    int accessoryBottom = 0;
    int accessoryMid = 0;
    int accessoryTop = 0;
    int weapon = 0;
    int shield = 0;
    int action = 0;

    bool operator<(const SharedPlayerBillboardStripKey& other) const
    {
        if (job != other.job) {
            return job < other.job;
        }
        if (sex != other.sex) {
            return sex < other.sex;
        }
        if (head != other.head) {
            return head < other.head;
        }
        if (bodyPalette != other.bodyPalette) {
            return bodyPalette < other.bodyPalette;
        }
        if (headPalette != other.headPalette) {
            return headPalette < other.headPalette;
        }
        if (accessoryBottom != other.accessoryBottom) {
            return accessoryBottom < other.accessoryBottom;
        }
        if (accessoryMid != other.accessoryMid) {
            return accessoryMid < other.accessoryMid;
        }
        if (accessoryTop != other.accessoryTop) {
            return accessoryTop < other.accessoryTop;
        }
        if (weapon != other.weapon) {
            return weapon < other.weapon;
        }
        if (shield != other.shield) {
            return shield < other.shield;
        }
        return action < other.action;
    }
};

std::map<SharedPlayerBillboardKey, SharedPlayerBillboardValue>& GetSharedPlayerBillboardCache()
{
    static std::map<SharedPlayerBillboardKey, SharedPlayerBillboardValue> cache;
    return cache;
}

std::map<SharedPlayerBillboardStripKey, BillboardWarmupProgress>& GetPlayerBillboardWarmupProgress()
{
    static std::map<SharedPlayerBillboardStripKey, BillboardWarmupProgress> progress;
    return progress;
}

SharedPlayerBillboardKey BuildSharedPlayerBillboardKey(const CPc& actor, int displayJob, int sex)
{
    return SharedPlayerBillboardKey{
        displayJob,
        sex,
        actor.m_head,
        actor.m_bodyPalette,
        actor.m_headPalette,
        actor.m_accessory,
        actor.m_accessory3,
        actor.m_accessory2,
        actor.m_weapon,
        actor.m_shield,
        0,
        0,
    };
}

bool PopulateSharedPlayerBillboardFrame(CPc& actor,
    const SharedPlayerBillboardKey& sharedPlayerKey,
    int displayJob,
    int sex,
    int bodyAction,
    int motionIndex)
{
    SharedPlayerBillboardKey frameKey = sharedPlayerKey;
    frameKey.action = bodyAction;
    frameKey.motion = motionIndex;

    auto& sharedCache = GetSharedPlayerBillboardCache();
    if (sharedCache.find(frameKey) != sharedCache.end()) {
        return true;
    }

    BillboardComposeSurface stripSurface(kPlayerBillboardComposeWidth, kPlayerBillboardComposeHeight);

    int stripResolvedJob = -1;
    int stripResolvedHead = -1;
    int stripResolvedSex = -1;
    int stripResolvedBodyPalette = -1;
    int stripResolvedHeadPalette = -1;
    if (!DrawPcBillboard(stripSurface,
            actor,
            kPlayerBillboardAnchorX,
            kPlayerBillboardAnchorY,
            bodyAction,
            motionIndex,
            &stripResolvedJob,
            &stripResolvedHead,
            &stripResolvedSex,
            &stripResolvedBodyPalette,
            &stripResolvedHeadPalette)) {
        return false;
    }

    tagRECT stripOpaqueBounds{};
    if (!FindOpaqueBounds(stripSurface.GetImageData(),
            static_cast<int>(stripSurface.GetWidth()),
            static_cast<int>(stripSurface.GetHeight()),
            &stripOpaqueBounds)) {
        return false;
    }

    auto* stripPixels = stripSurface.PrepareUpload(stripOpaqueBounds);

    CTexture* stripTexture = new CTexture();
    if (!stripTexture) {
        return false;
    }
    if (!stripTexture->Create(kPlayerBillboardComposeWidth, kPlayerBillboardComposeHeight, PF_A8R8G8B8)) {
        delete stripTexture;
        return false;
    }

    SetActorBillboardDebugName(stripTexture,
        actor.m_gid,
        displayJob,
        bodyAction,
        motionIndex,
        true);
    stripTexture->SetCoverageMask(stripPixels, kPlayerBillboardComposeWidth, kPlayerBillboardComposeHeight, 128);
    stripTexture->Update(0,
        0,
        kPlayerBillboardComposeWidth,
        kPlayerBillboardComposeHeight,
        stripPixels,
        true,
        kPlayerBillboardComposeWidth * static_cast<int>(sizeof(unsigned int)));

    SharedPlayerBillboardValue stripValue{};
    stripValue.texture = stripTexture;
    stripValue.opaqueBounds = stripOpaqueBounds;
    stripValue.width = kPlayerBillboardComposeWidth;
    stripValue.height = kPlayerBillboardComposeHeight;
    stripValue.anchorX = kPlayerBillboardAnchorX;
    stripValue.anchorY = kPlayerBillboardAnchorY;
    sharedCache[frameKey] = stripValue;
    return true;
}

bool PrimePlayerBillboardStrip(CPc& actor, CActRes* bodyActRes,
    const SharedPlayerBillboardKey& sharedPlayerKey,
    int displayJob,
    int sex,
    int bodyAction,
    int currentMotion)
{
    const int motionCount = bodyActRes ? bodyActRes->GetMotionCount(bodyAction) : 0;
    if (motionCount <= 1 || motionCount > kSharedPlayerWarmupMotionLimit
        || currentMotion < -1 || currentMotion >= motionCount) {
        return false;
    }

    SharedPlayerBillboardStripKey stripKey{
        sharedPlayerKey.job,
        sharedPlayerKey.sex,
        sharedPlayerKey.head,
        sharedPlayerKey.bodyPalette,
        sharedPlayerKey.headPalette,
        sharedPlayerKey.accessoryBottom,
        sharedPlayerKey.accessoryMid,
        sharedPlayerKey.accessoryTop,
        sharedPlayerKey.weapon,
        sharedPlayerKey.shield,
        bodyAction,
    };

    auto& progress = GetPlayerBillboardWarmupProgress()[stripKey];
    if (progress.motionCount != motionCount) {
        progress.Start(motionCount, currentMotion);
    }
    auto& sharedCache = GetSharedPlayerBillboardCache();
    const BillboardWarmupProgress saved = progress;
    for (int motion = progress.Next(); motion >= 0; motion = progress.Next()) {
        SharedPlayerBillboardKey frameKey = sharedPlayerKey;
        frameKey.action = bodyAction;
        frameKey.motion = motion;
        if (sharedCache.find(frameKey) != sharedCache.end()) {
            continue;
        }
        if (!AllowActorBillboardCompose(false)) {
            progress = saved;
            return false;
        }
        PopulateSharedPlayerBillboardFrame(actor, sharedPlayerKey, displayJob, sex, bodyAction, motion);
        return true;
    }
    return false;
}

struct SharedItemBillboardKey {
    u32 itemId = 0;
    u8 identified = 0;
    int motion = 0;

    bool operator<(const SharedItemBillboardKey& other) const
    {
        if (itemId != other.itemId) {
            return itemId < other.itemId;
        }
        if (identified != other.identified) {
            return identified < other.identified;
        }
        return motion < other.motion;
    }
};

struct SharedItemBillboardValue {
    CTexture* texture = nullptr;
    tagRECT opaqueBounds{};
    int width = 0;
    int height = 0;
    int anchorX = kItemBillboardAnchorX;
    int anchorY = kItemBillboardAnchorY;
};

std::map<SharedItemBillboardKey, SharedItemBillboardValue>& GetSharedItemBillboardCache()
{
    static std::map<SharedItemBillboardKey, SharedItemBillboardValue> cache;
    return cache;
}

void ReleaseActorBillboardTexture(CPc& actor)
{
    if (actor.m_billboardTextureOwned && actor.m_billboardTexture) {
        delete actor.m_billboardTexture;
    }
    actor.m_billboardTexture = nullptr;
    actor.m_billboardTextureOwned = 0;
    for (CTexture*& texture : actor.m_lightLayerTextures) {
        delete texture;
        texture = nullptr;
    }
    std::fill(std::begin(actor.m_lightLayerBounds), std::end(actor.m_lightLayerBounds), tagRECT{});
    actor.m_cachedLightMask = 0;
    actor.m_lightLayerWidth = 0;
    actor.m_lightLayerHeight = 0;
}

} // namespace

void SetRuntimeActorCameraLongitude(float longitude)
{
    g_runtimeActorCameraLongitude = longitude;
}

int CGameObject::Get8Dir(float rot)
{
    return ResolveEightDirectionFromLongitude(ResolveRuntimeActorLongitudeForDirection(rot), false);
}

int CGameActor::Get8Dir(float rot)
{
    return ResolveEightDirectionFromLongitude(
        ResolveRuntimeActorLongitudeForDirection(rot),
        ShouldUseRoundedDirectionForActor(this));
}

namespace {

int ResolvePcMotionIndex(const CPc* actor, int action, const std::string& bodyActName, CActRes* bodyActRes)
{
    if (!actor || !actor->m_isMoving) {
        return 0;
    }

    if (!bodyActRes) bodyActRes = g_resMgr.GetAs<CActRes>(bodyActName.c_str());
    if (!bodyActRes) {
        return 0;
    }

    const int motionCount = bodyActRes->GetMotionCount(action);
    if (actor->IsMotionFrozen()) {
        return std::clamp(actor->m_curMotion, 0, (std::max)(0, motionCount - 1));
    }
    if (motionCount <= 1) {
        return 0;
    }

    const float motionDelay = (std::max)(0.0001f, bodyActRes->GetDelay(action));
    const int motion = static_cast<int>(actor->m_dist * 1.48f / motionDelay);
    if (motion < 0) {
        return 0;
    }
    return motion % motionCount;
}

int ResolveAvailableActionIndex(CActRes* actRes, int action)
{
    if (!actRes) {
        return -1;
    }

    if (actRes->GetMotionCount(action) > 0) {
        return action;
    }

    const int familyBase = action & ~7;
    if (familyBase != action && familyBase >= 0 && actRes->GetMotionCount(familyBase) > 0) {
        return familyBase;
    }

    for (int candidate = familyBase - 8; candidate >= 0; candidate -= 8) {
        if (actRes->GetMotionCount(candidate) > 0) {
            return candidate;
        }
    }

    return -1;
}

int ResolveTimedMotionIndex(const CGameActor& actor, CActRes* actRes, int action)
{
    if (!actRes) {
        return 0;
    }

    const int resolvedAction = ResolveAvailableActionIndex(actRes, action);
    if (resolvedAction < 0) {
        return 0;
    }

    const int motionCount = actRes->GetMotionCount(resolvedAction);
    if (actor.IsMotionFrozen()) {
        return std::clamp(actor.m_curMotion, 0, (std::max)(0, motionCount - 1));
    }
    if (motionCount <= 1) {
        return 0;
    }

    const u32 startTick = actor.m_stateStartTick != 0 ? actor.m_stateStartTick : timeGetTime();
    const u32 elapsedMs = timeGetTime() - startTick;
    const float stateTicks = static_cast<float>(elapsedMs) * 0.041666668f;
    const float actionDelay = actRes->GetDelay(resolvedAction);
    const bool useScaledAttackTiming = (actor.m_stateId == kAttackStateId || actor.m_stateId == kSecondAttackStateId)
        && actor.m_attackMotion >= 0.0f
        && actor.m_motionSpeed > 0.0f;
    const bool useDeathTiming = actor.m_stateId == kDeathStateId;
    const float motionDelay = useScaledAttackTiming
        ? actor.m_motionSpeed
        : (useDeathTiming
            ? (std::max)(kDefaultMotionDelay, actionDelay)
            : (std::max)(0.0001f, actionDelay));
    const int motion = static_cast<int>(stateTicks / motionDelay);
    if (motion < 0) {
        return 0;
    }

    if (useDeathTiming) {
        return (std::min)(motion, motionCount - 1);
    }

    return motion % motionCount;
}

bool IsTransientActionActive(const CGameActor& actor, CActRes* actRes, int action)
{
    if (!actRes || action <= 0) {
        return false;
    }

    // ProcessForcedMotion owns the lifetime of a forced pose. The ordinary
    // state clock may belong to an earlier attack or to the idle animation.
    if (actor.m_isForceState || actor.m_isForceState2 || actor.m_isForceState3) {
        return ResolveAvailableActionIndex(actRes, action) >= 0;
    }

    const int actionBand = action & ~7;
    if (actor.m_stateId == 0 && (actionBand == 0 || actionBand == 8 || actionBand == 16)) {
        return false;
    }
    if (actor.m_stateStartTick == 0) {
        return false;
    }

    // The walk clip owns the sprite only while the actor is still in the move
    // state. A skill pose that starts before that flag is cleared must still
    // play; treating it as inactive freezes the last walk frame and then
    // cancels the pose.
    if (actor.m_stateId == kMoveStateId && actor.m_isMoving) {
        return false;
    }

    const int resolvedAction = ResolveAvailableActionIndex(actRes, action);
    if (resolvedAction < 0) {
        return false;
    }

    // The idle state advances one-shot actions such as pet Performance with
    // m_motionSpeed. Keep rendering those frames until it restores the idle action.
    if (actor.m_stateId == 0 && actor.m_motionType == 1) {
        return true;
    }

    // Ref CPc::SetState(8) holds action 96; ProcessState(8) does not end it
    // when the clip finishes. Keep that pose until a server state transition.
    if (actor.m_stateId == kGameActorCastingStateId) {
        return true;
    }

    const int motionCount = (std::max)(1, actRes->GetMotionCount(resolvedAction));
    const float actionDelay = actRes->GetDelay(resolvedAction);
    const bool useScaledAttackTiming = (actor.m_stateId == kAttackStateId || actor.m_stateId == kSecondAttackStateId)
        && actor.m_attackMotion >= 0.0f
        && actor.m_motionSpeed > 0.0f;
    const bool useDeathTiming = actor.m_stateId == kDeathStateId;
    const float motionDelay = useScaledAttackTiming
        ? actor.m_motionSpeed
        : (useDeathTiming
            ? (std::max)(kDefaultMotionDelay, actionDelay)
            : (std::max)(0.0001f, actionDelay));
    const float totalDurationMs = static_cast<float>(motionCount) * motionDelay * 24.0f;
    const u32 startTick = actor.m_stateStartTick != 0 ? actor.m_stateStartTick : timeGetTime();
    const u32 elapsedMs = timeGetTime() - startTick;

    if (useDeathTiming) {
        return actor.m_vanishTime == 0 || ro::timer::TickDelta(actor.m_vanishTime, timeGetTime()) > 0;
    }

    return static_cast<float>(elapsedMs) <= totalDurationMs + 50.0f;
}

CActRes* ResolveRuntimeActorActRes(CRenderObject* object);

// Instant skills keep the actor in the attack/skill state until the motion
// clip ends. The billboard drops that clip on its own timer; staying in the
// state after that is the extra movement lock.
bool SkillPoseOutlastedVisibleMotion(CGameActor& actor)
{
    if (actor.m_stateStartTick == 0) {
        return false;
    }
    const u32 elapsed = timeGetTime() - actor.m_stateStartTick;
    if (elapsed < 50u) {
        return false;
    }
    CActRes* actRes = ResolveRuntimeActorActRes(&actor);
    if (!actRes) {
        return elapsed > 200u;
    }
    return !IsTransientActionActive(actor, actRes, actor.m_curAction);
}

int ResolveSpriteMotionIndex(const CGameActor& actor, CActRes* actRes, int action)
{
    if (!actRes) {
        return 0;
    }

    int resolvedAction = action;
    int motionCount = actRes->GetMotionCount(resolvedAction);
    if (motionCount <= 1 && resolvedAction >= 8) {
        resolvedAction -= 8;
        motionCount = actRes->GetMotionCount(resolvedAction);
    }
    if (actor.IsMotionFrozen()) {
        return std::clamp(actor.m_curMotion, 0, (std::max)(0, motionCount - 1));
    }
    if (motionCount <= 1) {
        return 0;
    }

    if (!actor.m_isMoving) {
        return ResolveTimedMotionIndex(actor, actRes, resolvedAction);
    }

    const float motionDelay = (std::max)(0.0001f, actRes->GetDelay(resolvedAction));
    const int motion = static_cast<int>(actor.m_dist * 1.48f / motionDelay);
    if (motion < 0) {
        return 0;
    }
    return motion % motionCount;
}

int ResolvePcBodyActionFromView(float cameraLongitude, float actorRotationDegrees)
{
    const float longitude = NormalizeAngle360(-cameraLongitude - actorRotationDegrees);
    if (longitude < 22.5f || longitude > 337.5f) {
        return 0;
    }
    return static_cast<int>((longitude + 22.5f) / 45.0f) & 7;
}

float NormalizeSignedAngle180(float angle)
{
    angle = std::fmod(angle, 360.0f);
    if (angle > 180.0f) {
        angle -= 360.0f;
    } else if (angle < -180.0f) {
        angle += 360.0f;
    }
    return angle;
}

int ResolvePcBodyActionFromViewStable(float cameraLongitude, float actorRotationDegrees, int previousDir)
{
    const float longitude = NormalizeAngle360(-cameraLongitude - actorRotationDegrees);
    const int resolvedDir = ResolvePcBodyActionFromView(cameraLongitude, actorRotationDegrees);
    if (previousDir < 0 || previousDir > 7) {
        return resolvedDir;
    }

    constexpr float kDirectionHysteresisDeg = 6.0f;
    const float previousCenter = static_cast<float>(previousDir) * 45.0f;
    const float deltaToPrevious = std::fabs(NormalizeSignedAngle180(longitude - previousCenter));
    if (deltaToPrevious <= 22.5f + kDirectionHysteresisDeg) {
        return previousDir;
    }
    return resolvedDir;
}

int ResolveActionDirFromView(float cameraLongitude, float actorRotationDegrees, bool useRoundedPlayerDirs)
{
    const float longitude = NormalizeAngle360(-cameraLongitude - actorRotationDegrees);
    if (useRoundedPlayerDirs) {
        if (longitude < 22.5f || longitude > 337.5f) {
            return 0;
        }
        return static_cast<int>((longitude + 22.5f) / 45.0f) & 7;
    }

    return static_cast<int>(longitude / 45.0f) & 7;
}

int ResolveDirectionalActionFromView(CActRes* actRes,
    const CGameActor& actor,
    float cameraLongitude,
    bool isPlayerStyleActor)
{
    const bool useRoundedPlayerDirs = isPlayerStyleActor
        && (actor.m_baseAction == 0 || actor.m_baseAction == 8 || actor.m_baseAction == 16);
    const int directionalAction = actor.m_baseAction
        + ResolveActionDirFromView(cameraLongitude, actor.m_roty, useRoundedPlayerDirs);

    const int resolvedDirectionalAction = ResolveAvailableActionIndex(actRes, directionalAction);
    if (resolvedDirectionalAction >= 0) {
        return resolvedDirectionalAction;
    }

    const int resolvedBaseAction = ResolveAvailableActionIndex(actRes, actor.m_baseAction);
    if (resolvedBaseAction >= 0) {
        return resolvedBaseAction;
    }

    return directionalAction;
}

int ResolveTransientBillboardAction(CActRes* actRes,
    const CGameActor& actor,
    float cameraLongitude,
    bool isPlayerStyleActor)
{
    if (!actRes) {
        return actor.m_baseAction;
    }

    return ResolveDirectionalActionFromView(actRes, actor, cameraLongitude, isPlayerStyleActor);
}

void ResolveTransientSpriteState(const CGameActor& actor,
    CActRes* actRes,
    float cameraLongitude,
    bool isPlayerStyleActor,
    int* outAction,
    int* outMotion)
{
    if (!outAction || !outMotion) {
        return;
    }

    if (!actRes) {
        *outAction = actor.m_baseAction;
        *outMotion = 0;
        return;
    }

    const int resolvedAction = ResolveTransientBillboardAction(actRes, actor, cameraLongitude, isPlayerStyleActor);
    *outAction = resolvedAction;

    const int motionCount = actRes->GetMotionCount(resolvedAction);
    if (motionCount <= 0) {
        *outMotion = 0;
        return;
    }

    if (actor.m_isMotionFinished || actor.IsMotionFrozen()) {
        *outMotion = (std::min)(actor.m_curMotion, motionCount - 1);
        return;
    }

    const u32 startTick = actor.m_stateStartTick != 0 ? actor.m_stateStartTick : timeGetTime();
    const float stateTicks = static_cast<float>(timeGetTime() - startTick) * 0.041666668f;
    const float motionSpeed = (std::max)(kDefaultMotionSpeedFactor, actor.m_motionSpeed);

    if (actor.m_motionType == 1) {
        const float motionProgress = stateTicks / motionSpeed;
        int resolvedMotion = static_cast<int>(motionProgress) % motionCount;

        const float loopProgress = motionProgress / static_cast<float>(motionCount);
        if (loopProgress >= 1.0f) {
            resolvedMotion = motionCount - 1;
        }
        *outMotion = resolvedMotion;
        return;
    }

    *outMotion = static_cast<int>(stateTicks / motionSpeed) % motionCount;
}

void LogDeathBillboardSelectionOnce(const CGameActor& actor,
    CActRes* actRes,
    int resolvedAction,
    int resolvedMotion)
{
    if (actor.m_stateId != kDeathStateId || !actRes || actor.m_gid == 0) {
        return;
    }

    static std::map<u32, u32> loggedDeathStateTicks;
    const auto it = loggedDeathStateTicks.find(actor.m_gid);
    if (it != loggedDeathStateTicks.end() && it->second == actor.m_stateStartTick) {
        return;
    }

    loggedDeathStateTicks[actor.m_gid] = actor.m_stateStartTick;
    DbgLog("[Actor] death billboard gid=%u job=%d name='%s' baseAction=%d curAction=%d resolvedAction=%d resolvedMotion=%d motionCount=%d vanish=%u roty=%.2f dir=%d\n",
        actor.m_gid,
        actor.m_job,
        g_session.GetJobName(actor.m_job),
        actor.m_baseAction,
        actor.m_curAction,
        resolvedAction,
        resolvedMotion,
        actRes->GetMotionCount(resolvedAction),
        actor.m_vanishTime,
        actor.m_roty,
        const_cast<CGameActor&>(actor).Get8Dir(actor.m_roty));

    if (actor.m_job == 1002) {
        for (int action = 64; action <= 71; ++action) {
            const int motionCount = actRes->GetMotionCount(action);
            int firstSpr = -1;
            int secondSpr = -1;
            if (motionCount > 0) {
                if (const CMotion* motion0 = actRes->GetMotion(action, 0)) {
                    if (!motion0->sprClips.empty()) {
                        firstSpr = motion0->sprClips[0].sprIndex;
                    }
                }
            }
            if (motionCount > 1) {
                if (const CMotion* motion1 = actRes->GetMotion(action, 1)) {
                    if (!motion1->sprClips.empty()) {
                        secondSpr = motion1->sprClips[0].sprIndex;
                    }
                }
            }
            DbgLog("[Actor] death family job=%d action=%d motions=%d spr0=%d spr1=%d\n",
                actor.m_job,
                action,
                motionCount,
                firstSpr,
                secondSpr);
        }
    }
}

void LogDeathMotionProgress(const CGameActor& actor)
{
    if (actor.m_stateId != kDeathStateId || actor.m_gid == 0) {
        return;
    }

    struct DeathProgressState {
        u32 stateTick = 0;
        int lastAction = -1;
        int lastMotion = -1;
    };

    static std::map<u32, DeathProgressState> progressByGid;
    DeathProgressState& state = progressByGid[actor.m_gid];
    if (state.stateTick != actor.m_stateStartTick) {
        state.stateTick = actor.m_stateStartTick;
        state.lastAction = -1;
        state.lastMotion = -1;
    }

    if (state.lastAction == actor.m_curAction && state.lastMotion == actor.m_curMotion) {
        return;
    }

    state.lastAction = actor.m_curAction;
    state.lastMotion = actor.m_curMotion;
    DbgLog("[Actor] death progress gid=%u action=%d motion=%d roty=%.2f vanish=%u elapsed=%u\n",
        actor.m_gid,
        actor.m_curAction,
        actor.m_curMotion,
        actor.m_roty,
        actor.m_vanishTime,
        actor.m_stateStartTick != 0 ? (timeGetTime() - actor.m_stateStartTick) : 0);
}

int ResolveHeadMotionFromBodyAction(int bodyAction, int headDir)
{
    const int normalizedHeadDir = (std::max)(0, (std::min)(headDir, 2));
    const int bodyBand = bodyAction & ~7;
    if (bodyBand == 0 || bodyBand == 16) {
        return normalizedHeadDir;
    }
    return -1;
}

bool BuildPaletteOverride(const std::string& paletteName, std::array<unsigned int, 256>& outPalette)
{
    if (paletteName.empty()) {
        return false;
    }

    CPaletteRes* palRes = g_resMgr.GetAs<CPaletteRes>(paletteName.c_str());
    if (!palRes) {
        return false;
    }

    g_3dDevice.ConvertPalette(outPalette.data(), palRes->m_pal, 256);
    return true;
}

u32 HashPixelBuffer(const unsigned int* pixels, size_t pixelCount)
{
    if (!pixels || pixelCount == 0) {
        return 0u;
    }

    u32 hash = 2166136261u;
    for (size_t index = 0; index < pixelCount; ++index) {
        hash ^= pixels[index];
        hash *= 16777619u;
    }
    return hash;
}

int ResolveClassicTransBaseJobForComparison(int job)
{
    if (job >= 4008 && job <= 4022) {
        return job - 4001;
    }

    return job;
}

bool ApplyAttachPointDelta(const CMotion* baseMotion, const CMotion* attachedMotion, POINT* inOutPoint)
{
    if (!baseMotion || !attachedMotion || !inOutPoint || baseMotion->attachInfo.empty() || attachedMotion->attachInfo.empty()) {
        return false;
    }

    const CAttachPointInfo& attached = attachedMotion->attachInfo.front();
    const CAttachPointInfo& base = baseMotion->attachInfo.front();
    if (attached.attr != base.attr) {
        return false;
    }

    inOutPoint->x += base.x - attached.x;
    inOutPoint->y += base.y - attached.y;
    return true;
}

POINT GetPlayerLayerPoint(int layerPriority,
    int resolvedLayer,
    CImfRes* imfRes,
    const CMotion* motion,
    const std::string& bodyActName,
    const std::string& headActName,
    int curAction,
    int bodyMotionIndex,
    int curMotion,
    int headMotionIndex)
{
    POINT point = imfRes->GetPoint(resolvedLayer, curAction, curMotion);
    if (!motion || motion->attachInfo.empty()) {
        return point;
    }

    if (layerPriority == 1) {
        CActRes* bodyActRes = g_resMgr.GetAs<CActRes>(bodyActName.c_str());
        if (!bodyActRes) {
            return point;
        }

        const CMotion* bodyMotion = bodyActRes->GetMotion(curAction, bodyMotionIndex);
        if (!bodyMotion || bodyMotion->attachInfo.empty()) {
            return point;
        }

        ApplyAttachPointDelta(bodyMotion, motion, &point);
        return point;
    }

    if (layerPriority != 2 && layerPriority != 3 && layerPriority != 4 && layerPriority != 8) {
        return point;
    }

    CActRes* bodyActRes = g_resMgr.GetAs<CActRes>(bodyActName.c_str());
    if (!bodyActRes) {
        return point;
    }

    const CMotion* bodyMotion = bodyActRes->GetMotion(curAction, bodyMotionIndex);
    if (!bodyMotion || bodyMotion->attachInfo.empty()) {
        return point;
    }

    CActRes* headActRes = g_resMgr.GetAs<CActRes>(headActName.c_str());
    if (!headActRes) {
        return point;
    }

    const CMotion* headMotion = headActRes->GetMotion(curAction, headMotionIndex);
    if (!headMotion) {
        return point;
    }

    POINT headOffset{};
    ApplyAttachPointDelta(bodyMotion, headMotion, &headOffset);
    point.x += headOffset.x;
    point.y += headOffset.y;
    ApplyAttachPointDelta(headMotion, motion, &point);
    return point;
}

bool DrawAttachedAccessoryMotion(BillboardComposeSurface& bitmap,
    int drawX,
    int drawY,
    int curAction,
    int bodyMotionIndex,
    int headMotionIndex,
    const std::string& bodyActName,
    const std::string& headActName,
    const std::string& accessoryActName,
    const std::string& accessorySprName)
{
    if (accessoryActName.empty() || accessorySprName.empty()) {
        return false;
    }

    CActRes* bodyActRes = g_resMgr.GetAs<CActRes>(bodyActName.c_str());
    CActRes* headActRes = g_resMgr.GetAs<CActRes>(headActName.c_str());
    CActRes* accessoryActRes = g_resMgr.GetAs<CActRes>(accessoryActName.c_str());
    CSprRes* accessorySprRes = g_resMgr.GetAs<CSprRes>(accessorySprName.c_str());
    if (!bodyActRes || !headActRes || !accessoryActRes || !accessorySprRes) {
        return false;
    }

    const CMotion* bodyMotion = bodyActRes->GetMotion(curAction, bodyMotionIndex);
    const CMotion* headMotion = headActRes->GetMotion(curAction, headMotionIndex);
    const CMotion* accessoryMotion = accessoryActRes->GetMotion(curAction, headMotionIndex);
    if (!accessoryMotion) {
        accessoryMotion = accessoryActRes->GetMotion(curAction, 0);
    }
    if (!bodyMotion || !headMotion || !accessoryMotion) {
        return false;
    }

    POINT point{};
    ApplyAttachPointDelta(bodyMotion, headMotion, &point);
    ApplyAttachPointDelta(headMotion, accessoryMotion, &point);
    bitmap.BltSprite(drawX + point.x, drawY + point.y, accessorySprRes, const_cast<CMotion*>(accessoryMotion), accessorySprRes->m_pal);
    return true;
}

constexpr const char* kHumanSpriteBodyDirMarker = "\\\xB8\xF6\xC5\xEB\\";
constexpr const char* kShieldSpriteRoot = "data\\sprite\\\xB9\xE6\xC6\xD0\\";

constexpr const char* kWeaponTokenDagger = "\xB4\xDC\xB0\xCB";
constexpr const char* kWeaponTokenSword = "\xB0\xCB";
constexpr const char* kWeaponTokenAxe = "\xB5\xB5\xB3\xA2";
constexpr const char* kWeaponTokenSpear = "\xC3\xA2";
constexpr const char* kWeaponTokenClub = "\xC5\xAC\xB7\xB4";
constexpr const char* kWeaponTokenRod = "\xB7\xD4\xB5\xE5";
constexpr const char* kWeaponTokenBow = "\xC8\xB0";
constexpr const char* kWeaponTokenBook = "\xC3\xA5";
constexpr const char* kWeaponTokenKnuckle = "\xB3\xCA\xC5\xAC";
constexpr const char* kWeaponTokenInstrument = "\xBE\xC7\xB1\xE2";
constexpr const char* kWeaponTokenWhip = "\xC3\xA4\xC2\xEF";
constexpr const char* kWeaponTokenKatar = "\xC4\xAB\xC5\xB8\xB8\xA3";
constexpr const char* kWeaponTokenPistol = "\xB1\xC7\xC3\xD1";
constexpr const char* kWeaponTokenRifle = "\xB6\xF3\xC0\xCC\xC7\xC3";
constexpr const char* kWeaponTokenGatling = "\xB1\xE2\xB0\xFC\xC3\xD1";
constexpr const char* kWeaponTokenShotgun = "\xBC\xA6\xB0\xC7";
constexpr const char* kWeaponTokenShuriken = "\xBC\xF6\xB8\xAE\xB0\xCB";
constexpr const char* kWeaponTokenLightSuffix = "\xB0\xCB\xB1\xA4";

// Shield filenames use the original CP949 names in the data archives.
constexpr const char* kShieldTokenGuard = "\xB0\xA1\xB5\xE5";
constexpr const char* kShieldTokenBuckler = "\xB9\xF6\xC5\xAC\xB7\xAF";
constexpr const char* kShieldTokenShield = "\xBD\xAF\xB5\xE5";
constexpr const char* kShieldTokenMirrorShield = "\xB9\xCC\xB7\xAF\xBD\xAF\xB5\xE5";

const char* GetGenericWeaponToken(int weaponType)
{
    switch (weaponType) {
    case 1:
        return kWeaponTokenDagger;
    case 2:
    case 3:
        return kWeaponTokenSword;
    case 4:
    case 5:
        return kWeaponTokenSpear;
    case 6:
    case 7:
        return kWeaponTokenAxe;
    case 8:
    case 9:
        return kWeaponTokenClub;
    case 10:
    case 23:
        return kWeaponTokenRod;
    case 11:
        return kWeaponTokenBow;
    case 12:
        return kWeaponTokenKnuckle;
    case 13:
        return kWeaponTokenInstrument;
    case 14:
        return kWeaponTokenWhip;
    case 15:
        return kWeaponTokenBook;
    case 16:
        return nullptr;
    case 17:
        return kWeaponTokenPistol;
    case 18:
        return kWeaponTokenRifle;
    case 19:
        return kWeaponTokenGatling;
    case 20:
        return kWeaponTokenShotgun;
    case 22:
        return kWeaponTokenShuriken;
    default:
        return nullptr;
    }
}

std::string GetPcOverlayWeaponToken(int weaponType)
{
    switch (weaponType) {
    case 16:
        return std::string(kWeaponTokenKatar) + "_" + kWeaponTokenKatar;
    case 25:
        return std::string(kWeaponTokenDagger) + "_" + kWeaponTokenDagger;
    case 26:
        return std::string(kWeaponTokenSword) + "_" + kWeaponTokenSword;
    case 27:
        return std::string(kWeaponTokenAxe) + "_" + kWeaponTokenAxe;
    case 28:
        return std::string(kWeaponTokenDagger) + "_" + kWeaponTokenSword;
    case 29:
        return std::string(kWeaponTokenDagger) + "_" + kWeaponTokenAxe;
    case 30:
        return std::string(kWeaponTokenSword) + "_" + kWeaponTokenAxe;
    default:
        if (const char* token = GetGenericWeaponToken(weaponType)) {
            return token;
        }
        return std::string();
    }
}

int NormalizeShieldViewId(int shield)
{
    if (shield <= 0) {
        return 0;
    }

    if (shield <= 4) {
        return shield;
    }

    switch (shield) {
    case 2101:
    case 2102:
        return 1;
    case 2103:
    case 2104:
        return 2;
    case 2105:
    case 2106:
        return 3;
    case 2107:
    case 2108:
    case 2110:
    case 2111:
        return 4;
    default:
        return 0;
    }
}

const char* GetShieldToken(int shieldViewId)
{
    switch (shieldViewId) {
    case 1:
        return kShieldTokenGuard;
    case 2:
        return kShieldTokenBuckler;
    case 3:
        return kShieldTokenShield;
    case 4:
        return kShieldTokenMirrorShield;
    default:
        return nullptr;
    }
}

bool ExtractPcOverlayPathParts(const std::string& bodyActName,
    std::string* outHumanOverlayRoot,
    std::string* outJobStem,
    std::string* outSexToken)
{
    if (!outHumanOverlayRoot || !outJobStem || !outSexToken) {
        return false;
    }

    const size_t bodyMarker = bodyActName.find(kHumanSpriteBodyDirMarker);
    if (bodyMarker == std::string::npos) {
        return false;
    }

    const size_t fileNameStart = bodyActName.find_last_of("\\/");
    if (fileNameStart == std::string::npos || fileNameStart + 1 >= bodyActName.size()) {
        return false;
    }

    const std::string fileName = bodyActName.substr(fileNameStart + 1);
    const size_t extension = fileName.rfind('.');
    if (extension == std::string::npos) {
        return false;
    }

    const std::string stem = fileName.substr(0, extension);
    const size_t lastSplit = stem.rfind('_');
    if (lastSplit == std::string::npos || lastSplit + 1 >= stem.size()) {
        return false;
    }

    size_t sexSplit = lastSplit;
    size_t sexLength = stem.size() - lastSplit - 1;
    const size_t secondSplit = lastSplit > 0 ? stem.rfind('_', lastSplit - 1) : std::string::npos;
    if (secondSplit != std::string::npos && secondSplit + 1 < lastSplit) {
        sexSplit = secondSplit;
        sexLength = lastSplit - secondSplit - 1;
    }

    if (sexSplit == std::string::npos || sexSplit + 1 >= stem.size()) {
        return false;
    }

    if (sexLength == 0) {
        return false;
    }

    *outJobStem = stem.substr(0, sexSplit);
    *outSexToken = stem.substr(sexSplit + 1, sexLength);
    *outHumanOverlayRoot = bodyActName.substr(0, bodyMarker) + "\\" + *outJobStem + "\\";
    return true;
}

int NormalizePcWeaponOverlayTypeForJob(int job, int weaponType, bool dualWeapon)
{
    if (weaponType <= 0) {
        if (dualWeapon && IsDualWeaponPcJob(job)) {
            return 2;
        }
        return 0;
    }

    if (dualWeapon) {
        if (IsDualWeaponPcJob(job) && (weaponType == 7 || weaponType == 8)) {
            return 2;
        }
        return weaponType;
    }

    if (((job == 6 || job == 4007 || job == 4029) && (weaponType == 6 || weaponType == 7 || weaponType == 8))
        || ((job == 12 || job == 17) && (weaponType == 7 || weaponType == 8))
        || ((job == 4013 || job == 4018) && (weaponType == 7 || weaponType == 8))
        || ((job == 4035 || job == 4040) && (weaponType == 7 || weaponType == 8))) {
        weaponType = 2;
    }

    if (((job == 2 || job == 9 || job == 16)
            || (job == 4003 || job == 4010 || job == 4017)
            || (job == 4025 || job == 4032 || job == 4039))
        && weaponType == 5) {
        weaponType = 10;
    }

    if ((job == 17 || job == 4018 || job == 4040) && weaponType == 6) {
        weaponType = 1;
    }

    if ((job == 8 || job == 4009 || job == 4031) && weaponType == 12) {
        return 0;
    }

    return weaponType;
}

bool SupportsPcWeaponOverlaySecondLayer(int weaponType)
{
    switch (weaponType) {
    case 1:
    case 2:
    case 3:
    case 4:
    case 5:
    case 6:
    case 7:
    case 16:
    case 17:
    case 18:
    case 25:
    case 26:
    case 27:
    case 28:
    case 29:
    case 30:
        return true;
    default:
        return false;
    }
}

int ResolvePcWeaponOverlayType(const CGameActor& actor, int weapon, bool* outDualWeapon)
{
    const int primaryWeaponItemId = weapon & 0xFFFF;
    const int secondaryWeaponItemId = static_cast<int>((static_cast<unsigned int>(weapon) >> 16) & 0xFFFFu);
    const int secondaryWeaponType = g_session.ResolvePackedWeaponType(actor.m_job, secondaryWeaponItemId);
    const bool dualWeapon = IsDualWeaponPcJob(actor.m_job) && secondaryWeaponType > 0;

    if (outDualWeapon) {
        *outDualWeapon = dualWeapon;
    }

    const int weaponType = g_session.ResolvePackedWeaponType(actor.m_job, weapon);

    return NormalizePcWeaponOverlayTypeForJob(actor.m_job, weaponType, dualWeapon);
}

// Ref uses the base job directory for equipment even when the body has
// separate transcendent or baby artwork (e.g. Creator uses Alchemist).
std::string EquipmentBodyPath(int displayJob, int sex, const std::string& bodyPath)
{
    int baseJob = displayJob;
    if (displayJob >= 4001 && displayJob <= 4022) baseJob -= 4001;
    else if (displayJob >= 4023 && displayJob <= 4044) baseJob -= 4023;
    if (baseJob == displayJob) return bodyPath;
    char path[260] = {};
    return g_session.GetJobActName(baseJob, sex, path);
}

// Paths here are already full sprite paths. Only stage bytes for cold
// resources. Decoding and registration still happen at the original call.
void StageSpriteFile(const std::string& path)
{
    if (!path.empty() && !g_resMgr.IsLoaded(path.c_str()))
        AssetReadAhead::requestLooseFile(path.c_str());
}

void StageSpritePair(const std::string& act, const std::string& spr)
{
    if (act.empty() || spr.empty()) return;
    // ACT may request its SPR while parsing. Start the larger dependency
    // first, particularly when only one read-ahead slot remains.
    StageSpriteFile(spr);
    StageSpriteFile(act);
}

bool BuildWeaponOverlayPath(const CGameActor& actor,
    const std::string& bodyActName,
    int weapon,
    bool secondLayer,
    const char* extension,
    std::string* outPath)
{
    if (!outPath || !extension || weapon <= 0) {
        return false;
    }

    std::string humanOverlayRoot;
    std::string jobStem;
    std::string sexToken;
    if (!ExtractPcOverlayPathParts(bodyActName, &humanOverlayRoot, &jobStem, &sexToken)) {
        return false;
    }

    const int primaryWeaponItemId = weapon & 0xFFFF;
    const int secondaryWeaponItemId = static_cast<int>((static_cast<unsigned int>(weapon) >> 16) & 0xFFFFu);
    bool dualWeapon = false;
    const int weaponType = ResolvePcWeaponOverlayType(actor, weapon, &dualWeapon);

    if (weaponType <= 0) {
        return false;
    }

    if (secondLayer && !SupportsPcWeaponOverlaySecondLayer(weaponType)) {
        return false;
    }

    auto buildNumericPath = [&](int numericWeapon) {
        char buffer[512] = {};
        if (secondLayer) {
            std::sprintf(buffer,
                "%s%s_%s_%d_%s.%s",
                humanOverlayRoot.c_str(),
                jobStem.c_str(),
                sexToken.c_str(),
                numericWeapon,
                kWeaponTokenLightSuffix,
                extension);
        } else {
            std::sprintf(buffer,
                "%s%s_%s_%d.%s",
                humanOverlayRoot.c_str(),
                jobStem.c_str(),
                sexToken.c_str(),
                numericWeapon,
                extension);
        }
        return std::string(buffer);
    };

    std::string candidate;
    if ((!dualWeapon || secondLayer) && primaryWeaponItemId > 0) {
        candidate = buildNumericPath(primaryWeaponItemId);
        if (g_resMgr.IsExist(candidate.c_str())) {
            *outPath = candidate;
            return true;
        }
    }

    std::vector<std::string> tokenCandidates;
    if (const std::string overlayToken = GetPcOverlayWeaponToken(weaponType); !overlayToken.empty()) {
        tokenCandidates.push_back(overlayToken);
    }
    if (const std::string weaponTokenFromLua = g_session.GetPlayerWeaponToken(weaponType); !weaponTokenFromLua.empty()) {
        if (std::find(tokenCandidates.begin(), tokenCandidates.end(), weaponTokenFromLua) == tokenCandidates.end()) {
            tokenCandidates.push_back(weaponTokenFromLua);
        }
    }
    if (tokenCandidates.empty()) {
        return false;
    }

    for (const std::string& token : tokenCandidates) {
        char buffer[512] = {};
        if (secondLayer) {
            std::sprintf(buffer,
                "%s%s_%s_%s_%s.%s",
                humanOverlayRoot.c_str(),
                jobStem.c_str(),
                sexToken.c_str(),
                token.c_str(),
                kWeaponTokenLightSuffix,
                extension);
        } else {
            std::sprintf(buffer,
                "%s%s_%s_%s.%s",
                humanOverlayRoot.c_str(),
                jobStem.c_str(),
                sexToken.c_str(),
                token.c_str(),
                extension);
        }

        candidate.assign(buffer);
        if (g_resMgr.IsExist(candidate.c_str())) {
            *outPath = candidate;
            return true;
        }
    }

    return false;
}

bool BuildShieldOverlayPath(const std::string& bodyActName,
    int shield,
    const char* extension,
    std::string* outPath)
{
    if (!outPath || !extension) {
        return false;
    }

    const int shieldViewId = NormalizeShieldViewId(shield);
    const char* shieldToken = GetShieldToken(shieldViewId);
    if (!shieldToken) {
        return false;
    }

    std::string humanOverlayRoot;
    std::string jobStem;
    std::string sexToken;
    if (!ExtractPcOverlayPathParts(bodyActName, &humanOverlayRoot, &jobStem, &sexToken)) {
        return false;
    }

    char buffer[512] = {};
    std::sprintf(buffer,
        "%s%s\\%s_%s_%s.%s",
        kShieldSpriteRoot,
        jobStem.c_str(),
        jobStem.c_str(),
        sexToken.c_str(),
        shieldToken,
        extension);
    std::string candidate(buffer);
    if (!g_resMgr.IsExist(candidate.c_str())) {
        return false;
    }

    *outPath = candidate;
    return true;
}

CActRes* ResolvePcTransientActRes(const CGameActor& actor, int action, std::string* resolvedBody = nullptr, CActRes** baseAct = nullptr)
{
    if (actor.m_isPc == 0) {
        return nullptr;
    }

    const CPc* pcActor = dynamic_cast<const CPc*>(&actor);
    if (!pcActor) {
        return nullptr;
    }

    const int displayJob = ResolveDisplayJob(actor);
    const int sex = actor.m_sex != 0 ? 1 : 0;
    char bodyActPath[260] = {};
    std::string localBody;
    auto& bodyActName = resolvedBody ? *resolvedBody : localBody;
    bodyActName = g_session.GetJobActName(displayJob, sex, bodyActPath);
    CActRes* bodyActRes = g_resMgr.GetAs<CActRes>(bodyActName.c_str());

    if (baseAct) *baseAct = bodyActRes;
    const bool isAttackLikeState = actor.m_stateId == kAttackStateId
        || actor.m_stateId == kSecondAttackStateId
        || actor.m_stateId == kGameActorCastingLoopStateId;
    const bool isAttackLikeAction = action >= 80 && action < 96;
    // Hover picking resolves the current ACT as well as drawing. Ordinary
    // poses need no equipped-item lookup for weapon overlays.
    if (!isAttackLikeState && !isAttackLikeAction) return bodyActRes;
    const int weaponValue = ResolvePcAttackWeaponValue(actor);
    if (weaponValue == 0) {
        return bodyActRes;
    }

    const auto equipmentBody = EquipmentBodyPath(displayJob, sex, bodyActName);
    auto tryOverlayAct = [&](bool secondLayer, std::string* outPath) -> CActRes* {
        std::string overlayActNameResolved;
        if (!BuildWeaponOverlayPath(actor, equipmentBody, weaponValue, secondLayer, "act", &overlayActNameResolved)) {
            return nullptr;
        }

        // Animation selection can need the ACT before composition starts.
        if (!g_resMgr.IsLoaded(overlayActNameResolved.c_str())) {
            AssetReadAhead::requestLooseFile(overlayActNameResolved.c_str());
            // Predict the sibling without another path search or Lua call.
            // Composition resolves its actual SPR independently as before.
            auto sibling = overlayActNameResolved;
            sibling.replace(sibling.size() - 3, 3, "spr");
            StageSpriteFile(sibling);
        }
        CActRes* overlayActRes = g_resMgr.GetAs<CActRes>(overlayActNameResolved.c_str());
        if (!overlayActRes || ResolveAvailableActionIndex(overlayActRes, action) < 0) {
            return nullptr;
        }

        if (outPath) {
            *outPath = overlayActNameResolved;
        }
        return overlayActRes;
    };

    std::string primaryOverlayActName;
    if (CActRes* primaryOverlayActRes = tryOverlayAct(false, &primaryOverlayActName)) {
        return primaryOverlayActRes;
    }

    std::string secondaryOverlayActName;
    if (CActRes* secondaryOverlayActRes = tryOverlayAct(true, &secondaryOverlayActName)) {
        const bool isLocalPlayer = actor.m_gid != 0 && (actor.m_gid == g_session.m_gid || actor.m_gid == g_session.m_aid);
        if (isLocalPlayer) {
            static std::map<u32, std::string> loggedSecondaryAttackActs;
            const std::string logKey = std::to_string(action) + ":" + secondaryOverlayActName;
            if (loggedSecondaryAttackActs[actor.m_gid] != logKey) {
                loggedSecondaryAttackActs[actor.m_gid] = logKey;
                DbgLog("[ActorTrace] TransientAct gid=%u state=%d action=%d weaponValue=%d primaryAct='%s' secondaryAct='%s' selected='secondary'\n",
                    actor.m_gid,
                    actor.m_stateId,
                    action,
                    weaponValue,
                    primaryOverlayActName.c_str(),
                    secondaryOverlayActName.c_str());
            }
        }
        return secondaryOverlayActRes;
    }

    return bodyActRes;
}

int ResolveOverlayMotionIndex(CActRes* actRes, int curAction, int curMotion, const std::string& bodyActName)
{
    if (!actRes) {
        return curMotion;
    }

    int motionIndex = curMotion;
    const int overlayMotionCount = actRes->GetMotionCount(curAction);
    if (overlayMotionCount <= 0) {
        return 0;
    }

    CActRes* bodyActRes = g_resMgr.GetAs<CActRes>(bodyActName.c_str());
    const int bodyMotionCount = bodyActRes ? bodyActRes->GetMotionCount(curAction) : 0;
    if (bodyMotionCount > 0
        && overlayMotionCount > bodyMotionCount
        && (overlayMotionCount % bodyMotionCount) == 0) {
        motionIndex = curMotion * (overlayMotionCount / bodyMotionCount);
    }

    return (std::max)(0, (std::min)(motionIndex, overlayMotionCount - 1));
}

bool DrawPlayerOverlayMotion(BillboardComposeSurface& bitmap,
    int drawX,
    int drawY,
    int layerIndex,
    int curAction,
    int curMotion,
    const std::string& bodyActName,
    const std::string& actName,
    const std::string& sprName,
    const std::string& imfName)
{
    if (actName.empty() || sprName.empty()) {
        return false;
    }

    CActRes* actRes = g_resMgr.GetAs<CActRes>(actName.c_str());
    CSprRes* sprRes = g_resMgr.GetAs<CSprRes>(sprName.c_str());
    CImfRes* imfRes = g_resMgr.GetAs<CImfRes>(imfName.c_str());
    if (!actRes || !sprRes || !imfRes) {
        return false;
    }

    const int motionIndex = ResolveOverlayMotionIndex(actRes, curAction, curMotion, bodyActName);
    const CMotion* motion = actRes->GetMotion(curAction, motionIndex);
    if (!motion) {
        motion = actRes->GetMotion(curAction, 0);
    }
    if (!motion) {
        return false;
    }

    const POINT point = imfRes->GetPoint(layerIndex, curAction, curMotion);
    bitmap.BltSprite(drawX + point.x, drawY + point.y, sprRes, const_cast<CMotion*>(motion), sprRes->m_pal);
    return true;
}

std::array<int, 8> BuildPlayerRenderLayerOrder(CImfRes* imfRes, int curAction, int curMotion)
{
    std::array<int, 8> order{};
    if (!imfRes) {
        order = { 7, 0, 1, 4, 3, 2, 5, 6 };
        return order;
    }

    auto resolveLayerPriority = [&](int priority) {
        int layer = imfRes->GetLayer(priority, curAction, curMotion);
        if (layer < 0) {
            layer = priority;
        }
        return layer;
    };

    const int dir = curAction & 7;
    bool headLayerPassed = false;
    int bodyAndAccessoryIsExchanged = 0;
    int outIndex = 0;

    for (int pass = 7; pass >= 0; --pass) {
        int layer = 0;
        if (dir >= 2 && dir <= 5) {
            if (pass == 7) {
                layer = 7;
            } else if (pass >= 5 && pass <= 6) {
                layer = resolveLayerPriority(pass - 5);
            } else {
                layer = 6 - pass;
            }
        } else if (pass >= 6 && pass <= 7) {
            layer = resolveLayerPriority(pass - 6);
        } else {
            layer = 7 - pass;
        }

        const int originalLayer = layer;
        if ((headLayerPassed || (headLayerPassed = layer == 1)) && layer == 0) {
            layer = 2;
            ++bodyAndAccessoryIsExchanged;
        }
        if (bodyAndAccessoryIsExchanged == 1 && originalLayer == 2) {
            bodyAndAccessoryIsExchanged = 2;
            layer = 0;
        }
        if (layer >= 8) {
            layer = 0;
        }
        if (layer == 2) {
            layer = 4;
        } else if (layer == 4) {
            layer = 2;
        }

        order[outIndex++] = layer;
    }

    int bodyIndex = -1;
    int headIndex = -1;
    for (int index = 0; index < static_cast<int>(order.size()); ++index) {
        if (order[index] == 0 && bodyIndex < 0) {
            bodyIndex = index;
        } else if (order[index] == 1 && headIndex < 0) {
            headIndex = index;
        }
    }

    if (bodyIndex >= 0 && headIndex >= 0 && headIndex < bodyIndex) {
        std::swap(order[bodyIndex], order[headIndex]);
    }

    auto isHeadAccessoryLayer = [](int layer) {
        return layer == 2 || layer == 3 || layer == 4;
    };

    std::array<int, 8> reordered{};
    int delayedAccessories[8] = {};
    int delayedAccessoryCount = 0;
    int reorderedCount = 0;
    bool headDrawn = false;

    for (int layer : order) {
        if (!headDrawn && isHeadAccessoryLayer(layer)) {
            delayedAccessories[delayedAccessoryCount++] = layer;
            continue;
        }

        reordered[reorderedCount++] = layer;
        if (layer == 1) {
            headDrawn = true;
            for (int index = 0; index < delayedAccessoryCount; ++index) {
                reordered[reorderedCount++] = delayedAccessories[index];
            }
            delayedAccessoryCount = 0;
        }
    }

    for (int index = 0; index < delayedAccessoryCount; ++index) {
        reordered[reorderedCount++] = delayedAccessories[index];
    }

    order = reordered;

    return order;
}

bool DrawPlayerLayer(BillboardComposeSurface& bitmap,
    int drawX,
    int drawY,
    int layerIndex,
    int curAction,
    int curMotion,
    const std::string& actName,
    const std::string& sprName,
    const std::string& imfName,
    const std::string& bodyActName,
    const std::string& headActName,
    int bodyMotionIndex,
    int headMotionIndex,
    const std::string& paletteName)
{
    CActRes* actRes = g_resMgr.GetAs<CActRes>(actName.c_str());
    CSprRes* sprRes = g_resMgr.GetAs<CSprRes>(sprName.c_str());
    CImfRes* imfRes = g_resMgr.GetAs<CImfRes>(imfName.c_str());
    if (!actRes || !sprRes || !imfRes) {
        static std::map<std::string, bool> loggedMissingResources;
        const std::string key = actName + "|" + sprName + "|" + imfName;
        if (loggedMissingResources.insert(std::make_pair(key, true)).second) {
            DbgError("[Actor] player layer resources missing act='%s' actExists=%d actRes=%p spr='%s' sprExists=%d sprRes=%p imf='%s' imfExists=%d imfRes=%p\n",
                actName.c_str(),
                g_resMgr.IsExist(actName.c_str()) ? 1 : 0,
                actRes,
                sprName.c_str(),
                g_resMgr.IsExist(sprName.c_str()) ? 1 : 0,
                sprRes,
                imfName.c_str(),
                g_resMgr.IsExist(imfName.c_str()) ? 1 : 0,
                imfRes);
        }
        return false;
    }

    int resolvedLayer = imfRes->GetLayer(layerIndex, curAction, curMotion);
    if (resolvedLayer < 0) {
        resolvedLayer = layerIndex;
    }

    const CMotion* motion = actRes->GetMotion(curAction, curMotion);
    if (!motion || resolvedLayer >= static_cast<int>(motion->sprClips.size())) {
        static std::map<std::string, bool> loggedMotionFailures;
        char key[512] = {};
        std::sprintf(key, "%s|layer=%d|action=%d|motion=%d|resolved=%d", actName.c_str(), layerIndex, curAction, curMotion, resolvedLayer);
        if (loggedMotionFailures.insert(std::make_pair(key, true)).second) {
            DbgError("[Actor] player layer motion missing act='%s' layer=%d action=%d motion=%d resolvedLayer=%d clipCount=%d\n",
                actName.c_str(),
                layerIndex,
                curAction,
                curMotion,
                resolvedLayer,
                motion ? static_cast<int>(motion->sprClips.size()) : -1);
        }
        return false;
    }

    const POINT point = GetPlayerLayerPoint(layerIndex,
        resolvedLayer,
        imfRes,
        motion,
        bodyActName,
        headActName,
        curAction,
        bodyMotionIndex,
        curMotion,
        headMotionIndex);

    std::array<unsigned int, 256> paletteOverride{};
    unsigned int* palette = sprRes->m_pal;
    if (BuildPaletteOverride(paletteName, paletteOverride)) {
        palette = paletteOverride.data();
    }

    CMotion singleLayerMotion{};
    singleLayerMotion.sprClips.push_back(motion->sprClips[resolvedLayer]);
    bitmap.BltSprite(drawX + point.x, drawY + point.y, sprRes, &singleLayerMotion, palette);
    return true;
}

bool DrawPcBillboard(BillboardComposeSurface& bitmap,
    const CPc& actor,
    int drawX,
    int drawY,
    int bodyAction,
    int headMotion,
    int* outJob,
    int* outHead,
    int* outSex,
    int* outBodyPalette,
    int* outHeadPalette,
    std::array<BillboardComposeSurface*, CPc::lightLayerCount>* auraLayers)
{
    char bodyAct[260] = {};
    char bodySpr[260] = {};
    char headAct[260] = {};
    char headSpr[260] = {};
    char accessoryBottomAct[260] = {};
    char accessoryBottomSpr[260] = {};
    char accessoryMidAct[260] = {};
    char accessoryMidSpr[260] = {};
    char accessoryTopAct[260] = {};
    char accessoryTopSpr[260] = {};
    char imfName[260] = {};
    char bodyPalette[260] = {};
    char headPalette[260] = {};

    const int displayJob = ResolveDisplayJob(actor);
    const int sex = actor.m_sex != 0 ? 1 : 0;
    int head = actor.m_head;
    const int curAction = bodyAction;
    const int curMotion = headMotion;
    const int weaponValue = ResolvePcAttackWeaponValue(actor);

    const std::string bodyActName = g_session.GetJobActName(displayJob, sex, bodyAct);
    const std::string bodySprName = g_session.GetJobSprName(displayJob, sex, bodySpr);
    const std::string headActName = g_session.GetHeadActName(displayJob, &head, sex, headAct);
    const std::string headSprName = g_session.GetHeadSprName(displayJob, &head, sex, headSpr);
    const std::string accessoryBottomActName = g_session.GetAccessoryActName(displayJob, &head, sex, actor.m_accessory, accessoryBottomAct);
    const std::string accessoryBottomSprName = g_session.GetAccessorySprName(displayJob, &head, sex, actor.m_accessory, accessoryBottomSpr);
    const std::string accessoryMidActName = g_session.GetAccessoryActName(displayJob, &head, sex, actor.m_accessory3, accessoryMidAct);
    const std::string accessoryMidSprName = g_session.GetAccessorySprName(displayJob, &head, sex, actor.m_accessory3, accessoryMidSpr);
    const std::string accessoryTopActName = g_session.GetAccessoryActName(displayJob, &head, sex, actor.m_accessory2, accessoryTopAct);
    const std::string accessoryTopSprName = g_session.GetAccessorySprName(displayJob, &head, sex, actor.m_accessory2, accessoryTopSpr);
    CharacterReadAhead layers{&bodySprName, &headSprName, &accessoryBottomSprName,
        &accessoryMidSprName, &accessoryTopSprName};
    const std::string imfPath = g_session.GetImfName(displayJob, head, sex, imfName);
    const std::string bodyPaletteName = actor.m_bodyPalette > 0
        ? g_session.GetBodyPaletteName(displayJob, sex, actor.m_bodyPalette, bodyPalette)
        : std::string();
    const std::string headPaletteName = actor.m_headPalette > 0
        ? g_session.GetHeadPaletteName(head, displayJob, sex, actor.m_headPalette, headPalette)
        : std::string();

    std::string weaponActNameResolved;
    std::string weaponSprNameResolved;
    std::string weaponLayer6ActNameResolved;
    std::string weaponLayer6SprNameResolved;
    std::string shieldActNameResolved;
    std::string shieldSprNameResolved;
    const auto equipmentBody = EquipmentBodyPath(displayJob, sex, bodyActName);
    BuildWeaponOverlayPath(actor, equipmentBody, weaponValue, false, "act", &weaponActNameResolved);
    BuildWeaponOverlayPath(actor, equipmentBody, weaponValue, false, "spr", &weaponSprNameResolved);
    StageSpritePair(weaponActNameResolved, weaponSprNameResolved);
    BuildWeaponOverlayPath(actor, equipmentBody, weaponValue, true, "act", &weaponLayer6ActNameResolved);
    BuildWeaponOverlayPath(actor, equipmentBody, weaponValue, true, "spr", &weaponLayer6SprNameResolved);
    StageSpritePair(weaponLayer6ActNameResolved, weaponLayer6SprNameResolved);
    BuildShieldOverlayPath(equipmentBody, actor.m_shield, "act", &shieldActNameResolved);
    BuildShieldOverlayPath(equipmentBody, actor.m_shield, "spr", &shieldSprNameResolved);
    StageSpritePair(shieldActNameResolved, shieldSprNameResolved);

    const bool isLocalPlayer = actor.m_gid != 0
        && (actor.m_gid == g_session.m_gid || actor.m_gid == g_session.m_aid);
    if (isLocalPlayer && DebugLogEnabled(DebugLogActors)) {
        static std::map<u32, std::string> loggedBillboardResources;
        char logKey[2048] = {};
        std::snprintf(logKey,
            sizeof(logKey),
            "%d|%d|%d|%d|%d|%s|%s|%s|%s|%s|%s|%d|%d|%d|%d",
            displayJob,
            sex,
            bodyAction,
            headMotion,
            actor.m_stateId,
            bodyActName.c_str(),
            bodySprName.c_str(),
            imfPath.c_str(),
            bodyPaletteName.c_str(),
            headPaletteName.c_str(),
            weaponActNameResolved.c_str(),
            actor.m_bodyPalette,
            actor.m_headPalette,
            actor.m_weapon,
            actor.m_shield);
        const std::string logValue(logKey);
        if (loggedBillboardResources[actor.m_gid] != logValue) {
            loggedBillboardResources[actor.m_gid] = logValue;
            DbgLog("[ActorTrace] pc billboard resources gid=%u displayJob=%d sex=%d state=%d curAction=%d curMotion=%d bodyAction=%d headMotion=%d bodyAct='%s' bodySpr='%s' headAct='%s' headSpr='%s' imf='%s' bodyPal='%s' headPal='%s' bodyPalId=%d headPalId=%d accessoryBottom=%d accessoryMid=%d accessoryTop=%d weapon=%d shield=%d weaponAct='%s' weaponSpr='%s' weapon2Act='%s' weapon2Spr='%s' shieldAct='%s' shieldSpr='%s'\n",
                actor.m_gid,
                displayJob,
                sex,
                actor.m_stateId,
                actor.m_curAction,
                actor.m_curMotion,
                bodyAction,
                headMotion,
                bodyActName.c_str(),
                bodySprName.c_str(),
                headActName.c_str(),
                headSprName.c_str(),
                imfPath.c_str(),
                bodyPaletteName.c_str(),
                headPaletteName.c_str(),
                actor.m_bodyPalette,
                actor.m_headPalette,
                actor.m_accessory,
                actor.m_accessory3,
                actor.m_accessory2,
                actor.m_weapon,
                actor.m_shield,
                weaponActNameResolved.c_str(),
                weaponSprNameResolved.c_str(),
                weaponLayer6ActNameResolved.c_str(),
                weaponLayer6SprNameResolved.c_str(),
                shieldActNameResolved.c_str(),
                shieldSprNameResolved.c_str());
        }

        if (actor.m_bodyPalette > 0) {
            const int basePaletteJob = ResolveClassicTransBaseJobForComparison(displayJob);
            if (basePaletteJob != displayJob) {
                char baseBodyPalette[260] = {};
                const std::string baseBodyPaletteName = g_session.GetBodyPaletteName(basePaletteJob, sex, actor.m_bodyPalette, baseBodyPalette);

                BillboardComposeSurface actualSurface(kPlayerBillboardComposeWidth, kPlayerBillboardComposeHeight);
                BillboardComposeSurface baseSurface(kPlayerBillboardComposeWidth, kPlayerBillboardComposeHeight);

                const bool actualLayerOk = DrawPlayerLayer(actualSurface,
                    kPlayerBillboardAnchorX,
                    kPlayerBillboardAnchorY,
                    0,
                    curAction,
                    curMotion,
                    bodyActName,
                    bodySprName,
                    imfPath,
                    bodyActName,
                    headActName,
                    curMotion,
                    headMotion,
                    bodyPaletteName);
                const bool baseLayerOk = DrawPlayerLayer(baseSurface,
                    kPlayerBillboardAnchorX,
                    kPlayerBillboardAnchorY,
                    0,
                    curAction,
                    curMotion,
                    bodyActName,
                    bodySprName,
                    imfPath,
                    bodyActName,
                    headActName,
                    curMotion,
                    headMotion,
                    baseBodyPaletteName);

                const u32 actualHash = actualLayerOk
                    ? HashPixelBuffer(actualSurface.GetImageData(), static_cast<size_t>(actualSurface.GetWidth()) * static_cast<size_t>(actualSurface.GetHeight()))
                    : 0u;
                const u32 baseHash = baseLayerOk
                    ? HashPixelBuffer(baseSurface.GetImageData(), static_cast<size_t>(baseSurface.GetWidth()) * static_cast<size_t>(baseSurface.GetHeight()))
                    : 0u;

                static std::map<u32, std::string> loggedBodyPaletteComparisons;
                char compareKey[1024] = {};
                std::snprintf(compareKey,
                    sizeof(compareKey),
                    "%d|%d|%d|%d|%u|%u|%s|%s",
                    displayJob,
                    basePaletteJob,
                    curAction,
                    curMotion,
                    actualHash,
                    baseHash,
                    bodyPaletteName.c_str(),
                    baseBodyPaletteName.c_str());
                const std::string compareValue(compareKey);
                if (loggedBodyPaletteComparisons[actor.m_gid] != compareValue) {
                    loggedBodyPaletteComparisons[actor.m_gid] = compareValue;
                    DbgLog("[ActorTrace] body palette compare gid=%u displayJob=%d baseJob=%d pal=%d action=%d motion=%d actualPal='%s' basePal='%s' actualOk=%d baseOk=%d actualHash=%08X baseHash=%08X samePixels=%d\n",
                        actor.m_gid,
                        displayJob,
                        basePaletteJob,
                        actor.m_bodyPalette,
                        curAction,
                        curMotion,
                        bodyPaletteName.c_str(),
                        baseBodyPaletteName.c_str(),
                        actualLayerOk ? 1 : 0,
                        baseLayerOk ? 1 : 0,
                        static_cast<unsigned int>(actualHash),
                        static_cast<unsigned int>(baseHash),
                        actualLayerOk && baseLayerOk && actualHash == baseHash ? 1 : 0);
                }
            }
        }
    }

    CImfRes* imfRes = g_resMgr.GetAs<CImfRes>(imfPath.c_str());
    const std::array<int, 8> layerOrder = BuildPlayerRenderLayerOrder(imfRes, curAction, curMotion);

    bool bodyOk = false;
    bool headOk = false;
    bool accessoryBottomOk = false;
    bool accessoryMidOk = false;
    bool accessoryTopOk = false;
    bool weaponOk = false;
    bool weaponLayer6Ok = false;
    bool shieldOk = false;

    for (int layer : layerOrder) {
        switch (layer) {
        case 0:
            {
                const bool drawn = DrawPlayerLayer(bitmap, drawX, drawY, 0, curAction, curMotion,
                    bodyActName, bodySprName, imfPath, bodyActName, headActName, curMotion, headMotion, bodyPaletteName);
                if (drawn && auraLayers && (*auraLayers)[0]) {
                    DrawPlayerLayer(*(*auraLayers)[0], drawX, drawY, 0, curAction, curMotion,
                        bodyActName, bodySprName, imfPath, bodyActName, headActName, curMotion, headMotion, bodyPaletteName);
                }
                bodyOk |= drawn;
            }
            break;
        case 1:
            {
                const bool drawn = DrawPlayerLayer(bitmap, drawX, drawY, 1, curAction, headMotion,
                    headActName, headSprName, imfPath, bodyActName, headActName, curMotion, headMotion, headPaletteName);
                if (drawn && auraLayers && (*auraLayers)[1]) {
                    DrawPlayerLayer(*(*auraLayers)[1], drawX, drawY, 1, curAction, headMotion,
                        headActName, headSprName, imfPath, bodyActName, headActName, curMotion, headMotion, headPaletteName);
                }
                headOk |= drawn;
            }
            break;
        case 2:
            {
                const bool drawn = !accessoryBottomActName.empty() && !accessoryBottomSprName.empty()
                ? DrawAttachedAccessoryMotion(bitmap, drawX, drawY, curAction, curMotion, headMotion, bodyActName, headActName, accessoryBottomActName, accessoryBottomSprName)
                : false;
                if (drawn && auraLayers && (*auraLayers)[2]) {
                    DrawAttachedAccessoryMotion(*(*auraLayers)[2], drawX, drawY, curAction, curMotion, headMotion,
                        bodyActName, headActName, accessoryBottomActName, accessoryBottomSprName);
                }
                accessoryBottomOk |= drawn;
            }
            break;
        case 3:
            {
                const bool drawn = !accessoryMidActName.empty() && !accessoryMidSprName.empty()
                ? DrawAttachedAccessoryMotion(bitmap, drawX, drawY, curAction, curMotion, headMotion, bodyActName, headActName, accessoryMidActName, accessoryMidSprName)
                : false;
                if (drawn && auraLayers && (*auraLayers)[3]) {
                    DrawAttachedAccessoryMotion(*(*auraLayers)[3], drawX, drawY, curAction, curMotion, headMotion,
                        bodyActName, headActName, accessoryMidActName, accessoryMidSprName);
                }
                accessoryMidOk |= drawn;
            }
            break;
        case 4:
            {
                const bool drawn = !accessoryTopActName.empty() && !accessoryTopSprName.empty()
                ? DrawAttachedAccessoryMotion(bitmap, drawX, drawY, curAction, curMotion, headMotion, bodyActName, headActName, accessoryTopActName, accessoryTopSprName)
                : false;
                if (drawn && auraLayers && (*auraLayers)[4]) {
                    DrawAttachedAccessoryMotion(*(*auraLayers)[4], drawX, drawY, curAction, curMotion, headMotion,
                        bodyActName, headActName, accessoryTopActName, accessoryTopSprName);
                }
                accessoryTopOk |= drawn;
            }
            break;
        case 5:
            weaponOk |= DrawPlayerOverlayMotion(bitmap, drawX, drawY, 5, curAction, curMotion, bodyActName, weaponActNameResolved, weaponSprNameResolved, imfPath);
            if (weaponOk && auraLayers && (*auraLayers)[CPc::weaponLayer]) {
                DrawPlayerOverlayMotion(*(*auraLayers)[CPc::weaponLayer], drawX, drawY, 5, curAction, curMotion,
                    bodyActName, weaponActNameResolved, weaponSprNameResolved, imfPath);
            }
            break;
        case 6:
            weaponLayer6Ok |= DrawPlayerOverlayMotion(bitmap, drawX, drawY, 6, curAction, curMotion, bodyActName, weaponLayer6ActNameResolved, weaponLayer6SprNameResolved, imfPath);
            break;
        case 7:
            shieldOk |= DrawPlayerOverlayMotion(bitmap, drawX, drawY, 7, curAction, curMotion, bodyActName, shieldActNameResolved, shieldSprNameResolved, imfPath);
            break;
        default:
            break;
        }
    }

    if (!bodyOk && !headOk && !accessoryBottomOk && !accessoryMidOk && !accessoryTopOk && !weaponOk && !weaponLayer6Ok && !shieldOk) {
        static std::map<int, bool> loggedBillboardFailures;
        if (loggedBillboardFailures.insert(std::make_pair(displayJob, true)).second) {
            DbgError("[Actor] player billboard draw failed job=%d bodyAct='%s' bodySpr='%s' headAct='%s' headSpr='%s' weaponAct='%s' weaponLayer6Act='%s' shieldAct='%s' imf='%s' bodyPal='%s' headPal='%s' action=%d motion=%d head=%d sex=%d weaponValue=%d weapon=%d shield=%d\n",
                displayJob,
                bodyActName.c_str(),
                bodySprName.c_str(),
                headActName.c_str(),
                headSprName.c_str(),
                weaponActNameResolved.c_str(),
                weaponLayer6ActNameResolved.c_str(),
                shieldActNameResolved.c_str(),
                imfPath.c_str(),
                bodyPaletteName.c_str(),
                headPaletteName.c_str(),
                curAction,
                curMotion,
                head,
                sex,
                weaponValue,
                actor.m_weapon,
                actor.m_shield);
        }
    }

    if ((actor.m_stateId == kAttackStateId || actor.m_stateId == kSecondAttackStateId) && actor.m_isPc != 0) {
        static std::map<u32, u32> loggedAttackRenderState;
        const u32 renderKey = (static_cast<u32>(curAction & 0xFFFF) << 16) | static_cast<u32>(curMotion & 0xFFFF);
        if (loggedAttackRenderState[actor.m_gid] != renderKey) {
            loggedAttackRenderState[actor.m_gid] = renderKey;
            DbgLog("[Actor] pc attack render gid=%u state=%d action=%d motion=%d roty=%.1f dir=%d weaponValue=%d weapon=%d shield=%d bodyAct='%s' weaponAct='%s' weaponLayer6Act='%s' weaponLayer6Spr='%s'\n",
                actor.m_gid,
                actor.m_stateId,
                curAction,
                curMotion,
                actor.m_roty,
                const_cast<CPc&>(actor).Get8Dir(actor.m_roty),
                weaponValue,
                actor.m_weapon,
                actor.m_shield,
                bodyActName.c_str(),
                weaponActNameResolved.c_str(),
                weaponLayer6ActNameResolved.c_str(),
                weaponLayer6SprNameResolved.c_str());
        }
    }

    if (outJob) {
        *outJob = displayJob;
    }
    if (outHead) {
        *outHead = head;
    }
    if (outSex) {
        *outSex = sex;
    }
    if (outBodyPalette) {
        *outBodyPalette = actor.m_bodyPalette;
    }
    if (outHeadPalette) {
        *outHeadPalette = actor.m_headPalette;
    }

    return bodyOk || headOk || accessoryBottomOk || accessoryMidOk || accessoryTopOk || weaponOk || weaponLayer6Ok || shieldOk;
}

} // namespace

bool IsHumanoidMercenaryJob(int job)
{
    return job >= 6017 && job <= 6046;
}

// HighPriest.exe CNpc::SetSprJob (0x5d73b0): data\sprite\인간족\몸통\%s
// Job stems @ 0x71F128 / 0x71F11C / 0x71F110. Build with separate tokens (Session.cpp style)
// — a single "data\\sprite\\\x..\\\x.." literal was optimized away by MinGW (function became `return false`).
bool BuildMercenaryHumanoidBodyPaths(int job, char* actPath, char* sprPath)
{
    if (!IsHumanoidMercenaryJob(job) || !actPath || !sprPath) {
        return false;
    }

    static const char kHuman[] = { '\xC0', '\xCE', '\xB0', '\xA3', '\xC1', '\xB7', 0 }; // 인간족
    static const char kBody[] = { '\xB8', '\xF6', '\xC5', '\xEB', 0 }; // 몸통
    static const char kMale[] = { '\xB3', '\xB2', 0 }; // 남
    static const char kFemale[] = { '\xBF', '\xA9', 0 }; // 여
    static const char kArcher[] = { '\xC8', '\xB0', '\xBF', '\xEB', '\xBA', '\xB4', 0 }; // 활용병
    static const char kLancer[] = { '\xC3', '\xA2', '\xBF', '\xEB', '\xBA', '\xB4', 0 }; // 창용병
    static const char kSword[] = { '\xB0', '\xCB', '\xBF', '\xEB', '\xBA', '\xB4', 0 }; // 검용병

    const char* sexDir = kMale;
    const char* bodyName = kSword;
    if (job <= 6026) {
        sexDir = kFemale;
        bodyName = kArcher;
    } else if (job <= 6036) {
        sexDir = kMale;
        bodyName = kLancer;
    }

    std::sprintf(actPath, "data\\sprite\\%s\\%s\\%s\\%s.act", kHuman, kBody, sexDir, bodyName);
    std::sprintf(sprPath, "data\\sprite\\%s\\%s\\%s\\%s.spr", kHuman, kBody, sexDir, bodyName);
    return true;
}

bool TryResolveMercenaryHumanoidBodyPaths(int job, char* actPath, char* sprPath)
{
    if (!BuildMercenaryHumanoidBodyPaths(job, actPath, sprPath)) {
        return false;
    }
    return g_resMgr.IsExist(actPath) && g_resMgr.IsExist(sprPath);
}

bool ResolveNonPcSpritePaths(int job, char (&actPath)[MAX_PATH], char (&sprPath)[MAX_PATH])
{
    const char* const jobName = g_session.GetJobName(job);
    if (!jobName || !*jobName) {
        return false;
    }

    const char* const spriteName = ResolveNonPcSpriteAlias(job, jobName);

    if (job >= 1000) {
        if (job >= 6001 && job <= 6047) {
            // Prefer Ref-style stems (LIF/AMISTR/ARCHER01). Also accept a leftover MER_ prefix.
            const char* stem = spriteName;
            if (stem && (std::strncmp(stem, "MER_", 4) == 0 || std::strncmp(stem, "mer_", 4) == 0)) {
                stem += 4;
            }

            if (IsHumanoidMercenaryJob(job)) {
                // HighPriest.exe CNpc::SetSprJob: 인간족\몸통\%s (not Mer\ARCHER01 / homun\).
                if (TryResolveMercenaryHumanoidBodyPaths(job, actPath, sprPath)) {
                    return true;
                }
                // Still prefer the EXE body path even if the GRF probe failed (load may still succeed).
                return BuildMercenaryHumanoidBodyPaths(job, actPath, sprPath);
            }

            const char* const spriteRoot = "data\\sprite\\homun\\";
            if (TryResolveNonPcSpritePaths(spriteRoot, stem, actPath, sprPath)) {
                return true;
            }
            if (TryResolveNonPcSpritePaths(spriteRoot, spriteName, actPath, sprPath)) {
                return true;
            }
            std::sprintf(actPath, "%s%s.act", spriteRoot, stem);
            std::sprintf(sprPath, "%s%s.spr", spriteRoot, stem);
            return true;
        }

        const auto tryMonster = [&](const char* stem) {
            return TryResolveNonPcSpritePaths("data\\sprite\\monster\\", stem, actPath, sprPath)
                || TryResolveNonPcSpritePaths(kLegacyMonsterSpriteRoot, stem, actPath, sprPath)
                || TryResolveNonPcSpritePaths("data\\sprite\\", stem, actPath, sprPath);
        };
        // Also support custom packs that use the job token as the filename.
        if (tryMonster(spriteName) || (spriteName != jobName && tryMonster(jobName))) {
            return true;
        }

        // A monster's job token is not necessarily its sprite filename.
        // Preserve exact custom assets, then use the installed client's variant
        // mapping. Only accept a bare stem that fits both MAX_PATH buffers.
        if (job > 1000 && job < 1986 && !Gr2MonsterModel(job)) {
            std::string stem;
            if (g_buabridge.IsInitialized()
                && g_buabridge.GetGlobalTableStringByIntegerKey("JobNameTable", job, &stem)
                && !stem.empty() && stem.size() + sizeof("data\\sprite\\monster\\.act") <= MAX_PATH
                && stem.find_first_of("\\/:.") == std::string::npos
                && tryMonster(stem.c_str())) {
                return true;
            }
            // The archive uses Ork even when the variant table says Orc.
            if ((job == 1217 || job == 1223) && tryMonster("ork_warrior")) {
                return true;
            }
        }

        std::sprintf(actPath, "%s%s.act", "data\\sprite\\monster\\", spriteName);
        std::sprintf(sprPath, "%s%s.spr", "data\\sprite\\monster\\", spriteName);
        return true;
    }

    std::sprintf(actPath, "%s%s.act", "data\\sprite\\NPC\\", spriteName);
    std::sprintf(sprPath, "%s%s.spr", "data\\sprite\\NPC\\", spriteName);
    return true;
}

void StageRemoteWeaponFiles(const CGameActor& actor)
{
    if (!actor.m_isPc || !actor.m_gid || actor.m_gid == g_session.m_gid ||
        actor.m_gid == g_session.m_aid || !AssetReadAhead::hasPairCapacity()) return;
    const int weapon = ResolvePcAttackWeaponValue(actor);
    if (!weapon) return;
    const int job = ResolveDisplayJob(actor);
    const int sex = actor.m_sex != 0;
    char path[260]{};
    const auto body = EquipmentBodyPath(job, sex, g_session.GetJobActName(job, sex, path));
    // Predict the sibling from each ACT, but let normal presentation
    // resolve both paths independently (including custom overlays).
    for (bool flash : {false, true}) {
        if (!AssetReadAhead::hasPairCapacity()) break;
        std::string action;
        if (BuildWeaponOverlayPath(actor, body, weapon, flash, "act", &action)) {
            auto sprite = action;
            sprite.replace(sprite.size() - 3, 3, "spr");
            StageSpritePair(action, sprite);
        }
    }
}

void StageNonPcSpriteFiles(int job)
{
    if (job <= 0 || job == 45 || job == 104 || job == 111 || Gr2MonsterModel(job)) return;
    if (job >= 1000) {
        // Speculate only on the common loose monster directory. The regular
        // resolver still decides precedence for custom names and archives.
        const char* name = g_session.GetJobName(job);
        if (!name || !*name) return;
        const char* stem = ResolveNonPcSpriteAlias(job, name);
        if (!stem || !*stem || std::strpbrk(stem, "\\/:")) return;
        const std::string base = std::string(kLegacyMonsterSpriteRoot) + stem;
        StageSpritePair(base + ".act", base + ".spr");
        return;
    }
    char act[MAX_PATH]{}, spr[MAX_PATH]{};
    if (!ResolveNonPcSpritePaths(job, act, spr)) return;
    // The ACT is consumed first. Give it the first available I/O slot
    // while still staging its SPR dependency before parsing begins.
    if (!g_resMgr.IsLoaded(act)) AssetReadAhead::requestLooseFile(act);
    if (!g_resMgr.IsLoaded(spr)) AssetReadAhead::requestLooseFile(spr);
}

namespace {

void LogNonPcResourceResolvedOnce(int job, const char* jobName, const char* actPath, const char* sprPath)
{
    static std::map<int, bool> loggedJobs;
    if (!loggedJobs.insert(std::make_pair(job, true)).second) {
        return;
    }

    DbgLog("[Actor] nonpc resources resolved job=%d name='%s' act='%s' spr='%s'\n",
        job,
        jobName ? jobName : "",
        actPath ? actPath : "",
        sprPath ? sprPath : "");
}

void LogNonPcResourceMissingOnce(u32 gid, int job, const char* jobName, const char* actPath, const char* sprPath, const void* actRes, const void* sprRes)
{
    static std::map<int, bool> loggedJobs;
    if (!loggedJobs.insert(std::make_pair(job, true)).second) {
        return;
    }

    DbgError("[Actor] monster not drawn job=%d gid=%u name='%s' act='%s' actRes=%p spr='%s' sprRes=%p\n",
        job,
        static_cast<unsigned int>(gid),
        jobName ? jobName : "",
        actPath ? actPath : "",
        actRes,
        sprPath ? sprPath : "",
        sprRes);
}

void LogNonPcBillboardFailureOnce(u32 gid, int job, const char* jobName, int bodyAction, int motion)
{
    static std::map<int, bool> loggedJobs;
    if (!loggedJobs.insert(std::make_pair(job, true)).second) {
        return;
    }

    DbgError("[Actor] monster not drawn job=%d gid=%u name='%s' bodyAction=%d motion=%d\n",
        job,
        static_cast<unsigned int>(gid),
        jobName ? jobName : "",
        bodyAction,
        motion);
}

CActRes* ResolveRuntimeActorActRes(CRenderObject* object);

// Ref CRenderObject::RenderMercenary (HighPriest.exe 0x556010 / Ref/GameActor.cpp:9913).
// Layers: body, head (attach), weapon, weapon-flash, then rank-10 accessories.
bool DrawMercenaryLayerSprite(BillboardComposeSurface& bitmap,
    int drawX,
    int drawY,
    int bodyAction,
    int motion,
    const char* actPath,
    const char* sprPath,
    const CMotion* bodyMotion,
    const CMotion* headMotion,
    bool attachToBody,
    bool attachToHead)
{
    if (!actPath || !*actPath || !sprPath || !*sprPath) {
        return false;
    }

    CActRes* actRes = g_resMgr.GetAs<CActRes>(actPath);
    CSprRes* sprRes = g_resMgr.GetAs<CSprRes>(sprPath);
    if (!actRes || !sprRes) {
        return false;
    }

    int layerMotion = motion;
    // Ref: idle facing actions (< 8) lock motion frame 0.
    if (bodyAction < 8) {
        layerMotion = 0;
    }

    const CMotion* layerMotionPtr = actRes->GetMotion(bodyAction, layerMotion);
    if (!layerMotionPtr) {
        layerMotionPtr = actRes->GetMotion(bodyAction, 0);
    }
    if (!layerMotionPtr) {
        return false;
    }

    POINT offset{};
    if (attachToBody && bodyMotion) {
        ApplyAttachPointDelta(bodyMotion, layerMotionPtr, &offset);
    } else if (attachToHead && headMotion && bodyMotion) {
        POINT headOffset{};
        ApplyAttachPointDelta(bodyMotion, headMotion, &headOffset);
        offset.x += headOffset.x;
        offset.y += headOffset.y;
        ApplyAttachPointDelta(headMotion, layerMotionPtr, &offset);
    }

    bitmap.BltSprite(drawX + offset.x, drawY + offset.y, sprRes, const_cast<CMotion*>(layerMotionPtr), sprRes->m_pal);
    return true;
}

const char* ResolveMercenaryWeaponStem(int merJob)
{
    // HighPriest.exe RenderMercenary case 2 literals @ 0x711B04 / 0x711ACC / 0x711A94.
    if (merJob >= 6017 && merJob <= 6026) {
        return "\xC0\xCE\xB0\xA3\xC1\xB7\\\xBF\xEB\xBA\xB4\\\xC8\xB0\xBF\xEB\xBA\xB4_\xC8\xB0"; // 인간족\용병\활용병_활
    }
    if (merJob >= 6027 && merJob <= 6036) {
        return "\xC0\xCE\xB0\xA3\xC1\xB7\\\xBF\xEB\xBA\xB4\\\xC3\xA2\xBF\xEB\xBA\xB4_\xC3\xA2"; // 인간족\용병\창용병_창
    }
    if (merJob >= 6037 && merJob <= 6046) {
        return "\xC0\xCE\xB0\xA3\xC1\xB7\\\xBF\xEB\xBA\xB4\\\xB0\xCB\xBF\xEB\xBA\xB4_\xB0\xCB"; // 인간족\용병\검용병_검
    }
    return nullptr;
}

const char* ResolveMercenaryWeaponFlashStem(int merJob)
{
    // Archer has no flash layer (case 3 continues). Literals @ 0x711A58 / 0x711A18.
    if (merJob >= 6027 && merJob <= 6036) {
        return "\xC0\xCE\xB0\xA3\xC1\xB7\\\xBF\xEB\xBA\xB4\\\xC3\xA2\xBF\xEB\xBA\xB4_\xC3\xA2_\xB0\xCB\xB1\xA4"; // 창용병_창_검광
    }
    if (merJob >= 6037 && merJob <= 6046) {
        return "\xC0\xCE\xB0\xA3\xC1\xB7\\\xBF\xEB\xBA\xB4\\\xB0\xCB\xBF\xEB\xBA\xB4_\xB0\xCB_\xB0\xCB\xB1\xA4"; // 검용병_검_검광
    }
    return nullptr;
}

const char* ResolveMercenaryAccessoryStem(int merJob, int layer)
{
    // Ref RenderMercenary cases 4-7: 악세사리\%s with these PE stems.
    if (layer == 4) {
        switch (merJob) {
        case 6017: return "\xBF\xA9\\\xBF\xA9_\xC5\xD0\xB8\xF0\xC0\xDA"; // 여\여_털모자
        case 6018: return "\xBF\xA9\\\xBF\xA9_\xB0\xF1\xB5\xE5\xC7\xF7\xB5\xE5\xB1\xE2\xBE\xEE"; // 여\여_골든헤드기어
        case 6019: return "\xBF\xA9\\\xBF\xA9_\xB4\xEB\xC7\xFC\xB1\xDD\xB9\xE6\xBF\xEF"; // 여\여_대형금방울
        case 6020: return "\xBF\xA9\\\xBF\xA9_\xBF\xA3\xB8\xAE\xBD\xBA\xB8\xF0\xC0\xDA"; // 여\여_엘리스모자
        case 6021: return "\xBF\xA9\\\xBF\xA9_\xB0\xA1\xBA\xCE\xC5\xB0\xB0\xA1\xB8\xE9"; // 여\여_가부키가면
        case 6022: return "\xBF\xA9\\\xBF\xA9_\xBF\xA9\xBF\xD5\xC0\xC7\xC5\xF0\xB1\xB8"; // 여\여_여왕의투구
        case 6023: return "\xBF\xA9\\\xBF\xA9_\xC1\xF6\xB8\xA3\xC5\xB8\xBD\xBA\xB0\xA1\xB8\xE9"; // 여\여_지르타스가면
        case 6024: return "\xBF\xA9\\\xBF\xA9_\xBD\xC7\xB9\xF6\xC6\xBC\xBE\xC6\xB6\xF3"; // 여\여_실버티아라
        case 6025: return "\xBF\xA9\\\xBF\xA9_\xB0\xED\xBE\xE7\xC0\xCC\xB8\xF0\xC0\xDA"; // 여\여_고양이모자
        case 6026: return "\xBF\xA9\\\xBF\xA9_\xBF\xB9\xBB\xF6\xB8\xAE\xBA\xBB"; // 여\여_예쁜리본
        case 6027: return "\xB3\xB2\\\xB3\xB2_\xB0\xA3\xC8\xA3\xB8\xF0"; // 남\남_간호모
        case 6028: return "\xB3\xB2\\\xB3\xB2_\xB0\xCB\xC0\xBA\xB4\xAD\xB0\xA1\xB8\xAE\xB0\xB3"; // 남\남_검은눈가리개
        case 6029: return "\xB3\xB2\\\xB3\xB2_\xB0\xED\xBA\xED\xB8\xB0\xB0\xA1\xB8\xE9" "4\xC8\xA3"; // 남\남_고블린가면4호
        case 6030: return "\xB3\xB2\\\xB3\xB2_\xBE\xE7\xB8\xF0\xC0\xDA"; // 남\남_양모자
        case 6031: return "\xB3\xB2\\\xB3\xB2_\xB1\xC7\xC2\xFB\xC0\xBA\xB3\xCA\xB1\xB8\xB8\xAE"; // 남\남_귀찮은너구리
        case 6032: return "\xB3\xB2\\\xB3\xB2_\xB5\xB7\xC0\xD2\xC0\xBA\xC0\xDA\xC0\xC7\xB8\xB6\xC0\xBD"; // 남\남_돈잃은자의마음
        case 6033: return "\xB3\xB2\\\xB3\xB2_\xB8\xB6\xB8\xAE\xBF\xC0\xB3\xDD\xB8\xF0\xC0\xDA"; // 남\남_마리오넷모자
        case 6034: return "\xB3\xB2\\\xB3\xB2_\xB6\xF3\xC0\xCC\xBF\xC3\xB8\xB6\xBD\xBA\xC5\xA9"; // 남\남_라이온마스크
        case 6035: return "\xB3\xB2\\\xB3\xB2_\xC5\xAC\xB7\xCE\xBD\xBA\xC7\xEF\xB8\xDE"; // 남\남_클로스헬멧
        case 6036: return "\xB3\xB2\\\xB3\xB2_\xB7\xCE\xB5\xE5\xC4\xAB\xC8\xA3\xC0\xC7\xBB\xF3"; // 남\남_로드카호의뿔
        case 6037: return "\xB3\xB2\\\xB3\xB2_\xB9\xDD\xC3\xA2\xB0\xED"; // 남\남_반창고
        case 6038: return "\xB3\xB2\\\xB3\xB2_\xBA\xD0\xB3\xEB\xC0\xD4"; // 남\남_분노입
        case 6039: return "\xB3\xB2\\\xB3\xB2_\xC4\xDA\xB3\xEF\xB8\xAE\xB8\xF0\xC0\xDA"; // 남\남_코끼리모자
        case 6040: return "\xB3\xB2\\\xB3\xB2_\xBE\xDF\xB1\xB8\xB8\xF0\xC0\xDA"; // 남\남_야구모자
        case 6041: return "\xB3\xB2\\\xB3\xB2_\xC0\xE5\xB7\xC1\xB0\xC7"; // 남\남_장례건
        case 6042: return "\xB3\xB2\\\xB3\xB2_\xBA\xCE\xBF\xEB"; // 남\남_부용
        case 6043: return "\xB3\xB2\\\xB3\xB2_\xC5\xB8\xC0\xCC\xB0\xC5\xB8\xB6\xBD\xBA\xC5\xA9"; // 남\남_타이거마스크
        case 6044: return "\xB3\xB2\\\xB3\xB2_\xC3\xCA\xBD\xB9\xB4\xDE\xC5\xF0\xB1\xB8"; // 남\남_초승달투구
        case 6045: return "\xB3\xB2\\\xB3\xB2_\xBF\xA3\xC1\xA4\xB8\xB5\xB8\xF0\xC0\xDA"; // 남\남_엔젤링모자
        case 6046: return "\xB3\xB2\\\xB3\xB2_\xC5\xC2\xBE\xE7\xBD\xC5\xC0\xC7\xB8\xF0\xC0\xDA"; // 남\남_태양신의모자
        default: return nullptr;
        }
    }

    // Layers 5-7 only for rank-10 jobs (6026/6036/6046).
    if (merJob != 6026 && merJob != 6036 && merJob != 6046) {
        return nullptr;
    }
    if (layer == 5) {
        if (merJob == 6026) return "\xBF\xA9\\\xBF\xA9_\xB2\xBF\xC0\xD4"; // 여\여_꽃잎
        if (merJob == 6036) return "\xB3\xB2\\\xB3\xB2_\xC5\xE4\xBD\xBA\xC6\xAE"; // 남\남_토스트
        return "\xB3\xB2\\\xB3\xB2_\xB4\xE3\xB9\xE8"; // 남\남_담배
    }
    if (layer == 6) {
        if (merJob == 6026) return "\xBF\xA9\\\xBF\xA9_\xBF\xE4\xC1\xA4\xC0\xC7\xB1\xC7"; // 여\여_요정의귀
        return "\xB3\xB2\\\xB3\xB2_\xBF\xE4\xC1\xA4\xC0\xC7\xB1\xC7"; // 남\남_요정의귀
    }
    if (layer == 7) {
        if (merJob == 6026) return "\xBF\xA9\\\xBF\xA9_\xB9\xCC\xBD\xBA\xC6\xBD\xB7\xCE\xC1\xEE"; // 여\여_미스틱로즈
        if (merJob == 6036) return "\xB3\xB2\\\xB3\xB2_\xC5\xB0\xC5\xB0\xBF\xEC\xBD\xBA\xB4\xAD\xB0\xA1\xB8\xAE\xB0\xB3"; // 남\남_타키우스눈가리개
        return "\xB3\xB2\\\xB3\xB2_\xBD\xC3\xC0\xCC\xC5\xAC\xB7\xD3\xBD\xBA\xBE\xC6\xC0\xCC"; // 남\남_사이클롭스아이
    }
    return nullptr;
}

bool DrawMercenaryBillboard(BillboardComposeSurface& bitmap,
    const CPc& actor,
    int drawX,
    int drawY,
    int bodyAction,
    int motion,
    int* outJob)
{
    const int merJob = ResolveDisplayJob(actor);
    CActRes* bodyActRes = nullptr;
    CSprRes* bodySprRes = nullptr;
    const CMotion* bodyMotion = nullptr;
    if (!ResolveNonPcBillboardMotion(actor, bodyAction, motion, &bodyActRes, &bodySprRes, &bodyMotion)
        || !bodyActRes
        || !bodySprRes
        || !bodyMotion) {
        return false;
    }

    // Match Ref idle lock so body/head attach points stay aligned.
    int layerMotion = motion;
    if (bodyAction < 8) {
        layerMotion = 0;
        const CMotion* idleMotion = bodyActRes->GetMotion(bodyAction, 0);
        if (idleMotion) {
            bodyMotion = idleMotion;
        }
    }

    bitmap.BltSprite(drawX, drawY, bodySprRes, const_cast<CMotion*>(bodyMotion), bodySprRes->m_pal);

    // Head: (MerJob % 23) + 1, female for archer / male otherwise. Paths via Session GetHead*.
    int headId = (merJob % 23) + 1;
    const int sex = (merJob >= 6017 && merJob <= 6026) ? 0 : 1;
    char headAct[MAX_PATH] = {};
    char headSpr[MAX_PATH] = {};
    g_session.GetHeadActName(merJob, &headId, sex, headAct);
    g_session.GetHeadSprName(merJob, &headId, sex, headSpr);

    CActRes* headActRes = g_resMgr.GetAs<CActRes>(headAct);
    CSprRes* headSprRes = g_resMgr.GetAs<CSprRes>(headSpr);
    const CMotion* headMotion = nullptr;
    if (headActRes && headSprRes) {
        headMotion = headActRes->GetMotion(bodyAction, layerMotion);
        if (!headMotion) {
            headMotion = headActRes->GetMotion(bodyAction, 0);
        }
        if (headMotion) {
            POINT headOffset{};
            ApplyAttachPointDelta(bodyMotion, headMotion, &headOffset);
            bitmap.BltSprite(drawX + headOffset.x,
                drawY + headOffset.y,
                headSprRes,
                const_cast<CMotion*>(headMotion),
                headSprRes->m_pal);
        }
    }

    char actPath[MAX_PATH] = {};
    char sprPath[MAX_PATH] = {};
    if (const char* weaponStem = ResolveMercenaryWeaponStem(merJob)) {
        std::sprintf(actPath, "data\\sprite\\%s.act", weaponStem);
        std::sprintf(sprPath, "data\\sprite\\%s.spr", weaponStem);
        DrawMercenaryLayerSprite(bitmap, drawX, drawY, bodyAction, layerMotion, actPath, sprPath, bodyMotion, headMotion, false, false);
    }
    if (const char* flashStem = ResolveMercenaryWeaponFlashStem(merJob)) {
        std::sprintf(actPath, "data\\sprite\\%s.act", flashStem);
        std::sprintf(sprPath, "data\\sprite\\%s.spr", flashStem);
        DrawMercenaryLayerSprite(bitmap, drawX, drawY, bodyAction, layerMotion, actPath, sprPath, bodyMotion, headMotion, false, false);
    }

    // Rank cosmetics: layers 4 always, 5-7 only for *10 jobs (Ref ML>=5 gate).
    const int maxLayer = (merJob == 6026 || merJob == 6036 || merJob == 6046) ? 7 : 4;
    for (int layer = 4; layer <= maxLayer; ++layer) {
        const char* accStem = ResolveMercenaryAccessoryStem(merJob, layer);
        if (!accStem) {
            continue;
        }
        // EXE: 악세사리\%s — Session kAccessorySpriteRoot is data\sprite\악세사리\
        std::sprintf(actPath, "data\\sprite\\\xBE\xC7\xBC\xBC\xBB\xE7\xB8\xAE\\%s.act", accStem);
        std::sprintf(sprPath, "data\\sprite\\\xBE\xC7\xBC\xBC\xBB\xE7\xB8\xAE\\%s.spr", accStem);
        DrawMercenaryLayerSprite(bitmap, drawX, drawY, bodyAction, layerMotion, actPath, sprPath, bodyMotion, headMotion, false, true);
    }

    if (outJob) {
        *outJob = merJob;
    }
    return true;
}

bool DrawMvpTombFallback(BillboardComposeSurface& bitmap, int anchorX, int anchorY, int* outJob)
{
    auto* pixels = bitmap.GetImageData();
    const int width = static_cast<int>(bitmap.GetWidth());
    const int height = static_cast<int>(bitmap.GetHeight());
    if (!pixels || anchorX < 16 || anchorX + 16 >= width || anchorY < 34 || anchorY + 2 >= height) {
        return false;
    }

    // Opaque pixels keep the marker selectable through the normal billboard hit test.
    for (int y = -34; y <= 2; ++y) {
        const int halfWidth = y >= -3 ? 16 : (std::min)(12, 8 + y + 34);
        auto* row = pixels + static_cast<std::size_t>(anchorY + y) * width + anchorX;
        std::fill_n(row - halfWidth, halfWidth * 2 + 1, 0xff3d4347u);
        if (y > -33 && y < 2) {
            std::fill_n(row - halfWidth + 2, halfWidth * 2 - 3, 0xff9aa2a6u);
        }
        if (y == -21 || y == -16) std::fill_n(row - 6, 13, 0xff646c70u);
    }
    if (outJob) *outJob = kMvpTombJob;
    return true;
}

bool DrawNonPcBillboard(BillboardComposeSurface& bitmap,
    const CPc& actor,
    int drawX,
    int drawY,
    int bodyAction,
    int motion,
    int* outJob)
{
    if (IsHumanoidMercenaryJob(ResolveDisplayJob(actor))) {
        return DrawMercenaryBillboard(bitmap, actor, drawX, drawY, bodyAction, motion, outJob);
    }

    CActRes* actRes = nullptr;
    CSprRes* sprRes = nullptr;
    const CMotion* spriteMotion = nullptr;
    if (!ResolveNonPcBillboardMotion(actor, bodyAction, motion, &actRes, &sprRes, &spriteMotion)) {
        if (ResolveDisplayJob(actor) == kMvpTombJob) {
            return DrawMvpTombFallback(bitmap, drawX, drawY, outJob);
        }
        if (IsPortalFallbackJob(actor.m_job)) {
            return false;
        }
        return DrawWarpPortalFallback(bitmap, actor, outJob);
    }

    if (!spriteMotion) {
        return false;
    }

    bitmap.BltSprite(drawX, drawY, sprRes, const_cast<CMotion*>(spriteMotion), sprRes->m_pal);
    const bool drawOk = true;

    if (outJob) {
        *outJob = ResolveDisplayJob(actor);
    }
    return drawOk;
}

using FrameClock = std::chrono::steady_clock;

struct NonPcFrame {
    SharedNonPcBillboardKey key;
    u32 gid;
    NonPcBillboardComposeConfig config{};
    tagRECT bounds{};
    ro::maptex::Prepared image{};
    double composeMs = 0;
};

// One speculative image at a time. Workers own pixels only. No CPc,
// resource pointers, graphics settings reads or device access on workers.
std::future<NonPcFrame> pendingFrame;
SharedNonPcBillboardKey pendingKey;

bool PublishNonPcFrame(NonPcFrame& frame, bool speculative)
{
    auto& cache = GetSharedNonPcBillboardCache();
    if (cache.count(frame.key)) return true;
    const auto start = FrameClock::now();
    const auto& c = frame.config;
    const auto& key = frame.key;
    if (speculative && frame.image.factor > 1 &&
        (!frame.image.scaled || frame.image.factor != ro::maptex::Factor(c.width, c.height) ||
         frame.image.algorithm != GetCachedGraphicsSettings().textureUpscaleAlgorithm))
        return false;
    auto texture = std::make_unique<CTexture>();
    texture->m_cachedBillboard = true;
    if (!texture->Create(c.width, c.height, PF_A8R8G8B8)) return false;
    SetActorBillboardDebugName(texture.get(), frame.gid, key.job, key.action, key.motion, false);
    const auto created = FrameClock::now();
    // Discard obsolete speculative results after a graphics settings change.
    if (!ro::maptex::Upload(*texture, frame.image, c.width, c.height, true)) {
        if (speculative && frame.image.factor > 1) return false;
        texture->Update(0, 0, c.width, c.height, frame.image.source.data(), true, c.width * 4);
    }
    cache.emplace(key, SharedNonPcBillboardValue{texture.get(), frame.bounds, c.width, c.height,
                                                c.anchorX, c.anchorY});
    texture.release();
    billboardUploadBudget.observe(std::chrono::duration_cast<std::chrono::microseconds>(
        FrameClock::now() - start));
    if (DebugLogEnabled(DebugLogPerformance)) {
        const double create = std::chrono::duration<double, std::milli>(created-start).count();
        const double upload = std::chrono::duration<double, std::milli>(FrameClock::now()-created).count();
        if (frame.composeMs + frame.image.filterMs + create + upload >= 1.0)
            DbgAlways("[ActorFramePerf] gid=%u job=%d action=%d motion=%d warm=%d compose=%.3fms filter=%.3fms create=%.3fms upload=%.3fms\n",
                frame.gid, key.job, key.action, key.motion, int(speculative), frame.composeMs,
                frame.image.filterMs, create, upload);
    }
    return true;
}

bool PublishReadyFrame()
{
    if (!pendingFrame.valid() ||
        pendingFrame.wait_for(std::chrono::seconds(0)) != std::future_status::ready) return false;
    try {
        auto frame = pendingFrame.get();
        return PublishNonPcFrame(frame, true);
    } catch (const std::exception& e) {
        DbgError("[BillboardWarmup] discarded frame: %s\n", e.what());
        return false;
    }
}

bool PopulateSharedNonPcBillboardFrame(CPc& actor, int displayJob, int bodyAction, int motion,
                                       bool warmup = false)
{
    SharedNonPcBillboardKey frameKey{ displayJob, bodyAction, motion };
    auto& sharedCache = GetSharedNonPcBillboardCache();
    if (sharedCache.count(frameKey)) return true;

    const auto start = FrameClock::now();
    // Same action, sprite and palette. Motion events still run for each
    // timeline position. Only the blit inputs determine this texture.
    CActRes* act = nullptr;
    CSprRes* spr = nullptr;
    const CMotion* pose = nullptr;
    if (!IsHumanoidMercenaryJob(displayJob) &&
        ResolveNonPcBillboardMotion(actor, bodyAction, motion, &act, &spr, &pose) &&
        !pose->sprClips.empty() && act->GetMotionCount(bodyAction) <= kSharedNonPcWarmupMotionLimit) {
        for (int i = 0; i < act->GetMotionCount(bodyAction); ++i) {
            const auto* other = act->GetMotion(bodyAction, i);
            if (i == motion || !other || other->sprClips.size() != pose->sprClips.size() ||
                std::memcmp(other->sprClips.data(), pose->sprClips.data(),
                            pose->sprClips.size() * sizeof(CSprClip))) continue;
            const auto it = sharedCache.find({displayJob, bodyAction, i});
            if (it != sharedCache.end() && it->second.texture) {
                sharedCache.emplace(frameKey, it->second);
                billboardFrameSource = "identical";
                return true;
            }
        }
    }

    char perfName[96];
    std::snprintf(perfName, sizeof(perfName), "job=%d action=%d motion=%d", displayJob, bodyAction, motion);
    AssetLoadPerf perf("non-pc-billboard", perfName);
    NonPcBillboardComposeConfig composeConfig{};
    if (!ResolveNonPcBillboardComposeConfig(actor, bodyAction, motion, &composeConfig)) {
        composeConfig.width = kPlayerBillboardComposeWidth;
        composeConfig.height = kPlayerBillboardComposeHeight;
        composeConfig.anchorX = kPlayerBillboardAnchorX;
        composeConfig.anchorY = kPlayerBillboardAnchorY;
    }

    BillboardComposeSurface composeSurface(composeConfig.width, composeConfig.height);

    int resolvedJob = -1;
    if (!DrawNonPcBillboard(composeSurface,
            actor,
            composeConfig.anchorX,
            composeConfig.anchorY,
            bodyAction,
            motion,
            &resolvedJob)) {
        return false;
    }

    tagRECT opaqueBounds{};
    if (!FindOpaqueBounds(composeSurface.GetImageData(),
            static_cast<int>(composeSurface.GetWidth()),
            static_cast<int>(composeSurface.GetHeight()),
            &opaqueBounds)) {
        return false;
    }

    composeSurface.PrepareUpload(opaqueBounds);
    NonPcFrame frame{frameKey, actor.m_gid, composeConfig, opaqueBounds};
    frame.image.source = composeSurface.TakePixels();
    frame.image.factor = ro::maptex::Factor(composeConfig.width, composeConfig.height);
    frame.image.algorithm = GetCachedGraphicsSettings().textureUpscaleAlgorithm;
    frame.composeMs = std::chrono::duration<double, std::milli>(FrameClock::now()-start).count();
    if (frame.image.factor > 1) {
        if (warmup) {
            pendingKey = frameKey;
            pendingFrame = ro::WorkerPool::instance().trySubmit([frame = std::move(frame)]() mutable {
                ro::maptex::FilterBillboard(frame.image, frame.config.width, frame.config.height);
                return std::move(frame);
            });
            return true;
        }
        ro::maptex::FilterBillboard(frame.image, composeConfig.width, composeConfig.height, true);
    }
    return PublishNonPcFrame(frame, warmup);
}

bool PrimeNonPcBillboardStrip(CPc& actor, CActRes* actRes, int displayJob, int bodyAction, int currentMotion)
{
    const int motionCount = actRes->GetMotionCount(bodyAction);
    if (motionCount <= 1 || motionCount > kSharedNonPcWarmupMotionLimit
        || currentMotion < -1 || currentMotion >= motionCount) {
        return false;
    }

    auto& progress = GetNonPcBillboardWarmupProgress()[SharedNonPcBillboardStripKey{ displayJob, bodyAction }];
    if (progress.motionCount != motionCount) {
        progress.Start(motionCount, currentMotion);
    }
    const auto& cache = GetSharedNonPcBillboardCache();
    for (int motion = progress.Next(); motion >= 0; motion = progress.Next()) {
        if (cache.find(SharedNonPcBillboardKey{ displayJob, bodyAction, motion }) != cache.end()) {
            continue;
        }
        // ACT fade-outs can end in deliberately blank frames. Skip only
        // speculative composition, keeping the animation timeline intact.
        const CMotion* frame = actRes->GetMotion(bodyAction, motion);
        if (frame && frame->sprClips.empty() && !IsHumanoidMercenaryJob(displayJob)) {
            continue;
        }
        if (!PopulateSharedNonPcBillboardFrame(actor, displayJob, bodyAction, motion, true)) {
            DbgError("[BillboardWarmup] failed job=%d action=%d motion=%d\n", displayJob, bodyAction, motion);
        }
        return true;
    }
    return false;
}


template <typename T>
bool ReadValue(const unsigned char*& cursor, const unsigned char* end, T& out)
{
    if (cursor + sizeof(T) > end) {
        return false;
    }
    std::memcpy(&out, cursor, sizeof(T));
    cursor += sizeof(T);
    return true;
}

bool ReadBytes(const unsigned char*& cursor, const unsigned char* end, void* out, size_t size)
{
    if (cursor + size > end) {
        return false;
    }
    std::memcpy(out, cursor, size);
    cursor += size;
    return true;
}

struct ActHeader {
    unsigned short id;
    unsigned short ver;
    unsigned short count;
    unsigned char reserved[10];
};

struct ActClipV1 {
    int x;
    int y;
    int sprIndex;
    int flags;
};

struct ActClipV2 {
    int x;
    int y;
    int sprIndex;
    int flags;
    unsigned char r;
    unsigned char g;
    unsigned char b;
    unsigned char a;
    float zoom;
    int angle;
    int clipType;
};

struct ActClipV4 {
    int x;
    int y;
    int sprIndex;
    int flags;
    unsigned char r;
    unsigned char g;
    unsigned char b;
    unsigned char a;
    float zoomX;
    float zoomY;
    int angle;
    int clipType;
};

struct ActClipV5Extra {
    int width;
    int height;
};

struct ActAttachPoint {
    int reserved;
    int x;
    int y;
    int attr;
};

// Ref/Action.cpp CActRes::Load / ReCalcClipXY. ACT versions >= 0x200 store the
// sprite center. The original converts that to a top-left before any renderer
// reads the clip. Width/height are doubled when the sprite is a half image.
void ReCalcClipXY(CSprClip& clip, int cx, int cy, int isHalfW, int isHalfH)
{
    if (clip.zoomX == 0.0f || clip.zoomY == 0.0f) {
        return;
    }

    const int width = isHalfW ? cx * 2 : cx;
    const int height = isHalfH ? cy * 2 : cy;
    const int halfW = width / 2 + width % 2;
    const int halfH = height / 2 + height % 2;
    clip.x = static_cast<int>((static_cast<double>(clip.x) - static_cast<double>(halfW) * clip.zoomX) / clip.zoomX);
    clip.y = static_cast<int>((static_cast<double>(clip.y) - static_cast<double>(halfH) * clip.zoomY) / clip.zoomY);
}

void ReCalcClipFromSprite(CSprClip& clip, const CSprRes* sprites)
{
    if (!sprites || clip.sprIndex < 0) {
        return;
    }

    const SprImg* image = sprites->GetSprite(clip.clipType, clip.sprIndex);
    if (!image) {
        return;
    }

    ReCalcClipXY(clip, image->width, image->height, image->isHalfW, image->isHalfH);
}

} // namespace

CActRes::CActRes() : numMaxClipPerMotion(0) {}
CActRes::~CActRes() { Reset(); }

bool CActRes::LoadFromBuffer(const char* fName, const unsigned char* buffer, int size)
{
    LOG_ACT_LOAD("[ActLoad] LoadFromBuffer: '%s' size=%d\n", fName ? fName : "(null)", size);

    LOG_ACT_LOAD("[ActLoad] Calling Reset...\n");
    Reset();
    LOG_ACT_LOAD("[ActLoad] Reset done\n");
    if (!buffer || size < static_cast<int>(sizeof(ActHeader))) {
        LOG_ACT_LOAD("[ActLoad] FAIL: null/short buffer\n");
        return false;
    }

    const unsigned char* cursor = buffer;
    const unsigned char* end = buffer + size;

    ActHeader header{};
    if (!ReadValue(cursor, end, header)) {
        LOG_ACT_LOAD("[ActLoad] FAIL: could not read header\n");
        return false;
    }
    LOG_ACT_LOAD("[ActLoad] id=0x%04X ver=0x%04X count=%u\n", header.id, header.ver, header.count);
    if (header.id != 17217 || header.ver > 0x205u) {
        LOG_ACT_LOAD("[ActLoad] FAIL: bad id or ver\n");
        return false;
    }

    // Versions below 0x205 take the size from the sibling SPR. Version 0x205
    // stores that logical size beside each clip and does not consult the SPR.
    CSprRes* siblingSprites = nullptr;
    if (fName && header.ver >= 0x200u && header.ver < 0x205u) {
        std::string sprName(fName);
        const std::string::size_type dot = sprName.find_last_of('.');
        if (dot != std::string::npos) {
            sprName.replace(dot, std::string::npos, ".spr");
            siblingSprites = g_resMgr.GetAs<CSprRes>(sprName.c_str());
        }
    }

    LOG_ACT_LOAD("[ActLoad] actions.resize(%u)...\n", header.count);
    actions.resize(header.count);
    LOG_ACT_LOAD("[ActLoad] m_delay.assign(%u)...\n", header.count);
    m_delay.assign(header.count, 4.0f);
    LOG_ACT_LOAD("[ActLoad] Starting action parse loop\n");

    for (unsigned int actionIndex = 0; actionIndex < header.count; ++actionIndex) {
        unsigned int motionCount = 0;
        if (!ReadValue(cursor, end, motionCount)) {
            LOG_ACT_LOAD("[ActLoad] FAIL: action[%u] could not read motionCount\n", actionIndex);
            Reset();
            return false;
        }
        LOG_ACT_LOAD("[ActLoad] action[%u] motionCount=%u\n", actionIndex, motionCount);

        CAction& action = actions[actionIndex];
        action.motions.resize(motionCount);
        for (unsigned int motionIndex = 0; motionIndex < motionCount; ++motionIndex) {
            CMotion& motion = action.motions[motionIndex];
            if (!ReadBytes(cursor, end, &motion.range1, sizeof(RECT)) ||
                !ReadBytes(cursor, end, &motion.range2, sizeof(RECT))) {
                LOG_ACT_LOAD("[ActLoad] FAIL: action[%u] motion[%u] range read failed\n", actionIndex, motionIndex);
                Reset();
                return false;
            }

            unsigned int spriteCount = 0;
            if (!ReadValue(cursor, end, spriteCount)) {
                LOG_ACT_LOAD("[ActLoad] FAIL: action[%u] motion[%u] spriteCount read failed\n", actionIndex, motionIndex);
                Reset();
                return false;
            }
            LOG_ACT_LOAD("[ActLoad] action[%u] motion[%u] spriteCount=%u\n", actionIndex, motionIndex, spriteCount);

            motion.sprClips.resize(spriteCount);
            numMaxClipPerMotion = (std::max)(numMaxClipPerMotion, static_cast<int>(spriteCount));

            for (unsigned int clipIndex = 0; clipIndex < spriteCount; ++clipIndex) {
                CSprClip& clip = motion.sprClips[clipIndex];
                clip.r = 0xFF;
                clip.g = 0xFF;
                clip.b = 0xFF;
                clip.a = 0xFF;
                clip.zoomX = 1.0f;
                clip.zoomY = 1.0f;
                clip.angle = 0;
                clip.clipType = 0;

                if (header.ver >= 0x204u) {
                    ActClipV4 src{};
                    if (!ReadValue(cursor, end, src)) {
                        LOG_ACT_LOAD("[ActLoad] FAIL: clip[%u] V4 read failed\n", clipIndex);
                        Reset();
                        return false;
                    }
                    clip.x = src.x;
                    clip.y = src.y;
                    clip.sprIndex = src.sprIndex;
                    clip.flags = src.flags;
                    clip.r = src.r;
                    clip.g = src.g;
                    clip.b = src.b;
                    clip.a = src.a;
                    clip.zoomX = src.zoomX;
                    clip.zoomY = src.zoomY;
                    clip.angle = src.angle;
                    clip.clipType = src.clipType;

                    if (header.ver >= 0x205u) {
                        ActClipV5Extra extra{};
                        if (!ReadValue(cursor, end, extra)) {
                            LOG_ACT_LOAD("[ActLoad] FAIL: clip[%u] V5 extra read failed\n", clipIndex);
                            Reset();
                            return false;
                        }
                        if (clip.sprIndex != -1) {
                            ReCalcClipXY(clip, extra.width, extra.height, 0, 0);
                        }
                    } else if (clip.sprIndex != -1) {
                        ReCalcClipFromSprite(clip, siblingSprites);
                    }
                } else if (header.ver >= 0x200u) {
                    ActClipV2 src{};
                    if (!ReadValue(cursor, end, src)) {
                        LOG_ACT_LOAD("[ActLoad] FAIL: clip[%u] V2 read failed\n", clipIndex);
                        Reset();
                        return false;
                    }
                    clip.x = src.x;
                    clip.y = src.y;
                    clip.sprIndex = src.sprIndex;
                    clip.flags = src.flags;
                    clip.r = src.r;
                    clip.g = src.g;
                    clip.b = src.b;
                    clip.a = src.a;
                    clip.zoomX = src.zoom;
                    clip.zoomY = src.zoom;
                    clip.angle = src.angle;
                    clip.clipType = src.clipType;
                    if (clip.sprIndex != -1) {
                        ReCalcClipFromSprite(clip, siblingSprites);
                    }
                } else {
                    ActClipV1 src{};
                    if (!ReadValue(cursor, end, src)) {
                        LOG_ACT_LOAD("[ActLoad] FAIL: clip[%u] V1 read failed\n", clipIndex);
                        Reset();
                        return false;
                    }
                    clip.x = src.x;
                    clip.y = src.y;
                    clip.sprIndex = src.sprIndex;
                    clip.flags = src.flags;
                }
            }

            motion.eventId = -1;
            if (header.ver >= 0x200u) {
                if (!ReadValue(cursor, end, motion.eventId)) {
                    LOG_ACT_LOAD("[ActLoad] FAIL: action[%u] motion[%u] eventId read failed\n", actionIndex, motionIndex);
                    Reset();
                    return false;
                }
                if (header.ver == 0x200u) {
                    motion.eventId = -1;
                }
            }

            motion.attachCount = 0;
            motion.attachInfo.clear();
            if (header.ver >= 0x203u) {
                if (!ReadValue(cursor, end, motion.attachCount)) {
                    LOG_ACT_LOAD("[ActLoad] FAIL: action[%u] motion[%u] attachCount read failed\n", actionIndex, motionIndex);
                    Reset();
                    return false;
                }
                if (motion.attachCount < 0) {
                    LOG_ACT_LOAD("[ActLoad] FAIL: action[%u] motion[%u] negative attachCount=%d\n", actionIndex, motionIndex, motion.attachCount);
                    Reset();
                    return false;
                }

                motion.attachInfo.resize(static_cast<size_t>(motion.attachCount));
                for (int attachIndex = 0; attachIndex < motion.attachCount; ++attachIndex) {
                    ActAttachPoint src{};
                    if (!ReadValue(cursor, end, src)) {
                        LOG_ACT_LOAD("[ActLoad] FAIL: action[%u] motion[%u] attach[%d] read failed\n", actionIndex, motionIndex, attachIndex);
                        Reset();
                        return false;
                    }

                    CAttachPointInfo& dst = motion.attachInfo[static_cast<size_t>(attachIndex)];
                    dst.x = src.x;
                    dst.y = src.y;
                    dst.attr = src.attr;
                }
            }
        }
    }

    if (header.ver >= 0x201u) {
        unsigned int eventCount = 0;
        if (!ReadValue(cursor, end, eventCount)) {
            LOG_ACT_LOAD("[ActLoad] FAIL: eventCount read failed\n");
            Reset();
            return false;
        }
        LOG_ACT_LOAD("[ActLoad] eventCount=%u\n", eventCount);
        m_events.resize(eventCount);
        for (unsigned int i = 0; i < eventCount; ++i) {
            char eventName[40] = {};
            if (!ReadBytes(cursor, end, eventName, sizeof(eventName))) {
                LOG_ACT_LOAD("[ActLoad] FAIL: event[%u] name read failed\n", i);
                Reset();
                return false;
            }
            m_events[i] = eventName;
        }
    }

    if (header.ver >= 0x202u) {
        for (unsigned int i = 0; i < header.count; ++i) {
            if (!ReadValue(cursor, end, m_delay[i])) {
                LOG_ACT_LOAD("[ActLoad] FAIL: delay[%u] read failed\n", i);
                Reset();
                return false;
            }
        }
    }

    // Equivalent to ResolveAvailableActionIndex for in-range directions.
    // Only the first direction of each family can serve as a fallback.
    directionalActions.resize(actions.size());
    int fallback = -1;
    for (size_t i = 0; i < actions.size(); ++i) {
        const bool available = !actions[i].motions.empty();
        if (available && i % 8 == 0) fallback = static_cast<int>(i);
        directionalActions[i] = available ? static_cast<int>(i) : fallback;
    }
    LOG_ACT_LOAD("[ActLoad] SUCCESS: '%s' actions=%u\n", fName ? fName : "(null)", header.count);
    return true;
}

bool CActRes::Load(const char* fName) { return CRes::Load(fName); }
CRes* CActRes::Clone() { return new CActRes(); }
void CActRes::Reset() { directionalActions.clear(); actions.clear(); m_events.clear(); m_delay.clear(); numMaxClipPerMotion = 0; }

float CActRes::GetDelay(int actionIndex) const {
    if (actionIndex < 0 || actionIndex >= static_cast<int>(m_delay.size())) {
        return kDefaultMotionDelay;
    }
    return m_delay[actionIndex];
}

int CActRes::GetMotionCount(int actionIndex) const {
    if (actionIndex < 0 || actionIndex >= static_cast<int>(actions.size())) {
        return 0;
    }
    return static_cast<int>(actions[actionIndex].motions.size());
}

const CMotion* CActRes::GetMotion(int actionIndex, int motionIndex) const {
    if (actionIndex < 0 || actionIndex >= static_cast<int>(actions.size())) {
        return nullptr;
    }
    const CAction& action = actions[actionIndex];
    if (motionIndex < 0 || motionIndex >= static_cast<int>(action.motions.size())) {
        return nullptr;
    }
    return &action.motions[motionIndex];
}

const char* CActRes::GetEventName(int eventIndex) const {
    if (eventIndex < 0 || eventIndex >= static_cast<int>(m_events.size())) {
        return "";
    }
    return m_events[static_cast<size_t>(eventIndex)].c_str();
}

// CGameObject stubs
// CGameObject::~CGameObject() {} // defined in header as virtual

// CRenderObject stubs
void CRenderObject::SetArgb(int alpha, int red, int green, int blue)
{
    if (alpha != -1) {
        m_u28.m_sprColor.u.s.a = static_cast<u8>(alpha);
    }
    if (red != -1) {
        m_u28.m_sprColor.u.s.r = static_cast<u8>(red);
    }
    if (green != -1) {
        m_u28.m_sprColor.u.s.g = static_cast<u8>(green);
    }
    if (blue != -1) {
        m_u28.m_sprColor.u.s.b = static_cast<u8>(blue);
    }
}

CRenderObject::CRenderObject()
    : m_pos{ 0.0f, 0.0f, 0.0f }
    , m_baseAction(0)
    , m_curAction(0)
    , m_curMotion(0)
    , m_oldBaseAction(0)
    , m_oldMotion(0)
    , m_bodyPalette(0)
    , m_roty(0.0f)
    , m_zoom(1.0f)
    , m_shadowZoom(1.0f)
    , m_motionSpeed(1.0f)
    , m_lastPixelRatio(1.0f)
    , m_loopCountOfmotionFinish(1.0f)
    , m_modifyFactorOfmotionSpeed(1.0f)
    , m_modifyFactorOfmotionSpeed2(1.0f)
    , m_motionType(0)
    , m_stateId(0)
    , m_oldstateId(0)
    , m_sprShift(0)
    , m_sprAngle(0)
    , m_offsetOow(0)
    , m_colorOfSingleColor(0xFFFF0000u)
    , m_singleColorStartTick(timeGetTime())
    , m_stateStartTick(timeGetTime())
    , m_oldColor{ 0, 0, 0, 0 }
    , m_curColor{ 0, 0, 0, 0 }
    , m_isLieOnGround(0)
    , m_isMotionFinished(0)
    , m_isMotionFreezed(0)
    , m_isSingleColor(0)
    , m_isVisible(1)
    , m_isVisibleBody(1)
    , m_alwaysTopLayer(0)
    , m_isSprArgbFixed(0)
    , m_shadowOn(0)
    , m_shouldAddPickInfo(0)
    , m_isPc(0)
    , m_lastTlvertX(0)
    , m_lastTlvertY(0)
    , m_forceAct(0)
    , m_forceMot(0)
    , m_forceAct2{ 0, 0, 0, 0, 0 }
    , m_forceMot2{ 0, 0, 0, 0, 0 }
    , m_forceMaxMot(0)
    , m_forceAnimSpeed(10) // Ref/GameActor.cpp:8969
    , m_forceFinishedAct(0)
    , m_forceFinishedMot(0)
    , m_forceStartMot(0)
    , m_isForceState(0)
    , m_isForceAnimLoop(0)
    , m_isForceAnimation(0)
    , m_isForceAnimFinish(0)
    , m_isForceState2(0)
    , m_isForceState3(0)
    , m_forceStateCnt(0)

    , m_BodyLight(0)
    , m_BeZero(0)
    , m_BodyFlag(0)
    , m_BodySin(0)
    , m_BodySin2(0)
    , m_BodySin3(0)
    , m_BodySin4(0)
    , m_BodySin5(0)
    , m_BodyTime(0)
    , m_BodyTime2(0)
    , m_BodyTime3(0)
    , m_FlyMove(0)
    , m_FlyNow(0)
    , m_camp(0)
    , m_charfont(0)
    , m_BodyAni(0)
    , m_BodyAct(0)
    , m_BodyAniFrame(0)
    , m_sprRes(nullptr)
    , m_actRes(nullptr)
{
    m_u28.m_sprArgb = 0xFFFFFFFFu;
}

void CRenderObject::SetAction(int act, int mot, int type) {
    CActRes* actRes = ResolveRuntimeActorActRes(this);
    if (CGameActor* actor = dynamic_cast<CGameActor*>(this)) {
        if (actor->m_isPc != 0) {
            if (CActRes* transientActRes = ResolvePcTransientActRes(*actor, act)) {
                actRes = transientActRes;
            }
        }
    }
    const float baseDelay = actRes ? actRes->GetDelay(act) : kDefaultMotionDelay;
    const float clampedDelay = (std::max)(kDefaultMotionSpeedFactor, baseDelay);

    m_baseAction = act;
    m_curAction = act;
    m_curMotion = 0;
    m_oldBaseAction = act;
    m_oldMotion = 0;
    m_motionType = type;
    m_motionSpeed = clampedDelay * (m_modifyFactorOfmotionSpeed > 0.0f
        ? m_modifyFactorOfmotionSpeed
        : kDefaultMotionSpeedFactor);
    m_isMotionFinished = 0;
    m_loopCountOfmotionFinish = 1.0f;
    m_modifyFactorOfmotionSpeed = kDefaultMotionSpeedFactor;
    m_isForceState = 0;
    m_isForceState2 = 0;
    m_isForceState3 = 0;

    if (CGameActor* actor = dynamic_cast<CGameActor*>(this)) {
        const bool isLocalPlayer = actor->m_gid != 0
            && (actor->m_gid == g_session.m_gid || actor->m_gid == g_session.m_aid);
        if (isLocalPlayer && (act == 24 || act == 80 || act == 88)) {
            DbgLog("[ActorTrace] SetAction gid=%u state=%d act=%d mot=%d type=%d delay=%.3f motionSpeed=%.3f\n",
                actor->m_gid,
                actor->m_stateId,
                act,
                mot,
                type,
                clampedDelay,
                m_motionSpeed);
        }
    }
}

void CRenderObject::ArmCastMotionFreeze(u32 duration, u32 now)
{
    m_castFreezeEndTick = now + duration;
}

void CRenderObject::ClearCastMotionFreeze()
{
    m_castFreezeEndTick.reset();
}

void CRenderObject::ExpireCastMotionFreeze(u32 now)
{
    if (m_castFreezeEndTick && ro::timer::TickDelta(now, *m_castFreezeEndTick) > 0) {
        ClearCastMotionFreeze();
    }
}

bool CRenderObject::IsMotionFrozen() const
{
    return m_isMotionFreezed != 0 || m_bladeStop == BladeStopPresentation::Frozen
        || m_packetBladeStopTarget || m_castFreezeEndTick.has_value();
}

bool CRenderObject::HasBladeStopForceAnimation() const
{
    if (!m_isForceState || !m_forceStateEndTick || m_forceAct != 96 || m_forceStartMot != 4
        || m_forceMaxMot != 4 || m_forceFinishedAct != 96 || m_forceFinishedMot != 4) {
        return false;
    }
    // Other skills can select the same pose with a different duration.
    const u32 duration = *m_forceStateEndTick - m_forceStateStartTick;
    return duration == 0x5F5E0FFu || duration == 1u;
}

void CRenderObject::SetPacketBladeStop(bool source, bool target)
{
    if (source != m_packetBladeStopSource) {
        // Preserve a newer forced animation when the packet's pose has already been replaced.
        if (source || HasBladeStopForceAnimation()) {
            SetForceAnimation(96, 4, 4, 96, 4, 1, source ? 0x5F5E0FFu : 1u, 0);
        }
    }
    m_packetBladeStopSource = source;
    m_packetBladeStopTarget = target;
}

bool CRenderObject::GetBladeStopPose(int& action, int& motion)
{
    // A normal post-cast motion can reset the force state while the pair is still active.
    const bool packetHold = m_packetBladeStopSource && !m_isForceState && !m_isForceState2 && !m_isForceState3;
    if (m_bladeStop != BladeStopPresentation::Pose && !HasBladeStopForceAnimation() && !packetHold) {
        return false;
    }
    action = 96 + Get8Dir(m_roty);
    motion = 4;
    return true;
}

u32 CRenderObject::GetRenderTint() const
{
    return m_bladeStop == BladeStopPresentation::None && !m_packetBladeStopSource && !m_packetBladeStopTarget
        ? m_u28.m_sprArgb
        : (m_u28.m_sprArgb & 0xff000000u) | 0x00404040u;
}

void CRenderObject::ProcessMotion() {
    if (m_bladeStop == BladeStopPresentation::Pose) {
        return;
    }
    if (const CGameActor* actor = dynamic_cast<const CGameActor*>(this)) {
        if (Gr2MonsterModel(actor->m_job)) {
            // Original C3dGrannyGameActor::ProcessMotion0x565670 marks state3
            // finished immediately. Its separate corpse plays death from zero.
            m_isMotionFinished = actor->m_stateId == 3
                || Gr2MonsterMotionFinished(actor->m_gid,actor->m_stateId,actor->m_stateStartTick);
            return;
        }
    }
    CActRes* actRes = ResolveRuntimeActorActRes(this);
    if (CGameActor* actor = dynamic_cast<CGameActor*>(this)) {
        if (actor->m_isPc != 0) {
            if (CActRes* transientActRes = ResolvePcTransientActRes(*actor, m_baseAction)) {
                actRes = transientActRes;
            }
        }
    }
    if (!actRes) {
        return;
    }

    if (m_isForceState || m_isForceState2 || m_isForceState3) {
        const int previousMotion = m_curMotion;
        ProcessForcedMotion();
        if (const CGameActor* actor = dynamic_cast<const CGameActor*>(this)) {
            if (actor->m_isPc != 0) {
                PlayMotionWaveEvents(this, actRes, m_curAction, previousMotion, m_curMotion);
                m_oldBaseAction = m_baseAction;
                m_oldMotion = m_curMotion;
            }
        }
        return;
    }

    const CGameActor* actorForMotionWaveTracking = dynamic_cast<CGameActor*>(this);
    // Ref CNpc::OnProcess calls ProcessSound for every monster, including the
    // death clip. Poring's die wave sits on motion 1 of action 32. The idle
    // billboard scan never runs while that clip is the active pose.
    const bool trackMotionWaveEventsInProcessMotion = actorForMotionWaveTracking
        && (actorForMotionWaveTracking->m_isPc != 0
            || IsTransientActionActive(*actorForMotionWaveTracking, actRes, m_curAction));

    if (trackMotionWaveEventsInProcessMotion && m_oldBaseAction != m_baseAction) {
        m_oldMotion = 0;
    }

    const int resolvedAction = m_baseAction + Get8Dir(m_roty);

    const int availableAction = ResolveAvailableActionIndex(actRes, resolvedAction);
    m_curAction = availableAction >= 0 ? availableAction : resolvedAction;

    if (CGameActor* actor = dynamic_cast<CGameActor*>(this)) {
        const bool isLocalPlayer = actor->m_gid != 0
            && (actor->m_gid == g_session.m_gid || actor->m_gid == g_session.m_aid);
        if (isLocalPlayer && (actor->m_stateId == kAttackStateId
                || actor->m_stateId == kSecondAttackStateId
                || actor->m_stateId == kGameActorPickupStateId)) {
            if (DebugLogEnabled(DebugLogActors)) {
                static const bool verbose = std::getenv("RO_VERBOSE_MOTION_TRACE") != nullptr;
                const auto key = std::make_tuple(actor->m_gid, actor->m_stateStartTick, actor->m_stateId,
                    m_baseAction, Get8Dir(m_roty), resolvedAction, availableAction, m_curAction);
                static thread_local std::decay_t<decltype(key)> previous{};
                static thread_local unsigned repeats = 0;
                if (verbose || previous != key || repeats >= 1024) {
                    DbgLog("[ActorTrace] ProcessMotion gid=%u state=%d base=%d dir=%d resolved=%d available=%d cur=%d previousRepeats=%u\n",
                        actor->m_gid, actor->m_stateId, m_baseAction, Get8Dir(m_roty),
                        resolvedAction, availableAction, m_curAction, repeats);
                    previous = key;
                    repeats = 0;
                } else {
                    ++repeats;
                }
            }
        }
    }

    const int motionCount = actRes->GetMotionCount(m_curAction);
    if (motionCount <= 0) {
        m_curMotion = 0;
        if (trackMotionWaveEventsInProcessMotion) {
            m_oldBaseAction = m_baseAction;
            m_oldMotion = 0;
        }
        return;
    }

    if (m_isMotionFinished || IsMotionFrozen()) {
        m_curMotion = (std::min)(m_curMotion, motionCount - 1);
        if (trackMotionWaveEventsInProcessMotion) {
            m_oldBaseAction = m_baseAction;
            m_oldMotion = m_curMotion;
        }
        return;
    }

    const int previousMotion = trackMotionWaveEventsInProcessMotion
        ? (std::max)(0, (std::min)(m_oldMotion, motionCount - 1))
        : 0;

    const float stateTicks = static_cast<float>(timeGetTime() - m_stateStartTick) * 0.041666668f;
    const float motionSpeed = (std::max)(kDefaultMotionSpeedFactor, m_motionSpeed);

    if (m_motionType == 1) {
        const float motionProgress = stateTicks / motionSpeed;
        m_curMotion = static_cast<int>(motionProgress) % motionCount;

        const float loopProgress = motionProgress / static_cast<float>(motionCount);
        if (loopProgress >= 1.0f) {
            m_curMotion = motionCount - 1;
            if (loopProgress >= m_loopCountOfmotionFinish) {
                m_isMotionFinished = 1;
            }
        }
        if (trackMotionWaveEventsInProcessMotion) {
            PlayMotionWaveEvents(this, actRes, m_curAction, previousMotion, m_curMotion);
            m_oldBaseAction = m_baseAction;
            m_oldMotion = m_curMotion;
        }
        return;
    }

    m_curMotion = static_cast<int>(stateTicks / motionSpeed) % motionCount;
    if (trackMotionWaveEventsInProcessMotion) {
        PlayMotionWaveEvents(this, actRes, m_curAction, previousMotion, m_curMotion);
        m_oldBaseAction = m_baseAction;
        m_oldMotion = m_curMotion;
    }
}

// Forced-state branches of Ref/GameActor.cpp:6168-6395 (ProcessMotion,
// 0x555500). Keep the reference's output-before-advance and byte wrapping.
void CRenderObject::ProcessForcedMotion()
{
    const u32 now = timeGetTime();
    const float stateCnt = static_cast<float>(static_cast<double>(now - m_stateStartTick) * 0.041666668);
    // Actor resets leave the interval unset. Packet-driven poses can start before it is set again.
    const u32 frameInterval = m_forceAnimSpeed ? m_forceAnimSpeed : 10;
    // Compare elapsed time with the original duration, even when the deadline wraps to zero.
    const bool deadlineReached = m_forceStateEndTick
        && now - m_forceStateStartTick >= *m_forceStateEndTick - m_forceStateStartTick;
    if (m_isForceState2) {
        m_forceAct = m_forceAct2[m_forceStartMot];
        m_forceMot = m_forceMot2[m_forceStartMot];
        if (m_isForceAnimFinish) {
            m_baseAction = m_forceAct2[4];
            m_curAction = m_forceAct2[4] + Get8Dir(m_roty);
            m_curMotion = m_forceMot2[4];
            if (!m_forceStateEndTick) {
                m_isForceState2 = 0;
                m_motionType = 1;
            }
        } else {
            m_baseAction = m_forceAct;
            m_curAction = m_forceAct + Get8Dir(m_roty);
            m_curMotion = m_forceMot;
        }
        if (!m_isForceAnimation) {
            return;
        }
        if (deadlineReached) {
            m_isForceState2 = 0;
            m_forceStateEndTick.reset();
            m_motionType = 1;
            m_isMotionFinished = 1;
        }
        if (!m_isForceAnimFinish && !(m_forceStateCnt % frameInterval)) {
            ++m_forceStartMot;
        }
        if (m_forceStartMot <= m_forceMaxMot) {
            goto advance;
        }
        if (m_isForceAnimLoop) {
            m_forceStartMot = 0;
            ++m_forceStateCnt;
            return;
        }
        m_forceStartMot = m_forceMaxMot;
        goto finish;
    }

    if (m_isForceAnimFinish) {
        m_baseAction = m_forceFinishedAct;
        m_curAction = m_forceFinishedAct + Get8Dir(m_roty);
        m_curMotion = m_forceFinishedMot;
        if (!m_forceStateEndTick) {
            m_isForceState = 0;
            m_motionType = 1;
        }
    } else {
        m_baseAction = m_forceAct;
        m_curAction = m_forceAct + Get8Dir(m_roty);
        m_curMotion = m_forceMot;
    }
    if (!m_isForceAnimation) {
        return;
    }
    if (deadlineReached) {
        m_isForceState = 0;
        m_forceStateEndTick.reset();
        m_motionType = 1;
        m_isMotionFinished = 1;
    }
    if (m_isForceState3) {
        if (!m_isForceAnimFinish) {
            if (m_BodyAni == 3) {
                m_forceMot = static_cast<u8>(-1 - static_cast<long long>(static_cast<double>(stateCnt) * -2.0 / m_motionSpeed) - m_forceMaxMot);
            } else {
                m_forceMot = static_cast<u8>(static_cast<long long>((static_cast<double>(stateCnt) + stateCnt) / m_motionSpeed));
            }
        }
        if (m_forceMot <= m_forceMaxMot) {
            goto advance;
        }
        if (m_BodyAni == 2) {
            m_BodyAni = 3;
            m_forceMot = 0;
            ++m_forceStateCnt;
            return;
        }
        m_BodyAni = 0;
    } else {
        if (!m_isForceAnimFinish && !(m_forceStateCnt % frameInterval)) {
            if (m_isForceAnimLoop && !m_forceFinishedAct && m_forceFinishedMot) {
                m_forceFinishedMot = 0;
                --m_forceMot;
            } else {
                ++m_forceMot;
            }
        }
        if (m_forceMot <= m_forceMaxMot) {
            goto advance;
        }
        if (m_isForceAnimLoop) {
            if (m_forceFinishedAct) {
                m_forceMot = m_forceStartMot;
            } else {
                m_forceMot = m_forceStartMot + 1;
                m_forceFinishedMot = 1;
            }
            ++m_forceStateCnt;
            return;
        }
    }
    m_forceMot = m_forceMaxMot;
finish:
    m_isForceAnimFinish = 1;
advance:
    ++m_forceStateCnt;
}

void CRenderObject::SetRenderInfo(RENDER_INFO_RECT* rect, float f1, float f2) {
}

void CRenderObject::SetTlvert(float x, float y) {
}

CAbleToMakeEffect::CAbleToMakeEffect()
    : m_efId(-1)
    , m_Sk_Level(0)
    , m_isLoop(0)
    , m_beginSpellEffect(nullptr)
    , m_magicTargetEffect(nullptr)
{
}

CAbleToMakeEffect::~CAbleToMakeEffect()
{
    DetachEffects();
}

CRagEffect* CAbleToMakeEffect::LaunchEffect(int effectId, vector3d deltaPos, float fRot)
{
    // The selected launcher keeps the ordinary crafting success and failure effects visible.
    const bool craftingFeedback = effectId == 154 || effectId == 155;
    if (effectId < 0 || (!g_session.m_isEffectOn && !craftingFeedback)) {
        return nullptr;
    }

    CGameMode* gameMode = g_modeMgr.GetCurrentGameMode();
    if (!gameMode || !gameMode->m_world) {
        return nullptr;
    }

    const float sinDeg = std::sin(fRot * (3.14159265f / 180.0f));
    const float cosDeg = std::cos(fRot * (3.14159265f / 180.0f));
    const vector3d rotatedDelta = {
        deltaPos.x * cosDeg - deltaPos.z * sinDeg,
        deltaPos.y,
        deltaPos.z * cosDeg + deltaPos.x * sinDeg
    };

    CRagEffect* effect = new CRagEffect();
    if (!effect) {
        return nullptr;
    }
    effect->Init(this, effectId, rotatedDelta);
    gameMode->m_world->m_gameObjectList.push_back(effect);
    m_effectList.push_back(effect);
#if defined(RO_SKILL_REPLAY_TRACE)
    const auto* actor = dynamic_cast<const CGameActor*>(this);
    DbgLog("[REPLAY] LaunchEffect id=%d actor=%u\n", effectId, actor ? actor->m_gid : 0u);
#endif
    return effect;
}

u8 CDummyEffectLauncher::OnProcess()
{
    const double elapsedFrames = static_cast<double>(timeGetTime() - m_stateStartTick) * 0.041666668;
    return elapsedFrames <= static_cast<double>(m_lastCnt);
}

void CDummyEffectLauncher::Initialize(const vector3d& pos, int effectId, int lastTime, int extra)
{
    m_pos = pos;
    m_isVisible = 0;
    m_stateStartTick = timeGetTime();
    const vector3d zero{};
    CRagEffect* effect = LaunchEffect(effectId, zero, 0.0f);
    m_lastCnt = lastTime != 0 ? lastTime : 300;
    if (lastTime == 333 && effect) {
        const vector3d offset{ static_cast<float>(extra), 0.0f, 0.0f };
        effect->SendMsg(effect, 14, reinterpret_cast<msgparam_t>(&offset), 0, 0);
    }
}

void CDummyEffectLauncher::SendMsg(CGameObject* sender, int msg, msgparam_t par1, msgparam_t par2, msgparam_t par3)
{
    if (msg == 14) {
        const auto* pos = reinterpret_cast<const vector3d*>(par1);
        if (pos) {
            Initialize(*pos, static_cast<int>(par2), static_cast<int>(par3), 0);
        }
        return;
    }
    CAbleToMakeEffect::SendMsg(sender, msg, par1, par2, par3);
}

// TEST_BODY_BEGIN actor_effect_detach_family
void CAbleToMakeEffect::RemoveEffectById(int effectId)
{
    for (auto it = m_effectList.begin(); it != m_effectList.end();) {
        CRagEffect* effect = *it;
        if (!effect) {
            it = m_effectList.erase(it);
            continue;
        }

        if (effect->GetEffectType() != effectId) {
            ++it;
            continue;
        }

        // Ref/GameActor.cpp:2492-2520: remove only the first matching id.
        effect->SendMsg(this, 24, 0, 0, 0);
        m_effectList.erase(it);
        return;
    }
}

void CAbleToMakeEffect::DetachEffects()
{
    for (CRagEffect* effect : m_effectList) {
        if (IsLiveWorldEffect(effect)) {
            effect->SendMsg(this, 24, 0, 0, 0);
        }
    }
    m_effectList.clear();
    m_beginSpellEffect = nullptr;
    m_magicTargetEffect = nullptr;
}

bool CAbleToMakeEffect::RemoveAttachedEffect(CRagEffect* effect)
{
    if (!effect) return false;
    const auto found = std::find(m_effectList.begin(), m_effectList.end(), effect);
    if (found == m_effectList.end()) return false;
    m_effectList.erase(found);
    if (m_beginSpellEffect == effect) m_beginSpellEffect = nullptr;
    if (m_magicTargetEffect == effect) m_magicTargetEffect = nullptr;
    effect->SendMsg(this, 24, 0, 0, 0);
    return true;
}

// Ref/GameActor.cpp:2330-2540 (0x559B60). The attachment list does not own
// the objects; message 24 disconnects them until the world's next sweep.
void CAbleToMakeEffect::SendMsg(CGameObject* sender, int msg, msgparam_t par1, msgparam_t par2, msgparam_t)
{
    auto detachListed = [this](CRagEffect* effect) {
        const auto found = std::find(m_effectList.begin(), m_effectList.end(), effect);
        if (found != m_effectList.end()) {
            effect->SendMsg(this, 24, 0, 0, 0);
            m_effectList.erase(found);
        }
    };
    switch (msg) {
    case 23:
        if (sender) {
            const auto found = std::find_if(m_effectList.begin(), m_effectList.end(),
                [sender](CRagEffect* effect) { return effect == sender; });
            if (found != m_effectList.end()) {
                m_effectList.erase(found);
                if (m_beginSpellEffect == sender) {
                    m_beginSpellEffect = nullptr;
                } else if (m_magicTargetEffect == sender) {
                    m_magicTargetEffect = nullptr;
                }
            }
        }
        return;
    case 84:
        if (m_beginSpellEffect) {
            detachListed(m_beginSpellEffect);
            m_beginSpellEffect = nullptr;
        }
        return;
    case 85:
        if (!m_beginSpellEffect) {
            m_beginSpellEffect = LaunchEffect(static_cast<int>(par1), vector3d{}, 0.0f);
        }
        if (m_beginSpellEffect) {
            if (static_cast<int>(par1) > 0) {
                SendMsg(this, 109, par1, 0, 0);
                m_beginSpellEffect = LaunchEffect(static_cast<int>(par1), vector3d{}, 0.0f);
            }
            if (m_beginSpellEffect) {
                m_beginSpellEffect->SendMsg(this, 80, par2, 0, 0);
            }
        }
        return;
    case 86:
        if (!m_magicTargetEffect) {
            m_magicTargetEffect = LaunchEffect(static_cast<int>(par1), vector3d{}, 0.0f);
        }
        if (m_magicTargetEffect) {
            m_magicTargetEffect->SendMsg(this, 80, par2, 0, 0);
        }
        return;
    case 87:
        if (m_magicTargetEffect) {
            detachListed(m_magicTargetEffect);
            m_magicTargetEffect = nullptr;
        }
        return;
    case 109:
        RemoveEffectById(static_cast<int>(par1));
        return;
    case 120:
        if (par1) {
            int* type = reinterpret_cast<int*>(par1);
            for (auto it = m_effectList.begin(); it != m_effectList.end();) {
                CRagEffect* effect = *it;
                if (!effect) {
                    it = m_effectList.erase(it);
                    continue;
                }
                if (effect->GetEffectType() == *type) {
                    *type = -1;
                    return;
                }
                ++it;
            }
        }
        return;
    default:
        return;
    }
}

// TEST_BODY_END actor_effect_detach_family
 CGameActor::CGameActor()
    : m_moveDestX(0)
    , m_moveDestY(0)
    , m_moveSrcX(0)
    , m_moveSrcY(0)
    , m_speed(0)
    , m_isCounter(0)
    , m_isTrickDead(0)
    , m_isPlayHitWave(0)
    , m_isAsuraAttack(0)
    , m_emblemWnd(nullptr)
    , m_WordDisplayWnd(nullptr)
    , m_hitWaveName{}
    , m_colorEndTick(0)
    , m_clevel(0)
    , m_MaxHp(0)
    , m_Hp(0)
    , m_MaxSp(0)
    , m_Sp(0)
    , m_Exp(0)
    , m_Str(0)
    , m_Int(0)
    , m_Dex(0)
    , m_Vit(0)
    , m_Luk(0)
    , m_Agi(0)
    , m_accel{ 0.0f, 0.0f, 0.0f }
    , m_moveStartTime(0)
    , m_isNeverAnimation(0)
    , m_pathStartCell(-1)
    , m_dist(0.0f)
    , m_lastProcessStateTime(timeGetTime())
    , m_lastServerTime(g_session.GetServerTime())
    , m_chatTick(0)
    , m_targetGid(0)
    , m_attackMotion(-1.0f)
    , m_isBladeStop(0)
    , m_gid(0)
    , m_job(0)
    , m_sex(0)
    , m_balloon(nullptr)
    , m_chatTitle(nullptr)
    , m_merchantShopTitle(nullptr)
    , m_skillRechargeGage(nullptr)
    , m_petEmotionStartTick(0)
    , m_chatWidth(0)
    , m_chatHeight(0)
    , m_nameWidth(0)
    , m_xSize(0)
    , m_ySize(0)
    , m_headType(0)
    , m_doesLaunchEffect(0)
    , m_x1(0.0f)
    , m_z1(0.0f)
    , m_x2(0.0f)
    , m_z2(0.0f)
    , m_willBeDead(0)
    , m_is99(0)
    , m_99(0)
    , m_bodyState(0)
    , m_effectState(0)
    , m_healthState(0)
    , m_pkState(0)
    , m_isSitting(0)
    , m_damageDestX(0.0f)
    , m_damageDestZ(0.0f)
    , m_effectLaunchCnt(3600)
    , m_effectLaunchStep(0)
    , m_vanishTime(0)
    , m_hideFadeStartTick(0)
    , m_hideFadeEndTick(0)
    , m_actorType(0)
    , m_bIsMemberAndVisible(0)
    , m_gdid(0)
    , m_emblemVersion(0)
    , m_homunAI(nullptr)
    , m_merAI(nullptr)
    , m_objectType(4)
    , m_homunMsg{}
    , m_homunResMsg{}
    , m_merMsg{}
    , m_merResMsg{}
    , m_birdEffect(nullptr)
    , m_iceEffect(nullptr)
    , m_curseEffect(nullptr)
    , m_sleepEffect(nullptr)
    , m_stunEffect(nullptr)
    , m_silenceEffect(nullptr)
    , m_angelusEffect(nullptr)
    , m_cartEffect(nullptr)
    , m_lastDamageNumberEffect(nullptr)
    , m_moveStartPos{ 0.0f, 0.0f, 0.0f }
    , m_moveEndPos{ 0.0f, 0.0f, 0.0f }
    , m_moveEndTime(0)
    , m_isMoving(0)
{
    m_shadowOn = 1;
    m_shouldAddPickInfo = 1;
    m_stateStartTick = timeGetTime();
    m_u28.m_sprArgb = 0xFFFFFFFFu;
    std::memset(m_hitWaveName, 0, sizeof(m_hitWaveName));
    std::memset(&m_homunMsg, 0, sizeof(m_homunMsg));
    std::memset(&m_homunResMsg, 0, sizeof(m_homunResMsg));
    std::memset(&m_merMsg, 0, sizeof(m_merMsg));
    std::memset(&m_merResMsg, 0, sizeof(m_merResMsg));
}

CGameActor::~CGameActor()
{
    delete m_homunAI;
    m_homunAI = nullptr;
    delete m_merAI;
    m_merAI = nullptr;
    if(m_petAccessoryActRes)m_petAccessoryActRes->Unlock();
    g_Weather.OnActorDeleted(this);
    if(m_chatTitle)g_windowMgr.DeleteWindow(m_chatTitle);
    if (Gr2MonsterModel(m_job)) ReleaseGr2Monster(m_gid);
    DestroySkillRechargeGage();
    DetachEffects();
    const std::vector<CMsgEffect*> ownedMsgEffects(m_msgEffectList.begin(), m_msgEffectList.end());
    m_msgEffectList.clear();
    m_birdEffect = nullptr;
    m_iceEffect = nullptr;
    m_curseEffect = nullptr;
    m_sleepEffect = nullptr;
    m_stunEffect = nullptr;
    m_silenceEffect = nullptr;
    m_angelusEffect = nullptr;
    m_cartEffect = nullptr;
    m_lastDamageNumberEffect = nullptr;
    m_chatProhibitEffect = nullptr;
    m_pkEffect = nullptr;
    m_crusisEffect = nullptr;
    m_cursorEffect = nullptr;
    for (CMsgEffect* effect : ownedMsgEffects) {
        if (!effect) {
            continue;
        }
        if (!IsLiveMsgEffectObject(effect)) {
            continue;
        }
        effect->SendMsg(this, 49, 0, 0, 0);
        effect->SendMsg(this, 53, 0, 0, 0);
    }
}

void CGameActor::ResetCompanionOrders(companion_ai::Kind kind)
{
    const bool homunculus = kind == companion_ai::Kind::Homunculus;
    auto*& controller = homunculus ? m_homunAI : m_merAI;
    delete controller;
    controller = nullptr;
    (homunculus ? m_homunMsg : m_merMsg).Clear();
    (homunculus ? m_homunResMsg : m_merResMsg).Clear();
}

void CGameActor::SetChatBubbleText(const std::string& text, u32 untilTick)
{
    if (text.empty() || untilTick == 0) {
        ClearChatBubbleText();
        return;
    }

    m_chatBubbleText = text;
    m_chatTick = untilTick;
}

void CGameActor::SetGuildInfo(int guildId, int emblemVersion)
{
    if(m_job==722 && guildId==0){m_gdid=0;m_emblemVersion=0;return;}
    if (guildId < 1 || (emblemVersion < 1 && m_job != 722)) {
        return;
    }
    if (!CanDisplayGuildEmblem()) {
        return;
    }
    m_gdid = guildId;
    m_emblemVersion = emblemVersion;
}

bool CGameActor::CanDisplayGuildEmblem() const
{
    return m_isPc != 0 || m_job == 1285 || m_job == 1286 || m_job == 1287 || m_job == 722;
}

void CGameActor::ClearChatBubbleText()
{
    m_chatBubbleText.clear();
    m_chatTick = 0;
}

bool CGameActor::HasActiveChatBubble(u32 now) const
{
    return !m_chatBubbleText.empty()
        && m_chatTick != 0
        && static_cast<s32>(m_chatTick - now) > 0;
}

void CGameActor::MakePartyEffect(int AID)
{
    CGameMode* gameMode = g_modeMgr.GetCurrentGameMode();
    CWorld* world = gameMode ? gameMode->m_world : nullptr;
    if (world == nullptr) {
        return;
    }
    if (!(world->m_isPKZone || world->m_isEventPVPMode)) {
        return;
    }
    if (g_session.GetNumParty() == 0
        || g_session.FindPartyMemberByAid(static_cast<unsigned int>(AID)) == nullptr) {
        return;
    }

    const bool hasPartyEffect = std::any_of(m_effectList.begin(), m_effectList.end(), [](const CRagEffect* effect) {
        return effect != nullptr && effect->GetEffectType() == 160;
    });
    if (!hasPartyEffect) {
        LaunchEffect(160, vector3d{}, 0.0f);
    }
}

void CGameActor::StartHideFade(u32 durationMs)
{
    const u32 now = timeGetTime();
    const u32 clampedDuration = (std::max)(1u, durationMs);
    m_hideFadeStartTick = now;
    m_hideFadeEndTick = now + clampedDuration;
    m_isVisible = 1;
    m_isVisibleBody = 1;
    m_shadowOn = 0;
}

void CGameActor::CancelHideFade()
{
    m_hideFadeStartTick = 0;
    m_hideFadeEndTick = 0;
}

bool CGameActor::IsHideFadeActive(u32 now) const
{
    return m_hideFadeEndTick != 0 && now < m_hideFadeEndTick;
}

u32 CGameActor::GetHideFadeAlpha(u32 now) const
{
    if (!IsHideFadeActive(now) || m_hideFadeEndTick <= m_hideFadeStartTick) {
        return 255u;
    }

    const u32 total = m_hideFadeEndTick - m_hideFadeStartTick;
    const u32 remaining = m_hideFadeEndTick - now;
    return (std::min)(255u, (remaining * 255u) / total);
}

bool CGameActor::ShouldDrawSprite(u32 now) const
{
    const u32 accountId = g_session.m_aid;
    if (accountId != 0 && m_gid == accountId) {
        const auto* mode = g_modeMgr.GetCurrentGameMode();
        if (mode && mode->m_world && mode->m_world->m_player == this) {
            const auto disguise = mode->m_runtimeActors.find(u32{0} - accountId);
            if (disguise != mode->m_runtimeActors.end() && disguise->second && disguise->second->m_isPc) {
                // The selected server supplies a separate player sprite for this disguise.
                return false;
            }
        }
    }

    // The fade is the only window where a concealed body is still drawn.
    if (IsHideFadeActive(now)) {
        return m_isVisible != 0;
    }

    // Ref/dhxj/packet.h: BURROW 0x02 is Hide, HIDING 0x04 is Cloak,
    // SPECIALHIDING 0x40 is the invisible option. Ref/Pc.cpp CPc::Render
    // skips the body while those flags are set. A later move packet must
    // not put the sprite back.
    if ((m_effectState & (0x0002 | 0x0004 | 0x0040)) != 0) {
        return false;
    }
    return m_isVisible != 0 && m_isVisibleBody != 0;
}

bool CGameActor::IsNpcActor() const
{
    return !m_isPc && (m_objectType == 6 || (m_job >= 45 && m_job < 1000));
}

void CGameActor::ReapplyConcealmentVisibility()
{
    if (IsHideFadeActive(timeGetTime())) {
        return;
    }

    const bool burrow = (m_effectState & 0x0002) != 0;
    const bool hiding = (m_effectState & 0x0004) != 0;
    const bool specialHiding = (m_effectState & 0x0040) != 0;
    if (!burrow && !hiding && !specialHiding) {
        return;
    }

    // Ref/GameActor.cpp SetAttrState. Hide clears the body only.
    // Cloak and special hiding clear the actor as well.
    m_isVisibleBody = 0;
    m_shadowOn = 0;
    if (hiding || specialHiding) {
        m_isVisible = 0;
    }
}

u8 CGameActor::ProcessState() {
    ProcessEffectState();

    ExpireCastMotionFreeze(timeGetTime());

    if (m_vanishTime != 0) {
        const auto ticksRemaining = ro::timer::TickDelta(m_vanishTime, timeGetTime());
        if (ticksRemaining < 0) {
            return 0;
        }
        const u32 alpha = static_cast<u32>(ticksRemaining) >> 1;
        m_u28.m_sprColor.u.s.a = static_cast<u8>((std::min)(alpha, 255u));
    }

    ProcessWillBeAttacked();

    if (ro::actor::IsSingleColorExpired(m_isSingleColor != 0,
            m_singleColorStartTick, [] { return timeGetTime(); })) {
        m_colorOfSingleColor = 0xFFFF0000u;
        m_isSingleColor = 0;
    }
    if (m_u28.m_sprArgb != 0xFFFFFFFFu) {
        ro::actor::AdvanceTint(m_u28.m_sprColor.u.s.a,
            m_u28.m_sprColor.u.s.r,
            m_u28.m_sprColor.u.s.g,
            m_u28.m_sprColor.u.s.b,
            m_isSprArgbFixed != 0);
    }

    if (m_hideFadeEndTick != 0 && timeGetTime() >= m_hideFadeEndTick) {
        const bool hiding = (m_effectState & kEffectStateHidingMask) != 0;
        const bool specialHiding = (m_effectState & kEffectStateSpecialHidingMask) != 0;
        const bool burrow = (m_effectState & kEffectStateBurrowMask) != 0;
        CancelHideFade();
        m_isVisibleBody = (!(hiding || specialHiding || burrow)) ? 1 : 0;
        m_isVisible = (!(hiding || specialHiding)) ? 1 : 0;
        m_shadowOn = (!(hiding || specialHiding || burrow)) ? 1 : 0;
    }

    const u32 serverTime = g_session.GetServerTime();
    bool posChanged = false;
    const auto ProcessMovementState = [this, serverTime, &posChanged]() {
        const u32 now = serverTime;
        const u32 wallNow = timeGetTime();
        const vector3d prevPos = m_pos;
        size_t activeSegment = 0;
        const bool hasActiveSegment = FindActivePathSegment(m_path, now, &activeSegment);
        const u32 lastServerTime = m_lastServerTime;
        if (m_path.m_cells.size() >= 2) {
            if (ro::timer::TickDelta(now, m_path.m_cells.back().arrivalTime) >= 0) {
                m_pos = m_moveEndPos;
                m_isMoving = 0;
                m_pathStartCell = -1;
            } else if (hasActiveSegment) {
                m_pathStartCell = static_cast<int>(activeSegment);
                const u32 nextCellTime = m_path.m_cells[activeSegment + 1].arrivalTime;
                int blockDeltaTime = ro::timer::TickDelta(nextCellTime, lastServerTime);
                int deltaTime = ro::timer::TickDelta(now, lastServerTime);
                if (blockDeltaTime < 0) blockDeltaTime = 0;
                if (deltaTime < 0) deltaTime = 0;
                if (blockDeltaTime > 0 && deltaTime > 0) {
                    vector3d nextCellPos{};
                    if (InterpolatePathPosition(*this, nextCellTime, &nextCellPos)) {
                        const float ratio = static_cast<float>(deltaTime) / static_cast<float>(blockDeltaTime);
                        m_pos.x = (nextCellPos.x - prevPos.x) * ratio + prevPos.x;
                        m_pos.z = (nextCellPos.z - prevPos.z) * ratio + prevPos.z;
                        posChanged = true;
                    }
                }
            }
        } else if (ro::timer::TickDelta(m_moveEndTime, m_moveStartTime) <= 0
            || ro::timer::TickDelta(now, m_moveEndTime) >= 0) {
            m_pos = m_moveEndPos;
            m_isMoving = 0;
            m_pathStartCell = -1;
        } else {
            const float duration = static_cast<float>(m_moveEndTime - m_moveStartTime);
            const float ratio = static_cast<float>(ro::timer::TickDelta(now, m_moveStartTime)) / duration;
            const float clamped = (std::max)(0.0f, (std::min)(1.0f, ratio));
            m_pos.x = m_moveStartPos.x + (m_moveEndPos.x - m_moveStartPos.x) * clamped;
            m_pos.y = m_moveStartPos.y + (m_moveEndPos.y - m_moveStartPos.y) * clamped;
            m_pos.z = m_moveStartPos.z + (m_moveEndPos.z - m_moveStartPos.z) * clamped;
        }

        if (prevPos.x != m_pos.x || prevPos.z != m_pos.z) {
            posChanged = true;
            const float rotation = std::atan2(m_pos.x - prevPos.x, -(m_pos.z - prevPos.z)) * (180.0f / 3.14159265f);
            m_roty = NormalizeAngle360(rotation);
        }
        const float dx = m_pos.x - prevPos.x;
        const float dz = m_pos.z - prevPos.z;
        m_dist += std::sqrt(dx * dx + dz * dz);

        if (!m_isNeverAnimation && !IsMotionFrozen()) {
            m_curAction = m_baseAction + Get8Dir(m_roty);
            const auto ProcessMotionWithDist = [this]() {
                const int motionCount = m_actRes ? m_actRes->GetMotionCount(m_curAction) : 0;
                if (motionCount > 0 && m_motionSpeed != 0.0f) {
                    m_curMotion = static_cast<int>(static_cast<double>(m_dist) * 1.48 / m_motionSpeed) % motionCount;
                }
            };
            ProcessMotionWithDist();
        }

        if (m_gid != 0 && m_isPc == 0) {
            MoveStallTraceState& trace = g_moveStallTraceByGid[m_gid];
            // A new server path can reuse a GID after a long idle period.
            // Count stationary time only within the current movement.
            if (trace.movementStart != m_moveStartTime) {
                trace = {};
                trace.movementStart = m_moveStartTime;
            }
            const bool movedThisFrame = prevPos.x != m_pos.x || prevPos.z != m_pos.z;
            if (movedThisFrame) {
                if (trace.wasStalled) {
                    DbgLog("[ActorMove] resume gid=%u pos=(%.2f,%.2f)->(%.2f,%.2f) serverNow=%u move=[%u..%u] pathCells=%zu\n",
                        m_gid,
                        prevPos.x,
                        prevPos.z,
                        m_pos.x,
                        m_pos.z,
                        static_cast<unsigned int>(now),
                        static_cast<unsigned int>(m_moveStartTime),
                        static_cast<unsigned int>(m_moveEndTime),
                        m_path.m_cells.size());
                }
                trace.lastPosX = m_pos.x;
                trace.lastPosZ = m_pos.z;
                trace.lastMoveWallTick = wallNow;
                trace.lastLogWallTick = 0;
                trace.wasStalled = false;
            } else {
                if (trace.lastMoveWallTick == 0) {
                    trace.lastPosX = m_pos.x;
                    trace.lastPosZ = m_pos.z;
                    trace.lastMoveWallTick = wallNow;
                }
                const u32 stalledForMs = wallNow - trace.lastMoveWallTick;
                const bool moveShouldStillAdvance = m_pathStartCell != -1 && m_path.m_cells.size() >= 2;
                if (moveShouldStillAdvance
                    && stalledForMs >= kRemoteMoveStallLogThresholdMs
                    && (trace.lastLogWallTick == 0 || wallNow - trace.lastLogWallTick >= kRemoteMoveStallLogThresholdMs)) {
                    DbgLog("[ActorMove] stall gid=%u pos=(%.2f,%.2f) serverNow=%u stalledFor=%u move=[%u..%u] remaining=%u pathCells=%zu state=%d\n",
                        m_gid,
                        m_pos.x,
                        m_pos.z,
                        static_cast<unsigned int>(now),
                        static_cast<unsigned int>(stalledForMs),
                        static_cast<unsigned int>(m_moveStartTime),
                        static_cast<unsigned int>(m_moveEndTime),
                        static_cast<unsigned int>(m_moveEndTime - now),
                        m_path.m_cells.size(),
                        m_stateId);
                    trace.lastLogWallTick = wallNow;
                    trace.wasStalled = true;
                }
            }
        }
    };

    switch (m_stateId) {
    case 0:
        if (m_motionType == 1 && m_isMotionFinished) {
            SetState(0);
            ProcessMotion();
        } else {
            ProcessMotion();
        }
        // Pet chat depends on session tables/data absent from this client and is outside the skill/effect port scope.
        break;
    case kMoveStateId:
        ProcessMovementState();
        if (m_pathStartCell == -1
            && ro::timer::TickDelta(serverTime,
                m_path.m_cells.empty() ? m_moveEndTime : m_path.m_cells.back().arrivalTime) >= 0) {
            // The old stance/screen-specific GID 3 route depends on legacy UI state not represented by the Qt client.
            SetState(0);
            m_isNeverAnimation = 0;
            m_isMotionFreezed = 0;
            if (m_isAsuraAttack) {
                m_isAsuraAttack = 0;
                m_forceAct = 96;
                m_forceMot = 2;
                m_forceStartMot = 2;
                m_forceMaxMot = 2;
                m_forceFinishedAct = 96;
                m_forceFinishedMot = 2;
                m_isForceAnimLoop = 0;
                m_isForceAnimation = 1;
                m_isForceAnimFinish = 0;
                m_isForceState = 1;
                m_isForceState3 = 0;
                m_isForceState2 = 0;
                m_forceStateCnt = 1;
                SetForceAnimEndTick(3000);
            }
        }
        break;
    case 2:
    case 9:
    case 12:
        ProcessMotion();
        if (m_isMotionFinished || ((m_gid != 0 && (m_gid == g_session.m_gid || m_gid == g_session.m_aid)) && SkillPoseOutlastedVisibleMotion(*this))) SetState(0);
        break;
    case 3:
        m_isForceState = 0;
        m_isForceState2 = 0;
        m_isForceState3 = 0;
        m_isMotionFreezed = 0;
        m_isCounter = 0;
        ProcessMotion();
        if (m_isMotionFinished && m_willBeAttackedList.empty()) {
            UnRegisterPos(); // Original mode message13 removes the cell only.
            // Ref CPc::ProcessState retains player-style deaths. This port uses
            // CPc for monster billboards too, so distinguish the actual style.
            if (!m_isPc && ro::corpse::IsEligible(m_job, m_objectType) && MakeCorpse())
                return 0;
        }
        break;
    case 4: {
        m_isCounter = 0;
        ProcessMotion();
        const float deltaX = m_damageDestX - m_pos.x;
        const float previousX = m_pos.x;
        const float previousZ = m_pos.z;
        const u32 remaining = m_stateStartTick - timeGetTime() + 200;
        int elapsed = static_cast<int>(timeGetTime() - m_lastProcessStateTime);
        if (elapsed < 0) elapsed = 0;
        const float deltaZ = m_damageDestZ - previousZ;
        if (remaining != 0) {
            posChanged = true;
            const float ratio = static_cast<float>(elapsed) / static_cast<float>(remaining);
            m_pos.x = deltaX * ratio + previousX;
            m_pos.z = deltaZ * ratio + previousZ;
        }
        if (m_isMotionFinished) {
            m_pos.x = m_damageDestX;
            m_pos.z = m_damageDestZ;
            posChanged = true;
            SetState(0);
        }
        break;
    }
    case 5:
        m_isCounter = 0;
        ProcessMotion();
        if (m_isMotionFinished || ((m_gid != 0 && (m_gid == g_session.m_gid || m_gid == g_session.m_aid)) && SkillPoseOutlastedVisibleMotion(*this))) SetState(0);
        break;
    case 6:
        // Ref's CPc::ProcessState advances the sit animation in state 6.
        // Keep the class-specific behavior in the consolidated actor update.
        if (m_isPc) ProcessMotion();
        break;
    case 7:
        m_isCounter = 0;
        ProcessMotion();
        if (m_isMotionFinished || ((m_gid != 0 && (m_gid == g_session.m_gid || m_gid == g_session.m_aid)) && SkillPoseOutlastedVisibleMotion(*this))) SetState(0);
        break;
    case 8:
        m_isCounter = 0;
        ProcessMotion();
        if (m_targetGid != 0) {
            const u32 nCx = timeGetTime() - m_stateStartTick;
            const int slice = static_cast<int>(static_cast<double>(nCx) * 0.041666668);
            if (slice % 34 == 0) {
                if (CGameActor* target = ResolveActorByGidForCastRetarget(m_targetGid)) {
                    const long double rotation = std::atan2(
                        static_cast<long double>(target->m_pos.x) - m_pos.x,
                        -(static_cast<long double>(target->m_pos.z) - m_pos.z)) / 3.141592L * 180.0L;
                    m_roty = static_cast<float>(rotation);
                    if (rotation >= 360.0L) {
                        m_roty = static_cast<float>(rotation - 360.0L);
                    }
                    if (m_roty < 0.0f) {
                        m_roty += 360.0f;
                    }
                }
            }
        }
        break;
    case 10:
        m_isCounter = 0;
        break;
    case 11:
        ProcessMotion();
        if (m_isMotionFinished) SetState(11);
        break;
    case 13:
        if (!m_isCounter) {
            m_isCounter = 1;
            if (m_isPc) {
                const bool secondAttack = g_session.IsSecondAttack(m_job, m_sex, GetWeapon());
                SetAction(secondAttack ? 88 : 80, 4, 1);
            } else {
                SetAction(16, 4, 1);
            }
            m_isMotionFreezed = 1;
        }
        if (HasSkillRechargeEnded(timeGetTime())) {
            m_isCounter = 0;
            m_isMotionFreezed = 0;
            SetState(0);
            SendMsg(this, 83, 0, 0, 0);
        }
        ProcessMotion();
        break;
    case 16: case 17: case 18: case 19: case 20: case 21: case 22:
    case 23: case 24: case 25: case 26: case 27: case 28:
    case 30: case 31: case 32: case 33: case 34: case 35: case 36:
    case 37: case 38: case 39: case 40: case 41: case 42:
        m_isCounter = 0;
        ProcessMotion();
        break;
    default:
        break;
    }

    if (m_stateId != kMoveStateId && m_gid != 0 && m_isPc == 0) {
        g_moveStallTraceByGid.erase(m_gid);
    }
    // Ref runtime-wave: 0x5D9E95 0x5E0FD6 0x5E48A1. Player OnProcess consumes this queued hit name.
    ProcessQueuedHitWave(*this);

    m_lastProcessStateTime = timeGetTime();
    m_lastServerTime = serverTime;
    if (posChanged) {
        if (CGameMode* mode = g_modeMgr.GetCurrentGameMode()) {
            if (mode->m_world && mode->m_world->m_attr) {
                m_pos.y = mode->m_world->m_attr->GetHeight(m_pos.x, m_pos.z);
            }
        }
    }

    // Ref CNpc::OnProcess: owned homunculus / mercenary AI tick.
    companion_ai::TickOwnedCompanionActor(*this, m_lastProcessStateTime);

    return 1;
}

namespace {
u32 g_effectLogicStep = 0;
}

void BeginEffectStateLogicStep()
{
    // Ref/GameMode.cpp OnUpdate only advances effect state while
    // g_isSkipFrame is set. Render-only actor updates must not count.
    if (g_isSkipFrame > 0) {
        ++g_effectLogicStep;
    }
}

void CGameActor::ProcessEffectState() {
    // Light is rebuilt by effects on the animation clock. A world-only
    // update, or the extra local-player pose refresh after it, must keep it.
    const int ticks = ro::animation::actorTicks;
    if (m_BeZero == 1 && (ticks > 0
        || (ticks < 0 && g_isSkipFrame > 0 && m_effectLaunchStep != g_effectLogicStep))) {
        m_BodyLight = 0;
        m_BeZero = 0;
    }

    // Ref/GameActor.cpp:7978 relaunches Sight (effect 22, 270) and Ruwach
    // (effect 33, 200) from this counter. Those intervals are the effect
    // durations, so the counter has to advance once per logic step, on the
    // same g_isSkipFrame gate as CRagEffect::OnProcess. ProcessState also
    // runs on render-only frames and more than once per step for the local
    // player; counting those starts a new orbit before the previous one ends.
    if (g_isSkipFrame <= 0 || m_effectLaunchStep == g_effectLogicStep) {
        return;
    }
    m_effectLaunchStep = g_effectLogicStep;

    if (m_magicPowerUntil && ro::timer::TickDelta(timeGetTime(), *m_magicPowerUntil) >= 0) {
        m_magicPowerUntil.reset();
        RefreshShowEfstVisuals();
    }
    if (m_localAssumptioUntil != 0 && timeGetTime() >= m_localAssumptioUntil) {
        m_localAssumptioUntil = 0;
        RefreshShowEfstVisuals();
    }

    if (m_effectState == 0) {
        m_effectLaunchCnt = 36000;
    } else {
        if ((m_effectState & kEffectStateSightMask) != 0
            && m_effectLaunchCnt >= kSightRelaunchTicks) {
            m_effectLaunchCnt = 0;
            if (CRagEffect* effect = LaunchEffect(22, vector3d{}, 0.0f)) {
                effect->SendMsg(effect, 44, (timeGetTime() >> 4) % 10 + 1, 0, 0);
            }
        }

        if ((m_effectState & kEffectStateRuwachMask) != 0
            && m_effectLaunchCnt >= kRuwachRelaunchTicks) {
            m_effectLaunchCnt = 0;
            if (CRagEffect* effect = LaunchEffect(33, vector3d{}, 0.0f)) {
                effect->SendMsg(effect, 44, (timeGetTime() >> 4) % 10 + 1, 0, 0);
            }
        }

        ++m_effectLaunchCnt;
    }
}

CMsgEffect* CGameActor::SpawnMsgSprite(int processType, const char* spritePath, const char* actPath, int action, float zoom)
{
    CMsgEffect* effect = new CMsgEffect();
    if (!effect) {
        return nullptr;
    }

    effect->m_msgEffectType = processType;
    effect->m_masterGid = m_gid;
    effect->m_customSpritePath = std::string("data\\sprite\\") + (spritePath ? spritePath : "");
    effect->m_customActPath = std::string("data\\sprite\\") + (actPath ? actPath : "");
    if (spritePath && *spritePath && actPath && *actPath)
        StageSpritePair(effect->m_customActPath, effect->m_customSpritePath);
    effect->m_spriteActionIndex = action;
    effect->m_spriteMotionIndex = 0;
    effect->m_isVisible = 1;
    effect->m_alpha = 255;
    effect->m_zoom = zoom;
    effect->m_orgZoom = zoom;
    effect->m_colorArgb = 0xFFFFFFFFu;
    effect->m_stateStartTick = timeGetTime();
    effect->m_pos = m_pos;
    effect->m_orgPos = m_pos;
    g_world.m_gameObjectList.push_back(effect);
    m_msgEffectList.push_back(effect);
    effect->SendMsg(this, 50, 0, 0, 0);
    return effect;
}

void ReleaseMsgSprite(CMsgEffect*& slot)
{
    if (!slot) {
        return;
    }
    slot->SendMsg(nullptr, 53, 0, 0, 0);
    slot = nullptr;
}

bool CGameActor::ProcessStatusMsgEffectMessage(int msg)
{
    switch (msg) {
    case 58:
        if (!m_iceEffect) {
            m_iceEffect = SpawnMsgSprite(5,
                "\xC0\xCC\xC6\xD1\xC6\xAE\\\xBE\xF3\xC0\xBD\xB6\xAF.spr",
                "\xC0\xCC\xC6\xD1\xC6\xAE\\\xBE\xF3\xC0\xBD\xB6\xAF.act",
                0,
                1.0f);
        }
        return true;
    case 59:
    case 107:
        ReleaseMsgSprite(m_iceEffect);
        return true;
    case 62:
        SpawnMsgSprite(6,
            "\xC0\xCC\xC6\xD1\xC6\xAE\\\xBE\xF3\xC0\xBD\xB6\xAF.spr",
            "\xC0\xCC\xC6\xD1\xC6\xAE\\\xBE\xF3\xC0\xBD\xB6\xAF.act",
            1,
            1.0f);
        return true;
    case 63:
        SpawnMsgSprite(6,
            "\xC0\xCC\xC6\xD1\xC6\xAE\\smoke.spr",
            "\xC0\xCC\xC6\xD1\xC6\xAE\\smoke.act",
            0,
            1.0f);
        return true;
    case 67:
        if (!m_curseEffect) {
            m_curseEffect = SpawnMsgSprite(7,
                "\xC0\xCC\xC6\xD1\xC6\xAE\\Status-curse.spr",
                "\xC0\xCC\xC6\xD1\xC6\xAE\\Status-curse.act",
                0,
                1.0f);
        }
        return true;
    case 68:
        ReleaseMsgSprite(m_curseEffect);
        return true;
    case 69:
        if (!m_sleepEffect) {
            m_sleepEffect = SpawnMsgSprite(8,
                "\xC0\xCC\xC6\xD1\xC6\xAE\\Status-sleep.spr",
                "\xC0\xCC\xC6\xD1\xC6\xAE\\Status-sleep.act",
                0,
                1.0f);
            SetState(10);
        }
        return true;
    case 70:
        if (m_sleepEffect) {
            ReleaseMsgSprite(m_sleepEffect);
            SetState(m_oldstateId);
        }
        return true;
    case 71:
        if (!m_stunEffect) {
            m_stunEffect = SpawnMsgSprite(9,
                "\xC0\xCC\xC6\xD1\xC6\xAE\\Status-stun.spr",
                "\xC0\xCC\xC6\xD1\xC6\xAE\\Status-stun.act",
                0,
                1.0f);
        }
        return true;
    case 72:
        ReleaseMsgSprite(m_stunEffect);
        return true;
    case 73:
        if (!m_silenceEffect) {
            m_silenceEffect = SpawnMsgSprite(10,
                "\xC0\xCC\xC6\xD1\xC6\xAE\\emotion.spr",
                "\xC0\xCC\xC6\xD1\xC6\xAE\\emotion.act",
                10,
                1.0f);
        }
        return true;
    case 74:
        ReleaseMsgSprite(m_silenceEffect);
        return true;
    case 75:
        if (!m_angelusEffect) {
            m_angelusEffect = SpawnMsgSprite(11,
                "\xC0\xCC\xC6\xD1\xC6\xAE\\msg.spr",
                "\xC0\xCC\xC6\xD1\xC6\xAE\\msg.act",
                1,
                1.0f);
        }
        return true;
    case 76:
        ReleaseMsgSprite(m_angelusEffect);
        return true;
    default:
        return false;
    }
}

void CGameActor::BeginLocalAssumptioAura(int skillLevel)
{
    const int level = skillLevel < 1 ? 1 : (skillLevel > 10 ? 10 : skillLevel);
    constexpr u32 kAssumptioMsPerLevel = 20000;
    const u32 until = timeGetTime() + kAssumptioMsPerLevel * static_cast<u32>(level);
    if (m_localAssumptioUntil == 0 || until > m_localAssumptioUntil) {
        m_localAssumptioUntil = until;
    }
    // Claim effect 375 before the skill packet's own cast effects. A following
    // status 110 removes unclaimed copies and must leave this one in place.
    RefreshShowEfstVisuals();
}

void CGameActor::BeginMagicPowerVisual()
{
    // A cast can precede status 113, or be the only notification for a
    // remote player. Bound that fallback to HW_MAGICPOWER's 30 s duration.
    m_magicPowerUntil = timeGetTime() + 30000u;
    RefreshShowEfstVisuals();
}

void CGameActor::SetShowEfst(u32 opt3)
{
    // Remote actors may only send OPT3. Once the server has confirmed
    // Assumptio, a falling edge ends the cast fallback as well.
    if ((m_showEfst & 0x800u) && !(opt3 & 0x800u)) {
        m_localAssumptioUntil = 0;
    }
    if ((m_showEfst & 0x100u) && !(opt3 & 0x100u)) m_magicPowerUntil.reset();
    m_showEfst = opt3;
    if ((m_effectState & (kEffectStateHidingMask | kEffectStateBurrowMask)) != 0) {
        // The original hidden snapshot removes one instance of each effect.
        // A managed instance is removed by reconciliation below.
        for (const int id : {203, 254, 418, 586}) {
            if (id == 586 && !m_isPc) continue;
            const auto owned = m_showEfstVisuals.find(id);
            if (owned == m_showEfstVisuals.end()
                || std::find(m_effectList.begin(), m_effectList.end(), owned->second.effect) == m_effectList.end()) {
                RemoveEffectById(id);
            }
        }
    }
    RefreshShowEfstVisuals();
}

void CGameActor::RefreshShowEfstVisuals(bool status655Ending)
{
    const bool hidden = (m_effectState & (kEffectStateHidingMask | kEffectStateBurrowMask)) != 0;
    if (!hidden) m_visibleShowEfst = m_showEfst;
    if ((m_showEfst & 0x20u) == 0) {
        m_bladeStop = BladeStopPresentation::None;
    } else if (!hidden) {
        const bool usesPose = m_isPc && (m_job == 15 || m_job == 4016 || m_job == 4038);
        m_bladeStop = usesPose ? BladeStopPresentation::Pose : BladeStopPresentation::Frozen;
    }

    struct RequestedEffect {
        int id;
        int marker;
        int option;
    };
    std::vector<RequestedEffect> desired;
    const bool nonPc = m_isPc == 0;
    const auto findDesired = [&desired](int id) {
        return std::find_if(desired.begin(), desired.end(), [id](const auto& entry) { return entry.id == id; });
    };
    const auto hasAttached = [this](int id) {
        return std::any_of(m_effectList.begin(), m_effectList.end(), [id](const auto* effect) {
            return effect && effect->GetEffectType() == id;
        });
    };
    const auto request = [&](int id, int marker = 0, int option = 0) {
        if (hidden && (id == 203 || id == 254 || id == 418 || (!nonPc && id == 586))) {
            return;
        }
        if (findDesired(id) == desired.end()) desired.push_back({id, marker, option});
    };

    u32 opt3 = m_visibleShowEfst;
    if (m_localAssumptioUntil != 0 && timeGetTime() < m_localAssumptioUntil) {
        opt3 |= 0x800u;
    }
    if (nonPc) {
        if (opt3 & 0x2u) request(420);
        if (opt3 & 0x4u) request(427);
        if (opt3 & 0x10u) request(254);
        if (opt3 & 0x800u) request(375);
        if (opt3 & 0x10000u) request(655);
        if (opt3 & 0x8000u) request(667);
    } else {
        if (opt3 & 0x1u) request(166, 0xffff, 130);
        else if (opt3 & 0x2u) request(166, 0xffff, 128);
        else if (opt3 & 0x4u) request(166, 0xffff, 169);
        else if (opt3 & 0x4000u) request(617);

        if (opt3 & 0x8u) request(203);
        if (opt3 & 0x10u) request(254);
        if (opt3 & 0x1000u) {
            request(418);
            // Ref starts the pair only when 418 was absent. Keep an existing
            // snapshot-owned companion until release, and let icons claim it independently.
            if (m_showEfstVisuals.count(544) || (!hidden && !hasAttached(418))) request(544);
        }
        if (opt3 & 0x2000u) request(419);
        if (opt3 & 0x8000u) request(424);
        if (opt3 & 0x20000u) request(586);
        if (opt3 & 0x10000u) request(655);
        if (opt3 & 0x40u) request(474);
        if ((opt3 & 0x100u) || m_magicPowerUntil) request(382);
        if (opt3 & 0x80u) request(368);
        if (opt3 & 0x200u) request(394);
        if (opt3 & 0x400u) request(396);
        if (opt3 & 0x800u) request(375);
    }

    // A snapshot chooses the shared representation first. Where no snapshot
    // claims the effect, the most recently refreshed icon chooses its variant.
    for (auto it = m_showEfstIconClaims.rbegin(); it != m_showEfstIconClaims.rend(); ++it) {
        switch (*it) {
        case 2: case 161: request(166, 0xffff, 130); break;
        case 25: case 188: request(166, 0xffff, 128); break;
        case 31: request(166, 0xffff, 169); break;
        case 86: request(203); request(166, 0xfffe, 128); break;
        case 87: case 235: request(254); break;
        case 97: request(655); break;
        case 103: request(474); break;
        case 107: request(368); break;
        case 113: request(382); break;
        case 121: case 122: request(396); break;
        case 123: request(394); break;
        case 153: request(419); break;
        case 165: case 166: case 167: case 232: request(418); request(544); break;
        case 207: request(617, 0xffff, 130); break;
        case 263: request(586); break;
        }
    }

    for (auto it = m_showEfstVisuals.begin(); it != m_showEfstVisuals.end();) {
        const int id = it->first;
        const auto& instance = it->second;
        const auto wanted = findDesired(id);
        const bool listed = std::find(m_effectList.begin(), m_effectList.end(), instance.effect) != m_effectList.end();
        if (listed && wanted != desired.end()
            && wanted->marker == instance.marker && wanted->option == instance.option) {
            ++it;
            continue;
        }
        const bool removed = listed && RemoveAttachedEffect(instance.effect);
        it = m_showEfstVisuals.erase(it);
        if (removed && wanted == desired.end()) {
            if (id == 420 && nonPc) LaunchEffect(540);
            if (id == 655 && (nonPc || status655Ending)) LaunchEffect(656);
        }
    }

    for (const auto& wanted : desired) {
        // Leave instances attached by unrelated producers under their own ownership.
        if (hasAttached(wanted.id)) continue;
        if (auto* effect = LaunchEffect(wanted.id)) {
            if (wanted.marker) effect->SendMsg(effect, 44, wanted.marker, wanted.option, 0);
            m_showEfstVisuals.emplace(wanted.id, ShowEfstInstance{effect, wanted.marker, wanted.option});
        }
    }
}

void CGameActor::SendMsg(CGameObject* src, int msg, msgparam_t par1, msgparam_t par2, msgparam_t par3)
{
    if (msg == 23 && src) {
        const auto found = std::find_if(m_showEfstVisuals.begin(), m_showEfstVisuals.end(),
            [src](const auto& entry) { return entry.second.effect == src; });
        if (found != m_showEfstVisuals.end()) m_showEfstVisuals.erase(found);
    }
#if defined(RO_SKILL_REPLAY_TRACE)
    if (msg == 88) {
        DbgLog("[REPLAY] SendMsg88 actor=%u value=%lld color=%lld kind=%lld\n",
            m_gid, static_cast<long long>(par1), static_cast<long long>(par2), static_cast<long long>(par3));
    }
    if (msg == 83 || msg == 84 || msg == 87) {
        DbgLog("[REPLAY] ActorMsg actor=%u msg=%d\n", m_gid, msg);
    }
#endif
    if (ProcessStatusMsgEffectMessage(msg)) {
        return;
    }
    switch (msg) {
    case 32:
        if(par1){if(!m_chatTitle){m_chatTitle=new UIChatRoomTitle(this);g_windowMgr.AddWindowFront(m_chatTitle);}
            m_chatTitle->SetInfo(*reinterpret_cast<const ro::chat::RoomInfo*>(par1));}
        return;
    case 33:
        if(m_chatTitle)g_windowMgr.DeleteWindow(m_chatTitle);return;

    case 11:
        Am_Action(reinterpret_cast<const int*>(par1));
        return;
    case 12:
        if (m_stateId != kDeathStateId) {
            SetState(kDeathStateId);
        }
        return;
    case 19:
        StartMoveToCell(static_cast<int>(par1), static_cast<int>(par2), static_cast<int>(par3));
        return;
    case 20:
        LaunchEffect(7, vector3d{}, 0.0f);
        return;
    case 21: {
        const int emotion = static_cast<int>(par1);
        const bool chatProhibit = emotion == 34;
        if (chatProhibit && m_chatProhibitEffect) {
            return;
        }

        int action = EmotionAction(emotion);
        if (action < 0) action = 0; // PE MakeEmotion default: unknown receive values use action zero.

        CMsgEffect* effect = new CMsgEffect();
        if (!effect) {
            return;
        }
        effect->m_msgEffectType = 1;
        effect->m_masterGid = m_gid;
        effect->m_customSpritePath = "data\\sprite\\\xC0\xCC\xC6\xD1\xC6\xAE\\emotion.spr";
        effect->m_customActPath = "data\\sprite\\\xC0\xCC\xC6\xD1\xC6\xAE\\emotion.act";
        effect->m_spriteActionIndex = chatProhibit ? 10 : action;
        effect->m_spriteMotionIndex = chatProhibit ? 15 : 0;
        effect->m_lastProcessedSpriteMotionIndex = -1;
        effect->m_isVisible = 1;
        effect->m_alpha = 255;
        effect->m_colorArgb = chatProhibit ? 0xFFFA5050u : 0xFFFFFFFFu;
        effect->m_stateStartTick = timeGetTime();
        effect->m_pos = EmotionWorldPosition(*this);
        effect->m_orgPos = effect->m_pos;
        g_world.m_gameObjectList.push_back(effect);
        m_msgEffectList.push_back(effect);
        effect->SendMsg(this, 50, 0, 0, 0);
        if (chatProhibit) {
            m_chatProhibitEffect = effect;
        }
        return;
    }
    case 56:
        if (!m_pkEffect) {
            m_pkEffect = SpawnMsgSprite(4,
                "\xC0\xCC\xC6\xD1\xC6\xAE\\emotion.spr",
                "\xC0\xCC\xC6\xD1\xC6\xAE\\emotion.act",
                8,
                1.0f);
            if (m_pkEffect) {
                m_pkEffect->m_colorArgb = 0x7FFF0000u;
            }
        }
        return;
    case 57:
        ReleaseMsgSprite(m_pkEffect);
        return;
    case 78:
        if (!m_crusisEffect) {
            m_crusisEffect = SpawnMsgSprite(12,
                "\xC0\xCC\xC6\xD1\xC6\xAE\\msg.spr",
                "\xC0\xCC\xC6\xD1\xC6\xAE\\msg.act",
                2,
                1.0f);
        }
        return;
    case 79:
        ReleaseMsgSprite(m_crusisEffect);
        return;
    case 110: {
        const int skillStatus = static_cast<int>(par1);
        const bool enabled = par2 != 0;
        const auto updateVisualClaim = [this, enabled, skillStatus] {
            auto& claims = m_showEfstIconClaims;
            claims.erase(std::remove(claims.begin(), claims.end(), skillStatus), claims.end());
            if (enabled) claims.push_back(skillStatus);
            RefreshShowEfstVisuals(!enabled && skillStatus == 97);
        };
        auto hasEffect = [this](int effectId) {
            return std::any_of(m_effectList.begin(), m_effectList.end(), [effectId](const CRagEffect* effect) {
                return effect && effect->GetEffectType() == effectId;
            });
        };
        auto removeOne = [this](int effectId) {
            SendMsg(this, 109, effectId, 0, 0);
        };
        auto removeAll = [&hasEffect, &removeOne](int effectId) {
            while (hasEffect(effectId)) {
                removeOne(effectId);
            }
        };
        auto launch = [this](int effectId) {
            return LaunchEffect(effectId, vector3d{}, 0.0f);
        };
        auto removeUnclaimed = [this](int id) {
            const auto claim = m_showEfstVisuals.find(id);
            const auto* owned = claim == m_showEfstVisuals.end() ? nullptr : claim->second.effect;
            for (auto it = m_effectList.begin(); it != m_effectList.end();) {
                CRagEffect* effect = *it++;
                if (effect && effect != owned && effect->GetEffectType() == id) {
                    RemoveAttachedEffect(effect);
                }
            }
        };
        auto replace = [&removeAll, &launch, enabled](int effectId) {
            removeAll(effectId);
            if (enabled) {
                launch(effectId);
            }
        };

        if (skillStatus <= 149) {
            switch (skillStatus) {
            case 2:
            case 25:
            case 31:
            case 86:
            case 87:
            case 97:
            case 107:
            case 122:
            case 123:
                updateVisualClaim();
                return;
            case 113:
                m_magicPowerUntil.reset();
                updateVisualClaim();
                return;
            case 29:
                if (!enabled) {
                    m_isTrickDead = 0;
                    m_stateId = 0;
                    m_isLieOnGround = 0;
                    m_shouldAddPickInfo = 1;
                    SetState(0);
                    m_isMotionFreezed = 0;
                } else {
                    m_isTrickDead = 1;
                    SetAction(64, 4, 1);
                    m_isMotionFreezed = 1;
                }
                return;
            case 34:
                // The source only toggles legacy delayed skill-sound globals here.
                return;
            case 68:
            case 149:
                if (m_gid == g_session.m_gid) {
                    if (CGameMode* mode = g_modeMgr.GetCurrentGameMode()) {
                        if (mode->m_world) mode->m_world->SetNightMode(enabled);
                    }
                }
                if (!enabled) {
                    removeUnclaimed(424);
                    RefreshShowEfstVisuals();
                }
                return;
            case 95:
                removeAll(453);
                return;
            case 103:
                removeAll(367);
                if (enabled) launch(367);
                updateVisualClaim();
                return;
            case 105:
                removeOne(369);
                if (enabled) launch(369);
                return;
            case 110:
                // A dispel or replacement ends the predicted duration early.
                // Reconcile separately with any still-active OPT3 effect.
                if (!enabled) m_localAssumptioUntil = 0;
                removeUnclaimed(375);
                RefreshShowEfstVisuals();
                return;
            case 121:
                removeOne(395);
                updateVisualClaim();
                return;
            case 133:
                if (hasEffect(442)) launch(443);
                removeOne(442);
                return;
            case 134:
                launch(426);
                if (hasEffect(442)) removeOne(442);
                return;
            default:
                return;
            }
        }

        switch (skillStatus) {
        case 152:
            if (m_gid == g_session.m_gid) {
                const PLAYER_SKILL_INFO* skill = g_session.GetSkillItemBySkillId(441);
                const int level = skill ? skill->level : 0;
                if (level >= 1 && level <= 10 && !hasEffect(level + 474)) {
                    launch(level + 474);
                    launch(487);
                }
            }
            return;
        case 153:
        case 161:
        case 188:
        case 235:
        case 207:
        case 263:
            updateVisualClaim();
            return;
        case 159:
            if (enabled) launch(546);
            return;
        case 160:
            if (m_gid == g_session.m_gid) {
                if (CGameMode* mode = g_modeMgr.GetCurrentGameMode()) {
                    if (mode->m_world) mode->m_world->SetNightMode(enabled);
                }
            }
            return;
        case 165:
        case 166:
        case 167:
        case 232:
            updateVisualClaim();
            return;
        case 198: replace(601); return;
        case 200:
        case 201: replace(604); return;
        case 264:
            // Legacy delayed skill-sound globals have no runtime owner here.
            return;
        case 266:
            return;
        case 277:
        case 278:
        case 279:
        case 280:
        case 281:
            // Legacy sends a floating stat text through UI message 7; keep only the visual gameplay effect.
            launch(456);
            return;
        default:
            return;
        }
    }
    case 3: {
        const int* actorArgs = reinterpret_cast<const int*>(par1);
        if (CGameMode* gameMode = g_modeMgr.GetCurrentGameMode()) {
            gameMode->GetClientCoor(actorArgs[3], actorArgs[4], m_pos.x, m_pos.z);
            if (gameMode->m_world && gameMode->m_world->m_attr) {
                m_pos.y = gameMode->m_world->m_attr->GetHeight(m_pos.x, m_pos.z);
            }
        }
        m_roty = static_cast<float>(45 * (actorArgs[5] + 4));
        m_xSize = actorArgs[7];
        m_ySize = actorArgs[8];
        m_moveDestX = actorArgs[3];
        m_moveDestY = actorArgs[4];
        m_headType = actorArgs[9];
        if (actorArgs[20] == 7) {
            m_headType = 100;
        }
        SetAttrState(actorArgs[13], actorArgs[15], actorArgs[14], false);
        SetState(0);
        SetGuildInfo(actorArgs[23], actorArgs[24]);
        return;
    }
    case 4: {
        int* actorArgs = reinterpret_cast<int*>(par1);
        constexpr int chickenMask = 0x0020;
        constexpr int star2Mask = 0x8000;
        constexpr int specialHidingMask = 0x0040;
        const int originalJob = actorArgs[1];
        const int effectState = actorArgs[15];
        int resolvedJob = originalJob;
        if ((effectState & chickenMask) != 0) {
            switch (originalJob) {
            case 7: resolvedJob = 13; break;
            case 14: resolvedJob = 21; break;
            case 4008: resolvedJob = 4014; break;
            case 4030: resolvedJob = 4036; break;
            case 4015: resolvedJob = 4022; break;
            case 4037: resolvedJob = 4044; break;
            default: break;
            }
        }
        if (originalJob == 4047 && (effectState & star2Mask) != 0) {
            resolvedJob = 4048;
        }
        actorArgs[1] = resolvedJob;
        m_gid = static_cast<u32>(actorArgs[0]);
        m_job = resolvedJob;
        m_sex = actorArgs[2];
        // Ref CNpc::SendMsg applies CSession::IsVisibleNPC after the base spawn update.
        // These job IDs are WARPNPC, EFFECTLAUNCHER, and HIDDEN_NPC in the source job table.
        m_isVisible = (resolvedJob != 0x2D && resolvedJob != 0x68 && resolvedJob != 0x6F);
        if (CPc* pcActor = dynamic_cast<CPc*>(this)) {
            pcActor->InvalidateBillboard();
        }
        if (CGameMode* gameMode = g_modeMgr.GetCurrentGameMode()) {
            gameMode->GetClientCoor(actorArgs[3], actorArgs[4], m_pos.x, m_pos.z);
            if (gameMode->m_world && gameMode->m_world->m_attr) {
                m_pos.y = gameMode->m_world->m_attr->GetHeight(m_pos.x, m_pos.z);
            }
        }
        m_roty = static_cast<float>(45 * (actorArgs[5] + 4));
        m_xSize = actorArgs[7];
        m_ySize = actorArgs[8];
        m_moveDestX = actorArgs[3];
        m_moveDestY = actorArgs[4];
        m_speed = static_cast<u32>(actorArgs[6]);
        m_headType = actorArgs[9];
        if (actorArgs[20] == 7) {
            m_headType = 100;
        }
        SetAttrState(actorArgs[13], effectState, actorArgs[14], false);
        SetState(0);
        m_pkState = actorArgs[16];
        if (resolvedJob == 722) {
            const int guildId = (actorArgs[18] << 16) | (actorArgs[19] & 0xffff);
            SetGuildInfo(guildId, actorArgs[17]);
        }
        if (CPc* pcActor = dynamic_cast<CPc*>(this)) {
            pcActor->m_honor = actorArgs[25];
            pcActor->m_virtue = actorArgs[26];
            pcActor->InvalidateBillboard();
        } else if (CGrannyPc* grannyPc = dynamic_cast<CGrannyPc*>(this)) {
            grannyPc->m_honor = actorArgs[25];
            grannyPc->m_virtue = actorArgs[26];
        }
        if (static_cast<int>(par2) == 1) {
            m_u28.m_sprArgb = 1157627903u;
        } else if (static_cast<int>(par2) == 2 && (effectState & specialHidingMask) == 0) {
            LaunchEffect(344, vector3d{}, 0.0f);
        }
        return;
    }
    case 5:
    case 123: {
        int* moveArgs = reinterpret_cast<int*>(par1);
        constexpr int chickenMask = 0x0020;
        constexpr int star2Mask = 0x8000;
        m_speed = static_cast<u32>(moveArgs[10]);
        m_moveStartTime = static_cast<u32>(moveArgs[3]);

        const int originalJob = moveArgs[1];
        const int effectState = moveArgs[16];
        int resolvedJob = originalJob;
        if ((effectState & chickenMask) != 0) {
            switch (originalJob) {
            case 7: resolvedJob = 13; break;
            case 14: resolvedJob = 21; break;
            case 4008: resolvedJob = 4014; break;
            case 4030: resolvedJob = 4036; break;
            case 4015: resolvedJob = 4022; break;
            case 4037: resolvedJob = 4044; break;
            default: break;
            }
        }
        if (originalJob == 4047 && (effectState & star2Mask) != 0) {
            resolvedJob = 4048;
        }
        moveArgs[1] = resolvedJob;
        m_headType = moveArgs[11];
        if (moveArgs[21] == 7) {
            m_headType = 100;
        }
        m_job = resolvedJob;
        m_sex = moveArgs[2];
        if (CPc* pcActor = dynamic_cast<CPc*>(this)) {
            pcActor->InvalidateBillboard();
        }
        SetAttrState(moveArgs[14], effectState, moveArgs[15], false);
        m_pkState = moveArgs[17];
        SetGuildInfo(moveArgs[24], moveArgs[25]);
        if (CPc* pcActor = dynamic_cast<CPc*>(this)) {
            pcActor->m_honor = moveArgs[26];
            pcActor->m_virtue = moveArgs[27];
        } else if (CGrannyPc* grannyPc = dynamic_cast<CGrannyPc*>(this)) {
            grannyPc->m_honor = moveArgs[26];
            grannyPc->m_virtue = moveArgs[27];
        }

        const auto findPath = [this, moveArgs](u32 startTime, int speedFactor) {
            return g_pathFinder.FindPath(startTime,
                moveArgs[4],
                moveArgs[5],
                moveArgs[6],
                moveArgs[7],
                moveArgs[8],
                moveArgs[9],
                speedFactor,
                &m_path);
        };
        bool foundPath = findPath(m_moveStartTime, static_cast<int>(m_speed));
        if (foundPath) {
            const u32 lastCellTime = m_path.m_cells.empty()
                ? 0xFFFFFFFCu
                : m_path.m_cells.back().arrivalTime;
            const u32 serverTime = g_session.GetServerTime();
            if (ro::timer::TickDelta(serverTime, lastCellTime) >= 0) {
                m_moveStartTime = serverTime;
                foundPath = findPath(serverTime, 10 * static_cast<int>(m_speed) / 13);
            }
        }
        if (foundPath) {
            m_moveDestX = moveArgs[8];
            m_moveDestY = moveArgs[9];
            SetState(1);
            m_pathStartCell = 0;
        }
        if (msg == 123 && (dynamic_cast<CPc*>(this) != nullptr || dynamic_cast<CGrannyPc*>(this) != nullptr)) {
            MakePartyEffect(moveArgs[0]);
        }
        return;
    }
    case 6:
    case 122: {
        int* moveArgs = reinterpret_cast<int*>(par1);
        constexpr int chickenMask = 0x0020;
        constexpr int star2Mask = 0x8000;
        m_gid = static_cast<u32>(moveArgs[0]);
        const int originalJob = moveArgs[1];
        const int effectState = moveArgs[16];
        int resolvedJob = originalJob;
        if ((effectState & chickenMask) != 0) {
            switch (originalJob) {
            case 7: resolvedJob = 13; break;
            case 14: resolvedJob = 21; break;
            case 4008: resolvedJob = 4014; break;
            case 4030: resolvedJob = 4036; break;
            case 4015: resolvedJob = 4022; break;
            case 4037: resolvedJob = 4044; break;
            default: break;
            }
        }
        if (originalJob == 4047 && (effectState & star2Mask) != 0) {
            resolvedJob = 4048;
        }
        moveArgs[1] = resolvedJob;
        m_headType = moveArgs[11];
        if (moveArgs[21] == 7) {
            m_headType = 100;
        }
        m_job = resolvedJob;
        m_sex = moveArgs[2];
        if (CPc* pcActor = dynamic_cast<CPc*>(this)) {
            pcActor->InvalidateBillboard();
        }
        SetAttrState(moveArgs[14], effectState, moveArgs[15], false);
        m_pkState = moveArgs[17];
        SetGuildInfo(moveArgs[24], moveArgs[25]);
        if (CPc* pcActor = dynamic_cast<CPc*>(this)) {
            pcActor->m_honor = moveArgs[26];
            pcActor->m_virtue = moveArgs[27];
        } else if (CGrannyPc* grannyPc = dynamic_cast<CGrannyPc*>(this)) {
            grannyPc->m_honor = moveArgs[26];
            grannyPc->m_virtue = moveArgs[27];
        }

        m_speed = static_cast<u32>(moveArgs[10]);
        m_moveStartTime = static_cast<u32>(moveArgs[3]);
        if (CGameMode* gameMode = g_modeMgr.GetCurrentGameMode()) {
            gameMode->GetClientCoor(moveArgs[4], moveArgs[5], m_pos.x, m_pos.z);
            if (gameMode->m_world && gameMode->m_world->m_attr) {
                const double cellScale = static_cast<double>(gameMode->m_world->m_attr->m_zoom) * 0.0625;
                m_pos.x = static_cast<float>(static_cast<double>(moveArgs[6] - 8) * cellScale + m_pos.x);
                m_pos.z = static_cast<float>(static_cast<double>(moveArgs[7] - 8) * cellScale + m_pos.z);
                m_pos.y = gameMode->m_world->m_attr->GetHeight(m_pos.x, m_pos.z);
            }
        }

        const auto findPath = [this, moveArgs](u32 startTime, int speedFactor) {
            return g_pathFinder.FindPath(startTime,
                moveArgs[4],
                moveArgs[5],
                moveArgs[6],
                moveArgs[7],
                moveArgs[8],
                moveArgs[9],
                speedFactor,
                &m_path);
        };
        bool foundPath = findPath(m_moveStartTime, static_cast<int>(m_speed));
        if (foundPath) {
            const u32 lastCellTime = m_path.m_cells.empty()
                ? 0xFFFFFFFCu
                : m_path.m_cells.back().arrivalTime;
            const u32 serverTime = g_session.GetServerTime();
            if (ro::timer::TickDelta(serverTime, lastCellTime) >= 0) {
                m_moveStartTime = serverTime;
                foundPath = findPath(serverTime, 10 * static_cast<int>(m_speed) / 13);
            }
        }
        if (foundPath) {
            m_moveDestX = moveArgs[8];
            m_moveDestY = moveArgs[9];
            SetState(1);
            m_pathStartCell = 0;
        } else {
            SetState(0);
        }
        return;
    }
    case 0: {
        const int* pathArgs = reinterpret_cast<const int*>(par1);
        m_moveStartTime = timeGetTime();
        const auto findPath = [this, pathArgs](u32 startTime, int speedFactor) {
            return g_pathFinder.FindPath(startTime,
                pathArgs[1],
                pathArgs[2],
                pathArgs[3],
                pathArgs[4],
                pathArgs[5],
                pathArgs[6],
                speedFactor,
                &m_path);
        };

        bool foundPath = findPath(m_moveStartTime, static_cast<int>(m_speed));
        if (foundPath) {
            const u32 lastCellTime = m_path.m_cells.empty()
                ? 0xFFFFFFFCu
                : m_path.m_cells.back().arrivalTime;
            const u32 serverTime = g_session.GetServerTime();
            if (ro::timer::TickDelta(serverTime, lastCellTime) >= 0) {
                m_moveStartTime = serverTime;
                foundPath = findPath(serverTime, 10 * static_cast<int>(m_speed) / 13);
            }
        }

        if (foundPath) {
            m_moveDestX = pathArgs[5];
            m_moveDestY = pathArgs[6];
            SetState(1);
            m_pathStartCell = 0;
        } else {
            SetState(0);
        }
        return;
    }
    case 61: {
        const int cellX = static_cast<int>(par1);
        const int cellY = static_cast<int>(par2);
        m_moveDestX = cellX;
        m_moveDestY = cellY;
        if (CGameMode* gameMode = g_modeMgr.GetCurrentGameMode()) {
            gameMode->GetClientCoor(cellX, cellY, m_pos.x, m_pos.z);
        }
        return;
    }
    case 26:
    case 39:
    case 93:
    case 94:
    case 96:
    case 97:
    case 111:
    case 130:
    case 133:
        if (par1 != 0) {
            HandleAttacked(*reinterpret_cast<const WBA*>(par1));
        }
        return;
    case 27:
        EnqueueWillBeAttacked(reinterpret_cast<WBA*>(par1), static_cast<int>(par2), 111);
        return;
    case 37:
        Am_Skill(reinterpret_cast<const int*>(par1));
        return;
    case 38:
        Am_Groundskill(reinterpret_cast<const int*>(par1));
        return;
    case 43:
        if (par1 != 0) {
            const int* state = reinterpret_cast<const int*>(par1);
            SetAttrState(state[0], state[1], state[2], true);
            m_pkState = state[3];
        }
        return;
    case 28:
        // Ref/GameActor.cpp:3306. A queued hit still has to land first.
        g_session.ClearDefeatedCompanionTarget(m_gid);
        if (m_gid != 0 && m_gid == g_session.m_homunGID) {
            g_windowMgr.CloseCompanionWindows(true);
            g_session.m_homunTarget = {};
            g_session.m_homunStatus.alive = false;
            g_session.m_homunStatus.ClearFeed();
            ResetCompanionOrders(companion_ai::Kind::Homunculus);
            if (auto* mode = g_modeMgr.GetCurrentGameMode()) {
                mode->CancelPendingCompanionSkill(companion_ai::Kind::Homunculus);
            }
        }
        if (m_gid != 0 && m_gid == g_session.m_merGID) {
            g_windowMgr.CloseCompanionWindows(false);
            g_session.m_merTarget = {};
            g_session.m_merStatus.alive = false;
            ResetCompanionOrders(companion_ai::Kind::Mercenary);
            if (auto* mode = g_modeMgr.GetCurrentGameMode()) {
                mode->CancelPendingCompanionSkill(companion_ai::Kind::Mercenary);
            }
        }
        // An in-progress flinch with an empty queue does not hold the death
        // pose; holding it there is what pushes the death cry past the fall.
        if (m_stateId != kDeathStateId
            && m_isPc == 0
            && !m_willBeAttackedList.empty()) {
            m_willBeDead = 1;
            return;
        }
        SetState(kDeathStateId);
        return;
    case 81:
        m_targetGid = static_cast<u32>(par1);
        return;
    case 82: {
        const u32 now = timeGetTime();
        m_skillRechargeStartTick = now;
        m_skillRechargeEndTick = now + static_cast<u32>((std::max)(0, static_cast<int>(par1)));
        if (!m_skillRechargeGage) {
            auto* gage = new UIRechargeGage();
            if (gage) {
                gage->Create(60, 6);
                g_windowMgr.AddWindowFront(gage);
                m_skillRechargeGage = gage;
            }
        }
        return;
    }
    case 83:
        DestroySkillRechargeGage();
        return;
    case 34: {
        CPc* pcActor = dynamic_cast<CPc*>(this);
        if (!pcActor) {
            return;
        }

        if (!pcActor->m_gage) {
            auto* gage = new UIPcGage();
            if (gage) {
                gage->Create(60, 5);
                g_windowMgr.AddWindowFront(gage);
                pcActor->m_gage = gage;
            }
        }

        if (pcActor->m_gage) {
            pcActor->m_gage->SetMode(0);
            pcActor->m_gage->SetHp(static_cast<u32>(par1), static_cast<u32>(par2));
            pcActor->m_gage->SetSp(0, 0);
        }

        m_Hp = static_cast<u32>(par1);
        m_MaxHp = static_cast<u32>(par2);
        return;
    }
    case 35: {
        CPc* pcActor = dynamic_cast<CPc*>(this);
        if (pcActor && pcActor->m_gage) {
            g_windowMgr.DeleteWindow(pcActor->m_gage);
            pcActor->m_gage = nullptr;
        }
        return;
    }
    case 36: {
        if (CRagEffect* effect = LaunchEffect(68, vector3d{}, 0.0f)) {
            effect->SendMsg(this, 50, 0, 0, 0);
        }
        return;
    }
    case 99: {
        m_gid = static_cast<u32>(-1);
        m_99 = 0;
        m_shadowOn = 0;
        m_vanishTime = timeGetTime() + 510;
        if (m_vanishTime == 0) {
            m_vanishTime = 1;
        }
        return;
    }
    case 118:
        if (m_chatProhibitEffect) {
            if (CGameMode* mode = g_modeMgr.GetCurrentGameMode()) {
                if (mode->m_world) {
                    mode->m_world->RemoveGameObject(m_chatProhibitEffect);
                }
            }
        }
        return;
    case 135:
        if (!m_cursorEffect) {
            m_cursorEffect = SpawnMsgSprite(26,
                "cursors.spr",
                "cursors.act",
                10,
                1.0f);
            if (m_cursorEffect) {
                m_cursorEffect->m_pos.y -= 20.0f;
                m_cursorEffect->m_orgPos = m_cursorEffect->m_pos;
            }
        }
        return;
    case 136:
        if (m_cursorEffect) {
            m_cursorEffect->SendMsg(this, 53, 0, 0, 0);
            m_cursorEffect = nullptr;
        }
        return;
    case 139:
        if (m_iceEffect) {
            m_iceEffect->SendMsg(this, 139, 0, 0, 0);
        }
        return;
    case 127:
        LaunchEffect(336, vector3d{}, 0.0f);
        return;
    case 128: {
        m_isSprArgbFixed = 1;
        if (!m_oldColor.a && !m_oldColor.r && !m_oldColor.g && !m_oldColor.b) {
            m_oldColor.a = static_cast<u8>((m_u28.m_sprArgb >> 24) & 0xff);
            m_oldColor.r = static_cast<u8>((m_u28.m_sprArgb >> 16) & 0xff);
            m_oldColor.g = static_cast<u8>((m_u28.m_sprArgb >> 8) & 0xff);
            m_oldColor.b = static_cast<u8>(m_u28.m_sprArgb & 0xff);
        }
        const u8 red = static_cast<u8>(par1);
        const u8 green = static_cast<u8>(par2);
        const u8 blue = static_cast<u8>(par3);
        m_curColor = ACTOR_COLOR{ 255, red, green, blue };
        m_u28.m_sprArgb = (0xff000000u | (static_cast<u32>(red) << 16)
            | (static_cast<u32>(green) << 8) | static_cast<u32>(blue));
        return;
    }
    case 129:
        m_oldColor = ACTOR_COLOR{ 0, 0, 0, 0 };
        m_isSprArgbFixed = 0;
        return;
    case 126: {
        if (m_99 == 99
            || (m_effectState & kEffectStateSpecialHidingMask) != 0
            || (m_effectState & kEffectStateBurrowMask) != 0
            || (m_effectState & kEffectStateHidingMask) != 0) {
            m_is99 = 1;
            return;
        }

        m_99 = 99;
        const int job = m_job;
        const bool specialJob = (job >= 1324 && job <= 1363)
            || job == 1732
            || (job >= 1938 && job <= 1955);
        const auto launchTwice = [this](int effectId) {
            LaunchEffect(effectId, vector3d{}, 0.0f);
            LaunchEffect(effectId, vector3d{}, 0.0f);
        };

        if (g_session.m_isAura != 1) {
            if (job > 4000 || job == 23) {
                launchTwice(362);
            } else if (!specialJob) {
                launchTwice(job < 1638 ? 202 : 362);
            }
            m_is99 = 1;
            return;
        }

        if (job > 4000 || job == 23) {
            launchTwice(362);
            LaunchEffect(397, vector3d{}, 0.0f);
            LaunchEffect(398, vector3d{}, 0.0f);
            m_is99 = 1;
            return;
        }

        if (specialJob) {
            m_is99 = 1;
            return;
        }

        launchTwice(362);
        if (job < 1638 || job > 1663) {
            LaunchEffect(200, vector3d{}, 0.0f);
            LaunchEffect(201, vector3d{}, 0.0f);
        }
        m_is99 = 1;
        return;
    }
    case 98:
        m_willBeDead = 0;
        m_vanishTime = 0;
        m_isLieOnGround = 0;
        m_isMotionFinished = 0;
        m_isMotionFreezed = 0;
        m_attackMotion = -1.0f;
        m_shouldAddPickInfo = 1;
        m_stateId = 0;
        SetState(0);
        if (CPc* pcActor = dynamic_cast<CPc*>(this)) {
            pcActor->InvalidateBillboard();
        }
        return;
    case 88: {
        CGameActor* sourceActor = dynamic_cast<CGameActor*>(src);
        MakeDamageNumber(*this, sourceActor, static_cast<int>(par1), static_cast<u32>(par2), static_cast<int>(par3));
        return;
    }
    case 89:
        if (g_session.m_bMakeMissEffect) SpawnMissEffect(*this);
        return;
    case 92:
        SpawnCriticalEffect(*this);
        return;
    case 95:
        SpawnLuckyDodgeEffect(*this);
        return;
    case 131:
        EnqueueWillBeAttacked(reinterpret_cast<WBA*>(par1), static_cast<int>(par2), 130);
        return;
    case 134:
        EnqueueWillBeAttacked(reinterpret_cast<WBA*>(par1), static_cast<int>(par2), 133);
        return;
    case 101:
        if (!m_birdEffect) {
            const char* sprite = "\xC0\xCC\xC6\xD1\xC6\xAE\\\xB8\xC5.spr";
            const char* act = "\xC0\xCC\xC6\xD1\xC6\xAE\\\xB8\xC5.act";
            if (m_job == 4012) {
                sprite = "\xC0\xCC\xC6\xD1\xC6\xAE\\\xB8\xC5" "2.spr";
                act = "\xC0\xCC\xC6\xD1\xC6\xAE\\\xB8\xC5" "2.act";
            } else if (m_job == 4034) {
                act = "\xC0\xCC\xC6\xD1\xC6\xAE\\\xBA\xA3\xC0\xCC\xBA\xF1\xB8\xC5.act";
            } else if (m_job == 4050) {
                sprite = "\xB8\xF3\xBD\xBA\xC5\xCD\\demon_pungus.spr";
                act = "\xB8\xF3\xBD\xBA\xC5\xCD\\demon_pungus.act";
            } else if (m_job == 4051) {
                sprite = "\xB8\xF3\xBD\xBA\xC5\xCD\\explosion.spr";
                act = "\xB8\xF3\xBD\xBA\xC5\xCD\\explosion.act";
            } else if (m_job == 4052) {
                sprite = "\xB8\xF3\xBD\xBA\xC5\xCD\\lude.spr";
                act = "\xB8\xF3\xBD\xBA\xC5\xCD\\lude.act";
            }
            m_birdEffect = SpawnMsgSprite(18, sprite, act, 0, 1.0f);
        }
        return;
    case 102:
        ReleaseMsgSprite(m_birdEffect);
        return;
    case 108:
        SetState(kGameActorAttackStateId);
        m_attackMotion = static_cast<float>(GetAttackMotion());
        RegisterPos();
        m_stateStartTick = timeGetTime();
        m_curMotion = 4;
        m_motionSpeed = 1.0f;
        m_curAction = Get8Dir(m_roty) + m_curAction;
        if (m_willBeDead && m_willBeAttackedList.size() <= 1) {
            SendMsg(this, 12, 0, 0, 0);
        }
        return;
    case 132:
        // A skill burst belongs to the cumulative number. Keeping both on
        // one effect also removes the old burst when the total is replaced.
        if (auto* total = m_lastDamageNumberEffect; total && total->m_msgEffectType == 22) {
            total->m_spriteActionIndex = kDamageBurstAction;
            m_lastDamageNumberEffect = nullptr;
        }
        return;
    case 51:
        SpawnCartEffect(*this, static_cast<int>(par1));
        return;
    case 52:
        DestroyAttachedMsgEffect(*this, &m_cartEffect);
        return;
    default:
        CAbleToMakeEffect::SendMsg(src, msg, par1, par2, par3);
        return;
    }
}

void CRenderObject::SetForceAnimation(int act, int mot, int maxMot, int finishAct, int finishMot, int isAnim, u32 endTick, int isLoop)
{
    m_forceAct = static_cast<u8>(act);
    m_forceMot = static_cast<u8>(mot);
    m_forceStartMot = static_cast<u8>(mot);
    m_forceMaxMot = static_cast<u8>(maxMot);
    m_forceFinishedMot = static_cast<u8>(finishMot);
    m_isForceAnimLoop = isLoop;
    m_forceFinishedAct = static_cast<u8>(finishAct);
    m_isForceAnimation = isAnim;
    m_isForceAnimFinish = 0;
    m_isForceState = 1;
    m_isForceState3 = 0;
    m_isForceState2 = 0;
    m_forceStateCnt = 1;
    if (isAnim) SetForceAnimEndTick(endTick);
    else m_forceStateEndTick.reset();
}

void CRenderObject::SetForceAnimation2(u8 act, u8 mot, u8 act2, u8 mot2, u8 act3, u8 mot3,
    u8 act4, u8 mot4, u8 act5, u8 mot5, int isAnim, u32 endTick, int isLoop)
{
    m_forceAct2[1] = act2;
    m_forceMot2[1] = mot2;
    m_forceAct2[2] = act3;
    m_forceMot2[2] = mot3;
    m_forceAct2[3] = act4;
    m_forceMot2[0] = mot;
    m_forceMot = mot;
    m_forceMot2[3] = mot4;
    m_forceAct2[0] = act;
    m_forceAct = act;
    m_isForceAnimLoop = isLoop;
    m_forceAct2[4] = act5;
    m_forceMot2[4] = mot5;
    m_forceStartMot = 0;
    m_forceMaxMot = 4;
    m_isForceAnimation = isAnim;
    m_isForceAnimFinish = 0;
    m_isForceState2 = 1;
    m_isForceState = 0;
    m_isForceState3 = 0;
    if (isAnim) SetForceAnimEndTick(endTick);
    else m_forceStateEndTick.reset();
    m_forceStateCnt = 1;
}

// Ref/GameActor.cpp:11191 (0x563300).
void CRenderObject::SetForceAnimEndTick(u32 tick)
{
    m_forceStateStartTick = timeGetTime();
    m_forceStateEndTick = m_forceStateStartTick + tick;
}

void CGameActor::SetNpcState(int state)
{
    if (state == 4 && m_stateId == 1) {
        ClearCastMotionFreeze();
        m_stateId = 0;
    } else if (state == -1) {
        return;
    }

    if (m_job == 45) {
        if (m_ySize <= 10) m_ySize = 10;
        if (m_xSize <= 10) m_xSize = 10;
        const float halfWidth = static_cast<float>(m_xSize / 2);
        const float halfHeight = static_cast<float>(m_ySize / 2);
        m_x1 = m_pos.x - halfWidth;
        m_z1 = m_pos.z - halfHeight;
        m_x2 = m_pos.x + halfWidth;
        m_z2 = m_pos.z + halfHeight;
        if (!m_doesLaunchEffect && m_isVisibleBody) {
            m_doesLaunchEffect = 1;
            LaunchEffect(321, vector3d{}, 0.0f);
        }
    } else if (m_job == 104) {
        m_pos.y -= static_cast<float>(5 * m_ySize);
    } else if (m_job == 111) {
        m_xSize *= 2;
        m_ySize *= 2;
    } else if (m_job != 139 && m_job < 1000) {
        SetAction(0, 4, 0);
        RegisterPos();
    } else if (m_job >= 1000) {
        if (m_stateId == 4) {
            m_pos.x = m_damageDestX;
            m_pos.z = m_damageDestZ;
        }

        switch (state) {
        case 0:
            m_isLieOnGround = 0;
            m_shouldAddPickInfo = 1;
            SetAction(0, 4, 0);
            if (m_pkState) {
                int petAction = 40;
                switch (m_pkState) {
                case 1: petAction = 40; break;
                case 2: petAction = 48; break;
                case 3: petAction = 56; break;
                case 4: petAction = 64; break;
                default: break;
                }
                SetAction(petAction, 4, 1);
                m_pkState = 0;
                m_isMotionFinished = 0;
                RegisterPos();
            } else {
                if (m_stateId) m_petEmotionStartTick = timeGetTime();
                RegisterPos();
            }
            break;
        case 1:
            if (m_bodyState != 1 && m_bodyState != 2) {
                m_isMotionFreezed = 0;
            }
            SetAction(8, (m_job >= 6017 && m_job <= 6046) ? 6 : 4, 0);
            UnRegisterPos();
            break;
        case 2: {
            if (m_bodyState != 1 && m_bodyState != 2) {
                m_isMotionFreezed = 0;
            }
            if (m_job >= 6001 && m_job <= 6016) {
                const int randomBits = std::rand() & static_cast<int>(0x80000001u);
                const bool selectAction48 = randomBits == 0
                    || (randomBits < 0
                        && ((static_cast<unsigned int>(static_cast<unsigned char>(randomBits)) - 1u)
                            | 0xFFFFFFFEu) == 0xFFFFFFFFu);
                if (selectAction48) {
                    SetAction(48, 4, 1);
                } else {
                    SetAction(16, 4, 1);
                }
            } else if (m_job >= 6017 && m_job <= 6046) {
                SetAction(80, 3, 1);
            } else {
                SetAction(16, 4, 1);
            }

            const auto calcDir = [this](float x, float z) {
                const long double rotation = std::atan2(
                    static_cast<long double>(x) - m_pos.x,
                    -(static_cast<long double>(z) - m_pos.z)) / 3.141592L * 180.0L;
                m_roty = static_cast<float>(rotation);
                if (rotation >= 360.0L) {
                    m_roty = static_cast<float>(rotation - 360.0L);
                }
                if (m_roty < 0.0f) {
                    m_roty += 360.0f;
                }
            };
            if (CGameMode* gameMode = g_modeMgr.GetCurrentGameMode()) {
                CWorld* world = gameMode->m_world;
                if (m_targetGid == g_session.m_aid) {
                    if (world && world->m_player) {
                        calcDir(world->m_player->m_pos.x, world->m_player->m_pos.z);
                    }
                } else if (world) {
                    if (CGameActor* target = world->GetGameActorByAID(m_targetGid)) {
                        calcDir(target->m_pos.x, target->m_pos.z);
                    }
                }
            }
            m_attackMotion = static_cast<float>(GetAttackMotion());
            RegisterPos();
            const float hideTime = m_motionSpeed * m_attackMotion;
            MakeSpecialAttackEffect(m_targetGid, hideTime);
            break;
        }
        case 3: {
            const int bodyState = m_bodyState;
            m_isForceState = 0;
            m_isForceState2 = 0;
            m_isForceState3 = 0;
            m_isMotionFreezed = 0;
            if (bodyState == 2) {
                SendMsg(nullptr, 59, 0, 0, 0);
                SendMsg(nullptr, 62, 0, 0, 0);
            }
            m_isLieOnGround = 1;
            m_isMotionFreezed = 0;
            m_shouldAddPickInfo = 0;
            if (m_job >= 6017 && m_job <= 6046) {
                SetAction(64, 4, 1);
            } else {
                SetAction(32, 8, 1);
            }
            UnRegisterPos();
            break;
        }
        case 4:
            if (m_isForceState || m_isForceState2 || m_isForceState3) {
                return;
            }
            if (m_job >= 6017 && m_job <= 6046) {
                SetAction(48, 5, 1);
            } else if (m_curAction < 40) {
                SetAction(24, 4, 1);
            } else {
                ProcessMotion();
            }
            break;
        case 7:
            if (m_objectType == 9) {
                SetAction(16, 4, 1);
            }
            if (m_job >= 6001 && m_job <= 6016) {
                SetAction(40, 4, 1);
            } else if (m_job >= 6017 && m_job <= 6046) {
                SetAction(96, 6, 1);
            }
            break;
        case 10:
            if (m_bodyState == 2) {
                SendMsg(nullptr, 59, 0, 0, 0);
                SendMsg(nullptr, 62, 0, 0, 0);
            }
            m_isLieOnGround = 0;
            m_isMotionFinished = 1;
            m_isMotionFreezed = 1;
            SetAction(0, 8, 1);
            break;
        default:
            break;
        }
    }

    m_curAction = m_baseAction + Get8Dir(m_roty);
    if (state != 4) {
        if (m_stateId != state) ClearCastMotionFreeze();
        m_stateId = state;
    }
    m_stateStartTick = timeGetTime();
}

void CGameActor::SetPetAccessoryActName(const char* actName)
{
    if(m_petAccessoryActRes){m_petAccessoryActRes->Unlock();m_petAccessoryActRes=nullptr;}
    m_petAccessoryActName=actName?actName:"";
    if(actName){
        // Original SetActName replaces ACT only; the pet's SPR stays owned
        // by its original job. Resource pointers follow the runtime cache.
        m_actRes=g_resMgr.GetAs<CActRes>(actName);
        m_petAccessoryActRes=m_actRes;if(m_petAccessoryActRes)m_petAccessoryActRes->Lock();
    }else{
        char actPath[260]={},sprPath[260]={};
        const bool found=ResolveNonPcSpritePaths(m_job,actPath,sprPath);
        m_actRes=found?g_resMgr.GetAs<CActRes>(actPath):nullptr;
        m_sprRes=found?g_resMgr.GetAs<CSprRes>(sprPath):nullptr;
    }
    if(auto* pc=dynamic_cast<CPc*>(this)){
        pc->m_cachedNonPcActRes=m_actRes;
        if(!actName)pc->m_cachedNonPcSprRes=m_sprRes;
        pc->m_cachedNonPcResourceJob=pc->m_cachedNonPcActRes && pc->m_cachedNonPcSprRes?ResolveDisplayJob(*pc):-1;
        pc->InvalidateBillboard();
    }
}

void CGameActor::SetState(int state) {
#if defined(RO_SKILL_REPLAY_TRACE)
    DbgLog("[REPLAY] SetState state=%d actor=%u\n", state, m_gid);
#endif
    if (m_isPc == 0 && dynamic_cast<CSkill*>(this) == nullptr) {
        SetNpcState(state);
        return;
    }
    if (state == -1) {
        return;
    }

    CGameMode* gameMode = g_modeMgr.GetCurrentGameMode();
    CWorld* world = gameMode ? gameMode->m_world : nullptr;
    if (m_stateId == 4) {
        m_pos.x = m_damageDestX;
        m_pos.z = m_damageDestZ;
        if (world && world->m_attr) {
            m_pos.y = world->m_attr->GetHeight(m_pos.x, m_pos.z);
        }
    }

    if (state == 4 && m_stateId == 1) {
        ClearCastMotionFreeze();
        m_stateId = 0;
    }

    switch (state) {
    case 0:
        SetAction(0, 4, 0);
        if (!IsEventAID(m_gid)) {
            m_isMotionFinished = 1;
        }
        break;
    case 1:
        if (!m_isAsuraAttack) {
            SetAction(8, 6, 0);
        }
        break;
    case 2:
    case 9: {
        if (state == 9) {
            SetAction(88, 3, 1);
        } else {
            SetAction(80, 3, 1);
        }
        CGameActor* target = nullptr;
        if (world) {
            target = m_targetGid == g_session.m_aid
                ? static_cast<CGameActor*>(world->m_player)
                : world->GetGameActorByAID(m_targetGid);
        }
        if (target) {
            double rotation = std::atan2(static_cast<double>(target->m_pos.x) - m_pos.x,
                -(static_cast<double>(target->m_pos.z) - m_pos.z)) / 3.141592 * 180.0;
            m_roty = static_cast<float>(rotation);
            if (rotation >= 360.0) {
                m_roty = static_cast<float>(rotation - 360.0);
            }
            if (m_roty < 0.0f) {
                m_roty += 360.0f;
            }
        }
        if (m_job == 1285 && gameMode) {
            MakeSpecialAttackEffect(m_targetGid, 28.0f);
        }
        m_attackMotion = static_cast<float>(GetAttackMotion());
        break;
    }
    case 3:
        m_isForceState = 0;
        m_isForceState2 = 0;
        m_isForceState3 = 0;
        m_isMotionFreezed = 0;
        if (m_bodyState == 2) {
            SendMsg(nullptr, 59, 0, 0, 0);
            SendMsg(nullptr, 62, 0, 0, 0);
        }
        m_isLieOnGround = 1;
        m_isMotionFinished = 0;
        m_isMotionFreezed = 0;
        SetAction(64, 4, 1);
        break;
    case 4: {
        if (m_isForceState || m_isForceState2 || m_isForceState3) {
            return;
        }
        CGameActor* target = nullptr;
        if (world) {
            target = m_targetGid == g_session.m_aid
                ? static_cast<CGameActor*>(world->m_player)
                : world->GetGameActorByAID(m_targetGid);
        }
        if (target) {
            target->SendMsg(this, 87, 0, 0, 0);
        }
        SetAction(48, 5, 1);
        break;
    }
    case 5:
        m_isCounter = 0;
        m_isMotionFreezed = 0;
        SetAction(24, 6, 1);
        break;
    case 7:
        if (m_stateId == 6) {
            return;
        }
        SetAction(80, 3, 1);
        {
            CGameActor* target = nullptr;
            if (world) {
                target = m_targetGid == g_session.m_aid
                    ? static_cast<CGameActor*>(world->m_player)
                    : world->GetGameActorByAID(m_targetGid);
            }
            if (target) {
                double rotation = std::atan2(static_cast<double>(target->m_pos.x) - m_pos.x,
                    -(static_cast<double>(target->m_pos.z) - m_pos.z)) / 3.141592 * 180.0;
                m_roty = static_cast<float>(rotation);
                if (rotation >= 360.0) {
                    m_roty = static_cast<float>(rotation - 360.0);
                }
                if (m_roty < 0.0f) {
                    m_roty += 360.0f;
                }
            }
            if (m_job == 1285 && gameMode) {
                MakeSpecialAttackEffect(m_targetGid, 28.0f);
            }
            m_attackMotion = static_cast<float>(GetAttackMotion());
        }
        break;
    case 11:
        SetAction(32, 6, 1);
        break;
    case 12:
        SetAction(40, 3, 1);
        break;
    case 13:
        if (IsPlayerJob(m_job)) {
            const bool secondAttack = g_session.IsSecondAttack(m_job, m_sex, GetWeapon());
            SetAction(secondAttack ? 88 : 80, 4, 1);
        } else {
            SetAction(16, 4, 1);
        }
        m_isMotionFreezed = 1;
        break;
    case 16:
        m_forceAnimSpeed = 10;
        m_forceAct = 96; m_forceMot = 1; m_forceStartMot = 1; m_forceMaxMot = 3;
        m_forceFinishedAct = 0; m_forceFinishedMot = 0;
        m_isForceAnimLoop = 1; m_isForceAnimation = 1; m_isForceAnimFinish = 0;
        m_isForceState = 1; m_isForceState3 = 0; m_isForceState2 = 0;
        SetForceAnimEndTick(99999999); m_forceStateCnt = 1;
        break;
    case 17:
        m_forceAnimSpeed = 10;
        m_forceAct = 96; m_forceMot = 1; m_forceStartMot = 1; m_forceMaxMot = 3;
        m_forceFinishedAct = 96; m_forceFinishedMot = 1;
        m_isForceAnimLoop = 1; m_isForceAnimation = 1; m_isForceAnimFinish = 0;
        m_isForceState = 1; m_isForceState3 = 0; m_isForceState2 = 0;
        SetForceAnimEndTick(99999999); m_forceStateCnt = 1;
        break;
    case 18:
        m_forceAnimSpeed = 10;
        m_forceAct = 88; m_forceMot = 0; m_forceStartMot = 0; m_forceMaxMot = 0;
        m_forceFinishedAct = 88; m_forceFinishedMot = 0;
        m_isForceAnimLoop = 0; m_isForceAnimation = 1; m_isForceAnimFinish = 0;
        m_isForceState = 1; m_isForceState3 = 0; m_isForceState2 = 0;
        SetForceAnimEndTick(3000); m_forceStateCnt = 1;
        break;
    case 19:
        m_forceAnimSpeed = 10;
        SetForceAnimation2(40, 0, 40, 0, 40, 0, 40, 1, 40, 1, 1, 3000, 0);
        while (true) {
            const auto effect = std::find_if(m_effectList.begin(), m_effectList.end(), [](const CRagEffect* entry) {
                return entry && entry->GetEffectType() == 446;
            });
            if (effect == m_effectList.end()) break;
            SendMsg(nullptr, 109, 446, 0, 0);
        }
        while (true) {
            const auto effect = std::find_if(m_effectList.begin(), m_effectList.end(), [](const CRagEffect* entry) {
                return entry && entry->GetEffectType() == 445;
            });
            if (effect == m_effectList.end()) break;
            SendMsg(nullptr, 109, 445, 0, 0);
        }
        LaunchEffect(445, vector3d{}, 0.0f);
        LaunchEffect(411, vector3d{}, 0.0f);
        break;
    case 20:
        m_forceAnimSpeed = 10;
        SetForceAnimation2(24, 1, 24, 1, 24, 1, 24, 1, 8, 5, 1, 3000, 0);
        break;
    case 21:
        m_forceAnimSpeed = 10;
        m_forceAct = 96; m_forceMot = 0; m_forceStartMot = 0; m_forceMaxMot = 0;
        m_forceFinishedAct = 96; m_forceFinishedMot = 0;
        m_isForceAnimLoop = 0; m_isForceAnimation = 1; m_isForceAnimFinish = 0;
        m_isForceState = 1; m_isForceState3 = 0; m_isForceState2 = 0;
        SetForceAnimEndTick(2000); m_forceStateCnt = 1;
        LaunchEffect(449, vector3d{}, 0.0f);
        break;
    case 22:
        m_forceAnimSpeed = 10;
        m_forceAct = 96; m_forceMot = 2; m_forceStartMot = 2; m_forceMaxMot = 2;
        m_forceFinishedAct = 96; m_forceFinishedMot = 2;
        m_isForceAnimLoop = 0; m_isForceAnimation = 1; m_isForceAnimFinish = 0;
        m_isForceState = 1; m_isForceState3 = 0; m_isForceState2 = 0;
        SetForceAnimEndTick(2000); m_forceStateCnt = 1;
        LaunchEffect(449, vector3d{}, 0.0f);
        break;
    case 23:
        m_forceAnimSpeed = 10;
        m_forceAct = 96; m_forceMot = 3; m_forceStartMot = 3; m_forceMaxMot = 3;
        m_forceFinishedAct = 96; m_forceFinishedMot = 3;
        m_isForceAnimLoop = 0; m_isForceAnimation = 1; m_isForceAnimFinish = 0;
        m_isForceState = 1; m_isForceState3 = 0; m_isForceState2 = 0;
        SetForceAnimEndTick(2000); m_forceStateCnt = 1;
        LaunchEffect(449, vector3d{}, 0.0f);
        break;
    case 24:
        m_forceAnimSpeed = 10;
        m_forceAct = 96; m_forceMot = 4; m_forceStartMot = 4; m_forceMaxMot = 4;
        m_forceFinishedAct = 96; m_forceFinishedMot = 4;
        m_isForceAnimLoop = 0; m_isForceAnimation = 1; m_isForceAnimFinish = 0;
        m_isForceState = 1; m_isForceState3 = 0; m_isForceState2 = 0;
        SetForceAnimEndTick(2000); m_forceStateCnt = 1;
        LaunchEffect(449, vector3d{}, 0.0f);
        break;
    case 25:
        m_forceAnimSpeed = 10;
        m_forceAct = 24; m_forceMot = 1; m_forceStartMot = 1; m_forceMaxMot = 1;
        m_forceFinishedAct = 24; m_forceFinishedMot = 1;
        m_isForceAnimLoop = 0; m_isForceAnimation = 1; m_isForceAnimFinish = 0;
        m_isForceState = 1; m_isForceState3 = 0; m_isForceState2 = 0;
        SetForceAnimEndTick(2000); m_forceStateCnt = 1;
        LaunchEffect(449, vector3d{}, 0.0f);
        break;
    case 26:
        m_forceAnimSpeed = 4;
        if (m_job == 4049) {
            SetForceAnimation2(88, 4, 88, 5, 88, 6, 88, 7, 88, 2, 1, 500, 0);
        } else {
            SetForceAnimation2(40, 2, 40, 3, 40, 4, 40, 4, 40, 4, 1, 500, 0);
        }
        break;
    case 27:
        m_forceAnimSpeed = 10;
        m_forceAct = 96; m_forceMot = 5; m_forceStartMot = 5; m_forceMaxMot = 5;
        m_forceFinishedAct = 96; m_forceFinishedMot = 5;
        m_isForceAnimLoop = 0; m_isForceAnimation = 1; m_isForceAnimFinish = 0;
        m_isForceState = 1; m_isForceState3 = 0; m_isForceState2 = 0;
        SetForceAnimEndTick(3000); m_forceStateCnt = 1;
        break;
    case 28:
        m_forceAnimSpeed = 10;
        SetForceAnimation2(40, 0, 40, 1, 40, 2, 40, 3, 40, 4, 1, 1000, 0);
        break;
    case 30:
        m_forceAnimSpeed = 10;
        m_forceAct = 96; m_forceMot = 1; m_forceStartMot = 1; m_forceMaxMot = 1;
        m_forceFinishedAct = 96; m_forceFinishedMot = 1;
        m_isForceAnimLoop = 0; m_isForceAnimation = 1; m_isForceAnimFinish = 0;
        m_isForceState = 1; m_isForceState3 = 0; m_isForceState2 = 0;
        SetForceAnimEndTick(2000); m_forceStateCnt = 1;
        break;
    case 31:
        m_forceAnimSpeed = 5;
        SetForceAnimation2(80, 3, 80, 5, 80, 7, 80, 8, 80, 2, 1, 500, 0);
        break;
    case 32:
        m_forceAnimSpeed = 5;
        SetForceAnimation2(88, 4, 88, 5, 88, 6, 88, 7, 88, 2, 1, 500, 0);
        break;
    case 33:
        m_forceAnimSpeed = 10; m_forceAct = 96; m_forceMot = 2; m_forceStartMot = 2;
        m_forceMaxMot = 2; m_forceFinishedAct = 96; m_forceFinishedMot = 2;
        m_isForceAnimLoop = 0; m_isForceAnimation = 1; m_isForceAnimFinish = 0;
        m_isForceState = 1; m_isForceState3 = 0; m_isForceState2 = 0;
        SetForceAnimEndTick(1000); m_forceStateCnt = 1;
        break;
    case 34:
        m_forceAnimSpeed = 10; m_forceAct = 96; m_forceMot = 3; m_forceStartMot = 3;
        m_forceMaxMot = 3; m_forceFinishedAct = 96; m_forceFinishedMot = 3;
        m_isForceAnimLoop = 0; m_isForceAnimation = 1; m_isForceAnimFinish = 0;
        m_isForceState = 1; m_isForceState3 = 0; m_isForceState2 = 0;
        SetForceAnimEndTick(1000); m_forceStateCnt = 1;
        break;
    case 35:
        m_forceAnimSpeed = 6; m_forceAct = 96; m_forceMot = 0; m_forceStartMot = 0;
        m_forceMaxMot = 1; m_forceFinishedAct = 96; m_forceFinishedMot = 1;
        m_isForceAnimLoop = 0; m_isForceAnimation = 1; m_isForceAnimFinish = 0;
        m_isForceState = 1; m_isForceState3 = 0; m_isForceState2 = 0;
        SetForceAnimEndTick(500); m_forceStateCnt = 1;
        break;
    case 36:
        m_forceAnimSpeed = 6; m_forceAct = 96; m_forceMot = 2; m_forceStartMot = 2;
        m_forceMaxMot = 5; m_forceFinishedAct = 96; m_forceFinishedMot = 5;
        m_isForceAnimLoop = 0; m_isForceAnimation = 1; m_isForceAnimFinish = 0;
        m_isForceState = 1; m_isForceState3 = 0; m_isForceState2 = 0;
        SetForceAnimEndTick(1000); m_forceStateCnt = 1;
        break;
    case 37: {
        m_forceAnimSpeed = 10;
        const u32 randomValue = static_cast<u32>(std::rand()) & 0x80000001u;
        m_forceAct = 96;
        if (randomValue == 0) {
            m_forceMot = 2; m_forceStartMot = 2; m_forceMaxMot = 2;
            m_forceFinishedAct = 96; m_forceFinishedMot = 2;
        } else {
            m_forceMot = 3; m_forceStartMot = 3; m_forceMaxMot = 3;
            m_forceFinishedAct = 96; m_forceFinishedMot = 3;
        }
        m_isForceAnimLoop = 0; m_isForceAnimation = 1; m_isForceAnimFinish = 0;
        m_isForceState = 1; m_isForceState3 = 0; m_isForceState2 = 0;
        SetForceAnimEndTick(500); m_forceStateCnt = 1;
        break;
    }
    case 38:
        m_forceAnimSpeed = 6;
        if ((static_cast<u32>(std::rand()) & 0x80000001u) == 0) {
            m_forceAct = 96; m_forceMot = 0; m_forceStartMot = 0; m_forceMaxMot = 3;
            m_forceFinishedAct = 96; m_forceFinishedMot = 3;
            m_isForceAnimLoop = 0; m_isForceAnimation = 1; m_isForceAnimFinish = 0;
            m_isForceState = 1; m_isForceState3 = 0; m_isForceState2 = 0;
            SetForceAnimEndTick(1000); m_forceStateCnt = 1;
        } else {
            SetForceAnimation2(96, 3, 96, 2, 96, 1, 96, 0, 96, 0, 1, 1000, 0);
        }
        break;
    case 39:
        m_forceAnimSpeed = 6; m_forceAct = 96; m_forceMot = 4; m_forceStartMot = 4;
        m_forceMaxMot = 5; m_forceFinishedAct = 96; m_forceFinishedMot = 5;
        m_isForceAnimLoop = 0; m_isForceAnimation = 1; m_isForceAnimFinish = 0;
        m_isForceState = 1; m_isForceState3 = 0; m_isForceState2 = 0;
        SetForceAnimEndTick(500); m_forceStateCnt = 1;
        break;
    case 40:
        m_forceAnimSpeed = 6; m_forceAct = 40; m_forceMot = 0; m_forceStartMot = 0;
        m_forceMaxMot = 2; m_forceFinishedAct = 40; m_forceFinishedMot = 2;
        m_isForceAnimLoop = 0; m_isForceAnimation = 1; m_isForceAnimFinish = 0;
        m_isForceState = 1; m_isForceState3 = 0; m_isForceState2 = 0;
        SetForceAnimEndTick(500); m_forceStateCnt = 1;
        break;
    case 41: {
        m_forceAnimSpeed = 10;
        const u32 randomValue = static_cast<u32>(std::rand()) & 0x80000001u;
        m_forceAct = 96;
        if (randomValue == 0) {
            m_forceMot = 1; m_forceStartMot = 1; m_forceMaxMot = 1;
            m_forceFinishedAct = 96; m_forceFinishedMot = 1;
        } else {
            m_forceMot = 2; m_forceStartMot = 2; m_forceMaxMot = 2;
            m_forceFinishedAct = 96; m_forceFinishedMot = 2;
        }
        m_isForceAnimLoop = 0; m_isForceAnimation = 1; m_isForceAnimFinish = 0;
        m_isForceState = 1; m_isForceState3 = 0; m_isForceState2 = 0;
        SetForceAnimEndTick(500); m_forceStateCnt = 1;
        break;
    }
    case 42:
        m_forceAnimSpeed = 10; m_forceAct = 40; m_forceMot = 0; m_forceStartMot = 0;
        m_forceMaxMot = 0; m_forceFinishedAct = 40; m_forceFinishedMot = 0;
        m_isForceAnimLoop = 0; m_isForceAnimation = 1; m_isForceAnimFinish = 0;
        m_isForceState = 1; m_isForceState3 = 0; m_isForceState2 = 0;
        SetForceAnimEndTick(500); m_forceStateCnt = 1;
        break;
    default:
        break;
    }

    m_curAction = m_baseAction + Get8Dir(m_roty);
    if (m_stateId == 0 || m_stateId == 6) {
        m_oldstateId = m_stateId;
    }
    if (state != 4) {
        if (m_stateId != state) ClearCastMotionFreeze();
        m_stateId = state;
    }
    m_stateStartTick = timeGetTime();

    const bool isLocalPlayer = m_gid != 0 && (m_gid == g_session.m_gid || m_gid == g_session.m_aid);
    if (isLocalPlayer && (state == 2 || state == 9 || state == 5)) {
        DbgLog("[ActorTrace] SetState gid=%u state=%d base=%d cur=%d motion=%d roty=%.1f dir=%d atkMotion=%.1f weapon=%d shield=%d isPc=%d\n",
            m_gid, state, m_baseAction, m_curAction, m_curMotion, m_roty, Get8Dir(m_roty), m_attackMotion,
            dynamic_cast<CPc*>(this) ? dynamic_cast<CPc*>(this)->m_weapon : -1,
            dynamic_cast<CPc*>(this) ? dynamic_cast<CPc*>(this)->m_shield : -1, m_isPc);
    }
}

void CGameActor::DestroySkillRechargeGage()
{
    if (m_skillRechargeGage) {
        g_windowMgr.DeleteWindow(m_skillRechargeGage);
        m_skillRechargeGage = nullptr;
    }
    m_skillRechargeStartTick = 0;
    m_skillRechargeEndTick.reset();
}

bool CGameActor::HasSkillRechargeEnded(u32 now) const
{
    return !m_skillRechargeEndTick || ro::timer::TickDelta(now, *m_skillRechargeEndTick) >= 0;
}

void CGameActor::ProcessSkillRechargeGageOverlay(int screenCenterX, int screenTopY)
{
    if (!m_skillRechargeGage || !m_skillRechargeEndTick) {
        return;
    }

    const int remaining = ro::timer::TickDelta(*m_skillRechargeEndTick, timeGetTime());
    if (remaining < 0) {
        // The progress estimate finishing does not change the casting pose.
        SendMsg(this, 83, 0, 0, 0);
        return;
    }

    const int total = ro::timer::TickDelta(*m_skillRechargeEndTick, m_skillRechargeStartTick);
    if (total <= 0) {
        return;
    }

    // The bar uses raw screen pixels. screenTopY is already the sprite's top.
    constexpr int kGapAboveHeadPx = 2;
    const int barWidth = m_skillRechargeGage->m_w > 0 ? m_skillRechargeGage->m_w : 60;
    const int barHeight = m_skillRechargeGage->m_h > 0 ? m_skillRechargeGage->m_h : 6;
    const int barX = screenCenterX - barWidth / 2;
    const int barY = screenTopY - barHeight - kGapAboveHeadPx;
    m_skillRechargeGage->Move(barX, barY);
    m_skillRechargeGage->SetAmount((std::max)(0, total - remaining), total);
}

void CGameActor::MakeSpecialAttackEffect(unsigned int targetGid, float hideTime)
{
    CGameMode* gameMode = g_modeMgr.GetCurrentGameMode();
    if (gameMode == nullptr) {
        return;
    }

    const int job = m_job;
    switch (job) {
    case 1020:
    case 1068:
    case 1704:
    case 1709:
    case 1781:
    case 1884:
    case 1886:
    case 1957:
    case 1958:
    case 1959:
    case 1960:
    case 1961:
        gameMode->MakeMandraAttackEffect(targetGid, job, 0.0f);
        return;

    case 1016:
    case 1189:
    case 1253:
    case 1258:
    case 1276:
    case 1282:
    case 1285:
    case 1410:
    case 1412:
    case 1420:
    case 1453:
    case 1455:
    case 1473:
    case 1495:
    case 1498:
    case 1500:
    case 1531:
    case 1550:
    case 1555:
    case 1664:
    case 1665:
    case 1666:
    case 1667:
    case 1688:
    case 1865:
    case 6017:
    case 6018:
    case 6019:
    case 6020:
    case 6021:
    case 6022:
    case 6023:
    case 6024:
    case 6025:
    case 6026:
        gameMode->MakeArrowEffect(m_pos, targetGid, hideTime, job);
        return;
    default:
        return;
    }
}

void CGameActor::ProcessWillBeAttacked()
{
    const u32 now = timeGetTime();
    for (auto it = m_willBeAttackedList.begin(); it != m_willBeAttackedList.end(); ) {
        if (ro::timer::TickDelta(it->time, now) > 0) {
            ++it;
            continue;
        }

#if defined(RO_SKILL_REPLAY_TRACE)
        if (it->message == 108) {
            DbgLog("[WBA] msg=%d skill=%d effect=%d/%d wave=(none) delivery=%u damage=%d level=%d\n",
                it->message, it->sourceSkillId, it->effectId1, it->effectId2,
                it->time, it->damage, it->effectLevel);
        }
#endif
        SendMsg(nullptr, it->message, reinterpret_cast<msgparam_t>(&*it), 0, 0);
        it = m_willBeAttackedList.erase(it);
    }
}

void CGameActor::EnqueueWillBeAttacked(WBA* hit, int runningDamage, int forcedMessage)
{
    if (!hit) {
        return;
    }
    if (runningDamage != 0) {
        hit->cumulativeDamage = runningDamage;
        hit->message = forcedMessage;
    }
    m_willBeAttackedList.push_back(*hit);
}

void CGameActor::HandleAttacked(const WBA& hit)
{
    CGameActor* attacker = FindAttacker(hit.targetGid);
    if (hit.tCellX == -1 || hit.tCellY == -1) {
        m_damageDestX = m_pos.x;
        m_damageDestZ = m_pos.z;
    } else if (CGameMode* gameMode = g_modeMgr.GetCurrentGameMode()) {
        gameMode->GetClientCoor(hit.tCellX, hit.tCellY, m_damageDestX, m_damageDestZ);
    }

    if (hit.message == 96 || hit.message == 97) {
        m_colorOfSingleColor = 0xFFFF0000u;
        if (hit.effectId2 == 198) {
            m_colorOfSingleColor = static_cast<u32>(-16503900);
        } else if (hit.effectId2 == 184) {
            m_colorOfSingleColor = static_cast<u32>(-11513776);
        }
    }

    int shownDamage = hit.damage;
    if (hit.message == 94) {
        shownDamage = 0;
    }
    bool negative = false;
    if (shownDamage < 0 && shownDamage != -29999) {
        // Damage number rendering caps the magnitude well below INT_MAX.
        shownDamage = static_cast<int>(std::min(-static_cast<s64>(shownDamage),
            static_cast<s64>((std::numeric_limits<int>::max)())));
        negative = true;
    }

    auto finish = [this]() {
        if (m_willBeDead && m_willBeAttackedList.size() <= 1) {
            SendMsg(this, 12, 0, 0, 0);
        }
    };

    if (shownDamage == 0) {
        // Ref/GameActor.cpp:3975 jumps straight to the dead-check and never
        // launches the hit effects. A missed skill still has to play the
        // projectile/impact that Am_Skill already chose (firebolt's bolts are
        // effect 49 on the target, and the attack-effect table entry is -1).
        // Basic attacks leave sourceSkillId unset and keep the Miss-only path.
        if (hit.sourceSkillId > 0) {
            if (hit.effectId1 >= 0) {
                if (CRagEffect* first = LaunchEffect(hit.effectId1, vector3d{}, 0.0f)) {
                    first->SendMsg(first, 44, 1, 0, 0);
                }
            }
            if (hit.effectId2 == 122) {
                // Same turn as a connecting Sonic Blow hit. Ref only does
                // this when damage is non-zero; a missed combo still has
                // to walk through those facing steps.
                m_roty += 90.0f;
                if (m_roty >= 360.0f) {
                    m_roty -= 360.0f;
                }
            } else if (hit.effectId2 >= 0) {
                if (CRagEffect* second = LaunchEffect(hit.effectId2, vector3d{}, 0.0f)) {
                    second->SendMsg(second, 44, 1, 0, 0);
                }
            }
        }
        if (hit.message == 94) {
            SendMsg(this, 95, 0, 0, 0);
        } else if (attacker) {
            const int attackerJob = attacker->m_job;
            if (attackerJob < 45 || attackerJob >= 4000) {
                attacker->SendMsg(this, 89, static_cast<int>(0xFFFF0000u), 0, 0);
            } else if (g_session.m_aid == m_gid
                && (g_session.IsStatusIconActive(kStatusKyrie) || g_session.IsStatusIconActive(kStatusParrying))) {
                SendMsg(this, 127, 0, 0, 0);
            } else {
                attacker->SendMsg(this, 89, -1, 0, 0);
            }
        }
        finish();
        return;
    }

    m_singleColorStartTick = timeGetTime();
    const char* hitWave = nullptr;
    if (hit.effectId2 != -2) {
        m_isSingleColor = 1;
        // Ref runtime-wave: 0x55EA45 (session hit-wave lookup).
        if (hit.message == 96 || hit.message == 97) {
            hitWave = g_session.GetWeaponHitWaveName(-1);
        } else if (IsPlayerJob(m_job)) {
            hitWave = g_session.GetJobHitWaveName(m_job);
        } else {
            // Ref/GameActor.cpp:4022-4051. Assassins use the low word of
            // the packed weapon pair. Item ids are converted after that.
            int weapon = attacker ? attacker->GetWeapon() : -1;
            if (attacker && (attacker->m_job == 12 || attacker->m_job == 4013 || attacker->m_job == 4035)) {
                weapon = static_cast<unsigned short>(weapon);
            }
            if (weapon > 1000) {
                weapon = g_session.GetWeaponTypeByItemId(weapon);
            }
            hitWave = g_session.GetWeaponHitWaveName(weapon);
        }
        if (hitWave && g_world.m_player) {
            const vector3d& player = g_world.m_player->m_pos;
            PlayWave(hitWave, m_pos.x - player.x, 0.0f, m_pos.z - player.z);
        }
    } else {
        m_isSingleColor = 0;
    }

    DbgLog("[WBA] msg=%d skill=%d effect=%d/%d wave=%s delivery=%u damage=%d level=%d\n",
        hit.message,
        hit.sourceSkillId,
        hit.effectId1,
        hit.effectId2,
        hitWave ? hitWave : "(none)",
        hit.time,
        hit.damage,
        hit.effectLevel);

    if (hit.effectId1 >= 0) {
        if (CRagEffect* first = LaunchEffect(hit.effectId1, vector3d{}, 0.0f)) {
            first->SendMsg(first, 44, 1, 0, 0);
        }
    }
    if (hit.effectId2 == 122) {
        m_roty += 90.0f;
        if (m_roty >= 360.0f) {
            m_roty -= 360.0f;
        }
    } else if (hit.effectId2 >= 0) {
        if (CRagEffect* second = LaunchEffect(hit.effectId2, vector3d{}, 0.0f)) {
            second->SendMsg(second, 44, 1, 0, 0);
            if ((hit.effectId2 == 216 || hit.effectId2 == 217) && attacker) {
                second->SendMsg(second, 14, reinterpret_cast<msgparam_t>(&attacker->m_pos), 0, 0);
            }
        }
    }

    if (negative) {
        if (hit.damage != kSkillDamageNoNumber) {
            SendMsg(this, 88, shownDamage, 114, 0);
        }
    } else {
        switch (hit.message) {
        case 93:
            SendMsg(this, 88, shownDamage, -256, 16);
            SendMsg(this, 92, 0, 0, 0);
            break;
        case 130:
            SendMsg(this, 88, hit.cumulativeDamage, -1, 22);
            SendMsg(this, 132, 0, 0, 0);
            break;
        case 133:
            SendMsg(this, 88, hit.cumulativeDamage, -1, 22);
            break;
        case 111:
            SendMsg(this, 88, shownDamage, -1, 21);
            SendMsg(this, 88, hit.cumulativeDamage, -171, 22);
            break;
        default:
            SendMsg(this, 88, shownDamage, -1, 14);
            break;
        }
    }

    const float speed = hit.attackedSpeedFactor;
    const bool player = IsPlayerJob(m_job);
    if (!negative && m_stateId != kDeathStateId && hit.message != 39
        && (!player || m_stateId != kGameActorAttackStateId)) {
        SetState(kHitReactionStateId);
        if (speed > 1.0f) {
            m_loopCountOfmotionFinish = speed;
        } else {
            m_motionSpeed = player ? speed * m_motionSpeed : speed;
        }
    }
    finish();
}

void CGameActor::StartMoveToCell(int cellX, int cellY, int pathFlag)
{
    CGameMode* gameMode = g_modeMgr.GetCurrentGameMode();
    if (!gameMode || !gameMode->m_world || !gameMode->m_world->m_attr) {
        return;
    }

    int srcX = 0;
    int srcY = 0;
    gameMode->GetServerCoor(m_pos.x, m_pos.z, srcX, srcY);
    m_moveStartTime = g_session.GetServerTime();
    m_moveSrcX = srcX;
    m_moveSrcY = srcY;
    m_moveDestX = cellX;
    m_moveDestY = cellY;
    m_path.Reset();
    m_moveStartPos = m_pos;

    const float worldX = TileToWorldCoordX(gameMode->m_world, cellX);
    const float worldZ = TileToWorldCoordZ(gameMode->m_world, cellY);
    m_moveEndPos.x = worldX;
    m_moveEndPos.z = worldZ;
    m_moveEndPos.y = gameMode->m_world->m_attr->GetHeight(worldX, worldZ);
    m_moveEndTime = m_moveStartTime;

    g_pathFinder.SetMap(gameMode->m_world);
    // Message 19's third argument is the path delay in ms per cell.
    // Snap (MO_BODYRELOCATION) passes 15, so the caster dashes to the cell
    // the ground-skill packet already committed on the server. A zero delay
    // keeps the normal walk speed.
    const bool forcedSlide = pathFlag > 0;
    int speed = pathFlag;
    if (!forcedSlide) {
        if (g_session.m_gid != 0 && m_gid == g_session.m_gid && g_session.m_speed != 0) {
            m_speed = g_session.m_speed;
        }
        speed = static_cast<int>(m_speed != 0 ? m_speed : 150u);
    }
    CPlayer* const localPlayer = gameMode->m_world->m_player;
    const bool isLocalPlayer = localPlayer == this;
    if (g_pathFinder.FindPath(m_moveStartTime, srcX, srcY, 0, 0, cellX, cellY, speed, &m_path)
        && m_path.m_cells.size() >= 2) {
        m_moveEndTime = m_path.m_cells.back().arrivalTime;
        m_isMoving = ro::timer::TickDelta(m_moveEndTime, m_moveStartTime) > 0;
        m_pathStartCell = 0;
        SetState(1);
        if (forcedSlide) {
            m_isNeverAnimation = 0;
            m_isMotionFreezed = 1;
        } else {
            m_isNeverAnimation = 1;
        }
        if (isLocalPlayer) {
            localPlayer->m_preMoveOn = 0;
            localPlayer->m_isWaitingMoveAck = 0;
            g_session.SetPlayerPosDir(cellX, cellY, g_session.m_playerDir);
        }
        return;
    }

    // The server already moved this unit before the poseffect. If the local
    // pathfinder cannot trace that cell, still place the caster there.
    if (forcedSlide && isLocalPlayer) {
        m_pos = m_moveEndPos;
        m_isMoving = 0;
        m_path.Reset();
        m_pathStartCell = -1;
        localPlayer->m_preMoveOn = 0;
        localPlayer->m_isWaitingMoveAck = 0;
        g_session.SetPlayerPosDir(cellX, cellY, g_session.m_playerDir);
    }
    SetState(0);
}

void CGameActor::QueueWillBeAttacked(const WBA& hitInfo)
{
    m_willBeAttackedList.push_back(hitInfo);
}

void CGameActor::SetModifyFactorOfmotionSpeed(int attackMT)
{
    if (attackMT <= 0) {
        attackMT = 1440;
    }
    if (attackMT > kMaxAttackMotionTime) {
        attackMT = kMaxAttackMotionTime;
    }

    const float factor = static_cast<float>(attackMT) * kAttackMotionFactor;
    m_modifyFactorOfmotionSpeed = factor;
    m_modifyFactorOfmotionSpeed2 = factor;
}

int CGameActor::GetAttackMotion()
{
    CActRes* actRes = ResolveRuntimeActorActRes(this);
    if (!actRes) {
        return 0;
    }

    const int motionCount = actRes->GetMotionCount(m_curAction);
    for (int motionIndex = 0; motionIndex < motionCount; ++motionIndex) {
        const CMotion* motion = actRes->GetMotion(m_curAction, motionIndex);
        if (!motion || motion->eventId < 0) {
            continue;
        }

        const char* eventName = actRes->GetEventName(motion->eventId);
        if (eventName && std::strcmp(eventName, "atk") == 0) {
            return motionIndex;
        }
    }

    return motionCount > 1 ? motionCount - 2 : 0;
}

void CGameActor::RegisterPos() {
    // Ref/GameActor.cpp:2596. Message 12 stores the cell. The actor also has
    // to stay in the world list; that part is not in Ref because the original
    // inserts actors when they are created.
    g_world.RegisterActor(this);
    if (m_gid == 0) {
        return;
    }
    if (CGameMode* mode = g_modeMgr.GetCurrentGameMode()) {
        int serverX = 0;
        int serverY = 0;
        mode->GetServerCoor(m_pos.x, m_pos.z, serverX, serverY);
        mode->m_actorPosList[m_gid] = CellPos{ serverX, serverY };
    }
}

void CGameActor::UnRegisterPos() {
    // Ref/GameActor.cpp:6039. Message 13 erases the cell only. It does not
    // remove the actor from the world, so a death or walk pose keeps drawing.
    if (m_gid == 0) {
        return;
    }
    if (CGameMode* mode = g_modeMgr.GetCurrentGameMode()) {
        mode->m_actorPosList.erase(m_gid);
    }
}

void CGameActor::DeleteMatchingEffect(CMsgEffect* effect)
{
    if (!effect) {
        return;
    }

    if (m_birdEffect == effect) {
        m_birdEffect = nullptr;
    }
    if (m_iceEffect == effect) {
        m_iceEffect = nullptr;
    }
    if (m_curseEffect == effect) {
        m_curseEffect = nullptr;
    }
    if (m_sleepEffect == effect) {
        m_sleepEffect = nullptr;
    }
    if (m_stunEffect == effect) {
        m_stunEffect = nullptr;
    }
    if (m_silenceEffect == effect) {
        m_silenceEffect = nullptr;
    }
    if (m_angelusEffect == effect) {
        m_angelusEffect = nullptr;
    }
    if (m_cartEffect == effect) {
        DbgLog("[CartEffect] detach gid=%u effect=%p removedFromOwner=%d disappear=%d\n",
            static_cast<unsigned int>(m_gid),
            static_cast<void*>(effect),
            effect->m_removedFromOwner,
            effect->m_isDisappear);
        m_cartEffect = nullptr;
    }
    if (m_lastDamageNumberEffect == effect) {
        m_lastDamageNumberEffect = nullptr;
    }
    if (m_chatProhibitEffect == effect) {
        m_chatProhibitEffect = nullptr;
    }
    if (m_pkEffect == effect) {
        m_pkEffect = nullptr;
    }
    if (m_crusisEffect == effect) {
        m_crusisEffect = nullptr;
    }
    if (m_cursorEffect == effect) {
        m_cursorEffect = nullptr;
    }

    const auto it = std::find(m_msgEffectList.begin(), m_msgEffectList.end(), effect);
    if (it != m_msgEffectList.end()) {
        m_msgEffectList.erase(it);
    }
}

void CGameActor::DeleteTotalNumber(int kind)
{
    std::vector<CMsgEffect*> matchingEffects;
    for (CMsgEffect* effect : m_msgEffectList) {
        if (!effect || effect->m_msgEffectType != kind) {
            continue;
        }
        matchingEffects.push_back(effect);
    }

    for (CMsgEffect* effect : matchingEffects) {
        DetachOwnedMsgEffect(*this, effect);
    }
}

namespace {

void ReleaseItemBillboardTexture(CItem& item)
{
    if (item.m_billboardTextureOwned && item.m_billboardTexture) {
        delete item.m_billboardTexture;
    }
    item.m_billboardTexture = nullptr;
    item.m_billboardTextureOwned = 0;
}

float DotVec3Item(const vector3d& a, const vector3d& b)
{
    return a.x * b.x + a.y * b.y + a.z * b.z;
}

vector3d NormalizeVec3Item(const vector3d& value)
{
    const float lengthSq = DotVec3Item(value, value);
    if (lengthSq <= 1.0e-12f) {
        return vector3d{ 0.0f, 1.0f, 0.0f };
    }

    const float invLength = 1.0f / std::sqrt(lengthSq);
    return vector3d{ value.x * invLength, value.y * invLength, value.z * invLength };
}

vector3d ScaleVec3Item(const vector3d& value, float scale)
{
    return vector3d{ value.x * scale, value.y * scale, value.z * scale };
}

vector3d AddVec3Item(const vector3d& a, const vector3d& b)
{
    return vector3d{ a.x + b.x, a.y + b.y, a.z + b.z };
}

bool ProjectItemPoint(const matrix& viewMatrix, const vector3d& point, tlvertex3d* outVertex)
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
    if (!std::isfinite(clipZ) || clipZ <= kItemProjectSubmitNearPlane) {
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

    outVertex->x = g_renderer.m_xoffset + projectedX * g_renderer.m_hpc * oow;
    outVertex->y = g_renderer.m_yoffset + projectedY * g_renderer.m_vpc * oow;
    const float depth = (1500.0f / (1500.0f - kItemProjectNearPlane)) * ((1.0f / oow) - kItemProjectNearPlane) * oow;
    if (!std::isfinite(outVertex->x) || !std::isfinite(outVertex->y) || !std::isfinite(depth)) {
        return false;
    }

    outVertex->z = (std::min)(1.0f, (std::max)(0.0f, depth));
    outVertex->oow = oow;
    outVertex->specular = 0xFF000000u;
    return true;
}

bool ResolveItemSpritePaths(const std::string& resourceName, std::string* outActName, std::string* outSprName)
{
    if (outActName) {
        outActName->clear();
    }
    if (outSprName) {
        outSprName->clear();
    }
    if (resourceName.empty()) {
        return false;
    }

    const char* const roots[] = {
        kLegacyItemSpriteRoot,
        "sprite\\\xBE\xC6\xC0\xCC\xC5\xDB\\",
        "data\\sprite\\item\\",
        "sprite\\item\\",
        "data\\sprite\\items\\",
        "sprite\\items\\",
        nullptr
    };

    for (int index = 0; roots[index]; ++index) {
        const std::string actPath = std::string(roots[index]) + resourceName + ".act";
        const std::string sprPath = std::string(roots[index]) + resourceName + ".spr";
        if (g_resMgr.IsExist(actPath.c_str()) && g_resMgr.IsExist(sprPath.c_str())) {
            if (outActName) {
                *outActName = actPath;
            }
            if (outSprName) {
                *outSprName = sprPath;
            }
            return true;
        }
    }

    return false;
}

// -1 means invalidated. Missing sprites share one static billboard.
constexpr int kMissingItemMotion = -2;

bool HasMissingItemSprite(const CItem& item)
{
    return item.m_cachedBillboardMotion == kMissingItemMotion
        && item.m_resourceGeneration == g_resMgr.UnloadGeneration()
        && item.m_resolvedName == item.m_resourceName;
}

bool ResolveItemResources(CItem& item)
{
    if (HasMissingItemSprite(item)) return false;
    if (item.m_resourceGeneration == g_resMgr.UnloadGeneration()
        && !item.m_resolvedName.empty() && item.m_resolvedName == item.m_resourceName
        && item.m_actRes && item.m_sprRes) {
        // Preserve the resource manager's normal cache-hit timestamps.
        item.m_actRes->m_timeStamp = GetTickCount();
        item.m_sprRes->m_timeStamp = GetTickCount();
        return true;
    }
    item.m_resolvedName.clear();
    if (!item.m_resourceName.empty()) {
        std::string actPath;
        std::string sprPath;
        if (ResolveItemSpritePaths(item.m_resourceName, &actPath, &sprPath)) {
            item.m_actRes = g_resMgr.GetAs<CActRes>(actPath.c_str());
            item.m_sprRes = g_resMgr.GetAs<CSprRes>(sprPath.c_str());
        } else {
            item.m_actRes = nullptr;
            item.m_sprRes = nullptr;
        }
    } else {
        item.m_actRes = nullptr;
        item.m_sprRes = nullptr;
    }

    if (item.m_actRes && item.m_sprRes) {
        item.m_resolvedName = item.m_resourceName;
        item.m_resourceGeneration = g_resMgr.UnloadGeneration();
        return true;
    }

    static std::map<std::string, bool> loggedMissingItems;
    const std::string key = item.m_resourceName.empty()
        ? std::string("item:") + std::to_string(item.m_itemId)
        : item.m_resourceName;
    if (loggedMissingItems.insert(std::make_pair(key, true)).second) {
        DbgError("[Item] missing floor item resources itemId=%u resource='%s'\n",
            static_cast<unsigned int>(item.m_itemId),
            item.m_resourceName.c_str());
    }
    return false;
}

bool EnsureItemBillboardTexture(CItem& item)
{
    if (!item.m_itemId) return false;

    const bool isVulkanBackend = GetRenderDevice().GetBackendType() == RenderBackendType::Vulkan;
    const int motionCount = ResolveItemResources(item) ? item.m_actRes->GetMotionCount(0) : 0;
    int motion = item.m_curMotion;
    if (motion < 0 || motion >= motionCount) motion = 0;
    const CMotion* spriteMotion = motionCount > 0 ? item.m_actRes->GetMotion(0, motion) : nullptr;
    if (!spriteMotion && motion != 0) {
        motion = 0;
        spriteMotion = item.m_actRes->GetMotion(0, motion);
    }
    if (!spriteMotion) {
        motion = kMissingItemMotion;
        item.m_resourceGeneration = g_resMgr.UnloadGeneration();
        item.m_resolvedName = item.m_resourceName;
    }

    if (item.m_billboardTexture && item.m_cachedBillboardMotion == motion) {
        return true;
    }

    const auto sharedKey = spriteMotion
        ? SharedItemBillboardKey{ item.m_itemId, item.m_identified, motion }
        : SharedItemBillboardKey{ 0, 0, kMissingItemMotion };
    if (isVulkanBackend) {
        const auto& sharedCache = GetSharedItemBillboardCache();
        const auto sharedIt = sharedCache.find(sharedKey);
        if (sharedIt != sharedCache.end() && sharedIt->second.texture) {
            if (item.m_billboardTexture != sharedIt->second.texture) {
                ReleaseItemBillboardTexture(item);
            }
            item.m_billboardTexture = sharedIt->second.texture;
            item.m_billboardTextureOwned = 0;
            item.m_billboardTextureWidth = sharedIt->second.width;
            item.m_billboardTextureHeight = sharedIt->second.height;
            item.m_billboardAnchorX = sharedIt->second.anchorX;
            item.m_billboardAnchorY = sharedIt->second.anchorY;
            item.m_billboardOpaqueBounds = sharedIt->second.opaqueBounds;
            item.m_cachedBillboardMotion = motion;
            return true;
        }
    }

    BillboardComposeSurface composeSurface(kItemBillboardComposeWidth, kItemBillboardComposeHeight);
    if (spriteMotion) {
        composeSurface.BltSprite(kItemBillboardAnchorX, kItemBillboardAnchorY,
            item.m_sprRes, spriteMotion, item.m_sprRes->m_pal);
    } else {
        // Keep normal projection, drop animation and mouse picking for unknown items.
        const auto* icon = ro::item::MissingItemIconPixels();
        if (!icon) {
            ReleaseItemBillboardTexture(item);
            item.m_cachedBillboardMotion = -1;
            return false;
        }
        constexpr int size = ro::item::MissingItemSize;
        constexpr int left = kItemBillboardAnchorX - size / 2;
        constexpr int top = kItemBillboardAnchorY - size;
        for (int y = 0; y < size; ++y) {
            std::copy_n(icon + y * size, size,
                composeSurface.GetImageData() + (top + y) * kItemBillboardComposeWidth + left);
        }
    }

    tagRECT opaqueBounds{};
    if (!FindOpaqueBounds(composeSurface.GetImageData(),
            static_cast<int>(composeSurface.GetWidth()),
            static_cast<int>(composeSurface.GetHeight()),
            &opaqueBounds)) {
        ReleaseItemBillboardTexture(item);
        item.m_cachedBillboardMotion = -1;
        return false;
    }

    // The PNG decoder already returns straight alpha.
    auto* pixels = spriteMotion ? composeSurface.PrepareUpload(opaqueBounds) : composeSurface.GetImageData();

    if (!item.m_billboardTexture
        || !item.m_billboardTextureOwned
        || item.m_billboardTextureWidth != kItemBillboardComposeWidth
        || item.m_billboardTextureHeight != kItemBillboardComposeHeight) {
        ReleaseItemBillboardTexture(item);
        item.m_billboardTexture = new CTexture();
        if (!item.m_billboardTexture) {
            return false;
        }
        if (!item.m_billboardTexture->Create(kItemBillboardComposeWidth, kItemBillboardComposeHeight, PF_A8R8G8B8)) {
            ReleaseItemBillboardTexture(item);
            return false;
        }
        SetTextureDebugName(item.m_billboardTexture, "__item_billboard__");
        item.m_billboardTextureOwned = 1;
        item.m_billboardTextureWidth = kItemBillboardComposeWidth;
        item.m_billboardTextureHeight = kItemBillboardComposeHeight;
    }

    item.m_billboardTexture->Update(0,
        0,
        kItemBillboardComposeWidth,
        kItemBillboardComposeHeight,
        pixels,
        true,
        kItemBillboardComposeWidth * static_cast<int>(sizeof(unsigned int)));
    item.m_billboardAnchorX = kItemBillboardAnchorX;
    item.m_billboardAnchorY = kItemBillboardAnchorY;
    item.m_billboardOpaqueBounds = opaqueBounds;
    item.m_cachedBillboardMotion = motion;

    if (isVulkanBackend && item.m_billboardTexture) {
        SharedItemBillboardValue value{};
        value.texture = item.m_billboardTexture;
        value.opaqueBounds = opaqueBounds;
        value.width = item.m_billboardTextureWidth;
        value.height = item.m_billboardTextureHeight;
        value.anchorX = item.m_billboardAnchorX;
        value.anchorY = item.m_billboardAnchorY;
        GetSharedItemBillboardCache()[sharedKey] = value;
        item.m_billboardTextureOwned = 0;
    }

    return true;
}

} // namespace

void CItem::StageGroundSpriteFiles() const
{
    if (HasMissingItemSprite(*this)) return;
    if (m_resourceGeneration != g_resMgr.UnloadGeneration() || !m_actRes || !m_sprRes ||
        m_resolvedName != m_resourceName)
        StageGroundItemFiles(m_resourceName);
}

void StageGroundItemFiles(const std::string& resourceName)
{
    // Stage only the preferred loose pair. ResolveItemSpritePaths still
    // selects the actual root, including alternate names and archive fallback.
    if (resourceName.empty() || resourceName.find_first_of("\\/:") != std::string::npos) return;
    const std::string stem = kLegacyItemSpriteRoot + resourceName;
    StageSpritePair(stem + ".act", stem + ".spr");
}

bool CItem::EnsureBillboardTexture()
{
    return EnsureItemBillboardTexture(*this);
}

CItem::CItem()
    : m_aid(0)
    , m_itemId(0)
    , m_amount(0)
    , m_tileX(0)
    , m_tileY(0)
    , m_identified(0)
    , m_subX(0)
    , m_subY(0)
    , m_isJumping(0)
    , m_dropStartTick(0)
    , m_dropHeightOffset(0.0f)
    , m_billboardTexture(nullptr)
    , m_billboardTextureOwned(0)
    , m_billboardTextureWidth(0)
    , m_billboardTextureHeight(0)
    , m_billboardAnchorX(kItemBillboardAnchorX)
    , m_billboardAnchorY(kItemBillboardAnchorY)
    , m_cachedBillboardMotion(-1)
{
    m_colorOfSingleColor = 0xFFFFFF00u; // Ref CItem::OnInit (-256).
    m_billboardOpaqueBounds.left = 0;
    m_billboardOpaqueBounds.top = 0;
    m_billboardOpaqueBounds.right = 0;
    m_billboardOpaqueBounds.bottom = 0;
    m_isVisible = 1;
    m_isVisibleBody = 1;
    m_shouldAddPickInfo = 1;
    m_motionSpeed = 1.0f;
    m_modifyFactorOfmotionSpeed = 1.0f;
    m_modifyFactorOfmotionSpeed2 = 1.0f;
    m_baseAction = 0;
    m_curAction = 0;
    m_curMotion = 0;
    m_oldBaseAction = 0;
    m_oldMotion = 0;
    m_stateStartTick = timeGetTime();
    m_pos = vector3d{ 0.0f, 0.0f, 0.0f };
}

CItem::~CItem()
{
    ReleaseItemBillboardTexture(*this);
}

u8 CItem::OnProcess()
{
    // HighPriest.exe.c CItem::OnProcess (0x5ce5e0), Ref/Item.cpp:63.
    const u32 now = timeGetTime();
    const double ticks = static_cast<double>(now - m_stateStartTick) * 0.041666668;
    m_isSingleColor = static_cast<int>(static_cast<long long>(ticks)) % 92 >= 90;
    if (m_isJumping) {
        // The original uses 24 ms units and world Y increases toward the ground.
        const double elapsed = static_cast<double>(now - m_dropStartTick) * 0.041666668f;
        const double heightOffset = (elapsed * 0.083f - 0.6f) * elapsed - 15.0f;
        m_dropHeightOffset = static_cast<float>(std::min(heightOffset, 0.0));
        m_isJumping = heightOffset < 0.0;
    }

    if (ResolveItemResources(*this)) {
        ProcessMotion();
    } else {
        m_curMotion = 0;
    }

    return 1;
}

vector3d CItem::GetBillboardPosition() const
{
    vector3d base = m_pos;
    if (g_world.m_attr) {
        base.y = g_world.m_attr->GetHeight(base.x, base.z);
    }
    base.y += m_dropHeightOffset;
    return base;
}

void CItem::Render(matrix* viewMatrix)
{
    if (!viewMatrix || !m_isVisible || !EnsureBillboardTexture()) {
        return;
    }

    const vector3d base = GetBillboardPosition();

    tlvertex3d projectedBase{};
    if (!ProjectItemPoint(*viewMatrix, base, &projectedBase)) {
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
    face->tex = m_billboardTexture;
    face->mtPreset = kSpriteTextureMode;
    face->cullMode = D3DCULL_NONE;
    face->srcAlphaMode = D3DBLEND_SRCALPHA;
    face->destAlphaMode = D3DBLEND_INVSRCALPHA;
    face->alphaSortKey = projectedBase.oow;

    const float itemScale = ro::item::GroundItemScale(g_renderer.m_hpc, projectedBase.oow);
    const float scaledAnchorX = static_cast<float>(m_billboardAnchorX) * itemScale;
    const float scaledAnchorY = static_cast<float>(m_billboardAnchorY) * itemScale;
    const float scaledWidth = static_cast<float>(m_billboardTextureWidth) * itemScale;
    const float scaledHeight = static_cast<float>(m_billboardTextureHeight) * itemScale;
    const float left = projectedBase.x - scaledAnchorX;
    const float top = projectedBase.y - scaledAnchorY;
    const float right = left + scaledWidth;
    const float bottom = top + scaledHeight;

    face->m_verts[0].x = left;
    face->m_verts[0].y = top;
    face->m_verts[1].x = right;
    face->m_verts[1].y = top;
    face->m_verts[2].x = left;
    face->m_verts[2].y = bottom;
    face->m_verts[3].x = right;
    face->m_verts[3].y = bottom;

    float lightRed = 1.0f;
    float lightGreen = 1.0f;
    float lightBlue = 1.0f;
    if (g_world.m_ground) {
        g_world.m_ground->GetActorLightIntensity(m_pos.x, m_pos.z, lightRed, lightGreen, lightBlue);
    }
    // Ref CRenderObject::RenderBody tests the item color as a sentinel.
    // The enabled branch actually submits -65536 (red) to RenderSprite.
    const u32 itemColor = m_isSingleColor
        ? ro::actor::ResolveBillboardColor(255, 255, 255, 255, 255, true, m_colorOfSingleColor)
        : ro::actor::ApplyLightIntensity(0xFFFFFFFFu, lightRed, lightGreen, lightBlue);
    for (int index = 0; index < 4; ++index) {
        face->m_verts[index].z = (std::max)(0.0f, projectedBase.z - kItemBillboardDepthBias);
        face->m_verts[index].oow = projectedBase.oow;
        face->m_verts[index].color = itemColor;
        face->m_verts[index].specular = 0xFF000000u;
    }

    const float maxU = (m_billboardTexture->m_w > 0 && m_billboardTexture->m_surfaceUpdateWidth > 0)
        ? static_cast<float>(m_billboardTexture->m_surfaceUpdateWidth) / static_cast<float>(m_billboardTexture->m_w)
        : 1.0f;
    const float maxV = (m_billboardTexture->m_h > 0 && m_billboardTexture->m_surfaceUpdateHeight > 0)
        ? static_cast<float>(m_billboardTexture->m_surfaceUpdateHeight) / static_cast<float>(m_billboardTexture->m_h)
        : 1.0f;
    face->m_verts[0].tu = 0.0f;
    face->m_verts[0].tv = 0.0f;
    face->m_verts[1].tu = maxU;
    face->m_verts[1].tv = 0.0f;
    face->m_verts[2].tu = 0.0f;
    face->m_verts[2].tv = maxV;
    face->m_verts[3].tu = maxU;
    face->m_verts[3].tv = maxV;
    g_renderer.AddRP(face, 1);
}

int CItem::Get8Dir(float rot)
{
    (void)rot;
    return 0;
}

void CItem::InvalidateBillboard()
{
    m_projection.valid = false;
    m_resolvedName.clear();
    m_cachedBillboardMotion = -1;
}

void CItem::TriggerDropAnimation()
{
    m_isJumping = 1;
    m_dropStartTick = timeGetTime();
    m_dropHeightOffset = -15.0f;
}

CPc::CPc()
    : m_honor(0)
    , m_virtue(0)
    , m_headDir(0)
    , m_head(0)
    , m_headPalette(0)
    , m_weapon(0)
    , m_accessory(0)
    , m_accessory2(0)
    , m_accessory3(0)
    , m_shield(0)
    , m_shoe(0)
    , m_shoe_count(0)
    , m_renderWithoutLayer(0)
    , m_gage(nullptr)
    , m_pk_rank(0)
    , m_pk_total(0)
    , m_billboardTexture(nullptr)
    , m_billboardTextureOwned(0)
    , m_billboardTextureWidth(0)
    , m_billboardTextureHeight(0)
    , m_billboardAnchorX(kPlayerBillboardAnchorX)
    , m_billboardAnchorY(kPlayerBillboardAnchorY)
    , m_cachedBillboardBodyAction(-1)
    , m_cachedBillboardHeadMotion(-1)
    , m_cachedBillboardJob(-1)
    , m_cachedBillboardHead(-1)
    , m_cachedBillboardSex(-1)
    , m_cachedBillboardBodyPalette(-1)
    , m_cachedBillboardHeadPalette(-1)
    , m_cachedBillboardWeapon(-1)
    , m_cachedBillboardShield(-1)
    , m_cachedNonPcResourceJob(-1)
    , m_cachedNonPcActRes(nullptr)
    , m_cachedNonPcSprRes(nullptr)
{
    m_billboardOpaqueBounds.left = 0;
    m_billboardOpaqueBounds.top = 0;
    m_billboardOpaqueBounds.right = 0;
    m_billboardOpaqueBounds.bottom = 0;
    m_sprRes = nullptr;
    m_actRes = nullptr;
    m_motionSpeed = 1.0f;
    m_modifyFactorOfmotionSpeed = 1.0f;
    m_modifyFactorOfmotionSpeed2 = 1.0f;
    m_attackMotion = -1.0f;
    m_isSitting = 0;
    m_curAction = 0;
    m_baseAction = 0;
    m_curMotion = 0;
    m_oldBaseAction = 0;
    m_oldMotion = 0;
    m_isPlayHitWave = 0;
    m_hitWaveName[0] = '\0';
}

CPc::~CPc()
{
    if (m_gage) {
        g_windowMgr.DeleteWindow(m_gage);
        m_gage = nullptr;
    }

    ReleaseActorBillboardTexture(*this);
}

CBlurPC::CBlurPC(CPc* source)
{
    if (source == nullptr) {
        return;
    }
    m_isVisible = 1;
    m_isVisibleBody = 1;
    m_shadowOn = 0;
    m_stateStartTick = timeGetTime();
    m_pos = source->m_pos;
    m_roty = source->m_roty;
    m_lastPixelRatio = source->m_lastPixelRatio;
    m_sprShift = source->m_sprShift;
    m_zoom = source->m_zoom;
    m_baseAction = source->m_baseAction;
    m_curAction = source->m_curAction;
    m_curMotion = source->m_curMotion;
    m_isMotionFreezed = source->m_isMotionFreezed || source->m_castFreezeEndTick.has_value();
    m_oldBaseAction = source->m_oldBaseAction;
    m_oldMotion = source->m_oldMotion;
    m_alwaysTopLayer = source->m_alwaysTopLayer;
    m_offsetOow = source->m_offsetOow;
    m_isLieOnGround = source->m_isLieOnGround;
    m_isSingleColor = source->m_isSingleColor;
    m_sprAngle = source->m_sprAngle;
    m_bodyPalette = source->m_bodyPalette;
    m_bodyPaletteName = source->m_bodyPaletteName;
    m_headPalette = source->m_headPalette;
    m_effectState = source->m_effectState;
    m_headPaletteName = source->m_headPaletteName;
    m_imfName = source->m_imfName;
    m_gid = source->m_gid;
    m_gdid = source->m_gdid;
    m_sex = source->m_sex;
    m_job = source->m_job;
    m_isPc = source->m_isPc;
    m_isMoving = source->m_isMoving;
    m_isSitting = source->m_isSitting;
    m_colorOfSingleColor = source->m_colorOfSingleColor;
    m_singleColorStartTick = source->m_singleColorStartTick;
    m_isSprArgbFixed = source->m_isSprArgbFixed;
    m_headDir = source->m_headDir;
    m_head = source->m_head;
    m_weapon = source->m_weapon;
    m_accessory = source->m_accessory;
    m_accessory2 = source->m_accessory2;
    m_accessory3 = source->m_accessory3;
    m_shield = source->m_shield;
    m_shoe = source->m_shoe;
    m_sprResList = source->m_sprResList;
    m_actResList = source->m_actResList;
}

u8 CBlurPC::OnProcess()
{
    if (m_u28.m_sprArgb < m_alphaDelta) {
        return 0;
    }
    m_u28.m_sprArgb -= m_alphaDelta;
    return 1;
}

void CBlurPC::Render(matrix*)
{
    m_renderEligible = false;
    if ((m_effectState & (0x0004 | 0x0040 | 0x0002)) != 0) {
        return;
    }
    rand();
    rand();
    rand();
    rand();
    if (!m_isVisible || (g_serviceType == ServiceTaiwan && IsGravityAid(m_gid) && m_gid != g_session.m_aid)) {
        return;
    }
    m_renderEligible = m_isVisibleBody != 0;
}

void CBlurPC::SendMsg(CGameObject* src, int msg, msgparam_t par1, msgparam_t par2, msgparam_t par3)
{
    switch (msg) {
    case 0:
        SetArgb(180, static_cast<int>(par1), static_cast<int>(par2), static_cast<int>(par3));
        m_alphaDelta = 0x08000000u;
        break;
    case 1:
        m_u28.m_sprArgb &= (static_cast<u32>(par1) << 24) + 0x00FFFFFFu;
        m_alphaDelta = static_cast<u32>(par2) << 24;
        break;
    case 2:
        m_motionY = static_cast<float>(par1);
        break;
    case 3:
        m_isMotionFreezed = 1;
        break;
    default:
        CPc::SendMsg(src, msg, par1, par2, par3);
        break;
    }
}

void CPc::SetState(int state)
{
    if (m_isPc == 0) {
        CGameActor::SetState(state);
        InvalidateBillboard();
        return;
    }

    const int previousState = m_stateId;
    if (previousState == kDeathStateId || m_isTrickDead || state == -1) {
        return;
    }

    if (previousState == kHitReactionStateId) {
        m_pos.x = m_damageDestX;
        m_pos.z = m_damageDestZ;
    }

    // Casting while the walk clip is still running used to leave m_isMoving
    // set. The billboard then kept the walk frame, and the skill pose was
    // dropped a moment later. Leave the move state and a pending click-move
    // before any attack or skill pose starts.
    if (state != 0 && state != kMoveStateId && !(state == 7 && previousState == 6)) {
        m_isMoving = 0;
        m_path.Reset();
        m_pathStartCell = -1;
        m_isNeverAnimation = 0;
        if (m_bodyState != 1 && m_bodyState != 2) {
            m_isMotionFreezed = 0;
        }
        if (CPlayer* player = dynamic_cast<CPlayer*>(this)) {
            player->m_preMoveOn = 0;
        }
    }

    switch (state) {
    case 0:
        m_isSitting = 0;
        CGameActor::SetState(0);
        m_curMotion = m_headDir;
        if (previousState == kHitReactionStateId
            || previousState == kAttackStateId
            || m_pkState
            || previousState == kGameActorCastingStateId) {
            SetAction(32, 4, 0);
        }
        break;
    case kMoveStateId:
        m_isSitting = 0;
        m_isCounter = 0;
        if (m_bodyState != 1 && m_bodyState != 2) {
            m_isMotionFreezed = 0;
        }
        m_headDir = 0;
        CGameActor::SetState(kMoveStateId);
        break;
    case kAttackStateId: {
        m_isCounter = 0;
        if (m_bodyState != 1 && m_bodyState != 2) {
            m_isMotionFreezed = 0;
        }
        SendMsg(this, 83, 0, 0, 0);

        bool secondAttack = ResolvePcAttackAction(*this) == 88;
        if (m_job >= 4046 && m_job <= 4048) {
            if (std::rand() % 10 < 7) {
                secondAttack = true;
                CGameActor::SetState(kSecondAttackStateId);
            } else {
                secondAttack = false;
                CGameActor::SetState(kAttackStateId);
            }
        } else {
            CGameActor::SetState(secondAttack ? kSecondAttackStateId : kAttackStateId);
        }

        m_attackMotion = ResolvePcAttackMotionTiming(*this, secondAttack);
        int weaponType = m_weapon;
        if (weaponType > 31) {
            weaponType = g_session.GetWeaponTypeByItemId(weaponType);
        }
        if (weaponType == 11) {
            const float hideTime = m_attackMotion * m_motionSpeed;
            if (CGameMode* gameMode = g_modeMgr.GetCurrentGameMode()) {
                gameMode->MakeArrowEffect(m_pos, m_targetGid, hideTime, 0);
            }
            if (m_motionSpeed != 0.0f) {
                m_attackMotion = 8.0f / m_motionSpeed + m_attackMotion;
            }
        }
        break;
    }
    case 6:
        // Ref/Pc.cpp:5790. Action 16 motions 0..2 are the seated head poses,
        // held because the motion is marked finished. m_isSitting keeps the
        // billboard on that band after the one-shot timer expires.
        m_isSitting = 1;
        RegisterPos();
        SetAction(16, 4, 1);
        m_isMotionFinished = 1;
        m_curMotion = m_headDir;
        break;
    case 7: {
        if (previousState == 6) {
            return;
        }

        const bool standardAction32 = m_job == 19 || m_job == 20 || m_job == 14
            || m_job == 4042 || m_job == 4043 || m_job == 4037;
        const bool genderedSkillJob = m_job == 15 || m_job == 4016 || m_job == 4038;
        const bool forceAction96 = m_job == 4020 || m_job == 4021 || m_job == 4015
            || (genderedSkillJob && m_sex != 0);
        const bool action32 = standardAction32
            || (genderedSkillJob && m_sex == 0)
            || (m_job >= 4046 && m_job <= 4048);

        if (forceAction96) {
            SetAction(96, 6, 1);
            m_forceAnimSpeed = 4;
            SetForceAnimation(96, 0, 0, 96, 0, 1, 0x190u, 0);
        } else if (action32) {
            SetAction(32, 6, 1);
        } else if (m_job == 25) {
            SetAction(96, 6, 1);
            m_forceAnimSpeed = 4;
            SetForceAnimation(96, 2, 5, 96, 5, 1, 0x3E8u, 0);
        } else if (m_job == 24) {
            SetAction(32, 6, 1);
            m_forceAnimSpeed = 4;
            SetForceAnimation(96, 0, 3, 96, 3, 1, 0x3E8u, 0);
        } else {
            SetAction(96, 6, 1);
        }
        m_attackMotion = 6.0f;
        break;
    }
    case 8:
        RegisterPos();
        SetAction(96, 6, 1);
        m_isMotionFinished = 1;
        break;
    case kSecondAttackStateId: {
        m_isCounter = 0;
        if (m_bodyState != 1 && m_bodyState != 2) {
            m_isMotionFreezed = 0;
        }
        SendMsg(this, 83, 0, 0, 0);

        const bool secondAttack = ResolvePcAttackAction(*this) == 88;
        CGameActor::SetState(secondAttack ? kSecondAttackStateId : kAttackStateId);
        m_attackMotion = ResolvePcAttackMotionTiming(*this, secondAttack);
        if (m_weapon == 14 || m_weapon == 13) {
            const float hideTime = m_attackMotion * m_motionSpeed;
            if (CGameMode* gameMode = g_modeMgr.GetCurrentGameMode()) {
                gameMode->MakeArrowEffect(m_pos, m_targetGid, hideTime, 0);
            }
            if (m_motionSpeed != 0.0f) {
                m_attackMotion = 8.0f / m_motionSpeed + m_attackMotion;
            }
        }
        break;
    }
    default:
        CGameActor::SetState(state);
        InvalidateBillboard();
        return;
    }

    m_curAction = m_baseAction + Get8Dir(m_roty);
    m_stateId = state;
    m_stateStartTick = timeGetTime();
    InvalidateBillboard();
}

void CPc::SetModifyFactorOfmotionSpeed(int attackMT)
{
    if (m_isPc == 0) {
        CGameActor::SetModifyFactorOfmotionSpeed(attackMT);
        return;
    }

    if (attackMT <= 0) {
        attackMT = 1440;
    }

    int weapon = m_weapon;
    if (weapon > 31) {
        weapon = g_session.GetWeaponTypeByItemId(weapon);
    }
    // Bows keep the server attack motion. Every other weapon is capped.
    if (weapon != 11 && attackMT > kMaxAttackMotionTime) {
        attackMT = kMaxAttackMotionTime;
    }

    m_modifyFactorOfmotionSpeed = static_cast<float>(attackMT) * kAttackMotionFactor;
    m_modifyFactorOfmotionSpeed2 = m_modifyFactorOfmotionSpeed;
}

void CPc::ReplaceNpcClass(int job)
{
    if (Gr2MonsterModel(m_job)) {
        ReleaseGr2Monster(m_gid);
    }

    // The old ACT/SPR pointers are borrowed. A pet accessory ACT holds a
    // separate lock and overrides the job ACT until the appearance changes.
    if (m_petAccessoryActRes) {
        m_petAccessoryActRes->Unlock();
        m_petAccessoryActRes = nullptr;
    }
    m_petAccessoryActName.clear();
    m_actRes = nullptr;
    m_sprRes = nullptr;
    m_cachedNonPcResourceJob = -1;
    m_cachedNonPcActRes = nullptr;
    m_cachedNonPcSprRes = nullptr;

    m_job = job;
    m_sex = 0;
    m_bodyPalette = 0;
    ReleaseActorBillboardTexture(*this);
    m_billboardTextureWidth = 0;
    m_billboardTextureHeight = 0;
    m_billboardAnchorX = 0;
    m_billboardAnchorY = 0;
    m_billboardOpaqueBounds = {};
    InvalidateBillboard();
}

void CPc::InvalidateBillboard()
{
    for (CTexture*& texture : m_lightLayerTextures) {
        delete texture;
        texture = nullptr;
    }
    std::fill(std::begin(m_lightLayerBounds), std::end(m_lightLayerBounds), tagRECT{});
    m_cachedLightMask = 0;
    m_lightLayerWidth = 0;
    m_lightLayerHeight = 0;
    m_lightLayerBodyAction = -1;
    m_lightLayerHeadMotion = -1;
    m_cachedBillboardBodyAction = -1;
    m_cachedBillboardHeadMotion = -1;
    m_cachedBillboardJob = -1;
    m_cachedBillboardHead = -1;
    m_cachedBillboardSex = -1;
    m_cachedBillboardBodyPalette = -1;
    m_cachedBillboardHeadPalette = -1;
    m_cachedBillboardWeapon = -1;
    m_cachedBillboardShield = -1;
    const int displayJob = ResolveDisplayJob(*this);
    if ((!m_isPc || displayJob != m_job) && m_cachedNonPcResourceJob != displayJob) {
        m_cachedNonPcResourceJob = -1;
        m_cachedNonPcActRes = nullptr;
        m_cachedNonPcSprRes = nullptr;
    }
}

namespace {

bool ResolveCachedNonPcResourcesForActor(CPc& actor, CActRes** outActRes, CSprRes** outSprRes)
{
    if (!outActRes || !outSprRes) {
        return false;
    }

    const int displayJob = ResolveDisplayJob(actor);
    // Model actors, warp effects and interaction-only hotspots have no
    // normal ACT/SPR pair. Leave their dedicated rendering paths in charge.
    if (Gr2MonsterModel(displayJob) || displayJob == 45 || displayJob == 104 || displayJob == 111) {
        *outActRes = nullptr;
        *outSprRes = nullptr;
        return false;
    }

    if (actor.m_cachedNonPcResourceJob != displayJob
        || !actor.m_cachedNonPcActRes
        || !actor.m_cachedNonPcSprRes) {
        // All actors of one class share a failed lookup. Keep only the job
        // and tick, never resource pointers. Retry after a second so a pack
        // change can recover. A pet's override is specific to that actor.
        struct SpriteMiss { int job = -1; u32 tick = 0; };
        // Direct-mapped slots cover the classic NPC and monster ranges.
        // Collisions with higher job IDs only evict a miss.
        static thread_local std::array<SpriteMiss, 2048> misses{};
        auto& miss = misses[static_cast<unsigned>(displayJob) % misses.size()];
        const bool shared = actor.m_petAccessoryActName.empty() && displayJob >= 0;
        const u32 now = timeGetTime();
        if (shared && miss.job == displayJob && now - miss.tick < 1000u) {
            *outActRes = nullptr;
            *outSprRes = nullptr;
            return false;
        }
        char actPath[260] = {};
        char sprPath[260] = {};
        const char* const jobName = g_session.GetJobName(displayJob);
        if (!ResolveNonPcSpritePaths(displayJob, actPath, sprPath)) {
            if (shared) miss = {displayJob, now};
            LogNonPcResourceMissingOnce(actor.m_gid, displayJob, jobName, actPath, sprPath, nullptr, nullptr);
            actor.m_cachedNonPcResourceJob = -1;
            actor.m_cachedNonPcActRes = nullptr;
            actor.m_cachedNonPcSprRes = nullptr;
            return false;
        }

        AssetReadAhead sprites;
        if (actor.m_petAccessoryActName.empty() && !g_resMgr.IsLoaded(actPath) && !g_resMgr.IsLoaded(sprPath)) {
            sprites.request(sprPath);
        }
        actor.m_cachedNonPcActRes = g_resMgr.GetAs<CActRes>(actor.m_petAccessoryActName.empty()?actPath:actor.m_petAccessoryActName.c_str());
        actor.m_cachedNonPcSprRes = g_resMgr.GetAs<CSprRes>(sprPath);
        if (!actor.m_cachedNonPcActRes || !actor.m_cachedNonPcSprRes) {
            if (shared) miss = {displayJob, now};
            LogNonPcResourceMissingOnce(actor.m_gid,
                displayJob,
                jobName,
                actPath,
                sprPath,
                actor.m_cachedNonPcActRes,
                actor.m_cachedNonPcSprRes);
        } else {
            LogNonPcResourceResolvedOnce(displayJob, jobName, actPath, sprPath);
            CAudio::PrefetchMotionWaves(actor.m_cachedNonPcActRes->m_events);
        }
        actor.m_cachedNonPcResourceJob = (actor.m_cachedNonPcActRes && actor.m_cachedNonPcSprRes)
            ? displayJob
            : -1;
    }

    *outActRes = actor.m_cachedNonPcActRes;
    *outSprRes = actor.m_cachedNonPcSprRes;
    return *outActRes != nullptr && *outSprRes != nullptr;
}

CActRes* ResolveRuntimeActorActRes(CRenderObject* object)
{
    if (!object) {
        return nullptr;
    }

    CGameActor* actor = dynamic_cast<CGameActor*>(object);
    if (!actor) {
        return object->m_actRes;
    }

    if (actor->m_isPc) {
        const int displayJob = ResolveDisplayJob(*actor);
        const int sex = actor->m_sex != 0 ? 1 : 0;
        char bodyActPath[260] = {};
        const std::string bodyActName = g_session.GetJobActName(displayJob, sex, bodyActPath);
        actor->m_actRes = g_resMgr.GetAs<CActRes>(bodyActName.c_str());
        return actor->m_actRes;
    }

    if (CPc* pcActor = dynamic_cast<CPc*>(actor)) {
        CActRes* actRes = nullptr;
        CSprRes* sprRes = nullptr;
        if (ResolveCachedNonPcResourcesForActor(*pcActor, &actRes, &sprRes)) {
            actor->m_actRes = actRes;
            actor->m_sprRes = sprRes;
            return actRes;
        }
    }

    return actor->m_actRes;
}

} // namespace

bool CPc::EnsureBillboardTexture(float cameraLongitude)
{
    const bool isVulkanBackend = GetRenderDevice().GetBackendType() == RenderBackendType::Vulkan;
    const bool wantsAssumptioAura = (m_BodyLight & 8) == 8
        && (m_BodyLight & 0x10000) != 0x10000
        && (m_BodyLight & 0x20000) != 0x20000;

    const bool isPlayerStyleActor = m_isPc != 0;
    const bool usePlayerStyleBillboard = isPlayerStyleActor;
    const bool wantsWeaponFlash = usePlayerStyleBillboard && (m_BodyLight & 4);
    const int lightMask = (wantsAssumptioAura ? 8 : 0) | (wantsWeaponFlash ? 4 : 0);
    const int displayJob = ResolveDisplayJob(*this);
    const int sex = m_sex != 0 ? 1 : 0;
    const bool seated = m_isSitting != 0 || m_stateId == 6;
    const int baseBodyAction = seated ? 16 : (m_isMoving ? 8 : 0);
    const auto playerAction = [&] {
        const float actorRotationDegrees = std::isfinite(m_roty)
            ? NormalizeAngle360(m_roty)
            : ActorRotationDegreesFromDir(ResolvePcFacingDir(this));
        int previousDir = -1;
        if (m_cachedBillboardBodyAction >= baseBodyAction && m_cachedBillboardBodyAction < baseBodyAction + 8) {
            previousDir = m_cachedBillboardBodyAction - baseBodyAction;
        }
        return baseBodyAction + ResolvePcBodyActionFromViewStable(cameraLongitude, actorRotationDegrees, previousDir);
    };
    int bodyAction = usePlayerStyleBillboard ? playerAction() : 0;
    int headMotion = 0;
    const bool isLocalPlayer = m_gid != 0 && (m_gid == g_session.m_gid || m_gid == g_session.m_aid);
    if (usePlayerStyleBillboard) {
        // Reuse the resolved body path for motion lookup and the fallback.
        std::string bodyActName;
        // Walking uses the base ACT, even when a weapon supplies the transient pose.
        CActRes* baseAct = nullptr;
        CActRes* bodyActRes = ResolvePcTransientActRes(*this, m_curAction, &bodyActName, &baseAct);
        if (!bodyActRes) {
            bodyActRes = g_resMgr.GetAs<CActRes>(bodyActName.c_str());
        }

        auto tryUseRuntimeDirectionalAction = [&](int runtimeBaseAction, int outputBaseAction) {
            if (m_curAction < runtimeBaseAction || m_curAction >= runtimeBaseAction + 8) {
                return false;
            }
            bodyAction = outputBaseAction + (m_curAction - runtimeBaseAction);
            return true;
        };

        int bladeStopAction = 0;
        int bladeStopMotion = 0;
        if (GetBladeStopPose(bladeStopAction, bladeStopMotion)) {
            bodyAction = bladeStopAction;
            headMotion = bladeStopMotion;
        } else if (IsTransientActionActive(*this, bodyActRes, m_curAction)) {
            bodyAction = m_curAction;
            headMotion = m_curMotion;
        } else {
            bool usedRuntimeDirectionalAction = false;
            if (m_isMoving) {
                usedRuntimeDirectionalAction = tryUseRuntimeDirectionalAction(8, 8);
            } else if (m_stateId == kMoveStateId) {
                // Preserve the last walk-facing direction for the first idle frame
                // after movement stops so the billboard does not flip for one tick.
                usedRuntimeDirectionalAction = tryUseRuntimeDirectionalAction(8, 0);
            }

            if (usedRuntimeDirectionalAction && m_isMoving) {
                headMotion = ResolvePcMotionIndex(this, bodyAction, bodyActName, baseAct);
            } else {
                headMotion = ResolveHeadMotionFromBodyAction(bodyAction, m_headDir);
                if (headMotion < 0) {
                    headMotion = ResolvePcMotionIndex(this, bodyAction, bodyActName, baseAct);
                }
            }
        }
    } else {
        CActRes* actRes = nullptr;
        CSprRes* sprRes = nullptr;
        if (ResolveCachedNonPcResourcesForActor(*this, &actRes, &sprRes) && actRes) {
            const bool transientActionActive = IsTransientActionActive(*this, actRes, m_curAction);
            if (transientActionActive) {
                bodyAction = m_curAction;
                headMotion = m_curMotion;
                LogDeathBillboardSelectionOnce(*this, actRes, bodyAction, headMotion);
                ProcessRenderMotionWaveEvents(this, actRes, bodyAction, headMotion);
            } else {
                const int directionalAction = m_baseAction + Get8Dir(m_roty);
                const int resolvedDirectionalAction =
                    static_cast<size_t>(directionalAction) < actRes->directionalActions.size()
                    ? actRes->directionalActions[directionalAction]
                    : ResolveAvailableActionIndex(actRes, directionalAction);
                if (resolvedDirectionalAction >= 0) {
                    bodyAction = resolvedDirectionalAction;
                } else {
                    bodyAction = directionalAction;
                }
                headMotion = ResolveSpriteMotionIndex(*this, actRes, bodyAction);
                ProcessRenderMotionWaveEvents(this, actRes, bodyAction, headMotion);
            }
        } else {
            bodyAction = playerAction();
        }
    }

    if (m_billboardTexture
        && m_cachedBillboardBodyAction == bodyAction
        && m_cachedBillboardHeadMotion == headMotion
        && m_cachedBillboardJob == displayJob
        && m_cachedBillboardHead == (usePlayerStyleBillboard ? m_head : 0)
        && m_cachedBillboardSex == sex
        && m_cachedBillboardBodyPalette == (usePlayerStyleBillboard ? m_bodyPalette : 0)
        && m_cachedBillboardHeadPalette == (usePlayerStyleBillboard ? m_headPalette : 0)
        && m_cachedBillboardWeapon == (usePlayerStyleBillboard ? m_weapon : 0)
        && m_cachedBillboardShield == (usePlayerStyleBillboard ? m_shield : 0)
        && m_cachedLightMask == lightMask
        && (!lightMask || (m_lightLayerBodyAction == bodyAction
            && m_lightLayerHeadMotion == headMotion
            && m_lightLayerWidth == m_billboardTextureWidth
            && m_lightLayerHeight == m_billboardTextureHeight
            && (!wantsAssumptioAura || m_lightLayerTextures[0] != nullptr)))) {
        billboardFrameSource = "local";
        if (isLocalPlayer && DebugLogEnabled(DebugLogActors)) {
            static std::map<u32, u32> loggedBillboardCacheHits;
            const u32 cacheKey = (static_cast<u32>(displayJob & 0xFFFF) << 16)
                ^ (static_cast<u32>(bodyAction & 0xFF) << 8)
                ^ static_cast<u32>(headMotion & 0xFF)
                ^ (usePlayerStyleBillboard ? 0x80000000u : 0u);
            if (loggedBillboardCacheHits[m_gid] != cacheKey) {
                loggedBillboardCacheHits[m_gid] = cacheKey;
                DbgLog("[ActorTrace] billboard cache reuse gid=%u playerStyle=%d displayJob=%d state=%d bodyAction=%d headMotion=%d bodyPal=%d headPal=%d weapon=%d shield=%d\n",
                    m_gid,
                    usePlayerStyleBillboard ? 1 : 0,
                    displayJob,
                    m_stateId,
                    bodyAction,
                    headMotion,
                    m_bodyPalette,
                    m_headPalette,
                    m_weapon,
                    m_shield);
            }
        }
        return true;
    }

    const SharedPlayerBillboardKey sharedPlayerKey = BuildSharedPlayerBillboardKey(*this, displayJob, sex);
    const bool isTransientBillboard = bodyAction < baseBodyAction || bodyAction >= baseBodyAction + 8;

    if (isVulkanBackend && !wantsAssumptioAura && !usePlayerStyleBillboard) {
        const SharedNonPcBillboardKey sharedKey{ displayJob, bodyAction, headMotion };
        auto& sharedCache = GetSharedNonPcBillboardCache();
        auto sharedIt = sharedCache.find(sharedKey);
        billboardFrameSource = "shared";
        if (sharedIt == sharedCache.end() && pendingFrame.valid() &&
            !(sharedKey < pendingKey) && !(pendingKey < sharedKey) && PublishReadyFrame()) {
            sharedIt = sharedCache.find(sharedKey);
            billboardFrameSource = "prewarmed";
        }
        if (sharedIt == sharedCache.end()) {
            billboardFrameSource = "miss";
            if (!AllowActorBillboardCompose(false)) {
                billboardFrameSource = "deferred";
                return m_billboardTexture != nullptr;
            }
            if (PopulateSharedNonPcBillboardFrame(*this, displayJob, bodyAction, headMotion)) {
                sharedIt = sharedCache.find(sharedKey);
            }
        }
        if (sharedIt != sharedCache.end() && sharedIt->second.texture) {
            if (m_billboardTexture != sharedIt->second.texture) {
                ReleaseActorBillboardTexture(*this);
            }
            m_billboardTexture = sharedIt->second.texture;
            m_billboardTextureOwned = 0;
            m_billboardTextureWidth = sharedIt->second.width;
            m_billboardTextureHeight = sharedIt->second.height;
            m_billboardAnchorX = sharedIt->second.anchorX;
            m_billboardAnchorY = sharedIt->second.anchorY;
            m_billboardOpaqueBounds = sharedIt->second.opaqueBounds;
            m_cachedBillboardBodyAction = bodyAction;
            m_cachedBillboardHeadMotion = headMotion;
            m_cachedBillboardJob = displayJob;
            m_cachedBillboardHead = 0;
            m_cachedBillboardSex = sex;
            m_cachedBillboardBodyPalette = 0;
            m_cachedBillboardHeadPalette = 0;
            m_cachedBillboardWeapon = 0;
            m_cachedBillboardShield = 0;
            return true;
        }
    }

    if (isVulkanBackend && !lightMask && usePlayerStyleBillboard) {
        SharedPlayerBillboardKey sharedKey = sharedPlayerKey;
        sharedKey.action = bodyAction;
        sharedKey.motion = headMotion;
        auto& sharedCache = GetSharedPlayerBillboardCache();
        auto sharedIt = sharedCache.find(sharedKey);
        billboardFrameSource = sharedIt == sharedCache.end() ? "miss" : "shared";
        if (sharedIt == sharedCache.end()) {
            // The local sprite has to update this frame. Everyone else keeps the
            // previous pose when the compose budget is already spent.
            if (!AllowActorBillboardCompose(isLocalPlayer)) {
                return m_billboardTexture != nullptr;
            }
            if (PopulateSharedPlayerBillboardFrame(*this, sharedPlayerKey, displayJob, sex, bodyAction, headMotion)) {
                sharedIt = sharedCache.find(sharedKey);
            }
        }
        if (sharedIt != sharedCache.end() && sharedIt->second.texture) {
            if (m_billboardTexture != sharedIt->second.texture) {
                ReleaseActorBillboardTexture(*this);
            }
            m_billboardTexture = sharedIt->second.texture;
            m_billboardTextureOwned = 0;
            m_billboardTextureWidth = sharedIt->second.width;
            m_billboardTextureHeight = sharedIt->second.height;
            m_billboardAnchorX = sharedIt->second.anchorX;
            m_billboardAnchorY = sharedIt->second.anchorY;
            m_billboardOpaqueBounds = sharedIt->second.opaqueBounds;
            m_cachedBillboardBodyAction = bodyAction;
            m_cachedBillboardHeadMotion = headMotion;
            m_cachedBillboardJob = displayJob;
            m_cachedBillboardHead = m_head;
            m_cachedBillboardSex = sex;
            m_cachedBillboardBodyPalette = m_bodyPalette;
            m_cachedBillboardHeadPalette = m_headPalette;
            m_cachedBillboardWeapon = m_weapon;
            m_cachedBillboardShield = m_shield;
            return true;
        }
    }

    int composeWidth = kPlayerBillboardComposeWidth;
    int composeHeight = kPlayerBillboardComposeHeight;
    int composeAnchorX = kPlayerBillboardAnchorX;
    int composeAnchorY = kPlayerBillboardAnchorY;
    if (!usePlayerStyleBillboard) {
        NonPcBillboardComposeConfig composeConfig{};
        if (ResolveNonPcBillboardComposeConfig(*this, bodyAction, headMotion, &composeConfig)) {
            composeWidth = composeConfig.width;
            composeHeight = composeConfig.height;
            composeAnchorX = composeConfig.anchorX;
            composeAnchorY = composeConfig.anchorY;
        }
    }

    BillboardComposeSurface composeSurface(composeWidth, composeHeight);

    int resolvedJob = -1;
    int resolvedHead = -1;
    int resolvedSex = -1;
    int resolvedBodyPalette = -1;
    int resolvedHeadPalette = -1;
    std::array<std::unique_ptr<BillboardComposeSurface>, CPc::lightLayerCount> auraSurfaces{};
    std::array<BillboardComposeSurface*, CPc::lightLayerCount> auraSurfacePointers{};
    if (lightMask && usePlayerStyleBillboard) {
        for (size_t layer = 0; layer < auraSurfaces.size(); ++layer) {
            if (layer == weaponLayer ? !wantsWeaponFlash : !wantsAssumptioAura) continue;
            auraSurfaces[layer] = std::make_unique<BillboardComposeSurface>(composeWidth, composeHeight);
            auraSurfacePointers[layer] = auraSurfaces[layer].get();
        }
    }

    const bool drawOk = usePlayerStyleBillboard
        ? DrawPcBillboard(composeSurface,
            *this,
            composeAnchorX,
            composeAnchorY,
            bodyAction,
            headMotion,
            &resolvedJob,
            &resolvedHead,
            &resolvedSex,
            &resolvedBodyPalette,
            &resolvedHeadPalette,
            lightMask && usePlayerStyleBillboard ? &auraSurfacePointers : nullptr)
        : DrawNonPcBillboard(composeSurface,
            *this,
            composeAnchorX,
            composeAnchorY,
            bodyAction,
            headMotion,
            &resolvedJob);
    if (!drawOk) {
        if (!usePlayerStyleBillboard) {
            LogNonPcBillboardFailureOnce(m_gid, displayJob, g_session.GetJobName(displayJob), bodyAction, headMotion);
        }
        return false;
    }

    if (isLocalPlayer && DebugLogEnabled(DebugLogActors)) {
        static std::map<u32, u32> loggedBillboardCompose;
        const u32 composeKey = (static_cast<u32>(displayJob & 0xFFFF) << 16)
            ^ (static_cast<u32>(bodyAction & 0xFF) << 8)
            ^ static_cast<u32>(headMotion & 0xFF)
            ^ (usePlayerStyleBillboard ? 0x40000000u : 0u);
        if (loggedBillboardCompose[m_gid] != composeKey) {
            loggedBillboardCompose[m_gid] = composeKey;
            DbgLog("[ActorTrace] billboard compose gid=%u playerStyle=%d displayJob=%d resolvedJob=%d state=%d bodyAction=%d headMotion=%d roty=%.1f dir=%d bodyPal=%d headPal=%d weapon=%d shield=%d\n",
                m_gid,
                usePlayerStyleBillboard ? 1 : 0,
                displayJob,
                resolvedJob,
                m_stateId,
                bodyAction,
                headMotion,
                m_roty,
                Get8Dir(m_roty),
                m_bodyPalette,
                m_headPalette,
                m_weapon,
                m_shield);
        }
    }

    if (!usePlayerStyleBillboard) {
        resolvedHead = 0;
        resolvedSex = sex;
        resolvedBodyPalette = 0;
        resolvedHeadPalette = 0;
    }

    tagRECT opaqueBounds{};
    if (!FindOpaqueBounds(composeSurface.GetImageData(),
            static_cast<int>(composeSurface.GetWidth()),
            static_cast<int>(composeSurface.GetHeight()),
            &opaqueBounds)) {
        if (!usePlayerStyleBillboard) {
            LogNonPcBillboardFailureOnce(m_gid, displayJob, g_session.GetJobName(displayJob), bodyAction, headMotion);
        }
        return false;
    }

    auto* pixels = composeSurface.PrepareUpload(opaqueBounds);

    // Replacing an unowned shared billboard calls ReleaseActorBillboardTexture,
    // which frees these aura textures. Upload only after that release.
    const auto uploadLightLayers = [&]() {
        m_cachedLightMask = lightMask;
        if (!lightMask) {
            return;
        }
        for (size_t layer = 0; layer < auraSurfaces.size(); ++layer) {
            // The monster aura uses the exact same sprite as the body.
            const bool useBody = !usePlayerStyleBillboard && layer == 0;
            tagRECT bounds = opaqueBounds;
            const bool hasLayer = useBody || (auraSurfaces[layer]
                && FindOpaqueBounds(auraSurfaces[layer]->GetImageData(), composeWidth, composeHeight, &bounds));
            if (!hasLayer) {
                delete m_lightLayerTextures[layer];
                m_lightLayerTextures[layer] = nullptr;
                m_lightLayerBounds[layer] = tagRECT{};
                continue;
            }
            if (!m_lightLayerTextures[layer]
                || m_lightLayerWidth != composeWidth
                || m_lightLayerHeight != composeHeight) {
                delete m_lightLayerTextures[layer];
                m_lightLayerTextures[layer] = new CTexture();
                if (!m_lightLayerTextures[layer]
                    || !m_lightLayerTextures[layer]->Create(composeWidth, composeHeight, PF_A8R8G8B8)) {
                    delete m_lightLayerTextures[layer];
                    m_lightLayerTextures[layer] = nullptr;
                    continue;
                }
            }
            SetTextureDebugName(m_lightLayerTextures[layer], "__world_sprite__aura");
            auto* auraPixels = useBody ? pixels : auraSurfaces[layer]->PrepareUpload(bounds);
            if (layer == weaponLayer) {
                // Ref draws in IMF layer order. Suppress weapon pixels covered
                // by the body, shield or headgear in the finished sprite.
                for (int y = bounds.top; y < bounds.bottom; ++y) {
                    for (int x = bounds.left; x < bounds.right; ++x) {
                        const int i = y * composeWidth + x;
                        if (pixels[i] != auraPixels[i]) auraPixels[i] = 0;
                    }
                }
            }
            m_lightLayerTextures[layer]->Update(0, 0, composeWidth, composeHeight,
                auraPixels, true, composeWidth * static_cast<int>(sizeof(unsigned int)));
            m_lightLayerBounds[layer] = bounds;
        }
        m_lightLayerWidth = composeWidth;
        m_lightLayerHeight = composeHeight;
        m_lightLayerBodyAction = bodyAction;
        m_lightLayerHeadMotion = headMotion;
    };

    if (isVulkanBackend) {
        static DWORD s_vulkanBillboardUploadTick = 0;
        static unsigned int s_vulkanBillboardUploadsThisTick = 0;
        const DWORD tick = timeGetTime();
        if (tick != s_vulkanBillboardUploadTick) {
            s_vulkanBillboardUploadTick = tick;
            s_vulkanBillboardUploadsThisTick = 0;
        }
        if (s_vulkanBillboardUploadsThisTick >= 4u && !isTransientBillboard) {
            if (!wantsWeaponFlash) uploadLightLayers();
            return m_billboardTexture != nullptr;
        }
        ++s_vulkanBillboardUploadsThisTick;
    }

    if (!m_billboardTexture
        || !m_billboardTextureOwned
        || m_billboardTextureWidth != composeWidth
        || m_billboardTextureHeight != composeHeight) {
        ReleaseActorBillboardTexture(*this);
        m_billboardTexture = new CTexture();
        if (!m_billboardTexture) {
            return false;
        }
        if (!m_billboardTexture->Create(composeWidth, composeHeight, PF_A8R8G8B8)) {
            ReleaseActorBillboardTexture(*this);
            return false;
        }
        m_billboardTextureOwned = 1;
        m_billboardTextureWidth = composeWidth;
        m_billboardTextureHeight = composeHeight;
    }

    SetActorBillboardDebugName(m_billboardTexture,
        m_gid,
        displayJob,
        bodyAction,
        headMotion,
        usePlayerStyleBillboard);

    if (usePlayerStyleBillboard || this == g_world.m_player)
        m_billboardTexture->SetCoverageMask(pixels, composeWidth, composeHeight, 128);
    m_billboardTexture->Update(0,
        0,
        composeWidth,
        composeHeight,
        pixels,
        true,
        composeWidth * static_cast<int>(sizeof(unsigned int)));
    uploadLightLayers();

    m_billboardAnchorX = composeAnchorX;
    m_billboardAnchorY = composeAnchorY;
    m_billboardOpaqueBounds = opaqueBounds;
    m_cachedBillboardBodyAction = bodyAction;
    m_cachedBillboardHeadMotion = headMotion;
    m_cachedBillboardJob = resolvedJob;
    m_cachedBillboardHead = resolvedHead;
    m_cachedBillboardSex = resolvedSex;
    m_cachedBillboardBodyPalette = resolvedBodyPalette;
    m_cachedBillboardHeadPalette = resolvedHeadPalette;
    m_cachedBillboardWeapon = usePlayerStyleBillboard ? m_weapon : 0;
    m_cachedBillboardShield = usePlayerStyleBillboard ? m_shield : 0;

    if (isVulkanBackend && !wantsAssumptioAura && !usePlayerStyleBillboard && m_billboardTexture) {
        SharedNonPcBillboardValue value{};
        value.texture = m_billboardTexture;
        value.opaqueBounds = opaqueBounds;
        value.width = m_billboardTextureWidth;
        value.height = m_billboardTextureHeight;
        value.anchorX = m_billboardAnchorX;
        value.anchorY = m_billboardAnchorY;

        GetSharedNonPcBillboardCache()[SharedNonPcBillboardKey{ displayJob, bodyAction, headMotion }] = value;
        m_billboardTextureOwned = 0;
    }

    if (isVulkanBackend && !lightMask && usePlayerStyleBillboard && m_billboardTexture) {
        SharedPlayerBillboardValue value{};
        value.texture = m_billboardTexture;
        value.opaqueBounds = opaqueBounds;
        value.width = m_billboardTextureWidth;
        value.height = m_billboardTextureHeight;
        value.anchorX = m_billboardAnchorX;
        value.anchorY = m_billboardAnchorY;

        SharedPlayerBillboardKey sharedKey = sharedPlayerKey;
        sharedKey.action = bodyAction;
        sharedKey.motion = headMotion;
        GetSharedPlayerBillboardCache()[sharedKey] = value;
        m_billboardTextureOwned = 0;
    }

    return true;
}

bool CPc::WarmupNonPcBillboardCache()
{
    if (m_isPc || !m_billboardTexture || m_billboardTextureOwned
        || GetRenderDevice().GetBackendType() != RenderBackendType::Vulkan) {
        return false;
    }
    if (pendingFrame.valid()) {
        PublishReadyFrame();
        return true;
    }
    CActRes* actRes = nullptr;
    CSprRes* sprRes = nullptr;
    if (!ResolveCachedNonPcResourcesForActor(*this, &actRes, &sprRes) || !actRes || !sprRes) {
        return false;
    }
    if (PrimeNonPcBillboardStrip(*this, actRes, m_cachedBillboardJob,
            m_cachedBillboardBodyAction, m_cachedBillboardHeadMotion)) {
        return true;
    }

    static std::map<int, size_t> nextActionByJob;
    size_t& nextAction = nextActionByJob[m_cachedBillboardJob];
    while (nextAction < actRes->actions.size()) {
        if (PrimeNonPcBillboardStrip(*this, actRes, m_cachedBillboardJob, static_cast<int>(nextAction), -1)) {
            return true;
        }
        ++nextAction;
    }
    return false;
}

void CPc::WarmupCommonBillboardCache()
{
    WarmupPlayerBillboardCache();
}

bool CPc::WarmupPlayerBillboardCache()
{
    if (m_isPc == 0 || GetRenderDevice().GetBackendType() != RenderBackendType::Vulkan) {
        return false;
    }

    const int displayJob = ResolveDisplayJob(*this);
    const int sex = m_sex != 0 ? 1 : 0;
    const SharedPlayerBillboardKey sharedPlayerKey = BuildSharedPlayerBillboardKey(*this, displayJob, sex);
    const int bodyAction = m_cachedBillboardBodyAction;
    if (bodyAction < 0) {
        return false;
    }
    char bodyAct[260] = {};
    const std::string bodyActName = g_session.GetJobActName(displayJob, sex, bodyAct);
    CActRes* bodyActRes = g_resMgr.GetAs<CActRes>(bodyActName.c_str());
    if (PrimePlayerBillboardStrip(*this, bodyActRes, sharedPlayerKey, displayJob, sex, bodyAction, m_cachedBillboardHeadMotion)) {
        return true;
    }
    // Once this facing's clip is ready, fill the other directions of the same
    // action so the next turn is already in the cache.
    if (bodyAction < 24) {
        const int baseAction = bodyAction & ~7;
        for (int dir = 0; dir < 8; ++dir) {
            const int action = baseAction + dir;
            if (action == bodyAction) {
                continue;
            }
            if (PrimePlayerBillboardStrip(*this, bodyActRes, sharedPlayerKey, displayJob, sex, action, -1)) {
                return true;
            }
        }
    }
    return false;
}

CPlayer::CPlayer()
    : m_destCellX(-1)
    , m_destCellZ(-1)
    , m_attackReqTime(0)
    , m_preMoveStartTick(0)
    , m_preMoveOn(0)
    , m_attackMode(0)
    , m_isAttackRequest(0)
    , m_isWaitingMoveAck(0)
    , m_isPreengageStateOfMove(0)
    , m_proceedTargetGid(0)
    , m_totalAttackReqCnt(0)
    , m_tickOfMoveForAttack(0)
    , m_moveReqTick(0)
    , m_standTick(0)
    , m_skillId(0)
    , m_skillAttackRange(0)
    , m_skillUseLevel(0)
    , m_gSkillDx(0)
    , m_gSkillDy(0)
    , m_preengageXOfMove(-1)
    , m_preengageYOfMove(-1)
    , m_statusEffect(nullptr)
{
}

void CPlayer::SendMsg(CGameObject* sender,int message,msgparam_t arg1,msgparam_t arg2,msgparam_t arg3)
{
    auto* mode=g_modeMgr.GetCurrentGameMode();
    const auto sync=[&]{if(mode)mode->SynchronizePlayerSkillProceed(this);};
    switch(message){
    case 13:
        m_isAttackRequest=0;m_proceedType.type=0;if(mode)mode->SynchronizePlayerSkillProceed(this,true);
        if(mode)mode->SendMsg(28,0,0,0);
        return;
    case 15:
        if(m_proceedType.type==3){if(mode)mode->SendMsg(28,0,0,0);return;}
        break;
    case 29:
        if(mode)mode->SendMsg(150,0,(arg2==141 || arg2==143 || arg2==152)?arg1:m_proceedTargetGid,0);
        return;
    case 41:{
        const int skill=static_cast<int>(arg2);
        if(m_stateId!=6 && (!(m_effectState&0x0002) || skill==137 || skill==212 || skill==529 || skill==530 || skill==592)){
            m_proceedType.type=3;m_proceedTargetGid=static_cast<u32>(arg1);
            m_skillId=skill;m_skillAttackRange=static_cast<int>(arg3);sync();
        }
        return;
    }
    case 42:
        if(mode)mode->SendMsg(76,m_skillId,m_proceedTargetGid,m_skillUseLevel);
        return;
    case 65:{
        const int skill=static_cast<int>(arg1);
        if(mode && m_stateId!=6 && (!(m_effectState&0x0002) || skill==137 || skill==212 || skill==529 || skill==530)){
            m_proceedType.type=4;m_skillId=skill;m_gSkillDx=static_cast<int>(arg2);m_gSkillDy=static_cast<int>(arg3);
            m_skillAttackRange=mode->m_skillUseInfo.attackRange;m_proceedTargetGid=0;sync();
        }
        return;
    }
    case 66:{
        std::array<int,4> values{{m_skillId,m_gSkillDx,m_gSkillDy,m_skillUseLevel}};
        if(m_skillId==125 || m_skillId==220){
            auto* window=g_windowMgr.MakeWindow(m_skillId==125?UIWindowMgr::WID_TALKBOXTRAPINPUTWND:UIWindowMgr::WID_GRAFFISTRBOXWND);
            if(window)window->SendMsg(nullptr,68,reinterpret_cast<msgparam_t>(&values),0,0);
        }else if(mode)mode->SendMsg(77,reinterpret_cast<msgparam_t>(&values),0,0);
        return;
    }
    case 90:m_skillUseLevel=static_cast<int>(arg1);sync();return;
    case 103:
        if(arg2 && m_stateId!=6 && !(m_effectState&0x0002)){
            const auto& pending=*reinterpret_cast<const SKILL_USE_INFO*>(arg2);
            m_proceedType.type=6;m_skillId=pending.id;m_skillUseLevel=pending.level;
            m_skillAttackRange=pending.attackRange;m_proceedTargetGid=static_cast<u32>(arg1);sync();
        }
        return;
    default:break;
    }
    CPc::SendMsg(sender,message,arg1,arg2,arg3);
}

void CPlayer::SetState(int state)
{
    const int previousState = m_stateId;
    if (previousState == 3) {
        return;
    }

    int nextState = state;
    if (state != 1) {
        m_destCellX = -1;
        m_destCellZ = -1;
    }

    if (m_isPreengageStateOfMove
        && (previousState == 2 || previousState == 5 || previousState == 6)) {
        m_preengageXOfMove = -1;
        m_preengageYOfMove = -1;
        m_isPreengageStateOfMove = 0;

        // Ref routes message 91 through CPlayer::SendMsg. Its gameplay state
        // updates are retained here; the following CMode message 151 is a no-op.
        const u32 now = GetTickCount();
        if (!HasPendingMoveAck(now)) {
            m_isWaitingMoveAck = 1;
            m_moveReqTick = now;
        }
    }

    if (state == 3) {
        if (CGameMode* gameMode = g_modeMgr.GetCurrentGameMode()) {
            gameMode->PlaceEffect(m_pos, 372, 300, 0);
        }
        // The Ref g_se_go assignment controls its legacy full-screen renderer effect.
        nextState = 3;
    }

    CPc::SetState(nextState);
}

CPlayer::~CPlayer()
{
}

void CPlayer::BeginPreMove(int destCellX, int destCellZ)
{
    m_preMoveOn = 1;
    m_preMoveStartTick = timeGetTime();
    m_destCellX = destCellX;
    m_destCellZ = destCellZ;
}

void CPlayer::ProcessPreMove()
{
    if (!m_preMoveOn) {
        return;
    }

    CGameMode* gameMode = g_modeMgr.GetCurrentGameMode();
    if (!gameMode || !gameMode->m_world || !gameMode->m_world->m_attr) {
        return;
    }

    if (timeGetTime() - m_preMoveStartTick <= (g_session.GetAveragePingTime() >> 1)) {
        return;
    }

    C3dAttr* const attr = gameMode->m_world->m_attr;
    if (attr->m_zoom <= 0) {
        return;
    }

    const auto getSourceServerCoor = [this, attr](int& serverX, int& serverY, int& cellX, int& cellY) {
        const float zoom = static_cast<float>(attr->m_zoom);
        const float scaledX = m_pos.x / zoom;
        const float scaledZ = m_pos.z / zoom;
        const double mapX = static_cast<double>(attr->m_width / 2) + scaledX;
        const double mapY = static_cast<double>(attr->m_height / 2) + scaledZ;
        serverX = static_cast<int>(std::floor(mapX));
        serverY = static_cast<int>(std::floor(mapY));
        cellX = static_cast<int>(std::floor((mapX - serverX) * 16.0)) % 16;
        cellY = static_cast<int>(std::floor((mapY - serverY) * 16.0)) % 16;
    };

    int startX = 0;
    int startY = 0;
    int startCellX = 0;
    int startCellY = 0;
    getSourceServerCoor(startX, startY, startCellX, startCellY);
    const u32 moveStartTime = g_session.GetServerTime();
    const int requestedDestX = m_destCellX;
    const int requestedDestY = m_destCellZ;
    if (g_session.m_speed != 0) {
        m_speed = g_session.m_speed;
    }
    const int speed = static_cast<int>(m_speed != 0 ? m_speed : 150u);

    // Source CPlayer::SendMsg(0) consumes MOVESTRUCT, clears the pending
    // resend/ack state, and attempts the path from its precise 1/16-cell start.
    m_isWaitingMoveAck = 0;
    m_preMoveOn = 0;
    m_moveStartTime = moveStartTime;
    if (g_pathFinder.FindPath(moveStartTime,
        startX,
        startY,
        startCellX,
        startCellY,
        requestedDestX,
        requestedDestY,
        speed,
        &m_path)) {
        m_moveDestX = requestedDestX;
        m_moveDestY = requestedDestY;
        SetState(1);
        m_pathStartCell = 0;
        return;
    }

    // Ref retries from the current server position if its saved movement
    // structure cannot produce a path. The source call recalculates the same
    // fields at this point, so retain its separate fallback call and effects.
    getSourceServerCoor(startX, startY, startCellX, startCellY);
    if (g_pathFinder.FindPath(moveStartTime,
        startX,
        startY,
        startCellX,
        startCellY,
        requestedDestX,
        requestedDestY,
        speed,
        &m_path)) {
        m_moveDestX = requestedDestX;
        m_moveDestY = requestedDestY;
        SetState(1);
    }
}

// CGrannyPc implementation moved to Granny.cpp


// CGameActor stubs
// CPc stubs
// CPlayer stubs
// CSkill stubs
// CItem stubs

bool CGameActor::MakeCorpse()
{
    if (m_corpseCreated) return true;
    CGameMode* mode = g_modeMgr.GetCurrentGameMode();
    if (!mode || !mode->m_world) return false;
    // Resolve the same runtime ACT/SPR used by the source death motion before
    // the actor is retired; non-PC billboards may hold them in their cache.
    if (!Gr2MonsterModel(m_job)) ResolveRuntimeActorActRes(this);
    return mode->MakeCorpse(*this);
}
