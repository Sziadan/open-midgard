    {
        CWorld world;CGameActor actor;actor.m_gid=0x112233;actor.m_job=1002;actor.m_headType=100;
        world.RegisterActor(&actor);
        const auto original=std::vector<UIWindow*>(g_windowMgr.m_children.begin(),g_windowMgr.m_children.end());
        struct RestorePetContext {
            CGameMode& mode;CWorld& world;CGameActor& actor;CWorld* previousWorld;
            ro::pet::Status pet=g_session.m_petStatus;SubChatWindowInfo info=g_windowMgr.m_petInfoWindowInfo;
            std::list<ITEM_INFO> inventory=g_session.GetInventoryItems();std::vector<int> ids;
            std::string whisper;u32 target;std::vector<UIWindow*> roots;
            ~RestorePetContext(){
                while(true){auto it=std::find_if(g_windowMgr.m_children.begin(),g_windowMgr.m_children.end(),[&](UIWindow* p){return std::find(roots.begin(),roots.end(),p)==roots.end();});if(it==g_windowMgr.m_children.end())break;g_windowMgr.DeleteWindow(*it);}
                mode.m_world=previousWorld;mode.m_menuIdList=ids;mode.m_menuTargetAID=target;mode.m_lastWhisperMenuCharacterName=whisper;
                world.UnregisterActor(&actor);g_session.m_petStatus=pet;g_windowMgr.m_petInfoWindowInfo=info;
                g_session.ClearInventoryItems();for(const auto& item:inventory)g_session.SetInventoryItem(item);
            }
        } restore{mode,world,actor,mode.m_world,g_session.m_petStatus,g_windowMgr.m_petInfoWindowInfo,g_session.GetInventoryItems(),mode.m_menuIdList,mode.m_lastWhisperMenuCharacterName,mode.m_menuTargetAID,original};
        mode.m_world=&world;auto& pet=g_session.m_petStatus;pet={};pet.actorId=actor.m_gid;pet.job=1002;pet.name="Poring";
        Require(!g_windowMgr.m_petInfoWnd && !g_windowMgr.m_chatRoomMenuWnd,"pet context fixture needs fresh owners");
        const auto open=[&](){Require(mode.OpenPetContextMenu(&actor,123,234),"actual owned pet context producer failed");};
        const auto ExpectFrame=[&](decltype(peer.peer.value),std::initializer_list<u8> expected){Require(peer.ReceiveExact(expected.size())==std::vector<u8>(expected),"pet context request frame differs");};
        const auto select=[&](int row){open();auto* menu=g_windowMgr.m_chatRoomMenuWnd;g_windowMgr.OnLBtnDown(menu->m_x+3,menu->GetItemRect(row).top+2);g_windowMgr.OnLBtnUp(menu->m_x+3,menu->GetItemRect(row).top+2);};
        open();auto* menu=g_windowMgr.m_chatRoomMenuWnd;
        Require(g_windowMgr.HasNativePopupAtPoint(menu->m_x + 3, menu->m_y + 3)
            && !g_windowMgr.IsChatAuxiliaryAtPoint(menu->m_x + 3, menu->m_y + 3),
            "shared actor popup must keep native pointer ownership");
        Require(mode.m_menuIdList==std::vector<int>({33,29,30,32,31}) && menu->GetItems().size()==5
            && menu->m_x==124 && menu->m_y==235 && menu->m_h==118 && mode.m_menuTargetAID==actor.m_gid,
            "source pet menu rows/order/position/target differ");
        Require(menu->GetItems()[0].label=="Pet Info" && menu->GetItems()[3].label=="Accessory Off","pet context labels differ");
        menu->OnLBtnUp(menu->m_x-1,menu->m_y);Require(g_windowMgr.m_chatRoomMenuWnd==menu,"outside release closed source menu");
        for(int i=0;i<5;++i){
            const auto row=menu->GetItemRect(i);
            Require(row.bottom-row.top==22 && menu->GetItemIndexAtPoint(row.left+8,row.top+11)==i,
                "compact menu painted row and native hit index differ");
        }
        Require(menu->GetItemIndexAtPoint(menu->m_x+8,menu->m_y+1)==-1
            && menu->GetItemIndexAtPoint(menu->m_x+8,menu->m_y+menu->m_h-1)==-1,
            "compact menu padding activates an action");
        const auto client=g_windowMgr.GetChatClientRect();
        g_windowMgr.RetireActorMenus(actor.m_gid+1);
        Require(g_windowMgr.m_chatRoomMenuWnd==menu,"another actor's disappearance closed the popup");
        g_windowMgr.RetireActorMenus(actor.m_gid);
        Require(!g_windowMgr.m_chatRoomMenuWnd,"vanished actor retained an actionable popup");
        open();menu=g_windowMgr.m_chatRoomMenuWnd;
        g_windowMgr.OnKeyDown(VK_DOWN);
        Require(menu->GetHoverIndex()==0,"actor popup keyboard did not select its first action");
        g_windowMgr.OnKeyDown(VK_ESCAPE);
        Require(!g_windowMgr.m_chatRoomMenuWnd,"Escape did not dismiss actor popup");
        Require(mode.OpenPetContextMenu(&actor,client.right-1,client.bottom-1),"edge popup failed");
        menu=g_windowMgr.m_chatRoomMenuWnd;
        Require(menu->m_x>=0 && menu->m_y>=0 && menu->m_x+menu->m_w<=client.right
            && menu->m_y+menu->m_h<=client.bottom,"actor popup and its native hit region escape viewport");
        select(0);ExpectFrame(peer.peer.value,{0xa1,0x01,0});Require(g_windowMgr.m_petInfoWnd && !g_windowMgr.m_chatRoomMenuWnd,"info menu did not request0 before creating owner");
        select(0);ExpectFrame(peer.peer.value,{0xa1,0x01,0});Require(!g_windowMgr.m_petInfoWnd,"info toggle did not retire existing owner");
        select(1);Require(g_windowMgr.m_roomMessageBox && g_windowMgr.m_roomMessageBox->GetMessageId()==601,"actor feed lacks confirmation without PetInfo");
        Require(!mode.OpenPetContextMenu(&actor,0,0),"actor menu bypassed pending modal input ownership");
        g_windowMgr.OnKeyDown(VK_ESCAPE);Require(SelectSocket(peer.peer.value,true,false,std::chrono::milliseconds(20))==0,"cancelled actor feed sent a frame");
        select(1);g_windowMgr.OnKeyDown(VK_RETURN);ExpectFrame(peer.peer.value,{0xa1,0x01,1});
        select(2);ExpectFrame(peer.peer.value,{0xa1,0x01,2});select(3);ExpectFrame(peer.peer.value,{0xa1,0x01,4});
        // Producer gates are independent of whether a snapshot is marked valid.
        actor.m_headType=0;Require(!mode.OpenPetContextMenu(&actor,0,0),"unmarked actor opened pet menu");actor.m_headType=100;
        ++pet.actorId;Require(!mode.OpenPetContextMenu(&actor,0,0),"another actor opened owned pet menu");--pet.actorId;
        actor.m_job=1;Require(!mode.OpenPetContextMenu(&actor,0,0),"ineligible pick class/job opened pet menu");
        actor.m_objectType=9;open();g_windowMgr.DeleteWindow(g_windowMgr.m_chatRoomMenuWnd);actor.m_objectType=4;actor.m_job=1002;
        world.UnregisterActor(&actor);Require(!mode.OpenPetContextMenu(&actor,0,0),"unregistered actor opened pet menu");world.RegisterActor(&actor);
        ITEM_INFO egg{};egg.SetItemId(9001);egg.m_itemIndex=1234;egg.m_isDamaged=1;g_session.SetInventoryItem(egg);pet.eggIndex=1234;
        g_windowMgr.MakeWindow(UIWindowMgr::WID_PETINFOWND);select(4);ExpectFrame(peer.peer.value,{0xa1,0x01,3});
        Require(pet.job==-1 && pet.eggIndex==-1 && !g_windowMgr.m_petInfoWnd && !g_session.GetInventoryItemByIndex(1234)->m_isDamaged,
            "actor return egg did not apply exact local state and owner cleanup");
        egg.SetItemId(1201);
        g_session.SetInventoryItem(egg);
        pet.eggIndex = 1234;
        pet.eggItemId = 9001;
        UIPetInfoWnd::ReturnEggLocally();
        Require(g_session.GetInventoryItemByIndex(1234)->m_isDamaged,
            "returning a pet changed an unrelated damaged item in the old egg slot");

        constexpr u8 reusedEggSlot = 96;
        egg.m_itemIndex = reusedEggSlot;
        egg.SetItemId(9001);
        egg.m_num = 1;
        egg.m_itemType = 4;
        CGameModePacketRouter eggRouter;
        RegisterDefaultGameModePacketHandlers(eggRouter);
        const std::array<u8, 6> removeEgg{0xaf, 0, reusedEggSlot, 0, 1, 0};
        std::array<u8, 29> addOtherEgg{0xd4, 2, reusedEggSlot, 0, 1, 0, 0x29, 0x23, 1, 1};
        addOtherEgg[15] = 3; // Different visible intimacy. The selected packet omits the pet ID.
        addOtherEgg[21] = 4;
        const std::array<u8, 4> emptyEquipment{0xd0, 2, 4, 0};
        for (bool explicitDeletion : {true, false}) {
            g_session.SetInventoryItem(egg);
            pet.actorId = actor.m_gid;
            pet.job = actor.m_job;
            pet.eggIndex = reusedEggSlot;
            pet.eggItemId = 9001;
            if (explicitDeletion) {
                Require(eggRouter.Dispatch(mode, {0x00af, static_cast<u16>(removeEgg.size()), removeEgg.data()})
                    && pet.eggIndex == -1 && !pet.eggItemId && pet.actorId == actor.m_gid,
                    "authoritative inventory deletion retained the egg link or retired the visible pet");
            } else {
                Require(eggRouter.Dispatch(mode, {0x02d0, static_cast<u16>(emptyEquipment.size()), emptyEquipment.data()})
                    && pet.eggIndex == reusedEggSlot, "equipment snapshot did not retain the remembered egg slot");
                pet.ResetMapState();
                Require(pet.eggIndex == reusedEggSlot, "handoff discarded the remembered egg slot");
            }
            Require(!g_session.GetInventoryItemByIndex(reusedEggSlot), "removed egg stayed in inventory");
            Require(eggRouter.Dispatch(mode, {0x02d4, static_cast<u16>(addOtherEgg.size()), addOtherEgg.data()})
                && pet.eggIndex == -1 && !pet.eggItemId,
                "a same-species pickup inherited the previous egg link");
            UIPetInfoWnd::ReturnEggLocally();
            const auto* replacement = g_session.GetInventoryItemByIndex(reusedEggSlot);
            Require(replacement && replacement->GetItemId() == 9001 && replacement->m_isDamaged,
                "returning the old pet cleared the same-species replacement's active marker");
        }
        Require(!mode.OpenPetContextMenu(&actor,123,234),
            "actor awaiting server disappearance still opened the owned pet menu after return");
        mode.m_menuIdList={33};mode.SendMsg(26,0,0,0);ExpectFrame(peer.peer.value,{0xa1,0x01,0});
        Require(!g_windowMgr.m_petInfoWnd,"context Info request0 bypassed actual factory job gate");
        mode.m_menuIdList={30};mode.SendMsg(26,-1,0,0);mode.SendMsg(26,1,0,0);
        Require(SelectSocket(peer.peer.value,true,false,std::chrono::milliseconds(20))==0,"out-of-range menu selection sent frame");
    }
