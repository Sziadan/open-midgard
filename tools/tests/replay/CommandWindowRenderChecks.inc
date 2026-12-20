#include "ui/UIChooseWnd.h"
#include "ui/UICommandListWnd.h"
#include "ui/UISayDialogWnd.h"
#include "ui/UICompanionSkillListWnd.h"
#include "ui/UITransBalloonText.h"
#include "core/SourceCommandListTables.h"
#include "ui/UiScale.h"
#include "main/WinMain.h"
#include "gamemode/Mode.h"
#include <QBuffer>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QQuickItem>
#include <QThread>
#include <filesystem>
#include <fstream>

void CheckCommandWindowUi(QGuiApplication& app,QQuickView& view,QtUiState* state,
    CGameMode& mode,QtUiStateAdapter& adapter,const QString& output)
{
    Require(state!=nullptr,"command list Qt state is missing");
    InventoryTabViewportFixture viewport;viewport.Create("command-window");
    g_windowMgr.RemoveAllWindows();
    struct Restore {
        int scale=GetConfiguredUiScalePercent(),folder=g_readFolderFirst,codePage=g_codePage;
        int battle=g_session.m_isBattle;
        bool multi=g_multiLang;
        ServiceType service=g_serviceType;
        decltype(g_session.m_cmdOnOffSet) flags=g_session.m_cmdOnOffSet;
        std::filesystem::path cwd=std::filesystem::current_path();
        ~Restore(){g_windowMgr.RemoveAllWindows();g_session.m_cmdOnOffSet=std::move(flags);g_serviceType=service;
            g_readFolderFirst=folder;g_codePage=codePage;g_multiLang=multi;g_session.m_isBattle=battle;SetRuntimeUiScalePercent(scale);std::filesystem::current_path(cwd);}
    } restore;

    const auto assets=std::filesystem::path(output.toStdString())/"command-window-assets";
    std::filesystem::create_directories(assets/"source-bitmaps");
    const std::string encodedUi="\xC0\xAF\xC0\xFA\xC0\xCE\xC5\xCD\xC6\xE4\xC0\xCC\xBD\xBA";
    const std::string sourceDirectory="texture\\"+encodedUi+"\\basic_interface";
#if RO_PLATFORM_WINDOWS
    const auto texture=(assets.string()+"\\texture");
    const auto language=(texture+"\\"+encodedUi);
    const auto legacy=(language+"\\basic_interface");
    Require(CreateDirectoryA(texture.c_str(),nullptr) || GetLastError()==ERROR_ALREADY_EXISTS,"command texture fixture directory failed");
    Require(CreateDirectoryA(language.c_str(),nullptr) || GetLastError()==ERROR_ALREADY_EXISTS,"command source-key fixture directory failed");
    Require(CreateDirectoryA(legacy.c_str(),nullptr) || GetLastError()==ERROR_ALREADY_EXISTS,"command basic_interface fixture directory failed");
#else
    std::string legacy=assets.string()+"/"+sourceDirectory;
    std::replace(legacy.begin(),legacy.end(),'\\','/');std::filesystem::create_directories(legacy);
#endif
    struct BitmapFixture {const char* name;int width,height;const char* color;};
    const std::array<BitmapFixture,19> bitmaps{{
        {"tab_cmd_01.bmp",20,132,"#ac342c"},{"tab_cmd_02.bmp",20,132,"#286c9c"},{"tab_cmd_03.bmp",20,132,"#7c5820"},
        {"sys_base_off.bmp",11,11,"#9c3030"},{"sys_base_on.bmp",11,11,"#d05050"},
        {"sys_mini_off.bmp",11,11,"#207c90"},{"sys_mini_on.bmp",11,11,"#40a0c0"},
        {"sys_close_off.bmp",11,11,"#308040"},{"sys_close_on.bmp",11,11,"#50b060"},
        {"grp_offline.bmp",8,8,"#b040a0"},{"grp_online.bmp",8,8,"#40b0c0"},
        {"titlebar_left.bmp",12,17,"#d24240"},{"titlebar_mid.bmp",12,17,"#42d240"},{"titlebar_right.bmp",12,17,"#4042d2"},
        {"itemwin_left.bmp",8,8,"#d2d240"},{"itemwin_right.bmp",8,8,"#42d2d2"},
        {"btnbar_left.bmp",21,21,"#c040c0"},{"btnbar_mid.bmp",21,21,"#40c0a0"},{"btnbar_right.bmp",21,21,"#c08040"}
    }};
    for(const auto& spec:bitmaps){
        QImage image(spec.width,spec.height,QImage::Format_RGB32);image.fill(QColor(spec.color));
        QByteArray bytes;QBuffer buffer(&bytes);buffer.open(QIODevice::WriteOnly);
        Require(image.save(&buffer,"BMP"),"command bitmap fixture encoding failed");
        {std::ofstream file(assets/"source-bitmaps"/spec.name,std::ios::binary);file.write(bytes.constData(),bytes.size());
            Require(file.good(),"command bitmap fixture archive copy failed");}
#if RO_PLATFORM_WINDOWS
        const auto path=legacy+"\\"+spec.name;
        const auto file=CreateFileA(path.c_str(),GENERIC_WRITE,0,nullptr,CREATE_ALWAYS,FILE_ATTRIBUTE_NORMAL,nullptr);
        Require(file!=INVALID_HANDLE_VALUE,"command source-key bitmap open failed");DWORD count=0;
        const bool wrote=WriteFile(file,bytes.constData(),DWORD(bytes.size()),&count,nullptr)!=0;CloseHandle(file);
        Require(wrote && count==DWORD(bytes.size()),"command source-key bitmap write failed");
#else
        std::ofstream file(std::filesystem::path(legacy)/spec.name,std::ios::binary);
        file.write(bytes.constData(),bytes.size());Require(file.good(),"command source-key bitmap write failed");
#endif
    }
    {
        std::ofstream messages(assets/"msgstringtable.txt",std::ios::binary);
        for(int i=0;i<=787;++i)messages<<(i==787?"COMMAND HOVER HELP FIXTURE":"")<<"#\r\n";
        Require(messages.good(),"command help fixture message table failed");
    }
    g_readFolderFirst = 1;
    const auto* potion = g_ttemmgr.GetMetadata(501);
    Require(potion && potion->identifiedDisplayName == "Red Potion",
        "command render fixture must load the identified item table before changing the asset folder");
    std::filesystem::current_path(assets);g_codePage=65001;g_serviceType=ServiceKorea;
    SetRuntimeUiScalePercent(100);
    g_session.m_cmdOnOffSet.clear();
    for(const auto& item:ro::chat::SourceCommandToggles)g_session.m_cmdOnOffSet.push_back({item.value==134?1:0,item.value});

    Require(g_modeMgr.GetCurrentMode() == &mode, "command hover fixture requires a live CGameMode owner");
    g_windowMgr.OnQtKeyDown('Y', true, true, false);
    Require(!g_windowMgr.m_commandListWnd, "Ctrl+Alt+Y opened the command list");
    Require(g_windowMgr.OnQtKeyDown('Y', true, false, false) && g_windowMgr.m_commandListWnd,
        "Qt Alt+Y did not open the command list");
    Require(g_windowMgr.OnQtKeyDown('Y', true, false, false) && !g_windowMgr.m_commandListWnd,
        "Qt Alt+Y did not close the command list");

#if RO_PLATFORM_WINDOWS
    BYTE originalKeys[256]{};
    Require(GetKeyboardState(originalKeys) != 0, "could not read native modifier state");
    BYTE altKeys[256]{};
    altKeys[VK_MENU] = 0x80;
    Require(SetKeyboardState(altKeys) != 0, "could not set native Alt modifier");
    WindowProc(g_hMainWnd, WM_SYSKEYDOWN, 'Y', 0x20000001);
    Require(SetKeyboardState(originalKeys) != 0, "could not restore native modifier state");
#else
    ReplayModifier(VK_MENU, true);
    WindowProc(g_hMainWnd, WM_SYSKEYDOWN, 'Y', 0x20000001);
    ReplayModifier(VK_MENU, false);
#endif
    auto* window = dynamic_cast<UICommandListWnd*>(g_windowMgr.m_commandListWnd);
    Require(window && window->m_show && window->m_w==250 && window->GetVisibleRows().size()==16,
        "native Alt+Y did not open the expected command list");
    Require(window->GetTab()->GetBitmap().IsValid() && window->GetIndicatorBitmap(true).IsValid()
        && window->GetIndicatorBitmap(false).IsValid() && window->GetFramePieces().size()>20,
        "command source-key bitmaps were not loaded by the native controller");

    const auto pointer=[&](UINT msg,int x,int y){
        WindowProc(g_hMainWnd,msg,msg==WM_LBUTTONDOWN || (msg==WM_MOUSEMOVE && g_windowMgr.m_captureWindow)?MK_LBUTTON:0,
            MAKELPARAM(UiScaleLogicalToRawCoordinate(x),UiScaleLogicalToRawCoordinate(y)));
    };
    const auto click=[&](int x,int y){pointer(WM_LBUTTONDOWN,x,y);pointer(WM_LBUTTONUP,x,y);};
    const auto wheel=[&](int x,int y,int delta){POINT screen{UiScaleLogicalToRawCoordinate(x),UiScaleLogicalToRawCoordinate(y)};
#if RO_PLATFORM_WINDOWS
        Require(ClientToScreen(g_hMainWnd,&screen)!=FALSE,"command wheel client-to-screen conversion failed");
#endif
        WindowProc(g_hMainWnd,WM_MOUSEWHEEL,MAKEWPARAM(0,static_cast<WORD>(static_cast<short>(delta))),MAKELPARAM(screen.x,screen.y));};

    int frames=0;
    const auto render=[&](const QString& name){
        state->setUiScale(GetConfiguredUiScaleFactor());adapter.syncChat();
        view.requestUpdate();for(int i=0;i<6;++i){app.processEvents();QThread::msleep(20);}
        auto* owner=Find(view.rootObject(),"sourceCommandList");
        Require(owner && owner->isVisible(),"actual QML command-list owner missing");
        const auto bounds=owner->mapRectToScene(owner->boundingRect());const double scale=GetConfiguredUiScaleFactor();
        Require(std::abs(bounds.left()-window->m_x*scale)<0.01 && std::abs(bounds.top()-window->m_y*scale)<0.01
            && std::abs(bounds.width()-window->m_w*scale)<0.01 && std::abs(bounds.height()-window->m_h*scale)<0.01,
            "actual command-list native/QML owner geometry differs");
        const auto data=state->chatWindowUi().value("commandList").toMap();
        Require(data.value("framePieces").toList().size()==static_cast<int>(window->GetFramePieces().size()),
            "actual QML frame-piece projection differs from native frame");
        ArgbDibSurface dib;Require(dib.EnsureSize(view.width(),view.height()),"command native DIB allocation failed");
        std::fill_n(dib.GetPixels(),view.width()*view.height(),0xff181b20u);g_windowMgr.DrawVisibleWindowsToHdc(dib.GetDC(),true);
        QImage native=QImage(reinterpret_cast<uchar*>(dib.GetPixels()),view.width(),view.height(),view.width()*4,QImage::Format_RGB32).copy();
        if(GetConfiguredUiScalePercent()!=100)native=native.scaled(qRound(native.width()*scale),qRound(native.height()*scale),
            Qt::IgnoreAspectRatio,Qt::FastTransformation).copy(0,0,view.width(),view.height());
        const QImage qml=view.grabWindow().convertToFormat(QImage::Format_RGB32);
        Require(native.save(output+"/"+name+".native.png") && qml.save(output+"/"+name+".qml.png"),
            "command native/QML frame save failed");
        const auto sample=[&](int x,int y){return QPoint(UiScaleLogicalToRawCoordinate(x),UiScaleLogicalToRawCoordinate(y));};
        const auto same=[&](QPoint p,const QColor& expected,const char* what){
            Require(native.rect().contains(p) && qml.rect().contains(p),"command frame sample outside viewport");
            if(native.pixelColor(p)!=expected){
                throw std::runtime_error((std::string("command native ")+what+" source pixel mismatch: native="
                    +native.pixelColor(p).name().toStdString()
                    +" expected="+expected.name().toStdString()).c_str());
            }
        };
        Require(qml.pixelColor(sample(window->m_x+16, window->m_y+8))==QColor("#3967ab"),
            "command list Qt title is not the modern chrome");
        same(sample(window->m_x+1,window->m_y+1),QColor("#d24240"),"title-left art");
        same(sample(window->m_x+22,window->m_y+30),QColor("white"),"inner body fill");
        same(sample(window->m_x+2,window->m_y+151),QColor("#d2d240"),"left side art");
        const QColor tabColor=window->GetTab()->m_state==0?QColor("#ac342c"):
            window->GetTab()->m_state==1?QColor("#286c9c"):QColor("#7c5820");
        same(sample(window->m_x+10,window->m_y+20),tabColor,"active tab art");
        same(sample(window->m_x+24,window->m_y+window->m_h-1),QColor("#40c0a0"),"bottom mid art");
        if(window->GetCurrentItem()>=0){
            const auto rows=window->GetVisibleRows();
            const auto row=std::find_if(rows.begin(),rows.end(),[&](const auto& item){return item.index==window->GetCurrentItem();});
            if(row!=rows.end())same(sample(window->m_x+row->x,window->m_y+row->y+2),QColor("#808080"),"selected-row border");
            if(row!=rows.end() && row->hasIndicator){
                const auto& indicator=window->GetIndicatorBitmap(row->on);
                same(sample(window->m_x+row->x+2+indicator.width/2,window->m_y+row->y+5+indicator.height/2),
                    QColor(row->on?"#40b0c0":"#b040a0"),"toggle indicator");
            }
        }
        ++frames;
    };

    const int windowX=window->m_x,windowY=window->m_y;
    click(windowX+55,windowY+25);
    Require(window->GetTab()->m_state==0 && window->GetCurrentItem()==0,
        "native manager input did not select the first toggle row");
    auto toggles=window->GetVisibleRows();
    Require(!toggles.empty() && toggles.front().hasIndicator && toggles.front().index==0
        && toggles.front().value==ro::chat::SourceCommandToggles[0].value,
        "first matching native toggle indicator missing");
    render("command-toggle-selected");

    click(windowX+5,windowY+17+45);
    Require(window->GetTab()->m_state==1,"native manager input did not select action tab");
    wheel(windowX+window->m_w-8,windowY+30,-120);
    Require(window->GetOffset()>0 && window->GetVisibleRows().front().index==2*window->GetOffset(),
        "native manager wheel did not scroll the action table");
    render("command-actions-scrolled");

    click(windowX+5,windowY+17+90);g_serviceType=ServiceBrazil;g_codePage=1252;
    Require(window->GetTab()->m_state==2 && window->GetTitle()=="Lista de Comandos",
        "Brazil window-tab title/state fixture differs");
    render("command-brazil-windows");

    const auto checkRows = [&](int tab, const auto& table) {
        click(windowX + 5, windowY + 17 + tab * 45 + 1);
        Require(window->GetTab()->m_state == tab, "command row audit did not select its tab");
        for (const int offset : {0, 4}) {
            window->SendMsg(nullptr, 7, offset - window->GetOffset(), 0, 0);
            adapter.syncChat();
            app.processEvents();
            const auto rows = window->GetVisibleRows();
            const auto projected = state->chatWindowUi().value("commandList").toMap().value("rows").toList();
            const auto expectedCount = (std::min)(std::size_t{16}, std::size(table) - 2 * offset);
            Require(window->GetOffset() == offset && rows.size() == expectedCount
                && projected.size() == static_cast<qsizetype>(expectedCount),
                "command row audit found a missing or padded row");
            auto* panel = Find(view.rootObject(), "sourceCommandList");
            Require(panel != nullptr, "command row audit lost its QML panel");
            for (std::size_t position = 0; position < expectedCount; ++position) {
                const auto index = 2 * offset + position;
                const auto& expected = table[index];
                const auto& row = rows[position];
                const QString caption = QString::fromLatin1(expected.caption);
                const auto projection = projected[static_cast<qsizetype>(position)].toMap();
                Require(row.index == static_cast<int>(index) && row.value == expected.value
                    && QString::fromStdString(row.caption) == caption
                    && projection.value("index").toInt() == row.index
                    && projection.value("value").toInt() == expected.value
                    && projection.value("caption").toString() == caption,
                    "native or projected command row disagreed with the reviewed order or caption");
                auto* delegate = Find(panel, QStringLiteral("sourceCommandListRow%1").arg(row.index));
                Require(delegate && delegate->isVisible() && delegate->x() == row.x && delegate->y() == row.y,
                    "QML command row did not preserve native placement");
                const auto children = delegate->childItems();
                Require(std::any_of(children.begin(), children.end(), [&](auto* item) {
                    return item->isVisible() && item->property("text").toString() == caption;
                }), "QML command row did not render its reviewed caption");
            }
        }
    };
    g_serviceType = ServiceAmerica;
    g_codePage = 65001;
    checkRows(0, ro::chat::SourceCommandToggles);
    checkRows(1, ro::chat::SourceCommandActions);
    checkRows(2, ro::chat::SourceCommandWindows);
    g_serviceType = ServiceBrazil;
    g_codePage = 1252;
    checkRows(2, ro::chat::SourceCommandWindowsBrazil);
    window->SendMsg(nullptr, 7, -window->GetOffset(), 0, 0);

    auto* basicInfo = g_windowMgr.MakeWindow(UIWindowMgr::WID_BASICINFOWND);
    Require(basicInfo && !g_windowMgr.m_optionWnd, "command destination fixture requires Basic Info and closed Options");
    const auto windowRows = window->GetVisibleRows();
    const auto option = std::find_if(windowRows.begin(), windowRows.end(), [](const auto& row) {
        return row.value == 'O';
    });
    Require(option != windowRows.end(), "Options destination is missing from the regional window table");
    click(window->m_x + option->x + 5, window->m_y + option->y + 5);
    Require(g_windowMgr.m_optionWnd && window->GetCurrentItem() == option->index,
        "clicking the Options row did not open its destination and select the row");
    g_windowMgr.OnQtKeyDown('Y', true, false, false);
    Require(g_windowMgr.m_commandListWnd == window && g_windowMgr.m_optionWnd,
        "Alt+Y changed window state while Options was active");
    g_windowMgr.DeleteWindow(g_windowMgr.m_optionWnd);

    const auto checkKeyboardState = [&] {
        Require(g_windowMgr.m_commandListWnd == window && window->GetCurrentItem() == option->index
            && window->GetTab()->m_state == 2 && window->GetOffset() == 0 && !g_windowMgr.m_optionWnd,
            "keyboard input closed the command list, moved its row, or reopened Options");
    };
    for (const int key : {VK_RETURN, VK_ESCAPE, VK_UP, VK_DOWN}) {
        window->OnKeyDown(key);
        checkKeyboardState();
        WindowProc(g_hMainWnd, WM_KEYDOWN, key, 1);
        WindowProc(g_hMainWnd, WM_KEYUP, key, 0xc0000001);
        checkKeyboardState();
        g_windowMgr.DeleteWindow(g_windowMgr.m_chooseWnd);
        g_windowMgr.OnQtKeyDown(key, false, false, false);
        checkKeyboardState();
        g_windowMgr.DeleteWindow(g_windowMgr.m_chooseWnd);
    }
    g_windowMgr.DeleteWindow(basicInfo);

    mode.ProcessHelpBalloon(mode.GetHelpBalloonTick()+100);g_windowMgr.OnProcess();
    click(windowX+5,windowY+17+1);
    wheel(windowX+window->m_w-8,windowY+30,120);
    pointer(WM_MOUSEMOVE,windowX+55,windowY+25);
    auto* help=mode.GetHelpBalloon();
    Require(window->GetTab()->m_state==0 && help && !help->GetDisplayLines().empty()
        && help->GetDisplayLines().front().find("COMMAND HOVER HELP FIXTURE")!=std::string::npos,
        "native manager hover did not create the expected source help balloon");
    render("command-hover-help");
    auto* helpItem=Find(view.rootObject(),"sourceHelpBalloon");
    Require(helpItem && helpItem->isVisible(),"actual QML source help balloon missing");

    SetRuntimeUiScalePercent(125);render("command-125-percent");
    auto* close=window->GetButtons()[1];pointer(WM_MOUSEMOVE,close->m_x+1,close->m_y+1);
    Require(mode.GetHelpBalloon() && mode.GetHelpBalloon()->GetLines().front()=="Alt+Y","native close-button tooltip was not created");
    render("command-close-tooltip");
    auto* scroll=window->GetScrollControl();auto bar=window->GetScrollBar();
    const int thumbX=scroll->m_x+4,thumbY=scroll->m_y+bar.ThumbStart()+1;
    pointer(WM_LBUTTONDOWN,thumbX,thumbY);
    Require(g_windowMgr.m_captureWindow==scroll && GetCapture()==g_hMainWnd,"actual command scrollbar did not acquire native capture");
    pointer(WM_MOUSEMOVE,thumbX,thumbY+600);Require(window->GetOffset()==4,"captured command thumb did not clamp outside client");
    pointer(WM_LBUTTONUP,thumbX,thumbY+600);Require(!g_windowMgr.m_captureWindow && GetCapture()!=g_hMainWnd,"outside release retained command capture");
    bar=window->GetScrollBar();pointer(WM_LBUTTONDOWN,thumbX,scroll->m_y+bar.ThumbStart()+1);
    WindowProc(g_hMainWnd,WM_CANCELMODE,0,0);Require(!g_windowMgr.m_captureWindow && GetCapture()!=g_hMainWnd,"cancel mode retained command descendant capture");
    const int offset=window->GetOffset();pointer(WM_MOUSEMOVE,thumbX,thumbY-300);Require(window->GetOffset()==offset,"cancelled command thumb continued dragging");
    pointer(WM_LBUTTONDOWN,thumbX,scroll->m_y+bar.ThumbStart()+1);window->SendMsg(nullptr,6,135,0,0);
    Require(!g_windowMgr.m_commandListWnd && !g_windowMgr.m_captureWindow && GetCapture()!=g_hMainWnd,"captured command owner deletion retained native capture");
    adapter.syncChat();Require(state->chatWindowUi().value("commandList").toMap().isEmpty(),"deleted command owner retained Qt projection");

    SetRuntimeUiScalePercent(100);
    state->setUiScale(1.0);
    {
        auto* say = static_cast<UISayDialogWnd*>(g_windowMgr.MakeWindow(UIWindowMgr::WID_SAYDIALOGWND));
        Require(say, "say scrollbar render needs the real dialogue owner");
        // Keep the pixel sample clear of the fixture's chat and cart overlays.
        say->Move(30, 160);
        say->Resize(360, 110);
        say->AppendText(42, "^112233Find ^nItemID^501A now");
        const auto itemRows = say->GetDisplayText();
        Require(itemRows == "^112233Find \r\n^112233Red Potion\r\n^112233 now",
            ("say marker resolved unexpected rows: " + itemRows).c_str());
        Require(adapter.syncGameplay(mode, RenderBackendType::LegacyDirect3D7,
            RenderBackendType::LegacyDirect3D7, 0, 0)
            && state->sayDialogText().contains(QStringLiteral("Red Potion"))
            && !state->sayDialogText().contains(QStringLiteral("^nItemID^")),
            "Qt say projection must receive the resolved item row");
        say->ClearText();
        g_multiLang = true;
        say->AppendText(42, "|a2\xF0");
        g_multiLang = restore.multi;
        Require(adapter.syncGameplay(mode, RenderBackendType::LegacyDirect3D7,
            RenderBackendType::LegacyDirect3D7, 0, 0)
            && state->sayDialogText().contains(QString::fromUtf8("\xC4\x9F"))
            && !state->sayDialogText().contains(QStringLiteral("|a2")),
            "Qt say projection must receive the decoded Turkish character without its marker");
        say->ClearText();
        say->AppendText(42, "One\r\nTwo\r\nThree\r\nFour\r\nFive\r\nSix\r\nSeven");
        const RECT rail = say->GetScrollRect();
        const int thumbX = rail.left + 5;
        const auto pressSayThumb = [&] {
            pointer(WM_LBUTTONDOWN, thumbX, rail.top + say->GetScrollBar().ThumbStart() + 1);
            Require(g_windowMgr.m_captureWindow == say && GetCapture() == g_hMainWnd,
                "say thumb must acquire manager and Windows capture");
        };
        pressSayThumb();
        pointer(WM_MOUSEMOVE, thumbX, rail.bottom + 80);
        pointer(WM_LBUTTONUP, thumbX, rail.bottom + 80);
        Require(!g_windowMgr.m_captureWindow && GetCapture() != g_hMainWnd
            && say->GetScrollBar().position == say->GetScrollBar().maximum,
            "say thumb must clamp and release outside the viewer");
        pressSayThumb();
        WindowProc(g_hMainWnd, WM_CANCELMODE, 0, 0);
        Require(!g_windowMgr.m_captureWindow && GetCapture() != g_hMainWnd,
            "say thumb must release on native cancel");

        Require(adapter.syncGameplay(mode, RenderBackendType::LegacyDirect3D7,
            RenderBackendType::LegacyDirect3D7, 0, 0), "say render state sync failed");
        view.requestUpdate();
        for (int i = 0; i < 6; ++i) {
            app.processEvents();
            QThread::msleep(20);
        }
        auto* thumb = Find(view.rootObject(), "sayDialogScrollThumb");
        Require(thumb && thumb->isVisible(), "passive Qt say scrollbar is missing its thumb");
        const QPoint pixel(thumbX, rail.top + say->GetScrollBar().ThumbStart() + 2);
        ArgbDibSurface sayDib;
        Require(sayDib.EnsureSize(view.width(), view.height()), "say native DIB allocation failed");
        std::fill_n(sayDib.GetPixels(), view.width() * view.height(), 0xff181b20u);
        say->DrawNativeFrame(sayDib.GetDC());
        const QImage nativeSay = QImage(reinterpret_cast<uchar*>(sayDib.GetPixels()), view.width(),
            view.height(), view.width() * 4, QImage::Format_RGB32);
        const QImage qtSay = view.grabWindow().convertToFormat(QImage::Format_RGB32);
        Require(nativeSay.save(output + "/say-scroll.native.png") && qtSay.save(output + "/say-scroll.qml.png"),
            "say scrollbar capture pair could not be saved");
        const auto projectedThumb = thumb->mapRectToScene(thumb->boundingRect());
        Require(projectedThumb.contains(pixel), "Qt say thumb is offset from native geometry");
        const std::string colors = nativeSay.pixelColor(pixel).name().toStdString() + " / "
            + qtSay.pixelColor(pixel).name().toStdString();
        Require(nativeSay.rect().contains(pixel) && qtSay.rect().contains(pixel)
            && nativeSay.pixelColor(pixel) == QColor("#b8b8b8") && qtSay.pixelColor(pixel) == QColor("#729bd1"),
            ("native and Qt must paint the say thumb at the same source position, got " + colors).c_str());

        g_windowMgr.EnsureChatWindowVisible();
        auto* chat = g_windowMgr.m_chatWnd;
        chat->SetState(7);
        chat->Move(say->m_x + 40, say->m_y - 10);
        chat->SetWindowFocused(true);
        const auto checkOverlap = [&](bool sayOnTop) {
            Require(adapter.syncGameplay(mode, RenderBackendType::LegacyDirect3D7,
                RenderBackendType::LegacyDirect3D7, pixel.x(), pixel.y()), "say overlap state sync failed");
            Require(state->sayDialogAboveChat() == sayOnTop
                && g_windowMgr.IsQtChatPointerTarget(pixel.x(), pixel.y()) == !sayOnTop,
                "say overlap paint order and chat pointer gate must agree");
            view.requestUpdate();
            for (int i = 0; i < 10; ++i) {
                app.processEvents();
                QThread::msleep(20);
            }
            const auto frame = view.grabWindow();
            Require(frame.rect().contains(pixel)
                && (frame.pixelColor(pixel) == QColor("#729bd1")) == sayOnTop,
                "the overlap pixel must show the thumb exactly when the say viewer is on top");
            Require(frame.save(output + (sayOnTop ? "/say-stack.dialog.png" : "/say-stack.chat.png")),
                "say overlap capture could not be saved");
        };
        checkOverlap(false);
        click(say->m_x + 5, say->m_y + 5);
        checkOverlap(true);
        pressSayThumb();
        pointer(WM_LBUTTONUP, thumbX, pixel.y());
        click(say->m_x + say->m_w + 20, pixel.y());
        checkOverlap(false);
        g_windowMgr.DeleteWindow(chat);

        pressSayThumb();
        g_windowMgr.DeleteWindow(say);
        Require(!g_windowMgr.m_captureWindow && GetCapture() != g_hMainWnd,
            "deleting the captured say owner must release Windows capture");
        adapter.syncGameplay(mode, RenderBackendType::LegacyDirect3D7, RenderBackendType::LegacyDirect3D7, 0, 0);
        Require(state->sayDialogScroll().isEmpty(), "retired say owner retained its Qt scrollbar");
    }

    const auto savedSkills = g_session.GetHomunSkillItems();
    g_session.ClearHomunSkillItems();
    for (int id : {8001, 8002, 8003}) {
        PLAYER_SKILL_INFO skill{};
        skill.SKID = id;
        skill.level = 1;
        skill.m_isValid = true;
        skill.skillName = "Companion skill";
        g_session.SetHomunSkillItem(skill);
    }
    const std::array<BitmapFixture, 3> controls{{
        {"scroll0up.bmp", 13, 13, "#705010"},
        {"scroll0bar_mid.bmp", 13, 4, "#108070"},
        {"btn_resize.bmp", 13, 13, "#704080"}
    }};
    for (const auto& spec : controls) {
        QImage bitmap(spec.width, spec.height, QImage::Format_RGB32);
        bitmap.fill(QColor(spec.color));
        Require(bitmap.save(QString::fromStdString((assets / spec.name).string())), "companion control bitmap fixture failed");
    }
    auto* companion = static_cast<UICompanionSkillListWnd*>(g_windowMgr.MakeWindow(UIWindowMgr::WID_HOMUNSKILLLISTWND));
    Require(companion && companion->GetSkinPieces().size() > 20, "companion list did not load the source-key frame");
    companion->Resize(280, 120);
    companion->Move(30, 40);
    adapter.syncChat();
    view.requestUpdate();
    for (int i = 0; i < 6; ++i) { app.processEvents(); QThread::msleep(20); }
    ArgbDibSurface companionDib;
    Require(companionDib.EnsureSize(view.width(), view.height()), "companion native DIB allocation failed");
    std::fill_n(companionDib.GetPixels(), view.width() * view.height(), 0xff181b20u);
    g_windowMgr.DrawVisibleWindowsToHdc(companionDib.GetDC(), true);
    const QImage nativeCompanion = QImage(reinterpret_cast<uchar*>(companionDib.GetPixels()), view.width(),
        view.height(), view.width() * 4, QImage::Format_RGB32).copy();
    const QImage qtCompanion = view.grabWindow().convertToFormat(QImage::Format_RGB32);
    const auto checkCompanionPixel = [&](int x, int y, const char* color) {
        const QPoint point(companion->m_x + x, companion->m_y + y);
        Require(nativeCompanion.pixelColor(point) == QColor(color),
            "companion native frame or control bitmap differs");
    };
    Require(qtCompanion.pixelColor(QPoint(companion->m_x + 16, companion->m_y + 8)) == QColor("#3967ab"),
        "companion skill list Qt title is not the modern chrome");
    checkCompanionPixel(1, 1, "#d24240");
    checkCompanionPixel(1, 30, "#d2d240");
    checkCompanionPixel(2, 115, "#c040c0");
    checkCompanionPixel(254, 5, "#207c90");
    checkCompanionPixel(271, 18, "#705010");
    checkCompanionPixel(271, 45, "#108070");
    checkCompanionPixel(271, 110, "#704080");
    Require(nativeCompanion.save(output + "/companion-list.native.png")
        && qtCompanion.save(output + "/companion-list.qml.png"), "companion frame save failed");
    g_windowMgr.CloseCompanionWindows(true);
    g_session.ClearHomunSkillItems();
    for (const auto& skill : savedSkills) g_session.SetHomunSkillItem(skill);
    {
        UIFrameWnd frame;
        UIFrameWnd peers[2];
        auto& neighbor = peers[0];
        auto& second = peers[1];
        struct RestoreSnapFixture {
            UIWindow* first;
            UIWindow* second;
            int windowSetting=g_session.m_isWindow;
            ~RestoreSnapFixture() {
                g_windowMgr.RemoveFrameSnapPeer(first);
                g_windowMgr.RemoveFrameSnapPeer(second);
                g_windowMgr.m_children.remove(first);
                g_windowMgr.m_children.remove(second);
                g_session.m_isWindow=windowSetting;
            }
        } restoreSnap{&neighbor,&second};
        neighbor.Resize(100,80);
        neighbor.Move(600,220);
        g_windowMgr.AddWindowFront(&neighbor);
        frame.Resize(80,80);
        frame.SetShow(1);
        const auto dragTo = [&](int x) {
            frame.Move(400,225);
            frame.OnLBtnDown(403,228);
            frame.OnMouseMove(x+3,228);
            frame.OnLBtnUp(x+3,228);
        };
        g_session.m_isWindow=1;
        Require(mode.SubmitSourceChat("/window",{},nullptr) && !g_session.m_isWindow,
            "/window did not disable peer alignment");
        dragTo(513);
        Require(frame.m_x==513 && frame.m_y==225,"disabled peer alignment still pulled the frame toward its neighbor");
        dragTo(7);
        Require(frame.m_x==0,"/window disabled the separate screen-edge snap");
        Require(mode.SubmitSourceChat("/window",{},nullptr) && g_session.m_isWindow,
            "/window did not re-enable peer alignment");
        dragTo(513);
        Require(frame.m_x==520 && frame.m_y==220,"enabled peer alignment did not snap the frame to its neighbor");
        dragTo(510);
        Require(frame.m_x==520,"peer snapping excluded its ten-pixel threshold");
        dragTo(509);
        Require(frame.m_x==509 && frame.m_y==225,"peer snapping reached beyond ten pixels");
        neighbor.Move(600,307);
        dragTo(513);
        Require(frame.m_x==513 && frame.m_y==225,"side snapping bridged a gap on the perpendicular axis");
        neighbor.Move(89,220);
        dragTo(7);
        Require(frame.m_x==0 && frame.m_y==220,"closer peer overrode the screen edge or failed to fill the free axis");
        neighbor.Move(600,220);
        second.Resize(100,80);
        second.Move(594,220);
        g_windowMgr.AddWindowFront(&second);
        dragTo(513);
        Require(frame.m_x==520,"a closer peer displaced the first nonzero peer correction");
    }
    QFile results(output+"/command-window-render-results.json");
    {
        auto* basic = static_cast<UIFrameWnd*>(g_windowMgr.MakeWindow(UIWindowMgr::WID_BASICINFOWND));
        auto* item = static_cast<UIItemWnd*>(g_windowMgr.MakeWindow(UIWindowMgr::WID_ITEMWND));
        auto* equipment = g_windowMgr.MakeWindow(UIWindowMgr::WID_EQUIPWND);
        Require(basic && item && equipment,"window snap fixture could not create the registered group");
        const int savedWindowSetting = g_session.m_isWindow;
        g_session.m_isWindow = 1;
        const auto arrange = [&](bool released = true) {
            basic->Move(100,220);
            item->Move(basic->m_x+basic->m_w,220);
            equipment->Move(item->m_x+item->m_w,220);
            if (released) g_windowMgr.EndFrameDrag(item);
        };
        const auto begin = [&] { basic->UIFrameWnd::OnLBtnDown(basic->m_x+3,basic->m_y+3); };
        const auto move = [&](int delta) { basic->UIFrameWnd::OnMouseMove(103,223+delta); };
        const auto end = [&] { basic->UIFrameWnd::OnLBtnUp(basic->m_x+3,basic->m_y+3); };
        basic->Move(100,220);
        item->Move(700,440);
        equipment->Move(300,440);
        g_windowMgr.EndFrameDrag(item);
        arrange(false);
        g_session.m_isWindow = 0;
        begin();
        move(30);
        Require(basic->m_y==250 && item->m_y==220 && equipment->m_y==220,
            "programmatic contact created links before a drag release");
        end();
        g_session.m_isWindow = 1;
        arrange();
        equipment->Move(900,500);
        g_windowMgr.EndFrameDrag(item);
        const int followerX = item->m_x;
        item->UIFrameWnd::OnLBtnDown(followerX+3,223);
        item->UIFrameWnd::OnMouseMove(followerX+9,223);
        item->UIFrameWnd::OnLBtnUp(followerX+9,223);
        Require(item->m_x==followerX && basic->m_y==220,
            "independent follower drag did not use its linked master as an alignment peer");
        arrange();
        begin();
        move(7);
        Require(basic->m_y==227 && item->m_y==227 && equipment->m_y==227,
            "master or follower snapped to another moving frame's original rectangle");
        end();
        arrange();
        begin();
        move(30);
        Require(basic->m_y==250 && item->m_y==250 && equipment->m_y==250,
            "basic-info drag did not carry the direct and transitive followers");
        end();
        {
            arrange();
            UIFrameWnd itemPeer;
            UIFrameWnd equipmentPeer;
            struct RestoreDragPeers {
                UIWindow* first;
                UIWindow* second;
                ~RestoreDragPeers() {
                    g_windowMgr.RemoveFrameSnapPeer(first);
                    g_windowMgr.RemoveFrameSnapPeer(second);
                    g_windowMgr.m_children.remove(first);
                    g_windowMgr.m_children.remove(second);
                }
            } restoreDragPeers{&itemPeer,&equipmentPeer};
            itemPeer.Resize(40,80);
            itemPeer.Move(item->m_x+45,165);
            equipmentPeer.Resize(40,80);
            equipmentPeer.Move(equipment->m_x+45,177);
            g_windowMgr.AddWindowFront(&itemPeer);
            g_windowMgr.AddWindowFront(&equipmentPeer);
            begin();
            move(30);
            Require(basic->m_y==257 && item->m_y==257 && equipment->m_y==257,
                "drag group did not use the strongest follower snap correction");
            Require(itemPeer.m_y==165 && equipmentPeer.m_y==177,
                "drag group moved an unlinked peer");
            end();
            arrange();
            itemPeer.Move(basic->m_x+45,163);
            begin();
            move(30);
            Require(basic->m_y==257 && item->m_y==257 && equipment->m_y==257,
                "equal master and follower snap corrections did not retain the follower correction");
            end();
        }
        arrange();
        Require(mode.SubmitSourceChat("/window",{},nullptr) && !g_session.m_isWindow,
            "linked window fixture could not disable peer links");
        begin();
        move(40);
        Require(basic->m_y==260 && item->m_y==260 && equipment->m_y==260,
            "disabling peer alignment detached a linked frame");
        end();
        arrange();
        begin();
        item->SetShow(0);
        move(30);
        Require(basic->m_y==250 && !item->m_show && item->m_y==250 && equipment->m_y==250,
            "hiding a registered frame broke its snap links or stopped its followers");
        end();
        arrange(false);
        item->SetShow(1);
        begin();
        move(40);
        Require(basic->m_y==260 && item->m_show && item->m_y==260 && equipment->m_y==260,
            "showing a registered frame failed to restore its linked placement");
        end();
        item->Move(450,275);
        equipment->Move(900,500);
        g_windowMgr.EndFrameDrag(item);
        item->SetShow(0);
        g_session.m_isWindow = 1;
        int peerX = item->m_x-basic->m_w+4;
        int peerY = item->m_y+1; // Keep vertical overlap even for a 17px minimized inventory.
        g_windowMgr.SnapWindowToNearby(basic,&peerX,&peerY);
        Require(peerX==item->m_x-basic->m_w,"hidden registered frame was removed from peer alignment");
        g_session.m_isWindow = 0;
        item->SetShow(1);
        const auto toggleMini = [&] { item->OnLBtnDblClk(item->m_x+3,item->m_y+3); };
        if (item->IsMiniMode()) toggleMini();
        item->ResizeInventory(280,166);
        const int fullHeight = item->m_h;
        const auto stackAt = [&](int equipmentY) {
            equipment->Move(100,equipmentY);
            item->Move(100,equipment->m_y-item->m_h);
            basic->Move(100,item->m_y-basic->m_h);
            g_windowMgr.EndFrameDrag(item);
        };
        stackAt(380);
        const int freeTop = basic->m_y;
        const int freeInventoryY = item->m_y;
        toggleMini();
        Require(basic->m_y==freeTop && item->m_y==freeInventoryY
            && equipment->m_y==item->m_y+item->m_h,"inventory collapse did not pull the lower frame up");
        toggleMini();
        Require(item->m_h==fullHeight && equipment->m_y==380,"inventory expansion did not restore the lower frame");
        RECT client{};
        Require(GetClientRect(g_hMainWnd,&client),"window snap fixture could not read the client bounds");
        const float scale = IsQtUiRuntimeEnabled() ? GetConfiguredUiScaleFactor() : 1.0f;
        const int edgeY = static_cast<int>(std::floor(client.bottom/scale))-equipment->m_h;
        stackAt(edgeY);
        const int anchoredTop = basic->m_y;
        toggleMini();
        Require(equipment->m_y==edgeY && item->m_y+item->m_h==edgeY
            && basic->m_y==anchoredTop+fullHeight-item->m_h,"bottom-anchored inventory collapse did not move the upper chain");
        toggleMini();
        Require(item->m_h==fullHeight && equipment->m_y==edgeY && basic->m_y==anchoredTop,
            "bottom-anchored inventory expansion did not restore the upper chain");
        stackAt(380);
        toggleMini();
        equipment->Move(100,380);
        g_windowMgr.EndFrameDrag(item);
        toggleMini();
        Require(item->m_y+item->m_h==equipment->m_y,"inventory expansion did not create contact with its lower peer");
        g_windowMgr.BeginFrameDrag(basic);
        g_windowMgr.DragFrameWindow(basic,120,basic->m_y);
        Require(basic->m_x==120 && item->m_x==120 && equipment->m_x==120,
            "inventory expansion did not reorganize its snap links");
        g_windowMgr.EndFrameDrag(basic);
        std::array<UIWindow*,4> resizeOwners{
            basic,equipment,g_windowMgr.MakeWindow(UIWindowMgr::WID_STATUSWND),
            g_windowMgr.MakeWindow(UIWindowMgr::WID_OPTIONWND)
        };
        for (auto* root : resizeOwners) {
            for (auto* other : resizeOwners) {
                Require(other,"linked resize fixture could not create a source frame");
                other->Move(900,500);
            }
            root->Move(100,60);
            item->Move(root->m_x,root->m_y+root->m_h);
            g_windowMgr.EndFrameDrag(item);
            const int firstHeight = root->m_h;
            const int firstFollowerY = item->m_y;
            root->OnLBtnDblClk(root->m_x+3,root->m_y+3);
            Require(root->m_h!=firstHeight && item->m_y==root->m_y+root->m_h,
                "source frame mini toggle left its lower neighbor at the old height");
            root->OnLBtnDblClk(root->m_x+3,root->m_y+3);
            Require(root->m_h==firstHeight && item->m_y==firstFollowerY,
                "source frame mini toggle did not restore its lower neighbor");
        }
        g_windowMgr.DeleteWindow(resizeOwners[2]);
        g_windowMgr.DeleteWindow(resizeOwners[3]);
        arrange();
        g_session.m_isWindow = 1;
        const int itemDragX = item->m_x+3;
        item->UIFrameWnd::OnLBtnDown(itemDragX,223);
        // Clear the current basic-info height and the taller equipment frame to the right.
        const int detachY = basic->m_y + basic->m_h + 35;
        item->UIFrameWnd::OnMouseMove(itemDragX - 40, detachY);
        item->UIFrameWnd::OnLBtnUp(itemDragX - 40, detachY);
        const int detachedY = item->m_y;
        Require(detachedY>basic->m_y+basic->m_h,"follower detach fixture failed to break contact");
        g_session.m_isWindow = 0;
        begin();
        move(40);
        Require(basic->m_y==260 && item->m_y==detachedY && equipment->m_y==220,
            ("independent follower drag release did not break the chain (master " + std::to_string(basic->m_y)
                + ", inventory " + std::to_string(item->m_y) + ", equipment " + std::to_string(equipment->m_y) + ")").c_str());
        end();
        arrange();
        begin();
        g_windowMgr.DeleteWindow(item);
        move(50);
        Require(basic->m_y==270 && equipment->m_y==220,
            "deleting the connecting frame left a stale transitive link");
        end();
        g_session.m_isWindow = savedWindowSetting;
    }
    {
        auto* option = static_cast<UIOptionWnd*>(g_windowMgr.MakeWindow(UIWindowMgr::WID_OPTIONWND));
        Require(option,"snap preference fixture could not open Options");
        option->Move(430,140);
        UIOptionWnd::DisplayData display;
        Require(option->GetDisplayDataForQt(&display),"Options display state missing");
        if (display.collapsed) option->OnLBtnDblClk(option->m_x+3,option->m_y+3);
        Require(option->GetDisplayDataForQt(&display),"expanded Options display state missing");
        const auto gameTab = std::find_if(display.tabs.begin(),display.tabs.end(),
            [](const auto& tab) { return tab.label == "Game"; });
        Require(gameTab!=display.tabs.end(),"Game tab is missing");
        option->OnLBtnDown(gameTab->x+3,gameTab->y+3);
        option->OnLBtnUp(gameTab->x+3,gameTab->y+3);
        struct SnapOption {
            bool CSession::* setting;
            const char* command;
            const char* key;
        };
        const SnapOption options[] = {
            {&CSession::m_monsterSnapOnAttack,"/snap","m_monsterSnapOn_NoSkill"},
            {&CSession::m_monsterSnapOnSkill,"/skillsnap","m_monsterSnapOn_Skill"},
            {&CSession::m_isItemSnap,"/itemsnap","m_isItemSnap"},
        };
        for (size_t index=0; index<std::size(options); ++index) {
            const auto& entry = options[index];
            const bool initial = g_session.*entry.setting;
            Require(option->GetDisplayDataForQt(&display) && display.toggles.size()==4,
                "Game tab did not expose the three snap checkboxes");
            const auto toggle = display.toggles[index+1];
            Require(toggle.checked==initial,"native Options checkbox did not reflect the shared snap preference");
            option->OnLBtnDown(toggle.x+2,toggle.y+2);
            option->OnLBtnUp(toggle.x+2,toggle.y+2);
            Require((g_session.*entry.setting)!=initial && LoadSettingsIniInt("Option",entry.key,-1)==!initial,
                "native Options checkbox did not update and save the shared snap preference");
            Require(mode.SubmitSourceChat(entry.command,{},nullptr) && (g_session.*entry.setting)==initial
                && LoadSettingsIniInt("Option",entry.key,-1)==initial,
                "snap alias did not restore and save the checkbox preference");
            Require(adapter.syncGameplay(mode,RenderBackendType::LegacyDirect3D7,
                RenderBackendType::LegacyDirect3D7,0,0),"Options snap projection failed");
            const auto rows = state->optionData().value("toggles").toList();
            Require(rows.size()==4 && rows[static_cast<qsizetype>(index+1)].toMap().value("checked").toBool()==initial,
                "passive Qt checkbox did not refresh after the snap alias");
        }
        g_windowMgr.DeleteWindow(option);
    }
    {
        g_windowMgr.RemoveAllWindows();
        const int savedWindowSetting = g_session.m_isWindow;
        g_session.m_isWindow = 1;
        auto* basic = g_windowMgr.MakeWindow(UIWindowMgr::WID_BASICINFOWND);
        auto* shortcut = g_windowMgr.MakeWindow(UIWindowMgr::WID_SHORTCUTWND);
        Require(basic && shortcut && g_windowMgr.m_chatWnd,"peer lifecycle fixture could not create managed frames");
        g_windowMgr.ShowChatWindow(true);
        auto* chat = g_windowMgr.m_chatWnd;
        chat->Move(520,400);
        basic->Move(40,60);
        shortcut->Move(basic->m_x+basic->m_w,60);
        g_windowMgr.EndFrameDrag(shortcut);

        UIFrameWnd probe;
        probe.Resize(40,18);
        const auto probeX = [&](int x, int y) {
            g_windowMgr.SnapWindowToNearby(&probe,&x,&y);
            return x;
        };
        const int shortcutEdge = shortcut->m_x+shortcut->m_w;
        Require(probeX(shortcutEdge+5,65)==shortcutEdge,"shown shortcut did not publish its peer rect");
        shortcut->SetShow(0);
        Require(probeX(shortcutEdge+5,65)==shortcutEdge+5,"hidden shortcut retained its original peer rect");
        basic->OnLBtnDown(70,63);
        basic->OnMouseMove(70,88);
        basic->OnLBtnUp(70,88);
        Require(basic->m_y==85 && shortcut->m_y==85 && !shortcut->m_show,
            "hiding the shortcut detached it from the registered master");
        Require(probeX(shortcutEdge+5,90)==shortcutEdge,"master drag did not republish the hidden shortcut peer");
        g_windowMgr.DeleteWindow(shortcut);
        Require(probeX(shortcutEdge+5,90)==shortcutEdge+5,"closing the shortcut left a peer rect behind");

        Require(probeX(485,410)==480,"programmatic chat placement did not refresh its peer rect");
        g_windowMgr.ShowChatWindow(false);
        Require(probeX(485,410)==485,"hiding chat retained its peer rect");
        g_windowMgr.ShowChatWindow(true);
        Require(probeX(485,410)==480,"showing chat did not restore its peer rect");
        auto* purchase = g_windowMgr.MakeWindow(UIWindowMgr::WID_ITEMPURCHASEWND);
        Require(purchase,"peer lifecycle fixture could not create the purchase frame");
        purchase->Move(620,155);
        Require(probeX(585,160)==580,"shown purchase frame did not publish its peer rect");
        purchase->SetShow(0);
        Require(probeX(585,160)==585,"hidden purchase frame retained its peer rect");
        g_windowMgr.RemoveAllWindows();
        Require(probeX(485,410)==485,"bulk window teardown retained a peer rect");
        g_session.m_isWindow = savedWindowSetting;
    }
    {
        g_windowMgr.RemoveAllWindows();
        const int savedWindowSetting = g_session.m_isWindow;
        g_session.m_isWindow = 1;
        SetRuntimeUiScalePercent(100);
        SaveSettingsIniInt("UIWindows","BasicInfoWndX",6);
        SaveSettingsIniInt("UIWindows","BasicInfoWndY",80);
        auto* basic = g_windowMgr.MakeWindow(UIWindowMgr::WID_BASICINFOWND);
        Require(basic && basic->m_x==0 && basic->m_y==80,"basic-info restore did not snap to the left edge");
        g_windowMgr.ShowChatWindow(false);
        g_windowMgr.CloseInventoryWindow();
        const InventoryWindowInfo savedInventory{5,basic->m_y+basic->m_h+6,280,134,134,0,3,3,4};
        g_windowMgr.StoreInventoryWindowInfo(savedInventory);
        g_session.m_isWindow = 0;
        auto* item = g_windowMgr.MakeWindow(UIWindowMgr::WID_ITEMWND);
        Require(item && item->m_x==0 && item->m_y==savedInventory.y,
            "disabled peer alignment changed the restored inventory gap or lost its screen snap");
        g_windowMgr.CloseInventoryWindow();
        g_windowMgr.StoreInventoryWindowInfo(savedInventory);
        g_session.m_isWindow = 1;
        item = g_windowMgr.MakeWindow(UIWindowMgr::WID_ITEMWND);
        Require(item && item->m_x==0 && item->m_y==basic->m_y+basic->m_h,
            "inventory open did not snap to both the screen and the master");
        g_windowMgr.RemoveAllWindows();
        g_windowMgr.StoreInventoryWindowInfo(savedInventory);
        basic = g_windowMgr.MakeWindow(UIWindowMgr::WID_BASICINFOWND);
        item = g_windowMgr.m_itemWnd;
        Require(basic && item && item->m_x==0 && item->m_y==basic->m_y+basic->m_h,
            "bootstrap did not restore inventory against the master");
        const int itemY = item->m_y;
        g_session.m_isWindow = 0;
        basic->OnLBtnDown(30,83);
        basic->OnMouseMove(30,108);
        basic->OnLBtnUp(30,108);
        Require(basic->m_y==105 && item->m_y==itemY+25,"restored inventory contact did not create a master link");
        g_session.m_isWindow = 1;

        SaveSettingsIniInt("UIWindows","ShortCutWndX",7);
        SaveSettingsIniInt("UIWindows","ShortCutWndY",365);
        auto* shortcut = g_windowMgr.MakeWindow(UIWindowMgr::WID_SHORTCUTWND);
        Require(shortcut && shortcut->m_x==0,"shortcut restore did not snap to the left edge");
        g_windowMgr.ShowChatWindow(true);
        auto* chat = g_windowMgr.m_chatWnd;
        chat->SetState(4);
        g_windowMgr.m_chatWndStatus=chat->GetExpansionState();
        g_windowMgr.m_chatWndX=8;
        g_windowMgr.m_chatWndY=450;
        chat->SendMsg(nullptr,34,0,0,0);
        Require(chat->m_x==0 && chat->m_y==450,"chat message 34 did not snap the restored position");
        g_windowMgr.RemoveAllWindows();

        auto savedJournal = std::move(g_session.m_questJournal);
        for (u32 id = 1; id <= 13; ++id) {
            g_session.m_questJournal.states[id] = ro::quest::State::Active;
        }
        Require(SaveSettingsIniIntValues("QuestWndInfo",
            {{"X", 6}, {"Y", 150}, {"Width", 540}, {"Height", 17}, {"ExpandedHeight", 300}, {"Tab", 0}}),
            "could not seed quest journal placement");
        auto* quest = static_cast<UIQuestWnd*>(g_windowMgr.MakeWindow(UIWindowMgr::WID_QUESTWND));
        Require(quest && quest->IsCollapsed() && quest->m_x == 0 && quest->m_y == 150,
            "quest journal did not restore its collapsed frame before placement");
        const auto checkQuestProjection = [&] {
            state->setUiScale(GetConfiguredUiScaleFactor());
            adapter.syncChat();
            app.processEvents();
            auto* owner = Find(view.rootObject(), "questJournalWindow");
            Require(owner && owner->isVisible() && owner->width() == quest->m_w && owner->height() == quest->m_h
                && owner->x() == quest->m_x && owner->y() == quest->m_y,
                "Qt quest journal did not use the native height and placement");
        };
        checkQuestProjection();
        const int toggleX = quest->m_x + quest->m_w - 27;
        const int toggleY = quest->m_y + 8;
        click(toggleX, toggleY);
        Require(!quest->IsCollapsed() && quest->m_h == 300, "quest journal did not restore its full height");
        Require(quest->GetDisplay().rows.size() == 10 && quest->GetDisplay().next,
            "quest journal showed the wrong capacity before resizing");
        checkQuestProjection();
        const int gripX = quest->m_x + quest->m_w - 4;
        const int gripY = quest->m_y + quest->m_h - 4;
        pointer(WM_LBUTTONDOWN, gripX, gripY);
        pointer(WM_MOUSEMOVE, gripX - 1, gripY - 1);
        Require(quest->m_w == 540 && quest->m_h == 300, "substep grip movement resized the quest journal");
        pointer(WM_MOUSEMOVE, gripX + 32, gripY + 44);
        pointer(WM_LBUTTONUP, gripX + 32, gripY + 44);
        Require(quest->m_w == 572 && quest->m_h == 344 && quest->GetDisplay().rows.size() == 12
            && quest->GetDisplay().next, "quest journal resize did not update dimensions and page capacity");
        checkQuestProjection();
        quest->OnWheel(-1);
        const auto finalPage = quest->GetDisplay();
        Require(finalPage.rows.size() == 1 && finalPage.rows.front().id == 13 && finalPage.previous
            && !finalPage.next, "quest journal paginated using its old capacity after resizing");
        const int dragY = quest->m_y + 8;
        pointer(WM_LBUTTONDOWN, 28, dragY);
        pointer(WM_MOUSEMOVE, 58, dragY);
        pointer(WM_LBUTTONUP, 58, dragY);
        const auto restoredPosition = POINT{quest->m_x, quest->m_y};
        Require(restoredPosition.x == 30 && LoadSettingsIniInt("QuestWndInfo", "X", -1) == restoredPosition.x,
            "quest journal drag did not store its screen position");
        click(quest->m_x + quest->m_w - 27, quest->m_y + 8);
        Require(quest->IsCollapsed(), "resized quest journal did not collapse");
        click(quest->m_x + quest->m_w - 9, quest->m_y + 8);
        g_windowMgr.OnProcess();
        Require(!g_windowMgr.m_questWnd, "quest journal close button did not retire its window");
        adapter.syncChat();
        app.processEvents();
        auto* closed = Find(view.rootObject(), "questJournalWindow");
        Require(closed && !closed->isVisible(), "closed quest journal remained visible in Qt");
        Require(g_windowMgr.OnQtKeyDown('Q', false, false, false), "Q did not handle journal reopen");
        quest = g_windowMgr.m_questWnd;
        Require(quest && quest->IsCollapsed() && quest->m_x == restoredPosition.x
            && quest->m_y == restoredPosition.y && quest->m_w == 572,
            "recreated quest journal lost its saved geometry");
        click(quest->m_x + quest->m_w - 27, quest->m_y + 8);
        Require(quest->m_h == 344, "recreated quest journal lost its saved expanded height");
        checkQuestProjection();
        const int cancelGripX = quest->m_x + quest->m_w - 4;
        const int cancelGripY = quest->m_y + quest->m_h - 4;
        pointer(WM_LBUTTONDOWN, cancelGripX, cancelGripY);
        pointer(WM_MOUSEMOVE, cancelGripX + 32, cancelGripY + 22);
        WindowProc(g_hMainWnd, WM_CANCELMODE, 0, 0);
        pointer(WM_MOUSEMOVE, cancelGripX + 64, cancelGripY + 44);
        Require(quest->m_w == 604 && quest->m_h == 366 && !g_windowMgr.m_captureWindow
            && GetCapture() != g_hMainWnd, "cancel mode left quest resize capture active");
        click(quest->m_x + quest->m_w - 27, quest->m_y + 8);
        const auto viewport = g_windowMgr.GetChatClientRect();
        quest->Move(quest->m_x, viewport.bottom - 70);
        click(quest->m_x + quest->m_w - 27, quest->m_y + 8);
        Require(quest->m_h == 366 && quest->m_y + quest->m_h <= viewport.bottom,
            "expanding a journal near the lower edge hid its footer");
        g_windowMgr.RemoveAllWindows();
        g_session.m_questJournal = std::move(savedJournal);
        g_session.m_isWindow = savedWindowSetting;
    }
    Require(results.open(QIODevice::WriteOnly),"command render result file open failed");
    results.write(QJsonDocument(QJsonObject{{"frames",frames},{"source_key_synthetic_bitmaps",true},
        {"native_manager_windowproc_input",true},{"paired_native_qml_artwork_samples",true},
        {"tab0_selected_first_toggle",true},{"scrolled_action_tab",true},{"brazil_window_tab",true},
        {"native_hover_help_owner",true},{"scale125",true},{"native_thumb_capture_outside_release",true},
        {"cancel_and_captured_owner_delete",true},{"peer_window_drag_toggle",true},{"outcome","PASS"}}).toJson(QJsonDocument::Compact));
}
