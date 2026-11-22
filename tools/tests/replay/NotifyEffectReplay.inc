void NotifyEffectReplay()
{
    SetCase("notify_effect_019b", "PK45.03", "selected-019b",
        "ProcessGameModePacketLoop -> production router -> actor effect launcher");
    constexpr u32 localAid = 0x12345678;
    constexpr u32 remoteAid = 0x12345679;
    constexpr u32 unitAid = 0x1234567a;
    CPlayer player;
    CGameActor remote;
    CSkill unit;
    CWorld world;
    CGameMode mode;
    mode.m_world = &world;
    SkillPacketReplayAccess::SetCurrent(&mode);
    player.m_gid = localAid;
    remote.m_gid = remoteAid;
    unit.m_aid = unitAid;
    world.m_player = &player;
    world.RegisterActor(&remote);
    world.m_skillList.push_back(&unit);
    g_session.m_aid = g_session.m_gid = localAid;
    g_session.m_isEffectOn = 1;

    CGameModePacketRouter router;
    RegisterDefaultGameModePacketHandlers(router);
    TestConnection input;
    const auto frame = [](u32 aid, u32 type) {
        std::vector<u8> bytes(10);
        bytes[0] = 0x9b;
        bytes[1] = 1;
        for (unsigned byte = 0; byte < 4; ++byte) {
            bytes[2 + byte] = static_cast<u8>(aid >> (8 * byte));
            bytes[6 + byte] = static_cast<u8>(type >> (8 * byte));
        }
        return bytes;
    };
    const auto dispatch = [&](u32 aid, u32 type) {
        Require(input.QueueBytes(frame(aid, type))
                && ProcessGameModePacketLoop(mode, input, router, 1).packetsDispatched == 1,
            "019B did not dispatch via the production packet loop");
    };
    const auto expectEffect = [&](CGameActor& actor, u32 aid, u32 type, int effect) {
        const auto before = actor.m_effectList.size();
        dispatch(aid, type);
        Require(actor.m_effectList.size() == before + 1 && actor.m_effectList.back()->GetEffectType() == effect,
            "019B did not launch the selected effect on its actor for type " + std::to_string(type));
    };

    auto sample = frame(remoteAid, 2);
    Require(input.QueueBytes({sample.begin(), sample.end() - 1})
            && ProcessGameModePacketLoop(mode, input, router, 1).packetsDispatched == 0
            && remote.m_effectList.empty(),
        "fragmented 019B launched an effect before its final byte");
    Require(input.QueueBytes({sample.back()})
            && ProcessGameModePacketLoop(mode, input, router, 1).packetsDispatched == 1
            && remote.m_effectList.size() == 1 && remote.m_effectList.back()->GetEffectType() == 155,
        "fragmented refine failure did not complete its effect");

    constexpr std::array<std::pair<u32, int>, 8> mappings{{
        {0, 371}, {1, 158}, {3, 154}, {5, 305}, {6, 306}, {7, 338}, {8, 337}, {9, 582}
    }};
    for (const auto& [type, effect] : mappings) {
        expectEffect(remote, remoteAid, type, effect);
    }
    const auto worldEffects = world.m_gameObjectList.size();
    dispatch(remoteAid, 999);
    dispatch(remoteAid, 4);
    dispatch(unitAid, 3);
    dispatch(0, 3);
    dispatch(0x1234567b, 3);
    Require(world.m_gameObjectList.size() == worldEffects && unit.m_effectList.empty()
            && player.m_effectList.empty() && mode.m_runtimeActors.empty(),
        "019B created an effect or actor for a quiet type or unresolved ID");

    expectEffect(player, localAid, 0, 371);
    dispatch(localAid, 0);
    Require(player.m_effectList.size() == 1, "duplicate self level-up bypassed suppression");
    g_session.m_isEffectOn = 0;
    expectEffect(player, localAid, 2, 155);
    expectEffect(player, localAid, 2, 155);
    expectEffect(player, localAid, 3, 154);
    const auto effectsOffCount = world.m_gameObjectList.size();
    dispatch(localAid, 5);
    dispatch(localAid, 6);
    Require(world.m_gameObjectList.size() == effectsOffCount,
        "pharmacy feedback bypassed the selected effects preference");

    world.ClearFixedObjects();
    world.UnregisterActor(&remote);
    world.m_player = nullptr;
    mode.m_world = nullptr;
    SkillPacketReplayAccess::SetCurrent(nullptr);
    std::cout << "{\"case_id\":\"notify_effect_019b\",\"outcome\":\"PASS\"}\n";
}
