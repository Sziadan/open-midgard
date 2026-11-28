    {
        const auto savedPet=g_session.m_petStatus;const auto savedInfo=g_windowMgr.m_petInfoWindowInfo;
        g_session.m_petStatus={};g_session.m_petStatus.job=1002;g_session.m_petStatus.name="Pet";
        g_session.m_petStatus.valid=true;g_session.m_petStatus.actorId=0x66550003;
        auto* window=static_cast<UIPetInfoWnd*>(g_windowMgr.MakeWindow(UIWindowMgr::WID_PETINFOWND));
        window->GetNameEdit()->SetText("FailedSend");window->RequestRename();Require(g_windowMgr.m_roomMessageBox,"failed-send rename confirmation missing");
        g_windowMgr.OnKeyDown(VK_RETURN);
        Require(!g_session.m_petStatus.modified && g_session.m_petStatus.name == "Pet"
            && std::string(window->GetNameEdit()->GetText()) == "FailedSend"
            && window->GetNameEdit()->m_x == window->m_x + 135,
            "failed pet rename send consumed the editor or changed the pet name");
        ITEM_INFO egg{};
        egg.SetItemId(9001);egg.m_itemIndex=32;egg.m_num=1;egg.m_isDamaged=1;
        const auto* previous = g_session.GetInventoryItemByIndex(32);
        const auto savedEgg = previous ? std::optional<ITEM_INFO>(*previous) : std::nullopt;
        g_session.SetInventoryItem(egg);
        g_session.m_petStatus.eggIndex=32;
        g_session.m_petStatus.eggItemId=9001;
        const auto requireOwnedPet = [&] {
            Require(g_windowMgr.m_petInfoWnd && g_session.m_petStatus.job == 1002
                && g_session.m_petStatus.valid && g_session.m_petStatus.actorId == 0x66550003
                && g_session.m_petStatus.eggIndex == 32 && g_session.GetInventoryItemByIndex(32)->m_isDamaged,
                "failed return-to-egg changed the pet, egg, or window");
        };
        window->SendMsg(nullptr,39,3,0,0);
        requireOwnedPet();
        g_windowMgr.DeleteWindow(window);
        const auto savedMenuIds=mode.m_menuIdList;mode.m_menuIdList={33,31};
        g_session.m_petStatus.job=1002;mode.SendMsg(26,0,0,0);
        Require(g_windowMgr.m_petInfoWnd,"failed context info request suppressed local owner creation");
        mode.SendMsg(26,0,0,0);Require(!g_windowMgr.m_petInfoWnd,"failed context info request suppressed toggle deletion");
        mode.SendMsg(26,0,0,0);mode.SendMsg(26,1,0,0);
        requireOwnedPet();
        g_windowMgr.DeleteWindow(g_windowMgr.m_petInfoWnd);
        if (savedEgg) g_session.SetInventoryItem(*savedEgg);
        else g_session.RemoveInventoryItem(32, 1);
        mode.m_menuIdList=savedMenuIds;g_session.m_petStatus=savedPet;g_windowMgr.m_petInfoWindowInfo=savedInfo;
    }
