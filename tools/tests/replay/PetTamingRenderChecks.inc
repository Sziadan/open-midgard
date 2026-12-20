    // Synthetic SlotMachine resources isolate the selected taming window from
    // installed game assets. The parent includes UIPetTamingDeceiveWnd.h.
    {
        Require(state!=nullptr,"pet taming Qt state is missing");
        const auto oldCwd=std::filesystem::current_path();
        const auto assets=std::filesystem::path(output.toStdString())/"pet-taming-assets";
        std::filesystem::create_directories(assets/"data"/"sprite");
        std::filesystem::current_path(assets);
        struct RestorePetTamingFixture {std::filesystem::path cwd;int scale;ro::pet::Status pet=g_session.m_petStatus;~RestorePetTamingFixture(){
            if(g_windowMgr.m_petTamingDeceiveWnd)g_windowMgr.DeleteWindow(g_windowMgr.m_petTamingDeceiveWnd);
            SetRuntimeUiScalePercent(scale);std::filesystem::current_path(cwd);g_session.m_petStatus=pet;
        }} restoreTaming{oldCwd,GetConfiguredUiScalePercent()};
        g_session.m_petStatus.actorId=0;
#include "PetTamingAssets.inc"
        const auto open=[&](u32 gid){mode.SendMsg(76,10000,gid,0);auto* w=g_windowMgr.m_petTamingDeceiveWnd;
            Require(w && w->GetTargetGid()==gid,"mode76 did not create and initialize taming owner");return w;};
        const auto captureTaming=[&](const QString& stem,UIPetTamingDeceiveWnd* w){
            const int preparedFrame=static_cast<int>(w->GetMotionTick()/w->GetDelay());
            w->PrepareDrawFrameAt(0);state->setUiScale(GetConfiguredUiScaleFactor());
            const auto afterPrepare=w->GetMotionTick();
            Require(adapter.syncGameplay(mode,RenderBackendType::LegacyDirect3D7,
                RenderBackendType::LegacyDirect3D7,-1,-1),"pet taming gameplay projection failed");
            view.requestUpdate();for(int i=0;i<6;++i){app.processEvents();QThread::msleep(20);}
            auto* qmlOwner=Find(view.rootObject(),"sourcePetTaming");
            Require(qmlOwner && qmlOwner->isVisible(),"actual Qt pet taming surface missing");
            const QVariantMap data=state->chatWindowUi().value("petTaming").toMap();
            Require(data.value("visible").toBool() && data.value("width").toInt()==w->m_w
                && data.value("height").toInt()==w->m_h && data.value("x").toInt()==w->m_x
                && data.value("y").toInt()==w->m_y && data.value("targetGid").toUInt()==w->GetTargetGid()
                && data.value("selected").toBool()==w->IsSelected() && data.value("action").toInt()==w->GetAction()
                && data.value("delay").toInt()==w->GetDelay() && data.value("destination").toInt()==w->GetDestination()
                && data.value("artwork").toString()==QString::fromStdString(w->GetArtworkUri()),
                "native/Qt pet taming state projection differs");
            const double scale=GetConfiguredUiScaleFactor();const auto bounds=qmlOwner->mapRectToScene(qmlOwner->boundingRect());
            Require(std::abs(bounds.left()-w->m_x*scale)<0.01 && std::abs(bounds.top()-w->m_y*scale)<0.01
                && std::abs(bounds.width()-w->m_w*scale)<0.01 && std::abs(bounds.height()-w->m_h*scale)<0.01,
                "native/Qt pet taming geometry differs");
            ArgbDibSurface dib;Require(dib.EnsureSize(view.width(),view.height()),"pet taming DIB allocation failed");
            std::fill_n(dib.GetPixels(),view.width()*view.height(),0xff181b20u);g_windowMgr.DrawVisibleWindowsToHdc(dib.GetDC(),true);
            auto native=QImage(reinterpret_cast<uchar*>(dib.GetPixels()),view.width(),view.height(),view.width()*4,QImage::Format_RGB32).copy();
            if(GetConfiguredUiScalePercent()!=100)native=native.scaled(qRound(native.width()*scale),qRound(native.height()*scale),
                Qt::IgnoreAspectRatio,Qt::FastTransformation).copy(0,0,view.width(),view.height());
            const auto qml=view.grabWindow().convertToFormat(QImage::Format_RGB32);
            Require(native.save(output+"/pet-taming-"+stem+".native.png") && qml.save(output+"/pet-taming-"+stem+".qml.png"),
                "pet taming native/QML frame save failed");
            const auto point=[&](int x,int y){return QPoint(UiScaleLogicalToRawCoordinate(w->m_x+x),UiScaleLogicalToRawCoordinate(w->m_y+y));};
            const auto same=[&](QPoint p,QColor color){Require(native.rect().contains(p)&&qml.rect().contains(p)
                && native.pixelColor(p)==color && qml.pixelColor(p)==color,"pet taming native/QML source artwork pixel mismatch");};
            same(point(10,10),QColor("#ffffff"));
            same(point(98+preparedFrame,128),w->GetAction()?QColor("#0000ff"):QColor("#ff0000"));
            const int markX=97+preparedFrame;
            Require(w->GetArtwork().pixels[130*196+markX+(w->GetAction()?3:2)]==0xffffffffu,
                "SPR index0 did not preserve underlying clip during flip");
            Require(w->GetMotionTick()==afterPrepare,"passive state projection or native/Qt drawing advanced animation again");
            ++frames;
        };
        auto* taming=open(0x12345678);captureTaming("idle",taming);
        const auto tickBeforeClick=taming->GetMotionTick();
        const int rawX=UiScaleLogicalToRawCoordinate(taming->m_x+98),rawY=UiScaleLogicalToRawCoordinate(taming->m_y+128);
        WindowProc(g_hMainWnd,WM_LBUTTONDOWN,MK_LBUTTON,MAKELPARAM(rawX,rawY));
        WindowProc(g_hMainWnd,WM_LBUTTONUP,0,MAKELPARAM(rawX,rawY));adapter.syncChat();app.processEvents();
        Require(taming->IsSelected()&&taming->GetAction()==1&&taming->GetDestination()==7,
            "native manager click did not select actual taming owner");captureTaming("selected",taming);
        Require(taming->GetMotionTick()>=tickBeforeClick,"first click unexpectedly reset the source animation tick");
        taming->SendMsg(nullptr,80,1,3,0);
        Require(taming->GetDestination()==3&&taming->GetDelay()==7,"failed result did not set fail destination");
        captureTaming("failed-result",taming);
        g_windowMgr.DeleteWindow(taming);SetRuntimeUiScalePercent(125);state->setUiScale(GetConfiguredUiScaleFactor());
        taming=open(0x12345679);const int sx=UiScaleLogicalToRawCoordinate(taming->m_x+98),sy=UiScaleLogicalToRawCoordinate(taming->m_y+128);
        WindowProc(g_hMainWnd,WM_LBUTTONDOWN,MK_LBUTTON,MAKELPARAM(sx,sy));WindowProc(g_hMainWnd,WM_LBUTTONUP,0,MAKELPARAM(sx,sy));
        Require(taming->IsSelected(),"125% scaled native click missed taming target");captureTaming("125-selected",taming);
        g_windowMgr.DeleteWindow(taming);

        // The extra timing tick must hold the last pose, then restart at pose zero.
        taming=open(0x12345680);
        u32 spinTime = 0;
        taming->PrepareDrawFrameAt(spinTime);
        const auto firstPose = taming->GetArtworkUri();
        for (int cycle = 0; cycle < 3; ++cycle) {
            for (int i = 1; i < 8; ++i) taming->PrepareDrawFrameAt(spinTime += 24);
            const auto lastPose = taming->GetArtworkUri();
            Require(taming->GetMotionTick() == 7 && lastPose != firstPose, "taming wheel did not advance");
            taming->PrepareDrawFrameAt(spinTime += 24);
            const auto& pixels = taming->GetArtwork().pixels;
            Require(taming->GetMotionTick() == 8 && taming->GetArtworkUri() == lastPose
                && std::any_of(pixels.begin(), pixels.end(), [](u32 p) { return p != 0; }),
                "taming wheel disappeared on the wrap tick");
            taming->PrepareDrawFrameAt(spinTime += 24);
            Require(taming->GetArtworkUri() == firstPose, "taming wheel did not restart");
        }
        g_windowMgr.DeleteWindow(taming);

        // Timer starts only when the integer motion quotient is stopped;
        // changing destination leaves the original start tick untouched.
        taming=open(0x12345681);taming->SendMsg(nullptr,80,1,3,0);
        taming->PrepareDrawFrameAt(0);
        taming->PrepareDrawFrameAt(3 * 7 * 24);
        Require(taming->GetMotionTick()/taming->GetDelay()==3,"taming animation did not reach result destination");
        taming->ProcessAt(100);Require(taming->GetStartTick()==100,"pet taming stopped-frame timer did not start");
        taming->SendMsg(nullptr,80,1,7,0);taming->ProcessAt(1000);
        Require(taming->GetStartTick()==100 && g_windowMgr.m_petTamingDeceiveWnd==taming,
            "destination change reset stale start tick or closed before reaching destination");
        taming->SendMsg(nullptr,80,1,3,0);taming->ProcessAt(2099);
        Require(g_windowMgr.m_petTamingDeceiveWnd==taming,"pet taming timer closed before 2000ms");
        taming->ProcessAt(2100);Require(!g_windowMgr.m_petTamingDeceiveWnd,"pet taming timer did not close at 2000ms");
        taming=open(0x12345682);taming->SendMsg(nullptr,80,1,0,0);
        taming->ProcessAt(0xffffff00u);taming->ProcessAt(0x6cf);
        Require(g_windowMgr.m_petTamingDeceiveWnd==taming,"taming close timer mishandled unsigned tick wrap before deadline");
        taming->ProcessAt(0x6d0);Require(!g_windowMgr.m_petTamingDeceiveWnd,"taming close timer failed across unsigned tick wrap");
        SetRuntimeUiScalePercent(100);state->setUiScale(1.0);adapter.syncChat();app.processEvents();
    }
