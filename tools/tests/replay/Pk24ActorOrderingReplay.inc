void Pk24ActorOrderingReplay()
{
    SetCase("pk24_selected_actor_ordering", "PK24.03", "PK24-selected-actor-ordering",
        "production state/look/spawn/vanish handlers and map exit");

    Require(g_world.m_actorList.empty() && g_world.m_gameObjectList.empty(),
        "actor ordering replay requires its isolated test process");
    class ResourcePlayer final : public CPlayer {
    public:
        std::vector<msgparam_t> numbers;
        std::vector<u32> numberColors;
        void SendMsg(CGameObject* src, int msg, msgparam_t a, msgparam_t b, msgparam_t c) override
        {
            if (msg == 88) {
                numbers.push_back(a);
                numberColors.push_back(static_cast<u32>(b));
                return;
            }
            CPlayer::SendMsg(src, msg, a, b, c);
        }
    } player;
    player.m_gid = 1;
    g_session.m_aid = player.m_gid;
    g_session.m_gid = player.m_gid;
    g_session.m_isEffectOn = 1;
    g_world.m_player = &player;
    CGameMode mode;
    mode.m_world = &g_world;
    SkillPacketReplayAccess::SetCurrent(&mode);
    CGameModePacketRouter router;
    RegisterDefaultGameModePacketHandlers(router);
    const auto dispatch = [&](const auto& bytes, u16 opcode) {
        PacketView packet{};
        int consumed = 0;
        Require(TryReadPacket(bytes.data(), static_cast<int>(bytes.size()), packet, consumed)
            && packet.packetId == opcode && consumed == static_cast<int>(bytes.size())
            && router.Dispatch(mode, packet), "actor ordering frame failed production dispatch: " + std::to_string(opcode));
    };
    constexpr u32 gid = 0x1234abcdu;
    const auto actorFor = [&]() -> CGameActor* {
        const auto it = mode.m_runtimeActors.find(gid);
        return it == mode.m_runtimeActors.end() ? nullptr : it->second;
    };
    const auto worldCount = [&] {
        return std::count_if(g_world.m_actorList.begin(), g_world.m_actorList.end(),
            [](const CGameActor* actor) { return actor != nullptr && actor->m_gid == gid; });
    };
    const auto look = [](u32 target, u8 type, u16 value, u16 secondary) {
        return std::array<u8, 11>{0xd7, 1, static_cast<u8>(target), static_cast<u8>(target >> 8),
            static_cast<u8>(target >> 16), static_cast<u8>(target >> 24), type, static_cast<u8>(value),
            static_cast<u8>(value >> 8), static_cast<u8>(secondary), static_cast<u8>(secondary >> 8)};
    };
    dispatch(look(0x2b010203u, 0xff, 7, 0), 0x01d7);
    Require(!mode.m_runtimeActors.count(0x2b010203u) && !mode.m_aidList.count(0x2b010203u),
        "unrecognized look type created an actor or presence entry");
    dispatch(look(1, 2, 0x4321, 0x8765), 0x01d7);
    Require(player.m_weapon == 0x4321 && player.m_shield == 0x8765
            && g_session.m_playerWeapon == 0x4321 && g_session.m_playerShield == 0x8765,
        "local look did not apply distinct weapon and shield words");
    dispatch(look(1, 9, 0x1234, 0), 0x01d7);
    Require(player.m_shoe == 0, "local shoe look changed the local actor");
    dispatch(look(0x2b010203u, 9, 2301, 0), 0x01d7);
    dispatch(look(0x2b010203u, 11, 1, 0), 0x01d7);
    Require(!mode.m_runtimeActors.count(0x2b010203u) && !mode.m_aidList.count(0x2b010203u),
        "shoe or costume reset created an actor or presence entry");
    dispatch(look(gid, 2, 0x3355, 2110), 0x01d7);
    Require(!actorFor() && !mode.m_aidList.count(gid),
        "weapon look created an actor before entry or state bootstrap");

    dispatch(std::array<u8, 8>{0xb0, 0, 5, 0, 1, 0, 0, 0x80}, 0x00b0);
    dispatch(std::array<u8, 8>{0xb0, 0, 7, 0, 2, 0, 0, 0x80}, 0x00b0);
    dispatch(std::array<u8, 15>{0x29, 0x02, 0xcd, 0xab, 0x34, 0x12, 1, 0, 2, 0,
        0x80, 0x00, 0x00, 0x40, 3}, 0x0229);
    CGameActor* const placeholder = actorFor();
    Require(placeholder && placeholder->m_bodyState == 1 && placeholder->m_healthState == 2
        && placeholder->m_effectState == 0x40000080 && placeholder->m_pkState == 3,
        "selected state update did not populate the pre-spawn actor");
    dispatch(std::array<u8, 11>{0xd7, 0x01, 0xcd, 0xab, 0x34, 0x12, 0, 0xa1, 0x0f, 0, 0}, 0x01d7);
    Require(actorFor() == placeholder && placeholder->m_job == 4001,
        "pre-spawn look did not update the state-created actor");

    // The fixed 02ED header places the GID directly after the opcode.
    std::array<u8, 59> spawn{0xed, 0x02, 0xcd, 0xab, 0x34, 0x12, 100};
    spawn[16] = 0xa1;
    spawn[17] = 0x0f;
    spawn[20] = 0x34;
    spawn[21] = 0x12;
    spawn[22] = 0x01;
    spawn[49] = 1;
    spawn[50] = 0x20;
    spawn[51] = 0x20;
    spawn[52] = 0x20;
    spawn[55] = 50;
    spawn[57] = 2;
    dispatch(spawn, 0x02ed);
    auto* const spawned = dynamic_cast<CPc*>(actorFor());
    Require(spawned && spawned->m_job == 4001 && spawned->m_clevel == 50
        && spawned->m_weapon == 0x11234 && spawned->m_shield == 0 && spawned->m_charfont == 2
        && spawned->m_effectState == 0 && g_world.GetGameActorByAID(gid) == spawned && worldCount() == 1,
        "selected spawn lost appearance fields or did not reconcile the placeholder to one world actor");
    dispatch(look(gid, 2, 0x3355, 2110), 0x01d7);
    Require(spawned->m_weapon == 0x3355 && spawned->m_shield == 2110, "remote weapon and shield look decoded incorrectly");
    dispatch(look(gid, 2, 0x3355, 0), 0x01d7);
    Require(spawned->m_weapon == 0x3355 && spawned->m_shield == 0, "shield removal changed the weapon look");
    dispatch(look(gid, 2, 0, 2101), 0x01d7);
    Require(spawned->m_weapon == 0 && spawned->m_shield == 2101, "weapon removal changed the shield look");
    dispatch(look(gid, 9, 0x2345, 0), 0x01d7);
    Require(spawned->m_shoe == 0x2345 && player.m_shoe == 0
            && g_session.m_playerWeapon == 0x4321 && g_session.m_playerShield == 0x8765,
        "remote shoe look failed to update the resolved actor or overwrote local appearance");
    dispatch(look(gid, 9, 0x2345, 0xffff), 0x01d7);
    Require(static_cast<u32>(spawned->m_shoe) == 0xffff2345u,
        "remote shoe setter discarded the high bits of the primary client's shoe word");
    dispatch(look(gid, 9, 0x2345, 0), 0x01d7);
    dispatch(look(gid, 3, 100, 0), 0x01d7);
    dispatch(look(1, 3, 101, 0), 0x01d7);
    dispatch(look(gid, 11, 1, 0), 0x01d7);
    dispatch(look(1, 11, 1, 0), 0x01d7);
    Require(spawned->m_accessory == 100 && player.m_accessory == 101,
        "the selected client's unsupported costume reset changed headgear");
    dispatch(spawn, 0x02ed);
    Require(actorFor() == spawned && worldCount() == 1 && spawned->m_shield == 2101 && spawned->m_shoe == 0x2345,
        "duplicate selected spawn replaced the actor or discarded its shield or shoes");

    mode.m_isPlayerDead = 1;
    mode.m_isOnQuest = 1;
    mode.m_waitingUseItemAck = 1;
    dispatch(std::array<u8, 8>{0x48, 1, 0x77, 0xab, 0x34, 0x12, 0, 0}, 0x0148);
    Require(mode.m_waitingUseItemAck == 1 && worldCount() == 1,
        "resurrection of an unknown actor retired the item acknowledgment or materialized an actor");
    dispatch(std::array<u8, 7>{0x80, 0, 0xcd, 0xab, 0x34, 0x12, 1}, 0x0080);
    Require(actorFor() == spawned, "death removed the actor before its resurrection");
    spawned->m_isLieOnGround = 1;
    spawned->m_shouldAddPickInfo = 0;
    spawned->m_isMotionFreezed = 1;
    dispatch(std::array<u8, 8>{0x48, 1, 0xcd, 0xab, 0x34, 0x12, 0, 0}, 0x0148);
    Require(spawned->m_stateId == 0 && spawned->m_baseAction == 0
            && !spawned->m_isLieOnGround && !spawned->m_isMotionFreezed
            && !spawned->m_vanishTime && !spawned->m_willBeDead && spawned->m_shouldAddPickInfo,
        "resurrection did not return the existing actor to its pickable standing state");
    Require(mode.m_isPlayerDead && mode.m_isOnQuest && !mode.m_waitingUseItemAck,
        "remote resurrection did not isolate local death flags and release item acknowledgment");
    mode.m_isPlayerDead = 0;
    mode.m_isOnQuest = 0;
    // The regular-ID observer receives this ordering when the disguise uses a player view.
    dispatch(spawn, 0x02ed);
    Require(actorFor() == spawned && worldCount() == 1 && spawned->m_stateId == 0
            && spawned->m_shouldAddPickInfo && !spawned->m_isLieOnGround && spawned->m_job == 4001,
        "the spawn following resurrection replaced the actor or undid its recovery");

    std::array<u8, 60> idle{};
    std::copy_n(spawn.begin(), 55, idle.begin());
    idle[0] = 0xee;
    idle[20] = 0x78;
    idle[21] = 0x56;
    idle[22] = 0x02;
    idle[50] = 3;
    idle[51] = 0;
    idle[52] = 0xd5;
    idle[55] = 2;
    idle[56] = 90;
    idle[58] = 0x45;
    idle[59] = 0x23;
    dispatch(idle, 0x02ee);
    Require(actorFor() == spawned && worldCount() == 1, "selected idle entry duplicated the actor");
    Require(spawned->m_weapon == 0x25678 && spawned->m_shield == 2101,
        "selected idle entry lost weapon or shield (" + std::to_string(spawned->m_weapon)
            + ", " + std::to_string(spawned->m_shield) + ")");
    Require(spawned->m_isSitting && spawned->m_clevel == 90 && spawned->m_charfont == 0x2345,
        "selected idle entry lost posture, level, or font (" + std::to_string(spawned->m_isSitting)
            + ", " + std::to_string(spawned->m_clevel) + ", " + std::to_string(spawned->m_charfont) + ")");
    Require(spawned->m_moveDestX == 12 && spawned->m_moveDestY == 13,
        "selected idle entry lost its decoded position");
    std::vector<u8> compatibilitySpawn(spawn.begin(), spawn.end() - 2);
    compatibilitySpawn[0] = 0x2b;
    std::vector<u8> compatibilityIdle(idle.begin(), idle.end() - 2);
    compatibilityIdle[0] = 0x2a;
    auto compatibilityBatch = compatibilitySpawn;
    compatibilityBatch.insert(compatibilityBatch.end(), compatibilityIdle.begin(), compatibilityIdle.end());
    TestConnection input;
    LoopbackPeer server(input);
    server.Send(compatibilityBatch);
    WaitKernelPending(input, static_cast<int>(compatibilityBatch.size()));
    Require(ProcessGameModePacketLoop(mode, input, router, 1).packetsDispatched == 1
        && actorFor() == spawned && spawned->m_weapon == 0x11234 && spawned->m_shield == 2101,
        "022B did not preserve the wide weapon and independent shield");
    Require(ProcessGameModePacketLoop(mode, input, router, 1).packetsDispatched == 1
        && input.BufferedBytes() == 0 && actorFor() == spawned && worldCount() == 1
        && spawned->m_weapon == 0x25678 && spawned->m_shield == 2101 && spawned->m_charfont == 0
        && spawned->m_isSitting && spawned->m_clevel == 90,
        "022A lost the wide weapon, posture, or packet boundary");
    dispatch(look(gid, 9, 0, 0), 0x01d7);
    Require(!spawned->m_shoe && player.m_shoe == 0, "remote shoe removal changed local shoe state");

    dispatch(std::array<u8, 18>{0x8a, 0x02, 0xcd, 0xab, 0x34, 0x12, 0, 0, 0, 0,
        50, 0, 0, 0, 0x10}, 0x028a);
    Require(spawned->m_effectList.size() == 1, "ShowEFST did not attach a status effect to the spawned actor");
    std::array<u8, 102> fullName{0x95, 1, 0xcd, 0xab, 0x34, 0x12};
    std::fill_n(fullName.begin() + 6, 24, 'N');
    std::fill_n(fullName.begin() + 30, 24, 'P');
    std::fill_n(fullName.begin() + 54, 24, 'G');
    std::fill_n(fullName.begin() + 78, 24, 'T');
    mode.m_characterNameCache[gid] = "Producer";
    dispatch(fullName, 0x0195);
    const auto hasFullName = [&](const NamePair& name) {
        return name.name == std::string(24, 'N') && name.partyName == std::string(24, 'P')
            && name.guildName == std::string(24, 'G') && name.guildTitle == std::string(24, 'T');
    };
    Require(hasFullName(mode.m_actorNameListByGID.at(gid)) && hasFullName(mode.m_actorNameList.at(gid)),
        "full-width actor names or affiliations crossed packet-field boundaries");
    mode.m_actorNameByGIDReqTimer[gid] = GetTickCount();
    dispatch(std::array<u8, 7>{0x80, 0, 0xcd, 0xab, 0x34, 0x12, 0}, 0x0080);
    dispatch(look(gid, 2, 0x3355, 2110), 0x01d7);
    Require(!actorFor() && !mode.m_aidList.count(gid),
        "late weapon look recreated the vanished actor or its presence entry");
    Require(!actorFor() && worldCount() == 0 && spawned->m_effectList.empty()
        && mode.m_deferredActorDeletes.size() == 1,
        "vanish did not detach the effect and remove both actor lookups before deferred deletion");
    dispatch(fullName, 0x0195);
    Require(!mode.m_actorNameListByGID.count(gid) && !mode.m_actorNameList.count(gid)
            && !mode.m_actorNameByGIDReqTimer.count(gid) && mode.m_characterNameCache.at(gid) == "Producer",
        "vanish or late full reply kept actor name state or changed the character namespace");
    g_world.UpdateGameObjects();
    dispatch(spawn, 0x02ed);
    Require(actorFor() && actorFor() != spawned && worldCount() == 1 && actorFor()->m_effectList.empty(),
        "reappearance did not create one fresh actor without stale effects");
    Require(!mode.m_actorNameListByGID.count(gid), "reappearing actor inherited stale affiliations");
    dispatch(fullName, 0x0195);
    std::fill(fullName.begin() + 30, fullName.end(), 0);
    dispatch(fullName, 0x0195);
    const auto& refreshed = mode.m_actorNameListByGID.at(gid);
    Require(refreshed.name == std::string(24, 'N') && refreshed.partyName.empty()
            && refreshed.guildName.empty() && refreshed.guildTitle.empty(),
        "a full name refresh retained former party or guild affiliations");

    constexpr u32 flagGid = 0x04332211u;
    const auto flagActor = [&] { return g_world.GetGameActorByAID(flagGid); };
    const std::array<u8, 42> flagSpawn{
        0x7c, 0, 6, 0x11, 0x22, 0x33, 0x04, 150, 0,
        0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 99, 0, 0xd2, 2, 17, 0,
        1, 0, 2, 0, 0, 0, 0, 0, 0, 0, 0, 0, 3, 0, 0xd5, 0, 0,
    };
    dispatch(flagSpawn, 0x007c);
    CGameActor* const flag = flagActor();
    Require(flag && flag->m_objectType == 6 && !flag->m_isPc && flag->m_job == 722
            && flag->m_gdid == 0x10002 && flag->m_emblemVersion == 17
            && flag->m_moveDestX == 12 && flag->m_moveDestY == 13,
        "selected fallback spawn lost guild flag identity, emblem, or position");

    std::array<u8, 55> flagIdle{0x78, 0, 6, 0x11, 0x22, 0x33, 0x04, 150, 0};
    flagIdle[15] = 0xd2;
    flagIdle[16] = 2;
    flagIdle[21] = 98;
    flagIdle[23] = 18;
    flagIdle[25] = 1;
    flagIdle[27] = 2;
    flagIdle[35] = 2;
    flagIdle[37] = 1;
    flagIdle[39] = 18;
    flagIdle[47] = 4;
    flagIdle[49] = 0xe1;
    dispatch(flagIdle, 0x0078);
    Require(flagActor() == flag && flag->m_gdid == 0x10002 && flag->m_emblemVersion == 18
            && flag->m_moveDestX == 16 && flag->m_moveDestY == 14,
        "selected fallback idle misread the shifted identity, emblem, or position");
    flagIdle[52] = 2;
    dispatch(flagIdle, 0x0078);
    Require(flag->m_isSitting, "selected fallback idle did not apply sitting state");
    flagIdle[52] = 0;
    dispatch(flagIdle, 0x0078);
    Require(!flag->m_isSitting, "selected fallback idle did not clear sitting state");
    dispatch(std::array<u8, 7>{0x80, 0, 0x11, 0x22, 0x33, 0x04, 0}, 0x0080);
    Require(!flagActor(), "selected fallback actor did not leave the world");

    auto disguisedSpawn = flagSpawn;
    disguisedSpawn[2] = 0;
    disguisedSpawn[21] = 0xea;
    disguisedSpawn[22] = 3;
    disguisedSpawn[40] = 5;
    disguisedSpawn[41] = 5;
    dispatch(disguisedSpawn, 0x007c);
    Require(flagActor() && flagActor()->m_job == 1002 && flagActor()->m_xSize == 5
            && flagActor()->m_ySize == 5,
        "selected fallback spawn lost the size fields of a disguised player");
    dispatch(std::array<u8, 7>{0x80, 0, 0x11, 0x22, 0x33, 0x04, 0}, 0x0080);
    Require(player.m_Hp == 0x80000001u && player.m_Sp == 0x80000002u
        && g_session.GetCharacterVitals().hp == player.m_Hp && g_session.GetCharacterVitals().sp == player.m_Sp,
        "remote lifecycle changed local high-bit resources");

    const auto requireVitals = [&](u32 hp, u32 sp) {
        const auto& vitals = g_session.GetCharacterVitals();
        Require(player.m_Hp == hp && vitals.hp == hp && player.m_Sp == sp && vitals.sp == sp,
            "actor and session resources disagreed with the selected event ordering");
    };
    const std::array<u8, 8> hpSnapshot{0xb0, 0, 5, 0, 0x50, 0xc3, 0, 0}; // 50,000
    const std::array<u8, 14> healVisual{0x84, 2, 1, 0, 0, 0, 0x38, 1, 0, 0, 123, 0, 0, 0}; // EF_HEAL 312
    const std::array<u8, 6> recovery{0x3d, 1, 5, 0, 17, 0};
    dispatch(std::array<u8, 8>{0xb0, 0, 7, 0, 0x84, 3, 0, 0}, 0x00b0); // 900 SP
    dispatch(std::array<u8, 9>{0x96, 1, 34, 0, 1, 0, 0, 0, 1}, 0x0196);
    Require(g_session.IsStatusIconActive(34), "Hallucination did not start through its selected status route");
    dispatch(hpSnapshot, 0x00b0);
    std::array<u8, 33> displayDamage{0xde, 1, 18, 0, 0xcd, 0xab, 0x34, 0x12, 1};
    displayDamage[24] = 9;
    displayDamage[25] = 3; // 777 shown by the server during Hallucination.
    displayDamage[28] = 1;
    displayDamage[30] = 1;
    displayDamage[32] = 4;
    dispatch(displayDamage, 0x01de);
    Require(player.m_willBeAttackedList.size() == 1 && player.m_willBeAttackedList.back().damage == 777,
        "Hallucination damage display did not preserve the server's queued hit value");
    requireVitals(50000, 900);
    dispatch(healVisual, 0x0284);
    requireVitals(50000, 900);
    dispatch(recovery, 0x013d);
    requireVitals(50017, 900);
    dispatch(healVisual, 0x0284);
    requireVitals(50017, 900);
    dispatch(hpSnapshot, 0x00b0);
    requireVitals(50000, 900);
    dispatch(std::array<u8, 15>{0x1a, 1, 28, 0, 199, 0, 1, 0, 0, 0, 1, 0, 0, 0, 1}, 0x011a);
    requireVitals(50000, 900);
    Require(player.numbers == std::vector<msgparam_t>({123, 17, 123, 199}),
        "selected visual/recovery routes did not dispatch their presentation values independently");
    dispatch(std::array<u8, 9>{0x96, 1, 34, 0, 1, 0, 0, 0, 0}, 0x0196);
    Require(!g_session.IsStatusIconActive(34), "Hallucination did not end through its selected status route");

    // Historical 043F remains framed by the client but is inactive on 20080910.
    const auto timedStatus = [&](u32 duration, u8 flag) {
        std::array<u8, 25> packet{0x3f, 4, 34, 0, 1, 0, 0, 0, flag};
        for (u32 byte = 0; byte < 4; ++byte) {
            packet[9 + byte] = static_cast<u8>(duration >> (byte * 8));
        }
        dispatch(packet, 0x043f);
    };
    const auto& icons = g_session.GetActiveStatusIcons();
    const auto hallucinationIcon = [&] {
        return std::find_if(icons.begin(), icons.end(), [](const ACTIVE_STATUS_ICON& icon) {
            return icon.statusType == 34;
        });
    };
    const u32 beforeTimedStatus = GetTickCount();
    timedStatus(12000, 1);
    auto activeIcon = hallucinationIcon();
    Require(activeIcon != icons.end() && activeIcon->hasTimer
            && activeIcon->expireTick - beforeTimedStatus >= 12000
            && activeIcon->expireTick - GetTickCount() <= 12000,
        "historical status did not start a timer in local milliseconds");
    const u32 deadline = activeIcon->expireTick;
    timedStatus(9999, 2);
    activeIcon = hallucinationIcon();
    Require(activeIcon != icons.end() && activeIcon->hasTimer && activeIcon->expireTick == deadline,
        "malformed historical status replaced a live timer");
    g_session.PruneExpiredStatusIcons(deadline - 1);
    activeIcon = hallucinationIcon();
    Require(activeIcon != icons.end() && activeIcon->RemainingMs(deadline - 1) == 1,
        "historical status expired before its deadline");
    g_session.PruneExpiredStatusIcons(deadline);
    Require(hallucinationIcon() == icons.end(), "historical status survived its deadline");

    for (const u32 indefiniteDuration : {9999u, 0xffffffffu, 0u}) {
        timedStatus(indefiniteDuration, 1);
        activeIcon = hallucinationIcon();
        Require(activeIcon != icons.end() && !activeIcon->hasTimer,
            "an indefinite historical status started a timer");
        timedStatus(0, 0);
        Require(hallucinationIcon() == icons.end(), "historical status removal left its icon");
    }

    const ACTIVE_STATUS_ICON wrappedStatus{34, true, 0};
    Require(wrappedStatus.RemainingMs(0xfffffff0u) == 16 && wrappedStatus.RemainingMs(0xffffffffu) == 1
            && wrappedStatus.RemainingMs(0) == 0 && wrappedStatus.RemainingMs(1) == 0,
        "historical status did not count down across rollover to a zero deadline");

    const auto directEffectCount = player.m_effectList.size();
    const auto directNumberCount = player.numbers.size();
    dispatch(std::array<u8, 10>{0xf3, 1, 1, 0, 0, 0, 154, 0, 0, 0}, 0x01f3);
    Require(player.m_effectList.size() == directEffectCount + 1
            && player.m_effectList.back()->GetEffectType() == 154 && player.numbers.size() == directNumberCount,
        "01F3 failed to launch a direct effect without a number");
    dispatch(std::array<u8, 10>{0xf3, 1, 1, 0, 0, 0, 0x61, 0xea, 0, 0}, 0x01f3);
    dispatch(std::array<u8, 10>{0xf3, 1, 9, 0, 0, 0, 154, 0, 0, 0}, 0x01f3);
    Require(player.m_effectList.size() == directEffectCount + 1 && !mode.m_runtimeActors.count(9),
        "01F3 launched an out-of-range effect or created an absent actor");
    auto* const effectActor = actorFor();
    Require(effectActor, "direct-effect fixture lost its remote actor");
    const auto remoteEffectCount = effectActor->m_effectList.size();
    dispatch(std::array<u8, 10>{0xf3, 1, 0xcd, 0xab, 0x34, 0x12, 155, 0, 0, 0}, 0x01f3);
    Require(effectActor->m_effectList.size() == remoteEffectCount + 1
            && effectActor->m_effectList.back()->GetEffectType() == 155
            && player.m_effectList.size() == directEffectCount + 1,
        "01F3 did not keep the remote effect on its own actor");

    const std::array<u8, 14> otherHealVisual{0x84, 2, 1, 0, 0, 0, 0x77, 4, 0, 0, 123, 0, 0, 0}; // 1143
    const std::array<u8, 14> greenNumber{0x84, 2, 1, 0, 0, 0, 0x91, 2, 0, 0, 123, 0, 0, 0}; // 657
    for (const auto& visual : {healVisual, otherHealVisual}) {
        dispatch(visual, 0x0284);
        Require(player.m_effectList.back()->GetEffectType() == (visual == healVisual ? 312 : 1143)
                && player.numbers.back() == 123 && player.numberColors.back() == 0xff0000ffu,
            "0284 selected heal visual or numeric payload differs");
        dispatch(greenNumber, 0x0284);
        Require(player.m_effectList.back()->GetEffectType() == 657 && player.numbers.back() == 123
                && player.numberColors.back() == 0xff00ff00u,
            "0284 selected green number failed after the heal visual");
        requireVitals(50000, 900);
    }
    const auto numericOnlyEffectCount = player.m_effectList.size();
    dispatch(std::array<u8, 14>{0x84, 2, 1, 0, 0, 0, 0x61, 0xea, 0, 0, 7, 0, 0, 0}, 0x0284);
    Require(player.numbers.back() == 7 && player.m_effectList.size() == numericOnlyEffectCount,
        "0284 mistook an out-of-range effect ID for a reason to discard its number");

    // Historical local EF_HPTIME/EF_SPTIME still have their own additive branch.
    dispatch(std::array<u8, 14>{0x84, 2, 1, 0, 0, 0, 0x4b, 1, 0, 0, 9, 0, 0, 0}, 0x0284);
    dispatch(std::array<u8, 14>{0x84, 2, 1, 0, 0, 0, 0x4c, 1, 0, 0, 11, 0, 0, 0}, 0x0284);
    requireVitals(50009, 911);
    player.m_Hp = 7;
    player.m_Sp = 9;
    dispatch(std::array<u8, 14>{0x84, 2, 1, 0, 0, 0, 0x4b, 1, 0, 0, 0xff, 0xff, 0xff, 0xff}, 0x0284);
    dispatch(std::array<u8, 14>{0x84, 2, 1, 0, 0, 0, 0x4c, 1, 0, 0, 0, 0, 0, 0x80}, 0x0284);
    requireVitals(50008, 0x8000038fu);
    auto selfDisguise = spawn;
    std::fill_n(selfDisguise.begin() + 2, 4, u8{0xff}); // -AID with the fixture's AID of 1.
    const u32 disguiseId = u32{0} - player.m_gid;
    const auto now = timeGetTime();
    Require(player.ShouldDrawSprite(now), "the ordinary local player sprite started hidden");
    dispatch(selfDisguise, 0x02ed);
    auto* const disguise = mode.m_runtimeActors.at(disguiseId);
    Require(disguise->ShouldDrawSprite(now) && !player.ShouldDrawSprite(now),
        "the player-view disguise did not replace the ordinary local sprite");
    dispatch(std::array<u8, 7>{0x80, 0, 1, 0, 0, 0, 1}, 0x0080);
    dispatch(std::array<u8, 7>{0x80, 0, 0xff, 0xff, 0xff, 0xff, 1}, 0x0080);
    Require(disguise->m_stateId == 3 && !player.ShouldDrawSprite(now),
        "the player-view disguise did not keep its own corpse pose");
    dispatch(std::array<u8, 8>{0x48, 1, 1, 0, 0, 0, 0, 0}, 0x0148);
    Require(disguise->m_stateId == 0 && !disguise->m_isLieOnGround && !mode.m_isPlayerDead,
        "resurrection for the real account ID left the visible disguise in its corpse pose");
    dispatch(selfDisguise, 0x02ed);
    Require(!mode.m_isPlayerDead && mode.m_runtimeActors.at(disguiseId) == disguise
            && disguise->ShouldDrawSprite(now) && !player.ShouldDrawSprite(now),
        "resurrection duplicated or replaced the local disguise sprite");
    dispatch(std::array<u8, 7>{0x80, 0, 0xff, 0xff, 0xff, 0xff, 0}, 0x0080);
    Require(mode.m_runtimeActors.find(disguiseId) == mode.m_runtimeActors.end() && player.ShouldDrawSprite(now),
        "disguise removal did not restore the ordinary local sprite");

    g_world.NotifyActorDeleted(&player);
    mode.OnExit();
    g_world.UpdateGameObjects();
    Require(mode.m_runtimeActors.empty() && mode.m_deferredActorDeletes.empty()
        && g_world.m_actorList.empty() && g_world.m_gameObjectList.empty(),
        "map exit retained actors or attached effects from the ordering replay");
    SkillPacketReplayAccess::SetCurrent(nullptr);
    std::cout << "{\"case_id\":\"pk24_selected_actor_ordering\",\"contract_id\":\"PK24.03\",\"outcome\":\"PASS\"}\n";
}
