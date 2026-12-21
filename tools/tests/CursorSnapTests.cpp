#include "world/CursorSnap.h"
#include "world/SkillCursorSnap.h"
#include <cassert>
#include <vector>
#include <iostream>
#include <cstdint>
using u16=std::uint16_t;
struct matrix {};
struct POINT { int x,y; };
struct RECT { int left,top,right,bottom; };
struct { float m_screenXFactor=1; } g_renderer;
struct {
    bool m_monsterSnapOnSkill = true;
    bool m_monsterSnapOnAttack = false;
    bool m_isItemSnap = false;
} g_session;
struct tlvertex3d { float x=210,y=240,oow=1; };
bool ProjectPoint(const decltype(g_renderer)&, const matrix&, tlvertex3d pos, tlvertex3d* out) {
    *out=pos; return true;
}
struct CGameActor { int m_job=1002, m_isPc=0, m_objectType=0, m_headType=0; unsigned m_gid=1; tlvertex3d m_pos; } monster;
struct CItem {
    RECT rect{100,100,110,110};
    float depth=0.5f;
    bool visible=true;
    mutable struct { ro::cursor::PickRect pick; } m_projection{};
} item;
bool GetGroundItemScreenRect(const matrix&,const CItem& item,RECT* rect,int* x,int* top,int* label,float* depth) {
    if (!item.visible) return false;
    const auto& r=item.rect;
    item.m_projection.pick=ro::cursor::ExpandPickRect(
        {float(r.left),float(r.top),float(r.right),float(r.bottom)},g_renderer.m_screenXFactor,34);
    if (rect) *rect=item.rect;
    if (x) *x=(item.rect.left+item.rect.right)/2;
    if (top) *top=item.rect.top;
    if (label) *label=item.rect.top;
    if (depth) *depth=item.depth;
    return true;
}
struct CSkill {} skill;
bool overUnit=false;
struct CWorld {
    struct BillboardScreenEntry {
        CGameActor* actor; float left,top,right,bottom; float baseX=210,baseY=240,baseOow=1;
        void PlaceCursor(const matrix&,ro::cursor::ActorSnapAnchor&,int&,int&) const;
    };
    std::vector<BillboardScreenEntry> m_billboardFrameEntries{{&monster,200,200,220,240}};
    std::vector<CItem*> m_itemList{&item};
    bool FindHoveredActorScreen(const matrix&,float,int x,int y,CGameActor** actor,int*,int*,bool=false) const {
        const auto p=ro::cursor::ExpandPickRect({200,200,220,240},g_renderer.m_screenXFactor,40);
        *actor=(x>p.left&&x<p.right&&y>p.top&&y<p.bottom)?&monster:nullptr;
        return *actor!=nullptr;
    }
    bool FindHoveredGroundItemScreen(const matrix&,int,int,CItem**,int*,int*) const;
    bool ResolveCursorSnap(const matrix&,float,int,int,ro::cursor::SnapActor,bool,ro::cursor::ActorSnapAnchor&,int*,int*) const;
};
enum class ShortcutSkillUseMode { ActorTarget,GroundTarget,SkillTarget };
bool uiBlocked=false;
bool IsWorldHoverBlockedByUi(int,int) { return uiBlocked; }
struct View { matrix m; const matrix& GetViewMatrix() const { return m; } float GetCameraLongitude() const { return 0; } } view;
struct CGameMode {
    static constexpr int MapLoading_None=0;
    CWorld* m_world=nullptr; View* m_view=&view;
    int m_mapLoadingStage=0,m_canRotateView=0,m_isLeftButtonHeld=0,m_dragType=0;
    struct { int id=0,level=0,attackRange=0,useType=0; } m_skillUseInfo;
    ro::cursor::ActorSnapAnchor m_cursorAnchor;
    bool ResolveCursorDrawPosition(int,int,int*,int*);
};
ShortcutSkillUseMode ResolvePendingSkillUseMode(const CGameMode& mode) {
    return mode.m_skillUseInfo.useType==2 || mode.m_skillUseInfo.useType==4
        ? ShortcutSkillUseMode::ActorTarget : ShortcutSkillUseMode::GroundTarget;
}
CSkill* PickPendingSkillUnit(const CGameMode&, int, int) { return overUnit ? &skill : nullptr; }
const auto* FindSkillSnap(const CGameMode& mode, int x, int y, const CGameActor* direct) {
    return ro::cursor::SkillSnapEntry(mode.m_world->m_billboardFrameEntries,direct,x,y,
        g_renderer.m_screenXFactor,[&](const CGameActor& actor) {
            return mode.m_skillUseInfo.id==231 ? actor.m_job>6000 && actor.m_job<6048
                : actor.m_job>1000 && actor.m_job<4000;
        });
}
#include "CursorSnapBodies.inc"
int main() {
    auto p=ro::cursor::ExpandPickRect({0,0,10,10},1,34);
    assert(p.left==-12 && p.right==22 && p.top==-12 && p.bottom==22);
    p=ro::cursor::ExpandPickRect({0,0,100,120},1,40);
    assert(p.left==0 && p.right==100 && p.bottom==120);
    p=ro::cursor::ExpandPickRect({0,0,10,10},2,34);
    assert(p.left==-29 && p.right==39);
    CWorld world; CGameMode mode; mode.m_world=&world;
    int rawX=89,rawY=105,x=rawX,y=rawY;
    assert(!mode.ResolveCursorDrawPosition(rawX,rawY,&x,&y) && x==rawX && y==rawY);
    assert(!mode.ResolveCursorDrawPosition(191,220,&x,&y));
    g_session.m_isItemSnap=true;
    assert(mode.ResolveCursorDrawPosition(rawX,rawY,&x,&y) && x==105 && y==105);
    assert(rawX==89 && rawY==105);
    assert(!mode.ResolveCursorDrawPosition(88,105,&x,&y));
    g_session.m_monsterSnapOnAttack=true;
    assert(mode.ResolveCursorDrawPosition(191,220,&x,&y) && x==210 && y==220);
    // A monster-sprite NPC changes poses while the pointer stays still.
    auto& entry = world.m_billboardFrameEntries.front();
    monster.m_objectType=6;
    for (int frame=0; frame<60; ++frame) {
        entry.left = 200 - frame % 8;
        entry.top = 200 - frame % 10;
        assert(mode.ResolveCursorDrawPosition(191,220,&x,&y) && x==210 && y==220);
    }
    uiBlocked=true; // Dialogue takes over the pointer.
    assert(!mode.ResolveCursorDrawPosition(191,220,&x,&y));
    uiBlocked=false;
    monster.m_objectType=0;
    entry = {&monster,200,200,220,240};
    entry.left -= 8; entry.top -= 10;
    assert(mode.ResolveCursorDrawPosition(191,220,&x,&y) && x==210 && y==220);
    // Only the live projection moves while the pick cache stays unchanged.
    monster.m_pos.x += 3; monster.m_pos.y -= 2;
    assert(mode.ResolveCursorDrawPosition(191,220,&x,&y) && x==213 && y==218);
    monster.m_pos.oow = 1.25f;
    assert(mode.ResolveCursorDrawPosition(191,220,&x,&y) && x==213 && y==213);
    monster.m_pos = {};
    monster.m_gid = 2;
    assert(mode.ResolveCursorDrawPosition(191,220,&x,&y) && x==206 && y==215);
    monster.m_gid = 1;
    entry = {&monster,200,200,220,240};
    item.rect={205,216,215,226};
    // Same Poring job, but neither a pet nor loot behind it should pull the cursor.
    monster.m_objectType=7;
    x=191; y=220;
    assert(!mode.ResolveCursorDrawPosition(191,220,&x,&y) && x==191 && y==220);
    assert(!mode.ResolveCursorDrawPosition(208,219,&x,&y));
    monster.m_objectType=0;
    monster.m_headType=100;
    assert(!mode.ResolveCursorDrawPosition(191,220,&x,&y));
    monster.m_headType=0;
    assert(mode.ResolveCursorDrawPosition(191,220,&x,&y) && x==210 && y==220);
    g_session.m_monsterSnapOnAttack=false;
    x=208;y=219;
    assert(!mode.ResolveCursorDrawPosition(208,219,&x,&y) && x==208 && y==219);
    g_session.m_monsterSnapOnAttack=true;
    assert(mode.ResolveCursorDrawPosition(208,219,&x,&y) && x==210 && y==220);
    item.rect={100,100,110,110};
    monster.m_job=45; assert(!mode.ResolveCursorDrawPosition(210,220,&x,&y)); monster.m_job=1002;
    uiBlocked=true; assert(!mode.ResolveCursorDrawPosition(105,105,&x,&y)); uiBlocked=false;
    mode.m_dragType=1; assert(!mode.ResolveCursorDrawPosition(105,105,&x,&y)); mode.m_dragType=0;
    mode.m_isLeftButtonHeld=1; assert(!mode.ResolveCursorDrawPosition(105,105,&x,&y)); mode.m_isLeftButtonHeld=0;
    mode.m_skillUseInfo={30,3,12,0}; assert(mode.ResolveCursorDrawPosition(105,105,&x,&y));
    mode.m_skillUseInfo={89,10,0,1}; assert(!mode.ResolveCursorDrawPosition(210,220,&x,&y));
    assert(!mode.ResolveCursorDrawPosition(105,105,&x,&y));
    g_session.m_monsterSnapOnAttack=false;
    mode.m_skillUseInfo={28,10,0,2};
    assert(mode.ResolveCursorDrawPosition(210,220,&x,&y));
    entry.right += 12;
    assert(mode.ResolveCursorDrawPosition(210,220,&x,&y) && x==210 && y==220);
    entry.right -= 12;
    assert(!mode.ResolveCursorDrawPosition(105,105,&x,&y)); // loot cannot take a cast
    assert(mode.ResolveCursorDrawPosition(210,247,&x,&y) && x==210 && y==220);
    assert(!mode.ResolveCursorDrawPosition(210,251,&x,&y));
    overUnit=true; assert(!mode.ResolveCursorDrawPosition(210,220,&x,&y)); overUnit=false;
    CGameActor other{2001};
    other.m_gid=2;
    world.m_billboardFrameEntries.push_back({&other,220,245,230,260});
    assert(mode.ResolveCursorDrawPosition(217,248,&x,&y) && x==225 && y==252);
    other.m_job=45;
    assert(mode.ResolveCursorDrawPosition(217,248,&x,&y) && x==210 && y==220);
    monster.m_job=45; other.m_job=2001;
    assert(!mode.ResolveCursorDrawPosition(219,239,&x,&y)); // invalid direct pick wins
    monster.m_job=1002;
    world.m_billboardFrameEntries.pop_back();
    mode.m_skillUseInfo={89,1,0,4}; // pending target type takes precedence over skill id
    assert(mode.ResolveCursorDrawPosition(210,247,&x,&y));
    g_session.m_monsterSnapOnSkill=false;
    assert(!mode.ResolveCursorDrawPosition(210,220,&x,&y));
    assert(!mode.ResolveCursorDrawPosition(105,105,&x,&y));
    g_session.m_isItemSnap=false;
    assert(!mode.ResolveCursorDrawPosition(105,105,&x,&y));
    g_session.m_monsterSnapOnSkill=true;
    mode.m_skillUseInfo={10000,0,5,2};assert(mode.ResolveCursorDrawPosition(210,220,&x,&y));
    assert(!mode.ResolveCursorDrawPosition(105,105,&x,&y));
    mode.m_skillUseInfo={231,1,5,2};
    g_session.m_isItemSnap=true;
    assert(!mode.ResolveCursorDrawPosition(105,105,&x,&y));
    assert(!mode.ResolveCursorDrawPosition(210,220,&x,&y));
    g_session.m_monsterSnapOnSkill=false;
    monster.m_job=6000; assert(!mode.ResolveCursorDrawPosition(208,219,&x,&y));
    monster.m_job=6001; assert(mode.ResolveCursorDrawPosition(208,219,&x,&y) && x==210 && y==220);
    monster.m_job=6047; assert(mode.ResolveCursorDrawPosition(208,219,&x,&y) && x==210 && y==220);
    monster.m_job=6048; assert(!mode.ResolveCursorDrawPosition(208,219,&x,&y));
    monster.m_job=6001;
    uiBlocked=true; assert(!mode.ResolveCursorDrawPosition(208,219,&x,&y)); uiBlocked=false;
    mode.m_skillUseInfo={231,1,5,0};
    assert(!mode.ResolveCursorDrawPosition(208,219,&x,&y));
    assert(mode.ResolveCursorDrawPosition(89,105,&x,&y) && x==105 && y==105);
    std::cout << "Production cursor checks passed: minimum pick bounds, item/monster centers, physical input preserved, UI/drag/ground targeting excluded\n";
}
