void SpiritCountReplay()
{
    SetCase("spirit_count_01d0", "PK45.03", "selected-01d0",
        "production packet loop -> actor effect -> CHOOKGI primitives");
    constexpr u32 remoteAid = 0xf1234567;
    constexpr u32 homunculusAid = remoteAid + 1;
    constexpr u32 accountAid = 0x12345678;
    CPlayer player;
    CGameActor remote, homunculus;
    CGameMode mode;
    mode.m_world = &g_world;
    SkillPacketReplayAccess::SetCurrent(&mode);
    player.m_gid = accountAid + 1;
    player.m_job = 4038;
    remote.m_gid = remoteAid;
    remote.m_job = 24;
    homunculus.m_gid = homunculusAid;
    homunculus.m_job = 6001;
    g_world.m_player = &player;
    g_world.RegisterActor(&remote);
    g_world.RegisterActor(&homunculus);
    g_session.m_aid = accountAid;
    g_session.m_gid = player.m_gid;
    g_session.m_isEffectOn = 1;
    g_isSkipFrame = 1;

    CGameModePacketRouter router;
    RegisterDefaultGameModePacketHandlers(router);
    TestConnection input;
    const auto frame = [](u32 aid, u16 count) {
        return std::vector<u8>{0xd0, 0x01, static_cast<u8>(aid), static_cast<u8>(aid >> 8),
            static_cast<u8>(aid >> 16), static_cast<u8>(aid >> 24),
            static_cast<u8>(count), static_cast<u8>(count >> 8)};
    };
    const auto dispatch = [&](const std::vector<u8>& bytes) {
        Require(input.QueueBytes(bytes)
                && ProcessGameModePacketLoop(mode, input, router, 1).packetsDispatched == 1,
            "01D0 did not dispatch via the production packet loop");
    };
    const auto drawableOrbs = [](const CRagEffect* effect = nullptr) {
        return std::count_if(g_world.m_gameObjectList.begin(), g_world.m_gameObjectList.end(),
            [&](CGameObject* object) {
                const auto* prim = dynamic_cast<CEffectPrim*>(object);
                return prim && prim->m_type == PP_CHOOKGI && prim->m_master
                    && (!effect || prim->m_master == effect);
            });
    };
    const auto processEffect = [&](CGameActor& actor, int effectId, int expectedOrbs) {
        Require(actor.m_effectList.size() == 1, "01D0 did not replace the actor's prior effect");
        auto* effect = actor.m_effectList.front();
        Require(effect->GetEffectType() == effectId
                && effect->OnProcess() && drawableOrbs(effect) == expectedOrbs,
            "01D0 did not produce the expected CHOOKGI count for the actor's job");
    };

    const auto first = frame(remoteAid, 6);
    Require(input.QueueBytes({first.begin(), first.end() - 1})
            && ProcessGameModePacketLoop(mode, input, router, 1).packetsDispatched == 0
            && remote.m_effectList.empty(),
        "01D0 changed the spirit count before all eight bytes arrived");
    dispatch({first.back()});
    processEffect(remote, 629, 5);
    dispatch(frame(accountAid, 2));
    processEffect(player, 504, 2);
    Require(drawableOrbs() == 7, "01D0 lost orbs from an independent actor");

    dispatch(frame(remoteAid, 3));
    Require(drawableOrbs() == 2, "01D0 replacement left stale orbs drawable");
    processEffect(remote, 629, 3);
    dispatch(frame(remoteAid, 0));
    processEffect(remote, 629, 0);
    Require(drawableOrbs() == 2, "01D0 zero count kept expired orbs drawable");

    dispatch(frame(homunculusAid, 1));
    processEffect(homunculus, 228, 1);
    homunculus.m_effectState = 0x0004; // Hiding
    dispatch(frame(homunculusAid, 4));
    Require(homunculus.m_effectList.empty() && drawableOrbs() == 2,
        "01D0 rebuilt orbs while the actor was hiding");
    homunculus.m_effectState = 0x0002; // Burrow
    dispatch(frame(homunculusAid, 4));
    Require(homunculus.m_effectList.empty(), "01D0 spawned orbs for a burrowed actor");
    homunculus.m_effectState = 0;
    g_session.m_isEffectOn = 0;
    dispatch(frame(homunculusAid, 4));
    Require(homunculus.m_effectList.empty(), "01D0 ignored the effects preference");
    g_session.m_isEffectOn = 1;
    dispatch(frame(remoteAid - 1, 4));
    Require(drawableOrbs() == 2, "01D0 unknown actor affected the scene");
    dispatch(frame(homunculusAid, 4));
    processEffect(homunculus, 228, 4);

    g_world.ClearFixedObjects();
    g_world.UnregisterActor(&remote);
    g_world.UnregisterActor(&homunculus);
    g_world.m_player = nullptr;
    mode.m_world = nullptr;
    SkillPacketReplayAccess::SetCurrent(nullptr);
    std::cout << "{\"case_id\":\"spirit_count_01d0\",\"outcome\":\"PASS\"}\n";
}
