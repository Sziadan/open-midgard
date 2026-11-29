#include <QMouseEvent>
#include <QTemporaryDir>

void GmContextRenderReplay(QGuiApplication& app)
{
    SetCase("gm_context_render","PK46.02","selected-00cc-00cd",
        "Qt player-context button -> authorized production sender -> loopback acknowledgment");
    CWorld world;
    CView camera;
    camera.SetWorld(&world);
    CGameMode mode;
    CGameActor target;
    QTemporaryDir directory;
    Require(directory.isValid(),"GM Qt replay needs a temporary data directory");
    struct Restore {
        CWorld& world;
        CGameActor& target;
        CGameMode& mode;
        CMode* previous = SkillPacketReplayAccess::Current();
        int previousType = SkillPacketReplayAccess::CurrentType();
        u32 aid = g_session.m_aid;
        decltype(s_dwAdminAID) admins = s_dwAdminAID;
        decltype(s_dwYellowAID) yellow = s_dwYellowAID;
        decltype(g_serverType) server = g_serverType;
        QByteArray dataDirectory = qgetenv("OPEN_MIDGARD_DATA_DIR");
        ProhibitionHistory history = std::move(g_session.m_prohibitionHistory);
        ~Restore() {
            g_windowMgr.RemoveAllWindows();
            world.UnregisterActor(&target);
            mode.m_world = nullptr;
            mode.m_view = nullptr;
            SkillPacketReplayAccess::Restore(previous, previousType);
            g_session.m_aid = aid;
            s_dwAdminAID = std::move(admins);
            s_dwYellowAID = std::move(yellow);
            g_serverType = server;
            g_session.m_prohibitionHistory = std::move(history);
            _putenv_s("OPEN_MIDGARD_DATA_DIR",dataDirectory.constData());
        }
    } restore{world,target,mode};
    Require(_putenv_s("OPEN_MIDGARD_DATA_DIR",directory.path().toLocal8Bit().constData()) == 0,
        "could not isolate the GM Qt replay history");
    g_session.m_prohibitionHistory = {};
    mode.m_world = &world;
    mode.m_view = &camera;
    SkillPacketReplayAccess::SetCurrent(&mode);
    target.m_gid = 0x11223344;
    target.m_isPc = 1;
    world.RegisterActor(&target);
    g_session.m_aid = 0x10203040;
    s_dwAdminAID.clear();
    s_dwYellowAID.clear();
    g_serverType = ServerNormal;
    auto& connection = *CRagConnection::instance();
    LoopbackPeer peer(connection);

    QQuickWindow::setGraphicsApi(QSGRendererInterface::Software);
    QtUiStateAdapter adapter;
    QQuickView view;
    OpenReplayOverlay(view,adapter);
    auto* state = qobject_cast<QtUiState*>(adapter.stateObject());
    Require(state != nullptr,"GM context Qt state is missing");
    int selectedAction = -1;
    QObject::connect(state,&QtUiState::commerceActionRequested,&view,[&](const QString& action,const QVariantMap& args) {
        if (action == QStringLiteral("context")) selectedAction = args.value("id").toInt();
    });
    const auto sync = [&] {
        Require(adapter.syncGameplay(mode,RenderBackendType::LegacyDirect3D7,
            RenderBackendType::LegacyDirect3D7,1023,767),"GM context Qt state sync failed");
        app.processEvents();
    };
    const auto kick = CGameMode::PlayerContext_DisconnectCharacter;
    const auto positive = CGameMode::PlayerContext_GivePositiveManner;
    const auto negative = CGameMode::PlayerContext_GiveNegativeManner;
    const auto history = CGameMode::PlayerContext_ViewProhibitionHistory;
    const auto button = [&](int action) {
        return FindReplayOverlayItem(view.rootObject(),QStringLiteral("commerceContext%1").arg(action));
    };
    const auto visible = [&](int action) {
        const auto* item = button(action);
        return item && item->isVisible();
    };
    const auto open = [&](const char* name) {
        Require(mode.OpenPlayerContextMenu(target.m_gid,name,20,20),"native player menu did not open");
        sync();
    };
    const auto click = [&](int action) {
        auto* item = button(action);
        Require(item && item->isVisible() && item->isEnabled(),"authorized Qt moderation control missing");
        // The offscreen view may not have placed a freshly rebuilt Column before the click.
        item->parentItem()->ensurePolished();
        selectedAction = -1;
        const auto position = item->mapToScene({item->width()/2,item->height()/2});
        const auto global = view.mapToGlobal(position.toPoint());
        QMouseEvent press(QEvent::MouseButtonPress,position,global,Qt::LeftButton,Qt::LeftButton,Qt::NoModifier);
        QMouseEvent release(QEvent::MouseButtonRelease,position,global,Qt::LeftButton,Qt::NoButton,Qt::NoModifier);
        QCoreApplication::sendEvent(&view,&press);
        QCoreApplication::sendEvent(&view,&release);
        Require(selectedAction == action && g_windowMgr.m_playerContextMenuWnd
            && !g_windowMgr.m_playerContextMenuWnd->m_show,"Qt click did not dispatch the selected context action");
        sync();
    };
    const auto noSend = [&] {return SelectSocket(peer.peer.value,true,false,std::chrono::milliseconds(25)) == 0;};

    open("Target");
    Require(!visible(kick) && !visible(positive) && !visible(negative) && !visible(history) && noSend(),
        "ordinary Qt player menu exposed moderation");

    s_dwAdminAID = {g_session.m_aid};
    open("Target");
    Require(SelectSocket(peer.peer.value,true,false,std::chrono::milliseconds(250)) == 1,
        "opening the authorized menu did not send the account lookup");
    Require(peer.ReceiveExact(6) == std::vector<u8>{0xdf,1,0x44,0x33,0x22,0x11},
        "authorized menu queried the wrong account identity");
    mode.ApplyGmAccountNameReply(target.m_gid,"");
    s_dwAdminAID.clear();
    click(kick);
    Require(noSend(),"stale Qt menu bypassed the moderation permission recheck");

    s_dwAdminAID = {g_session.m_aid};
    open("Target");
    mode.m_menuTargetAID = 0xabcdef01;
    click(kick);
    Require(SelectSocket(peer.peer.value,true,false,std::chrono::milliseconds(250)) == 1,
        "authorized Qt click did not send the disconnect request");
    Require(peer.ReceiveExact(6) == std::vector<u8>{0xcc,0,0x44,0x33,0x22,0x11},
        "Qt disconnect did not use the native menu's captured target");

    g_windowMgr.EnsureChatWindowVisible();
    auto* chat = g_windowMgr.m_chatWnd;
    Require(chat != nullptr,"GM refusal transcript could not attach");
    chat->SetState(7);
    chat->Move(20,530);
    chat->Resize(650,220);
    chat->SelectSourceTab(0);
    peer.Send({0xcd,0,0});
    WaitKernelPending(PacketStreamReplayAccess::Native(connection),3);
    CGameModePacketRouter router;
    RegisterDefaultGameModePacketHandlers(router);
    Require(mode.ProcessNetworkUpdate(connection,router,8,GetTickCount()),"GM refusal closed the map connection");
    sync();
    const auto lines = state->chatWindowLines();
    Require(!g_windowMgr.GetChatEvents().empty(),"GM refusal did not produce a notice");
    const auto notice = QString::fromStdString(g_windowMgr.GetChatEvents().back().text);
    bool visibleNotice = false;
    for (qsizetype i = 0; i < lines.size(); ++i) {
        auto* row = FindReplayOverlayItem(view.rootObject(),QStringLiteral("sourceChatRow%1").arg(i));
        visibleNotice |= row && row->isVisible() && row->property("text").toString() == notice;
    }
    Require(visibleNotice,"GM refusal did not reach the visible Qt transcript");
    target.m_isPc = 0;
    target.m_job = 1002;
    open("Monster");
    auto* panel = FindReplayOverlayItem(view.rootObject(),"commerce_playerMenu");
    const auto rows = panel ? panel->property("info").toMap().value("actions").toList() : QVariantList{};
    Require(rows.size() == 1 && visible(kick) && noSend(),
        "non-player target menu exposed unrelated actions or sent a request");

    SetCase("gm_context_render","PK46.02","selected-0149",
        "Qt player-context button -> existing number prompt or history overlay");
    target.m_isPc = 1;
    target.m_job = 0;
    g_serverType = ServerInstantEvent;
    open("Target");
    Require(visible(kick) && !visible(positive) && !visible(negative) && !visible(history) && noSend(),
        "instant-event Qt menu exposed manner or history");
    g_serverType = ServerNormal;
    open("Target");
    click(positive);
    Require(!state->npcInputVisible() && noSend(),"Qt positive manner bypassed the yellow-AID check");

    s_dwYellowAID = {g_session.m_aid};
    open("Target");
    click(positive);
    auto* input = g_windowMgr.m_npcInputWnd;
    Require(state->npcInputVisible() && input
        && input->IsGameNumberPromptFor(CGameMode::GameMsg_ConfirmMannerAdjustment) && noSend(),
        "Qt positive manner failed to show its number prompt");
    mode.m_menuTargetAID = 0xabcdef01;
    input->HandleKeyDown(VK_RETURN);
    Require(peer.ReceiveExact(9) == std::vector<u8>{0x49,1,0x44,0x33,0x22,0x11,0,1,0},
        "Qt positive manner lost the captured target, type or amount");
    sync();
    const auto* result = FindReplayOverlayItem(view.rootObject(), "sourceRoomValidationText");
    Require(result && result->isVisible()
        && result->property("text").toString() == QStringLiteral("There is no chat restriction record to remove."),
        "Qt did not display the history result");
    g_windowMgr.m_roomMessageBox->OnKeyDown(VK_RETURN);
    sync();
    Require(!g_windowMgr.m_modalWindow && !result->isVisible(), "Qt history result did not dismiss");

    open("Target");
    click(negative);
    input = g_windowMgr.m_npcInputWnd;
    Require(state->npcInputVisible() && input
        && input->IsGameNumberPromptFor(CGameMode::GameMsg_ConfirmMannerAdjustment) && noSend(),
        "Qt negative manner failed to show its number prompt");
    s_dwAdminAID.clear();
    input->HandleKeyDown(VK_RETURN);
    Require(noSend(),"Qt number prompt bypassed the permission recheck on confirmation");
    g_windowMgr.DeleteWindow(g_windowMgr.m_npcInputWnd);

    s_dwAdminAID = {g_session.m_aid};
    open("Target");
    click(history);
    ArgbDibSurface historySurface;
    RECT historyBounds{};
    Require(g_windowMgr.m_prohibitionHistoryWnd
        && g_windowMgr.BuildGroundSkillPromptOverlay(historySurface,{0,0,800,600},timeGetTime(),historyBounds,true)
        && historyBounds.left == 100 && historyBounds.top == 100
        && historyBounds.right == 600 && historyBounds.bottom == 500 && noSend(),
        "Qt history action did not open the existing client overlay");
    connection.Disconnect();
}
