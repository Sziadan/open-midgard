void GuildDepartureReplay()
{
    SetCase("guild_departure_015a_015c", "PK12", "selected-guild-departure",
        "production packet loop -> guild roster, notices and window");
    constexpr u32 localAid = 100, localGid = 101, leavingAid = 200, expelledAid = 201;
    constexpr int guildId = 42;
    const std::string leaver = "%s" + std::string(22, 'L');
    const std::string reason = "%s" + std::string(38, 'R');
    CPlayer player;
    player.m_gid = localGid;
    player.m_isPc = 1;
    g_world.m_player = &player;
    g_session.m_aid = localAid;
    g_session.m_gid = localGid;
    std::snprintf(g_session.m_playerName, sizeof(g_session.m_playerName), "%s", "Self");
    CGameMode mode;
    mode.m_world = &g_world;
    SkillPacketReplayAccess::SetCurrent(&mode);

    const auto member = [](u32 aid, const std::string& name) {
        ro::guild::Member result;
        result.account = aid;
        result.name = name;
        result.online = true;
        return result;
    };
    const auto stageGuild = [&] {
        g_session.m_localGuild.guildId = guildId;
        g_session.m_guildWindow.id = guildId;
        g_session.m_guildWindow.loaded = true;
        g_session.m_guildWindow.online = 3;
        g_session.m_guildWindow.members = {
            member(localAid, "Self"), member(leavingAid, leaver), member(expelledAid, "Banished")
        };
        mode.m_guildPosList[leavingAid] = {5, 6, 0x0080ff80};
        mode.m_guildPosList[expelledAid] = {7, 8, 0x0080ff80};
        player.m_gdid = guildId;
        player.m_emblemVersion = 9;
        mode.m_actorNameListByGID[localGid].name = "Self";
        mode.m_actorNameByGIDReqTimer[localGid] = GetTickCount();
        PLAYER_SKILL_INFO guildSkill{};
        guildSkill.m_isValid = 1;
        guildSkill.SKID = 10000;
        guildSkill.level = 1;
        g_session.SetGuildSkillItem(guildSkill);
        Require(!g_session.GetGuildSkillItems().empty(), "could not stage a guild skill");
        g_session.SetGuildSkillPoint(2);
        Require(g_windowMgr.MakeWindow(UIWindowMgr::WID_GUILDWND) && g_windowMgr.m_guildWnd,
            "could not stage an open guild window");
    };
    stageGuild();

    CGameModePacketRouter router;
    RegisterDefaultGameModePacketHandlers(router);
    TestConnection input;
    const auto frame = [](bool expelled, std::string_view name, std::string_view text) {
        std::vector<u8> bytes(expelled ? 90 : 66);
        bytes[0] = expelled ? 0x5c : 0x5a;
        bytes[1] = 0x01;
        std::copy_n(name.begin(), std::min(name.size(), size_t{24}), bytes.begin() + 2);
        std::copy_n(text.begin(), std::min(text.size(), size_t{40}), bytes.begin() + 26);
        return bytes;
    };
    const auto dispatch = [&](const std::vector<u8>& bytes) {
        Require(input.QueueBytes(bytes)
                && ProcessGameModePacketLoop(mode, input, router, 1).packetsDispatched == 1,
            "guild departure frame did not dispatch through the production packet loop");
    };
    const auto leave = frame(false, leaver, reason);
    Require(input.QueueBytes({leave.begin(), leave.end() - 1})
            && ProcessGameModePacketLoop(mode, input, router, 1).packetsDispatched == 0
            && g_session.m_guildWindow.members.size() == 3 && mode.m_recordChatNum == 0,
        "partial guild leave changed roster or notices");
    dispatch({leave.back()});
    Require(g_session.m_guildWindow.members.size() == 2 && g_session.m_guildWindow.online == 2
            && !mode.m_guildPosList.count(leavingAid) && mode.m_guildPosList.count(expelledAid)
            && g_windowMgr.m_guildWnd && player.m_gdid == guildId
            && mode.m_recordChatNum == 2 && mode.m_recordChat[0].find(leaver) != std::string::npos
            && mode.m_recordChat[1].find(reason) != std::string::npos,
        "remote leave lost its bounded reason or removed the wrong guild state");

    auto expulsion = frame(true, "Banished", "Rule breach");
    std::copy_n("unused account", 14, expulsion.begin() + 66);
    dispatch(expulsion);
    Require(g_session.m_guildWindow.members.size() == 1 && g_session.m_guildWindow.online == 1
            && mode.m_guildPosList.empty() && mode.m_recordChatNum == 4
            && mode.m_recordChat[2].find("Banished") != std::string::npos
            && mode.m_recordChat[3].find("Rule breach") != std::string::npos
            && mode.m_recordChat[3].find("unused account") == std::string::npos,
        "remote expulsion did not present the reason independently of its unused account field");
    dispatch(frame(false, "", "missing name"));
    Require(mode.m_recordChatNum == 4 && g_session.m_guildWindow.members.size() == 1,
        "a nameless departure changed guild state or emitted a notice");

    std::string leaveNotice;
    for (bool expelled : {false, true}) {
        stageGuild();
        const int previousNotices = mode.m_recordChatNum;
        dispatch(frame(expelled, "Self", "Local reason"));
        Require(g_session.m_localGuild.guildId == 0 && g_session.m_guildWindow.id == 0
                && g_session.m_guildWindow.members.empty() && g_session.GetGuildSkillItems().empty()
                && g_session.GetGuildSkillPoint() == 0
                && mode.m_guildPosList.empty() && !mode.m_actorNameListByGID.count(localGid)
                && !mode.m_actorNameByGIDReqTimer.count(localGid) && !g_windowMgr.m_guildWnd
                && player.m_gdid == 0 && player.m_emblemVersion == 0
                && mode.m_recordChatNum == previousNotices + 1
                && mode.m_lastChat.find("Local reason") == std::string::npos,
            "self departure failed to clear the guild or emit its personal notice");
        dispatch({0xb4, 1, static_cast<u8>(localAid), 0, 0, 0, 0, 0, 0, 0, 0, 0});
        Require(g_session.m_localGuild.guildId == 0 && player.m_gdid == 0
            && mode.m_recordChatNum == previousNotices + 1, "the withdrawal area update changed cleared affiliation");
        if (!expelled) leaveNotice = mode.m_lastChat;
    }
    Require(mode.m_lastChat != leaveNotice, "self expulsion reused the voluntary leave notice");
    g_world.m_player = nullptr;
    mode.m_world = nullptr;
    SkillPacketReplayAccess::SetCurrent(nullptr);
    std::cout << "{\"case_id\":\"guild_departure_015a_015c\",\"outcome\":\"PASS\"}\n";
}
