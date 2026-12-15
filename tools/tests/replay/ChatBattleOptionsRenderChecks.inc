#include "core/SettingsIni.h"
#include "core/Globals.h"
#include <fstream>

void CheckChatBattleOptionsUi(QGuiApplication& app,QQuickView& view,QtUiState* state,
    QtUiStateAdapter& adapter,const QString& output)
{
    struct Restore {
        std::array<bool,13> flags=g_session.m_battleMsgOnOffSet;
        ServiceType service=g_serviceType;
        int folder=g_readFolderFirst;
        bool sticky=g_windowMgr.m_chatWndStickOn;
        std::filesystem::path cwd=std::filesystem::current_path(),ini=GetOpenMidgardIniPath();
        bool existed=std::filesystem::exists(ini);
        std::string bytes;
        Restore(){if(existed){std::ifstream f(ini,std::ios::binary);bytes.assign(std::istreambuf_iterator<char>(f),{});}}
        ~Restore(){g_windowMgr.RemoveAllWindows();g_session.m_battleMsgOnOffSet=flags;g_serviceType=service;g_windowMgr.m_chatWndStickOn=sticky;
            g_readFolderFirst=folder;std::filesystem::current_path(cwd);
            if(existed){std::ofstream f(ini,std::ios::binary|std::ios::trunc);f<<bytes;}
            else std::filesystem::remove(ini);}
    } restore;
    const auto language=std::filesystem::path(output.toStdString())/"options-language";
    std::filesystem::create_directories(language);
    {std::ofstream f(language/"msgstringtable.txt",std::ios::binary);
        for(int i=0;i<=1331;++i){if(i==1284)f<<"Party Member's Obtained Item Message Display#\r\n";else if(i==1291)f<<"#\r\n";else if(i==1292)f<<"COMMAND LABEL#\r\n";else f<<"FILTER LABEL "<<i<<"#\r\n";}}
    std::filesystem::current_path(language);g_readFolderFirst=1;g_serviceType=ServiceKorea;
    g_session.m_battleMsgOnOffSet.fill(true);SaveSettingsIniInt("ChatOption","0",1);
    g_windowMgr.RemoveAllWindows();g_windowMgr.m_chatWndStickOn=true;
    g_windowMgr.m_chatWndHeight=123;g_windowMgr.m_chatWndStatus=4;
    g_windowMgr.m_chatWndX=30;g_windowMgr.m_chatWndY=200;
    SaveSettingsIniInt("ChatWnd","Width",600);
    g_windowMgr.EnsureChatWindowVisible();auto* main=g_windowMgr.m_chatWnd;
    Require(main->m_x==30 && main->m_y==161 && main->m_w==600 && main->m_h==162,
        "actual render owner did not restore cached physical height before state4");
    adapter.syncChat();Frames(app,view);
    auto* restoredPanel=Find(view.rootObject(),"chatWindowPanel");
    Require(restoredPanel && qRound(restoredPanel->x())==30 && qRound(restoredPanel->y())==161
        && qRound(restoredPanel->width())==600 && qRound(restoredPanel->height())==162,
        "actual QML cached-placement geometry diverged from native owner");
    Require(view.grabWindow().save(output+"/chat-restore-placement.qml.png"),"restore Qt capture failed");
    {ArgbDibSurface dib;Require(dib.EnsureSize(view.width(),view.height()),"restore native DIB failed");
        std::fill_n(dib.GetPixels(),view.width()*view.height(),0xff181b20u);main->DrawNativeToHdc(dib.GetDC());
        const auto image=QImage(reinterpret_cast<uchar*>(dib.GetPixels()),view.width(),view.height(),view.width()*4,QImage::Format_RGB32).copy();
        Require(image.save(output+"/chat-restore-placement.native.png"),"restore native capture failed");}

    auto* bt=static_cast<UISubChatHisWnd*>(g_windowMgr.MakeWindow(UIWindowMgr::WID_SUBCHATBT));
    g_windowMgr.MakeWindow(UIWindowMgr::WID_SUBCHATST);g_windowMgr.MakeWindow(UIWindowMgr::WID_SUBCHATMINI);
    main->SetState(7);main->Move(20,100);
    Require(std::string(main->GetSourceTabLabel(0)).empty() && std::string(main->GetSourceTabLabel(1))=="COMMAND LABEL"
        && bt->GetSourceLabel()=="COMMAND LABEL" && g_windowMgr.m_subChatWndST->GetSourceLabel().empty(),
        "actual owner language labels lost positional empty/translated values");
    adapter.syncChat();Frames(app,view);
    auto* tab0=Find(view.rootObject(),"sourceChatTab0");auto* tab1=Find(view.rootObject(),"sourceChatTab1");
    auto* historyLabel0=Find(view.rootObject(),"detachedSourceLabel0");auto* historyLabel1=Find(view.rootObject(),"detachedSourceLabel1");
    auto* miniLabel0=Find(view.rootObject(),"chatMiniStLabel");auto* miniLabel1=Find(view.rootObject(),"chatMiniBtLabel");
    Require(tab0 && tab1 && historyLabel0 && historyLabel1 && miniLabel0 && miniLabel1
        && tab1->clip() && historyLabel1->clip() && miniLabel1->clip()
        && tab0->property("label").toString().isEmpty() && tab1->property("label").toString()=="COMMAND LABEL"
        && historyLabel0->property("text").toString().isEmpty() && historyLabel1->property("text").toString()=="COMMAND LABEL"
        && miniLabel0->property("text").toString().isEmpty() && miniLabel1->property("text").toString()=="COMMAND LABEL",
        "actual QML owner labels replaced empty entries or lost translation");

    const auto pointer=[&](int x,int y){
        WindowProc(g_hMainWnd,WM_LBUTTONDOWN,MK_LBUTTON,MAKELPARAM(x,y));
        WindowProc(g_hMainWnd,WM_LBUTTONUP,0,MAKELPARAM(x,y));
    };
    const auto button=main->GetLayoutDisplay().battleOptionButton;
    pointer(main->m_x+button.left+6,main->m_y+button.top);
    auto* options=g_windowMgr.m_battleMsgOptionWnd;
    Require(options && options->m_w>=336 && options->m_h==200,"actual source127 pointer failed to open139");
    const auto client=g_windowMgr.GetChatClientRect();
    Require(options->m_x==(std::min)(400+(client.right-640)/2,client.right-options->m_w) && options->m_y==200*client.bottom/480,
        "source default options UIX/UICY placement differs");
    const auto capture=[&](const QString& name){
        adapter.syncChat();Frames(app,view);
        auto* panel=Find(view.rootObject(),"chatBattleOptionsWindow");
        Require(panel && panel->isVisible() && qRound(panel->width())==options->m_w && qRound(panel->height())==200,
            "actual options QML dimensions/visibility differ");
        const auto position=panel->mapToScene(QPointF(0,0));
        Require(qRound(position.x())==options->m_x && qRound(position.y())==options->m_y,
            "actual options QML position differs from native");
        auto* first=Find(view.rootObject(),QString("battleOptionRow%1").arg(options->GetFirstRow()));
        Require(first && first->isVisible(),"actual options first row missing");
        const auto expectedLabel=QString("FILTER LABEL %1").arg(ro::chat::BattleOptionMessageIds[options->GetFirstRow()]);
        Require(QString::fromUtf8(options->GetLabel(options->GetFirstRow()).c_str())==expectedLabel,
            "actual options resource loaded the wrong positional label");
        auto* label=Find(view.rootObject(),QString("battleOptionLabel%1").arg(options->GetFirstRow()));
        Require(label && label->isVisible() && label->property("text").toString()==expectedLabel,
            "shared QML option label differs from source table");
        const auto labelBounds=label->mapRectToItem(first,label->boundingRect());
        Require(first->boundingRect().contains(labelBounds) && std::abs(labelBounds.center().y()-first->height()/2)<0.01,
            "shared option label is clipped or vertically misaligned");
        const auto rowPosition=first->mapToScene(QPointF(0,0));
        Require(qRound(rowPosition.y())==options->m_y+19,"source selected-background row offset differs");
        const auto qt=view.grabWindow().convertToFormat(QImage::Format_RGB32);
        ArgbDibSurface dib;Require(dib.EnsureSize(view.width(),view.height()),"options native DIB allocation failed");
        std::fill_n(dib.GetPixels(),view.width()*view.height(),0xff181b20u);options->DrawToHdc(dib.GetDC());
        const auto native=QImage(reinterpret_cast<uchar*>(dib.GetPixels()),view.width(),view.height(),
            view.width()*4,QImage::Format_RGB32).copy();
        if (name=="chat-options-default")
            Require(qt.copy(options->m_x,options->m_y,options->m_w,options->m_h).save(output+"/battle-filters.png"),
                "battle filter preview failed");
        const auto green=[](QRgb p){return qRed(p)<80 && qGreen(p)>70 && qGreen(p)<150 && qBlue(p)<90;};
        for(int i=0;i<8 && options->GetFirstRow()+i<13;++i){
            const int row=options->GetFirstRow()+i,x=options->m_x+30,y=options->m_y+25+i*20;
            auto* caption=Find(view.rootObject(),QString("battleOptionLabel%1").arg(row));
            Require(caption && !caption->property("truncated").toBool()
                && caption->implicitWidth() <= caption->width()
                && caption->mapRectToItem(panel,caption->boundingRect()).right() < options->GetLayout().scrollTrack.left,
                "battle option label clipped or reached the scrollbar");
            auto* modernCheck=Find(view.rootObject(),QString("battleOptionCheck%1").arg(row));
            Require(modernCheck && modernCheck->property("checked").toBool()==g_session.m_battleMsgOnOffSet[row]
                && green(native.pixel(x,y))==g_session.m_battleMsgOnOffSet[row],
                "native/Qt checkbox pixels or peer window stacking differ from session filter");
        }
        int blackQt=0,blackNative=0;
        for(int yy=options->m_y+22;yy<options->m_y+40;++yy)
            for(int xx=options->m_x+50;xx<options->m_x+240;++xx){
                const auto a=qt.pixel(xx,yy),b=native.pixel(xx,yy);
                if(qRed(a)<100 && qGreen(a)<100 && qBlue(a)<100)++blackQt;
                if(qRed(b)<60 && qGreen(b)<60 && qBlue(b)<60)++blackNative;
            }
        Require(blackQt>20 && blackNative>20,"localized option label did not paint native/Qt text pixels");
        Require(qt.save(output+"/"+name+".qml.png") && native.save(output+"/"+name+".native.png"),
            "save options render frames failed");
    };
    const auto tapOptionArrow=[&](RECT r){pointer(options->m_x+r.left+1,options->m_y+(r.top+r.bottom)/2);};
    tapOptionArrow(options->GetLayout().scrollDown);Require(options->GetFirstRow()==1,"actual options lower arrow differs");
    tapOptionArrow(options->GetLayout().scrollUp);Require(options->GetFirstRow()==0 && !GetCapture(),"actual options upper arrow/release differs");
    const auto filtersBeforeHover = g_session.m_battleMsgOnOffSet;
    const auto hoverOption = [&](int x, int y) {
        WindowProc(g_hMainWnd, WM_MOUSEMOVE, 0, MAKELPARAM(options->m_x + x, options->m_y + y));
    };
    hoverOption(50, 25);
    Require(options->GetSelectedRow() == 0, "pointer entry did not highlight the first option");
    hoverOption(50, 45);
    Require(options->GetSelectedRow() == 1, "moving within the options window did not move the highlight");
    adapter.syncChat();
    Frames(app,view);
    auto* hoveredRow = Find(view.rootObject(),"battleOptionRow1");
    Require(hoveredRow && hoveredRow->property("modelData").toMap().value("selected").toBool(),
        "Qt did not display the option under the pointer");
    hoverOption(-1, 45);
    Require(options->GetSelectedRow() == -1 && g_session.m_battleMsgOnOffSet == filtersBeforeHover,
        "pointer exit left an option highlighted or changed a filter");
    capture("chat-options-default");
    pointer(options->m_x+50,options->m_y+17);
    Require(!g_session.m_battleMsgOnOffSet[0] && options->GetSelectedRow()==0
        && LoadSettingsIniInt("ChatOption","0",-1)==1,"actual row toggle changed wrong filter or persisted early");
    const LPARAM firstOption = MAKELPARAM(options->m_x + 50, options->m_y + 17);
    WindowProc(g_hMainWnd, WM_LBUTTONDBLCLK, MK_LBUTTON, firstOption);
    WindowProc(g_hMainWnd, WM_LBUTTONUP, 0, firstOption);
    Require(!g_session.m_battleMsgOnOffSet[0] && !GetCapture(),
        "double-clicking an option toggled it a second time or left pointer capture active");
    capture("chat-options-unchecked");
    auto bar=options->GetLayout();
    const int thumbX=options->m_x+bar.scrollThumb.left+2,thumbY=options->m_y+bar.scrollThumb.top+2;
    WindowProc(g_hMainWnd,WM_LBUTTONDOWN,MK_LBUTTON,MAKELPARAM(thumbX,thumbY));
    Require(GetCapture()==g_hMainWnd && g_windowMgr.m_captureWindow==options,
        "options thumb did not acquire real OS capture");
    WindowProc(g_hMainWnd,WM_MOUSEMOVE,MK_LBUTTON,MAKELPARAM(thumbX,options->m_y+bar.scrollTrack.bottom-2));
    WindowProc(g_hMainWnd,WM_LBUTTONUP,0,MAKELPARAM(-20,-20));
    Require(options->GetFirstRow()==6 && !GetCapture() && !g_windowMgr.m_captureWindow,
        "options last blank scroll row/outside release differs");
    capture("chat-options-last-page");
    Require(!Find(view.rootObject(),"battleOptionRow13"),"source blank final row fabricated a checkbox");
    // Escape arriving through the actual common Qt editor must close options
    // before the chat editor clears its draft/focus.
    main->SetQtInputText(UINewChatWnd::InputField_Message,"options Escape preserves draft");
    main->FocusQtInput(UINewChatWnd::InputField_Message);adapter.syncChat();Frames(app,view);
    auto* editor=Find(view.rootObject(),"chatMessageEditor");Require(editor,"actual common editor missing");
    editor->forceActiveFocus();
    QKeyEvent escape(QEvent::KeyPress,Qt::Key_Escape,Qt::NoModifier);
    QCoreApplication::sendEvent(&view,&escape);Frames(app,view);
    Require(!g_windowMgr.m_battleMsgOptionWnd && main->GetInputText()=="options Escape preserves draft"
        && main->IsMessageInputActive() && LoadSettingsIniInt("ChatOption","0",-1)==0,
        "actual Qt editor Escape failed source135 save/close priority");
    main->StickOnOff(false);Require(main->GetExpansionState()==0,"options fixture detach failed");g_windowMgr.m_onBtSubChat=true;g_windowMgr.UpdateChatAuxiliaryVisibility();
    bt->Move(350,380);
    const auto detachedButton=bt->GetBattleOptionButton();
    pointer(bt->m_x+detachedButton.left+6,bt->m_y+detachedButton.top+6);
    options=g_windowMgr.m_battleMsgOptionWnd;Require(options,"actual detached option button failed");
    capture("chat-options-detached");
    g_windowMgr.DeleteWindow(main);capture("chat-options-without-main");
    const int oldX=options->m_x,oldY=options->m_y;
    WindowProc(g_hMainWnd,WM_LBUTTONDOWN,MK_LBUTTON,MAKELPARAM(oldX+70,oldY+8));
    WindowProc(g_hMainWnd,WM_CANCELMODE,0,0);
    WindowProc(g_hMainWnd,WM_MOUSEMOVE,MK_LBUTTON,MAKELPARAM(oldX+100,oldY+80));
    Require(!GetCapture() && !g_windowMgr.m_captureWindow && options->m_x==oldX && options->m_y==oldY,
        "options canceled title capture kept dragging");
    const LPARAM baseButton = MAKELPARAM(oldX + 8, oldY + 8);
    WindowProc(g_hMainWnd, WM_LBUTTONDBLCLK, MK_LBUTTON, baseButton);
    Require(!GetCapture(), "double-clicking the frame button started a title drag");
    WindowProc(g_hMainWnd, WM_LBUTTONUP, 0, baseButton);
    const LPARAM title = MAKELPARAM(oldX + 70, oldY + 8);
    WindowProc(g_hMainWnd, WM_LBUTTONDBLCLK, MK_LBUTTON, title);
    Require(GetCapture() == g_hMainWnd && g_windowMgr.m_captureWindow == options,
        "Battle Message options did not capture the pointer on title double-click");
    WindowProc(g_hMainWnd, WM_MOUSEMOVE, MK_LBUTTON, MAKELPARAM(oldX + 100, oldY + 20));
    WindowProc(g_hMainWnd, WM_LBUTTONUP, 0, MAKELPARAM(-20, -20));
    Require(!GetCapture() && !g_windowMgr.m_captureWindow
        && options->m_x == oldX + 30 && options->m_y == oldY + 12,
        "title double-click did not start a drag or release it outside the window");
    // Source dimensions remain logical when the QML scene changes scale.
    adapter.syncChat();
    state->setUiScale(1.25);Frames(app,view);
    auto* scaled=Find(view.rootObject(),"chatBattleOptionsWindow");
    const auto scaledRect=scaled->mapRectToScene(scaled->boundingRect());
    Require(qAbs(scaledRect.width()-options->m_w*1.25)<1 && qAbs(scaledRect.height()-250)<1
        && qAbs(scaledRect.x()-options->m_x*1.25)<1,"options escaped the shared Qt scale layer");
    auto* scaledHistory=Find(view.rootObject(),"detachedChatHistory1");
    auto* scaledMini=Find(view.rootObject(),"detachedChatMini");
    Require(scaledHistory && scaledMini
        && qAbs(scaledHistory->mapRectToScene(scaledHistory->boundingRect()).width()-bt->m_w*1.25)<1
        && qAbs(scaledMini->mapRectToScene(scaledMini->boundingRect()).width()-g_windowMgr.m_subChatMiniWnd->m_w*1.25)<1,
        "detached histories/mini escaped the shared chat scale layer");
    Require(view.grabWindow().save(output+"/chat-options-125.qml.png"),"save125% options frame failed");
    state->setUiScale(1.0);Frames(app,view);
    g_windowMgr.OnKeyDown(VK_ESCAPE);Require(!g_windowMgr.m_battleMsgOptionWnd,"native Escape failed without main");
    pointer(bt->m_x+detachedButton.left+6,bt->m_y+detachedButton.top+6);
    options=g_windowMgr.m_battleMsgOptionWnd;Require(options,"reopen without main failed");
    const auto close=options->GetLayout().close;
    pointer(options->m_x+close.left+6,options->m_y+close.top+6);
    Require(!g_windowMgr.m_battleMsgOptionWnd && !g_windowMgr.m_captureWindow && !GetCapture(),
        "mouse-down close135 left a deleted owner or orphaned OS capture");
    QFile result(output+"/chat-options-results.json");Require(result.open(QIODevice::WriteOnly),"options results open failed");
    result.write(QJsonDocument(QJsonObject{{"translated_label_clip",true},{"cached_restore_geometry",true},{"source_labels_empty_and_translated",true},{"filters",13},{"siege_message_id",1331},{"rows",8},{"last_first",6},
        {"native_qt_checkbox_pixels",true},{"actual_editor_escape",true},{"close_persistence",true},
        {"real_capture_cancel",true},{"mouse_close_capture",true},{"peer_stacking",true},{"scale125_geometry",true},{"absent_main",true},{"outcome","PASS"}}).toJson());
}
