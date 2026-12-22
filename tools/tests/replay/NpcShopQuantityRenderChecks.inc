void CheckNpcShopQuantityUi(QGuiApplication& app,QQuickView& view,QtUiState* state,CGameMode& mode,
    QtUiStateAdapter& adapter,const QString& output)
{
    SetRuntimeUiScalePercent(100);QJsonArray cases;int frames=0;
    if(g_windowMgr.m_itemWnd)g_windowMgr.m_itemWnd->SetShow(0);
    if(g_windowMgr.m_storageWnd)g_windowMgr.m_storageWnd->SetShow(0);
    ro::commerce::Reset();g_windowMgr.CloseNpcDialogWindows();g_windowMgr.CloseNpcShopWindows();
    if(g_windowMgr.m_itemInfoWnd)g_windowMgr.DeleteWindow(g_windowMgr.m_itemInfoWnd);
    const auto sync=[&] {
        if(g_windowMgr.m_itemShopWnd)g_windowMgr.m_itemShopWnd->Move(20,100);
        if(g_windowMgr.m_itemPurchaseWnd)g_windowMgr.m_itemPurchaseWnd->Move(450,100);
        Require(adapter.syncGameplay(mode,RenderBackendType::LegacyDirect3D7,RenderBackendType::LegacyDirect3D7,Width-1,Height-1),"NPC quantity sync failed");Frames(app,view);
    };
    const auto quote=[&](u8 type) {
        // The type permutations are wire/classification probes, not item legality.
        Dispatch(mode,{0xc4,0,0x44,0x33,0x22,0x11});
        Dispatch(mode,{0xc6,0,15,0,100,0,0,0,77,0,0,0,type,0xf5,1});sync();
    };
    const auto doubleClick=[&] {
        auto* row=Find(view.rootObject(),"npcShopSourceRow_0");Require(row&&row->isVisible(),"NPC quantity source delegate missing");
        const QPointF pt=row->mapToScene(QPointF(row->width()/2,row->height()/2));
        const LPARAM point=MAKELPARAM(WORD(qRound(pt.x())),WORD(qRound(pt.y())));
        WindowProc(nullptr,WM_LBUTTONDBLCLK,MK_LBUTTON,point);WindowProc(nullptr,WM_LBUTTONUP,0,point);sync();
    };
    const auto save=[&](const QString& name) {
        Require(view.grabWindow().save(output+"/"+name+"-qt.png"),"NPC quantity frame save failed");++frames;
    };
    quote(11);doubleClick();
    auto* input=g_windowMgr.m_npcInputWnd;
    Require(input&&input->m_show&&input->IsGameNumberPromptFor(CGameMode::GameMsg_RequestShopAdjustDeal)
        &&state->npcInputVisible()&&g_session.m_shopDealRows.empty(),"stackable delay-consume did not open its count prompt");
    Require(!state->npcInputLabel().isEmpty()&&state->npcInputPlaceholder()=="amount","actual Qt quantity prompt is missing its label/placeholder");
    Require(state->npcInputText() == "1", "buy quantity did not default to one");
    save("npc-delay-consume-prompt");
    const LPARAM field = MAKELPARAM(WORD(input->m_x + 48), WORD(input->m_y + 36));
    WindowProc(nullptr, WM_LBUTTONDOWN, MK_LBUTTON, field);
    WindowProc(nullptr, WM_LBUTTONUP, 0, field);
    Require(g_windowMgr.m_editWindow == input->GetEditCtrl(), "amount field lost focus on click");
    // A forced sync alone would mask edits that leave the cached overlay stale.
    input->m_isDirty = 0;
    g_windowMgr.OnChar('2');
    Require(input->m_isDirty, "typing did not invalidate the amount prompt");
    sync();
    auto* value = Find(view.rootObject(), "npcInputValue");
    Require(value && value->property("text").toString() == "2", "typed amount was not displayed");
    g_windowMgr.OnKeyDown(VK_LEFT);
    sync();
    Require(value->property("cursorPosition").toInt() == 0, "quantity caret ignored Left");
    g_windowMgr.OnChar('1');
    sync();
    Require(value->property("text").toString() == "12" && value->property("cursorPosition").toInt() == 1,
        "quantity insertion did not follow the caret");
    g_windowMgr.OnKeyDown(VK_DELETE);
    sync();
    Require(value->property("text").toString() == "1", "quantity Delete removed the wrong digit");
    input->m_isDirty = 0;
    Require(input->HandleKeyDown(VK_BACK) && input->m_isDirty, "Backspace did not refresh the amount");
    g_windowMgr.OnChar('3');
    sync();
    Require(value->property("text").toString() == "3", "corrected amount was not displayed");
    Require(input->HandleKeyDown(VK_RETURN),"native count confirmation was not handled");sync();
    Require(!state->npcInputVisible()&&g_session.m_shopDealRows.size()==1
        &&g_session.m_shopDealRows[0].quantity==3&&g_session.m_shopDealRows[0].itemInfo.m_num==3,"typed count did not reach production deal adjustment");
    auto* cartIcon = Find(view.rootObject(), "npcShopBuyIcon_0");
    Require(state->itemPurchaseButtons().size() == 2 && cartIcon && cartIcon->isVisible(),
        "unexpected shop cart actions or missing icon");
    const auto iconCenter = cartIcon->mapToScene(QPointF(cartIcon->width()/2, cartIcon->height()/2));
    Require(view.grabWindow().pixelColor(iconCenter.toPoint()) == QColor("#dc781e"),
        "identified item icon not painted in cart");
    save("npc-delay-consume-selected");
#if RO_PLATFORM_WINDOWS
    ArgbDibSurface surface;Require(surface.EnsureSize(Width,Height),"NPC quantity native surface failed");
    std::fill_n(surface.GetPixels(),Width*Height,0xff181b20u);g_windowMgr.m_itemPurchaseWnd->DrawNativeToHdc(surface.GetDC());
    const QImage native=QImage(reinterpret_cast<uchar*>(surface.GetPixels()),Width,Height,Width*4,QImage::Format_RGB32).copy();
    Require(native.save(output+"/npc-delay-consume-selected-native.png"),"NPC quantity native frame save failed");++frames;
#endif
    cases.push_back(QJsonObject{{"case","delay-consume native double-click, visible Qt count prompt and typed quantity"},{"outcome","PASS"}});

    doubleClick();Require(state->npcInputVisible(),"replacement fixture count prompt did not reopen");
    Dispatch(mode,{0xc6,0,15,0,100,0,0,0,77,0,0,0,0,0,0});sync();
    Require(state->npcInputVisible()&&input->IsGameNumberPromptFor(CGameMode::GameMsg_RequestShopAdjustDeal)
        &&g_session.m_shopRows.size()==1&&g_session.m_shopRows.front().itemInfo.GetItemId()==501
        &&g_session.m_shopDealRows.size()==1&&g_session.m_shopDealRows.front().quantity==3,
        "malformed replacement changed the visible count prompt or edited quote");
    Dispatch(mode,{0xc6,0,15,0,100,0,0,0,77,0,0,0,0,0xf5,1});sync();
    Require(!state->npcInputVisible()&&!input->IsGameNumberPromptFor(CGameMode::GameMsg_RequestShopAdjustDeal)
        &&!input->HandleKeyDown(VK_RETURN)&&g_session.m_shopDealRows.empty(),"replaced quote retained a stale count callback");
    cases.push_back(QJsonObject{{"case","malformed C6 retains prompt; valid C6 invalidates prior callback"},{"outcome","PASS"}});

    for(u8 type:{u8(4),u8(5),u8(7),u8(8),u8(12)}) {
        quote(type);doubleClick();
        Require(!state->npcInputVisible()&&g_session.m_shopDealRows.size()==1&&g_session.m_shopDealRows[0].quantity==1,
            "nonstackable shop type opened a count prompt or selected multiple items");
        Require(!g_session.AdjustNpcShopDealBySourceRow(0,10)&&g_session.m_shopDealRows[0].quantity==1,"nonstackable Add exceeded one item");
    }
    for(u8 type:{u8(0),u8(2),u8(3),u8(6),u8(9),u8(10),u8(11),u8(13),u8(14),u8(15),u8(18)}) {
        quote(type);doubleClick();Require(state->npcInputVisible()&&g_session.m_shopDealRows.empty(),"stackable type skipped its quantity prompt");
        Require(input->HandleKeyDown(VK_ESCAPE),"count prompt cancel was not handled");sync();
        Require(!state->npcInputVisible()&&g_session.m_shopDealRows.empty(),"count prompt cancellation changed the deal");
    }
    cases.push_back(QJsonObject{{"case","five nonstackable and eleven stackable type probes share prompt and quantity limits"},{"outcome","PASS"}});
    quote(11);doubleClick();Require(state->npcInputVisible(),"local cancellation fixture prompt missing");
    Require(mode.SendMsg(CGameMode::GameMsg_RequestShopCancel,0,0,0)!=0,"local shop cancel failed without transport");sync();
    Require(!state->npcInputVisible()&&!state->itemShopVisible()&&!state->itemPurchaseVisible()
        &&!input->IsGameNumberPromptFor(CGameMode::GameMsg_RequestShopAdjustDeal)&&g_session.m_shopDealRows.empty(),"shop cancellation retained count prompt or shop panes");
    save("npc-shop-cancelled");
    cases.push_back(QJsonObject{{"case","local shop cancellation closes Qt panes and quantity callback"},{"outcome","PASS"}});

    g_windowMgr.EnsureChatWindowVisible();
    auto* chat=g_windowMgr.m_chatWnd;
    Require(chat,"NPC result fixture could not open the chat window");
    chat->SetShow(1);
    chat->SetState(7);
    chat->Resize(620,180);
    chat->Move(20,Height-188);
    chat->SetWindowFocused(true);
    chat->SelectSourceTab(0);
    g_windowMgr.ClearChatEvents();
    g_session.QueueNpcShopResult(NpcShopMode::Buy);
    g_session.QueueNpcShopResult(NpcShopMode::Sell);
    quote(11);
    Require(g_session.AdjustNpcShopDealBySourceRow(0,2),"NPC result fixture could not edit the new quote");
    doubleClick();
    Require(state->npcInputVisible(),"NPC result fixture could not open the new quantity prompt");
    Dispatch(mode,{0xcb,0,1});sync();
    Require(g_windowMgr.GetChatEvents().empty() && g_session.GetNpcShopPendingResult()==NpcShopMode::Buy,
        "wrong-family result produced a notice or consumed the pending buy");
    Dispatch(mode,{0xca,0,2});
    Dispatch(mode,{0xcb,0,1});
    sync();
    const auto requireVisibleNotice=[&](const QString& expected, u32 expectedRgb) {
        const auto lines=state->chatWindowLines();
        for(qsizetype i=0;i<lines.size();++i){
            if(lines[i].toMap().value("text").toString()!=expected)continue;
            const auto* row=Find(view.rootObject(),QStringLiteral("sourceChatRow%1").arg(i));
            Require(row && row->isVisible() && row->property("text").toString()==expected
                && (row->property("color").value<QColor>().rgb()&0x00ffffffu)==expectedRgb,
                "NPC transaction notice did not reach the visible Qt transcript");
            return;
        }
        Require(false,"NPC transaction notice is missing from the chat transcript");
    };
    requireVisibleNotice(QStringLiteral("You cannot carry more items because you are overweight."),0x00ff0000u);
    requireVisibleNotice(QStringLiteral("The deal has failed."),0x00ff0000u);
    Require(g_session.GetNpcShopPendingResult()==NpcShopMode::None && state->itemShopVisible()
        && state->itemPurchaseVisible() && state->npcInputVisible() && g_session.m_shopDealRows.size()==1
        && g_session.m_shopDealRows.front().quantity==2,
        "older NPC receipts changed the rendered current quote, deal or prompt");
    save("npc-shop-delayed-results");
    cases.push_back(QJsonObject{{"case","ordered buy and sell notices preserve the newer Qt shop and count prompt"},{"outcome","PASS"}});
    QFile result(output+"/npc-shop-quantity-results.json");Require(result.open(QIODevice::WriteOnly),"NPC quantity result open failed");
    result.write(QJsonDocument(QJsonObject{{"cases",cases},{"type_probes",16},{"generated_frames",frames},{"outcome","PASS"}}).toJson());
}
