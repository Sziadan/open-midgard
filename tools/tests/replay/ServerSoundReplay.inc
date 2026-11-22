void ServerSoundReplay()
{
    SetCase("server_sound_01d3", "PK45.03", "selected-01d3",
        "production packet loop -> repeat scheduling and map teardown");
    CGameMode mode;
    mode.m_world = &g_world;
    SkillPacketReplayAccess::SetCurrent(&mode);
    const auto previousSoundOn = g_isSoundOn;
    g_isSoundOn = 0;

    CGameModePacketRouter router;
    RegisterDefaultGameModePacketHandlers(router);
    TestConnection input;
    const auto frame = [](std::string_view name, u8 action, u32 term, u32 aid) {
        std::vector<u8> bytes(35);
        bytes[0] = 0xd3;
        bytes[1] = 0x01;
        std::copy_n(name.begin(), std::min(name.size(), size_t{24}), bytes.begin() + 2);
        bytes[26] = action;
        for (unsigned index = 0; index < 4; ++index) {
            bytes[27 + index] = static_cast<u8>(term >> (8 * index));
            bytes[31 + index] = static_cast<u8>(aid >> (8 * index));
        }
        return bytes;
    };
    const auto dispatch = [&](const std::vector<u8>& bytes) {
        Require(input.QueueBytes(bytes)
                && ProcessGameModePacketLoop(mode, input, router, 1).packetsDispatched == 1,
            "01D3 sound frame did not dispatch through the production packet loop");
    };
    constexpr u32 firstAid = 0xf1234567;
    constexpr u32 secondAid = firstAid + 1;
    constexpr u32 lastAid = secondAid + 1;
    std::string name(24, 'x');
    name[0] = '\xB8';
    name[1] = '\xCD';
    const auto selected = frame(name, 1, 0, firstAid);
    Require(input.QueueBytes({selected.begin(), selected.end() - 1})
            && ProcessGameModePacketLoop(mode, input, router, 1).packetsDispatched == 0
            && mode.m_playWaveList.empty(), "01D3 queued a loop from a partial sound frame");
    dispatch({selected.back()});
    Require(mode.m_playWaveList.size() == 1 && mode.m_playWaveList.front().wavName == name
            && mode.m_playWaveList.front().nAID == firstAid && mode.m_playWaveList.front().term == 0,
        "01D3 did not preserve all 24 bounded filename bytes, the full AID, or the selected zero term");
    auto& selectedLoop = mode.m_playWaveList.front();
    const u32 priorTick = timeGetTime() - 1;
    selectedLoop.endTick = priorTick;
    mode.ProcessPlayWave();
    Require(selectedLoop.endTick != priorTick, "01D3 zero-term loop did not advance on the next update");

    constexpr u32 delay = 60000;
    dispatch(frame(name, 1, delay, secondAid));
    const u32 nonzeroDeadline = mode.m_playWaveList.back().endTick;
    mode.ProcessPlayWave();
    Require(mode.m_playWaveList.back().term == delay && mode.m_playWaveList.back().endTick == nonzeroDeadline,
        "01D3 nonzero-term loop advanced before its wait elapsed");
    dispatch(frame(name, 2, 0, lastAid));
    Require(mode.m_playWaveList.size() == 1 && mode.m_playWaveList.front().nAID == secondAid,
        "01D3 stop did not remove exactly the first matching filename");
    dispatch(frame(name, 2, 0, lastAid));
    dispatch(frame(name, 0, 0, firstAid));
    dispatch(frame(name, 99, 0, firstAid));
    Require(mode.m_playWaveList.empty(), "01D3 stop, one-shot or unknown action unexpectedly queued a wave");

    const std::string padded("ambient.wav\0ignored", 19);
    dispatch(frame(padded, 1, delay, 0));
    Require(mode.m_playWaveList.size() == 1 && mode.m_playWaveList.front().wavName == "ambient.wav",
        "01D3 did not stop at the filename's NUL byte");
    mode.OnExit();
    Require(mode.m_playWaveList.empty(), "map exit retained a server-scheduled sound loop");
    g_isSoundOn = previousSoundOn;
    SkillPacketReplayAccess::SetCurrent(nullptr);
    std::cout << "{\"case_id\":\"server_sound_01d3\",\"outcome\":\"PASS\"}\n";
}
