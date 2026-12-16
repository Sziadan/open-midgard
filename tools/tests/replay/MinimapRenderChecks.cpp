#include "gamemode/GameMode.h"
#include "gamemode/GameModePacket.h"
#include "gamemode/LoginMode.h"
#include "gamemode/Mode.h"
#include "qtui/QtUiStateAdapter.h"
#include "qtui/QtUiState.h"
#include "render/DC.h"
#include "render3d/RenderBackend.h"
#include "session/Session.h"
#include "ui/UIMinimapWnd.h"
#include "ui/UIBasicInfoWnd.h"
#include <chrono>
#include "ui/UIInstanceWnd.h"
#include "ui/UISelectServerWnd.h"
#include "ui/UISelectCharWnd.h"
#include "ui/UIWaitWnd.h"
#include "ui/UIWindowMgr.h"
#include "world/World.h"
#include <QGuiApplication>
#include <QQuickView>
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
    explicit MinimapImages(UIRoMapWnd& map) : QQuickImageProvider(Image), map_(map) {}
    QImage requestImage(const QString& id, QSize* size, const QSize&) override {
        QImage result;
        if (id.startsWith("minimap")) {
            ++requests;
            Require(map_.BuildQtMinimapImage(&result), "production Qt minimap image failed");
        } else { result = QImage(1, 1, QImage::Format_ARGB32); result.fill(Qt::transparent); }
        if (size) *size = result.size();
        return result;
    }
private:
    UIRoMapWnd& map_;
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
            g_session.SetActiveStatusIcon(8, true, 0);
            const auto syncBuff = [&](int x, int y) {
                Require(adapter.syncGameplay(mode, RenderBackendType::LegacyDirect3D7,
                    RenderBackendType::LegacyDirect3D7, x, y), "buff sync failed");
                QtImage(app, view);
                auto* group = view.rootObject()->findChild<QQuickItem*>("statusIconGroup");
                Require(group && group->isVisible() && state->statusIcons().size() == 1, "buff group is hidden");
                return state->statusIcons().front().toMap();
            };
            const auto first = syncBuff(0, 0);
            const int x = first.value("x").toInt(), y = first.value("y").toInt();
            map.Move(60, 35);
            Require(syncBuff(0, 0) == first, "moving the map moved a buff");
            map.SetShow(0);
            const auto hidden = syncBuff(x + 5, y + 5);
            Require(hidden.value("hovered").toBool() && hidden.value("x") == first.value("x")
                && hidden.value("y") == first.value("y"), "hiding the map broke buff placement or hover");
            g_session.ClearActiveStatusIcons();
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
        ArgbDibSurface instanceSurface;
        Require(instanceSurface.EnsureSize(200, 150), "instance DIB allocation failed");
        instance->DrawToHdc(instanceSurface.GetDC());
        Require((instanceSurface.GetPixels()[120 * 200 + 190] & 0xffffffu) == 0xffffffu,
            "native instance window did not draw its body");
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
            QImage native = NativeImage(map);
            QImage qt = QtImage(app,view);
            const QString base = QString::fromLatin1(name);
            SaveImage(native,output+"/"+base+"-native.png");
            SaveImage(qt,output+"/"+base+"-qt.png");
            QJsonObject row{{"case",base},{"expected_visible",visible},{"x",x},{"y",y},
                {"native_rgb",QColor(native.pixel(x,y)).name()},{"qt_rgb",QColor(qt.pixel(x,y)).name()}};
            cases.push_back(row);
            std::cout << QJsonDocument(row).toJson(QJsonDocument::Compact).toStdString() << '\n';
            Require(IsRgb(native,x,y,visible ? nativeColor : 0x00324d65u),"native dot/background pixels differ from expected boundary/color");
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
        g_windowMgr.m_miniMapZoomFactor = 1.0f;
        adapter.syncMinimap();
        Require(IsRgb(lastNative,51,126,0x00324d65u) && IsRgb(lastQt,51,126,0x00324d65u),
            "movement left a stale dot at the prior position");
        Dispatch(mode,PositionRecord(25,35));
        capture("moved-back",51,126,true);
        Require(IsRgb(lastNative,133,77,0x00324d65u) && IsRgb(lastQt,133,77,0x00324d65u),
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
            Require(!IsRgb(lastNative,x,y,partyRgb),"native party marker leaked outside the map rectangle");
            Require(!IsRgb(lastQt,x,y,partyRgb),"Qt party marker leaked outside the map rectangle");
        }
        constexpr u32 compassRgb = 0x00ef32a1u;
        constexpr int compassX = 133;
        constexpr int compassY = 77;
        Dispatch(mode,CompassRecord(1,75,65,9,compassRgb));
        Require(mode.m_compassPosList.size() == 1 && mode.m_compassPosList.at(9).type == 1,
            "production 0144 type-1 compass marker was not retained");
        capture("compass-visible",compassX,compassY,true,2,compassRgb,compassRgb);
        RequireCompassCross(lastNative,compassX,compassY,compassRgb,"native 0144 marker is not the expected 8x2 plus 2x8 cross");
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
        Require(!IsRgb(lastNative,133,77,battlegroundRgb) && !IsRgb(lastQt,133,77,battlegroundRgb),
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
            QImage contact(2*map.m_w,rows*(map.m_h+20),QImage::Format_RGB32); contact.fill(Qt::black);
            QPainter painter(&contact); painter.setPen(Qt::white);
            for (int row=0; row<rows; ++row) {
                const size_t index=first+size_t(row); const int top=row*(map.m_h+20);
                painter.drawText(4,top+15,caseNames[index]);
                painter.drawImage(0,top+20,nativeContacts[index]); painter.drawImage(map.m_w,top+20,qtContacts[index]);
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
        Require(visibleText(visibleText, view.rootObject(), QStringLiteral("Deletion queued")),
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
            QScopedValueRollback<HWND> mainWindow(g_hMainWnd, reinterpret_cast<HWND>(view.winId()));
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
        Require(qmlErrors==0,"production QML emitted errors/warnings during minimap render");
        QFile result(output+"/render-results.json");
        Require(result.open(QIODevice::WriteOnly),"render result JSON open failed");
        result.write(QJsonDocument(QJsonObject{{"cases",cases},{"qml_errors",qmlErrors},{"outcome","PASS"}}).toJson());
        view.hide();
        g_windowMgr.m_roMapWnd = nullptr;
        SkillPacketReplayAccess::SetCurrent(nullptr);
        mode.m_world = nullptr;
        std::cout << "PASS native and production-QML minimap rendering\n";
        return 0;
    } catch (const std::exception& error) {
        g_windowMgr.m_roMapWnd = nullptr;
        SkillPacketReplayAccess::SetCurrent(nullptr);
        std::cerr << "FAIL minimap render: " << error.what() << '\n';
        return 1;
    }
}
