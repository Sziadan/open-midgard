void CheckTalkboxRender(QGuiApplication& app, const QString& output)
{
    Require(QFontDatabase::addApplicationFont(QString::fromUtf8(RO_PACKET_SOURCE_DIR) + "/third_party/fonts/NotoSans.ttf") >= 0,
        "talkbox test font unavailable");
    QGuiApplication::setFont(QFont("Noto Sans"));
    g_renderer.SetSize(800, 600);
    CWorld world;
    CView camera;
    camera.SetWorld(&world);
    CGameMode mode;
    mode.m_world = &world;
    mode.m_view = &camera;
    SkillPacketReplayAccess::SetCurrent(&mode);
    RegisterDefaultGameModePacketHandlers(GetProductionGameModePacketRouter());

    QtUiStateAdapter adapter;
    auto* state = qobject_cast<QtUiState*>(adapter.stateObject());
    Require(state != nullptr, "talkbox Qt state missing");
    state->setUiScale(1.0);
    int warnings = 0;
    QQuickView view;
    view.setColor(Qt::white); // Bright terrain must not wash out the trap text.
    view.setResizeMode(QQuickView::SizeRootObjectToView);
    view.resize(800, 600);
    view.rootContext()->setContextProperty("uiState", state);
    view.engine()->addImageProvider("openmidgard", new FixtureImages);
    QObject::connect(view.engine(), &QQmlEngine::warnings, [&](const QList<QQmlError>& issues) {
        warnings += int(issues.size());
    });
    view.setSource(QUrl::fromLocalFile(QString::fromUtf8(RO_PACKET_SOURCE_DIR) + "/src/qtui/qml/GameOverlay.qml"));
    Require(view.status() != QQuickView::Error, "talkbox overlay failed to load");
    view.show();

    const auto sync = [&] {
        Require(adapter.syncGameplay(mode, RenderBackendType::LegacyDirect3D7,
            RenderBackendType::LegacyDirect3D7, -1, -1), "talkbox Qt state sync failed");
        Frames(app, view);
    };
    for (int id : {UIWindowMgr::WID_TALKBOXTRAPINPUTWND, UIWindowMgr::WID_GRAFFISTRBOXWND}) {
        UIGroundSkillTextWnd prompt(id);
        auto data = prompt.QtDisplayData();
        data.insert("layer", 1);
        state->setGroundPrompts({data});
        Frames(app, view);
        QPointer<QQuickItem> panel = Find(view.rootObject(), "groundSkillPrompt");
        Require(panel, "ground prompt missing");
        for (const auto* draft : {"T", "Te", "T", ""}) {
            data.insert("text", QString::fromLatin1(draft));
            state->setGroundPrompts({data});
            app.processEvents();
            Require(panel && panel == Find(view.rootObject(), "groundSkillPrompt"),
                "editing rebuilt the prompt and title ornament");
        }
        state->setGroundPrompts({});
        Frames(app, view);
    }
    constexpr u32 aid = 0x1234abcdu;
    const auto message = [](std::string_view wireText) {
        Require(wireText.size() <= 80, "talkbox fixture exceeds the selected field");
        std::vector<u8> frame(86);
        frame[0] = 0x91;
        frame[1] = 0x01;
        frame[2] = 0xcd;
        frame[3] = 0xab;
        frame[4] = 0x34;
        frame[5] = 0x12;
        std::copy(wireText.begin(), wireText.end(), frame.begin() + 6);
        return frame;
    };
    const auto expectLabel = [&](const QString& expected) {
        const auto anchors = state->anchors();
        Require(anchors.size() == 1, "talkbox did not project exactly one label");
        const auto label = anchors.front().toMap();
        Require(label.value("text").toString() == expected
                && label.value("foreground").toString() == "#ff8080"
                && label.value("background").toString() == "#ed20202c"
                && label.value("centerX").toInt() == 400 && label.value("bottomY").toInt() == 163,
            "talkbox text, color, or screen anchor differs");
    };

    const auto firstFrame = message(std::string_view("Mind the trap\0unused", 20));
    PacketView partial{};
    int consumed = 0;
    Require(!TryReadPacket(firstFrame.data(), 85, partial, consumed), "truncated talkbox framed");
    Dispatch(mode, firstFrame);
    sync();
    Require(state->anchors().empty() && world.m_skillList.empty(), "missing talkbox unit created a label or actor");

    Dispatch(mode, {0x1f, 0x01, 0xcd, 0xab, 0x34, 0x12, 1, 0, 0, 0, 10, 0, 20, 0, 153, 1});
    auto* unit = world.GetSkillByAID(aid);
    Require(unit && unit->m_job == 153 && unit->m_isVisible, "Talkie Box placement failed");
    unit->m_pos = {0, 0, 100}; // Center the real packet unit in the test projection.
    Dispatch(mode, firstFrame);
    const u32 firstDeadline = unit->m_chatTick;
    // A triggered Talkie Box sends the text before its used-trap look.
    Dispatch(mode, {0xd7, 1, 0xcd, 0xab, 0x34, 0x12, 0, 0x8c, 0, 0, 0});
    Require(unit->m_job == 140 && unit->m_chatTick == firstDeadline,
        "used-trap appearance reset the active talkbox");
    sync();
    expectLabel("Mind the trap");
    const QImage shot = view.grabWindow();
    int pinkPixels = 0;
    int darkPixels = 0;
    for (int y = 133; y < 163; ++y) {
        for (int x = 320; x < 480; ++x) {
            const auto pixel = shot.pixelColor(x, y);
            if (pixel.red() < 65 && pixel.green() < 65 && pixel.blue() < 80) ++darkPixels;
            if (pixel.red() > 225 && pixel.green() > 110 && pixel.green() < 160
                && pixel.blue() > 110 && pixel.blue() < 160) {
                ++pinkPixels;
            }
        }
    }
    Require(pinkPixels > 20 && darkPixels > 800 && shot.save(output + "/talkbox-present.png"), "talkbox text did not render");
    Dispatch(mode, message(""));
    Require(unit->GetChatBubbleText() == "Mind the trap" && unit->m_chatTick == firstDeadline,
        "an empty talkbox refreshed or cleared the active label");

    const std::string full(80, 'Q');
    const u32 before = timeGetTime();
    Dispatch(mode, message(full));
    const u32 after = timeGetTime();
    Require(unit->m_chatTick - before >= 5000 && unit->m_chatTick - after <= 5000
            && unit->HasActiveChatBubble(unit->m_chatTick - 1) && !unit->HasActiveChatBubble(unit->m_chatTick),
        "talkbox lifetime differs from five seconds");
    sync();
    expectLabel(QString::fromStdString(full));
    view.resize(320, 600);
    Frames(app, view);
    auto* label = Find(view.rootObject(), "hoverPlayerName");
    Require(label && label->property("lineCount").toInt() > 1
            && label->mapToScene(QPointF(0, 0)).x() >= 0
            && label->mapToScene(QPointF(label->width(), 0)).x() <= view.width()
            && label->mapToScene(QPointF(0, 0)).y() >= 0
            && view.grabWindow().save(output + "/talkbox-wrapped.png"),
        "full-length Talkie Box did not wrap inside a narrow viewport");
    view.resize(800, 600);
    unit->m_chatTick = GetTickCount() - 1;
    sync();
    Require(state->anchors().empty(), "expired talkbox remained visible");

    Dispatch(mode, firstFrame);
    sync();
    expectLabel("Mind the trap");
    Dispatch(mode, {0x20, 1, 0xcd, 0xab, 0x34, 0x12});
    Dispatch(mode, firstFrame);
    sync();
    Require(world.GetSkillByAID(aid) == nullptr && state->anchors().empty(),
        "late talkbox survived skill-unit removal");
    Require(warnings == 0, "talkbox renderer emitted QML warnings");
    view.hide();
    SkillPacketReplayAccess::SetCurrent(nullptr);
    mode.m_world = nullptr;
    mode.m_view = nullptr;
    std::cout << "PASS talkbox framing, source text, rendered label, expiry, and removal\n";
}
