#include "ui/UIChatRoomWnd.h"
#include <optional>

void ChatPrimarySpeechReplay()
{
    SetCase("chat_primary_speech_source_metadata", "PK09.21",
        "PK09.21-selected-no-room-speech-producers",
        "ProcessGameModePacketLoop -> production router -> 008D/008E/0109/017F chat handlers");

    CGameMode mode;
    TestConnection connection;
    CGameModePacketRouter& router = GetProductionGameModePacketRouter();
    struct Restore {
        std::vector<UIChatEvent> events{g_windowMgr.GetChatEvents()};
        std::list<u32> excludedAids{g_session.m_exAidList};
        std::vector<u32> admins{s_dwAdminAID};
        std::array<bool, 13> battleOptions = g_session.m_battleMsgOnOffSet;
        bool saveChat = g_session.m_isSaveChat;
        std::map<u32, u32> aidTicks;
        std::array<std::string, 11> recordChat;
        std::array<u32, 11> recordChatTimes{};
        CGameMode& mode;
        CMode* currentMode;
        int currentModeType;
        int chatSticky, managerChatShow, managerChatStatus, subChatSTEnabled, subChatBTEnabled;
        int noTalk, noTalk2, recordChatCount, repeatCount;
        u32 aid, gid;
        ServiceType serviceType;
        std::string lastChat;
        explicit Restore(CGameMode& m) : mode(m), currentMode(SkillPacketReplayAccess::Current()),
            currentModeType(SkillPacketReplayAccess::CurrentType()),
            chatSticky(g_windowMgr.m_chatWndStickOn), managerChatShow(g_windowMgr.m_chatWndShow),
            managerChatStatus(g_windowMgr.m_chatWndStatus), subChatSTEnabled(g_windowMgr.m_onStSubChat),
            subChatBTEnabled(g_windowMgr.m_onBtSubChat), noTalk(g_session.m_isNoTalkMsg),
            noTalk2(g_session.m_isNoTalkMsg2), recordChatCount(m.m_recordChatNum),
            repeatCount(m.m_sameChatRepeatCnt), aid(g_session.m_aid), gid(g_session.m_gid),
            serviceType(g_serviceType), lastChat(m.m_lastChat)
        {
            aidTicks = m.m_aidList;
            for (size_t i = 0; i < recordChat.size(); ++i) {
                recordChat[i] = m.m_recordChat[i];
                recordChatTimes[i] = m.m_recordChatTime[i];
            }
        }
        ~Restore() {
            g_windowMgr.RemoveAllWindows();
            g_windowMgr.m_chatWndStickOn = chatSticky;
            g_windowMgr.m_chatWndShow = managerChatShow;
            g_windowMgr.m_chatWndStatus = managerChatStatus;
            g_windowMgr.m_onStSubChat = subChatSTEnabled;
            g_windowMgr.m_onBtSubChat = subChatBTEnabled;
            g_windowMgr.ClearChatEvents();
            for (const UIChatEvent& event : events)
                g_windowMgr.PushChatEvent(event.text.c_str(), event.color, event.channel, event.tick, event.source);
            g_session.m_exAidList = excludedAids;
            s_dwAdminAID = admins;
            g_session.m_battleMsgOnOffSet = battleOptions;
            g_session.m_isSaveChat = saveChat;
            g_session.m_isNoTalkMsg = noTalk;
            g_session.m_isNoTalkMsg2 = noTalk2;
            g_session.m_aid = aid;
            g_session.m_gid = gid;
            g_serviceType = serviceType;
            mode.m_aidList = aidTicks;
            mode.m_recordChatNum = recordChatCount;
            mode.m_sameChatRepeatCnt = repeatCount;
            mode.m_lastChat = lastChat;
            for (size_t i = 0; i < recordChat.size(); ++i) {
                mode.m_recordChat[i] = recordChat[i];
                mode.m_recordChatTime[i] = recordChatTimes[i];
            }
            SkillPacketReplayAccess::Restore(currentMode, currentModeType);
            GetProductionGameModePacketRouter().Clear();
            RegisterDefaultGameModePacketHandlers(GetProductionGameModePacketRouter());
        }
    } restore(mode);

    // IsNameYellow reads the parsed AID vector directly; keep this fixture
    // independent of clientinfo XML and restore the original vector afterward.
    struct YellowAidOverride {
        std::vector<u32> original{s_dwYellowAID};
        void SetOnly(std::optional<u32> aid) {
            s_dwYellowAID.clear();
            if (aid) s_dwYellowAID.push_back(*aid);
        }
        ~YellowAidOverride() {
            s_dwYellowAID = std::move(original);
        }
    } yellowOverride;
    g_windowMgr.RemoveAllWindows();
    g_windowMgr.ClearChatEvents();
    router.Clear();
    RegisterDefaultGameModePacketHandlers(router);
    SkillPacketReplayAccess::SetCurrent(&mode);
    g_session.m_aid = 0x13572468;
    g_session.m_gid = 0x24681357;
    g_session.m_exAidList.clear();
    g_session.m_isSaveChat = false;
    g_session.m_battleMsgOnOffSet.fill(true);
    g_session.m_isNoTalkMsg = 0;
    g_session.m_isNoTalkMsg2 = 0;
    g_windowMgr.m_onStSubChat = true;
    g_windowMgr.m_onBtSubChat = true;
    g_windowMgr.m_chatWndStickOn = true;
    const auto put16 = [](std::vector<u8>& p, size_t offset, u16 value) {
        p[offset] = static_cast<u8>(value);
        p[offset + 1] = static_cast<u8>(value >> 8);
    };
    const auto put32 = [](std::vector<u8>& p, size_t offset, u32 value) {
        for (int i = 0; i < 4; ++i) p[offset + static_cast<size_t>(i)] = static_cast<u8>(value >> (8 * i));
    };
    const auto variableFrame = [&](u16 id, size_t payloadOffset, const std::string& payload, u32 speaker = 0) {
        std::vector<u8> packet(payloadOffset + payload.size());
        put16(packet, 0, id);
        put16(packet, 2, static_cast<u16>(packet.size()));
        if (payloadOffset == 8) put32(packet, 4, speaker);
        std::copy(payload.begin(), payload.end(), packet.begin() + static_cast<std::ptrdiff_t>(payloadOffset));
        return packet;
    };
    const auto dispatch = [&](const std::vector<u8>& packet, const char* name) {
        Require(connection.QueueBytes(packet), std::string("queue failed: ") + name);
        const auto result = ProcessGameModePacketLoop(mode, connection, router, 1);
        Require(result.packetsProcessed == 1 && result.packetsDispatched == 1 && connection.BufferedBytes() == 0,
            std::string("production route failed: ") + name);
    };
    // Map login can deliver the version and MOTD before 0x0091 replaces
    // the initial mode and the first visible chat window is created.
    const auto earlyChat = [&](const std::string& line) {
        dispatch(variableFrame(0x008E, 4, line + '\0'), "pre-map server chat");
    };
    earlyChat("Previous character");
    g_windowMgr.ClearChatEvents();
    earlyChat("Server version");
    earlyChat("Welcome to rAthena! Enjoy! Please report any bugs you find.");
    Require(!g_windowMgr.m_chatWnd, "early chat opened the HUD while loading");
    g_windowMgr.RemoveAllWindows(true);
    g_windowMgr.EnsureChatWindowVisible();
    auto* initial = g_windowMgr.m_chatWnd;
    Require(initial, "missing initial chat window");
    initial->OnProcess();
    const auto& history = initial->GetSourceHistory(false);
    Require(history.size()==2 && history[0].text=="Server version"
        && history[1].text=="Welcome to rAthena! Enjoy! Please report any bugs you find."
        && history[1].color==0x00ff00 && initial->GetLines().size()==2
        && g_windowMgr.GetChatEvents().size()==2, "lost or duplicated login messages");
    g_windowMgr.RemoveAllWindows(true);
    g_windowMgr.EnsureChatWindowVisible();
    Require(g_windowMgr.m_chatWnd==initial && history.size()==2, "map change duplicated login chat");
    g_windowMgr.RemoveAllWindows();
    g_windowMgr.EnsureChatWindowVisible();
    UINewChatWnd* const chatWnd = g_windowMgr.m_chatWnd;
    Require(chatWnd != nullptr, "managed chat window was not created");

    chatWnd->OnProcess();
    Require(chatWnd->GetSourceHistory(false).empty() && chatWnd->GetLines().empty(),
        "reopening chat replayed login messages");
    g_windowMgr.ClearChatEvents();

    const auto requireEvent = [&](size_t index, ro::chat::NoticeType type, u32 color) {
        const auto& events = g_windowMgr.GetChatEvents();
        Require(events.size() == index + 1, "unexpected chat event count");
        const auto& event = events.back();
        Require(event.source.route == ro::chat::NoticeRoute::Normal && event.source.type == type
            && event.source.talker.empty(), "speech source metadata differs");
        Require(event.color == color, "speech UI color differs");
    };
    const auto requireRows = [&](size_t normal, size_t command) {
        Require(chatWnd->GetSourceHistory(false).size() == normal
            && chatWnd->GetSourceHistory(true).size() == command,
            "ST/BT source histories differ");
    };

    chatWnd->SetState(7);
    chatWnd->SetState(0);
    Require(chatWnd->GetExpansionState() == 0, "chat did not enter collapsed state");
    g_serviceType = ServiceKorea;

    // Normal speech retains route/type and does not open a collapsed chat.
    dispatch(variableFrame(0x008D, 8, "Speaker : ordinary", 0x11000001), "normal speech");
    requireEvent(0, ro::chat::NoticeType::Chat, 0x00FFFFFFu);
    requireRows(1, 1);
    Require(chatWnd->GetExpansionState() == 0, "ordinary speech expanded collapsed chat");

    // Either mute suppresses ordinary speech.
    g_session.m_isNoTalkMsg = 1;
    dispatch(variableFrame(0x008D, 8, "Muted : first", 0x11000002), "first ordinary-chat mute");
    Require(g_windowMgr.GetChatEvents().size() == 1, "first mute failed to suppress ordinary speech");
    g_session.m_isNoTalkMsg = 0;
    g_session.m_isNoTalkMsg2 = 1;
    dispatch(variableFrame(0x008D, 8, "Muted : second", 0x11000003), "second ordinary-chat mute");
    Require(g_windowMgr.GetChatEvents().size() == 1, "second mute failed to suppress ordinary speech");
    g_session.m_isNoTalkMsg = 1;

    // Specific AIDs are red and use type 0, bypassing both ordinary mutes.
    g_serviceType = ServiceIndonesia;
    yellowOverride.SetOnly(std::nullopt);
    const u32 specificAids[] = {100001, 100064, 100065, 100068, 100075, 100076, 441470, 441474, 441487, 540397};
    size_t eventCount = 1;
    size_t stRows = 1;
    size_t btRows = 1;
    for (u32 aid : specificAids) {
        dispatch(variableFrame(0x008D, 8, "Specific : red", aid), "specific-color AID");
        ++eventCount;
        ++stRows;
        requireEvent(eventCount - 1, ro::chat::NoticeType::None, 0x00FF0000u);
        requireRows(stRows, btRows);
        Require(chatWnd->GetExpansionState() == 0, "specific-color notice expanded collapsed chat");
    }

    // One miss and one valid AID under the wrong service tag are muted.
    dispatch(variableFrame(0x008D, 8, "Specific miss : muted", 100077), "specific-color boundary miss");
    Require(g_windowMgr.GetChatEvents().size() == eventCount, "specific-color boundary miss was displayed");
    g_serviceType = ServiceKorea;
    dispatch(variableFrame(0x008D, 8, "Wrong service : muted", 100001), "specific-color wrong service");
    Require(g_windowMgr.GetChatEvents().size() == eventCount, "specific-color AID displayed for wrong service");

    // Yellow has precedence over Indonesia-specific red and bypasses both mutes.
    yellowOverride.SetOnly(100001u);
    g_serviceType = ServiceIndonesia;
    dispatch(variableFrame(0x008D, 8, "Yellow : cyan", 100001), "yellow over specific precedence");
    ++eventCount;
    ++stRows;
    ++btRows;
    requireEvent(eventCount - 1, ro::chat::NoticeType::Chat, 0x00FFFF00u);
    requireRows(stRows, btRows);
    Require(chatWnd->GetExpansionState() == 0, "yellow speech expanded collapsed chat");
    g_serviceType = ServiceThai;
    dispatch(variableFrame(0x008D, 8, "Yellow Thai : cyan", 100001), "Thai yellow speech");
    ++eventCount;
    ++stRows;
    ++btRows;
    requireEvent(eventCount - 1, ro::chat::NoticeType::Chat, 0x0000FFFFu);
    requireRows(stRows, btRows);
    g_serviceType = ServiceGermany;
    dispatch(variableFrame(0x008D, 8, "Yellow German : orange", 100001), "German yellow speech");
    ++eventCount;
    ++stRows;
    ++btRows;
    requireEvent(eventCount - 1, ro::chat::NoticeType::Chat, 0x00FF8D1Du);
    requireRows(stRows, btRows);
    yellowOverride.SetOnly(std::nullopt);

    // Player speech is green/type Chat; a local party notice is orange and does not expand.
    g_serviceType = ServiceKorea;
    g_session.m_isNoTalkMsg = 0;
    g_session.m_isNoTalkMsg2 = 0;
    dispatch(variableFrame(0x008E, 4, "Player : words"), "player speech");
    ++eventCount;
    ++stRows;
    ++btRows;
    requireEvent(eventCount - 1, ro::chat::NoticeType::Chat, 0x0000FF00u);
    requireRows(stRows, btRows);
    chatWnd->SetState(0);
    dispatch(variableFrame(0x0109, 8, "Self party", g_session.m_aid), "self party speech");
    ++eventCount;
    ++stRows;
    ++btRows;
    requireEvent(eventCount - 1, ro::chat::NoticeType::Party, 0x00FFC800u);
    requireRows(stRows, btRows);
    Require(chatWnd->GetExpansionState() == 0, "self party speech expanded collapsed chat");

    constexpr u32 invalidPartySpeaker = 0x22000009;
    mode.m_aidList.erase(invalidPartySpeaker);
    mode.m_aidList.erase(0);
    dispatch(variableFrame(0x0109, 8, "", invalidPartySpeaker), "party chat header only");
    dispatch(variableFrame(0x0109, 8, std::string(1, '\0'), invalidPartySpeaker), "empty party chat");
    dispatch(variableFrame(0x0109, 8, std::string(257, 'x'), invalidPartySpeaker), "oversized party chat");
    dispatch(variableFrame(0x0109, 8, "Unknown sender"), "party chat without sender");
    auto mismatchedPartyChat = variableFrame(0x0109, 8, "Invalid size", invalidPartySpeaker);
    put16(mismatchedPartyChat, 2, 8);
    Require(router.Dispatch(mode, {0x0109, static_cast<u16>(mismatchedPartyChat.size()), mismatchedPartyChat.data()}),
        "party chat dispatch route missing");
    Require(g_windowMgr.GetChatEvents().size() == eventCount && chatWnd->GetExpansionState() == 0
        && !mode.m_aidList.count(invalidPartySpeaker) && !mode.m_aidList.count(0),
        "invalid party chat changed history, expansion or sender activity");
    requireRows(stRows, btRows);

    // Remote party speech explicitly expands via manager message 3 before appending.
    chatWnd->SetState(0);
    dispatch(variableFrame(0x0109, 8, "Remote party", 0x22000001), "remote party speech");
    ++eventCount;
    ++stRows;
    ++btRows;
    requireEvent(eventCount - 1, ro::chat::NoticeType::Party, 0x00FFC8C8u);
    Require(g_windowMgr.GetChatEvents().back().channel == 3, "party speech lost its channel identity");
    requireRows(stRows, btRows);
    Require(chatWnd->GetExpansionState() == 1, "remote party message did not expand collapsed chat");

    // Guild payload forces its final byte to NUL; type Guild uses the green tint.
    chatWnd->SetState(0);
    const size_t beforeGuild = g_windowMgr.GetChatEvents().size();
    dispatch(variableFrame(0x017F, 4, "Guild!"), "guild chat final-byte termination");
    ++eventCount;
    ++stRows;
    ++btRows;
    requireEvent(eventCount - 1, ro::chat::NoticeType::Guild, 0x00B4FFB4u);
    Require(g_windowMgr.GetChatEvents().back().channel == 7, "guild speech was not classified separately from party speech");
    requireRows(stRows, btRows);
    Require(g_windowMgr.GetChatEvents().back().text == "Guild",
        "guild chat did not force the final payload byte to NUL");
    Require(chatWnd->GetExpansionState() == 0, "guild chat expanded collapsed chat");

    g_session.m_isNoTalkMsg = 0;
    g_session.m_isNoTalkMsg2 = 1;
    dispatch(variableFrame(0x017F, 4, "Muted"), "guild second mute");
    Require(g_windowMgr.GetChatEvents().size() == beforeGuild + 1,
        "second mute failed to suppress guild speech");
    g_session.m_isNoTalkMsg = 1;
    g_session.m_isNoTalkMsg2 = 0;
    dispatch(variableFrame(0x017F, 4, "Allowed"), "guild first mute does not suppress");
    ++eventCount;
    ++stRows;
    ++btRows;
    requireEvent(eventCount - 1, ro::chat::NoticeType::Guild, 0x00B4FFB4u);

    g_session.m_battleMsgOnOffSet[3] = false;
    dispatch(variableFrame(0x017F, 4, std::string("Guildmate : ST only") + '\0'), "guild battle filter");
    ++eventCount;
    ++stRows;
    requireEvent(eventCount - 1, ro::chat::NoticeType::Guild, 0x00B4FFB4u);
    requireRows(stRows, btRows);
    g_session.m_battleMsgOnOffSet[3] = true;

    // Exclusion takes precedence over all speaker color/mute rules.
    const size_t beforeExcluded = g_windowMgr.GetChatEvents().size();
    g_session.m_isNoTalkMsg = 0;
    g_session.m_exAidList.push_back(0x33000001);
    dispatch(variableFrame(0x008D, 8, "Excluded", 0x33000001), "excluded AID speech");
    Require(g_windowMgr.GetChatEvents().size() == beforeExcluded,
        "excluded AID speech reached the chat event stream");

    // The source log includes eligible lines independently of the display owner.
    s_dwAdminAID = {g_session.m_aid};
    Require(mode.ToggleSourceChatAutoSave(), "could not enable speech autosave");
    const auto log = std::filesystem::u8path(mode.GetSourceAutoSaveChatPath());
    Require(!log.empty(), "speech fixture could not reserve a log path");
    dispatch(variableFrame(0x008D, 8, std::string("MapPeer : nearby") + '\0', 0x11000001), "save nearby speech");
    const auto beforeSilent = g_windowMgr.GetChatEvents().size();
    g_session.m_isNoTalkMsg = 1;
    dispatch(variableFrame(0x008D, 8, std::string("MapPeer : muted") + '\0', 0x11000001), "save muted nearby speech");
    g_session.m_isNoTalkMsg = 0;
    dispatch(variableFrame(0x008D, 8, std::string("Excluded : no log") + '\0', 0x33000001), "excluded nearby speech");
    dispatch(variableFrame(0x008D, 8, std::string(1, '\0'), 0x41414141), "empty nearby speech");
    dispatch(variableFrame(0x008E, 4, std::string(1, '\0')), "empty player speech");
    Require(g_windowMgr.GetChatEvents().size() == beforeSilent, "muted, excluded or empty speech reached the main history");
    dispatch(variableFrame(0x008E, 4, std::string("Self : own line") + '\0'), "save player speech");
    auto* room = static_cast<UIChatRoomWnd*>(g_windowMgr.MakeWindow(UIWindowMgr::WID_CHATROOMWND));
    Require(room, "could not open the chat room speech owner");
    const auto beforeRoomSpeech = g_windowMgr.GetChatEvents().size();
    const auto roomRows = room->GetRows().size();
    dispatch(variableFrame(0x008D, 8, std::string("MapPeer : room nearby") + '\0', 0x11000001), "save nearby room speech");
    dispatch(variableFrame(0x008E, 4, std::string("Self : room echo") + '\0'), "save room self-echo");
    Require(g_windowMgr.GetChatEvents().size() == beforeRoomSpeech && room->GetRows().size() == roomRows + 2
        && room->GetRows()[roomRows].text == "MapPeer : room nearby" && room->GetRows().back().text == "Self : room echo",
        "room speech did not stay in the room history");
    g_windowMgr.DeleteWindow(room);
    dispatch(variableFrame(0x0109, 8, std::string("Self : Rally") + '\0', g_session.m_aid), "save self party speech");
    dispatch(variableFrame(0x0109, 8, std::string("Peer : Heading back") + '\0', 0x22000001), "save off-map party speech");
    dispatch(variableFrame(0x017F, 4, std::string(u8"Guildmate : åter") + '\0'), "save guild speech");
    dispatch(variableFrame(0x017F, 4, "Guild!"), "save guild speech with legacy termination");
    dispatch(variableFrame(0x017F, 4, std::string(1, '\0')), "empty guild speech");
    g_session.m_isNoTalkMsg2 = 1;
    dispatch(variableFrame(0x017F, 4, std::string("Guildmate : Muted") + '\0'), "muted guild speech with autosave enabled");
    g_session.m_isNoTalkMsg2 = 0;
    Require(mode.ToggleSourceChatAutoSave(), "could not disable speech autosave");
    dispatch(variableFrame(0x008D, 8, std::string("MapPeer : Not logged") + '\0', 0x11000001), "nearby speech with autosave disabled");
    dispatch(variableFrame(0x008E, 4, std::string("Self : Not logged") + '\0'), "player speech with autosave disabled");
    dispatch(variableFrame(0x0109, 8, std::string("Peer : Not logged") + '\0', 0x22000001), "party speech with autosave disabled");
    dispatch(variableFrame(0x017F, 4, std::string("Guildmate : Not logged") + '\0'), "guild speech with autosave disabled");
    std::ifstream logFile(log, std::ios::binary);
    const std::string savedLog((std::istreambuf_iterator<char>(logFile)), {});
    logFile.close();
    std::filesystem::remove(log);
    std::string expectedLog;
    for (const char* line : {"MapPeer : nearby", "MapPeer : muted", "Self : own line", "MapPeer : room nearby",
            "Self : room echo", "Self : Rally", "Peer : Heading back", u8"Guildmate : åter", "Guild"}) {
        expectedLog.append(line).append("\0\r\n", 3);
    }
    Require(savedLog == expectedLog && mode.m_sourceAutoSaveChatCount == 9,
        "speech autosave did not preserve eligible nearby, player, room and group messages");

    auto broadcast = Unhex("c30100009c5a14ff02001200ffff2b00");
    const std::string broadcastText = "Narrator#tag: gather";
    broadcast.insert(broadcast.end(), broadcastText.begin(), broadcastText.end());
    broadcast.push_back(0);
    broadcast[2] = static_cast<u8>(broadcast.size());
    const auto stBeforeBroadcast = chatWnd->GetSourceHistory(false).size();
    const auto btBeforeBroadcast = chatWnd->GetSourceHistory(true).size();
    g_windowMgr.ShowChatWindow(false);
    dispatch(broadcast, "formatted broadcast");
    auto* const notice = mode.m_broadcastNotice;
    const auto noticeTick = mode.m_broadcastNoticeTick;
    Require(notice && notice->GetDisplayLines() == std::vector<std::string>{"Narrator: gather"}
        && notice->GetFontColor() == 0x145a9c && notice->GetFontPixels() == 18
        && notice->HasTransparentBackground() && notice->m_y == 51
        && g_windowMgr.GetChatEvents().back().text == "Narrator: gather"
        && g_windowMgr.GetChatEvents().back().color == 0x145a9c && chatWnd->m_show
        && chatWnd->GetSourceHistory(false).size() == stBeforeBroadcast + 1
        && chatWnd->GetSourceHistory(true).size() == btBeforeBroadcast + 1
        && chatWnd->GetSourceHistory(false).back().text == "Narrator: gather"
        && chatWnd->GetSourceHistory(true).back().text == "Narrator: gather",
        "formatted broadcast lost the normalized text, color, font, or chat entry");
    const auto beforeBadBroadcast = g_windowMgr.GetChatEvents().size();
    broadcast[2] -= 2;
    Require(router.Dispatch(mode, {0x01c3, static_cast<u16>(broadcast.size()), broadcast.data()})
        && g_windowMgr.GetChatEvents().size() == beforeBadBroadcast && mode.m_broadcastNoticeTick == noticeTick
        && mode.m_broadcastNotice == notice, "mismatched broadcast length changed chat or the notice");
    mode.m_broadcastNoticeTick = noticeTick - 100u;
    dispatch(variableFrame(0x009A, 4, std::string("Basic notice") + '\0'), "basic broadcast during formatted notice");
    Require(mode.m_broadcastNoticeTick != noticeTick - 100u && mode.m_broadcastNotice == notice
        && notice->GetFontPixels() == 18 && notice->GetDisplayLines() == std::vector<std::string>{"Basic notice"},
        "basic broadcast did not refresh the existing banner and preserve its font size");
    const auto replacementTick = mode.m_broadcastNoticeTick + 100u;
    mode.ShowBroadcastNotice("Replacement", 0x123456, 24, replacementTick);
    Require(mode.m_broadcastNotice == notice && mode.m_broadcastNoticeTick == replacementTick
        && notice->GetFontPixels() == 24 && notice->GetDisplayLines() == std::vector<std::string>{"Replacement"},
        "replacement broadcast did not update the current notice");
    mode.UpdateBroadcastNotice(replacementTick + 20000u);
    Require(mode.m_broadcastNotice == notice, "formatted broadcast expired at the 20-second boundary");
    mode.UpdateBroadcastNotice(replacementTick + 20001u);
    Require(mode.m_broadcastNotice == nullptr, "formatted broadcast remained after its deadline");

    std::cout << "{\"case_id\":\"chat_primary_speech_source_metadata\",\"contract_id\":\"PK09.21\",\"fixture_id\":\"PK09.21-selected-no-room-speech-producers\",\"production_entry\":\"ProcessGameModePacketLoop -> production router -> 008D/008E/0109/017F chat handlers\",\"specific_aids_tested\":10,\"specific_wrong_service_checked\":true,\"yellow_precedence_checked\":true,\"normal_mute_boundaries_checked\":true,\"remote_party_expansion_checked\":true,\"guild_termination_and_mute_checked\":true,\"bubble_actor_setup\":\"omitted: no bounded actor fixture\",\"outcome\":\"PASS\"}\n";
}
