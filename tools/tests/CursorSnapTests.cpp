#include "world/CursorSnap.h"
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
struct CGameActor { int m_job=1002; } monster;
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
struct CWorld {
    struct Entry { CGameActor* actor; float left,top,right,bottom; };
    std::vector<Entry> m_billboardFrameEntries{{&monster,200,200,220,240}};
    std::vector<CItem*> m_itemList{&item};
    bool FindHoveredActorScreen(const matrix&,float,int x,int y,CGameActor** actor,int*,int*) const {
        const auto p=ro::cursor::ExpandPickRect({200,200,220,240},g_renderer.m_screenXFactor,40);
        *actor=(x>p.left&&x<p.right&&y>p.top&&y<p.bottom)?&monster:nullptr;
        return *actor!=nullptr;
    }
    bool FindHoveredGroundItemScreen(const matrix&,int,int,CItem**,int*,int*) const;
    bool ResolveCursorSnap(const matrix&,float,int,int,ro::cursor::SnapActor,bool,int*,int*) const;
};
enum class ShortcutSkillUseMode { ActorTarget,GroundTarget,SkillTarget };
ShortcutSkillUseMode ResolveShortcutSkillUseMode(u16 id) {
    return id==28 || id==231 || id==10000?ShortcutSkillUseMode::ActorTarget:ShortcutSkillUseMode::GroundTarget;
}
bool uiBlocked=false;
bool IsWorldHoverBlockedByUi(int,int) { return uiBlocked; }
struct View { matrix m; const matrix& GetViewMatrix() const { return m; } float GetCameraLongitude() const { return 0; } } view;
struct CGameMode {
    static constexpr int MapLoading_None=0;
    CWorld* m_world=nullptr; View* m_view=&view;
    int m_mapLoadingStage=0,m_canRotateView=0,m_isLeftButtonHeld=0,m_dragType=0;
    struct { int id=0,level=0,attackRange=0,useType=0; } m_skillUseInfo;
    bool ResolveCursorDrawPosition(int,int,int*,int*) const;
};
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
    item.rect={205,216,215,226};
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
    mode.m_skillUseInfo={28,10,0,2}; assert(mode.ResolveCursorDrawPosition(210,220,&x,&y));
    assert(mode.ResolveCursorDrawPosition(105,105,&x,&y));
    g_session.m_monsterSnapOnSkill=false;
    assert(!mode.ResolveCursorDrawPosition(210,220,&x,&y));
    assert(mode.ResolveCursorDrawPosition(105,105,&x,&y));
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
