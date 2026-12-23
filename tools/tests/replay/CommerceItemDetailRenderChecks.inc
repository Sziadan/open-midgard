#include "ui/UIBasicInfoWnd.h"

static void CheckItemDescriptionRows()
{
    ITEM_INFO cat{};
    cat.m_itemName = "5058";
    cat.m_isIdentified = 1;
    cat.m_itemType = 4;
    UIItemInfoWnd detail;
    detail.SetItemInfo(cat, 0, 0, ItemInfoSource::Snapshot);
    UIItemInfoWnd::DisplayData display;
    Require(detail.GetDisplayDataForQt(&display)
        && display.description == "MDEF +15\n\nClass: ^777777Headgear^000000\nDefense: ^7777771^000000\n"
            "Location: ^777777Upper^000000\nWeight: ^77777750^000000",
        "Drooping Cat description lost source breaks, colors or item viewer wrapping");
}

static void CheckLegacyEquipmentVariants(const ITEM_INFO& weapon)
{
    ITEM_INFO armor{}, ears{};
    armor.m_itemName = "2371";
    armor.m_wearLocation = 0x10;
    ears.m_itemName = "5328";
    ears.m_wearLocation = 0x200;
    armor.m_itemType = ears.m_itemType = 4;
    armor.m_isIdentified = ears.m_isIdentified = 1;
    const auto assigned = UIEquipWnd::AssignSlots({&weapon, &armor, &ears});
    Require(assigned[4] == &ears && assigned[5] == &armor && assigned[6] == assigned[9]
        && ears.GetItemId() == 5328 && ears.GetItemName(true) == "Evil Wing Ears"
        && ears.GetResourceName() == "ears_icon" && armor.GetItemId() == 2371
        && armor.GetItemName(true) == "Pantie [1]" && armor.GetResourceName() == "armor_icon",
        "legacy tables failed to resolve equipped variants alongside a two-handed weapon");
}

void CheckCommerceItemDetails(QGuiApplication& app,QQuickView& view,QtUiState* uiState,CGameMode& mode,
    QtUiStateAdapter& adapter,const QString& output)
{
    using namespace ro::commerce;
    struct ScaleRestore { int value=GetConfiguredUiScalePercent();~ScaleRestore(){SetRuntimeUiScalePercent(value);} } scaleRestore;
    struct AidRestore { u32 value=g_session.m_aid; ~AidRestore(){g_session.m_aid=value;} } aidRestore;
    g_session.m_aid=0x12345679;
    SetRuntimeUiScalePercent(100);
    Require(QDir().mkpath(output),"create commerce detail output directory failed");
    if(g_windowMgr.m_itemWnd)g_windowMgr.m_itemWnd->SetShow(1);
    QJsonArray cases;
    int frames=0;
    const auto sync=[&] {
        Require(adapter.syncGameplay(mode,RenderBackendType::LegacyDirect3D7,
            RenderBackendType::LegacyDirect3D7,Width-1,Height-1),"commerce detail gameplay sync failed");
        Frames(app,view);
    };
    const auto hideNormalTranscript = [&] {
        g_windowMgr.EnsureChatWindowVisible();
        auto* chat = g_windowMgr.m_chatWnd;
        Require(chat, "commerce fixture could not open chat");
        chat->SetState(7);
        chat->Resize(620,180);
        chat->Move(20,Height-188);
        chat->SelectSourceTab(0);
        chat->SetShow(0);
    };
    const auto requireVisibleNotice = [&](const QString& expected, u32 rgb) {
        const auto transcript = uiState->chatWindowLines();
        for (qsizetype i=0;i<transcript.size();++i) {
            if (transcript[i].toMap().value("text").toString()!=expected) continue;
            const auto* row = Find(view.rootObject(), QStringLiteral("sourceChatRow%1").arg(i));
            if (row && row->isVisible() && row->property("text").toString()==expected
                && (row->property("color").value<QColor>().rgb()&0x00ffffffu)==rgb) return;
        }
        Require(false, "commerce result did not reach the visible normal transcript");
    };
    const auto hideDetail=[&] {
        if(g_windowMgr.m_itemInfoWnd)g_windowMgr.m_itemInfoWnd->SetShow(0);
        sync();
    };
    const auto write16=[](std::vector<u8>& p,int at,u32 v){p[at]=u8(v);p[at+1]=u8(v>>8);};
    const auto write32=[](std::vector<u8>& p,int at,u32 v){for(int k=0;k<4;++k)p[at+k]=u8(v>>(8*k));};
    const auto offerPacket=[&](u16 opcode,u16 id,u16 index,u32 amount,bool identified) {
        std::vector<u8> p(30);write16(p,0,opcode);write16(p,2,u32(p.size()));
        write32(p,4,opcode==0x136 ? g_session.m_aid : 0x12345678);
        write32(p,8,900); // unit price
        if(opcode==0x136){write16(p,12,index);write16(p,14,amount);}
        else {write16(p,12,amount);write16(p,14,index);}
        p[16]=5;write16(p,17,id);p[19]=identified?1:0;p[20]=0;p[21]=3;
        return p;
    };
    const auto rightClick=[&](const QString& objectName,u32 expectedId,bool identified,const char* caseName) {
        hideDetail();sync();
        QQuickItem* target=Find(view.rootObject(),objectName);
        if(!target || !target->isVisible())std::cerr<<"commerce detail target "<<objectName.toStdString()<<'\n';
        Require(target && target->isVisible(),"commerce detail QML target missing or hidden");
        const QVariantMap rendered=target->property("item").toMap();
        Require(rendered.value("id").toUInt()==expectedId,"commerce detail row has unexpected source ID");
        const QPointF p=target->mapToScene(QPointF(target->width()/2,target->height()/2));
        Mouse(app,view,p);
        QMouseEvent press(QEvent::MouseButtonPress,p,view.mapToGlobal(p.toPoint()),Qt::RightButton,Qt::RightButton,Qt::NoModifier);
        QMouseEvent release(QEvent::MouseButtonRelease,p,view.mapToGlobal(p.toPoint()),Qt::RightButton,Qt::NoButton,Qt::NoModifier);
        QCoreApplication::sendEvent(&view,&press);QCoreApplication::sendEvent(&view,&release);Frames(app,view);sync();
        auto* detail=g_windowMgr.m_itemInfoWnd;
        Require(detail && detail->HasItem() && uiState->itemInfoVisible(),"actual QML right-click did not open item detail");
        UIItemInfoWnd::DisplayData data;
        Require(detail->GetDisplayDataForQt(&data),"commerce item detail data missing");
        Require(data.itemId==expectedId && data.identified==identified,"commerce detail ID/identified state differs from clicked row");
        const QString expectedName=rendered.value("name").toString();
        Require(!expectedName.isEmpty() && QString::fromUtf8(data.name.c_str())==expectedName,
            "commerce detail name differs from clicked row");
        detail->Move(450,70);sync();
        auto* label=Find(view.rootObject(),"itemInfoName");
        Require(label && label->isVisible() && label->property("text").toString()==expectedName,
            "actual Qt detail label differs from clicked row");
        Require(qAbs(label->mapToScene(QPointF()).x()-(450+90)*GetConfiguredUiScaleFactor())<2,
            "commerce snapshot popup lost native coordinate scaling");
        const QString suffix=QString::fromLatin1(caseName);
        const auto qt=view.grabWindow().convertToFormat(QImage::Format_RGB32);
        const auto rect=label->mapRectToScene(label->boundingRect()).toAlignedRect().intersected(qt.rect());
        Require(PixelsNear(qt,rect,identified?0xff25313cu:0xff526885u)>5,"actual Qt detail name paint was obscured");
        Require(qt.save(output+"/commerce-detail-"+suffix+"-qt.png"),"save commerce detail Qt frame failed");
#if RO_PLATFORM_WINDOWS
        ArgbDibSurface surface;Require(surface.EnsureSize(Width,Height),"commerce detail native surface failed");
        std::fill_n(surface.GetPixels(),Width*Height,0xff181b20u);detail->DrawNativeToHdc(surface.GetDC());
        const QImage native=QImage(reinterpret_cast<uchar*>(surface.GetPixels()),Width,Height,Width*4,QImage::Format_RGB32).copy();
        Require(native.save(output+"/commerce-detail-"+suffix+"-native.png"),"save commerce detail native frame failed");
#endif
        frames+=2;cases.push_back(QJsonObject{{"case",caseName},{"id",int(expectedId)},
            {"identified",identified},{"name",expectedName},{"outcome","PASS"}});
    };
    const auto noOpen=[&](const QVariantMap& args,const char* label) {
        hideDetail();
        uiState->commerceAction(QStringLiteral("describe"),args);sync();
        Require(!uiState->itemInfoVisible() ,label);
        cases.push_back(QJsonObject{{"case",label},{"outcome","PASS"}});
    };
    const auto hidePanels=[&] {
        state.cart.visible=state.vending.visible=state.trade.visible=state.shop.visible=state.mail.visible=state.equipment.visible=false;
    };
    struct CartReplayConnection final : CRagConnection {
        bool Queue(const std::vector<u8>& frame) {
            return m_recvQueue.Push(reinterpret_cast<const char*>(frame.data()), int(frame.size()));
        }
        int BufferedBytes() const { return m_recvQueue.GetSize(); }
    } cartConnection;
    const auto receiveCart = [&](const std::vector<u8>& frame) {
        Require(cartConnection.Queue(frame), "could not queue cart snapshot");
        auto& router = GetProductionGameModePacketRouter();
        const auto result = ProcessGameModePacketLoop(mode, cartConnection, router, 1);
        Require(result.packetsProcessed == 1 && result.packetsDispatched == 1 && cartConnection.BufferedBytes() == 0,
            "cart snapshot did not reach the production packet loop");
    };

    Reset();SelectInventoryFixtureTab(1);g_session.ClearInventoryItems();state.cartItems.clear();g_session.OpenStorage(1,600);
    hidePanels();
    // Deliberate same-index collision: inventory is Knife; cart is Dagger.
    Dispatch(mode,Equipment(0xd0,true,0));
    auto cartEquipment=Equipment(0xd2,false,0);
    cartEquipment[6]=0xb2;
    receiveCart(cartEquipment);
    const ITEM_INFO cartItem=state.cartItems.at(3);
    state.cart.visible=true;
    sync();
    rightClick("commerceTile_inventory_3",1201,true,"inventory");
    rightClick("commerceTile_cart_3",1202,false,"cart-collision");

    // Literal selected equipment/normal snapshot fields, followed by both empty categories.
    cartEquipment[9]=1;
    write16(cartEquipment,12,2);
    cartEquipment[14]=1;
    cartEquipment[15]=7;
    write16(cartEquipment,16,4001);
    write32(cartEquipment,24,1893456000);
    write16(cartEquipment,28,2);
    receiveCart(cartEquipment);
    std::vector<u8> cartNormal{0xe9,2,26,0, 101,0,0xf5,1,0,1,3,0,0,0,
        0,0,0,0,0,0,0,0,0,0,0,0};
    write32(cartNormal,22,1893456000);
    receiveCart(cartNormal);
    sync();
    const auto* equippedTile=Find(view.rootObject(),"commerceTile_cart_3");
    Require(equippedTile && equippedTile->property("item").toMap().value("equipped").toBool()
        && equippedTile->property("item").toMap().value("nameColor").toString()=="#ffffff00",
        "Qt cart did not project the equipment wear and bind fields");
    rightClick("commerceTile_cart_3",1202,true,"cart-equip-snapshot");
    ITEM_INFO expectedEquipment{};
    expectedEquipment.SetItemId(1202);
    expectedEquipment.m_refiningLevel=7;
    expectedEquipment.m_slot[0]=4001;
    UIItemInfoWnd::DisplayData equipDetail;
    Require(g_windowMgr.m_itemInfoWnd->MatchesSelection(expectedEquipment)
        && g_windowMgr.m_itemInfoWnd->GetDisplayDataForQt(&equipDetail)
        && std::find(equipDetail.detailLines.begin(),equipDetail.detailLines.end(),"Condition: Damaged")!=equipDetail.detailLines.end(),
        "cart snapshot detail lost refine, card or damage");

    auto refreshedEquipment = cartEquipment;
    write16(refreshedEquipment,12,0);
    refreshedEquipment[14]=0;
    refreshedEquipment[15]=8;
    write16(refreshedEquipment,28,0);
    const auto secondEquipment = Equipment(0xd2,true,0);
    refreshedEquipment.insert(refreshedEquipment.end(),secondEquipment.begin()+4,secondEquipment.end());
    write16(refreshedEquipment,2,u32(refreshedEquipment.size()));
    write16(refreshedEquipment,30,2); // Receive index 3 before index 2.
    receiveCart(refreshedEquipment);
    sync();
    expectedEquipment.m_refiningLevel=8;
    const auto* firstTile=Find(view.rootObject(),"commerceTile_cart_2");
    const auto* refreshedTile=Find(view.rootObject(),"commerceTile_cart_3");
    Require(firstTile && firstTile->isVisible() && refreshedTile && refreshedTile->isVisible()
        && firstTile->mapToScene(QPointF()).x()<refreshedTile->mapToScene(QPointF()).x()
        && !refreshedTile->property("item").toMap().value("equipped").toBool()
        && refreshedTile->property("item").toMap().value("nameColor").toString()!="#ffffff00"
        && Find(view.rootObject(),"commerceTile_cart_101"),
        "equipment refresh lost visual order, wear, bind or the normal category");
    Require(uiState->itemInfoVisible() && g_windowMgr.m_itemInfoWnd->MatchesSelection(expectedEquipment)
        && g_windowMgr.m_itemInfoWnd->GetDisplayDataForQt(&equipDetail)
        && std::find(equipDetail.detailLines.begin(),equipDetail.detailLines.end(),"Condition: Damaged")==equipDetail.detailLines.end(),
        "open cart detail did not refresh for the same equipment index and ID");
    auto malformedEquipment = refreshedEquipment;
    malformedEquipment[15]=2;
    malformedEquipment.pop_back();
    write16(malformedEquipment,2,u32(malformedEquipment.size()));
    receiveCart(malformedEquipment);
    sync();
    Require(Find(view.rootObject(),"commerceTile_cart_2") && Find(view.rootObject(),"commerceTile_cart_3")
        && uiState->itemInfoVisible() && g_windowMgr.m_itemInfoWnd->MatchesSelection(expectedEquipment),
        "malformed equipment refresh changed an open cart or item detail");
    rightClick("commerceTile_cart_101",501,true,"cart-normal-snapshot");
    const auto* stackLabel=Find(view.rootObject(),"commerceStackLabel_cart_101");
    const auto* expiryLabel=Find(view.rootObject(),"itemInfoDescription");
    Require(stackLabel && stackLabel->isVisible() && stackLabel->property("text").toString()=="3"
        && expiryLabel && expiryLabel->isVisible() && expiryLabel->property("text").toString().contains("Expiration Date:"),
        "rendered normal cart snapshot lost its stack count or expiry");
    receiveCart({0xd2,2,4,0});sync();
    Require(!Find(view.rootObject(),"commerceTile_cart_2") && !Find(view.rootObject(),"commerceTile_cart_3")
        && Find(view.rootObject(),"commerceTile_cart_101")
        && uiState->itemInfoVisible(),"empty equipment category removed normal cart detail");
    receiveCart({0xe9,2,4,0});sync();
    const auto* inventoryItem=g_session.GetInventoryItemByIndex(3);
    Require(!Find(view.rootObject(),"commerceTile_cart_101") && !uiState->itemInfoVisible()
        && inventoryItem && inventoryItem->GetItemId()==1201,"empty normal category retained cart detail or changed inventory");
    cases.push_back(QJsonObject{{"case","cart-snapshot-receive-refresh"},{"outcome","PASS"}});

    const auto expectCartFooter = [&](const QString& text) {
        sync();
        const auto* footer = Find(view.rootObject(),"commerceFooter_cart");
        Require(footer && footer->isVisible() && footer->property("text").toString() == text,
            "the open Qt cart did not display the server's slot and weight counters");
    };
    receiveCart(cartNormal);
    std::vector<u8> cartStatus{0x21,1,1,0,100,0,0,0,0,0,0,0,0,0};
    write32(cartStatus,6,429);
    write32(cartStatus,10,80009);
    receiveCart(cartStatus);
    expectCartFooter(QStringLiteral("1 / 100 slots · Weight 42 / 8000"));
    auto* overlay = Find(view.rootObject(), "commerceOverlay");
    auto* stackOption = Find(view.rootObject(), "cartWholeStack");
    Require(stackOption && stackOption->isVisible(), "cart whole stack checkbox missing");
    const bool wasChecked = stackOption->property("checked").toBool();
    for (bool expected : {!wasChecked, wasChecked}) {
        uiState->commerceAction("toggleWholeStack", {});
        sync();
        Require(stackOption->property("checked").toBool() == expected, "cart whole stack toggle failed");
    }
    auto* quantityDialog = Find(view.rootObject(), "commerceQuantityDialog");
    Require(overlay && quantityDialog && QMetaObject::invokeMethod(overlay, "transfer", Qt::DirectConnection,
        Q_ARG(QVariant, QVariant("cart")), Q_ARG(QVariant, QVariant("inventory")),
        Q_ARG(QVariant, QVariant(QVariantMap{{"index", 101}, {"id", 501}, {"count", 3}, {"name", "Red Potion"}}))),
        "could not open the cart quantity dialog through the QML transfer entry point");
    sync();
    Require(quantityDialog->isVisible(), "the cart quantity dialog did not open");
    receiveCart({0x25,1,101,0,1,0,0,0});
    Require(state.cartItems.at(101).m_num == 2,"cart delta did not update the open stack");
    expectCartFooter(QStringLiteral("1 / 100 slots · Weight 42 / 8000"));
    Require(quantityDialog->isVisible(), "a partial cart removal retired the surviving stack's quantity dialog");
    write32(cartStatus,6,319);
    receiveCart(cartStatus);
    Require(state.cartWeight == 319 && state.cartMaxWeight == 80009,
        "display conversion changed the raw cart weights");
    expectCartFooter(QStringLiteral("1 / 100 slots · Weight 31 / 8000"));
    receiveCart({0x25,1,101,0,2,0,0,0});
    Require(!state.cartItems.count(101),"cart delta did not remove the last stack");
    receiveCart(cartNormal);
    sync();
    Require(!quantityDialog->isVisible(), "same-ID cart reuse retained the previous stack's quantity dialog");
    receiveCart({0x25,1,101,0,3,0,0,0});
    expectCartFooter(QStringLiteral("1 / 100 slots · Weight 31 / 8000"));
    write16(cartStatus,2,0);
    write32(cartStatus,6,0);
    receiveCart(cartStatus);
    expectCartFooter(QStringLiteral("0 / 100 slots · Weight 0 / 8000"));
    Require(!Find(view.rootObject(),"commerceTile_cart_101"),
        "the open Qt cart retained the removed stack");
    cases.push_back(QJsonObject{{"case","cart-authoritative-counter-display"},{"outcome","PASS"}});

    // Literal server snapshots exercise both offer layouts and their itemIndex identity.
    hidePanels();Dispatch(mode,offerPacket(0x136,1202,91,2,true));
    state.vending.visible=true;state.cart.visible=false;sync();
    rightClick("commerceTile_vending_91",1202,true,"vending");
    hidePanels();state.requestedSellerId=0x12345678;Dispatch(mode,offerPacket(0x133,1201,91,4,false));sync();
    rightClick("commerceDetail_shop_91",1201,false,"shop");
    SetRuntimeUiScalePercent(125);rightClick("commerceDetail_shop_91",1201,false,"scaled-shop");
    SetRuntimeUiScalePercent(100);

    // 00E7 opens the real trade panel; 00E9 rows have no item index, so row ordinals select distinct snapshots.
    hidePanels();state.tradeWaiting=true;Dispatch(mode,{0xe7,0,3});Dispatch(mode,{0xe9,0,2,0,0,0,0xb2,4,1,0,2,0,0,0,0,0,0,0,0});
    Dispatch(mode,{0xe9,0,1,0,0,0,0xb1,4,0,0,1,0,0,0,0,0,0,0,0});
    Offer local;local.item.m_itemIndex=291;local.item.SetItemId(1201);local.item.m_itemType=5;local.item.m_isIdentified=1;local.amount=1;
    state.localOffer.push_back(local);state.trade.visible=true;state.tradeActive=true;sync();
    rightClick("commerceDetail_trade-local_291",1201,true,"trade-local");
    rightClick("commerceDetail_trade-remote_0",1202,true,"trade-remote-row0");
    rightClick("commerceDetail_trade-remote_1",1201,false,"trade-remote-row1");

    // The send path is covered by the stream replay. Start at its pending offer state.
    hidePanels();
    SelectInventoryFixtureTab(0);
    std::vector<u8> tradePickup{0xd4,2,97,0,3,0,0xf5,1,1};
    tradePickup.resize(29);
    Dispatch(mode,tradePickup);
    const auto reserveTradeStock = [&](u32 amount) {
        const auto* stock = g_session.GetInventoryItemByIndex(97);
        Require(stock && stock->GetItemId()==501,"trade detail fixture lost its inventory row");
        state.pendingTrade = {*stock,amount};
        state.tradeAddPending = true;
        Dispatch(mode,{0xea,0,97,0,0});
    };
    rightClick("commerceTile_inventory_97",501,true,"inventory-before-trade-reservation");
    reserveTradeStock(1);
    sync();
    UIItemInfoWnd::DisplayData reservedDetail;
    Require(uiState->itemInfoVisible() && g_windowMgr.m_itemInfoWnd->GetDisplayDataForQt(&reservedDetail)
        && std::find(reservedDetail.detailLines.begin(),reservedDetail.detailLines.end(),"Quantity: 2") != reservedDetail.detailLines.end(),
        "partial trade reservation did not refresh the open detail");
    reserveTradeStock(2);
    Require(!g_session.GetInventoryItemByIndex(97),"trade reservation did not remove the available stack");
    state.commitPending = true;
    write16(tradePickup,4,1);
    Dispatch(mode,tradePickup);
    sync();
    Require(g_session.GetInventoryItemByIndex(97) && g_session.GetInventoryItemByIndex(97)->m_num==1
        && !uiState->itemInfoVisible() && !g_windowMgr.m_itemInfoWnd->HasItem(),
        "same-ID item received during trade revived the reserved stack detail");
    rightClick("commerceTile_inventory_97",501,true,"inventory-after-trade-pickup");
    Dispatch(mode,{0xf0,0,0});
    Dispatch(mode,{0xaf,0,97,0,1,0});
    cases.push_back(QJsonObject{{"case","trade reservation retires inventory detail before a same-slot pickup"},{"outcome","PASS"}});

    auto mailPickup = tradePickup;
    write16(mailPickup,2,98);
    write16(mailPickup,4,2);
    Dispatch(mode,mailPickup);
    state.mail.visible = true;
    rightClick("commerceTile_inventory_98",501,true,"inventory-before-mail-attachment");
    const auto acknowledgeAttachment = [&](u32 amount) {
        const auto* stock = g_session.GetInventoryItemByIndex(98);
        Require(stock && stock->GetItemId()==501,"mail attachment detail fixture lost its inventory row");
        state.mailAttachment.pending = Offer{*stock,amount};
        Dispatch(mode,{0x55,2,98,0,0});
        sync();
        const auto* available = g_session.GetInventoryItemByIndex(98);
        UIItemInfoWnd::DisplayData detail;
        Require(available && available->m_num==2 && !state.mailAttachment.pending
            && state.mailAttachment.staged.has_value()==(amount!=0)
            && uiState->itemInfoVisible() && g_windowMgr.m_itemInfoWnd->GetDisplayDataForQt(&detail)
            && std::find(detail.detailLines.begin(),detail.detailLines.end(),"Quantity: 2") != detail.detailLines.end(),
            "mail attachment acknowledgement changed the inventory detail or left the wrong draft state");
    };
    // Start from the pending states whose outgoing requests the stream replay captures.
    acknowledgeAttachment(2);
    acknowledgeAttachment(0);
    acknowledgeAttachment(2);
    state.mailPending = true;
    Dispatch(mode,{0xaf,0,98,0,2,0});
    Dispatch(mode,{0x49,2,0});
    write16(mailPickup,4,1);
    Dispatch(mode,mailPickup);
    sync();
    const auto* afterMail = g_session.GetInventoryItemByIndex(98);
    Require(afterMail && afterMail->m_num==1 && afterMail->GetItemId()==501
        && !state.mailPending && !state.mail.visible && !state.mailAttachment.staged
        && !uiState->itemInfoVisible() && !g_windowMgr.m_itemInfoWnd->HasItem(),
        "mail attachment debit left the old detail attached to a new pickup");
    rightClick("commerceTile_inventory_98",501,true,"inventory-after-mail-debit");
    Dispatch(mode,{0xaf,0,98,0,1,0});
    SelectInventoryFixtureTab(1);
    cases.push_back(QJsonObject{{"case","mail attachment detail survives staging and clear and retires on send debit"},{"outcome","PASS"}});

    // A single item can appear once per worn slot in the server snapshot.
    hidePanels();
    state.partner = "TradePeer";
    state.status = "Trade pending.";
    std::vector<u8> equipment(121);
    write16(equipment, 0, 0x2d7);
    write16(equipment, 2, u32(equipment.size()));
    std::memcpy(equipment.data() + 4, "DetailPeer", 10);
    for (int i=0; i<7; ++i) write16(equipment, 28+2*i, i+1);
    equipment[42] = 1;
    write16(equipment, 43, 42);
    write16(equipment, 45, 1202);
    equipment[47] = 5;
    equipment[48] = 1;
    write16(equipment, 49, 0x22);
    write16(equipment, 51, 0x22);
    std::copy_n(equipment.begin() + 43, 26, equipment.begin() + 69);
    std::copy_n(equipment.begin() + 43, 26, equipment.begin() + 95);
    write16(equipment, 95, 43);
    write16(equipment, 97, 1201);
    write16(equipment, 101, 0x40);
    write16(equipment, 103, 0x40);
    Dispatch(mode, equipment);
    Require(state.equipment.visible && state.viewedEquipment.size() == 2
        && state.viewedEquipment[1].m_itemIndex == 43
        && state.partner == "TradePeer" && state.status == "Trade pending.",
        "inspection duplicated an equipped item or replaced trade state");
    auto conflict = equipment;
    write16(conflict, 71, 1201);
    Dispatch(mode, conflict);
    Require(state.viewedEquipment.size() == 2 && state.viewedEquipment.front().GetItemId() == 1202,
        "conflicting equipment rows replaced the accepted snapshot");
    sync();
    const auto inspected = uiState->commerceData().value("inspection").toMap();
    const auto gear = inspected.value("slots").toList();
    Require(gear.size() == 11 && gear.at(9).toMap().value("itemId").toInt() == 1202
        && gear.at(6).toMap().value("itemId").toInt() == 1202
        && gear.at(6).toMap().value("item") == gear.at(9).toMap().value("item")
        && gear.at(7).toMap().value("itemId").toInt() == 1201
        && inspected.value("source").toString().endsWith("?1-2-3-4-5-6-7-1"),
        "inspection lost its appearance or failed to show both occupied hands");
    {
        auto weapon = state.viewedEquipment.front();
        auto assigned = UIEquipWnd::AssignSlots({&weapon});
        Require(assigned[9] == &weapon && assigned[6] == &weapon, "hand slots must share one item");
        CheckLegacyEquipmentVariants(weapon);
        CheckItemDescriptionRows();
        weapon.m_wearLocation = 0x02;
        assigned = UIEquipWnd::AssignSlots({&weapon});
        Require(assigned[9] == &weapon && !assigned[6], "one-handed weapon filled both hands");
        auto shield = weapon;
        shield.m_wearLocation = 0x20;
        assigned = UIEquipWnd::AssignSlots({&shield, &weapon});
        Require(assigned[9] == &weapon && assigned[6] == &shield, "separate hand items were merged");
    }
    auto* equipmentPanel = Find(view.rootObject(), "commerce_equipment");
    Require(equipmentPanel && equipmentPanel->property("caption").toString().endsWith("DetailPeer"),
        "equipment window used the wrong player name");
    std::vector<u8> localPickup{0xd4,2,42,0,1,0,0xb2,4,1,0,0,0,0,0,0,0,0,0,0,2,0,5};
    localPickup.resize(29);
    Dispatch(mode,localPickup);
    Require(g_session.GetInventoryItemByIndex(42) && g_session.GetInventoryItemByIndex(42)->GetItemId()==1202,
        "viewed equipment fixture lacks a matching local item and slot");
    {
        UIBasicInfoWnd master;
        struct RestoreInspectionSnap {
            UIBasicInfoWnd* master;
            UIBasicInfoWnd* previous = g_windowMgr.m_basicInfoWnd;
            HWND previousWindow = g_hMainWnd;
            HWND viewport = nullptr;
            int setting = g_session.m_isWindow;
            ~RestoreInspectionSnap() {
                g_windowMgr.RemoveFrameSnapPeer(master);
                g_windowMgr.UnregisterFrameSnapWindow(master);
                g_windowMgr.m_children.remove(master);
                g_windowMgr.m_basicInfoWnd = previous;
                g_hMainWnd = previousWindow;
                if (viewport) DestroyReplayWindow(viewport);
                g_session.m_isWindow = setting;
            }
        } restoreSnap{&master};
        restoreSnap.viewport = CreateReplayWindow(Width, Height);
        Require(restoreSnap.viewport,"remote snap fixture could not create its viewport");
        g_hMainWnd = restoreSnap.viewport;
        g_windowMgr.m_basicInfoWnd = &master;
        g_windowMgr.m_children.push_back(&master);
        master.Move(60,100);
        master.SetShow(1);
        g_windowMgr.RegisterFrameSnapWindow(&master);
        const int linkedX = master.m_x + master.m_w;
        state.equipment.x = linkedX + 55;
        state.equipment.y = 100;
        g_session.m_isWindow = 1;
        sync();
        const auto title = equipmentPanel->mapToScene(QPointF(24,uiMetrics::titleHeight/2));
        const auto moved = title + QPointF(-49,0);
        Mouse(app,view,title);
        QMouseEvent dragStart(QEvent::MouseButtonPress,title,view.mapToGlobal(title.toPoint()),
            Qt::LeftButton,Qt::LeftButton,Qt::NoModifier);
        QMouseEvent dragMove(QEvent::MouseMove,moved,view.mapToGlobal(moved.toPoint()),
            Qt::NoButton,Qt::LeftButton,Qt::NoModifier);
        QMouseEvent dragEnd(QEvent::MouseButtonRelease,moved,view.mapToGlobal(moved.toPoint()),
            Qt::LeftButton,Qt::NoButton,Qt::NoModifier);
        QCoreApplication::sendEvent(&view,&dragStart);
        QCoreApplication::sendEvent(&view,&dragMove);
        QCoreApplication::sendEvent(&view,&dragEnd);
        sync();
        const int attachedY = state.equipment.y;
        if (state.equipment.x!=linkedX || equipmentPanel->x()!=linkedX) {
            const auto error = "remote equipment title drag expected x=" + std::to_string(linkedX)
                + ", model x=" + std::to_string(state.equipment.x)
                + ", panel x=" + std::to_string(equipmentPanel->x());
            throw std::runtime_error(error);
        }
        rightClick("commerceDetail_equipment_42", 1202, true, "viewed-equipment");
        g_session.m_isWindow = 0;
        master.UIFrameWnd::OnLBtnDown(63,103);
        master.UIFrameWnd::OnMouseMove(63,133);
        sync();
        if (master.m_y!=130 || state.equipment.y!=attachedY+30 || equipmentPanel->y()!=attachedY+30
            || state.viewedEquipment.size()!=2 || state.equipmentOwner!="DetailPeer" || !uiState->itemInfoVisible()) {
            throw std::runtime_error("linked remote equipment drag started at y=" + std::to_string(attachedY)
                + ", ended at model y=" + std::to_string(state.equipment.y)
                + ", panel y=" + std::to_string(equipmentPanel->y()) + ", master y=" + std::to_string(master.m_y)
                + ", with " + std::to_string(state.viewedEquipment.size()) + " items and visible detail="
                + std::to_string(uiState->itemInfoVisible()));
        }
        uiState->commerceAction("close",QVariantMap{{"to","equipment"}});
        Dispatch(mode,equipment);
        master.UIFrameWnd::OnMouseMove(63,153);
        master.UIFrameWnd::OnLBtnUp(63,153);
        sync();
        Require(master.m_y==150 && state.equipment.y==attachedY+30 && state.equipment.visible,
            "reopened remote inspection inherited the old captured snap link");
        cases.push_back(QJsonObject{{"case","remote inspection snaps and follows native drag until closed"},
            {"attachedY",attachedY},{"outcome","PASS"}});
    }
    Dispatch(mode,{0xaf,0,42,0,1,0});
    write16(localPickup,6,1201);
    Dispatch(mode,localPickup);
    equipment.resize(43);
    write16(equipment, 2, u32(equipment.size()));
    Dispatch(mode, equipment);
    Require(state.equipment.visible && state.viewedEquipment.empty(),
        "empty equipment snapshot retained previous rows");
    sync();
    UIItemInfoWnd::DisplayData viewedDetail;
    Require(g_session.GetInventoryItemByIndex(42) && g_session.GetInventoryItemByIndex(42)->GetItemId()==1201
        && uiState->itemInfoVisible() && g_windowMgr.m_itemInfoWnd->GetDisplayDataForQt(&viewedDetail)
        && viewedDetail.itemId==1202,
        "viewed equipment detail did not retain its copy across local replacement and remote clear");
    Dispatch(mode,{0xaf,0,42,0,1,0});
    cases.push_back(QJsonObject{{"case","viewed equipment detail survives matching local slot reuse and remote clear"},{"outcome","PASS"}});

    // Snapshot details remain the selected item after their source panel/list changes.
    hidePanels();state.requestedSellerId=0x12345678;Dispatch(mode,offerPacket(0x133,1202,91,1,true));sync();
    rightClick("commerceDetail_shop_91",1202,true,"shop-snapshot");
    state.shopItems.clear();state.shop.visible=false;state.cartItems.erase(3);sync();
    Dispatch(mode,{0xaf,0,3,0,1,0});sync();
    UIItemInfoWnd::DisplayData retained;Require(g_windowMgr.m_itemInfoWnd->GetDisplayDataForQt(&retained)
        &&retained.itemId==1202&&uiState->itemInfoVisible(),"closed/removed commerce source invalidated snapshot detail");
    cases.push_back(QJsonObject{{"case","snapshot-after-source-close"},{"outcome","PASS"}});

    // Invalid callbacks are rejected even when a colliding cart row exists.
    state.cartItems[3]=cartItem;state.cart.visible=true;
    state.draft={{cartItem,1,1}};state.vending.visible=true;
    noOpen(QVariantMap{{"from","vending"},{"index",3},{"id",1201}},"stale-expected-id");
    noOpen(QVariantMap{{"from","vending"},{"index",9999},{"id",1202}},"unknown-row");
    noOpen(QVariantMap{{"from","unknown"},{"index",291},{"id",1202}},"unknown-source");
    noOpen(QVariantMap{{"from","cart"},{"index",3}},"missing-expected-id");
    state.draft={{cartItem,0,1}};state.vending.visible=true;
    noOpen(QVariantMap{{"from","vending"},{"index",3},{"id",1202}},"zero-amount");
    state.draft.clear();state.vending.visible=true;
    noOpen(QVariantMap{{"from","vending"},{"index",291},{"id",1202}},"missing-vending-row-with-cart-collision");
    state.shopItems={{cartItem,1,1}};state.shop.visible=false;
    noOpen(QVariantMap{{"from","shop"},{"index",91},{"id",1202}},"hidden-source-panel");
    state.trade.visible=true;state.tradeActive=true;
    noOpen(QVariantMap{{"from","trade-remote"},{"index",0},{"row",8},{"id",1202}},"missing-remote-row");
    noOpen(QVariantMap{{"from","trade-remote"},{"index",0},{"row",-1},{"id",1202}},"negative-remote-row");
    noOpen(QVariantMap{{"from","trade-remote"},{"index",0},{"id",1202}},"omitted-remote-row");

    hidePanels();
    Reset();
    state.tradeWaiting = true;
    state.partnerId = 27037;
    state.partner = "DetailPeer";
    Dispatch(mode,{0xf5,1,3,0x9d,0x69,0,0,0x2c,1});
    Dispatch(mode,{0xe9,0,1,0,0,0,0xb2,4,1,1,7,0xa1,0x0f,0,0,0,0,0,0});
    const std::vector<u8> repeatOffer{0xe9,0,2,0,0,0,0xf5,1,1,0,0,0,0,0,0,0,0,0,0};
    for(int i=0;i<10;++i)Dispatch(mode,repeatOffer);
    Dispatch(mode,{0xe9,0,42,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0});
    sync();
    const auto item = [&](const QString& name) {
        auto* target = Find(view.rootObject(),name);
        Require(target && target->isVisible(), ("expected visible trade item: " + name.toStdString()).c_str());
        return target;
    };
    auto* stackOffer = item("commerceTradeItem_remote_1");
    Require(stackOffer->property("text").toString().startsWith(QStringLiteral("2 × "))
        && item("commerceTradeItem_remote_2")->property("text") == stackOffer->property("text")
        && Find(view.rootObject(),"commerceTradeItem_remote_9")
        && !Find(view.rootObject(),"commerceTradeItem_remote_10"), "Qt lost separate remote offer rows");
    rightClick("commerceDetail_trade-remote_0",1202,true,"trade-remote-packet-detail");
    ITEM_INFO expectedRemote{};
    expectedRemote.SetItemId(1202);
    expectedRemote.m_refiningLevel=7;
    expectedRemote.m_slot[0]=4001;
    UIItemInfoWnd::DisplayData remoteDetail;
    Require(g_windowMgr.m_itemInfoWnd->MatchesSelection(expectedRemote)
        && g_windowMgr.m_itemInfoWnd->GetDisplayDataForQt(&remoteDetail)
        && std::find(remoteDetail.detailLines.begin(),remoteDetail.detailLines.end(),"Condition: Damaged")!=remoteDetail.detailLines.end(),
        "remote offer detail lost refine, card or damage");
    hideDetail();
    Require(item("commerceTradeZeny_remote")->property("text").toString()=="42 Zeny",
        "remote Zeny did not reach the trade panel");
    Dispatch(mode,{0xe9,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0});
    sync();
    Require(item("commerceTradeZeny_remote")->property("text").toString()=="0 Zeny"
        && item("commerceTradeItem_remote_9")->isVisible(), "zero Zeny changed the remote items");
    Dispatch(mode,{0xe9,0,42,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0});
    Dispatch(mode,{0xec,0,1});
    sync();
    const auto savedServiceType = g_serviceType;
    g_serviceType = ServiceIndonesia;
    sync();
    Require(item("commerceTradeHeading_remote")->property("text").toString() == QStringLiteral("DetailPeer Lv300 · Locked"),
        "Indonesia trade heading did not show the level by itself");
    g_serviceType = ServiceKorea;
    sync();
    Require(item("commerceTradeHeading_remote")->property("text").toString() == QStringLiteral("DetailPeer Lv300 (HSRUS) · Locked")
        && !item("commerceTradeHeading_local")->property("text").toString().endsWith("Locked")
        && !item("commerceCommitTrade")->isEnabled(), "remote lock did not update the correct trade controls");
    g_serviceType = savedServiceType;
    Dispatch(mode,{0xec,0,0});
    Dispatch(mode,{0xf0,0,0});
    sync();
    Require(item("commerceTradeHeading_local")->property("text").toString().endsWith("Locked")
        && item("commerceTradeHeading_remote")->property("text").toString().endsWith("Locked")
        && !item("commerceLockTrade")->isEnabled() && item("commerceCommitTrade")->isEnabled(),
        "local lock did not update its heading and enable confirmation");
    const auto captureTrade = [&](const QString& suffix) {
        const auto image = view.grabWindow().convertToFormat(QImage::Format_RGB32);
        Require(!image.isNull() && image.save(output+"/trade-"+suffix+".png"), "save trade frame failed");
        ++frames;
        return image;
    };
    const auto lockedFrame = captureTrade("offers-locked");
    for(auto* label : {item("commerceTradeItem_remote_0"), item("commerceTradeZeny_remote"), item("commerceTradeHeading_remote")}) {
        const auto rect = label->mapRectToScene(label->boundingRect()).toAlignedRect().intersected(lockedFrame.rect());
        Require(PixelsNear(lockedFrame,rect,0xff25313cu)>5, "remote trade label did not paint");
    }
    // The production send path is covered by the packet replay. Seed only its pending flag here.
    state.commitPending = true;
    sync();
    Require(!item("commerceCommitTrade")->isEnabled(), "pending trade confirmation remained enabled");
    hideNormalTranscript();
    Dispatch(mode,{0xf0,0,0});
    sync();
    auto* tradePanel = Find(view.rootObject(),"commerce_trade");
    Require(tradePanel && !tradePanel->isVisible() && state.remoteOffer.empty(), "owned result left the trade window visible");
    requireVisibleNotice(QStringLiteral("Trade completed."),0x0000ffffu);
    captureTrade("completed");
    cases.push_back(QJsonObject{{"case","trade-offer-lock-commit"},{"outcome","PASS"}});

    state.tradeWaiting = true;
    state.partnerId = 77;
    Dispatch(mode,{0xf5,1,3,77,0,0,0,10,0});
    Dispatch(mode,repeatOffer);
    sync();
    Require(tradePanel->isVisible() && state.remoteOffer.size()==1, "cancel fixture did not open a new trade");
    Dispatch(mode,repeatOffer);
    auto negativeOffer = repeatOffer;
    std::fill_n(negativeOffer.begin()+2,4,0xff);
    Require(!CRagConnection::instance()->IsOpen(),"negative offer fixture needs a failed cancel send");
    Dispatch(mode,negativeOffer);
    sync();
    Require(tradePanel->isVisible() && state.remoteOffer.size()==2
        && item("commerceTradeItem_remote_0")->isVisible() && item("commerceTradeItem_remote_1")->isVisible()
        && !item("commerceLockTrade")->isEnabled() && item("commerceCancelTrade")->isEnabled(),
        "negative offer changed the peer rows or left the offer editable after a failed cancel");
    Dispatch(mode,{0xec,0,0});
    Dispatch(mode,{0xec,0,1});
    sync();
    Require(!item("commerceCommitTrade")->isEnabled(),"negative offer left confirmation enabled");
    hideNormalTranscript();
    Dispatch(mode,{0xee,0});
    sync();
    Require(!tradePanel->isVisible() && state.remoteOffer.empty(), "cancellation left the trade window active");
    requireVisibleNotice(QStringLiteral("Trade canceled. No exchange was completed."),0x00ff0000u);
    captureTrade("canceled");
    cases.push_back(QJsonObject{{"case","trade-cancel-transcript"},{"outcome","PASS"}});

    Reset();
    hideDetail();
    constexpr u32 boardSeller = 0x12345678;
    CGameActor vendor;
    vendor.m_gid = boardSeller;
    vendor.m_isVisible = 1;
    vendor.m_pos = {0.0f,0.0f,0.0f};
    mode.m_world->RegisterActor(&vendor);
    mode.m_view->SetInitialCamera(0,-45,500);
    mode.m_view->OnCalcViewInfo();
    g_renderer.m_xoffset=1100;
    g_renderer.m_yoffset=370;
    g_renderer.m_hpc=300.0f;
    g_renderer.m_vpc=300.0f;

    Require(CConnection::Startup(), "vending render socket startup failed");
    struct SocketCleanup {
        SOCKET listener=INVALID_SOCKET;
        SOCKET peer=INVALID_SOCKET;
        ~SocketCleanup(){
            CRagConnection::instance()->Disconnect();
            if(peer!=INVALID_SOCKET)CloseReplaySocket(peer);
            if(listener!=INVALID_SOCKET)CloseReplaySocket(listener);
            CConnection::Cleanup();
        }
    } sockets;
    sockets.listener=socket(AF_INET,SOCK_STREAM,IPPROTO_TCP);
    sockaddr_in address{};
    address.sin_family=AF_INET;
    address.sin_addr.s_addr=htonl(INADDR_LOOPBACK);
    ReplaySocketLength addressLength=sizeof(address);
    Require(sockets.listener!=INVALID_SOCKET && bind(sockets.listener,reinterpret_cast<sockaddr*>(&address),sizeof(address))==0
        && listen(sockets.listener,1)==0 && getsockname(sockets.listener,reinterpret_cast<sockaddr*>(&address),&addressLength)==0,
        "vending render listener failed");
    auto* connection=CRagConnection::instance();
    Require(connection->Connect("127.0.0.1",ntohs(address.sin_port)),"vending render loopback connect failed");
    sockets.peer=accept(sockets.listener,nullptr,nullptr);
#if RO_PLATFORM_WINDOWS
    const DWORD timeout=1000;
#else
    const timeval timeout{1, 0};
#endif
    Require(sockets.peer!=INVALID_SOCKET && setsockopt(sockets.peer,SOL_SOCKET,SO_RCVTIMEO,
        reinterpret_cast<const char*>(&timeout),sizeof(timeout))==0,"vending render accept failed");
    const auto expectRequest = [&](const std::vector<u8>& expected) {
        std::vector<u8> actual(expected.size());
        size_t received=0;
        while(received<actual.size()){
            const int count=recv(sockets.peer,reinterpret_cast<char*>(actual.data()+received),
                static_cast<int>(actual.size()-received),0);
            Require(count>0,"vending render did not send request");
            received+=static_cast<size_t>(count);
        }
        Require(actual==expected,"vending render sent an unexpected request");
    };
    {
        UIBasicInfoWnd basic;
        basic.SetShow(1);
        basic.Move(20,20);
        UIBasicInfoWnd::QtButtonDisplay mail{};
        Require(basic.GetQtMenuButtonDisplayForQt(9, &mail) && mail.icon == "mail" && mail.visible,
            "mail launcher not visible");
        const int x = mail.x + mail.width/2, y = mail.y + mail.height/2;
        basic.OnLBtnDown(x,y);
        basic.OnLBtnUp(x,y);
        sync();
        Require(state.mail.visible && state.mailTo.empty() && item("commerce_mail")->isVisible(),
            "mail launcher did not open an unaddressed composer");
        expectRequest({0x46,2,0,0});
        // Pre-RODEX rAthena echoes the reserved amount as a pickup before
        // acknowledging a clear. Repeated clears must never grow the stack.
        std::vector<u8> arrow{0xd4, 2, 22, 0, 1, 0, 0xd8, 6, 1};
        arrow.resize(29);
        arrow[20] = 0x80;
        arrow[21] = 10;
        Require(!g_session.GetInventoryItemByIndex(22), "mail arrow fixture needs an empty slot");
        Dispatch(mode, arrow);
        const auto arrowCount = [] {
            const auto* stock = g_session.GetInventoryItemByIndex(22);
            return stock ? stock->m_num : 0;
        };
        enum class ClearVia { Remove, Close, Toggle };
        const auto clearArrows = [&](u8 amount, int expected, ClearVia via = ClearVia::Remove) {
            Command stage;
            stage.action = "stageMailItem";
            stage.index = 22;
            stage.itemId = 1752;
            stage.amount = amount;
            Require(Action(stage), "could not attach arrows");
            expectRequest({0x47,2,22,0,amount,0,0,0});
            Dispatch(mode,{0x55,2,22,0,0});
            sync();
            if (via == ClearVia::Toggle) {
                basic.OnLBtnDown(x,y);
                basic.OnLBtnUp(x,y);
            } else {
                Click(app, view, item(via == ClearVia::Close ? "commerceClose_mail" : "mailComposerRemoveItem"));
            }
            expectRequest({0x47,2,22,0,0,0,0,0});
            if (via != ClearVia::Remove) {
                sync();
                Require(!state.mail.visible && !g_windowMgr.m_commerceWindows.count("mail")
                    && state.mailAttachment.pending && state.mailAttachment.needsReset
                    && arrowCount() == expected, "closing mail abandoned a staged attachment");
            }
            const auto chatSize = g_windowMgr.GetChatEvents().size();
            auto returned = arrow;
            returned[4] = amount;
            Dispatch(mode,returned);
            Require(arrowCount() == expected && g_windowMgr.GetChatEvents().size() == chatSize,
                "mail return duplicated arrows or announced a false pickup");
            Dispatch(mode,{0x55,2,22,0,0});
            sync();
            Require(!state.mailAttachment.staged && !state.mailAttachment.pending
                && !state.mailAttachment.needsReset && arrowCount() == expected,
                "clear did not preserve arrow count");
            if (via != ClearVia::Remove) {
                basic.OnLBtnDown(x,y);
                basic.OnLBtnUp(x,y);
                expectRequest({0x46,2,0,0});
                sync();
                Require(state.mail.visible && item("commerce_mail")->isVisible()
                    && !uiState->commerceData().contains("mailAttachment")
                    && arrowCount() == expected, "reopened mail retained an attachment or changed inventory");
            }
        };
        clearArrows(1,1);
        clearArrows(1,1);
        clearArrows(1,1,ClearVia::Close);
        clearArrows(1,1,ClearVia::Toggle);
        Dispatch(mode,arrow);
        Dispatch(mode,arrow);
        Require(arrowCount() == 3, "real fire arrow pickups lost after mail clear");
        clearArrows(2,3);
        clearArrows(2,3,ClearVia::Close);
        // Exercise the real 0248 send path against the loopback socket.
        // Old rAthena does not send an inventory debit on successful mail.
        const auto sendArrows = [&](u8 amount) {
            const int before = arrowCount();
            Command stage;
            stage.action = "stageMailItem"; stage.index = 22; stage.itemId = 1752; stage.amount = amount;
            Require(Action(stage), "could not stage outgoing mail");
            expectRequest({0x47,2,22,0,amount,0,0,0});
            Dispatch(mode,{0x55,2,22,0,0});
            Command send;
            send.action = "mail"; send.text = "Luna"; send.subject = "Arrows";
            Require(Action(send) && !Action(send) && arrowCount() == before,
                "pending mail changed stock or allowed duplicate submission");
            std::vector<u8> request(70);
            write16(request,0,0x248); write16(request,2,70);
            std::memcpy(request.data()+4,"Luna",4);
            std::memcpy(request.data()+28,"Arrows",6);
            request[68] = 1;
            expectRequest(request);
        };
        const auto resetFailed = [&]() {
            Require(state.mail.visible && !state.mailPending && state.mailAttachment.needsReset
                && arrowCount() == 3, "failed delivery changed inventory or allowed silent resend");
            Command clear;
            clear.action = "clearMailItem";
            Require(Action(clear), "failed draft could not be cleared");
            expectRequest({0x47,2,22,0,0,0,0,0});
            Dispatch(mode,{0x55,2,22,0,0});
        };
        auto refund = arrow;
        refund[4] = 2;
        sendArrows(2);
        Dispatch(mode,{0x49,2,1}); // rate limit, no return
        resetFailed();
        sendArrows(2);
        Dispatch(mode,refund); // delivery failed after deduction
        Dispatch(mode,{0x49,2,1});
        resetFailed();
        sendArrows(2);
        Dispatch(mode,{0x49,2,1}); // validation failed before deduction
        Dispatch(mode,refund);
        resetFailed();
        sendArrows(2);
        Dispatch(mode,{0xaf,0,22,0,2,0});
        Dispatch(mode,refund);
        Dispatch(mode,{0x49,2,1});
        resetFailed();
        sendArrows(1);
        Dispatch(mode,{0xaf,0,22,0,1,0});
        Dispatch(mode,{0x49,2,0});
        Require(arrowCount()==2, "explicit mail debit counted twice");
        Require(OpenMailComposer(), "reopen after explicit mail debit");
        expectRequest({0x46,2,0,0});
        sendArrows(1);
        Dispatch(mode,{0x49,2,0});
        Dispatch(mode,{0x49,2,0});
        Require(arrowCount()==1 && !state.mail.visible, "partial mail debit was not applied exactly once");
        Require(OpenMailComposer(), "reopen after partial send");
        expectRequest({0x46,2,0,0});
        sendArrows(1);
        Dispatch(mode,{0xaf,0,22,0,1,0});
        Dispatch(mode,arrow);
        Dispatch(mode,{0x49,2,0});
        Require(arrowCount()==1, "late mail result removed a new pickup in the reused slot");
        Require(OpenMailComposer(), "reopen after slot reuse");
        expectRequest({0x46,2,0,0});
        sendArrows(1);
        Require(!g_session.GetInventoryItemByIndex(21), "mail refund fixture needs an empty slot");
        auto moved = arrow;
        moved[2] = 21;
        Dispatch(mode,moved);
        Dispatch(mode,{0x49,2,1});
        Require(!g_session.GetInventoryItemByIndex(22) && g_session.GetInventoryItemByIndex(21)
            && g_session.GetInventoryItemByIndex(21)->m_num == 1, "refund to another slot duplicated the stack");
        Command clearMoved;
        clearMoved.action = "clearMailItem";
        Require(Action(clearMoved), "could not clear relocated attachment");
        expectRequest({0x47,2,21,0,0,0,0,0});
        Dispatch(mode,{0x55,2,21,0,0});
        Dispatch(mode,{0xaf,0,21,0,1,0});
        Dispatch(mode,arrow);
        sendArrows(1);
        Dispatch(mode,{0x49,2,0});
        Require(!g_session.GetInventoryItemByIndex(22), "full-stack mail left a phantom row");
        Require(OpenMailComposer(), "reopen after full-stack send");
        expectRequest({0x46,2,0,0});
        sync();
        auto* composer = item("commerce_mail");
        auto* mailWindow = g_windowMgr.m_commerceWindows.at("mail");
        Require(mailWindow != nullptr, "mail composer missing from window order");
        auto* friends = g_windowMgr.MakeWindow(UIWindowMgr::WID_MESSENGERGROUPWND);
        Require(friends != nullptr, "could not open friend list");
        const int mx = mailWindow->m_x, my = mailWindow->m_y;
        friends->Move(mx+40,my+40);
        sync();
        auto* party = item("friendPartyPanel");
        Require(composer->parentItem() == party->parentItem() && party->z() > composer->z()
            && !g_windowMgr.QtPanelAt(mx+65,my+65), "new friend list behind mail");
        g_windowMgr.RaiseWindow(mailWindow);
        sync();
        Require(composer->z() > party->z() && g_windowMgr.QtPanelAt(mx+65,my+65) == mailWindow,
            "mail could not regain focus");
        g_windowMgr.RaiseWindow(friends);
        sync();
        Require(party->z() > composer->z() && !g_windowMgr.QtPanelAt(mx+65,my+65),
            "friend list could not regain focus");
        auto* invite = g_windowMgr.MakeWindow(UIWindowMgr::WID_JOINPARTYACCEPTWND);
        sync();
        Require(invite && uiState->partyInviteVisible()
            && uiState->chatWindowUi().value("windowLayers").toMap().value("invite").toDouble() > party->z(),
            "party invitation opened behind friend list");
        g_windowMgr.DeleteWindow(invite);
        // Exercise every other Qt-only commerce window with a native sibling.
        const auto checkPanel = [&](const char* name, ro::commerce::Window& panel) {
            const auto previous = panel;
            panel.visible = false;
            sync();
            panel.visible = true;
            panel.x = mx;
            panel.y = my;
            sync();
            auto* frame = item((std::string("commerce_") + name).c_str());
            auto* owner = g_windowMgr.m_commerceWindows.at(name);
            Require(frame->parentItem() == party->parentItem() && frame->z() > party->z()
                && g_windowMgr.QtPanelAt(mx+65,my+65) == owner, "new commerce pane behind friend list");
            g_windowMgr.RaiseWindow(friends);
            sync();
            Require(party->z() > frame->z() && !g_windowMgr.QtPanelAt(mx+65,my+65),
                "commerce pane blocked friend list");
            panel = previous;
            sync();
        };
        checkPanel("cart", state.cart);
        checkPanel("vending", state.vending);
        checkPanel("trade", state.trade);
        checkPanel("shop", state.shop);
        checkPanel("mailInbox", state.mailInbox);
        checkPanel("equipment", state.equipment);
        g_session.ClearFriend();
        FRIEND_INFO peer{};
        peer.isValid = 1; peer.AID = 723; peer.GID = 321; peer.characterName = "Luna"; peer.state = 1;
        Require(g_session.AddFriendToList(peer), "mail friend fixture");
        g_windowMgr.RaiseWindow(mailWindow);
        sync();
        item("mailSubject")->setProperty("text", "Hello");
        item("mailBody")->setProperty("text", "Keep this draft");
        Require(view.grabWindow().save(output+"/mail-draft.png"), "capture mail draft");
        Click(app, view, item("mailPickFriend"));
        Require(view.grabWindow().save(output+"/mail-picker.png"), "capture mail picker");
        Click(app, view, item("mailFriend_0"));
        Require(item("mailRecipient")->property("text").toString() == "Luna", "offline recipient picker failed");
        item("mailRecipient")->setProperty("text", "Another");
        const auto openRow = [&]() {
            g_windowMgr.RaiseWindow(friends);
            g_windowMgr.OnRBtnDown(friends->m_x + 25, friends->m_y + 72);
            g_windowMgr.OnRBtnUp(friends->m_x + 25, friends->m_y + 72);
            sync();
            return uiState->commerceData().value("playerMenu").toMap().value("actions").toList();
        };
        Require(openRow().size() == 2, "friend menu must contain only mail and removal");
        Click(app, view, item("commerceContext0"));
        sync();
        Require(item("mailRecipient")->property("text").toString() == "Luna"
            && item("mailSubject")->property("text").toString() == "Hello"
            && item("mailBody")->property("text").toString() == "Keep this draft"
            && composer->z() > party->z(), "friend mail did not retarget and raise the draft");
        openRow();
        Click(app, view, item("commerceContext1"));
        Require(g_windowMgr.m_roomMessageBox, "friend removal must require confirmation");
        g_windowMgr.m_roomMessageBox->Dismiss(false);
        openRow();
        g_session.ClearFriend();
        Click(app, view, item("commerceContext1"));
        Require(!g_windowMgr.m_roomMessageBox, "stale friend menu submitted removal");

        peer.state = 0; peer.role = 1; peer.characterName = "Sol";
        FRIEND_INFO self{};
        self.AID = g_session.m_aid; self.isValid = 1; self.characterName = "Tester";
        g_session.ReplacePartyRoster("Test", {peer, self});
        friends->OnLBtnUp(friends->m_x + 100, friends->m_y + 30);
        const auto choices = openRow();
        Require(choices.size() == (CGameMode::SupportsPartyLeaderTransfer() ? 3 : 2),
            "leader menu does not match packet profile");
        Click(app, view, item("commerceContext0"));
        sync();
        Require(item("mailRecipient")->property("text").toString() == "Sol", "party mail recipient");
        openRow();
        Click(app, view, item("commerceContext2"));
        Require(g_windowMgr.m_roomMessageBox, "party kick must require confirmation");
        self.role = 1; peer.role = 0;
        g_session.ReplacePartyRoster("Test", {peer, self});
        g_windowMgr.m_roomMessageBox->Dismiss(true);
        Require(openRow().size() == 1, "non-leader should only see mail");
        g_windowMgr.ClosePlayerContextMenu();
        self.role = 0; peer.role = 1;
        g_session.ReplacePartyRoster("Test", {peer, self});
        openRow();
        Click(app, view, item("commerceContext2"));
        Require(g_windowMgr.m_roomMessageBox, "kick confirmation missing");
        g_windowMgr.m_roomMessageBox->Dismiss(true);
        std::vector<u8> kick(30);
        write16(kick, 0, 0x103); write32(kick, 2, peer.AID);
        std::memcpy(kick.data()+6, "Sol", 3);
        expectRequest(kick);
        g_session.ClearParty();
        g_windowMgr.DeleteWindow(friends);
        basic.OnLBtnDown(x,y);
        basic.OnLBtnUp(x,y);
        expectRequest({0x46,2,0,0});
        sync();
        Require(!state.mail.visible && !composer->isVisible() && !g_windowMgr.m_commerceWindows.count("mail"),
            "mail launcher did not close the composer");
    }
    std::vector<u8> board(86);
    write16(board,0,0x131);write32(board,2,boardSeller);
    std::memcpy(board.data()+6,"Board vendor",12);
    const QString boardName=QStringLiteral("commerceShopBoard_%1").arg(boardSeller);
    write16(board,0,0x814);
    Dispatch(mode,board);
    sync();
    auto* buyer=item(boardName);
    Require(buyer->property("kind").toString()=="buy" && buyer->width()==140 && buyer->height()==34
        && !PlayerAction(8,boardSeller,"Board vendor"),"buying sign used the vending action or wrong layout");
    std::vector<u8> closeBoard(6);
    write16(closeBoard,0,0x816);write32(closeBoard,2,boardSeller);
    Dispatch(mode,closeBoard);
    Require(!state.shopBoards.count(boardSeller),"buying sign stayed open");
    write16(board,0,0x131);
    Dispatch(mode,board);
    sync();
    Require(item(boardName)->property("kind").toString()=="sell","seller did not get a money bag");
    const auto browse = [&] {
        auto* boardItem=item(boardName);
        const auto center=boardItem->mapToScene(QPointF(boardItem->width()/2,boardItem->height()/2));
        Require(QRectF(0,0,view.width(),view.height()).contains(center),"vendor board is outside the fixture viewport");
        Click(app,view,boardItem);
        Require(state.requestedSellerId==boardSeller,"board click did not select the displayed seller");
        expectRequest({0x30,1,0x78,0x56,0x34,0x12});
    };
    browse();
    const auto listing=offerPacket(0x133,1202,91,2,true);
    Dispatch(mode,listing);
    sync();
    Require(item("commerceDetail_shop_91")->property("item").toMap().value("count").toUInt()==2,
        "board stock did not display the listed quantity");
    hideNormalTranscript();
    Dispatch(mode,{0x35,1,2,0,0,0,6});sync();
    requireVisibleNotice(QStringLiteral("Purchase failed: the shop listing is no longer available."),0x00ff6464u);
    Require(item("commerceDetail_shop_91")->property("item").toMap().value("count").toUInt()==2
        && state.shop.visible,"failed purchase hid the rendered replacement quote");
    Require(view.grabWindow().save(output+"/vending-board-stock.png"),"save board stock frame failed");
    ++frames;
    Require(PlayerAction(8,boardSeller,"Board vendor"),"vending refresh request failed");
    expectRequest({0x30,1,0x78,0x56,0x34,0x12});
    Dispatch(mode,offerPacket(0x133,1201,91,3,true));
    // The server has replaced the quote but Qt still displays the previous row.
    Click(app,view,item("commerceBuy_91"));
    Require(state.shop.visible && state.shopItems.front().item.GetItemId()==1201,
        "stale Qt purchase changed the replacement quote");
    sync();
    Click(app,view,item("commerceBuy_91"));
    expectRequest({0x34,1,12,0,0x78,0x56,0x34,0x12,1,0,91,0});
    sync();
    auto* shopPanel=Find(view.rootObject(),"commerce_shop");
    Require(shopPanel && !shopPanel->isVisible(),"submitted quote stayed visible");

    browse();
    Dispatch(mode,listing);
    sync();
    item("commerce_shop");
    Dispatch(mode,{0x32,1,0x78,0x56,0x34,0x12});
    Dispatch(mode,listing);
    sync();
    Require(!shopPanel->isVisible() && !Find(view.rootObject(),boardName),"removed board or quote stayed visible");
    Require(view.grabWindow().save(output+"/vending-board-removed.png"),"save board removal frame failed");
    ++frames;
    mode.m_world->UnregisterActor(&vendor);
    cases.push_back(QJsonObject{{"case","vending-board-browse-purchase-remove"},{"outcome","PASS"}});

    Dispatch(mode,{0xe9,2,26,0,91,0,0xf5,1,0,1,5,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0});
    Dispatch(mode,{0x2d,1,4,0});
    sync();
    auto* sellerPanel = item("commerce_vending");
    Require(!state.vendingActive && item("commerceVendingSlots")->property("text").toString()=="0 / 4 listings",
        "vending setup did not show the selected capacity");
    Require(view.grabWindow().save(output+"/vending-seller-setup.png"),"save vending setup frame failed");
    ++frames;

    auto ownerList = offerPacket(0x136,501,91,3,true);
    ownerList[16]=0;
    ownerList[21]=0;
    Dispatch(mode,ownerList);
    sync();
    Require(state.vendingActive && item("commerceVendingSlots")->property("text").toString()=="1 / 4 listings"
        && item("commerceTile_vending_91")->property("item").toMap().value("count").toUInt()==3,
        "owner list did not open the shop with the selected stock");
    const auto itemName = item("commerceTile_vending_91")->property("item").toMap().value("name").toString();
    hideNormalTranscript();
    Dispatch(mode,{0x25,1,91,0,1,0,0,0});
    Dispatch(mode,{0x37,1,91,0,1,0});
    sync();
    Require(item("commerceTile_vending_91")->property("item").toMap().value("count").toUInt()==2
        && state.vendingActive && state.cartItems.at(91).m_num==4,
        "seller pane did not show the remaining listing after a partial sale");
    requireVisibleNotice(QStringLiteral("Sold 1 × %1.").arg(itemName),0x0064ffffu);
    Require(view.grabWindow().save(output+"/vending-seller-partial.png"),"save partial sale frame failed");
    ++frames;

    Dispatch(mode,{0x25,1,91,0,2,0,0,0});
    Dispatch(mode,{0x37,1,91,0,2,0});
    expectRequest({0x2e,1});
    Dispatch(mode,ownerList);
    sync();
    Require(!sellerPanel->isVisible() && !state.vendingActive && state.draft.empty() && state.cartItems.at(91).m_num==2,
        "sold-out shop reopened or changed unlisted cart stock");
    requireVisibleNotice(QStringLiteral("Sold 2 × %1.").arg(itemName),0x0064ffffu);
    requireVisibleNotice(QStringLiteral("Your shop is sold out."),0x0000ff00u);
    Require(view.grabWindow().save(output+"/vending-seller-sold-out.png"),"save sold-out frame failed");
    ++frames;
    cases.push_back(QJsonObject{{"case","vending-seller-setup-stock-and-sold-out"},{"outcome","PASS"}});
    state.cart.visible=false;

    Dispatch(mode, {0x60, 0x02, 0, 0, 0, 0});
    expectRequest({0x3f, 0x02});
    std::vector<u8> mailboxList(154);
    write16(mailboxList, 0, 0x0240);
    write16(mailboxList, 2, 154);
    write32(mailboxList, 4, 2);
    write32(mailboxList, 8, 7);
    write32(mailboxList, 81, 8);
    std::memcpy(mailboxList.data() + 12, "Unread letter", 13);
    std::memcpy(mailboxList.data() + 53, "Sender", 6);
    std::memcpy(mailboxList.data() + 85, "Another letter", 14);
    Dispatch(mode, mailboxList);
    sync();
    auto* mailbox = item("commerce_mailInbox");
    const auto findMailRow = [](auto&& find, QQuickItem* root, u32 id) -> QQuickItem* {
        if (root->property("modelData").toMap().value("id").toUInt() == id) return root;
        for (auto* child : root->childItems()) {
            if (auto* row = find(find, child, id)) return row;
        }
        return nullptr;
    };
    auto* originalMail = findMailRow(findMailRow, mailbox, 7);
    Require(originalMail, "rendered inbox did not display the first message");
    auto* refreshMail = item("mailInboxRefresh");
    Require(refreshMail->isEnabled(), "open inbox did not enable refresh");
    const std::vector<u8> readOriginal{0x41, 0x02, 7, 0, 0, 0};
    Click(app, view, originalMail);
    expectRequest(readOriginal);
    sync();
    Require(!refreshMail->isEnabled(), "inbox accepted refresh while reading a message");
    UpdateMailInbox(state.inbox.pendingReadSentAt + 15000);
    sync();
    Require(refreshMail->isEnabled(), "mail read timeout did not reenable rendered refresh");
    Require(view.grabWindow().save(output+"/mail-inbox-read-timeout.png"), "save mail timeout frame failed");
    ++frames;
    Click(app, view, refreshMail);
    expectRequest({0x3f, 0x02});

    Click(app, view, findMailRow(findMailRow, mailbox, 7));
    expectRequest(readOriginal);
    std::vector<u8> mailDetail(101);
    write16(mailDetail, 0, 0x0242);
    write16(mailDetail, 2, 101);
    write32(mailDetail, 4, 7);
    std::memcpy(mailDetail.data() + 48, "Sender", 6);
    Dispatch(mode, mailDetail);
    Command returnMail;
    returnMail.action = "returnMail";
    returnMail.target = 7;
    Require(Action(returnMail), "could not stage a return from the rendered inbox detail");
    std::vector<u8> returnRequest(30);
    write16(returnRequest, 0, 0x0273);
    write32(returnRequest, 2, 7);
    std::memcpy(returnRequest.data() + 6, "Sender", 6);
    expectRequest(returnRequest);
    sync();
    originalMail = findMailRow(findMailRow, mailbox, 7);
    auto* otherMail = findMailRow(findMailRow, mailbox, 8);
    Require(originalMail && !originalMail->isEnabled() && otherMail && otherMail->isEnabled(),
        "rendered return did not disable only its own row");
    Click(app, view, otherMail);
    expectRequest({0x41, 0x02, 8, 0, 0, 0});
    Dispatch(mode, {0x74, 0x02, 8, 0, 0, 0, 1, 0});
    Dispatch(mode, {0x74, 0x02, 7, 0, 0, 0, 1, 0});
    sync();
    Require(findMailRow(findMailRow, mailbox, 7)->isEnabled() && state.inbox.selectedId == 8,
        "return refusal did not reenable its row and preserve the newer read selection");
    cases.push_back(QJsonObject{{"case","mail-return-read-other-id"},{"outcome","PASS"}});

    Dispatch(mode, {0x60, 0x02, 1, 0, 0, 0});
    sync();
    Require(!Find(view.rootObject(), "commerce_mailInbox")->isVisible(), "server close left rendered inbox open");
    cases.push_back(QJsonObject{{"case","mail-inbox-read-timeout-refresh"},{"outcome","PASS"}});

    QFile results(output+"/commerce-detail-results.json");Require(results.open(QIODevice::WriteOnly),"open commerce detail results failed");
    results.write(QJsonDocument(QJsonObject{{"cases",cases},{"frames",frames},{"wire_shop_snapshot",true},
        {"wire_vending_snapshot",true},{"wire_trade_accept_and_remote_rows",true},{"wire_equipment_routed",true}}).toJson(QJsonDocument::Indented));
}
