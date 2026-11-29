#include "core/Globals.h"
#include "gamemode/GameMode.h"
#include "gamemode/View.h"
#include "main/WinMain.h"
#include "qtui/QtPlatformWindow.h"
#include "render/Renderer.h"
#include "res/Texture.h"
#include "session/Session.h"
#include "world/GameActor.h"
#include "world/World.h"

#include <QFocusEvent>
#include <QGuiApplication>
#include <QKeyEvent>
#include <QMouseEvent>
#include <QWindow>

#include <iostream>
#include <stdexcept>

struct SkillPacketReplayAccess {
    static void SetCurrent(CGameMode* mode) {
        g_modeMgr.m_curMode = mode;
        g_modeMgr.m_curModeType = mode ? 1 : 0;
    }
};

namespace {

void Require(bool success, const char* message)
{
    if (!success) throw std::runtime_error(message);
}

void QtCompanionModifierReplay()
{
    constexpr int width = 640, height = 480;
    RoNativeWindowHandle host{};
    Require(RoQtCreateMainWindow("Companion modifier replay", width, height, false, WindowProc, &host),
        "Linux Qt host creation failed");
    struct DestroyHost {
        RoNativeWindowHandle host;
        ~DestroyHost() { RoQtDestroyMainWindow(host); g_hMainWnd = nullptr; }
    } cleanup{host};
    g_hMainWnd = host;
    auto* window = RoQtGetQWindow(host);

    C3dAttr terrain;
    terrain.m_width = terrain.m_height = 64;
    terrain.m_zoom = 10;
    terrain.m_cells.resize(64 * 64);
    CWorld world;
    CPlayer player;
    CGameActor homunculus;
    CGameActor mercenary;
    CTexture billboard;
    CPc monster;
    CView view;
    CGameMode mode;
    struct DetachWorld {
        CGameMode& mode;
        CWorld& world;
        CGameActor& homunculus;
        CGameActor& mercenary;
        CPc& monster;
        ~DetachWorld() {
            SkillPacketReplayAccess::SetCurrent(nullptr);
            mode.m_view = nullptr;
            mode.m_world = nullptr;
            world.UnregisterActor(&homunculus);
            world.UnregisterActor(&mercenary);
            world.UnregisterActor(&monster);
            world.m_player = nullptr;
            world.m_attr = nullptr;
        }
    } detach{mode, world, homunculus, mercenary, monster};
    player.m_gid = g_session.m_aid = 0x330001;
    homunculus.m_gid = g_session.m_homunGID = 0x330002;
    mercenary.m_gid = g_session.m_merGID = 0x330003;
    g_session.m_homunStatus.alive = g_session.m_merStatus.alive = true;
    world.m_player = &player;
    world.m_attr = &terrain;
    world.RegisterActor(&homunculus);
    world.RegisterActor(&mercenary);
    g_renderer.SetSize(width, height);
    view.SetWorld(&world);
    view.SetInitialCamera(0, -45, 500);
    view.OnCalcViewInfo();
    mode.m_world = &world;
    mode.m_view = &view;
    SkillPacketReplayAccess::SetCurrent(&mode);

    int cellX = 0, cellY = 0;
    const QPointF point(width / 2, height / 2);
    Require(view.ScreenToHoveredAttrCell(static_cast<int>(point.x()), static_cast<int>(point.y()), &cellX, &cellY),
        "replay cursor does not reach the terrain");
    const auto clickAt = [&](QPointF position, Qt::MouseButton button, Qt::KeyboardModifiers modifiers) {
        QMouseEvent down(QEvent::MouseButtonPress, position, position, button, button, modifiers);
        QCoreApplication::sendEvent(window, &down);
        QMouseEvent up(QEvent::MouseButtonRelease, position, position, button, Qt::NoButton, modifiers);
        QCoreApplication::sendEvent(window, &up);
    };
    const auto click = [&](Qt::MouseButton button, Qt::KeyboardModifiers modifiers) {
        clickAt(point, button, modifiers);
    };
    const auto matchesCell = [&](const companion_ai::Msg2Ai& message) {
        return message.command == companion_ai::MOVE_CMD && message.x == cellX && message.y == cellY;
    };

    click(Qt::LeftButton, Qt::AltModifier | Qt::ShiftModifier);
    Require(matchesCell(mercenary.m_merResMsg) && mercenary.m_merMsg.command == companion_ai::NONE_CMD,
        "Linux Qt Alt+Shift-left did not reserve the mercenary move");
    click(Qt::RightButton, Qt::AltModifier | Qt::ShiftModifier);
    Require(matchesCell(homunculus.m_homunResMsg) && homunculus.m_homunMsg.command == companion_ai::NONE_CMD,
        "Linux Qt Alt+Shift-right did not reserve the homunculus move");
    mercenary.m_merResMsg.Clear();
    click(Qt::LeftButton, Qt::AltModifier);
    Require(matchesCell(mercenary.m_merMsg) && mercenary.m_merResMsg.command == companion_ai::NONE_CMD,
        "Linux Qt Alt-left reused Shift from the preceding click");
    homunculus.m_homunResMsg.Clear();
    click(Qt::RightButton, Qt::AltModifier);
    Require(matchesCell(homunculus.m_homunMsg) && homunculus.m_homunResMsg.command == companion_ai::NONE_CMD,
        "Linux Qt Alt-right did not send the immediate homunculus move");

    mercenary.m_merMsg.Clear();
    mode.m_skillUseInfo = {8208, 2, 4, 1};
    click(Qt::LeftButton, Qt::ShiftModifier);
    const auto& reserved = mercenary.m_merResMsg;
    Require(reserved.command == companion_ai::SKILL_AREA_CMD && reserved.skillId == 8208
        && reserved.skillLevel == 2 && reserved.x == cellX && reserved.y == cellY
        && mercenary.m_merMsg.command == companion_ai::NONE_CMD,
        "Linux Qt Shift did not reserve the armed mercenary ground skill");

    // A cached billboard gives the production actor picker a target without
    // loading a sprite archive or initializing a rendering device.
    monster.m_gid = 0x330004;
    monster.m_job = 1002;
    monster.m_isVisible = monster.m_isVisibleBody = 1;
    monster.m_roty = -view.GetCameraLongitude();
    monster.m_billboardTexture = &billboard;
    monster.m_billboardTextureWidth = monster.m_billboardTextureHeight = 32;
    monster.m_billboardAnchorX = 16;
    monster.m_billboardAnchorY = 32;
    monster.m_cachedBillboardBodyAction = monster.m_cachedBillboardHeadMotion = 0;
    monster.m_cachedBillboardJob = monster.m_job;
    monster.m_cachedBillboardHead = monster.m_cachedBillboardSex = 0;
    monster.m_cachedBillboardBodyPalette = monster.m_cachedBillboardHeadPalette = 0;
    monster.m_cachedBillboardWeapon = monster.m_cachedBillboardShield = 0;
    world.RegisterActor(&monster);
    world.EnsureBillboardFrameCache(view.GetViewMatrix(), view.GetCameraLongitude());
    const auto* target = world.FindBillboardFrameEntryByGid(monster.m_gid);
    Require(target, "Linux Qt actor-target replay could not position its billboard");
    const QPointF actorPoint((target->left + target->right) / 2, (target->top + target->bottom) / 2);
    mercenary.m_merResMsg.Clear();
    mode.m_skillUseInfo = {8207, 2, 4, 2};
    clickAt(actorPoint, Qt::LeftButton, Qt::ShiftModifier);
    Require(mercenary.m_merResMsg.command == companion_ai::NONE_CMD,
        "Linux Qt Shift bypassed the offensive monster target gate");
    g_session.m_isNoShift = 1;
    mode.m_skillUseInfo = {8207, 2, 4, 2};
    clickAt(actorPoint, Qt::LeftButton, Qt::ShiftModifier);
    Require(reserved.command == companion_ai::SKILL_OBJECT_CMD && reserved.skillId == 8207
        && reserved.targetId == monster.m_gid && mercenary.m_merMsg.command == companion_ai::NONE_CMD,
        "Linux Qt Shift with NoShift enabled did not reserve the armed actor skill");

    QKeyEvent shiftDown(QEvent::KeyPress, Qt::Key_Shift, Qt::AltModifier);
    QCoreApplication::sendEvent(window, &shiftDown);
    Require(RoQtIsModifierDown(host, VK_SHIFT), "Linux Qt hover did not observe Shift press");
    QKeyEvent shiftUp(QEvent::KeyRelease, Qt::Key_Shift, Qt::AltModifier | Qt::ShiftModifier);
    QCoreApplication::sendEvent(window, &shiftUp);
    Require(!RoQtIsModifierDown(host, VK_SHIFT) && RoQtIsModifierDown(host, VK_MENU),
        "Linux Qt hover retained Shift after release");
    QFocusEvent focusOut(QEvent::FocusOut);
    QCoreApplication::sendEvent(window, &focusOut);
    Require(!RoQtIsModifierDown(host, VK_SHIFT) && !RoQtIsModifierDown(host, VK_MENU),
        "Linux Qt host retained modifiers after focus loss");
    std::cout << "Linux Qt companion ground modifiers passed\n";
}

} // namespace

int main(int argc, char** argv)
{
    QGuiApplication app(argc, argv);
    try {
        QtCompanionModifierReplay();
    } catch (const std::exception& error) {
        std::cerr << error.what() << '\n';
        return 1;
    }
    return 0;
}
