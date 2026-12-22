namespace {

constexpr u32 kDialogueNpcId = 0x11223344u;

std::vector<u8> NpcIdFrame(u16 opcode, size_t idOffset, u32 npcId, size_t length)
{
    std::vector<u8> frame(length, 0);
    frame[0] = static_cast<u8>(opcode);
    frame[1] = static_cast<u8>(opcode >> 8);
    for (size_t i = 0; i < 4; ++i) {
        frame[idOffset + i] = static_cast<u8>(npcId >> (i * 8));
    }
    return frame;
}

void FeedNpcDialoguePacket(CGameMode& mode, LoopbackPeer& peer, const std::vector<u8>& frame)
{
    peer.Send(frame);
    const auto deadline = Clock::now() + kTimeout;
    while (Clock::now() < deadline) {
        int pending = 0;
#if RO_PLATFORM_WINDOWS
        Require(ioctlsocket(PacketStreamReplayAccess::Native(*CRagConnection::instance()), FIONREAD,
            reinterpret_cast<u_long*>(&pending)) == 0, "NPC dialogue FIONREAD failed");
#else
        Require(ioctl(PacketStreamReplayAccess::Native(*CRagConnection::instance()), FIONREAD, &pending) == 0,
            "NPC dialogue FIONREAD failed");
#endif
        if (pending >= static_cast<int>(frame.size())) break;
        std::this_thread::sleep_for(std::chrono::milliseconds(1));
    }
    Require(Clock::now() < deadline, "NPC dialogue bytes did not reach the receive socket");
    CGameModePacketRouter& router = GetProductionGameModePacketRouter();
    const GameModePacketLoopResult result = ProcessGameModePacketLoop(mode, *CRagConnection::instance(), router, 1);
    Require(result.packetsProcessed == 1 && result.packetsDispatched == 1
        && result.packetsUnhandled == 0 && PacketStreamReplayAccess::BufferedBytes(*CRagConnection::instance()) == 0,
        "NPC dialogue fixture did not traverse the production receive/router path");
}

void RequireNpcRetryState(const CGameMode& mode, u32 npcId, const char* action)
{
    Require(mode.m_isOnQuest != 0 && mode.m_lastNaid == npcId,
        std::string(action) + " refusal cleared active NPC quest/AID state");
}

} // namespace

void NpcDialogueActionsReplay()
{
    SetCase("npc_dialogue_actions_retry", "PK25.03", "PK25-03-selected-20080910-dialogue-actions",
        "production receive/router -> NPC windows -> CModeMgr::SendMsg -> production packet send");
    CRagConnection* const connection = CRagConnection::instance();
    connection->Disconnect();
    g_windowMgr.CloseNpcDialogWindows();
    CMode* const oldMode = SkillPacketReplayAccess::Current();
    const int oldModeType = SkillPacketReplayAccess::CurrentType();
    CGameMode mode;
    mode.m_world = &g_world;
    SkillPacketReplayAccess::SetCurrent(&mode);
    CGameModePacketRouter& router = GetProductionGameModePacketRouter();
    router.Clear();
    RegisterDefaultGameModePacketHandlers(router);

    std::vector<u8> menuFrame(8 + 11, 0);
    menuFrame[0] = 0xb7;
    menuFrame[4] = static_cast<u8>(kDialogueNpcId);
    menuFrame[5] = static_cast<u8>(kDialogueNpcId >> 8);
    menuFrame[6] = static_cast<u8>(kDialogueNpcId >> 16);
    menuFrame[7] = static_cast<u8>(kDialogueNpcId >> 24);
    std::memcpy(menuFrame.data() + 8, "Alpha:Beta", 11);
    menuFrame[2] = static_cast<u8>(menuFrame.size());
    menuFrame[3] = static_cast<u8>(menuFrame.size() >> 8);

    std::vector<u8> portrait(67, 0);
    portrait[0] = 0xb3;
    portrait[1] = 0x01;
    std::memcpy(portrait.data() + 2, "kafra", 5);

    {
        LoopbackPeer peer(*connection);
        FeedNpcDialoguePacket(mode, peer, NpcIdFrame(0x00b5, 2, kDialogueNpcId, 6));
        UISayDialogWnd* const say = g_windowMgr.m_sayDialogWnd;
        Require(say && say->m_show && say->HasActionButton() && say->IsNextAction()
            && say->GetNpcId() == kDialogueNpcId, "production next packet did not activate the real say window");
        RequireNpcRetryState(mode, kDialogueNpcId, "initial next action");
        FeedNpcDialoguePacket(mode, peer, portrait);

        connection->Disconnect();
        Require(say->HandleKeyDown(VK_RETURN), "offline next Enter key was not consumed");
        Require(say->m_show && say->HasActionButton() && say->IsNextAction(),
            "failed next action hid the real dialogue window or discarded its action");
        RequireNpcRetryState(mode, kDialogueNpcId, "next");
    }
    {
        LoopbackPeer peer(*connection);
        UISayDialogWnd* const say = g_windowMgr.m_sayDialogWnd;
        Require(say && say->HandleKeyDown(VK_RETURN), "next action retry failed with an open connection");
        const std::vector<u8> captured = peer.ReceiveExact(6);
        Require(captured == std::vector<u8>({0xb9,0x00,0x44,0x33,0x22,0x11}),
            "next action retry emitted incorrect 0x00b9 bytes");
        Require(!say->HasActionButton() && say->m_show,
            "successful next did not retain the dialogue window while clearing its one-shot action");
        RequireNpcRetryState(mode, kDialogueNpcId, "successful next");
        for (u8 choice : {1, 2}) {
            FeedNpcDialoguePacket(mode, peer, menuFrame);
            auto* menu = g_windowMgr.m_npcMenuWnd;
            Require(menu && menu->m_show, "Kafra menu missing");
            if (choice == 2) menu->HandleKeyDown(VK_DOWN);
            menu->HandleKeyDown(VK_RETURN);
            Require(peer.ReceiveExact(7).back() == choice && mode.m_showImageInfo.name == "kafra.bmp",
                "menu navigation lost the NPC portrait or selected the wrong option");
        }

        FeedNpcDialoguePacket(mode, peer, NpcIdFrame(0x00b6, 2, kDialogueNpcId, 6));
        Require(say->m_show && say->HasActionButton() && !say->IsNextAction(),
            "production close packet did not activate the real close action");
        connection->Disconnect();
        Require(say->HandleKeyDown(VK_RETURN), "offline close Enter key was not consumed");
        Require(say->m_show && say->HasActionButton(),
            "failed close action hid the real dialogue window or discarded its action");
        RequireNpcRetryState(mode, kDialogueNpcId, "close");
        Require(mode.m_showImageInfo.name == "kafra.bmp", "failed close removed the portrait before retry");
    }
    {
        LoopbackPeer peer(*connection);
        UISayDialogWnd* const say = g_windowMgr.m_sayDialogWnd;
        Require(say && say->HandleKeyDown(VK_RETURN), "close action retry failed with an open connection");
        const std::vector<u8> captured = peer.ReceiveExact(6);
        Require(captured == std::vector<u8>({0x46,0x01,0x44,0x33,0x22,0x11}),
            "close action retry emitted incorrect 0x0146 bytes");
        Require(!say->m_show && mode.m_isOnQuest == 0 && mode.m_lastNaid == 0,
            "successful close did not finish and release the NPC interaction");
        Require(mode.m_showImageInfo.type == -1 && mode.m_showImageInfo.name.empty(),
            "closing after multiple choices retained the NPC portrait");
        FeedNpcDialoguePacket(mode, peer, portrait);

        FeedNpcDialoguePacket(mode, peer, menuFrame);
        UINpcMenuWnd* const menu = g_windowMgr.m_npcMenuWnd;
        Require(menu && menu->m_show && menu->GetNpcId() == kDialogueNpcId
            && menu->GetOptions().size() == 2, "production menu packet did not activate the real menu window");
        RequireNpcRetryState(mode, kDialogueNpcId, "initial menu");
        connection->Disconnect();
        Require(menu->HandleKeyDown(VK_ESCAPE), "menu cancel key was not handled");
        Require(menu->m_show && menu->GetNpcId() == kDialogueNpcId,
            "failed menu cancel hid the real menu or discarded its NPC context");
        RequireNpcRetryState(mode, kDialogueNpcId, "menu cancel");
    }
    {
        LoopbackPeer peer(*connection);
        UINpcMenuWnd* const menu = g_windowMgr.m_npcMenuWnd;
        Require(menu && menu->HandleKeyDown(VK_ESCAPE), "menu cancel retry key was not handled");
        const std::vector<u8> captured = peer.ReceiveExact(7);
        Require(captured == std::vector<u8>({0xb8,0x00,0x44,0x33,0x22,0x11,0xff}),
            "successful menu cancel did not send choice 255 on 0x00b8");
        Require(!menu->m_show && mode.m_isOnQuest == 0 && mode.m_lastNaid == 0,
            "successful menu cancel did not close the menu and release NPC state");
        Require(mode.m_showImageInfo.type == -1 && mode.m_showImageInfo.name.empty(),
            "menu cancellation retained the NPC portrait");

        constexpr char kSparseMenu[] = ":::Alpha::Beta::";
        std::vector<u8> sparseMenuFrame(8 + sizeof(kSparseMenu), 0);
        sparseMenuFrame[0] = 0xb7;
        sparseMenuFrame[2] = static_cast<u8>(sparseMenuFrame.size());
        sparseMenuFrame[3] = static_cast<u8>(sparseMenuFrame.size() >> 8);
        sparseMenuFrame[4] = static_cast<u8>(kDialogueNpcId);
        sparseMenuFrame[5] = static_cast<u8>(kDialogueNpcId >> 8);
        sparseMenuFrame[6] = static_cast<u8>(kDialogueNpcId >> 16);
        sparseMenuFrame[7] = static_cast<u8>(kDialogueNpcId >> 24);
        std::memcpy(sparseMenuFrame.data() + 8, kSparseMenu, sizeof(kSparseMenu));
        FeedNpcDialoguePacket(mode, peer, sparseMenuFrame);
        UINpcMenuWnd* const sparseMenu = g_windowMgr.m_npcMenuWnd;
        Require(sparseMenu && sparseMenu->GetOptions() == std::vector<std::string>({"Alpha", "Beta"}),
            "sparse menu did not display only its two nonempty choices");
        sparseMenu->HandleKeyDown(VK_DOWN);
        sparseMenu->HandleKeyDown(VK_RETURN);
        const std::vector<u8> sparseChoice = peer.ReceiveExact(7);
        Require(sparseChoice == std::vector<u8>({0xb8,0x00,0x44,0x33,0x22,0x11,0x02}),
            "visible second sparse-menu choice did not send compact server choice 2");
        Require(!sparseMenu->m_show && mode.m_isOnQuest != 0 && mode.m_lastNaid == kDialogueNpcId,
            "successful sparse-menu choice did not close only the menu while retaining the interaction");

        auto fakeNpc = NpcIdFrame(0x02ee, 2, kDialogueNpcId, 60);
        fakeNpc[16] = 111; // JT_HIDDEN_NPC.
        fakeNpc[50] = 1;
        fakeNpc[51] = 0;
        fakeNpc[52] = 0x40;
        fakeNpc[53] = fakeNpc[54] = 5;
        FeedNpcDialoguePacket(mode, peer, fakeNpc);
        const auto* actor = g_world.GetGameActorByAID(kDialogueNpcId);
        Require(actor && actor->m_job == 111, "server-shaped hidden NPC idle did not register the prompt actor");
        FeedNpcDialoguePacket(mode, peer, NpcIdFrame(0x0142, 2, kDialogueNpcId, 6));
        UINpcInputWnd* const numericInput = g_windowMgr.m_npcInputWnd;
        Require(numericInput && numericInput->m_show && numericInput->GetNpcId() == kDialogueNpcId
            && numericInput->GetInputMode() == UINpcInputWnd::InputMode::Number,
            "production 0x0142 packet did not activate the real numeric input window");
        numericInput->GetEditCtrl()->SetText("0");
        connection->Disconnect();
        Require(numericInput->HandleKeyDown(VK_RETURN), "offline numeric-input Enter key was not consumed");
        Require(numericInput->m_show && numericInput->GetNpcId() == kDialogueNpcId
            && std::string(numericInput->GetInputText()) == "0",
            "failed numeric input did not retain the typed zero and NPC prompt");
        RequireNpcRetryState(mode, kDialogueNpcId, "numeric input");
    }
    {
        LoopbackPeer peer(*connection);
        UINpcInputWnd* const numericInput = g_windowMgr.m_npcInputWnd;
        Require(numericInput && numericInput->HandleKeyDown(VK_RETURN),
            "numeric zero retry key was not handled");
        const std::vector<u8> captured = peer.ReceiveExact(10);
        Require(captured == std::vector<u8>({0x43,0x01,0x44,0x33,0x22,0x11,0,0,0,0}),
            "numeric zero retry did not emit the exact 0x0143 frame");
        Require(!numericInput->m_show && mode.m_isOnQuest != 0 && mode.m_lastNaid == kDialogueNpcId,
            "successful numeric input did not hide the prompt while retaining the NPC interaction");

        constexpr u32 unknownNpcId = kDialogueNpcId + 1;
        FeedNpcDialoguePacket(mode, peer, NpcIdFrame(0x00b5, 2, kDialogueNpcId, 6));
        auto* say = g_windowMgr.m_sayDialogWnd;
        FeedNpcDialoguePacket(mode, peer, NpcIdFrame(0x01d4, 2, unknownNpcId, 6));
        Require(say && say->HasActionButton() && say->IsNextAction()
                && !numericInput->m_show && mode.m_lastNaid == kDialogueNpcId,
            "unknown string-prompt NPC cleared the active next action or changed its owner");
        FeedNpcDialoguePacket(mode, peer, menuFrame);
        auto* menu = g_windowMgr.m_npcMenuWnd;
        FeedNpcDialoguePacket(mode, peer, NpcIdFrame(0x01d4, 2, unknownNpcId, 6));
        Require(menu && menu->m_show && menu->GetNpcId() == kDialogueNpcId
                && !numericInput->m_show && mode.m_lastNaid == kDialogueNpcId,
            "unknown string-prompt NPC hid the active menu");

        FeedNpcDialoguePacket(mode, peer, NpcIdFrame(0x01d4, 2, 0, 6));
        Require(numericInput->m_show && numericInput->GetNpcId() == 0
                && numericInput->GetInputMode() == UINpcInputWnd::InputMode::String
                && !menu->m_show && mode.m_lastNaid == kDialogueNpcId,
            "legacy zero-ID prompt failed to open or replaced the tracked NPC");
        numericInput->GetEditCtrl()->SetText("Hi");
        Require(numericInput->HandleKeyDown(VK_RETURN) && numericInput->HandleKeyDown(VK_ESCAPE)
                && !numericInput->m_show
                && SelectSocket(peer.peer.value, true, false, std::chrono::milliseconds(50)) == 0,
            "zero-ID prompt sent a reply or failed to close locally");

        FeedNpcDialoguePacket(mode, peer, NpcIdFrame(0x01d4, 2, kDialogueNpcId, 6));
        UINpcInputWnd* const input = g_windowMgr.m_npcInputWnd;
        Require(input && input->m_show && input->GetNpcId() == kDialogueNpcId
            && input->GetInputMode() == UINpcInputWnd::InputMode::String,
            "production string-input packet did not activate the real input window");
        input->GetEditCtrl()->SetText("Hi");
        RequireNpcRetryState(mode, kDialogueNpcId, "initial string input");
        connection->Disconnect();
        Require(input->HandleKeyDown(VK_RETURN), "string-input return key was not handled");
        Require(input->m_show && input->GetNpcId() == kDialogueNpcId
            && std::string(input->GetInputText()) == "Hi",
            "failed string-input send hid the input or discarded its text/NPC context");
        RequireNpcRetryState(mode, kDialogueNpcId, "string input");
    }
    {
        LoopbackPeer peer(*connection);
        UINpcInputWnd* const input = g_windowMgr.m_npcInputWnd;
        Require(input && input->HandleKeyDown(VK_RETURN), "string-input retry key was not handled");
        const std::vector<u8> captured = peer.ReceiveExact(11);
        Require(captured == std::vector<u8>({0xd5,0x01,0x0b,0x00,0x44,0x33,0x22,0x11,0x48,0x69,0x00}),
            "successful NPC string retry emitted incorrect 0x01d5 bytes");
        Require(!input->m_show && mode.m_isOnQuest != 0 && mode.m_lastNaid == kDialogueNpcId,
            "successful NPC string submission incorrectly released the ongoing interaction");

        FeedNpcDialoguePacket(mode, peer, NpcIdFrame(0x01d4, 2, kDialogueNpcId, 6));
        input->GetEditCtrl()->SetText(std::string(71, 'A').c_str());
        Require(input->HandleKeyDown(VK_RETURN), "oversized string-input return key was not handled");
        Require(input->m_show && input->GetNpcId() == kDialogueNpcId
            && std::string(input->GetInputText()) == std::string(71, 'A'),
            "71-byte NPC string did not preserve the active prompt and input");
        Require(SelectSocket(peer.peer.value, true, false, std::chrono::milliseconds(50)) == 0,
            "rejected 71-byte NPC string emitted a packet");
        input->GetEditCtrl()->SetText(std::string(70, 'A').c_str());
        Require(input->HandleKeyDown(VK_RETURN), "70-byte string submission key was not handled");
        std::vector<u8> expectedString{0xd5,0x01,0x4f,0x00,0x44,0x33,0x22,0x11};
        expectedString.insert(expectedString.end(), 70, static_cast<u8>('A'));
        expectedString.push_back(0);
        const std::vector<u8> sizeBoundaryCaptured = peer.ReceiveExact(expectedString.size());
        Require(sizeBoundaryCaptured == expectedString,
            "70-byte NPC string did not emit the exact selected variable frame");
        Require(!input->m_show && mode.m_isOnQuest != 0 && mode.m_lastNaid == kDialogueNpcId,
            "accepted 70-byte NPC string closed the interaction incorrectly");

        FeedNpcDialoguePacket(mode, peer, NpcIdFrame(0x01d4, 2, kDialogueNpcId, 6));
        Require(g_windowMgr.GetFocusedNpcStringInput() == input,
            "NPC string prompt did not own the UTF-16 input route");
        for (const char16_t unit : std::u16string_view(u"caf\u00e9\U0001f600")) {
            input->OnUtf16Character(unit);
        }
        input->OnUtf16Character(u'\b');
        Require(std::string(input->GetInputText()) == "caf\xc3\xa9",
            "NPC string prompt failed to remove a complete Unicode character");
        const int previousCodePage = g_codePage;
        g_codePage = 1252;
        const bool handled = input->HandleKeyDown(VK_RETURN);
        g_codePage = previousCodePage;
        const std::vector<u8> expectedAccented{0xd5,0x01,0x0d,0x00,0x44,0x33,0x22,0x11,'c','a','f',0xe9,0x00};
        Require(handled && peer.ReceiveExact(expectedAccented.size()) == expectedAccented,
            "NPC string Unicode draft did not emit the selected code-page bytes");

        FeedNpcDialoguePacket(mode, peer, NpcIdFrame(0x01d4, 2, kDialogueNpcId, 6));
        input->GetEditCtrl()->SetText("Stale");
        FeedNpcDialoguePacket(mode, peer, NpcIdFrame(0x0080, 2, kDialogueNpcId, 7));
        Require(!input->m_show && !g_world.GetGameActorByAID(kDialogueNpcId)
                && mode.m_isOnQuest == 0 && mode.m_lastNaid == 0,
            "NPC vanish retained its string prompt or interaction lock");
        FeedNpcDialoguePacket(mode, peer, NpcIdFrame(0x01d4, 2, kDialogueNpcId, 6));
        Require(!input->m_show && mode.m_lastNaid == 0
                && !mode.SendMsg(CGameMode::GameMsg_RequestNpcInputString, kDialogueNpcId,
                    reinterpret_cast<msgparam_t>("Stale"), 0)
                && SelectSocket(peer.peer.value, true, false, std::chrono::milliseconds(50)) == 0,
            "retired NPC accepted a late prompt or string submission");

        std::vector<u8> textFrame(8 + 12, 0);
        textFrame[0] = 0xb4;
        textFrame[2] = static_cast<u8>(textFrame.size());
        textFrame[3] = static_cast<u8>(textFrame.size() >> 8);
        textFrame[4] = static_cast<u8>(kDialogueNpcId);
        textFrame[5] = static_cast<u8>(kDialogueNpcId >> 8);
        textFrame[6] = static_cast<u8>(kDialogueNpcId >> 16);
        textFrame[7] = static_cast<u8>(kDialogueNpcId >> 24);
        std::memcpy(textFrame.data() + 8, "Keep this", 10);
        FeedNpcDialoguePacket(mode, peer, textFrame);
        UISayDialogWnd* const say = g_windowMgr.m_sayDialogWnd;
        Require(say && say->m_show && say->GetDisplayText().find("Keep this") != std::string::npos,
            "NPC say text fixture did not reach the real say window");

        FeedNpcDialoguePacket(mode, peer, NpcIdFrame(0x00b5, 2, kDialogueNpcId, 6));
        FeedNpcDialoguePacket(mode, peer, NpcIdFrame(0x08d6, 2, kDialogueNpcId + 1, 6));
        FeedNpcDialoguePacket(mode, peer, NpcIdFrame(0x08d6, 2, 0, 6));
        Require(say->GetDisplayText() == "Keep this" && say->IsNextAction(),
            "clear for a different or absent NPC changed the active dialog");
        FeedNpcDialoguePacket(mode, peer, NpcIdFrame(0x08d6, 2, kDialogueNpcId, 6));
        FeedNpcDialoguePacket(mode, peer, NpcIdFrame(0x08d6, 2, kDialogueNpcId, 6));
        Require(g_windowMgr.m_sayDialogWnd == say && say->m_show && say->GetDisplayText().empty()
            && !say->HasActionButton() && mode.m_isOnQuest && mode.m_lastNaid == kDialogueNpcId,
            "script clear changed dialog ownership or left text or an action visible");
        Require(SelectSocket(peer.peer.value, true, false, std::chrono::milliseconds(20)) == 0,
            "script clear emitted a dialogue action reply");
        FeedNpcDialoguePacket(mode, peer, textFrame);
        Require(say->GetDisplayText() == "Keep this", "following script text appended to the cleared page");

        auto* oldShop = static_cast<UIItemShopWnd*>(g_windowMgr.MakeWindow(UIWindowMgr::WID_ITEMSHOPWND));
        Require(oldShop && oldShop->m_show, "could not stage the prior NPC shop control");
        FeedNpcDialoguePacket(mode, peer, NpcIdFrame(0x00c4, 2, kDialogueNpcId, 6));
        UIChooseSellBuyWnd* const shopChooser = g_windowMgr.m_chooseSellBuyWnd;
        Require(shopChooser && shopChooser->m_show && oldShop->m_show == 0,
            "inbound 0x00c4 did not replace old shop controls with the deal chooser");
        Require(say->m_show && say->GetDisplayText().find("Keep this") != std::string::npos,
            "opening the deal chooser discarded the active say dialog/text");
        shopChooser->HandleKeyDown(VK_ESCAPE);
        Require(shopChooser->m_show == 0 && oldShop->m_show == 0 && say->m_show == 0,
            "local shop cancel did not close both shop and NPC dialogue windows");
        Require(SelectSocket(peer.peer.value, true, false, std::chrono::milliseconds(50)) == 0,
            "local shop cancel emitted a script-menu cancel or close packet");
        g_session.ClearNpcShopState();

        struct RestoreNpcLocale {
            ServiceType service = g_serviceType;
            bool multi = g_multiLang;
            int page = g_codePage;
            ~RestoreNpcLocale() { g_serviceType = service; g_multiLang = multi; g_codePage = page; }
        } restoreLocale;
        g_serviceType = ServiceGermany;
        g_multiLang = true;
        g_codePage = 1252;
        std::fill(textFrame.begin() + 8, textFrame.end(), 0);
        textFrame[8] = 0xf0; // CP1254 g-breve, distinct from CP1252 eth.
        FeedNpcDialoguePacket(mode, peer, textFrame);
        Require(g_windowMgr.m_sayDialogWnd && g_windowMgr.m_sayDialogWnd->GetVisibleText() == "\xC4\x9F",
            "German service must apply the Turkish charset marker before layout");
    }
    {
        LoopbackPeer peer(*connection);
        g_windowMgr.CloseNpcDialogWindows();
        constexpr u32 tombId = kDialogueNpcId + 1;
        constexpr u32 scriptedNpcId = kDialogueNpcId + 2;
        auto spawnNpc = [&](u32 id, int job) {
            auto frame = NpcIdFrame(0x02ee, 2, id, 60);
            frame[16] = static_cast<u8>(job);
            frame[17] = static_cast<u8>(job >> 8);
            frame[50] = 1;
            frame[52] = 0x40;
            frame[53] = frame[54] = 5;
            FeedNpcDialoguePacket(mode, peer, frame);
            Require(g_world.GetGameActorByAID(id), "dialogue owner did not spawn");
        };
        auto openDialogue = [&](u32 id) {
            constexpr char message[] = "Fixture dialogue";
            auto frame = NpcIdFrame(0x00b4, 4, id, 8 + sizeof(message));
            frame[2] = static_cast<u8>(frame.size());
            std::memcpy(frame.data() + 8, message, sizeof(message));
            FeedNpcDialoguePacket(mode, peer, frame);
            FeedNpcDialoguePacket(mode, peer, NpcIdFrame(0x00b6, 2, id, 6));
            Require(g_windowMgr.m_sayDialogWnd && g_windowMgr.m_sayDialogWnd->m_show
                    && mode.m_isOnQuest && mode.m_lastNaid == id,
                "dialogue did not activate for its owner");
        };
        char tombAct[MAX_PATH]{}, tombSpr[MAX_PATH]{};
        Require(ResolveNonPcSpritePaths(565, tombAct, tombSpr)
            && std::string(tombAct) == "data\\sprite\\NPC\\MOB_TOMB.act"
            && std::string(tombSpr) == "data\\sprite\\NPC\\MOB_TOMB.spr",
            "MVP tomb did not resolve through the NPC sprite table");
        spawnNpc(tombId, 565);
        spawnNpc(scriptedNpcId, 111);
        openDialogue(scriptedNpcId);
        FeedNpcDialoguePacket(mode, peer, NpcIdFrame(0x0080, 2, scriptedNpcId, 7));
        Require(g_windowMgr.m_sayDialogWnd->m_show && mode.m_isOnQuest && mode.m_lastNaid == scriptedNpcId,
            "scripted NPC disappearance interrupted its dialogue");

        g_windowMgr.CloseNpcDialogWindows();
        openDialogue(tombId);
        FeedNpcDialoguePacket(mode, peer, NpcIdFrame(0x0080, 2, scriptedNpcId, 7));
        Require(g_windowMgr.m_sayDialogWnd->m_show && mode.m_isOnQuest && mode.m_lastNaid == tombId,
            "unrelated actor disappearance interrupted tomb dialogue");
        FeedNpcDialoguePacket(mode, peer, NpcIdFrame(0x0080, 2, tombId, 7));
        Require(!g_world.GetGameActorByAID(tombId) && !g_windowMgr.m_sayDialogWnd->m_show
                && mode.m_isOnQuest == 0 && mode.m_lastNaid == 0,
            "tomb disappearance retained dialogue or interaction lock");

        spawnNpc(tombId, 565);
        openDialogue(tombId);
        mode.m_isPlayerDead = 1;
        FeedNpcDialoguePacket(mode, peer, NpcIdFrame(0x0080, 2, tombId, 7));
        Require(!g_world.GetGameActorByAID(tombId) && !g_windowMgr.m_sayDialogWnd->m_show
                && mode.m_isOnQuest != 0 && mode.m_lastNaid == 0,
            "tomb disappearance cleared the dead player's world input lock");
        mode.m_isPlayerDead = 0;
        Require(SelectSocket(peer.peer.value, true, false, std::chrono::milliseconds(30)) == 0,
            "tomb disappearance emitted an NPC action packet");

        CPlayer localPlayer;
        constexpr u32 localGid = 0x22113344;
        localPlayer.m_gid = localGid;
        struct RestoreWorldPlayer {
            CWorld& world;
            CPlayer* player;
            ~RestoreWorldPlayer() { world.m_player = player; }
        } restorePlayer{g_world, g_world.m_player};
        g_world.m_player = &localPlayer;

        openDialogue(scriptedNpcId);
        auto death = NpcIdFrame(0x0080, 2, localGid, 7);
        death[6] = 1;
        FeedNpcDialoguePacket(mode, peer, death);
        Require(mode.m_isPlayerDead && mode.m_isOnQuest, "local death did not lock world input");
        FeedNpcDialoguePacket(mode, peer, NpcIdFrame(0x00b6, 2, scriptedNpcId, 6));
        Require(g_windowMgr.m_sayDialogWnd->HandleKeyDown(VK_RETURN),
            "dead player could not acknowledge the server's NPC close");
        Require(peer.ReceiveExact(6) == NpcIdFrame(0x0146, 2, scriptedNpcId, 6)
                && !g_windowMgr.m_sayDialogWnd->m_show && mode.m_lastNaid == 0 && mode.m_isOnQuest,
            "NPC close while dead failed to acknowledge or released the death lock");
        Require(!mode.SendMsg(CGameMode::GameMsg_RequestNpcContact, scriptedNpcId, 0, 0)
                && SelectSocket(peer.peer.value, true, false, std::chrono::milliseconds(30)) == 0,
            "dead player sent NPC contact after acknowledging Close");

        FeedNpcDialoguePacket(mode, peer, NpcIdFrame(0x0148, 2, localGid, 8));
        Require(!mode.m_isPlayerDead && !mode.m_isOnQuest
                && mode.SendMsg(CGameMode::GameMsg_RequestNpcContact, scriptedNpcId, 0, 0),
            "local revival failed to restore NPC contact");
        auto contact = NpcIdFrame(0x0090, 2, scriptedNpcId, 7);
        contact[6] = 1;
        Require(peer.ReceiveExact(7) == contact, "NPC contact after revival used the wrong frame");
    }

    connection->Disconnect();
    g_windowMgr.CloseNpcDialogWindows();
    mode.OnExit();
    router.Clear();
    RegisterDefaultGameModePacketHandlers(router);
    SkillPacketReplayAccess::Restore(oldMode, oldModeType);
    std::cout << "{\"case_id\":\"npc_dialogue_actions_retry\",\"contract_id\":\"PK25.03\",\"fixture_id\":\"PK25-03-selected-20080910-dialogue-actions\",\"receive_path\":\"production packet loop/router; actual say/menu/input/shop windows\",\"failed_actions_retain_interaction\":true,\"next_wire_hex\":\"b90044332211\",\"close_wire_hex\":\"460144332211\",\"menu_cancel_wire_hex\":\"b80044332211ff\",\"sparse_menu_choice3_wire_hex\":\"b8004433221103\",\"numeric_zero_wire_hex\":\"43014433221100000000\",\"string_wire_hex\":\"d5010b0044332211486900\",\"string_max_70_accept_71_reject\":true,\"shop_cancel_local_only_say_text_retained_on_handoff\":true,\"outcome\":\"PASS\"}" << std::endl;
}

#if RO_ENABLE_QT6_UI
// Run --stylist-only from the game directory with the clothing GRF installed.
void StylistReplay()
{
    g_readFolderFirst = 1;
    ro::RegisterClientArchives(false);
    ro::RegisterClientResources();
    g_session.m_playerJob = 1;
    g_session.m_sex = 1;
    CGameMode mode;
    mode.m_world = &g_world;
    SkillPacketReplayAccess::SetCurrent(&mode);
    auto& router = GetProductionGameModePacketRouter();
    router.Clear();
    RegisterDefaultGameModePacketHandlers(router);
    auto& connection = *CRagConnection::instance();
    LoopbackPeer peer(connection);
    constexpr char options[] = " ~ Cloth color: ~ Hairstyle: ~ Hair color:OM-Stylist-v1 1 1 0 42 8 27";
    auto frame = NpcIdFrame(0xb7, 4, kDialogueNpcId, 8 + sizeof(options));
    frame[2] = static_cast<u8>(frame.size());
    std::memcpy(frame.data()+8, options, sizeof(options));
    Require(!g_world.GetGameActorByAID(kDialogueNpcId), "expected absent actor");
    enum Scenario { Apply, Expired, Cancel, Timeout };
    for (auto scenario : {Apply, Expired, Cancel, Timeout}) {
        FeedNpcDialoguePacket(mode, peer, frame);
        auto* menu = g_windowMgr.m_npcMenuWnd;
        Require(menu && menu->Stylist(), "expected Qt Stylist with local assets");
        int thumbnails = 0;
        for (const auto& entry : menu->Stylist()->model.value("controls").toList()) {
            const auto tile = entry.toMap();
            if (tile.value("action").toInt() < UIStylist::Choice) continue;
            const auto url = tile.value("sample").toString();
            const auto prefix = QStringLiteral("image://openmidgard/");
            Require(url.startsWith(prefix + "art/") && !ro::qtui::Artwork::lookup(url.mid(prefix.size())).isNull(),
                "Stylist hairstyle tile missing its direct image");
            ++thumbnails;
        }
        Require(thumbnails > 0, "Stylist did not project any hairstyles");
        auto click = [&](int x, int y) {
            menu->OnLBtnDown(menu->m_x+x,menu->m_y+y);
            menu->OnLBtnUp(menu->m_x+x,menu->m_y+y);
        };
        click(455,55); // Clothing
        click(512,310); // second page
        click(490,176); // dye 27
        Require(menu->Stylist()->packed()==101027, "clothing preview did not select #27");
        if (scenario == Expired) StylistReplayAccess::Expire(*menu);
        click(470,350);
        if (scenario == Expired) {
            Require(peer.ReceiveExact(14)==std::vector<u8>({0xb8,0,0x44,0x33,0x22,0x11,255,
                0x90,0,0x44,0x33,0x22,0x11,1}), "expired Stylist did not renew conversation");
            FeedNpcDialoguePacket(mode, peer, frame);
        }
        Require(peer.ReceiveExact(7)==std::vector<u8>({0xb8,0,0x44,0x33,0x22,0x11,4}),
            "expected editor menu selection");
        Require(menu->WaitingForStylist(kDialogueNpcId) && !menu->WaitingForStylist(kDialogueNpcId+1),
            "editor was not bound to the menu NPC");
        if (scenario == Timeout) {
            StylistReplayAccess::Timeout(*menu);
            menu->OnProcess();
        } else if (scenario == Cancel) menu->HandleKeyDown(VK_ESCAPE);
        else FeedNpcDialoguePacket(mode, peer, NpcIdFrame(0x142,2,kDialogueNpcId,6));
        auto expected = NpcIdFrame(0x143,2,kDialogueNpcId,10);
        const u32 value = (scenario == Cancel || scenario == Timeout) ? 0 : 101027;
        for(int i=0;i<4;i++) expected[6+i] = static_cast<u8>(value >> (8*i));
        Require(peer.ReceiveExact(10)==expected, "wrong Stylist numeric input");
        Require(!menu->m_show && !mode.m_isOnQuest && !mode.m_lastNaid,
            "editor retained the NPC conversation");
    }
    connection.Disconnect();
    SkillPacketReplayAccess::SetCurrent(nullptr);
    std::cout << "Stylist apply and cancel passed\n";
}
#endif

#if RO_ENABLE_QT6_UI
void RefineReplay()
{
    CGameMode mode;
    mode.m_world = &g_world;
    SkillPacketReplayAccess::SetCurrent(&mode);
    auto& router = GetProductionGameModePacketRouter();
    router.Clear();
    RegisterDefaultGameModePacketHandlers(router);
    auto& connection = *CRagConnection::instance();
    LoopbackPeer peer(connection);
    auto menu = [&](const std::string& options) {
        auto frame = NpcIdFrame(0xb7, 4, kDialogueNpcId, 9 + options.size());
        frame[2] = static_cast<u8>(frame.size());
        frame[3] = static_cast<u8>(frame.size() >> 8);
        std::memcpy(frame.data()+8, options.c_str(), options.size()+1);
        FeedNpcDialoguePacket(mode, peer, frame);
    };
    menu("Armor:Weapon");
    auto* wnd = g_windowMgr.m_npcMenuWnd;
    Require(wnd && !wnd->Refine(), "ordinary gear menu triggered forge");
    auto click = [&](int x, int y) {
        wnd->OnLBtnDown(wnd->m_x+x,wnd->m_y+y);
        wnd->OnLBtnUp(wnd->m_x+x,wnd->m_y+y);
    };
    auto expect = [&](u8 request) {
        Require(peer.ReceiveExact(7)==std::vector<u8>({0xb8,0,0x44,0x33,0x22,0x11,2}),
            "expected one blacksmith selection");
        FeedNpcDialoguePacket(mode,peer,NpcIdFrame(0x142,2,kDialogueNpcId,6));
        auto input = NpcIdFrame(0x143,2,kDialogueNpcId,10);
        input[6]=request;
        Require(peer.ReceiveExact(10)==input, "incorrect upgrade request");
        Require(wnd->Refine()->phase==UIRefine::Result, "not waiting for result");
    };
    menu("Close:OM-Forge-v1 10000 0 0 0 2 2321 1 4 100 2000 985 5 3 1151 2 5 100 5000 984 2");
    Require(wnd->Refine() && wnd->Refine()->selectedSlot()==2,"armor not selected");
    click(472,310);
    click(472,310); // duplicate during handshake
    expect(22);
    menu("Close:OM-Forge-v1 4000 1 2321 4 2 2321 4 4 60 2000 985 2 3 1151 2 5 100 5000 984 2");
    Require(wnd->m_show && wnd->Refine()->selectedSlot()==2,"did not retain armor");
    click(90,148);
    Require(wnd->Refine()->selectedSlot()==3 && !wnd->Refine()->hit(450,310)
        && !wnd->Refine()->hit(330,310),"insufficient stock or Zeny allowed upgrade");
    click(90,90);
    click(480,310);
    Require(wnd->Refine()->hit(480,310)==UIRefine::Back && wnd->Refine()->phase==UIRefine::Ready,
        "risk could be confirmed by repeating review click");
    click(330,310);
    expect(23);
    menu("Close:OM-Forge-v1 2000 2 2321 4 3 1151 2 5 100 500 984 2");
    Require(wnd->m_show && !wnd->Refine()->selectedSlot(),"broken gear silently retargeted");
    click(60,90);
    Require(wnd->Refine()->hit(450,310)==0, "bulk action allowed without enough ore");
    click(320,310);
    expect(31);
    menu("Close:OM-Forge-v1 1500 1 1151 3 3 1151 3 5 100 500 984 1");
    Require(wnd->Refine()->selectedSlot()==3,"weapon not retained after single upgrade");
    wnd->HandleKeyDown(VK_ESCAPE);
    Require(peer.ReceiveExact(7).back()==255 && !wnd->m_show && !mode.m_isOnQuest,"forge did not close");
    connection.Disconnect();
    SkillPacketReplayAccess::SetCurrent(nullptr);
    std::cout << "Blacksmith replay passed\n";
}
#endif
