#pragma once
#include "Types.h"
#include "world/CursorSnap.h"
#include "world/MapVisibilityGrid.h"
#include "world/GameActor.h"
#include <string>
#include <map>
#include <list>
#include <memory>

struct BackgroundBuild;
#include <vector>

// Forward declarations
class CMode;
class C3dGround;
class C3dAttr;
class C3dActor;
class CPlayer;
class CGameObject;
class CGameActor;
class CItem;
class CSkill;
class CView;
class CTexture;
class CGndRes;
class C3dWorldRes;
class UIRechargeGage;

enum class WorldProjectileVisual {
    Arrow,
    Stone,
};

struct CLMInfo {
    u8 idata[8][8];
    u8 sdata[8][8][3];
};

struct CAttrCell {
    float h1, h2, h3, h4;
    int flag;
};

class C3dAttr : public CRes {
public:
    C3dAttr();
    ~C3dAttr() override;

    bool LoadFromBuffer(const char* fName, const unsigned char* buffer, int size) override;
    CRes* Clone() override;
    void Reset() override;
    float GetHeight(float x, float z) const;
    const CAttrCell* GetCell(int x, int y) const;

    int m_width;
    int m_height;
    int m_zoom;
    std::vector<CAttrCell> m_cells;
    std::vector<bool> m_waterTiles; // GAT 1.3, independent of walkability
};

struct SceneGraphNode {
    SceneGraphNode();
    ~SceneGraphNode();

    void ClearChildren();
    void Build(int level, int maxLevel);
    void InsertGround(C3dGround* ground, int level, int maxLevel);
    void InsertAttr(C3dAttr* attr, int level, int maxLevel);
    void InsertActor(CGameActor* actor, float x, float z);
    bool RemoveActor(CGameActor* actor);
    std::vector<CGameActor*>* GetActorList(float x, float z);
    const std::vector<CGameActor*>* GetActorList(float x, float z) const;
    SceneGraphNode* FindLeaf(float x, float z);
    const SceneGraphNode* FindLeaf(float x, float z) const;

    SceneGraphNode* m_parent;
    SceneGraphNode* m_child[4];
    struct { vector3d min, max; } m_aabb;
    vector3d m_center;
    vector3d m_halfSize;
    int m_needUpdate;
    std::vector<CGameActor*> m_actorList;
    C3dGround* m_ground;
    tagRECT m_groundArea;
    C3dAttr* m_attr;
    tagRECT m_attrArea;
};

class CLightmapMgr {
public:
    struct CLightmap {
        u8 brightObj[3];
        CTexture* surface;
        vector2d coor[4];
        u32 intensity[4];
    };

    CLightmapMgr();
    ~CLightmapMgr();

    void Reset();
    bool Create(const CGndRes& gnd);
    const CLightmap* GetLightmap(int index) const;

    std::vector<CLightmap> m_lightmaps;
    std::vector<CTexture*> m_lmSurfaces;
    int m_numLightmaps;
    int m_numLmSurfaces;
};

struct CGroundVertex {
    vector3d wvert;
    vector2d uv;
};

struct CGroundSurface {
    int textureId;
    int lightmapId;
    u32 color;
    CTexture* tex;
    CTexture* lmtex;
    vector2d lmuv[4];
    CGroundVertex vertex[4];
    // Per-corner diffuse. Shared corners take the neighboring tile's surface color.
    u32 cornerColor[4] = { 0xFFFFFFFFu, 0xFFFFFFFFu, 0xFFFFFFFFu, 0xFFFFFFFFu };
};

struct CGroundCell {
    float h[4];
    vector3d watervert[4];
    float cullCenterY = 0.0f;
    float cullRadius = 0.0f;
    int topSurfaceId;
    int frontSurfaceId;
    int rightSurfaceId;
    // Ref cellColor: min(255, 2 * lightmap center RGB). Added onto 3D vertices.
    u8 cellColor[3] = {};
};

struct GroundWater {
    float m_waterLevel{};
    int m_texAnimCycle{};
    int m_wavePitch{};
    int m_waveSpeed{};
    int m_waterSet{};
    float m_waveHeight{};
    CTexture* m_waterTex{};
    int m_waterCnt{};
    int m_waterOffset{};
    u32 m_lastWaterAnimTick{};
    u32 m_waterAnimAccumulator{};
    int m_waterType{};
    int m_waterAnimSpeed{};
};

class C3dGround : public GroundWater {
public:
    virtual ~C3dGround();
    bool AssignGnd(const CGndRes& gnd, const vector3d& lightDir, const vector3d& diffuseCol, const vector3d& ambientCol);
    void SetWaterInfo(float waterLevel, int waterType, int waterAnimSpeed, int wavePitch, int waveSpeed, float waveHeight);
    const CGroundCell* GetCell(int x, int y) const;
    const CGroundSurface* GetSurface(int index) const;
    // Ref C3dGround15::CalcLmIntensityFloatRGBAll / GetLmIntensityFloatRGBByGatCoor.
    void BuildGroundCornerColors();
    void BuildActorLightIntensities();
    void GetActorLightIntensity(float worldX, float worldZ, float& red, float& green, float& blue) const;
    // Ref C3dGround15::GetBrightObjVal. Missing cells contribute no extra light.
    void GetBrightObjColor(float worldX, float worldZ, int& red, int& green, int& blue) const;
    void RenderAttrTile(const matrix& viewMatrix, int attrX, int attrY, u32 color) const;
    void RenderGroundTile(const matrix& viewMatrix, int attrX, int attrY, u32 color, CTexture* texture,
        const vector2d uv[4], bool groundDecal = false) const;
    void FlushGround(const matrix& viewMatrix);

    C3dAttr* m_attr;
    int m_width;
    int m_height;
    float m_zoom;
    CLightmapMgr m_lightmapMgr;
    int m_numSurfaces;
    CTexture* m_pBumpMap;
    int m_isNewVer;
    int waterColumns = 0, waterRows = 0;
    std::vector<GroundWater> waterZones;
    const GroundWater& WaterAt(int x, int y) const;
    vector3d m_lightDir;
    vector3d m_diffuseCol;
    vector3d m_ambientCol;
    std::vector<std::string> m_textureNames;
    std::vector<CGroundSurface> m_surfaces;
    std::vector<CGroundCell> m_cells;
    // Inclusive horizontal span that can reach the water surface at any phase.
    struct WaterSpan { int first, last; };
    std::vector<WaterSpan> m_waterSpans;
    // Three floats (r, g, b) per gat cell. Empty until BuildActorLightIntensities.
    std::vector<float> m_actorLmRgb;
};

//===========================================================================
// CWorld  –  Manages all game objects, actors, and the 3D ground
//===========================================================================

class CWorld {
public:
    struct RenderDebugStats {
        u32 renderedGameObjects = 0;
        u32 renderedFixedEffects = 0;
        u32 renderedItems = 0;
        u32 renderedBillboards = 0;
        u32 renderedBackgroundObjects = 0;
        u32 skippedTinyBackgroundObjects = 0;
        u32 portalBootstrapActors = 0;
        double gameObjectRenderMs = 0.0;
        double itemRenderMs = 0.0;
        double portalBootstrapMs = 0.0;
        double billboardBuildMs = 0.0;
        double billboardSortMs = 0.0;
        double billboardRenderMs = 0.0;
        double backgroundRenderMs = 0.0;
    };

    CWorld();
    virtual ~CWorld();

    struct BillboardScreenEntry {
        CPc* actor;
        float screenY;
        float depthKey;
        float renderX[4];
        float renderY[4];
        float renderZ[4];
        float renderOow[4];
        float renderU[4];
        float renderV[4];
        float left;
        float top;
        float right;
        float bottom;
        float labelX;
        float labelY;
        float baseX;
        float baseY;
        float baseZ;
        float baseOow;
        void PlaceCursor(const matrix& view, ro::cursor::ActorSnapAnchor& anchor, int& x, int& y) const;
    };

    CMode* m_curMode;
    std::list<CGameObject*> m_gameObjectList;
    std::list<CGameActor*> m_actorList;
    std::list<CItem*> m_itemList;
    std::list<CSkill*> m_skillList;
    C3dGround* m_ground;
    CPlayer* m_player;
    C3dAttr* m_attr;
    std::vector<C3dActor*> m_bgObjList;
    ro::MapVisibilityGrid m_backgroundGrid;
    struct ScenerySelection {
        matrix view{};
        int width = 0, height = 0, x = 0, y = 0;
        float hpc = 0, vpc = 0;
        size_t count = 0;
        u32 tiny = 0;
        bool valid = false;
        std::vector<size_t> indices;
    };
    mutable ScenerySelection m_scenery;
    int m_bgObjCount;
    int m_bgObjThread;
    int m_isPKZone;
    int m_isSiegeMode;
    int m_isBattleFieldMode;
    int m_isEventPVPMode;
    vector3d m_bgLightDir;
    vector3d m_bgDiffuseCol;
    vector3d m_bgMaxDiffuseCol;
    vector3d m_bgAmbientCol;
    vector3d m_bgEnvDiffuseCol;
    bool m_isNightMode;
    C3dActor* m_skyActor;
    bool m_skyLoadAttempted;
    SceneGraphNode m_rootNode;
    SceneGraphNode* m_Calculated;
    std::vector<BillboardScreenEntry> m_renderEntries;
    mutable std::vector<BillboardScreenEntry> m_billboardFrameEntries;
    mutable std::map<u32, size_t> m_billboardFrameEntryByGid;
    mutable float m_billboardFrameZoom;
    mutable u64 m_billboardActorFingerprint;
    mutable u64 m_billboardFrameCombinedKey;
    mutable u64 m_billboardCachedCombinedKey;
    mutable bool m_billboardFrameCacheValid;
    mutable bool m_billboardFrameCacheDirty;
    mutable RenderDebugStats m_lastRenderStats;
    // Cursor into m_actorList while UpdateActors() is calling ProcessState().
    // Actor state changes (SetState death/walk → UnRegisterPos) remove entries
    // from m_actorList mid-iteration; UnregisterActor() advances this cursor
    // past the node being erased so the loop never dereferences a freed node.
    std::list<CGameActor*>::iterator m_actorUpdateCursor;
    bool m_actorUpdateActive = false;

    void ClearGround();
    void ClearBackgroundObjects();
    void ClearFixedObjects(bool preserveAttachedActorEffects = false);
    void ClearSky();
    bool EnsureSkyActor();
    void NotifyActorDeleted(const CGameActor* actor);
    void ResetSceneGraph();
    void RebuildSceneGraph();
    void InvalidateBillboardFrameCache();
    void SyncBillboardFrameCacheKey(u64 viewSnapTag);
    void UpdateBillboardActorFingerprint();
    void EnsureBillboardFrameCache(const matrix& viewMatrix, float cameraLongitude) const;
    const BillboardScreenEntry* FindBillboardFrameEntryByGid(u32 gid) const;
    void UpdateCalculatedNodeForTile(int tileX, int tileY);
    void RegisterActor(CGameActor* actor);
    void UnregisterActor(CGameActor* actor);
    CSkill* GetSkillByAID(u32 aid);
    CGameActor* GetGameActorByAID(u32 aid) const;
    bool RemoveGameObject(CGameObject* object);
    CSkill* MakeSkill(int job, int cellX, int cellY);
    bool RemoveSkill(u32 aid);
    bool RemoveSkillByJob(int job);
    std::vector<CGameActor*>* GetActorsAtWorldPos(float x, float z);
    const std::vector<CGameActor*>* GetActorsAtWorldPos(float x, float z) const;
    bool BuildGroundFromGnd(const CGndRes& gnd,
        const vector3d& lightDir,
        const vector3d& diffuseCol,
        const vector3d& ambientCol,
        float waterLevel,
        int waterType,
        int waterAnimSpeed,
        int wavePitch,
        int waveSpeed,
        float waveHeight);
    bool BuildBackgroundObjects(const C3dWorldRes& worldRes,
        const vector3d& lightDir,
        const vector3d& diffuseCol,
        const vector3d& ambientCol);
    bool AppendBackgroundObjects(const C3dWorldRes& worldRes,
        size_t startIndex,
        size_t maxActors,
        const vector3d& lightDir,
        const vector3d& diffuseCol,
        const vector3d& ambientCol,
        size_t* outNextIndex,
        bool clearExisting,
        std::shared_ptr<BackgroundBuild>* progress = nullptr);
    bool BuildFixedEffects(const C3dWorldRes& worldRes);
    bool AppendFixedEffects(const C3dWorldRes& worldRes,
        size_t startIndex,
        size_t maxEffects,
        size_t* outNextIndex,
        bool clearExisting);
    void UpdateGameObjects();
    void SetNightMode(bool enabled);
    void UpdateNightLighting();
    void RenderGameObjects(const matrix& viewMatrix, u32* outRenderedObjects = nullptr, u32* outRenderedFixedEffects = nullptr) const;
    void UpdateBackgroundObjects(const matrix* viewMatrix);
    void UpdateActors();
    void ProcessActorChatRoomTitles(const matrix& viewMatrix);
    void QueueBattlegroundCampMarkers(const matrix& viewMatrix, u16 localCamp);
    void ProcessActorSkillRechargeGages(const matrix& viewMatrix, float cameraLongitude,
        UIRechargeGage* npcProgressGauge = nullptr);
    void RenderSky(const matrix& viewMatrix, const vector3d& cameraPos, float cameraLongitude, float cameraLatitude);
    void RenderActors(const matrix& viewMatrix, float cameraLongitude);
    void RenderSiegeEmblems(const matrix& viewMatrix) const;
    bool GetPlayerScreenLabel(const matrix& viewMatrix,
        float cameraLongitude,
        int* outLabelX,
        int* outLabelY) const;
    // One lock retains its measured height in world units across sprite frames.
    struct AttackTargetAnchor {
        u32 gid = 0;
        float height = 0;
        float Top(u32 target, float baseY, float frameTop, float pixelsPerUnit);
    };
    // For a live actor already selected by picking or the runtime actor table.
    bool ProjectKnownActorMarker(const matrix& viewMatrix, float cameraLongitude,
        CGameActor* actor, int* outCenterX, int* outTopY, int* outLabelY,
        AttackTargetAnchor* lockAnchor = nullptr) const;
    bool GetActorScreenMarker(const matrix& viewMatrix,
        float cameraLongitude,
        u32 gid,
        int* outCenterX,
        int* outTopY,
        int* outLabelY = nullptr,
        AttackTargetAnchor* lockAnchor = nullptr) const;
    bool GetActorSpeechBubbleAnchor(const matrix& viewMatrix,
        u32 gid,
        int* outCenterX,
        int* outBottomY) const;
    bool GetSkillSpeechBubbleAnchor(const matrix& viewMatrix,
        u32 aid,
        int* outCenterX,
        int* outBottomY) const;
    bool FindHoveredActorScreen(const matrix& viewMatrix,
        float cameraLongitude,
        int screenX,
        int screenY,
        CGameActor** outActor,
        int* outLabelX,
        int* outLabelY,
        bool includeLocalPlayer = false) const;
    bool ResolveCursorSnap(const matrix& viewMatrix, float cameraLongitude,
        int screenX, int screenY, ro::cursor::SnapActor actorKind, bool allowItems,
        ro::cursor::ActorSnapAnchor& anchor, int* outX, int* outY) const;
    bool FindHoveredSkillScreen(const matrix& viewMatrix,
        int screenX,
        int screenY,
        CSkill** outSkill) const;
    bool GetGroundItemScreenMarker(const matrix& viewMatrix,
        u32 aid,
        int* outCenterX,
        int* outTopY,
        int* outLabelY = nullptr) const;
    bool FindHoveredGroundItemScreen(const matrix& viewMatrix,
        int screenX,
        int screenY,
        CItem** outItem,
        int* outLabelX,
        int* outLabelY) const;
    void SpawnProjectileEffect(const vector3d& startPos,
        const vector3d& targetPos,
        u32 targetGid,
        WorldProjectileVisual visual,
        float travelFrames,
        float delayFrames = 0.0f);
    bool HasWarpAtAttrCell(int attrX, int attrY) const;
    void PrepareBackgroundObjects(const matrix& viewMatrix) const;
    void RenderBackgroundObjects(const matrix& viewMatrix) const;
    void BeginMapTerrainLoad();
    void SetMapTerrain(C3dAttr* attr);
    void ApplyMapCellType(int x, int y, int type);
    int GetMapCellType(int x, int y) const;
    bool IsMapCellWalkable(int x, int y) const;

private:
    bool m_waitingForMapTerrain = false;
    std::map<std::pair<int, int>, int> m_mapCellTypes;
};

extern CWorld g_world;

void LaunchLevelUpEffect(CGameActor* actor, u32 effectId);
