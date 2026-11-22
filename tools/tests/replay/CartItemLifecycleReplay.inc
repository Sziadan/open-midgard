void CartStackDeltaReplay()
{
    SetCase("cart_stack_delta_lifecycle_20080910", "PK37.05",
        "PK37-selected-20080910-cart-status-list-add-delete-failure", "ProcessGameModePacketLoop -> production router -> Commerce::Receive");
    struct Restore {
        ro::commerce::State commerce = ro::commerce::state;
        bool cartActive = IsKnownLocalCartActive();
        std::vector<UIChatEvent> chat = g_windowMgr.GetChatEvents();
        ~Restore() {
            PrimeLocalCartStateFromEffectState(cartActive ? 8 : 0);
            ro::commerce::state = std::move(commerce);
            g_windowMgr.ClearChatEvents();
            for (const UIChatEvent& event : chat)
                g_windowMgr.PushChatEvent(event.text.c_str(), event.color, event.channel, event.tick);
        }
    } restore;
    ro::commerce::Reset();

    CGameMode mode;
    TestConnection connection;
    CGameModePacketRouter& router = GetProductionGameModePacketRouter();
    router.Clear();
    RegisterDefaultGameModePacketHandlers(router);
    const auto dispatch = [&](const std::vector<u8>& frame, const char* label) {
        Require(connection.QueueBytes(frame), std::string("could not queue ") + label);
        const auto result = ProcessGameModePacketLoop(mode, connection, router, 1);
        Require(result.packetsProcessed == 1 && result.packetsDispatched == 1
            && connection.BufferedBytes() == 0, std::string("production dispatch failed for ") + label);
    };

    // Literal 0x0121 (14 bytes), then 0x02E9 with one 22-byte normal row.
    dispatch({0x21,0x01, 1,0, 100,0, 0x20,0x03,0,0, 0x10,0x27,0,0}, "cart counters");
    const std::vector<u8> normal = {0xE9,0x02,26,0,4,0,0xD6,6,10,1,9,0,0,0x80,
        0,0,0,0,0,0,0,0,0,0,0,0};
    dispatch(normal, "normal cart snapshot");
    Require(ro::commerce::state.hasCart && ro::commerce::state.cartCount == 1
        && ro::commerce::state.cartCapacity == 100 && ro::commerce::state.cartWeight == 800
        && ro::commerce::state.cartMaxWeight == 10000, "0121 counters were not decoded literally");
    const auto item = ro::commerce::state.cartItems.find(4);
    Require(item != ro::commerce::state.cartItems.end() && item->second.GetItemId() == 1750
        && item->second.m_itemType == 10 && item->second.m_num == 9
        && item->second.m_location == 0x8000, "02E9 snapshot row fields differ from fixture");

    // 01C5 carries amount plus ordinary item attributes, but has no location field.
    // A same-index stack delta must retain location from the existing snapshot.
    dispatch({0xC5,0x01, 4,0, 3,0,0,0, 0xD6,0x06, 10,1,0,0,
        0,0,0,0,0,0,0,0}, "typed cart stack delta");
    Require(ro::commerce::state.cartItems.at(4).m_num == 12
        && ro::commerce::state.cartItems.at(4).m_location == 0x8000,
        "01C5 stack delta did not accumulate while preserving uncarried location");
    Require(ro::commerce::state.cartCount == 1 && ro::commerce::state.cartWeight == 800,
        "cart delta changed 0121 counters before a new status packet");

    const auto addArrow = [&](u8 index, u32 amount, u16 id, const char* label) {
        dispatch({0xc5,1,index,0,u8(amount),u8(amount>>8),u8(amount>>16),u8(amount>>24),
            u8(id),u8(id>>8),10,1,0,0,0,0,0,0,0,0,0,0},label);
    };
    addArrow(4, 0xffffffffu, 1750, "negative cart increment");
    addArrow(4, 30000, 1750, "cart stack overflow");
    addArrow(4, 1, 1751, "cart item identity mismatch");
    addArrow(6, 0, 1750, "zero cart increment");
    addArrow(6, 1, 0, "empty cart item identity");
    addArrow(1, 1, 1750, "cart index below range");
    addArrow(102, 1, 1750, "cart index above range");
    dispatch({0x25,1,4,0,13,0,0,0}, "oversized cart removal");
    dispatch({0x25,1,4,0,0,0,0,0}, "zero cart removal");
    Require(ro::commerce::state.cartItems.size()==1 && ro::commerce::state.cartItems.at(4).m_num==12
        && ro::commerce::state.cartItems.at(4).m_location==0x8000
        && ro::commerce::state.cartCount==1 && ro::commerce::state.cartWeight==800,
        "invalid cart delta changed rows or counters");
    addArrow(101, 30000, 1750, "maximum cart stack and slot");
    Require(ro::commerce::state.cartItems.at(101).m_num==30000, "cart maximum stack or slot was rejected");
    dispatch({0x25,1,101,0,0x30,0x75,0,0}, "remove maximum cart stack");
    Require(ro::commerce::state.cartItems.count(101)==0, "maximum cart stack was not removed");

    dispatch({0x25,0x01, 4,0, 5,0,0,0}, "partial cart removal");
    Require(ro::commerce::state.cartItems.at(4).m_num == 7
        && ro::commerce::state.cartCount == 1 && ro::commerce::state.cartWeight == 800,
        "0125 partial removal or counter retention is wrong");
    dispatch({0x25,0x01, 4,0, 7,0,0,0}, "full cart removal");
    Require(ro::commerce::state.cartItems.count(4) == 0
        && ro::commerce::state.cartCount == 1 && ro::commerce::state.cartWeight == 800,
        "0125 full removal did not remove row or incorrectly changed status counters");

    dispatch({0x21,0x01, 0,0, 100,0, 0,0,0,0, 0x10,0x27,0,0}, "updated empty cart counters");
    Require(ro::commerce::state.hasCart && ro::commerce::state.cartCount == 0 && ro::commerce::state.cartWeight == 0,
        "subsequent 0121 did not update cart counters");
    dispatch(normal,"restore normal row for transfer failures");
    dispatch({0x21,0x01,1,0,100,0,0x20,3,0,0,0x10,0x27,0,0},"restored counters");
    dispatch({0x2C,0x01, 0}, "cart weight failure");
    Require(ro::commerce::state.status == "Cart transfer failed: cart weight limit."
        && ro::commerce::state.cartCount == 1 && ro::commerce::state.cartWeight == 800
        && ro::commerce::state.cartItems.at(4).m_num==9,
        "012C result 0 text or state preservation is wrong");
    dispatch({0x2C,0x01, 1}, "cart capacity failure");
    Require(ro::commerce::state.status == "Cart transfer failed: cart item capacity limit."
        && ro::commerce::state.cartCount == 1 && ro::commerce::state.cartWeight == 800
        && ro::commerce::state.cartItems.at(4).m_num==9,
        "012C result 1 text or state preservation is wrong");
    const auto noticeCount=g_windowMgr.GetChatEvents().size();const auto lastStatus=ro::commerce::state.status;
    dispatch({0x2c,1,2},"unknown cart failure result");
    Require(g_windowMgr.GetChatEvents().size()==noticeCount && ro::commerce::state.status==lastStatus,
        "unknown cart result invented a failure notice");
    // Re-add the cart leg of a failed withdrawal after a partial removal.
    dispatch({0x25,1,4,0,2,0,0,0},"withdrawal decrement");
    dispatch({0xc5,1,4,0,2,0,0,0,0xd6,6,10,1,0,0,0,0,0,0,0,0,0,0},"withdrawal rollback add");
    Require(ro::commerce::state.cartItems.at(4).m_num==9
        && ro::commerce::state.cartItems.at(4).m_location==0x8000,"cart rollback lost quantity or uncarried metadata");
    // A new index copies every carried field; missing fields remain unspecified/default.
    dispatch({0xc5,1,5,0,1,0,0,0,0xb1,4,4,1,1,3,0x11,0x11,0x22,0x22,0x33,0x33,0x44,0x44},"new typed cart item");
    const auto& added=ro::commerce::state.cartItems.at(5);
    Require(added.GetItemId()==1201 && added.m_itemType==4 && added.m_num==1 && added.m_isIdentified==1
        && added.m_isDamaged==1 && added.m_refiningLevel==3 && added.m_slot[0]==0x1111
        && added.m_slot[1]==0x2222 && added.m_slot[2]==0x3333 && added.m_slot[3]==0x4444,
        "new typed cart delta lost carried fields");

    // The legacy form omits the type byte. All fields after the item ID shift by one.
    const std::vector<u8> legacyAdd{
        0x24, 1, 6, 0, 2, 0, 0, 0, 0xb1, 4, 0, 1, 11,
        0x98, 0x76, 0x54, 0x32, 0x21, 0x43, 0x65, 0x87,
    };
    Require(connection.QueueBytes(std::vector<u8>(legacyAdd.begin(), legacyAdd.end() - 1))
        && ProcessGameModePacketLoop(mode, connection, router, 1).packetsDispatched == 0
        && !ro::commerce::state.cartItems.count(6), "partial 0124 inserted a cart item");
    dispatch({legacyAdd.back()}, "complete fragmented legacy cart add");
    const auto& legacy = ro::commerce::state.cartItems.at(6);
    Require(legacy.GetItemId() == 1201 && legacy.m_num == 2 && legacy.m_itemType == 0
        && legacy.m_isIdentified == 0 && legacy.m_isDamaged == 1 && legacy.m_refiningLevel == 11
        && legacy.m_slot[0] == 0x7698 && legacy.m_slot[1] == 0x3254
        && legacy.m_slot[2] == 0x4321 && legacy.m_slot[3] == 0x8765,
        "legacy 0124 lost shifted fields or invented an item type");
    auto legacyStack = legacyAdd;
    legacyStack[2] = 5;
    dispatch(legacyStack, "legacy addition to a typed cart row");
    Require(added.m_num == 3 && added.m_itemType == 4 && added.m_isIdentified == 1
        && added.m_refiningLevel == 3 && added.m_slot[3] == 0x4444,
        "legacy add replaced metadata on the existing cart row");
    auto wrongItem = legacyStack;
    wrongItem[8] = 0xb2;
    dispatch(wrongItem, "legacy addition with a different item at the same index");
    Require(router.Dispatch(mode, PacketView{0x0124, 20, legacyAdd.data()})
        && legacy.m_num == 2 && added.m_num == 3
        && ro::commerce::state.cartCount == 1 && ro::commerce::state.cartWeight == 800,
        "rejected legacy add changed a row or the authoritative cart counters");

    std::cout << "{\"case_id\":\"cart_stack_delta_lifecycle_20080910\",\"contract_id\":\"PK37.05\",\"routes\":[\"0121\",\"02E9\",\"01C5\",\"0124\",\"0125\",\"012C\"],\"outcome\":\"PASS\"}" << std::endl;
}

void CartClearContentsReplay()
{
    SetCase("cart_clear_contents_lifecycle_20080910", "PK37.05",
        "PK37-selected-20080910-cart-off-retains-status", "ProcessGameModePacketLoop -> production router -> Commerce::Receive");
    struct Restore {
        ro::commerce::State commerce = ro::commerce::state;
        bool cartActive = IsKnownLocalCartActive();
        std::vector<UIChatEvent> chat = g_windowMgr.GetChatEvents();
        ~Restore() {
            PrimeLocalCartStateFromEffectState(cartActive ? 8 : 0);
            ro::commerce::state = std::move(commerce);
            g_windowMgr.ClearChatEvents();
            for (const UIChatEvent& event : chat)
                g_windowMgr.PushChatEvent(event.text.c_str(), event.color, event.channel, event.tick);
        }
    } restore;
    ro::commerce::Reset();
    CGameMode mode;
    TestConnection connection;
    CGameModePacketRouter& router = GetProductionGameModePacketRouter();
    router.Clear();
    RegisterDefaultGameModePacketHandlers(router);
    const auto dispatch = [&](const std::vector<u8>& frame, const char* label) {
        Require(connection.QueueBytes(frame), std::string("could not queue ") + label);
        const auto result = ProcessGameModePacketLoop(mode, connection, router, 1);
        Require(result.packetsProcessed == 1 && result.packetsDispatched == 1
            && connection.BufferedBytes() == 0, std::string("production dispatch failed for ") + label);
    };

    dispatch({0x21,0x01, 12,0, 100,0, 0x40,0x06,0,0, 0x10,0x27,0,0}, "cart counters");
    dispatch({0xE9,0x02,26,0,4,0,0xD6,6,10,1,9,0,0,0x80,
        0,0,0,0,0,0,0,0,0,0,0,0}, "normal cart snapshot");
    auto& state = ro::commerce::state;
    state.cart.visible = true;
    state.vending.visible = true;
    state.vendingPending = true;
    state.vendingActive = true;
    state.draft.emplace_back();
    dispatch({0x2B,0x01}, "cart-off clear contents");
    Require(state.cartItems.empty() && !state.cart.visible && !state.vending.visible
        && !state.vendingPending && !state.vendingActive && state.draft.empty(),
        "012B did not clear cart rows and close pending vending/cart UI state");
    Require(state.hasCart && state.cartCount == 12 && state.cartCapacity == 100
        && state.cartWeight == 1600 && state.cartMaxWeight == 10000,
        "012B incorrectly removed cart presence or cleared 0121 status counters");
    Require(IsKnownLocalCartActive(),"012B erased the actor's known cart state");
    ro::commerce::Command open;open.action="cart";
    Require(ro::commerce::Action(open) && state.cart.visible,"cleared cart cannot reopen despite retained entitlement");
    std::cout << "{\"case_id\":\"cart_clear_contents_lifecycle_20080910\",\"contract_id\":\"PK37.05\",\"routes\":[\"0121\",\"02E9\",\"012B\"],\"outcome\":\"PASS\"}" << std::endl;
}

void CartActorPresenceReplay()
{
    SetCase("cart_local_option_presence_20080910", "PK37.05",
        "PK37-local-option-before-clear", "ProcessGameModePacketLoop -> HandleActorStateChange / HandleCartOff");
    CWorld world;
    CPlayer player;
    CGameActor peer;
    CGameMode mode;
    struct Restore {
        CWorld& world; CGameMode& mode;
        CGameActor& peer;
        u32 aid=g_session.m_aid, gid=g_session.m_gid;
        CMode* previous=SkillPacketReplayAccess::Current();
        int previousType=SkillPacketReplayAccess::CurrentType();
        bool active=IsKnownLocalCartActive();
        ro::commerce::State commerce=ro::commerce::state;
        std::vector<UIChatEvent> chat=g_windowMgr.GetChatEvents();
        ~Restore() {
            PrimeLocalCartStateFromEffectState(0);
            ApplyPendingLocalCartState(mode);
            mode.m_runtimeActors.clear();
            world.UnregisterActor(&peer);
            world.m_player=nullptr;mode.m_world=nullptr;
            g_session.m_aid=aid;g_session.m_gid=gid;
            SkillPacketReplayAccess::Restore(previous,previousType);
            PrimeLocalCartStateFromEffectState(active?8:0);
            ro::commerce::state=std::move(commerce);
            g_windowMgr.ClearChatEvents();
            for (const UIChatEvent& event : chat)
                g_windowMgr.PushChatEvent(event.text.c_str(),event.color,event.channel,event.tick);
        }
    } restore{world,mode,peer};
    ro::commerce::Reset();
    g_session.m_aid=1;g_session.m_gid=1;
    player.m_gid=1;peer.m_gid=2;
    world.m_player=&player;mode.m_world=&world;
    world.RegisterActor(&peer);
    SkillPacketReplayAccess::SetCurrent(&mode);
    TestConnection connection;
    auto& router=GetProductionGameModePacketRouter();
    router.Clear();RegisterDefaultGameModePacketHandlers(router);
    const auto dispatch=[&](const std::vector<u8>& frame) {
        Require(connection.QueueBytes(frame),"could not queue cart option fixture");
        const auto result=ProcessGameModePacketLoop(mode,connection,router,1);
        Require(result.packetsProcessed==1 && result.packetsDispatched==1 && connection.BufferedBytes()==0,
            "cart option fixture missed production dispatch");
    };
    const auto option = [](u32 gid, u16 body, u16 health, u32 effect, u8 pk, bool extended = true) {
        std::vector<u8> bytes(extended ? 15 : 13);
        const auto put = [&](size_t offset, u32 value, size_t width) {
            for (size_t i = 0; i < width; ++i) bytes[offset + i] = static_cast<u8>(value >> (8 * i));
        };
        put(0, extended ? 0x0229 : 0x0119, 2);
        put(2, gid, 4);
        put(6, body, 2);
        put(8, health, 2);
        put(10, effect, extended ? 4 : 2);
        bytes.back() = pk;
        return bytes;
    };
    constexpr int cartMask=0x0008|0x0080|0x0100|0x0200|0x0400;
    for(const int mask:{0x0008,0x0080,0x0100,0x0200,0x0400}) {
        dispatch(option(player.m_gid, 0, 0, static_cast<u32>(mask), 0));
        Require(ro::commerce::state.hasCart && IsKnownLocalCartActive()
            && (player.m_effectState&cartMask)==mask,"local option did not establish cart presence");
        dispatch({0x2b,1});
        Require(ro::commerce::state.hasCart && IsKnownLocalCartActive()
            && (player.m_effectState&cartMask)==mask,"contents clear removed actor cart state");
    }
    const auto remote = option(peer.m_gid, 0, 2, 0x40000004u, 0x80);
    Require(connection.QueueBytes(std::vector<u8>(remote.begin(), remote.end() - 1))
            && ProcessGameModePacketLoop(mode,connection,router,1).packetsDispatched == 0
            && peer.m_effectState == 0, "partial state frame updated the remote actor");
    Require(connection.QueueBytes({remote.back()})
            && ProcessGameModePacketLoop(mode,connection,router,1).packetsDispatched == 1
            && peer.m_effectState == 0x40000004 && peer.m_healthState == 2 && peer.m_pkState == 0x80
            && !peer.m_isVisibleBody && !mode.m_runtimeActors.count(peer.m_gid),
        "selected state did not update and hide the established world actor");
    dispatch(option(peer.m_gid, 0, 0, 0, 0));
    Require(peer.m_isVisibleBody && peer.m_effectState == 0, "selected state did not reveal the remote actor");

    dispatch(option(peer.m_gid, 0x8001u, 0x8002u, 0x8000u, 0xff, false));
    Require(peer.m_bodyState == -32767 && peer.m_healthState == -32766
            && peer.m_effectState == -32768 && peer.m_pkState == 255,
        "legacy state did not sign-extend the three words or keep the unsigned PK byte");
    Require(ro::commerce::state.hasCart && IsKnownLocalCartActive()
        && (player.m_effectState&cartMask)==0x400,"remote option changed local cart presence");
    dispatch(option(0, 0, 0, 0, 0));
    Require(!mode.m_aidList.count(0) && !mode.m_runtimeActors.count(0) && ro::commerce::state.hasCart,
        "zero GID changed cart state or created actor presence");

    const u32 disguise = u32{0} - g_session.m_aid;
    dispatch(option(disguise, 0, 2, 0x40000080u, 1));
    dispatch(option(g_session.m_aid, 0, 2, 0x40, 1));
    Require(player.m_effectState == 0x40000080 && player.m_healthState == 2 && player.m_pkState == 1
            && ro::commerce::state.hasCart && !mode.m_runtimeActors.count(disguise) && !mode.m_aidList.count(disguise),
        "disguised local state lost its option or retained the synthetic invisible copy");

    ro::commerce::state.cartItems[2] = ITEM_INFO{};
    ro::commerce::state.cart.visible = true;
    dispatch(option(g_session.m_aid, 0, 2, 0x40, 1));
    Require(!ro::commerce::state.hasCart && ro::commerce::state.cartItems.empty()
            && !ro::commerce::state.cart.visible && player.m_effectState == 0x40,
        "a later real local option was suppressed or left the removed cart open");
    dispatch({0x2b,1});
    Require(!ro::commerce::state.hasCart && !IsKnownLocalCartActive()
        && !(player.m_effectState&cartMask),"local removal did not clear UI and actor cart presence");
    ro::commerce::Command open;open.action="cart";
    Require(!ro::commerce::Action(open),"removed cart could still reopen");
    std::cout << "{\"case_id\":\"cart_local_option_presence_20080910\",\"contract_id\":\"PK37.05\",\"routes\":[\"0229\",\"0119\",\"012B\"],\"outcome\":\"PASS\"}" << std::endl;
}
