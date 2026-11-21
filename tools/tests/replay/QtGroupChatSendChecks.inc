#include <QKeyEvent>

void CheckQtGroupChatSend(QGuiApplication& app, QQuickView& view, QtUiState* state, QtUiStateAdapter& adapter)
{
    struct Restore {
        std::list<FRIEND_INFO> party = g_session.GetPartyList();
        u32 guild = g_session.m_guildWindow.id;
        int talk = g_session.m_talkType;
        bool battle = g_session.m_isBattleChat;
        std::string name = g_session.GetPlayerName();
        SOCKET listener = INVALID_SOCKET;
        SOCKET peer = INVALID_SOCKET;
        ~Restore()
        {
            CRagConnection::instance()->Disconnect();
            if (peer != INVALID_SOCKET) closesocket(peer);
            if (listener != INVALID_SOCKET) closesocket(listener);
            CConnection::Cleanup();
            g_windowMgr.RemoveAllWindows();
            g_session.ClearParty();
            for (const auto& member : party) g_session.AddMemberToParty(member);
            g_session.m_guildWindow.id = guild;
            g_session.m_talkType = talk;
            g_session.m_isBattleChat = battle;
            std::snprintf(g_session.m_playerName, sizeof(g_session.m_playerName), "%s", name.c_str());
        }
    } restore;
    Require(CConnection::Startup(), "could not initialize sockets for Qt group chat");
    restore.listener = socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
    Require(restore.listener != INVALID_SOCKET, "could not create group chat listener");
    sockaddr_in address{};
    address.sin_family = AF_INET;
    address.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    Require(bind(restore.listener, reinterpret_cast<const sockaddr*>(&address), sizeof(address)) == 0
        && listen(restore.listener, 1) == 0, "could not bind group chat listener");
    int addressLength = sizeof(address);
    Require(getsockname(restore.listener, reinterpret_cast<sockaddr*>(&address), &addressLength) == 0
        && CRagConnection::instance()->Connect("127.0.0.1", ntohs(address.sin_port)), "could not open group chat connection");
    restore.peer = accept(restore.listener, nullptr, nullptr);
    Require(restore.peer != INVALID_SOCKET, "could not accept group chat connection");

    g_windowMgr.RemoveAllWindows();
    g_windowMgr.EnsureChatWindowVisible();
    UINewChatWnd* const chat = g_windowMgr.m_chatWnd;
    Require(chat, "could not create common chat editor");
    chat->SetState(7);
    g_session.ClearParty();
    FRIEND_INFO member{};
    member.AID = 99;
    member.isValid = true;
    member.characterName = "Peer";
    g_session.AddMemberToParty(member);
    g_session.m_guildWindow.id = 42;
    g_session.m_talkType = 2;
    g_session.m_isBattleChat = true;
    std::snprintf(g_session.m_playerName, sizeof(g_session.m_playerName), "%s", "QtGroup");

    const auto sendKey = [&](int key, const QString& text = {}) {
        QKeyEvent event(QEvent::KeyPress, key, Qt::NoModifier, text);
        QCoreApplication::sendEvent(&view, &event);
    };
    const auto submit = [&](const QString& input) {
        state->focusChat(UINewChatWnd::InputField_Message);
        adapter.syncChat();
        Frames(app, view);
        auto* editor = Find(view.rootObject(), "chatMessageEditor");
        Require(editor, "QML message editor missing");
        editor->forceActiveFocus();
        const size_t receipts = g_windowMgr.GetChatEvents().size();
        for (const auto character : input) sendKey(character.toUpper().unicode(), QString(character));
        Require(chat->GetInputText() == input.toUtf8().toStdString(), "QML edits did not reach the common chat controller");
        sendKey(Qt::Key_Return);
        Require(chat->GetInputText().empty() && !chat->GetInputHistory().empty()
            && chat->GetInputHistory().front() == input.toUtf8().toStdString()
            && g_windowMgr.GetChatEvents().size() == receipts,
            "QML Enter did not clear and record the draft without optimistic echo");
    };
    const auto readable = [&](long timeoutMicros) {
        fd_set readers;
        FD_ZERO(&readers);
        FD_SET(restore.peer, &readers);
        timeval timeout{timeoutMicros / 1000000, timeoutMicros % 1000000};
        return select(0, &readers, nullptr, nullptr, &timeout);
    };
    const auto requireFrame = [&](u8 opcodeLow, const std::string& text) {
        const auto length = text.size() + 5;
        std::vector<u8> expected{opcodeLow, 1, static_cast<u8>(length), static_cast<u8>(length >> 8)};
        expected.insert(expected.end(), text.begin(), text.end());
        expected.push_back(0);
        std::vector<u8> actual(length);
        for (size_t offset = 0; offset < actual.size();) {
            Require(readable(2000000) == 1, "Qt group chat frame did not reach the socket");
            const int count = recv(restore.peer, reinterpret_cast<char*>(actual.data() + offset),
                static_cast<int>(actual.size() - offset), 0);
            Require(count > 0, "Qt group chat socket closed before sending its frame");
            offset += count;
        }
        Require(actual == expected, "Qt group chat emitted a different opcode or payload");
    };
    submit("%party patrol");
    requireFrame(0x08, "QtGroup : party patrol");
    submit("$guild ready");
    requireFrame(0x7e, "QtGroup : guild ready");

    g_session.ClearParty();
    g_session.m_guildWindow.id = 0;
    submit("%private party");
    submit("$private guild");
    submit("%");
    g_session.m_isBattleChat = false;
    g_session.m_talkType = 1;
    submit("party mode without membership");
    g_session.m_talkType = 2;
    submit("guild mode without membership");
    Require(readable(40000) == 0, "unavailable group chat leaked to another channel");
    g_session.AddMemberToParty(member);
    CRagConnection::instance()->Disconnect();
    submit("%disconnected party");
}
