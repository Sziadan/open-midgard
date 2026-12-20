#pragma once
#include "Mode.h"
#include "core/CharacterDialog.h"
#include <vector>
#include <string>
#include <cstdint>
#include <map>
#include <optional>
#include <string_view>

// Forward declarations
class UIWaitWnd;

void SetPendingLoginStatus(const char* status, bool showErrorDialog = false);
bool AdoptPendingLoginStatus(std::string& deferredStatus);
std::string ConsumeDeferredLoginStatus(std::string& deferredStatus, const char* normalStatus);

// Internal account-list entry used by the login UI (distinct from session::accountInfo).
struct LoginAccountInfo {
    int  accountId;
    char accountName[24];
};

struct BILLING_INFO {
    u32 code;
    u32 time1;
    u32 time2;
};

//===========================================================================
// CLoginMode  –  Handles account login and character selection
//===========================================================================
class CLoginMode : public CMode {
public:
    enum LoginMessage {
        LoginMsg_Quit = 2,
        LoginMsg_ReturnToLogin = 30,
        LoginMsg_RequestConnect = 10000,
        LoginMsg_SetPassword = 10007,
        LoginMsg_SetUserId = 10008,
        LoginMsg_Disconnect = 10011,
        LoginMsg_SetEmail = 10012,
        LoginMsg_GetEmail = 10013,
        LoginMsg_GetMakingCharName = 10014,
        LoginMsg_SetMakingCharName = 10015,
        LoginMsg_GetCharParam = 10016,
        LoginMsg_SetCharParam = 10017,
        LoginMsg_RequestAccount = 10018,
        LoginMsg_SaveAccount = 10030,
        LoginMsg_Intro = 10031,
        LoginMsg_GetCharInfo = 10032,
        LoginMsg_GetCharCount = 10033,
        LoginMsg_SelectCharacter = 10034,
        LoginMsg_RequestMakeCharacter = 10035,
        LoginMsg_RequestDeleteCharacter = 10036,
        LoginMsg_CreateCharacter = 10037,
        LoginMsg_ReturnToCharSelect = 10038,
        LoginMsg_SelectClientInfo = 10039,
        LoginMsg_SelectCharacterServer = 10040,
        LoginMsg_RefreshCharacterRoster = 10041,
        LoginMsg_MoveCharacterSlot = 10042,
        LoginMsg_RenameCharacter = 10043
    };

    enum LoginSubMode {
        LoginSubMode_Notice = 0,
        LoginSubMode_Licence = 1,
        LoginSubMode_AccountList = 2,
        LoginSubMode_Login = 3,
        LoginSubMode_ConnectAccount = 4,
        LoginSubMode_ConnectChar = 5,
        LoginSubMode_ServerSelect = 6,
        LoginSubMode_CharSelect = 7,
        LoginSubMode_MakeChar = 8,
        LoginSubMode_SelectChar = 9,
        LoginSubMode_DeleteChar = 10,
        LoginSubMode_ZoneConnect = 12,
        LoginSubMode_SubAccount = 13,
        LoginSubMode_CharSelectReturn = 19
    };

    CLoginMode();
    virtual ~CLoginMode();

    virtual void OnInit(const char* worldName) override;
    virtual void OnExit() override;
    virtual int  OnRun() override;
    virtual void OnUpdate() override;
    virtual msgresult_t SendMsg(int msg, msgparam_t wparam, msgparam_t lparam, msgparam_t extra) override;
    virtual void OnChangeState(int newState) override;

    const char* GetEmail() const { return m_emaiAddress; }
    const char* GetMakingCharName() const { return m_makingCharName; }
    const int* GetCharParam() const { return m_charParam; }
    CHARACTER_INFO* GetCharInfo() { return m_charInfo; }
    const CHARACTER_INFO* GetCharInfo() const { return m_charInfo; }
    int GetCharCount() const { return m_numChar; }
    bool CanChangeCharacterSlots() const;
    bool CanRenameCharacter(int index) const;
    enum class ScheduledDeleteAction { Reserve, Confirm, Cancel };
    bool RequestScheduledDeletion(ScheduledDeleteAction action, u32 gid, std::string_view birthDate = {});
    const std::map<u32, u32>& GetScheduledDeletions() const { return m_scheduledDeletions; }
    bool CanChooseLoginProvider() const;
    int GetLoginProvider() const { return m_loginProvider; }
    void SetLoginProvider(int provider);

    // Memory layout from HighPriest.exe.h:31161
    int m_charParam[8];
    char m_makingCharName[64];
    char m_emaiAddress[128];
    char m_userPassword[64];
    char m_userId[64];
    int m_numServer;
    int m_serverSelected;
    int m_numChar;
    int m_selectedCharIndex;
    int m_selectedCharSlot;
    u32 m_pendingDeleteCharGid;
    int m_pendingDeleteCharSlot;
    std::string m_pendingDeleteCharKey;
    u32 m_subModeStartTime;
    SERVER_ADDR m_serverInfo[100];
    CHARACTER_INFO m_charInfo[12];
    std::string m_wallPaperBmpName;
    BILLING_INFO m_billingInfo;
    u32 m_syncRequestTime;
    bool m_waitingForPasswordHash;
    std::optional<u32> m_accountLoginSentAt;
    u8 m_loginProvider = 0;
    UIWaitWnd* m_wndWait;
    std::vector<LoginAccountInfo> m_accountInfo;
    std::vector<LoginAccountInfo> m_accountInfo2;
    u8 m_multiLang;
    int m_nSelectedAccountNo;
    int m_nSelectedAccountNo2;
    std::string m_strErrorInfo;

protected:
    using CharacterDeleteChoice = ro::CharacterDeleteChoice;
    virtual CharacterDeleteChoice ChooseCharacterDeletion(const CHARACTER_INFO& character, std::string& deletionKey);
    virtual bool ConfirmCharacterDeletion(const CHARACTER_INFO& character);
    virtual std::string PromptCharacterRename();
    virtual bool ConfirmCharacterRename(const std::string& name);

private:
    friend struct LoginModeReplayAccess;
    void SetLoginStatus(const char* status);
    void ResetScheduledDeletion();
    void HandleScheduledDeletionReply(u16 opcode, const std::vector<u8>& packet);
    void ApplyCharacterDeletion(u32 gid, int slot);
    std::map<u32, u32> m_scheduledDeletions;
    u32 m_pendingScheduledDeleteGid = 0;
    u16 m_pendingScheduledDeleteReply = 0;
    static std::string FormatLoginDisconnectMessage(const std::vector<u8>& packet);
    static std::string FormatLoginRefusalMessage(const std::vector<u8>& packet);
    std::string m_deferredLoginStatus;
    std::string m_pendingLoginError;
    bool m_deferredLoginErrorDialog = false;
    std::optional<int> m_characterSlotToShow;
    bool LoadClientInfoCandidates();

    // Network polling — called each frame while connected
    void PollNetwork();
    void ResetAccountLoginHandshake();
    void FailAccountLogin(const char* message);
    void UpdateAccountHashTimeout(u32 now);
    void UpdateAccountLoginTimeout(u32 now);
    void WaitForAccountLoginReply();
    void UpdateCharacterListTimeout(u32 now);
    void BeginCharacterServerEntry();
    void UpdateCharacterKeepalive(u32 now);
    void UpdateCharacterRequestTimeout(u32 now);
    void ReturnToSignIn(const char* message);
    void FailZoneEntry(const char* message);
    void UpdateZoneEntryTimeout(u32 now);
    std::optional<u32> m_zoneEntrySentAt;
    std::optional<u32> m_characterListRequestedAt;
    std::optional<u32> m_characterKeepaliveTick;
    enum class CharacterRequest { None, Select, Create, Delete, ScheduledDelete, RosterRefresh,
        SlotMove, SlotMoveRoster, RenameValidation, RenameConfirmation, RenameCommit };
    CharacterRequest m_characterRequest = CharacterRequest::None;
    u32 m_characterRequestSentAt = 0;
    u32 m_characterRequestGid = 0;
    int m_slotMoveTarget = -1;
    bool m_rosterCarriesRenameEligibility = false;
    std::map<u32, std::string> m_characterBlocks;
    std::string m_pendingCharacterName;
    std::vector<u8> m_threeCharacterRosterPage;
    bool OpenAccountConnection();
    void BeginAccountAuthentication(bool allowChallenge = true);
    bool SendConnectInfoChanged();
    bool SendExeHashCheck();
    void SendPasswordHashRequest();
    void SendPlainAccountLogin();
    void SendSsoPasswordLogin();
    void SendLoginPcBang();
    void SendLogin4();
    void SendLoginChannel();

    // Packet handlers (called from PollNetwork)
    void OnAckHash(const std::vector<u8>& pkt);      // 0x01DC
    void OnAcceptLogin(const std::vector<u8>& pkt);   // 0x0069
    void OnRefuseLogin(const std::vector<u8>& pkt);   // 0x006A
    void OnAcceptChar(const std::vector<u8>& pkt);    // 0x006B
    void OnCharacterBlocks(const std::vector<u8>& pkt); // 0x020D
    void OnCharacterRosterPage(const std::vector<u8>& pkt); // 0x099D
    void OnCharacterSlotMoveReply(const std::vector<u8>& pkt); // 0x08D5
    void OnCharacterRenameReply(u16 opcode, const std::vector<u8>& pkt); // 0x028E, 0x0290
    void ClearCharacterRename();
    void OnRefuseChar(const std::vector<u8>& pkt);    // 0x006C
    void OnAcceptMakeChar(const std::vector<u8>& pkt); // 0x006D
    void OnRefuseMakeChar(const std::vector<u8>& pkt); // 0x006E
    void OnAcceptDeleteChar(const std::vector<u8>& pkt); // 0x006F
    void OnRefuseDeleteChar(const std::vector<u8>& pkt); // 0x0070
    void OnNotifyZonesvr(const std::vector<u8>& pkt); // 0x0071
    void OnZcAcceptEnter(const std::vector<u8>& pkt); // 0x0073
    void OnDisconnectMsg(const std::vector<u8>& pkt); // 0x0081
    void OnNotifyError(const std::vector<u8>& pkt); // 0x01F1

    // Zone server endpoint (populated from HC_NOTIFY_ZONESVR)
    char m_zoneAddr[64];
    int  m_zonePort;
};
