void BladeStopReplay()
{
    SetCase("blade_stop_01d1", "PK45.03", "selected-01d1",
        "production packet loop -> pair ownership -> rendered actor state");
    constexpr u32 accountAid = 100;
    constexpr u32 firstAid = 0xf1234567;
    constexpr u32 secondAid = firstAid + 1;
    constexpr u32 gray = 0xff404040;
    CPlayer player;
    CGameMode mode;
    player.m_gid = 101;
    player.m_isPc = 1;
    mode.m_world = &g_world;
    SkillPacketReplayAccess::SetCurrent(&mode);
    g_world.m_player = &player;
    g_session.m_aid = accountAid;
    g_session.m_gid = player.m_gid;

    const auto addActor = [&](u32 aid) {
        auto* actor = new CGameActor;
        actor->m_gid = aid;
        mode.m_runtimeActors.emplace(aid, actor);
        g_world.RegisterActor(actor);
        return actor;
    };
    auto* first = addActor(firstAid);
    auto* second = addActor(secondAid);
    CGameModePacketRouter router;
    RegisterDefaultGameModePacketHandlers(router);
    TestConnection input;
    const auto writeLE = [](u8* data, u32 value) {
        for (unsigned index = 0; index < 4; ++index) {
            data[index] = static_cast<u8>(value >> (8 * index));
        }
    };
    const auto frame = [&](u32 source, u32 target, u32 active) {
        std::vector<u8> bytes{0xd1, 0x01, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0};
        writeLE(bytes.data() + 2, source);
        writeLE(bytes.data() + 6, target);
        writeLE(bytes.data() + 10, active);
        return bytes;
    };
    const auto dispatch = [&](const std::vector<u8>& bytes) {
        Require(input.QueueBytes(bytes)
                && ProcessGameModePacketLoop(mode, input, router, 1).packetsDispatched == 1,
            "frame did not dispatch through the production packet loop");
    };
    const auto vanish = [&](u32 aid, u8 reason) {
        std::vector<u8> bytes{0x80, 0, 0, 0, 0, 0, reason};
        writeLE(bytes.data() + 2, aid);
        dispatch(bytes);
    };
    const auto status = [&](u32 aid, u16 icon, bool active) {
        std::vector<u8> bytes{0x96, 0x01, static_cast<u8>(icon), static_cast<u8>(icon >> 8),
            0, 0, 0, 0, static_cast<u8>(active)};
        writeLE(bytes.data() + 4, aid);
        dispatch(bytes);
    };
    const auto cursedCircle = [&](u32 source, u32 target) {
        status(target, 417, true);
        dispatch(frame(source, target, 1));
    };
    const auto start = frame(firstAid, accountAid, 1); // Blade Stop sends victim first.
    Require(input.QueueBytes({start.begin(), start.end() - 1})
            && ProcessGameModePacketLoop(mode, input, router, 1).packetsDispatched == 0
            && !player.IsMotionFrozen(),
        "Blade Stop mutated actor state before the frame completed");
    dispatch({start.back()});
    Require(player.IsMotionFrozen() && player.GetRenderTint() == gray
            && !first->IsMotionFrozen() && first->GetRenderTint() == gray
            && first->m_forceAct == 96 && first->m_forceMot == 4,
        "Blade Stop did not establish the asymmetric pose and freeze");
    const auto oldDeadline = first->m_forceStateEndTick;
    dispatch(start);
    Require(mode.m_bladeStopPairs.size() == 1 && first->m_forceStateEndTick == oldDeadline,
        "duplicate Blade Stop activation created another pair or restarted the pose");
    dispatch(frame(accountAid, firstAid, 0));
    Require(!player.IsMotionFrozen() && player.GetRenderTint() == 0xffffffffu
            && first->GetRenderTint() == 0xffffffffu && !player.m_isForceState,
        "Blade Stop reversed release failed to restore the original target");

    std::vector<u8> cast(24);
    cast[0] = 0x3e;
    cast[1] = 0x01;
    writeLE(cast.data() + 2, accountAid);
    writeLE(cast.data() + 6, firstAid);
    cast[14] = 62;
    writeLE(cast.data() + 20, 50);
    dispatch(cast);
    Require(player.m_castFreezeEndTick && player.IsMotionFrozen(),
        "selected cast ACK did not freeze the caster");
    const auto castDeadline = *player.m_castFreezeEndTick;
    player.m_isForceState = 1;
    player.SetState(4);
    player.m_isForceState = 0;
    Require(player.m_castFreezeEndTick == castDeadline,
        "a rejected actor state change cleared the cast timer");
    player.ExpireCastMotionFreeze(castDeadline);
    Require(player.IsMotionFrozen(), "cast freeze expired at its deadline");
    player.ExpireCastMotionFreeze(castDeadline + 1);
    Require(!player.IsMotionFrozen(), "cast freeze did not expire after its deadline");

    dispatch(cast);
    dispatch(start);
    std::vector<u8> cancel{0xb9, 0x01, 0, 0, 0, 0};
    writeLE(cancel.data() + 2, accountAid);
    dispatch(cancel);
    Require(!player.m_castFreezeEndTick && player.IsMotionFrozen(),
        "cast cancel did not clear its timer independently of Blade Stop");
    dispatch(frame(accountAid, firstAid, 0));
    Require(!player.IsMotionFrozen(), "Blade Stop release left the cancelled cast frozen");

    second->SetArgb(180, 90, 110, 130);
    const u32 priorTint = second->GetRenderTint();
    second->m_isSprArgbFixed = 1;
    cursedCircle(accountAid, firstAid);
    cursedCircle(accountAid, secondAid);
    status(accountAid, 416, true);
    const auto playerDeadline = player.m_forceStateEndTick;
    status(firstAid, 417, false); // The caster still has another target. No 01D1 release is sent.
    Require(!first->IsMotionFrozen() && second->IsMotionFrozen()
            && player.GetRenderTint() == gray && player.m_forceStateEndTick == playerDeadline,
        "Cursed Circle status expiry failed to release only the expiring target");
    player.SetAction(0, 4, 0);
    int heldAction = 0, heldMotion = 0;
    Require(!player.m_isForceState && player.GetBladeStopPose(heldAction, heldMotion)
            && heldAction == 96 + player.Get8Dir(player.m_roty) && heldMotion == 4,
        "post-cast idle reset dropped a Cursed Circle pose while a target remained bound");
    second->SetShowEfst(0x20);
    dispatch(frame(secondAid, accountAid, 0));
    status(accountAid, 416, false);
    status(secondAid, 417, false);
    Require(player.GetRenderTint() == 0xffffffffu && second->IsMotionFrozen()
            && second->GetRenderTint() == ((priorTint & 0xff000000u) | 0x00404040u),
        "Blade Stop release cleared an independent ShowEFST freeze or tint");
    second->SetShowEfst(0);
    Require(!second->IsMotionFrozen() && second->GetRenderTint() == priorTint && second->m_isSprArgbFixed,
        "Blade Stop overwrote the actor's underlying sprite color");

    dispatch(frame(firstAid, secondAid, 1));
    cursedCircle(accountAid, secondAid);
    cursedCircle(accountAid, firstAid);
    status(accountAid, 416, true);
    status(accountAid, 416, false);
    Require(!first->IsMotionFrozen() && second->IsMotionFrozen()
            && player.GetRenderTint() == 0xffffffffu && mode.m_bladeStopPairs.size() == 1,
        "Cursed Circle caster status cancellation cleared an independent Blade Stop pair");
    status(firstAid, 417, false);
    status(secondAid, 417, false);
    dispatch(frame(firstAid, secondAid, 0));

    cursedCircle(firstAid, accountAid); // NPC casters do not get the caster icon.
    cursedCircle(firstAid, secondAid);
    status(secondAid, 417, false);
    Require(!second->IsMotionFrozen() && player.IsMotionFrozen() && first->GetRenderTint() == gray,
        "Cursed Circle target expiry required a caster icon for an NPC");
    dispatch(frame(accountAid, firstAid, 0));
    status(accountAid, 417, false);
    Require(!player.IsMotionFrozen() && first->GetRenderTint() == 0xffffffffu,
        "Cursed Circle NPC's final target did not release");

    dispatch(frame(firstAid, secondAid, 1));
    vanish(firstAid, 1);
    Require(!second->IsMotionFrozen() && mode.m_bladeStopPairs.empty(),
        "death of one endpoint left its partner frozen");
    dispatch(frame(secondAid, firstAid, 1));
    status(secondAid, 417, true);
    vanish(secondAid, 0);
    Require(!first->IsMotionFrozen() && mode.m_bladeStopPairs.empty(),
        "removal of one endpoint left its partner frozen");
    second = addActor(secondAid);
    dispatch(frame(secondAid, firstAid, 0));
    Require(!second->IsMotionFrozen() && !second->m_isForceState,
        "late release applied a pose to a replacement actor with the same ID");
    dispatch(frame(firstAid, secondAid, 1));
    status(secondAid, 417, false);
    Require(second->IsMotionFrozen(), "reused actor ID inherited an old Cursed Circle marker");
    dispatch(frame(accountAid, firstAid, 1));
    g_world.NotifyActorDeleted(&player);
    mode.OnExit();
    Require(mode.m_bladeStopPairs.empty() && mode.m_pendingCursedCircleTargets.empty()
            && player.GetRenderTint() == 0xffffffffu,
        "map exit retained an active Blade Stop presentation");
    SkillPacketReplayAccess::SetCurrent(nullptr);
    std::cout << "{\"case_id\":\"blade_stop_01d1\",\"outcome\":\"PASS\"}\n";
}
