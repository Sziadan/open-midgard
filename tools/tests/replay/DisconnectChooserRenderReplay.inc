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

    const auto exerciseChooser=[&](CGameMode& mode,LoopbackPeer& peer,bool exitToWindows) {
        const auto action=exitToWindows?PendingDisconnectAction::ExitToWindows:PendingDisconnectAction::ReturnToCharSelect;
        const std::vector<u8> request=exitToWindows?std::vector<u8>{0x8a,1,0,0}:std::vector<u8>{0xb2,0,1};
        const std::vector<u8> refusal=exitToWindows?std::vector<u8>{0x8b,1,1,0}:std::vector<u8>{0xb3,0,0};
        const char* notice=exitToWindows?"The server refused the disconnect request."
            :"The character server refused the character-select request.";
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
        const auto selectAction=[&] {
            chooser->SetShow(1);
            sync();
            auto* row=find(find,view.rootObject(),exitToWindows?"disconnectChooserRow2":"disconnectChooserRow0");
            Require(row && row->isVisible() && row->property("modelData").toString()
                ==(exitToWindows?"Exit To Windows":"Character Select"),"Qt did not display the expected choice");
            const QPointF point=row->mapToScene({row->width()/2,row->height()/2});
            const LPARAM position=MAKELPARAM(qRound(point.x()),qRound(point.y()));
            WindowProc(g_hMainWnd,WM_LBUTTONDOWN,MK_LBUTTON,position);
            WindowProc(g_hMainWnd,WM_LBUTTONUP,0,position);
            sync();
            auto* frame=find(find,view.rootObject(),"disconnectChooser");
            Require(frame && !frame->isVisible() && !chooser->m_show
                && GetPendingDisconnectAction()==action,
                "native pointer input on the Qt chooser failed to send and hide");
        };

        g_windowMgr.EnsureChatWindowVisible();
        auto* chat=g_windowMgr.m_chatWnd;
        Require(chat!=nullptr,"could not attach the game chat transcript before refusal");
        chat->SetState(7);
        chat->Move(20,530);
        chat->Resize(650,220);
        chat->SelectSourceTab(0);
        selectAction();
        Require(peer.ReceiveExact(request.size())==request,"Qt chooser sent the wrong disconnect request");
        peer.Send(refusal);
        auto& connection=*CRagConnection::instance();
        WaitKernelPending(PacketStreamReplayAccess::Native(connection),static_cast<int>(refusal.size()));
        CGameModePacketRouter router;
        RegisterDefaultGameModePacketHandlers(router);
        const auto generation=g_modeMgr.GetOperationGeneration();
        Require(mode.ProcessNetworkUpdate(connection,router,8,GetTickCount()) && connection.IsOpen()
            && GetPendingDisconnectAction()==PendingDisconnectAction::None
            && g_modeMgr.GetOperationGeneration()==generation,
            "refused Qt chooser request did not leave the map active");
        Require(!g_windowMgr.GetChatEvents().empty()
            && g_windowMgr.GetChatEvents().back().text==notice,
            "Qt chooser refusal did not publish the expected result");
        sync();
        const auto* state=qobject_cast<QtUiState*>(adapter.stateObject());
        Require(state!=nullptr,"disconnect refusal lost the Qt state adapter");
        const auto lines=state->chatWindowLines();
        bool visibleNotice=false;
        for(qsizetype index=0;index<lines.size();++index) {
            const auto* row=find(find,view.rootObject(),QStringLiteral("sourceChatRow%1").arg(index));
            if(row && row->isVisible() && row->property("text").toString()==QString::fromLatin1(notice)) {
                visibleNotice=true;
                break;
            }
        }
        Require(visibleNotice,"disconnect refusal did not appear in the visible Qt transcript");
        selectAction();
    };
    MapToLoginModeHandoffReplay([&](CGameMode& mode,LoopbackPeer& peer) {
        exerciseChooser(mode,peer,false);
    });

    SetCase("visible_exit_chooser","PK03.03","visible-018a-018b",
        "Qt chooser pointer -> production socket -> mode loop termination");
    ReplayModeQuitQueue quitQueue;
    auto& connection=*CRagConnection::instance();
    LoopbackPeer peer(connection);
    bool retired=false;
    int frames=0;
    struct ExitMode final : CGameMode {
        std::function<void(CGameMode&)> run;
        bool& retired;
        ExitMode(std::function<void(CGameMode&)> frame,bool& exited)
            : run(std::move(frame)),retired(exited) {}
        void OnInit(const char*) override {}
        void OnExit() override {retired=true;}
        int OnRun() override {run(*this);return 1;}
    };
    ModeRunServices services;
    services.presentLoading=[](const char*,float){};
    services.createMode=[&](int type)->CMode* {
        Require(type==1,"accepted quit requested another mode");
        return new ExitMode([&](CGameMode& mode) {
            Require(++frames==1,"accepted quit did not stop the mode loop");
            exerciseChooser(mode,peer,true);
            Require(peer.ReceiveExact(4)==std::vector<u8>{0x8a,1,0,0} && connection.IsOpen(),
                "exit retry did not leave the connection open pending acceptance");
            CGameModePacketRouter router;
            RegisterDefaultGameModePacketHandlers(router);
            const auto generation=g_modeMgr.GetOperationGeneration();
            peer.Send({0x8b,1,0});
            WaitKernelPending(PacketStreamReplayAccess::Native(connection),3);
            Require(mode.ProcessNetworkUpdate(connection,router,8,GetTickCount()) && connection.IsOpen()
                && GetPendingDisconnectAction()==PendingDisconnectAction::ExitToWindows
                && g_modeMgr.GetOperationGeneration()==generation,
                "partial exit acknowledgment terminated the session");
            peer.Send({0});
            WaitKernelPending(PacketStreamReplayAccess::Native(connection),1);
            Require(!mode.ProcessNetworkUpdate(connection,router,8,GetTickCount()) && !connection.IsOpen()
                && GetPendingDisconnectAction()==PendingDisconnectAction::None
                && g_modeMgr.GetOperationGeneration()==generation+1
                && g_modeMgr.GetLastOperation()==ModeOperationKind::Quit,
                "accepted exit did not disconnect and clear the pending action");
        },retired);
    };
    g_modeMgr.Run(1,"prontera.rsw",&services);
    Require(retired && frames==1,"accepted exit did not retire the game mode exactly once");
    g_windowMgr.RemoveAllWindows();
    std::cout<<"{\"case_id\":\"visible_disconnect_chooser\",\"outcome\":\"PASS\"}\n";
}
