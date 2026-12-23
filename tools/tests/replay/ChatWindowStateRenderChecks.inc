#include "ChatScrollTrimRenderChecks.inc"
#include "ui/UIQuestWnd.h"
#include "ui/UIBasicInfoWnd.h"
#include "ChatRoomRenderChecks.inc"
#include "ChatRoomEntryRenderChecks.inc"
#include "ChatRoomSettingsRenderChecks.inc"
#include "CraftingChoiceRenderChecks.inc"
#include "ChatRoomActionsRenderChecks.inc"
#include "WhisperRenderChecks.inc"
#include "AutoMessageRenderChecks.inc"
#include "FriendOptionsRenderChecks.inc"
#include "TipWindowRenderChecks.inc"
#include "CommandWindowRenderChecks.inc"
#include "PetWindowRenderChecks.inc"
#include "ChatBattleOptionsRenderChecks.inc"
#include "QtGroupChatSendChecks.inc"
#include "ui/UINewChatWnd.h"

void CheckActorWorldLabels(QGuiApplication& app, QQuickView& view, QtUiState* state,
    CGameMode& mode, QtUiStateAdapter& adapter, const QString& output)
{
    Require(mode.m_world && mode.m_view, "speech fixture has no world or camera");
    CWorld& world = *mode.m_world;
    CGameActor speaker;
    speaker.m_gid = 0x123489abu;
    speaker.m_isVisible = 1;
    speaker.m_ySize = 5;
    CView camera;
    camera.SetWorld(&world);
    camera.SetInitialCamera(0, -45, 500);
    camera.OnCalcViewInfo();
    struct RestoreSpeechFixture {
        CGameMode& mode;
        CGameActor& speaker;
        CView* previousView = mode.m_view;
        int x = g_renderer.m_xoffset;
        int y = g_renderer.m_yoffset;
        int mute = g_session.m_isNoTalkMsg;
        int codePage = g_codePage;
        u32 locked = mode.m_lastLockOnMonGid;
        ~RestoreSpeechFixture() {
            mode.m_world->UnregisterActor(&speaker);
            mode.m_runtimeActors.erase(speaker.m_gid);
            mode.m_aidList.erase(speaker.m_gid);
            mode.m_actorNameList.erase(speaker.m_gid);
            mode.m_actorNameListByGID.erase(speaker.m_gid);
            mode.m_lastLockOnMonGid = locked;
            mode.m_view = previousView;
            g_renderer.m_xoffset = x;
            g_renderer.m_yoffset = y;
            g_session.m_isNoTalkMsg = mute;
            g_codePage = codePage;
        }
    } restore{mode, speaker};
    g_windowMgr.RemoveAllWindows();
    SetRuntimeUiScalePercent(100);
    g_renderer.m_xoffset = view.width() / 2;
    g_renderer.m_yoffset = view.height() / 2;
    g_session.m_isNoTalkMsg = 1;
    mode.m_view = &camera;
    mode.m_runtimeActors.emplace(speaker.m_gid, &speaker);
    world.RegisterActor(&speaker);

    struct SpeechConnection final : CRagConnection {
        bool Queue(const std::vector<u8>& frame) {
            return m_recvQueue.Push(reinterpret_cast<const char*>(frame.data()), int(frame.size()));
        }
    } connection;
    auto& router = GetProductionGameModePacketRouter();
    const auto receive = [&](u16 opcode, const std::string& body) {
        const std::string line = "Remote speaker : " + body;
        const auto size = line.size() + 9;
        std::vector<u8> frame{u8(opcode),u8(opcode >> 8),u8(size),u8(size >> 8)};
        for (int byte = 0; byte < 4; ++byte) frame.push_back(u8(speaker.m_gid >> (byte * 8)));
        frame.insert(frame.end(), line.begin(), line.end());
        frame.push_back(0);
        const u32 before = GetTickCount();
        Require(connection.Queue(frame) && ProcessGameModePacketLoop(mode, connection, router, 1).packetsDispatched == 1,
            "speech receipt did not dispatch through production framing");
        const u32 after = GetTickCount();
        const u32 received = speaker.m_chatTick - 5000;
        Require(speaker.GetChatBubbleText() == body && received - before <= after - before
            && speaker.HasActiveChatBubble(received + 4999) && !speaker.HasActiveChatBubble(received + 5000),
            "speech receipt did not refresh the text and fixed five-second lifetime");
    };
    const auto refresh = [&] {
        Require(adapter.syncGameplay(mode, RenderBackendType::LegacyDirect3D7,
            RenderBackendType::LegacyDirect3D7, -1, -1), "could not sync actor speech to Qt");
        Frames(app, view);
    };
    const auto speechAnchor = [&](const QString& text) {
        for (const auto& entry : state->anchors()) {
            const auto anchor = entry.toMap();
            if (anchor.value("text") == text && anchor.value("showBubble").toBool()) return anchor;
        }
        return QVariantMap{};
    };
    const auto findLabel = [](auto&& self, QQuickItem* root, const QString& text,
                               const char* objectName = "hoverPlayerName") -> QQuickItem* {
        if (root->objectName() == objectName && root->property("text") == text) return root;
        for (auto* child : root->childItems()) {
            if (auto* match = self(self, child, text, objectName)) return match;
        }
        return nullptr;
    };

    receive(0x008d, "Nearby speech");
    refresh();
    int center = 0;
    int bottom = 0;
    Require(world.GetActorSpeechBubbleAnchor(camera.GetViewMatrix(), speaker.m_gid, &center, &bottom),
        "visible speaker did not project into the world view");
    // Keep the projected feet fixed. A live camera can change the foot
    // position as well as sprite height when the speaker is off centre.
    const float previousVpc = g_renderer.m_vpc;
    const auto previousPc = speaker.m_isPc;
    speaker.m_isPc = 1;
    g_renderer.m_vpc = 3500.0f;
    const auto projectSpeech = [&](float depth) {
        matrix projection{};
        projection.m[3][2] = depth;
        int y = 0;
        Require(world.GetActorSpeechBubbleAnchor(projection, speaker.m_gid, nullptr, &y),
            "player speech projection failed");
        return g_renderer.m_yoffset - y;
    };
    const auto farGap = projectSpeech(1000);
    const auto normalGap = projectSpeech(600);
    const auto closeGap = projectSpeech(150);
    g_renderer.m_vpc = previousVpc;
    speaker.m_isPc = previousPc;
    Require(farGap == normalGap && closeGap > normalGap && closeGap >= 198,
        "speech must clear the projected player at close zoom and keep its usual gap at distance");
    const auto nearby = speechAnchor("Nearby speech");
    Require(!nearby.isEmpty() && nearby.value("centerX").toInt() == center && nearby.value("bottomY").toInt() == bottom,
        "Qt projected the bubble away from its speaking actor");
    Require(findLabel(findLabel, view.rootObject(), "Nearby speech"), "nearby speech did not create the QML label");

    const QString partyText = "Party speech replaces nearby speech";
    receive(0x0109, partyText.toStdString());
    refresh();
    auto* label = findLabel(findLabel, view.rootObject(), partyText);
    Require(label && label->isVisible() && speechAnchor("Nearby speech").isEmpty(),
        "party speech did not replace the existing visible bubble");
    const QRect textRect = label->mapRectToScene(label->boundingRect()).toAlignedRect();
    const QImage visible = view.grabWindow().convertToFormat(QImage::Format_RGB32);
    Require(PixelsNear(visible, textRect, 0xffffffffu) > 5
        && visible.save(output + "/actor-speech-visible.png"), "Qt did not paint the speech text");

    QPointer<QQuickItem> reusableLabel(label);
    const auto originalAnchors = state->anchors();
    auto moved = originalAnchors;
    int styleChanges = 0;
    const auto watchStyles = QObject::connect(state, &QtUiState::anchorStylesChanged, [&] { ++styleChanges; });
    const auto previousX = label->parentItem()->x();
    for (auto& entry : moved) {
        auto row = entry.toMap();
        if (row.value("text").toString() != partyText) continue;
        row["centerX"] = row.value("centerX").toInt() + 4;
        entry = row;
    }
    state->setAnchors(moved);
    Require(reusableLabel && reusableLabel->parentItem()->x() == previousX + 4 && !styleChanges,
        "moving speech changed style or failed to follow actor");
    state->setAnchors(originalAnchors);
    QObject::disconnect(watchStyles);
    auto crowded = originalAnchors;
    for (int i = 0; i < 10; ++i) {
        auto extra = nearby;
        extra["text"] = QStringLiteral("Other speaker %1").arg(i);
        crowded.push_back(extra);
    }
    state->setAnchors(crowded);
    Frames(app, view);
    Require(reusableLabel && reusableLabel.data() == findLabel(findLabel, view.rootObject(), partyText)
        && findLabel(findLabel, view.rootObject(), "Other speaker 9"), "growing the label pool replaced or lost speech");
    state->setAnchors(originalAnchors);
    Frames(app, view);
    Require(reusableLabel && !findLabel(findLabel, view.rootObject(), "Other speaker 9"),
        "shrinking the label pool lost active speech or kept a stale speaker");
    speaker.m_isVisible = 0;
    refresh();
    Require(reusableLabel && !reusableLabel->isVisible(), "hidden speech did not retire its label");
    Require(speechAnchor(partyText).isEmpty() && speaker.HasActiveChatBubble(GetTickCount()),
        "invisible speaker retained a visible bubble or lost active speech");
    speaker.m_isVisible = 1;
    refresh();
    Require(!speechAnchor(partyText).isEmpty(), "active speech did not return with its visible speaker");
    Require(reusableLabel && reusableLabel.data() == findLabel(findLabel, view.rootObject(), partyText),
        "showing the speaker recreated its overhead label");
    speaker.m_chatTick = GetTickCount() - 1;
    refresh();
    label = findLabel(findLabel, view.rootObject(), partyText);
    const QImage expired = view.grabWindow().convertToFormat(QImage::Format_RGB32);
    Require(speechAnchor(partyText).isEmpty() && (!label || !label->isVisible())
        && PixelsNear(expired, textRect, 0xffffffffu) == 0
        && expired.save(output + "/actor-speech-expired.png"), "expired speech still painted in the Qt world view");

    g_codePage = 1252;
    std::vector<u8> nameReply(102);
    nameReply[0] = 0x95;
    nameReply[1] = 0x01;
    for (int byte = 0; byte < 4; ++byte) nameReply[2 + byte] = u8(speaker.m_gid >> (byte * 8));
    const std::string rawName = "Whisp\xe9r";
    const std::string rawParty = "\xc9quipe";
    const std::string rawGuild = u8"Café";
    const std::string rawTitle = "Ma\xeetre";
    std::copy(rawName.begin(), rawName.end(), nameReply.begin() + 6);
    std::copy(rawParty.begin(), rawParty.end(), nameReply.begin() + 30);
    std::copy(rawGuild.begin(), rawGuild.end(), nameReply.begin() + 54);
    std::copy(rawTitle.begin(), rawTitle.end(), nameReply.begin() + 78);
    Require(connection.Queue(nameReply) && ProcessGameModePacketLoop(mode, connection, router, 1).packetsDispatched == 1,
        "actor name acknowledgement did not dispatch through production");
    const auto& cached = mode.m_actorNameListByGID.at(speaker.m_gid);
    Require(cached.name == rawName && cached.partyName == rawParty && cached.guildName == rawGuild
        && cached.guildTitle == rawTitle, "name lookup changed the raw identity fields");
    mode.m_lastLockOnMonGid = speaker.m_gid;
    refresh();
    auto* name = findLabel(findLabel, view.rootObject(), QStringLiteral("Whispér (Équipe)"));
    const auto* guild = findLabel(findLabel, view.rootObject(), QStringLiteral("Café [Maître]"), "hoverGuildName");
    Require(name && name->isVisible(), "Qt hover did not render the decoded name and party");
    Require(guild && guild->isVisible(), "Qt hover did not render the decoded guild and rank");
    CWorld::AttackTargetAnchor lock;
    Require(lock.Top(1, 200, 140, 5) == 140 && lock.Top(1, 200, 126, 5) == 140
        && lock.Top(1, 200, 158, 5) == 140, "attack marker followed the animated sprite bounds");
    Require(lock.Top(1, 220, 160, 5) == 160 && lock.Top(1, 220, 120, 10) == 100,
        "attack marker failed to track movement or zoom");
    Require(lock.Top(2, 220, 180, 10) == 180, "new target inherited the previous marker height");
    auto* marker = Find(view.rootObject(), "attackTargetMarker");
    int top = 0;
    Require(marker && marker->isVisible()
        && world.GetActorScreenMarker(camera.GetViewMatrix(), camera.GetCameraLongitude(), speaker.m_gid,
            &center, &top, nullptr), "locked actor lost the attack marker");
    const QRect bounds = marker->mapRectToScene(marker->boundingRect()).toAlignedRect();
    Require(bounds.x() + bounds.width() / 2 == center && bounds.bottom() < top,
        "attack marker must be centered above the actor");
    const auto frame = view.grabWindow().convertToFormat(QImage::Format_RGB32);
    Require(PixelsNear(frame, bounds, 0xffe33950u) > 2
        && frame.copy(bounds.adjusted(-8,-8,8,8)).save(output + "/attack-target.png"),
        "attack marker crystal did not paint");
    const QPointer<QQuickItem> originalName(name);
    const auto originalX = name->mapToScene(QPointF()).x();
    g_renderer.m_xoffset += 12;
    refresh();
    Require(originalName && originalName->isVisible()
        && originalName->mapToScene(QPointF()).x() == originalX + 12,
        "moving a target recreated or misplaced its nameplate");
    g_renderer.m_xoffset -= 12;
    mode.m_lastLockOnMonGid = 0;
    refresh();
    Require(!marker->isVisible(), "clearing the lock left the attack marker visible");

    mode.m_autoFollow.gid = speaker.m_gid;
    refresh();
    Require(marker->isVisible(), "following a player did not show the target marker");
    qreal low = marker->y(), high = low;
    QElapsedTimer cycle;
    cycle.start();
    while (cycle.elapsed() < 1500) {
        Frames(app, view);
        low = std::min(low, marker->y());
        high = std::max(high, marker->y());
        Require(marker->x() == bounds.x(), "target bounce shifted the marker horizontally");
    }
    Require(high - low > 3.5 && high - low <= 4.01, "target bounce missing or outside its four-pixel range");
    mode.StopAutoFollow();
    refresh();
    Require(!marker->isVisible(), "stopping follow left the marker visible");
}

void CheckBroadcastNoticeUi(QGuiApplication& app, QQuickView& view, QtUiState* state,
    CGameMode& mode, QtUiStateAdapter& adapter)
{
    Require(state != nullptr, "broadcast notice Qt view missing");
    SetRuntimeUiScalePercent(100);
    CGameModePacketRouter router;
    RegisterDefaultGameModePacketHandlers(router);
    const std::vector<u8> broadcast{0xc3,1,22,0,0x9c,0x5a,0x14,0,2,0,18,0,0,0,0,0,'A','l','e','r','t',0};
    PacketView packet{};
    int consumed = 0;
    Require(TryReadPacket(broadcast.data(), static_cast<int>(broadcast.size()), packet, consumed)
        && router.Dispatch(mode, packet), "formatted broadcast did not dispatch in the HUD fixture");
    adapter.syncChat();
    Frames(app, view);
    auto* notice = Find(view.rootObject(), "sourceBroadcastNotice");
    const auto projection = state->chatWindowUi().value("sourceBroadcast").toMap();
    Require(notice && notice->isVisible() && qRound(notice->y()) == 51
        && projection.value("fontPixels").toInt() == 18
        && projection.value("fontColor").toString() == QStringLiteral("#145a9c"),
        "formatted broadcast did not reach the gameplay notice with its wire styling");
    const auto screen = view.grabWindow().convertToFormat(QImage::Format_RGB32);
    const auto origin = notice->mapToScene(QPointF(0,0));
    const auto bounds = QRect(qRound(origin.x()),qRound(origin.y()),qRound(notice->width()),qRound(notice->height()))
        .intersected(screen.rect());
    int coloredPixels = 0;
    for (int y = bounds.top(); y <= bounds.bottom(); ++y) {
        for (int x = bounds.left(); x <= bounds.right(); ++x) {
            const auto color = screen.pixelColor(x,y);
            if (color.blue() > 105 && color.green() > 55 && color.red() < 40) ++coloredPixels;
        }
    }
    Require(coloredPixels > 10, "formatted broadcast notice did not paint colored text");
    Require(notice->property("color").value<QColor>().lightness() > 200,
        "dark custom broadcast text needs a light backdrop");

    mode.ShowBroadcastNotice("Welcome to Midgard!", 0xffff00, 12, timeGetTime());
    adapter.syncChat();
    Frames(app, view);
    const auto backdrop = notice->property("color").value<QColor>();
    auto* label = Find(notice, "broadcastText");
    Require(label && label->property("color").value<QColor>() == QColor(Qt::yellow)
        && backdrop.lightness() < 65 && backdrop.alpha() >= 180 && backdrop.alpha() < 255,
        "yellow GM message missing its translucent dark background");
    Require(label->x() >= 11 && label->y() >= 5
        && qAbs(notice->x() + notice->width()/2 - view.width()/2) <= 1,
        "broadcast notice lost its padding or centering");
    const auto shortHeight = notice->height();
    mode.ShowBroadcastNotice(std::string(160, 'W'), 0xffff00, 24, timeGetTime());
    adapter.syncChat();
    Frames(app, view);
    Require(notice->height() > shortHeight && notice->width() <= view.width()-24
        && label->property("contentWidth").toReal() <= label->width()+1,
        "long broadcast did not wrap inside the subtitle background");
    mode.UpdateBroadcastNotice(mode.m_broadcastNoticeTick + 20001u);
    adapter.syncChat();
    Frames(app, view);
    Require(!notice->isVisible(), "expired formatted broadcast remained visible in the gameplay notice");
}

void CheckLoginProviderUi(QGuiApplication& app, QQuickView& view, CGameMode& mode, QtUiStateAdapter& adapter)
{
    const auto previousService = g_serviceType;
    const auto packetOverride = LoadSettingsIniString("Login", "AccountLoginPacket", "");
    Require(SaveSettingsIniString("Login", "AccountLoginPacket", "channel"), "could not set login profile fixture");
    CLoginMode loginMode;
    SkillPacketReplayAccess::SetLogin(&loginMode);
    auto* login = static_cast<UILoginWnd*>(g_windowMgr.MakeWindow(UIWindowMgr::WID_LOGINWND));
    Require(login != nullptr, "provider render fixture did not open login window");
    login->OnCreate(view.width(), view.height());
    const auto refresh = [&] {
        adapter.syncMenu(RenderBackendType::LegacyDirect3D7, RenderBackendType::LegacyDirect3D7);
        Frames(app, view);
    };
    g_serviceType = ServiceAmerica;
    refresh();
    if (!login->IsPasswordFocused()) g_windowMgr.OnKeyDown(VK_TAB);
    auto* password = dynamic_cast<UIEditCtrl*>(g_windowMgr.m_editWindow);
    Require(password && login->IsPasswordFocused(), "login password did not receive focus");
    password->SetText("a\xc3\xa9" "b");
    g_windowMgr.OnKeyDown(VK_LEFT);
    refresh();
    auto* loginCaret = Find(view.rootObject(), "loginPasswordCaret");
    Require(loginCaret && loginCaret->property("position").toInt() == 2 &&
        loginCaret->property("value").toString() == QString(3, QChar(0x2022)), "login caret or password mask mismatch");
    g_windowMgr.OnChar('\b');
    Require(password->m_text == "ab", "login password split a multibyte character");
    password->SetText("");
    auto* button = Find(view.rootObject(), "loginProviderButton");
    Require(button && !button->isVisible(), "non-Korean login exposed its provider");
    g_serviceType = ServiceKorea;
    refresh();
    Require(button->isVisible(), "Korean channel provider button is missing");
    const auto bounds = login->GetProviderButton();
    Require(login->HandleQtMouseDown(login->m_x + bounds.x + 1, login->m_y + bounds.y + 1),
        "login provider button did not open its chooser");
    refresh();
    auto* popup = Find(view.rootObject(), "sourceLoginProviderCombo");
    const auto* combo = login->GetProviderCombo();
    Require(combo && popup && popup->isVisible() && qRound(popup->width()) == bounds.width
        && combo->m_x == login->m_x + bounds.x && combo->m_y == login->m_y + bounds.y + bounds.height
        && combo->Display().rows == std::vector<std::string>({"Gravity", "Hangame"})
        && combo->Display().selection == 0, "login provider rows or original width did not project to Qt");
    Require(g_windowMgr.OnQtKeyDown(VK_DOWN, false, false, false) && g_windowMgr.OnQtKeyDown(VK_RETURN, false, false, false)
        && !login->GetProviderCombo() && loginMode.GetLoginProvider() == 1,
        "login provider confirmation did not reach login mode");
    refresh();
    Require(button->property("label").toString().startsWith("Hangame"), "login provider label did not reflect selection");
    auto* optionsButton = Find(view.rootObject(), "loginButton220");
    Require(optionsButton && optionsButton->isVisible(), "login Options button missing");
    const auto point = optionsButton->mapToScene(optionsButton->boundingRect().center());
    const auto account = std::string(login->GetLoginText());
    const auto passwordLength = login->GetPasswordLength();
    Require(login->HandleQtMouseDown(UiScaleRawToLogicalCoordinate(qRound(point.x())),
        UiScaleRawToLogicalCoordinate(qRound(point.y()))), "login Options click missed");
    refresh();
    auto* settings = Find(view.rootObject(), "optionsPanel");
    Require(g_windowMgr.m_optionWnd && settings && settings->isVisible(), "login did not show Options");
    g_windowMgr.OnChar('a');
    g_windowMgr.OnKeyDown(VK_ESCAPE);
    refresh();
    Require(!g_windowMgr.m_optionWnd->m_show, "Escape did not close native Options");
    Require(!settings->isVisible(), "closed Options remained visible in Qt");
    Require(login->m_show, "Options hid login");
    Require(account == login->GetLoginText() && passwordLength == login->GetPasswordLength(),
        "Options changed login credentials");
    g_windowMgr.DeleteWindow(g_windowMgr.m_optionWnd);
    const int oldWidth = WINDOW_WIDTH, oldHeight = WINDOW_HEIGHT;
    WINDOW_WIDTH = view.width();
    WINDOW_HEIGHT = view.height();
    login->RestoreFieldFocus();
    const auto* edit = g_windowMgr.m_editWindow;
    const std::string reason = "Failed to connect to the account server.\n\n"
        "The connection timed out. Please check the server address and try again.";
    g_windowMgr.ShowOkMessage(reason);
    auto* box = g_windowMgr.m_roomMessageBox;
    Require(box && edit, "could not open login error over the sign-in form");
    box->ConfigureLoginError();
    refresh();
    auto* modal = Find(view.rootObject(), "sourceRoomValidation");
    auto* label = Find(view.rootObject(), "sourceRoomValidationText");
    Require(modal && modal->isVisible() && label && label->isVisible()
        && std::abs(2 * box->m_x + box->m_w - view.width()) <= 1
        && std::abs(2 * box->m_y + box->m_h - view.height()) <= 1
        && label->property("text").toString().toStdString() == reason
        && label->implicitHeight() <= box->GetMessageBodyHeight() - 16,
        "login error missing or clipped");
    view.grabWindow().save("login-error.png");
    g_windowMgr.OnChar('x');
    const auto ok = box->GetButton().Bounds();
    const int x = box->m_x + (ok.left + ok.right) / 2;
    const int y = box->m_y + (ok.top + ok.bottom) / 2;
    g_windowMgr.OnLBtnDown(x, y);
    g_windowMgr.OnLBtnUp(x, y);
    refresh();
    Require(!modal->isVisible() && !g_windowMgr.m_modalWindow && g_windowMgr.m_editWindow == edit
        && account == login->GetLoginText() && passwordLength == login->GetPasswordLength(),
        "login modal leaked input or did not restore focus");
    g_windowMgr.ShowOkMessage(std::string(2000, 'W'));
    box = g_windowMgr.m_roomMessageBox;
    Require(box != nullptr, "long login notice failed to open");
    box->ConfigureLoginError();
    Require(box->m_h <= view.height() && g_windowMgr.OnWheel(box->m_x + 30, box->m_y + 40, -120)
        && box->ScrollOffset() > 0, "long login notice did not fit or scroll");
    g_windowMgr.OnKeyDown(VK_ESCAPE);
    Require(!g_windowMgr.m_modalWindow, "Escape did not dismiss login error");
    WINDOW_WIDTH = oldWidth;
    WINDOW_HEIGHT = oldHeight;
    g_windowMgr.DeleteWindow(login);
    SkillPacketReplayAccess::SetCurrent(&mode);
    g_serviceType = previousService;
    Require(SaveSettingsIniString("Login", "AccountLoginPacket", packetOverride), "could not restore login profile fixture");
}

void CheckGuildRankUi(QGuiApplication& app, QQuickView& view, QtUiState* state, CGameMode& mode, QtUiStateAdapter& adapter)
{
    const auto savedGuild = g_session.m_localGuild;
    const auto savedAccountId = g_session.m_aid;
    const auto savedCharacterId = g_session.m_gid;
    g_session.m_aid = 2000001;
    g_session.m_gid = 150001;
    const auto savedWindow = g_session.m_guildWindow;
    g_session.m_localGuild.characterId = g_session.m_gid;
    g_session.m_localGuild.guildId = 77;
    g_session.m_localGuild.isMaster = true;
    auto& info = g_session.m_guildWindow;
    info = {};
    info.id = 77;
    info.menuFlags = 3;
    info.master = "Master";
    info.members = {{11, 13, 0, 1, 0, 1, false, "Member"}};
    info.positions = {{0, {0, 0, 0, "Master"}}, {1, {1, 0, 0, "Member"}}, {2, {2, 0, 0, "Officer"}},
        {3, {3, 0, 0, "Veteran"}}, {4, {4, 0, 0, "Recruit"}}, {5, {5, 0, 0, "Guest"}}};
    auto* guild = static_cast<UIGuildWnd*>(g_windowMgr.MakeWindow(UIWindowMgr::WID_GUILDWND));
    Require(guild != nullptr, "guild rank render fixture could not create its window");
    guild->Move(240, 120);
    const auto refresh = [&] {
        Require(adapter.syncGameplay(mode, RenderBackendType::LegacyDirect3D7,
            RenderBackendType::LegacyDirect3D7, -1, -1), "guild rank fixture could not sync gameplay");
        Frames(app, view);
    };
    Require(QDir().mkpath("emblem"), "could not create emblem render directory");
    QImage emblem(24, 24, QImage::Format_RGB32);
    emblem.fill(0xff315464u);
    for (int i = 0; i < 11; ++i) {
        Require(emblem.save(QString("emblem/test-%1.bmp").arg(i, 2, 10, QChar('0'))),
            "could not write emblem render fixture");
    }
    state->guildAction("tab", {{"tab", 0}});
    {
        CPlayer player;
        player.m_gid = g_session.m_aid;
        auto* previous = mode.m_world->m_player;
        mode.m_world->m_player = &player;
        g_session.m_localGuild.emblemVersion = 2;
        emblem.setPixel(0, 0, qRgb(255, 0, 255));
        QBuffer bmp;
        bmp.open(QIODevice::WriteOnly);
        Require(emblem.save(&bmp, "BMP"), "could not prepare guild emblem");
        const auto* bytes = reinterpret_cast<const unsigned char*>(bmp.data().constData());
        mode.m_guildEmblems[77] = {2, std::vector<unsigned char>(bytes, bytes + bmp.size())};
        refresh();
        mode.m_world->m_player = previous;
        const auto url = state->guildWindow().value("emblem").toString();
        const auto prefix = QStringLiteral("image://openmidgard/");
        Require(url.startsWith(prefix + "art/"), "guild emblem did not use the artwork provider");
        const std::unique_ptr<QQuickImageProvider> provider(CreateQtUiImageProvider());
        const auto pixels = provider->requestImage(url.mid(prefix.size()), nullptr, QSize());
        Require(pixels.size() == QSize(24, 24) && pixels.pixel(0, 0) == 0 && pixels.pixel(1, 1) == 0xff315464u,
            "guild emblem transparency or color changed");
        mode.m_guildEmblems.erase(77);
        g_session.m_localGuild.emblemVersion = 0;
    }
    refresh();
    Click(app, view, Find(view.rootObject(), "guildEmblemButton"));
    refresh();
    auto* emblemCombo = guild->GetEmblemCombo();
    auto* emblemPanel = Find(view.rootObject(), "sourceGuildEmblemCombo");
    Require(emblemCombo && emblemPanel && emblemPanel->isVisible() && qRound(emblemPanel->width()) == 160
        && qRound(emblemPanel->height()) == 160 && emblemCombo->Display().rows.size() == 10
        && emblemCombo->Display().rows.front() == "test-00.bmp" && Find(emblemPanel, "sourceGuildEmblemComboScrollThumb"),
        "Qt guild emblem button did not open the original-sized local list");
    const auto emblemRect = Find(view.rootObject(), "guildEmblemButton")->mapRectToScene(
        Find(view.rootObject(), "guildEmblemButton")->boundingRect());
    Require(emblemPanel->mapToScene(QPointF()) == emblemRect.bottomLeft(), "guild emblem list detached from button");
    Require(g_windowMgr.OnQtKeyDown(VK_ESCAPE, false, false, false) && !guild->GetGuildCombo() && guild->m_show,
        "Escape should dismiss the emblem list");
    state->guildAction("tab", {{"tab", 1}});
    refresh();
    const auto originalMembers = state->guildWindow().value("members").toList();
    for (unsigned i = 1; i < 56; ++i)
        info.members.push_back({100 + i, 200 + i, 0, 1, 0, 1, false, "Member " + std::to_string(i)});
    refresh();
    auto* guildScroll = Find(view.rootObject(), "guildScroll");
    Require(guildScroll && !Find(view.rootObject(), "guildMemberRank255"), "offscreen guild rank created eagerly");
    const auto endY = guildScroll->property("contentHeight").toReal() - guildScroll->height();
    Require(endY > 0 && guildScroll->setProperty("contentY", endY), "guild list lost its scroll range");
    refresh();
    Require(Find(view.rootObject(), "guildMemberRank255"), "last rank missing after scrolling");
    guildScroll->setProperty("contentY", 0);
    info.members.resize(1);
    refresh();
    info.members.front().online = true;
    info.members.front().hairColor = 7;
    info.positions.at(1).name = "Scout";
    info.members.push_back({12, 14, 100, 2, 0, 20, false, "Visitor"});
    refresh();
    const auto updated = state->guildWindow().value("members").toList();
    Require(updated.size() == 2 && updated.front().toMap().value("online").toBool()
        && updated.front().toMap().value("hairColor").toInt() == 7
        && updated.front().toMap().value("rank").toString() == "Scout"
        && originalMembers.size() == 1 && !originalMembers.front().toMap().value("online").toBool(),
        "guild presence, appearance or renamed rank did not update independently");
    info.members.pop_back();
    info.positions.at(1).name = "Member";
    info.members.front().online = false;
    info.members.front().hairColor = 0;
    refresh();
    Require(state->guildWindow().value("members").toList() == originalMembers, "removed guild member retained");
    Click(app, view, Find(view.rootObject(), "guildMemberRank13"));
    refresh();
    auto* combo = guild->GetRankCombo();
    auto* panel = Find(view.rootObject(), "sourceGuildRankCombo");
    Require(combo && panel && panel->isVisible() && qRound(panel->width()) == 166 && qRound(panel->height()) == 80
        && Find(panel, "sourceGuildRankComboScrollThumb"), "Qt guild rank hit did not open the native chooser with a rail");
    Require(g_windowMgr.OnQtKeyDown(VK_DOWN, false, false, false) && g_windowMgr.OnQtKeyDown(VK_DOWN, false, false, false)
        && g_windowMgr.OnQtKeyDown(VK_RETURN, false, false, false) && !guild->GetRankCombo(),
        "guild rank keyboard confirmation did not reach the native chooser");
    refresh();
    const auto member = state->guildWindow().value("members").toList().value(0).toMap();
    Require(member.value("rank").toString() == "Officer" && member.value("rankPending").toBool()
        && info.members.front().position == 1 && state->guildWindow().value("canApplyMemberRanks").toBool(),
        "guild ranks did not stage separately from the server rank");
    Click(app, view, Find(view.rootObject(), "guildMemberRank13"));
    refresh();
    Require(g_windowMgr.OnQtKeyDown(VK_RETURN, false, false, false) && !guild->GetRankCombo(),
        "guild rank chooser did not select the leadership rank");
    refresh();
    const auto* apply = Find(view.rootObject(), "guildApplyRanks");
    Require(apply && apply->property("label").toString() == "Transfer leadership"
        && state->guildWindow().value("rankTransferTarget").toUInt() == 13
        && info.members.front().position == 1 && g_session.m_localGuild.isMaster,
        "leadership draft did not expose a distinct action or changed the server state");
    Click(app, view, Find(view.rootObject(), "guildMemberRank13"));
    Require(guild->GetRankCombo(), "could not reopen the guild rank chooser");
    const auto dispatch = [&](u16 opcode, const auto& bytes) {
        Require(GetProductionGameModePacketRouter().Dispatch(mode,
            {opcode, static_cast<u16>(sizeof(bytes)), bytes}), "guild fixture missed the production packet router");
    };
    u8 affiliation[43] = {0x6c, 1, 77};
    dispatch(0x016c, affiliation);
    const u8 memberMenu[] = {0x4e, 1, 0x57, 0, 0, 0};
    dispatch(0x014e, memberMenu);
    refresh();
    Require(guild->m_show && !guild->GetRankCombo() && !state->guildWindow().value("canChangeMemberRank").toBool(),
        "confirmed leadership loss left a rank control enabled or closed the guild window");
    affiliation[14] = 1;
    dispatch(0x016c, affiliation);
    const u8 masterMenu[] = {0x4e, 1, 0xd7, 0, 0, 0};
    dispatch(0x014e, masterMenu);
    refresh();
    Require(guild->m_show && state->guildWindow().value("canChangeMemberRank").toBool()
        && !state->guildWindow().value("canApplyMemberRanks").toBool(),
        "confirmed promotion did not restore rank controls or restored a previous draft");
    g_windowMgr.DeleteWindow(guild);
    g_session.m_localGuild = savedGuild;
    g_session.m_aid = savedAccountId;
    g_session.m_gid = savedCharacterId;
    g_session.m_guildWindow = savedWindow;
    refresh();
}

void CheckStatusRowUpdates(QtUiState* state, CGameMode& mode, QtUiStateAdapter& adapter)
{
    auto* status = g_windowMgr.MakeWindow(UIWindowMgr::WID_STATUSWND);
    Require(status != nullptr, "status fixture could not open window");
    const auto points = g_session.GetStatusPoints();
    const auto cost = g_session.m_standardStr;
    const auto bonus = g_session.m_plusStr;
    const auto strength = [&] {
        Require(adapter.syncGameplay(mode, RenderBackendType::LegacyDirect3D7,
            RenderBackendType::LegacyDirect3D7, -1, -1), "could not sync status rows");
        return state->statusData().value("stats").toList().value(0).toMap();
    };
    status->Move(50, 50);
    g_session.m_standardStr = 5;
    g_session.SetStatusPoints(5);
    const auto initial = strength();
    Require(initial.value("canIncrease").toBool(), "affordable stat increase disabled");
    g_session.SetStatusPoints(4);
    Require(!strength().value("canIncrease").toBool(), "stat button ignored new point balance");
    status->Move(60, 50);
    g_session.m_standardStr = 3;
    g_session.m_plusStr = 7;
    const auto changed = strength();
    Require(changed.value("increaseX").toInt() == initial.value("increaseX").toInt() + 10
        && changed.value("cost").toInt() == 3 && changed.value("bonus").toInt() == 7
        && changed.value("canIncrease").toBool(), "moved status row retained old geometry or stats");
    g_session.m_plusStr = bonus;
    g_session.m_standardStr = cost;
    g_session.SetStatusPoints(points);
    g_windowMgr.DeleteWindow(status);
}

void CheckOptionSkinComboUi(QGuiApplication& app, QQuickView& view, CGameMode& mode,
    QtUiStateAdapter& adapter, const QString& output)
{
    for (const auto* skin : {"A", "B", "C", "D", "E", "F"}) {
        Require(QDir().mkpath(output + "/skin/" + skin), "create options skin fixture failed");
    }
    const auto skinRoot = output + "/skin/B/";
    const auto skinPath = skinRoot + "basic_interface/";
    Require(QDir().mkpath(skinPath), "create skin B bitmap directory failed");
    const auto saveBitmap = [](const QString& path, int width, int height, QRgb color) {
        QImage bitmap(width, height, QImage::Format_RGB32);
        bitmap.fill(color);
        Require(bitmap.save(path), "write live interface skin fixture failed");
    };
    saveBitmap(skinPath + "dialog_btn0.bmp", 8, 18, 0xff8946aau);
    saveBitmap(skinPath + "titlebar_fix.bmp", 20, 16, 0xff305c94u);
    saveBitmap(skinRoot + "checkbox_1.bmp", 10, 10, 0xff6652a1u);
    saveBitmap(skinPath + "sys_close_off.bmp", 12, 12, 0xff369da2u);
    saveBitmap(skinPath + "tab_cmd_02.bmp", 20, 132, 0xff8d4d39u);
    saveBitmap(skinPath + "titlebar_left.bmp", 12, 17, 0xff417196u);
    saveBitmap(skinPath + "grp_online.bmp", 8, 8, 0xffa74767u);
    saveBitmap(skinRoot + "checkbox_0.bmp", 10, 10, 0xff50748bu);
    saveBitmap(skinRoot + "btn_back.bmp", 42, 20, 0xff8c5037u);
    saveBitmap(skinRoot + "btn_ok.bmp", 42, 20, 0xff386764u);
    saveBitmap(skinPath + "mesbtn_04.bmp", 24, 24, 0xff624ea5u);
    saveBitmap(skinRoot + "btn_skill.bmp", 40, 20, 0xff8d6742u);

    Require(SaveSettingsIniString("Graphics", "SkinName", "C"), "save initial skin fixture failed");
    g_windowMgr.EnsureChatWindowVisible();
    auto* chat = g_windowMgr.m_chatWnd;
    Require(chat != nullptr, "chat owner missing before skin change");
    chat->OnMouseHover(-1, -1);
    const auto defaultLayout = chat->GetLayoutDisplay();
    const std::string basicWhisper = defaultLayout.whisperComboUri;
    const std::string basicDestination = defaultLayout.destinationComboUri;
    Require(!basicWhisper.empty() && !basicDestination.empty(), "basic chat skin fixture missing");
    auto* room = static_cast<UIChatRoomSettingsWnd*>(g_windowMgr.MakeWindow(UIWindowMgr::WID_CHATROOMMAKE));
    Require(room != nullptr, "room settings owner missing before skin change");
    room->Move(940, 460);
    room->SetTitleText("Skin change draft");
    const std::string basicRoomTitle = room->GetFrameUri(true);
    auto* friends = static_cast<UIFriendOptionWnd*>(g_windowMgr.MakeWindow(UIWindowMgr::WID_FRIENDOPTIONWND));
    auto* commands = static_cast<UICommandListWnd*>(g_windowMgr.MakeWindow(UIWindowMgr::WID_COMMANDLISTWND));
    Require(friends && commands, "friend options or command list missing before skin change");
    friends->Move(30, 515);
    commands->Move(945, 60);
    const auto click = [](int x, int y) {
        g_windowMgr.OnLBtnDown(x, y);
        g_windowMgr.OnLBtnUp(x, y);
    };
    auto* check = friends->GetCheckBox(0);
    if (!check->IsChecked()) click(check->m_x + 1, check->m_y + 1);
    click(commands->m_x + 5, commands->m_y + 62);
    commands->OnWheel(-120);
    const int commandOffset = commands->GetOffset();
    Require(check->IsChecked() && commands->GetTab()->m_state == 1 && commandOffset > 0,
        "live skin fixture could not set friend preference and command viewport");
    const auto basicCheck = check->GetBitmapUri();
    const auto basicCommandTab = commands->GetTab()->GetBitmapUri();
    auto* option = static_cast<UIOptionWnd*>(g_windowMgr.MakeWindow(UIWindowMgr::WID_OPTIONWND));
    Require(option != nullptr, "options factory did not produce its window");
    option->Move(220, 180);
    UIOptionWnd::DisplayData display;
    Require(option->GetDisplayDataForQt(&display) && !display.collapsed, "options fixture not expanded");
    for (const auto& tab : display.tabs) {
        click(tab.x + 4, tab.y + 4);
        Require(adapter.syncGameplay(mode, RenderBackendType::LegacyDirect3D7,
            RenderBackendType::LegacyDirect3D7, 0, 0), "options tab sync failed");
        Frames(app, view);
        auto* optionsPanel = Find(view.rootObject(), "optionsPanel");
        Require(optionsPanel && optionsPanel->isVisible(), "options tab disappeared");
        const auto bounds = optionsPanel->mapRectToScene(optionsPanel->boundingRect()).toAlignedRect();
        Require(view.grabWindow().copy(bounds).save(output + "/options-" + QString::fromStdString(tab.label) + ".png"),
            "could not capture Options");
    }
    const auto graphics = std::find_if(display.tabs.begin(), display.tabs.end(),
        [](const auto& tab) { return tab.label == "Graphics"; });
    Require(graphics != display.tabs.end(), "options graphics tab missing");
    click(graphics->x + 4, graphics->y + 4);
    Require(option->GetDisplayDataForQt(&display), "options graphics display missing");
    const auto skin = std::find_if(display.graphicsRows.begin(), display.graphicsRows.end(),
        [](const auto& row) { return row.label == "Ground prompt skin"; });
    Require(skin != display.graphicsRows.end() && skin->value == "C", "persisted skin missing from options row");
    {
        const auto syncMove = [&] {
            Require(adapter.syncGameplay(mode, RenderBackendType::LegacyDirect3D7,
                RenderBackendType::LegacyDirect3D7, -1, -1), "dragging Options failed to sync");
            Frames(app, view);
        };
        syncMove();
        const int pages = display.vulkan ? 4 : 3;
        for (int page = 1; page <= pages; ++page) {
            const int slot = page % pages;
            click(display.contentX + 10 + slot * ((display.contentWidth - 12) / pages), display.contentY + 15);
            syncMove();
            UIOptionWnd::DisplayData active;
            Require(option->GetDisplayDataForQt(&active) && active.graphicsPage == slot &&
                !active.graphicsRows.empty(), "graphics subtab did not open");
            for (const auto& row : active.graphicsRows)
                Require(row.y + row.height <= active.contentY + active.contentHeight - 60 &&
                    !row.label.empty() && !row.value.empty(), "graphics control outside its page");
            if (slot > 0) {
                // Exercise both live and restart-only controls through native hit testing.
                const auto before = LoadGraphicsSettings();
                for (const auto& row : active.graphicsRows) {
                    const auto key = row.label == "Map upscale" ? "MapUpscale" :
                        row.label == "Object opacity" ? "ObjectOpacity" :
                        row.label == "Gamma" ? "GammaPercent" : nullptr;
                    if (!key) continue;
                    const int saved = LoadSettingsIniInt("Graphics", key, -1);
                    click(row.nextX + 3, row.nextY + 3);
                    const auto changed = LoadGraphicsSettings();
                    Require(LoadSettingsIniInt("Graphics", key, -1) != saved, "new graphics choice was not persisted");
                    if (slot == 1) {
                        Require(changed.mapUpscale != before.mapUpscale &&
                            changed.textureUpscaleFactor == before.textureUpscaleFactor &&
                            GetCachedGraphicsSettings().mapUpscale == before.mapUpscale,
                            "changing map scale modified loaded sprites or textures");
                    } else if (slot == 2) {
                        Require(changed.objectOpacity != before.objectOpacity &&
                            GetCachedGraphicsSettings().objectOpacity == changed.objectOpacity,
                            "object opacity did not update live");
                    } else {
                        Require(changed.gammaPercent != before.gammaPercent &&
                            GetCachedGraphicsSettings().gammaPercent == changed.gammaPercent,
                            "gamma did not update live");
                    }
                    click(row.prevX + 3, row.prevY + 3);
                    const auto restored = LoadGraphicsSettings();
                    Require(restored.mapUpscale == before.mapUpscale &&
                        restored.objectOpacity == before.objectOpacity && restored.gammaPercent == before.gammaPercent,
                        "graphics arrows did not restore original selection");
                }
            }
            auto* pane = Find(view.rootObject(), "optionsPanel");
            const auto rect = pane->mapRectToScene(pane->boundingRect()).toAlignedRect();
            Require(view.grabWindow().copy(rect).save(output + "/graphics-" + QString::number(slot) + ".png"),
                "could not capture graphics subtab");
        }
        auto* options = Find(view.rootObject(), "optionsPanel");
        Require(options && options->isVisible(), "missing Options for drag test");
        std::vector<std::pair<QPointer<QQuickItem>, QPointF>> icons;
        QStringList shapes;
        const auto collect = [&](auto&& self, QQuickItem* item) -> void {
            if (!item->isVisible()) return;
            const auto shape = item->property("shape").toString();
            if (shape == "minus" || shape == "close" || shape == "left" || shape == "right") {
                shapes.append(shape);
                icons.emplace_back(item, item->mapToItem(options, QPointF()));
            }
            for (auto* child : item->childItems()) self(self, child);
        };
        collect(collect, options);
        Require(shapes.contains("minus") && shapes.contains("close") &&
            shapes.contains("left") && shapes.contains("right"), "Options icon fixture incomplete");
        const int x = option->m_x, y = option->m_y;
        for (int delta : {7, 18, -9, 0}) {
            option->Move(x + delta, y - delta);
            syncMove();
            Require(options->x() == x + delta && options->y() == y - delta, "Options did not move");
            for (const auto& [icon, offset] : icons)
                Require(icon && icon->isVisible() && icon->mapToItem(options, QPointF()) == offset,
                    "Options replaced or displaced an icon while moving");
        }
    }
    const auto open = [&] {
        click(skin->nextX + skin->nextWidth - 6, skin->nextY + skin->nextHeight / 2);
        Require(option->GetSkinCombo() != nullptr, "options row did not open its managed combo");
        return option->GetSkinCombo();
    };
    auto* combo = open();
    auto data = combo->Display();
    Require(combo->m_x == skin->nextX && combo->m_w == skin->nextWidth
        && combo->m_h == 80 && data.selection == 3
        && data.rows == std::vector<std::string>({"Basic Skin", "A", "B", "C", "D"})
        && data.track.right - data.track.left == 13, "options skin combo geometry or selection differs from source");
    Require(adapter.syncGameplay(mode, RenderBackendType::LegacyDirect3D7,
        RenderBackendType::LegacyDirect3D7, 0, 0), "could not sync options skin combo to Qt");
    Frames(app, view);
    auto* panel = Find(view.rootObject(), "sourceOptionSkinCombo");
    auto* field = Find(view.rootObject(), "groundPromptSkinField");
    Require(panel && panel->isVisible() && field && field->isVisible() && panel->width() == field->width()
        && panel->mapToScene(QPointF(0, 0)) == QPointF(combo->m_x, combo->m_y)
        && Find(panel, "sourceOptionSkinComboScrollThumb"), "Qt options combo did not project the native list and rail");
    const auto fieldRect = field->mapRectToScene(field->boundingRect());
    const auto menuRect = panel->mapRectToScene(panel->boundingRect());
    Require(menuRect.left() == fieldRect.left()
        && (menuRect.top() == fieldRect.bottom() || menuRect.bottom() == fieldRect.top()),
        "skin menu is detached from the rendered dropdown");
    const int originalX = option->m_x, originalY = option->m_y;
    const int bottom = g_windowMgr.GetChatClientRect().bottom;
    option->Move(originalX - 10, originalY + bottom - skin->nextY - skin->nextHeight);
    Require(combo->m_x == skin->nextX - 10 && combo->m_y + combo->m_h == bottom - skin->nextHeight,
        "skin menu did not follow Options and open above the field at the bottom edge");
    option->Move(originalX, originalY + bottom - skin->nextY - skin->nextHeight - combo->m_h);
    Require(combo->m_x == skin->nextX && combo->m_y == bottom - combo->m_h,
        "skin menu did not return below the field when space became available");
    for (const int percent : {125, 150, 200, 100}) {
        SetRuntimeUiScalePercent(percent);
        const int room = g_windowMgr.GetChatClientRect().bottom - 20;
        option->Move(12, (std::min)(12, room - (skin->nextY - originalY) - skin->nextHeight));
        Require(adapter.syncGameplay(mode, RenderBackendType::LegacyDirect3D7,
            RenderBackendType::LegacyDirect3D7, -1, -1), "scaled options sync failed");
        Frames(app, view);
        auto* scaledField = Find(view.rootObject(), "groundPromptSkinField");
        auto* scaledPopup = Find(view.rootObject(), "sourceOptionSkinCombo");
        Require(scaledField && scaledPopup && scaledPopup->isVisible(), "scale change dismissed skin popup");
        const auto control = scaledField->mapRectToScene(scaledField->boundingRect());
        const auto popup = scaledPopup->mapRectToScene(scaledPopup->boundingRect());
        Require(qAbs(popup.left() - control.left()) < 0.1 && qAbs(popup.width() - control.width()) < 0.1
            && (qAbs(popup.bottom() - control.top()) < 0.1 || qAbs(popup.top() - control.bottom()) < 0.1),
            "scaled popup detached from field");
    }
    option->Move(originalX, originalY);
    g_windowMgr.OnKeyDown(VK_UP);
    Require(combo->Display().selection == 2, "physical Up did not reach the options skin combo");
    Require(g_windowMgr.OnQtKeyDown(VK_RETURN, false, false, false) && !option->GetSkinCombo(),
        "Qt confirmation did not close the options skin combo");
    std::string saved;
    Require(TryLoadSettingsIniString("Graphics", "SkinName", &saved) && saved == "B",
        "options skin selection was not persisted");
    const auto overrideLayout = chat->GetLayoutDisplay();
    Require(overrideLayout.whisperComboUri != basicWhisper && overrideLayout.destinationComboUri == basicDestination
        && room->GetFrameUri(true) != basicRoomTitle && !room->GetFrameUri(true).empty()
        && room->GetTitleText() == "Skin change draft",
        "live skin change lost the override, an existing fallback, or the room draft");
    const std::unique_ptr<QQuickImageProvider> artworkProvider(CreateQtUiImageProvider());
    const auto verifyImage = [&](const QString& uri, QRgb color) {
        const auto prefix = QStringLiteral("image://openmidgard/");
        Require(uri.startsWith(prefix + "art/"), "Qt skin bitmap URI missing");
        const auto bitmap = artworkProvider->requestImage(uri.mid(prefix.size()), nullptr, QSize());
        Require(!bitmap.isNull() && bitmap.pixel(0, 0) == color, "Qt projected the wrong live skin bitmap");
    };
    adapter.syncChat();
    const auto* state = qobject_cast<const QtUiState*>(adapter.stateObject());
    Require(state && state->chatWindowVisible(), "Qt chat state missing after skin change");
    const auto chatUi = state->chatWindowUi();
    const auto whisper = chatUi.value("sourceRects").toMap().value("whisperComboButton").toMap();
    const auto rooms = chatUi.value("roomSettings").toList();
    Require(rooms.size() == 1, "Qt room settings projection missing after skin change");
    verifyImage(whisper.value("image").toString(), 0xff8946aau);
    verifyImage(rooms.front().toMap().value("titlebar").toString(), 0xff305c94u);
    const auto friendUi = chatUi.value("friendOptions").toMap();
    const auto commandUi = chatUi.value("commandList").toMap();
    const auto firstCheck = friendUi.value("checks").toList().value(0).toMap();
    Require(firstCheck.value("checked").toBool() && check->IsChecked()
        && commands->GetTab()->m_state == 1 && commands->GetOffset() == commandOffset,
        "skin refresh reset the friend preference or command viewport");
    verifyImage(firstCheck.value("artwork").toString(), 0xff6652a1u);
    verifyImage(friendUi.value("close").toMap().value("artwork").toString(), 0xff369da2u);
    verifyImage(commandUi.value("tab").toMap().value("artwork").toString(), 0xff8d4d39u);
    verifyImage(commandUi.value("buttons").toList().value(1).toMap().value("artwork").toString(), 0xff369da2u);
    verifyImage(commandUi.value("indicatorOn").toString(), 0xffa74767u);
    verifyImage(commandUi.value("framePieces").toList().value(0).toMap().value("artwork").toString(), 0xff417196u);
    open();
    click(-1, -1);
    Require(!option->GetSkinCombo() && TryLoadSettingsIniString("Graphics", "SkinName", &saved) && saved == "B",
        "outside dismissal changed the selected skin");
    combo = open();
    click(combo->m_x + 3, combo->m_y + 3);
    Require(!option->GetSkinCombo() && TryLoadSettingsIniString("Graphics", "SkinName", &saved) && saved.empty(),
        "clicking Basic Skin did not clear the named skin");
    Require(chat->GetLayoutDisplay().whisperComboUri == basicWhisper && room->GetFrameUri(true) == basicRoomTitle
        && room->GetTitleText() == "Skin change draft", "Basic Skin did not restore originally loaded art");
    Require(check->GetBitmapUri() == basicCheck && commands->GetTab()->GetBitmapUri() == basicCommandTab
        && check->IsChecked() && commands->GetOffset() == commandOffset, "Basic Skin did not restore friend and command art");
    open();
    option->SetShow(0);
    Require(!option->GetSkinCombo(), "hiding options left a detached skin combo");

    auto* tip = static_cast<UITipOfTheDayWnd*>(g_windowMgr.MakeWindow(UIWindowMgr::WID_TIPOFTHEDAYWND));
    auto* messenger = static_cast<UIMessengerGroupWnd*>(g_windowMgr.MakeWindow(UIWindowMgr::WID_MESSENGERGROUPWND));
    auto* autoMessage = static_cast<UIAutoMessageWnd*>(g_windowMgr.MakeWindow(UIWindowMgr::WID_AUTOMESSAGEWND));
    Require(tip && messenger && autoMessage, "auxiliary skin refresh windows did not open");
    {
        const auto friends = g_session.GetFriendList();
        const auto party = g_session.GetPartyList();
        const auto partyName = g_session.m_partyName;
        const auto master = g_session.m_amIPartyMaster;
        std::list<FRIEND_INFO> roster;
        for (u32 i = 0; i < 20; ++i) {
            FRIEND_INFO entry{};
            entry.AID = 101 + i;
            entry.GID = 201 + i;
            entry.characterName = "Friend " + std::to_string(i);
            roster.push_back(entry);
        }
        g_session.ReplaceFriendList(roster);
        const auto selectTab = [&](int index) {
            UIMessengerGroupWnd::QtButtonDisplay tab{};
            Require(messenger->GetQtTabDisplayForQt(index, &tab), "messenger tab missing");
            messenger->OnLBtnUp(tab.x + tab.width / 2, tab.y + tab.height / 2);
        };
        const auto firstRow = [&] {
            adapter.syncMessenger();
            return state->friendPartyData().value("rows").toList().value(0).toMap();
        };
        selectTab(0);
        const auto first = firstRow();
        Require(first.value("status").toString() == "Online", "friend row missing");
        g_session.SetFriendState(101, 201, 1);
        messenger->OnLBtnUp(first.value("x").toInt() + 4, first.value("y").toInt() + 4);
        const auto offline = firstRow();
        Require(offline.value("selected").toBool() && offline.value("status").toString() == "Offline",
            "friend selection or presence stayed stale");
        messenger->OnWheel(-1);
        Require(firstRow().value("name").toString() == "Friend 1", "friend scrolling retained the old row");
        auto member = roster.front();
        member.mapName = "prontera.gat";
        g_session.ReplacePartyRoster("Test", {member});
        selectTab(1);
        Require(firstRow().value("status").toString() == "Leader", "party tab kept the friend row");
        member.role = 1;
        member.state = 1;
        g_session.ReplacePartyRoster("Test", {member});
        const auto changed = firstRow();
        Require(changed.value("status").toString() == "Member" && changed.value("detail").toString() == "Offline",
            "party role or presence stayed stale");
        selectTab(0);
        g_session.ReplaceFriendList(friends);
        g_session.ReplacePartyRoster(partyName, std::vector<FRIEND_INFO>(party.begin(), party.end()));
        g_session.m_amIPartyMaster = master;
        adapter.syncMessenger();
    }
    const auto homunSaved = g_session.m_homunStatus;
    const auto mercenarySaved = g_session.m_merStatus;
    g_session.m_homunStatus.job = 6001;
    g_session.m_homunStatus.nameModified = 0;
    g_session.m_merStatus.job = 6017;
    auto* homun = static_cast<UICompanionStatusWnd*>(g_windowMgr.MakeWindow(UIWindowMgr::WID_HOMUNINFOWND));
    auto* mercenary = static_cast<UICompanionStatusWnd*>(g_windowMgr.MakeWindow(UIWindowMgr::WID_MERINFOWND));
    Require(homun && mercenary && homun->GetNameEdit(), "companion status skin fixture did not open");
    homun->GetNameEdit()->SetText("Unsent companion name");
    autoMessage->SetInputText("Unsent skin-change reply");
    const auto originalTipButton = tip->GetButtons()[0]->GetButton().uris[0];
    const auto originalMessengerButton = messenger->GetFriendOptionButton()->GetButton().uris[0];
    const auto originalAutoButton = autoMessage->GetButton().uris[0];
    const int tipIndex = tip->GetTipIndex();
    const int tipScroll = tip->GetViewer()->GetOffset();
    const bool startupChecked = tip->GetStartupCheckBox()->IsChecked();
    const bool autoSelected = autoMessage->IsSelected();
    UIMessengerGroupWnd::DisplayData messengerBefore, messengerAfter;
    Require(messenger->GetDisplayDataForQt(&messengerBefore), "messenger state missing before skin refresh");

    Require(SaveSettingsIniString("Graphics", "SkinName", "B"), "save auxiliary skin fixture failed");
    g_windowMgr.RefreshInterfaceSkins();
    adapter.syncChat();
    adapter.syncMessenger();
    const auto tipUi = state->chatWindowUi().value("tip").toMap();
    const auto autoUi = state->chatWindowUi().value("autoMessage").toMap();
    const auto entryUi = state->friendPartyData().value("sourceOptions").toMap();
    verifyImage(tipUi.value("buttons").toList().value(0).toMap().value("artwork").toString(), 0xff8c5037u);
    verifyImage(tipUi.value("check").toMap().value("artwork").toString(), startupChecked ? 0xff6652a1u : 0xff50748bu);
    verifyImage(autoUi.value("button").toMap().value("artwork").toString(), 0xff386764u);
    verifyImage(entryUi.value("artwork").toString(), 0xff624ea5u);
    const auto companionUi = state->chatWindowUi().value("companionStatus").toList();
    Require(companionUi.size() == 2 && homun->GetEditDisplayText() == "Unsent companion name",
        "companion status skin refresh lost a window or the name draft");
    for (const auto& status : companionUi) {
        const auto buttons = status.toMap().value("buttons").toList();
        verifyImage(buttons.value(0).toMap().value("artwork").toString(), 0xff369da2u);
        verifyImage(buttons.value(2).toMap().value("artwork").toString(), 0xff8d6742u);
    }
    Require(tip->GetTipIndex() == tipIndex && tip->GetViewer()->GetOffset() == tipScroll
        && tip->GetStartupCheckBox()->IsChecked() == startupChecked
        && autoMessage->GetInputText() == "Unsent skin-change reply" && autoMessage->IsSelected() == autoSelected
        && messenger->GetDisplayDataForQt(&messengerAfter) && messengerAfter.currentTab == messengerBefore.currentTab
        && messengerAfter.selectedIndex == messengerBefore.selectedIndex && messengerAfter.viewOffset == messengerBefore.viewOffset,
        "auxiliary skin refresh reset a draft, preference, or viewport");

    Require(SaveSettingsIniString("Graphics", "SkinName", ""), "restore Basic Skin fixture failed");
    g_windowMgr.RefreshInterfaceSkins();
    Require(tip->GetButtons()[0]->GetButton().uris[0] == originalTipButton
        && messenger->GetFriendOptionButton()->GetButton().uris[0] == originalMessengerButton
        && autoMessage->GetButton().uris[0] == originalAutoButton, "Basic Skin did not restore auxiliary controls");
    g_windowMgr.DeleteWindow(homun);
    g_windowMgr.DeleteWindow(mercenary);
    g_session.m_homunStatus = homunSaved;
    g_session.m_merStatus = mercenarySaved;
}

constexpr QRgb WhisperButtonColors[]{0xff2c76a0u, 0xff3f9268u, 0xffa06d32u};
constexpr QRgb DestinationButtonColors[]{0xff6e388bu, 0xffb76773u};

void WriteChatComboButtonFixtures(const QString& output)
{
    const auto dir = output + "/basic_interface/";
    Require(QDir().mkpath(dir), "create chat button fixture directory failed");
    const auto save = [&](const QString& name, int width, int height, QRgb color) {
        QImage bitmap(width, height, QImage::Format_RGB32);
        bitmap.fill(color);
        Require(bitmap.save(dir + name + ".bmp"), "write chat button bitmap fixture failed");
    };
    for (int i = 0; i < 3; ++i) {
        save("dialog_btn" + QString::number(i), 8, 18, WhisperButtonColors[i]);
    }
    save("sys_base_off", 11, 11, DestinationButtonColors[0]);
    save("sys_base_on", 11, 11, DestinationButtonColors[1]);
}

void CheckChatWindowStateUi(QGuiApplication& app, QQuickView& view, QtUiState* state,
    CGameMode& mode, QtUiStateAdapter& adapter, const QString& output)
{
    Require(state != nullptr, "chat state Qt view missing");
    SetRuntimeUiScalePercent(100);
    if (g_windowMgr.m_itemWnd) g_windowMgr.m_itemWnd->SetShow(0);
    if (g_windowMgr.m_storageWnd) g_windowMgr.m_storageWnd->SetShow(0);
    ro::commerce::state.cart.visible = false;
    g_windowMgr.EnsureChatWindowVisible();
#if RO_PLATFORM_WINDOWS
    // Real OS capture and the native WindowProc route, using hidden fixture HWNDs.
    struct HiddenCaptureWindows {
        HWND previous = g_hMainWnd;
        HWND first = CreateWindowExA(0, "STATIC", "chat capture fixture", WS_POPUP,
            0, 0, 1280, 720, nullptr, nullptr, GetModuleHandle(nullptr), nullptr);
        HWND second = CreateWindowExA(0, "STATIC", "capture replacement fixture", WS_POPUP,
            0, 0, 32, 32, nullptr, nullptr, GetModuleHandle(nullptr), nullptr);
        ~HiddenCaptureWindows() {
            if (GetCapture() == first || GetCapture() == second) ReleaseCapture();
            g_hMainWnd = previous;
            if (second) DestroyWindow(second);
            if (first) DestroyWindow(first);
        }
    } captureWindows;
    Require(captureWindows.first && captureWindows.second, "hidden native capture fixture creation failed");
    g_hMainWnd = captureWindows.first;
#endif
    auto* chat = g_windowMgr.m_chatWnd;
    chat->Resize(600, chat->m_h);
    chat->SetWindowFocused(true);
    {
        const auto oldSkill = mode.m_skillUseInfo;
        const int oldTalkType = g_session.m_talkType;
        mode.m_skillUseInfo.useType = 0;
        g_session.m_talkType = 0;
        chat->SetState(7);
        chat->Move(25, 300);
        chat->RememberWhisperTarget("Alpha");
        chat->RememberWhisperTarget("Beta");
        const auto hitButton = [&](RECT bounds) {
            const LPARAM point = MAKELPARAM(chat->m_x + bounds.left + 3, chat->m_y + bounds.top + 3);
            WindowProc(g_hMainWnd, WM_LBUTTONDOWN, MK_LBUTTON, point);
            WindowProc(g_hMainWnd, WM_LBUTTONUP, 0, point);
        };
        const auto layout = chat->GetLayoutDisplay();
        for (const auto& button : {layout.whisperComboButton, layout.destinationComboButton}) {
            Require(button.right - button.left == 30 && button.top == layout.messageInput.top
                && button.bottom == layout.messageInput.bottom, "chat dropdown does not align with the composer");
        }
        const auto buttonPoint = [&](RECT button) {
            return QPoint(chat->m_x + button.left + 3, chat->m_y + button.top + 3);
        };
        const auto pointer = [&](UINT message, WPARAM flags, const QPoint& point) {
            WindowProc(g_hMainWnd, message, flags, MAKELPARAM(point.x(), point.y()));
        };
        ArgbDibSurface buttonSurface;
        Require(buttonSurface.EnsureSize(view.width(), view.height()), "native chat button DIB failed");
        const auto syncOpaqueChat = [&] {
            adapter.syncChat();
            auto chatUi = state->chatWindowUi();
            chatUi.insert("windowOpacityPercent", 100);
            chatUi.insert("idleOpacityPercent", 100);
            state->setChatWindowUi(chatUi);
        };
        syncOpaqueChat();
        Frames(app, view);
        Frames(app, view);
        const auto checkButton = [&](const QPoint& sample, QRgb color) {
            chat->DrawNativeToHdc(buttonSurface.GetDC());
            const QImage native(reinterpret_cast<uchar*>(buttonSurface.GetPixels()), view.width(),
                view.height(), view.width() * 4, QImage::Format_RGB32);
            Require(native.pixel(sample) == color, "native chat button painted the wrong bitmap state");
            syncOpaqueChat();
            Frames(app, view);
            const QRgb modern=color==WhisperButtonColors[2]?0xffc0dfffu
                : (color==WhisperButtonColors[1] || color==DestinationButtonColors[1])?0xffe1f4ffu:0xfff7fbffu;
            const bool destination=sample==buttonPoint(layout.destinationComboButton);
            auto* control=Find(view.rootObject(),destination?"sourceChatComboButton1":"sourceChatComboButton0");
            const auto bounds=destination?layout.destinationComboButton:layout.whisperComboButton;
            Require(control && control->isVisible() && control->property("color").value<QColor>()==QColor::fromRgb(modern)
                && control->mapRectToScene(control->boundingRect())==QRectF(chat->m_x+bounds.left,chat->m_y+bounds.top,
                    bounds.right-bounds.left,bounds.bottom-bounds.top),"Qt chat combo shared state or native hit bounds differ");
        };
        const auto whisperPoint = buttonPoint(layout.whisperComboButton);
        const auto destinationPoint = buttonPoint(layout.destinationComboButton);
        const auto offButton = whisperPoint + QPoint(32, 0);
        chat->OnMouseHover(-1, -1);
        checkButton(whisperPoint, WhisperButtonColors[0]);
        checkButton(destinationPoint, DestinationButtonColors[0]);
        pointer(WM_MOUSEMOVE, 0, whisperPoint);
        checkButton(whisperPoint, WhisperButtonColors[1]);
        pointer(WM_LBUTTONDOWN, MK_LBUTTON, whisperPoint);
        checkButton(whisperPoint, WhisperButtonColors[2]);
        pointer(WM_MOUSEMOVE, MK_LBUTTON, offButton);
        checkButton(whisperPoint, WhisperButtonColors[0]);
        pointer(WM_MOUSEMOVE, MK_LBUTTON, whisperPoint);
        checkButton(whisperPoint, WhisperButtonColors[2]);
        pointer(WM_LBUTTONUP, 0, offButton);
        Require(!chat->GetSourceCombo(), "outside chat button release opened the whisper popup");
        pointer(WM_MOUSEMOVE, 0, destinationPoint);
        checkButton(destinationPoint, DestinationButtonColors[1]);
        hitButton(layout.whisperComboButton);
        auto combo = chat->GetSourceComboDisplay();
        Require(combo.bounds.left == chat->m_x + layout.whisperInput.left
            && combo.bounds.bottom == chat->m_y + layout.whisperComboButton.top,
            "whisper list is detached from the input");
        Require(combo.rows == std::vector<std::string>({"Alpha", "Beta", ""}) && combo.selection == 2,
            "source whisper popup must include remembered targets and the blank row");
        g_windowMgr.ProcessSourceCommandWindowKey(87);
        combo = chat->GetSourceComboDisplay();
        Require(combo.selection == 1, "Merchant must highlight the preceding whisper target");
        adapter.syncChat();
        Frames(app, view);
        auto* panel = Find(view.rootObject(), "sourceChatCombo");
        Require(panel && panel->isVisible() && qRound(panel->width()) == layout.whisperComboButton.right - layout.whisperInput.left,
            "Qt did not display the managed whisper popup");
        const auto frame = view.grabWindow().convertToFormat(QImage::Format_RGB32);
        const QPoint sample(combo.bounds.right - 6, combo.bounds.top + combo.selection * 16 + 8);
        Require(frame.pixelColor(sample) == QColor("#cce6ff"), "Qt did not paint the selected whisper target");
        state->chatKey(VK_RETURN);
        Require(!chat->GetSourceCombo() && chat->GetWhisperTargetText() == "Beta" && chat->IsMessageInputActive(),
            "whisper popup confirmation must update the target and focus the message editor");
        hitButton(layout.whisperComboButton);
        g_windowMgr.OnKeyDown(VK_DOWN);
        g_windowMgr.OnKeyDown(VK_RETURN);
        Require(!chat->GetSourceCombo() && chat->GetWhisperTargetText().empty(),
            "whisper popup blank row must clear the target");
        hitButton(layout.destinationComboButton);
        const int chatX = chat->m_x, chatY = chat->m_y;
        chat->Move(10, 5 - layout.destinationComboButton.top);
        const auto destination = chat->GetSourceComboDisplay();
        Require(destination.rows.size() == 3 && destination.bounds.right == chat->m_x + layout.destinationComboButton.right
            && destination.bounds.top == chat->m_y + layout.destinationComboButton.bottom,
            "destination list did not flip below the moved chat control");
        chat->Move(chatX, chatY);
        Require(g_windowMgr.OnQtKeyDown(VK_DOWN, false, false, false)
            && g_windowMgr.OnQtKeyDown(VK_DOWN, false, false, false), "Qt destination navigation was not consumed");
        state->chatKey(VK_RETURN);
        Require(!chat->GetSourceCombo() && g_session.m_talkType == 2,
            "destination confirmation must update the existing guild route");
        for (const auto* target : {"Third", "Fourth", "Fifth", "Sixth", "Seventh"}) {
            chat->RememberWhisperTarget(target);
        }
        hitButton(layout.whisperComboButton);
        combo = chat->GetSourceComboDisplay();
        Require(combo.rows.size() == 5 && combo.rows.back().empty() && combo.track.right > combo.track.left,
            "overflowing whisper history must show its saved viewport and rail");
        auto* popup = chat->GetSourceCombo();
        const auto pressThumb = [&] {
            const auto thumb = chat->GetSourceComboDisplay().thumb;
            WindowProc(g_hMainWnd, WM_LBUTTONDOWN, MK_LBUTTON, MAKELPARAM(thumb.left + 3, thumb.top + 2));
            Require(g_windowMgr.m_captureWindow == popup && GetCapture() == g_hMainWnd,
                "whisper scrollbar must capture its thumb");
        };
        pressThumb();
        const LPARAM outside = MAKELPARAM(combo.track.right + 50, combo.track.top - 80);
        WindowProc(g_hMainWnd, WM_MOUSEMOVE, MK_LBUTTON, outside);
        combo = chat->GetSourceComboDisplay();
        Require(!combo.rows.empty() && combo.rows.front() == "Alpha",
            ("outside thumb motion did not reach the start of whisper history: "
                + (combo.rows.empty() ? std::string("(closed)") : combo.rows.front())).c_str());
        WindowProc(g_hMainWnd, WM_LBUTTONUP, 0, outside);
        combo = chat->GetSourceComboDisplay();
        Require(chat->GetSourceCombo() == popup, "outside whisper thumb release selected a recipient or closed the popup");
        Require(!g_windowMgr.m_captureWindow && GetCapture() == nullptr,
            "outside whisper thumb release retained capture");
        adapter.syncChat();
        Frames(app, view);
        auto* thumb = Find(view.rootObject(), "sourceChatComboScrollThumb");
        Require(thumb && thumb->isVisible()
            && qRound(thumb->mapToScene(QPointF(0, 0)).y()) == combo.thumb.top,
            "passive Qt whisper thumb differs from native geometry");
        pressThumb();
        WindowProc(g_hMainWnd, WM_CANCELMODE, 0, 0);
        Require(chat->GetSourceCombo() == popup && !g_windowMgr.m_captureWindow && GetCapture() == nullptr,
            "cancel mode must retire whisper scrollbar capture without selecting a recipient");
        g_windowMgr.OnKeyDown(VK_ESCAPE);
        mode.m_skillUseInfo = oldSkill;
        g_session.m_talkType = oldTalkType;
    }
    // Check both widths with fractional scaling after moving the native window.
    chat->Move(12, 12);
    for (const int width : {360, 600}) {
        chat->Resize(width, chat->m_h);
        const auto bounds = chat->GetLayoutDisplay();
        for (const double scale : {1.0, 1.25, 1.5, 2.0}) {
            adapter.syncChat();
            static_cast<QtUiState*>(adapter.stateObject())->setUiScale(scale);
            Frames(app, view);
            const auto aligned = [&](const char* name, RECT r) {
                auto* item = Find(view.rootObject(), name);
                Require(item && item->isVisible() && item->mapRectToScene(item->boundingRect()) ==
                    QRectF((chat->m_x+r.left)*scale,(chat->m_y+r.top)*scale,
                        (r.right-r.left)*scale,(r.bottom-r.top)*scale), "scaled chat input missed its native bounds");
            };
            aligned("chatWhisperField", bounds.whisperInput);
            aligned("chatMessageField", bounds.messageInput);
            aligned("sourceChatComboButton0", bounds.whisperComboButton);
            aligned("sourceChatComboButton1", bounds.destinationComboButton);
        }
    }
    static_cast<QtUiState*>(adapter.stateObject())->setUiScale(1.0);
    chat->SetQtInputText(UINewChatWnd::InputField_WhisperTarget, "SourceTarget");
    chat->SetQtInputText(UINewChatWnd::InputField_Message, "compact editor remains available");
    g_windowMgr.ClearChatEvents();
    g_windowMgr.PushSourceChatEvent("SOURCE CHAT HISTORY MARKER", 0x00ff2020, 0, ro::chat::NoticeRoute::Normal, ro::chat::NoticeType::None);
    const auto redPixels = [](const QImage& image, QRect area) {
        int count = 0;
        area = area.intersected(image.rect());
        for (int y = area.top(); y <= area.bottom(); ++y)
            for (int x = area.left(); x <= area.right(); ++x) {
                const auto color = image.pixelColor(x, y);
                if (color.red() > 150 && color.green() < 120 && color.blue() < 120) ++count;
            }
        return count;
    };
    QJsonArray cases;
    for (const int value : {0, 1, 7, 15}) {
        chat->SetState(value);
        chat->Move(20, view.height() - 20 - chat->m_h);
        chat->OnProcess();
        Require(adapter.syncGameplay(mode, RenderBackendType::LegacyDirect3D7,
            RenderBackendType::LegacyDirect3D7, -1, -1), "chat state gameplay projection failed");
        Frames(app, view);
        auto* history = Find(view.rootObject(), "chatHistoryPane");
        auto* whisper = Find(view.rootObject(), "chatWhisperField");
        auto* message = Find(view.rootObject(), "chatMessageField");
        Require(history && whisper && message, "actual chat QML regions missing");
        Require(history->isVisible() == (value != 0) && whisper->isVisible() && message->isVisible(),
            "compact chat hid editors or retained history");
        const auto rects = chat->GetLayoutDisplay();
        const auto editorTop = message->mapToScene(QPointF(0, 0));
        Require(qAbs(editorTop.x() - chat->m_x - rects.messageInput.left) < .01
            && qAbs(editorTop.y() - chat->m_y - rects.messageInput.top) < .01
            && qRound(message->width()) == 395 && qRound(message->height()) == 30
            && qRound(whisper->width()) == 120 && qRound(whisper->height()) == 30,
            "actual QML editor differs from native source rectangle");
        const auto point = message->mapToScene(QPointF(10, 8));
        Require(chat->HandleQtMouseDown(qRound(point.x()), qRound(point.y())), "source editor pointer rejected");
        chat->HandleQtMouseUp(qRound(point.x()), qRound(point.y()));
        Require(chat->IsMessageInputActive(), "source editor pointer failed to focus message input");
        adapter.syncChat();
        Frames(app, view);
        auto* editor = Find(view.rootObject(), "chatMessageEditor");
        Require(editor && editor->hasActiveFocus(), "actual Qt editor did not receive native owner focus");

        const QImage qt = view.grabWindow().convertToFormat(QImage::Format_RGB32);
        const QRect historyBounds(chat->m_x + rects.history.left, chat->m_y + rects.history.top,
            rects.history.right - rects.history.left, rects.history.bottom - rects.history.top);
        Require(qt.copy(chat->m_x,chat->m_y,chat->m_w,chat->m_h).save(
            output + "/chat-panel-" + QString::number(value) + ".png"), "chat panel capture failed");
        const int qtRed = redPixels(qt, historyBounds);
        ArgbDibSurface surface;
        Require(surface.EnsureSize(view.width(), view.height()), "native chat state DIB failed");
        std::fill_n(surface.GetPixels(), view.width() * view.height(), 0xff181b20u);
        chat->DrawNativeToHdc(surface.GetDC());
        const QImage native = QImage(reinterpret_cast<uchar*>(surface.GetPixels()), view.width(), view.height(),
            view.width() * 4, QImage::Format_RGB32).copy();
        const int nativeRed = redPixels(native, historyBounds);
        Require((qtRed > 20) == (value != 0) && (nativeRed > 20) == (value != 0),
            "native/Qt state did not paint or hide the source history");
        const QString stem = "chat-state-" + QString::number(value);
        Require(qt.save(output + "/" + stem + ".qml.png")
            && native.save(output + "/" + stem + ".native.png"), "chat state frame save failed");
        cases.push_back(QJsonObject{{"state",value},{"height",chat->m_h},{"bottom",chat->m_y+chat->m_h},
            {"qt_history_pixels",qtRed},{"native_history_pixels",nativeRed},{"editor_focused",true}});
    }
    chat->SetState(7);
    {
        const auto controls = chat->GetLayoutDisplay();
        const auto click = [&](int x, int y, RECT r) {
            x += (r.left + r.right) / 2;
            y += (r.top + r.bottom) / 2;
            Require(chat->HandleQtMouseDown(x, y), "chat settings click missed");
            chat->HandleQtMouseUp(x, y);
        };
        click(chat->m_x, chat->m_y, controls.gearButton);
        adapter.syncChat(); Frames(app, view);
        int x, y, w, h;
        auto* panel = Find(view.rootObject(), "chatSettings");
        Require(chat->GetConfigRectForQt(&x,&y,&w,&h) && panel && panel->isVisible()
            && panel->mapRectToScene(panel->boundingRect()) == QRectF(x,y,w,h), "chat settings placement mismatch");
        Require(view.grabWindow().copy(x,y,w,h).save(output+"/chat-settings.png"), "settings snapshot failed");
        const auto& settings = controls.settings;
        const int size = chat->GetFontPixelSize();
        click(x,y,size == 18 ? settings.smaller : settings.larger);
        Require(chat->GetFontPixelSize() != size, "font size button missed");
        click(x,y,size == 18 ? settings.larger : settings.smaller);
        click(x,y,settings.tabs[1]);
        Require(chat->GetSourceTab() == 1, "settings battle tab missed");
        click(x,y,settings.tabs[0]);
        click(x,y,settings.close);
        Require(!chat->IsConfigVisible() && chat->GetSourceTab()==0 && chat->GetFontPixelSize()==size,
            "chat settings close or restore failed");
    }
    chat->StickOnOff(false);
    g_windowMgr.m_onStSubChat = g_windowMgr.m_onBtSubChat = true;
    g_windowMgr.UpdateChatAuxiliaryVisibility();
    auto* st = g_windowMgr.m_subChatWndST;
    auto* bt = g_windowMgr.m_subChatWndBT;
    Require(st && bt, "render fixture missing managed histories");
    st->Move(20, 260); bt->Move(340, 260);
    g_windowMgr.PushSourceChatEvent("ST INDEPENDENT HISTORY", 0xff2020, 6, ro::chat::NoticeRoute::Normal, ro::chat::NoticeType::None, "SourceST");
    g_windowMgr.PushSourceChatEvent("BT INDEPENDENT HISTORY", 0xff2020, 6, ro::chat::NoticeRoute::Command, ro::chat::NoticeType::None, "SourceBT");
    adapter.syncChat(); Frames(app, view);
    auto* stItem = Find(view.rootObject(), "detachedChatHistory0");
    auto* btItem = Find(view.rootObject(), "detachedChatHistory1");
    auto* miniItem = Find(view.rootObject(), "detachedChatMini");
    Require(stItem && btItem && miniItem && stItem->isVisible() && btItem->isVisible()
        && miniItem->isVisible() && qRound(stItem->width()) == 300 && qRound(stItem->height()) == 95,
        "actual auxiliary QML geometry/visibility diverged");
    const auto qtAux = view.grabWindow().convertToFormat(QImage::Format_RGB32);
    Require(qtAux.copy(qRound(miniItem->x()),qRound(miniItem->y()),qRound(miniItem->width()),qRound(miniItem->height()))
        .save(output+"/chat-switches.png"), "chat switch snapshot failed");
    const auto checkChatSelection = [&](int kind, QQuickItem* first, QQuickItem* last) {
        Require(first && last, "missing transcript selection rows");
        auto* root = view.rootObject();
        const auto start = first->mapToScene(QPointF(0, 5));
        const auto end = last->mapToScene(QPointF(last->width()-1, 5));
        const auto expected = first->property("text").toString()
            + (first == last ? QString() : "\n" + last->property("text").toString());
        for (bool reverse : {false, true}) {
            const auto a = reverse ? end : start, b = reverse ? start : end;
            QVariant started;
            Require(QMetaObject::invokeMethod(root, "beginChatSelection", Q_RETURN_ARG(QVariant, started),
                Q_ARG(QVariant, kind), Q_ARG(QVariant, a.x()), Q_ARG(QVariant, a.y())) && started.toBool(),
                "chat selection missed visible row");
            QMetaObject::invokeMethod(root, "extendChatSelection", Q_ARG(QVariant, b.x()), Q_ARG(QVariant, b.y()));
            Require(!expected.isEmpty() && root->property("selectedChatText").toString() == expected,
                "chat selection copied incorrect rows");
            QMetaObject::invokeMethod(root, "clearChatSelection");
            Require(root->property("selectedChatText").toString().isEmpty(), "chat selection did not clear");
        }
    };
    {
        auto* row = Find(view.rootObject(), "detachedChatRow0_0");
        checkChatSelection(0, row, row);
        Require(row, "missing detached row before drag");
        st->OnLBtnDown(30,268);
        for (int step=1;step<=12;++step) {
            st->OnMouseMove(30+step,268+step);
            adapter.syncChat();
            Require(stItem == Find(view.rootObject(),"detachedChatHistory0")
                && btItem == Find(view.rootObject(),"detachedChatHistory1")
                && row == Find(view.rootObject(),"detachedChatRow0_0")
                && stItem->x()==20+step && stItem->y()==260+step, "drag rebuilt a history or lost position");
        }
        st->OnMouseMove(30,268);
        st->OnLBtnUp(30,268);
        adapter.syncChat();
    }
    ArgbDibSurface auxSurface;
    Require(auxSurface.EnsureSize(view.width(), view.height()), "auxiliary DIB failed");
    std::fill_n(auxSurface.GetPixels(), view.width() * view.height(), 0xff181b20u);
    chat->DrawNativeToHdc(auxSurface.GetDC());
    st->DrawToHdc(auxSurface.GetDC()); bt->DrawToHdc(auxSurface.GetDC());
    g_windowMgr.m_subChatMiniWnd->DrawToHdc(auxSurface.GetDC());
    const auto nativeAux = QImage(reinterpret_cast<uchar*>(auxSurface.GetPixels()), view.width(), view.height(),
        view.width() * 4, QImage::Format_RGB32).copy();
    for (auto* history : {st, bt}) {
        const QRect bounds(history->m_x, history->m_y + 18, history->m_w, history->m_h - 35);
        Require(redPixels(qtAux, bounds) > 20 && redPixels(nativeAux, bounds) > 20,
            "actual detached native/Qt text pixels missing");
    }
    Require(qtAux.save(output + "/chat-detached.qml.png")
        && nativeAux.save(output + "/chat-detached.native.png"), "save detached frames failed");
#if RO_PLATFORM_WINDOWS
    const auto point = [](int x, int y) { return MAKELPARAM(static_cast<WORD>(x), static_cast<WORD>(y)); };
    WindowProc(captureWindows.first, WM_LBUTTONDOWN, MK_LBUTTON, point(30, 268));
    Require(GetCapture() == captureWindows.first && g_windowMgr.m_captureWindow == st,
        "native detached title did not acquire real OS capture");
    WindowProc(captureWindows.first, WM_MOUSEMOVE, MK_LBUTTON, point(-50, -30));
    WindowProc(captureWindows.first, WM_LBUTTONUP, 0, point(-50, -30));
    Require(GetCapture() == nullptr && !g_windowMgr.m_captureWindow && st->m_x == -60 && st->m_y == -38,
        "outside-client native release lost drag or retained capture");
    st->Move(20, 260);
    WindowProc(captureWindows.first, WM_LBUTTONDOWN, MK_LBUTTON, point(30, 268));
    SetCapture(captureWindows.second);
    WindowProc(captureWindows.first, WM_CAPTURECHANGED, 0, reinterpret_cast<LPARAM>(captureWindows.second));
    Require(GetCapture() == captureWindows.second && !g_windowMgr.m_captureWindow,
        "lost capture retained native owner or released replacement owner");
    WindowProc(captureWindows.first, WM_MOUSEMOVE, MK_LBUTTON, point(-50, -30));
    Require(st->m_x == 20 && st->m_y == 260, "lost capture kept dragging history");
    ReleaseCapture();
    WindowProc(captureWindows.first, WM_LBUTTONDOWN, MK_LBUTTON, point(30, 268));
    WindowProc(captureWindows.first, WM_CANCELMODE, 0, 0);
    Require(GetCapture() == nullptr && !g_windowMgr.m_captureWindow, "cancel mode retained OS/native capture");
    chat->StickOnOff(true); chat->Move(20, 500);
    const auto detach = chat->GetLayoutDisplay().stickButton;
    WindowProc(captureWindows.first, WM_LBUTTONDOWN, MK_LBUTTON,
        point(chat->m_x + detach.left + 7, chat->m_y + detach.top + 7));
    Require(chat->GetExpansionState() == 0 && !g_windowMgr.m_chatWndStickOn,
        "native inline detach button was mistaken for captured frame");
    WindowProc(captureWindows.first, WM_LBUTTONUP, 0, point(-10, -10));
    Require(GetCapture() == nullptr && !g_windowMgr.m_captureWindow, "native main release retained OS capture");

    {
        struct QtInputHost {
            explicit QtInputHost(HWND window) { InitializeQtUiRuntime(window); }
            ~QtInputHost() { ShutdownQtUiRuntime(); }
        } qtHost(captureWindows.first);
        chat->SetState(7);
        chat->Move(100, 450);
        const auto mainGrab = [&] {
            const auto gap = point(chat->m_x + 100, chat->m_y + chat->m_h - 40);
            Require(HandleQtUiRuntimeWindowMessage(WM_LBUTTONDOWN, MK_LBUTTON, gap)
                && GetCapture() == captureWindows.first && chat->IsQtPointerCaptured()
                && !g_windowMgr.m_captureWindow, "Qt chat frame did not acquire Win32 capture through the runtime bridge");
        };
        mainGrab();
        WindowProc(captureWindows.first, WM_MOUSEMOVE, MK_LBUTTON, point(-40, -30));
        Require(chat->m_x < 100 && chat->m_y < 450, "Qt did not dispatch the outside-client frame drag");
        WindowProc(captureWindows.first, WM_LBUTTONUP, 0, point(-40, -30));
        Require(!GetCapture() && !chat->IsQtPointerCaptured(), "outside-client Qt frame release retained capture");
        chat->Move(100, 450);
        mainGrab();
        SetCapture(captureWindows.second);
        WindowProc(captureWindows.first, WM_CAPTURECHANGED, 0, reinterpret_cast<LPARAM>(captureWindows.second));
        Require(GetCapture() == captureWindows.second && !chat->IsQtPointerCaptured(),
            "Qt frame retained the drag or released another window's capture");
        ReleaseCapture();
        mainGrab();
        chat->SetShow(0);
        Require(!GetCapture() && !chat->IsQtPointerCaptured(), "hiding Qt chat retained frame or OS capture");
        chat->SetShow(1);

        g_windowMgr.m_onStSubChat = true;
        g_windowMgr.UpdateChatAuxiliaryVisibility();
        st->Move(20, 260);
        Require(HandleQtUiRuntimeWindowMessage(WM_LBUTTONDOWN, MK_LBUTTON, point(30, 268))
            && GetCapture() == captureWindows.first && g_windowMgr.m_captureWindow == st,
            "Qt detached title did not acquire Win32 capture through the runtime bridge");
        WindowProc(captureWindows.first, WM_MOUSEMOVE, MK_LBUTTON, point(-50, -30));
        WindowProc(captureWindows.first, WM_LBUTTONUP, 0, point(-50, -30));
        Require(!GetCapture() && !g_windowMgr.m_captureWindow && st->m_x == -60 && st->m_y == -38,
            "outside-client Qt detached release lost drag or retained capture");
        st->Move(20, 260);
        Require(HandleQtUiRuntimeWindowMessage(WM_LBUTTONDOWN, MK_LBUTTON, point(30, 268))
            && GetCapture() == captureWindows.first, "Qt detached title could not reacquire capture");
        st->SetShow(0);
        Require(!GetCapture() && !g_windowMgr.m_captureWindow, "hiding detached history retained capture");
        st->SetShow(1);
        Require(HandleQtUiRuntimeWindowMessage(WM_LBUTTONDOWN, MK_LBUTTON,
            point(st->m_x + st->m_w - 8, st->m_y + 8))
            && !st->m_show && !GetCapture() && !g_windowMgr.m_captureWindow,
            "detached close hid the window but reacquired capture");
        g_windowMgr.m_onStSubChat = true;
        g_windowMgr.UpdateChatAuxiliaryVisibility();
        cases.push_back(QJsonObject{{"case","qt-chat-runtime-frame-capture"},{"outcome","PASS"}});
    }
#endif
    chat->StickOnOff(true); adapter.syncChat(); Frames(app, view);
    Require(!miniItem->isVisible(), "actual mini survived attach");
    Require(view.grabWindow().save(output + "/chat-reattached.qml.png"), "save reattached frame failed");
    QFile file(output + "/chat-state-results.json");
    Require(file.open(QIODevice::WriteOnly), "chat state results open failed");
    file.write(QJsonDocument(QJsonObject{{"cases",cases},{"main_state_phase","PASS"},
        {"auxiliary_lifecycle_pending",true}}).toJson());
    chat->StickOnOff(false);
    g_windowMgr.UpdateChatAuxiliaryVisibility();
    g_windowMgr.DeleteWindow(chat);
    adapter.syncChat(); Frames(app, view);
    auto* retainedSt = Find(view.rootObject(), "detachedChatHistory0");
    auto* retainedBt = Find(view.rootObject(), "detachedChatHistory1");
    Require(!state->chatWindowVisible() && retainedSt && retainedSt->isVisible()
        && retainedBt && retainedBt->isVisible() && miniItem->isVisible(),
        "actual Qt retained auxiliary family disappeared with main");
    Require(view.grabWindow().save(output + "/chat-retained-without-main.qml.png"), "save retained-owner Qt frame failed");
    std::fill_n(auxSurface.GetPixels(), view.width() * view.height(), 0xff181b20u);
    st->DrawToHdc(auxSurface.GetDC()); bt->DrawToHdc(auxSurface.GetDC());
    g_windowMgr.m_subChatMiniWnd->DrawToHdc(auxSurface.GetDC());
    Require(QImage(reinterpret_cast<uchar*>(auxSurface.GetPixels()), view.width(), view.height(),
        view.width() * 4, QImage::Format_RGB32).save(output + "/chat-retained-without-main.native.png"),
        "save retained-owner native frame failed");
    // Primary source rows must outlive the50-event receipt cache and render from
    // shared source offsets, not an independent QML scrolling document.
    g_windowMgr.EnsureChatWindowVisible();
    auto* primary = g_windowMgr.m_chatWnd;
    primary->StickOnOff(true); primary->SetState(15); primary->Move(20,40);
    primary->SetWindowFocused(true);
    for (int i = 0; i < 240; ++i) {
        const std::string text = i == 0 ? "SOURCE ROW ZERO - OLDER THAN RECEIPT CACHE" : "source row " + std::to_string(i);
        g_windowMgr.PushSourceChatEvent(text.c_str(), i == 0 ? 0xff2020 : 0xaaaaaa, 6,
            ro::chat::NoticeRoute::Normal, ro::chat::NoticeType::None, "SourceZero");
    }
    primary->ScrollSourceHistory(-1000);
    Require(primary->GetLines().size() == 50 && primary->GetSourceHistory(false).size() == 240
        && primary->GetVisibleLines().size() == 17 && primary->GetVisibleLines().front().text.find("SOURCE ROW ZERO") == 0,
        "primary source rows were reduced to the receipt cache");
    for (int i=0;i<270;++i) g_windowMgr.PushChatEvent("UNCLASSIFIED RECEIPT",0x20ff20,0);
    Require(g_windowMgr.GetChatEvents().size()==256 && primary->GetLines().size()==50,
        "manager receipt cap and primary cache cap were confused");
    const auto capturePrimary = [&](const QString& name, bool expectRed) {
        adapter.syncChat(); Frames(app,view);
        const auto projected = state->chatWindowLines();
        Require(projected.size() == static_cast<int>(primary->GetVisibleLines().size()), "actual Qt row projection differs from native source view");
        const auto geometry = primary->GetLayoutDisplay();
        const QRect area(primary->m_x + geometry.history.left, primary->m_y + geometry.history.top,
            geometry.history.right - geometry.history.left, geometry.history.bottom - geometry.history.top);
        const auto qt = view.grabWindow().convertToFormat(QImage::Format_RGB32);
        ArgbDibSurface dib;
        Require(dib.EnsureSize(view.width(),view.height()), "primary native DIB allocation failed");
        std::fill_n(dib.GetPixels(),view.width()*view.height(),0xff181b20u);
        primary->DrawNativeToHdc(dib.GetDC());
        const auto native = QImage(reinterpret_cast<uchar*>(dib.GetPixels()),view.width(),view.height(),
            view.width()*4,QImage::Format_RGB32).copy();
        Require((redPixels(qt,area)>20)==expectRed && (redPixels(native,area)>20)==expectRed,
            "native/Qt primary stream pixels diverged");
        if (expectRed) {
            // Rows after the first are gray170 over a darker background. Straight-alpha
            // pixels passed to the premultiplied native blender exceed this bound.
            for (int y=area.top()+21; y<area.top()+area.height(); ++y)
                for (int x=area.left()+2; x<area.left()+area.width()-13; ++x) {
                    const auto pixel=native.pixel(x,y);
                    Require(qRed(pixel)<=170 && qGreen(pixel)<=170 && qBlue(pixel)<=170,
                        "native source text violates premultiplied alpha range");
                }
        }
        Require(qt.save(output+"/"+name+".qml.png") && native.save(output+"/"+name+".native.png"), "save primary source frames failed");
        auto* firstRow = Find(view.rootObject(),"sourceChatRow0");
        Require(firstRow && qRound(firstRow->y()) == 3, "actual first source row is not top aligned");
        auto* secondRow = Find(view.rootObject(),"sourceChatRow1");
        if (secondRow) Require(qRound(secondRow->y()-firstRow->y())==14, "actual source row pitch differs from14px");
    };
    const auto tapPrimaryArrow=[&](RECT r){
        const int x=primary->m_x+r.left+1,y=primary->m_y+(r.top+r.bottom)/2;
        WindowProc(g_hMainWnd,WM_LBUTTONDOWN,MK_LBUTTON,MAKELPARAM(x,y));
        WindowProc(g_hMainWnd,WM_LBUTTONUP,0,MAKELPARAM(x,y));
    };
    tapPrimaryArrow(primary->GetLayoutDisplay().scrollDown);
    Require(primary->GetSourceScrollBar().position==1,"actual primary lower arrow did not step one");
    tapPrimaryArrow(primary->GetLayoutDisplay().scrollUp);
    Require(primary->GetSourceScrollBar().position==0 && !GetCapture(),"actual primary upper arrow/release differs");
    capturePrimary("chat-primary-oldest",true);
    checkChatSelection(-1, Find(view.rootObject(),"sourceChatRow0"), Find(view.rootObject(),"sourceChatRow1"));
    Require(state->chatWindowLines().front().toMap().value("text").toString().startsWith("SOURCE ROW ZERO"),
        "actual QML cannot show source rows older than50 receipts");
    g_windowMgr.PushSourceChatEvent("BT ONLY SOURCE MESSAGE",0x20ff20,0,
        ro::chat::NoticeRoute::Command,ro::chat::NoticeType::None,"CommandPeer");
    const auto click = [&](RECT bounds) {
        const int x = primary->m_x + bounds.left + 5, y = primary->m_y + bounds.top + 7;
        WindowProc(g_hMainWnd,WM_LBUTTONDOWN,MK_LBUTTON,MAKELPARAM(x,y));
        WindowProc(g_hMainWnd,WM_LBUTTONUP,0,MAKELPARAM(x,y));
    };
    click(primary->GetLayoutDisplay().tabs[1]);
    Require(primary->GetSourceTab()==1 && primary->GetVisibleLines().size()==1
        && primary->GetVisibleLines().front().text=="BT ONLY SOURCE MESSAGE", "native pointer failed to select command source tab");
    capturePrimary("chat-primary-command",false);
    for (int i=1;i<40;++i) {
        const auto text="command row "+std::to_string(i);
        g_windowMgr.PushSourceChatEvent(text.c_str(),0x20ff20,0,
            ro::chat::NoticeRoute::Command,ro::chat::NoticeType::None,"CommandPeer");
    }
    primary->ScrollSourceHistory(-9);
    Require(primary->GetScrollBarState().firstVisibleLine==14, "command view did not scroll away from bottom");
    click(primary->GetLayoutDisplay().tabs[0]);
    Require(primary->GetScrollBarState().firstVisibleLine==223, "pointer tab switch did not invoke source resize snap");
    click(primary->GetLayoutDisplay().tabs[1]);
    Require(primary->GetScrollBarState().firstVisibleLine==23, "command tab failed to snap to bottom on return");
    click(primary->GetLayoutDisplay().tabs[0]);
    auto scrollLayout=primary->GetLayoutDisplay();
    const int thumbX=primary->m_x+scrollLayout.scrollThumb.left+2;
    const int thumbY=primary->m_y+scrollLayout.scrollThumb.top+2;
    WindowProc(g_hMainWnd,WM_LBUTTONDOWN,MK_LBUTTON,MAKELPARAM(thumbX,thumbY));
    WindowProc(g_hMainWnd,WM_MOUSEMOVE,MK_LBUTTON,MAKELPARAM(thumbX,primary->m_y+scrollLayout.scrollTrack.top+2));
    WindowProc(g_hMainWnd,WM_LBUTTONUP,0,MAKELPARAM(-20,-20));
    Require(primary->GetScrollBarState().firstVisibleLine==0 && !primary->IsQtPointerCaptured(),
        "shared source scrollbar failed drag-to-top/outside release");
    capturePrimary("chat-primary-scroll-top",true);
    const auto historyRect=primary->GetLayoutDisplay().history;
    click({historyRect.left,historyRect.top,historyRect.right-13,historyRect.bottom});
    WindowProc(g_hMainWnd,WM_LBUTTONDBLCLK,MK_LBUTTON,
        MAKELPARAM(primary->m_x+historyRect.left+5,primary->m_y+historyRect.top+7));
    // Double-click is the second down; complete its matching up before detach.
    WindowProc(g_hMainWnd,WM_LBUTTONUP,0,
        MAKELPARAM(primary->m_x+historyRect.left+5,primary->m_y+historyRect.top+7));
    Require(primary->GetWhisperTargetText()=="SourceZero" && primary->IsMessageInputActive(),
        "native source row doubleclick did not select its stored talker");
    adapter.syncChat(); Frames(app,view);
    Require(view.grabWindow().save(output+"/chat-primary-talker.qml.png"), "save source talker frame failed");
    QFile primaryResults(output+"/chat-primary-results.json");
    Require(primaryResults.open(QIODevice::WriteOnly), "primary results open failed");
    primaryResults.write(QJsonDocument(QJsonObject{{"source_rows",240},{"legacy_view_rows",50},{"manager_receipts",256},{"row_pitch",14},
        {"tabs",2},{"resize_snap",true},{"shared_scrollbar",true},{"talker_selection",true},{"outcome","PASS"}}).toJson());

    // Detached logical messages and wrapped visual rows have independent caps.
    auto* wrappedST=static_cast<UISubChatHisWnd*>(g_windowMgr.MakeWindow(UIWindowMgr::WID_SUBCHATST));
    auto* wrappedBT=static_cast<UISubChatHisWnd*>(g_windowMgr.MakeWindow(UIWindowMgr::WID_SUBCHATBT));
    g_windowMgr.MakeWindow(UIWindowMgr::WID_SUBCHATMINI);
    primary->StickOnOff(false);
    Require(primary->GetExpansionState()==0,"completed primary talker gesture left false frame capture");
    g_windowMgr.m_onStSubChat=g_windowMgr.m_onBtSubChat=true;
    g_windowMgr.UpdateChatAuxiliaryVisibility();
    wrappedST->Resize(300,106);wrappedST->Move(20,380);
    wrappedBT->Resize(280,106);wrappedBT->Move(340,380);
    for (int i=0;i<121;++i) {
        const auto text="older-"+std::to_string(i)+"\r\ncontinuation-"+std::to_string(i);
        wrappedST->Append(text.c_str(),0xff2020,"DetachedPeer");
    }
    const std::string longDetached(150,'M');
    wrappedBT->Append(longDetached.c_str(),0x20ff20,"WrappedPeer");
    const int narrowRows=static_cast<int>(wrappedBT->GetVisualRows().size());
    Require(wrappedST->GetRows().size()==121 && wrappedST->GetVisualRows().size()==122
        && wrappedST->GetVisualRows().front().text=="older-60" && narrowRows>1,
        "actual detached fixture lacks independent capped/wrapped rows");
    wrappedST->ScrollHistory(-1000);
    const auto captureDetached=[&](const QString& name) {
        adapter.syncChat();Frames(app,view);
        const auto layout=wrappedST->GetHistoryLayout();
        const QRect area(wrappedST->m_x+layout.history.left,wrappedST->m_y+layout.history.top,
            layout.history.right-layout.history.left,layout.history.bottom-layout.history.top);
        auto* row=Find(view.rootObject(),"detachedChatRow0_0");
        Require(row && row->isVisible() && row->property("text").toString()
            ==QString::fromUtf8(wrappedST->GetVisibleRows().front().text.c_str()),
            "actual detached QML visual row differs from shared native view");
        const auto location=row->mapToScene(QPointF(0,0));
        Require(qRound(location.y())==area.top()+3,"detached source row y20+3 differs");
        auto* viewport=Find(view.rootObject(),"detachedChatViewport0");
        Require(viewport && viewport->mapRectToScene(viewport->boundingRect()).toAlignedRect()==area,
            "actual detached source viewport geometry differs");
        const auto qt=view.grabWindow().convertToFormat(QImage::Format_RGB32);
        ArgbDibSurface dib;Require(dib.EnsureSize(view.width(),view.height()),"detached visual native DIB failed");
        std::fill_n(dib.GetPixels(),view.width()*view.height(),0xff181b20u);
        wrappedST->DrawToHdc(dib.GetDC());wrappedBT->DrawToHdc(dib.GetDC());
        const auto native=QImage(reinterpret_cast<uchar*>(dib.GetPixels()),view.width(),view.height(),
            view.width()*4,QImage::Format_RGB32).copy();
        Require(redPixels(qt,area)>20 && redPixels(native,area)>20,"detached visual source pixels missing");
        Require(qt.save(output+"/"+name+".qml.png") && native.save(output+"/"+name+".native.png"),
            "save detached visual frames failed");
    };
    const auto tapDetachedArrow=[&](RECT r){
        const int x=wrappedST->m_x+r.left+1,y=wrappedST->m_y+(r.top+r.bottom)/2;
        WindowProc(g_hMainWnd,WM_LBUTTONDOWN,MK_LBUTTON,MAKELPARAM(x,y));
        WindowProc(g_hMainWnd,WM_LBUTTONUP,0,MAKELPARAM(x,y));
    };
    tapDetachedArrow(wrappedST->GetHistoryLayout().scrollDown);
    Require(wrappedST->GetScrollModel().position==1,"actual detached lower arrow differs");
    tapDetachedArrow(wrappedST->GetHistoryLayout().scrollUp);
    Require(wrappedST->GetScrollModel().position==0 && !GetCapture(),"actual detached upper arrow/release differs");
    captureDetached("chat-wrapped-oldest");
    auto scroll=wrappedST->GetHistoryLayout();
    wrappedST->ScrollHistory(10000);scroll=wrappedST->GetHistoryLayout();
    const int scrollX=wrappedST->m_x+scroll.scrollThumb.left+2;
    const int scrollY=wrappedST->m_y+scroll.scrollThumb.top+2;
    WindowProc(g_hMainWnd,WM_LBUTTONDOWN,MK_LBUTTON,MAKELPARAM(scrollX,scrollY));
    Require(GetCapture()==g_hMainWnd && g_windowMgr.m_captureWindow==wrappedST,
        "detached visual scrollbar did not acquire real capture");
    WindowProc(g_hMainWnd,WM_MOUSEMOVE,MK_LBUTTON,
        MAKELPARAM(scrollX,wrappedST->m_y+scroll.scrollTrack.top+2));
    WindowProc(g_hMainWnd,WM_LBUTTONUP,0,MAKELPARAM(-20,-20));
    Require(wrappedST->GetHistoryLayout().first==0 && !GetCapture() && !g_windowMgr.m_captureWindow,
        "detached visual scrollbar drag/outside release failed");
    captureDetached("chat-wrapped-scroll-top");
    const int rowX=wrappedST->m_x+10,rowY=wrappedST->m_y+27;
    WindowProc(g_hMainWnd,WM_LBUTTONDOWN,MK_LBUTTON,MAKELPARAM(rowX,rowY));
    WindowProc(g_hMainWnd,WM_LBUTTONUP,0,MAKELPARAM(rowX,rowY));
    WindowProc(g_hMainWnd,WM_LBUTTONDBLCLK,MK_LBUTTON,MAKELPARAM(rowX,rowY));
    WindowProc(g_hMainWnd,WM_LBUTTONUP,0,MAKELPARAM(rowX,rowY));
    Require(primary->GetWhisperTargetText()=="DetachedPeer" && primary->IsMessageInputActive(),
        "detached visual row did not target main whisper editor");
    wrappedBT->Resize(504,106);
    Require(static_cast<int>(wrappedBT->GetVisualRows().size())<narrowRows,
        "actual width resize failed to reflow detached source visual rows");
    captureDetached("chat-wrapped-wide");
    g_windowMgr.DeleteWindow(primary);
    WindowProc(g_hMainWnd,WM_LBUTTONDBLCLK,MK_LBUTTON,MAKELPARAM(rowX,rowY));
    WindowProc(g_hMainWnd,WM_LBUTTONUP,0,MAKELPARAM(rowX,rowY));
    Require(!g_windowMgr.m_chatWnd,"absent-main detached doubleclick recreated main");
    captureDetached("chat-wrapped-without-main");
    QFile detachedResults(output+"/chat-wrapped-results.json");
    Require(detachedResults.open(QIODevice::WriteOnly),"detached visual results open failed");
    detachedResults.write(QJsonDocument(QJsonObject{{"logical_rows",121},{"visual_rows",122},
        {"narrow_rows",narrowRows},{"wide_rows",static_cast<int>(wrappedBT->GetVisualRows().size())},
        {"viewport_top",20},{"row_pitch",14},{"real_scroll_capture",true},{"talker_target",true},
        {"absent_main_noop",true},{"outcome","PASS"}}).toJson());

    CheckChatBattleOptionsUi(app,view,state,adapter,output);
    CheckChatScrollTrimUi(app,view,state,adapter,output);
    CheckChatRoomUi(app,view,state,mode,adapter,output);
    CheckChatRoomEntryUi(app,view,state,mode,adapter,output);
    CheckChatRoomSettingsUi(app,view,state,mode,adapter,output);
    CheckChatRoomActionsUi(app,view,state,mode,adapter,output);
    CheckWhisperUi(app,view,state,mode,adapter,output);
    CheckAutoMessageUi(app,view,state,mode,adapter,output);
    CheckFriendOptionsUi(app,view,state,mode,adapter,output);
    CheckAdoptionParentMenu(app,view,state,mode,output);
    CheckCraftingChoices(app,view,state,mode,adapter,output);
    CheckQtGroupChatSend(app, view, state, mode, adapter);
    CheckActorWorldLabels(app, view, state, mode, adapter, output);

    g_windowMgr.RemoveAllWindows();
    auto savedJournal = std::move(g_session.m_questJournal);
    g_session.m_questJournal.states[123] = ro::quest::State::Active;
    g_session.m_questJournal.states[124] = ro::quest::State::Inactive;
    auto& mission = g_session.m_questJournal.missions[123];
    mission.objectiveCount = 1;
    mission.objectives[0] = {1002, 3, "Poring", 8};
    auto* basicInfo = static_cast<UIBasicInfoWnd*>(g_windowMgr.MakeWindow(UIWindowMgr::WID_BASICINFOWND));
    Require(basicInfo != nullptr, "basic info window did not open for quest launch");
    basicInfo->Move(30, 40);
    for (auto* window : g_windowMgr.m_children) {
        if (window != basicInfo) window->SetShow(0);
    }
    SetRuntimeUiScalePercent(100);
    UIBasicInfoWnd::QtButtonDisplay questButton{};
    Require(basicInfo->GetQtMenuButtonDisplayForQt(basicInfo->GetQtMenuButtonCount() - 2, &questButton)
        && questButton.label == "Quest" && questButton.visible, "quest launcher is missing from the gameplay panel");
    UIBasicInfoWnd::QtButtonDisplay mailButton{};
    Require(basicInfo->GetQtMenuButtonDisplayForQt(basicInfo->GetQtMenuButtonCount() - 1, &mailButton)
        && mailButton.visible && mailButton.icon == "mail" && mailButton.y == questButton.y
        && mailButton.x >= questButton.x + questButton.width, "mail launcher missing beside quest");
    const int launcherX = questButton.x + questButton.width / 2;
    const int launcherY = questButton.y + questButton.height / 2;
    const auto launcherClick = MAKELPARAM(UiScaleLogicalToRawCoordinate(launcherX), UiScaleLogicalToRawCoordinate(launcherY));
    WindowProc(g_hMainWnd, WM_LBUTTONDOWN, MK_LBUTTON, launcherClick);
    const auto captureError = "quest launcher did not capture in Basic Info: width=" + std::to_string(basicInfo->m_w)
        + " height=" + std::to_string(basicInfo->m_h)
        + " capture=" + std::to_string(g_windowMgr.m_captureWindow ? g_windowMgr.m_captureWindow->m_id : -1);
    Require(g_windowMgr.m_captureWindow == basicInfo, captureError.c_str());
    WindowProc(g_hMainWnd, WM_LBUTTONUP, 0, launcherClick);
    auto* quest = g_windowMgr.m_questWnd;
    Require(quest && quest->m_show, "quest launcher did not open the managed journal");
    quest->Move(100, 75);
    const auto selectQuestTab = [](int index) {
        const auto click = MAKELPARAM(UiScaleLogicalToRawCoordinate(134 + index * 68),
            UiScaleLogicalToRawCoordinate(101));
        WindowProc(g_hMainWnd, WM_LBUTTONDOWN, MK_LBUTTON, click);
        WindowProc(g_hMainWnd, WM_LBUTTONUP, 0, click);
    };
    selectQuestTab(0);
    Require(quest->GetDisplay().rows.size() == 1 && quest->GetDisplay().rows.front().active,
        "active tab did not filter the quest rows");
    selectQuestTab(1);
    Require(quest->GetDisplay().rows.size() == 1 && !quest->GetDisplay().rows.front().active,
        "inactive tab did not filter the quest rows");
    selectQuestTab(2);
    adapter.syncChat();
    Frames(app, view);
    auto* panel = Find(view.rootObject(), "questJournalWindow");
    const auto objectives = state->chatWindowUi().value("questJournal").toMap().value("objectives").toList();
    Require(panel && panel->isVisible() && panel->width() == quest->m_w
        && state->chatWindowUi().value("questJournal").toMap().value("tab").toInt() == 2
        && objectives.size() == 1 && objectives.front().toString() == QStringLiteral("Poring  3 / 8"),
        "quest journal projection did not reach the gameplay QML panel");
    Require(view.grabWindow().save(output + "/quest-journal.qml.png"), "quest journal capture failed");
    ArgbDibSurface dib;
    Require(dib.EnsureSize(view.width(), view.height()), "quest native DIB allocation failed");
    std::fill_n(dib.GetPixels(), view.width() * view.height(), 0xff181b20u);
    quest->DrawToHdc(dib.GetDC());
    const QImage native(reinterpret_cast<uchar*>(dib.GetPixels()), view.width(), view.height(),
        view.width() * 4, QImage::Format_RGB32);
    Require(native.pixelColor(105, 111) == QColor("#d7e6f5")
        && native.save(output + "/quest-journal.native.png"), "quest native panel did not paint the selected row");
    const auto rowClick = MAKELPARAM(UiScaleLogicalToRawCoordinate(112), UiScaleLogicalToRawCoordinate(137));
    WindowProc(g_hMainWnd, WM_LBUTTONDOWN, MK_LBUTTON, rowClick);
    WindowProc(g_hMainWnd, WM_LBUTTONUP, 0, rowClick);
    Require(quest->GetDisplay().rows[1].selected && quest->GetDisplay().action == "Activate",
        "gameplay pointer did not select the inactive quest beneath QML");
    g_windowMgr.DeleteWindow(quest);
    g_session.m_questJournal = std::move(savedJournal);
}
