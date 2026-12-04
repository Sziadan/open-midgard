#include "core/Timer.h"
#include <cassert>
#include <cmath>
#include <cstdint>
#include <iostream>
#include <map>
#include <vector>
using u32=std::uint32_t;
using s16=std::int16_t;
struct vector3d { float x=0,y=0,z=0; };
struct CellPos { int x=0,y=0; };
struct CPathInfo {
    std::vector<CellPos> m_cells;
    void Reset() { m_cells.clear(); }
};
struct CGameActor {
    int m_isVisible=0,m_moveSrcX=0,m_moveSrcY=0,m_moveDestX=0,m_moveDestY=0,
        m_lastTlvertX=0,m_lastTlvertY=0,m_isMoving=0,m_isWaitingMoveAck=1,m_isSitting=0,state=1;
    int m_pathStartCell=0,m_isPc=0;
    int m_preMoveOn = 0, m_destCellX = 0, m_destCellZ = 0;
    u32 m_preMoveStartTick = 0, m_speed = 0;
    u32 m_gid=42,m_moveStartTime=0,m_moveEndTime=999;
    vector3d m_pos,m_moveStartPos,m_moveEndPos;
    CPathInfo m_path;
    void UnRegisterPos() {}
    void RegisterPos() {}
    void ReapplyConcealmentVisibility() {}
    void SetState(int value) { state=value; }
    void BeginPreMove(int destCellX, int destCellZ);
    void ProcessPreMove();
};
using CPlayer = CGameActor;
struct C3dAttr { int m_width=128,m_height=128,m_zoom=5; };
struct World {
    CPlayer* m_player=nullptr;
    C3dAttr* m_attr=nullptr;
    struct { void RemoveActor(CGameActor*) {} } m_rootNode;
    void RegisterActor(CGameActor*) {}
} world;
struct CGameMode {
    enum { MapLoading_None=0 };
    World* m_world=&world;
    int m_mapLoadingStage=0,m_attackChaseSourceCellX=0,m_attackChaseSourceCellY=0;
    int m_lastMoveRequestCellX=90,m_lastMoveRequestCellY=80;
    u32 m_lastActorBootstrapPacketTick=0,m_lastPcGid=0,m_lastMoveRequestTick=100;
    std::map<u32,u32> m_aidList;
    std::map<u32,CellPos> m_actorPosList;
    std::map<u32,CGameActor*> m_runtimeActors;
};
struct Session {
    int m_playerPosX=90,m_playerPosY=80,m_playerDir=3;
    u32 m_speed = 150, m_aid = 42;
    u32 GetAveragePingTime() const { return 10; }
    u32 GetServerTime() { return 1200; }
    void SetPlayerPosDir(int x,int y,int dir) { m_playerPosX=x;m_playerPosY=y;m_playerDir=dir; }
} g_session;
struct PacketView { const unsigned char* data; int packetLength; unsigned short packetId; };
u32 ReadLE32(const unsigned char* b) { return u32(b[0])|(u32(b[1])<<8)|(u32(b[2])<<16)|(u32(b[3])<<24); }
unsigned short ReadLE16(const unsigned char* b) { return b[0]|(b[1]<<8); }
u32 GetTickCount() { return 1300; }
void LogActorPacketSeenOnce(const PacketView&) {}
CGameActor* EnsureRuntimeActor(CGameMode& mode,u32 gid) { return gid==42 ? mode.m_world->m_player : nullptr; }
CGameActor* FindActorByServerId(CGameMode& mode,u32 gid) { return EnsureRuntimeActor(mode,gid); }
float TileToWorldCoordX(World*,int x) { return float(x*5); }
float TileToWorldCoordZ(World*,int y) { return float(y*5); }
float ResolveActorHeight(World*,float,float) { return -7; }
namespace ro::net {
struct Profile { unsigned short actorSetPositionHighJump=0x1ff; };
Profile GetActiveMapReceiveProfile() { return {}; }
bool IsActiveActorSetPositionPacket(unsigned short id) { return id==0x88 || id==0x1ff; }
}
#include "SkillWalkStopBodies.inc"

u32 wallTick = 0;
u32 timeGetTime() { return wallTick; }
struct {
    CGameMode* mode = nullptr;
    CGameMode* GetCurrentGameMode() { return mode; }
} g_modeMgr;
struct {
    int calls = 0;
    bool FindPath(u32, int, int, int, int, int, int, int, CPathInfo*)
    {
        ++calls;
        return true;
    }
} g_pathFinder;
#include "PlayerPreMoveBodies.inc"

void CheckPreMoveAcrossRollover(CGameMode& mode, CPlayer& player)
{
    C3dAttr attr;
    world.m_attr = &attr;
    g_modeMgr.mode = &mode;
    player.m_isWaitingMoveAck = 1;
    wallTick = 0xfffffffdu;
    player.BeginPreMove(12, 21);
    for (u32 tick : {0xfffffffeu, 0u, 2u}) {
        wallTick = tick;
        player.ProcessPreMove();
        assert(player.m_preMoveOn && player.m_isWaitingMoveAck && g_pathFinder.calls == 0);
    }
    wallTick = 3;
    player.ProcessPreMove();
    assert(!player.m_preMoveOn && !player.m_isWaitingMoveAck && g_pathFinder.calls == 1);
    assert(player.m_moveDestX == 12 && player.m_moveDestY == 21 && player.state == 1);
    player.ProcessPreMove();
    assert(g_pathFinder.calls == 1);
}

int main() {
    CGameMode mode; CGameActor player; world.m_player=&player;
    // The stop is at a cell on/behind the currently displayed segment, while
    // the acknowledged walk destination is still much farther away.
    player.m_pos={57,-7,100}; player.m_isMoving=1;
    player.m_moveDestX=90; player.m_moveDestY=80;
    player.m_moveEndPos={450,-7,400};
    player.m_path.m_cells={{10,20},{11,20},{12,20},{90,80}};
    unsigned char bytes[]={0x88,0,42,0,0,0,11,0,20,0};
    HandleActorSetPosition(mode,{bytes,10,0x88});
    assert(!player.m_isMoving && player.m_path.m_cells.empty() && player.m_pathStartCell==-1);
    assert(player.m_pos.x==55 && player.m_pos.z==100 && player.m_pos.y==-7);
    assert(player.m_moveDestX==11 && player.m_moveDestY==20);
    assert(player.m_moveEndPos.x==55 && player.m_moveStartPos.x==55);
    assert(player.m_moveEndTime==1200 && player.m_moveStartTime==1200);
    assert(g_session.m_playerPosX==11 && g_session.m_playerPosY==20);
    assert(mode.m_actorPosList[42].x==11 && mode.m_attackChaseSourceCellX==11);
    assert(!player.m_isWaitingMoveAck && player.state==0);
    // Following cast and idle frames retain the confirmed stop cell.
    player.SetState(8);
    assert(player.m_pos.x==55 && player.m_pos.z==100);
    player.SetState(0);
    assert(player.m_pos.x==55 && player.m_pos.z==100);
    // Invalid/truncated packets cannot disturb an existing pose.
    bytes[6]=77;
    HandleActorSetPosition(mode,{bytes,9,0x88});
    HandleActorSetPosition(mode,{bytes,10,0x99});
    assert(player.m_pos.x==55);
    CheckPreMoveAcrossRollover(mode, player);
    std::cout << "Production stop packet resets the walk to the server cell, including a cell behind the visible segment\n";
}
