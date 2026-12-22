void CheckCutinRender(QGuiApplication& app, const QString& output)
{
    Require(QDir::setCurrent(output), "cutin fixture working directory failed");
    Require(QFontDatabase::addApplicationFont(QString::fromUtf8(RO_PACKET_SOURCE_DIR) + "/third_party/fonts/NotoSans.ttf") >= 0,
        "cutin fixture font unavailable");
    QGuiApplication::setFont(QFont("Noto Sans"));
    constexpr const char* texture = "data/texture/\xc0\xaf\xc0\xfa\xc0\xce\xc5\xcd\xc6\xe4\xc0\xcc\xbd\xba/";
    const auto writeAsset = [texture](const std::string& name, const QByteArray& bytes) {
#if RO_PLATFORM_WINDOWS
        const QString path = QString::fromLocal8Bit((std::string(texture) + name).c_str());
        Require(QDir().mkpath(QFileInfo(path).path()), "cutin asset directory failed");
        QFile file(path);
        Require(file.open(QIODevice::WriteOnly) && file.write(bytes) == bytes.size(), "cutin asset write failed");
#else
        const std::filesystem::path path = std::string(texture) + name;
        std::filesystem::create_directories(path.parent_path());
        std::ofstream file(path, std::ios::binary);
        Require(static_cast<bool>(file.write(bytes.constData(), bytes.size())), "cutin asset write failed");
#endif
    };
    const auto bitmap = [](const QColor& color) {
        QImage image(112, 80, QImage::Format_RGB32);
        image.fill(color);
        QPainter painter(&image);
        painter.fillRect(0, 0, 16, 16, Qt::magenta);
        painter.fillRect(16, 0, 2, 8, QColor("#fe00fe"));
        painter.fillRect(16, 8, 1, 8, QColor("#650065"));
        painter.fillRect(16, 16, 1, 1, QColor("#da00da"));
        painter.fillRect(0, 16, 8, 1, QColor("#ab35a1"));
        painter.end();
        QByteArray bytes;
        QBuffer buffer(&bytes);
        Require(buffer.open(QIODevice::WriteOnly) && image.save(&buffer, "BMP"), "cutin BMP encode failed");
        return bytes;
    };
    const QColor first("#18aa52"), second("#d46313"), background("#181b20");
    writeAsset("Illust/packet_image.bmp", bitmap(first));
    writeAsset("cardbmp/packet_image.bmp", bitmap(second));
    const std::string fullWidth(64, 'r');
    writeAsset("Illust/" + fullWidth + ".bmp", "invalid bitmap");
    writeAsset("cardbmp/" + fullWidth + ".bmp", bitmap(second));
    const std::string firstEncoded = "legacy_\xb0\xa1";
    const std::string secondEncoded = "legacy_\xb0\xa2";
    writeAsset("Illust/" + firstEncoded + ".bmp", bitmap(first));
    writeAsset("Illust/" + secondEncoded + ".bmp", bitmap(second));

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
    Require(state != nullptr, "cutin Qt state missing");
    state->setUiScale(1.0);
    int missingAssetWarnings = 0;
    int unexpectedWarnings = 0;
    QQuickView view;
    view.setColor(background);
    view.setResizeMode(QQuickView::SizeRootObjectToView);
    view.resize(800, 600);
    view.rootContext()->setContextProperty("uiState", state);
    view.engine()->addImageProvider("openmidgard", new FixtureImages(false, CreateQtUiImageProvider()));
    QObject::connect(view.engine(), &QQmlEngine::warnings, [&](const QList<QQmlError>& warnings) {
        for (const auto& warning : warnings) {
            const QString message = warning.description();
            if (message.contains("Failed to get image from provider") && message.contains("/cutin")) {
                ++missingAssetWarnings;
            } else {
                ++unexpectedWarnings;
                std::cerr << message.toStdString() << '\n';
            }
        }
    });
    view.setSource(QUrl::fromLocalFile(QString::fromUtf8(RO_PACKET_SOURCE_DIR) + "/src/qtui/qml/GameOverlay.qml"));
    Require(view.status() != QQuickView::Error, "cutin overlay failed to load");
    view.show();
    Frames(app, view);

    auto* cutin = Find(view.rootObject(), "cutinWindow");
    auto* close = Find(view.rootObject(), "cutinCloseButton");
    Require(cutin && close, "cutin QML objects missing");
    const auto sync = [&] {
        Require(adapter.syncGameplay(mode, RenderBackendType::LegacyDirect3D7,
            RenderBackendType::LegacyDirect3D7, -1, -1), "cutin Qt state sync failed");
        Frames(app, view);
    };
    sync();
    const QImage bareOverlay = view.grabWindow();
    const auto packet = [&](std::string_view name, u8 type) {
        Require(name.size() <= 64, "cutin fixture name exceeds packet field");
        std::vector<u8> frame(67);
        frame[0] = 0xb3;
        frame[1] = 1;
        std::copy(name.begin(), name.end(), frame.begin() + 2);
        frame[66] = type;
        PacketView partial{};
        int consumed = 0;
        Require(!TryReadPacket(frame.data(), 66, partial, consumed), "truncated cutin framed as a complete packet");
        Dispatch(mode, frame);
        sync();
    };
    const auto verifyImage = [&](const QColor& color, int titleHeight, const char* file) {
        Require(cutin->isVisible() && cutin->width() == 112 && cutin->height() == 80 + titleHeight,
            "cutin intrinsic dimensions or visibility differ");
        const QImage shot = view.grabWindow();
        const auto origin = cutin->mapToScene({0, qreal(titleHeight)}).toPoint();
        Require(shot.pixelColor(origin + QPoint(55, 36)) == color, "cutin asset pixels differ");
        Require(shot.pixelColor(origin + QPoint(5, 5)) == bareOverlay.pixelColor(origin + QPoint(5, 5)),
            "cutin transparent key did not expose the underlying overlay");
        for (const QPoint edge : {QPoint(16,4), QPoint(16,12), QPoint(16,16)})
            Require(shot.pixelColor(origin + edge) == bareOverlay.pixelColor(origin + edge),
                "darkened cutin key survived at the silhouette");
        Require(shot.pixelColor(origin + QPoint(17,4)) == QColor("#fe00fe")
            && shot.pixelColor(origin + QPoint(4,16)) == QColor("#ab35a1"),
            "cutin key cleanup spread into the artwork");
        if (file) {
            Require(shot.save(output + "/" + file), "cutin screenshot save failed");
        }
    };
    const auto drag = [&](int localY) {
        const QPointF start = cutin->mapToScene(QPointF(36, localY));
        const qreal oldX = cutin->x();
        const qreal oldY = cutin->y();
        Mouse(app, view, start);
        const auto send = [&](QEvent::Type kind, QPointF point, Qt::MouseButton button, Qt::MouseButtons buttons) {
            QMouseEvent event(kind, point, view.mapToGlobal(point.toPoint()), button, buttons, Qt::NoModifier);
            QCoreApplication::sendEvent(&view, &event);
        };
        send(QEvent::MouseButtonPress, start, Qt::LeftButton, Qt::LeftButton);
        send(QEvent::MouseMove, start + QPointF(20, 20), Qt::NoButton, Qt::LeftButton);
        send(QEvent::MouseMove, start + QPointF(45, 38), Qt::NoButton, Qt::LeftButton);
        send(QEvent::MouseButtonRelease, start + QPointF(45, 38), Qt::LeftButton, Qt::NoButton);
        Frames(app, view);
        Require(cutin->x() > oldX && cutin->y() > oldY, "centered cutin could not be dragged");
    };

    for (u8 type = 0; type <= 4; ++type) {
        packet("packet_image", type);
        const int titleHeight = type == 3 ? 24 : 0;
        verifyImage(first, titleHeight, type == 3 ? "cutin-titled.png" : nullptr);
        const int expectedX = type == 0 ? 144 : (type == 2 ? 544 : 344);
        const int expectedY = type <= 2 ? 520 : (type == 3 ? 248 : 260);
        Require(cutin->x() == expectedX && cutin->y() == expectedY && close->isVisible() == (type >= 3),
            "cutin placement or close button differs");
    }

    drag(36);
    Click(app, view, close);
    sync();
    Require(!cutin->isVisible() && mode.m_showImageInfo.name.empty(), "closing the cutin left its image pending");
    packet(fullWidth, 3);
    Require(mode.m_showImageInfo.name == fullWidth + ".bmp", "cutin name was not bounded at byte 64");
    verifyImage(second, 24, "cutin-card-fallback.png");
    Require(cutin->x() == 344 && cutin->y() == 248, "replacement cutin kept the previous drag position");
    drag(12);
    const auto revision = state->cutinRevision();
    packet(fullWidth, 3);
    packet("unused", 5);
    packet("", 2);
    Require(state->cutinRevision() == revision && cutin->isVisible(),
        "identical, unsupported, or empty cutin unexpectedly replaced the active image");
    Click(app, view, close);
    sync();
    Require(!cutin->isVisible(), "the titled cutin did not close");

    packet(firstEncoded, 1);
    verifyImage(first, 0, nullptr);
    const auto encodedRevision = state->cutinRevision();
    packet(secondEncoded, 1);
    Require(state->cutinRevision() != encodedRevision, "different legacy filenames shared an image revision");
    verifyImage(second, 0, nullptr);

    packet("packet_image.bmp", 1);
    verifyImage(first, 0, nullptr);
    packet("missing_packet_cutin_asset", 2);
    Require(!cutin->isVisible(), "a missing replacement cutin left an old image visible");
    packet("packet_image", 2);
    verifyImage(first, 0, nullptr);
    packet("ignored_filename", 255);
    Require(!cutin->isVisible() && mode.m_showImageInfo.type == -1 && mode.m_showImageInfo.name.empty(),
        "cutin clear depended on the name or left old state");
    // A menu-only script may end without a say window or an explicit image clear.
    for (u8 type = 0; type <= 4; ++type) {
        packet("packet_image", type);
        Dispatch(mode, {0xb7,0,12,0,42,0,0,0,'A',':','B',0});
        sync();
        Require(cutin->isVisible(), "opening the NPC menu lost the portrait");
        Dispatch(mode, {0xb6,0,42,0,0,0});
        sync();
        Require(cutin->isVisible() == (type >= 3), "dialogue teardown left a portrait or closed a standalone image");
    }
    packet("packet_image", 0);
    Dispatch(mode, {0xb5,0,42,0,0,0});
    Dispatch(mode, {0xf2,0,0,0,100,0});
    sync();
    Require(!cutin->isVisible() && mode.m_showImageInfo.name.empty(), "storage handoff retained NPC portrait");
    g_windowMgr.RemoveAllWindows();
    Require(missingAssetWarnings == 1 && unexpectedWarnings == 0, "unexpected cutin render diagnostics");
    view.hide();
    SkillPacketReplayAccess::SetCurrent(nullptr);
    mode.m_world = nullptr;
    mode.m_view = nullptr;
    std::cout << "PASS cutin framing, provider, five placements, close, replacement, missing asset, and clear\n";
}
