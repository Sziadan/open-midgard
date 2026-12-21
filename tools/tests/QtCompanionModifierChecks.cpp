#include "core/Globals.h"
#include "core/ClientInfoLocale.h"
#include "core/File.h"
#include "core/AnimationTiming.h"
#include "world/RagEffect.h"
#include "gamemode/GameMode.h"
#include "gamemode/View.h"
#include "main/WinMain.h"
#include "qtui/QtPlatformWindow.h"
#include "render/Renderer.h"
#include "render3d/RenderDevice.h"
#include "res/Texture.h"
#include "session/Session.h"
#include "ui/UIWindowMgr.h"
#include "ui/UIChatRoomWnd.h"
#include "ui/UIShopCommon.h"
#include "ui/UIAuctionWnd.h"
#include "ui/UIFrontEdit.h"
#include "ui/UILoginWnd.h"
#include "ui/UILoadingWnd.h"
#include "ui/UIGroundSkillTextWnd.h"
#include "ui/UIPetTamingDeceiveWnd.h"
#include "qtui/QtUiRuntime.h"
#include "res/Res.h"
#include "res/ActRes.h"
#include "res/Sprite.h"
#include <QQuickImageProvider>
#include <QQmlEngine>
#include <QTemporaryDir>
#include <filesystem>
#include <fstream>
#include <memory>
#include <QQuickView>
#include <QPointer>
#include <QQuickItem>
#include <QQmlContext>
#include <QImage>
#include "ui/UIWhisperWnd.h"
#include "ui/UIPetInfoWnd.h"
#include "world/GameActor.h"
#include "world/World.h"

#include <QFocusEvent>
#include <QGuiApplication>
#include <QKeyEvent>
#include <QInputMethodEvent>
#include "core/TextBoundaries.h"
#include <QMouseEvent>
#include <QWindow>
#include <QWheelEvent>

#include <iostream>
#include <stdexcept>
#include <string>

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

void QtInputMessageReplay()
{
    static unsigned keyDown, mouseMessage, mouseState;
    static std::string typed;
    const auto record = [](RoNativeWindowHandle, unsigned msg, std::uintptr_t value, std::intptr_t) -> std::intptr_t {
        if (msg == 0x100 || msg == 0x104) keyDown = value;
        if (msg == 0x102) typed += static_cast<char>(value);
        if (msg >= 0x200 && msg <= 0x20a) {
            mouseMessage = msg;
            mouseState = value;
        }
        return 0;
    };
    RoNativeWindowHandle host{};
    Require(RoQtCreateMainWindow("Input message replay", 640, 480, false, record, &host),
        "Qt input host creation failed");
    auto* window = RoQtGetQWindow(host);
    const auto press = [&](int key, Qt::KeyboardModifiers modifiers, QString text = {}) {
        keyDown = 0;
        typed.clear();
        QKeyEvent event(QEvent::KeyPress, key, modifiers, text);
        QCoreApplication::sendEvent(window, &event);
        return keyDown;
    };
    Require(press(Qt::Key_Backtab, Qt::ShiftModifier) == VK_TAB, "Shift+Tab mapping");
    Require(press(Qt::Key_F24, Qt::NoModifier) == 0x87, "F24 mapping");
    Require(press(Qt::Key_5, Qt::KeypadModifier) == VK_NUMPAD0 + 5, "keypad digit mapping");
    Require(press(Qt::Key_Plus, Qt::KeypadModifier) == VK_ADD, "keypad plus mapping");
    Require(press(Qt::Key_ParenRight, Qt::ShiftModifier, ")") == '0' && typed == ")", "shifted digit");
#if defined(Q_OS_MACOS) || defined(Q_OS_LINUX)
    typed.clear();
    keyDown = 0;
    {
        // With the login menu up, Shift+7 is text input instead of a gameplay shortcut.
        UILoginWnd login;
        login.m_show = 1;
        auto* prior = g_windowMgr.m_loginWnd;
        g_windowMgr.m_loginWnd = &login;
        QKeyEvent shifted(QEvent::KeyPress, Qt::Key_Slash, Qt::ShiftModifier,
                          16, 26, 0, QStringLiteral("/"));
        QCoreApplication::sendEvent(window, &shifted);
        g_windowMgr.m_loginWnd = prior;
        Require(keyDown == '7' && typed == "/", "physical number key changed typed symbol");
    }
#endif
#if defined(Q_OS_MACOS)
    press(Qt::Key_A, Qt::MetaModifier, "a");
    Require(typed.empty() && RoQtIsModifierDown(host, VK_CONTROL), "physical Control lost on macOS");
    press(Qt::Key_A, Qt::ControlModifier, "a");
    Require(typed.empty() && RoQtIsModifierDown(host, VK_CONTROL), "Command lost on macOS");
#endif
    Require(press(Qt::Key_Period, Qt::NoModifier, ".") == 0xBE && typed == ".", "period became Delete");
    Require(press(Qt::Key_F24, Qt::AltModifier, "z") == 0x87, "Alt key lost");
    Require(typed.empty(), "Alt shortcut inserted text");
    press(Qt::Key_unknown, Qt::GroupSwitchModifier, QStringLiteral("å中"));
    Require(keyDown == 0 && typed == "å中", "multi-character UTF-8 input");

    const QPointF point(100, 100);
    const auto sendMouse = [&](QEvent::Type type, Qt::MouseButton button) {
        mouseMessage = 0;
        QMouseEvent event(type, point, point, button, button, Qt::ShiftModifier | Qt::ControlModifier);
        QCoreApplication::sendEvent(window, &event);
    };
    sendMouse(QEvent::MouseButtonPress, Qt::LeftButton);
    Require(mouseMessage == 0x201 && mouseState == 0xD, "mouse modifier flags missing");
    sendMouse(QEvent::MouseButtonPress, Qt::MiddleButton);
    Require(!mouseMessage, "middle press became left press");
    sendMouse(QEvent::MouseButtonDblClick, Qt::RightButton);
    Require(!mouseMessage, "right double-click became left double-click");
    const auto wheel = [&](QPoint delta) {
        mouseMessage = 0;
        QWheelEvent event(point, point, {}, delta, Qt::NoButton, Qt::NoModifier, Qt::NoScrollPhase, false);
        QCoreApplication::sendEvent(window, &event);
        return mouseMessage;
    };
    Require(!wheel({120, 0}) && !wheel({}), "non-vertical input became a vertical scroll");
    Require(wheel({0, -120}) == 0x20a && static_cast<short>(mouseState >> 16) == -120,
        "vertical wheel delta lost");
    RoQtDestroyMainWindow(host);
}

void QtCompanionModifierReplay()
{
    constexpr int width = 640, height = 480;
    RoNativeWindowHandle host{};
    Require(RoQtCreateMainWindow("Companion modifier replay", width, height, false, WindowProc, &host),
        "Qt host creation failed");
    struct DestroyHost {
        RoNativeWindowHandle host;
        ~DestroyHost() { RoQtDestroyMainWindow(host); g_hMainWnd = nullptr; }
    } cleanup{host};
    g_hMainWnd = host;
    auto* window = RoQtGetQWindow(host);

    {
        UIWhisperWnd whisper("tester", "tester");
        whisper.m_show = 1;
        g_windowMgr.m_editWindow = &whisper;
        QKeyEvent type(QEvent::KeyPress, Qt::Key_A, Qt::NoModifier, QStringLiteral("aå"));
        QCoreApplication::sendEvent(window, &type);
        const auto text = whisper.GetInputText();
        QKeyEvent erase(QEvent::KeyPress, Qt::Key_Backspace, Qt::NoModifier);
        QCoreApplication::sendEvent(window, &erase);
        g_windowMgr.m_editWindow = nullptr;
        Require(text == "aå" && whisper.GetInputText() == "a", "whisper text or Backspace lost");
        g_windowMgr.m_editWindow = &whisper;
        QInputMethodEvent commit;
        commit.setCommitString(QStringLiteral("日本"));
        QCoreApplication::sendEvent(window, &commit);
        g_windowMgr.m_editWindow = nullptr;
        Require(whisper.GetInputText() == u8"a日本", "whisper IME commit lost");
    }

    {
        const int savedPage = g_codePage;
        const auto savedService = g_serviceType;
        g_codePage = 65001;
        UIPetInfoWnd pet;
        pet.m_show = 1;
        auto* edit = pet.GetNameEdit();
        edit->SetText(u8"Åbo猫");
        g_windowMgr.m_petInfoWnd = &pet;
        g_windowMgr.m_editWindow = edit;
        QKeyEvent erase(QEvent::KeyPress, Qt::Key_Backspace, Qt::NoModifier);
        QCoreApplication::sendEvent(window, &erase);
        const std::string text = edit->GetText();
        g_serviceType = ServiceJapan;
        g_codePage = 0;
        edit->SetText("A\x83\x5c");
        QCoreApplication::sendEvent(window, &erase);
        Require(std::string(edit->GetText()) == "A", "service page Backspace split Japanese text");
        for (int page : {932, 936, 949, 950})
            Require(ro::NextSourceCharacter("\x83\x5e", 0, page) == 2 &&
                    ro::NextSourceCharacter("\x83", 0, page) == 1, "source boundary mismatch");
        QKeyEvent cancel(QEvent::KeyPress, Qt::Key_Escape, Qt::NoModifier);
        QCoreApplication::sendEvent(window, &cancel);
        Require(!g_windowMgr.m_editWindow && std::string(edit->GetText()) == g_session.m_petStatus.name,
                "cancel failed to restore pet name");
        g_codePage = savedPage;
        g_serviceType = savedService;
        g_windowMgr.m_editWindow = edit;
        g_windowMgr.m_captureWindow = edit;
        QFocusEvent lost(QEvent::FocusOut);
        QCoreApplication::sendEvent(window, &lost);
        const bool released = !g_windowMgr.m_captureWindow;
        g_windowMgr.m_captureWindow = nullptr;
        g_windowMgr.m_editWindow = nullptr;
        g_windowMgr.m_petInfoWnd = nullptr;
        Require(text == u8"Åbo", "pet Backspace did not remove one complete character");
        Require(released, "pet window retained capture after focus loss");
    }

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

    const auto type = [window](int key, const QString& text) {
        QKeyEvent event(QEvent::KeyPress, key, Qt::NoModifier, text);
        QCoreApplication::sendEvent(window, &event);
    };
    // Watch the visual children across a live model update. A new window for
    // each screenshot would miss the blank frame while a Canvas repaints.
    const auto checkRetained = [](const char* component, const QVariantMap& initial,
                                  const char* property, const QVariant& changed) {
        QQuickView view;
        view.rootContext()->setContextProperty("uiState", QVariantMap{{"smoothSprites",true}});
        view.setInitialProperties(initial);
        view.setSource(QUrl(QStringLiteral("qrc:/qtui/qml/") + component + ".qml"));
        Require(view.status() == QQuickView::Ready, "retention fixture did not load");
        view.show();
        QCoreApplication::processEvents();
        auto* panel = view.rootObject();
        QList<QPointer<QQuickItem>> before;
        for (auto* item : panel->childItems()) before.push_back(item);
        Require(!before.empty() && panel->setProperty(property, changed), "model update failed");
        QCoreApplication::processEvents();
        for (const auto& item : before) {
            if (!item || item->parentItem() != panel)
                throw std::runtime_error(std::string(component) + " replaced controls during update");
        }
    };
    checkRetained("RoLogin", {{"width",320},{"height",360}}, "accountId", "a");
    checkRetained("RoLogin", {{"width",320},{"height",360},{"passwordFocused",true}}, "passwordMask", "*");
    checkRetained("RoSourceScrollBar", {{"shown",true},{"upBounds",QVariantMap{{"y",1}}}},
                  "upBounds", QVariantMap{{"y",2}});
    {
        const QVariantMap egg{{"index",0},{"text","Poring"},{"y",24},{"selected",false}};
        const QVariantMap initial{{"visible",true},{"width",240},{"height",180},{"rows",QVariantList{egg}}};
        auto selected = egg;
        selected.insert("selected",true);
        auto updated = initial;
        updated.insert("rows", QVariantList{selected});
        checkRetained("RoPetEggList", {{"eggData",initial}}, "eggData", updated);
    }
    {
        QQuickView view;
        const auto line = [](const char* text) { return QVariantMap{{"text",QString::fromLatin1(text)}}; };
        view.setInitialProperties({{"entries",QVariantList{line("one"),line("two")}},
                                   {"rowPrefix","testLine"},{"fontPixelSize",12},{"width",300},{"height",100}});
        view.setSource(QUrl("qrc:/qtui/qml/RoChatTranscript.qml"));
        Require(view.status() == QQuickView::Ready, "chat transcript failed to load");
        auto* panel = view.rootObject();
        QPointer<QQuickItem> first;
        for (auto* item : panel->childItems())
            if (item->objectName() == "testLine0") first = item;
        Require(first && first->property("text") == "one", "initial chat row missing");
        const auto update = [&](const QVariantList& lines, const char* expected) {
            panel->setProperty("entries", lines);
            QCoreApplication::processEvents();
            Require(first && first->parentItem() == panel && first->property("text") == expected,
                "chat update recreated the first row or retained stale text");
        };
        update({line("one"), line("two"), line("three")}, "one");
        update({line("two"), line("three"), line("four")}, "two");
        update({line("four")}, "four");
        panel->setProperty("entries", QVariantList{});
        QCoreApplication::processEvents();
        Require(!first || !first->parentItem(), "clearing chat retained a stale line");
    }
    const auto checkPress = [&](const char* component, const char* property, const char* key,
                                const QVariantMap& initial) {
        auto updated = initial;
        auto controls = initial.value(key).toList();
        Require(!controls.isEmpty(), "missing button for press test");
        auto button = controls.front().toMap();
        button.insert("pressed", true);
        controls[0] = button;
        updated.insert(key, controls);
        checkRetained(component, {{QString::fromLatin1(property), initial}}, property, updated);
    };
    const auto draw = [](const char* component, const char* property, QVariantMap data) {
        QQuickView view;
        data.insert("layer", 1);
        view.rootContext()->setContextProperty("uiState", QVariantMap{{"smoothSprites",true}});
        view.setInitialProperties({{QString::fromLatin1(property), data}});
        view.setSource(QUrl(QStringLiteral("qrc:/qtui/qml/") + component + ".qml"));
        Require(view.status() == QQuickView::Ready, "Qt window component failed to load");
        view.rootObject()->setPosition({});
        view.show();
        QCoreApplication::processEvents();
        const auto image = view.grabWindow();
        Require(!image.isNull(), "Qt window did not render");
        return image;
    };
    {
        QVariantMap data{{"w",500},{"h",400},{"buttons",QVariantList{
            QVariantMap{{"x",10},{"y",370},{"w",150},{"h",21},{"pressed",false},{"close",false},{"label","Append"}}}}};
        checkPress("RoProhibitionHistory", "history", "buttons", data);
        const auto empty = draw("RoProhibitionHistory", "history", data);
        data.insert("lines", QVariantList{QVariantMap{{"y",65},{"text","ProhibitTime 60"}}});
        Require(draw("RoProhibitionHistory", "history", data) != empty, "history rows did not render");
    }
    {
        UIAuctionWnd auction(UIWindowMgr::WID_AUCTIONWND);
        auto* query = dynamic_cast<UIEditCtrl*>(auction.m_children.front());
        Require(query != nullptr, "auction query is missing");
        g_windowMgr.m_auctionWnd = &auction;
        g_windowMgr.m_editWindow = query;
        const auto initial = auction.QtDisplayData();
        checkPress("RoAuction", "auction", "controls", initial);
        const auto blank = draw("RoAuction", "auction", initial);
        type(Qt::Key_P, "p");
        type(Qt::Key_X, "x");
        type(Qt::Key_Backspace, {});
        checkRetained("RoAuction", {{"auction",initial}}, "auction", auction.QtDisplayData());
        const auto typed = draw("RoAuction", "auction", auction.QtDisplayData());
        g_windowMgr.m_editWindow = nullptr;
        g_windowMgr.m_auctionWnd = nullptr;
        Require(std::string(query->GetText()) == "p" && typed != blank, "auction query did not update");
    }
    for (const int id : {UIWindowMgr::WID_TALKBOXTRAPINPUTWND, UIWindowMgr::WID_GRAFFISTRBOXWND}) {
        UIGroundSkillTextWnd prompt(id);
        const auto blank = draw("RoGroundPrompt", "prompt", prompt.QtDisplayData());
        type(Qt::Key_A, "a");
        type(Qt::Key_B, "b");
        type(Qt::Key_Backspace, {});
        const auto typed = draw("RoGroundPrompt", "prompt", prompt.QtDisplayData());
        auto draft = prompt.QtDisplayData();
        Require(draft.value("caret").toBool(), "ground prompt did not show a caret");
        draft.insert("caret", false);
        const auto hiddenCaret = draw("RoGroundPrompt", "prompt", draft);
        g_windowMgr.m_editWindow = nullptr;
        Require(std::string(prompt.GetEditCtrl()->GetText()) == "a", "ground prompt input mismatch");
        Require(typed != blank && typed != hiddenCaret, "ground prompt text or caret missing");
    }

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

    QMouseEvent shifted(QEvent::MouseButtonPress, point, point, Qt::LeftButton, Qt::LeftButton, Qt::ShiftModifier);
    QCoreApplication::sendEvent(window, &shifted);
    Require(!mode.m_isLeftButtonHeld && !mode.m_hasHeldMoveTarget,
        "Shift-click started walking instead of turning in place");
    Require((GetKeyState(VK_SHIFT) & 0x8000) != 0, "Shift missing from the game key state");
    QMouseEvent released(QEvent::MouseButtonRelease, point, point, Qt::LeftButton, Qt::NoButton, Qt::NoModifier);
    QCoreApplication::sendEvent(window, &released);
    Require(GetKeyState(VK_SHIFT) == 0, "Shift stuck on release");

    click(Qt::LeftButton, Qt::AltModifier | Qt::ShiftModifier);
    Require(matchesCell(mercenary.m_merResMsg) && mercenary.m_merMsg.command == companion_ai::NONE_CMD,
        "Qt Alt+Shift-left did not reserve the mercenary move");
    click(Qt::RightButton, Qt::AltModifier | Qt::ShiftModifier);
    Require(matchesCell(homunculus.m_homunResMsg) && homunculus.m_homunMsg.command == companion_ai::NONE_CMD,
        "Qt Alt+Shift-right did not reserve the homunculus move");
    mercenary.m_merResMsg.Clear();
    click(Qt::LeftButton, Qt::AltModifier);
    Require(matchesCell(mercenary.m_merMsg) && mercenary.m_merResMsg.command == companion_ai::NONE_CMD,
        "Qt Alt-left reused Shift from the preceding click");
    homunculus.m_homunResMsg.Clear();
    click(Qt::RightButton, Qt::AltModifier);
    Require(matchesCell(homunculus.m_homunMsg) && homunculus.m_homunResMsg.command == companion_ai::NONE_CMD,
        "Qt Alt-right did not send the immediate homunculus move");

    mercenary.m_merMsg.Clear();
    mode.m_skillUseInfo = {8208, 2, 4, 1};
    click(Qt::LeftButton, Qt::ShiftModifier);
    const auto& reserved = mercenary.m_merResMsg;
    Require(reserved.command == companion_ai::SKILL_AREA_CMD && reserved.skillId == 8208
        && reserved.skillLevel == 2 && reserved.x == cellX && reserved.y == cellY
        && mercenary.m_merMsg.command == companion_ai::NONE_CMD,
        "Qt Shift did not reserve the armed mercenary ground skill");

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
    Require(target, "Qt actor-target replay could not position its billboard");
    const QPointF actorPoint((target->left + target->right) / 2, (target->top + target->bottom) / 2);
    mercenary.m_merResMsg.Clear();
    mode.m_skillUseInfo = {8207, 2, 4, 2};
    clickAt(actorPoint, Qt::LeftButton, Qt::ShiftModifier);
    Require(mercenary.m_merResMsg.command == companion_ai::NONE_CMD,
        "Qt Shift bypassed the offensive monster target gate");
    g_session.m_isNoShift = 1;
    mode.m_skillUseInfo = {8207, 2, 4, 2};
    clickAt(actorPoint, Qt::LeftButton, Qt::ShiftModifier);
    Require(reserved.command == companion_ai::SKILL_OBJECT_CMD && reserved.skillId == 8207
        && reserved.targetId == monster.m_gid && mercenary.m_merMsg.command == companion_ai::NONE_CMD,
        "Qt Shift with NoShift enabled did not reserve the armed actor skill");

    // The same Poring billboard can be wild, someone else's pet, or our pet.
    mode.m_skillUseInfo = {};
    const auto savedPet = g_session.m_petStatus;
    g_session.m_petStatus.actorId = monster.m_gid;
    const auto rightClickActor = [&] {
        mode.m_lastRButtonClickTick = 0;
        clickAt(actorPoint, Qt::RightButton, Qt::NoModifier);
    };
    rightClickActor();
    Require(!g_windowMgr.m_chatRoomMenuWnd, "wild Poring opened the pet menu");
    monster.m_objectType = 7;
    g_session.m_petStatus.actorId = monster.m_gid + 1;
    rightClickActor();
    Require(!g_windowMgr.m_chatRoomMenuWnd, "another player's pet opened the owner menu");
    g_session.m_petStatus.actorId = monster.m_gid;
    rightClickActor();
    Require(g_windowMgr.m_chatRoomMenuWnd && mode.m_menuTargetAID == monster.m_gid
        && mode.m_menuIdList == std::vector<int>({33, 29, 30, 32, 31}),
        "right-clicking an owned Poring did not open the pet menu");
    g_windowMgr.DeleteWindow(g_windowMgr.m_chatRoomMenuWnd);
    g_session.m_petStatus = savedPet;
    mode.m_lastRButtonClickTick = 0;

    const float latitude = view.GetTargetCameraLatitude();
    const QPointF dragged = point + QPointF(0, 20);
    QMouseEvent start(QEvent::MouseButtonPress, point, point, Qt::RightButton, Qt::RightButton, Qt::ShiftModifier);
    QMouseEvent move(QEvent::MouseMove, dragged, dragged, Qt::NoButton, Qt::RightButton, Qt::ShiftModifier);
    QMouseEvent end(QEvent::MouseButtonRelease, dragged, dragged, Qt::RightButton, Qt::NoButton, Qt::NoModifier);
    QCoreApplication::sendEvent(window, &start);
    QCoreApplication::sendEvent(window, &move);
    QCoreApplication::sendEvent(window, &end);
    Require(view.GetTargetCameraLatitude() != latitude, "Shift+right drag failed to tilt the camera");

    QKeyEvent shiftDown(QEvent::KeyPress, Qt::Key_Shift, Qt::AltModifier);
    QCoreApplication::sendEvent(window, &shiftDown);
    Require(RoQtIsModifierDown(host, VK_SHIFT), "Qt hover did not observe Shift press");
    QKeyEvent shiftUp(QEvent::KeyRelease, Qt::Key_Shift, Qt::AltModifier | Qt::ShiftModifier);
    QCoreApplication::sendEvent(window, &shiftUp);
    Require(!RoQtIsModifierDown(host, VK_SHIFT) && RoQtIsModifierDown(host, VK_MENU),
        "Qt hover retained Shift after release");
    QKeyEvent controlDown(QEvent::KeyPress, Qt::Key_Control, Qt::AltModifier);
    QCoreApplication::sendEvent(window, &controlDown);
    Require((GetKeyState(VK_CONTROL) & GetKeyState(VK_MENU) & 0x8000) != 0, "Ctrl+Alt state missing");
    QFocusEvent focusOut(QEvent::FocusOut);
    QCoreApplication::sendEvent(window, &focusOut);
    Require(!GetKeyState(VK_CONTROL) && !GetKeyState(VK_SHIFT) && !GetKeyState(VK_MENU),
        "Qt host retained modifiers after focus loss");
    std::cout << "Qt companion ground modifiers passed\n";
}

void CheckCardIllustrationEdges()
{
    shopui::BitmapPixels card;
    card.width = 300;
    card.height = 400;
    auto& pixels = card.pixels;
    pixels.assign(card.width * card.height, 0xffffffffu);
    constexpr unsigned int border = 0xff949494u;
    for (int y = 0; y < 400; ++y)
        pixels[y * 300] = pixels[y * 300 + 299] = border;
    std::fill(pixels.end() - 300, pixels.end(), border);
    for (int y = 0; y < 4; ++y) {
        const int inset = 4 >> (std::min)(y, 2);
        auto* row = pixels.data() + (399 - y) * 300;
        std::fill_n(row, inset, 0xfffc04fcu);
        std::fill_n(row + 300 - inset, inset, 0xfff808f8u);
        row[inset] = row[299 - inset] = border;
    }
    pixels.back() = 0xffc589dfu; // Snowier's palette has a non-magenta corner.
    pixels[2 * 300 + 12] = border;
    pixels[26 * 300 + 12] = 0xfffc04fcu;
    shopui::FinishCardIllustrationEdges(card);
    Require(pixels[pixels.size() - 300] == 0 && pixels.back() == 0, "opaque card corners");
    Require(pixels[26 * 300 + 12] == 0xfffc04fcu, "interior magenta artwork erased");
    Require(pixels[4 * 300 + 12] == border, "card nameplate lost its padding");
    for (int y = 0; y < 4; ++y)
        Require(std::equal(pixels.begin() + y * 300, pixels.begin() + (y + 1) * 300,
                           pixels.begin() + (399 - y) * 300), "card edges do not match");

    std::fill(pixels.begin() + 1, pixels.begin() + 299, 0xffffffffu);
    pixels[0] = pixels[299] = border;
    pixels[150] = 0xfff8d46au;
    const auto decorated = pixels;
    shopui::FinishCardIllustrationEdges(card);
    Require(pixels == decorated, "decorated card header overwritten");
}

void CheckChatRoomDescenders()
{
    // At 248 px the history fits exactly 15 rows, with no spare bottom margin.
    QVariantList rows;
    for (int i = 0; i < 15; ++i)
        rows.append(QVariantMap{{"text", "Test g q p y j"}, {"color", "#000000"}});
    const QVariantMap history{{"x", 1}, {"y", 17}, {"width", 221}, {"height", 210}};
    const QVariantMap room{{"visible", true}, {"width", 280}, {"height", 248},
                           {"history", history}, {"rows", rows}};
    QQuickView view;
    view.setInitialProperties({{"roomData", room}});
    view.setSource(QUrl("qrc:/qtui/qml/RoChatRoom.qml"));
    Require(view.status() == QQuickView::Ready, "chat room failed to load");
    view.show();
    QCoreApplication::processEvents();
    const auto frame = view.grabWindow();
    Require(!frame.isNull(), "chat room capture failed");
    const auto scale = frame.devicePixelRatio();
    const auto row = [&](int index) {
        return frame.copy(qRound(16 * scale), qRound((17 + index * 14) * scale),
                          qRound(90 * scale), qRound(14 * scale));
    };
    const auto last = row(14);
    bool hasInk = false;
    for (int y = 0; y < last.height(); ++y)
        for (int x = 0; x < last.width(); ++x)
            hasInk |= qGray(last.pixel(x, y)) < 100;
    Require(hasInk && last == row(0), "last chat room line lost glyph pixels");
}

void CheckAnimationTiming()
{
    using namespace ro::animation;
    for (const int fps : {30, 60, 144, 240, 1000}) {
        CWorld world;
        world.SetNightMode(true);
        CView view;
        view.SetWorld(&world);
        view.SetInitialCamera(0, -45, 500);
        constexpr u32 start = 0xffffff80u;
        view.OnCalcViewInfoAt(start);
        view.AddDistance(100);
        view.AddLongitude(60);
        view.AddLatitude(20);
        DigitClock clock;
        clock.Start(3, 2, start);
        u32 previous = 0, carry = 0;
        int total = 0;
        for (int frame = 0; frame <= fps; ++frame) {
            const u32 elapsed = frame * 1000u / fps;
            const int ticks = consumeTicks(carry, elapsed - previous, 8);
            previous = elapsed;
            total += ticks;
            ActorPass pass(ticks);
            world.UpdateNightLighting();
            view.OnCalcViewInfoAt(start + elapsed);
            const float distance = view.GetCameraDistance();
            view.OnCalcViewInfoAt(start + elapsed);
            Require(distance == view.GetCameraDistance(), "repeated camera sample advanced zoom");
            const float remaining = std::pow(0.9f, elapsed / 24.0f);
            Require(std::abs(distance - (600 - 100 * remaining)) < 0.003f
                && std::abs(view.GetCameraLongitude() - 60 * (1 - remaining)) < 0.003f
                && std::abs(view.GetCameraLatitude() - (-25 - 20 * remaining)) < 0.003f,
                "camera easing changed with frame rate");
            Require(clock.AdvanceFrame(start + elapsed) == (elapsed < 720 ? "02" : "01"),
                "short countdown changed with frame rate");
        }
        Require(total == 41 && carry == 16 && std::abs(world.m_bgDiffuseCol.x - 0.795f) < 0.0001f,
            "night transition changed with frame rate");
        Require(clock.AdvanceFrame(start + 1500) == "00" && clock.AdvanceFrame(start + 1500).empty(),
            "clock skipped final zero after stall");
        world.SetNightMode(false);
        for (int i = 0; i < 6; ++i) {
            ActorPass pass(8);
            world.UpdateNightLighting();
        }
        Require(world.m_bgDiffuseCol.x == 1.0f, "daylight exceeded map limit");
    }
    Require(fadeAmount(16) == 1 && fadeAmount(32) == 3 && fadeAmount(256) >= 127,
        "drag fade lost its reference steps");
    Require(cumulativeSteps(3) == 6 && cumulativeSteps(3.5f) == 8,
        "message effect zoom curve changed");
    CRagEffect effect;
    effect.InitAtWorldPosition(53, {});
    {
        ActorPass pass(0);
        Require(effect.OnProcess() && effect.GetStateCount() == 0,
            "render-only actor pass advanced PoisonHit");
    }
    {
        ActorPass pass(1);
        Require(effect.OnProcess() && effect.GetStateCount() == 1,
            "simulation tick did not advance PoisonHit");
    }
    Require(actorTicks == -1, "animation pass leaked outside world update");
    std::cout << "Animation timing passed at 30, 60, 144, 240 and 1000 FPS\n";
}

void CheckTamingSpin()
{
    QTemporaryDir directory;
    Require(directory.isValid(), "taming fixture directory unavailable");
    const auto assets = std::filesystem::path(directory.path().toStdString());
    std::filesystem::create_directories(assets / "data" / "sprite");
    UIPetTamingDeceiveWnd wheel;
    struct Restore {
        std::filesystem::path cwd = std::filesystem::current_path();
        int loose = g_readFolderFirst;
        ~Restore() {
            g_windowMgr.m_petTamingDeceiveWnd = nullptr;
            g_readFolderFirst = loose;
            std::filesystem::current_path(cwd);
        }
    } restore;
    std::filesystem::current_path(assets);
    g_readFolderFirst = 1;
#include "replay/PetTamingAssets.inc"

    for (const int fps : {15, 30, 60, 90, 144, 1000}) {
        UIPetTamingDeceiveWnd timed;
        timed.SetShow(1);
        // Cross the unsigned timer rollover during the first spin.
        constexpr u32 start = 0xffffffc0u;
        for (int draw = 0; draw <= fps * 2; ++draw) {
            const u32 elapsed = draw * 1000 / fps;
            timed.PrepareDrawFrameAt(start + elapsed);
            Require(timed.GetMotionTick() == (elapsed / 24) % 9, "wheel speed depended on FPS");
        }
    }
    for (const int destination : {3, 7}) {
        UIPetTamingDeceiveWnd result;
        result.SetShow(1);
        result.SendMsg(nullptr, 80, 1, destination, 0);
        result.PrepareDrawFrameAt(0);
        const u32 stop = destination * 7 * 24;
        result.PrepareDrawFrameAt(stop - 1);
        Require(result.GetMotionTick() / result.GetDelay() == destination - 1, "wheel stopped early");
        result.PrepareDrawFrameAt(stop + 500);
        Require(result.GetMotionTick() == destination * 7, "slow draw skipped the result");
    }

    QQuickView view;
    view.engine()->addImageProvider("openmidgard", CreateQtUiImageProvider());
    view.setResizeMode(QQuickView::SizeRootObjectToView);
    view.resize(196, 256);
    view.setSource(QUrl("qrc:/qtui/qml/RoPetTaming.qml"));
    Require(view.rootObject(), "taming component missing");
    view.show();
    QCoreApplication::processEvents();
    auto* image = view.rootObject()->findChild<QQuickItem*>("petTamingPose");
    g_windowMgr.m_petTamingDeceiveWnd = &wheel;
    wheel.SetShow(1);
    for (int i = 0; i < 27; ++i) {
        wheel.PrepareDrawFrameAt(i * 24);
        Require(wheel.GetMotionTick() == i % 9, "wheel cadence changed");
        view.rootObject()->setProperty("tamingData", QVariantMap{
            {"visible", true}, {"width", 196}, {"height", 256},
            {"artwork", QString::fromStdString(wheel.GetArtworkUri())}});
        // Do not pump the event loop here. A late decode can miss the only
        // draw of this pose and still pass a screenshot after settling.
        Require(image && image->property("status").toInt() == 1, "taming pose not ready in the same frame");
        const auto frame = view.grabWindow().convertToFormat(QImage::Format_ARGB32);
        const auto& pixels = wheel.GetArtwork().pixels;
        Require(frame.size() == QSize(196, 256) && pixels.size() == 196 * 256 && pixels.front(),
                "missing taming wheel");
        for (int y = 0; y < 256; ++y)
            for (int x = 0; x < 196; ++x)
                Require(frame.pixel(x, y) == pixels[y * 196 + x], "Qt displayed a blank or stale taming pose");
    }
}

void CheckMissingItemSprite()
{
    ITEM_INFO item{};
    shopui::BitmapPixels icon;
    Require(!shopui::TryLoadItemIconPixels(item, &icon), "empty inventory slot gained an icon");
    item.SetItemId(65534);
    item.m_isIdentified = 1;
    Require(item.GetDisplayName() == std::to_string(item.GetItemId()),
            "an item with no name should display its numeric ID");
    int byteCount = 0;
    std::unique_ptr<unsigned char[]> png(g_fileMgr.GetData(ro::item::MissingItemPath, &byteCount));
    Require(png && byteCount > 0, "missing item PNG absent from data_hp.grf");
    const auto expected = QImage::fromData(png.get(), byteCount).convertToFormat(QImage::Format_ARGB32);
    Require(expected.size() == QSize(24, 24) && shopui::TryLoadItemIconPixels(item, &icon)
            && icon.IsValid() && icon.width == 24 && icon.height == 24
            && QImage(reinterpret_cast<const uchar*>(icon.pixels.data()), icon.width, icon.height,
                      QImage::Format_ARGB32) == expected,
            "missing item did not get the archived question mark");
    std::unique_ptr<QQuickImageProvider> provider(CreateQtUiImageProvider());
    const auto image = provider->requestImage("item/65534?identified=1", nullptr, {});
    Require(!image.isNull() && image.pixelColor(image.width() / 2, image.height() / 2).alpha(),
            "Qt inventory fallback is blank");
}

// Run with --ground-items on a desktop with Vulkan. The offscreen Qt test
// backend has no render device for world textures.
void CheckMissingGroundItem()
{
    Require(RoQtCreateMainWindow("Ground item replay", 800, 600, false, WindowProc, &g_hMainWnd),
            "ground item host creation failed");
    struct Cleanup {
        ~Cleanup() {
            GetRenderDevice().Shutdown();
            RoQtDestroyMainWindow(g_hMainWnd);
            g_hMainWnd = nullptr;
        }
    } cleanup;
    QCoreApplication::processEvents();
    RenderBackendBootstrapResult backend{};
    Require(GetRenderDevice().Initialize(g_hMainWnd, &backend), "ground item render device unavailable");

    CWorld world;
    auto* drop = new CItem();
    world.m_itemList.push_back(drop);
    drop->m_aid = 123;
    drop->m_itemId = 65534;
    drop->m_identified = 1;
    drop->m_isVisible = 1;
    drop->m_pos = {0, 0, 0};
    matrix view{};
    view.m[3][2] = 100.0f;
    g_renderer.SetSize(800, 600);
    for (const char* resource : {"", "nonexistent_item_sprite"}) {
        drop->m_resourceName = resource;
        drop->InvalidateBillboard();
        int x = 0, y = 0;
        Require(world.GetGroundItemScreenMarker(view, drop->m_aid, &x, &y),
                "missing ground item has no visible marker");
        auto* texture = drop->m_billboardTexture;
        CItem* hovered = nullptr;
        Require(world.FindHoveredGroundItemScreen(view, x, y + 10, &hovered, nullptr, nullptr)
                && hovered == drop && texture && drop->m_billboardTexture == texture,
                "ground item fallback lost its hover or texture");
    }
}

void MountClientArchive()
{
    const auto root = std::filesystem::absolute(__FILE__).parent_path().parent_path().parent_path();
    const auto cwd = std::filesystem::current_path();
    std::filesystem::current_path(root / "assets");
    g_fileMgr.AddPak("data_hp.grf");
    std::filesystem::current_path(cwd);
}

void CheckMapLoadingWallpaper()
{
    const auto& screens = GetLoadingScreenList();
    Require(screens.size() >= 2, "loading screen rotation unavailable");
    // Ordered mode makes a second selection observable even if random picks repeat.
    Require(!ToggleRandomLoadingScreens(), "expected random loading screens by default");
    for (const auto& expected : screens) {
        g_windowMgr.ShowLoadingScreen("Loading new map...", 0.01f);
        const auto* surface = g_windowMgr.m_wallpaperSurface;
        Require(surface && g_windowMgr.m_loadedWallpaperPath == expected, "unexpected loading image");
        g_windowMgr.ShowLoadingScreen("Loading new map...", 0.01f);
        g_windowMgr.RemoveAllWindows(true); // outgoing map
        g_windowMgr.RemoveAllWindows(true); // incoming map
        g_windowMgr.ShowLoadingScreen("Preparing loading screen...", 0.02f);
        Require(g_windowMgr.m_loadingWnd && g_windowMgr.m_loadingWnd->GetProgress() == 0.02f,
                "loading window did not resume progress");
        Require(g_windowMgr.m_wallpaperSurface == surface && g_windowMgr.m_loadedWallpaperPath == expected,
                "loading wallpaper changed during map teardown");
        g_windowMgr.HideLoadingScreen();
        Require(!g_windowMgr.m_wallpaperSurface && g_windowMgr.m_loadedWallpaperPath.empty(),
                "loading wallpaper survived the transition");
    }
    ToggleRandomLoadingScreens();
    g_windowMgr.RemoveAllWindows();
}

} // namespace

int main(int argc, char** argv)
{
    QGuiApplication app(argc, argv);
    {
        UIFrontEdit field;
        field.m_maxchar = 5;
        for (char byte : std::string(u8"a日本")) field.OnChar(byte);
        Require(field.m_text == u8"a日", "menu edit split a character at its byte limit");
        field.OnChar('\b');
        Require(field.m_text == "a", "menu Backspace left a partial UTF-8 character");
    }
    Q_INIT_RESOURCE(QtUiSpikeAssets);
    try {
        if (app.arguments().contains("--ground-items")) {
            MountClientArchive();
            CheckMissingGroundItem();
            return 0;
        }
        QtInputMessageReplay();
        QtCompanionModifierReplay();
        CheckCardIllustrationEdges();
        CheckChatRoomDescenders();
        CheckAnimationTiming();
        CheckTamingSpin();
        MountClientArchive();
        CheckMapLoadingWallpaper();
        CheckMissingItemSprite();
    } catch (const std::exception& error) {
        std::cerr << error.what() << '\n';
        return 1;
    }
    return 0;
}
