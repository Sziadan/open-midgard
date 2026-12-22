#include "qtui/QtDesktopDialogs.h"
#include <winsock2.h>
#include "CursorRenderer.h"
#include "ui/UiScale.h"
#include "LoginMode.h"
#include "Commerce.h"
#include "ui/UIWindowMgr.h"
#include "ui/UILoginWnd.h"
#include "ui/UIChatRoomSettingsWnd.h"
#include "ui/UIMakeCharWnd.h"
#include "ui/UISelectCharWnd.h"
#include "ui/UIWaitWnd.h"
#include "ui/UISelectServerWnd.h"
#include "render/Renderer.h"
#include "render3d/Device.h"
#include "render3d/RenderDevice.h"
#include "core/ClientInfoLocale.h"
#include "core/File.h"
#include "core/Globals.h"
#include "core/UiMessageStrings.h"
#include "core/MainLoopWatchdog.h"
#include "core/SettingsIni.h"
#include "core/SourceTextCodec.h"
#include "cipher/Md5.h"
#include "main/WinMain.h"
#include "network/Connection.h"
#include "network/MapSendProfile.h"
#include "network/Packet.h"
#include "audio/Audio.h"
#include "session/Session.h"
#include "res/Sprite.h"
#include "res/SpriteUpscale.h"
#include "res/ActRes.h"
#include "render/DC.h"
#include "qtui/QtUiRuntime.h"
#include "DebugLog.h"
#include <algorithm>
#include <array>
#include <cctype>
#include <vector>
#include <cstdint>
#include <cstring>
#include <cstdlib>
#include <ctime>
#include <cstdio>
#include <string>
#include <string_view>
#include <utility>

namespace {

constexpr u32 kPasswordHashFallbackDelayMs = 1500;
constexpr u32 kAccountLoginTimeoutMs = 15000;
constexpr u32 kCharacterRequestTimeoutMs = 15000;
constexpr char kMapServerUnavailableLoginStatus[] = "Map server is unavailable. Sign in again to retry.";
constexpr u32 kCharacterKeepaliveIntervalMs = 12000;
constexpr u32 kZoneEntryTimeoutMs = 15000;
constexpr size_t kCompactCharListHeaderSize = 4;
constexpr size_t kLegacyCharListHeaderSize = 24;
constexpr size_t kExpandedCharListHeaderSize = 27;
constexpr u32 kRenameRosterDate = 20100623;
constexpr size_t kRenameRosterRecordSize = 112;
std::string g_pendingLoginStatus;
bool g_pendingLoginErrorDialog = false;

void FormatPacketBytes(const u8* data, int len, char* out, size_t outSize)
{
    if (!out || outSize == 0) {
        return;
    }

    out[0] = 0;
    if (!data || len <= 0) {
        return;
    }

    int cursor = 0;
    for (int i = 0; i < len; ++i) {
        const size_t remaining = (cursor >= 0) ? (outSize - static_cast<size_t>(cursor)) : 0;
        if (remaining <= 1) {
            break;
        }

        cursor += std::snprintf(out + cursor, remaining, "%02X%s",
            static_cast<unsigned int>(data[i]), (i + 1 < len) ? " " : "");
        if (cursor < 0) {
            out[0] = 0;
            return;
        }
    }
}

static_assert(sizeof(CHARACTER_INFO) == 108, "CHARACTER_INFO size mismatch for classic char-list parsing");

#pragma pack(push, 1)
struct LEGACY_CHARACTER_INFO_106
{
    u32 GID;
    int exp;
    int money;
    int jobexp;
    int joblevel;
    int bodystate;
    int healthstate;
    int effectstate;
    int virtue;
    int honor;
    s16 jobpoint;
    s16 hp;
    s16 maxhp;
    s16 sp;
    s16 maxsp;
    s16 speed;
    s16 job;
    s16 head;
    s16 weapon;
    s16 level;
    s16 sppoint;
    s16 accessory;
    s16 shield;
    s16 accessory2;
    s16 accessory3;
    s16 headpalette;
    s16 bodypalette;
    u8  name[24];
    u8  Str;
    u8  Agi;
    u8  Vit;
    u8  Int;
    u8  Dex;
    u8  Luk;
    u16 CharNum;
};

struct LEGACY_CHARACTER_INFO_108
{
    u32 GID;
    int exp;
    int money;
    int jobexp;
    int joblevel;
    int bodystate;
    int healthstate;
    int effectstate;
    int virtue;
    int honor;
    s16 jobpoint;
    s16 hp;
    s16 maxhp;
    s16 sp;
    s16 maxsp;
    s16 speed;
    s16 job;
    s16 head;
    s16 weapon;
    s16 level;
    s16 sppoint;
    s16 accessory;
    s16 shield;
    s16 accessory2;
    s16 accessory3;
    s16 headpalette;
    s16 bodypalette;
    u8 name[24];
    u8 Str;
    u8 Agi;
    u8 Vit;
    u8 Int;
    u8 Dex;
    u8 Luk;
    s16 CharNum;
    s16 hairColor;
};
#pragma pack(pop)

static_assert(sizeof(LEGACY_CHARACTER_INFO_106) == 106, "Legacy 0x006B character record size mismatch");
static_assert(sizeof(LEGACY_CHARACTER_INFO_108) == 108, "Selected rAthena 0x006B character record size mismatch");
static_assert(offsetof(LEGACY_CHARACTER_INFO_108, CharNum) == 104, "Selected rAthena character slot offset mismatch");
static_assert(offsetof(LEGACY_CHARACTER_INFO_108, hairColor) == 106, "Selected rAthena hair-color offset mismatch");

enum class CharListLayout
{
    CompactLegacy,
    Legacy,
    Expanded,
};

enum class CharListLayoutOverride
{
    Auto,
    CompactLegacy,
    Legacy,
    Expanded,
};

constexpr u8 kStockMainHash[16] = {
    0x65, 0xE3, 0x64, 0x31, 0x03, 0x1C, 0x03, 0x11,
    0x1E, 0x50, 0x6D, 0x13, 0x39, 0x69, 0x2D, 0x7A,
};

constexpr u8 kStockSakrayHash[16] = {
    0x82, 0xD1, 0x2C, 0x91, 0x4F, 0x5A, 0xD4, 0x8F,
    0xD9, 0x6F, 0xCF, 0x7E, 0xF4, 0xCC, 0x49, 0x2D,
};

constexpr u8 kIndonesiaSakrayHash[16] = {
    0xC7, 0x0A, 0x94, 0xC2, 0x7A, 0xCC, 0x38, 0x9A,
    0x47, 0xF5, 0x54, 0x39, 0x7C, 0xA4, 0xD0, 0x39,
};

bool CanReturnToCharacterSelect()
{
    return g_session.m_charServerAddr[0] != '\0' && g_session.m_charServerPort > 0;
}

void ClearSelectedCharacterIfMatches(u32 deletedGid)
{
    if (deletedGid == 0) {
        return;
    }

    CHARACTER_INFO* selected = g_session.GetMutableSelectedCharacterInfo();
    if (selected && selected->GID == deletedGid) {
        std::memset(selected, 0, sizeof(*selected));
    }
}

std::string ChooseLoginWallpaperName()
{
    static const char* kUiKorPrefix =
        "texture\\"
        "\xC0\xAF\xC0\xFA\xC0\xCE\xC5\xCD\xC6\xE4\xC0\xCC\xBD\xBA"
        "\\";

    const char* baseNames[] = {
        "ad_title.jpg",
        "rag_title.jpg",
        "title.bmp",
        "title.jpg",
        "login_background.jpg",
        "login_background.bmp",
        nullptr
    };

    const char* prefixes[] = {
        "",
        "texture\\",
        "texture\\interface\\",
        "texture\\interface\\basic_interface\\",
        "texture\\login_interface\\",
        kUiKorPrefix,
        "texture\\\xC0\xAF\xC0\xFA\xC0\xCE\xC5\xCD\xC6\xE4\xC0\xCC\xBD\xBA\\login_interface\\",
        "ui\\",
        nullptr
    };

    for (int b = 0; baseNames[b]; ++b) {
        for (int p = 0; prefixes[p]; ++p) {
            std::string candidate = std::string(prefixes[p]) + baseNames[b];
            if (g_fileMgr.IsDataExist(candidate.c_str())) {
                return baseNames[b];
            }
        }
    }

    return "title.bmp";
}

void CopyCString(char* dst, size_t dstSize, const char* src)
{
    if (!dst || dstSize == 0) {
        return;
    }

    if (!src) {
        dst[0] = '\0';
        return;
    }

    std::strncpy(dst, src, dstSize - 1);
    dst[dstSize - 1] = '\0';
}

CHARACTER_INFO ExpandLegacyCharacterInfo(const LEGACY_CHARACTER_INFO_106& legacy)
{
    CHARACTER_INFO info{};
    std::memcpy(&info, &legacy, sizeof(legacy));
    info.CharNum = static_cast<u8>(legacy.CharNum & 0xFFu);
    info.haircolor = static_cast<u8>(std::clamp<int>(legacy.headpalette, 0, 0xFF));
    info.bIsChangedCharName = 1;
    return info;
}

CHARACTER_INFO ExpandLegacyCharacterInfo(const LEGACY_CHARACTER_INFO_108& legacy)
{
    CHARACTER_INFO info{};
    std::memcpy(&info, &legacy, sizeof(legacy));
    info.CharNum = static_cast<u8>(legacy.CharNum);
    info.haircolor = static_cast<u8>(std::clamp<int>(legacy.hairColor, 0, 0xFF));
    // The selected legacy server layout has no rename flag; match the existing compact conversion default.
    info.bIsChangedCharName = 1;
    return info;
}

CHARACTER_INFO DecodeRenameRosterRecord(const u8* record)
{
    constexpr size_t hpOffset = offsetof(CHARACTER_INFO, hp);
    constexpr size_t spOffset = offsetof(CHARACTER_INFO, sp);
    static_assert(hpOffset == 42 && spOffset == 46 && sizeof(CHARACTER_INFO) == 108);
    static_assert(kRenameRosterRecordSize == sizeof(CHARACTER_INFO) + 4);
    CHARACTER_INFO info{};
    std::memcpy(&info, record, hpOffset);
    s32 hp = 0, maxHp = 0;
    std::memcpy(&hp, record + hpOffset, sizeof(hp));
    std::memcpy(&maxHp, record + hpOffset + sizeof(hp), sizeof(maxHp));
    info.hp = static_cast<s16>(std::clamp<s32>(hp, 0, INT16_MAX));
    info.maxhp = static_cast<s16>(std::clamp<s32>(maxHp, 0, INT16_MAX));
    std::memcpy(reinterpret_cast<u8*>(&info) + spOffset, record + spOffset + 4, sizeof(info) - spOffset);
    return info;
}

std::string NormalizeRenameName(std::string_view raw)
{
    constexpr std::string_view trim = "\xad\xa0\x1a\t\n\r ";
    std::string name;
    std::size_t word = raw.find_first_not_of(trim);
    while (word != std::string_view::npos) {
        const auto end = raw.find_first_of(trim, word);
        if (!name.empty()) name += ' ';
        name += raw.substr(word, end == std::string_view::npos ? end : end - word);
        if (end == std::string_view::npos) break;
        word = raw.find_first_not_of(trim, end);
    }
    return name;
}

std::string NormalizeAsciiLower(std::string value)
{
    std::transform(value.begin(), value.end(), value.begin(), [](unsigned char ch) {
        return static_cast<char>(std::tolower(ch));
    });
    return value;
}

CharListLayoutOverride LoadCharListLayoutOverride()
{
    std::string value = NormalizeAsciiLower(LoadSettingsIniString("Packets", "CharListReceiveLayout", "auto"));
    if (value == "legacy_4_106" || value == "compact_legacy" || value == "compact106") {
        return CharListLayoutOverride::CompactLegacy;
    }
    if (value == "legacy_24_108" || value == "legacy108") {
        return CharListLayoutOverride::Legacy;
    }
    if (value == "expanded_27_108" || value == "expanded108" || value == "2010") {
        return CharListLayoutOverride::Expanded;
    }
    return CharListLayoutOverride::Auto;
}

bool TryResolveSpecificCharListLayout(size_t packetSize,
                                      CharListLayout desiredLayout,
                                      size_t* headerSize,
                                      size_t* charInfoSize)
{
    if (!headerSize || !charInfoSize) {
        return false;
    }

    switch (desiredLayout) {
    case CharListLayout::Expanded:
        if (packetSize >= kExpandedCharListHeaderSize
            && ((packetSize - kExpandedCharListHeaderSize) % sizeof(CHARACTER_INFO)) == 0) {
            *headerSize = kExpandedCharListHeaderSize;
            *charInfoSize = sizeof(CHARACTER_INFO);
            return true;
        }
        break;
    case CharListLayout::Legacy:
        if (packetSize >= kLegacyCharListHeaderSize
            && ((packetSize - kLegacyCharListHeaderSize) % sizeof(CHARACTER_INFO)) == 0) {
            *headerSize = kLegacyCharListHeaderSize;
            *charInfoSize = sizeof(CHARACTER_INFO);
            return true;
        }
        break;
    case CharListLayout::CompactLegacy:
        if (packetSize >= kCompactCharListHeaderSize
            && ((packetSize - kCompactCharListHeaderSize) % sizeof(LEGACY_CHARACTER_INFO_106)) == 0) {
            *headerSize = kCompactCharListHeaderSize;
            *charInfoSize = sizeof(LEGACY_CHARACTER_INFO_106);
            return true;
        }
        break;
    }

    return false;
}

bool TryResolveCharListLayout(u16 packetLength,
                              CharListLayout* layout,
                              size_t* headerSize,
                              size_t* charInfoSize)
{
    if (!layout || !headerSize || !charInfoSize) {
        return false;
    }

    const size_t packetSize = static_cast<size_t>(packetLength);
    switch (LoadCharListLayoutOverride()) {
    case CharListLayoutOverride::CompactLegacy:
        *layout = CharListLayout::CompactLegacy;
        return TryResolveSpecificCharListLayout(packetSize, *layout, headerSize, charInfoSize);
    case CharListLayoutOverride::Legacy:
        *layout = CharListLayout::Legacy;
        return TryResolveSpecificCharListLayout(packetSize, *layout, headerSize, charInfoSize);
    case CharListLayoutOverride::Expanded:
        *layout = CharListLayout::Expanded;
        return TryResolveSpecificCharListLayout(packetSize, *layout, headerSize, charInfoSize);
    case CharListLayoutOverride::Auto:
        break;
    }

    if (TryResolveSpecificCharListLayout(packetSize, CharListLayout::Expanded, headerSize, charInfoSize)) {
        *layout = CharListLayout::Expanded;
        return true;
    }

    if (TryResolveSpecificCharListLayout(packetSize, CharListLayout::Legacy, headerSize, charInfoSize)) {
        *layout = CharListLayout::Legacy;
        return true;
    }

    if (TryResolveSpecificCharListLayout(packetSize, CharListLayout::CompactLegacy, headerSize, charInfoSize)) {
        *layout = CharListLayout::CompactLegacy;
        return true;
    }

    return false;
}

std::string ExtractPacketText(const std::vector<u8>& raw, size_t offset)
{
    if (raw.size() <= offset) {
        return {};
    }

    size_t end = raw.size();
    while (end > offset && raw[end - 1] == '\0') {
        --end;
    }

    return std::string(reinterpret_cast<const char*>(raw.data() + offset), end - offset);
}

std::string ExtractFixedText(const char* bytes, size_t size)
{
    if (!bytes || size == 0) {
        return {};
    }

    size_t end = size;
    while (end > 0 && bytes[end - 1] == '\0') {
        --end;
    }

    return std::string(bytes, end);
}

void ShowLoginErrorDialog(const char* message)
{
    if (!message || !*message) {
        return;
    }

    if (g_windowMgr.m_modalWindow) return;
    g_windowMgr.ShowOkMessage(message);
    if (auto* box = g_windowMgr.m_roomMessageBox) {
        box->ConfigureLoginError();
    }
}

// Ref/LoginMode.cpp:996, 1139, 1629: every failed Connect() shows
// MsgStr(MSI_SERVER_CONNECTION_FAILED) before returning to the login screen.
// The rebuilt client adds the address and the socket reason so a wrong
// char_ip/map_ip in the server config is visible without reading the log.
std::string ConnectionFailureText(const char* serverKind)
{
    const char* reason = CRagConnection::instance()->GetLastConnectError();
    char message[512] = {};
    if (reason && *reason) {
        std::snprintf(message, sizeof(message),
            "Failed to connect to the %s.\n\n%s\n\n"
            "The address comes from the server you are logging in to "
            "(rAthena: char_ip in conf/char_athena.conf, map_ip in conf/map_athena.conf).",
            serverKind, reason);
    } else {
        std::snprintf(message, sizeof(message), "Failed to connect to the %s.", serverKind);
    }
    return message;
}

u8 GetAccountType()
{
    if (g_serverType == ServerSakray) {
        switch (g_serviceType) {
        case ServiceAmerica: return 14;
        case ServiceJapan: return 9;
        case ServiceChina: return 4;
        case ServiceTaiwan: return 5;
        case ServiceThai: return 10;
        case ServiceIndonesia: return 13;
        case ServicePhilippine: return 18;
        case ServiceMalaysia: return 16;
        case ServiceSingapore: return 17;
        case ServiceGermany: return 20;
        case ServiceIndia: return 21;
        case ServiceBrazil: return 22;
        case ServiceAustralia: return 23;
        case ServiceVietnam: return 33;
        default: return 2;
        }
    }

    if (g_serverType == ServerPK) {
        switch (g_serviceType) {
        case ServiceJapan: return 28;
        case ServiceThai: return 29;
        case ServiceIndonesia: return 34;
        case ServicePhilippine: return 27;
        case ServiceVietnam: return 32;
        default: return 0;
        }
    }

    switch (g_serviceType) {
    case ServiceAmerica: return 1;
    case ServiceJapan: return 3;
    case ServiceChina: return 4;
    case ServiceTaiwan: return 5;
    case ServiceThai: return 7;
    case ServiceIndonesia: return 12;
    case ServicePhilippine: return 15;
    case ServiceMalaysia: return 16;
    case ServiceSingapore: return 17;
    case ServiceGermany: return 20;
    case ServiceIndia: return 21;
    case ServiceBrazil: return 22;
    case ServiceAustralia: return 23;
    case ServiceRussia: return 25;
    case ServiceVietnam: return 26;
    case ServiceChile: return 30;
    case ServiceFrance: return 31;
    default: return 0;
    }
}

u32 ResolveAccountLoginVersion()
{
    int configuredVersionOverride = 0;
    if (TryLoadSettingsIniInt("Login", "ClientVersionOverride", &configuredVersionOverride)) {
        if (configuredVersionOverride > 0) {
            return static_cast<u32>(configuredVersionOverride);
        }

        DbgError("[Login] Ignoring invalid ClientVersionOverride=%d; expected a positive integer\n",
               configuredVersionOverride);
    }

    int configuredOverride = 0;
    if (TryLoadSettingsIniInt("Login", "ClientDateOverride", &configuredOverride)) {
        const u32 overrideVersion = configuredOverride > 0 ? static_cast<u32>(configuredOverride) : 0;
        if (overrideVersion >= 20000000u) {
            return overrideVersion;
        }

        DbgError("[Login] Ignoring invalid ClientDateOverride=%d; expected yyyymmdd-style date\n",
               configuredOverride);
    }

    const u32 configuredVersion = g_version > 0 ? static_cast<u32>(g_version) : 0;
    int useRawClientInfoVersion = 0;
    if (TryLoadSettingsIniInt("Login", "UseRawClientInfoVersion", &useRawClientInfoVersion)
        && useRawClientInfoVersion != 0
        && configuredVersion > 0) {
        return configuredVersion;
    }

    if (configuredVersion >= 20000000u) {
        return configuredVersion;
    }

    return ro::net::GetActiveAccountLoginPacketProfile().clientDate;
}

bool TryLoadLoginSettingInt(const char* key, int* value)
{
    return TryLoadSettingsIniInt("Login", key, value);
}

bool ShouldSendConnectInfoChangedOnLogin()
{
    int sendConnectInfoChanged = 0;
    if (TryLoadLoginSettingInt("SendConnectInfoChanged", &sendConnectInfoChanged)) {
        return sendConnectInfoChanged != 0;
    }

    return false;
}

bool UsesLoginChannelPacket();

enum class AccountLoginPacketKind {
    Legacy,
    LoginChannel,
    LoginPcBang,
    Login3,
    Login4,
    SsoPassword,
};

AccountLoginPacketKind ResolveAccountLoginPacketKind()
{
    std::string overrideValue = LoadSettingsIniString("Login", "AccountLoginPacket", "");
    std::transform(overrideValue.begin(), overrideValue.end(), overrideValue.begin(), [](unsigned char ch) {
        return static_cast<char>(std::tolower(ch));
    });

    if (!overrideValue.empty()) {
        if (overrideValue == "64" || overrideValue == "0x64" || overrideValue == "plain" || overrideValue == "legacy") {
            return AccountLoginPacketKind::Legacy;
        }
        if (overrideValue == "2b0" || overrideValue == "0x2b0" || overrideValue == "channel" || overrideValue == "login_channel") {
            return AccountLoginPacketKind::LoginChannel;
        }
        if (overrideValue == "277" || overrideValue == "0x277" || overrideValue == "pcbang" || overrideValue == "login_pcbang") {
            return AccountLoginPacketKind::LoginPcBang;
        }
        if (overrideValue == "1fa" || overrideValue == "0x1fa" || overrideValue == "login3") {
            return AccountLoginPacketKind::Login3;
        }
        if (overrideValue == "27c" || overrideValue == "0x27c" || overrideValue == "login4") {
            return AccountLoginPacketKind::Login4;
        }
        if (overrideValue == "0825" || overrideValue == "0x0825" || overrideValue == "sso-password") {
            return AccountLoginPacketKind::SsoPassword;
        }

        DbgError("[Login] Ignoring invalid AccountLoginPacket override '%s'\n", overrideValue.c_str());
    }

    return UsesLoginChannelPacket() ? AccountLoginPacketKind::LoginChannel : AccountLoginPacketKind::Legacy;
}

u8 ResolveAccountClientType()
{
    int configuredClientType = -1;
    if (TryLoadLoginSettingInt("ClientTypeOverride", &configuredClientType)
        && configuredClientType >= 0
        && configuredClientType <= 255) {
        return static_cast<u8>(configuredClientType);
    }

    return GetAccountType();
}

bool UsesLoginChannelPacket()
{
    int forceLoginChannel = -1;
    if (TryLoadLoginSettingInt("ForceLoginChannel", &forceLoginChannel)) {
        return forceLoginChannel != 0;
    }

    return g_serviceType == ServiceKorea;
}

bool ShouldRequestPasswordHashOnConnect()
{
    const auto kind = ResolveAccountLoginPacketKind();
    if (kind == AccountLoginPacketKind::SsoPassword) return false;
    if (kind == AccountLoginPacketKind::Login3) {
        return true;
    }

    int forcePasswordHash = 0;
    if (TryLoadLoginSettingInt("ForcePasswordHashRequest", &forcePasswordHash)) {
        return forcePasswordHash != 0;
    }

    return g_passwordEncrypt != 0;
}

bool HasConfiguredClientHashSetting()
{
    return !LoadSettingsIniString("Login", "ClientHashOverrideMd5", "").empty()
        || !LoadSettingsIniString("Login", "ClientHashSourceExe", "").empty();
}

bool ShouldSendExeHash()
{
    return g_serviceType == ServiceKorea || g_serviceType == ServiceIndonesia || HasConfiguredClientHashSetting();
}

int HexNibbleValue(char ch)
{
    if (ch >= '0' && ch <= '9') {
        return ch - '0';
    }
    if (ch >= 'A' && ch <= 'F') {
        return 10 + (ch - 'A');
    }
    if (ch >= 'a' && ch <= 'f') {
        return 10 + (ch - 'a');
    }
    return -1;
}

bool TryParseMd5HexString(const std::string& text, std::array<u8, 16>* digest)
{
    if (!digest) {
        return false;
    }

    std::string compact;
    compact.reserve(text.size());
    for (char ch : text) {
        if (HexNibbleValue(ch) >= 0) {
            compact.push_back(ch);
        }
    }

    if (compact.size() != 32) {
        return false;
    }

    for (size_t index = 0; index < digest->size(); ++index) {
        const int high = HexNibbleValue(compact[index * 2]);
        const int low = HexNibbleValue(compact[index * 2 + 1]);
        if (high < 0 || low < 0) {
            return false;
        }
        (*digest)[index] = static_cast<u8>((high << 4) | low);
    }
    return true;
}

std::array<u8, 16> MakeDigestFromBytes(const u8 (&bytes)[16])
{
    std::array<u8, 16> digest{};
    std::memcpy(digest.data(), bytes, sizeof(bytes));
    return digest;
}

bool TryComputeFileMd5(const std::filesystem::path& filePath, std::array<u8, 16>* digest)
{
    if (!digest) {
        return false;
    }

    const std::string nativePath = filePath.string();
    if (nativePath.empty()) {
        return false;
    }

    FILE* file = std::fopen(nativePath.c_str(), "rb");
    if (!file) {
        return false;
    }

    if (std::fseek(file, 0, SEEK_END) != 0) {
        std::fclose(file);
        return false;
    }

    const long fileSize = std::ftell(file);
    if (fileSize <= 0 || std::fseek(file, 0, SEEK_SET) != 0) {
        std::fclose(file);
        return false;
    }

    std::vector<u8> fileBytes(static_cast<size_t>(fileSize));
    const size_t bytesRead = std::fread(fileBytes.data(), 1, fileBytes.size(), file);
    std::fclose(file);
    if (bytesRead != fileBytes.size()) {
        return false;
    }

    *digest = ro::cipher::ComputeMd5(fileBytes.data(), fileBytes.size());
    return true;
}

bool TryResolveConfiguredClientHash(std::array<u8, 16>* digest)
{
    if (!digest) {
        return false;
    }

    const std::string overrideMd5 = LoadSettingsIniString("Login", "ClientHashOverrideMd5", "");
    if (!overrideMd5.empty() && TryParseMd5HexString(overrideMd5, digest)) {
        DbgLog("[Login] Using configured ClientHashOverrideMd5 value\n");
        return true;
    }
    if (!overrideMd5.empty()) {
        DbgError("[Login] Ignoring invalid ClientHashOverrideMd5 value: '%s'\n", overrideMd5.c_str());
    }

    const std::string overrideExe = LoadSettingsIniString("Login", "ClientHashSourceExe", "");
    if (overrideExe.empty()) {
        return false;
    }

    std::filesystem::path sourcePath(overrideExe);
    if (sourcePath.is_relative()) {
        sourcePath = GetOpenMidgardIniPath().parent_path() / sourcePath;
    }
    if (!TryComputeFileMd5(sourcePath, digest)) {
        DbgError("[Login] Failed to compute MD5 from ClientHashSourceExe='%s'\n", sourcePath.string().c_str());
        return false;
    }

    DbgLog("[Login] Using configured ClientHashSourceExe='%s'\n", sourcePath.string().c_str());
    return true;
}

bool TryResolveExecutableHashPayload(std::array<u8, 16>* digest)
{
    if (!digest) {
        return false;
    }

    if (TryResolveConfiguredClientHash(digest)) {
        return true;
    }

    if (g_serviceType == ServiceIndonesia || (g_serviceType == ServiceKorea && g_serverType == ServerSakray)) {
        char exePath[260] = {};
        if (GetModuleFileNameA(nullptr, exePath, static_cast<DWORD>(sizeof(exePath))) > 0
            && TryComputeFileMd5(std::filesystem::path(exePath), digest)) {
            return true;
        }
    }

    if (g_serviceType == ServiceIndonesia && g_serverType == ServerSakray) {
        *digest = MakeDigestFromBytes(kIndonesiaSakrayHash);
        return true;
    }
    if (g_serverType == ServerSakray) {
        *digest = MakeDigestFromBytes(kStockSakrayHash);
        return true;
    }
    if (g_serverType == ServerNormal) {
        *digest = MakeDigestFromBytes(kStockMainHash);
        return true;
    }

    return false;
}

void FormatDigestHex(const std::array<u8, 16>& digest, char* buffer, size_t bufferSize)
{
    if (!buffer || bufferSize == 0) {
        return;
    }

    buffer[0] = '\0';
    size_t offset = 0;
    for (u8 byte : digest) {
        if (offset + 2 >= bufferSize) {
            break;
        }
        const int written = std::snprintf(buffer + offset, bufferSize - offset, "%02X", static_cast<unsigned int>(byte));
        if (written <= 0) {
            break;
        }
        offset += static_cast<size_t>(written);
    }
}

void FillLocalIpString(char* destination, size_t destinationSize)
{
    CopyCString(destination, destinationSize, "127.0.0.1");
    char hostName[100] = {};
    if (gethostname(hostName, sizeof(hostName)) != 0) {
        return;
    }

    hostent* host = gethostbyname(hostName);
    if (!host || !host->h_addr_list || !host->h_addr_list[0]) {
        return;
    }

    const char* ip = inet_ntoa(*reinterpret_cast<in_addr*>(host->h_addr_list[0]));
    if (ip && *ip) {
        CopyCString(destination, destinationSize, ip);
    }
}

void FillMacString(char* destination, size_t destinationSize)
{
    CopyCString(destination, destinationSize, "111111111111");
}

constexpr unsigned int kMenuOverlayTransparentKey = 0x00FF00FFu;

bool EnsureOverlayComposeSurface(int width, int height, ArgbDibSurface* composeSurface)
{
    return composeSurface && composeSurface->EnsureSize(width, height);
}

void ClearOverlayComposeBits(void* composeBits, int width, int height)
{
    if (!composeBits || width <= 0 || height <= 0) {
        return;
    }

    unsigned int* pixels = static_cast<unsigned int*>(composeBits);
    std::fill_n(pixels, static_cast<size_t>(width) * static_cast<size_t>(height), kMenuOverlayTransparentKey);
}

void ConvertOverlayComposeBitsToAlpha(void* composeBits, int width, int height)
{
    if (!composeBits || width <= 0 || height <= 0) {
        return;
    }

    unsigned int* pixels = static_cast<unsigned int*>(composeBits);
    const size_t pixelCount = static_cast<size_t>(width) * static_cast<size_t>(height);
    for (size_t index = 0; index < pixelCount; ++index) {
        const unsigned int rgb = pixels[index] & 0x00FFFFFFu;
        pixels[index] = (rgb == (kMenuOverlayTransparentKey & 0x00FFFFFFu)) ? 0u : (0xFF000000u | rgb);
    }
}

void HashTokenValue(std::uint64_t* hash, std::uint64_t value)
{
    if (!hash) {
        return;
    }
    *hash ^= value;
    *hash *= 1099511628211ull;
}

void HashTokenString(std::uint64_t* hash, const std::string& value)
{
    if (!hash) {
        return;
    }
    for (unsigned char ch : value) {
        HashTokenValue(hash, static_cast<std::uint64_t>(ch));
    }
    HashTokenValue(hash, 0xFFull);
}

std::uint64_t ComputeLoginUiStateToken(int clientWidth, int clientHeight)
{
    std::uint64_t hash = 1469598103934665603ull;
    HashTokenValue(&hash, static_cast<std::uint64_t>(clientWidth));
    HashTokenValue(&hash, static_cast<std::uint64_t>(clientHeight));
    HashTokenString(&hash, g_windowMgr.m_loadedWallpaperPath);
    HashTokenString(&hash, g_windowMgr.GetLoginStatus());
    if (const auto* box = g_windowMgr.m_roomMessageBox) {
        HashTokenString(&hash, box->GetText());
        HashTokenValue(&hash, box->m_x);
        HashTokenValue(&hash, box->m_y);
        HashTokenValue(&hash, box->IsPressed());
        HashTokenValue(&hash, box->ScrollOffset());
    }
    HashTokenValue(&hash, static_cast<std::uint64_t>(GetSelectedClientInfoIndex()));
    if (g_windowMgr.m_selectServerWnd && g_windowMgr.m_selectServerWnd->m_show != 0) {
        HashTokenValue(&hash, static_cast<std::uint64_t>(g_windowMgr.m_selectServerWnd->GetHoverIndex()));
        HashTokenValue(&hash, static_cast<std::uint64_t>(g_windowMgr.m_selectServerWnd->GetSelectedIndex()));
        HashTokenValue(&hash, static_cast<std::uint64_t>(g_windowMgr.m_selectServerWnd->GetFirstServerIndex()));
    }
    if (g_windowMgr.m_loginWnd && g_windowMgr.m_loginWnd->m_show != 0) {
        HashTokenString(&hash, g_windowMgr.m_loginWnd->GetLoginText());
        HashTokenValue(&hash, g_windowMgr.m_loginWnd->GetLoginCursor());
        HashTokenValue(&hash, g_windowMgr.m_loginWnd->GetPasswordCursor());
        HashTokenValue(&hash, static_cast<std::uint64_t>(g_windowMgr.m_loginWnd->GetPasswordLength()));
        HashTokenValue(&hash, static_cast<std::uint64_t>(g_windowMgr.m_loginWnd->IsSaveAccountChecked() ? 1 : 0));
        HashTokenValue(&hash, static_cast<std::uint64_t>(g_windowMgr.m_loginWnd->IsPasswordFocused() ? 1 : 0));
    }
    if (g_windowMgr.m_selectCharWnd && g_windowMgr.m_selectCharWnd->m_show != 0) {
        HashTokenValue(&hash, static_cast<std::uint64_t>(g_windowMgr.m_selectCharWnd->GetSelectedSlotNumber()));
        HashTokenValue(&hash, static_cast<std::uint64_t>(g_windowMgr.m_selectCharWnd->GetCurrentPage()));
        UISelectCharWnd::SelectedCharacterDisplay selected{};
        if (g_windowMgr.m_selectCharWnd->GetSelectedCharacterDisplay(&selected) && selected.valid) {
            HashTokenString(&hash, selected.name);
            HashTokenString(&hash, selected.job);
            HashTokenValue(&hash, static_cast<std::uint64_t>(selected.level));
        }
    }
    if (g_windowMgr.m_makeCharWnd && g_windowMgr.m_makeCharWnd->m_show != 0) {
        UIMakeCharWnd::MakeCharDisplay makeChar{};
        if (g_windowMgr.m_makeCharWnd->GetMakeCharDisplay(&makeChar)) {
            HashTokenString(&hash, makeChar.name);
            HashTokenValue(&hash, makeChar.nameCursor);
            HashTokenValue(&hash, static_cast<std::uint64_t>(makeChar.nameFocused ? 1 : 0));
            for (int i = 0; i < 6; ++i) {
                HashTokenValue(&hash, static_cast<std::uint64_t>(makeChar.stats[i]));
            }
            HashTokenValue(&hash, static_cast<std::uint64_t>(makeChar.hairIndex));
            HashTokenValue(&hash, static_cast<std::uint64_t>(makeChar.hairColor));
        }
    }
    for (UIWindow* child : g_windowMgr.m_children) {
        if (!child) {
            continue;
        }
        HashTokenValue(&hash, static_cast<std::uint64_t>(static_cast<std::uintptr_t>(reinterpret_cast<std::uintptr_t>(child))));
        HashTokenValue(&hash, static_cast<std::uint64_t>(child->m_id));
        HashTokenValue(&hash, static_cast<std::uint64_t>(child->m_show));
        HashTokenValue(&hash, static_cast<std::uint64_t>(child->m_x));
        HashTokenValue(&hash, static_cast<std::uint64_t>(child->m_y));
        HashTokenValue(&hash, static_cast<std::uint64_t>(child->m_w));
        HashTokenValue(&hash, static_cast<std::uint64_t>(child->m_h));
        HashTokenValue(&hash, static_cast<std::uint64_t>(child->m_isDirty));
    }
    return hash;
}

void SyncRendererToWindowSize()
{
    GetRenderDevice().RefreshRenderSize();
    const int renderWidth = GetRenderDevice().GetRenderWidth();
    const int renderHeight = GetRenderDevice().GetRenderHeight();
    if (renderWidth <= 0 || renderHeight <= 0) {
        return;
    }

    if (g_renderer.m_width != renderWidth || g_renderer.m_height != renderHeight) {
        g_renderer.SetSize(renderWidth, renderHeight);
    }
}

bool QueueFullScreenOverlayQuad(CTexture* texture, int width, int height, float sortKey, int mtPreset)
{
    if (!texture || width <= 0 || height <= 0) {
        return false;
    }

    RPFace* face = g_renderer.BorrowNullRP();
    if (!face) {
        return false;
    }

    const float left = OverlayScreenEdge(0);
    const float top = OverlayScreenEdge(0);
    const float right = OverlayScreenEdge(width);
    const float bottom = OverlayScreenEdge(height);
    const unsigned int overlayContentWidth = texture->m_surfaceUpdateWidth > 0 ? texture->m_surfaceUpdateWidth : static_cast<unsigned int>(width);
    const unsigned int overlayContentHeight = texture->m_surfaceUpdateHeight > 0 ? texture->m_surfaceUpdateHeight : static_cast<unsigned int>(height);
    const float maxU = texture->m_w != 0 ? static_cast<float>(overlayContentWidth) / static_cast<float>(texture->m_w) : 1.0f;
    const float maxV = texture->m_h != 0 ? static_cast<float>(overlayContentHeight) / static_cast<float>(texture->m_h) : 1.0f;

    face->primType = D3DPT_TRIANGLESTRIP;
    face->verts = face->m_verts;
    face->numVerts = 4;
    face->indices = nullptr;
    face->numIndices = 0;
    face->tex = texture;
    face->mtPreset = mtPreset;
    face->cullMode = D3DCULL_NONE;
    face->srcAlphaMode = D3DBLEND_SRCALPHA;
    face->destAlphaMode = D3DBLEND_INVSRCALPHA;
    face->alphaSortKey = sortKey;

    face->m_verts[0] = { left, top, 0.0f, 1.0f, 0xFFFFFFFFu, 0xFF000000u, 0.0f, 0.0f };
    face->m_verts[1] = { right, top, 0.0f, 1.0f, 0xFFFFFFFFu, 0xFF000000u, maxU, 0.0f };
    face->m_verts[2] = { left, bottom, 0.0f, 1.0f, 0xFFFFFFFFu, 0xFF000000u, 0.0f, maxV };
    face->m_verts[3] = { right, bottom, 0.0f, 1.0f, 0xFFFFFFFFu, 0xFF000000u, maxU, maxV };
    g_renderer.AddRP(face, 1 | 8);
    return true;
}

bool QueueRectOverlayQuad(CTexture* texture, int left, int top, int width, int height, float sortKey, int mtPreset)
{
    if (!texture || width <= 0 || height <= 0) {
        return false;
    }

    RPFace* face = g_renderer.BorrowNullRP();
    if (!face) {
        return false;
    }

    const float quadLeft = OverlayScreenEdge(left);
    const float quadTop = OverlayScreenEdge(top);
    const float quadRight = OverlayScreenEdge(left + width);
    const float quadBottom = OverlayScreenEdge(top + height);
    const unsigned int overlayContentWidth = texture->m_surfaceUpdateWidth > 0 ? texture->m_surfaceUpdateWidth : static_cast<unsigned int>(width);
    const unsigned int overlayContentHeight = texture->m_surfaceUpdateHeight > 0 ? texture->m_surfaceUpdateHeight : static_cast<unsigned int>(height);
    const float maxU = texture->m_w != 0 ? static_cast<float>(overlayContentWidth) / static_cast<float>(texture->m_w) : 1.0f;
    const float maxV = texture->m_h != 0 ? static_cast<float>(overlayContentHeight) / static_cast<float>(texture->m_h) : 1.0f;

    face->primType = D3DPT_TRIANGLESTRIP;
    face->verts = face->m_verts;
    face->numVerts = 4;
    face->indices = nullptr;
    face->numIndices = 0;
    face->tex = texture;
    face->mtPreset = mtPreset;
    face->cullMode = D3DCULL_NONE;
    face->srcAlphaMode = D3DBLEND_SRCALPHA;
    face->destAlphaMode = D3DBLEND_INVSRCALPHA;
    face->alphaSortKey = sortKey;

    face->m_verts[0] = { quadLeft, quadTop, 0.0f, 1.0f, 0xFFFFFFFFu, 0xFF000000u, 0.0f, 0.0f };
    face->m_verts[1] = { quadRight, quadTop, 0.0f, 1.0f, 0xFFFFFFFFu, 0xFF000000u, maxU, 0.0f };
    face->m_verts[2] = { quadLeft, quadBottom, 0.0f, 1.0f, 0xFFFFFFFFu, 0xFF000000u, 0.0f, maxV };
    face->m_verts[3] = { quadRight, quadBottom, 0.0f, 1.0f, 0xFFFFFFFFu, 0xFF000000u, maxU, maxV };
    g_renderer.AddRP(face, 1 | 8);
    return true;
}

bool QueueLoginUiQuad()
{
    if (!g_hMainWnd) {
        return false;
    }

    RECT clientRect{};
    GetClientRect(g_hMainWnd, &clientRect);
    const int clientWidth = clientRect.right - clientRect.left;
    const int clientHeight = clientRect.bottom - clientRect.top;
    if (clientWidth <= 0 || clientHeight <= 0) {
        return false;
    }

    static ArgbDibSurface s_uiComposeSurface;
    static std::vector<unsigned int> s_qtUiComposePixels;
    static std::uint64_t s_uiStateToken = 0ull;
    static bool s_uiTextureValid = false;

    static CTexture* s_uiTexture = nullptr;
    static int s_uiTextureWidth = 0;
    static int s_uiTextureHeight = 0;
    static CTexture* s_qtUiOverlayTexture = nullptr;
    static int s_qtUiOverlayTextureWidth = 0;
    static int s_qtUiOverlayTextureHeight = 0;
    static bool s_qtUiOverlayTextureValid = false;
    if (!s_uiTexture || s_uiTextureWidth != clientWidth || s_uiTextureHeight != clientHeight) {
        delete s_uiTexture;
        s_uiTexture = new CTexture();
        if (!s_uiTexture || !s_uiTexture->Create(clientWidth, clientHeight, PF_A8R8G8B8, false)) {
            delete s_uiTexture;
            s_uiTexture = nullptr;
            s_uiTextureWidth = 0;
            s_uiTextureHeight = 0;
            return false;
        }
        s_uiTextureWidth = clientWidth;
        s_uiTextureHeight = clientHeight;
        s_uiTextureValid = false;
        s_uiStateToken = 0ull;
    }
    if (!s_qtUiOverlayTexture || s_qtUiOverlayTextureWidth != clientWidth || s_qtUiOverlayTextureHeight != clientHeight) {
        delete s_qtUiOverlayTexture;
        s_qtUiOverlayTexture = new CTexture();
        if (!s_qtUiOverlayTexture
            || !s_qtUiOverlayTexture->Create(clientWidth, clientHeight, PF_A8R8G8B8, false)) {
            delete s_qtUiOverlayTexture;
            s_qtUiOverlayTexture = nullptr;
            s_qtUiOverlayTextureWidth = 0;
            s_qtUiOverlayTextureHeight = 0;
            s_qtUiOverlayTextureValid = false;
        } else {
            s_qtUiOverlayTextureWidth = clientWidth;
            s_qtUiOverlayTextureHeight = clientHeight;
            s_qtUiOverlayTextureValid = false;
        }
    }

    const bool uiDirty = g_windowMgr.HasDirtyVisualState();
    const std::uint64_t uiStateToken = ComputeLoginUiStateToken(clientWidth, clientHeight);
    const bool needUiRefresh = !s_uiTextureValid || uiDirty || uiStateToken != s_uiStateToken;
    if (needUiRefresh) {
        const bool qtMenuRuntimeEnabled = IsQtUiRuntimeEnabled();
        const bool allowQtCpuBridge = qtMenuRuntimeEnabled
            && GetRenderDevice().GetBackendType() != RenderBackendType::Vulkan;
        bool renderedQtMenuOverlay = false;
        if (qtMenuRuntimeEnabled && s_qtUiOverlayTexture) {
            renderedQtMenuOverlay = RenderQtUiMenuOverlayTexture(
                s_qtUiOverlayTexture,
                clientWidth,
                clientHeight);
        }

        {
            static int s_lastLoggedMenuPath = -1;
            const int menuPath = renderedQtMenuOverlay ? 2 : (allowQtCpuBridge ? 1 : 0);
            if (menuPath != s_lastLoggedMenuPath) {
                DbgLog("[LoginMode] menu overlay path=%s qtEnabled=%d texture=%p size=%dx%d\n",
                    renderedQtMenuOverlay ? "native_texture" : (allowQtCpuBridge ? "cpu_bridge" : "legacy_gdi"),
                    qtMenuRuntimeEnabled ? 1 : 0,
                    s_qtUiOverlayTexture,
                    clientWidth,
                    clientHeight);
                s_lastLoggedMenuPath = menuPath;
            }
        }

        if (renderedQtMenuOverlay) {
            g_windowMgr.ClearDirtyVisualState();
            s_uiTextureValid = false;
        } else {
            if (!allowQtCpuBridge) {
                const bool composeReady = EnsureOverlayComposeSurface(clientWidth, clientHeight, &s_uiComposeSurface);
                if (!composeReady) {
                    return false;
                }

                if (g_windowMgr.m_wallpaperSurface && g_windowMgr.m_wallpaperSurface->HasSoftwarePixels()) {
                    g_windowMgr.DrawWallpaperToDC(s_uiComposeSurface.GetDC(), clientWidth, clientHeight);
                } else {
                    HBRUSH clearBrush = CreateSolidBrush(RGB(0, 0, 0));
                    FillRect(s_uiComposeSurface.GetDC(), &clientRect, clearBrush);
                    DeleteObject(clearBrush);
                }

                g_windowMgr.DrawVisibleWindowsToHdc(s_uiComposeSurface.GetDC(), true);
            } else {
                g_windowMgr.ClearDirtyVisualState();
            }

            unsigned int* overlayPixels = nullptr;
            if (allowQtCpuBridge) {
                const size_t pixelCount = static_cast<size_t>(clientWidth) * static_cast<size_t>(clientHeight);
                if (s_qtUiComposePixels.size() != pixelCount) {
                    s_qtUiComposePixels.assign(pixelCount, 0u);
                } else {
                    std::fill(s_qtUiComposePixels.begin(), s_qtUiComposePixels.end(), 0u);
                }
                overlayPixels = s_qtUiComposePixels.data();
            } else {
                ConvertOverlayComposeBitsToAlpha(s_uiComposeSurface.GetBits(), clientWidth, clientHeight);
                overlayPixels = s_uiComposeSurface.GetPixels();
            }
            if (allowQtCpuBridge) {
                CompositeQtUiMenuOverlay(
                    overlayPixels,
                    clientWidth,
                    clientHeight,
                    clientWidth * static_cast<int>(sizeof(unsigned int)));
            }
            s_uiTexture->Update(0,
                0,
                clientWidth,
                clientHeight,
                overlayPixels,
                true,
                clientWidth * static_cast<int>(sizeof(unsigned int)));
            s_uiTextureValid = true;
        }
        s_qtUiOverlayTextureValid = renderedQtMenuOverlay;
        s_uiStateToken = uiStateToken;
    }

    bool queuedAnyUi = false;
    if (s_uiTextureValid) {
        queuedAnyUi = QueueFullScreenOverlayQuad(s_uiTexture, clientWidth, clientHeight, 1.0f, 3);
    }
    if (s_qtUiOverlayTextureValid) {
        queuedAnyUi = QueueFullScreenOverlayQuad(s_qtUiOverlayTexture, clientWidth, clientHeight, 2.0f, 3) || queuedAnyUi;
    }
    return queuedAnyUi;
}

bool QueueMenuCursorOverlayQuad(int cursorActNum, u32 mouseAnimStartTick)
{
    if (!g_hMainWnd) {
        return false;
    }

    RECT clientRect{};
    GetClientRect(g_hMainWnd, &clientRect);
    const int clientWidth = clientRect.right - clientRect.left;
    const int clientHeight = clientRect.bottom - clientRect.top;
    if (clientWidth <= 0 || clientHeight <= 0) {
        return false;
    }

    POINT cursorPos{};
    if (!GetModeCursorClientPos(&cursorPos)) {
        return false;
    }

    RECT cursorBounds{};
    ModeCursorFrame cursorFrame{};
    const bool hasCustomBounds = GetModeCursorDrawBounds(cursorActNum, mouseAnimStartTick, &cursorBounds, cursorFrame);
    const int textureWidth = hasCustomBounds ? (std::max)(1, static_cast<int>(cursorBounds.right - cursorBounds.left)) : 32;
    const int textureHeight = hasCustomBounds ? (std::max)(1, static_cast<int>(cursorBounds.bottom - cursorBounds.top)) : 32;
    const int drawOriginX = hasCustomBounds ? -(std::min)(0, static_cast<int>(cursorBounds.left)) : 0;
    const int drawOriginY = hasCustomBounds ? -(std::min)(0, static_cast<int>(cursorBounds.top)) : 0;
    const int left = hasCustomBounds ? cursorPos.x + (std::min)(0, static_cast<int>(cursorBounds.left)) : cursorPos.x;
    const int top = hasCustomBounds ? cursorPos.y + (std::min)(0, static_cast<int>(cursorBounds.top)) : cursorPos.y;
    static std::vector<unsigned int> s_cursorComposePixels;
    static bool s_cursorTextureValid = false;
    static CTexture* s_cursorTexture = nullptr;
    static int s_cursorTextureWidth = 0;
    static int s_cursorTextureHeight = 0;
    static std::uint64_t s_cursorStateToken = 0ull;
    if (!s_cursorTexture || s_cursorTextureWidth != textureWidth || s_cursorTextureHeight != textureHeight) {
        delete s_cursorTexture;
        s_cursorTexture = new CTexture();
        if (!s_cursorTexture || !s_cursorTexture->Create(textureWidth, textureHeight, PF_A8R8G8B8, false)) {
            delete s_cursorTexture;
            s_cursorTexture = nullptr;
            s_cursorTextureWidth = 0;
            s_cursorTextureHeight = 0;
            return false;
        }
        s_cursorTextureWidth = textureWidth;
        s_cursorTextureHeight = textureHeight;
        s_cursorTextureValid = false;
        s_cursorStateToken = 0ull;
        s_cursorComposePixels.assign(static_cast<size_t>(textureWidth) * static_cast<size_t>(textureHeight), 0u);
    } else if (s_cursorComposePixels.size() != static_cast<size_t>(textureWidth) * static_cast<size_t>(textureHeight)) {
        s_cursorComposePixels.assign(static_cast<size_t>(textureWidth) * static_cast<size_t>(textureHeight), 0u);
    }

    std::uint64_t cursorStateToken = 1469598103934665603ull;
    HashTokenValue(&cursorStateToken, static_cast<std::uint64_t>(cursorActNum));
    HashTokenValue(&cursorStateToken, static_cast<std::uint64_t>(cursorFrame.visualToken));
    HashTokenValue(&cursorStateToken, static_cast<std::uint64_t>(static_cast<unsigned int>(textureWidth)));
    HashTokenValue(&cursorStateToken, static_cast<std::uint64_t>(static_cast<unsigned int>(textureHeight)));

    if (!s_cursorTextureValid || cursorStateToken != s_cursorStateToken) {
        std::fill(s_cursorComposePixels.begin(), s_cursorComposePixels.end(), 0u);
        if (!DrawModeCursorFrameToArgb(
            s_cursorComposePixels.data(),
            textureWidth,
            textureHeight,
            drawOriginX,
            drawOriginY,
            cursorActNum,
            cursorFrame.elapsed)) {
            return false;
        }
        s_cursorTexture->Update(0,
            0,
            textureWidth,
            textureHeight,
            s_cursorComposePixels.data(),
            true,
            textureWidth * static_cast<int>(sizeof(unsigned int)));
        s_cursorTextureValid = true;
        s_cursorStateToken = cursorStateToken;
    }

    RPFace* face = g_renderer.BorrowNullRP();
    if (!face) {
        return false;
    }

    const unsigned int overlayContentWidth = s_cursorTexture->m_surfaceUpdateWidth > 0 ? s_cursorTexture->m_surfaceUpdateWidth : static_cast<unsigned int>(textureWidth);
    const unsigned int overlayContentHeight = s_cursorTexture->m_surfaceUpdateHeight > 0 ? s_cursorTexture->m_surfaceUpdateHeight : static_cast<unsigned int>(textureHeight);
    const float maxU = s_cursorTexture->m_w != 0 ? static_cast<float>(overlayContentWidth) / static_cast<float>(s_cursorTexture->m_w) : 1.0f;
    const float maxV = s_cursorTexture->m_h != 0 ? static_cast<float>(overlayContentHeight) / static_cast<float>(s_cursorTexture->m_h) : 1.0f;
    const float quadLeft = static_cast<float>(left);
    const float quadTop = static_cast<float>(top);
    const float quadRight = static_cast<float>(left + textureWidth);
    const float quadBottom = static_cast<float>(top + textureHeight);

    face->primType = D3DPT_TRIANGLESTRIP;
    face->verts = face->m_verts;
    face->numVerts = 4;
    face->indices = nullptr;
    face->numIndices = 0;
    face->tex = s_cursorTexture;
    face->mtPreset = 0;
    face->cullMode = D3DCULL_NONE;
    face->srcAlphaMode = D3DBLEND_SRCALPHA;
    face->destAlphaMode = D3DBLEND_INVSRCALPHA;
    // The Qt menu image is a full-screen quad at sort key 2. Equal keys are
    // ordered by face pointer, so the menu was covering this cursor. The
    // in-game HUD sits at 1 and leaves 2 for the cursor.
    face->alphaSortKey = 3.0f;
    face->m_verts[0] = { quadLeft, quadTop, 0.0f, 1.0f, 0xFFFFFFFFu, 0xFF000000u, 0.0f, 0.0f };
    face->m_verts[1] = { quadRight, quadTop, 0.0f, 1.0f, 0xFFFFFFFFu, 0xFF000000u, maxU, 0.0f };
    face->m_verts[2] = { quadLeft, quadBottom, 0.0f, 1.0f, 0xFFFFFFFFu, 0xFF000000u, 0.0f, maxV };
    face->m_verts[3] = { quadRight, quadBottom, 0.0f, 1.0f, 0xFFFFFFFFu, 0xFF000000u, maxU, maxV };
    g_renderer.AddRP(face, 1 | 8);
    return true;
}

} // namespace

void SetPendingLoginStatus(const char* status, bool showErrorDialog)
{
    g_pendingLoginStatus = status ? status : "";
    g_pendingLoginErrorDialog = showErrorDialog && !g_pendingLoginStatus.empty();
}

bool AdoptPendingLoginStatus(std::string& deferredStatus)
{
    if (!g_pendingLoginStatus.empty()) {
        deferredStatus.swap(g_pendingLoginStatus);
    }
    g_pendingLoginStatus.clear();
    return std::exchange(g_pendingLoginErrorDialog, false);
}

std::string ConsumeDeferredLoginStatus(std::string& deferredStatus, const char* normalStatus)
{
    if (deferredStatus.empty()) {
        return normalStatus ? normalStatus : "";
    }

    std::string status;
    status.swap(deferredStatus);
    return status;
}

CLoginMode::CLoginMode() 
        : m_numServer(0), m_serverSelected(0), m_numChar(0),
            m_selectedCharIndex(0), m_selectedCharSlot(0), m_pendingDeleteCharGid(0), m_pendingDeleteCharSlot(-1), m_subModeStartTime(0),
    m_syncRequestTime(0), m_waitingForPasswordHash(false), m_wndWait(nullptr), m_multiLang(0),
      m_nSelectedAccountNo(0), m_nSelectedAccountNo2(0),
    m_zonePort(0)
{
    m_multiLang=g_multiLang;g_multiLang=false;
    std::memset(m_charParam, 0, sizeof(m_charParam));
    std::memset(m_makingCharName, 0, sizeof(m_makingCharName));
    std::memset(m_emaiAddress, 0, sizeof(m_emaiAddress));
    std::memset(m_userPassword, 0, sizeof(m_userPassword));
    std::memset(m_userId, 0, sizeof(m_userId));
    std::memset(m_serverInfo, 0, sizeof(m_serverInfo));
    std::memset(m_charInfo, 0, sizeof(m_charInfo));
    std::memset(m_zoneAddr, 0, sizeof(m_zoneAddr));
}

CLoginMode::~CLoginMode() {
    g_multiLang=m_multiLang!=0;
    // Login loads and selects clientinfo after saving the incoming language mode.
    ApplySourceChatLanguageMode();
}

void CLoginMode::OnInit(const char* worldName) {
    WarmSpriteFilter();
    (void)worldName;

    m_pendingLoginError.clear();
    m_deferredLoginErrorDialog = AdoptPendingLoginStatus(m_deferredLoginStatus);
    m_loopCond = 1;
    m_isConnected = 0;
    m_nextSubMode = -1;
    m_characterRequest = CharacterRequest::None;
    m_characterListRequestedAt.reset();
    m_characterKeepaliveTick.reset();
    ResetAccountLoginHandshake();
    m_subModeCnt = 0;

    if (!LoadClientInfoCandidates()) {
        m_strErrorInfo = "Unable to load client info; using fallback account endpoint 127.0.0.1:6900.";
        g_accountAddr = "127.0.0.1";
        g_accountPort = "6900";
    } else if (GetClientInfoConnectionCount() > 1) {
        SetLoginStatus("Login: select a server before connecting.");
    }

    m_wallPaperBmpName = ChooseLoginWallpaperName();
    g_session.m_petStatus = {};
    g_session.m_digitClock = {};
    g_session.ClearInventoryItems();
    ro::commerce::Reset();
    g_windowMgr.ClearChatEvents();
    g_windowMgr.RemoveAllWindows();
    g_windowMgr.SetLoginWallpaper(m_wallPaperBmpName);

    m_subMode = LoginSubMode_Login;
    const bool pendingReturnToCharSelect = g_session.m_pendingReturnToCharSelect != 0;
    g_session.m_pendingReturnToCharSelect = 0;
    if (pendingReturnToCharSelect && CanReturnToCharacterSelect()) {
        m_subMode = LoginSubMode_ConnectChar;
    }
    m_selectedCharIndex = 0;
    m_selectedCharSlot = 0;
    m_characterSlotToShow.reset();
    if (GetClientInfoConnectionCount() <= 1) {
        SetLoginStatus("Login: ready.");
    }

    CAudio* audio = CAudio::GetInstance();
    if (audio) {
        audio->PlayBGM("bgm\\01.mp3");
    }

    OnChangeState(m_subMode);
}

void CLoginMode::OnExit() {
    ResetAccountLoginHandshake();
    m_zoneEntrySentAt.reset();
    m_characterListRequestedAt.reset();
    m_characterKeepaliveTick.reset();
    m_characterBlocks.clear();
    ResetScheduledDeletion();
    g_session.InvalidatePartyPositions();
    RefreshMainWindowTitle();
}

int CLoginMode::OnRun() {
    WarmSpriteFilter();
    if (m_nextSubMode != -1) {
        const int nextSubMode = m_nextSubMode;
        DbgLog("[Login] switching state %d -> %d\n", m_subMode, nextSubMode);
        m_subMode = nextSubMode;
        m_subModeCnt = 0;
        m_nextSubMode = -1;
        OnChangeState(nextSubMode);
    }

    OnUpdate();

    ++m_subModeCnt;
    return 1;
}

void CLoginMode::OnUpdate() {
    MainLoopWatchdogSetStage("Login:SyncRendererToWindowSize");
    SyncRendererToWindowSize();

    if (m_isConnected) {
        MainLoopWatchdogSetStage("Login:PollNetwork");
        PollNetwork();
        if (m_isConnected && !CRagConnection::instance()->IsOpen()) {
            const CRagConnection::ReceiveError receiveError = CRagConnection::instance()->GetLastReceiveError();
            if (m_zoneEntrySentAt) {
                const char* message = receiveError == CRagConnection::ReceiveError::AccountIdEchoMismatch
                    ? "Map server replied with a different account ID. Sign in again to retry."
                    : receiveError == CRagConnection::ReceiveError::UnknownOpcode
                        ? "Map server sent an unknown packet before world entry. Sign in again to retry."
                    : receiveError == CRagConnection::ReceiveError::InvalidVariableLength
                        ? "Map server sent a malformed packet before world entry. Sign in again to retry."
                        : "Map server closed the connection before world entry. Sign in again to retry.";
                ResetAccountLoginHandshake();
                FailZoneEntry(message);
                return;
            }
            const char* message = receiveError == CRagConnection::ReceiveError::UnknownOpcode
                ? "Login error: server sent an unknown packet; connection closed."
                : receiveError == CRagConnection::ReceiveError::InvalidVariableLength
                    ? "Login error: server sent a malformed variable-length packet; connection closed."
                    : (m_subMode == LoginSubMode_ConnectAccount)
                ? (m_waitingForPasswordHash
                    ? "Login server closed the connection while waiting for the password-hash challenge response."
                    : (m_accountLoginSentAt
                        ? "Login server closed the connection after the account login request. The server likely rejected the login packet shape, client type, or password mode without returning a RO error packet."
                        : "Login server closed the connection before authentication completed."))
                : m_characterRequest == CharacterRequest::Create
                    ? "Login: char server disconnected during creation. Sign in again to check whether the character was created."
                : m_characterRequest == CharacterRequest::Select
                    ? "Login: char server disconnected during selection. Sign in again to retry."
                : (m_characterRequest == CharacterRequest::Delete || m_characterRequest == CharacterRequest::ScheduledDelete)
                    ? "Login: char server disconnected during deletion. Sign in again to check the character list."
                : (m_subMode == LoginSubMode_ConnectChar)
                    ? "Char server closed the connection before returning the character list."
                : "Server closed the connection.";
            DbgLog("[Login] connection dropped in submode %d\n", m_subMode);
            SetLoginStatus(message);
            m_pendingLoginError = message;
            m_deferredLoginStatus = message;
            m_isConnected = 0;
            m_zoneEntrySentAt.reset();
            m_characterListRequestedAt.reset();
            m_characterRequest = CharacterRequest::None;
            m_pendingDeleteCharGid = 0;
            m_pendingDeleteCharSlot = -1;
            m_pendingDeleteCharKey.clear();
            ResetScheduledDeletion();
            ResetAccountLoginHandshake();
            m_nextSubMode = LoginSubMode_Login;
            return;
        }
        UpdateAccountHashTimeout(GetTickCount());
        UpdateAccountLoginTimeout(GetTickCount());
        UpdateCharacterListTimeout(GetTickCount());
        UpdateCharacterRequestTimeout(GetTickCount());
        UpdateZoneEntryTimeout(GetTickCount());
        UpdateCharacterKeepalive(GetTickCount());
    }

    MainLoopWatchdogSetStage("Login:UIWindowMgr::OnProcess");
    g_windowMgr.OnProcess();
    POINT cursor{};
    if (GetModeCursorClientPos(&cursor)) {
        const bool scaled = IsQtUiRuntimeEnabled();
        const bool hand = g_windowMgr.UsesHandCursorAt(
            scaled ? UiScaleRawToLogicalCoordinate(cursor.x) : cursor.x,
            scaled ? UiScaleRawToLogicalCoordinate(cursor.y) : cursor.y);
        SetCursorAction(hand ? CursorAction::UiHand : CursorAction::Arrow);
    }
    const bool hasLegacyDevice = GetRenderDevice().GetLegacyDevice() != nullptr;
    if (!hasLegacyDevice) {
        MainLoopWatchdogSetStage("Login:Clear");
        g_renderer.ClearBackground();
        g_renderer.Clear(0);
        MainLoopWatchdogSetStage("Login:QueueLoginUiQuad");
        const bool queuedUi = QueueLoginUiQuad();
        if (queuedUi) {
            MainLoopWatchdogSetStage("Login:QueueMenuCursorOverlayQuad");
            QueueMenuCursorOverlayQuad(m_cursorActNum, m_mouseAnimStartTick);
            MainLoopWatchdogSetStage("Login:DrawScene");
            g_renderer.DrawScene();
            MainLoopWatchdogSetStage("Login:Flip");
            g_renderer.Flip(false);
        } else {
            MainLoopWatchdogSetStage("Login:UIWindowMgr::OnDraw");
            g_windowMgr.OnDraw();
            if (!IsQtUiRuntimeEnabled()) {
                MainLoopWatchdogSetStage("Login:DrawModeCursor");
                DrawModeCursor(m_cursorActNum, m_mouseAnimStartTick);
            }
        }
    } else {
        MainLoopWatchdogSetStage("Login:UIWindowMgr::OnDraw(legacy)");
        g_windowMgr.OnDraw();
    }
    if (hasLegacyDevice) {
        MainLoopWatchdogSetStage("Login:DrawModeCursor(legacy)");
        DrawModeCursor(m_cursorActNum, m_mouseAnimStartTick);
    }

    MainLoopWatchdogSetStage("Login:Sleep");
    Sleep(1);
}

msgresult_t CLoginMode::SendMsg(int msg, msgparam_t wparam, msgparam_t lparam, msgparam_t extra) {
    switch (msg) {
    case LoginMsg_RequestConnect:
        m_nextSubMode = LoginSubMode_ConnectAccount;
        SetLoginStatus("Login: connect requested.");
        return 1;

    case LoginMsg_SelectClientInfo:
        if (wparam >= 0 && wparam < GetClientInfoConnectionCount()) {
            const int clientIndex = static_cast<int>(wparam);
            SelectClientInfo(clientIndex);
            const std::vector<ClientInfoConnection>& connections = GetClientInfoConnections();
            const char* display = connections[clientIndex].display.empty()
                ? connections[clientIndex].address.c_str()
                : connections[clientIndex].display.c_str();
            char status[160] = {};
            std::snprintf(status, sizeof(status), "Login: selected server '%s'.", display ? display : "");
            SetLoginStatus(status);
            return 1;
        }
        return 0;

    case LoginMsg_SelectCharacterServer:
        if (m_subMode == LoginSubMode_ServerSelect && m_nextSubMode == -1
            && wparam >= 0 && wparam < m_numServer) {
            m_serverSelected = static_cast<int>(wparam);
            m_nextSubMode = LoginSubMode_ConnectChar;
            return 1;
        }
        return 0;

    case LoginMsg_SetPassword:
        CopyCString(m_userPassword, sizeof(m_userPassword), reinterpret_cast<const char*>(wparam));
        return 1;

    case LoginMsg_SetUserId:
        CopyCString(m_userId, sizeof(m_userId), reinterpret_cast<const char*>(wparam));
        return 1;

    case LoginMsg_ReturnToLogin:
    case LoginMsg_Disconnect:
        ResetAccountLoginHandshake();
        m_zoneEntrySentAt.reset();
        m_characterListRequestedAt.reset();
        m_characterKeepaliveTick.reset();
        ResetScheduledDeletion();
        m_characterRequest = CharacterRequest::None;
        m_pendingDeleteCharGid = 0;
        m_pendingDeleteCharSlot = -1;
        m_pendingDeleteCharKey.clear();
        CRagConnection::instance()->Disconnect();
        m_isConnected = 0;
        m_nextSubMode = LoginSubMode_Login;
        SetLoginStatus("Login: disconnected.");
        return 1;

    case LoginMsg_Quit:
        g_modeMgr.Quit();
        return 1;

    case LoginMsg_RequestAccount:
        SetLoginStatus("Login: account request flow not implemented yet.");
        return 1;

    case LoginMsg_Intro:
        SetLoginStatus("Login: intro action not implemented yet.");
        return 1;

    case LoginMsg_SaveAccount:
        SetLoginStatus(extra != 0 ? "Login: save account enabled." : "Login: save account disabled.");
        return 1;

    case LoginMsg_SetEmail:
        CopyCString(m_emaiAddress, sizeof(m_emaiAddress), reinterpret_cast<const char*>(wparam));
        return 1;

    case LoginMsg_GetEmail:
        return reinterpret_cast<msgresult_t>(GetEmail());

    case LoginMsg_GetMakingCharName:
        return reinterpret_cast<msgresult_t>(GetMakingCharName());

    case LoginMsg_SetMakingCharName:
        CopyCString(m_makingCharName, sizeof(m_makingCharName), reinterpret_cast<const char*>(wparam));
        return 1;

    case LoginMsg_GetCharParam:
        return reinterpret_cast<msgresult_t>(GetCharParam());

    case LoginMsg_SetCharParam:
        if (wparam != 0) {
            std::memcpy(m_charParam, reinterpret_cast<const void*>(wparam), sizeof(m_charParam));
        }
        return 1;

    case LoginMsg_GetCharInfo:
        return reinterpret_cast<msgresult_t>(GetCharInfo());

    case LoginMsg_GetCharCount:
        return m_numChar;

    case LoginMsg_RefreshCharacterRoster: {
        if (!m_isConnected || m_subMode != LoginSubMode_CharSelect || m_nextSubMode != -1
            || m_characterRequest != CharacterRequest::None
            || (!m_rosterCarriesRenameEligibility
                && ResolveAccountLoginVersion() != PacketProfile::PacketVer23LoginChain::kClientDate)) return 0;
        const char request[] = {static_cast<char>(0xA1), 0x09};
        if (!CRagConnection::instance()->SendPacket(request, sizeof(request))) return 0;
        m_threeCharacterRosterPage.clear();
        m_characterRequest = CharacterRequest::RosterRefresh;
        m_characterRequestSentAt = GetTickCount();
        SetLoginStatus("Login: refreshing the character list.");
        return 1;
    }

    case LoginMsg_MoveCharacterSlot: {
        constexpr int selectedSlotCount = 9;
        if (!CanChangeCharacterSlots() || wparam < 0 || wparam >= selectedSlotCount
            || lparam < 0 || lparam >= selectedSlotCount || wparam == lparam) return 0;
        auto* end = m_charInfo + m_numChar;
        const auto* source = std::find_if(m_charInfo, end, [wparam](const auto& entry) {
            return entry.CharNum == wparam;
        });
        const auto* target = std::find_if(m_charInfo, end, [lparam](const auto& entry) {
            return entry.CharNum == lparam;
        });
        if (source == end || !source->GID || source->GID != static_cast<u32>(extra)
            || m_scheduledDeletions.count(source->GID)
            || (target != end && m_scheduledDeletions.count(target->GID))) return 0;
        // The selected server reads only the two slot numbers and owns the move counter.
        const char request[] = {static_cast<char>(0xD4), 0x08, static_cast<char>(wparam), 0,
            static_cast<char>(lparam), 0, 0, 0};
        if (!CRagConnection::instance()->SendPacket(request, sizeof(request))) return 0;
        m_characterRequestGid = source->GID;
        m_slotMoveTarget = static_cast<int>(lparam);
        m_characterRequest = CharacterRequest::SlotMove;
        m_characterRequestSentAt = GetTickCount();
        SetLoginStatus("Login: waiting for the character slot move.");
        return 1;
    }

    case LoginMsg_RenameCharacter: {
        if (wparam < 0 || wparam >= m_numChar || !CanRenameCharacter(static_cast<int>(wparam))) return 0;
        const int index = static_cast<int>(wparam);
        const u32 cid = m_charInfo[index].GID;
        auto name = NormalizeRenameName(PromptCharacterRename());
        if (name.empty() || !CanRenameCharacter(index) || m_charInfo[index].GID != cid) return 0;
        if (name.size() >= sizeof(m_charInfo[index].name) || name.find('\0') != std::string::npos) {
            SetLoginStatus("Login: the character name exceeds the server's name field.");
            return 0;
        }
        const auto& current = m_charInfo[index].name;
        const auto* oldName = reinterpret_cast<const char*>(current);
        const auto oldLength = std::find(std::begin(current), std::end(current), '\0') - std::begin(current);
        if (name == std::string_view(oldName, oldLength)) {
            SetLoginStatus("Login: the character already has that name.");
            return 0;
        }
        std::array<u8, 34> request{0x8d, 0x02};
        std::memcpy(request.data() + 2, &g_session.m_aid, sizeof(g_session.m_aid));
        std::memcpy(request.data() + 6, &cid, sizeof(cid));
        std::memcpy(request.data() + 10, name.data(), name.size());
        if (!CRagConnection::instance()->SendPacket(reinterpret_cast<const char*>(request.data()), request.size())) return 0;
        m_characterRequestGid = cid;
        m_pendingCharacterName = std::move(name);
        m_characterRequest = CharacterRequest::RenameValidation;
        m_characterRequestSentAt = GetTickCount();
        SetLoginStatus("Login: validating the proposed character name.");
        return 1;
    }

    case LoginMsg_SelectCharacter:
        if (!m_isConnected || m_subMode != LoginSubMode_CharSelect || m_nextSubMode != -1
            || m_characterRequest != CharacterRequest::None) return 0;
        if (wparam >= 0 && wparam < m_numChar) {
            const int selectedIndex = static_cast<int>(wparam);
            const auto block = m_characterBlocks.find(m_charInfo[selectedIndex].GID);
            if (block != m_characterBlocks.end()) {
                const std::string message = block->second.empty() ? "Login: this character is blocked."
                    : "Login: this character is blocked until " + block->second + ".";
                SetLoginStatus(message.c_str());
                return 0;
            }
            if (m_scheduledDeletions.count(m_charInfo[selectedIndex].GID)) {
                SetLoginStatus("Login: this character is awaiting a deletion result or is queued for deletion.");
                return 0;
            }
            m_selectedCharIndex = selectedIndex;
            m_selectedCharSlot = static_cast<int>(m_charInfo[selectedIndex].CharNum);
            m_nextSubMode = LoginSubMode_SelectChar;
            return 1;
        }
        return 0;

    case LoginMsg_RequestMakeCharacter: {
        if (!m_isConnected || m_subMode != LoginSubMode_CharSelect || m_nextSubMode != -1
            || m_characterRequest != CharacterRequest::None
            || wparam < 0 || wparam >= static_cast<msgparam_t>(std::size(m_charInfo))) return 0;
        if (std::any_of(m_charInfo, m_charInfo + m_numChar,
                [wparam](const CHARACTER_INFO& entry) { return entry.CharNum == wparam; })) return 0;
        m_selectedCharSlot = static_cast<int>(wparam);
        m_nextSubMode = LoginSubMode_MakeChar;
        return 1;
    }

    case LoginMsg_RequestDeleteCharacter: {
        if (!m_isConnected) {
            SetLoginStatus("Login: not connected to the char server.");
            return 0;
        }

        if (m_subMode != LoginSubMode_CharSelect || m_nextSubMode != -1 || m_pendingDeleteCharGid
            || m_characterRequest != CharacterRequest::None) {
            return 0;
        }
        const int requestedSlot = static_cast<int>(wparam);
        const int deleteIndex = static_cast<int>(lparam);
        if (deleteIndex < 0 || deleteIndex >= m_numChar || m_charInfo[deleteIndex].CharNum != requestedSlot
            || !m_charInfo[deleteIndex].GID) {
            SetLoginStatus("Login: no character in the selected slot to delete.");
            return 0;
        }
        const u32 gid = m_charInfo[deleteIndex].GID;
        const auto stillSelected = [&] {
            return m_isConnected && m_subMode == LoginSubMode_CharSelect && m_nextSubMode == -1
                && m_characterRequest == CharacterRequest::None && !m_pendingDeleteCharGid && deleteIndex < m_numChar
                && m_charInfo[deleteIndex].CharNum == requestedSlot && m_charInfo[deleteIndex].GID == gid;
        };
        std::string deletionKey;
        const auto choice = ChooseCharacterDeletion(m_charInfo[deleteIndex], deletionKey);
        if (!stillSelected()) {
            return 0;
        }
        switch (choice) {
        case CharacterDeleteChoice::Reserve:
            return RequestScheduledDeletion(ScheduledDeleteAction::Reserve, gid);
        case CharacterDeleteChoice::Cancel:
            return RequestScheduledDeletion(ScheduledDeleteAction::Cancel, gid);
        case CharacterDeleteChoice::Confirm:
            if (!ConfirmCharacterDeletion(m_charInfo[deleteIndex]) || !stillSelected()) return 0;
            return RequestScheduledDeletion(ScheduledDeleteAction::Confirm, gid, deletionKey);
        case CharacterDeleteChoice::Immediate:
            if (!ConfirmCharacterDeletion(m_charInfo[deleteIndex])) return 0;
            break;
        case CharacterDeleteChoice::Close:
            return 0;
        }
        if (!stillSelected()) return 0;

        m_selectedCharIndex = deleteIndex;
        m_selectedCharSlot = static_cast<int>(m_charInfo[deleteIndex].CharNum);
        m_pendingDeleteCharGid = m_charInfo[deleteIndex].GID;
        m_pendingDeleteCharSlot = m_selectedCharSlot;
        m_pendingDeleteCharKey = std::move(deletionKey);
        m_nextSubMode = LoginSubMode_DeleteChar;
        return 1;
    }

    case LoginMsg_CreateCharacter: {
        if (!m_isConnected) {
            SetLoginStatus("Login: not connected to the char server.");
            return 0;
        }
        if (m_subMode != LoginSubMode_MakeChar || m_nextSubMode != -1
            || m_characterRequest != CharacterRequest::None) return 0;

        PACKET_CZ_MAKE_CHAR pkt{};
        pkt.PacketType = ro::net::GetActiveCharacterPacketProfile().makeCharacter;
        CopyCString(pkt.name, sizeof(pkt.name), m_makingCharName);
        pkt.Str = static_cast<u8>(m_charParam[0]);
        pkt.Agi = static_cast<u8>(m_charParam[1]);
        pkt.Vit = static_cast<u8>(m_charParam[2]);
        pkt.Int = static_cast<u8>(m_charParam[3]);
        pkt.Dex = static_cast<u8>(m_charParam[4]);
        pkt.Luk = static_cast<u8>(m_charParam[5]);
        pkt.CharNum = static_cast<u8>(m_selectedCharSlot);
        pkt.hairColor = static_cast<u16>(m_charParam[6]);
        pkt.hairStyle = static_cast<u16>(m_charParam[7]);

        if (!CRagConnection::instance()->SendPacket(reinterpret_cast<const char*>(&pkt), static_cast<int>(sizeof(pkt)))) {
            ReturnToSignIn("Login: failed to send character creation. Sign in again to refresh the character list.");
            return 0;
        }
        m_characterRequest = CharacterRequest::Create;
        m_characterRequestSentAt = GetTickCount();
        DbgLog("[Login] CH_MAKE_CHAR sent: name='%.24s' stats=%d/%d/%d/%d/%d/%d slot=%d hairColor=%d hairStyle=%d\n",
               pkt.name,
               (int)pkt.Str, (int)pkt.Agi, (int)pkt.Vit, (int)pkt.Int, (int)pkt.Dex, (int)pkt.Luk,
               (int)pkt.CharNum, (int)pkt.hairColor, (int)pkt.hairStyle);

        m_wndWait = static_cast<UIWaitWnd*>(g_windowMgr.MakeWindow(UIWindowMgr::WID_WAITWND));
        if (m_wndWait) {
            m_wndWait->SetMsg("Creating character...", 16, 1);
        }

        SetLoginStatus("Login: requesting character creation...");
        return 1;
    }

    case LoginMsg_ReturnToCharSelect:
        if (m_characterRequest != CharacterRequest::None) return 0;
        m_nextSubMode = LoginSubMode_CharSelect;
        return 1;

    default:
        break;
    }

    return 0;
}

static std::string CharacterDisplayName(const CHARACTER_INFO& character)
{
    const char* raw = reinterpret_cast<const char*>(character.name);
    std::string_view bytes(raw, std::find(raw, raw + sizeof(character.name), '\0') - raw);
    return ro::DecodeSourceText(bytes, ro::SelectedSourceTextCodePage()).value_or(std::string(bytes));
}

CLoginMode::CharacterDeleteChoice CLoginMode::ChooseCharacterDeletion(
    const CHARACTER_INFO& character, std::string& deletionKey)
{
    if (ro::net::GetActiveCharacterPacketProfile().id == ro::net::PacketVersionId::PacketVer23) {
        const auto reservation = m_scheduledDeletions.find(character.GID);
        std::string status = "This character list omits deletion status. If the server requires a delay, schedule deletion first and wait before deleting.";
        if (reservation != m_scheduledDeletions.end()) {
            status = "Queued for deletion. The server did not supply a deadline.";
            if (reservation->second) {
                const auto deadline = static_cast<std::time_t>(reservation->second);
                const auto* utc = std::gmtime(&deadline);
                char formatted[40]{};
                if (utc && std::strftime(formatted, std::size(formatted), "%Y-%m-%d %H:%M UTC", utc)) {
                    status = std::string("Deletion can be confirmed from ") + formatted + ".";
                }
            }
        }
#if RO_PLATFORM_WINDOWS && !RO_ENABLE_QT6_UI
        struct DialogData {
            std::wstring name;
            std::wstring status;
            std::string& deletionKey;
        };
        constexpr WORD nameId = 100, statusId = 101, keyId = 102;
        constexpr int keyBufferSize = 40;
        constexpr WORD immediateId = 103, reserveId = 104, cancelId = 105, confirmId = 106;
        wchar_t name[sizeof(character.name) + 1]{};
        const auto displayName = CharacterDisplayName(character);
        MultiByteToWideChar(CP_UTF8, 0, displayName.c_str(), -1, name, static_cast<int>(std::size(name)));
        DialogData data{std::wstring(L"Character: ") + name, std::wstring(status.begin(), status.end()), deletionKey};

        // DialogBoxIndirect requires DWORD alignment for each item.
        std::vector<WORD> words;
        const auto append = [&](DWORD value) {
            words.push_back(LOWORD(value));
            words.push_back(HIWORD(value));
        };
        const auto label = [&](const wchar_t* value) {
            while (*value) words.push_back(*value++);
            words.push_back(0);
        };
        append(WS_POPUP | WS_CAPTION | WS_SYSMENU | DS_MODALFRAME | DS_CENTER | DS_SETFONT);
        append(0);
        words.insert(words.end(), {9, 0, 0, 262, 108, 0, 0});
        label(L"Delete character");
        words.push_back(9);
        label(L"Segoe UI");
        const auto item = [&](WORD id, WORD kind, DWORD style, WORD x, WORD y, WORD w, WORD h, const wchar_t* title) {
            if (words.size() % 2) words.push_back(0);
            append(WS_CHILD | WS_VISIBLE | style);
            append(0);
            words.insert(words.end(), {x, y, w, h, id, 0xffff, kind});
            label(title);
            words.push_back(0);
        };
        item(nameId, 0x82, SS_NOPREFIX, 8, 7, 246, 12, L"");
        item(statusId, 0x82, SS_NOPREFIX, 8, 22, 246, 22, L"");
        item(0xffff, 0x82, 0, 8, 49, 151, 12, L"Email or birth date (YYMMDD):");
        item(keyId, 0x81, WS_TABSTOP | WS_BORDER | ES_AUTOHSCROLL, 161, 47, 93, 14, L"");
        item(reserveId, 0x80, WS_TABSTOP, 8, 68, 82, 14, L"Schedule deletion");
        item(cancelId, 0x80, WS_TABSTOP, 96, 68, 78, 14, L"Cancel reservation");
        item(confirmId, 0x80, WS_TABSTOP, 180, 68, 74, 14, L"Confirm deletion");
        item(immediateId, 0x80, WS_TABSTOP, 8, 88, 82, 14, L"Delete with email");
        item(IDCANCEL, 0x80, WS_TABSTOP | BS_DEFPUSHBUTTON, 180, 88, 74, 14, L"Close");
        const auto callback = +[](HWND dialog, UINT message, WPARAM key, LPARAM parameter) -> INT_PTR {
            if (message == WM_INITDIALOG) {
                auto* state = reinterpret_cast<DialogData*>(parameter);
                SetWindowLongPtrW(dialog, DWLP_USER, parameter);
                SetDlgItemTextW(dialog, nameId, state->name.c_str());
                SetDlgItemTextW(dialog, statusId, state->status.c_str());
                SendDlgItemMessageW(dialog, keyId, EM_LIMITTEXT, keyBufferSize - 1, 0);
                SetFocus(GetDlgItem(dialog, IDCANCEL));
                return FALSE;
            }
            if (message == WM_CLOSE) {
                EndDialog(dialog, IDCANCEL);
                return TRUE;
            }
            if (message != WM_COMMAND) return FALSE;
            const WORD id = LOWORD(key);
            if (id == confirmId || id == immediateId) {
                char input[keyBufferSize]{};
                const int length = GetDlgItemTextA(dialog, keyId, input, keyBufferSize);
                if (id == confirmId && !ro::IsCompactDeleteBirthDate(std::string_view(input, length))) {
                    SetDlgItemTextW(dialog, statusId, L"Enter six digits for the birth date before confirming deletion.");
                    SetFocus(GetDlgItem(dialog, keyId));
                    return TRUE;
                }
                auto* state = reinterpret_cast<DialogData*>(GetWindowLongPtrW(dialog, DWLP_USER));
                state->deletionKey.assign(input, length);
            } else if (id != reserveId && id != cancelId && id != IDCANCEL) {
                return FALSE;
            }
            EndDialog(dialog, id);
            return TRUE;
        };
        const auto selected = DialogBoxIndirectParamW(GetModuleHandleW(nullptr),
            reinterpret_cast<const DLGTEMPLATE*>(words.data()), g_hMainWnd, callback, reinterpret_cast<LPARAM>(&data));
        if (selected == -1) SetLoginStatus("Login: could not open the character deletion dialog.");
        switch (selected) {
        case reserveId: return CharacterDeleteChoice::Reserve;
        case cancelId: return CharacterDeleteChoice::Cancel;
        case confirmId: return CharacterDeleteChoice::Confirm;
        case immediateId: return CharacterDeleteChoice::Immediate;
        default: return CharacterDeleteChoice::Close;
        }
#else
        return ro::desktop::ChooseDeletion(CharacterDisplayName(character), status, deletionKey);
#endif
    }
    return CharacterDeleteChoice::Immediate;
}

static bool ConfirmCharacterAction(const std::string& message, bool deletion)
{
#if RO_PLATFORM_WINDOWS && !RO_ENABLE_QT6_UI
    const int size = MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, message.c_str(), -1, nullptr, 0);
    if (!size) return false;
    std::wstring wide(size, L'\0');
    if (!MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, message.c_str(), -1, wide.data(), size)) return false;
    return MessageBoxW(g_hMainWnd, wide.c_str(), deletion ? L"Delete character" : L"Confirm character rename",
        MB_YESNO | MB_DEFBUTTON2 | (deletion ? MB_ICONWARNING : MB_ICONQUESTION)) == IDYES;
#else
    return ro::desktop::Confirm(deletion ? "Delete character" : "Confirm character rename", message);
#endif
}

bool CLoginMode::ConfirmCharacterDeletion(const CHARACTER_INFO& character)
{
    return ConfirmCharacterAction("Permanently delete " + CharacterDisplayName(character) + "?", true);
}

std::string CLoginMode::PromptCharacterRename()
{
#if RO_PLATFORM_WINDOWS && !RO_ENABLE_QT6_UI
    constexpr WORD editId = 101;
    std::wstring entered;
    std::vector<WORD> words;
    const auto append = [&](DWORD value) { words.insert(words.end(), {LOWORD(value), HIWORD(value)}); };
    const auto label = [&](const wchar_t* value) {
        while (*value) words.push_back(*value++);
        words.push_back(0);
    };
    append(WS_POPUP | WS_CAPTION | WS_SYSMENU | DS_MODALFRAME | DS_CENTER | DS_SETFONT);
    append(0);
    words.insert(words.end(), {4, 0, 0, 200, 66, 0, 0});
    label(L"Rename character");
    words.push_back(9);
    label(L"Segoe UI");
    const auto item = [&](WORD id, WORD kind, DWORD style, WORD x, WORD y, WORD w, WORD h, const wchar_t* title) {
        if (words.size() % 2) words.push_back(0);
        append(WS_CHILD | WS_VISIBLE | style);
        append(0);
        words.insert(words.end(), {x, y, w, h, id, 0xffff, kind});
        label(title);
        words.push_back(0);
    };
    item(0xffff, 0x82, 0, 8, 7, 183, 12, L"New character name");
    item(editId, 0x81, WS_TABSTOP | WS_BORDER | ES_AUTOHSCROLL, 8, 20, 184, 14, L"");
    item(IDOK, 0x80, WS_TABSTOP | BS_DEFPUSHBUTTON, 82, 45, 52, 14, L"Validate");
    item(IDCANCEL, 0x80, WS_TABSTOP, 140, 45, 52, 14, L"Cancel");
    const auto callback = +[](HWND dialog, UINT message, WPARAM key, LPARAM parameter) -> INT_PTR {
        if (message == WM_INITDIALOG) {
            SetWindowLongPtrW(dialog, DWLP_USER, parameter);
            SendDlgItemMessageW(dialog, editId, EM_LIMITTEXT, 23, 0);
            return TRUE;
        }
        if (message == WM_CLOSE || (message == WM_COMMAND && LOWORD(key) == IDCANCEL)) {
            EndDialog(dialog, IDCANCEL);
            return TRUE;
        }
        if (message != WM_COMMAND || LOWORD(key) != IDOK) return FALSE;
        wchar_t name[24]{};
        const int length = GetDlgItemTextW(dialog, editId, name, std::size(name));
        auto* result = reinterpret_cast<std::wstring*>(GetWindowLongPtrW(dialog, DWLP_USER));
        result->assign(name, length);
        EndDialog(dialog, IDOK);
        return TRUE;
    };
    const auto result = DialogBoxIndirectParamW(GetModuleHandleW(nullptr),
        reinterpret_cast<const DLGTEMPLATE*>(words.data()), g_hMainWnd, callback, reinterpret_cast<LPARAM>(&entered));
    if (result == IDOK && !entered.empty()) {
        char utf8[24 * 4]{};
        const int length = WideCharToMultiByte(CP_UTF8, WC_ERR_INVALID_CHARS, entered.data(),
            static_cast<int>(entered.size()), utf8, std::size(utf8), nullptr, nullptr);
        if (length > 0) {
            if (auto encoded = ro::EncodeSourceText(std::string_view(utf8, length), ro::SelectedSourceTextCodePage())) {
                return std::move(*encoded);
            }
        }
        SetLoginStatus("Login: the proposed name cannot be encoded for this server.");
    }
#else
    const auto name = ro::desktop::AskName();
    if (!name.empty()) {
        if (auto encoded = ro::EncodeSourceText(name, ro::SelectedSourceTextCodePage())) return *encoded;
        SetLoginStatus("Login: the proposed name cannot be encoded for this server.");
    }
#endif
    return {};
}

bool CLoginMode::ConfirmCharacterRename(const std::string& name)
{
    const auto decoded = ro::DecodeSourceText(name, ro::SelectedSourceTextCodePage());
    return decoded && ConfirmCharacterAction("Use the name \"" + *decoded + "\" for this character?", false);
}

void CLoginMode::OnChangeState(int newState) {
    m_subModeStartTime = GetTickCount();
    m_zoneEntrySentAt.reset();
    ResetAccountLoginHandshake();
    if (newState == LoginSubMode_ConnectAccount || newState == LoginSubMode_ConnectChar
        || newState == LoginSubMode_ZoneConnect) {
        m_characterKeepaliveTick.reset();
    }
    g_windowMgr.RemoveAllWindows();
    g_windowMgr.SetLoginWallpaper(m_wallPaperBmpName);
    m_wndWait = nullptr;

    switch (newState) {
    case LoginSubMode_Login: {
        m_characterSlotToShow.reset();
        UIWindow* loginWnd = g_windowMgr.MakeWindow(UIWindowMgr::WID_LOGINWND);
        if (loginWnd) {
            loginWnd->SetShow(1);
        }
        const char* normalStatus = "Login: ready.";
        if (GetClientInfoConnectionCount() > 1) {
            UIWindow* serverWnd = g_windowMgr.MakeWindow(UIWindowMgr::WID_SELECTSERVERWND);
            if (serverWnd) {
                serverWnd->SetShow(1);
            }
            normalStatus = "Login: select a server before connecting.";
        }
        SetLoginStatus(normalStatus);
        const std::string stableStatus = ConsumeDeferredLoginStatus(m_deferredLoginStatus, normalStatus);
        SetLoginStatus(stableStatus.c_str());
        if (std::exchange(m_deferredLoginErrorDialog, false)) {
            m_pendingLoginError = stableStatus;
        }
        break;
    }

    case LoginSubMode_ConnectAccount: {
        m_wndWait = static_cast<UIWaitWnd*>(g_windowMgr.MakeWindow(UIWindowMgr::WID_WAITWND));
        if (m_wndWait) {
            m_wndWait->SetMsg("Connecting to account server...", 16, 1);
        }

        if (!OpenAccountConnection()) {
            CRagConnection::instance()->Disconnect();
            SetLoginStatus("Login: account server connection failed.");
            m_pendingLoginError = ConnectionFailureText("account server");
            m_nextSubMode = LoginSubMode_Login;
            break;
        }

        BeginAccountAuthentication();
        break;
    }

    case LoginSubMode_ConnectChar: {
        m_characterBlocks.clear();
        m_rosterCarriesRenameEligibility = false;
        const char* charIp = nullptr;
        int charPort = 0;
        if (m_serverSelected >= 0 && m_serverSelected < m_numServer) {
            const SERVER_ADDR& sv = m_serverInfo[m_serverSelected];
            const auto* name = reinterpret_cast<const char*>(sv.name);
            g_session.m_charServerName.assign(name, std::find(name, name + sizeof(sv.name), '\0'));
            in_addr addrIn{};
            addrIn.s_addr = sv.ip;
            charIp = inet_ntoa(addrIn);
            charPort = static_cast<int>(static_cast<u16>(sv.port));
        } else if (CanReturnToCharacterSelect()) {
            charIp = g_session.m_charServerAddr;
            charPort = g_session.m_charServerPort;
        }

        if (!charIp || !*charIp || charPort <= 0) {
            SetLoginStatus("Login: no char server to connect to.");
            m_nextSubMode = LoginSubMode_Login;
            break;
        }

        DbgLog("[Login] Connecting to char server: %s:%d (name='%.20s')\n",
               charIp, charPort,
               (m_serverSelected >= 0 && m_serverSelected < m_numServer)
                   ? reinterpret_cast<const char*>(m_serverInfo[m_serverSelected].name)
                   : "return");

        if (charIp != g_session.m_charServerAddr) {
            CopyCString(g_session.m_charServerAddr, sizeof(g_session.m_charServerAddr), charIp);
        }
        g_session.m_charServerPort = charPort;

        // Disconnect from account server before connecting to char server.
        CRagConnection::instance()->Disconnect();
        m_isConnected = 0;

        m_wndWait = static_cast<UIWaitWnd*>(g_windowMgr.MakeWindow(UIWindowMgr::WID_WAITWND));
        if (m_wndWait) {
            m_wndWait->SetMsg("Connecting to char server...", 16, 1);
        }

        m_isConnected = CRagConnection::instance()->Connect(charIp, charPort) ? 1 : 0;
        if (!m_isConnected) {
            CRagConnection::instance()->Disconnect();
            SetLoginStatus("Login: char server connection failed.");
            m_pendingLoginError = ConnectionFailureText("char server");
            m_nextSubMode = LoginSubMode_Login;
            break;
        }

        BeginCharacterServerEntry();
        break;
    }

    case LoginSubMode_CharSelect: {
        DbgLog("[Login] Entering LoginSubMode_CharSelect\n");
        auto* charSelectWnd = static_cast<UISelectCharWnd*>(g_windowMgr.MakeWindow(UIWindowMgr::WID_SELECTCHARWND));
        DbgLog("[Login] MakeWindow(WID_SELECTCHARWND) returned=%p\n", charSelectWnd);
        if (charSelectWnd) {
            if (m_characterSlotToShow) {
                charSelectWnd->SetInitialSelection(*m_characterSlotToShow);
            }
            charSelectWnd->SetShow(1);
            DbgLog("[Login] Select char window show enabled\n");
        }
        m_characterSlotToShow.reset();
        SetLoginStatus("");
        const std::string stableStatus = ConsumeDeferredLoginStatus(m_deferredLoginStatus, "");
        SetLoginStatus(stableStatus.c_str());
        m_deferredLoginErrorDialog = false;
        DbgLog("[Login] LoginSubMode_CharSelect ready\n");
        break;
    }

    case LoginSubMode_MakeChar: {
        UIWindow* makeCharWnd = g_windowMgr.MakeWindow(UIWindowMgr::WID_MAKECHARWND);
        if (makeCharWnd) {
            makeCharWnd->SetShow(1);
        }
        SetLoginStatus("Login: create a new character.");
        break;
    }

    case LoginSubMode_SelectChar: {
        if (m_numChar <= 0 || m_selectedCharIndex < 0 || m_selectedCharIndex >= m_numChar) {
            SetLoginStatus("Login: no characters on this account.");
            m_nextSubMode = LoginSubMode_Login;
            break;
        }

        const u8 charNum = m_charInfo[m_selectedCharIndex].CharNum;
        DbgLog("[Login] Selecting char slot %d (name='%.24s')\n",
               (int)charNum, reinterpret_cast<const char*>(m_charInfo[m_selectedCharIndex].name));

        PACKET_CZ_SELECT_CHAR selPkt{};
        selPkt.PacketType = ro::net::GetActiveCharacterPacketProfile().selectCharacter;
        selPkt.CharNum    = charNum;
        if (!CRagConnection::instance()->SendPacket(reinterpret_cast<const char*>(&selPkt), static_cast<int>(sizeof(selPkt)))) {
            ReturnToSignIn("Login: failed to send character selection. Sign in again to retry.");
            break;
        }
        m_characterRequest = CharacterRequest::Select;
        m_characterRequestGid = m_charInfo[m_selectedCharIndex].GID;
        m_characterRequestSentAt = GetTickCount();
        SetLoginStatus("Login: selecting character...");
        break;
    }

    case LoginSubMode_DeleteChar: {
        const auto pendingKey = std::exchange(m_pendingDeleteCharKey, {});
        const char* key = pendingKey.empty() ? m_emaiAddress : pendingKey.c_str();
        if (!m_isConnected) {
            m_pendingDeleteCharGid = 0;
            m_pendingDeleteCharSlot = -1;
            SetLoginStatus("Login: char server connection lost before delete request.");
            m_nextSubMode = LoginSubMode_Login;
            break;
        }
        if (m_pendingDeleteCharGid == 0 || m_pendingDeleteCharSlot < 0) {
            SetLoginStatus("Login: no character selected for deletion.");
            m_nextSubMode = LoginSubMode_CharSelect;
            break;
        }

        m_wndWait = static_cast<UIWaitWnd*>(g_windowMgr.MakeWindow(UIWindowMgr::WID_WAITWND));
        if (m_wndWait) {
            m_wndWait->SetMsg("Deleting character...", 16, 1);
        }

        const auto& profile = ro::net::GetActiveCharacterPacketProfile();
        const auto send = [&](auto pkt) {
            pkt.PacketType = profile.deleteCharacter;
            pkt.GID = m_pendingDeleteCharGid;
            CopyCString(pkt.key, sizeof(pkt.key), key);
            return CRagConnection::instance()->SendPacket(reinterpret_cast<const char*>(&pkt), static_cast<int>(sizeof(pkt)));
        };
        const bool sent = profile.id == ro::net::PacketVersionId::PacketVer23
            ? send(PACKET_CH_DELETE_CHAR_01FB{}) : send(PACKET_CH_DELETE_CHAR{});
        DbgLog("[Login] CH_DELETE_CHAR sent: gid=%u slot=%d keyProvided=%d sent=%d\n",
               m_pendingDeleteCharGid,
               m_pendingDeleteCharSlot,
               key[0] != '\0' ? 1 : 0,
               sent ? 1 : 0);

        if (!sent) {
            ReturnToSignIn("Login: failed to send delete-character request. Sign in again to refresh the character list.");
            break;
        }
        m_characterRequest = CharacterRequest::Delete;
        m_characterRequestSentAt = GetTickCount();

        if (key[0] != '\0') {
            SetLoginStatus("Login: waiting for delete-character response...");
        } else {
            SetLoginStatus("Login: delete request sent without an email/delete key; server may refuse it.");
        }
        break;
    }

    case LoginSubMode_ZoneConnect: {
        // Disconnect from char server.
        CRagConnection::instance()->Disconnect();
        m_isConnected = 0;

        DbgLog("[Login] Connecting to zone server: %s:%d map=%s\n",
               m_zoneAddr, m_zonePort, g_session.m_curMap);

        m_wndWait = static_cast<UIWaitWnd*>(g_windowMgr.MakeWindow(UIWindowMgr::WID_WAITWND));
        if (m_wndWait) {
            m_wndWait->SetMsg("Connecting to zone server...", 16, 1);
        }

        m_isConnected = CRagConnection::instance()->Connect(m_zoneAddr, m_zonePort) ? 1 : 0;
        if (!m_isConnected) {
            CRagConnection::instance()->Disconnect();
            SetLoginStatus("Login: zone server connection failed.");
            m_pendingLoginError = ConnectionFailureText("zone server");
            m_nextSubMode = LoginSubMode_Login;
            break;
        }

        std::array<u8, sizeof(PACKET_CZ_ENTER_PACKETVER22)> zonePacket{};
        int zonePacketLength = 0;
        if (!ro::net::BuildActiveWantToConnectionPacket(
                g_session.m_aid,
                g_session.m_gid,
                g_session.m_authCode,
                timeGetTime(),
                g_session.m_sex,
                zonePacket.data(),
                static_cast<int>(zonePacket.size()),
                &zonePacketLength)) {
            CRagConnection::instance()->Disconnect();
            m_isConnected = 0;
            SetLoginStatus("Login: failed to build zone-entry packet.");
            m_pendingLoginError = ConnectionFailureText("zone entry");
            m_nextSubMode = LoginSubMode_Login;
            break;
        }

        const u16 zoneOpcode = static_cast<u16>(zonePacket[0]) | (static_cast<u16>(zonePacket[1]) << 8);
        if (zoneOpcode == PacketProfile::LegacyMapServerSend::kWantToConnection
            && !CRagConnection::instance()->ExpectRawAccountIdEcho(g_session.m_aid, true)) {
            FailZoneEntry("Map server closed the connection before world entry. Sign in again to retry.");
            break;
        }
        if (!CRagConnection::instance()->SendPacket(
                reinterpret_cast<const char*>(zonePacket.data()), zonePacketLength)) {
            CRagConnection::instance()->Disconnect();
            m_isConnected = 0;
            SetLoginStatus("Login: zone-entry request send failed.");
            m_pendingLoginError = ConnectionFailureText("zone server");
            m_nextSubMode = LoginSubMode_Login;
            break;
        }
    char zoneHex[3 * sizeof(PACKET_CZ_ENTER_PACKETVER22) + 1] = {};
     FormatPacketBytes(zonePacket.data(), zonePacketLength, zoneHex, sizeof(zoneHex));
     DbgLog("[Login] wanttoconnection sent to zone: opcode=0x%04X aid=%u gid=%u len=%d bytes=%s\n",
               zoneOpcode,
               g_session.m_aid,
               g_session.m_gid,
         zonePacketLength,
         zoneHex);
        m_zoneEntrySentAt = GetTickCount();
        SetLoginStatus("Login: waiting for zone server...");
        break;
    }

    case LoginSubMode_ServerSelect: {
        auto* serverWnd = static_cast<UISelectServerWnd*>(g_windowMgr.MakeWindow(UIWindowMgr::WID_SELECTSERVERWND));
        serverWnd->SetCharacterServers(m_serverInfo, m_numServer);
        SetLoginStatus("Login: select a character server.");
        break;
    }
    case LoginSubMode_Notice:
    case LoginSubMode_Licence:
    case LoginSubMode_AccountList:
    case LoginSubMode_SubAccount:
    case LoginSubMode_CharSelectReturn:
    default:
        g_windowMgr.MakeWindow(UIWindowMgr::WID_LOGINWND);
        SetLoginStatus("Login: sub-mode not implemented.");
        break;
    }

    // A failed connection can immediately schedule another state. Wait for
    // the destination screen so RemoveAllWindows cannot discard the modal.
    if ((newState == LoginSubMode_Login || newState == LoginSubMode_CharSelect)
        && !m_pendingLoginError.empty()) {
        ShowLoginErrorDialog(m_pendingLoginError.c_str());
        m_pendingLoginError.clear();
    }
}

void CLoginMode::SetLoginStatus(const char* status)
{
    if (!status) {
        return;
    }

    if (m_strErrorInfo == status) {
        return;
    }

    m_strErrorInfo = status;
    g_windowMgr.SetLoginStatus(m_strErrorInfo);
    RefreshMainWindowTitle(status);
}

bool CLoginMode::LoadClientInfoCandidates()
{
    const DWORD dataAttrs = GetFileAttributesA("data");
    const bool hasDataFolder = dataAttrs != INVALID_FILE_ATTRIBUTES && (dataAttrs & FILE_ATTRIBUTE_DIRECTORY) != 0;

    std::vector<const char*> candidates;
    if (hasDataFolder) {
        candidates.push_back("data\\clientinfo.xml");
        candidates.push_back("data\\sclientinfo.xml");
    }
    candidates.push_back("data\\clientinfo.xml");
    candidates.push_back("data\\sclientinfo.xml");
    candidates.push_back("clientinfo.xml");
    candidates.push_back("sclientinfo.xml");
    candidates.push_back("System\\clientinfo.xml");
    candidates.push_back("System\\sclientinfo.xml");

    for (const char* path : candidates) {
        if (InitClientInfo(path)) {
            g_session.InitAccountInfo();
            return true;
        }
    }
    return false;
}

// ---------------------------------------------------------------------------
// Network polling  – called each frame while the socket is open
// ---------------------------------------------------------------------------
bool CLoginMode::CanChangeCharacterSlots() const
{
    return m_isConnected && m_subMode == LoginSubMode_CharSelect && m_nextSubMode == -1
        && m_characterRequest == CharacterRequest::None && !m_pendingDeleteCharGid
        && ResolveAccountLoginVersion() == PacketProfile::PacketVer23LoginChain::kClientDate;
}

bool CLoginMode::CanRenameCharacter(int index) const
{
    return m_rosterCarriesRenameEligibility && m_isConnected && g_session.m_aid
        && m_subMode == LoginSubMode_CharSelect && m_nextSubMode == -1
        && m_characterRequest == CharacterRequest::None && !m_pendingDeleteCharGid
        && index >= 0 && index < m_numChar && m_charInfo[index].GID
        && m_charInfo[index].bIsChangedCharName == 0 && !m_scheduledDeletions.count(m_charInfo[index].GID);
}

void CLoginMode::PollNetwork()
{
    std::vector<u8> pkt;
    for (int budget = 32; budget > 0; --budget) {
        if (!CRagConnection::instance()->RecvPacket(pkt)) break;
        if (pkt.size() < 2) continue;

        const u16 id = static_cast<u16>(pkt[0]) | (static_cast<u16>(pkt[1]) << 8);
        if (id == 0x020D && m_rosterCarriesRenameEligibility) {
            OnCharacterBlocks(pkt);
            continue;
        }
        if (id == 0x099D) {
            OnCharacterRosterPage(pkt);
            continue;
        }
        if (id == 0x08D5) {
            OnCharacterSlotMoveReply(pkt);
            continue;
        }
        if (id == 0x028E || id == 0x0290) {
            OnCharacterRenameReply(id, pkt);
            continue;
        }
        if (id == 0x006B && (m_characterRequest == CharacterRequest::RenameValidation
            || m_characterRequest == CharacterRequest::RenameConfirmation
            || m_characterRequest == CharacterRequest::RenameCommit)) {
            ReturnToSignIn("Login: roster changed during rename. Sign in again to check the character name.");
            return;
        }
        if (id == 0x006B && (m_characterRequest == CharacterRequest::RosterRefresh
            || m_characterRequest == CharacterRequest::SlotMove)) continue;
        if (id == 0x0828 || id == 0x082A || id == 0x082C) {
            HandleScheduledDeletionReply(id, pkt);
            continue;
        }
        if ((id == 0x006F || id == 0x0070) && m_characterRequest != CharacterRequest::Delete) {
            continue;
        }
        if ((id == 0x006D || id == 0x006E) && m_characterRequest != CharacterRequest::Create) continue;
        if (id == 0x0071 && m_characterRequest != CharacterRequest::Select) continue;
        const ro::net::AccountLoginPacketProfile& loginProfile = ro::net::GetActiveAccountLoginPacketProfile();
        if (id == loginProfile.passwordHashChallenge && !m_waitingForPasswordHash) {
            continue;
        }
        const ro::net::MapReceiveProfile& mapReceiveProfile = ro::net::GetActiveMapReceiveProfile();
        if (id == 0x0283) {
            if (m_zoneEntrySentAt && pkt.size() == 6) {
                const u32 aid = u32(pkt[2]) | (u32(pkt[3]) << 8) | (u32(pkt[4]) << 16) | (u32(pkt[5]) << 24);
                if (aid != g_session.m_aid) {
                    FailZoneEntry("Map server replied with a different account ID. Sign in again to retry.");
                    return;
                }
            }
            // The map server echoes the account ID before its authentication result.
            continue;
        }
        char status[96];
        std::snprintf(status, sizeof(status), "Login: received packet 0x%04X (%d bytes)", id, static_cast<int>(pkt.size()));
        SetLoginStatus(status);
        if (id == loginProfile.passwordHashChallenge) {
            OnAckHash(pkt);
            continue;
        }
        if (id == mapReceiveProfile.acceptEnterLegacy || id == mapReceiveProfile.acceptEnterModern) {
            if (m_zoneEntrySentAt) {
                m_zoneEntrySentAt.reset();
                OnZcAcceptEnter(pkt);
                return;
            }
            continue;
        }
        if (m_zoneEntrySentAt && (id == 0x006A || id == 0x0074 || id == 0x0081)) {
            const unsigned code = pkt[2];
            char message[128]{};
            if (id == 0x0081 && code == 1) {
                FailZoneEntry(kMapServerUnavailableLoginStatus);
            } else if (id == 0x0081 && code == 8) {
                FailZoneEntry("Map server still recognizes the previous session. Sign in again to retry.");
            } else {
                const char* reason = id == 0x0081 ? "denied world authentication" : "rejected the world-entry request";
                std::snprintf(message, sizeof(message), "Map server %s (code %u). Sign in again to retry.",
                    reason, code);
                FailZoneEntry(message);
            }
            return;
        }
        if (id == loginProfile.notifyError) {
            OnNotifyError(pkt);
            return;
        }
        switch (id) {
        case 0x0069: OnAcceptLogin(pkt);    break;
        case 0x006A: OnRefuseLogin(pkt);    break;
        case 0x006B: OnAcceptChar(pkt);     break;
        case 0x006C: OnRefuseChar(pkt);     break;
        case 0x006D: OnAcceptMakeChar(pkt); break;
        case 0x006E: OnRefuseMakeChar(pkt); break;
        case 0x006F: OnAcceptDeleteChar(pkt); break;
        case 0x0070: OnRefuseDeleteChar(pkt); break;
        case 0x0071: OnNotifyZonesvr(pkt);  break;
        case 0x0081: OnDisconnectMsg(pkt);  break;
        default:
            DbgError("[Login] Unknown packet 0x%04X (%d bytes)\n", id, (int)pkt.size());
            break;
        }
    }
}

void CLoginMode::ResetAccountLoginHandshake()
{
    m_syncRequestTime = 0;
    m_waitingForPasswordHash = false;
    m_accountLoginSentAt.reset();
}

void CLoginMode::FailAccountLogin(const char* message)
{
    ResetAccountLoginHandshake();
    CRagConnection::instance()->Disconnect();
    m_isConnected = 0;
    m_nextSubMode = LoginSubMode_Login;
    m_deferredLoginStatus = message;
    SetLoginStatus(message);
}

void CLoginMode::UpdateAccountHashTimeout(u32 now)
{
    if (!m_isConnected || m_subMode != LoginSubMode_ConnectAccount
        || !m_waitingForPasswordHash || now - m_syncRequestTime < kPasswordHashFallbackDelayMs) {
        return;
    }
    const auto packetKind = ResolveAccountLoginPacketKind();
    if (packetKind == AccountLoginPacketKind::Login3) {
        FailAccountLogin("Login: account server did not return the required hash challenge.");
        return;
    }
    DbgLog("[Login] password hash challenge timed out, sending configured direct login\n");
    ResetAccountLoginHandshake();
    if (packetKind == AccountLoginPacketKind::Login4) {
        // The peer can have installed its challenge salt even if 01DC is still in flight.
        if (!OpenAccountConnection()) {
            FailAccountLogin("Login: failed to reconnect for direct account login.");
            return;
        }
        BeginAccountAuthentication(false);
        return;
    }
    SendPlainAccountLogin();
}

void CLoginMode::WaitForAccountLoginReply()
{
    m_accountLoginSentAt = GetTickCount();
    SetLoginStatus("Login: waiting for account server response...");
}

void CLoginMode::UpdateAccountLoginTimeout(u32 now)
{
    if (m_accountLoginSentAt && now - *m_accountLoginSentAt >= kAccountLoginTimeoutMs) {
        FailAccountLogin("Login: no account server response. Sign in again to retry.");
    }
}

void CLoginMode::ReturnToSignIn(const char* message)
{
    m_zoneEntrySentAt.reset();
    m_characterListRequestedAt.reset();
    m_characterKeepaliveTick.reset();
    m_characterRequest = CharacterRequest::None;
    m_threeCharacterRosterPage.clear();
    m_slotMoveTarget = -1;
    m_rosterCarriesRenameEligibility = false;
    m_characterBlocks.clear();
    m_pendingCharacterName.clear();
    m_pendingDeleteCharGid = 0;
    m_pendingDeleteCharSlot = -1;
    m_pendingDeleteCharKey.clear();
    ResetScheduledDeletion();
    CRagConnection::instance()->Disconnect();
    m_isConnected = 0;
    m_nextSubMode = LoginSubMode_Login;
    m_deferredLoginStatus = message;
    SetLoginStatus(message);
}

void CLoginMode::FailZoneEntry(const char* message)
{
    ReturnToSignIn(message);
    m_pendingLoginError = message;
}

void CLoginMode::BeginCharacterServerEntry()
{
    auto& connection = *CRagConnection::instance();
    if (!connection.ExpectRawAccountIdEcho(g_session.m_aid)) {
        connection.Disconnect();
        m_isConnected = 0;
        SetLoginStatus("Login: could not initialize character-server authentication.");
        m_nextSubMode = LoginSubMode_Login;
        return;
    }

    PACKET_CA_ENTER entry{};
    entry.PacketType = ro::net::GetActiveCharacterPacketProfile().charServerEnter;
    entry.AID = g_session.m_aid;
    entry.AuthCode = g_session.m_authCode;
    entry.UserLevel = g_session.m_userLevel;
    entry.Sex = g_session.m_sex;
    if (!connection.SendPacket(reinterpret_cast<const char*>(&entry), static_cast<int>(sizeof(entry)))) {
        ReturnToSignIn("Login: failed to send the character-server entry request. Sign in again to retry.");
        return;
    }
    m_characterListRequestedAt = GetTickCount();
    DbgLog("[Login] CA_ENTER sent: aid=%u sex=%d\n", entry.AID, static_cast<int>(entry.Sex));
    SetLoginStatus("Login: waiting for character list...");
}

void CLoginMode::UpdateCharacterListTimeout(u32 now)
{
    if (m_characterListRequestedAt && now - *m_characterListRequestedAt >= kCharacterRequestTimeoutMs) {
        ReturnToSignIn("Login: no character list received. Sign in again to retry.");
    }
}

void CLoginMode::UpdateCharacterKeepalive(u32 now)
{
    if (!m_isConnected || m_nextSubMode != -1 || !m_characterKeepaliveTick
        || now - *m_characterKeepaliveTick < kCharacterKeepaliveIntervalMs) return;
    if (m_subMode != LoginSubMode_CharSelect && m_subMode != LoginSubMode_MakeChar
        && m_subMode != LoginSubMode_DeleteChar && m_subMode != LoginSubMode_CharSelectReturn) return;

    const u32 aid = g_session.m_aid;
    auto* connection = CRagConnection::instance();
    if (!aid || !connection->IsOpen()) return;
    const u8 keepalive[] = {0x87, 0x01, static_cast<u8>(aid), static_cast<u8>(aid >> 8),
        static_cast<u8>(aid >> 16), static_cast<u8>(aid >> 24)};
    m_characterKeepaliveTick = now;
    connection->SendPacket(reinterpret_cast<const char*>(keepalive), sizeof(keepalive));
}

void CLoginMode::UpdateCharacterRequestTimeout(u32 now)
{
    if (m_characterRequest == CharacterRequest::None || now - m_characterRequestSentAt < kCharacterRequestTimeoutMs) {
        return;
    }
    switch (m_characterRequest) {
    case CharacterRequest::RenameValidation:
    case CharacterRequest::RenameCommit:
        ReturnToSignIn("Login: rename could not be confirmed. Sign in again to check the character name.");
        break;
    case CharacterRequest::RenameConfirmation:
        break;
    case CharacterRequest::SlotMove:
    case CharacterRequest::SlotMoveRoster:
        ReturnToSignIn("Login: slot move could not be confirmed. Sign in again to check the roster.");
        break;
    case CharacterRequest::RosterRefresh:
        ReturnToSignIn("Login: no complete character roster refresh received. Sign in again to retry.");
        break;
    case CharacterRequest::Create:
        ReturnToSignIn("Login: no character creation result. Sign in again to check whether the character was created.");
        break;
    case CharacterRequest::Select:
        ReturnToSignIn("Login: no character selection result. Sign in again to retry.");
        break;
    case CharacterRequest::Delete:
    case CharacterRequest::ScheduledDelete:
        ReturnToSignIn("Login: no character deletion result. Sign in again to check the character list.");
        break;
    case CharacterRequest::None:
        break;
    }
}

void CLoginMode::UpdateZoneEntryTimeout(u32 now)
{
    if (!m_zoneEntrySentAt || now - *m_zoneEntrySentAt < kZoneEntryTimeoutMs) {
        return;
    }

    FailZoneEntry("Map server did not confirm world entry. Sign in again to retry.");
}

bool CLoginMode::OpenAccountConnection()
{
    const int port = g_accountPort.empty() ? 6900 : std::atoi(g_accountPort.c_str());
    m_isConnected = CRagConnection::instance()->Connect(
        g_accountAddr.empty() ? "127.0.0.1" : g_accountAddr.c_str(), port > 0 ? port : 6900);
    return m_isConnected != 0;
}

void CLoginMode::BeginAccountAuthentication(bool allowChallenge)
{
    if (ShouldSendConnectInfoChangedOnLogin() && !SendConnectInfoChanged()) {
        FailAccountLogin("Login: failed to send account connection information.");
        return;
    }
    if (!SendExeHashCheck()) {
        FailAccountLogin("Login: failed to send the executable hash.");
        return;
    }
    if (allowChallenge && ShouldRequestPasswordHashOnConnect()) {
        SendPasswordHashRequest();
    } else {
        SendPlainAccountLogin();
    }
}

bool CLoginMode::SendExeHashCheck()
{
    if (!ShouldSendExeHash()) {
        return true;
    }

    PACKET_CA_EXE_HASHCHECK pkt{};
    pkt.PacketType = ro::net::GetActiveAccountLoginPacketProfile().exeHashCheck;
    std::array<u8, 16> digest{};
    if (!TryResolveExecutableHashPayload(&digest)) {
        DbgError("[Login] CA_EXE_HASHCHECK skipped: no valid hash payload for serviceType=%d serverType=%d\n",
               static_cast<int>(g_serviceType),
               static_cast<int>(g_serverType));
        return true;
    }
    std::memcpy(pkt.HashValue, digest.data(), digest.size());

    if (!CRagConnection::instance()->SendPacket(reinterpret_cast<const char*>(&pkt), static_cast<int>(sizeof(pkt)))) {
        DbgError("[Login] CA_EXE_HASHCHECK send failed\n");
        return false;
    }

    char hashText[33] = {};
    FormatDigestHex(digest, hashText, sizeof(hashText));
    DbgLog("[Login] CA_EXE_HASHCHECK sent: hash=%s serviceType=%d serverType=%d\n",
           hashText,
           static_cast<int>(g_serviceType),
           static_cast<int>(g_serverType));
    return true;
}

bool CLoginMode::SendConnectInfoChanged()
{
    PACKET_CA_CONNECT_INFO_CHANGED pkt{};
    pkt.PacketType = ro::net::GetActiveAccountLoginPacketProfile().connectInfoChanged;
    CopyCString(pkt.ID, sizeof(pkt.ID), m_userId);

    if (!CRagConnection::instance()->SendPacket(reinterpret_cast<const char*>(&pkt), static_cast<int>(sizeof(pkt)))) {
        DbgError("[Login] CA_CONNECT_INFO_CHANGED send failed: user='%s'\n", pkt.ID);
        return false;
    }

    DbgLog("[Login] CA_CONNECT_INFO_CHANGED sent: user='%s'\n", pkt.ID);
    return true;
}

void CLoginMode::SendPasswordHashRequest()
{
    PACKET_CA_REQ_HASH pkt{};
    pkt.PacketType = ro::net::GetActiveAccountLoginPacketProfile().requestPasswordHash;
    if (!CRagConnection::instance()->SendPacket(reinterpret_cast<const char*>(&pkt), static_cast<int>(sizeof(pkt)))) {
        DbgError("[Login] CA_REQ_HASH send failed\n");
        FailAccountLogin("Login: failed to send the password-hash challenge request.");
        return;
    }
    m_syncRequestTime = GetTickCount();
    m_waitingForPasswordHash = true;
    m_accountLoginSentAt.reset();
    DbgLog("[Login] CA_REQ_HASH sent\n");
    SetLoginStatus("Login: waiting for account hash challenge...");
}

void CLoginMode::SendPlainAccountLogin()
{
    switch (ResolveAccountLoginPacketKind()) {
    case AccountLoginPacketKind::SsoPassword:
        SendSsoPasswordLogin();
        return;
    case AccountLoginPacketKind::LoginChannel:
        SendLoginChannel();
        return;
    case AccountLoginPacketKind::LoginPcBang:
        SendLoginPcBang();
        return;
    case AccountLoginPacketKind::Login3:
        SendPasswordHashRequest();
        return;
    case AccountLoginPacketKind::Login4:
        SendLogin4();
        return;
    case AccountLoginPacketKind::Legacy:
    default:
        break;
    }

    PACKET_CA_LOGIN pkt{};
    pkt.PacketType = ro::net::GetActiveAccountLoginPacketProfile().accountLogin;
    pkt.Version = ResolveAccountLoginVersion();
    CopyCString(pkt.ID, sizeof(pkt.ID), m_userId);
    CopyCString(pkt.Passwd, sizeof(pkt.Passwd), m_userPassword);
    pkt.clienttype = ResolveAccountClientType();
    if (!CRagConnection::instance()->SendPacket(reinterpret_cast<const char*>(&pkt), static_cast<int>(sizeof(pkt)))) {
        DbgError("[Login] CA_LOGIN send failed: user='%s' version=%u clienttype=%u (clientinfo=%d)\n",
               pkt.ID,
               pkt.Version,
               static_cast<unsigned int>(pkt.clienttype),
               g_version);
        FailAccountLogin("Login: failed to send the account login request.");
        return;
    }
    DbgLog("[Login] CA_LOGIN sent: user='%s' version=%u clienttype=%u (clientinfo=%d)\n",
           pkt.ID,
           pkt.Version,
           static_cast<unsigned int>(pkt.clienttype),
           g_version);
    WaitForAccountLoginReply();
}

void CLoginMode::SendLoginPcBang()
{
    PACKET_CA_LOGIN_PCBANG pkt{};
    pkt.PacketType = PACKETID_CA_LOGIN_PCBANG;
    pkt.Version = ResolveAccountLoginVersion();
    CopyCString(pkt.ID, sizeof(pkt.ID), m_userId);
    CopyCString(pkt.Passwd, sizeof(pkt.Passwd), m_userPassword);
    pkt.clienttype = ResolveAccountClientType();
    FillLocalIpString(pkt.IP, sizeof(pkt.IP));
    FillMacString(pkt.Mac, sizeof(pkt.Mac));

    if (!CRagConnection::instance()->SendPacket(reinterpret_cast<const char*>(&pkt), static_cast<int>(sizeof(pkt)))) {
        DbgError("[Login] CA_LOGIN_PCBANG send failed: user='%s' version=%u clienttype=%u ip=%s\n",
               pkt.ID,
               pkt.Version,
               static_cast<unsigned int>(pkt.clienttype),
               pkt.IP);
        FailAccountLogin("Login: failed to send the account login request.");
        return;
    }

    DbgLog("[Login] CA_LOGIN_PCBANG sent: user='%s' version=%u clienttype=%u ip=%s\n",
           pkt.ID,
           pkt.Version,
           static_cast<unsigned int>(pkt.clienttype),
           pkt.IP);
    WaitForAccountLoginReply();
}

void CLoginMode::SendLogin4()
{
    PACKET_CA_LOGIN4 pkt{};
    pkt.PacketType = PACKETID_CA_LOGIN4;
    pkt.Version = ResolveAccountLoginVersion();
    CopyCString(pkt.ID, sizeof(pkt.ID), m_userId);
    const std::array<u8, 16> digest = ro::cipher::ComputeMd5(m_userPassword, std::strlen(m_userPassword));
    std::memcpy(pkt.PasswdMD5, digest.data(), digest.size());
    pkt.clienttype = ResolveAccountClientType();
    FillMacString(pkt.Mac, sizeof(pkt.Mac));

    if (!CRagConnection::instance()->SendPacket(reinterpret_cast<const char*>(&pkt), static_cast<int>(sizeof(pkt)))) {
        DbgError("[Login] CA_LOGIN4 send failed: user='%s' version=%u clienttype=%u\n",
               pkt.ID,
               pkt.Version,
               static_cast<unsigned int>(pkt.clienttype));
        FailAccountLogin("Login: failed to send the account login request.");
        return;
    }

    DbgLog("[Login] CA_LOGIN4 sent: user='%s' version=%u clienttype=%u\n",
           pkt.ID,
           pkt.Version,
           static_cast<unsigned int>(pkt.clienttype));
    WaitForAccountLoginReply();
}

void CLoginMode::SendSsoPasswordLogin()
{
    constexpr size_t prefixSize = 92;
    constexpr size_t usernameCapacity = 24;
    constexpr size_t passwordCapacity = 33; // Selected server's PASSWD_LENGTH, including its terminator.
    const std::string_view username(m_userId, strnlen(m_userId, sizeof(m_userId)));
    const std::string_view password(m_userPassword, strnlen(m_userPassword, sizeof(m_userPassword)));
    if (username.empty() || username.size() >= usernameCapacity || password.empty() || password.size() >= passwordCapacity) {
        FailAccountLogin("Login: account name or password does not fit the configured 0825 request.");
        return;
    }

    std::array<u8, prefixSize + passwordCapacity> packet{0x25, 0x08};
    const auto size = static_cast<u16>(prefixSize + password.size() + 1);
    const u32 version = ResolveAccountLoginVersion();
    std::memcpy(packet.data() + 2, &size, sizeof(size));
    std::memcpy(packet.data() + 4, &version, sizeof(version));
    packet[8] = ResolveAccountClientType();
    std::memcpy(packet.data() + 9, username.data(), username.size());
    // The selected parser authenticates the trailing value as the account password.
    std::memcpy(packet.data() + prefixSize, password.data(), password.size());
    if (!CRagConnection::instance()->SendPacket(reinterpret_cast<const char*>(packet.data()), size)) {
        FailAccountLogin("Login: failed to send the configured 0825 account request.");
        return;
    }
    WaitForAccountLoginReply();
}

bool CLoginMode::CanChooseLoginProvider() const
{
    return g_serviceType == ServiceKorea && ResolveAccountLoginPacketKind() == AccountLoginPacketKind::LoginChannel;
}

void CLoginMode::SetLoginProvider(int provider)
{
    if (CanChooseLoginProvider() && (provider == 0 || provider == 1)) {
        m_loginProvider = static_cast<u8>(provider);
    }
}

void CLoginMode::SendLoginChannel()
{
    PACKET_CA_LOGIN_CHANNEL pkt{};
    pkt.PacketType = ro::net::GetActiveAccountLoginPacketProfile().accountLoginChannel;
    pkt.Version = ResolveAccountLoginVersion();
    CopyCString(pkt.ID, sizeof(pkt.ID), m_userId);
    CopyCString(pkt.Passwd, sizeof(pkt.Passwd), m_userPassword);
    pkt.clienttype = ResolveAccountClientType();
    FillLocalIpString(pkt.IP, sizeof(pkt.IP));
    FillMacString(pkt.Mac, sizeof(pkt.Mac));
    pkt.IsGravity = g_serviceType == ServiceKorea ? m_loginProvider : 0;

    if (!CRagConnection::instance()->SendPacket(reinterpret_cast<const char*>(&pkt), static_cast<int>(sizeof(pkt)))) {
        DbgError("[Login] CA_LOGIN_CHANNEL send failed: user='%s' version=%u clienttype=%u ip=%s\n",
               pkt.ID,
               pkt.Version,
               static_cast<unsigned int>(pkt.clienttype),
               pkt.IP);
        FailAccountLogin("Login: failed to send the account login request.");
        return;
    }

    DbgLog("[Login] CA_LOGIN_CHANNEL sent: user='%s' version=%u clienttype=%u ip=%s\n",
           pkt.ID,
           pkt.Version,
           static_cast<unsigned int>(pkt.clienttype),
           pkt.IP);
    WaitForAccountLoginReply();
}

void CLoginMode::OnAckHash(const std::vector<u8>& raw)
{
    constexpr size_t headerLength = 4;
    if (raw.size() <= headerLength) {
        DbgLog("[Login] AC_ACK_HASH has no challenge payload (%d bytes)\n", static_cast<int>(raw.size()));
        FailAccountLogin("Login: account server returned an invalid hash challenge.");
        return;
    }

    const size_t payloadLength = raw.size() - headerLength;

    std::vector<u8> digestInput;
    digestInput.reserve(payloadLength + std::strlen(m_userPassword));
    if (g_passwordEncrypt2 != 0) {
        digestInput.insert(digestInput.end(), m_userPassword, m_userPassword + std::strlen(m_userPassword));
        digestInput.insert(digestInput.end(), raw.begin() + headerLength, raw.end());
    } else {
        digestInput.insert(digestInput.end(), raw.begin() + headerLength, raw.end());
        digestInput.insert(digestInput.end(), m_userPassword, m_userPassword + std::strlen(m_userPassword));
    }
    const std::array<u8, 16> digest = ro::cipher::ComputeMd5(digestInput.data(), digestInput.size());

    const AccountLoginPacketKind packetKind = ResolveAccountLoginPacketKind();
    const u8 clientType = ResolveAccountClientType();
    bool sent = false;
    if (packetKind == AccountLoginPacketKind::Login3) {
        const int clientInfo = GetSelectedClientInfoIndex();
        if (clientInfo < 0 || clientInfo > 255) {
            FailAccountLogin("Login error: selected client-info index cannot be encoded in login3.");
            DbgError("[Login] CA_LOGIN3 send skipped: clientinfo index=%d is outside the packet byte range\n", clientInfo);
            return;
        }
        PACKET_CA_LOGIN_HASH_CLIENTINFO pkt{};
        pkt.PacketType = PacketProfile::ActiveLoginChain::kPasswordHashLoginClientInfo;
        pkt.Version = ResolveAccountLoginVersion();
        CopyCString(pkt.ID, sizeof(pkt.ID), m_userId);
        std::memcpy(pkt.PasswdMD5, digest.data(), digest.size());
        pkt.clienttype = clientType;
        pkt.clientinfo = static_cast<u8>(clientInfo);
        sent = CRagConnection::instance()->SendPacket(
            reinterpret_cast<const char*>(&pkt), static_cast<int>(sizeof(pkt)));
        if (!sent) {
            DbgError("[Login] CA_LOGIN3 send failed: user='%s' version=%u challengeBytes=%d clienttype=%u clientinfo=%u\n",
                   pkt.ID, pkt.Version, static_cast<int>(payloadLength),
                   static_cast<unsigned int>(pkt.clienttype), static_cast<unsigned int>(pkt.clientinfo));
            FailAccountLogin("Login: failed to send the account hash response.");
            return;
        }
    } else {
        PACKET_CA_LOGIN_HASH pkt{};
        pkt.PacketType = ro::net::GetActiveAccountLoginPacketProfile().passwordHashLogin;
        pkt.Version = ResolveAccountLoginVersion();
        CopyCString(pkt.ID, sizeof(pkt.ID), m_userId);
        std::memcpy(pkt.PasswdMD5, digest.data(), digest.size());
        pkt.clienttype = clientType;
        sent = CRagConnection::instance()->SendPacket(
            reinterpret_cast<const char*>(&pkt), static_cast<int>(sizeof(pkt)));
        if (!sent) {
            DbgError("[Login] CA_LOGIN_HASH send failed: user='%s' version=%u challengeBytes=%d clienttype=%u\n",
                   pkt.ID, pkt.Version, static_cast<int>(payloadLength),
                   static_cast<unsigned int>(pkt.clienttype));
            FailAccountLogin("Login: failed to send the account hash response.");
            return;
        }
    }
    ResetAccountLoginHandshake();
    DbgLog("[Login] %s sent: challengeBytes=%d clienttype=%u mode=%s\n",
           packetKind == AccountLoginPacketKind::Login3 ? "CA_LOGIN3" : "CA_LOGIN_HASH",
           static_cast<int>(payloadLength), static_cast<unsigned int>(clientType),
           g_passwordEncrypt2 != 0 ? "password+challenge" : "challenge+password");
    WaitForAccountLoginReply();
}

// ---------------------------------------------------------------------------
// 0x0069  AC_ACCEPT_LOGIN  – account server accepted credentials
// Header: type(2)+len(2)+authCode(4)+AID(4)+userLevel(4)+lastIP(4)+lastTime(26)+sex(1) = 47 bytes
// Followed by SERVER_ADDR entries (32 bytes each).
// ---------------------------------------------------------------------------
void CLoginMode::OnAcceptLogin(const std::vector<u8>& raw)
{
    ResetAccountLoginHandshake();
    if (raw.size() < 47) {
        FailAccountLogin("Login error: AC_ACCEPT_LOGIN too short.");
        return;
    }
    const u8* p = raw.data();

    const u16 packetLen = static_cast<u16>(p[2]) | (static_cast<u16>(p[3]) << 8);
    constexpr size_t kAcceptLoginPrefixLength = 47;
    constexpr size_t kServerRecordLength = sizeof(SERVER_ADDR);
    constexpr size_t kServerRecordCapacity = sizeof(m_serverInfo) / sizeof(m_serverInfo[0]);
    if (packetLen != raw.size()
        || packetLen < kAcceptLoginPrefixLength
        || (static_cast<size_t>(packetLen) - kAcceptLoginPrefixLength) % kServerRecordLength != 0) {
        m_numServer = 0;
        m_serverSelected = -1;
        std::memset(m_serverInfo, 0, sizeof(m_serverInfo));
        FailAccountLogin("Login error: malformed AC_ACCEPT_LOGIN server list.");
        return;
    }
    if ((static_cast<size_t>(packetLen) - kAcceptLoginPrefixLength) / kServerRecordLength > kServerRecordCapacity) {
        m_numServer = 0;
        m_serverSelected = -1;
        std::memset(m_serverInfo, 0, sizeof(m_serverInfo));
        FailAccountLogin("Login error: too many AC_ACCEPT_LOGIN server records.");
        return;
    }

    ro::UiMessageStrings autoMessageStrings;autoMessageStrings.Load();
    g_session.m_strAutoMSG=autoMessageStrings.Get(940,"I am away.");
    g_session.m_authCode   = u32(p[4])|(u32(p[5])<<8)|(u32(p[6])<<16)|(u32(p[7])<<24);
    g_session.m_aid        = u32(p[8])|(u32(p[9])<<8)|(u32(p[10])<<16)|(u32(p[11])<<24);
    g_session.m_userLevel  = u32(p[12])|(u32(p[13])<<8)|(u32(p[14])<<16)|(u32(p[15])<<24);

    // Sex byte — some regions add 10; normalise to 0/1.
    u8 rawSex = p[46];
    g_session.m_sex = (rawSex >= 10) ? rawSex - 10 : rawSex;

    // Server list: each SERVER_ADDR is 32 bytes, starts at offset 47.
    m_numServer = 0;
    const int serverListBytes = static_cast<int>(packetLen) - 47;
    if (serverListBytes > 0) {
        const int count = serverListBytes / 32;
        const int toRead = count;
        // Direct memcpy: SERVER_ADDR fields are in network byte order in the packet,
        // and Types.h/SERVER_ADDR matches the on-wire layout (32 bytes).
        std::memcpy(m_serverInfo, p + 47, static_cast<size_t>(toRead) * 32);
        m_numServer = toRead;
    }

    DbgLog("[Login] AC_ACCEPT_LOGIN: aid=%u sex=%d servers=%d\n",
           g_session.m_aid, (int)g_session.m_sex, m_numServer);
    SetLoginStatus("Login: account accepted by server.");

    if (m_numServer == 0) {
        FailAccountLogin("Login error: no char servers in login response.");
        return;
    }

    if (m_numServer > 1) {
        CRagConnection::instance()->Disconnect();
        m_isConnected = 0;
        m_serverSelected = -1;
        m_nextSubMode = LoginSubMode_ServerSelect;
    } else {
        m_serverSelected = 0;
        m_nextSubMode = LoginSubMode_ConnectChar;
    }
}

// ---------------------------------------------------------------------------
// 0x006A  AC_REFUSE_LOGIN  – account server rejected credentials
// ---------------------------------------------------------------------------
void CLoginMode::OnRefuseLogin(const std::vector<u8>& raw)
{
    ResetAccountLoginHandshake();
    const u8 code = (raw.size() > 2) ? raw[2] : 0;
    const std::string message = FormatLoginRefusalMessage(raw);
    DbgLog("[Login] AC_REFUSE_LOGIN: code=%d\n", (int)code);
    SetLoginStatus(message.c_str());
    m_deferredLoginStatus = message;
    m_pendingLoginError = message;
    CRagConnection::instance()->Disconnect();
    m_isConnected = 0;
    m_nextSubMode = LoginSubMode_Login;
}

std::string CLoginMode::FormatLoginRefusalMessage(const std::vector<u8>& packet)
{
    const u8 code = (packet.size() > 2) ? packet[2] : 0;
    const std::string detail = packet.size() >= sizeof(PACKET_AC_REFUSE_LOGIN)
        ? ExtractFixedText(reinterpret_cast<const char*>(packet.data() + 3), sizeof(PACKET_AC_REFUSE_LOGIN::BlockDate))
        : std::string();
    char msg[160];
    switch (code) {
    case 0:  std::snprintf(msg, sizeof(msg), "Login refused: ID not registered."); break;
    case 1:  std::snprintf(msg, sizeof(msg), "Login refused: incorrect password."); break;
    case 2:  std::snprintf(msg, sizeof(msg), "Login refused: account expired."); break;
    case 3:  std::snprintf(msg, sizeof(msg), "Login refused: rejected by the server."); break;
    case 4:  std::snprintf(msg, sizeof(msg), "Login refused: blocked by the GM team."); break;
    case 5:  std::snprintf(msg, sizeof(msg), "Login refused: client version is not accepted by the server."); break;
    case 6:
        if (!detail.empty()) {
            std::snprintf(msg, sizeof(msg), "Login refused: account blocked until %s.", detail.c_str());
        } else {
            std::snprintf(msg, sizeof(msg), "Login refused: account is temporarily blocked.");
        }
        break;
    case 7:  std::snprintf(msg, sizeof(msg), "Login refused: server is busy due to high population."); break;
    case 8:  std::snprintf(msg, sizeof(msg), "Login refused: too many accounts are connected from this company."); break;
    case 9:  std::snprintf(msg, sizeof(msg), "Login refused: ban by DBA."); break;
    case 10: std::snprintf(msg, sizeof(msg), "Login refused: email not confirmed."); break;
    case 11: std::snprintf(msg, sizeof(msg), "Login refused: ban by GM."); break;
    case 12: std::snprintf(msg, sizeof(msg), "Login refused: account is being updated in the database."); break;
    case 13: std::snprintf(msg, sizeof(msg), "Login refused: account is self-locked."); break;
    case 14:
    case 15: std::snprintf(msg, sizeof(msg), "Login refused: account group is not permitted."); break;
    case 99: std::snprintf(msg, sizeof(msg), "Login refused: account no longer exists."); break;
    case 100: std::snprintf(msg, sizeof(msg), "Login refused: login information remains."); break;
    case 101: std::snprintf(msg, sizeof(msg), "Login refused: account is under hacking investigation."); break;
    case 102: std::snprintf(msg, sizeof(msg), "Login refused: account is under bug investigation."); break;
    case 103: std::snprintf(msg, sizeof(msg), "Login refused: character deletion is in progress."); break;
    case 104: std::snprintf(msg, sizeof(msg), "Login refused: spouse character deletion is in progress."); break;
    default: std::snprintf(msg, sizeof(msg), "Login refused (code %d).", (int)code); break;
    }
    return msg;
}

// ---------------------------------------------------------------------------
// 0x006B  HC_ACCEPT_ENTER  – char server returned character list
// Legacy header:  type(2)+len(2)+extension[20] = 24 bytes before char data.
// 2010 header:    type(2)+len(2)+total(1)+premium_start(1)+premium_end(1)+extension[20] = 27 bytes.
// The matched 2010-06-23 profile carries 112-byte records with rename eligibility.
// ---------------------------------------------------------------------------
void CLoginMode::OnAcceptChar(const std::vector<u8>& raw)
{
    if (raw.size() < 4) return;
    const u8* p = raw.data();
    const u16 pktLen = static_cast<u16>(p[2]) | (static_cast<u16>(p[3]) << 8);

    CharListLayout layout = CharListLayout::Legacy;
    size_t headerSize = 0;
    size_t charInfoSize = 0;
    const u32 accountVersion = ResolveAccountLoginVersion();
    const bool renameRoster = accountVersion == kRenameRosterDate
        && LoadCharListLayoutOverride() == CharListLayoutOverride::Auto
        && pktLen >= kExpandedCharListHeaderSize
        && (pktLen - kExpandedCharListHeaderSize) % kRenameRosterRecordSize == 0;
    if (renameRoster) {
        layout = CharListLayout::Expanded;
        headerSize = kExpandedCharListHeaderSize;
        charInfoSize = kRenameRosterRecordSize;
    } else if (!TryResolveCharListLayout(pktLen, &layout, &headerSize, &charInfoSize)) {
        DbgError("[Login] HC_ACCEPT_ENTER: unsupported packet length=%u for CHARACTER_INFO sizes=%zu/%zu\n",
               pktLen,
               sizeof(CHARACTER_INFO),
               sizeof(LEGACY_CHARACTER_INFO_106));
        m_numChar = 0;
        m_selectedCharIndex = 0;
        ReturnToSignIn("Login error: unsupported char-list packet layout.");
        return;
    }

    const size_t characterRecordCount = (static_cast<size_t>(pktLen) - headerSize) / charInfoSize;
    if (characterRecordCount > std::size(m_charInfo)) {
        std::memset(m_charInfo, 0, sizeof(m_charInfo));
        m_numChar = 0;
        m_selectedCharIndex = 0;
        ReturnToSignIn("Login error: too many character records in char-list response.");
        return;
    }

    if (raw.size() != pktLen) {
        m_numChar = 0;
        m_selectedCharIndex = 0;
        ReturnToSignIn("Login error: incomplete character list.");
        return;
    }
    const bool legacy108 = layout == CharListLayout::Legacy && accountVersion < 20090225u;
    decltype(m_charInfo) decoded{};
    for (size_t index = 0; index < characterRecordCount; ++index) {
        const auto* record = p + headerSize + index * charInfoSize;
        auto& character = decoded[index];
        int slot = 0;
        if (renameRoster) {
            character = DecodeRenameRosterRecord(record);
            slot = character.CharNum;
        } else if (layout == CharListLayout::CompactLegacy) {
            LEGACY_CHARACTER_INFO_106 legacy{};
            std::memcpy(&legacy, record, sizeof(legacy));
            slot = legacy.CharNum;
            character = ExpandLegacyCharacterInfo(legacy);
        } else if (legacy108) {
            LEGACY_CHARACTER_INFO_108 legacy{};
            std::memcpy(&legacy, record, sizeof(legacy));
            slot = legacy.CharNum;
            character = ExpandLegacyCharacterInfo(legacy);
        } else {
            std::memcpy(&character, record, sizeof(character));
            slot = character.CharNum;
        }
        if (slot < 0 || slot >= static_cast<int>(std::size(m_charInfo)) || !character.GID
            || std::any_of(decoded, decoded + index, [&](const CHARACTER_INFO& previous) {
                return previous.CharNum == slot || previous.GID == character.GID;
            })) {
            std::memset(m_charInfo, 0, sizeof(m_charInfo));
            m_numChar = 0;
            m_selectedCharIndex = 0;
            ReturnToSignIn("Login error: invalid character identity or slot in character list.");
            return;
        }
    }
    const bool slotMove = m_characterRequest == CharacterRequest::SlotMoveRoster;
    if (slotMove && std::none_of(decoded, decoded + characterRecordCount, [&](const auto& entry) {
        return entry.GID == m_characterRequestGid && entry.CharNum == m_slotMoveTarget;
    })) {
        ReturnToSignIn("Login: the refreshed roster did not confirm the moved character.");
        return;
    }
    std::copy(std::begin(decoded), std::end(decoded), m_charInfo);
    m_numChar = static_cast<int>(characterRecordCount);
    m_rosterCarriesRenameEligibility = renameRoster;
    if (!renameRoster) m_characterBlocks.clear();
    CRagConnection::instance()->SetCharacterCreationReplySize(renameRoster ? sizeof(u16) + kRenameRosterRecordSize : 0);
    m_characterListRequestedAt.reset();
    m_characterKeepaliveTick = GetTickCount();
    if (slotMove) {
        if (auto* chooser = g_windowMgr.m_selectCharWnd) chooser->SetInitialSelection(m_slotMoveTarget);
        m_slotMoveTarget = -1;
        m_characterRequestGid = 0;
        m_characterRequest = CharacterRequest::None;
        SetLoginStatus("Login: character slot moved.");
        return;
    }

    if (layout == CharListLayout::Expanded) {
        DbgLog("[Login] HC_ACCEPT_ENTER: numChar=%d (pktLen=%u header=%zu total=%u premium_start=%u premium_end=%u)\n",
               m_numChar,
               pktLen,
               headerSize,
               static_cast<unsigned int>(p[4]),
               static_cast<unsigned int>(p[5]),
               static_cast<unsigned int>(p[6]));
        } else if (layout == CharListLayout::CompactLegacy) {
         DbgLog("[Login] HC_ACCEPT_ENTER: numChar=%d (pktLen=%u header=%zu charSize=%zu layout=legacy_4_106)\n",
             m_numChar,
             pktLen,
             headerSize,
             charInfoSize);
    } else {
         DbgLog("[Login] HC_ACCEPT_ENTER: numChar=%d (pktLen=%u header=%zu charSize=%zu layout=legacy_24_108)\n",
               m_numChar,
               pktLen,
             headerSize,
             charInfoSize);
    }
    SetLoginStatus("Login: character list received from char server.");

    if (m_numChar == 0) {
        SetLoginStatus("Login: no characters on account.");
        m_selectedCharIndex = 0;
        m_nextSubMode = LoginSubMode_CharSelect;
        return;
    }

    DbgLog("[Login] First char: name='%.24s' GID=%u slot=%d\n",
           reinterpret_cast<const char*>(m_charInfo[0].name),
           m_charInfo[0].GID, (int)m_charInfo[0].CharNum);
    DbgLog("[Login] First char appearance: job=%d head=%d weapon=%d shield=%d accBottom=%d accMid=%d accTop=%d headPal=%d bodyPal=%d hairColor=%u\n",
           static_cast<int>(m_charInfo[0].job),
           static_cast<int>(m_charInfo[0].head),
           static_cast<int>(m_charInfo[0].weapon),
           static_cast<int>(m_charInfo[0].shield),
           static_cast<int>(m_charInfo[0].accessory),
           static_cast<int>(m_charInfo[0].accessory3),
           static_cast<int>(m_charInfo[0].accessory2),
           static_cast<int>(m_charInfo[0].headpalette),
           static_cast<int>(m_charInfo[0].bodypalette),
           static_cast<unsigned int>(m_charInfo[0].haircolor));

    for (int index = 0; index < m_numChar; ++index) {
        const int job = static_cast<int>(m_charInfo[index].job);
        const char* const displayJobName = g_session.GetJobDisplayName(job);
        DbgLog("[Login] Warmed char display name index=%d slot=%d job=%d name='%s'\n",
            index,
            static_cast<int>(m_charInfo[index].CharNum),
            job,
            displayJobName ? displayJobName : "");
    }

    m_selectedCharIndex = 0;
    m_nextSubMode = LoginSubMode_CharSelect;
}

void CLoginMode::OnCharacterBlocks(const std::vector<u8>& pkt)
{
    constexpr size_t headerSize = 4;
    constexpr size_t recordSize = 24;
    if (pkt.size() < headerSize || (pkt.size() - headerSize) % recordSize != 0
        || (pkt.size() - headerSize) / recordSize > std::size(m_charInfo)) return;

    std::map<u32, std::string> blocks;
    for (size_t offset = headerSize; offset < pkt.size(); offset += recordSize) {
        const u8* record = pkt.data() + offset;
        const u32 gid = u32(record[0]) | (u32(record[1]) << 8) | (u32(record[2]) << 16) | (u32(record[3]) << 24);
        const char* timestamp = reinterpret_cast<const char*>(record + sizeof(gid));
        const char* end = timestamp + recordSize - sizeof(gid);
        if (gid == 0 || !blocks.try_emplace(gid, timestamp, std::find(timestamp, end, '\0')).second) return;
    }
    m_characterBlocks = std::move(blocks);
}

// ---------------------------------------------------------------------------
void CLoginMode::OnCharacterSlotMoveReply(const std::vector<u8>& pkt)
{
    if (m_subMode != LoginSubMode_CharSelect || m_nextSubMode != -1
        || m_characterRequest != CharacterRequest::SlotMove) return;
    if (pkt.size() != 8 || pkt[2] != 8 || pkt[3] != 0 || pkt[4] > 1 || pkt[5] != 0) {
        ReturnToSignIn("Login: invalid character slot move result.");
        return;
    }
    if (pkt[4] == 1) {
        m_slotMoveTarget = -1;
        m_characterRequestGid = 0;
        m_characterRequest = CharacterRequest::None;
        SetLoginStatus("Login: the server declined the character slot move.");
        return;
    }
    m_characterRequest = CharacterRequest::SlotMoveRoster;
    m_characterRequestSentAt = GetTickCount();
    SetLoginStatus("Login: waiting for the updated character roster.");
}

void CLoginMode::ClearCharacterRename()
{
    m_characterRequest = CharacterRequest::None;
    m_characterRequestGid = 0;
    m_pendingCharacterName.clear();
}

void CLoginMode::OnCharacterRenameReply(u16 opcode, const std::vector<u8>& pkt)
{
    const bool validation = opcode == 0x028E;
    const auto expected = validation ? CharacterRequest::RenameValidation : CharacterRequest::RenameCommit;
    if (m_subMode != LoginSubMode_CharSelect || m_nextSubMode != -1 || m_characterRequest != expected) return;
    if (pkt.size() != 4 || (validation && (pkt[2] > 1 || pkt[3] != 0))) {
        ReturnToSignIn("Login: invalid character rename result.");
        return;
    }
    if (validation) {
        if (pkt[2] == 0) {
            ClearCharacterRename();
            SetLoginStatus("Login: the server rejected the proposed name.");
            return;
        }
        m_characterRequest = CharacterRequest::RenameConfirmation;
        const auto name = m_pendingCharacterName;
        const bool confirmed = ConfirmCharacterRename(name);
        if (m_characterRequest != CharacterRequest::RenameConfirmation || !m_isConnected
            || m_subMode != LoginSubMode_CharSelect || m_nextSubMode != -1) return;
        if (!confirmed) {
            ClearCharacterRename();
            SetLoginStatus("Login: character rename canceled.");
            return;
        }
        std::array<u8, 6> request{0x8f, 0x02};
        std::memcpy(request.data() + 2, &m_characterRequestGid, sizeof(m_characterRequestGid));
        if (!CRagConnection::instance()->SendPacket(reinterpret_cast<const char*>(request.data()), request.size())) {
            ReturnToSignIn("Login: rename request failed. Sign in again to check the character name.");
            return;
        }
        m_characterRequest = CharacterRequest::RenameCommit;
        m_characterRequestSentAt = GetTickCount();
        SetLoginStatus("Login: waiting for the character rename.");
        return;
    }
    if (pkt[2] != 0 || pkt[3] != 0) {
        const u16 result = static_cast<u16>(pkt[2]) | (static_cast<u16>(pkt[3]) << 8);
        ClearCharacterRename();
        switch (result) {
        case 1: SetLoginStatus("Login: this character has no rename allowance remaining."); break;
        case 2: SetLoginStatus("Login: the server could not find a prepared rename for this character."); break;
        case 3: SetLoginStatus("Login: the server could not save the new character name."); break;
        case 4: SetLoginStatus("Login: the proposed name is no longer available."); break;
        case 5: SetLoginStatus("Login: this server requires leaving the guild before renaming."); break;
        case 6: SetLoginStatus("Login: this server requires leaving the party before renaming."); break;
        case 8: SetLoginStatus("Login: the server rejected the proposed name at commit."); break;
        default: SetLoginStatus("Login: the server declined the character rename."); break;
        }
        return;
    }
    auto* end = m_charInfo + m_numChar;
    auto* entry = std::find_if(m_charInfo, end, [&](const auto& character) { return character.GID == m_characterRequestGid; });
    if (entry == end) {
        ReturnToSignIn("Login: renamed character is missing from the roster.");
        return;
    }
    std::memset(entry->name, 0, sizeof(entry->name));
    std::memcpy(entry->name, m_pendingCharacterName.data(), m_pendingCharacterName.size());
    entry->bIsChangedCharName = 1;
    if (auto* chooser = g_windowMgr.m_selectCharWnd) chooser->SetInitialSelection(chooser->GetSelectedSlotNumber());
    ClearCharacterRename();
    SetLoginStatus("Login: character renamed.");
}

void CLoginMode::OnCharacterRosterPage(const std::vector<u8>& pkt)
{
    if (m_subMode != LoginSubMode_CharSelect || m_nextSubMode != -1
        || m_characterRequest != CharacterRequest::RosterRefresh) return;

    constexpr size_t header = 4;
    const size_t recordSize = m_rosterCarriesRenameEligibility
        ? kRenameRosterRecordSize : sizeof(LEGACY_CHARACTER_INFO_108);
    if (pkt.size() < header || (pkt.size() - header) % recordSize != 0
        || (pkt.size() - header) / recordSize > std::size(m_charInfo)
        || (!m_threeCharacterRosterPage.empty() && pkt.size() != header)) {
        ReturnToSignIn("Login: invalid character roster refresh.");
        return;
    }

    const auto& page = m_threeCharacterRosterPage.empty() ? pkt : m_threeCharacterRosterPage;
    const size_t count = (page.size() - header) / recordSize;
    decltype(m_charInfo) decoded{};
    for (size_t i = 0; i < count; ++i) {
        const auto* record = page.data() + header + i * recordSize;
        if (m_rosterCarriesRenameEligibility) {
            decoded[i] = DecodeRenameRosterRecord(record);
        } else {
            LEGACY_CHARACTER_INFO_108 legacy{};
            std::memcpy(&legacy, record, recordSize);
            decoded[i] = ExpandLegacyCharacterInfo(legacy);
        }
        const auto& entry = decoded[i];
        if (!entry.GID || static_cast<size_t>(entry.CharNum) >= std::size(m_charInfo)
            || std::any_of(decoded, decoded + i, [&](const auto& previous) {
                return previous.GID == entry.GID || previous.CharNum == entry.CharNum;
            })) {
            ReturnToSignIn("Login: invalid character identity or slot in roster refresh.");
            return;
        }
    }
    // Both supported writers send an empty terminator after exactly three records.
    if (count == 3 && m_threeCharacterRosterPage.empty()) {
        m_threeCharacterRosterPage = pkt;
        return;
    }
    m_threeCharacterRosterPage.clear();
    std::copy(std::begin(decoded), std::end(decoded), m_charInfo);
    m_numChar = static_cast<int>(count);
    m_characterRequest = CharacterRequest::None;
    if (auto* chooser = g_windowMgr.m_selectCharWnd) {
        chooser->SetInitialSelection(chooser->GetSelectedSlotNumber());
    }
    SetLoginStatus("Login: character list refreshed.");
}

// 0x006C  HC_REFUSE_ENTER  – char server refused entry
// ---------------------------------------------------------------------------
void CLoginMode::OnRefuseChar(const std::vector<u8>& raw)
{
    const u8 code = (raw.size() > 2) ? raw[2] : 0;
    std::string message = "Character server refused entry (code " + std::to_string(code) + ").";
    if (code == 0) message = "Character server denied entry. Sign in again to retry.";
    if (code == 1) message = "Character server account ID mismatch. Sign in again to retry.";
    DbgLog("[Login] HC_REFUSE_ENTER: code=%d\n", (int)code);
    ReturnToSignIn(message.c_str());
    m_pendingLoginError = message;
}

// ---------------------------------------------------------------------------
// 0x006D  HC_ACCEPT_MAKECHAR  – char server accepted the new character
// Layout: type(2) + CHARACTER_INFO(108) = 110 bytes for this client family.
// ---------------------------------------------------------------------------
void CLoginMode::OnAcceptMakeChar(const std::vector<u8>& raw)
{
    const size_t expectedSize = m_rosterCarriesRenameEligibility
        ? sizeof(u16) + kRenameRosterRecordSize : sizeof(PACKET_HC_ACCEPT_MAKECHAR);
    if (raw.size() != expectedSize) {
        ReturnToSignIn("Login: incomplete character creation result. Sign in again to refresh the character list.");
        return;
    }

    CHARACTER_INFO created{};
    int slot = 0;
    if (m_rosterCarriesRenameEligibility) {
        created = DecodeRenameRosterRecord(raw.data() + sizeof(u16));
        slot = created.CharNum;
    } else if (ResolveAccountLoginVersion() < 20090225u) {
        LEGACY_CHARACTER_INFO_108 legacy{};
        std::memcpy(&legacy, raw.data() + sizeof(u16), sizeof(legacy));
        slot = legacy.CharNum;
        created = ExpandLegacyCharacterInfo(legacy);
    } else {
        std::memcpy(&created, raw.data() + sizeof(u16), sizeof(created));
        slot = created.CharNum;
    }
    if (!created.GID || slot != m_selectedCharSlot || slot < 0 || slot >= static_cast<int>(std::size(m_charInfo))
        || m_numChar < 0 || m_numChar >= static_cast<int>(std::size(m_charInfo))
        || std::any_of(m_charInfo, m_charInfo + m_numChar, [&](const CHARACTER_INFO& previous) {
            return previous.CharNum == created.CharNum || previous.GID == created.GID;
        })) {
        ReturnToSignIn("Login: unexpected character creation result. Sign in again to refresh the character list.");
        return;
    }
    m_characterRequest = CharacterRequest::None;

    m_selectedCharIndex = m_numChar;
    m_charInfo[m_numChar++] = created;
    m_characterSlotToShow = slot;

    DbgLog("[Login] HC_ACCEPT_MAKECHAR: name='%.24s' gid=%u slot=%d totalChars=%d\n",
           reinterpret_cast<const char*>(created.name), created.GID, (int)created.CharNum, m_numChar);
    m_deferredLoginStatus = "Login: character created successfully.";
    SetLoginStatus(m_deferredLoginStatus.c_str());
    m_nextSubMode = LoginSubMode_CharSelect;
}

// ---------------------------------------------------------------------------
// 0x006E  HC_REFUSE_MAKECHAR  – char server refused the new character
// ---------------------------------------------------------------------------
void CLoginMode::OnRefuseMakeChar(const std::vector<u8>& raw)
{
    m_characterRequest = CharacterRequest::None;
    const u8 code = (raw.size() > 2) ? raw[2] : 0;
    const char* reason = nullptr;
    switch (code) {
    case 0:
        reason = "character name already exists";
        break;
    case 1:
        reason = "age restriction";
        break;
    case 3:
        reason = "invalid character slot";
        break;
    case 255:
        reason = "character creation denied";
        break;
    default:
        reason = "unrecognized result";
        break;
    }

    char msg[96];
    std::snprintf(msg, sizeof(msg), "Login: character creation failed (%s, code %d).", reason, (int)code);
    DbgLog("[Login] HC_REFUSE_MAKECHAR: code=%d (%s)\n", (int)code, reason);
    SetLoginStatus(msg);
    m_deferredLoginStatus = msg;
    m_characterSlotToShow = m_selectedCharSlot;
    m_pendingLoginError = msg;
    m_nextSubMode = LoginSubMode_CharSelect;
}

void CLoginMode::ResetScheduledDeletion()
{
    m_scheduledDeletions.clear();
    m_pendingScheduledDeleteGid = 0;
    m_pendingScheduledDeleteReply = 0;
}

bool CLoginMode::RequestScheduledDeletion(ScheduledDeleteAction action, u32 gid, std::string_view birthDate)
{
    if (!m_isConnected || m_subMode != LoginSubMode_CharSelect || m_nextSubMode != -1
        || m_characterRequest != CharacterRequest::None || m_pendingDeleteCharGid || !gid
        || ro::net::GetActiveCharacterPacketProfile().id != ro::net::PacketVersionId::PacketVer23) {
        return false;
    }
    const auto* character = std::find_if(m_charInfo, m_charInfo + m_numChar,
        [gid](const auto& entry) { return entry.GID == gid; });
    if (character == m_charInfo + m_numChar) return false;

    u16 opcode = 0x0827;
    size_t size = 6;
    std::array<u8, 12> bytes{};
    switch (action) {
    case ScheduledDeleteAction::Reserve:
        break;
    case ScheduledDeleteAction::Cancel:
        opcode = 0x082B;
        break;
    case ScheduledDeleteAction::Confirm:
        if (!ro::IsCompactDeleteBirthDate(birthDate)) return false;
        opcode = 0x0829;
        size = bytes.size();
        std::copy(birthDate.begin(), birthDate.end(), bytes.begin() + 6);
        break;
    }
    bytes[0] = static_cast<u8>(opcode);
    bytes[1] = static_cast<u8>(opcode >> 8);
    for (unsigned i = 0; i < 4; ++i) bytes[2 + i] = static_cast<u8>(gid >> (8 * i));
    if (!CRagConnection::instance()->SendPacket(reinterpret_cast<const char*>(bytes.data()), static_cast<int>(size))) {
        ReturnToSignIn("Login: failed to send scheduled deletion request. Sign in again to refresh the character list.");
        return false;
    }
    m_pendingScheduledDeleteGid = gid;
    m_pendingScheduledDeleteReply = opcode + 1;
    m_characterRequest = CharacterRequest::ScheduledDelete;
    m_characterRequestSentAt = GetTickCount();
    SetLoginStatus("Login: waiting for scheduled deletion response...");
    return true;
}

void CLoginMode::HandleScheduledDeletionReply(u16 opcode, const std::vector<u8>& packet)
{
    if (m_characterRequest != CharacterRequest::ScheduledDelete || m_subMode != LoginSubMode_CharSelect
        || opcode != m_pendingScheduledDeleteReply
        || packet.size() != (opcode == 0x0828 ? 14u : 10u)) return;
    const auto readWord = [&](size_t offset) {
        return u32(packet[offset]) | (u32(packet[offset + 1]) << 8)
            | (u32(packet[offset + 2]) << 16) | (u32(packet[offset + 3]) << 24);
    };
    const u32 gid = readWord(2);
    if (gid != m_pendingScheduledDeleteGid) return;
    m_characterRequest = CharacterRequest::None;
    m_pendingScheduledDeleteGid = 0;
    m_pendingScheduledDeleteReply = 0;
    const auto* character = std::find_if(m_charInfo, m_charInfo + m_numChar,
        [gid](const auto& entry) { return entry.GID == gid; });
    if (character == m_charInfo + m_numChar) return;

    const u32 result = readWord(6);
    const auto refuse = [&](const std::string& message) {
        SetLoginStatus(message.c_str());
        ShowLoginErrorDialog(message.c_str());
    };
    const auto unexpected = [&] {
        refuse("Login: scheduled deletion failed (code " + std::to_string(static_cast<s32>(result)) + ").");
    };
    if (opcode == 0x0828) {
        if (result == 1) {
            m_scheduledDeletions[gid] = readWord(10);
            SetLoginStatus("Login: character queued for deletion.");
        } else if (result == 0) {
            m_scheduledDeletions.try_emplace(gid, 0);
            SetLoginStatus("Login: character was already queued for deletion.");
        } else if (result == 3) {
            refuse("Login: the character is unavailable or the server could not save the deletion reservation.");
        } else if (result == 4) {
            refuse("Login: guild membership prevents scheduling deletion.");
        } else if (result == 5) {
            refuse("Login: party membership prevents scheduling deletion.");
        } else {
            unexpected();
        }
    } else if (opcode == 0x082C) {
        if (result == 1) {
            m_scheduledDeletions.erase(gid);
            SetLoginStatus("Login: scheduled character deletion canceled.");
        } else if (result == 2) {
            refuse("Login: the character is unavailable or the server could not cancel the deletion reservation.");
        } else {
            unexpected();
        }
    } else if (result == 1) {
        ApplyCharacterDeletion(gid, character->CharNum);
        m_nextSubMode = LoginSubMode_CharSelect;
    } else if (result == 2) {
        refuse("Login: character level, party or guild membership prevents deletion.");
    } else if (result == 3) {
        refuse("Login: the character is unavailable or the server could not complete deletion.");
    } else if (result == 4) {
        refuse("Login: character deletion is not queued or its delay has not elapsed.");
    } else if (result == 5) {
        refuse("Login: the birth date did not match.");
    } else {
        unexpected();
    }
    if (g_windowMgr.m_selectCharWnd) g_windowMgr.m_selectCharWnd->Invalidate();
}

// 0x006F HC_ACCEPT_DELETECHAR
void CLoginMode::OnAcceptDeleteChar(const std::vector<u8>& raw)
{
    if (raw.size() != 2 || m_subMode != LoginSubMode_DeleteChar || !m_pendingDeleteCharGid) {
        return;
    }

    const u32 deletedGid = m_pendingDeleteCharGid;
    const int deletedSlot = m_pendingDeleteCharSlot;
    m_characterRequest = CharacterRequest::None;
    m_pendingDeleteCharGid = 0;
    m_pendingDeleteCharSlot = -1;
    ApplyCharacterDeletion(deletedGid, deletedSlot);
    m_nextSubMode = LoginSubMode_CharSelect;
}

void CLoginMode::ApplyCharacterDeletion(u32 deletedGid, int deletedSlot)
{
    int writeIndex = 0;
    bool removed = false;
    for (int readIndex = 0; readIndex < m_numChar; ++readIndex) {
        const CHARACTER_INFO& info = m_charInfo[readIndex];
        const bool matchesPendingDelete = info.GID == deletedGid;
        if (matchesPendingDelete && !removed) {
            removed = true;
            continue;
        }
        if (writeIndex != readIndex) {
            m_charInfo[writeIndex] = info;
        }
        ++writeIndex;
    }

    for (int index = writeIndex; index < m_numChar; ++index) {
        std::memset(&m_charInfo[index], 0, sizeof(m_charInfo[index]));
    }
    m_numChar = writeIndex;
    m_selectedCharSlot = deletedSlot >= 0 ? deletedSlot : 0;
    m_characterSlotToShow = m_selectedCharSlot;
    m_selectedCharIndex = -1;
    m_scheduledDeletions.erase(deletedGid);
    ClearSelectedCharacterIfMatches(deletedGid);

    DbgLog("[Login] HC_ACCEPT_DELETECHAR: gid=%u slot=%d removed=%d totalChars=%d\n",
           deletedGid,
           deletedSlot,
           removed ? 1 : 0,
           m_numChar);
    m_deferredLoginStatus = removed ? "Login: character deleted successfully."
        : "Login: delete acknowledged, but the character was not found locally.";
    SetLoginStatus(m_deferredLoginStatus.c_str());
}

// ---------------------------------------------------------------------------
// 0x0070  HC_REFUSE_DELETECHAR  – char server refused to delete the character
// ---------------------------------------------------------------------------
void CLoginMode::OnRefuseDeleteChar(const std::vector<u8>& raw)
{
    if (raw.size() != 3 || m_subMode != LoginSubMode_DeleteChar || !m_pendingDeleteCharGid) {
        return;
    }
    const u8 code = raw[2];
    std::string message;
    switch (code) {
    case 0:
        message = "The server refused deletion. Check the deletion key and any required waiting period. The server may also restrict deletion by level or have a database error.";
        break;
    case 1:
        message = "Character deletion failed because the slot is no longer valid.";
        break;
    case 2:
        message = "Character deletion is restricted by party or guild membership.";
        break;
    default:
        message = "Character deletion failed (code " + std::to_string(code) + ").";
        break;
    }

    DbgLog("[Login] HC_REFUSE_DELETECHAR: gid=%u slot=%d code=%u\n",
           m_pendingDeleteCharGid,
           m_pendingDeleteCharSlot,
           static_cast<unsigned int>(code));
    m_characterRequest = CharacterRequest::None;
    if (m_pendingDeleteCharSlot >= 0) m_characterSlotToShow = m_pendingDeleteCharSlot;
    m_pendingDeleteCharGid = 0;
    m_pendingDeleteCharSlot = -1;
    m_deferredLoginStatus = message;
    SetLoginStatus(m_deferredLoginStatus.c_str());
    m_nextSubMode = LoginSubMode_CharSelect;
    m_pendingLoginError = message;
}

// ---------------------------------------------------------------------------
// 0x0071  HC_NOTIFY_ZONESVR  – char server providing zone server address
// Layout: type(2)+GID(4)+mapName(16)+IP(4)+port(2) = 28 bytes
// ---------------------------------------------------------------------------
void CLoginMode::OnNotifyZonesvr(const std::vector<u8>& raw)
{
    if (raw.size() < 28) return;
    const u8* p = raw.data();
    const u32 gid = u32(p[2])|(u32(p[3])<<8)|(u32(p[4])<<16)|(u32(p[5])<<24);
    if (!gid || gid != m_characterRequestGid || m_selectedCharIndex < 0 || m_selectedCharIndex >= m_numChar
        || m_charInfo[m_selectedCharIndex].GID != gid) {
        ReturnToSignIn("Login: the map server reply names a different character. Sign in again to retry.");
        return;
    }
    // Map name: 16 bytes starting at offset 6, may include .gat extension.
    char mapName[17] = {};
    std::memcpy(mapName, p + 6, 16);
    mapName[16] = '\0';

    // Strip extension (.gat or .rsw) to get the bare map name.
    char* dot = std::strrchr(mapName, '.');
    if (dot) *dot = '\0';
    // Zone server IP (network byte order in packet; inet_ntoa handles it).
    const u32 zoneIpRaw = u32(p[22])|(u32(p[23])<<8)|(u32(p[24])<<16)|(u32(p[25])<<24);
    // The port field on the wire is little-endian.
    const u16 portRaw = static_cast<u16>(p[26]) | (static_cast<u16>(p[27]) << 8);
    if (mapName[0] == '\0' || zoneIpRaw == 0 || portRaw == 0) {
        ReturnToSignIn("Login: the character server supplied an incomplete map endpoint. Sign in again to retry.");
        return;
    }

    m_characterRequest = CharacterRequest::None;
    g_session.SetSelectedCharacterAppearance(m_charInfo[m_selectedCharIndex]);
    g_session.LoadSkillUseLevels(m_charInfo[m_selectedCharIndex].CharNum);
    // A validated character selection starts a new social session. An unpartied
    // character may never receive a roster. Map transfers bypass this handler.
    g_session.ClearFriend();
    g_session.ClearParty();
    g_session.m_partyBookingRegistrationPending = false;
    g_session.m_gid = gid;
    g_session.m_localGuild = {};
    g_session.m_guildWindow = {};
    CopyCString(g_session.m_curMap, sizeof(g_session.m_curMap), mapName);

    in_addr za{};
    za.s_addr = zoneIpRaw;
    CopyCString(m_zoneAddr, sizeof(m_zoneAddr), inet_ntoa(za));
    m_zonePort = static_cast<int>(portRaw);

    DbgLog("[Login] HC_NOTIFY_ZONESVR: gid=%u map='%s' zone=%s:%d\n",
           g_session.m_gid, g_session.m_curMap, m_zoneAddr, m_zonePort);

    CRagConnection::instance()->Disconnect();
    m_isConnected = 0;
    m_nextSubMode = LoginSubMode_ZoneConnect;
}

// ---------------------------------------------------------------------------
// 0x0073 / 0x02EB  ZC_ACCEPT_ENTER / ZC_ACCEPT_ENTER2
// Shared core layout: type(2)+serverTick(4)+posX_Y_dir(3 packed bytes)
// ---------------------------------------------------------------------------
void CLoginMode::OnZcAcceptEnter(const std::vector<u8>& raw)
{
    if (raw.size() < 2) return;
    const u16 packetId = static_cast<u16>(raw[0] | (raw[1] << 8));
    const auto entry = ro::net::DecodeActiveMapAcceptEnter(packetId, raw.data(), static_cast<int>(raw.size()));
    if (!entry) return;

    g_session.SetServerTime(entry->tick);
    g_session.SetPlayerPosDir(entry->x, entry->y, entry->direction);
    if (entry->font) g_session.m_playerFont = *entry->font;

    char curMap[40];
    std::snprintf(curMap, sizeof(curMap), "%s.rsw", g_session.m_curMap);

        DbgLog("[Login] ZC_ACCEPT_ENTER: opcode=0x%04X map=%s x=%d y=%d dir=%d tick=%u -> switching to GameMode\n",
            packetId, curMap, entry->x, entry->y, entry->direction, entry->tick);

    g_modeMgr.Switch(1, curMap);
}

// ---------------------------------------------------------------------------
// 0x0081  SC_NOTIFY_BAN  – server disconnecting us
// ---------------------------------------------------------------------------
void CLoginMode::OnDisconnectMsg(const std::vector<u8>& raw)
{
    ResetAccountLoginHandshake();
    const u8 code = (raw.size() > 2) ? raw[2] : 0;
    // The character server can refuse selection before it hands off to a map.
    const std::string message = code == 1 && m_characterRequest == CharacterRequest::Select
        ? kMapServerUnavailableLoginStatus : FormatLoginDisconnectMessage(raw);
    DbgLog("[Login] SC_NOTIFY_BAN: code=%d\n", (int)code);
    ReturnToSignIn(message.c_str());
    m_pendingLoginError = message;
}

std::string CLoginMode::FormatLoginDisconnectMessage(const std::vector<u8>& packet)
{
    const u8 code = (packet.size() > 2) ? packet[2] : 0;
    switch (code) {
    case 1: return "Disconnected by server: login service unavailable or access restricted.";
    case 2: return "Disconnected by server: someone else signed in with this account.";
    case 8: return "Disconnected by server: the previous login session is still online.";
    default: return "Disconnected by server (code " + std::to_string(static_cast<unsigned int>(code)) + ").";
    }
}

void CLoginMode::OnNotifyError(const std::vector<u8>& raw)
{
    ResetAccountLoginHandshake();
    const std::string message = ExtractPacketText(raw, 4);
    const char* dialogText = message.empty() || message.front() == '\0'
        ? "Login failed: server returned an empty error message."
        : message.c_str();

    DbgError("[Login] AC_NOTIFY_ERROR: len=%d message='%s'\n",
           static_cast<int>(raw.size()),
           dialogText);

    ReturnToSignIn(dialogText);
    m_pendingLoginError = dialogText;
}
