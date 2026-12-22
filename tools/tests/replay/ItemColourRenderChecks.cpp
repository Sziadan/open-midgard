#include "core/Globals.h"
#include "gamemode/GameMode.h"
#include "gamemode/LoginMode.h"
#include "gamemode/GameModePacket.h"
#include "gamemode/Mode.h"
#include "gamemode/Commerce.h"
#include "gamemode/View.h"
#include "qtui/QtUiStateAdapter.h"
#include "qtui/QtUiState.h"
#include "../../qtui_preview/TextAudit.h"
#include "ui/UiMetrics.h"
#include "qtui/QtCommerce.h"
#include "render3d/RenderBackend.h"
#include "render/DC.h"
#include "session/Session.h"
#include "ui/UIItemWnd.h"
#include "ui/UIEquipWnd.h"
#include "ui/UIItemShopWnd.h"
#include "ui/UIItemPurchaseWnd.h"
#include "ui/UIItemSellWnd.h"
#include "ui/UINpcInputWnd.h"
#include "main/WinMain.h"
#include "ReplayPlatform.h"
#include "network/Connection.h"
#include "render/Renderer.h"
#include "ui/UIItemInfoWnd.h"
#include "ui/UIItemCollectionWnd.h"
#include "ui/UINewChatWnd.h"
#include "ui/UIChatRoomSettingsWnd.h"
#include "ui/UICommandListWnd.h"
#include "ui/UIPetInfoWnd.h"
#include "ui/UIAutoMessageWnd.h"
#include "ui/UICompanionStatusWnd.h"
#include "ui/UIGuildWnd.h"
#include "ui/UILoginWnd.h"
#include "ui/UIMessengerGroupWnd.h"
#include "ui/UITipOfTheDayWnd.h"
#include "ui/UIOptionWnd.h"
#include "ui/UISourceCombo.h"
#include "core/SettingsIni.h"
#include "ui/UiScale.h"
#include "ui/UIStorageWnd.h"
#include "ui/UIShopCommon.h"
#include "ui/UIWindowMgr.h"
#include "ui/UIGroundSkillTextWnd.h"
#include "ui/UIRechargeGage.h"
#include "qtui/QtUiRuntime.h"
#include "qtui/QtChatInput.h"
#include <QElapsedTimer>
#include <QPointer>
#include "qtui/QtNativeTarget.h"
#include "qtui/QtProjectionMap.h"
#include "world/GameActor.h"
#include "core/AssetReadAhead.h"
#include "core/File.h"
#include "world/World.h"
#include <QGuiApplication>
#include <QBuffer>
#include <QTemporaryDir>
#include <cstring>
#include <QQuickView>
#include <QQuickItem>
#include <QQuickImageProvider>
#include <QQmlContext>
#include <QQmlEngine>
#include <QQmlError>
#include <QFontDatabase>
#include <QMouseEvent>
#include <QEnterEvent>
#include <QThread>
#include <QPainter>
#include <QTextDocumentFragment>
#include <QJsonDocument>
#include <QJsonArray>
#include <QJsonObject>
#include <QFile>
#include <QFileInfo>
#include <set>
#include <type_traits>
#include <QDir>
#include <algorithm>
#include <array>
#include <cstdlib>
#include <ctime>
#include <iostream>
#include <filesystem>
#include <fstream>
#include <memory>
#include <stdexcept>
#include <string_view>

struct SkillPacketReplayAccess {
    static void SetCurrent(CGameMode* mode) {
        g_modeMgr.m_curMode=mode; g_modeMgr.m_curModeType=mode?1:0;
    }
    static void SetLogin(CLoginMode* mode) {
        g_modeMgr.m_curMode=mode;
        g_modeMgr.m_curModeType=0;
    }
};
namespace {
constexpr int Width=1300, Height=640;
void Require(bool ok,const char* text) {if(!ok)throw std::runtime_error(text);}
class FixtureImages final : public QQuickImageProvider {
public:
    bool obtainIcons=false;
    bool testWallpaper=false;
    FixtureImages(bool obtain=false, QQuickImageProvider* cutin=nullptr)
        :QQuickImageProvider(Image),obtainIcons(obtain),m_cutin(cutin){}
    QImage requestImage(const QString& id,QSize* size,const QSize& requestedSize) override {
        if (testWallpaper && id.startsWith("wallpaper?")) {
            // A centered square should remain square, with filtered edges.
            QImage image(160,90,QImage::Format_RGB32);
            image.fill(Qt::black);
            QPainter painter(&image);
            painter.fillRect(70,35,20,20,Qt::white);
            painter.end();
            if (size) *size=image.size();
            return image;
        }
        if (m_cutin && (id == "cutin" || id.startsWith("cutin?") || id.startsWith("pettaming?") || id.startsWith("petportrait?") || id.startsWith("art/"))) {
            return m_cutin->requestImage(id, size, requestedSize);
        }
        if(obtainIcons&&id.startsWith("item/")) {
            QImage image(24,24,QImage::Format_ARGB32);image.fill(Qt::transparent);
            QPainter painter(&image);painter.fillRect(3,3,18,18,id.contains("identified=0")?QColor("#a050c0"):QColor("#dc781e"));painter.end();
            if(size)*size=image.size();return image;
        }
        QImage image(1,1,QImage::Format_ARGB32); image.fill(Qt::transparent);
        if(size)*size=image.size(); return image;
    }
private:
    std::unique_ptr<QQuickImageProvider> m_cutin;
};
void Frames(QGuiApplication& app,QQuickView& view) {
    view.requestUpdate(); for(int i=0;i<6;++i){app.processEvents();QThread::msleep(20);}
    if (qEnvironmentVariableIsSet("RO_AUDIT_TEXT")) AuditText(view.rootObject());
}
QQuickItem* Find(QQuickItem* root,const QString& name) {
    if(root->objectName()==name)return root;
    for(auto* child:root->childItems())if(auto* found=Find(child,name))return found;
    return nullptr;
}
int VisibleBagTiles(QQuickItem* root) {
    int count=root->objectName().startsWith("commerceTile_inventory_") && root->isVisible()
        && root->property("item").toMap().value("id").toUInt()!=0 ? 1 : 0;
    for(auto* child:root->childItems())count+=VisibleBagTiles(child);
    return count;
}
void Mouse(QGuiApplication& app,QQuickView& view,QPointF p) {
    QEnterEvent enter(p,p,view.mapToGlobal(p.toPoint()));
    QCoreApplication::sendEvent(&view,&enter);
    QMouseEvent move(QEvent::MouseMove,p,view.mapToGlobal(p.toPoint()),Qt::NoButton,Qt::NoButton,Qt::NoModifier);
    QCoreApplication::sendEvent(&view,&move); Frames(app,view);
}
void Click(QGuiApplication& app,QQuickView& view,QQuickItem* item) {
    Require(item && item->isVisible(),"cart button is missing or hidden");
    const auto p=item->mapToScene(QPointF(item->width()/2,item->height()/2));
    Mouse(app,view,p);
    QMouseEvent press(QEvent::MouseButtonPress,p,view.mapToGlobal(p.toPoint()),Qt::LeftButton,Qt::LeftButton,Qt::NoModifier);
    QMouseEvent release(QEvent::MouseButtonRelease,p,view.mapToGlobal(p.toPoint()),Qt::LeftButton,Qt::NoButton,Qt::NoModifier);
    QCoreApplication::sendEvent(&view,&press);QCoreApplication::sendEvent(&view,&release);Frames(app,view);
}
int Pixels(const QImage& image,const QRect& bounds,QRgb rgb,const QImage* before=nullptr) {
    int count=0;
    for(int y=bounds.top();y<=bounds.bottom();++y)for(int x=bounds.left();x<=bounds.right();++x){
        if((image.pixel(x,y)&0xffffffu)!=(rgb&0xffffffu))continue;
        if(before && (before->pixel(x,y)&0xffffffu)==(rgb&0xffffffu))continue;
        ++count;
    }
    return count;
}
int PixelsNear(const QImage& image,const QRect& bounds,QRgb rgb) {
    const QColor foreground=QColor::fromRgb(rgb);
    const QRect clipped=bounds.intersected(image.rect());
    int count=0;
    for(int y=clipped.top();y<=clipped.bottom();++y)for(int x=clipped.left();x<=clipped.right();++x){
        const auto pixel=image.pixelColor(x,y);
        if(std::abs(pixel.red()-foreground.red())+std::abs(pixel.green()-foreground.green())
            +std::abs(pixel.blue()-foreground.blue())<45)++count;
    }
    return count;
}
void Dispatch(CGameMode& mode,const std::vector<u8>& bytes) {
    PacketView packet{};int consumed=0;
    Require(TryReadPacket(bytes.data(),int(bytes.size()),packet,consumed),"item colour fixture did not frame");
    Require(consumed==int(bytes.size()),"item colour fixture left unframed bytes");
    Require(GetProductionGameModePacketRouter().Dispatch(mode,packet),"item colour fixture missed real router");
}
std::vector<u8> Equipment(u8 lowOpcode,bool identified,u8 bind) {
    // Independent selected EQUIPITEM_INFO[26]: index3, Knife1201, type5,
    // location2/wear0 (visible in the native bag), expiry0, raw bind word at
    // row+24. No client serializer.
    std::vector<u8> bytes={lowOpcode,2,30,0, 3,0,0xb1,4,5,1,2,0,0,0,0,0,
        0,0,0,0,0,0,0,0,0,0,0,0,0,0};
    bytes[9]=identified?1:0;bytes[28]=bind;return bytes;
}
void SelectInventoryFixtureTab(int tab) {
    ro::commerce::Command command;command.action="inventoryTab";command.tab=tab;
    Require(ro::commerce::Action(command),"inventory fixture tab action failed");
}

template<class Window> QPoint Hover(Window& window) {
    typename Window::DisplayData data;
    Require(window.GetDisplayDataForQt(&data),"real native item display failed");
    for(const auto& slot:data.displaySlots)if(slot.occupied){
        QPoint p(slot.x+slot.width/2,slot.y+slot.height/2);
        window.OnMouseMove(p.x(),p.y());return p;
    }
    std::cerr<<"native hover missing: title="<<data.title<<" tab="<<data.currentTab<<" count="<<data.currentItemCount
        <<" slots="<<data.displaySlots.size()<<" size="<<window.m_w<<','<<window.m_h<<'\n';
    throw std::runtime_error("real native equipment tab has no occupied slot");
}
template<class Window> QImage Native(Window& window,QRgb expected,int width=Width,int height=Height) {
    ArgbDibSurface surface;Require(surface.EnsureSize(width,height),"native item DIB failed");
    std::fill_n(surface.GetPixels(),width*height,0xff181b20u);
    window.DrawNativeToHdc(surface.GetDC());
    QImage before=QImage(reinterpret_cast<uchar*>(surface.GetPixels()),width,height,width*4,QImage::Format_RGB32).copy();
    window.DrawNativeHoverOverlay(surface.GetDC(),RECT{0,0,width,height});
    QImage image=QImage(reinterpret_cast<uchar*>(surface.GetPixels()),width,height,width*4,QImage::Format_RGB32).copy();
    Require(Pixels(image,image.rect(),expected,&before)>8,"native hover did not paint source-defined foreground");
    return image;
}
}

#include "ItemCardNameRenderChecks.inc"
#include "SpecialItemNameRenderChecks.inc"
#include "RentalItemRenderChecks.inc"
#include "CommerceItemDetailRenderChecks.inc"
#include "ItemCategoryRenderChecks.inc"
#include "ItemDetailToggleRenderChecks.inc"
#include "NpcShopDetailRenderChecks.inc"
#include "NpcShopAmountRenderChecks.inc"
#include "NpcShopQuantityRenderChecks.inc"
#include "InventoryTabStartupRenderChecks.inc"
#include "InventoryGeometryRenderChecks.inc"
#include "ItemDetailGeometryRenderChecks.inc"
#include "ItemCardDetailRenderChecks.inc"
#include "InventoryShowRenderChecks.inc"
#include "InventoryMutationRenderChecks.inc"
#include "ItemObtainRenderChecks.inc"
#include "ItemUseFeedbackRenderChecks.inc"
#include "RecoveryDeltaRenderChecks.inc"
#include "StandingResurrectionRenderChecks.inc"
#include "ChatWindowStateRenderChecks.inc"
#include "NpcProgressRenderChecks.inc"
#include "CutinRenderChecks.inc"
#include "TalkboxRenderChecks.inc"

int main(int argc,char** argv) {
    qputenv("QT_QUICK_BACKEND","software");qputenv("QT_QPA_PLATFORM","offscreen");
    if(qEnvironmentVariableIsEmpty("QT_QPA_PLATFORM_PLUGIN_PATH"))qputenv("QT_QPA_PLATFORM_PLUGIN_PATH",RO_PACKET_QT_PLATFORM_PLUGINS);
    QGuiApplication app(argc,argv);
    try {
        const QString output=QDir::cleanPath(argc>1?QString::fromLocal8Bit(argv[1]):QDir::currentPath()+"/item-renders");
        Require(QDir().mkpath(output),"item render directory failed");
        Require(QDir().mkpath(output+"/data"),"item metadata fixture directory failed");
        if (argc > 2 && QString::fromLocal8Bit(argv[2]) == "cutin") {
            CheckCutinRender(app, QDir(output).absolutePath());
            return 0;
        }
        if (argc > 2 && QString::fromLocal8Bit(argv[2]) == "talkbox") {
            CheckTalkboxRender(app, QDir(output).absolutePath());
            return 0;
        }
        const bool specialOnly=argc>2 && QString::fromLocal8Bit(argv[2])=="special-names";
        const bool tipOnly=argc>2 && QString::fromLocal8Bit(argv[2])=="tip-window";
        const bool loginProviderOnly=argc>2 && QString::fromLocal8Bit(argv[2])=="login-provider";
        const bool commandOnly=argc>2 && QString::fromLocal8Bit(argv[2])=="command-window";
        const bool petOnly=argc>2 && QString::fromLocal8Bit(argv[2])=="pet-window";
        const bool rentalOnly=argc>2 && QString::fromLocal8Bit(argv[2])=="rental-items";
        const bool commerceDetailsOnly=argc>2 && QString::fromLocal8Bit(argv[2])=="commerce-details";
        const bool itemCategoriesOnly=argc>2 && QString::fromLocal8Bit(argv[2])=="item-categories";
        const bool itemDetailToggleOnly=argc>2 && QString::fromLocal8Bit(argv[2])=="item-detail-toggle";
        const bool npcShopDetailsOnly=argc>2 && QString::fromLocal8Bit(argv[2])=="npc-shop-details";
        const bool npcShopAmountsOnly=argc>2 && QString::fromLocal8Bit(argv[2])=="npc-shop-amounts";
        const bool npcShopQuantityOnly=argc>2 && QString::fromLocal8Bit(argv[2])=="npc-shop-quantity";
        const bool itemTabsStartup=argc>2 && QString::fromLocal8Bit(argv[2])=="item-tabs-startup";
        const bool itemTabsStartupChild=argc>2 && QString::fromLocal8Bit(argv[2])=="item-tabs-startup-child";
        const bool itemGeometry=argc>2 && QString::fromLocal8Bit(argv[2])=="item-geometry";
        const bool itemGeometryChild=argc>2 && QString::fromLocal8Bit(argv[2])=="item-geometry-child";
        const bool itemDetailGeometry=argc>2 && QString::fromLocal8Bit(argv[2])=="item-detail-geometry";
        const bool itemDetailGeometryChild=argc>2 && QString::fromLocal8Bit(argv[2])=="item-detail-geometry-child";
        const bool itemCardDetail=argc>2 && QString::fromLocal8Bit(argv[2])=="item-card-detail";
        const bool itemCardDetailChild=argc>2 && QString::fromLocal8Bit(argv[2])=="item-card-detail-child";
        const bool recoveryDelta=argc>2 && QString::fromLocal8Bit(argv[2])=="recovery-delta";
        const bool standingResurrection=argc>2 && QString::fromLocal8Bit(argv[2])=="standing-resurrection";
        const bool chatState=argc>2 && QString::fromLocal8Bit(argv[2])=="chat-state";
        const bool broadcastNotice=argc>2 && QString::fromLocal8Bit(argv[2])=="broadcast-notice";
        const bool npcProgressRender=argc>2 && QString::fromLocal8Bit(argv[2])=="npc-progress";
        const bool itemUseFeedback=argc>2 && QString::fromLocal8Bit(argv[2])=="item-use-feedback";
        const bool itemObtain=argc>2 && QString::fromLocal8Bit(argv[2])=="item-obtain";
        const bool inventoryMutations=argc>2 && QString::fromLocal8Bit(argv[2])=="inventory-mutations";
        const bool inventoryShow=argc>2 && QString::fromLocal8Bit(argv[2])=="inventory-show";
        const bool inventoryShowChild=argc>2 && QString::fromLocal8Bit(argv[2])=="inventory-show-child";
        if(inventoryShow) {
            CheckInventoryShowDriver(output);
            std::cout<<"PASS inventory show and map reconstruction\n";return 0;
        }
        if(itemCardDetail) {
            CheckItemCardDetailDriver(output);
            std::cout<<"PASS separate card detail and source hit testing\n";return 0;
        }
        if(itemDetailGeometry) {
            CheckItemDetailGeometryDriver(output);
            std::cout<<"PASS source item detail geometry and viewer\n";return 0;
        }
        if(itemGeometry) {
            CheckInventoryGeometryDriver(output);
            std::cout<<"PASS source inventory geometry and mini lifecycle\n";return 0;
        }
        if(itemTabsStartup) {
            CheckInventoryTabStartupDriver(output);
            std::cout<<"PASS source inventory tab startup and runtime retention\n";return 0;
        }
        InventoryTabViewportFixture inventoryTabViewport;
        if (standingResurrection) {
            SetRuntimeUiScalePercent(100);
            inventoryTabViewport.Create("read-small");
        }
        if(inventoryMutations || itemObtain || itemUseFeedback || recoveryDelta) {
            SetRuntimeUiScalePercent(100);inventoryTabViewport.Create("inventory-mutations");
        }
        if(itemTabsStartupChild || itemGeometryChild || itemDetailGeometryChild || itemCardDetailChild || inventoryShowChild) {
            Require(argc>3,"inventory startup child stage missing");
            const QString stage=QString::fromLocal8Bit(argv[3]);
            SetRuntimeUiScalePercent(100);inventoryTabViewport.Create(stage=="small"?QString("read-small"):stage);
        }
        if(inventoryMutations || itemObtain || itemUseFeedback || recoveryDelta) {
            QFile source(QString::fromUtf8(RO_PACKET_SOURCE_DIR)+"/tools/tests/fixtures/packet-item-data/"+(itemUseFeedback?"item-use-msgstringtable.txt":itemObtain?"item-obtain-msgstringtable.txt":"inventory-ack-msgstringtable.txt"));
            Require(source.open(QIODevice::ReadOnly),"inventory acknowledgement message fixture missing");
            const auto bytes=source.readAll();QFile target(output+"/data/msgstringtable.txt");
            Require(target.open(QIODevice::WriteOnly)&&target.write(bytes)==bytes.size(),"copy inventory acknowledgement messages failed");
        }
        if(specialOnly || rentalOnly) {
            QFile source(QString::fromUtf8(RO_PACKET_SOURCE_DIR)+"/tools/tests/fixtures/packet-item-data/"+(rentalOnly?"rental-msgstringtable.txt":"special-name-msgstringtable.txt"));
            Require(source.open(QIODevice::ReadOnly),"special source message fixture missing");
            const auto bytes=source.readAll();QFile target(output+"/data/msgstringtable.txt");
            Require(target.open(QIODevice::WriteOnly) && target.write(bytes)==bytes.size(),"copy special messages failed");
        }
        if(rentalOnly) {
            QFile source(QString::fromUtf8(RO_PACKET_SOURCE_DIR)+"/tools/tests/fixtures/packet-item-data/rental-idnum2itemdesctable.txt");
            Require(source.open(QIODevice::ReadOnly),"source rental description missing");const auto bytes=source.readAll();
            QFile target(output+"/data/idnum2itemdesctable.txt");Require(target.open(QIODevice::WriteOnly) && target.write(bytes)==bytes.size(),"copy rental description failed");
        }
        if(chatState) {
            Require(SaveSettingsIniString("Graphics", "SkinName", ""), "reset chat skin fixture failed");
            WriteChatComboButtonFixtures(output);
            const QByteArray recipe("1201#\n1 Iron\n10 Jellopy\n#\n");
            QFile target(output + "/data/metalprocessitemlist.txt");
            Require(target.open(QIODevice::WriteOnly) && target.write(recipe) == recipe.size(),
                "write crafting recipe fixture failed");
        }
        if(itemDetailGeometryChild) {
            QByteArray description;
            for(const auto id:{501,1201}) {
                description+=QByteArray::number(id)+"#\n^FF0000SCROLL START^000000\n";
                for(int line=0;line<40;++line)description+="Description line "+QByteArray::number(line)+" wraps inside the fixed source viewer.\n";
                description+="^0000FFSCROLL END^000000\n#\n";
            }
            QFile target(output+"/data/idnum2itemdesctable.txt");
            Require(target.open(QIODevice::WriteOnly)&&target.write(description)==description.size(),"write private long detail descriptions failed");
        }
        for(const QString& table:{QString("idnum2itemdisplaynametable.txt"),QString("num2itemdisplaynametable.txt"),QString("itemslotcounttable.txt"),QString("cardprefixnametable.txt"),QString("cardpostfixnametable.txt"),QString("carditemnametable.txt")}) {
            QFile source(QString::fromUtf8(RO_PACKET_SOURCE_DIR)+"/tools/tests/fixtures/packet-item-data/"+table);
            Require(source.open(QIODevice::ReadOnly),"source-derived item fixture table missing");
            QByteArray bytes=source.readAll();
            // Private synthetic name exercises35-character wrapping and a
            // balloon extending beyond its owner, without changing source data.
            if(itemCardDetailChild&&table=="idnum2itemdisplaynametable.txt")
                bytes+="\n4004#"+QByteArray(70,'W')+"#\n";
            if (commerceDetailsOnly && table == "idnum2itemdisplaynametable.txt")
                bytes += "\n2339#Pantie#\n5068#Evil_Wing_Ears#\n";
            QFile target(output+"/data/"+table);
            Require(target.open(QIODevice::WriteOnly) && target.write(bytes)==bytes.size(),"item fixture table copy failed");
        }
        if (commerceDetailsOnly) {
            QFile descriptions(output + "/data/idnum2itemdesctable.txt");
            Require(descriptions.open(QIODevice::WriteOnly), "open item line break fixture");
            descriptions.write("5058#\r\nMDEF +15\r\n\r\nClass: ^777777Headgear^000000    Defense: ^7777771^000000\r\n"
                "Location: ^777777Upper^000000    Weight: ^77777750^000000\r\n#\r\n");
            QFile icons(output + "/data/idnum2itemresnametable.txt");
            Require(icons.open(QIODevice::WriteOnly), "open legacy equipment resources");
            icons.write("2339#armor_icon#\n5068#ears_icon#\n");
        }
        if(itemObtain) {
            // Declared synthetic resources distinguish identified/unidentified icon selection.
            for(const QString table:{QString("idnum2itemresnametable.txt"),QString("num2itemresnametable.txt")}) {
                QFile file(output+"/data/"+table);Require(file.open(QIODevice::WriteOnly),"open synthetic icon table failed");
                file.write(table.startsWith("id")?"1202#obtain_known#\n":"1202#obtain_unknown#\n");
            }
            for(const auto name:{QString("obtain_known"),QString("obtain_unknown")}) {
                QImage image(24,24,QImage::Format_RGB32);image.fill(QColor(255,0,255));QPainter painter(&image);
                painter.fillRect(3,3,18,18,name.endsWith("known")&&!name.endsWith("unknown")?QColor("#dc781e"):QColor("#a050c0"));painter.end();
                Require(image.save(output+"/"+name+".bmp"),"save synthetic native item icon failed");
            }
        }
        Require(QDir::setCurrent(output),"item fixture working directory failed");
        Require(QFontDatabase::addApplicationFont(QString::fromUtf8(RO_PACKET_SOURCE_DIR)+"/third_party/fonts/NotoSans.ttf")>=0,"bundled item font failed");
        QGuiApplication::setFont(QFont("Noto Sans"));
        CWorld world;CView camera;camera.SetWorld(&world);
        CGameMode mode;mode.m_world=&world;mode.m_view=&camera;SkillPacketReplayAccess::SetCurrent(&mode);
        RegisterDefaultGameModePacketHandlers(GetProductionGameModePacketRouter());
        g_session.ClearInventoryItems();g_session.CloseStorage();ro::commerce::Reset();
        UIItemWnd inventory;inventory.SetShow(1);
        if(!itemGeometryChild && !inventoryShowChild && !itemTabsStartupChild){inventory.Resize(350,420);inventory.Move(20,100);}
        UIStorageWnd storage;storage.SetShow(1);storage.Resize(350,420);storage.Move(900,100);
        g_windowMgr.m_itemWnd=&inventory;g_windowMgr.m_storageWnd=&storage;
        if(!itemTabsStartupChild && !itemGeometryChild && !inventoryShowChild) {
            inventory.OnLBtnDown(inventory.m_x+5,inventory.m_y+58);inventory.OnLBtnUp(inventory.m_x+5,inventory.m_y+58);
            SelectInventoryFixtureTab(1);
        }
        if(!itemTabsStartupChild && !itemGeometryChild && !inventoryShowChild) {
            storage.OnLBtnDown(storage.m_x+5,storage.m_y+58);storage.OnLBtnUp(storage.m_x+5,storage.m_y+58);
        }
        ro::commerce::state.cart.visible=true;ro::commerce::state.cart.x=450;ro::commerce::state.cart.y=100;
        QtUiStateAdapter adapter;auto* state=qobject_cast<QtUiState*>(adapter.stateObject());
        Require(state,"item adapter state missing");state->setLoadingVisible(false);state->setUiScale(1.0);
        int errors=0;
        QQuickView view;view.setColor(QColor("#181b20"));view.resize(Width,Height);view.setResizeMode(QQuickView::SizeRootObjectToView);
        if(itemGeometryChild)view.resize(QString::fromLocal8Bit(argv[3])=="small"?640:1280,QString::fromLocal8Bit(argv[3])=="small"?480:720);
        if(itemDetailGeometryChild || itemCardDetailChild || inventoryShowChild)view.resize(1280,720);
        if(inventoryMutations || itemObtain || itemUseFeedback || recoveryDelta || chatState || broadcastNotice)view.resize(1280,720);
        view.rootContext()->setContextProperty("uiState",adapter.stateObject());
        auto* fixtureImages = new FixtureImages(itemObtain || npcShopAmountsOnly || npcShopQuantityOnly, (petOnly || chatState) ? CreateQtUiImageProvider() : nullptr);
        fixtureImages->testWallpaper = loginProviderOnly;
        view.engine()->addImageProvider("openmidgard",fixtureImages);
        QObject::connect(view.engine(),&QQmlEngine::warnings,[&](const QList<QQmlError>& list){errors+=int(list.size());for(const auto& e:list)std::cerr<<e.toString().toStdString()<<'\n';});
        view.setSource(QUrl::fromLocalFile(QString::fromUtf8(RO_PACKET_SOURCE_DIR)+"/src/qtui/qml/GameOverlay.qml"));
        Require(view.status()!=QQuickView::Error,"actual item QML failed to load");view.show();Frames(app,view);
        if (argc > 2 && QString::fromLocal8Bit(argv[2]) == "sync-benchmark") {
            // A packet-stage request must be consumable by the nested draw batch.
            {
                QTemporaryDir npcDir;
                Require(npcDir.isValid(), "NPC fixture directory");
                const auto old = QDir::currentPath();
                Require(QDir::setCurrent(npcDir.path()) && QDir().mkpath("data/sprite/NPC"), "NPC fixture cwd");
                char act[MAX_PATH]{}, spr[MAX_PATH]{};
                Require(ResolveNonPcSpritePaths(866, act, spr), "NPC path missing");
                for (auto path : {act, spr}) {
                    QFile f(QDir::fromNativeSeparators(QString::fromLocal8Bit(path)).replace('\\', '/'));
                    Require(f.open(QIODevice::WriteOnly) && f.write(path) == qint64(std::strlen(path)), "NPC fixture write");
                }
                // Keep jobs across map update slices without installing an
                // active batch between them or leaking into the next map.
                {
                    AssetReadAhead::MapReads pending;
                    {
                        AssetReadAhead slice(pending);
                        slice.request(act);
                        slice.request(spr);
                        for (int i = 0; i < 3; ++i)
                            slice.request("data/sprite/NPC/absent" + std::to_string(i) + ".spr");
                        Require(!AssetReadAhead::hasPairCapacity(), "map read budget was not applied");
                    }
                    {
                        AssetReadAhead slice(pending);
                        Require(!AssetReadAhead::hasPairCapacity(), "map reads lost across slices");
                        int n = 0;
                        std::unique_ptr<unsigned char[]> bytes(g_fileMgr.GetData(act, &n));
                        Require(bytes && n == int(std::strlen(act)) && !std::memcmp(bytes.get(), act, n)
                            && AssetReadAhead::hasPairCapacity(), "map read consumption did not free its slot");
                    }
                    pending.clear();
                    AssetReadAhead nextMap(pending);
                    Require(AssetReadAhead::hasPairCapacity(), "old reads survived the map reset");
                }
                {
                    AssetReadAhead delayed(AssetReadAhead::visualReads());
                    AssetReadAhead frame(2);
                    AssetReadAhead::requestLooseFile(act, true);
                    AssetReadAhead::requestLooseFile(spr, true);
                    Require(AssetReadAhead::hasPairCapacity(), "delayed effects consumed actor budget");
                }
                {
                    AssetReadAhead delayed(AssetReadAhead::visualReads());
                    AssetReadAhead frame(2);
                    for (auto path : {act, spr}) {
                        AssetReadAhead::requestLooseFile(path);
                        Require(AssetReadAhead::hasPairCapacity(), "effect read lost between frames");
                        int n = 0;
                        std::unique_ptr<unsigned char[]> bytes(g_fileMgr.GetData(path, &n));
                        Require(bytes && n == int(std::strlen(path)) && !std::memcmp(bytes.get(), path, n),
                            "delayed effect changed bytes");
                    }
                }
                AssetReadAhead::resetVisualReads();
                {
                    AssetReadAhead frame;
                    struct BufferedActors : CRagConnection {
                        void append(const std::vector<u8>& bytes) {
                            m_recvQueue.Push(reinterpret_cast<const char*>(bytes.data()), int(bytes.size()));
                        }
                    } stream;
                    std::vector<u8> npc(42), monster(67);
                    npc[0]=0x7c; npc[2]=6; npc[3]=42; npc[21]=866 & 255; npc[22]=866 >> 8;
                    monster[0]=0xec; monster[1]=2; monster[2]=5; monster[3]=43;
                    monster[17]=1273 & 255; monster[18]=1273 >> 8;
                    stream.append(npc);
                    stream.append(monster);
                    stream.append({0x7c,0,6});
                    const PacketView first{0x007c,42,npc.data()};
                    const auto actorsBefore = mode.m_runtimeActors.size();
                    Require(StageBufferedActorSprites(mode, stream, first, 1) == 1
                        && StageBufferedActorSprites(mode, stream, first, 8, 1) == 2
                        && StageBufferedActorSprites(mode, stream, first, 8) == 2,
                        "sprite lookahead crossed the budget or a fragmented frame");
                    Require(mode.m_runtimeActors.size() == actorsBefore && stream.BufferedPackets()->GetSize() == 112,
                        "sprite lookahead dispatched or consumed packets");
                    std::vector<u8> received;
                    Require(stream.RecvPacket(received) && received == npc && stream.RecvPacket(received)
                        && received == monster && stream.BufferedPackets()->GetSize() == 3,
                        "sprite lookahead changed packet order or partial bytes");
                    StageNonPcSpriteFiles(866);
                    AssetReadAhead draw;
                    draw.request(spr);
                    for (auto path : {act, spr}) {
                        int size = 0;
                        std::unique_ptr<unsigned char[]> bytes(g_fileMgr.GetData(path, &size));
                        Require(bytes && size == int(std::strlen(path)) && !std::memcmp(bytes.get(), path, size),
                            "NPC read-ahead changed file contents");
                    }
                }
                {
                    AssetReadAhead isolated(2);
                    CRagConnection empty;
                    std::vector<u8> npc(42);
                    npc[0]=0x7c; npc[2]=6; npc[3]=42; npc[21]=866 & 255; npc[22]=866 >> 8;
                    const PacketView single{0x007c,42,npc.data()};
                    Require(StageBufferedActorSprites(mode, empty, single, 0) == 0 &&
                        !AssetReadAhead::hasPairCapacity(), "isolated NPC pair was not staged");
                    for (auto path : {act, spr}) {
                        int n = 0;
                        std::unique_ptr<unsigned char[]> bytes(g_fileMgr.GetData(path, &n));
                        Require(bytes && n == int(std::strlen(path)) && !std::memcmp(bytes.get(), path, n),
                            "isolated NPC read changed bytes");
                        bytes[0] = 0;
                    }
                }
                const auto checkAct = [&](const QByteArray& expected) {
                    int n = 0;
                    std::unique_ptr<unsigned char[]> bytes(g_fileMgr.GetData(act, &n));
                    Require(bytes && n == expected.size() && !bytes[n] &&
                        !std::memcmp(bytes.get(), expected.constData(), n), "stale or shared NPC data");
                };
                checkAct(QByteArray(act));
                QFile changedFile(QString::fromLocal8Bit(act).replace('\\','/'));
                QByteArray replacement(int(std::strlen(act)), 'x');
                Require(changedFile.open(QIODevice::WriteOnly) &&
                    changedFile.write(replacement) == replacement.size(), "rewrite NPC fixture");
                changedFile.close();
                checkAct(replacement);
                Require(changedFile.remove(), "remove NPC fixture");
                replacement.fill('y');
                Require(changedFile.open(QIODevice::WriteOnly) &&
                    changedFile.write(replacement) == replacement.size(), "replace NPC fixture");
                changedFile.close();
                checkAct(replacement);
                Require(QDir::setCurrent(old), "NPC fixture restore");
            }
            QtNativeTarget native;
            native.info.available = true;
            native.info.colorTarget = &world;
            native.width = Width;
            native.height = Height;
            Require(native.matches(native), "identical native target missed cache");
            auto changed = native;
            changed.info.colorImageLayout++;
            Require(!native.matches(changed), "stale Vulkan layout");
            changed = native; changed.info.colorTargetState++;
            Require(!native.matches(changed), "stale D3D12 resource state");
            changed = native; changed.info.graphicsDevice = &camera;
            Require(!native.matches(changed), "stale device");
            changed = native; changed.info.colorTarget = &camera;
            Require(!native.matches(changed), "stale image");
            changed = native; changed.width++;
            Require(!native.matches(changed), "stale render size");
            changed = native; changed.mirrored = !changed.mirrored;
            Require(!native.matches(changed), "stale orientation");

            QtProjectionMap fields;
            fields.insert("visible", true);
            fields.insert("optional", 1);
            const auto first = fields.finish();
            fields.insert("visible", true);
            fields.insert("optional", 1);
            Require(first.isSharedWith(fields.finish()), "unchanged map was reallocated");
            fields.insert("visible", false);
            Require(fields.finish() == QVariantMap{{"visible", false}} && first.size() == 2,
                "optional projection field survived removal or mutated published state");
            QVariantMap rect{{"x", 5}};
            QVariantList lines{QStringLiteral("hello")};
            fields.insert("rect", rect);
            fields.insert("lines", lines);
            const auto stable = fields.finish();
            fields.insert("rect", rect);
            fields.insert("lines", lines);
            Require(stable.isSharedWith(fields.finish()), "unchanged chat containers republished");
            rect["x"] = 7;
            lines.push_back(QStringLiteral("next"));
            fields.insert("rect", rect);
            fields.insert("lines", lines);
            const auto updated = fields.finish();
            Require(updated["rect"].toMap() == rect && updated["lines"].toList() == lines &&
                stable["lines"].toList().size() == 1, "stale or mutated chat containers");
            fields.insert("rect", QVariantList{});
            Require(fields.finish()["rect"].metaType() == QMetaType::fromType<QVariantList>(),
                "container key retained its old type");
            g_windowMgr.EnsureChatWindowVisible();
            camera.SetInitialCamera(0, -45, 500);
            camera.OnCalcViewInfo();
            g_renderer.m_xoffset = Width / 2;
            g_renderer.m_yoffset = Height / 2;
            CGameActor target;
            target.m_gid = 0x123489abu;
            target.m_isVisible = 1;
            world.RegisterActor(&target);
            mode.m_runtimeActors.emplace(target.m_gid, &target);
            mode.m_actorNameListByGID[target.m_gid].name = "Benchmark";
            for (int scenario = 0; scenario < 3; ++scenario) {
                mode.m_lastLockOnMonGid = scenario ? target.m_gid : 0;
                QElapsedTimer timer;
                constexpr int count = 1000;
                for (int i = -50; i < count; ++i) {
                    if (i == 0) timer.start();
                    if (scenario == 2) g_renderer.m_xoffset = Width / 2 + i % 100;
                    Require(adapter.syncGameplay(mode, RenderBackendType::LegacyDirect3D7,
                        RenderBackendType::LegacyDirect3D7, -1, -1), "benchmark sync failed");
                }
                std::cout << "sync scenario=" << scenario << " us/frame="
                    << timer.nsecsElapsed() / (1000.0 * count) << std::endl;
                Require(state->targetMarker().isValid() == (scenario != 0), "benchmark target projection failed");
            }
            Require(!errors,"benchmark QML warnings");
            world.UnregisterActor(&target);
            mode.m_runtimeActors.erase(target.m_gid);
            view.hide();g_windowMgr.RemoveAllWindows();g_windowMgr.m_itemWnd=nullptr;g_windowMgr.m_storageWnd=nullptr;
            SkillPacketReplayAccess::SetCurrent(nullptr);mode.m_world=nullptr;mode.m_view=nullptr;
            return 0;
        }
        if(npcProgressRender) {
            CheckNpcProgressRender(app,view,state,mode,world,camera,adapter,output);
            Require(errors==0,"NPC progress rendering emitted QML errors");
            QFile file(output+"/npc-progress-render-results.json");
            Require(file.open(QIODevice::WriteOnly),"NPC progress render results open failed");
            file.write(QJsonDocument(QJsonObject{{"native_half_fill_background_edge",bool(RO_PLATFORM_WINDOWS)},
                {"qt_half_fill_background",true},{"cancel_hidden",true},{"qml_errors",errors},{"outcome","PASS"}}).toJson());
            view.hide();g_windowMgr.RemoveAllWindows();g_windowMgr.m_itemWnd=nullptr;g_windowMgr.m_storageWnd=nullptr;
            SkillPacketReplayAccess::SetCurrent(nullptr);mode.m_world=nullptr;mode.m_view=nullptr;
            std::cout<<"PASS NPC progress rendering\n";return 0;
        }
        if(itemTabsStartupChild || itemGeometryChild || itemDetailGeometryChild || itemCardDetailChild || inventoryShowChild) {
            Require(argc>3,"inventory tab persistence child stage missing");
            if(inventoryShowChild)CheckInventoryShowChild(app,view,state,mode,inventory,adapter,output,QString::fromLocal8Bit(argv[3]));
            else if(itemCardDetailChild)CheckItemCardDetailChild(app,view,state,mode,inventory,adapter,output,QString::fromLocal8Bit(argv[3]));
            else if(itemDetailGeometryChild)CheckItemDetailGeometryChild(app,view,state,mode,inventory,adapter,output,QString::fromLocal8Bit(argv[3]));
            else if(itemGeometryChild)CheckInventoryGeometryChild(app,view,state,mode,inventory,adapter,output,QString::fromLocal8Bit(argv[3]));
            else CheckInventoryTabStartupChild(app,view,state,mode,inventory,adapter,output,QString::fromLocal8Bit(argv[3]));
            Require(errors==0,"inventory tab persistence child emitted QML errors");
            view.hide();g_windowMgr.RemoveAllWindows();g_windowMgr.m_itemWnd=nullptr;g_windowMgr.m_storageWnd=nullptr;
            SkillPacketReplayAccess::SetCurrent(nullptr);mode.m_world=nullptr;mode.m_view=nullptr;return 0;
        }
        if(inventoryMutations) {
            CheckInventoryMutationUi(app,view,state,mode,inventory,adapter,output);
            Require(errors==0,"inventory mutation UI emitted QML errors");
            view.hide();g_windowMgr.RemoveAllWindows();g_windowMgr.m_itemWnd=nullptr;g_windowMgr.m_storageWnd=nullptr;
            SkillPacketReplayAccess::SetCurrent(nullptr);mode.m_world=nullptr;mode.m_view=nullptr;
            std::cout<<"PASS inventory mutation acknowledgement rendering\n";return 0;
        }
        if(npcShopQuantityOnly) {
            CheckNpcShopQuantityUi(app,view,state,mode,adapter,output);
            Require(errors==0,"NPC shop quantity UI emitted QML errors");
            QFile file(output+"/npc-shop-quantity-render-results.json");
            Require(file.open(QIODevice::WriteOnly),"NPC quantity summary open failed");
            file.write(QJsonDocument(QJsonObject{{"qml_errors",errors},{"outcome","PASS"}}).toJson());
            view.hide();g_windowMgr.RemoveAllWindows();g_windowMgr.m_itemWnd=nullptr;g_windowMgr.m_storageWnd=nullptr;
            SkillPacketReplayAccess::SetCurrent(nullptr);mode.m_world=nullptr;mode.m_view=nullptr;
            std::cout<<"PASS NPC shop quantity and cancellation rendering\n";return 0;
        }
        if(npcShopAmountsOnly) {
            CheckNpcShopAmounts(app,view,state,mode,adapter,output);
            Require(errors==0,"NPC shop amount UI emitted QML errors");
            QFile file(output+"/npc-shop-amount-render-results.json");
            Require(file.open(QIODevice::WriteOnly),"open NPC shop amount render results failed");
            file.write(QJsonDocument(QJsonObject{{"qml_errors",errors},{"outcome","PASS"}}).toJson());
            view.hide();g_windowMgr.RemoveAllWindows();g_windowMgr.m_itemWnd=nullptr;g_windowMgr.m_storageWnd=nullptr;
            SkillPacketReplayAccess::SetCurrent(nullptr);mode.m_world=nullptr;mode.m_view=nullptr;
            std::cout<<"PASS NPC shop exact amount rendering\n";return 0;
        }
        if(npcShopDetailsOnly) {
            CheckNpcShopDetails(app,view,state,mode,adapter,output);
            Require(errors==0,"NPC shop detail UI emitted QML errors");
            QFile file(output+"/npc-shop-detail-render-results.json");
            Require(file.open(QIODevice::WriteOnly),"open NPC shop detail render results failed");
            file.write(QJsonDocument(QJsonObject{{"qml_errors",errors},{"outcome","PASS"}}).toJson());
            view.hide();g_windowMgr.RemoveAllWindows();g_windowMgr.m_itemWnd=nullptr;g_windowMgr.m_storageWnd=nullptr;
            SkillPacketReplayAccess::SetCurrent(nullptr);mode.m_world=nullptr;mode.m_view=nullptr;
            std::cout<<"PASS NPC shop detail snapshot rendering\n";return 0;
        }
        // Exercise the real Qt layer independently of the paired Windows GDI captures.
        if (tipOnly || commandOnly || petOnly || chatState) {
            inventory.SetShow(0);
            storage.SetShow(0);
            ro::commerce::state.cart.visible = false;
            const auto priorPet = g_session.m_petStatus;
            if (petOnly) {
                g_session.m_petStatus.valid = true;
                g_session.m_petStatus.job = 1011;
                g_session.m_petStatus.name = "Poring";
                g_session.m_petStatus.level = 17;
            }
            const auto refresh = [&] {
                Require(adapter.syncGameplay(mode, RenderBackendType::LegacyDirect3D7,
                    RenderBackendType::LegacyDirect3D7, -1, -1), "panel sync failed");
                adapter.syncChat();
                Frames(app, view);
            };
            const auto open = [&]() -> UIWindow* {
                if (chatState) {
                    g_windowMgr.EnsureChatWindowVisible();
                    g_windowMgr.PushChatEvent("Shared chat replay", 0x20ff20, 0);
                    return g_windowMgr.m_chatWnd;
                }
                return g_windowMgr.MakeWindow(commandOnly ? UIWindowMgr::WID_COMMANDLISTWND :
                    petOnly ? UIWindowMgr::WID_PETINFOWND : UIWindowMgr::WID_TIPOFTHEDAYWND);
            };
            const char* object = commandOnly ? "sourceCommandList" : petOnly ? "sourcePetInfo" :
                chatState ? "chatWindowPanel" : "sourceTip";
            auto* owner = open();
            Require(owner && owner->m_show, "panel controller failed to open");
            if (petOnly) {
                auto* edit = g_windowMgr.m_petInfoWnd->GetNameEdit();
                g_windowMgr.m_editWindow = edit;
                Require(g_windowMgr.OnQtKeyDown(VK_LEFT, false, false, false), "pet Left was not routed");
                g_windowMgr.OnChar('x');
                Require(edit->m_text == "Porinxg", "pet insertion ignored the caret");
                Require(g_windowMgr.OnQtKeyDown(VK_BACK, false, false, false)
                    && std::string(edit->GetText()) == "Poring", "pet edit did not erase exactly once");
                Require(g_windowMgr.OnQtKeyDown(VK_RETURN, false, false, false)
                    && g_windowMgr.m_modalWindow, "pet Enter skipped rename confirmation");
                g_windowMgr.OnKeyDown(VK_ESCAPE);
                Require(!g_windowMgr.m_modalWindow && !g_session.m_petStatus.modified, "pet cancellation failed");
                g_windowMgr.m_editWindow = edit;
            } else if (commandOnly) {
                auto* commands = static_cast<UICommandListWnd*>(owner);
                auto* tab = commands->GetTab();
                const auto service = g_serviceType;
                g_serviceType = ServiceBrazil;
                tab->m_state = 2;
                const auto rows = commands->GetVisibleRows();
                g_serviceType = service;
                tab->m_state = 0;
                Require(rows.size() > 3 && rows[3].caption == u8"Configuração", "Brazilian caption decoding failed");
            } else if (tipOnly) {
                auto* viewer = static_cast<UITipOfTheDayWnd*>(owner)->GetViewer();
                viewer->SetLines("Tips", std::vector<std::string>(50, "Shared tip text"), 65001);
                viewer->OnWheel(-120);
                Require(viewer->GetOffset() > 0, "tip scrolling failed");
                viewer->OnWheel(120);
                Require(viewer->GetOffset() == 0, "tip scrolling failed to return");
            } else {
                g_windowMgr.PushChatEvent("Second shared message", 0x20ff20, 0);
                refresh();
                Require(g_windowMgr.m_chatWnd == owner, "chat append replaced the panel");
            }
            for (const int percent : {100, 125, 150}) {
                SetRuntimeUiScalePercent(percent);
                state->setUiScale(GetConfiguredUiScaleFactor());
                owner->Move(40, 50);
                refresh();
                auto* panel = Find(view.rootObject(), object);
                Require(panel && panel->isVisible() && panel->width() > 0 && panel->height() > 0,
                        "Qt panel missing or empty");
                const auto bounds = panel->mapRectToScene(panel->boundingRect()).toAlignedRect();
                const auto image = view.grabWindow();
                Require(image.rect().intersects(bounds) && image.save(output + QString("/panel-%1.png").arg(percent)),
                        "could not capture visible panel");
                if (!chatState) {
                    owner->Move(80, 90);
                    refresh();
                    auto* moved = Find(view.rootObject(), object);
                    Require(moved && moved->isVisible() && moved->mapRectToScene(moved->boundingRect()).toAlignedRect() != bounds,
                            "panel did not follow its controller");
                }
            }
            g_windowMgr.DeleteWindow(owner);
            if (chatState) {
                // A second chat creation toggles any surviving auxiliary windows off.
                g_windowMgr.DeleteWindow(g_windowMgr.m_subChatWndST);
                g_windowMgr.DeleteWindow(g_windowMgr.m_subChatWndBT);
                g_windowMgr.DeleteWindow(g_windowMgr.m_subChatMiniWnd);
            }
            refresh();
            auto* closed = Find(view.rootObject(), object);
            Require(!closed || !closed->isVisible(), "closed panel still rendered");
            g_session.m_petStatus = priorPet;
            SetRuntimeUiScalePercent(100);
            state->setUiScale(GetConfiguredUiScaleFactor());
            Require(errors == 0, "panel replay emitted QML errors");
#if !RO_PLATFORM_WINDOWS
            view.hide();
            g_windowMgr.RemoveAllWindows();
            g_windowMgr.m_itemWnd = nullptr;
            g_windowMgr.m_storageWnd = nullptr;
            SkillPacketReplayAccess::SetCurrent(nullptr);
            mode.m_world = nullptr;
            mode.m_view = nullptr;
            std::cout << "PASS Qt panel interactions at 100%, 125% and 150% UI scale\n";
            return 0;
#endif
        }
        if(tipOnly) {
            CheckTipWindowUi(app,view,state,mode,adapter,output);
            Require(errors==0,"Tip UI emitted QML warnings/errors");
            view.hide();g_windowMgr.RemoveAllWindows();g_windowMgr.m_itemWnd=nullptr;g_windowMgr.m_storageWnd=nullptr;
            SkillPacketReplayAccess::SetCurrent(nullptr);mode.m_world=nullptr;mode.m_view=nullptr;
            std::cout<<"PASS source Tip native/Qt controls and lifetime\n";return 0;
        }
        if(petOnly) {
            CheckPetWindowUi(app,view,state,mode,adapter,output);
            Require(errors==0,"pet UI emitted QML warnings/errors");
            view.hide();g_windowMgr.RemoveAllWindows();g_windowMgr.m_itemWnd=nullptr;g_windowMgr.m_storageWnd=nullptr;
            SkillPacketReplayAccess::SetCurrent(nullptr);mode.m_world=nullptr;mode.m_view=nullptr;
            std::cout<<"PASS source pet controller native/Qt and modal lifetime\n";return 0;
        }
        if(commandOnly) {
            CheckCommandWindowUi(app,view,state,mode,adapter,output);
            Require(errors==0,"command UI emitted QML warnings/errors");
            view.hide();g_windowMgr.RemoveAllWindows();g_windowMgr.m_itemWnd=nullptr;g_windowMgr.m_storageWnd=nullptr;
            SkillPacketReplayAccess::SetCurrent(nullptr);mode.m_world=nullptr;mode.m_view=nullptr;
            std::cout<<"PASS source command controller native/Qt and help owner\n";return 0;
        }
        if(broadcastNotice) {
            CheckBroadcastNoticeUi(app,view,state,mode,adapter);
            Require(errors==0,"broadcast notice emitted QML warnings/errors");
            view.hide();g_windowMgr.RemoveAllWindows();g_windowMgr.m_itemWnd=nullptr;g_windowMgr.m_storageWnd=nullptr;
            SkillPacketReplayAccess::SetCurrent(nullptr);mode.m_world=nullptr;mode.m_view=nullptr;
            return 0;
        }
        if(loginProviderOnly) {
            // The shared inventory fixture otherwise intercepts login navigation keys.
            g_windowMgr.m_itemWnd = nullptr;
            g_windowMgr.m_storageWnd = nullptr;
            // The common background sits behind the loading panel. Check both
            // crop axes and the 1440p login aspect ratio at actual render time.
            state->setLoadingVisible(true);
            for (const QSize size : {QSize(800,600), QSize(1300,640), QSize(2560,1440)}) {
                view.resize(size);
                Frames(app,view);
                const QImage frame = view.grabWindow();
                const int cx=frame.width()/2, cy=frame.height()/2;
                const double scale = std::max(frame.width()/160.0,frame.height()/90.0);
                const int edge = qRound(scale*10);
                for (bool horizontal : {false,true}) {
                    auto sample = [&](int d) {
                        return qRed(frame.pixel(cx+(horizontal?d:0),cy-(horizontal?0:d)));
                    };
                    Require(sample(edge-qRound(scale))>245 && sample(edge+qRound(scale))<10,
                        "wallpaper stretched or off center");
                    Require(sample(edge)>20 && sample(edge)<235, "wallpaper edge was not filtered");
                }
            }
            state->setLoadingVisible(false);
            view.resize(Width,Height);
            Frames(app,view);
            CheckLoginProviderUi(app, view, mode, adapter);
            Require(errors==0,"login provider UI emitted QML warnings/errors");
            view.hide();g_windowMgr.RemoveAllWindows();g_windowMgr.m_itemWnd=nullptr;g_windowMgr.m_storageWnd=nullptr;
            SkillPacketReplayAccess::SetCurrent(nullptr);mode.m_world=nullptr;mode.m_view=nullptr;
            std::cout<<"PASS Korean channel provider UI and profile gating\n";return 0;
        }
        if(chatState) {
            CheckChatWindowStateUi(app,view,state,mode,adapter,output);
            CheckGuildRankUi(app, view, state, mode, adapter);
            CheckOptionSkinComboUi(app, view, mode, adapter, output);
            CheckStatusRowUpdates(state, mode, adapter);
            Require(errors==0,"chat state UI emitted QML warnings/errors");
            view.hide();g_windowMgr.RemoveAllWindows();g_windowMgr.m_itemWnd=nullptr;g_windowMgr.m_storageWnd=nullptr;
            SkillPacketReplayAccess::SetCurrent(nullptr);mode.m_world=nullptr;mode.m_view=nullptr;
            std::cout<<"PASS chat state native/Qt geometry and history pixels, zero QML errors\n";return 0;
        }
        if(recoveryDelta) {
            CheckRecoveryDeltaUi(app,view,state,mode,inventory,adapter,output);
            Require(errors==0,"recovery-delta UI emitted QML warnings/errors");
            view.hide();g_windowMgr.RemoveAllWindows();g_windowMgr.m_itemWnd=nullptr;g_windowMgr.m_storageWnd=nullptr;
            SkillPacketReplayAccess::SetCurrent(nullptr);mode.m_world=nullptr;mode.m_view=nullptr;
            std::cout<<"PASS recovery-delta native/Qt values, zero QML errors\n";return 0;
        }
        if (standingResurrection) {
            CheckStandingResurrectionMenu(app, view, *state, mode, inventory, adapter, output);
            Require(errors == 0, "recovery menu emitted QML warnings or errors");
            view.hide();
            g_windowMgr.RemoveAllWindows();
            g_windowMgr.m_itemWnd = nullptr;
            g_windowMgr.m_storageWnd = nullptr;
            SkillPacketReplayAccess::SetCurrent(nullptr);
            mode.m_world = nullptr;
            mode.m_view = nullptr;
            std::cout << "PASS standing resurrection native and Qt menu frames\n";
            return 0;
        }
        if(itemUseFeedback) {
            CheckItemUseFeedbackUi(app,view,state,mode,inventory,adapter,output);
            Require(errors==0,"item-use feedback UI emitted QML warnings/errors");
            view.hide();g_windowMgr.RemoveAllWindows();g_windowMgr.m_itemWnd=nullptr;g_windowMgr.m_storageWnd=nullptr;
            SkillPacketReplayAccess::SetCurrent(nullptr);mode.m_world=nullptr;mode.m_view=nullptr;
            std::cout<<"PASS item-use feedback native/Qt notices, zero QML errors\n";return 0;
        }
        if(itemObtain) {
            CheckItemObtainUi(app,view,state,mode,inventory,adapter,output);
            Require(errors==0,"item-obtain UI emitted QML warnings/errors");
            view.hide();g_windowMgr.RemoveAllWindows();g_windowMgr.m_itemWnd=nullptr;g_windowMgr.m_storageWnd=nullptr;
            SkillPacketReplayAccess::SetCurrent(nullptr);mode.m_world=nullptr;mode.m_view=nullptr;
            std::cout<<"PASS item acquisition notification native/Qt rendering, zero QML errors\n";return 0;
        }
        if(itemDetailToggleOnly) {
            CheckItemDetailToggleUi(app,view,state,mode,inventory,storage,adapter,output);
            Require(errors==0,"item detail toggle UI emitted QML errors");
            QFile file(output+"/item-detail-toggle-render-results.json");
            Require(file.open(QIODevice::WriteOnly),"open item detail toggle render results failed");
            file.write(QJsonDocument(QJsonObject{{"qml_errors",errors},{"outcome","PASS"}}).toJson());
            view.hide();g_windowMgr.RemoveAllWindows();g_windowMgr.m_itemWnd=nullptr;g_windowMgr.m_storageWnd=nullptr;
            SkillPacketReplayAccess::SetCurrent(nullptr);mode.m_world=nullptr;mode.m_view=nullptr;
            std::cout<<"PASS primary item detail selection/update rendering\n";return 0;
        }
        if(itemCategoriesOnly) {
            CheckItemCategoryUi(app,view,state,mode,inventory,storage,adapter,output);
            Require(errors==0,"item category UI emitted QML errors");
            QFile file(output+"/item-category-render-results.json");
            Require(file.open(QIODevice::WriteOnly),"open item category render results failed");
            file.write(QJsonDocument(QJsonObject{{"qml_errors",errors},{"outcome","PASS"}}).toJson());
            view.hide();g_windowMgr.RemoveAllWindows();g_windowMgr.m_itemWnd=nullptr;g_windowMgr.m_storageWnd=nullptr;
            SkillPacketReplayAccess::SetCurrent(nullptr);mode.m_world=nullptr;mode.m_view=nullptr;
            std::cout<<"PASS item category source/native/Qt rendering\n";return 0;
        }
        if(commerceDetailsOnly) {
            CheckCommerceItemDetails(app,view,state,mode,adapter,output);
            Require(errors==0,"commerce item details emitted QML errors");
            QFile file(output+"/commerce-detail-render-results.json");
            Require(file.open(QIODevice::WriteOnly),"open commerce detail render results failed");
            file.write(QJsonDocument(QJsonObject{{"qml_errors",errors},{"outcome","PASS"}}).toJson());
            view.hide();g_windowMgr.RemoveAllWindows();g_windowMgr.m_itemWnd=nullptr;g_windowMgr.m_storageWnd=nullptr;
            SkillPacketReplayAccess::SetCurrent(nullptr);mode.m_world=nullptr;mode.m_view=nullptr;
            std::cout<<"PASS commerce item detail context rendering\n";return 0;
        }
        if(rentalOnly) {
            CheckRentalItemUi(app,view,state,mode,inventory,storage,adapter,output);
            Require(errors==0,"rental item UI emitted QML errors");QFile file(output+"/rental-render-results.json");
            Require(file.open(QIODevice::WriteOnly),"open rental render result failed");file.write(QJsonDocument(QJsonObject{{"qml_errors",errors},{"outcome","PASS"}}).toJson());
            view.hide();g_windowMgr.RemoveAllWindows();g_windowMgr.m_itemWnd=nullptr;g_windowMgr.m_storageWnd=nullptr;
            SkillPacketReplayAccess::SetCurrent(nullptr);mode.m_world=nullptr;mode.m_view=nullptr;
            std::cout<<"PASS rental expiry detail/lifetime rendering\n";return 0;
        }
        if(specialOnly) {
            CheckSpecialItemNames(app,view,state,mode,inventory,storage,adapter,output);
            Require(errors==0,"special item UI emitted QML errors");
            QFile file(output+"/special-render-results.json");Require(file.open(QIODevice::WriteOnly),"open special render results failed");
            file.write(QJsonDocument(QJsonObject{{"qml_errors",errors},{"outcome","PASS"}}).toJson());
            view.hide();g_windowMgr.m_itemWnd=nullptr;g_windowMgr.m_storageWnd=nullptr;
            SkillPacketReplayAccess::SetCurrent(nullptr);mode.m_world=nullptr;mode.m_view=nullptr;
            std::cout<<"PASS special item names and delayed producer replies\n";return 0;
        }
        QJsonArray results;std::vector<QImage> contacts;std::vector<QString> contactNames;
        for(bool identified:{true,false})for(u8 bind:{u8(0),u8(1),u8(2)}) {
            const QRgb expected=identified?(bind==2?0xffffff00u:0xffffffffu):0xffaaaaaau;
            const QString name=QString("%1-bind%2").arg(identified?"identified":"unidentified").arg(bind);
            Mouse(app,view,QPointF(Width-1,Height-1));
            Dispatch(mode,Equipment(0xd0,identified,bind));Dispatch(mode,Equipment(0xd2,identified,bind));
            g_session.OpenStorage(1,600);Dispatch(mode,Equipment(0xd1,identified,bind));
            Require(g_session.GetInventoryItemByIndex(3) && g_session.GetInventoryItemByIndex(3)->m_isYours==bind,"inventory raw bind was not retained");
            Require(ro::commerce::state.cartItems.at(3).m_isYours==bind,"cart raw bind was not retained");
            PopulateCommerceUi(state,mode,false);
            const auto invRows=state->commerceData().value("inventoryItems").toList();
            const auto cartRows=state->commerceData().value("cartItems").toList();
            Require(invRows.size()==1 && cartRows.size()==1,"production item rows not populated");
#if RO_PLATFORM_WINDOWS
            if (identified && bind == 0) {
                const auto original = state->commerceData();
                auto populated = original;
                auto bag = original.value("inventory").toMap();
                bag["width"] = 280;
                bag["height"] = 166;
                populated["inventory"] = bag;
                QVariantList items;
                for (int i = 0; i < 80; ++i) {
                    auto row = invRows.front().toMap();
                    row["index"] = i + 2;
                    items.append(row);
                }
                populated["inventoryItems"] = items;
                state->setCommerceData(populated);
                QtChatInput input;
                input.setScene(&view, view.rootObject());
                for (double scale : {1.0, 1.5}) {
                    state->setUiScale(scale);
                    Frames(app, view);
                    auto* scroll = Find(view.rootObject(), "commerceScroll_inventory");
                    Require(scroll && scroll->isVisible(), "inventory scroll viewport missing");
                    const auto wheel = [&](int delta, double x) {
                        const auto point = scroll->mapToScene(QPointF(x, 12)).toPoint();
                        Require(input.handle(GetDesktopWindow(), WM_MOUSEWHEEL, MAKEWPARAM(0, delta),
                            MAKELPARAM(point.x(), point.y()), false, true), "inventory wheel not routed");
                        Frames(app, view);
                    };
                    wheel(-120, 12);
                    Require(scroll->property("contentY").toReal() > 0, "inventory wheel over item ignored");
                    wheel(120, scroll->width() + 6);
                    Require(scroll->property("contentY").toReal() == 0, "inventory wheel over rail ignored");
                }
                state->setUiScale(1.0);
                state->setCommerceData(original);
                Frames(app, view);
            }
#endif
            const QString expectedName=identified?"Knife [3]":"Dagger [3]";
            Require(invRows[0].toMap().value("name").toString()==expectedName
                && cartRows[0].toMap().value("name").toString()==expectedName,"item name metadata/identification or slot suffix changed");
            const QString colour=QColor::fromRgba(expected).name(QColor::HexArgb);
            Require(invRows[0].toMap().value("nameColor").toString()==colour && cartRows[0].toMap().value("nameColor").toString()==colour,
                "production inventory/cart row lost the source-defined name colour");
            const QPoint invPoint=Hover(inventory);
#if RO_PLATFORM_WINDOWS
            auto native=Native(inventory,expected);Require(native.save(output+"/"+name+"-native-inventory.png"),"save native item failed");
#endif
            inventory.OnMouseMove(-100,-100);
            const QPoint storagePoint=Hover(storage);
#if RO_PLATFORM_WINDOWS
            native=Native(storage,expected);Require(native.save(output+"/"+name+"-native-storage.png"),"save native storage failed");
#endif
            Require(adapter.syncGameplay(mode,RenderBackendType::LegacyDirect3D7,RenderBackendType::LegacyDirect3D7,storagePoint.x(),storagePoint.y()),"real gameplay adapter failed");
            bool anchorFound=false;
            for(const auto& value:state->anchors()) {
                const auto anchor=value.toMap();if(anchor.value("kind").toString()!="uiTooltip")continue;
                Require(QColor(anchor.value("foreground").toString())==QColor::fromRgba(expected),"storage tooltip anchor lost source colour");anchorFound=true;
            }
            Require(anchorFound,"real storage hover anchor missing");
            Frames(app,view);QImage qtStorage=view.grabWindow().convertToFormat(QImage::Format_RGB32);
            auto* storageLabel=Find(view.rootObject(),"hoverPlayerName");
            Require(storageLabel && storageLabel->isVisible()
                && storageLabel->property("color").value<QColor>()==QColor::fromRgba(expected),"actual QML storage hover label lost colour");
            const QRect storageBounds=storageLabel->mapRectToScene(storageLabel->boundingRect()).toAlignedRect().intersected(QRect(0,0,Width,Height));
            Require(!storageBounds.isEmpty() && Pixels(qtStorage,storageBounds,expected)>8,"QML storage hover colour pixels absent");
            Require(qtStorage.save(output+"/"+name+"-qt-storage.png"),"save QML storage failed");
            storage.OnMouseMove(-100,-100);state->setAnchors({});
            for(const QString& kind:{QString("inventory"),QString("cart")}) {
                PopulateCommerceUi(state,mode,false);Frames(app,view);
                auto* tile=Find(view.rootObject(),"commerceTile_"+kind+"_3");Require(tile,"actual item tile missing");
                Mouse(app,view,tile->mapToScene(QPointF(tile->width()/2,tile->height()/2)));
                auto* tip=Find(view.rootObject(),"commerceItemTooltip");Require(tip && tip->isVisible(),"real QML item hover tooltip missing");
                auto* label=Find(tip,"commerceItemTooltipText");Require(label,"QML hover name text missing");
                Require(label->property("text").toString()==expectedName+": 1 ea",
                    "item hover did not match the slotted display name");
                Require(label->property("color").value<QColor>()==QColor::fromRgba(expected),"actual QML hover text has wrong colour");
                const QRect bounds=tip->mapRectToScene(tip->boundingRect()).toAlignedRect().intersected(QRect(0,0,Width,Height));
                QImage qt=view.grabWindow().convertToFormat(QImage::Format_RGB32);
                Require(!bounds.isEmpty() && Pixels(qt,bounds,expected)>8,"QML item tooltip pixels lost expected foreground");
                Require(qt.save(output+"/"+name+"-qt-"+kind+".png"),"save QML item failed");
                contacts.push_back(qt.copy(bounds));contactNames.push_back(name+" / "+kind);Mouse(app,view,QPointF(Width-1,Height-1));
                Require(!tip->isVisible(),"QML item hover persisted after pointer exit");
            }
            results.push_back(QJsonObject{{"case",name},{"identified",identified},{"bind",int(bind)},{"expected_argb",colour},{"outcome","PASS"}});
            std::cout<<QJsonDocument(results.last().toObject()).toJson(QJsonDocument::Compact).toStdString()<<'\n';
        }
        // Primary Ref moves equipped items out of the bag. This rewrite keeps
        // authoritative inventory rows centrally, so both projections filter.
        auto checkBag=[&](bool visible,const char* phase){
            PopulateCommerceUi(state,mode,false);
            UIItemWnd::DisplayData nativeData;Require(inventory.GetDisplayDataForQt(&nativeData),"native bag projection failed");
            const int nativeRows=int(std::count_if(nativeData.displaySlots.begin(),nativeData.displaySlots.end(),[](const auto& row){return row.occupied;}));
            const auto rows=state->commerceData().value("inventoryItems").toList();
            Require(nativeRows==int(visible) && nativeData.currentItemCount==int(visible),"native bag rows/count lost the expected wear predicate");
            if(rows.size()!=int(visible) || state->commerceData().value("inventoryCount").toInt()!=int(visible))
                throw std::runtime_error(std::string("Qt bag rows/count diverge from native/source at ")+phase);
            Frames(app,view);
            Require(VisibleBagTiles(view.rootObject())==int(visible),"actual QML bag delegates diverged from source rows");
        };
        auto worn=Equipment(0xd0,true,2);worn[12]=2;
        Dispatch(mode,worn);checkBag(false,"worn snapshot");
        Require(g_session.GetInventoryItemByIndex(3)->m_wearLocation==2,"bag filtering erased authoritative worn state");
        Require(view.grabWindow().save(output+"/bag-worn-snapshot.png"),"save worn bag frame failed");
        mode.m_waitingTakeoffEquipAck=3;
        Dispatch(mode,{0xac,0,3,0,2,0,0});checkBag(false,"failed unequip");
        Require(mode.m_waitingTakeoffEquipAck==0,"unequip failure did not release pending request");
        Dispatch(mode,{0xac,0,3,0,2,0,1});checkBag(true,"successful unequip");
        Require(g_session.GetInventoryItemByIndex(3)->m_wearLocation==0,"successful unequip lost inventory row/wear update");
        Require(view.grabWindow().save(output+"/bag-unequipped.png"),"save unequipped bag frame failed");
        mode.m_waitingWearEquipAck=3;
        Dispatch(mode,{0xaa,0,3,0,2,0,0});checkBag(true,"failed equip");
        Require(mode.m_waitingWearEquipAck==0,"equip failure did not release pending request");
        Dispatch(mode,{0xaa,0,3,0,2,0,1});checkBag(false,"successful equip");
        Require(g_session.GetInventoryItemByIndex(3)->m_wearLocation==2,"successful equip erased authoritative row");
        Require(view.grabWindow().save(output+"/bag-equipped.png"),"save equipped bag frame failed");
        // Empty equipment snapshot clears worn item while normal ammunition
        // remains present and visible, even after its real equip notification.
        Dispatch(mode,{0xe8,2,26,0,4,0,0xd6,6,10,1,9,0,0,0x80,0,0,0,0,0,0,0,0,0,0,0,0});
        Dispatch(mode,{0xd0,2,4,0});SelectInventoryFixtureTab(2);
        inventory.OnLBtnDown(inventory.m_x+5,inventory.m_y+88);inventory.OnLBtnUp(inventory.m_x+5,inventory.m_y+88);
        checkBag(true,"normal ammunition snapshot");
        Require(g_session.GetInventoryItemByIndex(4)->m_wearLocation==0,"normal allowed ammunition slot set actual wear");
        Dispatch(mode,{0x3c,1,4,0});checkBag(true,"equipped ammunition exception");
        Require(g_session.GetInventoryItemByIndex(4)->m_wearLocation==0x8000,"ammo equip did not retain wear mask");
        Require(view.grabWindow().save(output+"/bag-equipped-ammunition.png"),"save ammunition bag frame failed");
        // Return the inventory fixture for the independent cart-hover lifetime check.
        Dispatch(mode,Equipment(0xd0,false,2));
        auto* cartTile=Find(view.rootObject(),"commerceTile_cart_3");Require(cartTile,"cart lifetime fixture tile missing");
        Mouse(app,view,cartTile->mapToScene(QPointF(cartTile->width()/2,cartTile->height()/2)));
        auto* tip=Find(view.rootObject(),"commerceItemTooltip");Require(tip && tip->isVisible(),"cart lifetime hover did not open");
        Dispatch(mode,{0xd2,2,4,0});PopulateCommerceUi(state,mode,false);Frames(app,view);
        Require(!tip->isVisible() && g_session.GetInventoryItemByIndex(3),"cart row removal retained stale hover or changed inventory");
        // Status owns count/weight independently of rows; 012B closes contents,
        // and the actual QML Cart button must still reopen an empty cart.
        Dispatch(mode,{0x21,1,1,0,100,0,0x34,0x30,0,0,0xa0,0x86,1,0});
        Dispatch(mode,Equipment(0xd2,true,2));ro::commerce::state.cart.visible=true;
        PopulateCommerceUi(state,mode,false);Frames(app,view);
        auto checkCartFooter=[&](int count,int weight) {
            const auto data=state->commerceData();
            Require(data.value("cartCount").toInt()==count && data.value("cartWeight").toInt()==weight
                && data.value("cartMaxWeight").toInt()==10000,"cart status projection changed counters or scaled weight twice");
            auto* footer=Find(view.rootObject(),"commerceFooter_cart");
            Require(footer && footer->isVisible(),"actual cart footer missing");
            Require(footer->property("text").toString()==QString("%1 / 100 slots · Weight %2 / 10000").arg(count).arg(weight),
                "rendered cart footer differs from authoritative status");
        };
        checkCartFooter(1,1234);
        Require(view.grabWindow().save(output+"/cart-before-clear.png"),"save cart before clear failed");
        Dispatch(mode,{0x2b,1});PopulateCommerceUi(state,mode,false);Frames(app,view);
        Require(!ro::commerce::state.cart.visible && state->commerceData().value("hasCart").toBool()
            && state->commerceData().value("cartItems").toList().isEmpty(),"cart clear lost presence or retained rows");
        Click(app,view,Find(view.rootObject(),"commerceCartButton"));
        PopulateCommerceUi(state,mode,false);Frames(app,view);
        Require(ro::commerce::state.cart.visible && state->commerceData().value("cartItems").toList().isEmpty(),
            "actual QML button did not reopen the cleared empty cart");
        checkCartFooter(1,1234);
        Require(view.grabWindow().save(output+"/cart-reopened-empty.png"),"save reopened empty cart failed");
        Dispatch(mode,{0x21,1,0,0,100,0,0,0,0,0,0xa0,0x86,1,0});
        PopulateCommerceUi(state,mode,false);Frames(app,view);checkCartFooter(0,0);
        Require(state->commerceData().value("hasCart").toBool(),"empty status removed cart button entitlement");
        Require(view.grabWindow().save(output+"/cart-status-reconciled.png"),"save reconciled cart failed");
        // Ref GetItemName suppresses refine/card composition when unidentified.
        // Both list rows and hover labels retain the declared socket count.
        g_session.ClearInventoryItems();ro::commerce::state.cartItems.clear();
        SelectInventoryFixtureTab(1);
        inventory.OnLBtnDown(inventory.m_x+5,inventory.m_y+58);inventory.OnLBtnUp(inventory.m_x+5,inventory.m_y+58);
        for(bool identified:{true,false}) {
            auto refined=Equipment(0xd0,identified,0);refined[15]=7;Dispatch(mode,refined);
            refined[0]=0xd2;Dispatch(mode,refined);PopulateCommerceUi(state,mode,false);Frames(app,view);
            const QString expectedList=identified?"+7 Knife [3]":"Dagger [3]";
            const QString expectedHover=expectedList+": 1 ea";
            const auto invRows=state->commerceData().value("inventoryItems").toList();
            const auto cartRows=state->commerceData().value("cartItems").toList();
            Require(invRows.size()==1 && cartRows.size()==1
                && invRows[0].toMap().value("name").toString()==expectedList
                && cartRows[0].toMap().value("name").toString()==expectedList,
                "commerce list name leaked refinement on an unidentified item");
            Hover(inventory);shopui::ItemHoverInfo nativeHover;
            Require(inventory.GetHoveredItemForQt(&nativeHover) && QString::fromStdString(nativeHover.text)==expectedHover,
                "native inventory hover name differs from primary GetItemName");
            inventory.OnMouseMove(-100,-100);
            for(const QString& kind:{QString("inventory"),QString("cart")}) {
                auto* tile=Find(view.rootObject(),"commerceTile_"+kind+"_3");Require(tile,"refined item tile missing");
                Mouse(app,view,tile->mapToScene(QPointF(tile->width()/2,tile->height()/2)));
                auto* label=Find(view.rootObject(),"commerceItemTooltipText");
                Require(label && label->isVisible() && label->property("text").toString()==expectedHover,
                    "actual QML refined/unidentified hover differs from primary GetItemName");
                Require(view.grabWindow().save(output+QString("/name-%1-%2.png").arg(identified?"identified":"unidentified",kind)),
                    "save source item name frame failed");
                Mouse(app,view,QPointF(Width-1,Height-1));
            }
        }
        g_session.ClearInventoryItems();ro::commerce::state.cartItems.clear();
        SelectInventoryFixtureTab(2);
        inventory.OnLBtnDown(inventory.m_x+5,inventory.m_y+88);inventory.OnLBtnUp(inventory.m_x+5,inventory.m_y+88);
        for(const u8 amount:{u8(9),u8(1)}) {
            std::vector<u8> normal={0xe8,2,26,0,4,0,0xd6,6,10,1,amount,0,0,0x80,0,0,0,0,0,0,0,0,0,0,0,0};
            Dispatch(mode,normal);normal[0]=0xe9;Dispatch(mode,normal);
            PopulateCommerceUi(state,mode,false);Frames(app,view);
            UIItemWnd::DisplayData nativeData;Require(inventory.GetDisplayDataForQt(&nativeData),"quantity native projection failed");
            auto slot=std::find_if(nativeData.displaySlots.begin(),nativeData.displaySlots.end(),[](const auto& s){return s.occupied;});
            Require(slot!=nativeData.displaySlots.end() && slot->count==amount,"native quantity did not follow replacement snapshot");
            for(const QString& kind:{QString("inventory"),QString("cart")}) {
                auto* count=Find(view.rootObject(),"commerceStackLabel_"+kind+"_4");
                Require(count && count->property("text").toString()==QString::number(amount)
                    && count->isVisible()==(amount>1),"actual QML quantity badge text/visibility is stale");
            }
            Require(view.grabWindow().save(output+QString("/quantity-%1.png").arg(amount)),"save quantity frame failed");
        }
        auto* quantityTile=Find(view.rootObject(),"commerceTile_cart_4");Require(quantityTile,"quantity tile missing");
        Mouse(app,view,quantityTile->mapToScene(QPointF(quantityTile->width()/2,quantityTile->height()/2)));
        Dispatch(mode,{0xe8,2,4,0});Dispatch(mode,{0xe9,2,4,0});PopulateCommerceUi(state,mode,false);Frames(app,view);
        Require(!Find(view.rootObject(),"commerceTile_inventory_4") && !Find(view.rootObject(),"commerceTile_cart_4")
            && !Find(view.rootObject(),"commerceItemTooltip")->isVisible(),"quantity snapshot removal left stale delegates/hover");
        Require(view.grabWindow().save(output+"/quantity-empty.png"),"save empty quantity frame failed");
        CheckCardNameCases(app,view,state,mode,inventory,storage,adapter,output);
        // A shop can re-quote the same item without changing its index.
        auto& shop = ro::commerce::state;
        ro::commerce::Offer offer{};
        offer.item.SetItemId(501);
        offer.item.m_num = 7;
        offer.amount = 2;
        offer.price = 50;
        shop.shopItems = {offer, offer};
        shop.shopQuoteId = 19;
        const auto shopRows = [&] {
            PopulateCommerceUi(state, mode, false);
            return state->commerceData().value("shopItems").toList();
        };
        const auto first = shopRows();
        Require(first.size() == 2 && shopRows() == first, "unchanged shop projection drifted");
        shop.shopQuoteId = 20;
        Require(shopRows().at(0).toMap().value("shopQuoteId").toUInt() == 20, "shop quote stayed stale");
        shop.shopItems[1].amount = 4;
        shop.shopItems[1].price = 60;
        const auto edited = shopRows();
        Require(edited.at(1).toMap().value("count").toUInt() == 4
            && edited.at(1).toMap().value("price").toUInt() == 60
            && edited.at(0).toMap().value("count").toUInt() == 2
            && first.at(1).toMap().value("price").toUInt() == 50, "shop row edits leaked across snapshots");
        shop.shopItems.resize(1);
        shop.shopQuoteId = 0;
        const auto reduced = shopRows();
        Require(reduced.size() == 1 && !reduced.at(0).toMap().contains("shopQuoteId"), "stale shop row or quote");
        shop.shopItems.clear();
        Require(shopRows().isEmpty(), "empty shop retained rows");
        Require(errors==0,"item UI emitted QML warnings/errors");
        QImage contact(760,int(contacts.size())*52,QImage::Format_RGB32);contact.fill(QColor("#181b20"));QPainter painter(&contact);painter.setPen(Qt::white);
        for(size_t i=0;i<contacts.size();++i){painter.drawImage(0,int(i)*52,contacts[i]);painter.drawText(280,int(i)*52+23,contactNames[i]);}painter.end();
        Require(contact.save(output+"/tooltip-contact.png"),"save item contact sheet failed");
        QFile file(output+"/render-results.json");Require(file.open(QIODevice::WriteOnly),"item results open failed");
        file.write(QJsonDocument(QJsonObject{{"cases",results},{"qml_errors",errors},{"hover_exit_and_row_removal",true},{"worn_bag_success_failure_ammunition",true},{"cart_status_clear_reopen",true},{"ordinary_item_name_refine_identification",true},{"quantity_snapshot_badges",true},{"card_name_cases",17},{"outcome","PASS"}}).toJson());
        view.hide();g_windowMgr.m_itemWnd=nullptr;g_windowMgr.m_storageWnd=nullptr;
        SkillPacketReplayAccess::SetCurrent(nullptr);mode.m_world=nullptr;mode.m_view=nullptr;
        std::cout<<"PASS six item colour cases across native inventory/storage and production QML inventory/cart/storage\n";return 0;
    } catch(const std::exception& e) {
        g_windowMgr.m_itemWnd=nullptr;g_windowMgr.m_storageWnd=nullptr;SkillPacketReplayAccess::SetCurrent(nullptr);
        std::cerr<<"FAIL item colour render: "<<e.what()<<'\n';return 1;
    }
}
