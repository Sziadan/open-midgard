#include "main/WinMain.h"
#include <QQmlContext>
#include <QQmlEngine>
#include <QQuickImageProvider>
#include <QQuickItem>
#include <QQuickView>

void DisconnectChooserRenderReplay(QGuiApplication& app)
{
    struct VisualFixtureImages final : QQuickImageProvider {
        VisualFixtureImages() : QQuickImageProvider(Pixmap) {}
        QPixmap requestPixmap(const QString&, QSize* size, const QSize&) override {
            QPixmap bitmap(32, 32);
            bitmap.fill(Qt::transparent);
            if (size) *size=bitmap.size();
            return bitmap;
        }
    };
    struct Viewport {
        HWND saved = g_hMainWnd;
        HWND window = CreateWindowExA(0,"STATIC","disconnect chooser replay",WS_POPUP,
            0,0,1024,768,nullptr,nullptr,GetModuleHandleA(nullptr),nullptr);
        ~Viewport() {
            g_hMainWnd=saved;
            if(window) DestroyWindow(window);
        }
    } viewport;
    Require(viewport.window!=nullptr,"could not create disconnect chooser viewport");
    g_hMainWnd=viewport.window;
    QQuickWindow::setGraphicsApi(QSGRendererInterface::Software);

    MapToLoginModeHandoffReplay([&](CGameMode& mode,LoopbackPeer& peer) {
        CWorld world;
        CView camera;
        camera.SetWorld(&world);
        struct ResetScene {
            CGameMode& mode;
            ~ResetScene() {mode.m_world=nullptr;mode.m_view=nullptr;}
        } resetScene{mode};
        mode.m_world=&world;
        mode.m_view=&camera;
        QtUiStateAdapter adapter;
        QQuickView view;
        view.resize(1024,768);
        view.setResizeMode(QQuickView::SizeRootObjectToView);
        view.rootContext()->setContextProperty("uiState",adapter.stateObject());
        view.engine()->addImageProvider("openmidgard",new VisualFixtureImages());
        view.setSource(QUrl::fromLocalFile(QString::fromUtf8(RO_PACKET_SOURCE_DIR)+"/src/qtui/qml/GameOverlay.qml"));
        Require(view.status()==QQuickView::Ready,"production disconnect chooser QML failed to load");
        view.show();
        const auto sync=[&] {
            Require(adapter.syncGameplay(mode,RenderBackendType::LegacyDirect3D7,
                RenderBackendType::LegacyDirect3D7,1023,767),"disconnect chooser Qt state sync failed");
            app.processEvents();
        };
        const auto find=[](auto&& self,QQuickItem* parent,const QString& name)->QQuickItem* {
            if (!parent || parent->objectName()==name) return parent;
            for (auto* child:parent->childItems()) {
                if (auto* result=self(self,child,name)) return result;
            }
            return nullptr;
        };
        auto* chooser=static_cast<UIChooseWnd*>(g_windowMgr.MakeWindow(UIWindowMgr::WID_CHOOSEWND));
        Require(chooser!=nullptr,"could not open the production disconnect chooser");
        chooser->Move(350,240);
        const auto selectCharacterReturn=[&] {
            chooser->SetShow(1);
            sync();
            auto* row=find(find,view.rootObject(),"disconnectChooserRow0");
            Require(row && row->isVisible() && row->property("modelData").toString()=="Character Select",
                "Qt did not display the character-select choice");
            const QPointF point=row->mapToScene({row->width()/2,row->height()/2});
            const LPARAM position=MAKELPARAM(qRound(point.x()),qRound(point.y()));
            WindowProc(g_hMainWnd,WM_LBUTTONDOWN,MK_LBUTTON,position);
            WindowProc(g_hMainWnd,WM_LBUTTONUP,0,position);
            sync();
            auto* frame=find(find,view.rootObject(),"disconnectChooser");
            Require(frame && !frame->isVisible() && !chooser->m_show
                && GetPendingDisconnectAction()==PendingDisconnectAction::ReturnToCharSelect,
                "native pointer input on the Qt chooser failed to send and hide");
        };

        selectCharacterReturn();
        Require(peer.ReceiveExact(3)==std::vector<u8>{0xb2,0,1},"Qt chooser sent the wrong return request");
        peer.Send({0xb3,0,0});
        auto& connection=*CRagConnection::instance();
        WaitKernelPending(PacketStreamReplayAccess::Native(connection),3);
        CGameModePacketRouter router;
        RegisterDefaultGameModePacketHandlers(router);
        const auto generation=g_modeMgr.GetOperationGeneration();
        Require(mode.ProcessNetworkUpdate(connection,router,8,GetTickCount()) && connection.IsOpen()
            && GetPendingDisconnectAction()==PendingDisconnectAction::None
            && g_modeMgr.GetOperationGeneration()==generation,
            "refused Qt chooser request did not leave the map active");
        Require(!g_windowMgr.GetChatEvents().empty()
            && g_windowMgr.GetChatEvents().back().text=="The character server refused the character-select request.",
            "Qt chooser refusal did not publish the expected result");
        selectCharacterReturn();
    });
    std::cout<<"{\"case_id\":\"visible_disconnect_chooser\",\"outcome\":\"PASS\"}\n";
}
