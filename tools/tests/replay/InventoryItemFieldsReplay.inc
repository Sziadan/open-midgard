void InventoryItemFieldsReplay()
{
    SetCase("inventory_item_wire_fields_20080910", "PK09.04",
        "PK09-selected-20080910-inventory-item-list-fields",
        "ProcessGameModePacketLoop -> TryReadPacket -> production router -> inventory handlers");

    // Warm each lookup before mutation so stale results cannot hide behind
    // the initial lazy build. Duplicate IDs must retain list precedence.
    {
        CSession session;
        ITEM_INFO item{};
        item.SetItemId(501);
        item.m_num = 1;
        item.m_itemIndex = 1;
        item.m_wearLocation = 2;
        session.SetInventoryItem(item);
        auto expect = [&](unsigned index) {
            const auto* found = session.GetInventoryItemByItemId(501);
            Require(index ? found && found->m_itemIndex == index : !found, "inventory lookup precedence");
        };
        expect(1);
        Require(session.GetInventoryItemByIndex(1) == &session.GetInventoryItems().front(), "wrong inventory slot");
        item.m_itemIndex = 2;
        item.m_wearLocation = 0;
        session.AddInventoryItem(item);
        expect(2);
        session.ClearInventoryWearLocationMask(2, 0);
        expect(1);
        session.SetInventoryItemWearLocation(1, 2);
        expect(2);
        Require(session.GetInventoryItemByIndex(2) != nullptr, "added slot missing");
        session.RemoveInventoryItem(2, 1);
        Require(!session.GetInventoryItemByIndex(2), "removed slot still cached");
        expect(1);
        item.m_itemIndex = 1;
        item.m_num = 0;
        session.SetInventoryItem(item);
        expect(0);
        item.m_num = 2;
        session.AddInventoryItem(item);
        expect(1);
        item.SetItemId(502);
        Require(session.GetInventoryItemByIndex(1) != nullptr, "slot missing before replacement");
        session.ReplaceInventoryCategory(false, {item});
        Require(session.GetInventoryItemByIndex(1) == &session.GetInventoryItems().front(), "stale replaced slot");
        expect(0);
        Require(session.GetInventoryItemByItemId(502) != nullptr, "replacement missing");
        session.ClearInventoryItems();
        Require(!session.GetInventoryItemByItemId(502), "cleared inventory still indexed");

        Require(!session.GetInventoryItemByIndex(1), "inventory slot survived clear");
        session.SetStorageItem(item);
        item.m_itemIndex = 65;
        session.AddStorageItem(item);
        for (auto index : {1u, 65u, 1u}) {
            const auto* row = session.GetStorageItemByIndex(index);
            Require(row && row->m_itemIndex == index, "storage cache collision");
        }
        session.RemoveStorageItem(1, 0);
        Require(!session.GetStorageItemByIndex(1), "removed storage slot still cached");
        Require(session.GetStorageItemByIndex(65) != nullptr, "storage slot missing");
        session.ReplaceStorageCategory(false, {});
        Require(!session.GetStorageItemByIndex(65), "stale storage snapshot");
        session.AddStorageItem(item);
        Require(session.GetStorageItemByIndex(65) != nullptr, "reopened storage slot missing");
        session.CloseStorage();
        Require(!session.GetStorageItemByIndex(65), "storage slot survived close");

        PLAYER_SKILL_INFO skill{};
        skill.SKID = 28;
        Require(!session.GetSkillItemBySkillId(28), "unexpected initial skill");
        session.SetSkillItem(skill);
        Require(session.GetSkillItemBySkillId(28) != nullptr, "new skill missing");
        skill.level = 3;
        session.SetSkillItem(skill);
        const auto* updated = session.GetSkillItemBySkillId(28);
        Require(updated && updated->level == 3, "stale skill level");
        session.ClearSkillItems();
        Require(!session.GetSkillItemBySkillId(28), "cleared skill still indexed");
    }

    struct StateRestore {
        std::vector<ITEM_INFO> inventory{g_session.GetInventoryItems().begin(), g_session.GetInventoryItems().end()};
        ro::commerce::State commerce = ro::commerce::state;
        int weapon=g_session.m_playerWeapon,shield=g_session.m_playerShield;
        int bottom=g_session.m_playerAccessory,top=g_session.m_playerAccessory2,mid=g_session.m_playerAccessory3;
        int eggIndex=g_session.m_petStatus.eggIndex;
        u32 eggItemId=g_session.m_petStatus.eggItemId;
        CHARACTER_INFO* character=g_session.GetMutableSelectedCharacterInfo();
        CHARACTER_INFO characterValue=character?*character:CHARACTER_INFO{};
        ~StateRestore() {
            g_session.ClearInventoryItems();
            for (const ITEM_INFO& item : inventory) g_session.SetInventoryItem(item);
            ro::commerce::state = std::move(commerce);
            g_session.m_playerWeapon=weapon;g_session.m_playerShield=shield;
            g_session.m_playerAccessory=bottom;g_session.m_playerAccessory2=top;g_session.m_playerAccessory3=mid;
            g_session.m_petStatus.eggIndex=eggIndex;
            g_session.m_petStatus.eggItemId=eggItemId;
            if(character)*character=characterValue;
            GetProductionGameModePacketRouter().Clear();
            RegisterDefaultGameModePacketHandlers(GetProductionGameModePacketRouter());
        }
    } restore;

    // Independently written 20080910 NORMALITEM_INFO[22] row (opcode + length + row).
    const std::vector<u8> normal = {
        0xE8,0x02,0x1A,0x00, 0x31,0x00,0x57,0x13,0x03,0x01,
        0x09,0x00,0x34,0x12, 0xA5,0xA4,0xB7,0xB6,0xC9,0xC8,0xDB,0xDA,
        0xEF,0xCD,0xAB,0x89
    };
    // Independently written 20080910 EQUIPITEM_INFO[26] row.
    const std::vector<u8> equip = {
        0xD0,0x02,0x1E,0x00, 0x32,0x00,0x68,0x24,0x05,0x01,
        0xA0,0x00,0x00,0x20,0x01,0x06, 0x10,0x20,0x30,0x40,0x50,0x60,0x70,0x80,
        0x78,0x56,0x34,0x12,0x02,0x00
    };
    const std::vector<u8> malformedNormal = {
        0xE8,0x02,0x19,0x00, 0x31,0x00,0x57,0x13,0x03,0x01,0x09,0x00,0x34,0x12,
        0xA5,0xA4,0xB7,0xB6,0xC9,0xC8,0xDB,0xDA,0xEF,0xCD,0xAB
    };
    const std::vector<u8> malformedEquip = {
        0xD0,0x02,0x1D,0x00, 0x32,0x00,0x68,0x24,0x05,0x01,
        0xA0,0x00,0x00,0x20,0x01,0x06,0x10,0x20,0x30,0x40,0x50,0x60,0x70,0x80,
        0x78,0x56,0x34,0x12,0x02
    };
    const std::vector<u8> emptyNormal = {0xE8,0x02,0x04,0x00};
    const std::vector<u8> emptyEquip = {0xD0,0x02,0x04,0x00};
    const std::vector<u8> ammo = {
        0xE8,0x02,0x1A,0x00, 0x40,0x00,0xAA,0x05,0x0A,0x01,
        0x01,0x00,0x00,0x80, 0x01,0x00,0x02,0x00,0x03,0x00,0x04,0x00,0x11,0x22,0x33,0x44
    };
    const std::vector<u8> ammoEquip = {0x3C,0x01,0x40,0x00};
    const std::vector<u8> secondNormal = {
        0xE8,0x02,0x1A,0x00, 0x41,0x00,0xAB,0x05,0x0A,0x01,
        0x02,0x00,0x00,0x80, 0x11,0x11,0x22,0x22,0x33,0x33,0x44,0x44,0x55,0x66,0x77,0x88
    };
    const std::vector<u8> clearAmmo = {0xac,0x00,0x41,0x00,0x00,0x80,0x01};

    CGameMode mode;
    TestConnection connection;
    CGameModePacketRouter& router = GetProductionGameModePacketRouter();
    router.Clear(); RegisterDefaultGameModePacketHandlers(router);
    const auto dispatch = [&](const std::vector<u8>& bytes, const char* label) {
        Require(connection.QueueBytes(bytes), std::string("queue failed: ")+label);
        const auto result = ProcessGameModePacketLoop(mode, connection, router, 1);
        Require(result.packetsProcessed==1 && result.packetsDispatched==1 && connection.BufferedBytes()==0,
            std::string("framing/router failed: ")+label);
    };
    const auto has = [](unsigned index) {
        return std::find_if(g_session.GetInventoryItems().begin(),g_session.GetInventoryItems().end(),
            [=](const ITEM_INFO& x){return x.m_itemIndex==index;});
    };

    g_session.ClearInventoryItems(); ro::commerce::Reset();
    dispatch(normal,"02E8 normal literal");
    auto ni=has(0x0031); Require(ni!=g_session.GetInventoryItems().end(),"normal row missing");
    Require(ni->GetItemId()==0x1357 && ni->m_itemType==3 && ni->m_isIdentified==1 && ni->m_num==9
        && ni->m_location==0x1234 && ni->m_wearLocation==0 && ni->m_isDamaged==0 && ni->m_refiningLevel==0
        && ni->m_slot[0]==0xA4A5 && ni->m_slot[1]==0xB6B7 && ni->m_slot[2]==0xC8C9 && ni->m_slot[3]==0xDADB
        && static_cast<u32>(ni->m_deleteTime)==0x89ABCDEFu && ni->m_isYours==0,"normal row fields differ from literal bytes");
    dispatch(equip,"02D0 equip literal");
    auto ei=has(0x0032); Require(ei!=g_session.GetInventoryItems().end(),"equip row missing");
    Require(ei->GetItemId()==0x2468 && ei->m_itemType==5 && ei->m_isIdentified==1 && ei->m_num==1
        && ei->m_location==0x00A0 && ei->m_wearLocation==0x2000 && ei->m_isDamaged==1 && ei->m_refiningLevel==6
        && ei->m_slot[0]==0x2010 && ei->m_slot[1]==0x4030 && ei->m_slot[2]==0x6050 && ei->m_slot[3]==0x8070
        && ei->m_deleteTime==0x12345678 && ei->m_isYours==2,"equip row fields differ from literal bytes");

    dispatch(equip,"equip replacement order A"); dispatch(normal,"normal replacement order A");
    dispatch(malformedNormal,"malformed normal"); dispatch(malformedEquip,"malformed equip");
    ni=has(0x0031); ei=has(0x0032);
    Require(ni!=g_session.GetInventoryItems().end() && ni->m_num==9 && static_cast<u32>(ni->m_deleteTime)==0x89ABCDEFu
        && ei!=g_session.GetInventoryItems().end() && ei->m_wearLocation==0x2000 && ei->m_isYours==2,
        "malformed list partially changed prior inventory snapshot");
    const auto pair = [](std::vector<u8> first, const std::vector<u8>& second) {
        first.insert(first.end(), second.begin() + 4, second.end());
        first[2] = static_cast<u8>(first.size());
        return first;
    };
    auto replacement = normal;
    replacement[4] = 101;
    for (const auto badIndex : {1, 101, 102}) {
        auto bad = normal;
        bad[4] = static_cast<u8>(badIndex);
        dispatch(pair(replacement, bad), "invalid or duplicate final inventory index");
    }
    auto badQuantity = normal;
    badQuantity[10] = 0xff;
    badQuantity[11] = 0xff;
    dispatch(pair(replacement, badQuantity), "negative final inventory quantity");
    auto badNormalFlag = normal;
    badNormalFlag[9] = 2;
    dispatch(pair(replacement, badNormalFlag), "invalid final normal identification flag");
    auto wrongNormalType = normal;
    wrongNormalType[8] = 5;
    dispatch(pair(replacement, wrongNormalType), "equipment type in final normal row");
    auto badEquipment = equip;
    badEquipment[6] = badEquipment[7] = 0;
    auto egg = equip;
    egg[4] = 100;
    egg[6] = 0x29;
    egg[7] = 0x23;
    const int priorEggIndex = g_session.m_petStatus.eggIndex;
    dispatch(pair(egg, badEquipment), "invalid final equipment ID");
    auto badDamageFlag = equip;
    badDamageFlag[14] = 2;
    dispatch(pair(egg, badDamageFlag), "invalid final equipment damage flag");
    Require(has(101)==g_session.GetInventoryItems().end() && has(100)==g_session.GetInventoryItems().end()
        && has(0x31)!=g_session.GetInventoryItems().end() && has(0x32)!=g_session.GetInventoryItems().end()
        && g_session.m_petStatus.eggIndex==priorEggIndex,
        "invalid final inventory row changed items or pet egg state");
    dispatch(replacement, "valid inventory index at upper bound");
    Require(has(101)!=g_session.GetInventoryItems().end() && has(0x31)==g_session.GetInventoryItems().end()
        && has(0x32)!=g_session.GetInventoryItems().end(), "valid replacement after malformed inventory failed");
    dispatch(normal,"restore normal fixture");
    dispatch(emptyEquip,"empty equip");
    Require(has(0x0031)!=g_session.GetInventoryItems().end() && has(0x0032)==g_session.GetInventoryItems().end(),
        "empty equipment list did not preserve normal category");
    dispatch(equip,"equip for empty normal"); dispatch(emptyNormal,"empty normal");
    Require(has(0x0032)!=g_session.GetInventoryItems().end() && has(0x0031)==g_session.GetInventoryItems().end(),
        "empty normal list did not preserve equipment category");

    dispatch(ammo,"normal ammo row");
    auto ai=has(0x0040);Require(ai!=g_session.GetInventoryItems().end() && ai->m_location==0x8000 && ai->m_wearLocation==0,
        "normal snapshot confused allowed ammunition location with actual wear state");
    dispatch(ammoEquip,"013C equip ammo");
    ai=has(0x0040); Require(ai!=g_session.GetInventoryItems().end() && ai->m_itemType==10
        && ai->m_location==0x8000 && ai->m_wearLocation==0x8000,"ammo equip did not set actual wear while retaining slot allowance");
    dispatch(equip,"equipment-list refresh");
    ai=has(0x0040); Require(ai!=g_session.GetInventoryItems().end() && ai->m_wearLocation==0x8000,
        "equipment-list refresh discarded equipped ammo state");
    dispatch(secondNormal,"replace normal with unrelated item");
    Require(has(0x0040)==g_session.GetInventoryItems().end(),"normal replacement retained an omitted old ammo row");
    dispatch({0x3c,0x01,0x41,0x00},"013C equip replacement ammo");
    auto replacementAmmo=has(0x0041);
    Require(replacementAmmo!=g_session.GetInventoryItems().end() && replacementAmmo->m_wearLocation==0x8000,
        "replacement ammunition did not equip");
    dispatch(clearAmmo,"00AC successful ammunition unequip");
    ai=has(0x0040); auto ai2=has(0x0041);
    Require(ai==g_session.GetInventoryItems().end()
        && ai2!=g_session.GetInventoryItems().end() && ai2->m_location==0x8000 && ai2->m_wearLocation==0,
        "successful ammunition unequip did not retain its row while clearing worn state");

    auto reusedIndex = normal;
    reusedIndex[4] = 0x32;
    dispatch(reusedIndex, "normal snapshot reuses a prior equipment slot");
    Require(g_session.GetInventoryItems().size()==1 && has(0x32)!=g_session.GetInventoryItems().end()
        && has(0x32)->GetItemId()==0x1357, "authoritative slot reuse kept stale equipment");

    egg[8] = 4; // The selected server maps pet eggs to armor on the wire.
    egg[14] = 1;
    dispatch(egg, "active pet egg in a complete equipment snapshot");
    Require(g_session.m_petStatus.eggIndex == 100, "accepted equipment list did not publish the active egg");
    dispatch(normal, "normal snapshot preserving the equipment egg");
    Require(g_session.m_petStatus.eggIndex == 100 && has(100) != g_session.GetInventoryItems().end(),
        "opposite-category replacement cleared the retained egg");
    auto wrongEgg = egg;
    wrongEgg[4] = 99;
    dispatch(pair(wrongEgg, badEquipment), "malformed replacement with an active egg in the valid first row");
    Require(g_session.m_petStatus.eggIndex == 100 && has(99) == g_session.GetInventoryItems().end(),
        "malformed equipment snapshot retargeted the active pet egg");
    auto normalReusingEgg = normal;
    normalReusingEgg[4] = 100;
    dispatch(normalReusingEgg, "normal snapshot replacing the former egg's slot");
    Require(g_session.m_petStatus.eggIndex == -1 && has(100) != g_session.GetInventoryItems().end()
        && has(100)->GetItemId() == 0x1357, "slot reuse retained a reference to the removed egg");
    dispatch(egg, "restore the active egg");
    dispatch(emptyEquip, "empty equipment snapshot preserves the remembered egg identity");
    Require(g_session.m_petStatus.eggIndex == 100 && g_session.m_petStatus.eggItemId == 9001
        && has(100) == g_session.GetInventoryItems().end(),
        "empty equipment snapshot discarded the remembered egg identity");
    auto chosenEgg = egg;
    chosenEgg[6] = 0x5b; // Item 9051, outside the legacy discovery range.
    dispatch(chosenEgg, "egg from the server's explicit pet selection");
    g_session.m_petStatus.eggIndex = 100;
    g_session.m_petStatus.eggItemId = 9051;
    dispatch(normal, "preserve a known chosen egg during normal replacement");
    Require(g_session.m_petStatus.eggIndex == 100, "snapshot lost a chosen egg outside the discovery range");
    dispatch(equip, "equipment snapshot omits the known chosen egg");
    Require(g_session.m_petStatus.eggIndex == 100 && g_session.m_petStatus.eggItemId == 9051,
        "equipment replacement discarded an absent chosen egg identity");
    auto brokenReplacement = equip;
    brokenReplacement[4] = 100;
    dispatch(brokenReplacement, "different damaged equipment occupies the remembered egg slot");
    Require(g_session.m_petStatus.eggIndex == -1 && !g_session.m_petStatus.eggItemId,
        "equipment replacement transferred the remembered egg to a different damaged item");

    std::cout << "{\"case_id\":\"inventory_item_wire_fields_20080910\",\"contract_id\":\"PK09.04\",\"routes\":[\"02E8\",\"02D0\",\"013C\",\"00AC\"],\"normal_and_equip_fields\":true,\"category_replacement_both_orders\":true,\"malformed_atomicity\":true,\"empty_categories\":true,\"ammo_wear_refresh\":true,\"outcome\":\"PASS\"}" << std::endl;
}

void ItemCompositionResultReplay()
{
    CGameMode mode;
    auto* oldMode = SkillPacketReplayAccess::Current();
    const auto oldModeType = SkillPacketReplayAccess::CurrentType();
    SkillPacketReplayAccess::SetCurrent(&mode);
    CGameModePacketRouter router;
    RegisterDefaultGameModePacketHandlers(router);
    TestConnection input;
    const auto dispatch = [&](const std::vector<u8>& bytes) {
        Require(input.QueueBytes(bytes) && ProcessGameModePacketLoop(mode,input,router,1).packetsDispatched==1,
            "composition result did not dispatch");
    };
    ITEM_INFO card{};
    card.m_itemIndex=100;
    card.SetItemId(4001);
    card.m_num=2;
    card.m_itemType=6;
    card.m_location=2;
    ITEM_INFO equipment{};
    equipment.m_itemIndex=101;
    equipment.SetItemId(1201);
    equipment.m_num=1;
    equipment.m_isIdentified=1;
    equipment.m_itemType=5;
    g_session.SetInventoryItem(card);
    g_session.SetInventoryItem(equipment);
    ITEM_INFO otherCard = card;
    otherCard.m_itemIndex = 99;
    otherCard.SetItemId(4002);
    g_session.SetInventoryItem(otherCard);
    const std::vector<u8> success{0x7d,1,101,0,100,0,0};
    dispatch(success);
    Require(g_session.GetInventoryItemByIndex(100)->m_num==2, "unowned result consumed a card");
    auto* connection = CRagConnection::instance();
    connection->Disconnect();
    LoopbackPeer peer(*connection);
    ro::commerce::Command useCard;
    useCard.action = "use";
    useCard.index = card.m_itemIndex;
    Require(ro::commerce::Action(useCard)
        && peer.ReceiveExact(4)==std::vector<u8>({0x7a,1,100,0}),
        "Qt inventory card use with a weapon compatibility mask did not request the composition list");
    Require(!mode.SendMsg(CGameMode::GameMsg_RequestUseInventoryItem,99,0,0),
        "a second card replaced the outstanding composition list owner");
    dispatch({0x7b,1,6,0,101,0});
    auto* chooser=g_windowMgr.m_itemCompositionWnd;
    UIItemCompositionWnd::DisplayData display;
    Require(chooser && chooser->GetDisplayDataForQt(&display) && display.rows.size()==1
        && display.rows.front().itemIndex==101, "composition list did not display its equipment choice");
    dispatch({0x7b,1,8,0,101,0,101,0});
    Require(g_windowMgr.m_itemCompositionWnd==chooser && chooser->GetDisplayDataForQt(&display)
        && display.rows.size()==1, "duplicate list replaced the composition chooser");
    equipment.m_wearLocation=2;
    g_session.SetInventoryItem(equipment);
    chooser->OnLBtnDblClk(display.rows.front().x+8,display.rows.front().y+8);
    Require(g_windowMgr.m_itemCompositionWnd==chooser && !mode.m_pendingItemComposition.cardIndex,
        "rejected equipment selection closed the chooser");
    equipment.m_wearLocation=0;
    g_session.SetInventoryItem(equipment);
    chooser->OnLBtnDblClk(display.rows.front().x+8,display.rows.front().y+8);
    Require(!g_windowMgr.m_itemCompositionWnd && mode.m_pendingItemComposition.cardIndex==100
        && peer.ReceiveExact(6)==std::vector<u8>({0x7c,1,100,0,101,0}), "composition selection did not send card then equipment");
    dispatch({0x7d,1,99,0,100,0,0});
    dispatch({0x7d,1,101,0,100,0,2});
    Require(mode.m_pendingItemComposition.cardIndex==100, "unrelated result consumed the pending request");
    dispatch(success);
    dispatch(success);
    Require(!mode.m_pendingItemComposition.cardIndex && g_session.GetInventoryItemByIndex(100)->m_num==1
        && g_session.GetInventoryItemByIndex(101)->m_slot[0]==4001, "successful result was not applied exactly once");
    mode.m_pendingItemComposition={100,101,4001,1201,{4001,0,0,0}};
    equipment.SetItemId(1202);
    g_session.SetInventoryItem(equipment);
    dispatch(success);
    Require(g_session.GetInventoryItemByIndex(100)->m_num==1 && g_session.GetInventoryItemByIndex(101)->m_slot[0]==0,
        "composition result changed a replacement equipment row");

    mode.m_mapLoadingStage=CGameMode::MapLoading_SendLoadAck;
    Require(!mode.SendTimeSyncRequest(true),
        "time request was counted before load-end acknowledgment");
    mode.m_mapLoadingStage=CGameMode::MapLoading_None;
    Require(mode.SendTimeSyncRequest(true), "could not send the earlier time request");
    const auto& profile=ro::net::GetActiveMapGameplaySendProfile();
    const int tickLength=ro::net::IsLegacyMapGameplaySendProfile()?6:8;
    const auto expectTick = [&] {
        const auto bytes=peer.ReceiveExact(tickLength);
        Require((bytes[0] | (bytes[1]<<8))==profile.tickSend, "composition recovery sent the wrong time request");
    };
    expectTick();
    mode.m_pendingItemComposition={100,101,4001,1202,{}};
    Require(mode.SendTimeSyncRequest(false), "pending composition did not queue a time request");
    expectTick();
    dispatch({0x7f,0,1,0,0,0});
    Require(mode.m_pendingItemComposition.cardIndex==100, "older time reply retired the pending composition");
    dispatch({0x7f,0,2,0,0,0});
    Require(!mode.m_pendingItemComposition.cardIndex && g_session.GetInventoryItemByIndex(100)->m_num==1,
        "silent composition rejection did not release the request without consuming a card");
    Require(mode.SendMsg(CGameMode::GameMsg_RequestUseInventoryItem,100,0,0)
        && peer.ReceiveExact(4)==std::vector<u8>({0x7a,1,100,0}), "card use could not be retried after silent rejection");
    Require(mode.SendTimeSyncRequest(false), "pending composition list did not queue a time request");
    expectTick();
    dispatch({0x7f,0,3,0,0,0});
    Require(!mode.m_itemCompositionList.awaitingReply && !g_windowMgr.m_itemCompositionWnd,
        "silent composition list rejection did not release the card selection");
    dispatch({0x7b,1,6,0,101,0});
    Require(!g_windowMgr.m_itemCompositionWnd, "an unowned composition list created a chooser");
    Require(mode.SendMsg(CGameMode::GameMsg_RequestUseInventoryItem,100,0,0)
        && peer.ReceiveExact(4)==std::vector<u8>({0x7a,1,100,0}), "could not request a composition list after the fence");
    otherCard.m_itemIndex = 100;
    otherCard.m_num = 1;
    g_session.SetInventoryItem(otherCard);
    dispatch({0x7b,1,6,0,101,0});
    Require(!mode.m_itemCompositionList.awaitingReply && !g_windowMgr.m_itemCompositionWnd,
        "a composition list opened for a replacement card in the same slot");
    mode.ClearItemComposition();
    g_session.RemoveInventoryItem(99,2);
    g_session.RemoveInventoryItem(100,1);
    g_session.RemoveInventoryItem(101,1);
    ITEM_INFO typeOnlyCard = card;
    typeOnlyCard.SetItemId(65000);
    Require(!g_ttemmgr.IsCardItem(typeOnlyCard.GetItemId()), "native card fixture needs an item absent from the card table");
    g_session.SetInventoryItem(typeOnlyCard);
    UIItemWnd inventory;
    inventory.ResizeInventory(280, 120);
    inventory.SetShow(1);
    inventory.SetCurrentTab(2);
    UIItemWnd::DisplayData inventoryDisplay;
    Require(inventory.GetDisplayDataForQt(&inventoryDisplay), "native card fixture could not open inventory");
    const auto slot = std::find_if(inventoryDisplay.displaySlots.begin(), inventoryDisplay.displaySlots.end(),
        [&](const UIItemWnd::DisplaySlot& entry) { return entry.itemId == typeOnlyCard.GetItemId(); });
    Require(slot != inventoryDisplay.displaySlots.end(), "native card fixture could not find the type-6 card");
    const int x = slot->x + slot->width / 2;
    const int y = slot->y + slot->height / 2;
    inventory.OnMouseHover(x, y);
    inventory.OnLBtnDown(x, y);
    inventory.OnLBtnUp(x, y);
    inventory.OnLBtnDblClk(x, y);
    Require(mode.m_itemCompositionList.awaitingReply
        && peer.ReceiveExact(4)==std::vector<u8>({0x7a,1,100,0}),
        "native inventory double-click did not request composition for the type-6 card");
    mode.ClearItemComposition();
    g_session.RemoveInventoryItem(typeOnlyCard.m_itemIndex, typeOnlyCard.m_num);
    g_windowMgr.ClearChatEvents();
    connection->Disconnect();
    SkillPacketReplayAccess::Restore(oldMode,oldModeType);
}

void ItemRefineResultReplay()
{
    CGameMode mode;
    CGameModePacketRouter router;
    RegisterDefaultGameModePacketHandlers(router);
    TestConnection connection;
    const auto dispatch = [&](const std::vector<u8>& bytes, int count = 1) {
        Require(connection.QueueBytes(bytes), "refine result fixture could not queue frames");
        Require(ProcessGameModePacketLoop(mode, connection, router, count).packetsDispatched == count
            && !connection.BufferedBytes(), "refine result did not frame and dispatch");
    };
    ITEM_INFO seed{};
    seed.m_itemIndex = 87;
    seed.SetItemId(1201);
    seed.m_itemType = 5;
    seed.m_num = 1;
    seed.m_refiningLevel = 4;
    g_session.SetInventoryItem(seed);
    g_windowMgr.ClearChatEvents();
    const auto findItem = [] { return g_session.GetInventoryItemByIndex(87); };
    dispatch({0x88, 1, 0, 0, 87, 0, 5, 0});
    Require(findItem() && findItem()->m_refiningLevel == 5 && findItem()->m_num == 1,
        "refine success did not update the existing item");
    dispatch({0x88, 1, 2, 0, 87, 0, 3, 0});
    dispatch({0x88, 1, 3, 0, 87, 0, 7, 0});
    dispatch({0x88, 1, 0, 0, 87, 0, 0, 1});
    Require(findItem() && findItem()->m_refiningLevel == 3,
        "downgrade or invalid refine result changed the wrong value");
    dispatch({0x88, 1, 1, 0, 87, 0, 0, 0});
    Require(findItem() && findItem()->m_refiningLevel == 0 && g_windowMgr.GetChatEvents().size() == 2,
        "refine failure removed an item or result notices differed");
    dispatch({0xaf, 0, 87, 0, 1, 0, 0x88, 1, 0, 0, 87, 0, 6, 0}, 2);
    Require(!findItem(), "refine result resurrected an absent item after removal");
    dispatch({0xd4, 2, 87, 0, 1, 0, 0xb1, 4, 1, 0, 6, 0, 0, 0, 0,
        0, 0, 0, 0, 2, 0, 5, 0, 0, 0, 0, 0, 0, 0});
    Require(findItem() && findItem()->m_refiningLevel == 6 && findItem()->GetItemId() == 1201,
        "authoritative add did not restore the refined item after removal");
    g_session.RemoveInventoryItem(87, 1);
    g_windowMgr.ClearChatEvents();
}

void ProductionResultReplay()
{
    CGameMode mode;
    CWorld world;
    CPlayer player;
    mode.m_world = &world;
    world.m_player = &player;
    auto* oldMode = SkillPacketReplayAccess::Current();
    const auto oldModeType = SkillPacketReplayAccess::CurrentType();
    const auto oldEffects = g_session.m_isEffectOn;
    SkillPacketReplayAccess::SetCurrent(&mode);
    g_session.m_isEffectOn = true;
    CGameModePacketRouter router;
    RegisterDefaultGameModePacketHandlers(router);
    TestConnection connection;
    const auto receive = [&](u8 result) {
        Require(connection.QueueBytes({0x8f, 1, result, 0, 0xb1, 4})
            && ProcessGameModePacketLoop(mode, connection, router, 1).packetsDispatched == 1
            && !connection.BufferedBytes(), "production result did not frame and dispatch");
    };
    const auto effectCount = [&](int id) {
        return std::count_if(player.m_effectList.begin(), player.m_effectList.end(), [=](const CRagEffect* effect) {
            return effect && effect->GetEffectType() == id;
        });
    };
    const auto inventorySize = g_session.GetInventoryItems().size();
    const auto noticeCount = g_windowMgr.GetChatEvents().size();
    const std::array<int, 8> expectedEffects{154, 155, 305, 306, 306, 306, 306, 306};
    for (u8 result = 0; result < expectedEffects.size(); ++result) {
        const int expected = expectedEffects[result];
        receive(result);
        Require(player.m_effectList.size() == 1 && effectCount(expected) == 1,
            "production result used the wrong effect for code " + std::to_string(result));
        player.RemoveEffectById(expected);
    }
    receive(8);
    Require(player.m_effectList.empty(), "unsupported production result launched an effect");

    for (const u8 result : {0, 1, 2, 3, 2, 3}) receive(result);
    Require(player.m_effectList.size() == 4 && effectCount(154) == 1 && effectCount(155) == 1
        && effectCount(305) == 1 && effectCount(306) == 1,
        "production result effects did not match reference selection and replacement");
    g_session.m_isEffectOn = false;
    receive(0);
    receive(1);
    receive(2);
    receive(3);
    Require(player.m_effectList.size() == 4 && effectCount(154) == 2 && effectCount(155) == 2
        && effectCount(305) == 0 && effectCount(306) == 0
        && g_session.GetInventoryItems().size() == inventorySize && g_windowMgr.GetChatEvents().size() == noticeCount,
        "effects-off production result lost ordinary feedback, retained potion effects, or altered inventory or chat");
    g_session.m_isEffectOn = oldEffects;
    SkillPacketReplayAccess::Restore(oldMode, oldModeType);
    mode.m_world = nullptr;
}

void ProductionSelectionReplay()
{
    CGameMode mode;
    auto* oldMode = SkillPacketReplayAccess::Current();
    const auto oldModeType = SkillPacketReplayAccess::CurrentType();
    SkillPacketReplayAccess::SetCurrent(&mode);
    CGameModePacketRouter router;
    RegisterDefaultGameModePacketHandlers(router);
    TestConnection input;
    auto* connection = CRagConnection::instance();
    connection->Disconnect();
    LoopbackPeer peer(*connection);
    const std::vector<u8> list{0x8d, 1, 12, 0, 0xb1, 4, 0, 0, 0, 0, 0, 0};
    const auto receive = [&](const std::vector<u8>& bytes) {
        Require(input.QueueBytes(bytes) && ProcessGameModePacketLoop(mode, input, router, 1).packetsDispatched == 1,
            "crafting list did not dispatch");
    };
    receive(list);
    auto* window = g_windowMgr.m_skillSelectWnd;
    Require(window && window->IsProductionSelection(), "crafting list did not open its chooser");
    receive({0x8d, 1, 5, 0, 0});
    Require(g_windowMgr.m_skillSelectWnd == window, "malformed crafting list replaced the chooser");
    window->HandleKeyDown(VK_DOWN);
    window->HandleKeyDown(VK_RETURN);
    Require(g_windowMgr.m_skillSelectWnd == window
        && SelectSocket(peer.peer.value, true, false, std::chrono::milliseconds(30)) == 0,
        "choosing a recipe sent a request before confirmation");
    window->HandleKeyDown(VK_RETURN);
    Require(!g_windowMgr.m_skillSelectWnd
        && peer.ReceiveExact(10) == std::vector<u8>{0x8e, 1, 0xb1, 4, 0, 0, 0, 0, 0, 0},
        "crafting confirmation did not send the selected recipe");
    ITEM_INFO material{};
    material.m_itemIndex = 99;
    material.SetItemId(1000);
    material.m_num = 2;
    g_session.SetInventoryItem(material);
    material.m_itemIndex = 98;
    material.SetItemId(994);
    material.m_num = 1;
    g_session.SetInventoryItem(material);
    material.m_itemIndex = 97;
    material.SetItemId(995);
    g_session.SetInventoryItem(material);
    receive(list);
    window = g_windowMgr.m_skillSelectWnd;
    window->HandleKeyDown(VK_DOWN);
    window->HandleKeyDown(VK_RETURN);
    UISkillSelectWnd::DisplayData display;
    Require(window->GetDisplayDataForQt(&display) && display.materialSlots.size() == 3,
        "weapon production confirmation did not show three material slots");
    const auto drop = [&](unsigned int index, unsigned int id) {
        mode.m_dragType = static_cast<int>(DragType::ShortcutItem);
        mode.m_dragInfo = {};
        mode.m_dragInfo.type = mode.m_dragType;
        mode.m_dragInfo.source = static_cast<int>(DragSource::InventoryWindow);
        mode.m_dragInfo.itemIndex = index;
        mode.m_dragInfo.itemId = id;
        g_windowMgr.OnLBtnUp(display.materialSlots[0].x + 8, display.materialSlots[0].y + 8);
    };
    drop(98, 994);
    drop(97, 995);
    drop(99, 994);
    drop(99, 1000);
    drop(99, 1000);
    Require(window->GetDisplayDataForQt(&display) && display.materialSlots[0].itemId == 994
        && display.materialSlots[1].itemId == 1000 && display.materialSlots[2].itemId == 1000,
        "optional slots did not reject the second element and stale item while accepting duplicate crumbs");
    receive({0x8d, 1, 4, 0});
    Require(g_windowMgr.m_skillSelectWnd == window && g_windowMgr.m_roomMessageBox
        && g_windowMgr.m_roomMessageBox->GetMessageId() == 424
        && window->GetDisplayDataForQt(&display) && display.productionConfirmation
        && display.materialSlots.size() == 3 && display.materialSlots[0].itemId == 994
        && display.materialSlots[1].itemId == 1000 && display.materialSlots[2].itemId == 1000
        && SelectSocket(peer.peer.value, true, false, std::chrono::milliseconds(30)) == 0,
        "empty production list discarded the confirmation or its staged materials");
    g_windowMgr.m_roomMessageBox->Close();
    g_session.RemoveInventoryItem(99, 1);
    window->HandleKeyDown(VK_RETURN);
    Require(g_windowMgr.m_skillSelectWnd == window && window->GetDisplayDataForQt(&display)
        && display.materialSlots[1].itemId == 1000 && display.materialSlots[2].itemId == 0
        && SelectSocket(peer.peer.value, true, false, std::chrono::milliseconds(30)) == 0,
        "confirmation did not clear an unavailable material and wait for a fresh confirmation");
    g_windowMgr.OnLBtnDown(display.materialSlots[0].x + 8, display.materialSlots[0].y + 8);
    g_windowMgr.OnLBtnUp(window->m_x + window->m_w + 1, window->m_y);
    Require(window->GetDisplayDataForQt(&display) && display.materialSlots[0].itemId == 0
        && display.materialSlots[1].itemId == 1000 && g_session.GetInventoryItemByIndex(98)->m_num == 1,
        "dragging out a material did not clear only its slot");
    window->HandleKeyDown(VK_RETURN);
    Require(!g_windowMgr.m_skillSelectWnd && g_session.GetInventoryItemByIndex(99)->m_num == 1
        && peer.ReceiveExact(10) == std::vector<u8>{0x8e, 1, 0xb1, 4, 0, 0, 0xe8, 3, 0, 0},
        "optional crafting materials did not preserve slot order and inventory counts");
    g_session.RemoveInventoryItem(99, 1);
    g_session.RemoveInventoryItem(98, 1);
    g_session.RemoveInventoryItem(97, 1);
    for (const u16 productId : {994, 998, 1000}) {
        receive({0x8d, 1, 12, 0, static_cast<u8>(productId), static_cast<u8>(productId >> 8),
            0, 0, 0, 0, 0, 0});
        window = g_windowMgr.m_skillSelectWnd;
        Require(window != nullptr, "ore processing offer did not open");
        window->HandleKeyDown(VK_DOWN);
        window->HandleKeyDown(VK_RETURN);
        Require(window->GetDisplayDataForQt(&display) && display.productionConfirmation
            && display.materialSlots.empty(), "ore processing displayed optional weapon materials");
        window->HandleKeyDown(VK_ESCAPE);
        Require(!g_windowMgr.m_skillSelectWnd
            && peer.ReceiveExact(10) == std::vector<u8>{0x8e, 1, 0, 0, 0, 0, 0, 0, 0, 0},
            "production confirmation cancellation did not send a zero recipe and close");
    }
    receive(list);
    g_windowMgr.m_skillSelectWnd->HandleKeyDown(VK_ESCAPE);
    Require(!g_windowMgr.m_skillSelectWnd
        && peer.ReceiveExact(10) == std::vector<u8>{0x8e, 1, 0, 0, 0, 0, 0, 0, 0, 0},
        "crafting cancellation did not send a zero recipe");
    receive({0x8d, 1, 4, 0});
    Require(g_windowMgr.m_roomMessageBox && g_windowMgr.m_roomMessageBox->GetMessageId() == 424,
        "empty crafting list did not show the reference notice");
    g_windowMgr.m_roomMessageBox->Close();
    connection->Disconnect();
    SkillPacketReplayAccess::Restore(oldMode, oldModeType);
}

void WeaponRefineSelectionReplay()
{
    CGameMode mode;
    auto* oldMode = SkillPacketReplayAccess::Current();
    const auto oldModeType = SkillPacketReplayAccess::CurrentType();
    SkillPacketReplayAccess::SetCurrent(&mode);
    CGameModePacketRouter router;
    RegisterDefaultGameModePacketHandlers(router);
    TestConnection input;
    auto* connection = CRagConnection::instance();
    connection->Disconnect();
    LoopbackPeer peer(*connection);
    const auto receive = [&](const std::vector<u8>& bytes) {
        Require(input.QueueBytes(bytes) && ProcessGameModePacketLoop(mode, input, router, 1).packetsDispatched == 1,
            "weapon refine frame did not dispatch");
    };
    ITEM_INFO weapon{};
    weapon.SetItemId(1201);
    weapon.m_itemIndex = 101;
    weapon.m_refiningLevel = 4;
    weapon.m_slot[0] = 0x1001;
    weapon.m_num = 1;
    g_session.SetInventoryItem(weapon);
    const std::vector<u8> list{0x21, 2, 17, 0, 101, 0, 0xb1, 4, 4, 1, 0x10, 0, 0, 0, 0, 0, 0};
    receive(list);
    auto* menu = g_windowMgr.m_skillSelectWnd;
    Require(menu && menu->IsCraftingSelection(), "weapon refine list did not open a chooser");
    auto malformed = list;
    malformed[4] = 102;
    receive(malformed);
    Require(g_windowMgr.m_skillSelectWnd == menu, "invalid refine index replaced the chooser");
    menu->HandleKeyDown(VK_DOWN);
    receive({0x21, 2, 4, 0});
    Require(g_windowMgr.m_skillSelectWnd == menu && g_windowMgr.m_roomMessageBox
        && g_windowMgr.m_roomMessageBox->GetMessageId() == 424,
        "empty weapon refine reply discarded the existing chooser");
    g_windowMgr.m_roomMessageBox->Dismiss();
    auto replacement = weapon;
    replacement.m_refiningLevel = 5;
    g_session.SetInventoryItem(replacement);
    menu->HandleKeyDown(VK_RETURN);
    Require(g_windowMgr.m_skillSelectWnd == menu
        && SelectSocket(peer.peer.value, true, false, std::chrono::milliseconds(30)) == 0,
        "weapon refine selected a stale refine level");
    replacement = weapon;
    replacement.m_slot[0] = 0x1002;
    g_session.SetInventoryItem(replacement);
    menu->HandleKeyDown(VK_RETURN);
    Require(g_windowMgr.m_skillSelectWnd == menu
        && SelectSocket(peer.peer.value, true, false, std::chrono::milliseconds(30)) == 0,
        "weapon refine selected a replacement with different cards");
    g_session.SetInventoryItem(weapon);
    menu->HandleKeyDown(VK_RETURN);
    Require(!g_windowMgr.m_skillSelectWnd
        && peer.ReceiveExact(6) == std::vector<u8>{0x22, 2, 101, 0, 0, 0},
        "weapon refine selection did not send the full inventory index");
    receive(list);
    g_windowMgr.m_skillSelectWnd->HandleKeyDown(VK_ESCAPE);
    Require(!g_windowMgr.m_skillSelectWnd
        && peer.ReceiveExact(6) == std::vector<u8>{0x22, 2, 255, 255, 255, 255},
        "weapon refine cancellation did not send index -1");
    g_windowMgr.ClearChatEvents();
    for (u8 result : {0, 1, 2, 3, 4}) receive({0x23, 2, result, 0, 0, 0, 0xb1, 4});
    const auto& notices = g_windowMgr.GetChatEvents();
    Require(notices.size() == 4 && notices[0].color == 0x00ffff00
        && notices[1].color == 0x00cdcd00 && notices[2].color == 0x00c8c8ff
        && notices[0].text != notices[1].text
        && notices[2].text != notices[3].text && g_session.GetInventoryItemByIndex(101)->m_refiningLevel == 4,
        "weapon refine notices differed or changed the item without an inventory packet");

    const std::vector<u8> remove{0xaf, 0, 101, 0, 1, 0};
    receive(remove);
    receive({0x23, 2, 0, 0, 0, 0, 0xb1, 4});
    Require(!g_session.GetInventoryItemByIndex(101),
        "0223 success recreated the weapon before the inventory snapshot");
    receive({0xd0, 2, 30, 0, 101, 0, 0xb1, 4, 5, 1, 2, 0, 0, 0,
        0, 5, 1, 0x10, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0});
    receive({0x88, 1, 0, 0, 101, 0, 5, 0});
    Require(g_session.GetInventoryItemByIndex(101)
        && g_session.GetInventoryItemByIndex(101)->m_refiningLevel == 5,
        "authoritative refresh did not restore the upgraded weapon");
    receive({0x23, 2, 1, 0, 0, 0, 0xb1, 4});
    Require(g_session.GetInventoryItemByIndex(101)
        && g_session.GetInventoryItemByIndex(101)->m_refiningLevel == 5,
        "0223 failure changed the weapon before the authoritative result");
    receive({0x88, 1, 1, 0, 101, 0, 0, 0});
    receive(remove);
    Require(!g_session.GetInventoryItemByIndex(101), "authoritative failure did not remove the weapon");
    receive({0x21, 2, 4, 0});
    Require(g_windowMgr.m_roomMessageBox && g_windowMgr.m_roomMessageBox->GetMessageId() == 424,
        "empty weapon refine list did not show the reference notice");
    mode.ClearCraftingSelection();
    g_windowMgr.ClearChatEvents();
    connection->Disconnect();
    SkillPacketReplayAccess::Restore(oldMode, oldModeType);
}

void ItemRepairSelectionReplay()
{
    SetCase("item_repair_selection_lifecycle", "PK35.03", "selected-01fc-01fd-01fe",
        "production repair offer, chooser submission and result routing");
    CGameMode mode;
    auto* oldMode = SkillPacketReplayAccess::Current();
    const auto oldModeType = SkillPacketReplayAccess::CurrentType();
    SkillPacketReplayAccess::SetCurrent(&mode);
    CGameModePacketRouter router;
    RegisterDefaultGameModePacketHandlers(router);
    TestConnection input;
    auto* connection = CRagConnection::instance();
    connection->Disconnect();
    LoopbackPeer peer(*connection);
    const auto receive = [&](const std::vector<u8>& bytes) {
        Require(input.QueueBytes(bytes) && ProcessGameModePacketLoop(mode, input, router, 1).packetsDispatched == 1,
            "item repair frame did not dispatch");
    };
    const std::vector<u8> list{0xfc, 1, 17, 0, 0, 0, 0xb1, 4, 4, 0x11, 0x22, 0x33, 0x44, 0, 0, 0, 0};
    receive(list);
    auto* menu = g_windowMgr.m_skillSelectWnd;
    Require(menu && menu->IsCraftingSelection(), "repair list rejected raw slot zero");
    auto malformed = list;
    malformed[4] = 100;
    receive(malformed);
    Require(g_windowMgr.m_skillSelectWnd == menu, "bad repair slot replaced the active chooser");
    menu->HandleKeyDown(VK_DOWN);
    menu->HandleKeyDown(VK_RETURN);
    Require(!g_windowMgr.m_skillSelectWnd && peer.ReceiveExact(15) == std::vector<u8>{
        0xfd, 1, 0, 0, 0xb1, 4, 4, 0x11, 0x22, 0x33, 0x44, 0, 0, 0, 0},
        "repair selection did not echo the full offered target row");
    receive(list);
    g_windowMgr.m_skillSelectWnd->HandleKeyDown(VK_ESCAPE);
    Require(!g_windowMgr.m_skillSelectWnd && peer.ReceiveExact(15) == std::vector<u8>{
        0xfd, 1, 0xff, 0xff, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0},
        "repair cancel did not send the selected sentinel");

    receive(list);
    menu = g_windowMgr.m_skillSelectWnd;
    menu->HandleKeyDown(VK_DOWN);
    // The selected server sends a skill failure for an empty target inventory.
    // The original client's header-only branch presents a notice over the current chooser.
    receive({0xfc, 1, 4, 0});
    Require(g_windowMgr.m_skillSelectWnd == menu && g_windowMgr.m_roomMessageBox
        && g_windowMgr.m_roomMessageBox->GetMessageId() == 424,
        "header-only repair list replaced the chooser or lost the reference notice");
    g_windowMgr.DeleteWindow(g_windowMgr.m_roomMessageBox);
    const std::vector<u8> replacement{0xfc, 1, 30, 0,
        0, 0, 0xb2, 4, 2, 0, 0, 0, 0, 0, 0, 0, 0,
        99, 0, 0xb3, 4, 7, 0x12, 0x34, 0x56, 0x78, 0, 0, 0xab, 0xcd};
    const std::vector<u8> prefix(replacement.begin(), replacement.end() - 1);
    Require(input.QueueBytes(prefix) && ProcessGameModePacketLoop(mode, input, router, 1).packetsDispatched == 0
        && g_windowMgr.m_skillSelectWnd == menu, "fragmented repair list changed the active offer");
    receive({replacement.back()});
    menu = g_windowMgr.m_skillSelectWnd;
    Require(menu && menu->IsCraftingSelection(), "complete repair list did not replace the offer");
    menu->HandleKeyDown(VK_RETURN);
    Require(SelectSocket(peer.peer.value, true, false, std::chrono::milliseconds(30)) == 0,
        "the replacement repair list preserved the old selection");
    menu->HandleKeyDown(VK_DOWN);
    menu->HandleKeyDown(VK_DOWN);
    menu->HandleKeyDown(VK_RETURN);
    Require(!g_windowMgr.m_skillSelectWnd && peer.ReceiveExact(15) == std::vector<u8>{
        0xfd, 1, 99, 0, 0xb3, 4, 7, 0x12, 0x34, 0x56, 0x78, 0, 0, 0xab, 0xcd},
        "repair slot 99 did not echo the latest offer");

    g_session.ClearInventoryItems();
    const std::vector<u8> equipment{0xd0, 2, 30, 0, 2, 0, 0xb1, 4, 5, 1, 2, 0, 0, 0,
        1, 4, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0};
    receive(equipment);
    g_windowMgr.ClearChatEvents();
    receive({0xfe, 1, 2, 0, 0});
    receive({0xfe, 1, 2, 0, 1});
    receive({0xfe, 1, 2, 0, 2});
    const auto& notices = g_windowMgr.GetChatEvents();
    Require(notices.size() == 2 && notices[0].color == 0x00ffff00 && notices[1].color == 0xff
        && g_session.GetInventoryItemByIndex(2) && g_session.GetInventoryItemByIndex(2)->m_isDamaged,
        "repair result changed a potentially unrelated local item or produced incorrect notices");
    auto repaired = equipment;
    repaired[14] = 0;
    // The selected server publishes the owner's equipment list before their repair result.
    g_windowMgr.ClearChatEvents();
    receive(repaired);
    receive({0xfe, 1, 2, 0, 0});
    Require(g_session.GetInventoryItemByIndex(2) && !g_session.GetInventoryItemByIndex(2)->m_isDamaged,
        "owner's success result did not preserve the authoritative repaired state");
    Require(g_windowMgr.GetChatEvents().size() == 1 && g_windowMgr.GetChatEvents()[0].color == 0x00ffff00,
        "item owner did not see success after the authoritative equipment refresh");
    g_session.RemoveInventoryItem(2, 1);
    g_windowMgr.ClearChatEvents();
    connection->Disconnect();

    receive(list);
    menu = g_windowMgr.m_skillSelectWnd;
    Require(menu && menu->IsCraftingSelection(), "offline repair offer did not open a chooser");
    menu->HandleKeyDown(VK_DOWN);
    menu->HandleKeyDown(VK_RETURN);
    Require(g_windowMgr.m_skillSelectWnd == menu, "failed repair selection discarded its offer");
    menu->HandleKeyDown(VK_ESCAPE);
    Require(g_windowMgr.m_skillSelectWnd == menu, "failed repair cancellation discarded its offer");
    LoopbackPeer retry(*connection);
    menu->HandleKeyDown(VK_RETURN);
    Require(!g_windowMgr.m_skillSelectWnd && retry.ReceiveExact(15) == std::vector<u8>{
        0xfd, 1, 0, 0, 0xb1, 4, 4, 0x11, 0x22, 0x33, 0x44, 0, 0, 0, 0},
        "repair selection retry did not echo the retained row");
    connection->Disconnect();
    SkillPacketReplayAccess::Restore(oldMode, oldModeType);
    std::cout << "{\"case_id\":\"item_repair_selection_lifecycle\",\"contract_id\":\"PK35.03\","
        "\"failed_send_retry\":true,\"outcome\":\"PASS\"}" << std::endl;
}

void InactiveStoragePasswordReplay()
{
    CGameMode mode;
    CGameModePacketRouter router;
    RegisterDefaultGameModePacketHandlers(router);
    TestConnection input;
    auto* connection = CRagConnection::instance();
    connection->Disconnect();
    LoopbackPeer peer(*connection);
    g_session.CloseStorage();
    g_windowMgr.ClearChatEvents();

    const std::vector<u8> frames{
        0x3a, 2, 2, 0,       // Unknown challenge.
        0x3a, 2, 1, 0,       // Protected challenge.
        0x3c, 2, 6, 0, 0, 0, // Unsolicited successful check.
        0x3c, 2, 8, 0, 2, 0, // Penalty result.
    };
    Require(input.QueueBytes(frames) && ProcessGameModePacketLoop(mode, input, router, 4).packetsDispatched == 4
        && !input.BufferedBytes(), "inactive storage password frames did not drain in order");
    Require(g_windowMgr.GetChatEvents().size() == 1 && !g_session.IsStorageOpen()
        && SelectSocket(peer.peer.value, true, false, std::chrono::milliseconds(30)) == 0,
        "inactive storage password frames changed storage state or emitted a reply");

    g_windowMgr.ClearChatEvents();
    connection->Disconnect();
}

void CookingSelectionReplay()
{
    CGameMode mode;
    auto* oldMode = SkillPacketReplayAccess::Current();
    const auto oldModeType = SkillPacketReplayAccess::CurrentType();
    SkillPacketReplayAccess::SetCurrent(&mode);
    CGameModePacketRouter router;
    RegisterDefaultGameModePacketHandlers(router);
    TestConnection input;
    auto* connection = CRagConnection::instance();
    connection->Disconnect();
    LoopbackPeer peer(*connection);
    const auto receive = [&](const std::vector<u8>& bytes) {
        Require(input.QueueBytes(bytes) && ProcessGameModePacketLoop(mode, input, router, 1).packetsDispatched == 1
            && !input.BufferedBytes(), "cooking list did not frame and dispatch");
    };
    const std::vector<u8> list{0x5a, 2, 10, 0, 1, 0, 0xad, 0x2e, 0xae, 0x2e};
    receive(list);
    auto* menu = g_windowMgr.m_skillSelectWnd;
    Require(menu && menu->IsCraftingSelection(), "cooking list did not open its chooser");
    receive({0x5a, 2, 7, 0, 1, 0, 0xad});
    receive({0x5a, 2, 8, 0, 4, 0, 0xad, 0x2e});
    Require(g_windowMgr.m_skillSelectWnd == menu, "partial row or unsupported cooking type replaced the chooser");
    menu->HandleKeyDown(VK_DOWN);
    menu->HandleKeyDown(VK_DOWN);
    menu->HandleKeyDown(VK_RETURN);
    Require(!g_windowMgr.m_skillSelectWnd && peer.ReceiveExact(6) == std::vector<u8>{0x5b, 2, 1, 0, 0xae, 0x2e},
        "cooking selection did not send the selected product and make type");
    receive({0x5a, 2, 6, 0, 1, 0});
    menu = g_windowMgr.m_skillSelectWnd;
    Require(menu, "empty cooking list did not open the reference chooser");
    menu->HandleKeyDown(VK_RETURN);
    Require(g_windowMgr.m_skillSelectWnd == menu
        && SelectSocket(peer.peer.value, true, false, std::chrono::milliseconds(30)) == 0,
        "empty cooking list sent a product on confirmation");
    menu->HandleKeyDown(VK_ESCAPE);
    Require(!g_windowMgr.m_skillSelectWnd && peer.ReceiveExact(6) == std::vector<u8>{0x5b, 2, 1, 0, 0xff, 0xff},
        "cooking cancel did not send the reference sentinel");
    for (const u8 type : {5, 6, 7, 8}) {
        receive({0x5a, 2, 8, 0, 1, 0, 0xad, 0x2e});
        receive({0x5a, 2, 8, 0, type, 0, 0xae, 0x2e});
        menu = g_windowMgr.m_skillSelectWnd;
        Require(menu && menu->IsCraftingSelection(), "server cooking variant did not open its chooser");
        menu->HandleKeyDown(VK_DOWN);
        menu->HandleKeyDown(VK_RETURN);
        Require(!g_windowMgr.m_skillSelectWnd && peer.ReceiveExact(6) == std::vector<u8>{0x5b, 2, type, 0, 0xae, 0x2e},
            "cooking variant selection did not echo the latest type and product");
        receive({0x5a, 2, 6, 0, type, 0});
        menu = g_windowMgr.m_skillSelectWnd;
        Require(menu, "empty server cooking variant did not open its chooser");
        menu->HandleKeyDown(VK_ESCAPE);
        Require(!g_windowMgr.m_skillSelectWnd && peer.ReceiveExact(6) == std::vector<u8>{0x5b, 2, type, 0, 0xff, 0xff},
            "cooking variant cancel did not preserve its make type");
    }

    // The selected server walks a 300-entry production database.
    receive(list);
    menu = g_windowMgr.m_skillSelectWnd;
    std::vector<u8> fullList{0x5a, 2, 0x5e, 2, 6, 0};
    for (u16 product = 0x2ead; product <= 0x2fd8; ++product) {
        fullList.push_back(static_cast<u8>(product));
        fullList.push_back(static_cast<u8>(product >> 8));
    }
    const std::vector<u8> prefix(fullList.begin(), fullList.end() - 1);
    Require(input.QueueBytes(prefix) && ProcessGameModePacketLoop(mode, input, router, 1).packetsDispatched == 0
        && g_windowMgr.m_skillSelectWnd == menu, "partial server-limit list replaced the active chooser");
    receive({fullList.back()});
    menu = g_windowMgr.m_skillSelectWnd;
    Require(menu && menu->IsCraftingSelection(), "server-limit cooking list did not open its chooser");
    for (int row = 0; row < 300; ++row) menu->HandleKeyDown(VK_DOWN);

    auto oversized = fullList;
    oversized[2] = 0x60;
    oversized.insert(oversized.end(), {0xd9, 0x2f});
    receive(oversized);
    auto invalidProduct = fullList;
    invalidProduct[invalidProduct.size() - 2] = 0xff;
    invalidProduct.back() = 0xff;
    receive(invalidProduct);
    Require(g_windowMgr.m_skillSelectWnd == menu, "invalid replacement closed the full cooking chooser");
    menu->HandleKeyDown(VK_RETURN);
    Require(!g_windowMgr.m_skillSelectWnd && peer.ReceiveExact(6) == std::vector<u8>{0x5b, 2, 6, 0, 0xd8, 0x2f},
        "the last valid recipe was lost after a rejected replacement");

    connection->Disconnect();
    SkillPacketReplayAccess::Restore(oldMode, oldModeType);
}
