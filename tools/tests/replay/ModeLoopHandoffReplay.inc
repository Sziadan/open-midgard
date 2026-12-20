void MapToLoginModeHandoffReplay(const std::function<void(CGameMode&, LoopbackPeer&)>& chooseReturn = {},
    bool disconnectTimeouts = false)
{
    SetCase(disconnectTimeouts ? "disconnect_timeout_mode_handoff" : "map_to_login_mode_handoff",
        disconnectTimeouts ? "PK03.04" : "PK10.04",
        disconnectTimeouts ? "PK03.04-wrapped-network-timeout" : "PK10.04-return-and-reconnect-refusal",
        "production map router -> CModeMgr::Run -> CLoginMode::OnInit -> login or character UI");
    MapTransitionLifetimeSnapshot saved;
    const CModeMgr manager = g_modeMgr;
    [[maybe_unused]] ReplayModeQuitQueue quitQueue;
    g_windowMgr.RemoveAllWindows();
    SkillPacketReplayAccess::SetCurrent(nullptr);
    const std::string charServerAddr = g_session.m_charServerAddr;
    const int charServerPort = g_session.m_charServerPort;
    const u32 userLevel = g_session.m_userLevel;
    const auto petStatus = g_session.m_petStatus;
    const auto digitClock = g_session.m_digitClock;
    const std::string accountAddr = g_accountAddr;
    const std::string accountPort = g_accountPort;
    const bool multiLang = g_multiLang;
    const std::string loginStatus = g_windowMgr.GetLoginStatus();
    std::string pendingStatus;
    AdoptPendingLoginStatus(pendingStatus);
    CRagConnection& connection = *CRagConnection::instance();
    connection.Disconnect();
    ClearPendingDisconnectAction();
    CGameModePacketRouter& router = GetProductionGameModePacketRouter();
    router.Clear();
    RegisterDefaultGameModePacketHandlers(router);

    struct OutgoingMode final : CGameMode {
        std::function<void(CGameMode&)> run;
        bool& retired;
        OutgoingMode(std::function<void(CGameMode&)> runFrame, bool& retiredFlag)
            : run(std::move(runFrame)), retired(retiredFlag) {}
        void OnInit(const char*) override {}
        void OnExit() override { retired = true; }
        int OnRun() override { run(*this); return 1; }
    };
    struct IncomingMode final : LoginModeReplayAccess {
        std::function<void(LoginModeReplayAccess&)> verify;
        explicit IncomingMode(std::function<void(LoginModeReplayAccess&)> verifyFrame)
            : verify(std::move(verifyFrame)) {}
        int OnRun() override
        {
            verify(*this);
            g_modeMgr.Quit();
            return 1;
        }
    };

    SocketOwner listener(socket(AF_INET, SOCK_STREAM, IPPROTO_TCP));
    Require(listener.value != INVALID_SOCKET, "character server listener creation failed");
    sockaddr_in address{};
    address.sin_family = AF_INET;
    address.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    Require(bind(listener.value, reinterpret_cast<sockaddr*>(&address), sizeof(address)) == 0
        && listen(listener.value, 1) == 0, "character server listener setup failed");
    socklen_t addressLength = sizeof(address);
    Require(getsockname(listener.value, reinterpret_cast<sockaddr*>(&address), &addressLength) == 0,
        "character server listener port query failed");

    for (const bool returning : {true, false}) {
        g_session.m_pendingReturnToCharSelect = 0;
        g_session.m_aid = 0x11223344u;
        g_session.m_authCode = 0x55667788u;
        g_session.m_userLevel = 0x99aabbccu;
        g_session.m_sex = 1;
        std::snprintf(g_session.m_charServerAddr, sizeof(g_session.m_charServerAddr), "%s", "127.0.0.1");
        g_session.m_charServerPort = ntohs(address.sin_port);
        LoopbackPeer mapPeer(connection);
        bool retired = false;
        bool verified = false;
        int outgoingFrames = 0;
        const auto driveMap = [&](CGameMode& mode) {
            Require(++outgoingFrames == 1, "the terminal game mode ran again before login");
            if (returning) {
                if (chooseReturn) chooseReturn(mode, mapPeer);
                else Require(mode.SendMsg(CGameMode::GameMsg_RequestReturnToCharSelect, 0, 0, 0) != 0,
                    "could not activate the return-to-character request");
                Require(mapPeer.ReceiveExact(3) == std::vector<u8>{0xb2, 0x00, 0x01},
                    "could not issue the production return-to-character request");
            } else if (disconnectTimeouts) {
                Require(mode.SendMsg(CGameMode::GameMsg_RequestExitToWindows, 0, 0, 0) != 0
                    && mapPeer.ReceiveExact(4) == std::vector<u8>{0x8a, 0x01, 0, 0},
                    "could not issue the production exit request for timeout");
            } else {
                mode.m_mapLoadingStage = CGameMode::MapLoading_AwaitReconnect;
                mode.m_mapLoadingStartTick = GetTickCount();
            }
            if (disconnectTimeouts) {
                const auto action = returning ? PendingDisconnectAction::ReturnToCharSelect
                    : PendingDisconnectAction::ExitToWindows;
                constexpr u32 start = 0xffffff00u;
                MarkPendingDisconnectActionSent(start);
                const auto generation = g_modeMgr.GetOperationGeneration();
                Require(mode.ProcessNetworkUpdate(connection, router, 8, start + 14999u)
                    && connection.IsOpen() && GetPendingDisconnectAction() == action
                    && g_modeMgr.GetOperationGeneration() == generation,
                    "disconnect expired before its true network update deadline");
                Require(!mode.ProcessNetworkUpdate(connection, router, 8, start + 15000u)
                    && !connection.IsOpen() && GetPendingDisconnectAction() == PendingDisconnectAction::None
                    && g_modeMgr.GetOperationGeneration() == generation + 1
                    && g_modeMgr.GetLastOperation() == ModeOperationKind::Switch,
                    "disconnect did not switch to login at the network update deadline");
                return;
            }
            const std::vector<u8> reply = returning ? std::vector<u8>{0xb3, 0x00, 0x01}
                : std::vector<u8>{0x81, 0x00, 0x08};
            mapPeer.Send(reply);
            WaitKernelPending(PacketStreamReplayAccess::Native(connection), static_cast<int>(reply.size()));
            GameModePacketLoopResult result{};
            Require(!mode.ProcessNetworkUpdate(connection, router, 8, GetTickCount(), &result)
                && result.packetsDispatched == 1 && result.modeOperationRequested && !connection.IsOpen(),
                "map reply failed to schedule the production login handoff");
        };
        const auto verifyLogin = [&](LoginModeReplayAccess& mode) {
            Require(retired && g_session.m_pendingReturnToCharSelect == 0,
                "login ran before game teardown or retained consumed return intent");
            if (returning) {
                Require(g_windowMgr.GetLoginStatus() == "Login: waiting for character list..."
                    && mode.WaitingForCharacterList() && !g_windowMgr.m_loginWnd,
                    "return acknowledgement opened sign-in instead of reconnecting to characters");
                Require(SelectSocket(listener.value, true, false, std::chrono::milliseconds(2000)) > 0,
                    "return path did not connect to the cached character endpoint");
                SocketOwner charPeer(accept(listener.value, nullptr, nullptr));
                Require(charPeer.value != INVALID_SOCKET, "could not accept the character reconnect");
                const std::vector<u8> expected{0x65, 0x00, 0x44, 0x33, 0x22, 0x11, 0x88, 0x77, 0x66, 0x55,
                    0xcc, 0xbb, 0xaa, 0x99, 0x00, 0x00, 0x01};
                Require(ReceiveExactSocket(charPeer.value, expected.size()) == expected,
                    "return path did not send the selected CA_ENTER credentials");
                std::vector<u8> charReply{0x44, 0x33, 0x22, 0x11, 0x6b, 0x00, 0x18, 0x00};
                charReply.resize(28);
                Require(::send(charPeer.value, reinterpret_cast<const char*>(charReply.data()),
                    static_cast<int>(charReply.size()), 0) == static_cast<int>(charReply.size()),
                    "character server could not send the raw echo and selected empty list");
                WaitKernelPending(PacketStreamReplayAccess::Native(connection), static_cast<int>(charReply.size()));
                mode.CLoginMode::OnRun();
                Require(!mode.WaitingForCharacterList() && mode.NextSubMode() == CLoginMode::LoginSubMode_CharSelect,
                    "login did not consume the raw account echo and framed character list");
                mode.CLoginMode::OnRun();
                Require(g_windowMgr.m_selectCharWnd && g_windowMgr.m_selectCharWnd->m_show && !g_windowMgr.m_loginWnd,
                    "character selection window did not open after the character reply");
                if (disconnectTimeouts) {
                    Require(g_windowMgr.GetLoginStatus() == "Login: disconnect timed out."
                        && LoginModeReplayAccess::DeferredStatus(mode).empty(),
                        "return timeout notice did not survive the transient character reconnect");
                }
            } else {
                Require(!connection.IsOpen() && g_windowMgr.m_loginWnd && g_windowMgr.m_loginWnd->m_show
                    && !g_windowMgr.m_selectCharWnd
                    && g_windowMgr.GetLoginStatus() == (disconnectTimeouts ? "Login: disconnect timed out."
                        : "Map server denied world authentication (code 8). Sign in again to retry.")
                    && LoginModeReplayAccess::DeferredStatus(mode).empty(),
                    "sign-in window did not consume and display the map authentication failure");
            }
            verified = true;
        };
        ModeRunServices services;
        services.presentLoading = [](const char*, float) {};
        services.createMode = [&](int type) -> CMode* {
            if (type == 1) {
                return new OutgoingMode(driveMap, retired);
            }
            Require(type == 0 && retired && !verified, "unexpected mode constructed during login handoff");
            return new IncomingMode(verifyLogin);
        };
        g_modeMgr.Run(1, "prontera.rsw", &services);
        Require(verified && outgoingFrames == 1, "map to login handoff did not complete exactly once");
        ConsumeReplayModeQuit();
        connection.Disconnect();
        g_windowMgr.RemoveAllWindows();
    }

    saved.Restore();
    g_modeMgr = manager;
    std::snprintf(g_session.m_charServerAddr, sizeof(g_session.m_charServerAddr), "%s", charServerAddr.c_str());
    g_session.m_charServerPort = charServerPort;
    g_session.m_userLevel = userLevel;
    g_session.m_petStatus = petStatus;
    g_session.m_digitClock = digitClock;
    g_accountAddr = accountAddr;
    g_accountPort = accountPort;
    g_multiLang = multiLang;
    g_windowMgr.SetLoginStatus(loginStatus);
    SetPendingLoginStatus(pendingStatus.c_str());
}

enum class ModeHandoffCase { MailRefusal, MailSuccess, Registration, Bid };

void ModeLoopHandoffReplayCase(ModeHandoffCase scenario)
{
    SetCase("same_world_mode_handoff","PK05.05","deployed-world-entry-regression","actual0091 -> terminal receive guard -> real CModeMgr::Run -> replacement mode drains tail");
    MapTransitionLifetimeSnapshot session;
    const CModeMgr manager=g_modeMgr;
    [[maybe_unused]] ReplayModeQuitQueue quitQueue;
    struct Restore {
        MapTransitionLifetimeSnapshot& session;const CModeMgr& manager;
        ~Restore(){g_windowMgr.RemoveAllWindows();session.Restore();g_modeMgr=manager;}
    } restore{session,manager};
    g_windowMgr.RemoveAllWindows();SkillPacketReplayAccess::SetCurrent(nullptr);
    ClearPendingDisconnectAction();g_session.m_pendingReturnToCharSelect=0;
    auto* connection=CRagConnection::instance();connection->Disconnect();LoopbackPeer peer(*connection);
    auto& router=GetProductionGameModePacketRouter();router.Clear();RegisterDefaultGameModePacketHandlers(router);
    int initialized=0,exited=0,firstRuns=0,replacementRuns=0,tailPackets=0,presented=0;
    bool oldModeRepeated=false;
    router.Register(0x007f,[&](CGameMode&,const PacketView&){++tailPackets;});
    std::vector<u8> packet(22);packet[0]=0x91;std::copy_n("prontera",8,packet.begin()+2);packet[18]=156;packet[20]=184;
    if (scenario == ModeHandoffCase::Registration) {
        // The pre-refusal and entry snapshots both contain the still-reserved item.
        const std::array<u8, 26> stock{0xe8, 2, 26, 0, 42, 0, 0xd9, 3, 0, 1, 2, 0};
        packet.insert(packet.end(), stock.begin(), stock.end());
        packet.insert(packet.end(), {0x50, 2, 5, 0x50, 2, 5});
        packet.insert(packet.end(), stock.begin(), stock.end());
    } else if (scenario == ModeHandoffCase::Bid) {
        // An unrelated loss notification precedes the owned bid result.
        packet.insert(packet.end(), {0x50, 2, 7, 0x50, 2, 1});
        std::array<u8, 95> page{0x52, 2, 95, 0, 1, 0, 0, 0, 1, 0, 0, 0, 0x42};
        std::copy_n("Handoff Auction Seller", 22, page.begin() + 16);
        page[40] = 0xf5;
        page[41] = 1;
        page[46] = 1;
        std::copy_n("Buyer", 5, page.begin() + 67);
        packet.insert(packet.end(), page.begin(), page.end());
    } else {
        packet.insert(packet.end(), {0x52, 2, 12, 0, 1, 0, 0, 0, 0, 0, 0, 0});
        const u8 result = scenario == ModeHandoffCase::MailRefusal ? 1 : 0;
        const u8 lateResult = scenario == ModeHandoffCase::MailRefusal ? 0 : 1;
        packet.insert(packet.end(), {0x49, 2, result, 0x49, 2, lateResult});
    }
    packet.insert(packet.end(), {0x89, 2, 20, 0, 0, 0, 30, 0, 0, 0, 0, 0});
    packet.insert(packet.end(), {0xca, 0, 0});
    packet.insert(packet.end(),{0x7f,0,0x12,0x34,0x56,0x78});
    u32 transactionTick = 0;
    MapTransitionServices mapServices;mapServices.presentLoading=[&](const char*,float){++presented;};
    struct ProbeMode : CGameMode {
        CRagConnection& connection;CGameModePacketRouter& router;int ordinal;
        int& initialized;int& exited;int& firstRuns;int& replacementRuns;int& tailPackets;bool& oldModeRepeated;
        ModeHandoffCase scenario;
        u32& transactionTick;
        LoopbackPeer& peer;
        const std::vector<u8>& packet;
        ProbeMode(CRagConnection& c,CGameModePacketRouter& r,int n,int& i,int& e,int& f,int& replacement,int& tails,bool& repeated,
            ModeHandoffCase handoffCase, u32& sentAt, LoopbackPeer& server, const std::vector<u8>& bytes)
            :connection(c),router(r),ordinal(n),initialized(i),exited(e),firstRuns(f),replacementRuns(replacement),tailPackets(tails),oldModeRepeated(repeated),
            scenario(handoffCase),transactionTick(sentAt),peer(server),packet(bytes){}
        bool HandsOffMail() const {
            return scenario == ModeHandoffCase::MailRefusal || scenario == ModeHandoffCase::MailSuccess;
        }
        void OnInit(const char* name) override {
            Require(std::string(name)=="prontera.rsw","same-world handoff changed requested world");
            std::snprintf(m_rswName,sizeof(m_rswName),"%s",name);m_mapLoadingStage=MapLoading_PresentScreen;++initialized;
            g_session.ClearNpcShopState(!m_preserveCommerceRepliesOnMapReload);
            if (ordinal != 1 && HandsOffMail()) {
                ro::commerce::ResetForMapEntry(m_preserveCommerceRepliesOnMapReload);
            }
            if (ordinal == 1) {
                g_session.m_cashShopPending = true;
                g_session.m_cashShopPendingQuote = g_session.m_cashShopQuote;
                g_session.m_shopUsesCash = true;
                g_session.m_cashShopPoints = 100;
                g_session.QueueNpcShopResult(NpcShopMode::Buy);
                if (scenario != ModeHandoffCase::Bid) {
                    m_auctionStaging.stagedIndex = 42;
                    m_auctionStaging.stagedItemId = 985;
                }
                m_auctionSearch.open = true;
                if (scenario == ModeHandoffCase::Registration) {
                    Require(RequestAuctionRegistration(100, 200, 2), "pre-warp auction registration did not send");
                    Require(peer.ReceiveExact(12) == Unhex("4d0264000000c80000000200"),
                        "pre-warp registration request differed from selected 024D");
                    transactionTick = m_auctionTransactionSentAt;
                } else if (scenario == ModeHandoffCase::Bid) {
                    AuctionSearchRow bidQuote;
                    bidQuote.auctionId = 0x42;
                    bidQuote.seller = "Handoff Auction Seller";
                    bidQuote.price = 100;
                    bidQuote.buyNow = 200;
                    m_auctionSearch.rows.push_back(bidQuote);
                    Require(RequestAuctionTransaction(AuctionTransaction::Bid, bidQuote, 150)
                        && peer.ReceiveExact(10) == Unhex("4f024200000096000000"),
                        "pre-warp auction bid did not send the selected 024F");
                    transactionTick = m_auctionTransactionSentAt;
                } else {
                    m_auctionSearch.awaitingReply = true;
                    m_auctionSearch.sentAt = 100;
                    m_auctionSearch.rows.emplace_back();
                    ro::commerce::Reset();
                    ro::commerce::state.mail.visible = true;
                    ro::commerce::Command mail;
                    mail.action = "mail";
                    mail.text = "Recipient";
                    mail.subject = "Handoff";
                    mail.body = "Hi";
                    std::vector<u8> expectedMail(72, 0);
                    expectedMail[0] = 0x48;
                    expectedMail[1] = 2;
                    expectedMail[2] = 72;
                    std::copy_n("Recipient", 9, expectedMail.begin() + 4);
                    std::copy_n("Handoff", 7, expectedMail.begin() + 28);
                    expectedMail[68] = 3;
                    expectedMail[69] = 'H';
                    expectedMail[70] = 'i';
                    Require(ro::commerce::Action(mail) && peer.ReceiveExact(expectedMail.size()) == expectedMail,
                        "pre-warp mail did not send the selected 0248");
                }
                peer.Send(packet);
            }
        }
        void OnExit() override {
            g_session.ClearNpcShopState(!m_preserveCommerceRepliesOnMapReload);
            ++exited;
        }
        int OnRun() override {
            GameModePacketLoopResult result{};
            if(ordinal==1){
                if(++firstRuns>1){oldModeRepeated=true;g_modeMgr.Quit();return 1;}
                Require(!ProcessNetworkUpdate(connection,router,128,GetTickCount(),&result)
                    && result.modeOperationRequested && tailPackets==0,"real0091 failed to stop old mode before queued tail");
                Require(g_session.m_cashShopPending && !g_session.m_shopUsesCash,
                    "warp discarded pending cash reply ownership or kept the old quote open");
            }else {
                const auto countNotice = [](const char* text) {
                    const auto& notices = g_windowMgr.GetChatEvents();
                    return std::count_if(notices.begin(), notices.end(),
                        [text](const UIChatEvent& event) { return event.text == text; });
                };
                const auto refusedMailBefore = countNotice("Mail could not be sent.");
                const auto sentMailBefore = countNotice("Mail sent.");
                const char* mailText = scenario == ModeHandoffCase::MailRefusal
                    ? "Mail could not be sent." : "Mail sent.";
                const auto countHistoryNotice = [mailText]() -> std::ptrdiff_t {
                    if (!g_windowMgr.m_chatWnd) return 0;
                    const auto& history = g_windowMgr.m_chatWnd->GetSourceHistory(false);
                    return std::count_if(history.begin(), history.end(),
                        [mailText](const SubChatRow& row) { return row.text == mailText; });
                };
                const auto mailHistoryBefore = countHistoryNotice();
                Require(connection.IsOpen() && !m_auctionSearch.open && m_auctionSearch.rows.empty(),
                    "replacement mode lost the connection or kept stale auction UI state");
                if (scenario == ModeHandoffCase::Registration) {
                    const bool pending = replacementRuns == 0;
                    Require(m_auctionTransaction == (pending ? AuctionTransaction::Register : AuctionTransaction::None)
                        && m_auctionStaging.stagedIndex == (pending ? 42 : 0)
                        && (!pending || (m_auctionStaging.stagedItemId == 985 && m_auctionTransactionSentAt == transactionTick)),
                        "registration ownership was lost or carried twice through the replacement");
                } else if (HandsOffMail()) {
                    Require(m_auctionStaging.stagedIndex == 42 && m_auctionStaging.stagedItemId == 985
                        && m_auctionSearch.awaitingReply == (replacementRuns == 0)
                        && m_auctionSearch.discardReply == (replacementRuns == 0) && m_auctionSearch.sentAt == 100,
                        "replacement mode lost ownership of the old search page");
                    Require(ro::commerce::state.mailPending == (replacementRuns == 0)
                        && !ro::commerce::state.mail.visible,
                        "replacement mode lost mail reply ownership or reopened the retired draft");
                } else {
                    const bool pending = replacementRuns == 0;
                    Require(m_auctionTransaction == (pending ? AuctionTransaction::Bid : AuctionTransaction::None)
                        && m_auctionTransactionSentAt == transactionTick && !m_auctionSearch.awaitingReply,
                        "replacement mode lost its pending bid or kept its old result page");
                    if (pending) {
                        Require(ProcessNetworkUpdate(connection, router, 1, GetTickCount(), &result)
                            && result.packetsDispatched == 1 && m_auctionTransaction == AuctionTransaction::Bid,
                            "unsolicited auction loss consumed the inherited bid");
                        Require(ProcessNetworkUpdate(connection, router, 1, GetTickCount(), &result)
                            && result.packetsDispatched == 1 && m_auctionTransaction == AuctionTransaction::None
                            && m_auctionSearch.awaitingReply && m_auctionSearch.discardReply
                            && m_auctionSearch.query.kind == AuctionSearchKind::OwnBids,
                            "delayed bid success did not own the pushed page in the replacement");
                        ro::UiMessageStrings strings;
                        strings.Load();
                        const auto& notices = g_windowMgr.GetChatEvents();
                        Require(!notices.empty() && notices.back().text == strings.Get(1088, "You have placed a bid."),
                            "delayed bid success lost its bid-specific notice");
                    }
                }
                Require(g_session.m_cashShopPending == (replacementRuns == 0),
                    "replacement mode did not inherit the pending cash reply exactly once");
                Require(g_session.GetNpcShopPendingResult() == (replacementRuns == 0 ? NpcShopMode::Buy : NpcShopMode::None),
                    "replacement mode lost ownership of the pending NPC purchase");
                Require(ProcessNetworkUpdate(connection,router,128,GetTickCount(),&result),"replacement mode inherited terminal generation latch");
                Require(!m_auctionSearch.awaitingReply && m_auctionSearch.rows.empty(),
                    "replacement mode retained stale auction search state");
                if (scenario == ModeHandoffCase::Registration) {
                    const auto* item = g_session.GetInventoryItemByIndex(42);
                    if (replacementRuns == 0) {
                        Require(m_auctionTransaction == AuctionTransaction::None && m_auctionStaging.stagedIndex == 42
                            && m_auctionStaging.cancelAfterMapLoad && item && item->m_num == 1
                            && SelectSocket(peer.peer.value, true, false, std::chrono::milliseconds(20)) == 0,
                            "registration refusal released or duplicated the reservation during map loading");
                        const u32 now = GetTickCount();
                        m_mapLoadingStage = MapLoading_SendLoadAck;
                        ReplayAdvanceMapLoading(*this, now);
                        Require(peer.ReceiveExact(2) == Unhex("7d00"), "missing map entry load acknowledgment");
                        RequireLoadTimeSync(peer);
                        Require(SelectSocket(peer.peer.value, true, false, std::chrono::milliseconds(20)) == 0,
                            "auction release was sent before the entry inventory settled");
                        m_receiveSyneRequestTime = now;
                        ReplayAdvanceMapLoading(*this, now + 4000);
                        Require(m_mapLoadingStage == MapLoading_None && !m_auctionStaging.cancelAfterMapLoad,
                            "map loading did not release the deferred auction reservation");
                    }
                    Require(m_auctionTransaction == AuctionTransaction::None && !m_auctionStaging.stagedIndex
                        && !m_auctionStaging.registrationSnapshotItemId && item && item->GetItemId() == 985 && item->m_num == 1,
                        "delayed registration refusal did not reconcile the snapshot exactly once");
                } else if (HandsOffMail()) {
                    const bool firstDispatch = replacementRuns == 0;
                    const bool refused = scenario == ModeHandoffCase::MailRefusal;
                    Require(!ro::commerce::state.mailPending && !ro::commerce::state.mail.visible
                        && countNotice("Mail could not be sent.") == refusedMailBefore + (firstDispatch && refused)
                        && countNotice("Mail sent.") == sentMailBefore + (firstDispatch && !refused)
                        && countHistoryNotice() == mailHistoryBefore + firstDispatch,
                        "delayed mail result did not settle its request exactly once");
                    if (firstDispatch) {
                        const auto& notices = g_windowMgr.GetChatEvents();
                        const auto notice = std::find_if(notices.rbegin(), notices.rend(),
                            [mailText](const UIChatEvent& event) { return event.text == mailText; });
                        Require(notice != notices.rend()
                            && notice->source.route == ro::chat::NoticeRoute::Normal
                            && notice->color == (refused ? 0x00FF0000u : 0x00FFFFFFu),
                            "delayed mail result did not use the normal source chat notice");
                    }
                }
                Require(!g_session.m_cashShopPending && !g_session.m_cashShopPoints && !g_session.m_kafraShopPoints,
                    "old cash reply updated a retired shop quote");
                Require(g_session.GetNpcShopPendingResult() == NpcShopMode::None,
                    "replacement mode did not consume the NPC purchase reply");
                Require(tailPackets==1,"replacement mode lost or repeated queued tail");
                if(++replacementRuns==2)g_modeMgr.Quit();
            }
            return 1;
        }
    };
    int created=0;ModeRunServices services;
    services.createMode=[&](int type)->CMode* {
        Require(type==1 && created<3,"same-world mode request restarted continuously");
        auto* mode=new ProbeMode(*connection,router,++created,initialized,exited,firstRuns,replacementRuns,tailPackets,oldModeRepeated,
            scenario,transactionTick,peer,packet);
        mode->SetMapTransitionServices(&mapServices);return mode;
    };
    services.presentLoading=[&](const char*,float){++presented;};
    g_modeMgr.Run(1,"prontera.rsw",&services);
    if (scenario == ModeHandoffCase::Registration) {
        Require(peer.ReceiveExact(4) == Unhex("4b020100")
            && SelectSocket(peer.peer.value, true, false, std::chrono::milliseconds(20)) == 0,
            "registration refusal released the staged item more than once");
        std::cout << "{\"case_id\":\"auction_registration_mode_handoff\",\"contract_id\":\"PK46.04\",\"outcome\":\"PASS\"}\n";
    } else if (scenario == ModeHandoffCase::Bid) {
        Require(SelectSocket(peer.peer.value, true, false, std::chrono::milliseconds(20)) == 0,
            "replacement mode sent a redundant request for the server-pushed bid page");
        std::cout << "{\"case_id\":\"auction_bid_mode_handoff\",\"contract_id\":\"PK46.04\",\"outcome\":\"PASS\"}\n";
    } else {
        Require(SelectSocket(peer.peer.value, true, false, std::chrono::milliseconds(20)) == 0,
            "map replacement sent unexpected bytes after the original mail request");
        if (scenario == ModeHandoffCase::MailRefusal) {
            std::cout << "{\"case_id\":\"mail_send_mode_handoff\",\"contract_id\":\"PK46.04\",\"outcome\":\"PASS\"}\n";
        } else {
            std::cout << "{\"case_id\":\"mail_send_success_mode_handoff\",\"contract_id\":\"PK46.04\",\"outcome\":\"PASS\"}\n";
        }
    }
    Require(!oldModeRepeated && created==2 && initialized==2 && exited==2 && firstRuns==1 && replacementRuns==2
        && tailPackets==1 && presented==2,"same-world handoff lifecycle counts: created="+std::to_string(created)+" init="+std::to_string(initialized)
            +" exit="+std::to_string(exited)+" first="+std::to_string(firstRuns)+" replacement="+std::to_string(replacementRuns)+" tail="+std::to_string(tailPackets)+" loading="+std::to_string(presented));
    std::cout<<"{\"case_id\":\"same_world_mode_handoff\",\"contract_id\":\"PK05.05\",\"actual0091\":true,\"real_mode_loop\":true,\"same_world_reinitialized_once\":true,\"terminal_mode_retired\":true,\"queued_tail_resumed\":true,\"outcome\":\"PASS\"}\n";
}

void ModeLoopHandoffReplay()
{
    ModeLoopHandoffReplayCase(ModeHandoffCase::MailRefusal);
    ModeLoopHandoffReplayCase(ModeHandoffCase::MailSuccess);
    ModeLoopHandoffReplayCase(ModeHandoffCase::Registration);
    ModeLoopHandoffReplayCase(ModeHandoffCase::Bid);
}
