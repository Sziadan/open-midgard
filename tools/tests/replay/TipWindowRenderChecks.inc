#include "ui/UITipOfTheDayWnd.h"
#include "core/File.h"
#include "core/TipOfTheDay.h"
#include "item/Item.h"
#include <QByteArray>
#include <QRawFont>

void CheckTipWindowUi(QGuiApplication& app,QQuickView& view,QtUiState* state,
    CGameMode& mode,QtUiStateAdapter& adapter,const QString& output)
{
    InventoryTabViewportFixture viewport;viewport.Create("tip-window");
    g_windowMgr.RemoveAllWindows();
    struct Restore {
        CTipOfTheDay tips=g_tipOfTheDay;int startup=g_showTipsAtStartup,scale=GetConfiguredUiScalePercent(),folder=g_readFolderFirst,code=g_codePage;
        ServiceType service=g_serviceType;bool checked=g_windowMgr.m_tipStartupChecked, multi=g_multiLang;
        decltype(g_session.m_cmdOnOffSet) flags=g_session.m_cmdOnOffSet;std::filesystem::path cwd=std::filesystem::current_path();
        ~Restore(){g_windowMgr.RemoveAllWindows();g_tipOfTheDay=std::move(tips);g_showTipsAtStartup=startup;g_serviceType=service;g_codePage=code;
            g_readFolderFirst=folder;g_windowMgr.m_tipStartupChecked=checked;g_multiLang=multi;g_session.m_cmdOnOffSet=std::move(flags);SetRuntimeUiScalePercent(scale);std::filesystem::current_path(cwd);}
    } restore;
    const auto assets=std::filesystem::path(output.toStdString())/"tip-assets";std::filesystem::create_directories(assets/"source-bitmaps");
    const std::string sourceDirectory="texture\\\xC0\xAF\xC0\xFA\xC0\xCE\xC5\xCD\xC6\xE4\xC0\xCC\xBD\xBA";
#if RO_PLATFORM_WINDOWS
    const auto legacy=assets.string()+"\\"+sourceDirectory;CreateDirectoryA((assets.string()+"\\texture").c_str(),nullptr);
    Require(CreateDirectoryA(legacy.c_str(),nullptr) || GetLastError()==ERROR_ALREADY_EXISTS,"Tip legacy fixture directory failed");
#else
    std::string legacy=assets.string()+"/"+sourceDirectory;std::replace(legacy.begin(),legacy.end(),'\\','/');std::filesystem::create_directories(legacy);
#endif
    const auto bmp=[&](const std::string& name,const char* color){QImage image(42,20,QImage::Format_RGB32);image.fill(QColor(color));
        QByteArray bytes;QBuffer buffer(&bytes);buffer.open(QIODevice::WriteOnly);Require(image.save(&buffer,"BMP"),"Tip bitmap encode failed");
        {std::ofstream file(assets/"source-bitmaps"/name,std::ios::binary);file.write(bytes.constData(),bytes.size());}
#if RO_PLATFORM_WINDOWS
        const auto file=CreateFileA((legacy+"\\"+name).c_str(),GENERIC_WRITE,0,nullptr,CREATE_ALWAYS,FILE_ATTRIBUTE_NORMAL,nullptr);
        Require(file!=INVALID_HANDLE_VALUE,"Tip bitmap fixture open failed");DWORD count=0;const bool wrote=WriteFile(file,bytes.constData(),DWORD(bytes.size()),&count,nullptr)!=0;CloseHandle(file);
        Require(wrote && count==DWORD(bytes.size()),"Tip bitmap fixture write failed");
#else
        std::ofstream file(std::filesystem::path(legacy)/name,std::ios::binary);file.write(bytes.constData(),bytes.size());
#endif
    };
    for(const char* base:{"btn_back","btn_next","btn_close"}){bmp(std::string(base)+".bmp","#4a83b0");bmp(std::string(base)+"_a.bmp","#6aa3d0");bmp(std::string(base)+"_b.bmp","#245580");}
    std::filesystem::current_path(assets);g_readFolderFirst=1;g_codePage=65001;g_serviceType=ServiceKorea;SetRuntimeUiScalePercent(100);
    const auto labels=[&](bool longLabel){std::ofstream file("msgstringtable.txt",std::ios::binary);for(int i=0;i<=176;++i)
        file<<(i==174?"Tip of the Day":i==175?"Did you know?":i==176?(longLabel?std::string(300,'X'):std::string("Show tips at startup")):std::string())<<"#\r\n";};
    labels(false);{std::ofstream file("tipOfTheday.txt",std::ios::binary);file<<"^FF0000<RED SOURCE TIP>\n";
        for(int i=0;i<16;++i)file<<"tip row "<<i<<"\n";file<<"#SECOND TIP#";}
    g_tipOfTheDay=CTipOfTheDay{};Require(g_tipOfTheDay.Load(9),"Tip rendering data load failed");g_showTipsAtStartup=1;
    Require(mode.SendMsg(47,42,0,0),"Tip render command42 failed");auto* tip=dynamic_cast<UITipOfTheDayWnd*>(g_windowMgr.m_tipOfTheDayWnd);
    Require(tip && tip->GetButtons()[0]->GetButton().bitmaps[0].IsValid(),"actual Tip source-key assets not loaded");
    if(tip->GetTipIndex())tip->SendMsg(nullptr,6,180,0,0);
    const auto pointer=[&](UINT msg,int x,int y){WindowProc(g_hMainWnd,msg,msg==WM_LBUTTONUP?0:MK_LBUTTON,
        MAKELPARAM(UiScaleLogicalToRawCoordinate(x),UiScaleLogicalToRawCoordinate(y)));};
    QImage native,qt;int frames=0;
    const auto render=[&](){state->setUiScale(GetConfiguredUiScaleFactor());adapter.syncChat();Frames(app,view);
        ArgbDibSurface dib;Require(dib.EnsureSize(view.width(),view.height()),"Tip native DIB failed");std::fill_n(dib.GetPixels(),view.width()*view.height(),0xff181b20u);
        g_windowMgr.DrawVisibleWindowsToHdc(dib.GetDC(),true);
        native=QImage(reinterpret_cast<uchar*>(dib.GetPixels()),view.width(),view.height(),view.width()*4,QImage::Format_RGB32).copy();
        const double scale=GetConfiguredUiScaleFactor();native=native.scaled(qRound(native.width()*scale),qRound(native.height()*scale),Qt::IgnoreAspectRatio,Qt::FastTransformation).copy(0,0,view.width(),view.height());
        qt=view.grabWindow().convertToFormat(QImage::Format_RGB32);};
    const auto capture=[&](const QString& name,bool red){render();auto* owner=Find(view.rootObject(),"sourceTip");auto* viewer=Find(view.rootObject(),"sourceTipViewer");
        native.save(output+"/"+name+".native.png");qt.save(output+"/"+name+".qml.png");
        const double scale=GetConfiguredUiScaleFactor();Require(owner && viewer && owner->isVisible(),"actual Tip QML tree missing");
        const auto bounds=owner->mapRectToScene(owner->boundingRect()),v=viewer->mapRectToScene(viewer->boundingRect());
        Require(std::abs(bounds.left()-tip->m_x*scale)<0.001 && std::abs(bounds.width()-280*scale)<0.001 && std::abs(bounds.height()-180*scale)<0.001
            && std::abs(v.left()-(tip->m_x+10)*scale)<0.001 && std::abs(v.top()-(tip->m_y+22)*scale)<0.001
            && std::abs(v.width()-260*scale)<0.001 && std::abs(v.height()-125*scale)<0.001,"Tip native/QML selected geometry differs");
        for(auto* button:tip->GetButtons()){const QPoint sample(UiScaleLogicalToRawCoordinate(button->m_x+5),UiScaleLogicalToRawCoordinate(button->m_y+5));
            const QColor color=button->GetVisualState()==2?QColor("#245580"):button->GetVisualState()==1?QColor("#6aa3d0"):QColor("#4a83b0");
            auto* modernButton=Find(view.rootObject(),("sourceTipButton"+QString::number(button->m_id)).toUtf8().constData());
            Require(modernButton && modernButton->property("pressed").toBool()==(button->GetVisualState()==2)
                && modernButton->property("hovered").toBool()==(button->GetVisualState()==1),"Qt themed Tip button state differs from native input");
            Require(native.pixelColor(sample)==color,
                ("Tip native/QML button state pixels differ: "+name.toStdString()+" id="+std::to_string(button->m_id)+" native="+native.pixelColor(sample).name().toStdString()+" qml="+qt.pixelColor(sample).name().toStdString()+" expected="+color.name().toStdString()).c_str());}
        if(red){const auto redPixels=[&](const QImage& frame){int n=0;const QRect area=v.toAlignedRect().intersected(frame.rect());
                for(int y=area.top();y<=area.bottom();++y)for(int x=area.left();x<=area.right();++x){const auto c=frame.pixelColor(x,y);if(c.red()>150 && c.green()<100 && c.blue()<100)++n;}return n;};
            Require(redPixels(native)>10 && redPixels(qt)>10,"Tip prior-row red color/plain text missing in native/QML rendering");}
        Require(native.save(output+"/"+name+".native.png") && qt.save(output+"/"+name+".qml.png"),"Tip render frame save failed");++frames;};
    capture("tip-initial",true);
    auto* next=tip->GetButtons()[1];pointer(WM_MOUSEMOVE,next->m_x+4,next->m_y+4);capture("tip-hover",true);
    pointer(WM_LBUTTONDOWN,next->m_x+4,next->m_y+4);Require(GetCapture()==g_hMainWnd && g_windowMgr.m_captureWindow==next,"Tip child press did not capture through native manager");capture("tip-pressed",true);
    pointer(WM_LBUTTONUP,-20,-20);Require(tip->GetTipIndex()==0 && !GetCapture(),"Tip outside release activated next/retained capture");
    auto* viewer=tip->GetViewer();g_windowMgr.OnWheel(viewer->m_x+8,viewer->m_y+8,-120);Require(viewer->GetOffset()==3,"Tip actual wheel did not route to child viewer");capture("tip-scroll-color",true);
    const auto bar=viewer->GetScrollBar();const int sx=viewer->m_x+viewer->m_w-6,sy=viewer->m_y+bar.ThumbStart()+2;
    pointer(WM_LBUTTONDOWN,sx,sy);pointer(WM_MOUSEMOVE,sx,viewer->m_y+viewer->m_h-20);pointer(WM_LBUTTONUP,sx,viewer->m_y+viewer->m_h-20);
    Require(viewer->GetOffset()>3 && !GetCapture(),"Tip actual thumb drag failed");capture("tip-thumb",true);
    const int x=tip->m_x,y=tip->m_y;pointer(WM_LBUTTONDOWN,x+2,y+2);pointer(WM_MOUSEMOVE,x+27,y+17);pointer(WM_LBUTTONUP,-20,-20);
    Require(tip->m_x==x+25 && tip->m_y==y+15 && viewer->m_x==tip->m_x+10,"Tip actual frame drag failed to move children");
    pointer(WM_LBUTTONDOWN,tip->m_x+2,tip->m_y+2);WindowProc(g_hMainWnd,WM_CANCELMODE,0,0);pointer(WM_MOUSEMOVE,x+150,y+150);
    Require(tip->m_x==x+25 && !GetCapture() && !g_windowMgr.m_captureWindow,"cancelled Tip drag remained active");
    const int blankX=tip->m_x,blankY=tip->m_y;
    pointer(WM_LBUTTONDOWN,blankX+4,blankY+40);pointer(WM_MOUSEMOVE,blankX+9,blankY+45);pointer(WM_LBUTTONUP,-20,-20);
    Require(tip->m_x==blankX+5 && tip->m_y==blankY+5,"source Tip blank-frame hit did not drag outside titlebar");
    SetRuntimeUiScalePercent(125);capture("tip-125",true);
    POINT wheelPoint{UiScaleLogicalToRawCoordinate(viewer->m_x + 60), UiScaleLogicalToRawCoordinate(viewer->m_y + 20)};
#if RO_PLATFORM_WINDOWS
    Require(ClientToScreen(g_hMainWnd, &wheelPoint) != FALSE, "Tip wheel screen coordinates unavailable");
#endif
    const int beforeWheel = viewer->GetOffset();
    WindowProc(g_hMainWnd, WM_MOUSEWHEEL, MAKEWPARAM(0, WHEEL_DELTA),
        MAKELPARAM(wheelPoint.x, wheelPoint.y));
    Require(beforeWheel >= 3 && viewer->GetOffset() == beforeWheel - 3,
        "125 percent Tip wheel did not reach the viewer");
    next=tip->GetButtons()[1];pointer(WM_LBUTTONDOWN,next->m_x+4,next->m_y+4);pointer(WM_LBUTTONUP,next->m_x+4,next->m_y+4);
    Require(tip->GetTipIndex()==1 && viewer->GetOffset()==0 && viewer->GetItems().back()=="SECOND TIP","Tip native next did not update data/reset scroll");capture("tip-next",false);
    auto* check=tip->GetStartupCheckBox();const bool was=check->IsChecked();pointer(WM_LBUTTONDOWN,check->m_x+2,check->m_y+2);
    Require(check->IsChecked()!=was && g_showTipsAtStartup==int(!was),"Tip native checkbox did not notify on down");pointer(WM_LBUTTONUP,-20,-20);
    auto* close=tip->GetButtons()[2];pointer(WM_LBUTTONDOWN,close->m_x+4,close->m_y+4);g_windowMgr.DeleteWindow(tip);
    Require(!g_windowMgr.m_tipOfTheDayWnd && !g_windowMgr.m_captureWindow && !GetCapture(),"Tip captured owner deletion left dangling native capture");
    labels(true);{std::ofstream file("tipOfTheday.txt",std::ios::binary);}g_tipOfTheDay=CTipOfTheDay{};
    Require(mode.SendMsg(47,42,0,0),"Tip empty render reopen failed");tip=dynamic_cast<UITipOfTheDayWnd*>(g_windowMgr.m_tipOfTheDayWnd);
    Require(tip && tip->GetViewer()->GetItems().empty()
        && tip->GetStartupCheckBox()->m_x+tip->GetStartupCheckBox()->m_w<tip->GetButtons()[0]->m_x,
        "Tip long startup checkbox overlaps footer actions");
    pointer(WM_LBUTTONDOWN,tip->m_x+240,tip->m_y+168);
    Require(g_windowMgr.m_captureWindow==tip->GetButtons()[2],"Tip long startup label intercepted the Close button");pointer(WM_LBUTTONUP,-20,-20);
    // Long labels elide inside their own control and keep footer actions reachable.
    render();Require(native.save(output+"/tip-empty-long.native.png") && qt.save(output+"/tip-empty-long.qml.png"),"Tip long-label frames failed");++frames;
    g_windowMgr.DeleteWindow(tip);render();Require(!Find(view.rootObject(),"sourceTip")->isVisible(),"deleted Tip remained in actual Qt tree");

    SetRuntimeUiScalePercent(100);
    labels(false);
    const QByteArray archivedTip = "^FF0000LEFT\rRIGHT^00FF00AFTER\r\nNEXT#";
    const auto appendU32 = [](QByteArray& bytes, u32 value) {
        for (int shift = 0; shift < 32; shift += 8) bytes.append(static_cast<char>(value >> shift));
    };
    QByteArray index("english\\tipofday.txt");
    index.append('\0');
    appendU32(index, archivedTip.size());
    appendU32(index, archivedTip.size());
    appendU32(index, archivedTip.size());
    index.append('\0'); // Uncompressed entry at the start of the data block.
    appendU32(index, 0);
    const QByteArray compressedIndex = qCompress(index).mid(4);
    QByteArray archive("Master of Magic");
    archive.append(15, '\0');
    appendU32(archive, archivedTip.size());
    appendU32(archive, 0);
    appendU32(archive, 8);
    appendU32(archive, 0x200);
    archive.append(archivedTip);
    appendU32(archive, compressedIndex.size());
    appendU32(archive, index.size());
    archive.append(compressedIndex);
    const auto archivePath = assets / "tip-retained-cr.grf";
    {
        std::ofstream file(archivePath, std::ios::binary);
        file.write(archive.constData(), archive.size());
        Require(file.good(), "Tip GRF fixture write failed");
    }
    g_fileMgr.AddPak(archivePath.string().c_str());
    g_serviceType = ServiceAmerica;
    g_tipOfTheDay = CTipOfTheDay{};
    Require(g_tipOfTheDay.Load(9) && g_tipOfTheDay.GetTip(0) == CTipOfTheDay::Tip{"^FF0000LEFT\rRIGHT^00FF00AFTER\r", "NEXT"},
        "Tip archive CFile path discarded an embedded or trailing CR");
    Require(mode.SendMsg(47, 42, 0, 0), "Tip archive render did not open");
    tip = dynamic_cast<UITipOfTheDayWnd*>(g_windowMgr.m_tipOfTheDayWnd);
    Require(tip != nullptr, "Tip archive owner missing");
    viewer = tip->GetViewer();
    Require(viewer->GetRows().size() == 3 && viewer->GetRows()[1].size() == 5,
        "Tip archive controls changed the displayed row or span count");
    const int gap = viewer->GetRows()[1][1].blankAdvance;
    const auto firstGreen = [&](const QImage& frame) {
        const QRect row(viewer->m_x+3, viewer->m_y+22, viewer->m_w-16, 18);
        for (int x = row.left(); x <= row.right(); ++x) {
            for (int y = row.top(); y <= row.bottom(); ++y) {
                const auto color = frame.pixelColor(x, y);
                if (color.green() > 140 && color.red() < 100 && color.blue() < 100) return QPoint(x, y);
            }
        }
        return QPoint(-1, -1);
    };
    capture("tip-archive-cr", true);
    const QPoint nativeCr = firstGreen(native), qtCr = firstGreen(qt);
    const CTipOfTheDay::Tip control{"^FF0000LEFT^FF0000RIGHT^00FF00AFTER", "NEXT"};
    tip->SendMsg(nullptr, 29, reinterpret_cast<msgparam_t>(&control), 0, 0);
    capture("tip-without-cr", true);
    const QPoint nativeControl = firstGreen(native), qtControl = firstGreen(qt);
    Require(nativeControl.x() >= 0 && qtControl.x() >= 0 && nativeCr == nativeControl + QPoint(gap, 0)
        && qtCr == qtControl + QPoint(gap, 0), "Tip native/QML did not advance retained CR on the same baseline");

    auto oldItems = g_ttemmgr;
    g_ttemmgr = CItemMgr();
    std::ofstream("idnum2itemdisplaynametable.txt", std::ios::binary) << "501#Fixture Tonic#\r\n";
    std::ofstream("num2itemdisplaynametable.txt", std::ios::binary) << "501#Unidentified Fixture#\r\n";
    std::ofstream("itemslotcounttable.txt", std::ios::binary) << "501#3#\r\n";
    g_codePage = 1252;
    g_multiLang = true;
    const std::string rawCyrillic = "\xD2\xE5\xF1\xF2";
    const auto taggedPrefix = "^FF0000|CC" + std::string(35, 'A');
    const CTipOfTheDay::Tip marked{"^FF0000|CCBefore ^nItemID^501A after", taggedPrefix + "^00FF00" + rawCyrillic};
    tip->SendMsg(nullptr, 29, reinterpret_cast<msgparam_t>(&marked), 0, 0);
    Require(viewer->GetItems() == std::vector<std::string>{"Did you know?", "^FF0000|CCBefore ", "|CCFixture Tonic",
                "|CC after", taggedPrefix, "^00FF00|CC" + rawCyrillic}, "Tip marker rows changed source placement or identified name");
    Require(viewer->GetRows()[2].front().text == "Fixture Tonic" && viewer->GetRows()[2].front().color == 0xff0000
        && viewer->GetRows()[5].front().text == u8"Тест" && viewer->GetRows()[5].front().color == 0x00ff00,
        "Tip marker rows did not decode into the expected names and colors");
    capture("tip-marked-rows", true);
    const auto hasLabel = [&](const char* rowName, const QString& expected, const QString& family = {}) {
        const auto* row = Find(view.rootObject(), rowName);
        if (!row) return false;
        const auto children = row->childItems();
        return std::any_of(children.begin(), children.end(), [&](QQuickItem* child) {
            return child->isVisible() && child->property("text").toString() == expected
                && (family.isEmpty() || child->property("font").value<QFont>().family() == family);
        });
    };
    Require(hasLabel("sourceTipRow2", QStringLiteral("Fixture Tonic"))
        && hasLabel("sourceTipRow5", QString::fromUtf8(u8"Тест")), "Tip QML did not display the resolved item and decoded wrapped text");

    g_serviceType = ServiceThai;
    g_codePage = 874;
    const std::string rawThai = "\xA1\xE8\xD2";
    const CTipOfTheDay::Tip thai{
        "First", "Second", "Third", "Fourth", "Fifth", "Sixth",
        "^FF0000|DE" + rawThai + " ^nItemID^501A tail",
        "^FF0000|DE" + std::string(35, 'A') + "^00FF00" + rawThai,
    };
    tip->SendMsg(nullptr, 29, reinterpret_cast<msgparam_t>(&thai), 0, 0);
    const auto& thaiRows = viewer->GetRows();
    Require(viewer->GetOffset() == 0 && thaiRows.size() == 12
        && !thaiRows[7].empty() && thaiRows[7].front().text == u8"ก่า "
        && !thaiRows[8].empty() && thaiRows[8].front().text == "Fixture Tonic"
        && !thaiRows[11].empty() && thaiRows[11].front().text == u8"ก่า"
        && thaiRows[11].front().color == 0x00ff00,
        "Thai Tip changed the wrapped text, inherited charset, or separate item row");
    g_windowMgr.OnWheel(viewer->m_x+8, viewer->m_y+8, -120);
    g_windowMgr.OnWheel(viewer->m_x+8, viewer->m_y+8, -120);
    Require(viewer->GetOffset() == 6, "Thai Tip did not scroll through its actual viewer");
    const auto thaiFamily = QString::fromLatin1(thaiRows[11].front().FontFamily());
    // The test uses Qt's offscreen platform, which does not expose all Windows fonts.
    const auto windowsFonts = QDir(qEnvironmentVariable("WINDIR")).filePath("Fonts");
    Require(QFontDatabase::addApplicationFont(QDir(windowsFonts).filePath("tahoma.ttf")) >= 0,
        "could not load Windows Tahoma in the offscreen Tip test");
    const auto thaiFont = QRawFont::fromFont(QFont(thaiFamily));
    Require(thaiFont.supportsCharacter(0x0e01) && thaiFont.supportsCharacter(0x0e48)
        && thaiFont.supportsCharacter(0x0e32), "Thai Tip uses a font without the required glyphs");
    capture("tip-thai-scrolled", true);
    Require(hasLabel("sourceTipRow1", QString::fromUtf8(u8"ก่า "), thaiFamily)
        && hasLabel("sourceTipRow2", QStringLiteral("Fixture Tonic"))
        && hasLabel("sourceTipRow5", QString::fromUtf8(u8"ก่า"), thaiFamily),
        "Thai Tip did not show the wrapped text and item when scrolled into view");

    g_ttemmgr = std::move(oldItems);
    g_windowMgr.DeleteWindow(tip);

    g_serviceType = ServiceAmerica;
    g_codePage = 1252;
    g_multiLang = false;
    std::filesystem::current_path(assets);
    {
        std::ofstream file("tipOfTheDay_e.txt", std::ios::binary);
        file << "\xA1\xE6 [F11]\n" << std::string(37, 'x') << "\xA1\xD8#";
    }
    g_tipOfTheDay = CTipOfTheDay{};
    Require(g_tipOfTheDay.Load(0x0407) && g_tipOfTheDay.GetEntry(0).codePage == 949,
        "English fallback did not identify CP949 text");
    Require(mode.SendMsg(47, 42, 0, 0), "English fallback Tip did not open");
    tip = dynamic_cast<UITipOfTheDayWnd*>(g_windowMgr.m_tipOfTheDayWnd);
    Require(tip != nullptr, "English fallback Tip owner missing");
    const auto& englishRows = tip->GetViewer()->GetRows();
    Require(englishRows.size() == 3
        && !englishRows[0].empty() && !englishRows[1].empty() && !englishRows[2].empty()
        && englishRows[0].front().codePage == 1252
        && englishRows[1].front().text == u8"→ [F11]"
        && englishRows[2].front().text == std::string(37, 'x') + u8"※",
        "English fallback changed the heading charset or split or misdecoded a legacy symbol");
    capture("tip-english-fallback", false);
    Require(hasLabel("sourceTipRow1", QString::fromUtf8(u8"→ [F11]"))
        && hasLabel("sourceTipRow2", QString::fromUtf8((std::string(37, 'x') + u8"※").c_str())),
        "Qt did not display the decoded English fallback symbols");
    g_windowMgr.DeleteWindow(tip);
    {
        std::ofstream file("tipOfTheDay_e.txt", std::ios::binary);
        file << "Caf\xE9#";
    }
    Require(g_tipOfTheDay.Load(0x0407) && g_tipOfTheDay.GetEntry(0).codePage == 949
        && g_tipOfTheDay.GetEntry(1).codePage == 0 && g_tipOfTheDay.GetTip(1) == CTipOfTheDay::Tip{"Caf\xE9"},
        "appending a regular English fallback file changed either tip's code page");

    const auto artworkArchive = qEnvironmentVariable("RO_TIP_ARTWORK_ARCHIVE");
    if (!artworkArchive.isEmpty()) {
        const auto archiveDirectory = assets / "archive-artwork";
        std::filesystem::create_directories(archiveDirectory);
        std::filesystem::current_path(archiveDirectory);
        g_readFolderFirst = 0;
        g_codePage = 1252;
        g_serviceType = ServiceAmerica;
        g_multiLang = false;
        g_fileMgr.AddPak(artworkArchive.toLocal8Bit().constData());
        const auto readArtwork = [&](const std::string& name, bool transparent = true) {
            const auto key = sourceDirectory + "\\" + name;
            auto bitmap = shopui::LoadBitmapPixelsFromGameData(key, transparent);
            if (!bitmap.IsValid()) bitmap = shopui::LoadBitmapPixelsFromGameData("data\\" + key, transparent);
            Require(bitmap.IsValid(), ("Tip archive artwork is missing: " + name).c_str());
            return bitmap;
        };
        g_showTipsAtStartup = 1;
        Require(mode.SendMsg(47, 42, 0, 0), "Tip artwork render did not open");
        tip = dynamic_cast<UITipOfTheDayWnd*>(g_windowMgr.m_tipOfTheDayWnd);
        Require(tip != nullptr, "Tip artwork owner is missing");
        const CTipOfTheDay::Tip sample{"Archive artwork check"};
        tip->SendMsg(nullptr, 29, reinterpret_cast<msgparam_t>(&sample), 0, 0);

        const auto compareBitmap = [&](const shopui::BitmapPixels& bitmap, int x, int y, const std::string& key) {
            render();
            const auto error = "Tip native/QML artwork differed from archive bitmap " + key;
            int opaquePixels = 0;
            for (int row = 0; row < bitmap.height; ++row) {
                for (int column = 0; column < bitmap.width; ++column) {
                    const auto pixel = bitmap.pixels[static_cast<std::size_t>(row) * bitmap.width + column];
                    if (qAlpha(pixel) != 255) continue;
                    ++opaquePixels;
                    const QPoint point(x + column, y + row);
                    Require(native.rect().contains(point) && qt.rect().contains(point)
                        && native.pixel(point) == pixel,
                        error.c_str());
                }
            }
            Require(opaquePixels > 20, "Tip archive bitmap fixture has too few opaque pixels");
        };
        SetRuntimeUiScalePercent(100);
        render();
        const auto* renderedTitle = Find(view.rootObject(), "sourceTipTitle");
        Require(renderedTitle && !tip->GetTitle().empty()
            && renderedTitle->property("text").toString() == QString::fromStdString(tip->GetTitle()),
            "Tip did not project the localized title");
        const auto compareFramePixel = [&](const char* name, int x, int y, int dx, int dy) {
            const auto bitmap = readArtwork(std::string("basic_interface\\") + name, false);
            const auto pixel = bitmap.pixels[dy * bitmap.width + dx];
            const QPoint point(tip->m_x + x + dx, tip->m_y + y + dy);
            Require(native.pixel(point) == pixel, name);
        };
        Require(renderedTitle->property("color").value<QColor>()==QColor("#ffffff"),"Qt Tip title must use shared slate-header text styling");
        compareFramePixel("titlebar_left.bmp", 0, 0, 2, 1);
        compareFramePixel("titlebar_mid.bmp", 120, 0, 2, 2);
        compareFramePixel("titlebar_right.bmp", 268, 0, 9, 2);
        compareFramePixel("itemwin_left.bmp", 0, 17, 1, 7);
        compareFramePixel("itemwin_right.bmp", 260, 17, 18, 7);
        compareFramePixel("btnbar_left2.bmp", 0, 151, 1, 27);
        compareFramePixel("btnbar_mid2.bmp", 21, 151, 2, 27);
        compareFramePixel("btnbar_right2.bmp", 259, 151, 19, 27);
        compareFramePixel("itemwin_mid.bmp", 40, 17, 2, 2);
        Require(tip->HasFrameArtwork(), "Tip frame did not load all nine archive pieces");
        for (const QPoint offset : {QPoint(0, 0), QPoint(279, 0), QPoint(0, 179), QPoint(279, 179)}) {
            const auto corner = QPoint(tip->m_x, tip->m_y) + offset;
            Require(native.pixel(corner) == native.pixel(0, 0) && qt.pixel(corner) == qt.pixel(0, 0),
                "Tip frame color key obscured the background");
        }
        const auto chip = readArtwork("colorchip.bmp", false);
        const auto color = chip.pixels[2 * chip.width + 2];
        const QPoint fill(tip->m_x + 220, tip->m_y + 148);
        Require(tip->GetFrameColor() == (color & 0x00ffffffu)
            && native.pixel(fill) == color,
            "Tip frame did not use color chip (2, 2)");

        const std::array bases{"btn_back", "btn_next", "btn_close"};
        for (std::size_t i = 0; i < bases.size(); ++i) {
            const std::string base = bases[i];
            auto* button = tip->GetButtons()[i];
            const auto checkState = [&](int expected, const std::string& key) {
                Require(button->GetVisualState() == expected, ("Tip real artwork input did not reach " + key).c_str());
                const auto bitmap = readArtwork(key);
                Require(button->GetButton().bitmaps[expected].pixels == bitmap.pixels,
                    ("Tip controls did not load from the archive: " + key).c_str());
                compareBitmap(bitmap, button->m_x, button->m_y, key);
            };
            pointer(WM_MOUSEMOVE, 0, 0);
            checkState(0, base + ".bmp");
            pointer(WM_MOUSEMOVE, button->m_x + 4, button->m_y + 4);
            checkState(1, base + "_a.bmp");
            pointer(WM_LBUTTONDOWN, button->m_x + 4, button->m_y + 4);
            checkState(2, base + "_b.bmp");
            pointer(WM_LBUTTONUP, 0, 0);
        }
        const auto* check = tip->GetStartupCheckBox();
        for (const bool checked : {true, false}) {
            const std::string key = checked ? "checkbox_1.bmp" : "checkbox_0.bmp";
            const auto bitmap = readArtwork(key);
            Require(check->GetBitmap().pixels == bitmap.pixels, ("Tip startup control did not load " + key).c_str());
            compareBitmap(bitmap, check->m_x, check->m_y + (check->m_h - bitmap.height) / 2, key);
            auto* modernCheck=Find(view.rootObject(),"sourceTipStartupControl");
            Require(modernCheck && modernCheck->property("checked").toBool()==checked,"Qt themed Tip checkbox differs from native state");
            if (checked) {
                pointer(WM_LBUTTONDOWN, check->m_x + 3, check->m_y + 3);
                pointer(WM_LBUTTONUP, check->m_x + 3, check->m_y + 3);
            }
        }
        const QRect caption(check->m_x + 11, check->m_y - 2, check->m_w - 11, check->m_h + 4);
        const auto captionBounds = [&](const QImage& frame) {
            QRect ink;
            for (int y = caption.top(); y <= caption.bottom(); ++y) {
                for (int x = caption.left(); x <= caption.right(); ++x) {
                    if (qGray(frame.pixel(x, y)) < 85) ink |= QRect(x, y, 1, 1);
                }
            }
            return ink;
        };
        const QRect nativeCaption = captionBounds(native);
        const QRect qtCaption = captionBounds(qt);
        Require(!nativeCaption.isEmpty() && nativeCaption.top() == qtCaption.top()
            && nativeCaption.bottom() == qtCaption.bottom(), "Tip Qt startup caption clipped part of the text");
        Require(native.save(output + "/tip-archive-controls.native.png")
            && qt.save(output + "/tip-archive-controls.qml.png"), "Tip archive artwork save failed");
        g_windowMgr.DeleteWindow(tip);
    }

    QFile result(output+"/tip-window-results.json");Require(result.open(QIODevice::WriteOnly),"Tip results open failed");
    result.write(QJsonDocument(QJsonObject{{"frames",frames},{"source_viewer_height",125},{"complete_rows",6},{"actual_native_input",true},{"scale125",true},{"source_child_order",true},{"captured_owner_teardown",true},{"archive_cr_advance",gap},{"outcome","PASS"}}).toJson());
}
