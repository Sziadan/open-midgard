#pragma once
#include "Types.h"
#include "CursorSnap.h"
#include "VisualFrameClock.h"
#include "companion_ai/CompanionAiTypes.h"
#include "res/Sprite.h"
#include "res/ActRes.h"
#include "Granny.h"
#include <string>
#include <vector>
#include <list>
#include <map>
#include <optional>

// Forward declarations
class CGameObject;
class CGameActor;

void StageNonPcSpriteFiles(int job);
void StageRemoteWeaponFiles(const CGameActor& actor);
void StageGroundItemFiles(const std::string& resourceName);
bool ResolveNonPcSpritePaths(int job, char (&actPath)[MAX_PATH], char (&sprPath)[MAX_PATH]);
inline constexpr int kMvpTombJob = 565;

// One id per logic step. ProcessEffectState consumes it so the Sight/Ruwach
// relaunch counter stays on the same clock as effect 22/33.
void BeginEffectStateLogicStep();
class CRagEffect;
class CMsgEffect;
class UIBalloonText;
class UIChatRoomTitle;
class UIMerchantShopTitle;
class UIRechargeGage;
class UIPcGage;
class C3dActor;
class CTexture;

struct ACTOR_COLOR {
    u8 a, r, g, b;
};

struct COLOR {
    union {
        struct { u8 b, g, r, a; } s;
        u32 color;
    } u;
};

struct RENDER_INFO_RECT {
    float left, top, right, bottom, oow;
};

// struct matrix is in Types.h

struct PathCell {
    int x = 0;
    int y = 0;
    unsigned int arrivalTime = 0;
};

struct CPathInfo {
    std::vector<PathCell> m_cells;

    void Reset() { m_cells.clear(); }
    unsigned int GetTotalExpectedMovingTime() const {
        return m_cells.empty() ? 0u : m_cells.back().arrivalTime;
    }
};

// targetGid holds the attacker's GID. The reference stores hit-reaction speed
// at offset 36 and reuses the level word at offset 32 for cumulative damage.
// Keep the cumulative total separate here so queued hits retain their level.
// Selected server's DMGVAL_IGNORE still carries a skill animation.
constexpr int kSkillDamageNoNumber = -30000;

struct WBA {
    int message = 0;
    int damage = 0;
    u32 time = 0;
    u32 targetGid = 0;
    int tCellX = -1;
    int tCellY = -1;
    int effectId1 = -1;
    int effectId2 = -1;
    int effectLevel = 1;
    float attackedSpeedFactor = 1.0f;
    int sourceSkillId = -1;
    int cumulativeDamage = 0;
};
using Msg2Ai = companion_ai::Msg2Ai;
struct PROCEEDTYPE { int type; };

namespace companion_ai {
class Controller;
}

constexpr int kGameActorAttackStateId = 2;
constexpr int kGameActorDeathStateId = 3;
constexpr int kGameActorPickupStateId = 5;
constexpr int kGameActorSkillStateId = 7;
constexpr int kGameActorCastingStateId = 8;
constexpr int kGameActorCastingLoopStateId = 13;

//===========================================================================
// Actor Hierarchy
//===========================================================================

class CGameObject {
public:
    CGameObject() {}
    virtual ~CGameObject() {}
    virtual u8   OnProcess() { return 1; }
    virtual void OnActorDeleted(const CGameActor* actor) {}
    virtual void SendMsg(CGameObject* src, int msg, msgparam_t par1, msgparam_t par2, msgparam_t par3) {}
    virtual void Render(matrix* m) {}
    virtual int  Get8Dir(float rot);
};

class CRenderObject : public CGameObject {
public:
    CRenderObject();

    void SetForceAnimation(int act, int mot, int maxMot, int finishAct, int finishMot, int isAnim, u32 endTick, int isLoop);
    void SetForceAnimation2(u8 act, u8 mot, u8 act2, u8 mot2, u8 act3, u8 mot3,
        u8 act4, u8 mot4, u8 act5, u8 mot5, int isAnim, u32 endTick, int isLoop);
    void SetForceAnimEndTick(u32 tick);
    void ProcessForcedMotion();
    void SetArgb(int alpha, int red, int green, int blue);
    bool IsMotionFrozen() const;
    void ArmCastMotionFreeze(u32 duration, u32 now);
    void ClearCastMotionFreeze();
    void ExpireCastMotionFreeze(u32 now);
    bool HasBladeStopForceAnimation() const;
    void SetPacketBladeStop(bool source, bool target);
    bool GetBladeStopPose(int& action, int& motion);
    u32 GetRenderTint() const;

    vector3d m_pos;
    std::string m_bodyPaletteName;
    int m_baseAction;
    int m_curAction;
    int m_curMotion;
    int m_oldBaseAction;
    int m_oldMotion;
    int m_bodyPalette;
    float m_roty;
    float m_zoom;
    float m_shadowZoom;
    float m_motionSpeed;
    float m_lastPixelRatio;
    float m_loopCountOfmotionFinish;
    float m_modifyFactorOfmotionSpeed;
    float m_modifyFactorOfmotionSpeed2;
    int m_motionType;
    int m_stateId;
    int m_oldstateId;
    int m_sprShift;
    int m_sprAngle;
    int m_offsetOow;
    u32 m_colorOfSingleColor;
    u32 m_singleColorStartTick;
    u32 m_stateStartTick;
    ACTOR_COLOR m_oldColor;
    ACTOR_COLOR m_curColor;
    union {
        u32 m_sprArgb;
        COLOR m_sprColor;
    } m_u28;
    u8 m_isLieOnGround;
    u8 m_isMotionFinished;
    u8 m_isMotionFreezed;
    std::optional<u32> m_castFreezeEndTick;
    u8 m_isSingleColor;
    u8 m_isVisible;
    u8 m_isVisibleBody;
    u8 m_alwaysTopLayer;
    u8 m_isSprArgbFixed;
    u8 m_shadowOn;
    u8 m_shouldAddPickInfo;
    int m_isPc;
    int m_lastTlvertX;
    int m_lastTlvertY;
    u8 m_forceAct;
    u8 m_forceMot;
    u8 m_forceAct2[5];
    u8 m_forceMot2[5];
    u8 m_forceMaxMot;
    u8 m_forceAnimSpeed;
    u8 m_forceFinishedAct;
    u8 m_forceFinishedMot;
    u8 m_forceStartMot;
    int m_isForceState;
    int m_isForceAnimLoop;
    int m_isForceAnimation;
    int m_isForceAnimFinish;
    int m_isForceState2;
    int m_isForceState3;
    u32 m_forceStateCnt;
    std::optional<u32> m_forceStateEndTick;
    u32 m_forceStateStartTick = 0;
    int m_BodyLight;
    char m_BeZero;
    char m_BodyFlag;
    u8 m_BodySin, m_BodySin2, m_BodySin3, m_BodySin4, m_BodySin5;
    u16 m_BodyTime;
    u8 m_BodyTime2, m_BodyTime3;
    u16 m_FlyMove;
    u8 m_FlyNow;
    u16 m_camp;
    u16 m_charfont;
    u8 m_BodyAni, m_BodyAct, m_BodyAniFrame;
    CSprRes* m_sprRes;
    CActRes* m_actRes;

    virtual void SetRenderInfo(RENDER_INFO_RECT* rect, float f1, float f2);
    virtual void SetTlvert(float x, float y);
    virtual void SetAction(int act, int mot, int type);
    virtual void ProcessMotion();

protected:
    enum class BladeStopPresentation { None, Frozen, Pose };
    BladeStopPresentation m_bladeStop = BladeStopPresentation::None;
    bool m_packetBladeStopSource = false;
    bool m_packetBladeStopTarget = false;
};

class CAbleToMakeEffect : public CRenderObject {
public:
    CAbleToMakeEffect();
    virtual ~CAbleToMakeEffect();

    CRagEffect* LaunchEffect(int effectId, vector3d deltaPos = vector3d{ 0.0f, 0.0f, 0.0f }, float fRot = 0.0f);
    void DetachEffects();
    void RemoveEffectById(int effectId);
    bool RemoveAttachedEffect(CRagEffect* effect);
    void SendMsg(CGameObject* sender, int msg, msgparam_t par1, msgparam_t par2, msgparam_t par3) override;

    int m_efId;
    int m_Sk_Level;
    int m_isLoop;
    std::list<CRagEffect*> m_effectList;
    CRagEffect* m_beginSpellEffect;
    CRagEffect* m_magicTargetEffect;
};

class CDummyEffectLauncher : public CAbleToMakeEffect {
public:
    u8 OnProcess() override;
    void SendMsg(CGameObject* sender, int msg, msgparam_t par1, msgparam_t par2, msgparam_t par3) override;
    void Initialize(const vector3d& pos, int effectId, int lastTime, int extra);

private:
    int m_lastCnt = 300;
};

class CGroundScope : public CAbleToMakeEffect {
public:
    CGroundScope();

    u8 OnProcess() override;
    void Render(matrix* viewMatrix) override;
    void SendMsg(CGameObject* sender, int message, msgparam_t arg1, msgparam_t arg2, msgparam_t arg3) override;

private:
    int GetScopeSize(int skillId) const;

    u32 m_masterGid = 0;
    int m_groundPosX = 0;
    int m_groundPosY = 0;
    u32 m_lastingTime = 0;
    int m_scopeSize = 1;
    float m_rot = 0.0f;
    float m_rotSpeed = 0.0f;
    ro::visual::FrameClock m_rotationClock;
};

class CGameActor : public CAbleToMakeEffect {
public:
    CGameActor();
    virtual ~CGameActor();
    void ResetCompanionOrders(companion_ai::Kind kind);

    void SetChatBubbleText(const std::string& text, u32 untilTick);
    void ClearChatBubbleText();
    bool HasActiveChatBubble(u32 now) const;
    const std::string& GetChatBubbleText() const { return m_chatBubbleText; }
    void SetGuildInfo(int guildId, int emblemVersion);
    bool CanDisplayGuildEmblem() const;
    void MakePartyEffect(int AID);

    int m_moveDestX, m_moveDestY;
    int m_moveSrcX, m_moveSrcY;
    u32 m_speed;
    int m_isCounter, m_isTrickDead, m_isPlayHitWave, m_isAsuraAttack;
    char* m_emblemWnd;
    bool m_hasSiegeEmblem = false;
    char* m_WordDisplayWnd;
    char m_hitWaveName[128];
    u32 m_colorEndTick;
    u16 m_clevel;
    u32 m_MaxHp, m_Hp, m_MaxSp, m_Sp;
    u32 m_Exp;
    u16 m_Str, m_Int, m_Dex, m_Vit, m_Luk, m_Agi;
    vector3d m_accel;
    CPathInfo m_path;
    u32 m_moveStartTime;
    u8 m_isNeverAnimation;
    int m_pathStartCell;
    float m_dist;
    u32 m_lastProcessStateTime, m_lastServerTime, m_chatTick, m_targetGid;
    float m_attackMotion;
    int m_isBladeStop;
    u32 m_gid;
    int m_job, m_sex;
    std::string m_petAccessoryActName;
    CActRes* m_petAccessoryActRes=nullptr;
    UIBalloonText* m_balloon;
    UIChatRoomTitle* m_chatTitle;
    UIMerchantShopTitle* m_merchantShopTitle;
    UIRechargeGage* m_skillRechargeGage = nullptr;
    u32 m_petEmotionStartTick, m_skillRechargeStartTick = 0;
    std::optional<u32> m_skillRechargeEndTick;
    int m_chatWidth, m_chatHeight, m_nameWidth, m_xSize, m_ySize, m_headType;
    int m_doesLaunchEffect;
    float m_x1, m_z1, m_x2, m_z2;
    std::list<WBA> m_willBeAttackList, m_willBeAttackedList;
    int m_willBeDead, m_is99;
    char m_99;
    std::optional<u32> m_hellInfernoVisualTick;
    // ZC_SPIRITS_ATTRIBUTE may announce consumption just before the hit.
    struct SpiritCharms { int element = 0, count = 0; std::optional<u32> consumed; };
    SpiritCharms m_spiritCharms;
    struct SkillAnnouncement { int skill; u32 target, tick; };
    SkillAnnouncement m_skillAnnouncement{};
    std::optional<u32> m_jackFrostDue;
    struct FieldNotice { int skill, level; vector3d pos; u32 tick; bool pending; };
    std::optional<FieldNotice> m_fieldNotice;
    std::optional<u32> m_jackFrostFallback;
    int m_bodyState, m_effectState, m_healthState, m_pkState;
    int m_isSitting;
    float m_damageDestX, m_damageDestZ;
    u32 m_effectLaunchCnt, m_vanishTime;
    u32 m_effectLaunchStep;
    u32 m_hideFadeStartTick, m_hideFadeEndTick;
    int m_actorType, m_bIsMemberAndVisible, m_gdid, m_emblemVersion;
    companion_ai::Controller* m_homunAI = nullptr;
    companion_ai::Controller* m_merAI = nullptr;
    u8 m_objectType;
    bool m_corpseCreated = false;
    Msg2Ai m_homunMsg, m_homunResMsg, m_merMsg, m_merResMsg;
    CMsgEffect* m_birdEffect;
    CMsgEffect* m_iceEffect;
    CMsgEffect* m_curseEffect;
    CMsgEffect* m_sleepEffect;
    CMsgEffect* m_stunEffect;
    CMsgEffect* m_silenceEffect;
    CMsgEffect* m_angelusEffect;
    CMsgEffect* m_cartEffect;
    CMsgEffect* m_lastDamageNumberEffect;
    CMsgEffect* m_chatProhibitEffect = nullptr;
    CMsgEffect* m_pkEffect = nullptr;
    CMsgEffect* m_crusisEffect = nullptr;
    CMsgEffect* m_cursorEffect = nullptr;
    std::list<CMsgEffect*> m_msgEffectList;
    vector3d m_moveStartPos;
    vector3d m_moveEndPos;
    u32 m_moveEndTime;
    int m_isMoving;
    std::string m_chatBubbleText;

    virtual u8   ProcessState();
    bool MakeCorpse();
    void ProcessEffectState();
    void MakeSpecialAttackEffect(unsigned int targetGid, float hideTime);
    virtual void SendMsg(CGameObject* src, int msg, msgparam_t par1, msgparam_t par2, msgparam_t par3) override;
    bool ProcessStatusMsgEffectMessage(int msg);
    virtual int  Get8Dir(float rot) override;
    virtual void SetState(int state);
    void SetPetAccessoryActName(const char* actName);
    void SetNpcState(int state);
    virtual void ProcessWillBeAttacked();
    virtual void SetModifyFactorOfmotionSpeed(int attackMT);
    virtual int GetAttackMotion();
    virtual int GetWeapon() const { return -1; } // Ref/GameActor.cpp:2194
    virtual void RegisterPos();
    virtual void UnRegisterPos();
    void StartHideFade(u32 durationMs);
    void CancelHideFade();
    bool IsHideFadeActive(u32 now) const;
    u32 GetHideFadeAlpha(u32 now) const;
    bool ShouldDrawSprite(u32 now) const;
    bool IsNpcActor() const;
    void ReapplyConcealmentVisibility();
    void QueueWillBeAttacked(const WBA& hitInfo);
    void EnqueueWillBeAttacked(WBA* hit, int runningDamage, int forcedMessage);
    void HandleAttacked(const WBA& hit);
    void Am_Action(const int* arg);
    void Am_Skill(const int* arg);
    void Am_Groundskill(const int* arg);
    void StartMoveToCell(int cellX, int cellY, int pathFlag);
    void SetAttrState(int bodyState, int effectState, int healthState, bool changedNow);
    void SetShowEfst(u32 opt3);
    void RefreshShowEfstVisuals(bool status655Ending = false);
    // Skill 361 lands the persistent outline. Servers often skip 0x028A for
    // monsters, so this claim lasts the pre-renewal duration (20s per level)
    // and is OR'd into the OPT3 Assumptio bit. Status 110 does not start it.
    void BeginMagicPowerVisual();
    void BeginLocalAssumptioAura(int skillLevel);
    CMsgEffect* SpawnMsgSprite(int processType, const char* spritePath, const char* actPath, int action, float zoom);
    void DeleteMatchingEffect(CMsgEffect* effect);
    void DeleteTotalNumber(int kind);
    bool HasSkillRechargeEnded(u32 now) const;
    void ProcessSkillRechargeGageOverlay(int screenCenterX, int screenTopY);
    void DestroySkillRechargeGage();

private:
    u32 m_showEfst = 0;
    u32 m_visibleShowEfst = 0;
    std::optional<u32> m_magicPowerUntil;
    u32 m_localAssumptioUntil = 0;
    std::vector<int> m_showEfstIconClaims;
    struct ShowEfstInstance {
        CRagEffect* effect;
        int marker;
        int option;
    };
    std::map<int, ShowEfstInstance> m_showEfstVisuals;
};

class CMsgEffect : public CGameObject {
public:
    CMsgEffect();
    ~CMsgEffect() override;

    void ProcessFalcon();
    u8 OnProcess() override;
    void OnActorDeleted(const CGameActor* actor) override;
    void SendMsg(CGameObject* sender, int msg, msgparam_t par1, msgparam_t par2, msgparam_t par3) override;
    bool ProcessOwnerMessage(CGameObject* sender, int msg);
    void Render(matrix* viewMatrix) override;

    int m_msgEffectType;
    int m_digit;
    int m_numberValue;
    int m_sprShift;
    int m_spriteActionIndex;
    int m_spriteMotionIndex;
    int m_lastProcessedSpriteMotionIndex;
    int m_falconStateCnt;
    int m_falconIsAttackTarget;
    int m_falconIsAnimation;
    float m_falconRotation;
    float m_falconMotionSpeed;
    u32 m_falconLastMotionTick;
    int m_alpha;
    u32 m_masterGid;
    u32 m_colorArgb;
    u32 m_stateStartTick;
    vector3d m_pos;
    vector3d m_orgPos;
    vector3d m_destPos;
    vector3d m_destPos2;
    vector3d m_followRenderPos;
    float m_zoom;
    float m_orgZoom;
    float m_followTravelDistance;
    u32 m_followLastRenderFrame;
    u32 m_followRenderTick;
    std::string m_customSpritePath;
    std::string m_customActPath;
    CGameActor* m_masterActor;
    u8 m_isVisible;
    u8 m_isDisappear;
    u8 m_removedFromOwner;
    u8 m_followInitialized;
    u8 m_followRenderInitialized;
    u8 m_followRenderAfterOwner;
};

void SetRuntimeActorCameraLongitude(float longitude);

class CGrannyPc : public CGameActor {
public:
    std::string m_imfName;
    int m_honor;
    int m_virtue;
    int m_headDir;
    int m_head;
    int m_headPalette;
    int m_weapon;
    int m_accessory;
    int m_accessory2;
    int m_accessory3;
    int m_shield;
    int m_shoe;
    int m_renderWithoutLayer;
    std::string m_headPaletteName;
    void* m_gage; // UIPcGage
    int m_pk_rank;
    int m_pk_total;
    C3dGrannyModelRes* m_GrannyActorRes;
    C3dGrannyModelRes* m_GrannyPartRes[10];
    granny_model_instance* m_Instance;
    void* m_rp[30]; // RPMesh
    void* m_rpPart[10][30];
    granny_pnt332_vertex* m_matVer[30];
    granny_pnt332_vertex* m_matVerPart[10][30];
    u32 m_fAniCnt[4]; // granny_system_clock
    u32 m_fLastAniCnt[4];
    float m_GameClock;
    int m_curAction;
    int m_baseAction;
    float m_fCurRot;
    u8 m_RenderAlpha;
    u32 m_nVertCol;
    int m_nLastActAnimation;
    int m_curFrame;
    char m_strJobFn[260];
    int m_nRenderType;
    void* m_pCellTex; // CTexture
    granny_control* m_Control[20];
    u8 m_isFirstProcess;
    int m_nUpdateAniFlag;
    void* m_pTex[10][30];
    void* m_pFaceArr[10][30];
    int m_nIndexNo[10][30];
    matrix m_matPose[30];
    char m_strJobSymbol[3];
    char m_strPartSymbol[8][30];
    char m_strBoneSymbol[3];
    void* m_pWorldPose; // granny_world_pose
    void* m_shadowTex; // CTexture
    std::vector<vector3d> m_shadowDotList;
    HairInfo m_hair;

    CGrannyPc();
    int GetWeapon() const override { return m_weapon; } // Ref/Pc.cpp:2454
    virtual ~CGrannyPc();
    virtual void SetAction(int act, int mot, int type) override;
    virtual void Render();
};

// New walk frames are composed on the render thread. Keep that to a couple
// of sprites per frame so turning or meeting other actors does not stall.
void ResetActorBillboardComposeBudget();
bool ActorBillboardComposeBudgetRemaining();

class CPc : public CGameActor {
public:
    CPc();
    int GetWeapon() const override { return m_weapon; } // Ref/Npc.cpp:859
    virtual ~CPc();
    virtual void SetState(int state) override;
    virtual void SetModifyFactorOfmotionSpeed(int attackMT) override;

    void InvalidateBillboard();
    void ReplaceNpcClass(int job);
    bool EnsureBillboardTexture(float cameraLongitude);
    bool WarmupPlayerBillboardCache();
    bool WarmupNonPcBillboardCache();
    void WarmupCommonBillboardCache();

    std::string m_imfName;
    int m_honor, m_virtue, m_headDir, m_head, m_headPalette, m_weapon;
    int m_accessory, m_accessory2, m_accessory3, m_shield, m_shoe, m_shoe_count;
    vector3d shoe_pos;
    int m_renderWithoutLayer;
    std::string m_headPaletteName;
    UIPcGage* m_gage;
    int m_pk_rank, m_pk_total;
    std::vector<CSprRes*> m_sprResList;
    std::vector<CActRes*> m_actResList;
    CTexture* m_billboardTexture;
    int m_billboardTextureOwned;
    int m_billboardTextureWidth;
    int m_billboardTextureHeight;
    int m_billboardAnchorX;
    int m_billboardAnchorY;
    tagRECT m_billboardOpaqueBounds;
    ro::visual::AuraClock m_auraClock;
    ro::visual::FrameClock m_weaponFlashClock;
    // Ref PC layers 0..4 are Assumptio, 5 is the main weapon.
    static constexpr int weaponLayer = 5;
    static constexpr int lightLayerCount = weaponLayer + 1;
    int m_cachedLightMask = 0;
    CTexture* m_lightLayerTextures[lightLayerCount]{};
    tagRECT m_lightLayerBounds[lightLayerCount]{};
    int m_lightLayerWidth = 0;
    int m_lightLayerHeight = 0;
    int m_lightLayerBodyAction = -1;
    int m_lightLayerHeadMotion = -1;
    int m_cachedBillboardBodyAction;
    int m_cachedBillboardHeadMotion;
    int m_cachedBillboardJob;
    int m_cachedBillboardHead;
    int m_cachedBillboardSex;
    int m_cachedBillboardBodyPalette;
    int m_cachedBillboardHeadPalette;
    int m_cachedBillboardWeapon;
    int m_cachedBillboardShield;
    int m_cachedNonPcResourceJob;
    CActRes* m_cachedNonPcActRes;
    CSprRes* m_cachedNonPcSprRes;
};

class CPlayer : public CPc {
public:
    CPlayer();
    virtual ~CPlayer();
    void SetState(int state) override;
    void SendMsg(CGameObject* sender,int message,msgparam_t arg1,msgparam_t arg2,msgparam_t arg3) override;

    void BeginPreMove(int destCellX, int destCellZ);
    void ProcessPreMove();
    bool HasPendingMoveAck(u32 now) const
    {
        constexpr u32 kMoveAckTimeoutMs = 1000;
        return m_isWaitingMoveAck && now - m_moveReqTick <= kMoveAckTimeoutMs;
    }

    int m_destCellX, m_destCellZ;
    u32 m_attackReqTime, m_preMoveStartTick;
    PROCEEDTYPE m_proceedType{};
    int m_preMoveOn, m_attackMode, m_isAttackRequest, m_isWaitingMoveAck, m_isPreengageStateOfMove;
    u32 m_proceedTargetGid, m_totalAttackReqCnt, m_tickOfMoveForAttack, m_moveReqTick, m_standTick;
    int m_skillId, m_skillAttackRange, m_skillUseLevel, m_gSkillDx, m_gSkillDy, m_preengageXOfMove, m_preengageYOfMove;
    CRagEffect* m_statusEffect;
};

struct SkillStandEntry {
    u32 aid = 0;
    u32 creatorAid = 0;
    int job = 0;
    int cellX = 0;
    int cellY = 0;
    u8 isVisible = 0;
};

class CBlurPC : public CPc {
public:
    explicit CBlurPC(CPc* source);
    u8 OnProcess() override;
    void Render(matrix* viewMatrix) override;
    void SendMsg(CGameObject* src, int msg, msgparam_t par1, msgparam_t par2, msgparam_t par3) override;

    bool m_renderEligible = false;
    u32 m_alphaDelta = 0x10000000u;
    float m_motionY = 0.0f;
};

class CSkill : public CGameActor {
public:
    CSkill();
    ~CSkill() override;

    u8 OnProcess() override;
    void Render(matrix* viewMatrix) override;
    void SendMsg(CGameObject* sender, int message, msgparam_t arg1, msgparam_t arg2, msgparam_t arg3) override;

    u32 m_launchCnt = 0;
    bool m_serverOwnedUnit = false;
    u32 m_fieldOwner = 0;
    int m_fieldLevel = 1;
    int m_fieldStep = -1;
    u32 m_SkillStartTime = 0;
    u32 m_aid = 0;
    C3dActor* m_3dactor = nullptr;
    CRagEffect* m_LoopEffect = nullptr;
    int m_effectId = -1;

private:
    void HideModel();
    void ShowModel(const char* modelName);
    const char* TrapModelName() const;
    void ApplyStandEntry(const SkillStandEntry& entry);
    void LaunchPeriodic(int effectId, int subtract);
    void LaunchLoop(int effectId);
    void PlayUnitWave(const char* name) const;
    bool EffectExists(int effectId) const;
};

class CGraffiSkill : public CSkill {
public:
    CGraffiSkill();
    ~CGraffiSkill() override;

    u8 OnProcess() override;
    void Render(matrix* viewMatrix) override;
    void SendMsg(CGameObject* sender, int message, msgparam_t arg1, msgparam_t arg2, msgparam_t arg3) override;

private:
    void OnInit();

    int m_offsX = 0;
    int m_offsY = 0;
    int m_groundPosX = 0;
    int m_groundPosY = 0;
    u32 m_lastingTime = 0;
    float m_rot = 0.0f;
    CTexture* m_tex = nullptr;
    char m_strMsg[80];
};

// Ref/Skill.cpp CArrowEffect (0x689150). Message 14 aims at an actor id.
// Message 64 aims at a world position. Skill 47 uses message 64.
class CArrowEffect : public CRenderObject {
public:
    CArrowEffect();
    ~CArrowEffect() override;

    u8 OnProcess() override;
    void Render(matrix* viewMatrix) override;
    void SendMsg(CGameObject* sender, int message, msgparam_t arg1, msgparam_t arg2, msgparam_t arg3) override;
    const vector3d& TargetPosition() const { return m_tPos; }

    // The 2008 SendMsg has a fourth argument (monster job). This client's
    // message signature does not, so MakeArrowEffect stores the job here first.
    void SetSpriteJob(int job);

protected:
    void ApplySpriteForJob(int job);
    void LoadSpriteResources();
    bool EnsureBillboard();

    vector3d m_sPos;
    vector3d m_tPos;
    vector3d m_moveSpeed;
    float m_hideTime;
    float m_fastFactor;
    u32 m_targetGid;
    int m_process;
    int m_spriteJob;
    std::string m_sprName;
    std::string m_actName;
    CTexture* m_billboardTexture;
    int m_cachedBillboardMotion;
};

class CMandraAttackEffect final : public CArrowEffect {
public:
    u8 OnProcess() override;
    void SendMsg(CGameObject* sender, int message, msgparam_t arg1, msgparam_t arg2, msgparam_t arg3) override;

private:
    float m_mandraHideTime = 0.0f;
    float m_motionSpeed = 1.0f;
    bool m_mandraMotionFinished = false;
};

class CItem : public CRenderObject {
public:
    CItem();
    ~CItem() override;

    u8 OnProcess() override;
    void Render(matrix* viewMatrix) override;
    int Get8Dir(float rot) override;

    vector3d GetBillboardPosition() const;
    bool EnsureBillboardTexture();
    void InvalidateBillboard();
    void TriggerDropAnimation();
    void StageGroundSpriteFiles() const;

    struct ScreenProjection {
        bool valid = false;
        unsigned frame;
        matrix view;
        vector3d position;
        int offsetX, offsetY, width, height, anchorX, anchorY;
        float hpc, vpc, screenScale;
        tagRECT opaque, rect;
        ro::cursor::PickRect pick;
        int centerX;
        float depth;
    };
    mutable ScreenProjection m_projection{};
    std::string m_resolvedName;
    unsigned long long m_resourceGeneration = 0;
    std::string m_itemName;
    std::string m_resourceName;
    u32 m_aid;
    u32 m_itemId;
    u16 m_amount;
    u16 m_tileX;
    u16 m_tileY;
    u8 m_identified;
    u8 m_subX;
    u8 m_subY;
    int m_isJumping;
    u32 m_dropStartTick;
    float m_dropHeightOffset;
    CTexture* m_billboardTexture;
    int m_billboardTextureOwned;
    int m_billboardTextureWidth;
    int m_billboardTextureHeight;
    int m_billboardAnchorX;
    int m_billboardAnchorY;
    tagRECT m_billboardOpaqueBounds;
    int m_cachedBillboardMotion;
};
