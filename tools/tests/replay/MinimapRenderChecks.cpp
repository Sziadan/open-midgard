#include "gamemode/GameMode.h"
#include "gamemode/View.h"
#include "gamemode/GameModePacket.h"
#include "gamemode/LoginMode.h"
#include "gamemode/Mode.h"
#include "qtui/QtUiStateAdapter.h"
#include "ReplayPlatform.h"
#include "qtui/QtUiState.h"
#include "qtui/QtUiRuntime.h"
#include <memory>
#include "render/DC.h"
#include "render3d/RenderBackend.h"
#include "session/Session.h"
#include "ui/UIMinimapWnd.h"
#include "ui/UIOptionWnd.h"
#include "ui/UIMakeCharWnd.h"
#include "ui/UiScale.h"
#include "core/SettingsIni.h"
#include "ui/UIBasicInfoWnd.h"
#include <chrono>
#include "ui/UIInstanceWnd.h"
#include "ui/UISelectServerWnd.h"
#include "ui/UISelectCharWnd.h"
#include "ui/UIWaitWnd.h"
#include "ui/UIWindowMgr.h"
#include "ui/UISkillListWnd.h"
#include "ui/UISkillDescribeWnd.h"
#include "skill/Skill.h"
#include "core/Globals.h"
#include "ui/NpcDialogColoredText.h"
#include "ui/SkillTreeModel.h"
#include "world/World.h"
#include <QGuiApplication>
#include <QQuickView>
#include <QPointer>
#include <QScopedValueRollback>
#include <QQuickItem>
#include <QQuickImageProvider>
#include <QQmlContext>
#include <QQmlEngine>
#include <QQmlError>
#include <QDir>
#include <QFile>
#include <QImage>
#include <QFontDatabase>
#include <QFont>
#include <QPainter>
#include <QJsonDocument>
#include <QJsonArray>
#include <QJsonObject>
#include <QThread>
#include <algorithm>
#include <cstdio>
#include <cstring>
#include <iostream>
#include <stdexcept>

struct SkillPacketReplayAccess {
    static void SetCurrent(CGameMode* mode) {
        g_modeMgr.m_curMode = mode;
        g_modeMgr.m_curModeType = mode ? 1 : 0;
    }
    static void SetLogin(CLoginMode* mode) {
        g_modeMgr.m_curMode = mode;
        g_modeMgr.m_curModeType = 0;
    }
};

struct LoginModeReplayAccess : CLoginMode {
    void EnableCharacterClicks() { m_isConnected = true; }
    int PendingCreationSlot() const {
        return m_nextSubMode == LoginSubMode_MakeChar ? m_selectedCharSlot : -1;
    }

    void ApplyCharacterList(const std::vector<u8>& packet) {
        OnAcceptChar(packet);
        ShowCharacterSelection();
    }

    void ApplyCharacterCreation(const std::vector<u8>& packet, int slot) {
        m_selectedCharSlot = slot;
        OnAcceptMakeChar(packet);
        ShowCharacterSelection();
    }

    void ApplyCharacterDeletionReply(u32 gid, int slot) {
        m_subMode = LoginSubMode_DeleteChar;
        m_pendingDeleteCharGid = gid;
        m_pendingDeleteCharSlot = slot;
        OnAcceptDeleteChar({0x6f, 0});
        ShowCharacterSelection();
    }

    void ApplyScheduledDeletionReply(u16 opcode, u32 gid, const std::vector<u8>& packet) {
        m_characterRequest = CharacterRequest::ScheduledDelete;
        m_pendingScheduledDeleteGid = gid;
        m_pendingScheduledDeleteReply = opcode;
        HandleScheduledDeletionReply(opcode, packet);
    }

private:
    void ShowCharacterSelection() {
        if (m_nextSubMode == LoginSubMode_CharSelect) {
            m_subMode = m_nextSubMode;
            m_nextSubMode = -1;
            OnChangeState(m_subMode);
        }
    }
};

namespace {
void Require(bool condition, const char* message) {
    if (!condition) throw std::runtime_error(message);
}

class MinimapImages final : public QQuickImageProvider {
public:
    int requests = 0;
    int glyphRequests = 0;
    explicit MinimapImages(UIRoMapWnd& map) : QQuickImageProvider(Image), map_(map) {}
    QImage requestImage(const QString& id, QSize* size, const QSize&) override {
        QImage result;
        if (id.startsWith("glyph/")) {
            result = glyphs_->requestImage(id, size, {});
            const int strokeX = id.startsWith("glyph/left/") ? 12 : id.startsWith("glyph/right/") ? 20 : 16;
            Require(result.size() == QSize(32, 32) && result.pixelColor(strokeX, 16).alpha() > 0,
                "skill glyph missing or transparent");
            ++glyphRequests;
        } else if (id.startsWith("minimap")) {
            ++requests;
            Require(map_.BuildQtMinimapImage(&result), "production Qt minimap image failed");
        } else { result = QImage(1, 1, QImage::Format_ARGB32); result.fill(Qt::transparent); }
        if (size) *size = result.size();
        return result;
    }
private:
    UIRoMapWnd& map_;
    std::unique_ptr<QQuickImageProvider> glyphs_{CreateQtUiImageProvider()};
};

std::vector<u8> MemberRecord(bool offline, const char* map = "pk14_fixture.gat") {
    std::vector<u8> bytes(81, 0);
    bytes[0] = 0xe9; bytes[1] = 1; bytes[2] = 42; bytes[6] = 1;
    bytes[14] = offline ? 1 : 0;
    std::memcpy(bytes.data() + 15, "Render party", 12);
    std::memcpy(bytes.data() + 39, "Marker peer", 11);
    std::memcpy(bytes.data() + 63, map, (std::min)(std::strlen(map), size_t(16)));
    return bytes;
}

std::vector<u8> RosterRecord() {
    std::vector<u8> bytes(74, 0);
    bytes[0] = 0xfb; bytes[2] = 74;
    std::memcpy(bytes.data() + 4, "Render party", 12);
    bytes[28] = 42;
    std::memcpy(bytes.data() + 32, "Marker peer", 11);
    std::memcpy(bytes.data() + 56, "pk14_fixture.gat", 16);
    bytes[72] = 1;
    return bytes;
}

std::vector<u8> PositionRecord(u16 x, u16 y) {
    return {7,1,42,0,0,0,u8(x),u8(x>>8),u8(y),u8(y>>8)};
}

std::vector<u8> CompassRecord(u32 type, u32 x, u32 y, u8 id, u32 color) {
    std::vector<u8> bytes(23, 0);
    bytes[0] = 0x44; bytes[1] = 0x01;
    const auto put32 = [&bytes](size_t offset, u32 value) {
        for (int i = 0; i < 4; ++i) bytes[offset + size_t(i)] = u8(value >> (i * 8));
    };
    put32(6, type); put32(10, x); put32(14, y);
    bytes[18] = id;
    put32(19, color);
    return bytes;
}

void Dispatch(CGameMode& mode, const std::vector<u8>& bytes) {
    PacketView packet{}; int consumed = 0;
    Require(TryReadPacket(bytes.data(), int(bytes.size()), packet, consumed), "render fixture did not frame");
    Require(consumed == int(bytes.size()), "render fixture left bytes unframed");
    Require(GetProductionGameModePacketRouter().Dispatch(mode, packet), "render fixture missed production router");
}

QImage NativeImage(UIRoMapWnd& map) {
    map.OnProcess();
    ArgbDibSurface surface;
    Require(surface.EnsureSize(map.m_w, map.m_h), "native DIB allocation failed");
    std::fill_n(surface.GetPixels(), map.m_w * map.m_h, 0xff181b20u);
    map.DrawToHdc(surface.GetDC(), 0, 0);
    return QImage(reinterpret_cast<const uchar*>(surface.GetPixels()), map.m_w, map.m_h,
        map.m_w * 4, QImage::Format_RGB32).copy();
}

QImage QtImage(QGuiApplication& app, QQuickView& view) {
    view.requestUpdate();
    for (int i=0; i<6; ++i) { app.processEvents(); QThread::msleep(20); }
    QImage image = view.grabWindow();
    Require(!image.isNull(), "Qt QQuickView grab failed");
    return image.convertToFormat(QImage::Format_RGB32);
}

void SaveImage(const QImage& image, const QString& path) {
    Require(image.save(path), "render PNG save failed");
}

bool IsRgb(const QImage& image, int x, int y, QRgb rgb) {
    return (image.pixel(x,y) & 0x00ffffffu) == (rgb & 0x00ffffffu);
}

void RequireCompassCross(const QImage& image, int x, int y, QRgb color, const char* message) {
    for (int dx = -4; dx < 4; ++dx) Require(IsRgb(image, x + dx, y, color), message);
    for (int dy = -4; dy < 4; ++dy) Require(IsRgb(image, x, y + dy, color), message);
}
}

int main(int argc, char** argv) {
    std::cerr << "minimap-render: main\n";
    qputenv("QT_QUICK_BACKEND", "software");
    qputenv("QT_QPA_PLATFORM", "offscreen");
    // The app deploys qwindows only; this test needs the matching kit's offscreen plugin.
    if (qEnvironmentVariableIsEmpty("QT_QPA_PLATFORM_PLUGIN_PATH"))
        qputenv("QT_QPA_PLATFORM_PLUGIN_PATH", RO_PACKET_QT_PLATFORM_PLUGINS);
    QGuiApplication app(argc,argv);
    std::cerr << "minimap-render: Qt application ready\n";
    try {
        const QString fontPath = QString::fromUtf8(RO_PACKET_SOURCE_DIR)+"/third_party/fonts/NotoSans.ttf";
        Require(QFontDatabase::addApplicationFont(fontPath)>=0,"bundled UI font did not load");
        QGuiApplication::setFont(QFont("Noto Sans"));
        const QString output = QDir::cleanPath(argc>1 ? QString::fromLocal8Bit(argv[1]) : QDir::currentPath()+"/minimap-renders");
        Require(QDir().mkpath(output), "render output directory failed");
        Require(QDir::setCurrent(output), "render fixture working directory failed");
        Require(QDir().mkpath("data"), "skill fixture directory failed");
        const auto writeTable = [](const QString& path, const QByteArray& contents) {
            QFile table(path);
            Require(table.open(QIODevice::WriteOnly) && table.write(contents) == contents.size(),
                "skill fixture write failed");
        };
        writeTable("data/idnum2itemdisplaynametable.txt", "501#Red_Potion#\r\n");
        writeTable("data/skillnametable.txt", "GD_LEADERSHIP#Great_Leadership#\r\n");
        writeTable("data/skilldesctable.txt",
            "SG_DEVIL#\r\nShadow Skill Form: ^777777Passive^000000\r\nDescription: Test\r\n#\r\n"
            "GD_LEADERSHIP#\r\nSkill Form: ^000099Passive^000000\r\n#\r\n");
        CSkillMgr fixtureSkills;
        Require(fixtureSkills.EnsureLoaded(), "skill fixture load failed");
        const auto* shadow = fixtureSkills.GetSkillMetadata(441);
        const auto* leadership = fixtureSkills.GetSkillMetadata(10006);
        Require(shadow && shadow->displayName == "Shadow" && shadow->descriptionLines.size() == 2
            && shadow->descriptionLines.front() == "Skill Form: ^777777Passive^000000"
            && leadership && leadership->displayName == "Great Leadership"
            && leadership->descriptionLines.size() == 1
            && leadership->descriptionLines.front() == "Skill Form: ^000099Passive^000000",
            "first-line skill details missing");
        QImage bitmap(64,64,QImage::Format_RGB32); bitmap.fill(QColor("#324d65"));
        Require(bitmap.save("pk14_fixture.bmp"), "synthetic minimap BMP save failed");
        QImage bossBitmap(11, 11, QImage::Format_RGB32);
        bossBitmap.fill(QColor("#f04731"));
        Require(bossBitmap.save("bossmonster.bmp"), "synthetic boss marker BMP save failed");
        std::cerr << "minimap-render: bitmap ready\n";

        CWorld world;
        world.m_rootNode.m_attrArea = {0,0,100,100};
        CGameMode mode;
        mode.m_world = &world;
        std::snprintf(mode.m_minimapBmpName,sizeof(mode.m_minimapBmpName),"pk14_fixture.bmp");
        SkillPacketReplayAccess::SetCurrent(&mode);
        g_session.m_aid = 1;
        std::snprintf(g_session.m_curMap,sizeof(g_session.m_curMap),"pk14_fixture");
        g_session.SetPlayerPosDir(50,50,0);
        g_session.ClearParty();
        g_windowMgr.m_miniMapZoomFactor = 1.0f;
        g_windowMgr.m_isDrawCompass = 0;
        UIRoMapWnd map;
        map.Move(0,0);
        g_windowMgr.m_roMapWnd = &map;
        map.SetShow(1);
        Require(map.HasLoadedMinimap() && map.m_show, "synthetic minimap did not load");
        std::cerr << "minimap-render: native window ready\n";
        RegisterDefaultGameModePacketHandlers(GetProductionGameModePacketRouter());
        QtUiStateAdapter adapter;
        auto* state = qobject_cast<QtUiState*>(adapter.stateObject());
        Require(state != nullptr, "adapter has no real QtUiState");
        state->setLoadingVisible(false);
        state->setUiScale(1.0);
        QQuickView view;
        view.setColor(QColor("#181b20"));
        view.resize(map.m_w,map.m_h);
        view.setResizeMode(QQuickView::SizeRootObjectToView);
        view.rootContext()->setContextProperty("uiState",adapter.stateObject());
        auto* images = new MinimapImages(map);
        view.engine()->addImageProvider("openmidgard", images);
        int qmlErrors = 0;
        QObject::connect(view.engine(),&QQmlEngine::warnings,[&](const QList<QQmlError>& errors) {
            qmlErrors += int(errors.size());
            for (const auto& error:errors) std::cerr << error.toString().toStdString() << '\n';
        });
        view.setSource(QUrl::fromLocalFile(QString::fromUtf8(RO_PACKET_SOURCE_DIR)+"/src/qtui/qml/GameOverlay.qml"));
        Require(view.status()!=QQuickView::Error,"production GameOverlay QML did not load");
        view.resize(240,180);
        view.show();
        {
            // Stock September Sakexe sends only an on/off flag. The optional
            // server extension supplies the real duration in the 25-byte form.
            Dispatch(mode, {0x96, 1, 12, 0, 1, 0, 0, 0, 1});
            const auto timedBuff = [&](u32 duration) {
                std::vector<u8> packet{0x3f, 4, 12, 0, 1, 0, 0, 0, 1};
                packet.resize(25);
                for (int i = 0; i < 4; ++i) packet[9 + i] = static_cast<u8>(duration >> (8 * i));
                Dispatch(mode, packet);
            };
            const auto syncBuff = [&](int x, int y) {
                Require(adapter.syncGameplay(mode, RenderBackendType::LegacyDirect3D7,
                    RenderBackendType::LegacyDirect3D7, x, y), "buff sync failed");
                QtImage(app, view);
                auto* group = view.rootObject()->findChild<QQuickItem*>("statusIconGroup");
                Require(group && group->isVisible() && state->statusIcons().size() == 1, "buff group is hidden");
                return state->statusIcons().front().toMap();
            };
            const auto first = syncBuff(0, 0);
            auto* group = view.rootObject()->findChild<QQuickItem*>("statusIconGroup");
            QPointer<QQuickItem> delegate;
            for (auto* item : group->childItems())
                if (item->objectName() == "statusIcon12") delegate = item;
            Require(!delegate.isNull(), "buff delegate missing");
            const int x = first.value("x").toInt(), y = first.value("y").toInt();
            map.Move(60, 35);
            Require(syncBuff(0, 0) == first, "moving the map moved a buff");
            map.SetShow(0);
            const auto hidden = syncBuff(x + 5, y + 5);
            Require(hidden.value("hovered").toBool() && hidden.value("x") == first.value("x")
                && hidden.value("y") == first.value("y"), "hiding the map broke buff placement or hover");
            {
                CView camera;
                auto* previous = mode.m_view;
                mode.m_view = &camera;
                const auto checkHover = [&](const QString& line) {
                    const auto icon = syncBuff(x + 5, y + 5);
                    const auto expected = icon.value("name").toString() + "\n" + line;
                    for (const auto& anchor : state->anchors())
                        if (anchor.toMap().value("text").toString() == expected) return;
                    Require(false, "buff tooltip missing or stale");
                };
                checkHover("Active");
                timedBuff(9999);
                checkHover("Active");
                timedBuff(90000);
                checkHover("Time left: 1:30");
                timedBuff(3661000);
                checkHover("Time left: 1:01:01");
                mode.m_view = previous;
            }
            timedBuff(30000);
            const auto timed = syncBuff(0, 0);
            Require(delegate && delegate->parentItem() == group &&
                delegate->property("modelData").toMap() == timed && timed.value("timed").toBool() &&
                !timed.value("hovered").toBool() && timed.value("remainingMs").toInt() > 0,
                "buff timer or hover update replaced the delegate or left stale data");
            {
                auto row = timed;
                row["x"] = 20;
                row["y"] = 20;
                row["size"] = 64;
                const auto capture = [&](int ms) {
                    row["remainingMs"] = ms;
                    state->setStatusIcons({row});
                    return QtImage(app, view);
                };
                const auto clear = capture(60000);
                const QPoint corners[] = {{72,32}, {72,72}, {32,72}, {32,32}};
                for (int quarters = 1; quarters <= 4; ++quarters) {
                    const auto frame = capture((4 - quarters) * 15000);
                    for (int i = 0; i < 4; ++i) {
                        const auto before = clear.pixelColor(corners[i]);
                        const auto after = frame.pixelColor(corners[i]);
                        Require(i < quarters ? after.red() > before.red() && after.blue() < before.blue()
                                             : after == before, "buff countdown did not fill clockwise from noon");
                    }
                }
                const auto refreshed = capture(90000);
                for (auto point : corners)
                    Require(refreshed.pixel(point) == clear.pixel(point), "refreshed buff retained countdown");
            }
            {
                UIOptionWnd options;
                options.SetShow(1);
                UIOptionWnd::DisplayData display;
                Require(options.GetDisplayDataForQt(&display) && display.sliders.size() == 2 &&
                    display.sliders[1].label == "Buff icons", "missing independent buff slider");
                const int ui = GetConfiguredUiScalePercent();
                const int oldBuff = GetConfiguredBuffScalePercent();
                const auto slider = display.sliders[1];
                const int newBuff = oldBuff == 50 ? 200 : 50;
                const int end = slider.x + (newBuff == 50 ? 1 : slider.width - 1);
                options.OnLBtnDown(slider.x + slider.width / 2, slider.y + 2);
                options.OnMouseMove(end, slider.y + 2);
                options.OnLBtnUp(end, slider.y + 2);
                Require(options.GetDisplayDataForQt(&display) && display.applyButton.visible &&
                    display.sliders[1].value == newBuff && GetConfiguredBuffScalePercent() == oldBuff,
                    "buff slider did not stage its change");
                options.OnLBtnDown(display.applyButton.x + 2, display.applyButton.y + 2);
                Require(GetConfiguredUiScalePercent() == ui && GetConfiguredBuffScalePercent() == newBuff &&
                    LoadSettingsIniInt("OptionWnd", "BuffIconScalePercent", -1) == newBuff,
                    "buff-only Apply changed UI scale or failed to save");
                for (int scale : {50, 100, 125, 150, 200}) {
                    SetRuntimeUiScalePercent(scale);
                    const auto icon = syncBuff(0, 0);
                    const int size = icon.value("size").toInt();
                    const int right = icon.value("x").toInt() + size;
                    const int mid = icon.value("y").toInt() + size / 2;
                    const int rawRight = (right * scale + 99) / 100;
                    const int rawMid = UiScaleLogicalToRawCoordinate(mid);
                    Require(std::abs(size * scale - 56 * newBuff) <= scale / 2 &&
                        syncBuff(rawRight - 1, rawMid).value("hovered").toBool() &&
                        !syncBuff(rawRight, rawMid).value("hovered").toBool(), "buff size or hover changed with UI scale");
                }
                SetRuntimeUiScalePercent(ui);
                SaveConfiguredBuffScalePercent(oldBuff);
                std::cerr << "minimap-render: independent buff scaling passed\n";
            }
            Dispatch(mode, {0x96, 1, 12, 0, 1, 0, 0, 0, 0});
            Require(!g_session.IsStatusIconActive(12), "early removal left a timed buff active");
            map.Move(0, 0);
            map.SetShow(1);
            adapter.syncGameplay(mode, RenderBackendType::LegacyDirect3D7, RenderBackendType::LegacyDirect3D7, 0, 0);
        }
        std::vector<u8> reservation(65, 0);
        reservation[0] = 0xcb; reservation[1] = 2; reservation[63] = 7;
        std::memcpy(reservation.data() + 2, "Fixture Dungeon", 15);
        Dispatch(mode, reservation);
        auto* instance = g_windowMgr.m_instanceWnd;
        Require(instance && instance->m_show, "reservation did not open the instance window");
        instance->Move(0, 0);
        adapter.syncChat();
        auto* instanceItem = view.rootObject()->findChild<QQuickItem*>("memorialDungeonWindow");
        Require(instanceItem && instanceItem->isVisible() && instanceItem->width() == 200
            && instanceItem->height() == 150, "Qt instance window did not use the managed geometry");
        const auto model = state->chatWindowUi().value("instance").toMap();
        Require(model.value("status").toString() == "Fixture Dungeon in Standby"
            && model.value("details").toList().front().toString().contains('7'),
            "Qt instance model omitted the reservation");
        const auto hasVisibleText = [&](const QString& text) {
            const auto visit = [&](const auto& self, QQuickItem* item) -> bool {
                if (item->isVisible() && item->property("text").toString().contains(text)) return true;
                for (auto* child : item->childItems()) if (self(self, child)) return true;
                return false;
            };
            return visit(visit, instanceItem);
        };
        Dispatch(mode, {0xcc, 2, 3, 0});
        adapter.syncChat();
        auto waitingImage = QtImage(app, view);
        Require(hasVisibleText("Fixture Dungeon in Standby") && hasVisibleText("Priority: 3"),
            "Qt instance labels did not display the updated queue position");
        SaveImage(waitingImage, output + "/instance-waiting.qt.png");
#if RO_PLATFORM_WINDOWS
        ArgbDibSurface instanceSurface;
        Require(instanceSurface.EnsureSize(200, 150), "instance DIB allocation failed");
        instance->DrawToHdc(instanceSurface.GetDC());
        Require((instanceSurface.GetPixels()[120 * 200 + 190] & 0xffffffu) == 0xffffffu,
            "native instance window did not draw its body");
#endif
        Dispatch(mode, {0xcc, 2, 0xff, 0xff});
        adapter.syncChat();
        Require(!instanceItem->isVisible() && !g_windowMgr.m_instanceWnd,
            "queue cancellation did not remove the native and Qt windows");

        std::vector<u8> timed(71, 0);
        timed[0] = 0xcd; timed[1] = 2;
        std::memcpy(timed.data() + 2, "Fixture Dungeon", 15);
        timed[63] = timed[67] = 1; // An elapsed absolute deadline still displays zero until the server changes state.
        Dispatch(mode, timed);
        instance = g_windowMgr.m_instanceWnd;
        Require(instance != nullptr, "ready status left the instance window closed");
        instance->Move(0, 0);
        adapter.syncChat();
        auto readyImage = QtImage(app, view);
        Require(hasVisibleText("Fixture Dungeon Available") && hasVisibleText("0:00:00"),
            "Qt instance labels omitted the ready phase or elapsed entry countdown");
        SaveImage(readyImage, output + "/instance-ready.qt.png");

        Dispatch(mode, {0xce, 2, 0, 0, 0, 0, 0, 0, 0, 0});
        adapter.syncChat();
        auto activeImage = QtImage(app, view);
        Require(hasVisibleText("Fixture Dungeon in Progress") && hasVisibleText("0:00:00"),
            "Qt instance labels omitted the active phase or elapsed lifetime countdown");
        SaveImage(activeImage, output + "/instance-active.qt.png");
        instance->OnLBtnDown(instance->m_x + 190, instance->m_y + 5);
        instance->OnLBtnUp(instance->m_x + 190, instance->m_y + 5);
        Dispatch(mode, {0xce, 2, 0, 0, 0, 0, 0, 0, 0, 0});
        adapter.syncChat();
        Require(!instanceItem->isVisible(), "an active refresh reopened a hidden Qt instance window");
        Require(g_windowMgr.OnQtKeyDown('B', true, false, false), "Alt+B did not toggle the instance window");
        adapter.syncChat();
        Require(instanceItem->isVisible(), "Qt instance window stayed hidden after Alt+B");
        const auto noticeCount = g_windowMgr.GetChatEvents().size();
        Dispatch(mode, {0xce, 2, 1, 0, 0, 0, 0, 0, 0, 0});
        Dispatch(mode, {0xce, 2, 0, 0, 0, 0, 1, 0, 0, 0});
        adapter.syncChat();
        const auto& events = g_windowMgr.GetChatEvents();
        Require(!g_windowMgr.m_instanceWnd && !instanceItem->isVisible() && events.size() == noticeCount + 1
            && events.back().color == 0x00ffff64u && events.back().source.route == ro::chat::NoticeRoute::Normal,
            "instance expiry did not publish the notice or a late timer reopened the window");
        view.resize(map.m_w, map.m_h);
        std::cerr << "minimap-render: QML ready\n";
        if (qEnvironmentVariableIsSet("RO_PROFILE_HUD")) {
            const auto measure = [&](const char* label, auto step) {
                constexpr int iterations = 240;
                step(0);
                QtImage(app, view);
                const auto requests = images->requests;
                const auto start = std::chrono::steady_clock::now();
                for (int i = 1; i <= iterations; ++i) step(i);
                const auto elapsed = std::chrono::steady_clock::now() - start;
                QtImage(app, view);
                std::cout << "[HUD] " << label << " us="
                    << std::chrono::duration<double, std::micro>(elapsed).count() / iterations
                    << " imageRequests=" << images->requests - requests << std::endl;
            };
            measure("map-idle", [&](int) { adapter.syncMinimap(); });
            Dispatch(mode, MemberRecord(false));
            measure("party-motion", [&](int i) {
                g_session.SetPartyMemberPosition(42, 30 + i % 30, 45);
                adapter.syncMinimap();
            });
            measure("player-motion", [&](int i) {
                g_session.SetPlayerPosDir(30 + i % 30, 50, i % 8);
                adapter.syncMinimap();
            });
            g_windowMgr.m_miniMapZoomFactor = 2.0f;
            measure("zoom-motion", [&](int i) {
                g_session.SetPlayerPosDir(30 + i % 30, 50, i % 8);
                adapter.syncMinimap();
            });
            map.SetShow(0);
            // Keep the isolated replay from timing repeated failed Lua file
            // searches. The live client normally has a loaded job-name table.
            Require(QDir().mkpath("lua files/datainfo"), "could not create profile fixture directory");
            QFile jobs("lua files/datainfo/jobname.lub");
            if (!jobs.exists()) {
                Require(jobs.open(QIODevice::WriteOnly | QIODevice::NewOnly), "profile job table unavailable");
                jobs.write("JobNameTable = {[0]='Novice'}");
                jobs.close();
            }
            const auto sync = [&](int) {
                adapter.syncGameplay(mode, RenderBackendType::LegacyDirect3D7,
                    RenderBackendType::LegacyDirect3D7, -1, -1);
            };
            measure("gameplay-control", sync);
            auto* basic = static_cast<UIBasicInfoWnd*>(g_windowMgr.MakeWindow(UIWindowMgr::WID_BASICINFOWND));
            Require(basic, "Basic Info could not open");
            for (const bool mini : {false, true}) {
                if (basic->IsMiniMode() != mini) basic->OnLBtnDblClk(basic->m_x + 2, basic->m_y + 2);
                Require(basic->IsMiniMode() == mini, "Basic Info mode did not switch");
                measure(mini ? "gameplay-compact" : "gameplay-full", sync);
            }
            g_windowMgr.DeleteWindow(basic);
            view.hide();
            g_windowMgr.m_roMapWnd = nullptr;
            SkillPacketReplayAccess::SetCurrent(nullptr);
            mode.m_world = nullptr;
            return qmlErrors ? 1 : 0;
        }
        {
            auto* basic = static_cast<UIBasicInfoWnd*>(g_windowMgr.MakeWindow(UIWindowMgr::WID_BASICINFOWND));
            Require(basic, "Basic Info fixture did not open");
            const auto update = [&] {
                Require(adapter.syncGameplay(mode, RenderBackendType::LegacyDirect3D7,
                    RenderBackendType::LegacyDirect3D7, -1, -1), "Basic Info sync failed");
            };
            const auto weight = g_session.m_weight;
            g_session.m_weight = 10;
            int updates = 0;
            const auto connection = QObject::connect(state, &QtUiState::basicInfoDataChanged, [&] { ++updates; });
            for (const bool mini : {false, true}) {
                if (basic->IsMiniMode() != mini) basic->OnLBtnDblClk(basic->m_x + 2, basic->m_y + 2);
                update();
                const int before = updates;
                update();
                Require(state->basicInfoMini() == mini && before == updates, "unchanged Basic Info republished");
                g_session.m_weight = mini ? 30 : 20;
                update();
                Require(updates == before + 1 && state->basicInfoData().value("weight").toInt() == g_session.m_weight,
                    "Basic Info retained stale weight");
                basic->SetShow(0);
                update();
                Require(state->basicInfoData().isEmpty(), "hidden Basic Info retained rows");
                basic->SetShow(1);
                update();
                Require(!state->basicInfoData().isEmpty(), "reshown Basic Info lost rows");
            }
            QObject::disconnect(connection);
            g_session.m_weight = weight;
            g_windowMgr.DeleteWindow(basic);
            update();
        }
        QJsonArray cases;
        cases.push_back(QJsonObject{{"case","instance queue ready active and terminal presentation"},{"outcome","PASS"}});
        std::vector<QImage> nativeContacts, qtContacts;
        std::vector<QString> caseNames;
        QImage lastNative, lastQt;
        constexpr QRgb partyRgb = 0x000a31b8u; // First source roster accent, packed RRGGBB.
        auto capture = [&](const char* name, int x, int y, bool visible,
                           int expectedCount = -1, QRgb nativeColor = 0x000a31b8u, QRgb qtColor = 0x000a31b8u) {
            adapter.syncMinimap();
            Require(state->minimapVisible(),"production adapter suppressed synthetic loaded minimap");
            const auto model = state->minimapData().value("markers").toList();
            Require(model.size() == (expectedCount < 0 ? int(visible) : expectedCount),"production adapter marker count differs from boundary");
            QImage native;
#if RO_PLATFORM_WINDOWS
            native = NativeImage(map);
#endif
            QImage qt = QtImage(app,view);
            const QString base = QString::fromLatin1(name);
            if (!native.isNull()) SaveImage(native,output+"/"+base+"-native.png");
            SaveImage(qt,output+"/"+base+"-qt.png");
            QJsonObject row{{"case",base},{"expected_visible",visible},{"x",x},{"y",y},
                {"qt_rgb",QColor(qt.pixel(x,y)).name()}};
            if (!native.isNull()) row.insert("native_rgb", QColor(native.pixel(x,y)).name());
            cases.push_back(row);
            std::cout << QJsonDocument(row).toJson(QJsonDocument::Compact).toStdString() << '\n';
            if (!native.isNull()) Require(IsRgb(native,x,y,visible ? nativeColor : 0x00324d65u),"native dot/background pixels differ from expected boundary/color");
            Require(IsRgb(qt,x,y,visible ? qtColor : 0x00324d65u),"Qt dot/background pixels differ from expected boundary/color");
            nativeContacts.push_back(native); qtContacts.push_back(qt); caseNames.push_back(base);
            lastNative = native; lastQt = qt;
        };

        Dispatch(mode,MemberRecord(false));
        Dispatch(mode,PositionRecord(25,35));
        Require(g_session.FindPartyMemberByAid(42)->color == 0xff0a31b8u,"unexpected source roster accent");
        capture("online",51,126,true);
        Dispatch(mode,RosterRecord());
        capture("stationary-roster",51,126,true);
        const auto initialRequests = images->requests;
        int markerUpdates = 0;
        const auto markerConnection = QObject::connect(state, &QtUiState::minimapMarkersChanged,
            [&] { ++markerUpdates; });
        Dispatch(mode,PositionRecord(75,65));
        capture("online-movement",133,77,true);
        Require(markerUpdates == 1 && images->requests == initialRequests,
            "moving a party dot missed an update or reloaded the minimap background");
        g_session.SetPlayerPosDir(55, 55, 3);
        adapter.syncMinimap();
        Require(markerUpdates == 1 && state->minimapData().value("coordsText").toString().contains("55"),
            "player movement rebuilt stationary markers or lost coordinates");
        QObject::disconnect(markerConnection);
        g_session.SetPlayerPosDir(50, 50, 0);
        g_windowMgr.m_miniMapZoomFactor = 2.0f;
        adapter.syncMinimap();
        QtImage(app, view);
        Require(images->requests > initialRequests, "zoom did not refresh the map background");
        {
            C3dAttr attr;
            attr.m_width = attr.m_height = 100;
            attr.m_zoom = 5;
            CPlayer player;
            player.m_pos.x = -47.5f;
            player.m_pos.z = 52.5f;
            world.m_player = &player;
            world.m_attr = &attr;
            g_session.SetPlayerPosDir(90, 90, 0);
            adapter.syncMinimap();
            const auto zoomed = state->minimapData();
            Require(zoomed.value("coordsText").toString() == "X : 40    Y : 60",
                "walking coordinates jumped to the destination");
            g_session.SetPlayerPosDir(10, 10, 0);
            adapter.syncMinimap();
            Require(state->minimapData() == zoomed, "retargeting shifted the zoomed minimap");
            player.m_pos.x += 10;
            adapter.syncMinimap();
            Require(state->minimapData().value("imageRevision") != zoomed.value("imageRevision"),
                "zoomed minimap did not follow the walking player");

            g_windowMgr.m_miniMapZoomFactor = 1.0f;
            adapter.syncMinimap();
            const auto full = state->minimapData();
            g_session.SetPlayerPosDir(80, 80, 0);
            adapter.syncMinimap();
            Require(state->minimapData() == full, "retargeting moved the player arrow");
            player.m_pos.x += 10;
            adapter.syncMinimap();
            Require(state->minimapData().value("playerX").toInt() > full.value("playerX").toInt()
                && state->minimapData().value("imageRevision") == full.value("imageRevision"),
                "walking should move the arrow and reuse the full map");
            world.m_player = nullptr;
            world.m_attr = nullptr;
            g_session.SetPlayerPosDir(50, 50, 0);
        }
        g_windowMgr.m_miniMapZoomFactor = 1.0f;
        adapter.syncMinimap();
        Require((lastNative.isNull() || IsRgb(lastNative,51,126,0x00324d65u)) && IsRgb(lastQt,51,126,0x00324d65u),
            "movement left a stale dot at the prior position");
        Dispatch(mode,PositionRecord(25,35));
        capture("moved-back",51,126,true);
        Require((lastNative.isNull() || IsRgb(lastNative,133,77,0x00324d65u)) && IsRgb(lastQt,133,77,0x00324d65u),
            "movement back left a stale dot at the second position");
        Dispatch(mode,MemberRecord(true));
        capture("offline",51,126,false);
        Dispatch(mode,MemberRecord(false));
        capture("online-without-position",51,126,false);
        Dispatch(mode,PositionRecord(75,65));
        capture("fresh-position",133,77,true);
        Dispatch(mode,PositionRecord(0xffff,0xffff));
        capture("sentinel-removal",133,77,false);
        Dispatch(mode,PositionRecord(25,35));
        std::vector<u8> emptyRoster(28,0); emptyRoster[0]=0xfb; emptyRoster[2]=28;
        Dispatch(mode,emptyRoster);
        Require(g_session.GetNumParty()==0,"empty full roster retained its former member");
        capture("roster-loss",51,126,false);
        Dispatch(mode,MemberRecord(false));
        Dispatch(mode,PositionRecord(25,35));
        Dispatch(mode,MemberRecord(false,"payon.gat"));
        capture("other-map",51,126,false);
        Dispatch(mode,PositionRecord(25,35));
        capture("other-map-position-rejected",51,126,false);
        Dispatch(mode,MemberRecord(false));
        Dispatch(mode,PositionRecord(25,35));
        mode.m_guildPosList[77].x = 25;
        mode.m_guildPosList[77].y = 35;
        mode.m_guildPosList[77].color = 0x0080ff80u;
        capture("guild-over-party",51,126,true,2,0x0080ff80u,0x0080ff80u);
        g_session.SetPlayerPosDir(25,35,0);
        capture("player-over-guild-and-party",51,126,true,2,0x00f5e07eu,0x00ffffffu);
        mode.m_guildPosList.clear();
        g_session.SetPlayerPosDir(50,50,0);
        std::vector<u8> teammatePosition(36, 0);
        teammatePosition[0] = 0xdf;
        teammatePosition[1] = 2;
        teammatePosition[2] = 79;
        teammatePosition[32] = 75;
        teammatePosition[34] = 65;
        Dispatch(mode, teammatePosition);
        constexpr u32 battlegroundRgb = 0x006edbffu;
        capture("battleground-teammate",133,77,true,2,battlegroundRgb,battlegroundRgb);
        std::fill(teammatePosition.begin() + 32, teammatePosition.end(), 0xff);
        Dispatch(mode, teammatePosition);
        capture("battleground-teammate-removed",133,77,false,1);
        Dispatch(mode,PositionRecord(0,50));
        capture("left-map-edge",10,102,true);
        for (int y=98; y<=106; ++y) for (int x=5; x<10; ++x) {
            Require(lastNative.isNull() || !IsRgb(lastNative,x,y,partyRgb),"native party marker leaked outside the map rectangle");
            Require(!IsRgb(lastQt,x,y,partyRgb),"Qt party marker leaked outside the map rectangle");
        }
        constexpr u32 compassRgb = 0x00ef32a1u;
        constexpr int compassX = 133;
        constexpr int compassY = 77;
        Dispatch(mode,CompassRecord(1,75,65,9,compassRgb));
        Require(mode.m_compassPosList.size() == 1 && mode.m_compassPosList.at(9).type == 1,
            "production 0144 type-1 compass marker was not retained");
        capture("compass-visible",compassX,compassY,true,2,compassRgb,compassRgb);
        if (!lastNative.isNull()) RequireCompassCross(lastNative,compassX,compassY,compassRgb,"native 0144 marker is not the expected 8x2 plus 2x8 cross");
        RequireCompassCross(lastQt,compassX,compassY,compassRgb,"Qt 0144 marker is not the expected 8x2 plus 2x8 cross");
        mode.m_compassPosList.at(9).startTime = timeGetTime() - 1800u;
        capture("compass-blink-hidden",compassX,compassY,false,1);
        Dispatch(mode,CompassRecord(1,75,65,9,compassRgb));
        capture("compass-blink-visible",compassX,compassY,true,2,compassRgb,compassRgb);
        Dispatch(mode,CompassRecord(2,0,0,9,0));
        Require(mode.m_compassPosList.empty(),"production 0144 type-2 packet did not remove the compass marker");
        capture("compass-removed",compassX,compassY,false,1);
        std::vector<u8> boss(70);
        boss[0] = 0x93;
        boss[1] = 2;
        boss[2] = 1;
        boss[3] = 75;
        boss[7] = 65;
        Dispatch(mode, boss);
        UIRoMapWnd::DisplayData bossDisplay;
        Require(map.GetDisplayDataForQt(&bossDisplay), "boss map display did not build");
        const auto rect = bossDisplay.bossMarkerRect;
        Require(rect.right - rect.left == 12 && rect.bottom - rect.top == 12, "boss marker is not 12×12");
        capture("boss-bitmap", compassX, compassY, true, 1, 0x00f04731u, 0x00f04731u);
        boss[2] = 0;
        Dispatch(mode, boss);
        capture("boss-removed", compassX, compassY, false, 1);
        Dispatch(mode,PositionRecord(25,35));
        MapTransitionServices services;
        services.presentLoading = [](const char*,float) {};
        services.requestMode = [](int type,const char* worldName) { g_modeMgr.Switch(type,worldName); };
        mode.SetMapTransitionServices(&services);
        std::vector<u8> mapChange(22,0); mapChange[0]=0x91;
        std::memcpy(mapChange.data()+2,"geffen",6); mapChange[18]=10; mapChange[20]=20;
        teammatePosition[32] = 75; teammatePosition[33] = 0;
        teammatePosition[34] = 65; teammatePosition[35] = 0;
        Dispatch(mode, teammatePosition);
        Dispatch(mode,mapChange);
        Require(g_session.GetNumParty()==1,"map transition discarded party membership");
        capture("map-transition",51,126,false);
        Require((lastNative.isNull() || !IsRgb(lastNative,133,77,battlegroundRgb)) && !IsRgb(lastQt,133,77,battlegroundRgb),
            "map transition retained the battleground teammate marker");
        for (bool reconnectSucceeds : {true,false}) {
            std::snprintf(g_session.m_curMap,sizeof(g_session.m_curMap),"pk14_fixture");
            Dispatch(mode,MemberRecord(false));
            Dispatch(mode,PositionRecord(25,35));
            services.reconnect = [=](u32 ip,u16 port) {
                Require(ip==0x0100000au && port==6121,"render reconnect fixture lost its endpoint");
                Require(!g_session.FindPartyMemberByAid(42)->partyPositionValid,
                    "render reconnect ran before marker invalidation");
                return reconnectSucceeds;
            };
            std::vector<u8> serverMove = mapChange; serverMove.resize(28);
            serverMove[0]=0x92; serverMove[22]=10; serverMove[25]=1; serverMove[26]=0xe9; serverMove[27]=0x17;
            Dispatch(mode,serverMove);
            Require(g_modeMgr.GetRequestedModeType()==(reconnectSucceeds?1:0),"render reconnect selected the wrong handoff");
            capture(reconnectSucceeds?"reconnect-success":"reconnect-failure",51,126,false);
        }
        std::snprintf(g_session.m_curMap,sizeof(g_session.m_curMap),"pk14_fixture");
        Dispatch(mode,MemberRecord(false));
        Dispatch(mode,PositionRecord(25,35));
        CLoginMode login;
        login.OnExit();
        capture("session-boundary",51,126,false);
        for (size_t first=0; first<caseNames.size(); first+=6) {
            const int rows = int((std::min)(size_t(6),caseNames.size()-first));
            QImage contact((lastNative.isNull()?1:2)*map.m_w,rows*(map.m_h+20),QImage::Format_RGB32); contact.fill(Qt::black);
            QPainter painter(&contact); painter.setPen(Qt::white);
            for (int row=0; row<rows; ++row) {
                const size_t index=first+size_t(row); const int top=row*(map.m_h+20);
                painter.drawText(4,top+15,caseNames[index]);
                painter.drawImage(0,top+20,nativeContacts[index]); painter.drawImage(nativeContacts[index].width(),top+20,qtContacts[index]);
            }
            painter.end();
            SaveImage(contact,output+QString("/contact-%1.png").arg(first/6));
        }
        auto* picker = static_cast<UISelectServerWnd*>(g_windowMgr.MakeWindow(UIWindowMgr::WID_SELECTSERVERWND));
        SERVER_ADDR acceptedServers[2]{};
        std::memcpy(acceptedServers[0].name, "Main realm", 10);
        std::memcpy(acceptedServers[1].name, "Second realm", 12);
        acceptedServers[0].usercount = 70;
        acceptedServers[1].usercount = 35;
        acceptedServers[1].state = 4;
        acceptedServers[1].property = 1;
        picker->SetCharacterServers(acceptedServers, 2);
        view.resize(340,200);
        Require(adapter.syncMenu(RenderBackendType::LegacyDirect3D7, RenderBackendType::LegacyDirect3D7),
            "Qt character server picker did not sync");
        const auto serverImage = QtImage(app, view);
        const auto visibleText = [&](const auto& self, QQuickItem* item, const QString& expected) -> bool {
            if (item->isVisible() && item->property("text").toString() == expected) return true;
            for (auto* child : item->childItems()) if (self(self, child, expected)) return true;
            return false;
        };
        for (const auto& text : {"Select Character Server", "Main realm", "Second realm (New) (Free)", "70", "35"}) {
            Require(visibleText(visibleText, view.rootObject(), QString::fromLatin1(text)),
                "native picker data did not reach the actual Qt character server panel");
        }
        SaveImage(serverImage, output + "/accepted-character-servers.qt.png");
        g_windowMgr.DeleteWindow(picker);
        cases.push_back(QJsonObject{{"case","accepted character server picker labels and population"},{"outcome","PASS"}});

        LoginModeReplayAccess characterMode;
        SkillPacketReplayAccess::SetLogin(&characterMode);
        constexpr size_t listHeader = 24;
        constexpr size_t recordBytes = 108;
        std::vector<u8> characterList(listHeader + 2 * recordBytes, 0);
        characterList[0] = 0x6b;
        characterList[2] = static_cast<u8>(characterList.size());
        characterList[3] = static_cast<u8>(characterList.size() >> 8);
        characterList[listHeader] = 1;
        characterList[listHeader + 70] = 17;
        std::memcpy(characterList.data() + listHeader + 74, "AzureScout", 10);
        const size_t second = listHeader + recordBytes;
        characterList[second] = 2;
        characterList[second + 70] = 19;
        characterList[second + 104] = 2;
        std::memcpy(characterList.data() + second + 74, "SilverGuard", 11);
        characterMode.ApplyCharacterList(characterList);
        Require(g_windowMgr.m_selectCharWnd != nullptr, "character list did not open the selector");
        // The plus-button replay saves slot 1, so start each run on the occupied first card.
        g_windowMgr.m_selectCharWnd->SetInitialSelection(0);
        g_windowMgr.m_selectCharWnd->OnCreate(1024,768);
        view.resize(1024,768);
        Require(adapter.syncMenu(RenderBackendType::LegacyDirect3D7, RenderBackendType::LegacyDirect3D7),
            "Qt character list did not sync");
        const auto characterImage = QtImage(app, view);
        const auto displayedSlots = state->charSelectSlots();
        Require(displayedSlots.size() == 3 && displayedSlots[0].toMap().value("name").toString() == "AzureScout"
            && displayedSlots[0].toMap().value("selected").toBool()
            && !displayedSlots[1].toMap().value("occupied").toBool()
            && displayedSlots[2].toMap().value("name").toString() == "SilverGuard",
            "selected character list did not project both character slots and the intervening vacancy");
        Require(visibleText(visibleText, view.rootObject(), QStringLiteral("AzureScout")),
            "actual character selector omitted the selected character name");
        SaveImage(characterImage, output + "/accepted-character-list.qt.png");
        characterMode.ApplyScheduledDeletionReply(0x0828, 1,
            {0x28, 8, 1, 0, 0, 0, 1, 0, 0, 0, 4, 3, 2, 0xf1});
        Require(adapter.syncMenu(RenderBackendType::LegacyDirect3D7, RenderBackendType::LegacyDirect3D7),
            "Qt scheduled deletion reservation did not sync");
        const auto queuedCharacter = QtImage(app, view);
        Require(state->charSelectSlots()[0].toMap().value("deletionQueued").toBool()
            && !state->charSelectSlots()[1].toMap().value("deletionQueued").toBool()
            && !state->charSelectSlots()[2].toMap().value("deletionQueued").toBool()
            && visibleText(visibleText, view.rootObject(), QStringLiteral("Deletion queued")),
            "Qt selector did not show the selected character's deletion reservation");
        SaveImage(queuedCharacter, output + "/scheduled-deletion-queued.qt.png");
        characterMode.ApplyScheduledDeletionReply(0x082c, 1, {0x2c, 8, 1, 0, 0, 0, 1, 0, 0, 0});
        Require(adapter.syncMenu(RenderBackendType::LegacyDirect3D7, RenderBackendType::LegacyDirect3D7),
            "Qt scheduled deletion cancellation did not sync");
        QtImage(app, view);
        Require(!visibleText(visibleText, view.rootObject(), QStringLiteral("Deletion queued"))
            && visibleText(visibleText, view.rootObject(), QStringLiteral("AzureScout")),
            "Qt selector retained the canceled reservation or lost the character");
        cases.push_back(QJsonObject{{"case","scheduled deletion reservation and cancellation update Qt"},{"outcome","PASS"}});

        {
            struct Viewport {
                HWND window;
                ~Viewport() { if (window) DestroyReplayWindow(window); }
            } viewport{CreateReplayWindow(view.width(), view.height())};
            Require(viewport.window != nullptr, "character selection viewport missing");
            QScopedValueRollback<HWND> mainWindow(g_hMainWnd, viewport.window);
            const auto findPlus = [](auto&& self, QQuickItem* item) -> QQuickItem* {
                if (item->isVisible() && item->objectName() == QStringLiteral("createSlot1")) return item;
                for (auto* child : item->childItems()) if (auto* match = self(self, child)) return match;
                return nullptr;
            };
            auto* plus = findPlus(findPlus, view.rootObject());
            Require(plus != nullptr, "empty character slot has no Create control");
            const auto center = plus->mapToScene(plus->boundingRect().center()) / state->uiScale();
            characterMode.EnableCharacterClicks();
            auto* selector = g_windowMgr.m_selectCharWnd;
            Require(selector->HandleQtMouseUp(qRound(center.x()) + 22, qRound(center.y()))
                && selector->GetSelectedSlotNumber() == 1 && characterMode.PendingCreationSlot() == -1,
                "click outside Create circle should only select the empty slot");
            Require(selector->HandleQtMouseUp(qRound(center.x()) - displayedSlots[0].toMap().value("width").toInt(), qRound(center.y()))
                && selector->GetSelectedSlotNumber() == 0 && characterMode.PendingCreationSlot() == -1,
                "occupied card click should only select the character");
            Require(selector->HandleQtMouseUp(qRound(center.x()), qRound(center.y()))
                && characterMode.PendingCreationSlot() == 1,
                "clicking the empty slot plus did not request creation in that slot");
        }
        cases.push_back(QJsonObject{{"case","single click on rendered empty slot plus starts creation"},{"outcome","PASS"}});

        const auto populatedList = characterList;
        characterList.resize(listHeader);
        characterList[2] = listHeader;
        characterList[3] = 0;
        characterMode.ApplyCharacterList(characterList);
        Require(g_windowMgr.m_selectCharWnd != nullptr, "empty account did not open the character selector");
        g_windowMgr.m_selectCharWnd->OnCreate(1024,768);
        Require(adapter.syncMenu(RenderBackendType::LegacyDirect3D7, RenderBackendType::LegacyDirect3D7),
            "Qt empty character list did not sync");
        const auto emptySlots = state->charSelectSlots();
        Require(emptySlots.size() == 3 && std::none_of(emptySlots.begin(), emptySlots.end(), [](const QVariant& item) {
            return item.toMap().value("occupied").toBool();
        }), "empty account retained occupied character slots");
        std::vector<u8> createdCharacter(2 + recordBytes, 0);
        createdCharacter[0] = 0x6d;
        createdCharacter[2] = 3;
        std::memcpy(createdCharacter.data() + 2 + 74, "NewTrail", 8);
        createdCharacter[2 + 104] = 7;
        characterMode.ApplyCharacterCreation(createdCharacter, 7);
        auto* createdSelection = g_windowMgr.m_selectCharWnd;
        Require(createdSelection != nullptr, "creation result did not return to character selection");
        createdSelection->OnCreate(1024,768);
        Require(adapter.syncMenu(RenderBackendType::LegacyDirect3D7, RenderBackendType::LegacyDirect3D7),
            "Qt created character selection did not sync");
        const auto createdImage = QtImage(app, view);
        const auto createdSlots = state->charSelectSlots();
        Require(createdSelection->GetCurrentPage() == 2 && createdSlots.size() == 3
            && createdSlots[1].toMap().value("slotNumber").toInt() == 7
            && createdSlots[1].toMap().value("selected").toBool()
            && createdSlots[1].toMap().value("name").toString() == "NewTrail"
            && visibleText(visibleText, view.rootObject(), QStringLiteral("NewTrail")),
            "new character was not selected on its visible page");
        SaveImage(createdImage, output + "/created-character-selection.qt.png");
        cases.push_back(QJsonObject{{"case","created character is selected on its page"},{"outcome","PASS"}});
        characterMode.ApplyCharacterList(populatedList);
        characterMode.ApplyCharacterDeletionReply(1, 0);
        auto* afterDeletion = g_windowMgr.m_selectCharWnd;
        Require(afterDeletion != nullptr, "delete acknowledgement did not reopen character selection");
        afterDeletion->OnCreate(1024,768);
        Require(adapter.syncMenu(RenderBackendType::LegacyDirect3D7, RenderBackendType::LegacyDirect3D7),
            "Qt character deletion selection did not sync");
        const auto deletionImage = QtImage(app, view);
        const auto remainingSlots = state->charSelectSlots();
        Require(remainingSlots.size() == 3 && remainingSlots[0].toMap().value("selected").toBool()
            && !remainingSlots[0].toMap().value("occupied").toBool()
            && remainingSlots[2].toMap().value("name").toString() == "SilverGuard"
            && visibleText(visibleText, view.rootObject(), QStringLiteral("Create")),
            "Qt selector did not show the vacated slot with creation available and the other character intact");
        SaveImage(deletionImage, output + "/deleted-character-slot.qt.png");
        cases.push_back(QJsonObject{{"case","deleted character slot is selected and available in Qt"},{"outcome","PASS"}});
        g_windowMgr.DeleteWindow(g_windowMgr.m_selectCharWnd);
        {
            auto* creation = g_windowMgr.MakeWindow(UIWindowMgr::WID_MAKECHARWND);
            creation->OnCreate(1024, 768);
            const auto typeName = [](const std::string& value) {
                for (char c : value) g_windowMgr.OnChar(c);
            };
            const auto checkName = [&](const std::string& value, int position) {
                Require(adapter.syncMenu(RenderBackendType::LegacyDirect3D7, RenderBackendType::LegacyDirect3D7),
                    "character name did not sync");
                QtImage(app, view);
                auto* field = view.rootObject()->findChild<QQuickItem*>("creationName");
                auto* caret = view.rootObject()->findChild<QQuickItem*>("creationNameCaret");
                Require(field && caret && caret->isVisible() && field->property("text").toString().toStdString() == value
                    && caret->property("position").toInt() == position, "character name or caret position differs");
                const auto rect = field->property("cursorRectangle").toRectF();
                Require(rect.x() >= 0 && rect.x() <= field->width() + 1, "character name cursor scrolled out of view");
                return caret->x();
            };
            const std::string name = "A\xc3\xa9" "B";
            typeName(name);
            const auto end = checkName(name, 3);
            g_windowMgr.OnKeyDown(VK_LEFT);
            Require(checkName(name, 2) < end, "left arrow did not move the name caret");
            g_windowMgr.OnKeyDown(VK_LEFT);
            checkName(name, 1);
            g_windowMgr.OnChar('x');
            checkName("Ax\xc3\xa9" "B", 2);
            g_windowMgr.OnKeyDown(VK_RIGHT);
            g_windowMgr.OnChar('\b');
            checkName("AxB", 2);
            g_windowMgr.OnKeyDown(VK_DELETE);
            checkName("Ax", 2);
            typeName(std::string(22, 'W'));
            const auto longName = "Ax" + std::string(22, 'W');
            checkName(longName, 24);
            g_windowMgr.OnKeyDown(VK_HOME);
            checkName(longName, 0);
            g_windowMgr.OnKeyDown(VK_END);
            checkName(longName, 24);
            g_windowMgr.DeleteWindow(creation);
        }
        SkillPacketReplayAccess::SetCurrent(&mode);
        cases.push_back(QJsonObject{{"case","character list opens populated and empty selection screens"},{"outcome","PASS"}});
        auto* wait = static_cast<UIWaitWnd*>(g_windowMgr.MakeWindow(UIWindowMgr::WID_WAITWND));
        wait->SetMsg("Connecting to zone server...", 16, 1);
        Require(adapter.syncMenu(RenderBackendType::LegacyDirect3D7, RenderBackendType::LegacyDirect3D7),
            "Qt world-entry wait state did not sync");
        const auto waitImage = QtImage(app, view);
        Require(visibleText(visibleText, view.rootObject(), QStringLiteral("Connecting to zone server...")),
            "the Qt world-entry wait panel omitted its connection message");
        SaveImage(waitImage, output + "/map-endpoint-wait.qt.png");
        g_windowMgr.DeleteWindow(wait);
        cases.push_back(QJsonObject{{"case","map endpoint wait message appears in the Qt panel"},{"outcome","PASS"}});
        {
            // The preceding reconnect cases leave the original mode suspended.
            CGameMode skillMode;
            SkillPacketReplayAccess::SetCurrent(&skillMode);
            CHARACTER_INFO swordsman{};
            swordsman.job = 1;
            swordsman.jobpoint = 3;
            g_session.SetSelectedCharacterAppearance(swordsman);
            PLAYER_SKILL_INFO bash{};
            bash.SKID = 5;
            bash.m_isValid = 1;
            bash.type = 1;
            bash.level = 5;
            bash.upgradable = 1;
            g_session.SetSkillItem(bash);
            auto* skills = static_cast<UISkillListWnd*>(g_windowMgr.MakeWindow(UIWindowMgr::WID_SKILLLISTWND));
            Require(skills != nullptr, "skill window missing");
            skills->Move(12, 17);
            const auto renderTree = [&]() {
                Require(adapter.syncGameplay(skillMode, RenderBackendType::LegacyDirect3D7,
                    RenderBackendType::LegacyDirect3D7, 0, 0), "tree sync failed");
                QtImage(app, view);
            };
            renderTree();
            Require(images->glyphRequests > 0 && images->glyphRequests <= 6,
                "skill cards should share the themed arrow and badge images");
            using G = skilltree::Geometry;
            const auto node = [&](int id = 5) {
                const auto nodes = skills->GetTreeDataForQt().value("nodes").toList();
                for (const auto& entry : nodes)
                    if (entry.toMap().value("id").toInt() == id) return entry.toMap();
                throw std::runtime_error("Skill node missing");
            };
            // Magnum Break needs Bash 5. Hover changes should reach the real
            // delegates without publishing the full graph or replacing cards.
            for (int i = 0; i < 32 && node(7).value("y").toInt() + 8 >= skills->m_h - 142; ++i)
                skills->OnWheel(-120);
            renderTree();
            const auto findBash = [](auto&& self, QQuickItem* item) -> QQuickItem* {
                if (item->property("skillId").toInt() == 5 && item->property("requiredLevel").isValid()) return item;
                for (auto* child : item->childItems()) if (auto* found = self(self, child)) return found;
                return nullptr;
            };
            QPointer<QQuickItem> bashCard = findBash(findBash, view.rootObject());
            Require(bashCard, "missing skill card before pan");
            const auto initialTree = state->skillTreeView();
            auto panned = initialTree;
            auto entries = panned.value("nodes").toList();
            for (auto& entry : entries) {
                auto card = entry.toMap();
                card["x"] = card.value("x").toInt() - 3;
                card["y"] = card.value("y").toInt() - 7;
                entry = card;
            }
            panned["nodes"] = entries;
            panned["scrollX"] = initialTree.value("scrollX").toInt() + 3;
            panned["scrollY"] = initialTree.value("scrollY").toInt() + 7;
            const auto originalPos = bashCard->position();
            int cardChanges = 0;
            const auto cardSignal = QObject::connect(state, &QtUiState::skillTreeCardsChanged, [&] { ++cardChanges; });
            state->setSkillTreeView(panned);
            Require(bashCard && bashCard->position() == originalPos - QPointF(3, 7) && !cardChanges,
                "panning refreshed skill content or displaced cards");
            state->setSkillTreeView(initialTree);
            QObject::disconnect(cardSignal);
            Require(bashCard && bashCard->position() == originalPos && !cardChanges, "skill pan did not reverse");
            int changedRows = 0;
            const auto cardUpdate = QObject::connect(state->skillCardModel(), &QAbstractItemModel::dataChanged,
                [&](const QModelIndex& first, const QModelIndex& last) {
                    changedRows += last.row() - first.row() + 1;
                });
            auto changed = initialTree;
            auto cards = changed.value("nodes").toList();
            auto card = cards.first().toMap();
            card["available"] = !card.value("available").toBool();
            cards.first() = card;
            changed["nodes"] = cards;
            state->setSkillTreeView(changed);
            Require(changedRows == 1 && bashCard, "single skill edit refreshed unrelated cards");
            state->setSkillTreeView(initialTree);
            QObject::disconnect(cardUpdate);
            Require(changedRows == 2 && bashCard, "skill rollback recreated the skill tree");
            auto blockedTree = initialTree;
            state->setSkillTreeHover({{"id", 7}, {"jobBlocked", true}, {"tooltip", "Magnum Break"}});
            const auto* warning = view.rootObject()->findChild<QQuickItem*>("earlierJobWarning");
            Require(warning && warning->isVisible(), "missing skill group warning on hover");
            const auto normalColor = bashCard->property("color");
            auto blockedCards = initialTree.value("nodes").toList();
            for (auto& entry : blockedCards) {
                auto skill = entry.toMap();
                if (skill.value("id").toInt() != 5) continue;
                skill["jobBlocked"] = true;
                skill["available"] = false;
                entry = skill;
            }
            blockedTree["nodes"] = blockedCards;
            blockedTree["jobWarning"] = true;
            state->setSkillTreeView(blockedTree);
            Require(bashCard && bashCard->property("color") != normalColor,
                "job lock did not grey out the skill card");
            state->setSkillTreeHover({});
            Require(warning->isVisible(), "blocked click warning disappeared on mouse exit");
            SaveImage(QtImage(app, view).copy(skills->m_x, skills->m_y, skills->m_w, skills->m_h),
                output + "/skill-tree-job-warning.qt.png");
            state->setSkillTreeView(initialTree);
            Require(!warning->isVisible(), "skill group warning remained after unlock");
            Require(bashCard && bashCard->property("color") == normalColor,
                "skill card stayed grey after job unlock");
            const int compactHeight = skills->m_h;
            // The headless client starts at minimum height. Show the whole
            // prerequisite path for the hover snapshot, then test compact mode.
            skills->Resize(skills->m_w, 580);
            for (int i = 0; i < 32 && node().value("y").toInt() < 0; ++i) skills->OnWheel(120);
            renderTree();
            int graphs = 0, hovers = 0;
            const auto graphConnection = QObject::connect(state, &QtUiState::skillListDataChanged, [&] { ++graphs; });
            const auto hoverConnection = QObject::connect(state, &QtUiState::skillTreeHoverChanged, [&] { ++hovers; });
            const int mx = skills->m_x + 8 + node(7).value("x").toInt() + 8;
            const int my = skills->m_y + 50 + node(7).value("y").toInt() + 8;
            skills->OnMouseHover(mx, my);
            renderTree();
            SaveImage(QtImage(app, view).copy(skills->m_x, skills->m_y, skills->m_w, skills->m_h), output + "/skill-tree-hover.qt.png");
            Require(bashCard && bashCard->property("requiredLevel").toInt() == 5
                && bashCard->property("prerequisite").toBool()
                && state->skillTreeHover().value("preview").toString() == "Next point: Magnum Break Lv. 1"
                && state->skillTreeHover().value("tooltip").toString().contains("Bash: 5 / 5 required"),
                "skill hover lost prerequisite highlight or tooltip");
            skills->OnMouseHover(mx + 1, my);
            renderTree();
            skills->OnMouseHover(-1, -1);
            renderTree();
            QObject::disconnect(graphConnection);
            QObject::disconnect(hoverConnection);
            skills->Resize(skills->m_w, compactHeight);
            Require(bashCard && !bashCard->property("prerequisite").toBool()
                && state->skillTreeHover().isEmpty() && graphs == 0 && hovers == 2,
                "skill hover rebuilt the graph or left stale highlights");
            for (int i = 0; i < 32 && node().value("y").toInt() < 0; ++i) skills->OnWheel(120);
            for (int i = 0; i < 32 && node().value("y").toInt() + G::arrowY + 2 >= skills->m_h - 142; ++i)
                skills->OnWheel(-120);
            const int x = skills->m_x + 8 + node().value("x").toInt();
            const int y = skills->m_y + 50 + node().value("y").toInt();
            auto click = [&](int px, int py) {
                g_windowMgr.OnLBtnDown(px, py);
                g_windowMgr.OnLBtnUp(px, py);
            };
            const int ix = x + G::iconX + 16, iy = y + G::iconY + 16;
            click(ix, iy);
            Require(skills->GetTreeDataForQt().value("pending").toInt() == 1, "single click did not plan a point");
            click(x + G::leftX + 5, y + G::arrowY + 2);
            renderTree();
            SaveImage(QtImage(app, view).copy(skills->m_x, skills->m_y, skills->m_w, skills->m_h), output + "/skill-tree-planned.qt.png");
            Require(node().value("selected").toInt() == 4, "level arrow did not select rank four");
            skillMode.SendMsg(78, 0, 0, 0);
            click(ix, iy);
            g_windowMgr.OnLBtnDblClk(ix, iy);
            g_windowMgr.OnLBtnUp(ix, iy);
            Require(skills->GetTreeDataForQt().value("pending").toInt() == 1, "double-click changed earlier draft");
            Require(skillMode.m_skillUseInfo.id == 5 && skillMode.m_skillUseInfo.useType == 2 && skillMode.m_skillUseInfo.level == 4,
                "double-click did not target Bash at selected rank");
            skillMode.SendMsg(78, 0, 0, 0);
            g_windowMgr.OnLBtnDblClk(x + G::rightX + 5, y + G::arrowY + 2);
            g_windowMgr.OnLBtnUp(x + G::rightX + 5, y + G::arrowY + 2);
            Require(skillMode.m_skillUseInfo.id == 0, "double-clicking an arrow armed a skill");
            click(x + G::rightX + 5, y + G::arrowY + 2);
            click(x + G::rightX + 5, y + G::arrowY + 2);
            Require(node().value("selected").toInt() == 6, "planned rank missing");
            click(ix, iy);
            g_windowMgr.OnLBtnDblClk(ix, iy);
            g_windowMgr.OnLBtnUp(ix, iy);
            Require(skillMode.m_skillUseInfo.id == 0 && node().value("level").toInt() == 6,
                "double-click used an unlearned rank or modified the draft");
            renderTree();
            g_windowMgr.DeleteWindow(skills);
            renderTree();
            Require(bashCard && !bashCard->isVisible() && state->skillListData().isEmpty()
                && state->skillTreeHover().isEmpty(), "closed tree leaked input state or rebuilt cards");
            skills = static_cast<UISkillListWnd*>(g_windowMgr.MakeWindow(UIWindowMgr::WID_SKILLLISTWND));
            Require(skills != nullptr, "skill window did not reopen");
            renderTree();
            Require(bashCard && bashCard->isVisible() && node().value("level").toInt() == 5
                && state->skillListData().value("pending").toInt() == 0,
                "reopened skill tree retained a draft or lost its visual controls");
            g_windowMgr.DeleteWindow(skills);
            renderTree();
            Require(adapter.syncMenu(RenderBackendType::LegacyDirect3D7, RenderBackendType::LegacyDirect3D7)
                && state->skillTreeView().isEmpty(), "menu retained the previous skill tree");
            bash.skillName = "Bash";
            bash.skillMaxLv = 10;
            bash.attackRange = 2;
            bash.spcost = 8;
            g_windowMgr.ShowSkillDescribeWindow(bash, 10, 10);
            auto* description = g_windowMgr.m_skillDescribeWnd;
            Require(description != nullptr, "skill description did not open");
            description->Move(12, 12);
            const auto renderDescription = [&](double scale) {
                Require(adapter.syncGameplay(skillMode, RenderBackendType::LegacyDirect3D7,
                    RenderBackendType::LegacyDirect3D7, 0, 0), "skill description sync failed");
                state->setUiScale(scale);
                return QtImage(app, view);
            };
            auto* viewport = view.rootObject()->findChild<QQuickItem*>("skillDescriptionViewport");
            auto* text = view.rootObject()->findChild<QQuickItem*>("skillDescriptionText");
            Require(viewport && text, "missing skill description items");
            QScopedValueRollback<bool> languageMode(g_multiLang, false);
            const std::string pair = "[Lv 2]: ^777777Max HP 14%, 6 Attacks^000000 [Lv 3]: ^777777Max HP 16%, 6 Attacks^000000";
            const auto referenceRows = SplitSourceColoredRows(pair, 33, false);
            Require(referenceRows.size() == 2 && referenceRows[1].rfind("3]:", 0) == 0,
                "ordinary source wrapping should retain the reference break");
            bash.descriptionLines = {"Barrier can Block by Skill Level [Lv 1]: ^777777Max HP 12%, 5 Attacks^000000",
                pair,
                "Requires [Lv 2] to learn."};
            description->SetSkillInfo(bash, 12, 12);
            renderDescription(1.0);
            const auto kyrie = text->property("text").toString();
            Require(kyrie.contains("Level <br>[Lv 1]:") && kyrie.contains("<br>[Lv 2]:")
                && kyrie.contains("<br>[Lv 3]:") && !kyrie.contains("[Lv <br>")
                && kyrie.contains("Requires [Lv 2] to learn.") && kyrie.count("color:#777777") == 3,
                "source row wrapping lost skill details");
            {
                QScopedValueRollback<bool> multilingual(g_multiLang, true);
                const auto tagged = SplitSkillDescriptionRows(std::string(64, 'A'));
                Require(tagged.size() == 3 && tagged[0].size() == 30 && tagged[1].size() == 33
                    && tagged[2] == "A", "script charset prefix must count only on the first row");
            }
            bash.descriptionLines = {"^3366FF" + std::string(33, 'A') + "B^000000",
                "[Lv 1]: ^777777A^000000 [Lv 2]: ^777777B^000000", "Item: ^nItemID^501"};
            description->SetSkillInfo(bash, 12, 12);
            renderDescription(1.0);
            UISkillDescribeWnd::DisplayData rows{};
            Require(description->GetDisplayDataForQt(&rows)
                && rows.description == "^3366FF" + std::string(33, 'A') + "\nB^000000\n"
                    "[Lv 1]: ^777777A^000000 [Lv 2]: ^777777B^000000\nItem: \nRed Potion",
                "skill source wrapping, short levels or item name substitution failed");
            for (double scale : {0.75, 1.0, 1.25, 1.5, 2.0}) {
                bash.descriptionLines = {"^3366FFBash^000000 & <test> ^c04636Damage^000000", "",
                    "An attack that deals additional damage based on the selected skill level.",
                    std::string(100, 'W'), "Level 1", "Level 2", "Level 3", "Level 4", "Final line"};
                description->SetSkillInfo(bash, 12, 12);
                const auto topImage = renderDescription(scale);
                Require(text->property("contentWidth").toDouble() <= viewport->width() + 1,
                    "wide source row clipped");
                const auto markup = text->property("text").toString();
                Require(markup.contains("color:#3366FF") && markup.contains("color:#000000")
                    && markup.contains("&lt;test&gt;") && !markup.contains("^3366FF"),
                    "skill markup lost color, reset or escaping");
                if (scale == 1.0) {
                    SaveImage(topImage.copy(12, 12, state->skillDescribeWidth(), state->skillDescribeHeight()), output + "/skill-information.qt.png");
                    const QRect area = viewport->mapRectToScene(viewport->boundingRect())
                        .toAlignedRect().intersected(topImage.rect());
                    bool blue = false, red = false;
                    for (int y = area.top(); y <= area.bottom(); ++y) {
                        for (int x = area.left(); x <= area.right(); ++x) {
                            const auto pixel = topImage.pixelColor(x, y);
                            blue |= pixel.blue() > 200 && pixel.red() < 120 && pixel.green() < 170;
                            red |= pixel.red() > 160 && pixel.green() < 120 && pixel.blue() < 120;
                        }
                    }
                    Require(blue && red, "skill highlights missing in rendered description");
                }
                UISkillDescribeWnd::DisplayData display{};
                Require(description->GetDisplayDataForQt(&display) && display.descriptionScrollBar.visible
                    && text->isVisible() && text->y() == 0, "long skill missing scrollbar or initial line");
                const auto atEnd = [&]() {
                    const double bottom = text->y() + text->property("contentHeight").toDouble();
                    return text->property("text").toString().endsWith("Final line</span>")
                        && bottom <= viewport->height() && bottom > viewport->height() - 1.1;
                };
                for (int step = 0; step < 32; ++step)
                    g_windowMgr.OnWheel(display.descriptionX + 5, display.descriptionY + 5, -120);
                renderDescription(scale);
                Require(atEnd(), "wheel left last skill description line clipped");
                const auto bar = display.descriptionScrollBar;
                description->SetSkillInfo(bash, 12, 12);
                const int tx = bar.thumbX + 2, ty = bar.thumbY + 2;
                description->OnLBtnDown(tx, ty);
                description->OnMouseMove(tx, bar.trackY + bar.trackHeight);
                description->OnLBtnUp(tx, bar.trackY + bar.trackHeight);
                renderDescription(scale);
                Require(atEnd(), "thumb left last skill description line clipped");
                bash.descriptionLines = {"^3366FFBash^000000", "Max level: 10", "Type: Active",
                    "Target: Enemy", "Range: 2", "SP cost: 8", "Deals physical damage.",
                    "Damage increases with level.", "Requires a target."};
                description->SetSkillInfo(bash, 12, 12);
                renderDescription(scale);
                Require(description->GetDisplayDataForQt(&display) && !display.descriptionScrollBar.visible
                    && text->y() == 0 && text->property("contentHeight").toDouble() <= viewport->height(),
                    "nine-line skill description should fit without scrolling");
                bash.descriptionLines = {"Short description"};
                description->SetSkillInfo(bash, 12, 12);
                renderDescription(scale);
                Require(description->GetDisplayDataForQt(&display) && !display.descriptionScrollBar.visible
                    && text->y() == 0 && text->property("contentHeight").toDouble() <= viewport->height(),
                    "short description retained scroll position");
            }
            g_windowMgr.DeleteWindow(description);
            renderDescription(1.0);
            cases.push_back(QJsonObject{{"case","skill description wheel and thumb at five UI scales"},{"outcome","PASS"}});
            SkillPacketReplayAccess::SetCurrent(&mode);
            cases.push_back(QJsonObject{{"case","skill double-click uses selected rank and preserves draft"},{"outcome","PASS"}});
        }
        Require(qmlErrors==0,"production QML emitted errors/warnings during minimap render");
        QFile result(output+"/render-results.json");
        Require(result.open(QIODevice::WriteOnly),"render result JSON open failed");
        result.write(QJsonDocument(QJsonObject{{"cases",cases},{"qml_errors",qmlErrors},{"outcome","PASS"}}).toJson());
        view.hide();
        g_windowMgr.m_roMapWnd = nullptr;
        SkillPacketReplayAccess::SetCurrent(nullptr);
        mode.m_world = nullptr;
        std::cout << "PASS production-QML minimap rendering\n";
        return 0;
    } catch (const std::exception& error) {
        g_windowMgr.m_roMapWnd = nullptr;
        SkillPacketReplayAccess::SetCurrent(nullptr);
        std::cerr << "FAIL minimap render: " << error.what() << '\n';
        return 1;
    }
}
