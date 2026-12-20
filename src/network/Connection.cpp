#include "Connection.h"
#include "GronPacket.h"
#include "DebugLog.h"

#include <algorithm>
#include <cerrno>
#include <cstring>
#include <map>
#include <string>
#include <utility>

#if !RO_PLATFORM_WINDOWS
#include <fcntl.h>
#include <netinet/tcp.h>
#endif

#if RO_PLATFORM_WINDOWS
#pragma comment(lib, "ws2_32.lib")
#endif

namespace {

constexpr char kBuildMarker[] = "2026-03-23 20:14 actor-trace-f";

struct RecentRecvPacket {
    u16 packetId;
    int packetSize;
};

RecentRecvPacket g_recentRecvPackets[8] = {};
int g_recentRecvPacketCount = 0;
int g_recentRecvPacketIndex = 0;
int g_recvTracePacketsRemaining = 0;

void RememberRecvPacket(u16 packetId, int packetSize)
{
    g_recentRecvPackets[g_recentRecvPacketIndex] = RecentRecvPacket{packetId, packetSize};
    g_recentRecvPacketIndex = (g_recentRecvPacketIndex + 1) % static_cast<int>(std::size(g_recentRecvPackets));
    if (g_recentRecvPacketCount < static_cast<int>(std::size(g_recentRecvPackets))) {
        ++g_recentRecvPacketCount;
    }
}

void FormatQueueSample(CPacketQueue& queue, char* outText, size_t outTextSize)
{
    if (!outText || outTextSize == 0) {
        return;
    }

    outText[0] = '\0';

    char raw[16] = {};
    const int sampleBytes = (std::min)(queue.GetSize(), static_cast<int>(sizeof(raw)));
    if (sampleBytes <= 0 || !queue.Peek(raw, sampleBytes)) {
        return;
    }

    size_t cursor = 0;
    for (int i = 0; i < sampleBytes && cursor + 4 < outTextSize; ++i) {
        cursor += std::snprintf(
            outText + cursor,
            outTextSize - cursor,
            "%02X%s",
            static_cast<unsigned char>(raw[i]),
            (i + 1 < sampleBytes) ? " " : "");
    }
}

void FormatRecentPacketHistory(char* outText, size_t outTextSize)
{
    if (!outText || outTextSize == 0) {
        return;
    }

    outText[0] = '\0';
    size_t cursor = 0;
    for (int i = 0; i < g_recentRecvPacketCount && cursor + 16 < outTextSize; ++i) {
        const int index = (g_recentRecvPacketIndex - g_recentRecvPacketCount + i + static_cast<int>(std::size(g_recentRecvPackets)))
            % static_cast<int>(std::size(g_recentRecvPackets));
        const RecentRecvPacket& packet = g_recentRecvPackets[index];
        cursor += std::snprintf(
            outText + cursor,
            outTextSize - cursor,
            "%s0x%04X/%d",
            (i > 0) ? " " : "",
            packet.packetId,
            packet.packetSize);
    }
}

void LogFirstSeenUnknownRecvPacket(u16 packetId, int bufferedBytes, CPacketQueue& queue)
{
    static std::map<u16, bool> loggedPacketIds;
    if (loggedPacketIds.insert(std::make_pair(packetId, true)).second) {
        char sample[3 * 16 + 1] = {};
        char history[8 * 16 + 1] = {};
        FormatQueueSample(queue, sample, sizeof(sample));
        FormatRecentPacketHistory(history, sizeof(history));
        DbgError("[Net] unknown recv packet; disconnecting id=0x%04X buffered=%d recent=%s sample=%s\n",
            packetId,
            bufferedBytes,
            history,
            sample);
    }
}

void LogFirstSeenRecvPacket0077(int bufferedBytes, s16 knownSize, CPacketQueue& queue)
{
    static bool logged = false;
    if (logged) {
        return;
    }

    logged = true;

    char sample[3 * 16 + 1] = {};
    char history[8 * 16 + 1] = {};
    FormatQueueSample(queue, sample, sizeof(sample));
    FormatRecentPacketHistory(history, sizeof(history));
    DbgLog("[Net] observed recv packet id=0x0077 buffered=%d knownSize=%d recent=%s sample=%s\n",
        bufferedBytes,
        static_cast<int>(knownSize),
        history,
        sample);
}

void LogFirstSeenInvalidVariablePacket(u16 packetId, int packetSize, CPacketQueue& queue)
{
    static std::map<u16, bool> loggedPacketIds;
    if (loggedPacketIds.insert(std::make_pair(packetId, true)).second) {
        char sample[3 * 16 + 1] = {};
        char history[8 * 16 + 1] = {};
        FormatQueueSample(queue, sample, sizeof(sample));
        FormatRecentPacketHistory(history, sizeof(history));
        DbgError("[Net] invalid variable recv packet; disconnecting id=0x%04X size=%d recent=%s sample=%s\n",
            packetId,
            packetSize,
            history,
            sample);
    }
}

void ResetConnectionRecvTrace(const char* ip, int port)
{
    g_recentRecvPacketCount = 0;
    g_recentRecvPacketIndex = 0;
    g_recvTracePacketsRemaining = 24;
    DbgLog("[Net] connect trace armed ip=%s port=%d budget=%d\n",
        ip ? ip : "",
        port,
        g_recvTracePacketsRemaining);
}

void LogConnectionRecvTrace(u16 packetId, int packetSize)
{
    if (g_recvTracePacketsRemaining <= 0) {
        return;
    }

    --g_recvTracePacketsRemaining;
    DbgLog("[Net] recv trace id=0x%04X size=%d remaining=%d\n",
        packetId,
        packetSize,
        g_recvTracePacketsRemaining);
}

int GetLastSocketErrorCode()
{
#if RO_PLATFORM_WINDOWS
    return WSAGetLastError();
#else
    return errno;
#endif
}

std::string DescribeSocketError(int errorCode)
{
    if (errorCode == 0) {
        return "timeout";
    }
    char text[160] = {};
#if RO_PLATFORM_WINDOWS
    char systemText[128] = {};
    const DWORD length = FormatMessageA(
        FORMAT_MESSAGE_FROM_SYSTEM | FORMAT_MESSAGE_IGNORE_INSERTS,
        nullptr, static_cast<DWORD>(errorCode), MAKELANGID(LANG_ENGLISH, SUBLANG_ENGLISH_US),
        systemText, sizeof(systemText) - 1, nullptr);
    if (length > 0) {
        // Strip the trailing CR/LF/period FormatMessage appends.
        size_t end = length;
        while (end > 0 && (systemText[end - 1] == '\r' || systemText[end - 1] == '\n'
            || systemText[end - 1] == ' ' || systemText[end - 1] == '.')) {
            systemText[--end] = '\0';
        }
        std::snprintf(text, sizeof(text), "%s, error %d", systemText, errorCode);
    } else {
        std::snprintf(text, sizeof(text), "error %d", errorCode);
    }
#else
    std::snprintf(text, sizeof(text), "%s, error %d", std::strerror(errorCode), errorCode);
#endif
    return text;
}

bool IsSocketWouldBlockError(int errorCode)
{
#if RO_PLATFORM_WINDOWS
    return errorCode == WSAEWOULDBLOCK || errorCode == WSAEINPROGRESS || errorCode == WSAEALREADY;
#else
    return errorCode == EWOULDBLOCK || errorCode == EAGAIN || errorCode == EINPROGRESS || errorCode == EALREADY;
#endif
}

bool SetSocketNonBlockingMode(SOCKET socketHandle)
{
#if RO_PLATFORM_WINDOWS
    u_long nonBlock = 1;
    return ioctlsocket(socketHandle, FIONBIO, &nonBlock) == 0;
#else
    const int flags = fcntl(socketHandle, F_GETFL, 0);
    if (flags < 0) {
        return false;
    }
    return fcntl(socketHandle, F_SETFL, flags | O_NONBLOCK) == 0;
#endif
}

int CloseSocketHandle(SOCKET socketHandle)
{
#if RO_PLATFORM_WINDOWS
    return closesocket(socketHandle);
#else
    return close(socketHandle);
#endif
}

void LogSocketClosure(const char* phase, int errorCode)
{
    DbgError("[Net] socket closed during %s error=%d\n", phase ? phase : "recv", errorCode);
}

int SelectForSocket(SOCKET socketHandle, fd_set* readSet, fd_set* writeSet, fd_set* errorSet, timeval* timeout)
{
#if RO_PLATFORM_WINDOWS
    (void)socketHandle;
    return select(0, readSet, writeSet, errorSet, timeout);
#else
    return select(socketHandle + 1, readSet, writeSet, errorSet, timeout);
#endif
}

} // namespace

//===========================================================================
// CConnection Implementation
//===========================================================================
bool CConnection::Startup()
{
    ro::net::InitializePacketSize();

    DbgLog("[Build] marker=%s pkt0078=%d\n", kBuildMarker, ro::net::GetPacketSize(0x0078));

#if RO_PLATFORM_WINDOWS
    WSADATA wsa;
    return WSAStartup(MAKEWORD(2, 2), &wsa) == 0;
#else
    return true;
#endif
}

void CConnection::Cleanup()
{
#if RO_PLATFORM_WINDOWS
    WSACleanup();
#endif
}

CConnection::CConnection() : m_socket(INVALID_SOCKET), m_bBlock(0), m_dwTime(0)
{
    std::memset(&m_addr, 0, sizeof(m_addr));
}

CConnection::~CConnection()
{
    Disconnect();
}

bool CConnection::Connect(const char* ip, int port)
{
    Disconnect();
    ResetConnectionRecvTrace(ip, port);
    m_lastConnectError[0] = '\0';

    const char* hostText = ip ? ip : "";
    auto fail = [&](const char* phase, int errorCode) {
        std::snprintf(m_lastConnectError, sizeof(m_lastConnectError),
            "%s:%d - %s (%s)", hostText, port, phase, DescribeSocketError(errorCode).c_str());
        DbgError("[Net] connect failed %s\n", m_lastConnectError);
        Disconnect();
        return false;
    };

    m_socket = socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
    if (m_socket == INVALID_SOCKET) {
        return fail("socket() failed", GetLastSocketErrorCode());
    }

    // Small gameplay messages, including the first time sync, should not
    // wait for an earlier TCP acknowledgement. Keep the socket on failure.
    const int noDelay = 1;
    if (setsockopt(m_socket, IPPROTO_TCP, TCP_NODELAY,
            reinterpret_cast<const char*>(&noDelay), sizeof(noDelay)) != 0) {
        DbgLog("[Net] TCP_NODELAY unavailable error=%d\n", GetLastSocketErrorCode());
    }

    m_addr.sin_family = AF_INET;
    m_addr.sin_port = htons((u16)port);

    addrinfo hints{};
    hints.ai_family = AF_INET;
    hints.ai_socktype = SOCK_STREAM;
    hints.ai_protocol = IPPROTO_TCP;

    addrinfo* result = nullptr;
    char portText[16] = {};
    std::snprintf(portText, sizeof(portText), "%d", port);
    const int resolveRet = getaddrinfo(ip, portText, &hints, &result);
    if (resolveRet != 0 || !result) {
        return fail("host name could not be resolved", resolveRet != 0 ? resolveRet : GetLastSocketErrorCode());
    }

    const sockaddr_in* resolved = reinterpret_cast<const sockaddr_in*>(result->ai_addr);
    m_addr.sin_addr = resolved->sin_addr;
    freeaddrinfo(result);

    if (!SetSocketNonBlockingMode(m_socket)) {
        return fail("could not set non-blocking mode", GetLastSocketErrorCode());
    }

    const int connectRet = connect(m_socket, reinterpret_cast<sockaddr*>(&m_addr), sizeof(m_addr));
    if (connectRet == 0) {
        m_dwTime = GetTickCount();
        OnConnect();
        return true;
    }

    const int lastError = GetLastSocketErrorCode();
    if (!IsSocketWouldBlockError(lastError)) {
        return fail("connection refused or unreachable", lastError);
    }

    fd_set writeSet;
    fd_set errorSet;
    FD_ZERO(&writeSet);
    FD_ZERO(&errorSet);
    FD_SET(m_socket, &writeSet);
    FD_SET(m_socket, &errorSet);

    timeval tv{};
    tv.tv_sec = 3;
    tv.tv_usec = 0;

    const int selectRet = SelectForSocket(m_socket, nullptr, &writeSet, &errorSet, &tv);
    if (selectRet == 0) {
        return fail("no answer within 3 seconds", 0);
    }
    if (selectRet < 0) {
        return fail("select() failed", GetLastSocketErrorCode());
    }

    int soError = 0;
#if RO_PLATFORM_WINDOWS
    int soLen = sizeof(soError);
#else
    socklen_t soLen = static_cast<socklen_t>(sizeof(soError));
#endif
    if (getsockopt(m_socket, SOL_SOCKET, SO_ERROR, reinterpret_cast<char*>(&soError), &soLen) != 0) {
        return fail("getsockopt(SO_ERROR) failed", GetLastSocketErrorCode());
    }
    if (soError != 0 || FD_ISSET(m_socket, &errorSet)) {
        return fail("connection refused or unreachable", soError);
    }

    m_dwTime = GetTickCount();
    OnConnect();
    return true;
}

void CConnection::Disconnect()
{
    const bool wasOpen = m_socket != INVALID_SOCKET;
    if (m_socket != INVALID_SOCKET) {
        CloseSocketHandle(m_socket);
        m_socket = INVALID_SOCKET;
    }
    m_sendQueue.Clear();
    m_recvQueue.Clear();
    m_blockQueue.Clear();
    if (wasOpen) {
        OnClose();
    }
}

int CConnection::FlushSendQueue()
{
    if (m_socket == INVALID_SOCKET) {
        return -1;
    }

    int totalSent = 0;
    while (m_sendQueue.GetSize() > 0) {
        // Offer the complete contiguous queue to the socket. The old 1 KB
        // scratch buffer split valid large packets such as guild emblems.
        const int sent = send(m_socket, m_sendQueue.ReadData(), m_sendQueue.GetSize(), 0);
        if (sent > 0) {
            m_sendQueue.RemoveData(sent);
            totalSent += sent;
            continue;
        }

        if (sent == 0) {
            LogSocketClosure("send", 0);
            Disconnect();
            return -1;
        }

        const int lastError = GetLastSocketErrorCode();
        if (IsSocketWouldBlockError(lastError)) {
            break;
        }

        LogSocketClosure("send", lastError);
        Disconnect();
        return -1;
    }

    return totalSent;
}

int CConnection::Send(const char* buf, int len)
{
    if (m_socket == INVALID_SOCKET) return -1;
    if (!m_sendQueue.Push(buf, len)) return -1;

    const int flushed = FlushSendQueue();
    if (flushed < 0) {
        return -1;
    }
    return flushed;
}

int CConnection::Recv(char* buf, int len, bool peek)
{
    if (m_socket == INVALID_SOCKET) {
        return -1;
    }

    FlushSendQueue();

    // Try to fill the queue first
    char tmp[4096];
    int n = recv(m_socket, tmp, sizeof(tmp), 0);
    if (n > 0) {
        m_recvQueue.Push(tmp, n);
    } else if (n == 0) {
        LogSocketClosure("recv", 0);
        Disconnect();
        return -1;
    } else {
        const int lastError = GetLastSocketErrorCode();
        if (!IsSocketWouldBlockError(lastError)) {
            LogSocketClosure("recv", lastError);
            Disconnect();
            return -1;
        }
    }

    if (peek) return m_recvQueue.Peek(buf, len) ? len : 0;
    return m_recvQueue.Pop(buf, len) ? len : 0;
}

//===========================================================================
// CRagConnection Implementation
//===========================================================================
CRagConnection::CRagConnection() = default;
CRagConnection::~CRagConnection() = default;

CRagConnection* CRagConnection::instance()
{
    static CRagConnection s_instance;
    return &s_instance;
}

void CRagConnection::OnConnect()
{
    m_characterCreationReplySize = 0;
    m_waitingForRawAccountIdEcho = false;
    m_allowZoneRefusalBeforeRawEcho = false;
    m_waitingForPetCaptureResult = false;
    m_expectedRawAccountIdEcho = 0;
    m_lastReceiveError = ReceiveError::None;
}

void CRagConnection::OnClose()
{
    m_characterCreationReplySize = 0;
    m_waitingForRawAccountIdEcho = false;
    m_allowZoneRefusalBeforeRawEcho = false;
    m_waitingForPetCaptureResult = false;
    m_expectedRawAccountIdEcho = 0;
    m_timeSyncRequestsSent = 0;
    m_timeSyncRepliesReceived = 0;
    m_pendingWhisperReplies = 0;
    m_whisperReply = {};
}

void CRagConnection::RecordWhisperRequest(const std::string& target, const std::string& text)
{
    // The result has no recipient field, and inter-server replies can reorder.
    m_whisperReply = ++m_pendingWhisperReplies == 1 ? WhisperReply{target, text} : WhisperReply{};
}

std::optional<CRagConnection::WhisperReply> CRagConnection::ConsumeWhisperReply()
{
    if (m_pendingWhisperReplies == 0) {
        return std::nullopt;
    }
    --m_pendingWhisperReplies;
    return std::exchange(m_whisperReply, {});
}

u64 CRagConnection::ConsumeTimeSyncReply()
{
    return m_timeSyncRepliesReceived < m_timeSyncRequestsSent ? ++m_timeSyncRepliesReceived : 0;
}

bool CRagConnection::ExpectRawAccountIdEcho(u32 expectedAccountId, bool allowZoneRefusal)
{
    if (!IsOpen()) {
        return false;
    }
    m_expectedRawAccountIdEcho = expectedAccountId;
    m_waitingForRawAccountIdEcho = true;
    m_allowZoneRefusalBeforeRawEcho = allowZoneRefusal;
    return true;
}

bool CRagConnection::SendPacket(const char* data, int len)
{
    if (!data || len <= 0) {
        DbgError("[Net] invalid outgoing packet size=%d\n", len);
        return false;
    }
    if (Send(data, len) < 0) {
        const auto* bytes = reinterpret_cast<const unsigned char*>(data);
        const unsigned opcode = len >= 2 ? bytes[0] | (bytes[1] << 8) : 0;
        DbgError("[Net] failed to queue or send packet size=%d id=0x%04X open=%d\n",
            len, opcode, IsOpen() ? 1 : 0);
        return false;
    }
    return true;
}

bool CRagConnection::SendPetCaptureRequest(u32 targetGid)
{
    // 01A0 has no target ID. Keep one 019F in flight on this connection.
    if (m_waitingForPetCaptureResult) return false;
    const u8 packet[] = {0x9f, 0x01, static_cast<u8>(targetGid), static_cast<u8>(targetGid >> 8),
        static_cast<u8>(targetGid >> 16), static_cast<u8>(targetGid >> 24)};
    m_waitingForPetCaptureResult = SendPacket(reinterpret_cast<const char*>(packet), sizeof(packet));
    return m_waitingForPetCaptureResult;
}

bool CRagConnection::ConsumePetCaptureResult()
{
    if (!m_waitingForPetCaptureResult) return false;
    m_waitingForPetCaptureResult = false;
    return true;
}

bool CRagConnection::RecvPacket(std::vector<u8>& outPacket)
{
    outPacket.clear();

    const auto extractBufferedPacket = [&]() {
        while (true) {
            if (m_waitingForRawAccountIdEcho) {
                u8 rawAccountId[4]{};
                const auto available = (std::min)(m_recvQueue.GetSize(), 4);
                if (available < 2 || !m_recvQueue.Peek(reinterpret_cast<char*>(rawAccountId), available)) {
                    return false;
                }

                const u32 expectedAccountId = m_expectedRawAccountIdEcho;
                bool matchesEchoPrefix = true;
                for (int i = 0; i < available; ++i) {
                    matchesEchoPrefix &= rawAccountId[i] == static_cast<u8>(expectedAccountId >> (8 * i));
                }
                const bool zoneRefusal = m_allowZoneRefusalBeforeRawEcho && !matchesEchoPrefix
                    && rawAccountId[1] == 0
                    && (rawAccountId[0] == 0x6a || rawAccountId[0] == 0x74 || rawAccountId[0] == 0x81);
                // A fragmented echo can start with the same bytes as a refusal opcode.
                if (!zoneRefusal && available < 4) {
                    return false;
                }

                if (!zoneRefusal && !matchesEchoPrefix) {
                    m_lastReceiveError = ReceiveError::AccountIdEchoMismatch;
                    Disconnect();
                    return false;
                }
                if (!zoneRefusal && !m_recvQueue.Pop(reinterpret_cast<char*>(rawAccountId), 4)) {
                    return false;
                }
                m_waitingForRawAccountIdEcho = false;
                m_allowZoneRefusalBeforeRawEcho = false;
                m_expectedRawAccountIdEcho = 0;
            }

            if (m_recvQueue.GetSize() < 2) {
                return false;
            }

            char hdr[4] = {};
            if (!m_recvQueue.Peek(hdr, 2)) {
                return false;
            }

            const u16 packetId = static_cast<u16>(
                static_cast<unsigned char>(hdr[0]) |
                (static_cast<u16>(static_cast<unsigned char>(hdr[1])) << 8));

            const s16 knownSize = packetId == 0x006D && m_characterCreationReplySize
                ? m_characterCreationReplySize : ro::net::GetPacketSize(packetId);
            if (packetId == 0x0077) {
                LogFirstSeenRecvPacket0077(m_recvQueue.GetSize(), knownSize, m_recvQueue);
            }

            if (knownSize == 0) {
                LogFirstSeenUnknownRecvPacket(packetId, m_recvQueue.GetSize(), m_recvQueue);
                m_lastReceiveError = ReceiveError::UnknownOpcode;
                Disconnect();
                return false;
            }

            int packetSize = knownSize;
            if (knownSize == ro::net::kVariablePacketSize) {
                if (m_recvQueue.GetSize() < 4 || !m_recvQueue.Peek(hdr, 4)) {
                    return false;
                }

                packetSize = static_cast<int>(
                    static_cast<unsigned char>(hdr[2]) |
                    (static_cast<u16>(static_cast<unsigned char>(hdr[3])) << 8));
                if (!ro::net::IsValidVariablePacketLength(packetId, packetSize)) {
                    LogFirstSeenInvalidVariablePacket(packetId, packetSize, m_recvQueue);
                    m_lastReceiveError = ReceiveError::InvalidVariableLength;
                    Disconnect();
                    return false;
                }
            }

            if (m_recvQueue.GetSize() < packetSize) {
                return false;
            }

            outPacket.resize(static_cast<size_t>(packetSize));
            const bool popped = m_recvQueue.Pop(reinterpret_cast<char*>(outPacket.data()), packetSize);
            if (popped) {
                RememberRecvPacket(packetId, packetSize);
                LogConnectionRecvTrace(packetId, packetSize);
            }
            return popped;
        }
    };

    // Drain queued complete frames before socket operations can close and clear it.
    if (extractBufferedPacket()) {
        return true;
    }

    if (m_socket == INVALID_SOCKET) {
        return false;
    }

    if (FlushSendQueue() < 0) {
        return false;
    }

    // Pump socket data into queue (non-fatal when no data available).
    char tmp[4096];
    int n = recv((SOCKET)m_socket, tmp, sizeof(tmp), 0);
    if (n > 0) {
        m_recvQueue.Push(tmp, n);
    } else if (n == 0) {
        LogSocketClosure("recv packet", 0);
        Disconnect();
        return false;
    } else {
        const int lastError = GetLastSocketErrorCode();
        if (!IsSocketWouldBlockError(lastError)) {
            LogSocketClosure("recv packet", lastError);
            Disconnect();
            return false;
        }
    }

    return extractBufferedPacket();
}

bool CRagConnection::RecvPacket(char* buffer)
{
    if (!buffer) {
        return false;
    }

    std::vector<u8> packet;
    if (!RecvPacket(packet)) {
        return false;
    }

    std::memcpy(buffer, packet.data(), packet.size());
    return true;
}
