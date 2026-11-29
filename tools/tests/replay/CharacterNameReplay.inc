std::string ReplayResolveHoveredActorName(CGameMode& mode, CGameActor& actor);

void ActorNameRequestReplyReplay(bool legacy = false)
{
    using ro::net::MapGameplaySendProfileId;
    const char* fixture = legacy ? "legacy-0094-0095-0195" : "selected-008c-0095-0195";
    const u8 opcode = legacy ? 0x94 : 0x8c;
    const size_t idOffset = legacy ? 2 : 7;
    const size_t frameSize = idOffset + 4;
    const auto& profile = ro::net::GetActiveMapGameplaySendProfile();
    Require(profile.id == (legacy ? MapGameplaySendProfileId::Legacy : MapGameplaySendProfileId::PacketVer23)
        && profile.getCharNameRequest == opcode, "actor name replay selected the wrong gameplay profile");
    SetCase("actor_name_request_reply", "PK46.02", fixture,
        "production hover label and sender -> loopback -> actor-name handler");
    constexpr u32 npcId = 0x12345678;
    constexpr u32 playerId = npcId + 1;
    auto* connection = CRagConnection::instance();
    connection->Disconnect();
    CGameMode mode;
    auto npcOwner = std::make_unique<CGameActor>();
    CGameActor& npc = *npcOwner;
    npc.m_gid = npcId;
    npc.m_objectType = 6;
    CGameActor player;
    player.m_gid = playerId;
    player.m_isPc = 1;
    mode.m_runtimeActors.emplace(npcId, &npc);
    mode.m_runtimeActors.emplace(playerId, &player);
    Require(ReplayResolveHoveredActorName(mode, npc) == "NPC" && mode.m_actorNameByGIDReqTimer.empty(),
        "offline hover armed the actor name retry timer");
    LoopbackPeer peer(*connection);
    const auto expectRequest = [&](CGameActor& actor) {
        ReplayResolveHoveredActorName(mode, actor);
        const auto captured = peer.ReceiveExact(frameSize);
        const std::array<u8, 4> id{
            static_cast<u8>(actor.m_gid), static_cast<u8>(actor.m_gid >> 8),
            static_cast<u8>(actor.m_gid >> 16), static_cast<u8>(actor.m_gid >> 24)};
        Require(captured[0] == opcode && captured[1] == 0
            && std::equal(id.begin(), id.end(), captured.begin() + idOffset)
            && SelectSocket(peer.peer.value, true, false, std::chrono::milliseconds(25)) == 0,
            "hover name request differs from the profile registry");
        return captured;
    };
    const auto npcRequest = expectRequest(npc);
    ReplayResolveHoveredActorName(mode, npc);
    Require(SelectSocket(peer.peer.value, true, false, std::chrono::milliseconds(30)) == 0,
        "hover name request flooded during the cooldown");
    mode.m_actorNameByGIDReqTimer[npcId] = GetTickCount() - 1000u;
    expectRequest(npc);
    expectRequest(player);

    TestConnection input;
    CGameModePacketRouter router;
    RegisterDefaultGameModePacketHandlers(router);
    const auto dispatch = [&](const std::vector<u8>& frame) {
        Require(input.QueueBytes(frame)
            && ProcessGameModePacketLoop(mode, input, router, 1).packetsDispatched == 1,
            "actor name reply did not pass production framing and routing");
    };
    std::vector<u8> npcReply(30, 0);
    const std::array<u8, 6> npcHeader{0x95, 0, 0x78, 0x56, 0x34, 0x12};
    std::copy(npcHeader.begin(), npcHeader.end(), npcReply.begin());
    std::memcpy(npcReply.data() + 6, "Guide#internal", 14);
    mode.m_characterNameCache[npcId] = "Character";
    dispatch(npcReply);
    Require(ReplayResolveHoveredActorName(mode, npc) == "Guide"
        && mode.m_actorNameByGIDReqTimer.count(npcId) == 0
        && mode.m_characterNameCache.at(npcId) == "Character",
        "NPC reply did not resolve the hover label independently of character names");

    std::vector<u8> playerReply(102, 0);
    const std::array<u8, 6> playerHeader{0x95, 1, 0x79, 0x56, 0x34, 0x12};
    std::copy(playerHeader.begin(), playerHeader.end(), playerReply.begin());
    std::memcpy(playerReply.data() + 6, "Trader", 6);
    std::memcpy(playerReply.data() + 30, "Friends", 7);
    std::memcpy(playerReply.data() + 54, "Guild", 5);
    std::memcpy(playerReply.data() + 78, "Officer", 7);
    dispatch(playerReply);
    const auto& entry = mode.m_actorNameListByGID.at(playerId);
    Require(entry.name == "Trader" && entry.partyName == "Friends" && entry.guildName == "Guild"
        && entry.guildTitle == "Officer" && mode.m_actorNameByGIDReqTimer.count(playerId) == 0,
        "full actor name reply did not populate the player label and affiliations");
    Require(SelectSocket(peer.peer.value, true, false, std::chrono::milliseconds(30)) == 0,
        "resolved actor label sent another name request");
    dispatch({0x80, 0, 0x78, 0x56, 0x34, 0x12, 0});
    mode.m_deferredActorDeletes.clear();
    Require(mode.m_runtimeActors.count(npcId) == 0 && mode.m_actorNameListByGID.count(npcId) == 0,
        "actor removal did not clear the NPC and its name");
    dispatch(npcReply);
    Require(mode.m_runtimeActors.count(npcId) == 0 && mode.m_actorNameListByGID.count(npcId) == 0
        && mode.m_actorNameList.count(npcId) == 0, "late name reply recreated a vanished actor");

    const u32 savedAid = g_session.m_aid;
    const u32 savedGid = g_session.m_gid;
    constexpr u32 ownAid = 0x1234567a;
    constexpr u32 ownAlias = 0u - ownAid;
    g_session.m_aid = ownAid;
    g_session.m_gid = ownAid;
    CWorld world;
    CPlayer local;
    local.m_gid = ownAid;
    world.m_player = &local;
    mode.m_world = &world;
    CGameActor shadow;
    shadow.m_gid = ownAlias;
    shadow.m_isPc = 1;

    auto aliasReply = playerReply;
    std::vector<u8> aliasVanish{0x80, 0, 0, 0, 0, 0, 0};
    for (unsigned byte = 0; byte < 4; ++byte) {
        const auto value = static_cast<u8>(ownAlias >> (8 * byte));
        aliasReply[2 + byte] = aliasVanish[2 + byte] = value;
    }
    dispatch(aliasReply);
    Require(mode.m_actorNameListByGID.count(ownAlias) == 0,
        "an unresolved disguise alias accepted an unsolicited name reply");
    expectRequest(shadow);
    Require(mode.m_actorNameByGIDReqTimer.count(ownAlias) == 1,
        "self-disguise name request lost its pending wire alias");
    dispatch(aliasReply);
    Require(ReplayResolveHoveredActorName(mode, shadow) == "Trader"
            && mode.m_actorNameListByGID.at(ownAlias).guildTitle == "Officer"
            && mode.m_actorNameByGIDReqTimer.count(ownAlias) == 0 && !mode.m_runtimeActors.count(ownAlias),
        "full self-disguise name reply did not resolve the pending alias independently");
    dispatch(aliasVanish);
    dispatch(aliasReply);
    Require(!mode.m_actorNameListByGID.count(ownAlias) && !mode.m_actorNameList.count(ownAlias)
            && world.m_player == &local,
        "late disguise-name reply restored a removed alias or changed the local actor");
    mode.m_world = nullptr;
    world.m_player = nullptr;
    g_session.m_aid = savedAid;
    g_session.m_gid = savedGid;
    mode.m_runtimeActors.clear();
    connection->Disconnect();
    std::cout << "{\"case_id\":\"actor_name_request_reply\",\"fixture_id\":\"" << fixture
        << "\",\"captured_packet_hex\":\"" << Hex(npcRequest) << "\",\"outcome\":\"PASS\"}\n";
}

void CharacterNameReplyIsolationReplay()
{
    SetCase("character_name_reply_isolation", "PK45.05", "selected-20080910-0194-character-id",
        "ProcessGameModePacketLoop -> production router -> character-name acknowledgement");
    constexpr u32 cid=0x12345678;
    CWorld world;
    CGameActor actor;
    CGameMode mode;
    struct Restore {
        CGameMode& mode;
        ~Restore() { mode.m_runtimeActors.clear();mode.m_world=nullptr; }
    } restore{mode};
    mode.m_world=&world;actor.m_gid=cid;mode.m_runtimeActors[cid]=&actor;
    mode.m_actorNameList[cid].name="Visible actor";
    mode.m_actorNameListByGID[cid].name="Visible actor";
    mode.m_actorNameByGIDReqTimer[cid]=42;
    TestConnection connection;
    auto& router=GetProductionGameModePacketRouter();router.Clear();RegisterDefaultGameModePacketHandlers(router);
    std::vector<u8> frame={0x94,1,0x78,0x56,0x34,0x12,'P','r','o','d','u','c','e','r',0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0};
    Require(connection.QueueBytes({frame.begin(),frame.end()-1}),"could not queue fragmented character reply");
    auto result=ProcessGameModePacketLoop(mode,connection,router,1);
    Require(result.packetsProcessed==0 && connection.BufferedBytes()==29,"partial character reply mutated framing state");
    Require(connection.QueueBytes({frame.back()}),"could not complete character reply");
    result=ProcessGameModePacketLoop(mode,connection,router,1);
    Require(result.packetsProcessed==1 && result.packetsDispatched==1 && connection.BufferedBytes()==0,
        "character reply missed production framing/router");
    Require(mode.m_actorNameList[cid].name=="Visible actor" && mode.m_actorNameListByGID[cid].name=="Visible actor"
        && mode.m_actorNameByGIDReqTimer[cid]==42,"character-ID reply overwrote actor-ID cache or request timer");
    Require(mode.m_characterNameCache.at(cid)=="Producer","character-ID reply did not update its own cache");
    frame[2]=0x21;frame[3]=0x43;frame[4]=0x65;frame[5]=0x87;
    Require(connection.QueueBytes(frame),"could not queue unseen character reply");
    result=ProcessGameModePacketLoop(mode,connection,router,1);
    Require(result.packetsDispatched==1 && mode.m_runtimeActors.size()==1
        && mode.m_actorNameList.count(0x87654321)==0 && mode.m_actorNameListByGID.count(0x87654321)==0,
        "character-ID reply created a phantom world actor/cache");
    Require(mode.m_characterNameCache.at(0x87654321)=="Producer","unseen character name was not cached");
    // Empty/zero-ID replies cannot poison a good cache or alter actor state.
    frame[2]=0x78;frame[3]=0x56;frame[4]=0x34;frame[5]=0x12;
    std::fill(frame.begin()+6,frame.end(),0);
    Require(connection.QueueBytes(frame),"could not queue empty character reply");
    result=ProcessGameModePacketLoop(mode,connection,router,1);
    Require(mode.m_characterNameCache.at(cid)=="Producer","empty name erased a known character name");
    frame[2]=frame[3]=frame[4]=frame[5]=0;frame[6]='X';
    Require(connection.QueueBytes(frame),"could not queue zero-ID character reply");
    result=ProcessGameModePacketLoop(mode,connection,router,1);
    Require(mode.m_characterNameCache.count(0)==0 && mode.m_runtimeActors.size()==1,"zero-ID name reply created state");
    std::cout<<"{\"case_id\":\"character_name_reply_isolation\",\"contract_id\":\"PK45.05\",\"opcode\":\"0194\",\"outcome\":\"PASS\"}"<<std::endl;
}

void CharacterNameRequestReplyReplay(bool legacy = false)
{
    const u16 opcode = legacy ? 0x0193 : 0x00a2;
    const int frameSize = legacy ? 6 : 15;
    const int idOffset = legacy ? 2 : 11;
    SetCase("character_name_request_reply", "PK45.05",
        legacy ? "legacy-0193-6-cid2-0194" : "selected-20080910-00a2-15-cid11-0194",
        "CGameMode::ResolveCharacterName -> active builder -> CRagConnection::SendPacket; production receive loop");
    constexpr u32 cid=0x92345678;
    auto* connection=CRagConnection::instance();connection->Disconnect();
    CGameMode mode;
    Require(mode.ResolveCharacterName(cid).empty() && mode.m_characterNameReqTimer.empty(),
        "failed character lookup send suppressed a later retry");
    const auto& profile=ro::net::GetActiveMapGameplaySendProfile();
    Require(profile.characterNameRequest == opcode && profile.characterNameRequestLength == frameSize
        && profile.characterNameRequestIdOffset == idOffset, "name lookup differs from the profile registration");
    std::array<u8,15> guard;guard.fill(0xa5);int length=99;
    Require(!ro::net::BuildActiveCharacterNameRequestPacket(cid,guard.data(),frameSize-1,&length) && length==0
        && std::all_of(guard.begin(),guard.end(),[](u8 b){return b==0xa5;}),"short name buffer was mutated/accepted");
    Require(!ro::net::BuildActiveCharacterNameRequestPacket(0,guard.data(),15,&length),"zero character ID was sent");
    LoopbackPeer peer(*connection);
    Require(mode.ResolveCharacterName(cid).empty() && mode.m_characterNameReqTimer.count(cid)==1,
        "unknown character did not enter pending state after a successful send");
    const auto matchesRequest = [&](const std::vector<u8>& frame) {
        constexpr std::array<u8, 4> idBytes{0x78, 0x56, 0x34, 0x92};
        return frame[0] == static_cast<u8>(opcode) && frame[1] == static_cast<u8>(opcode >> 8)
            && std::equal(idBytes.begin(), idBytes.end(), frame.begin() + idOffset);
    };
    const auto captured = peer.ReceiveExact(frameSize);
    Require(matchesRequest(captured),"captured request differs from server opcode/length/CID offset");
    Require(mode.ResolveCharacterName(cid).empty(),"pending lookup invented a name");
    Require(SelectSocket(peer.peer.value,true,false,std::chrono::milliseconds(40))==0,"pending lookup flooded duplicate requests");
    // Expire the production timer without a wall-clock sleep, including wrap-safe subtraction.
    mode.m_characterNameReqTimer[cid]=GetTickCount()-2500u;
    Require(mode.ResolveCharacterName(cid).empty(),"retry invented a name");
    const auto retry = peer.ReceiveExact(frameSize);
    Require(matchesRequest(retry),"expired lookup did not retry the registered request");
    TestConnection input;
    auto& router=GetProductionGameModePacketRouter();router.Clear();RegisterDefaultGameModePacketHandlers(router);
    const std::vector<u8> reply={0x94,1,0x78,0x56,0x34,0x92,'S','m','i','t','h',0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0};
    Require(input.QueueBytes(reply),"could not queue producer-name reply");
    const auto result=ProcessGameModePacketLoop(mode,input,router,1);
    Require(result.packetsDispatched==1 && mode.ResolveCharacterName(cid)=="Smith"
        && mode.m_characterNameReqTimer.count(cid)==0,"reply did not complete the matching character lookup");
    Require(SelectSocket(peer.peer.value,true,false,std::chrono::milliseconds(40))==0,"cached name emitted another request");
    Require(mode.m_runtimeActors.empty() && mode.m_actorNameList.empty() && mode.m_actorNameListByGID.empty(),
        "character lookup created actor state");
    connection->Disconnect();
    if (legacy) {
        std::cout << "{\"case_id\":\"character_name_request_reply\",\"contract_id\":\"PK45.05\","
            "\"request_opcode\":\"0193\",\"length\":6,\"character_id_offset\":2,\"captured_packet_hex\":\""
            << Hex(captured) << "\",\"outcome\":\"PASS\"}\n";
        return;
    }
    std::cout<<"{\"case_id\":\"character_name_request_reply\",\"contract_id\":\"PK45.05\",\"request_opcode\":\"00A2\",\"length\":15,\"character_id_offset\":11,\"captured_hex\":\""<<Hex(captured)
        <<"\",\"padding\":\"ignored bytes 2..10 vary with tick\",\"outcome\":\"PASS\"}"<<std::endl;
}
