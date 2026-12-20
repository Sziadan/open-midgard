#include "core/SettingsIni.h"
#include <QKeyEvent>
#include <QTemporaryDir>
#include <fstream>

void CheckQtGroupChatSend(QGuiApplication& app, QQuickView& view, QtUiState* state, CGameMode& mode,
    QtUiStateAdapter& adapter)
{
    struct Restore {
        CGameMode& mode;
        int whisperSetting = mode.m_isWaitingWhisperSetting;
        std::string refuseName = mode.m_refuseWhisperName;
        std::list<FRIEND_INFO> party = g_session.GetPartyList();
        u32 accountId = g_session.m_aid;
        u32 guild = g_session.m_localGuild.guildId;
        int talk = g_session.m_talkType;
        bool battle = g_session.m_isBattleChat;
        std::array<bool, 13> battleFilters = g_session.m_battleMsgOnOffSet;
        int normalMute = g_session.m_isNoTalkMsg;
        int guildMute = g_session.m_isNoTalkMsg2;
        bool saveChat = g_session.m_isSaveChat;
        std::string name = g_session.GetPlayerName();
        SOCKET listener = INVALID_SOCKET;
        SOCKET peer = INVALID_SOCKET;
        ~Restore()
        {
            mode.m_isWaitingWhisperSetting = whisperSetting;
            mode.m_refuseWhisperName = std::move(refuseName);
            CRagConnection::instance()->Disconnect();
            if (peer != INVALID_SOCKET) CloseReplaySocket(peer);
            if (listener != INVALID_SOCKET) CloseReplaySocket(listener);
            CConnection::Cleanup();
            g_windowMgr.RemoveAllWindows();
            g_session.ClearParty();
            for (const auto& member : party) g_session.AddMemberToParty(member);
            g_session.m_aid = accountId;
            g_session.m_localGuild.guildId = guild;
            g_session.m_talkType = talk;
            g_session.m_isBattleChat = battle;
            g_session.m_battleMsgOnOffSet = battleFilters;
            g_session.m_isNoTalkMsg = normalMute;
            g_session.m_isNoTalkMsg2 = guildMute;
            g_session.m_isSaveChat = saveChat;
            std::snprintf(g_session.m_playerName, sizeof(g_session.m_playerName), "%s", name.c_str());
        }
    } restore{mode};
    Require(CConnection::Startup(), "could not initialize sockets for Qt group chat");
    restore.listener = socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
    Require(restore.listener != INVALID_SOCKET, "could not create group chat listener");
    sockaddr_in address{};
    address.sin_family = AF_INET;
    address.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    Require(bind(restore.listener, reinterpret_cast<const sockaddr*>(&address), sizeof(address)) == 0
        && listen(restore.listener, 1) == 0, "could not bind group chat listener");
    ReplaySocketLength addressLength = sizeof(address);
    Require(getsockname(restore.listener, reinterpret_cast<sockaddr*>(&address), &addressLength) == 0
        && CRagConnection::instance()->Connect("127.0.0.1", ntohs(address.sin_port)), "could not open group chat connection");
    restore.peer = accept(restore.listener, nullptr, nullptr);
    Require(restore.peer != INVALID_SOCKET, "could not accept group chat connection");

    g_windowMgr.RemoveAllWindows();
    g_windowMgr.EnsureChatWindowVisible();
    UINewChatWnd* const chat = g_windowMgr.m_chatWnd;
    Require(chat, "could not create common chat editor");
    chat->SetState(7);
    g_session.m_aid = 77;
    g_session.ClearParty();
    FRIEND_INFO member{};
    member.AID = 99;
    member.isValid = true;
    member.characterName = "Peer";
    g_session.AddMemberToParty(member);
    g_session.m_localGuild.guildId = 42;
    g_session.m_talkType = 2;
    g_session.m_isBattleChat = true;
    std::snprintf(g_session.m_playerName, sizeof(g_session.m_playerName), "%s", "QtGroup");

    const auto sendKey = [&](int key, const QString& text = {}) {
        QKeyEvent event(QEvent::KeyPress, key, Qt::NoModifier, text);
        QCoreApplication::sendEvent(&view, &event);
    };
    const auto enter = [&](const QString& input) {
        state->focusChat(UINewChatWnd::InputField_Message);
        adapter.syncChat();
        Frames(app, view);
        auto* editor = Find(view.rootObject(), "chatMessageEditor");
        Require(editor, "QML message editor missing");
        editor->forceActiveFocus();
        for (const auto character : input) sendKey(character.toUpper().unicode(), QString(character));
        Require(chat->GetInputText() == input.toUtf8().toStdString(), "QML edits did not reach the common chat controller");
        sendKey(Qt::Key_Return);
        Require(chat->GetInputText().empty() && !chat->GetInputHistory().empty()
            && chat->GetInputHistory().front() == input.toUtf8().toStdString(),
            "QML Enter did not clear and record the draft");
    };
    const auto submit = [&](const QString& input) {
        const size_t receipts = g_windowMgr.GetChatEvents().size();
        enter(input);
        Require(g_windowMgr.GetChatEvents().size() == receipts, "group send added an optimistic chat receipt");
    };
    const auto readable = [&](long timeoutMicros) {
        fd_set readers;
        FD_ZERO(&readers);
        FD_SET(restore.peer, &readers);
        timeval timeout{timeoutMicros / 1000000, timeoutMicros % 1000000};
        return select(int(restore.peer) + 1, &readers, nullptr, nullptr, &timeout);
    };
    const auto requirePacket = [&](const std::vector<u8>& expected) {
        std::vector<u8> actual(expected.size());
        for (size_t offset = 0; offset < actual.size();) {
            Require(readable(2000000) == 1, "Qt group chat frame did not reach the socket");
            const int count = recv(restore.peer, reinterpret_cast<char*>(actual.data() + offset),
                static_cast<int>(actual.size() - offset), 0);
            Require(count > 0, "Qt group chat socket closed before sending its frame");
            offset += count;
        }
        Require(actual == expected, "Qt group chat emitted a different opcode or payload");
    };
    const auto requireFrame = [&](u8 opcodeLow, const std::string& text) {
        const auto length = text.size() + 5;
        std::vector<u8> expected{opcodeLow, 1, static_cast<u8>(length), static_cast<u8>(length >> 8)};
        expected.insert(expected.end(), text.begin(), text.end());
        expected.push_back(0);
        requirePacket(expected);
    };
    submit("%party patrol");
    requireFrame(0x08, "QtGroup : party patrol");
    submit("$guild ready");
    requireFrame(0x7e, "QtGroup : guild ready");

    const auto click = [](int x, int y) {
        WindowProc(g_hMainWnd, WM_LBUTTONDOWN, MK_LBUTTON, MAKELPARAM(x, y));
        WindowProc(g_hMainWnd, WM_LBUTTONUP, 0, MAKELPARAM(x, y));
    };
    const auto tab = chat->GetLayoutDisplay().tabs[1];
    click(chat->m_x + (tab.left + tab.right) / 2, chat->m_y + (tab.top + tab.bottom) / 2);
    Require(chat->GetSourceTab() == 1, "could not select BT through the shared chat input");
    auto* options = g_windowMgr.MakeWindow(UIWindowMgr::WID_BATTLEMSGOPTION);
    Require(options, "could not open the source history filters");
    g_session.m_battleMsgOnOffSet.fill(false);
    g_session.m_isNoTalkMsg = 0;
    g_session.m_isNoTalkMsg2 = 0;
    g_session.m_isSaveChat = false;
    const auto toggle = [&](int row) { click(options->m_x + 50, options->m_y + 17 + 20 * row); };
    const auto receivePacket = [&](const std::vector<u8>& frame) {
        Require(send(restore.peer, reinterpret_cast<const char*>(frame.data()), static_cast<int>(frame.size()), 0)
            == static_cast<int>(frame.size()), "mock map did not send its chat frame");
        auto& connection = *CRagConnection::instance();
        auto& router = GetProductionGameModePacketRouter();
        const auto started = GetTickCount();
        do {
            const auto result = ProcessGameModePacketLoop(mode, connection, router, 1);
            if (result.packetsDispatched == 1) return;
            Sleep(1);
        } while (GetTickCount() - started < 2000 && connection.IsOpen());
        Require(false, "production map router did not dispatch the chat frame");
    };
    const auto receive = [&](u16 opcode, const std::string& text) {
        const size_t header = opcode == 0x0109 ? 8 : opcode == 0x02dc ? 32 : 4;
        std::vector<u8> frame(header + text.size() + 1);
        frame[0] = static_cast<u8>(opcode);
        frame[1] = static_cast<u8>(opcode >> 8);
        frame[2] = static_cast<u8>(frame.size());
        frame[3] = static_cast<u8>(frame.size() >> 8);
        if (header >= 8) {
            for (int i = 0; i < 4; ++i) frame[4 + i] = static_cast<u8>(g_session.m_aid >> (8 * i));
        }
        if (opcode == 0x02dc) {
            const std::string sender = g_session.GetPlayerName();
            std::copy(sender.begin(), sender.end(), frame.begin() + 8);
        }
        std::copy(text.begin(), text.end(), frame.begin() + header);
        receivePacket(frame);
    };
    const auto requireBattleRows = [&](const QStringList& expected) {
        adapter.syncChat();
        QStringList rows;
        for (const auto& line : state->chatWindowLines()) rows.push_back(line.toMap().value("text").toString());
        Require(rows == expected, "Qt BT projection did not match the selected group filters");
    };
    toggle(2);
    Require(g_session.m_battleMsgOnOffSet[2] && !g_session.m_battleMsgOnOffSet[3], "Party filter did not toggle alone");
    receive(0x0109, "QtGroup : party patrol");
    receive(0x017f, "QtGroup : guild ready");
    requireBattleRows({"QtGroup : party patrol"});
    toggle(2);
    toggle(3);
    Require(!g_session.m_battleMsgOnOffSet[2] && g_session.m_battleMsgOnOffSet[3], "Guild filter did not toggle alone");
    receive(0x0109, "Peer : party hidden");
    receive(0x017f, "Mate : guild only");
    requireBattleRows({"QtGroup : party patrol", "Mate : guild only"});
    toggle(2);
    receive(0x0109, "Peer : party combined");
    receive(0x017f, "Mate : guild combined");
    requireBattleRows({"QtGroup : party patrol", "Mate : guild only", "Peer : party combined", "Mate : guild combined"});
    g_windowMgr.DeleteWindow(options);

    QTemporaryDir exportDirectory;
    Require(exportDirectory.isValid(), "could not isolate group chat export");
    {
        const auto previous = std::getenv("OPEN_MIDGARD_DATA_DIR");
        struct RestoreSettingsRoot {
            std::string previous;
            ~RestoreSettingsRoot() { SetReplayEnvironment("OPEN_MIDGARD_DATA_DIR", previous.c_str()); }
        } settingsRoot{previous ? previous : ""};
        Require(SetReplayEnvironment("OPEN_MIDGARD_DATA_DIR", exportDirectory.path().toStdString().c_str()) == 0,
            "could not set group export directory");
        enter("/savechat");
        const auto base = GetOpenMidgardIniPath().parent_path();
        const auto bytes = [](const std::filesystem::path& file) {
            std::ifstream input(file, std::ios::binary);
            return std::string(std::istreambuf_iterator<char>(input), {});
        };
        Require(bytes(base / "Chat" / "Chat.txt") == "QtGroup : party patrol\r\nQtGroup : guild ready\r\n"
            "Peer : party hidden\r\nMate : guild only\r\nPeer : party combined\r\nMate : guild combined\r\n"
            && bytes(base / "Chat_BM" / "Chat_BM.txt") == "QtGroup : party patrol\r\nMate : guild only\r\n"
            "Peer : party combined\r\nMate : guild combined\r\n",
            "Qt /savechat did not copy the complete ST and filtered BT histories in order");
        Require(readable(40000) == 0, "Qt /savechat emitted a map packet");
    }

    // The selected server may return a team receipt for the guild opcode.
    submit("$team relay");
    requireFrame(0x7e, "QtGroup : team relay");
    const auto normalRows = chat->GetSourceHistory(false).size();
    receive(0x02dc, "QtGroup : team relay");
    Require(chat->GetSourceHistory(false).size() == normalRows + 1
        && chat->GetSourceHistory(false).back().text == "QtGroup : team relay"
        && g_windowMgr.GetChatEvents().back().source.type == ro::chat::NoticeType::Chat,
        "team receipt did not use the battlefield notice route");
    requireBattleRows({"QtGroup : party patrol", "Mate : guild only", "Peer : party combined", "Mate : guild combined"});

    g_session.ClearParty();
    g_session.m_localGuild.guildId = 0;
    submit("%private party");
    submit("$private guild");
    submit("%");
    g_session.m_isBattleChat = false;
    g_session.m_talkType = 1;
    submit("party mode without membership");
    g_session.m_talkType = 2;
    submit("guild mode without membership");
    Require(readable(40000) == 0, "unavailable group chat leaked to another channel");
    {
        QTemporaryDir messages;
        Require(messages.isValid(), "could not isolate ignore notice resources");
        struct RestoreResources {
            std::filesystem::path cwd = std::filesystem::current_path();
            int readFolderFirst = g_readFolderFirst;
            ~RestoreResources() { std::filesystem::current_path(cwd); g_readFolderFirst = readFolderFirst; }
        } resources;
        std::ofstream table(std::filesystem::path(messages.path().toStdString()) / "msgstringtable.txt", std::ios::binary);
        for (int index = 0; index <= 193; ++index) {
            const char* label = index == 58 ? "All whispers refused" : index == 63 ? "Ignored characters"
                : index == 193 ? " is ignored" : "";
            table << label << "#\r\n";
        }
        table.close();
        Require(table.good(), "could not write ignore notice resources");
        std::filesystem::current_path(messages.path().toStdString());
        g_readFolderFirst = 1;
        g_session.m_talkType = 0;
        chat->SelectSourceTab(0);
        const auto requireNotice = [&](const QString& text, QColor color) {
            adapter.syncChat();
            Frames(app, view);
            const auto rows = state->chatWindowLines();
            for (int index = 0; index < rows.size(); ++index) {
                if (rows[index].toMap().value("text").toString() != text) continue;
                const auto* row = Find(view.rootObject(), QString("sourceChatRow%1").arg(index));
                Require(row && row->isVisible() && row->property("text").toString() == text
                    && row->property("color").value<QColor>() == color,
                    "Qt rendered the ignore notice with the wrong text, color, or visibility");
                return;
            }
            Require(false, "ignore notice was missing from the native chat projection");
        };
        submit("/ex Peer");
        std::vector<u8> ignore(27, 0);
        ignore[0] = 0xcf;
        std::copy_n("Peer", 4, ignore.begin() + 2);
        requirePacket(ignore);
        Require(mode.m_isWaitingWhisperSetting && mode.m_refuseWhisperName == "Peer",
            "Qt named ignore did not stage its reply state");
        submit("/ex");
        requirePacket({0xd3, 0});
        chat->SetShow(0);
        std::vector<u8> list(28, 0);
        list[0] = 0xd4;
        list[2] = 28;
        std::copy_n("ExistingPeer", 12, list.begin() + 4);
        receivePacket(list);
        Require(mode.m_isWaitingWhisperSetting && chat->m_show, "ignore list settled the pending setting or left chat hidden");
        requireNotice("Ignored characters", QColor("#00ffff"));
        requireNotice("ExistingPeer", QColor("#00ffff"));
        receivePacket({0xd1, 0, 0, 0});
        Require(!mode.m_isWaitingWhisperSetting, "named ignore reply did not settle the pending setting");
        requireNotice("Peer is ignored", QColor("#ffff00"));
        submit("/exall");
        requirePacket({0xd0, 0, 0});
        receivePacket({0xd2, 0, 0, 0});
        Require(!mode.m_isWaitingWhisperSetting, "global ignore reply did not settle the pending setting");
        requireNotice("All whispers refused", QColor("#ffff00"));
    }
    g_session.AddMemberToParty(member);
    CRagConnection::instance()->Disconnect();
    submit("%disconnected party");
}
