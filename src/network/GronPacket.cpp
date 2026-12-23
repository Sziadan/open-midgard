#include "GronPacket.h"

#include "MapSendProfile.h"

#include <array>
#include <mutex>

namespace ro::net {
namespace {

using PacketSizeTable = std::array<s16, 0x10000>;

PacketSizeTable g_packetSizePacketVer23{};
PacketSizeTable g_packetSizePacketVer22{};
PacketSizeTable g_packetSizePacketVer20100623{};
PacketSizeTable* g_buildPacketSizeTable = nullptr;
std::once_flag g_initOnce;

void SetPacketSize(u16 packetId, s16 size)
{
    if (g_buildPacketSizeTable) {
        (*g_buildPacketSizeTable)[packetId] = size;
    }
}

void FillPacketSizeTable(PacketSizeTable& packetSizeTable)
{
    g_buildPacketSizeTable = &packetSizeTable;
    packetSizeTable.fill(0);

    // Table aligned to the observed pre-Renewal receive family used by the active
    // server chain, starting from the packet_ver 23 reference set and keeping the
    // older actor-stream packet family that the live server still emits.
    SetPacketSize(0x0064, 55);              // CA_LOGIN  (client sends)
    SetPacketSize(0x0065, 17);              // CA_ENTER  (client sends)
    SetPacketSize(0x0066, 3);               // CZ_SELECT_CHAR (classic client)
    SetPacketSize(0x0067, 37);
    SetPacketSize(0x0069, kVariablePacketSize); // AC_ACCEPT_LOGIN (variable, has PacketLength)
    SetPacketSize(0x006A, 23);              // AC_REFUSE_LOGIN
    SetPacketSize(0x006B, kVariablePacketSize); // HC_ACCEPT_ENTER (variable char list)
    SetPacketSize(0x020D, kVariablePacketSize); // HC_BLOCK_CHARACTER (alternate roster profile)
    SetPacketSize(0x099D, kVariablePacketSize); // HC_ACK_CHARINFO_PER_PAGE (requested roster refresh)
    SetPacketSize(0x08CF, 10); // ZC_SPIRITS_ATTRIBUTE
    SetPacketSize(0x08D5, 8);               // HC_ACK_CHANGE_CHARACTER_SLOT
    SetPacketSize(0x028E, 4);               // HC_ACK_IS_VALID_CHARNAME
    SetPacketSize(0x0290, 4);               // HC_ACK_CHANGE_CHARNAME (legacy commit)
    SetPacketSize(0x006C, 3);               // HC_REFUSE_ENTER
    SetPacketSize(0x006D, 110);             // HC_ACCEPT_MAKECHAR
    SetPacketSize(0x006E, 3);               // HC_REFUSE_MAKECHAR
    SetPacketSize(0x006F, 2);               // HC_ACCEPT_DELETECHAR
    SetPacketSize(0x0070, 3);               // HC_REFUSE_DELETECHAR
    SetPacketSize(0x0828, 14);              // HC_DELETE_CHAR3_RESERVED
    SetPacketSize(0x082A, 10);              // HC_DELETE_CHAR3
    SetPacketSize(0x082C, 10);              // HC_DELETE_CHAR3_CANCEL
    SetPacketSize(0x0071, 28);
    SetPacketSize(0x0072, 25);
    SetPacketSize(0x0073, 11);
    SetPacketSize(0x0074, 3);               // ZC_REFUSE_ENTER
    SetPacketSize(0x0078, 55);
    SetPacketSize(0x0079, 53);
    SetPacketSize(0x007A, 58);
    SetPacketSize(0x007B, 60);
    SetPacketSize(0x007C, 42);
    SetPacketSize(0x01DB, 2);
    SetPacketSize(0x01DC, kVariablePacketSize);
    SetPacketSize(0x01DD, 47);
    SetPacketSize(0x01D8, 54);
    SetPacketSize(0x01D9, 53);
    SetPacketSize(0x01DA, 60);
    SetPacketSize(0x01F1, kVariablePacketSize);
    SetPacketSize(0x0204, 18);
    SetPacketSize(0x007E, 6);
    SetPacketSize(0x007F, 6);
    SetPacketSize(0x0080, 7);
    SetPacketSize(0x0085, 11);
    SetPacketSize(0x0081, 3);
    SetPacketSize(0x0086, 16);
    SetPacketSize(0x0087, 12);
    SetPacketSize(0x0088, 10);
    SetPacketSize(0x0089, 8);
    SetPacketSize(0x008A, 29);
    SetPacketSize(0x008D, kVariablePacketSize);
    SetPacketSize(0x008E, kVariablePacketSize);
    SetPacketSize(0x0091, 22);
    SetPacketSize(0x0092, 28);
    SetPacketSize(0x0097, kVariablePacketSize);
    SetPacketSize(0x0098, 3);
    SetPacketSize(0x0099, kVariablePacketSize);
    SetPacketSize(0x009A, kVariablePacketSize);
    SetPacketSize(0x009B, 26);
    SetPacketSize(0x009C, 9);
    SetPacketSize(0x009D, 17);
    SetPacketSize(0x009E, 17);
    SetPacketSize(0x0095, 30);
    SetPacketSize(0x00A0, 23);
    SetPacketSize(0x00A1, 6);
    SetPacketSize(0x00A3, kVariablePacketSize);
    SetPacketSize(0x00A4, kVariablePacketSize);
    SetPacketSize(0x00A7, 8);
    SetPacketSize(0x00A8, 7);
    SetPacketSize(0x00A9, 6);
    SetPacketSize(0x00AA, 7);
    SetPacketSize(0x00AC, 7);
    SetPacketSize(0x00AF, 6);
    SetPacketSize(0x00B0, 8);
    SetPacketSize(0x00B1, 8);
    SetPacketSize(0x00B2, 3);
    SetPacketSize(0x00B3, 3);
    SetPacketSize(0x00B4, kVariablePacketSize);
    SetPacketSize(0x00B5, 6);
    SetPacketSize(0x00B6, 6);
    SetPacketSize(0x00B7, kVariablePacketSize);
    SetPacketSize(0x00BA, 2);
    SetPacketSize(0x00BB, 5);
    SetPacketSize(0x00BC, 6);
    SetPacketSize(0x00BD, 44);
    SetPacketSize(0x00BE, 5);
    SetPacketSize(0x00BF, 3);
    SetPacketSize(0x00C0, 7);
    SetPacketSize(0x00C1, 2);
    SetPacketSize(0x00C2, 6);
    SetPacketSize(0x00C3, 8);
    SetPacketSize(0x00C4, 6);
    SetPacketSize(0x00C5, 7);
    SetPacketSize(0x00C6, kVariablePacketSize);
    SetPacketSize(0x00C7, kVariablePacketSize);
    SetPacketSize(0x00C8, kVariablePacketSize);
    SetPacketSize(0x00C9, kVariablePacketSize);
    SetPacketSize(0x00CA, 3);
    SetPacketSize(0x00CB, 3);
    SetPacketSize(0x00CD, 3);               // ZC_ACK_DISCONNECT_CHARACTER
    SetPacketSize(0x00CF, 27);
    SetPacketSize(0x00D0, 3);
    SetPacketSize(0x00D1, 4);
    SetPacketSize(0x00D2, 4);
    SetPacketSize(0x00D3, 2);
    SetPacketSize(0x00D4, kVariablePacketSize);
    SetPacketSize(0x00D6, 3);
    SetPacketSize(0x00D7, kVariablePacketSize);
    SetPacketSize(0x00D8, 6);
    SetPacketSize(0x00D9, 14);
    SetPacketSize(0x00DA, 3);
    SetPacketSize(0x00DB, kVariablePacketSize);
    SetPacketSize(0x00DC, 28);
    SetPacketSize(0x00DD, 29);
    SetPacketSize(0x00DE, kVariablePacketSize);
    SetPacketSize(0x00DF, kVariablePacketSize);
    SetPacketSize(0x00E0, 30);
    SetPacketSize(0x00E1, 30);
    SetPacketSize(0x00E2, 26);
    SetPacketSize(0x00E3, 2);
    SetPacketSize(0x00E4, 6);
    SetPacketSize(0x00E5, 26);
    SetPacketSize(0x00E6, 3);
    SetPacketSize(0x00E7, 3);
    SetPacketSize(0x00E8, 8);
    SetPacketSize(0x00E9, 19);
    SetPacketSize(0x00EA, 5);
    SetPacketSize(0x00EB, 2);
    SetPacketSize(0x00EC, 3);
    SetPacketSize(0x00EE, 2);
    SetPacketSize(0x00EF, 2);
    SetPacketSize(0x00F2, 6);
        SetPacketSize(0x00A5, kVariablePacketSize);
        SetPacketSize(0x00A6, kVariablePacketSize);
    SetPacketSize(0x00F3, kVariablePacketSize);
    SetPacketSize(0x00F4, 21);
    SetPacketSize(0x00F5, 8);
    SetPacketSize(0x00F6, 8);
    SetPacketSize(0x01E9, 81);
    SetPacketSize(0x00F7, 22);
    SetPacketSize(0x00F8, 2);
    SetPacketSize(0x00F9, 26);
    SetPacketSize(0x00FA, 3);
    SetPacketSize(0x00FB, kVariablePacketSize);
    SetPacketSize(0x00FC, 6);
    SetPacketSize(0x00FD, 27);
    SetPacketSize(0x00FE, 30);
    SetPacketSize(0x00FF, 10);
    SetPacketSize(0x02B0, 85);
    SetPacketSize(0x02B1, kVariablePacketSize);
    SetPacketSize(0x02B2, kVariablePacketSize);
    SetPacketSize(0x02B3, 107);
    SetPacketSize(0x02B4, 6);
    SetPacketSize(0x02B5, kVariablePacketSize);
    SetPacketSize(0x02B7, 7);
    SetPacketSize(0x02B8, 22);
    SetPacketSize(0x02C5, 30);
    SetPacketSize(0x02C6, 30);
    SetPacketSize(0x0101, 6);
    SetPacketSize(0x0102, 6);
    SetPacketSize(0x0103, 30);
    SetPacketSize(0x0104, 79);
    SetPacketSize(0x0105, 31);
    SetPacketSize(0x0106, 10);
    SetPacketSize(0x080E, 14);
    SetPacketSize(0x0107, 10);              // ZC_NOTIFY_POSITION_TO_GROUPM (party minimap dot)
    SetPacketSize(0x0109, kVariablePacketSize);
    SetPacketSize(0x010A, 4);
    SetPacketSize(0x010B, 6);
    SetPacketSize(0x010C, 6);
    SetPacketSize(0x010D, 2);
    SetPacketSize(0x010E, 11);
    SetPacketSize(0x010F, kVariablePacketSize);
    SetPacketSize(0x0110, 10);
    SetPacketSize(0x0111, 39);
    SetPacketSize(0x0113, 22);              // CZ useskilltopos (packet_ver >= 22; client send)
    SetPacketSize(0x0116, 10);              // dropitem / legacy useskilltopos size on older profiles
    SetPacketSize(0x0114, 31);
    SetPacketSize(0x0115, 35);
    SetPacketSize(0x0117, 18);
    SetPacketSize(0x011C, 68);             // ZC_WARPLIST (skill id + four 16-byte map names)
    SetPacketSize(0x011E, 3);              // ZC_ACK_REMEMBER_WARPPOINT
    SetPacketSize(0x0119, 13);
    SetPacketSize(0x011A, 15);
    SetPacketSize(0x011F, 16);
    SetPacketSize(0x0120, 6);
    SetPacketSize(0x0121, 14);             // ZC_UPDATE_CARTINFO
    for(u16 op:{0x0122,0x0123,0x01ef,0x0297,0x02d2,0x02e9,0x0133,0x0136})SetPacketSize(op,kVariablePacketSize);
    SetPacketSize(0x0124,21);SetPacketSize(0x01c5,22);SetPacketSize(0x0125,8);SetPacketSize(0x012c,3);
    SetPacketSize(0x012d,4);SetPacketSize(0x0135,7);SetPacketSize(0x0137,6);SetPacketSize(0x0138,3);
    SetPacketSize(0x01f4,32);SetPacketSize(0x01f5,9);SetPacketSize(0x00f0,3);SetPacketSize(0x00f1,2);
    SetPacketSize(0x01EB,10); // Guild member map position: AID.L, x.W, y.W.
    SetPacketSize(0x015E,6);SetPacketSize(0x015F,42);
    SetPacketSize(0x0176,106);SetPacketSize(0x017F,kVariablePacketSize);
    SetPacketSize(0x0181,3);SetPacketSize(0x0182,106);SetPacketSize(0x0184,10);SetPacketSize(0x0185,34);
    SetPacketSize(0x018B, 4); // ZC_ACK_REQ_DISCONNECT
    SetPacketSize(0x018C, 29);              // ZC_MONSTER_INFO
    SetPacketSize(0x016a,30);SetPacketSize(0x0169,3);SetPacketSize(0x0249,3);
    SetPacketSize(0x0240, kVariablePacketSize); // Legacy inbox snapshot
    SetPacketSize(0x0242, kVariablePacketSize); // Legacy mail detail
    SetPacketSize(0x0245, 3);                  // Legacy attachment claim result
    SetPacketSize(0x024A, 70);                 // Legacy new-mail notification
    SetPacketSize(0x0255, 5);                  // Legacy mail attachment staging result
    SetPacketSize(0x0257, 8);                  // Legacy delete mail result
    SetPacketSize(0x0260, 6);                  // Legacy inbox open / close
    SetPacketSize(0x0274, 8);                  // Legacy return / missing read result
    SetPacketSize(0x012B, 2);              // ZC_CLEAR_CART
    SetPacketSize(0x012F, kVariablePacketSize);
    SetPacketSize(0x0147, 39);              // ZC_AUTORUN_SKILL (e.g. Magnifier -> MC_IDENTIFY)
    SetPacketSize(0x014A, 6);               // ZC_ACK_GIVE_MANNER_POINT
    SetPacketSize(0x014B, 27);              // ZC_NOTIFY_MANNER_POINT_GIVEN
    SetPacketSize(0x0130, 6);
    SetPacketSize(0x0131, 86);
    SetPacketSize(0x0132, 6);
    SetPacketSize(0x0139, 16);
    SetPacketSize(0x013A, 4);
    SetPacketSize(0x013B, 4);
    SetPacketSize(0x013C, 4);
    SetPacketSize(0x013D, 6);
    SetPacketSize(0x013E, 24);
    SetPacketSize(0x013F, 26);
    SetPacketSize(0x0140, 22);
    SetPacketSize(0x0141, 14);
    SetPacketSize(0x0142, 6);
    SetPacketSize(0x0144, 23);             // ZC_COMPASS
    SetPacketSize(0x0189, 4);              // ZC_NOTIFY_MAPINFO
    SetPacketSize(0x0148, 8);
    SetPacketSize(0x014C, kVariablePacketSize);
    SetPacketSize(0x014E, 6);
    SetPacketSize(0x0150, 110);
    SetPacketSize(0x0154, kVariablePacketSize);
    SetPacketSize(0x0156, kVariablePacketSize);
    SetPacketSize(0x015A, 66);
    SetPacketSize(0x015C, 90);
    SetPacketSize(0x0160, kVariablePacketSize);
    SetPacketSize(0x0162, kVariablePacketSize);
    SetPacketSize(0x016D, 14);
    SetPacketSize(0x01F2, 20);             // ZC_UPDATE_CHARSTAT2 (guild member status)
    SetPacketSize(0x016F, 182);
    SetPacketSize(0x0152, kVariablePacketSize); // ZC_GUILD_EMBLEM_IMG
    SetPacketSize(0x016C, 43);             // ZC_UPDATE_GDID
    SetPacketSize(0x0163, kVariablePacketSize);
    SetPacketSize(0x0164, kVariablePacketSize);
    SetPacketSize(0x0165, 30);
    SetPacketSize(0x0166, kVariablePacketSize);
    SetPacketSize(0x0167, 3);
    SetPacketSize(0x0168, 14);
    SetPacketSize(0x0170, 14);
    SetPacketSize(0x0171, 30);
    SetPacketSize(0x0172, 10);
    SetPacketSize(0x0173, 3);
    SetPacketSize(0x0174, kVariablePacketSize);
    SetPacketSize(0x0175, 6);
    SetPacketSize(0x017B, kVariablePacketSize);
    SetPacketSize(0x017C, 6);
    SetPacketSize(0x017D, 7);
    SetPacketSize(0x0177, kVariablePacketSize);
    SetPacketSize(0x0178, 4);
    SetPacketSize(0x0179, 5);
    SetPacketSize(0x0188, 8);               // ZC_ACK_ITEMREFINING
    SetPacketSize(0x018D, kVariablePacketSize); // ZC_MAKABLEITEMLIST
    SetPacketSize(0x018E, 10);              // CZ_REQMAKINGITEM
    SetPacketSize(0x018F, 6);               // ZC_ACK_REQMAKINGITEM
    SetPacketSize(0x01FC, kVariablePacketSize); // ZC_REPAIRITEMLIST
    SetPacketSize(0x01FD, 15);              // CZ_REQ_ITEMREPAIR
    SetPacketSize(0x01FE, 5);               // ZC_ACK_ITEMREPAIR
    SetPacketSize(0x0221, kVariablePacketSize); // ZC_NOTIFY_WEAPONITEMLIST
    SetPacketSize(0x0222, 6);               // CZ_REQ_WEAPONREFINE
    SetPacketSize(0x0210, 22);              // ZC_ACK_PVPPOINT
    for (const u16 opcode : {0x0219, 0x021A, 0x0226, 0x0238}) SetPacketSize(opcode, 282);
    for (const u16 opcode : {0x021B, 0x021C, 0x0224, 0x0236}) SetPacketSize(opcode, 10);
    SetPacketSize(0x0223, 8);               // ZC_ACK_WEAPONREFINE
    SetPacketSize(0x0250, 3);               // ZC_AUCTION_RESULT
    SetPacketSize(0x0252, kVariablePacketSize); // ZC_AUCTION_ITEM_REQ_SEARCH
    SetPacketSize(0x0256, 5);               // ZC_ACK_AUCTION_ADD_ITEM
    SetPacketSize(0x025D, 4);               // Selected server emits close ACK under the request opcode.
    SetPacketSize(0x025F, 6);               // ZC_AUCTION_WINDOWS
    SetPacketSize(0x0287, kVariablePacketSize); // ZC_PC_CASH_POINT_ITEMLIST
    SetPacketSize(0x0289, 12);              // ZC_PC_CASH_POINT_UPDATE
    SetPacketSize(0x025A, kVariablePacketSize); // ZC_MAKINGITEM_LIST
    SetPacketSize(0x025B, 6);               // CZ_REQ_MAKINGITEM
    SetPacketSize(0x0193, 2);
    SetPacketSize(0x0194, 30);
    SetPacketSize(0x0298, 8);               // selected rental: item ID + seconds
    SetPacketSize(0x0299, 6);               // selected rental: index + item ID
    SetPacketSize(0x0195, 102);
    SetPacketSize(0x0196, 9);
    SetPacketSize(0x0191, 86);              // ZC_TALKBOX_CHATCONTENTS
        SetPacketSize(0x0199, 4);               // ZC_NOTIFY_MAPPROPERTY
    SetPacketSize(0x0192, 24);
    SetPacketSize(0x019B, 10);
    SetPacketSize(0x019A, 14);              // ZC_NOTIFY_RANKING
    SetPacketSize(0x019E, 2);               // ZC_START_CAPTURE
    SetPacketSize(0x01A0, 3);               // ZC_TRYCAPTURE_MONSTER
    SetPacketSize(0x01A2, 35);              // ZC_PROPERTY_PET (20080910; no guarded job word)
    SetPacketSize(0x01A3, 5);
    SetPacketSize(0x01A4, 11);
    SetPacketSize(0x01A5, 26);
    SetPacketSize(0x01A6, kVariablePacketSize);
    SetPacketSize(0x01A7, 4);
    SetPacketSize(0x01A8, 4);
    SetPacketSize(0x01A9, 6);
    SetPacketSize(0x01AA, 10);
    SetPacketSize(0x01AB, 12);
    SetPacketSize(0x01AC, 6);
    SetPacketSize(0x01AD, kVariablePacketSize);
    SetPacketSize(0x01AE, 4);
    SetPacketSize(0x01CD, 30);              // ZC_AUTOSPELLLIST: seven fixed 32-bit skill IDs
    SetPacketSize(0x01CE, 6);               // CZ_SELECTAUTOSPELL: 32-bit skill ID
    SetPacketSize(0x01AF, 4);
    SetPacketSize(0x01B0, 11);
    SetPacketSize(0x01B1, 7);
    SetPacketSize(0x01B2, kVariablePacketSize);
    SetPacketSize(0x01B3, 67);
    SetPacketSize(0x01B4, 12);
    SetPacketSize(0x01B5, 18);
    SetPacketSize(0x01B6, 114);
    SetPacketSize(0x01B7, 6);
    SetPacketSize(0x01B8, 3);
    SetPacketSize(0x01B9, 6);
    SetPacketSize(0x01BA, 26);
    SetPacketSize(0x01C3, kVariablePacketSize);
    SetPacketSize(0x01C4, 22);
    SetPacketSize(0x01C8, 13);
    SetPacketSize(0x01C9, 97);
    SetPacketSize(0x01CF, 28);
    SetPacketSize(0x01D3, 35);             // ZC_SOUND, clif.c:7976 / packet_db.txt:383
    SetPacketSize(0x01D2, 10);             // ZC_COMBODELAY, clif.c:6813
    SetPacketSize(0x01D1, 14);             // ZC_BLADESTOP, clif.c:6831
    SetPacketSize(0x01D0, 8);
    SetPacketSize(0x01D6, 4);
    SetPacketSize(0x01D4, 6);
    SetPacketSize(0x01D7, 11);
    SetPacketSize(0x01DE, 33);
    SetPacketSize(0x01E0, 30);             // ZC_ACK_ACCOUNTNAME
    SetPacketSize(0x01E1, 8);
    SetPacketSize(0x01EE, kVariablePacketSize);
    SetPacketSize(0x01E6, 26);              // ZC_COUPLENAME
    SetPacketSize(0x01EA, 6);               // ZC_CONGRATULATION
    SetPacketSize(0x01EF, kVariablePacketSize);
    SetPacketSize(0x01F0, kVariablePacketSize);
    SetPacketSize(0x01F3, 10);
    SetPacketSize(0x01F6, 34);              // ZC_REQ_BABY
    SetPacketSize(0x01F8, 2);
    SetPacketSize(0x01FF, 10);              // ZC_HIGHJUMP (clif_slide)
    SetPacketSize(0x0201, kVariablePacketSize);
    SetPacketSize(0x0205, 26);              // ZC_DIVORCE
    SetPacketSize(0x0206, 11);
    SetPacketSize(0x0207, 34);
    SetPacketSize(0x0209, 36);
    SetPacketSize(0x020A, 10);
    SetPacketSize(0x0214, 42);
    SetPacketSize(0x0215, 6);               // ZC_SKILLMSG
    SetPacketSize(0x0216, 6);               // Adoption result
    SetPacketSize(0x020E, 32);              // ZC_STARSKILL, effective 20080910 size
    SetPacketSize(0x0253, 3);               // ZC_STARPLACE
    SetPacketSize(0x0220, 10);
    SetPacketSize(0x0229, 15);
    SetPacketSize(0x022A, 58);
    SetPacketSize(0x022B, 57);
    SetPacketSize(0x022C, 65);
    SetPacketSize(0x022E, 71);               // Selected homunculus property snapshot
    SetPacketSize(0x022F, 5);                // Homunculus feeding result
    SetPacketSize(0x0230, 12);               // Homunculus status and owner GID
    SetPacketSize(0x0235, kVariablePacketSize);
    SetPacketSize(0x0239, 11);
    SetPacketSize(0x023A, 4);                 // Storage password request from server registry
    SetPacketSize(0x023C, 6);                 // Storage password result from server registry
    SetPacketSize(0x0283, 6);
    SetPacketSize(0x0284, 14);              // ZC_NOTIFY_EFFECT3
    SetPacketSize(0x028A, 18);              // ZC_NPC_SHOWEFST_UPDATE
    SetPacketSize(0x02EA, kVariablePacketSize);
    SetPacketSize(0x02EB, 13);
    SetPacketSize(0x02EC, 67);
    SetPacketSize(0x02ED, 59);
    SetPacketSize(0x02EE, 60);
    SetPacketSize(0x02EF, 8);
    SetPacketSize(0x02DD, 32);
    SetPacketSize(0x02DE, 6);
    SetPacketSize(0x02DF, 36);
    SetPacketSize(0x02E0, 34);
    SetPacketSize(0x02D0, kVariablePacketSize);
    SetPacketSize(0x02D1, kVariablePacketSize);
    SetPacketSize(0x02D2, kVariablePacketSize);
    SetPacketSize(0x02D3, 4);
    SetPacketSize(0x02D4, 29);
    SetPacketSize(0x02D5, 2);
    SetPacketSize(0x0291, 4);                // ZC_MSG localized system notice
    SetPacketSize(0x07E2, 8);               // ZC_MSG_VALUE
    SetPacketSize(0x0293, 70);               // ZC_BOSS_INFO
    SetPacketSize(0x0294, 10);               // ZC_READ_BOOK
    SetPacketSize(0x029B, 80);               // Selected mercenary initialization
    SetPacketSize(0x029D, kVariablePacketSize);
    SetPacketSize(0x029E, 11);
    SetPacketSize(0x02A2, 8);                // Mercenary parameter update
    SetPacketSize(0x07F7, kVariablePacketSize);
    SetPacketSize(0x07F8, kVariablePacketSize);
    SetPacketSize(0x07F9, kVariablePacketSize);
    SetPacketSize(0x0856, kVariablePacketSize);
    SetPacketSize(0x0857, kVariablePacketSize);
    SetPacketSize(0x0858, kVariablePacketSize);
    SetPacketSize(0x0814, 86);
    SetPacketSize(0x0803, 4);
    SetPacketSize(0x0816, 6);
    SetPacketSize(0x02C1, kVariablePacketSize); // ZC_NPC_CHAT (colored system/NPC message)
    SetPacketSize(0x02C2, kVariablePacketSize); // ZC_FORMATSTRING_MSG
    SetPacketSize(0x02C9, 3);
    SetPacketSize(0x02CB, 65);
    SetPacketSize(0x02CC, 4);
    SetPacketSize(0x02CD, 71);
    SetPacketSize(0x02CE, 10);
    SetPacketSize(0x02D7, kVariablePacketSize);
    SetPacketSize(0x02D9, 10);              // ZC_CONFIG
    SetPacketSize(0x02DA, 3);
    SetPacketSize(0x02B9, 191);
    SetPacketSize(0x02BA, 11);
    SetPacketSize(0x02BB, 8);                // damaged equipment: location + account ID
    SetPacketSize(0x06B3, 14);
    SetPacketSize(0x06B4, 14);
    SetPacketSize(0x0477, 8);
    SetPacketSize(0x0569, 8);
    SetPacketSize(0x02E1, 33);
    SetPacketSize(0x02E7, kVariablePacketSize);
    SetPacketSize(0x02E9, kVariablePacketSize);
    SetPacketSize(0x02E8, kVariablePacketSize);
    SetPacketSize(0x02F0, 10);             // ZC_PROGRESS
    SetPacketSize(0x02F2, 2);              // ZC_PROGRESS_CANCEL
    SetPacketSize(0x0459, 8);
    SetPacketSize(0x045A, 10);
    SetPacketSize(0x045B, kVariablePacketSize);
    SetPacketSize(0x045C, kVariablePacketSize);
    SetPacketSize(0x0463, kVariablePacketSize);
    SetPacketSize(0x045A, 10);
    SetPacketSize(0x045B, kVariablePacketSize);
    SetPacketSize(0x045C, kVariablePacketSize);
    SetPacketSize(0x0461, kVariablePacketSize);
    SetPacketSize(0x0465, 10);
    SetPacketSize(0x0466, 10);
    SetPacketSize(0x0467, 12);
    SetPacketSize(0x0468, 12);
    SetPacketSize(0x0469, 10);
    SetPacketSize(0x046F, 12);
    SetPacketSize(0x0470, 12);
    SetPacketSize(0x0471, 10);
    SetPacketSize(0x0477, 8);
    SetPacketSize(0x043F, 25);
    SetPacketSize(0x05EA, 10);
    SetPacketSize(0x06B3, 14);
    SetPacketSize(0x06B4, 14);
    SetPacketSize(0x0517, 4);
    SetPacketSize(0x0518, 4);
    SetPacketSize(0x0519, 6);
    SetPacketSize(0x06C8, 6);
    SetPacketSize(0x06C9, 7);
    SetPacketSize(0x06CA, 8);
    SetPacketSize(0x06CE, 10);
    SetPacketSize(0x07FA, 8);
    SetPacketSize(0x07FD, kVariablePacketSize); // Special item obtain announcement
    SetPacketSize(0x08B3, kVariablePacketSize); // ZC_SHOWSCRIPT
    SetPacketSize(0x08D6, 6); // ZC_CLEAR_DIALOG
    SetPacketSize(0x02DC, kVariablePacketSize);

    g_buildPacketSizeTable = nullptr;
}

const PacketSizeTable& GetActivePacketSizeTable()
{
    switch (GetActivePacketProfile().id) {
    case PacketVersionId::PacketVer22:
        return g_packetSizePacketVer22;
    case PacketVersionId::PacketVer20100623:
        return g_packetSizePacketVer20100623;
    case PacketVersionId::PacketVer23:
    default:
        return g_packetSizePacketVer23;
    }
}

} // namespace

void InitializePacketSize()
{
    std::call_once(g_initOnce, []() {
        FillPacketSizeTable(g_packetSizePacketVer23);
        FillPacketSizeTable(g_packetSizePacketVer22);
        // Selected rAthena sends this fixed snapshot for a persisted elemental.
        g_packetSizePacketVer23[0x081D] = 22;
        g_packetSizePacketVer20100623 = g_packetSizePacketVer23;
        // The June 23 client receives 38 seven-byte shortcut entries.
        g_packetSizePacketVer20100623[0x07D9] = 2 + 38 * 7;
        // The 20080910 contract selects profile 23. Keep profile 22's prior
        // framing until its independent historical layout is verified.
        g_packetSizePacketVer22[0x01A2] = 37;
    });
}

s16 GetPacketSize(u16 packetId)
{
    InitializePacketSize();
    return GetActivePacketSizeTable()[packetId];
}

bool IsVariableLengthPacket(u16 packetId)
{
    return GetPacketSize(packetId) == kVariablePacketSize;
}

} // namespace ro::net
