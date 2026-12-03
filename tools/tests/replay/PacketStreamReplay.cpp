#include "Connection.h"
#include "GronPacket.h"
#include "MapSendProfile.h"
#include "Packet.h"
#include "companion_ai/CompanionAiController.h"
#include "core/ClientInfoLocale.h"
#include "core/File.h"
#include "core/Globals.h"
#include "core/SettingsIni.h"
#include "core/SourceTextCodec.h"
#include "core/UiMessageStrings.h"
#include "core/Timer.h"
#include "gamemode/ActionRequestSender.h"
#include "gamemode/Commerce.h"
#include "gamemode/GameMode.h"
#include "gamemode/GameModePacket.h"
#include "gamemode/ItemSnapshot.h"
#include "gamemode/LoginMode.h"
#include "ui/UISelectServerWnd.h"
#include "ui/UIWaitWnd.h"
#include "gamemode/Mode.h"
#include "item/Item.h"
#include "pathfinder/PathFinder.h"
#include "res/Texture.h"
#include "render/DC.h"
#include "gamemode/View.h"
#include "render/Renderer.h"
#include "session/Session.h"
#include "skill/Skill.h"
#include "qtui/QtUiStateAdapter.h"
#if RO_ENABLE_QT6_UI
#include "qtui/QtUiState.h"
#include "qtui/GuildEmblemUpload.h"
#include "world/Gr2Monster.h"
#include "ui/UITransBalloonText.h"
#include <functional>
#endif
#include "ui/UIChooseWnd.h"
#include "ui/UILoginWnd.h"
#include "ui/UISelectCharWnd.h"
#include "ui/UIMakeCharWnd.h"
#include "ui/UIPlayerContextMenuWnd.h"
#include "ui/UIProhibitionHistoryWnd.h"
#include "ui/UIPartyOptionWnd.h"
#include "ui/UIQuestWnd.h"
#include "ui/UIJoinPartyAcceptWnd.h"
#include "ui/UIGroundSkillTextWnd.h"
#include "core/MannerFilter.h"
#include "ui/UIChooseSellBuyWnd.h"
#include "ui/UINpcInputWnd.h"
#include "ui/UINpcMenuWnd.h"
#include "ui/UISayDialogWnd.h"
#include "ui/UIItemShopWnd.h"
#include "ui/UIItemCompositionWnd.h"
#include "ui/UIItemIdentifyWnd.h"
#include "ui/UIItemInfoWnd.h"
#include "ui/UIItemPurchaseWnd.h"
#include "ui/UIItemSellWnd.h"
#include "ui/UIStorageWnd.h"
#include "ui/UIWindowMgr.h"
#include "ui/UIRechargeGage.h"
#include "ui/UIShortCutWnd.h"
#include "ui/UICompanionStatusWnd.h"
#include "ui/UIPetInfoWnd.h"
#include "ui/UIEquipWnd.h"
#include "ui/UIMessengerGroupWnd.h"
#include "ui/UICompanionSkillListWnd.h"
#include "ui/UIChatRoomSettingsWnd.h"
#include "ui/UIFriendOptionWnd.h"
#include "ui/UINewChatWnd.h"
#include "ui/UIGuildWnd.h"
#include "ui/UISourceCombo.h"
#include "ui/UIMinimapWnd.h"
#include "ui/UIStatusWnd.h"
#include "ui/UISkillSelectWnd.h"
#include "ui/UIMonsterInfoWnd.h"
#include "world/GameActor.h"
#include "world/RagEffect.h"
#include "world/World.h"
#include <algorithm>
#include <array>
#include <cerrno>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <iterator>
#include <limits>
#include <type_traits>
#include <sstream>
#if !RO_PLATFORM_WINDOWS
#include <sys/ioctl.h>
#include <unistd.h>
#endif
#include <stdexcept>
#include <string>
#include <thread>
#include <vector>
#if RO_ENABLE_QT6_UI
#include "render3d/RenderBackend.h"
#include <QGuiApplication>
#include <QDir>
#include <QTemporaryDir>
#include <QVariant>
#endif
#if !RO_PLATFORM_WINDOWS
#include <fcntl.h>
#endif

struct GroundItemReplayAccess {
    static void Update(CGameMode& mode) { mode.UpdateGroundItems(); }
};

struct SkillPacketReplayAccess {
    static CMode* Current() { return g_modeMgr.m_curMode; }
    static int CurrentType() { return g_modeMgr.m_curModeType; }
    static int NextType() { return g_modeMgr.m_nextModeType; }
    static void SetCurrent(CGameMode* mode) {
        g_modeMgr.m_curMode=mode;
        g_modeMgr.m_curModeType=mode?1:0;
    }
    static void Restore(CMode* mode,int type) {
        g_modeMgr.m_curMode=mode;
        g_modeMgr.m_curModeType=type;
    }
};

struct PacketStreamReplayAccess {
    static SOCKET Native(const CRagConnection& connection) { return connection.m_socket; }
    static int BufferedBytes(const CRagConnection& connection) { return connection.m_recvQueue.GetSize(); }
};

struct LoginModeReplayAccess : CLoginMode {
    using DeleteChoice = CharacterDeleteChoice;
    bool confirmDelete = false;
    DeleteChoice deleteChoice = DeleteChoice::Immediate;
    std::string deleteKey;
    DeleteChoice ChooseCharacterDeletion(const CHARACTER_INFO&, std::string& deletionKey) override {
        deletionKey = deleteKey;
        return deleteChoice;
    }
    bool ConfirmCharacterDeletion(const CHARACTER_INFO&) override { return confirmDelete; }
    std::string requestedRename;
    std::string confirmedRename;
    bool confirmRename = false;
    std::string PromptCharacterRename() override { return requestedRename; }
    bool ConfirmCharacterRename(const std::string& name) override {
        confirmedRename = name;
        return confirmRename;
    }
    void EnterCharacterSelectionForReplay() {
        m_subMode = LoginSubMode_CharSelect;
        m_nextSubMode = -1;
        m_isConnected = 1;
    }
    void AwaitCharacterListForReplay() {
        m_subMode = LoginSubMode_ConnectChar;
        m_isConnected = 1;
    }
    void EnterPendingSubModeForReplay() {
        m_subMode = m_nextSubMode;
        m_nextSubMode = -1;
        OnChangeState(m_subMode);
    }
    int NextSubMode() const { return m_nextSubMode; }
    bool HasCharacterBlock(u32 gid) const { return m_characterBlocks.count(gid) != 0; }
    void AdvanceCharacterRequestTimeout(u32 elapsed) {
        UpdateCharacterRequestTimeout(m_characterRequestSentAt + elapsed);
    }
    void AdvanceAccountLoginTimeout(u32 elapsed) {
        UpdateAccountLoginTimeout(m_accountLoginSentAt.value() + elapsed);
    }
    bool WaitingForAccountLoginReply() const {
        return m_accountLoginSentAt.has_value() && !m_waitingForPasswordHash && m_syncRequestTime == 0;
    }
    void AdvanceCharacterListTimeout(u32 elapsed) {
        UpdateCharacterListTimeout(m_characterListRequestedAt.value() + elapsed);
    }
    bool WaitingForCharacterList() const { return m_characterListRequestedAt.has_value(); }
    void AdvanceZoneEntryTimeout(u32 elapsed) {
        UpdateZoneEntryTimeout(*m_zoneEntrySentAt + elapsed);
    }
    bool WaitingForZoneEntry() const { return m_zoneEntrySentAt.has_value(); }
    void ConnectToZoneForReplay(u16 port) {
        std::strcpy(m_zoneAddr, "127.0.0.1");
        m_zonePort = port;
        m_nextSubMode = LoginSubMode_ZoneConnect;
        EnterPendingSubModeForReplay();
    }
    void ExpectCreationReplyForReplay(int slot) {
        m_characterRequest = CharacterRequest::Create;
        m_selectedCharSlot = slot;
    }
    static void SeedCharServerForConnect(LoginModeReplayAccess& mode, u32 ip, s16 port) {
        mode.m_numServer = 1;
        mode.m_serverSelected = 0;
        std::memset(mode.m_serverInfo, 0, sizeof(mode.m_serverInfo));
        mode.m_serverInfo[0].ip = ip;
        mode.m_serverInfo[0].port = port;
    }
    static void PrepareHandshakeOnly(LoginModeReplayAccess& mode) {
        mode.m_syncRequestTime = 123;
        mode.m_waitingForPasswordHash = true;
        mode.m_accountLoginSentAt = 123;
    }
    static bool HandshakeCleared(const LoginModeReplayAccess& mode) {
        return mode.m_syncRequestTime == 0 && !mode.m_waitingForPasswordHash
            && !mode.m_accountLoginSentAt;
    }
    void TickCharacterKeepalive(u32 now) { UpdateCharacterKeepalive(now); }
    std::optional<u32> CharacterKeepaliveTick() const { return m_characterKeepaliveTick; }
    void SetCharacterKeepaliveTick(u32 now) { m_characterKeepaliveTick = now; }
    void SetLoginPhaseForReplay(int phase) { m_subMode = phase; }
    static void SendHashRequest(LoginModeReplayAccess& mode) {
        mode.SendPasswordHashRequest();
    }
    static void RunAccountAuthentication(LoginModeReplayAccess& mode) {
        mode.m_isConnected = 1;
        mode.BeginAccountAuthentication();
    }
    static void RunPlainAccountLogin(LoginModeReplayAccess& mode) {
        mode.CLoginMode::SendPlainAccountLogin();
    }
    static void RunAckHash(LoginModeReplayAccess& mode, const std::vector<u8>& packet) {
        mode.OnAckHash(packet);
    }
    void AdvanceAccountHashTimeout(u32 elapsed) {
        m_subMode = LoginSubMode_ConnectAccount;
        UpdateAccountHashTimeout(m_syncRequestTime + elapsed);
    }
    static std::string FormatRefusal(const std::vector<u8>& packet) {
        return FormatLoginRefusalMessage(packet);
    }
    static void RunRefusal(LoginModeReplayAccess& mode, const std::vector<u8>& packet) {
        mode.OnRefuseLogin(packet);
    }
    static void RunCharRefusal(LoginModeReplayAccess& mode, const std::vector<u8>& packet) {
        mode.OnRefuseChar(packet);
    }
    static bool IsConnected(const LoginModeReplayAccess& mode) {
        return mode.m_isConnected != 0;
    }
    static void RunNotifyZonesvr(LoginModeReplayAccess& mode, const std::vector<u8>& packet) {
        mode.OnNotifyZonesvr(packet);
    }
    static bool ZoneEndpointMatches(const LoginModeReplayAccess& mode, u16 port) {
        return std::string(mode.m_zoneAddr) == "127.0.0.1" && mode.m_zonePort == port;
    }
    static void RunAcceptLogin(LoginModeReplayAccess& mode, const std::vector<u8>& packet) {
        mode.OnAcceptLogin(packet);
    }
    static void RunAcceptChar(LoginModeReplayAccess& mode, const std::vector<u8>& packet) {
        mode.OnAcceptChar(packet);
    }
    static void RunAcceptMakeChar(LoginModeReplayAccess& mode, const std::vector<u8>& packet) {
        mode.OnAcceptMakeChar(packet);
    }
    static void SeedCharacterForSelection(LoginModeReplayAccess& mode, u8 slot) {
        mode.m_numChar = 1;
        std::memset(&mode.m_charInfo[0], 0, sizeof(mode.m_charInfo[0]));
        mode.m_charInfo[0].CharNum = slot;
        mode.m_charInfo[0].GID = 0x12345678u;
        std::memcpy(mode.m_charInfo[0].name, "RuneA", 5);
    }
    static void RunMakeCharRefusal(LoginModeReplayAccess& mode, const std::vector<u8>& packet) {
        mode.OnRefuseMakeChar(packet);
    }
    static bool AcceptedCharacterFieldsMatch(const LoginModeReplayAccess& mode) {
        const CHARACTER_INFO* const characters = mode.GetCharInfo();
        return mode.GetCharCount() == 1 && characters != nullptr
            && characters[0].GID == 0x12345678u
            && std::string(reinterpret_cast<const char*>(characters[0].name)) == "RuneA"
            && characters[0].job == 7
            && characters[0].headpalette == 18
            && characters[0].CharNum == 7
            && characters[0].haircolor == 18
            && characters[0].bIsChangedCharName == 1;
    }
    static bool AcceptedCharacterListFieldsMatch(const LoginModeReplayAccess& mode, size_t expectedCount) {
        const CHARACTER_INFO* const characters = mode.GetCharInfo();
        return mode.GetCharCount() == expectedCount && characters != nullptr
            && characters[0].GID == 0x12345678u
            && std::string(reinterpret_cast<const char*>(characters[0].name)) == "RuneA"
            && characters[0].job == 7 && characters[0].headpalette == 18
            && characters[0].CharNum == 7 && characters[0].haircolor == 18
            && characters[0].bIsChangedCharName == 1
            && characters[1].GID == 0x87654321u
            && std::string(reinterpret_cast<const char*>(characters[1].name)) == "RuneB"
            && characters[1].job == 8 && characters[1].headpalette == 9
            && characters[1].CharNum == 3 && characters[1].haircolor == 7
            && characters[1].bIsChangedCharName == 1;
    }
    static bool FirstCharacterSelected(const LoginModeReplayAccess& mode) {
        return mode.m_selectedCharIndex == 0;
    }
    static bool AcceptLoginFieldsMatch(const LoginModeReplayAccess& mode) {
        if (mode.m_numServer != 2 || mode.m_serverSelected != -1
            || mode.m_serverInfo[0].ip != 0x0a01a8c0u
            || static_cast<u16>(mode.m_serverInfo[0].port) != 6121u
            || std::string(reinterpret_cast<const char*>(mode.m_serverInfo[0].name)) != "char-main"
            || mode.m_serverInfo[0].usercount != 3
            || mode.m_serverInfo[0].state != 0x1234
            || mode.m_serverInfo[0].property != 2
            || mode.m_serverInfo[1].ip != 0x077100cbu
            || static_cast<u16>(mode.m_serverInfo[1].port) != 6122u
            || std::string(reinterpret_cast<const char*>(mode.m_serverInfo[1].name)) != "char-backup"
            || mode.m_serverInfo[1].usercount != 9
            || mode.m_serverInfo[1].state != 0x5678
            || mode.m_serverInfo[1].property != 1) {
            return false;
        }
        return true;
    }
    static bool MalformedAcceptLoginClearedList(const LoginModeReplayAccess& mode) {
        return mode.m_numServer == 0 && mode.m_serverSelected == -1;
    }
    static std::string FormatDisconnect(const std::vector<u8>& packet) {
        return FormatLoginDisconnectMessage(packet);
    }
    static void RunDisconnect(LoginModeReplayAccess& mode, const std::vector<u8>& packet) {
        mode.OnDisconnectMsg(packet);
    }
    static void PrepareDisconnectState(LoginModeReplayAccess& mode) {
        mode.m_syncRequestTime = 123;
        mode.m_waitingForPasswordHash = true;
        mode.m_accountLoginSentAt = 123;
        mode.m_isConnected = 1;
    }
    static bool DisconnectStateCleared(const LoginModeReplayAccess& mode) {
        return mode.m_syncRequestTime == 0 && !mode.m_waitingForPasswordHash
            && !mode.m_accountLoginSentAt && mode.m_isConnected == 0;
    }
    static void AdoptDeferredStatus(LoginModeReplayAccess& mode, const char* status) {
        SetPendingLoginStatus(status);
        AdoptPendingLoginStatus(mode.m_deferredLoginStatus);
    }
    static const std::string& DeferredStatus(const LoginModeReplayAccess& mode) {
        return mode.m_deferredLoginStatus;
    }
    static void SetStatus(LoginModeReplayAccess& mode, const char* status) {
        mode.SetLoginStatus(status);
    }
    static std::string ConsumeStableStatus(LoginModeReplayAccess& mode, const char* normalStatus) {
        return ConsumeDeferredLoginStatus(mode.m_deferredLoginStatus,normalStatus);
    }
    static void SetConnected(LoginModeReplayAccess& mode, bool connected) {
        mode.m_isConnected=connected?1:0;
    }
    static void RunPollNetwork(LoginModeReplayAccess& mode) {
        mode.PollNetwork();
    }
};

bool ReplayGr2ReplacementWithPendingLoad(int oldJob, u32 gid, const std::function<void()>& replace);
bool ReplayGr2MonsterAt(const Gr2MonsterState& state,const matrix& view,u32 now,
    vector3d& raw,tlvertex3d& projected,float& attackDuration,bool& resumedIdle);

namespace {
using Clock=std::chrono::steady_clock;
constexpr auto kTimeout=std::chrono::seconds(2);
constexpr const char* kFixedFixture="PK03.02-map-006c-synthetic";
constexpr const char* kFixedSha="a8649967f8ca13630d18e21c07eaad14b309a54534f1cd9f633b692c3b2f341f";
constexpr const char* kVariableFixture="PK03.02-variable-0069-synthetic";
constexpr const char* kVariableSha="d5eb153194bad9d1ab1c303bb77da191fedc51db5728e646153b92cf302df42b";
int g_decodeCount=0;int g_recvInvocations=0;std::string g_currentCase="startup";std::string g_currentStage="setup";std::string g_currentFixture="unknown";std::string g_currentProductionEntry="unknown";
void SetCase(const std::string& name,const char* stage="generic_transport",const char* fixture="unknown",const char* productionEntry="unknown"){g_currentCase=name;g_currentStage=stage;g_currentFixture=fixture;g_currentProductionEntry=productionEntry;g_recvInvocations=0;}
void Require(bool condition,const std::string& message){if(!condition)throw std::runtime_error(message);}
void CloseSocket(SOCKET s){if(s==INVALID_SOCKET)return;
#if RO_PLATFORM_WINDOWS
    closesocket(s);
#else
    close(s);
#endif
}
struct SocketOwner{
    SOCKET value=INVALID_SOCKET;SocketOwner()=default;explicit SocketOwner(SOCKET s):value(s){};~SocketOwner(){CloseSocket(value);}
    SocketOwner(const SocketOwner&)=delete;SocketOwner& operator=(const SocketOwner&)=delete;
    SOCKET release(){SOCKET s=value;value=INVALID_SOCKET;return s;}
};
int SelectSocket(SOCKET s,bool readable,bool writable,std::chrono::milliseconds timeout){
    fd_set r,w;FD_ZERO(&r);FD_ZERO(&w);if(readable)FD_SET(s,&r);if(writable)FD_SET(s,&w);
    timeval tv{};tv.tv_sec=static_cast<long>(timeout.count()/1000);tv.tv_usec=static_cast<long>((timeout.count()%1000)*1000);
#if RO_PLATFORM_WINDOWS
    return select(0,readable?&r:nullptr,writable?&w:nullptr,nullptr,&tv);
#else
    return select(s+1,readable?&r:nullptr,writable?&w:nullptr,nullptr,&tv);
#endif
}
std::vector<u8> ReceiveExactSocket(SOCKET socketValue,size_t count){
    std::vector<u8> bytes;bytes.reserve(count);const auto deadline=Clock::now()+kTimeout;
    while(bytes.size()<count){
        const int ready=SelectSocket(socketValue,true,false,std::chrono::milliseconds(100));
        if(ready<=0){Require(ready==0,"socket select failed while waiting for captured bytes");Require(Clock::now()<deadline,"socket capture timed out");continue;}
        std::array<u8,4096> buffer{};
        const int received=recv(socketValue,reinterpret_cast<char*>(buffer.data()),static_cast<int>(std::min(buffer.size(),count-bytes.size())),0);
        if(received>0){bytes.insert(bytes.end(),buffer.begin(),buffer.begin()+received);continue;}
        Require(false,"socket closed before expected captured bytes arrived");
    }
    return bytes;
}
class TestConnection final:public CRagConnection{
public:SOCKET Native()const{return m_socket;}int BufferedBytes()const{return m_recvQueue.GetSize();}
    bool QueueBytes(const std::vector<u8>& bytes){return m_recvQueue.Push(reinterpret_cast<const char*>(bytes.data()),static_cast<int>(bytes.size()));}
};
bool Receive(TestConnection& c,std::vector<u8>& out){++g_recvInvocations;return c.RecvPacket(out);}
struct LoopbackPeer{
    SocketOwner peer;
    explicit LoopbackPeer(SOCKET accepted) : peer(accepted) { ConfigurePeer(); }
    explicit LoopbackPeer(CRagConnection& connection){
        SocketOwner listener(socket(AF_INET,SOCK_STREAM,IPPROTO_TCP));Require(listener.value!=INVALID_SOCKET,"listener socket failed");
        sockaddr_in addr{};addr.sin_family=AF_INET;addr.sin_addr.s_addr=htonl(INADDR_LOOPBACK);addr.sin_port=0;
        Require(bind(listener.value,reinterpret_cast<sockaddr*>(&addr),sizeof(addr))==0,"loopback bind failed");
        Require(listen(listener.value,1)==0,"loopback listen failed");
#if RO_PLATFORM_WINDOWS
        int addrLen=sizeof(addr);
#else
        socklen_t addrLen=sizeof(addr);
#endif
        Require(getsockname(listener.value,reinterpret_cast<sockaddr*>(&addr),&addrLen)==0,"getsockname failed");
        Require(connection.Connect("127.0.0.1",ntohs(addr.sin_port)),std::string("production Connect failed: ")+connection.GetLastConnectError());
        Require(SelectSocket(listener.value,true,false,std::chrono::duration_cast<std::chrono::milliseconds>(kTimeout))>0,"accept timed out");
        peer.value=accept(listener.value,nullptr,nullptr);
        ConfigurePeer();
    }
    void ConfigurePeer() {
        Require(peer.value!=INVALID_SOCKET,"loopback accept failed");
#if RO_PLATFORM_WINDOWS
        u_long nonblocking=1;Require(ioctlsocket(peer.value,FIONBIO,&nonblocking)==0,"peer nonblocking setup failed");
#else
        int flags=fcntl(peer.value,F_GETFL,0);Require(flags>=0&&fcntl(peer.value,F_SETFL,flags|O_NONBLOCK)==0,"peer nonblocking setup failed");
#endif
    }
    void Send(const std::vector<u8>& bytes){size_t sent=0;auto deadline=Clock::now()+kTimeout;while(sent<bytes.size()){
        if(SelectSocket(peer.value,false,true,std::chrono::milliseconds(100))<=0){Require(Clock::now()<deadline,"loopback send timed out");continue;}
        int n=::send(peer.value,reinterpret_cast<const char*>(bytes.data()+sent),static_cast<int>(bytes.size()-sent),0);if(n>0){sent+=static_cast<size_t>(n);continue;}
#if RO_PLATFORM_WINDOWS
        int err=WSAGetLastError();if(err==WSAEWOULDBLOCK)continue;
#else
        if(errno==EWOULDBLOCK||errno==EAGAIN)continue;
#endif
        throw std::runtime_error("loopback send failed");
    }}
    std::vector<u8> ReceiveExact(size_t count){std::vector<u8> bytes;bytes.reserve(count);auto deadline=Clock::now()+kTimeout;while(bytes.size()<count){int ready=SelectSocket(peer.value,true,false,std::chrono::milliseconds(100));if(ready<=0){Require(ready==0,"peer select failed while waiting for outbound bytes");Require(Clock::now()<deadline,"outbound capture timed out");continue;}std::array<u8,4096> buffer{};int n=recv(peer.value,reinterpret_cast<char*>(buffer.data()),static_cast<int>(std::min(buffer.size(),count-bytes.size())),0);if(n>0){bytes.insert(bytes.end(),buffer.begin(),buffer.begin()+n);continue;}
#if RO_PLATFORM_WINDOWS
        if(n==SOCKET_ERROR&&WSAGetLastError()==WSAEWOULDBLOCK)continue;
#else
        if(n<0&&(errno==EWOULDBLOCK||errno==EAGAIN))continue;
#endif
        throw std::runtime_error("peer closed while capturing outbound bytes");}return bytes;}
};
void WaitReadable(const TestConnection& c,Clock::time_point deadline){while(Clock::now()<deadline){auto remain=std::chrono::duration_cast<std::chrono::milliseconds>(deadline-Clock::now());int n=SelectSocket(c.Native(),true,false,std::min(remain,std::chrono::milliseconds(100)));if(n>0)return;Require(n==0,"socket select failed while waiting for input");}throw std::runtime_error("packet receive timed out");}
void PumpUntilBuffered(TestConnection& c,int bytes){auto deadline=Clock::now()+kTimeout;std::vector<u8> out;while(c.BufferedBytes()<bytes){WaitReadable(c,deadline);Require(!Receive(c,out),"unexpected complete packet while accumulating prefix");}Require(c.BufferedBytes()==bytes,"production queue exceeded expected prefix length");}
std::vector<u8> PumpUntilPacket(TestConnection& c){auto deadline=Clock::now()+kTimeout;std::vector<u8> out;while(!Receive(c,out))WaitReadable(c,deadline);return out;}
const char* ReceiveErrorName(CRagConnection::ReceiveError error){switch(error){case CRagConnection::ReceiveError::None:return "None";case CRagConnection::ReceiveError::UnknownOpcode:return "UnknownOpcode";case CRagConnection::ReceiveError::InvalidVariableLength:return "InvalidVariableLength";}return "InvalidEnumValue";}
void WaitKernelPending(SOCKET socket,int bytes){auto deadline=Clock::now()+kTimeout;while(Clock::now()<deadline){int pending=0;
#if RO_PLATFORM_WINDOWS
    Require(ioctlsocket(socket,FIONREAD,reinterpret_cast<u_long*>(&pending))==0,"FIONREAD failed");
#else
    Require(ioctl(socket,FIONREAD,&pending)==0,"FIONREAD failed");
#endif
    if(pending>=bytes)return;std::this_thread::sleep_for(std::chrono::milliseconds(1));}throw std::runtime_error("coalesced bytes did not reach receive socket before deadline");}
void WaitKernelPending(const TestConnection& c,int bytes){WaitKernelPending(c.Native(),bytes);}
std::string Hex(const std::vector<u8>& bytes){static const char* d="0123456789abcdef";std::string out;for(u8 b:bytes){out.push_back(d[b>>4]);out.push_back(d[b&15]);}return out;}
std::vector<u8> Unhex(std::string_view value){Require(value.size()%2==0,"fixture hex has odd digit count");std::vector<u8> bytes;bytes.reserve(value.size()/2);auto digit=[](char c)->u8{if(c>='0'&&c<='9')return static_cast<u8>(c-'0');if(c>='a'&&c<='f')return static_cast<u8>(c-'a'+10);if(c>='A'&&c<='F')return static_cast<u8>(c-'A'+10);throw std::runtime_error("fixture hex contains a non-hex digit");};for(size_t i=0;i<value.size();i+=2)bytes.push_back(static_cast<u8>((digit(value[i])<<4)|digit(value[i+1])));return bytes;}
std::string ChunkJson(const std::vector<std::vector<u8>>& chunks){std::string out="[";for(size_t i=0;i<chunks.size();++i){if(i)out+=",";out+="\""+Hex(chunks[i])+"\"";}return out+"]";}
std::string JsonEscape(const std::string& value){static const char* hex="0123456789abcdef";std::string out;for(unsigned char ch:value){if(ch=='"'||ch=='\\'){out.push_back('\\');out.push_back(static_cast<char>(ch));}else if(ch<0x20){out+="\\u00";out.push_back(hex[ch>>4]);out.push_back(hex[ch&0x0f]);}else out.push_back(static_cast<char>(ch));}return out;}
#ifndef RO_PACKET_REPLAY_SOURCE_COMMIT_AT_CONFIGURE
#define RO_PACKET_REPLAY_SOURCE_COMMIT_AT_CONFIGURE "unknown"
#endif
#ifndef RO_PACKET_REPLAY_SOURCE_TREE_STATUS_AT_CONFIGURE
#define RO_PACKET_REPLAY_SOURCE_TREE_STATUS_AT_CONFIGURE "unknown"
#endif
std::string ConfiguredSourceProvenanceJson(){return "\"runtime_baseline_commit\":\"af41f6484cb7ff31825296babe4b913aa36c4c67\",\"source_commit_at_configure\":\""+std::string(RO_PACKET_REPLAY_SOURCE_COMMIT_AT_CONFIGURE)+"\",\"source_tree_status_at_configure\":\""+RO_PACKET_REPLAY_SOURCE_TREE_STATUS_AT_CONFIGURE+"\"";}
void Report(const std::string& id,const char* fixture,const char* sha,const std::vector<std::vector<u8>>& chunks,const std::string& expected,const std::string& actual,int expectedQueue,int actualQueue,const TestConnection& connection,const char* expectedState="open",const char* classification="asserted",int maxExpectedQueue=-1){
    g_currentStage="generic_transport";g_currentFixture=fixture;g_currentProductionEntry="CRagConnection::Connect/RecvPacket -> TryReadPacket";
    if(expectedQueue>=0)Require(actualQueue==expectedQueue,"queue remainder mismatch: expected "+std::to_string(expectedQueue)+", actual "+std::to_string(actualQueue));
    if(maxExpectedQueue>=0)Require(actualQueue<=maxExpectedQueue,"queue remainder exceeds maximum "+std::to_string(maxExpectedQueue)+": actual "+std::to_string(actualQueue));
    const char* actualState=connection.IsOpen()?"open":"closed";Require(std::string(expectedState)==actualState,"connection state mismatch: expected "+std::string(expectedState)+", actual "+actualState);
    const char* queueAssertion=expectedQueue>=0?"exact":maxExpectedQueue>=0?"upper_bound":"not_asserted";
    std::cout<<"{\"case_id\":\""<<id<<"\",\"contract_id\":\"PK01.P02.FRAMING\",\"fixture_id\":\""<<fixture<<"\",\"expected_fixture_sha256\":\""<<sha<<"\","<<ConfiguredSourceProvenanceJson()<<",\"build_preset\":\"mingw-qt-x64-ci; deploy OFF\",\"production_entry\":\"CRagConnection::Connect/RecvPacket -> TryReadPacket\",\"stage\":\"generic_transport\",\"profile\":23,\"input_chunks_hex\":"<<ChunkJson(chunks)<<",\"invocation_count\":"<<g_recvInvocations<<",\"expected_delivery\":\""<<(expected.empty()?"no_packet":"packet")<<"\",\"expected_packet_hex\":\""<<expected<<"\",\"actual_packet_hex\":\""<<actual<<"\",\"expected_connection_state\":\""<<expectedState<<"\",\"actual_connection_state\":\""<<actualState<<"\",\"queue_remainder_assertion\":\""<<queueAssertion<<"\",\"expected_queue_remainder\":"<<(expectedQueue<0?"null":std::to_string(expectedQueue))<<",\"expected_queue_remainder_max\":"<<(maxExpectedQueue<0?"null":std::to_string(maxExpectedQueue))<<",\"queue_remainder\":"<<actualQueue<<",\"classification\":\""<<classification<<"\",\"outcome\":\"PASS\"}\n";
}
std::vector<u8> ReadOne(TestConnection& c){return PumpUntilPacket(c);}
PacketView VerifyRoute(const std::vector<u8>& packet,u16 id){PacketView view{};int consumed=0;Require(TryReadPacket(packet.data(),static_cast<int>(packet.size()),view,consumed),"production packet decoder rejected framed packet");Require(view.packetId==id&&view.packetLength==packet.size()&&consumed==static_cast<int>(packet.size()),"production packet decoder returned wrong boundary");++g_decodeCount;return view;}
void ProductionRouterDispatchReplay(){
    constexpr const char* fixtureId="PK03.04-router-01f8-01b0";
    constexpr const char* fixtureSha="f5ef8e6a3ff7b85b522b6a38c5e8e0d3f76e92a4bbcbfead36c838ff91ac8d10";
    const std::vector<u8> first={0xf8,0x01};
    const std::vector<u8> second={0xb0,0x01,0,0,0,0,0,0,0,0,0};
    std::vector<u8> combined=first;
    combined.insert(combined.end(),second.begin(),second.end());

    SetCase("production_router_dispatch","production_router_replay",fixtureId,"CGameMode::OnUpdate -> ProcessGameModePacketLoop -> production global router");
    TestConnection connection;
    LoopbackPeer peer(connection);
    peer.Send(combined);
    WaitKernelPending(connection,static_cast<int>(combined.size()));

    CGameMode gameMode;
    CGameModePacketRouter& router=GetProductionGameModePacketRouter();
    router.Clear();
    RegisterDefaultGameModePacketHandlers(router);
    const GameModePacketLoopResult loopResult=ProcessGameModePacketLoop(gameMode,connection,router,4);
    Require(loopResult.packetsProcessed==2,"production packet loop processed the wrong packet count");
    Require(loopResult.packetsDispatched==2&&loopResult.packetsUnhandled==0,"production packet loop did not dispatch both default handlers");
    Require(loopResult.receiveDrained,"production packet loop did not report drained receive");
    Require(connection.BufferedBytes()==0,"production router replay left coalesced bytes queued");

    std::vector<u8> unknown={0x34,0x12};
    PacketView unknownView{0x1234,static_cast<u16>(unknown.size()),unknown.data()};
    const bool unknownDispatched=router.Dispatch(gameMode,unknownView);
    Require(!unknownDispatched,"production packet router dispatched an unregistered opcode");
    std::cout<<"{\"case_id\":\"production_router_dispatch\",\"contract_id\":\"PK01.P02.FRAMING\",\"fixture_id\":\""<<fixtureId
        <<"\",\"expected_fixture_sha256\":\""<<fixtureSha
        <<"\","<<ConfiguredSourceProvenanceJson()<<",\"build_preset\":\"mingw-qt-x64-ci; deploy OFF\""
        <<",\"production_entry\":\"CGameMode::OnUpdate -> ProcessGameModePacketLoop -> CRagConnection::RecvPacket -> TryReadPacket -> production global router dispatch\""
        <<",\"fixture_provenance\":\"synthetic receive-profile length samples; no server-emission claim\""
        <<",\"stage\":\"production_router_replay\",\"assertion_scope\":\"shared production loop and global default router; full CGameMode::OnUpdate frame not instantiated\",\"input_chunks\":"<<ChunkJson({combined})
        <<",\"expected_input_packet_hexes\":[\""<<Hex(first)<<"\",\""<<Hex(second)<<"\"]"
        <<",\"packets_processed\":"<<loopResult.packetsProcessed<<",\"packets_dispatched\":"<<loopResult.packetsDispatched
        <<",\"packets_unhandled\":"<<loopResult.packetsUnhandled<<",\"receive_drained\":"<<(loopResult.receiveDrained?"true":"false")
        <<",\"expected_router_results\":[true,true,false],\"actual_router_results\":[true,true,"
        <<(unknownDispatched?"true":"false")<<"]"
        <<",\"expected_connection_state\":\"open\",\"actual_connection_state\":\""<<(connection.IsOpen()?"open":"closed")
        <<"\",\"expected_queue_remainder\":0,\"actual_queue_remainder\":"<<connection.BufferedBytes()<<",\"outcome\":\"PASS\"}\n";
}

void SelectedInventoryCartRouteIsolationReplay()
{
    SetCase("selected_inventory_cart_route_isolation", "PK09.03",
            "PK09.02-selected-20080910-four-lists", "TryReadPacket -> production router -> inventory/commerce list handlers");
    const auto savedCommerce = ro::commerce::state;
    ro::commerce::state = ro::commerce::State{};
    g_session.ClearInventoryItems();

    ITEM_INFO oldNormal{};
    oldNormal.m_itemIndex = 8001; oldNormal.SetItemId(9001); oldNormal.m_itemType = 3; oldNormal.m_num = 7;
    ITEM_INFO oldEquipment{};
    oldEquipment.m_itemIndex = 8002; oldEquipment.SetItemId(9002); oldEquipment.m_itemType = 4;
    oldEquipment.m_num = 1; oldEquipment.m_location = 1; oldEquipment.m_wearLocation = 1;
    g_session.SetInventoryItem(oldNormal);
    g_session.SetInventoryItem(oldEquipment);

    ITEM_INFO oldCartNormal{};
    oldCartNormal.m_itemIndex = 8101; oldCartNormal.SetItemId(9101); oldCartNormal.m_itemType = 3; oldCartNormal.m_num = 2;
    ITEM_INFO oldCartEquipment{};
    oldCartEquipment.m_itemIndex = 8102; oldCartEquipment.SetItemId(9102); oldCartEquipment.m_itemType = 4; oldCartEquipment.m_num = 1;
    ro::commerce::state.cartItems[oldCartNormal.m_itemIndex] = oldCartNormal;
    ro::commerce::state.cartItems[oldCartEquipment.m_itemIndex] = oldCartEquipment;

    CGameMode mode;
    CGameModePacketRouter& router = GetProductionGameModePacketRouter();
    RegisterDefaultGameModePacketHandlers(router);
    Require(!ro::net::IsActiveEquipInventoryListPacket(0x01EF), "historical 0x01EF still claims equipment-inventory profile ownership");
    Require(ro::net::IsActiveNormalInventoryListPacket(0x02E8), "selected normal inventory route is not active");
    Require(ro::net::IsActiveEquipInventoryListPacket(0x02D0), "selected equipment inventory route is not active");

    const auto makePacket = [](u16 id, size_t entrySize, u16 itemIndex, u16 itemId, u8 itemType, u16 amount) {
        std::vector<u8> bytes(4 + entrySize, 0);
        bytes[0] = static_cast<u8>(id & 0xFF); bytes[1] = static_cast<u8>(id >> 8);
        bytes[2] = static_cast<u8>(bytes.size() & 0xFF); bytes[3] = static_cast<u8>(bytes.size() >> 8);
        const auto put16 = [&](size_t offset, u16 value) { bytes[offset] = static_cast<u8>(value & 0xFF); bytes[offset + 1] = static_cast<u8>(value >> 8); };
        if (entrySize >= 10) {
            const size_t e = 4;
            put16(e, itemIndex); put16(e + 2, itemId); bytes[e + 4] = itemType; bytes[e + 5] = 1;
            if (id == 0x02E8 || id == 0x02E9) {
                put16(e + 6, amount); put16(e + 8, 0);
            } else {
                put16(e + 6, 1); put16(e + 8, 1); bytes[e + 10] = 0; bytes[e + 11] = 0;
                put16(e + 12, 0); put16(e + 14, 0); put16(e + 16, 0); put16(e + 18, 0);
                put16(e + 20, 0); put16(e + 22, 0);
            }
        }
        return bytes;
    };
    const auto dispatch = [&](const std::vector<u8>& bytes, const char* label) {
        PacketView packet{}; int consumed = 0;
        Require(TryReadPacket(bytes.data(), static_cast<int>(bytes.size()), packet, consumed), std::string(label) + " did not frame");
        Require(consumed == static_cast<int>(bytes.size()), std::string(label) + " left trailing bytes");
        Require(router.Dispatch(mode, packet), std::string(label) + " had no production handler");
    };

    dispatch(makePacket(0x02E8, 22, 81, 9201, 3, 5), "normal inventory");
    Require(g_session.GetInventoryItemByIndex(8001) == nullptr && g_session.GetInventoryItemByIndex(8002) != nullptr,
            "normal inventory replacement changed the equipment category");
    dispatch(makePacket(0x02D0, 26, 82, 9202, 4, 1), "equipment inventory");
    Require(g_session.GetInventoryItemByIndex(81) != nullptr && g_session.GetInventoryItemByIndex(8002) == nullptr,
            "equipment inventory replacement changed the normal category");

    dispatch(makePacket(0x02E9, 22, 101, 9301, 3, 6), "normal cart");
    Require(ro::commerce::state.cartItems.count(101) == 1 && ro::commerce::state.cartItems.count(8101) == 0
            && ro::commerce::state.cartItems.count(8102) == 1, "normal cart replacement changed the equipment-cart category");
    dispatch(makePacket(0x02D2, 26, 2, 9302, 4, 1), "equipment cart");
    Require(ro::commerce::state.cartItems.count(2) == 1 && ro::commerce::state.cartItems.count(101) == 1
            && ro::commerce::state.cartItems.count(8102) == 0, "equipment cart replacement changed the normal-cart category");
    Require(g_session.GetInventoryItemByIndex(81) != nullptr && g_session.GetInventoryItemByIndex(82) != nullptr,
            "cart list dispatch modified inventory state");

    // Historical normal-cart compatibility bytes have an 18-byte row, not an
    // equipment inventory row. Prove the final dispatch owner, not just a predicate.
    const std::vector<u8> historicalCart = {
        0xef,1,22,0, 100,0,0x57,0x24,3,1,2,0,0,0,
        0xa1,0xa1,0xb2,0xb2,0xc3,0xc3,0xd4,0xd4
    };
    dispatch(historicalCart, "historical 0x01EF normal cart compatibility");
    Require(g_session.GetInventoryItems().size()==2 && g_session.GetInventoryItemByIndex(82)
            && g_session.GetInventoryItemByIndex(82)->m_wearLocation==1,
            "historical 0x01EF changed selected equipment inventory");
    Require(ro::commerce::state.cartItems.count(100)==1
            && ro::commerce::state.cartItems.at(100).m_num==2
            && ro::commerce::state.cartItems.count(2)==1,
            "historical 0x01EF did not dispatch uniquely to normal cart compatibility");

    const std::vector<u8> historicalEquipment = {
        0x97, 2, 28, 0,
        9, 0, 0x58, 0x24, 4, 1, 0x20, 0, 0, 0, 1, 7,
        0x11, 0, 0x22, 0, 0x33, 0, 0x44, 0, 0x78, 0x56, 0x34, 0x12,
    };
    dispatch(historicalEquipment, "historical 0x0297 equipment cart compatibility");
    const auto& cart = ro::commerce::state.cartItems;
    Require(cart.count(100) == 1 && cart.count(2) == 0 && cart.count(9) == 1,
        "historical 0x0297 replaced the wrong cart category");
    const auto& equipment = cart.at(9);
    Require(equipment.GetItemId() == 9304 && equipment.m_num == 1 && equipment.m_location == 0x20
        && equipment.m_wearLocation == 0 && equipment.m_isDamaged == 1 && equipment.m_refiningLevel == 7
        && equipment.m_slot[0] == 0x11 && equipment.m_slot[3] == 0x44
        && equipment.m_deleteTime == 0x12345678 && equipment.m_isYours == 0,
        "historical 0x0297 lost a field or applied the later binding flag");
    auto malformedEquipment = historicalEquipment;
    malformedEquipment.insert(malformedEquipment.end(), {1, 0});
    malformedEquipment[2] = static_cast<u8>(malformedEquipment.size());
    dispatch(malformedEquipment, "historical 0x0297 with a later-profile stride");
    Require(cart.count(100) == 1 && cart.count(9) == 1 && cart.at(9).m_deleteTime == 0x12345678
        && g_session.GetInventoryItemByIndex(81) && g_session.GetInventoryItemByIndex(82),
        "historical 0x0297 changed inventory or accepted a malformed snapshot");

    dispatch(makePacket(0x02E8, 22, 83, 9203, 3, 4), "normal inventory after equipment");
    Require(g_session.GetInventoryItemByIndex(82) != nullptr, "normal list after equipment list removed equipment state");
    dispatch(makePacket(0x02E8, 1, 0, 0, 0, 0), "malformed normal inventory");
    Require(g_session.GetInventoryItemByIndex(83) != nullptr, "malformed list changed existing inventory state");
    dispatch(makePacket(0x02E8, 0, 0, 0, 0, 0), "empty normal inventory");
    Require(g_session.GetInventoryItemByIndex(83) == nullptr && g_session.GetInventoryItemByIndex(82) != nullptr,
            "empty normal list did not preserve equipment state");

    g_session.ClearInventoryItems();
    ro::commerce::state = savedCommerce;
    std::cout << "{\"case_id\":\"selected_inventory_cart_route_isolation\",\"contract_id\":\"PK09.03\",\"routes\":[\"02E8\",\"02D0\",\"02E9\",\"02D2\"],\"outcome\":\"PASS\"}\n";
}

void DisconnectAckRefusalDispatchReplay(PendingDisconnectAction action,const char* caseId)
{
    constexpr const char* expectedMessage="The server refused the disconnect request.";
    constexpr const char* fixtureSha="795662f84b1ae022443f1d955705a42ca741baa5533f9342fca7045dbc0529b4";
    const std::vector<u8> refusal={0x8b,0x01,0x01,0x00};
    SetCase(caseId,"production_disconnect_ack","PK03.04-018b-result-1-independent","ProcessGameModePacketLoop -> CRagConnection::RecvPacket -> GetProductionGameModePacketRouter -> HandleDisconnectAck");
    ClearPendingDisconnectAction();
    Require(BeginPendingDisconnectAction(action),"could not stage disconnect action for production refusal replay");
    g_windowMgr.ClearChatEvents();

    CRagConnection* connection=CRagConnection::instance();
    connection->Disconnect();
    LoopbackPeer peer(*connection);
    peer.Send(refusal);
    CGameMode gameMode;
    CGameModePacketRouter& router=GetProductionGameModePacketRouter();
    RegisterDefaultGameModePacketHandlers(router);
    GameModePacketLoopResult loopResult{};
    int loopCalls=0;
    const auto deadline=Clock::now()+kTimeout;
    do {
        loopResult=ProcessGameModePacketLoop(gameMode,*connection,router,4);
        ++loopCalls;
        if(loopResult.packetsProcessed==0)std::this_thread::sleep_for(std::chrono::milliseconds(1));
    } while(loopResult.packetsProcessed==0&&Clock::now()<deadline);
    Require(loopResult.packetsProcessed==1&&loopResult.packetsDispatched==1
        &&loopResult.packetsUnhandled==0&&loopResult.receiveDrained,
        "refusal replay did not dispatch and drain exactly one production packet");
    Require(GetPendingDisconnectAction()==PendingDisconnectAction::None,"server refusal did not clear the pending action");
    Require(connection->IsOpen(),"server refusal disconnected the active singleton map connection");
    const std::vector<UIChatEvent>& events=g_windowMgr.GetChatEvents();
    Require(!events.empty()&&events.back().text==expectedMessage,"server refusal did not queue the expected system chat event");

    std::cout<<"{\"case_id\":\""<<caseId<<"\",\"contract_id\":\"PK03.04.DISCONNECT-ACK\",\"fixture_id\":\"PK03.04-018b-result-1-independent\",\"expected_fixture_sha256\":\""<<fixtureSha<<"\","
        <<ConfiguredSourceProvenanceJson()<<",\"build_preset\":\"mingw-qt-x64-ci; deploy OFF\""
        <<",\"production_entry\":\"ProcessGameModePacketLoop -> CRagConnection::RecvPacket -> TryReadPacket -> GetProductionGameModePacketRouter::Dispatch -> HandleDisconnectAck -> UIWindowMgr::PushChatEvent\""
        <<",\"stage\":\"map_disconnect_refusal\",\"assertion_scope\":\"handler queued refusal event; native/Qt chat rendering not exercised\",\"pending_action_before\":"<<static_cast<int>(action)
        <<",\"input_chunks_hex\":"<<ChunkJson({refusal})<<",\"expected_result\":1,\"actual_result\":1,\"loop_invocation_count\":"<<loopCalls
        <<",\"expected_message\":\""<<JsonEscape(expectedMessage)<<"\""
        <<",\"packets_processed\":"<<loopResult.packetsProcessed<<",\"packets_dispatched\":"<<loopResult.packetsDispatched
        <<",\"packets_unhandled\":"<<loopResult.packetsUnhandled
        <<",\"expected_queued_chat_event\":\""<<JsonEscape(expectedMessage)<<"\",\"actual_queued_chat_event\":\""<<JsonEscape(events.back().text)<<"\",\"actual_queued_chat_channel\":"<<static_cast<unsigned int>(events.back().channel)<<",\"expected_pending_action\":0,\"actual_pending_action\":"<<static_cast<int>(GetPendingDisconnectAction())
        <<",\"expected_singleton_connection_state\":\"open\",\"actual_singleton_connection_state\":\""<<(connection->IsOpen()?"open":"closed")<<"\",\"outcome\":\"PASS\"}\n";
    ClearPendingDisconnectAction();
    connection->Disconnect();
    g_windowMgr.ClearChatEvents();
}
void DisconnectAckEveryBoundaryReplay()
{
    constexpr const char* fixtureSha="795662f84b1ae022443f1d955705a42ca741baa5533f9342fca7045dbc0529b4";
    const std::vector<u8> acknowledgement={0x8b,0x01,0x01,0x00};
    CGameMode gameMode;
    CGameModePacketRouter& router=GetProductionGameModePacketRouter();
    router.Clear();
    RegisterDefaultGameModePacketHandlers(router);
    for(size_t split=1;split<acknowledgement.size();++split){
        const std::string caseId="disconnect_ack_fragment_"+std::to_string(split);
        SetCase(caseId,"production_disconnect_ack_fragment","PK03.04-018b-result-1-independent","ProcessGameModePacketLoop -> CRagConnection::RecvPacket -> TryReadPacket -> production default router -> HandleDisconnectAck");
        TestConnection connection;
        LoopbackPeer peer(connection);
        ClearPendingDisconnectAction();
        g_windowMgr.ClearChatEvents();
        Require(BeginPendingDisconnectAction(PendingDisconnectAction::ReturnToCharSelect),"could not stage pending action for fragmented acknowledgement");
        MarkPendingDisconnectActionSent(100u);
        const std::vector<u8> prefix(acknowledgement.begin(),acknowledgement.begin()+static_cast<std::ptrdiff_t>(split));
        const std::vector<u8> suffix(acknowledgement.begin()+static_cast<std::ptrdiff_t>(split),acknowledgement.end());
        peer.Send(prefix);
        PumpUntilBuffered(connection,static_cast<int>(split));
        const GameModePacketLoopResult prefixResult=ProcessGameModePacketLoop(gameMode,connection,router,4);
        Require(prefixResult.packetsProcessed==0&&prefixResult.receiveDrained,"partial acknowledgement was dispatched or failed to drain");
        const PendingDisconnectAction pendingAfterPrefix=GetPendingDisconnectAction();
        Require(pendingAfterPrefix==PendingDisconnectAction::ReturnToCharSelect,"partial acknowledgement cleared pending action");
        peer.Send(suffix);
        GameModePacketLoopResult completeResult{};
        const auto deadline=Clock::now()+kTimeout;
        do {
            completeResult=ProcessGameModePacketLoop(gameMode,connection,router,4);
            if(completeResult.packetsProcessed==0)std::this_thread::sleep_for(std::chrono::milliseconds(1));
        } while(completeResult.packetsProcessed==0&&Clock::now()<deadline);
        Require(completeResult.packetsProcessed==1&&completeResult.packetsDispatched==1&&completeResult.packetsUnhandled==0,
            "fragmented acknowledgement did not dispatch once through the production loop");
        Require(GetPendingDisconnectAction()==PendingDisconnectAction::None,"complete refusal did not clear pending action");
        const auto& events=g_windowMgr.GetChatEvents();
        Require(!events.empty()&&events.back().text=="The server refused the disconnect request.","fragmented refusal did not queue the expected chat event");
        std::cout<<"{\"case_id\":\""<<caseId<<"\",\"contract_id\":\"PK03.04.DISCONNECT-ACK\",\"fixture_id\":\"PK03.04-018b-result-1-independent\",\"expected_fixture_sha256\":\""<<fixtureSha<<"\","<<ConfiguredSourceProvenanceJson()
            <<",\"build_preset\":\"mingw-qt-x64-ci; deploy OFF\",\"production_entry\":\"ProcessGameModePacketLoop -> CRagConnection::RecvPacket -> TryReadPacket -> default router dispatch -> HandleDisconnectAck\",\"stage\":\"production_disconnect_ack_fragment\",\"input_chunks_hex\":[\""<<Hex(prefix)<<"\",\""<<Hex(suffix)<<"\"],\"partial_packets_processed\":"<<prefixResult.packetsProcessed
            <<",\"complete_packets_processed\":"<<completeResult.packetsProcessed<<",\"complete_packets_dispatched\":"<<completeResult.packetsDispatched<<",\"expected_pending_action_after_prefix\":1,\"actual_pending_action_after_prefix\":"<<static_cast<int>(pendingAfterPrefix)<<",\"expected_pending_action_after_frame\":0,\"actual_pending_action_after_frame\":"<<static_cast<int>(GetPendingDisconnectAction())<<",\"expected_queued_chat_event\":\"The server refused the disconnect request.\",\"actual_queued_chat_event\":\""<<JsonEscape(events.back().text)<<"\",\"outcome\":\"PASS\"}\n";
        ClearPendingDisconnectAction();
        g_windowMgr.ClearChatEvents();
    }
}

void DisconnectChooserActivationReplay()
{
    SetCase("disconnect_chooser_activation","production_disconnect_chooser","PK03.04.DISCONNECT-ACK","UIChooseWnd::OnKeyDown -> UIChooseWnd::ActivateSelection -> CModeMgr::SendMsg -> CGameMode::SendMsg");
    CRagConnection* connection=CRagConnection::instance();
    connection->Disconnect();
    ClearPendingDisconnectAction();
    CMode* oldMode=SkillPacketReplayAccess::Current();
    const int oldModeType=SkillPacketReplayAccess::CurrentType();
    CGameMode gameMode;
    SkillPacketReplayAccess::SetCurrent(&gameMode);
    UIChooseWnd chooser;
    chooser.SetShow(1);
    Require(chooser.m_show!=0,"chooser did not become visible in the headless UI fixture");
    Require(chooser.GetEntryCount()==4,"chooser option count changed");
    Require(std::string(chooser.GetEntryLabelForQt(0))=="Character Select"
        &&std::string(chooser.GetEntryLabelForQt(2))=="Exit To Windows","chooser does not expose both disconnect options");

    chooser.OnKeyDown(VK_DOWN); // Return To Game -> Exit To Windows.
    chooser.OnKeyDown(VK_RETURN);
    const bool failedExitKeptOpen=chooser.m_show!=0&&GetPendingDisconnectAction()==PendingDisconnectAction::None;
    Require(failedExitKeptOpen,
        "failed exit send closed chooser or retained pending action");
    LoopbackPeer exitPeer(*connection);
    chooser.OnKeyDown(VK_RETURN);
    const std::vector<u8> exitRequest=exitPeer.ReceiveExact(4);
    Require(exitRequest==std::vector<u8>({0x8a,0x01,0x00,0x00}),"chooser exit option sent incorrect request bytes");
    const bool successfulExitClosed=chooser.m_show==0&&GetPendingDisconnectAction()==PendingDisconnectAction::ExitToWindows;
    Require(successfulExitClosed,
        "successful exit send did not close chooser and retain pending action");
    connection->Disconnect();
    ClearPendingDisconnectAction();

    chooser.SetShow(1);
    chooser.OnKeyDown(VK_DOWN); // Exit To Windows -> Return To Save Point.
    chooser.OnKeyDown(VK_DOWN); // Return To Save Point -> Character Select.
    chooser.OnKeyDown(VK_RETURN);
    const bool failedReturnKeptOpen=chooser.m_show!=0&&GetPendingDisconnectAction()==PendingDisconnectAction::None;
    Require(failedReturnKeptOpen,
        "failed character-select send closed chooser or retained pending action");
    LoopbackPeer returnPeer(*connection);
    chooser.OnKeyDown(VK_RETURN);
    const std::vector<u8> returnRequest=returnPeer.ReceiveExact(3);
    Require(returnRequest==std::vector<u8>({0xb2,0x00,0x01}),"chooser character-select option sent incorrect request bytes");
    const bool successfulReturnClosed=chooser.m_show==0&&GetPendingDisconnectAction()==PendingDisconnectAction::ReturnToCharSelect;
    Require(successfulReturnClosed,
        "successful character-select send did not close chooser and retain pending action");
    CGameModePacketRouter router;
    RegisterDefaultGameModePacketHandlers(router);
    const auto generation = g_modeMgr.GetOperationGeneration();
    const std::vector<u8> refusedReturn{0xb3, 0, 0};
    returnPeer.Send(refusedReturn);
    const auto deadline = Clock::now() + kTimeout;
    while (GetPendingDisconnectAction() != PendingDisconnectAction::None && Clock::now() < deadline) {
        ProcessGameModePacketLoop(gameMode, *connection, router, 1);
        if (GetPendingDisconnectAction() != PendingDisconnectAction::None) {
            std::this_thread::sleep_for(std::chrono::milliseconds(1));
        }
    }
    Require(GetPendingDisconnectAction() == PendingDisconnectAction::None
        && connection->IsOpen() && g_modeMgr.GetOperationGeneration() == generation,
        "character-server refusal did not release the request while keeping the map active");
    const auto& events = g_windowMgr.GetChatEvents();
    Require(!events.empty() && events.back().text == "The character server refused the character-select request.",
        "character-server refusal did not report why the player stayed on the map");
    chooser.SetShow(1);
    chooser.OnKeyDown(VK_RETURN);
    Require(returnPeer.ReceiveExact(3) == returnRequest
        && GetPendingDisconnectAction() == PendingDisconnectAction::ReturnToCharSelect,
        "character-server refusal prevented a fresh return request");
    std::cout<<"{\"case_id\":\"disconnect_chooser_activation\",\"contract_id\":\"PK03.04.DISCONNECT-ACK\",\"fixture_id\":\"PK03.04-chooser-production-options\","<<ConfiguredSourceProvenanceJson()
        <<",\"expected_return_fixture_sha256\":\"9d28c69c5f71e98ec1faefd86fd4ea400703a7cd710340f588fcba01c5f1b1c7\",\"expected_exit_fixture_sha256\":\"8d2f50703af28decdd8e9f407c074d71c12c059f9259a780a1697ca64e526b4b\",\"build_preset\":\"mingw-qt-x64-ci; deploy OFF\",\"production_entry\":\"UIChooseWnd::OnKeyDown -> UIChooseWnd::ActivateSelection -> CModeMgr::SendMsg -> CGameMode::SendMsg\",\"stage\":\"headless_chooser_activation\",\"assertion_scope\":\"production chooser activation and send-result visibility; Qt rendering not exercised\",\"expected_visible_options\":[\"Character Select\",\"Exit To Windows\"],\"actual_visible_options\":[\""<<JsonEscape(chooser.GetEntryLabelForQt(0))<<"\",\""<<JsonEscape(chooser.GetEntryLabelForQt(2))<<"\"],\"failed_exit_kept_open\":"<<(failedExitKeptOpen?"true":"false")<<",\"successful_exit_closed\":"<<(successfulExitClosed?"true":"false")<<",\"failed_return_kept_open\":"<<(failedReturnKeptOpen?"true":"false")<<",\"successful_return_closed\":"<<(successfulReturnClosed?"true":"false")<<",\"return_request_hex\":\""<<Hex(returnRequest)<<"\",\"exit_request_hex\":\""<<Hex(exitRequest)<<"\",\"outcome\":\"PASS\"}\n";
    connection->Disconnect();
    ClearPendingDisconnectAction();
    chooser.SetShow(1);
    chooser.OnKeyDown(VK_UP); // Character Select -> Return To Save Point.
    chooser.OnKeyDown(VK_RETURN);
    Require(chooser.m_show && GetPendingDisconnectAction() == PendingDisconnectAction::None,
        "offline save-point request closed the chooser");
    LoopbackPeer savePeer(*connection);
    chooser.OnKeyDown(VK_RETURN);
    Require(savePeer.ReceiveExact(3) == std::vector<u8>{0xb2, 0, 0}
        && !chooser.m_show && GetPendingDisconnectAction() == PendingDisconnectAction::None,
        "save-point request did not close the chooser or used disconnect state");
    connection->Disconnect();
    SkillPacketReplayAccess::Restore(oldMode,oldModeType);
}

void FixedEveryBoundary(const std::vector<u8>& frame){for(size_t split=1;split<frame.size();++split){std::string caseId="fixed_fragment_"+std::to_string(split);SetCase(caseId);TestConnection c;LoopbackPeer p(c);std::vector<u8> out;
    p.Send(std::vector<u8>(frame.begin(),frame.begin()+split));PumpUntilBuffered(c,static_cast<int>(split));Require(out.empty(),"partial prefix returned bytes");Report(caseId+"_prefix",kFixedFixture,kFixedSha,{std::vector<u8>(frame.begin(),frame.begin()+split)},"","",split,c.BufferedBytes(),c);
    p.Send(std::vector<u8>(frame.begin()+split,frame.end()));out=PumpUntilPacket(c);Require(out==frame,"fragmented fixed packet changed");VerifyRoute(out,0x006c);Report(caseId,kFixedFixture,kFixedSha,{std::vector<u8>(frame.begin(),frame.begin()+split),std::vector<u8>(frame.begin()+split,frame.end())},Hex(frame),Hex(out),0,c.BufferedBytes(),c);}}
void FixedCoalesced(const std::vector<u8>& frame){SetCase("fixed_coalesced");TestConnection c;LoopbackPeer p(c);std::vector<u8> both=frame;both.insert(both.end(),frame.begin(),frame.end());p.Send(both);WaitKernelPending(c,static_cast<int>(both.size()));auto first=ReadOne(c);VerifyRoute(first,0x006c);Require(first==frame,"first coalesced packet bytes differ");Report("fixed_coalesced_first",kFixedFixture,kFixedSha,{both},Hex(frame),Hex(first),-1,c.BufferedBytes(),c,"open","asserted",static_cast<int>(frame.size()));auto second=ReadOne(c);VerifyRoute(second,0x006c);Require(second==frame&&c.BufferedBytes()==0,"second coalesced packet/remainder mismatch");Report("fixed_coalesced_second",kFixedFixture,kFixedSha,{both},Hex(frame),Hex(second),0,c.BufferedBytes(),c);}
void VariableEveryBoundary(const std::vector<u8>& variable,const std::vector<u8>& fixed){for(size_t split=1;split<variable.size();++split){std::string caseId="variable_fragment_"+std::to_string(split);SetCase(caseId);TestConnection c;LoopbackPeer p(c);std::vector<u8> out;
    p.Send(std::vector<u8>(variable.begin(),variable.begin()+split));PumpUntilBuffered(c,static_cast<int>(split));Require(out.empty(),"partial variable prefix returned bytes");Report(caseId+"_prefix",kVariableFixture,kVariableSha,{std::vector<u8>(variable.begin(),variable.begin()+split)},"","",split,c.BufferedBytes(),c);
    std::vector<u8> rest(variable.begin()+split,variable.end());rest.insert(rest.end(),fixed.begin(),fixed.end());p.Send(rest);out=PumpUntilPacket(c);VerifyRoute(out,0x0069);Require(out==variable,"variable frame changed");Report(caseId,kVariableFixture,kVariableSha,{std::vector<u8>(variable.begin(),variable.begin()+split),rest},Hex(variable),Hex(out),-1,c.BufferedBytes(),c);auto next=PumpUntilPacket(c);VerifyRoute(next,0x006c);Require(next==fixed,"fixed frame after variable frame lost");Report(caseId+"_adjacent_fixed",kFixedFixture,kFixedSha,{rest},Hex(fixed),Hex(next),0,c.BufferedBytes(),c);}}
void ReportTypedReceiveError(const char* id,CRagConnection::ReceiveError expected,CRagConnection::ReceiveError actual){std::cout<<"{\"case_id\":\""<<id<<"_typed_error\",\"contract_id\":\"PK05.UNKNOWN-OPCODE\",\"expected_receive_error\":\""<<ReceiveErrorName(expected)<<"\",\"actual_receive_error\":\""<<ReceiveErrorName(actual)<<"\",\"outcome\":\"PASS\"}\n";}
void RejectUnframedInput(const std::vector<u8>& prefix,const std::vector<u8>& suffix,const char* id,CRagConnection::ReceiveError expectedError){SetCase(id);TestConnection c;LoopbackPeer p(c);std::vector<u8> input=prefix;input.insert(input.end(),suffix.begin(),suffix.end());p.Send(input);const auto deadline=Clock::now()+kTimeout;std::vector<u8> out;while(c.IsOpen()){if(Receive(c,out)){throw std::runtime_error("invalid stream boundary unexpectedly delivered a packet");}if(c.IsOpen())WaitReadable(c,deadline);}Require(c.GetLastReceiveError()==expectedError,"invalid stream boundary returned the wrong typed error");Require(out.empty()&&c.BufferedBytes()==0,"invalid stream boundary left packet or queued suffix bytes");Report(id,kFixedFixture,kFixedSha,{input},"","",0,c.BufferedBytes(),c,"closed","asserted");ReportTypedReceiveError(id,expectedError,c.GetLastReceiveError());}
void RejectFragmentedUnframedInput(const std::vector<u8>& first,const std::vector<u8>& rest,const char* id,CRagConnection::ReceiveError expectedError){SetCase(id);TestConnection c;LoopbackPeer p(c);p.Send(first);PumpUntilBuffered(c,static_cast<int>(first.size()));Require(c.IsOpen(),"incomplete invalid boundary closed before enough header bytes arrived");p.Send(rest);const auto deadline=Clock::now()+kTimeout;std::vector<u8> out;while(c.IsOpen()){if(Receive(c,out)){throw std::runtime_error("fragmented invalid stream boundary unexpectedly delivered a packet");}if(c.IsOpen())WaitReadable(c,deadline);}Require(c.GetLastReceiveError()==expectedError,"fragmented invalid stream boundary returned the wrong typed error");Require(out.empty()&&c.BufferedBytes()==0,"fragmented invalid stream boundary left bytes queued");Report(id,kFixedFixture,kFixedSha,{first,rest},"","",0,c.BufferedBytes(),c,"closed","asserted");ReportTypedReceiveError(id,expectedError,c.GetLastReceiveError());}
void ProtocolErrorReconnectReset(const std::vector<u8>& fixed){SetCase("protocol_error_reconnect_reset");TestConnection c;{LoopbackPeer peer(c);peer.Send({0xff,0xff});std::vector<u8> out;const auto deadline=Clock::now()+kTimeout;while(c.IsOpen()){if(Receive(c,out))throw std::runtime_error("unknown packet emitted before reconnect check");if(c.IsOpen())WaitReadable(c,deadline);}Require(c.GetLastReceiveError()==CRagConnection::ReceiveError::UnknownOpcode,"unknown opcode error was not retained after disconnect");}LoopbackPeer reconnect(c);Require(c.GetLastReceiveError()==CRagConnection::ReceiveError::None,"reconnect retained stale receive error");reconnect.Send(fixed);const auto packet=PumpUntilPacket(c);Require(packet==fixed,"valid framing did not resume after protocol-error reconnect");Report("protocol_error_reconnect_reset",kFixedFixture,kFixedSha,{fixed},Hex(fixed),Hex(packet),0,c.BufferedBytes(),c);std::cout<<"{\"case_id\":\"protocol_error_reconnect_reset_error\",\"contract_id\":\"PK05.UNKNOWN-OPCODE\",\"error_before_reconnect\":\"UnknownOpcode\",\"error_after_reconnect\":\""<<ReceiveErrorName(c.GetLastReceiveError())<<"\",\"reconnected_packet_hex\":\""<<Hex(packet)<<"\",\"outcome\":\"PASS\"}\n";}
void EofCase(const std::vector<u8>& bytes,size_t count,const char* id,const char* fixture,const char* sha){SetCase(id);TestConnection c;LoopbackPeer p(c);if(count){p.Send(std::vector<u8>(bytes.begin(),bytes.begin()+count));PumpUntilBuffered(c,static_cast<int>(count));}std::vector<u8> out;if(count)Require(!Receive(c,out),"truncated packet returned at EOF case");CloseSocket(p.peer.value);p.peer.value=INVALID_SOCKET;WaitReadable(c,Clock::now()+kTimeout);Require(!Receive(c,out),"EOF should not return a packet");Require(!c.IsOpen()&&c.BufferedBytes()==0,"EOF did not close socket and clear partial queue");Report(id,fixture,sha,{std::vector<u8>(bytes.begin(),bytes.begin()+count)},"",Hex(out),0,c.BufferedBytes(),c,"closed");}
void OutboundTransportCapture(const std::vector<u8>& frame){SetCase("outbound_transport_capture");TestConnection c;LoopbackPeer p(c);Require(!c.SendPacket(nullptr,static_cast<int>(frame.size())),"null outbound buffer was accepted");Require(!c.SendPacket(reinterpret_cast<const char*>(frame.data()),0),"zero-length outbound packet was accepted");Require(c.SendPacket(reinterpret_cast<const char*>(frame.data()),static_cast<int>(frame.size())),"production SendPacket rejected structural sample");auto captured=p.ReceiveExact(frame.size());Require(captured==frame,"mock peer captured different outbound bytes");std::cout<<"{\"case_id\":\"outbound_transport_capture\",\"contract_id\":\"PK03.03.transport-only\",\"fixture_id\":\"PK03.02-map-006c-synthetic\",\"expected_fixture_sha256\":\"a8649967f8ca13630d18e21c07eaad14b309a54534f1cd9f633b692c3b2f341f\","<<ConfiguredSourceProvenanceJson()<<",\"production_entry\":\"CRagConnection::SendPacket -> CConnection::Send/FlushSendQueue\",\"expected_packet_hex\":\""<<Hex(frame)<<"\",\"captured_packet_hex\":\""<<Hex(captured)<<"\",\"invalid_null_rejected\":true,\"invalid_empty_rejected\":true,\"outcome\":\"PASS\"}\n";}
void GroundSkillRequestsReplay(bool legacy = false){
    constexpr std::string_view fixtureHex="7e00000000030000002301006400000000000000c8006669787475726500000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000";
    auto expected = legacy ? Unhex("9001030023016400c80066697874757265") : Unhex(fixtureHex);
    if (legacy) expected.resize(90, 0);
    Require(expected.size() == (legacy ? 90 : 102), "ground-skill text fixture length changed");
    const ro::net::MapGameplaySendProfile& profile=ro::net::GetActiveMapGameplaySendProfile();
    Require(profile.id == (legacy ? ro::net::MapGameplaySendProfileId::Legacy
                                  : ro::net::MapGameplaySendProfileId::PacketVer23)
        && profile.useSkillToPosInfo == (legacy ? 0x0190 : 0x007e),
        "ground-skill text replay selected the wrong gameplay profile");
    SetCase("ground_skill_text_request_send_capture");
    CRagConnection* const connection=CRagConnection::instance();
    CGameMode mode;
    connection->Disconnect();
    Require(!mode.SendSkillToGroundWithText(0x0123,3,100,200,"fixture"),
        "valid ground-skill request reported success while the connection was closed");
    LoopbackPeer peer(*connection);
    const std::string tooLong(80,'X');
    Require(!mode.SendSkillToGroundWithText(0x0123,3,100,200,tooLong),"ground-skill sender accepted text beyond its 79-byte bound");
    Require(!mode.SendSkillToGroundWithText(0,3,100,200,"fixture"),"ground-skill sender accepted zero skill ID");
    Require(!mode.SendSkillToGroundWithText(0x0123,0,100,200,"fixture"),"ground-skill sender accepted zero skill level");
    Require(!mode.SendSkillToGroundWithText(0x0123,3,-1,200,"fixture"),"ground-skill sender accepted a negative X coordinate");
    Require(!mode.SendSkillToGroundWithText(0x0123,3,100,0x8000,"fixture"),"ground-skill sender accepted an out-of-range signed Y coordinate");
    Require(SelectSocket(peer.peer.value,true,false,std::chrono::milliseconds(50))==0,"rejected ground-skill requests emitted socket bytes");
    Require(mode.SendSkillToGroundWithText(0x0123,3,100,200,"fixture"),"production ground-skill sender rejected the valid server-layout sample");
    const std::vector<u8> captured=peer.ReceiveExact(expected.size());
    Require(captured==expected,"captured production ground-skill request differs from independent server fixture");
    Require(SelectSocket(peer.peer.value,true,false,std::chrono::milliseconds(50))==0,"ground-skill sender emitted unexpected trailing bytes");
    if (!legacy) {
        SetCase("selected_ground_skill_request", "PK47.04", "selected-0113-ground-skill",
            "game mode ground command -> selected sender -> loopback TCP");
        const std::array<int, 4> cast{0x0123, 100, 200, 3};
        const auto expectedCast = Unhex("1301000000030000002301006400000000000000c800");
        mode.SendMsg(77, reinterpret_cast<msgparam_t>(&cast), 0, 0);
        const auto capturedCast = peer.ReceiveExact(expectedCast.size());
        Require(capturedCast == expectedCast
            && SelectSocket(peer.peer.value, true, false, std::chrono::milliseconds(30)) == 0,
            "ordinary ground skill differed from the selected 0113 layout");
        std::cout << "{\"case_id\":\"selected_ground_skill_request\",\"captured_packet_hex\":\""
            << Hex(capturedCast) << "\",\"outcome\":\"PASS\"}\n";
    }
    {
        SetCase("ground_skill_text_prompt_send", legacy ? "PK46.02" : "PK01.P05.007E",
            legacy ? "PK46.02-0190-legacy-ground-skill-text" : "P05-skill-ground-text-synthetic",
            "CPlayer ground proceed -> native text prompt -> GameMode -> loopback TCP");
        struct RestoreMode {
            CMode* previous = SkillPacketReplayAccess::Current();
            int type = SkillPacketReplayAccess::CurrentType();
            ~RestoreMode() { SkillPacketReplayAccess::Restore(previous, type); }
        } restore;
        SkillPacketReplayAccess::SetCurrent(&mode);
        CPlayer player;
        for (const u8 skillId : {125, 220}) {
            player.SendMsg(nullptr, 65, skillId, 100, 200);
            player.SendMsg(nullptr, 90, 3, 0, 0);
            player.SendMsg(nullptr, 66, 0, 0, 0);
            auto* prompt = g_windowMgr.GetFocusedGroundSkillText();
            Require(prompt && prompt->GetEditCtrl(), "ground proceed did not open the native skill text prompt");
            Require(SelectSocket(peer.peer.value, true, false, std::chrono::milliseconds(30)) == 0,
                "opening the prompt sent a request before confirmation");
            prompt->GetEditCtrl()->SetText("fixture");
            const auto* confirm = prompt->GetButton(118);
            Require(confirm, "ground-skill text prompt has no confirmation button");
            const RECT hit = confirm->Bounds();
            const int buttonX = prompt->m_x + hit.left + 1;
            const int buttonY = prompt->m_y + hit.top + 1;
            prompt->OnLBtnDown(buttonX, buttonY);
            prompt->OnLBtnUp(buttonX, buttonY);
            auto expectedPrompt = expected;
            const size_t skillIdOffset = legacy ? 4 : 9;
            expectedPrompt[skillIdOffset] = skillId;
            expectedPrompt[skillIdOffset + 1] = 0;
            Require(peer.ReceiveExact(expectedPrompt.size()) == expectedPrompt
                && SelectSocket(peer.peer.value, true, false, std::chrono::milliseconds(30)) == 0,
                "text prompt did not send exactly one ground-skill frame for the active profile");
            g_windowMgr.OnProcess();
            Require(!g_windowMgr.GetFocusedGroundSkillText(), "confirmed text prompt did not release focus");
        }
        std::cout << "{\"case_id\":\"ground_skill_text_prompt_send\",\"skill_ids\":[125,220],"
            "\"frame_length\":" << expected.size() << ",\"outcome\":\"PASS\"}\n";
    }
    connection->Disconnect();
    if (legacy) {
        std::cout << "{\"case_id\":\"legacy_ground_skill_text_request\",\"contract_id\":\"PK46.02\","
            "\"captured_packet_hex\":\"" << Hex(captured) << "\",\"outcome\":\"PASS\"}\n";
        return;
    }
    std::cout<<"{\"case_id\":\"ground_skill_text_request_send_capture\",\"contract_id\":\"PK01.P05.007E\",\"fixture_id\":\"P05-skill-ground-text-synthetic\",\"expected_fixture_sha256\":\"6964f423166f13b756fc9b47180d16243873390f38e5c9aef2a912738c3efbd6\","<<ConfiguredSourceProvenanceJson()<<",\"profile\":23,\"production_entry\":\"CGameMode::SendSkillToGroundWithText -> SendUseSkillToPosInfoPacket -> BuildActiveUseSkillToPosInfoPacket -> CRagConnection::SendPacket -> loopback TCP\",\"expected_packet_hex\":\""<<Hex(expected)<<"\",\"captured_packet_hex\":\""<<Hex(captured)<<"\",\"frame_length\":102,\"closed_connection_rejected\":true,\"invalid_skill_level_coordinate_and_text_rejected_without_send\":true,\"ui_exercised\":false,\"outcome\":\"PASS\"}\n";
}
void ActionRequestBuilderReplay(){SetCase("action_request_builder_replay");using namespace ro::net;const MapGameplaySendProfile& profile=GetActiveMapGameplaySendProfile();Require(profile.id==MapGameplaySendProfileId::PacketVer23&&profile.actionRequest==0x0437,"replay requires active profile 23 / opcode 0x0437");struct Sample{u32 target;u8 action;const char* hex;};const Sample samples[]={{0x11223344,0x00,"37044433221100"},{0x11223344,0x07,"37044433221107"},{0,0x02,"37040000000002"},{0,0x03,"37040000000003"}};std::vector<u8> expectedStream;std::vector<std::string> expectedFrames;
    for(const Sample& sample:samples){std::array<u8,7> out{};int length=0;Require(BuildActiveActionRequestPacket(sample.target,sample.action,out.data(),static_cast<int>(out.size()),&length),"production action request builder rejected approved sample");Require(length==static_cast<int>(out.size()),"production action request builder returned wrong frame length");std::vector<u8> frame(out.begin(),out.end());Require(Hex(frame)==sample.hex,"production action request builder bytes differ from independent source sample");expectedFrames.emplace_back(sample.hex);expectedStream.insert(expectedStream.end(),frame.begin(),frame.end());}
    std::array<u8,7> sentinel{};sentinel.fill(0xa5);int outLength=123;Require(!BuildActiveActionRequestPacket(1,0,sentinel.data(),6,&outLength),"undersized action builder buffer was accepted");Require(std::all_of(sentinel.begin(),sentinel.end(),[](u8 b){return b==0xa5;}),"failed builder changed sentinel output storage");Require(!BuildActiveActionRequestPacket(1,0,nullptr,7,&outLength),"null action builder output was accepted");std::array<u8,7> valid{};Require(!BuildActiveActionRequestPacket(1,0,valid.data(),7,nullptr),"null action builder length output was accepted");
    CRagConnection* connection=CRagConnection::instance();LoopbackPeer p(*connection);Require(!SendActionRequestPacket(0,0),"zero-target single attack passed production helper guard");Require(!SendActionRequestPacket(0,7),"zero-target repeat attack passed production helper guard");Require(SelectSocket(p.peer.value,true,false,std::chrono::milliseconds(50))==0,"rejected action helper emitted unexpected prefix");for(const Sample& sample:samples)Require(SendActionRequestPacket(sample.target,sample.action),"production action request sender rejected approved sample");const std::vector<u8> captured=p.ReceiveExact(expectedStream.size());Require(captured==expectedStream,"mock peer production action sender stream differs from independent frame sequence");connection->Disconnect();Require(!SendActionRequestPacket(0x11223344,0),"production action sender accepted closed connection");std::cout<<"{\"case_id\":\"action_request_builder_replay\",\"contract_id\":\"PK03.03.PK46-action-request-serialization\","<<ConfiguredSourceProvenanceJson()<<",\"profile\":23,\"production_entry\":\"SendActionRequestPacket -> BuildActiveActionRequestPacket -> CRagConnection::SendPacket\",\"expected_frames_hex\":[\""<<expectedFrames[0]<<"\",\""<<expectedFrames[1]<<"\",\""<<expectedFrames[2]<<"\",\""<<expectedFrames[3]<<"\"],\"captured_stream_hex\":\""<<Hex(captured)<<"\",\"builder_failures\":3,\"zero_target_attack_and_repeat_rejected\":true,\"closed_connection_rejected\":true,\"outcome\":\"PASS\"}\n";}
}
void DisconnectAckDecisionReplay(){
    SetCase("disconnect_ack_decision_and_timeout","disconnect_ack_contract","PK03.04.DISCONNECT-ACK","GetExpiredDisconnectAction/DecideDisconnectAck");
    ClearPendingDisconnectAction();
    Require(BeginPendingDisconnectAction(PendingDisconnectAction::ReturnToCharSelect),"could not begin return-to-character request");
    Require(!BeginPendingDisconnectAction(PendingDisconnectAction::ExitToWindows),"duplicate disconnect request was accepted");
    MarkPendingDisconnectActionSent(0);
    GameModePacketLoopResult packetBudgetExhausted{};
    packetBudgetExhausted.receiveDrained=false;
    Require(!ApplyDisconnectTimeoutAfterPacketLoop(packetBudgetExhausted,15000),"packet-budget exhaustion applied the production timeout fallback");
    Require(GetPendingDisconnectAction()==PendingDisconnectAction::ReturnToCharSelect,"packet-budget exhaustion cleared the pending action");
    Require(GetExpiredDisconnectAction(true,14999)==PendingDisconnectAction::None,"request expired before the 15-second deadline");
    Require(GetExpiredDisconnectAction(true,15000)==PendingDisconnectAction::ReturnToCharSelect,"zero start tick did not expire at deadline");
    ClearPendingDisconnectAction();

    constexpr u32 wrappedStart=0xFFFFFF00u;
    constexpr u32 wrappedDeadline=wrappedStart+15000u;
    Require(BeginPendingDisconnectAction(PendingDisconnectAction::ExitToWindows),"could not begin exit request");
    MarkPendingDisconnectActionSent(wrappedStart);
    Require(GetExpiredDisconnectAction(true,wrappedDeadline-1u)==PendingDisconnectAction::None,"wrapped timer expired early");
    Require(GetExpiredDisconnectAction(true,wrappedDeadline)==PendingDisconnectAction::ExitToWindows,"wrapped timer did not expire at deadline");
    ClearPendingDisconnectAction();

    Require(DecideDisconnectAck(PendingDisconnectAction::ExitToWindows,0)==DisconnectAckDecision::ExitToWindows,"accepted exit acknowledgement was not recognized");
    Require(DecideDisconnectAck(PendingDisconnectAction::ReturnToCharSelect,0)==DisconnectAckDecision::Ignore,"return-to-character result 0 was treated as process exit");
    Require(DecideDisconnectAck(PendingDisconnectAction::ReturnToCharSelect,1)==DisconnectAckDecision::Refused,"return-to-character refusal was not recognized");
    Require(DecideDisconnectAck(PendingDisconnectAction::None,1)==DisconnectAckDecision::Ignore,"orphan refusal acknowledgement changed state");
    Require(DecideDisconnectAck(PendingDisconnectAction::ExitToWindows,2)==DisconnectAckDecision::Ignore,"unknown acknowledgement result was not ignored");
    Require(IsReturnToCharSelectAck(PendingDisconnectAction::ReturnToCharSelect,1),"valid 0x00B3 acknowledgement was not recognized");
    Require(!IsReturnToCharSelectAck(PendingDisconnectAction::ExitToWindows,1),"0x00B3 cleared a different pending action");
    std::cout<<"{\"case_id\":\"disconnect_ack_decision_and_timeout\",\"contract_id\":\"PK03.04.DISCONNECT-ACK\",\"zero_tick\":true,\"tick_wraparound\":true,\"packet_budget_not_drained\":true,\"result_matrix\":true,\"outcome\":\"PASS\"}\n";
}
void LoginStatusPrecedenceReplay(){
    SetCase("disconnect_timeout_login_status","disconnect_ack_contract","PK03.04.DISCONNECT-ACK","CLoginMode::SetLoginStatus -> ConsumeDeferredLoginStatus");
    LoginModeReplayAccess mode;
    LoginModeReplayAccess::AdoptDeferredStatus(mode,"Login: disconnect timed out.");
    // ConnectChar and PollNetwork update the visible status during the
    // fallback path. They must not consume the notice; only a stable Login or
    // CharSelect state does that.
    const std::string transientStatuses[]={
        "Login: char server connection failed.",
        "Login: received packet 0x0069 (6 bytes)",
        "Login: no char server to connect to."
    };
    for (const std::string& transient : transientStatuses) {
        LoginModeReplayAccess::SetStatus(mode,transient.c_str());
        Require(LoginModeReplayAccess::DeferredStatus(mode)=="Login: disconnect timed out.","transient LoginMode status consumed the deferred timeout notice");
    }
    const std::string stableLoginStatus=LoginModeReplayAccess::ConsumeStableStatus(mode,"Login: ready.");
    Require(stableLoginStatus=="Login: disconnect timed out.","timeout notice did not override the normal login status");
    Require(LoginModeReplayAccess::DeferredStatus(mode).empty(),"timeout notice was not consumed at the stable login screen");
    LoginModeReplayAccess::SetStatus(mode,stableLoginStatus.c_str());
    Require(g_windowMgr.GetLoginStatus()=="Login: disconnect timed out.","stable LoginMode status writer did not display the adopted timeout notice");
    std::string charSelectDeferred="Login: disconnect timed out.";
    Require(ConsumeDeferredLoginStatus(charSelectDeferred,"")=="Login: disconnect timed out.","timeout notice did not override CharSelect's normal empty status");
    Require(charSelectDeferred.empty(),"timeout notice was not consumed at CharSelect");
    std::string noDeferred;
    Require(ConsumeDeferredLoginStatus(noDeferred,"Login: ready.")=="Login: ready.","normal login status changed without a pending notice");
    std::cout<<"{\"case_id\":\"disconnect_timeout_login_status\",\"contract_id\":\"PK03.04.DISCONNECT-ACK\",\"production_entry\":\"CLoginMode::SetLoginStatus / ConsumeDeferredLoginStatus\",\"deferred_notice_survives_transient_setloginstatus_writes\":true,\"login_ready_precedence\":true,\"char_select_precedence\":true,\"one_shot\":true,\"outcome\":\"PASS\"}\n";
}
void LoginCharConnectionFailureReplay()
{
    SetCase("login_char_connection_failure","disconnect_ack_contract","PK03.04.DISCONNECT-ACK","CLoginMode::OnChangeState(LoginSubMode_ConnectChar) -> CRagConnection::Connect -> ShowConnectionFailedDialog");
    CRagConnection* connection=CRagConnection::instance();
    connection->Disconnect();

    char oldAddress[sizeof(g_session.m_charServerAddr)]{};
    std::memcpy(oldAddress,g_session.m_charServerAddr,sizeof(oldAddress));
    const int oldPort=g_session.m_charServerPort;
    std::memset(g_session.m_charServerAddr,0,sizeof(g_session.m_charServerAddr));
    std::memcpy(g_session.m_charServerAddr,"127.0.0.1",sizeof("127.0.0.1"));
    g_session.m_charServerPort=1; // loopback refusal; no server or account transaction

    LoginModeReplayAccess mode;
    LoginModeReplayAccess::AdoptDeferredStatus(mode,"Login: disconnect timed out.");
    mode.OnChangeState(CLoginMode::LoginSubMode_ConnectChar);
    const bool failedStatus=g_windowMgr.GetLoginStatus()=="Login: char server connection failed.";
    const bool schedulesLogin=mode.NextSubMode()==CLoginMode::LoginSubMode_Login;
    const bool socketClosed=!connection->IsOpen();
    const bool timeoutNoticePreserved=LoginModeReplayAccess::DeferredStatus(mode)=="Login: disconnect timed out.";
    Require(failedStatus,"failed char-server connect did not write its existing failure status");
    Require(schedulesLogin,"failed char-server connect did not schedule return to Login");
    Require(socketClosed,"failed char-server connect left the transport open");
    Require(timeoutNoticePreserved,"failed char-server connection consumed the deferred timeout notice");

    mode.OnChangeState(CLoginMode::LoginSubMode_Login);
    const bool timeoutNoticeDisplayed=g_windowMgr.GetLoginStatus()=="Login: disconnect timed out.";
    const bool timeoutNoticeConsumed=LoginModeReplayAccess::DeferredStatus(mode).empty();
    Require(timeoutNoticeDisplayed,"stable Login state did not display the timeout notice after the existing connection failure path");
    Require(timeoutNoticeConsumed,"stable Login state did not consume the timeout notice exactly once");

    connection->Disconnect();
    std::memcpy(g_session.m_charServerAddr,oldAddress,sizeof(oldAddress));
    g_session.m_charServerPort=oldPort;
    g_windowMgr.RemoveAllWindows();
    std::cout<<"{\"case_id\":\"login_char_connection_failure\",\"contract_id\":\"PK03.04.DISCONNECT-ACK\",\"production_entry\":\"CLoginMode::OnChangeState(ConnectChar) -> CRagConnection::Connect -> ShowConnectionFailedDialog -> OnChangeState(Login)\",\"failure_status\":true,\"existing_connection_failed_dialog_branch_reached\":true,\"returns_to_login\":true,\"timeout_notice_preserved_then_displayed\":true,\"timeout_notice_consumed_once\":true,\"socket_closed\":true,\"network_scope\":\"loopback refusal only\",\"outcome\":\"PASS\"}\n";
}
void LoginPollTransientStatusReplay()
{
    SetCase("login_poll_transient_status","disconnect_ack_contract","PK03.04-poll-0283-status-sample","CLoginMode::PollNetwork -> CRagConnection::RecvPacket -> CLoginMode::SetLoginStatus");
    CRagConnection* connection=CRagConnection::instance();
    connection->Disconnect();
    LoginModeReplayAccess mode;
    LoginModeReplayAccess::AdoptDeferredStatus(mode,"Login: disconnect timed out.");
    LoginModeReplayAccess::SetConnected(mode,true);
    LoopbackPeer peer(*connection);
    const std::vector<u8> ignoredPacket{0x83,0x02,0x00,0x00,0x00,0x00};
    peer.Send(ignoredPacket);
    LoginModeReplayAccess::RunPollNetwork(mode);
    const bool pollStatus=g_windowMgr.GetLoginStatus()=="Login: received packet 0x0283 (6 bytes)";
    const bool noticePreserved=LoginModeReplayAccess::DeferredStatus(mode)=="Login: disconnect timed out.";
    Require(pollStatus,"production PollNetwork did not write its transient receive status");
    Require(noticePreserved,"production PollNetwork consumed the deferred timeout notice");

    LoginModeReplayAccess::SetConnected(mode,false);
    connection->Disconnect();
    mode.OnChangeState(CLoginMode::LoginSubMode_Login);
    const bool timeoutDisplayed=g_windowMgr.GetLoginStatus()=="Login: disconnect timed out.";
    const bool noticeConsumed=LoginModeReplayAccess::DeferredStatus(mode).empty();
    Require(timeoutDisplayed,"stable Login did not supersede actual PollNetwork status with the timeout notice");
    Require(noticeConsumed,"stable Login did not consume the notice after actual PollNetwork status");
    g_windowMgr.RemoveAllWindows();
    std::cout<<"{\"case_id\":\"login_poll_transient_status\",\"contract_id\":\"PK03.04.DISCONNECT-ACK\",\"fixture_id\":\"PK03.04-poll-0283-status-sample\",\"production_entry\":\"CLoginMode::PollNetwork -> CRagConnection::RecvPacket -> CLoginMode::SetLoginStatus -> OnChangeState(Login)\",\"input_packet_hex\":\"830200000000\",\"fixture_provenance\":\"synthetic fixed-length receive sample; no server-emission or semantic claim\",\"poll_status_written\":true,\"deferred_notice_preserved\":true,\"stable_login_notice_displayed_and_consumed\":true,\"network_scope\":\"loopback mock peer only\",\"outcome\":\"PASS\"}\n";
}
void DisconnectTimeoutFallbackReplay()
{
    SetCase("disconnect_timeout_fallback","disconnect_ack_contract","PK03.04.DISCONNECT-ACK","ProcessGameModePacketLoop -> ApplyDisconnectTimeoutAfterPacketLoop -> ApplyDisconnectTimeoutFallback -> ReturnToLoginModeWithStatus -> CModeMgr::Switch");
    CRagConnection* singleton=CRagConnection::instance();
    singleton->Disconnect();
    ClearPendingDisconnectAction();
    CGameMode gameMode;
    CGameModePacketRouter& router=GetProductionGameModePacketRouter();
    router.Clear();
    RegisterDefaultGameModePacketHandlers(router);
    TestConnection connection;
    LoopbackPeer peer(connection);
    Require(BeginPendingDisconnectAction(PendingDisconnectAction::ReturnToCharSelect),"could not stage pending action for EOF timeout fallback");
    MarkPendingDisconnectActionSent(0);
    CloseSocket(peer.peer.value);
    peer.peer.value=INVALID_SOCKET;
    GameModePacketLoopResult loopResult{};
    const auto deadline=Clock::now()+kTimeout;
    do {
        loopResult=ProcessGameModePacketLoop(gameMode,connection,router,4);
        if(!loopResult.receiveDrained)std::this_thread::sleep_for(std::chrono::milliseconds(1));
    } while(!loopResult.receiveDrained&&Clock::now()<deadline);
    const bool eofDrainedWithoutPacket=loopResult.packetsProcessed==0&&loopResult.receiveDrained&&!connection.IsOpen();
    Require(eofDrainedWithoutPacket,"EOF without acknowledgement did not drain/close the receive connection");
    const bool pendingRetainedAfterEof=GetPendingDisconnectAction()==PendingDisconnectAction::ReturnToCharSelect;
    Require(pendingRetainedAfterEof,"EOF without acknowledgement cleared pending request context");
    Require(!ApplyDisconnectTimeoutAfterPacketLoop(loopResult,14999),"EOF caused timeout before the deadline");
    Require(GetPendingDisconnectAction()==PendingDisconnectAction::ReturnToCharSelect,"early EOF timeout check cleared the pending action");

    const int oldReturnFlag=g_session.m_pendingReturnToCharSelect;
    SetPendingLoginStatus("");
    g_session.m_pendingReturnToCharSelect=0;
    g_modeMgr.Switch(1,"map");
    Require(ApplyDisconnectTimeoutAfterPacketLoop(loopResult,15000),"expired return action did not apply the production packet-loop timeout fallback");
    const bool returnTimeoutRequestsCharSelect=g_session.m_pendingReturnToCharSelect==1&&SkillPacketReplayAccess::NextType()==0;
    Require(returnTimeoutRequestsCharSelect,
        "return timeout did not request character-select login mode");
    const bool fallbackClearedActionAndMap=GetPendingDisconnectAction()==PendingDisconnectAction::None&&!singleton->IsOpen();
    Require(fallbackClearedActionAndMap,
        "return timeout did not clear action and disconnect map singleton");
    std::string adoptedStatus;
    AdoptPendingLoginStatus(adoptedStatus);
    const bool returnTimeoutStatusAdopted=ConsumeDeferredLoginStatus(adoptedStatus,"Login: ready.")=="Login: disconnect timed out.";
    Require(returnTimeoutStatusAdopted,
        "LoginMode status adoption did not preserve the timeout message over the ready status");
    Require(adoptedStatus.empty(),"LoginMode did not consume its adopted timeout status once");

    constexpr u32 wrappedStart=0xFFFFFF00u;
    constexpr u32 wrappedDeadline=wrappedStart+15000u;
    Require(BeginPendingDisconnectAction(PendingDisconnectAction::ExitToWindows),"could not stage pending exit timeout");
    MarkPendingDisconnectActionSent(wrappedStart);
    GameModePacketLoopResult drainedPacketLoop{};
    drainedPacketLoop.receiveDrained=true;
    g_session.m_pendingReturnToCharSelect=1;
    g_modeMgr.Switch(1,"map");
    Require(ApplyDisconnectTimeoutAfterPacketLoop(drainedPacketLoop,wrappedDeadline),"exit action did not expire across tick wrap through the production packet-loop fallback");
    const bool exitTimeoutSkipsCharSelect=g_session.m_pendingReturnToCharSelect==0&&SkillPacketReplayAccess::NextType()==0;
    Require(exitTimeoutSkipsCharSelect,
        "exit timeout incorrectly requested character-select resume");
    std::string exitStatus;
    AdoptPendingLoginStatus(exitStatus);
    const bool exitTimeoutStatusAdopted=ConsumeDeferredLoginStatus(exitStatus,"Login: select a server before connecting.")=="Login: disconnect timed out.";
    Require(exitTimeoutStatusAdopted,
        "exit timeout status did not override the normal server-selection status");
    g_session.m_pendingReturnToCharSelect=oldReturnFlag;
    std::cout<<"{\"case_id\":\"disconnect_timeout_fallback\",\"contract_id\":\"PK03.04.DISCONNECT-ACK\",\"fixture_id\":\"PK03.04-018b-no-ack-eof\","<<ConfiguredSourceProvenanceJson()
        <<",\"build_preset\":\"mingw-qt-x64-ci; deploy OFF\",\"production_entry\":\"ProcessGameModePacketLoop -> ApplyDisconnectTimeoutAfterPacketLoop -> ApplyDisconnectTimeoutFallback -> ReturnToLoginModeWithStatus -> CModeMgr::Switch\",\"stage\":\"headless_timeout_mode_handoff\",\"assertion_scope\":\"production packet-loop timeout decision/fallback and LoginMode status-adoption helpers; full CGameMode::OnUpdate and CLoginMode::OnInit frames not instantiated\",\"eof_drained_without_packet\":"<<(eofDrainedWithoutPacket?"true":"false")<<",\"eof_preserves_pending_action\":"<<(pendingRetainedAfterEof?"true":"false")<<",\"return_timeout_requests_char_select\":"<<(returnTimeoutRequestsCharSelect?"true":"false")<<",\"fallback_cleared_action_and_map\":"<<(fallbackClearedActionAndMap?"true":"false")<<",\"exit_timeout_skips_char_select\":"<<(exitTimeoutSkipsCharSelect?"true":"false")<<",\"return_timeout_status_adopted\":"<<(returnTimeoutStatusAdopted?"true":"false")<<",\"exit_timeout_status_adopted\":"<<(exitTimeoutStatusAdopted?"true":"false")<<",\"outcome\":\"PASS\"}\n";
    ClearPendingDisconnectAction();
}
void DisconnectRequestReplay(){
    SetCase("disconnect_request_wire_bytes","disconnect_ack_contract","PK03.04.DISCONNECT-ACK","CGameMode::SendMsg -> CRagConnection::SendPacket");
    CRagConnection* connection=CRagConnection::instance();
    connection->Disconnect();
    ClearPendingDisconnectAction();
    CGameMode mode;

    {
        LoopbackPeer peer(*connection);
        Require(mode.SendMsg(CGameMode::GameMsg_RequestReturnToCharSelect,0,0,0)!=0,"return-to-character request failed to send");
        const std::vector<u8> expected={0xb2,0x00,0x01};
        const std::vector<u8> captured=peer.ReceiveExact(expected.size());
        Require(captured==expected,"return-to-character request bytes differ");
        Require(GetPendingDisconnectAction()==PendingDisconnectAction::ReturnToCharSelect,"successful return request was not pending");
        Require(mode.SendMsg(CGameMode::GameMsg_RequestReturnToCharSelect,0,0,0)==0,"duplicate return request was accepted");
        Require(mode.SendMsg(CGameMode::GameMsg_RequestExitToWindows,0,0,0)==0,"different duplicate disconnect request was accepted");
        Require(SelectSocket(peer.peer.value,true,false,std::chrono::milliseconds(50))==0,"duplicate request emitted wire bytes");
        connection->Disconnect();
        ClearPendingDisconnectAction();
    }

    Require(mode.SendMsg(CGameMode::GameMsg_RequestExitToWindows,0,0,0)==0,"exit request succeeded without a connection");
    Require(GetPendingDisconnectAction()==PendingDisconnectAction::None,"failed exit send left pending state");
    {
        LoopbackPeer peer(*connection);
        Require(mode.SendMsg(CGameMode::GameMsg_RequestExitToWindows,0,0,0)!=0,"exit request failed to send");
        const std::vector<u8> expected={0x8a,0x01,0x00,0x00};
        const std::vector<u8> captured=peer.ReceiveExact(expected.size());
        Require(captured==expected,"exit request bytes differ");
        Require(GetPendingDisconnectAction()==PendingDisconnectAction::ExitToWindows,"successful exit request was not pending");
        connection->Disconnect();
        ClearPendingDisconnectAction();
    }
    std::cout<<"{\"case_id\":\"disconnect_request_wire_bytes\",\"contract_id\":\"PK03.04.DISCONNECT-ACK\",\"return_request_hex\":\"b20001\",\"exit_request_hex\":\"8a010000\",\"duplicate_rejected\":true,\"failed_send_cleared\":true,\"outcome\":\"PASS\"}\n";
}
void ProductionDisconnectAckEofReplay(){
    SetCase("disconnect_ack_buffered_before_eof","disconnect_ack_contract","PK03.04.DISCONNECT-ACK","CGameMode::OnUpdate -> ProcessGameModePacketLoop -> CRagConnection::RecvPacket -> CGameModePacketRouter::Dispatch");
    TestConnection connection;
    LoopbackPeer peer(connection);
    const std::vector<u8> prefix={0xf8,0x01};
    const std::vector<u8> acknowledgement={0x8b,0x01,0x01,0x00};
    std::vector<u8> coalesced=prefix;
    coalesced.insert(coalesced.end(),acknowledgement.begin(),acknowledgement.end());
    Require(connection.QueueBytes(coalesced),"could not queue coalesced production frames");
    CloseSocket(peer.peer.value);
    peer.peer.value=INVALID_SOCKET;

    ClearPendingDisconnectAction();
    Require(BeginPendingDisconnectAction(PendingDisconnectAction::ReturnToCharSelect),"could not set pending action for acknowledgement replay");
    MarkPendingDisconnectActionSent(0);
    CGameMode mode;
    CGameModePacketRouter& router=GetProductionGameModePacketRouter();
    router.Clear();
    RegisterDefaultGameModePacketHandlers(router);

    const GameModePacketLoopResult first=ProcessGameModePacketLoop(mode,connection,router,1);
    Require(first.packetsProcessed==1&&!first.receiveDrained,"one-packet budget was reported as drained");
    Require(GetExpiredDisconnectAction(first.receiveDrained,15000)==PendingDisconnectAction::None,"budget exhaustion triggered timeout");
    const GameModePacketLoopResult second=ProcessGameModePacketLoop(mode,connection,router,1);
    Require(second.packetsProcessed==1&&!second.receiveDrained,"buffered acknowledgement was not delivered before EOF");
    Require(GetPendingDisconnectAction()==PendingDisconnectAction::None,"refusal handler did not clear the matching action");
    const GameModePacketLoopResult third=ProcessGameModePacketLoop(mode,connection,router,1);
    Require(third.packetsProcessed==0&&third.receiveDrained,"EOF was not reported as receive-drained");
    Require(!connection.IsOpen()&&connection.BufferedBytes()==0,"EOF did not close the socket after draining coalesced frames");
    Require(GetExpiredDisconnectAction(third.receiveDrained,15000)==PendingDisconnectAction::None,"handled acknowledgement left a timeout");
    ClearPendingDisconnectAction();
    std::cout<<"{\"case_id\":\"disconnect_ack_buffered_before_eof\",\"contract_id\":\"PK03.04.DISCONNECT-ACK\",\"input_hex\":\"f8018b010100\",\"packets_dispatched\":2,\"ack_before_eof\":true,\"budget_does_not_expire\":true,\"outcome\":\"PASS\"}\n";
}
void ProductionAcceptedExitAckReplay(){
    SetCase("disconnect_ack_accepted_exit","disconnect_ack_contract","PK03.04.DISCONNECT-ACK","CGameMode::OnUpdate -> ProcessGameModePacketLoop -> HandleDisconnectAck");
    CRagConnection* connection=CRagConnection::instance();
    connection->Disconnect();
    ClearPendingDisconnectAction();
    LoopbackPeer peer(*connection);
    CGameMode mode;
    CGameModePacketRouter& router=GetProductionGameModePacketRouter();
    router.Clear();
    RegisterDefaultGameModePacketHandlers(router);

    const u8 orphanBytes[]={0x8b,0x01,0x00,0x00};
    PacketView orphan{0x018b,4,orphanBytes};
    Require(router.Dispatch(mode,orphan),"default router did not register 0x018B");
    Require(connection->IsOpen(),"orphan result 0 closed the socket without a pending exit request");

    const u8 restartAckBytes[]={0xb3,0x00,0x01};
    PacketView restartAck{0x00b3,3,restartAckBytes};
    Require(BeginPendingDisconnectAction(PendingDisconnectAction::ExitToWindows),"could not set pending exit for 0x00B3 isolation test");
    Require(router.Dispatch(mode,restartAck),"default router did not register 0x00B3");
    Require(GetPendingDisconnectAction()==PendingDisconnectAction::ExitToWindows,"0x00B3 cleared a pending Windows-exit request");

    const std::vector<u8> acknowledgement={0x8b,0x01,0x00,0x00};
    peer.Send(acknowledgement);
    GameModePacketLoopResult result{};
    const auto deadline=Clock::now()+kTimeout;
    do {
        result=ProcessGameModePacketLoop(mode,*connection,router,1);
        if(result.packetsProcessed==0)std::this_thread::sleep_for(std::chrono::milliseconds(1));
    } while(result.packetsProcessed==0&&Clock::now()<deadline);
    Require(result.packetsProcessed==1,"accepted exit acknowledgement was not dispatched");
    Require(GetPendingDisconnectAction()==PendingDisconnectAction::None,"accepted exit acknowledgement did not clear pending state");
    Require(!connection->IsOpen(),"accepted exit acknowledgement did not disconnect");
    ClearPendingDisconnectAction();
    std::cout<<"{\"case_id\":\"disconnect_ack_accepted_exit\",\"contract_id\":\"PK03.04.DISCONNECT-ACK\",\"orphan_ignored\":true,\"0x00b3_isolated\":true,\"accepted_exit_dispatched\":true,\"outcome\":\"PASS\"}\n";
}
#if RO_PLATFORM_WINDOWS
thread_local const char* g_expectedErrorDialogText = nullptr;
thread_local bool g_refusalDialogMatched = false;

BOOL CALLBACK CaptureLoginRefusalDialog(HWND dialog, LPARAM allowMismatch)
{
    char windowClass[16]{};
    char title[16]{};
    GetClassNameA(dialog, windowClass, sizeof(windowClass));
    GetWindowTextA(dialog, title, sizeof(title));
    if (std::string_view(windowClass) != "#32770" || std::string_view(title) != "Error") return TRUE;
    const HWND acknowledge = FindWindowExA(dialog, nullptr, "Button", nullptr);
    if (!acknowledge || FindWindowExA(dialog, acknowledge, "Button", nullptr)) return TRUE;

    const bool matched = FindWindowExA(dialog, nullptr, "Static", g_expectedErrorDialogText) != nullptr;
    if (!matched && !allowMismatch) return TRUE;
    g_refusalDialogMatched |= matched;
    SetWindowPos(dialog, nullptr, GetSystemMetrics(SM_XVIRTUALSCREEN) - 2048, 0, 0, 0,
        SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE);
    PostMessageW(dialog, WM_COMMAND, MAKEWPARAM(GetDlgCtrlID(acknowledge), BN_CLICKED),
        reinterpret_cast<LPARAM>(acknowledge));
    return FALSE;
}

LRESULT CALLBACK CaptureLoginRefusalActivation(int code, WPARAM window, LPARAM data)
{
    if (code == HCBT_ACTIVATE && g_expectedErrorDialogText) {
        CaptureLoginRefusalDialog(reinterpret_cast<HWND>(window), FALSE);
    }
    return CallNextHookEx(nullptr, code, window, data);
}

void CALLBACK InspectLoginRefusalDialog(HWND, UINT, UINT_PTR, DWORD)
{
    if (g_expectedErrorDialogText) {
        EnumThreadWindows(GetCurrentThreadId(), CaptureLoginRefusalDialog, TRUE);
    }
}

struct RefusalDialogProbe {
    explicit RefusalDialogProbe(const char* expected)
        : timer(SetTimer(nullptr, 0, 10, InspectLoginRefusalDialog))
    {
        Require(timer != 0, "could not observe the native login refusal dialog");
        g_expectedErrorDialogText = expected;
        g_refusalDialogMatched = false;
        activation = SetWindowsHookExW(WH_CBT, CaptureLoginRefusalActivation, nullptr, GetCurrentThreadId());
    }

    ~RefusalDialogProbe() {
        KillTimer(nullptr, timer);
        if (activation) UnhookWindowsHookEx(activation);
        g_expectedErrorDialogText = nullptr;
    }

    UINT_PTR timer;
    HHOOK activation = nullptr;
};
#endif

void LoginRefusalResultMappingReplay()
{
    SetCase("login_refusal_result_mapping", "PK44.LOGIN-REPLIES", "PK44-006a-auth-result-map-selected-source", "CLoginMode::OnRefuseLogin -> FormatLoginRefusalMessage");
    struct Sample { u8 code; const char* expected; };
    const Sample samples[] = {
        {0, "Login refused: ID not registered."},
        {1, "Login refused: incorrect password."},
        {2, "Login refused: account expired."},
        {3, "Login refused: rejected by the server."},
        {4, "Login refused: blocked by the GM team."},
        {5, "Login refused: client version is not accepted by the server."},
        {7, "Login refused: server is busy due to high population."},
        {8, "Login refused: too many accounts are connected from this company."},
        {9, "Login refused: ban by DBA."},
        {10, "Login refused: email not confirmed."},
        {11, "Login refused: ban by GM."},
        {12, "Login refused: account is being updated in the database."},
        {13, "Login refused: account is self-locked."},
        {14, "Login refused: account group is not permitted."},
        {15, "Login refused: account group is not permitted."},
        {99, "Login refused: account no longer exists."},
        {100, "Login refused: login information remains."},
        {101, "Login refused: account is under hacking investigation."},
        {102, "Login refused: account is under bug investigation."},
        {103, "Login refused: character deletion is in progress."},
        {104, "Login refused: spouse character deletion is in progress."},
    };
    Require(sizeof(PACKET_AC_REFUSE_LOGIN) == 23, "selected client 0x006A receive layout is not 23 bytes");

    std::vector<std::string> actualMessages;
    std::vector<std::string> inputFrames;
    for (const Sample& sample : samples) {
        std::vector<u8> packet(sizeof(PACKET_AC_REFUSE_LOGIN), 0);
        packet[0] = 0x6a;
        packet[2] = sample.code;
        const std::string actual = LoginModeReplayAccess::FormatRefusal(packet);
        Require(actual == sample.expected, "0x006A result code maps to a message different from the selected server meaning");
        actualMessages.push_back(actual);
        inputFrames.push_back(Hex(packet));
    }
    std::vector<u8> result6(sizeof(PACKET_AC_REFUSE_LOGIN), 0);
    result6[0] = 0x6a;
    result6[2] = 6;
    Require(LoginModeReplayAccess::FormatRefusal(result6).find("temporarily blocked") != std::string::npos,
        "0x006A result 6 without detail lost its temporary-block fallback");
    std::vector<u8> unknownResult(sizeof(PACKET_AC_REFUSE_LOGIN), 0);
    unknownResult[0] = 0x6a;
    unknownResult[2] = 16;
    Require(LoginModeReplayAccess::FormatRefusal(unknownResult) == "Login refused (code 16).",
        "unknown 0x006A result no longer preserves its numeric code");

    CRagConnection* connection = CRagConnection::instance();
    connection->Disconnect();
    LoopbackPeer peer(*connection);
    LoginModeReplayAccess mode;
    LoginModeReplayAccess::PrepareDisconnectState(mode);
    std::vector<u8> refusalPacket(sizeof(PACKET_AC_REFUSE_LOGIN), 0);
    refusalPacket[0] = 0x6a;
    refusalPacket[2] = 1;
    LoginModeReplayAccess::SetStatus(mode, "Login: awaiting replay packet.");
#if RO_PLATFORM_WINDOWS
    RefusalDialogProbe dialogProbe("Login refused: incorrect password.");
#endif
    peer.Send(refusalPacket);
    const auto receiveDeadline = Clock::now() + kTimeout;
    while (g_windowMgr.GetLoginStatus() != "Login refused: incorrect password."
           && Clock::now() < receiveDeadline) {
        LoginModeReplayAccess::RunPollNetwork(mode);
        if (g_windowMgr.GetLoginStatus() != "Login refused: incorrect password.") {
            std::this_thread::sleep_for(std::chrono::milliseconds(1));
        }
    }
    Require(g_windowMgr.GetLoginStatus() == "Login refused: incorrect password.",
        "0x006A handler did not write the mapped refusal status");
    Require(LoginModeReplayAccess::DisconnectStateCleared(mode),
        "0x006A handler did not clear connection/hash state");
    Require(mode.NextSubMode() == CLoginMode::LoginSubMode_Login,
        "0x006A handler did not return to stable Login");
    Require(!connection->IsOpen(), "0x006A handler did not close the connection");
#if RO_PLATFORM_WINDOWS
    Require(g_refusalDialogMatched, "the native 0x006A dialog did not display the refusal text and acknowledgement");
#endif
    mode.EnterPendingSubModeForReplay();
    Require(g_windowMgr.m_loginWnd && g_windowMgr.m_loginWnd->m_show
            && g_windowMgr.GetLoginStatus() == "Login refused: incorrect password.",
        "0x006A retry screen lost the refusal reason");
    g_windowMgr.RemoveAllWindows();

    std::cout << "{\"case_id\":\"login_refusal_result_mapping\",\"contract_id\":\"PK44.LOGIN-REPLIES\",\"fixture_id\":\"PK44-006a-auth-result-map-selected-source\",\"production_entry\":\"CRagConnection::RecvPacket -> CLoginMode::PollNetwork -> OnRefuseLogin -> FormatLoginRefusalMessage\",\"assertion_scope\":\"Windows WinMain.cpp ErrorMsg -> MessageBoxA path; visible modal not captured\",\"frame_length\":23,\"opcode\":\"0x006A\",\"result_byte_offset\":2,\"block_date_bytes_zero\":true,\"input_frames_hex\":[";
    for (size_t i = 0; i < inputFrames.size(); ++i) {
        if (i != 0) std::cout << ",";
        std::cout << "\"" << inputFrames[i] << "\"";
    }
    std::cout << "],\"result_codes\":[0,1,2,3,4,5,7,8,9,10,11,12,13,14,15,99,100,101,102,103,104],\"actual_messages\":[";
    for (size_t i = 0; i < actualMessages.size(); ++i) {
        if (i != 0) std::cout << ",";
        std::cout << "\"" << JsonEscape(actualMessages[i]) << "\"";
    }
    std::cout << "],\"result_6_empty_detail_fallback\":true,\"numeric_fallback_code16_preserved\":true,\"handler_status_and_cleanup_verified\":true,\"returns_to_login\":true,\"connection_closed\":true,\"outcome\":\"PASS\"}\n";
}

void LoginNotifyErrorReplay()
{
    SetCase("login_notify_error", "PK45.03.LOGIN-NOTIFY-ERROR",
        "PK45.03-01f1-retained-login-notice",
        "CRagConnection::RecvPacket -> CLoginMode::PollNetwork -> OnNotifyError");
    CRagConnection& connection = *CRagConnection::instance();
    connection.Disconnect();
    for (const bool empty : {false, true}) {
        LoopbackPeer peer(connection);
        LoginModeReplayAccess mode;
        if (empty) {
            mode.EnterCharacterSelectionForReplay();
        }
        LoginModeReplayAccess::PrepareDisconnectState(mode);
        const std::string text = empty ? "" : "Account service is unavailable.";
        const std::string expected = empty
            ? "Login failed: server returned an empty error message." : text;
        const auto length = static_cast<u8>(4 + text.size());
        std::vector<u8> frame{0xf1, 0x01, length, 0};
        if (!empty) {
            frame.insert(frame.end(), text.begin(), text.end());
            peer.Send({frame.begin(), frame.begin() + 5});
            WaitKernelPending(PacketStreamReplayAccess::Native(connection), 5);
            LoginModeReplayAccess::RunPollNetwork(mode);
            Require(connection.IsOpen() && !LoginModeReplayAccess::DisconnectStateCleared(mode)
                    && PacketStreamReplayAccess::BufferedBytes(connection) == 5,
                "partial 0x01F1 must wait for the declared length");
            frame.erase(frame.begin(), frame.begin() + 5);
            const std::vector<u8> following{0xf1, 0x01, 0x05, 0, 'x'};
            frame.insert(frame.end(), following.begin(), following.end());
        }
#if RO_PLATFORM_WINDOWS
        RefusalDialogProbe dialogProbe(expected.c_str());
#endif
        peer.Send(frame);
        WaitKernelPending(PacketStreamReplayAccess::Native(connection), static_cast<int>(frame.size()));
        LoginModeReplayAccess::RunPollNetwork(mode);
        Require(LoginModeReplayAccess::DisconnectStateCleared(mode) && !connection.IsOpen()
                && PacketStreamReplayAccess::BufferedBytes(connection) == 0,
            "0x01F1 must clear the handshake and discard queued replies");
        Require(mode.NextSubMode() == CLoginMode::LoginSubMode_Login
                && LoginModeReplayAccess::DeferredStatus(mode) == expected,
            "0x01F1 must defer the notice for the sign-in screen");
#if RO_PLATFORM_WINDOWS
        Require(g_refusalDialogMatched, "0x01F1 did not show the expected native dialog text");
#endif
        mode.EnterPendingSubModeForReplay();
        Require(g_windowMgr.m_loginWnd && g_windowMgr.m_loginWnd->m_show
                && g_windowMgr.GetLoginStatus() == expected,
            "sign-in screen lost the 0x01F1 notice");
        g_windowMgr.RemoveAllWindows();
    }
}

void LoginDisconnectResultReplay()
{
    SetCase("login_disconnect_result_mapping", "PK44.LOGIN-REPLIES", "PK44-0081-auth-result-selected-source", "CRagConnection::RecvPacket -> CLoginMode::PollNetwork -> OnDisconnectMsg");
    struct Sample { u8 code; bool characterStage; const char* expected; };
    const Sample samples[] = {
        {1, false, "Disconnected by server: login service unavailable or access restricted."},
        {8, false, "Disconnected by server: the previous login session is still online."},
        {1, true, "Disconnected by server: login service unavailable or access restricted."},
        {2, true, "Disconnected by server: someone else signed in with this account."},
        {8, true, "Disconnected by server: the previous login session is still online."},
    };
    constexpr size_t kNotifyBanPacketLength = sizeof(u16) + sizeof(u8);
    Require(kNotifyBanPacketLength == 3, "selected 0x0081 fixed packet layout is not three bytes");
    CRagConnection* connection = CRagConnection::instance();
    std::vector<std::string> frames;
    std::vector<std::string> messages;
    for (const Sample& sample : samples) {
        connection->Disconnect();
        LoopbackPeer peer(*connection);
        LoginModeReplayAccess mode;
        if (sample.characterStage)
            mode.EnterCharacterSelectionForReplay();
        std::vector<u8> packet(kNotifyBanPacketLength, 0);
        packet[0] = 0x81;
        packet[2] = sample.code;
        LoginModeReplayAccess::PrepareDisconnectState(mode);
        LoginModeReplayAccess::SetStatus(mode, "Login: awaiting replay packet.");
#if RO_PLATFORM_WINDOWS
        RefusalDialogProbe dialogProbe(sample.expected);
#endif
        peer.Send(packet);
        const auto receiveDeadline = Clock::now() + kTimeout;
        while (g_windowMgr.GetLoginStatus() != sample.expected && Clock::now() < receiveDeadline) {
            LoginModeReplayAccess::RunPollNetwork(mode);
            if (g_windowMgr.GetLoginStatus() != sample.expected) {
                std::this_thread::sleep_for(std::chrono::milliseconds(1));
            }
        }
        const std::string message = g_windowMgr.GetLoginStatus();
        Require(message == sample.expected, "0x0081 result did not map to its selected source meaning");
        Require(LoginModeReplayAccess::DisconnectStateCleared(mode), "0x0081 handler did not clear connection/hash state");
        Require(mode.NextSubMode() == CLoginMode::LoginSubMode_Login,
            "0x0081 handler did not return to stable Login");
        Require(!connection->IsOpen(), "0x0081 handler did not close the connection");
#if RO_PLATFORM_WINDOWS
        Require(g_refusalDialogMatched, "native 0x0081 dialog did not show the disconnect reason");
#endif
        mode.EnterPendingSubModeForReplay();
        Require(g_windowMgr.m_loginWnd && g_windowMgr.m_loginWnd->m_show
                && g_windowMgr.GetLoginStatus() == sample.expected,
            "0x0081 did not preserve the reason when sign-in reopened");
        frames.push_back(Hex(packet));
        messages.push_back(message);
    }
    std::vector<u8> unassigned(kNotifyBanPacketLength, 0);
    unassigned[0] = 0x81;
    unassigned[2] = 255;
    Require(LoginModeReplayAccess::FormatDisconnect(unassigned) == "Disconnected by server (code 255).",
        "0x0081 result without an active selected-source sender lost its numeric fallback");

    std::cout << "{\"case_id\":\"login_disconnect_result_mapping\",\"contract_id\":\"PK44.LOGIN-REPLIES\",\"fixture_id\":\"PK44-0081-auth-result-selected-source\",\"production_entry\":\"CRagConnection::RecvPacket -> CLoginMode::PollNetwork -> OnDisconnectMsg -> FormatLoginDisconnectMessage\",\"assertion_scope\":\"Windows WinMain.cpp ErrorMsg -> MessageBoxA path; visible modal not captured\",\"frame_length\":3,\"opcode\":\"0x0081\",\"result_byte_offset\":2,\"input_frames_hex\":[\"" << frames[0] << "\",\"" << frames[1] << "\"],\"result_codes\":[1,8],\"actual_messages\":[\"" << JsonEscape(messages[0]) << "\",\"" << JsonEscape(messages[1]) << "\"],\"login_status_matches_expected\":true,\"account_hash_handshake_cleared\":true,\"returns_to_login\":true,\"connection_closed\":true,\"numeric_fallback_code2_preserved\":true,\"production_framing_dispatch\":true,\"outcome\":\"PASS\"}\n";
}

void LoginUnsolicitedOtpResultReplay()
{
    SetCase("login_unsolicited_otp_result", "PK44-OTP-BOUNDARY", "PK44-0ae3-selected-server-stub",
        "CRagConnection::RecvPacket -> CLoginMode::OnUpdate");
    const auto reply = Unhex("e30a2200000000005331303030000000000000000000000000000000746f6b656e00");
    constexpr char expected[] = "Login error: server sent an unknown packet; connection closed.";
    const auto accountId = g_session.m_aid;
    const auto generation = g_modeMgr.GetOperationGeneration();
    CRagConnection* const connection = CRagConnection::instance();
    connection->Disconnect();
    LoopbackPeer peer(*connection);
    LoginModeReplayAccess mode;
    mode.SetLoginPhaseForReplay(CLoginMode::LoginSubMode_ConnectAccount);
    LoginModeReplayAccess::PrepareDisconnectState(mode);
    LoginModeReplayAccess::SetStatus(mode, "Login: awaiting replay packet.");
#if RO_PLATFORM_WINDOWS
    RefusalDialogProbe dialogProbe(expected);
#endif
    peer.Send(reply);
    Require(SelectSocket(PacketStreamReplayAccess::Native(*connection), true, false,
        std::chrono::milliseconds(2000)) > 0, "OTP result did not reach the receive socket");
    mode.OnUpdate();
    Require(!connection->IsOpen() && LoginModeReplayAccess::DisconnectStateCleared(mode)
        && mode.NextSubMode() == CLoginMode::LoginSubMode_Login && g_windowMgr.GetLoginStatus() == expected,
        "unsolicited OTP stub did not return to sign-in through the unknown-packet path");
    Require(g_session.m_aid == accountId && g_modeMgr.GetOperationGeneration() == generation,
        "unsolicited OTP stub advanced account or world-entry state");
#if RO_PLATFORM_WINDOWS
    Require(g_refusalDialogMatched, "native dialog did not report the unknown login packet");
#endif
    mode.EnterPendingSubModeForReplay();
    Require(g_windowMgr.m_loginWnd && g_windowMgr.m_loginWnd->m_show && g_windowMgr.GetLoginStatus() == expected,
        "returning to sign-in lost the unsolicited OTP diagnosis");
    std::cout << "{\"case_id\":\"login_unsolicited_otp_result\",\"contract_id\":\"PK44-OTP-BOUNDARY\","
                 "\"authenticated\":false,\"returned_to_sign_in\":true,\"outcome\":\"PASS\"}\n";
}

void LoginAcceptReplyReplay()
{
    SetCase("login_accept_reply", "PK44.LOGIN-REPLIES", "PK44-0069-accept-login-selected-source", "CLoginMode::OnAcceptLogin");
    constexpr size_t kAcceptLoginPrefixLength = 47;
    constexpr size_t kServerRecordLength = 32;
    constexpr size_t kServerRecordCount = 2;
    constexpr size_t kPacketLength = kAcceptLoginPrefixLength + kServerRecordLength * kServerRecordCount;
    Require(sizeof(SERVER_ADDR) == kServerRecordLength, "client server-address record size differs from selected source layout");

    std::vector<u8> packet(kPacketLength, 0);
    packet[0] = 0x69;
    packet[1] = 0x00;
    packet[2] = static_cast<u8>(kPacketLength & 0xff);
    packet[3] = static_cast<u8>(kPacketLength >> 8);
    const auto PutU32Le = [&packet](size_t offset, u32 value) {
        packet[offset] = static_cast<u8>(value & 0xff);
        packet[offset + 1] = static_cast<u8>((value >> 8) & 0xff);
        packet[offset + 2] = static_cast<u8>((value >> 16) & 0xff);
        packet[offset + 3] = static_cast<u8>((value >> 24) & 0xff);
    };
    PutU32Le(4, 0x11223344u);
    PutU32Le(8, 0x55667788u);
    PutU32Le(12, 0xaabbccddu);
    packet[46] = 11;
    std::array<u8, kServerRecordLength> serverRecord{};
    serverRecord[0] = 192;
    serverRecord[1] = 168;
    serverRecord[2] = 1;
    serverRecord[3] = 10;
    serverRecord[4] = 0xe9;
    serverRecord[5] = 0x17;
    std::memcpy(serverRecord.data() + 6, "char-main", 9);
    serverRecord[26] = 3;
    serverRecord[28] = 0x34;
    serverRecord[29] = 0x12;
    serverRecord[30] = 2;
    Require(sizeof(serverRecord) == kServerRecordLength, "independent selected-source server record fixture is not 32 bytes");
    std::memcpy(packet.data() + kAcceptLoginPrefixLength, serverRecord.data(), serverRecord.size());
    std::array<u8, kServerRecordLength> backupServerRecord{};
    backupServerRecord[0] = 203;
    backupServerRecord[1] = 0;
    backupServerRecord[2] = 113;
    backupServerRecord[3] = 7;
    backupServerRecord[4] = 0xea;
    backupServerRecord[5] = 0x17;
    std::memcpy(backupServerRecord.data() + 6, "char-backup", 11);
    backupServerRecord[26] = 9;
    backupServerRecord[28] = 0x78;
    backupServerRecord[29] = 0x56;
    backupServerRecord[30] = 1;
    std::memcpy(packet.data() + kAcceptLoginPrefixLength + kServerRecordLength,
        backupServerRecord.data(), backupServerRecord.size());

    CRagConnection* const connection = CRagConnection::instance();
    connection->Disconnect();
    LoopbackPeer peer(*connection);
    LoginModeReplayAccess mode;
    LoginModeReplayAccess::PrepareHandshakeOnly(mode);
    LoginModeReplayAccess::SetStatus(mode, "Login: awaiting replay packet.");
    peer.Send(packet);
    const auto receiveDeadline = Clock::now() + kTimeout;
    while (g_windowMgr.GetLoginStatus() != "Login: account accepted by server."
           && Clock::now() < receiveDeadline) {
        LoginModeReplayAccess::RunPollNetwork(mode);
        if (g_windowMgr.GetLoginStatus() != "Login: account accepted by server.") {
            std::this_thread::sleep_for(std::chrono::milliseconds(1));
        }
    }
    Require(g_session.m_authCode == 0x11223344u && g_session.m_aid == 0x55667788u
            && g_session.m_userLevel == 0xaabbccddu && g_session.m_sex == 1,
        "0x0069 fixed-prefix fields or regional-sex normalization differ from the selected wire fixture");
    Require(LoginModeReplayAccess::AcceptLoginFieldsMatch(mode),
        "0x0069 server record fields were not preserved from the source-derived byte fixture");
    Require(mode.NextSubMode() == CLoginMode::LoginSubMode_ServerSelect && !connection->IsOpen(),
        "0x0069 with multiple character servers skipped the picker or retained the account connection");
    Require(g_windowMgr.GetLoginStatus() == "Login: account accepted by server.",
        "0x0069 acceptance status was not written");
    Require(LoginModeReplayAccess::HandshakeCleared(mode), "0x0069 acceptance did not clear login handshake state");

    SocketOwner charListener(socket(AF_INET, SOCK_STREAM, IPPROTO_TCP));
    SocketOwner unselectedListener(socket(AF_INET, SOCK_STREAM, IPPROTO_TCP));
    const auto listenForCharacterEntry = [](SOCKET listener) {
        sockaddr_in address{};
        address.sin_family = AF_INET;
        address.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
        Require(listener != INVALID_SOCKET
            && bind(listener, reinterpret_cast<sockaddr*>(&address), sizeof(address)) == 0
            && listen(listener, 1) == 0, "0x0069 transition mock character listener setup failed");
        socklen_t length = sizeof(address);
        Require(getsockname(listener, reinterpret_cast<sockaddr*>(&address), &length) == 0,
            "0x0069 transition mock character listener port query failed");
        return ntohs(address.sin_port);
    };
    std::vector<u8> transitionPacket = packet;
    transitionPacket.resize(kAcceptLoginPrefixLength + 9 * kServerRecordLength);
    transitionPacket[2] = static_cast<u8>(transitionPacket.size());
    transitionPacket[3] = static_cast<u8>(transitionPacket.size() >> 8);
    const size_t chosenServerOffset = kAcceptLoginPrefixLength + 8 * kServerRecordLength;
    std::copy(backupServerRecord.begin(), backupServerRecord.end(), transitionPacket.begin() + chosenServerOffset);
    const auto setEndpoint = [&](size_t offset, u16 port) {
        const std::array<u8, 6> endpoint{127, 0, 0, 1, static_cast<u8>(port), static_cast<u8>(port >> 8)};
        std::copy(endpoint.begin(), endpoint.end(), transitionPacket.begin() + offset);
    };
    setEndpoint(kAcceptLoginPrefixLength, listenForCharacterEntry(unselectedListener.value));
    setEndpoint(chosenServerOffset, listenForCharacterEntry(charListener.value));
    connection->Disconnect();
    LoopbackPeer transitionPeer(*connection);
    LoginModeReplayAccess transitionMode;
    LoginModeReplayAccess::PrepareHandshakeOnly(transitionMode);
    LoginModeReplayAccess::SetStatus(transitionMode, "Login: awaiting accepted char endpoint.");
    transitionPeer.Send(transitionPacket);
    const auto transitionDeadline = Clock::now() + kTimeout;
    while (g_windowMgr.GetLoginStatus() != "Login: account accepted by server."
           && Clock::now() < transitionDeadline) {
        LoginModeReplayAccess::RunPollNetwork(transitionMode);
        if (g_windowMgr.GetLoginStatus() != "Login: account accepted by server.") {
            std::this_thread::sleep_for(std::chrono::milliseconds(1));
        }
    }
    Require(g_windowMgr.GetLoginStatus() == "Login: account accepted by server."
            && transitionMode.NextSubMode() == CLoginMode::LoginSubMode_ServerSelect,
        "production 0x0069 acceptance did not schedule the character-server picker");
    struct RestoreMode {
        CMode* mode = SkillPacketReplayAccess::Current();
        int type = SkillPacketReplayAccess::CurrentType();
        ~RestoreMode() { SkillPacketReplayAccess::Restore(mode, type); }
    } restoreMode;
    SkillPacketReplayAccess::Restore(&transitionMode, 0);
    transitionMode.OnRun();
    auto* picker = g_windowMgr.m_selectServerWnd;
    Require(picker && picker->m_show && picker->IsCharacterServerPicker()
        && picker->GetEntry(0).label == "char-main" && picker->GetEntry(8).label == "More servers",
        "the character-server picker did not show the accepted endpoints");
    picker->OnKeyDown(VK_UP);
    picker->OnKeyDown(VK_RETURN);
    Require(picker->GetEntry(0).label == "char-backup (New)" && picker->GetEntry(0).detail == "9"
        && picker->GetEntry(1).label == "Previous servers",
        "the character-server picker did not reveal the next page");
    picker->OnLBtnDown(picker->m_x + 20, picker->m_y + 36);
    Require(transitionMode.NextSubMode() == CLoginMode::LoginSubMode_ConnectChar && !connection->IsOpen(),
        "the character-server picker did not confirm the selected endpoint");
    transitionMode.OnRun();
    Require(connection->IsOpen() && LoginModeReplayAccess::IsConnected(transitionMode),
        "accepted 0x0069 character-server endpoint did not establish the production connection");
    Require(SelectSocket(charListener.value, true, false,
            std::chrono::duration_cast<std::chrono::milliseconds>(kTimeout)) > 0,
        "accepted 0x0069 endpoint did not reach the mock character server");
    SocketOwner acceptedChar(accept(charListener.value, nullptr, nullptr));
    Require(acceptedChar.value != INVALID_SOCKET,
        "accepted 0x0069 endpoint did not produce a mock character-server socket");
    const std::vector<u8> expectedEnter{
        0x65, 0x00, 0x88, 0x77, 0x66, 0x55, 0x44, 0x33, 0x22,
        0x11, 0xdd, 0xcc, 0xbb, 0xaa, 0x00, 0x00, 0x01};
    const std::vector<u8> capturedEnter = ReceiveExactSocket(acceptedChar.value, expectedEnter.size());
    Require(capturedEnter == expectedEnter,
        "accepted 0x0069 endpoint did not send the selected-source 17-byte CA_ENTER frame");
    Require(SelectSocket(unselectedListener.value, true, false, std::chrono::milliseconds(25)) == 0,
        "the character-server chooser also connected to the unselected first server");
    Require(g_windowMgr.GetLoginStatus() == "Login: waiting for character list...",
        "accepted 0x0069 endpoint did not enter the character-list wait state");
    std::vector<u8> roster(4 + 24, 0);
    std::copy_n(expectedEnter.begin() + 2, 4, roster.begin());
    roster[4] = 0x6b;
    roster[6] = 24;
    Require(send(acceptedChar.value, reinterpret_cast<const char*>(roster.data()),
        static_cast<int>(roster.size()), 0) == static_cast<int>(roster.size()),
        "chosen character server could not send the raw AID and empty roster");
    WaitKernelPending(PacketStreamReplayAccess::Native(*connection), roster.size());
    transitionMode.OnRun();
    Require(transitionMode.NextSubMode() == CLoginMode::LoginSubMode_CharSelect && transitionMode.GetCharCount() == 0,
        "chosen character server did not advance from its raw AID into the roster");
    transitionMode.OnRun();
    Require(g_windowMgr.m_selectCharWnd && g_windowMgr.m_selectCharWnd->m_show,
        "the selected character server's roster did not open the character chooser");
    connection->Disconnect();
    g_windowMgr.RemoveAllWindows();
    SkillPacketReplayAccess::Restore(restoreMode.mode, restoreMode.type);
    std::cout << "{\"case_id\":\"login_accept_to_char_server_transition\",\"contract_id\":\"PK44.LOGIN-REPLIES\",\"fixture_id\":\"PK44-0069-accept-to-0065-loopback-transition\",\"production_entry\":\"CRagConnection::RecvPacket -> CLoginMode::PollNetwork -> OnAcceptLogin -> OnChangeState(ConnectChar) -> Connect/SendPacket\",\"login_frame_hex\":\"" << Hex(transitionPacket) << "\",\"char_enter_expected_hex\":\"" << Hex(expectedEnter) << "\",\"char_enter_captured_hex\":\"" << Hex(capturedEnter) << "\",\"server_endpoint_from_0069_reached\":true,\"char_server_connected\":true,\"character_list_wait_status\":true,\"visible_acceptance_ui_not_verified\":true,\"network_scope\":\"loopback mock char server only\",\"outcome\":\"PASS\"}\n";

    std::vector<u8> partialRecordPacket(packet.begin(), packet.begin() + kAcceptLoginPrefixLength + kServerRecordLength);
    partialRecordPacket.push_back(0xee);
    partialRecordPacket[2] = static_cast<u8>(partialRecordPacket.size() & 0xff);
    partialRecordPacket[3] = static_cast<u8>(partialRecordPacket.size() >> 8);
    const u32 acceptedAuthCode = g_session.m_authCode;
    const u32 acceptedAid = g_session.m_aid;
    connection->Disconnect();
    LoopbackPeer malformedPeer(*connection);
    LoginModeReplayAccess malformedMode;
    LoginModeReplayAccess::PrepareHandshakeOnly(malformedMode);
    LoginModeReplayAccess::SetStatus(malformedMode, "Login: awaiting malformed replay packet.");
    malformedPeer.Send(partialRecordPacket);
    const std::string malformedStatus = "Login error: malformed AC_ACCEPT_LOGIN server list.";
    const auto malformedDeadline = Clock::now() + kTimeout;
    while (g_windowMgr.GetLoginStatus() != malformedStatus && Clock::now() < malformedDeadline) {
        LoginModeReplayAccess::RunPollNetwork(malformedMode);
        if (g_windowMgr.GetLoginStatus() != malformedStatus) {
            std::this_thread::sleep_for(std::chrono::milliseconds(1));
        }
    }
    Require(g_windowMgr.GetLoginStatus() == malformedStatus
            && !connection->IsOpen()
            && malformedMode.NextSubMode() == CLoginMode::LoginSubMode_Login
            && LoginModeReplayAccess::MalformedAcceptLoginClearedList(malformedMode)
            && LoginModeReplayAccess::HandshakeCleared(malformedMode),
        "0x0069 partial server record was not rejected with cleared pending/list state");
    Require(g_session.m_authCode == acceptedAuthCode && g_session.m_aid == acceptedAid,
        "0x0069 malformed response overwrote accepted session credentials");
    connection->Disconnect();

    std::cout << "{\"case_id\":\"login_accept_reply\",\"contract_id\":\"PK44.LOGIN-REPLIES\",\"fixture_id\":\"PK44-0069-accept-login-two-servers-selected-source\",\"production_entry\":\"CRagConnection::RecvPacket -> CLoginMode::PollNetwork -> OnAcceptLogin\",\"frame_length\":" << packet.size() << ",\"opcode\":\"0x0069\",\"prefix_length\":47,\"server_record_length\":32,\"server_record_count\":2,\"input_frame_hex\":\"" << Hex(packet) << "\",\"auth_code\":287454020,\"account_id\":1432778632,\"login_id2\":2864434397,\"raw_sex\":11,\"normalized_sex\":1,\"first_server\":{\"ip_bytes_hex\":\"c0a8010a\",\"port\":6121,\"name\":\"char-main\",\"users\":3,\"type\":4660,\"new_flag\":2},\"second_server\":{\"ip_bytes_hex\":\"cb007107\",\"port\":6122,\"name\":\"char-backup\",\"users\":9,\"type\":22136,\"new_flag\":1},\"selected_server_index\":0,\"multiple_servers_preserved\":true,\"transitions_to_connect_char\":true,\"login_handshake_cleared\":true,\"production_framing_dispatch\":true,\"visible_ui_and_socket_connect_not_exercised\":true,\"outcome\":\"PASS\"}\n";
    std::cout << "{\"case_id\":\"login_accept_reply_partial_server_record\",\"contract_id\":\"PK44.LOGIN-REPLIES\",\"fixture_id\":\"PK44-0069-reject-partial-server-record\",\"production_entry\":\"CRagConnection::RecvPacket -> CLoginMode::PollNetwork -> OnAcceptLogin\",\"frame_length\":" << partialRecordPacket.size() << ",\"opcode\":\"0x0069\",\"prefix_length\":47,\"server_record_length\":32,\"complete_record_count\":1,\"partial_tail_bytes\":1,\"input_frame_hex\":\"" << Hex(partialRecordPacket) << "\",\"malformed_status\":\"" << malformedStatus << "\",\"returns_to_login\":true,\"server_list_cleared\":true,\"handshake_cleared\":true,\"session_credentials_preserved\":true,\"production_framing_dispatch\":true,\"outcome\":\"PASS\"}\n";

    constexpr size_t kServerRecordCapacity = 100;
    std::vector<u8> oversizedPacket(kAcceptLoginPrefixLength + kServerRecordLength * (kServerRecordCapacity + 1), 0);
    oversizedPacket[0] = 0x69;
    oversizedPacket[1] = 0x00;
    oversizedPacket[2] = static_cast<u8>(oversizedPacket.size() & 0xff);
    oversizedPacket[3] = static_cast<u8>(oversizedPacket.size() >> 8);
    connection->Disconnect();
    LoopbackPeer oversizedPeer(*connection);
    LoginModeReplayAccess oversizedMode;
    LoginModeReplayAccess::PrepareHandshakeOnly(oversizedMode);
    LoginModeReplayAccess::SetStatus(oversizedMode, "Login: awaiting oversized replay packet.");
    oversizedPeer.Send(oversizedPacket);
    const std::string oversizedStatus = "Login error: too many AC_ACCEPT_LOGIN server records.";
    const auto oversizedDeadline = Clock::now() + kTimeout;
    while (g_windowMgr.GetLoginStatus() != oversizedStatus && Clock::now() < oversizedDeadline) {
        LoginModeReplayAccess::RunPollNetwork(oversizedMode);
        if (g_windowMgr.GetLoginStatus() != oversizedStatus) {
            std::this_thread::sleep_for(std::chrono::milliseconds(1));
        }
    }
    Require(g_windowMgr.GetLoginStatus() == oversizedStatus
            && !connection->IsOpen()
            && oversizedMode.NextSubMode() == CLoginMode::LoginSubMode_Login
            && LoginModeReplayAccess::MalformedAcceptLoginClearedList(oversizedMode)
            && LoginModeReplayAccess::HandshakeCleared(oversizedMode),
        "0x0069 server list beyond the 100-entry client capacity was not rejected");
    Require(g_session.m_authCode == acceptedAuthCode && g_session.m_aid == acceptedAid,
        "0x0069 oversized response overwrote accepted session credentials");
    connection->Disconnect();
    std::cout << "{\"case_id\":\"login_accept_reply_over_capacity_server_list\",\"contract_id\":\"PK44.LOGIN-REPLIES\",\"fixture_id\":\"PK44-0069-reject-101-server-records\",\"production_entry\":\"CRagConnection::RecvPacket -> CLoginMode::PollNetwork -> OnAcceptLogin\",\"frame_length\":" << oversizedPacket.size() << ",\"opcode\":\"0x0069\",\"prefix_length\":47,\"server_record_length\":32,\"client_capacity\":100,\"record_count\":101,\"malformed_status\":\"" << oversizedStatus << "\",\"returns_to_login\":true,\"server_list_cleared\":true,\"handshake_cleared\":true,\"session_credentials_preserved\":true,\"production_framing_dispatch\":true,\"outcome\":\"PASS\"}\n";
}

void LoginAcceptCharacterListReplay()
{
    SetCase("login_accept_character_list", "PK44.CHAR-LIST-ENTRY", "PK44-006b-two-character-records-selected-source", "CRagConnection::RecvPacket -> CLoginMode::PollNetwork -> OnAcceptChar");
    constexpr size_t kHeaderLength = 24;
    constexpr size_t kCharacterRecordLength = 108;
    constexpr size_t kCharacterRecordCount = 2;
    constexpr size_t kPacketLength = kHeaderLength + kCharacterRecordLength * kCharacterRecordCount;
    std::vector<u8> packet(kPacketLength, 0);
    packet[0] = 0x6b;
    packet[1] = 0x00;
    packet[2] = static_cast<u8>(kPacketLength & 0xff);
    packet[3] = static_cast<u8>(kPacketLength >> 8);
    u8* const record = packet.data() + kHeaderLength;
    const auto PutU32Le = [record](size_t offset, u32 value) {
        record[offset] = static_cast<u8>(value & 0xff);
        record[offset + 1] = static_cast<u8>((value >> 8) & 0xff);
        record[offset + 2] = static_cast<u8>((value >> 16) & 0xff);
        record[offset + 3] = static_cast<u8>((value >> 24) & 0xff);
    };
    PutU32Le(0, 0x12345678u);
    record[52] = 7; // selected server job
    record[70] = 18; // selected server headpalette
    std::memcpy(record + 74, "RuneA", 5);
    record[98] = 10;
    record[99] = 20;
    record[100] = 30;
    record[101] = 40;
    record[102] = 50;
    record[103] = 60;
    record[104] = 7; // selected server's 16-bit CharNum
    record[106] = 18; // selected server's 16-bit hairColor
    u8* const secondRecord = record + kCharacterRecordLength;
    secondRecord[0] = 0x21;
    secondRecord[1] = 0x43;
    secondRecord[2] = 0x65;
    secondRecord[3] = 0x87; // GID 0x87654321
    secondRecord[52] = 8;
    secondRecord[70] = 9;
    std::memcpy(secondRecord + 74, "RuneB", 5);
    secondRecord[104] = 3;
    secondRecord[106] = 7;
    constexpr size_t kSelectedRosterCapacity = 9;
    auto fullRoster = packet;
    fullRoster.resize(kHeaderLength + kCharacterRecordLength * kSelectedRosterCapacity, 0);
    fullRoster[2] = static_cast<u8>(fullRoster.size() & 0xff);
    fullRoster[3] = static_cast<u8>(fullRoster.size() >> 8);
    size_t recordIndex = kCharacterRecordCount;
    for (u8 slot : {0, 1, 2, 4, 5, 6, 8}) {
        u8* const additionalRecord = fullRoster.data() + kHeaderLength + recordIndex * kCharacterRecordLength;
        additionalRecord[0] = 100 + slot;
        additionalRecord[52] = 7;
        std::memcpy(additionalRecord + 74, "Spare", 5);
        additionalRecord[104] = slot;
        ++recordIndex;
    }

    CRagConnection* const connection = CRagConnection::instance();
    const auto awaitReply = [](LoginModeReplayAccess& replayMode, LoopbackPeer& peer,
                               const std::vector<u8>& frame, const char* expectedStatus) {
        LoginModeReplayAccess::SetStatus(replayMode, "Login: awaiting replay packet.");
        peer.Send(frame);
        const auto deadline = Clock::now() + kTimeout;
        while (g_windowMgr.GetLoginStatus() != expectedStatus && Clock::now() < deadline) {
            LoginModeReplayAccess::RunPollNetwork(replayMode);
            if (g_windowMgr.GetLoginStatus() != expectedStatus) {
                std::this_thread::sleep_for(std::chrono::milliseconds(1));
            }
        }
        Require(g_windowMgr.GetLoginStatus() == expectedStatus,
            "production PollNetwork did not frame and dispatch the expected login response");
    };
    const auto receiveThroughPollNetwork = [&](LoginModeReplayAccess& replayMode, const std::vector<u8>& frame,
                                               const char* expectedStatus, bool expectDisconnect = false) {
        connection->Disconnect();
        LoopbackPeer peer(*connection);
        awaitReply(replayMode, peer, frame, expectedStatus);
        if (expectDisconnect) Require(!connection->IsOpen(), "invalid character reply left the socket open");
        connection->Disconnect();
    };

    LoginModeReplayAccess mode;
    connection->Disconnect();
    {
        LoopbackPeer peer(*connection);
        mode.AwaitCharacterListForReplay();
        awaitReply(mode, peer, fullRoster, "Login: character list received from char server.");
        Require(LoginModeReplayAccess::AcceptedCharacterListFieldsMatch(mode, kSelectedRosterCapacity),
            "selected-source 0x006B did not preserve the full roster and the checked character fields");
        Require(LoginModeReplayAccess::FirstCharacterSelected(mode),
            "selected-source 0x006B response did not select the first character by default");
        Require(mode.NextSubMode() == CLoginMode::LoginSubMode_CharSelect,
            "0x006B character response did not transition to CharSelect");
        Require(g_windowMgr.GetLoginStatus() == "Login: character list received from char server.",
            "0x006B character response status differs from expected");

        struct RestoreLoginMode {
            CMode* mode = SkillPacketReplayAccess::Current();
            int type = SkillPacketReplayAccess::CurrentType();
            ~RestoreLoginMode() {
                g_windowMgr.RemoveAllWindows();
                SkillPacketReplayAccess::Restore(mode, type);
            }
        } restore;
        SkillPacketReplayAccess::Restore(&mode, 0);
        mode.EnterPendingSubModeForReplay();
        auto* chooser = g_windowMgr.m_selectCharWnd;
        Require(chooser && chooser->m_show != 0, "0x006B did not open the native character chooser");
        Require(!mode.CanRenameCharacter(0), "the selected 20080910 record enabled rename without an eligibility word");
        chooser->SetInitialSelection(4);
        chooser->OnKeyDown(VK_NEXT);
        UISelectCharWnd::VisibleSlotDisplay slot;
        Require(chooser->GetCurrentPage() == 2 && chooser->GetVisibleSlotDisplay(1, &slot)
            && slot.slotNumber == 7 && slot.selected && slot.occupied && slot.name == "RuneA",
            "local paging did not project the occupied slot from the 0x006B snapshot");
        chooser->OnKeyDown(VK_RIGHT);
        Require(chooser->GetVisibleSlotDisplay(2, &slot) && slot.slotNumber == 8
            && slot.selected && slot.occupied && slot.name == "Spare",
            "local paging did not retain the last selected-profile slot");
        Require(SelectSocket(peer.peer.value, true, false, std::chrono::milliseconds(50)) == 0,
            "local character paging unexpectedly sent a request to the character server");

        chooser->OnKeyDown(VK_F5);
        Require(peer.ReceiveExact(2) == std::vector<u8>({0xa1, 0x09}),
            "explicit roster refresh did not use the selected character connection");
        std::vector<u8> refreshPage{0x9d, 0x09, 0x48, 0x01};
        refreshPage.insert(refreshPage.end(), fullRoster.end() - 3 * kCharacterRecordLength, fullRoster.end());
        peer.Send(refreshPage);
        LoginModeReplayAccess::RunPollNetwork(mode);
        Require(mode.GetCharCount() == 9, "three-record roster became visible before the terminator");
        chooser->OnKeyDown(VK_F5);
        Require(SelectSocket(peer.peer.value, true, false, std::chrono::milliseconds(50)) == 0,
            "roster refresh sent a second request before the terminator");
        awaitReply(mode, peer, {0x9d, 0x09, 0x04, 0x00}, "Login: character list refreshed.");
        Require(mode.GetCharCount() == 3 && chooser->GetSelectedSlotNumber() == 8
            && chooser->GetVisibleSlotDisplay(2, &slot) && slot.occupied && slot.name == "Spare",
            "roster refresh did not atomically update the chooser and retain its selected slot");

        chooser->OnKeyDown('M');
        chooser->OnKeyDown(VK_LEFT);
        chooser->OnKeyDown(VK_ESCAPE);
        Require(SelectSocket(peer.peer.value, true, false, std::chrono::milliseconds(50)) == 0,
            "canceling the pending destination transmitted a slot move");
        chooser->SetInitialSelection(8);
        chooser->OnKeyDown('M');
        chooser->OnKeyDown(VK_LEFT);
        chooser->OnKeyDown(VK_RETURN);
        Require(peer.ReceiveExact(8) == std::vector<u8>({0xd4, 0x08, 8, 0, 7, 0, 0, 0}),
            "move to an empty slot did not send the selected slot pair");
        awaitReply(mode, peer, {0xd5, 0x08, 8, 0, 1, 0, 1, 0},
            "Login: the server declined the character slot move.");
        Require(mode.GetCharInfo()[2].GID == 108 && mode.GetCharInfo()[2].CharNum == 8,
            "slot move rejection changed the roster");

        chooser->SetInitialSelection(6);
        chooser->OnKeyDown('M');
        chooser->SetInitialSelection(8);
        chooser->OnKeyDown(VK_RETURN);
        Require(peer.ReceiveExact(8) == std::vector<u8>({0xd4, 0x08, 6, 0, 8, 0, 0, 0}),
            "explicit swap did not send both occupied slots");
        awaitReply(mode, peer, {0xd5, 0x08, 8, 0, 0, 0, 0, 0},
            "Login: waiting for the updated character roster.");
        Require(mode.GetCharInfo()[1].CharNum == 6 && mode.GetCharInfo()[2].CharNum == 8,
            "slot move acknowledgement optimistically changed the roster");
        chooser->OnKeyDown(VK_RETURN);
        Require(mode.NextSubMode() == -1, "chooser started character entry before the authoritative roster");
        std::vector<u8> swappedRoster(kHeaderLength, 0);
        swappedRoster.insert(swappedRoster.end(), refreshPage.begin() + 4, refreshPage.end());
        swappedRoster[0] = 0x6b;
        swappedRoster[2] = static_cast<u8>(swappedRoster.size());
        swappedRoster[3] = static_cast<u8>(swappedRoster.size() >> 8);
        swappedRoster[kHeaderLength + kCharacterRecordLength + 104] = 8;
        swappedRoster[kHeaderLength + 2 * kCharacterRecordLength + 104] = 6;
        awaitReply(mode, peer, swappedRoster, "Login: character slot moved.");
        Require(chooser->GetSelectedSlotNumber() == 8 && mode.GetCharInfo()[1].GID == 106
            && mode.GetCharInfo()[1].CharNum == 8 && mode.GetCharInfo()[2].CharNum == 6,
            "authoritative roster did not publish the swap and preserve the moved selection");

        chooser->OnKeyDown(VK_RETURN);
        Require(mode.NextSubMode() == CLoginMode::LoginSubMode_SelectChar,
            "native chooser did not schedule the selected occupied slot");
        mode.EnterPendingSubModeForReplay();
        Require(peer.ReceiveExact(3) == std::vector<u8>({0x66, 0x00, 0x08}),
            "native chooser did not send the selected slot on the original character connection");
        std::cout << "{\"case_id\":\"login_legacy_chooser_paging\",\"contract_id\":\"PK44.CHAR-LIST-ENTRY\","
                     "\"fixture_id\":\"PK44-006b-native-chooser-to-0066\",\"slot\":8,\"record_count\":9,"
                     "\"page_navigation_network_silent\":true,\"selection_frame_hex\":\"660008\",\"outcome\":\"PASS\"}\n";
    }
    connection->Disconnect();

    {
        LoginModeReplayAccess renameMode;
        struct RestoreRenameFixture {
            int version = g_version;
            ServiceType service = g_serviceType;
            u32 aid = g_session.m_aid, authCode = g_session.m_authCode, userLevel = g_session.m_userLevel;
            int sex = g_session.m_sex;
            std::string away = g_session.m_strAutoMSG;
            CMode* mode = SkillPacketReplayAccess::Current();
            int type = SkillPacketReplayAccess::CurrentType();
            ~RestoreRenameFixture() {
                g_windowMgr.RemoveAllWindows();
                g_version = version;
                g_serviceType = service;
                g_session.m_aid = aid;
                g_session.m_authCode = authCode;
                g_session.m_userLevel = userLevel;
                g_session.m_sex = sex;
                g_session.m_strAutoMSG = std::move(away);
                SkillPacketReplayAccess::Restore(mode, type);
            }
        } restore;
        g_version = 20100623;
        g_serviceType = ServiceAmerica;
        constexpr size_t header = 27, record = 112;
        std::vector<u8> renameRoster(header + 2 * record, 0);
        renameRoster[0] = 0x6b;
        renameRoster[2] = static_cast<u8>(renameRoster.size());
        const std::array<u8, 4> cid{0x78, 0x56, 0x34, 0x12};
        std::copy(cid.begin(), cid.end(), renameRoster.begin() + header);
        renameRoster[header + 44] = 1; // 65,536 HP saturates for the legacy display.
        std::memcpy(renameRoster.data() + header + 78, "Old Name", 8);
        renameRoster[header + 108] = 2;
        renameRoster[header + record] = 99;
        renameRoster[header + record + 108] = 3;
        renameRoster[header + record + 110] = 1; // The used rename allowance closes the action.

        SocketOwner listener(socket(AF_INET, SOCK_STREAM, IPPROTO_TCP));
        sockaddr_in endpoint{};
        endpoint.sin_family = AF_INET;
        endpoint.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
        Require(listener.value != INVALID_SOCKET && bind(listener.value, reinterpret_cast<sockaddr*>(&endpoint), sizeof(endpoint)) == 0
            && listen(listener.value, 1) == 0, "20100623 character listener setup failed");
        socklen_t addressSize = sizeof(endpoint);
        Require(getsockname(listener.value, reinterpret_cast<sockaddr*>(&endpoint), &addressSize) == 0,
            "20100623 character listener port query failed");
        const u16 port = ntohs(endpoint.sin_port);
        LoopbackPeer account(*connection);
        renameMode.SetLoginPhaseForReplay(CLoginMode::LoginSubMode_ConnectAccount);
        char username[] = "roster-fixture";
        char password[] = "fixture-password";
        renameMode.SendMsg(CLoginMode::LoginMsg_SetUserId, reinterpret_cast<msgparam_t>(username), 0, 0);
        renameMode.SendMsg(CLoginMode::LoginMsg_SetPassword, reinterpret_cast<msgparam_t>(password), 0, 0);
        LoginModeReplayAccess::RunPlainAccountLogin(renameMode);
        const auto accountRequest = account.ReceiveExact(55);
        Require(accountRequest[0] == 0x64 && accountRequest[1] == 0
            && accountRequest[2] == static_cast<u8>(g_version) && accountRequest[3] == static_cast<u8>(g_version >> 8)
            && accountRequest[4] == static_cast<u8>(g_version >> 16) && accountRequest[5] == static_cast<u8>(g_version >> 24),
            "ordinary account login did not carry the alternate login date");
        std::vector<u8> acceptAccount(79, 0);
        acceptAccount[0] = 0x69;
        acceptAccount[2] = static_cast<u8>(acceptAccount.size());
        const std::array<u8, 4> aid{0x40, 0x30, 0x20, 0x10};
        std::copy(aid.begin(), aid.end(), acceptAccount.begin() + 8);
        acceptAccount[47] = 127;
        acceptAccount[50] = 1;
        acceptAccount[51] = static_cast<u8>(port);
        acceptAccount[52] = static_cast<u8>(port >> 8);
        awaitReply(renameMode, account, acceptAccount, "Login: account accepted by server.");
        SkillPacketReplayAccess::Restore(&renameMode, 0);
        renameMode.EnterPendingSubModeForReplay();
        Require(SelectSocket(listener.value, true, false, std::chrono::duration_cast<std::chrono::milliseconds>(kTimeout)) > 0,
            "accepted account endpoint did not start the alternate character connection");
        LoopbackPeer peer(accept(listener.value, nullptr, nullptr));
        const auto charEnter = peer.ReceiveExact(17);
        Require(charEnter[0] == 0x65 && charEnter[1] == 0 && std::equal(aid.begin(), aid.end(), charEnter.begin() + 2),
            "alternate character connection did not use the accepted account identity");
        std::vector<u8> echoedRoster(aid.begin(), aid.end());
        echoedRoster.insert(echoedRoster.end(), renameRoster.begin(), renameRoster.end());
        const std::vector<u8> blockListEmpty{0x0d, 0x02, 4, 0};
        echoedRoster.insert(echoedRoster.end(), blockListEmpty.begin(), blockListEmpty.end());
        awaitReply(renameMode, peer, echoedRoster, "Login: character list received from char server.");
        renameMode.EnterPendingSubModeForReplay();
        auto* chooser = g_windowMgr.m_selectCharWnd;
        Require(chooser && renameMode.CanRenameCharacter(0) && !renameMode.CanRenameCharacter(1)
            && renameMode.GetCharInfo()[0].hp == 32767,
            "20100623 roster did not decode the wide HP and authoritative rename flag");

        std::vector<u8> blocked(28, 0);
        std::copy_n(blockListEmpty.begin(), 2, blocked.begin());
        blocked[2] = static_cast<u8>(blocked.size());
        const std::array<u8, 4> blockedCharacter{0x78, 0x56, 0x34, 0x12};
        std::copy(blockedCharacter.begin(), blockedCharacter.end(), blocked.begin() + 4);
        constexpr char blockedUntil[] = "2030-01-02 03:04:05";
        std::memcpy(blocked.data() + 8, blockedUntil, sizeof(blockedUntil));
        peer.Send(blocked);
        WaitKernelPending(PacketStreamReplayAccess::Native(*connection), blocked.size());
        LoginModeReplayAccess::RunPollNetwork(renameMode);
        Require(renameMode.SendMsg(CLoginMode::LoginMsg_SelectCharacter, 0, 0, 0) == 0
            && g_windowMgr.GetLoginStatus() == "Login: this character is blocked until 2030-01-02 03:04:05."
            && renameMode.NextSubMode() == -1,
            "020D did not keep the chooser open for the blocked character");
        const std::vector<u8> malformedBlockList{0x0d, 0x02, 5, 0, 0};
        peer.Send(malformedBlockList);
        WaitKernelPending(PacketStreamReplayAccess::Native(*connection), malformedBlockList.size());
        LoginModeReplayAccess::RunPollNetwork(renameMode);
        Require(renameMode.SendMsg(CLoginMode::LoginMsg_SelectCharacter, 0, 0, 0) == 0,
            "the malformed 020D snapshot removed an existing character block");
        renameMode.requestedRename = "  Rune   New ";
        chooser->SetInitialSelection(3);
        chooser->OnKeyDown('R');
        Require(SelectSocket(peer.peer.value, true, false, std::chrono::milliseconds(50)) == 0,
            "ineligible character emitted a rename validation request");
        chooser->SetInitialSelection(2);
        std::vector<u8> expectedValidation{0x8d, 0x02, 0x40, 0x30, 0x20, 0x10, 0x78, 0x56, 0x34, 0x12};
        expectedValidation.insert(expectedValidation.end(), {'R','u','n','e',' ','N','e','w'});
        expectedValidation.resize(34, 0);
        chooser->OnKeyDown('R');
        Require(peer.ReceiveExact(34) == expectedValidation, "rename validation request used the wrong account, character or normalized name");
        awaitReply(renameMode, peer, {0x8e, 2, 1, 0}, "Login: character rename canceled.");
        Require(renameMode.confirmedRename == "Rune New"
            && SelectSocket(peer.peer.value, true, false, std::chrono::milliseconds(50)) == 0,
            "canceling the server-validated name emitted a commit");

        renameMode.confirmRename = true;
        chooser->OnKeyDown('R');
        Require(peer.ReceiveExact(34) == expectedValidation, "rename retry did not revalidate its own proposed name");
        awaitReply(renameMode, peer, {0x8e, 2, 0, 0}, "Login: the server rejected the proposed name.");
        Require(SelectSocket(peer.peer.value, true, false, std::chrono::milliseconds(50)) == 0,
            "a rejected name emitted a commit");
        chooser->OnKeyDown('R');
        Require(peer.ReceiveExact(34) == expectedValidation, "a rejected name kept the request in flight");
        awaitReply(renameMode, peer, {0x8e, 2, 1, 0}, "Login: waiting for the character rename.");
        Require(peer.ReceiveExact(6) == std::vector<u8>({0x8f, 2, 0x78, 0x56, 0x34, 0x12})
            && std::memcmp(renameMode.GetCharInfo()[0].name, "Old Name", 8) == 0,
            "confirmed commit used the wrong character or changed the roster before the server result");
        awaitReply(renameMode, peer, {0x90, 2, 6, 0}, "Login: this server requires leaving the party before renaming.");
        Require(std::memcmp(renameMode.GetCharInfo()[0].name, "Old Name", 8) == 0 && renameMode.CanRenameCharacter(0),
            "commit refusal changed the name or locally consumed the allowance");
        chooser->OnKeyDown('R');
        Require(peer.ReceiveExact(34) == expectedValidation, "commit refusal did not allow a fresh validation");
        awaitReply(renameMode, peer, {0x8e, 2, 1, 0}, "Login: waiting for the character rename.");
        Require(peer.ReceiveExact(6) == std::vector<u8>({0x8f, 2, 0x78, 0x56, 0x34, 0x12}),
            "rename retry did not commit the same character after a fresh check");
        awaitReply(renameMode, peer, {0x90, 2, 0, 0}, "Login: character renamed.");
        Require(std::memcmp(renameMode.GetCharInfo()[0].name, "Rune New", 8) == 0 && !renameMode.CanRenameCharacter(0),
            "rename success failed to publish the name and consume eligibility");
        Require(renameMode.SendMsg(CLoginMode::LoginMsg_RequestMakeCharacter, 1, 0, 0) != 0,
            "alternate roster could not open normal character creation");
        renameMode.EnterPendingSubModeForReplay();
        Require(renameMode.SendMsg(CLoginMode::LoginMsg_CreateCharacter, 0, 0, 0) != 0,
            "alternate roster could not submit the classic creation frame");
        const auto make = peer.ReceiveExact(37);
        Require(make[0] == 0x67 && make[1] == 0 && make[32] == 1,
            "alternate roster character creation changed the classic request or selected slot");
        std::vector<u8> created(2 + record, 0);
        created[0] = 0x6d;
        created[2] = 77;
        std::memcpy(created.data() + 2 + 78, "New Character", 13);
        created[2 + 108] = 1;
        created[2 + 110] = 1;
        peer.Send({created.begin(), created.begin() + 110});
        WaitKernelPending(PacketStreamReplayAccess::Native(*connection), 110);
        LoginModeReplayAccess::RunPollNetwork(renameMode);
        Require(renameMode.GetCharCount() == 2 && renameMode.NextSubMode() == -1 && connection->IsOpen(),
            "alternate character creation consumed the shorter 20080910 reply boundary");
        awaitReply(renameMode, peer, {created.begin() + 110, created.end()}, "Login: character created successfully.");
        renameMode.EnterPendingSubModeForReplay();
        Require(renameMode.GetCharCount() == 3 && renameMode.GetCharInfo()[2].GID == 77
            && renameMode.GetCharInfo()[2].CharNum == 1 && !renameMode.CanRenameCharacter(2),
            "alternate creation failed to preserve the complete record and eligibility");
        peer.Send(blockListEmpty);
        WaitKernelPending(PacketStreamReplayAccess::Native(*connection), blockListEmpty.size());
        LoginModeReplayAccess::RunPollNetwork(renameMode);
        Require(renameMode.SendMsg(CLoginMode::LoginMsg_SelectCharacter, 0, 0, 0) != 0,
            "the authoritative empty 020D snapshot did not clear the block");
        renameMode.EnterPendingSubModeForReplay();
        Require(peer.ReceiveExact(3) == std::vector<u8>({0x66, 0, 2}),
            "clearing the block did not recover character selection");
        std::cout << "{\"case_id\":\"login_20100623_eligible_character_rename\",\"contract_id\":\"PK44.CHAR-RENAME\","
                     "\"eligibility_gated\":true,\"validation_rejection\":true,\"confirmation_cancel\":true,"
                     "\"commit_refusal\":true,\"confirmed_name_updated\":true,"
                     "\"account_to_roster\":true,\"wide_creation_reply\":true,\"block_snapshot\":true,\"outcome\":\"PASS\"}\n";
        connection->Disconnect();
    }

    std::vector<u8> emptyPacket(kHeaderLength, 0);
    emptyPacket[0] = 0x6b;
    emptyPacket[1] = 0x00;
    emptyPacket[2] = static_cast<u8>(kHeaderLength);
    LoginModeReplayAccess emptyMode;
    receiveThroughPollNetwork(emptyMode, emptyPacket, "Login: no characters on account.");
    Require(emptyMode.GetCharCount() == 0
            && emptyMode.NextSubMode() == CLoginMode::LoginSubMode_CharSelect
            && g_windowMgr.GetLoginStatus() == "Login: no characters on account.",
        "valid selected-source empty 0x006B response did not enter empty character selection state");

    std::vector<u8> partialRecordPacket(kHeaderLength + kCharacterRecordLength + 1, 0);
    partialRecordPacket[0] = 0x6b;
    partialRecordPacket[2] = static_cast<u8>(partialRecordPacket.size() & 0xff);
    partialRecordPacket[3] = static_cast<u8>(partialRecordPacket.size() >> 8);
    LoginModeReplayAccess partialRecordMode;
    receiveThroughPollNetwork(partialRecordMode, partialRecordPacket,
        "Login error: unsupported char-list packet layout.");
    Require(partialRecordMode.GetCharCount() == 0
            && partialRecordMode.NextSubMode() == CLoginMode::LoginSubMode_Login,
        "0x006B partial-record layout did not clear the list and return to Login");

    constexpr size_t kClientCharacterCapacity = 12;
    std::vector<u8> overCapacityPacket(kHeaderLength + kCharacterRecordLength * (kClientCharacterCapacity + 1), 0);
    overCapacityPacket[0] = 0x6b;
    overCapacityPacket[2] = static_cast<u8>(overCapacityPacket.size() & 0xff);
    overCapacityPacket[3] = static_cast<u8>(overCapacityPacket.size() >> 8);
    LoginModeReplayAccess overCapacityMode;
    receiveThroughPollNetwork(overCapacityMode, overCapacityPacket,
        "Login error: too many character records in char-list response.");
    Require(overCapacityMode.GetCharCount() == 0
            && overCapacityMode.NextSubMode() == CLoginMode::LoginSubMode_Login,
        "0x006B record count beyond client capacity was not rejected and cleared");

    const auto rejectListRecord = [&](size_t offset, u8 value) {
        auto invalid = packet;
        invalid[offset] = value;
        LoginModeReplayAccess invalidMode;
        receiveThroughPollNetwork(invalidMode, invalid,
            "Login error: invalid character identity or slot in character list.", true);
        Require(invalidMode.GetCharCount() == 0
            && invalidMode.NextSubMode() == CLoginMode::LoginSubMode_Login, "invalid 0x006B record published a partial list");
    };
    rejectListRecord(kHeaderLength + kCharacterRecordLength + 104, 7); // Duplicate slot.
    rejectListRecord(kHeaderLength + 104, 12); // Outside the representable slot range.
    rejectListRecord(kHeaderLength + 105, 1); // Wire slot 263 must not alias slot 7.

    std::vector<u8> makePacket(sizeof(PACKET_HC_ACCEPT_MAKECHAR), 0);
    makePacket[0] = 0x6d;
    std::memcpy(makePacket.data() + sizeof(u16), record, kCharacterRecordLength);
    LoginModeReplayAccess createMode;
    createMode.ExpectCreationReplyForReplay(7);
    receiveThroughPollNetwork(createMode, makePacket, "Login: character created successfully.");
    Require(LoginModeReplayAccess::AcceptedCharacterFieldsMatch(createMode),
        "selected-source 0x006D slot/hair-color values were not translated into the client character record");
    Require(createMode.NextSubMode() == CLoginMode::LoginSubMode_CharSelect,
        "0x006D character creation response did not transition to CharSelect");
    Require(g_windowMgr.GetLoginStatus() == "Login: character created successfully.",
        "0x006D character creation status differs from expected");
    createMode.EnterPendingSubModeForReplay();
    Require(g_windowMgr.m_selectCharWnd && g_windowMgr.m_selectCharWnd->m_show
            && g_windowMgr.m_selectCharWnd->GetSelectedSlotNumber() == 7,
        "0x006D did not focus the server-confirmed character slot");
    g_windowMgr.RemoveAllWindows();

    auto aliasedResult = makePacket;
    aliasedResult[sizeof(u16) + 105] = 1;
    LoginModeReplayAccess aliasedMode;
    aliasedMode.ExpectCreationReplyForReplay(7);
    receiveThroughPollNetwork(aliasedMode, aliasedResult,
        "Login: unexpected character creation result. Sign in again to refresh the character list.", true);
    Require(aliasedMode.GetCharCount() == 0 && aliasedMode.NextSubMode() == CLoginMode::LoginSubMode_Login,
        "0x006D aliased a wide legacy slot onto the requested slot");

    LoginModeReplayAccess duplicateMode;
    receiveThroughPollNetwork(duplicateMode, packet, "Login: character list received from char server.");
    duplicateMode.ExpectCreationReplyForReplay(7);
    receiveThroughPollNetwork(duplicateMode, makePacket,
        "Login: unexpected character creation result. Sign in again to refresh the character list.", true);
    Require(duplicateMode.GetCharCount() == 2 && duplicateMode.NextSubMode() == CLoginMode::LoginSubMode_Login,
        "duplicate 0x006D appended a second copy or claimed local creation success");

    LoginModeReplayAccess fullMode;
    fullMode.m_numChar = static_cast<int>(std::size(fullMode.m_charInfo));
    fullMode.ExpectCreationReplyForReplay(7);
    receiveThroughPollNetwork(fullMode, makePacket,
        "Login: unexpected character creation result. Sign in again to refresh the character list.", true);
    Require(fullMode.GetCharCount() == static_cast<int>(std::size(fullMode.m_charInfo))
        && fullMode.NextSubMode() == CLoginMode::LoginSubMode_Login,
        "full character list silently dropped a creation reply and returned to character selection");

    std::cout << "{\"case_id\":\"login_accept_character_list\",\"contract_id\":\"PK44.CHAR-LIST-ENTRY\",\"fixture_id\":\"PK44-006b-two-character-records-selected-source\",\"production_entry\":\"CRagConnection::RecvPacket -> CLoginMode::PollNetwork -> OnAcceptChar\",\"frame_length\":" << packet.size() << ",\"opcode\":\"0x006B\",\"header_length\":24,\"record_length\":108,\"record_count\":2,\"input_frame_hex\":\"" << Hex(packet) << "\",\"records\":[{\"gid\":305419896,\"name\":\"RuneA\",\"job\":7,\"headpalette\":18,\"wire_slot_u16\":7,\"wire_hair_color_u16\":18,\"parsed_slot\":7,\"parsed_hair_color\":18,\"rename_flag_default\":1},{\"gid\":2271560481,\"name\":\"RuneB\",\"job\":8,\"headpalette\":9,\"wire_slot_u16\":3,\"wire_hair_color_u16\":7,\"parsed_slot\":3,\"parsed_hair_color\":7,\"rename_flag_default\":1}],\"first_character_selected\":true,\"char_select_transition\":true,\"visible_character_window_not_exercised\":true,\"outcome\":\"PASS\"}\n";
    std::cout << "{\"case_id\":\"login_accept_character_list_empty\",\"contract_id\":\"PK44.CHAR-LIST-ENTRY\",\"fixture_id\":\"PK44-006b-empty-list-selected-source\",\"production_entry\":\"CRagConnection::RecvPacket -> CLoginMode::PollNetwork -> OnAcceptChar\",\"frame_length\":24,\"opcode\":\"0x006B\",\"header_length\":24,\"record_count\":0,\"input_frame_hex\":\"" << Hex(emptyPacket) << "\",\"empty_list_status\":\"Login: no characters on account.\",\"char_select_transition\":true,\"outcome\":\"PASS\"}\n";
    std::cout << "{\"case_id\":\"login_accept_character_list_partial_record\",\"contract_id\":\"PK44.CHAR-LIST-ENTRY\",\"fixture_id\":\"PK44-006b-reject-partial-character-record\",\"production_entry\":\"CRagConnection::RecvPacket -> CLoginMode::PollNetwork -> OnAcceptChar\",\"frame_length\":" << partialRecordPacket.size() << ",\"opcode\":\"0x006B\",\"header_length\":24,\"record_length\":108,\"partial_tail_bytes\":1,\"input_frame_hex\":\"" << Hex(partialRecordPacket) << "\",\"unsupported_layout_status\":\"Login error: unsupported char-list packet layout.\",\"clears_character_list\":true,\"returns_to_login\":true,\"production_framing_dispatch\":true,\"outcome\":\"PASS\"}\n";
    std::cout << "{\"case_id\":\"login_accept_character_list_over_capacity\",\"contract_id\":\"PK44.CHAR-LIST-ENTRY\",\"fixture_id\":\"PK44-006b-reject-13-character-records\",\"production_entry\":\"CRagConnection::RecvPacket -> CLoginMode::PollNetwork -> OnAcceptChar\",\"frame_length\":" << overCapacityPacket.size() << ",\"opcode\":\"0x006B\",\"header_length\":24,\"record_length\":108,\"client_capacity\":12,\"record_count\":13,\"input_frame_hex\":\"" << Hex(overCapacityPacket) << "\",\"capacity_error_status\":\"Login error: too many character records in char-list response.\",\"clears_character_list\":true,\"returns_to_login\":true,\"production_framing_dispatch\":true,\"outcome\":\"PASS\"}\n";
    std::cout << "{\"case_id\":\"login_accept_make_character\",\"contract_id\":\"PK44.CHAR-CREATE\",\"fixture_id\":\"PK44-006d-make-character-selected-source\",\"production_entry\":\"CRagConnection::RecvPacket -> CLoginMode::PollNetwork -> OnAcceptMakeChar\",\"frame_length\":110,\"opcode\":\"0x006D\",\"character_record_length\":108,\"input_frame_hex\":\"" << Hex(makePacket) << "\",\"character_gid\":305419896,\"wire_slot_u16\":7,\"wire_hair_color_u16\":18,\"parsed_slot\":7,\"parsed_hair_color\":18,\"char_select_transition\":true,\"visible_character_window_not_exercised\":true,\"outcome\":\"PASS\"}\n";
}

void LoginSelectCharacterRequestReplay()
{
    SetCase("login_select_character_request", "PK44.LOGIN-REPLIES", "PK44-0066-select-character-selected-source", "CLoginMode::SendMsg -> OnChangeState(SelectChar) -> CRagConnection::SendPacket");
    CRagConnection* const connection = CRagConnection::instance();
    connection->Disconnect();
    LoopbackPeer peer(*connection);
    LoginModeReplayAccess mode;
    mode.EnterCharacterSelectionForReplay();
    LoginModeReplayAccess::SeedCharacterForSelection(mode, 7);
    const msgresult_t accepted = mode.SendMsg(CLoginMode::LoginMsg_SelectCharacter, 0, 0, 0);
    Require(accepted != 0 && mode.NextSubMode() == CLoginMode::LoginSubMode_SelectChar,
        "character selection message did not select the valid local record");
    mode.EnterPendingSubModeForReplay();
    const std::vector<u8> expected{0x66, 0x00, 0x07};
    const std::vector<u8> captured = peer.ReceiveExact(expected.size());
    Require(captured == expected,
        "selected-source 0x0066 outbound request did not encode the selected character slot");
    Require(g_windowMgr.GetLoginStatus() == "Login: selecting character...",
        "character selection request did not report its production status");
    mode.AdvanceCharacterRequestTimeout(14999);
    Require(connection->IsOpen(), "character selection timed out before the deadline");
    mode.AdvanceCharacterRequestTimeout(15000);
    Require(!connection->IsOpen() && mode.NextSubMode() == CLoginMode::LoginSubMode_Login
            && LoginModeReplayAccess::DeferredStatus(mode).find("no character selection result") != std::string::npos,
        "unanswered character selection did not return to login");
    std::cout << "{\"case_id\":\"login_select_character_request\",\"contract_id\":\"PK44.CHAR-LIST-ENTRY\",\"fixture_id\":\"PK44-0066-select-character-selected-source\",\"production_entry\":\"CLoginMode::SendMsg(LoginMsg_SelectCharacter) -> OnChangeState(SelectChar) -> CRagConnection::SendPacket\",\"expected_packet_hex\":\"660007\",\"captured_packet_hex\":\"" << Hex(captured) << "\",\"frame_length\":3,\"opcode\":\"0x0066\",\"selected_slot\":7,\"selection_message_accepted\":true,\"next_submode_select_char\":true,\"production_framing_dispatch\":true,\"onrun_state_dispatch_not_exercised\":true,\"qt_click_lifecycle_not_exercised\":true,\"outcome\":\"PASS\"}\n";
}

#if RO_PLATFORM_WINDOWS
void LoginCharacterControlsReplay()
{
    SetCase("login_character_controls", "PK46.03", "PK46.03-loginmode-character-send-paths",
        "character chooser and creation pointer controls -> CLoginMode::OnRun -> CRagConnection");
    struct Restore {
        HWND previous = g_hMainWnd;
        CMode* mode = SkillPacketReplayAccess::Current();
        int type = SkillPacketReplayAccess::CurrentType();
        HWND window = CreateWindowExA(0, "STATIC", "character controls replay", WS_POPUP,
            0, 0, 1024, 768, nullptr, nullptr, GetModuleHandleA(nullptr), nullptr);
        ~Restore() {
            g_windowMgr.RemoveAllWindows();
            SkillPacketReplayAccess::Restore(mode, type);
            g_hMainWnd = previous;
            if (window) DestroyWindow(window);
        }
    } restore;
    Require(restore.window != nullptr, "could not create a character controls viewport");
    g_hMainWnd = restore.window;
    auto& connection = *CRagConnection::instance();

    const auto openChooser = [&](LoginModeReplayAccess& mode, int slot) {
        SkillPacketReplayAccess::Restore(&mode, 0);
        mode.EnterCharacterSelectionForReplay();
        LoginModeReplayAccess::SeedCharacterForSelection(mode, 1);
        auto* chooser = static_cast<UISelectCharWnd*>(g_windowMgr.MakeWindow(UIWindowMgr::WID_SELECTCHARWND));
        Require(chooser != nullptr, "could not create the production chooser");
        chooser->SetShow(1);
        chooser->OnCreate(1024, 768);
        chooser->SetInitialSelection(slot);
        return chooser;
    };
    const auto clickPrimary = [](UISelectCharWnd& chooser, int id) {
        UISelectCharWnd::QtButtonDisplay button;
        Require(chooser.GetQtActionButtonDisplayForQt(2, &button) && button.visible && button.id == id,
            "character chooser displayed the wrong primary action");
        const int x = button.x + button.width / 2;
        const int y = button.y + button.height / 2;
        Require(chooser.HandleQtMouseDown(x, y) && chooser.HandleQtMouseUp(x, y),
            "character chooser did not handle its primary pointer action");
    };

    for (const bool sendSucceeds : {true, false}) {
        LoopbackPeer peer(connection);
        LoginModeReplayAccess mode;
        auto* chooser = openChooser(mode, 1);
        clickPrimary(*chooser, 118);
        Require(mode.NextSubMode() == CLoginMode::LoginSubMode_SelectChar
            && SelectSocket(peer.peer.value, true, false, std::chrono::milliseconds(25)) == 0,
            "chooser did not defer selection until the login mode tick");
        if (!sendSucceeds) connection.Disconnect();
        mode.OnRun();
        if (sendSucceeds) {
            Require(peer.ReceiveExact(3) == std::vector<u8>({0x66, 0, 1}),
                "chooser selected the list index instead of the character slot");
        } else {
            Require(mode.NextSubMode() == CLoginMode::LoginSubMode_Login
                && LoginModeReplayAccess::DeferredStatus(mode).find("failed to send character selection") != std::string::npos,
                "failed chooser send did not return to sign-in");
        }
        g_windowMgr.RemoveAllWindows();
        SkillPacketReplayAccess::Restore(restore.mode, restore.type);
        connection.Disconnect();
    }

    for (const bool sendSucceeds : {true, false}) {
        LoopbackPeer peer(connection);
        LoginModeReplayAccess mode;
        auto* chooser = openChooser(mode, 2);
        clickPrimary(*chooser, 137);
        mode.OnRun();
        auto* creation = g_windowMgr.m_makeCharWnd;
        Require(creation != nullptr && creation->m_show,
            "empty-slot Make action did not open the creation window");
        creation->OnCreate(1024, 768);
        auto* edit = dynamic_cast<UIEditCtrl*>(g_windowMgr.m_editWindow);
        Require(edit != nullptr, "creation window did not expose its name edit control");
        edit->SetText("RuneB");
        UIMakeCharWnd::QtButtonDisplay button;
        Require(creation->GetQtButtonDisplayForQt(9, &button) && button.id == 118,
            "creation window did not display its confirmation control");
        const int x = button.x + button.width / 2;
        const int y = button.y + button.height / 2;
        if (!sendSucceeds) connection.Disconnect();
        Require(creation->HandleQtMouseDown(x, y) && creation->HandleQtMouseUp(x, y),
            "creation window did not handle the confirmation click");
        if (sendSucceeds) {
            std::vector<u8> expected(37, 0);
            expected[0] = 0x67;
            std::memcpy(expected.data() + 2, "RuneB", 5);
            std::fill_n(expected.begin() + 26, 6, 5);
            expected[32] = 2;
            expected[35] = 1;
            Require(peer.ReceiveExact(expected.size()) == expected,
                "creation control did not send the selected slot, name and defaults");
        } else {
            Require(mode.NextSubMode() == CLoginMode::LoginSubMode_Login
                && LoginModeReplayAccess::DeferredStatus(mode).find("failed to send character creation") != std::string::npos,
                "failed creation control send did not return to sign-in");
        }
        g_windowMgr.RemoveAllWindows();
        SkillPacketReplayAccess::Restore(restore.mode, restore.type);
        connection.Disconnect();
    }
}
#endif

void LoginSelectCharacterRejectInvalidIndexReplay()
{
    SetCase("login_select_character_reject_invalid_index", "PK46.03", "PK46.03-loginmode-character-send-paths",
        "CLoginMode::SendMsg(LoginMsg_SelectCharacter) validates list index before state transition or send");
    CRagConnection* const connection = CRagConnection::instance();
    connection->Disconnect();
    LoopbackPeer peer(*connection);
    LoginModeReplayAccess mode;
    mode.EnterCharacterSelectionForReplay();
    LoginModeReplayAccess::SeedCharacterForSelection(mode, 7);
    const int priorSubMode = mode.NextSubMode();
    Require(mode.SendMsg(CLoginMode::LoginMsg_SelectCharacter, 1, 0, 0) == 0,
        "character selection accepted an index past the one-entry list");
    Require(mode.NextSubMode() == priorSubMode,
        "rejected character selection changed the next submode");
    Require(SelectSocket(peer.peer.value, true, false, std::chrono::milliseconds(50)) == 0,
        "rejected character selection emitted a packet");
    connection->Disconnect();
    std::cout << "{\"case_id\":\"login_select_character_reject_invalid_index\",\"contract_id\":\"PK46.03\",\"fixture_id\":\"PK46.03-loginmode-character-send-paths\",\"character_count\":1,\"requested_index\":1,\"message_rejected\":true,\"next_submode_unchanged\":true,\"wire_bytes\":0,\"outcome\":\"PASS\"}" << std::endl;
}

void LoginCreateCharacterRequestReplay()
{
    SetCase("login_create_character_request", "PK44.CHAR-CREATE", "PK44-0067-make-character-selected-source", "CLoginMode::SendMsg(LoginMsg_CreateCharacter) -> CRagConnection::SendPacket");
    CRagConnection* const connection = CRagConnection::instance();
    connection->Disconnect();
    LoopbackPeer peer(*connection);
    LoginModeReplayAccess mode;
    mode.EnterCharacterSelectionForReplay();
    Require(mode.SendMsg(CLoginMode::LoginMsg_RequestMakeCharacter, 7, 0, 0) != 0,
        "character creation slot selection was rejected");
    mode.EnterPendingSubModeForReplay();
    const std::array<int, 8> params{1, 2, 3, 4, 5, 6, 18, 42};
    const char name[] = "RuneA";
    Require(mode.SendMsg(CLoginMode::LoginMsg_SetCharParam,
            reinterpret_cast<msgparam_t>(const_cast<int*>(params.data())), 0, 0) != 0,
        "character creation parameters were rejected");
    Require(mode.SendMsg(CLoginMode::LoginMsg_SetMakingCharName,
            reinterpret_cast<msgparam_t>(const_cast<char*>(name)), 0, 0) != 0,
        "character creation name was rejected");
    Require(mode.SendMsg(CLoginMode::LoginMsg_CreateCharacter, 0, 0, 0) != 0,
        "production character creation sender rejected the selected-source request");

    std::vector<u8> expected(37, 0);
    expected[0] = 0x67;
    std::memcpy(expected.data() + 2, "RuneA", 5);
    for (size_t index = 0; index < 6; ++index) {
        expected[26 + index] = static_cast<u8>(index + 1);
    }
    expected[32] = 7;
    expected[33] = 18;
    expected[35] = 42;
    const std::vector<u8> captured = peer.ReceiveExact(expected.size());
    Require(captured == expected,
        "selected-source 0x0067 outbound request differs from independent field-offset fixture");
    Require(g_windowMgr.GetLoginStatus() == "Login: requesting character creation...",
        "character creation sender did not publish its production status");
    Require(!mode.SendMsg(CLoginMode::LoginMsg_CreateCharacter, 0, 0, 0)
            && !mode.SendMsg(CLoginMode::LoginMsg_ReturnToCharSelect, 0, 0, 0),
        "an outstanding creation request allowed a second send or abandoned the reply owner");
    mode.AdvanceCharacterRequestTimeout(14999);
    Require(connection->IsOpen(), "character creation timed out before the deadline");
    mode.AdvanceCharacterRequestTimeout(15000);
    Require(!connection->IsOpen() && mode.NextSubMode() == CLoginMode::LoginSubMode_Login
            && LoginModeReplayAccess::DeferredStatus(mode).find("whether the character was created") != std::string::npos,
        "unanswered character creation did not return to login with an uncertain result");
    mode.EnterCharacterSelectionForReplay();
    Require(mode.SendMsg(CLoginMode::LoginMsg_RequestMakeCharacter, 7, 0, 0),
        "character creation send-failure fixture could not choose a slot");
    mode.EnterPendingSubModeForReplay();
    Require(!mode.SendMsg(CLoginMode::LoginMsg_CreateCharacter, 0, 0, 0)
            && mode.NextSubMode() == CLoginMode::LoginSubMode_Login
            && LoginModeReplayAccess::DeferredStatus(mode).find("failed to send character creation") != std::string::npos,
        "failed character creation send entered the wait state");
    g_windowMgr.RemoveAllWindows();
    std::cout << "{\"case_id\":\"login_create_character_request\",\"contract_id\":\"PK44.CHAR-CREATE\",\"fixture_id\":\"PK44-0067-make-character-selected-source\",\"production_entry\":\"CLoginMode::SendMsg(LoginMsg_RequestMakeCharacter/SetCharParam/SetMakingCharName/CreateCharacter) -> CRagConnection::SendPacket\",\"expected_packet_hex\":\"" << Hex(expected) << "\",\"captured_packet_hex\":\"" << Hex(captured) << "\",\"frame_length\":37,\"opcode\":\"0x0067\",\"name\":\"RuneA\",\"stats\":[1,2,3,4,5,6],\"slot\":7,\"hair_color_u16\":18,\"hair_style_u16\":42,\"production_send_capture\":true,\"qt_click_lifecycle_not_exercised\":true,\"outcome\":\"PASS\"}\n";
}

void LoginAccountRequestReplay()
{
    SetCase("login_account_request", "PK44.LOGIN-REQUESTS", "PK44-0064-raw-login-selected-profile", "CLoginMode::SendPlainAccountLogin -> CRagConnection::SendPacket");
    CRagConnection* const connection = CRagConnection::instance();
    connection->Disconnect();
    LoopbackPeer peer(*connection);
    const ServiceType originalService = g_serviceType;
    struct RestoreServiceType { ServiceType value; ~RestoreServiceType() { g_serviceType = value; } } restore{originalService};
    g_serviceType = ServiceAmerica;

    LoginModeReplayAccess mode;
    {
        struct RestoreMode {
            CMode* mode = SkillPacketReplayAccess::Current();
            int type = SkillPacketReplayAccess::CurrentType();
            ~RestoreMode() { SkillPacketReplayAccess::Restore(mode, type); }
        } restoreMode;
        SkillPacketReplayAccess::Restore(&mode, 0);
        mode.SetLoginPhaseForReplay(CLoginMode::LoginSubMode_Login);
        UILoginWnd loginWindow;
        const auto nextMode = mode.NextSubMode();
        Require(loginWindow.SendMsg(nullptr, 6, 201, 0, 0) != 0
            && g_windowMgr.GetLoginStatus() == "Login: account request flow not implemented yet.",
            "account request did not report the unsupported action");
        Require(loginWindow.SendMsg(nullptr, 6, 219, 0, 0) != 0
            && g_windowMgr.GetLoginStatus() == "Login: intro action not implemented yet.",
            "intro did not report the unsupported action");
        Require(connection->IsOpen()
            && mode.NextSubMode() == nextMode
            && SelectSocket(peer.peer.value, true, false, std::chrono::milliseconds(30)) == 0,
            "unsupported login buttons sent a packet or changed the connection or login mode");
    }
    const char user[] = "packet-user";
    const char password[] = "packet-pass";
    Require(mode.SendMsg(CLoginMode::LoginMsg_SetUserId,
            reinterpret_cast<msgparam_t>(const_cast<char*>(user)), 0, 0) != 0,
        "account login username message was rejected");
    Require(mode.SendMsg(CLoginMode::LoginMsg_SetPassword,
            reinterpret_cast<msgparam_t>(const_cast<char*>(password)), 0, 0) != 0,
        "account login password message was rejected");
    LoginModeReplayAccess::RunPlainAccountLogin(mode);

    std::vector<u8> expected(55, 0);
    expected[0] = 0x64;
    expected[2] = 0x0e;
    expected[3] = 0x69;
    expected[4] = 0x32;
    expected[5] = 0x01;
    std::memcpy(expected.data() + 6, user, sizeof(user) - 1);
    std::memcpy(expected.data() + 30, password, sizeof(password) - 1);
    expected[54] = 1;
    const std::vector<u8> captured = peer.ReceiveExact(expected.size());
    Require(captured == expected,
        "selected 20080910 0x0064 outbound request differs from independent field-offset fixture");
    Require(g_windowMgr.GetLoginStatus() == "Login: waiting for account server response...",
        "plain account login sender did not publish its production status");
    std::cout << "{\"case_id\":\"login_account_request\",\"contract_id\":\"PK44.LOGIN-REQUESTS\",\"fixture_id\":\"PK44-0064-raw-login-selected-profile\",\"production_entry\":\"CLoginMode::SendMsg(SetUserId/SetPassword) -> SendPlainAccountLogin -> CRagConnection::SendPacket\",\"expected_packet_hex\":\"" << Hex(expected) << "\",\"captured_packet_hex\":\"" << Hex(captured) << "\",\"frame_length\":55,\"opcode\":\"0x0064\",\"client_version\":20080910,\"username\":\"packet-user\",\"password_fixture\":\"packet-pass\",\"clienttype\":1,\"production_send_capture\":true,\"connect_account_gate_not_exercised\":true,\"live_credentials_not_used\":true,\"outcome\":\"PASS\"}\n";
}

void LoginAccountAuxRequestReplay(bool channel)
{
    const char* const caseId = channel ? "login_account_channel_request" : "login_account_pcbang_request";
    const char* const fixtureId = channel
        ? "PK44-02b0-channel-login-selected-source-layout"
        : "PK44-0277-pcbang-login-selected-source-layout";
    const char* const senderPath = channel
        ? "CLoginMode::SendPlainAccountLogin -> SendLoginChannel -> CRagConnection::SendPacket"
        : "CLoginMode::SendPlainAccountLogin -> SendLoginPcBang -> CRagConnection::SendPacket";
    SetCase(caseId, "PK44.LOGIN-REQUESTS", fixtureId, senderPath);
    const char* oldDataDirValue = std::getenv("OPEN_MIDGARD_DATA_DIR");
    const bool hadDataDir = oldDataDirValue != nullptr;
    const std::string oldDataDir = oldDataDirValue ? oldDataDirValue : "";
    struct RestoreDataDir {
        bool hadValue;
        std::string value;
        ~RestoreDataDir() {
#if RO_PLATFORM_WINDOWS
            _putenv_s("OPEN_MIDGARD_DATA_DIR", hadValue ? value.c_str() : "");
#else
            if (hadValue) setenv("OPEN_MIDGARD_DATA_DIR", value.c_str(), 1);
            else unsetenv("OPEN_MIDGARD_DATA_DIR");
#endif
        }
    } restoreDataDir{hadDataDir, oldDataDir};

    const std::filesystem::path settingsDirectory = std::filesystem::temp_directory_path()
        / (std::string("open-midgard-packet-replay-account-variant-") + (channel ? "channel-" : "pcbang-") + std::to_string(GetTickCount()));
    std::filesystem::create_directories(settingsDirectory);
    struct RemoveSettingsDirectory {
        std::filesystem::path path;
        ~RemoveSettingsDirectory() { std::error_code error; std::filesystem::remove_all(path, error); }
    } removeSettingsDirectory{settingsDirectory};
#if RO_PLATFORM_WINDOWS
        Require(_putenv_s("OPEN_MIDGARD_DATA_DIR", settingsDirectory.string().c_str()) == 0,
        "could not point account-variant replay settings at the isolated temporary directory");
#else
    Require(setenv("OPEN_MIDGARD_DATA_DIR", settingsDirectory.string().c_str(), 1) == 0,
        "could not point account-variant replay settings at the isolated temporary directory");
#endif
    const auto writeSettings = [&](bool withChallenge) {
        std::ofstream settings(settingsDirectory / "open-midgard.ini", std::ios::binary | std::ios::trunc);
        Require(settings.is_open(), "could not write isolated account-variant settings fixture");
        settings << "[Login]\nAccountLoginPacket=" << (channel ? "channel" : "pcbang")
                 << "\nClientDateOverride=20080910\nClientTypeOverride=1\n";
        if (withChallenge) {
            settings << "ForcePasswordHashRequest=1\nSendConnectInfoChanged=1\n"
                        "ClientHashOverrideMd5=00112233445566778899aabbccddeeff\n";
        }
        settings.close();
        Require(settings.good(), "could not finish isolated account-variant settings fixture");
    };
    writeSettings(false);

    const ServiceType originalService = g_serviceType;
    struct RestoreServiceType { ServiceType value; ~RestoreServiceType() { g_serviceType = value; } } restoreService{originalService};
    g_serviceType = ServiceAmerica;
    CRagConnection* const connection = CRagConnection::instance();
    connection->Disconnect();
    LoopbackPeer peer(*connection);
    LoginModeReplayAccess mode;
    const char user[] = "packet-user";
    const char password[] = "packet-pass";
    Require(mode.SendMsg(CLoginMode::LoginMsg_SetUserId,
            reinterpret_cast<msgparam_t>(const_cast<char*>(user)), 0, 0) != 0,
        "channel-login username message was rejected");
    Require(mode.SendMsg(CLoginMode::LoginMsg_SetPassword,
            reinterpret_cast<msgparam_t>(const_cast<char*>(password)), 0, 0) != 0,
        "channel-login password message was rejected");
    LoginModeReplayAccess::RunPlainAccountLogin(mode);

    const size_t packetSize = channel ? 85u : 84u;
    const u16 opcode = channel ? 0x02b0u : 0x0277u;
    std::vector<u8> expected(packetSize, 0);
    expected[0] = static_cast<u8>(opcode & 0xffu);
    expected[1] = static_cast<u8>(opcode >> 8);
    expected[2] = 0x0e;
    expected[3] = 0x69;
    expected[4] = 0x32;
    expected[5] = 0x01;
    std::memcpy(expected.data() + 6, user, sizeof(user) - 1);
    std::memcpy(expected.data() + 30, password, sizeof(password) - 1);
    expected[54] = 1;
    char expectedIp[16] = "127.0.0.1";
    char hostName[100] = {};
    if (gethostname(hostName, sizeof(hostName)) == 0) {
        hostent* const host = gethostbyname(hostName);
        if (host && host->h_addr_list && host->h_addr_list[0]) {
            const char* const resolvedIp = inet_ntoa(*reinterpret_cast<in_addr*>(host->h_addr_list[0]));
            if (resolvedIp && *resolvedIp) {
                std::strncpy(expectedIp, resolvedIp, sizeof(expectedIp) - 1);
            }
        }
    }
    std::memcpy(expected.data() + 55, expectedIp, std::strlen(expectedIp));
    if (channel) expected[84] = 0;
    const std::vector<u8> captured = peer.ReceiveExact(expected.size());
    Require(captured.size() == packetSize, "configured auxiliary account request had the wrong fixed length");
    const char* const capturedIp = reinterpret_cast<const char*>(captured.data() + 55);
    const size_t ipLength = strnlen(capturedIp, 16);
    Require(ipLength > 0 && ipLength < 16
            && inet_addr(capturedIp) != INADDR_NONE
            && capturedIp == std::string(expectedIp),
        "configured auxiliary account request IP field was not the expected terminated IPv4 address");
    const char expectedMac[] = "111111111111";
    std::memcpy(expected.data() + 71, expectedMac, sizeof(expectedMac));
    Require(captured == expected,
        "configured auxiliary account request differs from independent field-offset fixture");
    if (channel) {
        mode.SetLoginProvider(1);
        Require(!mode.CanChooseLoginProvider() && mode.GetLoginProvider() == 0,
            "channel override exposed Korean login providers to another service");
        g_serviceType = ServiceKorea;
        Require(mode.CanChooseLoginProvider(), "Korean channel profile did not expose its providers");
        mode.SetLoginProvider(1);
        mode.SetLoginProvider(2);
        LoginModeReplayAccess::RunPlainAccountLogin(mode);
        auto hangame = expected;
        hangame[84] = 1;
        Require(peer.ReceiveExact(hangame.size()) == hangame, "selected login provider did not set 02B0 byte 84");
        mode.SetLoginProvider(0);
        LoginModeReplayAccess::RunPlainAccountLogin(mode);
        Require(peer.ReceiveExact(expected.size()) == expected, "Gravity selection did not restore the default channel request");
        g_serviceType = ServiceAmerica;
    }
    Require(g_windowMgr.GetLoginStatus() == "Login: waiting for account server response...",
        "configured auxiliary account login sender did not publish its production status");
    std::cout << "{\"case_id\":\"" << caseId << "\",\"contract_id\":\"PK44.LOGIN-REQUESTS\",\"fixture_id\":\"" << fixtureId
              << "\",\"production_entry\":\"" << senderPath << "\",\"expected_packet_hex\":\"" << Hex(expected)
              << "\",\"captured_packet_hex\":\"" << Hex(captured) << "\",\"frame_length\":" << packetSize
              << ",\"opcode\":\"" << (channel ? "0x02B0" : "0x0277") << "\",\"client_version\":20080910,\"client_type\":1"
              << ",\"ip_field_valid_ipv4\":true,\"mac_field\":\"111111111111\",\"gravity_flag\":" << (channel ? "0" : "null")
              << ",\"synthetic_packet_override\":true,\"live_credentials_not_used\":true,\"deployed_profile_intent_unverified\":true,\"outcome\":\"PASS\"}\n";
    connection->Disconnect();

    const char* timeoutFixture = channel ? "PK46.03-02b0-raw-hash-timeout" : "PK46.03-0277-raw-hash-timeout";
    SetCase("login_auxiliary_hash_fallback", "PK46.03", timeoutFixture,
        "configured pre-authentication -> optional challenge timeout -> raw login on the existing connection");
    writeSettings(true);
    LoopbackPeer timeoutPeer(*connection);
    LoginModeReplayAccess::RunAccountAuthentication(mode);
    std::vector<u8> expectedPrefix(26, 0);
    expectedPrefix[1] = 2;
    std::memcpy(expectedPrefix.data() + 2, user, sizeof(user) - 1);
    const auto hashAndRequest = Unhex("040200112233445566778899aabbccddeeffdb01");
    expectedPrefix.insert(expectedPrefix.end(), hashAndRequest.begin(), hashAndRequest.end());
    Require(timeoutPeer.ReceiveExact(expectedPrefix.size()) == expectedPrefix
        && g_windowMgr.GetLoginStatus() == "Login: waiting for account hash challenge...",
        "configured raw login did not send its pre-authentication and challenge prefix");

    const auto challenge = Unhex("dc011800202122232425262728292a2b2c2d2e2f30313233");
    constexpr int fragmentLength = 7;
    timeoutPeer.Send({challenge.begin(), challenge.begin() + fragmentLength});
    WaitKernelPending(PacketStreamReplayAccess::Native(*connection), fragmentLength);
    LoginModeReplayAccess::RunPollNetwork(mode);
    mode.AdvanceAccountHashTimeout(1499);
    Require(!mode.WaitingForAccountLoginReply() && connection->IsOpen()
        && SelectSocket(timeoutPeer.peer.value, true, false, std::chrono::milliseconds(25)) == 0,
        "partial auxiliary challenge emitted a request before the deadline");
    mode.AdvanceAccountHashTimeout(1500);
    Require(timeoutPeer.ReceiveExact(expected.size()) == expected
        && mode.WaitingForAccountLoginReply() && connection->IsOpen(),
        "auxiliary challenge timeout did not send the exact raw request on the same connection");

    timeoutPeer.Send({challenge.begin() + fragmentLength, challenge.end()});
    WaitKernelPending(PacketStreamReplayAccess::Native(*connection),
        static_cast<int>(challenge.size()) - fragmentLength);
    LoginModeReplayAccess::RunPollNetwork(mode);
    mode.AdvanceAccountHashTimeout(1500);
    Require(mode.WaitingForAccountLoginReply() && connection->IsOpen()
        && PacketStreamReplayAccess::BufferedBytes(*connection) == 0
        && SelectSocket(timeoutPeer.peer.value, true, false, std::chrono::milliseconds(25)) == 0,
        "late auxiliary challenge sent another request or interrupted the direct reply wait");
    connection->Disconnect();
    std::cout << "{\"case_id\":\"login_auxiliary_hash_fallback\",\"fixture_id\":\"" << timeoutFixture
        << "\",\"raw_request_bytes\":" << packetSize << ",\"same_connection\":true,"
        "\"late_challenge_ignored\":true,\"outcome\":\"PASS\"}\n";

    if (channel) return;
    SetCase("login_account_0825_password", "PK44.LOGIN-REQUESTS", "PK44-0825-selected-password",
        "BeginAccountAuthentication -> explicit 0825 password request");
    {
        std::ofstream settings(settingsDirectory / "open-midgard.ini", std::ios::binary | std::ios::trunc);
        settings << "[Login]\nAccountLoginPacket=0825\nClientDateOverride=20080910\nClientTypeOverride=1\n"
                    "ForcePasswordHashRequest=1\nSendConnectInfoChanged=0\n";
        settings.close();
        Require(settings.good(), "could not write the isolated 0825 option");
    }
    {
        LoopbackPeer ssoPeer(*connection);
        LoginModeReplayAccess::RunAccountAuthentication(mode);
        std::vector<u8> expectedSso(92 + sizeof(password), 0);
        expectedSso[0] = 0x25;
        expectedSso[1] = 0x08;
        expectedSso[2] = static_cast<u8>(expectedSso.size());
        expectedSso[4] = 0x0e;
        expectedSso[5] = 0x69;
        expectedSso[6] = 0x32;
        expectedSso[7] = 0x01;
        expectedSso[8] = 1;
        std::memcpy(expectedSso.data() + 9, user, sizeof(user));
        std::memcpy(expectedSso.data() + 92, password, sizeof(password));
        Require(ssoPeer.ReceiveExact(expectedSso.size()) == expectedSso && mode.WaitingForAccountLoginReply(),
            "0825 must use the selected variable frame and enter the ordinary reply wait without a hash challenge");
        connection->Disconnect();
    }
    {
        LoopbackPeer rejectedPeer(*connection);
        std::string oversizedPassword(33, 'x');
        mode.SendMsg(CLoginMode::LoginMsg_SetPassword, reinterpret_cast<msgparam_t>(oversizedPassword.data()), 0, 0);
        LoginModeReplayAccess::RunAccountAuthentication(mode);
        Require(!connection->IsOpen() && !mode.WaitingForAccountLoginReply()
            && g_windowMgr.GetLoginStatus() == "Login: account name or password does not fit the configured 0825 request.",
            "0825 silently truncated an oversized password or remained in the login wait state");
    }
    std::cout << "{\"case_id\":\"login_account_0825_password\",\"fixed_prefix\":92,"
                 "\"password_in_trailing_field\":true,\"challenge_bypassed\":true,"
                 "\"oversized_credential_rejected\":true,\"outcome\":\"PASS\"}\n";
}

void Login4AccountRequestReplay()
{
    SetCase("login_account_027c_request", "PK44.LOGIN-REQUESTS", "PK44-027c-current-client-md5-mac-login", "CLoginMode::SendPlainAccountLogin -> SendLogin4 -> CRagConnection::SendPacket");
    const char* oldDataDirValue = std::getenv("OPEN_MIDGARD_DATA_DIR");
    const bool hadDataDir = oldDataDirValue != nullptr;
    const std::string oldDataDir = oldDataDirValue ? oldDataDirValue : "";
    struct RestoreDataDir {
        bool hadValue;
        std::string value;
        ~RestoreDataDir() {
#if RO_PLATFORM_WINDOWS
            _putenv_s("OPEN_MIDGARD_DATA_DIR", hadValue ? value.c_str() : "");
#else
            if (hadValue) setenv("OPEN_MIDGARD_DATA_DIR", value.c_str(), 1);
            else unsetenv("OPEN_MIDGARD_DATA_DIR");
#endif
        }
    } restoreDataDir{hadDataDir, oldDataDir};

    const std::filesystem::path settingsDirectory = std::filesystem::temp_directory_path()
        / (std::string("open-midgard-packet-replay-account-027c-") + std::to_string(GetTickCount()));
    std::filesystem::create_directories(settingsDirectory);
    struct RemoveSettingsDirectory {
        std::filesystem::path path;
        ~RemoveSettingsDirectory() { std::error_code error; std::filesystem::remove_all(path, error); }
    } removeSettingsDirectory{settingsDirectory};
#if RO_PLATFORM_WINDOWS
    Require(_putenv_s("OPEN_MIDGARD_DATA_DIR", settingsDirectory.string().c_str()) == 0,
        "could not point 0x027C replay settings at the isolated temporary directory");
#else
    Require(setenv("OPEN_MIDGARD_DATA_DIR", settingsDirectory.string().c_str(), 1) == 0,
        "could not point 0x027C replay settings at the isolated temporary directory");
#endif
    {
        std::ofstream settings(settingsDirectory / "open-midgard.ini", std::ios::binary | std::ios::trunc);
        Require(settings.is_open(), "could not write isolated 0x027C settings fixture");
        settings << "[Login]\nAccountLoginPacket=login4\nClientDateOverride=20080910\nClientTypeOverride=1\n";
        settings.close();
        Require(settings.good(), "could not finish isolated 0x027C settings fixture");
    }

    const ServiceType originalService = g_serviceType;
    struct RestoreServiceType { ServiceType value; ~RestoreServiceType() { g_serviceType = value; } } restoreService{originalService};
    g_serviceType = ServiceAmerica;
    CRagConnection* const connection = CRagConnection::instance();
    connection->Disconnect();
    LoopbackPeer peer(*connection);
    LoginModeReplayAccess mode;
    const char user[] = "packet-user";
    const char password[] = "packet-pass";
    Require(mode.SendMsg(CLoginMode::LoginMsg_SetUserId,
            reinterpret_cast<msgparam_t>(const_cast<char*>(user)), 0, 0) != 0,
        "0x027C username message was rejected");
    Require(mode.SendMsg(CLoginMode::LoginMsg_SetPassword,
            reinterpret_cast<msgparam_t>(const_cast<char*>(password)), 0, 0) != 0,
        "0x027C password message was rejected");
    LoginModeReplayAccess::RunPlainAccountLogin(mode);

    std::vector<u8> expected(60, 0);
    expected[0] = 0x7c;
    expected[1] = 0x02;
    expected[2] = 0x0e;
    expected[3] = 0x69;
    expected[4] = 0x32;
    expected[5] = 0x01;
    std::memcpy(expected.data() + 6, user, sizeof(user) - 1);
    const u8 expectedDigest[16] = {0xb5,0xd2,0x4b,0x16,0x37,0x27,0x74,0xb2,0xdc,0x52,0x2d,0x70,0x49,0x1e,0xf7,0x8f};
    std::memcpy(expected.data() + 30, expectedDigest, sizeof(expectedDigest));
    expected[46] = 1;
    std::memcpy(expected.data() + 47, "111111111111", 12);
    const std::vector<u8> captured = peer.ReceiveExact(expected.size());
    Require(captured == expected,
        "configured 0x027C request differs from the independent 60-byte field fixture");
    Require(g_windowMgr.GetLoginStatus() == "Login: waiting for account server response...",
        "configured 0x027C login sender did not publish its production status");
    std::cout << "{\"case_id\":\"login_account_027c_request\",\"contract_id\":\"PK44.LOGIN-REQUESTS\",\"fixture_id\":\"PK44-027c-current-client-md5-mac-login\",\"production_entry\":\"CLoginMode::SendPlainAccountLogin -> SendLogin4 -> CRagConnection::SendPacket\",\"expected_packet_hex\":\"" << Hex(expected)
              << "\",\"captured_packet_hex\":\"" << Hex(captured) << "\",\"frame_length\":60,\"opcode\":\"0x027C\",\"client_version\":20080910,\"username\":\"packet-user\",\"password_md5\":\"b5d24b16372774b2dc522d70491ef78f\",\"client_type\":1,\"mac_field\":\"111111111111\",\"zero_initialized_padding\":true,\"synthetic_packet_override\":true,\"deployed_profile_intent_unverified\":true,\"ref_mac_behavior_review_pending\":true,\"outcome\":\"PASS\"}\n";
    connection->Disconnect();

    SetCase("login4_hash_fallback", "PK46.03", "PK46.03-login4-fresh-session-fallback",
        "configured account connection -> optional challenge -> salted response or fresh direct login");
    {
        std::ofstream settings(settingsDirectory / "open-midgard.ini", std::ios::binary | std::ios::trunc);
        settings << "[Login]\nAccountLoginPacket=login4\nClientDateOverride=20080910\nClientTypeOverride=1\n"
                    "ForcePasswordHashRequest=1\nSendConnectInfoChanged=1\n"
                    "ClientHashOverrideMd5=00112233445566778899aabbccddeeff\n";
        settings.close();
        Require(settings.good(), "could not enable the Login4 challenge fixture");
    }
    struct RestoreEndpoint {
        std::string address = g_accountAddr;
        std::string port = g_accountPort;
        int passwordEncrypt2 = g_passwordEncrypt2;
        ~RestoreEndpoint() {
            g_accountAddr = address;
            g_accountPort = port;
            g_passwordEncrypt2 = passwordEncrypt2;
        }
    } restoreEndpoint;
    g_passwordEncrypt2 = 0;
    SocketOwner listener(socket(AF_INET, SOCK_STREAM, IPPROTO_TCP));
    Require(listener.value != INVALID_SOCKET, "Login4 fixture could not create a listener");
    sockaddr_in address{};
    address.sin_family = AF_INET;
    address.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    Require(bind(listener.value, reinterpret_cast<sockaddr*>(&address), sizeof(address)) == 0
        && listen(listener.value, 1) == 0, "Login4 fixture could not bind a listener");
    socklen_t addressLength = sizeof(address);
    Require(getsockname(listener.value, reinterpret_cast<sockaddr*>(&address), &addressLength) == 0,
        "Login4 fixture could not query its listener port");
    g_accountAddr = "127.0.0.1";
    g_accountPort = std::to_string(ntohs(address.sin_port));

    std::vector<u8> prefix(26, 0);
    prefix[1] = 2;
    std::memcpy(prefix.data() + 2, user, sizeof(user) - 1);
    const auto executableHash = Unhex("040200112233445566778899aabbccddeeff");
    prefix.insert(prefix.end(), executableHash.begin(), executableHash.end());
    auto withChallenge = prefix;
    withChallenge.insert(withChallenge.end(), {0xdb, 1});
    auto withDirectLogin = prefix;
    withDirectLogin.insert(withDirectLogin.end(), expected.begin(), expected.end());
    const auto acceptClient = [&] {
        Require(SelectSocket(listener.value, true, false, std::chrono::milliseconds(2000)) > 0,
            "Login4 listener did not receive the production connection");
        SocketOwner accepted(accept(listener.value, nullptr, nullptr));
        Require(accepted.value != INVALID_SOCKET, "Login4 listener could not accept the client");
        return accepted.release();
    };
    const auto startChallenge = [&] {
        mode.OnChangeState(CLoginMode::LoginSubMode_ConnectAccount);
        SocketOwner accepted(acceptClient());
        Require(ReceiveExactSocket(accepted.value, withChallenge.size()) == withChallenge
            && g_windowMgr.GetLoginStatus() == "Login: waiting for account hash challenge...",
            "forced Login4 did not send its configured challenge prefix");
        return accepted.release();
    };
    const auto challenge = Unhex("dc011800202122232425262728292a2b2c2d2e2f30313233");
    {
        SocketOwner timely(startChallenge());
        Require(send(timely.value, reinterpret_cast<const char*>(challenge.data()),
            static_cast<int>(challenge.size()), 0) == static_cast<int>(challenge.size()),
            "Login4 fixture could not send the challenge");
        WaitKernelPending(PacketStreamReplayAccess::Native(*connection), static_cast<int>(challenge.size()));
        LoginModeReplayAccess::RunPollNetwork(mode);
        std::vector<u8> expectedResponse(expected.begin(), expected.begin() + 47);
        expectedResponse[0] = 0xdd;
        expectedResponse[1] = 1;
        const auto digest = Unhex("38316480a5c58cb4c29c49cb6b061a87");
        std::copy(digest.begin(), digest.end(), expectedResponse.begin() + 30);
        Require(ReceiveExactSocket(timely.value, expectedResponse.size()) == expectedResponse
            && mode.WaitingForAccountLoginReply()
            && SelectSocket(timely.value, true, false, std::chrono::milliseconds(25)) == 0,
            "timely Login4 challenge did not send exactly one salted 01DD response");
        connection->Disconnect();
    }
    {
        SocketOwner delayed(startChallenge());
        constexpr int partialSize = 7;
        Require(send(delayed.value, reinterpret_cast<const char*>(challenge.data()), partialSize, 0) == partialSize,
            "Login4 fixture could not send the delayed challenge prefix");
        WaitKernelPending(PacketStreamReplayAccess::Native(*connection), partialSize);
        LoginModeReplayAccess::RunPollNetwork(mode);
        mode.AdvanceAccountHashTimeout(1499);
        Require(connection->IsOpen() && !mode.WaitingForAccountLoginReply()
            && SelectSocket(delayed.value, true, false, std::chrono::milliseconds(25)) == 0,
            "partial Login4 challenge emitted a response before its deadline");
        mode.AdvanceAccountHashTimeout(1500);
        char unexpected = 0;
        Require(SelectSocket(delayed.value, true, false, std::chrono::milliseconds(2000)) > 0
            && recv(delayed.value, &unexpected, 1, 0) == 0,
            "Login4 timeout left the challenged connection open or sent credentials on it");
        SocketOwner fresh(acceptClient());
        Require(ReceiveExactSocket(fresh.value, withDirectLogin.size()) == withDirectLogin
            && mode.WaitingForAccountLoginReply() && PacketStreamReplayAccess::BufferedBytes(*connection) == 0,
            "fresh Login4 connection did not send the pre-auth prefix and unsalted 027C");
        mode.AdvanceAccountHashTimeout(1500);
        Require(SelectSocket(fresh.value, true, false, std::chrono::milliseconds(25)) == 0,
            "Login4 fallback sent another challenge or direct request");
        connection->Disconnect();
    }
    {
        SocketOwner unavailable(startChallenge());
        CloseSocket(listener.release());
        mode.AdvanceAccountHashTimeout(1500);
        Require(!connection->IsOpen() && LoginModeReplayAccess::DisconnectStateCleared(mode)
            && mode.NextSubMode() == CLoginMode::LoginSubMode_Login
            && LoginModeReplayAccess::DeferredStatus(mode) == "Login: failed to reconnect for direct account login.",
            "failed Login4 fallback reconnect did not return to sign-in");
    }
    g_windowMgr.RemoveAllWindows();
    std::cout << "{\"case_id\":\"login4_hash_fallback\",\"contract_id\":\"PK46.03\","
        "\"timely_response\":\"01dd\",\"fresh_fallback\":\"027c\",\"failed_reconnect\":true,\"outcome\":\"PASS\"}\n";
}

void LoginConnectInfoGateReplay()
{
    SetCase("login_connect_info_gate", "PK44.LOGIN-REQUESTS", "PK44-0200-connect-info-opt-in", "CLoginMode::OnChangeState(ConnectAccount) -> SendConnectInfoChanged -> SendPlainAccountLogin");
    const char* oldDataDirValue = std::getenv("OPEN_MIDGARD_DATA_DIR");
    const bool hadDataDir = oldDataDirValue != nullptr;
    const std::string oldDataDir = oldDataDirValue ? oldDataDirValue : "";
    struct RestoreDataDir {
        bool hadValue;
        std::string value;
        ~RestoreDataDir() {
#if RO_PLATFORM_WINDOWS
            _putenv_s("OPEN_MIDGARD_DATA_DIR", hadValue ? value.c_str() : "");
#else
            if (hadValue) setenv("OPEN_MIDGARD_DATA_DIR", value.c_str(), 1);
            else unsetenv("OPEN_MIDGARD_DATA_DIR");
#endif
        }
    } restoreDataDir{hadDataDir, oldDataDir};

    const std::filesystem::path settingsDirectory = std::filesystem::temp_directory_path()
        / ("open-midgard-packet-replay-" + std::to_string(GetTickCount()));
    std::filesystem::create_directories(settingsDirectory);
    struct RemoveSettingsDirectory {
        std::filesystem::path path;
        ~RemoveSettingsDirectory() { std::error_code error; std::filesystem::remove_all(path, error); }
    } removeSettingsDirectory{settingsDirectory};
#if RO_PLATFORM_WINDOWS
    Require(_putenv_s("OPEN_MIDGARD_DATA_DIR", settingsDirectory.string().c_str()) == 0,
        "could not point replay settings at the isolated temporary directory");
#else
    Require(setenv("OPEN_MIDGARD_DATA_DIR", settingsDirectory.string().c_str(), 1) == 0,
        "could not point replay settings at the isolated temporary directory");
#endif

    const ServiceType originalService = g_serviceType;
    const std::string originalAccountAddress = g_accountAddr;
    const std::string originalAccountPort = g_accountPort;
    const int originalPasswordEncrypt = g_passwordEncrypt;
    struct RestoreLoginGlobals {
        ServiceType service;
        std::string address;
        std::string port;
        int passwordEncrypt;
        ~RestoreLoginGlobals() {
            g_serviceType = service;
            g_accountAddr = address;
            g_accountPort = port;
            g_passwordEncrypt = passwordEncrypt;
        }
    } restoreLoginGlobals{originalService, originalAccountAddress, originalAccountPort, originalPasswordEncrypt};
    g_serviceType = ServiceAmerica;
    g_passwordEncrypt = 0;

    const auto runConnect = [&](bool sendConnectInfo, const char* hashOverride, bool forcePasswordHash,
        bool useHashSourceExe, bool useLoginControls = false, const char* setupFailure = nullptr) {
        if (useHashSourceExe) {
            std::ofstream hashSource(settingsDirectory / "synthetic-client.exe", std::ios::binary | std::ios::trunc);
            Require(hashSource.is_open(), "could not create synthetic executable-hash source");
            hashSource << "abc";
            hashSource.close();
            Require(hashSource.good(), "could not finish synthetic executable-hash source");
        }
        std::ofstream settings(settingsDirectory / "open-midgard.ini", std::ios::binary | std::ios::trunc);
        Require(settings.is_open(), "could not write isolated login-settings fixture");
        settings << "[Login]\n"
                 << "SendConnectInfoChanged=" << (sendConnectInfo ? 1 : 0) << "\n"
                 << "ClientHashOverrideMd5=" << (hashOverride ? hashOverride : "") << "\n"
                 << "ClientHashSourceExe=" << (useHashSourceExe ? "synthetic-client.exe" : "") << "\n"
                 << "AccountLoginPacket=plain\n"
                 << "ForcePasswordHashRequest=" << (forcePasswordHash ? 1 : 0) << "\n"
                 << "ClientDateOverride=20080910\n"
                 << "ClientTypeOverride=1\n";
        settings.close();
        Require(settings.good(), "could not finish isolated login-settings fixture");

        if (setupFailure) {
            auto* connection = CRagConnection::instance();
            connection->Disconnect();
            LoginModeReplayAccess mode;
            LoginModeReplayAccess::PrepareHandshakeOnly(mode);
            LoginModeReplayAccess::RunAccountAuthentication(mode);
            Require(!connection->IsOpen() && LoginModeReplayAccess::DisconnectStateCleared(mode)
                && LoginModeReplayAccess::HandshakeCleared(mode)
                && mode.NextSubMode() == CLoginMode::LoginSubMode_Login
                && LoginModeReplayAccess::DeferredStatus(mode) == setupFailure,
                "failed optional send continued to the next account request");
            return std::string{};
        }

        SocketOwner listener(socket(AF_INET, SOCK_STREAM, IPPROTO_TCP));
        Require(listener.value != INVALID_SOCKET, "mock account listener socket creation failed");
        sockaddr_in address{};
        address.sin_family = AF_INET;
        address.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
        address.sin_port = 0;
        Require(bind(listener.value, reinterpret_cast<sockaddr*>(&address), sizeof(address)) == 0,
            "mock account listener bind failed");
        socklen_t addressLength = sizeof(address);
        Require(getsockname(listener.value, reinterpret_cast<sockaddr*>(&address), &addressLength) == 0,
            "mock account listener port query failed");
        Require(listen(listener.value, 1) == 0, "mock account listener setup failed");
        g_accountAddr = "127.0.0.1";
        g_accountPort = std::to_string(ntohs(address.sin_port));

        CRagConnection* const connection = CRagConnection::instance();
        connection->Disconnect();
        LoginModeReplayAccess mode;
        const char user[] = "packet-user";
        const char password[] = "packet-pass";
        if (useLoginControls) {
            struct RestoreMode {
                CMode* mode = SkillPacketReplayAccess::Current();
                int type = SkillPacketReplayAccess::CurrentType();
                ~RestoreMode() { SkillPacketReplayAccess::Restore(mode, type); }
            } restoreMode;
            SkillPacketReplayAccess::Restore(&mode, 0);
            mode.SetLoginPhaseForReplay(CLoginMode::LoginSubMode_Login);
            auto* window = static_cast<UILoginWnd*>(g_windowMgr.MakeWindow(UIWindowMgr::WID_LOGINWND));
            Require(window != nullptr, "could not open the production login form");
            window->SetShow(1);
            window->OnCreate(1024, 768);
            const auto layout = window->GetQtLayout();
            const auto enterField = [&](const loginLayout::Rect& field, const char* value) {
                Require(window->HandleQtMouseDown(window->m_x + field.x + field.width / 2,
                    window->m_y + field.y + field.height / 2), "login field pointer action failed");
                auto* editor = dynamic_cast<UIEditCtrl*>(g_windowMgr.m_editWindow);
                Require(editor != nullptr, "login field did not receive edit focus");
                editor->SetText(value);
            };
            enterField(layout.account, user);
            enterField(layout.password, password);
            Require(std::string(window->GetLoginText()) == user && window->IsPasswordFocused()
                && window->GetPasswordLength() == sizeof(password) - 1 && !window->IsSaveAccountChecked(),
                "login form did not retain its isolated input state");
            UILoginWnd::QtButtonDisplay connect;
            Require(window->GetQtButtonDisplayForQt(0, &connect) && connect.id == 120
                && window->HandleQtMouseDown(connect.x + connect.width / 2, connect.y + connect.height / 2),
                "login form did not handle its Connect button");
            Require(mode.NextSubMode() == CLoginMode::LoginSubMode_ConnectAccount && !connection->IsOpen(),
                "Connect did not queue account connection on the next mode tick");
            mode.OnRun();
        } else {
            Require(mode.SendMsg(CLoginMode::LoginMsg_SetUserId,
                    reinterpret_cast<msgparam_t>(const_cast<char*>(user)), 0, 0) != 0,
                "connect-account username message was rejected");
            Require(mode.SendMsg(CLoginMode::LoginMsg_SetPassword,
                    reinterpret_cast<msgparam_t>(const_cast<char*>(password)), 0, 0) != 0,
                "connect-account password message was rejected");
            mode.OnChangeState(CLoginMode::LoginSubMode_ConnectAccount);
        }
        Require(connection->IsOpen() && LoginModeReplayAccess::IsConnected(mode),
            "ConnectAccount production state did not connect to the local mock listener");
        Require(SelectSocket(listener.value, true, false,
                std::chrono::duration_cast<std::chrono::milliseconds>(kTimeout)) > 0,
            "mock account listener timed out waiting for the production ConnectAccount path");
        SocketOwner accepted(accept(listener.value, nullptr, nullptr));
        Require(accepted.value != INVALID_SOCKET, "mock account listener accept failed");

        std::vector<u8> expectedLogin(55, 0);
        expectedLogin[0] = 0x64;
        expectedLogin[2] = 0x0e;
        expectedLogin[3] = 0x69;
        expectedLogin[4] = 0x32;
        expectedLogin[5] = 0x01;
        std::memcpy(expectedLogin.data() + 6, user, sizeof(user) - 1);
        std::memcpy(expectedLogin.data() + 30, password, sizeof(password) - 1);
        expectedLogin[54] = 1;

        std::vector<u8> expectedStream;
        if (sendConnectInfo) {
            std::vector<u8> connectInfo(26, 0);
            connectInfo[0] = 0x00;
            connectInfo[1] = 0x02;
            std::memcpy(connectInfo.data() + 2, user, sizeof(user) - 1);
            expectedStream.insert(expectedStream.end(), connectInfo.begin(), connectInfo.end());
        }
        if (hashOverride) {
            const std::vector<u8> exeHash{
                0x04, 0x02, 0x00, 0x11, 0x22, 0x33, 0x44, 0x55, 0x66,
                0x77, 0x88, 0x99, 0xaa, 0xbb, 0xcc, 0xdd, 0xee, 0xff};
            expectedStream.insert(expectedStream.end(), exeHash.begin(), exeHash.end());
        } else if (useHashSourceExe) {
            const std::vector<u8> exeHash{
                0x04, 0x02, 0x90, 0x01, 0x50, 0x98, 0x3c, 0xd2, 0x4f,
                0xb0, 0xd6, 0x96, 0x3f, 0x7d, 0x28, 0xe1, 0x7f, 0x72};
            expectedStream.insert(expectedStream.end(), exeHash.begin(), exeHash.end());
        }
        if (forcePasswordHash) {
            expectedStream.push_back(0xdb);
            expectedStream.push_back(0x01);
        } else {
            expectedStream.insert(expectedStream.end(), expectedLogin.begin(), expectedLogin.end());
        }
        const std::vector<u8> captured = ReceiveExactSocket(accepted.value, expectedStream.size());
        Require(captured == expectedStream,
            "ConnectAccount gate emitted a different 0x0200/0x0064 packet sequence than expected");
        const char* const expectedStatus = forcePasswordHash
            ? "Login: waiting for account hash challenge..."
            : "Login: waiting for account server response...";
        Require(g_windowMgr.GetLoginStatus() == expectedStatus,
            "ConnectAccount production flow did not enter the expected account-response wait state");
        Require(SelectSocket(accepted.value, true, false, std::chrono::milliseconds(20)) == 0,
            "ConnectAccount emitted an unexpected extra packet after its expected request sequence");
        if (forcePasswordHash) {
            mode.AdvanceAccountHashTimeout(1500);
            Require(ReceiveExactSocket(accepted.value, expectedLogin.size()) == expectedLogin,
                "optional hash timeout did not send the configured direct login");
            mode.AdvanceAccountHashTimeout(1500);
            Require(SelectSocket(accepted.value, true, false, std::chrono::milliseconds(20)) == 0,
                "optional hash timeout sent a second direct login");
        }
        Require(mode.WaitingForAccountLoginReply(), "direct account request did not arm its reply deadline");
        mode.AdvanceAccountLoginTimeout(14999);
        Require(connection->IsOpen(), "direct account request expired before its reply deadline");
        mode.AdvanceAccountLoginTimeout(15000);
        Require(!connection->IsOpen() && LoginModeReplayAccess::DisconnectStateCleared(mode)
            && mode.NextSubMode() == CLoginMode::LoginSubMode_Login
            && LoginModeReplayAccess::DeferredStatus(mode) == "Login: no account server response. Sign in again to retry.",
            "silent account server did not return direct login to sign-in");
        g_windowMgr.RemoveAllWindows();
        return Hex(captured);
    };

    const std::string disabledStream = runConnect(false, nullptr, false, false);
    const std::string enabledStream = runConnect(true, nullptr, false, false);
    const std::string hashOverrideStream = runConnect(false, "00112233445566778899aabbccddeeff", false, false);
    const std::string passwordHashRequestStream = runConnect(false, nullptr, true, false);
    const std::string hashSourceExeStream = runConnect(false, nullptr, false, true);
    const char* digest = "00112233445566778899aabbccddeeff";
    runConnect(true, digest, false, false);
    runConnect(true, digest, true, false);
    runConnect(true, digest, false, false, false, "Login: failed to send account connection information.");
    runConnect(false, digest, true, false, false, "Login: failed to send the executable hash.");
    SetCase("login_account_controls", "PK46.03", "PK46.03-account-login-send-gates",
        "UILoginWnd pointer controls -> CLoginMode::OnRun -> account connection -> CRagConnection");
    Require(runConnect(false, nullptr, false, false, true) == disabledStream,
        "production login controls differed from the selected plain login stream");
    std::cout << "{\"case_id\":\"login_connect_info_gate\",\"contract_id\":\"PK44.LOGIN-REQUESTS\",\"fixture_id\":\"PK44-0200-connect-info-0204-hash-source-and-01db-password-hash-gates\",\"production_entry\":\"CLoginMode::OnChangeState(ConnectAccount) -> SendConnectInfoChanged -> SendExeHashCheck -> SendPasswordHashRequest/SendPlainAccountLogin\",\"disabled_stream_hex\":\"" << disabledStream << "\",\"enabled_stream_hex\":\"" << enabledStream << "\",\"synthetic_hash_override_stream_hex\":\"" << hashOverrideStream << "\",\"password_hash_request_stream_hex\":\"" << passwordHashRequestStream << "\",\"synthetic_hash_source_exe_stream_hex\":\"" << hashSourceExeStream << "\",\"disabled_gate_sends_only_0064\":true,\"enabled_gate_sends_0200_then_0064\":true,\"default_america_without_hash_source_omits_0204\":true,\"synthetic_hash_override_sends_0204_then_0064\":true,\"relative_synthetic_source_exe_sends_independent_abc_md5\":true,\"default_no_hash_request_sends_0064\":true,\"forced_hash_request_sends_01db_and_waits_for_challenge\":true,\"connect_account_path_uses_local_mock\":true,\"isolated_settings_fixture_removed\":true,\"no_live_credentials_or_server\":true,\"outcome\":\"PASS\"}\n";
}

void LoginCharacterServerEntryRequestReplay(bool returnFromMap = false)
{
    if (returnFromMap) {
        SetCase("return_to_character_select", "PK45.03", "00b3-result-1-selected",
            "map packet loop -> mode switch request -> CLoginMode::OnInit -> character server reconnect");
    } else {
        SetCase("login_character_server_entry_request", "PK44.CHAR-RAW-AID-HANDSHAKE", "PK44-0065-connect-char-entry-request", "CLoginMode::OnChangeState(ConnectChar) -> CRagConnection::SendPacket");
    }
    SocketOwner listener(socket(AF_INET, SOCK_STREAM, IPPROTO_TCP));
    Require(listener.value != INVALID_SOCKET, "mock char-server listener socket creation failed");
    sockaddr_in address{};
    address.sin_family = AF_INET;
    address.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    address.sin_port = 0;
    Require(bind(listener.value, reinterpret_cast<sockaddr*>(&address), sizeof(address)) == 0,
        "mock char-server listener bind failed");
    socklen_t addressLength = sizeof(address);
    Require(getsockname(listener.value, reinterpret_cast<sockaddr*>(&address), &addressLength) == 0,
        "mock char-server listener port query failed");
    Require(listen(listener.value, 1) == 0, "mock char-server listener setup failed");

    struct RestoreSessionEntryFields {
        u32 aid = g_session.m_aid;
        u32 authCode = g_session.m_authCode;
        u32 userLevel = g_session.m_userLevel;
        u8 sex = g_session.m_sex;
        char charServerAddr[sizeof(g_session.m_charServerAddr)]{};
        int charServerPort = g_session.m_charServerPort;
        RestoreSessionEntryFields() { std::memcpy(charServerAddr, g_session.m_charServerAddr, sizeof(charServerAddr)); }
        ~RestoreSessionEntryFields() {
            g_session.m_aid = aid;
            g_session.m_authCode = authCode;
            g_session.m_userLevel = userLevel;
            g_session.m_sex = sex;
            std::memcpy(g_session.m_charServerAddr, charServerAddr, sizeof(charServerAddr));
            g_session.m_charServerPort = charServerPort;
        }
    } restoreSession;
    g_session.m_aid = 0x11223344u;
    g_session.m_authCode = 0x55667788u;
    g_session.m_userLevel = 0x99aabbccu;
    g_session.m_sex = 1;

    const u16 charPort = ntohs(address.sin_port);
    LoginModeReplayAccess mode;
    CRagConnection* const connection = CRagConnection::instance();
    connection->Disconnect();
    if (returnFromMap) {
        std::strcpy(g_session.m_charServerAddr, "127.0.0.1");
        g_session.m_charServerPort = charPort;
        g_session.m_pendingReturnToCharSelect = 0;
        CGameMode map;
        SkillPacketReplayAccess::SetCurrent(&map);
        LoopbackPeer mapPeer(*connection);
        Require(map.SendMsg(CGameMode::GameMsg_RequestReturnToCharSelect, 0, 0, 0)
                && mapPeer.ReceiveExact(3) == std::vector<u8>{0xb2, 0, 1},
            "map did not send the production return-to-character-select request");
        CGameModePacketRouter router;
        RegisterDefaultGameModePacketHandlers(router);
        const u64 generation = g_modeMgr.GetOperationGeneration();
        g_windowMgr.PushChatEvent("Map chat before character select", 0x00ffffff, 0);
        ITEM_INFO item{};
        item.m_itemIndex = 2;
        item.m_num = 1;
        item.SetItemId(501);
        g_session.SetInventoryItem(item);
        mapPeer.Send({0xb3, 0});
        WaitKernelPending(PacketStreamReplayAccess::Native(*connection), 2);
        Require(ProcessGameModePacketLoop(map, *connection, router, 1).packetsDispatched == 0
                && connection->IsOpen() && g_modeMgr.GetOperationGeneration() == generation
                && g_session.GetInventoryItemByIndex(2) && !g_windowMgr.GetChatEvents().empty()
                && GetPendingDisconnectAction() == PendingDisconnectAction::ReturnToCharSelect,
            "partial return acknowledgment advanced the map transition");
        mapPeer.Send({1, 0xb3, 0, 1});
        WaitKernelPending(PacketStreamReplayAccess::Native(*connection), 4);
        const auto result = ProcessGameModePacketLoop(map, *connection, router, 4);
        Require(result.packetsDispatched == 1 && !connection->IsOpen()
                && GetPendingDisconnectAction() == PendingDisconnectAction::None
                && g_windowMgr.GetChatEvents().empty()
                && g_session.GetInventoryItems().empty()
                && g_session.m_pendingReturnToCharSelect == 1
                && g_modeMgr.GetOperationGeneration() == generation + 1
                && g_modeMgr.GetLastOperation() == ModeOperationKind::Switch
                && g_modeMgr.GetRequestedModeType() == 0,
            "successful return acknowledgment did not clean up the map and queue login exactly once");
        SkillPacketReplayAccess::Restore(&mode, 0);
        mode.OnInit("");
        Require(g_session.m_pendingReturnToCharSelect == 0,
            "login initialization left the character-select request pending");
        SkillPacketReplayAccess::SetCurrent(nullptr);
    } else {
        LoginModeReplayAccess::SeedCharServerForConnect(
            mode, inet_addr("127.0.0.1"), static_cast<s16>(charPort));
        mode.OnChangeState(CLoginMode::LoginSubMode_ConnectChar);
    }
    Require(connection->IsOpen() && LoginModeReplayAccess::IsConnected(mode),
        "ConnectChar production state did not connect to the local mock listener");
    Require(SelectSocket(listener.value, true, false,
            std::chrono::duration_cast<std::chrono::milliseconds>(kTimeout)) > 0,
        "mock char-server listener timed out waiting for ConnectChar");
    SocketOwner accepted(accept(listener.value, nullptr, nullptr));
    Require(accepted.value != INVALID_SOCKET, "mock char-server listener accept failed");

    const std::vector<u8> expected{
        0x65, 0x00, 0x44, 0x33, 0x22, 0x11, 0x88, 0x77, 0x66,
        0x55, 0xcc, 0xbb, 0xaa, 0x99, 0x00, 0x00, 0x01};
    const std::vector<u8> captured = ReceiveExactSocket(accepted.value, expected.size());
    Require(captured == expected,
        "ConnectChar production state emitted a different independent 0x0065 field fixture");
    Require(g_windowMgr.GetLoginStatus() == "Login: waiting for character list...",
        "ConnectChar did not enter its production character-list wait status");
    Require(!mode.CharacterKeepaliveTick(), "character keepalive armed before authentication");
    const std::vector<u8> charServerReply{
        0x44, 0x33, 0x22, 0x11,
        0x6b, 0x00, 0x18, 0x00,
        0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0};
    Require(send(accepted.value, reinterpret_cast<const char*>(charServerReply.data()),
                 static_cast<int>(charServerReply.size()), 0) == static_cast<int>(charServerReply.size()),
        "mock char server did not send raw AID echo plus selected-source empty character list");
    Require(SelectSocket(PacketStreamReplayAccess::Native(*connection), true, false,
            std::chrono::duration_cast<std::chrono::milliseconds>(kTimeout)) > 0,
        "mock char-server reply did not become readable");
    LoginModeReplayAccess::RunPollNetwork(mode);
    Require(g_windowMgr.GetLoginStatus() == "Login: no characters on account."
            && mode.NextSubMode() == CLoginMode::LoginSubMode_CharSelect && !mode.WaitingForCharacterList(),
        "ConnectChar did not consume the raw AID and dispatch the following framed character list");
    Require(mode.CharacterKeepaliveTick().has_value(), "accepted character list did not arm keepalive");
    mode.EnterCharacterSelectionForReplay();
    const u32 wrapStart = 0xfffffff0u;
    mode.SetCharacterKeepaliveTick(wrapStart);
    mode.TickCharacterKeepalive(wrapStart + 11999u);
    Require(SelectSocket(accepted.value, true, false, std::chrono::milliseconds(25)) == 0,
        "character keepalive was sent before its deadline across tick rollover");
    const std::vector<u8> keepalive{0x87, 1, 0x44, 0x33, 0x22, 0x11};
    u32 tick = wrapStart + 12000u;
    mode.TickCharacterKeepalive(tick);
    Require(ReceiveExactSocket(accepted.value, keepalive.size()) == keepalive,
        "character selection keepalive did not send the current AID");
    mode.TickCharacterKeepalive(tick);
    Require(SelectSocket(accepted.value, true, false, std::chrono::milliseconds(25)) == 0,
        "character keepalive sent twice at the same deadline");
    for (const auto phase : {CLoginMode::LoginSubMode_MakeChar, CLoginMode::LoginSubMode_DeleteChar,
             CLoginMode::LoginSubMode_CharSelectReturn}) {
        mode.SetLoginPhaseForReplay(phase);
        tick += 12000u;
        mode.TickCharacterKeepalive(tick);
        Require(ReceiveExactSocket(accepted.value, keepalive.size()) == keepalive,
            "character operation did not preserve the keepalive cadence");
    }
    tick += 12000u;
    for (const auto phase : {CLoginMode::LoginSubMode_ConnectAccount, CLoginMode::LoginSubMode_SelectChar,
             CLoginMode::LoginSubMode_ZoneConnect}) {
        mode.SetLoginPhaseForReplay(phase);
        mode.TickCharacterKeepalive(tick);
    }
    Require(SelectSocket(accepted.value, true, false, std::chrono::milliseconds(25)) == 0,
        "character keepalive leaked into account, map selection, or the map connection");
    connection->Disconnect();
    if (returnFromMap) {
        g_windowMgr.RemoveAllWindows();
        std::cout << "{\"case_id\":\"return_to_character_select\",\"outcome\":\"PASS\"}\n";
        return;
    }

    auto& silentMode = mode;
    LoginModeReplayAccess::SeedCharServerForConnect(
        silentMode, inet_addr("127.0.0.1"), static_cast<s16>(charPort));
    silentMode.OnChangeState(CLoginMode::LoginSubMode_ConnectChar);
    Require(!silentMode.CharacterKeepaliveTick(), "reconnecting carried the previous keepalive deadline");
    Require(SelectSocket(listener.value, true, false,
            std::chrono::duration_cast<std::chrono::milliseconds>(kTimeout)) > 0,
        "silent char-server listener did not receive the second connection");
    SocketOwner silentPeer(accept(listener.value, nullptr, nullptr));
    Require(silentPeer.value != INVALID_SOCKET && ReceiveExactSocket(silentPeer.value, expected.size()) == expected,
        "silent char-server did not receive the entry packet");
    Require(send(silentPeer.value, reinterpret_cast<const char*>(charServerReply.data()), 4, 0) == 4,
        "silent char-server could not send the raw account echo");
    Require(SelectSocket(PacketStreamReplayAccess::Native(*connection), true, false,
            std::chrono::duration_cast<std::chrono::milliseconds>(kTimeout)) > 0,
        "silent char-server account echo did not become readable");
    LoginModeReplayAccess::RunPollNetwork(silentMode);
    silentMode.AdvanceCharacterListTimeout(14999);
    Require(connection->IsOpen() && silentMode.WaitingForCharacterList(), "character-list wait ended early");
    silentMode.AdvanceCharacterListTimeout(15000);
    Require(!connection->IsOpen() && !silentMode.WaitingForCharacterList()
        && silentMode.NextSubMode() == CLoginMode::LoginSubMode_Login
        && g_windowMgr.GetLoginStatus() == "Login: no character list received. Sign in again to retry.",
        "silent char-server did not return to sign-in at the deadline");
    g_windowMgr.RemoveAllWindows();
    std::cout << "{\"case_id\":\"login_character_server_entry_request\",\"contract_id\":\"PK44.CHAR-RAW-AID-HANDSHAKE\",\"fixture_id\":\"PK44-0065-connect-char-entry-request-and-raw-aid\",\"production_entry\":\"CLoginMode::OnChangeState(ConnectChar) -> CRagConnection::Connect/ExpectRawAccountIdEcho/SendPacket -> RecvPacket -> PollNetwork\",\"expected_packet_hex\":\"" << Hex(expected) << "\",\"captured_packet_hex\":\"" << Hex(captured) << "\",\"char_server_reply_hex\":\"" << Hex(charServerReply) << "\",\"frame_length\":17,\"opcode\":\"0x0065\",\"account_id\":287454020,\"raw_echo_hex\":\"44332211\",\"following_frame_hex\":\"6b0018000000000000000000000000000000000000000000\",\"empty_character_list_dispatched\":true,\"next_submode_char_select\":true,\"network_scope\":\"loopback mock char server only\",\"outcome\":\"PASS\"}\n";
}

void RawAccountIdPrefixBoundaryReplay()
{
    SetCase("raw_account_id_prefix_boundaries", "PK04.RAW-AID", "PK04-raw-aid-literal-prefixes", "CRagConnection::ExpectRawAccountIdEcho -> RecvPacket -> opcode-framed suffix");
    struct PrefixCase {
        u32 accountId;
        std::array<u8, 4> bytes;
        const char* label;
    };
    const std::array<PrefixCase, 3> cases{{
        {0x12345678u, {0x78, 0x56, 0x34, 0x12}, "ordinary"},
        {0xA1B2006Cu, {0x6c, 0x00, 0xb2, 0xa1}, "fixed_006c_collision"},
        {0xA1B20069u, {0x69, 0x00, 0xb2, 0xa1}, "variable_0069_collision"},
    }};
    const std::vector<u8> expectedFrame{
        0x6b, 0x00, 0x18, 0x00,
        0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0};
    const std::vector<u8> nextFramedPacket{0x6c, 0x00, 0x00};
    for (const PrefixCase& fixture : cases) {
        for (size_t split = 1; split <= fixture.bytes.size(); ++split) {
            const std::string caseId = std::string("raw_aid_") + fixture.label + "_split_" + std::to_string(split);
            SetCase(caseId, "PK04.RAW-AID", "PK04-raw-aid-literal-prefixes", "CRagConnection::ExpectRawAccountIdEcho -> RecvPacket -> opcode-framed suffix");
            TestConnection connection;
            LoopbackPeer peer(connection);
            Require(connection.ExpectRawAccountIdEcho(fixture.accountId),
                "production connection refused to arm the raw account-ID prefix");
            const std::vector<u8> prefix(fixture.bytes.begin(), fixture.bytes.begin() + split);
            peer.Send(prefix);
            std::vector<u8> received;
            if (split < fixture.bytes.size()) {
                PumpUntilBuffered(connection, static_cast<int>(split));
                Require(!Receive(connection, received) && connection.BufferedBytes() == static_cast<int>(split),
                    "partial raw account-ID prefix was delivered or consumed prematurely");
            } else {
                WaitReadable(connection, Clock::now() + kTimeout);
                Require(!Receive(connection, received) && connection.BufferedBytes() == 0,
                    "complete raw echo without a framed suffix produced a packet");
            }
            std::vector<u8> suffix(fixture.bytes.begin() + split, fixture.bytes.end());
            suffix.insert(suffix.end(), expectedFrame.begin(), expectedFrame.end());
            suffix.insert(suffix.end(), nextFramedPacket.begin(), nextFramedPacket.end());
            peer.Send(suffix);
            const std::vector<u8> captured = PumpUntilPacket(connection);
            Require(captured == expectedFrame,
                "validated raw AID prefix changed or consumed the adjacent framed response");
            const std::vector<u8> capturedNext = PumpUntilPacket(connection);
            Require(capturedNext == nextFramedPacket,
                "raw-prefix expectation was not cleared exactly once after matching the AID");
            Require(connection.IsOpen(), "valid raw AID prefix unexpectedly closed the connection");
            std::cout << "{\"case_id\":\"" << caseId << "\",\"contract_id\":\"PK04.RAW-AID\",\"fixture_id\":\"PK04-raw-aid-literal-prefixes\",\"production_entry\":\"ExpectRawAccountIdEcho -> RecvPacket\",\"account_id_hex\":\"" << Hex(std::vector<u8>(fixture.bytes.begin(), fixture.bytes.end())) << "\",\"account_id_literal\":\"" << fixture.label << "\",\"split_after_bytes\":" << split << ",\"incomplete_prefix_delivery\":false,\"following_frame_expected_hex\":\"" << Hex(expectedFrame) << "\",\"following_frame_captured_hex\":\"" << Hex(captured) << "\",\"next_frame_expected_hex\":\"" << Hex(nextFramedPacket) << "\",\"next_frame_captured_hex\":\"" << Hex(capturedNext) << "\",\"framed_suffix_preserved\":true,\"expectation_cleared_once\":true,\"connection_open\":true,\"outcome\":\"PASS\"}\n";
        }
    }

    SetCase("raw_account_id_mismatch_rejected", "PK04.RAW-AID", "PK04-raw-aid-mismatch-and-eof", "CRagConnection::ExpectRawAccountIdEcho -> RecvPacket mismatch close");
    {
        TestConnection connection;
        LoopbackPeer peer(connection);
        Require(connection.ExpectRawAccountIdEcho(0x12345678u), "mismatch fixture could not arm expected AID");
        const std::vector<u8> mismatchAndFrame{0x79,0x56,0x34,0x12,0x6b,0x00,0x18,0x00,
            0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0};
        peer.Send(mismatchAndFrame);
        std::vector<u8> captured;
        const auto deadline = Clock::now() + kTimeout;
        while (connection.IsOpen() && Clock::now() < deadline) {
            WaitReadable(connection, deadline);
            if (Receive(connection, captured)) break;
        }
        Require(!connection.IsOpen() && connection.BufferedBytes() == 0 && captured.empty(),
            "mismatched four-byte account echo was not rejected before framed bytes");
        std::cout << "{\"case_id\":\"raw_account_id_mismatch_rejected\",\"contract_id\":\"PK04.RAW-AID\",\"fixture_id\":\"PK04-raw-aid-mismatch-and-eof\",\"expected_aid_hex\":\"78563412\",\"received_aid_hex\":\"79563412\",\"following_frame_dispatched\":false,\"connection_open\":false,\"buffered_bytes\":0,\"outcome\":\"PASS\"}\n";
    }

    for (size_t partial = 0; partial < 4; ++partial) {
        SetCase("raw_account_id_eof_" + std::to_string(partial), "PK04.RAW-AID", "PK04-raw-aid-mismatch-and-eof", "CRagConnection::ExpectRawAccountIdEcho -> RecvPacket EOF");
        TestConnection connection;
        LoopbackPeer peer(connection);
        Require(connection.ExpectRawAccountIdEcho(0x12345678u), "EOF fixture could not arm expected AID");
        if (partial > 0) {
            const std::vector<u8> prefix{0x78,0x56,0x34};
            peer.Send(std::vector<u8>(prefix.begin(), prefix.begin() + partial));
            PumpUntilBuffered(connection, static_cast<int>(partial));
        }
        CloseSocket(peer.peer.value);
        peer.peer.value = INVALID_SOCKET;
        WaitReadable(connection, Clock::now() + kTimeout);
        std::vector<u8> captured;
        Require(!Receive(connection, captured) && !connection.IsOpen() && connection.BufferedBytes() == 0,
            "EOF during raw AID prefix did not close and clear the receive state");
        std::cout << "{\"case_id\":\"raw_account_id_eof_" << partial << "\",\"contract_id\":\"PK04.RAW-AID\",\"fixture_id\":\"PK04-raw-aid-mismatch-and-eof\",\"partial_prefix_bytes\":" << partial << ",\"packet_delivered\":false,\"connection_open\":false,\"buffered_bytes\":0,\"outcome\":\"PASS\"}\n";
    }

    SetCase("raw_account_id_reconnect_clears_policy", "PK04.RAW-AID", "PK04-raw-aid-mismatch-and-eof", "CRagConnection::Connect/Disconnect lifecycle -> ordinary framed receive");
    {
        TestConnection connection;
        {
            LoopbackPeer peer(connection);
            Require(connection.ExpectRawAccountIdEcho(0x12345678u), "reconnect fixture could not arm expected AID");
            peer.Send({0x78,0x56});
            PumpUntilBuffered(connection, 2);
        }
        const std::vector<u8> expectedOrdinary{0x6c,0x00,0x00};
        LoopbackPeer reconnected(connection);
        reconnected.Send(expectedOrdinary);
        const std::vector<u8> captured = PumpUntilPacket(connection);
        Require(captured == expectedOrdinary && connection.IsOpen(),
            "new ordinary connection inherited the previous raw account-ID expectation");
        std::cout << "{\"case_id\":\"raw_account_id_reconnect_clears_policy\",\"contract_id\":\"PK04.RAW-AID\",\"fixture_id\":\"PK04-raw-aid-mismatch-and-eof\",\"reconnected_frame_expected_hex\":\"6c0000\",\"reconnected_frame_captured_hex\":\"" << Hex(captured) << "\",\"stale_prefix_policy_cleared\":true,\"outcome\":\"PASS\"}\n";
    }
}

void LoginCharacterRefusalReplay()
{
    SetCase("login_character_refusal", "PK44.CHAR-LIST-ENTRY", "PK44-006c-refuse-enter-selected-source", "CLoginMode::OnRefuseChar");
    CRagConnection* const connection = CRagConnection::instance();
    connection->Disconnect();
    LoopbackPeer peer(*connection);
    LoginModeReplayAccess mode;
    LoginModeReplayAccess::SetConnected(mode, true);
    constexpr auto refusalReason = "Character server denied entry. Sign in again to retry.";
#if RO_PLATFORM_WINDOWS
    RefusalDialogProbe dialogProbe(refusalReason);
#endif
    const std::vector<u8> packet{0x6c, 0x00, 0x00};
    peer.Send(packet);
    const auto receiveDeadline = Clock::now() + kTimeout;
    while (g_windowMgr.GetLoginStatus() != refusalReason
           && Clock::now() < receiveDeadline) {
        LoginModeReplayAccess::RunPollNetwork(mode);
        if (g_windowMgr.GetLoginStatus() != refusalReason) {
            std::this_thread::sleep_for(std::chrono::milliseconds(1));
        }
    }
    Require(g_windowMgr.GetLoginStatus() == refusalReason,
        "production PollNetwork did not frame and dispatch selected-source 0x006C");
    Require(mode.NextSubMode() == CLoginMode::LoginSubMode_Login,
        "0x006C refusal did not schedule return to Login");
    Require(!LoginModeReplayAccess::IsConnected(mode), "0x006C refusal did not clear char-server connected state");
    Require(!connection->IsOpen(), "0x006C refusal did not close the active char-server connection");
#if RO_PLATFORM_WINDOWS
    Require(g_refusalDialogMatched, "the native 0x006C dialog omitted the denial and acknowledgement");
#endif
    mode.EnterPendingSubModeForReplay();
    Require(g_windowMgr.m_loginWnd && g_windowMgr.m_loginWnd->m_show
            && g_windowMgr.GetLoginStatus() == refusalReason,
        "0x006C retry did not open sign-in with the refusal reason");
    g_windowMgr.RemoveAllWindows();
    std::cout << "{\"case_id\":\"login_character_refusal\",\"contract_id\":\"PK44.CHAR-LIST-ENTRY\",\"fixture_id\":\"PK44-006c-refuse-enter-selected-source\",\"production_entry\":\"CRagConnection::RecvPacket -> CLoginMode::PollNetwork -> OnRefuseChar -> ShowLoginErrorDialog -> Disconnect -> Login\",\"input_frame_hex\":\"" << Hex(packet) << "\",\"frame_length\":3,\"result\":0,\"status\":\"Character server denied entry. Sign in again to retry.\",\"connected_state_cleared\":true,\"returns_to_login\":true,\"connection_closed\":true,\"native_dialog_controls_verified\":" << (RO_PLATFORM_WINDOWS ? "true" : "false") << ",\"outcome\":\"PASS\"}\n";
}

enum class ZoneEntryFixture { Selected, PacketVer22, LegacyCompact, LegacyPadded };

void LoginZoneServerNotificationReplay(ZoneEntryFixture fixture = ZoneEntryFixture::Selected)
{
    using namespace ro::net;
    const bool packetVer22 = fixture == ZoneEntryFixture::PacketVer22;
    const bool padded = fixture == ZoneEntryFixture::LegacyPadded;
    const bool legacy = padded || fixture == ZoneEntryFixture::LegacyCompact;
    const auto layout = padded ? ZoneConnectPacketLayout::Padded22
        : packetVer22 ? ZoneConnectPacketLayout::Legacy26 : ZoneConnectPacketLayout::Compact19;
    const auto& zone = GetActiveZonePacketProfile();
    const u16 opcode = legacy ? 0x0072 : packetVer22 ? 0x009b : 0x0436;
    Require(zone.wantToConnectionLayout == layout && zone.wantToConnection == opcode, "wrong zone profile");
    if (legacy) {
        Require(GetActiveMapReceiveProfile().id == PacketVersionId::PacketVer22
            && GetActiveMapGameplaySendProfile().id == (padded ? MapGameplaySendProfileId::PacketVer22
                                                              : MapGameplaySendProfileId::Legacy),
            "historical zone override selected the wrong gameplay or receive profile");
    }
    SetCase("login_zone_server_notification", "PK44.CHAR-LIST-ENTRY", "PK44-0071-zonesvr-selected-source", "CRagConnection::RecvPacket -> CLoginMode::PollNetwork -> OnNotifyZonesvr");
    CRagConnection* const connection = CRagConnection::instance();
    connection->Disconnect();
    LoopbackPeer peer(*connection);
    SocketOwner zoneListener(socket(AF_INET, SOCK_STREAM, IPPROTO_TCP));
    Require(zoneListener.value != INVALID_SOCKET, "mock zone-server socket creation failed");
    sockaddr_in zoneAddress{};
    zoneAddress.sin_family = AF_INET;
    zoneAddress.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    Require(bind(zoneListener.value, reinterpret_cast<sockaddr*>(&zoneAddress), sizeof(zoneAddress)) == 0
        && listen(zoneListener.value, 1) == 0, "mock zone-server listener setup failed");
    socklen_t zoneAddressLength = sizeof(zoneAddress);
    Require(getsockname(zoneListener.value, reinterpret_cast<sockaddr*>(&zoneAddress), &zoneAddressLength) == 0,
        "mock zone-server port query failed");
    const u16 zonePort = ntohs(zoneAddress.sin_port);
    LoginModeReplayAccess mode;
    mode.EnterCharacterSelectionForReplay();
    LoginModeReplayAccess::SeedCharacterForSelection(mode, 7);
    mode.GetCharInfo()[0].GID = 0x10203040u;
    Require(mode.SendMsg(CLoginMode::LoginMsg_SelectCharacter, 0, 0, 0), "zone reply fixture could not select the character");
    mode.EnterPendingSubModeForReplay();
    Require(peer.ReceiveExact(3) == std::vector<u8>{0x66, 0x00, 0x07},
        "zone reply fixture did not send its selection request");
    std::vector<u8> packet(28, 0);
    packet[0] = 0x71;
    packet[1] = 0x00;
    packet[2] = 0x40;
    packet[3] = 0x30;
    packet[4] = 0x20;
    packet[5] = 0x10;
    std::memcpy(packet.data() + 6, "prontera.gat", 12);
    packet[22] = 127;
    packet[23] = 0;
    packet[24] = 0;
    packet[25] = 1;
    packet[26] = static_cast<u8>(zonePort);
    packet[27] = static_cast<u8>(zonePort >> 8);

    const u32 oldGid = g_session.m_gid;
    char oldMap[sizeof(g_session.m_curMap)]{};
    std::memcpy(oldMap, g_session.m_curMap, sizeof(oldMap));
    const LocalGuildInfo oldLocalGuild = g_session.m_localGuild;
    const ro::guild::WindowState oldGuildWindow = g_session.m_guildWindow;
    const u16 oldPlayerFont = g_session.m_playerFont;
    g_session.m_playerFont = 0xabcd;
    g_session.m_localGuild.guildId = 99;
    g_session.m_localGuild.name = "stale-guild";
    g_session.m_guildWindow.id = 99;
    g_session.m_guildWindow.loaded = true;
    g_session.m_guildWindow.name = "stale-window";

    peer.Send(packet);
    const auto receiveDeadline = Clock::now() + kTimeout;
    while (connection->IsOpen() && Clock::now() < receiveDeadline) {
        LoginModeReplayAccess::RunPollNetwork(mode);
        if (connection->IsOpen()) {
            std::this_thread::sleep_for(std::chrono::milliseconds(1));
        }
    }
    Require(g_session.m_gid == 0x10203040u && std::string(g_session.m_curMap) == "prontera",
        "0x0071 character ID or map extension parsing differs from the selected-source fixture");
    Require(g_session.m_playerFont == 0, "new character inherited the previous character's font");
    Require(LoginModeReplayAccess::ZoneEndpointMatches(mode, zonePort),
        "0x0071 zone IP or port conversion differs from selected-source wire bytes");
    Require(g_session.m_localGuild.guildId == 0 && g_session.m_localGuild.name.empty()
            && g_session.m_guildWindow.id == 0 && !g_session.m_guildWindow.loaded
            && g_session.m_guildWindow.name.empty(),
        "0x0071 map-session transition retained stale local guild state");
    Require(mode.NextSubMode() == CLoginMode::LoginSubMode_ZoneConnect,
        "0x0071 did not transition to ZoneConnect");
    Require(!LoginModeReplayAccess::IsConnected(mode) && !connection->IsOpen(),
        "0x0071 did not clear char-server connection state");

    const u32 oldAid = g_session.m_aid;
    const u32 oldAuth = g_session.m_authCode;
    const u8 oldSex = g_session.m_sex;
    const auto oldModeManager = g_modeMgr;
    const u32 oldServerTime = g_session.GetServerTime();
    const int oldX = g_session.m_playerPosX;
    const int oldY = g_session.m_playerPosY;
    const int oldDir = g_session.m_playerDir;
    g_session.m_aid = legacy ? 0x11220081 : 0x11223344;
    g_session.m_authCode = 0x55667788;
    g_session.m_sex = 1;
    const u32 beforeZoneConnect = timeGetTime();
    mode.EnterPendingSubModeForReplay();
    Require(connection->IsOpen() && LoginModeReplayAccess::IsConnected(mode),
        "ZoneConnect did not open the endpoint from 0x0071");
    Require(g_windowMgr.m_waitWnd && g_windowMgr.m_waitWnd->m_show
            && g_windowMgr.m_waitWnd->m_waitMsg == "Connecting to zone server...",
        "world-entry handoff omitted the wait window before map authentication");
    Require(SelectSocket(zoneListener.value, true, false, std::chrono::milliseconds(2000)) > 0,
        "zone listener did not receive the production connection");
    SocketOwner zonePeer(accept(zoneListener.value, nullptr, nullptr));
    Require(zonePeer.value != INVALID_SOCKET, "zone listener could not accept the production connection");
    const auto request = ReceiveExactSocket(zonePeer.value, packetVer22 ? 26 : padded ? 22 : 19);
    const std::array<u8, 12> identity{legacy ? u8{0x81} : u8{0x44}, legacy ? u8{0} : u8{0x33},
        0x22, 0x11, 0x40, 0x30, 0x20, 0x10,
        0x88, 0x77, 0x66, 0x55};
    const auto matchesField = [&](size_t expectedOffset, size_t wireOffset) {
        return std::equal(identity.begin() + expectedOffset, identity.begin() + expectedOffset + 4,
            request.begin() + wireOffset);
    };
    const size_t aidOffset = packetVer22 ? 4 : padded ? 5 : 2;
    const size_t gidOffset = packetVer22 || padded ? 9 : 6;
    const size_t authOffset = packetVer22 ? 17 : padded ? 13 : 10;
    const size_t tickOffset = authOffset + 4;
    u32 clientTick = 0;
    for (unsigned i = 0; i < 4; ++i) clientTick |= u32(request[tickOffset + i]) << (8 * i);
    Require(request[0] == static_cast<u8>(opcode) && request[1] == static_cast<u8>(opcode >> 8)
        && matchesField(0, aidOffset) && matchesField(4, gidOffset) && matchesField(8, authOffset)
        && clientTick - beforeZoneConnect <= timeGetTime() - beforeZoneConnect
        && request.back() == 1, "zone request fields differ from the profile registry");
    Require(SelectSocket(zonePeer.value, true, false, std::chrono::milliseconds(30)) == 0,
        "selected zone request exceeded its registered frame length");
    const std::vector<u8> aidEcho = legacy ? std::vector<u8>{0x81, 0, 0x22, 0x11}
        : std::vector<u8>{0x83, 0x02, 0x44, 0x33, 0x22, 0x11};
    const auto sendZoneBytes = [](SOCKET peer, const u8* data, int length) {
        Require(::send(peer, reinterpret_cast<const char*>(data), length, 0) == length,
            "mock zone peer could not send its reply");
    };
    sendZoneBytes(zonePeer.value, aidEcho.data(), 3);
    WaitKernelPending(PacketStreamReplayAccess::Native(*connection), 3);
    LoginModeReplayAccess::RunPollNetwork(mode);
    Require(mode.WaitingForZoneEntry() && PacketStreamReplayAccess::BufferedBytes(*connection) == 3,
        "fragmented map account echo changed world-entry state");
    std::vector<u8> echoRemainder(aidEcho.begin() + 3, aidEcho.end());
    if (!legacy) echoRemainder.insert(echoRemainder.end(), aidEcho.begin(), aidEcho.end());
    sendZoneBytes(zonePeer.value, echoRemainder.data(), static_cast<int>(echoRemainder.size()));
    WaitKernelPending(PacketStreamReplayAccess::Native(*connection), static_cast<int>(echoRemainder.size()));
    LoginModeReplayAccess::RunPollNetwork(mode);
    Require(mode.WaitingForZoneEntry() && !PacketStreamReplayAccess::BufferedBytes(*connection)
        && g_modeMgr.GetOperationGeneration() == oldModeManager.GetOperationGeneration(),
        "matching account echo opened the world before authentication");
    const std::vector<u8> acceptEnter = legacy
        ? std::vector<u8>{0x73, 0, 0x78, 0x56, 0x34, 0x12, 0x27, 0x0b, 0x86, 5, 5}
        : std::vector<u8>{0xeb, 0x02, 0x78, 0x56, 0x34, 0x12, 0x27, 0x0b, 0x86, 5, 5, 0x34, 0x12};
    Require(::send(zonePeer.value, reinterpret_cast<const char*>(acceptEnter.data()),
        static_cast<int>(acceptEnter.size()), 0) == static_cast<int>(acceptEnter.size()),
        "mock zone peer could not send acceptance");
    const auto acceptDeadline = Clock::now() + kTimeout;
    while (g_modeMgr.GetOperationGeneration() == oldModeManager.GetOperationGeneration() && Clock::now() < acceptDeadline) {
        LoginModeReplayAccess::RunPollNetwork(mode);
        if (g_modeMgr.GetOperationGeneration() == oldModeManager.GetOperationGeneration()) {
            std::this_thread::sleep_for(std::chrono::milliseconds(1));
        }
    }
    Require(g_modeMgr.GetOperationGeneration() != oldModeManager.GetOperationGeneration()
        && g_modeMgr.GetRequestedModeType() == 1 && g_session.m_playerPosX == 156
        && g_session.m_playerPosY == 184 && g_session.m_playerDir == 6 && connection->IsOpen()
        && !mode.WaitingForZoneEntry() && g_session.m_playerFont == (legacy ? 0 : 0x1234),
        "selected zone acceptance did not schedule GameMode with the accepted position and font");
    connection->Disconnect();
    g_modeMgr = oldModeManager;
    enum class EntryFailure { Unavailable, DuplicateSession, UnknownBan, Refusal, EchoMismatch, Eof, Timeout };
    struct ZoneFailureSample { EntryFailure failure; u8 opcode; u8 result; const char* expected; };
    const ZoneFailureSample failures[] = {
        {EntryFailure::Unavailable, 0x81, 1, "Map server is unavailable. Sign in again to retry."},
        {EntryFailure::DuplicateSession, 0x81, 8, "Map server still recognizes the previous session. Sign in again to retry."},
        {EntryFailure::UnknownBan, 0x81, 3, "Map server denied world authentication (code 3). Sign in again to retry."},
        {EntryFailure::Refusal, 0x6a, 3, "Map server rejected the world-entry request (code 3). Sign in again to retry."},
        {EntryFailure::Refusal, 0x74, 3, "Map server rejected the world-entry request (code 3). Sign in again to retry."},
        {EntryFailure::EchoMismatch, 0, 0, "Map server replied with a different account ID. Sign in again to retry."},
        {EntryFailure::Eof, 0, 0, "Map server closed the connection before world entry. Sign in again to retry."},
        {EntryFailure::Timeout, 0, 0, "Map server did not confirm world entry. Sign in again to retry."},
    };
    for (const auto& sample : failures) {
        if (sample.opcode == 0x74 && !legacy) continue;
#if RO_PLATFORM_WINDOWS
        RefusalDialogProbe dialogProbe(sample.expected);
#endif
        LoginModeReplayAccess attempt;
        attempt.ConnectToZoneForReplay(zonePort);
        Require(attempt.WaitingForZoneEntry() && connection->IsOpen(), "zone failure fixture did not start entry");
        Require(SelectSocket(zoneListener.value, true, false, std::chrono::milliseconds(2000)) > 0,
            "zone failure fixture did not connect to the listener");
        SocketOwner failedPeer(accept(zoneListener.value, nullptr, nullptr));
        Require(failedPeer.value != INVALID_SOCKET, "zone failure fixture could not accept connection");
        ReceiveExactSocket(failedPeer.value, request.size());
        if (sample.failure == EntryFailure::EchoMismatch) {
            std::vector<u8> badEcho(aidEcho.begin(), aidEcho.end());
            badEcho[legacy ? 0 : 2] ^= 0xff;
            badEcho.insert(badEcho.end(), acceptEnter.begin(), acceptEnter.end());
            sendZoneBytes(failedPeer.value, badEcho.data(), static_cast<int>(badEcho.size()));
            WaitKernelPending(PacketStreamReplayAccess::Native(*connection), static_cast<int>(badEcho.size()));
            attempt.OnUpdate();
        } else if (sample.opcode != 0) {
            std::vector<u8> refusal(sample.opcode == 0x6a ? 23 : 3, 0);
            refusal[0] = sample.opcode;
            refusal[2] = sample.result;
            std::vector<u8> replies;
            if (!legacy || sample.opcode == 0x74) replies = aidEcho;
            replies.insert(replies.end(), refusal.begin(), refusal.end());
            sendZoneBytes(failedPeer.value, replies.data(), static_cast<int>(replies.size()));
            const auto deadline = Clock::now() + kTimeout;
            while (attempt.WaitingForZoneEntry() && Clock::now() < deadline) {
                LoginModeReplayAccess::RunPollNetwork(attempt);
                if (attempt.WaitingForZoneEntry()) std::this_thread::sleep_for(std::chrono::milliseconds(1));
            }
        } else if (sample.failure == EntryFailure::Eof) {
            sendZoneBytes(failedPeer.value, aidEcho.data(), static_cast<int>(aidEcho.size()));
            WaitKernelPending(PacketStreamReplayAccess::Native(*connection), static_cast<int>(aidEcho.size()));
            LoginModeReplayAccess::RunPollNetwork(attempt);
            Require(attempt.WaitingForZoneEntry(), "account echo ended the wait before EOF");
            CloseSocket(failedPeer.value);
            failedPeer.value = INVALID_SOCKET;
            Require(SelectSocket(PacketStreamReplayAccess::Native(*connection), true, false,
                std::chrono::milliseconds(2000)) > 0, "zone EOF did not reach the receive socket");
            attempt.OnUpdate();
        } else {
            attempt.AdvanceZoneEntryTimeout(14999);
            Require(attempt.WaitingForZoneEntry() && connection->IsOpen(), "zone timeout fired early");
            attempt.AdvanceZoneEntryTimeout(15000);
        }
        Require(!connection->IsOpen() && !attempt.WaitingForZoneEntry()
            && attempt.NextSubMode() == CLoginMode::LoginSubMode_Login
            && g_windowMgr.GetLoginStatus() == sample.expected
            && g_modeMgr.GetOperationGeneration() == oldModeManager.GetOperationGeneration(),
            "unsuccessful zone entry did not return to sign-in with a map-specific status");
#if RO_PLATFORM_WINDOWS
        Require(g_refusalDialogMatched, "native world-entry dialog did not display its failure reason");
#endif
        attempt.EnterPendingSubModeForReplay();
        Require(g_windowMgr.GetLoginStatus() == sample.expected,
            "entering sign-in discarded the world-entry failure status");
    }
    g_session.m_aid = oldAid;
    g_session.m_authCode = oldAuth;
    g_session.m_sex = oldSex;
    g_session.SetPlayerPosDir(oldX, oldY, oldDir);
    g_session.SetServerTime(oldServerTime + 72); // GetServerTime includes the production interpolation lead.
    g_session.m_playerFont = oldPlayerFont;

    {
        LoopbackPeer wrongCharacter(*connection);
        LoginModeReplayAccess retry;
        retry.EnterCharacterSelectionForReplay();
        LoginModeReplayAccess::SeedCharacterForSelection(retry, 7);
        Require(retry.SendMsg(CLoginMode::LoginMsg_SelectCharacter, 0, 0, 0),
            "mismatched zone reply fixture could not select its character");
        retry.EnterPendingSubModeForReplay();
        wrongCharacter.ReceiveExact(3);
        wrongCharacter.Send(packet);
        const auto deadline = Clock::now() + kTimeout;
        while (connection->IsOpen() && Clock::now() < deadline) {
            LoginModeReplayAccess::RunPollNetwork(retry);
            if (connection->IsOpen()) std::this_thread::sleep_for(std::chrono::milliseconds(1));
        }
        Require(!connection->IsOpen() && retry.NextSubMode() == CLoginMode::LoginSubMode_Login
                && LoginModeReplayAccess::DeferredStatus(retry).find("different character") != std::string::npos,
            "mismatched zone reply opened a map connection");
    }

    {
        LoopbackPeer missingPort(*connection);
        LoginModeReplayAccess retry;
        retry.EnterCharacterSelectionForReplay();
        LoginModeReplayAccess::SeedCharacterForSelection(retry, 7);
        retry.GetCharInfo()[0].GID = 0x10203040u;
        Require(retry.SendMsg(CLoginMode::LoginMsg_SelectCharacter, 0, 0, 0),
            "incomplete zone reply fixture could not select its character");
        retry.EnterPendingSubModeForReplay();
        missingPort.ReceiveExact(3);
        g_session.m_gid = 0x33;
        g_session.m_localGuild.guildId = 99;
        auto incompleteEndpoint = packet;
        incompleteEndpoint[26] = incompleteEndpoint[27] = 0;
        missingPort.Send(incompleteEndpoint);
        const auto deadline = Clock::now() + kTimeout;
        while (connection->IsOpen() && Clock::now() < deadline) {
            LoginModeReplayAccess::RunPollNetwork(retry);
            if (connection->IsOpen()) std::this_thread::sleep_for(std::chrono::milliseconds(1));
        }
        Require(!connection->IsOpen() && retry.NextSubMode() == CLoginMode::LoginSubMode_Login
                && LoginModeReplayAccess::DeferredStatus(retry).find("incomplete map endpoint") != std::string::npos
                && g_session.m_gid == 0x33 && g_session.m_localGuild.guildId == 99,
            "incomplete zone endpoint committed character state or initiated a map connection");
    }

    g_session.m_gid = oldGid;
    std::memcpy(g_session.m_curMap, oldMap, sizeof(oldMap));
    g_session.m_localGuild = oldLocalGuild;
    g_session.m_guildWindow = oldGuildWindow;
    g_windowMgr.RemoveAllWindows();
    std::cout << "{\"case_id\":\"login_zone_entry_selected\",\"contract_id\":\"PK46.02\",\"captured_packet_hex\":\""
        << Hex(request) << "\",\"accept_enter_opcode\":\"" << (legacy ? "0073" : "02eb")
        << "\",\"zone_profile\":\"" << zone.name << "\",\"outcome\":\"PASS\"}\n";
    std::cout << "{\"case_id\":\"login_zone_server_notification\",\"contract_id\":\"PK44.CHAR-LIST-ENTRY\","
        << "\"fixture_id\":\"PK44-0071-zonesvr-selected-source\",\"input_frame_hex\":\"" << Hex(packet)
        << "\",\"zone_ip\":\"127.0.0.1\",\"zone_port\":" << zonePort
        << ",\"stale_guild_state_cleared\":true,\"zone_connect_transition\":true,\"char_connection_closed\":true,\"outcome\":\"PASS\"}\n";
}

void LoginCharacterDeletionReplay()
{
    SetCase("login_character_deletion", "PK44.CHAR-DELETE", "selected-delete-loopback", "confirmation -> login sender -> result");
    auto* connection = CRagConnection::instance();
    connection->Disconnect();
    LoopbackPeer peer(*connection);
    LoginModeReplayAccess mode;
    LoginModeReplayAccess::SeedCharacterForSelection(mode, 2);
    mode.GetCharInfo()[1] = mode.GetCharInfo()[0];
    mode.GetCharInfo()[1].GID = 0x87654321;
    mode.GetCharInfo()[1].CharNum = 7;
    mode.m_numChar = 2;
    mode.EnterCharacterSelectionForReplay();
    const auto request = [&] { return mode.SendMsg(CLoginMode::LoginMsg_RequestDeleteCharacter, 2, 0, 0); };
    const auto deliver = [&](const std::vector<u8>& bytes, int nextSubMode) {
        peer.Send(bytes);
        const auto deadline = Clock::now() + (nextSubMode == -1 ? std::chrono::milliseconds(30) : kTimeout);
        do {
            LoginModeReplayAccess::RunPollNetwork(mode);
            if (mode.NextSubMode() == nextSubMode && nextSubMode != -1) return;
            std::this_thread::sleep_for(std::chrono::milliseconds(1));
        } while (Clock::now() < deadline);
    };
    Require(!request() && mode.NextSubMode() == -1 && !mode.m_pendingDeleteCharGid,
        "canceling confirmation queued a delete request");
    deliver({0x6f, 0, 0x70, 0, 2}, -1);
    Require(mode.GetCharCount() == 2 && mode.NextSubMode() == -1, "orphan deletion results changed selection");
    mode.confirmDelete = true;
    const std::string key = "account@example.test";
    mode.SendMsg(CLoginMode::LoginMsg_SetEmail, reinterpret_cast<msgparam_t>(key.c_str()), 0, 0);
    const bool selected = ro::net::GetActiveCharacterPacketProfile().id == ro::net::PacketVersionId::PacketVer23;
    std::vector<u8> expected = {u8(selected ? 0xfb : 0x68), u8(selected ? 1 : 0), 0x78, 0x56, 0x34, 0x12};
    expected.insert(expected.end(), key.begin(), key.end());
    expected.resize(selected ? 56 : 46, 0);
    auto expectedRefusalRequest = expected;
    if (selected) {
        mode.deleteKey = "entered@example.test";
        std::fill(expectedRefusalRequest.begin() + 6, expectedRefusalRequest.end(), 0);
        std::copy(mode.deleteKey.begin(), mode.deleteKey.end(), expectedRefusalRequest.begin() + 6);
    }
    struct Refusal { u8 code; const char* message; };
    const Refusal refusals[] = {
        {0, "Character deletion failed. The server reported a delete-key, eligibility, or database failure."},
        {1, "Character deletion failed because the slot is no longer valid."},
        {2, "Character deletion is restricted by party or guild membership."},
        {255, "Character deletion failed (code 255)."}
    };
    for (const auto& refusal : refusals) {
        Require(request() && !request(), "duplicate deletion was not suppressed");
        mode.EnterPendingSubModeForReplay();
        Require(peer.ReceiveExact(expectedRefusalRequest.size()) == expectedRefusalRequest,
            "deletion refusal retry sent a different character or key");
#if RO_PLATFORM_WINDOWS
        RefusalDialogProbe dialogProbe(refusal.message);
#endif
        deliver({0x70, 0, refusal.code}, CLoginMode::LoginSubMode_CharSelect);
        Require(!mode.m_pendingDeleteCharGid && mode.GetCharCount() == 2
                && mode.NextSubMode() == CLoginMode::LoginSubMode_CharSelect
                && g_windowMgr.GetLoginStatus() == refusal.message,
            "deletion refusal changed the roster or reported the wrong reason");
#if RO_PLATFORM_WINDOWS
        Require(g_refusalDialogMatched, "native 0x0070 dialogue omitted the denial and acknowledgement");
#endif
        mode.EnterPendingSubModeForReplay();
        Require(g_windowMgr.m_selectCharWnd && g_windowMgr.m_selectCharWnd->GetSelectedSlotNumber() == 2
                && g_windowMgr.GetLoginStatus() == refusal.message && connection->IsOpen(),
            "character selection lost the attempted slot or failed to keep the refusal reason");
    }
    mode.deleteKey.clear();
    Require(request(), "refusal prevented a subsequent confirmed request");
    mode.EnterPendingSubModeForReplay();
    Require(peer.ReceiveExact(expected.size()) == expected, "retry changed the pending character");
    deliver({0x6f, 0, 0x6f, 0}, CLoginMode::LoginSubMode_CharSelect);
    Require(!mode.m_pendingDeleteCharGid && mode.GetCharCount() == 1 && mode.GetCharInfo()[0].GID == 0x87654321
        && mode.NextSubMode() == CLoginMode::LoginSubMode_CharSelect,
        "deletion success did not remove exactly the confirmed character");
    mode.EnterPendingSubModeForReplay();
    Require(g_windowMgr.m_selectCharWnd && g_windowMgr.m_selectCharWnd->GetSelectedSlotNumber() == 2,
        "deletion success did not focus the vacated slot");
    const auto deleteRemaining = [&] {
        return mode.SendMsg(CLoginMode::LoginMsg_RequestDeleteCharacter, 7, 0, 0);
    };
    Require(deleteRemaining(), "remaining character could not be selected for deletion");
    mode.AdvanceCharacterRequestTimeout(15000);
    Require(connection->IsOpen(), "deletion timer started before the send");
    mode.EnterPendingSubModeForReplay();
    peer.ReceiveExact(expected.size());
    mode.AdvanceCharacterRequestTimeout(14999);
    Require(connection->IsOpen() && mode.m_pendingDeleteCharGid == 0x87654321,
        "immediate deletion expired before the reply deadline");
    mode.AdvanceCharacterRequestTimeout(15000);
    Require(!connection->IsOpen() && mode.NextSubMode() == CLoginMode::LoginSubMode_Login
        && !mode.m_pendingDeleteCharGid && mode.GetCharCount() == 1,
        "missing delete acknowledgement did not require a fresh list without removing the character");

    mode.EnterCharacterSelectionForReplay();
    Require(deleteRemaining(), "could not stage the offline deletion fixture");
    mode.EnterPendingSubModeForReplay();
    Require(mode.NextSubMode() == CLoginMode::LoginSubMode_Login
        && !mode.m_pendingDeleteCharGid && mode.GetCharCount() == 1
        && g_windowMgr.GetLoginStatus().find("failed to send delete-character") != std::string::npos,
        "failed immediate delete send left pending state or returned to a stale selector");
    g_windowMgr.RemoveAllWindows();
    connection->Disconnect();
}

void LoginScheduledDeletionReplay()
{
    SetCase("login_scheduled_deletion", "PK44.CHAR-DELETE", "selected-0827-082c", "login sender -> scheduled replies");
    auto* connection = CRagConnection::instance();
    connection->Disconnect();
    LoopbackPeer peer(*connection);
    LoginModeReplayAccess mode;
    LoginModeReplayAccess::SeedCharacterForSelection(mode, 2);
    mode.EnterCharacterSelectionForReplay();
    using Action = LoginModeReplayAccess::DeleteChoice;
    constexpr u32 gid = 0x12345678;
    const auto request = [&](Action action, std::string_view birthDate = {}) {
        mode.deleteChoice = action;
        mode.deleteKey = birthDate;
        return mode.SendMsg(CLoginMode::LoginMsg_RequestDeleteCharacter, 2, 0, 0) != 0;
    };
    const auto reply = [&](const std::vector<u8>& bytes, const char* expected) {
        peer.Send(bytes);
        const auto deadline = Clock::now() + kTimeout;
        do {
            LoginModeReplayAccess::RunPollNetwork(mode);
            if (g_windowMgr.GetLoginStatus() == expected) return;
            std::this_thread::sleep_for(std::chrono::milliseconds(1));
        } while (Clock::now() < deadline);
        throw std::runtime_error("scheduled deletion reply did not apply its result");
    };
    const auto refusal = [&](u8 opcode, u8 result, const char* expected) {
        std::vector<u8> bytes{opcode, 8, 0x78, 0x56, 0x34, 0x12, result, 0, 0, 0};
        if (opcode == 0x28) bytes.resize(14, 0);
#if RO_PLATFORM_WINDOWS
        RefusalDialogProbe dialog(expected);
#endif
        reply(bytes, expected);
#if RO_PLATFORM_WINDOWS
        Require(g_refusalDialogMatched, "scheduled deletion refusal did not appear in the native dialog");
#endif
        Require(mode.GetCharCount() == 1 && connection->IsOpen(),
            "scheduled deletion denial changed the roster or closed the connection");
    };
    struct Failure { u8 result; const char* message; };
    const Failure reservationFailures[] = {
        {3, "Login: the character is unavailable or the server could not save the deletion reservation."},
        {4, "Login: guild membership prevents scheduling deletion."},
        {5, "Login: party membership prevents scheduling deletion."}
    };
    for (const auto& failure : reservationFailures) {
        Require(request(Action::Reserve), "could not request scheduled deletion");
        peer.ReceiveExact(6);
        refusal(0x28, failure.result, failure.message);
        Require(mode.GetScheduledDeletions().empty(), "denied reservation created a deletion deadline");
    }
    Require(!request(Action::Close) && request(Action::Reserve) && !request(Action::Cancel),
        "closing the dialog sent a request or reservation did not own the request");
    Require(peer.ReceiveExact(6) == std::vector<u8>({0x27, 8, 0x78, 0x56, 0x34, 0x12}), "reservation request bytes differ");
    reply({0x28, 8, 0x79, 0x56, 0x34, 0x12, 1, 0, 0, 0, 0, 0, 0, 0,
           0x28, 8, 0x78, 0x56, 0x34, 0x12, 1, 0, 0, 0, 4, 3, 2, 0xf1},
        "Login: character queued for deletion.");
    Require(mode.GetScheduledDeletions().size() == 1 && mode.GetScheduledDeletions().at(gid) == 0xf1020304
        && !mode.SendMsg(CLoginMode::LoginMsg_SelectCharacter, 0, 0, 0), "reservation lost CID, absolute deadline, or select gate");
    Require(request(Action::Cancel), "queued cancellation could not be sent");
    Require(peer.ReceiveExact(6) == std::vector<u8>({0x2b, 8, 0x78, 0x56, 0x34, 0x12}), "cancel request bytes differ");
    refusal(0x2c, 2, "Login: the character is unavailable or the server could not cancel the deletion reservation.");
    Require(mode.GetScheduledDeletions().at(gid) == 0xf1020304 && request(Action::Cancel),
        "cancel refusal lost the known deadline or blocked retry");
    peer.ReceiveExact(6);
    reply({0x2c, 8, 0x78, 0x56, 0x34, 0x12, 1, 0, 0, 0}, "Login: scheduled character deletion canceled.");
    Require(mode.GetScheduledDeletions().empty() && mode.GetCharCount() == 1, "cancel removed the character or retained its date");
    Require(request(Action::Reserve), "could not query existing reservation through reserve");
    peer.ReceiveExact(6);
    reply({0x28, 8, 0x78, 0x56, 0x34, 0x12, 0, 0, 0, 0, 0, 0, 0, 0},
        "Login: character was already queued for deletion.");
    Require(mode.GetScheduledDeletions().at(gid) == 0, "duplicate reservation fabricated a deadline");
    Require(!request(Action::Confirm, "990102"), "scheduled deletion bypassed final confirmation");
    mode.confirmDelete = true;
    Require(!request(Action::Confirm, "99-01-02") && request(Action::Confirm, "990102"), "birth date validation differs");
    const std::vector<u8> confirmation{0x29, 8, 0x78, 0x56, 0x34, 0x12, '9', '9', '0', '1', '0', '2'};
    Require(peer.ReceiveExact(12) == confirmation, "confirmation did not use six raw birth date bytes");
    const Failure confirmationFailures[] = {
        {2, "Login: character level, party or guild membership prevents deletion."},
        {3, "Login: the character is unavailable or the server could not complete deletion."},
        {4, "Login: character deletion is not queued or its delay has not elapsed."},
        {5, "Login: the birth date did not match."}
    };
    for (const auto& failure : confirmationFailures) {
        refusal(0x2a, failure.result, failure.message);
        Require(mode.GetScheduledDeletions().count(gid) && request(Action::Confirm, "990102"),
            "confirmation refusal removed the reservation or prevented retry");
        Require(peer.ReceiveExact(12) == confirmation, "confirmation retry changed bytes");
    }
    reply({0x2a, 8, 0x78, 0x56, 0x34, 0x12, 1, 0, 0, 0}, "Login: character deleted successfully.");
    Require(!mode.GetCharCount() && mode.GetScheduledDeletions().empty(), "scheduled success did not retire both character and deadline");
    mode.EnterPendingSubModeForReplay();
    LoginModeReplayAccess::SeedCharacterForSelection(mode, 2);
    Require(request(Action::Reserve), "could not send an unanswered reservation");
    peer.ReceiveExact(6);
    mode.AdvanceCharacterRequestTimeout(14999);
    Require(connection->IsOpen() && !request(Action::Cancel), "scheduled delete wait ended early");
    mode.AdvanceCharacterRequestTimeout(15000);
    Require(!connection->IsOpen() && mode.NextSubMode() == CLoginMode::LoginSubMode_Login
        && mode.GetCharCount() == 1 && mode.GetScheduledDeletions().empty(),
        "unanswered scheduled deletion did not require a fresh list");
    mode.EnterCharacterSelectionForReplay();
    Require(!request(Action::Reserve) && mode.NextSubMode() == CLoginMode::LoginSubMode_Login
        && g_windowMgr.GetLoginStatus().find("failed to send scheduled deletion") != std::string::npos,
        "failed scheduled deletion send returned to a stale selector");
}

void LoginCharacterCreationRefusalReplay()
{
    SetCase("login_character_creation_refusal", "PK44.CHAR-CREATE", "PK44-006e-create-refusal-results-selected-source", "CRagConnection::RecvPacket -> CLoginMode::PollNetwork -> OnRefuseMakeChar");
    struct Sample { u8 code; const char* expected; };
    const Sample samples[] = {
        {0, "Login: character creation failed (character name already exists, code 0)."},
        {1, "Login: character creation failed (age restriction, code 1)."},
        {3, "Login: character creation failed (invalid character slot, code 3)."},
        {255, "Login: character creation failed (character creation denied, code 255)."},
        {2, "Login: character creation failed (unrecognized result, code 2)."},
        {11, "Login: character creation failed (unrecognized result, code 11)."},
    };
    std::vector<std::string> frameHex;
    std::vector<std::string> messages;
    CRagConnection* const connection = CRagConnection::instance();
    for (const Sample& sample : samples) {
        connection->Disconnect();
        LoopbackPeer peer(*connection);
        const std::vector<u8> packet{0x6e, 0x00, sample.code};
        LoginModeReplayAccess mode;
        mode.ExpectCreationReplyForReplay(7);
        LoginModeReplayAccess::SetConnected(mode, true);
        LoginModeReplayAccess::SetStatus(mode, "Login: awaiting replay packet.");
#if RO_PLATFORM_WINDOWS
        RefusalDialogProbe dialogProbe(sample.expected);
#endif
        peer.Send(packet);
        const auto receiveDeadline = Clock::now() + kTimeout;
        while (g_windowMgr.GetLoginStatus() != sample.expected && Clock::now() < receiveDeadline) {
            LoginModeReplayAccess::RunPollNetwork(mode);
            if (g_windowMgr.GetLoginStatus() != sample.expected) {
                std::this_thread::sleep_for(std::chrono::milliseconds(1));
            }
        }
        const std::string message = g_windowMgr.GetLoginStatus();
        Require(message == sample.expected, "0x006E result message differs from selected source meanings or unknown fallback");
        Require(mode.NextSubMode() == CLoginMode::LoginSubMode_CharSelect,
            "0x006E refusal did not return to character selection");
#if RO_PLATFORM_WINDOWS
        Require(g_refusalDialogMatched, "the native 0x006E dialog omitted the reason or acknowledgement");
#endif
        mode.EnterPendingSubModeForReplay();
        Require(g_windowMgr.m_selectCharWnd && g_windowMgr.m_selectCharWnd->GetSelectedSlotNumber() == 7
                && g_windowMgr.GetLoginStatus() == sample.expected && connection->IsOpen() && mode.GetCharCount() == 0,
            "0x006E changed the character list or lost the failed slot and refusal reason");
        if (sample.code == 0) {
            Require(mode.SendMsg(CLoginMode::LoginMsg_RequestMakeCharacter, 7, 0, 0),
                "duplicate-name refusal blocked retry of the same slot");
            mode.EnterPendingSubModeForReplay();
            const char retryName[] = "RuneRetry";
            Require(mode.SendMsg(CLoginMode::LoginMsg_SetMakingCharName,
                    reinterpret_cast<msgparam_t>(retryName), 0, 0)
                    && mode.SendMsg(CLoginMode::LoginMsg_CreateCharacter, 0, 0, 0),
                "duplicate-name refusal blocked sending a new name");
            const auto retry = peer.ReceiveExact(37);
            Require(retry[0] == 0x67 && retry[1] == 0 && retry[32] == 7
                    && std::memcmp(retry.data() + 2, retryName, sizeof(retryName) - 1) == 0,
                "creation retry did not send the revised name for the same slot");
        }
        frameHex.push_back(Hex(packet));
        messages.push_back(message);
    }
    g_windowMgr.RemoveAllWindows();
    std::cout << "{\"case_id\":\"login_character_creation_refusal\",\"contract_id\":\"PK44.CHAR-CREATE\",\"fixture_id\":\"PK44-006e-create-refusal-results-selected-source\",\"production_entry\":\"CRagConnection::RecvPacket -> CLoginMode::PollNetwork -> OnRefuseMakeChar\",\"input_frames_hex\":[";
    for (size_t index = 0; index < frameHex.size(); ++index) {
        if (index != 0) std::cout << ",";
        std::cout << "\"" << frameHex[index] << "\"";
    }
    std::cout << "],\"frame_length\":3,\"opcode\":\"0x006E\",\"result_codes\":[0,1,3,255,2,11],\"actual_messages\":[";
    for (size_t index = 0; index < messages.size(); ++index) {
        if (index != 0) std::cout << ",";
        std::cout << "\"" << JsonEscape(messages[index]) << "\"";
    }
    std::cout << "],\"production_framing_dispatch\":true,\"all_results_return_to_char_select\":true,\"native_dialog_controls_verified\":"
        << (RO_PLATFORM_WINDOWS ? "true" : "false") << ",\"outcome\":\"PASS\"}\n";
}

void LoginPasswordHashChallengeReplay()
{
    SetCase("login_password_hash_challenge", "PK44.LOGIN-REPLIES", "PK44-01dc-md5-challenge-selected-source", "CRagConnection::RecvPacket -> CLoginMode::PollNetwork -> OnAckHash -> active 0x01DD builder");
    const std::vector<u8> challenge = {
        0xdc, 0x01, 0x18, 0x00,
        0x20, 0x21, 0x22, 0x23, 0x24, 0x25, 0x26, 0x27, 0x28, 0x29,
        0x2a, 0x2b, 0x2c, 0x2d, 0x2e, 0x2f, 0x30, 0x31, 0x32, 0x33,
    };
    Require(sizeof(PACKET_CA_LOGIN_HASH) == 47, "selected client 0x01DD request size differs from source contract");
    Require(challenge.size() == 24 && challenge[2] == 0x18 && challenge[3] == 0,
        "synthetic 0x01DC fixture does not contain its four-byte header and 20-byte salt");

    struct ModeSample { int passwordFirst; const char* expectedDigest; };
    const ModeSample samples[] = {
        {0, "e30bf739e82f48e80e85d68a47981cad"},
        {1, "54ad6400ff9529c355b65b9afb05f42d"},
    };
    const int originalPasswordEncrypt2 = g_passwordEncrypt2;
    struct RestorePasswordEncrypt2 { int value; ~RestorePasswordEncrypt2() { g_passwordEncrypt2 = value; } } restore{originalPasswordEncrypt2};
    CRagConnection* connection = CRagConnection::instance();
    LoginModeReplayAccess mode;
    std::strncpy(mode.m_userId, "packet-test", sizeof(mode.m_userId) - 1);
    std::strncpy(mode.m_userPassword, "password", sizeof(mode.m_userPassword) - 1);
    std::vector<std::string> actualFrames;
    for (const ModeSample& sample : samples) {
        connection->Disconnect();
        g_passwordEncrypt2 = sample.passwordFirst;
        LoopbackPeer peer(*connection);
        LoginModeReplayAccess::SendHashRequest(mode);
        const std::vector<u8> hashRequest = peer.ReceiveExact(sizeof(PACKET_CA_REQ_HASH));
        Require(hashRequest == std::vector<u8>({0xdb, 0x01}), "production password-hash request bytes differ from 0x01DB");
        peer.Send(challenge);
        LoginModeReplayAccess::RunPollNetwork(mode);
        const std::vector<u8> request = peer.ReceiveExact(sizeof(PACKET_CA_LOGIN_HASH));
        Require(request.size() == 47 && request[0] == 0xdd && request[1] == 0x01,
            "0x01DC production handler did not send a 47-byte 0x01DD login request");
        const u32 clientVersion = static_cast<u32>(request[2])
            | (static_cast<u32>(request[3]) << 8)
            | (static_cast<u32>(request[4]) << 16)
            | (static_cast<u32>(request[5]) << 24);
        Require(clientVersion == 20080910u, "0x01DD request did not preserve the selected packetver-23 login date");
        Require(std::string(reinterpret_cast<const char*>(request.data() + 6)) == "packet-test",
            "0x01DD request did not preserve the synthetic account ID");
        Require(Hex(std::vector<u8>(request.begin() + 30, request.begin() + 46)) == sample.expectedDigest,
            "0x01DD digest does not match the selected password/challenge concatenation order");
        actualFrames.push_back(Hex(request));
        connection->Disconnect();
    }
    g_passwordEncrypt2 = originalPasswordEncrypt2;

    std::cout << "{\"case_id\":\"login_password_hash_challenge\",\"contract_id\":\"PK44.LOGIN-REPLIES\",\"fixture_id\":\"PK44-01dc-md5-challenge-selected-source\",\"production_entry\":\"CLoginMode::SendPasswordHashRequest -> 0x01DB; OnAckHash -> active 0x01DD builder -> CRagConnection::SendPacket\",\"request_01db_hex\":\"db01\",\"input_challenge_hex\":\"" << Hex(challenge)
        << "\",\"captured_01dd_frames_hex\":[\"" << actualFrames[0] << "\",\"" << actualFrames[1]
        << "\"],\"passwordencrypt2_modes\":[0,1],\"expected_digest_order_0\":\"salt+password\",\"expected_digest_order_1\":\"password+salt\",\"outcome\":\"PASS\"}\n";
}

void Login3ClientInfoHashRequestReplay()
{
    SetCase("login3_clientinfo_hash_request", "PK44.LOGIN-REQUESTS", "PK44-01fa-md5-clientinfo-selected-source", "ConnectAccount -> 0x01DB -> 0x01DC -> OnAckHash -> 0x01FA");
    const std::filesystem::path settingsDirectory = std::filesystem::temp_directory_path()
        / ("open-midgard-login3-replay-" + std::to_string(GetTickCount()));
    std::filesystem::create_directories(settingsDirectory);
    struct RemoveSettingsDirectory {
        std::filesystem::path path;
        ~RemoveSettingsDirectory() { std::error_code error; std::filesystem::remove_all(path, error); }
    } removeSettingsDirectory{settingsDirectory};
    const char* const originalDataDirValue = std::getenv("OPEN_MIDGARD_DATA_DIR");
    const bool hadOriginalDataDir = originalDataDirValue != nullptr;
    const std::string originalDataDir = originalDataDirValue ? originalDataDirValue : "";
    struct RestoreDataDir {
        bool hadValue;
        std::string value;
        ~RestoreDataDir() {
#if RO_PLATFORM_WINDOWS
            _putenv_s("OPEN_MIDGARD_DATA_DIR", hadValue ? value.c_str() : "");
#else
            if (hadValue) setenv("OPEN_MIDGARD_DATA_DIR", value.c_str(), 1);
            else unsetenv("OPEN_MIDGARD_DATA_DIR");
#endif
        }
    } restoreDataDir{hadOriginalDataDir, originalDataDir};
#if RO_PLATFORM_WINDOWS
    Require(_putenv_s("OPEN_MIDGARD_DATA_DIR", settingsDirectory.string().c_str()) == 0,
        "could not point login3 replay at its isolated settings directory");
#else
    Require(setenv("OPEN_MIDGARD_DATA_DIR", settingsDirectory.string().c_str(), 1) == 0,
        "could not point login3 replay at its isolated settings directory");
#endif
    std::ofstream settings(settingsDirectory / "open-midgard.ini", std::ios::binary | std::ios::trunc);
    Require(settings.is_open(), "could not write isolated login3 settings");
    settings << "[Login]\nAccountLoginPacket=login3\nClientDateOverride=20080910\n"
        "SendConnectInfoChanged=1\nClientHashOverrideMd5=00112233445566778899aabbccddeeff\n";
    settings.close();
    Require(settings.good(), "could not finish isolated login3 settings");
    const std::filesystem::path clientInfoPath = settingsDirectory / "clientinfo.xml";
    std::ofstream clientInfo(clientInfoPath, std::ios::binary | std::ios::trunc);
    Require(clientInfo.is_open(), "could not write isolated login3 client-info fixture");
    clientInfo << "<clientinfo><servicetype>america</servicetype><servertype>primary</servertype>"
                  "<connection><address>127.0.0.1</address><port>6900</port><version>18</version><langtype>1</langtype></connection>"
                  "<connection><address>127.0.0.1</address><port>6901</port><version>18</version><langtype>1</langtype>"
                  "<aid><admin>2001234</admin></aid></connection>"
                  "</clientinfo>";
    clientInfo.close();
    Require(clientInfo.good(), "could not finish isolated login3 client-info fixture");
    Require(InitClientInfo(clientInfoPath.string().c_str()), "could not parse isolated login3 client-info fixture");
    SelectClientInfo(1);
    Require(GetSelectedClientInfoIndex() == 1, "login3 client-info fixture did not select profile index one");

    {
        UINewChatWnd chat;
        struct RestoreCopyNameFixture {
            u32 aid = g_session.m_aid;
            UINewChatWnd* chat = g_windowMgr.m_chatWnd;
            UIWindow* edit = g_windowMgr.m_editWindow;
            ~RestoreCopyNameFixture() {
                g_session.m_aid = aid;
                g_windowMgr.m_chatWnd = chat;
                g_windowMgr.m_editWindow = edit;
            }
        } restoreCopyName;
        CGameMode mode;
        CGameActor actor;
        actor.m_gid = 2002345;
        actor.m_isPc = 1;
        actor.m_job = 0;
        mode.m_actorNameListByGID[actor.m_gid].name = "Replay Player";
        g_windowMgr.m_chatWnd = &chat;
        g_session.m_aid = 2001234;
        g_windowMgr.ClearChatEvents();
        Require(mode.SubmitSourceChat("/cn", ""), "/cn did not enable the selected Gravity AID route");
        mode.UpdateHoveredWhisperName(&actor);
        Require(chat.GetWhisperTargetText() == "Replay Player" && chat.IsMessageInputActive()
            && chat.GetWhisperTargets() == std::vector<std::string>{"Replay Player"},
            "/cn did not select the cached player name in whisper history");
        chat.SetQtInputText(UINewChatWnd::InputField_WhisperTarget, "Manual");
        mode.UpdateHoveredWhisperName(&actor);
        Require(chat.GetWhisperTargetText() == "Manual", "stationary hover overwrote the edited target");
        mode.UpdateHoveredWhisperName(nullptr);
        mode.UpdateHoveredWhisperName(&actor);
        Require(chat.GetWhisperTargetText() == "Replay Player" && chat.GetWhisperTargets().size() == 1,
            "returning to a hovered name duplicated history or failed to select it");
        Require(mode.SubmitSourceChat("/cn", ""), "/cn did not disable the route");
        const auto& notices = g_windowMgr.GetChatEvents();
        Require(notices.size() == 2 && notices[0].text == "Copy_Name_On!!" && notices[1].text == "Copy_Name_Off!!",
            "/cn notice order differs from the selected branch");
        chat.SetQtInputText(UINewChatWnd::InputField_WhisperTarget, "Manual");
        mode.UpdateHoveredWhisperName(&actor);
        g_session.m_aid = 2001235;
        Require(!mode.SubmitSourceChat("/cn", "") && chat.GetWhisperTargetText() == "Manual",
            "disabled or unprivileged /cn changed the current whisper target");
        g_windowMgr.ClearChatEvents();
    }

    SocketOwner listener(socket(AF_INET, SOCK_STREAM, IPPROTO_TCP));
    Require(listener.value != INVALID_SOCKET, "login3 mock account listener socket creation failed");
    sockaddr_in address{};
    address.sin_family = AF_INET;
    address.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    address.sin_port = 0;
    Require(bind(listener.value, reinterpret_cast<sockaddr*>(&address), sizeof(address)) == 0,
        "login3 mock account listener bind failed");
    socklen_t addressLength = sizeof(address);
    Require(getsockname(listener.value, reinterpret_cast<sockaddr*>(&address), &addressLength) == 0,
        "login3 mock account listener port query failed");
    Require(listen(listener.value, 1) == 0, "login3 mock account listener listen failed");

    const ServiceType originalService = g_serviceType;
    const std::string originalAccountAddress = g_accountAddr;
    const std::string originalAccountPort = g_accountPort;
    struct RestoreLoginGlobals {
        ServiceType service;
        std::string address;
        std::string port;
        ~RestoreLoginGlobals() {
            g_serviceType = service;
            g_accountAddr = address;
            g_accountPort = port;
        }
    } restoreLoginGlobals{originalService, originalAccountAddress, originalAccountPort};
    g_serviceType = ServiceAmerica;
    g_accountAddr = "127.0.0.1";
    g_accountPort = std::to_string(ntohs(address.sin_port));

    CRagConnection* const connection = CRagConnection::instance();
    connection->Disconnect();
    LoginModeReplayAccess mode;
    const char username[] = "packet-test";
    const char password[] = "password";
    Require(mode.SendMsg(CLoginMode::LoginMsg_SetUserId,
            reinterpret_cast<msgparam_t>(const_cast<char*>(username)), 0, 0) != 0,
        "login3 username fixture was rejected");
    Require(mode.SendMsg(CLoginMode::LoginMsg_SetPassword,
            reinterpret_cast<msgparam_t>(const_cast<char*>(password)), 0, 0) != 0,
        "login3 password fixture was rejected");
    mode.OnChangeState(CLoginMode::LoginSubMode_ConnectAccount);
    Require(connection->IsOpen() && LoginModeReplayAccess::IsConnected(mode),
        "login3 ConnectAccount did not open its mock account connection");
    Require(SelectSocket(listener.value, true, false,
            std::chrono::duration_cast<std::chrono::milliseconds>(kTimeout)) > 0,
        "login3 listener timed out waiting for ConnectAccount");
    SocketOwner accepted(accept(listener.value, nullptr, nullptr));
    Require(accepted.value != INVALID_SOCKET, "login3 mock account accept failed");
    const std::vector<u8> expectedHashRequest{0xdb, 0x01};
    std::vector<u8> expectedPrefix(26, 0);
    expectedPrefix[1] = 0x02;
    std::memcpy(expectedPrefix.data() + 2, username, sizeof(username) - 1);
    const auto exeHash = Unhex("040200112233445566778899aabbccddeeff");
    expectedPrefix.insert(expectedPrefix.end(), exeHash.begin(), exeHash.end());
    expectedPrefix.insert(expectedPrefix.end(), expectedHashRequest.begin(), expectedHashRequest.end());
    const auto capturedPrefix = ReceiveExactSocket(accepted.value, expectedPrefix.size());
    Require(capturedPrefix == expectedPrefix && !mode.WaitingForAccountLoginReply()
        && g_windowMgr.GetLoginStatus() == "Login: waiting for account hash challenge..."
        && SelectSocket(accepted.value, true, false, std::chrono::milliseconds(30)) == 0,
        "Login3 did not send 0200, 0204 and 01DB in order before waiting for its challenge");
    const std::vector<u8> challenge{
        0xdc, 0x01, 0x18, 0x00,
        0x20, 0x21, 0x22, 0x23, 0x24, 0x25, 0x26, 0x27, 0x28, 0x29,
        0x2a, 0x2b, 0x2c, 0x2d, 0x2e, 0x2f, 0x30, 0x31, 0x32, 0x33};
    constexpr int fragmentSize = 7;
    Require(send(accepted.value, reinterpret_cast<const char*>(challenge.data()), fragmentSize, 0) == fragmentSize,
        "Login3 mock could not send the first challenge fragment");
    WaitKernelPending(PacketStreamReplayAccess::Native(*connection), fragmentSize);
    LoginModeReplayAccess::RunPollNetwork(mode);
    Require(!mode.WaitingForAccountLoginReply()
        && SelectSocket(accepted.value, true, false, std::chrono::milliseconds(30)) == 0,
        "incomplete Login3 challenge emitted a response");
    const int remainder = static_cast<int>(challenge.size()) - fragmentSize;
    Require(send(accepted.value, reinterpret_cast<const char*>(challenge.data() + fragmentSize),
        remainder, 0) == remainder, "Login3 mock could not complete the challenge");
    const auto responseDeadline = Clock::now() + kTimeout;
    while (!mode.WaitingForAccountLoginReply() && Clock::now() < responseDeadline) {
        LoginModeReplayAccess::RunPollNetwork(mode);
        if (!mode.WaitingForAccountLoginReply()) {
            std::this_thread::sleep_for(std::chrono::milliseconds(1));
        }
    }
    const std::vector<u8> expectedLogin{
        0xfa, 0x01, 0x0e, 0x69, 0x32, 0x01,
        'p','a','c','k','e','t','-','t','e','s','t',
        0,0,0,0,0,0,0,0,0,0,0,0,0,
        0xe3,0x0b,0xf7,0x39,0xe8,0x2f,0x48,0xe8,0x0e,0x85,0xd6,0x8a,0x47,0x98,0x1c,0xad,
        1, 1};
    Require(expectedLogin.size() == 48, "independent login3 byte fixture has the wrong size");
    const std::vector<u8> capturedLogin = ReceiveExactSocket(accepted.value, expectedLogin.size());
    Require(capturedLogin == expectedLogin,
        "production login3 sender differs from the 48-byte selected-source fixture");
    Require(mode.WaitingForAccountLoginReply()
            && g_windowMgr.GetLoginStatus() == "Login: waiting for account server response...",
        "login3 response did not clear challenge state and wait for account reply");
    Require(send(accepted.value, reinterpret_cast<const char*>(challenge.data()),
            static_cast<int>(challenge.size()), 0) == static_cast<int>(challenge.size()),
        "login3 mock could not repeat its challenge");
    WaitKernelPending(PacketStreamReplayAccess::Native(*connection), static_cast<int>(challenge.size()));
    LoginModeReplayAccess::RunPollNetwork(mode);
    Require(SelectSocket(accepted.value, true, false, std::chrono::milliseconds(50)) == 0,
        "a duplicate challenge sent a second login request");
    Require(g_windowMgr.GetLoginStatus() == "Login: waiting for account server response...",
        "a duplicate challenge replaced the account-response status");

    mode.AdvanceAccountLoginTimeout(14999);
    Require(connection->IsOpen(), "login3 response expired before its reply deadline");
    mode.AdvanceAccountLoginTimeout(15000);
    Require(!connection->IsOpen() && LoginModeReplayAccess::DisconnectStateCleared(mode)
        && mode.NextSubMode() == CLoginMode::LoginSubMode_Login,
        "silent account server did not return login3 to sign-in after the hash response");
    {
        LoopbackPeer silentAccount(*connection);
        LoginModeReplayAccess retry;
        LoginModeReplayAccess::SetConnected(retry, true);
        LoginModeReplayAccess::SendHashRequest(retry);
        Require(silentAccount.ReceiveExact(2) == expectedHashRequest, "silent account did not receive the hash request");
        retry.AdvanceAccountHashTimeout(1499);
        Require(connection->IsOpen() && !LoginModeReplayAccess::HandshakeCleared(retry),
            "login3 stopped waiting before its challenge deadline");
        retry.AdvanceAccountHashTimeout(1500);
        Require(!connection->IsOpen() && LoginModeReplayAccess::DisconnectStateCleared(retry)
                && retry.NextSubMode() == CLoginMode::LoginSubMode_Login
                && LoginModeReplayAccess::DeferredStatus(retry).find("required hash challenge") != std::string::npos,
            "login3 did not return to login after the required challenge timed out");
        char unexpected{};
        Require(SelectSocket(silentAccount.peer.value, true, false,
                    std::chrono::duration_cast<std::chrono::milliseconds>(kTimeout)) > 0
                && recv(silentAccount.peer.value, &unexpected, 1, 0) == 0,
            "login3 timeout sent another request before closing the connection");
    }
    LoginModeReplayAccess failedSend;
    LoginModeReplayAccess::SetConnected(failedSend, true);
    LoginModeReplayAccess::SendHashRequest(failedSend);
    Require(LoginModeReplayAccess::DisconnectStateCleared(failedSend)
            && failedSend.NextSubMode() == CLoginMode::LoginSubMode_Login
            && LoginModeReplayAccess::DeferredStatus(failedSend).find("failed to send") != std::string::npos,
        "failed hash request did not return to login with a retryable status");

    {
        LoopbackPeer emptyChallenge(*connection);
        LoginModeReplayAccess retry;
        LoginModeReplayAccess::SetConnected(retry, true);
        LoginModeReplayAccess::SendHashRequest(retry);
        Require(emptyChallenge.ReceiveExact(2) == expectedHashRequest, "empty challenge fixture did not receive the hash request");
        emptyChallenge.Send({0xdc, 0x01, 0x04, 0x00});
        const auto deadline = Clock::now() + kTimeout;
        while (connection->IsOpen() && Clock::now() < deadline) {
            LoginModeReplayAccess::RunPollNetwork(retry);
            if (connection->IsOpen()) std::this_thread::sleep_for(std::chrono::milliseconds(1));
        }
        Require(!connection->IsOpen() && LoginModeReplayAccess::DisconnectStateCleared(retry)
                && retry.NextSubMode() == CLoginMode::LoginSubMode_Login
                && LoginModeReplayAccess::DeferredStatus(retry).find("invalid hash challenge") != std::string::npos,
            "empty challenge did not terminate account authentication");
    }
    std::cout << "{\"case_id\":\"login3_clientinfo_hash_request\",\"contract_id\":\"PK44.LOGIN-REQUESTS\",\"fixture_id\":\"PK44-01fa-md5-clientinfo-selected-source\",\"production_entry\":\"ConnectAccount -> 0x01DB -> 0x01DC -> OnAckHash -> 0x01FA\",\"request_01db_hex\":\"" << Hex(expectedHashRequest) <<  "\",\"captured_pre_auth_sequence_hex\":\"" << Hex(capturedPrefix) << "\",\"challenge_hex\":\"" << Hex(challenge) << "\",\"expected_01fa_hex\":\"" << Hex(expectedLogin) << "\",\"captured_01fa_hex\":\"" << Hex(capturedLogin) << "\",\"clientinfo_from_selected_profile\":1,\"challenge_digest_matches_independent_vector\":true,\"challenge_request_automatic_for_login3\":true,\"handshake_cleared\":true,\"network_scope\":\"loopback mock account server only\",\"outcome\":\"PASS\"}\n";
}

void ElementalSnapshotReplay()
{
    SetCase("elemental_snapshot", "PK29.03", "selected-rathena-081d",
        "CRagConnection::RecvPacket -> default map router");
    CGameMode mode;
    CGameModePacketRouter router;
    RegisterDefaultGameModePacketHandlers(router);
    const auto oldElemental = g_session.m_elementalStatus;
    const auto homunGid = g_session.m_homunGID;
    const auto mercGid = g_session.m_merGID;
    TestConnection connection;
    LoopbackPeer peer(connection);
    const std::vector<u8> snapshot{0x1d, 0x08, 0x78, 0x56, 0x34, 0x12,
        1, 0, 0, 0x80, 2, 0, 0, 0x80, 3, 0, 0, 0, 4, 0, 0, 0};
    const std::vector<u8> next{0x80, 0, 0x99, 0, 0, 0, 0};
    Require(connection.QueueBytes({snapshot.begin(), snapshot.begin() + 9}), "could not queue partial elemental frame");
    std::vector<u8> frame;
    Require(!Receive(connection, frame) && connection.BufferedBytes() == 9,
        "partial elemental frame was consumed or lost");
    std::vector<u8> tail(snapshot.begin() + 9, snapshot.end());
    tail.insert(tail.end(), next.begin(), next.end());
    Require(connection.QueueBytes(tail) && Receive(connection, frame) && frame == snapshot,
        "elemental snapshot did not frame at 22 bytes");
    PacketView view{};
    int consumed = 0;
    Require(TryReadPacket(frame.data(), frame.size(), view, consumed) && router.Dispatch(mode, view),
        "elemental snapshot did not dispatch");
    const auto& status = g_session.m_elementalStatus;
    Require(status.gid == 0x12345678 && status.hp == 0x80000001 && status.maxHp == 0x80000002
        && status.sp == 3 && status.maxSp == 4 && g_session.m_homunGID == homunGid && g_session.m_merGID == mercGid,
        "elemental snapshot decoded incorrectly or changed another companion");
    Require(Receive(connection, frame) && frame == next && connection.BufferedBytes() == 0,
        "elemental snapshot disrupted the next map packet");
    g_session.m_elementalStatus = oldElemental;
}

void RelationshipNoticeReplay()
{
    CGameMode mode;
    CWorld world;
    CPlayer player;
    CGameActor remote;
    world.m_player = &player;
    mode.m_world = &world;
    const auto oldAid = g_session.m_aid;
    const auto oldEffects = g_session.m_isEffectOn;
    auto* oldMode = SkillPacketReplayAccess::Current();
    const auto oldModeType = SkillPacketReplayAccess::CurrentType();
    SkillPacketReplayAccess::SetCurrent(&mode);
    player.m_gid = g_session.m_aid = 0x44;
    remote.m_gid = 0x55;
    world.RegisterActor(&remote);
    CGameModePacketRouter router;
    RegisterDefaultGameModePacketHandlers(router);
    TestConnection input;
    LoopbackPeer server(input);
    const auto receive = [&](const std::vector<u8>& frames, int count) {
        server.Send(frames);
        WaitKernelPending(input, static_cast<int>(frames.size()));
        Require(ProcessGameModePacketLoop(mode, input, router, count).packetsDispatched == count,
            "relationship packet did not frame and dispatch");
    };
    char savedName[sizeof(g_session.m_playerName)];
    std::memcpy(savedName, g_session.m_playerName, sizeof(savedName));
    std::memset(g_session.m_playerName, 0, sizeof(savedName));
    std::memcpy(g_session.m_playerName, "Local%s", 7);
    g_windowMgr.ClearChatEvents();

    std::vector<u8> divorce(26, '%');
    divorce[0] = 5;
    divorce[1] = 2;
    server.Send(std::vector<u8>(divorce.begin(), divorce.begin() + 13));
    PumpUntilBuffered(input, 13);
    Require(g_windowMgr.GetChatEvents().empty(), "partial divorce emitted a notice");
    std::vector<u8> tail(divorce.begin() + 13, divorce.end());
    for (const auto& result : {Unhex("160200000000"), Unhex("160201000000"), Unhex("160202000000"),
            Unhex("160200010000"), Unhex("1602ffffffff")}) {
        tail.insert(tail.end(), result.begin(), result.end());
    }
    server.Send(tail);
    WaitKernelPending(input, static_cast<int>(tail.size()));
    Require(ProcessGameModePacketLoop(mode, input, router, 6).packetsDispatched == 6,
        "relationship notices did not frame across fragmentation and coalescing");
    const auto& notices = g_windowMgr.GetChatEvents();
    Require(notices.size() == 4 && notices.front().text.find("Local%s") != std::string::npos
        && notices.front().text.find(std::string(24, '%')) != std::string::npos,
        "relationship notices lost a name or surfaced an unknown 0216 result");
    Require(notices[1].text == "You cannot adopt more than 1 child."
        && notices[2].text == "You must be at least character level 70 in order to adopt someone."
        && notices[3].text == "You cannot adopt a married person.",
        "0216 did not present the expected three rejection notices");

    std::vector<u8> recall(26, '%');
    recall[0] = 0xe6;
    recall[1] = 1;
    const std::vector<u8> skill{0x1a, 1, 0x50, 1, 1, 0, 0x44, 0, 0, 0, 0x44, 0, 0, 0, 1};
    auto recallAndSkill = recall;
    recallAndSkill.insert(recallAndSkill.end(), skill.begin(), skill.end());
    receive(recallAndSkill, 2);
    Require(player.GetChatBubbleText().find(std::string(24, '%')) == 0,
        "recall skill did not show the full literal partner name");
    auto otherDivorce = divorce;
    otherDivorce[2] = 'X';
    receive(otherDivorce, 1);
    Require(mode.m_recallPartnerName == std::string(24, '%'),
        "divorce notice with a different name cleared the pending partner");
    auto emptyDivorce = divorce;
    emptyDivorce[2] = 0;
    const auto beforeEmpty = g_windowMgr.GetChatEvents().size();
    receive(emptyDivorce, 1);
    Require(mode.m_recallPartnerName == std::string(24, '%')
        && g_windowMgr.GetChatEvents().size() == beforeEmpty,
        "empty divorce notice changed relationship state or displayed a message");
    auto divorceAndSkill = divorce;
    divorceAndSkill.insert(divorceAndSkill.end(), skill.begin(), skill.end());
    receive(divorceAndSkill, 2);
    Require(mode.m_recallPartnerName.empty() && player.GetChatBubbleText().find('%') == std::string::npos,
        "matching divorce did not clear the partner before the following recall skill");

    receive(recall, 1);
    recallAndSkill[2] = 0;
    receive(recallAndSkill, 2);
    Require(mode.m_recallPartnerName.empty() && player.GetChatBubbleText().find('%') == std::string::npos,
        "empty recall name retained the previous partner");

    const auto countWeddingEffects = [](const CGameActor& actor) {
        return std::count_if(actor.m_effectList.begin(), actor.m_effectList.end(), [](const CRagEffect* effect) {
            return effect && effect->GetEffectType() == 347;
        });
    };
    g_session.m_isEffectOn = false;
    receive({0xea, 1, 0x44, 0, 0, 0}, 1);
    Require(countWeddingEffects(player) == 0, "disabled effects allowed a wedding effect");
    g_session.m_isEffectOn = true;
    receive({0xea, 1, 0x44, 0, 0, 0, 0xea, 1, 0x55, 0, 0, 0, 0xea, 1, 0x66, 0, 0, 0}, 3);
    Require(countWeddingEffects(player) == 1 && countWeddingEffects(remote) == 1,
        "wedding effect did not resolve local and remote actors");
    world.UnregisterActor(&remote);
    g_session.m_aid = oldAid;
    g_session.m_isEffectOn = oldEffects;
    SkillPacketReplayAccess::Restore(oldMode, oldModeType);
    std::memcpy(g_session.m_playerName, savedName, sizeof(savedName));
    g_windowMgr.ClearChatEvents();
}

void AdoptionConsentReplay()
{
    CGameMode mode;
    CGameModePacketRouter router;
    RegisterDefaultGameModePacketHandlers(router);
    TestConnection input;
    LoopbackPeer server(input);
    auto* connection = CRagConnection::instance();
    connection->Disconnect();
    LoopbackPeer peer(*connection);

    std::vector<u8> invitation(34, 0);
    invitation[0] = 0xf6;
    invitation[1] = 1;
    invitation[2] = 0x44;
    invitation[6] = 0x55;
    invitation[10] = 'P';
    const auto deliver = [&] {
        server.Send(invitation);
        WaitKernelPending(input, static_cast<int>(invitation.size()));
        Require(ProcessGameModePacketLoop(mode, input, router, 1).packetsDispatched == 1,
            "adoption invitation did not frame and dispatch");
    };
    deliver();
    Require(g_windowMgr.m_roomMessageBox && g_windowMgr.m_roomMessageBox->GetMessageId() == 794,
        "adoption invitation did not open consent");
    auto* consent = g_windowMgr.m_roomMessageBox;
    const auto rejection = Unhex("160201000000");
    server.Send(rejection);
    WaitKernelPending(input, static_cast<int>(rejection.size()));
    Require(ProcessGameModePacketLoop(mode, input, router, 1).packetsDispatched == 1
        && g_windowMgr.m_roomMessageBox == consent
        && SelectSocket(peer.peer.value, true, false, std::chrono::milliseconds(30)) == 0,
        "0216 rejection interfered with a separate pending adoption invitation");
    g_windowMgr.m_roomMessageBox->Dismiss(true);
    Require(g_windowMgr.m_roomMessageBox && g_windowMgr.m_roomMessageBox->GetMessageId() == 888
        && SelectSocket(peer.peer.value, true, false, std::chrono::milliseconds(30)) == 0,
        "initial adoption consent sent before the consequences warning");
    g_windowMgr.m_roomMessageBox->Dismiss(true);
    Require(peer.ReceiveExact(14) == std::vector<u8>{0xf7, 1, 0x44, 0, 0, 0, 0x55, 0, 0, 0, 1, 0, 0, 0},
        "adoption acceptance did not send both parent account IDs");

    deliver();
    g_windowMgr.m_roomMessageBox->Dismiss(true);
    auto* consequences = g_windowMgr.m_roomMessageBox;
    Require(consequences && consequences->GetMessageId() == 888, "adoption decline fixture did not reach the warning");
    invitation[6] = invitation[2]; // Both parent IDs cannot name the same account.
    deliver();
    Require(g_windowMgr.m_roomMessageBox == consequences,
        "invalid adoption invitation replaced the pending consequences prompt");
    invitation[6] = 0x55;
    consequences->Dismiss(false);
    Require(peer.ReceiveExact(14) == std::vector<u8>{0xf7, 1, 0x44, 0, 0, 0, 0x55, 0, 0, 0, 0, 0, 0, 0}
        && !g_windowMgr.m_roomMessageBox, "declining the consequences did not settle the pending invitation");

    deliver();
    g_windowMgr.m_roomMessageBox->Dismiss(true);
    invitation[2] = 0x66;
    deliver();
    Require(g_windowMgr.m_roomMessageBox && g_windowMgr.m_roomMessageBox->GetMessageId() == 794,
        "replacement adoption did not restart consent");
    g_windowMgr.m_roomMessageBox->Dismiss(false);
    Require(peer.ReceiveExact(14) == std::vector<u8>{0xf7, 1, 0x66, 0, 0, 0, 0x55, 0, 0, 0, 0, 0, 0, 0},
        "adoption decline did not address the replacement invitation");
    deliver();
    mode.ClearAdoptionInvitation();
    mode.UpdateAdoptionInvitation();
    Require(!g_windowMgr.m_roomMessageBox && SelectSocket(peer.peer.value, true, false, std::chrono::milliseconds(30)) == 0,
        "adoption teardown sent a reply or reopened the prompt");
    Require(!mode.SendMsg(CGameMode::GameMsg_RequestPlayerContextAction, 0x77,
        CGameMode::PlayerContext_RequestAdoption, 0), "ineligible adoption request was sent");
    {
        auto* character = g_session.GetMutableSelectedCharacterInfo();
        Require(character, "adoption replay needs the selected character from login replay");
        const auto oldCharacter = *character;
        const auto oldSkills = g_session.GetSkillItems();
        const auto oldParty = g_session.GetPartyList();
        CWorld world;
        CGameActor candidate;
        candidate.m_gid = 0x77;
        candidate.m_isPc = 1;
        candidate.m_job = 0;
        world.RegisterActor(&candidate);
        mode.m_world = &world;
        character->level = 70;
        character->job = 7;
        g_session.ClearSkillItems();
        PLAYER_SKILL_INFO recall{};
        recall.SKID = 336;
        recall.m_isValid = 1;
        recall.level = 1;
        g_session.SetSkillItem(recall);
        FRIEND_INFO member{};
        member.isValid = 1;
        member.AID = candidate.m_gid;
        member.GID = 0x99;
        member.characterName = "Candidate";
        g_session.m_partyList = {member};
        Require(mode.SendMsg(CGameMode::GameMsg_RequestPlayerContextAction, candidate.m_gid,
            CGameMode::PlayerContext_RequestAdoption, 0)
            && peer.ReceiveExact(6) == std::vector<u8>{0xf9, 1, 0x77, 0, 0, 0},
            "eligible adoption did not emit the candidate account ID");
        const int oldJob = g_session.m_playerJob;
        const auto oldAid = g_session.m_aid;
        CPlayer child;
        child.m_gid = g_session.m_aid = 0x45;
        world.m_player = &child;
        const auto receiveTransition = [&](const std::vector<u8>& frames, int count) {
            server.Send(frames);
            WaitKernelPending(input, static_cast<int>(frames.size()));
            Require(ProcessGameModePacketLoop(mode, input, router, count).packetsDispatched == count,
                "post-adoption update did not dispatch");
        };
        receiveTransition({0xd7, 1, 0x45, 0, 0, 0, 0, 0xb7, 0x0f, 0, 0,
            0xb0, 0, 55, 0, 12, 0, 0, 0,
            0xb1, 0, 2, 0, 75, 0, 0, 0, 0xb1, 0, 23, 0, 100, 0, 0, 0}, 4);
        int progress = 0;
        Require(child.m_job == 4023 && g_session.m_playerJob == 4023 && character->job == 4023
            && character->joblevel == 12 && g_session.TryGetJobExpPercent(&progress) && progress == 75,
            "post-adoption job or restored progress did not reach the local character");
        std::vector<u8> addedSkills;
        std::vector<u8> snapshot{0x0f, 1, 115, 0};
        for (const int id : {408, 409, 5065}) {
            std::array<u8, 37> row{static_cast<u8>(id), static_cast<u8>(id >> 8)};
            row[6] = 1;
            addedSkills.insert(addedSkills.end(), {0x11, 1});
            addedSkills.insert(addedSkills.end(), row.begin(), row.end());
            snapshot.insert(snapshot.end(), row.begin(), row.end());
        }
        receiveTransition(addedSkills, 3);
        Require(g_session.GetSkillItemBySkillId(5065), "adoption skill grant was dropped");
        receiveTransition(snapshot, 1);
        Require(g_session.GetSkillItemBySkillId(408) && g_session.GetSkillItemBySkillId(409)
            && g_session.GetSkillItemBySkillId(5065), "restored baby skill snapshot lost an adoption skill");
        receiveTransition({0xd7, 1, 0x77, 0, 0, 0, 0, 0xb7, 0x0f, 1, 0}, 1);
        Require(candidate.m_job == 4023 && !mode.CanRequestAdoption(candidate.m_gid),
            "remote baby job update retained adoption eligibility");
        g_session.m_aid = oldAid;
        g_session.m_playerJob = oldJob;
        world.m_player = nullptr;
        g_session.m_partyList = oldParty;
        g_session.ClearSkillItems();
        for (const auto& skill : oldSkills) g_session.SetSkillItem(skill);
        *character = oldCharacter;
        world.UnregisterActor(&candidate);
        mode.m_world = nullptr;
    }
    connection->Disconnect();
}

void SocialNoticeReplay()
{
    CGameMode mode;
    CGameModePacketRouter router;
    RegisterDefaultGameModePacketHandlers(router);
    TestConnection input;
    LoopbackPeer server(input);
    const auto receive = [&](const std::vector<u8>& frames, int count) {
        server.Send(frames);
        WaitKernelPending(input, static_cast<int>(frames.size()));
        Require(ProcessGameModePacketLoop(mode, input, router, count).packetsDispatched == count,
            "social notice did not frame and dispatch");
    };
    const auto savedService = g_serviceType;
    g_windowMgr.ClearChatEvents();
    g_serviceType = ServiceAmerica;
    receive({0xc2, 0, 0x70, 0x11, 1, 0}, 1);
    Require(g_windowMgr.GetChatEvents().size() == 1
        && g_windowMgr.GetChatEvents().back().text.find("70000") != std::string::npos,
        "user count notice truncated the four-byte count");
    g_serviceType = ServiceChina;
    receive({0xc2, 0, 0xe8, 3, 1, 0}, 1);
    const auto low = g_windowMgr.GetChatEvents().back().text;
    receive({0xc2, 0, 0xe9, 3, 1, 0}, 1);
    Require(!low.empty() && g_windowMgr.GetChatEvents().back().text != low,
        "China user-count notice missed the 1000-player boundary");
    g_serviceType = savedService;

    const auto friendCount = g_session.GetFriendList().size();
    std::vector<u8> result(36, 0);
    result[0] = 9;
    result[1] = 2;
    result[2] = 1;
    const std::string name = "Friend%s";
    std::copy(name.begin(), name.end(), result.begin() + 12);
    g_windowMgr.ClearChatEvents();
    receive(result, 1);
    Require(g_windowMgr.GetChatEvents().size() == 1
        && g_windowMgr.GetChatEvents().back().text.find(name) != std::string::npos
        && g_windowMgr.GetChatEvents().back().color == 0xff0000u,
        "friend refusal did not display a red notice with the literal character name");
    result[2] = 2;
    receive(result, 1);
    Require(g_windowMgr.GetChatEvents().size() == 2 && g_session.GetFriendList().size() == friendCount,
        "friend list full did not display a notice or mutated the friend list");
    result[2] = 4;
    receive(result, 1);
    Require(g_windowMgr.GetChatEvents().size() == 2, "unknown friend result produced a notice");
    g_windowMgr.ClearChatEvents();
}

void FriendRemovalReplay()
{
    CGameMode mode;
    auto* previous = SkillPacketReplayAccess::Current();
    const auto previousType = SkillPacketReplayAccess::CurrentType();
    SkillPacketReplayAccess::SetCurrent(&mode);
    const auto oldFriends = g_session.GetFriendList();
    const int oldLoginOut = g_session.m_isLogInOut;
    g_session.m_isLogInOut = 1;
    g_session.ClearFriend();
    FRIEND_INFO entry{};
    entry.isValid = 1;
    entry.AID = 0x12345678;
    entry.GID = 0x90abcdef;
    entry.characterName = "DeleteReplay";
    g_session.AddFriendToList(entry);
    auto* messenger = static_cast<UIMessengerGroupWnd*>(g_windowMgr.MakeWindow(UIWindowMgr::WID_MESSENGERGROUPWND));
    Require(messenger, "messenger did not open for friend removal");
    messenger->SetShow(1);
    UIMessengerGroupWnd::DisplayData display;
    Require(messenger->GetDisplayDataForQt(&display) && display.rows.size() == 1,
        "messenger did not show the friend fixture");
    messenger->OnLBtnUp(display.rows[0].x + 1, display.rows[0].y + 1);
    display = {};
    Require(messenger->GetDisplayDataForQt(&display) && display.actionButtons.size() == 1,
        "selected friend did not expose its delete action");
    const auto button = display.actionButtons.front();
    const auto prompt = [&] {
        messenger->OnLBtnDown(button.x + 1, button.y + 1);
        messenger->OnLBtnUp(button.x + 1, button.y + 1);
        Require(g_windowMgr.m_roomMessageBox && g_windowMgr.m_roomMessageBox->HasCancel()
            && g_windowMgr.m_roomMessageBox->GetSourceOwner() == messenger,
            "friend removal did not open a messenger-owned confirmation");
    };
    auto* connection = CRagConnection::instance();
    connection->Disconnect();
    LoopbackPeer peer(*connection);
    prompt();
    g_windowMgr.m_roomMessageBox->Dismiss(false);
    Require(SelectSocket(peer.peer.value, true, false, std::chrono::milliseconds(30)) == 0,
        "cancelled friend removal sent a request");
    prompt();
    g_windowMgr.m_roomMessageBox->Dismiss(true);
    const std::vector<u8> request{3, 2, 0x78, 0x56, 0x34, 0x12, 0xef, 0xcd, 0xab, 0x90};
    Require(peer.ReceiveExact(10) == request && g_session.GetNumFriend() == 1,
        "friend removal request changed the row before confirmation or emitted incorrect bytes");

    CGameModePacketRouter router;
    RegisterDefaultGameModePacketHandlers(router);
    TestConnection input;
    LoopbackPeer server(input);
    const auto receive = [&](const std::vector<u8>& frame, int count = 1) {
        server.Send(frame);
        WaitKernelPending(input, static_cast<int>(frame.size()));
        Require(ProcessGameModePacketLoop(mode, input, router, count).packetsDispatched == count,
            "friend packet sequence did not frame and dispatch");
    };
    auto notice = request;
    notice[0] = 0x0a;
    notice[2] ^= 1;
    receive(notice);
    Require(g_session.GetNumFriend() == 1, "wrong account ID removed a friend");
    auto wrongCharacter = request;
    wrongCharacter[0] = 0x0a;
    wrongCharacter[6] ^= 1;
    receive(wrongCharacter);
    Require(g_session.GetNumFriend() == 1, "wrong character ID removed a friend");
    std::vector<u8> snapshot(36, 0);
    snapshot[0] = 1;
    snapshot[1] = 2;
    snapshot[2] = static_cast<u8>(snapshot.size());
    std::copy(request.begin() + 2, request.end(), snapshot.begin() + 4);
    snapshot[12] = 'N';
    auto partial = snapshot;
    partial.push_back(0);
    partial[2]++;
    receive(partial);
    Require(g_session.GetFriendList().front().characterName == "DeleteReplay",
        "partial friend snapshot replaced the current roster");
    auto invalidRow = snapshot;
    invalidRow.resize(68);
    invalidRow[2] = 68;
    receive(invalidRow);
    Require(g_session.GetNumFriend() == 1 && g_session.GetFriendList().front().characterName == "DeleteReplay",
        "invalid trailing friend row partially replaced the current roster");
    std::copy(snapshot.begin() + 4, snapshot.end(), invalidRow.begin() + 36);
    receive(invalidRow);
    Require(g_session.GetFriendList().front().characterName == "DeleteReplay",
        "duplicate character identity replaced the current roster");
    auto duplicateName = invalidRow;
    duplicateName[36] ^= 1;
    duplicateName[40] ^= 1;
    receive(duplicateName);
    Require(g_session.GetNumFriend() == 1 && g_session.GetFriendList().front().characterName == "DeleteReplay",
        "duplicate name with distinct identities replaced the current roster");
    auto independentInvalidRow = duplicateName;
    independentInvalidRow[44] = 'R';
    for (const int field : {36, 40, 44}) {
        auto invalidField = independentInvalidRow;
        std::fill_n(invalidField.begin() + field, 4, 0);
        receive(invalidField);
        Require(g_session.GetNumFriend() == 1 && g_session.GetFriendList().front().characterName == "DeleteReplay",
            "an invalid trailing friend identity or name changed the roster");
    }
    receive(snapshot);
    display = {};
    Require(g_session.GetNumFriend() == 1 && g_session.GetFriendList().front().characterName == "N"
        && g_session.GetFriendList().front().state == 1
        && messenger->GetDisplayDataForQt(&display) && display.selectedIndex == -1
        && display.rows.size() == 1 && display.rows.front().name == "N",
        "complete snapshot failed to replace the roster and reset selection");
    auto presence = request;
    presence[0] = 6;
    presence.push_back(0);
    auto loginBatch = snapshot;
    loginBatch.insert(loginBatch.end(), presence.begin(), presence.end());
    receive(loginBatch, 2);
    Require(g_session.GetFriendList().front().state == 0 && mode.m_lastChat == "N has logged in.",
        "coalesced 0x0201 and 0x0206 did not publish the new friend's online state and notice");
    const int onlineChatCount = mode.m_recordChatNum;
    presence.back() = 1;
    for (const int identityOffset : {2, 6}) {
        auto wrongIdentity = presence;
        wrongIdentity[identityOffset] ^= 1;
        receive(wrongIdentity);
    }
    auto badStatus = presence;
    badStatus.back() = 2;
    receive(badStatus);
    Require(g_session.GetFriendList().front().state == 0 && mode.m_recordChatNum == onlineChatCount,
        "wrong friend identity or invalid status changed presence or displayed a notice");
    receive(presence);
    Require(g_session.GetFriendList().front().state == 1 && mode.m_lastChat == "N has logged out.",
        "standalone 0x0206 did not mark the friend offline and show the notice");
    g_session.m_isLogInOut = 0;
    presence.back() = 0;
    receive(presence);
    Require(g_session.GetFriendList().front().state == 0 && mode.m_lastChat == "N has logged out.",
        "disabled /loginout must suppress the notice while applying friend presence");
    notice[2] ^= 1;
    receive(notice);
    Require(g_session.GetNumFriend() == 0, "matching account and character did not remove the friend");
    auto siblings = snapshot;
    siblings.insert(siblings.end(), snapshot.begin() + 4, snapshot.end());
    siblings[2] = static_cast<u8>(siblings.size());
    siblings[40] ^= 1;
    siblings[44] = 'S';
    receive(siblings);
    display = {};
    Require(messenger->GetDisplayDataForQt(&display) && display.rows.size() == 2,
        "friend roster did not retain two characters sharing one account");
    messenger->OnLBtnUp(display.rows[0].x + 1, display.rows[0].y + 1);
    prompt();
    receive(notice);
    display = {};
    Require(g_session.GetNumFriend() == 1 && g_session.GetFriendList().front().characterName == "S"
        && messenger->GetDisplayDataForQt(&display) && display.selectedIndex == -1,
        "reciprocal removal did not preserve the unrelated character and reset selection");
    g_windowMgr.m_roomMessageBox->Dismiss(true);
    Require(SelectSocket(peer.peer.value, true, false, std::chrono::milliseconds(30)) == 0,
        "confirmation for an already removed friend sent a stale request");
    receive(notice);
    Require(g_session.GetNumFriend() == 1, "duplicate removal affected a different character");
    receive(snapshot);
    receive({1, 2, 4, 0});
    Require(g_session.GetNumFriend() == 0, "empty friend snapshot did not clear the roster");
    std::vector<u8> fullRoster(4 + 41 * 32, 0);
    fullRoster[0] = 1;
    fullRoster[1] = 2;
    for (int i = 0; i < 41; ++i) {
        auto row = fullRoster.begin() + 4 + i * 32;
        row[0] = 1; // Multiple characters can share the same account.
        row[4] = static_cast<u8>(i + 1);
        row[8] = static_cast<u8>('A' + i / 10);
        row[9] = static_cast<u8>('0' + i % 10);
    }
    const auto setLength = [](std::vector<u8>& frame) {
        frame[2] = static_cast<u8>(frame.size());
        frame[3] = static_cast<u8>(frame.size() >> 8);
    };
    setLength(fullRoster);
    receive(fullRoster);
    Require(g_session.GetNumFriend() == 0, "over-capacity friend snapshot changed the roster");
    fullRoster.resize(4 + 40 * 32);
    setLength(fullRoster);
    receive(fullRoster);
    Require(g_session.GetNumFriend() == 40, "selected maximum friend count was not accepted");
    g_session.m_isLogInOut = oldLoginOut;
    g_windowMgr.DeleteWindow(messenger);
    g_session.ClearFriend();
    for (const auto& friendInfo : oldFriends) g_session.AddFriendToList(friendInfo);
    connection->Disconnect();
    SkillPacketReplayAccess::Restore(previous, previousType);
}

void PrivacyConfigurationReplay()
{
    CGameMode mode;
    CGameModePacketRouter router;
    RegisterDefaultGameModePacketHandlers(router);
    auto* oldMode = SkillPacketReplayAccess::Current();
    const auto oldModeType = SkillPacketReplayAccess::CurrentType();
    SkillPacketReplayAccess::SetCurrent(&mode);
    g_session.m_showEquipmentToOthers = false;
    g_session.m_refuseRecall = false;
    g_session.m_refusePartyInvites = false;
    auto* connection = CRagConnection::instance();
    connection->Disconnect();
    Require(!mode.SubmitSourceChat("/eqopen", "") && !mode.SubmitSourceChat("/refuserecall", "")
        && !mode.SubmitSourceChat("/refuse", ""), "closed connection accepted a privacy change");
    LoopbackPeer peer(*connection);
    Require(mode.SubmitSourceChat("/eqopen", "") && mode.SubmitSourceChat("/refuserecall", "")
        && mode.SubmitSourceChat("/refuse", ""), "privacy request send failed");
    Require(peer.ReceiveExact(23) == std::vector<u8>{
        0xd8, 2, 0, 0, 0, 0, 1, 0, 0, 0,
        0xd8, 2, 1, 0, 0, 0, 1, 0, 0, 0,
        0xc8, 2, 1}, "privacy requests emitted incorrect bytes");
    Require(!g_session.m_showEquipmentToOthers && !g_session.m_refuseRecall
        && !g_session.m_refusePartyInvites, "privacy request changed state before acknowledgement");

    TestConnection input;
    LoopbackPeer server(input);
    const auto receive = [&](const std::vector<u8>& frames, int count) {
        server.Send(frames);
        WaitKernelPending(input, static_cast<int>(frames.size()));
        Require(ProcessGameModePacketLoop(mode, input, router, count).packetsDispatched == count,
            "privacy acknowledgement did not frame and dispatch");
    };
    g_windowMgr.ClearChatEvents();
    receive({0xd9, 2, 1, 0, 0, 0, 1, 0, 0, 0, 0xd9, 2, 2, 0, 0, 0, 1, 0, 0, 0,
        0xd9, 2, 0, 0, 0, 0, 2, 0, 0, 0}, 3);
    Require(!g_session.m_showEquipmentToOthers && g_session.m_refuseRecall
        && g_windowMgr.GetChatEvents().size() == 1, "another configuration value changed equipment privacy");
    receive({0xd9, 2, 0, 0, 0, 0, 1, 0, 0, 0, 0xc9, 2, 1}, 2);
    Require(g_session.m_showEquipmentToOthers && g_session.m_refuseRecall
        && g_session.m_refusePartyInvites && g_windowMgr.GetChatEvents().size() == 3,
        "privacy acknowledgement did not apply independent state and notices");

    UIEquipWnd equipment;
    equipment.SetShow(1);
    UIEquipWnd::QtButtonDisplay visibility;
    const auto checkEquipmentControls = [&] {
        UIEquipWnd::QtButtonDisplay removeOption;
        UIEquipWnd::DisplayData display;
        Require(equipment.GetDisplayDataForQt(&display)
            && equipment.GetQtSystemButtonDisplayForQt(3, &removeOption) && removeOption.id == 138
            && equipment.GetQtSystemButtonDisplayForQt(5, &visibility) && visibility.id == 146,
            "equipment preview did not publish both option controls");
        Require(removeOption.x == equipment.m_x + display.preview.x
            && visibility.x == removeOption.x && visibility.width == removeOption.width
            && removeOption.width == display.preview.width
            && removeOption.y >= equipment.m_y + display.preview.y + display.preview.height
            && visibility.y >= removeOption.y + removeOption.height,
            "equipment remove-option and privacy controls overlap or do not align with the preview");
    };
    checkEquipmentControls();
    equipment.SendMsg(&equipment, 6, 145, 0, 0);
    Require(equipment.IsCompactMode(), "equipment did not enter compact layout");
    checkEquipmentControls();
    equipment.SendMsg(&equipment, 6, 145, 0, 0);
    Require(equipment.GetQtSystemButtonDisplayForQt(5, &visibility) && visibility.visible
        && visibility.label == "Public gear", "equipment control did not show confirmed visibility");
    equipment.OnLBtnDown(visibility.x + 1, visibility.y + 1);
    equipment.OnLBtnUp(visibility.x + 1, visibility.y + 1);
    Require(peer.ReceiveExact(10) == std::vector<u8>{0xd8, 2, 0, 0, 0, 0, 0, 0, 0, 0}
        && g_session.m_showEquipmentToOthers, "equipment control changed before the server reply");
    Require(mode.SubmitSourceChat("/accept", "") && peer.ReceiveExact(3) == std::vector<u8>{0xc8, 2, 0},
        "allow party invites did not send the correct request");
    connection->Disconnect();
    LoopbackPeer reconnect(*connection);
    receive({0xda, 2, 0, 0xc9, 2, 0, 0xd9, 2, 1, 0, 0, 0, 0, 0, 0, 0}, 3);
    Require(!g_session.m_showEquipmentToOthers && !g_session.m_refuseRecall
        && !g_session.m_refusePartyInvites
        && equipment.GetQtSystemButtonDisplayForQt(5, &visibility) && visibility.label == "Private gear",
        "reconnect snapshots did not restore all settings independently");
    g_windowMgr.ClearChatEvents();
    receive({0x91, 2, 0x4d, 5}, 1);
    const auto& denial = g_windowMgr.GetChatEvents();
    Require(denial.size() == 2 && !denial.front().text.empty()
        && denial.front().text == denial.back().text
        && !g_session.m_showEquipmentToOthers && !g_session.m_refuseRecall && !g_session.m_refusePartyInvites,
        "equipment lookup refusal was silent or changed local privacy");
    g_windowMgr.ClearChatEvents();
    connection->Disconnect();
    SkillPacketReplayAccess::Restore(oldMode, oldModeType);
}

void CompanionIdentityReplay()
{
    CGameMode mode;
    CGameModePacketRouter router;
    RegisterDefaultGameModePacketHandlers(router);
    const auto oldHomun = g_session.m_homunGID;
    const auto oldMerc = g_session.m_merGID;
    const auto oldHomunStatus = g_session.m_homunStatus;
    const auto oldMercStatus = g_session.m_merStatus;
    const auto oldHomunTarget = g_session.m_homunTarget;
    const auto oldMercTarget = g_session.m_merTarget;
    const auto oldSkills = g_session.GetMercSkillItems();
    g_session.m_homunGID = 0;
    g_session.m_merGID = 0;
    g_session.m_homunStatus = {};
    g_session.m_merStatus = {};
    Require(!g_windowMgr.MakeWindow(UIWindowMgr::WID_HOMUNINFOWND)
        && !g_windowMgr.MakeWindow(UIWindowMgr::WID_MERINFOWND),
        "companion status opened before the companion job was known");
    PLAYER_SKILL_INFO skill{};
    skill.SKID = 8201;
    g_session.SetMercSkillItem(skill);

    std::array<u8, 92> bytes{};
    bytes[0] = 0x30;
    bytes[1] = 0x02;
    bytes[4] = 0x11;
    bytes[7] = 0xf1;
    bytes[12] = 0x9b;
    bytes[13] = 0x02;
    bytes[14] = 0x22;
    bytes[17] = 0xf2;
    bytes[18] = 0xf9;
    bytes[19] = 0xff;
    bytes[34] = 'M';
    bytes[60] = 0x23;
    bytes[62] = 0x01;
    bytes[91] = 0x01;
    PacketView packet{};
    int consumed = 0;
    Require(TryReadPacket(bytes.data(), static_cast<int>(bytes.size()), packet, consumed) && consumed == 12,
        "homunculus identity did not frame at 12 bytes");
    Require(router.Dispatch(mode, packet) && g_session.m_homunGID == 0xf1000011u,
        "homunculus identity did not retain the unsigned GID");
    bytes[3] = 1;
    bytes[10] = 1;
    Require(router.Dispatch(mode, packet) && g_session.m_homunGID == 0xf1000011u
        && g_session.m_homunStatus.intimacy == 65536, "homunculus status lost the 32-bit update or replaced the GID");
    bytes[4] = 0x33;
    bytes[10] = 2;
    Require(router.Dispatch(mode, packet) && g_session.m_homunStatus.intimacy == 65536,
        "a delta for an old homunculus changed the current companion");
    bytes[4] = 0x11;
    bytes[2] = 1;
    Require(router.Dispatch(mode, packet) && g_session.m_homunStatus.intimacy == 65536,
        "an unsupported 0230 companion type changed homunculus status");
    bytes[2] = 0;

    std::array<u8, 71> homun{};
    homun[0] = 0x2e;
    homun[1] = 0x02;
    std::fill_n(homun.begin() + 2, 24, '%');
    homun[26] = 5;
    homun[27] = 7;
    homun[29] = 10;
    homun[34] = 0xf0;
    homun[51] = 0xff;
    homun[52] = 0xff;
    homun[55] = 0x45;
    homun[62] = 0xf0;
    homun[69] = 5;
    g_windowMgr.ClearChatEvents();
    Require(!TryReadPacket(homun.data(), 69, packet, consumed), "homunculus accepted the short snapshot layout");
    Require(TryReadPacket(homun.data(), 71, packet, consumed) && consumed == 71 && router.Dispatch(mode, packet),
        "homunculus snapshot did not frame and dispatch");
    const auto& hs = g_session.m_homunStatus;
    Require(hs.name == std::string(24, '%') && hs.nameModified == 1 && hs.level == 7
        && hs.hunger == 10 && hs.accessory == 0xf000 && hs.combat.hp == -1 && hs.combat.sp == 0x45
        && hs.experience == -268435456 && hs.combat.attackRange == 5, "homunculus snapshot field layout differed");
    Require(hs.lastWarnedHunger == 10 && g_windowMgr.GetChatEvents().size() == 1
        && g_windowMgr.GetChatEvents().front().color == 0xff0000u, "homunculus hunger notice lost the selected route or color");
    homun[29] = 11;
    Require(router.Dispatch(mode, packet), "non-warning hunger snapshot was unhandled");
    homun[29] = 10;
    Require(router.Dispatch(mode, packet) && g_windowMgr.GetChatEvents().size() == 1,
        "repeated hunger threshold produced another warning");
    homun[29] = 5;
    Require(router.Dispatch(mode, packet) && hs.lastWarnedHunger == 5
        && g_windowMgr.GetChatEvents().size() == 2, "a different hunger threshold did not warn");

    std::array<u8, 8> parameter{0xa2, 0x02, 7, 0, 0xff, 0xff, 0xff, 0xff};
    Require(TryReadPacket(parameter.data(), 8, packet, consumed) && consumed == 8 && router.Dispatch(mode, packet)
        && g_session.m_merStatus.combat.sp == 0, "mercenary parameter bypassed the alive gate");
    bytes[20] = 0x22;
    bytes[21] = 0x80;
    Require(!TryReadPacket(bytes.data() + 12, 72, packet, consumed),
        "mercenary init accepted the shorter incompatible layout");
    Require(TryReadPacket(bytes.data() + 12, 80, packet, consumed) && consumed == 80,
        "mercenary init did not frame at the selected length");
    Require(router.Dispatch(mode, packet) && g_session.m_merGID == 0xf2000022u
        && g_session.GetMercSkillItems().empty(), "mercenary init did not set identity and clear the previous skills");
    const auto& ms = g_session.m_merStatus;
    Require(ms.alive && ms.name == "M" && ms.combat.attack == -7 && ms.combat.magicAttack == 0x8022
        && ms.combat.hp == 0x10023
        && ms.combat.attackRange == 256, "mercenary init field layout differed");
    Require(TryReadPacket(parameter.data(), 8, packet, consumed) && router.Dispatch(mode, packet)
        && ms.combat.sp == -1, "mercenary parameter lost the signed 32-bit value");
    parameter[2] = 0xff;
    Require(router.Dispatch(mode, packet) && ms.combat.sp == -1 && ms.combat.hp == 0x10023,
        "unknown mercenary parameter changed the snapshot");

    const auto homunCombat = hs.combat;
    const auto dispatchMercStat = [&](u16 type, u32 value) {
        parameter = {0xa2, 0x02, static_cast<u8>(type), static_cast<u8>(type >> 8)};
        for (int i = 0; i < 4; ++i) parameter[4 + i] = static_cast<u8>(value >> (8 * i));
        Require(TryReadPacket(parameter.data(), parameter.size(), packet, consumed)
            && consumed == parameter.size() && router.Dispatch(mode, packet),
            "selected mercenary stat update did not frame and dispatch");
    };
    dispatchMercStat(5, 0x1020304);
    dispatchMercStat(6, 0x2030405);
    dispatchMercStat(7, 0x10203);
    dispatchMercStat(8, 0x20304);
    dispatchMercStat(0x29, 32000);
    dispatchMercStat(0x2b, 0x8123);
    dispatchMercStat(0x2d, 31);
    dispatchMercStat(0x2f, 46);
    dispatchMercStat(0x31, 56);
    dispatchMercStat(0x34, 17);
    dispatchMercStat(0x35, 128);
    dispatchMercStat(0xa5, 91);
    dispatchMercStat(0xbd, 0x01002003);
    dispatchMercStat(0xbe, 523);
    dispatchMercStat(0x0105, 1);
    Require(ms.combat.hp == 0x1020304 && ms.combat.maxHp == 0x2030405
        && ms.combat.sp == 0x10203 && ms.combat.maxSp == 0x20304
        && ms.combat.attack == 32000 && ms.combat.magicAttack == 0x8123
        && ms.combat.defense == 31 && ms.combat.magicDefense == 46 && ms.combat.hit == 56
        && ms.combat.critical == 17 && ms.combat.attackSpeed == 128 && ms.combat.flee == 91
        && ms.kills == 0x01002003 && ms.faith == 523 && ms.combat.attackRange == 256,
        "selected mercenary selectors changed the wrong field or value");
    const u32 mercGid = g_session.m_merGID;
    g_session.m_merGID = 0;
    dispatchMercStat(5, 9);
    Require(ms.combat.hp == 0x1020304, "mercenary parameter changed a snapshot without a contract identity");
    g_session.m_merGID = mercGid;
    Require(hs.combat.magicAttack == homunCombat.magicAttack && hs.combat.defense == homunCombat.defense
        && hs.combat.magicDefense == homunCombat.magicDefense && hs.combat.critical == homunCombat.critical,
        "mercenary stat updates changed homunculus combat state");

    struct FeedActor : CGameActor {
        int emotions = 0;
        void SendMsg(CGameObject* sender, int message, msgparam_t first, msgparam_t second, msgparam_t third) override
        {
            Require(!sender && message == 21 && first == 4 && second == 0 && third == 0,
                "homunculus feeding sent the wrong actor message");
            ++emotions;
        }
    } homunActor, otherActor;
    homunActor.m_gid = g_session.m_homunGID;
    homunActor.m_job = 6001;
    otherActor.m_gid = g_session.m_merGID;
    otherActor.m_job = 6017;
    CWorld world;
    world.m_actorList.push_back(&homunActor);
    world.m_actorList.push_back(&otherActor);
    mode.m_world = &world;
    std::array<u8, 5> feed{0x2f, 0x02, 2, 0xf5, 1};
    g_windowMgr.ClearChatEvents();
    Require(!TryReadPacket(feed.data(), 4, packet, consumed), "short homunculus feed result framed");
    Require(TryReadPacket(feed.data(), 5, packet, consumed) && consumed == 5 && router.Dispatch(mode, packet)
        && hs.stateId == 29 && homunActor.emotions == 0 && g_windowMgr.GetChatEvents().empty(),
        "homunculus feed success did not set state 29 without failure effects");
    const auto feedBatch = Unhex("30020002110000f11500000030020001110000f1640000002f0201f501");
    TestConnection input;
    LoopbackPeer server(input);
    server.Send(feedBatch);
    WaitKernelPending(input, static_cast<int>(feedBatch.size()));
    Require(ProcessGameModePacketLoop(mode, input, router, 3).packetsDispatched == 3
        && input.BufferedBytes() == 0 && hs.hunger == 21 && hs.intimacy == 100
        && hs.stateId == 29 && homunActor.emotions == 0,
        "selected feeding updates did not frame and apply before their success result");
    feed[2] = 0;
    Require(router.Dispatch(mode, packet), "homunculus feed failure did not dispatch");
    const auto& feedEvents = g_windowMgr.GetChatEvents();
    ITEM_INFO food{};
    food.SetItemId(501);
    const auto foodName = food.GetItemName();
    Require(feedEvents.size() == 2 && feedEvents[0].text == feedEvents[1].text
        && !foodName.empty() && feedEvents[0].text.find(foodName) != std::string::npos
        && feedEvents[0].color == 0xf51e1eu && feedEvents[1].color == 0xf51e1eu
        && feedEvents[0].source.route == ro::chat::NoticeRoute::Normal
        && feedEvents[1].source.route == ro::chat::NoticeRoute::Command
        && hs.stateId == 29 && homunActor.emotions == 1 && otherActor.emotions == 0,
        "homunculus feed failure lost the food name, notice routes, or actor emotion");
    g_session.m_homunGID = 0;
    Require(router.Dispatch(mode, packet) && g_windowMgr.GetChatEvents().size() == 4
        && homunActor.emotions == 1, "feed failure without a homunculus did not retain the notices");

    g_session.m_homunGID = homunActor.m_gid;
    g_session.m_homunStatus.alive = true;
    g_session.m_merStatus.alive = true;
    constexpr u32 feedStart = 0xffffff00u;
    companion_ai::TickOwnedCompanionActor(otherActor, feedStart - 3);
    Require(otherActor.m_baseAction != 56 && !hs.feedStartedAt,
        "mercenary consumed the homunculus feed presentation");
    homunActor.m_stateId = kGameActorCastingLoopStateId;
    companion_ai::TickOwnedCompanionActor(homunActor, feedStart - 3);
    Require(!hs.feedStartedAt && homunActor.m_baseAction != 56, "feeding interrupted a cast");
    homunActor.m_stateId = kGameActorSkillStateId;
    homunActor.m_isMotionFinished = 0;
    companion_ai::TickOwnedCompanionActor(homunActor, feedStart - 2);
    Require(!hs.feedStartedAt && homunActor.m_baseAction != 56, "feeding interrupted a skill motion");
    homunActor.m_stateId = kGameActorAttackStateId;
    homunActor.m_isMotionFinished = 0;
    companion_ai::TickOwnedCompanionActor(homunActor, feedStart - 1);
    Require(!hs.feedStartedAt && homunActor.m_baseAction != 56, "feeding interrupted an attack");
    homunActor.m_isMotionFinished = 1;
    companion_ai::TickOwnedCompanionActor(homunActor, feedStart);
    Require(hs.feedStartedAt == feedStart && homunActor.m_baseAction == 56 && homunActor.m_motionType == 0,
        "owned homunculus did not start the selected feed loop");
    companion_ai::TickOwnedCompanionActor(homunActor, feedStart + 2999);
    Require(hs.stateId == 29 && homunActor.m_baseAction == 56, "feed loop ended early");
    companion_ai::TickOwnedCompanionActor(homunActor, feedStart + 3000);
    Require(!hs.feedStartedAt && !hs.stateId && homunActor.m_baseAction != 56, "feed loop did not expire");

    feed[2] = 1;
    Require(router.Dispatch(mode, packet), "second feed result did not dispatch");
    companion_ai::TickOwnedCompanionActor(homunActor, feedStart + 3100);
    Require(hs.feedStartedAt.has_value(), "second feed loop did not start");
    homunActor.SetState(companion_ai::MOTION_MOVE);
    companion_ai::TickOwnedCompanionActor(homunActor, feedStart + 6100);
    Require(!hs.feedStartedAt && !hs.stateId && homunActor.m_stateId == companion_ai::MOTION_MOVE,
        "feed expiry interrupted a newer movement");
    Require(router.Dispatch(mode, packet), "third feed result did not dispatch");
    companion_ai::TickOwnedCompanionActor(homunActor, feedStart + 6200);
    Require(hs.feedStartedAt.has_value(), "feed retirement fixture did not start");
    mode.DeactivateHomunculus();
    Require(!hs.feedStartedAt && !hs.stateId && !homunActor.m_homunAI && g_session.m_merStatus.alive,
        "homunculus deactivation left feed state or retired the mercenary");
    mode.m_world = nullptr;
    g_windowMgr.ClearChatEvents();

    g_session.m_homunGID = homunActor.m_gid;
    g_session.m_homunStatus.alive = false;
    g_session.m_merStatus.alive = false;
    const auto dispatchActor = [&](auto& bytes) {
        Require(TryReadPacket(bytes.data(), static_cast<int>(bytes.size()), packet, consumed)
            && consumed == static_cast<int>(bytes.size()) && router.Dispatch(mode, packet),
            "companion actor packet did not frame and dispatch");
    };
    const auto putGid = [](u8* dst, u32 gid) {
        for (unsigned i = 0; i < 4; ++i) dst[i] = static_cast<u8>(gid >> (8 * i));
    };
    const auto spawn = [&](u32 gid, u16 job) {
        std::array<u8, 53> entry{0x79, 0};
        putGid(entry.data() + 2, gid);
        entry[14] = static_cast<u8>(job);
        entry[15] = static_cast<u8>(job >> 8);
        dispatchActor(entry);
    };
    const auto vanish = [&](u32 gid, u8 reason) {
        std::array<u8, 7> removal{0x80};
        putGid(removal.data() + 2, gid);
        removal[6] = reason;
        dispatchActor(removal);
    };
    std::array<u8, 42> npcEntry{0x7c, 0, 9};
    putGid(npcEntry.data() + 3, homunActor.m_gid);
    npcEntry[21] = 0x71;
    npcEntry[22] = 0x17;
    dispatchActor(npcEntry);
    Require(!hs.alive, "dedicated NPC entry set the companion alive flag");
    g_session.m_merTarget = {homunActor.m_gid, 0, 0, false, true};
    vanish(homunActor.m_gid, 0);
    spawn(homunActor.m_gid, 6001);
    spawn(otherActor.m_gid, 6017);
    Require(hs.alive && ms.alive, "registered companion entries did not set alive flags");
    g_session.m_homunStatus.job = 6001;
    g_session.m_merStatus.job = 6017;
    auto* homunWindow = g_windowMgr.MakeWindow(UIWindowMgr::WID_HOMUNINFOWND);
    auto* mercWindow = g_windowMgr.MakeWindow(UIWindowMgr::WID_MERINFOWND);
    Require(homunWindow && mercWindow && homunWindow != mercWindow
        && g_windowMgr.MakeWindow(UIWindowMgr::WID_HOMUNINFOWND) == homunWindow,
        "companion status windows did not retain separate instances");
    Require(g_windowMgr.HasNativePopupAtPoint(mercWindow->m_x + 5, mercWindow->m_y + 5),
        "companion status did not claim pointer input from the Qt chat bridge");
    const auto homunDisplay = g_windowMgr.m_homunInfoWnd->GetDisplay();
    const auto mercDisplay = g_windowMgr.m_merInfoWnd->GetDisplay();
    Require(homunDisplay.gauges.size() == 4 && mercDisplay.gauges.size() == 2
        && homunDisplay.gauges[3].filledWidth == hs.hunger * 102 / 100
        && std::any_of(mercDisplay.text.begin(), mercDisplay.text.end(), [](const auto& row) {
            return row.value == "Archer Mercenary";
        }), "companion snapshots did not reach their respective status windows");
    g_session.m_homunTarget = {otherActor.m_gid, 0, 0, false, true};
    vanish(homunActor.m_gid, 0);
    Require(hs.alive && g_session.m_homunGID == homunActor.m_gid
        && g_windowMgr.m_homunInfoWnd == homunWindow,
        "ordinary companion removal reset homunculus identity or the status window");
    Require(!g_session.m_homunTarget.gid && !g_session.m_homunTarget.attacking,
        "ordinary companion removal retained the retired controller's attack selection");
    Require(g_session.m_merTarget.gid == homunActor.m_gid && g_session.m_merTarget.attacking,
        "ordinary actor removal cleared the mercenary's target");
    spawn(homunActor.m_gid, 6001);
    vanish(homunActor.m_gid, 1);
    Require(!g_session.m_merTarget.gid && !g_session.m_merTarget.attacking,
        "actor death did not clear the mercenary's matching target");
    Require(!hs.alive && ms.alive && g_session.m_homunGID == homunActor.m_gid
        && !g_windowMgr.m_homunInfoWnd && g_windowMgr.m_merInfoWnd == mercWindow,
        "homunculus death did not clear only the owned alive flag");
    spawn(homunActor.m_gid, 6001);
    Require(!hs.alive, "an update to an existing companion marked it alive again");
    vanish(homunActor.m_gid, 0);
    vanish(otherActor.m_gid, 0);

    const auto oldAid = g_session.m_aid;
    g_session.m_aid = 0x01234567;
    g_session.m_homunStatus.alive = true;
    homunWindow = g_windowMgr.MakeWindow(UIWindowMgr::WID_HOMUNINFOWND);
    Require(homunWindow && g_windowMgr.MakeWindow(UIWindowMgr::WID_HOMUNSKILLLISTWND),
        "could not reopen homunculus windows before skill 244");
    std::array<u8, 15> reset{0x1a, 0x01, 244, 0, 1};
    putGid(reset.data() + 6, otherActor.m_gid);
    putGid(reset.data() + 10, otherActor.m_gid);
    reset[14] = 1;
    dispatchActor(reset);
    Require(hs.alive && g_windowMgr.m_homunInfoWnd == homunWindow && g_windowMgr.m_homunSkillListWnd,
        "another player's skill 244 cleared the local homunculus");
    putGid(reset.data() + 6, g_session.m_aid);
    putGid(reset.data() + 10, g_session.m_aid);
    g_session.m_homunTarget.gid = otherActor.m_gid;
    g_session.m_homunStatus.stateId = HomunculusStatus::kFeedState;
    std::vector<u8> oversizedRest(reset.begin(), reset.end());
    oversizedRest.push_back(0);
    Require(router.Dispatch(mode, {0x011A, 16, oversizedRest.data()}), "oversized AM_REST route missing");
    reset[14] = 0;
    dispatchActor(reset);
    reset[14] = 2;
    dispatchActor(reset);
    Require(hs.alive && hs.stateId == HomunculusStatus::kFeedState && g_session.m_homunTarget.gid == otherActor.m_gid
        && g_windowMgr.m_homunInfoWnd == homunWindow && g_windowMgr.m_homunSkillListWnd,
        "failed or malformed local AM_REST changed the active homunculus");
    reset[14] = 1;
    dispatchActor(reset);
    Require(!hs.alive && ms.alive && g_session.m_homunGID == homunActor.m_gid && !hs.stateId && !hs.feedStartedAt
        && !g_session.m_homunTarget.gid
        && !g_windowMgr.m_homunInfoWnd && !g_windowMgr.m_homunSkillListWnd
        && g_windowMgr.m_merInfoWnd == mercWindow,
        "local skill 244 did not reset the homunculus status window and alive flag");
    Require(mercWindow->SendMsg(nullptr, 6, 135, 0, 0) && !g_windowMgr.m_merInfoWnd,
        "mercenary status close button did not delete its window");
    g_session.m_aid = oldAid;

    const auto oldElemental = g_session.m_elementalStatus;
    g_session.m_elementalStatus = {0x12345678, 1, 2, 3, 4};
    auto& outgoingHomun = g_session.m_homunStatus;
    outgoingHomun.name = "Outgoing Homunculus";
    outgoingHomun.nameModified = 1;
    outgoingHomun.combat.maxHp = 5000;
    outgoingHomun.hunger = 10;
    outgoingHomun.lastWarnedHunger = 10;
    outgoingHomun.skillPoints = 4;
    outgoingHomun.stateId = HomunculusStatus::kFeedState;
    outgoingHomun.feedStartedAt = 100;
    auto& outgoingMerc = g_session.m_merStatus;
    outgoingMerc.name = "Outgoing Mercenary";
    outgoingMerc.combat.maxSp = 600;
    outgoingMerc.expiresAt = 1000;
    outgoingMerc.calls = 12;
    g_session.ResetCompanionMapState();
    Require(g_session.m_elementalStatus.gid == 0 && g_session.m_elementalStatus.maxSp == 0,
        "companion map reset retained the previous elemental snapshot");
    Require(!hs.stateId && !hs.feedStartedAt, "companion map reset retained the outgoing feed presentation");
    Require(hs.name.empty() && hs.nameModified == 0 && hs.combat.maxHp == 0
        && hs.skillPoints == 0
        && ms.name.empty() && ms.combat.maxSp == 0 && ms.expiresAt == 0,
        "companion map reset retained outgoing status snapshots");
    Require(hs.hunger == 10 && hs.lastWarnedHunger == 10 && ms.calls == 12,
        "companion map reset discarded the handoff's retained hunger or call count");
    g_session.m_elementalStatus = oldElemental;
    mode.m_world = &g_world;
    constexpr u32 reentryHomun = 0xf1000041u;
    constexpr u32 reentryMerc = 0xf2000042u;
    npcEntry[2] = 8;
    putGid(npcEntry.data() + 3, reentryHomun);
    dispatchActor(npcEntry);
    npcEntry[2] = 9;
    putGid(npcEntry.data() + 3, reentryMerc);
    npcEntry[21] = 0x81; // 6017, the selected mercenary job.
    dispatchActor(npcEntry);
    Require(!hs.alive && !ms.alive && g_session.m_homunGID == 0 && g_session.m_merGID == 0,
        "nearby companion entries claimed ownership before the server identity packets");

    std::array<u8, 12> reentryHomunIdentity{0x30, 0x02};
    putGid(reentryHomunIdentity.data() + 4, reentryHomun);
    dispatchActor(reentryHomunIdentity);
    Require(hs.name.empty() && hs.nameModified == 0 && hs.combat.maxHp == 0 && hs.skillPoints == 0,
        "the new homunculus inherited status before its first snapshot");
    g_windowMgr.ClearChatEvents();
    auto hungerDelta = reentryHomunIdentity;
    hungerDelta[3] = 2;
    hungerDelta[8] = 5;
    putGid(hungerDelta.data() + 4, homunActor.m_gid);
    dispatchActor(hungerDelta);
    Require(hs.hunger == 10 && g_windowMgr.GetChatEvents().empty(),
        "an outgoing homunculus hunger delta changed the active companion");
    putGid(hungerDelta.data() + 4, reentryHomun);
    dispatchActor(hungerDelta);
    Require(hs.hunger == 5 && hs.lastWarnedHunger == 5 && g_windowMgr.GetChatEvents().size() == 1
        && g_windowMgr.GetChatEvents().front().color == 0xff0000u,
        "the active homunculus hunger delta did not show the threshold warning");
    dispatchActor(hungerDelta);
    Require(g_windowMgr.GetChatEvents().size() == 1, "a repeated hunger delta duplicated the warning");
    std::array<u8, 80> reentryMercIdentity{0x9b, 0x02};
    putGid(reentryMercIdentity.data() + 2, reentryMerc);
    dispatchActor(reentryMercIdentity);
    Require(hs.alive && hs.job == 6001 && g_session.m_homunGID == reentryHomun
        && ms.alive && ms.job == 6017 && g_session.m_merGID == reentryMerc,
        "selected companion spawn-before-identity sequence did not restore local ownership");
    g_session.m_merTarget = {reentryHomun, 0, 0, false, true};
    vanish(reentryMerc, 0);
    Require(ms.alive && g_session.m_merGID == reentryMerc,
        "out-of-sight removal retired the active mercenary contract");
    Require(!g_session.m_merTarget.gid && !g_session.m_merTarget.attacking,
        "out-of-sight removal retained the retired mercenary controller's attack selection");

    g_session.SetMercSkillItem(skill);
    g_session.m_merTarget = {reentryHomun, 8, 9, false, true};
    mode.m_skillUseInfo = {8201, 1, 5, 2};
    Require(g_windowMgr.MakeWindow(UIWindowMgr::WID_MERINFOWND), "could not open mercenary status before refresh");
    auto* refreshedWindow = g_windowMgr.m_merInfoWnd;
    Require(g_windowMgr.MakeWindow(UIWindowMgr::WID_MERSKILLLISTWND), "could not open mercenary skills before refresh");
    auto* refreshedSkills = g_windowMgr.m_merSkillListWnd;
    refreshedWindow->m_isDirty = 0;
    refreshedSkills->m_isDirty = 0;
    auto replacement = reentryMercIdentity;
    putGid(replacement.data() + 2, 0);
    dispatchActor(replacement);
    Require(g_session.m_merGID == reentryMerc && g_session.GetMercSkillItems().size() == 1,
        "zero-GID snapshot changed the active mercenary");
    auto refreshMerc = reentryMercIdentity;
    constexpr char refreshedName[] = "Mercenary 23-byte name!";
    static_assert(sizeof(refreshedName) == 24);
    std::memcpy(refreshMerc.data() + 22, refreshedName, sizeof(refreshedName));
    refreshMerc[8] = 0x34;
    refreshMerc[9] = 0xf2;
    refreshMerc[46] = 99;
    putGid(refreshMerc.data() + 48, 0x01020304u);
    putGid(refreshMerc.data() + 52, 0x02030405u);
    putGid(refreshMerc.data() + 56, 0x00010203u);
    putGid(refreshMerc.data() + 60, 0x00020304u);
    putGid(refreshMerc.data() + 64, 0x80000001u);
    refreshMerc[68] = 10;
    putGid(refreshMerc.data() + 70, 1234);
    putGid(refreshMerc.data() + 74, 5678);
    refreshMerc[78] = 8;
    dispatchActor(refreshMerc);
    Require(ms.name == refreshedName && ms.level == 99 && ms.combat.magicAttack == 0xf234
        && ms.combat.hp == 0x01020304 && ms.combat.maxHp == 0x02030405
        && ms.combat.sp == 0x00010203 && ms.combat.maxSp == 0x00020304
        && ms.expiresAt == 0x80000001u && ms.faith == 10 && ms.calls == 1234 && ms.kills == 5678
        && ms.combat.attackRange == 8, "same-GID refresh lost mercenary snapshot fields");
    Require(ms.job == 6017 && g_session.m_merTarget.gid == reentryHomun && mode.m_skillUseInfo.id == 8201
        && g_windowMgr.m_merInfoWnd == refreshedWindow && g_session.GetMercSkillItems().size() == 1,
        "same-GID refresh discarded actor identity, controls, or skills before the refreshed list");
    Require(refreshedWindow->IsUpdateNeed(), "mercenary snapshot left the cached status display current");
    const std::array<u8, 4> refreshedEmptySkills{0x9d, 0x02, 4, 0};
    dispatchActor(refreshedEmptySkills);
    Require(g_session.GetMercSkillItems().empty(), "the refreshed empty skill list did not retire old skills");
    Require(g_windowMgr.m_merSkillListWnd == refreshedSkills && refreshedSkills->IsUpdateNeed(),
        "mercenary skill refresh did not request a redraw of the existing window");
    g_session.SetMercSkillItem(skill);
    const auto refreshedDisplay = static_cast<UICompanionStatusWnd*>(refreshedWindow)->GetDisplay();
    Require(std::any_of(refreshedDisplay.text.begin(), refreshedDisplay.text.end(), [](const auto& entry) {
        return entry.value.rfind("2038-01-", 0) == 0;
    }), "mercenary window did not display a high-bit expiry timestamp");

    constexpr u32 replacementMerc = 0xf2000044u;
    putGid(replacement.data() + 2, replacementMerc);
    dispatchActor(replacement);
    Require(ms.alive && g_session.m_merGID == replacementMerc && ms.job == -1
        && g_session.m_merTarget.gid == 0 && mode.m_skillUseInfo.id == 0 && !g_windowMgr.m_merInfoWnd
        && g_session.GetMercSkillItems().empty() && hs.alive && g_session.m_homunGID == reentryHomun,
        "replacement mercenary inherited the previous actor's job, target, controls, or skills");
    auto replacementEntry = npcEntry;
    putGid(replacementEntry.data() + 3, replacementMerc);
    replacementEntry[21] = 0x82; // 6018.
    dispatchActor(replacementEntry);
    Require(ms.job == 6018 && g_windowMgr.MakeWindow(UIWindowMgr::WID_MERINFOWND),
        "mercenary entry did not fill the job after identity arrived first");
    vanish(replacementMerc, 0);

    for (u16 messageId : {u16{1266}, u16{1267}}) {
        dispatchActor(npcEntry);
        dispatchActor(reentryMercIdentity);
        g_session.SetMercSkillItem(skill);
        g_session.m_merTarget = {reentryHomun, 8, 9, true, true};
        const int pendingSkill = messageId == 1266 ? 8201 : 28;
        mode.m_skillUseInfo = {pendingSkill, 1, 5, 2};
        Require(g_windowMgr.MakeWindow(UIWindowMgr::WID_MERINFOWND)
            && g_windowMgr.MakeWindow(UIWindowMgr::WID_MERSKILLLISTWND),
            "could not open active mercenary windows before terminal notice");
        std::array<u8, 4> notice{0x91, 0x02, static_cast<u8>(messageId), static_cast<u8>(messageId >> 8)};
        dispatchActor(notice);
        Require(!ms.alive && ms.job == -1 && g_session.m_merGID == 0
            && g_session.m_merTarget.gid == 0 && !g_session.m_merTarget.attacking
            && g_session.GetMercSkillItems().empty()
            && !g_windowMgr.m_merInfoWnd && !g_windowMgr.m_merSkillListWnd,
            "terminal mercenary notice left active contract state or controls");
        dispatchMercStat(5, 1);
        Require(ms.combat.hp == 0 && !ms.alive, "late 02A2 changed retired mercenary status");
        Require(mode.m_skillUseInfo.id == (messageId == 1266 ? 0 : pendingSkill)
            && hs.alive && g_session.m_homunGID == reentryHomun,
            "terminal mercenary notice mishandled pending skill or homunculus state");
        vanish(reentryMerc, 0);
    }

    dispatchActor(npcEntry);
    dispatchActor(reentryMercIdentity);
    g_session.SetMercSkillItem(skill);
    g_session.m_merTarget = {reentryHomun, 8, 9, true, true};
    mode.m_skillUseInfo = {8201, 1, 5, 2};
    Require(g_windowMgr.MakeWindow(UIWindowMgr::WID_MERINFOWND)
        && g_windowMgr.MakeWindow(UIWindowMgr::WID_MERSKILLLISTWND),
        "could not open active mercenary windows before owner death");

    CPlayer owner;
    owner.m_gid = 0xf1000033;
    auto* oldPlayer = g_world.m_player;
    g_world.m_player = &owner;
    constexpr u32 reentryElemental = 0xf3000043;
    // MAIN 20080910 non-player spawn and walk carry object type 10 for BL_ELEM.
    npcEntry[2] = 10;
    putGid(npcEntry.data() + 3, reentryElemental);
    npcEntry[21] = 0x42;
    npcEntry[22] = 0x08; // EL_AGNI_S, job 2114.
    dispatchActor(npcEntry);
    auto* elemental = g_world.GetGameActorByAID(reentryElemental);
    Require(elemental && elemental->m_objectType == 10 && elemental->m_job == 2114 && !elemental->m_isPc,
        "selected elemental spawn did not create the expected non-player actor");
    std::array<u8, 67> elementalWalk{0xec, 0x02, 10};
    putGid(elementalWalk.data() + 3, reentryElemental);
    elementalWalk[7] = 150;
    elementalWalk[17] = 0x42;
    elementalWalk[18] = 0x08;
    elementalWalk[56] = 0x40; // Source (1, 0), destination (2, 0).
    elementalWalk[58] = 0x08;
    dispatchActor(elementalWalk);
    Require(g_world.GetGameActorByAID(reentryElemental) == elemental && elemental->m_objectType == 10
        && mode.m_actorPosList.at(reentryElemental).x == 1,
        "selected elemental walk did not update the same actor at its path start");
    std::array<u8, 22> elementalSnapshot{0x1d, 0x08};
    putGid(elementalSnapshot.data() + 2, reentryElemental);
    dispatchActor(elementalSnapshot);
    vanish(reentryElemental, 0);
    Require(g_session.m_elementalStatus.gid == reentryElemental && !g_world.GetGameActorByAID(reentryElemental),
        "ordinary visibility removal retired the elemental snapshot");
    vanish(reentryMerc, 0);
    Require(ms.alive && g_session.m_merGID == reentryMerc,
        "mercenary removal preceding owner death retired the contract early");
    vanish(owner.m_gid, 1);
    g_world.UnregisterActor(&owner);
    g_world.m_player = oldPlayer;
    Require(mode.m_isPlayerDead && !ms.alive && ms.job == -1 && g_session.m_merGID == 0
        && g_session.m_merTarget.gid == 0 && g_session.GetMercSkillItems().empty()
        && mode.m_skillUseInfo.id == 0 && !g_windowMgr.m_merInfoWnd && !g_windowMgr.m_merSkillListWnd
        && hs.alive && g_session.m_homunGID == reentryHomun && g_session.m_elementalStatus.gid == 0,
        "local owner death did not retire the mercenary and elemental independently of the homunculus");
    g_session.m_elementalStatus = oldElemental;

    vanish(reentryHomun, 0);
    mode.m_world = nullptr;

    const auto oldHomunSkills = g_session.GetHomunSkillItems();
    PLAYER_SKILL_INFO previousHomunSkill{};
    previousHomunSkill.SKID = 8001;
    g_session.SetHomunSkillItem(previousHomunSkill);
    g_session.m_homunStatus.name = "Previous homunculus";
    g_session.m_homunStatus.level = 77;
    const std::array<u8, 12> replacementIdentity{0x30, 0x02, 0, 0, 0x51, 0x04, 0, 0xf1};
    Require(router.Dispatch(mode, PacketView{0x0230, 12, replacementIdentity.data()})
        && g_session.m_homunGID == 0xf1000451u && !hs.alive && hs.name.empty() && hs.level == 0
        && g_session.GetHomunSkillItems().empty() && !mode.m_actorNameListByGID.count(g_session.m_homunGID),
        "a replacement homunculus inherited the previous name, status, or skills");
    for (const auto& entry : oldHomunSkills) g_session.SetHomunSkillItem(entry);

    g_session.m_homunGID = oldHomun;
    g_session.m_merGID = oldMerc;
    g_session.m_homunStatus = oldHomunStatus;
    g_session.m_merStatus = oldMercStatus;
    g_session.m_homunTarget = oldHomunTarget;
    g_session.m_merTarget = oldMercTarget;
    for (const auto& entry : oldSkills) g_session.SetMercSkillItem(entry);
}

void CompanionCommandReplay()
{
    CGameMode mode;
    auto* connection = CRagConnection::instance();
    connection->Disconnect();
    LoopbackPeer peer(*connection);

    Require(mode.SendMsg(198, 0x101, 0, 0) == 1
        && peer.ReceiveExact(5) == std::vector<u8>{0x2d, 0x02, 0, 0, 1},
        "homunculus command differed from selected wire layout");
    Require(mode.SendMsg(200, 0x102, 0, 0) == 1
        && peer.ReceiveExact(3) == std::vector<u8>{0x9f, 0x02, 2},
        "mercenary dismissal differed from selected wire layout");

    Require(mode.SendMsg(199, 0, 0, 0) == 0, "homunculus rename accepted a null name");
    const char shortName[] = "Al";
    const std::vector<u8> shortPacket = [] {
        std::vector<u8> bytes{0x31, 0x02, 'A', 'l'};
        bytes.resize(26);
        return bytes;
    }();
    Require(mode.SendMsg(199, reinterpret_cast<msgparam_t>(shortName), 0, 0) == 1
        && peer.ReceiveExact(26) == shortPacket, "homunculus rename did not zero-pad a short name");
    const char longName[] = "ABCDEFGHIJKLMNOPQRSTUVWXYZ";
    std::vector<u8> longPacket{0x31, 0x02};
    longPacket.insert(longPacket.end(), longName, longName + 23);
    longPacket.push_back(0);
    Require(mode.SendMsg(199, reinterpret_cast<msgparam_t>(longName), 0, 0) == 1
        && peer.ReceiveExact(26) == longPacket, "homunculus rename did not terminate a truncated name");
    Require(SelectSocket(peer.peer.value, true, false, std::chrono::milliseconds(50)) == 0,
        "companion commands emitted unexpected trailing bytes");

    auto* oldMode = SkillPacketReplayAccess::Current();
    const auto oldModeType = SkillPacketReplayAccess::CurrentType();
    const auto oldHomunculus = g_session.m_homunStatus;
    const auto oldMercenary = g_session.m_merStatus;
    const auto oldMercGid = g_session.m_merGID;
    const auto oldMercTarget = g_session.m_merTarget;
    const auto oldMercSkills = g_session.GetMercSkillItems();
    SkillPacketReplayAccess::SetCurrent(&mode);
    g_session.m_homunStatus = {};
    g_session.m_homunStatus.job = 6001;
    g_session.m_homunStatus.alive = true;
    g_session.m_homunStatus.name = "Original";
    g_session.m_merStatus.job = 6017;
    g_session.m_merStatus.alive = true;
    auto* homun = static_cast<UICompanionStatusWnd*>(g_windowMgr.MakeWindow(UIWindowMgr::WID_HOMUNINFOWND));
    Require(homun && homun->GetNameEdit(), "homunculus status did not expose the one-time editor");

    const auto confirm = [&](UICompanionStatusWnd* window, int action, bool accept) {
        Require(window->SendMsg(nullptr, 6, action, 0, 0) && g_windowMgr.m_roomMessageBox
            && g_windowMgr.m_roomMessageBox->GetSourceOwner() == window
            && g_windowMgr.m_roomMessageBox->HasCancel(), "companion action lacked its owned confirmation");
        Require(SelectSocket(peer.peer.value, true, false, std::chrono::milliseconds(50)) == 0,
            "companion action sent before confirmation");
        g_windowMgr.m_roomMessageBox->Dismiss(accept);
    };
    const auto& buttons = homun->GetButtons();
    const auto feed = std::find_if(buttons.begin(), buttons.end(), [](const auto* button) { return button->m_id == 224; });
    Require(feed != buttons.end(), "homunculus status did not create the feed button");
    g_windowMgr.OnLBtnDown((*feed)->m_x + 2, (*feed)->m_y + 2);
    g_windowMgr.OnLBtnUp((*feed)->m_x + 2, (*feed)->m_y + 2);
    Require(g_windowMgr.m_roomMessageBox && g_windowMgr.m_roomMessageBox->GetMessageId() == 601,
        "clicking Feed did not open the selected prompt");
    g_windowMgr.m_roomMessageBox->Dismiss(false);
    Require(SelectSocket(peer.peer.value, true, false, std::chrono::milliseconds(50)) == 0,
        "cancelled feed emitted a packet");
    confirm(homun, 224, true);
    Require(peer.ReceiveExact(5) == std::vector<u8>{0x2d, 0x02, 0, 0, 1}
        && g_session.m_homunStatus.alive && g_windowMgr.m_homunInfoWnd == homun,
        "confirmed feed changed the owner or emitted the wrong packet");

    auto* edit = homun->GetNameEdit();
    edit->SetText("123456789012345678901234");
    Require(homun->SendMsg(nullptr, 6, 118, 0, 0) && g_windowMgr.m_roomMessageBox
        && !g_windowMgr.m_roomMessageBox->HasCancel() && g_windowMgr.m_roomMessageBox->GetMessageId() == 938,
        "24-byte rename did not show the source length error");
    g_windowMgr.m_roomMessageBox->Dismiss();
    edit->SetText("");
    g_windowMgr.OnLBtnDown(edit->m_x + 2, edit->m_y + 2);
    g_windowMgr.OnLBtnUp(edit->m_x + 2, edit->m_y + 2);
    for (const char letter : std::string_view(shortName)) g_windowMgr.OnChar(letter);
    Require(std::string_view(edit->GetText()) == shortName, "focused name editor did not receive character input");
    confirm(homun, 118, false);
    Require(homun->GetNameEdit() == edit && !g_session.m_homunStatus.nameModified,
        "cancelled rename consumed the one-time editor");
    confirm(homun, 118, true);
    Require(peer.ReceiveExact(26) == shortPacket && homun->GetNameEdit() == edit
        && std::string_view(edit->GetText()) == shortName
        && g_session.m_homunStatus.name == "Original" && !g_session.m_homunStatus.nameModified,
        "sending a rename changed server-owned state or removed the retryable editor");
    std::array<u8, 71> renamed{0x2e, 0x02};
    std::copy_n(shortName, sizeof(shortName), renamed.begin() + 2);
    renamed[26] = 0x05; // Active with the server's rename lock set.
    Require(GetProductionGameModePacketRouter().Dispatch(mode, PacketView{0x022E, 71, renamed.data()})
        && !homun->GetNameEdit() && g_session.m_homunStatus.name == shortName
        && g_session.m_homunStatus.nameModified,
        "accepted rename snapshot did not update the name and close the one-time editor");
    Require(homun->SendMsg(nullptr, 6, 223, 0, 0) && g_windowMgr.m_homunSkillListWnd,
        "homunculus skill button did not open its own list");
    confirm(homun, 225, true);
    Require(peer.ReceiveExact(5) == std::vector<u8>{0x2d, 0x02, 0, 0, 2}
        && !g_session.m_homunStatus.alive && !g_windowMgr.m_homunInfoWnd
        && !g_windowMgr.m_homunSkillListWnd && g_session.m_merStatus.alive,
        "confirmed homunculus dismissal did not close only the homunculus status");

    auto* merc = static_cast<UICompanionStatusWnd*>(g_windowMgr.MakeWindow(UIWindowMgr::WID_MERINFOWND));
    Require(merc, "mercenary status did not open for dismissal");
    g_session.m_merGID = 0xf1000034;
    g_session.m_merTarget = {0xf1000035, 8, 9, true, true};
    PLAYER_SKILL_INFO mercSkill{};
    mercSkill.SKID = 8201;
    g_session.SetMercSkillItem(mercSkill);
    mode.m_skillUseInfo = {8201, 1, 5, 2};
    Require(merc->SendMsg(nullptr, 6, 283, 0, 0) && g_windowMgr.m_merSkillListWnd,
        "mercenary skill button did not open its own list");
    confirm(merc, 284, true);
    Require(peer.ReceiveExact(3) == std::vector<u8>{0x9f, 0x02, 2}
        && !g_session.m_merStatus.alive && g_session.m_merStatus.job == -1
        && g_session.m_merGID == 0 && g_session.m_merTarget.gid == 0
        && g_session.GetMercSkillItems().empty() && mode.m_skillUseInfo.id == 0
        && !g_windowMgr.m_merInfoWnd && !g_windowMgr.m_merSkillListWnd,
        "confirmed mercenary dismissal left active contract state or controls");

    connection->Disconnect();
    g_session.m_merStatus = {};
    g_session.m_merStatus.job = 6017;
    g_session.m_merStatus.alive = true;
    g_session.m_merGID = 0xf1000034;
    g_session.m_merTarget = {0xf1000035, 8, 9, true, true};
    g_session.SetMercSkillItem(mercSkill);
    mode.m_skillUseInfo = {8201, 1, 5, 2};
    merc = static_cast<UICompanionStatusWnd*>(g_windowMgr.MakeWindow(UIWindowMgr::WID_MERINFOWND));
    Require(merc && merc->SendMsg(nullptr, 6, 283, 0, 0) && g_windowMgr.m_merSkillListWnd
        && merc->SendMsg(nullptr, 6, 284, 0, 0) && g_windowMgr.m_roomMessageBox,
        "could not open mercenary dismissal after disconnect");
    g_windowMgr.m_roomMessageBox->Dismiss(true);
    Require(g_session.m_merStatus.alive && g_session.m_merGID == 0xf1000034
        && g_session.m_merTarget.gid == 0xf1000035 && g_session.GetMercSkillItems().size() == 1
        && mode.m_skillUseInfo.id == 8201 && g_windowMgr.m_merInfoWnd == merc && g_windowMgr.m_merSkillListWnd,
        "failed dismissal send retired the mercenary contract");
    g_session.m_homunStatus.alive = true;
    g_session.m_homunStatus.name = "Original";
    g_session.m_homunStatus.nameModified = 0;
    homun = static_cast<UICompanionStatusWnd*>(g_windowMgr.MakeWindow(UIWindowMgr::WID_HOMUNINFOWND));
    Require(homun, "could not reopen homunculus status after disconnect");
    edit = homun->GetNameEdit();
    Require(edit, "could not open the rename editor after disconnect");
    edit->SetText("RetryName");
    Require(homun->SendMsg(nullptr, 6, 118, 0, 0) && g_windowMgr.m_roomMessageBox,
        "could not open homunculus rename confirmation after disconnect");
    g_windowMgr.m_roomMessageBox->Dismiss(true);
    Require(g_session.m_homunStatus.name == "Original" && !g_session.m_homunStatus.nameModified
        && homun->GetNameEdit() == edit && std::string_view(edit->GetText()) == "RetryName",
        "failed rename send changed the name or removed the retryable editor");
    Require(homun->SendMsg(nullptr, 6, 225, 0, 0) && g_windowMgr.m_roomMessageBox,
        "could not open homunculus dismissal after disconnect");
    g_windowMgr.m_roomMessageBox->Dismiss(true);
    Require(g_session.m_homunStatus.alive && g_windowMgr.m_homunInfoWnd == homun,
        "failed dismissal send deactivated the homunculus");
    g_windowMgr.CloseCompanionWindows(true);
    g_windowMgr.CloseCompanionWindows(false);
    g_session.ClearMercSkillItems();

    g_session.m_homunStatus = oldHomunculus;
    g_session.m_merStatus = oldMercenary;
    g_session.m_merGID = oldMercGid;
    g_session.m_merTarget = oldMercTarget;
    for (const auto& entry : oldMercSkills) g_session.SetMercSkillItem(entry);
    SkillPacketReplayAccess::Restore(oldMode, oldModeType);
}

void PlayerSkillListSnapshotReplay()
{
    SetCase("player_skill_list_snapshot", "PK23.SKILL-RECEIVE", "PK45.03-010f-selected",
        "ProcessGameModePacketLoop -> HandlePlayerSkillList -> CSession");
    const auto savedSkills = g_session.GetSkillItems();
    g_session.ClearSkillItems();
    PLAYER_SKILL_INFO stale{};
    stale.SKID = 28;
    stale.m_isValid = 1;
    g_session.SetSkillItem(stale);

    CGameMode mode;
    TestConnection input;
    CGameModePacketRouter router;
    RegisterDefaultGameModePacketHandlers(router);
    auto receive = [&](const std::vector<u8>& frame) {
        Require(input.QueueBytes(frame) && ProcessGameModePacketLoop(mode, input, router, 1).packetsDispatched == 1,
            "skill snapshot did not reach the production router");
    };
    auto snapshot = Unhex(
        "0f012900"
        "1e0002000000030015000800"
        "414c5f444543414749000000000000000000000000000000"
        "01");
    Require(snapshot.size() == 41, "selected skill snapshot must contain a 37-byte record");
    auto mismatch = snapshot;
    mismatch[2] = 4;
    Require(router.Dispatch(mode, {0x010F, 41, mismatch.data()}), "skill list route missing");
    auto partial = snapshot;
    partial.push_back(0xaa);
    partial[2] = 42;
    receive(partial);
    Require(g_session.GetSkillItems().size() == 1 && g_session.GetSkillItemBySkillId(28),
        "malformed skill list replaced the existing snapshot");

    receive(snapshot);
    const auto* learned = g_session.GetSkillItemBySkillId(30);
    Require(g_session.GetSkillItems().size() == 1 && learned && learned->type == 2
        && learned->level == 3 && learned->spcost == 21 && learned->attackRange == 8 && learned->upgradable == 1,
        "selected 010F did not replace the skill snapshot with all wire fields");

    // The selected full list sends WE_CALLPARTNER separately as a skill grant.
    const auto grant = Unhex(
        "1101500104000000010001000900"
        "57455f43414c4c504152544e455200000000000000000000"
        "00");
    Require(grant.size() == 39, "selected skill grant must contain a 37-byte record");
    auto* previousMode = SkillPacketReplayAccess::Current();
    const int previousType = SkillPacketReplayAccess::CurrentType();
    SkillPacketReplayAccess::SetCurrent(&mode);
    mode.m_isReqUpgradeSkillLevel = 1;
    auto paddedGrant = grant;
    paddedGrant.push_back(0);
    Require(router.Dispatch(mode, {0x0111, 40, paddedGrant.data()}), "skill grant route missing");
    auto invalidGrant = grant;
    invalidGrant.back() = 2;
    receive(invalidGrant);
    invalidGrant = grant;
    invalidGrant[2] = invalidGrant[3] = 0;
    receive(invalidGrant);
    Require(g_session.GetSkillItems().size() == 1 && g_session.GetSkillItemBySkillId(30)
        && mode.m_isReqUpgradeSkillLevel, "malformed 0111 mutated skill state or released the upgrade request");
    receive(grant);
    receive(grant);
    const auto* callPartner = g_session.GetSkillItemBySkillId(336);
    Require(g_session.GetSkillItems().size() == 2 && g_session.GetSkillItemBySkillId(30)
        && callPartner && callPartner->type == 4 && callPartner->level == 1 && callPartner->spcost == 1
        && callPartner->attackRange == 9 && !callPartner->upgradable && mode.m_isReqUpgradeSkillLevel,
        "valid 0111 lost the snapshot row or request state, duplicated the grant, or changed its fields");
    SkillPacketReplayAccess::Restore(previousMode, previousType);

    receive(Unhex("0f010400"));
    Require(g_session.GetSkillItems().empty(), "header-only 010F did not clear the player skill snapshot");

    for (const auto& skill : savedSkills) g_session.SetSkillItem(skill);
}

void CompanionSkillListReplay()
{
    CGameMode mode;
    CGameModePacketRouter router;
    RegisterDefaultGameModePacketHandlers(router);
    const auto oldHomun = g_session.GetHomunSkillItems();
    const auto oldMerc = g_session.GetMercSkillItems();
    const auto oldMercStatus = g_session.m_merStatus;
    const auto oldMercGid = g_session.m_merGID;
    const auto oldMercTarget = g_session.m_merTarget;
    const auto oldHomunStatus = g_session.m_homunStatus;
    const auto oldMode = SkillPacketReplayAccess::Current();
    const auto oldModeType = SkillPacketReplayAccess::CurrentType();
    const auto oldHomunUse = g_session.GetHomunSkillUseLevel(8000);
    const auto oldHealUse = g_session.GetHomunSkillUseLevel(8001);
    const auto oldMercUse = g_session.GetMerSkillUseLevel(8200);
    SkillPacketReplayAccess::SetCurrent(&mode);
    g_session.m_homunStatus.skillPoints = 0;

    const auto listPacket = [&](u16 opcode, u16 skillId, u8 count, u8 level = 4) {
        std::vector<u8> bytes(4 + 37 * count);
        bytes[0] = static_cast<u8>(opcode);
        bytes[1] = static_cast<u8>(opcode >> 8);
        bytes[2] = static_cast<u8>(bytes.size());
        for (u8 i = 0; i < count; ++i) {
            auto* row = bytes.data() + 4 + 37 * i;
            row[0] = static_cast<u8>(skillId + i);
            row[1] = static_cast<u8>((skillId + i) >> 8);
            row[2] = 1;
            row[6] = level;
            row[8] = 7;
            row[36] = 1;
        }
        PacketView view{};
        int consumed = 0;
        Require(TryReadPacket(bytes.data(), static_cast<int>(bytes.size()), view, consumed)
            && consumed == static_cast<int>(bytes.size()) && router.Dispatch(mode, view),
            "companion skill list packet did not frame and dispatch");
    };
    listPacket(0x0235, 8000, 3);
    g_session.m_merGID = 0;
    g_session.m_merStatus = {};
    g_session.ClearMercSkillItems();
    listPacket(0x029d, 8201, 1);
    Require(g_session.GetMercSkillItems().empty(), "029D populated skills before mercenary initialization");
    const std::array<u8, 80> mercIdentity{0x9b, 0x02, 0x42, 0, 0, 0xf1};
    Require(router.Dispatch(mode, PacketView{0x029b, 80, mercIdentity.data()}) && g_session.m_merStatus.alive,
        "029B did not establish a mercenary for the skill list");
    listPacket(0x029d, 8200, 1);
    const std::array<u8, 41> inconsistentLength{0x9d, 0x02, 4, 0, 0x31, 0x20};
    Require(router.Dispatch(mode, PacketView{0x029d, 41, inconsistentLength.data()})
        && g_session.GetMercSkillItemBySkillId(8200) && g_session.GetMercSkillItems().size() == 1,
        "029D with an inconsistent length changed the current skill list");
    auto* homun = static_cast<UICompanionSkillListWnd*>(g_windowMgr.MakeWindow(UIWindowMgr::WID_HOMUNSKILLLISTWND));
    auto* merc = static_cast<UICompanionSkillListWnd*>(g_windowMgr.MakeWindow(UIWindowMgr::WID_MERSKILLLISTWND));
    if (homun) homun->Resize(280, 120);
    if (merc) merc->Resize(280, 120);
    Require(homun && merc && homun->GetRows().size() == 2 && merc->GetRows().size() == 1
        && homun->GetRows().front().id == 8000 && merc->GetRows().front().id == 8200,
        "companion list mixed caches or rendered the wrong rows");
    ro::UiMessageStrings messages;
    messages.Load();
    Require(homun->GetTitle() == messages.Get(937, "Homunculus Skill List")
        && merc->GetTitle() == messages.Get(1262, "Mercenary Skill List"),
        "companion lists did not use their localized message entries");
    homun->OnWheel(-1);
    Require(homun->GetRows().front().id == 8001, "companion list did not scroll to the next row");
    homun->OnWheel(1);
    homun->Move(10, 10);
    merc->Move(310, 10);
    const int miniX = homun->m_x + homun->m_w - 25;
    const int miniY = homun->m_y + 5;
    g_windowMgr.OnLBtnDown(miniX, miniY);
    g_windowMgr.OnLBtnUp(miniX, miniY);
    Require(g_windowMgr.m_homunSkillListWnd == homun && homun->m_h == 120,
        "companion list mini button changed the window despite having no reference action");
    const int scrollX = homun->m_x + homun->m_w - 8;
    const int scrollDown = homun->m_y + homun->m_h - 29;
    g_windowMgr.OnLBtnDown(scrollX, scrollDown);
    g_windowMgr.OnLBtnUp(scrollX, scrollDown);
    Require(homun->GetRows().front().id == 8001 && merc->GetScrollThumb().bottom == 0,
        "companion down arrow did not advance its own list");
    const auto thumb = homun->GetScrollThumb();
    g_windowMgr.OnLBtnDown(scrollX, homun->m_y + thumb.top + 2);
    g_windowMgr.OnMouseMove(scrollX, homun->m_y + 14);
    g_windowMgr.OnLBtnUp(scrollX, homun->m_y + 14);
    Require(homun->GetRows().front().id == 8000, "dragging the companion scrollbar did not return to the first row");
    const int gripX = homun->m_x + homun->m_w - 3;
    const int gripY = homun->m_y + homun->m_h - 3;
    g_windowMgr.OnLBtnDown(gripX, gripY);
    g_windowMgr.OnMouseMove(gripX + 40, gripY + 40);
    g_windowMgr.OnLBtnUp(gripX + 40, gripY + 40);
    Require(homun->m_w == 312 && homun->m_h == 152 && homun->GetRows().size() == 3
        && homun->GetScrollThumb().bottom == 0 && merc->m_w == 280 && merc->m_h == 120,
        "companion resize did not snap geometry or expose the extra row");
    g_session.SetHomunSkillUseLevel(8000, 2);
    g_session.SetMerSkillUseLevel(8200, 3);
    g_session.SetHomunSkillUseLevel(8001, 4);
    const int healLevelY = homun->m_y + 17 + 32 + 18;
    const auto clickLevel = [&](int x, int releaseY) {
        g_windowMgr.OnLBtnDown(homun->m_x + x, healLevelY);
        g_windowMgr.OnLBtnUp(homun->m_x + x, releaseY);
    };
    clickLevel(113, healLevelY - 18);
    Require(g_session.GetHomunSkillUseLevel(8001) == 4, "releasing outside changed the companion use level");
    for (int i = 0; i < 4; ++i) clickLevel(113, healLevelY);
    const auto healRow = homun->GetRows()[1];
    Require(healRow.levelSelectable && healRow.useLevel == 1 && healRow.spCost == 13
        && g_session.GetMerSkillUseLevel(8200) == 3, "companion level controls did not clamp or update the per-level cost");
    clickLevel(193, healLevelY);
    homun->OnLBtnDblClk(homun->m_x + 10, healLevelY - 14);
    Require(mode.m_skillUseInfo.id == 8001 && mode.m_skillUseInfo.level == 2,
        "companion skill cast did not use the adjusted level");
    homun->OnLBtnDown(homun->m_x + 10, healLevelY - 14);
    homun->OnMouseMove(homun->m_x + 30, healLevelY - 14);
    Require(mode.m_dragInfo.skillId == 8001 && mode.m_dragInfo.skillLevel == 2,
        "companion skill drag did not use the adjusted level");
    for (int i = 0; i < 4; ++i) clickLevel(193, healLevelY);
    Require(g_session.GetHomunSkillUseLevel(8001) == 4,
        "companion use level exceeded the learned level");
    homun->OnLBtnDown(homun->m_x + 10, homun->m_y + 22);
    homun->OnMouseMove(homun->m_x + 30, homun->m_y + 22);
    Require(mode.m_dragInfo.skillId == 8000 && mode.m_dragInfo.skillLevel == 2
        && mode.m_dragType == static_cast<int>(DragType::ShortcutSkill),
        "companion row did not carry its family skill and use level into shortcut drag");
    merc->OnLBtnDblClk(merc->m_x + 10, merc->m_y + 22);
    Require(mode.m_skillUseInfo.id == 8200 && mode.m_skillUseInfo.useType == 2,
        "double-click did not arm the mercenary skill");
    Require(!homun->GetRows().front().upgrade && !merc->GetRows().front().upgrade,
        "upgrade control ignored family or point gating");
    homun->Move(20, 20);
    merc->Move(330, 20);
    g_session.m_homunStatus.skillPoints = 1;
    const auto row = homun->GetRows().front();
    Require(row.upgrade && !merc->GetRows().front().upgrade, "homunculus upgrade control failed its family gate");
    const int upgradeX = homun->m_x + row.upgradeX + 1;
    const int upgradeY = homun->m_y + row.y + row.upgradeY + 1;
    auto* connection = CRagConnection::instance();
    connection->Disconnect();
    LoopbackPeer peer(*connection);
    g_windowMgr.OnLBtnDown(upgradeX, upgradeY);
    g_windowMgr.OnLBtnUp(upgradeX + row.upgradeSize, upgradeY);
    Require(SelectSocket(peer.peer.value, true, false, std::chrono::milliseconds(50)) == 0,
        "released-outside upgrade emitted a packet");
    const auto clickUpgrade = [&] {
        g_windowMgr.OnLBtnDown(upgradeX, upgradeY);
        g_windowMgr.OnLBtnUp(upgradeX, upgradeY);
    };
    clickUpgrade();
    Require(peer.ReceiveExact(4) == std::vector<u8>{0x12, 0x01, 0x40, 0x1f}
        && mode.m_homunSkillUpgrade.skillId == 8000 && !mode.m_isReqUpgradeSkillLevel
        && g_session.m_homunStatus.skillPoints == 1
        && homun->GetRows().front().level == 4,
        "homunculus upgrade did not send the selected request or updated state before the server");
    clickUpgrade();
    Require(SelectSocket(peer.peer.value, true, false, std::chrono::milliseconds(50)) == 0,
        "pending upgrade emitted a duplicate packet");
    mode.m_homunSkillUpgrade.sentAt = GetTickCount() - 5000u;
    clickUpgrade();
    Require(peer.ReceiveExact(4) == std::vector<u8>{0x12, 0x01, 0x40, 0x1f}
        && mode.m_homunSkillUpgrade.skillId == 8000 && !mode.m_homunSkillUpgrade.awaitingPoints
        && g_session.m_homunStatus.skillPoints == 1 && homun->GetRows().front().level == 4,
        "a silently rejected homunculus upgrade could not retry without changing local state");
    std::array<u8, 11> update{0x39, 0x02, 0x40, 0x1f, 5, 0, 11, 0, 1, 0, 1};
    PacketView updated{};
    int consumed = 0;
    mode.m_isReqUpgradeSkillLevel = 1; // An independent player skill request.
    const auto homunSkillCount = g_session.GetHomunSkillItems().size();
    auto wrongFamily = update;
    wrongFamily[2] = 0x09;
    wrongFamily[3] = 0x20;
    Require(TryReadPacket(wrongFamily.data(), static_cast<int>(wrongFamily.size()), updated, consumed)
        && router.Dispatch(mode, updated) && g_session.GetHomunSkillItems().size() == homunSkillCount
        && mode.m_homunSkillUpgrade.skillId == 8000 && !mode.m_homunSkillUpgrade.awaitingPoints
        && mode.m_isReqUpgradeSkillLevel, "foreign 0239 changed skill state or acknowledged an upgrade");
    Require(TryReadPacket(update.data(), static_cast<int>(update.size()), updated, consumed)
        && consumed == 11 && router.Dispatch(mode, updated)
        && homun->GetRows().front().level == 5 && homun->GetRows().front().spCost == 11
        && mode.m_homunSkillUpgrade.awaitingPoints && mode.m_isReqUpgradeSkillLevel
        && merc->GetRows().front().level == 4, "companion update did not acknowledge only the matching row");
    mode.m_homunSkillUpgrade.sentAt = GetTickCount() - 5000u;
    clickUpgrade();
    Require(SelectSocket(peer.peer.value, true, false, std::chrono::milliseconds(50)) == 0,
        "upgrade was sent before the authoritative points snapshot");
    std::array<u8, 71> property{0x2e, 0x02};
    property[26] = 0x04; // Active homunculus with positive HP.
    Require(TryReadPacket(property.data(), static_cast<int>(property.size()), updated, consumed)
        && consumed == 71 && router.Dispatch(mode, updated)
        && g_session.m_homunStatus.skillPoints == 0 && !mode.m_homunSkillUpgrade.skillId
        && mode.m_isReqUpgradeSkillLevel, "homunculus property did not settle only the companion request");
    listPacket(0x0235, 8000, 3, 5);
    Require(homun->GetRows().front().level == 5 && !homun->GetRows().front().upgrade,
        "refreshed homunculus list bypassed the updated skill point gate");
    listPacket(0x0235, 8000, 0);
    Require(homun->GetRows().empty() && merc->GetRows().size() == 1,
        "empty homunculus list packet did not refresh only its family");

    homun->Move(19, 26);
    merc->Move(47, 58);
    g_windowMgr.CloseCompanionWindows(true);
    g_windowMgr.CloseCompanionWindows(false);
    homun = static_cast<UICompanionSkillListWnd*>(g_windowMgr.MakeWindow(UIWindowMgr::WID_HOMUNSKILLLISTWND));
    merc = static_cast<UICompanionSkillListWnd*>(g_windowMgr.MakeWindow(UIWindowMgr::WID_MERSKILLLISTWND));
    Require(homun && merc && homun->m_x == 19 && homun->m_y == 26 && merc->m_x == 47 && merc->m_y == 58,
        "companion skill windows did not restore separate saved positions");
    Require(homun->m_w == 312 && homun->m_h == 152 && merc->m_w == 280 && merc->m_h == 120,
        "companion skill windows did not restore separate saved sizes");
    homun->Resize(280, 120);

    std::array<u8, 41> mindBlaster{0x9d, 0x02, 41, 0, 0x31, 0x20, 1};
    mindBlaster[10] = 1;
    mindBlaster[14] = 2;
    constexpr char mindBlasterWireName[] = "MER_INVINCIBLEOFF2";
    std::memcpy(mindBlaster.data() + 16, mindBlasterWireName, sizeof(mindBlasterWireName));
    PacketView mindBlasterView{};
    int mindBlasterConsumed = 0;
    Require(TryReadPacket(mindBlaster.data(), mindBlaster.size(), mindBlasterView, mindBlasterConsumed)
        && mindBlasterConsumed == mindBlaster.size() && router.Dispatch(mode, mindBlasterView),
        "Mind Blaster skill list did not frame or dispatch");
    const auto* learnedMindBlaster = g_session.GetMercSkillItemBySkillId(SKILL_INFO::kMercenaryMindBlasterSkill);
    Require(learnedMindBlaster && learnedMindBlaster->type == 1 && learnedMindBlaster->level == 1
        && learnedMindBlaster->attackRange == 2 && learnedMindBlaster->skillIdName == mindBlasterWireName
        && merc->GetRows().size() == 1 && merc->GetRows().front().id == SKILL_INFO::kMercenaryMindBlasterSkill,
        "selected Mind Blaster row did not replace the prior mercenary list");
    listPacket(0x029d, 8201, 0);
    Require(merc->GetRows().empty(), "empty 029D did not clear the active mercenary's list");

    const std::array<u8, 12> mercSkillUpdate{0x9e, 0x02, 0x09, 0x20, 2, 0, 3, 0, 4, 0, 0, 0};
    Require(router.Dispatch(mode, PacketView{0x029e, 12, mercSkillUpdate.data()})
        && g_session.GetMercSkillItems().empty(), "oversized 029E changed the active mercenary's list");
    Require(router.Dispatch(mode, PacketView{0x029e, 11, mercSkillUpdate.data()}),
        "active mercenary 029E route missing");
    const auto* updatedMercSkill = g_session.GetMercSkillItemBySkillId(8201);
    Require(updatedMercSkill && updatedMercSkill->level == 2,
        "valid 029E did not update the active mercenary's list");

    mode.RetireMercenaryContract();
    listPacket(0x029d, 8201, 1);
    Require(g_session.GetMercSkillItems().empty(), "late 029D repopulated a retired mercenary's list");
    Require(router.Dispatch(mode, PacketView{0x029e, 11, mercSkillUpdate.data()})
        && g_session.GetMercSkillItems().empty(), "late 029E repopulated a retired mercenary's list");

    g_windowMgr.CloseCompanionWindows(true);
    g_windowMgr.CloseCompanionWindows(false);
    g_session.ClearHomunSkillItems();
    g_session.ClearMercSkillItems();
    for (const auto& row : oldHomun) g_session.SetHomunSkillItem(row);
    for (const auto& row : oldMerc) g_session.SetMercSkillItem(row);
    g_session.m_homunStatus = oldHomunStatus;
    g_session.m_merStatus = oldMercStatus;
    g_session.m_merGID = oldMercGid;
    g_session.m_merTarget = oldMercTarget;
    g_session.SetHomunSkillUseLevel(8000, oldHomunUse);
    g_session.SetHomunSkillUseLevel(8001, oldHealUse);
    g_session.SetMerSkillUseLevel(8200, oldMercUse);
    SkillPacketReplayAccess::Restore(oldMode, oldModeType);
    connection->Disconnect();
}

void LocalizedSystemNoticeReplay()
{
    CGameMode mode;
    CGameModePacketRouter router;
    RegisterDefaultGameModePacketHandlers(router);
    const auto oldMerc = g_session.m_merStatus;
    const auto oldGid = g_session.m_merGID;
    const auto oldTarget = g_session.m_merTarget;
    const auto oldSkills = g_session.GetMercSkillItems();
    g_session.m_merGID = 0x12345678;
    g_session.m_merStatus.job = 6017;
    g_session.m_merStatus.alive = true;
    auto* info = g_windowMgr.MakeWindow(UIWindowMgr::WID_MERINFOWND);
    auto* skills = g_windowMgr.MakeWindow(UIWindowMgr::WID_MERSKILLLISTWND);
    Require(info && skills, "could not open mercenary windows for the system notice");
    g_windowMgr.ClearChatEvents();

    const std::array<u8, 12> stream{
        0x91, 0x02, 0xc5, 0x04,  // Red party notice
        0x91, 0x02, 0xf2, 0x04,  // Expiry
        0x91, 0x02, 0xf3, 0x04   // Death
    };
    PacketView view{};
    int consumed = 0;
    Require(!TryReadPacket(stream.data(), 3, view, consumed), "short localized notice framed");
    for (std::size_t offset = 0; offset < stream.size(); offset += 4) {
        Require(TryReadPacket(stream.data() + offset, static_cast<int>(stream.size() - offset), view, consumed)
            && consumed == 4 && router.Dispatch(mode, view), "localized notice did not frame and dispatch");
        if (offset == 0) {
            Require(g_session.m_merGID == 0x12345678 && g_session.m_merStatus.alive
                && g_windowMgr.m_merInfoWnd == info && g_windowMgr.m_merSkillListWnd == skills,
                "party notice changed the active mercenary contract or its windows");
        }
    }
    const auto& events = g_windowMgr.GetChatEvents();
    Require(g_windowMgr.m_chatWndShow && events.size() == 6, "localized notices did not show both chat routes");
    for (std::size_t i = 0; i < events.size(); i += 2) {
        const auto color = i == 0 ? 0xff0000u : 0xffffffu;
        Require(!events[i].text.empty() && events[i].text == events[i + 1].text
            && events[i].color == color && events[i + 1].color == color
            && events[i].source.route == ro::chat::NoticeRoute::Normal
            && events[i + 1].source.route == ro::chat::NoticeRoute::Command,
            "localized notice lost the source text, color, or paired routes");
    }
    Require(events[2].text != events[4].text && !g_session.m_merStatus.alive && g_session.m_merGID == 0
        && !g_windowMgr.m_merInfoWnd && !g_windowMgr.m_merSkillListWnd,
        "mercenary system notices failed to retire the contract or shared a message");
    const std::array<u8, 8> cooldown{0xe2, 7, 0x46, 7, 0xfe, 0xff, 0xff, 0xff};
    Require(!TryReadPacket(cooldown.data(), 7, view, consumed), "short value notice framed");
    auto* chat = g_windowMgr.m_chatWnd;
    Require(chat, "expected chat window before the cooldown notice");
    const auto normalCount = chat->GetSourceHistory(false).size();
    const auto commandCount = chat->GetSourceHistory(true).size();
    TestConnection bookStream;
    std::vector<u8> bookThenCooldown{0x94, 2, 0x4b, 0x1e, 0, 0, 1, 0, 0, 0};
    bookThenCooldown.insert(bookThenCooldown.end(), cooldown.begin(), cooldown.end());
    Require(bookStream.QueueBytes(bookThenCooldown)
        && ProcessGameModePacketLoop(mode, bookStream, router, 2).packetsDispatched == 2
        && bookStream.BufferedBytes() == 0, "book notice disrupted the following value notice");
    Require(events.size() == 7 && events[6].text.find("-2") != std::string::npos
        && events[6].source.route == ro::chat::NoticeRoute::NormalAndCommand
        && chat->GetSourceHistory(false).size() == normalCount + 1
        && chat->GetSourceHistory(true).size() == commandCount + 1
        && chat->GetSourceHistory(false).back().text == events[6].text
        && chat->GetSourceHistory(true).back().text == events[6].text,
        "item cooldown notice lost the signed value or chat destinations");

    constexpr u32 npcId = 0x11223344;
    mode.m_lastNaid = npcId;
    mode.m_isOnQuest = 1;
    const std::array<u8, 4> busyNotice{0x91, 0x02, 0x83, 0x07}; // Selected MSI_BUSY, 1923.
    Require(TryReadPacket(busyNotice.data(), static_cast<int>(busyNotice.size()), view, consumed)
        && consumed == 4 && router.Dispatch(mode, view), "busy notice did not frame and dispatch");
    ro::UiMessageStrings messages;
    messages.Load();
    const auto busyText = messages.Get(1923, "Finish your current activity and try again.");
    Require(events.size() == 9 && events[7].text == busyText && events[8].text == busyText
        && events[7].source.route == ro::chat::NoticeRoute::Normal
        && events[8].source.route == ro::chat::NoticeRoute::Command,
        "busy notice lost its text or chat destinations");
    Require(mode.m_isOnQuest && mode.m_lastNaid == npcId,
        "busy notice cleared an existing NPC dialogue lock");

    g_session.m_merStatus = oldMerc;
    g_session.m_merGID = oldGid;
    g_session.m_merTarget = oldTarget;
    for (const auto& entry : oldSkills) g_session.SetMercSkillItem(entry);
    g_windowMgr.ClearChatEvents();
}

bool ReplayTrySourceSkillOnActor(CGameMode& mode, CGameActor* target, bool shift, bool alt, bool control);
bool ReplayTryRequestAttackOnActor(CGameMode& mode, CGameActor* actor, bool shift, bool alt, bool control);

void LockedAttackStopProductionReplay(bool packetVer22 = false)
{
    SetCase("locked_attack_stop", "PK46.02", "PK46.02-stop-attack-0118",
        "gameplay actor click -> stop attack followed by selected action request");
    auto* connection = CRagConnection::instance();
    connection->Disconnect();
    CGameMode mode;
    CWorld world;
    mode.m_world = &world;
    CGameActor target;
    target.m_gid = 0x11223344;
    target.m_job = 1002;
    const auto savedNoCtrl = g_session.m_isNoCtrl;
    const auto savedNoShift = g_session.m_isNoShift;
    g_session.m_isNoCtrl = 0;
    g_session.m_isNoShift = 0;

    mode.m_lastLockOnMonGid = 0x55;
    Require(ReplayTryRequestAttackOnActor(mode, &target, false, false, true)
            && mode.m_lastLockOnMonGid == 0x55, "offline stop replaced the previous target");
    LoopbackPeer peer(*connection);
    const std::vector<u8> attack = packetVer22
        ? std::vector<u8>{0x90, 0x01, 0, 0, 0, 0x44, 0x33, 0x22, 0x11, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0x07}
        : std::vector<u8>{0x37, 0x04, 0x44, 0x33, 0x22, 0x11, 0x07};
    std::vector<u8> stopThenAttack{0x18, 0x01};
    stopThenAttack.insert(stopThenAttack.end(), attack.begin(), attack.end());
    const auto matchesAttack = [&](std::vector<u8> captured, bool stopped) {
        const size_t offset = stopped ? 2 : 0;
        if (packetVer22) {
            std::fill_n(captured.begin() + offset + 2, 3, 0);
            std::fill_n(captured.begin() + offset + 9, 9, 0);
        }
        return captured == (stopped ? stopThenAttack : attack);
    };
    Require(ReplayTryRequestAttackOnActor(mode, &target, false, true, true)
            && ReplayTryRequestAttackOnActor(mode, &target, true, false, true)
            && SelectSocket(peer.peer.value, true, false, std::chrono::milliseconds(30)) == 0,
        "companion modifier or ineligible attack emitted a player attack");
    Require(ReplayTryRequestAttackOnActor(mode, &target, false, false, false)
            && matchesAttack(peer.ReceiveExact(attack.size()), false), "ordinary click changed the attack frame");
    Require(ReplayTryRequestAttackOnActor(mode, &target, false, false, true)
            && matchesAttack(peer.ReceiveExact(stopThenAttack.size()), true)
            && mode.m_lastLockOnMonGid == target.m_gid, "Ctrl repeat did not stop before attacking");
    g_session.m_isNoCtrl = 1;
    Require(ReplayTryRequestAttackOnActor(mode, &target, false, false, false)
            && matchesAttack(peer.ReceiveExact(stopThenAttack.size()), true), "no-control repeat omitted the stop frame");
    world.m_isSiegeMode = true;
    Require(ReplayTryRequestAttackOnActor(mode, &target, false, false, true)
            && matchesAttack(peer.ReceiveExact(attack.size()), false), "siege click did not preserve the ordinary attack path");
    connection->Disconnect();
    mode.m_world = nullptr;
    g_session.m_isNoCtrl = savedNoCtrl;
    g_session.m_isNoShift = savedNoShift;
}
bool ReplayRequestPendingGroundSkill(CGameMode& mode, int x, int y, bool shift);
bool ReplayRequestPendingMercenaryTrap(CGameMode& mode, const CSkill& unit, bool shift);

void PendingCompanionActorSkillReplay()
{
    struct RecordingPlayer : CPlayer {
        std::vector<int> commands;
        void SendMsg(CGameObject*, int message, msgparam_t, msgparam_t, msgparam_t) override
        {
            commands.push_back(message);
        }
    } player;
    CGameMode mode;
    CWorld world;
    world.m_player = &player;
    mode.m_world = &world;
    CGameActor target;
    target.m_gid = 0x12345678;
    target.m_job = 1002;
    const auto oldHomun = g_session.m_homunStatus;
    const auto oldMerc = g_session.m_merStatus;
    const auto oldHomunTarget = g_session.m_homunTarget;
    const auto oldMercTarget = g_session.m_merTarget;
    const auto oldNoShift = g_session.m_isNoShift;
    const auto oldWeight = g_session.m_weight;
    const auto oldMaxWeight = g_session.m_maxWeight;
    g_session.m_isNoShift = 0;
    g_session.m_weight = 0;
    g_session.m_maxWeight = 1000;
    g_session.m_homunStatus.alive = true;
    g_session.m_merStatus.alive = true;
    g_session.m_homunTarget = {};
    g_session.m_merTarget = {17, 1, 2, false, false};
    auto* connection = CRagConnection::instance();
    connection->Disconnect();
    LoopbackPeer peer(*connection);

    mode.m_skillUseInfo = {8004, 1, 10, 2};
    Require(ReplayTrySourceSkillOnActor(mode, &target, false, false, false)
        && player.commands.empty(), "inactive homunculus skill fell through to the player");
    Require(ReplayTrySourceSkillOnActor(mode, &target, false, true, false)
        && !g_session.m_homunTarget.gid && !g_session.m_homunTarget.attacking
        && g_session.m_merTarget.gid == 17 && !g_session.m_merTarget.attacking,
        "pending homunculus skill changed a basic attack selection");
    mode.m_skillUseInfo = {8201, 1, 10, 2};
    Require(ReplayTrySourceSkillOnActor(mode, &target, false, true, false)
        && player.commands.empty() && !g_session.m_homunTarget.gid
        && g_session.m_merTarget.gid == 17 && !g_session.m_merTarget.attacking,
        "inactive mercenary skill fell through or changed a basic attack selection");
    target.m_isPc = 1;
    target.m_job = 0;
    mode.m_skillUseInfo = {8004, 1, 10, 2};
    Require(ReplayTrySourceSkillOnActor(mode, &target, false, false, false)
        && player.commands.empty(), "homunculus skill on a PC fell through to the player");
    Require(SelectSocket(peer.peer.value, true, false, std::chrono::milliseconds(50)) == 0,
        "inactive companion actor skills emitted player network bytes");

    target.m_isPc = 0;
    target.m_job = 1002;
    target.m_stateId = companion_ai::MOTION_STAND;
    auto* oldMode = SkillPacketReplayAccess::Current();
    const auto oldModeType = SkillPacketReplayAccess::CurrentType();
    const auto oldHomunGid = g_session.m_homunGID;
    const auto oldMercGid = g_session.m_merGID;
    const auto oldAid = g_session.m_aid;
    const auto oldHomunSkills = g_session.GetHomunSkillItems();
    const auto oldMercSkills = g_session.GetMercSkillItems();
    SkillPacketReplayAccess::SetCurrent(&mode);
    CGameActor homunculus;
    homunculus.m_gid = 0xf1000041;
    homunculus.m_stateId = companion_ai::MOTION_STAND;
    CGameActor mercenary;
    mercenary.m_gid = 0xf1000042;
    mercenary.m_stateId = companion_ai::MOTION_STAND;
    g_session.m_homunGID = homunculus.m_gid;
    g_session.m_merGID = mercenary.m_gid;
    world.RegisterActor(&target);
    for (const auto kind : {companion_ai::Kind::Homunculus, companion_ai::Kind::Mercenary}) {
        Require(g_session.ApplyCompanionActorClick(kind, target.m_gid, false)
            && g_session.ApplyCompanionGroundClick(kind, 16, 10, true, false),
            "missing companion let a manual order fall through to player input");
    }
    Require(!g_session.m_homunTarget.gid && !g_session.m_homunTarget.attacking
        && !g_session.m_homunTarget.moving && g_session.m_merTarget.gid == 17
        && !g_session.m_merTarget.attacking && !g_session.m_merTarget.moving,
        "missing companion changed selection despite having no order mailbox");
    Require(!mode.SubmitSourceChat("/hw", ""), "missing homunculus accepted the follow command");
    world.RegisterActor(&homunculus);
    world.RegisterActor(&mercenary);
    mode.m_skillUseInfo = {5, 1, 10, 2};
    Require(!ReplayTrySourceSkillOnActor(mode, &target, false, true, false)
        && player.commands.empty() && !g_session.m_homunTarget.gid
        && g_session.m_merTarget.gid == 17 && !g_session.m_merTarget.attacking
        && homunculus.m_homunMsg.command == companion_ai::NONE_CMD
        && mercenary.m_merMsg.command == companion_ai::NONE_CMD,
        "Alt with a pending player skill selected a companion attack without queuing an order");
    mode.m_skillUseInfo = {};
    for (const auto kind : {companion_ai::Kind::Homunculus, companion_ai::Kind::Mercenary}) {
        Require(g_session.ApplyCompanionActorClick(kind, target.m_gid, false),
            "visible companion did not handle its first manual order");
    }
    Require(homunculus.m_homunMsg.command == companion_ai::ATTACK_OBJECT_CMD
        && mercenary.m_merMsg.command == companion_ai::ATTACK_OBJECT_CMD,
        "first post-entry click canceled an attack that never queued");
    Require(mode.SubmitSourceChat("/hw", "") && homunculus.m_homunMsg.command == companion_ai::FOLLOW_CMD
        && !g_session.m_homunTarget.gid && !g_session.m_homunTarget.attacking
        && mercenary.m_merMsg.command == companion_ai::ATTACK_OBJECT_CMD && g_session.m_merTarget.gid == target.m_gid
        && SelectSocket(peer.peer.value, true, false, std::chrono::milliseconds(20)) == 0,
        "homunculus follow command fell through to chat or changed the mercenary order");
    homunculus.m_homunMsg.Clear();
    mercenary.m_merMsg.Clear();
    g_session.m_homunTarget = {};
    g_session.m_merTarget = {17, 1, 2, false, false};

    u32 companionTime = 100;
    const auto tickCompanion = [&](CGameActor& caster, u32 elapsed = 16) {
        companionTime += elapsed;
        companion_ai::TickOwnedCompanionActor(caster, companionTime);
    };

    const auto requireCompanionSkill = [&](CGameActor& caster, int skill, u8 skillLow, u8 skillHigh, bool reserved) {
        mode.m_skillUseInfo = {skill, 3, 1, 2};
        Require(ReplayTrySourceSkillOnActor(mode, &target, reserved, true, false) && player.commands.empty(),
            "active companion skill fell through to the player");
        const bool homunculusCast = &caster == &homunculus;
        const auto& other = homunculusCast ? mercenary : homunculus;
        const auto& otherImmediate = homunculusCast ? other.m_merMsg : other.m_homunMsg;
        const auto& otherReserved = homunculusCast ? other.m_merResMsg : other.m_homunResMsg;
        Require(!g_session.m_homunTarget.attacking && !g_session.m_merTarget.attacking
            && otherImmediate.command == companion_ai::NONE_CMD
            && otherReserved.command == companion_ai::NONE_CMD,
            "Alt with a companion skill changed basic attack selection or queued an order for the other family");
        Require(SelectSocket(peer.peer.value, true, false, std::chrono::milliseconds(30)) == 0,
            "companion skill bypassed the native controller");
        mode.m_skillUseInfo = {};
        tickCompanion(caster);
        tickCompanion(caster);
        if (reserved) tickCompanion(caster);
        Require(peer.ReceiveExact(10) == std::vector<u8>{0x38, 0x04, 3, 0, skillLow, skillHigh,
            0x78, 0x56, 0x34, 0x12}, "native companion skill emitted an unexpected target request");
        Require(SelectSocket(peer.peer.value, true, false, std::chrono::milliseconds(30)) == 0,
            "companion skill dispatch emitted an extra request");
    };
    requireCompanionSkill(homunculus, 8004, 0x44, 0x1f, true);
    mode.m_skillUseInfo = {8201, 3, 1, 2};
    Require(ReplayTrySourceSkillOnActor(mode, &target, true, false, false)
        && mercenary.m_merMsg.command == companion_ai::NONE_CMD
        && mercenary.m_merResMsg.command == companion_ai::NONE_CMD,
        "Shift bypassed the offensive mercenary monster target gate");
    player.m_gdid = target.m_gdid = 77;
    world.m_isSiegeMode = true;
    Require(ReplayTrySourceSkillOnActor(mode, &target, false, false, false)
        && mercenary.m_merMsg.command == companion_ai::NONE_CMD,
        "an allied siege monster accepted an offensive mercenary skill");
    const int oldTargetJob = target.m_job;
    const auto oldLocalGuild = g_session.m_localGuild;
    target.m_job = 1285;
    target.m_gdid = 0;
    g_session.m_localGuild.guildId = 77;
    g_session.m_localGuild.name = "Replay Guild";
    mode.m_actorNameListByGID[target.m_gid].guildName = "Replay Guild";
    Require(ReplayTrySourceSkillOnActor(mode, &target, false, false, false)
        && mercenary.m_merMsg.command == companion_ai::NONE_CMD,
        "a legacy allied guardian with only its guild name accepted an offensive mercenary skill");
    g_session.m_isNoShift = 1;
    Require(ReplayTrySourceSkillOnActor(mode, &target, true, false, false)
        && mercenary.m_merResMsg.command == companion_ai::SKILL_OBJECT_CMD
        && mercenary.m_merResMsg.targetId == target.m_gid,
        "NoShift did not override the legacy guardian gate for a reserved mercenary skill");
    mercenary.m_merResMsg.Clear();
    g_session.m_isNoShift = 0;
    mode.m_actorNameListByGID.erase(target.m_gid);
    g_session.m_localGuild = oldLocalGuild;
    target.m_job = 7;
    const auto oldTargetIsPc = target.m_isPc;
    target.m_isPc = 1;
    target.m_gdid = player.m_gdid;
    const auto checkSiegePc = [&](bool shift, bool expected) {
        Require(ReplayTrySourceSkillOnActor(mode, &target, shift, false, false),
            "mercenary siege PC skill fell through to the player route");
        const auto& command = shift ? mercenary.m_merResMsg : mercenary.m_merMsg;
        if (expected) {
            Require(command.command == companion_ai::SKILL_OBJECT_CMD && command.targetId == target.m_gid,
                "eligible siege PC did not receive the mercenary skill order");
        } else {
            Require(command.command == companion_ai::NONE_CMD,
                "same-guild siege PC accepted an offensive mercenary order without an override");
        }
        mercenary.m_merMsg.Clear();
        mercenary.m_merResMsg.Clear();
    };
    checkSiegePc(false, false);
    checkSiegePc(true, true);
    g_session.m_isNoShift = 1;
    checkSiegePc(false, true);
    g_session.m_isNoShift = 0;
    target.m_gdid = 78;
    checkSiegePc(false, true);
    target.m_job = oldTargetJob;
    target.m_isPc = oldTargetIsPc;
    world.m_isSiegeMode = false;
    player.m_gdid = target.m_gdid = 0;
    g_session.m_isNoShift = 1;
    requireCompanionSkill(mercenary, 8201, 0x09, 0x20, true);
    g_session.m_isNoShift = 0;
    requireCompanionSkill(mercenary, 8201, 0x09, 0x20, false);

    g_session.m_aid = 0x11223344;
    player.m_gid = g_session.m_aid;
    player.m_isPc = 1;
    const std::array<const char*, 3> supportNames{"MER_KYRIE", "MER_BLESSING", "MER_INCAGI"};
    CGameModePacketRouter router;
    RegisterDefaultGameModePacketHandlers(router);
    PacketView view{};
    int consumed = 0;
    std::array<u8, 24> instantMercenaryCast{
        0x3e, 0x01, 0x42, 0, 0, 0xf1, 0x78, 0x56, 0x34, 0x12, 0, 0, 0, 0, 0x0f, 0x20};
    mercenary.m_stateId = companion_ai::MOTION_STAND;
    Require(TryReadPacket(instantMercenaryCast.data(), instantMercenaryCast.size(), view, consumed)
        && consumed == instantMercenaryCast.size() && router.Dispatch(mode, view)
        && mercenary.m_stateId == companion_ai::MOTION_STAND,
        "instant mercenary cast announcement entered the casting pose without a skill result");
    std::array<u8, 41> fleetSkillList{0x35, 0x02, 41, 0, 0x4a, 0x1f, 4};
    fleetSkillList[10] = 3;
    Require(TryReadPacket(fleetSkillList.data(), fleetSkillList.size(), view, consumed)
        && consumed == fleetSkillList.size() && router.Dispatch(mode, view),
        "Fleeting Move skill list did not dispatch");
    const auto* fleet = g_session.GetHomunSkillItemBySkillId(8010);
    Require(fleet && fleet->type == 4 && fleet->level == 3, "Fleeting Move skill row was not learned");
    mode.UseSkillListRow(*fleet, 2);
    Require(homunculus.m_homunMsg.targetId == homunculus.m_gid && player.commands.empty()
        && SelectSocket(peer.peer.value, true, false, std::chrono::milliseconds(30)) == 0,
        "Fleeting Move bypassed its homunculus mailbox");
    homunculus.m_stateId = kGameActorCastingStateId;
    tickCompanion(homunculus);
    Require(SelectSocket(peer.peer.value, true, false, std::chrono::milliseconds(30)) == 0,
        "busy homunculus sent a self skill before it could act");
    homunculus.m_stateId = companion_ai::MOTION_STAND;
    tickCompanion(homunculus);
    Require(peer.ReceiveExact(10) == std::vector<u8>{0x38, 0x04, 2, 0, 0x4a, 0x1f, 0x41, 0, 0, 0xf1},
        "Fleeting Move lost its requested rank or homunculus target");

    std::array<u8, 41> parrySkillList{0x9d, 0x02, 41, 0, 0x0c, 0x20, 4};
    parrySkillList[10] = 3;
    Require(TryReadPacket(parrySkillList.data(), parrySkillList.size(), view, consumed)
        && consumed == parrySkillList.size() && router.Dispatch(mode, view), "Parry skill list did not dispatch");
    constexpr int companionShortcut = 5;
    const auto oldSlot = *g_session.GetShortcutSlotByAbsoluteIndex(companionShortcut);
    g_session.SetShortcutSlotByAbsoluteIndex(companionShortcut, 1, 8204, 0);
    g_session.m_merStatus.alive = false;
    mode.SendMsg(CGameMode::GameMsg_RequestShortcutUse, companionShortcut, 0, 0);
    Require(mercenary.m_merMsg.command == companion_ai::NONE_CMD
        && SelectSocket(peer.peer.value, true, false, std::chrono::milliseconds(30)) == 0,
        "inactive mercenary sent or queued Parry from its shortcut");
    g_session.m_merStatus.alive = true;
    Require(mode.SendMsg(CGameMode::GameMsg_RequestShortcutUse, companionShortcut, 0, 0)
        && mercenary.m_merMsg.targetId == mercenary.m_gid && player.commands.empty()
        && SelectSocket(peer.peer.value, true, false, std::chrono::milliseconds(30)) == 0,
        "Parry shortcut bypassed its mercenary mailbox");
    tickCompanion(mercenary);
    Require(peer.ReceiveExact(10) == std::vector<u8>{0x38, 0x04, 3, 0, 0x0c, 0x20, 0x42, 0, 0, 0xf1},
        "Parry shortcut lost the learned rank or mercenary target");
    g_session.SetShortcutSlotByAbsoluteIndex(companionShortcut, oldSlot.isSkill, oldSlot.id, oldSlot.count);

    std::array<u8, 4 + 37 * 5> supportList{0x9d, 0x02, 189, 0};
    for (int index = 0; index < 4; ++index) {
        auto* row = supportList.data() + 4 + 37 * index;
        row[0] = static_cast<u8>(index == 3 ? 8242 : 8238 + index);
        row[1] = 0x20;
        row[2] = 16;
        row[6] = 3;
        row[10] = 9;
    }
    auto* devotionRow = supportList.data() + 4 + 37 * 4;
    devotionRow[0] = 0x1d;
    devotionRow[1] = 0x20;
    devotionRow[2] = 16;
    devotionRow[6] = 3;
    devotionRow[10] = 9;
    Require(TryReadPacket(supportList.data(), supportList.size(), view, consumed)
        && consumed == supportList.size() && router.Dispatch(mode, view)
        && !g_session.GetMercSkillItemBySkillId(8242),
        "selected mercenary list did not frame or accepted an unusable skill");
    for (int skill = 8238; skill <= 8240; ++skill) {
        Require(std::string_view(SKILL_INFO::GetSkillIdNameBySkillId(skill)) == supportNames[skill - 8238],
            "mercenary support skill name did not match its selected ID");
        const auto* row = g_session.GetMercSkillItemBySkillId(skill);
        Require(row && row->m_isValid && row->level == 3 && row->attackRange == 9,
            "mercenary support skill was dropped from the selected skill list");
        mode.SendMsg(126, reinterpret_cast<msgparam_t>(row), 3, 0);
        Require(mode.m_skillUseInfo.id == skill && mode.m_skillUseInfo.level == 3 && mode.m_skillUseInfo.useType == 4,
            "mercenary support skill did not arm owner targeting from its skill row");
        Require(ReplayTrySourceSkillOnActor(mode, &player, false, false, false) && player.commands.empty(),
            "mercenary support skill entered the player route");
        mode.m_skillUseInfo = {};
        mercenary.m_stateId = kGameActorCastingStateId;
        tickCompanion(mercenary);
        tickCompanion(mercenary);
        Require(SelectSocket(peer.peer.value, true, false, std::chrono::milliseconds(30)) == 0,
            "busy mercenary sent a support skill before it could act");
        mercenary.m_stateId = companion_ai::MOTION_STAND;
        tickCompanion(mercenary);
        Require(peer.ReceiveExact(10) == std::vector<u8>{0x38, 0x04, 3, 0, static_cast<u8>(skill), 0x20,
            0x44, 0x33, 0x22, 0x11}, "mercenary support skill sent the wrong owner target");
    }

    const int oldHomunJob = homunculus.m_job;
    const int oldMercenaryJob = mercenary.m_job;
    homunculus.m_job = 6001;
    mercenary.m_job = 6017;
    mode.m_skillUseInfo = {8239, 3, 9, 4};
    Require(ReplayTrySourceSkillOnActor(mode, &homunculus, true, false, false)
        && mercenary.m_merResMsg.targetId == homunculus.m_gid && player.commands.empty(),
        "Shift did not reserve mercenary Blessing on the owned homunculus");
    tickCompanion(mercenary);
    tickCompanion(mercenary);
    tickCompanion(mercenary);
    Require(peer.ReceiveExact(10) == std::vector<u8>{0x38, 4, 3, 0, 0x2f, 0x20, 0x41, 0, 0, 0xf1},
        "mercenary Blessing lost the homunculus target");

    mode.m_skillUseInfo = {8240, 3, 9, 4};
    Require(ReplayTrySourceSkillOnActor(mode, &mercenary, false, false, false)
        && mercenary.m_merMsg.targetId == mercenary.m_gid,
        "mercenary could not target itself with Increase Agility");
    tickCompanion(mercenary);
    Require(peer.ReceiveExact(10) == std::vector<u8>{0x38, 4, 3, 0, 0x30, 0x20, 0x42, 0, 0, 0xf1},
        "mercenary Increase Agility lost its self target");
    homunculus.m_job = oldHomunJob;
    mercenary.m_job = oldMercenaryJob;

    const auto* devotion = g_session.GetMercSkillItemBySkillId(8221);
    Require(devotion && devotion->level == 3, "Sacrifice was missing from the mercenary list");
    mode.SendMsg(126, reinterpret_cast<msgparam_t>(devotion), 3, 0);
    target.m_isPc = 1;
    Require(ReplayTrySourceSkillOnActor(mode, &target, true, false, false)
        && mercenary.m_merResMsg.command == companion_ai::NONE_CMD,
        "mercenary Sacrifice queued on a non-owner player");
    target.m_isPc = 0;
    Require(ReplayTrySourceSkillOnActor(mode, &player, true, false, false)
        && mercenary.m_merResMsg.targetId == player.m_gid && player.commands.empty(),
        "Shift did not reserve Sacrifice on the mercenary's owner");
    tickCompanion(mercenary);
    tickCompanion(mercenary);
    tickCompanion(mercenary);
    Require(peer.ReceiveExact(10) == std::vector<u8>{0x38, 4, 3, 0, 0x1d, 0x20, 0x44, 0x33, 0x22, 0x11},
        "mercenary Sacrifice lost the owner target");

    std::array<u8, 41> trapSkillList{0x9d, 0x02, 41, 0, 0x15, 0x20, 32};
    trapSkillList[10] = 1;
    trapSkillList[14] = 2;
    Require(TryReadPacket(trapSkillList.data(), trapSkillList.size(), view, consumed)
        && consumed == trapSkillList.size() && router.Dispatch(mode, view),
        "Remove Trap skill list did not frame or dispatch");
    const auto* removeTrap = g_session.GetMercSkillItemBySkillId(8213);
    Require(removeTrap && removeTrap->level == 1 && removeTrap->attackRange == 2,
        "selected Remove Trap skill row was dropped or decoded incorrectly");
    mode.SendMsg(126, reinterpret_cast<msgparam_t>(removeTrap), 1, 0);
    Require(mode.m_skillUseInfo.id == 8213 && mode.m_skillUseInfo.useType == 5,
        "Remove Trap did not arm skill-unit targeting from its skill row");
    CSkill trap;
    trap.m_aid = 0x67452301;
    trap.m_isVisible = 1;
    Require(!ReplayRequestPendingMercenaryTrap(mode, trap, false),
        "Remove Trap accepted a local-only skill effect");
    trap.m_serverOwnedUnit = true;
    world.m_skillList.push_back(&trap);
    Require(ReplayRequestPendingMercenaryTrap(mode, trap, false) && player.commands.empty()
        && mercenary.m_merMsg.command == companion_ai::SKILL_OBJECT_CMD,
        "Remove Trap did not route to the mercenary");
    mercenary.m_stateId = kGameActorCastingStateId;
    tickCompanion(mercenary);
    Require(SelectSocket(peer.peer.value, true, false, std::chrono::milliseconds(30)) == 0,
        "busy mercenary sent Remove Trap before it could act");
    mercenary.m_stateId = companion_ai::MOTION_STAND;
    tickCompanion(mercenary);
    Require(peer.ReceiveExact(10) == std::vector<u8>{0x38, 0x04, 1, 0, 0x15, 0x20, 0x01, 0x23, 0x45, 0x67},
        "Remove Trap used the wrong wire request or skill-unit ID");
    Require(ReplayRequestPendingMercenaryTrap(mode, trap, true)
        && mercenary.m_merResMsg.command == companion_ai::SKILL_OBJECT_CMD,
        "Shift did not reserve Remove Trap");
    world.m_skillList.pop_back();
    tickCompanion(mercenary);
    tickCompanion(mercenary);
    Require(SelectSocket(peer.peer.value, true, false, std::chrono::milliseconds(30)) == 0,
        "a removed trap triggered a stale request or a movement order");

    C3dAttr attr;
    attr.m_width = attr.m_height = 20;
    attr.m_zoom = 5;
    world.m_attr = &attr;
    mercenary.m_pos.x = mercenary.m_pos.z = 0;
    mode.m_skillUseInfo = {8210, 2, 1, 1};
    Require(ReplayRequestPendingGroundSkill(mode, 11, 10, false) && player.commands.empty(),
        "active mercenary ground skill entered the player route");
    mode.m_skillUseInfo = {};
    tickCompanion(mercenary);
    std::vector<u8> groundRequest(102, 0);
    groundRequest[0] = 0x7e;
    groundRequest[5] = 2;
    groundRequest[9] = 0x12;
    groundRequest[10] = 0x20;
    groundRequest[12] = 11;
    groundRequest[20] = 10;
    Require(peer.ReceiveExact(groundRequest.size()) == groundRequest,
        "in-range ground skill emitted a move or the wrong skill request");
    Require(SelectSocket(peer.peer.value, true, false, std::chrono::milliseconds(30)) == 0,
        "mercenary ground skill emitted an extra request");

    mode.m_skillUseInfo = {8210, 2, 1, 1};
    Require(ReplayRequestPendingGroundSkill(mode, 16, 10, false) && player.commands.empty(),
        "out-of-range mercenary ground skill entered the player route");
    mode.m_skillUseInfo = {};
    tickCompanion(mercenary);
    Require(peer.ReceiveExact(9) == std::vector<u8>{0x32, 0x02, 0x42, 0x00, 0x00, 0xf1, 4, 0, 0xa0},
        "out-of-range ground skill sent an unexpected companion approach request");
    Require(SelectSocket(peer.peer.value, true, false, std::chrono::milliseconds(30)) == 0,
        "out-of-range mercenary sent a ground skill before approaching");
    mode.GetClientCoor(15, 10, mercenary.m_pos.x, mercenary.m_pos.z);
    mercenary.m_stateId = companion_ai::MOTION_MOVE;
    tickCompanion(mercenary);
    Require(SelectSocket(peer.peer.value, true, false, std::chrono::milliseconds(30)) == 0,
        "mercenary sent a ground skill from the moving edge of its cast range");
    mercenary.m_stateId = kGameActorCastingStateId;
    tickCompanion(mercenary);
    Require(SelectSocket(peer.peer.value, true, false, std::chrono::milliseconds(30)) == 0,
        "busy mercenary sent a ground skill after approaching");
    mercenary.m_stateId = companion_ai::MOTION_STAND;
    tickCompanion(mercenary);
    groundRequest[12] = 16;
    Require(peer.ReceiveExact(groundRequest.size()) == groundRequest,
        "mercenary dropped the ground skill before it could act");
    tickCompanion(mercenary);
    Require(SelectSocket(peer.peer.value, true, false, std::chrono::milliseconds(30)) == 0,
        "mercenary repeated the completed ground skill");

    // The server can silently discard a move. Simulate a short walk and a stalled actor.
    mercenary.m_speed = 400;
    mode.GetClientCoor(10, 10, mercenary.m_pos.x, mercenary.m_pos.z);
    const std::vector<u8> approachRequest{0x32, 0x02, 0x42, 0, 0, 0xf1, 4, 0, 0xa0};
    mode.m_skillUseInfo = {8210, 2, 1, 1};
    Require(ReplayRequestPendingGroundSkill(mode, 16, 10, false), "failed to arm the ground approach");
    tickCompanion(mercenary);
    Require(peer.ReceiveExact(9) == approachRequest, "ground approach did not send its initial move");
    mode.GetClientCoor(11, 10, mercenary.m_pos.x, mercenary.m_pos.z);
    tickCompanion(mercenary, 800);
    mode.m_skillUseInfo = {8210, 2, 1, 1};
    Require(ReplayRequestPendingGroundSkill(mode, 12, 10, true), "failed to reserve a ground cast");
    mode.m_skillUseInfo = {};
    tickCompanion(mercenary, 1100);
    Require(SelectSocket(peer.peer.value, true, false, std::chrono::milliseconds(30)) == 0,
        "observed progress did not defer the retry");
    tickCompanion(mercenary, 100);
    Require(peer.ReceiveExact(9) == approachRequest, "stalled ground approach did not retry once");
    tickCompanion(mercenary, 1200);
    tickCompanion(mercenary);
    tickCompanion(mercenary);
    groundRequest[12] = 12;
    Require(peer.ReceiveExact(groundRequest.size()) == groundRequest,
        "failed ground approach blocked the reserved cast");

    mode.GetClientCoor(16, 10, target.m_pos.x, target.m_pos.z);
    mode.m_skillUseInfo = {8201, 3, 1, 2};
    Require(ReplayTrySourceSkillOnActor(mode, &target, false, false, false), "failed to arm the actor approach");
    mode.m_skillUseInfo = {};
    tickCompanion(mercenary);
    Require(peer.ReceiveExact(9) == approachRequest, "actor approach did not send its initial move");
    tickCompanion(mercenary, 1200);
    Require(peer.ReceiveExact(9) == approachRequest, "stalled actor approach did not retry once");
    tickCompanion(mercenary, 1200);
    tickCompanion(mercenary);
    Require(SelectSocket(peer.peer.value, true, false, std::chrono::milliseconds(30)) == 0,
        "expired actor approach continued to emit requests");

    mode.m_skillUseInfo = {8201, 3, 1, 2};
    Require(ReplayTrySourceSkillOnActor(mode, &target, false, false, false),
        "failed to arm the actor skill at the range boundary");
    mode.m_skillUseInfo = {};
    tickCompanion(mercenary);
    Require(peer.ReceiveExact(9) == approachRequest, "actor skill did not send its approach");
    mode.GetClientCoor(15, 10, mercenary.m_pos.x, mercenary.m_pos.z);
    mercenary.m_stateId = companion_ai::MOTION_MOVE;
    tickCompanion(mercenary);
    tickCompanion(mercenary);
    Require(SelectSocket(peer.peer.value, true, false, std::chrono::milliseconds(30)) == 0,
        "mercenary sent an actor skill from the moving edge of its cast range");
    mercenary.m_stateId = companion_ai::MOTION_STAND;
    tickCompanion(mercenary);
    tickCompanion(mercenary);
    Require(peer.ReceiveExact(10) == std::vector<u8>{0x38, 0x04, 3, 0, 0x09, 0x20, 0x78, 0x56, 0x34, 0x12},
        "mercenary did not send the actor skill after settling at its cast range");
    mode.GetClientCoor(11, 10, mercenary.m_pos.x, mercenary.m_pos.z);

    companion_ai::Msg2Ai manualMove;
    manualMove.command = companion_ai::MOVE_CMD;
    manualMove.x = 16;
    manualMove.y = 10;
    g_session.m_merTarget = {};
    Require(g_session.ApplyCompanionGroundClick(companion_ai::Kind::Mercenary, 16, 10, true, false)
        && homunculus.m_homunMsg.command == companion_ai::NONE_CMD,
        "could not queue manual companion movement");
    tickCompanion(mercenary);
    Require(peer.ReceiveExact(9) == approachRequest, "manual move sent the wrong packet");
    Require(g_session.ApplyCompanionGroundClick(companion_ai::Kind::Mercenary, 16, 10, true, true)
        && homunculus.m_homunResMsg.command == companion_ai::NONE_CMD,
        "could not reserve another manual move");
    tickCompanion(mercenary, 1200);
    Require(peer.ReceiveExact(9) == approachRequest, "manual move did not retry after a stall");
    tickCompanion(mercenary, 1200);
    Require(SelectSocket(peer.peer.value, true, false, std::chrono::milliseconds(30)) == 0,
        "manual move sent a second retry");
    tickCompanion(mercenary);
    tickCompanion(mercenary);
    Require(peer.ReceiveExact(9) == approachRequest, "stalled manual movement blocked a reserved order");
    mode.GetClientCoor(15, 10, mercenary.m_pos.x, mercenary.m_pos.z);

    mode.GetClientCoor(15, 10, homunculus.m_pos.x, homunculus.m_pos.z);
    mode.GetClientCoor(15, 10, player.m_pos.x, player.m_pos.z);
    mode.GetClientCoor(16, 10, target.m_pos.x, target.m_pos.z);
    homunculus.m_job = 6001;
    mercenary.m_job = 6017;
    g_session.m_homunStatus.combat.attackSpeed = 2000;
    g_session.m_merStatus.combat.attackSpeed = 2000;
    g_session.m_homunTarget = {};
    g_session.m_merTarget = {};
    const auto clickCompanionTarget = [&](bool shift) {
        Require(g_session.ApplyCompanionActorClick(companion_ai::Kind::Homunculus, target.m_gid, shift)
            && g_session.ApplyCompanionActorClick(companion_ai::Kind::Mercenary, target.m_gid, shift),
            "companion actor order was not consumed");
    };
    g_session.ApplyCompanionActorClick(companion_ai::Kind::Homunculus, target.m_gid, false);
    tickCompanion(mercenary);
    Require(!g_session.m_merTarget.attacking
        && SelectSocket(peer.peer.value, true, false, std::chrono::milliseconds(30)) == 0,
        "homunculus actor order also started a mercenary attack");
    g_session.ApplyCompanionActorClick(companion_ai::Kind::Mercenary, target.m_gid, false);
    for (CGameActor* caster : {&homunculus, &mercenary}) {
        tickCompanion(*caster);
        tickCompanion(*caster);
        Require(peer.ReceiveExact(11) == std::vector<u8>{0x33, 0x02, static_cast<u8>(caster->m_gid),
            0, 0, 0xf1, 0x78, 0x56, 0x34, 0x12, 0}, "Alt click did not send a companion attack");
    }
    clickCompanionTarget(true);
    Require(homunculus.m_homunResMsg.command == companion_ai::ATTACK_OBJECT_CMD
        && mercenary.m_merResMsg.command == companion_ai::ATTACK_OBJECT_CMD,
        "Alt+Shift did not reserve a companion attack");
    clickCompanionTarget(false);
    Require(!g_session.m_homunTarget.attacking && !g_session.m_merTarget.attacking,
        "second Alt click did not clear both manual attacks");
    Require(homunculus.m_homunMsg.command == companion_ai::STOP_CMD
        && mercenary.m_merMsg.command == companion_ai::STOP_CMD,
        "second Alt click did not replace the attack with a stop command");
    Require(SelectSocket(peer.peer.value, true, false, std::chrono::milliseconds(30)) == 0,
        "stopping a companion attack bypassed the native controller");
    for (CGameActor* caster : {&homunculus, &mercenary}) {
        tickCompanion(*caster);
        tickCompanion(*caster);
        Require(peer.ReceiveExact(11) == std::vector<u8>{0x33, 0x02, static_cast<u8>(caster->m_gid),
            0, 0, 0xf1, 0, 0, 0, 0, 0}, "Alt click cancellation did not clear the companion's server target");
    }
    if (SelectSocket(peer.peer.value, true, false, std::chrono::milliseconds(30)) != 0) {
        throw std::runtime_error("cancelling a manual attack emitted extra opcode " + Hex(peer.ReceiveExact(2)));
    }
    clickCompanionTarget(false);
    for (CGameActor* caster : {&homunculus, &mercenary}) {
        tickCompanion(*caster);
        tickCompanion(*caster);
        Require(peer.ReceiveExact(11) == std::vector<u8>{0x33, 0x02, static_cast<u8>(caster->m_gid),
            0, 0, 0xf1, 0x78, 0x56, 0x34, 0x12, 0}, "fresh attack was delayed by the canceled attack's cooldown");
        tickCompanion(*caster);
    }
    Require(SelectSocket(peer.peer.value, true, false, std::chrono::milliseconds(30)) == 0,
        "repeated attacks bypassed the cooldown");
    clickCompanionTarget(false);
    for (CGameActor* caster : {&homunculus, &mercenary}) {
        tickCompanion(*caster);
        Require(peer.ReceiveExact(11) == std::vector<u8>{0x33, 0x02, static_cast<u8>(caster->m_gid),
            0, 0, 0xf1, 0, 0, 0, 0, 0}, "replayed attack did not stop");
    }
    g_session.m_homunStatus.combat.attackSpeed = 1;
    g_session.m_merStatus.combat.attackSpeed = 1;

    mode.GetClientCoor(20, 10, target.m_pos.x, target.m_pos.z);
    clickCompanionTarget(false);
    for (CGameActor* caster : {&homunculus, &mercenary}) {
        tickCompanion(*caster);
        Require(peer.ReceiveExact(9) == std::vector<u8>{0x32, 0x02, static_cast<u8>(caster->m_gid),
            0, 0, 0xf1, 5, 0, 0xa0}, "manual attack did not start companion pursuit");
        caster->m_stateId = companion_ai::MOTION_MOVE;
    }
    clickCompanionTarget(false);
    for (CGameActor* caster : {&homunculus, &mercenary}) {
        tickCompanion(*caster);
        Require(peer.ReceiveExact(11) == std::vector<u8>{0x33, 0x02, static_cast<u8>(caster->m_gid),
            0, 0, 0xf1, 0, 0, 0, 0, 0}, "canceling pursuit did not clear the server attack target");
        tickCompanion(*caster, 3000);
        caster->m_stateId = companion_ai::MOTION_STAND;
    }
    Require(SelectSocket(peer.peer.value, true, false, std::chrono::milliseconds(30)) == 0,
        "canceled pursuit emitted a movement retry");
    mode.GetClientCoor(16, 10, target.m_pos.x, target.m_pos.z);

    CGameActor corpse;
    corpse.m_gid = 0x12345679;
    corpse.m_job = target.m_job;
    corpse.m_stateId = companion_ai::MOTION_DEAD;
    corpse.m_pos = homunculus.m_pos;
    world.RegisterActor(&corpse);
    // These object types can use a monster sprite, but none is a wild monster.
    std::array<CGameActor, 4> monsterLookalikes;
    const std::array<u8, 4> objectTypes{6, 7, 9, 10};
    target.m_objectType = 5;
    for (size_t i = 0; i < monsterLookalikes.size(); ++i) {
        auto& actor = monsterLookalikes[i];
        actor.m_gid = corpse.m_gid + 1 + static_cast<u32>(i);
        actor.m_job = target.m_job;
        actor.m_objectType = objectTypes[i];
        actor.m_pos = homunculus.m_pos;
        world.RegisterActor(&actor);
    }
    homunculus.m_job = 6003; // Filir acquires nearby monsters without an existing attacker.
    for (int tick = 0; tick < 3; ++tick) {
        tickCompanion(homunculus);
    }
    Require(peer.ReceiveExact(11) == std::vector<u8>{0x33, 0x02, 0x41, 0, 0, 0xf1,
        0x78, 0x56, 0x34, 0x12, 0}, "aggressive homunculus selected a corpse or a monster lookalike");
    for (auto& actor : monsterLookalikes) world.UnregisterActor(&actor);

    corpse.m_targetGid = player.m_gid;
    target.m_targetGid = player.m_gid;
    for (int tick = 0; tick < 3; ++tick) {
        tickCompanion(mercenary);
    }
    Require(peer.ReceiveExact(11) == std::vector<u8>{0x33, 0x02, 0x42, 0, 0, 0xf1,
        0x78, 0x56, 0x34, 0x12, 0}, "mercenary owner defense picked a corpse over a living attacker");
    Require(SelectSocket(peer.peer.value, true, false, std::chrono::milliseconds(30)) == 0,
        "automatic companion targeting emitted an extra request");

    CGameActor companionAttacker;
    companionAttacker.m_gid = 0x1234567a;
    companionAttacker.m_job = target.m_job;
    companionAttacker.m_objectType = 5;
    world.RegisterActor(&companionAttacker);
    const int previousHomunculusJob = homunculus.m_job;
    homunculus.m_job = 6001; // Lif acquires attackers without the aggressive wild-monster fallback.
    for (auto kind : {companion_ai::Kind::Homunculus, companion_ai::Kind::Mercenary}) {
        auto& caster = kind == companion_ai::Kind::Homunculus ? homunculus : mercenary;
        companionAttacker.m_pos = caster.m_pos;
        companionAttacker.m_targetGid = caster.m_gid;
        const auto requireAttack = [&](bool ownerUnderAttack, u8 expectedTarget) {
            target.m_targetGid = ownerUnderAttack ? player.m_gid : 0;
            companion_ai::Brain brain(kind);
            for (int tick = 0; tick < 3; ++tick) {
                companionTime += 16;
                brain.Tick(caster.m_gid, companionTime);
            }
            Require(peer.ReceiveExact(11) == std::vector<u8>{0x33, 0x02, static_cast<u8>(caster.m_gid),
                0, 0, 0xf1, expectedTarget, 0x56, 0x34, 0x12, 0},
                ownerUnderAttack ? "closer self-defense target displaced the owner threat"
                                 : "companion did not fall back to its own attacker");
        };
        requireAttack(true, 0x78);
        requireAttack(false, 0x7a);
    }
    homunculus.m_job = previousHomunculusJob;
    target.m_targetGid = player.m_gid;
    world.UnregisterActor(&companionAttacker);

    const auto clickMercenaryTarget = [&] {
        Require(g_session.ApplyCompanionActorClick(companion_ai::Kind::Mercenary, target.m_gid, false),
            "mercenary actor order was not consumed");
    };
    clickMercenaryTarget();
    Require(g_session.m_merTarget.attacking, "manual mercenary attack did not select its target");
    tickCompanion(mercenary);
    mode.GetClientCoor(20, 10, target.m_pos.x, target.m_pos.z);
    const std::vector<u8> chaseRequest{0x32, 0x02, 0x42, 0, 0, 0xf1, 5, 0, 0xa0};
    tickCompanion(mercenary);
    Require(peer.ReceiveExact(9) == chaseRequest, "mercenary did not follow its attack target out of range");
    tickCompanion(mercenary, 1200);
    Require(peer.ReceiveExact(9) == chaseRequest, "stalled basic attack chase did not retry once");
    tickCompanion(mercenary, 1200);
    tickCompanion(mercenary);
    tickCompanion(mercenary);
    Require(!g_session.m_merTarget.attacking && g_session.m_merTarget.gid == 0,
        "stalled manual attack left a stale mercenary selection");
    Require(SelectSocket(peer.peer.value, true, false, std::chrono::milliseconds(30)) == 0,
        "mercenary immediately reacquired the stalled attack target");
    Require(companion_ai::Runtime::QueueCommand(companion_ai::Kind::Mercenary, manualMove, true),
        "could not reserve a move after a stalled attack chase");
    tickCompanion(mercenary);
    tickCompanion(mercenary);
    Require(peer.ReceiveExact(9) == approachRequest, "stalled attack chase blocked a reserved move");
    mode.GetClientCoor(16, 10, mercenary.m_pos.x, mercenary.m_pos.z);
    tickCompanion(mercenary);
    tickCompanion(mercenary, 1200);
    tickCompanion(mercenary);
    Require(peer.ReceiveExact(9) == chaseRequest, "mercenary did not reconsider the target after the retry interval");
    clickMercenaryTarget();
    Require(g_session.m_merTarget.attacking && mercenary.m_merMsg.command == companion_ai::ATTACK_OBJECT_CMD,
        "first click after a stalled chase cancelled instead of issuing a fresh attack");
    tickCompanion(mercenary);
    Require(peer.ReceiveExact(9) == chaseRequest, "manual attack did not retry the abandoned target");
    mode.GetClientCoor(15, 10, mercenary.m_pos.x, mercenary.m_pos.z);
    mode.GetClientCoor(16, 10, target.m_pos.x, target.m_pos.z);

    world.UnregisterActor(&corpse);
    target.m_targetGid = 0;
    homunculus.m_job = 6001;
    const auto orderFollow = [](companion_ai::Kind kind, bool reserved) {
        companion_ai::Msg2Ai order;
        order.command = companion_ai::FOLLOW_CMD;
        Require(companion_ai::Runtime::QueueCommand(kind, order, reserved),
            "could not stage companion order before lifecycle change");
    };
    const auto dispatch = [&](const auto& frame) {
        Require(TryReadPacket(frame.data(), static_cast<int>(frame.size()), view, consumed)
            && consumed == static_cast<int>(frame.size()) && router.Dispatch(mode, view),
            "companion lifecycle fixture did not frame and dispatch");
    };

    const auto dragSkill = [&](int skillId, DragSource source) {
        mode.m_dragType = static_cast<int>(DragType::ShortcutSkill);
        mode.m_dragInfo = {};
        mode.m_dragInfo.type = mode.m_dragType;
        mode.m_dragInfo.source = static_cast<int>(source);
        mode.m_dragInfo.skillId = skillId;
        mode.m_dragInfo.skillLevel = 1;
    };

    orderFollow(companion_ai::Kind::Homunculus, false);
    orderFollow(companion_ai::Kind::Homunculus, true);
    mode.m_skillUseInfo = {8004, 1, 5, 2};
    dragSkill(8004, DragSource::SkillListWindow);
    homunculus.SendMsg(nullptr, 28, 0, 0, 0);
    Require(!g_session.m_homunStatus.alive && !homunculus.m_homunAI
        && homunculus.m_homunMsg.command == companion_ai::NONE_CMD
        && homunculus.m_homunResMsg.command == companion_ai::NONE_CMD,
        "owned homunculus death retained a pending controller order");
    Require(!mode.m_skillUseInfo.id && !mode.m_skillUseInfo.useType,
        "owned homunculus death retained its pending skill cursor");
    Require(!mode.m_dragType && !mode.m_dragInfo.skillId,
        "owned homunculus death retained a drag from its closed skill list");
    const std::array<u8, 12> homunIdentity{0x30, 0x02, 0, 0, 0x41, 0, 0, 0xf1};
    homunculus.m_stateId = companion_ai::MOTION_STAND;
    dispatch(homunIdentity);
    tickCompanion(homunculus);
    orderFollow(companion_ai::Kind::Homunculus, true);
    tickCompanion(homunculus);
    Require(peer.ReceiveExact(6) == std::vector<u8>{0x34, 0x02, 0x41, 0, 0, 0xf1},
        "fresh homunculus order did not run after death and reactivation");
    orderFollow(companion_ai::Kind::Homunculus, true);
    tickCompanion(homunculus); // Follow state keeps this reserved order pending.
    orderFollow(companion_ai::Kind::Homunculus, false);
    std::array<u8, 71> resting{0x2e, 0x02};
    resting[26] = 0x06;
    mode.m_skillUseInfo = {8004, 1, 5, 2};
    dragSkill(8004, DragSource::ShortcutWindow);
    dispatch(resting);
    Require(!g_session.m_homunStatus.alive && !homunculus.m_homunAI
        && homunculus.m_homunMsg.command == companion_ai::NONE_CMD,
        "vaporize snapshot retained the homunculus controller or order");
    Require(!mode.m_skillUseInfo.id && !mode.m_skillUseInfo.useType,
        "vaporize snapshot retained the homunculus skill cursor");
    Require(mode.m_dragType == static_cast<int>(DragType::ShortcutSkill) && mode.m_dragInfo.skillId == 8004,
        "vaporize snapshot canceled a drag from the persistent shortcut window");
    companion_ai::Msg2Ai follow;
    follow.command = companion_ai::FOLLOW_CMD;
    Require(!companion_ai::Runtime::QueueCommand(companion_ai::Kind::Homunculus, follow, false),
        "inactive homunculus accepted an order before reactivation");
    dispatch(homunIdentity);
    tickCompanion(homunculus);
    tickCompanion(homunculus);
    Require(SelectSocket(peer.peer.value, true, false, std::chrono::milliseconds(30)) == 0,
        "homunculus reactivation ran a stale order");
    orderFollow(companion_ai::Kind::Homunculus, false);
    resting[26] = 0;
    mode.m_skillUseInfo = {8210, 2, 5, 1};
    dragSkill(8210, DragSource::SkillListWindow);
    dispatch(resting);
    Require(!g_session.m_homunStatus.alive && !homunculus.m_homunAI
        && homunculus.m_homunMsg.command == companion_ai::NONE_CMD,
        "homunculus deletion snapshot retained its queued order");
    Require(mode.m_skillUseInfo.id == 8210 && mode.m_skillUseInfo.useType == 1,
        "homunculus deletion canceled a mercenary skill cursor");
    Require(mode.m_dragType == static_cast<int>(DragType::ShortcutSkill) && mode.m_dragInfo.skillId == 8210,
        "homunculus deletion canceled a drag from the mercenary skill list");
    mode.m_skillUseInfo = {};

    orderFollow(companion_ai::Kind::Mercenary, false);
    orderFollow(companion_ai::Kind::Mercenary, true);
    std::array<u8, 80> mercIdentity{0x9b, 0x02, 0x42, 0, 0, 0xf1};
    auto replacementIdentity = mercIdentity;
    replacementIdentity[2] = 0x43;
    dispatch(mercIdentity);
    Require(mercenary.m_merAI && mercenary.m_merMsg.command == companion_ai::FOLLOW_CMD
        && mercenary.m_merResMsg.command == companion_ai::FOLLOW_CMD,
        "same-GID mercenary refresh discarded active controller orders");
    Require(mode.m_dragType == static_cast<int>(DragType::ShortcutSkill) && mode.m_dragInfo.skillId == 8210,
        "same-GID mercenary refresh canceled its active skill drag");
    dispatch(replacementIdentity);
    Require(!mercenary.m_merAI && mercenary.m_merMsg.command == companion_ai::NONE_CMD
        && mercenary.m_merResMsg.command == companion_ai::NONE_CMD,
        "mercenary replacement retained the previous controller or orders");
    Require(!mode.m_dragType && !mode.m_dragInfo.skillId,
        "mercenary replacement retained a drag from the previous skill list");
    dispatch(mercIdentity);
    tickCompanion(mercenary);
    tickCompanion(mercenary);
    Require(SelectSocket(peer.peer.value, true, false, std::chrono::milliseconds(30)) == 0,
        "reactivated mercenary emitted a stale request");
    orderFollow(companion_ai::Kind::Mercenary, false);
    tickCompanion(mercenary);
    const std::vector<u8> followRequest{0x34, 0x02, 0x42, 0, 0, 0xf1};
    Require(peer.ReceiveExact(6) == followRequest,
        "reactivated mercenary ignored a fresh order");
    mode.GetClientCoor(8, 10, player.m_pos.x, player.m_pos.z);
    tickCompanion(mercenary);
    tickCompanion(mercenary);
    Require(SelectSocket(peer.peer.value, true, false, std::chrono::milliseconds(30)) == 0,
        "manual follow spammed requests without observed motion");
    tickCompanion(mercenary, 1200);
    Require(peer.ReceiveExact(6) == followRequest, "manual follow did not retry after its interval");

    mercenary.m_stateId = companion_ai::MOTION_ATTACK;
    tickCompanion(mercenary);
    Require(SelectSocket(peer.peer.value, true, false, std::chrono::milliseconds(30)) == 0,
        "forced follow bypassed throttling during an attack animation");
    tickCompanion(mercenary, 1200);
    Require(peer.ReceiveExact(6) == followRequest,
        "forced follow stopped retrying when the companion was attacking instead of walking");
    mercenary.m_stateId = companion_ai::MOTION_MOVE;
    tickCompanion(mercenary, 1200);
    Require(SelectSocket(peer.peer.value, true, false, std::chrono::milliseconds(30)) == 0,
        "forced follow resent while walking toward the unchanged owner position");
    mode.GetClientCoor(8, 7, player.m_pos.x, player.m_pos.z);
    tickCompanion(mercenary);
    Require(SelectSocket(peer.peer.value, true, false, std::chrono::milliseconds(30)) == 0,
        "forced follow redirected at the three-cell owner displacement boundary");
    mode.GetClientCoor(8, 6, player.m_pos.x, player.m_pos.z);
    tickCompanion(mercenary);
    Require(peer.ReceiveExact(6) == followRequest, "forced follow did not redirect after the owner moved four cells");
    mode.GetClientCoor(8, 10, player.m_pos.x, player.m_pos.z);
    tickCompanion(mercenary);
    Require(SelectSocket(peer.peer.value, true, false, std::chrono::milliseconds(30)) == 0,
        "second forced follow redirect bypassed pacing");
    tickCompanion(mercenary, 1200);
    Require(peer.ReceiveExact(6) == followRequest, "forced follow did not remember the redirected owner position");
    mercenary.m_stateId = companion_ai::MOTION_STAND;

    world.m_player = nullptr;
    orderFollow(companion_ai::Kind::Mercenary, false); // Toggle off.
    tickCompanion(mercenary);
    orderFollow(companion_ai::Kind::Mercenary, false); // Toggle back on without an owner.
    tickCompanion(mercenary, 1200);
    tickCompanion(mercenary);
    Require(SelectSocket(peer.peer.value, true, false, std::chrono::milliseconds(30)) == 0,
        "follow emitted a request without an available owner");
    world.m_player = &player;
    tickCompanion(mercenary);
    Require(peer.ReceiveExact(6) == followRequest, "manual follow did not recover when the owner returned");
    orderFollow(companion_ai::Kind::Mercenary, false);
    tickCompanion(mercenary);
    tickCompanion(mercenary);
    Require(SelectSocket(peer.peer.value, true, false, std::chrono::milliseconds(30)) == 0,
        "automatic follow bypassed the shared interval after a toggle");
    tickCompanion(mercenary, 1200);
    Require(peer.ReceiveExact(6) == followRequest, "automatic follow did not retry after its interval");

    // Model arrival from that automatic request, then attack near the owner before it expires.
    mode.GetClientCoor(9, 10, mercenary.m_pos.x, mercenary.m_pos.z);
    mode.GetClientCoor(10, 10, target.m_pos.x, target.m_pos.z);
    companion_ai::Msg2Ai closeAttack{};
    closeAttack.command = companion_ai::ATTACK_OBJECT_CMD;
    closeAttack.targetId = target.m_gid;
    Require(companion_ai::Runtime::QueueCommand(companion_ai::Kind::Mercenary, closeAttack, false),
        "could not queue a close-range mercenary attack");
    tickCompanion(mercenary);
    tickCompanion(mercenary);
    Require(SelectSocket(peer.peer.value, true, false, std::chrono::milliseconds(200)) > 0,
        "close-range attack did not send a packet");
    Require(peer.ReceiveExact(11) == std::vector<u8>{0x33, 0x02, 0x42, 0, 0, 0xf1,
        0x78, 0x56, 0x34, 0x12, 0}, "close-range attack did not reach the server");
    orderFollow(companion_ai::Kind::Mercenary, false);
    tickCompanion(mercenary);
    Require(SelectSocket(peer.peer.value, true, false, std::chrono::milliseconds(200)) > 0,
        "fresh Follow did not send an attack interruption");
    Require(peer.ReceiveExact(6) == followRequest,
        "fresh Follow inherited automatic pacing and left the nearby companion attacking");
    tickCompanion(mercenary);
    Require(SelectSocket(peer.peer.value, true, false, std::chrono::milliseconds(30)) == 0,
        "Follow resent after interrupting the attack next to the owner");

    // Both long approaches start inside the AI's sight radius or at a picked
    // ground cell, but exceed the move sender's Manhattan distance limit.
    attr.m_width = attr.m_height = 64;
    mercenary.ResetCompanionOrders(companion_ai::Kind::Mercenary);
    mode.GetClientCoor(2, 2, mercenary.m_pos.x, mercenary.m_pos.z);
    mode.GetClientCoor(16, 16, target.m_pos.x, target.m_pos.z);
    clickMercenaryTarget();
    tickCompanion(mercenary);
    const std::vector<u8> firstWaypoint{0x32, 0x02, 0x42, 0, 0, 0xf1, 2, 0x40, 0x90};
    Require(peer.ReceiveExact(9) == firstWaypoint,
        "a diagonal target in sight did not start pursuit through a waypoint");
    mode.GetClientCoor(9, 9, mercenary.m_pos.x, mercenary.m_pos.z);
    tickCompanion(mercenary);
    Require(peer.ReceiveExact(9) == std::vector<u8>{0x32, 0x02, 0x42, 0, 0, 0xf1, 4, 1, 0},
        "pursuit did not advance when the first waypoint was reached");

    mercenary.ResetCompanionOrders(companion_ai::Kind::Mercenary);
    mode.GetClientCoor(2, 2, mercenary.m_pos.x, mercenary.m_pos.z);
    mode.m_skillUseInfo = {8210, 2, 1, 1};
    Require(ReplayRequestPendingGroundSkill(mode, 16, 16, false) && player.commands.empty(),
        "long ground skill entered the player route");
    mode.m_skillUseInfo = {};
    tickCompanion(mercenary);
    Require(peer.ReceiveExact(9) == firstWaypoint, "long ground skill skipped its first waypoint");
    mode.GetClientCoor(9, 9, mercenary.m_pos.x, mercenary.m_pos.z);
    tickCompanion(mercenary);
    Require(peer.ReceiveExact(9) == std::vector<u8>{0x32, 0x02, 0x42, 0, 0, 0xf1, 4, 1, 0},
        "ground skill approach did not advance when the first waypoint was reached");
    mode.GetClientCoor(15, 16, mercenary.m_pos.x, mercenary.m_pos.z);
    tickCompanion(mercenary);
    groundRequest[12] = groundRequest[20] = 16;
    Require(peer.ReceiveExact(groundRequest.size()) == groundRequest,
        "ground skill did not cast after advancing through a waypoint");

    mercenary.ResetCompanionOrders(companion_ai::Kind::Mercenary);
    connection->Disconnect();
    orderFollow(companion_ai::Kind::Mercenary, false);
    tickCompanion(mercenary);
    LoopbackPeer recoveredPeer(*connection);
    tickCompanion(mercenary);
    Require(recoveredPeer.ReceiveExact(6) == followRequest,
        "a failed follow send delayed retry after the socket reopened");
    tickCompanion(mercenary);
    Require(SelectSocket(recoveredPeer.peer.value, true, false, std::chrono::milliseconds(30)) == 0,
        "successful follow retry did not start the pacing interval");

    mercenary.ResetCompanionOrders(companion_ai::Kind::Mercenary);
    g_session.m_merTarget = {};
    mode.GetClientCoor(15, 16, player.m_pos.x, player.m_pos.z);
    clickMercenaryTarget();
    tickCompanion(mercenary);
    tickCompanion(mercenary);
    const std::vector<u8> mercenaryAttack{0x33, 0x02, 0x42, 0, 0, 0xf1, 0x78, 0x56, 0x34, 0x12, 0};
    Require(recoveredPeer.ReceiveExact(11) == mercenaryAttack, "attack before the stop retry did not send");
    connection->Disconnect();
    clickMercenaryTarget();
    Require(mercenary.m_merMsg.command == companion_ai::STOP_CMD, "stop retry fixture did not queue cancellation");
    tickCompanion(mercenary);
    LoopbackPeer stopRetryPeer(*connection);
    tickCompanion(mercenary);
    Require(stopRetryPeer.ReceiveExact(11) == std::vector<u8>{0x33, 0x02, 0x42, 0, 0, 0xf1, 0, 0, 0, 0, 0},
        "a failed cancellation lost the stop request before the next successful send");
    clickMercenaryTarget();
    tickCompanion(mercenary);
    tickCompanion(mercenary);
    Require(stopRetryPeer.ReceiveExact(11) == mercenaryAttack,
        "successful cancellation retry left a stale stop or attack cooldown");

    g_session.m_merStatus.combat.attackSpeed = 2000;
    mode.m_skillUseInfo = {8201, 3, 1, 2};
    Require(ReplayTrySourceSkillOnActor(mode, &target, false, true, false),
        "could not queue an offensive skill on the current attack target");
    mode.m_skillUseInfo = {};
    tickCompanion(mercenary);
    tickCompanion(mercenary);
    Require(stopRetryPeer.ReceiveExact(10) == std::vector<u8>{0x38,4,3,0,0x09,0x20,0x78,0x56,0x34,0x12}
        && g_session.m_merTarget.attacking && g_session.m_merTarget.gid == target.m_gid,
        "offensive skill on the same target lost the continuing attack selection");
    mercenary.m_stateId = kGameActorCastingStateId;
    tickCompanion(mercenary);
    Require(SelectSocket(stopRetryPeer.peer.value, true, false, std::chrono::milliseconds(30)) == 0,
        "offensive skill restarted the basic attack while the companion was casting");
    mercenary.m_stateId = companion_ai::MOTION_STAND;
    tickCompanion(mercenary);
    Require(stopRetryPeer.ReceiveExact(11) == mercenaryAttack,
        "offensive cast left the old basic attack interval active");
    tickCompanion(mercenary);
    Require(SelectSocket(stopRetryPeer.peer.value, true, false, std::chrono::milliseconds(30)) == 0,
        "resumed attack did not restore normal pacing");

    mode.m_skillUseInfo = {8238, 3, 9, 4};
    Require(ReplayTrySourceSkillOnActor(mode, &player, false, false, false),
        "could not queue a support skill while attacking");
    mode.m_skillUseInfo = {};
    tickCompanion(mercenary);
    tickCompanion(mercenary);
    Require(stopRetryPeer.ReceiveExact(10) == std::vector<u8>{0x38,4,3,0,0x2e,0x20,0x44,0x33,0x22,0x11}
        && !g_session.m_merTarget.attacking && !g_session.m_merTarget.gid,
        "support skill retained the old basic attack selection");
    clickMercenaryTarget();
    Require(mercenary.m_merMsg.command == companion_ai::ATTACK_OBJECT_CMD,
        "manual attack after a support skill queued a stop");
    tickCompanion(mercenary);
    tickCompanion(mercenary);
    Require(stopRetryPeer.ReceiveExact(11) == mercenaryAttack, "manual attack after support did not send");

    mode.m_skillUseInfo = {8210, 2, 1, 1};
    Require(ReplayRequestPendingGroundSkill(mode, 16, 16, false),
        "could not queue a ground skill while attacking");
    mode.m_skillUseInfo = {};
    tickCompanion(mercenary);
    Require(stopRetryPeer.ReceiveExact(groundRequest.size()) == groundRequest
        && !g_session.m_merTarget.attacking && !g_session.m_merTarget.gid,
        "ground skill retained the old basic attack selection");
    clickMercenaryTarget();
    Require(mercenary.m_merMsg.command == companion_ai::ATTACK_OBJECT_CMD,
        "manual attack after a ground skill queued a stop");
    tickCompanion(mercenary);
    tickCompanion(mercenary);
    Require(stopRetryPeer.ReceiveExact(11) == mercenaryAttack,
        "ground cast left the old basic attack interval active");

    Require(g_session.ApplyCompanionGroundClick(companion_ai::Kind::Mercenary, 15, 17, true, false),
        "could not queue movement while attacking");
    tickCompanion(mercenary);
    Require(stopRetryPeer.ReceiveExact(9) == std::vector<u8>{0x32,2,0x42,0,0,0xf1,3,0xc1,0x10},
        "manual movement did not emit the selected request");
    mode.GetClientCoor(15, 17, mercenary.m_pos.x, mercenary.m_pos.z);
    clickMercenaryTarget();
    tickCompanion(mercenary);
    tickCompanion(mercenary);
    Require(stopRetryPeer.ReceiveExact(11) == mercenaryAttack,
        "manual movement left the old basic attack interval active");

    mode.m_menuIdList = {41}; // Mercenary Follow.
    mode.SendMsg(26, 0, 0, 0);
    tickCompanion(mercenary);
    Require(stopRetryPeer.ReceiveExact(6) == followRequest, "Follow did not emit the selected owner request");
    clickMercenaryTarget();
    tickCompanion(mercenary);
    tickCompanion(mercenary);
    Require(stopRetryPeer.ReceiveExact(11) == mercenaryAttack,
        "Follow left the old basic attack interval active");

    dispatch(homunIdentity);
    mode.GetClientCoor(15, 16, homunculus.m_pos.x, homunculus.m_pos.z);
    Require(g_session.ApplyCompanionActorClick(companion_ai::Kind::Homunculus, target.m_gid, false),
        "could not queue the homunculus attack before opening Follow");
    tickCompanion(homunculus);
    tickCompanion(homunculus);
    const std::vector<u8> homunculusAttack{0x33,2,0x41,0,0,0xf1,0x78,0x56,0x34,0x12,0};
    Require(stopRetryPeer.ReceiveExact(11) == homunculusAttack, "homunculus did not attack before Follow");
    mode.m_menuIdList = {39, 41}; // Homunculus Follow and Mercenary Follow.
    mode.SendMsg(26, 0, 0, 0);
    Require(!g_session.m_homunTarget.attacking
        && g_session.m_merTarget.attacking && g_session.m_merTarget.gid == target.m_gid
        && mercenary.m_merMsg.command == companion_ai::NONE_CMD,
        "homunculus Follow menu changed the mercenary's active target or queued an order for it");
    tickCompanion(homunculus);
    Require(stopRetryPeer.ReceiveExact(6) == std::vector<u8>{0x34,2,0x41,0,0,0xf1},
        "homunculus Follow menu sent the wrong owner request");
    Require(g_session.ApplyCompanionActorClick(companion_ai::Kind::Homunculus, target.m_gid, false),
        "could not queue a homunculus attack after Follow");
    tickCompanion(homunculus);
    tickCompanion(homunculus);
    Require(stopRetryPeer.ReceiveExact(11) == homunculusAttack,
        "homunculus Follow left the old basic attack interval active");

    using CompanionKind = companion_ai::Kind;
    player.m_proceedType.type = 3;
    player.m_proceedTargetGid = target.m_gid;
    player.m_skillId = 28;
    player.m_skillUseLevel = 2;
    player.m_skillAttackRange = 5;
    mode.SynchronizePlayerSkillProceed(&player, false);
    for (const auto retiringKind : {CompanionKind::Homunculus, CompanionKind::Mercenary}) {
        const bool isHomunculus = retiringKind == CompanionKind::Homunculus;
        const auto otherKind = isHomunculus ? CompanionKind::Mercenary : CompanionKind::Homunculus;
        auto& retiredOrder = isHomunculus ? homunculus.m_homunResMsg : mercenary.m_merResMsg;
        auto& otherOrder = isHomunculus ? mercenary.m_merResMsg : homunculus.m_homunResMsg;
        const int retiredSkill = isHomunculus ? 8004 : 8201;
        const companion_ai::Msg2Ai reservedSkill{
            companion_ai::SKILL_OBJECT_CMD, 0, 0, 1, retiredSkill, target.m_gid};
        for (const bool replacesActor : {false, true}) {
            Require(companion_ai::Runtime::QueueCommand(retiringKind, reservedSkill, true)
                && companion_ai::Runtime::QueueCommand(otherKind, manualMove, true),
                "could not reserve both companion orders before retirement");
            mode.m_skillUseInfo = {retiredSkill, 1, 5, 2};

            if (isHomunculus) {
                if (replacesActor) {
                    auto newHomunIdentity = homunIdentity;
                    newHomunIdentity[4] = 0x44;
                    dispatch(newHomunIdentity);
                } else {
                    resting[26] = 0x06;
                    dispatch(resting);
                }
            } else if (replacesActor) {
                dispatch(replacementIdentity);
            } else {
                const std::array<u8, 4> contractEnded{0x91, 0x02, 0xf2, 0x04};
                dispatch(contractEnded);
            }

            Require(retiredOrder.command == companion_ai::NONE_CMD
                && !mode.m_skillUseInfo.id && !mode.m_skillUseInfo.useType,
                "companion retirement retained its reserved skill or armed cursor");
            Require(otherOrder.command == companion_ai::MOVE_CMD
                && otherOrder.x == manualMove.x && otherOrder.y == manualMove.y,
                "companion retirement changed the other companion's reserved move");
            Require(player.m_proceedType.type == 3 && player.m_proceedTargetGid == target.m_gid
                && mode.m_hasSkillChase && mode.m_skillChaseTargetGid == target.m_gid
                && mode.m_skillChaseSkillId == 28 && mode.m_skillChaseSkillLevel == 2,
                "companion retirement interrupted an unrelated player skill chase");

            if (isHomunculus) {
                dispatch(homunIdentity);
            } else {
                dispatch(mercIdentity);
            }
            Require(retiredOrder.command == companion_ai::NONE_CMD,
                "restoring the original companion resurrected a reserved cast");
        }
    }
    player.m_proceedType.type = 0;
    player.m_proceedTargetGid = 0;
    mode.SynchronizePlayerSkillProceed(&player, true);
    world.m_attr = nullptr;

    world.UnregisterActor(&target);
    world.UnregisterActor(&homunculus);
    world.UnregisterActor(&mercenary);
    SkillPacketReplayAccess::Restore(oldMode, oldModeType);
    g_session.m_homunGID = oldHomunGid;
    g_session.m_merGID = oldMercGid;
    g_session.m_aid = oldAid;
    g_session.ClearHomunSkillItems();
    for (const auto& row : oldHomunSkills) g_session.SetHomunSkillItem(row);
    g_session.ClearMercSkillItems();
    for (const auto& row : oldMercSkills) g_session.SetMercSkillItem(row);
    mode.m_skillUseInfo = {5, 1, 10, 2};
    Require(ReplayTrySourceSkillOnActor(mode, &target, false, false, false)
        && player.commands == std::vector<int>{41, 90},
        "ordinary player skill did not retain its existing actor dispatch");

    player.commands.clear();
    mode.m_skillUseInfo = {8210, 2, 1, 1};
    Require(ReplayRequestPendingGroundSkill(mode, 11, 10, false) && player.commands.empty(),
        "missing mercenary actor routed its ground skill through the player");
    g_session.m_merStatus.alive = false;
    mode.m_skillUseInfo = {8201, 1, 10, 2};
    Require(ReplayTrySourceSkillOnActor(mode, &target, false, false, false) && player.commands.empty(),
        "dismissed mercenary routed its armed actor skill through the player");
    Require(SelectSocket(stopRetryPeer.peer.value, true, false, std::chrono::milliseconds(30)) == 0,
        "unavailable companions emitted a skill request");

    mode.m_skillUseInfo = {5, 1, 10, 1};
    Require(ReplayRequestPendingGroundSkill(mode, 11, 10, false) && player.commands == std::vector<int>{65, 90},
        "ordinary player ground skill lost its existing dispatch");

    connection->Disconnect();
    g_session.m_homunStatus = oldHomun;
    g_session.m_merStatus = oldMerc;
    g_session.m_homunTarget = oldHomunTarget;
    g_session.m_merTarget = oldMercTarget;
    g_session.m_isNoShift = oldNoShift;
    g_session.m_weight = oldWeight;
    g_session.m_maxWeight = oldMaxWeight;
    mode.m_world = nullptr;
}

std::vector<u8> MapCellUpdateFrame(u16 x, u16 y, u16 type, std::string_view name)
{
    Require(name.size() <= 16, "map cell fixture name exceeds its wire field");
    std::vector<u8> bytes(24);
    bytes[0] = 0x92;
    bytes[1] = 0x01;
    const std::array<u16, 3> fields{x, y, type};
    for (size_t index = 0; index < fields.size(); ++index) {
        bytes[2 + index * 2] = static_cast<u8>(fields[index]);
        bytes[3 + index * 2] = static_cast<u8>(fields[index] >> 8);
    }
    std::copy(name.begin(), name.end(), bytes.begin() + 8);
    return bytes;
}

void MapCellUpdateReplay()
{
    C3dAttr attr;
    attr.m_width = 3;
    attr.m_height = 3;
    attr.m_cells.resize(9);
    attr.m_cells[4].h1 = 12.0f;
    CWorld world;
    CWorld otherWorld;
    world.m_attr = &attr;
    otherWorld.m_attr = &attr;
    CGameMode mode;
    mode.m_world = &world;
    std::memcpy(mode.m_rswName, "prontera.rsw", sizeof("prontera.rsw"));

    CGameModePacketRouter router;
    RegisterDefaultGameModePacketHandlers(router);
    const auto dispatch = [&](u16 x, u16 y, u16 type, std::string_view name) {
        auto bytes = MapCellUpdateFrame(x, y, type, name);
        bytes.push_back(0);
        PacketView packet{};
        int consumed = 0;
        Require(TryReadPacket(bytes.data(), static_cast<int>(bytes.size()), packet, consumed)
            && consumed == 24 && router.Dispatch(mode, packet), "map cell update did not frame and dispatch");
    };

    CPathFinder pathFinder;
    pathFinder.SetMap(&world);
    CPathInfo path;
    const auto findPath = [&] { return pathFinder.FindPath(10, 0, 1, 8, 8, 2, 1, 150, &path); };
    const auto usesCenter = [&] {
        return std::any_of(path.m_cells.begin(), path.m_cells.end(),
            [](const PathCell& cell) { return cell.x == 1 && cell.y == 1; });
    };
    Require(findPath() && usesCenter(), "baseline route skipped the center");

    dispatch(1, 1, 5, "PRONTERA.GAT");
    dispatch(1, 1, 5, "prontera.gat");
    Require(world.GetMapCellType(1, 1) == 5 && !world.IsMapCellWalkable(1, 1)
        && otherWorld.GetMapCellType(1, 1) == 0 && attr.m_cells[4].h1 == 12.0f,
        "Ice Wall changed the base GAT or failed to update the effective cell");
    Require(findPath() && !usesCenter(), "movement path did not detour around Ice Wall");

    dispatch(1, 1, 0, "other.gat");
    dispatch(1, 1, 0, "");
    dispatch(1, 1, 7, "prontera.gat");
    dispatch(0xffff, 1, 5, "prontera.gat");
    dispatch(3, 0, 5, "prontera.gat");
    Require(world.GetMapCellType(1, 1) == 5 && world.IsMapCellWalkable(0, 1),
        "invalid update changed a map cell");

    for (const u16 type : {0, 2, 3, 4, 6}) {
        dispatch(1, 1, type, "prontera.gat");
        Require(world.GetMapCellType(1, 1) == type && findPath() && usesCenter(),
            "walkable cell type did not restore the direct path");
    }
    dispatch(1, 1, 1, "prontera.gat");
    Require(!world.IsMapCellWalkable(1, 1) && findPath() && !usesCenter(),
        "blocked cell did not prevent direct movement");
    dispatch(1, 1, 0, "prontera.gat");
    Require(findPath() && usesCenter(), "restoration to base did not restore the direct path");
    mode.m_world = nullptr;
}

void MapTypePropertyReplay()
{
    struct RecordingPlayer : CPlayer {
        int commands = 0;
        void SendMsg(CGameObject*, int, msgparam_t, msgparam_t, msgparam_t) override { ++commands; }
    } player;
    CGameMode mode;
    CWorld world;
    world.m_player = &player;
    mode.m_world = &world;
    CGameModePacketRouter router;
    RegisterDefaultGameModePacketHandlers(router);
    const auto oldType = g_session.m_curMapType;
    const auto oldTable = g_session.m_mapTypeInfo;
    const auto oldMinEffect = g_session.m_isMinEffect;
    const auto oldMinEffectPreference = g_session.m_isMinEffectOld;
    const auto oldParty = g_session.m_partyList;
    const auto oldWeight = g_session.m_weight;
    const auto oldMaxWeight = g_session.m_maxWeight;
    const auto oldNoShift = g_session.m_isNoShift;
    g_session.m_isMinEffectOld = false;
    g_session.m_weight = 0;
    g_session.m_maxWeight = 1000;
    g_session.m_isNoShift = 0;
    g_session.m_partyList.clear();

    std::string table = "// source loader uses fifteen values per type\r\n";
    for (int row = 0; row < 30; ++row) {
        for (int column = 0; column < 15; ++column) {
            const bool enabled = (row == 5 && column == 7) || (row == 7 && column == 8)
                || (row == 9 && column == 9);
            table += enabled ? "1 " : "0 ";
            if ((row * 15 + column + 1) % 10 == 0) table += "/* physical row */\r\n";
        }
    }
    const auto oldPath = std::filesystem::current_path();
    const auto tableRoot = std::filesystem::temp_directory_path()
        / ("open-midgard-map-type-" + std::to_string(Clock::now().time_since_epoch().count()));
    const auto tablePath = tableRoot / "data" / "mapinfotable.scp";
    std::filesystem::create_directories(tablePath.parent_path());
    std::ofstream tableFile(tablePath, std::ios::binary);
    tableFile << table;
    tableFile.close();
    Require(tableFile.good(), "could not write the map type resource fixture");
    const auto oldFolderFirst = g_readFolderFirst;
    std::filesystem::current_path(tableRoot);
    g_readFolderFirst = 1;
    const bool loaded = g_session.m_mapTypeInfo.Load();
    g_readFolderFirst = oldFolderFirst;
    std::filesystem::current_path(oldPath);
    std::filesystem::remove(tablePath);
    std::filesystem::remove(tablePath.parent_path());
    std::filesystem::remove(tableRoot);
    Require(loaded, "map type resource loader did not resolve the data path");
    Require(g_session.m_mapTypeInfo.Enabled(5, ro::SourceMapTypeTable::AllyParty)
        && g_session.m_mapTypeInfo.Enabled(7, ro::SourceMapTypeTable::AllyGuild)
        && !g_session.m_mapTypeInfo.Enabled(-1, ro::SourceMapTypeTable::Siege)
        && !g_session.m_mapTypeInfo.Enabled(30, ro::SourceMapTypeTable::Siege),
        "map property table did not retain the selected columns and bounds");
    const auto dispatch = [&](u16 type, u16 opcode = 0x01d6) {
        const std::array<u8, 4> bytes{static_cast<u8>(opcode), static_cast<u8>(opcode >> 8),
            static_cast<u8>(type), static_cast<u8>(type >> 8)};
        PacketView packet{};
        int consumed = 0;
        Require(!TryReadPacket(bytes.data(), 3, packet, consumed), "short map type packet framed");
        Require(TryReadPacket(bytes.data(), 4, packet, consumed) && consumed == 4 && router.Dispatch(mode, packet),
            "map type packet did not frame and dispatch");
    };
    dispatch(5);
    Require(g_session.m_curMapType == 5 && world.m_isPKZone && !world.m_isSiegeMode,
        "PK map type did not set the source world flag");
    dispatch(8);
    Require(world.m_isPKZone && world.m_isSiegeMode && g_session.m_isMinEffect,
        "siege map type did not retain prior flags and force minimal effects");
    dispatch(11);
    Require(world.m_isSiegeMode && !g_session.m_isMinEffect,
        "map type did not restore the stored effect preference");
    world.m_isSiegeMode = 0;
    dispatch(19);
    Require(world.m_isBattleFieldMode && world.m_isPKZone, "battlefield type did not update both world flags");
    dispatch(9);
    Require(world.m_isSiegeMode && g_session.m_isMinEffect, "map table siege property was not consumed");
    dispatch(0xffff);
    Require(g_session.m_curMapType == -1 && !g_session.m_isMinEffect, "unknown signed map type lost its safe state");

    CGameActor target;
    target.m_gid = 0x12345678;
    target.m_isPc = 1;
    target.m_gdid = player.m_gdid = 17;
    mode.m_skillUseInfo = {5, 1, 10, 2};
    world.m_isPKZone = world.m_isSiegeMode = world.m_isBattleFieldMode = 0;
    dispatch(7);
    Require(!ReplayTrySourceSkillOnActor(mode, &target, false, false, false) && !player.commands,
        "guild ally map allowed an ordinary hostile skill on the same guild");
    target.m_gdid = 18;
    Require(ReplayTrySourceSkillOnActor(mode, &target, false, false, false) && player.commands == 2,
        "guild ally map did not enable the hostile skill against another guild");
    FRIEND_INFO member{};
    member.AID = target.m_gid;
    g_session.m_partyList.push_back(member);
    player.commands = 0;
    dispatch(5);
    Require(!ReplayTrySourceSkillOnActor(mode, &target, false, false, false) && !player.commands,
        "party ally map enabled a hostile skill against its party");
    g_session.m_partyList.clear();
    Require(ReplayTrySourceSkillOnActor(mode, &target, false, false, false) && player.commands == 2,
        "party ally map did not enable a hostile skill against a nonmember");

    const auto oldService = g_serviceType;
    g_serviceType = ServiceKorea;
    dispatch(2, 0x0199);
    Require(world.m_isEventPVPMode && g_session.m_mapTypeInfo.Enabled(5, ro::SourceMapTypeTable::AllyParty),
        "event PvP property did not retain the Korean map table");
    g_serviceType = ServiceTaiwan;
    dispatch(3, 0x0199);
    Require(world.m_isSiegeMode && g_session.m_isMinEffect
        && !g_session.m_mapTypeInfo.Enabled(5, ro::SourceMapTypeTable::AllyParty),
        "siege property did not force minimum effects and clear the non-Korean map table");
    g_windowMgr.ClearChatEvents();
    dispatch(4, 0x0199);
    const auto& notices = g_windowMgr.GetChatEvents();
    Require(notices.size() == 1 && !notices.front().text.empty() && notices.front().color == 0xff9b9bu
        && !g_session.m_isMinEffect && g_session.m_curMapType == 5,
        "PK notice property did not retain the map type and restore the effect preference");
    g_windowMgr.ClearChatEvents();
    g_serviceType = oldService;

    const auto updateRow = [&](u16 row, const std::string& payload) {
        const auto length = static_cast<u16>(6 + payload.size());
        std::vector<u8> bytes{0xe7, 0x02, static_cast<u8>(length), static_cast<u8>(length >> 8),
            static_cast<u8>(row), static_cast<u8>(row >> 8)};
        bytes.insert(bytes.end(), payload.begin(), payload.end());
        bytes.push_back('1');
        PacketView packet{};
        int consumed = 0;
        Require(TryReadPacket(bytes.data(), static_cast<int>(bytes.size()), packet, consumed)
            && consumed == length && router.Dispatch(mode, packet), "map row update did not frame and dispatch");
    };
    updateRow(7, "0000000010");
    Require(g_session.m_mapTypeInfo.Enabled(7, ro::SourceMapTypeTable::AllyParty)
        && g_session.m_mapTypeInfo.Enabled(7, ro::SourceMapTypeTable::AllyGuild)
        && !g_session.m_mapTypeInfo.Enabled(7, ro::SourceMapTypeTable::Siege)
        && g_session.m_curMapType == 5, "map update lost decimal suffixes or read the next frame");
    updateRow(28, std::string(24, '0') + "1");
    Require(g_session.m_mapTypeInfo.Enabled(29, ro::SourceMapTypeTable::Siege),
        "map update did not advance across the source table stride");
    updateRow(29, std::string(16, '0'));
    updateRow(0xffff, "0");
    Require(g_session.m_mapTypeInfo.Enabled(29, ro::SourceMapTypeTable::Siege)
        && g_session.m_mapTypeInfo.Enabled(7, ro::SourceMapTypeTable::AllyGuild),
        "out-of-range map update changed existing properties");
    world.m_isSiegeMode = 0;
    dispatch(29);
    Require(world.m_isSiegeMode && g_session.m_isMinEffect,
        "map type dispatch did not use the row update");

    g_session.m_curMapType = oldType;
    g_session.m_mapTypeInfo = oldTable;
    g_session.m_isMinEffect = oldMinEffect;
    g_session.m_isMinEffectOld = oldMinEffectPreference;
    g_session.m_partyList = oldParty;
    g_session.m_weight = oldWeight;
    g_session.m_maxWeight = oldMaxWeight;
    g_session.m_isNoShift = oldNoShift;
    mode.m_world = nullptr;
}

void CompanionTargetReplay()
{
    using companion_ai::Kind;
    auto& session = g_session;
    const auto savedHomun = session.m_homunStatus;
    const auto savedMerc = session.m_merStatus;
    const auto savedHomunGid = session.m_homunGID;
    const auto savedMercGid = session.m_merGID;
    const auto savedHomunTarget = session.m_homunTarget;
    const auto savedMercTarget = session.m_merTarget;
    auto* savedMode = SkillPacketReplayAccess::Current();
    const int savedModeType = SkillPacketReplayAccess::CurrentType();
    CGameMode mode;
    CWorld world;
    CGameActor homunculus;
    CGameActor mercenary;
    mode.m_world = &world;
    SkillPacketReplayAccess::SetCurrent(&mode);
    session.m_homunGID = homunculus.m_gid = 0xf1000041;
    session.m_merGID = mercenary.m_gid = 0xf1000042;
    world.RegisterActor(&homunculus);
    world.RegisterActor(&mercenary);
    session.m_homunStatus.alive = false;
    session.m_merStatus.alive = false;
    session.m_homunTarget = {};
    session.m_merTarget = {};
    Require(!session.ApplyCompanionGroundClick(Kind::Mercenary, 5, 8, true, false),
        "Alt ground click without a companion was consumed");
    session.m_merStatus.alive = true;
    Require(session.ApplyCompanionActorClick(Kind::Mercenary, 17, false)
        && mercenary.m_merMsg.command == companion_ai::ATTACK_OBJECT_CMD,
        "mercenary actor click did not queue an attack");
    Require(!session.ApplyCompanionGroundClick(Kind::Homunculus, 5, 8, true, false)
        && session.m_merTarget.gid == 17, "homunculus ground click fell back to the mercenary");
    Require(session.ApplyCompanionGroundClick(Kind::Mercenary, 5, 8, true, false)
        && session.m_merTarget.moving && !session.m_merTarget.attacking
        && session.m_merTarget.gid == 0 && session.m_merTarget.cellX == 5 && session.m_merTarget.cellY == 8
        && mercenary.m_merMsg.command == companion_ai::MOVE_CMD,
        "mercenary Alt ground click did not replace its target with a cell");
    session.m_homunStatus.alive = true;
    Require(session.ApplyCompanionActorClick(Kind::Homunculus, 18, false)
        && session.ApplyCompanionGroundClick(Kind::Homunculus, 9, 11, true, true)
        && homunculus.m_homunResMsg.command == companion_ai::MOVE_CMD
        && homunculus.m_homunResMsg.x == 9 && homunculus.m_homunResMsg.y == 11
        && session.m_homunTarget.gid == 18 && session.m_homunTarget.attacking,
        "first reserved ground click after an attack did not queue movement without replacing the target");
    Require(session.ApplyCompanionGroundClick(Kind::Homunculus, 9, 11, true, false)
        && session.m_homunTarget.moving && session.m_homunTarget.cellX == 9 && session.m_homunTarget.cellY == 11
        && session.m_merTarget.moving && session.m_merTarget.cellX == 5 && session.m_merTarget.cellY == 8,
        "homunculus ground click changed the mercenary target");
    Require(session.ApplyCompanionGroundClick(Kind::Mercenary, 4, 7, true, false)
        && session.m_merTarget.cellX == 4 && session.m_homunTarget.cellX == 9,
        "mercenary ground click did not stay with the mercenary while both were active");
    Require(!session.ApplyCompanionGroundClick(Kind::Mercenary, 1, 1, false, false)
        && !session.m_merTarget.moving && session.m_homunTarget.moving,
        "ordinary left ground click reset the homunculus target");
    Require(!session.ApplyCompanionGroundClick(Kind::Homunculus, 1, 1, false, false)
        && !session.m_homunTarget.moving && !session.m_merTarget.moving
        && !session.m_homunTarget.cellX && !session.m_merTarget.cellX,
        "ordinary ground click did not reset companion targets and continue");

    session.ApplyCompanionActorClick(Kind::Homunculus, 23, false);
    Require(!session.m_merTarget.gid && !session.m_merTarget.attacking,
        "homunculus actor click selected an attack for the mercenary");
    session.ApplyCompanionActorClick(Kind::Mercenary, 23, false);
    Require(session.m_homunTarget.gid == 23 && session.m_merTarget.gid == 23
        && session.m_homunTarget.attacking && session.m_merTarget.attacking,
        "each companion did not acquire its own attack target");
    session.ApplyCompanionActorClick(Kind::Homunculus, 23, false);
    Require(session.m_merTarget.attacking, "homunculus cancellation stopped the mercenary");
    session.ApplyCompanionActorClick(Kind::Mercenary, 23, false);
    Require(!session.m_homunTarget.attacking && !session.m_merTarget.attacking
        && session.m_homunTarget.gid == 23 && session.m_merTarget.gid == 23,
        "same-actor click did not toggle attack while keeping selection");
    session.ApplyCompanionActorClick(Kind::Homunculus, 24, true);
    Require(homunculus.m_homunResMsg.command == companion_ai::ATTACK_OBJECT_CMD
        && homunculus.m_homunResMsg.targetId == 24 && session.m_homunTarget.gid == 23
        && session.m_merTarget.gid == 23 && !session.m_merTarget.attacking,
        "reserved Alt+Shift actor click replaced the current target");
    session.m_merStatus.alive = false;
    Require(!session.ApplyCompanionActorClick(Kind::Mercenary, 25, false)
        && session.m_homunTarget.gid == 23, "dismissed mercenary click fell back to the homunculus");
    session.ApplyCompanionActorClick(Kind::Homunculus, 25, false);
    Require(session.m_homunTarget.gid == 25 && session.m_merTarget.gid == 23,
        "actor click selected a target for a dismissed mercenary");
    session.ClearDefeatedCompanionTarget(25);
    Require(!session.m_homunTarget.gid
        && !session.m_homunTarget.attacking && session.m_merTarget.gid == 23,
        "actor death cleared an unrelated companion target");
    session.m_homunStatus = savedHomun;
    session.m_merStatus = savedMerc;
    session.m_homunGID = savedHomunGid;
    session.m_merGID = savedMercGid;
    session.m_homunTarget = savedHomunTarget;
    session.m_merTarget = savedMercTarget;
    world.UnregisterActor(&homunculus);
    world.UnregisterActor(&mercenary);
    mode.m_world = nullptr;
    SkillPacketReplayAccess::Restore(savedMode, savedModeType);
}

void CompanionSummonReplay()
{
    SetCase("companion_summon_requests", "PK28.03", "PK28-selected-companion-summon",
        "skill list or shortcut -> game-mode request -> selected map sender");
    const auto& profile = ro::net::GetActiveMapGameplaySendProfile();
    Require(profile.useSkillToId == 0x0438 && profile.useItem == 0x0439,
        "companion summon replay requires the selected map send profile");

    constexpr int callSkillId = 243;
    constexpr u16 scrollIndex = 100;
    constexpr int shortcutIndex = 5;
    const auto oldSkills = g_session.GetSkillItems();
    const auto oldSlot = *g_session.GetShortcutSlotByAbsoluteIndex(shortcutIndex);
    const auto oldAid = g_session.m_aid;
    const auto homunculusGid = g_session.m_homunGID;
    const auto mercenaryGid = g_session.m_merGID;
    auto* oldMode = SkillPacketReplayAccess::Current();
    const auto oldModeType = SkillPacketReplayAccess::CurrentType();

    CGameMode mode;
    CPlayer player;
    CWorld world;
    world.m_player = &player;
    mode.m_world = &world;
    SkillPacketReplayAccess::SetCurrent(&mode);
    g_session.m_aid = 0x11223344;
    PLAYER_SKILL_INFO skill{};
    skill.m_isValid = 1;
    skill.SKID = callSkillId;
    skill.type = 4; // Selected self-target skill.
    skill.level = 1;
    skill.spcost = 10;
    g_session.SetSkillItem(skill);
    g_session.SetShortcutSlotByAbsoluteIndex(shortcutIndex, 1, callSkillId, 1);

    auto* connection = CRagConnection::instance();
    connection->Disconnect();
    LoopbackPeer peer(*connection);
    const std::vector<u8> call{0x38, 0x04, 1, 0, 0xf3, 0, 0x44, 0x33, 0x22, 0x11};
    Require(ArmPendingSkillUseFromSkillList(callSkillId) && peer.ReceiveExact(10) == call,
        "Call Homunculus from the skill list did not send a self-target skill request");
    Require(mode.SendMsg(CGameMode::GameMsg_RequestShortcutUse, shortcutIndex, 0, 0)
        && peer.ReceiveExact(10) == call, "Call Homunculus from a shortcut differed from skill-list use");

    Require(!g_session.GetInventoryItemByIndex(scrollIndex), "mercenary scroll fixture index was already occupied");
    ITEM_INFO scroll{};
    scroll.SetItemId(12153);
    scroll.m_itemIndex = scrollIndex;
    scroll.m_num = 1;
    g_session.SetInventoryItem(scroll);
    g_session.SetShortcutSlotByAbsoluteIndex(shortcutIndex, 0, 12153, 1);
    Require(mode.SendMsg(CGameMode::GameMsg_RequestShortcutUse, shortcutIndex, 0, 0)
        && peer.ReceiveExact(8) == std::vector<u8>{0x39, 0x04, 0x64, 0x00, 0x44, 0x33, 0x22, 0x11},
        "mercenary scroll did not send the selected inventory use request");
    Require(g_session.m_homunGID == homunculusGid && g_session.m_merGID == mercenaryGid,
        "companion request changed ownership before a server packet");

    connection->Disconnect();
    g_session.RemoveInventoryItem(scrollIndex, scroll.m_num);
    g_session.SetShortcutSlotByAbsoluteIndex(shortcutIndex, oldSlot.isSkill, oldSlot.id, oldSlot.count);
    g_session.ClearSkillItems();
    for (const auto& previous : oldSkills) g_session.SetSkillItem(previous);
    g_session.m_aid = oldAid;
    SkillPacketReplayAccess::Restore(oldMode, oldModeType);
    mode.m_world = nullptr;
}

void GuildMemberLoginNoticeReplay(){
    SetCase("guild_member_login_notice_01f2","PK06.GUILD-MEMBER-LOGIN","PK06-01f2-selected-source-literal","ProcessGameModePacketLoop -> CRagConnection::RecvPacket -> production router -> ReadWindowPacket");
    Require(ro::net::GetPacketSize(0x01f2)==20,"selected 0x01F2 receive size is not 20 bytes");
    Require(ro::net::GetPacketSize(0x016d)==14,"legacy 0x016D receive size changed");
    const auto previousState=g_session.m_guildWindow;
    const int previousLoginOut = g_session.m_isLogInOut;
    g_session.m_isLogInOut = 1;
    g_session.m_guildWindow={};
    ro::guild::Member target;target.account=0x11223344;target.character=0x55667788;target.online=false;
    ro::guild::Member other;other.account=0x01020304;other.character=0x05060708;other.online=true;
    g_session.m_guildWindow.members={target,other};g_session.m_guildWindow.online=1;
    const std::vector<u8> online{0xf2,0x01,0x44,0x33,0x22,0x11,0x88,0x77,0x66,0x55,0x01,0x00,0x00,0x00,0x01,0x00,0x34,0x12,0x78,0x56};
    auto malformedState=g_session.m_guildWindow;
    auto shortFrame=online;shortFrame.pop_back();
    Require(!ro::guild::ReadWindowPacket(malformedState,0x01f2,shortFrame.data(),shortFrame.size()),"short 0x01F2 frame was accepted");
    auto invalidStatus=online;invalidStatus[10]=2;
    Require(!ro::guild::ReadWindowPacket(malformedState,0x01f2,invalidStatus.data(),invalidStatus.size()),"undocumented 0x01F2 status value was accepted");
    Require(!malformedState.members[0].online&&malformedState.members[0].gender==0&&malformedState.online==1,"rejected 0x01F2 input partially mutated member state");

    TestConnection connection;LoopbackPeer peer(connection);peer.Send(online);
    CGameMode mode;auto& router=GetProductionGameModePacketRouter();router.Clear();RegisterDefaultGameModePacketHandlers(router);
    mode.m_actorNameListByGID[target.character].name = "Guild%sMate";
    WaitKernelPending(connection, static_cast<int>(online.size()));
    const auto loginResult=ProcessGameModePacketLoop(mode,connection,router,4);
    Require(loginResult.packetsProcessed==1&&loginResult.packetsDispatched==1,"production router did not dispatch the 0x01F2 notice");
    const auto& onlineMember=g_session.m_guildWindow.members[0];
    Require(onlineMember.online&&onlineMember.gender==1&&onlineMember.hairStyle==0x1234&&onlineMember.hairColor==0x5678&&g_session.m_guildWindow.online==2,"0x01F2 online state or appearance fields decoded incorrectly");
    Require(mode.m_lastChat == "Guildsman Guild%sMate has connected.",
        "0x01F2 online notice did not display the cached name literally");
    std::cout<<"{\"case_id\":\"guild_member_login_notice_01f2_online\",\"contract_id\":\"PK06.GUILD-MEMBER-LOGIN\",\"fixture_id\":\"PK06-01f2-selected-source-literal\",\"production_entry\":\"ProcessGameModePacketLoop -> CRagConnection::RecvPacket -> production router -> ReadWindowPacket\",\"input_frame_hex\":\""<<Hex(online)<<"\",\"packet_size\":20,\"member_online\":true,\"gender\":1,\"hair_style\":4660,\"hair_color\":22136,\"online_count\":2,\"outcome\":\"PASS\"}\n";

    const std::vector<u8> mapPosition{0xeb,0x01,0x44,0x33,0x22,0x11,0x05,0x00,0x06,0x00};
    peer.Send(mapPosition);const auto positionResult=ProcessGameModePacketLoop(mode,connection,router,4);
    Require(positionResult.packetsProcessed==1&&positionResult.packetsDispatched==1&&mode.m_guildPosList.count(0x11223344)==1,"production 0x01EB did not add the guild map-position marker");
    auto removePosition = mapPosition;
    std::fill(removePosition.begin() + 6, removePosition.end(), 0xff);
    auto otherPosition = mapPosition;
    otherPosition[2] = 0x45;
    std::vector<u8> mapTransition = otherPosition;
    mapTransition.insert(mapTransition.end(), removePosition.begin(), removePosition.end());
    peer.Send(mapTransition);
    WaitKernelPending(connection, static_cast<int>(mapTransition.size()));
    Require(ProcessGameModePacketLoop(mode, connection, router, 2).packetsDispatched == 2
        && !mode.m_guildPosList.count(0x11223344) && mode.m_guildPosList.count(0x11223345),
        "selected guild marker removal affected the wrong member");
    peer.Send(mapPosition);
    WaitKernelPending(connection, static_cast<int>(mapPosition.size()));
    Require(ProcessGameModePacketLoop(mode, connection, router, 1).packetsDispatched == 1
        && mode.m_guildPosList.count(0x11223344), "guild position update did not restore the marker");
    const std::vector<u8> offline{0xf2,0x01,0x44,0x33,0x22,0x11,0x88,0x77,0x66,0x55,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00};
    peer.Send(offline);
    WaitKernelPending(connection, static_cast<int>(offline.size()));
    const auto logoutResult=ProcessGameModePacketLoop(mode,connection,router,4);
    const auto& offlineMember=g_session.m_guildWindow.members[0];
    Require(logoutResult.packetsProcessed==1&&logoutResult.packetsDispatched==1,"production router did not dispatch the offline 0x01F2 notice");
    Require(!offlineMember.online&&offlineMember.gender==0&&offlineMember.hairStyle==0&&offlineMember.hairColor==0&&g_session.m_guildWindow.online==1&&mode.m_guildPosList.count(0x11223344)==0,"0x01F2 offline branch or guild map-position cleanup decoded incorrectly");
    Require(g_session.m_guildWindow.members.size()==2&&g_session.m_guildWindow.members[1].online,"0x01F2 update changed an unrelated member or inserted a phantom member");
    Require(mode.m_lastChat == "Guildsman Guild%sMate has disconnected.",
        "0x01F2 offline notice did not display the cached name");
    QVariantMap offlineRow;PopulateGuildMemberPresenceData(offlineRow,offlineMember);
    Require(!offlineRow.value("online").toBool()&&offlineRow.value("gender").toUInt()==0&&offlineRow.value("hairStyle").toUInt()==0&&offlineRow.value("hairColor").toUInt()==0,"offline member state did not propagate into the production Qt row model");
    std::cout<<"{\"case_id\":\"guild_member_login_notice_01f2_offline\",\"contract_id\":\"PK06.GUILD-MEMBER-LOGIN\",\"fixture_id\":\"PK06-01f2-selected-source-literal\",\"input_frame_hex\":\""<<Hex(offline)<<"\",\"member_online\":false,\"appearance_zeroed\":true,\"online_count\":1,\"other_member_unchanged\":true,\"map_position_removed\":true,\"qt_member_row_updated\":true,\"outcome\":\"PASS\"}\n";
    const auto send = [&](const std::vector<u8>& frame) {
        peer.Send(frame);
        WaitKernelPending(connection, static_cast<int>(frame.size()));
        Require(ProcessGameModePacketLoop(mode, connection, router, 1).packetsDispatched == 1,
            "0x01F2 option fixture did not dispatch");
    };
    const std::string lastNotice = mode.m_lastChat;
    g_session.m_isLogInOut = 0;
    send(online);
    Require(onlineMember.online && mode.m_lastChat == lastNotice,
        "disabled /loginout must suppress the notice while updating guild presence");
    g_session.m_isLogInOut = 1;
    mode.m_actorNameListByGID.clear();
    send(offline);
    Require(!offlineMember.online && mode.m_lastChat == lastNotice,
        "an unresolved name must not produce an anonymous notice");

    g_session.m_isLogInOut = previousLoginOut;
    g_session.m_guildWindow=previousState;router.Clear();RegisterDefaultGameModePacketHandlers(router);
}

void GuildJoinPresenceReplay()
{
    SetCase("guild_presence_snapshot_016d", "PK12.GUILD-PRESENCE-SNAPSHOT",
        "PK45.03-016d-compatibility-batch",
        "ProcessGameModePacketLoop -> HandleGuildMemberPresence");
    const auto previousState = g_session.m_guildWindow;
    const int previousLoginOut = g_session.m_isLogInOut;
    g_session.m_isLogInOut = 1;

    ro::guild::Member arriving;
    arriving.account = 1;
    arriving.character = 11;
    arriving.gender = 1;
    arriving.hairStyle = 20;
    arriving.hairColor = 21;
    ro::guild::Member leaving;
    leaving.account = 2;
    leaving.character = 22;
    leaving.online = true;
    g_session.m_guildWindow = {};
    auto& guild = g_session.m_guildWindow;
    guild.members = {arriving, leaving};
    guild.online = 1;
    const auto online = Unhex("6d01010000000b00000001000000");
    const auto offline = Unhex("6d01020000001600000000000000");
    const auto wrongCharacter = Unhex("6d01020000001700000001000000");
    const auto invalidStatus = Unhex("6d01020000001600000002000000");

    TestConnection connection;
    LoopbackPeer peer(connection);
    CGameMode mode;
    mode.m_guildPosList[1] = {2, 3, 0};
    mode.m_guildPosList[2] = {3, 4, 0};
    auto& router = GetProductionGameModePacketRouter();
    router.Clear();
    RegisterDefaultGameModePacketHandlers(router);
    const auto send = [&](const std::vector<u8>& bytes, int frames) {
        peer.Send(bytes);
        WaitKernelPending(connection, static_cast<int>(bytes.size()));
        const auto result = ProcessGameModePacketLoop(mode, connection, router, frames);
        Require(result.packetsDispatched == frames && connection.BufferedBytes() == 0,
            "0x016D batch did not dispatch each fixed-length record");
    };
    auto batch = online;
    batch.insert(batch.end(), offline.begin(), offline.end());
    batch.insert(batch.end(), wrongCharacter.begin(), wrongCharacter.end());
    batch.insert(batch.end(), invalidStatus.begin(), invalidStatus.end());
    send(batch, 4);
    Require(guild.members.size() == 2 && guild.members[0].online && !guild.members[1].online
            && guild.online == 1 && guild.members[0].gender == 1
            && guild.members[0].hairStyle == 20 && guild.members[0].hairColor == 21,
        "0x016D must update only matching presence and preserve appearance");
    Require(mode.m_guildPosList.count(1) == 1 && mode.m_guildPosList.count(2) == 0
            && mode.m_lastChat.empty(),
        "0x016D initial batch must clear the offline marker without anonymous chat");

    mode.m_actorNameListByGID[arriving.character].name = "GuildMate";
    send(Unhex("6d01010000000b00000000000000"), 1);
    Require(guild.online == 0 && mode.m_lastChat == "Guildsman GuildMate has disconnected.",
        "0x016D with known identity must show the legacy presence notice");

    g_session.m_isLogInOut = previousLoginOut;
    g_session.m_guildWindow = previousState;
}

void PetStatusReplay(){
    SetCase("pet_status_state_decode","PK07.PET-STATUS","PK07-01a2-selected-20080910-fields","ProcessGameModePacketLoop -> CRagConnection::RecvPacket -> production router -> ro::pet::ReadStatus");
    Require(ro::net::GetActivePacketProfile().id==ro::net::PacketVersionId::PacketVer23,"pet status 35-byte fixture must run under selected profile 23");
    Require(ro::net::GetPacketSize(0x01a2)==35,"active pet status framing changed from selected 35-byte profile");
    const auto previousStatus=g_session.m_petStatus;
    g_session.m_petStatus={};
    const std::vector<u8> frame{0xa2,0x01,'P',0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,10,0,20,0,30,0,0x34,0x12};
    auto rejected=g_session.m_petStatus;
    auto shortFrame=frame;shortFrame.pop_back();
    Require(!ro::pet::ReadStatus(rejected,shortFrame.data(),shortFrame.size()),"short pet status frame was accepted");
    auto wrongOpcode=frame;wrongOpcode[0]=0xa3;
    Require(!ro::pet::ReadStatus(rejected,wrongOpcode.data(),wrongOpcode.size()),"wrong pet status opcode was accepted");
    Require(!rejected.valid&&rejected.name.empty()&&rejected.level==0,"rejected pet status input partially mutated state");
    TestConnection connection;LoopbackPeer peer(connection);peer.Send(frame);
    CGameMode mode;auto& router=GetProductionGameModePacketRouter();router.Clear();RegisterDefaultGameModePacketHandlers(router);
    const auto result=ProcessGameModePacketLoop(mode,connection,router,4);
    const auto& status=g_session.m_petStatus;
    Require(result.packetsProcessed==1&&result.packetsDispatched==1,"production router did not dispatch pet status");
    Require(status.valid&&status.name=="P"&&status.modified==0&&status.level==10&&status.fullness==20&&status.relationship==30&&status.accessoryItemId==0x1234,"pet status fields were not decoded from selected 35-byte layout");
    auto preserved=status;
    Require(!ro::pet::ReadStatus(preserved,shortFrame.data(),shortFrame.size()),"short frame replaced an existing pet status snapshot");
    Require(!ro::pet::ReadStatus(preserved,wrongOpcode.data(),wrongOpcode.size()),"wrong opcode replaced an existing pet status snapshot");
    Require(preserved.valid&&preserved.name=="P"&&preserved.level==10&&preserved.accessoryItemId==0x1234,"rejected pet status input mutated an existing snapshot");
    auto signedFixture=frame;signedFixture[26]=0xff;signedFixture[27]=0x00;signedFixture[28]=0x80;signedFixture[29]=0xff;signedFixture[30]=0xff;
    ro::pet::Status signedStatus;Require(ro::pet::ReadStatus(signedStatus,signedFixture.data(),signedFixture.size()),"source-width signed pet fields were rejected");
    Require(signedStatus.modified==255&&signedStatus.level==-32768&&signedStatus.fullness==-1,"source pet flag/word extensions differ");
    auto laterFrame=frame;
    laterFrame.insert(laterFrame.end(),{0xea,3});
    Require(router.Dispatch(mode,{0x01a2,37,laterFrame.data()}) && status.job==-1,
        "selected property receiver accepted a later-profile job field");

    auto* oldMode = SkillPacketReplayAccess::Current();
    const auto oldModeType = SkillPacketReplayAccess::CurrentType();
    SkillPacketReplayAccess::SetCurrent(&mode);
    g_session.m_petStatus.job = 1002;
    g_session.m_petStatus.actorId = 0x11223344;
    auto* window = static_cast<UIPetInfoWnd*>(g_windowMgr.MakeWindow(UIWindowMgr::WID_PETINFOWND));
    Require(window, "pet rename replay could not open the status window");
    window->Move(220, 110);
    auto* edit = window->GetNameEdit();
    const auto* rename = window->GetButtons()[1];
    const auto controlsVisible = [&] { return edit->m_x == window->m_x + 135 && rename->m_x == window->m_x + 230; };
    const auto dispatchProperty = [&](const std::vector<u8>& property) {
        peer.Send(property);
        WaitKernelPending(connection, static_cast<int>(property.size()));
        Require(ProcessGameModePacketLoop(mode, connection, router, 1).packetsDispatched == 1,
            "pet rename property did not dispatch through the production router");
    };
    edit->SetText("Proposed");
    dispatchProperty(frame);
    Require(controlsVisible() && window->GetEditDisplayText() == "Proposed",
        "unchanged pet name snapshot overwrote an edit in progress");
    auto* live = CRagConnection::instance();
    live->Disconnect();
    window->RequestRename();
    Require(g_windowMgr.m_roomMessageBox, "pet rename did not open confirmation");
    g_windowMgr.m_roomMessageBox->Dismiss(true);
    Require(status.name == "P" && controlsVisible() && window->GetEditDisplayText() == "Proposed",
        "failed pet rename send consumed the editor");
    {
        LoopbackPeer requestPeer(*live);
        window->RequestRename();
        Require(g_windowMgr.m_roomMessageBox, "retry did not reopen the pet rename confirmation");
        g_windowMgr.m_roomMessageBox->Dismiss(true);
        std::vector<u8> request{0xa5,1,'P','r','o','p','o','s','e','d'};
        request.resize(26);
        Require(requestPeer.ReceiveExact(26) == request && status.modified && !controlsVisible(),
            "successful rename request did not send the selected bytes and hide the editor");
        dispatchProperty(frame);
        Require(status.name == "P" && !status.modified && controlsVisible() && window->GetEditDisplayText() == "P",
            "server rejection snapshot did not restore the open rename controls");
        auto accepted = frame;
        constexpr std::string_view acceptedName = "ServerName";
        std::copy(acceptedName.begin(), acceptedName.end(), accepted.begin() + 2);
        accepted[26] = 1;
        g_windowMgr.m_editWindow = edit;
        dispatchProperty(accepted);
        const auto texts = window->GetDisplayTexts();
        Require(status.name == acceptedName && status.modified && edit->m_x < window->m_x
            && rename->m_x < window->m_x && g_windowMgr.m_editWindow != edit
            && std::any_of(texts.begin(), texts.end(), [&](const auto& row) { return row.text == acceptedName; }),
            "authoritative rename did not refresh the displayed name and lock the open editor");
    }
    live->Disconnect();
    g_windowMgr.DeleteWindow(window);
    SkillPacketReplayAccess::Restore(oldMode, oldModeType);
    std::cout<<"{\"case_id\":\"pet_status_state_decode\",\"contract_id\":\"PK07.PET-STATUS\",\"fixture_id\":\"PK07-01a2-selected-20080910-fields\",\"input_frame_hex\":\""<<Hex(frame)<<"\",\"packet_size\":35,\"name\":\""<<JsonEscape(status.name)<<"\",\"modified\":"<<static_cast<int>(status.modified)<<",\"level\":"<<status.level<<",\"fullness\":"<<status.fullness<<",\"relationship\":"<<status.relationship<<",\"accessory_item_id\":"<<status.accessoryItemId<<",\"malformed_size_and_opcode_atomic\":true,\"signed_wire_values\":[-1,-32768,-1],\"outcome\":\"PASS\"}\n";
    g_session.m_petStatus=previousStatus;router.Clear();RegisterDefaultGameModePacketHandlers(router);
}

void PetStatusProfile22Replay()
{
    SetCase("pet_status_profile22", "PK07.PET-STATUS", "01a2-37-profile22", "packet loop -> pet property handler");
    Require(ro::net::GetActivePacketProfile().id == ro::net::PacketVersionId::PacketVer22
        && ro::net::GetPacketSize(0x01a2) == 37, "later pet property replay used the wrong frame size");
    const auto previousStatus = g_session.m_petStatus;
    auto& pet = g_session.m_petStatus;
    pet = {};
    pet.actorId = 0x11223344;
    pet.fullness = 31;
    std::vector<u8> frame(37);
    frame[0] = 0xa2;
    frame[1] = 1;
    frame[2] = 'P';
    frame[27] = 20;
    frame[29] = 82;
    frame[35] = 0xea;
    frame[36] = 3;
    const std::vector<u8> intimacy{0xa4, 1, 1, 0x44, 0x33, 0x22, 0x11, 0x84, 3, 0, 0};
    frame.insert(frame.end(), intimacy.begin(), intimacy.end());
    CGameMode mode;
    CGameModePacketRouter router;
    RegisterDefaultGameModePacketHandlers(router);
    TestConnection connection;
    Require(connection.QueueBytes(frame) && ProcessGameModePacketLoop(mode, connection, router, 2).packetsDispatched == 2
        && !connection.BufferedBytes() && pet.name == "P" && pet.level == 20 && pet.job == 1002
        && pet.oldFullness == 31 && pet.fullness == 82 && pet.relationship == 900 && pet.actorId == 0x11223344,
        "later pet property lost the job, actor state or next packet alignment");
    frame[2] = 'X';
    Require(router.Dispatch(mode, {0x01a2, 35, frame.data()}) && pet.name == "P" && pet.job == 1002,
        "profile 22 applied a selected-profile property frame");
    pet = previousStatus;
}

void PartyRosterReplacementReplay()
{
    SetCase("party_roster_replacement_atomic", "production_party_replay", "PK14.05-0107-00fb-20080910",
        "ProcessGameModePacketLoop -> production router -> HandlePartyPosition/HandlePartyList -> CSession");

    const u32 savedAid = g_session.m_aid;
    const std::string savedMap(g_session.m_curMap);
    const std::string savedPartyName = g_session.m_partyName;
    const bool savedPartyMaster = g_session.m_amIPartyMaster;
    const bool savedExpShare = g_session.m_partyExpShare;
    const bool savedItemDiv = g_session.m_itemDivType;
    const bool savedItemCollect = g_session.m_itemCollectType;
    const std::vector<FRIEND_INFO> savedMembers(g_session.GetPartyList().begin(), g_session.GetPartyList().end());

    g_session.ClearParty();
    g_session.m_aid = 42;
    std::snprintf(g_session.m_curMap, sizeof(g_session.m_curMap), "%s", "prontera");
    g_session.m_partyName = "Old party";
    g_session.m_partyExpShare = true;
    g_session.m_itemDivType = true;
    g_session.m_itemCollectType = true;
    FRIEND_INFO self{};
    self.isValid = 1;
    self.AID = 1;
    self.characterName = "Self";
    self.mapName = "prontera.gat";
    self.role = 0;
    self.state = 0;
    g_session.AddMemberToParty(self);
    FRIEND_INFO peer{};
    peer.isValid = 1;
    peer.AID = 42;
    peer.characterName = "Peer";
    peer.mapName = "prontera.gat";
    peer.role = 1;
    peer.state = 0;
    peer.partyHp = 88;
    peer.partyMaxHp = 100;
    g_session.AddMemberToParty(peer);

    const std::vector<u8> position = Unhex("07012a00000032004600");
    const std::vector<u8> roster = Unhex(
        "fb007800"
        "546573740000000000000000000000000000000000000000"
        "2a000000506565720000000000000000000000000000000000000000"
        "70726f6e746572612e676174000000000000"
        "0100000053656c660000000000000000000000000000000000000000"
        "70726f6e746572612e676174000000000100");
    Require(position.size() == 10 && roster.size() == 120, "server-derived party fixture lengths differ from 20080910 layout");

    TestConnection connection;
    LoopbackPeer peerSocket(connection);
    CGameMode mode;
    CGameModePacketRouter& router = GetProductionGameModePacketRouter();
    router.Clear();
    RegisterDefaultGameModePacketHandlers(router);
    auto dispatch = [&](const std::vector<u8>& bytes, int expectedPackets) {
        peerSocket.Send(bytes);
        WaitKernelPending(connection, static_cast<int>(bytes.size()));
        const GameModePacketLoopResult result = ProcessGameModePacketLoop(mode, connection, router, 64);
        Require(result.packetsProcessed == expectedPackets, "production party replay processed an unexpected packet count");
    };

    std::vector<u8> ordered = position;
    ordered.insert(ordered.end(), roster.begin(), roster.end());
    dispatch(ordered, 2);
    const FRIEND_INFO* retained = g_session.FindPartyMemberByAid(42);
    Require(retained && retained->partyPositionValid && retained->partyX == 50 && retained->partyY == 70,
        "same-map online stationary member lost the production 0x0107 marker during 0x00FB replacement");
    Require(retained->partyHp == 88 && retained->partyMaxHp == 100, "roster replacement lost cached HP by AID");
    const auto hp = Unhex("06012a00000024005000");
    const auto shortHp = Unhex("0601");
    auto oversizedHp = hp;
    oversizedHp.push_back(0);
    Require(router.Dispatch(mode, {0x0106, static_cast<u16>(shortHp.size()), shortHp.data()})
            && router.Dispatch(mode, {0x0106, static_cast<u16>(oversizedHp.size()), oversizedHp.data()})
            && retained->partyHp == 88 && retained->partyMaxHp == 100,
        "invalid 0106 sizes changed the party HP cache");
    dispatch(Unhex("06016300000024005000"), 1);
    Require(!g_session.FindPartyMemberByAid(99) && retained->partyHp == 88 && retained->partyMaxHp == 100,
        "0106 for an unknown account changed the roster or an existing HP cache");
    dispatch(hp, 1);
    Require(retained->partyHp == 36 && retained->partyMaxHp == 80,
        "selected 0106 did not update the existing party member's HP cache");
    dispatch(Unhex("06012a00000058006400"), 1);
    Require(g_session.IsPartyMarkerEligible(*retained, "prontera"), "shared minimap policy rejected a same-map online marker");
    Require(!g_session.IsPartyMarkerEligible(*retained, "payon"), "shared minimap policy exposed a wrong-map marker");
    Require(g_session.m_amIPartyMaster && g_session.m_partyName == "Test", "roster replacement lost local leader or party-name state");
    Require(g_session.m_partyExpShare && g_session.m_itemDivType && g_session.m_itemCollectType,
        "roster replacement cleared party options absent from 0x00FB");

    auto makeRoster = [](const std::vector<FRIEND_INFO>& entries) {
        std::vector<u8> packet(28 + entries.size() * 46, 0);
        packet[0] = 0xfb;
        packet[1] = 0x00;
        packet[2] = static_cast<u8>(packet.size() & 0xff);
        packet[3] = static_cast<u8>((packet.size() >> 8) & 0xff);
        const std::string name = "Next";
        std::copy(name.begin(), name.end(), packet.begin() + 4);
        for (size_t i = 0; i < entries.size(); ++i) {
            const FRIEND_INFO& entry = entries[i];
            const size_t offset = 28 + i * 46;
            for (int b = 0; b < 4; ++b) packet[offset + b] = static_cast<u8>((entry.AID >> (b * 8)) & 0xff);
            std::copy_n(entry.characterName.begin(), std::min<size_t>(entry.characterName.size(), 24), packet.begin() + offset + 4);
            std::copy_n(entry.mapName.begin(), std::min<size_t>(entry.mapName.size(), 16), packet.begin() + offset + 28);
            packet[offset + 44] = static_cast<u8>(entry.role);
            packet[offset + 45] = static_cast<u8>(entry.state);
        }
        return packet;
    };

    const std::string acceptedName = g_session.m_partyName;
    std::vector<u8> malformed = makeRoster({peer, self});
    malformed.push_back(0xee);
    malformed[2] = static_cast<u8>(malformed.size() & 0xff);
    malformed[3] = static_cast<u8>((malformed.size() >> 8) & 0xff);
    dispatch(malformed, 1);
    retained = g_session.FindPartyMemberByAid(42);
    Require(g_session.m_partyName == acceptedName && retained && retained->partyPositionValid
        && retained->partyX == 50 && retained->partyY == 70 && retained->partyHp == 88,
        "malformed trailing roster partially mutated the accepted party state");
    Require(g_session.m_amIPartyMaster && g_session.m_partyExpShare && g_session.m_itemDivType && g_session.m_itemCollectType,
        "malformed roster cleared leader or party options");

    std::vector<FRIEND_INFO> tooMany(13, peer);
    dispatch(makeRoster(tooMany), 1);
    Require(g_session.GetNumParty() == 2 && g_session.FindPartyMemberByAid(42)->partyPositionValid,
        "source-invalid 13-member roster mutated prior state");

    // The selected server also updates membership through fixed 0x01E9 records.
    // An offline member must lose its cached position before returning online.
    auto makeMemberUpdate = [](const FRIEND_INFO& entry) {
        std::vector<u8> packet(81, 0);
        packet[0] = 0xe9;
        packet[1] = 0x01;
        for (int b = 0; b < 4; ++b) {
            packet[2 + b] = static_cast<u8>((entry.AID >> (b * 8)) & 0xff);
            packet[6 + b] = static_cast<u8>((static_cast<u32>(entry.role) >> (b * 8)) & 0xff);
        }
        packet[14] = static_cast<u8>(entry.state);
        packet[10] = 200;
        packet[12] = 201;
        std::copy_n("Next", 4, packet.begin() + 15);
        std::copy_n(entry.characterName.begin(), std::min<size_t>(entry.characterName.size(), 24), packet.begin() + 39);
        std::copy_n(entry.mapName.begin(), std::min<size_t>(entry.mapName.size(), 16), packet.begin() + 63);
        packet[79] = 1;
        return packet;
    };
    dispatch(makeMemberUpdate(peer), 1);
    retained = g_session.FindPartyMemberByAid(42);
    Require(retained && retained->partyPositionValid && retained->partyX == 50 && retained->partyY == 70,
        "incremental same-map online refresh lost stationary marker");
    Require(g_session.m_partyName == "Next" && g_session.m_itemCollectType && !g_session.m_itemDivType
            && g_session.m_partyExpShare && retained->partyHp == 88 && retained->partyMaxHp == 100,
        "01E9 did not preserve HP and EXP sharing or apply the individual loot flags");
    auto legacyUpdate = makeMemberUpdate(peer);
    legacyUpdate[0] = 0x04;
    legacyUpdate.resize(79);
    dispatch(legacyUpdate, 1);
    Require(g_session.m_itemCollectType && !g_session.m_itemDivType && g_session.GetNumParty() == 2,
        "legacy 0104 updated share flags outside its frame or added a duplicate member");
    FRIEND_INFO incrementalOffline = peer;
    incrementalOffline.state = 1;
    dispatch(makeMemberUpdate(incrementalOffline), 1);
    retained = g_session.FindPartyMemberByAid(42);
    Require(retained && !retained->partyPositionValid && retained->partyX == 0 && retained->partyY == 0,
        "incremental offline update retained stale marker coordinates");
    dispatch(makeMemberUpdate(peer), 1);
    retained = g_session.FindPartyMemberByAid(42);
    Require(retained && !retained->partyPositionValid,
        "incremental online update resurrected stale marker before fresh 0x0107");
    dispatch(position, 1);
    retained = g_session.FindPartyMemberByAid(42);
    Require(retained && retained->partyPositionValid && retained->partyX == 50 && retained->partyY == 70,
        "fresh position did not restore marker after incremental offline/online transition");

    FRIEND_INFO localLeader = peer;
    localLeader.role = 0;
    FRIEND_INFO remoteMember = self;
    remoteMember.role = 1;
    Require(localLeader.AID == g_session.m_aid && g_session.m_amIPartyMaster,
        "selected roster transfer fixture needs a local leader");
    dispatch(makeRoster({peer, self}), 1);
    const auto* leader = g_session.FindPartyMemberByAid(self.AID);
    Require(leader && leader->role == 0 && !g_session.m_amIPartyMaster
        && g_session.m_partyExpShare && g_session.m_itemCollectType && !g_session.m_itemDivType,
        "selected roster did not transfer leader authority or preserve party options");
    dispatch(makeRoster({localLeader, remoteMember}), 1);
    Require(g_session.m_amIPartyMaster,
        "selected roster did not restore local authority when the leader returned");

    FRIEND_INFO moved = peer;
    moved.mapName = "payon.gat";
    moved.role = 0;
    dispatch(makeRoster({moved, self}), 1);
    retained = g_session.FindPartyMemberByAid(42);
    Require(retained && !retained->partyPositionValid, "position survived a changed map in full roster replacement");

    std::snprintf(g_session.m_curMap, sizeof(g_session.m_curMap), "%s", "payon");
    dispatch(Unhex("07012a0000000a001400"), 1);
    dispatch(makeRoster({moved, self}), 1);
    retained = g_session.FindPartyMemberByAid(42);
    Require(retained && retained->partyPositionValid, "same-map online marker was not staged before offline transition check");
    FRIEND_INFO offline = moved;
    offline.state = 1;
    dispatch(makeRoster({offline, self}), 1);
    retained = g_session.FindPartyMemberByAid(42);
    Require(retained && !retained->partyPositionValid && !g_session.IsPartyMarkerEligible(*retained, "payon"),
        "position survived an offline roster state");

    dispatch(makeRoster({moved, self}), 1);
    dispatch(Unhex("07012a0000000b001500"), 1);
    FRIEND_INFO reusedName = moved;
    reusedName.AID = 43;
    reusedName.state = 0;
    dispatch(makeRoster({reusedName, self}), 1);
    retained = g_session.FindPartyMemberByAid(43);
    Require(retained && !retained->partyPositionValid && g_session.FindPartyMemberByAid(42) == nullptr,
        "reused character name retained prior AID position or stale member");

    dispatch(makeRoster({self}), 1);
    Require(g_session.FindPartyMemberByAid(43) == nullptr && g_session.GetNumParty() == 1,
        "full roster replacement retained a removed member");

    reusedName.role = 1;
    dispatch(makeRoster({reusedName, self}), 1);
    dispatch(Unhex("07012b0000000c001600"), 1);
    dispatch(Unhex("07012b000000ffffffff"), 1);
    retained = g_session.FindPartyMemberByAid(43);
    Require(retained && !retained->partyPositionValid, "0x0107 sentinel failed to remove marker after roster replacement");

    g_session.SetPartyMemberHp(43, 88, 100);
    dispatch(Unhex("07012b0000000c001600"), 1);
    FRIEND_INFO recycled = reusedName;
    recycled.AID = 44;
    dispatch(makeMemberUpdate(recycled), 1);
    retained = g_session.FindPartyMemberByAid(44);
    Require(retained && !retained->partyPositionValid && retained->partyMaxHp == 0
            && g_session.FindPartyMemberByAid(43) == nullptr && g_session.GetNumParty() == 2,
        "01E9 reused name inherited the previous account's HP or marker");
    g_session.SetPartyMemberHp(44, 91, 100);
    dispatch(Unhex("07012c0000000d001700"), 1);
    FRIEND_INFO sibling = recycled;
    sibling.characterName = "Sibling";
    dispatch(makeMemberUpdate(sibling), 1);
    const auto& members = g_session.GetPartyList();
    const auto newMember = std::find_if(members.begin(), members.end(), [](const FRIEND_INFO& member) {
        return member.characterName == "Sibling";
    });
    Require(newMember != members.end() && !newMember->partyPositionValid && newMember->partyMaxHp == 0,
        "01E9 different character inherited another member's state through the shared AID");
    dispatch(makeRoster({sibling, self}), 1);
    retained = g_session.FindPartyMemberByAid(44);
    Require(retained && retained->characterName == "Sibling" && !retained->partyPositionValid
            && retained->partyMaxHp == 0 && g_session.GetNumParty() == 2,
        "00FB replacement borrowed HP or position from another character on the account");

    // Initial entry receives the roster before nearby actors' individual HP.
    g_session.ClearParty();
    g_session.m_aid = peer.AID;
    std::snprintf(g_session.m_curMap, sizeof(g_session.m_curMap), "%s", "prontera");
    dispatch(makeRoster({peer, self}), 1);
    dispatch(makeMemberUpdate(peer), 1);
    dispatch(Unhex("0701010000001b002400"), 1);
    const auto* nearbyMember = g_session.FindPartyMemberByAid(self.AID);
    Require(nearbyMember && nearbyMember->partyPositionValid && nearbyMember->partyMaxHp == 0,
        "entry roster or position supplied an unexpected HP snapshot");
    dispatch(Unhex("0601010000004b006400"), 1);
    const auto* localMember = g_session.FindPartyMemberByAid(peer.AID);
    Require(nearbyMember->partyHp == 75 && nearbyMember->partyMaxHp == 100
        && localMember && localMember->partyMaxHp == 0,
        "nearby-member HP on entry was not assigned to the existing party account");

    // Existing members receive the entrant's HP independently of the map delta.
    g_session.ClearParty();
    g_session.m_aid = self.AID;
    FRIEND_INFO beforeWarp = peer;
    beforeWarp.mapName = "payon.gat";
    dispatch(makeRoster({self, beforeWarp}), 1);
    dispatch(hp, 1);
    const auto* entrant = g_session.FindPartyMemberByAid(peer.AID);
    Require(entrant && entrant->partyHp == 36 && entrant->partyMaxHp == 80
        && !g_session.IsPartyMemberOnMap(*entrant, "prontera"),
        "entrant HP was lost or shown while the peer's roster still named the old map");
    dispatch(makeMemberUpdate(peer), 1);
    entrant = g_session.FindPartyMemberByAid(peer.AID);
    Require(entrant && entrant->partyHp == 36 && entrant->partyMaxHp == 80
        && g_session.IsPartyMemberOnMap(*entrant, "prontera"),
        "entrant map delta did not retain the fresh HP for the existing member");

    g_session.ClearParty();
    g_session.m_aid = savedAid;
    std::snprintf(g_session.m_curMap, sizeof(g_session.m_curMap), "%s", savedMap.c_str());
    for (FRIEND_INFO member : savedMembers) {
        const bool hadPosition = member.partyPositionValid;
        const int x = member.partyX;
        const int y = member.partyY;
        const u32 aid = member.AID;
        g_session.AddMemberToParty(member);
        if (hadPosition) g_session.SetPartyMemberPosition(aid, x, y);
    }
    g_session.m_partyName = savedPartyName;
    g_session.m_amIPartyMaster = savedPartyMaster;
    g_session.m_partyExpShare = savedExpShare;
    g_session.m_itemDivType = savedItemDiv;
    g_session.m_itemCollectType = savedItemCollect;

    std::cout << "{\"case_id\":\"party_roster_replacement_atomic\",\"contract_id\":\"PK14.05\",\"fixture_id\":\"PK14.05-0107-00fb-20080910\",\"outcome\":\"PASS\",\"assertions\":\"position, HP, leader, options, malformed atomicity, count bound, incremental offline/online, map, offline, AID identity, removal, sentinel\"}\n";
}

void PartyMarkerGameModeExitReplay()
{
    SetCase("party_marker_game_mode_exit", "production_lifecycle_replay", "PK14.06-session-marker-exit",
        "CGameMode::OnExit -> CSession::InvalidatePartyPositions -> UIRoMapWnd visual token");
    const u32 savedAid = g_session.m_aid;
    const std::string savedMap(g_session.m_curMap);
    const std::string savedPartyName = g_session.m_partyName;
    const bool savedPartyMaster = g_session.m_amIPartyMaster;
    const bool savedExpShare = g_session.m_partyExpShare;
    const bool savedItemDiv = g_session.m_itemDivType;
    const bool savedItemCollect = g_session.m_itemCollectType;
    const std::vector<FRIEND_INFO> savedMembers(g_session.GetPartyList().begin(), g_session.GetPartyList().end());

    g_session.ClearParty();
    g_session.m_aid = 42;
    std::snprintf(g_session.m_curMap, sizeof(g_session.m_curMap), "%s", "prontera");
    FRIEND_INFO member{};
    member.isValid = 1;
    member.AID = 42;
    member.characterName = "Peer";
    member.mapName = "prontera.gat";
    member.state = 0;
    g_session.AddMemberToParty(member);
    Require(g_session.SetPartyMemberPosition(42, 25, 35), "could not seed marker before production mode exit");
    const u64 revisionBefore = g_session.GetPartyPositionRevision();
    UIRoMapWnd minimap;
    UIRoMapWnd::DisplayData displayBefore{};
    Require(minimap.GetDisplayDataForQt(&displayBefore), "could not capture pre-exit Qt minimap state");

    CGameMode mode;
    mode.OnExit();
    const FRIEND_INFO* retained = g_session.FindPartyMemberByAid(42);
    UIRoMapWnd::DisplayData displayAfter{};
    Require(minimap.GetDisplayDataForQt(&displayAfter), "could not capture post-exit Qt minimap state");
    Require(retained && !retained->partyPositionValid && g_session.GetNumParty() == 1,
        "production game-mode exit did not invalidate coordinates while retaining party membership");
    Require(!g_session.IsPartyMarkerEligible(*retained, "prontera"), "invalidated marker remains eligible for native/Qt consumers");
    Require(g_session.GetPartyPositionRevision() > revisionBefore && displayAfter.imageRevision != displayBefore.imageRevision,
        "party marker revision or minimap visual token did not invalidate on mode exit");

    g_session.ClearParty();
    g_session.m_aid = savedAid;
    std::snprintf(g_session.m_curMap, sizeof(g_session.m_curMap), "%s", savedMap.c_str());
    for (FRIEND_INFO saved : savedMembers) {
        const bool hadPosition = saved.partyPositionValid;
        const int x = saved.partyX;
        const int y = saved.partyY;
        const u32 aid = saved.AID;
        g_session.AddMemberToParty(saved);
        if (hadPosition) g_session.SetPartyMemberPosition(aid, x, y);
    }
    g_session.m_partyName = savedPartyName;
    g_session.m_amIPartyMaster = savedPartyMaster;
    g_session.m_partyExpShare = savedExpShare;
    g_session.m_itemDivType = savedItemDiv;
    g_session.m_itemCollectType = savedItemCollect;

    std::cout << "{\"case_id\":\"party_marker_game_mode_exit\",\"contract_id\":\"PK14.06\",\"fixture_id\":\"PK14.06-session-marker-exit\",\"outcome\":\"PASS\",\"assertions\":\"production OnExit, membership retained, shared eligibility false, position revision and minimap token changed\"}\n";
}

bool ReplaySendMapMoveRequestPacket(int dstX, int dstY);
void ReplayPumpHeldMoveAt(CGameMode& mode, u32 now);
void ReplayPumpSkillChaseAt(CGameMode& mode, u32 now);
bool ReplayRequestUseInventoryItem(u16 itemIndex);
bool ReplaySendUseSkillToIdPacket(u16 skillId, u16 skillLevel, u32 targetGid);
bool ReplaySendTakeItemRequestPacket(u32 objectAid);

void MapMovementProductionSendReplay(bool legacy = false)
{
    using ro::net::MapGameplaySendProfileId;
    const char* fixtureId = legacy ? "PK46.02-0085-legacy-walktoxy" : "PK01.02-final-00a7-walktoxy";
    const u8 opcode = legacy ? 0x85 : 0xa7;
    const size_t destinationOffset = legacy ? 2 : 5;
    const size_t frameSize = destinationOffset + 3;
    SetCase("map_movement_production_send", "PK46.02", fixtureId,
        "TryRequestMoveToCell -> SendMoveRequestPacket -> CRagConnection::SendPacket");
    const ro::net::MapGameplaySendProfile& profile = ro::net::GetActiveMapGameplaySendProfile();
    Require(profile.id == (legacy ? MapGameplaySendProfileId::Legacy : MapGameplaySendProfileId::PacketVer23)
        && profile.walkToXY == opcode, "movement replay selected the wrong gameplay profile");
    C3dAttr attr;
    attr.m_width = attr.m_height = 64;
    attr.m_zoom = 10;
    attr.m_cells.resize(64 * 64);
    CPlayer player;
    CGameActor target;
    CWorld world;
    CView view;
    CGameMode mode;
    world.m_attr = &attr;
    world.m_player = &player;
    mode.m_world = &world;
    mode.m_view = &view;
    struct RestoreMoveMode {
        CGameMode& mode;
        CMode* previous = SkillPacketReplayAccess::Current();
        int previousType = SkillPacketReplayAccess::CurrentType();
        int previousX = g_session.m_playerPosX;
        int previousY = g_session.m_playerPosY;
        ~RestoreMoveMode()
        {
            mode.m_runtimeActors.clear();
            mode.m_world = nullptr;
            mode.m_view = nullptr;
            g_pathFinder.SetMap(nullptr);
            g_session.m_playerPosX = previousX;
            g_session.m_playerPosY = previousY;
            SkillPacketReplayAccess::Restore(previous, previousType);
        }
    } restore{mode};
    SkillPacketReplayAccess::SetCurrent(&mode);

    CRagConnection* const connection = CRagConnection::instance();
    connection->Disconnect();
    Require(!ReplaySendMapMoveRequestPacket(341, 683), "movement sender reported success without an open connection");
    Require(!player.m_isWaitingMoveAck, "failed movement write armed an acknowledgment");
    LoopbackPeer peer(*connection);
    const u32 beforeSend = GetTickCount();
    Require(ReplaySendMapMoveRequestPacket(341, 683), "production movement sender rejected an open loopback connection");
    Require(player.HasPendingMoveAck(player.m_moveReqTick)
        && player.m_moveReqTick - beforeSend <= GetTickCount() - beforeSend,
        "successful movement write did not arm an acknowledgment on the movement clock");
    const std::vector<u8> captured = peer.ReceiveExact(frameSize);
    Require(captured[0] == opcode && captured[1] == 0
        && captured[destinationOffset] == 0x55 && captured[destinationOffset + 1] == 0x6a
        && captured[destinationOffset + 2] == 0xb0
        && SelectSocket(peer.peer.value, true, false, std::chrono::milliseconds(25)) == 0,
        "production movement frame differed from the registered layout");

    // Start at the held-input pump, which owns path validation and destination deduplication.
    connection->Disconnect();
    player.m_isWaitingMoveAck = 0;
    mode.GetClientCoor(20, 20, player.m_pos.x, player.m_pos.z);
    g_session.m_playerPosX = g_session.m_playerPosY = 20;
    mode.m_isLeftButtonHeld = 1;
    mode.m_hasHeldMoveTarget = 1;
    mode.m_heldMoveTargetCellX = 24;
    mode.m_heldMoveTargetCellY = 23;
    constexpr u32 firstAttempt = 0xfffffe0cu;
    ReplayPumpHeldMoveAt(mode, firstAttempt);
    Require(!player.m_isWaitingMoveAck && mode.m_lastMoveRequestTick == 0
        && mode.m_lastMoveRequestCellX == -1 && mode.m_lastMoveRequestCellY == -1,
        "failed held movement write recorded a destination or acknowledgment");
    {
        LoopbackPeer heldPeer(*connection);
        const auto verifyHeldFrame = [&](u32 tick) {
            const auto frame = heldPeer.ReceiveExact(frameSize);
            Require(frame[0] == opcode && frame[1] == 0 && frame[destinationOffset] == 6
                && frame[destinationOffset + 1] == 1 && frame[destinationOffset + 2] == 0x70
                && player.m_isWaitingMoveAck && player.m_moveReqTick == tick
                && mode.m_lastMoveRequestTick == tick && mode.m_lastMoveRequestCellX == 24
                && mode.m_lastMoveRequestCellY == 23,
                "held movement did not send the requested cell and arm its acknowledgment");
        };
        ReplayPumpHeldMoveAt(mode, firstAttempt);
        verifyHeldFrame(firstAttempt);
        ReplayPumpHeldMoveAt(mode, firstAttempt + 1000u);
        Require(SelectSocket(heldPeer.peer.value, true, false, std::chrono::milliseconds(20)) == 0,
            "held movement retried inside its wrapped acknowledgment window");
        ReplayPumpHeldMoveAt(mode, firstAttempt + 1001u);
        verifyHeldFrame(firstAttempt + 1001u);
        player.m_isWaitingMoveAck = 0; // The receive replay covers the 0087 flag transition.
        ReplayPumpHeldMoveAt(mode, firstAttempt + 2002u);
        Require(SelectSocket(heldPeer.peer.value, true, false, std::chrono::milliseconds(20)) == 0,
            "held movement resent an acknowledged destination");
        connection->Disconnect();
    }
    mode.m_isLeftButtonHeld = 0;
    mode.m_hasHeldMoveTarget = 0;

    connection->Disconnect();
    player.m_isWaitingMoveAck = 0;
    player.m_destCellX = player.m_destCellZ = -1;
    mode.GetClientCoor(20, 20, player.m_pos.x, player.m_pos.z);
    mode.GetClientCoor(40, 40, target.m_pos.x, target.m_pos.z);
    target.m_gid = 0x77000001;
    target.m_job = 1002;
    mode.m_runtimeActors.emplace(target.m_gid, &target);
    player.m_proceedType.type = 3;
    player.m_proceedTargetGid = target.m_gid;
    player.m_skillId = 28;
    player.m_skillUseLevel = 1;
    player.m_skillAttackRange = 5;
    mode.SynchronizePlayerSkillProceed(&player, false);

    ReplayPumpSkillChaseAt(mode, firstAttempt);
    Require(!player.m_isWaitingMoveAck && player.m_destCellX == -1 && player.m_destCellZ == -1,
        "failed skill approach write consumed its destination or armed an acknowledgment");
    LoopbackPeer retryPeer(*connection);
    ReplayPumpSkillChaseAt(mode, firstAttempt);
    const auto firstApproach = retryPeer.ReceiveExact(frameSize);
    Require(firstApproach[0] == opcode && firstApproach[1] == 0
        && player.m_isWaitingMoveAck && player.m_moveReqTick == firstAttempt,
        "skill approach could not retry the unsent destination after reconnect");
    ReplayPumpSkillChaseAt(mode, firstAttempt + 999u);
    ReplayPumpSkillChaseAt(mode, firstAttempt + 1000u);
    Require(player.m_moveReqTick == firstAttempt
        && SelectSocket(retryPeer.peer.value, true, false, std::chrono::milliseconds(20)) == 0,
        "skill approach retried inside the wrapped 1000 ms acknowledgment window");
    ReplayPumpSkillChaseAt(mode, firstAttempt + 1001u);
    const auto retriedApproach = retryPeer.ReceiveExact(frameSize);
    Require(player.m_moveReqTick == firstAttempt + 1001u
        && retriedApproach[0] == opcode && retriedApproach[1] == 0
        && std::equal(firstApproach.begin() + destinationOffset, firstApproach.end(),
            retriedApproach.begin() + destinationOffset),
        "expired movement acknowledgment did not retry the same destination");

    connection->Disconnect();
    std::cout << "{\"case_id\":\"map_movement_production_send\",\"contract_id\":\"PK46.02\",\"fixture_id\":\""
        << fixtureId << "\",\"captured_packet_hex\":\"" << Hex(captured) << "\",\"length\":" << frameSize
        << ",\"destination_offset\":" << destinationOffset << ",\"closed_connection_rejected\":true,\"outcome\":\"PASS\"}\n";
}

void UseItemProductionSendReplay(ro::net::MapGameplaySendProfileId expectedProfile = ro::net::MapGameplaySendProfileId::PacketVer23)
{
    using ro::net::MapGameplaySendProfileId;
    const bool legacy = expectedProfile == MapGameplaySendProfileId::Legacy;
    const bool packetVer22 = expectedProfile == MapGameplaySendProfileId::PacketVer22;
    const char* fixtureId = legacy ? "PK46.02-00a7-legacy-use-item"
        : packetVer22 ? "PK46.02-009f-packetver22-use-item" : "PK46.02-0439-packetver23-use-item";
    const u16 opcode = legacy ? 0x00a7 : packetVer22 ? 0x009f : 0x0439;
    SetCase("use_item_production_send", "PK46.02", fixtureId,
        "RequestUseInventoryItem -> BuildActiveUseItemPacket -> CRagConnection::SendPacket");
    const ro::net::MapGameplaySendProfile& profile = ro::net::GetActiveMapGameplaySendProfile();
    Require(profile.id == expectedProfile && profile.useItem == opcode, "replay fixture did not select its item-use profile");

    constexpr u16 itemIndex = 101;
    constexpr u32 targetAid = 0x11223344;
    Require(g_session.GetInventoryItemByIndex(itemIndex) == nullptr,
        "item-use replay fixture index is already present");
    ITEM_INFO item{};
    item.m_itemIndex = itemIndex;
    item.m_num = 3;
    item.SetItemId(501);
    g_session.SetInventoryItem(item);
    const u32 savedAid = g_session.m_aid;
    g_session.m_aid = targetAid;

    CGameMode mode;
    auto* oldMode = SkillPacketReplayAccess::Current();
    const int oldModeType = SkillPacketReplayAccess::CurrentType();
    SkillPacketReplayAccess::SetCurrent(&mode);
    mode.m_lastCardItemIndex = 100;
    CGameModePacketRouter router;
    RegisterDefaultGameModePacketHandlers(router);
    const auto dispatch = [&](const std::vector<u8>& bytes) {
        PacketView view{};
        int consumed = 0;
        Require(TryReadPacket(bytes.data(), bytes.size(), view, consumed)
            && consumed == bytes.size() && router.Dispatch(mode, view), "item-use reply did not frame and dispatch");
    };
    CRagConnection* const connection = CRagConnection::instance();
    connection->Disconnect();
    Require(!ReplayRequestUseInventoryItem(itemIndex),
        "item-use sender reported success without an open connection");
    {
        LoopbackPeer peer(*connection);
        Require(ReplayRequestUseInventoryItem(itemIndex),
            "production item-use sender rejected an open loopback connection");
        const std::vector<u8> expected = packetVer22
            ? std::vector<u8>{0x9f, 0, 0, 0, 0x65, 0, 0, 0, 0, 0, 0x44, 0x33, 0x22, 0x11}
            : std::vector<u8>{static_cast<u8>(opcode), static_cast<u8>(opcode >> 8), 0x65, 0, 0x44, 0x33, 0x22, 0x11};
        const std::vector<u8> captured = peer.ReceiveExact(expected.size());
        auto fixedFields = captured;
        if (packetVer22) {
            for (const auto offset : {2, 6, 7, 8}) {
                const auto byte = captured[offset];
                Require((byte >= '0' && byte <= '9') || (byte >= 'a' && byte <= 'f'),
                    "PacketVer22 item use did not emit hexadecimal padding");
                fixedFields[offset] = 0;
            }
        }
        Require(fixedFields == expected,
            "production item-use sender did not emit the selected frame");
        Require(SelectSocket(peer.peer.value, true, false, std::chrono::milliseconds(25)) == 0,
            "production item-use sender emitted extra bytes");
        dispatch({0xc8, 0x01, 101, 0, 0xf5, 1, 0x45, 0x33, 0x22, 0x11, 0, 0, 1});
        dispatch({0xc8, 0x01, 101, 0, 0xf5, 1, 0x44, 0x33, 0x22, 0x11, 0, 0, 2});
        dispatch({0xc8, 0x01, 101, 0, 0xf6, 1, 0x44, 0x33, 0x22, 0x11, 0, 0, 1});
        Require(g_session.GetInventoryItemByIndex(itemIndex)->m_num == 3
            && mode.m_waitingUseItemAck == itemIndex && mode.m_lastCardItemIndex == 100,
            "remote, malformed, or stale item-use reply changed local use or card state");
        if (legacy) {
            dispatch({0xa8, 0, 100, 0, 0, 0, 0});
            Require(mode.m_waitingUseItemAck == itemIndex, "unrelated basic rejection cleared the pending use");
            dispatch({0xa8, 0, 101, 0, 0, 0, 0});
        } else {
            dispatch({0xc8, 0x01, 101, 0, 0xf5, 1, 0x44, 0x33, 0x22, 0x11, 0, 0, 0});
        }
        Require(g_session.GetInventoryItemByIndex(itemIndex)->m_num == 3 && !mode.m_waitingUseItemAck,
            "item-use rejection changed quantity or left its request waiting");
        dispatch({0xc8, 0x01, 101, 0, 0xf5, 1, 0x44, 0x33, 0x22, 0x11, 2, 0, 1});
        Require(g_session.GetInventoryItemByIndex(itemIndex)->m_num == 2, "item-use reply did not apply remaining quantity");
        dispatch({0xc8, 0x01, 101, 0, 0xf5, 1, 0x44, 0x33, 0x22, 0x11, 0, 0, 1});
        Require(!g_session.GetInventoryItemByIndex(itemIndex) && mode.m_lastCardItemIndex == 100,
            "final use did not remove the stack or cleared the card chooser context");
        std::cout << "{\"case_id\":\"use_item_production_send\",\"contract_id\":\"PK46.02\",\"fixture_id\":\"" << fixtureId
            << "\",\"captured_packet_hex\":\"" << Hex(captured) << "\",\"outcome\":\"PASS\"}\n";
    }
    connection->Disconnect();
    g_session.m_aid = savedAid;
    SkillPacketReplayAccess::Restore(oldMode, oldModeType);
}

void EquipmentProductionSendReplay()
{
    SetCase("equipment_production_send", "PK38.02", "selected-00a9-00ab",
        "CGameMode::SendMsg -> equipment sender -> map connection");
    constexpr u16 slot = 101;
    Require(!g_session.GetInventoryItemByIndex(slot), "equipment replay slot is occupied");
    ITEM_INFO item{};
    item.m_itemIndex = slot;
    item.m_num = 1;
    item.SetItemId(1201);
    item.m_location = 2;
    g_session.SetInventoryItem(item);
    CGameMode mode;
    auto* oldMode = SkillPacketReplayAccess::Current();
    const int oldModeType = SkillPacketReplayAccess::CurrentType();
    SkillPacketReplayAccess::SetCurrent(&mode);
    auto* connection = CRagConnection::instance();
    connection->Disconnect();
    Require(!mode.SendMsg(CGameMode::GameMsg_RequestEquipInventoryItem, slot, 2, 1201)
        && !mode.m_waitingWearEquipAck, "failed equip send recorded a pending request");
    LoopbackPeer peer(*connection);
    Require(!mode.SendMsg(CGameMode::GameMsg_RequestEquipInventoryItem, slot, 2, 1202)
        && !mode.SendMsg(CGameMode::GameMsg_RequestUnequipInventoryItem, slot, 0, 1201)
        && SelectSocket(peer.peer.value, true, false, std::chrono::milliseconds(30)) == 0,
        "stale drag or unworn item sent an equipment request");
    Require(mode.SendMsg(CGameMode::GameMsg_RequestEquipInventoryItem, slot, 2, 1201)
        && peer.ReceiveExact(6) == std::vector<u8>{0xa9, 0, 101, 0, 2, 0}
        && mode.m_waitingWearEquipAck == slot && !g_session.GetInventoryItemByIndex(slot)->m_wearLocation,
        "equip request bytes, pending state, or pre-reply wear mask differ");
    g_session.SetInventoryItemWearLocation(slot, 2);
    Require(!mode.SendMsg(CGameMode::GameMsg_RequestUnequipInventoryItem, slot, 0, 1202),
        "stale unequip drag sent a request");
    Require(mode.SendMsg(CGameMode::GameMsg_RequestUnequipInventoryItem, slot, 0, 1201)
        && peer.ReceiveExact(4) == std::vector<u8>{0xab, 0, 101, 0}
        && mode.m_waitingTakeoffEquipAck == slot && g_session.GetInventoryItemByIndex(slot)->m_wearLocation == 2,
        "unequip request bytes, pending state, or pre-reply wear mask differ");
    connection->Disconnect();
    g_session.RemoveInventoryItem(slot, 0);
    SkillPacketReplayAccess::Restore(oldMode, oldModeType);
}

void DropItemProductionReplay(bool legacy = false)
{
    const auto* fixture = legacy ? "PK46.02-00a2-legacy-item-drop" : "PK46.02-0116-item-drop";
    SetCase("drop_item_production_replay", "PK38.02", fixture,
        "UIWindowMgr::OnLBtnUp -> UINpcInputWnd -> drop sender and removal router");
    const auto& profile = ro::net::GetActiveMapGameplaySendProfile();
    Require(profile.id == (legacy ? ro::net::MapGameplaySendProfileId::Legacy
                                  : ro::net::MapGameplaySendProfileId::PacketVer23),
        "drop replay selected the wrong gameplay profile");
    constexpr u16 slot = 101;
    Require(!g_session.GetInventoryItemByIndex(slot), "drop replay slot is occupied");
    ITEM_INFO item{};
    item.m_itemIndex = slot;
    item.m_num = 3;
    item.SetItemId(501);
    g_session.SetInventoryItem(item);
    CGameMode mode;
    auto* oldMode = SkillPacketReplayAccess::Current();
    const int oldModeType = SkillPacketReplayAccess::CurrentType();
    SkillPacketReplayAccess::SetCurrent(&mode);
    auto* connection = CRagConnection::instance();
    connection->Disconnect();
    LoopbackPeer peer(*connection);
    CGameModePacketRouter router;
    RegisterDefaultGameModePacketHandlers(router);
    const auto dispatch = [&](const std::vector<u8>& bytes) {
        PacketView view{};
        int consumed = 0;
        Require(TryReadPacket(bytes.data(), bytes.size(), view, consumed)
            && consumed == bytes.size() && router.Dispatch(mode, view), "drop reply did not frame and dispatch");
    };
    const auto releaseInventoryDrag = [&](int amount) {
        mode.m_dragType = static_cast<int>(DragType::ShortcutItem);
        mode.m_dragInfo.type = mode.m_dragType;
        mode.m_dragInfo.source = static_cast<int>(DragSource::InventoryWindow);
        mode.m_dragInfo.itemIndex = slot;
        mode.m_dragInfo.itemId = item.GetItemId();
        mode.m_dragInfo.itemCount = amount;
        g_windowMgr.OnLBtnUp(30000, 30000);
    };
    const auto verifyDrop = [&](u8 count) {
        const std::vector<u8> expected = legacy
            ? std::vector<u8>{0xa2, 0, 101, 0, count, 0}
            : std::vector<u8>{0x16, 1, 0, 0, 0, 101, 0, 0, count, 0};
        const auto captured = peer.ReceiveExact(expected.size());
        Require(captured == expected && SelectSocket(peer.peer.value, true, false, std::chrono::milliseconds(30)) == 0,
            "drop request did not match the profile frame and current quantity");
        return captured;
    };

    releaseInventoryDrag(3);
    auto* prompt = g_windowMgr.m_npcInputWnd;
    Require(prompt && prompt->IsGameNumberPromptFor(CGameMode::GameMsg_RequestDropInventoryItem),
        "dropping a stack did not open its amount prompt");
    item.SetItemId(502);
    g_session.SetInventoryItem(item);
    prompt->HandleKeyDown(VK_RETURN);
    Require(SelectSocket(peer.peer.value, true, false, std::chrono::milliseconds(30)) == 0
        && !mode.m_waitingItemThrowAck, "stale prompt dropped a replacement item");

    releaseInventoryDrag(3);
    item.m_num = 2;
    g_session.SetInventoryItem(item);
    prompt->HandleKeyDown(VK_RETURN);
    const auto stackDrop = verifyDrop(2);
    Require(mode.m_waitingItemThrowAck == slot && g_session.GetInventoryItemByIndex(slot)->m_num == 2,
        "drop changed inventory before the server replied");
    Require(!mode.SendMsg(CGameMode::GameMsg_RequestDropInventoryItem, slot, 1, item.GetItemId()),
        "drop accepted a repeat while the first request was pending");
    dispatch({0xaf, 0, 101, 0, 0, 0});
    Require(!mode.m_waitingItemThrowAck && g_session.GetInventoryItemByIndex(slot)->m_num == 2,
        "drop rejection changed inventory or blocked retry");
    releaseInventoryDrag(1);
    const auto singleDrop = verifyDrop(1);
    dispatch({0xaf, 0, 101, 0, 1, 0});
    Require(!mode.m_waitingItemThrowAck && g_session.GetInventoryItemByIndex(slot)->m_num == 1,
        "successful drop did not subtract the acknowledged amount");
    if (!legacy) {
        dispatch({0xfa, 0x07, 0, 0, 101, 0, 0, 0});
        Require(g_session.GetInventoryItemByIndex(slot), "zero-count extended removal erased the stack");
    }
    dispatch({0xaf, 0, 101, 0, 1, 0});
    Require(!g_session.GetInventoryItemByIndex(slot), "unsolicited removal did not remove the final item");
    std::cout << "{\"case_id\":\"drop_item_production_replay\",\"fixture_id\":\"" << fixture
        << "\",\"stack_drop_hex\":\"" << Hex(stackDrop) << "\",\"single_drop_hex\":\"" << Hex(singleDrop)
        << "\",\"outcome\":\"PASS\"}\n";
    connection->Disconnect();
    g_windowMgr.DeleteWindow(prompt);
    SkillPacketReplayAccess::Restore(oldMode, oldModeType);
}

void SkillTargetProductionSendReplay(bool packetVer22 = false)
{
    const char* fixture = packetVer22 ? "PK46.02-0072-packetver22-skill-target" : "PK46.02-0438-packetver23-skill-target";
    SetCase("skill_target_production_send", "PK46.02", fixture,
        "SendUseSkillToIdPacket -> BuildActiveUseSkillToIdPacket -> CRagConnection::SendPacket");
    const ro::net::MapGameplaySendProfile& profile = ro::net::GetActiveMapGameplaySendProfile();
    Require(profile.id == (packetVer22 ? ro::net::MapGameplaySendProfileId::PacketVer22
                                      : ro::net::MapGameplaySendProfileId::PacketVer23)
        && profile.useSkillToId == (packetVer22 ? 0x0072 : 0x0438), "wrong targeted-skill profile");

    CRagConnection* const connection = CRagConnection::instance();
    connection->Disconnect();
    Require(!ReplaySendUseSkillToIdPacket(0x1234, 7, 0x55667788),
        "targeted-skill sender reported success without an open connection");
    {
        LoopbackPeer peer(*connection);
        Require(ReplaySendUseSkillToIdPacket(0x1234, 0x0107, 0x55667788),
            "production targeted-skill sender rejected an open loopback connection");
        const std::vector<u8> expected = packetVer22
            ? std::vector<u8>{0x72, 0, 0, 0, 0, 0, 0x07, 0x01, 0, 0, 0x34, 0x12, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0x88, 0x77, 0x66, 0x55}
            : std::vector<u8>{0x38, 0x04, 0x07, 0x01, 0x34, 0x12, 0x88, 0x77, 0x66, 0x55};
        const std::vector<u8> captured = peer.ReceiveExact(expected.size());
        auto normalized = captured;
        if (packetVer22) {
            std::fill_n(normalized.begin() + 2, 4, 0);
            std::fill_n(normalized.begin() + 8, 2, 0);
            std::fill_n(normalized.begin() + 12, 9, 0);
        }
        Require(normalized == expected && SelectSocket(peer.peer.value, true, false, std::chrono::milliseconds(30)) == 0,
            "production targeted-skill frame differs from selected parser offsets or length");
        std::cout << "{\"case_id\":\"skill_target_production_send\",\"contract_id\":\"PK46.02\",\"fixture_id\":\""
            << fixture << "\",\"captured_packet_hex\":\"" << Hex(captured) << "\",\"outcome\":\"PASS\"}\n";
    }
    connection->Disconnect();
}

void LegacySkillInputReplay()
{
    SetCase("legacy_target_skill_input", "PK46.02", "PK46.02-0113-legacy-skill-target",
        "resolved actor click -> player skill proceed -> game mode sender");
    const auto& profile = ro::net::GetActiveMapGameplaySendProfile();
    Require(profile.id == ro::net::MapGameplaySendProfileId::Legacy && profile.useSkillToId == 0x0113,
        "legacy targeted-skill settings did not select the 0113 sender");

    C3dAttr attr;
    attr.m_width = attr.m_height = 64;
    attr.m_zoom = 10;
    attr.m_cells.resize(64 * 64);
    CWorld world;
    CPlayer player;
    CGameActor target;
    CGameMode mode;
    struct Restore {
        CGameMode& mode;
        CMode* previous = SkillPacketReplayAccess::Current();
        int previousType = SkillPacketReplayAccess::CurrentType();
        ~Restore()
        {
            mode.m_runtimeActors.clear();
            mode.m_world = nullptr;
            SkillPacketReplayAccess::Restore(previous, previousType);
        }
    } restore{mode};

    world.m_attr = &attr;
    world.m_player = &player;
    player.m_stateId = 0;
    player.m_pos = {0, 0, 0};
    target.m_gid = 0x55667788;
    target.m_job = 1002;
    target.m_pos = {5, 0, 0};
    mode.m_world = &world;
    mode.m_runtimeActors.emplace(target.m_gid, &target);
    SkillPacketReplayAccess::SetCurrent(&mode);

    auto& connection = *CRagConnection::instance();
    connection.Disconnect();
    LoopbackPeer peer(connection);
    mode.m_skillUseInfo = {19, 7, 5, 2};
    Require(ReplayTrySourceSkillOnActor(mode, &target, false, false, false)
        && mode.m_hasSkillChase && mode.m_skillChaseTargetGid == target.m_gid,
        "actor input did not arm the legacy targeted skill");
    Require(SelectSocket(peer.peer.value, true, false, std::chrono::milliseconds(20)) == 0,
        "actor input emitted a request before the pending skill was processed");
    const u32 now = GetTickCount();
    ReplayPumpSkillChaseAt(mode, now);
    const std::vector<u8> expected{0x13, 0x01, 7, 0, 19, 0, 0x88, 0x77, 0x66, 0x55};
    const auto captured = peer.ReceiveExact(expected.size());
    Require(captured == expected && !mode.m_hasSkillChase && player.m_proceedType.type == 0,
        "legacy targeted-skill send differed from the historical layout or retained its proceed");
    ReplayPumpSkillChaseAt(mode, now + 1);
    Require(SelectSocket(peer.peer.value, true, false, std::chrono::milliseconds(30)) == 0,
        "legacy targeted skill sent extra bytes or repeated its request");
    std::cout << "{\"case_id\":\"legacy_target_skill_input\",\"contract_id\":\"PK46.02\","
        "\"captured_packet_hex\":\"" << Hex(captured) << "\",\"outcome\":\"PASS\"}\n";

    SetCase("legacy_ground_skill_input", "PK46.02", "PK46.02-0116-legacy-skill-ground",
        "resolved ground click -> player skill proceed -> game mode sender");
    mode.GetClientCoor(32, 33, player.m_pos.x, player.m_pos.z);
    mode.m_skillUseInfo = {89, 3, 5, 1};
    Require(ReplayRequestPendingGroundSkill(mode, 32, 33, false)
        && player.m_proceedType.type == 4,
        "ground input did not arm the legacy skill");
    ReplayPumpSkillChaseAt(mode, now + 2);
    const std::vector<u8> expectedGround{0x16, 0x01, 3, 0, 89, 0, 32, 0, 33, 0};
    const auto capturedGround = peer.ReceiveExact(expectedGround.size());
    Require(capturedGround == expectedGround && player.m_proceedType.type == 0,
        "legacy ground-skill send differed from the historical layout or retained its proceed");
    ReplayPumpSkillChaseAt(mode, now + 3);
    Require(SelectSocket(peer.peer.value, true, false, std::chrono::milliseconds(30)) == 0,
        "legacy ground skill sent extra bytes or repeated its request");
    std::cout << "{\"case_id\":\"legacy_ground_skill_input\",\"contract_id\":\"PK46.02\","
        "\"captured_packet_hex\":\"" << Hex(capturedGround) << "\",\"outcome\":\"PASS\"}\n";
    connection.Disconnect();
}

void TakeItemProductionSendReplay(bool legacy = false)
{
    using ro::net::MapGameplaySendProfileId;
    const char* fixtureId = legacy ? "PK46.02-009f-legacy-take-item" : "PK46.02-00f5-packetver23-take-item";
    SetCase("take_item_production_send", "PK46.02", fixtureId,
        "SendTakeItemRequestPacket -> BuildActiveTakeItemPacket -> CRagConnection::SendPacket");
    const ro::net::MapGameplaySendProfile& profile = ro::net::GetActiveMapGameplaySendProfile();
    Require(profile.id == (legacy ? MapGameplaySendProfileId::Legacy : MapGameplaySendProfileId::PacketVer23)
        && profile.takeItem == (legacy ? 0x009f : 0x00f5), "take-item replay selected the wrong gameplay profile");

    CRagConnection* const connection = CRagConnection::instance();
    connection->Disconnect();
    Require(!ReplaySendTakeItemRequestPacket(0), "take-item sender accepted object ID zero");
    Require(!ReplaySendTakeItemRequestPacket(0x11223344),
        "take-item sender reported success without an open connection");
    {
        LoopbackPeer peer(*connection);
        Require(ReplaySendTakeItemRequestPacket(0x11223344),
            "production take-item sender rejected an open loopback connection");
        const std::vector<u8> expected = legacy
            ? std::vector<u8>{0x9f, 0, 0x44, 0x33, 0x22, 0x11}
            : std::vector<u8>{0xf5, 0, 0, 0, 0x44, 0x33, 0x22, 0x11};
        const std::vector<u8> captured = peer.ReceiveExact(expected.size());
        Require(captured == expected && SelectSocket(peer.peer.value, true, false, std::chrono::milliseconds(25)) == 0,
            "production take-item sender did not emit the registered frame");
        std::cout << "{\"case_id\":\"take_item_production_send\",\"contract_id\":\"PK46.02\",\"fixture_id\":\""
            << fixtureId << "\",\"captured_packet_hex\":\"" << Hex(captured) << "\",\"outcome\":\"PASS\"}\n";
    }
    connection->Disconnect();
}

bool ReplaySendChangeDirectionPacket(u8 headDir, u8 dir);

void ChangeDirectionProductionSendReplay(bool legacy = false)
{
    using ro::net::MapGameplaySendProfileId;
    const char* fixture = legacy ? "legacy-009b-changedir" : "PK01.02-final-0085-changedir";
    const u8 opcode = legacy ? 0x9b : 0x85;
    const size_t headDirOffset = legacy ? 2 : 7;
    const size_t dirOffset = legacy ? 4 : 10;
    const size_t frameSize = dirOffset + 1;
    SetCase("change_direction_production_send", "PK46.02", fixture,
        "TryRequestChangeDirFromScreenPoint -> SendChangeDirRequestPacket -> CRagConnection::SendPacket");
    const ro::net::MapGameplaySendProfile& profile = ro::net::GetActiveMapGameplaySendProfile();
    Require(profile.id == (legacy ? MapGameplaySendProfileId::Legacy : MapGameplaySendProfileId::PacketVer23)
        && profile.changeDir == opcode, "direction replay selected the wrong gameplay profile");
    CRagConnection* const connection = CRagConnection::instance();
    connection->Disconnect();
    Require(!ReplaySendChangeDirectionPacket(0x23, 6), "change-direction sender reported success without an open connection");
    LoopbackPeer peer(*connection);
    Require(ReplaySendChangeDirectionPacket(0x23, 6), "production change-direction sender rejected an open loopback connection");
    const auto captured = peer.ReceiveExact(frameSize);
    Require(captured[0] == opcode && captured[1] == 0 && captured[headDirOffset] == 0x23
        && captured[headDirOffset + 1] == 0 && captured[dirOffset] == 6
        && SelectSocket(peer.peer.value, true, false, std::chrono::milliseconds(25)) == 0,
        "production direction frame differs from the profile registry");
    connection->Disconnect();
    std::cout << "{\"case_id\":\"change_direction_production_send\",\"contract_id\":\"PK46.02\",\"fixture_id\":\""
        << fixture << "\",\"captured_packet_hex\":\"" << Hex(captured) << "\",\"length\":" << frameSize
        << ",\"head_dir_offset\":" << headDirOffset << ",\"dir_offset\":" << dirOffset
        << ",\"closed_connection_rejected\":true,\"outcome\":\"PASS\"}\n";
}

void CartOffProductionSendReplay()
{
    SetCase("cart_off_production_send", "PK46.02", "PK01.02-final-012a-removeoption",
        "UIEquipWnd::SendMsg(kButtonIdRemoveOption) -> CGameMode::OnMessage -> RequestCartOff -> BuildActiveCartOffPacket -> CRagConnection::SendPacket");
    const ro::net::MapGameplaySendProfile& profile = ro::net::GetActiveMapGameplaySendProfile();
    Require(profile.id == ro::net::MapGameplaySendProfileId::PacketVer23 && profile.cartOff == 0x012A,
        "replay fixture requires the default PacketVer23 cart-off profile");
    CPlayer player;
    CWorld world;
    CGameMode mode;
    player.m_gid = 0x12345678u;
    player.m_isPc = 1;
    player.m_job = 7;
    world.m_player = &player;
    mode.m_world = &world;
    UIEquipWnd equipment;
    struct RestoreCartOff {
        CGameMode& mode;
        CMode* previousMode = SkillPacketReplayAccess::Current();
        int previousModeType = SkillPacketReplayAccess::CurrentType();
        bool hadCart = IsKnownLocalCartActive();
        ro::commerce::State commerce = ro::commerce::state;
        std::vector<UIChatEvent> notices = g_windowMgr.GetChatEvents();
        ~RestoreCartOff()
        {
            mode.m_world = nullptr;
            SkillPacketReplayAccess::Restore(previousMode, previousModeType);
            PrimeLocalCartStateFromEffectState(hadCart ? 8 : 0);
            ro::commerce::state = std::move(commerce);
            g_windowMgr.ClearChatEvents();
            for (const auto& notice : notices) {
                g_windowMgr.PushChatEvent(notice.text.c_str(), notice.color, notice.channel, notice.tick, notice.source);
            }
        }
    } restore{mode};
    SkillPacketReplayAccess::SetCurrent(&mode);
    ro::commerce::Reset();
    TestConnection incoming;
    CGameModePacketRouter router;
    RegisterDefaultGameModePacketHandlers(router);
    const auto dispatch = [&](const std::vector<u8>& frame) {
        Require(incoming.QueueBytes(frame)
            && ProcessGameModePacketLoop(mode, incoming, router, 1).packetsDispatched == 1,
            "Remove Option response did not dispatch through the production packet loop");
    };
    constexpr u8 cart = 0x08;
    constexpr u8 riding = 0x20;
    const auto option = [&](u8 flags) {
        dispatch({0x29, 2, 0x78, 0x56, 0x34, 0x12, 0, 0, 0, 0, flags, 0, 0, 0, 0});
    };
    option(cart | riding);
    ro::commerce::state.cart.visible = true;
    ITEM_INFO item{};
    item.SetItemId(501);
    item.m_itemIndex = 42;
    item.m_num = 2;
    ro::commerce::state.cartItems.emplace(item.m_itemIndex, item);
    Require(player.m_effectState == (cart | riding) && ro::commerce::state.hasCart,
        "mounted cart baseline did not load from the selected option packet");
    g_windowMgr.ClearChatEvents();
    constexpr int removeOptionButton = 138;
    const auto removeOption = [&] { return equipment.SendMsg(nullptr, 6, removeOptionButton, 0, 0); };
    CRagConnection* const connection = CRagConnection::instance();
    connection->Disconnect();
    Require(!removeOption(), "Remove Option reported success without an open connection");
    const auto& notices = g_windowMgr.GetChatEvents();
    Require(notices.size() == 1 && notices.front().text == "The Remove Option request could not be sent."
        && notices.front().channel == 6 && ro::commerce::state.hasCart && ro::commerce::state.cart.visible,
        "failed Remove Option did not report the failure or preserved the wrong cart state");
    LoopbackPeer peer(*connection);
    Require(removeOption(), "Remove Option could not retry after reconnect");
    const std::vector<u8> captured = peer.ReceiveExact(2);
    Require(captured.size() == 2 && captured[0] == 0x2A && captured[1] == 0x01,
        "production cart-off sender did not emit the selected server's 0x012A two-byte frame");
    Require(g_windowMgr.GetChatEvents().size() == 1 && ro::commerce::state.hasCart && ro::commerce::state.cart.visible,
        "successful request changed cart state or posted a second notice before the server result");

    // pc_setoption emits the option update before any cart clear. The mounted
    // branch preserves the cart bits, so it leaves the cart and its items in place.
    option(cart);
    Require(player.m_effectState == cart && ro::commerce::state.hasCart
        && ro::commerce::state.cart.visible && ro::commerce::state.cartItems.count(42) == 1,
        "dismount response removed the cart along with the riding option");
    Require(removeOption() && peer.ReceiveExact(2) == captured && player.m_effectState == cart,
        "cart-only Remove Option did not preserve the cart until its response");
    option(0);
    Require(!player.m_effectState && !IsKnownLocalCartActive() && !ro::commerce::state.hasCart,
        "cart-only option response retained cart presence");
    dispatch({0x2b, 1});
    Require(ro::commerce::state.cartItems.empty() && !ro::commerce::state.cart.visible
        && !ro::commerce::state.hasCart && !player.m_effectState && g_windowMgr.GetChatEvents().size() == 1,
        "cart clear after the option update left stale cart UI or posted a send failure");
    connection->Disconnect();
    std::cout << "{\"case_id\":\"cart_off_production_send\",\"contract_id\":\"PK46.02\",\"fixture_id\":\"PK01.02-final-012a-removeoption\",\"captured_packet_hex\":\"" << Hex(captured) << "\",\"outcome\":\"PASS\"}" << std::endl;
}

bool ReplayRequestNpcCloseDialog(u32 npcId);

void NpcCloseDialogProductionSendReplay()
{
    SetCase("npc_close_dialog_production_send", "PK46.02", "PK01.02-final-0146-npc-close-clicked",
        "UISayDialogWnd/UINpcInputWnd -> GameMsg_RequestNpcCloseDialog -> RequestNpcCloseDialog -> CRagConnection::SendPacket");
    CRagConnection* const connection = CRagConnection::instance();
    connection->Disconnect();
    Require(!ReplayRequestNpcCloseDialog(0x11223344), "NPC close sender reported success without an open connection");
    LoopbackPeer peer(*connection);
    Require(!ReplayRequestNpcCloseDialog(0), "NPC close sender accepted a zero NPC ID");
    Require(SelectSocket(peer.peer.value, true, false, std::chrono::milliseconds(50)) == 0,
        "zero-ID NPC close unexpectedly emitted bytes");
    Require(ReplayRequestNpcCloseDialog(0x11223344), "production NPC close sender rejected an open loopback connection");
    const std::vector<u8> captured = peer.ReceiveExact(6);
    Require(captured.size() == 6 && captured[0] == 0x46 && captured[1] == 0x01
        && captured[2] == 0x44 && captured[3] == 0x33 && captured[4] == 0x22 && captured[5] == 0x11,
        "production NPC close sender bytes differ from the selected six-byte server frame");
    connection->Disconnect();
    std::cout << "{\"case_id\":\"npc_close_dialog_production_send\",\"contract_id\":\"PK46.02\",\"fixture_id\":\"PK01.02-final-0146-npc-close-clicked\",\"captured_packet_hex\":\"" << Hex(captured) << "\",\"zero_id_rejected\":true,\"outcome\":\"PASS\"}" << std::endl;
}

bool ReplayRequestIncreaseStatus(u16 statusId);

void StatusIncreaseProductionSendReplay()
{
    SetCase("status_increase_production_send", "PK46.02", "PK01.02-final-00bb-statusup",
        "UIStatusWnd -> GameMsg_RequestIncreaseStatus -> RequestIncreaseStatus -> CRagConnection::SendPacket");
    CRagConnection* const connection = CRagConnection::instance();
    connection->Disconnect();
    Require(!ReplayRequestIncreaseStatus(13), "status sender reported success without an open connection");
    LoopbackPeer peer(*connection);
    Require(!ReplayRequestIncreaseStatus(12) && !ReplayRequestIncreaseStatus(19),
        "status sender accepted an ID outside the server enum range");
    Require(SelectSocket(peer.peer.value, true, false, std::chrono::milliseconds(50)) == 0,
        "invalid status ID unexpectedly emitted bytes");
    Require(ReplayRequestIncreaseStatus(13) && ReplayRequestIncreaseStatus(18),
        "production status sender rejected an open loopback connection");
    const std::vector<u8> captured = peer.ReceiveExact(10);
    const std::vector<u8> expected{0xBB,0x00,0x0D,0x00,0x01, 0xBB,0x00,0x12,0x00,0x01};
    Require(captured == expected,
        "production status sender bytes differ from the selected five-byte server frames");
    CGameMode mode;
    CWorld world;
    CPlayer player;
    world.m_player = &player;
    mode.m_world = &world;
    const int oldPoints = g_session.GetStatusPoints();
    const int oldCost = g_session.m_standardStr;
    const int oldBonus = g_session.m_plusStr;
    if (!g_session.GetSelectedCharacterInfo()) g_session.SetSelectedCharacterAppearance({});
    const auto oldMapStatBases = g_session.m_mapPrimaryStatBases;
    auto* character = g_session.GetMutableSelectedCharacterInfo();
    const u8 oldStrength = character ? character->Str : 0;
    g_session.SetStatusPoints(12);
    g_session.m_standardStr = 5;
    g_session.m_plusStr = 3;
    player.m_Str = 42;
    TestConnection input;
    CGameModePacketRouter router;
    RegisterDefaultGameModePacketHandlers(router);
    const auto reply = [&](const std::vector<u8>& bytes) {
        Require(input.QueueBytes(bytes) && ProcessGameModePacketLoop(mode, input, router, 1).packetsDispatched == 1,
            "stat result did not reach the production router");
    };
    reply({0xbc, 0, 13, 0, 0, 0});
    Require(player.m_Str == 42 && g_session.GetStatusPoints() == 12 && g_session.m_standardStr == 5,
        "refused stat increase changed the stat, points or cost");
    reply({0xbe, 0, 32, 0, 6});
    reply({0xb0, 0, 9, 0, 7, 0, 0, 0});
    reply({0xbc, 0, 13, 0, 1, 40});
    Require(player.m_Str == 43 && g_session.GetStatusPoints() == 7 && g_session.m_standardStr == 6,
        "stat success did not apply the server cost, points and base stat");
    reply({0xbc, 0, 13, 0, 1, 255});
    reply({0x41, 0x01, 13, 0, 0, 0, 0x04, 0x01, 0, 0, 3, 0, 0, 0});
    Require(player.m_Str == 263, "full-width stat update did not replace the capped acknowledgment");
    UIStatusWnd status;
    status.SetShow(1);
    UIStatusWnd::DisplayData display;
    reply({0xbc, 0, 13, 0, 1, 255});
    Require(status.GetDisplayDataForQt(&display) && display.baseStats[0] == 260 && display.plusStats[0] == 3
        && character->Str == 255 && player.m_Str == 263,
        "capped acknowledgement replaced the full-width status display or actor total");
    reply(Unhex("41010d00000064000000f9ffffff"));
    Require(player.m_Str == 93 && g_session.m_plusStr == -7 && (!character || character->Str == 100),
        "signed 0141 bonus did not reach the selected character and actor");
    Require(status.GetDisplayDataForQt(&display) && display.baseStats[0] == 100 && display.plusStats[0] == -7,
        "status display lost the signed 0141 bonus or retained the previous base");
    const auto oversized = Unhex("41010d000000010000000000000000");
    Require(router.Dispatch(mode, {0x0141, 15, oversized.data()}), "0141 stat route missing");
    reply(Unhex("41017f0000000100000000000000"));
    Require(player.m_Str == 93 && g_session.m_plusStr == -7 && (!character || character->Str == 100)
        && g_session.GetStatusPoints() == 7 && g_session.m_standardStr == 6,
        "malformed or unknown 0141 changed the strength, points or cost");
    UIStatusWnd::QtButtonDisplay increaseStr;
    reply({0xbc, 0, 13, 0, 1, 99});
    Require(character && character->Str == 99 && status.GetQtIncrementButtonDisplayForQt(0, &increaseStr)
        && increaseStr.visible && increaseStr.active,
        "legacy stat cap hid an affordable server-authorized increase at base 99");
    reply({0xbe, 0, 32, 0, 8});
    Require(status.GetQtIncrementButtonDisplayForQt(0, &increaseStr) && !increaseStr.active,
        "increase button ignored the server cost and unspent points");
    reply({0xbe, 0, 32, 0, 0});
    reply({0xbc, 0, 13, 0, 1, 100});
    Require(character->Str == 100 && status.GetQtIncrementButtonDisplayForQt(0, &increaseStr) && !increaseStr.active,
        "zero server cost did not disable an increase at the configured cap");
    g_session.SetStatusPoints(oldPoints);
    g_session.m_standardStr = oldCost;
    g_session.m_plusStr = oldBonus;
    g_session.m_mapPrimaryStatBases = oldMapStatBases;
    if (character) character->Str = oldStrength;
    mode.m_world = nullptr;
    world.m_player = nullptr;
    connection->Disconnect();
    std::cout << "{\"case_id\":\"status_increase_production_send\",\"contract_id\":\"PK46.02\",\"fixture_id\":\"PK01.02-final-00bb-statusup\",\"captured_packet_hex\":\"" << Hex(captured) << "\",\"invalid_ids_rejected\":true,\"outcome\":\"PASS\"}" << std::endl;
}

bool ReplayRequestNpcNext(u32 npcId);

void NpcNextProductionSendReplay()
{
    SetCase("npc_next_production_send", "PK46.02", "PK01.02-final-00b9-npc-next-clicked",
        "UISayDialogWnd -> GameMsg_RequestNpcNext -> RequestNpcNext -> CRagConnection::SendPacket");
    CRagConnection* const connection = CRagConnection::instance();
    connection->Disconnect();
    Require(!ReplayRequestNpcNext(0x11223344), "NPC next sender reported success without an open connection");
    LoopbackPeer peer(*connection);
    Require(!ReplayRequestNpcNext(0), "NPC next sender accepted a zero NPC ID");
    Require(SelectSocket(peer.peer.value, true, false, std::chrono::milliseconds(50)) == 0,
        "zero-ID NPC next unexpectedly emitted bytes");
    Require(ReplayRequestNpcNext(0x11223344), "production NPC next sender rejected an open loopback connection");
    const std::vector<u8> captured = peer.ReceiveExact(6);
    Require(captured.size() == 6 && captured[0] == 0xB9 && captured[1] == 0x00
        && captured[2] == 0x44 && captured[3] == 0x33 && captured[4] == 0x22 && captured[5] == 0x11,
        "production NPC next sender bytes differ from the selected six-byte server frame");
    connection->Disconnect();
    std::cout << "{\"case_id\":\"npc_next_production_send\",\"contract_id\":\"PK46.02\",\"fixture_id\":\"PK01.02-final-00b9-npc-next-clicked\",\"captured_packet_hex\":\"" << Hex(captured) << "\",\"zero_id_rejected\":true,\"outcome\":\"PASS\"}" << std::endl;
}

bool ReplayRequestNpcInputNumber(u32 npcId, s32 value);

void NpcInputNumberProductionSendReplay()
{
    SetCase("npc_input_number_production_send", "PK46.02", "PK01.02-final-0143-npc-amount-input",
        "UINpcInputWnd -> GameMsg_RequestNpcInputNumber -> RequestNpcInputNumber -> CRagConnection::SendPacket");
    CRagConnection* const connection = CRagConnection::instance();
    connection->Disconnect();
    Require(!ReplayRequestNpcInputNumber(0x11223344, 12345),
        "NPC number sender reported success without an open connection");
    LoopbackPeer peer(*connection);
    Require(!ReplayRequestNpcInputNumber(0, 12345), "NPC number sender accepted a zero NPC ID");
    Require(SelectSocket(peer.peer.value, true, false, std::chrono::milliseconds(50)) == 0,
        "zero-ID NPC number request unexpectedly emitted bytes");
    Require(ReplayRequestNpcInputNumber(0x11223344, (std::numeric_limits<s32>::max)())
        && ReplayRequestNpcInputNumber(0x11223344, (std::numeric_limits<s32>::min)()),
        "production NPC number sender rejected an open loopback connection");
    const std::vector<u8> captured = peer.ReceiveExact(20);
    const std::vector<u8> expected{
        0x43,0x01,0x44,0x33,0x22,0x11,0xFF,0xFF,0xFF,0x7F,
        0x43,0x01,0x44,0x33,0x22,0x11,0x00,0x00,0x00,0x80};
    Require(captured == expected,
        "production NPC number sender bytes differ from the independent signed-boundary fixtures");

    CGameMode mode;
    CWorld world;
    CGameActor npc;
    npc.m_gid = 0x11223344;
    world.RegisterActor(&npc);
    mode.m_world = &world;
    auto* oldMode = SkillPacketReplayAccess::Current();
    const int oldModeType = SkillPacketReplayAccess::CurrentType();
    SkillPacketReplayAccess::SetCurrent(&mode);
    CGameModePacketRouter router;
    RegisterDefaultGameModePacketHandlers(router);
    TestConnection input;
    auto receive = [&](const std::vector<u8>& frame) {
        Require(input.QueueBytes(frame) && ProcessGameModePacketLoop(mode, input, router, 1).packetsDispatched == 1,
            "NPC number prompt did not reach the production router");
    };
    const auto prompt = Unhex("420144332211");
    receive(prompt);
    auto* wnd = g_windowMgr.m_npcInputWnd;
    Require(wnd && wnd->GetNpcId() == npc.m_gid && wnd->GetInputMode() == UINpcInputWnd::InputMode::Number
        && mode.m_lastNaid == npc.m_gid, "valid number prompt did not select the announced NPC");
    wnd->GetEditCtrl()->SetText("2147483648");
    receive(Unhex("420155332211"));
    auto oversized = prompt;
    oversized.push_back(0);
    Require(router.Dispatch(mode, {0x0142, 7, oversized.data()})
        && g_windowMgr.m_npcInputWnd == wnd && wnd->GetNpcId() == npc.m_gid
        && std::string(wnd->GetInputText()) == "2147483648" && mode.m_lastNaid == npc.m_gid,
        "invalid or unresolved prompt replaced the active NPC input");
    wnd->HandleKeyDown(VK_RETURN);
    Require(wnd->GetNpcId() == npc.m_gid && std::string(wnd->GetInputText()) == "2147483648"
        && SelectSocket(peer.peer.value, true, false, std::chrono::milliseconds(50)) == 0,
        "numeric overflow sent a wrapped reply or discarded the prompt");
    wnd->GetEditCtrl()->SetText("2147483647");
    wnd->HandleKeyDown(VK_RETURN);
    Require(peer.ReceiveExact(10) == Unhex("430144332211ffffff7f") && wnd->GetNpcId() == 0,
        "valid maximum input did not send its NPC reply and close the prompt");
    receive(prompt);
    wnd->GetEditCtrl()->SetText("0");
    world.UnregisterActor(&npc);
    wnd->HandleKeyDown(VK_RETURN);
    Require(wnd->GetNpcId() == npc.m_gid && SelectSocket(peer.peer.value, true, false, std::chrono::milliseconds(50)) == 0,
        "number reply was sent after the prompt's NPC disappeared");
    world.RegisterActor(&npc);
    wnd->HandleKeyDown(VK_RETURN);
    Require(peer.ReceiveExact(10) == Unhex("43014433221100000000") && wnd->GetNpcId() == 0,
        "valid zero input could not be retried after the NPC was announced again");
    g_windowMgr.DeleteWindow(wnd);
    world.UnregisterActor(&npc);
    mode.m_world = nullptr;
    SkillPacketReplayAccess::Restore(oldMode, oldModeType);
    connection->Disconnect();
    std::cout << "{\"case_id\":\"npc_input_number_production_send\",\"contract_id\":\"PK46.02\",\"fixture_id\":\"PK01.02-final-0143-npc-amount-input\",\"captured_packet_hex\":\"" << Hex(captured) << "\",\"zero_id_rejected\":true,\"outcome\":\"PASS\"}" << std::endl;
}

bool ReplayRequestNpcInputString(u32 npcId, const char* text);

void NpcInputStringProductionSendReplay()
{
    SetCase("npc_input_string_production_send", "PK46.02", "PK01.02-final-01d5-npc-string-input",
        "UINpcInputWnd -> GameMsg_RequestNpcInputString -> RequestNpcInputString -> CRagConnection::SendPacket");
    CRagConnection* const connection = CRagConnection::instance();
    connection->Disconnect();
    Require(!ReplayRequestNpcInputString(0x11223344, "Hi"),
        "NPC string sender reported success without an open connection");
    LoopbackPeer peer(*connection);
    const std::string oversized(65527, 'x');
    Require(!ReplayRequestNpcInputString(0, "Hi")
        && !ReplayRequestNpcInputString(0x11223344, nullptr)
        && !ReplayRequestNpcInputString(0x11223344, "")
        && !ReplayRequestNpcInputString(0x11223344, oversized.c_str()),
        "NPC string sender accepted an invalid ID/text or a packet length above u16");
    Require(SelectSocket(peer.peer.value, true, false, std::chrono::milliseconds(50)) == 0,
        "rejected NPC string input unexpectedly emitted bytes");
    Require(ReplayRequestNpcInputString(0x11223344, "Hi"),
        "production NPC string sender rejected an open loopback connection");
    const std::vector<u8> captured = peer.ReceiveExact(11);
    const std::vector<u8> expected{0xD5,0x01,0x0B,0x00,0x44,0x33,0x22,0x11,0x48,0x69,0x00};
    Require(captured == expected,
        "production NPC string sender bytes differ from the independent variable-frame fixture");

    const int savedCodePage = g_codePage;
    g_codePage = 950;
    std::string boundary;
    for (int i = 0; i < 35; ++i) {
        boundary += "\xe4\xb8\xad"; // U+4E2D, encoded A4 A4 in CP950.
    }
    const bool rejected = !ReplayRequestNpcInputString(0x11223344, (boundary + "x").c_str());
    const bool accepted = ReplayRequestNpcInputString(0x11223344, boundary.c_str());
    g_codePage = savedCodePage;
    Require(rejected && accepted, "NPC string limit did not count encoded CP950 bytes");
    auto encodedExpected = std::vector<u8>{0xd5, 0x01, 79, 0, 0x44, 0x33, 0x22, 0x11};
    encodedExpected.insert(encodedExpected.end(), 70, 0xa4);
    encodedExpected.push_back(0);
    Require(peer.ReceiveExact(79) == encodedExpected,
        "NPC input did not send the exact encoded 70-byte boundary and terminator");
    connection->Disconnect();
    std::cout << "{\"case_id\":\"npc_input_string_production_send\",\"contract_id\":\"PK46.02\",\"fixture_id\":\"PK01.02-final-01d5-npc-string-input\",\"captured_packet_hex\":\"" << Hex(captured) << "\",\"invalid_and_oversize_rejected\":true,\"outcome\":\"PASS\"}" << std::endl;
}

bool ReplayRequestNpcContact(u32 npcId);

void NpcContactProductionSendReplay()
{
    SetCase("npc_contact_production_send", "PK46.02", "PK01.02-final-0090-contactnpc",
        "TryRequestNpcTalkFromScreenPoint -> RequestNpcContact -> CRagConnection::SendPacket");
    CRagConnection* const connection = CRagConnection::instance();
    connection->Disconnect();
    Require(!ReplayRequestNpcContact(0x11223344),
        "NPC contact sender reported success without an open connection");
    LoopbackPeer peer(*connection);
    Require(!ReplayRequestNpcContact(0), "NPC contact sender accepted a zero NPC ID");
    Require(SelectSocket(peer.peer.value, true, false, std::chrono::milliseconds(50)) == 0,
        "zero-ID NPC contact unexpectedly emitted bytes");
    Require(ReplayRequestNpcContact(0x11223344),
        "production NPC contact sender rejected an open loopback connection");
    const std::vector<u8> captured = peer.ReceiveExact(7);
    const std::vector<u8> expected{0x90,0x00,0x44,0x33,0x22,0x11,0x01};
    Require(captured == expected,
        "production NPC contact sender bytes differ from the selected seven-byte server frame");
    connection->Disconnect();
    std::cout << "{\"case_id\":\"npc_contact_production_send\",\"contract_id\":\"PK46.02\",\"fixture_id\":\"PK01.02-final-0090-contactnpc\",\"captured_packet_hex\":\"" << Hex(captured) << "\",\"zero_id_rejected\":true,\"outcome\":\"PASS\"}" << std::endl;
}

bool ReplayRequestNpcMenuSelection(u32 npcId, u8 choice);

void NpcMenuSelectionProductionSendReplay()
{
    SetCase("npc_menu_selection_production_send", "PK46.02", "PK01.02-final-00b8-npc-selectmenu",
        "UINpcMenuWnd -> GameMsg_RequestNpcSelectMenu -> RequestNpcMenuSelection -> CRagConnection::SendPacket");
    CRagConnection* const connection = CRagConnection::instance();
    connection->Disconnect();
    Require(!ReplayRequestNpcMenuSelection(0x11223344, 3),
        "NPC menu sender reported success without an open connection");
    LoopbackPeer peer(*connection);
    Require(!ReplayRequestNpcMenuSelection(0, 3) && !ReplayRequestNpcMenuSelection(0x11223344, 0),
        "NPC menu sender accepted a zero NPC ID or zero choice");
    Require(SelectSocket(peer.peer.value, true, false, std::chrono::milliseconds(50)) == 0,
        "rejected NPC menu selection unexpectedly emitted bytes");
    Require(ReplayRequestNpcMenuSelection(0x11223344, 3),
        "production NPC menu sender rejected an open loopback connection");
    const std::vector<u8> captured = peer.ReceiveExact(7);
    const std::vector<u8> expected{0xB8,0x00,0x44,0x33,0x22,0x11,0x03};
    Require(captured == expected,
        "production NPC menu sender bytes differ from the selected seven-byte server frame");
    connection->Disconnect();
    std::cout << "{\"case_id\":\"npc_menu_selection_production_send\",\"contract_id\":\"PK46.02\",\"fixture_id\":\"PK01.02-final-00b8-npc-selectmenu\",\"captured_packet_hex\":\"" << Hex(captured) << "\",\"invalid_input_rejected\":true,\"outcome\":\"PASS\"}" << std::endl;
}

bool ReplayRequestReturnToSavePoint();

void ReturnToSavePointProductionSendReplay()
{
    SetCase("return_save_point_production_send", "PK46.02", "PK01.02-final-00b2-restart-savepoint",
        "UIChooseWnd -> GameMsg_RequestReturnToSavePoint -> RequestReturnToSavePoint -> CRagConnection::SendPacket");
    CRagConnection* const connection = CRagConnection::instance();
    connection->Disconnect();
    Require(!ReplayRequestReturnToSavePoint(),
        "return-to-save-point sender reported success without an open connection");
    LoopbackPeer peer(*connection);
    Require(ReplayRequestReturnToSavePoint(),
        "production return-to-save-point sender rejected an open loopback connection");
    const std::vector<u8> captured = peer.ReceiveExact(3);
    const std::vector<u8> expected{0xB2,0x00,0x00};
    Require(captured == expected,
        "production return-to-save-point sender bytes differ from the selected three-byte server frame");
    connection->Disconnect();
    std::cout << "{\"case_id\":\"return_save_point_production_send\",\"contract_id\":\"PK46.02\",\"fixture_id\":\"PK01.02-final-00b2-restart-savepoint\",\"captured_packet_hex\":\"" << Hex(captured) << "\",\"outcome\":\"PASS\"}" << std::endl;
}

bool ReplayRequestUpgradeSkillLevel(u16 skillId);

void SkillUpgradeProductionSendReplay(bool legacy = false)
{
    const char* fixture = legacy ? "legacy-0112-skillup" : "PK01.02-final-0112-skillup";
    SetCase("skill_upgrade_production_send", "PK46.02", fixture,
        "UISkillListWnd/QtSkillTree -> GameMsg_RequestUpgradeSkillLevel -> RequestUpgradeSkillLevel -> CRagConnection::SendPacket");
    const ro::net::MapGameplaySendProfile& profile = ro::net::GetActiveMapGameplaySendProfile();
    Require(profile.id == (legacy ? ro::net::MapGameplaySendProfileId::Legacy
                                  : ro::net::MapGameplaySendProfileId::PacketVer23) && profile.skillUp == 0x0112,
        "skill-up replay selected the wrong gameplay profile");
    CRagConnection* const connection = CRagConnection::instance();
    connection->Disconnect();
    Require(!ReplayRequestUpgradeSkillLevel(0x1234),
        "skill-up sender reported success without an open connection");
    LoopbackPeer peer(*connection);
    Require(!ReplayRequestUpgradeSkillLevel(0), "skill-up sender accepted skill ID zero");
    Require(SelectSocket(peer.peer.value, true, false, std::chrono::milliseconds(50)) == 0,
        "zero-skill request unexpectedly emitted bytes");
    Require(ReplayRequestUpgradeSkillLevel(0x1234),
        "production skill-up sender rejected an open loopback connection");
    const std::vector<u8> captured = peer.ReceiveExact(4);
    const std::vector<u8> expected{0x12,0x01,0x34,0x12};
    Require(captured == expected,
        "production skill-up sender bytes differ from the selected four-byte server frame");
    CGameMode mode;
    auto* previousMode = SkillPacketReplayAccess::Current();
    const int previousType = SkillPacketReplayAccess::CurrentType();
    SkillPacketReplayAccess::SetCurrent(&mode);
    const auto savedSkills = g_session.GetSkillItems();
    auto* character = g_session.GetMutableSelectedCharacterInfo();
    if (!character) {
        g_session.SetSelectedCharacterAppearance({});
        character = g_session.GetMutableSelectedCharacterInfo();
    }
    Require(character != nullptr, "skill upgrade replay could not select its fixture character");
    g_session.ClearSkillItems();
    PLAYER_SKILL_INFO skill{};
    skill.SKID = 28;
    skill.level = 1;
    skill.type = 2;
    skill.m_isValid = 1;
    g_session.SetSkillItem(skill);
    const auto previousPoints = character->jobpoint;
    character->jobpoint = 2;
    Require(mode.SendMsg(CGameMode::GameMsg_RequestUpgradeSkillLevel, 28, 0, 0)
        && peer.ReceiveExact(4) == std::vector<u8>{0x12, 1, 28, 0}
        && mode.m_isReqUpgradeSkillLevel && g_session.GetSkillItemBySkillId(28)
        && g_session.GetSkillItemBySkillId(28)->level == 1,
        "player skill request changed the learned level before server reply");
    TestConnection input;
    CGameModePacketRouter router;
    RegisterDefaultGameModePacketHandlers(router);
    const auto oversized = Unhex("0e011c00070015000c000100");
    Require(router.Dispatch(mode, {0x010E, 12, oversized.data()}), "player skill update route missing");
    Require(input.QueueBytes(Unhex("0e010000070015000c00010e011c00070015000c0002"))
        && ProcessGameModePacketLoop(mode, input, router, 2).packetsDispatched == 2
        && mode.m_isReqUpgradeSkillLevel && g_session.GetSkillItems().size() == 1
        && g_session.GetSkillItemBySkillId(28)->level == 1,
        "invalid skill updates altered learned state or cleared the pending request");
    Require(input.QueueBytes({0x0e, 1, 28, 0, 2, 0, 14, 0, 9, 0, 1,
        0xb0, 0, 12, 0, 1, 0, 0, 0})
        && ProcessGameModePacketLoop(mode, input, router, 2).packetsDispatched == 2,
        "player skill result and skill point update did not reach the production router");
    const auto* learned = g_session.GetSkillItemBySkillId(28);
    Require(!mode.m_isReqUpgradeSkillLevel && learned && learned->level == 2
        && character->jobpoint == 1, "accepted skill result did not update the learned level and points");
    Require(learned->type == 2 && learned->spcost == 14 && learned->attackRange == 9 && learned->upgradable == 1,
        "010E did not apply its wire fields while preserving existing skill type");
    character->jobpoint = previousPoints;
    g_session.ClearSkillItems();
    for (const auto& saved : savedSkills) g_session.SetSkillItem(saved);
    SkillPacketReplayAccess::Restore(previousMode, previousType);
    connection->Disconnect();
    std::cout << "{\"case_id\":\"skill_upgrade_production_send\",\"contract_id\":\"PK46.02\",\"fixture_id\":\"" << fixture << "\",\"captured_packet_hex\":\"" << Hex(captured) << "\",\"zero_skill_rejected\":true,\"outcome\":\"PASS\"}" << std::endl;
}

bool ReplayRequestIdentifyInventoryItem(s16 itemIndex);

void IdentifyItemCancelProductionSendReplay()
{
    SetCase("identify_item_cancel_production_send", "PK46.02", "PK01.02-final-0178-item-identify",
        "UIItemIdentifyWnd::CancelSelection -> GameMsg_RequestIdentifyInventoryItem(-1) -> RequestIdentifyInventoryItem -> CRagConnection::SendPacket");
    const ro::net::MapGameplaySendProfile& profile = ro::net::GetActiveMapGameplaySendProfile();
    Require(profile.id == ro::net::MapGameplaySendProfileId::PacketVer23 && profile.itemIdentify == 0x0178,
        "replay fixture requires the default PacketVer23 item-identify profile");
    CRagConnection* const connection = CRagConnection::instance();
    connection->Disconnect();
    Require(!ReplayRequestIdentifyInventoryItem(-1),
        "identify-cancel sender reported success without an open connection");
    LoopbackPeer peer(*connection);
    Require(ReplayRequestIdentifyInventoryItem(-1),
        "production identify-cancel sender rejected an open loopback connection");
    const std::vector<u8> captured = peer.ReceiveExact(4);
    const std::vector<u8> expected{0x78,0x01,0xFF,0xFF};
    Require(captured == expected,
        "production identify-cancel sender bytes differ from the selected four-byte server frame");
    connection->Disconnect();
    std::cout << "{\"case_id\":\"identify_item_cancel_production_send\",\"contract_id\":\"PK46.02\",\"fixture_id\":\"PK01.02-final-0178-item-identify\",\"captured_packet_hex\":\"" << Hex(captured) << "\",\"cancel_index_signed_minus_one\":true,\"outcome\":\"PASS\"}" << std::endl;
}

void IdentifyItemSelectionProductionSendReplay()
{
    SetCase("identify_item_selection_production_send", "PK46.02", "PK01.02-final-0178-item-identify",
        "UIItemIdentifyWnd::SubmitSelection -> GameMsg_RequestIdentifyInventoryItem -> production sender");
    constexpr unsigned int itemIndex = 101;
    Require(g_session.GetInventoryItemByIndex(itemIndex) == nullptr,
        "identify replay fixture item index is already present");
    ITEM_INFO item{};
    item.m_itemIndex = itemIndex;
    item.m_num = 1;
    item.SetItemId(1201);
    g_session.SetInventoryItem(item);
    CGameMode mode;
    auto* oldMode = SkillPacketReplayAccess::Current();
    const auto oldModeType = SkillPacketReplayAccess::CurrentType();
    SkillPacketReplayAccess::SetCurrent(&mode);
    CGameModePacketRouter router;
    RegisterDefaultGameModePacketHandlers(router);
    const auto dispatch = [&](const std::vector<u8>& bytes) {
        PacketView view{};
        int consumed = 0;
        Require(TryReadPacket(bytes.data(), bytes.size(), view, consumed)
            && consumed == bytes.size() && router.Dispatch(mode, view), "identify packet did not frame and dispatch");
    };
    CRagConnection* const connection = CRagConnection::instance();
    connection->Disconnect();
    dispatch({0x77, 0x01, 6, 0, 0x65, 0});
    auto* chooser = g_windowMgr.m_itemIdentifyWnd;
    UIItemIdentifyWnd::DisplayData display;
    Require(chooser && chooser->GetDisplayDataForQt(&display) && display.rows.size() == 1,
        "valid identify list did not create the chooser and its row");
    const auto row = display.rows.front();
#if RO_PLATFORM_WINDOWS
    ArgbDibSurface surface;
    Require(surface.EnsureSize(chooser->m_x + chooser->m_w, chooser->m_y + chooser->m_h),
        "could not allocate the identify chooser draw target");
    constexpr COLORREF background = RGB(23, 41, 62);
    const int sampleX = row.x + row.width - 5;
    const int sampleY = row.y + row.height - 5;
    Require(SetPixel(surface.GetDC(), sampleX, sampleY, background) != CLR_INVALID,
        "identify chooser row falls outside the draw target");
    chooser->DrawToHdc(surface.GetDC());
    Require(GetPixel(surface.GetDC(), sampleX, sampleY) == RGB(249, 247, 243),
        "native identify chooser did not paint its row into the supplied draw target");
#endif
    chooser->OnLBtnDblClk(row.x + 1, row.y + 1);
    Require(g_windowMgr.m_itemIdentifyWnd == chooser, "identify send failure closed the chooser");

    {
        LoopbackPeer peer(*connection);
        item.SetItemId(1202);
        g_session.SetInventoryItem(item);
        chooser->OnLBtnDblClk(row.x + 1, row.y + 1);
        Require(g_windowMgr.m_itemIdentifyWnd == chooser
            && SelectSocket(peer.peer.value, true, false, std::chrono::milliseconds(30)) == 0,
            "stale identify chooser row submitted a replacement item");
        dispatch({0x77, 0x01, 6, 0, 0x65, 0});
        g_windowMgr.m_itemIdentifyWnd->OnLBtnDblClk(row.x + 1, row.y + 1);
        Require(!g_windowMgr.m_itemIdentifyWnd, "identify chooser stayed open after submission");
        const std::vector<u8> expected{0x78, 0x01, 0x65, 0x00};
        Require(peer.ReceiveExact(expected.size()) == expected,
            "item-identify selection did not emit the selected four-byte frame");
        dispatch({0x79, 0x01, 0x65, 0, 2});
        dispatch({0x77, 0x01, 8, 0, 0x65, 0, 0x65, 0});
        Require(!ReplayRequestIdentifyInventoryItem(itemIndex), "invalid identify packet cleared the outstanding request");
        item.SetItemId(1203);
        g_session.SetInventoryItem(item);
        dispatch({0x79, 0x01, 0x65, 0, 0});
        Require(!g_session.GetInventoryItemByIndex(itemIndex)->m_isIdentified,
            "delayed identify result marked a different item in the submitted slot");
        dispatch({0x79, 0x01, 0x65, 0, 1});
        Require(!g_session.GetInventoryItemByIndex(itemIndex)->m_isIdentified, "identify failure changed inventory");
        dispatch({0x79, 0x01, 0x65, 0, 0});
        Require(g_session.GetInventoryItemByIndex(itemIndex)->m_isIdentified, "unsolicited identify result was lost");
        Require(!ReplayRequestIdentifyInventoryItem(itemIndex), "identified item emitted a selection request");

        g_session.SetInventoryItem(item);
        dispatch({0x77, 0x01, 6, 0, 0x65, 0});
        chooser = g_windowMgr.m_itemIdentifyWnd;
        Require(chooser, "identify chooser did not reopen");
        chooser->OnLBtnDblClk(row.x + 1, row.y + 1);
        Require(peer.ReceiveExact(expected.size()) == expected && !g_windowMgr.m_itemIdentifyWnd,
            "identify request before silent rejection did not send and close");
        Require(!ReplayRequestIdentifyInventoryItem(itemIndex), "outstanding identify request allowed a second send");

        dispatch({0x77, 0x01, 6, 0, 0x65, 0});
        chooser = g_windowMgr.m_itemIdentifyWnd;
        Require(chooser, "new identify menu did not reopen after silent rejection");
        chooser->OnLBtnDblClk(row.x + 1, row.y + 1);
        Require(peer.ReceiveExact(expected.size()) == expected && !g_windowMgr.m_itemIdentifyWnd,
            "new identify menu could not submit after silent rejection");
        dispatch({0x79, 0x01, 0x65, 0, 0});
        Require(g_session.GetInventoryItemByIndex(itemIndex)->m_isIdentified,
            "identify result for the replacement menu did not update inventory");
    }

    connection->Disconnect();
    g_session.RemoveInventoryItem(itemIndex, item.m_num);
    SkillPacketReplayAccess::Restore(oldMode, oldModeType);
    std::cout << "{\"case_id\":\"identify_item_selection_production_send\",\"contract_id\":\"PK46.02\",\"fixture_id\":\"PK01.02-final-0178-item-identify\",\"outcome\":\"PASS\",\"assertions\":\"valid send, malformed replies, slot reuse, failure and unsolicited success\"}" << std::endl;
}

bool ReplayRequestShortcutSlotUse(int slot);
bool ReplayHasPendingSkillUse(const CGameMode& mode);
bool ReplayRequestShortcutSlotUpdate(int absoluteSlotIndex);

void ShortcutKeyListProductionReplay(u16 opcode = 0x02b9, u16 packetSize = 191)
{
    SetCase("shortcut_key_list_production", "PK45.03", "PK45.03-02b9-shortcut-snapshot",
        "fragmented TCP shortcut snapshot -> production router -> session shortcut pages");
    const int previousPage = g_session.GetShortcutPage();
    std::array<SHORTCUT_SLOT, kShortcutSlotCount> previousSlots{};
    for (int index = 0; index < kShortcutSlotCount; ++index) {
        previousSlots[index] = *g_session.GetShortcutSlotByAbsoluteIndex(index);
        g_session.SetShortcutSlotByAbsoluteIndex(index, 0, 501, 7);
    }
    g_session.SetShortcutPage(2);

    CGameMode mode;
    CGameModePacketRouter router;
    RegisterDefaultGameModePacketHandlers(router);
    TestConnection connection;
    LoopbackPeer peer(connection);
    const auto dispatch = [&](const std::vector<u8>& bytes) {
        PacketView packet{};
        int consumed = 0;
        Require(TryReadPacket(bytes.data(), bytes.size(), packet, consumed)
                && consumed == static_cast<int>(bytes.size()) && router.Dispatch(mode, packet),
            "shortcut snapshot did not dispatch as a complete frame");
    };
    const auto checkSlot = [](const SHORTCUT_SLOT* slot, u8 type, u32 id, u16 count) {
        Require(slot && slot->isSkill == type && slot->id == id && slot->count == count,
            "shortcut snapshot slot differs from the expected type, ID, or count");
    };

    Require(ro::net::GetPacketSize(opcode) == packetSize, "incorrect shortcut frame size for the active profile");
    std::vector<u8> snapshot(packetSize);
    snapshot[0] = static_cast<u8>(opcode);
    snapshot[1] = static_cast<u8>(opcode >> 8);
    const auto writeSlot = [&](int index, const std::array<u8, 7>& record) {
        std::copy(record.begin(), record.end(), snapshot.begin() + 2 + index * record.size());
    };
    writeSlot(0, {0, 0x78, 0x56, 0x34, 0x12, 0x43, 0x21});
    writeSlot(8, {1, 0, 0, 0, 0, 0xff, 0xff});
    writeSlot(9, {1, 0x2c, 0x01, 0, 0, 0x34, 0x12});
    writeSlot(26, {1, 0x44, 0x33, 0x22, 0x11, 0x66, 0x55});

    const int split = packetSize - 1;
    peer.Send(std::vector<u8>(snapshot.begin(), snapshot.begin() + split));
    PumpUntilBuffered(connection, split);
    checkSlot(g_session.GetShortcutSlotByAbsoluteIndex(8), 0, 501, 7);
    auto tail = std::vector<u8>(snapshot.begin() + split, snapshot.end());
    std::vector<u8> emptySnapshot(packetSize);
    emptySnapshot[0] = snapshot[0];
    emptySnapshot[1] = snapshot[1];
    tail.insert(tail.end(), emptySnapshot.begin(), emptySnapshot.end());
    peer.Send(tail);
    const auto received = PumpUntilPacket(connection);
    Require(received == snapshot, "shortcut snapshot consumed bytes from its successor");
    dispatch(received);
    Require(g_session.GetShortcutPage() == 2, "shortcut snapshot reset the active page");
    checkSlot(g_session.GetShortcutSlotByVisibleIndex(8), 1, 0x11223344, 0x5566);
    g_session.SetShortcutPage(1);
    checkSlot(g_session.GetShortcutSlotByVisibleIndex(0), 1, 300, 0x1234);
    g_session.SetShortcutPage(0);
    checkSlot(g_session.GetShortcutSlotByVisibleIndex(0), 0, 0x12345678, 0x2143);
    checkSlot(g_session.GetShortcutSlotByVisibleIndex(8), 0, 0, 0);
    checkSlot(g_session.GetShortcutSlotByAbsoluteIndex(17), 0, 0, 0);

    auto malformed = emptySnapshot;
    malformed.push_back(0);
    for (const int length : {packetSize - 1, packetSize + 1}) {
        PacketView packet{};
        packet.packetId = opcode;
        packet.packetLength = static_cast<u16>(length);
        packet.data = malformed.data();
        Require(router.Dispatch(mode, packet), "shortcut handler is missing");
        checkSlot(g_session.GetShortcutSlotByAbsoluteIndex(0), 0, 0x12345678, 0x2143);
    }
    const auto receivedEmpty = PumpUntilPacket(connection);
    Require(receivedEmpty == emptySnapshot, "coalesced empty shortcut snapshot lost alignment");
    dispatch(receivedEmpty);
    for (int index = 0; index < kShortcutSlotCount; ++index) {
        checkSlot(g_session.GetShortcutSlotByAbsoluteIndex(index), 0, 0, 0);
        const auto& slot = previousSlots[index];
        g_session.SetShortcutSlotByAbsoluteIndex(index, slot.isSkill, slot.id, slot.count);
    }
    g_session.SetShortcutPage(previousPage);
}

void ShortcutSlotUpdateProductionSendReplay()
{
    SetCase("shortcut_slot_update_production_send", "PK46.02", "PK01.02-final-02ba-hotkey",
        "UIShortCutWnd -> GameMsg_RequestShortcutUpdate -> RequestShortcutSlotUpdate -> CRagConnection::SendPacket");
    const int slotIndex = 5;
    const SHORTCUT_SLOT* const originalPtr = g_session.GetShortcutSlotByAbsoluteIndex(slotIndex);
    Require(originalPtr != nullptr, "shortcut fixture slot is outside the session array");
    const SHORTCUT_SLOT original = *originalPtr;
    constexpr int destinationIndex = 0;
    const SHORTCUT_SLOT originalDestination = *g_session.GetShortcutSlotByAbsoluteIndex(destinationIndex);
    g_session.SetShortcutSlotByAbsoluteIndex(slotIndex, 1, 0x11223344, 0x5566);
    g_session.SetShortcutSlotByAbsoluteIndex(destinationIndex, 0, 501, 0);

    CRagConnection* const connection = CRagConnection::instance();
    connection->Disconnect();
    Require(!ReplayRequestShortcutSlotUpdate(slotIndex), "shortcut sender reported success without an open connection");
    CGameMode mode;
    CMode* const previousMode = SkillPacketReplayAccess::Current();
    const int previousModeType = SkillPacketReplayAccess::CurrentType();
    SkillPacketReplayAccess::SetCurrent(&mode);
    UIShortCutWnd shortcut;
    DRAG_INFO drag{};
    drag.source = static_cast<int>(DragSource::ShortcutWindow);
    drag.shortcutSlotAbsoluteIndex = slotIndex;
    shortcut.DragAndDrop(shortcut.m_x + 8, shortcut.m_y + 8, &drag);
    Require(g_session.GetShortcutSlotByAbsoluteIndex(destinationIndex)->id == 501
        && g_session.GetShortcutSlotByAbsoluteIndex(slotIndex)->id == 0x11223344,
        "offline shortcut move changed one or both slots");
    LoopbackPeer peer(*connection);
    Require(!ReplayRequestShortcutSlotUpdate(-1), "shortcut sender accepted an invalid absolute slot");
    Require(SelectSocket(peer.peer.value, true, false, std::chrono::milliseconds(50)) == 0,
        "invalid shortcut slot unexpectedly emitted bytes");
    Require(ReplayRequestShortcutSlotUpdate(slotIndex), "production shortcut sender rejected an open loopback connection");
    const std::vector<u8> captured = peer.ReceiveExact(11);
    const std::vector<u8> expected{0xBA,0x02,0x05,0x00,0x01,0x44,0x33,0x22,0x11,0x66,0x55};
    Require(captured == expected,
        "production shortcut sender bytes differ from the selected eleven-byte server frame");
    shortcut.DragAndDrop(shortcut.m_x + 8, shortcut.m_y + 8, &drag);
    Require(peer.ReceiveExact(11) == std::vector<u8>{0xba, 0x02, 0, 0, 1, 0x44, 0x33, 0x22, 0x11, 0x66, 0x55},
        "shortcut move did not queue the destination first");
    Require(peer.ReceiveExact(11) == std::vector<u8>{0xba, 0x02, 5, 0, 0, 0, 0, 0, 0, 0, 0},
        "shortcut move did not clear the source after the destination");
    Require(g_session.GetShortcutSlotByAbsoluteIndex(destinationIndex)->id == 0x11223344
        && !g_session.GetShortcutSlotByAbsoluteIndex(slotIndex)->id,
        "successful shortcut move did not update both local slots");
    connection->Disconnect();
    SkillPacketReplayAccess::Restore(previousMode, previousModeType);
    g_session.SetShortcutSlotByAbsoluteIndex(slotIndex, original.isSkill, original.id, original.count);
    g_session.SetShortcutSlotByAbsoluteIndex(destinationIndex, originalDestination.isSkill,
        originalDestination.id, originalDestination.count);
    std::cout << "{\"case_id\":\"shortcut_slot_update_production_send\",\"contract_id\":\"PK46.02\",\"fixture_id\":\"PK01.02-final-02ba-hotkey\",\"captured_packet_hex\":\"" << Hex(captured) << "\",\"slot_restored\":true,\"outcome\":\"PASS\"}" << std::endl;
}

void GmPlayerContextReplay()
{
    SetCase("gm_player_context", "PK46.02", "PK46.02-gm-player-context",
        "player context and numeric prompt -> selected map requests -> kick acknowledgement");
    auto* connection = CRagConnection::instance();
    const auto testDirectory = std::filesystem::temp_directory_path()
        / ("midgard-prohibition-" + std::to_string(Clock::now().time_since_epoch().count()));
    const char* dataOverride = std::getenv("OPEN_MIDGARD_DATA_DIR");
    struct RestoreHistory {
        std::filesystem::path directory;
        std::string dataOverride;
        ProhibitionHistory history;
        std::string server;
        ~RestoreHistory() {
#if RO_PLATFORM_WINDOWS
            _putenv_s("OPEN_MIDGARD_DATA_DIR", dataOverride.c_str());
#else
            if (dataOverride.empty()) unsetenv("OPEN_MIDGARD_DATA_DIR");
            else setenv("OPEN_MIDGARD_DATA_DIR", dataOverride.c_str(), 1);
#endif
            g_session.m_prohibitionHistory = std::move(history);
            g_session.m_charServerName = std::move(server);
            std::error_code error;
            std::filesystem::remove(directory / "ProhibitionLog.gd", error);
            std::filesystem::remove(directory / "ProhibitionLog.gd.tmp", error);
            std::filesystem::remove(directory, error);
        }
    } restoreHistory{testDirectory, dataOverride ? dataOverride : "",
        std::move(g_session.m_prohibitionHistory), g_session.m_charServerName};
#if RO_PLATFORM_WINDOWS
    Require(_putenv_s("OPEN_MIDGARD_DATA_DIR", testDirectory.string().c_str()) == 0, "history test directory");
#else
    Require(setenv("OPEN_MIDGARD_DATA_DIR", testDirectory.string().c_str(), 1) == 0, "history test directory");
#endif
    g_session.m_prohibitionHistory = {};
    g_session.m_charServerName = "Test World";
    connection->Disconnect();
    LoopbackPeer peer(*connection);
    CGameMode mode;
    CWorld world;
    CGameActor target;
    target.m_gid = 0x11223344;
    target.m_isPc = 1;
    world.RegisterActor(&target);
    mode.m_world = &world;
    auto* oldMode = SkillPacketReplayAccess::Current();
    const auto oldModeType = SkillPacketReplayAccess::CurrentType();
    SkillPacketReplayAccess::SetCurrent(&mode);
    const auto oldAid = g_session.m_aid;
    const auto oldServerType = g_serverType;
    const auto oldAdmins = s_dwAdminAID;
    const auto oldYellow = s_dwYellowAID;
    g_session.m_aid = 0x10203040;
    g_serverType = ServerNormal;
    s_dwAdminAID.clear();
    s_dwYellowAID.clear();

    const auto choose = [&](CGameMode::PlayerContextAction action) {
        return mode.SendMsg(CGameMode::GameMsg_RequestPlayerContextAction, target.m_gid, action, 0);
    };
    Require(mode.OpenPlayerContextMenu(target.m_gid, "Target", 10, 10), "could not open player menu");
    const auto contains = [](CGameMode::PlayerContextAction action) {
        const auto& entries = g_windowMgr.m_playerContextMenuWnd->GetEntries();
        return std::any_of(entries.begin(), entries.end(), [action](const auto& entry) {
            return entry.actionId == action;
        });
    };
    Require(!contains(CGameMode::PlayerContext_DisconnectCharacter)
        && !choose(CGameMode::PlayerContext_DisconnectCharacter), "ordinary account could kick from the context menu");
    Require(SelectSocket(peer.peer.value, true, false, std::chrono::milliseconds(30)) == 0,
        "ordinary player menu requested an account name");
    s_dwAdminAID = {g_session.m_aid};
    Require(mode.OpenPlayerContextMenu(target.m_gid, "Target", 10, 10)
        && contains(CGameMode::PlayerContext_DisconnectCharacter)
        && contains(CGameMode::PlayerContext_GivePositiveManner)
        && contains(CGameMode::PlayerContext_GiveNegativeManner), "administrator menu omitted moderation options");
    const std::vector<u8> accountRequest{0xdf, 1, 0x44, 0x33, 0x22, 0x11};
    Require(peer.ReceiveExact(accountRequest.size()) == accountRequest, "GM account-name request differs");
    Require(mode.OpenPlayerContextMenu(target.m_gid, "Target", 10, 10)
        && SelectSocket(peer.peer.value, true, false, std::chrono::milliseconds(30)) == 0,
        "pending account-name request was duplicated on reopening the menu");
    const auto retryTime = timeGetTime() + 2000;
    mode.UpdateGmAccountNameRequests(retryTime);
    Require(peer.ReceiveExact(accountRequest.size()) == accountRequest, "pending lookup did not retry");
    std::array<u8, 30> accountReply{0xe0, 1, 0x45, 0x33, 0x22, 0x11};
    CGameModePacketRouter accountRouter;
    RegisterDefaultGameModePacketHandlers(accountRouter);
    const auto dispatchAccountReply = [&] {
        PacketView frame{};
        int size = 0;
        Require(TryReadPacket(accountReply.data(), accountReply.size(), frame, size)
            && size == accountReply.size() && accountRouter.Dispatch(mode, frame),
            "account-name reply did not frame and route");
    };
    dispatchAccountReply();
    Require(!mode.FindGmAccountName(0x11223345) && !mode.FindGmAccountName(target.m_gid),
        "unsolicited reply changed the lookup results");
    accountReply[2] = 0x44;
    dispatchAccountReply();
    const auto* name = mode.FindGmAccountName(target.m_gid);
    Require(name && name->empty(), "blank selected-server reply did not complete its lookup");
    accountReply[6] = 'X';
    dispatchAccountReply();
    Require(mode.FindGmAccountName(target.m_gid)->empty(), "duplicate reply replaced a completed lookup");
    mode.UpdateGmAccountNameRequests(retryTime + 1001);
    Require(mode.OpenPlayerContextMenu(target.m_gid, "Target", 10, 10)
        && SelectSocket(peer.peer.value, true, false, std::chrono::milliseconds(30)) == 0,
        "blank reply was retried as a missing lookup");
    mode.ClearGmAccountNameRequests();
    Require(!mode.FindGmAccountName(target.m_gid)
        && mode.OpenPlayerContextMenu(target.m_gid, "Target", 10, 10)
        && peer.ReceiveExact(accountRequest.size()) == accountRequest,
        "reset retained the previous lookup");
    std::fill(accountReply.begin() + 6, accountReply.end(), 'N');
    dispatchAccountReply();
    name = mode.FindGmAccountName(target.m_gid);
    Require(name && *name == std::string(24, 'N'), "fixed-width account name was not read within its field");
    Require(!choose(CGameMode::PlayerContext_GivePositiveManner), "positive manner skipped the yellow-AID check");
    g_serverType = ServerInstantEvent;
    Require(mode.OpenPlayerContextMenu(target.m_gid, "Target", 10, 10)
        && contains(CGameMode::PlayerContext_DisconnectCharacter)
        && !contains(CGameMode::PlayerContext_GiveNegativeManner)
        && !choose(CGameMode::PlayerContext_GiveNegativeManner), "instant-event server exposed manner adjustment");
    g_serverType = ServerNormal;
    s_dwYellowAID = {g_session.m_aid};
    Require(choose(CGameMode::PlayerContext_DisconnectCharacter)
        && peer.ReceiveExact(6) == std::vector<u8>{0xcc, 0, 0x44, 0x33, 0x22, 0x11}, "kick request differs");
    Require(choose(CGameMode::PlayerContext_GivePositiveManner), "positive manner prompt did not open");
    auto* input = g_windowMgr.m_npcInputWnd;
    Require(input && input->IsGameNumberPromptFor(CGameMode::GameMsg_ConfirmMannerAdjustment), "wrong manner prompt owner");
    const auto dismissHistoryResult = [](std::string_view expected) {
        auto* box = g_windowMgr.m_roomMessageBox;
        Require(box && g_windowMgr.m_modalWindow == box && !box->HasCancel() && box->GetText() == expected,
            "manner adjustment did not display the matching history outcome");
        box->OnKeyDown(VK_RETURN);
        Require(!g_windowMgr.m_roomMessageBox && !g_windowMgr.m_modalWindow, "history outcome did not dismiss");
    };
    mode.m_menuTargetAID = 0;
    input->HandleKeyDown(VK_RETURN);
    Require(peer.ReceiveExact(9) == std::vector<u8>{0x49, 1, 0x44, 0x33, 0x22, 0x11, 0, 1, 0},
        "positive manner lost its captured target or type");
    dismissHistoryResult("There is no chat restriction record to remove.");
    Require(choose(CGameMode::PlayerContext_GiveNegativeManner), "negative manner prompt did not open");
    input->GetEditCtrl()->SetText("30000");
    input->HandleKeyDown(VK_RETURN);
    Require(peer.ReceiveExact(9) == std::vector<u8>{0x49, 1, 0x44, 0x33, 0x22, 0x11, 1, 0x30, 0x75},
        "negative manner lost its type or maximum amount");
    const auto logFile = testDirectory / "ProhibitionLog.gd";
    ProhibitionHistory disk;
    Require(disk.Load(logFile) && disk.Rows().size() == 1
        && disk.Rows().front().duration == 30000 && disk.Rows().front().account == std::string(24, 'N')
        && disk.Rows().front().server == "Test World", "prohibition record did not persist the captured lookup");
    Require(mode.OpenPlayerContextMenu(target.m_gid, "Target", 10, 10)
        && contains(CGameMode::PlayerContext_ViewProhibitionHistory)
        && choose(CGameMode::PlayerContext_ViewProhibitionHistory)
        && g_windowMgr.m_prohibitionHistoryWnd, "GM history viewer did not open for the selected actor");
#if RO_PLATFORM_WINDOWS
    ArgbDibSurface historySurface;
    RECT historyBounds{};
    Require(g_windowMgr.BuildGroundSkillPromptOverlay(historySurface, {0, 0, 800, 600}, timeGetTime(),
                historyBounds, true)
        && historyBounds.left == 100 && historyBounds.top == 100
        && historyBounds.right == 600 && historyBounds.bottom == 500
        && (historySurface.GetPixels()[10] >> 24) == 255,
        "GM history viewer did not enter the Qt gameplay overlay");
#endif
    const auto clickHistoryAction = [&](int x) {
        g_windowMgr.OnLBtnDown(x, 480);
        g_windowMgr.OnLBtnUp(x, 480);
    };
    mode.m_menuTargetAID = 0x11223345;
    s_dwYellowAID.clear();
    clickHistoryAction(120);
    Require(!input->IsGameNumberPromptFor(CGameMode::GameMsg_ConfirmProhibitionAdjustment)
        && SelectSocket(peer.peer.value, true, false, std::chrono::milliseconds(30)) == 0,
        "history append skipped the yellow-AID gate");
    s_dwYellowAID = {g_session.m_aid};
    clickHistoryAction(120);
    Require(input->IsGameNumberPromptFor(CGameMode::GameMsg_ConfirmProhibitionAdjustment),
        "history append did not open a number prompt");
    g_session.m_charServerName = "Other World";
    input->HandleKeyDown(VK_RETURN);
    Require(SelectSocket(peer.peer.value, true, false, std::chrono::milliseconds(30)) == 0,
        "history prompt sent after the server changed");
    g_session.m_charServerName = "Test World";
    clickHistoryAction(120);
    input->GetEditCtrl()->SetText("7");
    input->HandleKeyDown(VK_RETURN);
    disk = {};
    Require(peer.ReceiveExact(9) == std::vector<u8>{0x49, 1, 0x44, 0x33, 0x22, 0x11, 1, 7, 0}
        && disk.Load(logFile) && disk.Rows().size() == 2 && disk.Rows().back().duration == 7,
        "history append lost its captured target or row");
    s_dwYellowAID.clear();
    clickHistoryAction(440);
    Require(input->IsGameNumberPromptFor(CGameMode::GameMsg_ConfirmProhibitionAdjustment),
        "history reduce did not open for the Gravity account");
    input->GetEditCtrl()->SetText("6");
    input->HandleKeyDown(VK_RETURN);
    Require(peer.ReceiveExact(9) == std::vector<u8>{0x49, 1, 0x44, 0x33, 0x22, 0x11, 0, 6, 0}
        && g_session.m_prohibitionHistory.Rows().size() == 2
        && g_session.m_prohibitionHistory.Rows().back().duration == 7,
        "short history reduction did not preserve the latest row");
    dismissHistoryResult("The reduction is shorter than the recorded restriction. The record was kept.");
    clickHistoryAction(440);
    input->GetEditCtrl()->SetText("7");
    input->HandleKeyDown(VK_RETURN);
    disk = {};
    Require(peer.ReceiveExact(9) == std::vector<u8>{0x49, 1, 0x44, 0x33, 0x22, 0x11, 0, 7, 0}
        && disk.Load(logFile) && disk.Rows().size() == 1 && disk.Rows().front().duration == 30000,
        "history reduce lost its captured target or removed the wrong row");
    dismissHistoryResult("The chat restriction record was removed.");
    s_dwYellowAID = {g_session.m_aid};
    auto& history = g_session.m_prohibitionHistory;
    history.Append(target.m_gid, target.m_gid, 10, "Other World", "Target", nullptr);
    Require(history.Assign(target.m_gid, "Other World", "")
        && history.Rows().front().account == std::string(24, 'N') && history.Rows().back().account.empty()
        && history.Save(),
        "history update crossed server ownership or duration guard");
    clickHistoryAction(280);
    Require(peer.ReceiveExact(9) == std::vector<u8>{0x49, 1, 0x44, 0x33, 0x22, 0x11, 0, 0x30, 0x75},
        "history erase lost its captured target or maximum amount");
    dismissHistoryResult("The chat restriction record was removed.");
    g_windowMgr.m_prohibitionHistoryWnd->OnKeyDown(VK_ESCAPE);
    Require(!g_windowMgr.m_prohibitionHistoryWnd, "history viewer remained managed after close");
    ProhibitionHistory reloaded;
    Require(reloaded.Load(logFile) && reloaded.Rows().size() == 1 && reloaded.Rows().front().account.empty()
        && reloaded.Rows().front().server == "Other World", "history erase affected another server's row");
    const auto malformedLog = testDirectory / "malformed.gd";
    {
        std::ofstream file(malformedLog, std::ios::binary);
        file.write("\x01\0\0\0\x20\0\0\0", 8);
    }
    Require(!reloaded.Load(malformedLog) && reloaded.Rows().size() == 1,
        "truncated legacy log replaced the previous snapshot");
    std::filesystem::remove(malformedLog);
    target.m_isPc = 0;
    target.m_job = 1002;
    Require(mode.OpenPlayerContextMenu(target.m_gid, "Monster", 10, 10)
        && g_windowMgr.m_playerContextMenuWnd->GetEntries().size() == 1
        && contains(CGameMode::PlayerContext_DisconnectCharacter)
        && !choose(CGameMode::PlayerContext_GiveNegativeManner), "GM monster context allowed a player-only action");
    Require(choose(CGameMode::PlayerContext_DisconnectCharacter)
        && peer.ReceiveExact(6) == std::vector<u8>{0xcc, 0, 0x44, 0x33, 0x22, 0x11},
        "monster kick request lost its actor GID");
    target.m_isPc = 1;
    target.m_job = 0;
    connection->Disconnect();
    Require(!mode.SendMsg(CGameMode::GameMsg_ConfirmMannerAdjustment, target.m_gid, 1, 1)
        && !mode.SendMsg(CGameMode::GameMsg_ConfirmMannerAdjustment, target.m_gid, 1, 0)
        && !g_windowMgr.m_roomMessageBox && g_session.m_prohibitionHistory.Rows().size() == 1,
        "failed send changed local history or showed an outcome");
    LoopbackPeer recoveredPeer(*connection);
    world.UnregisterActor(&target);
    Require(!choose(CGameMode::PlayerContext_DisconnectCharacter)
        && !mode.SendMsg(CGameMode::GameMsg_ConfirmMannerAdjustment, target.m_gid, 1, 1)
        && SelectSocket(recoveredPeer.peer.value, true, false, std::chrono::milliseconds(30)) == 0,
        "stale context target emitted an action");

    CGameModePacketRouter router;
    RegisterDefaultGameModePacketHandlers(router);
    g_windowMgr.ClearChatEvents();
    for (u8 result : {u8{0}, u8{1}}) {
        const std::array<u8, 3> ack{0xcd, 0, result};
        PacketView view{};
        int consumed = 0;
        Require(TryReadPacket(ack.data(), ack.size(), view, consumed) && consumed == 3 && router.Dispatch(mode, view),
            "kick acknowledgement failed to frame or dispatch");
    }
    const auto& events = g_windowMgr.GetChatEvents();
    Require(events.size() == 2 && !events[0].text.empty() && events[0].text != events[1].text,
        "kick acknowledgement did not report distinct failure and success");
    g_windowMgr.ClearChatEvents();
    g_windowMgr.ClosePlayerContextMenu();
    s_dwAdminAID = oldAdmins;
    s_dwYellowAID = oldYellow;
    g_session.m_aid = oldAid;
    g_serverType = oldServerType;
    SkillPacketReplayAccess::Restore(oldMode, oldModeType);
    mode.m_world = nullptr;
    connection->Disconnect();
}

void InspectPlayerEquipmentProductionSendReplay()
{
    SetCase("inspect_player_equipment_production_send", "PK46.02", "PK01.02-final-02d6-view-player-equip",
        "UIPlayerContextMenuWnd -> Commerce::PlayerAction(CheckEquipmentInfo) -> CRagConnection::SendPacket");
    CRagConnection* const connection = CRagConnection::instance();
    connection->Disconnect();
    Require(!ro::commerce::PlayerAction(CGameMode::PlayerContext_CheckEquipmentInfo, 0x11223344, "Target"),
        "equipment-view sender reported success without an open connection");
    LoopbackPeer peer(*connection);
    Require(!ro::commerce::PlayerAction(CGameMode::PlayerContext_CheckEquipmentInfo, 0, "Target"),
        "equipment-view sender accepted a zero target");
    Require(SelectSocket(peer.peer.value, true, false, std::chrono::milliseconds(50)) == 0,
        "zero-target equipment-view request unexpectedly emitted bytes");
    Require(ro::commerce::PlayerAction(CGameMode::PlayerContext_CheckEquipmentInfo, 0x11223344, "Target"),
        "production equipment-view sender rejected an open loopback connection");
    const std::vector<u8> captured = peer.ReceiveExact(6);
    const std::vector<u8> expected{0xD6,0x02,0x44,0x33,0x22,0x11};
    Require(captured == expected,
        "production equipment-view sender bytes differ from the selected six-byte server frame");
    connection->Disconnect();
    std::cout << "{\"case_id\":\"inspect_player_equipment_production_send\",\"contract_id\":\"PK46.02\",\"fixture_id\":\"PK01.02-final-02d6-view-player-equip\",\"captured_packet_hex\":\"" << Hex(captured) << "\",\"zero_target_rejected\":true,\"outcome\":\"PASS\"}" << std::endl;
}

void AddFriendRequestProductionSendReplay()
{
    SetCase("add_friend_request_production_send", "PK46.02", "PK01.02-final-0202-friends-list-add",
        "UIPlayerContextMenuWnd -> Commerce::PlayerAction(RegisterFriend) -> named -> send -> CRagConnection::SendPacket");
    const std::string maxName(23, 'A');
    const std::string tooLongName(24, 'A');
    const u32 targetAid = 0x11223344;
    CRagConnection* const connection = CRagConnection::instance();
    connection->Disconnect();
    Require(!ro::commerce::PlayerAction(CGameMode::PlayerContext_RegisterFriend, targetAid, maxName),
        "friend request sender reported success without an open connection");
    LoopbackPeer peer(*connection);
    Require(!ro::commerce::PlayerAction(CGameMode::PlayerContext_RegisterFriend, targetAid, "")
        && !ro::commerce::PlayerAction(CGameMode::PlayerContext_RegisterFriend, targetAid, tooLongName)
        && !ro::commerce::PlayerAction(CGameMode::PlayerContext_RegisterFriend, 0, maxName),
        "friend request sender accepted empty/overlength name or zero target");
    Require(SelectSocket(peer.peer.value, true, false, std::chrono::milliseconds(50)) == 0,
        "rejected friend request unexpectedly emitted bytes");
    Require(ro::commerce::PlayerAction(CGameMode::PlayerContext_RegisterFriend, targetAid, maxName),
        "production friend request sender rejected the maximum supported name");
    const std::vector<u8> captured = peer.ReceiveExact(26);
    std::vector<u8> expected(26, 0);
    expected[0] = 0x02;
    expected[1] = 0x02;
    std::fill(expected.begin() + 2, expected.begin() + 25, static_cast<u8>('A'));
    Require(captured == expected,
        "production friend request bytes differ from the selected 26-byte name frame");
    connection->Disconnect();
    std::cout << "{\"case_id\":\"add_friend_request_production_send\",\"contract_id\":\"PK46.02\",\"fixture_id\":\"PK01.02-final-0202-friends-list-add\",\"captured_packet_hex\":\"" << Hex(captured) << "\",\"max_name_accepted\":true,\"overlength_rejected\":true,\"outcome\":\"PASS\"}" << std::endl;
}

void GuildRelationsAndMenuReplay()
{
    SetCase("guild_relations_and_menu", "PK45.03", "014c-014e-0181-0184-selected",
        "ProcessGameModePacketLoop -> HandleGuildWindowPacket -> guild window state");
    auto& window = g_session.m_guildWindow;
    auto& local = g_session.m_localGuild;
    const auto savedWindow = window;
    const auto savedLocal = local;
    window = {};
    window.id = 77;
    window.members.push_back({1, g_session.m_gid, 0, 2});
    window.positions[2] = {2, 99, 0, "Cached rank", true};
    local.guildId = 77;
    local.permissions = 5;
    local.title = "Current rank";

    CGameMode mode;
    CGameModePacketRouter router;
    RegisterDefaultGameModePacketHandlers(router);
    TestConnection input;
    const auto receive = [&](const std::vector<u8>& frame) {
        Require(input.QueueBytes(frame)
            && ProcessGameModePacketLoop(mode, input, router, 1).packetsDispatched == 1,
            "guild relation or interface frame did not reach its production route");
    };
    std::vector<u8> burst{0x4c, 0x01, 68, 0};
    burst.resize(68);
    burst[8] = 88;
    std::memcpy(burst.data() + 12, "Guild Allies", 12);
    burst[36] = 1;
    burst[40] = 99;
    std::memcpy(burst.data() + 44, "Guild Opponents", 15);
    receive(burst);
    receive(Unhex("4e0157000000"));
    Require(window.relations.size() == 2 && window.relations[0].id == 88 && !window.relations[0].hostile
        && window.relations[0].name == "Guild Allies" && window.relations[1].id == 99
        && window.relations[1].hostile && window.relations[1].name == "Guild Opponents"
        && window.menuFlags == 0x57 && local.permissions == 5 && local.title == "Current rank",
        "guild relationships or member menu overwrote independent rank permissions");

    auto broken = burst;
    broken[40] = 0;
    receive(broken);
    auto partial = burst;
    partial.pop_back();
    partial[2] = 67;
    receive(partial);
    auto mismatched = burst;
    mismatched[2] = 36;
    const auto oversizedMenu = Unhex("4e01d700000000");
    Require(router.Dispatch(mode, {0x014C, 68, mismatched.data()})
        && router.Dispatch(mode, {0x014E, 7, oversizedMenu.data()})
        && window.relations.size() == 2 && window.relations[1].id == 99 && window.menuFlags == 0x57,
        "malformed guild replies replaced accepted relationships or permissions");
    g_windowMgr.ClearChatEvents();
    const std::array<const char*, 4> oppositionMessages{
        "Guild opposition registered.", "Your guild has too many opposing guilds.",
        "Guild opposition is already registered.", "Guild opposition is disabled.",
    };
    for (u8 result = 0; result < oppositionMessages.size(); ++result) {
        receive({0x81, 1, result});
        Require(g_windowMgr.GetChatEvents().size() == result + 1
            && g_windowMgr.GetChatEvents().back().text == oppositionMessages[result]
            && window.relations.size() == 2 && local.guildId == 77 && local.permissions == 5,
            "opposition feedback changed relations or reported the wrong result");
    }
    receive(Unhex("810104"));
    const auto oversizedResult = Unhex("81010000");
    Require(router.Dispatch(mode, {0x0181, 4, oversizedResult.data()})
        && g_windowMgr.GetChatEvents().size() == oppositionMessages.size(),
        "invalid opposition result posted feedback");

    receive(Unhex("84016300000000000000")); // The same ID is active only as an enemy.
    receive(Unhex("84016300000002000000"));
    receive(Unhex("84010000000001000000"));
    const auto oversizedRemoval = Unhex("8401580000000000000000");
    Require(router.Dispatch(mode, {0x0184, 11, oversizedRemoval.data()})
        && window.relations.size() == 2 && local.permissions == 5,
        "mismatched or malformed removal changed a relation or local rank");
    receive(Unhex("84015800000000000000"));
    Require(window.relations.size() == 1 && window.relations.front().id == 99
        && window.relations.front().hostile && local.permissions == 5 && local.title == "Current rank",
        "alliance removal changed the wrong relation or rank");
    receive(Unhex("84016300000001000000"));
    Require(window.relations.empty(), "opposition removal left the targeted relation active");
    burst[40] = 101;
    receive(burst);
    Require(window.relations.size() == 2 && window.relations[1].id == 101,
        "replacement relation snapshot did not publish current server relations");
    receive(Unhex("4c010400"));
    receive(Unhex("4e01d7000000"));
    Require(window.relations.empty() && window.menuFlags == 0xd7 && local.permissions == 5
        && local.title == "Current rank" && local.guildId == 77,
        "empty relationship snapshot or leader menu changed guild identity or rank flags");
    local.guildId = 0;
    receive(burst);
    Require(window.relations.empty(), "late snapshot restored relations after guild departure");
    window = savedWindow;
    local = savedLocal;
}

void GuildSummaryAndRosterReplay()
{
    SetCase("guild_summary_and_roster", "PK45.03", "01b6-0154-016c-016f-01b4-selected",
        "ProcessGameModePacketLoop -> production guild snapshot handlers");
    const auto savedLocal = g_session.m_localGuild;
    const auto savedWindow = g_session.m_guildWindow;
    const auto savedCid = g_session.m_gid;
    const auto savedAid = g_session.m_aid;
    g_session.m_localGuild = {};
    g_session.m_guildWindow = {};
    g_session.m_gid = 200;
    g_session.m_aid = 100;
    auto& local = g_session.m_localGuild;
    auto& window = g_session.m_guildWindow;
    CGameMode mode;
    CWorld world;
    CPlayer player;
    player.m_gid = g_session.m_aid;
    player.m_isPc = 1;
    CGameActor remote;
    remote.m_gid = g_session.m_gid;
    remote.m_isPc = 1;
    world.RegisterActor(&remote);
    world.m_player = &player;
    mode.m_world = &world;
    auto& playerName = mode.m_actorNameListByGID[player.m_gid];
    playerName.guildTitle = "Previous guild rank";
    CGameModePacketRouter router;
    RegisterDefaultGameModePacketHandlers(router);
    TestConnection input;
    auto receive = [&](const std::vector<u8>& bytes) {
        Require(input.QueueBytes(bytes)
            && ProcessGameModePacketLoop(mode, input, router, 1).packetsDispatched == 1,
            "guild snapshot did not reach the production router");
    };
    auto belongs = Unhex("6c014d00000003000000050000000100000000");
    belongs.resize(43);
    std::memcpy(belongs.data() + 19, "Active Guild", 12);
    auto notice = Unhex("6f01");
    notice.resize(182);
    std::memcpy(notice.data() + 2, "Welcome", 7);
    std::memset(notice.data() + 62, 'N', 120);
    receive(notice);
    Require(window.noticeTitle.empty() && window.notice.empty(), "unaffiliated guild notice changed window state");
    receive(belongs);
    Require(local.characterId == g_session.m_gid && local.guildId == 77 && local.isMaster
        && local.permissions == 5 && local.emblemVersion == 3 && local.name == "Active Guild"
        && player.m_gdid == 77 && player.m_emblemVersion == 3
        && playerName.guildName == "Active Guild" && playerName.guildTitle.empty(),
        "selected affiliation did not establish active guild identity");
    world.m_billboardFrameCacheValid = true;
    receive(Unhex("b401c800000058000000dcfe"));
    Require(remote.m_gdid == 88 && remote.m_emblemVersion == 0xfedc && local.guildId == 77
        && player.m_gdid == 77 && !world.m_billboardFrameCacheValid,
        "area guild update misrouted a character-ID collision or lost the high emblem word");
    receive(Unhex("b401c8000000000000000000"));
    Require(remote.m_gdid == 0 && remote.m_emblemVersion == 0 && local.guildId == 77,
        "remote guild withdrawal retained its emblem or changed local affiliation");
    auto fullVersion = belongs;
    fullVersion[8] = 1;
    receive(fullVersion);
    receive(Unhex("b401640000004d0000000300"));
    Require(local.emblemVersion == 0x10003 && player.m_emblemVersion == 0x10003
        && local.permissions == 5, "area update superseded the full local affiliation version");
    receive(Unhex("b40164000000000000000000"));
    Require(player.m_gdid == 0 && player.m_emblemVersion == 0 && local.guildId == 77,
        "appearance clearing removed membership before its authoritative packet");
    receive(belongs);
    auto invalidAffiliation = belongs;
    invalidAffiliation[2] = 89;
    invalidAffiliation[14] = 2;
    receive(invalidAffiliation);
    Require(local.guildId == 77 && player.m_gdid == 77, "invalid master flag accepted a new affiliation");
    receive(notice);
    Require(window.noticeTitle == "Welcome" && window.notice == std::string(120, 'N'),
        "guild notice lost its subject or fixed-width body");
    auto oversizedNotice = notice;
    oversizedNotice[2] = 'X';
    oversizedNotice.push_back(0);
    Require(router.Dispatch(mode, {0x016f, 183, oversizedNotice.data()})
        && window.noticeTitle == "Welcome", "oversized guild notice changed the accepted subject");

    auto summary = Unhex("b6014d0000000c00000002000000240000005e000000000000f0000000ff");
    summary.resize(114);
    summary[42] = 3;
    std::memcpy(summary.data() + 46, "Active Guild", 12);
    std::memcpy(summary.data() + 70, "Leader", 6);
    std::memcpy(summary.data() + 94, "No castles", 10);
    receive(summary);
    Require(window.loaded && window.id == 77 && window.level == 12 && window.online == 2
        && window.capacity == 36 && window.averageLevel == 94 && window.exp == 0xf0000000u
        && window.nextExp == 0xff000000u && window.master == "Leader" && window.territory == "No castles",
        "selected guild summary lost fields or narrowed guild experience");

    auto foreignSummary = summary;
    foreignSummary[2] = 99;
    foreignSummary[46] = 'X';
    receive(foreignSummary);
    auto legacySummary = summary;
    legacySummary[0] = 0x50;
    legacySummary.resize(110);
    legacySummary[6] = 14;
    receive(legacySummary);
    Require(local.guildId == 77 && local.name == "Active Guild" && local.permissions == 5
        && window.id == 77 && window.level == 14,
        "foreign summary changed guild ownership or the legacy matching summary failed");

    auto roster = Unhex("54016c0064000000c800000002000300010008006300000000f00100000002000000");
    roster.resize(108);
    std::memcpy(roster.data() + 84, "First member", 12);
    receive(roster);
    Require(window.members.size() == 1 && window.online == 1, "member snapshot did not replace the roster and online count");
    const auto& member = window.members.front();
    Require(member.account == 100 && member.character == 200 && member.job == 8 && member.level == 99
        && member.hairStyle == 2 && member.hairColor == 3 && member.gender == 1
        && member.exp == 0xf0000000u && member.position == 2 && member.online && member.name == "First member",
        "guild roster lost appearance, rank or contribution fields");
    auto names = Unhex("66013402");
    names.resize(564);
    for (u8 slot = 0; slot < 20; ++slot) names[4 + 28 * slot] = slot;
    std::memcpy(names.data() + 64, "Officer", 7);
    receive(names);
    receive(roster);
    Require(local.permissions == 5 && local.title == "Officer",
        "position names erased the affiliation permissions before the rank mask arrived");
    auto positions = Unhex("60014401");
    positions.resize(324);
    for (u8 slot = 0; slot < 20; ++slot) {
        positions[4 + 16 * slot] = slot;
        positions[12 + 16 * slot] = slot;
    }
    receive(positions);
    Require(local.permissions == 0 && local.title == "Officer",
        "a confirmed rank mode of zero failed to revoke permissions");
    belongs[6] = 4;
    receive(belongs);
    receive(notice);
    receive(names);
    Require(local.permissions == 5 && player.m_emblemVersion == 4 && window.members.size() == 1
        && window.positions.size() == 20 && window.noticeTitle == "Welcome",
        "same-guild affiliation or notice reset previously accepted guild state");
    auto invalidMember = roster;
    invalidMember[8] = 0;
    receive(invalidMember);
    auto trailing = roster;
    trailing.pop_back();
    trailing[2] = 107;
    receive(trailing);
    Require(window.members.size() == 1 && window.members.front().character == 200 && window.online == 1,
        "invalid guild member snapshot partially replaced accepted rows");
    receive(Unhex("54010400"));
    Require(window.members.empty() && window.online == 0, "empty guild roster retained members or an online count");

    mode.m_pendingEmblemGuild = 77;
    mode.m_pendingEmblemData = {1};
    belongs[2] = 0;
    receive(belongs);
    receive(summary);
    receive(roster);
    receive(notice);
    Require(local.guildId == 0 && !window.loaded && window.members.empty()
        && local.permissions == 0 && !local.isMaster && player.m_gdid == 0 && player.m_emblemVersion == 0
        && playerName.guildName.empty() && window.noticeTitle.empty() && window.notice.empty()
        && mode.m_pendingEmblemGuild == 0 && mode.m_pendingEmblemData.empty(),
        "late guild replies or an upload survived the loss of membership");
    belongs[2] = 99;
    receive(belongs);
    Require(local.guildId == 99 && !window.loaded && window.members.empty(),
        "unmatched provisional guild data crossed the affiliation boundary");
    belongs[2] = 0;
    receive(belongs);
    receive(summary);
    receive(roster);
    Require(local.guildId == 0 && !window.loaded && window.members.empty(),
        "pre-affiliation summary or roster changed active state");
    belongs[2] = 77;
    receive(belongs);
    Require(local.guildId == 77 && window.loaded && window.members.size() == 1 && window.online == 1,
        "matching affiliation did not publish the summary and roster sent ahead of it");

    auto twoMemberRoster = roster;
    twoMemberRoster.insert(twoMemberRoster.end(), roster.begin() + 4, roster.end());
    twoMemberRoster[2] = static_cast<u8>(twoMemberRoster.size());
    constexpr u32 departingAid = 300;
    constexpr u32 departingCid = 400;
    const size_t departingRow = roster.size();
    twoMemberRoster[departingRow] = 0x2c;
    twoMemberRoster[departingRow + 1] = 0x01;
    twoMemberRoster[departingRow + 4] = 0x90;
    twoMemberRoster[departingRow + 5] = 0x01;
    std::memset(twoMemberRoster.data() + departingRow + 80, 0, 24);
    std::memcpy(twoMemberRoster.data() + departingRow + 80, "Departing", 9);
    receive(twoMemberRoster);
    Require(window.members.size() == 2 && window.online == 2
        && window.members.back().account == departingAid && window.members.back().character == departingCid,
        "guild expulsion fixture did not install both selected roster rows");
    mode.m_guildPosList[departingAid] = {50, 70, 0};
    const auto beforeNotice = g_windowMgr.GetChatEvents().size();
    auto withdrawal = Unhex("5c01");
    withdrawal.resize(90);
    std::memcpy(withdrawal.data() + 2, "Departing", 9);
    withdrawal.insert(withdrawal.end(), roster.begin(), roster.end());
    Require(input.QueueBytes(withdrawal)
        && ProcessGameModePacketLoop(mode, input, router, 1).packetsDispatched == 1
        && window.members.size() == 1 && window.online == 1
        && !mode.m_guildPosList.count(departingAid) && g_windowMgr.GetChatEvents().size() == beforeNotice + 1,
        "guild expulsion did not take effect before the refreshed roster");
    Require(ProcessGameModePacketLoop(mode, input, router, 1).packetsDispatched == 1
        && window.members.size() == 1 && window.members.front().character == 200 && window.online == 1
        && local.guildId == 77 && g_windowMgr.GetChatEvents().size() == beforeNotice + 1,
        "guild roster following expulsion did not preserve authority or repeated the notice");
    receive(twoMemberRoster);
    Require(window.members.size() == 2 && window.members.back().character == departingCid,
        "fresh guild roster could not publish the character after a subsequent rejoin");

    mode.m_pendingGuildWindow = window;
    mode.m_pendingEmblemGuild = local.guildId;
    mode.m_pendingEmblemData = {1};
    receive(Unhex("5e0100000000"));
    Require(local.guildId == 0 && window.members.empty() && !mode.m_pendingGuildWindow.loaded
        && mode.m_pendingEmblemGuild == 0 && mode.m_pendingEmblemData.empty(),
        "successful disband retained a provisional guild snapshot or upload");
    local = savedLocal;
    window = savedWindow;
    g_session.m_gid = savedCid;
    g_session.m_aid = savedAid;
    world.m_actorList.clear();
    world.m_player = nullptr;
    mode.m_world = nullptr;
}

void GuildRankAndDisbandReplay()
{
    SetCase("guild_rank_and_disband", "PK45.03", "0156-015e-selected",
        "ProcessGameModePacketLoop -> production guild notification handlers");
    auto& local = g_session.m_localGuild;
    auto& window = g_session.m_guildWindow;
    const auto savedLocal = local;
    const auto savedWindow = window;
    const auto savedAid = g_session.m_aid;
    const auto savedGid = g_session.m_gid;
    const auto savedSkills = g_session.GetGuildSkillItems();
    const auto savedPoints = g_session.GetGuildSkillPoint();
    g_session.m_aid = 100;
    g_session.m_gid = 200;
    g_session.SetGuildSkillPoint(7);
    g_windowMgr.ClearChatEvents();
    window = {};
    window.members = {{100, 200, 0, 2}, {300, 400, 0, 2}};
    window.positions[2] = {2, 99, 0, "Cached rank", true};
    window.positions[3] = {3, 17, 0, "Officer", true};
    local.guildId = 77;
    local.permissions = 5;
    local.title = "Current rank";
    CGameMode mode;
    TestConnection input;
    CGameModePacketRouter router;
    RegisterDefaultGameModePacketHandlers(router);
    auto receive = [&](const std::vector<u8>& bytes) {
        Require(input.QueueBytes(bytes)
            && ProcessGameModePacketLoop(mode, input, router, 1).packetsDispatched == 1,
            "guild rank or disband frame did not reach the production router");
    };
    receive(Unhex("560110002c0100009001000003000000"));
    receive(Unhex("5601100065000000c800000003000000"));
    Require(window.members.size() == 2 && window.members[0].position == 2 && window.members[1].position == 3
        && local.permissions == 5 && local.title == "Current rank",
        "remote rank delta changed local rank or reacted to a mismatched member identity");
    receive(Unhex("56011c0064000000c8000000030000002c0100009001000014000000"));
    const auto wrongLength = Unhex("5601040064000000c800000003000000");
    Require(router.Dispatch(mode, {0x0156, 16, wrongLength.data()})
        && window.members[0].position == 2 && window.members[1].position == 3
        && local.permissions == 5 && local.title == "Current rank",
        "invalid rank batch partially updated a member or their permissions");
    receive(Unhex("5601100064000000c800000003000000"));
    Require(window.members[0].position == 3 && local.permissions == 17 && local.title == "Officer",
        "matched local rank delta did not publish the new position permissions");

    auto positionChange = Unhex("74012c0003000000000000000300000019000000");
    positionChange.resize(44);
    std::memcpy(positionChange.data() + 20, "Coordinator", 11);
    auto remoteChange = positionChange;
    remoteChange[4] = 2;
    window.positions.at(3).mode = 5;
    receive(remoteChange);
    Require(window.positions.at(2).name == "Coordinator" && local.permissions == 17 && local.title == "Officer",
        "editing a different rank republished local permissions");
    receive(positionChange);
    Require(window.positions.at(3).modeKnown && window.positions.at(3).tax == 25
        && local.permissions == 0 && local.title == "Coordinator", "rank delta lost a confirmed zero permission mask");
    auto invalidPosition = positionChange;
    invalidPosition[4] = 20;
    receive(invalidPosition);
    receive(Unhex("74010400"));
    invalidPosition = positionChange;
    invalidPosition[2] = 4;
    invalidPosition[8] = 17;
    Require(router.Dispatch(mode, {0x0174, 44, invalidPosition.data()})
        && !window.positions.count(20) && local.permissions == 0 && local.title == "Coordinator",
        "invalid rank delta mutated the position table or the local rank");
    positionChange[8] = 17;
    receive(positionChange);

    mode.m_pendingEmblemGuild = 77;
    mode.m_pendingEmblemData = {1};
    const auto oversized = Unhex("5e010000000000");
    Require(router.Dispatch(mode, {0x015E, 7, oversized.data()}), "guild disband route missing");
    receive(Unhex("5e0103000000"));
    Require(g_windowMgr.GetChatEvents().empty() && mode.m_pendingEmblemGuild == 77 && local.guildId == 77
        && g_session.GetGuildSkillPoint() == 7, "invalid disband result changed guild state or chat");
    receive(Unhex("5e0102000000"));
    Require(g_windowMgr.GetChatEvents().size() == 1 && local.guildId == 77 && window.members.size() == 2
        && local.permissions == 17 && mode.m_pendingEmblemGuild == 77,
        "disband refusal cleared the guild, rank or pending upload");
    auto legacy = Unhex("5f014f6c64204775696c64");
    legacy.resize(42);
    receive(legacy);
    Require(g_windowMgr.GetChatEvents().size() == 2
        && g_windowMgr.GetChatEvents().back().text == "Guild disbanded: Old Guild"
        && local.guildId == 77 && window.members.size() == 2,
        "legacy disband notice changed the active guild");
    receive(Unhex("5e0100000000"));
    Require(local.guildId == 0 && window.members.empty() && g_session.GetGuildSkillPoint() == 0
        && !mode.m_pendingEmblemGuild, "successful disband retained guild-owned state");
    mode.m_pendingGuildWindow.id = 88;
    receive(Unhex("5e0100000000"));
    Require(mode.m_pendingGuildWindow.id == 88 && g_windowMgr.GetChatEvents().size() == 3,
        "duplicate disband acknowledgement cleared provisional data or repeated its notice");

    local = savedLocal;
    window = savedWindow;
    g_session.m_aid = savedAid;
    g_session.m_gid = savedGid;
    g_session.SetGuildSkillPoint(savedPoints);
    for (const auto& skill : savedSkills) g_session.SetGuildSkillItem(skill);
    g_windowMgr.ClearChatEvents();
}

void GuildWindowSnapshotsReplay()
{
    SetCase("guild_window_snapshots", "PK45.03", "0160-0162-0163-0166-selected",
        "ProcessGameModePacketLoop -> production guild snapshot handlers");
    auto& window = g_session.m_guildWindow;
    const auto savedWindow = window;
    const auto savedSkills = g_session.GetGuildSkillItems();
    const auto savedPoints = g_session.GetGuildSkillPoint();
    window = {};
    window.positions[2] = {2, 1, 0, "Officer"};
    window.positions[99] = {99, 1, 0, "Stale"};
    CGameMode mode;
    TestConnection input;
    CGameModePacketRouter router;
    RegisterDefaultGameModePacketHandlers(router);
    auto receive = [&](const std::vector<u8>& bytes) {
        Require(input.QueueBytes(bytes)
            && ProcessGameModePacketLoop(mode, input, router, 1).packetsDispatched == 1,
            "guild window snapshot did not reach the production handler");
    };

    auto positions = Unhex("60014401");
    positions.resize(324);
    for (u8 slot = 0; slot < 20; ++slot) {
        const size_t offset = 4 + 16 * slot;
        positions[offset] = slot;
        positions[offset + 8] = slot;
    }
    positions[40] = 17;
    positions[48] = 25;
    receive(positions);
    Require(window.positions.size() == 20 && !window.positions.count(99)
        && window.positions.at(2).name == "Officer" && window.positions.at(2).mode == 17
        && window.positions.at(2).tax == 25, "position snapshot replaced names or lost its rights and tax");
    positions[4] = 1;
    positions[40] = 7;
    receive(positions);
    receive(Unhex("60010400"));
    Require(window.positions.size() == 20 && window.positions.at(2).mode == 17,
        "duplicate or empty position snapshot replaced accepted positions");

    auto names = Unhex("66013402");
    names.resize(564);
    for (u8 slot = 0; slot < 20; ++slot) names[4 + 28 * slot] = slot;
    std::memcpy(names.data() + 64, "Captain", 7);
    std::memset(names.data() + 540, 'X', 24);
    receive(names);
    Require(window.positions.size() == 20 && window.positions.at(2).name == "Captain"
        && window.positions.at(2).mode == 17 && window.positions.at(2).tax == 25
        && window.positions.at(19).name == std::string(24, 'X'),
        "position name snapshot lost rights or decoded a fixed name incorrectly");
    names[64] = 'Z';
    names[536] = 18;
    receive(names);
    names[536] = 20;
    receive(names);
    names[536] = 19;
    names[2] = 4;
    Require(router.Dispatch(mode, {0x0166, 564, names.data()}),
        "bad position names did not reach the validation path");
    receive(Unhex("66010400"));
    Require(window.positions.at(2).name == "Captain" && window.positions.size() == 20,
        "malformed position names partially changed the accepted snapshot");

    auto skills = Unhex("62012b000500102701000000030008000900");
    skills.resize(43);
    skills.back() = 1;
    receive(skills);
    const auto& guildSkills = g_session.GetGuildSkillItems();
    Require(guildSkills.size() == 1 && guildSkills.front().SKID == 10000 && guildSkills.front().attackRange == 9
        && guildSkills.front().spcost == 8 && guildSkills.front().upgradable == 1
        && g_session.GetGuildSkillPoint() == 5, "guild skill snapshot lost its row or points");
    mode.m_isReqUpgradeSkillLevel = 1;
    skills[2] = 44;
    skills[4] = 8;
    skills.push_back(0);
    receive(skills);
    Require(guildSkills.size() == 1 && g_session.GetGuildSkillPoint() == 5 && mode.m_isReqUpgradeSkillLevel,
        "partial guild skill row changed learned state or completed the pending upgrade");
    receive(Unhex("620106000300"));
    Require(guildSkills.empty() && g_session.GetGuildSkillPoint() == 3 && !mode.m_isReqUpgradeSkillLevel,
        "valid empty guild skill snapshot failed to replace its state");

    auto bans = Unhex("63015c00");
    bans.resize(92);
    std::memcpy(bans.data() + 4, "Former Member", 13);
    std::memcpy(bans.data() + 52, "Inactive", 8);
    receive(bans);
    Require(window.bans.size() == 1 && window.bans.front().name == "Former Member"
        && window.bans.front().reason == "Inactive", "legacy guild ban fields were decoded at the wrong offsets");
    bans[2] = 4;
    Require(router.Dispatch(mode, {0x0163, 92, bans.data()}) && window.bans.size() == 1,
        "inconsistent ban-list size discarded the accepted row");
    receive(Unhex("63010400"));
    Require(window.bans.empty() && window.positions.size() == 20, "empty ban list touched unrelated guild state");
    window = savedWindow;
    g_session.SetGuildSkillPoint(savedPoints);
    for (const auto& skill : savedSkills) g_session.SetGuildSkillItem(skill);
}

void GuildInfoRefreshProductionSendReplay()
{
    SetCase("guild_info_refresh_production_send", "PK46.02", "PK01.02-final-014f-guild-request-info",
        "UIGuildWnd::SetShow -> Refresh -> SendRefreshRequests -> CRagConnection::SendPacket");
    CRagConnection* const connection = CRagConnection::instance();
    const u32 originalGuildId = g_session.m_localGuild.guildId;
    g_session.m_localGuild.guildId = 0;
    {
        LoopbackPeer peer(*connection);
        UIGuildWnd::SendRefreshRequests();
        const std::vector<u8> captured = peer.ReceiveExact(2);
        Require(captured == std::vector<u8>{0x4D,0x01},
            "guild refresh without a guild did not send only the permissions request");
        connection->Disconnect();
    }
    g_session.m_localGuild.guildId = 0x11223344;
    {
        LoopbackPeer peer(*connection);
        UIGuildWnd::SendRefreshRequests();
        const std::vector<u8> captured = peer.ReceiveExact(32);
        std::vector<u8> expected{0x4D,0x01};
        for (u8 type = 0; type <= 4; ++type) {
            expected.insert(expected.end(), {0x4F,0x01,type,0,0,0});
        }
        Require(captured == expected,
            "guild refresh request order/subtypes differ from the five selected six-byte frames");
        connection->Disconnect();
    }
    g_session.m_localGuild.guildId = originalGuildId;
    std::cout << "{\"case_id\":\"guild_info_refresh_production_send\",\"contract_id\":\"PK46.02\",\"fixture_id\":\"PK01.02-final-014f-guild-request-info\",\"guildless_permissions_only\":true,\"subtypes\":[0,1,2,3,4],\"outcome\":\"PASS\"}" << std::endl;
}

void GuildInviteProductionSendReplay()
{
    SetCase("guild_invite_production_send", "PK46.02", "PK01.02-final-0168-guild-invite",
        "UIPlayerContextMenuWnd -> Commerce::PlayerAction(InviteJoinGuild) -> CRagConnection::SendPacket");
    const u32 savedGuildId = g_session.m_localGuild.guildId;
    const unsigned char savedMaster = g_session.m_localGuild.isMaster;
    const u32 savedPermissions = g_session.m_localGuild.permissions;
    const u32 savedAid = g_session.m_aid;
    const u32 savedGid = g_session.m_gid;
    const u32 targetAid = 0x11223344;
    const u32 localAid = 0x55667788;
    const u32 localGid = 0x99AABBCC;
    g_session.m_localGuild.guildId = 1;
    g_session.m_localGuild.isMaster = 0;
    g_session.m_localGuild.permissions = 0;
    g_session.m_aid = localAid;
    g_session.m_gid = localGid;

    CRagConnection* const connection = CRagConnection::instance();
    connection->Disconnect();
    Require(!ro::commerce::PlayerAction(CGameMode::PlayerContext_InviteJoinGuild, targetAid, "Target"),
        "guild invite sender reported success without an open connection");
    LoopbackPeer peer(*connection);
    Require(!ro::commerce::PlayerAction(CGameMode::PlayerContext_InviteJoinGuild, targetAid, "Target"),
        "guild invite sender bypassed missing invite permission");
    g_session.m_localGuild.permissions = 0x01;
    Require(!ro::commerce::PlayerAction(CGameMode::PlayerContext_InviteJoinGuild, 0, "Target")
        && !ro::commerce::PlayerAction(CGameMode::PlayerContext_InviteJoinGuild, targetAid, ""),
        "guild invite sender accepted zero target or empty name");
    Require(SelectSocket(peer.peer.value, true, false, std::chrono::milliseconds(50)) == 0,
        "rejected guild invite unexpectedly emitted bytes");
    Require(ro::commerce::PlayerAction(CGameMode::PlayerContext_InviteJoinGuild, targetAid, "Target"),
        "permitted production guild invite sender rejected an open loopback connection");
    const std::vector<u8> captured = peer.ReceiveExact(14);
    const std::vector<u8> expected{0x68,0x01,0x44,0x33,0x22,0x11,0x88,0x77,0x66,0x55,0xCC,0xBB,0xAA,0x99};
    Require(captured == expected,
        "production guild invite sender bytes differ from the selected fourteen-byte server frame");
    connection->Disconnect();
    g_session.m_localGuild.guildId = savedGuildId;
    g_session.m_localGuild.isMaster = savedMaster;
    g_session.m_localGuild.permissions = savedPermissions;
    g_session.m_aid = savedAid;
    g_session.m_gid = savedGid;
    std::cout << "{\"case_id\":\"guild_invite_production_send\",\"contract_id\":\"PK46.02\",\"fixture_id\":\"PK01.02-final-0168-guild-invite\",\"permission_gate_checked\":true,\"captured_packet_hex\":\"" << Hex(captured) << "\",\"session_restored\":true,\"outcome\":\"PASS\"}" << std::endl;
}

void RejectWhisperProductionSendReplay()
{
    SetCase("reject_whisper_production_send", "PK46.02", "PK01.02-final-00cf-pm-ignore",
        "UIPlayerContextMenuWnd -> Commerce::PlayerAction(RejectWhispering) -> CRagConnection::SendPacket");
    const std::string maxName(23, 'R');
    const std::string tooLongName(24, 'R');
    const u32 targetAid = 0x11223344;
    CRagConnection* const connection = CRagConnection::instance();
    connection->Disconnect();
    Require(!ro::commerce::PlayerAction(CGameMode::PlayerContext_RejectWhispering, targetAid, maxName),
        "reject-whisper sender reported success without an open connection");
    LoopbackPeer peer(*connection);
    Require(!ro::commerce::PlayerAction(CGameMode::PlayerContext_RejectWhispering, targetAid, "")
        && !ro::commerce::PlayerAction(CGameMode::PlayerContext_RejectWhispering, targetAid, tooLongName)
        && !ro::commerce::PlayerAction(CGameMode::PlayerContext_RejectWhispering, 0, maxName),
        "reject-whisper sender accepted empty/overlength name or zero target");
    Require(SelectSocket(peer.peer.value, true, false, std::chrono::milliseconds(50)) == 0,
        "rejected whisper-ignore request unexpectedly emitted bytes");
    Require(ro::commerce::PlayerAction(CGameMode::PlayerContext_RejectWhispering, targetAid, maxName),
        "production reject-whisper sender rejected the maximum supported name");
    const std::vector<u8> captured = peer.ReceiveExact(27);
    std::vector<u8> expected(27, 0);
    expected[0] = 0xCF;
    std::fill(expected.begin() + 2, expected.begin() + 25, static_cast<u8>('R'));
    Require(captured == expected,
        "production reject-whisper bytes differ from the selected 27-byte server frame");
    connection->Disconnect();
    std::cout << "{\"case_id\":\"reject_whisper_production_send\",\"contract_id\":\"PK46.02\",\"fixture_id\":\"PK01.02-final-00cf-pm-ignore\",\"captured_packet_hex\":\"" << Hex(captured) << "\",\"max_name_accepted\":true,\"overlength_rejected\":true,\"outcome\":\"PASS\"}" << std::endl;
}

void TradeRequestProductionSendReplay()
{
    SetCase("trade_request_production_send", "PK46.02", "PK01.02-final-00e4-trade-request",
        "UIPlayerContextMenuWnd -> Commerce::PlayerAction(RequestDeal) -> CRagConnection::SendPacket");
    const ro::commerce::State savedCommerceState = ro::commerce::state;
    const u32 savedAid = g_session.m_aid;
    const u32 targetAid = 0x11223344;
    g_session.m_aid = 0x55667788;
    ro::commerce::Reset();
    ro::commerce::UpdateTradeContext(1234, {{targetAid, {"Target", 2}}});

    CRagConnection* const connection = CRagConnection::instance();
    connection->Disconnect();
    Require(!ro::commerce::PlayerAction(CGameMode::PlayerContext_RequestDeal, targetAid, "Target"),
        "trade request reported success without an open connection");
    Require(!ro::commerce::state.tradeWaiting && ro::commerce::state.tradeRequestTick == 0,
        "failed trade request entered the pending/waiting state");
    LoopbackPeer peer(*connection);
    Require(ro::commerce::PlayerAction(CGameMode::PlayerContext_RequestDeal, targetAid, "Target"),
        "production trade request rejected the server's maximum accepted distance");
    const std::vector<u8> captured = peer.ReceiveExact(6);
    const std::vector<u8> expected{0xE4,0x00,0x44,0x33,0x22,0x11};
    Require(captured == expected,
        "production trade request bytes differ from the selected six-byte server frame");
    Require(ro::commerce::state.tradeWaiting && ro::commerce::state.partnerId == targetAid
        && ro::commerce::state.partner == "Target",
        "successful trade request did not enter the expected pending state");
    CGameMode mode;
    CGameModePacketRouter router;
    RegisterDefaultGameModePacketHandlers(router);
    TestConnection input;
    const auto dispatch = [&](const std::vector<u8>& bytes) {
        Require(input.QueueBytes(bytes) && ProcessGameModePacketLoop(mode, input, router, 1).packetsDispatched == 1,
            "outgoing trade result did not reach the production router");
    };
    auto& trade = ro::commerce::state;
    dispatch({0xf5, 1, 4, 0x45, 0x33, 0x22, 0x11, 10, 0});
    dispatch({0xf5, 1, 6, 0x44, 0x33, 0x22, 0x11, 10, 0});
    dispatch({0xf5, 1, 4, 0, 0, 0, 0, 0, 0});
    Require(trade.tradeWaiting && trade.trade.visible && trade.partnerId == targetAid,
        "an unrelated or invalid result retired the outgoing request");
    dispatch({0xf5, 1, 1, 0, 0, 0, 0, 0, 0});
    Require(!trade.tradeWaiting && !trade.trade.visible && trade.status == "Trade failed: the other player is unavailable.",
        "an unassigned server failure did not retire the outgoing request");
    dispatch({0xf5, 1, 3, 0x44, 0x33, 0x22, 0x11, 10, 0});
    Require(!trade.tradeActive && !trade.trade.visible, "an orphan acceptance reopened the completed request");
    Require(ro::commerce::PlayerAction(CGameMode::PlayerContext_RequestDeal, targetAid, "Target")
        && peer.ReceiveExact(6) == expected, "the previous failure prevented a new trade request");
    dispatch({0xf5, 1, 0, 0x44, 0x33, 0x22, 0x11, 10, 0});
    Require(!trade.tradeWaiting && !trade.tradeActive && !trade.trade.visible
        && !trade.partnerId && trade.partner.empty() && !trade.tradeRequestTick
        && trade.status == "Trade failed: the other player is too far away.",
        "a matching accept-time distance failure did not retire the outgoing request");
    connection->Disconnect();
    ro::commerce::state = savedCommerceState;
    g_session.m_aid = savedAid;
    std::cout << "{\"case_id\":\"trade_request_production_send\",\"contract_id\":\"PK46.02\",\"fixture_id\":\"PK01.02-final-00e4-trade-request\",\"captured_packet_hex\":\"" << Hex(captured) << "\",\"pending_state_after_success\":true,\"failed_send_not_pending\":true,\"outcome\":\"PASS\"}" << std::endl;
}

void MailComposerProductionSendReplay()
{
    SetCase("mail_composer_production_send", "PK46.02", "PK01.02-final-0246-mail-window-open",
        "UIPlayerContextMenuWnd -> Commerce::PlayerAction(SendMail) -> CRagConnection::SendPacket");
    const ro::commerce::State savedCommerceState = ro::commerce::state;
    const u32 savedAid = g_session.m_aid;
    const u32 targetAid = 0x11223344;
    g_session.m_aid = 0x55667788;
    ro::commerce::Reset();

    CRagConnection* const connection = CRagConnection::instance();
    connection->Disconnect();
    Require(!ro::commerce::PlayerAction(CGameMode::PlayerContext_SendMail, targetAid, "Target"),
        "mail composer sender reported success without an open connection");
    Require(!ro::commerce::state.mail.visible && ro::commerce::state.mailTo.empty()
        && !ro::commerce::state.mailPending,
        "failed draft reset opened or changed the composer");
    LoopbackPeer peer(*connection);
    ro::commerce::state.tradeWaiting = true;
    Require(!ro::commerce::PlayerAction(CGameMode::PlayerContext_SendMail, targetAid, "Target"),
        "mail composer request bypassed the busy transaction guard");
    ro::commerce::state.tradeWaiting = false;
    Require(SelectSocket(peer.peer.value, true, false, std::chrono::milliseconds(50)) == 0,
        "busy mail composer request unexpectedly emitted bytes");
    Require(ro::commerce::PlayerAction(CGameMode::PlayerContext_SendMail, targetAid, "Target"),
        "production mail composer sender rejected an open loopback connection");
    const std::vector<u8> captured = peer.ReceiveExact(4);
    const std::vector<u8> expected{0x46,0x02,0x00,0x00};
    Require(captured == expected,
        "production mail composer bytes differ from the selected four-byte server frame");
    Require(ro::commerce::state.mail.visible && ro::commerce::state.mailTo == "Target",
        "successful mail composer request did not retain its local draft state");
    ro::commerce::state.mailPending = true;
    Require(!ro::commerce::PlayerAction(CGameMode::PlayerContext_SendMail, targetAid, "Other")
        && ro::commerce::state.mailPending && ro::commerce::state.mailTo == "Target",
        "opening a second composer replaced the pending draft");
    Require(SelectSocket(peer.peer.value, true, false, std::chrono::milliseconds(30)) == 0,
        "opening a second composer sent a draft reset while mail was pending");
    connection->Disconnect();
    ro::commerce::state = savedCommerceState;
    g_session.m_aid = savedAid;
    std::cout << "{\"case_id\":\"mail_composer_production_send\",\"contract_id\":\"PK46.02\",\"fixture_id\":\"PK01.02-final-0246-mail-window-open\",\"captured_packet_hex\":\"" << Hex(captured) << "\",\"busy_guard_checked\":true,\"failed_reset_leaves_composer_closed\":true,\"pending_reset_blocked\":true,\"outcome\":\"PASS\"}" << std::endl;
}

bool ReplayRequestCloseStorage();

void StorageTransferProductionReplay()
{
    SetCase("storage_transfer_production", "PK38.02", "selected-0094-00f7-storage",
        "storage quantity prompt -> game-mode sender and storage mutation router");
    constexpr u16 inventorySlot = 100;
    constexpr u16 storageSlot = 70;
    Require(!g_session.IsStorageOpen() && !g_session.GetInventoryItemByIndex(inventorySlot),
        "storage fixture requires closed storage and a free inventory slot");
    CGameMode mode;
    auto* oldMode = SkillPacketReplayAccess::Current();
    const auto oldType = SkillPacketReplayAccess::CurrentType();
    SkillPacketReplayAccess::SetCurrent(&mode);
    CGameModePacketRouter router;
    RegisterDefaultGameModePacketHandlers(router);
    TestConnection input;
    const auto dispatch = [&](const std::vector<u8>& bytes) {
        Require(input.QueueBytes(bytes) && ProcessGameModePacketLoop(mode, input, router, 1).packetsDispatched == 1,
            "storage frame did not dispatch");
    };
    auto* connection = CRagConnection::instance();
    connection->Disconnect();
    LoopbackPeer peer(*connection);
    dispatch({0xf2, 0, 2, 0, 0x58, 2});
    Require(g_windowMgr.m_storageWnd && g_windowMgr.m_storageWnd->m_show,
        "storage status did not open the storage panel");
    ITEM_INFO item{};
    item.m_itemIndex = inventorySlot;
    item.SetItemId(501);
    item.m_num = 2;
    g_session.SetInventoryItem(item);
    auto* prompt = static_cast<UINpcInputWnd*>(g_windowMgr.MakeWindow(UIWindowMgr::WID_NPCINPUTWND));
    Require(prompt, "storage fixture could not open the amount prompt");
    prompt->OpenGameNumberPrompt("Store", CGameMode::GameMsg_RequestStorageStoreItem, inventorySlot, 5, 5, nullptr, 502);
    prompt->HandleKeyDown(VK_RETURN);
    Require(SelectSocket(peer.peer.value, true, false, std::chrono::milliseconds(30)) == 0,
        "stale storage prompt sent a request");
    prompt->OpenGameNumberPrompt("Store", CGameMode::GameMsg_RequestStorageStoreItem, inventorySlot, 5, 5, nullptr, 501);
    prompt->HandleKeyDown(VK_RETURN);
    Require(peer.ReceiveExact(14) == std::vector<u8>{0x94,0,0,0,0,0,0,100,0,0,2,0,0,0},
        "store frame or current-stack clamp differs");
    Require(g_session.GetInventoryItemByIndex(inventorySlot)->m_num == 2, "store changed inventory before its reply");
    const std::vector<u8> add{0xc4,1,70,0,2,0,0,0,0xf5,1,0,1,0,0,0,0,0,0,0,0,0,0};
    dispatch(add);
    dispatch({0xf2,0,3,0,0x58,2});
    dispatch({0xaf,0,100,0,2,0});
    Require(!g_session.GetInventoryItemByIndex(inventorySlot) && g_session.GetStorageItemByIndex(storageSlot)->m_num == 2,
        "store replies did not move the stack");
    Require(mode.SendMsg(CGameMode::GameMsg_RequestStorageWithdrawItem, storageSlot, 2, 501)
        && peer.ReceiveExact(22) == std::vector<u8>{0xf7,0,0,0,0,0,0,0,0,0,0,0,0,0,70,0,0,0,2,0,0,0},
        "withdraw frame differs");
    dispatch({0xf6,0,70,0,0,0,0,0});
    dispatch({0xf6,0,70,0,3,0,0,0});
    const auto* retained = g_session.GetStorageItemByIndex(storageSlot);
    Require(retained && retained->m_num == 2, "failed or oversized withdrawal changed storage");
    Require(mode.SendMsg(CGameMode::GameMsg_RequestStorageWithdrawItem, storageSlot, 2, 501)
        && peer.ReceiveExact(22) == std::vector<u8>{0xf7,0,0,0,0,0,0,0,0,0,0,0,0,0,70,0,0,0,2,0,0,0},
        "withdrawal could not retry after rejection");
    std::vector<u8> award(29, 0);
    award[0] = 0xd4;
    award[1] = 2;
    award[2] = 100;
    award[4] = 2;
    award[6] = 0xf5;
    award[7] = 1;
    award[8] = 1;
    dispatch(award);
    dispatch({0xf2,0,2,0,0x58,2});
    dispatch({0xf6,0,70,0,2,0,0,0});
    Require(!g_session.GetStorageItemByIndex(storageSlot) && g_session.GetStorageCurrentCount() == 2
        && g_session.GetInventoryItemByIndex(inventorySlot)->m_num == 2,
        "storage removal subtracted from the authoritative slot count a second time");
    dispatch(add);
    prompt->OpenGameNumberPrompt("Withdraw", CGameMode::GameMsg_RequestStorageWithdrawItem, storageSlot, 2, 2, nullptr, 501);
    const std::array<u8, 1> shortClose{0xf8};
    Require(router.Dispatch(mode, PacketView{0x00f8, 1, shortClose.data()})
            && g_session.IsStorageOpen() && g_session.GetStorageItemByIndex(storageSlot)
            && prompt->IsGameNumberPromptFor(CGameMode::GameMsg_RequestStorageWithdrawItem),
        "short storage close changed storage or its prompt");
    dispatch({0xf2, 0, 0, 0, 0x58, 2});
    Require(g_session.IsStorageOpen() && g_session.GetStorageCurrentCount() == 0
            && g_session.GetStorageMaxCount() == 600 && !g_session.GetStorageItemByIndex(storageSlot)
            && g_windowMgr.m_storageWnd->m_show
            && !prompt->IsGameNumberPromptFor(CGameMode::GameMsg_RequestStorageWithdrawItem),
        "empty refresh did not clear stale storage rows and their prompt while keeping storage open");
    prompt->OpenGameNumberPrompt("Store", CGameMode::GameMsg_RequestStorageStoreItem, inventorySlot, 2, 2, nullptr, 501);
    dispatch({0xf2, 0, 0, 0, 0x58, 2});
    Require(prompt->IsGameNumberPromptFor(CGameMode::GameMsg_RequestStorageStoreItem),
        "empty storage refresh dismissed a valid deposit prompt");
    Require(input.QueueBytes({0xf8}) && ProcessGameModePacketLoop(mode, input, router, 1).packetsDispatched == 0
            && g_session.IsStorageOpen() && prompt->IsGameNumberPromptFor(CGameMode::GameMsg_RequestStorageStoreItem),
        "partial storage close took effect before its second byte");
    dispatch({0});
    dispatch(add);
    Require(!g_session.IsStorageOpen() && g_session.GetStorageMaxCount() == 0 && !g_windowMgr.m_storageWnd->m_show
            && !g_session.GetStorageItemByIndex(storageSlot)
            && !prompt->IsGameNumberPromptFor(CGameMode::GameMsg_RequestStorageStoreItem),
        "storage close retained its window or prompt or accepted a subsequent delta");
    dispatch({0xf2, 0, 0, 0, 0x58, 2});
    Require(g_session.IsStorageOpen() && g_windowMgr.m_storageWnd->m_show
            && !g_session.GetStorageItemByIndex(storageSlot), "storage reopen reused a stale item");
    dispatch(add);
    dispatch({0xf8, 0});
    Require(!g_session.IsStorageOpen() && !g_session.GetStorageItemByIndex(storageSlot),
        "storage close retained a populated row");
    connection->Disconnect();
    g_session.RemoveInventoryItem(inventorySlot, 0);
    g_windowMgr.DeleteWindow(prompt);
    SkillPacketReplayAccess::Restore(oldMode, oldType);
}

void StorageCloseProductionSendReplay()
{
    SetCase("storage_close_production_send", "PK46.02", "PK01.02-final-0193-close-kafra",
        "UIStorageWnd::OnButton(Close) -> GameMsg_RequestStorageClose -> RequestCloseStorage -> CRagConnection::SendPacket");
    const bool savedStorageOpen = g_session.m_storageOpen;
    g_session.m_storageOpen = false;
    CRagConnection* const connection = CRagConnection::instance();
    connection->Disconnect();
    Require(!ReplayRequestCloseStorage(),
        "storage close sender reported success without an open connection");
    LoopbackPeer peer(*connection);
    Require(!ReplayRequestCloseStorage(), "storage close sender bypassed the storage-open guard");
    Require(SelectSocket(peer.peer.value, true, false, std::chrono::milliseconds(50)) == 0,
        "closed-storage request unexpectedly emitted bytes");
    g_session.m_storageOpen = true;
    Require(ReplayRequestCloseStorage(),
        "production storage close sender rejected an open loopback connection");
    const std::vector<u8> captured = peer.ReceiveExact(2);
    const std::vector<u8> expected{0x93,0x01};
    Require(captured == expected,
        "production storage close sender bytes differ from the selected two-byte server frame");
    connection->Disconnect();
    g_session.m_storageOpen = savedStorageOpen;
    std::cout << "{\"case_id\":\"storage_close_production_send\",\"contract_id\":\"PK46.02\",\"fixture_id\":\"PK01.02-final-0193-close-kafra\",\"captured_packet_hex\":\"" << Hex(captured) << "\",\"storage_guard_checked\":true,\"session_restored\":true,\"outcome\":\"PASS\"}" << std::endl;
}

void MailSendProductionReplay()
{
    SetCase("mail_send_production_replay", "PK46.02", "PK01.02-final-0248-mail-send",
        "Commerce::Action(mail) -> variable 0x0248 builder -> CRagConnection::SendPacket");
    const ro::commerce::State savedCommerceState = ro::commerce::state;
    ro::commerce::Reset();
    auto makeMail = [](std::string recipient, std::string subject, std::string body) {
        ro::commerce::Command command;
        command.action = "mail";
        command.text = std::move(recipient);
        command.subject = std::move(subject);
        command.body = std::move(body);
        return command;
    };
    const ro::commerce::Command shortMail = makeMail("Recipient", "Subject", "Hi");
    ro::commerce::state.mail.visible = true;
    CRagConnection* const connection = CRagConnection::instance();
    connection->Disconnect();
    Require(!ro::commerce::Action(shortMail), "mail sender reported success without an open connection");
    Require(!ro::commerce::state.mailPending,
        "failed mail send entered the pending-result state");
    LoopbackPeer peer(*connection);
    Require(!ro::commerce::Action(makeMail("", "Subject", "Body"))
        && !ro::commerce::Action(makeMail(std::string(24, 'R'), "Subject", "Body"))
        && !ro::commerce::Action(makeMail("Recipient", "", "Body"))
        && !ro::commerce::Action(makeMail("Recipient", std::string(40, 'S'), "Body"))
        && !ro::commerce::Action(makeMail("Recipient", "Subject", std::string(200, 'B')))
        && !ro::commerce::Action(makeMail("Recipient", "Subject", std::string("a\0b", 3))),
        "mail sender accepted an invalid length or embedded NUL");
    ro::commerce::state.mailPending = true;
    Require(!ro::commerce::Action(shortMail), "mail sender accepted a second request while one was pending");
    ro::commerce::state.mailPending = false;
    Require(SelectSocket(peer.peer.value, true, false, std::chrono::milliseconds(50)) == 0,
        "rejected mail request unexpectedly emitted bytes");

    const std::string recipient(23, 'R');
    const std::string subject(39, 'S');
    const std::string body(199, 'B');
    Require(ro::commerce::Action(makeMail(recipient, subject, body)),
        "production mail sender rejected the maximum accepted field sizes");
    const std::vector<u8> captured = peer.ReceiveExact(269);
    std::vector<u8> expected(269, 0);
    expected[0] = 0x48;
    expected[1] = 0x02;
    expected[2] = 0x0d;
    expected[3] = 0x01;
    std::fill(expected.begin() + 4, expected.begin() + 27, static_cast<u8>('R'));
    std::fill(expected.begin() + 28, expected.begin() + 67, static_cast<u8>('S'));
    expected[68] = 200;
    std::fill(expected.begin() + 69, expected.begin() + 268, static_cast<u8>('B'));
    Require(captured == expected,
        "production mail sender bytes differ from the independent maximum-size frame fixture");
    Require(ro::commerce::state.mailPending,
        "successful mail send did not enter the pending-result state");
    ro::commerce::state.mailPending = false;
    Require(ro::commerce::Action(shortMail),
        "production mail sender rejected short valid text fields");
    const std::vector<u8> capturedShort = peer.ReceiveExact(72);
    std::vector<u8> expectedShort(72, 0);
    expectedShort[0] = 0x48;
    expectedShort[1] = 0x02;
    expectedShort[2] = 0x48;
    std::copy(shortMail.text.begin(), shortMail.text.end(), expectedShort.begin() + 4);
    std::copy(shortMail.subject.begin(), shortMail.subject.end(), expectedShort.begin() + 28);
    expectedShort[68] = 3;
    expectedShort[69] = 'H';
    expectedShort[70] = 'i';
    Require(capturedShort == expectedShort,
        "short production mail frame differs in field padding, length, or body termination");
    Require(ro::commerce::state.mailPending,
        "successful short mail send did not enter the pending-result state");
    connection->Disconnect();
    ro::commerce::state = savedCommerceState;
    std::cout << "{\"case_id\":\"mail_send_production_replay\",\"contract_id\":\"PK46.02\",\"fixture_id\":\"PK01.02-final-0248-mail-send\",\"captured_lengths\":[269,72],\"recipient_subject_body_limits_checked\":true,\"short_field_padding_and_body_terminator_checked\":true,\"pending_after_success\":true,\"outcome\":\"PASS\"}" << std::endl;
}

bool ReplaySendMapLoadEndAckPacket();
void ReplayAdvanceMapLoading(CGameMode& mode, u32 now);

void MailResultProductionReceiveReplay()
{
    SetCase("mail_result_production_receive", "PK46.02", "PK01.02-final-0249-mail-result",
        "ProcessGameModePacketLoop -> production packet router -> Commerce::Receive");
    const ro::commerce::State savedCommerceState = ro::commerce::state;
    ro::commerce::Reset();
    CGameMode mode;
    TestConnection connection;
    CGameModePacketRouter& router = GetProductionGameModePacketRouter();
    router.Clear();
    RegisterDefaultGameModePacketHandlers(router);

    ro::commerce::state.mail.visible = true;
    ro::commerce::state.mailPending = true;
    ro::commerce::Command close;
    close.action = "close";
    close.to = "mail";
    Require(!ro::commerce::Action(close) && ro::commerce::state.mail.visible,
        "closing the composer hid a pending submission");
    const std::vector<u8> failure{0x49, 0x02, 0x01};
    Require(connection.QueueBytes(std::vector<u8>(failure.begin(), failure.begin() + 2)),
        "could not queue partial mail-result frame");
    const GameModePacketLoopResult partial = ProcessGameModePacketLoop(mode, connection, router, 1);
    Require(partial.packetsProcessed == 0 && ro::commerce::state.mailPending
        && ro::commerce::state.mail.visible,
        "partial mail-result frame changed pending or composer state");
    Require(connection.QueueBytes(std::vector<u8>(failure.begin() + 2, failure.end())),
        "could not complete mail-result frame");
    const GameModePacketLoopResult failed = ProcessGameModePacketLoop(mode, connection, router, 1);
    Require(failed.packetsProcessed == 1 && failed.packetsDispatched == 1
        && !ro::commerce::state.mailPending && ro::commerce::state.mail.visible
        && ro::commerce::state.status == "Mail could not be sent.",
        "production mail failure result did not clear pending state and retain the composer");

    ro::commerce::state.mailPending = true;
    const std::vector<u8> success{0x49, 0x02, 0x00};
    Require(connection.QueueBytes(success), "could not queue successful mail-result frame");
    const GameModePacketLoopResult sent = ProcessGameModePacketLoop(mode, connection, router, 1);
    Require(sent.packetsProcessed == 1 && sent.packetsDispatched == 1
        && !ro::commerce::state.mailPending && !ro::commerce::state.mail.visible
        && ro::commerce::state.status == "Mail sent.",
        "production mail success result did not clear pending state and close the composer");
    ro::commerce::state.mail.visible = true;
    ro::commerce::state.status.clear();
    Require(connection.QueueBytes(success)
        && ProcessGameModePacketLoop(mode, connection, router, 1).packetsDispatched == 1
        && ro::commerce::state.mail.visible && ro::commerce::state.status.empty(),
        "unsolicited mail result closed a fresh composer");
    ro::commerce::state = savedCommerceState;
    std::cout << "{\"case_id\":\"mail_result_production_receive\",\"contract_id\":\"PK46.02\",\"fixture_id\":\"PK01.02-final-0249-mail-result\",\"partial_frame_buffered\":true,\"failure_retained_composer\":true,\"success_closed_composer\":true,\"outcome\":\"PASS\"}" << std::endl;
}

void MailDraftAttachmentProductionReplay()
{
    SetCase("mail_draft_attachment_production", "PK32.04", "selected-legacy-0247-0255",
        "Commerce composer actions and production receive router");
    using namespace ro::commerce;
    const State saved = state;
    const auto oldItems = g_session.GetInventoryItems();
    Reset();
    g_session.ClearInventoryItems();
    ITEM_INFO item;
    item.m_itemIndex = 7;
    item.SetItemId(501);
    item.m_num = 5;
    g_session.SetInventoryItem(item);
    state.mail.visible = true;
    CRagConnection* connection = CRagConnection::instance();
    connection->Disconnect();
    Command stage;
    stage.action = "stageMailItem";
    stage.index = 7;
    stage.itemId = 501;
    stage.amount = 2;
    Require(!Action(stage) && !state.mailAttachment.pending, "failed send staged an attachment");
    LoopbackPeer peer(*connection);

    auto zeny = stage;
    zeny.index = 0;
    Require(!Action(zeny), "selected profile accepted the rejected index-zero staging path");
    auto invalid = stage;
    invalid.itemId = 502;
    Require(!Action(invalid), "changed inventory item was accepted");
    const std::vector<u8> request{0x47, 0x02, 7, 0, 2, 0, 0, 0};
    Require(Action(stage) && peer.ReceiveExact(8) == request && state.mailAttachment.pending
        && !state.mailAttachment.staged, "mail staging did not wait for its acknowledgement");
    Command close;
    close.action = "close";
    close.to = "mail";
    Require(!Action(close) && !Action(stage), "pending staging allowed a close or another unkeyed request");
    CGameMode mode;
    CGameModePacketRouter router;
    RegisterDefaultGameModePacketHandlers(router);
    TestConnection input;
    const auto dispatch = [&](const std::vector<u8>& frame) {
        Require(input.QueueBytes(frame) && ProcessGameModePacketLoop(mode, input, router, 1).packetsDispatched == 1,
            "mail attachment packet did not reach production router");
    };
    dispatch({0x55, 0x02, 8, 0, 0});
    Require(state.mailAttachment.pending && !state.mailAttachment.staged, "wrong slot settled the attachment");
    const auto statusBeforeInvalidStage = state.status;
    dispatch({0x55, 0x02, 7, 0, 2});
    Require(state.mailAttachment.pending && state.mailAttachment.pending->amount == 2
        && !state.mailAttachment.staged && state.status == statusBeforeInvalidStage,
        "invalid staging result settled the pending attachment");
    dispatch({0x55, 0x02, 7, 0, 1});
    Require(!state.mailAttachment.pending && !state.mailAttachment.staged, "refusal displayed a staged item");
    Require(Action(stage) && peer.ReceiveExact(8) == request, "retry after refusal failed");
    dispatch({0x55, 0x02, 7, 0, 0});
    Require(state.mailAttachment.staged && state.mailAttachment.staged->amount == 2
        && g_session.GetInventoryItemByIndex(7)->m_num == 5, "acknowledgement mutated inventory or lost the draft");
    Command mail;
    mail.action = "mail";
    mail.text = "Recipient";
    mail.subject = "Subject";
    item.m_num = 1;
    g_session.SetInventoryItem(item);
    Require(!Action(mail), "mail submitted an attachment with insufficient stock");
    item.m_num = 5;
    g_session.SetInventoryItem(item);
    Require(Action(mail) && peer.ReceiveExact(70)[0] == 0x48, "staged mail did not enter send");
    dispatch({0x49, 0x02, 2});
    Require(state.mailPending && state.mail.visible && state.mailAttachment.staged
        && !state.mailAttachment.needsReset && !Action(close),
        "invalid legacy send result unlocked the pending composer or changed the attachment");
    dispatch({0x49, 0x02, 1});
    Require(state.mail.visible && state.mailAttachment.needsReset && !Action(mail),
        "ambiguous send refusal allowed replay with stale attachments");
    Command clear;
    clear.action = "clearMailItem";
    const std::vector<u8> reset{0x46, 0x02, 0, 0};
    const std::vector<u8> clearRequest{0x47, 0x02, 7, 0, 0, 0, 0, 0};
    Require(Action(clear) && peer.ReceiveExact(8) == clearRequest && state.mailAttachment.staged
        && state.mailAttachment.pending, "clear request did not retain ownership through its acknowledgement");
    dispatch({0x55, 0x02, 7, 0, 0});
    Require(!state.mailAttachment.staged && !state.mailAttachment.pending && state.mail.visible,
        "attachment clear acknowledgement did not free the composer");
    Require(Action(stage) && peer.ReceiveExact(8) == request, "could not restage after reset");
    state.mailAttachment.sentAt -= 15000;
    Require(MailStageTimedOut(GetTickCount()) && Action(close) && !state.mail.visible
        && state.mailAttachment.pending, "timed-out composer close discarded reply ownership");
    dispatch({0x55, 0x02, 7, 0, 0});
    Require(state.mailAttachment.staged && state.mailAttachment.needsReset,
        "late staging reply allowed a hidden attachment to be sent");
    const u32 target = g_session.m_aid == 24 ? 25 : 24;
    Require(PlayerAction(CGameMode::PlayerContext_SendMail, target, "Other") && state.mail.visible
        && state.mailTo != "Other" && !Action(mail),
        "opening another composer reassigned a hidden attachment");
    Require(Action(clear) && peer.ReceiveExact(8) == clearRequest, "could not clear the recovered draft");
    dispatch({0x55, 0x02, 7, 0, 0});
    Require(Action(close) && peer.ReceiveExact(4) == reset && !state.mail.visible,
        "cleared composer could not close");
    connection->Disconnect();
    g_session.ClearInventoryItems();
    for (const auto& old : oldItems) g_session.SetInventoryItem(old);
    state = saved;
    std::cout << "{\"case_id\":\"mail_draft_attachment_production\",\"contract_id\":\"PK32.04\",\"outcome\":\"PASS\"}\n";
}

void MailInboxProductionReplay()
{
    SetCase("mail_inbox_production", "PK32.02", "selected-legacy-mail",
        "Commerce action and production receive router");
    using namespace ro::commerce;
    const State saved = state;
    Reset();
    auto* connection = CRagConnection::instance();
    connection->Disconnect();
    LoopbackPeer peer(*connection);
    CGameMode mode;
    CGameModePacketRouter router;
    RegisterDefaultGameModePacketHandlers(router);
    TestConnection input;
    const auto dispatch = [&](const std::vector<u8>& frame) {
        Require(input.QueueBytes(frame)
            && ProcessGameModePacketLoop(mode, input, router, 1).packetsDispatched == 1,
            "legacy mail frame did not reach the production route");
    };
    dispatch({0x60, 0x02, 0, 0, 0, 0});
    Require(state.mailInbox.visible && peer.ReceiveExact(2) == std::vector<u8>{0x3f, 0x02},
        "server-opened inbox did not refresh");
    state.mail.visible = true;
    dispatch({0x60, 0x02, 0, 0, 0, 0});
    dispatch({0x60, 0x02, 0, 0, 0, 1});
    Require(state.mailInbox.visible && state.mail.visible && state.inbox.openRefreshPending,
        "invalid mailbox flag changed visibility or the deferred refresh");
    dispatch({0x60, 0x02, 1, 0, 0, 0});
    state.mail.visible = false;
    UpdateMailInbox(GetTickCount());
    Require(!state.mailInbox.visible && !state.inbox.openRefreshPending
        && SelectSocket(peer.peer.value, true, false, std::chrono::milliseconds(30)) == 0,
        "closing the inbox left its deferred open refresh queued");
    state.mail.visible = true;
    dispatch({0x60, 0x02, 0, 0, 0, 0});
    Require(state.mailInbox.visible && state.mail.visible
        && SelectSocket(peer.peer.value, true, false, std::chrono::milliseconds(30)) == 0,
        "opening the inbox refreshed over the active composer");
    state.mail.visible = false;
    state.mailAttachment.staged.emplace();
    UpdateMailInbox(GetTickCount());
    Require(SelectSocket(peer.peer.value, true, false, std::chrono::milliseconds(30)) == 0,
        "opening the inbox refreshed over a staged attachment");
    state.mailAttachment.staged.reset();
    UpdateMailInbox(GetTickCount());
    Require(peer.ReceiveExact(2) == std::vector<u8>{0x3f, 0x02} && !state.inbox.openRefreshPending,
        "server-opened inbox did not refresh after the composer and attachment cleared");
    UpdateMailInbox(GetTickCount());
    Require(SelectSocket(peer.peer.value, true, false, std::chrono::milliseconds(30)) == 0,
        "deferred mailbox open sent more than one refresh");
    const auto makeList = [](int count) {
        const int size = 8 + 73 * count;
        std::vector<u8> frame(size, 0);
        frame[0] = 0x40;
        frame[1] = 0x02;
        frame[2] = static_cast<u8>(size);
        frame[3] = static_cast<u8>(size >> 8);
        frame[4] = static_cast<u8>(count);
        for (int i = 0; i < count; ++i) {
            auto row = frame.begin() + 8 + i * 73;
            row[0] = static_cast<u8>(i + 1);
            std::fill_n(row + 4, 40, 'T');
            row[45] = 'A';
            row[69] = 17;
        }
        return frame;
    };
    dispatch(makeList(0));
    Require(state.inbox.headers.empty(), "empty inbox created rows");
    auto list = makeList(30);
    Require(input.QueueBytes({list[0], list[1], list[2]})
        && ProcessGameModePacketLoop(mode, input, router, 1).packetsProcessed == 0,
        "partial inbox frame was consumed");
    dispatch(std::vector<u8>(list.begin() + 3, list.end()));
    Require(state.inbox.headers.size() == 30 && state.inbox.headers.at(1).title == std::string(40, 'T')
        && state.inbox.headers.at(1).sender == "A" && state.inbox.headers.at(1).sentAt == 17,
        "selected inbox layout lost list fields");
    dispatch(makeList(31));
    auto malformedList = makeList(2);
    malformedList[81] = 1;
    dispatch(malformedList);
    Require(state.inbox.headers.size() == 30, "invalid inbox replaced valid state");

    Command readMail;
    readMail.action = "readMail";
    readMail.target = 1;
    state.mail.visible = true;
    Require(!Action(readMail), "mail read was allowed with an active composer");
    state.mail.visible = false;
    Require(Action(readMail) && peer.ReceiveExact(6) == std::vector<u8>{0x41, 0x02, 1, 0, 0, 0},
        "client did not request the selected mail ID");
    readMail.target = 2;
    Require(!Action(readMail) && state.inbox.selectedId == 1, "second click retargeted pending read");
    dispatch({0x74, 0x02, 2, 0, 0, 0, 1, 0});
    Require(state.inbox.pendingReadId == 1, "unrelated return failure settled read");
    std::vector<u8> detail(104, 0);
    detail[0] = 0x42; detail[1] = 0x02; detail[2] = 104; detail[4] = 1;
    detail[8] = 'T'; detail[48] = 'A';
    detail[76] = 25; detail[80] = 2; detail[84] = 0xf5; detail[85] = 1; detail[91] = 7;
    detail[99] = 3; detail[100] = 'H'; detail[101] = 'e'; detail[102] = 'y';
    auto malformedDetail = detail;
    malformedDetail.back() = '!';
    dispatch(malformedDetail);
    Require(state.inbox.details.empty() && state.inbox.pendingReadId == 1,
        "unterminated detail settled the read");
    dispatch(detail);
    const auto& opened = state.inbox.details.at(1);
    Require(!state.inbox.pendingReadId && state.inbox.headers.at(1).read && opened.body == "Hey"
        && opened.zeny == 25 && opened.itemAmount == 2 && opened.item.GetItemId() == 501
        && opened.item.m_slot[0] == 7, "selected detail lost message or attachment fields");

    Command claimMail;
    claimMail.action = "claimMail";
    claimMail.target = 1;
    const std::vector<u8> claimRequest{0x44, 0x02, 1, 0, 0, 0};
    const std::vector<u8> detailRequest{0x41, 0x02, 1, 0, 0, 0};
    const std::vector<u8> claimSuccess{0x45, 0x02, 0};
    auto emptyDetail = detail;
    std::fill(emptyDetail.begin() + 76, emptyDetail.begin() + 99, 0);
    const auto beginClaim = [&] {
        Require(Action(claimMail) && peer.ReceiveExact(6) == claimRequest && state.inbox.claim,
            "claim did not capture the selected mail ID");
    };

    if (!g_session.GetSelectedCharacterInfo()) g_session.SetSelectedCharacterAppearance({});
    auto* character = g_session.GetMutableSelectedCharacterInfo();
    const int originalMoney = character->money;
    character->money = 1000;
    constexpr u16 attachmentSlot = 43;
    std::optional<ITEM_INFO> previousItem;
    if (const auto* item = g_session.GetInventoryItemByIndex(attachmentSlot)) {
        previousItem = *item;
        g_session.RemoveInventoryItem(attachmentSlot, item->m_num);
    }
    beginClaim();
    dispatch({0x45, 0x02, 1});
    Require(peer.ReceiveExact(6) == detailRequest && state.inbox.claim,
        "Zeny-limit refusal did not request claim readback");
    dispatch(detail);
    Require(!state.inbox.claim && state.status.find("Zeny limit") != std::string::npos
        && character->money == 1000 && !g_session.GetInventoryItemByIndex(attachmentSlot),
        "Zeny-limit refusal granted an attachment or reported the wrong cause");

    beginClaim();
    const std::vector<u8> itemDelivery{
        0xd4, 0x02, 43, 0, 2, 0, 0xf5, 1, 1, 0, 0, 7, 0, 0, 0,
        0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0,
    };
    dispatch(itemDelivery);
    const auto* deliveredItem = g_session.GetInventoryItemByIndex(attachmentSlot);
    Require(deliveredItem && deliveredItem->GetItemId() == 501 && deliveredItem->m_num == 2
        && deliveredItem->m_slot[0] == 7 && character->money == 1000
        && state.inbox.claim->successesRemaining == 2,
        "item delivery failed to update inventory independently of the claim acknowledgement");
    dispatch(claimSuccess);
    Require(state.inbox.claim && state.inbox.claim->successesRemaining == 1
        && state.inbox.details.at(1).zeny == 25 && !Action(claimMail),
        "first success in a combined claim changed counts or released the claim");
    readMail.target = 2;
    Require(Action(readMail) && peer.ReceiveExact(6) == std::vector<u8>{0x41, 0x02, 2, 0, 0, 0},
        "claim blocked reading an unrelated message");
    auto secondDetail = emptyDetail;
    secondDetail[4] = 2;
    dispatch(secondDetail);
    dispatch({0xb1, 0x00, 20, 0, 0x01, 0x04, 0, 0});
    Require(character->money == 1025 && state.inbox.claim->successesRemaining == 1,
        "Zeny delivery failed to update the character independently of the claim acknowledgement");
    dispatch(claimSuccess);
    Require(peer.ReceiveExact(6) == detailRequest && state.inbox.selectedId == 2,
        "claim readback used the UI selection instead of its original message ID");
    dispatch(emptyDetail);
    Require(!state.inbox.claim && !state.inbox.details.at(1).zeny
        && !state.inbox.details.at(1).itemAmount && state.inbox.selectedId == 2,
        "both successes and readback did not settle the original claim");
    dispatch(claimSuccess);
    Require(character->money == 1025 && g_session.GetInventoryItemByIndex(attachmentSlot)->m_num == 2
        && !state.inbox.claim, "late claim acknowledgement changed delivered assets");
    character->money = originalMoney;
    g_session.RemoveInventoryItem(attachmentSlot, 2);
    if (previousItem) g_session.SetInventoryItem(*previousItem);

    readMail.target = 1;
    Require(Action(readMail) && peer.ReceiveExact(6) == detailRequest, "could not stage claim denial");
    dispatch(detail);
    beginClaim();
    state.mail.visible = true;
    Command refreshMail;
    refreshMail.action = "refreshMail";
    Require(!Action(refreshMail), "inbox refresh was allowed during composition");
    dispatch({0x45, 0x02, 2});
    Require(SelectSocket(peer.peer.value, true, false, std::chrono::milliseconds(30)) == 0,
        "claim refusal started a compose-clearing readback while composing");
    state.mail.visible = false;
    Command checkClaim;
    checkClaim.action = "checkMailClaim";
    Require(Action(checkClaim) && peer.ReceiveExact(6) == detailRequest,
        "capacity refusal could not check current attachments");
    UpdateMailInbox(state.inbox.pendingReadSentAt + 15000);
    Require(state.inbox.claim && state.inbox.claim->needsReadback
        && !state.inbox.claim->terminalReadRequested && !state.inbox.pendingReadId
        && !Action(claimMail), "timed-out readback released an unresolved claim");
    Require(Action(checkClaim) && peer.ReceiveExact(6) == detailRequest,
        "timed-out readback could not be retried");
    dispatch(detail);
    Require(!state.inbox.claim && state.inbox.details.at(1).itemAmount == 2,
        "capacity refusal removed the still-attached item");

    beginClaim();
    state.inbox.claim->sentAt -= 15000;
    Require(Action(checkClaim) && peer.ReceiveExact(6) == detailRequest,
        "timed-out claim could not check the original message");
    dispatch(emptyDetail);
    Require(state.inbox.claim && !Action(claimMail),
        "reservation readback was treated as successful delivery without an acknowledgement");
    dispatch(claimSuccess);
    Require(state.inbox.claim && state.inbox.claim->successesRemaining == 1
        && !Action(claimMail), "partial delivery allowed a new unkeyed claim");
    Require(Action(checkClaim) && peer.ReceiveExact(6) == detailRequest,
        "partial delivery could not check the original message");
    dispatch(claimSuccess);
    dispatch(emptyDetail);
    Require(state.inbox.claim && state.inbox.claim->needsReadback,
        "a read sent before terminal acknowledgement settled the claim");
    UpdateMailInbox(GetTickCount());
    Require(peer.ReceiveExact(6) == detailRequest && state.inbox.claim->terminalReadRequested,
        "terminal receipt did not resume readback after the earlier read completed");
    dispatch(emptyDetail);
    Require(!state.inbox.claim, "post-acknowledgement readback did not settle the claim");

    Command deleteMail;
    deleteMail.action = "deleteMail";
    deleteMail.target = 1;
    Command returnMail = deleteMail;
    returnMail.action = "returnMail";
    const std::vector<u8> deleteRequest{0x43, 0x02, 1, 0, 0, 0};
    std::vector<u8> returnRequest(30, 0);
    returnRequest[0] = 0x73; returnRequest[1] = 0x02; returnRequest[2] = 1; returnRequest[6] = 'A';
    Require(Action(deleteMail) && peer.ReceiveExact(6) == deleteRequest
        && state.inbox.headers.count(1) && state.inbox.removal,
        "delete did not retain the row pending the server acknowledgement");
    dispatch({0x74, 0x02, 1, 0, 0, 0, 1, 0});
    dispatch({0x57, 0x02, 2, 0, 0, 0, 0, 0});
    Require(state.inbox.removal && state.inbox.headers.count(2),
        "a wrong-family or wrong-ID result changed inbox state");
    const auto statusBeforeInvalidDelete = state.status;
    dispatch({0x57, 0x02, 1, 0, 0, 0, 0, 1});
    Require(state.inbox.removal && state.inbox.removal->id == 1
        && state.inbox.headers.count(1) && state.status == statusBeforeInvalidDelete,
        "invalid delete result settled the pending operation");
    state.inbox.removal->sentAt -= 15000;
    dispatch({0x60, 0x02, 1, 0, 0, 0});
    dispatch({0x60, 0x02, 0, 0, 0, 0});
    Require(MailRemovalTimedOut(GetTickCount()) && peer.ReceiveExact(2) == std::vector<u8>{0x3f, 0x02}
        && !Action(readMail) && !Action(returnMail), "reopening a timed-out operation lost reply ownership");
    dispatch(makeList(2));
    Require(state.inbox.removal && !Action(deleteMail),
        "a refreshed inbox still listing the message released the pending deletion");
    dispatch({0x57, 0x02, 1, 0, 0, 0, 1, 0});
    Require(!state.inbox.removal && state.inbox.headers.count(1), "delete refusal removed the message");
    Require(Action(returnMail) && peer.ReceiveExact(30) == returnRequest,
        "return did not send the selected message ID and sender");
    Require(!Action(readMail) && !Action(deleteMail), "return allowed an overlapping read or delete");
    readMail.target = 2;
    Require(Action(readMail) && peer.ReceiveExact(6) == std::vector<u8>{0x41, 0x02, 2, 0, 0, 0},
        "return blocked reading a different message ID");
    dispatch({0x74, 0x02, 2, 0, 0, 0, 1, 0});
    Require(state.inbox.removal && state.inbox.removal->id == 1 && !state.inbox.pendingReadId
        && !state.inbox.details.count(2), "missing read settled an unrelated return");
    const auto statusBeforeInvalidReturn = state.status;
    dispatch({0x74, 0x02, 1, 0, 0, 0, 0, 1});
    Require(state.inbox.removal && state.inbox.removal->id == 1 && state.inbox.details.count(1)
        && state.status == statusBeforeInvalidReturn, "invalid result settled the pending return");
    dispatch({0x74, 0x02, 1, 0, 0, 0, 1, 0});
    Require(!state.inbox.removal && state.inbox.headers.count(1) && state.inbox.details.count(1)
        && state.inbox.selectedId == 2 && state.status == "The server refused to return the message.",
        "return refusal did not preserve messages and the newer selection");
    readMail.target = 1;
    Require(Action(readMail) && peer.ReceiveExact(6) == detailRequest,
        "could not reselect the refused return");
    dispatch(emptyDetail);
    Require(Action(returnMail) && peer.ReceiveExact(30) == returnRequest,
        "matching return refusal did not allow retry");
    dispatch({0x74, 0x02, 1, 0, 0, 0, 0, 0});
    Require(!state.inbox.removal && !state.inbox.headers.count(1) && !state.inbox.details.count(1)
        && state.inbox.selectedId == 0, "return success did not clear the matching message and selection");
    dispatch({0x57, 0x02, 2, 0, 0, 0, 0, 0});
    Require(state.inbox.headers.count(2), "unowned late delete removed a message");
    readMail.target = 2;
    Require(Action(readMail) && peer.ReceiveExact(6) == std::vector<u8>{0x41, 0x02, 2, 0, 0, 0},
        "could not stage successful delete");
    dispatch(secondDetail);
    deleteMail.target = 2;
    Require(Action(deleteMail) && peer.ReceiveExact(6) == std::vector<u8>{0x43, 0x02, 2, 0, 0, 0},
        "could not delete the second message");
    dispatch({0x57, 0x02, 2, 0, 0, 0, 0, 0});
    Require(!state.inbox.removal && !state.inbox.headers.count(2) && !state.inbox.details.count(2),
        "delete success did not remove the matching message");

    dispatch(makeList(2));
    Require(Action(readMail) && peer.ReceiveExact(6) == std::vector<u8>{0x41, 0x02, 2, 0, 0, 0},
        "could not read a message before testing deletion without a reply");
    dispatch(secondDetail);
    Require(Action(deleteMail) && peer.ReceiveExact(6) == std::vector<u8>{0x43, 0x02, 2, 0, 0, 0},
        "could not request deletion before the inbox snapshot");
    dispatch(makeList(1));
    Require(!state.inbox.removal && state.inbox.headers.count(1) && !state.inbox.headers.count(2)
        && !state.inbox.details.count(2) && state.inbox.selectedId == 0,
        "the inbox snapshot left a removed message or its deletion pending");
    dispatch({0x57, 0x02, 2, 0, 0, 0, 0, 0});
    Require(!state.inbox.removal && state.inbox.headers.count(1),
        "late delete after authoritative snapshot changed unrelated mail");

    dispatch(makeList(1));
    std::vector<u8> notice(70, 0);
    notice[0] = 0x4a; notice[1] = 0x02; notice[6] = 'N'; notice[46] = 'A';
    const auto unreadUpdate = notice;
    const auto chatEventsBeforeNotice = g_windowMgr.GetChatEvents().size();
    dispatch(notice);
    Require(!state.inbox.notification && !state.inbox.headers.count(0)
        && g_windowMgr.GetChatEvents().size() == chatEventsBeforeNotice,
        "zero-ID unread update created a mail arrival");
    UpdateMailInbox(GetTickCount());
    Require(SelectSocket(peer.peer.value, true, false, std::chrono::milliseconds(30)) == 0,
        "zero-ID notification sent a second refresh");
    notice[2] = 7;
    state.mail.visible = true;
    dispatch(notice);
    dispatch(unreadUpdate);
    Require(state.inbox.notification && state.inbox.notification->id == 7
        && state.inbox.notification->title == "N" && state.inbox.notification->sender == "A"
        && state.inbox.notificationRefreshId == 7 && !state.inbox.headers.count(7)
        && g_windowMgr.GetChatEvents().size() == chatEventsBeforeNotice + 1,
        "unread update disturbed the new-mail alert or its deferred refresh");
    UpdateMailInbox(GetTickCount());
    Require(SelectSocket(peer.peer.value, true, false, std::chrono::milliseconds(30)) == 0,
        "new-mail refresh could have cleared the active draft");
    state.mail.visible = false;
    state.mailAttachment.staged.emplace();
    UpdateMailInbox(GetTickCount());
    Require(SelectSocket(peer.peer.value, true, false, std::chrono::milliseconds(30)) == 0,
        "new-mail refresh could have cleared a staged attachment after closing the draft");
    state.mailAttachment.staged.reset();
    UpdateMailInbox(GetTickCount());
    Require(peer.ReceiveExact(2) == std::vector<u8>{0x3f, 0x02},
        "new-mail notification did not refresh after the draft closed");
    dispatch(notice);
    UpdateMailInbox(GetTickCount());
    Require(SelectSocket(peer.peer.value, true, false, std::chrono::milliseconds(30)) == 0,
        "duplicate notification sent another refresh");
    Require(g_windowMgr.GetChatEvents().size() == chatEventsBeforeNotice + 1,
        "duplicate notification posted another chat alert after the unread update");
    readMail.target = 1;
    Require(Action(readMail) && peer.ReceiveExact(6) == std::vector<u8>{0x41, 0x02, 1, 0, 0, 0},
        "could not request a read before missing-ID result");
    dispatch({0x74, 0x02, 1, 0, 0, 0, 1, 0});
    Require(!state.inbox.pendingReadId && state.inbox.details.empty(),
        "missing-ID response retained pending or stale mail detail");

    dispatch(makeList(2));
    Require(Action(readMail) && peer.ReceiveExact(6) == detailRequest,
        "could not establish cached detail before the read timeout");
    dispatch(emptyDetail);
    Require(state.inbox.details.count(1), "could not stage cached detail for the timeout check");
    Require(Action(readMail) && peer.ReceiveExact(6) == std::vector<u8>{0x41, 0x02, 1, 0, 0, 0},
        "could not request a read before server silence");
    const auto sentAt = state.inbox.pendingReadSentAt;
    UpdateMailInbox(sentAt + 14999);
    Require(state.inbox.pendingReadId == 1, "mail read timed out before the deadline");
    UpdateMailInbox(sentAt + 15000);
    Require(!state.inbox.pendingReadId && state.status.find("timed out") != std::string::npos,
        "silent read left the inbox busy");
    Require(!state.inbox.details.count(1) && !Action(returnMail),
        "timed-out read left stale detail available to start a same-ID return");
    readMail.target = 2;
    Require(Action(readMail) && peer.ReceiveExact(6) == std::vector<u8>{0x41, 0x02, 2, 0, 0, 0},
        "mail read could not resume after the timeout");
    dispatch(detail);
    Require(state.inbox.pendingReadId == 2 && !state.inbox.details.count(1),
        "late read response retargeted a newer read");

    // The selected server substitutes this body when the stored message is empty.
    const std::string emptyBodyFallback = "(no message)";
    std::vector<u8> emptyMessage(secondDetail.begin(), secondDetail.begin() + 100);
    emptyMessage.insert(emptyMessage.end(), emptyBodyFallback.begin(), emptyBodyFallback.end());
    emptyMessage.push_back(0);
    emptyMessage[2] = static_cast<u8>(emptyMessage.size());
    emptyMessage[99] = static_cast<u8>(emptyBodyFallback.size());
    dispatch(emptyMessage);
    Require(!state.inbox.pendingReadId && state.inbox.details.at(2).body == emptyBodyFallback,
        "selected server's empty-message body was not preserved");

    const std::vector<u8> secondRead{0x41, 0x02, 2, 0, 0, 0};
    Require(Action(readMail) && peer.ReceiveExact(6) == secondRead,
        "could not open a message immediately before an inbox refresh");
    dispatch(makeList(1));
    Require(!state.inbox.pendingReadId && !state.inbox.selectedId && !state.inbox.details.count(2),
        "inbox replacement did not retire the removed message's pending read");
    readMail.target = 1;
    Require(Action(readMail) && peer.ReceiveExact(6) == detailRequest,
        "removed pending read blocked another message");
    dispatch(secondDetail);
    Require(state.inbox.pendingReadId == 1 && !state.inbox.details.count(2),
        "delayed detail recreated a message removed by the inbox refresh");
    dispatch(detail);
    dispatch(makeList(2));
    readMail.target = 2;
    Require(Action(readMail) && peer.ReceiveExact(6) == secondRead,
        "could not read the mail before terminal missing-ID reconciliation");
    auto zenyOnly = secondDetail;
    zenyOnly[76] = 25;
    dispatch(zenyOnly);
    claimMail.target = 2;
    Require(Action(claimMail) && peer.ReceiveExact(6) == std::vector<u8>{0x44, 0x02, 2, 0, 0, 0},
        "could not claim the Zeny-only mail");
    dispatch(claimSuccess);
    Require(peer.ReceiveExact(6) == secondRead, "terminal claim did not request its message");
    dispatch({0x74, 0x02, 2, 0, 0, 0, 2, 0});
    dispatch({0x74, 0x02, 2, 0, 0, 0, 0, 0});
    Require(state.inbox.claim && state.inbox.claim->terminalReadRequested
        && state.inbox.pendingReadId == 2 && state.inbox.details.count(2),
        "invalid or unowned success result settled terminal claim readback");
    dispatch({0x74, 0x02, 2, 0, 0, 0, 1, 0});
    Require(!state.inbox.claim && !state.inbox.pendingReadId && !state.inbox.details.count(2)
        && state.status == "Mail attachments received.",
        "missing message after terminal acknowledgement left delivery pending");
    dispatch({0x60, 0x02, 1, 0, 0, 0});
    Require(!state.mailInbox.visible, "server close left the inbox visible");
    connection->Disconnect();
    state = saved;
    std::cout << "{\"case_id\":\"mail_inbox_production\",\"contract_id\":\"PK32.02\",\"outcome\":\"PASS\"}\n";
}

void MapLoadEndAckProductionSendReplay(bool legacy = false)
{
    const char* fixture = legacy ? "legacy-007d-loadendack" : "PK46.02-007d-selected-server-literal";
    SetCase("map_load_end_ack_production_send", "PK46.02", fixture,
        "HandleMapChange -> SendLoadEndAckPacket -> CRagConnection::SendPacket");
    CRagConnection* const connection = CRagConnection::instance();
    connection->Disconnect();
    Require(!ReplaySendMapLoadEndAckPacket(), "load-end acknowledgement reported success without an open connection");
    LoopbackPeer peer(*connection);
    Require(ReplaySendMapLoadEndAckPacket(), "production load-end acknowledgement sender rejected an open connection");
    const std::vector<u8> expected{0x7D, 0x00};
    const std::vector<u8> captured = peer.ReceiveExact(expected.size());
    Require(captured == expected, "production load-end acknowledgement differs from the selected server literal 0x007D frame");
    connection->Disconnect();

    CGameMode retry;
    retry.m_mapLoadingStage = CGameMode::MapLoading_SendLoadAck;
    retry.m_mapLoadingStartTick = 100;
    ReplayAdvanceMapLoading(retry, 100);
    Require(retry.m_mapLoadingStage == CGameMode::MapLoading_AwaitActors && !retry.m_sentLoadEndAck
        && !retry.SendTimeSyncRequest(true), "offline load acknowledgment let gameplay or time sync proceed");
    {
        LoopbackPeer recovered(*connection);
        ReplayAdvanceMapLoading(retry, 999);
        Require(SelectSocket(recovered.peer.value, true, false, std::chrono::milliseconds(30)) == 0,
            "load acknowledgment retry fired early");
        ReplayAdvanceMapLoading(retry, 1000);
        Require(recovered.ReceiveExact(2) == expected && retry.m_sentLoadEndAck == 2
            && retry.m_mapLoadingAckTick == 1000 && retry.m_mapLoadingStage == CGameMode::MapLoading_AwaitActors,
            "load acknowledgment retry did not send before restarting actor wait");
        ReplayAdvanceMapLoading(retry, 1449);
        Require(retry.m_mapLoadingStage == CGameMode::MapLoading_AwaitActors
            && SelectSocket(recovered.peer.value, true, false, std::chrono::milliseconds(30)) == 0,
            "load acknowledgment retry skipped actor settling or emitted a third packet");
        connection->Disconnect();
    }

    const CModeMgr manager = g_modeMgr;
    std::string previousStatus;
    AdoptPendingLoginStatus(previousStatus);
    CGameMode rejected;
    rejected.m_mapLoadingStage = CGameMode::MapLoading_SendLoadAck;
    ReplayAdvanceMapLoading(rejected, 100);
    ReplayAdvanceMapLoading(rejected, 1000);
    std::string failureStatus;
    AdoptPendingLoginStatus(failureStatus);
    Require(g_modeMgr.GetOperationGeneration() != manager.GetOperationGeneration()
        && g_modeMgr.GetRequestedModeType() == 0 && failureStatus.find("map load acknowledgment") != std::string::npos,
        "repeated load acknowledgment failure did not return to sign-in");
    g_modeMgr = manager;
    SetPendingLoginStatus(previousStatus.c_str());
    std::cout << "{\"case_id\":\"map_load_end_ack_production_send\",\"contract_id\":\"PK46.02\",\"fixture_id\":\"" << fixture << "\",\"expected_packet_hex\":\"7d00\",\"captured_packet_hex\":\"" << Hex(captured) << "\",\"closed_connection_rejected\":true,\"outcome\":\"PASS\"}\n";
}

void AttackChaseProductionReplay()
{
    SetCase("attack_chase_production", "PK45.03", "0139-013a-attack-chase",
        "ProcessGameModePacketLoop -> CGameMode::UpdateAttackChase -> CRagConnection::SendPacket");
    constexpr u32 targetGid = 0x11223344;
    C3dAttr attr;
    attr.m_width = attr.m_height = 12;
    attr.m_zoom = 5;
    attr.m_cells.resize(144);
    CPlayer player;
    CGameActor target;
    CWorld world;
    CView view;
    CGameMode mode;
    world.m_attr = &attr;
    world.m_player = &player;
    mode.m_world = &world;
    mode.m_view = &view;
    player.m_gid = 7001;
    target.m_gid = targetGid;
    target.m_isVisible = 1;
    mode.m_runtimeActors.emplace(targetGid, &target);
    mode.m_lastLockOnMonGid = targetGid;

    const auto savedX = g_session.m_playerPosX;
    const auto savedY = g_session.m_playerPosY;
    const auto savedDir = g_session.m_playerDir;
    g_session.SetPlayerPosDir(2, 2, 3);
    player.m_pos.x = player.m_pos.z = -17.5f;
    target.m_pos.x = -2.5f;
    target.m_pos.z = -17.5f;

    CGameModePacketRouter router;
    RegisterDefaultGameModePacketHandlers(router);
    TestConnection input;
    const auto dispatch = [&](const std::vector<u8>& frame) {
        Require(input.QueueBytes(frame) && ProcessGameModePacketLoop(mode, input, router, 1).packetsDispatched == 1,
            "attack chase packet did not dispatch");
    };
    dispatch({0x3a, 1, 0, 0});
    Require(mode.m_attackChaseRange == 0, "013A changed the zero range field");
    dispatch({0x3a, 1, 0xff, 0xff});
    Require(mode.m_attackChaseRange == 65535, "013A truncated the unsigned range field");
    dispatch({0x3a, 1, 3, 0});
    mode.m_lastLockOnMonGid = targetGid + 1;
    mode.UpdateAttackChase();
    Require(mode.m_lastLockOnMonGid == 0 && mode.m_attackChaseRange == 3,
        "losing an attack target also lost its independent 013A range");
    mode.m_lastLockOnMonGid = targetGid;

    CRagConnection* const connection = CRagConnection::instance();
    connection->Disconnect();
    LoopbackPeer peer(*connection);
    const std::vector<u8> expectedAttack{0x37, 4, 0x44, 0x33, 0x22, 0x11, 7};
    mode.UpdateAttackChase();
    Require(peer.ReceiveExact(expectedAttack.size()) == expectedAttack,
        "013A did not allow an attack at its advertised range");

    std::vector<u8> correction{0x39, 1, 0x44, 0x33, 0x22, 0x11, 8, 0, 4, 0, 2, 0, 4, 0, 2, 0};
    auto stale = correction;
    stale[2] ^= 1;
    dispatch(stale);
    auto invalid = correction;
    invalid[7] = 0xff;
    dispatch(invalid);
    auto oversizedCorrection = correction;
    oversizedCorrection.push_back(0);
    const std::array<u8, 5> oversizedRange{0x3a, 1, 9, 0, 0};
    Require(router.Dispatch(mode, {0x0139, 17, oversizedCorrection.data()})
        && router.Dispatch(mode, {0x013A, 5, oversizedRange.data()}), "attack range routes missing");
    Require(mode.m_attackChaseRange == 3 && !mode.m_hasAttackChaseHint
            && g_session.m_playerPosY == 2 && target.m_pos.x == -2.5f,
        "stale or off-map 0139 changed the current chase");

    player.m_isMoving = 1;
    player.m_isWaitingMoveAck = 1;
    player.m_path.m_cells = {{2, 2, 100}, {3, 2, 200}};
    target.m_isMoving = 1;
    target.m_moveDestX = 9;
    target.m_moveDestY = 4;
    target.m_path.m_cells = {{8, 4, 100}, {9, 4, 200}};
    dispatch(correction);
    Require(mode.m_attackChaseRange == 2 && mode.m_hasAttackChaseHint && target.m_pos.x == 12.5f
            && g_session.m_playerPosX == 2 && g_session.m_playerPosY == 4 && g_session.m_playerDir == 3
            && !player.m_isMoving && !player.m_isWaitingMoveAck && player.m_path.m_cells.empty(),
        "0139 did not reconcile both actors and release the previous move");
    Require(target.m_isMoving && target.m_moveDestX == 9 && target.m_path.m_cells.size() == 2,
        "0139 canceled a remote actor's active walk");
    mode.m_lastAttackRequestTick = GetTickCount();
    mode.UpdateAttackChase();
    const auto move = peer.ReceiveExact(8);
    Require(move[0] == 0xa7 && move[1] == 0 && move[5] == 1 && move[6] == 0x80 && move[7] == 0x40,
        "0139 did not move toward the corrected target at the advertised range");

    correction[10] = 6;
    dispatch(correction);
    mode.m_lastAttackRequestTick = 0;
    mode.UpdateAttackChase();
    Require(peer.ReceiveExact(expectedAttack.size()) == expectedAttack,
        "attack did not resume when the corrected tiles were in range");

    correction[10] = 2;
    mode.m_mapLoadingStage = CGameMode::MapLoading_AwaitActors;
    dispatch(correction);
    Require(g_session.m_playerPosX == 6, "0139 moved the player during map loading");
    mode.m_mapLoadingStage = CGameMode::MapLoading_None;
    mode.m_lastLockOnMonGid = 0;
    dispatch(correction);
    mode.UpdateAttackChase();
    Require(g_session.m_playerPosX == 6 && SelectSocket(peer.peer.value, true, false, std::chrono::milliseconds(50)) == 0,
        "a reply after the lock was cleared moved the player or resumed the attack");

    mode.m_lastLockOnMonGid = targetGid;
    correction[8] = 8;
    correction[10] = 5;
    correction[12] = 5;
    correction[14] = 3;
    dispatch(correction);
    mode.m_lastAttackRequestTick = GetTickCount();
    mode.UpdateAttackChase();
    const auto diagonalMove = peer.ReceiveExact(8);
    Require(diagonalMove[0] == 0xa7 && diagonalMove[1] == 0
        && mode.m_lastMoveRequestCellX == 6 && mode.m_lastMoveRequestCellY == 5,
        "0139 treated the rejected diagonal as in range or chose another rejected square corner");
    connection->Disconnect();
    g_session.SetPlayerPosDir(savedX, savedY, savedDir);
    g_world.m_actorList.remove(&player);
    mode.m_runtimeActors.clear();
    mode.m_world = nullptr;
    mode.m_view = nullptr;
    world.m_actorList.clear();
    world.m_player = nullptr;
    world.m_attr = nullptr;
    std::cout << "{\"case_id\":\"attack_chase_production\",\"outcome\":\"PASS\"}\n";
}

void ActionFailureProductionReceiveReplay()
{
    SetCase("action_failure_production_receive", "PK45.03", "PK45.03-action-failure",
        "ProcessGameModePacketLoop -> production packet router -> HandleActionFailure");
    const u32 savedPlayerJob = g_session.m_playerJob;
    const auto savedChatShow = g_windowMgr.m_chatWndShow;
    g_windowMgr.ClearChatEvents();
    ro::UiMessageStrings strings;
    strings.Load();
    CGameMode mode;
    CWorld world;
    CPlayer player;
    world.m_player = &player;
    mode.m_world = &world;
    TestConnection connection;
    CGameModePacketRouter& router = GetProductionGameModePacketRouter();
    router.Clear();
    RegisterDefaultGameModePacketHandlers(router);

    auto seedRetryState = [&]() {
        mode.m_lastMonGid = 11;
        mode.m_lastLockOnMonGid = 12;
        mode.m_hasAttackChaseHint = 1;
        mode.m_attackChaseTargetGid = 13;
        mode.m_hasSkillChase = 1;
        mode.m_hasGroundSkillChase = 1;
        mode.m_isLeftButtonHeld = 1;
        mode.m_hasHeldMoveTarget = 1;
        mode.m_attackChaseRange = 6;
        player.m_targetGid = 13;
        player.m_proceedType.type = 3;
        player.m_proceedTargetGid = 13;
        player.m_skillId = 10000;
        player.m_isAttackRequest = 1;
    };
    const auto dispatchOne = [&] {
        const GameModePacketLoopResult result = ProcessGameModePacketLoop(mode, connection, router, 1);
        Require(result.packetsProcessed == 1 && result.packetsDispatched == 1,
            "production router did not dispatch a complete ammunition frame");
    };
    auto sendFailureType = [&](u16 type) {
        const std::vector<u8> frame{0x3B, 0x01, static_cast<u8>(type), static_cast<u8>(type >> 8)};
        Require(connection.QueueBytes(frame), "could not queue action-failure frame");
        dispatchOne();
    };
    auto retryStateCleared = [&]() {
        return mode.m_lastMonGid == 0 && mode.m_lastLockOnMonGid == 0
            && mode.m_hasAttackChaseHint == 0 && mode.m_attackChaseTargetGid == 0
            && mode.m_hasSkillChase == 0 && mode.m_hasGroundSkillChase == 0
            && !mode.m_isLeftButtonHeld && !mode.m_hasHeldMoveTarget
            && mode.m_attackChaseRange == 6 && player.m_targetGid == 0
            && player.m_proceedType.type == 0 && player.m_proceedTargetGid == 0 && !player.m_isAttackRequest;
    };
    auto requireRetryStateRetained = [&]() {
        Require(mode.m_lastMonGid == 11 && mode.m_lastLockOnMonGid == 12
            && mode.m_hasAttackChaseHint == 1 && mode.m_attackChaseTargetGid == 13
            && mode.m_hasSkillChase == 1 && mode.m_hasGroundSkillChase == 1
            && mode.m_isLeftButtonHeld && mode.m_hasHeldMoveTarget && mode.m_attackChaseRange == 6
            && player.m_targetGid == 13 && player.m_proceedTargetGid == 13 && player.m_proceedType.type == 3,
            "non-clearing action-failure type changed retry state");
    };
    const auto requireNotice = [&](size_t before, unsigned messageId, const char* fallback, u32 color) {
        const auto& events = g_windowMgr.GetChatEvents();
        Require(events.size() == before + 1, "action-failure notice count differs");
        const auto& event = events.back();
        Require(event.text == strings.Get(messageId, fallback) && event.color == color && event.channel == 6
                && event.source.route == ro::chat::NoticeRoute::Normal
                && event.source.type == ro::chat::NoticeType::None,
            "action-failure notice text, color, or route differs");
    };

    const std::array<const char*, 3> failures{
        "Please equip arrows first.",
        "You can't attack or use skills because you've exceeded the Weight Limit.",
        "You can't use skills because you've exceeded the Weight Limit."
    };
    for (u16 type = 0; type < failures.size(); ++type) {
        seedRetryState();
        g_windowMgr.m_chatWndShow = 0;
        const auto before = g_windowMgr.GetChatEvents().size();
        const u32 color = type == 0 ? 0xff0000u : 0x64ffffu;
        sendFailureType(type);
        Require(retryStateCleared() && g_windowMgr.m_chatWndShow,
            "action-failure type 0-2 did not clear retry state and show chat");
        requireNotice(before, 242 + type, failures[type], color);
        sendFailureType(type);
        Require(retryStateCleared(), "repeated action-failure delivery was not idempotent");
        requireNotice(before + 1, 242 + type, failures[type], color);
    }

    struct EquipNotice { u32 job; unsigned messageId; const char* fallback; };
    const std::array<EquipNotice, 5> successes{{
        {3, 245, "Arrow has been equipped."},
        {12, 1040, "You have equipped throwing daggers."},
        {4035, 1040, "You have equipped throwing daggers."},
        {4013, 1040, "You have equipped throwing daggers."},
        {24, 1175, "Bullets have been equipped."}
    }};
    for (const auto& success : successes) {
        g_session.m_playerJob = success.job;
        seedRetryState();
        g_windowMgr.m_chatWndShow = 0;
        const auto before = g_windowMgr.GetChatEvents().size();
        sendFailureType(3);
        requireRetryStateRetained();
        Require(!g_windowMgr.m_chatWndShow, "ammunition success forced the chat window open");
        requireNotice(before, success.messageId, success.fallback, 0x64ffffu);
    }
    g_session.m_playerJob = 25;
    seedRetryState();
    const auto beforeSilent = g_windowMgr.GetChatEvents().size();
    sendFailureType(3);
    requireRetryStateRetained();
    sendFailureType(4);
    requireRetryStateRetained();
    Require(g_windowMgr.GetChatEvents().size() == beforeSilent && !g_windowMgr.m_chatWndShow,
        "Ninja ammunition success or an unknown result showed a notice");

    const auto savedInventory = g_session.GetInventoryItems();
    g_session.ClearInventoryItems();
    ITEM_INFO arrows{};
    arrows.SetItemId(1750);
    arrows.m_itemIndex = 6;
    arrows.m_num = 10;
    arrows.m_location = 0x8000;
    arrows.m_wearLocation = 0x8000;
    g_session.SetInventoryItem(arrows);
    arrows.SetItemId(1751);
    arrows.m_itemIndex = 7;
    arrows.m_wearLocation = 0;
    g_session.SetInventoryItem(arrows);

    g_session.m_playerJob = 3;
    mode.m_waitingWearEquipAck = 7;
    Require(connection.QueueBytes({0x3c, 1, 7, 0, 0x3b, 1, 3, 0}),
        "could not queue selected ammunition equip and success sequence");
    dispatchOne();
    Require(!mode.m_waitingWearEquipAck && g_session.GetInventoryItemByIndex(6)->m_wearLocation == 0
            && g_session.GetInventoryItemByIndex(7)->m_wearLocation == 0x8000
            && g_windowMgr.GetChatEvents().size() == beforeSilent,
        "013C did not update the equipped arrows before the 013B success notice");
    dispatchOne();
    requireNotice(beforeSilent, 245, "Arrow has been equipped.", 0x64ffffu);
    requireRetryStateRetained();

    for (u8 index : {0, 7, 8}) {
        Require(connection.QueueBytes({0x3c, 1, index, 0}), "could not queue ammunition index edge case");
        dispatchOne();
        Require(g_session.GetInventoryItemByIndex(7)->m_wearLocation == 0x8000,
            "invalid or repeated ammunition index cleared the equipped arrows");
    }
    Require(connection.QueueBytes({0x3c, 1, 1, 0}), "could not queue the empty-ammunition sentinel");
    dispatchOne();
    Require(g_session.GetInventoryItemByIndex(7)->m_wearLocation == 0,
        "013C empty-ammunition sentinel did not clear the slot");

    g_session.ClearInventoryItems();
    for (const auto& item : savedInventory) {
        g_session.SetInventoryItem(item);
    }
    g_session.m_playerJob = savedPlayerJob;
    g_windowMgr.m_chatWndShow = savedChatShow;
    std::cout << "{\"case_id\":\"action_failure_production_receive\",\"contract_id\":\"PK45.03\",\"fixture_id\":\"PK45.03-action-failure\",\"types_0_2_clear_retry_state\":true,\"repeated_delivery_idempotent\":true,\"type_3_and_unknown_type_preserve_retry_state\":true,\"outcome\":\"PASS\"}" << std::endl;
}

void PartyInviteProductionSendReplay()
{
    SetCase("party_invite_production_send", "PK46.02", "PK46.02-map-party-invite-request",
        "QtCommerce player-context action -> CGameMode::SendMsg -> RequestPartyInvite -> CRagConnection::SendPacket");
    const auto savedPartyList = g_session.m_partyList;
    g_session.m_partyList.clear();
    CRagConnection* const connection = CRagConnection::instance();
    connection->Disconnect();
    LoopbackPeer peer(*connection);
    CGameMode mode;
    const u32 targetAid = 0x11223344;
    Require(mode.SendMsg(CGameMode::GameMsg_RequestPartyInvite, targetAid, 0, 0) == 0,
        "party invite accepted while the local party list was empty");
    Require(mode.SendMsg(CGameMode::GameMsg_RequestPartyInvite, 0, 0, 0) == 0,
        "party invite accepted a zero target AID");
    Require(SelectSocket(peer.peer.value, true, false, std::chrono::milliseconds(50)) == 0,
        "rejected party invite request emitted bytes");

    g_session.m_partyList.emplace_back();
    Require(mode.SendMsg(CGameMode::GameMsg_RequestPartyInvite, targetAid, 0, 0) != 0,
        "valid party invite was rejected with a local party and target");
    const std::vector<u8> captured = peer.ReceiveExact(6);
    const std::vector<u8> expected{0xFC, 0x00, 0x44, 0x33, 0x22, 0x11};
    Require(captured == expected,
        "production party invite bytes differ from the independent 0x00FC fixture");
    connection->Disconnect();
    g_session.m_partyList = savedPartyList;
    std::cout << "{\"case_id\":\"party_invite_production_send\",\"contract_id\":\"PK46.02\",\"fixture_id\":\"PK46.02-map-party-invite-request\",\"expected_packet_hex\":\"fc0044332211\",\"empty_party_and_zero_aid_rejected\":true,\"outcome\":\"PASS\"}" << std::endl;
}

void PartyInviteReplyProductionSendReplay()
{
    SetCase("party_invite_reply_production_send", "PK46.02", "PK46.02-map-party-invite-reply-request",
        "UIJoinPartyAcceptWnd reply action -> CGameMode::SendMsg -> ReplyPartyInvite -> CRagConnection::SendPacket");
    CRagConnection* const connection = CRagConnection::instance();
    connection->Disconnect();
    LoopbackPeer peer(*connection);
    CGameMode mode;
    const u32 partyId = 0x11223344;
    Require(mode.SendMsg(CGameMode::GameMsg_RequestPartyInviteReply, 0, 1, 0) == 0,
        "party-invite reply accepted a zero party ID");
    Require(SelectSocket(peer.peer.value, true, false, std::chrono::milliseconds(50)) == 0,
        "zero-party-ID reply emitted bytes");

    Require(mode.SendMsg(CGameMode::GameMsg_RequestPartyInviteReply, partyId, 1, 0) != 0,
        "party-invite acceptance reply was rejected");
    const std::vector<u8> accepted = peer.ReceiveExact(10);
    const std::vector<u8> expectedAccept{0xFF,0x00,0x44,0x33,0x22,0x11,0x01,0x00,0x00,0x00};
    Require(accepted == expectedAccept,
        "party-invite acceptance reply differs from the independent ten-byte fixture");

    Require(mode.SendMsg(CGameMode::GameMsg_RequestPartyInviteReply, partyId, 0, 0) != 0,
        "party-invite rejection reply was rejected");
    const std::vector<u8> rejected = peer.ReceiveExact(10);
    const std::vector<u8> expectedReject{0xFF,0x00,0x44,0x33,0x22,0x11,0x00,0x00,0x00,0x00};
    Require(rejected == expectedReject,
        "party-invite rejection reply differs from the independent ten-byte fixture");
    connection->Disconnect();

    auto* oldMode = SkillPacketReplayAccess::Current();
    const int oldModeType = SkillPacketReplayAccess::CurrentType();
    SkillPacketReplayAccess::SetCurrent(&mode);
    CGameModePacketRouter router;
    RegisterDefaultGameModePacketHandlers(router);
    std::vector<u8> invitation{0xC6, 0x02, 0x44, 0x33, 0x22, 0x11};
    const std::string partyName = "Northern Expedition";
    invitation.insert(invitation.end(), partyName.begin(), partyName.end());
    invitation.resize(30);
    TestConnection incoming;
    LoopbackPeer incomingPeer(incoming);
    constexpr int split = 12;
    incomingPeer.Send(std::vector<u8>(invitation.begin(), invitation.begin() + split));
    PumpUntilBuffered(incoming, split);
    Require(!g_windowMgr.m_joinPartyAcceptWnd || !g_windowMgr.m_joinPartyAcceptWnd->m_show,
        "partial invitation opened a prompt");
    incomingPeer.Send(std::vector<u8>(invitation.begin() + split, invitation.end()));
    const auto received = PumpUntilPacket(incoming);
    Require(received == invitation, "selected party invitation did not survive fragmented delivery");
    PacketView view{};
    int consumed = 0;
    Require(TryReadPacket(received.data(), received.size(), view, consumed)
            && consumed == static_cast<int>(received.size()) && router.Dispatch(mode, view),
        "selected party invitation did not frame and dispatch");
    auto* prompt = g_windowMgr.m_joinPartyAcceptWnd;
    Require(prompt && prompt->m_show, "selected party invitation did not open a prompt");
    auto invalidInvitation = invitation;
    invalidInvitation[2] = 0xff;
    invalidInvitation[6] = 'X';
    invalidInvitation.push_back(0);
    auto invalidView = view;
    invalidView.data = invalidInvitation.data();
    invalidView.packetLength = 31;
    Require(router.Dispatch(mode, invalidView), "invitation handler was not registered");
    UIJoinPartyAcceptWnd::DisplayData display;
    Require(prompt->GetDisplayDataForQt(&display) && !display.messageLines.empty()
            && display.messageLines.front() == partyName,
        "invitation prompt did not retain the server party name");
    prompt->HandleKeyDown(VK_RETURN);
    Require(prompt->m_show, "failed party invitation reply closed the prompt");
    LoopbackPeer retry(*connection);
    prompt->HandleKeyDown(VK_RETURN);
    Require(retry.ReceiveExact(7) == std::vector<u8>{0xC7, 0x02, 0x44, 0x33, 0x22, 0x11, 1}
            && !prompt->m_show, "selected party invitation acceptance did not use the seven-byte reply");
    Require(router.Dispatch(mode, view), "second selected party invitation did not dispatch");
    prompt->HandleKeyDown(VK_ESCAPE);
    Require(retry.ReceiveExact(7) == std::vector<u8>{0xC7, 0x02, 0x44, 0x33, 0x22, 0x11, 0},
        "selected party invitation decline did not use the seven-byte reply");
    prompt->HandleKeyDown(VK_RETURN);
    Require(SelectSocket(retry.peer.value, true, false, std::chrono::milliseconds(30)) == 0,
        "a dismissed party invitation emitted another reply");
    auto freshInvitation = invitation;
    freshInvitation[2] = 0x55;
    const std::string freshPartyName = "Southern Expedition";
    std::copy(freshPartyName.begin(), freshPartyName.end(), freshInvitation.begin() + 6);
    incomingPeer.Send(freshInvitation);
    const auto freshPacket = PumpUntilPacket(incoming);
    Require(freshPacket == freshInvitation
            && TryReadPacket(freshPacket.data(), freshPacket.size(), view, consumed)
            && consumed == static_cast<int>(freshPacket.size()) && router.Dispatch(mode, view),
        "fresh invitation after decline did not frame and dispatch");
    Require(prompt->m_show && prompt->GetDisplayDataForQt(&display) && !display.messageLines.empty()
            && display.messageLines.front() == freshPartyName,
        "fresh invitation after decline did not replace the displayed party name");
    prompt->HandleKeyDown(VK_RETURN);
    Require(retry.ReceiveExact(7) == std::vector<u8>{0xC7, 0x02, 0x55, 0x33, 0x22, 0x11, 1}
            && !prompt->m_show, "fresh invitation reply retained the declined party ID");
    g_windowMgr.DeleteWindow(prompt);
    SkillPacketReplayAccess::Restore(oldMode, oldModeType);
    connection->Disconnect();
    std::cout << "{\"case_id\":\"party_invite_reply_production_send\",\"contract_id\":\"PK46.02\",\"fixture_id\":\"PK46.02-map-party-invite-reply-request\",\"accept_packet_hex\":\"ff004433221101000000\",\"reject_packet_hex\":\"ff004433221100000000\",\"zero_party_id_rejected\":true,\"outcome\":\"PASS\"}" << std::endl;
}

void QuestSnapshotProductionReplay()
{
    SetCase("quest_snapshot_production", "PK50.02", "PK50.02-legacy-quest-snapshots",
        "quest packet framing -> production routing -> character session journal");
    constexpr u32 questId = 0x12345678;
    auto saved = std::move(g_session.m_questJournal);
    auto& journal = g_session.m_questJournal;
    CGameMode mode;
    CGameModePacketRouter router;
    RegisterDefaultGameModePacketHandlers(router);
    const auto dispatch = [&](const std::vector<u8>& bytes) {
        PacketView packet{};
        int consumed = 0;
        Require(TryReadPacket(bytes.data(), bytes.size(), packet, consumed)
                && consumed == static_cast<int>(bytes.size()) && router.Dispatch(mode, packet),
            "quest frame did not dispatch");
    };

    const std::vector<u8> list{0xB1, 2, 13, 0, 1, 0, 0, 0, 0x78, 0x56, 0x34, 0x12, 1};
    std::vector<u8> mission(112, 0);
    const std::array<u8, 28> missionHeader{
        0xB2, 2, 112, 0, 1, 0, 0, 0, 0x78, 0x56, 0x34, 0x12,
        0x04, 0x03, 0x02, 0x81, 0x08, 0x07, 0x06, 0x82, 1, 0, 0xE9, 3, 0, 0, 6, 0};
    std::copy(missionHeader.begin(), missionHeader.end(), mission.begin());
    std::fill_n(mission.begin() + 28, 24, 'M');
    dispatch(mission);
    Require(journal.states.empty() && journal.missions.size() == 1,
        "mission snapshot invented membership or was discarded before the list");
    dispatch(list);
    const auto check = [&] {
        Require(journal.states.size() == 1 && journal.states.at(questId) == ro::quest::State::Active
                && journal.missions.size() == 1, "quest snapshots lost their independent ID correlation");
        const auto& detail = journal.missions.at(questId);
        Require(detail.startedAt == 0x81020304 && detail.expiresAt == 0x82060708
                && detail.objectiveCount == 1 && detail.objectives[0].monsterId == 1001
                && detail.objectives[0].currentCount == 6 && detail.objectives[0].name == std::string(24, 'M'),
            "mission timestamps, current count, or bounded name were decoded incorrectly");
    };
    check();

    auto badList = list;
    badList[4] = 255;
    dispatch(badList);
    badList = list;
    badList.insert(badList.end(), list.begin() + 8, list.end());
    badList[2] = 18;
    badList[4] = 2;
    dispatch(badList);
    badList.push_back(0);
    badList[2] = 19;
    dispatch(badList);
    auto badMission = mission;
    badMission[20] = 4;
    dispatch(badMission);
    badMission = mission;
    badMission.pop_back();
    badMission[2] = 111;
    dispatch(badMission);
    check();

    dispatch({0xB2, 2, 8, 0, 0, 0, 0, 0});
    Require(journal.missions.empty() && journal.states.count(questId) == 1,
        "empty mission snapshot removed quest membership");
    dispatch(mission);
    dispatch({0xB1, 2, 8, 0, 0, 0, 0, 0});
    Require(journal.states.empty() && journal.missions.count(questId) == 1,
        "empty quest list erased independently supplied mission details");

    auto* connection = CRagConnection::instance();
    connection->Disconnect();
    LoopbackPeer peer(*connection);
    const auto maximumSnapshot = [&](u8 opcode, int stride) {
        const int count = (0xFFFF - 8) / stride;
        const int size = 8 + count * stride;
        std::vector<u8> bytes(size, 0);
        bytes[0] = opcode;
        bytes[1] = 2;
        bytes[2] = static_cast<u8>(size);
        bytes[3] = static_cast<u8>(size >> 8);
        bytes[4] = static_cast<u8>(count);
        bytes[5] = static_cast<u8>(count >> 8);
        for (int id = 1; id <= count; ++id) {
            const int offset = 8 + (id - 1) * stride;
            bytes[offset] = static_cast<u8>(id);
            bytes[offset + 1] = static_cast<u8>(id >> 8);
        }
        for (int offset = 0; offset < size;) {
            const int chunkEnd = (std::min)(offset + 4096, size);
            peer.Send(std::vector<u8>(bytes.begin() + offset, bytes.begin() + chunkEnd));
            WaitKernelPending(PacketStreamReplayAccess::Native(*connection), chunkEnd - offset);
            const auto result = ProcessGameModePacketLoop(mode, *connection, router, 1);
            Require(result.packetsDispatched == (chunkEnd == size ? 1 : 0) && connection->IsOpen(),
                "full-width quest snapshot failed production socket framing");
            offset = chunkEnd;
        }
        return static_cast<size_t>(count);
    };
    const auto maximumStates = maximumSnapshot(0xB1, 5);
    const auto maximumMissions = maximumSnapshot(0xB2, 104);
    Require(journal.states.size() == maximumStates && journal.missions.size() == maximumMissions
            && journal.states.count(questId) == 0 && journal.missions.count(questId) == 0,
        "maximum legal snapshots did not replace the previous state");
    connection->Disconnect();
    journal = std::move(saved);
}

void QuestIncrementalProductionReplay()
{
    SetCase("quest_incremental_production", "PK50.03", "PK50.03-legacy-quest-updates",
        "production quest add, objective, activation, and removal paths");
    constexpr u32 questId = 0x12345678;
    auto saved = std::move(g_session.m_questJournal);
    auto& journal = g_session.m_questJournal;
    CGameMode mode;
    CGameModePacketRouter router;
    RegisterDefaultGameModePacketHandlers(router);
    const auto dispatch = [&](const std::vector<u8>& bytes) {
        PacketView packet{};
        int consumed = 0;
        Require(TryReadPacket(bytes.data(), bytes.size(), packet, consumed)
                && consumed == static_cast<int>(bytes.size()) && router.Dispatch(mode, packet),
            "incremental quest frame did not dispatch");
    };

    std::vector<u8> add(107);
    const std::array<u8, 17> header{
        0xB3, 2, 0x78, 0x56, 0x34, 0x12, 1, 0xAA, 0xBB, 0xCC, 0xDD, 0x08, 0x07, 0x06, 0x82, 3, 0};
    std::copy(header.begin(), header.end(), add.begin());
    for (int slot = 0; slot < 3; ++slot) {
        const int offset = 17 + 30 * slot;
        add[offset] = slot == 2 ? 0xEA : 0xE9;
        add[offset + 1] = 3;
        add[offset + 6] = static_cast<u8>('A' + slot);
    }
    dispatch(add);
    const auto& mission = journal.missions.at(questId);
    Require(journal.states.at(questId) == ro::quest::State::Active && mission.objectiveCount == 3
            && !mission.startedAt && mission.expiresAt == 0x82060708,
        "quest add did not apply membership and expiry or interpreted an incomplete start time");
    auto malformedAdd = add;
    malformedAdd[15] = 4;
    dispatch(malformedAdd);
    malformedAdd = add;
    malformedAdd[6] = 2;
    dispatch(malformedAdd);
    Require(mission.objectiveCount == 3 && journal.states.at(questId) == ro::quest::State::Active,
        "malformed add displaced a known mission or its state");

    const std::vector<u8> progress{
        0xB5, 2, 42, 0, 3, 0,
        0x78, 0x56, 0x34, 0x12, 0xE9, 3, 0, 0, 10, 0, 2, 0,
        0x78, 0x56, 0x34, 0x12, 0xE9, 3, 0, 0, 30, 0, 9, 0,
        0x78, 0x56, 0x34, 0x12, 0, 0, 0, 0, 5, 0, 3, 0};
    dispatch(progress);
    dispatch(progress);
    Require(mission.objectives[0].requiredCount == 10 && mission.objectives[0].currentCount == 2
            && mission.objectives[1].requiredCount == 30 && mission.objectives[1].currentCount == 9
            && mission.objectives[2].requiredCount == 5 && mission.objectives[2].currentCount == 3
            && mission.objectives[2].monsterId == 1002 && mission.objectives[2].name == "C",
        "objective update lost repeated or generic objective identity");
    auto malformed = progress;
    malformed[16] = 7;
    malformed[22] = 0;
    dispatch(malformed);
    Require(mission.objectives[0].currentCount == 2, "a malformed later row partially applied progress");
    malformed = progress;
    malformed[16] = 7;
    malformed[34] = 0xeb;
    malformed[35] = 3;
    dispatch(malformed);
    Require(mission.objectives[0].currentCount == 2 && mission.objectives[2].currentCount == 3,
        "an unrelated monster ID passed as a generic objective and changed progress");

    auto* connection = CRagConnection::instance();
    connection->Disconnect();
    Require(!mode.SendMsg(CGameMode::GameMsg_RequestQuestActive, questId, 0, 0)
            && journal.states.at(questId) == ro::quest::State::Active,
        "failed quest activation request changed local state");
    LoopbackPeer peer(*connection);
    Require(!mode.SendMsg(CGameMode::GameMsg_RequestQuestActive, questId + 1, 0, 0)
            && !mode.SendMsg(CGameMode::GameMsg_RequestQuestActive, questId, 1, 0)
            && SelectSocket(peer.peer.value, true, false, std::chrono::milliseconds(30)) == 0,
        "unknown quest or unchanged state sent an activation request");
    Require(mode.SendMsg(CGameMode::GameMsg_RequestQuestActive, questId, 0, 0)
            && peer.ReceiveExact(7) == std::vector<u8>{0xB6, 2, 0x78, 0x56, 0x34, 0x12, 0}
            && journal.states.at(questId) == ro::quest::State::Active,
        "deactivation request did not preserve the server-confirmed state");
    dispatch({0xB7, 2, 0x78, 0x56, 0x34, 0x12, 0});
    Require(journal.states.at(questId) == ro::quest::State::Inactive
            && mode.SendMsg(CGameMode::GameMsg_RequestQuestActive, questId, 1, 0)
            && peer.ReceiveExact(7) == std::vector<u8>{0xB6, 2, 0x78, 0x56, 0x34, 0x12, 1},
        "server deactivation or reactivation request did not apply");
    dispatch({0xB7, 2, 0x78, 0x56, 0x34, 0x12, 1});
    Require(journal.states.at(questId) == ro::quest::State::Active, "server reactivation did not apply");
    dispatch({0xB7, 2, 0x78, 0x56, 0x34, 0x12, 2});
    dispatch({0xB7, 2, 0x79, 0x56, 0x34, 0x12, 1});
    Require(journal.states.size() == 1 && journal.states.at(questId) == ro::quest::State::Active,
        "unknown quest or invalid activation changed the journal");
    add[15] = 1;
    dispatch(add);
    Require(mission.objectiveCount == 1 && !mission.objectives[0].requiredCount
        && mission.objectives[0].currentCount == 0, "quest add did not replace existing mission details");
    dispatch({0xB4, 2, 0x78, 0x56, 0x34, 0x12});
    dispatch({0xB4, 2, 0x78, 0x56, 0x34, 0x12});
    dispatch(progress);
    dispatch({0xB7, 2, 0x78, 0x56, 0x34, 0x12, 1});
    Require(journal.states.empty() && journal.missions.empty(),
        "completion retained quest state or stale updates resurrected it");
    connection->Disconnect();
    journal = std::move(saved);
}

void QuestWindowProductionReplay()
{
    SetCase("quest_window_production", "PK50.03", "PK50.03-quest-window",
        "gameplay hotkey -> quest journal -> activation request -> server status");
    ro::QuestDisplayCatalog catalog;
    Require(catalog.Parse("// header\r\n999#Title#Icon#Art#Summary\r\ncontinued#Objective#\r\n1000#Other###Detail##")
            && catalog.Find(999) && catalog.Find(999)->summary == "Summary\r\ncontinued"
            && catalog.Find(999)->objective == "Objective" && catalog.Find(1000)->title == "Other",
        "quest resource field order or multiline text was lost");
    auto saved = std::move(g_session.m_questJournal);
    auto& journal = g_session.m_questJournal;
    constexpr u32 id = 0x11223344;
    journal.states[id] = ro::quest::State::Active;
    auto& mission = journal.missions[id];
    mission.objectiveCount = 1;
    mission.objectives[0] = {1001, 3, "Poring", 9};
    mission.expiresAt = 0x82060708;
    CGameMode mode;
    auto* oldMode = SkillPacketReplayAccess::Current();
    const int oldModeType = SkillPacketReplayAccess::CurrentType();
    SkillPacketReplayAccess::SetCurrent(&mode);
    Require(g_windowMgr.OnQtKeyDown('Q', false, false, false) && g_windowMgr.m_questWnd
            && g_windowMgr.m_questWnd->m_show, "Q did not open the managed journal");
    auto* window = g_windowMgr.m_questWnd;
    const auto selectTab = [&](int index) {
        const int tabX = window->m_x + 34 + index * 68;
        const int tabY = window->m_y + 26;
        g_windowMgr.OnLBtnDown(tabX, tabY);
        g_windowMgr.OnLBtnUp(tabX, tabY);
    };
    selectTab(0);
    const auto initial = window->GetDisplay();
    Require(initial.tab == 0 && initial.rows.size() == 1 && initial.rows[0].selected && initial.rows[0].active
            && initial.action == "Deactivate" && initial.objectives == std::vector<std::string>{"Poring  3 / 9"},
        "journal did not display selected quest and progress");
    const auto beforeExpiry = window->GetDisplay(mission.expiresAt - 1);
    const auto atExpiry = window->GetDisplay(mission.expiresAt);
    Require(beforeExpiry.expiry.rfind("Expires ", 0) == 0 && atExpiry.expiry.rfind("Expired ", 0) == 0
            && beforeExpiry.expiry.substr(8) == atExpiry.expiry.substr(8)
            && atExpiry.expiry.substr(8, 4) == "2039" && atExpiry.action == "Deactivate",
        "quest expiry truncated the unsigned timestamp or changed server-owned activation");
    auto* connection = CRagConnection::instance();
    connection->Disconnect();
    LoopbackPeer peer(*connection);
    const int x = window->m_x + 240;
    const int y = window->m_y + window->GetDisplay().footer + 12;
    g_windowMgr.OnLBtnDown(x, y);
    g_windowMgr.OnLBtnUp(x, y);
    Require(peer.ReceiveExact(7) == std::vector<u8>{0xB6, 2, 0x44, 0x33, 0x22, 0x11, 0}
            && window->GetDisplay().action == "Deactivate", "journal click sent wrong bytes or changed state before confirmation");
    CGameModePacketRouter router;
    RegisterDefaultGameModePacketHandlers(router);
    const std::array<u8, 7> response{0xB7, 2, 0x44, 0x33, 0x22, 0x11, 0};
    Require(router.Dispatch(mode, {0x02B7, 7, response.data()}) && window->GetDisplay().rows.empty(),
        "server confirmation did not remove the quest from the active tab");
    selectTab(1);
    Require(window->GetDisplay().tab == 1 && window->GetDisplay().action == "Activate",
        "inactive tab did not expose the server-confirmed quest action");
    const std::array<u8, 6> completion{0xB4, 2, 0x44, 0x33, 0x22, 0x11};
    g_windowMgr.OnLBtnDown(x, y);
    Require(router.Dispatch(mode, {0x02B4, 6, completion.data()}), "quest removal did not dispatch");
    g_windowMgr.OnLBtnUp(x, y);
    Require(window->GetDisplay().rows.empty() && window->GetDisplay().action.empty()
            && SelectSocket(peer.peer.value, true, false, std::chrono::milliseconds(30)) == 0,
        "completed quest retained visible controls or emitted a stale activation");
    Require(g_windowMgr.OnQtKeyDown('Q', false, false, false) && !g_windowMgr.m_questWnd,
        "Q did not retire the journal window");
    Require(g_windowMgr.OnQtKeyDown('Q', false, false, false) && g_windowMgr.m_questWnd
        && g_windowMgr.m_questWnd->GetDisplay().tab == 1, "reopened journal lost its selected tab");
    g_windowMgr.DeleteWindow(g_windowMgr.m_questWnd);
    connection->Disconnect();
    SkillPacketReplayAccess::Restore(oldMode, oldModeType);
    journal = std::move(saved);
}

void QuestReconnectProductionReplay()
{
    SetCase("quest_reconnect_production", "PK50.04", "PK50.04-quest-reconnect",
        "map socket termination -> game mode exit -> new character quest snapshot");
    auto saved = std::move(g_session.m_questJournal);
    auto& journal = g_session.m_questJournal;
    const int requestedMode = g_modeMgr.GetRequestedModeType();
    const int pendingReturn = g_session.m_pendingReturnToCharSelect;
    auto* oldMode = SkillPacketReplayAccess::Current();
    const int oldModeType = SkillPacketReplayAccess::CurrentType();
    CGameMode mode;
    SkillPacketReplayAccess::SetCurrent(&mode);
    CGameModePacketRouter router;
    RegisterDefaultGameModePacketHandlers(router);
    journal.states[1] = ro::quest::State::Active;
    journal.missions[1].expiresAt = 500;
    Require(g_windowMgr.MakeWindow(UIWindowMgr::WID_QUESTWND), "old character could not open quest journal");
    TestConnection connection;
    Require(!mode.ProcessNetworkUpdate(connection, router, 8, GetTickCount())
            && g_modeMgr.GetRequestedModeType() == 0, "terminal map socket did not request login");
    mode.OnExit();
    Require(journal.states.empty() && journal.missions.empty() && !g_windowMgr.m_questWnd,
        "game-mode exit retained the old character's journal or window");

    CGameMode fresh;
    SkillPacketReplayAccess::SetCurrent(&fresh);
    LoopbackPeer peer(connection);
    const std::vector<u8> list{0xB1, 2, 13, 0, 1, 0, 0, 0, 2, 0, 0, 0, 0};
    peer.Send(list);
    WaitKernelPending(connection, static_cast<int>(list.size()));
    Require(fresh.ProcessNetworkUpdate(connection, router, 8, GetTickCount()),
        "new character did not process its quest snapshot");
    Require(!g_windowMgr.m_questWnd, "quest snapshot opened the journal before the player requested it");
    auto* window = static_cast<UIQuestWnd*>(g_windowMgr.MakeWindow(UIWindowMgr::WID_QUESTWND));
    Require(window != nullptr, "new character could not reopen the journal");
    const int tabX = window->m_x + 102;
    const int tabY = window->m_y + 26;
    g_windowMgr.OnLBtnDown(tabX, tabY);
    g_windowMgr.OnLBtnUp(tabX, tabY);
    const auto display = window->GetDisplay();
    Require(display.rows.size() == 1 && display.rows.front().id == 2 && display.action == "Activate"
            && display.expiry.empty(), "new character journal retained an old quest or expiry");
    g_windowMgr.DeleteWindow(window);
    connection.Disconnect();
    journal = std::move(saved);
    g_session.m_pendingReturnToCharSelect = pendingReturn;
    SetPendingLoginStatus("");
    RegisterDefaultGameModePacketHandlers(GetProductionGameModePacketRouter());
    SkillPacketReplayAccess::Restore(oldMode, oldModeType);
    g_modeMgr.Switch(requestedMode, "");
}

void PartyItemPickupProductionReplay()
{
    SetCase("party_item_pickup", "PK15", "selected-20080910-02b8",
        "production socket -> party item notice");
    auto* connection = CRagConnection::instance();
    connection->Disconnect();
    LoopbackPeer peer(*connection);
    CGameMode mode;
    CGameModePacketRouter router;
    RegisterDefaultGameModePacketHandlers(router);
    const auto oldParty = g_session.m_partyList;
    const auto oldAid = g_session.m_aid;
    g_session.m_partyList.clear();
    g_session.m_aid = 0x12345679;
    auto& member = g_session.m_partyList.emplace_back();
    member.AID = 0x12345678;
    member.characterName = "Bob %s";
    member.isValid = 1;
    g_windowMgr.ClearChatEvents();
    const auto inventoryCount = g_session.GetInventoryItems().size();

    const std::vector<u8> pickup{0xb8, 2, 0x78, 0x56, 0x34, 0x12, 0xb1, 4, 1, 0, 7,
        0, 0, 0, 0, 0, 0, 0, 0, 2, 0, 4};
    peer.Send(std::vector<u8>(pickup.begin(), pickup.begin() + 9));
    WaitKernelPending(PacketStreamReplayAccess::Native(*connection), 9);
    Require(ProcessGameModePacketLoop(mode, *connection, router, 2).packetsDispatched == 0
        && connection->IsOpen() && g_windowMgr.GetChatEvents().empty(),
        "partial party item notice disconnected or dispatched");
    std::vector<u8> tail(pickup.begin() + 9, pickup.end());
    tail.insert(tail.end(), {0x94, 2, 1, 0, 0, 0, 0, 0, 0, 0});
    peer.Send(tail);
    WaitKernelPending(PacketStreamReplayAccess::Native(*connection), tail.size());
    Require(ProcessGameModePacketLoop(mode, *connection, router, 2).packetsDispatched == 2
        && connection->IsOpen(), "party item notice misaligned the following packet");
    const auto& events = g_windowMgr.GetChatEvents();
    ITEM_INFO item{};
    item.SetItemId(1201);
    item.m_location = 2;
    item.m_itemType = 4;
    item.m_isIdentified = 1;
    item.m_refiningLevel = 7;
    Require(events.size() == 1 && events.front().text.find(member.characterName) != std::string::npos
        && events.front().text.find(item.GetItemName()) != std::string::npos && events.front().color == 0x00ffffu
        && events.front().source.route == ro::chat::NoticeRoute::Normal
        && events.front().source.type == ro::chat::NoticeType::PartyItem,
        "party item notice lost its picker, item or source chat routing");

    auto ignored = pickup;
    ignored[2] = 0x79;
    peer.Send(ignored);
    ignored[2] = 0x7a;
    peer.Send(ignored);
    WaitKernelPending(PacketStreamReplayAccess::Native(*connection), pickup.size() * 2);
    Require(ProcessGameModePacketLoop(mode, *connection, router, 2).packetsDispatched == 2
        && events.size() == 1 && g_session.GetInventoryItems().size() == inventoryCount,
        "self or unknown party picker announced loot or changed inventory");
    connection->Disconnect();
    g_session.m_partyList = oldParty;
    g_session.m_aid = oldAid;
    g_windowMgr.ClearChatEvents();
}

void PartyInviteChatProductionReplay()
{
    SetCase("party_invite_chat_production", "PK46.02", "PK46.02-party-invite-chat",
        "SubmitSourceChat -> ProcessSourceTalk -> selected party invite and privacy packets");
    auto* connection = CRagConnection::instance();
    connection->Disconnect();
    CGameMode mode;
    const bool savedRefuse = g_session.m_refusePartyInvites;
    const auto savedParty = g_session.m_partyList;
    g_session.m_refusePartyInvites = false;
    g_session.m_partyList.clear();
    LoopbackPeer peer(*connection);
    Require(!mode.SubmitSourceChat("/invite Bob", "", nullptr), "party invite was sent without a party");
    g_session.m_partyList.emplace_back();
    Require(!mode.SubmitSourceChat("/invite 123456789012345678901234", "", nullptr)
            && SelectSocket(peer.peer.value, true, false, std::chrono::milliseconds(30)) == 0,
        "a 24-byte player name emitted an invitation");
    Require(mode.SubmitSourceChat("/invite \"Bob Smith\"", "", nullptr), "named party invite failed");
    std::vector<u8> expected(26, 0);
    expected[0] = 0xC4;
    expected[1] = 0x02;
    const std::string name = "Bob Smith";
    std::copy(name.begin(), name.end(), expected.begin() + 2);
    Require(peer.ReceiveExact(26) == expected, "named invite differed from the selected frame");
    Require(mode.SubmitSourceChat("/refuse", "", nullptr)
            && peer.ReceiveExact(3) == std::vector<u8>{0xC8, 0x02, 1}
            && !g_session.m_refusePartyInvites, "party refusal request changed local state before confirmation");
    CGameModePacketRouter router;
    RegisterDefaultGameModePacketHandlers(router);
    const std::array<u8, 3> refused{0xC9, 0x02, 1};
    PacketView view{};
    int consumed = 0;
    Require(TryReadPacket(refused.data(), refused.size(), view, consumed)
            && consumed == refused.size() && router.Dispatch(mode, view) && g_session.m_refusePartyInvites,
        "server did not confirm party invitation refusal");
    Require(mode.SubmitSourceChat("/accept", "", nullptr)
            && peer.ReceiveExact(3) == std::vector<u8>{0xC8, 0x02, 0}
            && g_session.m_refusePartyInvites, "party allow request changed local state before confirmation");
    const std::array<u8, 3> allowed{0xC9, 0x02, 0};
    Require(TryReadPacket(allowed.data(), allowed.size(), view, consumed)
            && consumed == allowed.size() && router.Dispatch(mode, view) && !g_session.m_refusePartyInvites,
        "server did not confirm party invitations were allowed");
    connection->Disconnect();
    g_session.m_refusePartyInvites = savedRefuse;
    g_session.m_partyList = savedParty;
}

void PartyCreateProductionSendReplay()
{
    SetCase("party_create_production_send", "PK46.02", "PK46.02-map-party-create-request",
        "UIPartyOptionWnd submit -> CGameMode::SendMsg -> RequestCreateParty -> CRagConnection::SendPacket");
    const auto savedPartyList = g_session.m_partyList;
    const std::string savedPartyName = g_session.m_partyName;
    const bool savedMaster = g_session.m_amIPartyMaster;
    const bool savedExpShare = g_session.m_partyExpShare;
    const bool savedItemCollectType = g_session.m_itemCollectType;
    const bool savedItemDivType = g_session.m_itemDivType;
    const u32 savedAid = g_session.m_aid;
    g_session.m_partyList.clear();
    g_session.m_aid = 0x11223344;
    g_session.m_partyExpShare = false;
    g_session.m_itemCollectType = false;
    g_session.m_itemDivType = false;
    CRagConnection* const connection = CRagConnection::instance();
    connection->Disconnect();
    CGameMode mode;
    const std::string overlongName(26, 'P');
    Require(mode.SendMsg(CGameMode::GameMsg_RequestPartyCreate,
            reinterpret_cast<msgparam_t>(const_cast<char*>(overlongName.c_str())), 0x07, 0) == 0,
        "party creation reported success without an open connection");
    Require(mode.m_pendingPartyCreateName.empty(),
        "failed party-create send retained a pending name");

    LoopbackPeer peer(*connection);
    const std::string whitespaceName(" \t\r\n ");
    Require(mode.SendMsg(CGameMode::GameMsg_RequestPartyCreate,
            reinterpret_cast<msgparam_t>(const_cast<char*>(whitespaceName.c_str())), 0x07, 0) == 0,
        "party creation accepted an empty normalized name");
    Require(SelectSocket(peer.peer.value, true, false, std::chrono::milliseconds(50)) == 0,
        "empty normalized party name emitted bytes");

    Require(mode.SendMsg(CGameMode::GameMsg_RequestPartyCreate,
            reinterpret_cast<msgparam_t>(const_cast<char*>(overlongName.c_str())), 0x07, 0) != 0,
        "party creation rejected a valid name after normalization");
    const std::vector<u8> captured = peer.ReceiveExact(28);
    std::vector<u8> expected(28, 0);
    expected[0] = 0xE8;
    expected[1] = 0x01;
    std::fill(expected.begin() + 2, expected.begin() + 25, static_cast<u8>('P'));
    expected[26] = 1;
    expected[27] = 1;
    Require(captured == expected,
        "party-create packet differs in opcode, name, or loot rules");
    Require(mode.m_pendingPartyCreateName == std::string(23, 'P')
        && mode.m_pendingPartyCreateExpShare && !g_session.m_partyExpShare
        && !g_session.m_itemCollectType && !g_session.m_itemDivType,
        "party-create send did not retain pending EXP or changed options before the server reply");

    CGameModePacketRouter router;
    RegisterDefaultGameModePacketHandlers(router);
    const auto dispatch = [&](const std::vector<u8>& bytes) {
        PacketView view{};
        int consumed = 0;
        Require(TryReadPacket(bytes.data(), bytes.size(), view, consumed)
                && consumed == bytes.size() && router.Dispatch(mode, view),
            "party-create response did not frame and dispatch");
    };
    const auto pendingName = mode.m_pendingPartyCreateName;
    const std::array<u8, 4> oversizedCreate{0xfa, 0, 0, 0};
    Require(router.Dispatch(mode, {0x00fa, 4, oversizedCreate.data()}),
        "party creation result handler is missing");
    dispatch({0xfa, 0, 4});
    Require(mode.m_pendingPartyCreateName == pendingName && mode.m_pendingPartyCreateExpShare
            && g_session.GetNumParty() == 0,
        "invalid party-create response consumed the pending request or published a party");
    dispatch({0xFA, 0x00, 1});
    Require(mode.m_pendingPartyCreateName.empty() && !mode.m_pendingPartyCreateExpShare
            && g_session.GetNumParty() == 0
            && SelectSocket(peer.peer.value, true, false, std::chrono::milliseconds(50)) == 0,
        "party creation rejection retained pending state or sent an EXP change");

    Require(mode.SendMsg(CGameMode::GameMsg_RequestPartyCreate,
            reinterpret_cast<msgparam_t>(const_cast<char*>(overlongName.c_str())), 0x03, 0) != 0,
        "party creation retry failed");
    expected[27] = 0;
    Require(peer.ReceiveExact(28) == expected, "party creation did not keep loot rules independent");
    std::vector<u8> member(81, 0);
    member[0] = 0xE9;
    member[1] = 0x01;
    member[2] = 0x44;
    member[3] = 0x33;
    member[4] = 0x22;
    member[5] = 0x11;
    std::fill(member.begin() + 15, member.begin() + 38, static_cast<u8>('P'));
    member[39] = 'L';
    member[79] = 1;
    dispatch(member);
    dispatch({0xFA, 0x00, 0});
    Require(peer.ReceiveExact(6) == std::vector<u8>({0x02, 0x01, 1, 0, 0, 0}),
        "successful party-create ACK did not send a separate EXP-only request");
    Require(mode.m_pendingPartyCreateName.empty() && !mode.m_pendingPartyCreateExpShare
            && !g_session.m_partyExpShare && g_session.m_itemCollectType && !g_session.m_itemDivType,
        "successful party-create ACK changed the server-provided options");
    connection->Disconnect();
    g_session.m_partyList = savedPartyList;
    g_session.m_partyName = savedPartyName;
    g_session.m_amIPartyMaster = savedMaster;
    g_session.m_partyExpShare = savedExpShare;
    g_session.m_itemCollectType = savedItemCollectType;
    g_session.m_itemDivType = savedItemDivType;
    g_session.m_aid = savedAid;
    std::cout << "{\"case_id\":\"party_create_production_send\",\"contract_id\":\"PK46.02\",\"fixture_id\":\"PK46.02-map-party-create-request\",\"captured_length\":28,\"loot_rules_sent_at_creation\":true,\"exp_request_after_ack\":true,\"outcome\":\"PASS\"}" << std::endl;
}

void PartyOptionChangeProductionSendReplay()
{
    SetCase("party_option_change_production_send", "PK46.02", "PK46.02-map-party-option-change-request",
        "UIPartyOptionWnd submit -> CGameMode::SendMsg -> RequestChangePartyOptions -> CRagConnection::SendPacket");
    const bool savedExpShare = g_session.m_partyExpShare;
    const bool savedItemCollectType = g_session.m_itemCollectType;
    const bool savedItemDivType = g_session.m_itemDivType;
    const auto savedPartyList = g_session.m_partyList;
    const bool savedMaster = g_session.m_amIPartyMaster;
    g_session.m_partyList.clear();
    g_session.m_partyList.push_back(FRIEND_INFO{});
    g_session.m_amIPartyMaster = true;
    g_session.m_partyExpShare = true;
    g_session.m_itemCollectType = false;
    g_session.m_itemDivType = true;
    UIPartyOptionWnd options;
    options.OpenCreateDialog();
    UIPartyOptionWnd::DisplayData createDisplay;
    Require(options.GetDisplayDataForQt(&createDisplay) && createDisplay.choices.size() == 6
            && std::all_of(createDisplay.choices.begin(), createDisplay.choices.end(),
                [](const UIPartyOptionWnd::DisplayChoice& choice) { return choice.enabled; }),
        "party creation did not expose all three settings");
    options.OpenConfigureDialog();
    UIPartyOptionWnd::DisplayData configureDisplay;
    Require(options.GetDisplayDataForQt(&configureDisplay) && configureDisplay.choices.size() == 6
            && std::all_of(configureDisplay.choices.begin(), configureDisplay.choices.end(),
                [](const UIPartyOptionWnd::DisplayChoice& choice) {
                    return choice.enabled == (choice.groupId == UIPartyOptionWnd::GroupExpShare);
                }),
        "configure party did not limit editing to EXP sharing");
    CRagConnection* const connection = CRagConnection::instance();
    connection->Disconnect();
    CGameMode mode;
    struct RestorePartyOptionMode {
        CMode* owner = SkillPacketReplayAccess::Current();
        int type = SkillPacketReplayAccess::CurrentType();
        ~RestorePartyOptionMode() { SkillPacketReplayAccess::Restore(owner, type); }
    } restoreMode;
    SkillPacketReplayAccess::SetCurrent(&mode);
    const auto openConfigure = [] {
        Require(!g_windowMgr.m_partyOptionWnd, "configure confirmation requires a fresh settings owner");
        auto* owner = static_cast<UIPartyOptionWnd*>(g_windowMgr.MakeWindow(UIWindowMgr::WID_PARTYOPTIONWND));
        Require(owner != nullptr, "could not open the managed party settings window");
        owner->OpenConfigureDialog();
        return owner;
    };
    const auto chooseExp = [](UIPartyOptionWnd& owner, int option) {
        UIPartyOptionWnd::DisplayData display;
        Require(owner.GetDisplayDataForQt(&display), "party settings did not expose its EXP choices");
        const auto choice = std::find_if(display.choices.begin(), display.choices.end(), [option](const auto& row) {
            return row.groupId == UIPartyOptionWnd::GroupExpShare && row.optionId == option;
        });
        Require(choice != display.choices.end() && choice->enabled, "party master cannot select EXP sharing");
        owner.OnLBtnDown(choice->x + 1, choice->y + 1);
        owner.OnLBtnUp(choice->x + 1, choice->y + 1);
    };
    const auto confirm = [](UIPartyOptionWnd& owner) {
        UIPartyOptionWnd::DisplayData display;
        Require(owner.GetDisplayDataForQt(&display), "party settings did not expose confirmation");
        const auto button = std::find_if(display.buttons.begin(), display.buttons.end(), [](const auto& row) {
            return row.id == UIPartyOptionWnd::ButtonConfirm;
        });
        Require(button != display.buttons.end() && button->visible, "party settings confirm button is missing");
        owner.OnLBtnDown(button->x + 1, button->y + 1);
        owner.OnLBtnUp(button->x + 1, button->y + 1);
    };
    Require(mode.SendMsg(CGameMode::GameMsg_RequestPartyChangeOptions, 0, 0, 0) == 0,
        "party-option change reported success without an open connection");
    auto* pending = openConfigure();
    chooseExp(*pending, 0);
    confirm(*pending);
    Require(g_windowMgr.m_partyOptionWnd == pending, "failed EXP change did not keep the settings open for retry");
    Require(g_session.m_partyExpShare && !g_session.m_itemCollectType && g_session.m_itemDivType,
        "failed party-option send optimistically changed local option state");

    LoopbackPeer peer(*connection);
    g_session.m_amIPartyMaster = false;
    Require(mode.SendMsg(CGameMode::GameMsg_RequestPartyChangeOptions, 0, 0, 0) == 0
            && SelectSocket(peer.peer.value, true, false, std::chrono::milliseconds(50)) == 0,
        "a non-leader sent an EXP sharing request");
    g_session.m_amIPartyMaster = true;
    for (u8 exp = 0; exp < 2; ++exp) {
        Require(mode.SendMsg(CGameMode::GameMsg_RequestPartyChangeOptions,
                static_cast<msgparam_t>(exp | 0x06), 0, 0) != 0,
            "production party-option sender rejected a valid EXP sharing value");
        const std::vector<u8> captured = peer.ReceiveExact(6);
        const std::vector<u8> expected{0x02, 0x01, exp, 0, 0, 0};
        Require(captured == expected,
            "party-option request did not encode only the four-byte EXP value");
        Require(g_session.m_partyExpShare && !g_session.m_itemCollectType && g_session.m_itemDivType,
            "successful party-option send changed local options before the server reply");
    }
    confirm(*pending);
    Require(!g_windowMgr.m_partyOptionWnd && peer.ReceiveExact(6) == std::vector<u8>{0x02, 0x01, 0, 0, 0, 0},
        "managed confirmation failed to send one EXP-only request and retire its owner");
    Require(g_session.m_partyExpShare && !g_session.m_itemCollectType && g_session.m_itemDivType,
        "managed confirmation changed server-owned options before the acknowledgement");
    CGameModePacketRouter router;
    RegisterDefaultGameModePacketHandlers(router);
    const auto dispatch = [&](u8 exp) {
        const std::vector<u8> bytes{0x01, 0x01, exp, 0, 0, 0};
        PacketView view{};
        int consumed = 0;
        Require(TryReadPacket(bytes.data(), bytes.size(), view, consumed)
                && consumed == bytes.size() && router.Dispatch(mode, view),
            "party-option reply did not frame and dispatch");
    };
    dispatch(2);
    Require(g_session.m_partyExpShare, "server EXP refusal overwrote the current setting");
    dispatch(0);
    Require(!g_session.m_partyExpShare && !g_session.m_itemCollectType && g_session.m_itemDivType,
        "server EXP change did not update only the EXP setting");
    auto* unchanged = openConfigure();
    unchanged->OnKeyDown(VK_RETURN);
    Require(!g_windowMgr.m_partyOptionWnd
        && SelectSocket(peer.peer.value, true, false, std::chrono::milliseconds(30)) == 0,
        "unchanged EXP sharing sent a request or left the settings open");
    auto* acknowledgedInFlight = openConfigure();
    chooseExp(*acknowledgedInFlight, 1);
    dispatch(1);
    confirm(*acknowledgedInFlight);
    Require(!g_windowMgr.m_partyOptionWnd && g_session.m_partyExpShare
        && SelectSocket(peer.peer.value, true, false, std::chrono::milliseconds(30)) == 0,
        "confirmation sent a redundant request after the server published the draft value");
    auto* departed = openConfigure();
    chooseExp(*departed, 0);
    g_session.m_partyList.clear();
    confirm(*departed);
    Require(!g_windowMgr.m_partyOptionWnd
        && SelectSocket(peer.peer.value, true, false, std::chrono::milliseconds(30)) == 0,
        "settings left open after party departure sent an EXP request or stayed open");
    connection->Disconnect();
    g_session.m_partyList = savedPartyList;
    g_session.m_amIPartyMaster = savedMaster;
    g_session.m_partyExpShare = savedExpShare;
    g_session.m_itemCollectType = savedItemCollectType;
    g_session.m_itemDivType = savedItemDivType;
    std::cout << "{\"case_id\":\"party_option_change_production_send\",\"contract_id\":\"PK46.02\",\"fixture_id\":\"PK46.02-map-party-option-change-request\",\"exp_only\":true,\"server_reply_owns_exp_cache\":true,\"outcome\":\"PASS\"}" << std::endl;
}

void PartyDisbandProductionSendReplay()
{
    SetCase("party_disband_production_send", "PK46.02", "PK46.02-map-party-leave-request",
        "CGameMode::SendMsg -> remove-member frames -> 0x0100 leave");
    const auto savedPartyList = g_session.m_partyList;
    const u32 savedAid = g_session.m_aid;
    const bool savedMaster = g_session.m_amIPartyMaster;
    g_session.m_aid = 0x55667788;
    g_session.m_partyList.clear();
    g_session.m_amIPartyMaster = true;
    CRagConnection* const connection = CRagConnection::instance();
    connection->Disconnect();
    LoopbackPeer peer(*connection);
    CGameMode mode;
    CGameModePacketRouter router;
    RegisterDefaultGameModePacketHandlers(router);
    const u8 leave[] = {0x00, 0x01};
    Require(ro::net::GetPacketSize(0x0100) == 0
            && !router.Dispatch(mode, PacketView{0x0100, 2, leave}),
        "outbound-only party leave was registered as an incoming frame");
    Require(mode.SendMsg(CGameMode::GameMsg_RequestPartyDisband, 0, 0, 0) == 0,
        "party disband accepted an empty local party");
    Require(SelectSocket(peer.peer.value, true, false, std::chrono::milliseconds(50)) == 0,
        "empty-party disband emitted bytes");

    FRIEND_INFO leader{};
    leader.AID = g_session.m_aid;
    leader.characterName = "Leader";
    FRIEND_INFO member{};
    member.AID = 0x11223344;
    member.characterName = "Target";
    FRIEND_INFO invalid{};
    invalid.characterName = "Invalid";
    g_session.m_partyList.push_back(leader);
    g_session.m_partyList.push_back(member);
    g_session.m_partyList.push_back(invalid);
    g_session.m_amIPartyMaster = false;
    Require(mode.SendMsg(CGameMode::GameMsg_RequestPartyDisband, 0, 0, 0) == 0,
        "non-master party disband was accepted");
    Require(SelectSocket(peer.peer.value, true, false, std::chrono::milliseconds(50)) == 0,
        "non-master party disband emitted bytes");

    g_session.m_amIPartyMaster = true;
    Require(mode.SendMsg(CGameMode::GameMsg_RequestPartyDisband, 0, 0, 0) != 0,
        "master party disband failed with a valid member");
    std::vector<u8> expected(32, 0);
    expected[0] = 0x03;
    expected[1] = 0x01;
    expected[2] = 0x44;
    expected[3] = 0x33;
    expected[4] = 0x22;
    expected[5] = 0x11;
    std::copy(member.characterName.begin(), member.characterName.end(), expected.begin() + 6);
    expected[31] = 0x01;
    const std::vector<u8> captured = peer.ReceiveExact(expected.size());
    Require(captured == expected,
        "master disband did not send the valid member removal followed by 0x0100 leave");
    connection->Disconnect();
    g_session.m_partyList = savedPartyList;
    g_session.m_aid = savedAid;
    g_session.m_amIPartyMaster = savedMaster;
    std::cout << "{\"case_id\":\"party_disband_production_send\",\"contract_id\":\"PK46.02\",\"fixture_id\":\"PK46.02-map-party-leave-request\",\"empty_and_nonmaster_guards\":true,\"valid_member_remove_then_leave\":true,\"captured_length\":32,\"outcome\":\"PASS\"}" << std::endl;
}

void PartyInviteResultProductionReceiveReplay()
{
    SetCase("party_invite_result_production_receive", "PK46.02", "PK46.02-map-party-invite-request",
        "ProcessGameModePacketLoop -> production packet router -> HandlePartyInviteAck");
    g_windowMgr.ClearChatEvents();
    CGameMode mode;
    TestConnection connection;
    CGameModePacketRouter& router = GetProductionGameModePacketRouter();
    router.Clear();
    RegisterDefaultGameModePacketHandlers(router);

    std::vector<u8> basic(27, 0);
    basic[0] = 0xFD;
    std::copy_n("Alice", 5, basic.begin() + 2);
    basic[26] = 2;
    Require(connection.QueueBytes(basic), "could not queue basic party-invite result");
    const GameModePacketLoopResult basicResult = ProcessGameModePacketLoop(mode, connection, router, 1);
    Require(basicResult.packetsProcessed == 1 && basicResult.packetsDispatched == 1,
        "production router did not dispatch the 0x00FD party-invite result");
    const auto& basicEvents = g_windowMgr.GetChatEvents();
    Require(basicEvents.size() == 1 && basicEvents.back().text == "Alice accepted the party invitation."
        && basicEvents.back().color == 0x0000C000,
        "basic party-invite success result did not produce the expected system notice");

    std::vector<u8> extended(30, 0);
    extended[0] = 0xC5;
    extended[1] = 0x02;
    std::copy_n("Alice", 5, extended.begin() + 2);
    extended[26] = 5;
    Require(connection.QueueBytes(std::vector<u8>(extended.begin(), extended.begin() + 27)),
        "could not queue partial extended party-invite result");
    const GameModePacketLoopResult partial = ProcessGameModePacketLoop(mode, connection, router, 1);
    Require(partial.packetsProcessed == 0 && g_windowMgr.GetChatEvents().size() == 1,
        "partial 0x02C5 result was dispatched before its four-byte code arrived");
    Require(connection.QueueBytes(std::vector<u8>(extended.begin() + 27, extended.end())),
        "could not complete extended party-invite result");
    const GameModePacketLoopResult extendedResult = ProcessGameModePacketLoop(mode, connection, router, 1);
    Require(extendedResult.packetsProcessed == 1 && extendedResult.packetsDispatched == 1,
        "production router did not dispatch the complete 0x02C5 party-invite result");
    const auto& resultEvents = g_windowMgr.GetChatEvents();
    Require(resultEvents.size() == 2 && resultEvents.back().text == "The character blocked party invitations."
        && resultEvents.back().color == 0x00FF4040,
        "extended party-invite denial result did not produce the expected system notice");

    extended[26] = 10;
    PacketView truncated{};
    truncated.packetId = 0x02c5;
    truncated.packetLength = 27;
    truncated.data = extended.data();
    Require(router.Dispatch(mode, truncated) && g_windowMgr.GetChatEvents().size() == 2,
        "router applied a party-invite result with three missing bytes");
    std::fill(extended.begin() + 2, extended.begin() + 26, 0);
    Require(connection.QueueBytes(extended), "could not queue the active-instance invitation denial");
    const auto instanceResult = ProcessGameModePacketLoop(mode, connection, router, 1);
    const auto& instanceEvents = g_windowMgr.GetChatEvents();
    Require(instanceResult.packetsDispatched == 1 && instanceEvents.size() == 3
        && instanceEvents.back().text == "You cannot invite players while your party has an active instance."
        && instanceEvents.back().color == 0x00FF4040,
        "selected active-instance denial did not produce the expected system notice");

    extended[27] = 1;
    Require(connection.QueueBytes(extended), "could not queue an unknown extended party-invite result");
    const auto unknownExtended = ProcessGameModePacketLoop(mode, connection, router, 1);
    Require(unknownExtended.packetsDispatched == 1 && g_windowMgr.GetChatEvents().size() == 3,
        "unknown extended party-invite result was narrowed to eight bits");

    std::vector<u8> unknown(27, 0);
    unknown[0] = 0xFD;
    unknown[26] = 6;
    Require(connection.QueueBytes(unknown), "could not queue unknown party-invite result");
    const GameModePacketLoopResult unknownResult = ProcessGameModePacketLoop(mode, connection, router, 1);
    Require(unknownResult.packetsProcessed == 1 && unknownResult.packetsDispatched == 1
        && g_windowMgr.GetChatEvents().size() == 3,
        "unknown party-invite result fabricated a system notice");
    g_windowMgr.ClearChatEvents();
    std::cout << "{\"case_id\":\"party_invite_result_production_receive\",\"contract_id\":\"PK46.02\",\"fixture_id\":\"PK46.02-map-party-invite-request\",\"basic_success_notice\":true,\"extended_partial_frame_buffered\":true,\"extended_denial_notice\":true,\"unknown_result_ignored\":true,\"outcome\":\"PASS\"}" << std::endl;
}

void PartyOptionChangeResultProductionReceiveReplay()
{
    SetCase("party_option_change_result_production_receive", "PK46.02", "PK46.02-map-party-option-change-request",
        "ProcessGameModePacketLoop -> production packet router -> HandlePartyOptionChanged");
    const bool savedExpShare = g_session.m_partyExpShare;
    const bool savedItemCollectType = g_session.m_itemCollectType;
    const bool savedItemDivType = g_session.m_itemDivType;
    g_session.m_partyExpShare = true;
    g_session.m_itemCollectType = false;
    g_session.m_itemDivType = true;
    g_windowMgr.ClearChatEvents();
    CGameMode mode;
    TestConnection connection;
    CGameModePacketRouter& router = GetProductionGameModePacketRouter();
    router.Clear();
    RegisterDefaultGameModePacketHandlers(router);

    const std::vector<u8> denied{0x01,0x01,0x02,0x00,0x00,0x00};
    Require(connection.QueueBytes(denied), "could not queue denied party-option result");
    const GameModePacketLoopResult deniedResult = ProcessGameModePacketLoop(mode, connection, router, 1);
    Require(deniedResult.packetsProcessed == 1 && deniedResult.packetsDispatched == 1
        && g_session.m_partyExpShare && !g_session.m_itemCollectType && g_session.m_itemDivType,
        "denied party-option result changed the local option cache");
    Require(g_windowMgr.GetChatEvents().size() == 1
        && g_windowMgr.GetChatEvents().back().text == "Cannot change EXP sharing right now.",
        "denied party-option result did not queue its system notice");

    const std::vector<u8> disabled{0x01,0x01,0x00,0x00,0x00,0x00};
    Require(connection.QueueBytes(std::vector<u8>(disabled.begin(), disabled.begin() + 5)),
        "could not queue partial party-option result");
    const GameModePacketLoopResult partial = ProcessGameModePacketLoop(mode, connection, router, 1);
    Require(partial.packetsProcessed == 0 && g_session.m_partyExpShare,
        "partial party-option result mutated EXP state");
    Require(connection.QueueBytes(std::vector<u8>(disabled.begin() + 5, disabled.end())),
        "could not complete party-option result");
    const GameModePacketLoopResult disabledResult = ProcessGameModePacketLoop(mode, connection, router, 1);
    Require(disabledResult.packetsProcessed == 1 && !g_session.m_partyExpShare
        && !g_session.m_itemCollectType && g_session.m_itemDivType,
        "six-byte party-option success did not update EXP while retaining item cache");

    const std::array<u8, 7> oversizedOption{1, 1, 1, 0, 0, 0};
    Require(router.Dispatch(mode, {0x0101, 7, oversizedOption.data()}),
        "party option result handler is missing");
    Require(connection.QueueBytes({1, 1, 3, 0, 0, 0})
        && ProcessGameModePacketLoop(mode, connection, router, 1).packetsDispatched == 1
        && !g_session.m_partyExpShare && !g_session.m_itemCollectType && g_session.m_itemDivType,
        "invalid party option response changed server-confirmed options");

    const std::vector<u8> enabled{0x01,0x01,0x01,0x00,0x00,0x00};
    Require(connection.QueueBytes(enabled), "could not queue successful party-option result");
    const GameModePacketLoopResult enabledResult = ProcessGameModePacketLoop(mode, connection, router, 1);
    Require(enabledResult.packetsProcessed == 1 && g_session.m_partyExpShare
        && !g_session.m_itemCollectType && g_session.m_itemDivType,
        "party-option EXP enable result changed the unrelated item cache");

    g_session.m_partyExpShare = savedExpShare;
    g_session.m_itemCollectType = savedItemCollectType;
    g_session.m_itemDivType = savedItemDivType;
    g_windowMgr.ClearChatEvents();
    std::cout << "{\"case_id\":\"party_option_change_result_production_receive\",\"contract_id\":\"PK46.02\",\"fixture_id\":\"PK46.02-map-party-option-change-request\",\"denial_keeps_cache\":true,\"partial_frame_buffered\":true,\"six_byte_response_updates_exp_only\":true,\"outcome\":\"PASS\"}" << std::endl;
}

void PartyMemberRemovedProductionReceiveReplay()
{
    SetCase("party_member_removed_production_receive", "PK46.02", "PK46.02-map-party-member-removal-notification",
        "ProcessGameModePacketLoop -> production packet router -> HandlePartyMemberRemoved -> CSession");
    const std::vector<FRIEND_INFO> savedMembers(g_session.GetPartyList().begin(), g_session.GetPartyList().end());
    const std::string savedPartyName = g_session.m_partyName;
    const std::string savedPlayerName = g_session.GetPlayerName();
    const std::string savedMap = g_session.m_curMap;
    const u32 savedAid = g_session.m_aid;
    const bool savedMaster = g_session.m_amIPartyMaster;
    const bool savedExp = g_session.m_partyExpShare;
    const bool savedDiv = g_session.m_itemDivType;
    const bool savedCollect = g_session.m_itemCollectType;
    g_session.ClearParty();
    g_session.m_aid = 42;
    std::snprintf(g_session.m_playerName, sizeof(g_session.m_playerName), "%s", "Self");
    std::snprintf(g_session.m_curMap, sizeof(g_session.m_curMap), "prontera");
    g_session.m_partyName = "Replay party";
    g_session.m_amIPartyMaster = true;
    g_session.m_partyExpShare = true;
    g_session.m_itemDivType = true;
    g_session.m_itemCollectType = true;
    FRIEND_INFO member{};
    member.isValid = 1;
    member.AID = 77;
    member.characterName = "Peer";
    member.mapName = "prontera.gat";
    member.partyPositionValid = true;
    g_session.m_partyList.push_back(member);
    g_windowMgr.ClearChatEvents();
    CGameMode mode;
    CPc peer;
    peer.m_gid = 77;
    peer.m_isPc = 1;
    mode.m_runtimeActors.emplace(peer.m_gid, &peer);
    mode.m_actorNameListByGID[peer.m_gid].name = member.characterName;
    mode.m_world = &g_world;
    g_world.RegisterActor(&peer);
    TestConnection connection;
    CGameModePacketRouter& router = GetProductionGameModePacketRouter();
    router.Clear();
    RegisterDefaultGameModePacketHandlers(router);

    auto receive = [&](const std::vector<u8>& frame) {
        Require(connection.QueueBytes(frame), "could not queue party member frame");
        const auto result = ProcessGameModePacketLoop(mode, connection, router, 1);
        Require(result.packetsProcessed == 1 && result.packetsDispatched == 1, "party member frame did not dispatch");
    };
    auto withdrawal = [](u8 aid, const std::string& name, u8 result) {
        auto frame = Unhex("050100000000");
        frame.resize(31);
        frame[2] = aid;
        std::copy(name.begin(), name.end(), frame.begin() + 6);
        frame[30] = result;
        return frame;
    };
    auto hp = Unhex("06014d00000024005000");
    receive(hp);
    Require(peer.m_gage && peer.m_Hp == 36 && peer.m_MaxHp == 80, "party HP did not reach the visible peer");

    receive(withdrawal(77, "Peer", 0x10));
    receive(withdrawal(99, "Peer", 0));
    receive(withdrawal(77, "Self", 1));
    auto oversized = withdrawal(77, "Peer", 0);
    oversized.push_back(0);
    Require(router.Dispatch(mode, {0x0105, 32, oversized.data()}), "oversized withdrawal route missing");
    Require(g_session.GetNumParty() == 1 && g_session.m_partyName == "Replay party" && peer.m_gage
        && g_session.FindPartyMemberByAid(77)->partyPositionValid && g_windowMgr.GetChatEvents().empty(),
        "malformed or mismatched withdrawal changed membership, gauge, marker, or chat");

    receive(withdrawal(42, "Self", 2));
    receive(withdrawal(77, "Peer", 3));
    Require(g_session.GetNumParty() == 1 && peer.m_gage && g_windowMgr.GetChatEvents().size() == 2,
        "withdrawal denials changed membership or omitted their system notices");

    receive(withdrawal(77, "Peer", 0));
    Require(!peer.m_gage && g_session.GetPartyList().empty() && g_session.m_partyName == "Replay party",
        "peer withdrawal failed to remove the member and party gauge while keeping party identity");

    g_session.m_partyList.push_back(member);
    receive(hp);
    auto bgHp = Unhex("e0024d000000");
    bgHp.resize(34);
    bgHp[30] = 60;
    bgHp[32] = 100;
    receive(bgHp);
    receive(withdrawal(77, "Peer", 1));
    Require(g_session.GetNumParty() == 0 && peer.m_gage && peer.m_Hp == 60 && peer.m_MaxHp == 100,
        "peer expulsion removed a gauge since updated by the battleground HP packet");

    g_session.m_partyList.push_back(member);
    receive(hp);
    receive(withdrawal(42, "Self", 1));
    Require(g_session.GetNumParty() == 0 && g_session.m_partyName.empty() && !peer.m_gage
        && !g_session.m_amIPartyMaster && !g_session.m_partyExpShare
        && !g_session.m_itemDivType && !g_session.m_itemCollectType,
        "local expulsion failed to clear the roster, options, and peer gauge");

    g_world.UnregisterActor(&peer);
    mode.m_runtimeActors.erase(peer.m_gid);
    mode.m_world = nullptr;
    g_session.ClearParty();
    g_session.m_partyList.insert(g_session.m_partyList.end(), savedMembers.begin(), savedMembers.end());
    g_session.m_partyName = savedPartyName;
    g_session.m_aid = savedAid;
    std::snprintf(g_session.m_playerName, sizeof(g_session.m_playerName), "%s", savedPlayerName.c_str());
    std::snprintf(g_session.m_curMap, sizeof(g_session.m_curMap), "%s", savedMap.c_str());
    g_session.m_amIPartyMaster = savedMaster;
    g_session.m_partyExpShare = savedExp;
    g_session.m_itemDivType = savedDiv;
    g_session.m_itemCollectType = savedCollect;
    g_windowMgr.ClearChatEvents();
    std::cout << "{\"case_id\":\"party_member_removed_production_receive\",\"contract_id\":\"PK46.02\",\"fixture_id\":\"PK46.02-map-party-member-removal-notification\",\"outcome\":\"PASS\",\"assertions\":\"production route removes named member; cannot-leave result preserves membership and records system notice\"}" << std::endl;
}

void UnequipAcknowledgementCorrelationReplay()
{
    SetCase("unequip_ack_zero_index_correlation", "PK46.02", "PK46.02-map-unequip-item-request",
        "ProcessGameModePacketLoop -> production packet router -> HandleUnequipItemAck");
    CGameMode mode;
    const u32 savedPendingIndex = mode.m_waitingTakeoffEquipAck;
    mode.m_waitingTakeoffEquipAck = 123;
    TestConnection connection;
    CGameModePacketRouter& router = GetProductionGameModePacketRouter();
    router.Clear();
    RegisterDefaultGameModePacketHandlers(router);

    const std::vector<u8> uncorrelatedFailure{0xac, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00};
    Require(connection.QueueBytes(uncorrelatedFailure), "could not queue zero-index unequip failure acknowledgement");
    const GameModePacketLoopResult zeroIndexResult = ProcessGameModePacketLoop(mode, connection, router, 1);
    Require(zeroIndexResult.packetsProcessed == 1 && zeroIndexResult.packetsDispatched == 1
        && mode.m_waitingTakeoffEquipAck == 123,
        "zero-index unequip failure acknowledgement cleared an unrelated pending item index");

    const std::vector<u8> matchingFailure{0xac, 0x00, 123, 0x00, 0x00, 0x00, 0x00};
    Require(connection.QueueBytes(matchingFailure), "could not queue matching unequip failure acknowledgement");
    const GameModePacketLoopResult matchingResult = ProcessGameModePacketLoop(mode, connection, router, 1);
    Require(matchingResult.packetsProcessed == 1 && mode.m_waitingTakeoffEquipAck == 0,
        "matching unequip acknowledgement did not clear the pending item index");

    mode.m_waitingTakeoffEquipAck = savedPendingIndex;
    std::cout << "{\"case_id\":\"unequip_ack_zero_index_correlation\",\"contract_id\":\"PK46.02\",\"fixture_id\":\"PK46.02-map-unequip-item-request\",\"outcome\":\"PASS\",\"assertions\":\"zero-index ack preserves unrelated pending item; matching ack clears it\"}" << std::endl;
}

void TradeLockProductionSendReplay()
{
    SetCase("trade_lock_production_send", "PK46.02", "PK01.02-final-00eb-trade-lock",
        "Commerce::Action(lockTrade) -> production CRagConnection::SendPacket");
    const ro::commerce::State savedState = ro::commerce::state;
    ro::commerce::Reset();
    ro::commerce::state.tradeActive = true;
    CRagConnection* const connection = CRagConnection::instance();
    connection->Disconnect();
    const ro::commerce::Command lock{"lockTrade"};
    Require(!ro::commerce::Action(lock) && !ro::commerce::state.lockPending,
        "failed trade-lock send entered pending state");

    LoopbackPeer peer(*connection);
    Require(ro::commerce::Action(lock) && ro::commerce::state.lockPending,
        "valid trade-lock action did not send or enter pending state");
    const std::vector<u8> captured = peer.ReceiveExact(2);
    Require(captured == std::vector<u8>({0xeb, 0x00}),
        "production trade-lock action did not emit the selected two-byte frame");
    Require(!ro::commerce::Action(lock) && ro::commerce::state.lockPending,
        "duplicate trade-lock action was not suppressed while pending");

    connection->Disconnect();
    ro::commerce::state = savedState;
    std::cout << "{\"case_id\":\"trade_lock_production_send\",\"contract_id\":\"PK46.02\",\"fixture_id\":\"PK01.02-final-00eb-trade-lock\",\"outcome\":\"PASS\",\"assertions\":\"send failure does not pend; successful action emits 2-byte frame and pends; duplicate is suppressed\"}" << std::endl;
}

void TradeAcceptDeclineProductionSendReplay()
{
    SetCase("trade_accept_decline_production_send", "PK45.03", "selected-01f4-legacy-00e5-trade-invite",
        "production packet loop -> Commerce::Receive -> Commerce::Action(tradeReply)");
    const ro::commerce::State savedState = ro::commerce::state;
    const int savedNoTrade = g_session.m_isNoTrade;
    g_session.m_isNoTrade = 0;
    CRagConnection* const connection = CRagConnection::instance();
    connection->Disconnect();
    ro::commerce::Reset();
    CGameMode mode;
    CGameModePacketRouter router;
    RegisterDefaultGameModePacketHandlers(router);
    TestConnection input;
    const auto dispatch = [&](const std::vector<u8>& bytes) {
        Require(input.QueueBytes(bytes) && ProcessGameModePacketLoop(mode, input, router, 1).packetsDispatched == 1,
            "trade invite or result did not reach the production router");
    };
    auto& trade = ro::commerce::state;
    std::vector<u8> legacy(26);
    legacy[0] = 0xe5;
    std::copy_n("Peer", 4, legacy.begin() + 2);
    auto selected = legacy;
    selected.resize(32);
    selected[0] = 0xf4;
    selected[1] = 1;
    selected[26] = 77;
    selected[30] = 92;
    auto missingId = selected;
    missingId[26] = 0;
    dispatch(missingId);
    Require(!trade.tradeIncoming && !trade.trade.visible, "zero inviter ID opened an extended trade invitation");
    Require(input.QueueBytes(std::vector<u8>(selected.begin(), selected.end() - 1))
            && ProcessGameModePacketLoop(mode, input, router, 1).packetsDispatched == 0 && !trade.tradeIncoming,
        "partial extended invite changed trade state");
    dispatch({selected.back()});
    Require(trade.tradeIncoming && trade.trade.visible && trade.partnerId == 77 && trade.partner == "Peer"
            && trade.status.find("Inviter base level 92.") != std::string::npos,
        "selected invite lost its partner identity or base-level prompt");
    ro::commerce::UpdateTradeContext(100, {{77, {"Peer", 1}}});
    ro::commerce::Command reply{};
    reply.action = "tradeReply";
    reply.amount = 1;
    Require(!ro::commerce::Action(reply) && ro::commerce::state.tradeIncoming
        && !ro::commerce::state.tradeWaiting,
        "failed trade-accept send changed invitation state");

    {
        LoopbackPeer peer(*connection);
        Require(ro::commerce::Action(reply) && !ro::commerce::state.tradeIncoming
            && ro::commerce::state.tradeWaiting,
            "successful trade acceptance did not enter pending state");
        Require(peer.ReceiveExact(3) == std::vector<u8>({0xe6, 0x00, 0x03}),
            "trade acceptance did not emit the selected three-byte 0x00E6 frame");
        dispatch({0xf5, 1, 3, 0, 0, 0, 0, 10, 0});
        dispatch({0xf5, 1, 3, 78, 0, 0, 0, 10, 0});
        dispatch({0xf5, 1, 4, 78, 0, 0, 0, 10, 0});
        dispatch({0xf5, 1, 0, 0, 0, 0, 0, 0, 0});
        Require(trade.tradeWaiting && !trade.tradeActive && trade.partnerId==77 && !trade.tradePartnerLevel,
            "an unowned result displaced the pending partner after acceptance was sent");
        dispatch({0xf5, 1, 0, 77, 0, 0, 0, 10, 0});
        Require(!trade.tradeWaiting && !trade.trade.visible && !trade.tradePartnerLevel
            && trade.status == "Trade failed: the other player is too far away.",
            "a matching distance failure did not retire the pending acceptance");
        dispatch(selected);
        Require(ro::commerce::Action(reply) && peer.ReceiveExact(3) == std::vector<u8>{0xe6, 0, 3},
            "a failed trade prevented acceptance of a new invitation");
        Require(input.QueueBytes({0xf5, 1, 3, 77, 0, 0, 0, 0x2c})
            && ProcessGameModePacketLoop(mode, input, router, 1).packetsDispatched == 0
            && trade.tradeWaiting && !trade.tradePartnerLevel,
            "partial acceptance changed the pending trade");
        dispatch({1});
        Require(trade.tradeActive && trade.trade.visible && trade.partner=="Peer" && trade.tradePartnerLevel == 300,
            "matching acceptance lost the partner's display name or full-width level");
        trade.remoteZeny=9;
        dispatch({0xf5, 1, 3, 77, 0, 0, 0, 10, 0});
        dispatch({0xf5, 1, 4, 77, 0, 0, 0, 10, 0});
        Require(trade.tradeActive && trade.remoteZeny==9 && trade.tradePartnerLevel == 300,
            "duplicate acceptance reset an active exchange");
        dispatch(selected);
        Require(trade.tradeActive && !trade.tradeIncoming && trade.remoteZeny == 9 && trade.tradePartnerLevel == 300,
            "stale invite replaced the active exchange");
        dispatch({0xee, 0});
        Require(!trade.trade.visible && !trade.tradePartnerLevel,
            "server cancellation retained the accepted partner level");
    }

    connection->Disconnect();
    ro::commerce::Reset();
    dispatch(legacy);
    Require(trade.tradeIncoming && trade.partner == "Peer" && trade.partnerId == 0,
        "legacy invite did not retain its name-only identity");
    ro::commerce::UpdateTradeContext(100, {{77, {"Peer", 1}}});
    Require(trade.tradeIncoming && trade.partnerId == 77, "legacy invite did not resolve the nearby inviter name");
    reply.amount = 0;
    {
        LoopbackPeer peer(*connection);
        Require(ro::commerce::Action(reply)
            && ro::commerce::state.tradeCancellation == ro::commerce::TradeCancellation::Decline,
            "successful trade decline did not wait for the server");
        Require(peer.ReceiveExact(3) == std::vector<u8>({0xe6, 0x00, 0x04}),
            "trade decline did not emit the selected three-byte 0x00E6 frame");
    }
    connection->Disconnect();
    ro::commerce::Reset();
    g_session.m_isNoTrade = 1;
    dispatch(selected);
    Require(!trade.tradeIncoming && !trade.trade.visible, "failed automatic decline exposed a blocked invite");
    {
        LoopbackPeer peer(*connection);
        dispatch(selected);
        Require(peer.ReceiveExact(3) == std::vector<u8>{0xe6, 0, 4}
                && !trade.tradeIncoming && !trade.trade.visible && !trade.tradeWaiting,
            "blocked selected invite did not send an immediate decline without showing the prompt");
    }
    connection->Disconnect();
    g_session.m_isNoTrade = savedNoTrade;
    ro::commerce::state = savedState;
    std::cout << "{\"case_id\":\"trade_accept_decline_production_send\",\"contract_id\":\"PK45.03\",\"fixture_id\":\"selected-01f4-legacy-00e5-trade-invite\",\"outcome\":\"PASS\"}\n";
}

void TradeCommitProductionSendReplay()
{
    SetCase("trade_commit_production_send", "PK46.02", "PK01.02-final-00ef-trade-commit",
        "Commerce::Action(commitTrade) -> production CRagConnection::SendPacket");
    const ro::commerce::State savedState = ro::commerce::state;
    ro::commerce::Reset();
    ro::commerce::state.tradeActive = true;
    ro::commerce::state.localLocked = true;
    ro::commerce::state.remoteLocked = false;
    const ro::commerce::Command commit{"commitTrade"};
    Require(!ro::commerce::Action(commit) && !ro::commerce::state.commitPending,
        "trade commit was sent before the remote side locked");

    ro::commerce::state.remoteLocked = true;
    CRagConnection* const connection = CRagConnection::instance();
    connection->Disconnect();
    Require(!ro::commerce::Action(commit) && !ro::commerce::state.commitPending,
        "failed trade-commit send entered pending state");

    {
        LoopbackPeer peer(*connection);
        CGameMode mode;
        CGameModePacketRouter router;
        RegisterDefaultGameModePacketHandlers(router);
        TestConnection input;
        const auto dispatch = [&](const std::vector<u8>& frame) {
            Require(input.QueueBytes(frame) && ProcessGameModePacketLoop(mode, input, router, 1).packetsDispatched == 1,
                "trade result fixture did not dispatch");
        };
        auto& trade = ro::commerce::state;
        ITEM_INFO localItem{};
        localItem.SetItemId(501);
        localItem.m_itemIndex = 4;
        localItem.m_num = 2;
        trade.localOffer.push_back({localItem, 2, 0});
        trade.localZeny = 19;
        const auto oldNoticeCount = g_windowMgr.GetChatEvents().size();
        dispatch({0xf0, 0, 0});
        Require(trade.tradeActive && g_windowMgr.GetChatEvents().size() == oldNoticeCount,
            "unowned completion closed the current trade or emitted a notice");
        const std::vector<u8> remote{0xe9, 0, 2, 0, 0, 0, 0xf5, 1, 1, 0, 3, 4, 0, 5, 0, 6, 0, 7, 0};
        auto zeroDelta = remote;
        zeroDelta[2] = 0;
        dispatch(zeroDelta);
        Require(trade.remoteOffer.empty(), "zero amount created a remote offer row");
        for(int i=0;i<11;++i)dispatch(remote);
        Require(trade.remoteOffer.size()==10 && trade.remoteOffer.front().amount==2
            && trade.remoteOffer.back().item.m_slot[3]==7, "remote offer did not retain ten separate ordered rows");
        auto zeny = remote;
        zeny[2] = 42;
        zeny[6] = zeny[7] = 0;
        dispatch(zeny);
        Require(trade.remoteZeny==42 && trade.remoteOffer.size()==10, "remote Zeny used an item slot");
        Require(ro::commerce::Action(commit) && ro::commerce::state.commitPending,
            "valid two-sided trade commit did not enter pending state");
        Require(peer.ReceiveExact(2) == std::vector<u8>({0xef, 0x00}),
            "trade commit did not emit the selected two-byte frame");
        Require(!ro::commerce::Action(commit) && ro::commerce::state.commitPending,
            "duplicate trade commit was not suppressed while pending");
        std::vector<u8> undoThenZeny{0xf1, 0};
        zeny[2] = 43;
        undoThenZeny.insert(undoThenZeny.end(), zeny.begin(), zeny.end());
        Require(input.QueueBytes(undoThenZeny)
            && ProcessGameModePacketLoop(mode, input, router, 2).packetsDispatched == 2
            && input.BufferedBytes() == 0, "inactive trade undo did not preserve stream framing");
        Require(trade.tradeActive && trade.commitPending && trade.localLocked && trade.remoteLocked
            && trade.localOffer.size() == 1 && trade.localOffer.front().amount == 2
            && trade.localZeny == 19 && trade.remoteOffer.size() == 10 && trade.remoteZeny == 43,
            "inactive trade undo changed the pending trade");
        dispatch({0xf0, 0, 2});
        Require(trade.commitPending && trade.tradeActive && g_windowMgr.GetChatEvents().size() == oldNoticeCount,
            "unknown result consumed the pending commit or emitted a notice");
        dispatch({0xf0, 0, 0});
        Require(!trade.commitPending && !trade.tradeActive && trade.remoteOffer.empty(),
            "successful result did not retire its trade");
        const auto& notices = g_windowMgr.GetChatEvents();
        Require(notices.size() == oldNoticeCount + 1 && notices.back().text == "Trade completed."
            && notices.back().color == 0x0000ffffu && notices.back().channel == 6
            && notices.back().source.route == ro::chat::NoticeRoute::Normal,
            "successful trade did not emit its normal transcript notice");
        dispatch({0xf0, 0, 0});
        Require(notices.size() == oldNoticeCount + 1, "duplicate completion emitted another notice");

        constexpr u16 reservedIndex = 97;
        Require(!g_session.GetInventoryItemByIndex(reservedIndex), "trade commit fixture slot is already in use");
        auto savedNormalItems = g_session.GetInventoryItems();
        savedNormalItems.remove_if([](const ITEM_INFO& item) {
            return ro::item_snapshot::IsEquipmentType(item.m_itemType);
        });
        ITEM_INFO stock{};
        stock.m_itemIndex = reservedIndex;
        stock.SetItemId(501);
        stock.m_isIdentified = 1;
        stock.m_num = 2;
        g_session.SetInventoryItem(stock);
        if (!g_session.GetSelectedCharacterInfo()) g_session.SetSelectedCharacterAppearance({});
        auto* character = g_session.GetMutableSelectedCharacterInfo();
        const int savedMoney = character->money;
        character->money = 1000;

        trade.tradeWaiting = true;
        trade.partnerId = 77;
        dispatch({0xf5,1,3,77,0,0,0,90,0});
        Require(trade.tradeActive && trade.trade.visible, "commit settlement fixture did not open a trade");
        ro::commerce::Command offer{};
        offer.action = "offerTrade";
        offer.index = reservedIndex;
        offer.amount = 2;
        Require(ro::commerce::Action(offer) && peer.ReceiveExact(8) == std::vector<u8>{0xe8,0,97,0,2,0,0,0},
            "trade commit did not send the whole-stack offer");
        dispatch({0xea,0,97,0,0});
        Require(trade.localOffer.size() == 1 && trade.localOffer.front().amount == 2
            && !g_session.GetInventoryItemByIndex(reservedIndex), "whole-stack offer stayed available after acknowledgement");
        dispatch({0xe8,2,26,0,97,0,0xf5,1,0,1,2,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0});
        Require(!g_session.GetInventoryItemByIndex(reservedIndex) && trade.localOffer.size() == 1,
            "inventory refresh republished a fully reserved stack");
        offer.action = "tradeZeny";
        offer.amount = 50;
        Require(ro::commerce::Action(offer) && peer.ReceiveExact(8) == std::vector<u8>{0xe8,0,0,0,50,0,0,0}
            && character->money == 1000, "staging the local Zeny offer changed the wallet");
        auto incomingOffer = remote;
        incomingOffer[2] = 1;
        std::fill(incomingOffer.begin() + 9, incomingOffer.end(), 0);
        dispatch(incomingOffer);
        Require(trade.remoteOffer.size() == 1 && trade.remoteOffer.front().amount == 1,
            "commit settlement fixture did not receive the remote item offer");
        Require(ro::commerce::Action({"lockTrade"}) && peer.ReceiveExact(2) == std::vector<u8>{0xeb,0},
            "trade commit did not send the local lock");
        dispatch({0xea,0,0,0,0});
        dispatch({0xec,0,0});
        dispatch({0xec,0,1});
        Require(ro::commerce::Action(commit) && peer.ReceiveExact(2) == std::vector<u8>{0xef,0},
            "trade commit did not send after both sides locked");

        // If the server removes the outgoing stack first, the incoming item can reuse its slot.
        std::vector<u8> settlement{0xd4,2,97,0,1,0,0xf5,1,1};
        settlement.resize(29);
        settlement.insert(settlement.end(), {0xb1,0,20,0,0xb6,3,0,0, 0xf0,0,0});
        peer.Send(settlement);
        WaitKernelPending(PacketStreamReplayAccess::Native(*connection), static_cast<int>(settlement.size()));
        const auto dispatchSettlement = [&](int bufferedBytes) {
            Require(ProcessGameModePacketLoop(mode, *connection, router, 1).packetsDispatched == 1
                && PacketStreamReplayAccess::BufferedBytes(*connection) == bufferedBytes,
                "trade settlement did not dispatch at the expected stream boundary");
        };
        const auto hasReceivedItem = [&] {
            const auto* item = g_session.GetInventoryItemByIndex(reservedIndex);
            return item && item->GetItemId() == 501 && item->m_num == 1;
        };
        dispatchSettlement(11);
        Require(trade.commitPending && hasReceivedItem() && character->money == 1000,
            "received item did not replace the reserved stack before wallet settlement");
        dispatchSettlement(3);
        Require(trade.commitPending && hasReceivedItem() && character->money == 950,
            "wallet settlement changed the received item or closed the trade");
        dispatchSettlement(0);
        Require(!trade.commitPending && !trade.tradeActive && !trade.trade.visible
            && trade.localOffer.empty() && trade.remoteOffer.empty() && hasReceivedItem() && character->money == 950,
            "terminal success did not preserve settled inventory and balance");
        g_session.ReplaceInventoryCategory(false, std::move(savedNormalItems));
        character->money = savedMoney;
    }

    connection->Disconnect();
    ro::commerce::state = savedState;
    std::cout << "{\"case_id\":\"trade_commit_production_send\",\"contract_id\":\"PK46.02\",\"fixture_id\":\"PK01.02-final-00ef-trade-commit\",\"outcome\":\"PASS\",\"assertions\":\"remote lock required; failed send does not pend; valid send emits 2-byte frame and duplicate suppressed\"}" << std::endl;
}

void TradeCancelProductionSendReplay()
{
    SetCase("trade_cancel_production_send", "PK46.02", "PK01.02-final-00ed-trade-cancel",
        "Commerce::Action(close trade) -> production CRagConnection::SendPacket");
    const ro::commerce::State savedState = ro::commerce::state;
    ro::commerce::Reset();
    ro::commerce::state.tradeWaiting = true;
    ro::commerce::state.partnerId = 77;
    ro::commerce::Command close{};
    close.action = "close";
    close.to = "trade";
    CRagConnection* const connection = CRagConnection::instance();
    connection->Disconnect();
    Require(!ro::commerce::Action(close) && ro::commerce::state.tradeWaiting,
        "failed trade-cancel send cleared the pending outgoing trade");

    {
        LoopbackPeer peer(*connection);
        Require(ro::commerce::Action(close) && !ro::commerce::state.trade.visible
            && ro::commerce::state.tradeCancellation == ro::commerce::TradeCancellation::Cancel,
            "successful trade cancellation did not enter the pending state");
        Require(peer.ReceiveExact(2) == std::vector<u8>({0xed, 0x00}),
            "outgoing trade cancellation did not emit the selected two-byte 0x00ED frame");
        Require(!ro::commerce::Action(close), "repeated cancel sent another request");
        CGameMode mode;
        CGameModePacketRouter router;
        RegisterDefaultGameModePacketHandlers(router);
        TestConnection input;
        Require(input.QueueBytes({0xf5, 1, 3, 77, 0, 0, 0, 0, 0}), "could not queue crossed acceptance");
        const auto acceptance = ProcessGameModePacketLoop(mode, input, router, 1);
        Require(acceptance.packetsDispatched == 1 && !input.BufferedBytes(), "crossed acceptance did not dispatch");
        Require(!ro::commerce::state.trade.visible
            && ro::commerce::state.tradeCancellation == ro::commerce::TradeCancellation::Cancel,
            "crossed acceptance reopened a canceled trade");
        const auto& notices = g_windowMgr.GetChatEvents();
        const auto oldNoticeCount = notices.size();
        Require(input.QueueBytes({0xee, 0}) && ProcessGameModePacketLoop(mode, input, router, 1).packetsDispatched == 1
            && !ro::commerce::state.tradeWaiting
            && ro::commerce::state.tradeCancellation == ro::commerce::TradeCancellation::None,
            "cancel acknowledgment did not release the pending trade");
        Require(notices.size() == oldNoticeCount + 1 && notices.back().text == "Trade canceled. No exchange was completed."
            && notices.back().color == 0x00ff0000u && notices.back().channel == 6
            && notices.back().source.route == ro::chat::NoticeRoute::Normal,
            "canceled trade did not emit its normal transcript notice");
        Require(input.QueueBytes({0xee, 0}) && ProcessGameModePacketLoop(mode, input, router, 1).packetsDispatched == 1
            && notices.size() == oldNoticeCount + 1, "duplicate cancel emitted another notice");

        // The local timer can request cancellation but cannot confirm the server outcome.
        constexpr u32 target = 0x78563412u;
        constexpr u32 start = 0xfffffff0u;
        const std::map<u32, ro::commerce::TradePeer> nearby{{target, {"Timeout peer", 1}}};
        ro::commerce::UpdateTradeContext(start, nearby);
        Require(ro::commerce::PlayerAction(CGameMode::PlayerContext_RequestDeal, target, "Timeout peer")
            && peer.ReceiveExact(6) == std::vector<u8>{0xe4, 0, 0x12, 0x34, 0x56, 0x78},
            "timeout fixture could not send a trade request");
        ro::commerce::UpdateTradeContext(start + 29999u, nearby);
        Require(ro::commerce::state.tradeWaiting && ro::commerce::state.trade.visible
            && SelectSocket(peer.peer.value, true, false, std::chrono::milliseconds(30)) == 0,
            "trade timeout fired before its deadline at clock rollover");
        ro::commerce::UpdateTradeContext(start + 30000u, nearby);
        Require(peer.ReceiveExact(2) == std::vector<u8>{0xed, 0}
            && ro::commerce::state.tradeCancellation == ro::commerce::TradeCancellation::Cancel
            && ro::commerce::state.tradeWaiting && !ro::commerce::state.trade.visible
            && ro::commerce::state.status == "Trade request expired. Canceling trade.",
            "trade timeout did not retain ownership while requesting cancellation");
        ro::commerce::UpdateTradeContext(start + 31000u, nearby);
        Require(!ro::commerce::PlayerAction(CGameMode::PlayerContext_RequestDeal, target, "Timeout peer")
            && SelectSocket(peer.peer.value, true, false, std::chrono::milliseconds(30)) == 0,
            "trade timeout repeated the cancel or allowed a replacement before confirmation");
        Require(input.QueueBytes({0xee, 0}) && ProcessGameModePacketLoop(mode, input, router, 1).packetsDispatched == 1
            && !ro::commerce::state.tradeWaiting
            && ro::commerce::state.tradeCancellation == ro::commerce::TradeCancellation::None,
            "server acknowledgment did not release the timed-out trade");

        auto& trade = ro::commerce::state;
        auto dispatchActive = [&](int bufferedBytes) {
            Require(ProcessGameModePacketLoop(mode, *connection, router, 1).packetsDispatched == 1
                && PacketStreamReplayAccess::BufferedBytes(*connection) == bufferedBytes,
                "active trade frame did not dispatch at the expected stream boundary");
        };
        const auto sendActive = [&](const std::vector<u8>& frames) {
            peer.Send(frames);
            WaitKernelPending(PacketStreamReplayAccess::Native(*connection), static_cast<int>(frames.size()));
        };
        Require(ro::commerce::PlayerAction(CGameMode::PlayerContext_RequestDeal, target, "Timeout peer")
            && peer.ReceiveExact(6) == std::vector<u8>{0xe4,0,0x12,0x34,0x56,0x78},
            "could not request the active trade refund fixture");
        sendActive({0xf5,1,3,0x12,0x34,0x56,0x78,90,0});
        dispatchActive(0);
        Require(trade.tradeActive && trade.trade.visible, "trade acceptance did not open the exchange");

        constexpr u16 refundIndex = 97;
        Require(!g_session.GetInventoryItemByIndex(refundIndex), "trade refund fixture slot is already in use");
        auto savedNormalItems = g_session.GetInventoryItems();
        savedNormalItems.remove_if([](const ITEM_INFO& item) {
            return ro::item_snapshot::IsEquipmentType(item.m_itemType);
        });
        ITEM_INFO stock{};
        stock.m_itemIndex = refundIndex;
        stock.SetItemId(501);
        stock.m_isIdentified = 1;
        stock.m_num = 5;
        g_session.SetInventoryItem(stock);
        if (!g_session.GetSelectedCharacterInfo()) g_session.SetSelectedCharacterAppearance({});
        auto* character = g_session.GetMutableSelectedCharacterInfo();
        const int savedMoney = character->money;
        character->money = 1000;
        ro::commerce::Command amount{};
        amount.action = "offerTrade";
        amount.index = refundIndex;
        amount.amount = 2;
        Require(ro::commerce::Action(amount) && peer.ReceiveExact(8) == std::vector<u8>{0xe8,0,97,0,2,0,0,0},
            "active trade did not send the item offer");
        sendActive({0xea,0,97,0,0});
        dispatchActive(0);
        const auto available = [&] {
            const auto* item = g_session.GetInventoryItemByIndex(refundIndex);
            return item && item->GetItemId() == 501 ? item->m_num : 0;
        };
        Require(trade.localOffer.size() == 1 && trade.localOffer.front().amount == 2 && available() == 3,
            "item acknowledgement did not reserve the offered units");
        // A selected inventory refresh still reports all five server-side units.
        sendActive({0xe8,2,26,0,97,0,0xf5,1,0,1,5,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0});
        dispatchActive(0);
        Require(available() == 3 && trade.localOffer.size() == 1 && trade.localOffer.front().amount == 2,
            "inventory refresh released an acknowledged trade reservation");

        constexpr u16 gemstoneIndex = 98;
        Require(!g_session.GetInventoryItemByIndex(gemstoneIndex), "reagent fixture slot is already in use");
        ITEM_INFO gemstones = stock;
        gemstones.m_itemIndex = gemstoneIndex;
        gemstones.SetItemId(717);
        gemstones.m_itemType = 3;
        gemstones.m_num = 2;
        g_session.SetInventoryItem(gemstones);
        amount.index = gemstoneIndex;
        Require(ro::commerce::Action(amount) && peer.ReceiveExact(8) == std::vector<u8>{0xe8,0,98,0,2,0,0,0},
            "could not offer the whole reagent stack");
        sendActive({0xea,0,98,0,0});
        dispatchActive(0);
        // A Safety Wall cast begun before accepting trade costs one Blue Gemstone.
        sendActive({0xaf,0,98,0,1,0});
        dispatchActive(0);
        Require(!g_session.GetInventoryItemByIndex(gemstoneIndex) && trade.localOffer.size() == 2
            && trade.localOffer.back().amount == 2, "reagent deletion changed the acknowledged offer");

        amount.action = "tradeZeny";
        amount.amount = 250;
        Require(ro::commerce::Action(amount) && peer.ReceiveExact(8) == std::vector<u8>{0xe8,0,0,0,250,0,0,0}
            && trade.localZeny == 250 && character->money == 1000,
            "the Zeny offer changed the authoritative wallet");
        Require(ro::commerce::Action(close) && peer.ReceiveExact(2) == std::vector<u8>{0xed,0}
            && trade.tradeActive && trade.tradeCancellation == ro::commerce::TradeCancellation::Cancel,
            "active cancellation did not retain its pending offer");

        std::vector<u8> refund{0xd4,2,97,0,2,0,0xf5,1,1};
        refund.resize(29);
        const std::vector<u8> reagentReturn{0xd4,2,98,0,2,0,0xcd,2,1,0,0,0,0,0,0,0,0,0,0,0,0,3,0,0,0,0,0,0,0};
        refund.insert(refund.end(), reagentReturn.begin(), reagentReturn.end());
        const std::vector<u8> wallet{0xb1,0,20,0,0x4c,4,0,0}; // Authoritative balance 1100.
        refund.insert(refund.end(), wallet.begin(), wallet.end());
        refund.insert(refund.end(), {0xee,0});
        sendActive(refund);
        dispatchActive(39);
        Require(available() == 5 && trade.tradeActive && trade.localOffer.size() == 2,
            "the refund did not restore inventory independently of the pending trade");
        dispatchActive(10);
        const auto reagentCount = [&] {
            const auto* item = g_session.GetInventoryItemByIndex(gemstoneIndex);
            return item && item->GetItemId() == 717 ? item->m_num : 0;
        };
        Require(reagentCount() == 1, "virtual return recreated the consumed Blue Gemstone");
        dispatchActive(2);
        Require(character->money == 1100 && trade.tradeActive && trade.localZeny == 250,
            "the authoritative wallet update changed the offer or added the virtual Zeny");
        dispatchActive(0);
        Require(!trade.tradeActive && !trade.trade.visible && !trade.localZeny && trade.localOffer.empty()
            && trade.tradeCancellation == ro::commerce::TradeCancellation::None
            && available() == 5 && reagentCount() == 1 && character->money == 1100,
            "terminal cancellation applied a second refund or retained the offer");
        sendActive({0xee,0});
        dispatchActive(0);
        Require(available() == 5 && reagentCount() == 1 && character->money == 1100,
            "duplicate terminal cancel changed a balance");
        g_session.ReplaceInventoryCategory(false, std::move(savedNormalItems));
        character->money = savedMoney;
    }
    connection->Disconnect();
    ro::commerce::state = savedState;
    std::cout << "{\"case_id\":\"trade_cancel_production_send\",\"contract_id\":\"PK46.02\",\"fixture_id\":\"PK01.02-final-00ed-trade-cancel\",\"outcome\":\"PASS\",\"assertions\":\"failed send retains outgoing trade; successful send emits two bytes and resets it\"}" << std::endl;
}

void TradeNegativePeerOfferReplay()
{
    SetCase("trade_negative_peer_offer", "PK37.03", "selected-00e9-negative-peer-count",
        "production packet loop -> remote offer state and 00ED send");
    using namespace ro::commerce;
    const State saved = state;
    auto* connection = CRagConnection::instance();
    connection->Disconnect();
    CGameMode mode;
    CGameModePacketRouter router;
    RegisterDefaultGameModePacketHandlers(router);
    TestConnection input;
    const auto dispatch = [&](const std::vector<u8>& frame) {
        Require(input.QueueBytes(frame) && ProcessGameModePacketLoop(mode,input,router,1).packetsDispatched == 1
            && !input.BufferedBytes(),"peer offer frame did not reach the production router");
    };
    auto seed = [&] {
        Reset();
        state.tradeWaiting = true;
        state.partnerId = 77;
        dispatch({0xe7,0,3});
        std::vector<u8> offer{0xe9,0,2,0,0,0,0xf5,1,1,0,0};
        offer.resize(19);
        dispatch(offer);
        offer[2] = 5;
        dispatch(offer);
    };
    const auto offersIntact = [&] {
        return state.remoteOffer.size() == 2 && state.remoteOffer[0].amount == 2
            && state.remoteOffer[1].amount == 5
            && state.remoteOffer[0].item.GetItemId() == 501 && state.remoteOffer[1].item.GetItemId() == 501;
    };
    std::vector<u8> negative{0xe9,0,0xfe,0xff,0xff,0xff,0xf5,1,1,0,0};
    negative.resize(19);
    {
        LoopbackPeer peer(*connection);
        seed();
        Require(state.trade.visible && offersIntact(),"positive peer offers did not retain their separate rows");
        std::vector<u8> zeroIncrement{0xe9,0,0,0,0,0,0xf5,1,1,0,0};
        zeroIncrement.resize(19);
        dispatch(zeroIncrement);
        Require(offersIntact() && state.tradeActive && state.tradeCancellation == TradeCancellation::None,
            "zero increment changed the accepted offer or started cancellation");
        dispatch(negative);
        Require(peer.ReceiveExact(2) == std::vector<u8>{0xed,0}
            && state.tradeCancellation == TradeCancellation::Cancel && !state.trade.visible && offersIntact(),
            "negative peer offer did not send exactly one selected cancel and preserve the rows");
        dispatch(negative);
        Require(SelectSocket(peer.peer.value,true,false,std::chrono::milliseconds(25)) == 0,
            "duplicate negative peer offer sent another cancel");
        dispatch({0xee,0});
        Require(state.tradeCancellation == TradeCancellation::None && !state.tradeActive && state.remoteOffer.empty(),
            "server cancellation did not clear the peer rows");
    }
    connection->Disconnect();
    seed();
    dispatch(negative);
    Require(state.tradeActive,"negative peer offer cleared the trade before confirmation");
    Require(state.tradeCancellation == TradeCancellation::CancelRequired && state.trade.visible && offersIntact(),
        "failed automatic cancel did not leave the blocked trade available for retry");
    {
        LoopbackPeer peer(*connection);
        state.localLocked = state.remoteLocked = true;
        Command confirm{};
        confirm.action = "commitTrade";
        Require(!Action(confirm),"negative peer offer allowed a final confirmation");
        Command close{};
        close.action = "close";
        close.to = "trade";
        Require(Action(close) && peer.ReceiveExact(2) == std::vector<u8>{0xed,0},
            "manual cancel could not retry the failed automatic request");
        dispatch({0xee,0});
        Require(!state.tradeActive && state.remoteOffer.empty(),"retried cancellation did not clear the trade");
    }
    connection->Disconnect();
    state = saved;
    std::cout << "{\"case_id\":\"trade_negative_peer_offer\",\"contract_id\":\"PK37.03\",\"outcome\":\"PASS\"}" << std::endl;
}

void TradeAddItemProductionSendReplay()
{
    SetCase("trade_add_item_production_send", "PK46.02", "PK01.02-final-00e8-trade-item",
        "Commerce::Action(offerTrade) -> production CRagConnection::SendPacket");
    const ro::commerce::State savedState = ro::commerce::state;
    constexpr unsigned int itemIndex = 97;
    Require(g_session.GetInventoryItemByIndex(itemIndex) == nullptr,
        "trade replay fixture item index is already present");
    ITEM_INFO item{};
    item.m_itemIndex = itemIndex;
    item.m_num = 5;
    item.SetItemId(501);
    g_session.SetInventoryItem(item);
    ro::commerce::Reset();
    ro::commerce::state.tradeActive = true;
    ro::commerce::Command offer{};
    offer.action = "offerTrade";
    offer.index = itemIndex;
    offer.amount = 2;
    CRagConnection* const connection = CRagConnection::instance();
    connection->Disconnect();
    Require(!ro::commerce::Action(offer) && !ro::commerce::state.tradeAddPending,
        "failed trade-item send entered pending state");

    {
        LoopbackPeer peer(*connection);
        Require(ro::commerce::Action(offer) && ro::commerce::state.tradeAddPending
            && ro::commerce::state.pendingTrade.item.m_itemIndex == itemIndex
            && ro::commerce::state.pendingTrade.amount == 2,
            "successful trade-item offer did not retain the pending item and amount");
        const std::vector<u8> expected{0xe8, 0x00, 97, 0, 0x02, 0x00, 0x00, 0x00};
        Require(peer.ReceiveExact(expected.size()) == expected,
            "trade-item offer did not emit the selected eight-byte frame");
        Require(!ro::commerce::Action(offer) && ro::commerce::state.tradeAddPending,
            "duplicate trade-item offer was not suppressed while awaiting acknowledgement");

        CGameMode mode;
        CGameModePacketRouter router;
        RegisterDefaultGameModePacketHandlers(router);
        TestConnection input;
        const auto dispatch = [&](const std::vector<u8>& frame) {
            Require(input.QueueBytes(frame) && ProcessGameModePacketLoop(mode, input, router, 1).packetsDispatched == 1,
                "trade offer reply did not dispatch");
        };
        dispatch({0xea, 0, 0, 0, 0});
        dispatch({0xea, 0, 97, 0, 9});
        dispatch({0xec, 0, 2});
        Require(ro::commerce::state.tradeAddPending && ro::commerce::state.localOffer.empty()
            && !ro::commerce::state.remoteLocked && g_session.GetInventoryItemByIndex(itemIndex)->m_num == 5,
            "unrelated trade reply changed the pending offer, lock or inventory");
        const auto& notices = g_windowMgr.GetChatEvents();
        const auto beforeRefusal = notices.size();
        dispatch({0xea, 0, 97, 0, 1});
        Require(!ro::commerce::state.tradeAddPending && ro::commerce::state.localOffer.empty()
            && g_session.GetInventoryItemByIndex(itemIndex)->m_num == 5 && notices.size() == beforeRefusal + 1
            && notices.back().color == 0x00ff0000u && notices.back().source.route == ro::chat::NoticeRoute::Normal,
            "matching refusal did not preserve inventory and report the capacity failure");
        Require(ro::commerce::Action(offer) && peer.ReceiveExact(expected.size()) == expected,
            "refused offer could not be sent again");
        dispatch({0xea, 0, 97, 0, 0});
        auto& trade = ro::commerce::state;
        Require(!trade.tradeAddPending && trade.localOffer.size() == 1 && trade.localOffer.front().amount == 2
            && g_session.GetInventoryItemByIndex(itemIndex)->m_num == 3,
            "accepted offer did not move the staged quantity out of inventory");
        trade.localOffer.resize(10);
        Require(ro::commerce::Action(offer) && peer.ReceiveExact(expected.size()) == expected,
            "existing stack could not be increased with ten occupied slots");
        dispatch({0xea, 0, 97, 0, 0});
        Require(trade.localOffer.size() == 10 && trade.localOffer.front().amount == 4
            && g_session.GetInventoryItemByIndex(itemIndex)->m_num == 1,
            "repeated acceptance did not merge and remove the additional quantity");
        Require(!ro::commerce::Action(offer), "offer exceeded the remaining inventory quantity");
        // Selected cancellation returns the virtual offer through an item add before 00EE.
        std::vector<u8> returned(29, 0);
        returned[0]=0xd4;returned[1]=2;returned[2]=97;returned[4]=4;
        returned[6]=0xf5;returned[7]=1;returned[8]=1;
        dispatch(returned);
        dispatch({0xee, 0});
        Require(!trade.tradeActive && trade.localOffer.empty()
            && g_session.GetInventoryItemByIndex(itemIndex)->m_num == 5,
            "server cancellation return did not restore exactly the staged inventory");

        trade.tradeWaiting = true;
        trade.partnerId = 77;
        dispatch({0xf5, 1, 3, 77, 0, 0, 0, 10, 0});
        Require(ro::commerce::Action(offer) && peer.ReceiveExact(expected.size()) == expected,
            "new trade could not offer the returned items");
        dispatch({0xea, 0, 97, 0, 0});
        Require(ro::commerce::Action(ro::commerce::Command{"lockTrade"})
            && peer.ReceiveExact(2) == std::vector<u8>({0xeb, 0}), "trade lock request did not dispatch");
        dispatch({0xea, 0, 0, 0, 0});
        dispatch({0xec, 0, 1});
        Require(trade.remoteLocked && !trade.localLocked, "remote lock was applied to the wrong side");
        dispatch({0xec, 0, 0});
        Require(ro::commerce::Action(ro::commerce::Command{"commitTrade"})
            && peer.ReceiveExact(2) == std::vector<u8>({0xef, 0}), "trade commit request did not dispatch");
        dispatch({0xf0, 0, 0});
        Require(!trade.tradeActive && trade.localOffer.empty()
            && g_session.GetInventoryItemByIndex(itemIndex)->m_num == 3,
            "successful commit counted the inventory debit more than once or retained the staged quantity");

        item.SetItemId(717);
        item.m_itemType = 3;
        for (const auto& [stock, requested, consumed] : std::array{
                std::array<u8, 3>{5, 3, 1}, // The selected server accepts two of the three requested units.
                std::array<u8, 3>{3, 1, 1}, // The existing reservation covers the whole remaining stack.
                std::array<u8, 3>{3, 1, 2}, // The server reduces the old reservation to the remaining stock.
            }) {
            item.m_num = stock;
            g_session.SetInventoryItem(item);
            trade.tradeWaiting = true;
            trade.partnerId = 77;
            dispatch({0xf5,1,3,77,0,0,0,10,0});
            offer.amount = 2;
            Require(ro::commerce::Action(offer) && peer.ReceiveExact(8) == expected,
                "clamped offer fixture could not reserve the initial stack");
            dispatch({0xea,0,97,0,0});
            offer.amount = requested;
            Require(ro::commerce::Action(offer)
                && peer.ReceiveExact(8) == std::vector<u8>{0xe8,0,97,0,requested,0,0,0},
                "clamped offer fixture did not send the increment");
            dispatch({0xaf,0,97,0,consumed,0});
            dispatch({0xea,0,97,0,0});
            const auto remaining = static_cast<u8>(stock - consumed);
            Require(!trade.tradeAddPending && trade.localOffer.size() == 1
                && trade.localOffer.front().amount == remaining
                && !g_session.GetInventoryItemByIndex(itemIndex),
                "accepted clamped offer did not reserve exactly the remaining stack");
            returned[4] = remaining;
            returned[6] = 0xcd;
            returned[7] = 2;
            returned[21] = 3;
            dispatch(returned);
            dispatch({0xee,0});
            const auto* restored = g_session.GetInventoryItemByIndex(itemIndex);
            Require(!trade.tradeActive && trade.localOffer.empty()
                && restored && restored->GetItemId() == 717 && restored->m_num == remaining,
                "clamped offer cancellation did not restore exactly the remaining stack");
        }
    }

    connection->Disconnect();
    ro::commerce::state = savedState;
    g_session.RemoveInventoryItem(itemIndex, item.m_num);
    std::cout << "{\"case_id\":\"trade_add_item_production_send\",\"contract_id\":\"PK46.02\",\"fixture_id\":\"PK01.02-final-00e8-trade-item\",\"outcome\":\"PASS\",\"assertions\":\"failed send does not pend; valid offer emits eight bytes and records item; duplicate while pending suppressed\"}" << std::endl;
}

void WarpSkillSelectionProductionSendReplay(bool legacy = false)
{
    const char* fixture = legacy ? "legacy-011b-use-skill-map" : "PK01.02-final-011b-use-skill-map";
    SetCase("warp_skill_selection_production_send", "PK46.02", fixture,
        "CGameMode::SendWarpMapSelection -> production SendUseSkillMapPacket");
    CGameMode mode;
    mode.m_warpSkillId = 0x1234;
    mode.m_warpMapDestinations = {"prontera", "payon"};
    CRagConnection* const connection = CRagConnection::instance();
    connection->Disconnect();
    Require(!mode.SendWarpMapSelection("prontera") && mode.m_warpSkillId == 0x1234
        && mode.m_warpMapDestinations.size() == 2,
        "failed warp-map send cleared the pending skill selection");
    Require(!mode.SendWarpMapSelection("geffen") && mode.m_warpSkillId == 0x1234,
        "warp-map sender accepted a destination outside the selected list");

    {
        LoopbackPeer peer(*connection);
        Require(!mode.SendWarpMapSelection("geffen") && mode.m_warpSkillId == 0x1234
            && SelectSocket(peer.peer.value, true, false, std::chrono::milliseconds(25)) == 0,
            "unlisted destination emitted a request or cleared the pending selection");
        Require(mode.SendWarpMapSelection("prontera") && mode.m_warpSkillId == 0
            && mode.m_warpMapDestinations.empty(),
            "successful warp-map send did not clear the pending skill selection");
        std::vector<u8> expected(20, 0);
        expected[0] = 0x1b;
        expected[1] = 0x01;
        expected[2] = 0x34;
        expected[3] = 0x12;
        std::copy_n("prontera", 8, expected.begin() + 4);
        Require(peer.ReceiveExact(expected.size()) == expected,
            "warp-skill selection did not emit the selected 20-byte frame");
    }
    connection->Disconnect();
    std::cout << "{\"case_id\":\"warp_skill_selection_production_send\",\"contract_id\":\"PK46.02\",\"fixture_id\":\"" << fixture << "\",\"outcome\":\"PASS\",\"assertions\":\"failed send and invalid destination preserve pending selection; valid 20-byte send clears it\"}" << std::endl;
}

void CloseVendingProductionSendReplay()
{
    SetCase("close_vending_production_send", "PK46.02", "PK01.02-final-012e-close-vending",
        "Commerce::Action(close vending) -> production CRagConnection::SendPacket");
    const ro::commerce::State savedState = ro::commerce::state;
    const u32 savedAid = g_session.m_aid;
    g_session.m_aid = 77;
    ro::commerce::Reset();
    ro::commerce::state.vendingActive = true;
    ro::commerce::state.vendingPending = true;
    ro::commerce::state.draft.emplace_back();
    ro::commerce::Command close{};
    close.action = "close";
    close.to = "vending";
    CRagConnection* const connection = CRagConnection::instance();
    connection->Disconnect();
    Require(!ro::commerce::Action(close) && ro::commerce::state.vendingActive
        && ro::commerce::state.vendingPending && ro::commerce::state.draft.size() == 1,
        "failed vending-close send mutated the active shop state");

    {
        LoopbackPeer peer(*connection);
        Require(ro::commerce::Action(close) && !ro::commerce::state.vendingActive
            && !ro::commerce::state.vendingPending && ro::commerce::state.draft.empty(),
            "successful vending close did not reset the local shop state");
        Require(peer.ReceiveExact(2) == std::vector<u8>({0x2e, 0x01}),
            "vending close did not emit the selected two-byte 0x012E frame");

        CGameMode mode;
        CGameModePacketRouter router;
        RegisterDefaultGameModePacketHandlers(router);
        TestConnection input;
        const auto dispatch = [&](const std::vector<u8>& frame) {
            Require(input.QueueBytes(frame) && ProcessGameModePacketLoop(mode,input,router,1).packetsDispatched==1,
                "vending lifecycle packet did not dispatch");
        };
        dispatch({0x2d, 1, 4, 0});
        auto& shop = ro::commerce::state;
        ITEM_INFO item{};
        item.m_itemIndex = 2;
        item.m_num = 3;
        shop.cartItems.emplace(item.m_itemIndex, item);
        ro::commerce::Command offer{};
        offer.index = item.m_itemIndex;
        offer.amount = 3;
        offer.price = 300;
        const auto stageOffer = [&] {
            offer.action = "offerVend";
            Require(ro::commerce::Action(offer), "vending setup rejected a cart item");
            offer.action = "editVend";
            Require(ro::commerce::Action(offer), "vending setup rejected a valid quantity and price");
        };
        stageOffer();
        ro::commerce::Command open{};
        open.action = "openVend";
        open.text = std::string("Shop\0Other", 10);
        Require(!ro::commerce::Action(open) && !shop.vendingPending,
            "vending accepted a title that the server would truncate");
        open.text = "Shop";
        Require(ro::commerce::Action(open) && shop.vendingPending && !shop.vendingActive,
            "vending open did not await server confirmation");
        std::vector<u8> openFrame{0xb2, 0x01, 93, 0, 'S', 'h', 'o', 'p'};
        openFrame.resize(84);
        openFrame.insert(openFrame.end(), {1, 2, 0, 3, 0, 0x2c, 0x01, 0, 0});
        Require(peer.ReceiveExact(openFrame.size()) == openFrame,
            "vending open did not send the selected title, flag, and eight-byte offer");
        Require(!ro::commerce::Action(open), "vending accepted another open while awaiting confirmation");
        Require(ro::commerce::Action(close) && !shop.vendingPending && !shop.vending.visible,
            "closing a pending open left the setup visible");
        std::vector<u8> cancelFrames(87);
        cancelFrames[0]=0x2e; cancelFrames[1]=1;
        cancelFrames[2]=0xb2; cancelFrames[3]=1; cancelFrames[4]=85;
        Require(peer.ReceiveExact(cancelFrames.size())==cancelFrames,
            "pending open did not send ordered close and setup cancellation");

        const std::vector<u8> listing{0x36,1,30,0,77,0,0,0,
            1,0,0,0,2,0,1,0,3,0xf5,1,1,0,0,0,0,0,0,0,0,0,0};
        dispatch(listing);
        Require(!shop.vendingActive && !shop.vending.visible, "late vending list reopened a canceled shop");
        dispatch({0x2d,1,4,0});
        auto otherOwner = listing;
        otherOwner[4] = 78;
        dispatch(otherOwner);
        Require(!shop.vendingActive && shop.draft.empty(),
            "another actor's owner list activated the local shop");
        stageOffer();
        Require(ro::commerce::Action(open) && peer.ReceiveExact(openFrame.size()) == openFrame,
            "second vending setup did not send the selected open request");
        dispatch({0x10, 1, 40, 0, 0, 0, 0, 0, 0, 0});
        dispatch({0x10, 1, 41, 0, 0, 0, 0, 0, 1, 0});
        dispatch({0x10, 1, 41, 0, 0, 0, 0, 0, 0, 4});
        Require(shop.vendingPending && shop.vending.visible && shop.draft.size() == 1,
            "a different skill, success, or cooldown retired the pending shop open");
        const auto chatBeforeRejection = g_windowMgr.GetChatEvents().size();
        dispatch({0x10, 1, 41, 0, 0, 0, 0, 0, 0, 0});
        Require(!shop.vendingPending && !shop.vendingActive && !shop.vending.visible && shop.draft.empty(),
            "selected vending failure did not retire the pending setup");
        Require(shop.cartItems.at(2).m_num == 3, "selected vending failure changed cart stock");
        const auto& rejectionNotices = g_windowMgr.GetChatEvents();
        const std::string_view rejection = "The server rejected the shop. Use Vending again to reopen setup.";
        Require(shop.status == rejection
                && rejectionNotices.size() > chatBeforeRejection
                && rejectionNotices[chatBeforeRejection].text == rejection,
            "selected vending failure did not explain how to reopen setup");
        Require(!ro::commerce::Action(open), "selected vending failure allowed another open without setup");
        dispatch(listing);
        Require(!shop.vendingActive && !shop.vending.visible, "late owner list reopened the rejected shop");
        dispatch({0x2d, 1, 4, 0});
        stageOffer();
        Require(ro::commerce::Action(open) && peer.ReceiveExact(openFrame.size()) == openFrame,
            "fresh vending setup after failure did not permit a new request");
        dispatch(listing);
        dispatch({0x38,1,1});
        Require(shop.vendingActive && shop.vending.visible, "legacy ack changed the newly active shop");
        ro::commerce::CloseTransactions(true);
        dispatch(listing);
        Require(shop.vendingActive && shop.vending.visible && shop.draft.size()==1,
            "the refresh for a server-active shop required a new local open");
    }
    connection->Disconnect();
    ro::commerce::state = savedState;
    g_session.m_aid = savedAid;
    std::cout << "{\"case_id\":\"close_vending_production_send\",\"contract_id\":\"PK46.02\",\"fixture_id\":\"PK01.02-final-012e-close-vending\",\"outcome\":\"PASS\",\"assertions\":\"failed send preserves active shop; successful close emits two-byte request and clears local state\"}" << std::endl;
}

void VendingPurchaseProductionSendReplay()
{
    SetCase("vending_purchase_production_send", "PK46.02", "PK01.02-final-0134-vending-buy",
        "Commerce::Action(buy) -> production CRagConnection::SendPacket");
    const ro::commerce::State savedState = ro::commerce::state;
    const u32 savedAid = g_session.m_aid;
    g_session.m_aid = 0x11223346;
    ro::commerce::Reset();
    CGameMode mode;
    CGameModePacketRouter router;
    RegisterDefaultGameModePacketHandlers(router);
    TestConnection input;
    const std::vector<u8> listing{0x33,1,30,0,0x44,0x33,0x22,0x11,
        0,0,0,0,7,0,101,0,3,0xf5,1,1,0,0,0,0,0,0,0,0,0,0};
    const auto dispatch = [&](const std::vector<u8>& frame) {
        Require(input.QueueBytes(frame) && ProcessGameModePacketLoop(mode,input,router,1).packetsDispatched==1
            && !input.BufferedBytes(), "vending snapshot did not dispatch");
    };
    constexpr u32 seller = 0x11223344;
    constexpr u32 replacementSeller = 0x11223355;
    ro::commerce::state.requestedSellerId = seller;
    dispatch(listing);
    auto duplicate = listing;
    duplicate.insert(duplicate.end(),listing.begin()+8,listing.end());
    duplicate[2] = static_cast<u8>(duplicate.size());
    ro::commerce::state.requestedSellerId = seller;
    dispatch(duplicate);
    auto outOfRange = listing;
    outOfRange[14] = 102;
    dispatch(outOfRange);
    Require(ro::commerce::state.sellerId==0x11223344 && ro::commerce::state.shopItems.size()==1
        && ro::commerce::state.shopItems.front().price==0, "invalid vending snapshot replaced the valid quote");
    auto paidListing = listing;
    paidListing[8] = 25;
    ro::commerce::state.requestedSellerId = seller;
    dispatch(paidListing);
    Require(ro::commerce::state.shopItems.size() == 1 && ro::commerce::state.shopItems.front().price == 25,
        "silent vending fixture did not receive its paid quote");
    ro::commerce::Command buy{};
    buy.action = "buy";
    buy.shopQuoteId = ro::commerce::state.shopQuoteId;
    buy.index = 101;
    buy.amount = 2;
    CRagConnection* const connection = CRagConnection::instance();
    connection->Disconnect();
    Require(!ro::commerce::Action(buy), "vending purchase succeeded without an open connection");
    Require(!ro::commerce::state.shopItems.empty()
        && ro::commerce::state.shopItems.front().amount == 7,
        "failed vending purchase changed the local shop stock");
    buy.amount = 8;
    Require(!ro::commerce::Action(buy), "vending purchase exceeded listed stock");
    buy.amount = 2;

    {
        LoopbackPeer peer(*connection);
        const auto inventoryBefore = g_session.GetInventoryItems();
        if (!g_session.GetSelectedCharacterInfo()) g_session.SetSelectedCharacterAppearance({});
        auto* character = g_session.GetMutableSelectedCharacterInfo();
        const int savedMoney = character->money;
        constexpr int moneyBefore = 1000;
        character->money = moneyBefore;
        const auto silentNoticeCount = g_windowMgr.GetChatEvents().size();
        const auto statusBefore = ro::commerce::state.status;
        Require(ro::commerce::Action(buy), "valid vending purchase was rejected by the production action");
        const std::vector<u8> expected{
            0x34, 0x01, 0x0c, 0x00, 0x44, 0x33, 0x22, 0x11,
            0x02, 0x00, 101, 0x00
        };
        Require(peer.ReceiveExact(expected.size()) == expected,
            "vending purchase did not emit the selected 12-byte transaction frame");
        Require(!ro::commerce::state.shop.visible && ro::commerce::state.shopItems.empty()
            && !ro::commerce::Action(buy), "vending purchase left the submitted quote reusable");
        auto replacement = listing;
        replacement[4] = 0x55;
        auto& shop = ro::commerce::state;
        std::vector<u8> board(86);
        board[0]=0x31;board[1]=1;
        std::copy(listing.begin()+4,listing.begin()+8,board.begin()+2);
        board[6]='A';
        dispatch(board);
        // The selected server can refuse a purchase for lack of slots without replying.
        const auto& currentInventory = g_session.GetInventoryItems();
        Require(std::equal(inventoryBefore.begin(), inventoryBefore.end(), currentInventory.begin(), currentInventory.end(),
                [](const ITEM_INFO& before, const ITEM_INFO& after) {
                    return before.m_itemIndex == after.m_itemIndex && before.GetItemId() == after.GetItemId()
                        && before.m_num == after.m_num;
                })
            && character->money == moneyBefore && g_windowMgr.GetChatEvents().size() == silentNoticeCount
            && shop.status == statusBefore, "unanswered vending submission changed inventory, balance or transaction notice");
        character->money = savedMoney;
        Require(ro::commerce::PlayerAction(8,seller,"First vendor")
            && peer.ReceiveExact(6)==std::vector<u8>({0x30,1,0x44,0x33,0x22,0x11}),
            "silent vending refusal prevented a same-seller browse");
        dispatch(paidListing);
        Require(shop.shop.visible && shop.sellerId == seller && shop.shopQuoteId != buy.shopQuoteId
            && shop.shopItems.size() == 1 && shop.shopItems.front().amount == 7 && shop.shopItems.front().price == 25,
            "same-seller browse did not restore the server's unchanged stock");
        board[2]=0x55;
        board[6]='B';
        dispatch(board);
        Require(ro::commerce::PlayerAction(8,seller,"First vendor")
            && peer.ReceiveExact(6)==std::vector<u8>({0x30,1,0x44,0x33,0x22,0x11}), "first board request did not send");
        Require(!ro::commerce::PlayerAction(8,seller,"First vendor"),
            "duplicate board request sent while its reply was pending");
        Require(ro::commerce::PlayerAction(8,replacementSeller,"Second vendor")
            && peer.ReceiveExact(6)==std::vector<u8>({0x30,1,0x55,0x33,0x22,0x11}), "second board request did not send");
        Require(!ro::commerce::PlayerAction(8,seller,"First vendor"),
            "switching sellers made the first seller's outstanding reply ambiguous");
        dispatch(duplicate);
        Require(!ro::commerce::PlayerAction(8,seller,"First vendor"),
            "malformed stock cleared the first seller's outstanding browse");
        dispatch(listing);
        Require(!shop.shop.visible && shop.requestedSellerId==replacementSeller, "older listing displaced the latest board request");
        dispatch(replacement);
        const auto savedChat = g_windowMgr.GetChatEvents();
        g_windowMgr.ClearChatEvents();
        std::optional<ITEM_INFO> previousInventoryRow;
        if(const auto* existing = g_session.GetInventoryItemByIndex(101)) previousInventoryRow = *existing;
        ITEM_INFO localRow{};
        localRow.m_itemIndex=101;
        localRow.SetItemId(502);
        localRow.m_num=9;
        g_session.SetInventoryItem(localRow);
        const u32 quoteBeforeFailure = shop.shopQuoteId;
        struct FailureResult {
            u8 code;
            u8 index;
            u8 count;
            const char* message;
        };
        const FailureResult selectedFailures[] = {
            {1,101,2,"Purchase failed: not enough Zeny."},
            {2,101,2,"Purchase failed: the items are too heavy."},
            {4,101,1,"Purchase failed: the shop has insufficient stock."},
            {6,2,0,"Purchase failed: the shop listing is no longer available."}
        };
        for(const auto& failure : selectedFailures){
            const size_t before = g_windowMgr.GetChatEvents().size();
            dispatch({0x35,1,failure.index,0,failure.count,0,failure.code});
            const auto& notices = g_windowMgr.GetChatEvents();
            Require(notices.size()==before+1 && notices.back().text==failure.message
                && notices.back().channel==6 && notices.back().color==0x00FF6464u
                && notices.back().source.route==ro::chat::NoticeRoute::Normal
                && notices.back().source.type==ro::chat::NoticeType::None,
                "selected vending failure notice mismatch");
            const auto* inventoryRow = g_session.GetInventoryItemByIndex(101);
            Require(inventoryRow && inventoryRow->GetItemId()==502 && inventoryRow->m_num==9
                && shop.shopQuoteId==quoteBeforeFailure && shop.sellerId==replacementSeller
                && shop.shop.visible && shop.shopItems.size()==1 && shop.shopItems.front().amount==7,
                "vending failure changed a replacement quote or an unrelated inventory row");
        }
        const auto noticeCount = g_windowMgr.GetChatEvents().size();
        for(const u8 result : {u8{0},u8{3},u8{255}})
            dispatch({0x35,1,101,0,2,0,result});
        Require(g_windowMgr.GetChatEvents().size()==noticeCount,
            "success or unknown vending result invented a failure notice");
        if(previousInventoryRow) g_session.SetInventoryItem(*previousInventoryRow);
        else if(const auto* row = g_session.GetInventoryItemByIndex(101))
            g_session.RemoveInventoryItem(101,row->m_num);
        g_windowMgr.ClearChatEvents();
        for(const auto& event : savedChat)
            g_windowMgr.PushChatEvent(event.text.c_str(),event.color,event.channel,event.tick);
        Require(ro::commerce::state.shop.visible && ro::commerce::state.sellerId==0x11223355
            && ro::commerce::state.shopItems.front().amount==7, "buyer result changed a replacement quote");
        Require(!ro::commerce::Action(buy), "old buyer action targeted a different seller at the same slot");
        buy.shopQuoteId = shop.shopQuoteId;
        Require(ro::commerce::PlayerAction(8,replacementSeller,"Second vendor")
            && peer.ReceiveExact(6)==std::vector<u8>({0x30,1,0x55,0x33,0x22,0x11}),
            "second browse of the same seller did not send");
        dispatch(replacement);
        Require(shop.shop.visible && !ro::commerce::Action(buy)
            && SelectSocket(peer.peer.value, true, false, std::chrono::milliseconds(25)) == 0,
            "old buyer action sent from a refreshed quote with the same seller and slot");
        dispatch({0x32,1,0x55,0x33,0x22,0x11});
        dispatch(replacement);
        Require(!shop.shop.visible && shop.shopItems.empty() && !ro::commerce::Action(buy),
            "removed board retained a purchasable quote or accepted a late listing");
        const std::vector<u8> firstBrowse{0x30,1,0x44,0x33,0x22,0x11};
        Require(ro::commerce::PlayerAction(8,seller,"First vendor")
            && peer.ReceiveExact(6)==firstBrowse, "late first reply did not release its own browse");
        dispatch({0x32,1,0x44,0x33,0x22,0x11});
        board[2]=0x44;
        dispatch(board);
        Require(!ro::commerce::PlayerAction(8,seller,"First vendor"),
            "same seller's reappearing board made its old reply ambiguous");
        dispatch(listing);
        Require(!shop.shop.visible, "late reply from a removed board opened a quote");
        Require(ro::commerce::PlayerAction(8,seller,"First vendor")
            && peer.ReceiveExact(6)==firstBrowse, "reopened board could not be browsed after removal");
        dispatch(listing);
        Require(shop.shop.visible && shop.sellerId==seller, "reopened board did not accept fresh stock");

        const std::vector<u8> secondBrowse{0x30,1,0x55,0x33,0x22,0x11};
        board[2]=0x55;
        dispatch(board);
        const auto chatBeforeBrowse = g_windowMgr.GetChatEvents();
        const auto receiveTimeRequest = [&] {
            const auto opcode = ro::net::GetActiveMapGameplaySendProfile().tickSend;
            const auto bytes = peer.ReceiveExact(ro::net::IsLegacyMapGameplaySendProfile() ? 6 : 8);
            Require(bytes[0] == u8(opcode) && bytes[1] == u8(opcode >> 8), "vending browse sent the wrong time request");
        };
        const std::vector<u8> timeReply{0x7f,0,1,0,0,0};
        Require(mode.SendTimeSyncRequest(true), "could not send an earlier unrelated time request");
        receiveTimeRequest();
        Require(ro::commerce::PlayerAction(8,seller,"First vendor")
            && peer.ReceiveExact(6)==firstBrowse, "silent browse did not send");
        Require(mode.SendTimeSyncRequest(false), "first pending browse did not send ordered time request");
        receiveTimeRequest();
        Require(ro::commerce::PlayerAction(8,replacementSeller,"Second vendor")
            && peer.ReceiveExact(6)==secondBrowse, "alternate browse did not send");
        Require(mode.SendTimeSyncRequest(false), "second pending browse did not send ordered time request");
        receiveTimeRequest();
        dispatch(timeReply);
        Require(!ro::commerce::PlayerAction(8,seller,"First vendor")
            && !ro::commerce::PlayerAction(8,replacementSeller,"Second vendor")
            && SelectSocket(peer.peer.value, true, false, std::chrono::milliseconds(25)) == 0,
            "earlier time reply released one of the pending sellers");
        dispatch(timeReply);
        Require(shop.pendingShopBrowses.count(seller)==0 && shop.requestedSellerId==replacementSeller
            && !ro::commerce::PlayerAction(8,replacementSeller,"Second vendor")
            && g_windowMgr.GetChatEvents().size() == chatBeforeBrowse.size(),
            "first seller's time reply released or reported the more recent browse");
        dispatch(timeReply);
        Require(!shop.requestedSellerId && shop.pendingShopBrowses.empty() && !shop.shop.visible
            && g_windowMgr.GetChatEvents().size() == chatBeforeBrowse.size() + 1
            && g_windowMgr.GetChatEvents().back().text == "The seller's shop did not respond. Select the shop again.",
            "second seller's silent refusal did not release its browse");
        Require(ro::commerce::PlayerAction(8,seller,"First vendor")
            && peer.ReceiveExact(6)==firstBrowse, "silent seller could not be retried immediately after its time reply");
        Require(mode.SendTimeSyncRequest(false), "retried browse did not send ordered time request");
        receiveTimeRequest();
        dispatch(replacement);
        Require(!shop.shop.visible && shop.requestedSellerId==seller,
            "delayed alternate stock displaced the retried seller");
        dispatch(paidListing);
        dispatch(timeReply);
        Require(shop.shop.visible && shop.sellerId==seller && shop.shopItems.front().price==25
            && g_windowMgr.GetChatEvents().size() == chatBeforeBrowse.size() + 1,
            "retried seller's accepted stock did not survive its time reply");
        const u32 retryQuote = shop.shopQuoteId;
        dispatch(listing);
        Require(shop.shopQuoteId==retryQuote && shop.shopItems.front().price==25,
            "a second reply for the retried seller replaced its accepted quote");
        g_windowMgr.ClearChatEvents();
        for (const auto& event : chatBeforeBrowse)
            g_windowMgr.PushChatEvent(event.text.c_str(), event.color, event.channel, event.tick);

        auto ownerListing = listing;
        ownerListing[0] = 0x36;
        ownerListing[4] = 0x46;
        std::swap(ownerListing[12],ownerListing[14]);
        dispatch(ownerListing);
        Require(shop.draft.size() == 1, "local owner list did not populate vending stock");
        dispatch({0x37,1,101,0,8,0});
        Require(ro::commerce::state.draft.front().amount==7, "oversized seller report changed stock");
        dispatch({0x37,1,101,0,2,0});
        Require(ro::commerce::state.draft.front().amount==5 && ro::commerce::state.draft.front().item.m_num==5,
            "seller report did not update both displayed counts");
        dispatch({0x37,1,101,0,5,0});
        Require(ro::commerce::state.draft.empty() && !ro::commerce::state.vendingActive
            && peer.ReceiveExact(2)==std::vector<u8>({0x2e,1}), "sold-out report did not close the seller shop");
        dispatch(ownerListing);
        Require(!shop.vendingActive && !shop.vending.visible && shop.draft.empty(),
            "late owner refresh reopened the sold-out shop");
    }
    connection->Disconnect();
    ro::commerce::state = savedState;
    g_session.m_aid = savedAid;
    std::cout << "{\"case_id\":\"vending_purchase_production_send\",\"contract_id\":\"PK46.02\",\"fixture_id\":\"PK01.02-final-0134-vending-buy\",\"outcome\":\"PASS\",\"assertions\":\"stock guard enforced; failed send preserves stock; valid purchase emits 12-byte frame without optimistic decrement\"}" << std::endl;
}

void ExitToWindowsProductionSendReplay()
{
    SetCase("exit_to_windows_production_send", "PK46.02", "PK01.02-final-018a-quit-game",
        "CGameMode::SendMsg(GameMsg_RequestExitToWindows) -> production sender");
    ClearPendingDisconnectAction();
    CGameMode mode;
    CRagConnection* const connection = CRagConnection::instance();
    connection->Disconnect();
    Require(mode.SendMsg(CGameMode::GameMsg_RequestExitToWindows, 0, 0, 0) == 0
        && GetPendingDisconnectAction() == PendingDisconnectAction::None,
        "failed exit request left a pending disconnect action");

    {
        LoopbackPeer peer(*connection);
        Require(mode.SendMsg(CGameMode::GameMsg_RequestExitToWindows, 0, 0, 0) == 1
            && GetPendingDisconnectAction() == PendingDisconnectAction::ExitToWindows,
            "successful exit request did not enter the pending disconnect state");
        Require(peer.ReceiveExact(sizeof(PACKET_CZ_QUITGAME))
                == std::vector<u8>({0x8a, 0x01, 0x00, 0x00}),
            "exit-to-Windows request did not emit the selected four-byte frame");
        Require(mode.SendMsg(CGameMode::GameMsg_RequestExitToWindows, 0, 0, 0) == 0
            && GetPendingDisconnectAction() == PendingDisconnectAction::ExitToWindows,
            "duplicate exit request was not suppressed while pending");
    }
    connection->Disconnect();
    ClearPendingDisconnectAction();
    std::cout << "{\"case_id\":\"exit_to_windows_production_send\",\"contract_id\":\"PK46.02\",\"fixture_id\":\"PK01.02-final-018a-quit-game\",\"outcome\":\"PASS\",\"assertions\":\"failed send clears pending action; successful send emits four-byte frame; duplicate while pending suppressed\"}" << std::endl;
}

void CartTransferProductionSendReplay()
{
    SetCase("cart_transfer_production_send", "PK46.02", "PK01.02-final-0126-0127",
        "Commerce::Action(transfer) -> production socket");
    const auto savedCommerce = ro::commerce::state;
    auto& shop = ro::commerce::state;
    ro::commerce::Reset();
    shop.hasCart = true;
    ITEM_INFO inventoryItem{};
    inventoryItem.m_itemIndex = 61;
    inventoryItem.SetItemId(501);
    inventoryItem.m_num = 8;
    const auto inventory = g_session.GetInventoryItems();
    const auto storage = g_session.GetStorageItems();
    const bool storageWasOpen = g_session.IsStorageOpen();
    const int storageCount = g_session.GetStorageCurrentCount();
    const int storageCapacity = g_session.GetStorageMaxCount();
    g_session.SetInventoryItem(inventoryItem);
    ITEM_INFO cartItem{};
    cartItem.m_itemIndex = 37;
    cartItem.SetItemId(501);
    cartItem.m_itemType = 0;
    cartItem.m_isIdentified = 1;
    cartItem.m_num = 5;
    shop.cartItems.emplace(cartItem.m_itemIndex, cartItem);
    auto* connection = CRagConnection::instance();
    connection->Disconnect();
    {
        LoopbackPeer peer(*connection);
        ro::commerce::Command transfer{};
        transfer.action = "transfer";
        transfer.from = "inventory";
        transfer.to = "cart";
        transfer.index = 61;
        transfer.amount = 3;
        Require(ro::commerce::Action(transfer)
                && peer.ReceiveExact(8) == std::vector<u8>{0x26, 1, 61, 0, 3, 0, 0, 0},
            "inventory-to-cart transfer emitted the wrong request");

        transfer.from = "cart";
        transfer.to = "inventory";
        transfer.index = 37;
        transfer.amount = 6;
        Require(!ro::commerce::Action(transfer), "cart transfer accepted more than its available stock");
        transfer.amount = 2;
        Require(ro::commerce::Action(transfer)
                && peer.ReceiveExact(8) == std::vector<u8>{0x27, 1, 37, 0, 2, 0, 0, 0},
            "cart-to-inventory transfer emitted the wrong request");
        Require(g_session.GetInventoryItemByIndex(61)->m_num == 8 && shop.cartItems.at(37).m_num == 5,
            "cart transfer mutated local item counts before a server update");

        transfer.to = "storage";
        g_session.CloseStorage();
        Require(!ro::commerce::Action(transfer), "cart transfer accepted closed storage");
        g_session.OpenStorage(1, 100);
        ITEM_INFO stored{};
        stored.m_itemIndex = 37;
        stored.SetItemId(501);
        stored.m_num = 8;
        g_session.SetStorageItem(stored);
        Require(ro::commerce::Action(transfer)
            && peer.ReceiveExact(8) == std::vector<u8>{0x29, 1, 37, 0, 2, 0, 0, 0},
            "cart-to-storage transfer emitted the wrong request");
        CGameMode mode;
        Require(!mode.SendMsg(CGameMode::GameMsg_RequestStorageToCart, 37, 3, 502),
            "storage transfer accepted a replaced source item");
        Require(mode.SendMsg(CGameMode::GameMsg_RequestStorageToCart, 37, 3, 501)
            && peer.ReceiveExact(8) == std::vector<u8>{0x28, 1, 37, 0, 3, 0, 0, 0},
            "storage-to-cart transfer did not use the storage slot and amount");
        Require(g_session.GetStorageItemByIndex(37)->m_num == 8 && shop.cartItems.at(37).m_num == 5,
            "cart and storage counts changed before the server updates");
        TestConnection input;
        CGameModePacketRouter router;
        RegisterDefaultGameModePacketHandlers(router);
        const auto dispatch = [&](const std::vector<u8>& frame) {
            Require(input.QueueBytes(frame)
                && ProcessGameModePacketLoop(mode, input, router, 1).packetsDispatched == 1,
                "cart or storage delta did not reach the production router");
        };
        const auto cartAdd = [&](u8 amount) {
            dispatch({0xc5, 1, 37, 0, amount, 0, 0, 0, 0xf5, 1, 0, 1, 0, 0,
                0, 0, 0, 0, 0, 0, 0, 0});
        };
        const auto inventoryAdd = [&](u8 amount) {
            dispatch({0xd4, 2, 61, 0, amount, 0, 0xf5, 1, 1, 0, 0,
                0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0});
        };
        const auto requireCounts = [&](int inventoryAmount, int cartAmount, int storageAmount, const char* message) {
            const auto* inventoryRow = g_session.GetInventoryItemByIndex(61);
            const auto* storageRow = g_session.GetStorageItemByIndex(37);
            Require(inventoryRow && storageRow && inventoryRow->m_num == inventoryAmount
                && shop.cartItems.at(37).m_num == cartAmount && storageRow->m_num == storageAmount, message);
        };

        // Inventory to cart adds to the destination before removing from the source.
        cartAdd(3);
        dispatch({0xaf, 0, 61, 0, 3, 0});
        requireCounts(5, 8, 8, "inventory to cart did not apply the authoritative deltas");

        const auto savedChat = g_windowMgr.GetChatEvents();
        // A failed cart withdrawal temporarily removes the amount, sends a failed
        // 02D4, then restores the cart stack. The failure index is from the cart.
        dispatch({0x25, 1, 37, 0, 2, 0, 0, 0});
        std::vector<u8> failedAdd(29);
        failedAdd[0] = 0xd4;
        failedAdd[1] = 2;
        failedAdd[2] = 37;
        failedAdd[4] = 2;
        failedAdd[22] = 2; // ADDITEM_OVERWEIGHT
        dispatch(failedAdd);
        requireCounts(5, 6, 8, "failed cart withdrawal changed another container");
        cartAdd(2);
        requireCounts(5, 8, 8, "failed cart withdrawal did not restore the cart");

        // Cart to storage adds to storage first, even when both indices are 37.
        dispatch({0xc4, 1, 37, 0, 2, 0, 0, 0, 0xf5, 1, 0, 1, 0, 0,
            0, 0, 0, 0, 0, 0, 0, 0});
        dispatch({0x25, 1, 37, 0, 2, 0, 0, 0});
        requireCounts(5, 6, 10, "cart to storage applied deltas to the wrong containers");

        cartAdd(3);
        dispatch({0xf6, 0, 37, 0, 3, 0, 0, 0});
        requireCounts(5, 9, 7, "storage to cart applied deltas to the wrong containers");

        // The storage-full correction encodes the same raw cart slot with
        // both index bases, so 00F6 names 36 while 00AF names 37.
        auto adjacentStorageRow = stored;
        adjacentStorageRow.m_itemIndex = 36;
        g_session.SetStorageItem(adjacentStorageRow);
        auto overlappingInventoryRow = inventoryItem;
        overlappingInventoryRow.m_itemIndex = 37;
        g_session.SetInventoryItem(overlappingInventoryRow);
        dispatch({0xf6, 0, 36, 0, 0, 0, 0, 0});
        dispatch({0xaf, 0, 37, 0, 0, 0});
        requireCounts(5, 9, 7, "failed cart to storage correction changed item counts");
        Require(g_session.GetStorageItemByIndex(36) && g_session.GetStorageItemByIndex(36)->m_num == 8
            && g_session.GetInventoryItemByIndex(37) && g_session.GetInventoryItemByIndex(37)->m_num == 8,
            "zero-count correction removed an unrelated row at a matching index");

        // A successful cart withdrawal carries the destination inventory index.
        inventoryAdd(2);
        dispatch({0x25, 1, 37, 0, 2, 0, 0, 0});
        requireCounts(7, 7, 7, "successful cart withdrawal did not add to the destination inventory slot");

        dispatch({0x2c, 1, 1});
        inventoryAdd(3);
        dispatch({0xaf, 0, 61, 0, 3, 0});
        requireCounts(7, 7, 7, "failed inventory to cart transfer did not restore the inventory count");

        dispatch({0xf6, 0, 37, 0, 0, 0, 0, 0});
        dispatch({0x2c, 1, 0});
        requireCounts(7, 7, 7, "failed storage to cart transfer changed item counts");
        g_windowMgr.ClearChatEvents();
        for (const auto& event : savedChat)
            g_windowMgr.PushChatEvent(event.text.c_str(), event.color, event.channel, event.tick);
        Require(SelectSocket(peer.peer.value, true, false, std::chrono::milliseconds(25)) == 0,
            "cart transfer emitted extra bytes");
    }
    connection->Disconnect();
    g_session.ClearInventoryItems();
    for (const auto& item : inventory) g_session.SetInventoryItem(item);
    g_session.CloseStorage();
    for (const auto& item : storage) g_session.SetStorageItem(item);
    if (storageWasOpen) g_session.OpenStorage(storageCount, storageCapacity);
    ro::commerce::state = savedCommerce;
}

void ChangeCartProductionSendReplay()
{
    SetCase("change_cart_production_send", "PK46.02", "PK01.02-final-01af-change-cart",
        "UISelectCartWnd::ActivateOption -> GameMsg_RequestChangeCart -> production sender");
    CGameMode mode;
    CRagConnection* const connection = CRagConnection::instance();
    connection->Disconnect();
    Require(mode.SendMsg(CGameMode::GameMsg_RequestChangeCart, 3, 0, 0) == 0,
        "change-cart sender reported success without an open connection");

    {
        LoopbackPeer peer(*connection);
        Require(mode.SendMsg(CGameMode::GameMsg_RequestChangeCart, 0, 0, 0) == 0
            && mode.SendMsg(CGameMode::GameMsg_RequestChangeCart, 6, 0, 0) == 0,
            "change-cart sender accepted an out-of-range cart type");
        for (u16 type = 1; type <= 5; ++type) {
            Require(mode.SendMsg(CGameMode::GameMsg_RequestChangeCart, type, 0, 0) == 1,
                "valid change-cart type was rejected");
            const std::vector<u8> expected{0xaf, 0x01, static_cast<u8>(type), 0x00};
            Require(peer.ReceiveExact(expected.size()) == expected,
                "change-cart sender emitted an incorrect four-byte frame");
        }
    }
    connection->Disconnect();
    std::cout << "{\"case_id\":\"change_cart_production_send\",\"contract_id\":\"PK46.02\",\"fixture_id\":\"PK01.02-final-01af-change-cart\",\"outcome\":\"PASS\",\"assertions\":\"closed connection fails; types 0 and 6 rejected; types 1 through 5 emit four-byte frames\"}" << std::endl;
}

#if RO_ENABLE_QT6_UI
void GuildEmblemProductionReplay()
{
    SetCase("guild_emblem_production", "PK46.02", "selected-0151-0153",
        "emblem resolver and picker send continuation -> production socket -> 0152 router");
    const auto savedGuild = g_session.m_localGuild;
    g_session.m_localGuild.guildId = 7;
    g_session.m_localGuild.isMaster = true;
    g_session.m_localGuild.emblemVersion = 2;
    CGameMode mode;
    auto* connection = CRagConnection::instance();
    connection->Disconnect();
    QImage image(24, 24, QImage::Format_RGB32);
    image.fill(qRgb(20, 40, 60));
    QTemporaryDir files;
    const auto savedDirectory = QDir::currentPath();
    Require(files.isValid() && QDir::setCurrent(files.path()) && QDir().mkpath("emblem"),
        "could not create private guild emblem chooser fixture");
    Require(image.save("emblem/02-valid.bmp") && image.scaled(23, 24).save("emblem/01-invalid.bmp"),
        "could not save guild emblem chooser fixture bitmaps");
    auto* guildWindow = static_cast<UIGuildWnd*>(g_windowMgr.MakeWindow(UIWindowMgr::WID_GUILDWND));
    QtUiStateAdapter adapter;
    auto* ui = qobject_cast<QtUiState*>(adapter.stateObject());
    Require(guildWindow && ui, "could not open guild emblem chooser owner");
    ui->guildAction("tab", {{"tab", 0}});
    const auto openChooser = [&] {
        ui->guildAction("openEmblemList", {});
        return guildWindow->GetEmblemCombo();
    };
    auto* oldMode = SkillPacketReplayAccess::Current();
    const int oldModeType = SkillPacketReplayAccess::CurrentType();
    SkillPacketReplayAccess::SetCurrent(&mode);
    QString error;
    Require(!ro::guild::SendEmblemUpload(mode, image, error) && !mode.m_pendingEmblemGuild,
        "failed upload created a pending confirmation");
    Require(!PrepareGuildEmblem(mode, 7, 2) && mode.m_emblemRequestTicks.empty(),
        "failed download created a request throttle");
    {
        LoopbackPeer peer(*connection);
        PrepareGuildEmblem(mode, 7, 2);
        Require(peer.ReceiveExact(6) == std::vector<u8>{0x51, 1, 7, 0, 0, 0},
            "emblem download request wire fields differ");
        PrepareGuildEmblem(mode, 7, 2);
        Require(SelectSocket(peer.peer.value, true, false, std::chrono::milliseconds(25)) == 0,
            "emblem resolver repeated a throttled request");
        g_session.m_localGuild.isMaster = false;
        Require(!openChooser() && !ro::guild::SendEmblemUpload(mode, image, error) && !mode.m_pendingEmblemGuild,
            "a non-master could upload an emblem");
        g_session.m_localGuild.isMaster = true;
        auto* chooser = openChooser();
        Require(chooser && chooser->Display().rows == std::vector<std::string>({"01-invalid.bmp", "02-valid.bmp"}),
            "local emblem chooser did not list the private fixture");
        chooser->OnKeyDown(VK_ESCAPE);
        Require(!guildWindow->GetEmblemCombo(), "cancelling the emblem popup left it active");
        chooser = openChooser();
        Require(chooser, "emblem chooser did not reopen");
        chooser->OnKeyDown(VK_RETURN);
        Require(!mode.m_pendingEmblemGuild && SelectSocket(peer.peer.value, true, false, std::chrono::milliseconds(25)) == 0,
            "cancelling or selecting an invalid emblem emitted bytes");
        chooser = openChooser();
        Require(chooser, "emblem chooser did not reopen after an invalid file");
        chooser->OnKeyDown(VK_DOWN);
        chooser->OnKeyDown(VK_RETURN);
        Require(!guildWindow->GetEmblemCombo() && mode.m_pendingEmblemGuild == 7 && mode.m_pendingEmblemVersion == 2,
            "valid emblem selection did not upload or track its guild and version");
        const auto header = peer.ReceiveExact(4);
        const size_t length = header[2] | (size_t(header[3]) << 8);
        Require(header[0] == 0x53 && header[1] == 1 && length > 4 && length <= 2052,
            "emblem upload header differs");
        const auto payload = peer.ReceiveExact(length - 4);
        Require(payload == mode.m_pendingEmblemData, "upload confirmation tracks different compressed bytes");

        CGameModePacketRouter router;
        RegisterDefaultGameModePacketHandlers(router);
        std::vector<u8> reply{0x52, 1, static_cast<u8>(length + 8), static_cast<u8>((length + 8) >> 8),
            7, 0, 0, 0, 2, 0, 0, 0};
        reply.insert(reply.end(), payload.begin(), payload.end());
        const auto receive = [&] {
            PacketView packet{};
            int consumed = 0;
            Require(TryReadPacket(reply.data(), reply.size(), packet, consumed)
                    && consumed == static_cast<int>(reply.size()) && router.Dispatch(mode, packet),
                "emblem reply did not frame and dispatch");
        };
        receive();
        Require(mode.m_pendingEmblemGuild == 7 && mode.m_guildEmblems.at(7).version == 2,
            "old emblem version confirmed the upload or failed to populate the cache");
        reply[8] = 1;
        receive();
        Require(mode.m_pendingEmblemGuild == 7 && mode.m_guildEmblems.at(7).version == 2,
            "older emblem reply rolled back the cache or confirmed an upload");
        reply[8] = 3;
        auto wrongLength = reply;
        wrongLength[2] ^= 1;
        Require(router.Dispatch(mode, {0x0152, static_cast<u16>(wrongLength.size()), wrongLength.data()})
            && mode.m_pendingEmblemGuild == 7 && mode.m_guildEmblems.at(7).version == 2,
            "emblem with inconsistent length replaced the valid cache");
        receive();
        Require(!mode.m_pendingEmblemGuild && mode.m_pendingEmblemData.empty()
                && mode.m_guildEmblems.at(7).version == 3 && !mode.m_emblemRequestTicks.count(7),
            "matching emblem reply did not confirm the upload and refresh its cache");
        reply[4] = 8;
        receive();
        Require(mode.m_guildEmblems.at(8).version == 3 && mode.m_guildEmblems.at(7).version == 3
            && g_session.m_localGuild.guildId == 7,
            "another guild's emblem reply replaced the active guild emblem or identity");
    }
    connection->Disconnect();
    g_windowMgr.DeleteWindow(guildWindow);
    SkillPacketReplayAccess::Restore(oldMode, oldModeType);
    Require(QDir::setCurrent(savedDirectory), "could not restore working directory after guild emblem fixture");
    g_session.m_localGuild = savedGuild;
}

void GuildAdminProductionSendReplay()
{
    SetCase("guild_admin_production_send", "PK46.02", "selected-guild-admin-actions",
        "QtUiState::guildAction -> production socket");
    const auto savedGuild = g_session.m_localGuild;
    const auto savedWindow = g_session.m_guildWindow;
    const auto savedAid = g_session.m_aid;
    const auto savedCid = g_session.m_gid;
    g_session.m_localGuild.guildId = 7;
    g_session.m_localGuild.isMaster = true;
    g_session.m_guildWindow.id = 7;
    g_session.m_guildWindow.menuFlags = 0x83;
    g_session.m_guildWindow.members = {
        {11, 13, 0, 1, 0, 0, false, "Member"}, {12, 14, 0, 2, 0, 0, false, "Member II"},
        {17, 19, 0, 0, 0, 0, false, "Master"},
    };
    g_session.m_guildWindow.positions = {{0, {0, 0, 0, "Master"}}, {1, {1, 0, 0, "Member"}},
        {2, {2, 0, 0, "Veteran"}}, {3, {3, 0, 0, "Officer"}}};
    g_session.m_guildWindow.master = "Master";
    g_session.m_aid = 17;
    g_session.m_gid = 19;
    auto* window = g_windowMgr.MakeWindow(UIWindowMgr::WID_GUILDWND);
    Require(window, "guild action fixture could not create its window");
    QtUiStateAdapter adapter;
    auto* ui = qobject_cast<QtUiState*>(adapter.stateObject());
    Require(ui, "guild action fixture could not access the production Qt adapter");
    auto* connection = CRagConnection::instance();
    connection->Disconnect();
    g_session.m_localGuild.isMaster = false;
    const auto leaveGuild = [&](u32 guildId, bool confirmed) {
        return ui->guildAction("leave", {{"guildId", guildId}, {"confirmed", confirmed}, {"reason", "Bye"}});
    };
    Require(!leaveGuild(7, true) && g_session.m_localGuild.guildId == 7,
        "disconnected guild leave reported a successful send or changed membership");
    g_session.m_localGuild.isMaster = true;
    {
        LoopbackPeer peer(*connection);
        ui->guildAction("notice", {{"subject", "Title"}, {"body", "Body"}});
        std::vector<u8> notice{0x6e, 1, 7, 0, 0, 0, 'T', 'i', 't', 'l', 'e'};
        notice.resize(66);
        notice.insert(notice.end(), {'B', 'o', 'd', 'y'});
        notice.resize(186);
        Require(peer.ReceiveExact(notice.size()) == notice, "guild notice wire fields differ");

        ui->guildAction("position", {{"id", 3}, {"tax", 5}, {"invite", true}, {"expel", true}, {"name", "Rank"}});
        std::vector<u8> rank{0x61, 1, 44, 0, 3, 0, 0, 0, 17, 0, 0, 0,
            3, 0, 0, 0, 5, 0, 0, 0, 'R', 'a', 'n', 'k'};
        rank.resize(44);
        Require(peer.ReceiveExact(rank.size()) == rank, "guild rank wire fields differ");

        auto* guildWindow = g_windowMgr.m_guildWnd;
        ui->guildAction("tab", {{"tab", 1}});
        const auto openRank = [&](u32 character) {
            ui->guildAction("openMemberRank", {{"character", character}, {"x", 100}, {"y", 100}});
            return guildWindow->GetRankCombo();
        };
        Require(!openRank(99) && !openRank(19), "guild rank chooser accepted unknown or master member");
        const auto stageRank = [&](u32 character, int row) {
            auto* combo = openRank(character);
            Require(combo && combo->m_w == 150 && combo->Display().selection == 0
                && combo->Display().rows == std::vector<std::string>({"Master", "Member", "Veteran", "Officer"}),
                "guild rank chooser did not list position names in ID order");
            for (int i = 0; i < row; ++i) combo->OnKeyDown(VK_DOWN);
            combo->OnKeyDown(VK_RETURN);
            Require(!guildWindow->GetRankCombo(), "confirming a rank left its chooser open");
        };
        stageRank(13, 3);
        stageRank(14, 1);
        g_session.m_localGuild.isMaster = false;
        Require(!ui->guildAction("applyMemberRanks", {}), "guild rank apply sent after losing guild authority");
        g_session.m_localGuild.isMaster = true;
        Require(ui->guildAction("applyMemberRanks", {}), "guild rank batch could not send over loopback");
        Require(peer.ReceiveExact(28) == std::vector<u8>{0x55, 1, 28, 0,
            11, 0, 0, 0, 13, 0, 0, 0, 3, 0, 0, 0, 12, 0, 0, 0, 14, 0, 0, 0, 1, 0, 0, 0},
            "guild Apply did not emit one batch with both rank changes");
        Require(!ui->guildAction("applyMemberRanks", {}), "confirmed guild rank batch was sent twice");
        Require(g_session.m_guildWindow.members[0].position == 1 && g_session.m_guildWindow.members[1].position == 2,
            "guild Apply overwrote the authoritative roster before a server update");
        g_session.m_guildWindow.members.resize(1);
        const auto expel = [&](u32 guildId, u32 account, bool confirmed) {
            ui->guildAction("expel", {{"guildId", guildId}, {"account", account},
                {"character", 13}, {"confirmed", confirmed}, {"reason", "Bye"}});
        };
        expel(8, 11, true);
        expel(7, 12, true);
        expel(7, 11, false);
        g_session.m_localGuild.isMaster = false;
        g_session.m_localGuild.permissions = 0;
        expel(7, 11, true);
        g_session.m_localGuild.permissions = 0x10;
        expel(7, 11, true);
        std::vector<u8> expelled{0x5b, 1, 7, 0, 0, 0, 11, 0, 0, 0, 13, 0, 0, 0, 'B', 'y', 'e'};
        expelled.resize(54);
        Require(peer.ReceiveExact(expelled.size()) == expelled && g_session.m_guildWindow.members.size() == 1,
            "guild expulsion did not preserve the selected identity or wait for the server");
        CGameMode mode;
        CGameModePacketRouter router;
        RegisterDefaultGameModePacketHandlers(router);
        std::array<u8, 90> noticeExpelled{0x5c, 1, 'M', 'e', 'm', 'b', 'e', 'r'};
        PacketView view{};
        int consumed = 0;
        Require(TryReadPacket(noticeExpelled.data(), noticeExpelled.size(), view, consumed)
                && consumed == static_cast<int>(noticeExpelled.size()) && router.Dispatch(mode, view)
                && g_session.m_guildWindow.members.empty(),
            "guild expulsion notice did not remove the matching roster entry");

        expel(7, 11, true);
        g_session.m_localGuild.isMaster = true;
        Require(!leaveGuild(7, true), "guild master was allowed to leave");
        g_session.m_localGuild.isMaster = false;
        Require(!leaveGuild(7, false) && !leaveGuild(8, true), "cancelled or stale guild leave was sent");
        Require(leaveGuild(7, true), "guild leave did not report the accepted socket send");
        std::vector<u8> leave{0x59, 1, 7, 0, 0, 0, 17, 0, 0, 0, 19, 0, 0, 0, 'B', 'y', 'e'};
        leave.resize(54);
        Require(peer.ReceiveExact(leave.size()) == leave && g_session.m_localGuild.guildId == 7,
            "guild leave wire fields or server-owned membership differ");
        g_session.m_localGuild.isMaster = true;
        g_session.m_localGuild.name = "Test Guild";
        ui->guildAction("disband", {{"confirmed", true}, {"guildId", 8}, {"name", "Test Guild"}});
        ui->guildAction("disband", {{"confirmed", true}, {"guildId", 7}, {"name", "Wrong"}});
        ui->guildAction("disband", {{"confirmed", true}, {"guildId", 7}, {"name", "Test Guild"}});
        std::vector<u8> disband{0x5d, 1, 'T','e','s','t',' ','G','u','i','l','d'};
        disband.resize(42);
        Require(peer.ReceiveExact(42) == disband && g_session.m_localGuild.guildId == 7,
            "guild disband sent the wrong key or cleared membership before a reply");
        const std::array<u8, 6> refused{0x5e, 1, 2, 0, 0, 0};
        const std::array<u8, 6> accepted{0x5e, 1, 0, 0, 0, 0};
        Require(router.Dispatch(mode, {0x015e, 6, refused.data()}) && g_session.m_localGuild.guildId == 7,
            "guild disband refusal cleared membership");
        Require(router.Dispatch(mode, {0x015e, 6, accepted.data()}) && !g_session.m_localGuild.guildId,
            "guild disband success did not clear membership");
        Require(SelectSocket(peer.peer.value, true, false, std::chrono::milliseconds(25)) == 0,
            "guild admin actions emitted extra bytes");
    }
    connection->Disconnect();
    g_windowMgr.DeleteWindow(window);
    g_session.m_localGuild = savedGuild;
    g_session.m_guildWindow = savedWindow;
    g_session.m_aid = savedAid;
    g_session.m_gid = savedCid;
}
#endif

void GuildCreationProductionSendReplay()
{
    SetCase("guild_create_production_send", "PK46.02", "selected-0165", "chat submission -> production socket");
    const auto savedGuild = g_session.m_localGuild;
    const auto savedCid = g_session.m_gid;
    g_session.m_localGuild = {};
    g_session.m_gid = 0x11223344;
    CGameMode mode;
    CWorld world;
    CPlayer player;
    world.m_player = &player;
    mode.m_world = &world;
    auto* connection = CRagConnection::instance();
    connection->Disconnect();
    Require(!mode.SubmitSourceChat("/guild Test", ""), "offline guild creation reported success");
    {
        LoopbackPeer peer(*connection);
        Require(!mode.SubmitSourceChat("/guild \"Bad\" extra", ""), "guild creation accepted trailing arguments");
        Require(mode.SubmitSourceChat("/guild \"Test Guild\"", ""), "guild creation did not dispatch");
        std::vector<u8> expected{0x65, 1, 0x44, 0x33, 0x22, 0x11, 'T','e','s','t',' ','G','u','i','l','d'};
        expected.resize(30);
        Require(peer.ReceiveExact(30) == expected && !g_session.m_localGuild.guildId,
            "guild creation sent wrong fields or assigned membership early");
        CGameModePacketRouter router;
        RegisterDefaultGameModePacketHandlers(router);
        mode.m_actorNameListByGID[g_session.m_gid] = {};
        mode.m_actorNameByGIDReqTimer[g_session.m_gid] = 42;
        mode.m_actorNameListByGID[99] = {};
        mode.m_actorNameByGIDReqTimer[99] = 43;
        const auto before = g_windowMgr.GetChatEvents().size();
        const std::array<u8, 3> unknown{0x67, 1, 4};
        const std::array<u8, 4> oversized{0x67, 1, 0, 0};
        Require(router.Dispatch(mode, {0x0167, 3, unknown.data()})
            && router.Dispatch(mode, {0x0167, 4, oversized.data()})
            && g_windowMgr.GetChatEvents().size() == before, "malformed guild creation result posted feedback");
        const std::array<const char*, 4> results{"Guild has been created.",
            "You are already in a guild.", "That guild name already exists.",
            "You need the required item (Emperium) to create a guild."};
        for (u8 result = 1; result < results.size(); ++result) {
            const std::array<u8, 3> failure{0x67, 1, result};
            Require(router.Dispatch(mode, {0x0167, 3, failure.data()})
                && g_windowMgr.GetChatEvents().back().text == results[result],
                "guild creation failure did not report its specific result");
        }
        Require(mode.m_actorNameListByGID.count(g_session.m_gid)
            && mode.m_actorNameByGIDReqTimer.count(g_session.m_gid), "failed creation refreshed the local name");
        const std::array<u8, 3> ack{0x67, 1, 0};
        Require(router.Dispatch(mode, {0x0167, 3, ack.data()}) && !g_session.m_localGuild.guildId
            && g_windowMgr.GetChatEvents().back().text == results[0]
            && !mode.m_actorNameListByGID.count(g_session.m_gid) && !mode.m_actorNameByGIDReqTimer.count(g_session.m_gid)
            && mode.m_actorNameListByGID.count(99) && mode.m_actorNameByGIDReqTimer.count(99),
            "creation success changed membership or refreshed more than the local name");
        g_session.m_localGuild.guildId = 7;
        Require(!mode.SubmitSourceChat("/guild Another", ""), "guild member could request creation");
        Require(SelectSocket(peer.peer.value, true, false, std::chrono::milliseconds(25)) == 0,
            "guild creation emitted extra bytes");
    }
    connection->Disconnect();
    world.m_player = nullptr;
    mode.m_world = nullptr;
    g_session.m_localGuild = savedGuild;
    g_session.m_gid = savedCid;
}

void GuildRelationProductionSendReplay()
{
    SetCase("guild_relation_production_send", "PK46.02", "selected-0170-0180-0183",
        "player context and guild relation actions -> production socket");
    const auto savedGuild = g_session.m_localGuild;
    const auto savedWindow = g_session.m_guildWindow;
    const auto savedAid = g_session.m_aid;
    const auto savedCid = g_session.m_gid;
    g_session.m_localGuild.guildId = 7;
    g_session.m_localGuild.isMaster = true;
    g_session.m_guildWindow.relations = {};
    g_session.m_aid = 17;
    g_session.m_gid = 19;
    CGameMode mode;
    CWorld world;
    mode.m_world = &world;
    CGameActor target;
    target.m_gid = 23;
    target.m_gdid = 29;
    target.m_isPc = true;
    world.RegisterActor(&target);
    Require(mode.OpenPlayerContextMenu(23, "Guild member", 0, 0), "could not open guild relation context menu");
    const auto& entries = g_windowMgr.m_playerContextMenuWnd->GetEntries();
    const auto has = [&](int action) {
        return std::any_of(entries.begin(), entries.end(), [&](const auto& entry) { return entry.actionId == action; });
    };
    Require(has(CGameMode::PlayerContext_RequestGuildAlliance) && has(CGameMode::PlayerContext_DeclareGuildOpposition),
        "guild master did not see relations actions for the other guild");
    g_windowMgr.ClosePlayerContextMenu();
    auto* connection = CRagConnection::instance();
    connection->Disconnect();
    {
        LoopbackPeer peer(*connection);
        const auto send = [&](int action) {
            return mode.SendMsg(CGameMode::GameMsg_RequestPlayerContextAction, 23, action, 0);
        };
        Require(send(CGameMode::PlayerContext_RequestGuildAlliance)
                && peer.ReceiveExact(14) == std::vector<u8>{0x70, 1, 23, 0, 0, 0, 17, 0, 0, 0, 19, 0, 0, 0},
            "alliance request did not carry the target account ID");
        Require(send(CGameMode::PlayerContext_DeclareGuildOpposition)
                && peer.ReceiveExact(6) == std::vector<u8>{0x80, 1, 23, 0, 0, 0},
            "opposition request did not carry the target account ID");
        Require(g_session.m_guildWindow.relations.empty(), "relation request changed the local guild list");
        g_session.m_guildWindow.relations.push_back({29, true, "Other Guild"});
        Require(!send(CGameMode::PlayerContext_DeclareGuildOpposition), "existing opposition was requested again");
        g_session.m_localGuild.isMaster = false;
        Require(!send(CGameMode::PlayerContext_RequestGuildAlliance), "non-master sent a relation request");
        g_session.m_localGuild.isMaster = true;
        world.UnregisterActor(&target);
        Require(!send(CGameMode::PlayerContext_RequestGuildAlliance), "vanished actor still owned a relation request");
#if RO_ENABLE_QT6_UI
        auto* window = g_windowMgr.MakeWindow(UIWindowMgr::WID_GUILDWND);
        Require(window, "could not create guild relation window");
        std::vector<u8> refresh{0x4d, 1};
        for (u8 type = 0; type <= 4; ++type) refresh.insert(refresh.end(), {0x4f, 1, type, 0, 0, 0});
        Require(peer.ReceiveExact(refresh.size()) == refresh, "guild window did not send its initial refresh");
        QtUiStateAdapter adapter;
        auto* ui = qobject_cast<QtUiState*>(adapter.stateObject());
        Require(ui, "guild relation fixture could not access the Qt adapter");
        const auto removeRelation = [&](u32 guildId, u32 relationId, bool hostile) {
            return ui->guildAction("removeRelation", {{"guildId", guildId}, {"id", relationId}, {"hostile", hostile}});
        };
        g_session.m_localGuild.isMaster = false;
        Require(!removeRelation(7, 29, true), "non-master removed a guild rivalry");
        g_session.m_localGuild.isMaster = true;
        g_session.m_localGuild.guildId = 8;
        Require(!removeRelation(7, 29, true), "row from the previous guild matched a relation in the current guild");
        g_session.m_localGuild.guildId = 7;
        Require(!removeRelation(7, 29, false), "mismatched relation kind was sent");
        g_session.m_guildWindow.relations.push_back({88, false, "Alliance"});
        Require(removeRelation(7, 88, false)
            && peer.ReceiveExact(10) == std::vector<u8>{0x83, 1, 88, 0, 0, 0, 0, 0, 0, 0},
            "alliance removal did not send the selected ID and flag");
        Require(removeRelation(7, 29, true)
                && peer.ReceiveExact(10) == std::vector<u8>{0x83, 1, 29, 0, 0, 0, 1, 0, 0, 0}
                && g_session.m_guildWindow.relations.size() == 2,
            "relation removal used the wrong guild or changed the list before a reply");
        CGameModePacketRouter router;
        RegisterDefaultGameModePacketHandlers(router);
        const std::array<u8, 10> removed{0x84, 1, 29, 0, 0, 0, 1, 0, 0, 0};
        PacketView packet{};
        int consumed = 0;
        Require(TryReadPacket(removed.data(), removed.size(), packet, consumed)
                && consumed == static_cast<int>(removed.size()) && router.Dispatch(mode, packet)
                && g_session.m_guildWindow.relations.size() == 1
                && g_session.m_guildWindow.relations.front().id == 88,
            "server removal did not retire the matching relation");
        Require(!removeRelation(7, 29, true), "a delayed click still sent removal for a retired relation");
        g_windowMgr.DeleteWindow(window);
#endif
        Require(SelectSocket(peer.peer.value, true, false, std::chrono::milliseconds(25)) == 0,
            "guild relation actions emitted extra bytes");
    }
    connection->Disconnect();
    mode.m_world = nullptr;
    g_session.m_localGuild = savedGuild;
    g_session.m_guildWindow = savedWindow;
    g_session.m_aid = savedAid;
    g_session.m_gid = savedCid;
}

void GuildReplyProductionSendReplay(bool alliance = false)
{
    SetCase("guild_reply_production_send", "PK46.02",
        alliance ? "PK01.02-final-0172-alliance-reply" : "PK01.02-final-016b-guild-reply",
        "invitation receive -> Commerce::Action(prompt) -> production socket");
    const auto savedCommerce = ro::commerce::state;
    const auto savedGuild = g_session.m_localGuild;
    const auto savedWindow = g_session.m_guildWindow;
    g_session.m_localGuild = {};
    g_session.m_guildWindow = {};
    ro::commerce::Reset();
    CGameMode mode;
    CGameModePacketRouter router;
    RegisterDefaultGameModePacketHandlers(router);
    const char* const kind = alliance ? "alliance" : "guild";
    const u8 opcode = alliance ? 0x72 : 0x6b;
    const std::array<u8, 30> invitation{static_cast<u8>(opcode - 1), 1, 0x44, 0x33, 0x22, 0x11, 'G'};
    const auto receiveInvitation = [&] {
        PacketView packet{};
        int consumed = 0;
        Require(TryReadPacket(invitation.data(), invitation.size(), packet, consumed)
                && consumed == invitation.size() && router.Dispatch(mode, packet)
                && ro::commerce::state.promptKind == kind
                && ro::commerce::state.promptId == 0x11223344,
            "guild invitation did not establish the reply owner");
    };

    auto* connection = CRagConnection::instance();
    connection->Disconnect();
    ro::commerce::Command reply{};
    reply.action = "prompt";
    reply.from = kind;
    reply.target = 0x11223344;
    reply.amount = 1;
    if (alliance) {
        Require(router.Dispatch(mode, {0x0171, 30, invitation.data()})
            && ro::commerce::state.promptKind.empty(), "unaffiliated session displayed an alliance invitation");
        g_session.m_localGuild.guildId = 7;
        g_session.m_guildWindow.relations.push_back({91, true, "Rival"});
    }
    receiveInvitation();
    Require(!ro::commerce::Action(reply) && ro::commerce::state.promptKind == kind,
        "failed guild reply discarded its prompt");
    {
        LoopbackPeer peer(*connection);
        if (!alliance) {
            auto invalid = invitation;
            std::fill_n(invalid.begin() + 2, 4, 0);
            Require(router.Dispatch(mode, {0x016a, 30, invalid.data()})
                && ro::commerce::state.promptId == reply.target, "zero guild ID replaced a valid invitation");
            auto replacement = invitation;
            replacement[2] = 0x45;
            std::vector<u8> oversizedPrompt(replacement.begin(), replacement.end());
            oversizedPrompt.push_back(0);
            Require(router.Dispatch(mode, {0x016a, 31, oversizedPrompt.data()})
                && ro::commerce::state.promptId == reply.target, "oversized guild invitation replaced a valid prompt");
            Require(router.Dispatch(mode, {0x016a, 30, replacement.data()})
                && ro::commerce::state.promptId == 0x11223345 && !ro::commerce::Action(reply),
                "a stale reply matched a replacement invitation");
            const std::array<const char*, 4> results{
                "Player already belongs to a guild.", "Guild invitation declined.",
                "Guild invitation accepted.", "Guild invitation failed: guild is full.",
            };
            for (u8 result = 0; result < results.size(); ++result) {
                const std::array<u8, 3> ack{0x69, 1, result};
                Require(router.Dispatch(mode, {0x0169, 3, ack.data()})
                    && ro::commerce::state.status == results[result] && !g_session.m_localGuild.guildId
                    && ro::commerce::state.promptId == 0x11223345,
                    "inviter feedback changed membership or its pending prompt");
            }
            const std::array<u8, 3> unknown{0x69, 1, 9};
            const std::array<u8, 4> oversized{0x69, 1, 1, 0};
            Require(router.Dispatch(mode, {0x0169, 3, unknown.data()})
                && router.Dispatch(mode, {0x0169, 4, oversized.data()})
                && ro::commerce::state.status == results.back(),
                "malformed invitation feedback replaced the accepted status");
            receiveInvitation();
        } else {
            auto replacement = invitation;
            replacement[2] = 0x45;
            std::vector<u8> oversizedPrompt(replacement.begin(), replacement.end());
            oversizedPrompt.push_back(0);
            Require(router.Dispatch(mode, {0x0171, 31, oversizedPrompt.data()})
                && ro::commerce::state.promptId == reply.target, "oversized alliance invite replaced the prompt");
            Require(router.Dispatch(mode, {0x0171, 30, replacement.data()})
                && ro::commerce::state.promptId == 0x11223345 && !ro::commerce::Action(reply),
                "a stale alliance reply matched a replacement invitation");
            const std::array<const char*, 6> results{
                "Guilds are already allied.", "Guild alliance invitation was not accepted.",
                "Guild alliance invitation accepted.", "Guild alliance could not be formed.",
                "Your guild has too many alliances.", "Guild alliance request is unavailable.",
            };
            g_windowMgr.ClearChatEvents();
            for (u8 result = 0; result < results.size(); ++result) {
                const std::array<u8, 3> ack{0x73, 1, result};
                const auto before = g_windowMgr.GetChatEvents().size();
                Require(router.Dispatch(mode, {0x0173, 3, ack.data()})
                    && g_windowMgr.GetChatEvents().size() == before + 1
                    && g_windowMgr.GetChatEvents().back().text == results[result],
                    "alliance feedback did not report the selected result");
            }
            const auto before = g_windowMgr.GetChatEvents().size();
            const std::array<u8, 3> unknown{0x73, 1, 6};
            const std::array<u8, 4> oversized{0x73, 1, 2, 0};
            const auto& relations = g_session.m_guildWindow.relations;
            Require(router.Dispatch(mode, {0x0173, 3, unknown.data()})
                && router.Dispatch(mode, {0x0173, 4, oversized.data()})
                && g_windowMgr.GetChatEvents().size() == before
                && relations.size() == 1 && relations.front().id == 91 && relations.front().hostile
                && g_session.m_localGuild.guildId == 7 && ro::commerce::state.promptId == 0x11223345,
                "alliance feedback mutated relations, membership, the active prompt or posted an invalid result");
            receiveInvitation();
        }
        Require(ro::commerce::Action(reply) && ro::commerce::state.promptKind.empty()
                && peer.ReceiveExact(10) == std::vector<u8>{opcode, 1, 0x44, 0x33, 0x22, 0x11, 1, 0, 0, 0},
            "guild acceptance did not send the selected frame");
        Require(!ro::commerce::Action(reply), "duplicate guild reply was accepted");
        receiveInvitation();
        reply.amount = 0;
        Require(ro::commerce::Action(reply) && ro::commerce::state.promptKind.empty()
                && peer.ReceiveExact(10) == std::vector<u8>{opcode, 1, 0x44, 0x33, 0x22, 0x11, 0, 0, 0, 0},
            "guild decline did not send the selected frame");
        Require(SelectSocket(peer.peer.value, true, false, std::chrono::milliseconds(25)) == 0,
            "guild reply emitted extra bytes");
    }
    if (!alliance) {
        receiveInvitation();
        const std::array<u8, 43> affiliation{0x6c, 1, 0x44, 0x33, 0x22, 0x11};
        Require(router.Dispatch(mode, {0x016c, 43, affiliation.data()})
            && g_session.m_localGuild.guildId == reply.target && ro::commerce::state.promptKind.empty(),
            "an accepted affiliation left an obsolete guild invitation open");
        Require(router.Dispatch(mode, {0x016a, 30, invitation.data()}) && ro::commerce::state.promptKind.empty(),
            "a guild invitation reopened after affiliation was established");
    } else {
        receiveInvitation();
        const std::array<u8, 43> affiliation{0x6c, 1, 8};
        Require(router.Dispatch(mode, {0x016c, 43, affiliation.data()})
            && g_session.m_localGuild.guildId == 8 && ro::commerce::state.promptKind.empty(),
            "changing guilds retained a prompt belonging to the prior guild");
    }
    connection->Disconnect();
    g_session.m_localGuild = savedGuild;
    g_session.m_guildWindow = savedWindow;
    ro::commerce::state = savedCommerce;
}

void FriendReplyProductionSendReplay()
{
    SetCase("friend_reply_production_send", "PK46.02", "PK01.02-final-0208-friend-reply",
        "Commerce::Action(prompt friend) -> production CRagConnection::SendPacket");
    const ro::commerce::State savedState = ro::commerce::state;
    ro::commerce::Reset();
    ro::commerce::state.promptKind = "friend";
    ro::commerce::state.promptId = 0x11223344;
    ro::commerce::state.promptChar = 0x55667788;
    ro::commerce::Command reply{};
    reply.action = "prompt";
    reply.from = "friend";
    reply.promptAid = 0x11223344;
    reply.promptCid = 0x55667788;
    reply.amount = 1;
    CRagConnection* const connection = CRagConnection::instance();
    connection->Disconnect();
    Require(!ro::commerce::Action(reply) && ro::commerce::state.promptKind == "friend",
        "failed friend-reply send cleared the pending prompt");

    {
        LoopbackPeer peer(*connection);
        Require(ro::commerce::Action(reply) && ro::commerce::state.promptKind.empty(),
            "successful friend acceptance did not clear the prompt");
        const std::vector<u8> expected{
            0x08, 0x02, 0x44, 0x33, 0x22, 0x11, 0x88, 0x77,
            0x66, 0x55, 0x01, 0x00, 0x00, 0x00
        };
        Require(peer.ReceiveExact(expected.size()) == expected,
            "friend acceptance did not emit the selected 14-byte frame");
    }

    connection->Disconnect();
    ro::commerce::state.promptKind = "friend";
    ro::commerce::state.promptId = 0x01020304;
    ro::commerce::state.promptChar = 0xA1B2C3D4;
    reply.promptAid = 0x01020304;
    reply.promptCid = 0xA1B2C3D4;
    reply.amount = 0;
    {
        LoopbackPeer peer(*connection);
        Require(ro::commerce::Action(reply) && ro::commerce::state.promptKind.empty(),
            "successful friend decline did not clear the prompt");
        const std::vector<u8> expected{
            0x08, 0x02, 0x04, 0x03, 0x02, 0x01, 0xd4, 0xc3,
            0xb2, 0xa1, 0x00, 0x00, 0x00, 0x00
        };
        Require(peer.ReceiveExact(expected.size()) == expected,
            "friend decline did not emit the selected 14-byte frame");
    }
    connection->Disconnect();
    {
        CGameMode mode;
        CGameModePacketRouter router;
        RegisterDefaultGameModePacketHandlers(router);
        LoopbackPeer peer(*connection);
        TestConnection input;
        LoopbackPeer server(input);
        const auto receive = [&](const std::vector<u8>& frame) {
            server.Send(frame);
            WaitKernelPending(input, static_cast<int>(frame.size()));
            Require(ProcessGameModePacketLoop(mode, input, router, 1).packetsDispatched == 1,
                "friend invitation or result did not dispatch");
        };
        std::vector<u8> invitation(34, 0);
        const std::vector<u8> header{7, 2, 9, 0, 0, 0, 10, 0, 0, 0, 'A'};
        std::copy(header.begin(), header.end(), invitation.begin());
        const auto deliver = [&] {
            receive(invitation);
        };
        const auto noTrade = g_session.m_isNoTrade;
        const auto oldFriends = g_session.GetFriendList();
        g_session.ClearFriend();
        g_windowMgr.ClearChatEvents();
        g_session.m_isNoTrade = 0;
        deliver();
        Require(g_windowMgr.m_roomMessageBox && g_windowMgr.m_roomMessageBox->HasCancel()
            && g_windowMgr.m_roomMessageBox->GetText().find("(A)") != std::string::npos,
            "friend invitation did not open the shared confirmation");
        reply.promptAid = 9;
        reply.promptCid = 10;
        invitation[2] = 0;
        deliver();
        Require(ro::commerce::state.promptId == 9, "invalid friend invite replaced the visible prompt");
        invitation[2] = 11;
        deliver();
        Require(ro::commerce::state.promptId == 11 && !ro::commerce::Action(reply),
            "stale reply was applied to the replacement invitation");
        auto* replacement = g_windowMgr.m_roomMessageBox;
        std::vector<u8> result(36, 0);
        result[0] = 9;
        result[1] = 2;
        result[4] = 9;
        result[8] = 10;
        result[12] = 'A';
        receive(result);
        Require(g_session.GetNumFriend() == 1 && g_session.GetFriendList().front().AID == 9
            && g_windowMgr.m_roomMessageBox == replacement && ro::commerce::state.promptId == 11,
            "delayed success did not update its own friend independently of the replacement prompt");
        result[12] = 'B';
        receive(result);
        Require(g_session.GetNumFriend() == 1 && g_session.GetFriendList().front().characterName == "B",
            "a refreshed success duplicated an existing friend identity");
        const auto beforeInvalid = g_windowMgr.GetChatEvents().size();
        result[8] = 12; // Different character claiming the existing name.
        receive(result);
        result[4] = 0;
        result[12] = 'C';
        receive(result);
        Require(g_session.GetNumFriend() == 1 && g_session.GetFriendList().front().characterName == "B"
            && g_windowMgr.GetChatEvents().size() == beforeInvalid,
            "malformed or conflicting 0x0209 success changed the roster or reported success");
        for (const u8 status : {1, 2, 3, 4}) {
            result[2] = status;
            result[12] = status == 2 ? 0 : 'C';
            receive(result);
        }
        Require(g_session.GetNumFriend() == 1 && g_windowMgr.GetChatEvents().size() == beforeInvalid + 3
            && g_windowMgr.m_roomMessageBox == replacement && ro::commerce::state.promptId == 11,
            "friend failures changed membership, replaced the prompt, or lost a known result notice");
        g_session.m_isNoTrade = 1;
        invitation[2] = 12;
        deliver();
        Require(peer.ReceiveExact(14) == std::vector<u8>{8, 2, 12, 0, 0, 0, 10, 0, 0, 0, 0, 0, 0, 0}
            && ro::commerce::state.promptId == 11, "no-trade invitation did not decline independently");
        g_session.m_isNoTrade = noTrade;
        g_windowMgr.m_roomMessageBox->Dismiss(true);
        Require(peer.ReceiveExact(14) == std::vector<u8>{8, 2, 11, 0, 0, 0, 10, 0, 0, 0, 1, 0, 0, 0}
            && ro::commerce::state.promptKind.empty(), "shared prompt did not accept the replacement invitation");
        invitation[2] = 13;
        deliver();
        connection->Disconnect();
        g_windowMgr.m_roomMessageBox->Dismiss(false);
        Require(ro::commerce::state.promptId == 13, "failed shared prompt reply lost the invitation");
        mode.UpdateFriendInvitation();
        Require(g_windowMgr.m_roomMessageBox, "failed shared prompt reply could not be retried");
        mode.CloseFriendInvitation();
        ro::commerce::CloseTransactions();
        reply.promptAid = 13;
        Require(!ro::commerce::Action(reply), "a closed invitation remained actionable");
        g_session.ReplaceFriendList(oldFriends);
        connection->Disconnect();
        g_windowMgr.ClearChatEvents();
    }
    ro::commerce::state = savedState;
    std::cout << "{\"case_id\":\"friend_reply_production_send\",\"contract_id\":\"PK46.02\",\"fixture_id\":\"PK01.02-final-0208-friend-reply\",\"outcome\":\"PASS\",\"assertions\":\"failed send preserves prompt; accept/decline emit 14-byte frames with IDs and answer values\"}" << std::endl;
}

bool ReplaySendGlobalChatMessage(const char* playerName, const std::string& message);

void GlobalChatProductionSendReplay()
{
    SetCase("global_chat_production_send", "PK46.02", "PK01.02-final-global-chat",
        "GameMode global-chat caller -> SendGlobalChatMessage -> production CRagConnection::SendPacket");
    CRagConnection* const connection = CRagConnection::instance();
    connection->Disconnect();
    Require(!ReplaySendGlobalChatMessage("Alice", ""),
        "global chat sender accepted an empty message");
    Require(!ReplaySendGlobalChatMessage("", "hello"),
        "global chat sender accepted an empty player name");
    const std::string oversized(65523, 'x');
    Require(!ReplaySendGlobalChatMessage("Alice", oversized),
        "global chat sender accepted a frame larger than the wire length field");
    Require(!ReplaySendGlobalChatMessage("Alice", "hello"),
        "global chat sender reported success without an open connection");

    const u16 opcode = ro::net::GetActiveMapGameplaySendProfile().globalMessage;
    const std::string payload = "Alice : hello";
    std::vector<u8> expected(4 + payload.size() + 1, 0);
    expected[0] = static_cast<u8>(opcode & 0xff);
    expected[1] = static_cast<u8>(opcode >> 8);
    expected[2] = static_cast<u8>(expected.size() & 0xff);
    expected[3] = static_cast<u8>(expected.size() >> 8);
    std::copy(payload.begin(), payload.end(), expected.begin() + 4);
    {
        LoopbackPeer peer(*connection);
        Require(ReplaySendGlobalChatMessage("Alice", "hello"),
            "valid global chat message was rejected by the production sender");
        Require(peer.ReceiveExact(expected.size()) == expected,
            "global chat sender emitted an incorrect profile opcode or variable frame");
    }
    connection->Disconnect();
    std::cout << "{\"case_id\":\"global_chat_production_send\",\"contract_id\":\"PK46.02\",\"fixture_id\":\"PK01.02-final-global-chat\",\"outcome\":\"PASS\",\"assertions\":\"empty name/message, oversized frame and disconnected send rejected; profile opcode, length, payload and terminator captured\"}" << std::endl;
}

#include "MapReceivePreambleReplay.inc"
#include "MapTransitionLifetimeReplay.inc"
#include "ModeLoopHandoffReplay.inc"
#if RO_ENABLE_QT6_UI && RO_PLATFORM_WINDOWS
#include "PacketOverlayReplayView.inc"
#include "DisconnectChooserRenderReplay.inc"
#include "GmContextRenderReplay.inc"
#endif
#include "CartItemWireFieldsReplay.inc"
#include "InventoryMapEntryReplay.inc"

void MonsterAttackSpeechReplay()
{
    SetCase("monster_attack_speech", "PK45.03", "selected-02e1-monster-speech",
        "packet loop -> monster speech table -> actor bubble and chat event");
    struct Restore {
        std::filesystem::path cwd = std::filesystem::current_path();
        std::filesystem::path temporary = std::filesystem::temp_directory_path()
            / ("ro-monster-speech-" + std::to_string(GetCurrentProcessId()) + "-" + std::to_string(GetTickCount()));
        decltype(g_serviceType) service = g_serviceType;
        int noTalk = g_session.m_isNoTalkMsg;
        int noTalk2 = g_session.m_isNoTalkMsg2;
        bool created = false;

        ~Restore()
        {
            g_serviceType = service;
            g_session.m_isNoTalkMsg = noTalk;
            g_session.m_isNoTalkMsg2 = noTalk2;
            g_windowMgr.ClearChatEvents();
            if (!created) return;
            std::error_code error;
            std::filesystem::current_path(cwd, error);
            std::filesystem::remove(temporary / "MonsterTalkTable.xml", error);
            std::filesystem::remove(temporary, error);
        }
    } restore;

    restore.created = std::filesystem::create_directory(restore.temporary);
    Require(restore.created, "could not create the monster speech fixture directory");
    std::filesystem::current_path(restore.temporary);
    g_serviceType = ServiceKorea;
    const auto encode = [](std::string text) {
        ro::DecodeSourceResourceText(text.data());
        return text;
    };
    const std::array<std::string, 2> choices{"Stay back!", "I am 100% ready."};
    {
        const auto root = encode("enemy_monster_talk_table");
        const auto job = encode("poring");
        const auto attack = encode("attack");
        std::ofstream table("MonsterTalkTable.xml", std::ios::binary);
        table << '<' << root << "><" << job << '>';
        for (const auto& text : choices) {
            table << '<' << attack << ">\t" << encode(text) << "\t</" << attack << '>';
        }
        table << "</" << job << "></" << root << '>';
        Require(static_cast<bool>(table), "could not write the monster speech fixture");
    }

    class Monster final : public CGameActor {
    public:
        int actions = 0;
        void SendMsg(CGameObject*, int message, msgparam_t, msgparam_t, msgparam_t) override
        {
            if (message == 11) ++actions;
        }
    } monster;
    monster.m_gid = 0x100003;
    monster.m_job = 1002;
    CWorld world;
    world.RegisterActor(&monster);
    CGameMode mode;
    mode.m_world = &world;
    mode.m_actorNameList[monster.m_gid].name = "Mossling";
    g_session.m_isNoTalkMsg = 0;
    g_session.m_isNoTalkMsg2 = 0;
    g_windowMgr.ClearChatEvents();
    TestConnection input;
    CGameModePacketRouter router;
    RegisterDefaultGameModePacketHandlers(router);
    const auto receive = [&](u8 actionType) {
        std::vector<u8> packet(33);
        packet[0] = 0xe1;
        packet[1] = 2;
        packet[2] = 3;
        packet[4] = 0x10;
        packet[6] = 4;
        packet[8] = 0x10;
        packet[22] = 12;
        packet[26] = 1;
        packet[28] = actionType;
        Require(input.QueueBytes(packet) && ProcessGameModePacketLoop(mode, input, router, 1).packetsDispatched == 1,
            "monster action did not reach the production packet handler");
    };

    std::srand(17);
    const std::string text = "Mossling : " + choices[static_cast<size_t>(std::rand()) % choices.size()];
    for (int expectedCount : {1, 2}) {
        std::srand(17);
        receive(0);
        const auto& events = g_windowMgr.GetChatEvents();
        Require(monster.actions == expectedCount && monster.GetChatBubbleText() == text
                && events.size() == static_cast<size_t>(expectedCount) && events.back().text == text
                && events.back().color == 0x00fafafa,
            "monster attack lost its decoded speech, hit, or repeated chat notice");
    }

    g_session.m_isNoTalkMsg2 = 1;
    monster.ClearChatBubbleText();
    receive(0);
    Require(!monster.GetChatBubbleText().empty() && g_windowMgr.GetChatEvents().size() == 2 && monster.actions == 3,
        "no-talk setting hid the actor bubble or posted a monster chat notice");

    monster.ClearChatBubbleText();
    monster.m_targetGid = 0x100004;
    receive(0);
    monster.m_targetGid = 0;
    receive(2);
    monster.m_job = 1113;
    receive(0);
    Require(monster.GetChatBubbleText().empty() && g_windowMgr.GetChatEvents().size() == 2 && monster.actions == 6,
        "ineligible or missing-table monster speech interrupted normal action dispatch");
    world.UnregisterActor(&monster);
    std::cout << "{\"case_id\":\"monster_attack_speech\",\"outcome\":\"PASS\"}\n";
}

void SelectedActorActionReplay()
{
    SetCase("selected_actor_action", "PK45.03", "selected-02e1-legacy-008a",
        "CRagConnection -> actor action dispatcher -> damage receiver");
    class ActionPlayer final : public CPlayer {
    public:
        std::vector<std::array<int, 10>> actions;
        std::vector<WBA> hits;
        std::vector<msgparam_t> presentedTotals;
        std::vector<std::array<msgparam_t, 4>> presentation;
        std::vector<std::pair<msgparam_t, msgparam_t>> statuses;
        bool applyActions = false;
        bool applyHits = false;

        void SendMsg(CGameObject* sender, int message, msgparam_t a, msgparam_t b, msgparam_t c) override
        {
            if (message == 11) {
                std::array<int, 10> fields{};
                std::copy_n(reinterpret_cast<const int*>(a), fields.size(), fields.begin());
                actions.push_back(fields);
                if (!applyActions) return;
            } else if (message == 27) {
                hits.push_back(*reinterpret_cast<const WBA*>(a));
                presentedTotals.push_back(b);
                if (!applyHits) return;
            } else if (message == 110) {
                statuses.emplace_back(a, b);
            } else if (message == 88 || message == 89 || message == 92 || message == 95 || message == 127) {
                presentation.push_back({message, a, b, c});
                return;
            }
            CPlayer::SendMsg(sender, message, a, b, c);
        }
    } local, remote;
    local.m_gid = 0x100001u;
    remote.m_gid = 0x100002u;
    remote.m_job = 1;
    remote.m_attackMotion = 0.0f;
    CGameMode mode;
    CWorld world;
    world.m_player = &local;
    world.RegisterActor(&local);
    world.RegisterActor(&remote);
    mode.m_world = &world;
    const u32 oldAid = g_session.m_aid;
    CMode* const oldMode = SkillPacketReplayAccess::Current();
    const int oldModeType = SkillPacketReplayAccess::CurrentType();
    g_session.m_aid = local.m_gid;
    SkillPacketReplayAccess::SetCurrent(&mode);
    CGameModePacketRouter router;
    RegisterDefaultGameModePacketHandlers(router);
    TestConnection connection;
    LoopbackPeer peer(connection);
    const auto receive = [&](const std::vector<u8>& bytes) {
        peer.Send(bytes);
        WaitKernelPending(connection, static_cast<int>(bytes.size()));
        Require(mode.ProcessNetworkUpdate(connection, router, 8, GetTickCount()),
            "action notification interrupted the map connection");
    };
    const auto put = [](std::vector<u8>& bytes, size_t offset, u32 value, int width) {
        for (int i = 0; i < width; ++i) bytes[offset + i] = static_cast<u8>(value >> (8 * i));
    };
    const auto previousCharacterId = g_session.m_gid;
    g_session.m_gid = remote.m_gid;
    auto status = Unhex("960100000000000001");
    put(status, 4, remote.m_gid, 4);
    receive(status);
    Require(remote.statuses.size() == 1 && remote.statuses.back().first == 0
        && local.statuses.empty() && !g_session.IsStatusIconActive(0),
        "a remote map actor sharing the local character ID received a local-only status");
    put(status, 4, local.m_gid, 4);
    receive(status);
    Require(local.statuses.size() == 1 && g_session.IsStatusIconActive(0),
        "selected status icon zero did not activate for the account actor");
    status[8] = 2;
    receive(status);
    status[8] = 0;
    auto oversizedStatus = status;
    oversizedStatus.push_back(0);
    Require(router.Dispatch(mode, {0x0196, 10, oversizedStatus.data()})
        && local.statuses.size() == 1 && g_session.IsStatusIconActive(0),
        "invalid status flag or frame changed the active icon");
    receive(status);
    Require(local.statuses.size() == 2 && local.statuses.back().second == 0 && !g_session.IsStatusIconActive(0),
        "selected status icon zero did not clear");
    g_session.m_gid = previousCharacterId;
    const auto action = [&](u32 source, u32 target, u8 type, int damage, int left, u16 count) {
        std::vector<u8> bytes(33);
        bytes[0] = 0xe1;
        bytes[1] = 2;
        put(bytes, 2, source, 4);
        put(bytes, 6, target, 4);
        put(bytes, 10, 0xf1e2d3c4u, 4);
        put(bytes, 22, static_cast<u32>(damage), 4);
        put(bytes, 26, count, 2);
        bytes[28] = type;
        put(bytes, 29, static_cast<u32>(left), 4);
        return bytes;
    };
    const auto hit = action(local.m_gid, remote.m_gid, 0, 0x12345678, -1, 0xfedc);
    receive({hit.begin(), hit.begin() + 27});
    Require(local.actions.empty(), "partial selected action reached the actor");
    receive({hit.begin() + 27, hit.end()});
    Require(local.actions.size() == 1, "selected action was not delivered to its source");
    const auto& fields = local.actions.back();
    Require(fields[0] == 0x12345678 && fields[1] == -1 && fields[2] == 0
            && static_cast<u32>(fields[3]) == remote.m_gid && static_cast<u32>(fields[4]) == 0xf1e2d3c4u
            && fields[5] == 0xfedc && fields[8] == 1440 && fields[9] == 0,
        "selected action lost damage sign, unsigned count, tick, or attack defaults");

    receive(action(local.m_gid, remote.m_gid, 0, -30000, 0, 1));
    receive(action(0, remote.m_gid, 0, 10, 0, 1));
    receive(action(0x100009u, remote.m_gid, 0, 10, 0, 1));
    Require(local.actions.size() == 1 && remote.actions.empty() && mode.m_runtimeActors.empty(),
        "suppressed damage or an absent source dispatched an action or created an actor");
    auto sit = action(local.m_gid, 0, 2, 0, 0, 0);
    auto stand = action(local.m_gid, 0, 3, 0, 0, 0);
    sit.insert(sit.end(), stand.begin(), stand.end());
    receive(sit);
    Require(local.actions.size() == 3 && local.actions[1][2] == 2 && local.actions[2][2] == 3
            && local.actions[1][9] == 1440 && local.actions[2][9] == 1440,
        "coalesced posture notifications lost order or nonattack delay defaults");

    remote.applyActions = true;
    constexpr int maximumDamage = (std::numeric_limits<int>::max)();
    auto disguisedHit = action(remote.m_gid, u32{0} - local.m_gid, 8, maximumDamage - 1, maximumDamage, 2);
    put(disguisedHit, 14, 240, 4);
    put(disguisedHit, 18, 360, 4);
    receive(disguisedHit);
    Require(remote.actions.size() == 1 && static_cast<u32>(remote.actions.back()[3]) == local.m_gid
            && remote.actions.back()[8] == 240 && remote.actions.back()[9] == 360 && local.hits.size() == 3
            && local.hits[0].damage == (maximumDamage - 1) / 2 && local.hits[2].damage == maximumDamage
            && local.presentedTotals.back() == maximumDamage,
        "disguised target lost its hits or combined damage exceeded the presentation range");

    std::vector<u8> legacy(29);
    legacy[0] = 0x8a;
    put(legacy, 2, local.m_gid, 4);
    put(legacy, 6, remote.m_gid, 4);
    put(legacy, 22, 0x8001, 2);
    put(legacy, 24, 0x8002, 2);
    put(legacy, 27, 0xffff, 2);
    receive(legacy);
    Require(local.actions.size() == 4 && local.actions.back()[0] == -32767
            && local.actions.back()[1] == -1 && local.actions.back()[5] == 0x8002,
        "legacy action lost the signed damage or unsigned count words");

    const auto ordinary = action(local.m_gid, remote.m_gid, 0, 321, 44, 1);
    const auto disguiseCopy = action(u32{0} - local.m_gid, remote.m_gid, 0, -1, -1, 1);
    receive(disguiseCopy);
    Require(local.actions.size() == 5 && local.actions.back()[0] == -1 && local.actions.back()[1] == -1,
        "standalone disguised attacker notification lost the hidden damage words");
    receive(disguiseCopy);
    Require(local.actions.size() == 6, "a second standalone disguise notification was mistaken for a duplicate");
    receive(ordinary);
    receive(disguiseCopy);
    Require(local.actions.size() == 7 && local.actions.back()[0] == 321 && local.actions.back()[1] == 44,
        "the ordered area and SELF copies replayed one action twice");
    auto anotherCopy = disguiseCopy;
    put(anotherCopy, 10, 0xf1e2d3c5u, 4);
    receive(ordinary);
    receive(anotherCopy);
    Require(local.actions.size() == 9 && local.actions.back()[0] == -1,
        "a different action was suppressed as a disguise copy");

    auto disguisedSit = action(u32{0} - local.m_gid, 0, 2, 0, 0, 0);
    put(disguisedSit, 10, 0, 4);
    auto ordinarySit = action(local.m_gid, 0, 2, 0, 0, 0);
    put(ordinarySit, 10, 0, 4);
    ordinarySit.insert(ordinarySit.end(), disguisedSit.begin(), disguisedSit.end());
    receive(ordinarySit);
    Require(local.actions.size() == 10 && local.actions.back()[2] == 2,
        "coalesced disguised posture copies dispatched twice");

    const auto bothDisguised = action(u32{0} - local.m_gid, u32{0} - remote.m_gid, 0, -1, -1, 1);
    receive(ordinary);
    receive(bothDisguised);
    Require(local.actions.size() == 11 && local.actions.back()[0] == 321,
        "a disguised target prevented suppression of the ordered attacker copy");
    receive(bothDisguised);
    Require(local.actions.size() == 12 && local.actions.back()[0] == -1
            && static_cast<u32>(local.actions.back()[3]) == remote.m_gid,
        "standalone attacker copy did not resolve the other disguised actor");

    using Presentation = std::vector<std::array<msgparam_t, 4>>;
    const auto queueOutcome = [&](u8 type, int damage, u16 count, u32 reactionDelay = 360) {
        local.hits.clear();
        local.presentedTotals.clear();
        local.presentation.clear();
        remote.presentation.clear();
        local.SetState(0);
        local.applyHits = true;
        auto packet = action(remote.m_gid, local.m_gid, type, damage, 0, count);
        put(packet, 18, reactionDelay, 4);
        receive(packet);
    };
    const auto deliverOutcome = [&] {
        for (WBA& hit : local.m_willBeAttackedList) hit.time = 0;
        local.ProcessWillBeAttacked();
        Require(local.m_willBeAttackedList.empty(), "action outcome remained queued after delivery");
    };
    const auto effectsEnabled = g_session.m_isEffectOn;
    g_session.m_isEffectOn = 0;
    local.m_isPc = 1;
    g_world.m_actorList.push_back(&remote);

    queueOutcome(4, 60, 3);
    Require(local.hits.size() == 1 && local.hits.front().message == 39 && local.hits.front().damage == 60,
        "single endure attack lost its action type or damage");
    deliverOutcome();
    Require(local.m_baseAction == 0 && local.presentation == Presentation{{88, 60, -1, 14}},
        "single endure attack suppressed its damage number or interrupted the target");

    local.SetState(4);
    const float baseReactionSpeed = local.m_motionSpeed;
    for (const u8 type : {8, 9}) {
        const bool endure = type == 9;
        const float reactionFactor = endure ? 3.0f : 0.5f;
        queueOutcome(type, 120, 3, endure ? 864 : 144);
        const int hitMessage = endure ? 39 : 26;
        Require(local.hits.size() == 3 && local.presentedTotals == std::vector<msgparam_t>{40, 80, 120},
            "multi-hit attack lost its divisions or cumulative total");
        Require(local.hits.front().message == hitMessage && local.m_willBeAttackedList.size() == 3,
            "multi-hit attack lost its initial action type or queued divisions");
        size_t i = 0;
        for (const WBA& hit : local.m_willBeAttackedList) {
            Require(hit.message == 111 && hit.damage == 40
                    && hit.cumulativeDamage == local.presentedTotals[i]
                    && hit.attackedSpeedFactor == reactionFactor && hit.effectLevel == 1
                    && hit.time - local.hits.front().time == i * 200u,
                "queued cumulative hits lost their damage, reaction speed, effect level or spacing");
            ++i;
        }
        deliverOutcome();
        Require(local.presentation == Presentation{{88, 40, -1, 21}, {88, 40, -171, 22},
                    {88, 40, -1, 21}, {88, 80, -171, 22}, {88, 40, -1, 21}, {88, 120, -171, 22}},
            "multi-hit attack lost its individual and cumulative number formats");
        // Both variants run the reaction after message 27 promotes them to 111.
        Require(local.m_baseAction == 48 && (endure
                ? local.m_loopCountOfmotionFinish == reactionFactor
                : local.m_motionSpeed == baseReactionSpeed * reactionFactor),
            "cumulative hits lost the reference reaction pose or timing");
    }

    queueOutcome(10, 70, 2);
    Require(local.hits.size() == 1 && local.hits.front().message == 93 && local.hits.front().effectId1 == 1,
        "critical hit lost its dedicated impact effect");
    deliverOutcome();
    Require(local.m_baseAction == 48, "critical hit lost its player reaction pose");
    Require(local.presentation == Presentation{{88, 70, -256, 16}, {92, 0, 0, 0}},
        "critical hit lost its critical number and sprite commands");

    queueOutcome(11, 0, 1);
    Require(local.hits.size() == 1 && local.hits.front().message == 94,
        "lucky dodge lost its dedicated hit route");
    deliverOutcome();
    Require(local.m_baseAction == 0 && local.presentation == Presentation{{95, 0, 0, 0}},
        "lucky dodge failed to show its own sprite without a hit reaction");

    queueOutcome(0, 0, 1);
    deliverOutcome();
    Require(local.m_baseAction == 0 && local.presentation.empty()
            && remote.presentation == Presentation{{89, static_cast<msgparam_t>(static_cast<int>(0xFFFF0000u)), 0, 0}},
        "ordinary miss failed to reach the attacker with its distinct sprite command");

    queueOutcome(0, (std::numeric_limits<int>::min)(), 1);
    deliverOutcome();
    Require(local.m_baseAction == 0 && local.presentation == Presentation{{88, maximumDamage, 114, 0}},
        "minimum signed damage overflowed while preparing the damage number");

    remote.m_job = 1002;
    for (const u16 status : {19, 104}) {
        std::vector<u8> statusPacket{0x96, 0x01, 0, 0, 0, 0, 0, 0, 1};
        put(statusPacket, 2, status, 2);
        put(statusPacket, 4, local.m_gid, 4);
        receive(statusPacket);
        queueOutcome(0, 0, 1);
        deliverOutcome();
        Require(local.m_baseAction == 0 && local.presentation == Presentation{{127, 0, 0, 0}}
                && remote.presentation.empty(), "active defense status lost the local blocked-hit effect");

        statusPacket.back() = 0;
        receive(statusPacket);
        queueOutcome(0, 0, 1);
        deliverOutcome();
        Require(local.presentation.empty() && remote.presentation == Presentation{{89, -1, 0, 0}},
            "removed defense status continued replacing the ordinary miss command");
    }
    g_world.m_actorList.pop_back();
    g_session.m_isEffectOn = effectsEnabled;

    const auto oldPetStatus = g_session.m_petStatus;
    const int oldSex = g_session.m_sex;
    g_session.m_sex = 1;
    CGameActor petActor;
    petActor.m_gid = 0x100003u;
    world.RegisterActor(&petActor);
    auto& pet = g_session.m_petStatus;
    pet.actorId = petActor.m_gid;
    pet.job = 1002;
    pet.fullness = 50;
    pet.oldFullness = 20;
    pet.relationship = 950;
    local.SetState(0);
    local.m_targetGid = 0;

    const auto seedReaction = [](int roll) {
        for (unsigned int seed = 0; seed < 4096; ++seed) {
            std::srand(seed);
            if (std::rand() % 100 == roll) {
                const int next = std::rand();
                std::srand(seed);
                return next;
            }
        }
        throw std::runtime_error("no test seed for pet reaction roll");
    };

    auto* const output = CRagConnection::instance();
    output->Disconnect();
    {
        LoopbackPeer outbound(*output);
        const auto requireNoReaction = [&] {
            Require(SelectSocket(outbound.peer.value, true, false, std::chrono::milliseconds(25)) == 0,
                "ineligible pet reaction emitted outbound bytes");
        };
        const auto actionsBefore = local.actions.size();
        const int afterSuccess = seedReaction(24);
        receive(ordinary);
        receive(disguiseCopy);
        const std::vector<u8> expected{0xa9, 0x01, 0x24, 0xc4, 0, 0, 0xa9, 0x01, 21, 0, 0, 0};
        Require(outbound.ReceiveExact(expected.size()) == expected && local.actions.size() == actionsBefore + 1,
            "pet attack lost its ordered voice and emotion frames or replayed the disguised pair twice");
        requireNoReaction();
        Require(std::rand() == afterSuccess, "pet attack or its disguise copy consumed extra random draws");

        const int afterFailure = seedReaction(25);
        receive(ordinary);
        requireNoReaction();
        Require(std::rand() == afterFailure, "failed reaction roll did not consume exactly one draw");

        seedReaction(24);
        local.m_targetGid = remote.m_gid;
        receive(ordinary);
        requireNoReaction();
        Require(std::rand() % 100 == 24, "same-target attack consumed a pet reaction roll");
        local.m_targetGid = 0;

        seedReaction(24);
        receive(anotherCopy);
        receive(ordinarySit);
        requireNoReaction();
        Require(std::rand() % 100 == 24, "disguise-only or posture action consumed a pet reaction roll");

        seedReaction(24);
        pet.actorId = 0x100004u;
        receive(ordinary);
        requireNoReaction();
        Require(std::rand() % 100 == 24, "missing pet actor consumed a pet reaction roll");
        pet.actorId = petActor.m_gid;

        seedReaction(24);
        pet.fullness = 0;
        pet.relationship = 500;
        receive(ordinary);
        const std::vector<u8> emotionOnly{0xa9, 0x01, 32, 0, 0, 0};
        Require(outbound.ReceiveExact(emotionOnly.size()) == emotionOnly,
            "lower-intimacy pet reaction lost its emotion when the voice request was suppressed");
        requireNoReaction();
    }
    output->Disconnect();
    seedReaction(24);
    pet.fullness = 50;
    pet.relationship = 950;
    const auto actionsBeforeFailure = local.actions.size();
    receive(ordinary);
    Require(local.actions.size() == actionsBeforeFailure + 1, "failed pet transport suppressed the actor hit");
    world.UnregisterActor(&petActor);
    g_session.m_petStatus = oldPetStatus;
    g_session.m_sex = oldSex;

    connection.Disconnect();
    SkillPacketReplayAccess::Restore(oldMode, oldModeType);
    g_session.m_aid = oldAid;
    std::cout << "{\"case_id\":\"selected_actor_action\",\"outcome\":\"PASS\"}\n";
}

void SelectedLocalMovementReplay()
{
    SetCase("selected_local_movement", "PK45.03", "selected-0087-0088-01ff",
        "CRagConnection -> movement acknowledgement and position correction handlers");
    const u32 oldAid = g_session.m_aid;
    const u32 oldGid = g_session.m_gid;
    const auto oldTime = g_session.GetServerTime();
    const int oldX = g_session.m_playerPosX;
    const int oldY = g_session.m_playerPosY;
    const int oldDir = g_session.m_playerDir;
    auto* const oldAttr = g_world.m_attr;
    auto* const oldPlayer = g_world.m_player;
    CMode* const oldMode = SkillPacketReplayAccess::Current();
    const int oldModeType = SkillPacketReplayAccess::CurrentType();

    C3dAttr attr;
    attr.m_width = 12;
    attr.m_height = 12;
    attr.m_zoom = 10;
    attr.m_cells.resize(144);
    CPlayer player;
    player.m_gid = 0x100001u;
    player.m_speed = 150;
    player.m_isPc = 1;
    CGameMode mode;
    mode.m_world = &g_world;
    g_world.m_attr = &attr;
    g_world.m_player = nullptr;
    SkillPacketReplayAccess::SetCurrent(&mode);
    g_session.m_aid = player.m_gid;
    g_session.m_gid = 0x700001u;
    g_session.SetPlayerPosDir(2, 3, 3);
    CGameModePacketRouter router;
    RegisterDefaultGameModePacketHandlers(router);
    TestConnection connection;
    LoopbackPeer peer(connection);
    const auto receive = [&](const std::vector<u8>& bytes) {
        peer.Send(bytes);
        WaitKernelPending(connection, static_cast<int>(bytes.size()));
        Require(mode.ProcessNetworkUpdate(connection, router, 8, GetTickCount()),
            "movement packet interrupted the map connection");
    };

    constexpr u32 walkTick = 0x76543210u;
    const std::vector<u8> walk{0x87, 0, 0x10, 0x32, 0x54, 0x76, 0, 0x80, 0x30, 0x14, 3, 0x6c};
    receive(walk);
    Require(mode.m_runtimeActors.empty() && g_session.m_playerPosX == 2 && g_session.m_playerPosY == 3,
        "self move acknowledgement before actor creation changed position or spawned a placeholder");
    g_world.m_player = &player;
    // The character record ID is separate from the world actor ID.
    player.m_isWaitingMoveAck = 1;
    receive({walk.begin(), walk.begin() + 8});
    Require(player.m_isWaitingMoveAck && !player.m_isMoving, "partial self move frame applied early");
    receive({walk.begin() + 8, walk.end()});
    Require(!player.m_isWaitingMoveAck && player.m_isMoving && player.m_moveStartTime == walkTick
            && player.m_moveSrcX == 2 && player.m_moveSrcY == 3 && player.m_moveDestX == 5
            && player.m_moveDestY == 3 && g_session.m_playerPosX == 5 && g_session.m_playerDir == 3
            && mode.m_aidList.count(player.m_gid) && !mode.m_aidList.count(g_session.m_gid),
        "self move did not start the path on the canonical player actor");

    player.m_isWaitingMoveAck = 1;
    player.m_isSitting = 1;
    mode.m_lastMoveRequestCellX = 5;
    mode.m_lastMoveRequestCellY = 3;
    mode.m_lastMoveRequestTick = GetTickCount();
    const std::vector<u8> stop{0x88, 0, 1, 0, 0x10, 0, 2, 0, 3, 0};
    auto invalidStop = stop;
    invalidStop[6] = invalidStop[7] = 0xff;
    receive(invalidStop);
    Require(player.m_isWaitingMoveAck && player.m_isMoving,
        "out-of-map correction changed the pending move");
    auto unknownStop = stop;
    unknownStop[2] = 2;
    receive(unknownStop);
    Require(mode.m_runtimeActors.empty() && player.m_isMoving,
        "correction for an absent actor created a placeholder or stopped the player");
    receive(stop);
    Require(!player.m_isWaitingMoveAck && !player.m_isMoving && !player.m_isSitting
            && player.m_path.m_cells.empty() && player.m_moveDestX == 2 && player.m_moveDestY == 3
            && g_session.m_playerPosX == 2 && mode.m_lastMoveRequestCellX == -1
            && mode.m_lastMoveRequestCellY == -1 && !mode.m_lastMoveRequestTick,
        "same-cell stop retained movement, sitting, or stale request state");

    constexpr u32 wrapStart = 0xffffff80u;
    auto wrappedWalk = walk;
    wrappedWalk[2] = 0x80;
    wrappedWalk[3] = wrappedWalk[4] = wrappedWalk[5] = 0xff;
    receive(wrappedWalk);
    Require(player.m_isMoving && player.m_moveStartTime == wrapStart && player.m_moveEndTime < wrapStart,
        "self movement did not retain a path with a wrapped arrival");
    g_session.SetServerTime(wrapStart + 100u + 72u);
    const float startX = player.m_pos.x;
    player.ProcessState();
    Require(player.m_isMoving && player.m_pos.x > startX, "self path did not move before the clock wrapped");
    const float preWrapX = player.m_pos.x;
    g_session.SetServerTime(wrapStart + 200u + 72u);
    player.ProcessState();
    Require(player.m_isMoving && player.m_pos.x > preWrapX && player.m_pos.x < player.m_moveEndPos.x,
        "self path stopped or snapped when the clock wrapped");
    g_session.SetServerTime(player.m_moveEndTime + 72u + 10u);
    player.ProcessState();
    Require(!player.m_isMoving && player.m_pos.x == player.m_moveEndPos.x,
        "self path did not finish at its wrapped deadline");

    auto zeroTickWalk = walk;
    std::fill_n(zeroTickWalk.begin() + 2, 4, 0);
    receive(zeroTickWalk);
    Require(player.m_isMoving && player.m_moveStartTime == 0, "wire tick zero was replaced by the local estimate");
    receive(stop);
    Require(!player.m_isMoving, "position correction did not cancel a path started at tick zero");

    attr.m_cells[4 * attr.m_width + 7] = {8.0f, 8.0f, 8.0f, 8.0f, 1};
    Require(!g_world.IsMapCellWalkable(7, 4), "slide fixture destination must block ordinary walking");
    const auto slide = [](u32 gid) {
        return std::vector<u8>{0xff, 1, static_cast<u8>(gid), static_cast<u8>(gid >> 8),
            static_cast<u8>(gid >> 16), static_cast<u8>(gid >> 24), 7, 0, 4, 0};
    };
    const auto direction = [](u32 gid, u16 head, u8 body) {
        return std::vector<u8>{0x9c, 0, static_cast<u8>(gid), static_cast<u8>(gid >> 8),
            static_cast<u8>(gid >> 16), static_cast<u8>(gid >> 24), static_cast<u8>(head),
            static_cast<u8>(head >> 8), body};
    };
    receive(walk);
    player.m_isWaitingMoveAck = 1;
    const auto walkCells = player.m_path.m_cells.size();
    const auto walkEnd = player.m_moveEndTime;
    const auto expectedSlideHeight = attr.GetHeight(15.0f, -15.0f);
    receive(slide(player.m_gid));
    Require(player.m_pos.x == 15.0f && player.m_pos.z == -15.0f && player.m_pos.y == expectedSlideHeight
            && player.m_isWaitingMoveAck && player.m_isMoving && player.m_moveEndTime == walkEnd
            && player.m_path.m_cells.size() == walkCells && g_session.m_playerPosX == 5,
        "standalone local slide did not preserve the current path and acknowledgement");
    player.m_pos.x = 0.0f;
    receive(slide(u32{0} - player.m_gid));
    Require(player.m_pos.x == 15.0f && player.m_isWaitingMoveAck && mode.m_runtimeActors.empty(),
        "disguised self slide did not resolve to the local actor");

    CPc nearby;
    nearby.m_gid = 0x100010u;
    nearby.m_isPc = 1;
    nearby.m_isSitting = 1;
    nearby.m_baseAction = 16;
    mode.m_runtimeActors.emplace(nearby.m_gid, &nearby);
    g_world.RegisterActor(&nearby);
    receive(slide(nearby.m_gid));
    Require(nearby.m_pos.x == 15.0f && nearby.m_pos.z == -15.0f && nearby.m_pos.y == expectedSlideHeight
            && nearby.m_isSitting && nearby.m_baseAction == 16 && player.m_isWaitingMoveAck,
        "standalone remote slide did not preserve the sitting pose or affected the player");
    receive(slide(0x100020u));
    Require(mode.m_runtimeActors.size() == 1, "slide for a missing actor created a placeholder");
    receive(direction(nearby.m_gid, 2, 6));
    Require(nearby.m_roty == 450.0f && nearby.m_headDir == 2 && nearby.m_isSitting
            && nearby.m_baseAction == 16 && nearby.m_curAction == 18 && nearby.m_curMotion == 2
            && g_session.m_playerDir == 3 && nearby.m_pos.x == 15.0f,
        "remote direction did not update seated facing and head motion independently of position and the player");
    nearby.m_isSitting = 0;
    nearby.m_baseAction = 0;
    receive(direction(nearby.m_gid, 1, 2));
    Require(nearby.m_roty == 270.0f && nearby.m_headDir == 1 && nearby.m_curMotion == 1,
        "remote standing direction did not update its head and body");
    receive(direction(0, 0, 0));
    receive(direction(0x100020u, 1, 7));
    Require(mode.m_runtimeActors.size() == 1 && !mode.m_aidList.count(0) && !mode.m_aidList.count(0x100020u),
        "direction update created presence or actor state for an absent actor ID");
    g_world.UnregisterActor(&nearby);
    mode.m_runtimeActors.erase(nearby.m_gid);

    receive({0xff, 1, 1, 0, 0x10, 0, 7, 0, 4, 0,
        0x88, 0, 1, 0, 0x10, 0, 8, 0, 4, 0});
    Require(g_session.m_playerPosX == 8 && g_session.m_playerPosY == 4
            && player.m_moveDestX == 8 && player.m_moveDestY == 4 && player.m_path.m_cells.empty()
            && !player.m_isWaitingMoveAck,
        "slide followed by position correction did not end at the authoritative cell");
    auto disguisedStop = slide(u32{0} - player.m_gid);
    disguisedStop[0] = 0x88;
    disguisedStop[1] = 0;
    disguisedStop[6] = 3;
    player.m_isWaitingMoveAck = 1;
    receive(disguisedStop);
    Require(g_session.m_playerPosX == 3 && player.m_moveDestX == 3 && !player.m_isWaitingMoveAck
            && mode.m_runtimeActors.empty(), "disguised stop did not reconcile the local actor");

    receive(direction(player.m_gid, 2, 7));
    Require(player.m_roty == 495.0f && player.m_headDir == 2 && g_session.m_playerDir == 7
            && g_session.m_playerPosX == 3 && g_session.m_playerPosY == 4,
        "normal self direction lost body or head values or changed the local cell");
    receive(direction(u32{0} - player.m_gid, 0, 4));
    Require(player.m_roty == 360.0f && player.m_headDir == 0 && g_session.m_playerDir == 4
            && !mode.m_aidList.count(u32{0} - player.m_gid) && mode.m_runtimeActors.empty(),
        "disguised self direction did not update the canonical player actor");
    receive(direction(player.m_gid, 0x1234, 0xff));
    Require(player.m_headDir == 2 && g_session.m_playerDir == 7,
        "out-of-domain direction did not stay within the defensive head and body ranges");

    connection.Disconnect();
    g_pathFinder.SetMap(nullptr);
    g_world.UnregisterActor(&player);
    g_world.m_attr = oldAttr;
    g_world.m_player = oldPlayer;
    SkillPacketReplayAccess::Restore(oldMode, oldModeType);
    g_session.m_aid = oldAid;
    g_session.m_gid = oldGid;
    g_session.SetServerTime(oldTime + 72);
    g_session.SetPlayerPosDir(oldX, oldY, oldDir);
    std::cout << "{\"case_id\":\"selected_local_movement\",\"outcome\":\"PASS\"}\n";
}

void ServerTimeNotificationReplay(bool legacy = false)
{
    using ro::net::MapGameplaySendProfileId;
    const char* fixture = legacy ? "legacy-007e-007f" : "selected-0089-007f";
    const u8 opcode = legacy ? 0x7e : 0x89;
    const size_t tickOffset = legacy ? 2 : 4;
    const size_t frameSize = tickOffset + 4;
    const auto& profile = ro::net::GetActiveMapGameplaySendProfile();
    Require(profile.id == (legacy ? MapGameplaySendProfileId::Legacy : MapGameplaySendProfileId::PacketVer23)
        && profile.tickSend == opcode, "time replay selected the wrong gameplay profile");
    SetCase("server_time_notification", "PK45.03", fixture,
        "SendTimeSyncRequest -> CRagConnection -> production map router and clock");
    CSession clock;
    clock.SetServerTime(0xffff0000u);
    clock.UpdateServerTime(0x00008000u);
    Require(clock.GetServerTime() + 72u - 0x8000u < 1000u,
        "server tick rollover prevented the clock from moving forward");
    for (int sample = 0; sample < 3; ++sample) {
        clock.UpdateServerTime(0xffffc000u);
        Require(clock.GetServerTime() + 72u - 0x8000u < 1000u,
            "a late pre-rollover server tick reset the clock before the fourth sample");
    }
    const u32 beforeOffset = timeGetTime() - clock.GetServerTime();
    clock.UpdateServerTime(0xffffc000u);
    const u32 afterOffset = timeGetTime() - clock.GetServerTime();
    Require(afterOffset - beforeOffset >= 120 && afterOffset - beforeOffset < 170,
        "the fourth late sample did not apply the interpolation correction");

    CRagConnection& connection = *CRagConnection::instance();
    connection.Disconnect();
    LoopbackPeer peer(connection);
    CGameMode mode;
    CGameModePacketRouter router;
    RegisterDefaultGameModePacketHandlers(router);
    for (int sample = 0; sample < 3; ++sample) g_session.RecalcAveragePingTime(6);

    const std::vector<u8> reply{0x7f, 0, 0x78, 0x56, 0x34, 0x12};
    const auto receive = [&](const std::vector<u8>& bytes) {
        peer.Send(bytes);
        WaitKernelPending(PacketStreamReplayAccess::Native(connection), static_cast<int>(bytes.size()));
        Require(mode.ProcessNetworkUpdate(connection, router, 8, GetTickCount()),
            "time notification interrupted the map connection");
    };
    receive({reply.begin(), reply.begin() + 4});
    Require(mode.m_numNotifyTime == 0, "partial time notification advanced the clock");
    receive({reply.begin() + 4, reply.end()});
    Require(mode.m_numNotifyTime == 1 && g_session.GetServerTime() + 72u - 0x12345678u < 1000u
            && !mode.m_receiveSyneRequestTime && g_session.GetAveragePingTime() == 6,
        "unpaired time notification did not initialize the clock without affecting ping");

    const auto expectTimeRequest = [&] {
        const auto captured = peer.ReceiveExact(frameSize);
        const u32 tick = mode.m_syncRequestTime;
        const std::array<u8, 4> tickBytes{static_cast<u8>(tick), static_cast<u8>(tick >> 8),
            static_cast<u8>(tick >> 16), static_cast<u8>(tick >> 24)};
        Require(captured[0] == opcode && captured[1] == 0
            && std::equal(tickBytes.begin(), tickBytes.end(), captured.begin() + tickOffset)
            && SelectSocket(peer.peer.value, true, false, std::chrono::milliseconds(25)) == 0,
            "time request differs from the profile registry");
        return captured;
    };
    Require(mode.SendTimeSyncRequest(true), "could not send time request");
    const auto sent = expectTimeRequest();
    const u64 first = mode.m_syncRequestId;
    mode.m_syncRequestTime = timeGetTime() - 1500;
    Require(!mode.SendTimeSyncRequest(false), "time sync retried before the outstanding request expired");
    mode.m_syncRequestTime = timeGetTime() - 4000;
    Require(mode.SendTimeSyncRequest(false) && mode.m_syncRequestId > first, "time sync did not retry a pending request");
    expectTimeRequest();
    mode.m_syncRequestTime = timeGetTime() - 300;
    receive(reply);
    Require(!mode.m_receiveSyneRequestTime && g_session.GetAveragePingTime() == 6,
        "delayed reply completed the newer request or sampled its timestamp");
    receive(reply);
    Require(mode.m_receiveSyneRequestTime && g_session.GetAveragePingTime() >= 104,
        "current reply did not complete the request and feed its round trip to the rolling average");
    mode.m_syncRequestTime = timeGetTime() - 4000;
    Require(!mode.SendTimeSyncRequest(false), "answered time sync used the three-second retry interval");
    mode.m_syncRequestTime = timeGetTime() - 13000;
    Require(mode.SendTimeSyncRequest(false), "regular time sync did not resume after twelve seconds");
    expectTimeRequest();
    connection.Disconnect();
    Require(connection.ConsumeTimeSyncReply() == 0, "socket close retained pending time-sync replies");
    std::cout << "{\"case_id\":\"server_time_notification\",\"fixture_id\":\"" << fixture
        << "\",\"captured_packet_hex\":\"" << Hex(sent) << "\",\"outcome\":\"PASS\"}\n";
}
#include "InventoryMutationAckReplay.inc"
#include "ItemUseFeedbackReplay.inc"
#include "RecoveryDeltaReplay.inc"
#include "PetLifecycleReplay.inc"
#include "CorpsePacketReplay.inc"

void SelectedActorWalkingAndRemovalReplay()
{
    SetCase("selected_actor_walking_and_removal", "PK45.03", "selected-02ec-0080",
        "CRagConnection -> map router -> actor path and removal");
    C3dAttr attr;
    attr.m_width = 10;
    attr.m_height = 10;
    attr.m_zoom = 10;
    attr.m_cells.resize(100);
    CWorld world;
    world.m_attr = &attr;
    CGameMode mode;
    mode.m_world = &world;
    CMode* const oldMode = SkillPacketReplayAccess::Current();
    const int oldModeType = SkillPacketReplayAccess::CurrentType();
    SkillPacketReplayAccess::SetCurrent(&mode);
    CGameModePacketRouter router;
    RegisterDefaultGameModePacketHandlers(router);
    TestConnection connection;
    LoopbackPeer peer(connection);
    const auto receive = [&](const std::vector<u8>& bytes) {
        peer.Send(bytes);
        WaitKernelPending(connection, static_cast<int>(bytes.size()));
        Require(mode.ProcessNetworkUpdate(connection, router, 8, GetTickCount()),
            "actor movement or removal interrupted the map connection");
    };

    constexpr u32 gid = 0x23456789u;
    constexpr u32 moveTick = 0xffffff20u;
    const auto oldTime = g_session.GetServerTime();
    const bool oldEffects = g_session.m_isEffectOn;
    g_session.m_isEffectOn = true;
    g_session.SetServerTime(moveTick + 72u);
    const std::vector<u8> walk{
        0xec, 0x02, 0, 0x89, 0x67, 0x45, 0x23, 150, 0,   // PC type, GID, speed
        0, 0, 0, 0, 0, 0, 0, 0, 7, 0, 12, 0,            // States, job, hair
        0x34, 0x12, 0x01, 0, 0, 0,                       // 32-bit weapon, bottom accessory
        0x20, 0xff, 0xff, 0xff,                          // Movement tick before rollover
        0, 0, 0, 0, 0, 0, 0, 0, 0, 0,                    // Accessories, palettes, head direction
        0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0,       // Guild, emblem, honor, virtue, PK, sex
        0, 0x80, 0x30, 0x14, 3, 0x88, 5, 5, 90, 0, 0x34, 0x12,
    };
    Require(walk.size() == 67, "selected walking test frame is not 67 bytes");
    receive({walk.begin(), walk.begin() + 46});
    Require(!mode.m_runtimeActors.count(gid), "partial walking frame created an actor");
    receive({walk.begin() + 46, walk.end()});
    auto* actor = dynamic_cast<CPc*>(mode.m_runtimeActors.at(gid));
    Require(actor && actor->m_weapon == 0x11234 && actor->m_shield == 0 && actor->m_charfont == 0x1234,
        "walking entry lost weapon width or font, or invented a shield");
    const auto& path = actor->m_path.m_cells;
    Require(actor->m_isMoving && path.size() == 4 && actor->m_moveStartTime == moveTick
            && actor->m_moveEndTime - moveTick == 450u && path.front().x == 2 && path.front().y == 3
            && path.back().x == 5 && path.back().y == 3 && mode.m_actorPosList.at(gid).x == 2
            && mode.m_actorPosList.at(gid).y == 3 && actor->m_pos.x < actor->m_moveEndPos.x,
        "walking entry did not place the actor at its source and initialize its timed path");
    actor->m_shield = 2101;
    actor->m_roty = 207.0f;
    receive(walk);
    Require(mode.m_runtimeActors.at(gid) == actor && actor->m_shield == 2101 && actor->m_roty == 207.0f,
        "walking re-entry replaced identity or mistook weapon bytes or subcells for appearance fields");

    std::vector<u8> compatibilityWalk(walk.begin(), walk.end() - 2);
    compatibilityWalk[0] = 0x2c;
    compatibilityWalk[60] = 0x6c;
    auto walkingBatch = compatibilityWalk;
    walkingBatch.insert(walkingBatch.end(), walk.begin(), walk.end());
    peer.Send(walkingBatch);
    WaitKernelPending(connection, static_cast<int>(walkingBatch.size()));
    Require(ProcessGameModePacketLoop(mode, connection, router, 1).packetsDispatched == 1
        && mode.m_runtimeActors.at(gid) == actor && actor->m_weapon == 0x11234
        && actor->m_shield == 2101 && actor->m_roty == 207.0f && actor->m_charfont == 0
        && actor->m_isMoving && actor->m_path.m_cells.back().x == 5,
        "022C lost appearance or misread subcell coordinates as facing");
    Require(ProcessGameModePacketLoop(mode, connection, router, 1).packetsDispatched == 1
        && connection.BufferedBytes() == 0 && actor->m_charfont == 0x1234,
        "022C consumed the following selected walking entry");

    {
        struct RestoreTerrain {
            C3dAttr* previous = g_world.m_attr;
            ~RestoreTerrain() { g_world.m_attr = previous; }
        } terrain;
        g_world.m_attr = &attr;
        const auto source = actor->m_moveStartPos;
        const auto destination = actor->m_moveEndPos;
        float previousX = actor->m_pos.x;
        for (const u32 elapsed : {75u, 225u, 375u}) {
            g_session.SetServerTime(moveTick + elapsed + 72u);
            actor->ProcessState();
            const float expectedX = source.x + (destination.x - source.x) * (elapsed / 450.0f);
            Require(actor->m_isMoving && actor->m_pos.x > previousX
                && std::abs(actor->m_pos.x - expectedX) < 1.0f && std::abs(actor->m_pos.z - source.z) < 0.01f
                && actor->m_pathStartCell == static_cast<int>(elapsed / 150u),
                "02EC actor did not interpolate through all three path segments across tick rollover");
            previousX = actor->m_pos.x;
        }
        g_session.SetServerTime(moveTick + 450u + 72u);
        actor->ProcessState();
        Require(!actor->m_isMoving && actor->m_stateId == 0
            && actor->m_pos.x == destination.x && actor->m_pos.z == destination.z,
            "02EC actor did not settle at its destination on arrival");
    }

    auto staleWalk = walk;
    staleWalk[27] = 0x80;
    staleWalk[28] = staleWalk[29] = staleWalk[30] = 0xff;
    g_session.SetServerTime(1072u);
    receive(staleWalk);
    Require(actor->m_isMoving && actor->m_moveStartTime >= 1000u && actor->m_moveStartTime < 1250u,
        "expired remote walk was not rebuilt after rollover");

    {
        CPlayer player;
        player.m_isWaitingMoveAck = 1;
        player.m_moveReqTick = 23;
        mode.m_lastMoveRequestCellX = 4;
        mode.m_lastMoveRequestCellY = 5;
        mode.m_lastMoveRequestTick = 23;
        const int localX = g_session.m_playerPosX;
        const int localY = g_session.m_playerPosY;
        Require(!g_world.m_rootNode.m_child[0], "remote correction requires an isolated scene graph");
        struct RestoreWorld {
            CGameMode& mode;
            CWorld* previousWorld = mode.m_world;
            C3dAttr* previousTerrain = g_world.m_attr;
            CPlayer* previousPlayer = g_world.m_player;
            ~RestoreWorld() {
                g_world.m_attr = previousTerrain;
                g_world.ResetSceneGraph();
                g_world.m_player = previousPlayer;
                mode.m_world = previousWorld;
            }
        } restore{mode};
        mode.m_world = &g_world;
        g_world.m_attr = &attr;
        g_world.m_player = &player;
        g_world.RebuildSceneGraph();
        const auto at = [&](float x, float z) {
            const auto* actors = g_world.GetActorsAtWorldPos(x, z);
            return std::count(actors->begin(), actors->end(), actor);
        };
        const auto stop = [&](u8 x, u8 y) {
            receive({0x88, 0, 0x89, 0x67, 0x45, 0x23, x, 0, y, 0});
            const auto& cell = mode.m_actorPosList.at(gid);
            Require(mode.m_runtimeActors.at(gid) == actor && actor->m_path.m_cells.empty()
                && actor->m_pathStartCell == -1 && !actor->m_isMoving && actor->m_stateId == 0
                && actor->m_moveSrcX == x && actor->m_moveDestX == x
                && actor->m_moveSrcY == y && actor->m_moveDestY == y
                && cell.x == x && cell.y == y && at(actor->m_pos.x, actor->m_pos.z) == 1,
                "remote stop did not clear the walk and register the corrected cell");
            Require(player.m_isWaitingMoveAck && player.m_moveReqTick == 23
                && mode.m_lastMoveRequestCellX == 4 && mode.m_lastMoveRequestCellY == 5
                && mode.m_lastMoveRequestTick == 23
                && g_session.m_playerPosX == localX && g_session.m_playerPosY == localY,
                "remote stop consumed the local movement acknowledgment");
        };
        const auto previousPosition = actor->m_pos;
        Require(at(previousPosition.x, previousPosition.z) == 1, "walking actor had no initial scene leaf");
        stop(5, 3);
        Require(actor->m_pos.x == previousPosition.x && actor->m_pos.z == previousPosition.z,
            "same-cell remote stop changed a centered pose");
        receive(staleWalk);
        Require(actor->m_isMoving, "remote actor did not begin a new walk before the second stop");
        stop(8, 6);
        Require(actor->m_pos.x == 35.0f && actor->m_pos.z == 15.0f
            && at(previousPosition.x, previousPosition.z) == 0,
            "changed-cell remote stop retained a pointer in the previous scene leaf");
    }

    struct Removal { u8 reason; bool hidden; int effect; };
    const Removal removals[]{{0, false, -1}, {2, false, 314}, {3, false, 304},
        {3, true, -1}, {4, false, -1}};
    for (const auto& removal : removals) {
        if (!mode.m_runtimeActors.count(gid)) {
            receive(walk);
            Require(mode.m_runtimeActors.count(gid) != 0, "a fresh walking entry did not restore visibility after removal");
        }
        auto* departing = mode.m_runtimeActors.at(gid);
        const vector3d departurePosition = departing->m_pos;
        if (removal.hidden) departing->m_effectState |= 0x0040;
        const size_t objectsBefore = world.m_gameObjectList.size();
        mode.m_selectedPcTargetGid = gid;
        mode.m_lastPcGid = gid;
        mode.m_lastMonGid = gid;
        mode.m_lastLockOnMonGid = gid;
        mode.m_attackChaseTargetGid = gid;
        mode.m_actorNameReqTimer[gid] = 1;
        const std::vector<u8> vanish{0x80, 0, 0x89, 0x67, 0x45, 0x23, removal.reason};
        auto duplicate = vanish;
        duplicate.insert(duplicate.end(), vanish.begin(), vanish.end());
        receive(duplicate);
        Require(!mode.m_runtimeActors.count(gid) && !world.GetGameActorByAID(gid)
                && !mode.m_actorPosList.count(gid) && !mode.m_aidList.count(gid)
                && !mode.m_actorNameReqTimer.count(gid) && !mode.m_selectedPcTargetGid
                && !mode.m_lastPcGid && !mode.m_lastMonGid && !mode.m_lastLockOnMonGid
                && !mode.m_attackChaseTargetGid,
            "nondeath removal left a walking actor or a target reference behind");
        if (removal.effect >= 0) {
            Require(world.m_gameObjectList.size() == objectsBefore + 2,
                "departure did not create exactly one effect and launcher");
            auto* launcher = dynamic_cast<CDummyEffectLauncher*>(world.m_gameObjectList.back());
            Require(launcher && launcher->m_effectList.size() == 1
                    && launcher->m_effectList.front()->GetEffectType() == removal.effect
                    && launcher->m_pos.x == departurePosition.x && launcher->m_pos.y == departurePosition.y
                    && launcher->m_pos.z == departurePosition.z,
                "departure effect used the wrong ID or position");
        } else {
            Require(world.m_gameObjectList.size() == objectsBefore,
                "out-of-sight, hidden teleport, or refresh emitted a departure effect");
        }
    }
    connection.Disconnect();
    g_pathFinder.SetMap(nullptr);
    world.m_attr = nullptr;
    world.ClearFixedObjects();
    SkillPacketReplayAccess::Restore(oldMode, oldModeType);
    g_session.m_isEffectOn = oldEffects;
    g_session.SetServerTime(oldTime + 72);
    std::cout << "{\"case_id\":\"selected_actor_walking_and_removal\",\"outcome\":\"PASS\"}\n";
}

void CapturedSelectedActorEntryReplay()
{
    SetCase("captured_selected_actor_walk", "PK45.02", "rathena-20080910-02ec",
        "captured remote walk -> production map receiver -> actor appearance and path");
    // Unmodified 67-byte frame from the isolated Prontera observer.
    const std::vector<u8> walk{
        0xec, 0x02, 0x00, 0x72, 0x88, 0x1e, 0x00, 0xf4, 0x01, 0x00, 0x00, 0x00,
        0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x34, 0x12, 0x01,
        0x00, 0x00, 0x00, 0xeb, 0xce, 0x1d, 0x11, 0x00, 0x00, 0x00, 0x00, 0x00,
        0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
        0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x01, 0x25, 0x89, 0x62, 0x74, 0x91,
        0x88, 0x05, 0x05, 0x49, 0x00, 0x07, 0x00,
    };
    constexpr u32 walkerId = 2001010;
    constexpr u32 walkTick = 0x111dceebu;
    C3dAttr attr;
    attr.m_width = attr.m_height = 170;
    attr.m_zoom = 10;
    attr.m_cells.resize(attr.m_width * attr.m_height);
    CWorld world;
    world.m_attr = &attr;
    CGameMode mode;
    mode.m_world = &world;
    CMode* const oldMode = SkillPacketReplayAccess::Current();
    const int oldModeType = SkillPacketReplayAccess::CurrentType();
    SkillPacketReplayAccess::SetCurrent(&mode);
    const auto oldTime = g_session.GetServerTime();
    const u32 oldAccountId = g_session.m_aid;
    const u32 oldCharacterId = g_session.m_gid;
    g_session.m_aid = 2001011;
    g_session.m_gid = 501004;
    g_session.SetServerTime(walkTick + 72u);
    CGameModePacketRouter router;
    RegisterDefaultGameModePacketHandlers(router);
    TestConnection connection;
    LoopbackPeer peer(connection);
    const auto receive = [&](const std::vector<u8>& frame) {
        peer.Send(frame);
        WaitKernelPending(connection, static_cast<int>(frame.size()));
        Require(mode.ProcessNetworkUpdate(connection, router, 8, GetTickCount()) && connection.BufferedBytes() == 0,
            "captured actor frame did not dispatch in full");
    };
    const std::vector<u8> font{0xef, 0x02, 0x72, 0x88, 0x1e, 0x00, 0x02, 0x01};
    receive(font);
    Require(!mode.m_runtimeActors.count(walkerId) && !mode.m_aidList.count(walkerId),
        "font notification created an actor before its entry");
    receive(walk);
    const auto entry = mode.m_runtimeActors.find(walkerId);
    const auto* walker = entry == mode.m_runtimeActors.end() ? nullptr : dynamic_cast<const CPc*>(entry->second);
    Require(walker != nullptr, "captured 02EC did not create the remote player");
    Require(walker->m_weapon == 70196 && walker->m_shield == 0, "captured 02EC changed the full weapon look");
    Require(walker->m_charfont == 7 && walker->m_clevel == 73 && walker->m_speed == 500,
        "captured 02EC lost the font, level or speed");
    receive(font);
    Require(walker->m_charfont == 0x0102 && mode.m_runtimeActors.at(walkerId) == walker,
        "font notification replaced the actor or truncated the font ID");
    Require(walker->m_isMoving && !walker->m_path.m_cells.empty() && walker->m_moveStartTime == walkTick
            && walker->m_path.m_cells.front().x == 150 && walker->m_path.m_cells.front().y == 150
            && walker->m_path.m_cells.back().x == 157 && walker->m_path.m_cells.back().y == 145,
        "captured 02EC lost the selected walking path or timestamp");
    std::cout << "{\"case_id\":\"captured_selected_actor_walk\",\"outcome\":\"PASS\"}\n";

    SetCase("captured_selected_actor_spawn_and_idle", "PK45.02", "rathena-20080910-02ed-02ee",
        "captured actor entry -> production map receiver -> posture and appearance");
    // Unmodified frames for the same fixture character standing and sitting.
    const std::vector<u8> spawn{
        0xed, 0x02, 0x72, 0x88, 0x1e, 0x00, 0x96, 0x00, 0x00, 0x00, 0x00, 0x00,
        0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x34, 0x12, 0x01, 0x00,
        0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
        0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
        0x00, 0x01, 0x25, 0x89, 0x60, 0x05, 0x05, 0x49, 0x00, 0x07, 0x00,
    };
    const std::vector<u8> idle{
        0xee, 0x02, 0x72, 0x88, 0x1e, 0x00, 0x96, 0x00, 0x00, 0x00, 0x00, 0x00,
        0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x34, 0x12, 0x01, 0x00,
        0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
        0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
        0x00, 0x01, 0x25, 0x89, 0x60, 0x05, 0x05, 0x02, 0x49, 0x00, 0x07, 0x00,
    };
    receive({0x80, 0x00, 0x72, 0x88, 0x1e, 0x00, 0});
    Require(!mode.m_runtimeActors.count(walkerId), "out-of-sight removal retained the walking actor");
    receive(font);
    Require(!mode.m_runtimeActors.count(walkerId) && !mode.m_aidList.count(walkerId),
        "late font notification recreated the removed actor");
    receive(spawn);
    const auto spawnEntry = mode.m_runtimeActors.find(walkerId);
    auto* spawned = spawnEntry == mode.m_runtimeActors.end() ? nullptr : dynamic_cast<CPc*>(spawnEntry->second);
    Require(spawned && !spawned->m_isSitting && !spawned->m_isMoving
            && spawned->m_weapon == 70196 && spawned->m_shield == 0
            && spawned->m_clevel == 73 && spawned->m_charfont == 7
            && spawned->m_moveDestX == 150 && spawned->m_moveDestY == 150,
        "captured 02ED failed to establish the standing actor's position or appearance");
    spawned->m_shield = 2101;
    const auto objectCount = world.m_gameObjectList.size();
    receive(idle);
    const auto idleEntry = mode.m_runtimeActors.find(walkerId);
    Require(idleEntry != mode.m_runtimeActors.end() && idleEntry->second == spawned
            && world.m_gameObjectList.size() == objectCount,
        "captured 02EE replaced or duplicated the existing actor");
    Require(spawned->m_isSitting && !spawned->m_isMoving
            && spawned->m_weapon == 70196 && spawned->m_shield == 2101
            && spawned->m_clevel == 73 && spawned->m_charfont == 7
            && spawned->m_moveDestX == 150 && spawned->m_moveDestY == 150,
        "captured 02EE failed to apply the sitting state or preserve the separate shield");
    std::cout << "{\"case_id\":\"captured_selected_actor_spawn_and_idle\",\"outcome\":\"PASS\"}\n";

    SetCase("captured_selected_actor_fallback_entries", "PK45.02", "rathena-20080910-007c-0078",
        "captured fallback entry -> production map receiver -> non-player appearance and position");
    // Unmodified frames for the treasure box before and after observer re-entry.
    const std::vector<u8> fallbackSpawn{
        0x7c, 0x00, 0x05, 0x25, 0xb1, 0x8e, 0x06, 0x96, 0x00, 0x00, 0x00, 0x00,
        0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x2c, 0x05, 0x00,
        0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
        0x00, 0x25, 0xc9, 0x80, 0x00, 0x00,
    };
    const std::vector<u8> fallbackIdle{
        0x78, 0x00, 0x05, 0x25, 0xb1, 0x8e, 0x06, 0x96, 0x00, 0x00, 0x00, 0x00,
        0x00, 0x00, 0x00, 0x2c, 0x05, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
        0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
        0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x25,
        0xc9, 0x80, 0x00, 0x00, 0x00, 0x63, 0x00,
    };
    constexpr u32 treasureId = 110014757;
    const auto treasure = [&]() {
        const auto found = mode.m_runtimeActors.find(treasureId);
        return found == mode.m_runtimeActors.end() ? nullptr : found->second;
    };
    const auto hasTreasureAppearance = [](const CGameActor* actor) {
        return actor && actor->m_job == 1324 && actor->m_objectType == 5 && !actor->m_isPc
            && !actor->m_isMoving && actor->m_xSize == 0 && actor->m_ySize == 0
            && actor->m_speed == 150 && actor->m_moveDestX == 151 && actor->m_moveDestY == 152;
    };
    receive(fallbackSpawn);
    Require(hasTreasureAppearance(treasure()), "captured 007C did not create the non-player model at the selected cell");
    receive({0x80, 0x00, 0x25, 0xb1, 0x8e, 0x06, 0});
    Require(!treasure(), "fallback model survived out-of-sight removal");
    receive(fallbackIdle);
    auto* const reentered = treasure();
    Require(hasTreasureAppearance(reentered) && reentered->m_clevel == 99,
        "captured 0078 did not restore the non-player model, position and level");
    const auto reenteredObjectCount = world.m_gameObjectList.size();
    receive(fallbackIdle);
    Require(treasure() == reentered && world.m_gameObjectList.size() == reenteredObjectCount,
        "duplicate captured 0078 created a second non-player model");
    connection.Disconnect();
    g_pathFinder.SetMap(nullptr);
    world.ClearFixedObjects();
    SkillPacketReplayAccess::Restore(oldMode, oldModeType);
    g_session.m_aid = oldAccountId;
    g_session.m_gid = oldCharacterId;
    g_session.SetServerTime(oldTime + 72);
    std::cout << "{\"case_id\":\"captured_selected_actor_fallback_entries\",\"outcome\":\"PASS\"}\n";
}

#include "ChatWindowStateReplay.inc"
#include "ChatNoticeRoutingReplay.inc"
#include "ui/UIAuctionWnd.h"
#include "ChatNoticeProducerReplay.inc"
#include "ChatPrimaryViewReplay.inc"
#include "ChatPrimarySpeechReplay.inc"
#include "ChatDetachedViewReplay.inc"
#include "ChatBattleOptionsReplay.inc"
#include "ChatScrollBarReplay.inc"
#include "ChatSourceLabelsReplay.inc"
#include "ChatRestoreReplay.inc"
#include "ChatRoomReplay.inc"
#include "ChatRoomAckReplay.inc"
#include "ChatRoomEntryReplay.inc"
#include "ChatRoomSettingsReplay.inc"
#include "ChatRoomActionsReplay.inc"
#include "WhisperReplay.inc"
#include "AutoMessageReplay.inc"
#include "FriendOptionsReplay.inc"
#include "ChatSubmissionReplay.inc"
#include "InventoryItemFieldsReplay.inc"
#include "CartItemLifecycleReplay.inc"
#include "CharacterNameReplay.inc"
#include "RentalItemReplay.inc"
#include "NpcShopTransactionReplay.inc"
#include "NpcClassChangeReplay.inc"
#include "CompassMarkerReplay.inc"
#include "DigitClockReplay.inc"
#include "NpcDialogueActionsReplay.inc"
#include "GuildDepartureReplay.inc"
#include "NpcProgressReplay.inc"
#include "NpcShowEfstReplay.inc"
#include "StatusSummary214Replay.inc"
#include "StatusResourceWidthsReplay.inc"
#include "NotifyEffectReplay.inc"
#include "DevotionReplay.inc"
#include "SpiritCountReplay.inc"
#include "ComboDelayReplay.inc"
#include "BladeStopReplay.inc"
#include "ServerSoundReplay.inc"
#include "Pk24ActorOrderingReplay.inc"
#include "MemoPacketReplay.inc"
#include "MonsterEstimateReplay.inc"
#include "AutoSpellChoiceReplay.inc"
#include "SkillChoiceLifecycleReplay.inc"
#include "StarSkillReplay.inc"
#include "PetFeedActionReplay.inc"
#include "PetFollowWireReplay.inc"

void PairedLoginServicesReplay(std::string_view date, std::string_view port, bool enterWorld)
{
    const bool alternate = date == "20100623";
    Require(alternate || date == "20080910", "unsupported paired login profile");
    Require(!enterWorld || !alternate, "paired world entry requires the selected map-server profile");
    Require(!port.empty() && port.size() <= 5 && port.find_first_not_of("0123456789") == std::string_view::npos,
        "paired login requires a valid loopback port");
    const int loginPort = std::stoi(std::string(port));
    Require(loginPort > 0 && loginPort <= 65535, "paired login requires a valid loopback port");
    g_accountAddr = "127.0.0.1";
    g_accountPort = port;
    g_version = alternate ? 20100623 : 20080910;
    g_serviceType = ServiceAmerica;

    LoginModeReplayAccess mode;
    SkillPacketReplayAccess::Restore(&mode, 0);
    mode.SetLoginPhaseForReplay(CLoginMode::LoginSubMode_Login);
    char username[] = "pk44_packet_probe";
    char password[] = "pk44_game_local";
    mode.SendMsg(CLoginMode::LoginMsg_SetUserId, reinterpret_cast<msgparam_t>(username), 0, 0);
    mode.SendMsg(CLoginMode::LoginMsg_SetPassword, reinterpret_cast<msgparam_t>(password), 0, 0);
    Require(mode.SendMsg(CLoginMode::LoginMsg_RequestConnect, 0, 0, 0) != 0,
        "the login mode rejected the connect action");
    mode.EnterPendingSubModeForReplay();

    const auto pollUntil = [&](auto ready, const char* operation) {
        const auto deadline = Clock::now() + std::chrono::seconds(5);
        while (Clock::now() < deadline) {
            LoginModeReplayAccess::RunPollNetwork(mode);
            if (ready()) return;
            if (!CRagConnection::instance()->IsOpen()) break;
            std::this_thread::sleep_for(std::chrono::milliseconds(10));
        }
        Require(false, std::string(operation) + " did not succeed: " + g_windowMgr.GetLoginStatus());
    };
    pollUntil([&] { return mode.NextSubMode() == CLoginMode::LoginSubMode_ConnectChar; }, "account login");
    mode.EnterPendingSubModeForReplay();
    pollUntil([&] { return mode.NextSubMode() == CLoginMode::LoginSubMode_CharSelect; }, "character entry");
    mode.EnterPendingSubModeForReplay();
    auto* chooser = g_windowMgr.m_selectCharWnd;
    Require(chooser && mode.GetCharCount() == 3, "the actual server roster did not open the chooser");

    const auto indexOf = [&](u32 gid) {
        const auto* start = mode.GetCharInfo();
        const auto* end = start + mode.GetCharCount();
        const auto* entry = std::find_if(start, end, [gid](const auto& row) { return row.GID == gid; });
        Require(entry != end, "the actual server roster omitted a seeded character");
        return static_cast<int>(entry - start);
    };
    constexpr u32 alpha = 501001;
    constexpr u32 beta = 501002;
    if (alternate) {
        pollUntil([&] { return mode.HasCharacterBlock(beta); }, "character block snapshot");
        Require(mode.SendMsg(CLoginMode::LoginMsg_SelectCharacter, indexOf(beta), 0, 0) == 0
            && g_windowMgr.GetLoginStatus().find("Login: this character is blocked until ") == 0,
            "the chooser allowed a character blocked by the actual server");
        Require(mode.CanRenameCharacter(indexOf(alpha)), "the actual server roster did not enable rename");
        mode.confirmRename = true;
        chooser->SetInitialSelection(0);
        mode.requestedRename = "Probe Beta";
        chooser->OnKeyDown('R');
        pollUntil([&] { return g_windowMgr.GetLoginStatus() == "Login: the server rejected the proposed name."; },
            "duplicate-name refusal");
        mode.requestedRename = "Probe Renamed";
        chooser->OnKeyDown('R');
        pollUntil([&] { return g_windowMgr.GetLoginStatus() == "Login: character renamed."; }, "rename commit");
        Require(mode.confirmedRename == "Probe Renamed" && !mode.CanRenameCharacter(indexOf(alpha))
            && std::strncmp(reinterpret_cast<const char*>(mode.GetCharInfo()[indexOf(alpha)].name), "Probe Renamed", 24) == 0,
            "the chooser did not publish the server-confirmed rename");
    } else {
        chooser->OnKeyDown(VK_F5);
        pollUntil([&] { return g_windowMgr.GetLoginStatus() == "Login: character list refreshed."; }, "roster refresh");
        chooser->SetInitialSelection(0);
        chooser->OnKeyDown('M');
        chooser->SetInitialSelection(1);
        chooser->OnKeyDown(VK_RETURN);
        pollUntil([&] { return g_windowMgr.GetLoginStatus() == "Login: character slot moved."; }, "slot swap");
        Require(mode.GetCharInfo()[indexOf(alpha)].CharNum == 1 && mode.GetCharInfo()[indexOf(beta)].CharNum == 0,
            "the authoritative roster did not show the swapped slots");
    }
    if (enterWorld) {
        chooser->SetInitialSelection(1);
        chooser->OnKeyDown(VK_RETURN);
        Require(mode.NextSubMode() == CLoginMode::LoginSubMode_SelectChar,
            "the chooser did not select the moved character for world entry");
        mode.EnterPendingSubModeForReplay();
        pollUntil([&] { return mode.NextSubMode() == CLoginMode::LoginSubMode_ZoneConnect; }, "map endpoint handoff");
        Require(g_session.m_gid == alpha && std::string_view(g_session.m_curMap) == "prontera",
            "the char server supplied the wrong character or map for world entry");
        mode.EnterPendingSubModeForReplay();
        pollUntil([] { return g_modeMgr.GetRequestedModeType() == 1; }, "map authentication");
        Require(!mode.WaitingForZoneEntry() && g_session.m_playerPosX == 150 && g_session.m_playerPosY == 150,
            "map authentication did not publish the configured position and request GameMode");
    }
    CRagConnection::instance()->Disconnect();
    g_windowMgr.RemoveAllWindows();
    SkillPacketReplayAccess::Restore(nullptr, 0);
    std::cout << "{\"case_id\":\"pk44_paired_services\",\"profile\":" << date
        << ",\"world_handoff\":" << (enterWorld ? "true" : "false") << ",\"outcome\":\"PASS\"}\n";
}

int main(int argc,char** argv){try{
#if RO_ENABLE_QT6_UI
    qputenv("QT_QPA_PLATFORM","offscreen");
#ifdef RO_PACKET_QT_PLATFORM_PLUGINS
    if(qEnvironmentVariableIsEmpty("QT_QPA_PLATFORM_PLUGIN_PATH"))
        qputenv("QT_QPA_PLATFORM_PLUGIN_PATH",RO_PACKET_QT_PLATFORM_PLUGINS);
#endif
    // Real acknowledgement failures open chat and measure its text. Supply
    // Qt's font/runtime prerequisites even though this is a packet harness.
    QGuiApplication app(argc,argv);
#else
    (void)argc;(void)argv;
#endif
    Require(CConnection::Startup(),"socket startup failed");
    if (argc > 1 && std::string_view(argv[1]) == "--pk44-paired-services") {
        Require(argc == 4 || (argc == 5 && std::string_view(argv[4]) == "--world"),
            "paired services requires a profile date, login port, and optional --world");
        PairedLoginServicesReplay(argv[2], argv[3], argc == 5);
        CConnection::Cleanup();
        return 0;
    }
#if RO_ENABLE_QT6_UI && RO_PLATFORM_WINDOWS
    if (argc>1 && std::string_view(argv[1])=="--disconnect-chooser-render-only") {
        DisconnectChooserRenderReplay(app);
        CConnection::Cleanup();
        return 0;
    }
#endif
    if (argc > 1 && std::string_view(argv[1]) == "--item-use-22") {
        UseItemProductionSendReplay(ro::net::MapGameplaySendProfileId::PacketVer22);
        CConnection::Cleanup();
        return 0;
    }
    if (argc > 1 && std::string_view(argv[1]) == "--shortcut-20100623") {
        Require(ro::net::GetActivePacketProfile().id == ro::net::PacketVersionId::PacketVer20100623,
            "shortcut fixture did not select its 20100623 profile");
        ShortcutKeyListProductionReplay(0x07d9, 268);
        CConnection::Cleanup();
        return 0;
    }
    if (argc > 1 && (std::string(argv[1]) == "--character-delete-23" || std::string(argv[1]) == "--character-delete-22")) {
        const bool selected = std::string(argv[1]) == "--character-delete-23";
        Require(ro::net::GetActiveCharacterPacketProfile().id ==
            (selected ? ro::net::PacketVersionId::PacketVer23 : ro::net::PacketVersionId::PacketVer22),
            "character deletion fixture did not select its profile");
        LoginCharacterDeletionReplay();
        if (selected) LoginScheduledDeletionReplay();
        CConnection::Cleanup();
        return 0;
    }
    if(argc>1 && std::string(argv[1])=="--pet-lifecycle-only") {PetLifecycleReplay();CConnection::Cleanup();return 0;}
    if(argc>1 && std::string(argv[1])=="--pet-status-22") {PetStatusProfile22Replay();CConnection::Cleanup();return 0;}
    if (argc > 1 && std::string_view(argv[1]) == "--legacy-map-reconnect") {
        MapReconnectAccountEchoReplay(true);
        CConnection::Cleanup();
        return 0;
    }
    if (argc > 1 && std::string_view(argv[1]) == "--world-entry-handoff-only") {
        MapReconnectAccountEchoReplay();
        ModeLoopHandoffReplay();
        MapToLoginModeHandoffReplay();
        MapToLoginModeHandoffReplay({},true);
        CConnection::Cleanup();
        return 0;
    }
    if (argc > 1 && std::string_view(argv[1]) == "--zone-entry-22") {
        LoginZoneServerNotificationReplay(ZoneEntryFixture::PacketVer22);
        CConnection::Cleanup();
        return 0;
    }
    if (argc > 1 && std::string_view(argv[1]) == "--zone-entry-legacy-compact") {
        LoginZoneServerNotificationReplay(ZoneEntryFixture::LegacyCompact);
        CConnection::Cleanup();
        return 0;
    }
    if (argc > 1 && std::string_view(argv[1]) == "--zone-entry-legacy-padded") {
        LoginZoneServerNotificationReplay(ZoneEntryFixture::LegacyPadded);
        CConnection::Cleanup();
        return 0;
    }
    if (argc > 1 && std::string_view(argv[1]) == "--combat-send-22") {
        LockedAttackStopProductionReplay(true);
        SkillTargetProductionSendReplay(true);
        CConnection::Cleanup();
        return 0;
    }
    if (argc > 1 && std::string_view(argv[1]) == "--legacy-skill-input") {
        LegacySkillInputReplay();
        CConnection::Cleanup();
        return 0;
    }
    if (argc > 1 && std::string_view(argv[1]) == "--legacy-item-drop") {
        DropItemProductionReplay(true);
        CConnection::Cleanup();
        return 0;
    }
    if (argc > 1 && std::string_view(argv[1]) == "--legacy-item-and-movement") {
        UseItemProductionSendReplay(ro::net::MapGameplaySendProfileId::Legacy);
        MapMovementProductionSendReplay(true);
        TakeItemProductionSendReplay(true);
        CConnection::Cleanup();
        return 0;
    }
    if (argc > 1 && std::string_view(argv[1]) == "--legacy-character-name") {
        CharacterNameRequestReplyReplay(true);
        CConnection::Cleanup();
        return 0;
    }
    if (argc > 1 && std::string_view(argv[1]) == "--legacy-load-and-skills") {
        SkillUpgradeProductionSendReplay(true);
        WarpSkillSelectionProductionSendReplay(true);
        MapLoadEndAckProductionSendReplay(true);
        CConnection::Cleanup();
        return 0;
    }
    if (argc > 1 && std::string_view(argv[1]) == "--legacy-actor-and-time") {
        ActorNameRequestReplyReplay(true);
        ChangeDirectionProductionSendReplay(true);
        ServerTimeNotificationReplay(true);
        CConnection::Cleanup();
        return 0;
    }
    if (argc > 1 && std::string_view(argv[1]) == "--legacy-ground-skill-text") {
        GroundSkillRequestsReplay(true);
        CConnection::Cleanup();
        return 0;
    }
    if(argc>1 && std::string(argv[1])=="--map-cell-load-only") {MapCellLoadLifecycleReplay();CConnection::Cleanup();return 0;}
    if(argc>1 && std::string(argv[1])=="--standing-resurrection-only") {StandingResurrectionReplay();CConnection::Cleanup();return 0;}
    if(argc>1 && std::string(argv[1])=="--notify-effect-only") {NotifyEffectReplay();CConnection::Cleanup();return 0;}
    if(argc>1 && std::string(argv[1])=="--devotion-only") {DevotionReplay();CConnection::Cleanup();return 0;}
    if(argc>1 && std::string(argv[1])=="--spirit-count-only") {SpiritCountReplay();CConnection::Cleanup();return 0;}
    if(argc>1 && std::string(argv[1])=="--combo-delay-only") {ComboDelayReplay();CConnection::Cleanup();return 0;}
    if(argc>1 && std::string(argv[1])=="--blade-stop-only") {BladeStopReplay();CConnection::Cleanup();return 0;}
    if(argc>1 && std::string(argv[1])=="--server-sound-only") {ServerSoundReplay();CConnection::Cleanup();return 0;}
    if(argc>1 && std::string(argv[1])=="--siege-emblem-only") {SiegeActorEmblemReplay();CConnection::Cleanup();return 0;}
    if(argc>1 && std::string(argv[1])=="--corpse-gr2-native") { CorpseNativePacketReplay();CConnection::Cleanup();return 0; }
    if(argc>1 && std::string(argv[1])=="--gr2-live-native") { CorpseNativePacketReplay(true);CConnection::Cleanup();return 0; }
    if(argc>1 && std::string(argv[1])=="--whisper-only") {WhisperReplay();CConnection::Cleanup();return 0;}
    if(argc>1 && std::string(argv[1])=="--auto-message-only") {AutoMessageReplay();CConnection::Cleanup();return 0;}
    if(argc>1 && std::string(argv[1])=="--chat-submission-only") {ChatSubmissionReplay();CConnection::Cleanup();return 0;}
    if(argc>1 && std::string(argv[1])=="--friend-options-only") {FriendOptionsReplay();CConnection::Cleanup();return 0;}
    if(argc>1 && std::string(argv[1])=="--whisper-preferences-write") {WhisperPreferencesReplay("write");CConnection::Cleanup();return 0;}
    if(argc>1 && std::string(argv[1])=="--whisper-preferences-read") {WhisperPreferencesReplay("read");CConnection::Cleanup();return 0;}
    if(argc>1 && std::string(argv[1])=="--whisper-preferences-defaults") {WhisperPreferencesReplay("defaults");CConnection::Cleanup();return 0;}
    if(argc>1 && std::string(argv[1])=="--chat-room-only") {ChatRoomReplay();ChatRoomAckReplay();ChatRoomEntryReplay();ChatRoomSettingsReplay();ChatRoomActionsReplay();CConnection::Cleanup();return 0;}
    if(argc>1 && std::string(argv[1])=="--chat-restore-only") {ChatWindowRestoreReplay();CConnection::Cleanup();return 0;}
    if(argc>1 && std::string(argv[1])=="--chat-window-write") {ChatWindowSettingsProcess(true);CConnection::Cleanup();return 0;}
    if(argc>1 && std::string(argv[1])=="--chat-window-read") {ChatWindowSettingsProcess(false);CConnection::Cleanup();return 0;}
    if(argc>1 && std::string(argv[1])=="--chat-labels-only") {ChatSourceLabelsReplay();CConnection::Cleanup();return 0;}
    if(argc>1 && std::string(argv[1])=="--chat-scroll-only") {ChatScrollBarReplay();CConnection::Cleanup();return 0;}
    if(argc>1 && std::string(argv[1])=="--chat-options-only") {ChatBattleOptionsReplay();CConnection::Cleanup();return 0;}
    if(argc>1 && std::string(argv[1])=="--chat-options-write") {ChatBattleOptionsSettingsProcess(true);CConnection::Cleanup();return 0;}
    if(argc>1 && std::string(argv[1])=="--chat-options-read") {ChatBattleOptionsSettingsProcess(false);CConnection::Cleanup();return 0;}
    if(argc>1 && std::string(argv[1])=="--chat-detached-only") { ChatDetachedViewReplay(); CConnection::Cleanup();return 0; }
    if(argc>1 && std::string(argv[1])=="--chat-primary-only") { ChatPrimaryViewReplay(); ChatPrimarySpeechReplay(); CConnection::Cleanup();return 0; }
    if(argc>1 && std::string(argv[1])=="--chat-notice-only") {
        ChatNoticeRoutingReplay();
        ChatNoticeProducerReplay();
        AuctionResultNoticeReplay();
        CashShopReplay();
        AuctionSearchSnapshotReplay();
        MvpRewardReplay();
        LegacyRankingReplay();
        PvpRankReplay();
        PvpPointsReplay();
        MannerAndColoredNoticeReplay();
        BattlegroundStateReplay();
        BattlegroundChatReplay();
        InstanceStatusReplay();
        CConnection::Cleanup();
        return 0;
    }
    if(argc>1 && std::string(argv[1])=="--chat-state-only") { ChatWindowStateReplay();CConnection::Cleanup();return 0; }
    if(argc>1 && std::string(argv[1])=="--corpse-only") { CorpsePacketReplay();CConnection::Cleanup();return 0; }
    if(argc>1 && std::string(argv[1])=="--npc-class-change-only") { NpcClassChangeReplay();CConnection::Cleanup();return 0; }
    if(argc>1 && std::string(argv[1])=="--compass-only") { CompassMarkerReplay();CConnection::Cleanup();return 0; }
    if (argc > 1 && std::string_view(argv[1]) == "--gm-player-context-only") {
        GmPlayerContextReplay();
#if RO_ENABLE_QT6_UI && RO_PLATFORM_WINDOWS
        GmContextRenderReplay(app);
#endif
        CConnection::Cleanup();
        return 0;
    }
    if(argc>1 && std::string(argv[1])=="--digit-clock-only") { DigitClockReplay();CConnection::Cleanup();return 0; }
    if (argc > 1 && std::string_view(argv[1]) == "--digit-clock-render") {
        Require(argc == 3, "digit clock render requires the path to data.grf");
        DigitClockRenderReplay(argv[2]);
        CConnection::Cleanup();
        return 0;
    }
    if(argc>1 && std::string(argv[1])=="--login-notify-error-only") { LoginNotifyErrorReplay();CConnection::Cleanup();return 0; }
    if(argc>1 && std::string(argv[1])=="--guild-member-presence-only") { GuildMemberLoginNoticeReplay();CConnection::Cleanup();return 0; }
    if(argc>1 && std::string(argv[1])=="--guild-join-presence-only") { GuildJoinPresenceReplay();CConnection::Cleanup();return 0; }
    if(argc>1 && std::string(argv[1])=="--npc-dialogue-actions-only") { NpcDialogueActionsReplay();CConnection::Cleanup();return 0; }
    if(argc>1 && std::string(argv[1])=="--guild-departure-only") { GuildDepartureReplay();CConnection::Cleanup();return 0; }
    if(argc>1 && std::string(argv[1])=="--npc-progress-only") { NpcProgressReplay();CConnection::Cleanup();return 0; }
    if(argc>1 && std::string(argv[1])=="--npc-show-efst-only") { NpcShowEfstReplay();CConnection::Cleanup();return 0; }
    if(argc>1 && std::string(argv[1])=="--status-summary-0214-only") { StatusSummary214Replay();CConnection::Cleanup();return 0; }
    if(argc>1 && std::string(argv[1])=="--status-resource-widths-only") { StatusResourceWidthsReplay();CConnection::Cleanup();return 0; }
    if(argc>1 && std::string(argv[1])=="--actor-resource-ordering-only") { Pk24ActorOrderingReplay();CConnection::Cleanup();return 0; }
    if(argc>1 && std::string(argv[1])=="--memo-result-only") { MemoPacketReplay();CConnection::Cleanup();return 0; }
    if(argc>1 && std::string(argv[1])=="--monster-estimate-only") { MonsterEstimateReplay();CConnection::Cleanup();return 0; }
    if(argc>1 && std::string(argv[1])=="--autospell-choice-only") { AutoSpellChoiceProductionReplay();CConnection::Cleanup();return 0; }
    if(argc>1 && std::string(argv[1])=="--skill-choice-lifecycle-only") { SkillChoiceLifecycleProductionReplay();CConnection::Cleanup();return 0; }
    if(argc>1 && std::string(argv[1])=="--star-skill-only") { StarSkillProductionReplay();CConnection::Cleanup();return 0; }
    if(argc>1 && std::string(argv[1])=="--pet-feed-action-only") { PetFeedActionReplay();CConnection::Cleanup();return 0; }
    if(argc>1 && std::string(argv[1])=="--monster-attack-speech-only") { MonsterAttackSpeechReplay();CConnection::Cleanup();return 0; }
    if(argc>1 && std::string(argv[1])=="--return-character-select-only") { LoginCharacterServerEntryRequestReplay(true);CConnection::Cleanup();return 0; }
    if(argc>1 && std::string(argv[1])=="--pet-follow-wire-only") { PetFollowWireReplay();CConnection::Cleanup();return 0; }
    if (argc > 1 && std::string(argv[1]) == "--npc-show-efst-map-exit") {
        // OnExit clears process-wide windows and session state.
        NpcShowEfstMapExitReplay();
        CConnection::Cleanup();
        return 0;
    }
    NpcShopTransactionReplay();
        NpcShopConnectionLossReplay();
    MapMovementProductionSendReplay();
    UseItemProductionSendReplay();
    DropItemProductionReplay();
    EquipmentProductionSendReplay();
    SkillTargetProductionSendReplay();
    TakeItemProductionSendReplay();
    ChangeDirectionProductionSendReplay();
    CartOffProductionSendReplay();
    NpcCloseDialogProductionSendReplay();
    StatusIncreaseProductionSendReplay();
    NpcNextProductionSendReplay();
    NpcInputNumberProductionSendReplay();
    NpcInputStringProductionSendReplay();
    NpcContactProductionSendReplay();
    NpcMenuSelectionProductionSendReplay();
    ReturnToSavePointProductionSendReplay();
    IdentifyItemCancelProductionSendReplay();
    IdentifyItemSelectionProductionSendReplay();
    ShortcutKeyListProductionReplay();
    ShortcutSlotUpdateProductionSendReplay();
    InspectPlayerEquipmentProductionSendReplay();
    GmPlayerContextReplay();
    AddFriendRequestProductionSendReplay();
        GuildRelationsAndMenuReplay();
        GuildSummaryAndRosterReplay();
        GuildRankAndDisbandReplay();
        GuildWindowSnapshotsReplay();
        GuildInfoRefreshProductionSendReplay();
    GuildInviteProductionSendReplay();
    RejectWhisperProductionSendReplay();
    TradeRequestProductionSendReplay();
    TradeLockProductionSendReplay();
    TradeAcceptDeclineProductionSendReplay();
    TradeCommitProductionSendReplay();
    TradeCancelProductionSendReplay();
    TradeNegativePeerOfferReplay();
    TradeAddItemProductionSendReplay();
    WarpSkillSelectionProductionSendReplay();
    CloseVendingProductionSendReplay();
    VendingPurchaseProductionSendReplay();
    ExitToWindowsProductionSendReplay();
    CartTransferProductionSendReplay();
    ChangeCartProductionSendReplay();
#if RO_ENABLE_QT6_UI
    GuildEmblemProductionReplay();
    GuildAdminProductionSendReplay();
#endif
    GuildCreationProductionSendReplay();
    GuildRelationProductionSendReplay();
    GuildReplyProductionSendReplay();
    GuildReplyProductionSendReplay(true);
    FriendReplyProductionSendReplay();
    GlobalChatProductionSendReplay();
    MailComposerProductionSendReplay();
    MailSendProductionReplay();
    MailResultProductionReceiveReplay();
    MailDraftAttachmentProductionReplay();
    MailInboxProductionReplay();
    StorageCloseProductionSendReplay();
    StorageTransferProductionReplay();
    AttackChaseProductionReplay();
    ActionFailureProductionReceiveReplay();
    PartyInviteProductionSendReplay();
    PartyInviteReplyProductionSendReplay();
    PartyItemPickupProductionReplay();
    PartyInviteChatProductionReplay();
    QuestSnapshotProductionReplay();
    QuestIncrementalProductionReplay();
    QuestWindowProductionReplay();
    QuestReconnectProductionReplay();
    PartyCreateProductionSendReplay();
    PartyOptionChangeProductionSendReplay();
    PartyDisbandProductionSendReplay();
    PartyInviteResultProductionReceiveReplay();
    PartyOptionChangeResultProductionReceiveReplay();
    UnequipAcknowledgementCorrelationReplay();
    PartyMemberRemovedProductionReceiveReplay();
    MapLoadEndAckProductionSendReplay();
    Require(ro::net::GetPacketSize(0x006c)==3,"0x006c fixed receive size differs from active client table");
    Require(ro::net::GetPacketSize(0x01a2)==35,"active 20080910 pet status receive size must be 35 bytes");
    Require(ro::net::GetPacketSize(0x018b)==4,"0x018b disconnect acknowledgement size differs from contract");
    Require(ro::net::GetPacketSize(0x8482)==0 && ro::net::GetPacketSize(0x8483)==0,
        "fake raw account-ID prefix identities remain registered as opcodes");
    const std::vector<u8> fixed{0x6c,0x00,0x00}; // opaque length sample: map registry clif_packetdb.hpp line 18
    {
        std::vector<u8> petStatus{0xa2,0x01,'P'};petStatus.insert(petStatus.end(),23,0);
        petStatus.insert(petStatus.end(),{0,10,0,20,0,30,0,0x34,0x12});
        std::vector<u8> coalesced=petStatus;coalesced.insert(coalesced.end(),fixed.begin(),fixed.end());
        SetCase("pet_status_35_byte_followed_by_fixed_packet");TestConnection c;LoopbackPeer peer(c);peer.Send(coalesced);WaitKernelPending(c,static_cast<int>(coalesced.size()));
        const auto actualPet=ReadOne(c);Require(actualPet==petStatus,"production framing changed the selected 35-byte pet status frame");
        Require(c.BufferedBytes()==static_cast<int>(fixed.size()),"35-byte pet frame did not leave the following fixed frame aligned");
        const auto actualNext=ReadOne(c);Require(actualNext==fixed&&c.BufferedBytes()==0,"fixed frame following pet status was lost or misaligned");
        std::cout<<"{\"case_id\":\"pet_status_35_byte_followed_by_fixed_packet\",\"contract_id\":\"PK07.PET-STATUS\",\"fixture_id\":\"PK07-01a2-selected-20080910-fields\",\"production_entry\":\"CRagConnection::Connect/RecvPacket -> TryReadPacket\",\"pet_frame_hex\":\""<<Hex(actualPet)<<"\",\"pet_frame_size\":"<<actualPet.size()<<",\"following_frame_hex\":\""<<Hex(actualNext)<<"\",\"following_frame_size\":"<<actualNext.size()<<",\"queue_empty\":"<<(c.BufferedBytes()==0?"true":"false")<<",\"outcome\":\"PASS\"}\n";
    }
    const std::vector<u8> variable{0x69,0x00,0x06,0x00,0x11,0x22}; // variable framing only
    FixedEveryBoundary(fixed);FixedCoalesced(fixed);VariableEveryBoundary(variable,fixed);
    RejectUnframedInput({0xff,0xff},fixed,"unknown_opcode_closes_without_rescan",CRagConnection::ReceiveError::UnknownOpcode);
    RejectFragmentedUnframedInput({0xff},{0xff,0x6c,0x00,0x00},"unknown_opcode_fragmented_header_closes_without_rescan",CRagConnection::ReceiveError::UnknownOpcode);
    RejectUnframedInput({0x69,0x00,0x03,0x00},fixed,"undersized_variable_closes_without_rescan",CRagConnection::ReceiveError::InvalidVariableLength);
    RejectUnframedInput({0x69,0x00,0x00,0x80},fixed,"oversized_variable_closes_without_rescan",CRagConnection::ReceiveError::InvalidVariableLength);
    RejectFragmentedUnframedInput({0x69,0x00,0x03},{0x00,0x6c,0x00,0x00},"undersized_variable_fragmented_header_closes_without_rescan",CRagConnection::ReceiveError::InvalidVariableLength);
    ProtocolErrorReconnectReset(fixed);
    EofCase(fixed,0,"eof_empty",kFixedFixture,kFixedSha);EofCase(fixed,1,"eof_partial_fixed_header",kFixedFixture,kFixedSha);
    EofCase(variable,5,"eof_partial_variable_body",kVariableFixture,kVariableSha);
    ProductionRouterDispatchReplay();
    PartyRosterReplacementReplay();
    PetStatusReplay();
    PetLifecycleReplay();
    DisconnectAckEveryBoundaryReplay();
    DisconnectAckRefusalDispatchReplay(PendingDisconnectAction::ReturnToCharSelect,"disconnect_ack_refuses_return_to_char_select");
    DisconnectAckRefusalDispatchReplay(PendingDisconnectAction::ExitToWindows,"disconnect_ack_refuses_exit_to_windows");
    OutboundTransportCapture(fixed);
    GroundSkillRequestsReplay();
    ActionRequestBuilderReplay();
    LockedAttackStopProductionReplay();
    DisconnectAckDecisionReplay();
    LoginStatusPrecedenceReplay();
    DisconnectTimeoutFallbackReplay();
    DisconnectRequestReplay();
    DisconnectChooserActivationReplay();
    ProductionDisconnectAckEofReplay();
    {SetCase("production_reconnect_reset");TestConnection c;{LoopbackPeer p(c);p.Send({0x6c});PumpUntilBuffered(c,1);}c.Disconnect();Require(!c.IsOpen()&&c.BufferedBytes()==0,"disconnect failed to clear receive queue");{LoopbackPeer p(c);p.Send(fixed);auto out=PumpUntilPacket(c);Require(out==fixed,"production reconnect failed after disconnect");VerifyRoute(out,0x006c);Report("production_reconnect_reset",kFixedFixture,kFixedSha,{fixed},Hex(fixed),Hex(out),0,c.BufferedBytes(),c);}}
    ProductionAcceptedExitAckReplay();
    LoginRefusalResultMappingReplay();
    LoginNotifyErrorReplay();
    LoginDisconnectResultReplay();
    LoginUnsolicitedOtpResultReplay();
    LoginAcceptReplyReplay();
    LoginAcceptCharacterListReplay();
    LoginSelectCharacterRequestReplay();
#if RO_PLATFORM_WINDOWS
    LoginCharacterControlsReplay();
#endif
    LoginSelectCharacterRejectInvalidIndexReplay();
    LoginCreateCharacterRequestReplay();
    LoginAccountRequestReplay();
    LoginAccountAuxRequestReplay(true);
    LoginAccountAuxRequestReplay(false);
    Login4AccountRequestReplay();
    LoginConnectInfoGateReplay();
    LoginCharacterServerEntryRequestReplay();
    RawAccountIdPrefixBoundaryReplay();
    LoginCharacterRefusalReplay();
    LoginZoneServerNotificationReplay();
    LoginCharacterCreationRefusalReplay();
    LoginCharacterDeletionReplay();
    LoginScheduledDeletionReplay();
    LoginPasswordHashChallengeReplay();
    LoginPollTransientStatusReplay();
    LoginCharConnectionFailureReplay();
    Login3ClientInfoHashRequestReplay();
    ElementalSnapshotReplay();
    RelationshipNoticeReplay();
    AdoptionConsentReplay();
    SocialNoticeReplay();
    FriendRemovalReplay();
    PrivacyConfigurationReplay();
    CompanionIdentityReplay();
    CompanionCommandReplay();
        PlayerSkillListSnapshotReplay();
        CompanionSkillListReplay();
    LocalizedSystemNoticeReplay();
    PendingCompanionActorSkillReplay();
    MapCellUpdateReplay();
    MapTypePropertyReplay();
    CompanionTargetReplay();
    CompanionSummonReplay();
    GuildMemberLoginNoticeReplay();
    GuildJoinPresenceReplay();
    PartyMarkerGameModeExitReplay();
    SelectedInventoryCartRouteIsolationReplay();
    MapReceivePreambleReplay();
    MapTransitionLifetimeReplay();
    MapReconnectAccountEchoReplay();
    MapDisconnectTerminalOrderReplay();
    StandingResurrectionReplay();
    SiegeActorEmblemReplay();
    ModeLoopHandoffReplay();
    MapToLoginModeHandoffReplay();
    CartItemWireFieldsReplay();
    StorageSnapshotReplay();
    InactiveStoragePasswordReplay();
    InventoryMapEntryReplay();
    InventoryMutationAckReplay();
    ItemUseFeedbackReplay();
    RecoveryDeltaReplay();
    InventoryItemFieldsReplay();
    InventorySnapshotGestureReplay();
    ItemCompositionResultReplay();
    ItemRefineResultReplay();
    ProductionResultReplay();
    ProductionSelectionReplay();
    WeaponRefineSelectionReplay();
    ItemRepairSelectionReplay();
    CookingSelectionReplay();
    CartStackDeltaReplay();
    CartClearContentsReplay();
    CartActorPresenceReplay();
    CharacterNameReplyIsolationReplay();
    ActorNameRequestReplyReplay();
    CharacterNameRequestReplyReplay();
    RentalItemPacketReplay();
    CorpsePacketReplay();
    SelectedActorWalkingAndRemovalReplay();
    CapturedSelectedActorEntryReplay();
    ChatWindowStateReplay();
    ChatNoticeRoutingReplay();
    ChatNoticeProducerReplay();
    DigitClockReplay();
    AuctionResultNoticeReplay();
    CashShopReplay();
    AuctionSearchSnapshotReplay();
    SpecialItemObtainReplay();
    MvpRewardReplay();
    LegacyRankingReplay();
    PvpRankReplay();
    PvpPointsReplay();
    MannerAndColoredNoticeReplay();
    BattlegroundStateReplay();
    BattlegroundChatReplay();
    InstanceStatusReplay();
    ChatPrimaryViewReplay();
    ChatPrimarySpeechReplay();
    ChatDetachedViewReplay();
    ChatBattleOptionsReplay();
    ChatScrollBarReplay();
    ChatSourceLabelsReplay();
    ChatWindowRestoreReplay();
    ChatRoomReplay();
    ChatRoomAckReplay();
    ChatRoomEntryReplay();
    ChatRoomSettingsReplay();
    ChatRoomActionsReplay();
    WhisperReplay();
    AutoMessageReplay();
    FriendOptionsReplay();
    ChatSubmissionReplay();
    MapCellLoadLifecycleReplay();
    SkillUpgradeProductionSendReplay();
    SelectedLocalMovementReplay();
    SelectedActorActionReplay();
    ServerTimeNotificationReplay();
    CConnection::Cleanup();std::cout<<"PASS packet stream replay: framing, production router/update loop, disconnect acknowledgement, request bytes, timeout boundaries, EOF drain and reconnect\n";return 0;
}catch(const std::exception& e){CConnection::Cleanup();std::cerr<<"{\"case_id\":\""<<JsonEscape(g_currentCase)<<"\",\"stage\":\""<<JsonEscape(g_currentStage)<<"\",\"fixture_id\":\""<<JsonEscape(g_currentFixture)<<"\",\"production_entry\":\""<<JsonEscape(g_currentProductionEntry)<<"\","<<ConfiguredSourceProvenanceJson()<<",\"invocation_count\":"<<g_recvInvocations<<",\"expected_packet_hex\":null,\"actual_packet_hex\":null,\"expected_queue_remainder\":null,\"actual_queue_remainder\":null,\"outcome\":\"FAIL\",\"error\":\""<<JsonEscape(e.what())<<"\"}\n";return 1;}}
