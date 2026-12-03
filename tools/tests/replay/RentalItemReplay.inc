void RentalItemPacketReplay()
{
    SetCase("rental_item_counter_and_delete", "PK33.05", "selected-20080910-0298-0299-00af",
        "ProcessGameModePacketLoop -> production router -> rental notifications/removal");
    // PacketStreamReplay main owns the one process-wide Qt application.

    struct Restore {
        std::vector<ITEM_INFO> inventory{g_session.GetInventoryItems().begin(),g_session.GetInventoryItems().end()};
        std::vector<UIChatEvent> chat=g_windowMgr.GetChatEvents();
        UINewChatWnd* previousChat=g_windowMgr.m_chatWnd;
        UISubChatHisWnd* previousNormal=g_windowMgr.m_subChatWndST;
        UISubChatHisWnd* previousCommand=g_windowMgr.m_subChatWndBT;
        u32 aid = g_session.m_aid;
        ~Restore(){g_session.ClearInventoryItems();for(const auto& item:inventory)g_session.SetInventoryItem(item);
            g_session.m_aid = aid;
            if(!previousChat && g_windowMgr.m_chatWnd)g_windowMgr.DeleteWindow(g_windowMgr.m_chatWnd);
            if(!previousNormal && g_windowMgr.m_subChatWndST)g_windowMgr.DeleteWindow(g_windowMgr.m_subChatWndST);
            if(!previousCommand && g_windowMgr.m_subChatWndBT)g_windowMgr.DeleteWindow(g_windowMgr.m_subChatWndBT);
            g_windowMgr.ClearChatEvents();for(const auto& e:chat)g_windowMgr.PushChatEvent(e.text.c_str(),e.color,e.channel,e.tick);}
    } restore;
    g_session.ClearInventoryItems();g_windowMgr.ClearChatEvents();
    g_windowMgr.EnsureChatWindowVisible();
    if (!g_windowMgr.m_subChatWndST) g_windowMgr.MakeWindow(UIWindowMgr::WID_SUBCHATST);
    if (!g_windowMgr.m_subChatWndBT) g_windowMgr.MakeWindow(UIWindowMgr::WID_SUBCHATBT);
    Require(g_windowMgr.m_chatWnd && g_windowMgr.m_subChatWndST && g_windowMgr.m_subChatWndBT,
        "rental notice fixture could not create the chat history owners");
    const auto requireRentalHistories = [&] {
        const auto& events = g_windowMgr.GetChatEvents();
        const auto& normal = g_windowMgr.m_chatWnd->GetSourceHistory(false);
        const auto& command = g_windowMgr.m_chatWnd->GetSourceHistory(true);
        const auto& detachedNormal = g_windowMgr.m_subChatWndST->GetRows();
        const auto& detachedCommand = g_windowMgr.m_subChatWndBT->GetRows();
        for (const auto* history : {&normal, &command, &detachedNormal, &detachedCommand}) {
            Require(history->size() == events.size(), "rental notices did not reach each chat history exactly once");
            for (size_t index = 0; index < events.size(); ++index) {
                Require(history->at(index).text == events[index].text && history->at(index).color == 0xffff00,
                    "rental notice text or colour differed between the event queue and a chat history");
            }
        }
    };
    ITEM_INFO item;item.SetItemId(1201);item.m_itemIndex=35;item.m_itemType=5;item.m_num=3;
    item.m_isIdentified=1;item.m_deleteTime=1704067200;g_session.SetInventoryItem(item);
    CGameMode mode;TestConnection connection;
    auto& router=GetProductionGameModePacketRouter();router.Clear();RegisterDefaultGameModePacketHandlers(router);
    const auto dispatch=[&](const std::vector<u8>& bytes) {
        Require(connection.QueueBytes(bytes),"could not queue rental fixture");
        const auto result=ProcessGameModePacketLoop(mode,connection,router,1);
        Require(result.packetsProcessed==1 && result.packetsDispatched==1 && connection.BufferedBytes()==0,
            "rental packet did not frame/dispatch through production loop");
    };
    // Counter is item ID plus unsigned seconds, not an inventory index/expiry epoch.
    for(const u32 seconds:{0u,59u,60u,119u,120u,0xffffffffu}) {
        const auto before=g_windowMgr.GetChatEvents().size();
        dispatch({0x98,2,0xb1,4,u8(seconds),u8(seconds>>8),u8(seconds>>16),u8(seconds>>24)});
        const auto& events=g_windowMgr.GetChatEvents();
        const bool last=seconds/60==1;
        Require(events.size()==before+1+size_t(last),"rental counter notice count differs from primary branches");
        Require(events[before].color==0xffff00 && events[before].channel==6,"rental notice colour/channel differs");
        Require(events[before].text.find(std::to_string(seconds/60?seconds/60:seconds))!=std::string::npos,
            "rental counter did not use floored minutes or seconds");
        Require(events[before].text.find(seconds/60?"minutes":"seconds")!=std::string::npos,"rental units differ from primary");
        if(last)Require(events.back().text.find("1 minute")!=std::string::npos,"last-minute warning missing");
        requireRentalHistories();
        Require(g_session.GetInventoryItemByIndex(35)->m_num==3
            && g_session.GetInventoryItemByIndex(35)->m_deleteTime==1704067200,"counter changed inventory quantity/absolute expiry");
    }
    const auto beforeInvalid = g_windowMgr.GetChatEvents().size();
    dispatch({0x99, 2, 1, 0, 0xb1, 4});
    dispatch({0x99, 2, 102, 0, 0xb1, 4});
    Require(g_windowMgr.GetChatEvents().size() == beforeInvalid,
        "0299 accepted an index outside the inventory");
    dispatch({0x99, 2, 0x23, 0, 0xf5, 1});
    Require(g_session.GetInventoryItemByIndex(35) && g_session.GetInventoryItemByIndex(35)->m_num == 3
        && g_session.GetInventoryItemByIndex(35)->GetItemId() == 1201
        && g_windowMgr.GetChatEvents().size() == beforeInvalid + 1,
        "0299 with a stale item ID changed the slot or lost its notice");
    dispatch({0x99,2,0x23,0,0xb1,4});
    Require(g_session.GetInventoryItemByIndex(35) && g_session.GetInventoryItemByIndex(35)->m_num==2,
        "0299 did not apply primary one-item decrement");
    Require(g_windowMgr.GetChatEvents().back().text.find("deleted from the Inventory")!=std::string::npos,
        "rental deletion notice missing");
    requireRentalHistories();
    // Selected pc_inventory_rentals then emits the full pre-deletion count via 00AF.
    dispatch({0xaf,0,0x23,0,3,0});
    Require(!g_session.GetInventoryItemByIndex(35),"rental follow-up full removal left stale inventory");
    dispatch({0x99,2,0x23,0,0xb1,4});dispatch({0xaf,0,0x23,0,3,0});
    Require(g_session.GetInventoryItems().empty(),"repeated removal resurrected an expired item");
    std::cout<<"{\"case_id\":\"rental_item_counter_and_delete\",\"contract_id\":\"PK33.05\",\"routes\":[\"0298\",\"0299\",\"00AF\"],\"outcome\":\"PASS\"}"<<std::endl;

    SetCase("equipment_lifecycle_notices", "PK33.03", "selected-20080910-02d3-02bb",
        "production packet framing, inventory lookup and source chat notices");
    g_windowMgr.ClearChatEvents();
    g_session.m_aid = 0x01020304u;
    ITEM_INFO body = item;
    body.SetItemId(2301);
    body.m_itemIndex = 36;
    body.m_wearLocation = 16;
    g_session.SetInventoryItem(body);
    item.m_wearLocation = 2;
    g_session.SetInventoryItem(item);
    dispatch({0xd3, 2, 35, 0});
    Require(g_windowMgr.GetChatEvents().size() == 1
        && g_windowMgr.GetChatEvents().back().text.find(item.GetItemName()) != std::string::npos
        && g_windowMgr.GetChatEvents().back().color == 0xffff6eu,
        "bind notice lost its inventory item name or source color");
    dispatch({0xd3, 2, 99, 0});
    dispatch({0xbb, 2, 0, 0, 4, 3, 2, 1});
    dispatch({0xbb, 2, 0, 4, 4, 3, 2, 1});
    dispatch({0xbb, 2, 32, 0, 4, 3, 2, 1});
    Require(g_windowMgr.GetChatEvents().size() == 1, "missing rows or invalid damage slots announced equipment");
    dispatch({0xbb, 2, 18, 0, 4, 3, 2, 1});
    Require(g_windowMgr.GetChatEvents().size() == 2
        && g_windowMgr.GetChatEvents().back().text.find(item.GetItemName()) != std::string::npos
        && g_windowMgr.GetChatEvents().back().color == 0xff0000u
        && g_windowMgr.GetChatEvents().back().source.type == ro::chat::NoticeType::DamagedEquipment,
        "damage did not use the first legacy equip slot and source chat category");
    Require(g_session.GetInventoryItemByIndex(35)->m_wearLocation == 2
        && g_session.GetInventoryItemByIndex(35)->m_isDamaged == item.m_isDamaged
        && g_session.GetInventoryItemByIndex(35)->m_isYours == item.m_isYours,
        "equipment notice changed authoritative equipment state");

    FRIEND_INFO member{};
    member.AID = 0x11223344u;
    member.isValid = 1;
    member.characterName = "EquipmentReplayPartyPeer";
    g_session.AddMemberToParty(member);
    dispatch({0xbb, 2, 2, 0, 0x44, 0x33, 0x22, 0x11});
    dispatch({0xbb, 2, 16, 0, 0x44, 0x33, 0x22, 0x11});
    dispatch({0xbb, 2, 1, 0, 0x44, 0x33, 0x22, 0x11});
    dispatch({0xbb, 2, 2, 0, 0x55, 0x33, 0x22, 0x11});
    Require(g_windowMgr.GetChatEvents().size() == 4
        && g_windowMgr.GetChatEvents()[2].text.find(member.characterName) != std::string::npos
        && g_windowMgr.GetChatEvents()[3].text.find(member.characterName) != std::string::npos
        && g_windowMgr.GetChatEvents()[2].text != g_windowMgr.GetChatEvents()[3].text
        && g_windowMgr.GetChatEvents()[2].color == 0xff0000u
        && g_windowMgr.GetChatEvents()[3].source.type == ro::chat::NoticeType::DamagedEquipment,
        "damage did not distinguish party weapon/body or ignored identities");
    g_session.DeleteMemberFromParty(member.characterName.c_str());

    ITEM_INFO ammo = item;
    ammo.SetItemId(1750);
    ammo.m_itemIndex = 37;
    ammo.m_itemType = 10;
    ammo.m_wearLocation = 0x8000;
    g_session.SetInventoryItem(ammo);
    dispatch({0xbb, 2, 0, 0x80, 4, 3, 2, 1});
    Require(g_windowMgr.GetChatEvents().size() == 5
        && g_windowMgr.GetChatEvents().back().text.find(ammo.GetItemName()) != std::string::npos
        && g_session.GetInventoryItemByIndex(37)->m_wearLocation == 0x8000,
        "damage notice did not resolve the reference ammo slot");
    std::cout << "{\"case_id\":\"equipment_lifecycle_notices\",\"contract_id\":\"PK33.03\","
        "\"ammo_slot\":true,\"outcome\":\"PASS\"}" << std::endl;
}
