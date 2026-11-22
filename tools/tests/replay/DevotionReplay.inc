void DevotionReplay()
{
    SetCase("devotion_list_01cf", "PK45.03", "selected-01cf",
        "production packet loop -> actor effect -> LineLink primitive");
    constexpr u32 casterAid = 0xf1234501;
    constexpr u32 firstAid = 0xf1234567;
    constexpr u32 secondAid = firstAid + 1;
    constexpr u32 playerAid = 100;
    CPlayer player;
    CGameActor caster, first, second, replacement;
    CGameMode mode;
    mode.m_world = &g_world;
    SkillPacketReplayAccess::SetCurrent(&mode);
    player.m_gid = 101;
    player.m_pos = {600, 610, 620};
    g_world.m_player = &player;
    g_session.m_aid = playerAid;
    g_session.m_gid = player.m_gid;
    g_session.m_isEffectOn = 1;
    g_isSkipFrame = 1;

    const auto registerActor = [&](CGameActor& actor, u32 aid, const vector3d& pos) {
        actor.m_gid = aid;
        actor.m_pos = pos;
        mode.m_runtimeActors.emplace(aid, &actor);
        g_world.RegisterActor(&actor);
    };
    registerActor(caster, casterAid, {100, 110, 120});
    registerActor(first, firstAid, {200, 210, 220});
    registerActor(second, secondAid, {300, 310, 320});

    CGameModePacketRouter router;
    RegisterDefaultGameModePacketHandlers(router);
    TestConnection input;
    const auto writeAid = [](u8* bytes, u32 aid) {
        for (unsigned index = 0; index < 4; ++index) {
            bytes[index] = static_cast<u8>(aid >> (8 * index));
        }
    };
    const auto snapshot = [&](u32 owner, const std::array<u32, 5>& targets, u16 range) {
        std::vector<u8> bytes(28);
        bytes[0] = 0xcf;
        bytes[1] = 0x01;
        writeAid(bytes.data() + 2, owner);
        for (size_t index = 0; index < targets.size(); ++index) {
            writeAid(bytes.data() + 6 + 4 * index, targets[index]);
        }
        bytes[26] = static_cast<u8>(range);
        bytes[27] = static_cast<u8>(range >> 8);
        return bytes;
    };
    const auto dispatch = [&](const std::vector<u8>& bytes) {
        Require(input.QueueBytes(bytes)
                && ProcessGameModePacketLoop(mode, input, router, 1).packetsDispatched == 1,
            "Devotion lifecycle frame did not dispatch via the production packet loop");
    };
    const auto vanish = [&](u32 aid, u8 reason) {
        std::vector<u8> bytes{0x80, 0, 0, 0, 0, 0, reason};
        writeAid(bytes.data() + 2, aid);
        dispatch(bytes);
    };
    const auto spawnLink = [&](CRagEffect* effect, const CGameActor& target) {
        Require(effect && effect->GetEffectType() == 232 && effect->ResolveDevotionTarget() == &target
                && effect->OnProcess(),
            "Devotion effect did not resolve the exact endpoint before spawning its primitive");
        for (auto* object : g_world.m_gameObjectList) {
            auto* prim = dynamic_cast<CEffectPrim*>(object);
            if (prim && prim->m_master == effect && prim->m_type == PP_LINELINK) {
                Require(prim->m_gi[0].life == 1 && prim->m_gi[0].vecTPreX == target.m_pos.x,
                    "Devotion primitive did not start on its target");
                return prim;
            }
        }
        throw std::runtime_error("Devotion primitive was absent from the world");
    };

    const auto initial = snapshot(casterAid, {firstAid, 0, secondAid, 0, playerAid}, 1);
    Require(input.QueueBytes({initial.begin(), initial.end() - 1})
            && ProcessGameModePacketLoop(mode, input, router, 1).packetsDispatched == 0
            && caster.m_effectList.empty(),
        "Devotion list applied before all 28 bytes arrived");
    dispatch({initial.back()});
    Require(caster.m_effectList.size() == 3, "Devotion skipped a nonzero slot");
    auto link = caster.m_effectList.begin();
    auto* firstLine = spawnLink(*link++, first);
    auto* secondLine = spawnLink(*link++, second);
    auto* playerLine = spawnLink(*link, player);
    second.m_pos = {400, 410, 420};
    Require(secondLine->ProcessPrimitiveFrame() && secondLine->m_gi[0].vecTPreX == 400
            && secondLine->m_gi[0].vecTPreY == 402,
        "Devotion primitive lost the exact endpoint when the actor moved");

    dispatch(snapshot(playerAid, {casterAid}, 0));
    Require(player.m_effectList.size() == 1, "Devotion devoter did not resolve the local account ID");
    auto* playerCasterLine = spawnLink(player.m_effectList.front(), caster);
    vanish(firstAid, 1);
    dispatch(snapshot(casterAid, {0, secondAid, 0, 0, playerAid}, 0xffff));
    Require(caster.m_effectList.size() == 2 && player.m_effectList.size() == 1
            && !firstLine->m_master && !secondLine->m_master && !playerLine->m_master
            && playerCasterLine->m_master,
        "Devotion replacement after death did not clear the old ribbons for only that devoter");

    auto* retained = caster.m_effectList.front();
    auto* retainedLine = spawnLink(retained, second);
    vanish(secondAid, 0);
    Require(!retainedLine->m_master && !retained->ResolveDevotionTarget(),
        "Devotion ribbon remained attached after its devotee vanished");
    registerActor(replacement, secondAid, {500, 510, 520});
    Require(!retained->ResolveDevotionTarget() && !retained->OnProcess(),
        "Devotion ribbon rebound to a different actor with the retired ID");
    dispatch(snapshot(casterAid, {secondAid}, 0));
    Require(caster.m_effectList.size() == 1, "Devotion refresh accumulated an old link");
    auto* casterLine = spawnLink(caster.m_effectList.front(), replacement);

    g_session.m_isEffectOn = 0;
    dispatch(snapshot(casterAid, {}, 0));
    Require(casterLine->m_master && caster.m_effectList.size() == 1,
        "Devotion effects-off handler applied a snapshot");
    g_session.m_isEffectOn = 1;
    dispatch(snapshot(casterAid, {}, 0));
    Require(!casterLine->m_master && caster.m_effectList.empty(),
        "Devotion empty snapshot left a ribbon attached");
    dispatch(snapshot(casterAid, {secondAid}, 0));
    auto* removedCasterLine = spawnLink(caster.m_effectList.front(), replacement);
    vanish(casterAid, 0);
    Require(!removedCasterLine->m_master && !playerCasterLine->m_master && caster.m_effectList.empty(),
        "Devotion devoter vanish did not detach ribbons on both sides");

    g_world.ClearFixedObjects();
    g_world.UnregisterActor(&first);
    g_world.UnregisterActor(&replacement);
    mode.m_runtimeActors.clear();
    mode.m_deferredActorDeletes.clear();
    g_world.m_player = nullptr;
    mode.m_world = nullptr;
    SkillPacketReplayAccess::SetCurrent(nullptr);
    std::cout << "{\"case_id\":\"devotion_list_01cf\",\"outcome\":\"PASS\"}\n";
}
