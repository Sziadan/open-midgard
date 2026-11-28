void ComboDelayReplay()
{
    SetCase("combo_delay_01d2", "PK45.03", "selected-01d2",
        "production packet loop -> actor cache -> skill 272 forced animation");
    constexpr u32 remoteAid = 0xf1234567;
    constexpr u32 accountAid = 101;
    CPlayer player;
    player.m_gid = 102;
    player.m_isPc = 1;
    CGameMode mode;
    mode.m_world = &g_world;
    SkillPacketReplayAccess::SetCurrent(&mode);
    g_world.m_player = &player;
    g_session.m_aid = accountAid;
    g_session.m_gid = player.m_gid;
    g_session.m_isEffectOn = 1;

    CGameModePacketRouter router;
    RegisterDefaultGameModePacketHandlers(router);
    TestConnection input;
    const auto writeLE = [](u8* data, u32 value) {
        for (unsigned index = 0; index < 4; ++index) {
            data[index] = static_cast<u8>(value >> (8 * index));
        }
    };
    const auto dispatch = [&](const std::vector<u8>& bytes) {
        Require(input.QueueBytes(bytes)
                && ProcessGameModePacketLoop(mode, input, router, 1).packetsDispatched == 1,
            "combo delay replay failed to dispatch a production frame");
    };
    const auto combo = [&](u32 aid, u32 delay) {
        std::vector<u8> bytes(10);
        bytes[0] = 0xd2;
        bytes[1] = 0x01;
        writeLE(bytes.data() + 2, aid);
        writeLE(bytes.data() + 6, delay);
        return bytes;
    };
    const auto skill = [&](u32 source, u32 target, u16 skillId = 272) {
        std::vector<u8> bytes(33);
        bytes[0] = 0xde;
        bytes[1] = 0x01;
        bytes[2] = static_cast<u8>(skillId);
        bytes[3] = static_cast<u8>(skillId >> 8);
        writeLE(bytes.data() + 4, source);
        writeLE(bytes.data() + 8, target);
        writeLE(bytes.data() + 16, 300);
        writeLE(bytes.data() + 20, 250);
        writeLE(bytes.data() + 24, 1);
        bytes[28] = 5;
        bytes[30] = 1;
        bytes[32] = 6;
        return bytes;
    };
    const auto vanish = [&](u8 reason) {
        std::vector<u8> bytes{0x80, 0, 0, 0, 0, 0, reason};
        writeLE(bytes.data() + 2, remoteAid);
        dispatch(bytes);
    };
    const auto addRemote = [&]() {
        auto* actor = new CGameActor;
        actor->m_gid = remoteAid;
        actor->m_isPc = 1;
        mode.m_runtimeActors.emplace(remoteAid, actor);
        g_world.RegisterActor(actor);
        return actor;
    };
    const auto expectDelay = [&](const CGameActor& actor, u32 delay, const std::vector<u8>& bytes) {
        const u32 before = timeGetTime();
        dispatch(bytes);
        const u32 after = timeGetTime();
        Require(actor.m_forceStateEndTick && *actor.m_forceStateEndTick - delay - before <= after - before,
            "combo deadline did not use the duration relative to the receive clock");
    };
    constexpr u32 noDelay = static_cast<u32>(-1);
    const auto split = combo(remoteAid, 640);
    Require(input.QueueBytes({split.begin(), split.end() - 1})
            && ProcessGameModePacketLoop(mode, input, router, 1).packetsDispatched == 0
            && g_session.GetForceAnimEndTick(remoteAid) == noDelay,
        "fragmented combo frame updated the cache before its final byte");
    dispatch({split.back()});
    Require(g_session.GetForceAnimEndTick(remoteAid) == 640 && mode.m_runtimeActors.empty(),
        "pre-actor delay did not cache its duration without creating an actor");

    auto* remote = addRemote();
    expectDelay(*remote, 640, skill(remoteAid, accountAid));
    Require(remote->m_forceAct == 96 && remote->m_forceMot == 5,
        "skill 272 did not apply its forced-animation action and motion");
    expectDelay(*remote, 310, combo(remoteAid, 310));
    Require(g_session.GetForceAnimEndTick(remoteAid) == 310, "repeat combo packet failed to replace the delay");

    expectDelay(player, 900, combo(accountAid, 900));
    Require(g_session.GetForceAnimEndTick(player.m_gid) == 900 && g_session.GetForceAnimEndTick(remoteAid) == 310,
        "account AID did not update the local actor's skill cache independently of the remote actor");
    expectDelay(player, 900, skill(accountAid, remoteAid));
    expectDelay(player, 0, combo(accountAid, 0));
    expectDelay(player, 0, skill(accountAid, remoteAid));

    vanish(1);
    Require(g_session.GetForceAnimEndTick(remoteAid) == noDelay, "actor death retained the combo duration");
    dispatch(combo(remoteAid, 1200));
    vanish(0);
    Require(g_session.GetForceAnimEndTick(remoteAid) == noDelay && !g_world.GetGameActorByAID(remoteAid),
        "actor removal retained the combo duration");
    remote = addRemote();
    expectDelay(*remote, 0, skill(remoteAid, accountAid));
    const auto verifyFinisher = [&] {
        expectDelay(*remote, 100, skill(remoteAid, accountAid, 273));
        Require(remote->m_forceAct == 80 && remote->m_forceMot == 3 && remote->m_forceMaxMot == 4
            && remote->m_forceAnimSpeed == 4 && remote->m_isForceState && !remote->m_isForceAnimLoop,
            "skill 273 did not enter its selected non-looping pose");
        // Age the production timer to its deadline without sleeping.
        const u32 now = timeGetTime();
        remote->m_forceStateStartTick = now - 100;
        remote->m_forceStateEndTick = now;
        remote->ProcessForcedMotion();
        Require(!remote->m_isForceState && !remote->m_forceStateEndTick
            && remote->m_motionType == 1 && remote->m_isMotionFinished,
            "skill 273 did not release its pose at the deadline");
    };
    verifyFinisher();
    expectDelay(*remote, 321, combo(remoteAid, 321));
    verifyFinisher();
    Require(g_session.GetForceAnimEndTick(remoteAid) == 321,
        "skill 273 replaced the separately cached combo window");
    std::cout << "{\"case_id\":\"combo_finisher_273_pose\",\"outcome\":\"PASS\"}\n";
    dispatch(combo(remoteAid + 1, 808));
    g_world.NotifyActorDeleted(&player);
    mode.OnExit();
    Require(g_session.GetForceAnimEndTick(remoteAid) == noDelay
            && g_session.GetForceAnimEndTick(remoteAid + 1) == noDelay
            && g_session.GetForceAnimEndTick(player.m_gid) == noDelay,
        "map exit retained combo durations for visible, pending or local actors");
    SkillPacketReplayAccess::SetCurrent(nullptr);
    std::cout << "{\"case_id\":\"combo_delay_01d2\",\"outcome\":\"PASS\"}\n";
}
