#include "GameModePacket.h"
#include "core/AssetReadAhead.h"
#include "res/Res.h"
#include "core/Timer.h"
#include "ItemSnapshot.h"
#include "world/Corpse.h"
#include "world/GrannyCorpse.h"
#include "world/Gr2Monster.h"
#include "Commerce.h"
#include "LoginMode.h"

#include "network/Connection.h"
#include "network/GronPacket.h"
#include "network/MapSendProfile.h"
#include "network/Packet.h"
#include "GameMode.h"
#include "GuildCreation.h"
#include "PacketPadding.h"
#include "core/Globals.h"
#include "core/ClientInfoLocale.h"
#include "core/SourceLanguageCharset.h"
#include "core/SourceTextCodec.h"
#include <charconv>
#include "Types.h"
#include "core/File.h"
#include "pathfinder/PathFinder.h"
#include "session/Session.h"
#include "session/MapActorId.h"
#include "session/SkillActionInfo.h"
#include "session/SkillActionInfo2.h"
#include "skill/Skill.h"
#include "skill/SkillInfoz.h"
#include "item/Item.h"
#include "ui/UIItemInfoWnd.h"
#include "ui/UIPetEggListWnd.h"
#include "ui/UIPetTamingDeceiveWnd.h"
#include "item/ItemUseFeedback.h"
#include "Mode.h"
#include "DebugLog.h"
#include "audio/Audio.h"
#include "lua/LuaBridge.h"
#include "world/ModernSkillEffects.h"
#include "ui/UIBasicInfoWnd.h"
#include "ui/UITransBalloonText.h"
#include "ui/UIGuildWnd.h"
#include "ui/UIChatRoomWnd.h"
#include "ui/UIChatRoomSettingsWnd.h"
#include "core/UiMessageStrings.h"
#include "ui/UIInstanceWnd.h"
#include "ui/UIQuestWnd.h"
#include "core/SourceWeight.h"
#include "ui/UIJoinPartyAcceptWnd.h"
#include "ui/UIPartyOptionWnd.h"
#include "ui/UISayDialogWnd.h"
#include "ui/UINpcMenuWnd.h"
#include "ui/UINpcInputWnd.h"

#include <cmath>
#include "ui/UIChooseSellBuyWnd.h"
#include "ui/UIEquipWnd.h"
#include "ui/UIItemCompositionWnd.h"
#include "ui/UIItemIdentifyWnd.h"
#include "ui/UISkillSelectWnd.h"
#include "ui/UIMonsterInfoWnd.h"
#include "ui/UIItemInfoWnd.h"
#include "ui/UIItemWnd.h"
#include "ui/UIStorageWnd.h"
#include "ui/UIItemPurchaseWnd.h"
#include "ui/UIItemSellWnd.h"
#include "ui/UIItemShopWnd.h"
#include "ui/UIShortCutWnd.h"
#include "ui/UIStatusWnd.h"
#include "ui/UIWindowMgr.h"
#include "ui/UICompanionStatusWnd.h"
#include "ui/UICompanionSkillListWnd.h"
#include "ui/UIPetInfoWnd.h"
#include "world/GameActor.h"
#include "world/RagEffect.h"
#include "ui/UIAuctionWnd.h"
#include "world/RagEffect.h"
#include "world/World.h"

#include <algorithm>
#include <array>
#include <cctype>
#include <cstdlib>
#include <cstring>
#include <cstdio>
#include <initializer_list>
#include <limits>
#include <map>
#include <optional>
#include <string>
#include <string_view>
#include <unordered_set>
#include <utility>
#include <vector>
#include <zlib.h>

namespace {

void RecordChat(CGameMode& mode, const std::string& text, u32 color, u8 channel, ro::chat::NoticeSource source = {});

constexpr u32 kSystemNoticeColor = 0x0080C0FFu;
constexpr u32 kSourceActorChatBubbleLifetimeMs = 5000;
constexpr u32 kActorChatBubbleBaseLifetimeMs = 3200;
constexpr u32 kActorChatBubblePerCharLifetimeMs = 90;
constexpr u32 kActorChatBubbleMinLifetimeMs = 4500;
constexpr u32 kActorChatBubbleMaxLifetimeMs = 12000;
constexpr u32 kActorNameRequestCooldownMs = 1000;
constexpr u32 kDisconnectAckTimeoutMs = 15000;

PendingDisconnectAction g_pendingDisconnectAction = PendingDisconnectAction::None;
u32 g_pendingDisconnectStartTick = 0;
u32 g_lastLocalLevelUpEffectId = 0;
u32 g_lastLocalLevelUpEffectTick = 0;
u32 g_lastSelfLevelUpStatusTick = 0;
u32 g_lastSelfLevelUpStatusType = 0;
bool g_loggedPacketVer22NameRequestDefer = false;
bool g_localCartInfoKnown = false;
int g_localCartEffectStateMask = 0;

void RegisterHandlerIfValid(CGameModePacketRouter& router, u16 packetId, CGameModePacketRouter::Handler handler)
{
    if (packetId != 0) {
        router.Register(packetId, std::move(handler));
    }
}

void SendActorNameRequestIfNeeded(CGameMode& mode, u32 gid)
{
    if (gid == 0 || ro::session::IsLocalMapActor(gid)) {
        return;
    }

    const ro::net::MapGameplaySendProfile& profile = ro::net::GetActiveMapGameplaySendProfile();
    if (!ro::net::IsLegacyMapGameplaySendProfile() && ro::net::GetActiveMapReceiveProfile().deferProactiveNameRequests) {
        if (!g_loggedPacketVer22NameRequestDefer) {
            DbgLog("[GameMode] deferring proactive actor name requests for packetver22 profile\n");
            g_loggedPacketVer22NameRequestDefer = true;
        }
        return;
    }

    const u32 now = GetTickCount();
    const auto timerIt = mode.m_actorNameByGIDReqTimer.find(gid);
    if (timerIt != mode.m_actorNameByGIDReqTimer.end()
        && now - timerIt->second < kActorNameRequestCooldownMs) {
        return;
    }

    bool sent = false;
    if (ro::net::IsLegacyMapGameplaySendProfile()) {
        PACKET_CZ_REQNAME_LEGACY packet{};
        packet.PacketType = profile.getCharNameRequest;
        packet.GID = gid;
        sent = CRagConnection::instance()->SendPacket(reinterpret_cast<const char*>(&packet), static_cast<int>(sizeof(packet)));
    } else {
        PACKET_CZ_REQNAME2 packet{};
        packet.PacketType = profile.getCharNameRequest;
        FillPacketPadding(packet.padding, static_cast<int>(sizeof(packet.padding)));
        packet.GID = gid;
        sent = CRagConnection::instance()->SendPacket(reinterpret_cast<const char*>(&packet), static_cast<int>(sizeof(packet)));
    }
    DbgLog("[GameMode] actor name request opcode=0x%04X gid=%u sent=%d\n",
        profile.getCharNameRequest,
        gid,
        sent ? 1 : 0);
    if (sent) {
        mode.m_actorNameByGIDReqTimer[gid] = now;
    }
}

bool EffectExists(CAbleToMakeEffect* actor, int effectId);

constexpr u32 kStatusSpeed = 0;
constexpr u32 kStatusBaseExp = 1;
constexpr u32 kStatusJobExp = 2;
constexpr u32 kStatusHp = 5;
constexpr u32 kStatusMaxHp = 6;
constexpr u32 kStatusSp = 7;
constexpr u32 kStatusMaxSp = 8;
constexpr u32 kStatusStatusPoint = 9;
constexpr u32 kStatusBaseLevel = 11;
constexpr u32 kStatusSkillPoint = 12;
constexpr u32 kStatusZeny = 20;
constexpr u32 kStatusNextBaseExp = 22;
constexpr u32 kStatusNextJobExp = 23;
constexpr u32 kStatusCartInfo = 99;
constexpr u32 kStatusStr = 13;
constexpr u32 kStatusAgi = 14;
constexpr u32 kStatusVit = 15;
constexpr u32 kStatusInt = 16;
constexpr u32 kStatusDex = 17;
constexpr u32 kStatusLuk = 18;
constexpr u32 kStatusNeedStr = 32;
constexpr u32 kStatusNeedAgi = 33;
constexpr u32 kStatusNeedVit = 34;
constexpr u32 kStatusNeedInt = 35;
constexpr u32 kStatusNeedDex = 36;
constexpr u32 kStatusNeedLuk = 37;
constexpr u32 kStatusAtk = 41;
constexpr u32 kStatusRefineAtk = 42;
constexpr u32 kStatusMatkMax = 43;
constexpr u32 kStatusMatkMin = 44;
constexpr u32 kStatusDef = 45;
constexpr u32 kStatusDefBonus = 46;
constexpr u32 kStatusMdef = 47;
constexpr u32 kStatusMdefBonus = 48;
constexpr u32 kStatusHit = 49;
constexpr u32 kStatusFlee = 50;
constexpr u32 kStatusFleeBonus = 51;
constexpr u32 kStatusCritical = 52;
constexpr u32 kStatusAspd = 53;
constexpr u32 kStatusPlusAspd = 54;
constexpr u32 kStatusJobLevel = 55;
constexpr u32 kNotifyEffectBaseLevelUp = 0;
constexpr int kEffectStateSightMask = 0x0001;
constexpr int kEffectStateRuwachMask = 0x2000;
constexpr int kEffectStateHidingMask = 0x0004;
constexpr int kEffectStateSpecialHidingMask = 0x0040;
constexpr int kEffectStateBurrowMask = 0x0002;
constexpr int kPvpTopRankEffect = 159;
constexpr int kEffectStateFalconMask = 0x0010;
constexpr int kEffectStatePushCartMask = 0x0008 | 0x0080 | 0x0100 | 0x0200 | 0x0400;
constexpr u16 kSkillIdHiding = 51;
constexpr u16 kSkillIdCloaking = 135;
constexpr u32 kPendingLocalHideSkillWindowMs = 1200;

struct PendingLocalHideSkillRequest {
    int mask = 0;
    bool expectedActive = false;
    u32 requestTick = 0;
};

PendingLocalHideSkillRequest g_pendingLocalHideSkillRequest;

int ResolveHideSkillEffectStateMask(u16 skillId)
{
    switch (skillId) {
    case kSkillIdHiding:
        // rAthena OPTION_HIDE is 0x02, which this client calls burrow.
        return kEffectStateBurrowMask;
    case kSkillIdCloaking:
        // rAthena OPTION_CLOAK is 0x04, which this client calls hiding.
        return kEffectStateHidingMask;
    default:
        return 0;
    }
}

bool IsPendingLocalHideSkillRequestActive(u32 now)
{
    return g_pendingLocalHideSkillRequest.mask != 0
        && g_pendingLocalHideSkillRequest.requestTick != 0
        && now - g_pendingLocalHideSkillRequest.requestTick <= kPendingLocalHideSkillWindowMs;
}

void RefreshActorEffectStatePresentation(CGameActor* actor, int oldEffectState);

void InvalidateCartUi()
{
    if (g_windowMgr.m_equipWnd) {
        g_windowMgr.m_equipWnd->Invalidate();
    }
}

void UpdateKnownLocalCartState(bool active, int effectState = 0)
{
    g_localCartInfoKnown = true;
    ro::commerce::state.hasCart = active;
    if (!active) {
        g_localCartEffectStateMask = 0;
        return;
    }

    const int resolvedMask = effectState & kEffectStatePushCartMask;
    if (resolvedMask != 0) {
        g_localCartEffectStateMask = resolvedMask;
    } else if (g_localCartEffectStateMask == 0) {
        g_localCartEffectStateMask = 0x0008;
    }
}

void ApplyLocalCartStateToActor(CGameActor* actor)
{
    if (!actor || !g_localCartInfoKnown) {
        return;
    }

    const int oldEffectState = actor->m_effectState;
    int newEffectState = oldEffectState;
    const bool localCartActive = (g_localCartEffectStateMask & kEffectStatePushCartMask) != 0;
    bool needsPresentationRefresh = false;
    if (localCartActive) {
        newEffectState &= ~kEffectStatePushCartMask;
        newEffectState |= g_localCartEffectStateMask;
        needsPresentationRefresh = actor->m_cartEffect == nullptr;
    } else {
        newEffectState &= ~kEffectStatePushCartMask;
        needsPresentationRefresh = actor->m_cartEffect != nullptr;
    }

    if (newEffectState == oldEffectState && !needsPresentationRefresh) {
        return;
    }

    actor->m_effectState = newEffectState;
    const int presentationOldEffectState = (newEffectState != oldEffectState || !needsPresentationRefresh)
        ? oldEffectState
        : (localCartActive
            ? (oldEffectState & ~kEffectStatePushCartMask)
            : (oldEffectState | kEffectStatePushCartMask));
    RefreshActorEffectStatePresentation(actor, presentationOldEffectState);
    InvalidateCartUi();
    DbgLog("[GameMode] local cart fallback active=%d mask=0x%X old=0x%X new=0x%X\n",
        localCartActive ? 1 : 0,
        g_localCartEffectStateMask,
        oldEffectState,
        newEffectState);
}

void ClearPendingLocalHideSkillRequest()
{
    g_pendingLocalHideSkillRequest = {};
}


bool HasEffectStateFlag(int effectState, int mask)
{
    return (effectState & mask) != 0;
}

bool IsEffectStatePushCart(int effectState)
{
    return (effectState & kEffectStatePushCartMask) != 0;
}

bool IsEffectStatePushCartChanged(int effectState, int oldEffectState)
{
    return ((effectState ^ oldEffectState) & kEffectStatePushCartMask) != 0;
}

bool IsBabyCartJob(int job)
{
    return job == 4028 || job == 4033 || job == 4041;
}

int ResolvePushCartEffectType(const CGameActor& actor)
{
    const int effectState = actor.m_effectState;
    if ((effectState & 0x0008) != 0) {
        if (actor.m_job == 23) {
            return 0x15;
        }
        if (actor.m_job == 4045) {
            return 0x1E;
        }
        return IsBabyCartJob(actor.m_job) ? 0x19 : 1;
    }
    if ((effectState & 0x0080) != 0) {
        return IsBabyCartJob(actor.m_job) ? 0x1A : 0x10;
    }
    if ((effectState & 0x0100) != 0) {
        return IsBabyCartJob(actor.m_job) ? 0x1B : 0x11;
    }
    if ((effectState & 0x0200) != 0) {
        return IsBabyCartJob(actor.m_job) ? 0x1C : 0x12;
    }
    if ((effectState & 0x0400) != 0) {
        return IsBabyCartJob(actor.m_job) ? 0x1D : 0x13;
    }
    return 0;
}

void RecordLocalHideSkillRequest(u16 skillId, u32 targetGid)
{
    const int mask = ResolveHideSkillEffectStateMask(skillId);
    if (mask == 0 || !ro::session::IsLocalMapActor(targetGid)) {
        return;
    }

    CGameMode* gameMode = g_modeMgr.GetCurrentGameMode();
    CGameActor* actor = gameMode && gameMode->m_world ? gameMode->m_world->m_player : nullptr;
    const bool currentlyActive = actor && (actor->m_effectState & mask) != 0;

    g_pendingLocalHideSkillRequest.mask = mask;
    g_pendingLocalHideSkillRequest.expectedActive = !currentlyActive;
    g_pendingLocalHideSkillRequest.requestTick = timeGetTime();
}

void RefreshActorEffectStatePresentation(CGameActor* actor, int oldEffectState)
{
    if (!actor) {
        return;
    }

    const int effectState = actor->m_effectState;
    const bool hiding = HasEffectStateFlag(effectState, kEffectStateHidingMask);
    const bool specialHiding = HasEffectStateFlag(effectState, kEffectStateSpecialHidingMask);
    const bool burrow = HasEffectStateFlag(effectState, kEffectStateBurrowMask);
    const bool pushCartChanged = IsEffectStatePushCartChanged(effectState, oldEffectState);
    const bool hasPushCart = IsEffectStatePushCart(effectState);
    const bool bodyVisible = !(hiding || specialHiding || burrow);
    const bool fullyVisible = !(hiding || specialHiding);
    const bool suppressPushCart = hiding || specialHiding || burrow;
    const bool suppressFalcon = hiding || specialHiding || burrow;
    if (!actor->IsHideFadeActive(timeGetTime())) {
        actor->m_isVisibleBody = bodyVisible ? 1 : 0;
        actor->m_isVisible = fullyVisible ? 1 : 0;
        actor->m_shadowOn = bodyVisible ? 1 : 0;
    }

    // Ref SetAttrState only plays the sight wave. The orbit is effect 22,
    // relaunched by ProcessEffectState. Effect 601 is a separate skill visual.
    if ((pushCartChanged || suppressPushCart || !hasPushCart) && actor->m_cartEffect) {
        actor->SendMsg(actor, 52, 0, 0, 0);
    }

    if (hasPushCart && !suppressPushCart && !actor->m_cartEffect) {
        const int cartEffectType = ResolvePushCartEffectType(*actor);
        if (cartEffectType != 0) {
            actor->SendMsg(actor, 51, cartEffectType, 0, 0);
        }
    }

    // Ref CGameActor::SetAttrState sends messages101/102 when the Falcon
    // option changes. Runtime actor bootstrap applies state directly, so also
    // reconcile the attached Falcon when that path first creates the actor.
    const bool hasFalcon = HasEffectStateFlag(effectState, kEffectStateFalconMask);
    if ((!hasFalcon || suppressFalcon) && actor->m_birdEffect) {
        actor->SendMsg(actor, 102, 0, 0, 0);
    }
    if (hasFalcon && !suppressFalcon && !actor->m_birdEffect) {
        actor->SendMsg(actor, 101, 0, 0, 0);
    }

    const bool hadRuwach = HasEffectStateFlag(oldEffectState, kEffectStateRuwachMask);
    const bool hasRuwach = HasEffectStateFlag(effectState, kEffectStateRuwachMask);
    if (!hadRuwach && hasRuwach) {
        // Ref only plays the gain sound here. The orbit itself is the periodic effect-state relaunch of effect 33.
    }

    if (CPc* pcActor = dynamic_cast<CPc*>(actor)) {
        pcActor->InvalidateBillboard();
    }
}
constexpr u32 kNotifyEffectJobLevelUp = 1;
constexpr u32 kNotifyEffectBaseLevelUpSuperNovice = 7;
constexpr u32 kNotifyEffectJobLevelUpSuperNovice = 8;
constexpr u32 kNotifyEffectBaseLevelUpTaekwon = 9;
constexpr u32 kEffectIdRecoveryHp = 331;
constexpr u32 kEffectIdRecoverySp = 332;
constexpr u32 kMaxDirectEffectId = 60000; // Reference CAbleToMakeEffect::LaunchEffect, 0xEA60.
constexpr int kRecoveryNumberKind = 114;
constexpr u32 kRecoveryHpNumberColor = 0xFF00FF00u;
constexpr u32 kRecoverySpNumberColor = 0xFF0000FFu;
constexpr u32 kEffectIdBaseLevelUp = 371;
constexpr u32 kEffectIdJobLevelUp = 158;
constexpr u32 kEffectIdBaseLevelUpSuperNovice = 338;
constexpr u32 kEffectIdJobLevelUpSuperNovice = 337;
constexpr u32 kEffectIdBaseLevelUpTaekwon = 582;
constexpr u32 kLocalLevelUpNotifySuppressMs = 1200;

struct RemoteMoveApplyTrace {
    u32 lastClientTick = 0;
    u32 lastServerTick = 0;
};

std::map<u32, RemoteMoveApplyTrace> g_remoteMoveApplyTraceByGid;

u16 ReadLE16(const u8* data);
u32 ReadLE32(const u8* data);
float TileToWorldCoordX(const CWorld* world, int tileX);
float TileToWorldCoordZ(const CWorld* world, int tileY);
float ResolveActorHeight(const CWorld* world, float worldX, float worldZ);
void SnapRuntimeActorPosition(CGameMode& mode, CGameActor& actor, int tileX, int tileY, bool resetAction);
float PacketDirToRotationDegrees(int dir);
bool ApplySelfStatusUpdate(CGameMode& mode, u32 statusType, u32 value);
void InvalidateStatusWindows();
void InvalidateBasicInfoWindow();


int ResolveRecoveryEffectId(u32 statusType)
{
    switch (statusType) {
    case kStatusHp:
        return static_cast<int>(kEffectIdRecoveryHp);
    case kStatusSp:
        return static_cast<int>(kEffectIdRecoverySp);
    default:
        return -1;
    }
}

u32 ResolveRecoveryNumberColor(u32 statusType)
{
    return statusType == kStatusSp ? kRecoverySpNumberColor : kRecoveryHpNumberColor;
}

void EmitRecoveryNumber(CGameActor* sourceActor, CGameActor* targetActor, int amount, u32 color)
{
    if (!targetActor) {
        return;
    }

    targetActor->SendMsg(sourceActor ? sourceActor : targetActor,
        88,
        static_cast<int>(amount),
        static_cast<int>(color),
        kRecoveryNumberKind);
}

std::string ToLowerAsciiStatus(std::string value)
{
    std::transform(value.begin(), value.end(), value.begin(), [](unsigned char ch) {
        return static_cast<char>(std::tolower(ch));
    });
    return value;
}

void PlayBaseLevelUpPresentation(CGameMode& mode)
{
    // Ref/GameModePacket.cpp Zc_Par_Change (0x596E03).
    PlayWave("levelup.wav", 0.0f, 0.0f, 0.0f);

    g_windowMgr.MakeWindow(UIWindowMgr::WID_NOTIFYLEVELUPWND);
}

void PlayJobLevelUpPresentation(CGameMode& mode)
{
    g_windowMgr.MakeWindow(UIWindowMgr::WID_NOTIFYJOBLEVELUPWND);
}

void RecordLocalLevelUpEffect(u32 effectId)
{
    g_lastLocalLevelUpEffectId = effectId;
    g_lastLocalLevelUpEffectTick = GetTickCount();
}

// Deduplicate base/job level-up VFX+SFX when both ZC_NOTIFY_EFFECT and self status update spawn the same effect
// (e.g. notify effect=371 then local base level-up effect=371 — second spawn replays angel.str startup audio).
static bool ShouldSuppressDuplicateLevelUpEffect(u32 effectId)
{
    const u32 elapsed = GetTickCount() - g_lastLocalLevelUpEffectTick;
    return g_lastLocalLevelUpEffectId == effectId && elapsed <= kLocalLevelUpNotifySuppressMs;
}

bool ShouldSuppressSelfNotifyEffect(u32 actorId, u32 effectId)
{
    if (!ro::session::IsLocalMapActor(actorId)) {
        return false;
    }

    return ShouldSuppressDuplicateLevelUpEffect(effectId);
}

u32 ResolveLocalBaseLevelUpEffectId(const CGameMode& mode)
{
    const CPlayer* player = mode.m_world ? mode.m_world->m_player : nullptr;
    const int job = player ? player->m_job : g_session.m_playerJob;
    if (job == 23 || job == 4046) {
        return kEffectIdBaseLevelUpSuperNovice;
    }
    if (job == 4047 || job == 4048 || job == 4049 || job == 4050 || job == 4051) {
        return kEffectIdBaseLevelUpTaekwon;
    }
    return kEffectIdBaseLevelUp;
}

u32 ResolveLocalJobLevelUpEffectId(const CGameMode& mode)
{
    const CPlayer* player = mode.m_world ? mode.m_world->m_player : nullptr;
    const int job = player ? player->m_job : g_session.m_playerJob;
    if (job == 23 || job == 4046) {
        return kEffectIdJobLevelUpSuperNovice;
    }
    return kEffectIdJobLevelUp;
}

void SyncSessionAppearanceToLocalPlayer(CGameMode& mode)
{
    if (!mode.m_world || !mode.m_world->m_player) {
        return;
    }

    CPlayer* player = mode.m_world->m_player;
    player->m_job = g_session.m_playerJob;
    player->m_headType = g_session.m_playerHead;
    player->m_bodyPalette = g_session.m_playerBodyPalette;

    if (CPc* pcActor = dynamic_cast<CPc*>(player)) {
        pcActor->m_head = g_session.m_playerHead;
        pcActor->m_headPalette = g_session.m_playerHeadPalette;
        pcActor->m_weapon = g_session.m_playerWeapon;
        pcActor->m_shield = g_session.m_playerShield;
        pcActor->m_accessory = g_session.m_playerAccessory;
        pcActor->m_accessory2 = g_session.m_playerAccessory2;
        pcActor->m_accessory3 = g_session.m_playerAccessory3;
        pcActor->InvalidateBillboard();
    }
}

CGameActor* ResolveSkillPacketActor(CGameMode& mode, u32 aid)
{
    if (mode.m_world == nullptr) {
        return nullptr;
    }
    CGameActor* player = mode.m_world->m_player;
    if (ro::session::IsLocalMapActor(aid)
        || (player != nullptr && aid == player->m_gid)) {
        return player;
    }
    return mode.m_world->GetGameActorByAID(aid);
}

CGameActor* ResolveSkillAnnouncementSource(CGameMode& mode, u32 aid)
{
    // Cast and ground-skill announcements use the negated account ID in the disguised SELF copy.
    const u32 localAid = g_session.m_aid;
    if (mode.m_world != nullptr && localAid != 0 && aid == (u32{0} - localAid)) {
        return mode.m_world->m_player;
    }
    return ResolveSkillPacketActor(mode, aid);
}

void HandleNpcShowEfstUpdate(CGameMode& mode, const PacketView& packet)
{
    // Ref ZC_NPC_SHOWEFST_UPDATE (0x028A): id.L@2, effectState.L@6,
    // level.L@10, showEFST.L@14. OPTION remains owned by the attribute-state path.
    if (!packet.data || packet.packetLength != 18) {
        return;
    }

    const u32 actorId = ReadLE32(packet.data + 2);
    const int effectState = static_cast<int>(ReadLE32(packet.data + 6));
    const int level = static_cast<int>(ReadLE32(packet.data + 10));
    const u32 showEfst = ReadLE32(packet.data + 14);
    CGameActor* actor = ResolveSkillPacketActor(mode, actorId);
    if (!actor) {
        return;
    }

    if (level == 99 && !HasEffectStateFlag(effectState, kEffectStateSpecialHidingMask)) {
        actor->SendMsg(actor, 126, 0, 0, 0);
    }
    actor->SetShowEfst(showEfst);
}

CSkill* ResolveSkillPacketUnit(CGameMode& mode, u32 aid)
{
    return mode.m_world ? mode.m_world->GetSkillByAID(aid) : nullptr;
}

void HandleNotifyEffect(CGameMode& mode, const PacketView& packet)
{
    if (!packet.data || packet.packetLength != 10) {
        return;
    }

    if (packet.packetId != ro::net::GetActiveMapReceiveProfile().notifyEffectBasic) {
        return;
    }

    const u32 actorId = ReadLE32(packet.data + 2);
    if (actorId == 0) {
        return;
    }
    const u32 effectType = ReadLE32(packet.data + 6);
    CGameActor* actor = ResolveSkillPacketActor(mode, actorId);
    if (!actor) {
        DbgLog("[GameMode] notify effect unresolved actor=%u type=%u\n",
            static_cast<unsigned int>(actorId),
            static_cast<unsigned int>(effectType));
        return;
    }

    u32 effectId = 0;
    switch (effectType) {
    case kNotifyEffectBaseLevelUp:
        effectId = kEffectIdBaseLevelUp;
        break;
    case kNotifyEffectBaseLevelUpSuperNovice:
        effectId = kEffectIdBaseLevelUpSuperNovice;
        break;
    case kNotifyEffectBaseLevelUpTaekwon:
        effectId = kEffectIdBaseLevelUpTaekwon;
        break;
    case kNotifyEffectJobLevelUp:
        effectId = kEffectIdJobLevelUp;
        break;
    case kNotifyEffectJobLevelUpSuperNovice:
        effectId = kEffectIdJobLevelUpSuperNovice;
        break;
    case 2: // Refine failure.
        effectId = 155;
        break;
    case 3: // Refine success.
        effectId = 154;
        break;
    case 4: // The reference sets a game-over flag without visible feedback here.
        return;
    case 5: // Pharmacy success.
        effectId = 305;
        break;
    case 6: // Pharmacy failure.
        effectId = 306;
        break;
    default:
        DbgError("[GameMode] unhandled notify effect type=%u actor=%u\n",
            static_cast<unsigned int>(effectType),
            static_cast<unsigned int>(actorId));
        return;
    }

    const bool levelUp = effectType == kNotifyEffectBaseLevelUp || effectType == kNotifyEffectJobLevelUp
        || effectType >= kNotifyEffectBaseLevelUpSuperNovice;
    if (levelUp && ShouldSuppressSelfNotifyEffect(actorId, effectId)) {
        DbgLog("[GameMode] notify effect suppressed actor=%u type=%u effect=%u\n",
            static_cast<unsigned int>(actorId),
            static_cast<unsigned int>(effectType),
            static_cast<unsigned int>(effectId));
        return;
    }

    DbgLog("[GameMode] notify effect actor=%u type=%u effect=%u self=%d\n",
        static_cast<unsigned int>(actorId),
        static_cast<unsigned int>(effectType),
        static_cast<unsigned int>(effectId),
        actor == (mode.m_world ? static_cast<CGameActor*>(mode.m_world->m_player) : nullptr));
    if (levelUp) {
        LaunchLevelUpEffect(actor, effectId);
        if (ro::session::IsLocalMapActor(actorId)) {
            RecordLocalLevelUpEffect(effectId);
        }
    } else {
        actor->LaunchEffect(static_cast<int>(effectId), vector3d{}, 0.0f);
    }
}

void HandleNotifyEffect2(CGameMode& mode, const PacketView& packet)
{
    if (!packet.data || packet.packetLength != 10) {
        return;
    }

    if (packet.packetId != ro::net::GetActiveMapReceiveProfile().notifyEffectDirect) {
        return;
    }

    const u32 actorId = ReadLE32(packet.data + 2);
    const u32 effectId = ReadLE32(packet.data + 6);
    if (actorId == 0 || effectId > kMaxDirectEffectId) {
        return;
    }
    CGameActor* actor = ResolveSkillPacketActor(mode, actorId);
    if (!actor) {
        DbgLog("[GameMode] notify effect2 unresolved actor=%u effect=%u\n",
            static_cast<unsigned int>(actorId),
            static_cast<unsigned int>(effectId));
        return;
    }

    DbgLog("[GameMode] notify effect2 actor=%u effect=%u self=%d\n",
        static_cast<unsigned int>(actorId),
        static_cast<unsigned int>(effectId),
        actor == (mode.m_world ? static_cast<CGameActor*>(mode.m_world->m_player) : nullptr));

    if (!actor->LaunchEffect(static_cast<int>(effectId), vector3d{ 0.0f, 0.0f, 0.0f }, 0.0f)) {
        DbgError("[GameMode] notify effect2 launch failed actor=%u effect=%u\n",
            static_cast<unsigned int>(actorId),
            static_cast<unsigned int>(effectId));
    }
}

void HandleSpirits(CGameMode& mode, const PacketView& packet)
{
    if (!packet.data || packet.packetLength < 8 || packet.packetId != 0x01D0 || !g_session.m_isEffectOn) {
        return;
    }

    const u32 aid = ReadLE32(packet.data + 2);
    CGameActor* actor = ResolveSkillPacketActor(mode, aid);
    if (!actor) {
        return;
    }

    // Canonical GetJob transforms other job IDs, never 4038 or 24; these two
    // comparisons are therefore equivalent while all other jobs use the default.
    const int job = actor->m_job;
    const int effectId = job == 4038 ? 504 : (job == 24 ? 629 : 228);
    actor->SendMsg(nullptr, 109, effectId, 0, 0);

    if (aid == 0) {
        return;
    }

    const bool hidden = HasEffectStateFlag(actor->m_effectState, kEffectStateBurrowMask)
        || HasEffectStateFlag(actor->m_effectState, kEffectStateHidingMask);
    if (hidden) {
        actor->SendMsg(nullptr, 109, effectId, 0, 0);
        return;
    }

    CRagEffect* effect = actor->LaunchEffect(effectId, vector3d{ 0.0f, 0.0f, 0.0f }, 0.0f);
    const vector3d position{ static_cast<float>(static_cast<s16>(ReadLE16(packet.data + 6))), 0.0f, 0.0f };
    if (effect) {
        // The executable initializes only X before sending this vector. The
        // reconstructed client uses deterministic zeroes for the untouched axes.
        effect->SendMsg(nullptr, 14, reinterpret_cast<msgparam_t>(&position), 0, 0);
    }
}

void HandleSpiritCharms(CGameMode& mode, const PacketView& packet)
{
    if (!packet.data || packet.packetLength < 10 || packet.packetId != 0x08CF) return;
    auto* actor = ResolveSkillPacketActor(mode,ReadLE32(packet.data+2));
    if (!actor) return;
    const int type = ReadLE16(packet.data+6);
    const int count = ReadLE16(packet.data+8);
    auto& charms = actor->m_spiritCharms;
    if (count == 0 && charms.count && !charms.consumed) {
        charms.consumed = timeGetTime();
    } else if (type >= 1 && type <= 4 && count >= 1 && count <= 10) {
        charms = {type,count,{}};
    } else {
        charms = {};
    }
}

void HandleSpirits2(CGameMode& mode, const PacketView& packet)
{
    if (!packet.data || packet.packetLength < 8 || packet.packetId != 0x01E1 || !g_session.m_isEffectOn) {
        return;
    }

    const u32 aid = ReadLE32(packet.data + 2);
    CGameActor* actor = ResolveSkillPacketActor(mode, aid);
    if (!actor) {
        return;
    }

    // Canonical GetJob transforms other job IDs, never 4038 or 24; these two
    // comparisons are therefore equivalent while all other jobs use the default.
    const int job = actor->m_job;
    const int effectId = job == 4038 ? 504 : (job == 24 ? 629 : 228);
    const bool hidden = HasEffectStateFlag(actor->m_effectState, kEffectStateBurrowMask)
        || HasEffectStateFlag(actor->m_effectState, kEffectStateHidingMask);
    if (hidden) {
        actor->SendMsg(nullptr, 109, effectId, 0, 0);
        return;
    }

    if (!EffectExists(actor, effectId) && aid != 0) {
        vector3d position{};
        const vector3d offset{};
        CRagEffect* effect = actor->LaunchEffect(effectId, offset, 0.0f);
        position.x = static_cast<float>(static_cast<s16>(ReadLE16(packet.data + 6)));
        if (effect) {
            effect->SendMsg(nullptr, 14, reinterpret_cast<msgparam_t>(&position), 0, 0);
        }
    }
}

void HandleDevotionList(CGameMode& mode, const PacketView& packet)
{
    if (!packet.data || packet.packetLength < 28 || packet.packetId != 0x01CF || !g_session.m_isEffectOn) {
        return;
    }

    const u32 devoterAid = ReadLE32(packet.data + 2);
    CGameActor* devoter = ResolveSkillPacketActor(mode, devoterAid);

    if (!devoter) {
        return;
    }

    for (int index = 0; index < 5; ++index) {
        devoter->SendMsg(nullptr, 109, 232, 0, 0);
    }

    // The server owns link range and sends a replacement when a link ends.
    for (int index = 0; index < 5; ++index) {
        const u32 devoteeAid = ReadLE32(packet.data + 6 + index * 4);
        if (devoteeAid == 0) {
            continue;
        }

        if (CRagEffect* effect = devoter->LaunchEffect(232, vector3d{}, 0.0f)) {
            effect->SetDevotionTargetAid(devoteeAid);
        }
    }
}

void InvalidateWindowTree(UIWindow* window)
{
    if (!window) {
        return;
    }
    window->Invalidate();
    for (UIWindow* child : window->m_children) {
        InvalidateWindowTree(child);
    }
}

void InvalidateBasicInfoWindow()
{
    InvalidateWindowTree(g_windowMgr.m_basicInfoWnd);
}

void AdvanceEffectStatusRandomState()
{
    // The canonical ChangeXorValue uses this number of rand() calls to rotate
    // encoded HP/SP slots. This client keeps those values directly on CPlayer,
    // so preserve the shared RNG sequence while using the direct representation.
    static bool initialized = false;
    if (!initialized) {
        initialized = true;
        for (int index = 0; index < 5; ++index) {
            std::rand();
        }
    }
    for (int index = 0; index < 5; ++index) {
        std::rand();
    }
    for (int index = 0; index < 12; ++index) {
        std::rand();
    }
}

void HandleNotifyEffect3(CGameMode& mode, const PacketView& packet)
{
    if (!packet.data || packet.packetLength != 14) {
        return;
    }

    const u32 actorId = ReadLE32(packet.data + 2);
    if (actorId == 0) {
        return;
    }
    const u32 effectId = ReadLE32(packet.data + 6);
    const u32 value = ReadLE32(packet.data + 10);
    CGameActor* actor = ResolveSkillPacketActor(mode, actorId);
    if (!actor) {
        return;
    }

    if (actorId == g_session.m_aid && (effectId == kEffectIdRecoveryHp || effectId == kEffectIdRecoverySp)) {
        AdvanceEffectStatusRandomState();
        const bool hp = effectId == kEffectIdRecoveryHp;
        const auto& vitals = g_session.GetCharacterVitals();
        const u32 previousValue = hp ? vitals.hp : vitals.sp;
        // The reference adds the wire dword to the decoded session value.
        const u32 updatedValue = previousValue + value;
        ApplySelfStatusUpdate(mode, hp ? kStatusHp : kStatusSp, updatedValue);
        if (updatedValue != previousValue) {
            InvalidateBasicInfoWindow();
        }
    }

    u32 color = 0xFF0000FFu;
    switch (effectId) {
    case 331:
        color = 0xFF00FF00u;
        break;
    case 332:
        break;
    case 657:
        color = 0xFF00FF00u;
        break;
    case 658:
        break;
    case 659:
        color = 0xFFFF0000u;
        break;
    case 660:
        color = 0xFFFF00FFu;
        break;
    case 661:
        color = 0xFF000000u;
        break;
    case 662:
        color = 0xFFFFFFFFu;
        break;
    case 663:
        color = 0xFFFFFF00u;
        break;
    case 664:
        color = 0xFFFF55B1u;
        break;
    default:
        break;
    }

    actor->SendMsg(actor, 88, static_cast<s32>(value), static_cast<s32>(color), 114);
    if (effectId <= kMaxDirectEffectId) {
        actor->LaunchEffect(static_cast<int>(effectId), vector3d{}, 0.0f);
    }
}

void ClearLocalDisguiseCastPose(CGameMode& mode, const CGameActor* source);
CGameActor* MirrorLocalDisguiseSkillPose(CGameMode& mode, const CGameActor* source, u32 freezeMs = 0);

void HandleSkillCastCancel(CGameMode& mode, const PacketView& packet)
{
    if (!packet.data || packet.packetLength != 6 || mode.m_world == nullptr) {
        return;
    }

    const u32 actorId = ReadLE32(packet.data + 2);
    if (!actorId) return;
    CGameActor* actor = actorId == g_session.m_aid ? mode.m_world->m_player : mode.m_world->GetGameActorByAID(actorId);
    if (actor == nullptr) {
        return;
    }

    modern_skill::cancel(*actor);
    actor->SendMsg(actor, 84, 0, 0, 0);
    actor->SendMsg(actor, 87, 0, 0, 0);
    actor->SendMsg(actor, 83, 0, 0, 0);
    actor->ClearCastMotionFreeze();
    if (actor->m_stateId == kGameActorCastingStateId || actor->m_stateId == kGameActorCastingLoopStateId) {
        actor->m_isMotionFreezed = 0;
        actor->SetState(0);
    }
    ClearLocalDisguiseCastPose(mode, actor);
}

// Ref/GameModePacket.cpp:25976-26125 (0x5A85D0), clif.c:7976.
// Ref runtime-wave: 0x5A8845 0x5A88C7 (name bytes from packet + 2).
// TEST_BODY_BEGIN server_sound_packet_family
void HandleSound(CGameMode& mode, const PacketView& packet)
{
    if (!packet.data || packet.packetLength < 35) {
        return;
    }
    const char* bytes = reinterpret_cast<const char*>(packet.data + 2);
    size_t length = 0;
    while (length < 24 && bytes[length] != '\0') {
        ++length;
    }
    const std::string name(bytes, length);
    const u8 action = packet.data[26];
    const u32 aid = ReadLE32(packet.data + 31);
    if (action == 0) {
        CGameActor* actor = ResolveSkillPacketActor(mode, aid);
        if (actor && mode.m_world->m_player) {
            const vector3d& player = mode.m_world->m_player->m_pos;
            // The reference sound packet uses player - actor, with y = 0.
            PlayWave(name.c_str(), player.x - actor->m_pos.x, 0.0f, player.z - actor->m_pos.z);
        } else {
            PlayWave(name.c_str(), 0.0f, 0.0f, 0.0f);
        }
    } else if (action == 1) {
        PLAY_WAVE_INFO info{};
        info.wavName = name;
        info.term = ReadLE32(packet.data + 27);
        info.nAID = aid;
        info.endTick = timeGetTime() + info.term;
        mode.m_playWaveList.push_back(info);
        PlayWave(name.c_str(), 0.0f, 0.0f, 0.0f);
    } else if (action == 2) {
        const auto found = std::find_if(mode.m_playWaveList.begin(), mode.m_playWaveList.end(),
            [&](const PLAY_WAVE_INFO& info) { return info.wavName == name; });
        if (found != mode.m_playWaveList.end()) {
            mode.m_playWaveList.erase(found);
        }
    }
}

// Ref/GameModePacket.cpp:10258-10273 (0x5A8900).
void HandleComboDelay(CGameMode& mode, const PacketView& packet)
{
    if (!packet.data || packet.packetLength < 10) {
        return;
    }
    const u32 aid = ReadLE32(packet.data + 2);
    const u32 delay = ReadLE32(packet.data + 6);
    CGameActor* actor = ResolveSkillPacketActor(mode, aid);
    g_session.SetForceAnimEndTick(actor ? actor->m_gid : aid, delay);
    if (actor) {
        actor->SetForceAnimEndTick(delay);
    }
}

void RefreshPacketBladeStop(CGameMode& mode, u32 gid)
{
    CGameActor* actor = ResolveSkillPacketActor(mode, gid);
    if (!actor) return;

    bool source = false;
    bool target = false;
    for (const auto& pair : mode.m_bladeStopPairs) {
        source |= pair.source == gid;
        target |= pair.target == gid;
    }
    actor->SetPacketBladeStop(source, target);
}

enum class BladeStopRetirement { Actor, CursedCircleCaster, CursedCircleTarget };

void RetirePacketBladeStopActor(CGameMode& mode, u32 gid, BladeStopRetirement reason = BladeStopRetirement::Actor)
{
    if (reason != BladeStopRetirement::CursedCircleCaster) {
        mode.m_pendingCursedCircleTargets.erase(gid);
    }
    auto& pairs = mode.m_bladeStopPairs;
    bool changed = false;
    for (auto it = pairs.begin(); it != pairs.end();) {
        const bool source = it->source == gid && reason != BladeStopRetirement::CursedCircleTarget;
        const bool target = it->target == gid && reason != BladeStopRetirement::CursedCircleCaster;
        if ((!source && !target) || (reason != BladeStopRetirement::Actor && !it->cursedCircle)) {
            ++it;
            continue;
        }
        const u32 partner = source ? it->target : it->source;
        it = pairs.erase(it);
        changed = true;
        RefreshPacketBladeStop(mode, partner);
    }
    if (changed) {
        RefreshPacketBladeStop(mode, gid);
    }
}

// Ref/GameModePacket.cpp:8808-8876 (0x5A8400).
void HandleBladeStop(CGameMode& mode, const PacketView& packet)
{
    if (!packet.data || packet.packetLength < 14 || !mode.m_world) {
        return;
    }
    const u32 sourceAid = ReadLE32(packet.data + 2);
    const u32 targetAid = ReadLE32(packet.data + 6);
    const CGameActor* source = ResolveSkillPacketActor(mode, sourceAid);
    const CGameActor* target = ResolveSkillPacketActor(mode, targetAid);
    const u32 sourceGid = source ? source->m_gid : sourceAid;
    const u32 targetGid = target ? target->m_gid : targetAid;
    auto& pairs = mode.m_bladeStopPairs;
    auto pair = std::find_if(pairs.begin(), pairs.end(), [&](const auto& entry) {
        return entry.source == sourceGid && entry.target == targetGid;
    });
    if (ReadLE32(packet.data + 10)) {
        if (!source || !target || source == target) return;
        // The server announces the Cursed Circle target status before activating the pair.
        const bool cursedCircle = mode.m_pendingCursedCircleTargets.erase(targetGid) != 0;
        if (pair != pairs.end()) {
            pair->cursedCircle |= cursedCircle;
            return;
        }
        pairs.push_back({sourceGid, targetGid, cursedCircle});
    } else {
        // The status that ends first can emit the active pair in reverse order.
        if (pair == pairs.end()) {
            pair = std::find_if(pairs.begin(), pairs.end(), [&](const auto& entry) {
                return entry.source == targetGid && entry.target == sourceGid;
            });
        }
        if (pair == pairs.end()) return;
        pairs.erase(pair);
    }
    RefreshPacketBladeStop(mode, sourceGid);
    RefreshPacketBladeStop(mode, targetGid);
}

// TEST_BODY_END server_sound_packet_family
void HandleIgnorePacket(CGameMode&, const PacketView&)
{
}

void ApplyActorStatusVisual(CGameMode& mode, int statusType, u32 actorId, int flag, bool local, u32 remainingMs, u32 value1)
{
    if (!mode.m_world || actorId == 0) {
        return;
    }

    // Ref Zc_Msg_State_Change sends actor message 110 for every other actor.
    // That message is what starts Energy Coat's blue blur (effect 166). The
    // 2008 handler skipped the local aid, so the caster never saw the aura.
    CGameActor* actor = nullptr;
    if (local) {
        actor = mode.m_world->m_player;
    } else {
        actor = mode.m_world->GetGameActorByAID(actorId);
    }
    if (!actor) {
        return;
    }

    constexpr int cursedCircleCasterStatus = 416;
    constexpr int cursedCircleTargetStatus = 417;
    if (statusType == cursedCircleTargetStatus) {
        if (flag) {
            mode.m_pendingCursedCircleTargets.insert(actor->m_gid);
        } else {
            RetirePacketBladeStopActor(mode, actor->m_gid, BladeStopRetirement::CursedCircleTarget);
        }
    } else if (statusType == cursedCircleCasterStatus && !flag) {
        RetirePacketBladeStopActor(mode, actor->m_gid, BladeStopRetirement::CursedCircleCaster);
    }

    if (flag && statusType >= 1667 && statusType <= 1670 && (!local || !g_session.IsStatusIconActive(statusType)))
        modern_skill::charmPower(*actor,statusType);
    modern_skill::status(*actor,statusType,flag != 0,remainingMs,value1);
    actor->SendMsg(actor, 110, statusType, flag, 0);
}

void ApplyStatusIconPacket(CGameMode& mode, int statusType, u32 actorId, int flag, u32 remainingMs, u32 value1 = 0)
{
    const bool local = ro::session::IsLocalMapActor(actorId);
    // rAthena broadcasts EFST_SKE to the area. Only our own map actor
    // controls lighting, even when the status arrives before player creation.
    if (statusType == 160) {
        if (!local) return;
        g_session.SetActiveStatusIcon(statusType, flag != 0, 0);
        if (mode.m_world) mode.m_world->SetNightMode(flag != 0);
        DbgLog("[Status] night mode active=%d actor=%u\n", flag, actorId);
        return;
    }
    ApplyActorStatusVisual(mode, statusType, actorId, flag, local, remainingMs, value1);

    if (!local) return;

    const bool active = flag != 0;
    g_session.SetActiveStatusIcon(statusType, active, remainingMs, value1);
    if (statusType >= 316)
        DbgLog("[Status] local type=%d active=%d duration=%u ms\n",statusType,int(active),remainingMs);
    if (statusType==34) {
        DbgLog("[Status] local Hallucination active=%d duration=%u ms (damage display values are supplied by the server)\n",
            active?1:0,remainingMs);
    }
}

void HandlePacket0196(CGameMode& mode, const PacketView& packet)
{
    if (!packet.data || packet.packetLength != 9 || packet.data[8] > 1) return;

    const int statusType = static_cast<int>(ReadLE16(packet.data + 2));
    const u32 actorId = ReadLE32(packet.data + 4);
    if (statusType == 0xffff || actorId == 0) return; // EFST_BLANK has no icon.
    // The selected server uses the map block ID, which is the AID for a player.
    ApplyStatusIconPacket(mode, statusType, actorId, packet.data[8], 0);
}

void HandlePacket043F(CGameMode& mode, const PacketView& packet)
{
    if (!packet.data || packet.packetLength != 25 || packet.data[8] > 1) {
        return;
    }

    const int statusType = static_cast<int>(ReadLE16(packet.data + 2));
    const u32 actorId = ReadLE32(packet.data + 4);
    if (statusType == 0xffff || actorId == 0) return;
    const int flag = static_cast<int>(packet.data[8]);
    const s32 wireDuration = static_cast<s32>(ReadLE32(packet.data + 9));
    // The historical client treats 9999 as the indefinite-status marker.
    const u32 remainingMs = wireDuration > 0 && wireDuration != 9999 ? static_cast<u32>(wireDuration) : 0;
    ApplyStatusIconPacket(mode, statusType, actorId, flag, remainingMs, ReadLE32(packet.data + 13));
}

void MakePotionEffect(CGameMode& mode, unsigned int itemId, u32 actorId)
{
    if (!mode.m_world) return;
    const bool local = actorId == g_session.m_aid;
    CGameActor* actor = local ? mode.m_world->m_player : mode.m_world->GetGameActorByAID(actorId);
    if(!actor)return;
    const auto feedback=ro::item::GetUseFeedback(itemId);
    // Primary only announces EXP-item notices to the exact local AID with a player.
    if (local) {
        const auto notice=g_ttemmgr.GetItemUseNotice(itemId);
        if(!notice.empty())g_windowMgr.PushSourceChatEvent(notice.c_str(),0x0000ffffu,6, ro::chat::NoticeRoute::Normal, ro::chat::NoticeType::Status);
    }
    if(feedback.sound)PlayWave(feedback.sound,0.0f,0.0f,0.0f);
    if(feedback.extraEffectId>0)actor->LaunchEffect(feedback.extraEffectId,vector3d{},0.0f);
    if(feedback.effectId<=0)return;
    // Message109 removes one matching owner entry; repeat until all old copies end.
    while(std::any_of(actor->m_effectList.begin(),actor->m_effectList.end(),[&](const CRagEffect* effect){
        return effect&&effect->GetEffectType()==feedback.effectId;
    }))actor->SendMsg(actor,109,feedback.effectId,0,0);
    if(!actor->LaunchEffect(feedback.effectId,vector3d{},0.0f))
        DbgError("[GameMode] potion effect launch failed itemId=%u actor=%u effect=%d\n",itemId,actorId,feedback.effectId);
}

void ApplyInventoryRemainingAmount(unsigned int itemIndex,int remainingAmount)
{
    const ITEM_INFO* existing=g_session.GetInventoryItemByIndex(itemIndex);
    if (!existing) return;
    if (remainingAmount==0) {
        g_session.RemoveInventoryItem(itemIndex,0);
        return;
    }
    ITEM_INFO updated=*existing;
    updated.m_num=remainingAmount;
    g_session.SetInventoryItem(updated);
}

void RefreshInventoryDependentWindows();

void HandleUseItemAck2(CGameMode& mode, const PacketView& packet)
{
    if (!packet.data || packet.packetLength != 13) {
        return;
    }

    if (!ro::net::IsActiveExtendedUseItemAckPacket(packet.packetId)) {
        return;
    }

    const unsigned int itemIndex = static_cast<unsigned int>(ReadLE16(packet.data + 2));
    const unsigned int itemId = static_cast<unsigned int>(ReadLE16(packet.data + 4));
    const unsigned int actorId = ReadLE32(packet.data + 6);
    const int remainingAmount = static_cast<int>(ReadLE16(packet.data + 10));
    if (itemIndex - ro::item_snapshot::kFirstInventoryIndex >= ro::item_snapshot::kInventorySlots
        || !itemId || !actorId || remainingAmount > ro::item_snapshot::kMaxStackAmount || packet.data[12] > 1) {
        return;
    }
    const bool ok = packet.data[12] != 0;
    const bool local = actorId == g_session.m_aid;

    if (local) {
        const auto* item = g_session.GetInventoryItemByIndex(itemIndex);
        if (item && item->GetItemId() == itemId) {
            if (mode.m_waitingUseItemAck == itemIndex) mode.m_waitingUseItemAck = 0;
            if (ok) {
                ApplyInventoryRemainingAmount(itemIndex, remainingAmount);
                RefreshInventoryDependentWindows();
            }
        }
    }

    if (ok) {
        MakePotionEffect(mode, itemId, actorId);
    }

    DbgLog("[GameMode] use item ack2 index=%u itemId=%u actor=%u amount=%d ok=%d self=%d\n",
        itemIndex,
        itemId,
        actorId,
        remainingAmount,
        ok ? 1 : 0,
        local ? 1 : 0);
}

void HandleUseItemAck(CGameMode& mode, const PacketView& packet)
{
    if (!packet.data || packet.packetLength != 7) {
        return;
    }

    if (packet.packetId != ro::net::GetActiveMapReceiveProfile().useItemAckBasic) {
        return;
    }

    const unsigned int itemIndex = static_cast<unsigned int>(ReadLE16(packet.data + 2));
    const int remainingAmount = static_cast<int>(ReadLE16(packet.data + 4));
    if (itemIndex - ro::item_snapshot::kFirstInventoryIndex >= ro::item_snapshot::kInventorySlots
        || remainingAmount > ro::item_snapshot::kMaxStackAmount || packet.data[6] > 1) {
        return;
    }
    const bool ok = packet.data[6] != 0;
    const ITEM_INFO* item = g_session.GetInventoryItemByIndex(itemIndex);

    if (mode.m_waitingUseItemAck == itemIndex) mode.m_waitingUseItemAck = 0;

    if (ok) {
        const bool recovery=item&&item->m_itemIndex!=0&&item->GetItemId()>500&&item->GetItemId()<600;
        ApplyInventoryRemainingAmount(itemIndex,remainingAmount);
        RefreshInventoryDependentWindows();
        if(recovery&&mode.m_world&&mode.m_world->m_player)
            mode.m_world->m_player->SendMsg(mode.m_world->m_player,20,0,0,0);
    }

    DbgLog("[GameMode] use item ack index=%u amount=%d ok=%d\n",
        itemIndex,
        remainingAmount,
        ok ? 1 : 0);
}

void RefreshInventoryDependentWindows()
{
    g_windowMgr.RefreshInventoryItemBindings();
    if (g_windowMgr.m_itemInfoWnd) {
        g_windowMgr.m_itemInfoWnd->Invalidate();
    }
    if (g_windowMgr.m_itemWnd) {
        g_windowMgr.m_itemWnd->Invalidate();
    }
    if (g_windowMgr.m_equipWnd) {
        g_windowMgr.m_equipWnd->Invalidate();
    }
    if (g_windowMgr.m_shortCutWnd) {
        g_windowMgr.m_shortCutWnd->Invalidate();
    }
}

void ShowItemCompositionWindow(unsigned int cardItemIndex, const std::vector<unsigned int>& itemIndices)
{
    UIItemCompositionWnd* const window = dynamic_cast<UIItemCompositionWnd*>(g_windowMgr.MakeWindow(UIWindowMgr::WID_ITEMCOMPOSITIONWND));
    if (!window) {
        return;
    }

    window->SetCardItemIndex(cardItemIndex);
    window->SetEquipmentItemIndices(itemIndices);
}

void ShowIdentifyWindow(const std::vector<unsigned int>& itemIndices)
{
    UIItemIdentifyWnd* const window = dynamic_cast<UIItemIdentifyWnd*>(g_windowMgr.MakeWindow(UIWindowMgr::WID_ITEMIDENTIFYWND));
    if (!window) {
        return;
    }
    window->SetIdentifyItemIndices(itemIndices);
}

void HandleItemIdentifyList(CGameMode& mode, const PacketView& packet)
{
    if (!packet.data || packet.packetLength < 6 || ReadLE16(packet.data + 2) != packet.packetLength
        || ((packet.packetLength - 4) % 2) != 0) {
        return;
    }

    std::vector<unsigned int> itemIndices;
    const int count = (packet.packetLength - 4) / 2;
    if (count > ro::item_snapshot::kInventorySlots) return;
    std::array<bool, ro::item_snapshot::kInventorySlots> seen{};
    itemIndices.reserve(static_cast<size_t>(count));
    for (int index = 0; index < count; ++index) {
        const unsigned int itemIndex = static_cast<unsigned int>(ReadLE16(packet.data + 4 + index * 2));
        const auto slot = itemIndex - ro::item_snapshot::kFirstInventoryIndex;
        if (slot >= seen.size() || seen[slot]) return;
        seen[slot] = true;
        itemIndices.push_back(itemIndex);
    }

    // A new server menu follows any previous identification result on this stream.
    mode.ClearItemIdentification();
    ShowIdentifyWindow(itemIndices);
    DbgLog("[GameMode] item identify list count=%d\n", static_cast<int>(itemIndices.size()));
}

void HandleItemIdentifyAck(CGameMode& mode, const PacketView& packet)
{
    if (!packet.data || packet.packetLength != 5) {
        return;
    }

    const unsigned int itemIndex = static_cast<unsigned int>(ReadLE16(packet.data + 2));
    const unsigned int result = static_cast<unsigned int>(packet.data[4]);
    if (itemIndex - ro::item_snapshot::kFirstInventoryIndex >= ro::item_snapshot::kInventorySlots || result > 1) return;
    const auto* existing = g_session.GetInventoryItemByIndex(itemIndex);
    if (mode.m_pendingIdentifyIndex == itemIndex) {
        const auto expectedId = mode.m_pendingIdentifyItemId;
        mode.m_pendingIdentifyIndex = mode.m_pendingIdentifyItemId = 0;
        if (!existing || existing->GetItemId() != expectedId) return;
    }
    if (result == 0) {
        if (!existing || existing->m_isIdentified) return;
        ITEM_INFO updated = *existing;
        updated.m_isIdentified = 1;
        g_session.SetInventoryItem(updated);
        RefreshInventoryDependentWindows();
        g_windowMgr.SendMsg(1, reinterpret_cast<msgparam_t>("Item has been identified."), 0x00FFFF00u);
    } else {
        g_windowMgr.SendMsg(1, reinterpret_cast<msgparam_t>("Item identification failed."), 0x000000FFu);
    }

    DbgLog("[GameMode] item identify ack index=%u result=%u\n", itemIndex, result);
}

void HandleItemCompositionList(CGameMode& mode, const PacketView& packet)
{
    if (!packet.data || packet.packetLength < 4 || ReadLE16(packet.data+2)!=packet.packetLength
        || ((packet.packetLength - 4) % 2) != 0 || !mode.m_itemCompositionList.awaitingReply) {
        return;
    }
    if (mode.m_lastCardItemIndex < static_cast<int>(ro::item_snapshot::kFirstInventoryIndex)) return;
    const auto cardIndex = static_cast<unsigned>(mode.m_lastCardItemIndex);
    const auto* card = g_session.GetInventoryItemByIndex(cardIndex);
    if (!card || card->m_num <= 0 || !card->IsCard() || card->GetItemId() != mode.m_itemCompositionList.itemId) {
        mode.ClearItemComposition();
        return;
    }

    std::vector<unsigned int> itemIndices;
    const int count = (packet.packetLength - 4) / 2;
    if (count > ro::item_snapshot::kInventorySlots) return;
    std::array<bool,ro::item_snapshot::kInventorySlots> seen{};
    itemIndices.reserve(static_cast<size_t>(count));
    for (int index = 0; index < count; ++index) {
        const unsigned int itemIndex = static_cast<unsigned int>(ReadLE16(packet.data + 4 + index * 2));
        const auto slot = itemIndex - ro::item_snapshot::kFirstInventoryIndex;
        if (slot >= seen.size() || seen[slot] || itemIndex == cardIndex) return;
        seen[slot] = true;
        itemIndices.push_back(itemIndex);
    }

    mode.m_itemCompositionList.awaitingReply = false;
    mode.m_itemCompositionList.completionSync = 0;
    if (itemIndices.empty()) {
        mode.ClearItemComposition();
        return;
    }
    ShowItemCompositionWindow(cardIndex, itemIndices);
    DbgLog("[GameMode] item composition list count=%d cardIndex=%d\n",
        static_cast<int>(itemIndices.size()),
        g_modeMgr.GetCurrentGameMode() ? g_modeMgr.GetCurrentGameMode()->m_lastCardItemIndex : 0);
}

void HandleItemCompositionAck(CGameMode& mode, const PacketView& packet)
{
    if (!packet.data || packet.packetLength != 7) {
        return;
    }

    const unsigned int equipItemIndex = static_cast<unsigned int>(ReadLE16(packet.data + 2));
    const unsigned int cardItemIndex = static_cast<unsigned int>(ReadLE16(packet.data + 4));
    const unsigned int result = static_cast<unsigned int>(packet.data[6]);

    const auto pending = mode.m_pendingItemComposition;
    if (!pending.cardIndex || cardItemIndex != pending.cardIndex || equipItemIndex != pending.equipmentIndex || result > 1) return;
    mode.ClearItemComposition();

    if (result == 0) {
        const ITEM_INFO* cardItem = g_session.GetInventoryItemByIndex(cardItemIndex);
        const ITEM_INFO* equipItem = g_session.GetInventoryItemByIndex(equipItemIndex);
        if (!cardItem || !equipItem || cardItem->GetItemId() != pending.cardId || cardItem->m_num <= 0
            || equipItem->GetItemId() != pending.equipmentId
            || !std::equal(pending.equipmentCards.begin(), pending.equipmentCards.end(), equipItem->m_slot)) return;

        ITEM_INFO updatedEquipItem = *equipItem;
        const int slotCount = std::clamp(equipItem->GetSlotCount(), 0, 4);
        auto* const end = updatedEquipItem.m_slot + (slotCount > 0 ? slotCount : 4);
        auto* const emptySlot = std::find(updatedEquipItem.m_slot, end, 0);
        if (emptySlot == end) return;
        *emptySlot = static_cast<int>(cardItem->GetItemId());
        g_session.RemoveInventoryItem(cardItemIndex, 1);
        g_session.SetInventoryItem(updatedEquipItem);
        RefreshInventoryDependentWindows();
        g_windowMgr.SendMsg(1, reinterpret_cast<msgparam_t>("Item compounding succeeded."), 0x00FFFF00u);
    } else if (result == 1) {
        g_windowMgr.SendMsg(1, reinterpret_cast<msgparam_t>("Item compounding failed."), 0x000000FFu);
    }

    DbgLog("[GameMode] item composition ack equipIndex=%u cardIndex=%u result=%u\n",
        equipItemIndex,
        cardItemIndex,
        result);
}

void HandleItemRefineResult(CGameMode& mode, const PacketView& packet)
{
    if (!packet.data || packet.packetLength != 8) return;
    const auto result = ReadLE16(packet.data + 2);
    const auto index = ReadLE16(packet.data + 4);
    const auto refine = ReadLE16(packet.data + 6);
    // The server stores refine in a byte. Result 3 belongs to the later refine UI.
    if (result > 2 || refine > 255) return;

    if (const auto* item = g_session.GetInventoryItemByIndex(index)) {
        auto updated = *item;
        updated.m_refiningLevel = refine;
        g_session.SetInventoryItem(updated);
        if (auto* detail = g_windowMgr.m_itemInfoWnd) {
            detail->OnInventoryRefineResult(index, result != 1);
        }
    }
    if (result <= 1) {
        const bool success = result == 0;
        ro::UiMessageStrings strings;
        strings.Load();
        const auto message = success ? strings.Get(498, "Upgrade has been completed successfully.")
            : strings.Get(499, "Upgrade has failed.");
        g_windowMgr.PushSourceChatEvent(message.c_str(), 0x00ffff00u, 6,
            ro::chat::NoticeRoute::Normal, ro::chat::NoticeType::None);
        if (mode.m_world && mode.m_world->m_player && !g_session.m_isMinEffect) {
            mode.m_world->m_player->LaunchEffect(success ? 154 : 155);
        }
    }
}

void HandleProductionResult(CGameMode& mode, const PacketView& packet)
{
    if (!packet.data || packet.packetLength != 6 || !mode.m_world || !mode.m_world->m_player) return;
    const auto result = ReadLE16(packet.data + 2);
    const auto itemId = ReadLE16(packet.data + 4);
    if (!itemId || result > 7) return;

    // Ref formats a result string without publishing it. The visible result is the effect.
    constexpr std::array<int, 8> effects{154, 155, 305, 306, 306, 306, 306, 306};
    const int effect = effects[result];
    auto* player = mode.m_world->m_player;
    if (effect == 305 || effect == 306) player->RemoveEffectById(effect);
    player->LaunchEffect(effect);
}

void HandleRecovery(CGameMode& mode, const PacketView& packet)
{
    if (!packet.data || packet.packetLength < 6) return;
    const u32 statusType=ReadLE16(packet.data+2);
    const int effectId=ResolveRecoveryEffectId(statusType);
    if(effectId<0)return;

    // Selected PACKET_ZC_RECOVERY.amount is int16. Both original PE branches
    // use movswl and an unchecked 32-bit add, not a maximum-HP clamp.
    const u16 rawAmount=ReadLE16(packet.data+4);
    const int amount=rawAmount<=0x7fff ? int(rawAmount) : int(rawAmount)-0x10000;
    AdvanceEffectStatusRandomState();
    const auto& vitals=g_session.GetCharacterVitals();
    const u32 previousValue=statusType==kStatusHp ? vitals.hp : vitals.sp;
    const u32 updatedValue=previousValue+static_cast<u32>(amount);
    ApplySelfStatusUpdate(mode,statusType,updatedValue);
    if(updatedValue!=previousValue)InvalidateBasicInfoWindow();

    if(mode.m_world&&mode.m_world->m_player) {
        CGameActor* actor=mode.m_world->m_player;
        // Zero and negative deltas still send the source number message. The
        // existing Am_Make_Number path clamps a negative display value to zero.
        EmitRecoveryNumber(actor,actor,amount,ResolveRecoveryNumberColor(statusType));
        if(!actor->LaunchEffect(effectId,vector3d{},0.0f))
            DbgError("[GameMode] recovery effect launch failed status=%u amount=%d\n",unsigned(statusType),amount);
    }
    DbgLog("[GameMode] recovery status=%u amount=%d\n",unsigned(statusType),amount);
}

void HandleAttackRange(CGameMode& mode, const PacketView& packet)
{
    if (!packet.data || packet.packetLength != 4) {
        return;
    }

    mode.m_attackChaseRange = ReadLE16(packet.data + 2);
}

void HandleAttackFailureForDistance(CGameMode& mode, const PacketView& packet)
{
    if (!packet.data || packet.packetLength != 16 || mode.m_mapLoadingStage != CGameMode::MapLoading_None
        || !mode.m_world || !mode.m_world->m_player || !mode.m_world->m_attr) {
        return;
    }

    const u32 targetGid = ReadLE32(packet.data + 2);
    // A reply for a canceled or replaced target must not restart the old chase.
    if (!targetGid || targetGid != mode.m_lastLockOnMonGid) {
        return;
    }
    const auto target = mode.m_runtimeActors.find(targetGid);
    CPlayer& player = *mode.m_world->m_player;
    if (target == mode.m_runtimeActors.end() || !target->second || target->second == &player) {
        return;
    }

    const int targetX = static_cast<int>(static_cast<s16>(ReadLE16(packet.data + 6)));
    const int targetY = static_cast<int>(static_cast<s16>(ReadLE16(packet.data + 8)));
    const int sourceX = static_cast<int>(static_cast<s16>(ReadLE16(packet.data + 10)));
    const int sourceY = static_cast<int>(static_cast<s16>(ReadLE16(packet.data + 12)));
    const auto& attr = *mode.m_world->m_attr;
    const auto onMap = [&attr](int x, int y) {
        return x >= 0 && y >= 0 && x < attr.m_width && y < attr.m_height;
    };
    if (!onMap(targetX, targetY) || !onMap(sourceX, sourceY)) {
        return;
    }

    CGameActor& targetActor = *target->second;
    // Keep a remote walk already in progress while correcting the chase position.
    if (!targetActor.m_isMoving) {
        targetActor.m_moveDestX = targetX;
        targetActor.m_moveDestY = targetY;
    }
    mode.m_world->m_rootNode.RemoveActor(&targetActor);
    targetActor.m_pos.x = TileToWorldCoordX(mode.m_world, targetX);
    targetActor.m_pos.z = TileToWorldCoordZ(mode.m_world, targetY);
    targetActor.m_pos.y = ResolveActorHeight(mode.m_world, targetActor.m_pos.x, targetActor.m_pos.z);
    mode.m_world->RegisterActor(&targetActor);

    mode.m_world->m_rootNode.RemoveActor(&player);
    SnapRuntimeActorPosition(mode, player, sourceX, sourceY, false);
    mode.m_actorPosList[targetGid] = CellPos{targetX, targetY};
    mode.m_actorPosList[player.m_gid] = CellPos{sourceX, sourceY};
    g_session.SetPlayerPosDir(sourceX, sourceY, g_session.m_playerDir);
    mode.m_groundWalk.reset();
    player.m_isWaitingMoveAck = 0;
    mode.m_lastMoveRequestCellX = -1;
    mode.m_lastMoveRequestCellY = -1;
    mode.m_lastMoveRequestTick = 0;

    mode.m_lastAttackChaseHintTick = GetTickCount();
    mode.m_attackChaseTargetGid = targetGid;
    mode.m_attackChaseTargetCellX = targetX;
    mode.m_attackChaseTargetCellY = targetY;
    mode.m_attackChaseSourceCellX = sourceX;
    mode.m_attackChaseSourceCellY = sourceY;
    mode.m_attackChaseRange = ReadLE16(packet.data + 14);
    mode.m_hasAttackChaseHint = 1;
}

u16 ClampToU16(u32 value)
{
    return static_cast<u16>((std::min)(value, static_cast<u32>(0xFFFFu)));
}

int ConvertRawAspdToDisplay(int rawMotion)
{
    const int clampedMotion = (std::max)(0, (std::min)(rawMotion, 2000));
    return (std::max)(0, (2000 - clampedMotion) / 10);
}

u16 ClampPrimaryStatTotal(s32 base, s32 bonus)
{
    const auto total = static_cast<std::int64_t>(base) + bonus;
    return static_cast<u16>(std::clamp<std::int64_t>(total, 0, std::numeric_limits<u16>::max()));
}

struct PrimaryStatFields {
    u8 CHARACTER_INFO::* cardBase;
    int CSession::* bonus;
    u16 CGameActor::* actorTotal;
};

constexpr std::array<PrimaryStatFields, 6> kPrimaryStatFields{{
    {&CHARACTER_INFO::Str, &CSession::m_plusStr, &CGameActor::m_Str},
    {&CHARACTER_INFO::Agi, &CSession::m_plusAgi, &CGameActor::m_Agi},
    {&CHARACTER_INFO::Vit, &CSession::m_plusVit, &CGameActor::m_Vit},
    {&CHARACTER_INFO::Int, &CSession::m_plusInt, &CGameActor::m_Int},
    {&CHARACTER_INFO::Dex, &CSession::m_plusDex, &CGameActor::m_Dex},
    {&CHARACTER_INFO::Luk, &CSession::m_plusLuk, &CGameActor::m_Luk},
}};

const PrimaryStatFields* FindPrimaryStat(u32 statusType)
{
    if (statusType < kStatusStr || statusType > kStatusLuk) return nullptr;
    return &kPrimaryStatFields[statusType - kStatusStr];
}

void ApplyPrimaryStatBase(CGameMode& mode, std::size_t index, s32 base, bool capped)
{
    const auto& fields = kPrimaryStatFields[index];
    auto& previous = g_session.m_mapPrimaryStatBases[index];
    // Both 00BD and 00BC cap the base byte at 255. 0141 supplies the exact value.
    if (capped && base == 0xff && previous.value_or(0) > 0xff) base = *previous;
    base = (std::max)(base, 0);
    previous = base;
    if (auto* character = g_session.GetMutableSelectedCharacterInfo()) {
        character->*fields.cardBase = static_cast<u8>((std::min)(base, 0xff));
    }
    if (auto* player = mode.m_world ? mode.m_world->m_player : nullptr) {
        player->*fields.actorTotal = ClampPrimaryStatTotal(base, g_session.*fields.bonus);
    }
}

bool ApplyCombatStatusParamToSession(u32 statusType, int value, bool aspdIsRawMotion)
{
    switch (statusType) {
    case kStatusAtk:
        g_session.m_attPower = value;
        return true;
    case kStatusRefineAtk:
        g_session.m_refiningPower = value;
        return true;
    case kStatusMatkMax:
        g_session.m_maxMatkPower = value;
        return true;
    case kStatusMatkMin:
        g_session.m_minMatkPower = value;
        return true;
    case kStatusDef:
        g_session.m_itemDefPower = value;
        return true;
    case kStatusDefBonus:
        g_session.m_plusDefPower = value;
        return true;
    case kStatusMdef:
        g_session.m_mdefPower = value;
        return true;
    case kStatusMdefBonus:
        g_session.m_plusMdefPower = value;
        return true;
    case kStatusHit:
        g_session.m_hitSuccessValue = value;
        return true;
    case kStatusFlee:
        g_session.m_avoidSuccessValue = value;
        return true;
    case kStatusFleeBonus:
        g_session.m_plusAvoidSuccessValue = value;
        return true;
    case kStatusCritical:
        g_session.m_criticalSuccessValue = value;
        return true;
    case kStatusAspd:
        g_session.m_aspd = aspdIsRawMotion ? ConvertRawAspdToDisplay(value) : value;
        return true;
    case kStatusPlusAspd:
        g_session.m_plusAspd = value;
        return true;
    default:
        return false;
    }
}

void ApplyStatusBaseAndCostSummary(CGameMode& mode,
    int statusPoint,
    const std::array<int, 6>& baseStats,
    const std::array<int, 6>& statCosts)
{
    g_session.SetStatusPoints(statusPoint);
    for (std::size_t index = 0; index < baseStats.size(); ++index) {
        ApplyPrimaryStatBase(mode, index, baseStats[index], true);
    }

    g_session.m_standardStr = (std::max)(0, statCosts[0]);
    g_session.m_standardAgi = (std::max)(0, statCosts[1]);
    g_session.m_standardVit = (std::max)(0, statCosts[2]);
    g_session.m_standardInt = (std::max)(0, statCosts[3]);
    g_session.m_standardDex = (std::max)(0, statCosts[4]);
    g_session.m_standardLuk = (std::max)(0, statCosts[5]);
}

bool ApplySelfStatusUpdateToSession(u32 statusType, u32 value)
{
    const bool updatedVital = g_session.UpdateCharacterVital(statusType, value);
    if (ApplyCombatStatusParamToSession(statusType, static_cast<int>(value), true)) {
        return true;
    }

    CHARACTER_INFO* info = g_session.GetMutableSelectedCharacterInfo();
    switch (statusType) {
    case kStatusBaseExp:
        g_session.SetBaseExpValue(value);
        return true;
    case kStatusJobExp:
        g_session.SetJobExpValue(value);
        return true;
    case kStatusNextBaseExp:
        g_session.SetNextBaseExpValue(value);
        return true;
    case kStatusNextJobExp:
        g_session.SetNextJobExpValue(value);
        return true;
    case kStatusStatusPoint:
        g_session.SetStatusPoints(static_cast<s32>(value));
        return true;
    default:
        break;
    }

    if (!info) {
        return updatedVital;
    }

    switch (statusType) {
    case kStatusHp:
        info->hp = static_cast<s16>((std::min)(value, 32767u));
        return true;
    case kStatusMaxHp:
        info->maxhp = static_cast<s16>((std::min)(value, 32767u));
        return true;
    case kStatusSp:
        info->sp = static_cast<s16>((std::min)(value, 32767u));
        return true;
    case kStatusMaxSp:
        info->maxsp = static_cast<s16>((std::min)(value, 32767u));
        return true;
    case kStatusBaseLevel:
        info->level = static_cast<s16>(ClampToU16(value));
        return true;
    case kStatusJobLevel:
        info->joblevel = static_cast<int>(value);
        return true;
    case kStatusZeny:
        info->money = static_cast<int>(value);
        return true;
    case kStatusSkillPoint:
        info->jobpoint = static_cast<s16>(ClampToU16(value));
        return true;
    default:
        return false;
    }
}

bool BuildNormalInventoryItem(const PacketView& packet, const u8* entry, ITEM_INFO& outItem)
{
    if (!entry) {
        return false;
    }

    outItem = ITEM_INFO{};
    outItem.m_itemIndex = ReadLE16(entry + 0);
    outItem.SetItemId(ReadLE16(entry + 2));
    outItem.m_itemType = entry[4];
    outItem.m_isIdentified = entry[5];
    outItem.m_num = ReadLE16(entry + 6);
    // clif_item_normal sends item_data::equip here (allowed slot), not the
    // item's actual equipped state. Ref tracks equipped ammo via 0x013C.
    outItem.m_location = ReadLE16(entry + 8);
    outItem.m_wearLocation = 0;
    // Stackable ammunition still has an equipment destination (EQP_AMMO).
    if (outItem.m_itemType == 10 || outItem.m_itemType == 16 || outItem.m_itemType == 17) {
        outItem.m_location = 0x8000;
    }

    const int entrySizeValue = ro::net::GetActiveStackableItemListEntrySize(packet.packetId);
    if (entrySizeValue <= 0) {
        return false;
    }
    const size_t entrySize = static_cast<size_t>(entrySizeValue);

    if (entrySize >= 18) {
        outItem.m_slot[0] = ReadLE16(entry + 10);
        outItem.m_slot[1] = ReadLE16(entry + 12);
        outItem.m_slot[2] = ReadLE16(entry + 14);
        outItem.m_slot[3] = ReadLE16(entry + 16);
    }
    if (entrySize >= 22) {
        outItem.m_deleteTime = static_cast<int>(ReadLE32(entry + 18));
    }

    return outItem.m_itemIndex != 0;
}

bool BuildEquipInventoryItem(const PacketView& packet, const u8* entry, ITEM_INFO& outItem)
{
    if (!entry) {
        return false;
    }

    outItem = ITEM_INFO{};
    outItem.m_itemIndex = ReadLE16(entry + 0);
    outItem.SetItemId(ReadLE16(entry + 2));
    outItem.m_itemType = entry[4];
    outItem.m_isIdentified = entry[5];
    outItem.m_location = ReadLE16(entry + 6);
    outItem.m_wearLocation = ReadLE16(entry + 8);
    outItem.m_isDamaged = entry[10];
    outItem.m_refiningLevel = entry[11];
    outItem.m_slot[0] = ReadLE16(entry + 12);
    outItem.m_slot[1] = ReadLE16(entry + 14);
    outItem.m_slot[2] = ReadLE16(entry + 16);
    outItem.m_slot[3] = ReadLE16(entry + 18);
    outItem.m_num = 1;

    const int entrySizeValue = ro::net::GetActiveEquipmentItemListEntrySize(packet.packetId);
    if (entrySizeValue <= 0) {
        return false;
    }
    const size_t entrySize = static_cast<size_t>(entrySizeValue);

    if (entrySize >= 24) {
        outItem.m_deleteTime = static_cast<int>(ReadLE32(entry + 20));
    }
    if (entrySize >= 26) {
        outItem.m_isYours = ReadLE16(entry + 24);
    }

    if (outItem.m_wearLocation != 0) {
        DbgLog("[GameMode] equip inventory entry pkt=0x%04X index=%u item=%u location=0x%04X wear=0x%04X damaged=%u refine=%u yours=%u\n",
            static_cast<unsigned int>(packet.packetId),
            outItem.m_itemIndex,
            outItem.GetItemId(),
            static_cast<unsigned int>(outItem.m_location),
            static_cast<unsigned int>(outItem.m_wearLocation),
            static_cast<unsigned int>(outItem.m_isDamaged),
            static_cast<unsigned int>(outItem.m_refiningLevel),
            static_cast<unsigned int>(outItem.m_isYours));
    }

    return outItem.m_itemIndex != 0;
}

void ApplySkillMetadata(PLAYER_SKILL_INFO& skillInfo)
{
    g_skillMgr.EnsureLoaded();
    const SkillMetadata* metadata = g_skillMgr.GetSkillMetadata(skillInfo.SKID);
    if (!metadata) {
        if (skillInfo.skillName.empty()) {
            skillInfo.skillName = "Unknown Skill";
        }
        return;
    }

    skillInfo.skillIdName = metadata->skillIdName;
    if (skillInfo.skillName.empty()) {
        skillInfo.skillName = metadata->displayName.empty() ? metadata->skillIdName : metadata->displayName;
    }
    if (skillInfo.descriptionLines.empty()) {
        skillInfo.descriptionLines = metadata->descriptionLines;
    }
    if (skillInfo.skillMaxLv <= 0) {
        const auto* row = skillinfoz::Find(skillInfo.SKID);
        skillInfo.skillMaxLv = row && row->symbol == metadata->skillIdName
            ? row->cap : static_cast<int>(metadata->levelSpCosts.size());
    }
    if (skillInfo.spcost <= 0 &&
        skillInfo.level > 0 &&
        skillInfo.level <= static_cast<int>(metadata->levelSpCosts.size())) {
        skillInfo.spcost = metadata->levelSpCosts[skillInfo.level - 1];
    }
}

bool BuildPlayerSkillListEntry(const u8* entry, PLAYER_SKILL_INFO& outSkill)
{
    if (!entry) {
        return false;
    }

    outSkill = {};
    outSkill.m_isValid = 1;
    outSkill.SKID = ReadLE16(entry + 0);
    outSkill.type = static_cast<int>(ReadLE32(entry + 2));
    outSkill.level = static_cast<int>(ReadLE16(entry + 6));
    outSkill.spcost = static_cast<int>(ReadLE16(entry + 8));
    outSkill.attackRange = static_cast<int>(ReadLE16(entry + 10));
    outSkill.upgradable = static_cast<int>(entry[36]);
    ApplySkillMetadata(outSkill);
    return outSkill.SKID != 0;
}

// Ref Zc_autorun_skill stores a temporary row before invoking mode126.
void HandleAutoRunSkill(CGameMode& mode, const PacketView& packet)
{
    if (!packet.data || packet.packetId != 0x0147 || packet.packetLength != 39
        || ReadLE16(packet.data) != 0x0147) {
        return;
    }
    PLAYER_SKILL_INFO skill{};
    skill.SKID = ReadLE16(packet.data + 2);
    if (skill.SKID == 0) {
        return;
    }
    skill.m_isValid = 1;
    ApplySkillMetadata(skill);
    skill.type=static_cast<int>(ReadLE32(packet.data+4));
    skill.level=static_cast<s16>(ReadLE16(packet.data+8));skill.spcost=static_cast<s16>(ReadLE16(packet.data+10));
    skill.attackRange=static_cast<s16>(ReadLE16(packet.data+12));skill.upgradable=packet.data[38];
    skill.skillName=skill.skillIdName;
    g_session.AddTemporarySkillItem(skill);
    mode.SendMsg(126,reinterpret_cast<msgparam_t>(&skill),skill.level,0);
}

static bool IsPlayerSkillTreeSkid(int skid)
{
    // The 2008 packet still carries a 16-bit ID. Keep Ref's original table
    // and rAthena's later player ranges, even with no SkillInfoz archive.
    // Companion, elemental and guild lists have separate packet handlers.
    return (skid > 0 && skid < 0x40F) || modern_skill::playerSkill(skid);
}

static bool IsMercSkillTreeSkid(int skid)
{
    return SKILL_INFO::IsMercenarySkill(skid);
}

enum class SkillInfoListTarget {
    Player,
    Homun,
    Merc,
};

static void HandleSkillInfoListByTarget(CGameMode&, const PacketView& packet, SkillInfoListTarget target)
{
    if (!packet.data || packet.packetLength < 4 || ReadLE16(packet.data + 2) != packet.packetLength) {
        return;
    }

    constexpr size_t kSkillInfoListEntrySize = 37;
    const size_t payloadSize = static_cast<size_t>(packet.packetLength - 4);
    if (payloadSize % kSkillInfoListEntrySize != 0) {
        return;
    }

    DbgLog("[GameMode] skill list pkt=0x%04X len=%u target=%d\n",
        static_cast<unsigned int>(packet.packetId),
        static_cast<unsigned int>(packet.packetLength),
        static_cast<int>(target));

    switch (target) {
    case SkillInfoListTarget::Player:
        g_session.ClearSkillItems();
        break;
    case SkillInfoListTarget::Homun:
        g_session.ClearHomunSkillItems();
        break;
    case SkillInfoListTarget::Merc:
        g_session.ClearMercSkillItems();
        if (g_windowMgr.m_merSkillListWnd) g_windowMgr.m_merSkillListWnd->Invalidate();
        break;
    }

    for (size_t offset = 4; offset + kSkillInfoListEntrySize <= static_cast<size_t>(packet.packetLength); offset += kSkillInfoListEntrySize) {
        PLAYER_SKILL_INFO skillInfo;
        if (!BuildPlayerSkillListEntry(packet.data + offset, skillInfo)) {
            continue;
        }
        const int skid = skillInfo.SKID;
        if (target == SkillInfoListTarget::Player) {
            if (!IsPlayerSkillTreeSkid(skid)) {
                continue;
            }
            g_session.SetSkillItem(skillInfo);
        } else if (target == SkillInfoListTarget::Homun) {
            if (!SKILL_INFO::IsHomunculusSkill(skid)) {
                continue;
            }
            g_session.SetHomunSkillItem(skillInfo);
        } else {
            if (!IsMercSkillTreeSkid(skid)) {
                continue;
            }
            g_session.SetMercSkillItem(skillInfo);
        }
        DbgLog("[GameMode] skill list entry skid=%d type=%d level=%d sp=%d range=%d upgradable=%d\n",
            skillInfo.SKID,
            skillInfo.type,
            skillInfo.level,
            skillInfo.spcost,
            skillInfo.attackRange,
            skillInfo.upgradable);
    }
}

bool TryGetExistingPlayerSkillInfo(int skillId, PLAYER_SKILL_INFO& outSkill)
{
    for (const PLAYER_SKILL_INFO& skillInfo : g_session.GetSkillItems()) {
        if (skillInfo.SKID == skillId) {
            outSkill = skillInfo;
            return true;
        }
    }
    return false;
}

static bool TryGetExistingHomunSkillInfo(int skillId, PLAYER_SKILL_INFO& outSkill)
{
    for (const PLAYER_SKILL_INFO& skillInfo : g_session.GetHomunSkillItems()) {
        if (skillInfo.SKID == skillId) {
            outSkill = skillInfo;
            return true;
        }
    }
    return false;
}

static bool TryGetExistingMercSkillInfo(int skillId, PLAYER_SKILL_INFO& outSkill)
{
    for (const PLAYER_SKILL_INFO& skillInfo : g_session.GetMercSkillItems()) {
        if (skillInfo.SKID == skillId) {
            outSkill = skillInfo;
            return true;
        }
    }
    return false;
}

void HandlePlayerSkillList(CGameMode& mode, const PacketView& packet)
{
    HandleSkillInfoListByTarget(mode, packet, SkillInfoListTarget::Player);
}

void HandleHomunSkillList(CGameMode& mode, const PacketView& packet)
{
    HandleSkillInfoListByTarget(mode, packet, SkillInfoListTarget::Homun);
}

std::string ExtractFixedPacketString(const PacketView& packet, size_t offset, size_t fieldSize);

int ReadCompanionI32(const u8* data)
{
    const u32 bits = ReadLE32(data);
    s32 value;
    std::memcpy(&value, &bits, sizeof(value));
    return value;
}

void ReadCompanionCombat(CompanionCombatStatus& status, const u8* data)
{
    status.attack = static_cast<s16>(ReadLE16(data));
    status.magicAttack = static_cast<s16>(ReadLE16(data + 2));
    status.hit = static_cast<s16>(ReadLE16(data + 4));
    status.critical = static_cast<s16>(ReadLE16(data + 6));
    status.defense = static_cast<s16>(ReadLE16(data + 8));
    status.magicDefense = static_cast<s16>(ReadLE16(data + 10));
    status.flee = static_cast<s16>(ReadLE16(data + 12));
    status.attackSpeed = static_cast<s16>(ReadLE16(data + 14));
}

void CacheOwnedCompanionActorName(CGameMode& mode, u32 gid, const std::string& name)
{
    if (gid == 0 || name.empty()) {
        return;
    }
    mode.m_actorNameListByGID[gid].name = name;
}

void ApplyHomunculusHunger(int hunger)
{
    auto& status = g_session.m_homunStatus;
    status.hunger = hunger;
    if ((hunger == 1 || hunger == 5 || hunger == 10) && hunger != status.lastWarnedHunger) {
        ro::UiMessageStrings strings;
        strings.Load();
        const auto message = strings.Get(1018, "Your homunculus is hungry.");
        g_windowMgr.SendMsg(1, reinterpret_cast<msgparam_t>(message.c_str()), 0xff);
        status.lastWarnedHunger = hunger;
    }
}

void HandleHomunProperty(CGameMode& mode, const PacketView& packet)
{
    if (!packet.data || packet.packetLength != 71) return;
    auto& status = g_session.m_homunStatus;
    const auto* data = packet.data;
    const auto name = ExtractFixedPacketString(packet, 2, 24);
    // Ref only uses bit0 of the flags byte as the rename lock.
    const u8 renameFlag = static_cast<u8>(data[26] & 0x1);
    // Selected server flags report rest at bit 1 and positive HP at bit 2.
    if ((data[26] & 0x2) != 0 || (data[26] & 0x4) == 0) {
        mode.DeactivateHomunculus();
    }
    const bool nameChanged = status.name != name || status.nameModified != renameFlag;
    status.name = name;
    status.nameModified = renameFlag;
    CacheOwnedCompanionActorName(mode, g_session.m_homunGID, status.name);
    if (nameChanged && g_windowMgr.m_homunInfoWnd) g_windowMgr.m_homunInfoWnd->RefreshReceivedName();
    status.level = static_cast<s16>(ReadLE16(data + 27));
    status.intimacy = static_cast<s16>(ReadLE16(data + 31));
    status.accessory = ReadLE16(data + 33);
    ReadCompanionCombat(status.combat, data + 35);
    status.combat.hp = static_cast<s16>(ReadLE16(data + 51));
    status.combat.maxHp = static_cast<s16>(ReadLE16(data + 53));
    status.combat.sp = static_cast<s16>(ReadLE16(data + 55));
    status.combat.maxSp = static_cast<s16>(ReadLE16(data + 57));
    status.experience = ReadCompanionI32(data + 59);
    status.nextExperience = ReadCompanionI32(data + 63);
    status.skillPoints = static_cast<s16>(ReadLE16(data + 67));
    if (mode.m_homunSkillUpgrade.awaitingPoints) mode.m_homunSkillUpgrade = {};
    status.combat.attackRange = static_cast<s16>(ReadLE16(data + 69));
    ApplyHomunculusHunger(static_cast<s16>(ReadLE16(data + 29)));
    if (g_windowMgr.m_homunInfoWnd) {
        g_windowMgr.m_homunInfoWnd->Invalidate();
    }
}

void ShowMissingPetFood(u16 foodId)
{
    ITEM_INFO food{};
    food.SetItemId(foodId);
    ro::UiMessageStrings strings;
    strings.Load();
    std::string message = strings.Get(591, "You have no '%s'.");
    if (const auto argument = message.find("%s"); argument != std::string::npos)
        message.replace(argument, 2, food.GetItemName());
    constexpr u32 color = 0x1e1ef5;
    g_windowMgr.SendMsg(1, reinterpret_cast<msgparam_t>(message.c_str()), color);
    g_windowMgr.SendMsg(20, reinterpret_cast<msgparam_t>(message.c_str()), color);
}

void HandleHomunFeedResult(CGameMode& mode, const PacketView& packet)
{
    if (!packet.data || packet.packetLength != 5) return;
    if (packet.data[2] != 0) {
        g_session.m_homunStatus.stateId = HomunculusStatus::kFeedState;
        return;
    }

    ShowMissingPetFood(ReadLE16(packet.data + 3));
    if (auto* actor = mode.m_world ? mode.m_world->GetGameActorByAID(g_session.m_homunGID) : nullptr)
        actor->SendMsg(nullptr, 21, 4, 0, 0);
}

void HandleHomunStatus(CGameMode& mode, const PacketView& packet)
{
    if (!packet.data || packet.packetLength != 12 || packet.data[2] != 0) return;
    const auto gid = ReadLE32(packet.data + 4);
    const u8 state = packet.data[3];
    if (!gid || (state != 0 && gid != g_session.m_homunGID)) return;
    const auto* actor = mode.m_world ? mode.m_world->GetGameActorByAID(gid) : nullptr;
    auto& status = g_session.m_homunStatus;
    switch (state) {
    case 0:
        if (gid != g_session.m_homunGID) {
            mode.DeactivateHomunculus();
            if (g_session.m_homunGID) {
                status = {};
                g_session.ClearHomunSkillItems();
            }
            status.job = -1;
        }
        g_session.m_homunGID = gid;
        if (actor) status.alive = true;
        CacheOwnedCompanionActorName(mode, gid, status.name);
        break;
    case 1: status.intimacy = ReadCompanionI32(packet.data + 8); break;
    case 2: ApplyHomunculusHunger(ReadCompanionI32(packet.data + 8)); break;
    case 3:
        if (!actor) return;
        status.accessory = ReadLE32(packet.data + 8);
        break;
    default: return;
    }
    if (actor) status.job = actor->m_job;
    if (g_windowMgr.m_homunInfoWnd) g_windowMgr.m_homunInfoWnd->Invalidate();
}

void HandleNotifyMapProperty(CGameMode& mode, const PacketView& packet)
{
    if (!packet.data || packet.packetLength != 4) return;
    const int property = static_cast<s16>(ReadLE16(packet.data + 2));
    g_session.m_isMinEffect = g_session.m_isMinEffectOld;
    if (mode.m_world) {
        if (property == 1 || property == 5) mode.m_world->m_isPKZone = 1;
        else if (property == 2) mode.m_world->m_isEventPVPMode = 1;
        else if (property == 3) {
            mode.m_world->m_isSiegeMode = 1;
            g_session.m_isMinEffect = true;
        }
    }
    if (property == 4) {
        ro::UiMessageStrings strings;
        strings.Load();
        const auto text = strings.Get(855, "This is a PK Zone.");
        g_windowMgr.SendMsg(1, reinterpret_cast<msgparam_t>(text.c_str()), 0x9b9bff);
    }
    if (g_serviceType != ServiceKorea) g_session.m_mapTypeInfo.Clear();
}

void HandleNotifyMapProperty2(CGameMode& mode, const PacketView& packet)
{
    if (!packet.data || packet.packetLength != 4) return;
    const int type = static_cast<s16>(ReadLE16(packet.data + 2));
    g_session.m_curMapType = type;
    g_session.m_isMinEffect = g_session.m_isMinEffectOld;
    g_session.m_mapTypeInfo.EnsureLoaded();
    if (!mode.m_world) return;

    if (type == 5 || type == 6) {
        mode.m_world->m_isPKZone = 1;
    } else if (type != 11 && type != 12) {
        if (type == 8 || type == 18 || g_session.m_mapTypeInfo.Enabled(type, ro::SourceMapTypeTable::Siege)) {
            mode.m_world->m_isSiegeMode = 1;
            g_session.m_isMinEffect = true;
        } else if (type == 19) {
            mode.m_world->m_isBattleFieldMode = 1;
            mode.m_world->m_isPKZone = 1;
        }
    }
}

void HandleMapPropertyRowUpdate(CGameMode&, const PacketView& packet)
{
    if (!packet.data || packet.packetLength < 6 || ReadLE16(packet.data + 2) != packet.packetLength) return;
    const int type = static_cast<s16>(ReadLE16(packet.data + 4));
    g_session.m_mapTypeInfo.ApplyRowUpdate(type, std::string_view(
        reinterpret_cast<const char*>(packet.data + 6), static_cast<std::size_t>(packet.packetLength - 6)));
}

void ApplyEquipmentVisibility(bool visible)
{
    g_session.m_showEquipmentToOthers = visible;
    ro::UiMessageStrings strings;
    strings.Load();
    const auto notice = strings.Get(visible ? 1359 : 1358, visible
        ? "Open your equipment information to the public."
        : "Do not open your equipment information to the public.");
    g_windowMgr.SendMsg(1, reinterpret_cast<msgparam_t>(notice.c_str()), 6619135);
    if (g_windowMgr.m_equipWnd) g_windowMgr.m_equipWnd->Invalidate();
}

void HandlePrivacyConfiguration(CGameMode&, const PacketView& packet)
{
    if (!packet.data || packet.packetLength != 10) return;
    const u32 type = ReadLE32(packet.data + 2);
    const u32 enabled = ReadLE32(packet.data + 6);
    if (enabled > 1) return;
    if (type == 0) ApplyEquipmentVisibility(enabled != 0);
    if (type == 1) {
        g_session.m_refuseRecall = enabled != 0;
        const char* notice = enabled ? "Recall requests are blocked." : "Recall requests are allowed.";
        g_windowMgr.SendMsg(1, reinterpret_cast<msgparam_t>(notice), 6619135);
    }
}

void HandleEquipmentVisibility(CGameMode&, const PacketView& packet)
{
    if (packet.data && packet.packetLength == 3 && packet.data[2] <= 1) {
        ApplyEquipmentVisibility(packet.data[2] != 0);
    }
}

bool ReadQuestSnapshotCount(const PacketView& packet, int stride, u32& count)
{
    constexpr int headerSize = 8;
    if (!packet.data || packet.packetLength < headerSize
        || ReadLE16(packet.data + 2) != packet.packetLength) {
        return false;
    }
    const int payloadSize = packet.packetLength - headerSize;
    count = ReadLE32(packet.data + 4);
    return payloadSize % stride == 0 && count == static_cast<u32>(payloadSize / stride);
}

void HandleQuestList(CGameMode&, const PacketView& packet)
{
    constexpr int stride = 5;
    u32 count = 0;
    if (!ReadQuestSnapshotCount(packet, stride, count)) {
        return;
    }

    std::map<u32, ro::quest::State> states;
    const u8* row = packet.data + 8;
    for (u32 index = 0; index < count; ++index, row += stride) {
        const u32 id = ReadLE32(row);
        if (id == 0 || row[4] > static_cast<u8>(ro::quest::State::Active)
            || !states.emplace(id, static_cast<ro::quest::State>(row[4])).second) {
            return;
        }
    }
    g_session.m_questJournal.states.swap(states);
}

bool ReadQuestMission(const PacketView& packet, size_t expiryOffset, ro::quest::Mission& mission)
{
    const u8* expiry = packet.data + expiryOffset;
    mission.expiresAt = ReadLE32(expiry);
    mission.objectiveCount = ReadLE16(expiry + 4);
    if (mission.objectiveCount > mission.objectives.size()) {
        return false;
    }
    size_t offset = expiryOffset + 6;
    for (u16 slot = 0; slot < mission.objectiveCount; ++slot, offset += 30) {
        mission.objectives[slot] = {
            ReadLE32(packet.data + offset), ReadLE16(packet.data + offset + 4),
            ExtractFixedPacketString(packet, offset + 6, 24), std::nullopt};
    }
    return true;
}

void HandleQuestMissions(CGameMode&, const PacketView& packet)
{
    constexpr int stride = 104;
    u32 count = 0;
    if (!ReadQuestSnapshotCount(packet, stride, count)) {
        return;
    }

    std::map<u32, ro::quest::Mission> missions;
    size_t offset = 8;
    for (u32 index = 0; index < count; ++index, offset += stride) {
        const u32 id = ReadLE32(packet.data + offset);
        ro::quest::Mission mission;
        mission.startedAt = ReadLE32(packet.data + offset + 4);
        if (id == 0 || !ReadQuestMission(packet, offset + 8, mission)
            || !missions.emplace(id, std::move(mission)).second) {
            return;
        }
    }
    g_session.m_questJournal.missions.swap(missions);
}

void HandleQuestAdd(CGameMode&, const PacketView& packet)
{
    if (!packet.data || packet.packetLength != 107) {
        return;
    }
    const u32 id = ReadLE32(packet.data + 2);
    const u8 state = packet.data[6];
    ro::quest::Mission mission;
    if (id == 0 || state > static_cast<u8>(ro::quest::State::Active)
        || !ReadQuestMission(packet, 11, mission)) {
        return;
    }
    // The selected server writes only the low byte of the start time here.
    auto& journal = g_session.m_questJournal;
    journal.missions.insert_or_assign(id, std::move(mission));
    journal.states.insert_or_assign(id, static_cast<ro::quest::State>(state));
}

void HandleQuestRemove(CGameMode&, const PacketView& packet)
{
    if (!packet.data || packet.packetLength != 6) {
        return;
    }
    const u32 id = ReadLE32(packet.data + 2);
    g_session.m_questJournal.states.erase(id);
    g_session.m_questJournal.missions.erase(id);
}

void HandleQuestProgress(CGameMode&, const PacketView& packet)
{
    constexpr int headerSize = 6;
    constexpr int stride = 12;
    if (!packet.data || packet.packetLength < headerSize + stride
        || ReadLE16(packet.data + 2) != packet.packetLength) {
        return;
    }
    const u16 count = ReadLE16(packet.data + 4);
    if (packet.packetLength != headerSize + stride * count) {
        return;
    }
    const u8* firstRow = packet.data + headerSize;
    const u32 id = ReadLE32(firstRow);
    auto& journal = g_session.m_questJournal;
    auto mission = journal.missions.find(id);
    if (mission == journal.missions.end() || journal.states.count(id) == 0
        || count != mission->second.objectiveCount) {
        return;
    }

    // The server sends a full objective array in database order. Repeat IDs
    // and generic objectives still own separate slots.
    constexpr u32 poringId = 1002;
    auto objectives = mission->second.objectives;
    const u8* row = firstRow;
    for (u16 slot = 0; slot < count; ++slot, row += stride) {
        auto& objective = objectives[slot];
        const u32 monsterId = ReadLE32(row + 4);
        const bool genericObjective = objective.monsterId == poringId && monsterId == 0;
        if (ReadLE32(row) != id || (monsterId != objective.monsterId && !genericObjective)) {
            return;
        }
        objective.requiredCount = ReadLE16(row + 8);
        objective.currentCount = ReadLE16(row + 10);
    }
    mission->second.objectives = std::move(objectives);
}

void HandleQuestStatus(CGameMode&, const PacketView& packet)
{
    if (!packet.data || packet.packetLength != 7 || packet.data[6] > 1) {
        return;
    }
    auto& states = g_session.m_questJournal.states;
    const auto entry = states.find(ReadLE32(packet.data + 2));
    if (entry != states.end()) {
        entry->second = static_cast<ro::quest::State>(packet.data[6]);
    }
}

void HandlePartyInvitePrivacy(CGameMode&, const PacketView& packet)
{
    if (!packet.data || packet.packetLength != 3 || packet.data[2] > 1) return;
    const bool refuse = packet.data[2] != 0;
    g_session.m_refusePartyInvites = refuse;
    ro::UiMessageStrings strings;
    strings.Load();
    const auto notice = strings.Get(refuse ? 1325 : 1326,
        refuse ? "Block all party invitations." : "Allow all party invitations.");
    g_windowMgr.SendMsg(1, reinterpret_cast<msgparam_t>(notice.c_str()), 6619135);
}

void HandleLocalizedSystemNotice(CGameMode& mode, const PacketView& packet)
{
    if (!packet.data || packet.packetLength != 4) return;

    const u16 messageId = ReadLE16(packet.data + 2);
    const char* fallback = "";
    switch (messageId) {
    case 1221: fallback = "The party member was not summoned because you are not the party leader."; break;
    case 1222: fallback = "There is no party member to summon in the current map."; break;
    case 1266: fallback = "The mercenary contract has expired."; break;
    case 1267: fallback = "The mercenary has died."; break;
    case 1268: fallback = "You have released the mercenary."; break;
    case 1269: fallback = "The mercenary has run away."; break;
    case 1357: fallback = "This character's equipment information is not open to the public."; break;
    case 1923: fallback = "Finish your current activity and try again."; break;
    default: break;
    }
    // Selected mercenary_delete sends these owner-only notices before the
    // ordinary out-of-sight removal, which also happens during movement.
    if (messageId == 1266 || messageId == 1267) {
        mode.RetireMercenaryContract();
    }
    ro::UiMessageStrings strings;
    strings.Load();
    const auto text = strings.Get(messageId, fallback);
    if (text.empty()) return;

    // Selected Zc_Msg at 0x5B0A20 shows chat and forwards the same notice twice.
    const u32 color = messageId == 1221 || messageId == 1222 ? 0x000000ffu : 0x00ffffffu;
    g_windowMgr.SendMsg(3, 0, 0);
    g_windowMgr.SendMsg(1, reinterpret_cast<msgparam_t>(text.c_str()), color);
    g_windowMgr.SendMsg(20, reinterpret_cast<msgparam_t>(text.c_str()), color);
}

void HandleMercenaryInit(CGameMode& mode, const PacketView& packet)
{
    if (!packet.data || packet.packetLength != 80) return;
    const auto* data = packet.data;
    const u32 gid = ReadLE32(data + 2);
    if (gid == 0) return;
    if (gid != g_session.m_merGID) {
        mode.RetireMercenaryContract();
    }
    auto& status = g_session.m_merStatus;
    // The matching skill list is a separate frame and publishes independently.
    g_session.m_merGID = gid;
    status.alive = true;
    if (const auto* actor = mode.m_world ? mode.m_world->GetGameActorByAID(g_session.m_merGID) : nullptr)
        status.job = actor->m_job;
    ReadCompanionCombat(status.combat, data + 6);
    status.combat.magicAttack = ReadLE16(data + 8);
    status.name = ExtractFixedPacketString(packet, 22, 24);
    CacheOwnedCompanionActorName(mode, g_session.m_merGID, status.name);
    status.level = static_cast<s16>(ReadLE16(data + 46));
    status.combat.hp = ReadCompanionI32(data + 48);
    status.combat.maxHp = ReadCompanionI32(data + 52);
    status.combat.sp = ReadCompanionI32(data + 56);
    status.combat.maxSp = ReadCompanionI32(data + 60);
    status.expiresAt = ReadLE32(data + 64);
    status.faith = static_cast<s16>(ReadLE16(data + 68));
    status.calls = ReadCompanionI32(data + 70);
    status.kills = ReadCompanionI32(data + 74);
    status.combat.attackRange = static_cast<s16>(ReadLE16(data + 78));
    if (g_windowMgr.m_merInfoWnd) g_windowMgr.m_merInfoWnd->Invalidate();
}

void HandleMercenaryParameter(CGameMode&, const PacketView& packet)
{
    auto& status = g_session.m_merStatus;
    if (!packet.data || packet.packetLength != 8 || !g_session.m_merGID || !status.alive) return;
    const auto value = ReadCompanionI32(packet.data + 4);
    switch (ReadLE16(packet.data + 2)) {
    case 5: status.combat.hp = value; break;
    case 6: status.combat.maxHp = value; break;
    case 7: status.combat.sp = value; break;
    case 8: status.combat.maxSp = value; break;
    case 0x29: status.combat.attack = value; break;
    case 0x2b: status.combat.magicAttack = value; break;
    case 0x2d: status.combat.defense = value; break;
    case 0x2f: status.combat.magicDefense = value; break;
    case 0x31: status.combat.hit = value; break;
    case 0x34: status.combat.critical = value; break;
    case 0x35: status.combat.attackSpeed = value; break;
    case 0xa5: status.combat.flee = value; break;
    case 0xbd: status.kills = value; break;
    case 0xbe: status.faith = value; break;
    default: return;
    }
    if (g_windowMgr.m_merInfoWnd) g_windowMgr.m_merInfoWnd->Invalidate();
}

void HandleElementalInfo(CGameMode&, const PacketView& packet)
{
    if (!packet.data || packet.packetLength != 22) return;
    const auto* data = packet.data;
    const u32 gid = ReadLE32(data + 2);
    if (gid == 0) return;
    g_session.m_elementalStatus = {gid, ReadLE32(data + 6), ReadLE32(data + 10),
        ReadLE32(data + 14), ReadLE32(data + 18)};
}

void HandleMercSkillList(CGameMode& mode, const PacketView& packet)
{
    if (!g_session.m_merGID || !g_session.m_merStatus.alive || !packet.data || packet.packetLength < 4
        || ReadLE16(packet.data + 2) != packet.packetLength) return;
    HandleSkillInfoListByTarget(mode, packet, SkillInfoListTarget::Merc);
}

static void ApplySkillUpdatePayload(const u8* data, PLAYER_SKILL_INFO& skillInfo, void (CSession::*setItem)(const PLAYER_SKILL_INFO&))
{
    skillInfo.level = static_cast<int>(ReadLE16(data + 4));
    skillInfo.spcost = static_cast<int>(ReadLE16(data + 6));
    skillInfo.attackRange = static_cast<int>(ReadLE16(data + 8));
    skillInfo.upgradable = static_cast<int>(data[10]);
    ApplySkillMetadata(skillInfo);
    (g_session.*setItem)(skillInfo);
}

void HandlePlayerSkillUpdate(CGameMode& mode, const PacketView& packet)
{
    if (!packet.data || packet.packetLength != 11) {
        return;
    }

    const u16 skillId = ReadLE16(packet.data + 2);
    if (skillId == 0 || packet.data[10] > 1) {
        return;
    }
    mode.m_isReqUpgradeSkillLevel = 0;

    DbgLog("[GameMode] skill update pkt=0x%04X len=%u skid=%u level=%u sp=%u range=%u upgradable=%u\n",
        static_cast<unsigned int>(packet.packetId),
        static_cast<unsigned int>(packet.packetLength),
        static_cast<unsigned int>(skillId),
        static_cast<unsigned int>(ReadLE16(packet.data + 4)),
        static_cast<unsigned int>(ReadLE16(packet.data + 6)),
        static_cast<unsigned int>(ReadLE16(packet.data + 8)),
        static_cast<unsigned int>(packet.data[10]));
    PLAYER_SKILL_INFO skillInfo{};
    if (!TryGetExistingPlayerSkillInfo(skillId, skillInfo)) {
        skillInfo.SKID = skillId;
        skillInfo.m_isValid = 1;
    }

    ApplySkillUpdatePayload(packet.data, skillInfo, &CSession::SetSkillItem);
}

void HandleHomunSkillUpdate(CGameMode& mode, const PacketView& packet)
{
    if (!packet.data || packet.packetLength != 11) {
        return;
    }

    const u16 skillId = ReadLE16(packet.data + 2);
    if (!SKILL_INFO::IsHomunculusSkill(skillId)) return;
    if (mode.m_homunSkillUpgrade.skillId == skillId) mode.m_homunSkillUpgrade.awaitingPoints = true;

    DbgLog("[GameMode] homun skill update pkt=0x%04X skid=%u level=%u\n",
        static_cast<unsigned int>(packet.packetId),
        static_cast<unsigned int>(ReadLE16(packet.data + 2)),
        static_cast<unsigned int>(ReadLE16(packet.data + 4)));
    PLAYER_SKILL_INFO skillInfo;
    skillInfo.SKID = skillId;
    if (!TryGetExistingHomunSkillInfo(skillInfo.SKID, skillInfo)) {
        skillInfo = {};
        skillInfo.SKID = skillId;
        skillInfo.m_isValid = 1;
    }

    ApplySkillUpdatePayload(packet.data, skillInfo, &CSession::SetHomunSkillItem);
}

void HandleMercSkillUpdate(CGameMode&, const PacketView& packet)
{
    if (!packet.data || packet.packetLength != 11 || !g_session.m_merGID || !g_session.m_merStatus.alive) {
        return;
    }
    const int skid = ReadLE16(packet.data + 2);
    if (!SKILL_INFO::IsMercenarySkill(skid)) {
        return;
    }

    if (CGameMode* gameMode = g_modeMgr.GetCurrentGameMode()) {
        gameMode->m_isReqUpgradeSkillLevel = 0;
    }

    DbgLog("[GameMode] merc skill update pkt=0x%04X skid=%u level=%u\n",
        static_cast<unsigned int>(packet.packetId),
        static_cast<unsigned int>(ReadLE16(packet.data + 2)),
        static_cast<unsigned int>(ReadLE16(packet.data + 4)));
    PLAYER_SKILL_INFO skillInfo;
    skillInfo.SKID = skid;
    if (!TryGetExistingMercSkillInfo(skillInfo.SKID, skillInfo)) {
        skillInfo = {};
        skillInfo.SKID = skid;
        skillInfo.m_isValid = 1;
    }

    ApplySkillUpdatePayload(packet.data, skillInfo, &CSession::SetMercSkillItem);
}

void HandlePlayerSkillAdd(CGameMode&, const PacketView& packet)
{
    if (!packet.data || packet.packetLength != 39 || packet.data[38] > 1) {
        return;
    }

    DbgLog("[GameMode] add skill pkt=0x%04X len=%u\n",
        static_cast<unsigned int>(packet.packetId),
        static_cast<unsigned int>(packet.packetLength));
    PLAYER_SKILL_INFO skillInfo{};
    if (!BuildPlayerSkillListEntry(packet.data + 2, skillInfo)) {
        return;
    }
    g_session.SetSkillItem(skillInfo);
}

void HandleShortcutKeyList(CGameMode&, const PacketView& packet)
{
    constexpr int kShortcutEntrySize = 7;
    constexpr int kMinimumPacketSize = 2 + kShortcutSlotCount * kShortcutEntrySize;
    const int expectedSize = ro::net::GetPacketSize(packet.packetId);
    if (!packet.data || expectedSize < kMinimumPacketSize || packet.packetLength != expectedSize) {
        return;
    }

    for (int index = 0; index < kShortcutSlotCount; ++index) {
        const size_t offset = 2 + static_cast<size_t>(index) * kShortcutEntrySize;
        const unsigned char isSkill = packet.data[offset + 0];
        const unsigned int id = ReadLE32(packet.data + offset + 1);
        const unsigned short count = ReadLE16(packet.data + offset + 5);
        g_session.SetShortcutSlotByAbsoluteIndex(index, isSkill, id, count);
    }

    DbgLog("[GameMode] shortcut key list synced slots=%d\n", kShortcutSlotCount);
}

bool StageSessionItemList(const PacketView& packet, bool equipment, bool storage, std::list<ITEM_INFO>& items)
{
    const int stride = equipment ? ro::net::GetActiveEquipmentItemListEntrySize(packet.packetId)
        : ro::net::GetActiveStackableItemListEntrySize(packet.packetId);
    const auto stageRow = [&](const u8* row) {
        ITEM_INFO item;
        if (!(equipment ? BuildEquipInventoryItem(packet, row, item) : BuildNormalInventoryItem(packet, row, item))) {
            return false;
        }
        if (storage) item.m_wearLocation = 0;
        items.push_back(std::move(item));
        return true;
    };
    using namespace ro::item_snapshot;
    return storage ? Stage<kFirstStorageIndex, kStorageSlots>(packet, stride, equipment, stageRow)
        : Stage<kFirstInventoryIndex, kInventorySlots>(packet, stride, equipment, stageRow);
}

ro::commerce::Offer* FindLocalTradeOffer(unsigned int itemIndex)
{
    auto& trade = ro::commerce::state;
    if (!trade.tradeActive) return nullptr;
    const auto offer = std::find_if(trade.localOffer.begin(), trade.localOffer.end(), [&](const auto& entry) {
        return entry.item.m_itemIndex == itemIndex;
    });
    return offer == trade.localOffer.end() ? nullptr : &*offer;
}

void ApplyInventoryList(CGameMode& mode, const PacketView& packet, bool equipment)
{
    std::list<ITEM_INFO> items;
    if (!StageSessionItemList(packet, equipment, false, items)) return;
    auto& trade = ro::commerce::state;
    if (trade.mailPending && trade.mailAttachment.staged
        && ro::item_snapshot::IsEquipmentType(trade.mailAttachment.staged->item.m_itemType) == equipment)
        trade.mailAttachment.sendDebitSeen = true;
    if (trade.tradeActive) {
        // Server snapshots include acknowledged offers until the trade settles.
        // Keep those units reserved so the cancellation item-add can return them.
        for (auto& offer : trade.localOffer) {
            if (ro::item_snapshot::IsEquipmentType(offer.item.m_itemType) != equipment) continue;
            const auto row = std::find_if(items.begin(), items.end(), [&](const ITEM_INFO& item) {
                return item.m_itemIndex == offer.item.m_itemIndex && item.GetItemId() == offer.item.GetItemId();
            });
            const auto total = row == items.end() ? 0u : static_cast<u32>(row->m_num);
            const auto reserved = std::min(total, offer.amount);
            offer.reservedItemShortfall = offer.amount - reserved;
            if (row == items.end()) continue;
            row->m_num -= static_cast<int>(reserved);
            if (!row->m_num) items.erase(row);
        }
    }
    auto& staged = mode.m_auctionStaging;
    if (staged.stagedIndex) {
        const auto row = std::find_if(items.begin(), items.end(), [&](const ITEM_INFO& item) {
            return item.m_itemIndex == staged.stagedIndex;
        });
        if (row != items.end() && row->m_num > 0) {
            if (mode.m_auctionTransaction == CGameMode::AuctionTransaction::Register) {
                staged.registrationSnapshotItemId = row->GetItemId();
            } else if (row->GetItemId() == staged.stagedItemId && --row->m_num == 0) {
                items.erase(row);
            }
        }
    }
    const auto isActivePetEgg = [](const ITEM_INFO& item) {
        return item.GetItemId() >= 9001 && item.GetItemId() < 9050 && item.m_isDamaged;
    };
    unsigned int eggIndex = 0;
    u32 eggItemId = 0;
    if (equipment) {
        for (const auto& item : items) {
            if (isActivePetEgg(item)) {
                eggIndex = item.m_itemIndex;
                eggItemId = item.GetItemId();
            }
        }
    }

    auto& pet = g_session.m_petStatus;
    const auto* previousEgg = pet.eggIndex > 0
        ? g_session.GetInventoryItemByIndex(static_cast<unsigned int>(pet.eggIndex)) : nullptr;
    const u32 previousEggId = pet.eggItemId ? pet.eggItemId : previousEgg ? previousEgg->GetItemId() : 0;
    const bool replacedWornEquipment = g_session.ReplaceInventoryCategory(equipment, std::move(items));
    g_windowMgr.RefreshInventoryItemBindings();
    if (g_windowMgr.m_itemWnd) g_windowMgr.m_itemWnd->OnInventorySnapshotPublished(mode);
    if (staged.registrationSnapshotItemId) {
        const auto* item = g_session.GetInventoryItemByIndex(staged.stagedIndex);
        if (!item || item->GetItemId() != staged.registrationSnapshotItemId) {
            staged.registrationSnapshotItemId = 0;
        }
    }
    if (eggIndex) {
        pet.eggIndex = eggIndex;
        pet.eggItemId = eggItemId;
    } else if (pet.eggIndex > 0) {
        const auto* item = g_session.GetInventoryItemByIndex(static_cast<unsigned int>(pet.eggIndex));
        if (item && (!item->m_isDamaged || (previousEggId && item->GetItemId() != previousEggId))) {
            pet.eggIndex = -1;
            pet.eggItemId = 0;
        } else {
            pet.eggItemId = previousEggId;
        }
    }
    if (equipment || replacedWornEquipment) {
        g_session.RebuildPlayerEquipmentAppearanceFromInventory();
        SyncSessionAppearanceToLocalPlayer(mode);
    }
}

void HandleNormalInventoryList(CGameMode& mode, const PacketView& packet)
{
    if (ro::net::IsActiveNormalInventoryListPacket(packet.packetId)) ApplyInventoryList(mode, packet, false);
}

void HandleEquipInventoryList(CGameMode& mode, const PacketView& packet)
{
    if (ro::net::IsActiveEquipInventoryListPacket(packet.packetId)) ApplyInventoryList(mode, packet, true);
}

bool BuildStorageItemFromAddPacket(const PacketView& packet, ITEM_INFO& outItem)
{
    if (!packet.data || !ro::net::IsActiveStorageItemAddedPacket(packet.packetId)) return false;
    const bool typed = ro::net::IsActiveStorageItemAddedTypedPacket(packet.packetId);
    if (packet.packetLength != (typed ? 22 : 21)) return false;

    outItem = ITEM_INFO{};
    outItem.m_itemIndex = ReadLE16(packet.data + 2);
    const auto amount = ReadLE32(packet.data + 4);
    if (!amount || amount > ro::item_snapshot::kMaxStackAmount) return false;
    outItem.m_num = static_cast<int>(amount);
    outItem.SetItemId(ReadLE16(packet.data + 8));

    if (!typed) {
        outItem.m_isIdentified = packet.data[10];
        outItem.m_isDamaged = packet.data[11];
        outItem.m_refiningLevel = packet.data[12];
        outItem.m_slot[0] = ReadLE16(packet.data + 13);
        outItem.m_slot[1] = ReadLE16(packet.data + 15);
        outItem.m_slot[2] = ReadLE16(packet.data + 17);
        outItem.m_slot[3] = ReadLE16(packet.data + 19);
    } else {
        outItem.m_itemType = packet.data[10];
        outItem.m_isIdentified = packet.data[11];
        outItem.m_isDamaged = packet.data[12];
        outItem.m_refiningLevel = packet.data[13];
        outItem.m_slot[0] = ReadLE16(packet.data + 14);
        outItem.m_slot[1] = ReadLE16(packet.data + 16);
        outItem.m_slot[2] = ReadLE16(packet.data + 18);
        outItem.m_slot[3] = ReadLE16(packet.data + 20);
    }

    return outItem.m_itemIndex - ro::item_snapshot::kFirstStorageIndex < ro::item_snapshot::kStorageSlots
        && outItem.GetItemId() && outItem.m_isIdentified <= 1 && outItem.m_isDamaged <= 1;
}

void RefreshStorageItemViews()
{
    if (g_windowMgr.m_storageWnd) g_windowMgr.m_storageWnd->Invalidate();
    // A later packet in the same receive loop can reuse a just-cleared index.
    if (g_windowMgr.m_itemInfoWnd) g_windowMgr.m_itemInfoWnd->OnBoundOwnerItemsChanged(ItemInfoSource::Storage);
    if (g_windowMgr.m_npcInputWnd) g_windowMgr.m_npcInputWnd->RefreshStorageTransferPrompt();
}

void HandleStorageStatus(CGameMode&, const PacketView& packet)
{
    if (!packet.data || packet.packetLength != 6) {
        return;
    }

    const int currentCount = static_cast<int>(ReadLE16(packet.data + 2));
    const int maxCount = static_cast<int>(ReadLE16(packet.data + 4));
    if (currentCount > maxCount || maxCount > ro::item_snapshot::kStorageSlots) return;
    // An empty refresh has no category frames. The count still establishes emptiness.
    if (currentCount == 0) {
        g_session.ClearStorageItems();
    }
    const bool wasOpen = g_session.IsStorageOpen();
    g_session.OpenStorage(currentCount, maxCount);
    RefreshStorageItemViews();
    if (wasOpen) {
        return;
    }
    g_session.ClearNpcShopState(false);
    g_windowMgr.CloseNpcDialogWindows();
    g_windowMgr.CloseNpcShopWindows();
    g_windowMgr.MakeWindow(UIWindowMgr::WID_ITEMWND);
    g_windowMgr.MakeWindow(UIWindowMgr::WID_STORAGEWND);
    DbgLog("[GameMode] storage status current=%d max=%d\n", currentCount, maxCount);
}

void ApplyStorageList(const PacketView& packet, bool equipment)
{
    std::list<ITEM_INFO> items;
    if (StageSessionItemList(packet, equipment, true, items)) {
        g_session.ReplaceStorageCategory(equipment, std::move(items));
        RefreshStorageItemViews();
    }
}

void HandleNormalStorageList(CGameMode&, const PacketView& packet)
{
    if (ro::net::IsActiveNormalStorageListPacket(packet.packetId)) ApplyStorageList(packet, false);
}

void HandleEquipStorageList(CGameMode&, const PacketView& packet)
{
    if (ro::net::IsActiveEquipStorageListPacket(packet.packetId)) ApplyStorageList(packet, true);
}

void HandleStorageItemAdded(CGameMode&, const PacketView& packet)
{
    ITEM_INFO itemInfo;
    if (!g_session.IsStorageOpen() || !BuildStorageItemFromAddPacket(packet, itemInfo)) {
        return;
    }
    if (const auto* existing = g_session.GetStorageItemByIndex(itemInfo.m_itemIndex);
        existing && (existing->GetItemId() != itemInfo.GetItemId()
            || existing->m_num > static_cast<int>(ro::item_snapshot::kMaxStackAmount) - itemInfo.m_num)) return;

    g_session.AddStorageItem(itemInfo);
    RefreshStorageItemViews();
    DbgLog("[GameMode] storage add pkt=0x%04X index=%u amount=%d item=%u type=%u\n",
        static_cast<unsigned int>(packet.packetId),
        static_cast<unsigned int>(itemInfo.m_itemIndex),
        itemInfo.m_num,
        static_cast<unsigned int>(itemInfo.GetItemId()),
        static_cast<unsigned int>(itemInfo.m_itemType));
}

void HandleStorageItemRemoved(CGameMode&, const PacketView& packet)
{
    if (!g_session.IsStorageOpen() || !packet.data || packet.packetLength != 8) {
        return;
    }

    const unsigned int itemIndex = ReadLE16(packet.data + 2);
    const auto amount = ReadLE32(packet.data + 4);
    // The selected server uses a zero-count 0x00F6 as a failed-transfer
    // correction. It must not erase the storage row.
    if (!amount || amount > ro::item_snapshot::kMaxStackAmount
        || itemIndex - ro::item_snapshot::kFirstStorageIndex >= ro::item_snapshot::kStorageSlots) {
        return;
    }
    const auto* item = g_session.GetStorageItemByIndex(itemIndex);
    if (!item || item->m_num <= 0 || amount > static_cast<u32>(item->m_num)) return;

    g_session.RemoveStorageItem(itemIndex, static_cast<int>(amount));
    RefreshStorageItemViews();
    DbgLog("[GameMode] storage remove index=%u amount=%u\n",
        static_cast<unsigned int>(itemIndex),
        amount);
}

void HandleStorageClose(CGameMode&, const PacketView& packet)
{
    if (!packet.data || packet.packetLength != 2) return;
    g_session.CloseStorage();
    g_windowMgr.CloseStorageWindows();
    DbgLog("[GameMode] storage close\n");
}

// Selected 20080910 rAthena registers 0x023A, 0x023B, and 0x023C, but
// clif_parse_StoragePassword is an empty TODO, storage_changepass does
// not exist, and neither emitter has a caller. The 16-byte password
// fields have no defined transform. Drain the frames without prompting
// or sending 0x023B.
void HandleStoragePasswordRequest(CGameMode&, const PacketView& packet)
{
    if (!packet.data || packet.packetLength != 4) {
        return;
    }

    const u16 info = ReadLE16(packet.data + 2);
    if (info != 0 && info != 1 && info != 8) return;
    DbgLog("[GameMode] storage password request info=%u\n", static_cast<unsigned int>(info));
    g_windowMgr.PushChatEvent("Storage password prompts are unavailable on this client.", 0x000000FFu, 6);
}

void HandleStoragePasswordResult(CGameMode&, const PacketView& packet)
{
    if (!packet.data || packet.packetLength != 6) {
        return;
    }

    const u16 result = ReadLE16(packet.data + 2);
    if (result < 4 || result > 8) return;
    const u16 errorCount = ReadLE16(packet.data + 4);
    DbgLog("[GameMode] storage password result=%u errors=%u\n",
        static_cast<unsigned int>(result),
        static_cast<unsigned int>(errorCount));
}

void AnnouncePickedUpItem(const ITEM_INFO& itemInfo)
{
    // Ref Zc_Item_Pickup_Ack sprintf(MsgStr(MSI_GET_ITEM), name, count).
    // msgstringtable.txt index 153: "You got %s (%d).#"
    // The color argument is COLORREF 16776960 (0x00FFFF00), which is RGB(0, 255, 255).
    // Chat stores that as R in the high byte. Type 5 is the get-item chat class;
    // the Info tab is the channel that still shows it.
    const auto message=g_ttemmgr.GetItemObtainChatText(itemInfo);
    g_windowMgr.PushSourceChatEvent(message.c_str(),0x0000FFFFu,6, ro::chat::NoticeRoute::Normal, ro::chat::NoticeType::ObtainItem);
}

void HandleItemPickupAck(CGameMode& mode, const PacketView& packet)
{
    if (!ro::net::IsActiveItemPickupAckPacket(packet.packetId)) {
        return;
    }
    const bool extended = packet.packetId == ro::net::GetActiveMapReceiveProfile().itemPickupAckExtended;
    if (!packet.data || packet.packetLength != (extended ? 29 : 23)) return;

    const int result = packet.data[22];
    const u32 pickedObjectAid = !mode.m_lastPickupRequestTick || mode.m_pickupReqItemNaidList.empty()
        ? 0 : mode.m_pickupReqItemNaidList.front();
    if (result != 0) {
        if (pickedObjectAid) {
            mode.m_pickupReqItemNaidList.clear();
            mode.m_lastPickupRequestTick = 0;
        }
        // Source message3 shows chat for these known failures even when the
        // selected language resource deliberately contains an empty message.
        if(result==1 || result==2 || result==4 || result==5 || result==6)
            g_windowMgr.SendMsg(3, 0, 0);
        const auto notice=g_ttemmgr.GetPickupFailureNotice(static_cast<unsigned char>(result));
        if (!notice.empty()) {
            g_windowMgr.PushSourceChatEvent(notice.c_str(),0x00ff0000u,0, ro::chat::NoticeRoute::Normal, ro::chat::NoticeType::None);
        }
        return;
    }

    ITEM_INFO itemInfo;
    itemInfo.m_itemIndex = ReadLE16(packet.data + 2);
    itemInfo.m_num = ReadLE16(packet.data + 4);
    itemInfo.SetItemId(ReadLE16(packet.data + 6));
    if (itemInfo.m_itemIndex - ro::item_snapshot::kFirstInventoryIndex >= ro::item_snapshot::kInventorySlots
        || !itemInfo.GetItemId() || itemInfo.m_num <= 0 || itemInfo.m_num > ro::item_snapshot::kMaxStackAmount
        || packet.data[8] > 1 || packet.data[9] > 1) return;
    const auto* existing = g_session.GetInventoryItemByIndex(itemInfo.m_itemIndex);
    // A delivery refund can precede 0249. A validation failure instead
    // returns the staged item immediately after 0249. No credit is needed
    // for an in-place return unless we already received a server debit.
    auto& attachment = ro::commerce::state.mailAttachment;
    if ((ro::commerce::state.mailPending || attachment.expectFailureReturn)
        && !attachment.sendDebitSeen && !attachment.sendReturnSlot && attachment.staged
        && attachment.staged->amount == static_cast<u32>(itemInfo.m_num)
        && attachment.staged->item.GetItemId() == itemInfo.GetItemId()
        && attachment.staged->item.m_itemIndex == itemInfo.m_itemIndex
        && existing && existing->GetItemId() == itemInfo.GetItemId()) {
        attachment.sendReturnSlot = itemInfo.m_itemIndex;
        return;
    }
    // Legacy rAthena returns the staged stack via clif_additem before the
    // zero-quantity 0x0255 reply. Staging never debited our inventory.
    if (attachment.pending && attachment.pending->amount == 0 && attachment.staged
        && !attachment.clearReturnSeen && existing && existing->GetItemId() == itemInfo.GetItemId()
        && attachment.pending->item.m_itemIndex == itemInfo.m_itemIndex
        && attachment.staged->item.m_itemIndex == itemInfo.m_itemIndex
        && attachment.staged->item.GetItemId() == itemInfo.GetItemId()
        && attachment.staged->amount == static_cast<u32>(itemInfo.m_num)) {
        attachment.clearReturnSeen = true;
        DbgLog("[GameMode] mail attachment returned index=%u amount=%d item=%u\n",
            static_cast<unsigned int>(itemInfo.m_itemIndex), itemInfo.m_num, itemInfo.GetItemId());
        return;
    }
    if (existing && (existing->GetItemId() != itemInfo.GetItemId()
            || existing->m_num > static_cast<int>(ro::item_snapshot::kMaxStackAmount) - itemInfo.m_num)) return;
    itemInfo.m_isIdentified = packet.data[8];
    itemInfo.m_isDamaged = packet.data[9];
    itemInfo.m_refiningLevel = packet.data[10];
    itemInfo.m_slot[0] = ReadLE16(packet.data + 11);
    itemInfo.m_slot[1] = ReadLE16(packet.data + 13);
    itemInfo.m_slot[2] = ReadLE16(packet.data + 15);
    itemInfo.m_slot[3] = ReadLE16(packet.data + 17);
    itemInfo.m_location = ReadLE16(packet.data + 19);
    itemInfo.m_wearLocation = 0;
    itemInfo.m_itemType = packet.data[21];
    if (itemInfo.m_itemType == 10 || itemInfo.m_itemType == 16 || itemInfo.m_itemType == 17) {
        itemInfo.m_location = 0x8000;
    }
    if (packet.packetLength >= 27) {
        itemInfo.m_deleteTime = static_cast<int>(ReadLE32(packet.data + 23));
    }
    if (packet.packetLength >= 29) {
        itemInfo.m_isYours = ReadLE16(packet.data + 27);
    }

    DbgLog("[GameMode] pickup ack pkt=0x%04X index=%u amount=%d item=%u type=%u location=0x%04X wear=0x%04X result=%d expire=%d yours=%u\n",
        static_cast<unsigned int>(packet.packetId),
        static_cast<unsigned int>(itemInfo.m_itemIndex),
        itemInfo.m_num,
        itemInfo.GetItemId(),
        static_cast<unsigned int>(itemInfo.m_itemType),
        static_cast<unsigned int>(itemInfo.m_location),
        static_cast<unsigned int>(itemInfo.m_wearLocation),
        result,
        itemInfo.m_deleteTime,
        static_cast<unsigned int>(itemInfo.m_isYours));

    // An auction cancel can reannounce equipment already restored by a list.
    // The selected server allocates a separate slot for each nonstackable item.
    const bool alreadyPresent = existing && existing->m_num == 1 && itemInfo.m_num == 1
        && existing->m_itemType == itemInfo.m_itemType && ro::item_snapshot::IsEquipmentType(itemInfo.m_itemType);
    if (!alreadyPresent) {
        auto available = itemInfo;
        if (auto* offer = FindLocalTradeOffer(itemInfo.m_itemIndex);
            offer && offer->item.GetItemId() == itemInfo.GetItemId()) {
            // Both real arrivals and virtual returns fill a shortfall first.
            const auto covered = std::min(offer->reservedItemShortfall, static_cast<u32>(available.m_num));
            offer->reservedItemShortfall -= covered;
            available.m_num -= static_cast<int>(covered);
        }
        if (available.m_num) g_session.AddInventoryItem(available);
        // pc_additem may choose another empty slot when returning a full stack.
        if (ro::commerce::state.mailPending && attachment.staged && !attachment.sendDebitSeen
            && !attachment.sendReturnSlot && !existing) {
            const auto& original = attachment.staged->item;
            const auto* source = g_session.GetInventoryItemByIndex(original.m_itemIndex);
            if (source && source->m_num == available.m_num
                && attachment.staged->amount == static_cast<u32>(available.m_num)
                && original.GetItemId() == available.GetItemId() && original.m_itemType == available.m_itemType
                && original.m_refiningLevel == available.m_refiningLevel
                && std::equal(std::begin(original.m_slot), std::end(original.m_slot), std::begin(available.m_slot)))
                attachment.sendReturnSlot = available.m_itemIndex;
        }
    }
    if (auto* detail = g_windowMgr.m_itemInfoWnd) {
        detail->OnInventoryItemReceived(itemInfo.m_itemIndex);
    }
    RefreshInventoryDependentWindows();
    AnnouncePickedUpItem(itemInfo);
    g_windowMgr.ShowItemObtainNotification(itemInfo);
}

void UpsertGroundItem(CGameMode& mode,
    u32 objectId,
    u16 itemId,
    u8 identified,
    u16 tileX,
    u16 tileY,
    u16 amount,
    u8 subX,
    u8 subY,
    bool playDropAnimation)
{
    const auto existingIt = mode.m_groundItemList.find(objectId);
    const bool existed = existingIt != mode.m_groundItemList.end();
    if (!existed || existingIt->second.itemId != itemId || existingIt->second.identified != identified)
        StageGroundItemFiles(g_ttemmgr.GetResourceName(itemId, identified != 0));
    GroundItemState& item = mode.m_groundItemList[objectId];
    item.objectId = objectId;
    item.itemId = itemId;
    item.identified = identified;
    item.tileX = tileX;
    item.tileY = tileY;
    item.amount = amount;
    item.subX = subX;
    item.subY = subY;
    item.pendingDropAnimation = playDropAnimation ? 1 : 0;
    DbgLog("[GroundItem] entry obj=%u item=%u amount=%u pos=%u,%u sub=%u,%u existed=%d dropAnim=%d\n",
        objectId,
        static_cast<unsigned int>(itemId),
        static_cast<unsigned int>(amount),
        static_cast<unsigned int>(tileX),
        static_cast<unsigned int>(tileY),
        static_cast<unsigned int>(subX),
        static_cast<unsigned int>(subY),
        existed ? 1 : 0,
        playDropAnimation ? 1 : 0);
}

struct GroundItemEntry {
    u32 objectId;
    u16 itemId;
    u8 identified;
    u16 amount;
    bool dropped;
};

bool DecodeGroundItemEntry(const PacketView& packet, GroundItemEntry& entry)
{
    if (!packet.data || packet.packetLength != 17 ||
        !ro::net::IsActiveGroundItemEntryPacket(packet.packetId)) return false;
    entry.dropped = ro::net::IsActiveGroundItemDroppedPacket(packet.packetId);
    entry.objectId = ReadLE32(packet.data + 2);
    entry.itemId = ReadLE16(packet.data + 6);
    entry.identified = packet.data[8];
    entry.amount = ReadLE16(packet.data + (entry.dropped ? 15 : 13));
    return entry.objectId && entry.itemId && entry.amount && entry.identified <= 1;
}

void HandleGroundItemEntry(CGameMode& mode, const PacketView& packet)
{
    GroundItemEntry entry{};
    if (!DecodeGroundItemEntry(packet, entry)) return;
    const auto* sub = packet.data + (entry.dropped ? 13 : 15);
    UpsertGroundItem(mode, entry.objectId, entry.itemId, entry.identified,
        ReadLE16(packet.data + 9), ReadLE16(packet.data + 11), entry.amount,
        sub[0], sub[1], entry.dropped);
}

void HandleGroundItemDisappear(CGameMode& mode, const PacketView& packet)
{
    if (!packet.data || packet.packetLength != 6) {
        return;
    }

    const u32 objectId = ReadLE32(packet.data + 2);
    if (!objectId) return;
    const auto stateIt = mode.m_groundItemList.find(objectId);
    const bool hadState = stateIt != mode.m_groundItemList.end();
    const u32 itemId = hadState ? stateIt->second.itemId : 0;
    const u16 amount = hadState ? stateIt->second.amount : 0;
    bool hadWorldItem = false;
    if (mode.m_world) {
        auto& worldItems = mode.m_world->m_itemList;
        const auto worldItem = std::find_if(worldItems.begin(), worldItems.end(),
            [objectId](const CItem* item) { return item && item->m_aid == objectId; });
        if (worldItem != worldItems.end()) {
            hadWorldItem = true;
            delete *worldItem;
            worldItems.erase(worldItem);
        }
    }
    const bool matchedActor = mode.m_runtimeActors.find(objectId) != mode.m_runtimeActors.end();
    DbgLog("[GroundItem] disappear obj=%u hadState=%d item=%u amount=%u worldItem=%d actorMatch=%d\n",
        objectId,
        hadState ? 1 : 0,
        itemId,
        static_cast<unsigned int>(amount),
        hadWorldItem ? 1 : 0,
        matchedActor ? 1 : 0);
    mode.m_groundItemList.erase(objectId);
    mode.m_pickupReqItemNaidList.remove(objectId);
    if (mode.m_pickupReqItemNaidList.empty()) {
        mode.m_lastPickupRequestTick = 0;
    }
}

void HandleRentalItem(CGameMode&, const PacketView& packet)
{
    if (!packet.data) return;
    const auto& profile = ro::net::GetActiveMapReceiveProfile();
    std::vector<std::string> messages;
    if (packet.packetId == profile.rentalTimeCounter) {
        if (packet.packetLength != 8) return;
        const u16 itemId = ReadLE16(packet.data + 2);
        if (!itemId) return;
        messages = g_ttemmgr.GetRentalTimeNotices(itemId, ReadLE32(packet.data + 4));
    } else if (packet.packetId == profile.rentalItemDelete) {
        if (packet.packetLength != 6) return;
        const u16 index = ReadLE16(packet.data + 2), itemId = ReadLE16(packet.data + 4);
        if (index - ro::item_snapshot::kFirstInventoryIndex >= ro::item_snapshot::kInventorySlots
            || !itemId) return;
        // Primary Zc_Cash_Item_Delete decrements one. Selected pc_delitem then
        // sends 00AF with the full stack amount; an absent row stays absent.
        const auto* item = g_session.GetInventoryItemByIndex(index);
        if (item && item->GetItemId() == itemId) {
            g_session.RemoveInventoryItem(index, 1);
            if (g_windowMgr.m_itemWnd) g_windowMgr.m_itemWnd->Invalidate();
            if (g_windowMgr.m_equipWnd) g_windowMgr.m_equipWnd->Invalidate();
            if (g_windowMgr.m_shortCutWnd) g_windowMgr.m_shortCutWnd->Invalidate();
            g_windowMgr.RefreshInventoryItemBindings();
        }
        messages.push_back(g_ttemmgr.GetRentalDeleteNotice(itemId));
    } else return;
    // Both rental handlers send separate source messages 1 and 20.
    g_windowMgr.EnsureChatWindowVisible();
    for (const auto& message : messages) {
        g_windowMgr.PushSourceChatEvent(message.c_str(), 0x00ffff00u, 6,
            ro::chat::NoticeRoute::NormalAndCommand, ro::chat::NoticeType::None);
    }
}

void HandleItemRemove(CGameMode& mode, const PacketView& packet)
{
    if (!packet.data) {
        return;
    }

    if (!ro::net::IsActiveItemRemovePacket(packet.packetId)) {
        return;
    }

    unsigned int itemIndex = 0;
    int amount = 0;
    if (!ro::net::IsActiveExtendedItemRemovePacket(packet.packetId)) {
        if (packet.packetLength != 6) {
            return;
        }
        itemIndex = ReadLE16(packet.data + 2);
        amount = static_cast<int>(ReadLE16(packet.data + 4));
    } else {
        if (packet.packetLength != 8) {
            return;
        }
        itemIndex = ReadLE16(packet.data + 4);
        amount = static_cast<int>(ReadLE16(packet.data + 6));
        // Only the basic form defines a zero-count drop rejection.
        if (amount == 0) return;
    }

    if (itemIndex - ro::item_snapshot::kFirstInventoryIndex >= ro::item_snapshot::kInventorySlots
        || amount > ro::item_snapshot::kMaxStackAmount) return;

    if (mode.m_waitingItemThrowAck == static_cast<int>(itemIndex)) {
        mode.m_waitingItemThrowAck = 0;
    }

    // The selected pre-20091117 server reports a rejected drop as a basic
    // 0x00AF acknowledgement with count zero. It is not an inventory removal.
    if (amount == 0) {
        return;
    }

    auto& attachment = ro::commerce::state.mailAttachment;
    if (ro::commerce::state.mailPending && attachment.staged
        && attachment.staged->item.m_itemIndex == itemIndex && attachment.staged->amount == static_cast<u32>(amount))
        attachment.sendDebitSeen = true;

    if (auto* offer = FindLocalTradeOffer(itemIndex)) {
        const auto* item = g_session.GetInventoryItemByIndex(itemIndex);
        if (!item || item->GetItemId() == offer->item.GetItemId()) {
            const int available = item ? item->m_num : 0;
            if (amount > available) {
                const auto missing = offer->reservedItemShortfall + static_cast<u32>(amount - available);
                offer->reservedItemShortfall = std::min(offer->amount, missing);
            }
        }
    }
    if (packet.packetId == 0x00AF && amount == 1) {
        if (auto* detail = g_windowMgr.m_itemInfoWnd) detail->OnInventoryRefineRemoval(itemIndex);
    }
    g_session.RemoveInventoryItem(itemIndex, amount);
    RefreshInventoryDependentWindows();
}

void HandleEquipItemAck(CGameMode& mode, const PacketView& packet)
{
    if (!packet.data || packet.packetLength != 7) {
        return;
    }

    const unsigned int itemIndex = ReadLE16(packet.data + 2);
    const int wearLocation = static_cast<int>(ReadLE16(packet.data + 4));
    const int result = packet.data[6];
    if (result > 2) return;
    if (mode.m_waitingWearEquipAck == itemIndex) {
        mode.m_waitingWearEquipAck = 0;
    }

    if (result != 1 || itemIndex - ro::item_snapshot::kFirstInventoryIndex >= ro::item_snapshot::kInventorySlots
        || wearLocation == 0) {
        if (result==0 || result==2) {
            const auto notice=g_ttemmgr.GetEquipFailureNotice();
            g_windowMgr.PushSourceChatEvent(notice.c_str(),0x00ff0000u,6, ro::chat::NoticeRoute::Normal, ro::chat::NoticeType::Equip);
        }
        DbgLog("[GameMode] equip ack index=%u wear=0x%04X ok=%d\n",
            itemIndex,
            static_cast<unsigned int>(wearLocation),
            result);
        return;
    }

    // The primary GetItemInfoByIndex guard runs before moving any equip mask.
    if (!g_session.GetInventoryItemByIndex(itemIndex)) return;
    g_session.ClearInventoryWearLocationMask(wearLocation, itemIndex);
    g_session.SetInventoryItemWearLocation(itemIndex, wearLocation);
    g_session.RebuildPlayerEquipmentAppearanceFromInventory();
    SyncSessionAppearanceToLocalPlayer(mode);
    RefreshInventoryDependentWindows();
    DbgLog("[GameMode] equip ack index=%u wear=0x%04X ok=%d\n",
        itemIndex,
        static_cast<unsigned int>(wearLocation),
        result);
}

void HandleEquipAmmo(CGameMode& mode, const PacketView& packet)
{
    if (!packet.data || packet.packetLength != 4) return;
    const unsigned int itemIndex = ReadLE16(packet.data + 2);
    // The selected server converts its empty index (-1) to wire index 1.
    if (itemIndex == 0) return;
    if (itemIndex >= ro::item_snapshot::kFirstInventoryIndex) {
        const auto* item = g_session.GetInventoryItemByIndex(itemIndex);
        if (itemIndex - ro::item_snapshot::kFirstInventoryIndex >= ro::item_snapshot::kInventorySlots
            || !item || (item->m_location & 0x8000) == 0) return;
        g_session.SetInventoryItemWearLocation(itemIndex, 0x8000);
        if (mode.m_waitingWearEquipAck == itemIndex) mode.m_waitingWearEquipAck = 0;
    }
    g_session.ClearInventoryWearLocationMask(0x8000, itemIndex);
    RefreshInventoryDependentWindows();
    DbgLog("[GameMode] ammunition equip ack index=%u\n", itemIndex);
}

void RetirePlayerSkillProceed(CGameMode& mode, CPlayer& player)
{
    if (player.m_proceedType.type == 3 || player.m_proceedType.type == 4 || player.m_proceedType.type == 6) {
        player.m_proceedType.type = 0;
        player.m_isAttackRequest = 0;
    }
    mode.SynchronizePlayerSkillProceed(&player, true);
}

void RetireActorTarget(CGameMode& mode, u32 gid)
{
    if (gid == 0) return;
    g_windowMgr.RetireActorMenus(gid);
    auto* player = mode.m_world ? mode.m_world->m_player : nullptr;
    if (player && player->m_proceedTargetGid == gid) {
        player->m_proceedTargetGid = 0;
        if (player->m_proceedType.type == 3 || player->m_proceedType.type == 6) {
            RetirePlayerSkillProceed(mode, *player);
        }
    }
    if (auto* window = g_windowMgr.m_petTamingDeceiveWnd;
        window && window->GetTargetGid() == gid && !window->IsSelected()) {
        g_windowMgr.DeleteWindow(window);
    }
}

void HandleActionFailure(CGameMode& mode, const PacketView& packet)
{
    if (!packet.data || packet.packetLength != 4) return;
    const unsigned int type = ReadLE16(packet.data + 2);
    unsigned messageId;
    const char* fallback;
    u32 color = 0x00ffff64u;
    // Ref/GameModePacket.cpp Zc_action_failure selects the localized message by job.
    switch (type) {
    case 0:
        messageId = 242;
        fallback = "Please equip arrows first.";
        color = 0x000000ffu;
        break;
    case 1:
        messageId = 243;
        fallback = "You can't attack or use skills because you've exceeded the Weight Limit.";
        break;
    case 2:
        messageId = 244;
        fallback = "You can't use skills because you've exceeded the Weight Limit.";
        break;
    case 3:
        switch (g_session.m_playerJob) {
        case 12: case 4035: case 4013:
            messageId = 1040;
            fallback = "You have equipped throwing daggers.";
            break;
        case 24:
            messageId = 1175;
            fallback = "Bullets have been equipped.";
            break;
        case 25:
            return;
        default:
            messageId = 245;
            fallback = "Arrow has been equipped.";
            break;
        }
        break;
    default: return;
    }
    if (type <= 2) {
        // Stop retrying a server-rejected action until the user tries again.
        mode.SendMsg(CGameMode::GameMsg_LButtonUp, 0, 0, 0);
        mode.m_lastMonGid = 0;
        mode.m_lastLockOnMonGid = 0;
        mode.m_hasAttackChaseHint = 0;
        mode.m_attackChaseTargetGid = 0;
        mode.m_hasSkillChase = 0;
        mode.m_hasGroundSkillChase = 0;
        if (mode.m_world && mode.m_world->m_player) {
            CPlayer* player = mode.m_world->m_player;
            player->m_targetGid = 0;
            player->m_proceedTargetGid = 0;
            RetirePlayerSkillProceed(mode, *player);
        }
        g_windowMgr.SendMsg(3, 0, 0);
    }
    ro::UiMessageStrings strings;
    strings.Load();
    const auto message = strings.Get(messageId, fallback);
    g_windowMgr.SendMsg(1, reinterpret_cast<msgparam_t>(message.c_str()), color);
    DbgError("[GameMode] action failure type=%u message='%s'\n", type, message.c_str());
}

void HandleUnequipItemAck(CGameMode& mode, const PacketView& packet)
{
    if (!packet.data || packet.packetLength != 7) {
        return;
    }

    const unsigned int itemIndex = ReadLE16(packet.data + 2);
    const int wearLocation = static_cast<int>(ReadLE16(packet.data + 4));
    const int result = packet.data[6];
    if (result > 1) return;
    if (mode.m_waitingTakeoffEquipAck == itemIndex) {
        mode.m_waitingTakeoffEquipAck = 0;
    }

    if (result == 0 || itemIndex - ro::item_snapshot::kFirstInventoryIndex >= ro::item_snapshot::kInventorySlots
        || !wearLocation) {
        DbgLog("[GameMode] unequip ack index=%u wear=0x%04X ok=%d\n",
            itemIndex,
            static_cast<unsigned int>(wearLocation),
            result);
        return;
    }

    const auto* item = g_session.GetInventoryItemByIndex(itemIndex);
    if (!item || item->m_wearLocation != wearLocation) return;
    g_session.SetInventoryItemWearLocation(itemIndex, 0);
    g_session.RebuildPlayerEquipmentAppearanceFromInventory();
    SyncSessionAppearanceToLocalPlayer(mode);
    RefreshInventoryDependentWindows();
    DbgLog("[GameMode] unequip ack index=%u wear=0x%04X ok=%d\n",
        itemIndex,
        static_cast<unsigned int>(wearLocation),
        result);
}

void RetimeMovePath(CGameActor& actor, u32 oldSpeed, u32 newSpeed)
{
    if (!actor.m_isMoving || oldSpeed == 0 || newSpeed == 0 || oldSpeed == newSpeed
        || actor.m_path.m_cells.size() < 2) {
        return;
    }

    const u32 now = g_session.GetServerTime();
    for (PathCell& cell : actor.m_path.m_cells) {
        if (ro::timer::TickDelta(now, cell.arrivalTime) >= 0) {
            continue;
        }
        const u32 remain = cell.arrivalTime - now;
        cell.arrivalTime = now + static_cast<u32>((static_cast<u64>(remain) * newSpeed) / oldSpeed);
    }
    actor.m_moveEndTime = actor.m_path.m_cells.back().arrivalTime;
}

bool ApplySelfStatusUpdate(CGameMode& mode, u32 statusType, u32 value)
{
    if (statusType == kStatusSpeed) {
        // Ref Zc_Par_Change case 0 stores this on the session. CPlayer pathfinding
        // reads that value, not the speed copied off a spawn packet.
        g_session.m_speed = value;
        if (mode.m_world && mode.m_world->m_player) {
            CPlayer* player = mode.m_world->m_player;
            const u32 baked = player->m_speed != 0 ? player->m_speed : 150u;
            const u32 next = value != 0 ? value : 150u;
            RetimeMovePath(*player, baked, next);
            player->m_speed = value;
        }
        return true;
    }

    const bool updatedSession = ApplySelfStatusUpdateToSession(statusType, value);
    if (statusType == kStatusCartInfo) {
        UpdateKnownLocalCartState(true);
        ApplyPendingLocalCartState(mode);
        return true;
    }

    if (!mode.m_world || !mode.m_world->m_player) {
        return updatedSession;
    }

    CPlayer* player = mode.m_world->m_player;
    switch (statusType) {
    case kStatusHp:
        player->m_Hp = value;
        return true;
    case kStatusMaxHp:
        player->m_MaxHp = value;
        return true;
    case kStatusSp:
        player->m_Sp = value;
        return true;
    case kStatusMaxSp:
        player->m_MaxSp = value;
        return true;
    case kStatusBaseLevel:
        player->m_clevel = ClampToU16(value);
        // Ref GameModeShowEFST starts the aura when it learns clevel is 99.
        // The local client learns that from this status update.
        if (value == 99) {
            player->SendMsg(player, 126, 0, 0, 0);
        }
        return true;
    case kStatusJobLevel:
        return updatedSession;
    case kStatusBaseExp:
    case kStatusJobExp:
        player->m_Exp = value;
        return true;
    default:
        return updatedSession;
    }
}

bool ApplySelfStatUpdate(CGameMode& mode, u32 statusType, s32 baseValue, s32 plusValue)
{
    const auto* fields = FindPrimaryStat(statusType);
    if (!fields) return false;

    g_session.*fields->bonus = plusValue;
    ApplyPrimaryStatBase(mode, statusType - kStatusStr, baseValue, false);
    return true;
}

void InvalidateStatusWindows()
{
    if (g_windowMgr.m_statusWnd) {
        g_windowMgr.m_statusWnd->Invalidate();
    }
    if (g_windowMgr.m_basicInfoWnd) {
        g_windowMgr.m_basicInfoWnd->Invalidate();
    }
}

void UpdateStatusPointCost(u32 statusType, int value)
{
    const int clamped = (std::max)(0, value);
    switch (statusType) {
    case kStatusNeedStr:
        g_session.m_standardStr = clamped;
        break;
    case kStatusNeedAgi:
        g_session.m_standardAgi = clamped;
        break;
    case kStatusNeedVit:
        g_session.m_standardVit = clamped;
        break;
    case kStatusNeedInt:
        g_session.m_standardInt = clamped;
        break;
    case kStatusNeedDex:
        g_session.m_standardDex = clamped;
        break;
    case kStatusNeedLuk:
        g_session.m_standardLuk = clamped;
        break;
    default:
        break;
    }
}

void HandleGmStatusSummary(CGameMode& mode, const PacketView& packet)
{
    if (!packet.data || packet.packetLength != 42) {
        return;
    }

    const auto combat = [&](int offset) { return static_cast<s16>(ReadLE16(packet.data + offset)); };
    const auto sendLine = [](u32 color, const char* format, auto... values) {
        char text[256];
        std::snprintf(text, sizeof(text), format, values...);
        g_windowMgr.SendMsg(1, reinterpret_cast<msgparam_t>(text), color);
    };

    // Ref Zc_Ack_Status_GM prints the inspected character's stats to chat.
    if (!mode.m_gmStatusRequest.name.empty()) {
        const auto header = "[ " + mode.m_gmStatusRequest.name + " ]";
        mode.m_gmStatusRequest = {};
        sendLine(7273115, "%s", header.c_str());
    }
    sendLine(0xffff, "             STR=%3d      AGI=%3d      VIT=%3d      INT=%3d      DEX=%3d      LUK=%d",
        packet.data[2], packet.data[4], packet.data[6], packet.data[8], packet.data[10], packet.data[12]);
    sendLine(65335, "standard STR=%3d      AGI=%3d      VIT=%3d      INT=%3d      DEX=%3d      LUK=%2d",
        packet.data[3], packet.data[5], packet.data[7], packet.data[9], packet.data[11], packet.data[13]);
    sendLine(0xffff, "    attPower=%3d    refiningPow=%3d    MAXmatPow=%3d    MINmatPower=%3d       ASPD=%3d",
        combat(14), combat(16), combat(18), combat(20), combat(38));
    sendLine(65335, "itemdefPow=%3d     plusdefPow=%3d    mdefPower=%3d    plusmdefPow=%3d    plusASPD=%3d",
        combat(22), combat(24), combat(26), combat(28), combat(40));
    sendLine(0xffff, "hitSuccessVal=%3d    avoidSuccessVal=%3d    plusAvoidSuccessValue=%3d",
        combat(30), combat(32), combat(34));
}

void UpdateStatusSummaryFromPacket00BD(CGameMode& mode, const PacketView& packet)
{
    if (!packet.data || packet.packetLength != 44) {
        return;
    }

    const std::array<int, 6> baseStats = {
        static_cast<int>(packet.data[4]),
        static_cast<int>(packet.data[6]),
        static_cast<int>(packet.data[8]),
        static_cast<int>(packet.data[10]),
        static_cast<int>(packet.data[12]),
        static_cast<int>(packet.data[14]),
    };
    const std::array<int, 6> statCosts = {
        static_cast<int>(packet.data[5]),
        static_cast<int>(packet.data[7]),
        static_cast<int>(packet.data[9]),
        static_cast<int>(packet.data[11]),
        static_cast<int>(packet.data[13]),
        static_cast<int>(packet.data[15]),
    };

    ApplyStatusBaseAndCostSummary(mode, static_cast<int>(ReadLE16(packet.data + 2)), baseStats, statCosts);
    constexpr std::array<u32, 14> combatTypes = { kStatusAtk, kStatusRefineAtk,
        kStatusMatkMax, kStatusMatkMin, kStatusDef, kStatusDefBonus, kStatusMdef, kStatusMdefBonus,
        kStatusHit, kStatusFlee, kStatusFleeBonus, kStatusCritical, kStatusAspd, kStatusPlusAspd };
    for (std::size_t index = 0; index < combatTypes.size(); ++index) {
        const auto value = static_cast<s16>(ReadLE16(packet.data + 16 + index * 2));
        ApplyCombatStatusParamToSession(combatTypes[index], value, true);
    }

    InvalidateStatusWindows();
}

bool ApplySourceWeightParam(u32 statusType,u32 value)
{
    if(statusType!=24 && statusType!=25)return false;
    const int oldWeight=g_session.m_weight,oldMax=g_session.m_maxWeight;
    const int before=ro::stats::SourceWeightPercent(oldWeight,oldMax);
    if(statusType==24)g_session.m_weight=static_cast<s32>(value)/10;
    else g_session.m_maxWeight=static_cast<s32>(value)/10;
    const int after=ro::stats::SourceWeightPercent(g_session.m_weight,g_session.m_maxWeight);
    const auto notice=[](unsigned id,bool released){
        ro::UiMessageStrings table;table.Load();
        const char* fallback=id==306?"You cannot recover HP or SP while overweight.":id==307?"You cannot attack while overweight."
            :id==308?"You can recover HP and SP again.":"You can attack again.";
        const auto text=table.Get(id,fallback);
        g_windowMgr.SendMsg(3,0,0,0);
        g_windowMgr.SendMsg(1,reinterpret_cast<msgparam_t>(text.c_str()),released?0xffff00:255,7,0);
    };
    if(oldMax){
        if(statusType==24 && after>before){
            if(after>=50 && before<50)notice(306,false);
            if(after>=90 && before<90)notice(307,false);
        }else if((statusType==24 && after<before) || (statusType==25 && oldMax<g_session.m_maxWeight)){
            if(after<50 && before>=50)notice(308,true);
            if(after<90 && before>=90)notice(309,true);
        }
    }
    InvalidateStatusWindows();return true;
}

void HandleSelfStatusParam(CGameMode& mode, const PacketView& packet)
{
    if (!packet.data || packet.packetLength != 8) {
        return;
    }

    const u32 statusType = static_cast<u32>(packet.data[2])
        | (static_cast<u32>(packet.data[3]) << 8);
    const u32 value = static_cast<u32>(packet.data[4])
        | (static_cast<u32>(packet.data[5]) << 8)
        | (static_cast<u32>(packet.data[6]) << 16)
        | (static_cast<u32>(packet.data[7]) << 24);

    if(packet.packetId==0x00b0 && ApplySourceWeightParam(statusType,value))return;

    u32 previousValue = 0;
    bool hadPreviousValue = false;
    if (statusType == kStatusBaseLevel || statusType == kStatusJobLevel) {
        if (const CHARACTER_INFO* info = g_session.GetSelectedCharacterInfo()) {
            previousValue = (statusType == kStatusBaseLevel)
                ? static_cast<u32>((std::max)(0, static_cast<int>(info->level)))
                : static_cast<u32>((std::max)(0, info->joblevel));
            hadPreviousValue = previousValue > 0;
        }
    }

    if (ApplySelfStatusUpdate(mode, statusType, value)) {
        CPlayer* player = mode.m_world ? mode.m_world->m_player : nullptr;
        DbgLog("[GameMode] self status type=%u value=%u hp=%u/%u sp=%u/%u\n",
            statusType,
            value,
            static_cast<unsigned int>(player ? player->m_Hp : 0),
            static_cast<unsigned int>(player ? player->m_MaxHp : 0),
            static_cast<unsigned int>(player ? player->m_Sp : 0),
            static_cast<unsigned int>(player ? player->m_MaxSp : 0));
        InvalidateStatusWindows();

        if (hadPreviousValue && value > previousValue) {
            if (statusType == kStatusBaseLevel) {
                g_lastSelfLevelUpStatusTick = GetTickCount();
                g_lastSelfLevelUpStatusType = statusType;
                PlayBaseLevelUpPresentation(mode);
                if (mode.m_world && mode.m_world->m_player) {
                    const u32 effectId = ResolveLocalBaseLevelUpEffectId(mode);
                    DbgLog("[GameMode] local base level-up old=%u new=%u effect=%u\n",
                        static_cast<unsigned int>(previousValue),
                        static_cast<unsigned int>(value),
                        static_cast<unsigned int>(effectId));
                    if (!ShouldSuppressDuplicateLevelUpEffect(effectId)) {
                        LaunchLevelUpEffect(mode.m_world->m_player, effectId);
                        RecordLocalLevelUpEffect(effectId);
                    } else {
                        DbgLog("[GameMode] local base level-up VFX skipped (duplicate of recent notify effect=%u)\n",
                            static_cast<unsigned int>(effectId));
                    }
                }
            } else if (statusType == kStatusJobLevel) {
                g_lastSelfLevelUpStatusTick = GetTickCount();
                g_lastSelfLevelUpStatusType = statusType;
                PlayJobLevelUpPresentation(mode);
                if (mode.m_world && mode.m_world->m_player) {
                    const u32 effectId = ResolveLocalJobLevelUpEffectId(mode);
                    DbgLog("[GameMode] local job level-up old=%u new=%u effect=%u\n",
                        static_cast<unsigned int>(previousValue),
                        static_cast<unsigned int>(value),
                        static_cast<unsigned int>(effectId));
                    if (!ShouldSuppressDuplicateLevelUpEffect(effectId)) {
                        LaunchLevelUpEffect(mode.m_world->m_player, effectId);
                        RecordLocalLevelUpEffect(effectId);
                    } else {
                        DbgLog("[GameMode] local job level-up VFX skipped (duplicate of recent notify effect=%u)\n",
                            static_cast<unsigned int>(effectId));
                    }
                }
            }
        }
    }
}

void HandleSelfStatInfo(CGameMode& mode, const PacketView& packet)
{
    if (!packet.data || packet.packetLength != 14) {
        return;
    }

    const u32 statusType = ReadLE32(packet.data + 2);
    const auto baseValue = static_cast<s32>(ReadLE32(packet.data + 6));
    const auto plusValue = static_cast<s32>(ReadLE32(packet.data + 10));
    if (ApplySelfStatUpdate(mode, statusType, baseValue, plusValue)) {
        CPlayer* player = mode.m_world ? mode.m_world->m_player : nullptr;
        DbgLog("[GameMode] self stat type=%u base=%d plus=%d str=%u agi=%u vit=%u int=%u dex=%u luk=%u\n",
            statusType,
            baseValue,
            plusValue,
            static_cast<unsigned int>(player ? player->m_Str : 0),
            static_cast<unsigned int>(player ? player->m_Agi : 0),
            static_cast<unsigned int>(player ? player->m_Vit : 0),
            static_cast<unsigned int>(player ? player->m_Int : 0),
            static_cast<unsigned int>(player ? player->m_Dex : 0),
            static_cast<unsigned int>(player ? player->m_Luk : 0));
        InvalidateStatusWindows();
    }
}

void HandleInitialStatusSummary(CGameMode& mode, const PacketView& packet)
{
    UpdateStatusSummaryFromPacket00BD(mode, packet);
}

void HandleStatusChangeAck(CGameMode& mode, const PacketView& packet)
{
    if (!packet.data || packet.packetLength != 6) return;
    const u32 statusType = ReadLE16(packet.data + 2);
    if (packet.data[4] != 1) {
        for (size_t i = 0; i < mode.kAutoStatIds.size(); ++i) {
            if (mode.kAutoStatIds[i] == statusType) mode.m_SiyeonStatus[i] = 0;
        }
        return;
    }
    const u32 value = static_cast<u32>(packet.data[5]);

    if (ApplyCombatStatusParamToSession(statusType, static_cast<int>(value), true)) {
        InvalidateStatusWindows();
        return;
    }

    if (FindPrimaryStat(statusType)) {
        ApplyPrimaryStatBase(mode, statusType - kStatusStr, value, true);
    }
    InvalidateStatusWindows();
}

void HandleStatusPointCostUpdate(CGameMode& mode, const PacketView& packet)
{
    (void)mode;
    if (!packet.data || packet.packetLength != 5) {
        return;
    }

    const u32 statusType = ReadLE16(packet.data + 2);
    const int value = static_cast<int>(packet.data[4]);
    UpdateStatusPointCost(statusType, value);
    InvalidateStatusWindows();
}

void HandleNotifyTime(CGameMode& mode, const PacketView& packet)
{
    if (!packet.data || packet.packetLength < 6) {
        return;
    }

    const u32 serverTick = static_cast<u32>(packet.data[2])
        | (static_cast<u32>(packet.data[3]) << 8)
        | (static_cast<u32>(packet.data[4]) << 16)
        | (static_cast<u32>(packet.data[5]) << 24);
    if (mode.m_numNotifyTime != 0) {
        g_session.UpdateServerTime(serverTick);
    } else {
        g_session.SetServerTime(serverTick);
    }
    const auto reply = CRagConnection::instance()->ConsumeTimeSyncReply();
    if (reply && reply == mode.m_itemCompositionList.completionSync) {
        mode.ClearItemComposition();
    }
    if (reply && reply == mode.m_pendingItemComposition.completionSync) {
        mode.ClearItemComposition();
        g_windowMgr.PushChatEvent("Item compounding did not complete. Select the card and try again.", kSystemNoticeColor, 6);
    }
    if (reply && g_session.m_shopChoicePending && reply == g_session.m_shopChoiceCompletionSync
        && mode.SendMsg(CGameMode::GameMsg_RequestShopCancel, 0, 0, 0)) {
        g_windowMgr.PushSourceChatEvent("The shop did not respond. Speak to the shopkeeper again.",
            kSystemNoticeColor, 6, ro::chat::NoticeRoute::Normal, ro::chat::NoticeType::None);
    }
    if (ro::commerce::CompleteUnansweredShopBrowses(reply)) {
        g_windowMgr.PushSourceChatEvent("The seller's shop did not respond. Select the shop again.",
            kSystemNoticeColor, 6, ro::chat::NoticeRoute::Normal, ro::chat::NoticeType::None);
    }
    if (reply && reply == mode.m_gmStatusRequest.completionSync) {
        const auto notice = "No status was returned for " + mode.m_gmStatusRequest.name + ".";
        mode.m_gmStatusRequest = {};
        g_windowMgr.PushSourceChatEvent(notice.c_str(), kSystemNoticeColor, 6,
            ro::chat::NoticeRoute::Normal, ro::chat::NoticeType::None);
    }
    ++mode.m_numNotifyTime;
    if (reply && reply == mode.m_syncRequestId) {
        mode.m_receiveSyneRequestTime = 1;
        const u32 receiveTick = timeGetTime();
        g_session.RecalcAveragePingTime(receiveTick - mode.m_syncRequestTime);
    }
    DbgLog("[GameMode] notify time tick=%u count=%u\n",
        static_cast<unsigned int>(serverTick),
        static_cast<unsigned int>(mode.m_numNotifyTime));
}

u16 ReadLE16(const u8* p)
{
    return static_cast<u16>(p[0] | (static_cast<u16>(p[1]) << 8));
}

u32 ReadLE32(const u8* p)
{
    return static_cast<u32>(p[0]) |
           (static_cast<u32>(p[1]) << 8) |
           (static_cast<u32>(p[2]) << 16) |
           (static_cast<u32>(p[3]) << 24);
}

bool EndsWithMapExtension(const std::string& value, const char* extension)
{
    if (!extension) {
        return false;
    }

    const size_t extensionLen = std::strlen(extension);
    if (value.size() < extensionLen) {
        return false;
    }

    const size_t offset = value.size() - extensionLen;
    for (size_t i = 0; i < extensionLen; ++i) {
        const char lhs = static_cast<char>(std::tolower(static_cast<unsigned char>(value[offset + i])));
        const char rhs = static_cast<char>(std::tolower(static_cast<unsigned char>(extension[i])));
        if (lhs != rhs) {
            return false;
        }
    }

    return true;
}

std::string NormalizeMapName(std::string mapName)
{
    while (!mapName.empty()) {
        if (EndsWithMapExtension(mapName, ".rsw") ||
            EndsWithMapExtension(mapName, ".gat") ||
            EndsWithMapExtension(mapName, ".gnd")) {
            mapName.resize(mapName.size() - 4);
            continue;
        }
        break;
    }

    return mapName;
}

std::string ExtractPacketString(const PacketView& packet, size_t offset)
{
    if (!packet.data || packet.packetLength <= offset) {
        return {};
    }

    const size_t maxLen = static_cast<size_t>(packet.packetLength) - offset;
    size_t len = 0;
    while (len < maxLen && packet.data[offset + len] != 0) {
        ++len;
    }

    return std::string(reinterpret_cast<const char*>(packet.data + offset), len);
}

std::string ExtractFixedPacketString(const PacketView& packet, size_t offset, size_t fieldSize)
{
    if (!packet.data || packet.packetLength <= offset || fieldSize == 0) {
        return std::string();
    }

    const size_t available = static_cast<size_t>(packet.packetLength) - offset;
    const size_t maxLen = (std::min)(fieldSize, available);
    size_t len = 0;
    while (len < maxLen && packet.data[offset + len] != 0) {
        ++len;
    }

    return std::string(reinterpret_cast<const char*>(packet.data + offset), len);
}

void HandleUpdateMapInfo(CGameMode& mode, const PacketView& packet)
{
    if (!mode.m_world || !packet.data || packet.packetLength != 24) {
        return;
    }
    const std::string map = ToLowerAsciiStatus(NormalizeMapName(ExtractFixedPacketString(packet, 8, 16)));
    const std::string currentMap = ToLowerAsciiStatus(NormalizeMapName(mode.m_rswName));
    if (map.empty() || map != currentMap) {
        return;
    }
    mode.m_world->ApplyMapCellType(static_cast<s16>(ReadLE16(packet.data + 2)),
        static_cast<s16>(ReadLE16(packet.data + 4)), static_cast<s16>(ReadLE16(packet.data + 6)));
}

std::vector<std::string> SplitNpcMenuOptions(const std::string& text)
{
    std::vector<std::string> options;
    size_t start = 0;
    // The server counts only nonempty options. Choice 0xFF is reserved for cancel.
    while (start < text.size() && options.size() < 0xFE) {
        const size_t separator = text.find(':', start);
        const size_t end = (separator == std::string::npos) ? text.size() : separator;
        if (end > start) {
            options.push_back(text.substr(start, end - start));
        }
        if (separator == std::string::npos) {
            break;
        }
        start = separator + 1;
    }
    return options;
}

void CloseNpcShopWindows()
{
    g_windowMgr.CloseNpcShopWindows();
}

void RememberNpcConversation(CGameMode& mode, u32 npcId)
{
    if (npcId == 0) {
        return;
    }
    mode.m_lastNaid = npcId;
    mode.m_isOnQuest = 1;
}

void HandleNpcDialogText(CGameMode& mode, const PacketView& packet)
{
    if (!packet.data || packet.packetLength < 8) {
        return;
    }

    const u32 npcId = ReadLE32(packet.data + 4);
    RememberNpcConversation(mode, npcId);
    auto* sayWnd = static_cast<UISayDialogWnd*>(g_windowMgr.MakeWindow(UIWindowMgr::WID_SAYDIALOGWND));
    if (!sayWnd) {
        return;
    }
    auto text = ExtractPacketString(packet, 8);
    if (g_serviceType == ServiceGermany) {
        text.insert(0, ro::chat::SourceCharsetPrefix(true, 0x1f));
    }
    sayWnd->AppendText(npcId, text);
}

void HandleNpcDialogClear(CGameMode& mode, const PacketView& packet)
{
    if (!packet.data || packet.packetLength != 6) return;

    const u32 npcId = ReadLE32(packet.data + 2);
    auto* dialog = g_windowMgr.m_sayDialogWnd;
    if (npcId && mode.m_lastNaid == npcId && dialog && dialog->m_show && dialog->GetNpcId() == npcId) {
        dialog->ClearText();
    }
}

void HandleNpcDialogNext(CGameMode& mode, const PacketView& packet)
{
    if (!packet.data || packet.packetLength < 6) {
        return;
    }

    const u32 npcId = ReadLE32(packet.data + 2);
    RememberNpcConversation(mode, npcId);
    if (g_windowMgr.m_npcMenuWnd) {
        g_windowMgr.m_npcMenuWnd->HideMenu();
    }
    if (g_windowMgr.m_npcInputWnd) {
        g_windowMgr.m_npcInputWnd->HideInput();
    }

    auto* sayWnd = static_cast<UISayDialogWnd*>(g_windowMgr.MakeWindow(UIWindowMgr::WID_SAYDIALOGWND));
    if (sayWnd) {
        sayWnd->ShowNext(npcId);
    }
}

void HandleNpcDialogClose(CGameMode& mode, const PacketView& packet)
{
    if (!packet.data || packet.packetLength < 6) {
        return;
    }

    const u32 npcId = ReadLE32(packet.data + 2);
    RememberNpcConversation(mode, npcId);
    if (g_windowMgr.m_npcMenuWnd) {
        g_windowMgr.m_npcMenuWnd->HideMenu();
    }
    if (g_windowMgr.m_npcInputWnd) {
        g_windowMgr.m_npcInputWnd->HideInput();
    }

    if (g_windowMgr.m_sayDialogWnd && g_windowMgr.m_sayDialogWnd->m_show != 0) {
        g_windowMgr.m_sayDialogWnd->ShowClose(npcId);
        return;
    }

    mode.ReleaseNpcConversationLock();
    g_windowMgr.CloseNpcDialogWindows();
}

void HandleNpcDialogMenu(CGameMode& mode, const PacketView& packet)
{
    if (!packet.data || packet.packetLength < 8) {
        return;
    }

    const u32 npcId = ReadLE32(packet.data + 4);
    RememberNpcConversation(mode, npcId);
    const std::string menuText = ExtractPacketString(packet, 8);
    const std::vector<std::string> options = SplitNpcMenuOptions(menuText);
    if (g_windowMgr.m_sayDialogWnd) {
        g_windowMgr.m_sayDialogWnd->ClearAction();
    }
    if (g_windowMgr.m_npcInputWnd) {
        g_windowMgr.m_npcInputWnd->HideInput();
    }

    DbgLog("[GameMode] npc menu recv npc=%u raw='%s' visible=%u\n",
        static_cast<unsigned int>(npcId),
        menuText.c_str(),
        static_cast<unsigned int>(options.size()));

    auto* menuWnd = static_cast<UINpcMenuWnd*>(g_windowMgr.MakeWindow(UIWindowMgr::WID_NPCMENUWND));
    if (menuWnd) {
        menuWnd->SetMenu(npcId, options);
    }
}

void HandleNpcDialogNumberInput(CGameMode& mode, const PacketView& packet)
{
    if (!packet.data || packet.packetLength != 6) {
        return;
    }

    const u32 npcId = ReadLE32(packet.data + 2);
#if RO_ENABLE_QT6_UI
    // A reply belongs to the active editor even if its map sprite was
    // unloaded or never entered the world's renderable actor list.
    if (mode.m_lastNaid == npcId && g_windowMgr.m_npcMenuWnd
        && (g_windowMgr.m_npcMenuWnd->SubmitStylistInput(npcId)
            || g_windowMgr.m_npcMenuWnd->SubmitRefineInput(npcId))) return;
#endif
    if (npcId == 0 || !mode.m_world || !mode.m_world->GetGameActorByAID(npcId)) {
        return;
    }
    RememberNpcConversation(mode, npcId);
    if (g_windowMgr.m_sayDialogWnd) {
        g_windowMgr.m_sayDialogWnd->ClearAction();
    }
    if (g_windowMgr.m_npcMenuWnd) {
        g_windowMgr.m_npcMenuWnd->HideMenu();
    }

    auto* inputWnd = static_cast<UINpcInputWnd*>(g_windowMgr.MakeWindow(UIWindowMgr::WID_NPCINPUTWND));
    if (inputWnd) {
        inputWnd->OpenNumber(npcId);
    }
}

void HandleNpcDialogStringInput(CGameMode& mode, const PacketView& packet)
{
    if (!packet.data || packet.packetLength != 6) {
        return;
    }

    const u32 npcId = ReadLE32(packet.data + 2);
    // The selected server announces out-of-range and item-script NPCs before the prompt.
    if (npcId != 0 && (!mode.m_world || !mode.m_world->GetGameActorByAID(npcId))) {
        return;
    }
    RememberNpcConversation(mode, npcId);
    if (g_windowMgr.m_sayDialogWnd) {
        g_windowMgr.m_sayDialogWnd->ClearAction();
    }
    if (g_windowMgr.m_npcMenuWnd) {
        g_windowMgr.m_npcMenuWnd->HideMenu();
    }

    auto* inputWnd = static_cast<UINpcInputWnd*>(g_windowMgr.MakeWindow(UIWindowMgr::WID_NPCINPUTWND));
    if (inputWnd) {
        inputWnd->OpenString(npcId);
    }
}

void HandleNpcShopDealType(CGameMode& mode, const PacketView& packet)
{
    if (!packet.data || packet.packetLength != 6) {
        return;
    }

    const u32 npcId = ReadLE32(packet.data + 2);
    if (!npcId) {
        return;
    }
    mode.m_isOnQuest = 1;
    g_session.SetNpcShopChoice(npcId);
    CloseNpcShopWindows();
    g_windowMgr.MakeWindow(UIWindowMgr::WID_CHOOSESELLBUYWND);
}

void HandleNpcShopBuyList(CGameMode& mode, const PacketView& packet)
{
    constexpr size_t headerSize = 4;
    constexpr size_t rowSize = 11;
    if (!packet.data || packet.packetLength < headerSize
        || ReadLE16(packet.data + 2) != packet.packetLength
        || (packet.packetLength - headerSize) % rowSize != 0) {
        return;
    }

    std::vector<NPC_SHOP_ROW> rows;
    rows.reserve((packet.packetLength - headerSize) / rowSize);
    std::map<u16, size_t> firstRowByItemId;
    for (size_t offset = headerSize; offset < packet.packetLength; offset += rowSize) {
        const u16 itemId = ReadLE16(packet.data + offset + 9);
        if (!itemId) return;
        const auto [first, inserted] = firstRowByItemId.try_emplace(itemId, rows.size());
        if (!inserted) {
            // The server resolves a purchase by the first matching catalog ID.
            rows.push_back(rows[first->second]);
            continue;
        }
        NPC_SHOP_ROW row{};
        row.price = ReadLE32(packet.data + offset + 0);
        row.secondaryPrice = ReadLE32(packet.data + offset + 4);
        row.itemInfo.m_itemType = packet.data[offset + 8];
        row.itemInfo.SetItemId(itemId);
        row.itemInfo.m_isIdentified = 1;
        rows.push_back(std::move(row));
    }

    mode.m_isOnQuest = 1;
    g_windowMgr.CloseNpcShopQuantityPrompt();
    g_session.SetNpcShopRows(g_session.m_shopNpcId, NpcShopMode::Buy, rows);
    if (g_windowMgr.m_chooseSellBuyWnd) {
        g_windowMgr.DeleteWindow(g_windowMgr.m_chooseSellBuyWnd);
    }
    g_windowMgr.MakeWindow(UIWindowMgr::WID_ITEMSHOPWND);
    g_windowMgr.MakeWindow(UIWindowMgr::WID_ITEMPURCHASEWND);
}

void HandleNpcCashShopList(CGameMode& mode, const PacketView& packet)
{
    constexpr size_t headerSize = 12;
    constexpr size_t rowSize = 11;
    if (!packet.data || packet.packetLength < headerSize || ReadLE16(packet.data + 2) != packet.packetLength
        || (packet.packetLength - headerSize) % rowSize != 0) return;

    std::vector<NPC_SHOP_ROW> rows;
    rows.reserve((packet.packetLength - headerSize) / rowSize);
    std::unordered_set<u16> itemIds;
    for (size_t offset = headerSize; offset < packet.packetLength; offset += rowSize) {
        const u8* data = packet.data + offset;
        const auto id = ReadLE16(data + 9);
        const auto price = ReadLE32(data);
        const auto discount = ReadLE32(data + 4);
        if (!id || !price || !discount || price > 0x7fffffffu || discount > price || !itemIds.insert(id).second) return;
        auto& row = rows.emplace_back();
        row.price = price;
        row.secondaryPrice = discount;
        row.itemInfo.m_itemType = data[8];
        row.itemInfo.SetItemId(id);
        row.itemInfo.m_isIdentified = 1;
    }

    mode.m_isOnQuest = 1;
    g_windowMgr.CloseNpcShopQuantityPrompt();
    g_session.SetNpcShopRows(g_session.m_shopNpcId, NpcShopMode::Buy, rows);
    g_session.m_shopUsesCash = true;
    ++g_session.m_cashShopQuote;
    g_session.m_cashShopPoints = ReadLE32(packet.data + 4);
    g_session.m_kafraShopPoints = ReadLE32(packet.data + 8);
    g_windowMgr.CloseNpcShopWindows();
    g_windowMgr.MakeWindow(UIWindowMgr::WID_ITEMSHOPWND);
    g_windowMgr.MakeWindow(UIWindowMgr::WID_ITEMPURCHASEWND);
}

void HandleNpcCashShopResult(CGameMode& mode, const PacketView& packet)
{
    if (!packet.data || packet.packetLength != 12 || !g_session.m_cashShopPending) return;
    g_session.m_cashShopPending = false;
    if (g_session.m_shopUsesCash && g_session.m_cashShopPendingQuote == g_session.m_cashShopQuote) {
        g_session.m_cashShopPoints = ReadLE32(packet.data + 2);
        g_session.m_kafraShopPoints = ReadLE32(packet.data + 6);
        if (g_windowMgr.m_itemShopWnd) g_windowMgr.m_itemShopWnd->Invalidate();
        if (g_windowMgr.m_itemPurchaseWnd) g_windowMgr.m_itemPurchaseWnd->Invalidate();
    }
    constexpr unsigned messageIds[] = {54, 1227, 1228, 56, 1229, 1230, 1254, 0, 0};
    constexpr const char* fallback[] = {"The deal has successfully completed.",
        "The cash shop is unavailable.", "The cash shop could not complete the purchase.",
        "You cannot carry more items.", "You cannot purchase items while trading.",
        "The item information is incorrect.", "You do not have enough points.",
        "The purchase exceeds the item limit.", "Some items could not be purchased."};
    const auto result = ReadLE16(packet.data + 10);
    if (result >= std::size(fallback)) return;
    ro::UiMessageStrings strings;
    strings.Load();
    const auto text = messageIds[result] ? strings.Get(messageIds[result], fallback[result]) : fallback[result];
    if (result != 5) g_windowMgr.SendMsg(3, 0, 0);
    RecordChat(mode, text, result == 0 ? 0x0000ffffu : 0x00ff0000u, 6,
        {ro::chat::NoticeRoute::Normal, ro::chat::NoticeType::None, {}});
}

void HandleNpcShopSellList(CGameMode& mode, const PacketView& packet)
{
    if (!packet.data || packet.packetLength < 4) {
        return;
    }

    const size_t payloadLength = static_cast<size_t>(packet.packetLength - 4);
    if (payloadLength % 10 != 0) {
        return;
    }

    mode.m_isOnQuest = 1;

    std::vector<NPC_SHOP_ROW> rows;
    rows.reserve(payloadLength / 10);
    for (size_t offset = 4; offset + 10 <= static_cast<size_t>(packet.packetLength); offset += 10) {
        const unsigned int itemIndex = ReadLE16(packet.data + offset + 0);
        const ITEM_INFO* itemInfo = g_session.GetInventoryItemByIndex(itemIndex);
        if (!itemInfo || itemInfo->m_wearLocation != 0) {
            continue;
        }

        NPC_SHOP_ROW row{};
        row.itemInfo = *itemInfo;
        row.sourceItemIndex = itemIndex;
        row.price = ReadLE32(packet.data + offset + 2);
        row.secondaryPrice = ReadLE32(packet.data + offset + 6);
        row.availableCount = itemInfo->m_num;
        rows.push_back(std::move(row));
    }

    g_windowMgr.CloseNpcShopQuantityPrompt();
    g_session.SetNpcShopRows(g_session.m_shopNpcId, NpcShopMode::Sell, rows);
    if (g_windowMgr.m_chooseSellBuyWnd) {
        g_windowMgr.DeleteWindow(g_windowMgr.m_chooseSellBuyWnd);
    }
    g_windowMgr.MakeWindow(UIWindowMgr::WID_ITEMSHOPWND);
    g_windowMgr.MakeWindow(UIWindowMgr::WID_ITEMSELLWND);
}

void ShowNpcShopResultNotice(const char* text, u32 colorRef)
{
    g_windowMgr.SendMsg(3, 0, 0);
    g_windowMgr.SendMsg(1, reinterpret_cast<msgparam_t>(text), colorRef);
}

void HandleNpcShopBuyResult(CGameMode& mode, const PacketView& packet)
{
    if (!packet.data || packet.packetLength < 3) {
        return;
    }

    if (!g_session.ConsumeNpcShopResultForNotice(NpcShopMode::Buy)) return;

    switch (packet.data[2]) {
    case 0:
        ShowNpcShopResultNotice("The deal has successfully completed.", 0x00FFFF00u);
        break;
    case 1:
        ShowNpcShopResultNotice("You do not have enough zeny.", 0x000000FFu);
        break;
    case 2:
        ShowNpcShopResultNotice("You cannot carry more items because you are overweight.", 0x000000FFu);
        break;
    case 3:
        ShowNpcShopResultNotice("You cannot carry any more items.", 0x000000FFu);
        break;
    default:
        break;
    }

}

void HandleNpcShopSellResult(CGameMode& mode, const PacketView& packet)
{
    if (!packet.data || packet.packetLength < 3) {
        return;
    }

    if (!g_session.ConsumeNpcShopResultForNotice(NpcShopMode::Sell)) return;

    if (packet.data[2] == 0) {
        ShowNpcShopResultNotice("The deal has successfully completed.", 0x00FFFF00u);
    } else if (packet.data[2] == 1) {
        ShowNpcShopResultNotice("The deal has failed.", 0x000000FFu);
    }

}

std::string SanitizeNpcDisplayName(std::string name)
{
    const size_t hashPos = name.find('#');
    if (hashPos != std::string::npos) {
        name.resize(hashPos);
    }
    return name;
}

enum : u8 {
    kChatChannelNormal = 0,
    kChatChannelPlayer = 1,
    kChatChannelWhisper = 2,
    kChatChannelParty = 3,
    kChatChannelBroadcast = 4,
    kChatChannelBattlefield = 5,
    kChatChannelSystem = 6,
    kChatChannelGuild = 7,
};

void HandleNpcProgress(CGameMode& mode, const PacketView& packet)
{
    if (packet.data && packet.packetLength == 10) {
        // Zc_Progress uses the duration and leaves the gauge's original colors in place.
        mode.StartNpcProgress(ReadLE32(packet.data + 6), timeGetTime());
    }
}

void HandleNpcProgressCancel(CGameMode& mode, const PacketView& packet)
{
    if (packet.data && packet.packetLength == 2) {
        mode.CancelNpcProgress(*CRagConnection::instance());
    }
}

void HandleCompass(CGameMode& mode, const PacketView& packet)
{
    if (!packet.data || packet.packetLength != 23) {
        return;
    }

    // Zc_compass ignores the NPC ID and keys the marker by the byte at 18.
    const u32 type = ReadLE32(packet.data + 6);
    const u32 id = packet.data[18];
    if (type == 2) {
        mode.m_compassPosList.erase(id);
        return;
    }

    mode.m_compassPosList[id] = CompassMarker{
        static_cast<int>(ReadLE32(packet.data + 10)),
        static_cast<int>(ReadLE32(packet.data + 14)),
        ReadLE32(packet.data + 19) | 0xFF000000u,
        type,
        timeGetTime(),
    };
}

void HandleNotifyMapInfo(CGameMode& mode, const PacketView& packet)
{
    if (!packet.data || packet.packetLength != 4) {
        return;
    }

    const u16 type = ReadLE16(packet.data + 2);
    const char* message = nullptr;
    // Ref supplies Win32 COLORREF 0x00FFFF00; chat stores packed RGB.
    u32 color = 0x0000FFFFu;
    switch (type) {
    case 0:
        message = "Teleport is not allowed in this area.";
        color = 0x00FF0000u;
        break;
    case 1:
        message = "Saved point cannot be memorized.";
        break;
    case 2:
        message = "Skills cannot be used in this area.";
        break;
    case 3:
        mode.m_waitingUseItemAck = 0;
        message = "Items cannot be used in this area.";
        break;
    default:
        return;
    }

    RecordChat(mode, message, color, kChatChannelSystem,
        {ro::chat::NoticeRoute::NormalAndCommand, ro::chat::NoticeType::None, {}});
}

struct ChatEntry {
    std::string text;
    u32 color;
    u8 channel;
};

struct BroadcastPayload {
    std::string text;
    u32 color = ro::chat::ColorRefToUiRgb(0x0000FFFFu);
    int fontPixels = 0;
    bool siege = false;
};

struct MapChangeInfo {
    std::string mapName;
    int x = 0;
    int y = 0;
    u32 ip = 0;
    u16 port = 0;
    bool hasPosition = false;
    bool hasServerMove = false;
};

bool ParseHexColor(const std::string& src, size_t offset, u32& outColor)
{
    if (src.size() < offset + 6) {
        return false;
    }

    char hex[7] = {};
    std::memcpy(hex, src.data() + offset, 6);
    unsigned int parsed = 0;
    if (std::sscanf(hex, "%x", &parsed) != 1) {
        return false;
    }

    outColor = parsed & 0x00FFFFFFu;
    return true;
}

std::string StripInlineColorCodes(const std::string& text)
{
    if (text.empty()) {
        return text;
    }

    std::string cleaned;
    cleaned.reserve(text.size());
    for (size_t i = 0; i < text.size(); ++i) {
        u32 ignoredColor = 0;
        if (text[i] == '^' && ParseHexColor(text, i + 1, ignoredColor)) {
            i += 6;
            continue;
        }
        cleaned.push_back(text[i]);
    }
    return cleaned;
}

bool ParseMapChangePacket(const PacketView& packet, MapChangeInfo& outInfo)
{
    outInfo = {};

    if (!packet.data || !ro::net::IsActiveMapChangePacket(packet.packetId)) {
        return false;
    }
    const bool serverMove = ro::net::IsActiveServerMoveMapChangePacket(packet.packetId);
    if (packet.packetLength != (serverMove ? 28 : 22)) {
        return false;
    }

    constexpr size_t kMapNameBytes = 16;
    const char* rawMapName = reinterpret_cast<const char*>(packet.data + 2);
    size_t mapNameLen = 0;
    while (mapNameLen < kMapNameBytes && rawMapName[mapNameLen] != '\0') {
        ++mapNameLen;
    }
    outInfo.mapName = NormalizeMapName(std::string(rawMapName, mapNameLen));
    outInfo.x = static_cast<int>(ReadLE16(packet.data + 18));
    outInfo.y = static_cast<int>(ReadLE16(packet.data + 20));
    outInfo.hasPosition = true;

    if (serverMove) {
        outInfo.ip = ReadLE32(packet.data + 22);
        outInfo.port = ReadLE16(packet.data + 26);
        if (!outInfo.ip || !outInfo.port) {
            return false;
        }
        outInfo.hasServerMove = true;
    }

    return !outInfo.mapName.empty();
}

bool SendLoadEndAckPacket()
{
    const u16 opcode = ro::net::GetActiveMapGameplaySendProfile().notifyActorInit;
    u8 packet[2] = {
        static_cast<u8>(opcode & 0xFFu),
        static_cast<u8>((opcode >> 8) & 0xFFu)
    };

    const bool sent = CRagConnection::instance()->SendPacket(
        reinterpret_cast<const char*>(packet),
        static_cast<int>(sizeof(packet)));
    DbgLog("[GameMode] load end ack opcode=0x%04X sent=%d\n",
        opcode,
        sent ? 1 : 0);
    return sent;
}

bool IsSameMapAlreadyLoaded(const CGameMode& mode, const MapChangeInfo& info)
{
    if (info.mapName.empty()
        || mode.m_mapLoadingStage != CGameMode::MapLoading_None
        || !mode.m_world
        || !mode.m_world->m_player
        || !mode.m_world->m_ground
        || !mode.m_view
        || mode.m_rswName[0] == '\0') {
        return false;
    }

    const std::string currentMap = ToLowerAsciiStatus(NormalizeMapName(std::string(mode.m_rswName)));
    const std::string targetMap = ToLowerAsciiStatus(info.mapName);
    return !currentMap.empty() && currentMap == targetMap;
}

void RetirePlayerActionsForMapChange(CGameMode& mode)
{
    mode.SendMsg(78, 0, 0, 0);
    if (CPlayer* player = mode.m_world ? mode.m_world->m_player : nullptr) {
        player->m_targetGid = 0;
        player->m_proceedTargetGid = 0;
        player->m_isAttackRequest = 0;
        player->m_proceedType.type = 0;
        mode.SynchronizePlayerSkillProceed(player, true);
    }
}

void PrepareSameMapWarpReuse(CGameMode& mode)
{
    mode.ClearChatRoomState();
    mode.m_pvpRankStartTick = 0;
    mode.CloseAuctionSearch();
    g_windowMgr.DeleteWindow(g_windowMgr.m_auctionWnd);
    mode.m_recallPartnerName.clear();
    g_session.m_petStatus.ResetMapState();
    mode.m_expectedDisguiseActionCopy.reset();
    mode.m_expectedDisguiseStateCopy.reset();
    mode.m_expectedDisguiseNoDamageCopy.reset();
    mode.m_expectedDisguiseSkillDamageCopy.reset();
    mode.ResetCompanionMapState();
    g_windowMgr.CloseCompanionWindows(true);
    g_windowMgr.CloseCompanionWindows(false);
    const int draggedSkill = mode.m_dragInfo.skillId;
    if (mode.m_dragType == static_cast<int>(DragType::ShortcutSkill)
        && ((draggedSkill >= 8000 && draggedSkill < 8017) || SKILL_INFO::IsMercenarySkill(draggedSkill))) {
        mode.m_dragType = 0;
        mode.m_dragInfo = {};
    }
    if (auto* box = g_windowMgr.m_roomMessageBox; box && box->HasCancel()
        && (box->GetMessageId() == 601 || box->GetMessageId() == 356))
        box->Dismiss(false);
    if (g_windowMgr.m_petInfoWnd) g_windowMgr.DeleteWindow(g_windowMgr.m_petInfoWnd);
    if (g_windowMgr.m_petTamingDeceiveWnd) g_windowMgr.DeleteWindow(g_windowMgr.m_petTamingDeceiveWnd);
    if (g_windowMgr.m_petEggListWnd) g_windowMgr.DeleteWindow(g_windowMgr.m_petEggListWnd);
    CPlayer* const player = mode.m_world ? mode.m_world->m_player : nullptr;
    if (!player) {
        return;
    }

    player->m_pk_rank = 0;
    player->m_pk_total = 0;
    player->RemoveEffectById(kPvpTopRankEffect);

    for (auto it = mode.m_runtimeActors.begin(); it != mode.m_runtimeActors.end(); ) {
        CGameActor* actor = it->second;
        if (actor == player && it->first == player->m_gid) {
            ++it;
            continue;
        }

        if (actor && actor != player) {
            mode.m_world->NotifyActorDeleted(actor);
            mode.m_world->UnregisterActor(actor);
            actor->UnRegisterPos();
            delete actor;
        }
        it = mode.m_runtimeActors.erase(it);
    }

    mode.m_actorPosList.clear();
    mode.m_aidList.clear();
    mode.m_actorNameList.clear();
    mode.m_actorNameReqTimer.clear();
    mode.m_actorNameListByGID.clear();
    mode.m_actorNameByGIDReqTimer.clear();
    mode.m_characterNameCache.clear();
    mode.m_characterNameReqTimer.clear();
    mode.m_partyPosList.clear();
    mode.m_guildPosList.clear();
    mode.m_pickupReqItemNaidList.clear();
    mode.m_groundItemList.clear();

    if (mode.m_world) {
        for (CItem* item : mode.m_world->m_itemList) {
            delete item;
        }
        mode.m_world->m_itemList.clear();
    }

    player->m_zoom = 1.0f;
    player->m_shadowOn = 1;
    player->m_shadowZoom = 1.0f;
    player->m_isMoving = 0;
    player->m_isWaitingMoveAck = 0;
    player->m_path.Reset();
    player->m_moveStartTime = 0;
    player->m_moveEndTime = 0;
    player->m_moveSrcX = g_session.m_playerPosX;
    player->m_moveSrcY = g_session.m_playerPosY;
    player->m_moveDestX = g_session.m_playerPosX;
    player->m_moveDestY = g_session.m_playerPosY;
    player->m_lastTlvertX = g_session.m_playerPosX;
    player->m_lastTlvertY = g_session.m_playerPosY;
    player->m_pos.x = TileToWorldCoordX(mode.m_world, g_session.m_playerPosX);
    player->m_pos.z = TileToWorldCoordZ(mode.m_world, g_session.m_playerPosY);
    player->m_pos.y = mode.m_world && mode.m_world->m_attr
        ? mode.m_world->m_attr->GetHeight(player->m_pos.x, player->m_pos.z)
        : 0.0f;
    player->m_moveStartPos = player->m_pos;
    player->m_moveEndPos = player->m_pos;
    player->m_roty = PacketDirToRotationDegrees(g_session.m_playerDir);
    if (mode.m_isPlayerDead) {
        // A save-point warp on the loaded map reuses the corpse actor.
        player->SendMsg(player, 98, 0, 0, 0);
    } else if (CPc* pc = dynamic_cast<CPc*>(player)) {
        pc->InvalidateBillboard();
    }

    // The runtime map owns the player by its map actor ID, which is normally
    // the account ID. A second entry under the character ID would delete it twice.
    mode.m_runtimeActors[player->m_gid] = player;
    mode.m_actorPosList[player->m_gid] = CellPos{ g_session.m_playerPosX, g_session.m_playerPosY };
    mode.m_aidList[player->m_gid] = GetTickCount();
    mode.m_lastPcGid = player->m_gid;
    mode.m_lastMonGid = 0;
    mode.m_lastLockOnMonGid = 0;
    mode.StopAutoFollow();
    mode.m_lastMoveRequestCellX = -1;
    mode.m_lastMoveRequestCellY = -1;
    mode.m_heldMoveTargetCellX = -1;
    mode.m_heldMoveTargetCellY = -1;
    mode.m_groundWalk.reset();
    mode.m_hasHeldMoveTarget = 0;
    mode.m_lastMoveRequestTick = 0;
    mode.m_lastAttackRequestTick = 0;
    mode.m_lastPickupRequestTick = 0;
    mode.m_attackChaseTargetGid = 0;
    mode.m_attackChaseTargetCellX = 0;
    mode.m_attackChaseTargetCellY = 0;
    mode.m_attackChaseSourceCellX = 0;
    mode.m_attackChaseSourceCellY = 0;
    mode.m_attackChaseRange = 0;
    mode.m_hasAttackChaseHint = 0;
    mode.m_isLeftButtonHeld = 0;
    mode.m_isOnQuest = 0;
    mode.m_isPlayerDead = 0;
    mode.m_sentLoadEndAck = 0;
    mode.m_mapLoadingStage = CGameMode::MapLoading_None;
    mode.m_mapLoadingStartTick = 0;
    mode.m_mapLoadingAckTick = 0;
    mode.m_lastActorBootstrapPacketTick = GetTickCount();
}


void FaceActorTowardPosition(CGameActor* actor, const vector3d& targetPos)
{
    if (!actor) {
        return;
    }

    const float dx = targetPos.x - actor->m_pos.x;
    const float dz = targetPos.z - actor->m_pos.z;
    if (dx == 0.0f && dz == 0.0f) {
        return;
    }

    actor->m_roty = std::atan2(dx, -dz) * (180.0f / 3.14159265f);
    if (actor->m_roty < 0.0f) {
        actor->m_roty += 360.0f;
    }
    if (actor->m_roty >= 360.0f) {
        actor->m_roty -= 360.0f;
    }
}

void StopActorMovementForAction(CGameActor* actor)
{
    if (!actor) {
        return;
    }

    actor->m_isMoving = 0;
    actor->m_path.Reset();
    actor->m_moveStartPos = actor->m_pos;
    actor->m_moveEndPos = actor->m_pos;
    actor->m_moveStartTime = 0;
    actor->m_moveEndTime = 0;
}

bool IsLikelyPlayerGid(u32 gid);

void StartPickupAnimation(CGameMode& mode, CGameActor* actor, u32 objectAid)
{
    if (!mode.m_world || !actor || objectAid == 0 || !actor->m_isPc) {
        return;
    }

    actor->m_isSitting = 0;
    actor->m_targetGid = 0;
    StopActorMovementForAction(actor);

    for (CItem* item : mode.m_world->m_itemList) {
        if (!item || item->m_aid != objectAid) {
            continue;
        }
        FaceActorTowardPosition(actor, item->m_pos);
        break;
    }

    DbgLog("[ActorTrace2] pickup before actor=%p gid=%u state=%d base=%d cur=%d motion=%d isPc=%d isCPc=%d item=%u roty=%.1f\n",
        static_cast<void*>(actor),
        actor->m_gid,
        actor->m_stateId,
        actor->m_baseAction,
        actor->m_curAction,
        actor->m_curMotion,
        actor->m_isPc,
        dynamic_cast<CPc*>(actor) != nullptr,
        objectAid,
        actor->m_roty);
    actor->SetState(kGameActorPickupStateId);
    DbgLog("[ActorTrace2] pickup after SetState actor=%p gid=%u state=%d base=%d cur=%d motion=%d atkMotion=%.1f\n",
        static_cast<void*>(actor),
        actor->m_gid,
        actor->m_stateId,
        actor->m_baseAction,
        actor->m_curAction,
        actor->m_curMotion,
        actor->m_attackMotion);
    actor->ProcessMotion();
    DbgLog("[ActorTrace2] pickup after ProcessMotion actor=%p gid=%u state=%d base=%d cur=%d motion=%d finished=%d atkMotion=%.1f\n",
        static_cast<void*>(actor),
        actor->m_gid,
        actor->m_stateId,
        actor->m_baseAction,
        actor->m_curAction,
        actor->m_curMotion,
        actor->m_isMotionFinished,
        actor->m_attackMotion);

    if (CPc* pcActor = dynamic_cast<CPc*>(actor)) {
        pcActor->InvalidateBillboard();
    }
}

int ResolveWorldActionDirFromRotation(float rotationDegrees)
{
    const int roundedDir = static_cast<int>(std::floor((rotationDegrees + 22.5f) / 45.0f));
    return roundedDir & 7;
}

void StartSitStandAnimation(CGameActor* actor, bool sitting)
{
    if (!actor) {
        return;
    }

    StopActorMovementForAction(actor);
    actor->m_targetGid = 0;
    actor->m_attackMotion = -1.0f;
    actor->m_isSitting = sitting ? 1 : 0;
    actor->m_stateId = 0;
    actor->m_stateStartTick = 0;
    actor->m_isMotionFinished = 0;
    actor->m_isMotionFreezed = 0;
    actor->ClearCastMotionFreeze();
    actor->m_motionType = 0;

    // Posture updates should snap directly to the steady sit/idle pose instead
    // of entering a transient animation state like attack or pickup.
    const int baseAction = (actor->m_isPc && sitting) ? 16 : 0;
    const int resolvedAction = baseAction + ResolveWorldActionDirFromRotation(actor->m_roty);
    actor->m_baseAction = baseAction;
    actor->m_curAction = resolvedAction;
    actor->m_curMotion = 0;
    actor->m_oldBaseAction = baseAction;
    actor->m_oldMotion = 0;

    if (CPc* pcActor = dynamic_cast<CPc*>(actor)) {
        const int headMotion = (std::max)(0, (std::min)(pcActor->m_headDir, 2));
        pcActor->m_curMotion = headMotion;
        pcActor->m_oldMotion = headMotion;
        pcActor->InvalidateBillboard();
    }
    actor->m_stateId = 0;
}

struct SkillFailNotice
{
    int messageId = -1;
    std::string message;
    int color = kSystemNoticeColor;
};

struct SkillFailNoticeSet
{
    std::array<SkillFailNotice, 2> notices{};
    std::size_t count = 0;
};

SkillFailNoticeSet ResolveSkillFailNotices(u16 skillId, s16 reason, u16 itemId, u8 cause, bool skillFailEnabled)
{
    SkillFailNoticeSet result;
    if (cause == 0) {
        if (skillId == 1) {
            static constexpr int basicSkillMessageIds[] = { 0x9F, 0xA0, 0xA1, 0xA2, 0xA3, 0xA4, 0xA5 };
            static constexpr const char* basicSkillMessages[] = {
                "You haven't learned enough Basic Skills to Trade.",
                "You haven't learned enough Basic Skills to use Emotion icons.",
                "You haven't learned enough Basic Skills to Sit.",
                "You haven't learned enough Basic Skills to create a chat room.",
                "You haven't learned enough Basic Skills to Party.",
                "You haven't learned enough skills to Shout.",
                "You haven't learned enough skills for Pking.",
            };
            if (reason >= 0 && static_cast<std::size_t>(reason) < std::size(basicSkillMessageIds)) {
                result.notices[result.count++] = { basicSkillMessageIds[reason], basicSkillMessages[reason] };
            } else if (reason == 7) {
                result.notices[result.count++] = { 0x17F, "You haven't learned enough skills for aligning.", 255 };
                result.notices[result.count++] = { 0x518, "Insufficient Skill Level for joining a Party." };
            } else if (reason == 8) {
                result.notices[result.count++] = { 0x518, "Insufficient Skill Level for joining a Party." };
            }
        } else if (skillId == 27) {
            result.notices[result.count++] = { 0xD6, "Skill Level is not high enough." };
        } else if (skillId == 50) {
            result.notices[result.count++] = { 0xCD, "Steal has failed." };
        } else if (skillId == 52) {
            result.notices[result.count++] = { 0xCF, "Envenom skill has failed." };
        } else if (skillFailEnabled) {
            result.notices[result.count++] = { 0xCC, "Skill has failed." };
        }
        return result;
    }

    switch (cause) {
    case 1:
        result.notices[0] = { 0xCA, "Not Enough SP" };
        break;
    case 2:
        result.notices[0] = { 0xCB, "Not Enough HP" };
        break;
    case 3:
        result.notices[0] = { 0x328, "You do not have enough ingredients." };
        break;
    case 4:
        if (!skillFailEnabled) return result;
        result.notices[0] = { 0xDB, "There is a Delay after using a Skill." };
        break;
    case 5:
        result.notices[0] = { 0xE9, "Skill has failed because you do not have enough zeny." };
        break;
    case 6:
        result.notices[0] = { 0xEF, "The skill cannot be used with this weapon." };
        break;
    case 7:
        result.notices[0] = { 0xF6, "Red Gemstone required." };
        break;
    case 8:
        result.notices[0] = { 0xF7, "Blue Gemstone required." };
        break;
    case 9:
        result.notices[0] = { 0x244, "You can't use this Skill because you are over your Weight Limit." };
        break;
    case 10:
        if (!skillFailEnabled) return result;
        result.notices[0] = { 0x11D, "Skill has failed." };
        break;
    case 11:
        if (!skillFailEnabled || (skillId != 2201 && skillId != 2451)) return result;
        result.notices[0] = { -1, "This skill cannot be used on that target." };
        break;
    case 19:
        if (!skillFailEnabled || !((skillId >= 2222 && skillId <= 2224) || skillId == 2229)) return result;
        result.notices[0] = { -1, "All elemental sphere slots are full." };
        break;
    case 20:
        if (!skillFailEnabled || skillId != 2230) return result;
        result.notices[0] = { -1, "Release requires an elemental sphere." };
        break;
    case 23:
        if (!skillFailEnabled || skillId != 2037) return result;
        result.notices[0] = { -1, "Use Rolling Cutter before Cross Ripper Slasher." };
        break;
    // Dedicated rAthena failures omit the item ID and amount.
    case 12: result.notices[0] = { -1, "You cannot carry any more Ancilla." }; break;
    case 13: result.notices[0] = { -1, "Holy Water required." }; break;
    case 14: result.notices[0] = { -1, "Ancilla required." }; break;
    case 24: result.notices[0] = { -1, "Paint Brush required." }; break;
    case 34: result.notices[0] = { -1, "Kunai must be equipped to use this skill." }; break;
    case 37: result.notices[0] = { -1, "Cannon Ball required." }; break;
    case 43: result.notices[0] = { -1, "Guillotine Cross poison required." }; break;
    case 51: result.notices[0] = { -1, "Spell Book required." }; break;
    case 84: result.notices[0] = { -1, "More bullets required." }; break;
    case 90: result.notices[0] = { -1, "Bullets required." }; break;
    case 91: result.notices[0] = { -1, "Arrows required." }; break;
    case 95: result.notices[0] = { -1, "A weapon must be equipped to use this skill." }; break;
    case 99: result.notices[0] = { -1, "Magic Spell Book required." }; break;
    case 104: result.notices[0] = { -1, "Amulet required." }; break;
    case 105: result.notices[0] = { -1, "A Gatling Gun or Shotgun must be equipped to use this skill." }; break;
    case 106: result.notices[0] = { -1, "A Rifle or Revolver must be equipped to use this skill." }; break;
    case 107: result.notices[0] = { -1, "A Grenade Launcher or Rifle must be equipped to use this skill." }; break;
    case 108: result.notices[0] = { -1, "A Gatling Gun or Revolver must be equipped to use this skill." }; break;
    case 109: result.notices[0] = { -1, "A Shotgun or Grenade Launcher must be equipped to use this skill." }; break;
    case 110: result.notices[0] = { -1, "A shield must be equipped to use this skill." }; break;
    case 71: // rAthena USESKILL_FAIL_NEED_ITEM supplies a quantity and item ID.
        if (itemId == 0 || reason <= 0) return result;
        result.notices[0] = { -1, g_ttemmgr.GetDisplayName(itemId, true, false)
            + (reason == 1 ? std::string{} : " x" + std::to_string(reason)) + " required." };
        break;
    case 72: // rAthena USESKILL_FAIL_NEED_EQUIPMENT supplies the equipment ID.
        if (itemId == 0) return result;
        result.notices[0] = { -1, g_ttemmgr.GetDisplayName(itemId, true, false)
            + " must be equipped to use this skill." };
        break;
    default:
        return result;
    }
    result.count = 1;
    return result;
}

void HandleSkillFailAck(CGameMode& mode, const PacketView& packet)
{
    if (!packet.data || packet.packetLength != 10) {
        return;
    }

    ro::commerce::Receive(mode, packet);
    const u16 skillId = ReadLE16(packet.data + 2);
    const s16 reason = static_cast<s16>(ReadLE16(packet.data + 4));
    const u16 itemId = ReadLE16(packet.data + 6);
    const u8 result = packet.data[8];
    const u8 cause = packet.data[9];
    // Ref Zc_Ack_Touseskill releases the local motion freeze for every result.
    if (mode.m_world != nullptr && mode.m_world->m_player != nullptr) {
        mode.m_world->m_player->m_isMotionFreezed = 0;
        mode.m_world->m_player->ClearCastMotionFreeze();
    }
    if (result != 0) {
        return;
    }

    if (mode.m_world != nullptr && mode.m_world->m_player != nullptr) {
        CPlayer* player = mode.m_world->m_player;
        if (modern_skill::playerSkill(skillId)) modern_skill::cancel(*player);
        // A rejected skill must not leave the swing or cast pose running.
        // The server did not spend SP and will not send a hit.
        const int state = player->m_stateId;
        if (state == 2 || state == 5 || state == 7 || state == 8 || state == 9 || state == 12) {
            player->SetState(0);
        }
    }
    if (cause == 0 && skillId == 1 && reason == 1) {
        mode.m_isReqEmotion = 0;
    }
    const SkillFailNoticeSet notices = ResolveSkillFailNotices(skillId, reason, itemId, cause, g_session.m_isSkillFail == 1);

    DbgLog("[GameMode] skill fail ack opcode=0x%04X skill=%u reason=%d item=%u result=%u cause=%u noticeCount=%u\n",
        packet.packetId,
        static_cast<unsigned int>(skillId),
        static_cast<int>(reason),
        static_cast<unsigned int>(itemId),
        static_cast<unsigned int>(result),
        static_cast<unsigned int>(cause),
        static_cast<unsigned int>(notices.count));
    for (std::size_t index = 0; index < notices.count; ++index) {
        const SkillFailNotice& notice = notices.notices[index];
        DbgLog("[GameMode] skill fail notice msgId=%d msg='%s'\n", notice.messageId, notice.message.c_str());
        g_windowMgr.PushSourceChatEvent(notice.message.c_str(), notice.color, 6,
            ro::chat::NoticeRoute::Normal, ro::chat::NoticeType::FailedSkill);
    }
}

void HandleSkillMessage(CGameMode&, const PacketView& packet)
{
    if (!packet.data || packet.packetLength != 6) {
        return;
    }

    const char* message = nullptr;
    unsigned messageId = 0;
    switch (static_cast<s32>(ReadLE32(packet.data + 2))) {
    case 0x15:
        messageId = 889;
        message = "All abnormal status effects have been removed.";
        break;
    case 0x16:
        messageId = 890;
        message = "You will be immune to abnormal status effects for the next minute.";
        break;
    case 0x17:
        messageId = 891;
        message = "Your Max HP will stay increased for the next minute.";
        break;
    case 0x18:
        messageId = 892;
        message = "Your Max SP will stay increased for the next minute.";
        break;
    case 0x19:
        messageId = 893;
        message = "All of your Stats will stay increased for the next minute.";
        break;
    case 0x1C:
        messageId = 894;
        message = "Your weapon will remain blessed with Holy power for the next minute.";
        break;
    case 0x1D:
        messageId = 895;
        message = "Your armor will remain blessed with Holy power for the next minute.";
        break;
    case 0x1E:
        messageId = 896;
        message = "Your Defense will stay increased for the next 10 seconds.";
        break;
    case 0x1F:
        messageId = 897;
        message = "Your Attack strength will be increased for the next minute.";
        break;
    case 0x20:
        messageId = 898;
        message = "Your Accuracy and Flee Rate will be increased for the next minute.";
        break;
    case 0x28:
        // Decoded from the canonical executable's CP949 MSI_FULLSTRIP resource:
        // "완벽하게 코팅되어있어서 풀스트립이 통하지 않습니다."
        message = "This target is fully coated, so Full Strip will not work.";
        break;
    default:
        return;
    }

    ro::UiMessageStrings strings;
    if (messageId) strings.Load();
    const std::string text = messageId ? strings.Get(messageId, message) : message;
    constexpr u32 statusColorRef = 0x009b9bffu;
    g_windowMgr.PushSourceChatEvent(text.c_str(), ro::chat::ColorRefToUiRgb(statusColorRef), 7,
        ro::chat::NoticeRoute::Normal, ro::chat::NoticeType::Status);
}

bool SessionIsAttack(int action)
{
    return action == 0 || action == 4;
}

CGameActor* FindActorByPacketGid(CWorld& world, u32 gid)
{
    for (CGameActor* actor : world.m_actorList) {
        if (actor != nullptr && actor->m_gid == gid) {
            return actor;
        }
    }
    return nullptr;
}

void TryPetAttackReaction(CGameMode& mode, const CGameActor& player, u32 targetGid, int action);

void TryMonsterAttackSpeech(CGameMode& mode, CGameActor& actor, u32 targetGid, int action);

void ApplyLocalDisguiseActionPose(CGameMode& mode, const CGameActor& player, int action, u32 targetGid, int attackMotion);

void HandleActorActionNotify(CGameMode& mode, const PacketView& packet)
{
    if (!packet.data || mode.m_world == nullptr) {
        return;
    }

    const bool isNotifyAct2 = ro::net::IsActiveActorActionNotifyExtendedPacket(packet.packetId);
    const size_t minLength = isNotifyAct2 ? 33u : 29u;
    if (packet.packetLength < minLength) {
        return;
    }
    const auto expectedDisguiseCopy = mode.m_expectedDisguiseActionCopy;
    mode.m_expectedDisguiseActionCopy.reset();

    const u32 srcGid = ReadLE32(packet.data + 2);
    u32 targetGid = ReadLE32(packet.data + 6);
    const u32 startTime = ReadLE32(packet.data + 10);
    int attackMT = static_cast<int>(ReadLE32(packet.data + 14));
    int attackedMT = static_cast<int>(ReadLE32(packet.data + 18));
    const int damage = isNotifyAct2
        ? static_cast<int>(ReadLE32(packet.data + 22))
        : static_cast<int>(static_cast<int16_t>(ReadLE16(packet.data + 22)));
    const u16 count = ReadLE16(packet.data + (isNotifyAct2 ? 26 : 24));
    const int action = packet.data[isNotifyAct2 ? 28 : 26];
    const int leftDamage = isNotifyAct2
        ? static_cast<int>(ReadLE32(packet.data + 29))
        : static_cast<int>(static_cast<int16_t>(ReadLE16(packet.data + 27)));

    if (srcGid == 0 || damage == -30000) {
        return;
    }
    if (attackMT == 0) {
        attackMT = 1440;
    }
    if (attackedMT == 0 && !SessionIsAttack(action)) {
        attackedMT = 1440;
    }
    CGameActor* const player = mode.m_world->m_player;
    const u32 disguiseId = player && g_session.m_aid != 0 ? u32{0} - g_session.m_aid : 0;
    const bool disguiseCopy = isNotifyAct2 && srcGid == disguiseId;
    if (action != 1 && disguiseId != 0 && targetGid == disguiseId) {
        // The target's SELF copy uses its disguise ID. Damage belongs to the player actor.
        targetGid = g_session.m_aid;
    } else if (action != 1 && disguiseCopy && (targetGid & 0x80000000u)) {
        // The server keeps the target's negated ID when it reuses the packet for a disguised attacker.
        targetGid = u32{0} - targetGid;
    }

    std::array<int, 10> actionBlock{};
    actionBlock[0] = damage;
    actionBlock[1] = leftDamage;
    actionBlock[2] = action;
    actionBlock[3] = static_cast<int>(targetGid);
    actionBlock[4] = static_cast<int>(startTime);
    actionBlock[5] = count;
    actionBlock[6] = -1;
    actionBlock[7] = -1;
    actionBlock[8] = attackMT;
    actionBlock[9] = attackedMT;

    CGameActor* actor = srcGid == g_session.m_aid || disguiseCopy
        ? player
        : FindActorByPacketGid(*mode.m_world, srcGid);
    if (action == 1) { // DMG_PICKUP_ITEM carries the floor object's GID.
        if (actor && actor == mode.m_world->m_player) {
            mode.m_pickupReqItemNaidList.remove(targetGid);
            if (mode.m_pickupReqItemNaidList.empty()) mode.m_lastPickupRequestTick = 0;
        }
        StartPickupAnimation(mode, actor, targetGid);
        if (actor && actor == player) {
            ApplyLocalDisguiseActionPose(mode, *player, action, targetGid, attackMT);
        }
        return;
    }
    if (actor != nullptr) {
        if (actor == player && !mode.m_isCtrlLock && SessionIsAttack(action)
            && targetGid && targetGid == mode.m_lastLockOnMonGid) {
            mode.m_lastMonGid = mode.m_lastLockOnMonGid = 0;
            mode.m_hasAttackChaseHint = 0;
            mode.m_lastAttackRequestTick = 0;
        }
        if (disguiseCopy && expectedDisguiseCopy == actionBlock) {
            return;
        }
        if (isNotifyAct2 && !disguiseCopy && actor == player) {
            // The ordered SELF copy hides positive damage and uses canonical IDs above.
            auto expected = actionBlock;
            if (expected[0] > 0) expected[0] = -1;
            if (expected[1] > 0) expected[1] = -1;
            mode.m_expectedDisguiseActionCopy = expected;
        }
        if (actor == player && !disguiseCopy) {
            TryPetAttackReaction(mode, *player, targetGid, action);
        } else if (actor != player) {
            TryMonsterAttackSpeech(mode, *actor, targetGid, action);
        }
        actor->SendMsg(actor, 11, reinterpret_cast<msgparam_t>(actionBlock.data()), 0, 0);
        if (actor == player) {
            ApplyLocalDisguiseActionPose(mode, *player, action, targetGid, attackMT);
        }
    }
}

void ApplyMapChangeSessionState(const MapChangeInfo& info)
{
    g_session.InvalidatePartyPositions();
    constexpr size_t kMaxMapName = sizeof(g_session.m_curMap) - 1;
    const size_t copyLen = (std::min)(kMaxMapName, info.mapName.size());
    std::memset(g_session.m_curMap, 0, sizeof(g_session.m_curMap));
    if (copyLen > 0) {
        std::memcpy(g_session.m_curMap, info.mapName.data(), copyLen);
        g_session.m_curMap[copyLen] = '\0';
    }

    if (info.hasPosition) {
        g_session.SetPlayerPosDir(info.x, info.y, g_session.m_playerDir);
    }
}

bool ReconnectForServerMove(const MapChangeInfo& info)
{
    if (!info.hasServerMove) {
        return true;
    }

    char serverHost[64] = {};
    std::snprintf(serverHost,
        sizeof(serverHost),
        "%u.%u.%u.%u",
        static_cast<unsigned int>(info.ip & 0xFFu),
        static_cast<unsigned int>((info.ip >> 8) & 0xFFu),
        static_cast<unsigned int>((info.ip >> 16) & 0xFFu),
        static_cast<unsigned int>((info.ip >> 24) & 0xFFu));

    CRagConnection::instance()->Disconnect();
    if (!CRagConnection::instance()->Connect(serverHost, static_cast<int>(info.port))) {
        DbgError("[GameMode] map change reconnect failed zone=%s:%u map='%s'\n",
            serverHost,
            static_cast<unsigned int>(info.port),
            info.mapName.c_str());
        return false;
    }

    std::array<u8, sizeof(PACKET_CZ_ENTER_PACKETVER22)> enterPacket{};
    int enterPacketLength = 0;
    if (!ro::net::BuildActiveWantToConnectionPacket(
            g_session.m_aid,
            g_session.m_gid,
            g_session.m_authCode,
            timeGetTime(),
            g_session.m_sex,
            enterPacket.data(),
            static_cast<int>(enterPacket.size()),
            &enterPacketLength)) {
        DbgError("[GameMode] map change reconnect failed to build wanttoconnection packet map='%s'\n",
            info.mapName.c_str());
        return false;
    }

    const u16 enterOpcode = static_cast<u16>(enterPacket[0]) | (static_cast<u16>(enterPacket[1]) << 8);
    if (enterOpcode == PacketProfile::LegacyMapServerSend::kWantToConnection
        && !CRagConnection::instance()->ExpectRawAccountIdEcho(g_session.m_aid, true)) {
        return false;
    }
    const bool sent = CRagConnection::instance()->SendPacket(
        reinterpret_cast<const char*>(enterPacket.data()),
        enterPacketLength);
    DbgLog("[GameMode] map change reconnect zone=%s:%u map='%s' opcode=0x%04X sentEnter=%d\n",
        serverHost,
        static_cast<unsigned int>(info.port),
        info.mapName.c_str(),
        enterOpcode,
        sent ? 1 : 0);
    return sent;
}

BroadcastPayload ParseBroadcastPayload(const PacketView& packet)
{
    BroadcastPayload payload{};

    if (!packet.data || packet.packetLength < 5 || ReadLE16(packet.data + 2) != packet.packetLength) {
        return payload;
    }

    if (!ro::net::IsActiveBroadcastPacket(packet.packetId)) {
        return payload;
    }

    if (ro::net::IsActiveColoredBroadcastPacket(packet.packetId)) {
        if (packet.packetLength >= 18) {
            payload.color = static_cast<u32>(packet.data[4]) |
                            (static_cast<u32>(packet.data[5]) << 8) |
                            (static_cast<u32>(packet.data[6]) << 16);
            payload.text = ExtractPacketString(packet, 16);
            payload.fontPixels = static_cast<s16>(ReadLE16(packet.data + 10));
            const auto hash = payload.text.find('#');
            if (hash != std::string::npos && hash > 0) {
                const auto colon = payload.text.find(':');
                payload.text = payload.text.substr(0, hash)
                    + (colon != std::string::npos && colon > 0 ? payload.text.substr(colon) : std::string{});
            }
        }
        return payload;
    }

    const std::string raw = ExtractPacketString(packet, 4);
    if (raw.empty()) {
        return payload;
    }

    if (raw.size() >= 34 && raw.compare(0, 4, "micc") == 0) {
        std::string talker = raw.substr(4, 24);
        const size_t talkerNul = talker.find('\0');
        if (talkerNul != std::string::npos) {
            talker.resize(talkerNul);
        }
        ParseHexColor(raw, 28, payload.color);

        if (raw.size() > 34) {
            const std::string body = raw.substr(34);
            if (!talker.empty()) {
                payload.text = talker + " : " + body;
            } else {
                payload.text = body;
            }
        } else {
            payload.text = talker;
        }
        return payload;
    }

    if (raw.size() > 10 && raw.compare(0, 4, "tool") == 0) {
        ParseHexColor(raw, 4, payload.color);
        payload.text = raw.substr(10);
        return payload;
    }
    if (raw.size() > 4 && raw.compare(0, 4, "blue") == 0) {
        payload.color = ro::chat::ColorRefToUiRgb(0x00FFFF00u);
        payload.text = raw.substr(4);
        return payload;
    }

    if (raw.size() > 4 && raw.compare(0, 4, "ssss") == 0) {
        payload.siege = true;
        payload.text = raw.substr(4);
        return payload;
    }

    const size_t hashPos = raw.find('#');
    if (hashPos != std::string::npos && hashPos > 0) {
        payload.text = raw.substr(0, hashPos);
        const size_t colonPos = raw.find(':', hashPos);
        if (colonPos != std::string::npos && colonPos < raw.size()) {
            payload.text += raw.substr(colonPos);
        }
        return payload;
    }

    payload.text = raw;
    return payload;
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


static bool TryPlayEffectWaveAtPosition(const vector3d& soundPos, const std::string& relativePath)
{
    CGameMode* mode = g_modeMgr.GetCurrentGameMode();
    if (!mode || !mode->m_world || !mode->m_world->m_player) {
        return false;
    }
    const vector3d& listener = mode->m_world->m_player->m_pos;
    return PlayWave(relativePath.c_str(), soundPos.x - listener.x, soundPos.y - listener.y,
        soundPos.z - listener.z);
}


float ResolveActorHeight(const CWorld* world, float worldX, float worldZ)
{
    if (world && world->m_attr) {
        return world->m_attr->GetHeight(worldX, worldZ);
    }
    return 0.0f;
}

bool IsMonsterSkillActor(const CGameActor* actor);

void HandleSkillCastAck(CGameMode& mode, const PacketView& packet)
{
    if (!packet.data || packet.packetLength != 24) {
        return;
    }

    const u32 srcGid = ReadLE32(packet.data + 2);
    const u32 dstGid = ReadLE32(packet.data + 6);
    const int cellX = static_cast<int>(static_cast<int16_t>(ReadLE16(packet.data + 10)));
    const int cellY = static_cast<int>(static_cast<int16_t>(ReadLE16(packet.data + 12)));
    const u16 skillId = ReadLE16(packet.data + 14);
    const u32 property = ReadLE32(packet.data + 16);
    const int castTimeMs = static_cast<int>(ReadLE32(packet.data + 20));

    CGameActor* sourceActor = ResolveSkillAnnouncementSource(mode, srcGid);
    if (sourceActor == nullptr) {
        DbgLog("[GameMode] skill cast ack unresolved src=%u dst=%u skill=%u\n",
            srcGid,
            dstGid,
            static_cast<unsigned int>(skillId));
        return;
    }

    // The server can announce an instant cast before rejecting ammunition or
    // target eligibility. Wait for its result before animating an owned actor.
    const bool ownedCaster = (mode.m_world && sourceActor == mode.m_world->m_player)
        || srcGid == g_session.m_homunGID || srcGid == g_session.m_merGID;
    if (castTimeMs <= 0 && ownedCaster) {
        DbgLog("[GameMode] instant cast announcement deferred src=%u skill=%u\n", srcGid, skillId);
        return;
    }

    // rAthena broadcasts MC_VENDING before opening the seller's setup UI.
    // Observers get no skill result to release Ref's held state 8, even if
    // the seller cancels. Keep the announcement and leave the pose alone.
    constexpr u16 vendingSkillId = 41;
    if (skillId == vendingSkillId && castTimeMs <= 0) {
        mode.SendMsg(99, skillId, reinterpret_cast<msgparam_t>(sourceActor), 0);
        return;
    }

    int beginEffectId = 16;
    int motionType = 8;
    GetSkillActionInfo2(static_cast<int>(skillId), beginEffectId, motionType, static_cast<int>(property), sourceActor->m_job);

    if (skillId == 62 || skillId == 57) {
        sourceActor->SetState(motionType);
        sourceActor->ArmCastMotionFreeze(static_cast<u32>((std::max)(castTimeMs, 0)), timeGetTime());
    } else {
        sourceActor->ClearCastMotionFreeze();
        sourceActor->SetState(motionType);
        beginEffectId = modern_skill::begin(*sourceActor,skillId,castTimeMs,beginEffectId);
        if (beginEffectId >= 0 || !modern_skill::playerSkill(skillId))
            sourceActor->SendMsg(sourceActor, 85, beginEffectId, castTimeMs >> 4, 0);
        sourceActor->SendMsg(sourceActor, 82, castTimeMs, 0, 0);
        if (IsMonsterSkillActor(sourceActor)) {
            int act = -1;
            int loopType = 0;
            const char* jobName = g_session.GetJobName(sourceActor->m_job);
            g_session.GetMonsterSkillInfo(jobName != nullptr ? jobName : "", skillId, act, loopType);
            if (act != -1) {
                sourceActor->SetAction(8 * act - 8, 1, loopType == 0 ? 1 : 0);
                if (skillId == 193) {
                    sourceActor->m_motionSpeed = static_cast<float>(castTimeMs / 300);
                }
            }
        } else {
            // Ref Zc_useskill_ack: only wedding announcements use the target AID.
            mode.SendMsg(99,
                static_cast<msgparam_t>(skillId),
                reinterpret_cast<msgparam_t>(sourceActor),
                static_cast<msgparam_t>((skillId == 334 || skillId == 335) ? dstGid : 0));
        }
    }

    if (dstGid != 0) {
        CGameActor* targetActor = ResolveSkillPacketActor(mode, dstGid);
        if (targetActor != nullptr && targetActor != sourceActor) {
            const bool mercenaryOrHomun = targetActor->m_job > 6000 && targetActor->m_job < 6048;
            const bool pkOrSiege = mode.m_world != nullptr
                && (mode.m_world->m_isPKZone != 0 || mode.m_world->m_isSiegeMode != 0);
            if ((!mercenaryOrHomun && targetActor->m_objectType != 9)
                || !SKILL_INFO::IsGoodSkillForActor(skillId)
                || pkOrSiege) {
                sourceActor->SendMsg(sourceActor, 81, dstGid, 0, 0);
            }
            FaceActorTowardPosition(sourceActor, targetActor->m_pos);
            targetActor->SendMsg(targetActor, 86, 60, castTimeMs >> 4, 0);
            if (skillId == 490) {
                if (CRagEffect* effect = sourceActor->LaunchEffect(539, vector3d{}, 0.0f)) {
                    effect->SendMsg(effect, 14, reinterpret_cast<msgparam_t>(&targetActor->m_pos), 0, 0);
                }
            }
        }
    } else if (mode.m_world != nullptr) {
        float destX = 0.0f;
        float destZ = 0.0f;
        mode.GetClientCoor(cellX, cellY, destX, destZ);
        FaceActorTowardPosition(sourceActor, vector3d{ destX, sourceActor->m_pos.y, destZ });
        CGroundScope* scope = new CGroundScope();
        scope->SendMsg(nullptr, 22, static_cast<msgparam_t>(srcGid), 0, 0);
        scope->SendMsg(nullptr, 14, cellX, cellY, 0);
        scope->SendMsg(nullptr, 115, static_cast<msgparam_t>(static_cast<u32>(castTimeMs) + timeGetTime()), 0, 0);
        scope->SendMsg(nullptr, 117, skillId, 0, 0);
        mode.m_world->m_gameObjectList.push_back(scope);
    }

    CGameActor* const disguise = MirrorLocalDisguiseSkillPose(mode, sourceActor,
        (skillId == 62 || skillId == 57) ? static_cast<u32>((std::max)(castTimeMs, 0)) : 0u);
    if (skillId == 401) {
        sourceActor->SetForceAnimation(96, 0, 0, 96, 0, 0, 0, 0);
        if (disguise) disguise->SetForceAnimation(96, 0, 0, 96, 0, 0, 0, 0);
        sourceActor->LaunchEffect(402, vector3d{}, 0.0f);
    } else if (skillId == 268) {
        sourceActor->SetForceAnimation(96, 0, 0, 96, 0, 1, static_cast<u32>(castTimeMs) + 1000u, 0);
        if (disguise) disguise->SetForceAnimation(96, 0, 0, 96, 0, 1, static_cast<u32>(castTimeMs) + 1000u, 0);
    } else if (skillId == 261 || skillId == 1015) {
        sourceActor->SetForceAnimation(96, 0, 0, 96, 0, 0, 0, 0);
        if (disguise) disguise->SetForceAnimation(96, 0, 0, 96, 0, 0, 0, 0);
    }

    DbgLog("[GameMode] skill cast ack src=%u dst=%u skill=%u property=%u castMs=%d cell=(%d,%d)\n",
        srcGid,
        dstGid,
        static_cast<unsigned int>(skillId),
        static_cast<unsigned int>(property),
        castTimeMs,
        cellX,
        cellY);
}

struct SkillUseArgs {
    int skillId = 0;
    int damage = 0;
    int action = 0;
    u32 targetGid = 0;
    u32 startTime = 0;
    int level = 0;
    int count = 0;
    int cellX = -1;
    int cellY = -1;
    int attackMT = 0;
    int attackedMT = 0;
};

struct GroundSkillArgs {
    int skillId = 0;
    int startTime = 0;
    int cellX = 0;
    int cellY = 0;
    int level = 0;
};

struct AttrStateArgs {
    int bodyState = 0;
    int effectState = 0;
    int healthState = 0;
    int pkState = 0;
};

bool IsMonsterSkillActor(const CGameActor* actor)
{
    return actor != nullptr
        && actor->m_objectType != 9
        && actor->m_job > 1000
        && actor->m_job < 4000;
}

void ApplyMonsterSkillMotion(CGameActor* source, int skillId)
{
    if (!IsMonsterSkillActor(source)) {
        return;
    }

    int act = -1;
    int loopType = 0;
    const char* jobName = g_session.GetJobName(source->m_job);
    g_session.GetMonsterSkillInfo(jobName != nullptr ? jobName : "", skillId, act, loopType);
    if (act == -1 || source->m_gid == g_session.m_aid) {
        return;
    }
    source->SetAction(8 * act - 8, 1, loopType == 0 ? 1 : 0);
}

void DeliverSkillUse(CGameMode& mode, const SkillUseArgs& args, u32 sourceGid, bool skill2Extras)
{
    CGameActor* source = ResolveSkillPacketActor(mode, sourceGid);
    CGameActor* target = args.targetGid != 0 ? ResolveSkillPacketActor(mode, args.targetGid) : nullptr;
    if (source != nullptr) {
        source->SendMsg(source, 37, reinterpret_cast<msgparam_t>(&args), 0, 0);
        MirrorLocalDisguiseSkillPose(mode, source);
    } else if (mode.m_world != nullptr) {
        if (CSkill* skill = ResolveSkillPacketUnit(mode, sourceGid)) {
            skill->SendMsg(skill, 37, reinterpret_cast<msgparam_t>(&args), 0, 0);
        }
    }
    if (skill2Extras && source != nullptr && target != nullptr) {
        if (args.skillId == 141 && static_cast<u16>(args.level) == 0xFFFFu) {
            target->LaunchEffect(129, vector3d{}, 0.0f);
        } else if (args.skillId == 662 && source != target) {
            target->LaunchEffect(372, vector3d{}, 0.0f);
        }
    }
    if (IsMonsterSkillActor(source)) {
        ApplyMonsterSkillMotion(source, args.skillId);
    } else {
        mode.SendMsg(99,
            static_cast<msgparam_t>(args.skillId),
            reinterpret_cast<msgparam_t>(source),
            static_cast<msgparam_t>(args.level));
    }
}

void LaunchGroundArrowShower(CGameMode& mode, CGameActor* source, int cellX, int cellY)
{
    if (source == nullptr || mode.m_world == nullptr || mode.m_world->m_attr == nullptr) {
        return;
    }

    mode.MakeArrowEffectPos(source->m_pos, source->m_pos, 18.0f);
    static const int kNeighborCells[8][2] = {
        { 1, 0 }, { 1, 1 }, { 1, -1 }, { -1, 0 },
        { -1, 1 }, { -1, -1 }, { 0, 1 }, { 0, -1 },
    };
    for (int index = 0; index < 8; ++index) {
        float clientX = 0.0f;
        float clientZ = 0.0f;
        mode.GetClientCoor(cellX + kNeighborCells[index][0], cellY + kNeighborCells[index][1], clientX, clientZ);
        const vector3d cellPos{
            clientX,
            mode.m_world->m_attr->GetHeight(clientX, clientZ),
            clientZ,
        };
        mode.MakeArrowEffectPos(source->m_pos, cellPos, 18.0f);
    }
}

// The server has confirmed the skill. Stage bytes in this frame only;
// normal effect dispatch still chooses the animation and loads resources.
static void StageSkillVisuals(u16 skillId)
{
    if (!AssetReadAhead::hasPairCapacity()) return;
    const char* stem = nullptr;
    switch (skillId) {
    case 51: stem = "smoke"; break;
    case 138: stem = "particle3"; break;
    default: return;
    }
    const std::string base = std::string("data\\sprite\\\xC0\xCC\xC6\xD1\xC6\xAE\\") + stem;
    for (const char* extension : {".spr", ".act"}) {
        const auto path = base + extension;
        if (!g_resMgr.IsLoaded(path.c_str())) AssetReadAhead::requestLooseFile(path.c_str(), true);
    }
}

static void StageSkillHitFiles(u16 skillId)
{
    const auto stage = [](const char* path) {
        if (!g_resMgr.IsLoaded(path)) AssetReadAhead::requestLooseFile(path);
    };
    switch (skillId) {
    case 56: // KN_PIERCE
        stage("data\\texture\\effect\\Pierce.str");
        break;
    case 86: // WZ_WATERBALL
        stage("data\\sprite\\\xC0\xCC\xC6\xD1\xC6\xAE\\Waterball.spr");
        stage("data\\sprite\\\xC0\xCC\xC6\xD1\xC6\xAE\\Waterball.act");
        break;
    }
}

void HandleSkillDamageNotify(CGameMode& mode, const PacketView& packet)
{
    const auto expectedCopy = std::exchange(mode.m_expectedDisguiseSkillDamageCopy, std::nullopt);
    const bool isLongDamage = ro::net::IsActiveSkillDamageNotifyExtendedPacket(packet.packetId);
    if (!packet.data || packet.packetLength < (isLongDamage ? 33u : 31u)) {
        return;
    }

    const u16 skillId = ReadLE16(packet.data + 2);
    u32 srcGid = ReadLE32(packet.data + 4);
    u32 dstGid = ReadLE32(packet.data + 8);
    const u32 startTime = ReadLE32(packet.data + 12);
    const int attackMT = static_cast<int>(ReadLE32(packet.data + 16));
    const int attackedMT = static_cast<int>(ReadLE32(packet.data + 20));
    const int damage = isLongDamage
        ? static_cast<int>(ReadLE32(packet.data + 24))
        : static_cast<int>(static_cast<int16_t>(ReadLE16(packet.data + 24)));
    const int level = static_cast<int>(static_cast<int16_t>(ReadLE16(packet.data + (isLongDamage ? 28 : 26))));
    const int div = static_cast<int>(static_cast<int16_t>(ReadLE16(packet.data + (isLongDamage ? 30 : 28))));
    const u8 actionType = packet.data[isLongDamage ? 32 : 30];

    const u32 localAid = g_session.m_aid;
    if (isLongDamage && localAid != 0 && mode.m_world != nullptr && mode.m_world->m_player != nullptr) {
        const u32 disguiseId = u32{0} - localAid;
        if (dstGid == disguiseId) {
            dstGid = localAid;
        }
        const std::array<u32, 8> fields{dstGid, startTime, skillId, static_cast<u32>(attackMT),
            static_cast<u32>(attackedMT), static_cast<u16>(level), static_cast<u16>(div), actionType};
        if (srcGid == disguiseId) {
            // The adjacent source SELF copy may hide positive damage from the original frame.
            if (expectedCopy && expectedCopy->fields == fields
                && (damage == expectedCopy->damage || (damage == -1 && expectedCopy->damage > 0))) {
                return;
            }
            srcGid = localAid;
        } else if (srcGid == localAid) {
            mode.m_expectedDisguiseSkillDamageCopy = CGameMode::DisguiseSkillDamageCopy{fields, damage};
        }
    }

    StageSkillHitFiles(skillId);
    SkillUseArgs args{};
    args.skillId = skillId;
    args.damage = damage;
    args.action = actionType;
    args.targetGid = dstGid;
    args.startTime = startTime;
    args.level = level;
    args.count = div;
    args.cellX = -1;
    args.cellY = -1;
    args.attackMT = attackMT;
    args.attackedMT = attackedMT;
    DeliverSkillUse(mode, args, srcGid, isLongDamage);

    DbgLog("[GameMode] skill damage opcode=0x%04X src=%u dst=%u skill=%u level=%d damage=%d div=%u type=%u\n",
        packet.packetId,
        srcGid,
        dstGid,
        static_cast<unsigned int>(skillId),
        level,
        damage,
        static_cast<unsigned int>(div),
        static_cast<unsigned int>(actionType));
}

void HandleSkillDamagePositionNotify(CGameMode& mode, const PacketView& packet)
{
    if (!packet.data || packet.packetLength < 35) {
        return;
    }

    if (packet.packetId != ro::net::GetActiveMapReceiveProfile().skillDamagePositionNotify) {
        return;
    }

    const u16 skillId = ReadLE16(packet.data + 2);
    const u32 srcGid = ReadLE32(packet.data + 4);
    const u32 dstGid = ReadLE32(packet.data + 8);
    const int attackMT = static_cast<int>(ReadLE32(packet.data + 16));
    const int attackedMT = static_cast<int>(ReadLE32(packet.data + 20));
    const int cellX = static_cast<int>(static_cast<int16_t>(ReadLE16(packet.data + 24)));
    const int cellY = static_cast<int>(static_cast<int16_t>(ReadLE16(packet.data + 26)));
    const int damage = static_cast<int>(static_cast<int16_t>(ReadLE16(packet.data + 28)));
    const u16 level = ReadLE16(packet.data + 30);
    const u16 div = ReadLE16(packet.data + 32);
    const u8 actionType = packet.data[34];

    SkillUseArgs args{};
    args.skillId = skillId;
    args.damage = damage;
    args.action = actionType;
    args.targetGid = dstGid;
    args.startTime = ReadLE32(packet.data + 12);
    args.level = static_cast<int>(static_cast<int16_t>(level));
    args.count = static_cast<int>(static_cast<int16_t>(div));
    args.cellX = cellX;
    args.cellY = cellY;
    args.attackMT = attackMT;
    args.attackedMT = attackedMT;
    DeliverSkillUse(mode, args, srcGid, false);

    DbgLog("[GameMode] skill damage pos src=%u dst=%u skill=%u level=%u damage=%d div=%u cell=(%d,%d)\n",
        srcGid,
        dstGid,
        static_cast<unsigned int>(skillId),
        static_cast<unsigned int>(level),
        damage,
        static_cast<unsigned int>(div),
        cellX,
        cellY);
}

void HandleGroundSkillNotify(CGameMode& mode, const PacketView& packet)
{
    if (!packet.data || packet.packetLength != 18 || !mode.m_world) {
        return;
    }

    if (packet.packetId != ro::net::GetActiveMapReceiveProfile().groundSkillNotify) {
        return;
    }

    const u16 skillId = ReadLE16(packet.data + 2);
    const u32 srcGid = ReadLE32(packet.data + 4);
    const int level = static_cast<int>(static_cast<int16_t>(ReadLE16(packet.data + 8)));
    const int cellX = static_cast<int>(static_cast<int16_t>(ReadLE16(packet.data + 10)));
    const int cellY = static_cast<int>(static_cast<int16_t>(ReadLE16(packet.data + 12)));

    GroundSkillArgs args{};
    args.skillId = skillId;
    args.startTime = static_cast<int>(ReadLE32(packet.data + 14));
    args.level = level;
    args.cellX = cellX;
    args.cellY = cellY;

    CGameActor* sourceActor = ResolveSkillAnnouncementSource(mode, srcGid);
    if (sourceActor != nullptr) {
        sourceActor->SendMsg(sourceActor, 38, reinterpret_cast<msgparam_t>(&args), 0, 0);
        MirrorLocalDisguiseSkillPose(mode, sourceActor);
    }
    if (!IsMonsterSkillActor(sourceActor)) {
        mode.SendMsg(99,
            static_cast<msgparam_t>(skillId),
            reinterpret_cast<msgparam_t>(sourceActor),
            static_cast<msgparam_t>(level));
        if (skillId == 47) {
            LaunchGroundArrowShower(mode, sourceActor, cellX, cellY);
        } else if (skillId == 362 || skillId == 369) {
            const vector3d origin = mode.m_world->m_player != nullptr ? mode.m_world->m_player->m_pos : vector3d{};
            TryPlayEffectWaveAtPosition(origin,
                skillId == 362 ? "effect\\\xB0\xA1\xBD\xBA\xC6\xE7.wav" : "effect\\\xB9\xD9\xBD\xC7\xB8\xAE\xC4\xAB.wav");
        }
    } else {
        int act = -1;
        int loopType = 0;
        const char* jobName = g_session.GetJobName(sourceActor->m_job);
        g_session.GetMonsterSkillInfo(jobName != nullptr ? jobName : "", skillId, act, loopType);
    }

    DbgLog("[GameMode] ground skill src=%u skill=%u level=%u cell=(%d,%d)\n",
        srcGid,
        static_cast<unsigned int>(skillId),
        static_cast<unsigned int>(level),
        cellX,
        cellY);
}

bool EffectExists(CAbleToMakeEffect* actor, int effectId)
{
    if (actor == nullptr) {
        return false;
    }
    for (const CRagEffect* effect : actor->m_effectList) {
        if (effect != nullptr && effect->GetEffectType() == effectId) {
            return true;
        }
    }
    return false;
}

CRagEffect* LaunchOn(CAbleToMakeEffect* actor, int effectId)
{
    if (actor == nullptr) {
        return nullptr;
    }
    return actor->LaunchEffect(effectId, vector3d{}, 0.0f);
}

void PlayUseSkillWave(const char* name, float offsetX, float offsetY, float offsetZ)
{
    vector3d origin{};
    if (g_modeMgr.GetCurrentGameMode() != nullptr
        && g_modeMgr.GetCurrentGameMode()->m_world != nullptr
        && g_modeMgr.GetCurrentGameMode()->m_world->m_player != nullptr) {
        origin = g_modeMgr.GetCurrentGameMode()->m_world->m_player->m_pos;
    }
    origin.x += offsetX;
    origin.y += offsetY;
    origin.z += offsetZ;
    TryPlayEffectWaveAtPosition(origin, name != nullptr ? name : "");
}

void PlayUseSkillWaveAt(const vector3d& position, const char* name)
{
    TryPlayEffectWaveAtPosition(position, name != nullptr ? name : "");
}

#include "UseSkillEffect.generated.inc"

bool UseSkillFacesCell(int skillId)
{
    switch (skillId) {
    case 12:
    case 18:
    case 21:
    case 70:
    case 79:
    case 83:
    case 85:
    case 89:
    case 110:
    case 478:
        return true;
    default:
        return false;
    }
}

void DeliverUseSkill(CGameMode& mode, u32 sourceGid, u32 targetGid, int skillId, int rawLevel, bool success)
{
    CGameActor* source = sourceGid != 0 ? ResolveSkillPacketActor(mode, sourceGid) : nullptr;
    bool monsterAction = false;
    if (source != nullptr) {
        if (skillId == 249 || skillId == 8220) {
            source->SetState(2);
        }
        if (!IsMonsterSkillActor(source) && skillId != 9) {
            const msgparam_t levelArg = (skillId == 334 || skillId == 335)
                ? static_cast<msgparam_t>(targetGid)
                : static_cast<msgparam_t>(rawLevel);
            mode.SendMsg(99,
                static_cast<msgparam_t>(skillId),
                reinterpret_cast<msgparam_t>(source),
                levelArg);
        } else {
            int act = -1;
            int loopType = 0;
            const char* jobName = g_session.GetJobName(source->m_job);
            g_session.GetMonsterSkillInfo(jobName != nullptr ? jobName : "", skillId, act, loopType);
            if (act != -1) {
                source->SetAction(8 * act - 8, 1, loopType == 0 ? 1 : 0);
                monsterAction = true;
            }
        }
    }
    // Skill 135 is Cloaking. Ref still returns motion 7, the same cast pose
    // Hide uses, and state 7 blocks walking until that pose finishes. Cloak
    // only changes the option bit; it does not play that pose or its wave.
    const bool playsSkillPose = source != nullptr && !monsterAction
        && skillId != 135 && skillId != 263 && skillId != 272 && skillId != 273 && skillId != 371;
    if (playsSkillPose) {
        int beginEffectId = 16;
        int motion = 7;
        GetSkillActionInfo(skillId, beginEffectId, motion);
        if (source->m_stateId == 1 || motion != 1) {
            source->SetState(motion);
        } else {
            source->SetState(7);
        }
    }

    CGameActor* target = nullptr;
    if (UseSkillFacesCell(skillId)) {
        if (source != nullptr) {
            float cellX = 0.0f;
            float cellZ = 0.0f;
            mode.GetClientCoor(static_cast<int>(static_cast<unsigned short>(targetGid >> 16)),
                static_cast<int>(static_cast<unsigned short>(targetGid)),
                cellX,
                cellZ);
            FaceActorTowardPosition(source, vector3d{ cellX, source->m_pos.y, cellZ });
        }
    } else if (skillId == 124 || skillId == 131) {
        if (source != nullptr && mode.m_world != nullptr) {
            if (CSkill* skill = ResolveSkillPacketUnit(mode, targetGid)) {
                FaceActorTowardPosition(source, skill->m_pos);
            }
        }
    } else {
        if (targetGid != 0) {
            target = ResolveSkillPacketActor(mode, targetGid);
        }
        if (source != nullptr && target != nullptr && source != target) {
            FaceActorTowardPosition(source, target->m_pos);
        }
    }

    if (playsSkillPose) {
        MirrorLocalDisguiseSkillPose(mode, source);
    }
    if (success && skillId == 361 && target != nullptr) {
        target->BeginLocalAssumptioAura(rawLevel);
    }
    if (success && !modern_skill::result(source,target,skillId,rawLevel)) {
        ApplyUseSkillEffects(mode, source, target, skillId, rawLevel, sourceGid, targetGid);
    }
}

void HandleSkillNoDamageNotify(CGameMode& mode, const PacketView& packet)
{
    const auto expectedCopy = std::exchange(mode.m_expectedDisguiseNoDamageCopy, std::nullopt);
    if (!packet.data || packet.packetLength != 15) {
        return;
    }

    if (packet.packetId != ro::net::GetActiveMapReceiveProfile().skillNoDamageNotify) {
        return;
    }

    const u16 skillId = ReadLE16(packet.data + 2);
    const int rawLevel = static_cast<int>(static_cast<int16_t>(ReadLE16(packet.data + 4)));
    u32 dstGid = ReadLE32(packet.data + 6);
    u32 srcGid = ReadLE32(packet.data + 10);
    const u8 result = packet.data[14];
    if (result > 1) {
        return;
    }

    const u32 localAid = g_session.m_aid;
    if (localAid != 0 && mode.m_world != nullptr && mode.m_world->m_player != nullptr) {
        const u32 disguiseId = u32{0} - localAid;
        const bool actorTarget = !UseSkillFacesCell(skillId) && skillId != 124 && skillId != 131;
        if (actorTarget && dstGid == disguiseId) {
            dstGid = localAid;
        }
        const std::array<u32, 4> resultFields{dstGid, skillId, static_cast<u16>(rawLevel), result};
        if (srcGid == disguiseId) {
            // The caster's SELF copy can directly follow the same result in AREA or target SELF.
            if (expectedCopy == resultFields) {
                return;
            }
            srcGid = localAid;
        } else if (srcGid == localAid) {
            mode.m_expectedDisguiseNoDamageCopy = resultFields;
        }
    }

    if (skillId == 244 && result == 1 && srcGid != 0 && srcGid == g_session.m_aid) {
        mode.DeactivateHomunculus();
    }

    if (result) StageSkillVisuals(skillId);
    DeliverUseSkill(mode, srcGid, dstGid, skillId, rawLevel, result != 0);

    DbgLog("[GameMode] skill nodamage src=%u dst=%u skill=%u value=%d result=%u\n",
        srcGid,
        dstGid,
        static_cast<unsigned int>(skillId),
        rawLevel,
        static_cast<unsigned int>(result));
}

void RememberVisibleTrap(CGameMode& mode, u32 unitAid, u32 creatorAid, u8& visible)
{
    visible = 1;
    std::list<u32>& traps = mode.m_visibleTrapList;
    if (creatorAid == g_session.m_aid || traps.empty()) {
        traps.push_back(unitAid);
        return;
    }
    for (auto it = traps.begin(); it != traps.end(); ++it) {
        if (*it == unitAid) {
            traps.erase(it);
            visible = 0;
            return;
        }
    }
    traps.push_back(unitAid);
}

void PlaceSkillUnit(CGameMode& mode, u32 unitAid, u32 creatorAid, int job, int cellX, int cellY, u8 visible)
{
    if (mode.m_world == nullptr) {
        return;
    }
    CSkill* skill = ResolveSkillPacketUnit(mode, unitAid);
    if (skill == nullptr) {
        if (job < 0x2D) {
            return;
        }
        skill = new CSkill();
        mode.m_world->m_gameObjectList.push_back(skill);
        mode.m_world->m_skillList.push_back(skill);
    }
    // Modern rAthena owns this unit's lifetime through ZC_SKILL_DISAPPEAR.
    // The legacy three-second fire-wall timer applies only to synthetic units.
    skill->m_serverOwnedUnit = true;
    SkillStandEntry entry;
    entry.aid = unitAid;
    entry.creatorAid = creatorAid;
    entry.job = job;
    entry.cellX = cellX;
    entry.cellY = cellY;
    entry.isVisible = visible;
    skill->SendMsg(skill, 45, reinterpret_cast<msgparam_t>(&entry), 0, 0);
    if (job == 153) {
        DbgLog("[GameMode] [TalkieBox] placed unit=%u owner=%u cell=(%d,%d) visible=%d\n",
            unitAid, creatorAid, cellX, cellY, int(skill->m_isVisibleBody));
    }
}

void HandleSkillUnitSet(CGameMode& mode, const PacketView& packet)
{
    if (!packet.data || packet.packetLength != 16 || mode.m_world == nullptr) {
        return;
    }
    if (packet.packetId != ro::net::GetActiveMapReceiveProfile().skillUnitSetBasic) {
        return;
    }

    const u32 unitAid = ReadLE32(packet.data + 2);
    u8 visible = packet.data[15];
    // OM 0x011f extension. Plain visibility bytes never imply a high bit.
    const bool wide = visible == 0x81 && packet.data[14] < 45;
    if (wide) visible = 1;
    if (unitAid == 0 || visible > 1) {
        return;
    }
    const u32 creatorAid = ReadLE32(packet.data + 6);
    const int cellX = static_cast<int>(static_cast<int16_t>(ReadLE16(packet.data + 10)));
    const int cellY = static_cast<int>(static_cast<int16_t>(ReadLE16(packet.data + 12)));
    const int job = packet.data[14] + (wide ? 256 : 0);
    // Repeated modern stand packets refresh a field. Legacy trap tracking
    // toggles visibility on a second remote packet, which would hide it.
    if (!modern_skill::unitVisual(job)) {
        if (visible) RememberVisibleTrap(mode, unitAid, creatorAid, visible);
        else mode.m_visibleTrapList.remove(unitAid);
    }
    PlaceSkillUnit(mode, unitAid, creatorAid, job, cellX, cellY, visible);
}

void HandleSkillUnitSet2(CGameMode& mode, const PacketView& packet)
{
    if (!packet.data || packet.packetLength != 97 || mode.m_world == nullptr) {
        return;
    }
    if (packet.packetId != ro::net::GetActiveMapReceiveProfile().skillUnitSetExtended) {
        return;
    }
    const u32 unitAid = ReadLE32(packet.data + 2);
    if (!unitAid) return;
    if (packet.data[16] == 1) {
        const int cellX = static_cast<int>(static_cast<int16_t>(ReadLE16(packet.data + 10)));
        const int cellY = static_cast<int>(static_cast<int16_t>(ReadLE16(packet.data + 12)));
        char text[80];
        std::memcpy(text, packet.data + 17, 79);
        text[79] = '\0';
        auto* existing = ResolveSkillPacketUnit(mode, unitAid);
        auto* graffiti = dynamic_cast<CGraffiSkill*>(existing);
        if (!graffiti) {
            if (existing) {
                mode.m_visibleTrapList.remove(unitAid);
                mode.m_world->RemoveSkill(unitAid);
            }
            graffiti = new CGraffiSkill();
            mode.m_world->m_gameObjectList.push_back(graffiti);
            mode.m_world->m_skillList.push_back(graffiti);
            graffiti->SendMsg(graffiti, 22, static_cast<msgparam_t>(unitAid), 0, 0);
        }
        graffiti->SendMsg(graffiti, 117, reinterpret_cast<msgparam_t>(text), cellX, cellY);
        return;
    }

    const u32 creatorAid = ReadLE32(packet.data + 6);
    const int cellX = static_cast<int>(static_cast<int16_t>(ReadLE16(packet.data + 10)));
    const int cellY = static_cast<int>(static_cast<int16_t>(ReadLE16(packet.data + 12)));
    const int job = packet.data[14];
    u8 visible = 1;
    RememberVisibleTrap(mode, unitAid, creatorAid, visible);
    PlaceSkillUnit(mode, unitAid, creatorAid, job, cellX, cellY, visible);
}

void CloseSkillSelectWindow()
{
    if (g_windowMgr.m_skillSelectWnd) {
        g_windowMgr.DeleteWindow(g_windowMgr.m_skillSelectWnd);
    }
}

bool IsRandomOnlyTeleport(u16 skillId, const std::vector<std::string>& destinations)
{
    if (skillId != 26 || destinations.size() != 1) {
        return false;
    }
    const std::string& destination = destinations.front();
    std::string_view name = destination;
    if (EndsWithMapExtension(destination, ".gat")) {
        name.remove_suffix(4);
    }
    return name.size() == 6
        && (name[0] == 'R' || name[0] == 'r')
        && (name[1] == 'A' || name[1] == 'a')
        && (name[2] == 'N' || name[2] == 'n')
        && (name[3] == 'D' || name[3] == 'd')
        && (name[4] == 'O' || name[4] == 'o')
        && (name[5] == 'M' || name[5] == 'm');
}

void ShowWarpDestinationWindow(CGameMode& mode)
{
    if (IsRandomOnlyTeleport(mode.m_warpSkillId, mode.m_warpMapDestinations)) {
        const std::string randomName = mode.m_warpMapDestinations.front();
        if (mode.SendWarpMapSelection(randomName)) {
            CloseSkillSelectWindow();
            DbgLog("[GameMode] teleport level 1 random warp sent map='%s'\n", randomName.c_str());
            return;
        }
    }

    UISkillSelectWnd* const window = dynamic_cast<UISkillSelectWnd*>(g_windowMgr.MakeWindow(UIWindowMgr::WID_SKILLSELECTWND));
    if (!window) {
        return;
    }
    window->SetWarpDestinations(mode.m_warpSkillId, mode.m_warpMapDestinations);
    DbgLog("[GameMode] warp list window skill=%u destinations=%u\n",
        static_cast<unsigned int>(mode.m_warpSkillId),
        static_cast<unsigned int>(mode.m_warpMapDestinations.size()));
}

void HandleWarpMapList(CGameMode& mode, const PacketView& packet)
{
    if (!packet.data || packet.packetId != 0x011C || packet.packetLength != 68) {
        return;
    }

    mode.m_warpSkillId = ReadLE16(packet.data + 2);
    mode.m_warpMapDestinations.clear();
    for (int index = 0; index < 4; ++index) {
        const char* field = reinterpret_cast<const char*>(packet.data + 4 + index * 16);
        std::size_t length = 0;
        while (length < 16 && field[length] != '\0') {
            ++length;
        }
        if (length != 0) {
            mode.m_warpMapDestinations.emplace_back(field, length);
        }
    }

    if (mode.m_warpMapDestinations.empty()) {
        mode.m_warpSkillId = 0;
        if (g_windowMgr.m_skillSelectWnd && g_windowMgr.m_skillSelectWnd->IsWarpSelection()) {
            CloseSkillSelectWindow();
        }
        return;
    }
    ShowWarpDestinationWindow(mode);
}

// 0x011E ZC_ACK_REMEMBER_WARPPOINT, selected 20080910 layout: type at byte 2.
void HandleMemoResult(CGameMode& mode, const PacketView& packet)
{
    if (!packet.data || packet.packetId != 0x011E || packet.packetLength != 3) {
        return;
    }

    unsigned int messageId = 0;
    u32 colorRef = 0;
    const char* fallback = "";
    switch (packet.data[2]) {
    case 0: // rAthena WARPPOINT_SUCCESS / Ref MSI_WARPPOINTSTORED
        messageId = 217;
        colorRef = 0x00FFFF00u; // RGB(0, 255, 255), original cyan
        fallback = "Saved location as a Memo Point for Warp Skill.";
        break;
    case 1: // rAthena WARPPOINT_LOW_LEVEL / Ref MSI_NOTENOUGHSKILLLEVEL
        messageId = 214;
        colorRef = 0x000000FFu; // RGB(255, 0, 0), original red
        fallback = "Skill Level is not high enough.";
        break;
    case 2: // rAthena WARPPOINT_NOT_LEARNED / Ref MSI_NOWARPSKILL
        messageId = 216;
        colorRef = 0x000000FFu;
        fallback = "You haven't learned Warp.";
        break;
    default:
        return;
    }

    ro::UiMessageStrings strings;
    strings.Load();
    const std::string message = strings.Get(messageId, fallback);
    RecordChat(mode, message, ro::chat::ColorRefToUiRgb(colorRef), kChatChannelSystem);
}

void HandleMonsterEstimate(CGameMode&, const PacketView& packet)
{
    if (!packet.data || packet.packetLength < 29) return;

    UIMonsterInfoWnd::Estimate estimate;
    estimate.job = ReadLE16(packet.data + 2);
    if ((estimate.job >= 1285 && estimate.job <= 1287) || estimate.job == 1829 || estimate.job == 1830) return;
    estimate.level = ReadLE16(packet.data + 4);
    estimate.size = ReadLE16(packet.data + 6);
    estimate.hp = ReadLE32(packet.data + 8);
    estimate.defense = static_cast<s16>(ReadLE16(packet.data + 12));
    estimate.race = ReadLE16(packet.data + 14);
    estimate.magicDefense = static_cast<s16>(ReadLE16(packet.data + 16));
    estimate.element = ReadLE16(packet.data + 18);
    std::copy_n(packet.data + 20, estimate.rates.size(), estimate.rates.begin());

    auto* window = static_cast<UIMonsterInfoWnd*>(g_windowMgr.MakeWindow(UIWindowMgr::WID_MONSTERINFOWND));
    if (window) window->SetEstimate(estimate);
}

void ShowEmptyCraftingList()
{
    if (g_windowMgr.m_modalWindow) return;
    ro::UiMessageStrings strings;
    strings.Load();
    auto* box = new UIChatRoomMessageBox(strings.Get(424, "You can't create items yet."), 424);
    g_windowMgr.m_roomMessageBox = box;
    g_windowMgr.m_children.push_back(box);
    g_windowMgr.m_modalWindow = box;
    g_windowMgr.m_editWindow = nullptr;
}

void HandleItemRepairList(CGameMode& mode, const PacketView& packet)
{
    constexpr int stride = 13;
    constexpr unsigned inventorySlots = ro::item_snapshot::kInventorySlots;
    if (!packet.data || packet.packetLength < 4 || ReadLE16(packet.data + 2) != packet.packetLength
        || (packet.packetLength - 4) % stride != 0 || (packet.packetLength - 4) / stride > inventorySlots) return;

    std::vector<std::array<u8, stride>> choices;
    std::array<bool, inventorySlots> seen{};
    for (int at = 4; at < packet.packetLength; at += stride) {
        const auto index = ReadLE16(packet.data + at);
        if (index >= seen.size() || seen[index] || !ReadLE16(packet.data + at + 2)) return;
        seen[index] = true;
        auto& row = choices.emplace_back();
        std::copy_n(packet.data + at, stride, row.begin());
    }
    if (choices.empty()) {
        ShowEmptyCraftingList();
        return;
    }
    mode.ClearCraftingSelection();
    mode.m_warpSkillId = 0;
    mode.m_warpMapDestinations.clear();
    ro::UiMessageStrings strings;
    strings.Load();
    auto* window = static_cast<UISkillSelectWnd*>(g_windowMgr.MakeWindow(UIWindowMgr::WID_SKILLSELECTWND));
    if (window) window->SetRepairItems(choices, strings.Get(812, "Repairable items"));
}

void HandleItemRepairResult(CGameMode&, const PacketView& packet)
{
    if (!packet.data || packet.packetLength != 5 || packet.data[4] > 1) return;
    const bool success = packet.data[4] == 0;
    ro::UiMessageStrings strings;
    strings.Load();
    const auto message = success ? strings.Get(813, "Item has been successfully repaired.")
        : strings.Get(814, "You have failed to repair this item. Please check the distance between you and opponent.");
    // The index can refer to another character's item. Only their equipment list updates it.
    g_windowMgr.PushSourceChatEvent(message.c_str(), success ? 0x00ffff00u : 0x000000ffu, 6,
        ro::chat::NoticeRoute::Normal, ro::chat::NoticeType::None);
}

void HandleWeaponRefineList(CGameMode& mode, const PacketView& packet)
{
    constexpr unsigned inventorySlots = ro::item_snapshot::kInventorySlots;
    constexpr unsigned firstIndex = ro::item_snapshot::kFirstInventoryIndex;
    if (!packet.data || packet.packetLength < 4 || ReadLE16(packet.data + 2) != packet.packetLength
        || (packet.packetLength - 4) % 13 != 0 || (packet.packetLength - 4) / 13 > inventorySlots) return;
    std::vector<UISkillSelectWnd::WeaponRefineRow> choices;
    std::array<bool, inventorySlots + firstIndex> seen{};
    for (int at = 4; at < packet.packetLength; at += 13) {
        const auto index = ReadLE16(packet.data + at);
        const auto id = ReadLE16(packet.data + at + 2);
        if (index < firstIndex || index >= seen.size() || seen[index] || !id) return;
        seen[index] = true;
        choices.push_back({index, id, packet.data[at + 4], {ReadLE16(packet.data + at + 5),
            ReadLE16(packet.data + at + 7), ReadLE16(packet.data + at + 9), ReadLE16(packet.data + at + 11)}});
    }
    if (choices.empty()) {
        ShowEmptyCraftingList();
        return;
    }
    mode.ClearCraftingSelection();
    mode.m_warpSkillId = 0;
    mode.m_warpMapDestinations.clear();
    ro::UiMessageStrings strings;
    strings.Load();
    auto* window = static_cast<UISkillSelectWnd*>(g_windowMgr.MakeWindow(UIWindowMgr::WID_SKILLSELECTWND));
    if (window) window->SetWeaponRefineItems(choices, strings.Get(910, "Upgradable Weapons"));
}

void HandleProductionList(CGameMode& mode, const PacketView& packet)
{
    constexpr int maxProducts = 300;
    if (!packet.data || packet.packetLength < 4 || ReadLE16(packet.data + 2) != packet.packetLength
        || (packet.packetLength - 4) % 8 != 0 || (packet.packetLength - 4) / 8 > maxProducts) return;

    std::vector<unsigned int> products;
    for (int at = 4; at < packet.packetLength; at += 8) {
        const auto id = ReadLE16(packet.data + at);
        if (!id) return;
        products.push_back(id);
    }
    if (products.empty()) {
        ShowEmptyCraftingList();
        return;
    }
    mode.ClearCraftingSelection();
    mode.m_warpSkillId = 0;
    mode.m_warpMapDestinations.clear();
    ro::UiMessageStrings strings;
    strings.Load();
    auto* window = static_cast<UISkillSelectWnd*>(g_windowMgr.MakeWindow(UIWindowMgr::WID_SKILLSELECTWND));
    if (window) window->SetProductionItems(products, strings.Get(425, "Item List you can craft"));
}

void HandleCookingList(CGameMode& mode, const PacketView& packet)
{
    constexpr int maxProducts = 300;
    if (!packet.data || packet.packetLength < 6 || ReadLE16(packet.data + 2) != packet.packetLength
        || (packet.packetLength - 6) % 2 != 0 || (packet.packetLength - 6) / 2 > maxProducts) return;

    const auto makeType = ReadLE16(packet.data + 4);
    // These are the values emitted by the selected server's clif_cooking_list callers.
    if (makeType != 1 && (makeType < 5 || makeType > 8)) return;

    std::vector<unsigned int> products;
    for (int at = 6; at < packet.packetLength; at += 2) {
        const auto id = ReadLE16(packet.data + at);
        if (!id || id == 0xffff) return;
        products.push_back(id);
    }
    mode.ClearCraftingSelection();
    mode.m_warpSkillId = 0;
    mode.m_warpMapDestinations.clear();
    ro::UiMessageStrings strings;
    strings.Load();
    auto* window = static_cast<UISkillSelectWnd*>(g_windowMgr.MakeWindow(UIWindowMgr::WID_SKILLSELECTWND));
    if (window) window->SetCookingItems(makeType, products, strings.Get(425, "Item List you can craft"));
}

void HandleMakingArrowList(CGameMode& mode, const PacketView& packet)
{
    if (!packet.data || packet.packetId != 0x01AD || packet.packetLength < 4
        || ReadLE16(packet.data + 2) != packet.packetLength || (packet.packetLength - 4) % 2 != 0) {
        return;
    }

    std::vector<unsigned int> itemIds;
    const int count = (packet.packetLength - 4) / 2;
    itemIds.reserve(static_cast<size_t>(count));
    for (int index = 0; index < count; ++index) {
        const unsigned int itemId = static_cast<unsigned int>(ReadLE16(packet.data + 4 + index * 2));
        if (itemId != 0) {
            itemIds.push_back(itemId);
        }
    }

    if (itemIds.empty()) {
        if (g_windowMgr.m_skillSelectWnd && g_windowMgr.m_skillSelectWnd->IsMakingArrowSelection()) {
            CloseSkillSelectWindow();
        }
        return;
    }

    mode.m_warpSkillId = 0;
    mode.m_warpMapDestinations.clear();
    UISkillSelectWnd* const window = dynamic_cast<UISkillSelectWnd*>(g_windowMgr.MakeWindow(UIWindowMgr::WID_SKILLSELECTWND));
    if (!window) {
        return;
    }
    window->SetMakingArrowItems(itemIds);
    DbgLog("[GameMode] making arrow list count=%d\n", static_cast<int>(itemIds.size()));
}

void HandleSkillDisappear(CGameMode& mode, const PacketView& packet)
{
    if (!packet.data || packet.packetLength != 6 || mode.m_world == nullptr) {
        return;
    }
    const u32 unitAid = ReadLE32(packet.data + 2);
    if (unitAid == 0) {
        return;
    }
    if (const auto* skill = ResolveSkillPacketUnit(mode, unitAid);
        skill && (skill->m_job == 153 || skill->m_job == 140)) {
        DbgLog("[GameMode] [Trap] removed unit=%u job=%d activeMessage=%d\n",
            unitAid, skill->m_job, int(skill->HasActiveChatBubble(timeGetTime())));
    }
    mode.m_visibleTrapList.remove(unitAid);
    mode.m_world->RemoveSkill(unitAid);
}

void HandleSkillUpdate(CGameMode& mode, const PacketView& packet)
{
    if (!packet.data || packet.packetLength != 6 || mode.m_world == nullptr) {
        return;
    }
    CSkill* skill = ResolveSkillPacketUnit(mode, ReadLE32(packet.data + 2));
    if (skill != nullptr && skill->m_job > 138 && skill->m_job <= 153) {
        skill->SendMsg(skill, 119, 0, 0, 0);
    }
}

void HandleTalkboxChatContents(CGameMode& mode, const PacketView& packet)
{
    if (!packet.data || packet.packetLength != 86) {
        return;
    }
    const u32 unitAid = ReadLE32(packet.data + 2);
    if (unitAid == 0) {
        return;
    }

    CSkill* skill = ResolveSkillPacketUnit(mode, unitAid);
    DbgLog("[GameMode] [TalkieBox] received 0x0191 unit=%u found=%d empty=%d\n",
        unitAid, int(skill != nullptr), int(packet.data[6] == 0));
    if (skill != nullptr) {
        std::array<char, 81> text{};
        std::memcpy(text.data(), packet.data + 6, text.size() - 1);
        skill->SendMsg(skill, 7, reinterpret_cast<msgparam_t>(text.data()), 0, 0);
    }
}

bool IsNewerGuildEmblemVersion(u32 version, u32 previous)
{
    return version != previous && version - previous < 0x80000000u;
}

void CancelPendingGuildEmblemUpload(CGameMode& mode)
{
    mode.m_pendingEmblemGuild = 0;
    mode.m_pendingEmblemData.clear();
}

void HandleGuildEmblem(CGameMode& mode, const PacketView& packet)
{
    // ZC_GUILD_EMBLEM_IMG: header, guild id, version, zlib-compressed BMP.
    if(!packet.data || packet.packetLength<=12 || ReadLE16(packet.data+2)!=packet.packetLength)return;
    const u32 guild=ReadLE32(packet.data+4),version=ReadLE32(packet.data+8);
    if(!guild)return;
    if (const auto previous = mode.m_guildEmblems.find(guild); previous != mode.m_guildEmblems.end()
        && IsNewerGuildEmblemVersion(previous->second.version, version)) {
        return;
    }
    std::vector<unsigned char> bitmap(65536);
    uLongf size=static_cast<uLongf>(bitmap.size());
    if(uncompress(bitmap.data(),&size,packet.data+12,packet.packetLength-12)!=Z_OK
        || size<54 || bitmap[0]!='B' || bitmap[1]!='M'
        || ReadLE32(bitmap.data()+18)!=24
        || (ReadLE32(bitmap.data()+22)!=24 && ReadLE32(bitmap.data()+22)!=static_cast<u32>(-24)))return;
    bitmap.resize(size);
    mode.m_guildEmblems[guild]={version,std::move(bitmap)};
    DbgLog("[GuildEmblem] received guild=%u version=%u bytes=%u\n",guild,version,static_cast<unsigned>(size));
    mode.m_emblemRequestTicks.erase(guild);
    if(mode.m_pendingEmblemGuild==guild && g_session.m_localGuild.guildId==guild
        && IsNewerGuildEmblemVersion(version, mode.m_pendingEmblemVersion)
        && mode.m_pendingEmblemData.size()==packet.packetLength-12
        && std::equal(mode.m_pendingEmblemData.begin(),mode.m_pendingEmblemData.end(),packet.data+12)) {
        CancelPendingGuildEmblemUpload(mode);
        g_windowMgr.PushSourceChatEvent("Guild emblem updated by the server.", 0x0080C0FFu, 6,
            ro::chat::NoticeRoute::Normal, ro::chat::NoticeType::Guild);
        DbgLog("[GuildEmblem] confirmed guild=%u version=%u\n",guild,version);
    }
}

void ClearGuildAlliancePrompt()
{
    auto& commerce = ro::commerce::state;
    if (commerce.promptKind != "alliance") return;
    commerce.promptKind.clear();
    commerce.promptName.clear();
    commerce.promptId = commerce.promptChar = 0;
}

void HandleGuildBelong(CGameMode& mode, const PacketView& packet)
{
    // ZC_UPDATE_GDID supplies the local guild even before hovering anyone.
    if(!packet.data || packet.packetLength!=43)return;
    auto& guild=g_session.m_localGuild;
    const u32 guildId=ReadLE32(packet.data+2);
    if (guildId && packet.data[14] > 1) return;
    const std::string guildName = guildId ? ExtractFixedPacketString(packet,19,24) : std::string{};
    const bool changesAffiliation = guild.characterId != g_session.m_gid || guild.guildId != guildId;
    const bool changesLeadership = guildId && !changesAffiliation && guild.isMaster != (packet.data[14] != 0);
    if (changesAffiliation || !guildId) {
        ClearGuildAlliancePrompt();
        // The full self-name reply can precede the first guild ID at login.
        // It carries the rank and guild name, while ZC_UPDATE_GDID has no rank.
        const bool confirmsName = guildId && !guild.guildId && guild.characterId == g_session.m_gid
            && !guildName.empty() && guild.name == guildName;
        std::string earlyTitle = confirmsName ? std::move(guild.title) : std::string{};
        guild={};
        guild.title = std::move(earlyTitle);
        g_session.m_guildWindow = guildId != 0 && mode.m_pendingGuildWindow.id == guildId
            ? std::move(mode.m_pendingGuildWindow) : ro::guild::WindowState{};
        g_session.ClearGuildSkillItems();
        CancelPendingGuildEmblemUpload(mode);
    }
    mode.m_pendingGuildWindow = {};
    guild.characterId=g_session.m_gid;
    guild.guildId=guildId;
    if (guildId) {
        guild.emblemVersion=ReadLE32(packet.data+6);
        guild.name=guildName;
        guild.permissions=ReadLE32(packet.data+10);
        guild.isMaster=packet.data[14]!=0;
    }
    if (auto* window = g_windowMgr.m_guildWnd; window && (changesAffiliation || changesLeadership)) {
        window->CloseGuildCombo();
        window->rankEdits.Clear();
        if (changesLeadership && window->m_show) window->RequestMenuFlags();
    }
    auto& commerce = ro::commerce::state;
    if (guildId && commerce.promptKind == "guild") {
        commerce.promptKind.clear();
        commerce.promptName.clear();
        commerce.promptId = commerce.promptChar = 0;
    }
    if(!mode.m_world || !mode.m_world->m_player)return;
    auto* player=mode.m_world->m_player;
    player->m_gdid=static_cast<int>(guild.guildId);
    player->m_emblemVersion=static_cast<int>(guild.emblemVersion);
    auto& name = mode.m_actorNameListByGID[player->m_gid];
    name.guildName = guild.name;
    if (changesAffiliation || !guildId) name.guildTitle = guild.title;
}

void HandleGuildWindowPacket(CGameMode& mode,const PacketView& packet)
{
    const bool summary = packet.packetId == 0x0150 || packet.packetId == 0x01B6;
    const u32 guildId = g_session.m_localGuild.guildId;
    if (summary) {
        if (!packet.data || packet.packetLength < 6) return;
        const u32 summaryGuildId = ReadLE32(packet.data + 2);
        if (summaryGuildId == 0) return;
        // The server can send a summary and roster before ZC_UPDATE_GDID.
        if (guildId == 0) {
            auto& pending = mode.m_pendingGuildWindow;
            if (pending.id == summaryGuildId) {
                ro::guild::ReadWindowPacket(pending, packet.packetId, packet.data, packet.packetLength);
            } else {
                ro::guild::WindowState next;
                if (ro::guild::ReadWindowPacket(next, packet.packetId, packet.data, packet.packetLength)) {
                    pending = std::move(next);
                }
            }
            return;
        }
        if (summaryGuildId != guildId) return;
    }
    if (packet.packetId == 0x0154 && guildId == 0) {
        auto& pending = mode.m_pendingGuildWindow;
        if (pending.loaded) {
            ro::guild::ReadWindowPacket(pending, packet.packetId, packet.data, packet.packetLength);
        }
        return;
    }
    if (guildId == 0 && (packet.packetId == 0x014c || packet.packetId == 0x0156 || packet.packetId == 0x016f
        || packet.packetId == 0x0174 || packet.packetId == 0x0184)) return;
    if(!ro::guild::ReadWindowPacket(g_session.m_guildWindow,packet.packetId,packet.data,packet.packetLength))return;
    if (packet.packetId == 0x014c || packet.packetId == 0x014e || packet.packetId == 0x0163
        || packet.packetId == 0x016f || packet.packetId == 0x0184) return;
    if (packet.packetId == 0x0156) {
        const auto& members = g_session.m_guildWindow.members;
        const auto local = std::find_if(members.begin(), members.end(), [](const ro::guild::Member& member) {
            return member.account == g_session.m_aid && member.character == g_session.m_gid;
        });
        if (local == members.end()) return;

        bool updatesLocal = false;
        for (std::size_t offset = 4; offset < packet.packetLength; offset += 12) {
            const auto* row = packet.data + offset;
            if (ReadLE32(row) == local->account && ReadLE32(row + 4) == local->character) {
                updatesLocal = true;
                break;
            }
        }
        if (!updatesLocal) return;
    }
    if (packet.packetId == 0x0174) {
        const auto& members = g_session.m_guildWindow.members;
        const auto local = std::find_if(members.begin(), members.end(), [](const ro::guild::Member& member) {
            return member.account == g_session.m_aid && member.character == g_session.m_gid;
        });
        if (local == members.end() || local->position != ReadLE32(packet.data + 4)) return;
    }
    if (summary) {
        auto& guild = g_session.m_localGuild;
        guild.name = g_session.m_guildWindow.name;
        guild.emblemVersion = g_session.m_guildWindow.emblemVersion;
    }
    u32 permissions=g_session.m_localGuild.permissions;
    std::string title=g_session.m_localGuild.title;
    if(ro::guild::FindLocalPosition(g_session.m_guildWindow,g_session.m_gid,permissions,title)) {
        if (packet.packetId != 0x0166) g_session.m_localGuild.permissions=permissions;
        g_session.m_localGuild.title=std::move(title);
    }
}

void InvalidatePetInfo()
{
    for(auto* window:g_windowMgr.m_children)if(window && window->m_id==88)window->Invalidate();
}

void HandlePetStatus(CGameMode&, const PacketView& packet)
{
    if (packet.packetLength != ro::net::GetPacketSize(0x01a2)) return;
    auto next=g_session.m_petStatus;
    if(!ro::pet::ReadStatus(next,packet.data,packet.packetLength))return;
    if(next.level>=10000){
        // Source factory12 is the shared item detail, named ItemInfo in this
        // port. Port ItemCollection is the separate illustration preview.
        auto* detail=static_cast<UIItemInfoWnd*>(g_windowMgr.MakeWindow(UIWindowMgr::WID_ITEMINFOWND));
        if(detail)detail->SetPetSummary(next);
        return;
    }
    const bool renameChanged = next.name != g_session.m_petStatus.name
        || next.modified != g_session.m_petStatus.modified || next.job != g_session.m_petStatus.job;
    g_session.m_petStatus=std::move(next);
    if(renameChanged && g_windowMgr.m_petInfoWnd)g_windowMgr.m_petInfoWnd->RefreshReceivedName();
    InvalidatePetInfo();
}

void HandlePetCaptureArm(CGameMode& mode,const PacketView& packet)
{
    if(!packet.data || packet.packetId!=0x019E || packet.packetLength!=2
        || packet.data[0]!=0x9e || packet.data[1]!=0x01)return;
    // This replaces pending mode intent only, not a queued player proceed.
    mode.m_skillUseInfo={10000,0,5,2};
}

void HandlePetCaptureResult(CGameMode&,const PacketView& packet)
{
    if(!packet.data || packet.packetId!=0x01A0 || packet.packetLength!=3
        || packet.data[0]!=0xa0 || packet.data[1]!=0x01)return;
    if (!CRagConnection::instance()->ConsumePetCaptureResult()) return;
    if(auto* window=g_windowMgr.m_petTamingDeceiveWnd)
        window->ApplyCaptureResult(packet.data[2] != 0);
}

void HandlePetEggList(CGameMode&,const PacketView& packet)
{
    if(!packet.data || packet.packetId!=0x01a6 || packet.packetLength<4
        || packet.packetLength>0x7fff || ro::pet::ReadU16(packet.data)!=0x01a6
        || ro::pet::ReadU16(packet.data+2)!=packet.packetLength)return;
    auto* window=static_cast<UIPetEggListWnd*>(g_windowMgr.MakeWindow(UIWindowMgr::WID_SELECTPETEGGWND));
    if(!window)return;
    window->SendMsg(nullptr,75,0,0,0); // Selected native recipient deliberately ignores75.
    const int count=(packet.packetLength-4)/2;
    for(int i=0;i<count;++i){
        const auto index=static_cast<unsigned int>(ro::pet::ReadI16(packet.data+4+2*i));
        if(const auto* item=g_session.GetInventoryItemByIndex(index)){
            if(item->m_itemIndex)window->SendMsg(nullptr,31,reinterpret_cast<msgparam_t>(item->m_itemName.c_str()),item->m_itemIndex,0);
        }
    }
    window->SendMsg(nullptr,60,0,0,0);
}

void HandlePetStatusChange(CGameMode& mode,const PacketView& packet)
{
    if(!packet.data || packet.packetLength!=11 || packet.packetId!=0x01a4)return;
    const u32 actorId=ReadLE32(packet.data+3),bits=ReadLE32(packet.data+7);
    s32 value;std::memcpy(&value,&bits,sizeof(value));
    auto* actor=mode.m_world?mode.m_world->GetGameActorByAID(actorId):nullptr;
    auto& pet=g_session.m_petStatus;
    switch(packet.data[2]){
    case 0:
        if (actor) pet.job = actor->m_job;
        else if (pet.actorId != actorId) pet.job = -1;
        pet.actorId = actorId;
        break;
    case 1:
        pet.relationship=value;if(actor)pet.job=actor->m_job;
        InvalidatePetInfo();
        if(g_session.m_playerJob>=4050 && g_session.m_playerJob<=4052 && value<100 && pet.fullness<30){
            ro::UiMessageStrings table;table.Load();const auto message=table.Get(1188,"");
            g_windowMgr.SendMsg(1,reinterpret_cast<msgparam_t>(message.c_str()),0x3232ff,0);
        }
        break;
    case 2:
        pet.oldFullness=pet.fullness;pet.fullness=value;if(actor)pet.job=actor->m_job;
        InvalidatePetInfo();break;
    case 3:
        if(actor){
            actor->SetPetAccessoryActName(value?g_session.GetPetAccActName(value):nullptr);
            if(actorId==pet.actorId){
                pet.accessoryItemId=value;
                InvalidatePetInfo();
            }
        }
        break;
    case 4:
        if(actor){actor->m_pkState=value;actor->SetState(0);}break;
    case 5:
        if(actor)actor->m_headType=100;break;
    default:break;
    }
}

int PetReactionState(int percent)
{
    if (percent > 100) return 0;
    if (percent > 90) return 4;
    if (percent > 75) return 3;
    if (percent > 25) return 2;
    return percent > 10 ? 1 : 0;
}

enum class PetReaction { Feed, Attack };

void SendPetReaction(CGameMode& mode, PetReaction reaction)
{
    const auto& pet = g_session.m_petStatus;
    if (pet.job < 1000 || pet.job > 0xffff) {
        return;
    }
    const bool attacking = reaction == PetReaction::Attack;
    const int hunger = PetReactionState(attacking ? pet.fullness : pet.oldFullness);
    const int friendship = PetReactionState(pet.relationship / 10);
    // Ref CSession::InitPetTables, indexed by hunger and friendship.
    constexpr int feedEmotions[5][5] = {
        {32, 32, 20, 33, 18},
        {20, 20, 33, 18, 15},
        {32, 20, 33, 18, 15},
        {32, 32, 20, 33, 18},
        {23, 32, 32, 20, 20},
    };
    constexpr int attackEmotions[5][5] = {
        {32, 32, 32, -1, -1},
        {32, 32, -1, -1, -1},
        {32, -1, -1, -1, 21},
        {-1, -1, -1, 21, 21},
        {-1, -1, 21, 21, 21},
    };
    const int voiceBase = pet.job < 1519 && g_session.m_sex == 1 ? 50000 : 90000;
    const int talkCode = voiceBase + (pet.job - 1000) * 100 + (attacking ? 10 : 0) + hunger;
    mode.SendMsg(161, talkCode, 0, 0);
    mode.SendMsg(161, attacking ? attackEmotions[hunger][friendship] : feedEmotions[hunger][friendship], 0, 0);
}

void TryPetAttackReaction(CGameMode& mode, const CGameActor& player, u32 targetGid, int action)
{
    const auto& pet = g_session.m_petStatus;
    if (player.m_stateId != 0 || player.m_targetGid == targetGid || action == 2 || action == 3
        || pet.actorId == 0 || !mode.m_world->GetGameActorByAID(pet.actorId)) {
        return;
    }
    if (std::rand() % 100 < 25) {
        SendPetReaction(mode, PetReaction::Attack);
    }
}

void HandlePetFeedResult(CGameMode& mode, const PacketView& packet)
{
    if (!packet.data || packet.packetLength != 5) {
        return;
    }
    if (packet.data[2] == 0) {
        ShowMissingPetFood(ReadLE16(packet.data + 3));
    } else if (packet.data[2] == 1) {
        SendPetReaction(mode, PetReaction::Feed);
    }
}

void HandleChangeGuild(CGameMode& mode, const PacketView& packet)
{
    if (!packet.data || packet.packetLength != 12 || !mode.m_world) return;

    const u32 actorId = ReadLE32(packet.data + 2);
    const u32 guildId = ReadLE32(packet.data + 6);
    if (!actorId || guildId > static_cast<u32>((std::numeric_limits<int>::max)())) return;
    const bool local = actorId == g_session.m_aid;
    auto* actor = local ? mode.m_world->m_player : mode.m_world->GetGameActorByAID(actorId);
    if (!actor || !actor->CanDisplayGuildEmblem()) return;

    u32 emblemVersion = guildId ? ReadLE16(packet.data + 10) : 0;
    const auto& affiliation = g_session.m_localGuild;
    if (local && affiliation.guildId == guildId
        && static_cast<u16>(affiliation.emblemVersion) == emblemVersion) {
        // The area update carries a word. Keep the full version from 016C.
        emblemVersion = affiliation.emblemVersion;
    }
    if (actor->m_gdid == static_cast<int>(guildId) && static_cast<u32>(actor->m_emblemVersion) == emblemVersion) return;
    actor->m_gdid = static_cast<int>(guildId);
    actor->m_emblemVersion = static_cast<int>(emblemVersion);
    mode.m_world->InvalidateBillboardFrameCache();
}

namespace {

constexpr const char* kGuildSkillIdNames[16] = {
    "GD_APPROVAL", "GD_KAFRACONTRACT", "GD_GUARDRESEARCH", "GD_GUARDUP",
    "GD_EXTENSION", "GD_GLORYGUILD", "GD_LEADERSHIP", "GD_GLORYWOUNDS",
    "GD_SOULCOLD", "GD_HAWKEYES", "GD_BATTLEORDER", "GD_REGENERATION",
    "GD_RESTORE", "GD_EMERGENCYCALL", "GD_DEVELOPMENT", "GD_ITEMEMERGENCYCALL",
};

const char* GetGuildSkillIdName(int skillId)
{
    if (skillId < 10000 || skillId >= 10016) {
        return "SKILL-UNKNOWN";
    }
    return kGuildSkillIdNames[skillId - 10000];
}

} // namespace

void HandleGuildSkillInfo(CGameMode& mode, const PacketView& packet)
{
    constexpr std::size_t headerSize = 6;
    constexpr std::size_t rowSize = 37;
    if (!packet.data || packet.packetLength < headerSize || ReadLE16(packet.data + 2) != packet.packetLength
        || (packet.packetLength - headerSize) % rowSize != 0) {
        return;
    }

    mode.m_isReqUpgradeSkillLevel = 0;
    g_session.ClearGuildSkillItems();

    for (std::size_t offset = headerSize; offset < packet.packetLength; offset += rowSize) {
        PLAYER_SKILL_INFO skillInfo{};
        skillInfo.m_isValid = 1;
        skillInfo.SKID = static_cast<int>(ReadLE16(packet.data + offset));
        skillInfo.type = static_cast<int>(ReadLE32(packet.data + offset + 2));
        skillInfo.level = static_cast<int>(static_cast<s16>(ReadLE16(packet.data + offset + 6)));
        skillInfo.spcost = static_cast<int>(static_cast<s16>(ReadLE16(packet.data + offset + 8)));
        skillInfo.attackRange = static_cast<s16>(ReadLE16(packet.data + offset + 10));
        skillInfo.upgradable = packet.data[offset + 36];

        if (skillInfo.SKID >= 10000 && skillInfo.SKID < 10016) {
            skillInfo.skillIdName = GetGuildSkillIdName(skillInfo.SKID);
            skillInfo.skillName = skillInfo.skillIdName;
            g_session.SetGuildSkillItem(skillInfo);
        }
    }

    g_session.SetGuildSkillPoint(static_cast<int>(static_cast<s16>(ReadLE16(packet.data + 4))));
    g_session.InvalidateUI();
}

void HandleShowImage(CGameMode& mode, const PacketView& packet)
{
    if (!packet.data || packet.packetLength < 19) {
        return;
    }

    char imageName[17]{};
    std::memcpy(imageName, packet.data + 2, 16);
    imageName[16] = '\0';
    int imageType = packet.data[18];
    if (imageType == 255) {
        imageType = -1;
    }
    mode.SendMsg(113, reinterpret_cast<msgparam_t>(imageName), imageType, 0);
}

void HandleShowImage2(CGameMode& mode, const PacketView& packet)
{
    if (!packet.data || packet.packetLength != 67) {
        return;
    }

    char imageName[65]{};
    std::memcpy(imageName, packet.data + 2, 64);
    imageName[64] = '\0';
    int imageType = packet.data[66];
    if (imageType == 255) {
        imageType = -1;
    }
    DbgLog("[GameMode] show image2 name='%s' type=%d\n", imageName, imageType);
    mode.SendMsg(113, reinterpret_cast<msgparam_t>(imageName), imageType, 0);
}

void HandleAutoSpellList(CGameMode& mode, const PacketView& packet)
{
    if (!packet.data || packet.packetId != 0x01CD || packet.packetLength != 30) {
        return;
    }

    std::vector<unsigned int> skillIds;
    skillIds.reserve(7);
    for (size_t index = 0; index < 7; ++index) {
        const u32 skillId = ReadLE32(packet.data + 2 + index * 4);
        if (skillId != 0 && skillId <= 0xFFFFu) {
            skillIds.push_back(skillId);
        }
    }
    if (skillIds.empty()) return;

    mode.m_warpSkillId = 0;
    mode.m_warpMapDestinations.clear();
    UISkillSelectWnd* const window = dynamic_cast<UISkillSelectWnd*>(
        g_windowMgr.MakeWindow(UIWindowMgr::WID_SKILLSELECTWND));
    if (!window) {
        return;
    }
    window->SetAutoSpellSkills(skillIds);
}

void DecodePosDir(const u8* src, int& posX, int& posY, int& dir)
{
    if (!src) {
        posX = posY = dir = 0;
        return;
    }

    posX = (static_cast<int>(src[0]) << 2) | (src[1] >> 6);
    posY = ((src[1] & 0x3F) << 4) | (src[2] >> 4);
    dir = src[2] & 0x0F;
}

bool IsKnownObjectType(u8 objectType)
{
    return objectType <= 9;
}

enum LookType {
    kLookBase = 0,
    kLookHair = 1,
    kLookWeapon = 2,
    kLookHeadBottom = 3,
    kLookHeadTop = 4,
    kLookHeadMid = 5,
    kLookHairColor = 6,
    kLookClothesColor = 7,
    kLookShield = 8,
    kLookShoes = 9,
    kLookRobe = 12,
};

bool IsPlayerLikeObjectType(u8 objectType)
{
    return objectType <= 1;
}

bool IsPotentialPcObjectType(u8 objectType)
{
    return IsPlayerLikeObjectType(objectType);
}

bool IsLikelyPlayerGid(u32 gid)
{
    return gid >= 2000000u && gid <= 100000000u;
}

bool IsNpcLikeJob(int job)
{
    return job >= 45 && job < 4000;
}

bool IsMonsterLikeJob(int job)
{
    return job >= 1000 && (job < 6001 || job > 6047);
}

bool IsHomunOrMercenaryJob(int job)
{
    return job >= 6001 && job <= 6047;
}

bool ShouldTreatActorAsPc(u8 objectType, int job)
{
    if (!IsPotentialPcObjectType(objectType)) {
        return false;
    }

    if (objectType == 9) {
        return false;
    }

    if (IsNpcLikeJob(job)) {
        return false;
    }

    if (IsHomunOrMercenaryJob(job)) {
        return false;
    }

    return true;
}

bool ShouldUseSpriteBillboardActor(u8 objectType, int job)
{
    if (ShouldTreatActorAsPc(objectType, job)) {
        return true;
    }

    if (IsNpcLikeJob(job) || IsMonsterLikeJob(job) || IsHomunOrMercenaryJob(job)) {
        return true;
    }

    return objectType >= 5 && objectType <= 9;
}

float PacketDirToRotationDegrees(int dir)
{
    return static_cast<float>(45 * ((dir & 7) + 4));
}

void DecodePos2MoveData(const u8* src, int& srcX, int& srcY, int& dstX, int& dstY, int& cellX, int& cellY)
{
    if (!src) {
        srcX = srcY = dstX = dstY = cellX = cellY = 0;
        return;
    }

    srcX = (static_cast<int>(src[0]) << 2) | (src[1] >> 6);
    srcY = ((src[1] & 0x3F) << 4) | (src[2] >> 4);
    dstX = ((src[2] & 0x0F) << 6) | (src[3] >> 2);
    dstY = ((src[3] & 0x03) << 8) | src[4];
    cellX = (src[5] >> 4) & 0x0F;
    cellY = src[5] & 0x0F;
}

struct RuntimeActorState {
    u16 packetId = 0;
    u32 gid = 0;
    u32 speed = 0;
    int job = 0;
    int sex = 0;
    int hairStyle = 0;
    int weapon = 0;
    int shield = 0;
    bool hasShield = true;
    int headBottom = 0;
    int headTop = 0;
    int headMid = 0;
    int hairColor = 0;
    int clothColor = 0;
    int headDir = 0;
    int manner = 0;
    int karma = 0;
    int bodyState = 0;
    int healthState = 0;
    int effectState = 0;
    std::optional<u32> showEfst; // OPT3 is separate from OPTION and absent on some records.

    int pkState = 0;
    int clevel = 0;
    int xSize = 0;
    int ySize = 0;
    int state = 0;
    int headType = 0;
    int guildId = 0;
    int emblemVersion = 0;
    int charfont = 0;
    bool hasBodyDirection = true;
    int tileX = 0;
    int tileY = 0;
    int srcX = -1;
    int srcY = -1;
    int subCellX = 0;
    int subCellY = 0;
    std::optional<u32> moveStartTime;
    bool hasMovePath = false;
    int dir = 0;
    u8 objectType = 0;
    bool hasPosition = false;
    bool positionIsFixed = false;
};

CGameActor* EnsureRuntimeActor(CGameMode& mode, u32 gid, bool preferPc = false);

int ScoreLegacyActorState(const RuntimeActorState& state, bool hasObjectType)
{
    int score = 0;

    if (state.gid != 0) {
        score += 2;
    }
    if (state.job >= 0 && state.job < 6000) {
        score += 4;
    } else {
        score -= 8;
    }
    if (state.speed > 0 && state.speed < 1000) {
        score += 2;
    } else {
        score -= 2;
    }
    if (state.sex >= 0 && state.sex <= 1) {
        score += 2;
    } else {
        score -= 2;
    }
    if (state.tileX > 0 && state.tileX < 512) {
        score += 2;
    } else {
        score -= 2;
    }
    if (state.tileY > 0 && state.tileY < 512) {
        score += 2;
    } else {
        score -= 2;
    }
    if (state.dir >= 0 && state.dir < 8) {
        score += 1;
    } else {
        score -= 1;
    }
    if (state.clevel >= 0 && state.clevel < 200) {
        score += 1;
    } else {
        score -= 1;
    }

    if (hasObjectType) {
        score += IsKnownObjectType(state.objectType) ? 2 : -4;
    }

    return score;
}

void UpdateRuntimeActorPosition(CGameMode& mode, u32 gid, int tileX, int tileY, int srcX = -1, int srcY = -1, std::optional<u32> moveStartTime = std::nullopt, int subCellX = 0, int subCellY = 0);
void ApplyRuntimeActorFixPosition(CGameMode& mode, u32 gid, int tileX, int tileY);

    bool FindActivePathSegmentForPacketView(const CPathInfo& path, u32 now, size_t* outStartIndex)
    {
        if (!outStartIndex || path.m_cells.size() < 2) {
            return false;
        }

        for (size_t index = 0; index + 1 < path.m_cells.size(); ++index) {
            if (ro::timer::TickDelta(now, path.m_cells[index + 1].arrivalTime) < 0) {
                *outStartIndex = index;
                return true;
            }
        }

        return false;
    }

    bool InterpolateRuntimeActorPathPosition(const CWorld* world, const CGameActor& actor, u32 now, vector3d* outPos)
    {
        if (!world || !outPos || actor.m_path.m_cells.empty()) {
            return false;
        }

        if (actor.m_path.m_cells.size() == 1) {
            const PathCell& cell = actor.m_path.m_cells.front();
            outPos->x = TileToWorldCoordX(world, cell.x);
            outPos->z = TileToWorldCoordZ(world, cell.y);
            outPos->y = ResolveActorHeight(world, outPos->x, outPos->z);
            return true;
        }

        if (ro::timer::TickDelta(now, actor.m_path.m_cells.back().arrivalTime) >= 0) {
            const PathCell& cell = actor.m_path.m_cells.back();
            outPos->x = TileToWorldCoordX(world, cell.x);
            outPos->z = TileToWorldCoordZ(world, cell.y);
            outPos->y = ResolveActorHeight(world, outPos->x, outPos->z);
            return true;
        }

        size_t startIndex = 0;
        if (!FindActivePathSegmentForPacketView(actor.m_path, now, &startIndex)) {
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
        outPos->y = ResolveActorHeight(world, outPos->x, outPos->z);
        return true;
    }

void InitializeRuntimeActorDefaults(CGameActor* actor, u32 gid)
{
    if (!actor) {
        return;
    }

    actor->m_gid = gid;
    actor->m_isVisible = 1;
    actor->m_isPc = 0;
    actor->m_roty = 0.0f;
    actor->m_zoom = 1.0f;
    actor->m_speed = 150;
    actor->m_job = 0;
    actor->m_sex = 0;
    actor->m_bodyState = 0;
    actor->m_healthState = 0;
    actor->m_effectState = 0;
    actor->m_pkState = 0;
    actor->m_isSitting = 0;
    actor->m_clevel = 0;
    actor->m_xSize = 0;
    actor->m_ySize = 0;
    actor->m_shadowOn = 1;
    actor->m_shadowZoom = 1.0f;
    actor->m_headType = 0;
    actor->m_gdid = 0;
    actor->m_emblemVersion = 0;
    actor->m_hasSiegeEmblem = false;
    actor->m_charfont = 0;
    actor->m_objectType = 0;
    actor->m_actorType = 0;
    actor->m_bodyPalette = 0;
    actor->m_birdEffect = nullptr;
    actor->m_moveSrcX = 0;
    actor->m_moveSrcY = 0;
    actor->m_moveDestX = 0;
    actor->m_moveDestY = 0;
    actor->m_moveStartTime = 0;
    actor->m_moveEndTime = 0;
    actor->m_isMoving = 0;
    actor->m_dist = 0.0f;
    actor->m_Hp = 0;
    actor->m_MaxHp = 0;
    actor->m_Sp = 0;
    actor->m_MaxSp = 0;
    actor->m_targetGid = 0;
    actor->m_willBeDead = 0;
    actor->m_vanishTime = 0;
    actor->m_stateId = 0;
    actor->m_oldstateId = 0;
    actor->m_isLieOnGround = 0;
    actor->m_isMotionFinished = 0;
    actor->m_isMotionFreezed = 0;
    actor->ClearCastMotionFreeze();
    actor->m_stateStartTick = timeGetTime();
    actor->m_motionType = 0;
    actor->m_motionSpeed = 1.0f;
    actor->m_modifyFactorOfmotionSpeed = 1.0f;
    actor->m_modifyFactorOfmotionSpeed2 = 1.0f;
    actor->m_attackMotion = -1.0f;
    actor->m_curAction = 0;
    actor->m_baseAction = 0;
    actor->m_curMotion = 0;
    actor->m_oldBaseAction = 0;
    actor->m_oldMotion = 0;
    actor->m_forceAct = 0;
    actor->m_forceMot = 0;
    actor->m_forceMaxMot = 0;
    actor->m_forceAnimSpeed = 0;
    actor->m_forceFinishedAct = 0;
    actor->m_forceFinishedMot = 0;
    actor->m_forceStartMot = 0;
    actor->m_isForceState = 0;
    actor->m_isForceAnimLoop = 0;
    actor->m_isForceAnimation = 0;
    actor->m_isForceAnimFinish = 0;
    actor->m_isForceState2 = 0;
    actor->m_isForceState3 = 0;
    actor->m_forceStateCnt = 0;
    actor->m_forceStateEndTick.reset();
    actor->m_sprRes = nullptr;
    actor->m_actRes = nullptr;
    actor->m_pos = vector3d{ 0.0f, 0.0f, 0.0f };
    actor->m_moveStartPos = actor->m_pos;
    actor->m_moveEndPos = actor->m_pos;
    actor->m_path.Reset();
    actor->m_msgEffectList.clear();

    if (CPc* pcActor = dynamic_cast<CPc*>(actor)) {
        pcActor->m_honor = 0;
        pcActor->m_virtue = 0;
        pcActor->m_headDir = 0;
        pcActor->m_head = 0;
        pcActor->m_headPalette = 0;
        pcActor->m_weapon = 0;
        pcActor->m_accessory = 0;
        pcActor->m_accessory2 = 0;
        pcActor->m_accessory3 = 0;
        pcActor->m_shield = 0;
        pcActor->InvalidateBillboard();
    }
}

bool IsLocalPlayerActor(const CGameMode& mode, u32 gid)
{
    if (g_session.m_aid != 0) return gid == g_session.m_aid;
    return gid != 0 && (gid == g_session.m_gid ||
        (mode.m_world && mode.m_world->m_player && mode.m_world->m_player->m_gid == gid));
}

CGameActor* FindRuntimeActorForVanish(CGameMode& mode, u32 gid)
{
    const auto it = mode.m_runtimeActors.find(gid);
    if (it != mode.m_runtimeActors.end()) {
        return it->second;
    }

    if (IsLocalPlayerActor(mode, gid) && mode.m_world && mode.m_world->m_player) {
        return mode.m_world->m_player;
    }

    return nullptr;
}

CGameActor* FindLocalPlayerViewDisguise(CGameMode& mode)
{
    const u32 accountId = g_session.m_aid;
    if (accountId == 0) {
        return nullptr;
    }
    const auto disguise = mode.m_runtimeActors.find(u32{0} - accountId);
    if (disguise == mode.m_runtimeActors.end() || !disguise->second || !disguise->second->m_isPc) {
        return nullptr;
    }
    return disguise->second;
}

void ApplyLocalDisguiseActionPose(CGameMode& mode, const CGameActor& player, int action, u32 targetGid, int attackMotion)
{
    auto* const disguise = FindLocalPlayerViewDisguise(mode);
    if (!disguise || disguise == &player) {
        return;
    }

    switch (action) {
    case 1:
        StartPickupAnimation(mode, disguise, targetGid);
        break;
    case 2:
    case 3:
        disguise->SetState(player.m_stateId);
        break;
    case 0:
    case 4:
    case 8:
    case 9:
    case 10:
    case 11:
        if (targetGid != player.m_gid && player.m_stateId == 2) {
            // The canonical actor already dispatched the hit. Mirror only its pose.
            disguise->SetModifyFactorOfmotionSpeed(attackMotion);
            disguise->SetState(2);
            disguise->m_roty = player.m_roty;
        }
        break;
    }
}

CGameActor* MirrorLocalDisguiseSkillPose(CGameMode& mode, const CGameActor* source, u32 freezeMs)
{
    if (!source || !mode.m_world || source != mode.m_world->m_player) {
        return nullptr;
    }
    auto* const disguise = FindLocalPlayerViewDisguise(mode);
    if (!disguise || disguise == source) {
        return nullptr;
    }

    // The local actor owns the cast bar, announcements and effects.
    disguise->ClearCastMotionFreeze();
    disguise->m_targetGid = source->m_targetGid;
    disguise->m_skillRechargeStartTick = source->m_skillRechargeStartTick;
    disguise->m_skillRechargeEndTick = source->m_skillRechargeEndTick;
    disguise->SetState(source->m_stateId);
    disguise->m_roty = source->m_roty;
    if (freezeMs != 0) {
        disguise->ArmCastMotionFreeze(freezeMs, timeGetTime());
    }
    return disguise;
}

void ClearLocalDisguiseCastPose(CGameMode& mode, const CGameActor* source)
{
    if (!source || !mode.m_world || source != mode.m_world->m_player) {
        return;
    }
    auto* const disguise = FindLocalPlayerViewDisguise(mode);
    if (!disguise || disguise == source) {
        return;
    }
    disguise->ClearCastMotionFreeze();
    disguise->m_skillRechargeEndTick.reset();
    if (disguise->m_stateId == kGameActorCastingStateId || disguise->m_stateId == kGameActorCastingLoopStateId) {
        disguise->m_isMotionFreezed = 0;
        disguise->SetState(0);
    }
}

void BeginActorDeath(CGameMode& mode, CGameActor& actor, u32 gid)
{
    RetirePacketBladeStopActor(mode, actor.m_gid);
    g_session.RemoveForceAnimEndTick(actor.m_gid);
    actor.m_isVisible = 1;
    actor.m_vanishTime = 0;
    actor.m_willBeDead = 0;
    actor.SendMsg(&actor, 28, 0, 0, 0);

    RetireActorTarget(mode, gid);

    if (CPc* pcActor = dynamic_cast<CPc*>(&actor)) {
        pcActor->InvalidateBillboard();
    }


}

void HandleActorResurrection(CGameMode& mode, const PacketView& packet)
{
    if (!packet.data || packet.packetLength != 8) {
        return;
    }

    const u32 gid = ReadLE32(packet.data + 2);
    if (gid == 0) {
        return;
    }

    const bool local = IsLocalPlayerActor(mode, gid);
    CGameActor* const actor = FindRuntimeActorForVanish(mode, gid);
    if (actor) {
        actor->SendMsg(actor, 98, 0, 0, 0);
    }

    if (local) {
        // The reference also revives the actual world player for a self AID,
        // even when the actor table resolved that AID to a different object.
        CGameActor* const player = mode.m_world ? mode.m_world->m_player : nullptr;
        if (player && player != actor) {
            player->SendMsg(player, 98, 0, 0, 0);
        }
        // Resurrection uses the real account ID even when a separate
        // disguise actor owns the sprite currently shown to the player.
        if (player) {
            auto* const disguise = FindLocalPlayerViewDisguise(mode);
            if (disguise && disguise != actor && disguise != player) {
                disguise->SendMsg(disguise, 98, 0, 0, 0);
            }
        }
        mode.m_isOnQuest = 0;
        mode.m_isPlayerDead = 0;
    }
    if (actor || local) {
        // Reference actor message 98 releases the item acknowledgment globally.
        mode.m_waitingUseItemAck = 0;
    }

    DbgLog("[GameMode] resurrection gid=%u self=%d\n", gid, local ? 1 : 0);
}

void LogActorPacketSample(const char* reason, const PacketView& packet)
{
    if (!packet.data || !reason) {
        return;
    }

    static std::map<u16, bool> loggedPacketIds;
    if (loggedPacketIds[packet.packetId]) {
        return;
    }
    loggedPacketIds[packet.packetId] = true;

    char hexBytes[3 * 24 + 1] = {};
    const int sampleBytes = (std::min)(static_cast<int>(packet.packetLength), 24);
    int cursor = 0;
    for (int i = 0; i < sampleBytes && cursor < static_cast<int>(sizeof(hexBytes)) - 4; ++i) {
        cursor += std::snprintf(hexBytes + cursor, sizeof(hexBytes) - cursor, "%02X%s",
            packet.data[i], (i + 1 < sampleBytes) ? " " : "");
    }

    DbgLog("[GamePacket] %s id=0x%04X len=%u sample=%s\n",
        reason, packet.packetId, packet.packetLength, hexBytes);
}

void LogDecodedActorOnce(const RuntimeActorState& state, bool isPc)
{
    static std::map<u32, bool> loggedActorIds;
    if (loggedActorIds[state.gid]) {
        return;
    }
    loggedActorIds[state.gid] = true;

    DbgLog("[GameMode] decoded actor pkt=0x%04X gid=%u job=%d objType=%u pc=%d pos=%d,%d dir=%d\n",
        state.packetId,
        state.gid,
        state.job,
        static_cast<unsigned int>(state.objectType),
        isPc ? 1 : 0,
        state.tileX,
        state.tileY,
        state.dir);
}

void LogActorPacketSeenOnce(const PacketView& packet)
{
    static std::map<u16, bool> loggedPacketIds;
    if (!packet.data || loggedPacketIds[packet.packetId]) {
        return;
    }
    loggedPacketIds[packet.packetId] = true;

    DbgLog("[GameMode] actor packet seen id=0x%04X len=%u\n",
        packet.packetId,
        packet.packetLength);
}

void ActivateSiegeEmblem(const CGameMode& mode, CGameActor& actor)
{
    constexpr int hidden = kEffectStateHidingMask | kEffectStateBurrowMask | kEffectStateSpecialHidingMask;
    const bool guardian = actor.m_job >= 1285 && actor.m_job <= 1287;
    if (mode.m_world && mode.m_world->m_isSiegeMode && (actor.m_isPc || guardian)
        && actor.m_headType != 100 && actor.m_gdid > 0 && !IsGravityAid(actor.m_gid)
        && (IsGravityAid(g_session.m_aid) || !(actor.m_effectState & hidden))) {
        actor.m_hasSiegeEmblem = true;
    }
}

bool CanStageActorSprite(const RuntimeActorState& state, bool isPc)
{
    return !isPc && (state.objectType == 6 || IsMonsterLikeJob(state.job))
        && !IsHomunOrMercenaryJob(state.job);
}

void ApplyRuntimeActorState(CGameMode& mode, const RuntimeActorState& state)
{
    const bool isPc = ShouldTreatActorAsPc(state.objectType, state.job);
    // Give loose sprite reads a head start while the new actor is allocated
    // and registered. Existing actors still stage only on an identity change.
    const bool stageSprite = CanStageActorSprite(state, isPc);
    const bool newSprite = stageSprite && mode.m_runtimeActors.find(state.gid) == mode.m_runtimeActors.end()
        && !IsLocalPlayerActor(mode, state.gid);
    if (newSprite) StageNonPcSpriteFiles(state.job);
    LogDecodedActorOnce(state, isPc);
    mode.m_aidList[state.gid] = GetTickCount();
    const auto& receiveProfile = ro::net::GetActiveMapReceiveProfile();
    // The dedicated legacy NPC entry has no companion-alive branch.
    const bool newCompanionEntry = state.gid != 0
        && state.packetId != receiveProfile.actorSpawnLegacyNpc
        && state.packetId != receiveProfile.actorSpawnLegacyAlt
        && (state.gid == g_session.m_homunGID || state.gid == g_session.m_merGID)
        && (IsNpcLikeJob(state.job) || IsHomunOrMercenaryJob(state.job) || state.objectType == 9)
        && !FindRuntimeActorForVanish(mode, state.gid)
        && (!mode.m_world || !mode.m_world->GetGameActorByAID(state.gid));
    CGameActor* actor = EnsureRuntimeActor(
        mode,
        state.gid,
        isPc || ShouldUseSpriteBillboardActor(state.objectType, state.job));
    if (!actor) {
        return;
    }

    if (newCompanionEntry) {
        if (state.gid == g_session.m_homunGID) g_session.m_homunStatus.alive = true;
        if (state.gid == g_session.m_merGID) g_session.m_merStatus.alive = true;
    }

    const bool hadResolvedIdentity = actor->m_job != 0 || actor->m_objectType != 0 || actor->m_isPc != 0;
    const int oldEffectState = actor->m_effectState;

    if (stageSprite && !newSprite && (!hadResolvedIdentity || actor->m_job != state.job))
        StageNonPcSpriteFiles(state.job);
    actor->m_speed = state.speed;
    const bool bodyChanged = actor->m_job != state.job || actor->m_sex != state.sex;
    actor->m_job = state.job;
    if (state.objectType == 9 && state.gid == g_session.m_merGID && g_session.m_merStatus.alive) {
        g_session.m_merStatus.job = state.job;
    }
    actor->m_sex = state.sex;
    actor->m_bodyState = state.bodyState;
    actor->m_healthState = state.healthState;
    actor->m_effectState = state.effectState;
    actor->m_pkState = state.pkState;
    actor->m_clevel = static_cast<u16>(state.clevel);
    actor->m_xSize = state.xSize;
    actor->m_ySize = state.ySize;
    // The Ref actor entry and walk handlers mark object type 7 as a pet,
    // independently of the server-configurable hair value.
    actor->m_headType = state.objectType == 7 ? 100 : state.headType;
    actor->m_gdid = state.guildId;
    actor->m_emblemVersion = state.emblemVersion;
    // Flag NPCs carry the owner in the two head accessory words and the
    // emblem version in the bottom accessory (shield on fallback spawn/idle).
    // Their legacy NPC packet has no ordinary guild fields.
    if(state.job==722) {
        actor->m_gdid=static_cast<int>((static_cast<u32>(state.headTop)<<16)|static_cast<u32>(state.headMid));
        const bool usesShield = state.packetId == receiveProfile.actorSpawnLegacyNpc
            || (state.packetId == receiveProfile.actorSpawnLegacyIdle
                && receiveProfile.id == ro::net::PacketVersionId::PacketVer23);
        actor->m_emblemVersion = usesShield ? state.shield : state.headBottom;
        DbgLog("[GuildFlag] actor=%u guild=%d emblemVersion=%d\n",state.gid,actor->m_gdid,actor->m_emblemVersion);
    }
    const bool localPlayer = IsLocalPlayerActor(mode, state.gid);
    actor->m_charfont = localPlayer ? g_session.m_playerFont : static_cast<u16>(state.charfont);
    actor->m_objectType = state.objectType;
    actor->m_actorType = state.objectType;
    actor->m_isPc = isPc ? 1 : 0;
    if (state.hasBodyDirection) {
        actor->m_roty = PacketDirToRotationDegrees(state.dir);
    }

    if (state.hasPosition) {
        // A walking entry's current cell is the path start. The destination is where it is going.
        const int recordedX = state.hasMovePath ? state.srcX : state.tileX;
        const int recordedY = state.hasMovePath ? state.srcY : state.tileY;
        mode.m_actorPosList[state.gid] = CellPos{recordedX, recordedY};
        if (state.positionIsFixed) {
            ApplyRuntimeActorFixPosition(mode, state.gid, state.tileX, state.tileY);
        } else {
            if (state.moveStartTime) {
                g_session.UpdateServerTime(*state.moveStartTime);
            }
            UpdateRuntimeActorPosition(mode,
                state.gid,
                state.tileX,
                state.tileY,
                state.hasMovePath ? state.srcX : -1,
                state.hasMovePath ? state.srcY : -1,
                state.moveStartTime,
                state.subCellX,
                state.subCellY);
        }
    }

    if (localPlayer && IsEffectStatePushCart(state.effectState)) {
        UpdateKnownLocalCartState(true, state.effectState);
    }

    RefreshActorEffectStatePresentation(actor, oldEffectState);
    if (state.showEfst) actor->SetShowEfst(*state.showEfst);
    else actor->RefreshShowEfstVisuals();
    ActivateSiegeEmblem(mode, *actor);

    // Ref/GameModePacket.cpp GameModeShowEFST: clevel 99 starts message 126
    // unless the actor is in cloak. Hiding and burrow are handled inside 126.
    if (state.clevel == 99 && !HasEffectStateFlag(state.effectState, kEffectStateSpecialHidingMask)) {
        actor->SendMsg(actor, 126, 0, 0, 0);
    }
    if (localPlayer && IsEffectStatePushCartChanged(actor->m_effectState, oldEffectState)) {
        InvalidateCartUi();
    }
    if (localPlayer) {
        ApplyPendingLocalCartState(mode);
    }

    if (isPc) {
        mode.m_lastPcGid = state.gid;
    } else {
        mode.m_lastMonGid = state.gid;
    }

    if (CPc* pcActor = dynamic_cast<CPc*>(actor)) {
        pcActor->m_honor = state.manner;
        pcActor->m_virtue = state.karma;
        pcActor->m_headDir = state.headDir;
        pcActor->m_head = isPc ? state.hairStyle : 0;
        pcActor->m_headPalette = isPc ? state.hairColor : 0;
        const bool changedWeapon = isPc && !localPlayer && state.weapon &&
            (!hadResolvedIdentity || bodyChanged || pcActor->m_weapon != state.weapon ||
             (state.hasShield && pcActor->m_shield != state.shield));
        pcActor->m_weapon = isPc ? state.weapon : 0;
        if (!isPc || state.hasShield) {
            pcActor->m_shield = isPc ? state.shield : 0;
        }
        pcActor->m_accessory = isPc ? state.headBottom : 0;
        pcActor->m_accessory2 = isPc ? state.headTop : 0;
        pcActor->m_accessory3 = isPc ? state.headMid : 0;
        pcActor->m_bodyPalette = isPc ? state.clothColor : 0;
        if (changedWeapon) StageRemoteWeaponFiles(*pcActor);
    }

    if (!hadResolvedIdentity && !isPc
        && (actor->m_objectType == 6 || (actor->m_objectType == 7 && state.gid != g_session.m_petStatus.actorId))) {
        const auto cachedNameIt = mode.m_actorNameListByGID.find(state.gid);
        if (cachedNameIt == mode.m_actorNameListByGID.end() || cachedNameIt->second.name.empty()) {
            SendActorNameRequestIfNeeded(mode, state.gid);
        }
    }

    if (state.state == 1) {
        actor->SendMsg(actor, 28, 0, 0, 0);
        if (CPc* pcActor = dynamic_cast<CPc*>(actor)) {
            pcActor->InvalidateBillboard();
        }
    } else if (state.state == 2) {
        StartSitStandAnimation(actor, true);
    } else if (actor->m_isSitting != 0) {
        StartSitStandAnimation(actor, false);
    } else if (CPc* pcActor = dynamic_cast<CPc*>(actor)) {
        pcActor->InvalidateBillboard();
    }
}

void SeedMoveOnlyRemotePcAppearance(CGameActor* actor)
{
    CPc* pcActor = dynamic_cast<CPc*>(actor);
    if (!actor || !pcActor) {
        return;
    }

    actor->m_isPc = 1;
    actor->m_job = 0;
    actor->m_sex = 0;
    actor->m_bodyState = 0;
    actor->m_healthState = 0;
    actor->m_effectState = 0;
    actor->m_pkState = 0;
    actor->m_clevel = 1;
    actor->m_xSize = 5;
    actor->m_ySize = 5;
    actor->m_headType = 0;
    actor->m_objectType = 0;
    actor->m_actorType = 0;
    actor->m_bodyPalette = 0;

    pcActor->m_honor = 0;
    pcActor->m_virtue = 0;
    pcActor->m_headDir = 0;
    pcActor->m_head = 0;
    pcActor->m_headPalette = 0;
    pcActor->m_weapon = 0;
    pcActor->m_shield = 0;
    pcActor->m_accessory = 0;
    pcActor->m_accessory2 = 0;
    pcActor->m_accessory3 = 0;
}

void DecodeFixedActorWeaponLook(RuntimeActorState& state, const u8* data, bool usesWideWeapon)
{
    if (usesWideWeapon) {
        const u32 weapon = ReadLE32(data);
        state.weapon = weapon <= static_cast<u32>((std::numeric_limits<int>::max)())
            ? static_cast<int>(weapon) : 0;
        state.hasShield = false;
        return;
    }

    state.weapon = ReadLE16(data);
    state.shield = ReadLE16(data + 2);
}

bool DecodeActorIdleOrSpawnPacket(const PacketView& packet, RuntimeActorState& outState)
{
    if (!packet.data) {
        return false;
    }

    const ro::net::MapReceiveProfile& receiveProfile = ro::net::GetActiveMapReceiveProfile();

    if (packet.packetId == receiveProfile.actorSpawnLegacyNpc) {
        if (packet.packetLength < 42u) {
            LogActorPacketSample("short legacy non-player spawn packet", packet);
            return false;
        }

        outState = {};
        outState.packetId = packet.packetId;
        outState.objectType = packet.data[2];
        outState.gid = ReadLE32(packet.data + 3);
        outState.speed = ReadLE16(packet.data + 7);
        outState.bodyState = ReadLE16(packet.data + 9);
        outState.healthState = ReadLE16(packet.data + 11);
        outState.effectState = ReadLE16(packet.data + 13);
        outState.hairStyle = ReadLE16(packet.data + 15);
        outState.weapon = ReadLE16(packet.data + 17);
        outState.headBottom = ReadLE16(packet.data + 19);
        outState.job = ReadLE16(packet.data + 21);
        outState.shield = ReadLE16(packet.data + 23);
        outState.headTop = ReadLE16(packet.data + 25);
        outState.headMid = ReadLE16(packet.data + 27);
        outState.hairColor = ReadLE16(packet.data + 29);
        outState.clothColor = ReadLE16(packet.data + 31);
        outState.headDir = ReadLE16(packet.data + 33);
        outState.headType = outState.hairStyle;
        outState.karma = packet.data[35];
        outState.pkState = packet.data[35];
        outState.sex = packet.data[36];
        outState.xSize = packet.data[40];
        outState.ySize = packet.data[41];
        DecodePosDir(packet.data + 37, outState.tileX, outState.tileY, outState.dir);
        outState.hasPosition = true;
        outState.positionIsFixed = true;
        return true;
    }

    if (packet.packetId == receiveProfile.actorSpawnLegacyIdle
        || packet.packetId == receiveProfile.actorSpawnLegacySpawn
        || packet.packetId == receiveProfile.actorSpawnLegacyIdleShifted
        || packet.packetId == receiveProfile.actorSpawnLegacySpawnShifted) {
        const bool isIdle = packet.packetId == receiveProfile.actorSpawnLegacyIdle
            || packet.packetId == receiveProfile.actorSpawnLegacyIdleShifted;
        const size_t minimumLength = isIdle ? 54u : 53u;
        if (packet.packetLength < minimumLength) {
            LogActorPacketSample("short legacy player idle/spawn packet", packet);
            return false;
        }

        auto decodeLegacyCandidate = [&](size_t shift, bool hasObjectType, RuntimeActorState& state) {
            const size_t levelOffset = isIdle ? (52u + shift) : (51u + shift);
            const size_t stateOffset = isIdle ? (51u + shift) : 0u;
            const u16 option = ReadLE16(packet.data + 12 + shift);
            const u16 opt3 = ReadLE16(packet.data + 42 + shift);

            state = {};
            state.packetId = packet.packetId;
            state.objectType = hasObjectType ? packet.data[2] : 0;
            state.gid = ReadLE32(packet.data + 2 + shift);
            state.speed = ReadLE16(packet.data + 6 + shift);
            state.bodyState = ReadLE16(packet.data + 8 + shift);
            state.healthState = ReadLE16(packet.data + 10 + shift);
            state.effectState = static_cast<int>(option);
            state.showEfst = opt3;
            state.job = ReadLE16(packet.data + 14 + shift);
            state.hairStyle = ReadLE16(packet.data + 16 + shift);
            state.weapon = ReadLE16(packet.data + 18 + shift);
            state.headBottom = ReadLE16(packet.data + 20 + shift);
            state.shield = ReadLE16(packet.data + 22 + shift);
            state.headTop = ReadLE16(packet.data + 24 + shift);
            state.headMid = ReadLE16(packet.data + 26 + shift);
            state.hairColor = ReadLE16(packet.data + 28 + shift);
            state.clothColor = ReadLE16(packet.data + 30 + shift);
            state.headDir = ReadLE16(packet.data + 32 + shift);
            state.headType = state.hairStyle;
            state.guildId = static_cast<int>(ReadLE32(packet.data + 34 + shift));
            state.emblemVersion = ReadLE16(packet.data + 38 + shift);
            state.manner = static_cast<s16>(ReadLE16(packet.data + 40 + shift));
            state.karma = packet.data[44 + shift];
            state.pkState = packet.data[44 + shift];
            state.sex = packet.data[45 + shift];
            state.xSize = packet.data[49 + shift];
            state.ySize = packet.data[50 + shift];
            state.state = isIdle ? packet.data[stateOffset] : 0;
            state.clevel = ReadLE16(packet.data + levelOffset);
            DecodePosDir(packet.data + 46 + shift, state.tileX, state.tileY, state.dir);
            state.hasPosition = true;
            state.positionIsFixed = true;
        };

        if (packet.packetId == receiveProfile.actorSpawnLegacyIdle
            && receiveProfile.id == ro::net::PacketVersionId::PacketVer23) {
            if (packet.packetLength != 55u) {
                return false;
            }
            decodeLegacyCandidate(1, true, outState);
            return true;
        }

        RuntimeActorState classicState;
        decodeLegacyCandidate(0, false, classicState);

        const bool canUseShiftedLegacyLayout =
            (packet.packetId == receiveProfile.actorSpawnLegacyIdle || packet.packetId == receiveProfile.actorSpawnLegacySpawn) &&
            packet.packetLength >= (minimumLength + 1u) &&
            IsKnownObjectType(packet.data[2]);

        if (!canUseShiftedLegacyLayout) {
            outState = classicState;
            return true;
        }

        RuntimeActorState shiftedState;
        decodeLegacyCandidate(1, true, shiftedState);

        if (ScoreLegacyActorState(shiftedState, true) >= ScoreLegacyActorState(classicState, false)) {
            outState = shiftedState;
        } else {
            outState = classicState;
        }
        return true;
    }

    if (packet.packetId == receiveProfile.actorSpawnVariableSpawn
        || packet.packetId == receiveProfile.actorSpawnVariableIdle
        || packet.packetId == receiveProfile.actorSpawnVariableSpawnRobe
        || packet.packetId == receiveProfile.actorSpawnVariableIdleRobe) {
        const bool hasRobe = packet.packetId == receiveProfile.actorSpawnVariableSpawnRobe
            || packet.packetId == receiveProfile.actorSpawnVariableIdleRobe;
        const bool isIdle = packet.packetId == receiveProfile.actorSpawnVariableIdle
            || packet.packetId == receiveProfile.actorSpawnVariableIdleRobe;
        const size_t minimumLength = hasRobe ? (isIdle ? 65u : 64u) : (isIdle ? 63u : 62u);
        if (packet.packetLength < minimumLength) {
            LogActorPacketSample("short variable player idle/spawn packet", packet);
            return false;
        }

        const size_t guildOffset = hasRobe ? 41u : 39u;
        const size_t emblemOffset = hasRobe ? 45u : 43u;
        const size_t mannerOffset = hasRobe ? 47u : 45u;
        const size_t opt3Offset = hasRobe ? 49u : 47u;
        const size_t karmaOffset = hasRobe ? 53u : 51u;
        const size_t sexOffset = hasRobe ? 54u : 52u;
        const size_t posOffset = hasRobe ? 55u : 53u;
        const size_t xSizeOffset = hasRobe ? 58u : 56u;
        const size_t ySizeOffset = hasRobe ? 59u : 57u;
        const size_t stateOffset = hasRobe ? 60u : 58u;
        const size_t levelOffset = hasRobe ? (isIdle ? 61u : 60u) : (isIdle ? 59u : 58u);

        const u32 option = ReadLE32(packet.data + 15);
        const u32 opt3 = ReadLE32(packet.data + opt3Offset);

        outState = {};
        outState.packetId = packet.packetId;
        outState.objectType = packet.data[4];
        outState.gid = ReadLE32(packet.data + 5);
        outState.speed = ReadLE16(packet.data + 9);
        outState.bodyState = ReadLE16(packet.data + 11);
        outState.healthState = ReadLE16(packet.data + 13);
        outState.effectState = static_cast<int>(option);
        outState.showEfst = opt3;
        outState.job = ReadLE16(packet.data + 19);
        outState.hairStyle = ReadLE16(packet.data + 21);
        outState.weapon = ReadLE16(packet.data + 23);
        outState.shield = ReadLE16(packet.data + 25);
        outState.headBottom = ReadLE16(packet.data + 27);
        outState.headTop = ReadLE16(packet.data + 29);
        outState.headMid = ReadLE16(packet.data + 31);
        outState.hairColor = ReadLE16(packet.data + 33);
        outState.clothColor = ReadLE16(packet.data + 35);
        outState.headDir = ReadLE16(packet.data + 37);
        outState.headType = outState.hairStyle;
        outState.guildId = static_cast<int>(ReadLE32(packet.data + guildOffset));
        outState.emblemVersion = ReadLE16(packet.data + emblemOffset);
        outState.manner = static_cast<s16>(ReadLE16(packet.data + mannerOffset));
        outState.karma = packet.data[karmaOffset];
        outState.pkState = packet.data[karmaOffset];
        outState.sex = packet.data[sexOffset];
        outState.clevel = ReadLE16(packet.data + levelOffset);
        outState.state = isIdle ? packet.data[stateOffset] : 0;
        outState.xSize = packet.data[xSizeOffset];
        outState.ySize = packet.data[ySizeOffset];
        DecodePosDir(packet.data + posOffset, outState.tileX, outState.tileY, outState.dir);
        outState.hasPosition = true;
        outState.positionIsFixed = true;
        return true;
    }

    if (packet.packetId != receiveProfile.actorSpawnModernIdle
        && packet.packetId != receiveProfile.actorSpawnModernSpawn
        && packet.packetId != receiveProfile.actorSpawnModernSpawnFont
        && packet.packetId != receiveProfile.actorSpawnModernIdleFont) {
        return false;
    }

    const bool hasFont = packet.packetId == receiveProfile.actorSpawnModernSpawnFont
        || packet.packetId == receiveProfile.actorSpawnModernIdleFont;
    const bool isIdle = packet.packetId == receiveProfile.actorSpawnModernIdle
        || packet.packetId == receiveProfile.actorSpawnModernIdleFont;
    const size_t gidOffset = 2;
    const size_t speedOffset = 6;
    const size_t opt1Offset = 8;
    const size_t opt2Offset = 10;
    const size_t optionOffset = 12;
    const size_t jobOffset = 16;
    const size_t hairStyleOffset = 18;
    const size_t weaponOffset = 20;
    const size_t headBottomOffset = 24;
    const size_t headTopOffset = 26;
    const size_t headMidOffset = 28;
    const size_t hairColorOffset = 30;
    const size_t clothColorOffset = 32;
    const size_t headDirOffset = 34;
    const size_t guildOffset = 36;
    const size_t emblemOffset = 40;
    const size_t mannerOffset = 42;
    const size_t opt3Offset = 44;
    const size_t karmaOffset = 48;
    const size_t sexOffset = 49;
    const size_t posOffset = 50;
    const size_t xSizeOffset = 53;
    const size_t ySizeOffset = 54;
    const size_t stateOffset = 55;
    const size_t levelOffset = isIdle ? 56 : 55;
    const size_t fontOffset = isIdle ? 58 : 57;

    const size_t minimumLength = hasFont ? (fontOffset + 2) : (levelOffset + 2);
    if (packet.packetLength < minimumLength) {
        LogActorPacketSample("short player idle/spawn packet", packet);
        return false;
    }

    const u32 option = ReadLE32(packet.data + optionOffset);
    const u32 opt3 = ReadLE32(packet.data + opt3Offset);

    outState = {};
    outState.packetId = packet.packetId;
    outState.objectType = 0;
    outState.gid = ReadLE32(packet.data + gidOffset);
    outState.speed = ReadLE16(packet.data + speedOffset);
    outState.bodyState = ReadLE16(packet.data + opt1Offset);
    outState.healthState = ReadLE16(packet.data + opt2Offset);
    outState.effectState = static_cast<int>(option);
    outState.showEfst = opt3;
    outState.pkState = packet.data[karmaOffset];
    outState.job = ReadLE16(packet.data + jobOffset);
    outState.hairStyle = ReadLE16(packet.data + hairStyleOffset);
    // Standentry3/Newentry3 carry one weapon dword, without a shield field.
    DecodeFixedActorWeaponLook(outState, packet.data + weaponOffset,
        !hasFont || receiveProfile.id == ro::net::PacketVersionId::PacketVer23);
    outState.headBottom = ReadLE16(packet.data + headBottomOffset);
    outState.headTop = ReadLE16(packet.data + headTopOffset);
    outState.headMid = ReadLE16(packet.data + headMidOffset);
    outState.hairColor = ReadLE16(packet.data + hairColorOffset);
    outState.clothColor = ReadLE16(packet.data + clothColorOffset);
    outState.headDir = ReadLE16(packet.data + headDirOffset);
    outState.headType = outState.hairStyle;
    outState.sex = packet.data[sexOffset];
    outState.guildId = static_cast<int>(ReadLE32(packet.data + guildOffset));
    outState.emblemVersion = ReadLE16(packet.data + emblemOffset);
    outState.manner = static_cast<s16>(ReadLE16(packet.data + mannerOffset));
    outState.karma = packet.data[karmaOffset];
    outState.clevel = ReadLE16(packet.data + levelOffset);
    outState.state = isIdle ? packet.data[stateOffset] : 0;
    outState.charfont = hasFont ? ReadLE16(packet.data + fontOffset) : 0;
    outState.xSize = packet.data[xSizeOffset];
    outState.ySize = packet.data[ySizeOffset];
    DecodePosDir(packet.data + posOffset, outState.tileX, outState.tileY, outState.dir);
    outState.hasPosition = true;
    outState.positionIsFixed = true;
    return true;
}

bool DecodeActorWalkingPacket(const PacketView& packet, RuntimeActorState& outState)
{
    if (!packet.data) {
        return false;
    }

    const ro::net::MapReceiveProfile& receiveProfile = ro::net::GetActiveMapReceiveProfile();

    if (packet.packetId == receiveProfile.actorMoveLegacy || packet.packetId == receiveProfile.actorMoveLegacyShifted) {
        if (packet.packetLength < 60u) {
            LogActorPacketSample("short legacy player walking packet", packet);
            return false;
        }

        auto decodeLegacyMoveCandidate = [&](size_t shift, bool hasObjectType, RuntimeActorState& state) {
            const u16 option = ReadLE16(packet.data + 12 + shift);

            state = {};
            state.packetId = packet.packetId;
            state.objectType = hasObjectType ? packet.data[2] : 0;
            state.gid = ReadLE32(packet.data + 2 + shift);
            state.speed = ReadLE16(packet.data + 6 + shift);
            state.bodyState = ReadLE16(packet.data + 8 + shift);
            state.healthState = ReadLE16(packet.data + 10 + shift);
            state.effectState = option;
            state.job = ReadLE16(packet.data + 14 + shift);
            state.hairStyle = ReadLE16(packet.data + 16 + shift);
            state.weapon = ReadLE16(packet.data + 18 + shift);
            state.headBottom = ReadLE16(packet.data + 20 + shift);
            state.shield = ReadLE16(packet.data + 26 + shift);
            state.headTop = ReadLE16(packet.data + 28 + shift);
            state.headMid = ReadLE16(packet.data + 30 + shift);
            state.hairColor = ReadLE16(packet.data + 32 + shift);
            state.clothColor = ReadLE16(packet.data + 34 + shift);
            state.headDir = ReadLE16(packet.data + 36 + shift);
            state.headType = state.hairStyle;
            state.guildId = static_cast<int>(ReadLE32(packet.data + 38 + shift));
            state.emblemVersion = ReadLE16(packet.data + 42 + shift);
            state.manner = static_cast<s16>(ReadLE16(packet.data + 44 + shift));
            state.karma = packet.data[48 + shift];
            state.pkState = packet.data[48 + shift];
            state.sex = packet.data[49 + shift];
            state.xSize = packet.data[56 + shift];
            state.ySize = packet.data[57 + shift];
            state.clevel = ReadLE16(packet.data + 58 + shift);

            int srcX = 0;
            int srcY = 0;
            int dstX = 0;
            int dstY = 0;
            int srcDir = 0;
            int dstDir = 0;
            DecodeSrcDst(packet.data + 50 + shift, srcX, srcY, dstX, dstY, srcDir, dstDir);
            state.tileX = dstX;
            state.tileY = dstY;
            state.srcX = srcX;
            state.srcY = srcY;
            state.subCellX = srcDir;
            state.subCellY = dstDir;
            // Ref Zc_Notify_Moveentry: the walk tick is the dword at offset 22.
            // A shifted object-type byte moves that field with the rest of the packet.
            state.moveStartTime = ReadLE32(packet.data + 22 + shift);
            state.hasMovePath = true;
            state.dir = dstDir;
            state.hasPosition = true;
        };

        RuntimeActorState classicState;
        decodeLegacyMoveCandidate(0, false, classicState);

        const bool canUseShiftedLegacyLayout =
            packet.packetId == receiveProfile.actorMoveLegacy &&
            packet.packetLength >= 61u &&
            IsKnownObjectType(packet.data[2]);

        if (!canUseShiftedLegacyLayout) {
            outState = classicState;
            return true;
        }

        RuntimeActorState shiftedState;
        decodeLegacyMoveCandidate(1, true, shiftedState);
        if (ScoreLegacyActorState(shiftedState, true) >= ScoreLegacyActorState(classicState, false)) {
            outState = shiftedState;
        } else {
            outState = classicState;
        }
        return true;
    }

    if (packet.packetId == receiveProfile.actorMoveVariable || packet.packetId == receiveProfile.actorMoveVariableRobe) {
        const bool hasRobe = packet.packetId == receiveProfile.actorMoveVariableRobe;
        const size_t minimumLength = hasRobe ? 71u : 69u;
        if (packet.packetLength < minimumLength) {
            LogActorPacketSample("short variable player walking packet", packet);
            return false;
        }

        const size_t guildOffset = hasRobe ? 45u : 43u;
        const size_t emblemOffset = hasRobe ? 49u : 47u;
        const size_t mannerOffset = hasRobe ? 51u : 49u;
        const size_t opt3Offset = hasRobe ? 53u : 51u;
        const size_t karmaOffset = hasRobe ? 57u : 55u;
        const size_t sexOffset = hasRobe ? 58u : 56u;
        const size_t moveOffset = hasRobe ? 59u : 57u;
        const size_t xSizeOffset = hasRobe ? 65u : 63u;
        const size_t ySizeOffset = hasRobe ? 66u : 64u;
        const size_t levelOffset = hasRobe ? 67u : 65u;

        const u32 option = ReadLE32(packet.data + 15);
        const u32 opt3 = ReadLE32(packet.data + opt3Offset);

        outState = {};
        outState.packetId = packet.packetId;
        outState.objectType = packet.data[4];
        outState.gid = ReadLE32(packet.data + 5);
        outState.speed = ReadLE16(packet.data + 9);
        outState.bodyState = ReadLE16(packet.data + 11);
        outState.healthState = ReadLE16(packet.data + 13);
        outState.effectState = static_cast<int>(option);
        outState.showEfst = opt3;
        outState.job = ReadLE16(packet.data + 19);
        outState.hairStyle = ReadLE16(packet.data + 21);
        outState.weapon = ReadLE16(packet.data + 23);
        outState.shield = ReadLE16(packet.data + 25);
        outState.headBottom = ReadLE16(packet.data + 27);
        outState.headTop = ReadLE16(packet.data + 33);
        outState.headMid = ReadLE16(packet.data + 35);
        outState.hairColor = ReadLE16(packet.data + 37);
        outState.clothColor = ReadLE16(packet.data + 39);
        outState.headDir = ReadLE16(packet.data + 41);
        outState.headType = outState.hairStyle;
        outState.guildId = static_cast<int>(ReadLE32(packet.data + guildOffset));
        outState.emblemVersion = ReadLE16(packet.data + emblemOffset);
        outState.manner = static_cast<s16>(ReadLE16(packet.data + mannerOffset));
        outState.karma = packet.data[karmaOffset];
        outState.pkState = packet.data[karmaOffset];
        outState.sex = packet.data[sexOffset];
        outState.xSize = packet.data[xSizeOffset];
        outState.ySize = packet.data[ySizeOffset];
        outState.clevel = ReadLE16(packet.data + levelOffset);

        int srcX = 0;
        int srcY = 0;
        int dstX = 0;
        int dstY = 0;
        int srcDir = 0;
        int dstDir = 0;
        DecodeSrcDst(packet.data + moveOffset, srcX, srcY, dstX, dstY, srcDir, dstDir);
        outState.tileX = dstX;
        outState.tileY = dstY;
        outState.srcX = srcX;
        outState.srcY = srcY;
        outState.subCellX = srcDir;
        outState.subCellY = dstDir;
        // The 2009+ walking entry keeps the same tick gap as 0x022C, shifted by the length header.
        outState.moveStartTime = ReadLE32(packet.data + 29);
        outState.hasMovePath = true;
        outState.dir = dstDir;
        outState.hasPosition = true;
        return true;
    }

    if (packet.packetId != receiveProfile.actorMoveModern && packet.packetId != receiveProfile.actorMoveModernFont) {
        return false;
    }

    const bool hasFont = packet.packetId == receiveProfile.actorMoveModernFont;
    const size_t minimumLength = hasFont ? 67 : 65;
    if (packet.packetLength < minimumLength) {
        if (packet.packetId == receiveProfile.actorMoveModern || packet.packetId == receiveProfile.actorMoveModernFont) {
            LogActorPacketSample("short player walking packet", packet);
        }
        return false;
    }

    outState = {};
    outState.packetId = packet.packetId;
    outState.objectType = packet.data[2];
    outState.gid = ReadLE32(packet.data + 3);
    outState.speed = ReadLE16(packet.data + 7);
    outState.bodyState = ReadLE16(packet.data + 9);
    outState.healthState = ReadLE16(packet.data + 11);
    const u32 option = ReadLE32(packet.data + 13);
    const u32 opt3 = ReadLE32(packet.data + 49);
    outState.effectState = static_cast<int>(option);
    outState.showEfst = opt3;
    outState.job = ReadLE16(packet.data + 17);
    outState.hairStyle = ReadLE16(packet.data + 19);
    DecodeFixedActorWeaponLook(outState, packet.data + 21,
        !hasFont || receiveProfile.id == ro::net::PacketVersionId::PacketVer23);
    outState.headBottom = ReadLE16(packet.data + 25);
    outState.headTop = ReadLE16(packet.data + 31);
    outState.headMid = ReadLE16(packet.data + 33);
    outState.hairColor = ReadLE16(packet.data + 35);
    outState.clothColor = ReadLE16(packet.data + 37);
    outState.headDir = ReadLE16(packet.data + 39);
    outState.headType = outState.hairStyle;
    outState.guildId = static_cast<int>(ReadLE32(packet.data + 41));
    outState.emblemVersion = ReadLE16(packet.data + 45);
    outState.manner = static_cast<s16>(ReadLE16(packet.data + 47));
    outState.karma = packet.data[53];
    outState.pkState = packet.data[53];
    outState.sex = packet.data[54];
    outState.xSize = packet.data[61];
    outState.ySize = packet.data[62];
    outState.clevel = ReadLE16(packet.data + 63);
    outState.charfont = hasFont ? ReadLE16(packet.data + 65) : 0;
    outState.hasBodyDirection = false; // POS2 ends in subcell coordinates for both variants.

    int srcX = 0;
    int srcY = 0;
    int dstX = 0;
    int dstY = 0;
    int srcDir = 0;
    int dstDir = 0;
    DecodeSrcDst(packet.data + 55, srcX, srcY, dstX, dstY, srcDir, dstDir);
    outState.tileX = dstX;
    outState.tileY = dstY;
    outState.srcX = srcX;
    outState.srcY = srcY;
    outState.subCellX = srcDir;
    outState.subCellY = dstDir;
    // eAthena clif_set_unit_walking for 0x022C / 0x02EC: gettick() sits between
    // head bottom and head top. POS2 at +55 is the current cell, then the destination.
    outState.moveStartTime = ReadLE32(packet.data + 27);
    outState.hasMovePath = true;
    outState.dir = dstDir;
    outState.hasPosition = true;
    return true;
}

CGameActor* FindActorByServerId(CGameMode& mode, u32 gid)
{
    if (gid == 0) {
        return nullptr;
    }
    CPlayer* const player = mode.m_world ? mode.m_world->m_player : nullptr;
    // The selected server uses the negated account ID in disguise self copies.
    if (player && g_session.m_aid != 0 && gid == (u32{0} - g_session.m_aid)) {
        return player;
    }
    return FindRuntimeActorForVanish(mode, gid);
}

void HandleActorDirection(CGameMode& mode, const PacketView& packet)
{
    if (!packet.data || packet.packetLength < 9) {
        return;
    }

    const u32 gid = ReadLE32(packet.data + 2);
    const u16 headDir = ReadLE16(packet.data + 6);
    const u8 dir = packet.data[8] & 7;

    CGameActor* actor = FindActorByServerId(mode, gid);
    if (!actor) {
        return;
    }
    const bool local = mode.m_world && actor == mode.m_world->m_player;
    const auto applyFacing = [&](CGameActor& target) {
        mode.m_aidList[target.m_gid] = GetTickCount();
        target.m_roty = PacketDirToRotationDegrees(dir);
        if (target.m_isSitting != 0) {
            const int baseAction = target.m_isPc ? 16 : 0;
            target.m_baseAction = baseAction;
            target.m_curAction = baseAction + ((static_cast<int>(dir) + 4) & 7);
            target.m_oldBaseAction = baseAction;
            target.m_oldMotion = target.m_curMotion;
        }
        if (auto* pc = dynamic_cast<CPc*>(&target)) {
            pc->m_headDir = (std::min)(static_cast<int>(headDir), 2);
            if (!pc->m_isMoving && (pc->m_isSitting != 0 || pc->m_baseAction == 0 || pc->m_baseAction == 16)) {
                pc->m_curMotion = pc->m_headDir;
                pc->m_oldMotion = pc->m_headDir;
            }
            pc->InvalidateBillboard();
        }
    };
    applyFacing(*actor);
    if (local) {
        if (auto* disguise = FindLocalPlayerViewDisguise(mode); disguise && disguise != actor) {
            applyFacing(*disguise);
        }
        g_session.SetPlayerPosDir(g_session.m_playerPosX, g_session.m_playerPosY, dir);
    }
}

void HandleCartInfo(CGameMode& mode, const PacketView& packet)
{
    ro::commerce::Receive(mode,packet);
    if (!packet.data || packet.packetLength < 14) {
        return;
    }

    const u16 count = ReadLE16(packet.data + 2);
    const u16 maxCount = ReadLE16(packet.data + 4);
    const u32 weight = ReadLE32(packet.data + 6);
    const u32 maxWeight = ReadLE32(packet.data + 10);
    UpdateKnownLocalCartState(true);
    ApplyPendingLocalCartState(mode);
    DbgLog("[GameMode] cart info count=%u/%u weight=%u/%u\n",
        static_cast<unsigned int>(count),
        static_cast<unsigned int>(maxCount),
        static_cast<unsigned int>(weight),
        static_cast<unsigned int>(maxWeight));
}

void HandleCartOff(CGameMode& mode, const PacketView& packet)
{
    ro::commerce::Receive(mode,packet);
    if (!packet.data || packet.packetLength < 2) {
        return;
    }

    // Local actor option changes own cart presence. ZC_CARTOFF only clears contents.
    InvalidateCartUi();
    DbgLog("[GameMode] cart cleared\n");
}

void HandleEmotion(CGameMode& mode, const PacketView& packet)
{
    // The selected server's emotion enum ends at ET_YUT7. Actor message 21
    // applies the reference sprite fallback for IDs outside the action table.
    constexpr u8 lastServerEmotion = 87;
    if (!packet.data || packet.packetLength < 7 || packet.data[6] > lastServerEmotion) return;
    const u32 gid = ReadLE32(packet.data + 2);
    if (CGameActor* actor = ResolveSkillPacketActor(mode, gid)) {
        actor->SendMsg(actor, 21, packet.data[6], 0, 0);
        if (IsLocalPlayerActor(mode, gid)) mode.m_isReqEmotion = 0;
    }
}

void HandleActorStateChange(CGameMode& mode, const PacketView& packet)
{
    const bool extended = ro::net::IsActiveActorStateChangeExtendedPacket(packet.packetId);
    if (!mode.m_world || !packet.data || packet.packetLength < (extended ? 15u : 13u)) {
        return;
    }
    const u32 gid = ReadLE32(packet.data + 2);
    if (gid == 0) return;

    AttrStateArgs state{};
    state.bodyState = static_cast<s16>(ReadLE16(packet.data + 6));
    state.healthState = static_cast<s16>(ReadLE16(packet.data + 8));
    state.effectState = extended ? static_cast<int>(ReadLE32(packet.data + 10))
        : static_cast<s16>(ReadLE16(packet.data + 10));
    state.pkState = packet.data[extended ? 14 : 12];

    CPlayer* const player = mode.m_world->m_player;
    const u32 aid = g_session.m_aid;
    const bool disguise = player && aid != 0 && gid == (u32{0} - aid);
    const std::array<u32, 5> stateCopy{gid, packet.packetId, static_cast<u32>(state.bodyState),
        static_cast<u32>(state.healthState), static_cast<u32>(state.pkState)};
    const auto expectedCopy = std::exchange(mode.m_expectedDisguiseStateCopy, std::nullopt);
    if (expectedCopy == stateCopy && state.effectState == kEffectStateSpecialHidingMask) {
        return;
    }
    if (disguise) {
        // The next SELF notification uses the real AID with OPTION_INVISIBLE.
        auto expected = stateCopy;
        expected[0] = aid;
        mode.m_expectedDisguiseStateCopy = expected;
    }

    const bool localPlayer = disguise || IsLocalPlayerActor(mode, gid);
    CGameActor* actor = localPlayer ? player : FindActorByServerId(mode, gid);
    if (!actor) actor = mode.m_world->GetGameActorByAID(gid);
    if (!actor) actor = EnsureRuntimeActor(mode, gid);
    if (!actor) {
        return;
    }
    const u32 now = GetTickCount();
    mode.m_aidList[disguise ? aid : gid] = now;
    if (mode.m_mapLoadingStage != CGameMode::MapLoading_None) {
        mode.m_lastActorBootstrapPacketTick = now;
    }

    const int oldEffectState = actor->m_effectState;
    if (localPlayer && (actor->m_healthState != state.healthState || actor->m_bodyState != state.bodyState)) {
        DbgLog("[Status] local body=%d health=0x%04X (previous body=%d health=0x%04X)\n",
            state.bodyState, state.healthState, actor->m_bodyState, actor->m_healthState);
    }
    actor->SendMsg(actor, 43, reinterpret_cast<msgparam_t>(&state), 0, 0);

    constexpr int hidden = kEffectStateHidingMask | kEffectStateBurrowMask | kEffectStateSpecialHidingMask;
    if ((oldEffectState ^ actor->m_effectState) & hidden) {
        if (actor->m_effectState & hidden) {
            actor->m_hasSiegeEmblem = false;
            if (!localPlayer && !IsGravityAid(g_session.m_aid)) {
                actor->RemoveEffectById(kPvpTopRankEffect);
            }
        } else if (g_serviceType != ServiceChina && g_serviceType != ServiceMalaysia
            && g_serviceType != ServiceSingapore) {
            ActivateSiegeEmblem(mode, *actor);
        }
    }

    if (localPlayer) {
        const bool hasCart = IsEffectStatePushCart(state.effectState);
        UpdateKnownLocalCartState(hasCart, state.effectState);
        if (!hasCart) ro::commerce::ClearCartContents();
        InvalidateCartUi();
        ApplyPendingLocalCartState(mode);
    }

    if (localPlayer
        && IsPendingLocalHideSkillRequestActive(timeGetTime())
        && HasEffectStateFlag(actor->m_effectState, g_pendingLocalHideSkillRequest.mask) == g_pendingLocalHideSkillRequest.expectedActive) {
        ClearPendingLocalHideSkillRequest();
    }
}

CGameActor* EnsureRuntimeActor(CGameMode& mode, u32 gid, bool preferPc)
{
    if (IsLocalPlayerActor(mode, gid) && mode.m_world && mode.m_world->m_player) {
        return mode.m_world->m_player;
    }

    const auto it = mode.m_runtimeActors.find(gid);
    if (it != mode.m_runtimeActors.end()) {
        if (preferPc && !dynamic_cast<CPc*>(it->second)) {
            CGameActor* existing = it->second;
            CPc* upgraded = new CPc();
            if (!upgraded) {
                return existing;
            }

            const std::list<CMsgEffect*> preservedMsgEffects = existing->m_msgEffectList;
            CMsgEffect* const preservedBirdEffect = existing->m_birdEffect;
            CMsgEffect* const preservedCartEffect = existing->m_cartEffect;
            CMsgEffect* const preservedLastDamageNumber = existing->m_lastDamageNumberEffect;
            static_cast<CGameActor&>(*upgraded) = *existing;
            upgraded->m_birdEffect = preservedBirdEffect;
            upgraded->m_cartEffect = preservedCartEffect;
            upgraded->m_lastDamageNumberEffect = preservedLastDamageNumber;
            upgraded->m_effectList.clear();
            upgraded->m_beginSpellEffect = nullptr;
            upgraded->m_magicTargetEffect = nullptr;
            upgraded->m_msgEffectList = preservedMsgEffects;
            for (CMsgEffect* effect : upgraded->m_msgEffectList) {
                if (!effect) {
                    continue;
                }

                effect->m_masterActor = upgraded;
                effect->m_removedFromOwner = 0;
                if (effect == upgraded->m_cartEffect) {
                    effect->m_followInitialized = 0;
                    effect->m_followRenderInitialized = 0;
                    effect->m_followLastRenderFrame = 0;
                    effect->m_followRenderTick = 0;
                }
            }
            existing->m_birdEffect = nullptr;
            existing->m_cartEffect = nullptr;
            existing->m_lastDamageNumberEffect = nullptr;
            existing->m_msgEffectList.clear();
            if (mode.m_world) {
                mode.m_world->UnregisterActor(existing);
            }
            existing->UnRegisterPos();
            delete existing;

            it->second = upgraded;
            upgraded->RegisterPos();
            DbgLog("[GameMode] upgraded runtime actor gid=%u to CPc\n", gid);
            return upgraded;
        }
        return it->second;
    }

    CGameActor* actor = preferPc
        ? static_cast<CGameActor*>(new CPc())
        : static_cast<CGameActor*>(new CGameActor());
    if (!actor) {
        return nullptr;
    }

    InitializeRuntimeActorDefaults(actor, gid);
    mode.m_runtimeActors.emplace(gid, actor);
    if (preferPc) {
        DbgLog("[GameMode] created runtime CPc gid=%u\n", gid);
    }
    return actor;
}

void UpdateRuntimeActorPosition(CGameMode& mode, u32 gid, int tileX, int tileY, int srcX, int srcY, std::optional<u32> moveStartTime, int subCellX, int subCellY)
{
    CGameActor* actor = EnsureRuntimeActor(mode, gid);
    if (!actor) {
        return;
    }

    actor->m_isVisible = 1;

    const bool traceRemoteMove = DebugLogEnabled(DebugLogActors) && actor->m_isPc == 0;
    const u32 clientTickNow = traceRemoteMove ? GetTickCount() : 0;
    const u32 serverTickNow = traceRemoteMove ? g_session.GetServerTime() : 0;
    const int prevSrcX = actor->m_moveSrcX;
    const int prevSrcY = actor->m_moveSrcY;
    const int prevDstX = actor->m_moveDestX;
    const int prevDstY = actor->m_moveDestY;
    const u32 prevMoveStart = actor->m_moveStartTime;
    const u32 prevMoveEnd = actor->m_moveEndTime;
    const int prevIsMoving = actor->m_isMoving;
    const vector3d prevPos = actor->m_pos;
    // Ref Zc_Notify_Move only replaces the path. It does not sample the new
    // path onto m_pos, and it does not run ProcessState on the old path after
    // the clock jump. Both of those land as a visible pop on the next packet.
    const bool alreadyPlaced = prevIsMoving != 0
        || actor->m_stateId != 0
        || actor->m_pos.x != 0.0f
        || actor->m_pos.y != 0.0f
        || actor->m_pos.z != 0.0f;

    actor->UnRegisterPos();
    actor->m_moveSrcX = srcX >= 0 ? srcX : actor->m_moveDestX;
    actor->m_moveSrcY = srcY >= 0 ? srcY : actor->m_moveDestY;
    actor->m_moveDestX = tileX;
    actor->m_moveDestY = tileY;
    actor->m_lastTlvertX = tileX;
    actor->m_lastTlvertY = tileY;
    actor->m_path.Reset();

    const float srcWorldX = TileToWorldCoordX(mode.m_world, actor->m_moveSrcX);
    const float srcWorldZ = TileToWorldCoordZ(mode.m_world, actor->m_moveSrcY);
    actor->m_moveStartPos.x = srcWorldX;
    actor->m_moveStartPos.z = srcWorldZ;
    actor->m_moveStartPos.y = ResolveActorHeight(mode.m_world, srcWorldX, srcWorldZ);
    const float worldX = TileToWorldCoordX(mode.m_world, tileX);
    const float worldZ = TileToWorldCoordZ(mode.m_world, tileY);
    actor->m_moveEndPos.x = worldX;
    actor->m_moveEndPos.z = worldZ;
    actor->m_moveEndPos.y = ResolveActorHeight(mode.m_world, worldX, worldZ);
    if (actor->m_moveStartPos.x == 0.0f && actor->m_moveStartPos.y == 0.0f && actor->m_moveStartPos.z == 0.0f) {
        actor->m_moveStartPos = actor->m_moveEndPos;
    }
    // Ref Zc_Notify_Move uses the packet tick as the path start. Falling back
    // to "now" makes a late packet replay the whole walk from the first cell.
    actor->m_moveStartTime = moveStartTime.value_or(g_session.GetServerTime());
    actor->m_moveEndTime = actor->m_moveStartTime;

    if (mode.m_world && mode.m_world->m_attr && actor->m_moveSrcX >= 0 && actor->m_moveSrcY >= 0) {
        g_pathFinder.SetMap(mode.m_world);
        const bool localPlayer = IsLocalPlayerActor(mode, gid);
        if (localPlayer && g_session.m_speed != 0) {
            actor->m_speed = g_session.m_speed;
        }
        const int speed = static_cast<int>(actor->m_speed != 0 ? actor->m_speed : 150u);
        auto buildPath = [&](u32 startTime, int speedFactor) {
            return g_pathFinder.FindPath(startTime,
                actor->m_moveSrcX,
                actor->m_moveSrcY,
                subCellX,
                subCellY,
                tileX,
                tileY,
                speedFactor,
                &actor->m_path)
                && actor->m_path.m_cells.size() >= 2;
        };
        if (buildPath(actor->m_moveStartTime, speed)) {
            actor->m_moveEndTime = actor->m_path.m_cells.back().arrivalTime;
            // Ref CGameActor::FindPath: a path whose last cell is already due
            // is rebuilt from now at 10/13 of the step time, so the actor
            // still walks it instead of being dropped on the destination.
            if (ro::timer::TickDelta(g_session.GetServerTime(), actor->m_moveEndTime) >= 0) {
                actor->m_moveStartTime = g_session.GetServerTime();
                const int catchupSpeed = 10 * speed / 13;
                if (buildPath(actor->m_moveStartTime, catchupSpeed > 0 ? catchupSpeed : speed)) {
                    actor->m_moveEndTime = actor->m_path.m_cells.back().arrivalTime;
                }
            }
        }
    }

    actor->m_isMoving = ro::timer::TickDelta(actor->m_moveEndTime, actor->m_moveStartTime) > 0
        && actor->m_path.m_cells.size() >= 2;
    if (!alreadyPlaced) {
        // Ref move-entry (SendMsg 6) places a brand new actor on the start
        // sub-cell, which the server filled with the cell it is on right now.
        // Placing it on the destination is the enter-screen snap.
        int placeX = actor->m_moveSrcX;
        int placeY = actor->m_moveSrcY;
        int placeSubX = subCellX;
        int placeSubY = subCellY;
        if (srcX < 0 || srcY < 0) {
            placeX = tileX;
            placeY = tileY;
            placeSubX = 8;
            placeSubY = 8;
        }
        float placedX = TileToWorldCoordX(mode.m_world, placeX);
        float placedZ = TileToWorldCoordZ(mode.m_world, placeY);
        if (mode.m_world && mode.m_world->m_attr && mode.m_world->m_attr->m_zoom > 0) {
            const float zoom = static_cast<float>(mode.m_world->m_attr->m_zoom);
            placedX += zoom * 0.0625f * static_cast<float>(placeSubX - 8);
            placedZ += zoom * 0.0625f * static_cast<float>(placeSubY - 8);
        }
        actor->m_pos.x = placedX;
        actor->m_pos.z = placedZ;
        actor->m_pos.y = ResolveActorHeight(mode.m_world, placedX, placedZ);
    }
    if (actor->m_isMoving) {
        actor->m_isSitting = 0;
        actor->m_pathStartCell = 0;
        // The integration baseline is this server time. Folding a clock jump
        // into the first step is what makes a new or replaced path sprint.
        actor->m_lastServerTime = g_session.GetServerTime();
        if (actor->m_stateId != 1) {
            actor->SetState(1);
        }
    } else {
        // A failed or same-cell path must not pull the actor to the destination.
        // The server sends a stop when the walk is cancelled; snapping here is
        // the loot-sprint / rubber-band.
        actor->m_path.Reset();
        actor->m_moveEndTime = actor->m_moveStartTime;
        if (actor->m_stateId == 1) {
            actor->SetState(0);
        }
    }
    actor->RegisterPos();

    if (traceRemoteMove) {
        RemoteMoveApplyTrace& trace = g_remoteMoveApplyTraceByGid[gid];
        const u32 clientDelta = trace.lastClientTick != 0 ? (clientTickNow - trace.lastClientTick) : 0;
        const u32 serverDelta = trace.lastServerTick != 0 ? (serverTickNow - trace.lastServerTick) : 0;
        DbgLog("[ActorMove] apply gid=%u pktSrc=%d,%d pktDst=%d,%d prevSrc=%d,%d prevDst=%d,%d prevMove=[%u..%u] prevMoving=%d prevPos=(%.2f,%.2f) serverNow=%u serverDelta=%u clientDelta=%u newMove=[%u..%u] newMoving=%d pathCells=%zu newPos=(%.2f,%.2f)\n",
            gid,
            srcX,
            srcY,
            tileX,
            tileY,
            prevSrcX,
            prevSrcY,
            prevDstX,
            prevDstY,
            static_cast<unsigned int>(prevMoveStart),
            static_cast<unsigned int>(prevMoveEnd),
            prevIsMoving,
            prevPos.x,
            prevPos.z,
            static_cast<unsigned int>(serverTickNow),
            static_cast<unsigned int>(serverDelta),
            static_cast<unsigned int>(clientDelta),
            static_cast<unsigned int>(actor->m_moveStartTime),
            static_cast<unsigned int>(actor->m_moveEndTime),
            actor->m_isMoving,
            actor->m_path.m_cells.size(),
            actor->m_pos.x,
            actor->m_pos.z);
        trace.lastClientTick = clientTickNow;
        trace.lastServerTick = serverTickNow;
    }
    actor->ReapplyConcealmentVisibility();
}

void ApplyRuntimeActorFixPosition(CGameMode& mode, u32 gid, int tileX, int tileY)
{
    CGameActor* actor = EnsureRuntimeActor(mode, gid);
    if (!actor) {
        return;
    }

    actor->m_isVisible = 1;
    SnapRuntimeActorPosition(mode, *actor, tileX, tileY, true);
}

void SnapRuntimeActorPosition(CGameMode& mode, CGameActor& actor, int tileX, int tileY, bool resetAction)
{
    if (mode.m_world) {
        mode.m_world->m_rootNode.RemoveActor(&actor);
    }
    actor.UnRegisterPos();
    actor.m_moveSrcX = tileX;
    actor.m_moveSrcY = tileY;
    actor.m_moveDestX = tileX;
    actor.m_moveDestY = tileY;
    actor.m_lastTlvertX = tileX;
    actor.m_lastTlvertY = tileY;
    actor.m_path.Reset();
    actor.m_pathStartCell = -1;

    const float worldX = TileToWorldCoordX(mode.m_world, tileX);
    const float worldZ = TileToWorldCoordZ(mode.m_world, tileY);
    actor.m_moveStartPos.x = worldX;
    actor.m_moveStartPos.z = worldZ;
    actor.m_moveStartPos.y = ResolveActorHeight(mode.m_world, worldX, worldZ);
    actor.m_moveEndPos = actor.m_moveStartPos;
    actor.m_moveStartTime = g_session.GetServerTime();
    actor.m_moveEndTime = actor.m_moveStartTime;
    actor.m_isMoving = 0;
    actor.m_pos = actor.m_moveEndPos;
    if (resetAction) {
        actor.SetState(0);
    }
    actor.RegisterPos();
    actor.ReapplyConcealmentVisibility();
}

void RemoveRuntimeActor(CGameMode& mode, u32 gid)
{
    if (gid && mode.m_lastNaid == gid) {
        const auto* actor = FindRuntimeActorForVanish(mode, gid);
        // Tomb messages do not start a server script. Their only owner is the visible tomb.
        if (actor && actor->m_job == kMvpTombJob) {
            g_windowMgr.CloseNpcDialogWindows();
            mode.ReleaseNpcConversationLock();
            mode.m_lastNaid = 0;
        }
    }
    if (auto* input = g_windowMgr.m_npcInputWnd; gid != 0 && input && input->m_show
        && input->GetInputMode() == UINpcInputWnd::InputMode::String && input->GetNpcId() == gid) {
        input->HideInput();
        if (mode.m_lastNaid == gid) {
            mode.ReleaseNpcConversationLock();
            mode.m_lastNaid = 0;
        }
    }
    RetirePacketBladeStopActor(mode, gid);
    g_session.RemoveForceAnimEndTick(gid);
    mode.m_actorPosList.erase(gid);
    mode.m_aidList.erase(gid);
    mode.m_actorNameList.erase(gid);
    mode.m_actorNameReqTimer.erase(gid);
    mode.m_actorNameListByGID.erase(gid);
    mode.m_actorNameByGIDReqTimer.erase(gid);

    if (mode.m_lastPcGid == gid) {
        mode.m_lastPcGid = 0;
    }
    if (mode.m_selectedPcTargetGid == gid) {
        mode.m_selectedPcTargetGid = 0;
    }
    if (mode.m_lastMonGid == gid) {
        mode.m_lastMonGid = 0;
    }
    if (mode.m_lastLockOnMonGid == gid) {
        mode.m_lastLockOnMonGid = 0;
    }
    if (mode.m_attackChaseTargetGid == gid) {
        mode.m_attackChaseTargetGid = 0;
    }
    RetireActorTarget(mode, gid);

    const auto it = mode.m_runtimeActors.find(gid);
    if (it == mode.m_runtimeActors.end()) {
        return;
    }

    if (mode.m_world && mode.m_world->m_player == it->second) {
        mode.m_world->m_player = nullptr;
    }

    if (it->second) {
        CGameActor* actor = it->second;
        // The actor owns the native controller and its pending orders.
        if (gid == g_session.m_homunGID) g_session.m_homunTarget = {};
        if (gid == g_session.m_merGID) g_session.m_merTarget = {};
        if (mode.m_world) {
            mode.m_world->NotifyActorDeleted(actor);
            mode.m_world->UnregisterActor(actor);
        }
        actor->UnRegisterPos();
        mode.m_deferredActorDeletes.push_back(actor);
    }
    mode.m_runtimeActors.erase(it);
}

ChatEntry BuildChatEntry(const std::string& text, u32 color, u8 channel)
{
    ChatEntry entry{};
    entry.color = color & 0x00FFFFFFu;
    entry.channel = channel;
    entry.text = text;
    return entry;
}

std::string ExtractActorSpeechBubbleText(const std::string& chatText)
{
    if (chatText.empty()) {
        return {};
    }

    const size_t separator = chatText.find(" : ");
    if (separator == std::string::npos) {
        return chatText;
    }

    const size_t bodyOffset = separator + 3;
    if (bodyOffset >= chatText.size()) {
        return chatText;
    }

    return chatText.substr(bodyOffset);
}

u32 ComputeActorChatBubbleUntilTick(const std::string& chatText, u32 now)
{
    const u32 bubbleLengthMs = kActorChatBubbleBaseLifetimeMs
        + static_cast<u32>(chatText.size()) * kActorChatBubblePerCharLifetimeMs;
    const u32 clampedLengthMs = (std::min)(kActorChatBubbleMaxLifetimeMs,
        (std::max)(kActorChatBubbleMinLifetimeMs, bubbleLengthMs));
    return now + clampedLengthMs;
}

CGameActor* ResolveChatSpeakerActor(CGameMode& mode, u32 actorId)
{
    if (actorId == 0) {
        return nullptr;
    }

    if (mode.m_world && mode.m_world->m_player) {
        CGameActor* const player = mode.m_world->m_player;
        if (actorId == player->m_gid || ro::session::IsLocalMapActor(actorId)) {
            return player;
        }
    }

    const auto directIt = mode.m_runtimeActors.find(actorId);
    if (directIt != mode.m_runtimeActors.end() && directIt->second) {
        return directIt->second;
    }

    return nullptr;
}

void ApplyActorChatBubble(CGameActor* actor, const std::string& chatText)
{
    if (!actor) {
        return;
    }

    const std::string bubbleText = ExtractActorSpeechBubbleText(chatText);
    if (bubbleText.empty()) {
        actor->ClearChatBubbleText();
        return;
    }

    const u32 now = GetTickCount();
    actor->SetChatBubbleText(bubbleText, now + kSourceActorChatBubbleLifetimeMs);
}

void ApplyActorChatBubble(CGameMode& mode, u32 actorId, const std::string& chatText)
{
    ApplyActorChatBubble(ResolveChatSpeakerActor(mode, actorId), chatText);
}

void TryMonsterAttackSpeech(CGameMode& mode, CGameActor& actor, u32 targetGid, int action)
{
    if (actor.m_stateId != 0 || actor.m_targetGid == targetGid || action == 2 || action == 3) return;

    const std::string speech = g_session.GetMonsterAttackSpeech(actor.m_job);
    if (speech.empty()) return;

    const auto name = mode.m_actorNameList.find(actor.m_gid);
    if (name == mode.m_actorNameList.end()) {
        SendActorNameRequestIfNeeded(mode, actor.m_gid);
        return;
    }
    if (name->second.name.empty()) return;

    const std::string text = name->second.name + " : " + speech;
    actor.SetChatBubbleText(text, ComputeActorChatBubbleUntilTick(text, GetTickCount()));
    if (g_session.m_isNoTalkMsg != 1 && g_session.m_isNoTalkMsg2 != 1) {
        RecordChat(mode, text, 0x00fafafau, kChatChannelNormal,
            {ro::chat::NoticeRoute::Normal, ro::chat::NoticeType::Chat, {}});
    }
}

void HandlePetAction(CGameMode& mode, const PacketView& packet)
{
    if (!packet.data || packet.packetLength != 10 || !mode.m_world) {
        return;
    }
    const u32 actorId = ReadLE32(packet.data + 2);
    auto* actor = mode.m_world->GetGameActorByAID(actorId);
    if (!actor) {
        return;
    }
    const int action = ReadCompanionI32(packet.data + 6);
    if (action < 50000) {
        actor->SendMsg(nullptr, 21, action, 0, 0);
        return;
    }

    const int code = action - (action >= 90000 ? 90000 : 50000);
    const int job = 1000 + code / 100 % 1000;
    const std::string speech = g_session.GetPetSpeech(job, code % 10, code / 10 % 10);
    if (speech.empty()) {
        return;
    }
    const auto cached = mode.m_actorNameListByGID.find(actorId);
    std::string name = cached != mode.m_actorNameListByGID.end() ? cached->second.name : std::string{};
    if (name.empty() && actorId == g_session.m_petStatus.actorId) {
        name = g_session.m_petStatus.name;
    }
    if (name.empty()) {
        SendActorNameRequestIfNeeded(mode, actorId);
        return;
    }
    actor->SetChatBubbleText(speech, ComputeActorChatBubbleUntilTick(speech, GetTickCount()));
    if (g_session.m_isNoTalkMsg != 1 && g_session.m_isNoTalkMsg2 != 1) {
        RecordChat(mode, name + " : " + speech, 0x00fafafau, kChatChannelNormal,
            {ro::chat::NoticeRoute::Normal, ro::chat::NoticeType::Chat, {}});
    }
}

void PropagateChatToUi(const ChatEntry& entry, const ro::chat::NoticeSource& source)
{
    if (entry.text.empty()) {
        return;
    }

    if (source.route == ro::chat::NoticeRoute::Unspecified)
        g_windowMgr.PushChatEvent(entry.text.c_str(), entry.color, entry.channel, GetTickCount());
    else g_windowMgr.PushSourceChatEvent(entry.text.c_str(), entry.color, entry.channel, source.route, source.type,
        source.talker.c_str(), GetTickCount());
}

void RecordChat(CGameMode& mode, const std::string& text, u32 color, u8 channel, ro::chat::NoticeSource source)
{
    if (text.empty()) {
        return;
    }

    const ChatEntry entry = BuildChatEntry(text, color, channel);
    PropagateChatToUi(entry, source);

    if (mode.m_lastChat == entry.text) {
        ++mode.m_sameChatRepeatCnt;
    } else {
        mode.m_sameChatRepeatCnt = 0;
    }
    mode.m_lastChat = entry.text;

    int slot = 0;
    if (mode.m_recordChatNum < 11) {
        slot = mode.m_recordChatNum;
        ++mode.m_recordChatNum;
    } else {
        for (int i = 1; i < 11; ++i) {
            mode.m_recordChat[i - 1] = mode.m_recordChat[i];
            mode.m_recordChatTime[i - 1] = mode.m_recordChatTime[i];
        }
        slot = 10;
    }

    mode.m_recordChat[slot] = entry.text;
    mode.m_recordChatTime[slot] = GetTickCount();
}

std::string DecodeNamedChatText(std::string text);

// Guild notifications in the Ref/2008 protocol. Position removal is (-1,-1).
void HandleGuildNotification(CGameMode& mode,const PacketView& packet){
    if(!packet.data)return;
    const auto* p=packet.data;const auto n=packet.packetLength;const auto op=packet.packetId;
    if(op==0x1eb){
        if(n<10)return;const u32 aid=ReadLE32(p+2);const int x=static_cast<s16>(ReadLE16(p+6)),y=static_cast<s16>(ReadLE16(p+8));
        if(aid==g_session.m_aid)return;
        if(x<0||y<0)mode.m_guildPosList.erase(aid);else mode.m_guildPosList[aid]={x,y,0x0080FF80u};return;
    }
    if(op==0x17f){
        if(n>=5 && !g_session.m_isNoTalkMsg2) {
            auto text = ExtractPacketString(packet, 4);
            // Original forces the final payload byte to NUL, including unterminated input.
            if (text.size() == n - 4 && !text.empty()) text.pop_back();
            text = DecodeNamedChatText(std::move(text));
            RecordChat(mode, text, ro::chat::ColorRefToUiRgb(11861940u), kChatChannelGuild,
                {ro::chat::NoticeRoute::Normal, ro::chat::NoticeType::Guild, {}});
            if (!text.empty()) mode.WriteSourceChat(text);
        }
        return;
    }
    if (op == 0x0171) {
        if (n != 30 || !g_session.m_localGuild.guildId) return;
        const u32 inviter = ReadLE32(p + 2);
        auto guildName = ExtractFixedPacketString(packet, 6, 24);
        if (!inviter || guildName.empty()) return;
        auto& state = ro::commerce::state;
        state.promptKind = "alliance";
        state.promptId = inviter;
        state.promptChar = 0;
        state.promptName = std::move(guildName);
        return;
    }
}

#include "ChatRoomPacketHandlers.inc"

void HandleGmKickAck(CGameMode& mode, const PacketView& packet)
{
    if (!packet.data || packet.packetLength != 3) return;
    const bool success = packet.data[2] != 0;
    ro::UiMessageStrings strings;
    strings.Load();
    RecordChat(mode, success ? strings.Get(151, "The character was disconnected.")
        : strings.Get(152, "Failed to disconnect the character."),
        ro::chat::ColorRefToUiRgb(13055), kChatChannelSystem,
        {ro::chat::NoticeRoute::Normal, ro::chat::NoticeType::None, {}});
}

void HandleGmAccountNameReply(CGameMode& mode, const PacketView& packet)
{
    if (!packet.data || packet.packetLength != 30) return;
    mode.ApplyGmAccountNameReply(ReadLE32(packet.data + 2), ExtractFixedPacketString(packet, 6, 24));
}

void HandleMannerNotice(CGameMode& mode, const PacketView& packet)
{
    if (!packet.data) return;
    const ro::chat::NoticeSource transcript{ro::chat::NoticeRoute::Normal, ro::chat::NoticeType::None, {}};
    if (packet.packetId == 0x014B) {
        if (packet.packetLength != 27 || packet.data[2] != 0) return;
        const auto name = ExtractFixedPacketString(packet, 3, 24);
        if (!name.empty()) RecordChat(mode, "You got a good point from " + name + ".", 0x0000ffff, kChatChannelSystem, transcript);
        return;
    }

    if (packet.packetLength != 6) return;
    switch (ReadLE32(packet.data + 2)) {
    case 0: {
        ro::UiMessageStrings strings;
        strings.Load();
        RecordChat(mode, strings.Get(854, "A manner point has been successfully aligned."), 0x0000ffff, kChatChannelSystem, transcript);
        break;
    }
    case 3:
        RecordChat(mode, "Chat Block has been applied by GM due to your ill-mannerous action.", 0x00ffff00, kChatChannelSystem, transcript);
        break;
    case 4:
        RecordChat(mode, "Automated Chat Block has been applied due to Anti-Spam System.", 0x00ffff00, kChatChannelSystem, transcript);
        break;
    }
}

void HandleUserParameterChange(CGameMode& mode, const PacketView& packet)
{
    constexpr u16 mannerParameter = 4;
    if (!mode.m_world || !packet.data || packet.packetLength != 12 || ReadLE16(packet.data + 6) != mannerParameter) return;
    const auto aid = ReadLE32(packet.data + 2);
    if (!aid) return;
    const auto honor = static_cast<s32>(ReadLE32(packet.data + 8));
    auto* actor = aid == g_session.m_aid ? mode.m_world->m_player : mode.m_world->GetGameActorByAID(aid);
    if (auto* pc = dynamic_cast<CPc*>(actor)) pc->m_honor = honor;
    else if (auto* granny = dynamic_cast<CGrannyPc*>(actor)) granny->m_honor = honor;
}

void HandleNpcChat(CGameMode& mode, const PacketView& packet)
{
    // Ref: Zc_Npc_Chat (0x02C1) / rAthena ZC_NPC_CHAT
    // Layout: <len>.W <id>.L <color>.L <message>.?B
    if (!packet.data || packet.packetLength < 13 || ReadLE16(packet.data + 2) != packet.packetLength) {
        return;
    }

    const u32 actorId = ReadLE32(packet.data + 4);
    if (std::find(g_session.m_exAidList.begin(), g_session.m_exAidList.end(), actorId)
        != g_session.m_exAidList.end()) {
        return;
    }

    const u32 colorRef = ReadLE32(packet.data + 8);
    const std::string text = ExtractPacketString(packet, 12);
    if (text.empty()) {
        return;
    }

    // Match Ref UIWindowMgr::SendMsg(..., 1, chatMsg, color, 0, 0).
    RecordChat(mode, text, ro::chat::ColorRefToUiRgb(colorRef), kChatChannelSystem,
        {ro::chat::NoticeRoute::Normal, ro::chat::NoticeType::None, {}});
    if (mode.m_world && actorId) {
        auto* speaker = actorId == g_session.m_aid ? mode.m_world->m_player : mode.m_world->GetGameActorByAID(actorId);
        ApplyActorChatBubble(speaker, text);
    }
    if (g_session.m_isSaveChat) {
        mode.WriteSourceChat(text);
    }
}

void HandleShowScript(CGameMode& mode, const PacketView& packet)
{
    constexpr size_t textOffset = 8;
    constexpr size_t maxFrameBytes = 256; // Selected clif_showscript buffer.
    if (!mode.m_world || !packet.data || packet.packetLength <= textOffset
        || packet.packetLength > maxFrameBytes || ReadLE16(packet.data + 2) != packet.packetLength
        || packet.data[packet.packetLength - 1] != 0) {
        return;
    }

    const u32 actorId = ReadLE32(packet.data + 4);
    if (!actorId) return;
    auto* actor = mode.m_world->GetGameActorByAID(actorId);
    if (!actor && actorId == g_session.m_aid) actor = mode.m_world->m_player;
    if (!actor) return;

    const std::string text = ExtractPacketString(packet, textOffset);
    if (!text.empty()) {
        actor->SetChatBubbleText(text, ComputeActorChatBubbleUntilTick(text, GetTickCount()));
    }
}

std::string DecodeTaggedChatText(std::string text, size_t marker)
{
    if (!g_multiLang) return text;
    if (text.size() <= marker + 3 || text[marker] != '|') return text;

    unsigned charset = 0;
    const char* digits = text.data() + marker + 1;
    const auto parsed = std::from_chars(digits, digits + 2, charset, 16);
    if (parsed.ec != std::errc{} || parsed.ptr != digits + 2) return text;
    const auto decoded = ro::DecodeSourceText(std::string_view(text).substr(marker + 3),
        ro::chat::SourceCodePageForCharset(charset));
    if (decoded) text.replace(marker, std::string::npos, *decoded);
    return text;
}

std::string DecodeNamedChatText(std::string text)
{
    const size_t separator = text.find(" : ");
    if (separator == std::string::npos) return text;
    return DecodeTaggedChatText(std::move(text), separator + 3);
}

void HandleNotifyChat(CGameMode& mode, const PacketView& packet)
{
    // Ref: Zc_Notify_Chat (0x008D)
    if (!packet.data || packet.packetLength < 8) {
        return;
    }

    const u32 aid = ReadLE32(packet.data + 4);
    mode.m_aidList[aid] = GetTickCount();
    if (std::find(g_session.m_exAidList.begin(), g_session.m_exAidList.end(), aid) != g_session.m_exAidList.end()) return;
    const auto text = DecodeNamedChatText(ExtractPacketString(packet, 8));
    if (text.empty()) return;
    if (g_windowMgr.m_chatRoomWnd) {
        mode.m_lastChat = text;
        g_windowMgr.SendMsg(5, reinterpret_cast<msgparam_t>(text.c_str()), 2236962);
    } else {
        if (IsNameYellow(aid)) {
            const u32 colorRef = g_serviceType == ServiceThai ? 16776960u
                : g_serviceType == ServiceGermany ? 1936895u : 0x0000ffffu;
            RecordChat(mode, text, ro::chat::ColorRefToUiRgb(colorRef), kChatChannelNormal,
                {ro::chat::NoticeRoute::Normal, ro::chat::NoticeType::Chat, {}});
        } else if (const u32 colorRef = GetSpecificNameColorRef(aid)) {
            RecordChat(mode, text, ro::chat::ColorRefToUiRgb(colorRef), kChatChannelNormal,
                {ro::chat::NoticeRoute::Normal, ro::chat::NoticeType::None, {}});
        } else if (g_session.m_isNoTalkMsg != 1 && g_session.m_isNoTalkMsg2 != 1) {
            RecordChat(mode, text, 0x00ffffffu, kChatChannelNormal,
                {ro::chat::NoticeRoute::Normal, ro::chat::NoticeType::Chat, {}});
        }
        ApplyActorChatBubble(mode, aid, text);
    }
    mode.WriteSourceChat(text);
}

void HandleNotifyPlayerChat(CGameMode& mode, const PacketView& packet)
{
    // Ref: Zc_Notify_Playerchat (0x008E)
    if (!packet.data || packet.packetLength < 5) {
        return;
    }

    const auto text = DecodeNamedChatText(ExtractPacketString(packet, 4));
    if (text.empty()) return;
    if (g_windowMgr.m_chatRoomWnd) {
        mode.m_lastChat = text;
        g_windowMgr.SendMsg(5, reinterpret_cast<msgparam_t>(text.c_str()), 30720);
    } else {
        RecordChat(mode, text, 0x0000ff00u, kChatChannelPlayer,
            {ro::chat::NoticeRoute::Normal, ro::chat::NoticeType::Chat, {}});
        ApplyActorChatBubble(mode, g_session.m_aid, text);
    }
    mode.WriteSourceChat(text);
}

void HandleWhisper(CGameMode& mode, const PacketView& packet)
{
    constexpr int kNameOffset = 4;
    constexpr int kNameSize = 24;
    constexpr int kTextOffset = kNameOffset + kNameSize;
    if (!packet.data || packet.packetLength <= kTextOffset
        || ReadLE16(packet.data + 2) != packet.packetLength) return;
    const auto* body = reinterpret_cast<const char*>(packet.data + kTextOffset);
    const auto* terminator = reinterpret_cast<const char*>(packet.data + packet.packetLength - 1);
    if (*terminator != '\0' || std::find(body, terminator, '\0') != terminator) return;
    const auto name = ExtractFixedPacketString(packet, kNameOffset, kNameSize);
    if (name.empty()) return;
    if(g_session.IsExName(name.c_str()))return;
    const auto displayName = ro::DecodeSourceName(name);
    const auto text = DecodeTaggedChatText(
        std::string(body, (std::min)(packet.packetLength - kTextOffset - 1, 255)), 0);
    const bool delivered=g_windowMgr.AddWhisperChatToWhisperWnd(name,displayName+" : "+text,0x222222);
    if(!delivered){
        const bool friendName=g_session.IsFriendName(name.c_str()),guild=g_session.IsGuildMember(name.c_str());
        if(!friendName && !guild){
            const int warning=g_session.IsCheatName(name.c_str())?917:g_session.IsCheatGuildName(name.c_str())?919:0;
            if(warning){ro::UiMessageStrings table;table.Load();const auto message=table.Get(warning,"Check the sender's identity.");
                g_windowMgr.SendMsg(1,reinterpret_cast<msgparam_t>(message.c_str()),65535);
                g_windowMgr.SendMsg(20,reinterpret_cast<msgparam_t>(message.c_str()),65535);}
        }
        if(name!=g_session.GetPlayerName()){
            const auto message=std::string(friendName?"[ Friend ":guild?"[ Member ":"( From ")+displayName+(friendName || guild?" ] : ":" ) : ")+text;
            g_windowMgr.SendMsg(3,0,0);
            RecordChat(mode,message,0xffff00,kChatChannelWhisper,{ro::chat::NoticeRoute::Normal,ro::chat::NoticeType::Whisper,name});
            g_windowMgr.AddWhisperCharName(name);mode.WriteSourceChat(message);
        }
    }
    // Prefix comparison suppresses auto-reply loops; an empty prefix suppresses
    // every reply. Incoming text must never replace pending outgoing metadata.
    if(g_session.m_onAutoMSG){ro::UiMessageStrings table;table.Load();const auto prefix=table.Get(941,"[Auto] ");
        if(text.compare(0,prefix.size(),prefix)!=0)mode.SendSourceWhisper(name,prefix+g_session.m_strAutoMSG);}
}

void HandleNotifyChatParty(CGameMode& mode, const PacketView& packet)
{
    constexpr u16 headerSize = 8;
    constexpr u16 maxMessageSize = 256;
    if (!packet.data || packet.packetLength <= headerSize
        || packet.packetLength > headerSize + maxMessageSize
        || ReadLE16(packet.data + 2) != packet.packetLength) {
        return;
    }

    const u32 aid = ReadLE32(packet.data + 4);
    const auto msg = DecodeNamedChatText(ExtractPacketString(packet, headerSize));
    if (aid == 0 || msg.empty()) {
        return;
    }
    mode.m_aidList[aid] = GetTickCount();
    const bool self = aid == g_session.m_aid;
    if (!self) g_windowMgr.SendMsg(3, 0, 0);
    RecordChat(mode, msg, ro::chat::ColorRefToUiRgb(self ? 51455u : 13158655u), kChatChannelParty,
        {ro::chat::NoticeRoute::Normal, ro::chat::NoticeType::Party, {}});
    ApplyActorChatBubble(mode, aid, msg);
    mode.WriteSourceChat(msg);
}

std::string ExtractFixedPacketString(const u8* data, size_t length)
{
    if (!data || length == 0) {
        return {};
    }

    std::string value(reinterpret_cast<const char*>(data), length);
    const size_t nulPos = value.find('\0');
    if (nulPos != std::string::npos) {
        value.resize(nulPos);
    }
    return value;
}

using NoticeArguments = std::initializer_list<std::pair<char, std::string_view>>;

std::optional<std::string> FormatLocalizedNotice(std::string_view format, NoticeArguments arguments)
{
    std::string message;
    auto argument = arguments.begin();
    for (size_t i = 0; i < format.size(); ++i) {
        if (format[i] != '%') {
            message += format[i];
            continue;
        }
        if (++i == format.size()) {
            return std::nullopt;
        }
        const bool paddedDecimal = format.substr(i, 3) == "02d";
        if (paddedDecimal) i += 2;
        const char type = format[i];
        if (type == '%') {
            message += '%';
        } else if (argument != arguments.end()
            && (type == argument->first || (type == 'u' && argument->first == 'd'))) {
            if (paddedDecimal && argument->second.size() == 1 && argument->second.front() >= '0'
                && argument->second.front() <= '9') message += '0';
            message += argument->second;
            ++argument;
        } else {
            return std::nullopt;
        }
    }
    if (argument != arguments.end() || message.empty()) {
        return std::nullopt;
    }
    return message;
}

void ShowEquipmentNotice(const ro::UiMessageStrings& strings, unsigned id, const char* fallback,
    NoticeArguments arguments, u32 color, ro::chat::NoticeType type)
{
    const auto message = FormatLocalizedNotice(strings.Get(id, fallback), arguments);
    if (!message) return;
    if (type == ro::chat::NoticeType::DamagedEquipment) g_windowMgr.SendMsg(3, 0, 0);
    g_windowMgr.SendMsg(1, reinterpret_cast<msgparam_t>(message->c_str()), color, static_cast<msgparam_t>(type));
}

void HandleBindOnEquip(CGameMode&, const PacketView& packet)
{
    if (!packet.data || packet.packetLength != 4) return;
    const u16 index = ReadLE16(packet.data + 2);
    const auto* item = index ? g_session.GetInventoryItemByIndex(index) : nullptr;
    if (!item || !item->GetItemId()) return;

    ro::UiMessageStrings strings;
    strings.Load();
    const auto name = item->GetItemName();
    ShowEquipmentNotice(strings, 1328, "%s has been bound to you.", {{'s', name}},
        0x006effffu, ro::chat::NoticeType::None);
}

void HandlePartyItemPickup(CGameMode&, const PacketView& packet)
{
    if (!packet.data || packet.packetLength != 22) return;
    const u32 aid = ReadLE32(packet.data + 2);
    const u16 itemId = ReadLE16(packet.data + 6);
    if (!aid || aid == g_session.m_aid || !itemId) return;

    const auto& party = g_session.GetPartyList();
    const auto picker = std::find_if(party.begin(), party.end(), [aid](const FRIEND_INFO& member) {
        return member.isValid && member.AID == aid;
    });
    if (picker == party.end()) return;

    ITEM_INFO item{};
    item.SetItemId(itemId);
    item.m_isIdentified = packet.data[8];
    item.m_isDamaged = packet.data[9];
    item.m_refiningLevel = packet.data[10];
    for (int i = 0; i < 4; ++i) item.m_slot[i] = ReadLE16(packet.data + 11 + i * 2);
    item.m_location = ReadLE16(packet.data + 19);
    item.m_itemType = packet.data[21];

    constexpr const char* fallback = "%s picked up %s.";
    const auto itemName = item.GetItemName();
    const NoticeArguments arguments{{'s', picker->characterName}, {'s', itemName}};
    ro::UiMessageStrings strings;
    strings.Load();
    auto text = FormatLocalizedNotice(strings.Get(1276, fallback), arguments);
    if (!text) text = FormatLocalizedNotice(fallback, arguments);
    if (text) {
        g_windowMgr.SendMsg(1, reinterpret_cast<msgparam_t>(text->c_str()), 0x00ffff00u,
            static_cast<msgparam_t>(ro::chat::NoticeType::PartyItem));
    }
}

void HandleDamagedEquipment(CGameMode&, const PacketView& packet)
{
    if (!packet.data || packet.packetLength != 8) return;
    const u16 location = ReadLE16(packet.data + 2);
    const u32 aid = ReadLE32(packet.data + 4);
    if (!location || !aid) return;

    ro::UiMessageStrings strings;
    if (aid == g_session.m_aid) {
        // The reference uses the first set legacy equipment slot, or the ammo slot.
        const u32 legacySlots = location & 0x03ffu;
        const u32 slot = location == 0x8000u ? location : legacySlots & (0u - legacySlots);
        if (!slot) return;
        const auto& inventory = g_session.GetInventoryItems();
        const auto item = std::find_if(inventory.begin(), inventory.end(), [&](const ITEM_INFO& row) {
            return row.GetItemId() && (static_cast<u32>(row.m_wearLocation) & slot);
        });
        if (item == inventory.end()) return;
        strings.Load();
        const auto name = item->GetItemName();
        ShowEquipmentNotice(strings, 1300, "Your %s was damaged.", {{'s', name}},
            0x000000ffu, ro::chat::NoticeType::DamagedEquipment);
        return;
    }

    const auto* member = g_session.FindPartyMemberByAid(aid);
    if (!member || !member->isValid || member->characterName.empty()) return;
    const bool weapon = location == 2 || location == 32;
    if (!weapon && location != 16) return;
    strings.Load();
    const auto part = weapon ? strings.Get(1302, "weapon") : strings.Get(1303, "armor");
    ShowEquipmentNotice(strings, 1301, "%s's %s was damaged.", {{'s', member->characterName}, {'s', part}},
        0x000000ffu, ro::chat::NoticeType::DamagedEquipment);
}

void HandleLocalizedValueNotice(CGameMode& mode, const PacketView& packet)
{
    if (!packet.data || packet.packetLength != 8) return;
    const u16 id = ReadLE16(packet.data + 2);
    const auto value = std::to_string(static_cast<s32>(ReadLE32(packet.data + 4)));
    ro::UiMessageStrings strings;
    strings.Load();
    const NoticeArguments args{{'d', value}};
    auto notice = FormatLocalizedNotice(strings.Get(id, ""), args);
    if (!notice && id == 1862) {
        notice = FormatLocalizedNotice("%d seconds left until you can use this item.", args);
    }
    if (!notice) return;
    g_windowMgr.SendMsg(3, 0, 0);
    RecordChat(mode, *notice, 0x00ffffffu, kChatChannelSystem,
        {ro::chat::NoticeRoute::NormalAndCommand, ro::chat::NoticeType::None, {}});
}

void ShowLocalizedStarNotice(CGameMode& mode, unsigned id, const std::string& fallback,
    NoticeArguments arguments)
{
    ro::UiMessageStrings strings;
    strings.Load();
    if (const auto localized = strings.Find(id)) {
        if (const auto message = FormatLocalizedNotice(*localized, arguments)) {
            mode.ShowStarSkillNotice(*message, timeGetTime());
            return;
        }
    }
    if (const auto message = FormatLocalizedNotice(fallback, arguments)) {
        mode.ShowStarSkillNotice(*message, timeGetTime());
    }
}

void HandleShowDigit(CGameMode&, const PacketView& packet)
{
    if (!packet.data || packet.packetLength != 7) return;
    g_session.m_digitClock.Start(packet.data[2], ReadLE32(packet.data + 3), timeGetTime());
}

void HandleBossInfo(CGameMode& mode, const PacketView& packet)
{
    if (!packet.data || packet.packetLength != 70 || packet.data[2] > 3) return;
    const auto type = packet.data[2];
    if (type == 1 || type == 2) {
        const auto x = static_cast<s32>(ReadLE32(packet.data + 3));
        const auto y = static_cast<s32>(ReadLE32(packet.data + 7));
        if (x < 0 || y < 0 || x > 65535 || y > 65535) return;
        mode.m_bossMapPosition = {x, y};
        if (type == 1) return;
    } else {
        mode.m_bossMapPosition = {-1, -1};
    }

    ro::UiMessageStrings strings;
    strings.Load();
    const auto name = ExtractFixedPacketString(packet, 19, 51);
    const auto hours = std::to_string(ReadLE16(packet.data + 11));
    const auto minutes = std::to_string(ReadLE16(packet.data + 13));
    std::string notice;
    const auto format = [&](unsigned id, const char* fallback, NoticeArguments args) {
        auto result = FormatLocalizedNotice(strings.Get(id, fallback), args);
        return result ? *result : FormatLocalizedNotice(fallback, args).value_or(std::string{});
    };
    if (type == 0) notice = strings.Get(1223, "There is no boss on this map.");
    else if (type == 2) notice = format(1225, "%s is marked on the minimap.", {{'s', name}});
    else if (hours == "0" && minutes == "1") notice = format(1261, "%s will appear in less than a minute.", {{'s', name}});
    else notice = format(1224, "Boss Monster, '%s' will appear in %02d hour(s) and %02d minute(s).",
        {{'s', name}, {'d', hours}, {'d', minutes}});
    g_windowMgr.SendMsg(3, 0, 0);
    RecordChat(mode, notice, 0x00ffffff, kChatChannelSystem,
        {ro::chat::NoticeRoute::NormalAndCommand, ro::chat::NoticeType::None, {}});
}

void HandleStarSkill(CGameMode& mode, const PacketView& packet)
{
    if (!packet.data || packet.packetLength != 32) {
        return;
    }
    constexpr std::array<const char*, 3> celestialNames = {"Sun", "Moon", "Stars"};
    constexpr unsigned starPlaceMessageBase = 837; // MSI_STARPLACE1 through MSI_STARPLACE6
    constexpr unsigned starMonsterMessageBase = 843; // MSI_STARMONSTER1 through MSI_STARMONSTER6
    const u8 star = packet.data[30];
    const u8 result = packet.data[31];
    std::string target = ExtractFixedPacketString(packet.data + 2, 24);
    int effect = 0;
    switch (result) {
    case 0:
    case 1:
    case 10:
    case 11: {
        if (star >= celestialNames.size()) {
            return;
        }
        const bool hatred = result >= 10;
        const bool info = result == 1 || result == 11;
        const unsigned messageId = (hatred ? starMonsterMessageBase : starPlaceMessageBase) + (info ? 3 : 0) + star;
        if (hatred && target.empty()) {
            const s32 job = static_cast<s32>(ReadLE32(packet.data + 26));
            const char* name = g_session.GetJobName(job);
            target = name && *name ? name : std::to_string(job);
        }
        const auto player = ExtractFixedPacketString(reinterpret_cast<const u8*>(g_session.m_playerName),
            sizeof(g_session.m_playerName));
        const std::string designation = std::string(hatred ? "target of the " : "place of the ") + celestialNames[star];
        const std::string fallback = info ? "%s's " + designation + " is %s."
            : "%s designated %s as the " + designation + ".";
        ShowLocalizedStarNotice(mode, messageId, fallback, {{'s', player}, {'s', target}});
        if (info) {
            effect = 543;
            PlayWave("effect\\piring.wav", 0.0f, -250.0f, 0.0f);
        }
        break;
    }
    case 20: {
        const std::string progress = std::to_string(star);
        ShowLocalizedStarNotice(mode, 927, "[TaeKwon Mission] Target: %s (%d%%)", {{'s', target}, {'d', progress}}); // MSI_TAEKWON_MISSION
        effect = 543;
        break;
    }
    case 30:
        ShowLocalizedStarNotice(mode, 1033, "Your designated places and targets have been reset.", {}); // MSI_STAR_ANGEL
        effect = 432;
        break;
    default:
        return;
    }
    if (effect != 0 && mode.m_world && mode.m_world->m_player) {
        mode.m_world->m_player->LaunchEffect(effect);
    }
}

void HandleStarPlace(CGameMode& mode, const PacketView& packet)
{
    if (!packet.data || packet.packetLength != 3 || packet.data[2] > 2) {
        return;
    }
    mode.m_warpSkillId = 0;
    mode.m_warpMapDestinations.clear();
    auto* window = static_cast<UISkillSelectWnd*>(g_windowMgr.MakeWindow(UIWindowMgr::WID_SKILLSELECTWND));
    if (!window) {
        return;
    }
    ro::UiMessageStrings strings;
    strings.Load();
    std::string prompt = strings.Get(1028, "Register this map permanently?"); // MSI_STARPLACE_ACCEPT
    if (prompt.empty()) {
        prompt = "Register this map permanently?";
    }
    window->SetStarPlaceConfirmation(packet.data[2], std::move(prompt));
}

CPc* FindVisiblePartyActor(CGameMode& mode, const std::string& characterName)
{
    auto matchActor = [&](CGameActor* actor) -> CPc* {
        if (!actor || actor->m_isPc == 0 || ro::session::IsLocalMapActor(actor->m_gid)) {
            return nullptr;
        }

        const auto nameIt = mode.m_actorNameListByGID.find(actor->m_gid);
        if (nameIt == mode.m_actorNameListByGID.end() || nameIt->second.name != characterName) {
            return nullptr;
        }

        return dynamic_cast<CPc*>(actor);
    };

    if (mode.m_world && mode.m_world->m_player) {
        if (CPc* actor = matchActor(mode.m_world->m_player)) {
            return actor;
        }
    }
    for (const auto& runtimeEntry : mode.m_runtimeActors) {
        if (CPc* actor = matchActor(runtimeEntry.second)) {
            return actor;
        }
    }
    return nullptr;
}

void ClearVisiblePartyHpGauge(CGameMode& mode, const std::string& characterName)
{
    if (CPc* actor = FindVisiblePartyActor(mode, characterName); actor && actor->m_bIsMemberAndVisible) {
        actor->SendMsg(actor, 35, 0, 0, 0);
        actor->m_bIsMemberAndVisible = 0;
    }
}

void ApplyCachedPartyHpToVisibleActor(CGameMode& mode, u32 aid, const std::string& characterName)
{
    if (aid == 0 || characterName.empty()) {
        return;
    }

    const FRIEND_INFO* const member = g_session.FindPartyMemberByAid(aid);
    if (!member || member->characterName != characterName || member->partyMaxHp <= 0
        || !g_session.IsPartyMemberOnMap(*member, g_session.m_curMap)) {
        ClearVisiblePartyHpGauge(mode, characterName);
        return;
    }

    if (CPc* actor = FindVisiblePartyActor(mode, characterName)) {
        actor->SendMsg(actor, 34, member->partyHp, member->partyMaxHp, 0);
        actor->m_bIsMemberAndVisible = 1;
    }
}

void HandleGuildMemberPresence(CGameMode& mode, const PacketView& packet)
{
    if (!ro::guild::ReadWindowPacket(g_session.m_guildWindow, packet.packetId,
            packet.data, packet.packetLength)) return;

    const bool online = ReadLE32(packet.data + 10) == 1;
    if (!online) mode.m_guildPosList.erase(ReadLE32(packet.data + 2));
    if (g_session.m_isLogInOut != 1) return;

    const u32 character = ReadLE32(packet.data + 6);
    // A cached map name is keyed by account and can belong to a different
    // character on that account. Prefer the exact guild membership record.
    const u32 account = ReadLE32(packet.data + 2);
    const auto& members = g_session.m_guildWindow.members;
    const auto member = std::find_if(members.begin(), members.end(), [&](const auto& entry) {
        return entry.account == account && entry.character == character;
    });
    const std::string name = member != members.end() && !member->name.empty()
        ? member->name : mode.ResolveCharacterName(character);
    if (name.empty()) return;

    ro::UiMessageStrings strings;
    strings.Load();
    const char* fallback = online ? "Guildsman %s has connected." : "Guildsman %s has disconnected.";
    const NoticeArguments arguments{{'s', name}};
    auto message = FormatLocalizedNotice(strings.Get(online ? 485 : 486, fallback), arguments);
    if (!message) message = FormatLocalizedNotice(fallback, arguments);
    if (message) {
        RecordChat(mode, *message, ro::chat::ColorRefToUiRgb(0x00FFFF00u), kChatChannelSystem,
            {ro::chat::NoticeRoute::Normal, ro::chat::NoticeType::Guild, {}});
    }
}

void HandleGuildDeparture(CGameMode& mode, const PacketView& packet)
{
    const bool expelled = packet.packetId == 0x015C;
    if (!packet.data || (!expelled && packet.packetId != 0x015A)
        || packet.packetLength != (expelled ? 90 : 66)) {
        return;
    }
    const std::string name = ExtractFixedPacketString(packet, 2, 24);
    if (name.empty()) return;

    ro::UiMessageStrings strings;
    strings.Load();
    if (name == g_session.GetPlayerName()) {
        ClearGuildAlliancePrompt();
        g_session.m_localGuild = {};
        g_session.m_guildWindow = {};
        mode.m_pendingGuildWindow = {};
        CancelPendingGuildEmblemUpload(mode);
        g_session.ClearGuildSkillItems();
        g_session.SetGuildSkillPoint(0);
        mode.m_guildPosList.clear();
        {
            const u32 id = ro::session::LocalMapActorId();
            mode.m_actorNameListByGID.erase(id);
            mode.m_actorNameByGIDReqTimer.erase(id);
        }
        if (mode.m_world && mode.m_world->m_player) {
            mode.m_world->m_player->m_gdid = 0;
            mode.m_world->m_player->m_emblemVersion = 0;
            mode.m_world->InvalidateBillboardFrameCache();
        }
        g_windowMgr.DeleteWindow(g_windowMgr.m_guildWnd);
        RecordChat(mode, strings.Get(expelled ? 490 : 489, expelled
            ? "You were expelled from the guild." : "You have left the guild."),
            ro::chat::ColorRefToUiRgb(0x000000FFu), kChatChannelSystem,
            {ro::chat::NoticeRoute::Normal, ro::chat::NoticeType::Guild, {}});
        return;
    }

    auto& guild = g_session.m_guildWindow;
    for (const auto& member : guild.members) {
        if (member.name != name) continue;
        mode.m_guildPosList.erase(member.account);
        if (member.online && guild.online > 0) --guild.online;
    }
    guild.members.erase(std::remove_if(guild.members.begin(), guild.members.end(),
        [&name](const auto& member) { return member.name == name; }), guild.members.end());
    const std::string reason = ExtractFixedPacketString(packet, 26, 40);
    if (expelled && g_session.m_localGuild.guildId != 0) {
        guild.bans.push_back({name, reason});
    }
    if (g_windowMgr.m_guildWnd) g_windowMgr.m_guildWnd->Invalidate();

    const auto notice = [&](unsigned id, const char* fallback, const std::string& value) {
        const NoticeArguments arguments{{'s', value}};
        auto message = FormatLocalizedNotice(strings.Get(id, fallback), arguments);
        if (!message) message = FormatLocalizedNotice(fallback, arguments);
        if (message) {
            RecordChat(mode, *message, ro::chat::ColorRefToUiRgb(0x0000FFFFu), kChatChannelSystem,
                {ro::chat::NoticeRoute::Normal, ro::chat::NoticeType::Guild, {}});
        }
    };
    notice(expelled ? 370 : 364, expelled ? "%s was expelled from the guild." : "%s left the guild.", name);
    notice(expelled ? 371 : 365, "Reason: %s", reason);
}

void HandleGuildInviteAck(CGameMode& mode, const PacketView& packet)
{
    if (!packet.data || packet.packetLength != 3) return;

    g_windowMgr.SendMsg(3, 0, 0, 0, 0);
    const u8 result = packet.data[2];
    constexpr const char* fallback[] = {
        "Player already belongs to a guild.",
        "Guild invitation declined.",
        "Guild invitation accepted.",
        "Guild invitation failed: guild is full.",
    };
    if (result >= std::size(fallback)) return;

    ro::UiMessageStrings strings;
    strings.Load();
    const auto text = strings.Get(378 + result, fallback[result]);
    const auto color = ro::chat::ColorRefToUiRgb(result == 2 ? 0x00FFFF00u : 0x000000FFu);
    ro::commerce::state.status = text;
    RecordChat(mode, text, color, kChatChannelSystem,
        {ro::chat::NoticeRoute::Normal, ro::chat::NoticeType::Guild, {}});
}

void HandleGuildDisbandResult(CGameMode& mode, const PacketView& packet)
{
    if (!packet.data || packet.packetLength != 6) return;

    const u32 result = ReadLE32(packet.data + 2);
    if (result > 2) return;
    if (result == 0) {
        if (g_session.m_localGuild.guildId == 0) return;

        ClearGuildAlliancePrompt();
        g_session.m_localGuild = {};
        g_session.m_guildWindow = {};
        g_session.ClearGuildSkillItems();
        g_session.SetGuildSkillPoint(0);
        mode.m_guildPosList.clear();
        mode.m_pendingGuildWindow = {};
        CancelPendingGuildEmblemUpload(mode);
        {
            const u32 id = ro::session::LocalMapActorId();
            if (const auto entry = mode.m_actorNameListByGID.find(id); entry != mode.m_actorNameListByGID.end()) {
                entry->second.guildName.clear();
                entry->second.guildTitle.clear();
            }
        }
        if (mode.m_world && mode.m_world->m_player) {
            mode.m_world->m_player->m_gdid = 0;
            mode.m_world->m_player->m_emblemVersion = 0;
            mode.m_world->InvalidateBillboardFrameCache();
        }
        g_windowMgr.DeleteWindow(g_windowMgr.m_guildWnd);
    }

    constexpr const char* messages[] = {
        "Guild disbanded.",
        "Cannot disband guild: the guild name is incorrect.",
        "Cannot disband guild while it still has members.",
    };
    ro::UiMessageStrings strings;
    strings.Load();
    const auto type = result == 1 ? ro::chat::NoticeType::None : ro::chat::NoticeType::Guild;
    RecordChat(mode, strings.Get(400 + result, messages[result]), ro::chat::ColorRefToUiRgb(0x0000FFFFu),
        kChatChannelSystem, {ro::chat::NoticeRoute::Normal, type, {}});
}

void HandleGuildDisbandReason(CGameMode& mode, const PacketView& packet)
{
    if (!packet.data || packet.packetLength != 42) return;

    constexpr const char* fallback = "Guild disbanded: %s";
    const NoticeArguments arguments{{'s', ExtractFixedPacketString(packet, 2, 40)}};
    ro::UiMessageStrings strings;
    strings.Load();
    auto text = FormatLocalizedNotice(strings.Get(367, fallback), arguments);
    if (!text) text = FormatLocalizedNotice(fallback, arguments);
    if (text) {
        RecordChat(mode, *text, ro::chat::ColorRefToUiRgb(0x0000FFFFu), kChatChannelSystem,
            {ro::chat::NoticeRoute::Normal, ro::chat::NoticeType::Guild, {}});
    }
}

void HandleGuildRelationAck(CGameMode& mode, const PacketView& packet)
{
    if (!packet.data || packet.packetLength != 3) return;

    constexpr const char* allianceMessages[] = {
        "Guilds are already allied.",
        "Guild alliance invitation was not accepted.",
        "Guild alliance invitation accepted.",
        "Guild alliance could not be formed.",
        "Your guild has too many alliances.",
        "Guild alliance request is unavailable.",
    };
    constexpr const char* oppositionMessages[] = {
        "Guild opposition registered.",
        "Your guild has too many opposing guilds.",
        "Guild opposition is already registered.",
        "Guild opposition is disabled.",
    };
    const bool alliance = packet.packetId == 0x0173;
    const auto result = packet.data[2];
    const auto count = alliance ? std::size(allianceMessages) : std::size(oppositionMessages);
    if (result >= count) return;

    const auto* fallback = alliance ? allianceMessages[result] : oppositionMessages[result];
    const auto firstId = alliance ? 394u : 495u;
    // The server shares alliance result 3 between a declined invitation and a guild limit.
    // The legacy message names only the guild limit.
    const bool useSourceMessage = result + 1u < count && !(alliance && result == 3);
    ro::UiMessageStrings strings;
    strings.Load();
    const auto text = useSourceMessage ? strings.Get(firstId + result, fallback) : fallback;
    const auto refusalColorRef = alliance ? 0x0000FFFFu : 0x000000FFu;
    const auto colorRef = result == (alliance ? 2 : 0) ? 0x00FFFF00u : refusalColorRef;
    RecordChat(mode, text, ro::chat::ColorRefToUiRgb(colorRef), kChatChannelSystem,
        {ro::chat::NoticeRoute::Normal, ro::chat::NoticeType::Guild, {}});
}

void HandleGuildCreateAck(CGameMode& mode, const PacketView& packet)
{
    if (!packet.data || packet.packetLength != 3 || packet.data[2] > 3) return;
    const u8 result = packet.data[2];
    constexpr unsigned messageIds[] = {374, 375, 376, 405};
    ro::UiMessageStrings strings;
    strings.Load();
    const auto text = strings.Get(messageIds[result], ro::guild::CreateResultMessage(result));
    const auto color = ro::chat::ColorRefToUiRgb(result == 0 ? 0x00FFFF00u : 0x0000FFFFu);
    RecordChat(mode, text, color, kChatChannelSystem,
        {ro::chat::NoticeRoute::Normal, ro::chat::NoticeType::Guild, {}});
    if (result == 0) {
        // Membership/ID comes from ZC_UPDATE_GDID, not this acknowledgement.
        // Refresh the full name reply so self-hover gets the new guild/rank.
        mode.m_actorNameListByGID.erase(ro::session::LocalMapActorId());
        mode.m_actorNameByGIDReqTimer.erase(ro::session::LocalMapActorId());
    }
}

void HandlePartyCreateAck(CGameMode& mode, const PacketView& packet)
{
    if (!packet.data || packet.packetLength != 3 || packet.data[2] > 3) {
        return;
    }

    const u8 result = packet.data[2];
    g_windowMgr.SendMsg(3, 0, 0, 0, 0);
    if (result == 3) {
        RecordChat(mode, "Cannot organize a party on this map.", 0x00FF4040, kChatChannelSystem,
            {ro::chat::NoticeRoute::Normal, ro::chat::NoticeType::None, {}});
    } else {
        constexpr const char* fallback[] = {
            "Party successfully organized.",
            "Party name already exists.",
            "You are already in a party.",
        };
        ro::UiMessageStrings strings;
        strings.Load();
        const auto color = ro::chat::ColorRefToUiRgb(result == 0 ? 0x00FFFF00u : 0x000000FFu);
        RecordChat(mode, strings.Get(77 + result, fallback[result]), color, kChatChannelSystem,
            {ro::chat::NoticeRoute::Normal, ro::chat::NoticeType::None, {}});
    }

    if (result == 0) {
        if (g_session.GetNumParty() == 0 && !mode.m_pendingPartyCreateName.empty()) {
            FRIEND_INFO info{};
            info.isValid = 1;
            info.AID = g_session.m_aid;
            info.characterName = g_session.GetPlayerName();
            info.role = 0;
            info.state = 0;

            g_session.ClearParty();
            g_session.m_partyName = mode.m_pendingPartyCreateName;
            g_session.m_amIPartyMaster = true;
            g_session.AddMemberToParty(info);
            g_session.RefreshPartyUI();

            DbgLog("[Party] seeded local create state name='%s' aid=%u\n",
                mode.m_pendingPartyCreateName.c_str(),
                static_cast<unsigned int>(g_session.m_aid));
        }
        g_windowMgr.MakeWindow(UIWindowMgr::WID_MESSENGERGROUPWND);
        if (mode.m_pendingPartyCreateExpShare) {
            mode.SendMsg(CGameMode::GameMsg_RequestPartyChangeOptions, 1, 0, 0);
        }
    }

    mode.m_pendingPartyCreateExpShare = false;
    mode.m_pendingPartyCreateName.clear();
}

void HandlePartyInviteAck(CGameMode& mode, const PacketView& packet)
{
    if (!packet.data || !ro::net::IsActivePartyInviteAckPacket(packet.packetId)) {
        return;
    }

    const bool extended = ro::net::IsActiveExtendedPartyInviteAckPacket(packet.packetId);
    if (packet.packetLength != (extended ? 30 : 27)) {
        return;
    }

    const u32 result = extended ? ReadLE32(packet.data + 26) : packet.data[26];
    // The source opens or expands chat before interpreting the result.
    g_windowMgr.SendMsg(3, 0, 0, 0, 0);
    struct Notice {
        int messageId;
        const char* fallback;
    };
    constexpr Notice notices[] = {
        {80, "Character is already in a party."},
        {81, "Character rejected the party invitation."},
        {82, "Character accepted the party invitation."},
        {83, "Party is full."},
        {608, "A character from the same account already joined the party."},
        {1324, "The character blocked party invitations."},
        {0, nullptr},
        {71, "Character is not online or does not exist."},
        {0, "Cannot invite this character to the party right now."},
        {0, "This map prohibits party joining."},
        {0, "You cannot invite players while your party has an active instance."},
    };
    if (result >= std::size(notices) || !notices[result].fallback || (result == 10 && !extended)) {
        return;
    }

    const auto& notice = notices[result];
    std::string text = notice.fallback;
    if (result == 1 || result == 2) {
        const auto nick = ExtractFixedPacketString(packet.data + 2, 24);
        if (!nick.empty()) {
            text = nick + (result == 1 ? " rejected the party invitation." : " accepted the party invitation.");
        }
    }
    u32 color = 0x00FF4040u;
    if (notice.messageId) {
        ro::UiMessageStrings strings;
        strings.Load();
        text = strings.Get(notice.messageId, text.c_str());
        color = ro::chat::ColorRefToUiRgb(result == 2 ? 0x00FFFF00u : 0x000000FFu);
    }
    RecordChat(mode, text, color, kChatChannelSystem,
        {ro::chat::NoticeRoute::Normal, ro::chat::NoticeType::None, {}});
}

void HandlePartyInviteRequest(CGameMode&, const PacketView& packet)
{
    if (!packet.data || packet.packetLength != 30) {
        return;
    }

    if (!ro::net::IsActivePartyInviteRequestPacket(packet.packetId)) {
        return;
    }

    const u32 partyId = ReadLE32(packet.data + 2);
    if (partyId == 0) {
        return;
    }

    auto* inviteWnd = static_cast<UIJoinPartyAcceptWnd*>(g_windowMgr.MakeWindow(UIWindowMgr::WID_JOINPARTYACCEPTWND));
    if (!inviteWnd) {
        return;
    }

    const bool extended = packet.packetId == ro::net::GetActiveMapReceiveProfile().partyInviteRequestExtended;
    inviteWnd->OpenInvite(partyId, ExtractFixedPacketString(packet.data + 6, 24).c_str(), extended);
}

void HandlePartyList(CGameMode& mode, const PacketView& packet)
{
    constexpr int kHeaderSize = 28;
    constexpr int kMemberSize = 46;
    constexpr int kMaxPartyMembers = 12;
    if (!packet.data || packet.packetLength < kHeaderSize
        || (packet.packetLength - kHeaderSize) % kMemberSize != 0) {
        return;
    }

    const int entryCount = (packet.packetLength - kHeaderSize) / kMemberSize;
    if (entryCount > kMaxPartyMembers) {
        return;
    }

    std::vector<FRIEND_INFO> members;
    members.reserve(static_cast<size_t>(entryCount));
    for (int index = 0; index < entryCount; ++index) {
        const u8* entry = packet.data + kHeaderSize + index * kMemberSize;
        FRIEND_INFO info{};
        info.isValid = 1;
        info.AID = ReadLE32(entry + 0);
        info.characterName = ExtractFixedPacketString(entry + 4, 24);
        info.mapName = ExtractFixedPacketString(entry + 28, 16);
        info.role = static_cast<int>(entry[44]);
        info.state = static_cast<int>(entry[45]);
        const bool duplicateAid = std::any_of(members.begin(), members.end(), [&info](const FRIEND_INFO& previous) {
            return previous.AID == info.AID;
        });
        if (info.AID == 0 || duplicateAid || info.characterName.empty() || info.role > 1 || info.state > 1) {
            return;
        }
        members.push_back(std::move(info));
    }

    const std::string partyName = ExtractFixedPacketString(packet.data + 4, 24);
    const auto previousMembers = g_session.GetPartyList();
    if (!g_session.ReplacePartyRoster(partyName, members)) {
        return;
    }
    for (const FRIEND_INFO& previous : previousMembers) {
        const FRIEND_INFO* current = g_session.FindPartyMemberByAid(previous.AID);
        if (!current || current->characterName != previous.characterName) {
            ClearVisiblePartyHpGauge(mode, previous.characterName);
        }
    }
    for (const FRIEND_INFO& info : members) {
        ApplyCachedPartyHpToVisibleActor(mode, info.AID, info.characterName);
    }

    g_session.RefreshPartyUI();
}

void HandlePartyMemberAdded(CGameMode& mode, const PacketView& packet)
{
    const bool extended = ro::net::IsActivePartyMemberAddedExtendedPacket(packet.packetId);
    if (!packet.data || !ro::net::IsActivePartyMemberAddedPacket(packet.packetId)
        || packet.packetLength != (extended ? 81 : 79)) {
        return;
    }

    FRIEND_INFO info{};
    info.isValid = 1;
    info.AID = ReadLE32(packet.data + 2);
    info.role = static_cast<int>(ReadLE32(packet.data + 6));
    info.state = static_cast<int>(packet.data[14]);
    g_session.m_partyName = ExtractFixedPacketString(packet.data + 15, 24);
    info.characterName = ExtractFixedPacketString(packet.data + 39, 24);
    info.mapName = ExtractFixedPacketString(packet.data + 63, 16);
    if (extended) {
        g_session.m_itemCollectType = packet.data[79] != 0;
        g_session.m_itemDivType = packet.data[80] != 0;
    }
    g_session.AddMemberToParty(info);
    if (info.AID == g_session.m_aid && info.role == 0) {
        g_session.m_amIPartyMaster = true;
    }
    ApplyCachedPartyHpToVisibleActor(mode, info.AID, info.characterName);
    g_session.RefreshPartyUI();
}

void HandlePartyOptionChanged(CGameMode& mode, const PacketView& packet)
{
    if (!packet.data || packet.packetLength != 6) {
        return;
    }

    const u32 expOption = ReadLE32(packet.data + 2);
    if (expOption > 2) {
        return;
    }
    if (expOption != 2) {
        g_session.m_partyExpShare = expOption != 0;
    }
    if (auto* options = g_windowMgr.m_partyOptionWnd) {
        options->ApplyServerExpShare();
    }

    g_windowMgr.SendMsg(3, 0, 0, 0, 0);
    ro::UiMessageStrings strings;
    strings.Load();
    std::string notice;
    if (expOption == 2) {
        notice = strings.Get(373, "Cannot change EXP sharing right now.");
    } else {
        const auto choice = expOption ? strings.Get(288, "Even Share") : strings.Get(287, "Each Take");
        notice = strings.Get(291, "Party Settings") + " - " + strings.Get(292, "How to share EXP") + " : " + choice;
    }
    RecordChat(mode, notice, ro::chat::ColorRefToUiRgb(0x0000FFFFu), kChatChannelSystem,
        {ro::chat::NoticeRoute::Normal, ro::chat::NoticeType::PartySetup, {}});
    g_session.RefreshPartyUI();
}

void HandlePartyMemberRemoved(CGameMode& mode, const PacketView& packet)
{
    if (!packet.data || packet.packetLength != 31) {
        return;
    }

    const u32 aid = ReadLE32(packet.data + 2);
    const std::string characterName = ExtractFixedPacketString(packet.data + 6, 24);
    const u8 result = packet.data[30];
    if (!aid || characterName.empty() || result > 3) {
        return;
    }

    if (result == 2) {
        RecordChat(mode, "Cannot leave the party on this map.", 0x00FF4040, kChatChannelSystem);
        return;
    }
    if (result == 3) {
        RecordChat(mode, "Cannot expel a party member on this map.", 0x00FF4040, kChatChannelSystem);
        return;
    }

    if (aid == g_session.m_aid && characterName == g_session.GetPlayerName()) {
        if (g_session.GetNumParty() == 0 && g_session.m_partyName.empty()) {
            return;
        }
        for (const FRIEND_INFO& member : g_session.GetPartyList()) {
            ClearVisiblePartyHpGauge(mode, member.characterName);
        }
        g_session.ClearParty();
        g_windowMgr.SendMsg(3, 0, 0, 0, 0);
        ro::UiMessageStrings strings;
        strings.Load();
        RecordChat(mode, strings.Get(84, "You have left the party."), ro::chat::ColorRefToUiRgb(0x00FFFF00u),
            kChatChannelSystem, {ro::chat::NoticeRoute::Normal, ro::chat::NoticeType::None, {}});
        g_windowMgr.DeleteWindow(g_windowMgr.m_partyOptionWnd);
        g_session.m_instanceStatus.showWindow = false;
        g_windowMgr.DeleteWindow(g_windowMgr.m_instanceWnd);
    } else if (const FRIEND_INFO* member = g_session.FindPartyMemberByAid(aid);
        aid != g_session.m_aid && member && member->characterName == characterName) {
        ClearVisiblePartyHpGauge(mode, characterName);
        g_session.DeleteMemberFromParty(characterName.c_str());
    } else {
        return;
    }
    g_session.RefreshPartyUI();
}

void HandlePartyHpUpdate(CGameMode& mode, const PacketView& packet)
{
    const bool extended = ro::net::IsActivePartyHpUpdateExtendedPacket(packet.packetId);
    if (!packet.data || packet.packetLength != (extended ? 14 : 10)) {
        return;
    }

    const u32 aid = ReadLE32(packet.data + 2);
    long long hp = 0;
    long long maxHp = 0;
    if (extended) {
        hp = static_cast<long long>(ReadLE32(packet.data + 6));
        maxHp = static_cast<long long>(ReadLE32(packet.data + 10));
    } else {
        hp = static_cast<int>(ReadLE16(packet.data + 6));
        maxHp = static_cast<int>(ReadLE16(packet.data + 8));
    }

    if (aid == 0 || !g_session.SetPartyMemberHp(aid, hp, maxHp)) {
        return;
    }

    const FRIEND_INFO* const member = g_session.FindPartyMemberByAid(aid);
    if (!member || member->characterName.empty()) {
        return;
    }
    ApplyCachedPartyHpToVisibleActor(mode, aid, member->characterName);
}

void HandlePartyPosition(CGameMode&,const PacketView& packet)
{
    if(!packet.data||packet.packetLength!=10)return;
    const u32 aid=ReadLE32(packet.data+2);
    const s16 x=static_cast<s16>(ReadLE16(packet.data+6));
    const s16 y=static_cast<s16>(ReadLE16(packet.data+8));
    const FRIEND_INFO* const member = g_session.FindPartyMemberByAid(aid);
    if (!member) {
        return;
    }
    const bool removeMarker = x == -1 && y == -1;
    if (!removeMarker && (x < 0 || y < 0 || !g_session.IsPartyMemberOnMap(*member, g_session.m_curMap))) {
        return;
    }
    g_session.SetPartyMemberPosition(aid,x,y);
}

void HandleFriendsList(CGameMode&, const PacketView& packet)
{
    constexpr int kHeaderSize = 4;
    constexpr int kEntrySize = 32;
    if (!packet.data || packet.packetLength < kHeaderSize
        || ReadLE16(packet.data + 2) != packet.packetLength) {
        return;
    }
    const int payloadSize = packet.packetLength - kHeaderSize;
    if (payloadSize % kEntrySize || payloadSize / kEntrySize > CSession::kMaxFriends) return;

    std::list<FRIEND_INFO> friends;
    for (int offset = kHeaderSize; offset < packet.packetLength; offset += kEntrySize) {
        const u8* entry = packet.data + offset;
        FRIEND_INFO info{};
        info.isValid = 1;
        info.AID = ReadLE32(entry + 0);
        info.GID = ReadLE32(entry + 4);
        info.characterName = ExtractFixedPacketString(entry + 8, 24);
        info.state = 1;
        if (!info.AID || !info.GID || info.characterName.empty()
            || std::any_of(friends.begin(), friends.end(), [&](const FRIEND_INFO& existing) {
                return existing.GID == info.GID || existing.characterName == info.characterName;
            })) return;
        friends.push_back(std::move(info));
    }
    g_session.ReplaceFriendList(std::move(friends));
}

void HandleFriendState(CGameMode& mode, const PacketView& packet)
{
    if (!packet.data || packet.packetLength != 11 || packet.data[10] > 1) {
        return;
    }

    const u8 offline = packet.data[10];
    const auto* friendInfo = g_session.SetFriendState(ReadLE32(packet.data + 2),
        ReadLE32(packet.data + 6), offline);
    if (!friendInfo) return;
    if (g_session.m_isLogInOut == 1) {
        ro::UiMessageStrings strings;
        strings.Load();
        const char* fallback = offline ? "%s has logged out." : "%s has logged in.";
        const NoticeArguments arguments{{'s', friendInfo->characterName}};
        auto message = FormatLocalizedNotice(strings.Get(offline ? 1042 : 1041, fallback), arguments);
        if (!message) message = FormatLocalizedNotice(fallback, arguments);
        if (message) {
            RecordChat(mode, *message, ro::chat::ColorRefToUiRgb(0x00FFFF00u), kChatChannelSystem,
                {ro::chat::NoticeRoute::Normal, ro::chat::NoticeType::None, {}});
        }
    }
    g_session.RefreshFriendUI();
}

void HandleRecallPartnerName(CGameMode& mode, const PacketView& packet)
{
    if (!packet.data || packet.packetLength != 26) return;
    mode.m_recallPartnerName = ExtractFixedPacketString(packet, 2, 24);
}

void HandleWeddingEffect(CGameMode& mode, const PacketView& packet)
{
    if (!packet.data || packet.packetLength != 6 || !g_session.m_isEffectOn) return;
    const u32 gid = ReadLE32(packet.data + 2);
    if (!gid || !mode.m_world) return;
    auto* actor = gid == g_session.m_aid
        ? mode.m_world->m_player : mode.m_world->GetGameActorByAID(gid);
    if (actor) actor->LaunchEffect(347);
}

void HandleMvpReward(CGameMode& mode, const PacketView& packet)
{
    if (!packet.data) return;
    if (packet.packetId == 0x010C) {
        if (packet.packetLength != 6 || !mode.m_world) return;
        const u32 aid = ReadLE32(packet.data + 2);
        if (!aid) return;
        auto* actor = aid == g_session.m_aid ? mode.m_world->m_player : mode.m_world->GetGameActorByAID(aid);
        if (actor) {
            actor->SendMsg(actor, 36, 0, 0, 0);
        }
        return;
    }

    ro::UiMessageStrings strings;
    std::string message;
    const bool dropped = packet.packetId == 0x010D;
    if (packet.packetId == 0x010A && packet.packetLength == 4) {
        const auto itemId = ReadLE16(packet.data + 2);
        if (!itemId) return;
        strings.Load();
        message = strings.Get(143, "Congratulations! You are the MVP! Your reward item is ")
            + g_ttemmgr.GetDisplayName(itemId, false);
    } else if (packet.packetId == 0x010B && packet.packetLength == 6) {
        strings.Load();
        message = strings.Get(145, "Congratulations! You are the MVP! Your reward EXP Points are ")
            + std::to_string(ReadLE32(packet.data + 2)) + strings.Get(146, "!");
    } else if (dropped && packet.packetLength == 2) {
        strings.Load();
        message = strings.Get(147, "You are the MVP, but you can't take the reward because you are over your weight limit.");
    } else {
        return;
    }

    g_windowMgr.SendMsg(3, 0, 0);
    RecordChat(mode, message, dropped ? 0x00FF0000u : 0x0000FFFFu, kChatChannelSystem,
        {ro::chat::NoticeRoute::Normal, ro::chat::NoticeType::None, {}});
}

void HandleAuctionWindow(CGameMode& mode, const PacketView& packet)
{
    if (!packet.data || packet.packetLength != 6) return;
    const u32 type = ReadLE32(packet.data + 2);
    if (type > 1) return;
    if (type == 1) {
        mode.CancelAuctionStaging();
        mode.CloseAuctionSearch();
        g_windowMgr.DeleteWindow(g_windowMgr.m_auctionWnd);
    } else if (!mode.m_auctionSearch.open) {
        mode.m_auctionSearch.open = true;
        mode.RequestAuctionSearch({});
        g_windowMgr.MakeWindow(UIWindowMgr::WID_AUCTIONWND);
    }
}

void HandleAuctionSearchResults(CGameMode& mode, const PacketView& packet)
{
    constexpr std::size_t headerSize = 12;
    constexpr std::size_t rowSize = 83;
    auto& search = mode.m_auctionSearch;
    if (!search.awaitingReply || !packet.data || packet.packetLength < headerSize
        || ReadLE16(packet.data + 2) != packet.packetLength) return;

    const std::size_t payloadSize = packet.packetLength - headerSize;
    const u32 count = ReadLE32(packet.data + 8);
    if (payloadSize % rowSize != 0 || count != payloadSize / rowSize) return;

    search.awaitingReply = false;
    if (search.discardReply) {
        search.discardReply = false;
        if (search.open) mode.RequestAuctionSearch({});
        return;
    }

    std::vector<CGameMode::AuctionSearchRow> rows;
    rows.reserve(count);
    for (std::size_t i = 0; i < count; ++i) {
        const std::size_t offset = headerSize + i * rowSize;
        const u8* data = packet.data + offset;
        auto& row = rows.emplace_back();
        row.auctionId = ReadLE32(data);
        row.seller = ExtractFixedPacketString(packet, offset + 4, 24);
        row.itemId = ReadLE16(data + 28);
        row.itemType = ReadLE32(data + 30);
        row.amount = ReadLE16(data + 34);
        row.identified = data[36] != 0;
        row.damaged = data[37] != 0;
        row.refine = data[38];
        for (std::size_t card = 0; card < row.cards.size(); ++card) {
            row.cards[card] = ReadLE16(data + 39 + 2 * card);
        }
        row.price = ReadLE32(data + 47);
        row.buyNow = ReadLE32(data + 51);
        row.buyer = ExtractFixedPacketString(packet, offset + 55, 24);
        row.expiresAt = ReadLE32(data + 79);
    }

    search.pages = ReadLE32(packet.data + 4);
    search.rows = std::move(rows);
    if (g_windowMgr.m_auctionWnd) g_windowMgr.m_auctionWnd->Invalidate();
}

void HandleAuctionStageResult(CGameMode& mode, const PacketView& packet)
{
    if (!packet.data || packet.packetLength != 5) return;
    if (mode.ApplyAuctionStageResult(ReadLE16(packet.data + 2), packet.data[4])) {
        RefreshInventoryDependentWindows();
    }
    if (g_windowMgr.m_auctionWnd) g_windowMgr.m_auctionWnd->Invalidate();
}

void HandleAuctionResultNotice(CGameMode& mode, const PacketView& packet)
{
    if (!packet.data) return;

    struct Notice {
        unsigned messageId;
        const char* fallback;
        u32 color;
    };
    constexpr u32 white = 0x00ffffffu;
    constexpr u32 red = 0x00ff0000u;
    constexpr Notice results[] = {
        {0, "You have failed to bid in the auction.", red},
        {1035, "You have successfully started a new auction.", white},
        {1036, "The auction has been canceled.", red},
        {1037, "An auction with at least one bidder cannot be canceled.", red},
        {1103, "You cannot register more than five items at a time.", red},
        {1111, "You do not have enough Zeny to pay the auction fee.", red},
        {0, "You have won the auction.", white},
        {0, "You have failed to win the auction.", red},
        {1090, "You do not have enough Zeny.", red},
        {1104, "You cannot place more than five bids at a time.", red},
    };
    // The selected character server shares result 1 between registration and a bid.
    constexpr Notice bidAccepted{1088, "You have placed a bid.", white};
    constexpr Notice closeResults[] = {
        {1096, "You have ended the auction.", white},
        {1097, "You cannot end the auction.", red},
        {1098, "The auction ID is incorrect.", red},
    };

    const Notice* notice = nullptr;
    if (packet.packetId == 0x0250 && packet.packetLength == 3) {
        const auto result = packet.data[2];
        if (result < std::size(results)) notice = &results[result];
        if (result == 1 && mode.m_auctionTransaction == CGameMode::AuctionTransaction::Bid) {
            notice = &bidAccepted;
        }
    } else if (packet.packetId == 0x025D && packet.packetLength == 4) {
        const auto result = ReadLE16(packet.data + 2);
        if (result < std::size(closeResults)) notice = &closeResults[result];
    }
    if (!notice) return;

    if (mode.ApplyAuctionTransactionResult(packet.packetId,
        packet.packetId == 0x0250 ? packet.data[2] : ReadLE16(packet.data + 2))) {
        RefreshInventoryDependentWindows();
    }
    std::string text = notice->fallback;
    if (notice->messageId) {
        ro::UiMessageStrings strings;
        strings.Load();
        text = strings.Get(notice->messageId, notice->fallback);
    }
    RecordChat(mode, text, notice->color, kChatChannelSystem,
        {ro::chat::NoticeRoute::Normal, ro::chat::NoticeType::None, {}});
    if (packet.packetId == 0x0250 && packet.data[2] == 6) {
        const auto query = mode.m_auctionSearch.query;
        mode.RequestAuctionSearch(query);
    }
    if (g_windowMgr.m_auctionWnd) g_windowMgr.m_auctionWnd->Invalidate();
}

void HandlePvpRank(CGameMode& mode, const PacketView& packet)
{
    if (!packet.data || packet.packetLength != 14 || !mode.m_world || !mode.m_world->m_isPKZone) return;

    const auto aid = ReadLE32(packet.data + 2);
    const auto rank = static_cast<s32>(ReadLE32(packet.data + 6));
    const auto total = static_cast<s32>(ReadLE32(packet.data + 10));
    auto& world = *mode.m_world;
    const bool local = world.m_player && aid == g_session.m_aid;
    auto* actor = local ? world.m_player : FindActorByPacketGid(world, aid);
    if (!actor) return;

    constexpr int hidden = kEffectStateHidingMask | kEffectStateBurrowMask | kEffectStateSpecialHidingMask;
    if (!local && (actor->m_effectState & hidden)) return;

    if (local) {
        const int previousRank = world.m_player->m_pk_rank;
        if (rank != 1) mode.m_pvpRankStartTick = 0;
        else if (previousRank != 1) mode.m_pvpRankStartTick = timeGetTime();

        if (previousRank != rank) {
            if ((previousRank <= 10) != (rank <= 10)) {
                const bool entered = rank <= 10;
                constexpr auto enteredText = "%s entered the PvP top ten at rank %d.";
                constexpr auto leftText = "%s left the PvP top ten at rank %d.";
                const auto fallback = entered ? enteredText : leftText;
                const auto rankText = std::to_string(rank);
                const NoticeArguments args{{'s', g_session.GetPlayerName()}, {'d', rankText}};
                ro::UiMessageStrings strings;
                strings.Load();
                auto notice = FormatLocalizedNotice(strings.Get(entered ? 582 : 583, fallback), args);
                if (!notice) notice = FormatLocalizedNotice(fallback, args);
                if (notice) RecordChat(mode, *notice, 0x00ffff00u, kChatChannelSystem,
                    {ro::chat::NoticeRoute::Normal, ro::chat::NoticeType::None, {}});
            }
            const auto& position = world.m_player->m_pos;
            PlayWave("effect\\number_change.wav", position.x, 0.0f, position.z, 250, 40, 1.0f);
        }
    }

    if (IsGravityAid(aid) && !IsGravityAid(g_session.m_aid)) return;
    if (auto* pc = dynamic_cast<CPc*>(actor)) {
        pc->m_pk_rank = rank;
        pc->m_pk_total = total;
    } else if (auto* granny = dynamic_cast<CGrannyPc*>(actor)) {
        granny->m_pk_rank = rank;
        granny->m_pk_total = total;
    }

    actor->RemoveEffectById(kPvpTopRankEffect);
    if (rank >= 1 && rank <= 10) {
        if (auto* effect = actor->LaunchEffect(kPvpTopRankEffect)) {
            effect->SendMsg(actor, 44, rank, 0, 0);
        }
    }
}

void HandlePvpPoints(CGameMode& mode, const PacketView& packet)
{
    if (!packet.data || packet.packetLength != 22) return;

    const auto wins = std::to_string(static_cast<s32>(ReadLE32(packet.data + 10)));
    const auto losses = std::to_string(static_cast<s32>(ReadLE32(packet.data + 14)));
    const auto points = std::to_string(static_cast<s32>(ReadLE32(packet.data + 18)));
    const NoticeArguments args{{'d', wins}, {'d', losses}, {'d', points}};
    constexpr auto fallback = "Wins: %d, losses: %d, PvP points: %d.";
    ro::UiMessageStrings strings;
    strings.Load();
    auto notice = FormatLocalizedNotice(strings.Get(853, fallback), args);
    if (!notice) notice = FormatLocalizedNotice(fallback, args);
    if (!notice) return;

    g_windowMgr.SendMsg(3, 0, 0);
    RecordChat(mode, *notice, 0x0000ffffu, kChatChannelSystem,
        {ro::chat::NoticeRoute::Normal, ro::chat::NoticeType::None, {}});
}

void HandleLegacyRanking(CGameMode& mode, const PacketView& packet)
{
    if (!packet.data) return;
    const char* name = nullptr;
    u32 headingColor = 0x009b9b9b;
    u32 rowColor = 0x00cdcdcd;
    unsigned messageId = 0;
    switch (packet.packetId) {
    case 0x0219: name = "Blacksmith"; break;
    case 0x021A: name = "Alchemist"; headingColor = 0x009bcd9b; rowColor = 0x00cdffcd; break;
    case 0x0226: name = "Taekwon"; headingColor = 0x009b9bcd; rowColor = 0x00cdcdff; break;
    case 0x0238: name = "Killer"; break;
    case 0x021B: name = "Blacksmith"; messageId = 901; break;
    case 0x021C: name = "Alchemist"; rowColor = 0x00cdffcd; messageId = 902; break;
    case 0x0224: name = "Taekwon"; rowColor = 0x00cdcdff; messageId = 926; break;
    case 0x0236: name = "Slayer"; messageId = 953; break;
    default: return;
    }

    const ro::chat::NoticeSource transcript{ro::chat::NoticeRoute::Normal, ro::chat::NoticeType::None, {}};
    if (messageId) {
        if (packet.packetLength != 10) return;
        const auto gained = std::to_string(static_cast<s32>(ReadLE32(packet.data + 2)));
        const auto total = std::to_string(ReadLE32(packet.data + 6));
        ro::UiMessageStrings strings;
        strings.Load();
        auto message = strings.Get(messageId, "");
        const auto first = message.find("%d");
        const auto second = first == std::string::npos ? first : message.find("%d", first + 2);
        if (second != std::string::npos) {
            message.replace(second, 2, total);
            message.replace(first, 2, gained);
        } else {
            message = "[Point] You have been rewarded with " + gained + " " + name
                + " rank points. Your point total is " + total + ".";
        }
        RecordChat(mode, message, rowColor, kChatChannelSystem, transcript);
        return;
    }

    constexpr size_t rowCount = 10;
    constexpr size_t nameWidth = 24;
    constexpr size_t pointsOffset = 2 + rowCount * nameWidth;
    if (packet.packetLength != pointsOffset + rowCount * sizeof(u32)) return;
    RecordChat(mode, std::string("--- ") + name + " Rank ---", headingColor, kChatChannelSystem, transcript);
    for (size_t row = 0; row < rowCount; ++row) {
        const auto character = ExtractFixedPacketString(packet, 2 + row * nameWidth, nameWidth);
        const auto points = ReadLE32(packet.data + pointsOffset + row * sizeof(u32));
        char line[96];
        std::snprintf(line, sizeof(line), "%s[ %u ] %16s  :  %4u POINT", row == 9 ? "" : " ",
            static_cast<unsigned>(row + 1), character.c_str(), static_cast<unsigned>(points));
        RecordChat(mode, line, rowColor, kChatChannelSystem, transcript);
    }
    RecordChat(mode, "--------------------", headingColor, kChatChannelSystem, transcript);
}

void HandleDivorceNotice(CGameMode& mode, const PacketView& packet)
{
    if (!packet.data || packet.packetLength != 26) return;
    const auto partner = ExtractFixedPacketString(packet, 2, 24);
    const std::string_view player = g_session.GetPlayerName();
    if (player.empty() || partner.empty()) return;
    if (mode.m_recallPartnerName == partner) mode.m_recallPartnerName.clear();

    constexpr const char* fallback = "%s and %s have divorced from each other.";
    const NoticeArguments names{{'s', player}, {'s', partner}};
    ro::UiMessageStrings strings;
    strings.Load();
    auto notice = FormatLocalizedNotice(strings.Get(836, fallback), names);
    if (!notice) notice = FormatLocalizedNotice(fallback, names);
    if (!notice) return;
    g_windowMgr.SendMsg(3, 0, 0, 0, 0);
    g_windowMgr.SendMsg(1, reinterpret_cast<msgparam_t>(notice->c_str()), 16776960);
}

void HandleAdoptionResult(CGameMode&, const PacketView& packet)
{
    if (!packet.data || packet.packetLength != 6) return;
    const auto result = ReadLE32(packet.data + 2);
    constexpr unsigned ids[] = {899, 900, 916};
    constexpr const char* fallback[] = {
        "You cannot adopt more than 1 child.",
        "You must be at least character level 70 in order to adopt someone.",
        "You cannot adopt a married person."
    };
    if (result >= std::size(ids)) return;
    ro::UiMessageStrings strings;
    strings.Load();
    const auto notice = strings.Get(ids[result], fallback[result]);
    g_windowMgr.SendMsg(1, reinterpret_cast<msgparam_t>(notice.c_str()), 10198015);
}

void HandleAdoptionInvitation(CGameMode& mode, const PacketView& packet)
{
    if (!packet.data || packet.packetLength != 34) return;
    mode.ReceiveAdoptionInvitation(ReadLE32(packet.data + 2), ReadLE32(packet.data + 6),
        ExtractFixedPacketString(packet, 10, 24));
}

void HandleUserCount(CGameMode&, const PacketView& packet)
{
    if (!packet.data || packet.packetLength != 6) return;
    ro::UiMessageStrings strings;
    strings.Load();
    std::string message;
    if (g_serviceType == ServiceChina && !IsGravityAid(g_session.m_aid)) {
        const u16 count = ReadLE16(packet.data + 2);
        const unsigned index = count <= 1000 ? 0 : count <= 3000 ? 1
            : count <= 6000 ? 2 : count <= 10000 ? 3 : 4;
        constexpr const char* populations[] = {"Very low population.", "Low population.",
            "Normal population.", "High population.", "Very high population."};
        message = strings.Get(825 + index, populations[index]);
        if (message.empty()) message = populations[index];
    } else {
        const auto count = std::to_string(ReadLE32(packet.data + 2));
        const auto formatted = FormatLocalizedNotice(strings.Get(178, "There are %d Players Currently Connected."),
            {{'d', count}});
        message = formatted.value_or("There are " + count + " Players Currently Connected.");
    }
    g_windowMgr.SendMsg(3, 0, 0, 0, 0);
    g_windowMgr.SendMsg(1, reinterpret_cast<msgparam_t>(message.c_str()), 0xffff);
}

void HandleWeaponRefineResult(CGameMode&, const PacketView& packet)
{
    if (!packet.data || packet.packetLength != 8) return;
    const auto result = ReadLE32(packet.data + 2);
    const auto id = ReadLE16(packet.data + 6);
    if (result > 3 || !id) return;
    constexpr const char* fallback[] = {"Weapons upgraded: %s", "Weapon upgrade failed: %s",
        "You cannot upgrade %s until you level up your Upgrade Weapon skill.",
        "You lack a necessary item %s to upgrade this weapon."};
    constexpr u32 colors[] = {0x00ffff00, 0x00cdcd00, 0x00c8c8ff, 0x00c8c8ff};
    ITEM_INFO item{};
    item.SetItemId(id);
    item.m_isIdentified = 1;
    const std::string name = item.GetItemName();
    const NoticeArguments args{{'s', name}};
    ro::UiMessageStrings strings;
    strings.Load();
    auto text = strings.Get(911 + result, fallback[result]);
    // The bundled table repeats the success text for result 1, which destroys the weapon.
    if (result == 1 && text == strings.Get(911, fallback[0])) {
        text = fallback[1];
    }
    auto notice = FormatLocalizedNotice(text, args);
    if (!notice) notice = FormatLocalizedNotice(fallback[result], args);
    if (notice) g_windowMgr.PushSourceChatEvent(notice->c_str(), colors[result], 6,
        ro::chat::NoticeRoute::Normal, ro::chat::NoticeType::None);
}

void HandleFriendAdd(CGameMode&, const PacketView& packet)
{
    if (!packet.data || packet.packetLength != 36) {
        return;
    }
    const auto result = ReadLE16(packet.data + 2);
    if (result > 3) return;
    const auto name = ExtractFixedPacketString(packet.data + 12, 24);
    if (result != 2 && name.empty()) return;
    if (result == 0) {
        FRIEND_INFO info{};
        info.isValid = 1;
        info.AID = ReadLE32(packet.data + 4);
        info.GID = ReadLE32(packet.data + 8);
        info.characterName = name;
        info.state = 0;
        if (!g_session.AddFriendToList(info)) return;
        g_session.RefreshFriendUI();
    }
    static constexpr unsigned ids[] = {821, 822, 819, 820};
    static constexpr const char* fallback[] = {"You have become friends with (%s).",
        "(%s) does not want to be friends with you.", "Your Friend List is full.",
        "(%s)'s Friend List is full."};
    const NoticeArguments namedArguments{{'s', name}};
    const auto args = result == 2 ? NoticeArguments{} : namedArguments;
    ro::UiMessageStrings strings;
    strings.Load();
    auto notice = FormatLocalizedNotice(strings.Get(ids[result], fallback[result]), args);
    if (!notice) notice = FormatLocalizedNotice(fallback[result], args);
    if (notice) {
        g_windowMgr.SendMsg(3, 0, 0, 0, 0);
        g_windowMgr.SendMsg(1, reinterpret_cast<msgparam_t>(notice->c_str()), result == 0 ? 16776960 : 255);
    }
}

void HandleFriendDelete(CGameMode&, const PacketView& packet)
{
    if (!packet.data || packet.packetLength != 10) {
        return;
    }

    const u32 aid = ReadLE32(packet.data + 2);
    const u32 cid = ReadLE32(packet.data + 6);
    if (aid && cid && g_session.DeleteFriendFromList(aid, cid)) {
        g_session.RefreshFriendUI(true);
    }
}

void HandleFriendRequest(CGameMode& mode, const PacketView& packet)
{
    if (!packet.data || packet.packetLength != 34) return;
    const u32 aid = ReadLE32(packet.data + 2);
    const u32 cid = ReadLE32(packet.data + 6);
    const std::string friendName = ExtractFixedPacketString(packet.data + 10, 24);
    if (!aid || !cid || friendName.empty()) return;
    if (IsNameYellow(g_session.m_aid) || g_session.m_isNoTrade) {
        ro::commerce::SendFriendInvitationReply(aid, cid, false);
        return;
    }
    if (ro::commerce::Receive(mode, packet)) {
        mode.CloseFriendInvitation();
        mode.UpdateFriendInvitation();
    }
}

void HandlePartyBookingRegistration(CGameMode& mode, const PacketView& packet)
{
    if (!packet.data || packet.packetLength != 4 || !g_session.m_partyBookingRegistrationPending) {
        return;
    }
    g_session.m_partyBookingRegistrationPending = false;
    const char* notice = "Party booking returned an unknown registration result.";
    switch (ReadLE16(packet.data + 2)) {
    case 0: notice = "Party booking registered."; break;
    case 1: notice = "Party booking registration failed."; break;
    case 2: notice = "A party booking is already registered."; break;
    }
    RecordChat(mode, notice, ro::chat::ColorRefToUiRgb(6619135u), kChatChannelSystem,
        {ro::chat::NoticeRoute::Normal, ro::chat::NoticeType::None, {}});
}

void RecordInstanceNotice(CGameMode& mode, int id, const char* fallback)
{
    ro::UiMessageStrings strings;
    strings.Load();
    RecordChat(mode, strings.Get(id, fallback), ro::chat::ColorRefToUiRgb(6619135u), kChatChannelSystem,
        {ro::chat::NoticeRoute::Normal, ro::chat::NoticeType::None, {}});
}

void HandleInstanceReservation(CGameMode&, const PacketView& packet)
{
    if (!packet.data || packet.packetLength != 65) {
        return;
    }
    g_session.m_instanceStatus = {CSession::InstanceStatus::Phase::Waiting,
        ExtractFixedPacketString(packet, 2, 61), static_cast<s16>(ReadLE16(packet.data + 63))};
    g_windowMgr.SetInstanceWindowVisible(true);
}

void HandleInstanceQueuePosition(CGameMode& mode, const PacketView& packet)
{
    if (!packet.data || packet.packetLength != 4) {
        return;
    }
    auto& status = g_session.m_instanceStatus;
    const s16 position = static_cast<s16>(ReadLE16(packet.data + 2));
    if (position < 0) {
        status = {};
        g_windowMgr.DeleteWindow(g_windowMgr.m_instanceWnd);
        RecordInstanceNotice(mode, 1345, "The Memorial Dungeon reservation has been canceled.");
    } else if (!status.name.empty()) {
        status.phase = CSession::InstanceStatus::Phase::Waiting;
        status.queuePosition = position;
        status.expiration = status.idleDeadline = 0;
        g_windowMgr.SetInstanceWindowVisible(true);
    }
}

void HandleInstanceStatus(CGameMode&, const PacketView& packet)
{
    if (!packet.data || packet.packetLength != 71) {
        return;
    }
    const u32 idleDeadline = ReadLE32(packet.data + 67);
    using Phase = CSession::InstanceStatus::Phase;
    const auto phase = idleDeadline ? Phase::Ready : Phase::Active;
    const auto& previous = g_session.m_instanceStatus;
    auto name = ExtractFixedPacketString(packet, 2, 61);
    const bool show = previous.name != name || previous.phase != phase || phase != Phase::Active || previous.showWindow;
    g_session.m_instanceStatus = {phase,
        std::move(name), 0, ReadLE32(packet.data + 63), idleDeadline};
    g_windowMgr.SetInstanceWindowVisible(show);
}

void HandleInstanceNotification(CGameMode& mode, const PacketView& packet)
{
    if (!packet.data || packet.packetLength != 10) {
        return;
    }
    auto& status = g_session.m_instanceStatus;
    using Phase = CSession::InstanceStatus::Phase;
    const u32 type = ReadLE32(packet.data + 2);
    if (type == 0) {
        if (status.phase == Phase::Ready || status.phase == Phase::Active) {
            const auto previous = status.phase;
            status.idleDeadline = ReadLE32(packet.data + 6);
            status.phase = status.idleDeadline ? Phase::Ready : Phase::Active;
            g_windowMgr.SetInstanceWindowVisible(previous != status.phase || status.phase != Phase::Active || status.showWindow);
        }
        return;
    }
    if (type > 4) {
        return;
    }
    status = {};
    g_windowMgr.DeleteWindow(g_windowMgr.m_instanceWnd);
    constexpr const char* notices[] = {
        "The Memorial Dungeon duration expired; it has been destroyed.",
        "The Memorial Dungeon's entry time limit expired; it has been destroyed.",
        "The Memorial Dungeon has been removed."
    };
    if (type <= 3) {
        RecordInstanceNotice(mode, 1345 + static_cast<int>(type), notices[type - 1]);
    }
}

void HandleBattlefieldChat(CGameMode& mode, const PacketView& packet)
{
    constexpr size_t textOffset = 32;
    constexpr size_t maxTextBytes = 256; // Selected server CHAT_SIZE_MAX, including NUL.
    if (!packet.data || packet.packetLength <= textOffset || packet.packetLength > textOffset + maxTextBytes
        || ReadLE16(packet.data + 2) != packet.packetLength || packet.data[packet.packetLength - 1] != 0) {
        return;
    }

    const u32 aid = ReadLE32(packet.data + 4);
    if (std::find(g_session.m_exAidList.begin(), g_session.m_exAidList.end(), aid)
        != g_session.m_exAidList.end()) {
        return;
    }

    const auto message = DecodeNamedChatText(ExtractPacketString(packet, textOffset));
    if (message.empty()) {
        return;
    }
    if (aid) {
        mode.m_aidList[aid] = GetTickCount();
    }
    if (const u32 colorRef = GetSpecificNameColorRef(aid)) {
        RecordChat(mode, message, ro::chat::ColorRefToUiRgb(colorRef), kChatChannelBattlefield,
            {ro::chat::NoticeRoute::Normal, ro::chat::NoticeType::None, {}});
    } else if (g_session.m_isNoTalkMsg != 1 && g_session.m_isNoTalkMsg2 != 1) {
        RecordChat(mode, message, ro::chat::ColorRefToUiRgb(10158335u), kChatChannelBattlefield,
            {ro::chat::NoticeRoute::Normal, ro::chat::NoticeType::Chat, {}});
    }
    if (mode.m_world && aid) {
        auto* speaker = aid == g_session.m_aid ? mode.m_world->m_player : mode.m_world->GetGameActorByAID(aid);
        ApplyActorChatBubble(speaker, message);
    }
    if (g_session.m_isSaveChat) {
        mode.WriteSourceChat(message);
    }
}

void HandleBattlegroundCamp(CGameMode& mode, const PacketView& packet)
{
    if (!packet.data || packet.packetLength != 32) {
        return;
    }

    const u32 aid = ReadLE32(packet.data + 2);
    const u16 camp = ReadLE16(packet.data + 30);
    if (aid && aid == g_session.m_aid) {
        mode.m_battlegroundCamp = camp;
        if (mode.m_world && mode.m_world->m_player) {
            mode.m_world->m_player->m_camp = camp;
        }
    } else if (aid && mode.m_world) {
        if (auto* actor = mode.m_world->GetGameActorByAID(aid)) {
            actor->m_camp = camp;
        }
    }
}

void HandleBattlegroundScore(CGameMode& mode, const PacketView& packet)
{
    if (!packet.data || packet.packetLength != 6) {
        return;
    }

    mode.m_battlegroundScoreA = static_cast<s16>(ReadLE16(packet.data + 2));
    mode.m_battlegroundScoreB = static_cast<s16>(ReadLE16(packet.data + 4));
    char message[64];
    std::snprintf(message, sizeof(message), "[ Camp A = %d , Camp B = %d ]",
        mode.m_battlegroundScoreA, mode.m_battlegroundScoreB);
    RecordChat(mode, message, ro::chat::ColorRefToUiRgb(13158600u), kChatChannelSystem,
        {ro::chat::NoticeRoute::Normal, ro::chat::NoticeType::None, {}});
}

void HandleBattlegroundPosition(CGameMode& mode, const PacketView& packet)
{
    if (!packet.data || packet.packetLength != 36) {
        return;
    }

    const u32 aid = ReadLE32(packet.data + 2);
    if (!aid || aid == g_session.m_aid) {
        return;
    }

    const int x = static_cast<s16>(ReadLE16(packet.data + 32));
    const int y = static_cast<s16>(ReadLE16(packet.data + 34));
    if (x == -1 && y == -1) {
        mode.m_battlegroundPosList.erase(aid);
    } else if (x >= 0 && y >= 0) {
        constexpr u32 kBattlegroundMarkerColor = 0x006EDBFFu;
        mode.m_battlegroundPosList[aid] = {x, y, kBattlegroundMarkerColor};
    }
}

void HandleBattlegroundHp(CGameMode& mode, const PacketView& packet)
{
    if (!packet.data || packet.packetLength != 34 || !mode.m_world) {
        return;
    }

    const u32 aid = ReadLE32(packet.data + 2);
    if (!aid || aid == g_session.m_merGID) {
        return;
    }

    const int hp = static_cast<s16>(ReadLE16(packet.data + 30));
    const int maxHp = static_cast<s16>(ReadLE16(packet.data + 32));
    if (hp < 0 || maxHp <= 0) {
        return;
    }
    if (auto* actor = mode.m_world->GetGameActorByAID(aid)) {
        actor->SendMsg(0, 34, hp, maxHp, 0);
        actor->m_bIsMemberAndVisible = 0;
    }
}

void HandleAckWhisper(CGameMode& mode, const PacketView& packet)
{
    if(!packet.data || packet.packetLength!=3)return;
    const auto reply = CRagConnection::instance()->ConsumeWhisperReply();
    if (!reply) return;
    const u8 status = packet.data[2];
    const auto& target = reply->target;
    if (target.empty()) {
        if (status <= 1 && mode.m_hiddenWhisperAcknowledgements > 0) {
            --mode.m_hiddenWhisperAcknowledgements;
            return;
        }
        const char* const message = status == 0 ? "A whisper was delivered."
            : status == 1 ? "A whisper could not find its recipient."
            : status == 2 ? "A whisper was refused by its recipient."
            : status == 3 ? "A whisper recipient refuses all whispers." : "A whisper failed.";
        RecordChat(mode, message, 0xffff00, kChatChannelWhisper,
            {ro::chat::NoticeRoute::Normal, ro::chat::NoticeType::Whisper, {}});
        return;
    }
    if(status==0){
        const auto body = DecodeTaggedChatText(reply->text, 0);
        const auto text=std::string(g_session.GetPlayerName())+" : "+body;
        if(g_windowMgr.AddWhisperChatToWhisperWnd(target,text,0x7800))return;
        const bool bracket=g_session.IsFriendName(target.c_str()) || g_session.IsGuildMember(target.c_str());
        const auto message=std::string(bracket?"[ To ":"( To ")+ro::DecodeSourceName(target)+(bracket?" ] : ":" ) : ")+body;
        if(mode.m_hiddenWhisperAcknowledgements>0)--mode.m_hiddenWhisperAcknowledgements;
        else {g_windowMgr.SendMsg(3,0,0);
            RecordChat(mode,message,0xffff00,kChatChannelWhisper,{ro::chat::NoticeRoute::Normal,ro::chat::NoticeType::Whisper,target});}
        mode.WriteSourceChat(message);
    }else {
        if(status==1 && mode.m_hiddenWhisperAcknowledgements>0){--mode.m_hiddenWhisperAcknowledgements;return;}
        const int id=status==2?149:status==3?150:148;
        ro::UiMessageStrings table;table.Load();const auto label=table.Get(id,status==2?"Whispers are not accepted.":status==3?"All whispers are refused.":"Character not found.");
        const auto message="("+ro::DecodeSourceName(target)+")"+label;
        if(!g_windowMgr.AddWhisperChatToWhisperWnd(target,message,0x7800))
            RecordChat(mode,message,0xffff00,kChatChannelWhisper,{ro::chat::NoticeRoute::Normal,ro::chat::NoticeType::Whisper,{}});
        if(status>3)mode.WriteSourceChat(message);
    }
}

#include "ChatIgnorePacketHandlers.inc"

void HandleBroadcast(CGameMode& mode, const PacketView& packet)
{
    // Ref: Zc_Broadcast (0x009A), Zc_Broadcast2 (0x01C3)
    if (!packet.data || packet.packetLength < 5) {
        return;
    }

    const BroadcastPayload payload = ParseBroadcastPayload(packet);
    if (payload.text.empty()) {
        return;
    }

    g_windowMgr.SendMsg(3, 0, 0, 0, 0);
    const int fontPixels = !ro::net::IsActiveColoredBroadcastPacket(packet.packetId) && mode.m_broadcastNotice
        ? mode.m_broadcastNotice->GetFontPixels() : payload.fontPixels;
    mode.m_broadCastTick = GetTickCount();
    mode.ShowBroadcastNotice(payload.text, payload.color, fontPixels, timeGetTime());
    RecordChat(mode, payload.text, payload.color, kChatChannelBroadcast, payload.siege
        ? ro::chat::NoticeSource{ro::chat::NoticeRoute::Normal, ro::chat::NoticeType::Siege, {}}
        : ro::chat::NoticeSource{ro::chat::NoticeRoute::NormalAndCommand, ro::chat::NoticeType::None, {}});
}

void HandleSpecialItemObtain(CGameMode& mode, const PacketView& packet)
{
    constexpr size_t nameLength = 24;
    constexpr size_t characterOffset = 8;
    constexpr size_t monsterLengthOffset = characterOffset + nameLength;
    constexpr size_t monsterOffset = monsterLengthOffset + 1;
    if (!packet.data || packet.packetLength < monsterLengthOffset
        || ReadLE16(packet.data + 2) != packet.packetLength || packet.data[7] != nameLength) return;

    const auto kind = packet.data[4];
    const auto itemId = ReadLE16(packet.data + 5);
    if (!itemId) return;
    std::string monster;
    if (kind == 1) {
        // The selected emitter counts the length byte as part of the 24-byte tail.
        if (packet.packetLength != monsterLengthOffset + nameLength || packet.data[monsterLengthOffset] != nameLength) return;
        monster = ExtractFixedPacketString(packet, monsterOffset, nameLength - 1);
        if (monster.empty()) return;
    } else if (kind != 2 || packet.packetLength != monsterLengthOffset) {
        return;
    }

    const auto character = ExtractFixedPacketString(packet, characterOffset, nameLength);
    if (character.empty()) return;
    const auto item = g_ttemmgr.GetDisplayName(itemId, true, false);
    std::string message = character + " obtained " + item;
    if (!monster.empty()) message += " from " + monster;
    else message += " from an NPC";
    message += '.';
    mode.m_broadCastTick = GetTickCount();
    RecordChat(mode, message, 0x0000FFFF, kChatChannelBroadcast,
        {ro::chat::NoticeRoute::Normal, ro::chat::NoticeType::None, {}});
}

void RequestTransitionMode(const MapTransitionServices* services, int modeType, const char* worldName)
{
    if (services && services->requestMode) {
        services->requestMode(modeType, worldName);
    } else {
        g_modeMgr.Switch(modeType, worldName);
    }
}

void ReturnToLoginMode(const MapTransitionServices* services = nullptr)
{
    ClearPendingDisconnectAction();
    g_session.ClearInventoryItems();
    if (auto* detail = g_windowMgr.m_itemInfoWnd) {
        detail->OnBoundOwnerReset(ItemInfoSource::Inventory);
    }
    g_windowMgr.RefreshInventoryItemBindings();
    g_windowMgr.ClearChatEvents();
    CRagConnection::instance()->Disconnect();
    RequestTransitionMode(services, 0, "");
}

} // namespace

#if defined(RO_PACKET_REPLAY_TESTS)
bool ReplaySendMapLoadEndAckPacket()
{
    return SendLoadEndAckPacket();
}
#endif

void ReturnToLoginModeWithStatus(const char* status)
{
    if (status && status[0] != '\0') {
        SetPendingLoginStatus(status);
    }
    ReturnToLoginMode();
}

bool ApplyDisconnectTimeoutFallback(PendingDisconnectAction expiredAction)
{
    if (expiredAction == PendingDisconnectAction::None) {
        return false;
    }
    ClearPendingDisconnectAction();
    g_session.m_pendingReturnToCharSelect =
        expiredAction == PendingDisconnectAction::ReturnToCharSelect ? 1 : 0;
    ReturnToLoginModeWithStatus("Login: disconnect timed out.");
    return true;
}

void ApplyPendingLocalCartState(CGameMode& mode)
{
    if (!mode.m_world || !mode.m_world->m_player) {
        return;
    }

    ApplyLocalCartStateToActor(mode.m_world->m_player);
}

void PrimeLocalCartStateFromEffectState(int effectState)
{
    UpdateKnownLocalCartState(IsEffectStatePushCart(effectState), effectState);
}

bool IsKnownLocalCartActive()
{
    return g_localCartInfoKnown && (g_localCartEffectStateMask & kEffectStatePushCartMask) != 0;
}

bool BeginPendingDisconnectAction(PendingDisconnectAction action)
{
    if (action == PendingDisconnectAction::None
        || g_pendingDisconnectAction != PendingDisconnectAction::None) {
        return false;
    }
    g_pendingDisconnectAction = action;
    g_pendingDisconnectStartTick = 0;
    return true;
}

void MarkPendingDisconnectActionSent(u32 startTick)
{
    if (g_pendingDisconnectAction != PendingDisconnectAction::None) {
        g_pendingDisconnectStartTick = startTick;
    }
}

PendingDisconnectAction GetPendingDisconnectAction()
{
    return g_pendingDisconnectAction;
}

PendingDisconnectAction GetExpiredDisconnectAction(bool receiveDrained, u32 nowTick)
{
    if (!receiveDrained || g_pendingDisconnectAction == PendingDisconnectAction::None) {
        return PendingDisconnectAction::None;
    }
    if (static_cast<u32>(nowTick - g_pendingDisconnectStartTick) < kDisconnectAckTimeoutMs) {
        return PendingDisconnectAction::None;
    }
    return g_pendingDisconnectAction;
}

bool ApplyDisconnectTimeoutAfterPacketLoop(const GameModePacketLoopResult& packetLoop, u32 nowTick)
{
    if (packetLoop.modeOperationRequested) {
        return false;
    }
    const PendingDisconnectAction expiredAction = GetExpiredDisconnectAction(
        packetLoop.receiveDrained,
        nowTick);
    return ApplyDisconnectTimeoutFallback(expiredAction);
}

void ClearPendingDisconnectAction()
{
    g_pendingDisconnectAction = PendingDisconnectAction::None;
    g_pendingDisconnectStartTick = 0;
}

DisconnectAckDecision DecideDisconnectAck(PendingDisconnectAction action, u16 result)
{
    if (result == 1 && action != PendingDisconnectAction::None) {
        return DisconnectAckDecision::Refused;
    }
    if (result == 0 && action == PendingDisconnectAction::ExitToWindows) {
        return DisconnectAckDecision::ExitToWindows;
    }
    return DisconnectAckDecision::Ignore;
}

bool IsReturnToCharSelectAck(PendingDisconnectAction action, u8 result)
{
    return action == PendingDisconnectAction::ReturnToCharSelect && result == 1;
}

namespace {

void ReturnToLoginAfterMapRefusal(const PacketView& packet, const char* reason)
{
    char status[128]{};
    std::snprintf(status, sizeof(status), "Map server %s (code %u). Sign in again to retry.",
        reason, static_cast<unsigned>(packet.data[2]));
    g_session.m_pendingReturnToCharSelect = 0;
    ReturnToLoginModeWithStatus(status);
}

void HandleBanDisconnect(CGameMode& mode, const PacketView& packet)
{
    // Ref: Sc_Notify_Ban (0x0081)
    if (!packet.data || packet.packetLength < 3) {
        return;
    }
    if (mode.IsAwaitingMapReconnect()) {
        ReturnToLoginAfterMapRefusal(packet, "denied world authentication");
        return;
    }

    const u8 reason = packet.data[2];
    DbgLog("[GameMode] SC_NOTIFY_BAN: code=%u\n", static_cast<unsigned int>(reason));
    const char* status = nullptr;
    switch (reason) {
    case 1: status = "Disconnected by map server: the server is closed."; break;
    case 2: status = "Disconnected by map server: someone else signed in with this account."; break;
    case 3: status = "Disconnected by map server: the connection timed out."; break;
    case 4: status = "Disconnected by map server: the server is full."; break;
    case 5: status = "Disconnected by map server: this account does not meet the age requirement."; break;
    case 8: status = "Disconnected by map server: the previous session is still online."; break;
    case 9: status = "Disconnected by map server: too many connections from this IP address."; break;
    case 10: status = "Disconnected by map server: the account's paid time ran out."; break;
    case 15: status = "Forced disconnect by map server (code 15)."; break;
    }

    // The reference acknowledges forced disconnects with a dialog only for Taiwan.
    const bool showErrorDialog = reason != 15 || g_serviceType == ServiceTaiwan;
    if (status) {
        SetPendingLoginStatus(status, showErrorDialog);
    } else {
        const auto fallback = "Disconnected by map server (code "
            + std::to_string(static_cast<unsigned int>(reason)) + ").";
        SetPendingLoginStatus(fallback.c_str(), showErrorDialog);
    }
    ReturnToLoginMode();
}

void HandleRestartAck(CGameMode&, const PacketView& packet)
{
    // Ref: Zc_Restart_Ack (0x00B3) disconnects and switches to login on type 1.
    if (!packet.data || packet.packetLength < 3) {
        return;
    }

    const PendingDisconnectAction pendingAction = GetPendingDisconnectAction();
    if (pendingAction == PendingDisconnectAction::ReturnToCharSelect && packet.data[2] == 0) {
        ClearPendingDisconnectAction();
        g_windowMgr.PushSourceChatEvent(
            "The character server refused the character-select request.",
            0x00FF4040u,
            kChatChannelSystem, ro::chat::NoticeRoute::Normal, ro::chat::NoticeType::None);
        return;
    }
    if (!IsReturnToCharSelectAck(pendingAction, packet.data[2])) {
        DbgLog("[GameMode] ignored 0x00B3 type=%u pending=%d\n",
            static_cast<unsigned int>(packet.data[2]),
            static_cast<int>(pendingAction));
        return;
    }

    ClearPendingDisconnectAction();
    g_session.m_pendingReturnToCharSelect = 1;
    ReturnToLoginMode();
}

void HandleDisconnectAck(CGameMode&, const PacketView& packet)
{
    if (!packet.data || packet.packetLength < 4) {
        DbgError("[GameMode] ignored truncated 0x018B packet len=%u\n",
            static_cast<unsigned int>(packet.packetLength));
        return;
    }

    const u16 result = ReadLE16(packet.data + 2);
    const PendingDisconnectAction action = GetPendingDisconnectAction();
    switch (DecideDisconnectAck(action, result)) {
    case DisconnectAckDecision::Refused:
        ClearPendingDisconnectAction();
        g_windowMgr.PushSourceChatEvent(
            "The server refused the disconnect request.",
            0x00FF4040u,
            kChatChannelSystem, ro::chat::NoticeRoute::Normal, ro::chat::NoticeType::None);
        break;
    case DisconnectAckDecision::ExitToWindows:
        ClearPendingDisconnectAction();
        g_session.m_pendingReturnToCharSelect = 0;
        CRagConnection::instance()->Disconnect();
        g_modeMgr.Quit();
        break;
    case DisconnectAckDecision::Ignore:
        DbgLog("[GameMode] ignored 0x018B result=%u pending=%d\n",
            static_cast<unsigned int>(result),
            static_cast<int>(action));
        break;
    }
}

void HandleLoginAccept(CGameMode&, const PacketView& packet)
{
    // AC_ACCEPT_LOGIN (0x0069)
    // [0..1] type, [2..3] len, [4..7] authCode, [8..11] aid, [38] sex
    if (!packet.data || packet.packetLength < 39) {
        return;
    }

    g_session.m_authCode = ReadLE32(packet.data + 4);
    g_session.m_aid      = ReadLE32(packet.data + 8);
    g_session.m_sex      = packet.data[38];
}

void HandleLoginRefuse(CGameMode& mode, const PacketView& packet)
{
    // Map connection validation can also send AC_REFUSE_LOGIN.
    if (mode.IsAwaitingMapReconnect()) {
        if (packet.data && packet.packetLength >= 3) {
            ReturnToLoginAfterMapRefusal(packet, "rejected the world-entry request");
        }
        return;
    }
    if (packet.packetId == 0x006A) {
        g_session.m_authCode = 0;
        g_session.m_aid = 0;
    }
}

void HandleMapChange(CGameMode& mode, const PacketView& packet)
{
    MapChangeInfo info;
    if (!ParseMapChangePacket(packet, info)) {
        return;
    }

    // Targets belong to the outgoing scene, including while a new map server authenticates.
    RetirePlayerActionsForMapChange(mode);
    mode.ClearNpcProgress();
    mode.m_compassPosList.clear();
    mode.m_bossMapPosition = {-1, -1};
    mode.ResetBattlegroundMapState();
    mode.ClearGmAccountNameRequests();
    const bool sameMapAlreadyLoaded = !info.hasServerMove && IsSameMapAlreadyLoaded(mode, info);
    ro::commerce::CloseTransactions(!info.hasServerMove);
    g_session.ClearNpcShopState(info.hasServerMove);
    g_windowMgr.CloseNpcShopWindows();
    mode.CloseFriendInvitation();
    mode.ClearAdoptionInvitation();
    mode.ClearCraftingSelection();
    mode.ClearItemComposition();
    mode.ClearItemIdentification();
    mode.m_gmStatusRequest = {};
    mode.m_waitingItemThrowAck = 0;
    mode.m_waitingWearEquipAck = 0;
    mode.m_waitingTakeoffEquipAck = 0;
    if (auto* input = g_windowMgr.m_npcInputWnd;
        input && (input->IsGameNumberPromptFor(CGameMode::GameMsg_RequestDropInventoryItem)
            || input->IsGameNumberPromptFor(CGameMode::GameMsg_ConfirmMannerAdjustment))) {
        input->HideInput();
    }
    g_windowMgr.ClosePlayerContextMenu();
    ApplyMapChangeSessionState(info);

    DbgLog("[GameMode] map change packet=0x%04X map='%s' pos=%d,%d serverMove=%d\n",
        packet.packetId,
        g_session.m_curMap,
        info.x,
        info.y,
        info.hasServerMove ? 1 : 0);

    if (sameMapAlreadyLoaded) {
        ro::commerce::ResetForMapEntry(true);
        PrepareSameMapWarpReuse(mode);
        const bool sentLoadAck = SendLoadEndAckPacket();
        mode.m_sentLoadEndAck = sentLoadAck ? 1 : 0;
        mode.m_mapLoadingAckTick = GetTickCount();
        mode.m_lastActorBootstrapPacketTick = mode.m_mapLoadingAckTick;
        if (!sentLoadAck) {
            mode.m_mapLoadingStartTick = mode.m_mapLoadingAckTick;
            mode.m_mapLoadingStage = CGameMode::MapLoading_AwaitActors;
        }
        DbgLog("[GameMode] reused loaded map='%s' pos=%d,%d sentLoadAck=%d\n",
            g_session.m_curMap,
            info.x,
            info.y,
            sentLoadAck ? 1 : 0);
        return;
    }

    const MapTransitionServices* const services = mode.GetMapTransitionServices();
    if (services && services->presentLoading) {
        services->presentLoading("Loading new map...", 0.01f);
    } else {
        g_modeMgr.PresentLoadingScreen("Loading new map...", 0.01f);
    }

    // Pending request state belongs to the real transition, not the injected transport.
    if (info.hasServerMove) {
        ClearPendingDisconnectAction();
        ro::commerce::state.mailPending = false;
        ro::commerce::state.mailAttachment = {};
        ro::commerce::state.inbox = {};
        g_session.m_instanceStatus = {};
        g_session.m_questJournal = {};
        g_session.m_partyBookingRegistrationPending = false;
        g_windowMgr.DeleteWindow(g_windowMgr.m_instanceWnd);
        g_windowMgr.DeleteWindow(g_windowMgr.m_questWnd);
    }
    const bool reconnected = !info.hasServerMove
        || (services && services->reconnect
            ? services->reconnect(info.ip, info.port)
            : ReconnectForServerMove(info));
    if (!reconnected) {
        g_session.m_pendingReturnToCharSelect = 0;
        SetPendingLoginStatus("Could not reconnect to the map server. Sign in again to retry.");
        ReturnToLoginMode(services);
        return;
    }
    if (info.hasServerMove) {
        mode.m_mapLoadingStartTick = GetTickCount();
        mode.m_mapLoadingStage = CGameMode::MapLoading_AwaitReconnect;
        return;
    }

    char worldName[40] = {};
    std::snprintf(worldName, sizeof(worldName), "%s.rsw", g_session.m_curMap);
    mode.CloseAuctionSearch();
    mode.m_preserveCommerceRepliesOnMapReload = true;
    RequestTransitionMode(services, 1, worldName);
}

void HandleMapAccountEcho(CGameMode&, const PacketView& packet)
{
    if (!packet.data || packet.packetLength != 6 || g_session.m_aid == 0) {
        return;
    }
    if (ReadLE32(packet.data + 2) != g_session.m_aid) {
        g_session.m_pendingReturnToCharSelect = 0;
        ReturnToLoginModeWithStatus("Map server replied with a different account ID. Sign in again to retry.");
    }
}

void HandleAcceptEnter(CGameMode& mode, const PacketView& packet)
{
    const auto entry = ro::net::DecodeActiveMapAcceptEnter(packet.packetId, packet.data, packet.packetLength);
    if (!entry) {
        return;
    }

    g_session.SetServerTime(entry->tick);
    g_session.SetPlayerPosDir(entry->x, entry->y, entry->direction);
    if (entry->font) g_session.m_playerFont = *entry->font;

    char worldName[40] = {};
    std::snprintf(worldName, sizeof(worldName), "%s.rsw", g_session.m_curMap);
    RequestTransitionMode(mode.IsAwaitingMapReconnect() ? mode.GetMapTransitionServices() : nullptr, 1, worldName);
}

void HandleActorSpawnSkeleton(CGameMode& mode, const PacketView& packet)
{
    LogActorPacketSeenOnce(packet);
    if (mode.m_mapLoadingStage != CGameMode::MapLoading_None) {
        mode.m_lastActorBootstrapPacketTick = GetTickCount();
    }

    RuntimeActorState actorState;
    if (DecodeActorIdleOrSpawnPacket(packet, actorState)) {
        ApplyRuntimeActorState(mode, actorState);
        return;
    }

    if (ro::net::IsActiveLegacyActorSpawnPacket(packet.packetId)) {
        LogActorPacketSample("legacy actor spawn fallback", packet);
    }

    // Skeleton parse for older actor-entry packets.
    if (!packet.data || packet.packetLength < 6) {
        return;
    }

    const u32 gid = ReadLE32(packet.data + 2);
    mode.m_lastPcGid = gid;
    mode.m_aidList[gid] = GetTickCount();

    if (packet.packetLength >= 12) {
        int sx = 0, sy = 0, dx = 0, dy = 0, sdir = 0, ddir = 0;
        DecodeSrcDst(packet.data + 6, sx, sy, dx, dy, sdir, ddir);
        mode.m_actorPosList[gid] = CellPos{dx, dy};
        ApplyRuntimeActorFixPosition(mode, gid, dx, dy);
    }
}

void HandleActorMoveSkeleton(CGameMode& mode, const PacketView& packet)
{
    LogActorPacketSeenOnce(packet);
    if (mode.m_mapLoadingStage != CGameMode::MapLoading_None) {
        mode.m_lastActorBootstrapPacketTick = GetTickCount();
    }

    RuntimeActorState actorState;
    if (DecodeActorWalkingPacket(packet, actorState)) {
        ApplyRuntimeActorState(mode, actorState);
        return;
    }

    if (ro::net::IsActiveLegacyActorMovePacket(packet.packetId)) {
        LogActorPacketSample("legacy actor move fallback", packet);
    }

    if (!packet.data || packet.packetLength < 12) {
        return;
    }

    const u32 gid = ReadLE32(packet.data + 2);
    int sx = 0, sy = 0, dx = 0, dy = 0, sdir = 0, ddir = 0;
    DecodeSrcDst(packet.data + 6, sx, sy, dx, dy, sdir, ddir);

    mode.m_lastPcGid = gid;
    mode.m_aidList[gid] = GetTickCount();
    mode.m_actorPosList[gid] = CellPos{dx, dy};
    if (IsLocalPlayerActor(mode, gid)) {
        g_session.SetPlayerPosDir(dx, dy, ddir & 7);
        mode.m_attackChaseSourceCellX = dx;
        mode.m_attackChaseSourceCellY = dy;
    }
    UpdateRuntimeActorPosition(mode, gid, dx, dy, sx, sy);
}

void HandleActorMoveUpdate(CGameMode& mode, const PacketView& packet)
{
    LogActorPacketSeenOnce(packet);
    if (mode.m_mapLoadingStage != CGameMode::MapLoading_None) {
        mode.m_lastActorBootstrapPacketTick = GetTickCount();
    }

    // Ref switch case 134 (0x86): movement update with server time and packed src/dst.
    if (!packet.data || packet.packetLength < 12) {
        return;
    }

    const u32 gid = ReadLE32(packet.data + 2);
    int sx = 0, sy = 0, dx = 0, dy = 0, cellX = 0, cellY = 0;
    DecodePos2MoveData(packet.data + 6, sx, sy, dx, dy, cellX, cellY);
    // Ref Zc_Notify_Move: the walk tick is the dword after the 6-byte pos.
    const auto moveStartTime = packet.packetLength >= 16
        ? std::optional<u32>{ReadLE32(packet.data + 12)} : std::nullopt;
    if (moveStartTime) {
        g_session.UpdateServerTime(*moveStartTime);
    }

    // eAthena uses 0x0086 for any visible walking object. Keep a billboard-capable
    // shell for move-only actors, but only seed player appearance when the id falls
    // inside the account-id range used for PCs.
    const bool likelyPlayer = IsLikelyPlayerGid(gid);
    CGameActor* actor = EnsureRuntimeActor(mode, gid, true);
    static u32 s_loggedMoveUpdateCount = 0;
    if (s_loggedMoveUpdateCount < 24) {
        ++s_loggedMoveUpdateCount;
        DbgLog("[GameMode] move update gid=%u likelyPlayer=%d src=%d,%d dst=%d,%d dir=%d actor=%p pc=%d job=%d\n",
            gid,
            likelyPlayer ? 1 : 0,
            sx,
            sy,
            dx,
            dy,
            -1,
            static_cast<void*>(actor),
            actor && actor->m_isPc ? 1 : 0,
            actor ? actor->m_job : -1);
    }
    if (likelyPlayer && actor && actor->m_isPc == 0 && actor->m_job == 0) {
        SeedMoveOnlyRemotePcAppearance(actor);
    }
    if (actor) {
        if (CPc* pcActor = dynamic_cast<CPc*>(actor)) {
            pcActor->InvalidateBillboard();
        }
    }

    mode.m_lastPcGid = gid;
    mode.m_aidList[gid] = GetTickCount();
    mode.m_actorPosList[gid] = CellPos{dx, dy};

    if (IsLocalPlayerActor(mode, gid)) {
        g_session.SetPlayerPosDir(dx, dy, g_session.m_playerDir);
        mode.m_attackChaseSourceCellX = dx;
        mode.m_attackChaseSourceCellY = dy;
    }
    UpdateRuntimeActorPosition(mode, gid, dx, dy, sx, sy, moveStartTime, cellX, cellY);
}

void HandleSelfMoveAck(CGameMode& mode, const PacketView& packet)
{
    // Classic eAthena self walk acknowledgment (0x0087): start tick + packed src/dst.
    CPlayer* const player = mode.m_world ? mode.m_world->m_player : nullptr;
    if (!packet.data || packet.packetLength < 12 || !player || player->m_gid == 0) {
        return;
    }
    const u32 gid = player->m_gid;

    const u32 moveStartTime = ReadLE32(packet.data + 2);
    g_session.SetServerTime(moveStartTime);

    int sx = 0, sy = 0, dx = 0, dy = 0, cellX = 0, cellY = 0;
    DecodePos2MoveData(packet.data + 6, sx, sy, dx, dy, cellX, cellY);

    mode.m_lastPcGid = gid;
    mode.m_aidList[gid] = GetTickCount();
    mode.m_actorPosList[gid] = CellPos{dx, dy};
    g_session.SetPlayerPosDir(dx, dy, g_session.m_playerDir);
    mode.m_attackChaseSourceCellX = dx;
    mode.m_attackChaseSourceCellY = dy;
    player->m_isWaitingMoveAck = 0;
    UpdateRuntimeActorPosition(mode, gid, dx, dy, sx, sy, moveStartTime, cellX, cellY);
}

void HandleActorSetPosition(CGameMode& mode, const PacketView& packet)
{
    LogActorPacketSeenOnce(packet);
    if (mode.m_mapLoadingStage != CGameMode::MapLoading_None) {
        mode.m_lastActorBootstrapPacketTick = GetTickCount();
    }

    if (!ro::net::IsActiveActorSetPositionPacket(packet.packetId)) {
        return;
    }

    // Ref switch case 136 (0x88): direct actor position update with short x/y.
    if (!packet.data || packet.packetLength < 10) {
        return;
    }

    const u32 gid = ReadLE32(packet.data + 2);
    const int x = ReadLE16(packet.data + 6);
    const int y = ReadLE16(packet.data + 8);
    const C3dAttr* attr = mode.m_world ? mode.m_world->m_attr : nullptr;
    if (gid == 0 || (attr && (x >= attr->m_width || y >= attr->m_height))) {
        return;
    }

    CPlayer* const player = mode.m_world ? mode.m_world->m_player : nullptr;
    CGameActor* actor = FindActorByServerId(mode, gid);
    if (!actor) {
        return;
    }

    CGameActor* const disguise = actor == player ? FindLocalPlayerViewDisguise(mode) : nullptr;
    if (packet.packetId == ro::net::GetActiveMapReceiveProfile().actorSetPositionHighJump) {
        // A slide relocates the rendered actor while leaving its action and walk ownership intact.
        const auto slide = [&](CGameActor& target) {
            if (mode.m_world) {
                mode.m_world->m_rootNode.RemoveActor(&target);
            }
            target.m_pos.x = TileToWorldCoordX(mode.m_world, x);
            target.m_pos.z = TileToWorldCoordZ(mode.m_world, y);
            target.m_pos.y = ResolveActorHeight(mode.m_world, target.m_pos.x, target.m_pos.z);
            if (mode.m_world) {
                mode.m_world->RegisterActor(&target);
            }
        };
        slide(*actor);
        if (disguise && disguise != actor) {
            slide(*disguise);
        }
        return;
    }

    // ZC_STOPMOVE is authoritative even on the current/previous path cell.
    // rAthena sends it before casting; dropping it leaves the old walk alive.
    const u32 actorGid = actor->m_gid;
    mode.m_lastPcGid = actorGid;
    mode.m_aidList[actorGid] = GetTickCount();
    mode.m_actorPosList[actorGid] = CellPos{x, y};
    actor->m_isSitting = 0;
    if (actor == player) {
        g_session.SetPlayerPosDir(x, y, g_session.m_playerDir);
        mode.m_attackChaseSourceCellX = x;
        mode.m_attackChaseSourceCellY = y;
        mode.m_lastMoveRequestCellX = -1;
        mode.m_lastMoveRequestCellY = -1;
        mode.m_groundWalk.reset();
        mode.m_lastMoveRequestTick = 0;
        player->m_isWaitingMoveAck = 0;
    }
    ApplyRuntimeActorFixPosition(mode, actorGid, x, y);
    if (disguise && disguise != actor) {
        mode.m_aidList[disguise->m_gid] = GetTickCount();
        mode.m_actorPosList[disguise->m_gid] = CellPos{x, y};
        disguise->m_isSitting = 0;
        ApplyRuntimeActorFixPosition(mode, disguise->m_gid, x, y);
    }
}

void HandleActorVanish(CGameMode& mode, const PacketView& packet)
{
    LogActorPacketSeenOnce(packet);
    if (mode.m_mapLoadingStage != CGameMode::MapLoading_None) {
        mode.m_lastActorBootstrapPacketTick = GetTickCount();
    }

    // Ref switch case 128 (0x80): actor vanish/disappear.
    if (!packet.data || packet.packetLength < 7) {
        return;
    }

    const u32 gid = ReadLE32(packet.data + 2);
    const u8 reason = packet.data[6];
    DbgLog("[GameMode] vanish gid=%u reason=%u\n", gid, static_cast<unsigned int>(reason));
    if (const auto groundItemIt = mode.m_groundItemList.find(gid); groundItemIt != mode.m_groundItemList.end()) {
        DbgLog("[GroundItem] vanish overlaps item obj=%u item=%u amount=%u reason=%u\n",
            gid,
            groundItemIt->second.itemId,
            static_cast<unsigned int>(groundItemIt->second.amount),
            static_cast<unsigned int>(reason));
    }
    mode.m_actorPosList.erase(gid);
    mode.m_aidList.erase(gid);

    if (reason == 0) {
        DbgLog("[GameMode] remove vanish gid=%u reason=0\n", gid);
        RemoveRuntimeActor(mode, gid);
    } else if (reason == 1) {
        if (CGameActor* actor = FindRuntimeActorForVanish(mode, gid)) {
            BeginActorDeath(mode, *actor, gid);
            if (IsLocalPlayerActor(mode, gid)) {
                // Selected pc_dead deletes the mercenary and elemental before
                // the owner death packet, with only visibility removals for them.
                mode.RetireMercenaryContract();
                g_session.m_elementalStatus = {};
                mode.m_isOnQuest = 1;
                mode.StopAutoFollow();
                mode.m_groundWalk.reset();
                mode.m_isPlayerDead = 1;
                for (auto it = mode.m_compassPosList.begin(); it != mode.m_compassPosList.end();) {
                    if (it->second.type != 0) {
                        it = mode.m_compassPosList.erase(it);
                    } else {
                        ++it;
                    }
                }
                if (g_serviceType != ServiceTaiwan && mode.CanRequestStandingResurrection()) {
                    g_windowMgr.MakeWindow(UIWindowMgr::WID_CHOOSEWND);
                }
            }

            DbgLog("[GameMode] death vanish gid=%u self=%d despawnAt=%u\n",
                gid,
                IsLocalPlayerActor(mode, gid) ? 1 : 0,
                static_cast<unsigned int>(actor->m_vanishTime));
        } else {
            if (gid && gid == g_session.m_homunGID) mode.DeactivateHomunculus();
            RemoveRuntimeActor(mode, gid);
        }
    } else {
        if (reason == 2 || reason == 3) {
            if (const CGameActor* actor = FindRuntimeActorForVanish(mode, gid)) {
                if (reason == 2) {
                    constexpr char ring[] = "data\\texture\\effect\\ring_purple.tga";
                    if (!g_resMgr.IsLoaded(ring)) AssetReadAhead::requestLooseFile(ring, true);
                    mode.PlaceEffect(actor->m_pos, 314, 600, 0);
                } else if (!HasEffectStateFlag(actor->m_effectState, kEffectStateSpecialHidingMask)) {
                    mode.PlaceEffect(actor->m_pos, 304, 300, 0);
                }
            }
        }
        RemoveRuntimeActor(mode, gid);
    }

    if (mode.m_lastPcGid == gid) {
        mode.m_lastPcGid = 0;
    }
    if (mode.m_selectedPcTargetGid == gid) {
        mode.m_selectedPcTargetGid = 0;
    }
    if (mode.m_lastMonGid == gid) {
        mode.m_lastMonGid = 0;
    }
    if (mode.m_lastLockOnMonGid == gid) {
        mode.m_lastLockOnMonGid = 0;
    }
}

} // namespace

void CleanupPendingActorDespawns(CGameMode& mode, u32 now)
{
    std::vector<u32> expiredActors;
    expiredActors.reserve(mode.m_runtimeActors.size());

    for (const auto& entry : mode.m_runtimeActors) {
        const u32 gid = entry.first;
        CGameActor* actor = entry.second;
        if (!actor) {
            continue;
        }

        if (actor->m_vanishTime == 0 || ro::timer::TickDelta(actor->m_vanishTime, now) > 0) {
            continue;
        }

        // Firebolt and other hit effects are launched on the target. Removing
        // the actor here deletes those effects with it. Keep the faded actor
        // until its effect list drains so the remaining bolts finish.
        bool effectStillRunning = false;
        for (CRagEffect* effect : actor->m_effectList) {
            if (effect) {
                effectStillRunning = true;
                break;
            }
        }
        if (effectStillRunning) {
            actor->m_isVisible = 0;
            continue;
        }

        expiredActors.push_back(gid);
    }

    for (u32 gid : expiredActors) {
        DbgLog("[GameMode] despawn expired dead actor gid=%u\n", gid);
        RemoveRuntimeActor(mode, gid);
    }
}

namespace {

void HandleActorFont(CGameMode& mode, const PacketView& packet)
{
    if (!packet.data || packet.packetLength != 8) {
        return;
    }

    const u32 gid = ReadLE32(packet.data + 2);
    if (gid == 0) {
        return;
    }
    const u16 fontId = ReadLE16(packet.data + 6);

    if (gid == g_session.m_aid) {
        g_session.m_playerFont = fontId;
        if (mode.m_world && mode.m_world->m_player) {
            mode.m_world->m_player->m_charfont = fontId;
        }
        return;
    }
    // Font notifications only update actors already known to the client.
    CGameActor* actor = FindRuntimeActorForVanish(mode, gid);
    if (!actor && mode.m_world) {
        actor = mode.m_world->GetGameActorByAID(gid);
    }
    if (actor) {
        mode.m_aidList[gid] = GetTickCount();
        actor->m_charfont = fontId;
    }
}

void HandleNpcClassChange(CGameMode& mode, const PacketView& packet)
{
    if (!mode.m_world || !packet.data || packet.packetLength != 11) {
        return;
    }

    const u32 gid = ReadLE32(packet.data + 2);
    // The original receiver passes zero to SetSprAct and skips byte 6.
    const u32 wireJob = ReadLE32(packet.data + 7);
    if (gid == 0 || wireJob > static_cast<u32>((std::numeric_limits<int>::max)())) {
        return;
    }

    auto* actor = dynamic_cast<CPc*>(mode.m_world->GetGameActorByAID(gid));
    const int job = static_cast<int>(wireJob);
    if (!actor || actor->m_isPc || actor->m_job == job) {
        return;
    }

    actor->ReplaceNpcClass(job);
    mode.m_world->InvalidateBillboardFrameCache();
}

void HandleActorSpriteChange(CGameMode& mode, const PacketView& packet)
{
    if (!packet.data || packet.packetLength < 11) {
        return;
    }

    const u32 gid = ReadLE32(packet.data + 2);
    const u8 type = packet.data[6];
    if (gid == 0 || (type > kLookShoes && type != kLookRobe)) {
        return;
    }
    if (type == kLookShoes) {
        // The selected client stores the full shoe word only for a resolved remote PC.
        auto* actor = dynamic_cast<CPc*>(ResolveSkillPacketActor(mode, gid));
        if (actor && actor != mode.m_world->m_player) {
            actor->m_shoe = static_cast<s32>(ReadLE32(packet.data + 7));
        }
        return;
    }
    const u16 value = ReadLE16(packet.data + 7);
    const u16 secondaryValue = ReadLE16(packet.data + 9);

    CSkill* skillUnit = ResolveSkillPacketUnit(mode, gid);
    CGameActor* actor = ResolveSkillPacketActor(mode, gid);
    if (!actor && skillUnit) {
        mode.m_aidList[gid] = GetTickCount();
        if (type == kLookBase) {
            if (skillUnit->m_job == 153) {
                DbgLog("[GameMode] [TalkieBox] appearance unit=%u newJob=%u activeMessage=%d\n",
                    gid, unsigned(value), int(skillUnit->HasActiveChatBubble(timeGetTime())));
            }
            skillUnit->SendMsg(skillUnit, 47, value, 0, 0);
        }
        return;
    }
    if (!actor && (IsLocalPlayerActor(mode, gid) || mode.m_runtimeActors.count(gid) != 0)) {
        // Keep local and state-established actors on the normal bootstrap path.
        actor = EnsureRuntimeActor(mode, gid, IsLikelyPlayerGid(gid));
    }
    if (!actor) {
        return;
    }
    mode.m_aidList[gid] = GetTickCount();

    bool billboardDirty = false;
    switch (type) {
    case kLookBase:
        actor->m_job = static_cast<int>(value);
        actor->m_isPc = ShouldTreatActorAsPc(actor->m_objectType, actor->m_job) ? 1 : 0;
        billboardDirty = true;
        break;
    case kLookHair:
        actor->m_headType = actor->m_objectType == 7 ? 100 : static_cast<int>(value);
        if (CPc* pcActor = dynamic_cast<CPc*>(actor)) {
            pcActor->m_head = static_cast<int>(value);
        }
        billboardDirty = true;
        break;
    case kLookWeapon:
        if (CPc* pcActor = dynamic_cast<CPc*>(actor)) {
            const bool changed = pcActor->m_weapon != value || pcActor->m_shield != secondaryValue;
            pcActor->m_weapon = value;
            pcActor->m_shield = secondaryValue;
            if (changed) StageRemoteWeaponFiles(*pcActor);
        }
        billboardDirty = true;
        break;
    case kLookHeadBottom:
        if (CPc* pcActor = dynamic_cast<CPc*>(actor)) {
            pcActor->m_accessory = static_cast<int>(value);
        }
        billboardDirty = true;
        break;
    case kLookHeadTop:
        if (CPc* pcActor = dynamic_cast<CPc*>(actor)) {
            pcActor->m_accessory2 = static_cast<int>(value);
        }
        billboardDirty = true;
        break;
    case kLookHeadMid:
        if (CPc* pcActor = dynamic_cast<CPc*>(actor)) {
            pcActor->m_accessory3 = static_cast<int>(value);
        }
        billboardDirty = true;
        break;
    case kLookHairColor:
        if (CPc* pcActor = dynamic_cast<CPc*>(actor)) {
            pcActor->m_headPalette = static_cast<int>(value);
        }
        billboardDirty = true;
        break;
    case kLookClothesColor:
        actor->m_bodyPalette = static_cast<int>(value);
        billboardDirty = true;
        break;
    case kLookShield:
        if (CPc* pcActor = dynamic_cast<CPc*>(actor)) {
            pcActor->m_shield = static_cast<int>(value);
        }
        billboardDirty = true;
        break;
    case kLookRobe:
        billboardDirty = true;
        break;
    default:
        return;
    }

    if (skillUnit && type == kLookBase) {
        skillUnit->SendMsg(skillUnit, 47, value, 0, 0);
    }

    if (billboardDirty) {
        if (ro::session::IsLocalMapActor(gid)) {
            CHARACTER_INFO* info = g_session.GetMutableSelectedCharacterInfo();
            switch (type) {
            case kLookBase:
                g_session.m_playerJob = static_cast<int>(value);
                if (info) {
                    info->job = static_cast<s16>(value & 0xFFFFu);
                }
                break;
            case kLookHair:
                g_session.m_playerHead = static_cast<int>(value);
                if (info) {
                    info->head = static_cast<s16>(value & 0xFFFFu);
                }
                break;
            case kLookWeapon:
                g_session.m_playerWeapon = value;
                g_session.m_playerShield = secondaryValue;
                if (info) {
                    info->weapon = static_cast<s16>(value);
                    info->shield = static_cast<s16>(secondaryValue);
                }
                break;
            case kLookHeadBottom:
                g_session.m_playerAccessory = static_cast<int>(value);
                if (info) {
                    info->accessory = static_cast<s16>(value & 0xFFFFu);
                }
                break;
            case kLookHeadTop:
                g_session.m_playerAccessory2 = static_cast<int>(value);
                if (info) {
                    info->accessory2 = static_cast<s16>(value & 0xFFFFu);
                }
                break;
            case kLookHeadMid:
                g_session.m_playerAccessory3 = static_cast<int>(value);
                if (info) {
                    info->accessory3 = static_cast<s16>(value & 0xFFFFu);
                }
                break;
            case kLookHairColor:
                g_session.m_playerHeadPalette = static_cast<int>(value);
                if (info) {
                    info->headpalette = static_cast<s16>(value & 0xFFFFu);
                }
                break;
            case kLookClothesColor:
                g_session.m_playerBodyPalette = static_cast<int>(value);
                if (info) {
                    info->bodypalette = static_cast<s16>(value & 0xFFFFu);
                }
                break;
            case kLookShield:
                g_session.m_playerShield = static_cast<int>(value);
                if (info) {
                    info->shield = static_cast<s16>(value & 0xFFFFu);
                }
                break;
            default:
                break;
            }
        }

        if (CPc* pcActor = dynamic_cast<CPc*>(actor)) {
            pcActor->InvalidateBillboard();
        }

        DbgLog("[GameMode] sprite change gid=%u type=%u value=%u job=%d pc=%d\n",
            gid,
            static_cast<unsigned int>(type),
            static_cast<unsigned int>(value),
            actor->m_job,
            actor->m_isPc);
    }
}

void HandleCharacterNameAck(CGameMode& mode, const PacketView& packet)
{
    if (!packet.data || packet.packetLength != 30) return;
    const u32 characterId = ReadLE32(packet.data + 2);
    const std::string name = ExtractFixedPacketString(packet, 6, 24);
    if (characterId == 0 || name.empty()) return;
    mode.m_characterNameCache[characterId] = name;
    mode.m_characterNameReqTimer.erase(characterId);
    if (g_windowMgr.m_itemWnd) g_windowMgr.m_itemWnd->Invalidate();
    if (g_windowMgr.m_storageWnd) g_windowMgr.m_storageWnd->Invalidate();
    if (g_windowMgr.m_equipWnd) g_windowMgr.m_equipWnd->Invalidate();
    if (g_windowMgr.m_itemInfoWnd) g_windowMgr.m_itemInfoWnd->Invalidate();
    if (g_windowMgr.m_shortCutWnd) g_windowMgr.m_shortCutWnd->Invalidate();
    // ZC_ACK_REQNAME_BYGID carries a character ID, not an actor's world ID.
    // Never create an actor, overwrite actor affiliations or complete its query.
}

void HandleActorNameAck(CGameMode& mode, const PacketView& packet)
{
    const bool full = ro::net::IsActiveActorNameAckFullPacket(packet.packetId);
    if (!packet.data || !ro::net::IsActiveActorNameAckPacket(packet.packetId)
        || packet.packetLength != (full ? 102 : 30)) {
        return;
    }

    const u32 gid = ReadLE32(packet.data + 2);
    std::string name = ExtractFixedPacketString(packet, 6, 24);
    if (gid == 0 || name.empty()) {
        return;
    }

    CGameActor* actor = FindRuntimeActorForVanish(mode, gid);
    if (!actor && mode.m_world) {
        actor = mode.m_world->GetGameActorByAID(gid);
        // The selected server echoes a self-disguise request under -AID.
        // The pending request ties that alias to the current world lifetime.
        if (!actor && full && g_session.m_aid != 0 && gid == 0u - g_session.m_aid
            && mode.m_actorNameByGIDReqTimer.count(gid) != 0) {
            actor = mode.m_world->m_player;
        }
    }
    if (!actor) {
        return;
    }
    if (!actor->m_isPc && actor->m_objectType == 6) {
        name = SanitizeNpcDisplayName(std::move(name));
    }

    if (name.empty()) {
        return;
    }

    auto updateEntry = [&](NamePair& entry) {
        entry.name = name;
        entry.nick.clear();
        entry.partyName.clear();
        entry.guildName.clear();
        entry.guildTitle.clear();

        if (full) {
            entry.partyName = ExtractFixedPacketString(packet, 30, 24);
            entry.guildName = ExtractFixedPacketString(packet, 54, 24);
            entry.guildTitle = ExtractFixedPacketString(packet, 78, 24);
        }
    };

    updateEntry(mode.m_actorNameListByGID[gid]);
    updateEntry(mode.m_actorNameList[gid]);

    const NamePair& entry = mode.m_actorNameListByGID[gid];
    if(full && (ro::session::IsLocalMapActor(gid))) {
        auto& guild=g_session.m_localGuild;
        if(guild.characterId!=g_session.m_gid)guild={};
        guild.characterId=g_session.m_gid;
        guild.name=entry.guildName;guild.title=entry.guildTitle;
        if(guild.name.empty()){guild.guildId=0;guild.emblemVersion=0;}
    }
    mode.m_actorNameByGIDReqTimer.erase(gid);

    DbgLog("[GameMode] name ack gid=%u name='%s' party='%s' guild='%s' title='%s'\n",
        gid,
        entry.name.c_str(),
        entry.partyName.c_str(),
        entry.guildName.c_str(),
        entry.guildTitle.c_str());

    for (const FRIEND_INFO& member : g_session.GetPartyList()) {
        if (member.characterName == entry.name && member.partyMaxHp > 0) {
            ApplyCachedPartyHpToVisibleActor(mode, member.AID, member.characterName);
            break;
        }
    }
}

} // namespace

void DecodeSrcDst(const u8* src, int& srcX, int& srcY, int& dstX, int& dstY, int& srcDir, int& dstDir)
{
    if (!src) {
        srcX = srcY = dstX = dstY = srcDir = dstDir = 0;
        return;
    }

    // Movement packets pack coordinates/directions into 6 bytes.
    srcX   = (static_cast<int>(src[0]) << 2) | (src[1] >> 6);
    srcY   = ((src[1] & 0x3F) << 4) | (src[2] >> 4);
    dstX   = ((src[2] & 0x0F) << 6) | (src[3] >> 2);
    dstY   = ((src[3] & 0x03) << 8) | src[4];
    srcDir = (src[5] >> 4) & 0x0F;
    dstDir = src[5] & 0x0F;
}

int StageBufferedActorSprites(const CGameMode& mode, const CRagConnection& connection,
    const PacketView& first, int remainingBudget, int alreadyInspected)
{
    if (!AssetReadAhead::hasPairCapacity() || remainingBudget < 0) return 0;
    const auto* queue = connection.BufferedPackets();
    // The current spawn is already framed, even when it arrived alone
    // or used the last dispatch slot. Never inspect a partial next frame.
    const int buffered = queue ? queue->GetSize() : 0;
    if ((buffered < 2 || !remainingBudget) &&
        !ro::net::IsActiveActorSpawnPacket(first.packetId) &&
        !ro::net::IsActiveActorMovePacket(first.packetId) &&
        !ro::net::IsActiveGroundItemEntryPacket(first.packetId)) return 0;
    const auto& profile = ro::net::GetActiveMapReceiveProfile();

    // Give the current packet priority, then overlap the next few cold
    // pairs with its dispatch. Only borrow complete frames already in RAM.
    // Short variable packets retain dispatch staging.
    const auto* bytes = buffered >= 2 ? reinterpret_cast<const u8*>(queue->ReadData()) : nullptr;
    int available = buffered;
    PacketView packet = first;
    // Bootstrap sends inventory and status packets before the first NPC.
    // Scan farther only during map entry, still limited by the caller's
    // budget and the active frame's bounded I/O queue.
    const int limit = (std::min)(remainingBudget,
        mode.m_mapLoadingStage == CGameMode::MapLoading_None ? 32 : 128);
    int ahead = 0;
    // The packet loop may have freed a pair before reaching the end
    // of the previous lookahead. Recheck framing only for that prefix.
    while (ahead < alreadyInspected) {
        int consumed = 0;
        if (ahead >= limit || available < 2 || !TryReadPacket(bytes, available, packet, consumed)) return ahead;
        bytes += consumed;
        available -= consumed;
        ++ahead;
    }
    while (true) {
        const bool fixedSize = ro::net::GetPacketSize(packet.packetId) > 0;
        if (fixedSize) {
            if (ahead && ((packet.packetId == profile.skillDamageNotifyBasic && packet.packetLength >= 31)
                || (packet.packetId == profile.skillDamageNotifyExtended && packet.packetLength >= 33))) {
                StageSkillHitFiles(ReadLE16(packet.data + 2));
                if (!AssetReadAhead::hasPairCapacity()) break;
            }
            if (ahead && packet.packetId == profile.skillNoDamageNotify &&
                packet.packetLength == 15 && packet.data[14] == 1) {
                StageSkillVisuals(ReadLE16(packet.data + 2));
                if (!AssetReadAhead::hasPairCapacity()) break;
            }
            // Stage only complete new drops. Dispatch still owns item state,
            // animation, and final disk/archive selection.
            GroundItemEntry item{};
            if (DecodeGroundItemEntry(packet, item) && g_ttemmgr.IsLoaded()
                && mode.m_groundItemList.find(item.objectId) == mode.m_groundItemList.end()) {
                StageGroundItemFiles(g_ttemmgr.GetResourceName(item.itemId, item.identified != 0));
                if (!AssetReadAhead::hasPairCapacity()) break;
            }
        }
        // TryReadPacket has already delimited the entire packet. 71 bytes
        // covers the largest variable spawn/move header, including robes.
        if ((fixedSize || packet.packetLength >= 71u)
            && (ro::net::IsActiveActorSpawnPacket(packet.packetId) || ro::net::IsActiveActorMovePacket(packet.packetId))) {
            RuntimeActorState state{};
            const bool decoded = ro::net::IsActiveActorSpawnPacket(packet.packetId)
                ? DecodeActorIdleOrSpawnPacket(packet, state)
                : DecodeActorWalkingPacket(packet, state);
            if (decoded && state.gid && CanStageActorSprite(state, ShouldTreatActorAsPc(state.objectType, state.job))
                && !IsLocalPlayerActor(mode, state.gid)) {
                // A monster can change form without a new GID. Stage the
                // announced job while earlier packets are still dispatching.
                const auto existing = mode.m_runtimeActors.find(state.gid);
                if (existing == mode.m_runtimeActors.end() || !existing->second
                    || existing->second->m_job != state.job) {
                    StageNonPcSpriteFiles(state.job);
                    if (!AssetReadAhead::hasPairCapacity()) break;
                }
            }
        }
        int consumed = 0;
        if (ahead >= limit || available < 2 || !TryReadPacket(bytes, available, packet, consumed)) break;
        bytes += consumed;
        available -= consumed;
        ++ahead;
    }
    return ahead;
}

void CGameModePacketRouter::Register(u16 packetId, Handler handler)
{
    if (!handler) {
        m_handlers.erase(packetId);
        return;
    }
    m_handlers[packetId] = std::move(handler);
}

bool CGameModePacketRouter::Dispatch(CGameMode& gameMode, const PacketView& packet) const
{
    if (gameMode.m_expectedDisguiseNoDamageCopy
        && packet.packetId != ro::net::GetActiveMapReceiveProfile().skillNoDamageNotify) {
        gameMode.m_expectedDisguiseNoDamageCopy.reset();
    }
    if (gameMode.m_expectedDisguiseSkillDamageCopy && !ro::net::IsActiveSkillDamageNotifyExtendedPacket(packet.packetId)) {
        gameMode.m_expectedDisguiseSkillDamageCopy.reset();
    }

    // Only the packet directly following a rejection can be its validation echo.
    auto& mail = ro::commerce::state.mailAttachment;
    const bool awaitingReturn = mail.expectFailureReturn;
    const auto it = m_handlers.find(packet.packetId);
    if (it == m_handlers.end()) {
        mail.expectFailureReturn = false;
        return false;
    }

    it->second(gameMode, packet);
    if (awaitingReturn) mail.expectFailureReturn = false;
    return true;
}

void CGameModePacketRouter::Clear()
{
    m_handlers.clear();
}

void RegisterDefaultGameModePacketHandlers(CGameModePacketRouter& router)
{
    router.Clear();
    const ro::net::MapReceiveProfile& receiveProfile = ro::net::GetActiveMapReceiveProfile();

    // Character enter/map-ready chain.
    RegisterHandlerIfValid(router, receiveProfile.acceptEnterLegacy, HandleAcceptEnter);
    RegisterHandlerIfValid(router, receiveProfile.notifyTime, HandleNotifyTime);
    RegisterHandlerIfValid(router, receiveProfile.acceptEnterModern, HandleAcceptEnter);

    // Login/session bootstrap.
    router.Register(0x0069, HandleLoginAccept);
    router.Register(0x006A, HandleLoginRefuse);
    router.Register(0x0074, HandleLoginRefuse);

    // Map-change skeleton hooks.
    RegisterHandlerIfValid(router, receiveProfile.mapChangeBasic, HandleMapChange);
    RegisterHandlerIfValid(router, receiveProfile.mapChangeServerMove, HandleMapChange);

    // Actor spawn/move skeleton hooks.
    RegisterHandlerIfValid(router, receiveProfile.actorSpawnLegacyIdle, HandleActorSpawnSkeleton);
    RegisterHandlerIfValid(router, receiveProfile.actorSpawnLegacySpawn, HandleActorSpawnSkeleton);
    RegisterHandlerIfValid(router, receiveProfile.actorSpawnLegacyAlt, HandleActorSpawnSkeleton);
    RegisterHandlerIfValid(router, receiveProfile.actorSpawnLegacyNpc, HandleActorSpawnSkeleton);
    RegisterHandlerIfValid(router, receiveProfile.actorSpawnLegacyIdleShifted, HandleActorSpawnSkeleton);
    RegisterHandlerIfValid(router, receiveProfile.actorSpawnLegacySpawnShifted, HandleActorSpawnSkeleton);
    RegisterHandlerIfValid(router, receiveProfile.actorMoveLegacyShifted, HandleActorMoveSkeleton);
    RegisterHandlerIfValid(router, receiveProfile.actorMoveLegacy, HandleActorMoveSkeleton);
    router.Register(0x0080, HandleActorVanish);
    router.Register(0x0086, HandleActorMoveUpdate);
    router.Register(0x0087, HandleSelfMoveAck);
    RegisterHandlerIfValid(router, receiveProfile.actorActionNotifyBasic, HandleActorActionNotify);
    RegisterHandlerIfValid(router, receiveProfile.actorSetPositionBasic, HandleActorSetPosition);
    RegisterHandlerIfValid(router, receiveProfile.actorSetPositionHighJump, HandleActorSetPosition);
    router.Register(0x009C, HandleActorDirection);
    router.Register(0x010E, HandlePlayerSkillUpdate);
    router.Register(0x010F, HandlePlayerSkillList);
    router.Register(0x0110, HandleSkillFailAck);
    router.Register(0x0111, HandlePlayerSkillAdd);
    router.Register(0x011C, HandleWarpMapList);
    router.Register(0x011E, HandleMemoResult);
    router.Register(0x018C, HandleMonsterEstimate);
    router.Register(0x01AD, HandleMakingArrowList);
    router.Register(0x01B1, HandleShowDigit);
    router.Register(0x01A2, HandlePetStatus);
    router.Register(0x01A0, HandlePetCaptureResult);
    router.Register(0x019E, HandlePetCaptureArm);
    router.Register(0x01A6, HandlePetEggList);
    router.Register(0x01A4, HandlePetStatusChange);
    router.Register(0x01A3, HandlePetFeedResult);
    router.Register(0x01AA, HandlePetAction);
    router.Register(0x022E, HandleHomunProperty);
    router.Register(0x022F, HandleHomunFeedResult);
    router.Register(0x0230, HandleHomunStatus);
    router.Register(0x0235, HandleHomunSkillList);
    router.Register(0x0239, HandleHomunSkillUpdate);
    router.Register(0x0291, HandleLocalizedSystemNotice);
    router.Register(0x07E2, HandleLocalizedValueNotice);
    router.Register(0x029B, HandleMercenaryInit);
    router.Register(0x029D, HandleMercSkillList);
    router.Register(0x029E, HandleMercSkillUpdate);
    router.Register(0x02A2, HandleMercenaryParameter);
    RegisterHandlerIfValid(router, receiveProfile.skillDamageNotifyBasic, HandleSkillDamageNotify);
    RegisterHandlerIfValid(router, receiveProfile.skillDamagePositionNotify, HandleSkillDamagePositionNotify);
    RegisterHandlerIfValid(router, receiveProfile.groundSkillNotify, HandleGroundSkillNotify);
    RegisterHandlerIfValid(router, receiveProfile.actorStateChangeBasic, HandleActorStateChange);
    RegisterHandlerIfValid(router, receiveProfile.skillNoDamageNotify, HandleSkillNoDamageNotify);
    router.Register(0x0139, HandleAttackFailureForDistance);
    router.Register(0x013A, HandleAttackRange);
    router.Register(0x0215, HandleSkillMessage);
    router.Register(0x020E, HandleStarSkill);
    router.Register(0x0253, HandleStarPlace);
    RegisterHandlerIfValid(router, receiveProfile.actorStateChangeExtended, HandleActorStateChange);
    router.Register(0x0121, HandleCartInfo);
    router.Register(0x012B, HandleCartOff);

    router.Register(0x00d6,HandleRoomCreateAck);
    router.Register(0x00d7,HandleRoomListing);
    router.Register(0x00d8,HandleRoomDestroy);
    router.Register(0x00da,HandleRoomEnterRefused);
    router.Register(0x00db,HandleRoomEntry);
    router.Register(0x00dc,HandleRoomMemberEnter);
    router.Register(0x00dd,HandleRoomMemberExit);
    router.Register(0x00df,HandleRoomListing);
    router.Register(0x00e1,HandleRoomRole);

    // Chat/system text pathways.
    router.Register(0x008D, HandleNotifyChat);
    router.Register(0x008E, HandleNotifyPlayerChat);
    router.Register(0x0109, HandleNotifyChatParty);
    router.Register(0x0097, HandleWhisper);
    router.Register(0x0098, HandleAckWhisper);
    router.Register(0x00D1, HandleWhisperSettingPc);
    router.Register(0x00D2, HandleWhisperSettingState);
    router.Register(0x00D4, HandleWhisperExclusionList);
    router.Register(0x02C1, HandleNpcChat);
    router.Register(0x08B3, HandleShowScript);
    router.Register(0x014A, HandleMannerNotice);
    router.Register(0x014B, HandleMannerNotice);
    router.Register(0x01E0, HandleGmAccountNameReply);
    router.Register(0x01AB, HandleUserParameterChange);
    RegisterHandlerIfValid(router, receiveProfile.broadcastBasic, HandleBroadcast);
    router.Register(0x07FD, HandleSpecialItemObtain);
    router.Register(0x00B4, HandleNpcDialogText);
    router.Register(0x08D6, HandleNpcDialogClear);
    router.Register(0x00B5, HandleNpcDialogNext);
    router.Register(0x00B6, HandleNpcDialogClose);
    router.Register(0x00B7, HandleNpcDialogMenu);
    router.Register(0x00C2, HandleUserCount);
    router.Register(0x00C4, HandleNpcShopDealType);
    router.Register(0x00C6, HandleNpcShopBuyList);
    router.Register(0x0287, HandleNpcCashShopList);
    router.Register(0x0289, HandleNpcCashShopResult);
    router.Register(0x00C7, HandleNpcShopSellList);
    router.Register(0x00CA, HandleNpcShopBuyResult);
    router.Register(0x00CB, HandleNpcShopSellResult);
    router.Register(0x00CD, HandleGmKickAck);
    router.Register(0x0142, HandleNpcDialogNumberInput);
    router.Register(0x01D4, HandleNpcDialogStringInput);
    router.Register(0x0144, HandleCompass);
    router.Register(0x0189, HandleNotifyMapInfo);
    RegisterHandlerIfValid(router, receiveProfile.broadcastColored, HandleBroadcast);
    router.Register(0x02DC, HandleBattlefieldChat);
    router.Register(0x02DD, HandleBattlegroundCamp);
    router.Register(0x02DE, HandleBattlegroundScore);
    router.Register(0x02DF, HandleBattlegroundPosition);
    router.Register(0x02E0, HandleBattlegroundHp);
    RegisterHandlerIfValid(router, receiveProfile.actorNameAckBasic, HandleActorNameAck);
    RegisterHandlerIfValid(router, receiveProfile.characterNameAck, HandleCharacterNameAck);
    RegisterHandlerIfValid(router, receiveProfile.actorNameAckFull, HandleActorNameAck);

    RegisterHandlerIfValid(router, receiveProfile.groundItemEntryExisting, HandleGroundItemEntry);
    RegisterHandlerIfValid(router, receiveProfile.groundItemEntryDropped, HandleGroundItemEntry);
    RegisterHandlerIfValid(router, receiveProfile.itemPickupAckBasic, HandleItemPickupAck);
    RegisterHandlerIfValid(router, receiveProfile.itemPickupAckExtended, HandleItemPickupAck);
    router.Register(0x00A1, HandleGroundItemDisappear);
    RegisterHandlerIfValid(router, receiveProfile.normalInventoryListBasic, HandleNormalInventoryList);
    RegisterHandlerIfValid(router, receiveProfile.normalInventoryListCardSlots, HandleNormalInventoryList);
    RegisterHandlerIfValid(router, receiveProfile.normalInventoryListTimed, HandleNormalInventoryList);
    RegisterHandlerIfValid(router, receiveProfile.equipInventoryListBasic, HandleEquipInventoryList);
    RegisterHandlerIfValid(router, receiveProfile.equipInventoryListTimed, HandleEquipInventoryList);
    RegisterHandlerIfValid(router, receiveProfile.equipInventoryListTimedOwned, HandleEquipInventoryList);
    RegisterHandlerIfValid(router, receiveProfile.normalStorageListBasic, HandleNormalStorageList);
    RegisterHandlerIfValid(router, receiveProfile.normalStorageListCardSlots, HandleNormalStorageList);
    RegisterHandlerIfValid(router, receiveProfile.normalStorageListTimed, HandleNormalStorageList);
    RegisterHandlerIfValid(router, receiveProfile.equipStorageListBasic, HandleEquipStorageList);
    RegisterHandlerIfValid(router, receiveProfile.equipStorageListTimedOwned, HandleEquipStorageList);
    router.Register(0x00AA, HandleEquipItemAck);
    RegisterHandlerIfValid(router, receiveProfile.itemRemoveBasic, HandleItemRemove);
    RegisterHandlerIfValid(router, receiveProfile.rentalTimeCounter, HandleRentalItem);
    RegisterHandlerIfValid(router, receiveProfile.rentalItemDelete, HandleRentalItem);
    router.Register(0x00AC, HandleUnequipItemAck);
    RegisterHandlerIfValid(router, receiveProfile.useItemAckBasic, HandleUseItemAck);
    router.Register(0x0147, HandleAutoRunSkill);
    router.Register(0x017B, HandleItemCompositionList);
    router.Register(0x0177, HandleItemIdentifyList);
    router.Register(0x017D, HandleItemCompositionAck);
    router.Register(0x0179, HandleItemIdentifyAck);
    router.Register(0x0188, HandleItemRefineResult);
    router.Register(0x018D, HandleProductionList);
    router.Register(0x018F, HandleProductionResult);
    router.Register(0x025A, HandleCookingList);
    router.Register(0x01FC, HandleItemRepairList);
    router.Register(0x01FE, HandleItemRepairResult);
    router.Register(0x0221, HandleWeaponRefineList);
    router.Register(0x0223, HandleWeaponRefineResult);
    router.Register(0x00F2, HandleStorageStatus);
    RegisterHandlerIfValid(router, receiveProfile.storageItemAddedBasic, HandleStorageItemAdded);
    router.Register(0x00F6, HandleStorageItemRemoved);
    router.Register(0x00F8, HandleStorageClose);
    RegisterHandlerIfValid(router, receiveProfile.partyInviteAckBasic, HandlePartyInviteAck);
    RegisterHandlerIfValid(router, receiveProfile.partyInviteRequestBasic, HandlePartyInviteRequest);
    router.Register(0x00FA, HandlePartyCreateAck);
    router.Register(0x00FB, HandlePartyList);
    RegisterHandlerIfValid(router, receiveProfile.useItemAckExtended, HandleUseItemAck2);
    RegisterHandlerIfValid(router, receiveProfile.storageItemAddedTyped, HandleStorageItemAdded);
    router.Register(0x01F8, HandleIgnorePacket);
    router.Register(0x023A, HandleStoragePasswordRequest);
    router.Register(0x023C, HandleStoragePasswordResult);
    router.Register(0x0284, HandleNotifyEffect3);
    router.Register(0x0191, HandleTalkboxChatContents);
    router.Register(0x01B4, HandleChangeGuild);
    for(u16 id:{0x01eb,0x017f,0x0171})router.Register(id,HandleGuildNotification);
    router.Register(0x015E, HandleGuildDisbandResult);
    router.Register(0x015F, HandleGuildDisbandReason);
    router.Register(0x0173, HandleGuildRelationAck);
    router.Register(0x0181, HandleGuildRelationAck);
    router.Register(0x0152, HandleGuildEmblem);
    for(u16 id:{0x0122,0x0123,0x01ef,0x0297,0x02d2,0x02e9,0x0124,0x01c5,0x0125,0x012c,
        0x012d,0x0131,0x0132,0x0814,0x0816,0x0133,0x0135,0x0136,0x0137,0x0138,
        0x00e5,0x01f4,0x00e7,0x01f5,0x00e9,0x00ea,0x00ec,0x00ee,0x00f0,0x00f1,
        0x016a,0x0240,0x0242,0x0245,0x0249,0x024a,0x0255,0x0257,0x0260,0x0274,0x02d7})
        router.Register(id,[](CGameMode& mode,const PacketView& packet){ro::commerce::Receive(mode,packet);});
    router.Register(0x0167, HandleGuildCreateAck);
    router.Register(0x0169, HandleGuildInviteAck);
    router.Register(0x016C, HandleGuildBelong);
    router.Register(0x015A,HandleGuildDeparture);
    router.Register(0x015C,HandleGuildDeparture);
    for(u16 id:{0x014c,0x014e,0x0150,0x0154,0x0156,0x0160,0x0163,0x0166,0x016f,0x0174,0x01b6,0x0176,0x0182,0x0184,0x0185})router.Register(id,HandleGuildWindowPacket);
    router.Register(0x016D, HandleGuildMemberPresence);
    router.Register(0x01F2, HandleGuildMemberPresence);
    router.Register(0x0145, HandleShowImage);
    router.Register(0x01B3, HandleShowImage2);
    router.Register(0x0162, HandleGuildSkillInfo);
    router.Register(0x01CD, HandleAutoSpellList);
    RegisterHandlerIfValid(router, receiveProfile.itemRemoveExtended, HandleItemRemove);

    // Quit/return-to-login transitions.
    router.Register(0x0081, HandleBanDisconnect);
    router.Register(0x00B3, HandleRestartAck);
    router.Register(0x018B, HandleDisconnectAck);

    // Common server-side status/config packets that are safe to ignore for now,
    // but must stay in sync so later actor packets are framed correctly.
    router.Register(0x00B0, HandleSelfStatusParam);
    router.Register(0x00B1, HandleSelfStatusParam);
    router.Register(0x00BC, HandleStatusChangeAck);
    router.Register(0x00BD, HandleInitialStatusSummary);
    router.Register(0x00BE, HandleStatusPointCostUpdate);
    router.Register(0x00C0, HandleEmotion);
    router.Register(0x0101, HandlePartyOptionChanged);
    router.Register(0x013D, HandleRecovery);
    router.Register(0x013B, HandleActionFailure);
    router.Register(0x013C, HandleEquipAmmo);
    router.Register(0x013E, HandleSkillCastAck);
    router.Register(0x01B0, HandleNpcClassChange);
    RegisterHandlerIfValid(router, receiveProfile.partyHpUpdateBasic, HandlePartyHpUpdate);
    router.Register(0x0107, HandlePartyPosition);
    RegisterHandlerIfValid(router, receiveProfile.partyMemberAddedBasic, HandlePartyMemberAdded);
    router.Register(0x0105, HandlePartyMemberRemoved);
    RegisterHandlerIfValid(router, receiveProfile.partyMemberAddedExtended, HandlePartyMemberAdded);
    RegisterHandlerIfValid(router, receiveProfile.skillUnitSetBasic, HandleSkillUnitSet);
    router.Register(0x0120, HandleSkillDisappear);
    router.Register(0x0141, HandleSelfStatInfo);
    router.Register(0x0148, HandleActorResurrection);
    RegisterHandlerIfValid(router, receiveProfile.notifyEffectBasic, HandleNotifyEffect);
    router.Register(0x01B9, HandleSkillCastCancel);
    router.Register(0x0192, HandleUpdateMapInfo);
    RegisterHandlerIfValid(router, receiveProfile.skillUnitSetExtended, HandleSkillUnitSet2);
    router.Register(0x01AC, HandleSkillUpdate);
    router.Register(0x01CF, HandleDevotionList);
    router.Register(0x01D0, HandleSpirits);
    router.Register(0x01D3, HandleSound);
    router.Register(0x01D2, HandleComboDelay);
    router.Register(0x01D1, HandleBladeStop);
    router.Register(0x0199, HandleNotifyMapProperty);
    router.Register(0x01D6, HandleNotifyMapProperty2);
    router.Register(0x01D7, HandleActorSpriteChange);
    RegisterHandlerIfValid(router, receiveProfile.skillDamageNotifyExtended, HandleSkillDamageNotify);
    router.Register(0x01E1, HandleSpirits2);
    router.Register(0x08CF, HandleSpiritCharms);
    RegisterHandlerIfValid(router, receiveProfile.notifyEffectDirect, HandleNotifyEffect2);
    router.Register(0x0201, HandleFriendsList);
    router.Register(0x0205, HandleDivorceNotice);
    router.Register(0x01E6, HandleRecallPartnerName);
    router.Register(0x01EA, HandleWeddingEffect);
    for (const u16 opcode : {0x010A, 0x010B, 0x010C, 0x010D}) router.Register(opcode, HandleMvpReward);
    router.Register(0x0293, HandleBossInfo);
    router.Register(0x0294, HandleIgnorePacket); // The selected client consumes the book notice.
    router.Register(0x019A, HandlePvpRank);
    router.Register(0x0250, HandleAuctionResultNotice);
    router.Register(0x0252, HandleAuctionSearchResults);
    router.Register(0x0256, HandleAuctionStageResult);
    router.Register(0x025D, HandleAuctionResultNotice);
    router.Register(0x025F, HandleAuctionWindow);
    router.Register(0x0210, HandlePvpPoints);
    for (const u16 opcode : {0x0219, 0x021A, 0x021B, 0x021C, 0x0224, 0x0226, 0x0236, 0x0238}) {
        router.Register(opcode, HandleLegacyRanking);
    }
    router.Register(0x01F6, HandleAdoptionInvitation);
    router.Register(0x0216, HandleAdoptionResult);
    router.Register(0x0206, HandleFriendState);
    router.Register(0x0207, HandleFriendRequest);
    router.Register(0x0209, HandleFriendAdd);
    router.Register(0x020A, HandleFriendDelete);
    router.Register(0x0214, HandleGmStatusSummary);
    RegisterHandlerIfValid(router, receiveProfile.partyInviteAckExtended, HandlePartyInviteAck);
    router.Register(0x02D9, HandlePrivacyConfiguration);
    RegisterHandlerIfValid(router, receiveProfile.partyHpUpdateExtended, HandlePartyHpUpdate);
    router.Register(0x0283, HandleMapAccountEcho);
    RegisterHandlerIfValid(router, receiveProfile.partyInviteRequestExtended, HandlePartyInviteRequest);
    router.Register(0x02C9, HandlePartyInvitePrivacy);
    router.Register(0x02CB, HandleInstanceReservation);
    router.Register(0x02CC, HandleInstanceQueuePosition);
    router.Register(0x02CD, HandleInstanceStatus);
    router.Register(0x02CE, HandleInstanceNotification);
    router.Register(0x0803, HandlePartyBookingRegistration);
    router.Register(0x02B1, HandleQuestList);
    router.Register(0x02B2, HandleQuestMissions);
    router.Register(0x02B3, HandleQuestAdd);
    router.Register(0x02B4, HandleQuestRemove);
    router.Register(0x02B5, HandleQuestProgress);
    router.Register(0x02B7, HandleQuestStatus);
    router.Register(0x02B8, HandlePartyItemPickup);
    router.Register(0x02B9, HandleShortcutKeyList);
    router.Register(0x07D9, HandleShortcutKeyList);
    router.Register(0x02BB, HandleDamagedEquipment);
    router.Register(0x02D3, HandleBindOnEquip);
    router.Register(0x02D5, HandleIgnorePacket);
    router.Register(0x02DA, HandleEquipmentVisibility);
    RegisterHandlerIfValid(router, receiveProfile.actorActionNotifyExtended, HandleActorActionNotify);
    router.Register(0x02E7, HandleMapPropertyRowUpdate);
    router.Register(0x02F0, HandleNpcProgress);
    router.Register(0x02F2, HandleNpcProgressCancel);
    router.Register(0x0196, HandlePacket0196);
    router.Register(0x043F, HandlePacket043F);
    router.Register(0x028A, HandleNpcShowEfstUpdate);
    if (receiveProfile.id == ro::net::PacketVersionId::PacketVer23) {
        router.Register(0x081D, HandleElementalInfo);
    }

    // Newer actor entry packet family from Ref switch (v4 set).
    RegisterHandlerIfValid(router, receiveProfile.actorSpawnModernIdle, HandleActorSpawnSkeleton);
    RegisterHandlerIfValid(router, receiveProfile.actorSpawnModernSpawn, HandleActorSpawnSkeleton);
    RegisterHandlerIfValid(router, receiveProfile.actorMoveModern, HandleActorMoveSkeleton);
    RegisterHandlerIfValid(router, receiveProfile.actorMoveModernFont, HandleActorMoveSkeleton);
    RegisterHandlerIfValid(router, receiveProfile.actorSpawnModernSpawnFont, HandleActorSpawnSkeleton);
    RegisterHandlerIfValid(router, receiveProfile.actorSpawnModernIdleFont, HandleActorSpawnSkeleton);
    router.Register(0x02EF, HandleActorFont);
    RegisterHandlerIfValid(router, receiveProfile.actorMoveVariable, HandleActorMoveSkeleton);
    RegisterHandlerIfValid(router, receiveProfile.actorSpawnVariableSpawn, HandleActorSpawnSkeleton);
    RegisterHandlerIfValid(router, receiveProfile.actorSpawnVariableIdle, HandleActorSpawnSkeleton);
    RegisterHandlerIfValid(router, receiveProfile.actorMoveVariableRobe, HandleActorMoveSkeleton);
    RegisterHandlerIfValid(router, receiveProfile.actorSpawnVariableIdleRobe, HandleActorSpawnSkeleton);
    RegisterHandlerIfValid(router, receiveProfile.actorSpawnVariableSpawnRobe, HandleActorSpawnSkeleton);
}

void NoteLocalHideSkillRequest(u16 skillId, u32 targetGid)
{
    RecordLocalHideSkillRequest(skillId, targetGid);
}

bool CGameMode::MakeCorpse(CGameActor& actor)
{
    if (actor.m_corpseCreated) return true;
    if (!m_world || m_world->m_player == &actor) return false;
    const auto owner = m_runtimeActors.find(actor.m_gid);
    if (owner == m_runtimeActors.end() || owner->second != &actor) return false;
    std::unique_ptr<CGameObject> corpse;
    if (Gr2MonsterModel(actor.m_job))
        corpse = std::make_unique<CGrannyCorpse3d>(actor.m_job, actor.m_pos,
            Gr2MonsterCurrentRotation(actor.m_gid, actor.m_roty));
    else
        corpse = std::make_unique<CCorpse>(actor.m_pos, actor.m_actRes, actor.m_sprRes,
            actor.m_baseAction, actor.m_curMotion, actor.m_roty);
    // The original owning game-object sweep reaches the newly appended corpse
    // in this step. Actors are a separate pass here, so initialize its frame now.
    corpse->OnProcess();
    m_world->m_gameObjectList.push_back(corpse.release());
    actor.m_corpseCreated = true;
    RemoveRuntimeActor(*this, actor.m_gid);
    return true;
}
