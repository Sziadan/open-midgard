#pragma once

#include "Types.h"
#include <vector>
#include <string>
#include <functional>

// Forward declarations for UI/World classes
class UITransBalloonText;
class UINameBalloonText;
class UIWaitWnd;
class UIPlayerGage;
class CWorld;
class CView;
class CMousePointer;
class CGameMode;
class CLoginMode;

enum class ModeOperationKind { None, Switch, Quit };

enum class CursorAction : int {
    Arrow = 0,
    Talk = 1,
    UiHand = 2,
    Warp = 3,
    CameraPan = 4,
    Attack = 5,
    AttackAlt = 6,
    Portal = 7,
    Forbidden = 8,
    Item = 9,
    SkillTarget = 10,
    SkillTargetAlt = 11,
    PortalAlt = 12,
};

//===========================================================================
// CMode  –  Abstract base for all major game states
//===========================================================================
class CMode
{
public:
    CMode();
    virtual ~CMode();

    virtual void OnInit(const char* worldName) {}
    virtual void OnExit() {}
    virtual int  OnRun() { return 0; }
    virtual msgresult_t SendMsg(int msg, msgparam_t wparam, msgparam_t lparam, msgparam_t extra) { return 0; }
    virtual void OnUpdate() {}
    void SetCursorAction(CursorAction cursorActNum);
    void SetCursorAction(int cursorActNum);
    u32 GetCursorAnimStartTick() const { return m_mouseAnimStartTick; }
    int GetCursorAction() const { return m_cursorActNum; }
    void MakeHelpBalloon(const char* text,int x,int y,u32 color);
    void ProcessHelpBalloon(u32 now);
    UITransBalloonText* GetHelpBalloon() const {return m_helpBalloon;}
    u32 GetHelpBalloonTick() const {return m_helpBalloonTick;}
    virtual void HelpBalloonDeleted(UITransBalloonText* window);

protected:
    virtual void OnChangeState(int newState) {}

    // Memory layout from HighPriest.exe.h:30948
    int m_subMode;
    int m_subModeCnt;
    int m_nextSubMode;
    int m_fadeInCount;
    int m_loopCond;
    int m_isConnected;
    UITransBalloonText* m_helpBalloon;
    u32 m_helpBalloonTick;
    u32 m_mouseAnimStartTick;
    int m_isMouseLockOn;
    int m_screenShotNow;
    vector2d m_mouseSnapDiff;
    int m_cursorActNum;
    int m_cursorMotNum;
};

//===========================================================================
// CModeMgr  –  Owns the Login and Game mode instances
//===========================================================================
// Default services own the real modes/loading UI. Overrides retain the same
// lifecycle loop, allowing bounded integration checks without map assets.
struct ModeRunServices {
    std::function<CMode*(int)> createMode;
    std::function<void(const char*,float)> presentLoading;
};

class CModeMgr
{
public:
    CModeMgr();
    ~CModeMgr();

    void Run(int startMode, const char* worldName,const ModeRunServices* services=nullptr);
    void Switch(int newMode, const char* worldName);
    void PresentLoadingScreen(const char* message, float progress);
    msgresult_t SendMsg(int msg, msgparam_t wparam, msgparam_t lparam, msgparam_t extra = 0);
    CGameMode* GetCurrentGameMode() const;
    CLoginMode* GetCurrentLoginMode() const;
    CMode* GetCurrentMode() const {return m_curMode;}
    void Quit();
    u64 GetOperationGeneration() const { return m_operationGeneration; }
    ModeOperationKind GetLastOperation() const { return m_lastOperation; }
    int GetRequestedModeType() const { return m_nextModeType; }
    bool IsModeSwitchPending() const { return m_switchPending; }

private:
    u64 m_operationGeneration = 0;
    ModeOperationKind m_lastOperation = ModeOperationKind::None;
    bool m_switchPending=false;
    friend struct SkillPacketReplayAccess;
    // Memory layout from HighPriest.exe.h:30965
    int m_loopCond;
    CMode* m_curMode;
    char m_curModeName[40];
    char m_nextModeName[40];
    int m_curModeType;
    int m_nextModeType;
};

extern CModeMgr g_modeMgr;
