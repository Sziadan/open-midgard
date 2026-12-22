// Production inventory acknowledgement effects rendered through the existing
// Qt commerce projection, bound item-detail window, and native inventory.
// Included by ItemColourRenderChecks.cpp.
#include <functional>
#include "ui/UIAuctionWnd.h"
#include "ui/UIChatRoomSettingsWnd.h"
#include "ui/UIEquipWnd.h"
#include "ui/UIItemCompositionWnd.h"
#include "ui/UIItemIdentifyWnd.h"
#include "ui/UIStorageWnd.h"
void CheckInventoryMutationUi(QGuiApplication& app,QQuickView& view,QtUiState* uiState,
    CGameMode& mode,UIItemWnd& inventory,QtUiStateAdapter& adapter,const QString& output)
{
    Require(uiState!=nullptr,"inventory mutation Qt state missing");
    SetRuntimeUiScalePercent(100);
    if(g_windowMgr.m_storageWnd)g_windowMgr.m_storageWnd->SetShow(0);
    ro::commerce::state.cart.visible=false;
    if(g_windowMgr.m_itemInfoWnd)g_windowMgr.DeleteWindow(g_windowMgr.m_itemInfoWnd);
    g_session.ClearInventoryItems();
    struct ActorRestore { u32 aid=g_session.m_aid,gid=g_session.m_gid;~ActorRestore(){g_session.m_aid=aid;g_session.m_gid=gid;} } actorRestore;
    g_session.m_aid=0x10101010u;g_session.m_gid=0x20202020u;
    const auto put16=[](std::vector<u8>& b,size_t at,u16 v){b[at]=u8(v);b[at+1]=u8(v>>8);};
    const auto put32=[](std::vector<u8>& b,size_t at,u32 v){for(int i=0;i<4;++i)b[at+i]=u8(v>>(8*i));};
    const auto sync=[&] {
        Require(adapter.syncGameplay(mode,RenderBackendType::LegacyDirect3D7,
            RenderBackendType::LegacyDirect3D7,0,0),"inventory mutation gameplay sync failed");
        Frames(app,view);
    };
    QJsonArray cases;int frames=0;
    // Selected 02E8 record: index 2, item 501, usable type 0, identified,
    // count 5. The row itself is explicitly 22 bytes after the four-byte header.
    std::vector<u8> list(26,0);list[0]=0xe8;list[1]=2;list[2]=26;
    put16(list,4,2);put16(list,6,501);list[8]=0;list[9]=1;put16(list,10,5);
    Dispatch(mode,list);Dispatch(mode,Equipment(0xd0,true,0));
    SelectInventoryFixtureTab(0);inventory.SetCurrentTab(0);inventory.Move(20,200);inventory.ResizeInventory(280,166);
    sync();
    const ITEM_INFO* potion=g_session.GetInventoryItemByIndex(2);
    Require(potion&&potion->GetItemId()==501&&potion->m_num==5,"selected 02E8 potion fixture missing");
    g_windowMgr.ShowItemInfoWindow(*potion,500,250,ItemInfoSource::Inventory,ItemInfoAction::ForceUpdate);
    sync();
    auto* detail=g_windowMgr.m_itemInfoWnd;UIItemInfoWnd::DisplayData detailData{};
    Require(detail&&detail->GetDisplayDataForQt(&detailData),"bound potion detail did not open");
    detail->Move(500,250);sync();
    const auto hasQuantity=[](const std::vector<std::string>& lines,int n) {
        const std::string expected="Quantity: "+std::to_string(n);
        return std::find(lines.begin(),lines.end(),expected)!=lines.end();
    };
    const auto detailHasText=[&](const QString& text) {
        std::function<bool(QQuickItem*)> visit=[&](QQuickItem* item) {
            if (item->property("text").toString() == text) return true;
            for (auto* child : item->childItems()) if (visit(child)) return true;
            return false;
        };
        auto* viewport=Find(view.rootObject(),"itemInfoDescriptionViewport");
        return viewport && visit(viewport);
    };
    const auto checkDetail=[&](int n) {
        detail->RefreshBoundItem();sync();
        UIItemInfoWnd::DisplayData d{};Require(detail->GetDisplayDataForQt(&d)&&hasQuantity(d.detailLines,n),
            "bound native item detail quantity did not refresh");
        Require(detailHasText(QString("Quantity: %1").arg(n)),
            "actual QML item detail Text did not render the updated quantity");
    };
    const auto rowCount=[&](unsigned index,int expected) {
        const auto rows=uiState->commerceData().value("inventoryItems").toList();
        for(const auto& value:rows){const auto row=value.toMap();if(row.value("index").toUInt()==index)
            return row.value("count").toInt()==expected;}
        return false;
    };
    const auto tileCount=[&](unsigned index,int expected) {
        auto* tile=Find(view.rootObject(),QString("commerceTile_inventory_%1").arg(index));
        if(!tile||!tile->isVisible()||tile->property("item").toMap().value("count").toInt()!=expected)return false;
        bool textFound=false;std::function<void(QQuickItem*)> visit=[&](QQuickItem* item){
            if(item->property("text").toString()==QString::number(expected))textFound=true;
            for(auto* child:item->childItems())visit(child);
        };visit(tile);return textFound;
    };
    const auto capture=[&](const QString& stem) {
        Require(view.grabWindow().save(output+"/inventory-mutation-"+stem+".qml.png"),"save inventory mutation QML frame failed");++frames;
#if RO_PLATFORM_WINDOWS
        Hover(inventory);const QImage native=Native(inventory,0xffffffffu,view.width(),view.height());
        Require(native.save(output+"/inventory-mutation-"+stem+".native.png"),"save inventory mutation native frame failed");++frames;
#endif
    };
    const auto checkNotice=[&](const QString& expected,ro::chat::NoticeType type,bool command,
        u32 color=0x00ff0000u,const QString& captureName={}) {
        const auto& events=g_windowMgr.GetChatEvents();bool sourceFound=false;
        for(const auto& event:events)if(QString::fromUtf8(event.text.c_str()).contains(expected)
            &&event.source.route==ro::chat::NoticeRoute::Normal&&event.source.type==type
            &&(event.color&0x00ffffffu)==color)sourceFound=true;
        Require(sourceFound,"inventory notice missing from the source route or had a wrong color");
        Require(g_windowMgr.m_chatWnd!=nullptr,"inventory acknowledgement chat window was not created");
        auto* chat=g_windowMgr.m_chatWnd;
        chat->SetState(7);chat->Resize(600,200);chat->Move(320,510);chat->SetWindowFocused(true);
        const int tabIndex=command?1:0;
        ChatTabDisplay tab{};Require(chat->GetTabDisplay(tabIndex,&tab)
            &&tab.id==tabIndex&&QString::fromUtf8(tab.label)==(command?"BT":"ST"),
            "actual ST/BT source tab metadata differs");
        const auto layout=chat->GetLayoutDisplay();
        Require(layout.tabs[tabIndex].right>layout.tabs[tabIndex].left,
            "native source tab geometry is empty");
        chat->SelectSourceTab(tabIndex);
        Require(chat->GetSourceTab()==tabIndex&&chat->GetTabDisplay(tabIndex,&tab)&&tab.active!=0,
            "native source tab selection failed");
        sync();
        const auto& sourceRows=chat->GetSourceHistory(command);
        bool nativeRow=false;
        for(const auto& row:sourceRows)if(QString::fromUtf8(row.text.c_str()).contains(expected)
            &&row.color==color)nativeRow=true;
        Require(nativeRow,"selected native source history omitted the colored inventory notice");
        const auto projected=uiState->chatWindowLines();bool qmlRow=false;
        for(int i=0;i<projected.size();++i) {
            const auto item=projected[i].toMap();
            if(item.value("text").toString().contains(expected)) {
                auto* row=Find(view.rootObject(),QString("sourceChatRow%1").arg(i));
                qmlRow=row&&row->isVisible()&&row->property("text").toString().contains(expected)
                    &&(row->property("color").value<QColor>().rgb()&0x00ffffffu)==color;
                if(qmlRow) {
                    const auto pos=row->mapToScene(QPointF(0,0));
                    qmlRow=qRound(pos.y())==chat->m_y+layout.history.top+3+i*14;
                }
            }
        }
        Require(qmlRow,"actual sourceChatRow Text did not render inventory failure notice");
        auto* pane=Find(view.rootObject(),"chatHistoryPane");Require(pane,"actual chat viewport missing");
        const QRect expectedPane(chat->m_x+layout.history.left,chat->m_y+layout.history.top,
            layout.history.right-layout.history.left,layout.history.bottom-layout.history.top);
        Require(pane->isVisible()&&pane->mapRectToScene(pane->boundingRect()).toAlignedRect()==expectedPane,
            "actual source-history viewport geometry diverged from native layout");
        const QRect visible=pane->mapRectToScene(pane->boundingRect()).toAlignedRect()
            .intersected(QRect(0,0,view.width(),view.height()));
        const auto image=view.grabWindow().convertToFormat(QImage::Format_RGB32);
        int red=0;
        for(int y=visible.top();y<=visible.bottom();++y)for(int x=visible.left();x<=visible.right();++x) {
            const auto c=image.pixelColor(x,y);
            if(c.red()>150&&c.green()<90&&c.blue()<90)++red;
        }
        if(color==0x00ff0000u) Require(red>20,"actual Qt notice did not paint red inside the visible chat viewport");
        const QString stem=captureName.isEmpty()?QString("notice-%1").arg(tabIndex):captureName;
        Require(image.save(output+"/inventory-mutation-"+stem+".qml.png"),
            "save visible acknowledgement notice failed");++frames;
    };
    Require(hasQuantity(detailData.detailLines,5),"initial bound detail quantity is not five");
    auto* inventoryPanel=Find(view.rootObject(),"commerce_inventory");
    Require(inventoryPanel&&qRound(inventoryPanel->x())==20
        &&qRound(inventoryPanel->y())==200,"QML inventory geometry did not follow native placement");
    auto* detailWindow=Find(view.rootObject(),"itemInfoWindow");
    Require(detailWindow&&detailWindow->isVisible()&&!QRectF(20,200,280,166).intersects(
        QRectF(detailWindow->x(),detailWindow->y(),detailWindow->width(),detailWindow->height())),
        "item detail overlaps the inventory");

    auto pickupFailure=std::vector<u8>(29,0);pickupFailure[0]=0xd4;pickupFailure[1]=2;pickupFailure[22]=2;
    mode.m_pickupReqItemNaidList={0x12345678};mode.m_lastPickupRequestTick=77;
    g_windowMgr.EnsureChatWindowVisible();
    Require(g_windowMgr.m_chatWnd!=nullptr,"pickup acknowledgement main chat window was not created");
    g_windowMgr.m_chatWnd->SetState(7);
    Dispatch(mode,pickupFailure);sync();checkNotice(QStringLiteral("You cannot carry more items because you are overweight."),ro::chat::NoticeType::None,false);
    cases.push_back(QJsonObject{{"case","02D4 failure renders the red overweight notice in actual Qt chat"},{"outcome","PASS"}});

    // Same-index expanded pickup adds two while retaining the original row metadata.
    auto pickup=std::vector<u8>(29,0);pickup[0]=0xd4;pickup[1]=2;
    put16(pickup,2,2);put16(pickup,4,2);put16(pickup,6,501);pickup[8]=1;pickup[21]=0;put32(pickup,23,0xAABBCCDD);put16(pickup,27,2);
    Dispatch(mode,pickup);sync();potion=g_session.GetInventoryItemByIndex(2);
    Require(potion&&potion->m_num==7&&potion->GetItemId()==501&&potion->m_itemType==0&&potion->m_isIdentified==1,
        "same-index pickup count or existing metadata changed incorrectly");
    Require(rowCount(2,7)&&tileCount(2,7),"pickup quantity did not reach Qt model and actual tile text");
    checkDetail(7);capture("pickup-seven");
    cases.push_back(QJsonObject{{"case","02D4 adds two to selected 02E8 stack and refreshes actual Qt/native quantity"},{"outcome","PASS"}});

    // Basic use remainder is authoritative, including an increase.
    std::vector<u8> use={0xa8,0,2,0,9,0,1};Dispatch(mode,use);sync();
    Require(g_session.GetInventoryItemByIndex(2)&&g_session.GetInventoryItemByIndex(2)->m_num==9
        &&rowCount(2,9)&&tileCount(2,9),"00A8 authoritative count nine failed to update Qt inventory");
    checkDetail(9);capture("basic-use-nine");
    cases.push_back(QJsonObject{{"case","00A8 authoritative remaining count updates Qt tile and bound detail"},{"outcome","PASS"}});

    // Extended local ack applies its remaining count; remote actor does not.
    auto extended=std::vector<u8>(13,0);extended[0]=0xc8;extended[1]=1;put16(extended,2,2);put16(extended,4,501);
    put32(extended,6,g_session.m_aid);put16(extended,10,3);extended[12]=1;Dispatch(mode,extended);sync();
    Require(g_session.GetInventoryItemByIndex(2)->m_num==3&&rowCount(2,3)&&tileCount(2,3),"local 01C8 count three failed");
    checkDetail(3);capture("extended-use-three");
    put16(extended,10,0);put32(extended,6,g_session.m_gid);Dispatch(mode,extended);sync();
    Require(g_session.GetInventoryItemByIndex(2)->m_num==3&&rowCount(2,3),"remote 01C8 changed local inventory count");
    cases.push_back(QJsonObject{{"case","01C8 local count applies and a remote AID matching the character ID leaves it intact"},{"outcome","PASS"}});

    use[4]=1;use[5]=0;use[6]=0;Dispatch(mode,use);sync();
    Require(g_session.GetInventoryItemByIndex(2)->m_num==3&&rowCount(2,3),"failed 00A8 changed authoritative inventory count");
    checkDetail(3);cases.push_back(QJsonObject{{"case","failed 00A8 leaves quantity and detail unchanged"},{"outcome","PASS"}});
    auto* quantityPrompt = static_cast<UINpcInputWnd*>(g_windowMgr.MakeWindow(UIWindowMgr::WID_NPCINPUTWND));
    Require(quantityPrompt, "could not create the inventory quantity prompt");
    quantityPrompt->OpenGameNumberPrompt("Enter amount to drop",
        CGameMode::GameMsg_RequestDropInventoryItem, 2, 3, 3, nullptr, 501);
    auto drop=std::vector<u8>{0xaf,0,2,0,0,0};Dispatch(mode,drop);sync();
    Require(g_session.GetInventoryItemByIndex(2)&&g_session.GetInventoryItemByIndex(2)->m_num==3&&rowCount(2,3)
        && uiState->npcInputVisible(), "00AF zero acknowledgement deleted the stack or closed its prompt");
    put16(drop,4,1);Dispatch(mode,drop);sync();
    Require(g_session.GetInventoryItemByIndex(2)&&g_session.GetInventoryItemByIndex(2)->m_num==2
        && uiState->npcInputVisible(), "partial 00AF did not decrement the stack or retain its prompt");
    put16(drop,4,2);Dispatch(mode,drop);sync();
    Require(!g_session.GetInventoryItemByIndex(2)&&!Find(view.rootObject(),"commerceTile_inventory_2"),"full 00AF removal left inventory tile");
    detail->RefreshBoundItem();sync();
    Require(!detail->m_show&&!Find(view.rootObject(),"itemInfoWindow")->isVisible(),"full removal did not hide bound native and Qt item detail");
    Require(view.grabWindow().save(output+"/inventory-mutation-stack-removed.qml.png"),"save removed-stack QML frame failed");++frames;
#if RO_PLATFORM_WINDOWS
    const int frameWidth=view.width(),frameHeight=view.height();
    ArgbDibSurface emptySurface;Require(emptySurface.EnsureSize(frameWidth,frameHeight),"removed-stack native surface failed");
    std::fill_n(emptySurface.GetPixels(),frameWidth*frameHeight,0xff181b20u);inventory.DrawNativeToHdc(emptySurface.GetDC());
    const QImage emptyNative=QImage(reinterpret_cast<uchar*>(emptySurface.GetPixels()),frameWidth,frameHeight,frameWidth*4,QImage::Format_RGB32).copy();
    Require(emptyNative.save(output+"/inventory-mutation-stack-removed.native.png"),"save removed-stack native frame failed");++frames;
#endif
    cases.push_back(QJsonObject{{"case","00AF zero preserves, positive count decrements and full removal clears bound detail"},{"outcome","PASS"}});

    // These packet pairs intentionally dispatch before any UI refresh.
    Dispatch(mode,pickup);
    sync();
    Require(!uiState->npcInputVisible() && !quantityPrompt->IsGameNumberPromptFor(CGameMode::GameMsg_RequestDropInventoryItem),
        "same-ID inventory replacement retained the fully removed drop prompt");
    const std::array<std::vector<u8>,3> removals{{
        {0xaf,0,2,0,2,0},
        {0xa8,0,2,0,0,0,1},
        {0xe8,2,4,0}
    }};
    for (const auto& removal : removals) {
        potion = g_session.GetInventoryItemByIndex(2);
        Require(potion && potion->GetItemId()==501 && potion->m_num==2,
            "inventory detail reuse fixture lost its starting stack");
        g_windowMgr.ShowItemInfoWindow(*potion,500,250,ItemInfoSource::Inventory,ItemInfoAction::ForceUpdate);
        checkDetail(2);
        quantityPrompt->OpenGameNumberPrompt("Enter amount to store",
            CGameMode::GameMsg_RequestStorageStoreItem, 2, 2, 2, nullptr, 501);
        Dispatch(mode,removal);
        Dispatch(mode,pickup);
        sync();
        const auto message = "same-ID inventory replacement opened the old detail after packet " + std::to_string(removal[0]);
        Require(rowCount(2,2) && tileCount(2,2) && !detail->HasItem()
            && !Find(view.rootObject(),"itemInfoWindow")->isVisible(), message.c_str());
        Require(!uiState->npcInputVisible()
            && !quantityPrompt->IsGameNumberPromptFor(CGameMode::GameMsg_RequestStorageStoreItem),
            "same-ID inventory replacement retained the inventory-to-storage prompt");
    }
    Dispatch(mode,removals.front());
    cases.push_back(QJsonObject{{"case","ordinary inventory withdrawals and empty snapshots retire detail before same-ID reuse"},{"outcome","PASS"}});

    // The NPC refine script sends a presentation removal and re-add after
    // success or downgrade. Render between frames as TCP may split that pair.
    auto refineSeed = Equipment(0xd0,true,0);
    refineSeed[15] = 4;
    Dispatch(mode,refineSeed);
    const auto* refineItem = g_session.GetInventoryItemByIndex(3);
    Require(refineItem,"NPC refine fixture did not receive its starting item");
    const ITEM_INFO refineSnapshot = *refineItem;
    g_windowMgr.ShowItemInfoWindow(refineSnapshot,500,250,ItemInfoSource::Inventory,ItemInfoAction::ForceUpdate);
    auto* refineDetail = g_windowMgr.m_itemInfoWnd;
    const auto expectRefineName = [&](const QString& prefix) {
        sync();
        const auto* label = Find(view.rootObject(),"itemInfoName");
        UIItemInfoWnd::DisplayData data{};
        Require(refineDetail && refineDetail->m_show && refineDetail->GetDisplayDataForQt(&data)
            && QString::fromStdString(data.name).startsWith(prefix)
            && label && label->isVisible() && label->property("text").toString().startsWith(prefix),
            "bound item detail lost its value or closed during the NPC refresh");
    };
    expectRefineName(QStringLiteral("+4"));
    for (const auto& [result, level] : std::array<std::pair<u8,u8>,2>{{{0,5},{2,3}}}) {
        const auto prefix = QStringLiteral("+%1").arg(level);
        Dispatch(mode,{0x88,1,result,0,3,0,level,0});
        if (result == 0) expectRefineName(prefix);
        Dispatch(mode,{0xaf,0,3,0,1,0});
        Require(!g_session.GetInventoryItemByIndex(3),"NPC refresh removal did not reach the inventory");
        expectRefineName(prefix);
#if RO_PLATFORM_WINDOWS
        ArgbDibSurface refineSurface;
        Require(refineSurface.EnsureSize(frameWidth,frameHeight),"NPC refine native surface failed");
        constexpr u32 background = 0xff181b20u;
        auto* pixels = refineSurface.GetPixels();
        std::fill_n(pixels,frameWidth*frameHeight,background);
        refineDetail->DrawNativeToHdc(refineSurface.GetDC());
        Require(std::any_of(pixels,pixels+frameWidth*frameHeight,[](u32 pixel) {return pixel != background;}),
            "native item detail did not paint during the NPC refresh");
#endif
        Dispatch(mode,{0xd4,2,3,0,1,0,0xb1,4,1,0,level,0,0,0,0,
            0,0,0,0,2,0,5,0,0,0,0,0,0,0});
        expectRefineName(prefix);
    }
    Dispatch(mode,{0xaf,0,3,0,1,0});
    sync();
    Require(!refineDetail->m_show,"settled refine kept the detail open on a later removal");
    Dispatch(mode,refineSeed);
    const auto* restoredKnife = g_session.GetInventoryItemByIndex(3);
    Require(restoredKnife,"refine break fixture did not restore its starting item");
    g_windowMgr.ShowItemInfoWindow(*restoredKnife,500,250,ItemInfoSource::Inventory,ItemInfoAction::ForceUpdate);
    Dispatch(mode,{0x88,1,1,0,3,0,0,0});
    Dispatch(mode,{0xaf,0,3,0,1,0});
    sync();
    Require(!refineDetail->m_show && !g_session.GetInventoryItemByIndex(3),
        "broken refine item kept its inventory detail open");
    g_windowMgr.ShowItemInfoWindow(refineSnapshot,500,250,ItemInfoSource::Snapshot,ItemInfoAction::ForceUpdate);
    expectRefineName(QStringLiteral("+4"));
    Dispatch(mode,refineSeed);
    Dispatch(mode,{0x88,1,0,0,3,0,5,0});
    Dispatch(mode,{0xaf,0,3,0,1,0});
    expectRefineName(QStringLiteral("+4"));
    refineDetail->SetShow(0);
    Dispatch(mode,refineSeed);
    const auto* beforeRefineReset = g_session.GetInventoryItemByIndex(3);
    Require(beforeRefineReset,"map reset refine fixture lost its starting equipment");
    g_windowMgr.ShowItemInfoWindow(*beforeRefineReset,500,250,ItemInfoSource::Inventory,ItemInfoAction::ForceUpdate);
    Dispatch(mode,{0x88,1,0,0,3,0,5,0});
    Dispatch(mode,{0xaf,0,3,0,1,0});
    expectRefineName(QStringLiteral("+5"));
    ro::commerce::ResetForMapEntry(false);
    Dispatch(mode,{0xd4,2,3,0,1,0,0xb1,4,1,0,5,0,0,0,0,
        0,0,0,0,2,0,5,0,0,0,0,0,0,0});
    sync();
    Require(g_session.GetInventoryItemByIndex(3) && !refineDetail->HasItem() && !uiState->itemInfoVisible(),
        "map-entry clear let a pending refine detail attach to the replacement inventory row");
    Dispatch(mode,Equipment(0xd0,true,0));
    cases.push_back(QJsonObject{{"case","npc-refine-inventory-detail-refresh"},{"outcome","PASS"}});

    const auto openRepairDetail = [&](ItemInfoSource source) {
        const auto* item = g_session.GetInventoryItemByIndex(3);
        Require(item,"repair view fixture did not receive its equipment");
        g_windowMgr.ShowItemInfoWindow(*item,500,250,source,ItemInfoAction::ForceUpdate);
    };
    const auto expectRepairCondition = [&](u16 id, bool inventoryDamaged, bool viewDamaged) {
        sync();
        const auto* item = g_session.GetInventoryItemByIndex(3);
        Require(item && item->GetItemId() == id && bool(item->m_isDamaged) == inventoryDamaged,
            "repair transcript changed the wrong inventory item or condition");
        const auto* window = g_windowMgr.m_itemInfoWnd;
        const auto* qmlWindow = Find(view.rootObject(),"itemInfoWindow");
        UIItemInfoWnd::DisplayData data{};
        Require(window && window->m_show && window->GetDisplayDataForQt(&data)
            && qmlWindow && qmlWindow->isVisible(),"repair transcript closed the open item detail");
        const bool nativeDamaged = std::find(data.detailLines.begin(),data.detailLines.end(),
            "Condition: Damaged") != data.detailLines.end();
        Require(nativeDamaged == viewDamaged && detailHasText(QStringLiteral("Condition: Damaged")) == viewDamaged,
            "repair transcript displayed the wrong item condition");
    };
    const std::vector<u8> repairSuccess{0xfe,1,3,0,0};
    auto ownerEquipment = Equipment(0xd0,true,0);
    ownerEquipment[14] = 1;
    auto casterEquipment = ownerEquipment;
    put16(casterEquipment,6,1202);
    auto material = list;
    put16(material,6,1002);
    material[8] = 3;
    put16(material,10,2);

    // The caster receives only material removal and the target's encoded slot.
    Dispatch(mode,casterEquipment);
    Dispatch(mode,material);
    openRepairDetail(ItemInfoSource::Inventory);
    expectRepairCondition(1202,true,true);
    Dispatch(mode,{0xfe,1,3,0,1});
    expectRepairCondition(1202,true,true);
    Require(g_session.GetInventoryItemByIndex(2)->m_num == 2,"repair failure consumed material");
    Dispatch(mode,{0xaf,0,2,0,1,0});
    Dispatch(mode,repairSuccess);
    expectRepairCondition(1202,true,true);
    Require(g_session.GetInventoryItemByIndex(2)->m_num == 1,"repair success did not consume one material");

    // The owner receives the repaired row before the notice at the same index.
    Dispatch(mode,{0xe8,2,4,0});
    Dispatch(mode,ownerEquipment);
    openRepairDetail(ItemInfoSource::Inventory);
    expectRepairCondition(1201,true,true);
    Dispatch(mode,Equipment(0xd0,true,0));
    expectRepairCondition(1201,false,false);
    Dispatch(mode,repairSuccess);
    expectRepairCondition(1201,false,false);
    Dispatch(mode,ownerEquipment);
    openRepairDetail(ItemInfoSource::Snapshot);
    Dispatch(mode,Equipment(0xd0,true,0));
    Dispatch(mode,repairSuccess);
    expectRepairCondition(1201,false,true);
    g_windowMgr.m_itemInfoWnd->SetShow(0);
    cases.push_back(QJsonObject{{"case","repair-owner-and-caster-detail"},{"outcome","PASS"}});

    // Equipment acknowledgement projection keeps the worn item in equipment rows,
    // while source inventory continues to contain the row and wear flag.
    SelectInventoryFixtureTab(1);inventory.SetCurrentTab(1);sync();
    auto* equipment=static_cast<UIEquipWnd*>(g_windowMgr.MakeWindow(UIWindowMgr::WID_EQUIPWND));
    Require(equipment,"local equipment window did not open");equipment->Move(640,100);sync();
    auto equipFail=std::vector<u8>{0xaa,0,3,0,2,0,2};Dispatch(mode,equipFail);sync();
    auto* knife=g_session.GetInventoryItemByIndex(3);Require(knife&&knife->m_wearLocation==0,"failed equip ack changed wear state");
    g_windowMgr.EnsureChatWindowVisible();sync();checkNotice(QStringLiteral("You can't put this item on."),ro::chat::NoticeType::Equip,true);
    auto equipOk=equipFail;equipOk[6]=1;Dispatch(mode,equipOk);sync();
    knife=g_session.GetInventoryItemByIndex(3);Require(knife&&knife->m_wearLocation==2,"successful equip ack did not set wear mask");
    const auto wearRow=[&]()->QVariantMap {for(const auto& v:uiState->commerceData().value("inventoryItems").toList())if(v.toMap().value("index").toUInt()==3)return v.toMap();return {};};
    Require(wearRow().isEmpty()&&!Find(view.rootObject(),"commerceTile_inventory_3"),
        "worn equipment remained in the actual Qt bag");
    UIItemWnd::DisplayData nativeBag{};
    Require(inventory.GetDisplayDataForQt(&nativeBag),"native bag projection missing after equip");
    for(const auto& slot:nativeBag.displaySlots)Require(!slot.occupied||slot.itemId!=1201,
        "worn equipment remained in the native bag");
    bool equippedName=false;const auto equipSlots=uiState->equipData().value("slots").toList();
    for(int i=0;i<equipSlots.size();++i) {
        const auto slot=equipSlots[i].toMap();
        if(slot.value("occupied").toBool()&&slot.value("itemId").toUInt()==1201) {
            auto* name=Find(view.rootObject(),QString("equipmentName%1").arg(i));
            equippedName=name&&name->isVisible()&&name->property("text").toString().contains("Knife");
        }
    }
    Require(equippedName,"actual equipment pane did not show the acknowledged Knife");
    QPointer<QQuickItem> firstCard = Find(view.rootObject(), "equipmentCard0");
    const auto beforeClose = uiState->equipData();
    equipment->m_show = 0;
    sync();
    Require(firstCard && !firstCard->isVisible() && uiState->equipData().isEmpty()
        && !Find(view.rootObject(), "equipmentCard0"), "equipment close leaked stale card data");
    equipment->m_show = 1;
    sync();
    Require(firstCard && firstCard.data() == Find(view.rootObject(), "equipmentCard0")
        && firstCard->isVisible() && uiState->equipData() == beforeClose, "equipment reopen rebuilt or changed cards");
    Require(view.grabWindow().save(output+"/inventory-mutation-equipped.qml.png"),"save equipped frame failed");++frames;
    const auto noticeCount=g_windowMgr.GetChatEvents().size();
    Dispatch(mode,{0xd3,2,3,0});
    Require(g_windowMgr.GetChatEvents().size()==noticeCount+1,"bind packet did not announce the worn item");
    checkNotice(QString::fromStdString(g_windowMgr.GetChatEvents().back().text),
        ro::chat::NoticeType::None,false,0xffff6eu,"equipment-bind");
    Dispatch(mode,{0xbb,2,2,0,0x10,0x10,0x10,0x10});
    Require(g_windowMgr.GetChatEvents().size()==noticeCount+2,"damage packet did not announce the worn item");
    checkNotice(QString::fromStdString(g_windowMgr.GetChatEvents().back().text),
        ro::chat::NoticeType::DamagedEquipment,false,0xff0000u,"equipment-damaged");
    knife=g_session.GetInventoryItemByIndex(3);
    Require(knife&&knife->m_wearLocation==2&&!knife->m_isDamaged&&!knife->m_isYours,
        "a notice changed the equipped row before the authoritative updates");

    UIEquipWnd::DisplayData nativeEquipment;
    Require(equipment->GetDisplayDataForQt(&nativeEquipment),"native equipment detail fixture is missing");
    const auto worn = std::find_if(nativeEquipment.displaySlots.begin(),nativeEquipment.displaySlots.end(),
        [](const auto& slot) { return slot.occupied && slot.itemId == 1201; });
    Require(worn != nativeEquipment.displaySlots.end(),"native equipment card for Knife is missing");
    equipment->OnRBtnDown(worn->x+worn->width/2,worn->y+worn->height/2);
    expectRepairCondition(1201,false,false);
    auto wornDamaged = ownerEquipment;
    put16(wornDamaged,12,2);
    Dispatch(mode,wornDamaged);
    expectRepairCondition(1201,true,true);
    auto wornReplacement = wornDamaged;
    put16(wornReplacement,6,1202);
    auto wornRestored = wornDamaged;
    wornRestored[14] = 0;
    Dispatch(mode,wornReplacement);
    Dispatch(mode,wornRestored);
    sync();
    knife=g_session.GetInventoryItemByIndex(3);
    Require(knife && knife->GetItemId()==1201 && knife->m_wearLocation==2 && !knife->m_isDamaged
        && !g_windowMgr.m_itemInfoWnd->HasItem() && !Find(view.rootObject(),"itemInfoWindow")->isVisible(),
        "successive worn equipment snapshots revived the previous item's detail");
    cases.push_back(QJsonObject{{"case","native worn detail updates in place and retires on same-slot identity change"},{"outcome","PASS"}});

    auto off=std::vector<u8>{0xac,0,3,0,2,0,0};Dispatch(mode,off);sync();
    Require(g_session.GetInventoryItemByIndex(3)->m_wearLocation==2,"failed unequip ack cleared wear state");
    off[6]=1;Dispatch(mode,off);sync();Require(g_session.GetInventoryItemByIndex(3)->m_wearLocation==0,"successful unequip ack retained wear state");
    Require(wearRow().value("equipped").toBool()==false,"unequipped Qt row did not clear equipped state");
    Require(Find(view.rootObject(),"commerceTile_inventory_3")&&wearRow().value("id").toUInt()==1201,
        "unequipped item did not return to the actual Qt bag");
    for(const auto& v:uiState->equipData().value("slots").toList())
        Require(!v.toMap().value("occupied").toBool()||v.toMap().value("itemId").toUInt()!=1201,
            "unequipped Knife remained in equipment slots");
    Require(view.grabWindow().save(output+"/inventory-mutation-equipment.qml.png"),"save equipment mutation frame failed");++frames;
    cases.push_back(QJsonObject{{"case","00AA/00AC acknowledgements keep native inventory and Qt equipped projection synchronized"},{"outcome","PASS"}});
    auto damagedSnapshot=Equipment(0xd0,true,2);
    damagedSnapshot[14]=1;
    Dispatch(mode,damagedSnapshot);sync();
    knife=g_session.GetInventoryItemByIndex(3);
    Require(knife&&knife->m_wearLocation==0&&knife->m_isDamaged==1&&knife->m_isYours==2
        && Find(view.rootObject(),"commerceTile_inventory_3"),
        "authoritative snapshot did not update damage and ownership on the unequipped item");
    cases.push_back(QJsonObject{{"case","equipment notices paint without changing authoritative item state"},{"outcome","PASS"}});

    std::vector<u8> ammo(48,0);
    put16(ammo,0,0x02e8);
    put16(ammo,2,48);
    for (int row=0;row<2;++row) {
        const size_t at=4+22*row;
        put16(ammo,at,static_cast<u16>(4+row));
        put16(ammo,at+2,static_cast<u16>(1750+row));
        ammo[at+4]=10;
        ammo[at+5]=1;
        put16(ammo,at+6,20);
    }
    Dispatch(mode,ammo);
    Dispatch(mode,{0x3c,1,4,0});
    sync();
    const auto firstAmmoSlots=uiState->equipData().value("slots").toList();
    qsizetype ammoSlot=-1;
    for (qsizetype i=0;i<firstAmmoSlots.size();++i) {
        const auto slot=firstAmmoSlots[i].toMap();
        if (slot.value("occupied").toBool() && slot.value("itemId").toUInt()==1750) ammoSlot=i;
    }
    Require(ammoSlot>=0,"013C did not put the first quiver into the Qt equipment panel");
    const auto requireAmmo=[&](u32 id) {
        const auto displayedSlots=uiState->equipData().value("slots").toList();
        Require(ammoSlot<displayedSlots.size(),"ammo slot disappeared from the equipment panel");
        const auto slot=displayedSlots[ammoSlot].toMap();
        const auto* label=Find(view.rootObject(),QStringLiteral("equipmentName%1").arg(ammoSlot));
        Require(slot.value("occupied").toBool()==(id!=0) && slot.value("itemId").toUInt()==id
            && label && label->isVisible()
            && label->property("text").toString()==(id?slot.value("label").toString():QStringLiteral("Empty")),
            "013C did not update the visible ammunition slot");
    };
    requireAmmo(1750);
    Dispatch(mode,{0x3c,1,0,0});sync();
    requireAmmo(1750);
    Dispatch(mode,{0x3c,1,5,0});sync();
    requireAmmo(1751);
    Require(g_session.GetInventoryItemByIndex(4)->m_wearLocation==0,"ammo replacement left the old stack equipped");
    Require(view.grabWindow().save(output+"/inventory-mutation-ammunition.qml.png"),"save ammunition frame failed");
    ++frames;
    Dispatch(mode,{0x3c,1,1,0});sync();
    requireAmmo(0);
    cases.push_back(QJsonObject{{"case","013C equips and replaces visible ammunition and clears only on its sentinel"},{"outcome","PASS"}});

    // The opening receipt registers both windows with the manager, which
    // deletes its children. Use manager-owned windows for this phase.
    g_windowMgr.m_itemWnd=nullptr;
    g_windowMgr.m_storageWnd=nullptr;
    Dispatch(mode,{0xf2,0,0,0,0x58,2});
    auto* storage = g_windowMgr.m_storageWnd;
    Require(storage,"storage status did not create the window");
    storage->Move(350,90);
    UIStorageWnd::QtButtonDisplay consumables{};
    Require(storage->GetQtTabDisplayForQt(0,&consumables) && consumables.visible,
        "storage consumables tab did not open");
    const int tabX=consumables.x+consumables.width/2;
    const int tabY=consumables.y+consumables.height/2;
    storage->OnLBtnDown(tabX,tabY);
    storage->OnLBtnUp(tabX,tabY);
    sync();
    const auto requireCapacity=[&](const QString& expected) {
        const auto* text=Find(view.rootObject(),"storageCapacity");
        Require(uiState->storageVisible() && text && text->isVisible() && text->property("text").toString()==expected,
            "storage status did not reach the visible capacity label");
    };
    requireCapacity(QStringLiteral("0 / 600"));
    auto* whole = Find(view.rootObject(), "storageWholeStack");
    Require(whole && whole->isVisible(), "storage whole stack checkbox missing");
    const auto center = whole->mapToScene(QPointF(whole->width()/2,whole->height()/2)).toPoint();
    const bool original = UIStorageWnd::WholeStack();
    for (bool expected : {!original, original}) {
        storage->OnLBtnDown(center.x(),center.y());
        storage->OnLBtnUp(center.x(),center.y());
        sync();
        Require(UIStorageWnd::WholeStack() == expected && whole->property("checked").toBool() == expected,
            "storage checkbox did not track the shared transfer setting");
    }

    std::vector<u8> addition(22,0);
    put16(addition,0,0x01c4);
    put16(addition,2,70);
    put32(addition,4,5);
    put16(addition,8,501);
    addition[11]=1;
    Dispatch(mode,addition);
    Dispatch(mode,{0xf2,0,1,0,0x58,2});
    sync();
    requireCapacity(QStringLiteral("1 / 600"));
    const auto* stored=g_session.GetStorageItemByIndex(70);
    Require(stored && stored->GetItemId()==501 && stored->m_num==5,
        "selected storage addition did not update the session");
    const auto storageSlots=uiState->storageData().value("slots").toList();
    qsizetype ordinal=-1;
    for (qsizetype i=0;i<storageSlots.size();++i) {
        if (storageSlots[i].toMap().value("itemId").toUInt()==501) ordinal=i;
    }
    Require(ordinal>=0,"storage addition did not populate a rendered row");
    const auto requireQuantity=[&](const QString& expected) {
        const auto* count=Find(view.rootObject(),QStringLiteral("storageQuantity%1").arg(ordinal));
        Require(count && count->isVisible() && count->property("text").toString()==expected,
            "storage delta did not reach the visible row quantity");
    };
    requireQuantity(QStringLiteral("5"));
    Dispatch(mode,{0xf6,0,70,0,0,0,0,0});
    Dispatch(mode,{0xf6,0,70,0,6,0,0,0});
    sync();
    requireQuantity(QStringLiteral("5"));
    Dispatch(mode,{0xf6,0,70,0,2,0,0,0});
    sync();
    requireQuantity(QStringLiteral("3"));
    requireCapacity(QStringLiteral("1 / 600"));
    Require(view.grabWindow().save(output+"/inventory-mutation-storage.qml.png"),"save storage delta frame failed");
    ++frames;
    Dispatch(mode,{0xf2,0,0,0,0x58,2});
    Dispatch(mode,{0xf6,0,70,0,3,0,0,0});
    sync();
    requireCapacity(QStringLiteral("0 / 600"));
    requireQuantity(QString());
    Require(!g_session.GetStorageItemByIndex(70),"empty storage retained a stale row");
    cases.push_back(QJsonObject{{"case","selected storage status, addition, and removal update the visible count and quantity"},{"outcome","PASS"}});

    storage->SetShow(0);
    equipment->SetShow(0);
    Dispatch(mode,Equipment(0xd0,false,0));
    Dispatch(mode,{0x77,1,6,0,3,0});
    auto* const identify = g_windowMgr.m_itemIdentifyWnd;
    Require(identify,"identify list did not create its chooser");
    identify->Move(24,90);
    sync();
    const auto* identifyLabel=Find(view.rootObject(),"itemIdentifyItemLabel");
    Require(uiState->itemIdentifyVisible() && identifyLabel && identifyLabel->isVisible()
        && !identifyLabel->property("text").toString().isEmpty(),"identify choice did not reach the visible row");
    const QString originalLabel=identifyLabel->property("text").toString();
    Dispatch(mode,{0x77,1,6,0,102,0});
    Dispatch(mode,{0x77,1,7,0,3,0,0});
    sync();
    identifyLabel=Find(view.rootObject(),"itemIdentifyItemLabel");
    Require(g_windowMgr.m_itemIdentifyWnd==identify && identifyLabel && identifyLabel->isVisible()
        && identifyLabel->property("text").toString()==originalLabel,"invalid identify lists replaced the chooser");
    Require(view.grabWindow().save(output+"/inventory-mutation-identify.qml.png"),"save identify chooser failed");
    ++frames;
    identify->SetShow(0);
    g_windowMgr.ShowItemInfoWindow(*g_session.GetInventoryItemByIndex(3),500,250,
        ItemInfoSource::Inventory,ItemInfoAction::ForceUpdate);
    auto* const changedDetail = g_windowMgr.m_itemInfoWnd;
    const auto readChangedDetail = [&] {
        UIItemInfoWnd::DisplayData data{};
        Require(changedDetail && g_windowMgr.m_itemInfoWnd == changedDetail
            && changedDetail->GetDisplayDataForQt(&data) && data.itemId == 1201,
            "inventory mutation replaced or closed the open knife detail");
        return data;
    };
    const auto checkDetailName = [&](const UIItemInfoWnd::DisplayData& data) {
        const auto* label = Find(view.rootObject(),"itemInfoName");
        Require(uiState->itemInfoVisible() && label && label->isVisible()
            && label->property("text").toString() == QString::fromStdString(data.name)
            && uiState->itemInfoData().value(QStringLiteral("identified")).toBool() == data.identified,
            "Qt item detail did not reflect the live window name and identification state");
    };
    const auto unidentifiedDetail = readChangedDetail();
    Require(!unidentifiedDetail.identified,"identify fixture opened an already identified detail");
    Dispatch(mode,{0x79,1,3,0,1});
    Require(!g_session.GetInventoryItemByIndex(3)->m_isIdentified,"identify refusal changed the item");
    const auto refusedIdentifyDetail = readChangedDetail();
    Require(!refusedIdentifyDetail.identified && refusedIdentifyDetail.name == unidentifiedDetail.name,
        "identify refusal changed the open detail");
    checkNotice(QStringLiteral("Item identification failed."),ro::chat::NoticeType::None,false);
    checkDetailName(refusedIdentifyDetail);
    Dispatch(mode,{0x79,1,3,0,0});
    Require(g_session.GetInventoryItemByIndex(3)->m_isIdentified,"identify success did not identify the item");
    const auto identifiedDetail = readChangedDetail();
    Require(identifiedDetail.identified && identifiedDetail.name != unidentifiedDetail.name,
        "identify success did not refresh the open detail at the packet boundary");
    checkNotice(QStringLiteral("Item has been identified."),ro::chat::NoticeType::None,false,0x0000ffffu,"identified");
    checkDetailName(identifiedDetail);
    cases.push_back(QJsonObject{{"case","selected identify chooser preserves malformed lists and renders both result notices"},{"outcome","PASS"}});

    ITEM_INFO card{};
    card.m_itemIndex=8;
    card.SetItemId(4001);
    card.m_itemType=6;
    card.m_num=2;
    g_session.SetInventoryItem(card);
    mode.m_lastCardItemIndex=8;
    mode.m_itemCompositionList = {card.GetItemId(), true};
    Dispatch(mode,{0x7b,1,6,0,3,0});
    auto* const composition=g_windowMgr.m_itemCompositionWnd;
    Require(composition,"composition list did not create its chooser");
    composition->Move(24,90);
    sync();
    const auto* compositionLabel=Find(view.rootObject(),"itemCompositionItemLabel");
    Require(uiState->itemCompositionVisible() && compositionLabel && compositionLabel->isVisible()
        && compositionLabel->property("text").toString().contains("Knife"),"composition choice did not paint the equipment");
    composition->SetShow(0);
    const auto checkCardSlot = [](const UIItemInfoWnd::DisplayData& data, unsigned int id) {
        Require(!data.slotEntries.empty() && data.slotEntries.front().itemId == id
            && data.slotEntries.front().occupied == (id != 0),
            "composition result left incorrect card data in the open detail");
    };
    checkCardSlot(readChangedDetail(),0);
    const auto prepareComposition=[&] {mode.m_pendingItemComposition={8,3,4001,1201,{},0};};
    prepareComposition();
    Dispatch(mode,{0x7d,1,3,0,8,0,1});
    Require(g_session.GetInventoryItemByIndex(8)->m_num==2,"composition refusal consumed a card");
    checkCardSlot(readChangedDetail(),0);
    checkNotice(QStringLiteral("Item compounding failed."),ro::chat::NoticeType::None,false);
    prepareComposition();
    mode.m_pendingItemComposition.equipmentId=1202;
    const auto noticesBefore=g_windowMgr.GetChatEvents().size();
    Dispatch(mode,{0x7d,1,3,0,8,0,0});
    Require(g_windowMgr.GetChatEvents().size()==noticesBefore,"stale composition emitted a success notice");
    checkCardSlot(readChangedDetail(),0);
    prepareComposition();
    Dispatch(mode,{0x7d,1,3,0,8,0,0});
    Require(g_session.GetInventoryItemByIndex(8)->m_num==1 && g_session.GetInventoryItemByIndex(3)->m_slot[0]==4001,
        "composition success did not move a card into the equipped item's slot");
    const auto compoundedDetail = readChangedDetail();
    checkCardSlot(compoundedDetail,4001);
    checkNotice(QStringLiteral("Item compounding succeeded."),ro::chat::NoticeType::None,false,0x0000ffffu,"compounded");
    checkDetailName(compoundedDetail);
    const auto qtSlots = uiState->itemInfoData().value(QStringLiteral("slots")).toList();
    Require(!qtSlots.empty() && qtSlots.front().toMap().value(QStringLiteral("itemId")).toUInt() == 4001
        && qtSlots.front().toMap().value(QStringLiteral("occupied")).toBool(),
        "Qt item detail did not project the compounded card");
    Require(view.grabWindow().save(output+"/inventory-mutation-compounded-detail.qml.png"),
        "save compounded item detail failed");
    ++frames;
    cases.push_back(QJsonObject{{"case","open item detail updates in place for successful identification and compounding only"},{"outcome","PASS"}});
    cases.push_back(QJsonObject{{"case","selected composition rows and owned result notices appear in Qt"},{"outcome","PASS"}});

    std::vector<u8> npcReward(32,0);
    put16(npcReward,0,0x07fd);
    put16(npcReward,2,32);
    npcReward[4]=2;
    put16(npcReward,5,501);
    npcReward[7]=24;
    std::memcpy(npcReward.data()+8,"Collector",9);
    auto monsterReward=npcReward;
    monsterReward.resize(56);
    put16(monsterReward,2,56);
    monsterReward[4]=1;
    monsterReward[32]=24;
    std::memcpy(monsterReward.data()+33,"Poring",6);
    auto invalidReward=monsterReward;
    invalidReward[32]=25;
    const auto beforeInvalidReward=g_windowMgr.GetChatEvents().size();
    Dispatch(mode,invalidReward);
    Require(g_windowMgr.GetChatEvents().size()==beforeInvalidReward,"invalid special item notice reached chat");
    Dispatch(mode,monsterReward);
    Require(g_windowMgr.GetChatEvents().back().channel==4,"monster reward lost the broadcast channel");
    checkNotice(QStringLiteral("Collector obtained Red Potion from Poring."),ro::chat::NoticeType::None,false,0x0000ffffu);
    Dispatch(mode,npcReward);
    Require(g_windowMgr.GetChatEvents().back().channel==4,"NPC reward lost the broadcast channel");
    checkNotice(QStringLiteral("Collector obtained Red Potion from an NPC."),ro::chat::NoticeType::None,false,0x0000ffffu,"special-item-reward");
    cases.push_back(QJsonObject{{"case","selected 07FD monster and NPC broadcasts appear in the normal transcript"},{"outcome","PASS"}});

    const auto rewardEvents=g_windowMgr.GetChatEvents().size();
    Dispatch(mode,{0x0a,1,0xf5,1});
    Require(g_windowMgr.GetChatEvents().size()==rewardEvents+1,"MVP item reward did not append a notice");
    const QString mvpItem=QString::fromStdString(g_windowMgr.GetChatEvents().back().text);
    Require(mvpItem.contains(QString::fromStdString(g_ttemmgr.GetDisplayName(501,false))),
        "MVP reward did not include its item name");
    checkNotice(mvpItem,ro::chat::NoticeType::None,false,0x0000ffffu,"mvp-item");
    Dispatch(mode,{0x0b,1,0xff,0xff,0xff,0x7f});
    Require(g_windowMgr.GetChatEvents().size()==rewardEvents+2,"MVP EXP reward did not append a notice");
    const QString mvpExp=QString::fromStdString(g_windowMgr.GetChatEvents().back().text);
    Require(mvpExp.contains(QStringLiteral("2147483647")),"MVP reward truncated the EXP amount");
    checkNotice(mvpExp,ro::chat::NoticeType::None,false,0x0000ffffu,"mvp-exp");
    cases.push_back(QJsonObject{{"case","selected MVP item and EXP rewards appear in the rendered transcript"},{"outcome","PASS"}});

    struct RankingFixture {
        u8 opcode;
        const char* family;
        const char* lastName;
        u32 points;
        u32 rowColor;
    };
    const RankingFixture rankings[]={
        {0x19,"Blacksmith","Smith",31,0x00cdcdcdu},
        {0x1a,"Alchemist","Chemist",32,0x00cdffcdu},
        {0x26,"Taekwon","Runner",33,0x00cdcdffu},
        {0x38,"Killer","Unavailable",0,0x00cdcdcdu}
    };
    for (const auto& rank : rankings) {
        std::vector<u8> list(282,0);
        list[0]=rank.opcode;
        list[1]=2;
        std::memcpy(list.data()+218,rank.lastName,std::strlen(rank.lastName));
        put32(list,278,rank.points);
        const auto before=g_windowMgr.GetChatEvents().size();
        Dispatch(mode,list);
        const auto& events=g_windowMgr.GetChatEvents();
        Require(events.size()==before+12 && events[before].text.find(rank.family)!=std::string::npos,
            "ranking list did not publish its heading and ten rows");
        const auto& last=events[before+10].text;
        Require(last.find(rank.lastName)!=std::string::npos
            && last.find(std::to_string(rank.points)+" POINT")!=std::string::npos,
            "ranking list lost the last row name or points");
        checkNotice(QString::fromStdString(last),ro::chat::NoticeType::None,false,rank.rowColor);
    }
    const std::array<u8,3> gainPackets{0x1b,0x1c,0x24};
    for (size_t i=0;i<gainPackets.size();++i) {
        const auto delta=-7-static_cast<int>(i);
        std::vector<u8> gain(10,0);
        gain[0]=gainPackets[i];
        gain[1]=2;
        put32(gain,2,static_cast<u32>(delta));
        put32(gain,6,19);
        const auto before=g_windowMgr.GetChatEvents().size();
        Dispatch(mode,gain);
        const auto& events=g_windowMgr.GetChatEvents();
        Require(events.size()==before+1 && events.back().text.find("19")!=std::string::npos,
            "ranking point update lost the total");
        checkNotice(QString::number(delta),ro::chat::NoticeType::None,false,rankings[i].rowColor);
    }
    cases.push_back(QJsonObject{{"case","selected legacy rankings and fame-point notices appear in the rendered transcript"},{"outcome","PASS"}});

    std::vector<u8> pvpPoints(22,0);
    put16(pvpPoints,0,0x0210);
    put32(pvpPoints,2,g_session.m_gid);
    put32(pvpPoints,6,g_session.m_aid);
    put32(pvpPoints,10,23);
    put32(pvpPoints,14,47);
    put32(pvpPoints,18,static_cast<u32>(-7));
    Dispatch(mode,pvpPoints);
    const auto pvpText=QString::fromStdString(g_windowMgr.GetChatEvents().back().text);
    Require(pvpText.contains("23") && pvpText.contains("47") && pvpText.contains("-7"),
        "PvP points transcript lost a signed value");
    checkNotice(pvpText,ro::chat::NoticeType::None,false,0x0000ffffu,"pvp-points");

    Require(mode.m_world && !mode.m_world->m_player,"unexpected player in the inventory render fixture");
    auto& world=*mode.m_world;
    CPlayer rankedPlayer;
    rankedPlayer.m_gid=g_session.m_aid;
    rankedPlayer.m_pk_rank=11;
    const auto oldPkZone=world.m_isPKZone;
    world.m_isPKZone=1;
    world.m_player=&rankedPlayer;
    std::vector<u8> pvpRank(14,0);
    put16(pvpRank,0,0x019a);
    put32(pvpRank,2,g_session.m_aid);
    put32(pvpRank,6,10);
    put32(pvpRank,10,12);
    const auto rankNoticeStart=g_windowMgr.GetChatEvents().size();
    Dispatch(mode,pvpRank);
    put32(pvpRank,6,11);
    Dispatch(mode,pvpRank);
    world.m_player=nullptr;
    world.m_isPKZone=oldPkZone;
    const auto& rankNotices=g_windowMgr.GetChatEvents();
    Require(rankNotices.size()==rankNoticeStart+2,"PvP top ten transitions lost a notice");
    const auto entered=QString::fromStdString(rankNotices[rankNoticeStart].text);
    const auto left=QString::fromStdString(rankNotices[rankNoticeStart+1].text);
    Require(entered.contains("10") && left.contains("11"),"PvP top ten notices lost their ranks");
    checkNotice(entered,ro::chat::NoticeType::None,false,0x00ffff00u);
    checkNotice(left,ro::chat::NoticeType::None,false,0x00ffff00u);
    cases.push_back(QJsonObject{{"case","PvP points and top ten transitions appear in the rendered transcript"},{"outcome","PASS"}});

    const auto beforeManner=g_windowMgr.GetChatEvents().size();
    Dispatch(mode,{0x4a,1,0,0,0,0});
    Dispatch(mode,{0x4a,1,5,0,0,0});
    std::vector<u8> giver(27,0);
    put16(giver,0,0x014b);
    std::memcpy(giver.data()+3,"GameMaster",10);
    giver[2]=1;
    Dispatch(mode,giver);
    giver[2]=0;
    Dispatch(mode,giver);
    Require(g_windowMgr.GetChatEvents().size()==beforeManner+2,"manner notice visible branches differ");
    const auto aligned=QString::fromStdString(g_windowMgr.GetChatEvents()[beforeManner].text);
    checkNotice(aligned,ro::chat::NoticeType::None,false,0x0000ffffu);
    checkNotice(QStringLiteral("GameMaster"),ro::chat::NoticeType::None,false,0x0000ffffu);

    std::vector<u8> coloredNotice{0xc1,2,0,0,0,0,0,0,0x12,0x34,0x56,0};
    const std::string announcement="Keep the city gate clear.";
    coloredNotice.insert(coloredNotice.end(),announcement.begin(),announcement.end());
    coloredNotice.push_back(0);
    put16(coloredNotice,2,static_cast<u16>(coloredNotice.size()));
    put32(coloredNotice,4,0x40404040u);
    Dispatch(mode,coloredNotice);
    checkNotice(QString::fromStdString(announcement),ro::chat::NoticeType::None,false,0x00123456u,"colored-notice");
    cases.push_back(QJsonObject{{"case","selected manner and colored notices appear in the rendered transcript"},{"outcome","PASS"}});

    Dispatch(mode,{0xde,2,0xfe,0xff,0x2c,1});
    checkNotice(QStringLiteral("[ Camp A = -2 , Camp B = 300 ]"),ro::chat::NoticeType::None,false,
        0x00c8c8c8u,"battleground-score");
    std::vector<u8> teamChat(32,0);
    put16(teamChat,0,0x02dc);
    put32(teamChat,4,0x40404040u);
    const std::string teamMessage="Scout : Defend the north gate.";
    teamChat.insert(teamChat.end(),teamMessage.begin(),teamMessage.end());
    teamChat.push_back(0);
    put16(teamChat,2,static_cast<u16>(teamChat.size()));
    Dispatch(mode,teamChat);
    checkNotice(QString::fromStdString(teamMessage),ro::chat::NoticeType::Chat,false,0x00ff009bu);
    cases.push_back(QJsonObject{{"case","battleground scores and team messages appear in the rendered transcript"},{"outcome","PASS"}});

    const bool oldBookingPending=g_session.m_partyBookingRegistrationPending;
    const auto bookingStart=g_windowMgr.GetChatEvents().size();
    for (u8 result : {u8{0},u8{2}}) {
        g_session.m_partyBookingRegistrationPending=true;
        Dispatch(mode,{3,8,result,0});
        Require(!g_session.m_partyBookingRegistrationPending,"booking result did not settle its request");
    }
    Dispatch(mode,{3,8,0,0});
    Require(g_windowMgr.GetChatEvents().size()==bookingStart+2,"unsolicited booking reply reached the transcript");
    checkNotice(QStringLiteral("Party booking registered."),ro::chat::NoticeType::None,false,0x00ffff64u,"party-booking");
    checkNotice(QStringLiteral("A party booking is already registered."),ro::chat::NoticeType::None,false,0x00ffff64u);
    g_session.m_partyBookingRegistrationPending=oldBookingPending;
    cases.push_back(QJsonObject{{"case","selected booking success and duplicate notices appear in the rendered transcript"},{"outcome","PASS"}});

    const auto auctionNoticeStart=g_windowMgr.GetChatEvents().size();
    Dispatch(mode,{0x50,2,1});
    mode.m_auctionTransaction=CGameMode::AuctionTransaction::Bid;
    Dispatch(mode,{0x50,2,1});
    Require(mode.m_auctionSearch.awaitingReply,"accepted bid did not expect the server's own-bids page");
    mode.m_auctionSearch={};
    Dispatch(mode,{0x50,2,6});
    Dispatch(mode,{0x5d,2,2,0});
    Dispatch(mode,{0x5d,2,2,1});
    const auto& auctionNotices=g_windowMgr.GetChatEvents();
    Require(auctionNotices.size()==auctionNoticeStart+4,"auction result branches lost a notice");
    const auto registered=QString::fromStdString(auctionNotices[auctionNoticeStart].text);
    const auto bid=QString::fromStdString(auctionNotices[auctionNoticeStart+1].text);
    const auto won=QString::fromStdString(auctionNotices[auctionNoticeStart+2].text);
    const auto rejected=QString::fromStdString(auctionNotices[auctionNoticeStart+3].text);
    Require(registered!=bid && bid!=won && won.contains(QStringLiteral("won the auction")),
        "registration bid acknowledgement and auction win were indistinguishable");
    checkNotice(registered,ro::chat::NoticeType::None,false,0x00ffffffu);
    checkNotice(bid,ro::chat::NoticeType::None,false,0x00ffffffu);
    checkNotice(won,ro::chat::NoticeType::None,false,0x00ffffffu);
    checkNotice(rejected,ro::chat::NoticeType::None,false,0x00ff0000u,"auction-result");
    cases.push_back(QJsonObject{{"case","auction registration bid and stop notices appear in the rendered transcript"},{"outcome","PASS"}});

    std::vector<u8> cashList(23,0);
    put16(cashList,0,0x0287);
    put16(cashList,2,static_cast<u16>(cashList.size()));
    put32(cashList,4,120);
    put32(cashList,8,150);
    put32(cashList,12,100);
    put32(cashList,16,100);
    put16(cashList,21,501);
    Dispatch(mode,cashList);
    Require(g_windowMgr.m_itemPurchaseWnd && g_windowMgr.m_itemShopWnd,"cash catalog did not open both shop windows");
    g_windowMgr.m_itemShopWnd->Move(20,100);
    g_windowMgr.m_itemPurchaseWnd->Move(420,100);
    const auto cashBalance=[&](const QString& expected){
        sync();
        bool found=false;
        std::function<void(QQuickItem*)> visit=[&](QQuickItem* item){
            if (item->isVisible() && item->property("text").toString()==expected) found=true;
            for (auto* child : item->childItems()) visit(child);
        };
        visit(view.rootObject());
        Require(found,"cash and Kafra balances were missing from the visible Qt purchase panel");
    };
    cashBalance(QStringLiteral("Cash 120  Kafra 150"));
    const auto drawCashBalance = [&] {
        auto* purchase = g_windowMgr.m_itemPurchaseWnd;
#if RO_PLATFORM_WINDOWS
        ArgbDibSurface surface;
        Require(surface.EnsureSize(purchase->m_w, purchase->m_h), "cash balance DIB creation failed");
        std::fill_n(surface.GetPixels(), purchase->m_w * purchase->m_h, 0xff181b20u);
        SetViewportOrgEx(surface.GetDC(), -purchase->m_x, -purchase->m_y, nullptr);
        purchase->DrawNativeToHdc(surface.GetDC());
        GdiFlush();
        const QImage image(reinterpret_cast<uchar*>(surface.GetPixels()), purchase->m_w,
            purchase->m_h, purchase->m_w * 4, QImage::Format_RGB32);
        return image.copy(10, purchase->GetFooterLayout().balanceTop, purchase->m_w - 20, 16);
#else
        sync();
        return view.grabWindow().copy(purchase->m_x + 10, purchase->m_y + purchase->GetFooterLayout().balanceTop,
                                     purchase->m_w - 20, 16);
#endif
    };
    const auto initialNativeBalance = drawCashBalance();
#if RO_PLATFORM_WINDOWS
    Require(Pixels(initialNativeBalance, initialNativeBalance.rect(), qRgb(28, 60, 98)) > 10,
        "cash purchase window did not paint its balances in the native draw path");
#endif
    Require(g_session.AdjustNpcShopDealBySourceRow(0,2),"cash quote could not select the visible item");
    Require(mode.SendMsg(CGameMode::GameMsg_RequestShopBuyList, 0, 0, 0),
        "cash purchase did not open the split input");
    auto* splitInput = g_windowMgr.m_npcInputWnd;
    Require(splitInput && splitInput->IsGameNumberPromptFor(CGameMode::GameMsg_ConfirmCashShopContribution),
        "cash purchase did not use the numeric points prompt");
    splitInput->GetEditCtrl()->SetText("149");
    splitInput->HandleKeyDown(VK_RETURN);
    auto* split = g_windowMgr.m_roomMessageBox;
    const std::string splitAmounts = "100 cash points and 100 Kafra points?";
    Require(split && split->GetText().find(splitAmounts) != std::string::npos && split->HasCancel(),
        "cash confirmation did not show the rounded payment split");
    adapter.syncChat();
    Frames(app, view);
    auto* splitText = Find(view.rootObject(), "sourceRoomValidationText");
    Require(splitText && splitText->isVisible()
        && splitText->property("text").toString().contains(QString::fromStdString(splitAmounts))
        && splitText->property("contentHeight").toReal() <= splitText->height(),
        "Qt cash split confirmation lost or clipped the payment amounts");
#if RO_PLATFORM_WINDOWS
    ArgbDibSurface splitSurface;
    Require(splitSurface.EnsureSize(view.width(), view.height()), "cash confirmation DIB creation failed");
    std::fill_n(splitSurface.GetPixels(), view.width() * view.height(), 0xff181b20u);
    split->DrawToHdc(splitSurface.GetDC());
        GdiFlush();
    const QImage nativeSplit(reinterpret_cast<uchar*>(splitSurface.GetPixels()), view.width(),
        view.height(), view.width() * 4, QImage::Format_RGB32);
    Require(Pixels(nativeSplit, {split->m_x + 8, split->m_y + 22, split->m_w - 16, split->GetMessageBodyHeight()},
        qRgb(0, 0, 0)) > 20, "native cash split confirmation did not paint the message body");
#endif
    split->Dismiss(false);
    Require(!g_session.m_cashShopPending && g_session.m_shopDealRows.size() == 1,
        "canceling the rendered split consumed the active deal");
    const auto cashReply=[&](u32 cash,u32 kafra,u16 result){
        g_session.m_cashShopPending=true;
        g_session.m_cashShopPendingQuote=g_session.m_cashShopQuote;
        std::vector<u8> packet(12,0);
        put16(packet,0,0x0289);
        put32(packet,2,cash);
        put32(packet,6,kafra);
        put16(packet,10,result);
        const auto before=g_windowMgr.GetChatEvents().size();
        Dispatch(mode,packet);
        Require(!g_session.m_cashShopPending && g_windowMgr.GetChatEvents().size()==before+1,
            "cash result did not settle its request and publish the notice");
        return QString::fromStdString(g_windowMgr.GetChatEvents().back().text);
    };
    const auto cashRefusal=cashReply(110,130,6);
    cashBalance(QStringLiteral("Cash 110  Kafra 130"));
    const auto refusedNativeBalance = drawCashBalance();
    Require(refusedNativeBalance != initialNativeBalance,
        "native cash balance did not repaint after a refusal");
    checkNotice(cashRefusal,ro::chat::NoticeType::None,false,0x00ff0000u);
    Require(g_session.AdjustNpcShopDealBySourceRow(0, 1), "cash fixture could not raise the quote above its balances");
    Require(!mode.SendMsg(CGameMode::GameMsg_RequestShopBuyList, 0, 0, 0)
        && !g_windowMgr.m_modalWindow && !g_session.m_cashShopPending
        && g_session.m_shopDealTotal == 300,
        "unaffordable quote opened a split prompt or changed the deal");
    const auto cashSuccess=cashReply(10,30,0);
    cashBalance(QStringLiteral("Cash 10  Kafra 30"));
    Require(drawCashBalance() != refusedNativeBalance, "native cash balance did not repaint after success");
    checkNotice(cashSuccess,ro::chat::NoticeType::None,false,0x0000ffffu,"cash-shop-result");

    g_session.m_cashShopPending = true;
    g_session.m_cashShopPendingQuote = g_session.m_cashShopQuote;
    auto replacementCatalog = cashList;
    put32(replacementCatalog, 4, 321);
    put32(replacementCatalog, 8, 654);
    put16(replacementCatalog, 21, 502);
    Dispatch(mode, replacementCatalog);
    Require(g_session.m_shopRows.size() == 1 && g_session.m_shopRows.front().itemInfo.GetItemId() == 502
        && g_session.m_shopDealRows.empty(), "replacement cash catalog did not replace the quote and deal");
    cashBalance(QStringLiteral("Cash 321  Kafra 654"));
    const auto replacementNativeBalance = drawCashBalance();
    auto lateResult = std::vector<u8>(12);
    put16(lateResult, 0, 0x0289);
    put32(lateResult, 2, 1);
    put32(lateResult, 6, 2);
    Dispatch(mode, lateResult);
    cashBalance(QStringLiteral("Cash 321  Kafra 654"));
    Require(!g_session.m_cashShopPending && drawCashBalance() == replacementNativeBalance,
        "late cash result changed the replacement catalog balances");
    g_windowMgr.CloseNpcShopWindows();
    g_session.ClearNpcShopState();
    cases.push_back(QJsonObject{{"case","cash balances and rounded split appear in native and Qt windows"},{"outcome","PASS"}});

    Require(!g_windowMgr.m_auctionWnd && !mode.m_auctionSearch.open,"auction render fixture was already open");
    Dispatch(mode,{0x5f,2,0,0,0,0});
    auto* auction=g_windowMgr.m_auctionWnd;
    Require(auction && auction->m_show && mode.m_auctionSearch.open,"selected auction open did not show the native window");
    auction->Move(20,100);
    Dispatch(mode,{0x5f,2,0,0,0,0});
    Require(g_windowMgr.m_auctionWnd==auction,"duplicate auction open replaced its window");
    const auto drawAuction=[&] {
        sync();
        auto* panel = Find(view.rootObject(), "auctionWindow");
        Require(panel && panel->isVisible() && panel->width() == auction->m_w && panel->height() == auction->m_h,
            "gameplay auction view did not cover the visible window");
        const auto bounds = panel->mapRectToScene(panel->boundingRect()).toAlignedRect();
        return view.grabWindow().copy(bounds).scaled(auction->m_w, auction->m_h);
    };
    // Compare the rendered regions without assuming a specific theme or font antialiasing.
    const auto changedPixels = [](const QImage& current, QRect area, const QImage& previous) {
        Require(current.rect().contains(area) && previous.rect().contains(area), "auction capture clipped");
        int count = 0;
        for (int y = area.top(); y <= area.bottom(); ++y)
            for (int x = area.left(); x <= area.right(); ++x)
                if (current.pixel(x,y) != previous.pixel(x,y)) ++count;
        return count;
    };
    const auto blankAuction=drawAuction();
    const auto focusAuctionEdit=[&](int x) {
        g_windowMgr.OnLBtnDown(auction->m_x+x,auction->m_y+60);
        g_windowMgr.OnLBtnUp(auction->m_x+x,auction->m_y+60);
        auto* edit=dynamic_cast<UIEditCtrl*>(g_windowMgr.m_editWindow);
        Require(edit && edit->m_parent==auction,"auction field did not receive native input focus");
        return edit;
    };
    auto* queryEdit=focusAuctionEdit(65);
    g_windowMgr.OnChar('K');
    Require(std::string_view(queryEdit->GetText())=="K","auction query lost typed input");
    const auto typedAuction=drawAuction();
    Require(changedPixels(typedAuction,{58,54,30,16},blankAuction)>4,
        "auction query did not paint its typed text through the Qt overlay");
    std::vector<u8> auctionPage(95,0);
    put16(auctionPage,0,0x0252);
    put16(auctionPage,2,static_cast<u16>(auctionPage.size()));
    put32(auctionPage,4,3);
    put32(auctionPage,8,1);
    put32(auctionPage,12,42);
    std::memcpy(auctionPage.data()+16,"Gatekeeper",10);
    put16(auctionPage,40,1201);
    put16(auctionPage,46,1);
    auctionPage[48]=1;
    put32(auctionPage,59,123456);
    put32(auctionPage,63,256789);

    const QRect auctionStatus(13,239,454,20);
    mode.m_auctionSearch.awaitingReply = true;
    mode.m_auctionSearch.sentAt = GetTickCount();
    auction->OnProcess();
    const auto waitingAuction = drawAuction();
    Require(changedPixels(waitingAuction,auctionStatus,blankAuction)>8,
        "Qt auction window did not paint the pending search status");

    mode.m_auctionSearch.sentAt = GetTickCount() - 15000;
    auction->OnProcess();
    const auto overdueAuction = drawAuction();
    Require(changedPixels(overdueAuction,auctionStatus,waitingAuction)>8,
        "Qt auction window did not replace the pending status when the search became overdue");
    Require(overdueAuction.save(output+"/inventory-mutation-auction-overdue.qml.png"),
        "Qt auction overdue status save failed");
    ++frames;

    Dispatch(mode,auctionPage);
    Require(mode.m_auctionSearch.rows.size()==1,"auction window did not receive its search page");
    auction->OnProcess();
    const auto filledAuction=drawAuction();
    Require(changedPixels(filledAuction,auctionStatus,overdueAuction)>8,
        "Qt auction window retained the overdue status after the reply");
    Require(changedPixels(filledAuction,{198,101,114,20},blankAuction)>8
        && changedPixels(filledAuction,{314,101,152,20},blankAuction)>8,
        "Qt auction row did not paint the seller and prices");
    Require(filledAuction.save(output+"/inventory-mutation-auction-list.qml.png"),"Qt auction list save failed");
    ++frames;

    mode.m_auctionSearch.awaitingReply = true;
    mode.m_auctionSearch.sentAt = GetTickCount() - 15000;
    auction->OnProcess();
    auction->OnLBtnDown(auction->m_x+259, auction->m_y+62);
    auction->OnLBtnUp(auction->m_x+259, auction->m_y+62);
    Require(mode.m_auctionSearch.awaitingReply, "repeat Find displaced the pending auction search");
    Dispatch(mode, auctionPage);
    auction->OnProcess();
    Require(drawAuction().copy(auctionStatus) == filledAuction.copy(auctionStatus),
        "repeat Find left a stale error after the late auction page settled");

    g_session.ClearInventoryItems();
    ITEM_INFO auctionItem{};
    auctionItem.m_itemIndex=42;
    auctionItem.SetItemId(1201);
    auctionItem.m_itemType=5;
    auctionItem.m_num=2;
    auctionItem.m_isIdentified=1;
    g_session.SetInventoryItem(auctionItem);
    auction->OnLBtnDown(auction->m_x+260,auction->m_y+35);
    auction->OnLBtnUp(auction->m_x+260,auction->m_y+35);
    auto* startingPrice=focusAuctionEdit(72);
    for (const char digit : std::string_view("15000000")) g_windowMgr.OnChar(digit);
    auto* buyNow=focusAuctionEdit(248);
    for (const char digit : std::string_view("26000000")) g_windowMgr.OnChar(digit);
    Require(startingPrice!=queryEdit && startingPrice!=buyNow && std::string_view(queryEdit->GetText())=="K"
        && std::string_view(startingPrice->GetText())=="15000000" && std::string_view(buyNow->GetText())=="26000000",
        "auction registration edited the browse query or failed to keep separate prices");
    const auto readyToStage=drawAuction();
    mode.m_auctionStaging.pendingIndex=42;
    mode.m_auctionStaging.pendingItemId=1201;
    Dispatch(mode,{0x56,2,40,0,1});
    const auto* refused=g_session.GetInventoryItemByIndex(42);
    Require(!mode.m_auctionStaging.pendingIndex && refused && refused->m_num==2,
        "auction stage refusal changed inventory or left the request active");
    mode.m_auctionStaging.pendingIndex=42;
    mode.m_auctionStaging.pendingItemId=1201;
    Dispatch(mode,{0x56,2,42,0,0});
    const auto* reserved=g_session.GetInventoryItemByIndex(42);
    Require(reserved && reserved->m_num==1 && mode.m_auctionStaging.stagedIndex==42,
        "auction stage success did not reserve exactly one unit");
    const auto stagedAuction=drawAuction();
    Require(changedPixels(stagedAuction,{8,232,464,23},readyToStage)>8,
        "Qt auction window did not paint the staged item status");
    Require(PixelsNear(stagedAuction,{390,54,32,16},0xff25313cu)>5,
        "auction registration did not paint its default hours");
    Require(stagedAuction.save(output+"/inventory-mutation-auction-staged.qml.png"),"Qt auction stage save failed");
    ++frames;
    Require(std::string_view(focusAuctionEdit(396)->GetText())=="24","auction hours lost their default");

    // The stream replay captures the outgoing commands. Start from the
    // corresponding pending states and drive the real receive handlers.
    mode.m_auctionTransaction=CGameMode::AuctionTransaction::Register;
    Dispatch(mode,{0x50,2,1});
    Require(mode.m_auctionStaging.stagedIndex==0,"accepted registration did not settle the first unit");
    g_windowMgr.ShowItemInfoWindow(*reserved,500,250,ItemInfoSource::Inventory,ItemInfoAction::ForceUpdate);
    sync();
    UIItemInfoWnd::DisplayData auctionDetail;
    Require(uiState->itemInfoVisible() && g_windowMgr.m_itemInfoWnd->GetDisplayDataForQt(&auctionDetail)
        && auctionDetail.itemId==1201,"auction fixture did not open the remaining inventory unit");
    mode.m_auctionStaging.pendingIndex=42;
    mode.m_auctionStaging.pendingItemId=1201;
    Dispatch(mode,{0x56,2,42,0,0});
    Require(!g_session.GetInventoryItemByIndex(42) && mode.m_auctionStaging.stagedIndex==42,
        "auction stage acceptance did not reserve the last unit");
    mode.m_auctionTransaction=CGameMode::AuctionTransaction::Register;
    Dispatch(mode,{0x50,2,4});
    std::vector<u8> auctionRefund{0xd4,2,42,0,1,0,0xb1,4,1,0,0,0,0,0,0,0,0,0,0,2,0,5};
    auctionRefund.resize(29);
    Dispatch(mode,auctionRefund);
    sync();
    const auto* refunded=g_session.GetInventoryItemByIndex(42);
    Require(refunded && refunded->GetItemId()==1201 && refunded->m_num==1
        && !g_windowMgr.m_itemInfoWnd->HasItem() && !uiState->itemInfoVisible(),
        "same-slot auction refund revived the detail of the reserved unit");
    g_windowMgr.ShowItemInfoWindow(*refunded,500,250,ItemInfoSource::Inventory,ItemInfoAction::ForceUpdate);
    sync();
    Require(uiState->itemInfoVisible() && g_windowMgr.m_itemInfoWnd->GetDisplayDataForQt(&auctionDetail)
        && auctionDetail.itemId==1201,"refunded auction unit could not open a fresh detail");
    g_windowMgr.m_itemInfoWnd->SetShow(0);
    cases.push_back(QJsonObject{{"case","auction staging retires detail before same-slot registration refund"},{"outcome","PASS"}});

    Dispatch(mode,{0x5f,2,1,0,0,0});
    Dispatch(mode,auctionPage);
    Require(!g_windowMgr.m_auctionWnd && !g_windowMgr.m_editWindow && !mode.m_auctionSearch.open
        && mode.m_auctionSearch.rows.empty(),"auction close retained input focus or accepted a late page");
    mode.m_auctionStaging={};
    cases.push_back(QJsonObject{{"case","auction window paints received list and stage state and closes cleanly"},{"outcome","PASS"}});

    QFile result(output+"/inventory-mutation-render-results.json");Require(result.open(QIODevice::WriteOnly),"open inventory mutation render result failed");
    result.write(QJsonDocument(QJsonObject{{"cases",cases},{"generated_frames",frames},{"qml_checks","PASS"},{"errors",0},{"outcome","PASS"}}).toJson(QJsonDocument::Indented));
}
