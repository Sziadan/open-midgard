#pragma once
//===========================================================================
// Connection.h  –  TCP connection classes
// Clean C++17 rewrite.
//===========================================================================
#if defined(_WIN32) || RO_PLATFORM_WINDOWS
#include <winsock2.h>
#include <ws2tcpip.h>
#else
#include <arpa/inet.h>
#include <netdb.h>
#include <netinet/in.h>
#include <sys/select.h>
#include <sys/socket.h>
#include <unistd.h>

using SOCKET = int;

#ifndef INVALID_SOCKET
#define INVALID_SOCKET (-1)
#endif

#ifndef SOCKET_ERROR
#define SOCKET_ERROR (-1)
#endif
#endif

#include "Types.h"
#include "PacketQueue.h"
#include <optional>
#include <string>
#include <vector>

//===========================================================================
// CConnection  –  Base TCP socket wrapper
//===========================================================================
class CConnection
{
public:
    CConnection();
    virtual ~CConnection();

    static bool Startup();
    static void Cleanup();

    bool Connect(const char* ip, int port);
    void Disconnect();
    bool IsOpen() const { return m_socket != INVALID_SOCKET; }
    // Human-readable reason for the last Connect() failure (empty after success).
    const char* GetLastConnectError() const { return m_lastConnectError; }
    
    int  Send(const char* buf, int len);
    int  Recv(char* buf, int len, bool peek = false);

protected:
    virtual void OnConnect() {}
    virtual void OnClose() {}

    int FlushSendQueue();

    SOCKET       m_socket;
    sockaddr_in  m_addr;
    u8           m_bBlock;
    u32          m_dwTime;
    char         m_lastConnectError[192] = {};
    CPacketQueue m_sendQueue;
    CPacketQueue m_recvQueue;
    CPacketQueue m_blockQueue;
};

//===========================================================================
// CRagConnection  –  Ragnarok-protocol layer
//===========================================================================
class CRagConnection : public CConnection
{
public:
    enum class ReceiveError : u8 {
        None,
        UnknownOpcode,
        InvalidVariableLength,
        AccountIdEchoMismatch,
    };

    CRagConnection();
    virtual ~CRagConnection() override;

    static CRagConnection* instance();

    bool RecvPacket(std::vector<u8>& outPacket);
    // Borrowed only until the next receive/queue mutation. A raw account
    // echo is not part of the framed packet stream.
    const CPacketQueue* BufferedPackets() const {
        return m_waitingForRawAccountIdEcho ? nullptr : &m_recvQueue;
    }
    ReceiveError GetLastReceiveError() const { return m_lastReceiveError; }
    // Send a fully assembled packet (data includes the 2-byte PacketType header).
    bool SendPacket(const char* data, int len);
    struct WhisperReply {
        std::string target;
        std::string text;
    };
    void RecordWhisperRequest(const std::string& target, const std::string& text);
    std::optional<WhisperReply> ConsumeWhisperReply();
    u64 RecordTimeSyncRequest() { return ++m_timeSyncRequestsSent; }
    u64 ConsumeTimeSyncReply();
    bool SendPetCaptureRequest(u32 targetGid);
    bool IsWaitingForPetCaptureResult() const { return m_waitingForPetCaptureResult; }
    bool ConsumePetCaptureResult();
    bool RecvPacket(char* buffer);
    bool ExpectRawAccountIdEcho(u32 expectedAccountId, bool allowZoneRefusal = false);
    void SetCharacterCreationReplySize(u16 size) { m_characterCreationReplySize = size; }

protected:
    void OnConnect() override;
    void OnClose() override;

private:
    friend struct PacketStreamReplayAccess;
    bool m_waitingForRawAccountIdEcho = false;
    bool m_allowZoneRefusalBeforeRawEcho = false;
    bool m_waitingForPetCaptureResult = false;
    u64 m_timeSyncRequestsSent = 0;
    u64 m_timeSyncRepliesReceived = 0;
    u64 m_pendingWhisperReplies = 0;
    WhisperReply m_whisperReply;
    u32 m_expectedRawAccountIdEcho = 0;
    u16 m_characterCreationReplySize = 0;
    ReceiveError m_lastReceiveError = ReceiveError::None;
};
