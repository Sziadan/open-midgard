#include <cassert>
#include <cstdint>
#include <iostream>
#include <optional>
using msgparam_t=std::intptr_t;
struct CGameActor {int m_isSitting=0,m_baseAction=0,m_curAction=0;} player;
struct World {CGameActor* m_player=&player;} world;
struct CGameMode {
    void StopAutoFollow() {}
    World* m_world=&world;
    struct GroundWalk {};
    std::optional<GroundWalk> m_groundWalk;
    int m_isOnQuest=0,m_isPlayerDead=0,m_isLeftButtonHeld=0,m_hasHeldMoveTarget=0;
    int m_lastMoveRequestCellX=-1,m_lastMoveRequestCellY=-1,m_lastMoveRequestTick=0,m_lastAttackRequestTick=0;
    int m_lastMonGid=0,m_lastLockOnMonGid=0,m_leftBtnClickTick=0;
    struct {int id=0,level=0,attackRange=0,useType=0;} m_skillUseInfo;
    int Click(msgparam_t wparam,msgparam_t lparam);
};
bool modal=false,shift=false,validTarget=true;
bool companionGround=false;
bool companionActor=false;
int casts=0,turns=0,moves=0,attacks=0,pickups=0,talks=0,selections=0,skillChaseClears=0;
constexpr int VK_SHIFT=16;
int GetKeyState(int){return shift?0x8000:0;}
int GetTickCount(){return 1000;}
struct {void* m_chatRoomWnd=nullptr;bool HasActiveNpcDialog(){return modal;}} g_windowMgr;
void ClearPickupIntent(CGameMode&){}
void ClearAttackChaseHint(CGameMode&){}
void ClearSkillChase(CGameMode&){++skillChaseClears;}
void ClearPendingSkillUse(CGameMode& mode){mode.m_skillUseInfo.id=0;mode.m_skillUseInfo.level=0;mode.m_skillUseInfo.useType=0;}
bool TryRequestPendingSkillFromScreenPoint(CGameMode& mode,int,int){
    ++casts;
    if(!validTarget)return false;
    ClearPendingSkillUse(mode);return true;
}
void TryRequestChangeDirFromScreenPoint(CGameMode&,int,int){++turns;}
bool TryRequestGroundItemFromScreenPoint(CGameMode&,int,int){++pickups;return false;}
bool TryRequestAttackFromScreenPoint(CGameMode&,int,int){++attacks;return false;}
bool TryRequestNpcTalkFromScreenPoint(CGameMode&,int,int){++talks;return false;}
bool TrySelectPcTargetFromScreenPoint(CGameMode&,int,int){++selections;return false;}
namespace companion_ai {
enum class Kind { Homunculus, Mercenary };
}
bool TryHandleCompanionGroundClick(CGameMode&,companion_ai::Kind kind,int,int)
{
    assert(kind == companion_ai::Kind::Mercenary);
    return companionGround;
}
bool TryHandleCompanionActorClick(CGameMode&,companion_ai::Kind kind,int,int)
{
    assert(kind == companion_ai::Kind::Mercenary);
    return companionActor;
}
void UpdateHeldMoveTargetFromScreenPoint(CGameMode&,int,int){}
void PumpHeldMoveRequest(CGameMode&){++moves;}
#include "SkillTargetClickBodies.inc"
int main(){
    {CGameMode mode;mode.m_skillUseInfo={28,0,5,2};assert(HasPendingSkillUse(mode));
        mode.m_skillUseInfo.level=-2;assert(HasPendingSkillUse(mode));
        mode.m_skillUseInfo={10000,0,5,0};assert(!HasPendingSkillUse(mode));}
    for(bool valid:{false,true}){
        CGameMode mode;mode.m_skillUseInfo={10000,0,5,2};validTarget=valid;casts=0;
        assert(mode.Click(100,200)==1 && casts==1 && mode.m_skillUseInfo.id==0
            && mode.m_skillUseInfo.level==0 && mode.m_skillUseInfo.useType==0 && mode.m_skillUseInfo.attackRange==5);
    }
    // Actor-target and ground-target shortcuts must both work with Shift held.
    for(int skill:{28,89})for(bool modifier:{false,true}){
        CGameMode mode;mode.m_skillUseInfo={skill,1,5,skill==89?1:2};
        shift=modifier;validTarget=true;
        casts=turns=moves=attacks=pickups=talks=selections=skillChaseClears=0;
        assert(mode.Click(100,200)==1);
        assert(casts==1&&turns==0&&moves==0&&attacks==0&&pickups==0&&skillChaseClears==0);
        assert(mode.m_skillUseInfo.id==0&&!mode.m_isLeftButtonHeld);
    }
    // Source78 consumes invalid character-target clicks without turning or walking.
    CGameMode mode;mode.m_skillUseInfo={28,1,5,2};shift=true;validTarget=false;
    casts=turns=moves=attacks=0;
    assert(mode.Click(100,200)==1&&casts==1&&turns==0&&moves==0&&attacks==0);
    assert(mode.m_skillUseInfo.id==0 && mode.m_skillUseInfo.useType==0 && mode.m_skillUseInfo.attackRange==5);
    // Ordinary Shift-click and seated turning retain their existing behavior.
    mode.m_skillUseInfo={};turns=casts=0;
    assert(mode.Click(100,200)==1&&turns==1&&casts==0);
    shift=false;player.m_isSitting=1;turns=0;
    assert(mode.Click(100,200)==1&&turns==1);
    player.m_isSitting=0;moves=turns=0;
    assert(mode.Click(100,200)==1&&moves==1&&turns==0);
    // Source room context also selects turn-only ground clicks, even standing.
    g_windowMgr.m_chatRoomWnd=&player;moves=turns=0;
    assert(mode.Click(100,200)==1&&turns==1&&moves==0);
    mode.m_skillUseInfo={28,1,5,2};validTarget=true;casts=turns=moves=0;
    assert(mode.Click(100,200)==1&&casts==1&&turns==0&&moves==0);
    mode.m_skillUseInfo={28,3,5,0};casts=turns=moves=0;
    assert(mode.Click(100,200)==1&&casts==0&&turns==1&&moves==0);
    g_windowMgr.m_chatRoomWnd=nullptr;
    companionGround=true;
    mode.m_skillUseInfo={89,1,5,1};casts=turns=moves=0;
    assert(mode.Click(100,200)==1&&casts==1&&turns==0&&moves==0&&!mode.m_skillUseInfo.useType);
    casts=0;
    mode.m_skillUseInfo={28,1,5,2};validTarget=true;
    assert(mode.Click(100,200)==1&&casts==1);
    casts=turns=moves=0;
    assert(mode.Click(100,200)==1&&casts==0&&turns==0&&moves==0&&!mode.m_isLeftButtonHeld);
    companionGround=false;
    companionActor=true;attacks=pickups=turns=moves=0;
    assert(mode.Click(100,200)==1&&attacks==0&&pickups==0&&turns==0&&moves==0);
    companionActor=false;
    // NPC modal handling still takes precedence over world actions.
    modal=true;mode.m_skillUseInfo={28,1,5,2};casts=turns=moves=0;
    assert(mode.Click(100,200)==1&&casts==0&&turns==0&&moves==0);
    std::cout<<"Production click dispatch: Shift skill targeting, invalid targets, ordinary turning/movement and NPC gating passed\n";
}
