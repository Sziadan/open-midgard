#include "qtui/QtDesktopDialogs.h"
#include <array>
#include "QtProjectionMap.h"
#include <chrono>
#include <tuple>
#include <unordered_map>
#include <functional>
#include <type_traits>
#include "ui/StatusLayout.h"
#include "ui/UIChatRoomWnd.h"
#include "ui/UIChatRoomSettingsWnd.h"
#include "ui/UIWhisperWnd.h"
#include "ui/UIAutoMessageWnd.h"
#include "ui/UIFriendOptionWnd.h"
#include "ui/UICommandListWnd.h"
#include "ui/UIPetInfoWnd.h"
#include "ui/UICompanionStatusWnd.h"
#include "ui/UIInstanceWnd.h"
#include "ui/UIQuestWnd.h"
#include <ctime>
#include "ui/UICompanionSkillListWnd.h"
#include "ui/UIPetEggListWnd.h"
#include "ui/UIPetTamingDeceiveWnd.h"
#include "ui/ChatScrollBarUi.h"
#include "ui/UITipOfTheDayWnd.h"
#include "ui/UITransBalloonText.h"
#include "ui/ChatScrollBarUi.h"
#include "QtUiStateAdapter.h"
#include "render3d/GraphicsSettings.h"

#include "QtUiState.h"
#include "QtCommerce.h"
#include "GuildEmblemUpload.h"
#include "GuildEmblemPicker.h"

#include "QtUiStatusIconCatalog.h"
#include "skill/SkillInfoz.h"
#include "world/StatusStateIconMap.h"

#include "network/Connection.h"
#include "DebugLog.h"
#include "network/MapSendProfile.h"
#include "network/Packet.h"
#include "core/ClientInfoLocale.h"
#include "gamemode/GameMode.h"
#include "gamemode/Mode.h"
#include "gamemode/PacketPadding.h"
#include "gamemode/View.h"
#include "main/WinMain.h"
#include "render3d/RenderBackend.h"
#include "render3d/RenderDevice.h"
#include "session/Session.h"
#include "session/MapActorId.h"
#include "skill/Skill.h"
#include "ui/UiScale.h"
#include "ui/UILoginWnd.h"
#include "ui/UILoadingWnd.h"
#include "ui/UIMakeCharWnd.h"
#include "ui/UIChooseWnd.h"
#include "ui/UIJoinPartyAcceptWnd.h"
#include "ui/UIChooseSellBuyWnd.h"
#include "ui/UIBasicInfoWnd.h"
#include "ui/UIEquipWnd.h"
#include "ui/UIItemCollectionWnd.h"
#include "ui/UIItemCompositionWnd.h"
#include "ui/UIItemIdentifyWnd.h"
#include "ui/UISkillSelectWnd.h"
#include "ui/UIItemInfoWnd.h"
#include "ui/UINotifyItemObtainWnd.h"
#include "ui/UIItemWnd.h"
#include "ui/UIMessengerGroupWnd.h"
#include "ui/UIPartyOptionWnd.h"
#include "ui/UIStorageWnd.h"
#include "ui/UIItemPurchaseWnd.h"
#include "ui/UIItemSellWnd.h"
#include "ui/UIItemShopWnd.h"
#include "ui/UISelectCartWnd.h"
#include "ui/UIMinimapWnd.h"
#include "ui/UINewChatWnd.h"
#include "ui/UISourceCombo.h"
#include "ui/UINpcMenuWnd.h"
#include "ui/UIStylist.h"
#include "ui/UIRefine.h"
#include "ui/UIPlayerContextMenuWnd.h"
#include "ui/UiMetrics.h"
#include "ui/UINpcInputWnd.h"
#include "ui/UIAuctionWnd.h"
#include "ui/UIGroundSkillTextWnd.h"
#include "ui/UIProhibitionHistoryWnd.h"
#include "core/SourceTextCodec.h"
#include "ui/UINotifyLevelUpWnd.h"
#include "ui/UIOptionWnd.h"
#include "ui/UIRechargeGage.h"
#include "ui/UISelectCharWnd.h"
#include "ui/UISelectServerWnd.h"
#include "ui/UISayDialogWnd.h"
#include "ui/UISkillDescribeWnd.h"
#include "ui/UISkillListWnd.h"
#include "ui/UIShortCutWnd.h"
#include "ui/UIStatusWnd.h"
#include "ui/UIShopCommon.h"
#include "ui/UIWaitWnd.h"
#include "ui/UIWindowMgr.h"
#include "ui/UIGuildWnd.h"
#include "world/GameActor.h"
#include "world/World.h"

#include <QChar>
#include <QColor>
#include <QFont>
#include <QFontMetrics>
#include <QImage>
#include "QtUiArtwork.h"
#include <QStringList>
#include <QVariantMap>
#include <QFile>
#include <QImageReader>
#include <QCoreApplication>
#ifdef _WIN32
#include <commdlg.h>
#endif

#include <QDir>
#include <cstdio>
#include <algorithm>
#include <cstring>
#include <string>
#include <vector>

bool ro::guild::SendEmblemUpload(CGameMode& mode, const QImage& image, QString& error)
{
    const auto& guild = g_session.m_localGuild;
    if (!guild.guildId || !guild.isMaster) {
        error = QStringLiteral("Only the guild master can upload an emblem.");
        return false;
    }
    const auto packet = EmblemUploadPacket(image, error);
    if (packet.isEmpty()) return false;
    if (!CRagConnection::instance()->SendPacket(packet.constData(), static_cast<int>(packet.size()))) {
        error = QStringLiteral("Unable to upload guild emblem. Please check your connection.");
        return false;
    }
    mode.m_pendingEmblemGuild = guild.guildId;
    mode.m_pendingEmblemVersion = guild.emblemVersion;
    mode.m_pendingEmblemTick = GetTickCount();
    mode.m_pendingEmblemData.assign(packet.begin() + 4, packet.end());
    DbgLog("[GuildEmblem] request guild=%u bytes=%d version=%u\n",
        guild.guildId, static_cast<int>(packet.size()), guild.emblemVersion);
    return true;
}

extern char g_baseDir3[MAX_PATH];

// Keep one snapshot per visible list, never a history of chat messages or items.
// Compare the values used by QML, including hover and geometry, before converting.
template<class T>
struct ConvertedRows {
    std::vector<T> previous;
    QVariantList values;

    template<class Equal, class Convert>
    const QVariantList& get(const std::vector<T>& rows, Equal equal, Convert convert) {
        return getRange(rows.begin(), rows.end(), equal, convert);
    }

    template<class Iterator, class Equal, class Convert>
    const QVariantList& getRange(Iterator first, Iterator last, Equal equal, Convert convert) {
        if (std::equal(first, last, previous.begin(), previous.end(), equal))
            return values;
        QVariantList result;
        result.reserve(static_cast<qsizetype>(last - first));
        for (auto it = first; it != last; ++it) result.push_back(convert(*it));
        previous.assign(first, last);
        values = std::move(result);
        return values;
    }
};

template<class Button>
struct ButtonRows : ConvertedRows<Button> {
    std::vector<Button> scratch;
};

// Source windows are also raised by direct list splices. Compare the
// actual order once per sync, including the identities of the popup owners.
class WindowLayers {
    const UIWindow* chat = nullptr;
    std::vector<const UIWindow*> order;
    std::unordered_map<const UIWindow*, int> ranks;
    int chatIndex = 0;

public:
    void refresh() {
        const auto& children = g_windowMgr.m_children;
        if (chat == g_windowMgr.m_chatWnd && order.size() == children.size()
            && std::equal(order.begin(), order.end(), children.begin())) return;

        chat = g_windowMgr.m_chatWnd;
        order.assign(children.begin(), children.end());
        ranks.clear();
        chatIndex = 0;
        int index = 0;
        for (auto* child : order) {
            if (child == chat) chatIndex = index;
            ranks.emplace(child, index++);
        }
    }

    double relative(const UIWindow* window) const {
        const auto it = ranks.find(window);
        return it == ranks.end() ? 0.0 : (it->second - chatIndex) * 0.0001;
    }
};

struct QtUiRowCache {
    std::unordered_map<u32, u32> reportedTalkboxDeadlines;
    bool loadingCommercePrepared = false;
    size_t loadingInventoryCount = 0;
    bool loadingChatPrepared = false;
    WindowLayers layers;
    QtProjectionMap windowLayers;
    struct Shortcut {
        unsigned id = 0;
        int count = 0;
        bool skill = false;
        bool hovered = false;
        QString label;
    };
    Shortcut shortcut[kShortcutSlotCount];
    QVariantList shortcutValues;
    std::vector<std::string> previewText;
    QString preview;
    std::array<QString, 6> debugInputs;
    struct ChatControl {
        int id;
        std::string label;
        bool selected;
        RECT rect;
        bool operator==(const ChatControl& other) const {
            return id == other.id && label == other.label && selected == other.selected
                && rect.left == other.rect.left && rect.top == other.rect.top
                && rect.right == other.rect.right && rect.bottom == other.rect.bottom;
        }
    };
    ConvertedRows<ChatControl> tabs, filters;
    ConvertedRows<SubChatRow> detachedRows[2];
    struct DetachedHistory {
        QtProjectionMap fields;
        std::array<RECT, 6> rects{};
        std::array<QVariantMap, 6> geometry;
    } histories[2];
    QtProjectionMap miniChat;
    struct Balloon {
        QtProjectionMap fields;
        ConvertedRows<std::string> lines;
        unsigned rgb = 0xffffffffu;
        QString color;
    } help, broadcast;
    SourceComboDisplay chatCombo;
    QVariantMap chatComboData;
    QtProjectionMap chatUi, scroll, messengerUi, equipmentUi, inventoryUi;
    struct InputText {
        std::string bytes;
        QString text;
        const QString& get(const std::string& value) {
            if (bytes != value) {
                bytes = value;
                text = QString::fromStdString(bytes);
            }
            return text;
        }
    } whisperTarget, chatInput, historyLabels[2], miniLabels[2];
    struct ChatGeometry {
        std::array<RECT, 13> rects{};
        std::string whisperUri, destinationUri;
        int whisperState = 0, destinationState = 0;
        QVariantMap values;
    } chatGeometry;
    std::vector<ChatControl> controls;
    ConvertedRows<UIRoMapWnd::DisplayMarker> markers;
    UIRoMapWnd::DisplayData minimap;
    QVariantMap minimapValues;
    struct Icon {
        int type = -1, skill = 0, x = 0, y = 0, size = 0;
        bool timed = false, hovered = false;
        u32 remaining = 0;
        QString label;
        QVariantMap values;
    };
    std::vector<Icon> icons;
    int hoveredIcon = -1;
    struct LabelText {
        std::string name, party, guild, title;
        QString text;
    } hoverText, lockText;
    struct Nameplate {
        QString label, background, foreground, emblem;
        QFont font;
        int x = 0, y = 0;
        QVariantMap values;
    } hoverName, lockName;
    CWorld::AttackTargetAnchor lockAnchor;
    std::vector<int> statusTypes;
    std::vector<size_t> statusOrder;
    ConvertedRows<UIOptionWnd::DisplayKeybinding> keybindings;
    ConvertedRows<UIOptionWnd::DisplayGraphicsRow> graphics;
    ButtonRows<UIItemWnd::QtButtonDisplay> inventoryButtons, inventoryTabs;
    ButtonRows<UIStorageWnd::QtButtonDisplay> storageButtons, storageTabs;
    ButtonRows<UIEquipWnd::QtButtonDisplay> equipButtons;
    UIBasicInfoWnd::DisplayData basicInfo;
    ButtonRows<UIBasicInfoWnd::QtButtonDisplay> basicButtons, basicMenu;
    ButtonRows<UIStatusWnd::QtButtonDisplay> statusButtons;
    struct Stat {
        int index, base, bonus, cost;
        bool hasButton;
        UIStatusWnd::QtButtonDisplay button;
    };
    ConvertedRows<Stat> stats;
    std::vector<Stat> statRows;
    ButtonRows<UIMessengerGroupWnd::QtButtonDisplay> messengerButtons, messengerTabs;
    ConvertedRows<UIMessengerGroupWnd::QtButtonDisplay> messengerActions;
    ConvertedRows<UIMessengerGroupWnd::DisplayRow> messengerRows;
    struct GuildMember {
        ro::guild::Member member;
        QString job;
        std::string rank;
        bool pending;
    };
    std::vector<GuildMember> members;
    QVariantList memberValues;
    QtProjectionMap guildUi, friendOptions;
    struct GuildSkillRow {
        int id, level;
        bool upgrade;
        std::string name;
    };
    std::vector<GuildSkillRow> guildSkillRows;
    ConvertedRows<GuildSkillRow> guildSkills;
    ConvertedRows<ro::guild::Relation> relations;
    unsigned relationGuild = 0;
    ConvertedRows<ro::guild::Ban> bans;
    ConvertedRows<ro::guild::Position> positions;
    std::vector<ro::guild::Position> positionRows;
    std::string dialogText;
    QString dialogHtml;
    ConvertedRows<ChatLine> chat;
    ConvertedRows<UIItemWnd::DisplaySlot> inventory;
    ConvertedRows<UIStorageWnd::DisplaySlot> storage;
    ConvertedRows<UIEquipWnd::DisplaySlot> equipment;
    int equipX = 0, equipY = 0;
};

namespace {

template<class Map>
void AddPreviewSettings(Map& data)
{
    const auto& graphics = GetCachedGraphicsSettings();
    data.insert(QStringLiteral("spriteQuality"), graphics.textureUpscaleFactor * 10
        + static_cast<int>(graphics.textureUpscaleAlgorithm));
}

void PostGuildEmblemNotice(const char* text, u32 color)
{
    g_windowMgr.PushSourceChatEvent(text, color, 6, ro::chat::NoticeRoute::Normal, ro::chat::NoticeType::Guild);
}

void UploadSelectedGuildEmblem(const QString& path, u32 guildId, u32 characterId)
{
    if (path.isEmpty()) return;
    if (g_session.m_gid!=characterId || !g_session.m_localGuild.isMaster || g_session.m_localGuild.guildId!=guildId) return;
    auto* mode=g_modeMgr.GetCurrentGameMode();
    if (!mode || !CRagConnection::instance()->IsOpen()) {
        PostGuildEmblemNotice("Guild emblem was not uploaded: connection lost. Please reconnect and try again.", 0x00FF4040u);
        return;
    }
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly) || file.size() > 1024 * 1024) {
        PostGuildEmblemNotice("Unable to read emblem. Choose a BMP or PNG smaller than 1 MB.", 0x00FF4040u);
        return;
    }
    QImageReader reader(&file);
    const auto format = reader.format().toLower();
    if ((format != "bmp" && format != "png") || reader.size() != QSize(24, 24)) {
        PostGuildEmblemNotice("Choose a 24 x 24 pixel BMP or PNG guild emblem.", 0x00FF4040u);
        return;
    }
    QString error;
    const QImage image = reader.read();
    if (g_session.m_gid != characterId || g_session.m_localGuild.guildId != guildId) return;
    if (!ro::guild::SendEmblemUpload(*mode, image, error)) {
        PostGuildEmblemNotice(error.toUtf8().constData(), 0x00FF4040u);
        return;
    }
    PostGuildEmblemNotice("Guild emblem request sent; waiting for server confirmation.", 0x0080C0FFu);
}

void RequestGuildEmblemList(UIGuildWnd& window, int x, int y)
{
    const auto& guild = g_session.m_localGuild;
    if (!window.m_show || window.tab != 0 || !guild.guildId || !guild.isMaster) return;
    const QDir root(g_baseDir3[0] ? QString::fromLocal8Bit(g_baseDir3) : QDir::currentPath());
    const QDir directory(root.filePath(QStringLiteral("emblem")));
    const auto files = directory.entryInfoList(QDir::Files | QDir::Readable | QDir::NoSymLinks,
        QDir::Name | QDir::IgnoreCase);
    QStringList paths;
    std::vector<std::string> labels;
    for (const auto& file : files) {
        const auto extension = file.suffix().toLower();
        if (extension != "bmp" && extension != "png") continue;
        paths.push_back(file.absoluteFilePath());
        labels.push_back(file.fileName().toUtf8().toStdString());
    }
    if (labels.empty()) {
        PostGuildEmblemNotice("No guild emblem images found in the emblem folder.", 0x0080C0FFu);
        return;
    }
    window.OpenEmblemChooser(x, y, std::move(labels),
        [paths = std::move(paths), guildId = guild.guildId, characterId = g_session.m_gid](int row) {
            UploadSelectedGuildEmblem(paths.at(row), guildId, characterId);
        });
}

void RequestGuildEmblemUpload()
{
    const auto guildId = g_session.m_localGuild.guildId;
    const auto characterId = g_session.m_gid;
    if (!guildId || !g_session.m_localGuild.isMaster) return;
#ifdef _WIN32
    // The main loop owns socket pumping and heartbeats. A synchronous file
    // dialog here suspends both for as long as the user browses their files.
    const auto pick = [] {
        const HRESULT initialized=CoInitializeEx(nullptr,COINIT_APARTMENTTHREADED | COINIT_DISABLE_OLE1DDE);
        wchar_t path[32768]{};
        OPENFILENAMEW dialog{};
        dialog.lStructSize = sizeof(dialog);
        // No cross-thread owner: disabling the game window would also interrupt
        // native input while the independent picker is open.
        dialog.hwndOwner = nullptr;
        dialog.lpstrFilter = L"Guild emblems (24 x 24 BMP or PNG)\0*.bmp;*.png\0\0";
        dialog.lpstrFile = path;
        dialog.nMaxFile = static_cast<DWORD>(std::size(path));
        dialog.lpstrTitle = L"Choose guild emblem (24 x 24 pixels)";
        dialog.Flags = OFN_FILEMUSTEXIST | OFN_PATHMUSTEXIST | OFN_NOCHANGEDIR | OFN_EXPLORER;
        const bool selected=GetOpenFileNameW(&dialog)!=FALSE;
        const bool failed=!selected && CommDlgExtendedError()!=0;
        if(SUCCEEDED(initialized))CoUninitialize();
        return ro::guild::EmblemSelection{selected?QString::fromWCharArray(path):QString(),failed};
    };
    const bool started=ro::guild::PickEmblemAsync(QCoreApplication::instance(), pick, [guildId,characterId](const ro::guild::EmblemSelection& selection) {
        if (selection.failed) {
            PostGuildEmblemNotice("Unable to open the guild emblem picker.", 0x00FF4040u);
            return;
        }
        UploadSelectedGuildEmblem(selection.path, guildId, characterId);
    });
#else
    QDir directory(g_baseDir3[0] ? QString::fromLocal8Bit(g_baseDir3) : QDir::currentPath());
    directory.cd(QStringLiteral("emblem"));
    const bool started = ro::desktop::BrowseEmblem(directory.absolutePath().toStdString(),
        [guildId, characterId](std::string path) {
            UploadSelectedGuildEmblem(QString::fromStdString(path), guildId, characterId);
        });
#endif
    if (!started) PostGuildEmblemNotice("The guild emblem picker is already open or unavailable.", 0x0080C0FFu);
}

constexpr DWORD kHoverNameRequestCooldownMs = 1000;
constexpr int kQtActorLabelVerticalOffset = 10;
constexpr int kQtSpeechBubbleMaxTextWidth = 200;
constexpr int kQtStatusIconSize = 56;
constexpr int kQtStatusIconSpacing = 6;
constexpr int kQtStatusGroupTop = 238;
constexpr int kQtStatusGroupMargin = 20;

bool IsGameplayUiSuppressed(const QtUiState* state)
{
    return state && state->loadingVisible();
}

QString BuildWallpaperRevisionText()
{
    if (!g_windowMgr.m_loadedWallpaperPath.empty()) {
        return QString::fromLocal8Bit(g_windowMgr.m_loadedWallpaperPath.c_str());
    }
    return QStringLiteral("none");
}

template <typename TWindow>
bool IsGameplayWindowVisible(const QtUiState* state, const TWindow* window)
{
    return window && window->m_show != 0 && !IsGameplayUiSuppressed(state);
}

void ClearGameplayUiState(QtUiState* state, bool keepHiddenCommerce)
{
    if (!state) {
        return;
    }

    state->setNpcMenuVisible(false);
    state->setNpcMenuGeometry(0, 0, 0, 0);
    state->setNpcMenuSelection(-1);
    state->setNpcMenuHoverIndex(-1);
    state->setNpcMenuButtons(false, false);
    state->setNpcMenuOptions(QVariantList{});
    state->setNpcMenuButtonsData(QVariantList{});

    state->setSayDialogVisible(false);
    state->setSayDialogGeometry(0, 0, 0, 0);
    state->setSayDialogText(QString());
    state->setSayDialogAction(false, QString(), false, false);
    state->setSayDialogActionButton(QVariantMap{});
    state->setSayDialogScroll({});
    state->setSayDialogAboveChat(false);

    state->setAuctionData({});
    state->setProhibitionData({});
    state->setGroundPrompts({});
    state->setNpcInputVisible(false);
    state->setNpcInputGeometry(0, 0, 0, 0);
    state->setNpcInputText(QString(), QString());
    state->setNpcInputButtons(false, false);
    state->setNpcInputButtonsData(QVariantList{});

    state->setChooseMenuVisible(false);
    state->setChooseMenuGeometry(0, 0, 0, 0);
    state->setChooseMenuSelectedIndex(-1);
    state->setChooseMenuPressedIndex(-1);
    state->setChooseMenuOptions(QVariantList{});

    state->setItemShopVisible(false);
    state->setItemShopGeometry(0, 0, 0, 0);
    state->setItemShopTitle(QString());
    state->setItemShopData(QVariantMap{});
    state->setItemShopRows(QVariantList{});

    state->setItemPurchaseVisible(false);
    state->setItemPurchaseGeometry(0, 0, 0, 0);
    state->setItemPurchaseTotal(QStringLiteral("0"));
    state->setItemPurchaseData(QVariantMap{});
    state->setItemPurchaseRows(QVariantList{});
    state->setItemPurchaseButtons(QVariantList{});

    state->setItemSellVisible(false);
    state->setItemSellGeometry(0, 0, 0, 0);
    state->setItemSellTotal(QStringLiteral("0"));
    state->setItemSellData(QVariantMap{});
    state->setItemSellRows(QVariantList{});
    state->setItemSellButtons(QVariantList{});

    state->setShortCutVisible(false);
    state->setShortCutGeometry(0, 0, 0, 0);
    state->setShortCutPage(0);
    state->setShortCutRows(1);
    state->setShortCutHoverSlot(-1);
    state->setShortCutSlots(QVariantList{});

    state->setBasicInfoVisible(false);
    state->setBasicInfoGeometry(0, 0, 0, 0);
    state->setBasicInfoMini(false);
    state->setBasicInfoData(QVariantMap{});

    state->setStatusVisible(false);
    state->setStatusGeometry(0, 0, 0, 0);
    state->setStatusMini(false);
    state->setStatusData(QVariantMap{});

    state->setChatWindowVisible(false);
    state->setChatWindowGeometry(0, 0, 0, 0);
    state->setChatWindowInputActive(false);
    state->setChatWindowWhisperInputActive(false);
    state->setChatWindowMessageInputActive(false);
    state->setChatWindowWhisperTargetText(QString());
    state->setChatWindowInputText(QString());
    state->setChatWindowLines(QVariantList{});
    state->setChatWindowScrollBar(QVariantMap{});

    state->setRechargeGaugeVisible(false);
    state->setRechargeGaugeGeometry(0, 0, 0, 0);
    state->setRechargeGaugeProgress(0, 0);

    state->setInventoryVisible(false);
    if (!keepHiddenCommerce) state->setCommerceData({});
    state->setInventoryGeometry(0, 0, 0, 0);
    state->setInventoryMini(false);
    state->setInventoryTab(0);
    state->setInventoryData(QVariantMap{});

    state->setStorageVisible(false);
    state->setStorageGeometry(0, 0, 0, 0);
    state->setStorageMini(false);
    state->setStorageTab(0);
    state->setStorageData(QVariantMap{});

    state->setFriendPartyVisible(false);
    state->setGuildWindow(QVariantMap{});
    state->setFriendPartyGeometry(0, 0, 0, 0);
    state->setFriendPartyData(QVariantMap{});

    state->setPartySetupVisible(false);
    state->setPartySetupGeometry(0, 0, 0, 0);
    state->setPartySetupData(QVariantMap{});

    state->setPartyInviteVisible(false);
    state->setPartyInviteGeometry(0, 0, 0, 0);
    state->setPartyInviteData(QVariantMap{});

    state->setEquipVisible(false);
    state->setEquipGeometry(0, 0, 0, 0);
    state->setEquipMini(false);
    state->setEquipData(QVariantMap{});

    state->setSkillListVisible(false);
    state->setSkillListGeometry(0, 0, 0, 0);
    state->setSkillListData(QVariantMap{});
    state->setSkillTreeView({});
    state->setSkillTreeHover({});

    state->setItemInfoVisible(false);
    state->setItemInfoGeometry(0, 0, 0, 0);
    state->setItemInfoData(QVariantMap{});
    state->setCardInfoData(QVariantMap{});
    state->setItemObtainData(QVariantMap{});

    state->setSkillDescribeVisible(false);
    state->setSkillDescribeGeometry(0, 0, 0, 0);
    state->setSkillDescribeData(QVariantMap{});

    state->setItemCollectionVisible(false);
    state->setItemCollectionGeometry(0, 0, 0, 0);
    state->setItemCollectionData(QVariantMap{});

    state->setItemIdentifyVisible(false);
    state->setItemIdentifyGeometry(0, 0, 0, 0);
    state->setItemIdentifyData(QVariantMap{});

    state->setSkillSelectVisible(false);
    state->setSkillSelectGeometry(0, 0, 0, 0);
    state->setSkillSelectData(QVariantMap{});

    state->setItemCompositionVisible(false);
    state->setItemCompositionGeometry(0, 0, 0, 0);
    state->setItemCompositionData(QVariantMap{});

    state->setMinimapVisible(false);
    state->setMinimapGeometry(0, 0, 0, 0);
    state->setMinimapData(QVariantMap{});
    state->setStatusIcons(QVariantList{});

    state->setShopChoiceVisible(false);
    state->setShopChoiceGeometry(0, 0, 0, 0);
    state->setShopChoiceText(QString(), QString());
    state->setShopChoiceButtons(QVariantList{});

    state->setNotifications(QVariantList{});
    state->setTargetMarker({});
    state->setAnchors(QVariantList{});
}

QString ToQString(const std::string& value)
{
    return QString::fromStdString(value);
}

QString ToQString(const char* value)
{
    return value ? QString::fromLocal8Bit(value) : QString();
}

QVariantMap SourceComboData(const SourceComboDisplay& combo, bool localEncoding = false)
{
    if (combo.rows.empty()) return {};

    const auto rectMap = [](const RECT& rect) {
        return QVariantMap{{"x", static_cast<int>(rect.left)}, {"y", static_cast<int>(rect.top)},
            {"width", static_cast<int>(rect.right - rect.left)}, {"height", static_cast<int>(rect.bottom - rect.top)}};
    };
    QVariantList rows;
    for (const auto& row : combo.rows) {
        rows.push_back(localEncoding ? ToQString(row.c_str()) : ToQString(row));
    }
    QVariantMap data{{"bounds", rectMap(combo.bounds)}, {"rows", rows}, {"selection", combo.selection}};
    if (combo.track.right > combo.track.left) {
        const auto local = [&](RECT rect) {
            OffsetRect(&rect, -combo.bounds.left, -combo.bounds.top);
            return rectMap(rect);
        };
        data.insert("track", local(combo.track));
        data.insert("thumb", local(combo.thumb));
        data.insert("up", local(combo.up));
        data.insert("down", local(combo.down));
    }
    return data;
}

QString FormatCompositeStatusText(int primary, int secondary)
{
    if (secondary > 0) {
        return QStringLiteral("%1 + %2").arg(primary).arg(secondary);
    }
    return QString::number(primary);
}

QString FormatMatkStatusText(int minValue, int maxValue)
{
    if (minValue == maxValue) {
        return QString::number(maxValue);
    }
    return QStringLiteral("%1~%2").arg(minValue).arg(maxValue);
}

QString FormatBaseStatusText(int baseValue, int plusValue)
{
    if (plusValue > 0) {
        return QStringLiteral("%1+%2").arg(baseValue).arg(plusValue);
    }
    if (plusValue < 0) {
        return QStringLiteral("%1%2").arg(baseValue).arg(plusValue);
    }
    return QString::number(baseValue);
}

QString FormatBasicGaugeText(const char* label, long long current, long long maximum)
{
    return QStringLiteral("%1      %2  /  %3")
        .arg(ToQString(label))
        .arg(current)
        .arg(maximum);
}

QString FormatBasicLevelText(const char* label, int value)
{
    return QStringLiteral("%1 %2")
        .arg(ToQString(label))
        .arg(value);
}

QString FormatBasicInfoMiniHeaderText(int level, const QString& jobName, int expPercent)
{
    return QStringLiteral("Lv. %1 / %2 / Exp. %3 %")
        .arg(level)
        .arg(jobName)
        .arg(expPercent);
}

QString FormatGroupedNumber(int value)
{
    const bool negative = value < 0;
    const QString digits = QString::number(negative ? -value : value);
    QString grouped;
    for (int index = 0; index < digits.size(); ++index) {
        if (index != 0 && (digits.size() - index) % 3 == 0) {
            grouped += QLatin1Char(',');
        }
        grouped += digits.at(index);
    }
    if (negative) {
        grouped.prepend(QLatin1Char('-'));
    }
    return grouped;
}

QString FormatBasicInfoMiniStatusText(long long hp, long long maxHp, long long sp, long long maxSp, int money)
{
    return QStringLiteral("HP %1 / %2  |  SP %3 / %4  |  %5 Z")
        .arg(hp)
        .arg(maxHp)
        .arg(sp)
        .arg(maxSp)
        .arg(FormatGroupedNumber(money));
}

QString FormatCharacterSlotLevelText(int level)
{
    return QStringLiteral("Lv. %1").arg(level);
}

QVariantMap BuildDebugOverlayData(const QString& backendName,
    const QString& modeName,
    const QString& renderPath,
    const QString& loginStatus,
    const QString& chatPreview,
    const QString& lastInput)
{
    QVariantMap data;
    data.insert(QStringLiteral("title"), QStringLiteral("Qt 6 GPU UI"));
    data.insert(QStringLiteral("backendLine"), QStringLiteral("Backend: %1").arg(backendName));
    data.insert(QStringLiteral("modeLine"), QStringLiteral("Mode: %1").arg(modeName));
    data.insert(QStringLiteral("renderPathLine"), QStringLiteral("Render path: %1").arg(renderPath));
    data.insert(QStringLiteral("loginStatusLine"), QStringLiteral("Login status: %1").arg(loginStatus));
    data.insert(QStringLiteral("chatPreviewText"), QStringLiteral("Recent chat:\n%1").arg(chatPreview));
    data.insert(QStringLiteral("inputLine"), QStringLiteral("Input: %1").arg(lastInput));
    return data;
}

bool IsNpcColorCodeAt(const std::string& value, size_t index)
{
    if (index + 7 > value.size() || value[index] != '^') {
        return false;
    }
    for (size_t offset = 1; offset <= 6; ++offset) {
        const char ch = value[index + offset];
        const bool hex = (ch >= '0' && ch <= '9')
            || (ch >= 'A' && ch <= 'F')
            || (ch >= 'a' && ch <= 'f');
        if (!hex) {
            return false;
        }
    }
    return true;
}

QString NpcColorCodesToHtml(const std::string& value)
{
    QString html = QStringLiteral("<span style=\"color:#000000;\">");
    size_t segmentStart = 0;
    for (size_t index = 0; index < value.size();) {
        if (IsNpcColorCodeAt(value, index)) {
            if (index > segmentStart) {
                html += ToQString(value.substr(segmentStart, index - segmentStart)).toHtmlEscaped();
            }
            html += QStringLiteral("</span><span style=\"color:#%1;\">")
                .arg(QString::fromLatin1(value.data() + index + 1, 6).toLower());
            index += 7;
            segmentStart = index;
            continue;
        }
        if (value[index] == '\r') {
            if (index > segmentStart) {
                html += ToQString(value.substr(segmentStart, index - segmentStart)).toHtmlEscaped();
            }
            if (index + 1 < value.size() && value[index + 1] == '\n') {
                ++index;
            }
            html += QStringLiteral("<br/>");
            ++index;
            segmentStart = index;
            continue;
        }
        if (value[index] == '\n') {
            if (index > segmentStart) {
                html += ToQString(value.substr(segmentStart, index - segmentStart)).toHtmlEscaped();
            }
            html += QStringLiteral("<br/>");
            ++index;
            segmentStart = index;
            continue;
        }
        ++index;
    }
    if (segmentStart < value.size()) {
        html += ToQString(value.substr(segmentStart)).toHtmlEscaped();
    }
    html += QStringLiteral("</span>");
    return html;
}

QString ResolveShortcutSlotLabel(const SHORTCUT_SLOT* slot, const PLAYER_SKILL_INFO* skill)
{
    if (!slot || slot->id == 0) {
        return QString();
    }

    if (slot->isSkill != 0) {
        if (skill) {
            if (!skill->skillName.empty()) {
                return ToQString(skill->skillName);
            }
            if (!skill->skillIdName.empty()) {
                return ToQString(skill->skillIdName);
            }
        }
        return QStringLiteral("Skill %1").arg(slot->id);
    }

    if (const ITEM_INFO* item = g_session.GetInventoryItemByItemId(slot->id)) {
        const std::string displayName = shopui::GetItemDisplayName(*item);
        if (!displayName.empty()) {
            return ToQString(displayName);
        }
    }

    return QStringLiteral("Item %1").arg(slot->id);
}

QString ResolveStatusIconLabel(int statusType, int skillId)
{
    const auto* entry = qtui::FindStatusIconCatalogEntry(statusType);
    if (entry && entry->archiveSymbol) {
        const auto* icon = skillinfoz::FindStateIcon(entry->archiveSymbol);
        if (icon && !icon->label.empty()) return ToQString(icon->label);
        // Several effects can come from one spell (charges, cooldowns, etc.).
        return ToQString(entry->fallbackLabel);
    }
    if (skillId > 0) {
        if (const SkillMetadata* metadata = g_skillMgr.GetSkillMetadata(skillId)) {
            if (!metadata->displayName.empty()) {
                return ToQString(metadata->displayName);
            }
            // Older archives can provide only the AB_ symbol. Prefer a
            // readable name for its tooltip and missing-image badge.
            if ((!entry || !entry->effectPath) && !metadata->skillIdName.empty()) {
                return ToQString(metadata->skillIdName);
            }
        }
    }

    if (entry) {
        return ToQString(entry->fallbackLabel);
    }

    return QStringLiteral("Status %1").arg(statusType);
}

QString FormatStatusDuration(u32 remainingMs)
{
    const u32 totalSeconds = (remainingMs + 999u) / 1000u;
    const u32 seconds = totalSeconds % 60u;
    const u32 totalMinutes = totalSeconds / 60u;
    const u32 hours = totalMinutes / 60u;
    const u32 minutes = totalMinutes % 60u;

    if (hours > 0u) {
        return QStringLiteral("%1:%2:%3")
            .arg(static_cast<int>(hours))
            .arg(static_cast<int>(minutes), 2, 10, QChar('0'))
            .arg(static_cast<int>(seconds), 2, 10, QChar('0'));
    }

    return QStringLiteral("%1:%2")
        .arg(static_cast<int>(totalMinutes))
        .arg(static_cast<int>(seconds), 2, 10, QChar('0'));
}

QString BuildStatusIconTooltipText(const QVariantMap& icon)
{
    const QString name = icon.value(QStringLiteral("name")).toString();
    if (icon.value(QStringLiteral("timed")).toBool()) {
        const int remainingMs = (std::max)(0, icon.value(QStringLiteral("remainingMs")).toInt());
        return QStringLiteral("%1\nTime left: %2").arg(name, FormatStatusDuration(static_cast<u32>(remainingMs)));
    }
    return QStringLiteral("%1\nActive").arg(name);
}

bool TryAppendHoveredStatusIconAnchor(const QtUiState* state, int hoveredIndex, QVariantList* anchors)
{
    if (!state || !anchors) {
        return false;
    }

    if (hoveredIndex < 0) {
        return false;
    }

    const QVariantList& icons = state->statusIcons();
    if (hoveredIndex >= icons.size()) {
        return false;
    }

    const QVariantMap icon = icons[hoveredIndex].toMap();
    const int logicalCenterX = icon.value("x").toInt() + icon.value("size").toInt() / 2;
    const int logicalBottomY = icon.value("y").toInt() - 8;

    QVariantMap anchor;
    anchor.insert(QStringLiteral("text"), BuildStatusIconTooltipText(icon));
    anchor.insert(QStringLiteral("centerX"), UiScaleLogicalToRawCoordinate(logicalCenterX));
    anchor.insert(QStringLiteral("bottomY"), UiScaleLogicalToRawCoordinate(logicalBottomY));
    anchor.insert(QStringLiteral("background"), QStringLiteral("#ea1d232c"));
    anchor.insert(QStringLiteral("foreground"), QStringLiteral("#f3f4f6"));
    anchor.insert(QStringLiteral("showBubble"), true);
    anchor.insert(QStringLiteral("fontPixelSize"), 11);
    anchor.insert(QStringLiteral("bold"), false);
    anchor.insert(QStringLiteral("wrap"), true);
    anchor.insert(QStringLiteral("maxTextWidth"), 180);
    anchor.insert(QStringLiteral("paddingX"), 16);
    anchor.insert(QStringLiteral("paddingY"), 10);
    anchor.insert(QStringLiteral("radius"), 5);
    anchor.insert(QStringLiteral("borderColor"), QStringLiteral("#9ea9b8"));
    anchor.insert(QStringLiteral("z"), 2100);
    anchors->push_back(anchor);
    return true;
}

QString BuildStatusIconShortLabel(const QString& label)
{
    const QString simplified = label.simplified();
    if (simplified.isEmpty()) {
        return QStringLiteral("?");
    }

    const QStringList parts = simplified.split(QChar(' '), Qt::SkipEmptyParts);
    QString shortLabel;
    for (const QString& part : parts) {
        if (part.isEmpty()) {
            continue;
        }
        shortLabel += part.left(1).toUpper();
        if (shortLabel.size() >= 2) {
            break;
        }
    }

    if (shortLabel.isEmpty()) {
        shortLabel = simplified.left(2).toUpper();
    }

    return shortLabel.left(3);
}

QString ToCssColor(u8 red, u8 green, u8 blue)
{
    return QStringLiteral("#%1%2%3")
        .arg(static_cast<int>(red), 2, 16, QChar('0'))
        .arg(static_cast<int>(green), 2, 16, QChar('0'))
        .arg(static_cast<int>(blue), 2, 16, QChar('0'));
}

QString BackendToQString(RenderBackendType backend)
{
    return QString::fromLatin1(GetRenderBackendName(backend));
}

QString BuildRenderPathText(RenderBackendType nativeOverlayBackend)
{
    if (nativeOverlayBackend != RenderBackendType::LegacyDirect3D7) {
        return QStringLiteral("Native GPU Qt overlay on %1").arg(BackendToQString(nativeOverlayBackend));
    }
    return QStringLiteral("CPU bridge fallback");
}

QString BuildArchitectureNote(RenderBackendType nativeOverlayBackend)
{
    QtUiRenderTargetInfo targetInfo{};
    const bool nativeTargetAvailable = GetRenderDevice().GetQtUiRenderTargetInfo(&targetInfo);
    const QString backendName = BackendToQString(targetInfo.backend);

    if (nativeTargetAvailable && targetInfo.available) {
        if (nativeOverlayBackend != RenderBackendType::LegacyDirect3D7) {
            return QStringLiteral("Qt Quick is rendering into a native %1 overlay texture and the renderer composites that texture in the GPU overlay pass.")
                .arg(BackendToQString(nativeOverlayBackend));
        }
        if (targetInfo.backend == RenderBackendType::Vulkan) {
            return QStringLiteral("Renderer-native Vulkan target is available for Qt UI (%1x%2). Legacy paths can now be retired feature-by-feature.")
                .arg(targetInfo.width)
                .arg(targetInfo.height);
        }

        return QStringLiteral("Renderer-owned Qt target descriptor is available on %1 (%2x%3). Remaining legacy paths should move onto the native GPU overlay.")
            .arg(backendName)
            .arg(targetInfo.width)
            .arg(targetInfo.height);
    }

    return QStringLiteral("Qt runtime is active, but %1 still falls back to the CPU bridge until a native target is available.")
        .arg(backendName);
}

QString BuildChatPreviewText(QtUiRowCache& cache)
{
    const auto& events = g_windowMgr.GetChatEvents();
    if (events.empty()) return QStringLiteral("No recent chat events.");
    const auto first = events.end() - (std::min)(events.size(), size_t{3});
    if (std::equal(first, events.end(), cache.previewText.begin(), cache.previewText.end(),
        [](const UIChatEvent& event, const std::string& text) { return event.text == text; }))
        return cache.preview;

    QStringList lines;
    cache.previewText.clear();
    for (auto it = first; it != events.end(); ++it) {
        cache.previewText.push_back(it->text);
        lines.push_back(ToQString(it->text));
    }
    cache.preview = lines.join(QLatin1Char('\n'));
    return cache.preview;
}

QString BuildMenuModeText()
{
    if (g_windowMgr.m_loadingWnd && g_windowMgr.m_loadingWnd->m_show != 0) {
        return QStringLiteral("Loading");
    }
    if (g_windowMgr.m_waitWnd && g_windowMgr.m_waitWnd->m_show != 0) {
        return QStringLiteral("Please Wait");
    }
    if (g_windowMgr.m_makeCharWnd && g_windowMgr.m_makeCharWnd->m_show != 0) {
        return QStringLiteral("Character Create");
    }
    if (g_windowMgr.m_selectCharWnd && g_windowMgr.m_selectCharWnd->m_show != 0) {
        return QStringLiteral("Character Select");
    }
    if (g_windowMgr.m_selectServerWnd && g_windowMgr.m_selectServerWnd->m_show != 0) {
        return QStringLiteral("Server Select");
    }
    if (g_windowMgr.m_loginWnd && g_windowMgr.m_loginWnd->m_show != 0) {
        return QStringLiteral("Login");
    }
    return QStringLiteral("Menu");
}

void PopulateLoadingState(QtUiState* state)
{
    if (!state) {
        return;
    }

    const UILoadingWnd* const loadingWnd = g_windowMgr.m_loadingWnd;
    const UIWaitWnd* const waitWnd = g_windowMgr.m_waitWnd;
    const bool loadingVisible = (loadingWnd && loadingWnd->m_show != 0)
        || (waitWnd && waitWnd->m_show != 0);
    state->setLoadingVisible(loadingVisible);
    if (loadingWnd && loadingWnd->m_show != 0) {
        state->setLoadingMessage(ToQString(loadingWnd->GetMessage().c_str()));
        state->setLoadingProgress(static_cast<double>(loadingWnd->GetProgress()));
    } else if (waitWnd && waitWnd->m_show != 0) {
        state->setLoadingMessage(ToQString(waitWnd->m_waitMsg.c_str()));
        state->setLoadingProgress(0.0);
    } else {
        state->setLoadingMessage(QString());
        state->setLoadingProgress(0.0);
    }
}

void PopulateServerSelectState(QtUiState* state)
{
    if (!state) {
        return;
    }

    const UISelectServerWnd* const serverWnd = g_windowMgr.m_selectServerWnd;
    const bool visible = serverWnd && serverWnd->m_show != 0 && serverWnd->GetEntryCount() > 1;
    state->setServerSelectVisible(visible);
    if (!visible) {
        state->setServerPanelGeometry(0, 0, 0, 0);
        state->setServerSelectedIndex(-1);
        state->setServerHoverIndex(-1);
        state->setServerPanelData(QVariantMap{});
        state->setServerEntries(QVariantList{});
        state->setServerEntryText(QStringList{}, QStringList{});
        return;
    }

    if (g_windowMgr.m_loginWnd && g_windowMgr.m_loginWnd->m_show != 0) {
        g_windowMgr.m_loginWnd->EnsureQtLayout();
    }
    g_windowMgr.m_selectServerWnd->SetShow(1);

    state->setServerPanelGeometry(serverWnd->m_x, serverWnd->m_y, serverWnd->m_w, serverWnd->m_h);
    state->setServerSelectedIndex(serverWnd->GetSelectedIndex());
    state->setServerHoverIndex(serverWnd->GetHoverIndex());
    QVariantMap serverPanelData;
    const bool characterServers = serverWnd->IsCharacterServerPicker();
    serverPanelData.insert(QStringLiteral("title"), characterServers
        ? QStringLiteral("Select Character Server") : QStringLiteral("Select Server"));
    serverPanelData.insert(QStringLiteral("characterServers"), characterServers);
    state->setServerPanelData(serverPanelData);

    QVariantList entries;
    QStringList labels;
    QStringList details;
    for (int row = 0; row < serverWnd->GetEntryCount(); ++row) {
        const auto info = serverWnd->GetEntry(row);
        const QString label = ToQString(info.label.c_str());
        const QString detail = ToQString(info.detail.c_str());
        QVariantMap entry;
        entry.insert(QStringLiteral("label"), label);
        entry.insert(QStringLiteral("detail"), detail);
        entries.push_back(entry);
        labels.push_back(label);
        details.push_back(detail);
    }
    state->setServerEntries(entries);
    state->setServerEntryText(labels, details);
}

// Native editors index bytes, Qt indexes UTF-16, and room passwords mask each code point.
int FieldCursorIndex(std::string_view text, int cursor, bool masked = false)
{
    const auto prefix = text.substr(0, cursor < 0 ? text.size() : static_cast<std::size_t>(cursor));
    const auto value = QString::fromUtf8(prefix.data(), prefix.size());
    return static_cast<int>(masked ? value.toUcs4().size() : value.size());
}

int SourceCursorIndex(const UIEditCtrl* edit)
{
    if (!edit) return 0;
    const auto prefix = edit->m_text.substr(0, edit->CursorByte());
    return static_cast<int>(QString::fromStdString(
        ro::DecodeSourceText(prefix, edit->m_inputCodePage).value_or(prefix)).size());
}

void PopulateLoginPanelState(QtUiState* state)
{
    if (!state) {
        return;
    }

    const UILoginWnd* const loginWnd = g_windowMgr.m_loginWnd;
    const bool visible = loginWnd && loginWnd->m_show != 0;
    if (!visible && !state->loginPanelVisible()) return;
    state->setLoginPanelVisible(visible);
    if (!visible) {
        state->setLoginPanelGeometry(0, 0, 0, 0);
        state->setLoginPanelData(QString(), QString(), false, false);
        state->setLoginPanelLabels(QVariantMap{});
        state->setLoginButtons(QVariantList{});
        return;
    }

    g_windowMgr.m_loginWnd->EnsureQtLayout();
    g_windowMgr.m_loginWnd->RefreshRememberedUserIdStorage();
    state->setLoginPanelGeometry(loginWnd->m_x, loginWnd->m_y, loginWnd->m_w, loginWnd->m_h);
    const QString userId = QString::fromUtf8(loginWnd->GetLoginText());
    const QString passwordMask(loginWnd->GetPasswordLength(), QLatin1Char('*'));
    state->setLoginPanelData(
        userId,
        passwordMask,
        loginWnd->IsSaveAccountChecked(),
        loginWnd->IsPasswordFocused());
    QVariantMap loginPanelLabels;
    loginPanelLabels.insert("accountCursor", FieldCursorIndex(loginWnd->GetLoginText(), loginWnd->GetLoginCursor()));
    loginPanelLabels.insert("passwordCursor", loginWnd->GetPasswordCursor());
    loginPanelLabels.insert(QStringLiteral("title"), QStringLiteral("OpenMidgard"));
    loginPanelLabels.insert(QStringLiteral("saveLabel"), QStringLiteral("Remember account ID"));
    const auto layout = loginWnd->GetQtLayout();
    const auto rectangle = [](const loginLayout::Rect& rect) {
        return QVariantMap{{"x", rect.x}, {"y", rect.y}, {"width", rect.width}, {"height", rect.height}};
    };
    loginPanelLabels.insert(QStringLiteral("compact"), layout.compact);
    loginPanelLabels.insert(QStringLiteral("account"), rectangle(layout.account));
    loginPanelLabels.insert(QStringLiteral("password"), rectangle(layout.password));
    auto remember = layout.remember;
    if (const auto provider = loginWnd->GetProviderButton(); provider.width) {
        remember.width = (std::max)(0, provider.x - remember.x - 6);
        loginPanelLabels.insert(QStringLiteral("provider"), rectangle(provider));
        loginPanelLabels.insert(QStringLiteral("providerLabel"), ToQString(loginWnd->GetProviderLabel()));
    }
    loginPanelLabels.insert(QStringLiteral("remember"), rectangle(remember));
    if (auto* combo = loginWnd->GetProviderCombo()) {
        combo->RefreshPlacement();
        loginPanelLabels.insert(QStringLiteral("providerCombo"), SourceComboData(combo->Display()));
    }
    state->setLoginPanelLabels(loginPanelLabels);

    QVariantList buttons;
    const int buttonCount = loginWnd->GetQtButtonCount();
    buttons.reserve(buttonCount);
    for (int index = 0; index < buttonCount; ++index) {
        UILoginWnd::QtButtonDisplay buttonDisplay{};
        if (!loginWnd->GetQtButtonDisplayForQt(index, &buttonDisplay)) {
            continue;
        }

        QVariantMap button;
        button.insert(QStringLiteral("id"), buttonDisplay.id);
        button.insert(QStringLiteral("x"), buttonDisplay.x);
        button.insert(QStringLiteral("y"), buttonDisplay.y);
        button.insert(QStringLiteral("width"), buttonDisplay.width);
        button.insert(QStringLiteral("height"), buttonDisplay.height);
        button.insert(QStringLiteral("label"), ToQString(buttonDisplay.label));
        buttons.push_back(button);
    }
    state->setLoginButtons(buttons);
}

void PopulateCharSelectState(QtUiState* state)
{
    if (!state) {
        return;
    }

    const UISelectCharWnd* const selectCharWnd = g_windowMgr.m_selectCharWnd;
    const bool visible = selectCharWnd && selectCharWnd->m_show != 0;
    if (!visible && !state->charSelectVisible()) return;
    state->setCharSelectVisible(visible);
    if (!visible) {
        state->setCharSelectPanelGeometry(0, 0, 0, 0);
        state->setCharSelectPageState(0, 0);
        state->setCharSelectSlots(QVariantList{});
        state->setCharSelectSelectedDetails(QVariantMap{});
        state->setCharSelectPageButtons(QVariantList{});
        state->setCharSelectActionButtons(QVariantList{});
        return;
    }

    g_windowMgr.m_selectCharWnd->EnsureQtLayout();
    state->setCharSelectPanelGeometry(
        selectCharWnd->m_x,
        selectCharWnd->m_y,
        selectCharWnd->m_w,
        selectCharWnd->m_h);
    state->setCharSelectPageState(
        selectCharWnd->GetCurrentPage(),
        selectCharWnd->GetCurrentPageCount());

    QVariantList slotList;
    QStringList imageRevisionParts;
    imageRevisionParts.reserve(4);
    imageRevisionParts.push_back(QStringLiteral("page=%1").arg(selectCharWnd->GetCurrentPage()));
    imageRevisionParts.push_back(QStringLiteral("pages=%1").arg(selectCharWnd->GetCurrentPageCount()));
    imageRevisionParts.push_back(QStringLiteral("selected=%1").arg(selectCharWnd->GetSelectedSlotNumber()));
    for (int visibleIndex = 0; visibleIndex < 3; ++visibleIndex) {
        UISelectCharWnd::VisibleSlotDisplay slotInfo{};
        if (!selectCharWnd->GetVisibleSlotDisplay(visibleIndex, &slotInfo)) {
            continue;
        }

        imageRevisionParts.push_back(QStringLiteral("slot=%1:%2:%3:%4:%5")
            .arg(slotInfo.slotNumber)
            .arg(slotInfo.occupied ? 1 : 0)
            .arg(slotInfo.selected ? 1 : 0)
            .arg(ToQString(slotInfo.name))
            .arg(slotInfo.level));

        QVariantMap slot;
        slot.insert(QStringLiteral("occupied"), slotInfo.occupied);
        slot.insert(QStringLiteral("deletionQueued"), slotInfo.deletionQueued);
        slot.insert(QStringLiteral("selected"), slotInfo.selected);
        slot.insert(QStringLiteral("slotNumber"), slotInfo.slotNumber);
        slot.insert(QStringLiteral("x"), slotInfo.x);
        slot.insert(QStringLiteral("y"), slotInfo.y);
        slot.insert(QStringLiteral("width"), slotInfo.width);
        slot.insert(QStringLiteral("height"), slotInfo.height);
        slot.insert(QStringLiteral("name"), ToQString(slotInfo.name));
        slot.insert(QStringLiteral("job"), ToQString(slotInfo.job));
        slot.insert(QStringLiteral("level"), slotInfo.level);
        slot.insert(QStringLiteral("displayName"),
            slotInfo.occupied ? ToQString(slotInfo.name) : QStringLiteral("Empty Slot"));
        slot.insert(QStringLiteral("levelText"),
            slotInfo.occupied ? FormatCharacterSlotLevelText(slotInfo.level) : QString());
        slotList.push_back(slot);
    }
    state->setCharSelectSlots(slotList);

    UISelectCharWnd::SelectedCharacterDisplay selected{};
    QVariantMap details;
    details.insert(QStringLiteral("characterCount"), selectCharWnd->GetCharacterCount());
    if (selectCharWnd->GetSelectedCharacterDisplay(&selected) && selected.valid) {
        details.insert(QStringLiteral("name"), ToQString(selected.name));
        details.insert(QStringLiteral("job"), ToQString(selected.job));
        details.insert(QStringLiteral("level"), selected.level);
        details.insert(QStringLiteral("exp"), static_cast<qulonglong>(selected.exp));
        details.insert(QStringLiteral("hp"), selected.hp);
        details.insert(QStringLiteral("sp"), selected.sp);
        details.insert(QStringLiteral("str"), selected.str);
        details.insert(QStringLiteral("agi"), selected.agi);
        details.insert(QStringLiteral("vit"), selected.vit);
        details.insert(QStringLiteral("int"), selected.intStat);
        details.insert(QStringLiteral("dex"), selected.dex);
        details.insert(QStringLiteral("luk"), selected.luk);

        QVariantList fields;
        fields.reserve(selectCharWnd->GetQtSelectedDetailFieldCount());
        for (int index = 0; index < selectCharWnd->GetQtSelectedDetailFieldCount(); ++index) {
            UISelectCharWnd::QtDetailFieldDisplay display{};
            if (!selectCharWnd->GetQtSelectedDetailFieldDisplayForQt(index, &display)) {
                continue;
            }

            QVariantMap field;
            field.insert(QStringLiteral("x"), display.x);
            field.insert(QStringLiteral("y"), display.y);
            field.insert(QStringLiteral("width"), display.width);
            field.insert(QStringLiteral("height"), display.height);
            field.insert(QStringLiteral("text"), ToQString(display.text));
            fields.push_back(field);
        }
        details.insert(QStringLiteral("fields"), fields);
    }
    details.insert(QStringLiteral("imageRevision"), imageRevisionParts.join(QLatin1Char('|')));
    AddPreviewSettings(details);
    state->setCharSelectSelectedDetails(details);

    QVariantList pageButtons;
    pageButtons.reserve(selectCharWnd->GetQtPageButtonCount());
    for (int index = 0; index < selectCharWnd->GetQtPageButtonCount(); ++index) {
        UISelectCharWnd::QtButtonDisplay display{};
        if (!selectCharWnd->GetQtPageButtonDisplayForQt(index, &display)) {
            continue;
        }

        QVariantMap button;
        button.insert(QStringLiteral("id"), display.id);
        button.insert(QStringLiteral("x"), display.x);
        button.insert(QStringLiteral("y"), display.y);
        button.insert(QStringLiteral("width"), display.width);
        button.insert(QStringLiteral("height"), display.height);
        button.insert(QStringLiteral("label"), ToQString(display.label));
        button.insert(QStringLiteral("visible"), display.visible);
        pageButtons.push_back(button);
    }
    state->setCharSelectPageButtons(pageButtons);

    QVariantList actionButtons;
    actionButtons.reserve(selectCharWnd->GetQtActionButtonCount());
    for (int index = 0; index < selectCharWnd->GetQtActionButtonCount(); ++index) {
        UISelectCharWnd::QtButtonDisplay display{};
        if (!selectCharWnd->GetQtActionButtonDisplayForQt(index, &display)) {
            continue;
        }

        QVariantMap button;
        button.insert(QStringLiteral("id"), display.id);
        button.insert(QStringLiteral("x"), display.x);
        button.insert(QStringLiteral("y"), display.y);
        button.insert(QStringLiteral("width"), display.width);
        button.insert(QStringLiteral("height"), display.height);
        button.insert(QStringLiteral("label"), ToQString(display.label));
        button.insert(QStringLiteral("visible"), display.visible);
        actionButtons.push_back(button);
    }
    state->setCharSelectActionButtons(actionButtons);
}

void PopulateMakeCharState(QtUiState* state)
{
    if (!state) {
        return;
    }

    const UIMakeCharWnd* const makeCharWnd = g_windowMgr.m_makeCharWnd;
    const bool visible = makeCharWnd && makeCharWnd->m_show != 0;
    if (!visible && !state->makeCharVisible()) return;
    state->setMakeCharVisible(visible);
    if (!visible) {
        state->setMakeCharPanelGeometry(0, 0, 0, 0);
        state->setMakeCharData(QString(), false, QVariantList{}, 0, 0);
        state->setMakeCharPanelData(QVariantMap{});
        state->setMakeCharButtons(QVariantList{});
        state->setMakeCharStatFields(QVariantList{});
        return;
    }

    g_windowMgr.m_makeCharWnd->EnsureQtLayout();
    state->setMakeCharPanelGeometry(
        makeCharWnd->m_x,
        makeCharWnd->m_y,
        makeCharWnd->m_w,
        makeCharWnd->m_h);

    UIMakeCharWnd::MakeCharDisplay display{};
    QVariantList stats;
    if (makeCharWnd->GetMakeCharDisplay(&display)) {
        for (int i = 0; i < 6; ++i) {
            stats.push_back(display.stats[i]);
        }
        state->setMakeCharData(
            QString::fromStdString(display.name),
            display.nameFocused,
            stats,
            display.hairIndex,
            display.hairColor);
        QVariantMap makeCharPanelData;
        makeCharPanelData.insert(QStringLiteral("nameCursor"), display.nameCursor);
        makeCharPanelData.insert(QStringLiteral("imageRevision"), makeCharWnd->GetQtPreviewAction());
        AddPreviewSettings(makeCharPanelData);
        makeCharPanelData.insert(QStringLiteral("previewTitle"), QStringLiteral("Preview"));
        makeCharPanelData.insert(QStringLiteral("hairText"), QStringLiteral("Hair %1").arg(display.hairIndex));
        makeCharPanelData.insert(QStringLiteral("colorText"), QStringLiteral("Color %1").arg(display.hairColor));
        state->setMakeCharPanelData(makeCharPanelData);

        QVariantList statFields;
        statFields.reserve(makeCharWnd->GetQtStatFieldCount());
        for (int index = 0; index < makeCharWnd->GetQtStatFieldCount(); ++index) {
            UIMakeCharWnd::QtStatFieldDisplay fieldDisplay{};
            if (!makeCharWnd->GetQtStatFieldDisplayForQt(index, &fieldDisplay)) {
                continue;
            }

            QVariantMap field;
            field.insert(QStringLiteral("x"), fieldDisplay.x);
            field.insert(QStringLiteral("y"), fieldDisplay.y);
            field.insert(QStringLiteral("width"), fieldDisplay.width);
            field.insert(QStringLiteral("height"), fieldDisplay.height);
            field.insert(QStringLiteral("label"), ToQString(fieldDisplay.label));
            field.insert(QStringLiteral("value"), fieldDisplay.value);
            statFields.push_back(field);
        }
        state->setMakeCharStatFields(statFields);

        QVariantList buttons;
        buttons.reserve(makeCharWnd->GetQtButtonCount());
        for (int index = 0; index < makeCharWnd->GetQtButtonCount(); ++index) {
            UIMakeCharWnd::QtButtonDisplay buttonDisplay{};
            if (!makeCharWnd->GetQtButtonDisplayForQt(index, &buttonDisplay)) {
                continue;
            }

            QVariantMap button;
            button.insert(QStringLiteral("id"), buttonDisplay.id);
            button.insert(QStringLiteral("x"), buttonDisplay.x);
            button.insert(QStringLiteral("y"), buttonDisplay.y);
            button.insert(QStringLiteral("width"), buttonDisplay.width);
            button.insert(QStringLiteral("height"), buttonDisplay.height);
            button.insert(QStringLiteral("pressed"), buttonDisplay.pressed);
            button.insert(QStringLiteral("label"), ToQString(buttonDisplay.label));
            buttons.push_back(button);
        }
        state->setMakeCharButtons(buttons);
        return;
    }

    state->setMakeCharData(QString(), false, QVariantList{}, 0, 0);
    state->setMakeCharPanelData(QVariantMap{});
    state->setMakeCharButtons(QVariantList{});
    state->setMakeCharStatFields(QVariantList{});
}

void PopulateNotificationState(QtUiState* state)
{
    if (!state) {
        return;
    }

    if (IsGameplayUiSuppressed(state)) {
        state->setNotifications(QVariantList{});
        return;
    }

    QVariantList notifications;
    const UINotifyLevelUpWnd* notices[] = {
        g_windowMgr.m_notifyLevelUpWnd,
        g_windowMgr.m_notifyJobLevelUpWnd,
    };

    for (const UINotifyLevelUpWnd* notice : notices) {
        if (!notice || notice->m_show == 0) {
            continue;
        }

        QVariantMap entry;
        entry.insert(QStringLiteral("x"), notice->m_x);
        entry.insert(QStringLiteral("y"), notice->m_y);
        entry.insert(QStringLiteral("width"), notice->m_w);
        entry.insert(QStringLiteral("height"), notice->m_h);
        entry.insert(QStringLiteral("job"), notice->IsJobLevelNotice());
        notifications.push_back(entry);
    }

    state->setNotifications(notifications);
}

void PopulateShopChoiceState(QtUiState* state)
{
    if (!state) {
        return;
    }

    const UISelectCartWnd* const cartWnd = g_windowMgr.m_selectCartWnd;
    const bool cartVisible = IsGameplayWindowVisible(state, cartWnd);
    if (cartVisible) {
        state->setShopChoiceVisible(true);
        state->setShopChoiceGeometry(cartWnd->m_x, cartWnd->m_y, cartWnd->m_w, cartWnd->m_h);
        state->setShopChoiceText(QStringLiteral("Select Cart"), QStringLiteral("Choose the pushcart style to equip."));

        QVariantList buttons;
        const int optionCount = cartWnd->GetVisibleOptionCount();
        for (int index = 0; index < optionCount; ++index) {
            const RECT rect = cartWnd->GetOptionRectForRender(index);
            QVariantMap button;
            button.insert(QStringLiteral("label"), QStringLiteral("Cart %1").arg(index + 1));
            button.insert(QStringLiteral("x"), QVariant::fromValue(static_cast<int>(rect.left)));
            button.insert(QStringLiteral("y"), QVariant::fromValue(static_cast<int>(rect.top)));
            button.insert(QStringLiteral("width"), QVariant::fromValue(static_cast<int>(rect.right - rect.left)));
            button.insert(QStringLiteral("height"), QVariant::fromValue(static_cast<int>(rect.bottom - rect.top)));
            button.insert(QStringLiteral("hot"), cartWnd->GetHoverIndex() == index);
            button.insert(QStringLiteral("pressed"), cartWnd->GetPressedIndex() == index);
            buttons.push_back(button);
        }
        const RECT close = cartWnd->GetCloseRect();
        buttons.push_back(QVariantMap{{"label", "X"}, {"x", int(close.left)}, {"y", int(close.top)},
            {"width", int(close.right - close.left)}, {"height", int(close.bottom - close.top)}});
        state->setShopChoiceButtons(buttons);
        return;
    }

    const UIChooseSellBuyWnd* const shopWnd = g_windowMgr.m_chooseSellBuyWnd;
    const bool visible = IsGameplayWindowVisible(state, shopWnd);
    if (!visible && !state->shopChoiceVisible()) return;
    state->setShopChoiceVisible(visible);
    if (!visible) {
        state->setShopChoiceGeometry(0, 0, 0, 0);
        state->setShopChoiceText(QString(), QString());
        state->setShopChoiceButtons(QVariantList{});
        return;
    }

    state->setShopChoiceGeometry(shopWnd->m_x, shopWnd->m_y, shopWnd->m_w, shopWnd->m_h);
    state->setShopChoiceText(QStringLiteral("Shop"), QStringLiteral("Choose a transaction type."));

    QVariantList buttons;
    struct ButtonSpec {
        UIChooseSellBuyWnd::ButtonId id;
        const char* label;
        int offsetX;
        int offsetY;
        int width;
        int height;
    };
    const ButtonSpec specs[] = {
        { UIChooseSellBuyWnd::ButtonBuy, "Buy", 14, 46, 76, 22 },
        { UIChooseSellBuyWnd::ButtonSell, "Sell", 90, 46, 76, 22 },
        { UIChooseSellBuyWnd::ButtonCancel, "Cancel", 52, 74, 76, 22 },
    };
    for (const ButtonSpec& spec : specs) {
        QVariantMap button;
        button.insert(QStringLiteral("label"), ToQString(spec.label));
        button.insert(QStringLiteral("x"), shopWnd->m_x + spec.offsetX);
        button.insert(QStringLiteral("y"), shopWnd->m_y + spec.offsetY);
        button.insert(QStringLiteral("width"), spec.width);
        button.insert(QStringLiteral("height"), spec.height);
        button.insert(QStringLiteral("hot"), shopWnd->GetHoverButton() == spec.id);
        button.insert(QStringLiteral("pressed"), shopWnd->GetPressedButton() == spec.id);
        buttons.push_back(button);
    }
    state->setShopChoiceButtons(buttons);
}

void PopulateNpcMenuState(QtUiState* state)
{
    if (!state) {
        return;
    }

    const UIPlayerContextMenuWnd* const playerMenuWnd = g_windowMgr.m_playerContextMenuWnd;
    const bool playerMenuVisible = false; // Rendered separately by RoCommerce.
    if (playerMenuVisible) {
        state->setNpcMenuVisible(true);
        state->setNpcMenuGeometry(playerMenuWnd->m_x, playerMenuWnd->m_y, playerMenuWnd->m_w, playerMenuWnd->m_h);
        state->setNpcMenuSelection(playerMenuWnd->GetSelectedIndex());
        state->setNpcMenuHoverIndex(playerMenuWnd->GetHoverIndex());
        state->setNpcMenuButtons(false, false);

        QVariantList options;
        const std::vector<std::string>& rawOptions = playerMenuWnd->GetOptions();
        options.reserve(static_cast<qsizetype>(rawOptions.size()));
        for (const std::string& option : rawOptions) {
            options.push_back(NpcColorCodesToHtml(option));
        }
        state->setNpcMenuOptions(options);
        state->setNpcMenuButtonsData(QVariantList{});
        return;
    }

    const UINpcMenuWnd* const menuWnd = g_windowMgr.m_npcMenuWnd;
    const bool visible = IsGameplayWindowVisible(state, menuWnd);
    const auto* editor = visible ? menuWnd->Stylist() : nullptr;
    const auto* forge = visible ? menuWnd->Refine() : nullptr;
    state->setRefine(forge ? forge->model : QVariantMap{});
    state->setStylist(editor ? editor->model : QVariantMap{});
    state->setNpcMenuVisible(visible);
    if (!visible) {
        state->setNpcMenuGeometry(0, 0, 0, 0);
        state->setNpcMenuSelection(-1);
        state->setNpcMenuHoverIndex(-1);
        state->setNpcMenuButtons(false, false);
        state->setNpcMenuOptions(QVariantList{});
        state->setNpcMenuButtonsData(QVariantList{});
        return;
    }

    state->setNpcMenuGeometry(menuWnd->m_x, menuWnd->m_y, menuWnd->m_w, menuWnd->m_h);
    if (!editor && !forge) state->setNpcMenuSelection(menuWnd->GetSelectedIndex());
    state->setNpcMenuHoverIndex(menuWnd->GetHoverIndex());
    if (editor || forge) {
        state->setNpcMenuOptions({});
        state->setNpcMenuButtonsData({});
        state->setNpcMenuSelection(editor ? editor->pressed : forge->pressed);
        return;
    }
    state->setNpcMenuButtons(menuWnd->IsOkPressed(), menuWnd->IsCancelPressed());

    QVariantList options;
    const std::vector<std::string>& rawOptions = menuWnd->GetOptions();
    options.reserve(static_cast<qsizetype>(rawOptions.size()));
    for (const std::string& option : rawOptions) {
        options.push_back(NpcColorCodesToHtml(option));
    }
    state->setNpcMenuOptions(options);

    QVariantList buttons;
    RECT rect{};
    if (menuWnd->GetOkRectForQt(&rect)) {
        QVariantMap button;
        button.insert(QStringLiteral("x"), static_cast<int>(rect.left));
        button.insert(QStringLiteral("y"), static_cast<int>(rect.top));
        button.insert(QStringLiteral("width"), static_cast<int>(rect.right - rect.left));
        button.insert(QStringLiteral("height"), static_cast<int>(rect.bottom - rect.top));
        button.insert(QStringLiteral("label"), QStringLiteral("OK"));
        button.insert(QStringLiteral("pressed"), menuWnd->IsOkPressed());
        buttons.push_back(button);
    }
    if (menuWnd->GetCancelRectForQt(&rect)) {
        QVariantMap button;
        button.insert(QStringLiteral("x"), static_cast<int>(rect.left));
        button.insert(QStringLiteral("y"), static_cast<int>(rect.top));
        button.insert(QStringLiteral("width"), static_cast<int>(rect.right - rect.left));
        button.insert(QStringLiteral("height"), static_cast<int>(rect.bottom - rect.top));
        button.insert(QStringLiteral("label"), QStringLiteral("Cancel"));
        button.insert(QStringLiteral("pressed"), menuWnd->IsCancelPressed());
        buttons.push_back(button);
    }
    state->setNpcMenuButtonsData(buttons);
}

void PopulateSayDialogState(QtUiState* state, QtUiRowCache& cache)
{
    if (!state) {
        return;
    }

    const UISayDialogWnd* const dialogWnd = g_windowMgr.m_sayDialogWnd;
    const bool visible = IsGameplayWindowVisible(state, dialogWnd);
    state->setSayDialogVisible(visible);
    state->setSayDialogAboveChat(visible && g_windowMgr.IsSayDialogAboveChat());
    if (!visible) {
        state->setSayDialogGeometry(0, 0, 0, 0);
        state->setSayDialogText(QString());
        state->setSayDialogAction(false, QString(), false, false);
        state->setSayDialogActionButton(QVariantMap{});
        state->setSayDialogScroll({});
        return;
    }

    state->setSayDialogGeometry(dialogWnd->m_x, dialogWnd->m_y, dialogWnd->m_w, dialogWnd->m_h);
    auto text = dialogWnd->GetVisibleText();
    if (cache.dialogHtml.isNull() || text != cache.dialogText) {
        cache.dialogHtml = NpcColorCodesToHtml(text);
        cache.dialogText = std::move(text);
    }
    state->setSayDialogText(cache.dialogHtml);
    state->setSayDialogAction(
        dialogWnd->HasActionButton(),
        dialogWnd->IsNextAction() ? QStringLiteral("Next") : QStringLiteral("Close"),
        dialogWnd->IsHoveringAction(),
        dialogWnd->IsPressingAction());
    QVariantMap actionButton;
    RECT actionRect{};
    if (dialogWnd->GetActionRectForQt(&actionRect)) {
        actionButton.insert(QStringLiteral("x"), static_cast<int>(actionRect.left));
        actionButton.insert(QStringLiteral("y"), static_cast<int>(actionRect.top));
        actionButton.insert(QStringLiteral("width"), static_cast<int>(actionRect.right - actionRect.left));
        actionButton.insert(QStringLiteral("height"), static_cast<int>(actionRect.bottom - actionRect.top));
        actionButton.insert(QStringLiteral("label"), dialogWnd->IsNextAction() ? QStringLiteral("Next") : QStringLiteral("Close"));
        actionButton.insert(QStringLiteral("hovered"), dialogWnd->IsHoveringAction());
        actionButton.insert(QStringLiteral("pressed"), dialogWnd->IsPressingAction());
        actionButton.insert(QStringLiteral("visible"), dialogWnd->HasActionButton());
    }
    state->setSayDialogActionButton(actionButton);
    const auto bar = dialogWnd->GetScrollBar();
    QVariantMap scroll;
    if (bar.maximum > 0) {
        const RECT rail = dialogWnd->GetScrollRect();
        const auto parts = ro::chat::ScrollLayout(rail, bar);
        const auto localRect = [dialogWnd](RECT rect) -> QVariantMap {
            return {
                {"x", static_cast<int>(rect.left - dialogWnd->m_x)},
                {"y", static_cast<int>(rect.top - dialogWnd->m_y)},
                {"width", static_cast<int>(rect.right - rect.left)},
                {"height", static_cast<int>(rect.bottom - rect.top)}
            };
        };
        scroll = {{"track", localRect(rail)}, {"thumb", localRect(parts.thumb)},
            {"up", localRect(parts.up)}, {"down", localRect(parts.down)}};
    }
    state->setSayDialogScroll(scroll);
}

void PopulateNpcInputState(QtUiState* state)
{
    if (!state) {
        return;
    }

    const UINpcInputWnd* const inputWnd = g_windowMgr.m_npcInputWnd;
    const bool visible = IsGameplayWindowVisible(state, inputWnd);
    state->setNpcInputVisible(visible);
    if (!visible) {
        state->setNpcInputGeometry(0, 0, 0, 0);
        state->setNpcInputText(QString(), QString());
        state->setNpcInputButtons(false, false);
        state->setNpcInputButtonsData(QVariantList{});
        return;
    }

    state->setNpcInputGeometry(inputWnd->m_x, inputWnd->m_y, inputWnd->m_w, inputWnd->m_h);
    state->setNpcInputText(
        ToQString(inputWnd->GetDialogLabel()),
        QString::fromUtf8(inputWnd->GetInputText()),
        ToQString(inputWnd->GetInputPlaceholder()),
        FieldCursorIndex(inputWnd->GetInputText(), inputWnd->GetEditCtrl() ? int(inputWnd->GetEditCtrl()->CursorByte()) : -1));
    state->setNpcInputButtons(inputWnd->IsOkPressed(), inputWnd->IsCancelPressed());

    QVariantList buttons;
    RECT rect{};
    if (inputWnd->GetOkRectForQt(&rect)) {
        QVariantMap button;
        button.insert(QStringLiteral("x"), static_cast<int>(rect.left));
        button.insert(QStringLiteral("y"), static_cast<int>(rect.top));
        button.insert(QStringLiteral("width"), static_cast<int>(rect.right - rect.left));
        button.insert(QStringLiteral("height"), static_cast<int>(rect.bottom - rect.top));
        button.insert(QStringLiteral("label"), QStringLiteral("OK"));
        button.insert(QStringLiteral("pressed"), inputWnd->IsOkPressed());
        buttons.push_back(button);
    }
    if (inputWnd->GetCancelRectForQt(&rect)) {
        QVariantMap button;
        button.insert(QStringLiteral("x"), static_cast<int>(rect.left));
        button.insert(QStringLiteral("y"), static_cast<int>(rect.top));
        button.insert(QStringLiteral("width"), static_cast<int>(rect.right - rect.left));
        button.insert(QStringLiteral("height"), static_cast<int>(rect.bottom - rect.top));
        button.insert(QStringLiteral("label"), QStringLiteral("Cancel"));
        button.insert(QStringLiteral("pressed"), inputWnd->IsCancelPressed());
        buttons.push_back(button);
    }
    state->setNpcInputButtonsData(buttons);
}

void PopulateChooseMenuState(QtUiState* state)
{
    if (!state) {
        return;
    }

    UIChooseWnd* const chooseWnd = g_windowMgr.m_chooseWnd;
    const bool visible = IsGameplayWindowVisible(state, chooseWnd);
    state->setChooseMenuVisible(visible);
    if (!visible) {
        state->setChooseMenuGeometry(0, 0, 0, 0);
        state->setChooseMenuSelectedIndex(-1);
        state->setChooseMenuPressedIndex(-1);
        state->setChooseMenuOptions(QVariantList{});
        return;
    }

    chooseWnd->RefreshRecoveryOption();
    state->setChooseMenuGeometry(chooseWnd->m_x, chooseWnd->m_y, chooseWnd->m_w, chooseWnd->m_h);
    state->setChooseMenuSelectedIndex(chooseWnd->GetSelectedIndex());
    state->setChooseMenuPressedIndex(chooseWnd->GetPressedIndex());

    QVariantList options;
    const int optionCount = chooseWnd->GetEntryCount();
    options.reserve(optionCount);
    for (int index = 0; index < optionCount; ++index) {
        options.push_back(ToQString(chooseWnd->GetEntryLabelForQt(index)));
    }
    state->setChooseMenuOptions(options);
}

void PopulateItemShopState(QtUiState* state, const WindowLayers& layers)
{
    if (!state) {
        return;
    }

    const UIItemShopWnd* const shopWnd = g_windowMgr.m_itemShopWnd;
    const bool visible = IsGameplayWindowVisible(state, shopWnd);
    if (!visible && !state->itemShopVisible()) return;
    state->setItemShopVisible(visible);
    if (!visible) {
        state->setItemShopGeometry(0, 0, 0, 0);
        state->setItemShopTitle(QString());
        state->setItemShopData(QVariantMap{});
        state->setItemShopRows(QVariantList{});
        return;
    }

    state->setItemShopGeometry(shopWnd->m_x, shopWnd->m_y, shopWnd->m_w, shopWnd->m_h);
    const bool sellMode = g_session.m_shopMode == NpcShopMode::Sell;
    const QString shopTitle = sellMode
        ? QStringLiteral("Sellable Items")
        : QStringLiteral("Shop Items");
    state->setItemShopTitle(shopTitle);

    QVariantMap shopData;
    shopData.insert(QStringLiteral("rowHeight"), shopui::kRowHeight);
    shopData.insert(QStringLiteral("listTop"), shopui::kListTop);
    shopData.insert(QStringLiteral("layer"), layers.relative(shopWnd));
    shopData.insert(QStringLiteral("title"), shopTitle);
    shopData.insert(QStringLiteral("nameLabel"), QStringLiteral("Item"));
    shopData.insert(QStringLiteral("quantityLabel"), QStringLiteral("Qty"));
    shopData.insert(QStringLiteral("priceLabel"), QStringLiteral("Price"));
    shopData.insert(QStringLiteral("showQuantity"), sellMode);
    shopData.insert(QStringLiteral("listBottomMargin"), shopui::kCatalogFooter);
    if (sellMode) {
        const RECT box = shopWnd->WholeStackRect();
        shopData.insert(QStringLiteral("wholeStack"), g_windowMgr.m_isDragAll != 0);
        shopData.insert(QStringLiteral("stackPressed"), shopWnd->WholeStackPressed());
        shopData.insert(QStringLiteral("stackX"), static_cast<int>(box.left - shopWnd->m_x));
        shopData.insert(QStringLiteral("stackY"), static_cast<int>(box.top - shopWnd->m_y));
        shopData.insert(QStringLiteral("stackWidth"), static_cast<int>(box.right - box.left));
        shopData.insert(QStringLiteral("stackHeight"), static_cast<int>(box.bottom - box.top));
    }
    state->setItemShopData(shopData);

    QVariantList rows;
    const auto visibleRows = shopWnd->GetVisibleCatalogRows();
    rows.reserve(visibleRows.size());
    for (const auto& visibleRow : visibleRows) {
        const int rowIndex = visibleRow.sourceIndex;
        const NPC_SHOP_ROW& row = g_session.m_shopRows[static_cast<size_t>(rowIndex)];
        QVariantMap entry;
        entry.insert(QStringLiteral("name"), ToQString(shopui::GetItemDisplayName(row.itemInfo)));
        entry.insert(QStringLiteral("itemId"), row.itemInfo.GetItemId());
        entry.insert(QStringLiteral("identified"), row.itemInfo.m_isIdentified != 0);
        entry.insert(QStringLiteral("quantity"), visibleRow.quantity);
        entry.insert(QStringLiteral("price"), QString::number(g_session.GetNpcShopUnitPrice(row)));
        entry.insert(QStringLiteral("selected"), g_session.m_shopSelectedSourceRow == rowIndex);
        entry.insert(QStringLiteral("hover"), shopWnd->GetHoverRow() == rowIndex);
        rows.push_back(entry);
    }
    state->setItemShopRows(rows);
}

void PopulateItemPurchaseState(QtUiState* state, const WindowLayers& layers)
{
    if (!state) {
        return;
    }

    const UIItemPurchaseWnd* const purchaseWnd = g_windowMgr.m_itemPurchaseWnd;
    const bool visible = IsGameplayWindowVisible(state, purchaseWnd);
    if (!visible && !state->itemPurchaseVisible()) return;
    state->setItemPurchaseVisible(visible);
    if (!visible) {
        state->setItemPurchaseGeometry(0, 0, 0, 0);
        state->setItemPurchaseTotal(QStringLiteral("0"));
        state->setItemPurchaseData(QVariantMap{});
        state->setItemPurchaseRows(QVariantList{});
        state->setItemPurchaseButtons(QVariantList{});
        return;
    }

    state->setItemPurchaseGeometry(purchaseWnd->m_x, purchaseWnd->m_y, purchaseWnd->m_w, purchaseWnd->m_h);
    state->setItemPurchaseTotal(QString::number(g_session.m_shopDealTotal));
    QVariantMap purchaseData;
    purchaseData.insert(QStringLiteral("rowHeight"), shopui::kRowHeight);
    purchaseData.insert(QStringLiteral("listTop"), shopui::kListTop);
    purchaseData.insert(QStringLiteral("layer"), layers.relative(purchaseWnd));
    purchaseData.insert(QStringLiteral("title"), QStringLiteral("Purchase"));
    purchaseData.insert(QStringLiteral("nameLabel"), QStringLiteral("Item"));
    purchaseData.insert(QStringLiteral("quantityLabel"), QStringLiteral("Qty"));
    purchaseData.insert(QStringLiteral("amountLabel"), QStringLiteral("Cost"));
    purchaseData.insert(QStringLiteral("totalLabel"), QStringLiteral("Total"));
    const auto footer = purchaseWnd->GetFooterLayout();
    purchaseData.insert(QStringLiteral("listBottomMargin"), footer.listBottomMargin);
    purchaseData.insert(QStringLiteral("totalTop"), footer.totalTop);
    purchaseData.insert(QStringLiteral("balanceTop"), footer.balanceTop);
    if (g_session.m_shopUsesCash) {
        purchaseData.insert(QStringLiteral("balanceLabel"),
            QStringLiteral("Cash %1  Kafra %2").arg(g_session.m_cashShopPoints).arg(g_session.m_kafraShopPoints));
    }
    state->setItemPurchaseData(purchaseData);

    QVariantList rows;
    const int startRow = purchaseWnd->GetViewOffset();
    const int endRow = (std::min)(
        static_cast<int>(g_session.m_shopDealRows.size()),
        startRow + purchaseWnd->GetVisibleRowCountForQt());
    rows.reserve((std::max)(0, endRow - startRow));
    for (int rowIndex = startRow; rowIndex < endRow; ++rowIndex) {
        const NPC_SHOP_DEAL_ROW& row = g_session.m_shopDealRows[static_cast<size_t>(rowIndex)];
        QVariantMap entry;
        entry.insert(QStringLiteral("name"), ToQString(shopui::GetItemDisplayName(row.itemInfo)));
        entry.insert(QStringLiteral("itemId"), row.itemInfo.GetItemId());
        entry.insert(QStringLiteral("identified"), row.itemInfo.m_isIdentified != 0);
        entry.insert(QStringLiteral("quantity"), row.quantity);
        entry.insert(QStringLiteral("cost"), QString::number(static_cast<unsigned long long>(row.unitPrice) * row.quantity));
        entry.insert(QStringLiteral("selected"), g_session.m_shopSelectedDealRow == rowIndex);
        entry.insert(QStringLiteral("hover"), purchaseWnd->GetHoverRow() == rowIndex);
        rows.push_back(entry);
    }
    state->setItemPurchaseRows(rows);

    QVariantList buttons;
    struct ButtonSpec {
        int id;
        const char* label;
    };
    const ButtonSpec specs[] = {
        { 2, "Buy" },
        { 3, "Cancel" },
    };
    for (const ButtonSpec& spec : specs) {
        QVariantMap button;
        RECT rect{};
        if (purchaseWnd->GetButtonRectForQt(spec.id, &rect)) {
            button.insert(QStringLiteral("x"), static_cast<int>(rect.left));
            button.insert(QStringLiteral("y"), static_cast<int>(rect.top));
            button.insert(QStringLiteral("width"), static_cast<int>(rect.right - rect.left));
            button.insert(QStringLiteral("height"), static_cast<int>(rect.bottom - rect.top));
        }
        button.insert(QStringLiteral("label"), ToQString(spec.label));
        button.insert(QStringLiteral("hot"), purchaseWnd->GetHoverButton() == spec.id);
        button.insert(QStringLiteral("pressed"), purchaseWnd->GetPressedButton() == spec.id);
        buttons.push_back(button);
    }
    state->setItemPurchaseButtons(buttons);
}

void PopulateItemSellState(QtUiState* state, const WindowLayers& layers)
{
    if (!state) {
        return;
    }

    const UIItemSellWnd* const sellWnd = g_windowMgr.m_itemSellWnd;
    const bool visible = IsGameplayWindowVisible(state, sellWnd);
    if (!visible && !state->itemSellVisible()) return;
    state->setItemSellVisible(visible);
    if (!visible) {
        state->setItemSellGeometry(0, 0, 0, 0);
        state->setItemSellTotal(QStringLiteral("0"));
        state->setItemSellData(QVariantMap{});
        state->setItemSellRows(QVariantList{});
        state->setItemSellButtons(QVariantList{});
        return;
    }

    state->setItemSellGeometry(sellWnd->m_x, sellWnd->m_y, sellWnd->m_w, sellWnd->m_h);
    const auto cappedPayout = g_session.GetNpcShopCappedSellPayout();
    state->setItemSellTotal(QString::number(cappedPayout.value_or(g_session.m_shopDealTotal)));
    QVariantMap sellData;
    sellData.insert(QStringLiteral("rowHeight"), shopui::kRowHeight);
    sellData.insert(QStringLiteral("listTop"), shopui::kListTop);
    sellData.insert(QStringLiteral("layer"), layers.relative(sellWnd));
    sellData.insert(QStringLiteral("title"), QStringLiteral("Sell"));
    sellData.insert(QStringLiteral("nameLabel"), QStringLiteral("Item"));
    sellData.insert(QStringLiteral("quantityLabel"), QStringLiteral("Qty"));
    sellData.insert(QStringLiteral("amountLabel"), QStringLiteral("Gain"));
    sellData.insert(QStringLiteral("totalLabel"), cappedPayout ? QStringLiteral("Payout (cap)") : QStringLiteral("Total"));
    sellData.insert(QStringLiteral("listBottomMargin"), shopui::kCartFooter);
    sellData.insert(QStringLiteral("totalTop"), sellWnd->m_h - 60);
    sellData.insert(QStringLiteral("wholeStack"), g_windowMgr.m_isDragAll != 0);
    state->setItemSellData(sellData);

    QVariantList rows;
    const int startRow = sellWnd->GetViewOffset();
    const int endRow = (std::min)(
        static_cast<int>(g_session.m_shopDealRows.size()),
        startRow + sellWnd->GetVisibleRowCountForQt());
    rows.reserve((std::max)(0, endRow - startRow));
    for (int rowIndex = startRow; rowIndex < endRow; ++rowIndex) {
        const NPC_SHOP_DEAL_ROW& row = g_session.m_shopDealRows[static_cast<size_t>(rowIndex)];
        QVariantMap entry;
        entry.insert(QStringLiteral("name"), ToQString(shopui::GetItemDisplayName(row.itemInfo)));
        entry.insert(QStringLiteral("itemId"), row.itemInfo.GetItemId());
        entry.insert(QStringLiteral("identified"), row.itemInfo.m_isIdentified != 0);
        entry.insert(QStringLiteral("quantity"), row.quantity);
        entry.insert(QStringLiteral("gain"), QString::number(static_cast<unsigned long long>(row.unitPrice) * row.quantity));
        entry.insert(QStringLiteral("selected"), g_session.m_shopSelectedDealRow == rowIndex);
        entry.insert(QStringLiteral("hover"), sellWnd->GetHoverRow() == rowIndex);
        rows.push_back(entry);
    }
    state->setItemSellRows(rows);

    QVariantList buttons;
    struct ButtonSpec {
        int id;
        const char* label;
    };
    const ButtonSpec specs[] = {
        { 2, "Sell" },
        { 3, "Cancel" },
    };
    for (const ButtonSpec& spec : specs) {
        QVariantMap button;
        RECT rect{};
        if (sellWnd->GetButtonRectForQt(spec.id, &rect)) {
            button.insert(QStringLiteral("x"), static_cast<int>(rect.left));
            button.insert(QStringLiteral("y"), static_cast<int>(rect.top));
            button.insert(QStringLiteral("width"), static_cast<int>(rect.right - rect.left));
            button.insert(QStringLiteral("height"), static_cast<int>(rect.bottom - rect.top));
        }
        button.insert(QStringLiteral("label"), ToQString(spec.label));
        button.insert(QStringLiteral("hot"), sellWnd->GetHoverButton() == spec.id);
        button.insert(QStringLiteral("pressed"), sellWnd->GetPressedButton() == spec.id);
        buttons.push_back(button);
    }
    state->setItemSellButtons(buttons);
}

void PopulateShortCutState(QtUiState* state, QtUiRowCache& cache)
{
    if (!state) {
        return;
    }

    const UIShortCutWnd* const shortCutWnd = g_windowMgr.m_shortCutWnd;
    const bool visible = IsGameplayWindowVisible(state, shortCutWnd);
    state->setShortCutVisible(visible);
    if (!visible) {
        state->setShortCutGeometry(0, 0, 0, 0);
        state->setShortCutPage(0);
        state->setShortCutRows(1);
        state->setShortCutHoverSlot(-1);
        state->setShortCutSlots(QVariantList{});
        return;
    }

    state->setShortCutGeometry(shortCutWnd->m_x, shortCutWnd->m_y, shortCutWnd->m_w, shortCutWnd->m_h);
    state->setShortCutPage(g_session.GetShortcutPage() + 1);
    state->setShortCutRows(shortCutWnd->GetVisibleRowCount());
    state->setShortCutHoverSlot(shortCutWnd->GetHoverSlot());

    const bool initialize = cache.shortcutValues.isEmpty();
    if (initialize) cache.shortcutValues.reserve(kShortcutSlotCount);
    for (int i = 0; i < kShortcutSlotCount; ++i) {
        const auto* slot = g_session.GetShortcutSlotByAbsoluteIndex(i);
        const unsigned id = slot ? slot->id : 0;
        const bool skill = id && slot->isSkill;
        const auto* learned = skill ? g_session.GetSkillItemBySkillId(static_cast<int>(id)) : nullptr;
        int count = id ? slot->count : 0;
        if (skill)
            count = learned && learned->level > 0 ? std::clamp(count > 0 ? count : learned->level, 1, learned->level) : 0;

        // Names and levels may arrive independently of the shortcut packet.
        const auto label = ResolveShortcutSlotLabel(slot, learned);
        const bool hovered = shortCutWnd->GetHoverSlot() == i;
        auto& old = cache.shortcut[i];
        if (!initialize && old.id == id && old.skill == skill && old.count == count
            && old.hovered == hovered && old.label == label) continue;

        old = {id, count, skill, hovered, label};
        QVariantMap entry;
        entry.insert(QStringLiteral("index"), i);
        entry.insert(QStringLiteral("row"), i / kShortcutSlotsPerPage);
        entry.insert(QStringLiteral("column"), i % kShortcutSlotsPerPage);
        entry.insert(QStringLiteral("hover"), hovered);
        entry.insert(QStringLiteral("occupied"), id != 0);
        entry.insert(QStringLiteral("isSkill"), skill);
        entry.insert(QStringLiteral("skillId"), skill ? static_cast<int>(id) : 0);
        entry.insert(QStringLiteral("itemId"), skill ? 0u : id);
        entry.insert(QStringLiteral("label"), label);
        entry.insert(QStringLiteral("count"), count);
        if (initialize) cache.shortcutValues.push_back(entry);
        else cache.shortcutValues[i] = entry;
    }
    state->setShortCutSlots(cache.shortcutValues);
}

template<bool Menu = false, class Button>
const QVariantList& ConvertButtons(ConvertedRows<Button>& cache, const std::vector<Button>& rows)
{
    const auto equal = [](const Button& a, const Button& b) {
        if (a.id != b.id || a.x != b.x || a.y != b.y || a.width != b.width
            || a.height != b.height || a.label != b.label || a.visible != b.visible) return false;
        if constexpr (std::is_same_v<Button, UIEquipWnd::QtButtonDisplay>) return a.icon == b.icon;
        else if constexpr (std::is_same_v<Button, UIBasicInfoWnd::QtButtonDisplay>)
            return a.hovered == b.hovered && a.pressed == b.pressed && (!Menu || a.icon == b.icon);
        else return a.active == b.active;
    };
    return cache.get(rows, equal, [](const Button& b) {
        QVariantMap result{{QStringLiteral("id"), b.id}, {QStringLiteral("x"), b.x},
            {QStringLiteral("y"), b.y}, {QStringLiteral("width"), b.width},
            {QStringLiteral("height"), b.height}, {QStringLiteral("label"), ToQString(b.label)},
            {QStringLiteral("visible"), b.visible}};
        if constexpr (std::is_same_v<Button, UIEquipWnd::QtButtonDisplay>)
            result.insert(QStringLiteral("icon"), ToQString(b.icon));
        else if constexpr (std::is_same_v<Button, UIBasicInfoWnd::QtButtonDisplay>) {
            if constexpr (Menu) result.insert(QStringLiteral("icon"), ToQString(b.icon));
            result.insert(QStringLiteral("hovered"), b.hovered);
            result.insert(QStringLiteral("pressed"), b.pressed);
        } else result.insert(QStringLiteral("active"), b.active);
        return result;
    });
}

template<bool Menu = false, class Button, class Read>
const QVariantList& WindowButtons(ButtonRows<Button>& cache, int count, Read read)
{
    auto& rows = cache.scratch;
    rows.clear();
    rows.reserve(count);
    for (int i = 0; i < count; ++i) {
        if (!read(i, &rows.emplace_back())) rows.pop_back();
    }
    return ConvertButtons<Menu>(cache, rows);
}

void PopulateBasicInfoState(QtUiState* state, QtUiRowCache& cache)
{
    if (!state) {
        return;
    }

    const UIBasicInfoWnd* const basicInfoWnd = g_windowMgr.m_basicInfoWnd;
    const bool visible = IsGameplayWindowVisible(state, basicInfoWnd);
    if (!visible && !state->basicInfoVisible()) return;
    state->setBasicInfoVisible(visible);
    if (!visible) {
        state->setBasicInfoGeometry(0, 0, 0, 0);
        state->setBasicInfoMini(false);
        state->setBasicInfoData(QVariantMap{});
        return;
    }

    state->setBasicInfoGeometry(basicInfoWnd->m_x, basicInfoWnd->m_y, basicInfoWnd->m_w, basicInfoWnd->m_h);
    state->setBasicInfoMini(basicInfoWnd->IsMiniMode());

    UIBasicInfoWnd::DisplayData display{};
    QVariantMap data;
    if (basicInfoWnd->GetDisplayDataForQt(&display)) {
        const auto& systemButtons = WindowButtons(cache.basicButtons, basicInfoWnd->GetQtSystemButtonCount(),
            [&](int i, auto* out) { return basicInfoWnd->GetQtSystemButtonDisplayForQt(i, out); });
        const auto& menuButtons = WindowButtons<true>(cache.basicMenu, basicInfoWnd->GetQtMenuButtonCount(),
            [&](int i, auto* out) { return basicInfoWnd->GetQtMenuButtonDisplayForQt(i, out); });
        // Keep polling the live vitals and buttons, but skip text formatting
        // and QVariant construction while the published display is unchanged.
        const auto& old = cache.basicInfo;
        const auto& published = state->basicInfoData();
        if (!published.isEmpty() && old.name == display.name && old.jobName == display.jobName
            && old.level == display.level && old.jobLevel == display.jobLevel
            && old.hp == display.hp && old.maxHp == display.maxHp
            && old.sp == display.sp && old.maxSp == display.maxSp
            && old.money == display.money && old.weight == display.weight && old.maxWeight == display.maxWeight
            && old.expPercent == display.expPercent && old.jobExpPercent == display.jobExpPercent
            && published.value(QStringLiteral("systemButtons")).toList() == systemButtons
            && published.value(QStringLiteral("menuButtons")).toList() == menuButtons) return;

        const QString jobName = ToQString(display.jobName);
        data.insert(QStringLiteral("name"), ToQString(display.name));
        data.insert(QStringLiteral("jobName"), jobName);
        data.insert(QStringLiteral("level"), display.level);
        data.insert(QStringLiteral("jobLevel"), display.jobLevel);
        data.insert(QStringLiteral("hp"), display.hp);
        data.insert(QStringLiteral("maxHp"), display.maxHp);
        data.insert(QStringLiteral("sp"), display.sp);
        data.insert(QStringLiteral("maxSp"), display.maxSp);
        data.insert(QStringLiteral("money"), display.money);
        data.insert(QStringLiteral("weight"), display.weight);
        data.insert(QStringLiteral("maxWeight"), display.maxWeight);
        data.insert(QStringLiteral("expPercent"), display.expPercent);
        data.insert(QStringLiteral("jobExpPercent"), display.jobExpPercent);
        data.insert(QStringLiteral("miniHeaderText"), FormatBasicInfoMiniHeaderText(display.level, jobName, display.expPercent));
        data.insert(QStringLiteral("miniStatusText"),
            FormatBasicInfoMiniStatusText(display.hp, display.maxHp, display.sp, display.maxSp, display.money));
        data.insert(QStringLiteral("hpText"), FormatBasicGaugeText("HP", display.hp, display.maxHp));
        data.insert(QStringLiteral("spText"), FormatBasicGaugeText("SP", display.sp, display.maxSp));
        data.insert(QStringLiteral("baseLevelText"), FormatBasicLevelText("Base Lv.", display.level));
        data.insert(QStringLiteral("jobLevelText"), FormatBasicLevelText("Job Lv.", display.jobLevel));
        data.insert(QStringLiteral("weightText"),
            QStringLiteral("Weight : %1 / %2").arg(display.weight).arg(display.maxWeight));
        data.insert(QStringLiteral("moneyText"),
            QStringLiteral("Zeny : %1").arg(FormatGroupedNumber(display.money)));

        data.insert(QStringLiteral("systemButtons"), systemButtons);
        data.insert(QStringLiteral("menuButtons"), menuButtons);
        cache.basicInfo = std::move(display);
    }
    state->setBasicInfoData(data);
}

void PopulateStatusState(QtUiState* state, QtUiRowCache& cache)
{
    if (!state) {
        return;
    }

    const UIStatusWnd* const statusWnd = g_windowMgr.m_statusWnd;
    const bool visible = IsGameplayWindowVisible(state, statusWnd);
    if (!visible && !state->statusVisible()) return;
    state->setStatusVisible(visible);
    if (!visible) {
        state->setStatusGeometry(0, 0, 0, 0);
        state->setStatusMini(false);
        state->setStatusData(QVariantMap{});
        return;
    }

    state->setStatusGeometry(statusWnd->m_x, statusWnd->m_y, statusWnd->m_w, statusWnd->m_h);
    state->setStatusMini(statusWnd->IsMiniMode());

    UIStatusWnd::DisplayData display{};
    QVariantMap data;
    if (statusWnd->GetDisplayDataForQt(&display)) {
        static const char* const kLabels[] = { "STR", "AGI", "VIT", "INT", "DEX", "LUK" };

        auto& stats = cache.statRows;
        stats.clear();
        for (int i = 0; i < 6; ++i) {
            stats.push_back({i, display.baseStats[i], display.plusStats[i], display.statCosts[i], false, {}});
            auto& stat = stats.back();
            stat.hasButton = statusWnd->GetQtIncrementButtonDisplayForQt(i, &stat.button, display);
        }
        const auto sameStat = [](const auto& a, const auto& b) {
            return a.index == b.index && a.base == b.base && a.bonus == b.bonus && a.cost == b.cost
                && a.hasButton == b.hasButton && a.button.visible == b.button.visible && a.button.active == b.button.active
                && a.button.x == b.button.x && a.button.y == b.button.y && a.button.width == b.button.width
                && a.button.height == b.button.height && a.button.label == b.button.label;
        };
        data.insert(QStringLiteral("stats"), cache.stats.get(stats, sameStat, [](const auto& stat) {
            const auto& button = stat.button;
            QVariantMap row;
            row.insert(QStringLiteral("label"), QString::fromLatin1(kLabels[stat.index]));
            row.insert(QStringLiteral("value"), FormatBaseStatusText(stat.base, stat.bonus));
            row.insert(QStringLiteral("cost"), stat.cost);
            row.insert(QStringLiteral("base"), stat.base);
            row.insert(QStringLiteral("bonus"), stat.bonus);
            row.insert(QStringLiteral("rowY"), statusLayout::rowY(stat.index));
            row.insert(QStringLiteral("canIncrease"), stat.hasButton && button.visible && button.active);
            if (stat.hasButton) {
                row.insert(QStringLiteral("increaseX"), button.x);
                row.insert(QStringLiteral("increaseY"), button.y);
                row.insert(QStringLiteral("increaseWidth"), button.width);
                row.insert(QStringLiteral("increaseHeight"), button.height);
                row.insert(QStringLiteral("increaseLabel"), ToQString(button.label));
            }
            return row;
        }));
        data.insert(QStringLiteral("systemButtons"), WindowButtons(cache.statusButtons, statusWnd->GetQtSystemButtonCount(),
            [&](int i, auto* out) { return statusWnd->GetQtSystemButtonDisplayForQt(i, out); }));

        data.insert(QStringLiteral("title"), QStringLiteral("Status"));
        data.insert(QStringLiteral("attackText"), FormatCompositeStatusText(display.attack, display.refineAttack));
        data.insert(QStringLiteral("matkText"), FormatMatkStatusText(display.matkMin, display.matkMax));
        data.insert(QStringLiteral("hit"), display.hit);
        data.insert(QStringLiteral("critical"), display.critical);
        data.insert(QStringLiteral("statusPoint"), display.statusPoint);
        data.insert(QStringLiteral("itemDefText"), FormatCompositeStatusText(display.itemDef, display.plusDef));
        data.insert(QStringLiteral("itemMdefText"), FormatCompositeStatusText(display.itemMdef, display.plusMdef));
        data.insert(QStringLiteral("fleeText"), FormatCompositeStatusText(display.flee, display.plusFlee));
        data.insert(QStringLiteral("aspdText"), FormatCompositeStatusText(display.aspd, display.plusAspd));
        data.insert(QStringLiteral("miniPointsText"), QStringLiteral("Points %1").arg(display.statusPoint));
        data.insert(QStringLiteral("attackLine"), QStringLiteral("Atk  %1").arg(data.value(QStringLiteral("attackText")).toString()));
        data.insert(QStringLiteral("matkLine"), QStringLiteral("Matk %1").arg(data.value(QStringLiteral("matkText")).toString()));
        data.insert(QStringLiteral("hitLine"), QStringLiteral("Hit   %1").arg(display.hit));
        data.insert(QStringLiteral("critLine"), QStringLiteral("Crit  %1").arg(display.critical));
        data.insert(QStringLiteral("pointsLine"), QStringLiteral("Pts %1").arg(display.statusPoint));
        data.insert(QStringLiteral("defLine"), QStringLiteral("Def   %1").arg(data.value(QStringLiteral("itemDefText")).toString()));
        data.insert(QStringLiteral("mdefLine"), QStringLiteral("Mdef %1").arg(data.value(QStringLiteral("itemMdefText")).toString()));
        data.insert(QStringLiteral("fleeLine"), QStringLiteral("Flee  %1").arg(data.value(QStringLiteral("fleeText")).toString()));
        data.insert(QStringLiteral("aspdLine"), QStringLiteral("Aspd %1").arg(data.value(QStringLiteral("aspdText")).toString()));
    }
    state->setStatusData(data);
}

QVariantMap RoomButtonData(const RoomSettingsButton& button, int status)
{
    const auto bounds=button.Bounds();const auto& bitmap=button.bitmaps[status];
    return QVariantMap{{"id",button.id},{"x",static_cast<int>(bounds.left)},{"y",static_cast<int>(bounds.top)},
        {"width",static_cast<int>(bounds.right-bounds.left)},{"height",static_cast<int>(bounds.bottom-bounds.top)},
        {"imageWidth",bitmap.width},{"imageHeight",bitmap.height},{"artwork",QString::fromStdString(button.uris[status])},
        {"pressed",status==2},{"hovered",status==1},{"label",button.id==118 || button.id==121?"OK":button.id==119 || button.id==122?"Cancel":button.id==135?"x":"v"}};
}

QVariantMap RoomMessageData(QtUiState* state, bool menu, const WindowLayers& layers)
{
    QVariantMap message;
    if(const auto* window=g_windowMgr.m_roomMessageBox){
        message={{"visible",menu ? window->m_show != 0 : IsGameplayWindowVisible(state,window)},{"layer",layers.relative(window)},
            {"x",window->m_x},{"y",window->m_y},{"width",window->m_w},{"height",window->m_h},
            {"text",ToQString(window->GetText())},{"messageId",window->GetMessageId()},
            {"bodyHeight",window->GetMessageBodyHeight()},
            {"hasCancel",window->HasCancel()},{"button",RoomButtonData(window->GetButton(),window->IsPressed()?2:0)},
            {"cancelButton",RoomButtonData(window->GetCancelButton(),window->IsCancelPressed()?2:0)}};
    }
    if (menu && !message.isEmpty()) {
        message.insert("loginError", true);
        message.insert("scrollOffset", g_windowMgr.m_roomMessageBox->ScrollOffset());
    }
    return message;
}

void PopulateChatAuxiliaryState(QtUiState* state, QtUiRowCache& cache)
{
    auto& chatUi = cache.chatUi;
    const auto chatLayer = [&](const UIWindow* window) { return cache.layers.relative(window); };
    auto& windows = cache.windowLayers;
    windows.insert(QStringLiteral("basic"), chatLayer(g_windowMgr.m_basicInfoWnd));
    windows.insert(QStringLiteral("status"), chatLayer(g_windowMgr.m_statusWnd));
    windows.insert(QStringLiteral("storage"), chatLayer(g_windowMgr.m_storageWnd));
    windows.insert(QStringLiteral("equip"), chatLayer(g_windowMgr.m_equipWnd));
    windows.insert(QStringLiteral("skills"), chatLayer(g_windowMgr.m_skillListWnd));
    windows.insert(QStringLiteral("guild"), chatLayer(g_windowMgr.m_guildWnd));
    windows.insert(QStringLiteral("shortcuts"), chatLayer(g_windowMgr.m_shortCutWnd));
    windows.insert(QStringLiteral("inventory"), chatLayer(g_windowMgr.m_itemWnd));
    windows.insert(QStringLiteral("party"), chatLayer(g_windowMgr.m_partyOptionWnd));
    windows.insert(QStringLiteral("invite"), chatLayer(g_windowMgr.m_joinPartyAcceptWnd));
    windows.insert(QStringLiteral("chooser"), chatLayer(g_windowMgr.m_chooseWnd));
    windows.insert(QStringLiteral("options"), chatLayer(g_windowMgr.m_optionWnd));
    windows.insert(QStringLiteral("identify"), chatLayer(g_windowMgr.m_itemIdentifyWnd));
    windows.insert(QStringLiteral("composition"), chatLayer(g_windowMgr.m_itemCompositionWnd));
    windows.insert(QStringLiteral("choice"), chatLayer(g_windowMgr.m_skillSelectWnd));
    windows.insert(QStringLiteral("dialog"), chatLayer(g_windowMgr.m_sayDialogWnd));
    windows.insert(QStringLiteral("shopChoice"), chatLayer(g_windowMgr.m_chooseSellBuyWnd));
    windows.insert(QStringLiteral("map"), chatLayer(g_windowMgr.m_roMapWnd));
    for (const auto& entry : g_windowMgr.m_commerceWindows)
        windows.insert(QString::fromStdString(entry.first), chatLayer(entry.second));
    chatUi.insert(QStringLiteral("windowLayers"), windows.finish());
    QVariantMap friendOptions;
    if(const auto* window=g_windowMgr.m_friendOptionWnd){
        QVariantList checks;
        for(int i=0;i<3;++i){const auto* row=window->GetCheckBox(i);const auto& bitmap=row->GetBitmap();checks.push_back(QVariantMap{
            {"x",row->m_x-window->m_x},{"y",row->m_y-window->m_y},{"width",row->m_w},{"height",row->m_h},{"label",ToQString(row->GetLabel())},
            {"checked",row->IsChecked()},{"artwork",QString::fromStdString(row->GetBitmapUri())},{"imageWidth",bitmap.width},{"imageHeight",bitmap.height}});}
        const auto* close=window->GetCloseButton();const int status=close->GetVisualState();const auto& bitmap=close->GetButton().bitmaps[status];
        friendOptions={{"visible",IsGameplayWindowVisible(state,window)},{"layer",chatLayer(window)},{"x",window->m_x},{"y",window->m_y},{"width",window->m_w},{"height",window->m_h},
            {"caption",ToQString(window->GetCaption())},{"checks",checks},{"close",QVariantMap{{"x",close->m_x-window->m_x},{"y",close->m_y-window->m_y},{"width",close->m_w},{"height",close->m_h},
                {"artwork",QString::fromStdString(close->GetButton().uris[status])},{"imageWidth",bitmap.width},{"imageHeight",bitmap.height},{"state",status}}}};
    }
    chatUi.insert(QStringLiteral("friendOptions"),friendOptions);
    QVariantMap autoMessage;
    if(const auto* window=g_windowMgr.m_autoMessageWnd){
        const auto& button=window->GetButton();const auto bounds=button.Bounds();const int status=window->GetButtonState();const auto& bitmap=button.bitmaps[status];
        autoMessage={{"visible",IsGameplayWindowVisible(state,window)},{"layer",chatLayer(window)},{"x",window->m_x},{"y",window->m_y},
            {"width",window->m_w},{"height",window->m_h},{"prompt",ToQString(window->GetPrompt())},{"focused",g_windowMgr.m_editWindow == window && !g_windowMgr.m_modalWindow},{"cursor",FieldCursorIndex(window->GetInputText(),window->GetInputCursor())},{"input",ToQString(window->GetInputText())},{"selected",window->IsSelected()},
            {"button",QVariantMap{{"x",button.x},{"y",button.y},{"width",static_cast<int>(bounds.right-bounds.left)},{"height",static_cast<int>(bounds.bottom-bounds.top)},
                {"artwork",QString::fromStdString(button.uris[status])},{"imageWidth",bitmap.width},{"imageHeight",bitmap.height},{"pressed",status==2}}}};
    }
    chatUi.insert(QStringLiteral("autoMessage"),autoMessage);
    QVariantMap tipData;
    if(const auto* window=dynamic_cast<UITipOfTheDayWnd*>(g_windowMgr.m_tipOfTheDayWnd)){
        QVariantList buttons,rows;const auto* viewer=window->GetViewer();const auto bar=viewer->GetScrollBar();
        QVariantList framePieces;
        for (const auto& piece : window->GetFramePieces()) {
            const auto& bounds = piece.bounds;
            framePieces.push_back(QVariantMap{{"x", int(bounds.left)}, {"y", int(bounds.top)},
                {"width", int(bounds.right - bounds.left)}, {"height", int(bounds.bottom - bounds.top)},
                {"artwork", piece.uri ? QString::fromStdString(*piece.uri) : QString{}}});
        }
        for(const auto* button:window->GetButtons()){const int status=button->GetVisualState();const auto& art=button->GetButton();const auto& bitmap=art.bitmaps[status];
            buttons.push_back(QVariantMap{{"id",button->m_id},{"x",button->m_x-window->m_x},{"y",button->m_y-window->m_y},
                {"width",button->m_w},{"height",button->m_h},{"label",ToQString(button->m_text)},{"state",status},
                {"artwork",QString::fromStdString(art.uris[status])},{"imageWidth",bitmap.width},{"imageHeight",bitmap.height}});}
        for(int i=viewer->GetOffset();i<static_cast<int>(viewer->GetRows().size()) && i<viewer->GetOffset()+bar.page;++i){QVariantList spans;
            for (const auto& span : viewer->GetRows()[i]) {
                spans.push_back(QVariantMap{{"text", ToQString(span.text)}, {"color", QString("#%1").arg(span.color, 6, 16, QChar('0'))},
                    {"blankAdvance", span.blankAdvance}, {"fontFamily", QString::fromLatin1(span.FontFamily())}});
            }
            rows.push_back(QVariantMap{{"spans",spans}});}
        const auto* check=window->GetStartupCheckBox();const auto& checkArt=check->GetBitmap();
        const auto rect=[](RECT r){return QVariantMap{{"x",int(r.left)},{"y",int(r.top)},{"width",int(r.right-r.left)},{"height",int(r.bottom-r.top)}};};
        const RECT rail{viewer->m_w-13,0,viewer->m_w,viewer->m_h};const auto layout=ro::chat::ScrollLayout(rail,bar);
        tipData={{"visible",IsGameplayWindowVisible(state,window)},{"layer",chatLayer(window)},{"x",window->m_x},{"y",window->m_y},{"width",window->m_w},{"height",window->m_h},
            {"framePieces", framePieces}, {"title", ToQString(window->GetTitle())},
            {"hasFrameArtwork", window->HasFrameArtwork()},
            {"titleFontFamily", QString::fromLatin1(TipTextSpan{{}, 0, 0, g_codePage}.FontFamily())},
            {"frameColor", QString("#%1").arg(window->GetFrameColor(), 6, 16, QChar('0'))},
            {"rows",rows},{"buttons",buttons},{"scroll",QVariantMap{{"visible",bar.maximum>0},{"track",rect(rail)},{"thumb",rect(layout.thumb)},{"up",rect(layout.up)},{"down",rect(layout.down)}}},
            {"check",QVariantMap{{"x",check->m_x-window->m_x},{"y",check->m_y-window->m_y},{"width",check->m_w},{"height",check->m_h},{"label",ToQString(check->GetLabel())},
                {"checked",check->IsChecked()},{"artwork",QString::fromStdString(check->GetBitmapUri())},{"imageWidth",checkArt.width},{"imageHeight",checkArt.height}}}};
    }
    chatUi.insert(QStringLiteral("tip"),tipData);
    QVariantMap commandList;
    if(const auto* window=dynamic_cast<const UICommandListWnd*>(g_windowMgr.m_commandListWnd)){
        QVariantList framePieces,rows,buttons;
        for(const auto& piece:window->GetFramePieces())
            framePieces.push_back(QVariantMap{{"x",piece.x},{"y",piece.y},{"width",piece.width},{"height",piece.height},{"phase",piece.phase},
                {"artwork",QString::fromStdString(piece.uri)}});
        for(const auto& row:window->GetVisibleRows())
            rows.push_back(QVariantMap{{"index",row.index},{"value",row.value},{"x",row.x},{"y",row.y},{"width",row.width},
                {"height",row.height},{"textOffset",row.textOffset},{"caption",ToQString(row.caption)},
                {"selected",row.selected},{"hasIndicator",row.hasIndicator},{"on",row.on}});
        const auto* tab=window->GetTab();
        const auto& tabBitmap=tab->GetBitmap();
        QVariantMap tabData{{"x",tab->m_x-window->m_x},{"y",tab->m_y-window->m_y},{"width",tab->m_w},{"height",tab->m_h},
            {"state",tab->m_state},
            {"artwork",QString::fromStdString(tab->GetBitmapUri())},{"imageWidth",tabBitmap.width},{"imageHeight",tabBitmap.height}};
        for(const auto* button:window->GetButtons())if(button){
            const int status=button->GetVisualState();const auto& art=button->GetButton();const auto& bitmap=art.bitmaps[status];
            buttons.push_back(QVariantMap{{"id",button->m_id},{"x",button->m_x-window->m_x},{"y",button->m_y-window->m_y},
                {"width",button->m_w},{"height",button->m_h},{"label",ToQString(button->m_text)},
                {"artwork",QString::fromStdString(art.uris[status])},{"imageWidth",bitmap.width},{"imageHeight",bitmap.height},{"state",status}});
        }
        const auto bar=window->GetScrollBar();
        const RECT rail{window->m_w-15,14,window->m_w-2,window->m_h-24};
        const auto layout=ro::chat::ScrollLayout(rail,bar);
        const auto rect=[](RECT r){return QVariantMap{{"x",int(r.left)},{"y",int(r.top)},
            {"width",int(r.right-r.left)},{"height",int(r.bottom-r.top)}};};
        const auto& indicatorOff=window->GetIndicatorBitmap(false);const auto& indicatorOn=window->GetIndicatorBitmap(true);
        commandList={{"visible",IsGameplayWindowVisible(state,window)},{"layer",chatLayer(window)},
            {"x",window->m_x},{"y",window->m_y},{"width",window->m_w},{"height",window->m_h},
            {"title",ToQString(window->GetTitle())},{"framePieces",framePieces},{"rows",rows},{"buttons",buttons},{"tab",tabData},
            {"indicatorOff",QString::fromStdString(window->GetIndicatorUri(false))},
            {"indicatorOffWidth",indicatorOff.width},{"indicatorOffHeight",indicatorOff.height},
            {"indicatorOn",QString::fromStdString(window->GetIndicatorUri(true))},
            {"indicatorOnWidth",indicatorOn.width},{"indicatorOnHeight",indicatorOn.height},
            {"scroll",QVariantMap{{"visible",bar.maximum>0},{"track",rect(rail)},{"thumb",rect(layout.thumb)},
                {"up",rect(layout.up)},{"down",rect(layout.down)}}}};
    }
    chatUi.insert(QStringLiteral("commandList"),commandList);
    const auto balloonData = [&](const UITransBalloonText* window, auto& balloon) -> QVariantMap {
        if (!window) return {};
        const auto rgb = window->GetFontColor() & 0xffffffu;
        if (balloon.rgb != rgb) {
            balloon.rgb = rgb;
            balloon.color = QStringLiteral("#%1").arg(static_cast<qulonglong>(rgb),6,16,QChar('0'));
        }
        auto& fields = balloon.fields;
        fields.insert(QStringLiteral("visible"), IsGameplayWindowVisible(state,window));
        fields.insert(QStringLiteral("layer"), chatLayer(window));
        fields.insert(QStringLiteral("x"), window->m_x);
        fields.insert(QStringLiteral("y"), window->m_y);
        fields.insert(QStringLiteral("width"), window->m_w);
        fields.insert(QStringLiteral("height"), window->m_h);
        fields.insert(QStringLiteral("lines"), balloon.lines.get(window->GetDisplayLines(), std::equal_to<>{},
            [](const auto& line) { return QString::fromUtf8(line.c_str()); }));
        fields.insert(QStringLiteral("lineHeight"), window->GetLineHeight());
        fields.insert(QStringLiteral("fontColor"), balloon.color);
        fields.insert(QStringLiteral("fontPixels"), window->GetFontPixels());
        fields.insert(QStringLiteral("transparent"), window->HasTransparentBackground());
        return fields.finish();
    };
    const auto* mode = g_modeMgr.GetCurrentMode();
    chatUi.insert(QStringLiteral("sourceHelp"), balloonData(mode ? mode->GetHelpBalloon() : nullptr, cache.help));
    const auto* game = g_modeMgr.GetCurrentGameMode();
    chatUi.insert(QStringLiteral("sourceBroadcast"), balloonData(game ? game->m_broadcastNotice : nullptr, cache.broadcast));
    QVariantList whisperWindows;
    const auto whisperRect=[](RECT r){return QVariantMap{{"x",static_cast<int>(r.left)},{"y",static_cast<int>(r.top)},
        {"width",static_cast<int>(r.right-r.left)},{"height",static_cast<int>(r.bottom-r.top)}};};
    for(const auto& entry:g_windowMgr.m_whisperWindows){
        const auto* window=entry.second;const auto layout=window->GetLayout();QVariantList rows;
        for(const auto& row:window->GetVisibleRows())rows.push_back(QVariantMap{{"text",ToQString(row.text)},{"color",QColor::fromRgb(row.color).name()}});
        whisperWindows.push_back(QVariantMap{{"name",ToQString(window->GetName())},{"title",ToQString(window->GetTitle())},
            {"visible",IsGameplayWindowVisible(state,window)},{"layer",chatLayer(window)},{"x",window->m_x},{"y",window->m_y},
            {"width",window->m_w},{"height",window->m_h},{"focused",g_windowMgr.m_editWindow == window && !g_windowMgr.m_modalWindow},{"cursor",FieldCursorIndex(window->GetInputText(),window->GetInputCursor())},{"input",ToQString(window->GetInputText())},{"rows",rows},
            {"history",whisperRect(layout.history)},{"edit",whisperRect(layout.edit)},{"close",whisperRect(layout.close)},
            {"resizer",whisperRect(layout.resizer)},{"scrollTrack",whisperRect(layout.track)},{"scrollThumb",whisperRect(layout.thumb)},
            {"scrollUp",whisperRect(layout.up)},{"scrollDown",whisperRect(layout.down)},{"scrollVisible",window->GetScrollModel().maximum>0}});
    }
    chatUi.insert(QStringLiteral("whisperWindows"),whisperWindows);
    QVariantMap roomMenu;
    if(const auto* menu=g_windowMgr.m_chatRoomMenuWnd){QVariantList rows;
        for(const auto& item:menu->GetItems())rows.push_back(QVariantMap{{"action",item.action},{"text",ToQString(item.label)}});
        roomMenu={{"visible",IsGameplayWindowVisible(state,menu)},{"layer",chatLayer(menu)},{"x",menu->m_x},{"y",menu->m_y},
            {"width",menu->m_w},{"height",menu->m_h},{"hover",menu->GetHoverIndex()},{"rows",rows},
            {"rowHeight",uiMetrics::menuRowHeight},{"padding",uiMetrics::menuPadding}};
    }
    chatUi.insert(QStringLiteral("roomMenu"),roomMenu);
    QVariantMap petInfo;
    if (auto* window = g_windowMgr.m_petInfoWnd) {
        QVariantList framePieces, texts, buttons;
        for (const auto& piece : window->GetFramePieces()) {
            framePieces.push_back(QVariantMap{{"x",piece.x},{"y",piece.y},
                {"width",piece.bitmap.width},{"height",piece.bitmap.height},
                {"artwork",QString::fromStdString(piece.uri)},{"phase",piece.phase}});
        }
        QVariantMap fields;
        for (const auto& row : window->GetDisplayTexts()) {
            if (row.field) fields.insert(QString::fromLatin1(row.field), ToQString(row.text));
            const COLORREF color = static_cast<COLORREF>(row.color);
            texts.push_back(QVariantMap{{"x",row.x},{"y",row.y},
                {"text",QString::fromUtf8(row.text.c_str())},
                {"color",QColor(GetRValue(color),GetGValue(color),GetBValue(color)).name()}});
        }
        for (const auto* button : window->GetButtons()) {
            if (!button) continue;
            const int status = button->GetVisualState();
            const auto& art = button->GetButton();
            const auto& bitmap = art.bitmaps[status];
            buttons.push_back(QVariantMap{{"id",button->m_id},
                {"x",button->m_x-window->m_x},{"y",button->m_y-window->m_y},
                {"width",button->m_w},{"height",button->m_h},
                {"artwork",QString::fromStdString(art.uris[status])},
                {"imageWidth",bitmap.width},{"imageHeight",bitmap.height},{"state",status},
                {"pressed",button->IsLogicallyPressed()},{"hovered",status==1},{"enabled",!button->m_isDisabled},
                {"label",button->m_id==135?QStringLiteral("X"):button->m_id==118?QStringLiteral("Rename"):QStringLiteral("▾")}});
        }
        const auto& portrait = window->GetPortrait();
        const UIEditCtrl* edit = window->GetNameEdit();
        const int editX = edit ? edit->m_x-window->m_x : -100;
        const int editY = edit ? edit->m_y-window->m_y : -100;
        const bool editVisible = edit && editX >= 0;
        const int job = g_session.m_petStatus.job;
        petInfo = QVariantMap{{"fields",fields},{"visible",IsGameplayWindowVisible(state,window)},
            {"layer",chatLayer(window)},
            {"x",window->m_x},{"y",window->m_y},{"width",window->m_w},{"height",window->m_h},
            {"framePieces",framePieces},{"texts",texts},{"buttons",buttons},
            {"portrait",QVariantMap{{"x",5},{"y",21},{"width",portrait.bitmap.width},{"height",portrait.bitmap.height},
                {"artwork",QString::fromStdString(portrait.uri)}}},
            {"commandBoxVisible",job>=1000 && job<=1985},{"commandBoxColor",QStringLiteral("#e6e6fa")},
            {"edit",QVariantMap{{"visible",editVisible},{"x",editX},
                {"y",editY},{"width",edit?edit->m_w:0},{"height",edit?edit->m_h:0},
                {"cursor",SourceCursorIndex(edit)},{"text",editVisible?QString::fromUtf8(window->GetEditDisplayText().c_str()):QString()},
                {"focused",edit && g_windowMgr.GetFocusedCompanionNameEdit()==edit}}}};
        if (auto* menu = window->GetCommandMenu()) {
            window->RefreshCommandMenu();
            QVariantList rows;
            for (const auto& label : menu->GetLabels()) rows.push_back(QString::fromUtf8(label.c_str()));
            petInfo.insert("menu",QVariantMap{{"visible",menu->m_show!=0},
                {"layer",chatLayer(menu)},
                {"x",menu->m_x},{"y",menu->m_y},{"width",menu->m_w},{"height",menu->m_h},
                {"selection",menu->GetSelection()},{"rows",rows}});
        }
    }
    chatUi.insert(QStringLiteral("petInfo"),petInfo);
    QVariantList companionStatus;
    for (const auto* window : {g_windowMgr.m_homunInfoWnd, g_windowMgr.m_merInfoWnd}) {
        if (!window || !IsGameplayWindowVisible(state, window)) continue;
        const auto display = window->GetDisplay();
        QVariantList texts, gauges, buttons, stats;
        QString title;
        for (const auto& row : display.text) {
            using Role = UICompanionStatusWnd::Text::Role;
            if (row.role == Role::Title) { title = ToQString(row.value); continue; }
            if (row.role == Role::Stat) { stats.append(ToQString(row.value)); continue; }
            if (row.role == Role::Value && !stats.empty()) {
                stats.last() = QVariantMap{{"label", stats.last().toString()}, {"value", ToQString(row.value)}};
                continue;
            }
            texts.push_back(QVariantMap{{"x", row.x}, {"y", row.y}, {"width", row.width},
                {"text", ToQString(row.value)}, {"rightAligned", row.rightAligned}});
        }
        for (const auto& gauge : display.gauges) {
            gauges.push_back(QVariantMap{{"x", gauge.x}, {"y", gauge.y}, {"width", gauge.width},
                {"height", gauge.height}, {"filledWidth", gauge.filledWidth},
                {"color", QColor(GetRValue(gauge.color), GetGValue(gauge.color), GetBValue(gauge.color)).name()}});
        }
        for (const auto* button : window->GetButtons()) {
            if (!button->m_show) continue;
            const auto& artwork = button->GetButton().uris[button->GetVisualState()];
            buttons.push_back(QVariantMap{{"x", button->m_x - window->m_x}, {"y", button->m_y - window->m_y},
                {"width", button->m_w}, {"height", button->m_h}, {"artwork", ToQString(artwork)},
                {"label", button->m_id == 135 ? QStringLiteral("×") : ToQString(button->m_toolTip)}});
        }
        QVariantMap nameEdit;
        if (const auto* edit = window->GetNameEdit()) {
            nameEdit = {{"visible", true}, {"x", edit->m_x - window->m_x}, {"y", edit->m_y - window->m_y},
                {"width", edit->m_w}, {"height", edit->m_h}, {"cursor", SourceCursorIndex(edit)}, {"text", ToQString(window->GetEditDisplayText())},
                {"focused", g_windowMgr.GetFocusedCompanionNameEdit() == edit}};
        }
        companionStatus.push_back(QVariantMap{{"title",title},{"stats",stats},{"layer", chatLayer(window)},
            {"x", window->m_x}, {"y", window->m_y}, {"width", window->m_w}, {"height", window->m_h},
            {"texts", texts}, {"gauges", gauges}, {"buttons", buttons}, {"nameEdit", nameEdit}});
    }
    chatUi.insert(QStringLiteral("companionStatus"), companionStatus);
    QVariantMap instance;
    if (const auto* window = g_windowMgr.m_instanceWnd; window && IsGameplayWindowVisible(state, window)) {
        const auto display = window->GetDisplay(static_cast<u64>(std::time(nullptr)));
        QVariantList details;
        for (const auto& row : display.details) details.push_back(ToQString(row));
        instance = {{"layer", chatLayer(window)}, {"x", window->m_x}, {"y", window->m_y},
            {"width", window->m_w}, {"height", window->m_h}, {"title", ToQString(display.title)},
            {"status", ToQString(display.status)}, {"details", details}};
    }
    chatUi.insert(QStringLiteral("instance"), instance);
    QVariantMap questJournal;
    if (const auto* window = g_windowMgr.m_questWnd; window && IsGameplayWindowVisible(state, window)) {
        const auto display = window->GetDisplay();
        QVariantList rows;
        for (const auto& row : display.rows) {
            rows.push_back(QVariantMap{{"title", ToQString(row.title)}, {"active", row.active},
                {"selected", row.selected}});
        }
        QVariantList objectives;
        for (const auto& row : display.objectives) objectives.push_back(ToQString(row));
        questJournal = {{"layer", chatLayer(window)}, {"x", window->m_x}, {"y", window->m_y},
            {"width", window->m_w}, {"height", window->m_h}, {"collapsed", window->IsCollapsed()},
            {"rows", rows}, {"tab", display.tab}, {"title", ToQString(display.title)},
            {"footer", display.footer}, {"objectivesTop", display.objectivesTop},
            {"description", ToQString(display.description)}, {"expiry", ToQString(display.expiry)},
            {"objectives", objectives}, {"action", ToQString(display.action)},
            {"previous", display.previous}, {"next", display.next}};
    }
    chatUi.insert(QStringLiteral("questJournal"), questJournal);
    QVariantList companionSkillLists;
    for (auto* window : {g_windowMgr.m_homunSkillListWnd, g_windowMgr.m_merSkillListWnd}) {
        if (!window || !IsGameplayWindowVisible(state, window)) continue;
        QVariantList rows;
        for (const auto& row : window->GetRows()) {
            rows.push_back(QVariantMap{{"y", row.y}, {"skillId", row.id}, {"name", ToQString(row.name)}, {"level", row.level},
                {"useLevel", row.useLevel}, {"levelSelectable", row.levelSelectable},
                {"spCost", row.spCost}, {"selected", row.selected}, {"icon", ToQString(row.icon->uri)},
                {"upgradeVisible", row.upgrade != nullptr}, {"upgradeX", row.upgradeX},
                {"upgradeY", row.upgradeY}, {"upgradeSize", row.upgradeSize},
                {"upgradeArt", row.upgrade ? ToQString(row.upgrade->uri) : QString()}});
        }
        const auto& close = window->GetCloseButton();
        const RECT scrollThumb = window->GetScrollThumb();
        const auto& base = window->GetBaseButton();
        const auto& mini = window->GetMiniButton();
        QVariantList skin;
        for (const auto& piece : window->GetSkinPieces()) {
            skin.push_back(QVariantMap{{"x", static_cast<int>(piece.bounds.left)},
                {"y", static_cast<int>(piece.bounds.top)}, {"width", static_cast<int>(piece.bounds.right - piece.bounds.left)},
                {"height", static_cast<int>(piece.bounds.bottom - piece.bounds.top)},
                {"control", piece.control}, {"art", ToQString(piece.art->uri)}});
        }
        companionSkillLists.push_back(QVariantMap{{"layer", chatLayer(window)},
            {"x", window->m_x}, {"y", window->m_y}, {"width", window->m_w}, {"height", window->m_h},
            {"title", ToQString(window->GetTitle())}, {"footer", ToQString(window->GetFooter())},
            {"close", ToQString(close.GetButton().uris[close.GetVisualState()])}, {"rows", rows},
            {"scrollX", static_cast<int>(scrollThumb.left)}, {"scrollY", static_cast<int>(scrollThumb.top)},
            {"scrollHeight", static_cast<int>(scrollThumb.bottom - scrollThumb.top)}, {"skin", skin},
            {"base", ToQString(base.GetButton().uris[base.GetVisualState()])},
            {"mini", ToQString(mini.GetButton().uris[mini.GetVisualState()])}});
    }
    chatUi.insert(QStringLiteral("companionSkillLists"), companionSkillLists);
    QVariantMap petEgg;
    if(auto* window=g_windowMgr.m_petEggListWnd){
        QVariantList rows,pieces,buttons;
        for(const auto& row:window->GetVisibleRows())rows.push_back(QVariantMap{
            {"index",row.index},{"itemIndex",row.itemIndex},{"itemId",row.itemId},{"y",row.y},
            {"selected",row.selected},{"text",QString::fromUtf8(row.text.c_str())},
            {"artwork",QString::fromStdString(row.artwork)},{"imageWidth",row.bitmap.width},{"imageHeight",row.bitmap.height}});
        for(const auto& piece:window->GetFramePieces())pieces.push_back(QVariantMap{
            {"x",piece.x},{"y",piece.y},{"width",piece.bitmap.width},{"height",piece.bitmap.height},
            {"phase",piece.phase},{"artwork",QString::fromStdString(piece.uri)}});
        for(const auto* button:window->GetButtons()){
            auto data=RoomButtonData(button->GetButton(),button->GetVisualState());
            data["x"]=button->m_x-window->m_x;data["y"]=button->m_y-window->m_y;
            data["width"]=button->m_w;data["height"]=button->m_h;data["pressed"]=button->IsLogicallyPressed();
            buttons.push_back(data);
        }
        const auto rect=[](RECT r){return QVariantMap{{"x",static_cast<int>(r.left)},{"y",static_cast<int>(r.top)},
            {"width",static_cast<int>(r.right-r.left)},{"height",static_cast<int>(r.bottom-r.top)}};};
        const RECT track{185,34,198,179};const auto layout=ro::chat::ScrollLayout(track,window->GetScrollBar());
        petEgg={{"visible",IsGameplayWindowVisible(state,window)},{"x",window->m_x},{"y",window->m_y},
            {"width",window->m_w},{"height",window->m_h},{"layer",chatLayer(window)},
            {"title",QString::fromUtf8(window->GetTitle().c_str())},{"current",window->GetCurrentItem()},{"offset",window->GetOffset()},
            {"rows",rows},{"framePieces",pieces},{"buttons",buttons},
            {"scrollTrack",rect(track)},{"scrollThumb",rect(layout.thumb)},{"scrollUp",rect(layout.up)},{"scrollDown",rect(layout.down)}};
    }
    chatUi.insert(QStringLiteral("petEgg"),petEgg);
    QVariantMap petTaming;
    if(const auto* window=g_windowMgr.m_petTamingDeceiveWnd){
        petTaming={{"visible",IsGameplayWindowVisible(state,window)},{"x",window->m_x},{"y",window->m_y},
            {"width",window->m_w},{"height",window->m_h},{"layer",chatLayer(window)},
            {"artwork",QString::fromStdString(window->GetArtworkUri())},{"targetGid",window->GetTargetGid()},
            {"selected",window->IsSelected()},{"action",window->GetAction()},{"delay",window->GetDelay()},
            {"destination",window->GetDestination()}};
    }
    chatUi.insert(QStringLiteral("petTaming"),petTaming);
    QVariantList settings;
    for(const auto* window:{g_windowMgr.m_chatRoomMakeWnd,g_windowMgr.m_chatRoomChangeWnd}){
        if(!window)continue;QVariantList buttons,popupRows;
        for(const auto& button:window->GetButtons())buttons.push_back(RoomButtonData(button,window->GetPressedButton()==button.id?2:window->GetHoveredButton()==button.id?1:0));
        const int popup=window->GetPopupKind();const auto bounds=window->GetPopupBounds();
        if(popup>=0)for(int i=0;i<(popup?1:3);++i)popupRows.push_back(ToQString(popup?window->GetClassLabel():window->GetPeopleLabel(window->GetPopupFirst()+i)));
        const auto fieldRect=[](RECT bounds){
            return QVariantMap{{"x",static_cast<int>(bounds.left)},{"y",static_cast<int>(bounds.top)},
                {"width",static_cast<int>(bounds.right-bounds.left)},{"height",static_cast<int>(bounds.bottom-bounds.top)}};
        };
        const bool editing = g_windowMgr.m_editWindow == window && !g_windowMgr.m_modalWindow && popup < 0;
        settings.push_back(QVariantMap{{"visible",IsGameplayWindowVisible(state,window)},{"layer",chatLayer(window)},{"change",window->IsChange()},
            {"x",window->m_x},{"y",window->m_y},{"width",window->m_w},{"height",window->m_h},{"caption",ToQString(window->GetCaption())},
            {"titleCursor",FieldCursorIndex(window->GetTitleText(),window->GetTitleCursor())},
            {"passwordCursor",FieldCursorIndex(window->GetPasswordText(),window->GetPasswordCursor(),true)},
            {"title",ToQString(window->GetTitleText())},{"masked",QString(ToQString(window->GetPasswordText()).toUcs4().size(),QChar('*'))},
            {"private",window->IsPrivate()},{"publicLabel",ToQString(window->GetPrivacyLabel(false))},{"privateLabel",ToQString(window->GetPrivacyLabel(true))},
            {"privacy",QVariantMap{{"x",static_cast<int>(window->GetPrivacyBounds().left)},{"y",static_cast<int>(window->GetPrivacyBounds().top)},
                {"width",static_cast<int>(window->GetPrivacyBounds().right-window->GetPrivacyBounds().left)},
                {"height",static_cast<int>(window->GetPrivacyBounds().bottom-window->GetPrivacyBounds().top)},
                {"split",window->GetPrivacySplit()}}},
            {"people",window->GetPeople()},{"peopleLabel",ToQString(window->GetPeopleLabel())},{"classLabel",ToQString(window->GetClassLabel())},
            {"titlebar",QString::fromStdString(window->GetFrameUri(true))},{"background",QString::fromStdString(window->GetFrameUri(false))},
            {"buttons",buttons},{"peopleCombo",fieldRect(window->GetComboBounds(162))},{"classCombo",fieldRect(window->GetComboBounds(163))},
            {"titleBounds",fieldRect(window->GetTitleBounds())},{"passwordBounds",fieldRect(window->GetPasswordBounds())},
            {"titleFocused",editing && !window->IsPasswordFocused()},{"passwordFocused",editing && window->IsPasswordFocused()},
            {"titleSelected",window->HasSelectedTitle()},
            {"popupVisible",popup>=0},{"popupX",static_cast<int>(bounds.left)},{"popupY",static_cast<int>(bounds.top)},
            {"popupWidth",static_cast<int>(bounds.right-bounds.left)},{"popupHeight",static_cast<int>(bounds.bottom-bounds.top)},
            {"popupRows",popupRows},{"popupFirst",window->GetPopupFirst()},{"popupCount",popup<0?0:popup==0?6:1},
            {"popupSelection",window->GetPopupSelection()-window->GetPopupFirst()}});
    }
    chatUi.insert(QStringLiteral("roomSettings"),settings);
    chatUi.insert(QStringLiteral("roomMessage"), RoomMessageData(state, false, cache.layers));
    QVariantList roomTitles;
    for(const auto* child:g_windowMgr.m_children){
        if(const auto* title=dynamic_cast<const UIChatRoomTitle*>(child)){
            roomTitles.push_back(QVariantMap{{"visible",IsGameplayWindowVisible(state,title)},{"layer",chatLayer(title)},
                {"x",title->m_x},{"y",title->m_y},{"width",title->m_w},{"height",title->m_h},
                {"id",static_cast<qulonglong>(title->m_roomInfo.roomId)},
                {"fullText",ToQString(title->GetTitle())},{"locked",title->m_roomInfo.roomType==0}});
        }
    }
    chatUi.insert(QStringLiteral("roomTitles"),roomTitles);
    QVariantMap password;
    if(const auto* dialog=g_windowMgr.m_chatRoomPasswordWnd){
        const auto ok=dialog->GetOkBounds();
        password={{"visible",IsGameplayWindowVisible(state,dialog)},{"layer",chatLayer(dialog)},
            {"x",dialog->m_x},{"y",dialog->m_y},{"width",dialog->m_w},{"height",dialog->m_h},
            {"id",static_cast<qulonglong>(dialog->GetRoomId())},{"prompt",ToQString(dialog->GetPrompt())},
            {"focused",g_windowMgr.m_editWindow == dialog && !g_windowMgr.m_modalWindow},
            {"cursor",FieldCursorIndex(dialog->GetInputText(),dialog->GetInputCursor(),true)},
            {"masked",QString(ToQString(dialog->GetInputText()).toUcs4().size(),QChar('*'))},{"pressedOk",dialog->IsOkPressed()},{"okX",static_cast<int>(ok.left)},{"okY",static_cast<int>(ok.top)},
            {"okWidth",static_cast<int>(ok.right-ok.left)},{"okHeight",static_cast<int>(ok.bottom-ok.top)},
            {"okArtwork",QString::fromStdString(dialog->GetOkArtworkUri())},{"okImageWidth",dialog->GetOkArtworkWidth()},{"okImageHeight",dialog->GetOkArtworkHeight()}};
    }
    chatUi.insert(QStringLiteral("roomPassword"),password);
    QVariantMap room;
    if(const auto* window=g_windowMgr.m_chatRoomWnd){
        room.insert("visible",IsGameplayWindowVisible(state,window));room.insert("layer",chatLayer(window));
        room.insert("x",window->m_x);room.insert("y",window->m_y);room.insert("width",window->m_w);room.insert("height",window->m_h);
        room.insert("title",ToQString(window->GetTitle()));room.insert("focused",g_windowMgr.m_editWindow == window && !g_windowMgr.m_modalWindow);
        room.insert("cursor",FieldCursorIndex(window->GetInputText(),window->GetInputCursor()));
        room.insert("input",ToQString(window->GetInputText()));
        room.insert("id",static_cast<qulonglong>(window->GetInfo().roomId));
        const auto rect=[](RECT r){return QVariantMap{{"x",static_cast<int>(r.left)},{"y",static_cast<int>(r.top)},
            {"width",static_cast<int>(r.right-r.left)},{"height",static_cast<int>(r.bottom-r.top)}};};
        const auto layout=window->GetLayout();
        room.insert("history",rect(layout.history));room.insert("members",rect(layout.members));room.insert("edit",rect(layout.edit));
        room.insert("close",rect(layout.close));room.insert("resizer",rect(layout.resizer));
        room.insert("scrollTrack",rect(layout.scrollTrack));room.insert("scrollThumb",rect(layout.scrollThumb));
        room.insert("scrollUp",rect(layout.scrollUp));room.insert("scrollDown",rect(layout.scrollDown));
        room.insert("memberTrack",rect(layout.memberTrack));room.insert("memberThumb",rect(layout.memberThumb));
        room.insert("memberUp",rect(layout.memberUp));room.insert("memberDown",rect(layout.memberDown));
        room.insert("scrollVisible",window->GetScrollModel().maximum>0);room.insert("memberScrollVisible",window->GetScrollModel(true).maximum>0);
        QVariantList rows;
        for(const auto& row:window->GetVisibleRows())rows.push_back(QVariantMap{{"text",ToQString(row.text)},{"color",QColor::fromRgb(row.color).name()}});
        room.insert("rows",rows);rows.clear();
        const auto& members=window->GetMemberRows();const int first=window->GetMemberFirst();
        for(int i=first;i<static_cast<int>(members.size()) && i<first+window->GetScrollModel(true).page;++i){
            if(i<0)continue;
            rows.push_back(QVariantMap{{"name",ToQString(ro::DecodeSourceName(members[i].name))},{"role",static_cast<qulonglong>(members[i].role)},
                {"selected",i==window->GetSelectedMember()},{"color",members[i].role?"#000000":"#008080"}});
        }
        room.insert("memberRows",rows);
    }
    chatUi.insert(QStringLiteral("room"),room);
    // Position changes must not invalidate either history model.
    const auto position = [](const UISubChatHisWnd* window) {
        return window ? QPoint(window->m_x, window->m_y) : QPoint();
    };
    state->setDetachedChatPositions(position(g_windowMgr.m_subChatWndST), position(g_windowMgr.m_subChatWndBT));
    QVariantList histories;
    for (const auto* history : {g_windowMgr.m_subChatWndST, g_windowMgr.m_subChatWndBT}) {
        if (!history) continue;
        const int index = history == g_windowMgr.m_subChatWndBT ? 1 : 0;
        auto& snapshot = cache.histories[index];
        auto& value = snapshot.fields;
        value.insert(QStringLiteral("kind"), history->GetKind());
        value.insert(QStringLiteral("label"), cache.historyLabels[index].get(history->GetSourceLabel()));
        value.insert(QStringLiteral("layer"), chatLayer(history));
        value.insert(QStringLiteral("visible"), IsGameplayWindowVisible(state, history));
        value.insert(QStringLiteral("width"), history->m_w);
        value.insert(QStringLiteral("height"), history->m_h);
        const auto layout = history->GetHistoryLayout();
        const std::array rects{layout.history, history->GetBattleOptionButton(), layout.scrollTrack,
                               layout.scrollThumb, layout.scrollUp, layout.scrollDown};
        static const std::array keys{QStringLiteral("history"), QStringLiteral("battleOption"),
            QStringLiteral("scrollTrack"), QStringLiteral("scrollThumb"), QStringLiteral("scrollUp"),
            QStringLiteral("scrollDown")};
        for (size_t i = 0; i < rects.size(); ++i) {
            const auto& r = rects[i];
            const auto& old = snapshot.rects[i];
            if (snapshot.geometry[i].isEmpty() || old.left != r.left || old.right != r.right ||
                old.top != r.top || old.bottom != r.bottom) {
                snapshot.rects[i] = r;
                snapshot.geometry[i] = {{"x",int(r.left)}, {"y",int(r.top)},
                    {"width",int(r.right-r.left)}, {"height",int(r.bottom-r.top)}};
            }
            value.insert(keys[i], snapshot.geometry[i]);
        }
        value.insert(QStringLiteral("first"),layout.first);
        value.insert(QStringLiteral("total"),layout.total);
        value.insert(QStringLiteral("scrollVisible"),layout.total>layout.visible);
        // Compare the visible range in place, avoiding string copies on a drag.
        const auto& rows = history->GetVisualRows();
        const int first = layout.first < 0 ? layout.total : (std::min)(layout.first, layout.total);
        const int count = (std::max)(0, (std::min)(layout.visible, layout.total - first));
        value.insert(QStringLiteral("rows"), cache.detachedRows[index].getRange(
            rows.begin() + first, rows.begin() + first + count,
            [](const SubChatRow& a, const SubChatRow& b) {
                return a.text == b.text && a.color == b.color && a.talker == b.talker;
            }, [](const SubChatRow& row) {
                return QVariantMap{{"text", ToQString(row.text)}, {"color", QColor::fromRgb(row.color).name()},
                    {"talker", ToQString(row.talker)}};
            }));
        histories.push_back(value.finish());
    }
    chatUi.insert(QStringLiteral("histories"), histories);
    auto& mini = cache.miniChat;
    if (const auto* window = g_windowMgr.m_subChatMiniWnd) {
        mini.insert(QStringLiteral("visible"), IsGameplayWindowVisible(state, window));
        mini.insert(QStringLiteral("layer"), chatLayer(window));
        mini.insert(QStringLiteral("x"), window->m_x);
        mini.insert(QStringLiteral("y"), window->m_y);
        mini.insert("width", window->m_w);
        mini.insert("height", window->m_h);
        mini.insert(QStringLiteral("st"), g_windowMgr.m_onStSubChat);
        mini.insert(QStringLiteral("bt"), g_windowMgr.m_onBtSubChat);
        mini.insert(QStringLiteral("stLabel"), cache.miniLabels[0].get(window->GetSourceLabel(0)));
        mini.insert(QStringLiteral("btLabel"), cache.miniLabels[1].get(window->GetSourceLabel(1)));
    }
    chatUi.insert(QStringLiteral("mini"), mini.finish());
    QVariantMap options;
    if(const auto* window=g_windowMgr.m_battleMsgOptionWnd){
        const auto layout=window->GetLayout();
        const auto rectMap=[](RECT r){return QVariantMap{{"x",static_cast<int>(r.left)},{"y",static_cast<int>(r.top)},
            {"width",static_cast<int>(r.right-r.left)},{"height",static_cast<int>(r.bottom-r.top)}};};
        options={{"visible",IsGameplayWindowVisible(state,window)},{"layer",chatLayer(window)},
            {"x",window->m_x},{"y",window->m_y},{"width",window->m_w},{"height",window->m_h},
            {"title",ToQString(window->GetTitle())},{"first",layout.first},
            {"base",rectMap(layout.base)},{"close",rectMap(layout.close)},
            {"scrollTrack",rectMap(layout.scrollTrack)},{"scrollThumb",rectMap(layout.scrollThumb)},
            {"scrollUp",rectMap(layout.scrollUp)},{"scrollDown",rectMap(layout.scrollDown)}};
        QVariantList rows;
        for(int i=0;i<layout.rows && layout.first+i<13;++i){
            const int index=layout.first+i;
            rows.push_back(QVariantMap{{"index",index},{"text",ToQString(window->GetLabel(index))},
                {"enabled",g_session.m_battleMsgOnOffSet[index]},{"selected",layout.selected==index}});
        }
        options.insert("rows",rows);
    }
    chatUi.insert(QStringLiteral("battleOptions"),options);
}

void PopulateChatControls(QtUiState* state, QtUiRowCache& cache, const UINewChatWnd* chatWnd);

void PopulateChatWindowState(QtUiState* state, QtUiRowCache& cache)
{
    if (!state) {
        return;
    }
    if(auto* editor=g_windowMgr.m_autoMessageWnd)if(IsGameplayWindowVisible(state,editor))editor->FocusForDraw();

    const UINewChatWnd* const chatWnd = g_windowMgr.m_chatWnd;
    const bool visible = IsGameplayWindowVisible(state, chatWnd);
    state->setChatWindowVisible(visible);
    if (!visible) {
        state->setChatWindowGeometry(0, 0, 0, 0);
        state->setChatWindowInputActive(false);
        state->setChatWindowWhisperInputActive(false);
        state->setChatWindowMessageInputActive(false);
        state->setChatWindowWhisperTargetText(QString());
        state->setChatWindowInputText(QString());
        state->setChatWindowLines(QVariantList{});
        state->setChatWindowScrollBar(QVariantMap{});
        PopulateChatAuxiliaryState(state, cache);
        state->setChatWindowUi(cache.chatUi.finish());
        return;
    }

    state->setChatWindowGeometry(chatWnd->m_x, chatWnd->m_y, chatWnd->m_w, chatWnd->m_h);
    state->setChatWindowInputActive(chatWnd->IsInputActive());
    state->setChatWindowWhisperInputActive(chatWnd->IsWhisperTargetActive());
    state->setChatWindowMessageInputActive(chatWnd->IsMessageInputActive());
    state->setChatWindowWhisperTargetText(cache.whisperTarget.get(chatWnd->GetWhisperTargetText()));
    state->setChatWindowInputText(cache.chatInput.get(chatWnd->GetInputText()));

    state->setChatWindowLines(cache.chat.get(chatWnd->GetVisibleLines(),
        [](const ChatLine& a, const ChatLine& b) { return a.text == b.text && a.color == b.color; },
        [](const ChatLine& line) {
            QVariantMap entry;
            entry.insert(QStringLiteral("text"), ToQString(line.text));
            entry.insert(QStringLiteral("color"), ToCssColor(static_cast<u8>((line.color >> 16) & 0xFFu),
                static_cast<u8>((line.color >> 8) & 0xFFu), static_cast<u8>(line.color & 0xFFu)));
            return entry;
        }));

    const ChatScrollBarState scrollState = chatWnd->GetScrollBarState();
    auto& scrollBar = cache.scroll;
    scrollBar.insert(QStringLiteral("visible"), scrollState.visible != 0);
    scrollBar.insert(QStringLiteral("totalLines"), scrollState.totalLines);
    scrollBar.insert(QStringLiteral("firstVisibleLine"), scrollState.firstVisibleLine);
    scrollBar.insert(QStringLiteral("visibleLineCount"), scrollState.visibleLineCount);
    state->setChatWindowScrollBar(scrollBar.finish());

    PopulateChatControls(state, cache, chatWnd);
}

void PopulateChatControls(QtUiState* state, QtUiRowCache& cache, const UINewChatWnd* chatWnd)
{
    auto& chatUi = cache.chatUi;
    PopulateChatAuxiliaryState(state, cache);
    const auto layout = chatWnd->GetLayoutDisplay();
    const auto rectMap = [](const RECT& rect) {
        QVariantMap value;
        value.insert(QStringLiteral("x"), static_cast<int>(rect.left));
        value.insert(QStringLiteral("y"), static_cast<int>(rect.top));
        value.insert(QStringLiteral("width"), static_cast<int>(rect.right - rect.left));
        value.insert(QStringLiteral("height"), static_cast<int>(rect.bottom - rect.top));
        return value;
    };
    // Relative coordinates stay fixed during a drag. Compare the actual
    // rectangles so scrolling, resizing and scale changes still update at once.
    auto& geometry = cache.chatGeometry;
    const std::array rects{layout.header, layout.history, layout.scrollTrack, layout.scrollThumb,
        layout.scrollUp, layout.scrollDown, layout.whisperInput, layout.messageInput,
        layout.gearButton, layout.battleOptionButton, layout.stickButton,
        layout.whisperComboButton, layout.destinationComboButton};
    const auto sameRect = [](const RECT& a, const RECT& b) {
        return a.left == b.left && a.top == b.top && a.right == b.right && a.bottom == b.bottom;
    };
    if (geometry.values.isEmpty() || !std::equal(rects.begin(), rects.end(), geometry.rects.begin(), sameRect)
        || geometry.whisperState != layout.whisperComboState || geometry.destinationState != layout.destinationComboState
        || geometry.whisperUri != layout.whisperComboUri || geometry.destinationUri != layout.destinationComboUri) {
        geometry.rects = rects;
        geometry.whisperState = layout.whisperComboState;
        geometry.destinationState = layout.destinationComboState;
        geometry.whisperUri = layout.whisperComboUri;
        geometry.destinationUri = layout.destinationComboUri;
        static constexpr const char* names[] = {"header", "history", "scrollTrack", "scrollThumb",
            "scrollUp", "scrollDown", "whisper", "message", "gear", "battleOption", "stick"};
        static_assert(std::size(names) + 2 == rects.size());
        QVariantMap values;
        for (size_t i = 0; i < std::size(names); ++i)
            values.insert(QString::fromLatin1(names[i]), rectMap(rects[i]));
        const auto comboButton = [&](RECT bounds, const char* uri, int visualState) {
            auto button = rectMap(bounds);
            button.insert(QStringLiteral("image"), QString::fromLatin1(uri));
            button.insert(QStringLiteral("state"), visualState);
            return button;
        };
        values.insert(QStringLiteral("whisperComboButton"),
            comboButton(layout.whisperComboButton, layout.whisperComboUri, layout.whisperComboState));
        values.insert(QStringLiteral("destinationComboButton"),
            comboButton(layout.destinationComboButton, layout.destinationComboUri, layout.destinationComboState));
        geometry.values = std::move(values);
    }
    chatUi.insert(QStringLiteral("sourceRects"), geometry.values);
    auto combo = chatWnd->GetSourceComboDisplay();
    auto& old = cache.chatCombo;
    if (combo.selection != old.selection || combo.rows != old.rows ||
        !sameRect(combo.bounds, old.bounds) || !sameRect(combo.track, old.track) ||
        !sameRect(combo.thumb, old.thumb) || !sameRect(combo.up, old.up) || !sameRect(combo.down, old.down)) {
        cache.chatComboData = SourceComboData(combo);
        old = std::move(combo);
    }
    chatUi.insert(QStringLiteral("sourceCombo"), cache.chatComboData);
    chatUi.insert(QStringLiteral("talkType"), g_session.m_talkType);

    chatUi.insert(QStringLiteral("expansionState"), chatWnd->GetExpansionState());
    chatUi.insert(QStringLiteral("expanded"), chatWnd->GetExpansionState() != 0);
    auto& controls = cache.controls;
    controls.clear();
    for (int index = 0; index < chatWnd->GetTabCount(); ++index) {
        ChatTabDisplay tab{};
        if (chatWnd->GetTabDisplay(index, &tab))
            controls.push_back({tab.id, tab.label ? tab.label : "", tab.active != 0, layout.tabs[index]});
    }
    chatUi.insert(QStringLiteral("tabs"), cache.tabs.get(controls, std::equal_to<>{}, [&](const auto& tab) {
        auto entry = rectMap(tab.rect);
        entry.insert(QStringLiteral("id"), tab.id);
        entry.insert(QStringLiteral("label"), ToQString(tab.label.c_str()));
        entry.insert(QStringLiteral("active"), tab.selected);
        return entry;
    }));
    chatUi.insert(QStringLiteral("fontPixelSize"), chatWnd->GetFontPixelSize());
    chatUi.insert(QStringLiteral("windowOpacityPercent"), chatWnd->GetWindowOpacityPercent());
    chatUi.insert(QStringLiteral("idleOpacityPercent"), chatWnd->GetIdleOpacityPercent());
    chatUi.insert(QStringLiteral("focused"), chatWnd->IsWindowFocused());
    chatUi.insert(QStringLiteral("configVisible"), chatWnd->IsConfigVisible());

    int configX = 0;
    int configY = 0;
    int configWidth = 0;
    int configHeight = 0;
    if (chatWnd->GetConfigRectForQt(&configX, &configY, &configWidth, &configHeight)) {
        const auto& controls = layout.settings;
        chatUi.insert(QStringLiteral("settings"), QVariantMap{
            {"close",rectMap(controls.close)}, {"smaller",rectMap(controls.smaller)}, {"larger",rectMap(controls.larger)},
            {"focused",rectMap(controls.focused)}, {"idle",rectMap(controls.idle)},
            {"tabs",QVariantList{rectMap(controls.tabs[0]),rectMap(controls.tabs[1])}}
        });
        chatUi.insert(QStringLiteral("configX"), configX);
        chatUi.insert(QStringLiteral("configY"), configY);
        chatUi.insert(QStringLiteral("configWidth"), configWidth);
        chatUi.insert(QStringLiteral("configHeight"), configHeight);
    }

    controls.clear();
    for (int index = 0; index < chatWnd->GetFilterOptionCount(); ++index) {
        ChatFilterOptionDisplay filter{};
        if (chatWnd->GetFilterOptionDisplay(index, &filter))
            controls.push_back({filter.id, filter.label ? filter.label : "", filter.enabled != 0, {}});
    }
    chatUi.insert(QStringLiteral("filters"), cache.filters.get(controls, std::equal_to<>{}, [](const auto& filter) {
        QVariantMap entry;
        entry.insert(QStringLiteral("id"), filter.id);
        entry.insert(QStringLiteral("label"), ToQString(filter.label.c_str()));
        entry.insert(QStringLiteral("enabled"), filter.selected);
        return entry;
    }));
    state->setChatWindowUi(chatUi.finish());
}

void PopulateRechargeGaugeState(QtUiState* state)
{
    if (!state) {
        return;
    }

    const UIRechargeGage* rechargeGauge = nullptr;
    if (const auto* mode = g_modeMgr.GetCurrentGameMode()) {
        const auto* gauge = mode->GetNpcProgressGauge();
        if (gauge && gauge->m_show != 0) {
            rechargeGauge = gauge;
        }
    }
    if (!rechargeGauge) {
        for (UIWindow* const window : g_windowMgr.m_children) {
            UIRechargeGage* const gauge = dynamic_cast<UIRechargeGage*>(window);
            if (gauge && gauge->m_show != 0) {
                rechargeGauge = gauge;
                break;
            }
        }
    }

    const bool visible = rechargeGauge != nullptr && !IsGameplayUiSuppressed(state);
    state->setRechargeGaugeVisible(visible);
    if (!visible) {
        state->setRechargeGaugeGeometry(0, 0, 0, 0);
        state->setRechargeGaugeProgress(0, 0);
        return;
    }

    state->setRechargeGaugeGeometry(rechargeGauge->m_x, rechargeGauge->m_y, rechargeGauge->m_w, rechargeGauge->m_h);
    state->setRechargeGaugeProgress(rechargeGauge->GetAmount(), rechargeGauge->GetTotalAmount());
}

template<class Slot>
const QVariantList& ItemSlotRows(ConvertedRows<Slot>& cache, const std::vector<Slot>& rows)
{
    return cache.get(rows,
        [](const Slot& a, const Slot& b) {
            return a.x == b.x && a.y == b.y && a.width == b.width && a.height == b.height
                && a.occupied == b.occupied && a.hovered == b.hovered && a.count == b.count
                && a.itemId == b.itemId && a.label == b.label && a.tooltip == b.tooltip;
        },
        [](const Slot& slot) {
            QVariantMap entry;
            entry.insert(QStringLiteral("x"), slot.x);
            entry.insert(QStringLiteral("y"), slot.y);
            entry.insert(QStringLiteral("width"), slot.width);
            entry.insert(QStringLiteral("height"), slot.height);
            entry.insert(QStringLiteral("occupied"), slot.occupied);
            entry.insert(QStringLiteral("hovered"), slot.hovered);
            entry.insert(QStringLiteral("count"), slot.count);
            entry.insert(QStringLiteral("itemId"), static_cast<uint>(slot.itemId));
            entry.insert(QStringLiteral("label"), ToQString(slot.label));
            entry.insert(QStringLiteral("tooltip"), ToQString(slot.tooltip));
            return entry;
        });
}

void PopulateInventoryState(QtUiState* state, QtUiRowCache& cache)
{
    if (!state) {
        return;
    }

    const UIItemWnd* const itemWnd = g_windowMgr.m_itemWnd;
    const bool visible = IsGameplayWindowVisible(state, itemWnd);
    if (!visible && !state->inventoryVisible()) return;
    state->setInventoryVisible(visible);
    if (!visible) {
        state->setInventoryGeometry(0, 0, 0, 0);
        state->setInventoryMini(false);
        state->setInventoryTab(0);
        state->setInventoryData(QVariantMap{});
        return;
    }

    state->setInventoryGeometry(itemWnd->m_x, itemWnd->m_y, itemWnd->m_w, itemWnd->m_h);
    state->setInventoryMini(itemWnd->IsMiniMode());

    UIItemWnd::DisplayData display{};
    auto& data = cache.inventoryUi;
    if (itemWnd->GetDisplayDataForQt(&display)) {
        state->setInventoryTab(display.currentTab);
        data.insert(QStringLiteral("title"), ToQString(display.title));
        data.insert(QStringLiteral("currentItemCount"), display.currentItemCount);
        data.insert(QStringLiteral("maxItemCount"), display.maxItemCount);
        data.insert(QStringLiteral("viewOffset"), display.viewOffset);
        data.insert(QStringLiteral("maxViewOffset"), display.maxViewOffset);
        data.insert(QStringLiteral("scrollBarVisible"), display.scrollBarVisible);
        data.insert(QStringLiteral("scrollTrackX"), display.scrollTrackX);
        data.insert(QStringLiteral("scrollTrackY"), display.scrollTrackY);
        data.insert(QStringLiteral("scrollTrackWidth"), display.scrollTrackWidth);
        data.insert(QStringLiteral("scrollTrackHeight"), display.scrollTrackHeight);
        data.insert(QStringLiteral("scrollThumbX"), display.scrollThumbX);
        data.insert(QStringLiteral("scrollThumbY"), display.scrollThumbY);
        data.insert(QStringLiteral("scrollThumbWidth"), display.scrollThumbWidth);
        data.insert(QStringLiteral("scrollThumbHeight"), display.scrollThumbHeight);

        data.insert(QStringLiteral("systemButtons"), WindowButtons(cache.inventoryButtons, itemWnd->GetQtSystemButtonCount(),
            [&](int i, auto* out) { return itemWnd->GetQtSystemButtonDisplayForQt(i, out); }));

        data.insert(QStringLiteral("tabs"), WindowButtons(cache.inventoryTabs, itemWnd->GetQtTabCount(),
            [&](int i, auto* out) { return itemWnd->GetQtTabDisplayForQt(i, out); }));

        data.insert(QStringLiteral("slots"), ItemSlotRows(cache.inventory, display.displaySlots));
    } else {
        state->setInventoryTab(0);
    }
    state->setInventoryData(data.finish());
}

void PopulateStorageState(QtUiState* state, QtUiRowCache& cache)
{
    if (!state) {
        return;
    }

    const UIStorageWnd* const storageWnd = g_windowMgr.m_storageWnd;
    const bool visible = IsGameplayWindowVisible(state, storageWnd);
    if (!visible && !state->storageVisible()) return;
    state->setStorageVisible(visible);
    if (!visible) {
        state->setStorageGeometry(0, 0, 0, 0);
        state->setStorageMini(false);
        state->setStorageTab(0);
        state->setStorageData(QVariantMap{});
        return;
    }

    state->setStorageGeometry(storageWnd->m_x, storageWnd->m_y, storageWnd->m_w, storageWnd->m_h);
    state->setStorageMini(storageWnd->IsMiniMode());

    UIStorageWnd::DisplayData display{};
    QVariantMap data;
    if (storageWnd->GetDisplayDataForQt(&display)) {
        data.insert(QStringLiteral("wholeStack"), UIStorageWnd::WholeStack());
        state->setStorageTab(display.currentTab);
        data.insert(QStringLiteral("title"), ToQString(display.title));
        data.insert(QStringLiteral("currentItemCount"), display.currentItemCount);
        data.insert(QStringLiteral("maxItemCount"), display.maxItemCount);
        data.insert(QStringLiteral("viewOffset"), display.viewOffset);
        data.insert(QStringLiteral("maxViewOffset"), display.maxViewOffset);
        data.insert(QStringLiteral("scrollBarVisible"), display.scrollBarVisible);
        data.insert(QStringLiteral("scrollTrackX"), display.scrollTrackX);
        data.insert(QStringLiteral("scrollTrackY"), display.scrollTrackY);
        data.insert(QStringLiteral("scrollTrackWidth"), display.scrollTrackWidth);
        data.insert(QStringLiteral("scrollTrackHeight"), display.scrollTrackHeight);
        data.insert(QStringLiteral("scrollThumbX"), display.scrollThumbX);
        data.insert(QStringLiteral("scrollThumbY"), display.scrollThumbY);
        data.insert(QStringLiteral("scrollThumbWidth"), display.scrollThumbWidth);
        data.insert(QStringLiteral("scrollThumbHeight"), display.scrollThumbHeight);

        data.insert(QStringLiteral("systemButtons"), WindowButtons(cache.storageButtons, storageWnd->GetQtSystemButtonCount(),
            [&](int i, auto* out) { return storageWnd->GetQtSystemButtonDisplayForQt(i, out); }));

        data.insert(QStringLiteral("tabs"), WindowButtons(cache.storageTabs, storageWnd->GetQtTabCount(),
            [&](int i, auto* out) { return storageWnd->GetQtTabDisplayForQt(i, out); }));

        data.insert(QStringLiteral("slots"), ItemSlotRows(cache.storage, display.displaySlots));
    } else {
        state->setStorageTab(0);
    }
    state->setStorageData(data);
}

void PopulateFriendPartyState(QtUiState* state, QtUiRowCache& cache)
{
    if (!state) {
        return;
    }

    const UIMessengerGroupWnd* const friendPartyWnd = g_windowMgr.m_messengerGroupWnd;
    const bool visible = IsGameplayWindowVisible(state, friendPartyWnd);
    if (!visible && !state->friendPartyVisible()) return;
    state->setFriendPartyVisible(visible);
    if (!visible) {
        state->setFriendPartyGeometry(0, 0, 0, 0);
        state->setFriendPartyData(QVariantMap{});
        return;
    }

    state->setFriendPartyGeometry(friendPartyWnd->m_x, friendPartyWnd->m_y, friendPartyWnd->m_w, friendPartyWnd->m_h);

    UIMessengerGroupWnd::DisplayData display{};
    auto& data = cache.messengerUi;
    if (friendPartyWnd->GetDisplayDataForQt(&display)) {
        data.insert(QStringLiteral("title"), ToQString(display.title));
        data.insert(QStringLiteral("summaryTitle"), ToQString(display.summaryTitle));
        data.insert(QStringLiteral("summaryValue"), ToQString(display.summaryValue));
        data.insert(QStringLiteral("summarySecondaryValue"), ToQString(display.summarySecondaryValue));
        data.insert(QStringLiteral("currentTab"), display.currentTab);
        data.insert(QStringLiteral("selectedIndex"), display.selectedIndex);
        data.insert(QStringLiteral("viewOffset"), display.viewOffset);
        data.insert(QStringLiteral("maxViewOffset"), display.maxViewOffset);
        data.insert(QStringLiteral("scrollBarVisible"), display.scrollBarVisible);
        data.insert(QStringLiteral("scrollTrackX"), display.scrollTrackX);
        data.insert(QStringLiteral("scrollTrackY"), display.scrollTrackY);
        data.insert(QStringLiteral("scrollTrackWidth"), display.scrollTrackWidth);
        data.insert(QStringLiteral("scrollTrackHeight"), display.scrollTrackHeight);
        data.insert(QStringLiteral("scrollThumbX"), display.scrollThumbX);
        data.insert(QStringLiteral("scrollThumbY"), display.scrollThumbY);
        data.insert(QStringLiteral("scrollThumbWidth"), display.scrollThumbWidth);
        data.insert(QStringLiteral("scrollThumbHeight"), display.scrollThumbHeight);

        data.insert(QStringLiteral("systemButtons"), WindowButtons(cache.messengerButtons, friendPartyWnd->GetQtSystemButtonCount(),
            [&](int i, auto* out) { return friendPartyWnd->GetQtSystemButtonDisplayForQt(i, out); }));
        data.insert(QStringLiteral("tabs"), WindowButtons(cache.messengerTabs, friendPartyWnd->GetQtTabCount(),
            [&](int i, auto* out) { return friendPartyWnd->GetQtTabDisplayForQt(i, out); }));
        const auto sameRow = [](const auto& a, const auto& b) {
            return a.x == b.x && a.y == b.y && a.width == b.width && a.height == b.height
                && a.selected == b.selected && a.color == b.color && a.name == b.name
                && a.status == b.status && a.detail == b.detail;
        };
        data.insert(QStringLiteral("rows"), cache.messengerRows.get(display.rows, sameRow, [](const auto& row) {
            QVariantMap entry;
            entry.insert(QStringLiteral("x"), row.x);
            entry.insert(QStringLiteral("y"), row.y);
            entry.insert(QStringLiteral("width"), row.width);
            entry.insert(QStringLiteral("height"), row.height);
            entry.insert(QStringLiteral("selected"), row.selected);
            entry.insert(QStringLiteral("color"), row.color);
            entry.insert(QStringLiteral("name"), ToQString(row.name));
            entry.insert(QStringLiteral("status"), ToQString(row.status));
            entry.insert(QStringLiteral("detail"), ToQString(row.detail));
            return entry;
        }));
        data.insert(QStringLiteral("actionButtons"), ConvertButtons(cache.messengerActions, display.actionButtons));
        data.insert("layer",cache.layers.relative(friendPartyWnd));
        UIMessengerGroupWnd::QtButtonDisplay sourceButton{};
        if (friendPartyWnd->GetQtFriendOptionButtonDisplay(&sourceButton)) {
            auto& options = cache.friendOptions;
            options.insert(QStringLiteral("id"), sourceButton.id);
            options.insert(QStringLiteral("x"), sourceButton.x);
            options.insert(QStringLiteral("y"), sourceButton.y);
            options.insert(QStringLiteral("width"), sourceButton.width);
            options.insert(QStringLiteral("height"), sourceButton.height);
            options.insert(QStringLiteral("visible"), sourceButton.visible);
            options.insert(QStringLiteral("label"), ToQString(sourceButton.label));
            options.insert(QStringLiteral("artwork"), QString::fromStdString(sourceButton.artwork));
            options.insert(QStringLiteral("imageWidth"), sourceButton.imageWidth);
            options.insert(QStringLiteral("imageHeight"), sourceButton.imageHeight);
            options.insert(QStringLiteral("state"), sourceButton.state);
            data.insert(QStringLiteral("sourceOptions"), options.finish());
        }
    }

    state->setFriendPartyData(data.finish());
}

void PopulatePartySetupState(QtUiState* state)
{
    if (!state) {
        return;
    }

    const UIPartyOptionWnd* const partySetupWnd = g_windowMgr.m_partyOptionWnd;
    const bool visible = IsGameplayWindowVisible(state, partySetupWnd);
    if (!visible && !state->partySetupVisible()) return;
    state->setPartySetupVisible(visible);
    if (!visible) {
        state->setPartySetupGeometry(0, 0, 0, 0);
        state->setPartySetupData(QVariantMap{});
        return;
    }

    state->setPartySetupGeometry(partySetupWnd->m_x, partySetupWnd->m_y, partySetupWnd->m_w, partySetupWnd->m_h);

    UIPartyOptionWnd::DisplayData display{};
    QVariantMap data;
    if (partySetupWnd->GetDisplayDataForQt(&display)) {
        data.insert(QStringLiteral("title"), ToQString(display.title));
        data.insert(QStringLiteral("showNameEdit"), display.showNameEdit);
        const auto partyName = display.showNameEdit ? QString::fromLocal8Bit(display.nameValue.c_str()) : ToQString(display.nameValue);
        data.insert("nameCursor", int(QString::fromLocal8Bit(display.nameValue.data(), display.nameCursor).size()));
        data.insert(QStringLiteral("nameFocused"), display.nameFocused);
        data.insert(QStringLiteral("nameLabel"), ToQString(display.nameLabel));
        data.insert(QStringLiteral("nameValue"), partyName);
        data.insert(QStringLiteral("nameFieldX"), display.nameFieldX);
        data.insert(QStringLiteral("nameFieldY"), display.nameFieldY);
        data.insert(QStringLiteral("nameFieldWidth"), display.nameFieldWidth);
        data.insert(QStringLiteral("nameFieldHeight"), display.nameFieldHeight);
        data.insert(QStringLiteral("tooltipText"), ToQString(display.tooltipText));
        data.insert(QStringLiteral("tooltipX"), display.tooltipX);
        data.insert(QStringLiteral("tooltipY"), display.tooltipY);

        QVariantList labels;
        labels.reserve(static_cast<qsizetype>(display.labels.size()));
        for (const UIPartyOptionWnd::DisplayLabel& label : display.labels) {
            QVariantMap entry;
            entry.insert(QStringLiteral("x"), label.x);
            entry.insert(QStringLiteral("y"), label.y);
            entry.insert(QStringLiteral("width"), label.width);
            entry.insert(QStringLiteral("height"), label.height);
            entry.insert(QStringLiteral("text"), ToQString(label.text));
            entry.insert(QStringLiteral("header"), label.header);
            labels.push_back(entry);
        }
        data.insert(QStringLiteral("labels"), labels);

        QVariantList choices;
        choices.reserve(static_cast<qsizetype>(display.choices.size()));
        for (const UIPartyOptionWnd::DisplayChoice& choice : display.choices) {
            QVariantMap entry;
            entry.insert(QStringLiteral("groupId"), choice.groupId);
            entry.insert(QStringLiteral("optionId"), choice.optionId);
            entry.insert(QStringLiteral("x"), choice.x);
            entry.insert(QStringLiteral("y"), choice.y);
            entry.insert(QStringLiteral("width"), choice.width);
            entry.insert(QStringLiteral("height"), choice.height);
            entry.insert(QStringLiteral("label"), ToQString(choice.label));
            entry.insert(QStringLiteral("selected"), choice.selected);
            entry.insert(QStringLiteral("enabled"), choice.enabled);
            choices.push_back(entry);
        }
        data.insert(QStringLiteral("choices"), choices);

        QVariantList helpIcons;
        helpIcons.reserve(static_cast<qsizetype>(display.helpIcons.size()));
        for (const UIPartyOptionWnd::DisplayHelpIcon& helpIcon : display.helpIcons) {
            QVariantMap entry;
            entry.insert(QStringLiteral("groupId"), helpIcon.groupId);
            entry.insert(QStringLiteral("x"), helpIcon.x);
            entry.insert(QStringLiteral("y"), helpIcon.y);
            entry.insert(QStringLiteral("width"), helpIcon.width);
            entry.insert(QStringLiteral("height"), helpIcon.height);
            entry.insert(QStringLiteral("hovered"), helpIcon.hovered);
            helpIcons.push_back(entry);
        }
        data.insert(QStringLiteral("helpIcons"), helpIcons);

        QVariantList buttons;
        buttons.reserve(static_cast<qsizetype>(display.buttons.size()));
        for (const UIPartyOptionWnd::QtButtonDisplay& buttonDisplay : display.buttons) {
            QVariantMap button;
            button.insert(QStringLiteral("id"), buttonDisplay.id);
            button.insert(QStringLiteral("x"), buttonDisplay.x);
            button.insert(QStringLiteral("y"), buttonDisplay.y);
            button.insert(QStringLiteral("width"), buttonDisplay.width);
            button.insert(QStringLiteral("height"), buttonDisplay.height);
            button.insert(QStringLiteral("label"), ToQString(buttonDisplay.label));
            button.insert(QStringLiteral("visible"), buttonDisplay.visible);
            button.insert(QStringLiteral("active"), buttonDisplay.active);
            buttons.push_back(button);
        }
        data.insert(QStringLiteral("buttons"), buttons);
    }

    state->setPartySetupData(data);
}

void PopulatePartyInviteState(QtUiState* state)
{
    if (!state) {
        return;
    }

    const UIJoinPartyAcceptWnd* const partyInviteWnd = g_windowMgr.m_joinPartyAcceptWnd;
    const bool visible = IsGameplayWindowVisible(state, partyInviteWnd);
    if (!visible && !state->partyInviteVisible()) return;
    state->setPartyInviteVisible(visible);
    if (!visible) {
        state->setPartyInviteGeometry(0, 0, 0, 0);
        state->setPartyInviteData(QVariantMap{});
        return;
    }

    state->setPartyInviteGeometry(partyInviteWnd->m_x, partyInviteWnd->m_y, partyInviteWnd->m_w, partyInviteWnd->m_h);

    UIJoinPartyAcceptWnd::DisplayData display{};
    QVariantMap data;
    if (partyInviteWnd->GetDisplayDataForQt(&display)) {
        data.insert(QStringLiteral("title"), ToQString(display.title));
        data.insert(QStringLiteral("bodyText"), ToQString(display.bodyText));

        QVariantList messageLines;
        messageLines.reserve(static_cast<qsizetype>(display.messageLines.size()));
        for (const std::string& line : display.messageLines) {
            messageLines.push_back(ToQString(line));
        }
        data.insert(QStringLiteral("messageLines"), messageLines);

        QVariantList buttons;
        buttons.reserve(static_cast<qsizetype>(display.buttons.size()));
        for (const UIJoinPartyAcceptWnd::QtButtonDisplay& buttonDisplay : display.buttons) {
            QVariantMap button;
            button.insert(QStringLiteral("id"), buttonDisplay.id);
            button.insert(QStringLiteral("x"), buttonDisplay.x);
            button.insert(QStringLiteral("y"), buttonDisplay.y);
            button.insert(QStringLiteral("width"), buttonDisplay.width);
            button.insert(QStringLiteral("height"), buttonDisplay.height);
            button.insert(QStringLiteral("label"), ToQString(buttonDisplay.label));
            button.insert(QStringLiteral("active"), buttonDisplay.active);
            buttons.push_back(button);
        }
        data.insert(QStringLiteral("buttons"), buttons);
    }

    state->setPartyInviteData(data);
}

void PopulateEquipState(QtUiState* state, QtUiRowCache& cache)
{
    if (!state) {
        return;
    }

    UIEquipWnd* const equipWnd = g_windowMgr.m_equipWnd;
    const bool visible = IsGameplayWindowVisible(state, equipWnd);
    if (!visible && !state->equipVisible()) return;
    if (!visible) {
        state->setEquipVisible(false);
        state->setEquipGeometry(0, 0, 0, 0);
        state->setEquipMini(false);
        state->setEquipData(QVariantMap{});
        return;
    }

    const auto previewRevision = equipWnd->RefreshLayout();
    state->setEquipGeometry(equipWnd->m_x, equipWnd->m_y, equipWnd->m_w, equipWnd->m_h);
    state->setEquipMini(equipWnd->IsMiniMode());

    UIEquipWnd::DisplayData display{};
    auto& data = cache.equipmentUi;
    if (equipWnd->GetDisplayDataForQt(&display)) {
        data.insert(QStringLiteral("title"), QStringLiteral("Equipment"));
        AddPreviewSettings(data);
        data.insert(QStringLiteral("compact"), equipWnd->IsCompactMode());
        data.insert(QStringLiteral("publicGear"), g_session.m_showEquipmentToOthers);
        data.insert(
            QStringLiteral("previewRevision"),
            QString::number(static_cast<qulonglong>(previewRevision)));
        data.insert(QStringLiteral("systemButtons"), WindowButtons(cache.equipButtons, equipWnd->GetQtSystemButtonCount(),
            [&](int i, auto* out) { return equipWnd->GetQtSystemButtonDisplayForQt(i, out); }));

        data.insert(QStringLiteral("previewX"), display.preview.x);
        data.insert(QStringLiteral("previewY"), display.preview.y);
        data.insert(QStringLiteral("previewWidth"), display.preview.width);
        data.insert(QStringLiteral("previewHeight"), display.preview.height);
        const bool samePosition = cache.equipX == equipWnd->m_x && cache.equipY == equipWnd->m_y;
        cache.equipX = equipWnd->m_x;
        cache.equipY = equipWnd->m_y;
        data.insert(QStringLiteral("slots"), cache.equipment.get(display.displaySlots,
            [samePosition](const auto& a, const auto& b) {
                const auto sameRect = [](const auto& x, const auto& y) {
                    return x.x == y.x && x.y == y.y && x.width == y.width && x.height == y.height;
                };
                return samePosition && sameRect(a,b) && sameRect(a.card,b.card) && sameRect(a.name,b.name)
                    && a.occupied == b.occupied && a.hovered == b.hovered && a.leftColumn == b.leftColumn
                    && a.itemId == b.itemId && a.label == b.label && a.slotName == b.slotName;
            },
            [equipWnd](const UIEquipWnd::DisplaySlot& slot) {
                QVariantMap entry;
                entry.insert(QStringLiteral("x"), slot.x);
                entry.insert(QStringLiteral("y"), slot.y);
                entry.insert(QStringLiteral("width"), slot.width);
                entry.insert(QStringLiteral("height"), slot.height);
                entry.insert(QStringLiteral("occupied"), slot.occupied);
                entry.insert(QStringLiteral("hovered"), slot.hovered);
                entry.insert(QStringLiteral("leftColumn"), slot.leftColumn);
                entry.insert(QStringLiteral("itemId"), static_cast<uint>(slot.itemId));
                entry.insert(QStringLiteral("label"), ToQString(slot.label));
                entry.insert(QStringLiteral("slotName"), ToQString(slot.slotName));
                entry.insert(QStringLiteral("cardX"), equipWnd->m_x + slot.card.x);
                entry.insert(QStringLiteral("cardY"), equipWnd->m_y + slot.card.y);
                entry.insert(QStringLiteral("cardWidth"), slot.card.width);
                entry.insert(QStringLiteral("cardHeight"), slot.card.height);
                entry.insert(QStringLiteral("nameX"), equipWnd->m_x + slot.name.x);
                entry.insert(QStringLiteral("nameY"), equipWnd->m_y + slot.name.y);
                entry.insert(QStringLiteral("nameWidth"), slot.name.width);
                entry.insert(QStringLiteral("nameHeight"), slot.name.height);
                return entry;
            }));
    }
    state->setEquipData(data.finish());
    // The preview is uncached. Show it only after publishing the real
    // revision and dimensions, avoiding a throwaway revision-zero render.
    state->setEquipVisible(true);
}

void PopulateSkillListState(QtUiState* state)
{
    if (!state) {
        return;
    }

    const UISkillListWnd* const skillWnd = g_windowMgr.m_skillListWnd;
    const bool visible = IsGameplayWindowVisible(state, skillWnd);
    if (!visible && !state->skillListVisible()) return;
    if (!visible) {
        state->setSkillListVisible(false);
        state->setSkillListGeometry(0, 0, 0, 0);
        state->setSkillListData(QVariantMap{});
        state->setSkillTreeHover({});
        return;
    }

    state->setSkillListGeometry(skillWnd->m_x, skillWnd->m_y, skillWnd->m_w, skillWnd->m_h);

    using Clock = std::chrono::steady_clock;
    const bool profile = DebugLogEnabled(DebugLogPerformance);
    const auto start = profile ? Clock::now() : Clock::time_point{};
    const QVariantMap treeData = skillWnd->GetTreeDataForQt();
    if (!treeData.isEmpty()) {
        const auto built = profile ? Clock::now() : Clock::time_point{};
        state->setSkillTreeView(treeData);
        state->setSkillListData(treeData);
        state->setSkillTreeHover(skillWnd->GetTreeHoverForQt());
        state->setSkillListVisible(true);
        if (profile) {
            const auto end = Clock::now();
            if (end - start >= std::chrono::milliseconds(1)) {
                DbgLog("[QtSync] skill tree nodes=%d projection=%.3fms publish=%.3fms\n",
                    static_cast<int>(treeData.value(QStringLiteral("nodes")).toList().size()),
                    std::chrono::duration<double, std::milli>(built - start).count(),
                    std::chrono::duration<double, std::milli>(end - built).count());
            }
        }
        return;
    }
    state->setSkillTreeHover({});

    UISkillListWnd::DisplayData display{};
    QVariantMap data;
    if (skillWnd->GetDisplayDataForQt(&display)) {
        data.insert(QStringLiteral("title"), QStringLiteral("Skill Tree"));
        QVariantList systemButtons;
        systemButtons.reserve(skillWnd->GetQtSystemButtonCount());
        for (int index = 0; index < skillWnd->GetQtSystemButtonCount(); ++index) {
            UISkillListWnd::QtButtonDisplay buttonDisplay{};
            if (!skillWnd->GetQtSystemButtonDisplayForQt(index, &buttonDisplay)) {
                continue;
            }

            QVariantMap button;
            button.insert(QStringLiteral("id"), buttonDisplay.id);
            button.insert(QStringLiteral("x"), buttonDisplay.x);
            button.insert(QStringLiteral("y"), buttonDisplay.y);
            button.insert(QStringLiteral("width"), buttonDisplay.width);
            button.insert(QStringLiteral("height"), buttonDisplay.height);
            button.insert(QStringLiteral("label"), ToQString(buttonDisplay.label));
            button.insert(QStringLiteral("visible"), buttonDisplay.visible);
            systemButtons.push_back(button);
        }
        data.insert(QStringLiteral("systemButtons"), systemButtons);

        data.insert(QStringLiteral("skillPointCount"), display.skillPointCount);
        data.insert(QStringLiteral("skillPointText"), QStringLiteral("Skill Point : %1").arg(display.skillPointCount));
        data.insert(QStringLiteral("upgradeLabel"), QStringLiteral("+"));
        data.insert(QStringLiteral("viewOffset"), display.viewOffset);
        data.insert(QStringLiteral("maxViewOffset"), display.maxViewOffset);
        data.insert(QStringLiteral("scrollBarVisible"), display.scrollBarVisible);
        data.insert(QStringLiteral("scrollTrackX"), display.scrollTrackX);
        data.insert(QStringLiteral("scrollTrackY"), display.scrollTrackY);
        data.insert(QStringLiteral("scrollTrackWidth"), display.scrollTrackWidth);
        data.insert(QStringLiteral("scrollTrackHeight"), display.scrollTrackHeight);
        data.insert(QStringLiteral("scrollThumbX"), display.scrollThumbX);
        data.insert(QStringLiteral("scrollThumbY"), display.scrollThumbY);
        data.insert(QStringLiteral("scrollThumbWidth"), display.scrollThumbWidth);
        data.insert(QStringLiteral("scrollThumbHeight"), display.scrollThumbHeight);

        QVariantList rows;
        rows.reserve(static_cast<qsizetype>(display.rows.size()));
        for (const UISkillListWnd::DisplayRow& row : display.rows) {
            QVariantMap entry;
            entry.insert(QStringLiteral("skillId"), row.skillId);
            entry.insert(QStringLiteral("x"), row.x);
            entry.insert(QStringLiteral("y"), row.y);
            entry.insert(QStringLiteral("width"), row.width);
            entry.insert(QStringLiteral("height"), row.height);
            entry.insert(QStringLiteral("iconVisible"), row.iconVisible);
            entry.insert(QStringLiteral("selected"), row.selected);
            entry.insert(QStringLiteral("hovered"), row.hovered);
            entry.insert(QStringLiteral("upgradeVisible"), row.upgradeVisible);
            entry.insert(QStringLiteral("upgradePressed"), row.upgradePressed);
            entry.insert(QStringLiteral("upgradeX"), row.upgradeX);
            entry.insert(QStringLiteral("upgradeY"), row.upgradeY);
            entry.insert(QStringLiteral("upgradeWidth"), row.upgradeWidth);
            entry.insert(QStringLiteral("upgradeHeight"), row.upgradeHeight);
            entry.insert(QStringLiteral("name"), ToQString(row.name));
            entry.insert(QStringLiteral("levelText"), ToQString(row.levelText));
            entry.insert(QStringLiteral("rightText"), ToQString(row.rightText));
            rows.push_back(entry);
        }
        data.insert(QStringLiteral("rows"), rows);

        QVariantList buttons;
        buttons.reserve(static_cast<qsizetype>(display.bottomButtons.size()));
        for (const UISkillListWnd::DisplayButton& button : display.bottomButtons) {
            QVariantMap entry;
            entry.insert(QStringLiteral("x"), button.x);
            entry.insert(QStringLiteral("y"), button.y);
            entry.insert(QStringLiteral("width"), button.width);
            entry.insert(QStringLiteral("height"), button.height);
            entry.insert(QStringLiteral("hovered"), button.hovered);
            entry.insert(QStringLiteral("pressed"), button.pressed);
            entry.insert(QStringLiteral("label"), ToQString(button.label));
            buttons.push_back(entry);
        }
        data.insert(QStringLiteral("bottomButtons"), buttons);
    }
    state->setSkillListData(data);
    state->setSkillListVisible(true);
}

QVariantMap BuildItemDetailData(const UIItemInfoWnd* itemInfoWnd)
{
    UIItemInfoWnd::DisplayData display{};
    QVariantMap data;
    if (itemInfoWnd->GetDisplayDataForQt(&display)) {
        data.insert(QStringLiteral("title"), ToQString(display.title));
        data.insert(QStringLiteral("itemId"), static_cast<uint>(display.itemId));
        data.insert(QStringLiteral("identified"), display.identified);
        data.insert(QStringLiteral("name"), ToQString(display.name));
        data.insert(QStringLiteral("previewUsesCollection"), display.previewUsesCollection);
        data.insert(QStringLiteral("description"), ToQString(display.description));
        const auto localRect=[&](const RECT& r) {
            return QVariantMap{{"x",static_cast<int>(r.left-itemInfoWnd->m_x)},{"y",static_cast<int>(r.top-itemInfoWnd->m_y)},
                {"width",static_cast<int>(r.right-r.left)},{"height",static_cast<int>(r.bottom-r.top)}};
        };
        data.insert(QStringLiteral("previewRect"),localRect(display.previewRect));
        data.insert(QStringLiteral("nameRect"),localRect(display.nameRect));
        data.insert(QStringLiteral("descriptionRect"),localRect(display.descriptionRect));
        data.insert(QStringLiteral("descriptionGeneration"),display.descriptionGeneration);
        data.insert(QStringLiteral("slotTooltip"),ToQString(display.slotTooltip));
        data.insert(QStringLiteral("slotTooltipX"),static_cast<int>(display.slotTooltipAnchor.left));
        data.insert(QStringLiteral("slotTooltipY"),static_cast<int>(display.slotTooltipAnchor.top));

        QVariantList detailLines;
        detailLines.reserve(static_cast<qsizetype>(display.detailLines.size()));
        for (const std::string& line : display.detailLines) {
            detailLines.push_back(ToQString(line));
        }
        data.insert(QStringLiteral("detailLines"), detailLines);

        QVariantMap closeButton;
        closeButton.insert(QStringLiteral("x"), display.closeButton.x);
        closeButton.insert(QStringLiteral("y"), display.closeButton.y);
        closeButton.insert(QStringLiteral("width"), display.closeButton.width);
        closeButton.insert(QStringLiteral("height"), display.closeButton.height);
        closeButton.insert(QStringLiteral("hovered"), display.closeButton.hovered);
        closeButton.insert(QStringLiteral("pressed"), display.closeButton.pressed);
        closeButton.insert(QStringLiteral("label"), ToQString(display.closeButton.label));
        data.insert(QStringLiteral("closeButton"), closeButton);

        QVariantMap graphicsButton;
        graphicsButton.insert(QStringLiteral("x"), display.graphicsButton.x);
        graphicsButton.insert(QStringLiteral("y"), display.graphicsButton.y);
        graphicsButton.insert(QStringLiteral("width"), display.graphicsButton.width);
        graphicsButton.insert(QStringLiteral("height"), display.graphicsButton.height);
        graphicsButton.insert(QStringLiteral("hovered"), display.graphicsButton.hovered);
        graphicsButton.insert(QStringLiteral("pressed"), display.graphicsButton.pressed);
        graphicsButton.insert(QStringLiteral("enabled"), display.graphicsButton.enabled);
        graphicsButton.insert(QStringLiteral("visible"), display.graphicsButton.visible);
        graphicsButton.insert(QStringLiteral("label"), ToQString(display.graphicsButton.label));
        data.insert(QStringLiteral("graphicsButton"), graphicsButton);

        QVariantList slotList;
        slotList.reserve(static_cast<qsizetype>(display.slotEntries.size()));
        for (const UIItemInfoWnd::DisplaySlot& slot : display.slotEntries) {
            QVariantMap entry;
            entry.insert(QStringLiteral("x"), slot.x);
            entry.insert(QStringLiteral("y"), slot.y);
            entry.insert(QStringLiteral("width"), slot.width);
            entry.insert(QStringLiteral("height"), slot.height);
            entry.insert(QStringLiteral("available"), slot.available);
            entry.insert(QStringLiteral("occupied"), slot.occupied);
            entry.insert(QStringLiteral("hovered"), slot.hovered);
            entry.insert(QStringLiteral("itemId"), static_cast<uint>(slot.itemId));
            entry.insert(QStringLiteral("tooltip"), ToQString(slot.tooltip));
            slotList.push_back(entry);
        }
        data.insert(QStringLiteral("slots"), slotList);
    }
    return data;
}

void PopulateItemCollectionState(QtUiState* state, double layer);

void PopulateItemInfoState(QtUiState* state, const WindowLayers& layers)
{
    if(!state)return;
    auto* main=g_windowMgr.m_itemInfoWnd;
    auto* card=g_windowMgr.m_cardInfoWnd;
    if(main)main->RefreshBoundItem();
    if(card)card->RefreshBoundItem();
    auto* obtain=g_windowMgr.m_itemObtainWnd;
    PopulateItemCollectionState(state, layers.relative(g_windowMgr.m_itemCollectionWnd));
    const bool mainVisible=IsGameplayWindowVisible(state,main)&&main->HasContent();
    state->setItemInfoVisible(mainVisible);
    if(mainVisible) {
        state->setItemInfoGeometry(main->m_x,main->m_y,main->m_w,main->m_h);
        auto data=BuildItemDetailData(main);data.insert("layer",layers.relative(main));
        state->setItemInfoData(data);
    } else {
        state->setItemInfoGeometry(0,0,0,0);
        state->setItemInfoData(QVariantMap{});
    }
    if(IsGameplayWindowVisible(state,card)&&card->HasItem()) {
        auto data=BuildItemDetailData(card);
        data.insert("visible",true);data.insert("x",card->m_x);data.insert("y",card->m_y);
        data.insert("width",card->m_w);data.insert("height",card->m_h);data.insert("layer",layers.relative(card));
        state->setCardInfoData(data);
    } else state->setCardInfoData(QVariantMap{});
    UINotifyItemObtainWnd::DisplayData display;
    if(IsGameplayWindowVisible(state,obtain))obtain->RefreshContent();
    if(IsGameplayWindowVisible(state,obtain)&&obtain->GetDisplayDataForQt(&display)) {
        QVariantMap data{{"visible",true},{"x",obtain->m_x},{"y",obtain->m_y},
            {"width",obtain->m_w},{"height",obtain->m_h},{"layer",layers.relative(obtain)},
            {"itemId",display.itemId},{"identified",display.identified},
            {"text",ToQString(display.text)},{"sizingText",ToQString(display.sizingText)}};
        QVariantList runs;
        for(const auto& run:display.runs)runs.push_back(QVariantMap{{"text",ToQString(run.text)},
            {"x",run.x},{"y",run.y},{"width",run.width},{"colorARGB",run.color},
            {"color",QColor::fromRgba(run.color)}});
        // The native runs may be split per character or already truncated.
        // Let Qt shape and wrap the complete message in the actual display font.
        QString styled;
        for (const auto& segment : obtain->GetTextSegments()) {
            const QString text = ToQString(segment.text).toHtmlEscaped();
            if (segment.color == 0xff000000u)
                styled += text;
            else
                styled += QStringLiteral("<font color=\"%1\">%2</font>")
                    .arg(QColor::fromRgba(segment.color).name(), text);
        }
        data.insert("styledText", styled);
        data.insert("runs",runs);state->setItemObtainData(data);
    } else state->setItemObtainData(QVariantMap{});
}

void PopulateSkillDescribeState(QtUiState* state, const WindowLayers& layers)
{
    if (!state) {
        return;
    }

    const UISkillDescribeWnd* const skillDescribeWnd = g_windowMgr.m_skillDescribeWnd;
    const bool visible = IsGameplayWindowVisible(state, skillDescribeWnd) && skillDescribeWnd->HasSkill();
    if (!visible && !state->skillDescribeVisible()) return;
    state->setSkillDescribeVisible(visible);
    if (!visible) {
        state->setSkillDescribeGeometry(0, 0, 0, 0);
        state->setSkillDescribeData(QVariantMap{});
        return;
    }

    state->setSkillDescribeGeometry(skillDescribeWnd->m_x, skillDescribeWnd->m_y, skillDescribeWnd->m_w, skillDescribeWnd->m_h);

    UISkillDescribeWnd::DisplayData display{};
    QVariantMap data;
    data.insert(QStringLiteral("layer"), layers.relative(skillDescribeWnd));
    if (skillDescribeWnd->GetDisplayDataForQt(&display)) {
        data.insert(QStringLiteral("title"), ToQString(display.title));
        data.insert(QStringLiteral("skillId"), display.skillId);
        data.insert(QStringLiteral("name"), ToQString(display.name));
        data.insert(QStringLiteral("description"), ToQString(display.description));
        data.insert(QStringLiteral("descriptionX"), display.descriptionX);
        data.insert(QStringLiteral("descriptionY"), display.descriptionY);
        data.insert(QStringLiteral("descriptionWidth"), display.descriptionWidth);
        data.insert(QStringLiteral("descriptionHeight"), display.descriptionHeight);
        data.insert(QStringLiteral("descriptionContentHeight"), display.descriptionContentHeight);
        data.insert(QStringLiteral("descriptionScrollOffset"), display.descriptionScrollOffset);

        data.insert(QStringLiteral("level"), display.level);
        data.insert(QStringLiteral("maxLevel"), display.maxLevel);
        data.insert(QStringLiteral("spCost"), display.spCost);
        data.insert(QStringLiteral("range"), display.range);
        data.insert(QStringLiteral("passive"), display.passive);

        QVariantMap closeButton;
        closeButton.insert(QStringLiteral("x"), display.closeButton.x);
        closeButton.insert(QStringLiteral("y"), display.closeButton.y);
        closeButton.insert(QStringLiteral("width"), display.closeButton.width);
        closeButton.insert(QStringLiteral("height"), display.closeButton.height);
        closeButton.insert(QStringLiteral("hovered"), display.closeButton.hovered);
        closeButton.insert(QStringLiteral("pressed"), display.closeButton.pressed);
        closeButton.insert(QStringLiteral("label"), ToQString(display.closeButton.label));
        data.insert(QStringLiteral("closeButton"), closeButton);

        QVariantMap descriptionScrollBar;
        descriptionScrollBar.insert(QStringLiteral("visible"), display.descriptionScrollBar.visible);
        descriptionScrollBar.insert(QStringLiteral("trackX"), display.descriptionScrollBar.trackX);
        descriptionScrollBar.insert(QStringLiteral("trackY"), display.descriptionScrollBar.trackY);
        descriptionScrollBar.insert(QStringLiteral("trackWidth"), display.descriptionScrollBar.trackWidth);
        descriptionScrollBar.insert(QStringLiteral("trackHeight"), display.descriptionScrollBar.trackHeight);
        descriptionScrollBar.insert(QStringLiteral("thumbX"), display.descriptionScrollBar.thumbX);
        descriptionScrollBar.insert(QStringLiteral("thumbY"), display.descriptionScrollBar.thumbY);
        descriptionScrollBar.insert(QStringLiteral("thumbWidth"), display.descriptionScrollBar.thumbWidth);
        descriptionScrollBar.insert(QStringLiteral("thumbHeight"), display.descriptionScrollBar.thumbHeight);
        data.insert(QStringLiteral("descriptionScrollBar"), descriptionScrollBar);
    }
    state->setSkillDescribeData(data);
}

void PopulateItemCollectionState(QtUiState* state, double layer)
{
    if (!state) {
        return;
    }

    const UIItemCollectionWnd* const itemCollectionWnd = g_windowMgr.m_itemCollectionWnd;
    const bool visible = IsGameplayWindowVisible(state, itemCollectionWnd) && itemCollectionWnd->HasItem();
    if (!visible && !state->itemCollectionVisible()) return;
    state->setItemCollectionVisible(visible);
    if (!visible) {
        state->setItemCollectionGeometry(0, 0, 0, 0);
        state->setItemCollectionData(QVariantMap{});
        return;
    }

    state->setItemCollectionGeometry(itemCollectionWnd->m_x, itemCollectionWnd->m_y, itemCollectionWnd->m_w, itemCollectionWnd->m_h);

    UIItemCollectionWnd::DisplayData display{};
    QVariantMap data;
    if (itemCollectionWnd->GetDisplayDataForQt(&display)) {
        data.insert(QStringLiteral("layer"), layer);
        data.insert(QStringLiteral("title"), ToQString(display.title));
        data.insert(QStringLiteral("itemId"), static_cast<uint>(display.itemId));
        data.insert(QStringLiteral("mainUsesIllust"), display.mainUsesIllust);
        data.insert(QStringLiteral("mainUsesCollection"), display.mainUsesCollection);

        QVariantMap closeButton;
        closeButton.insert(QStringLiteral("x"), display.closeButton.x);
        closeButton.insert(QStringLiteral("y"), display.closeButton.y);
        closeButton.insert(QStringLiteral("width"), display.closeButton.width);
        closeButton.insert(QStringLiteral("height"), display.closeButton.height);
        closeButton.insert(QStringLiteral("hovered"), display.closeButton.hovered);
        closeButton.insert(QStringLiteral("pressed"), display.closeButton.pressed);
        closeButton.insert(QStringLiteral("label"), ToQString(display.closeButton.label));
        data.insert(QStringLiteral("closeButton"), closeButton);
    }
    state->setItemCollectionData(data);
}

void PopulateItemIdentifyState(QtUiState* state)
{
    if (!state) {
        return;
    }

    const UIItemIdentifyWnd* const itemIdentifyWnd = g_windowMgr.m_itemIdentifyWnd;
    const bool visible = IsGameplayWindowVisible(state, itemIdentifyWnd);
    if (!visible && !state->itemIdentifyVisible()) return;
    state->setItemIdentifyVisible(visible);
    if (!visible) {
        state->setItemIdentifyGeometry(0, 0, 0, 0);
        state->setItemIdentifyData(QVariantMap{});
        return;
    }

    state->setItemIdentifyGeometry(itemIdentifyWnd->m_x, itemIdentifyWnd->m_y, itemIdentifyWnd->m_w, itemIdentifyWnd->m_h);

    UIItemIdentifyWnd::DisplayData display{};
    QVariantMap data;
    if (itemIdentifyWnd->GetDisplayDataForQt(&display)) {
        data.insert(QStringLiteral("title"), ToQString(display.title));
        data.insert(QStringLiteral("emptyText"), ToQString(display.emptyText));

        QVariantMap closeButton;
        closeButton.insert(QStringLiteral("x"), display.closeButton.x);
        closeButton.insert(QStringLiteral("y"), display.closeButton.y);
        closeButton.insert(QStringLiteral("width"), display.closeButton.width);
        closeButton.insert(QStringLiteral("height"), display.closeButton.height);
        closeButton.insert(QStringLiteral("hovered"), display.closeButton.hovered);
        closeButton.insert(QStringLiteral("pressed"), display.closeButton.pressed);
        closeButton.insert(QStringLiteral("label"), ToQString(display.closeButton.label));
        data.insert(QStringLiteral("closeButton"), closeButton);

        QVariantMap okButton;
        okButton.insert(QStringLiteral("x"), display.okButton.x);
        okButton.insert(QStringLiteral("y"), display.okButton.y);
        okButton.insert(QStringLiteral("width"), display.okButton.width);
        okButton.insert(QStringLiteral("height"), display.okButton.height);
        okButton.insert(QStringLiteral("hovered"), display.okButton.hovered);
        okButton.insert(QStringLiteral("pressed"), display.okButton.pressed);
        okButton.insert(QStringLiteral("enabled"), display.okButton.enabled);
        okButton.insert(QStringLiteral("label"), ToQString(display.okButton.label));
        data.insert(QStringLiteral("okButton"), okButton);

        QVariantMap cancelButton;
        cancelButton.insert(QStringLiteral("x"), display.cancelButton.x);
        cancelButton.insert(QStringLiteral("y"), display.cancelButton.y);
        cancelButton.insert(QStringLiteral("width"), display.cancelButton.width);
        cancelButton.insert(QStringLiteral("height"), display.cancelButton.height);
        cancelButton.insert(QStringLiteral("hovered"), display.cancelButton.hovered);
        cancelButton.insert(QStringLiteral("pressed"), display.cancelButton.pressed);
        cancelButton.insert(QStringLiteral("label"), ToQString(display.cancelButton.label));
        data.insert(QStringLiteral("cancelButton"), cancelButton);

        QVariantList rows;
        rows.reserve(static_cast<qsizetype>(display.rows.size()));
        for (const UIItemIdentifyWnd::DisplayRow& row : display.rows) {
            QVariantMap entry;
            entry.insert(QStringLiteral("itemIndex"), static_cast<uint>(row.itemIndex));
            entry.insert(QStringLiteral("itemId"), static_cast<uint>(row.itemId));
            entry.insert(QStringLiteral("identified"), row.identified);
            entry.insert(QStringLiteral("x"), row.x);
            entry.insert(QStringLiteral("y"), row.y);
            entry.insert(QStringLiteral("width"), row.width);
            entry.insert(QStringLiteral("height"), row.height);
            entry.insert(QStringLiteral("hovered"), row.hovered);
            entry.insert(QStringLiteral("selected"), row.selected);
            entry.insert(QStringLiteral("count"), row.count);
            entry.insert(QStringLiteral("label"), ToQString(row.label));
            rows.push_back(entry);
        }
        data.insert(QStringLiteral("rows"), rows);

        QVariantMap scrollBar;
        scrollBar.insert(QStringLiteral("visible"), display.scrollBar.visible);
        scrollBar.insert(QStringLiteral("trackX"), display.scrollBar.trackX);
        scrollBar.insert(QStringLiteral("trackY"), display.scrollBar.trackY);
        scrollBar.insert(QStringLiteral("trackWidth"), display.scrollBar.trackWidth);
        scrollBar.insert(QStringLiteral("trackHeight"), display.scrollBar.trackHeight);
        scrollBar.insert(QStringLiteral("thumbX"), display.scrollBar.thumbX);
        scrollBar.insert(QStringLiteral("thumbY"), display.scrollBar.thumbY);
        scrollBar.insert(QStringLiteral("thumbWidth"), display.scrollBar.thumbWidth);
        scrollBar.insert(QStringLiteral("thumbHeight"), display.scrollBar.thumbHeight);
        data.insert(QStringLiteral("scrollBar"), scrollBar);
    }
    state->setItemIdentifyData(data);
}

void PopulateSkillSelectState(QtUiState* state)
{
    if (!state) {
        return;
    }

    const UISkillSelectWnd* const skillSelectWnd = g_windowMgr.m_skillSelectWnd;
    const bool visible = IsGameplayWindowVisible(state, skillSelectWnd);
    if (!visible && !state->skillSelectVisible()) return;
    state->setSkillSelectVisible(visible);
    if (!visible) {
        state->setSkillSelectGeometry(0, 0, 0, 0);
        state->setSkillSelectData(QVariantMap{});
        return;
    }

    state->setSkillSelectGeometry(skillSelectWnd->m_x, skillSelectWnd->m_y, skillSelectWnd->m_w, skillSelectWnd->m_h);

    UISkillSelectWnd::DisplayData display{};
    QVariantMap data;
    if (skillSelectWnd->GetDisplayDataForQt(&display)) {
        data.insert(QStringLiteral("title"), ToQString(display.title));
        data.insert(QStringLiteral("emptyText"), ToQString(display.emptyText));
        data.insert(QStringLiteral("recipeDescription"), ToQString(display.recipeDescription));
        data.insert(QStringLiteral("recipeHeight"), display.recipeHeight);
        data.insert(QStringLiteral("productionConfirmation"), display.productionConfirmation);
        QVariantList materialSlots;
        for (const auto& slot : display.materialSlots) {
            materialSlots.push_back(QVariantMap{
                {QStringLiteral("itemId"), slot.itemId}, {QStringLiteral("x"), slot.x},
                {QStringLiteral("y"), slot.y}, {QStringLiteral("width"), slot.width},
                {QStringLiteral("height"), slot.height},
            });
        }
        data.insert(QStringLiteral("materialSlots"), materialSlots);

        QVariantMap closeButton;
        closeButton.insert(QStringLiteral("x"), display.closeButton.x);
        closeButton.insert(QStringLiteral("y"), display.closeButton.y);
        closeButton.insert(QStringLiteral("width"), display.closeButton.width);
        closeButton.insert(QStringLiteral("height"), display.closeButton.height);
        closeButton.insert(QStringLiteral("hovered"), display.closeButton.hovered);
        closeButton.insert(QStringLiteral("pressed"), display.closeButton.pressed);
        closeButton.insert(QStringLiteral("label"), ToQString(display.closeButton.label));
        data.insert(QStringLiteral("closeButton"), closeButton);

        QVariantMap okButton;
        okButton.insert(QStringLiteral("x"), display.okButton.x);
        okButton.insert(QStringLiteral("y"), display.okButton.y);
        okButton.insert(QStringLiteral("width"), display.okButton.width);
        okButton.insert(QStringLiteral("height"), display.okButton.height);
        okButton.insert(QStringLiteral("hovered"), display.okButton.hovered);
        okButton.insert(QStringLiteral("pressed"), display.okButton.pressed);
        okButton.insert(QStringLiteral("enabled"), display.okButton.enabled);
        okButton.insert(QStringLiteral("label"), ToQString(display.okButton.label));
        data.insert(QStringLiteral("okButton"), okButton);

        QVariantMap cancelButton;
        cancelButton.insert(QStringLiteral("x"), display.cancelButton.x);
        cancelButton.insert(QStringLiteral("y"), display.cancelButton.y);
        cancelButton.insert(QStringLiteral("width"), display.cancelButton.width);
        cancelButton.insert(QStringLiteral("height"), display.cancelButton.height);
        cancelButton.insert(QStringLiteral("hovered"), display.cancelButton.hovered);
        cancelButton.insert(QStringLiteral("pressed"), display.cancelButton.pressed);
        cancelButton.insert(QStringLiteral("label"), ToQString(display.cancelButton.label));
        data.insert(QStringLiteral("cancelButton"), cancelButton);

        QVariantList rows;
        rows.reserve(static_cast<qsizetype>(display.rows.size()));
        for (const UISkillSelectWnd::DisplayRow& row : display.rows) {
            QVariantMap entry;
            entry.insert(QStringLiteral("itemId"), static_cast<uint>(row.itemId));
            entry.insert(QStringLiteral("identified"), row.identified);
            entry.insert(QStringLiteral("showIcon"), row.showIcon);
            entry.insert(QStringLiteral("x"), row.x);
            entry.insert(QStringLiteral("y"), row.y);
            entry.insert(QStringLiteral("width"), row.width);
            entry.insert(QStringLiteral("height"), row.height);
            entry.insert(QStringLiteral("hovered"), row.hovered);
            entry.insert(QStringLiteral("selected"), row.selected);
            entry.insert(QStringLiteral("count"), row.count);
            entry.insert(QStringLiteral("label"), ToQString(row.label));
            rows.push_back(entry);
        }
        data.insert(QStringLiteral("rows"), rows);

        QVariantMap scrollBar;
        scrollBar.insert(QStringLiteral("visible"), display.scrollBar.visible);
        scrollBar.insert(QStringLiteral("trackX"), display.scrollBar.trackX);
        scrollBar.insert(QStringLiteral("trackY"), display.scrollBar.trackY);
        scrollBar.insert(QStringLiteral("trackWidth"), display.scrollBar.trackWidth);
        scrollBar.insert(QStringLiteral("trackHeight"), display.scrollBar.trackHeight);
        scrollBar.insert(QStringLiteral("thumbX"), display.scrollBar.thumbX);
        scrollBar.insert(QStringLiteral("thumbY"), display.scrollBar.thumbY);
        scrollBar.insert(QStringLiteral("thumbWidth"), display.scrollBar.thumbWidth);
        scrollBar.insert(QStringLiteral("thumbHeight"), display.scrollBar.thumbHeight);
        data.insert(QStringLiteral("scrollBar"), scrollBar);
    }
    state->setSkillSelectData(data);
}

void PopulateItemCompositionState(QtUiState* state)
{
    if (!state) {
        return;
    }

    const UIItemCompositionWnd* const itemCompositionWnd = g_windowMgr.m_itemCompositionWnd;
    const bool visible = IsGameplayWindowVisible(state, itemCompositionWnd);
    if (!visible && !state->itemCompositionVisible()) return;
    state->setItemCompositionVisible(visible);
    if (!visible) {
        state->setItemCompositionGeometry(0, 0, 0, 0);
        state->setItemCompositionData(QVariantMap{});
        return;
    }

    state->setItemCompositionGeometry(itemCompositionWnd->m_x, itemCompositionWnd->m_y, itemCompositionWnd->m_w, itemCompositionWnd->m_h);

    UIItemCompositionWnd::DisplayData display{};
    QVariantMap data;
    if (itemCompositionWnd->GetDisplayDataForQt(&display)) {
        data.insert(QStringLiteral("title"), ToQString(display.title));
        data.insert(QStringLiteral("emptyText"), ToQString(display.emptyText));

        QVariantMap closeButton;
        closeButton.insert(QStringLiteral("x"), display.closeButton.x);
        closeButton.insert(QStringLiteral("y"), display.closeButton.y);
        closeButton.insert(QStringLiteral("width"), display.closeButton.width);
        closeButton.insert(QStringLiteral("height"), display.closeButton.height);
        closeButton.insert(QStringLiteral("hovered"), display.closeButton.hovered);
        closeButton.insert(QStringLiteral("pressed"), display.closeButton.pressed);
        closeButton.insert(QStringLiteral("label"), ToQString(display.closeButton.label));
        data.insert(QStringLiteral("closeButton"), closeButton);

        QVariantMap okButton;
        okButton.insert(QStringLiteral("x"), display.okButton.x);
        okButton.insert(QStringLiteral("y"), display.okButton.y);
        okButton.insert(QStringLiteral("width"), display.okButton.width);
        okButton.insert(QStringLiteral("height"), display.okButton.height);
        okButton.insert(QStringLiteral("hovered"), display.okButton.hovered);
        okButton.insert(QStringLiteral("pressed"), display.okButton.pressed);
        okButton.insert(QStringLiteral("enabled"), display.okButton.enabled);
        okButton.insert(QStringLiteral("label"), ToQString(display.okButton.label));
        data.insert(QStringLiteral("okButton"), okButton);

        QVariantMap cancelButton;
        cancelButton.insert(QStringLiteral("x"), display.cancelButton.x);
        cancelButton.insert(QStringLiteral("y"), display.cancelButton.y);
        cancelButton.insert(QStringLiteral("width"), display.cancelButton.width);
        cancelButton.insert(QStringLiteral("height"), display.cancelButton.height);
        cancelButton.insert(QStringLiteral("hovered"), display.cancelButton.hovered);
        cancelButton.insert(QStringLiteral("pressed"), display.cancelButton.pressed);
        cancelButton.insert(QStringLiteral("label"), ToQString(display.cancelButton.label));
        data.insert(QStringLiteral("cancelButton"), cancelButton);

        QVariantList rows;
        rows.reserve(static_cast<qsizetype>(display.rows.size()));
        for (const UIItemCompositionWnd::DisplayRow& row : display.rows) {
            QVariantMap entry;
            entry.insert(QStringLiteral("itemIndex"), static_cast<uint>(row.itemIndex));
            entry.insert(QStringLiteral("itemId"), static_cast<uint>(row.itemId));
            entry.insert(QStringLiteral("identified"), row.identified);
            entry.insert(QStringLiteral("x"), row.x);
            entry.insert(QStringLiteral("y"), row.y);
            entry.insert(QStringLiteral("width"), row.width);
            entry.insert(QStringLiteral("height"), row.height);
            entry.insert(QStringLiteral("hovered"), row.hovered);
            entry.insert(QStringLiteral("selected"), row.selected);
            entry.insert(QStringLiteral("count"), row.count);
            entry.insert(QStringLiteral("label"), ToQString(row.label));
            rows.push_back(entry);
        }
        data.insert(QStringLiteral("rows"), rows);

        QVariantMap scrollBar;
        scrollBar.insert(QStringLiteral("visible"), display.scrollBar.visible);
        scrollBar.insert(QStringLiteral("trackX"), display.scrollBar.trackX);
        scrollBar.insert(QStringLiteral("trackY"), display.scrollBar.trackY);
        scrollBar.insert(QStringLiteral("trackWidth"), display.scrollBar.trackWidth);
        scrollBar.insert(QStringLiteral("trackHeight"), display.scrollBar.trackHeight);
        scrollBar.insert(QStringLiteral("thumbX"), display.scrollBar.thumbX);
        scrollBar.insert(QStringLiteral("thumbY"), display.scrollBar.thumbY);
        scrollBar.insert(QStringLiteral("thumbWidth"), display.scrollBar.thumbWidth);
        scrollBar.insert(QStringLiteral("thumbHeight"), display.scrollBar.thumbHeight);
        data.insert(QStringLiteral("scrollBar"), scrollBar);
    }
    state->setItemCompositionData(data);
}

void PopulateOptionState(QtUiState* state, QtUiRowCache& cache)
{
    if (!state) {
        return;
    }

    const UIOptionWnd* const optionWnd = g_windowMgr.m_optionWnd;
    const bool visible = optionWnd && optionWnd->m_show
        && (state->loginPanelVisible() || !IsGameplayUiSuppressed(state));
    if (!visible && !state->optionVisible()) return;
    state->setOptionVisible(visible);
    if (!visible) {
        state->setOptionGeometry(0, 0, 0, 0);
        state->setOptionData(QVariantMap{});
        return;
    }

    state->setOptionGeometry(optionWnd->m_x, optionWnd->m_y, optionWnd->m_w, optionWnd->m_h);

    UIOptionWnd::DisplayData display{};
    QVariantMap data;
    if (optionWnd->GetDisplayDataForQt(&display)) {
        data.insert(QStringLiteral("title"), QStringLiteral("Options"));
        data.insert(QStringLiteral("collapsed"), display.collapsed);
        data.insert(QStringLiteral("activeTab"), display.activeTab);
        data.insert(QStringLiteral("graphicsPage"), display.graphicsPage);
        data.insert(QStringLiteral("vulkan"), display.vulkan);
        data.insert(QStringLiteral("graphicsHelp"), ToQString(display.graphicsHelp));
        data.insert(QStringLiteral("keybindingBar"), display.keybindingBar);
        data.insert(QStringLiteral("contentX"), display.contentX);
        data.insert(QStringLiteral("contentY"), display.contentY);
        data.insert(QStringLiteral("contentWidth"), display.contentWidth);
        data.insert(QStringLiteral("contentHeight"), display.contentHeight);

        QVariantList systemButtons;
        systemButtons.reserve(static_cast<qsizetype>(display.systemButtons.size()));
        for (const UIOptionWnd::DisplayButton& buttonDisplay : display.systemButtons) {
            QVariantMap button;
            button.insert(QStringLiteral("x"), buttonDisplay.x);
            button.insert(QStringLiteral("y"), buttonDisplay.y);
            button.insert(QStringLiteral("width"), buttonDisplay.width);
            button.insert(QStringLiteral("height"), buttonDisplay.height);
            button.insert(QStringLiteral("visible"), buttonDisplay.visible);
            button.insert(QStringLiteral("label"), ToQString(buttonDisplay.label));
            systemButtons.push_back(button);
        }
        data.insert(QStringLiteral("systemButtons"), systemButtons);

        QVariantMap restartButton;
        restartButton.insert(QStringLiteral("x"), display.restartButton.x);
        restartButton.insert(QStringLiteral("y"), display.restartButton.y);
        restartButton.insert(QStringLiteral("width"), display.restartButton.width);
        restartButton.insert(QStringLiteral("height"), display.restartButton.height);
        restartButton.insert(QStringLiteral("visible"), display.restartButton.visible);
        restartButton.insert(QStringLiteral("label"), ToQString(display.restartButton.label));
        data.insert(QStringLiteral("restartButton"), restartButton);

        QVariantMap applyButton;
        applyButton.insert(QStringLiteral("x"), display.applyButton.x);
        applyButton.insert(QStringLiteral("y"), display.applyButton.y);
        applyButton.insert(QStringLiteral("width"), display.applyButton.width);
        applyButton.insert(QStringLiteral("height"), display.applyButton.height);
        applyButton.insert(QStringLiteral("visible"), display.applyButton.visible);
        applyButton.insert(QStringLiteral("label"), ToQString(display.applyButton.label));
        data.insert(QStringLiteral("applyButton"), applyButton);

        QVariantList tabs;
        tabs.reserve(static_cast<qsizetype>(display.tabs.size()));
        for (const UIOptionWnd::DisplayTab& tab : display.tabs) {
            QVariantMap entry;
            entry.insert(QStringLiteral("x"), tab.x);
            entry.insert(QStringLiteral("y"), tab.y);
            entry.insert(QStringLiteral("width"), tab.width);
            entry.insert(QStringLiteral("height"), tab.height);
            entry.insert(QStringLiteral("active"), tab.active);
            entry.insert(QStringLiteral("label"), ToQString(tab.label));
            tabs.push_back(entry);
        }
        data.insert(QStringLiteral("tabs"), tabs);

        QVariantList toggles;
        toggles.reserve(static_cast<qsizetype>(display.toggles.size()));
        for (const UIOptionWnd::DisplayToggle& toggle : display.toggles) {
            QVariantMap entry;
            entry.insert(QStringLiteral("x"), toggle.x);
            entry.insert(QStringLiteral("y"), toggle.y);
            entry.insert(QStringLiteral("width"), toggle.width);
            entry.insert(QStringLiteral("height"), toggle.height);
            entry.insert(QStringLiteral("checked"), toggle.checked);
            entry.insert(QStringLiteral("label"), ToQString(toggle.label));
            toggles.push_back(entry);
        }
        data.insert(QStringLiteral("toggles"), toggles);

        QVariantList sliders;
        sliders.reserve(static_cast<qsizetype>(display.sliders.size()));
        for (const UIOptionWnd::DisplaySlider& slider : display.sliders) {
            QVariantMap entry;
            entry.insert(QStringLiteral("x"), slider.x);
            entry.insert(QStringLiteral("y"), slider.y);
            entry.insert(QStringLiteral("width"), slider.width);
            entry.insert(QStringLiteral("height"), slider.height);
            entry.insert(QStringLiteral("value"), slider.value);
            entry.insert(QStringLiteral("minValue"), slider.minValue);
            entry.insert(QStringLiteral("maxValue"), slider.maxValue);
            entry.insert(QStringLiteral("label"), ToQString(slider.label));
            entry.insert(QStringLiteral("valueText"), ToQString(slider.valueText));
            sliders.push_back(entry);
        }
        data.insert(QStringLiteral("sliders"), sliders);

        const auto sameDisplayGraphicsRow = [](const auto& a, const auto& b) {
            return a.x == b.x && a.y == b.y && a.width == b.width
                && a.height == b.height && a.prevX == b.prevX && a.prevY == b.prevY
                && a.prevWidth == b.prevWidth && a.prevHeight == b.prevHeight && a.nextX == b.nextX
                && a.nextY == b.nextY && a.nextWidth == b.nextWidth && a.nextHeight == b.nextHeight
                && a.section == b.section && a.prevLabel == b.prevLabel && a.nextLabel == b.nextLabel
                && a.label == b.label && a.value == b.value;
        };
        data.insert(QStringLiteral("graphicsRows"), cache.graphics.get(display.graphicsRows, sameDisplayGraphicsRow, [](const auto& row) {
            QVariantMap entry;
            entry.insert(QStringLiteral("x"), row.x);
            entry.insert(QStringLiteral("y"), row.y);
            entry.insert(QStringLiteral("width"), row.width);
            entry.insert(QStringLiteral("height"), row.height);
            entry.insert(QStringLiteral("prevX"), row.prevX);
            entry.insert(QStringLiteral("prevY"), row.prevY);
            entry.insert(QStringLiteral("prevWidth"), row.prevWidth);
            entry.insert(QStringLiteral("prevHeight"), row.prevHeight);
            entry.insert(QStringLiteral("nextX"), row.nextX);
            entry.insert(QStringLiteral("nextY"), row.nextY);
            entry.insert(QStringLiteral("nextWidth"), row.nextWidth);
            entry.insert(QStringLiteral("nextHeight"), row.nextHeight);
            entry.insert(QStringLiteral("prevLabel"), ToQString(row.prevLabel));
            entry.insert(QStringLiteral("section"), ToQString(row.section));
            entry.insert(QStringLiteral("nextLabel"), ToQString(row.nextLabel));
            entry.insert(QStringLiteral("label"), ToQString(row.label));
            entry.insert(QStringLiteral("value"), ToQString(row.value));
            return entry;
        }));

        const auto sameDisplayKeybinding = [](const auto& a, const auto& b) {
            return a.x == b.x && a.y == b.y && a.width == b.width
                && a.height == b.height && a.barIndex == b.barIndex && a.column == b.column
                && a.capturing == b.capturing && a.label == b.label && a.value == b.value;
        };
        data.insert(QStringLiteral("keybindings"), cache.keybindings.get(display.keybindings, sameDisplayKeybinding, [](const auto& keybinding) {
            QVariantMap entry;
            entry.insert(QStringLiteral("x"), keybinding.x);
            entry.insert(QStringLiteral("y"), keybinding.y);
            entry.insert(QStringLiteral("width"), keybinding.width);
            entry.insert(QStringLiteral("height"), keybinding.height);
            entry.insert(QStringLiteral("barIndex"), keybinding.barIndex);
            entry.insert(QStringLiteral("column"), keybinding.column);
            entry.insert(QStringLiteral("capturing"), keybinding.capturing);
            entry.insert(QStringLiteral("label"), ToQString(keybinding.label));
            entry.insert(QStringLiteral("value"), ToQString(keybinding.value));
            return entry;
        }));
    }
    if (auto* combo = optionWnd->GetSkinCombo()) {
        combo->RefreshPlacement();
        data.insert("sourceCombo", SourceComboData(combo->Display(), true));
    }
    state->setOptionData(data);
}

void PopulateMinimapState(QtUiState* state, QtUiRowCache& cache)
{
    if (!state) {
        return;
    }

    const UIRoMapWnd* const minimapWnd = g_windowMgr.m_roMapWnd;
    // Resolve the bitmap once for both visibility and the marker projection.
    UIRoMapWnd::DisplayData display{};
    const bool visible = IsGameplayWindowVisible(state, minimapWnd)
        && minimapWnd->GetDisplayDataForQt(&display, true);
    if (!visible && !state->minimapVisible()) return;
    state->setMinimapVisible(visible);
    if (!visible) {
        state->setMinimapGeometry(0, 0, 0, 0);
        state->setMinimapData(QVariantMap{});
        return;
    }

    state->setMinimapGeometry(minimapWnd->m_x, minimapWnd->m_y, minimapWnd->m_w, minimapWnd->m_h);

    QVariantMap data;
    const auto sameMarker = [](const auto& a, const auto& b) {
        return a.x == b.x && a.y == b.y && a.radius == b.radius
            && a.compass == b.compass && a.color == b.color;
    };
    // Compare all fields consumed by QML, including the live marker positions.
    const auto key = [](const auto& d) {
        return std::tie(d.mapName, d.coordsText, d.mapX, d.mapY, d.mapWidth, d.mapHeight,
            d.playerVisible, d.playerX, d.playerY, d.playerDirection, d.closeX, d.closeY,
            d.closeWidth, d.closeHeight, d.closePressed, d.coordsX, d.coordsY,
            d.coordsWidth, d.coordsHeight, d.backgroundRevision);
    };
    if (!cache.minimapValues.isEmpty() && key(display) == key(cache.minimap)
        && std::equal(display.markers.begin(), display.markers.end(),
            cache.markers.previous.begin(), cache.markers.previous.end(), sameMarker)) {
        state->setMinimapData(cache.minimapValues);
        return;
    }
    data.insert(QStringLiteral("mapName"), ToQString(display.mapName));
    data.insert(QStringLiteral("mapX"), display.mapX);
    data.insert(QStringLiteral("mapY"), display.mapY);
    data.insert(QStringLiteral("mapWidth"), display.mapWidth);
    data.insert(QStringLiteral("mapHeight"), display.mapHeight);
    data.insert(QStringLiteral("playerVisible"), display.playerVisible);
    data.insert(QStringLiteral("playerX"), display.playerX);
    data.insert(QStringLiteral("playerY"), display.playerY);
    data.insert(QStringLiteral("playerDirection"), display.playerDirection);
    data.insert(QStringLiteral("closeX"), display.closeX);
    data.insert(QStringLiteral("closeY"), display.closeY);
    data.insert(QStringLiteral("closeWidth"), display.closeWidth);
    data.insert(QStringLiteral("closeHeight"), display.closeHeight);
    data.insert(QStringLiteral("closePressed"), display.closePressed);
    data.insert(QStringLiteral("coordsX"), display.coordsX);
    data.insert(QStringLiteral("coordsY"), display.coordsY);
    data.insert(QStringLiteral("coordsWidth"), display.coordsWidth);
    data.insert(QStringLiteral("coordsHeight"), display.coordsHeight);
    data.insert(QStringLiteral("imageRevision"), display.backgroundRevision);
    data.insert(QStringLiteral("coordsText"), ToQString(display.coordsText));

    data.insert(QStringLiteral("markers"), cache.markers.get(display.markers, sameMarker, [](const auto& marker) {
        QVariantMap entry;
        entry.insert(QStringLiteral("x"), marker.x);
        entry.insert(QStringLiteral("y"), marker.y);
        entry.insert(QStringLiteral("radius"), marker.radius);
        entry.insert(QStringLiteral("compass"), marker.compass);
        entry.insert(QStringLiteral("color"), QStringLiteral("#%1").arg(marker.color & 0x00FFFFFFu, 6, 16, QLatin1Char('0')));
        return entry;
    }));
    cache.minimap = std::move(display);
    cache.minimapValues = data;
    state->setMinimapData(data);
}

void PopulateStatusIconsState(QtUiState* state, QtUiRowCache& cache, int mouseX, int mouseY)
{
    if (!state) {
        return;
    }

    const u32 now = GetTickCount();
    cache.hoveredIcon = -1;
    g_session.PruneExpiredStatusIcons(now);
    if (IsGameplayUiSuppressed(state)) {
        state->setStatusIcons({});
        return;
    }

    QVariantList icons;
    const std::vector<ACTIVE_STATUS_ICON>& activeIcons = g_session.GetActiveStatusIcons();
    // Cache indices only. Timer updates, pruning and replacement packets
    // must always read the live entries, even if the types stayed the same.
    auto& orderedIcons = cache.statusOrder;
    if (!std::equal(activeIcons.begin(), activeIcons.end(), cache.statusTypes.begin(), cache.statusTypes.end(),
                    [](const auto& icon, int type) { return icon.statusType == type; })) {
        cache.statusTypes.clear();
        for (const auto& icon : activeIcons) cache.statusTypes.push_back(icon.statusType);
        orderedIcons.clear();
        std::vector<int> drawnIds;
        for (int priority = 0; priority < 4; ++priority) {
            for (size_t i = 0; i < activeIcons.size(); ++i) {
                const int type = activeIcons[i].statusType;
                const auto* legacy = FindStatusStateIconByStatus(type);
                if (legacy) {
                    if (legacy->priority != priority) continue;
                } else {
                    if (priority != 3) continue;
                    const auto* extra = qtui::FindStatusIconCatalogEntry(type);
                    if (!extra || !extra->effectPath) continue;
                }
                const int drawId = type == 42 ? 12 : type;
                if (std::find(drawnIds.begin(), drawnIds.end(), drawId) != drawnIds.end()) continue;
                orderedIcons.push_back(i);
                drawnIds.push_back(drawId);
            }
        }
    }

    if (orderedIcons.empty()) {
        cache.icons.clear();
        state->setStatusIcons({});
        return;
    }
    cache.icons.resize(orderedIcons.size());
    icons.reserve(static_cast<qsizetype>(orderedIcons.size()));
    // Reserve the upper-right HUD area independently of the movable map.
    const auto viewport = g_windowMgr.GetChatClientRect();
    const int width = (std::max)(1, int(viewport.right) - kQtStatusGroupMargin);
    const int height = (std::max)(1, int(viewport.bottom) - kQtStatusGroupMargin);
    // The overlay applies the global UI scale after this logical layout.
    // Cancel it here so the icons and their hit boxes share one absolute scale.
    const int uiPercent = GetConfiguredUiScalePercent();
    const int buffPercent = GetConfiguredBuffScalePercent();
    const auto scaled = [=](int value) { return (value * buffPercent + uiPercent / 2) / uiPercent; };
    int size = (std::min)({scaled(kQtStatusIconSize), width, height});
    const int spacing = scaled(kQtStatusIconSpacing);
    const int top = (std::min)(kQtStatusGroupTop, height - size);
    const auto capacity = [spacing](int space, int tile) {
        return (std::max)(1, (space + spacing) / (tile + spacing));
    };
    const int minimum = scaled(16);
    while (size > minimum && capacity(width, size) * capacity(height - top, size) < int(orderedIcons.size()))
        size = (std::max)(minimum, size - 2);
    const int stride = size + spacing;
    const int rows = capacity(height - top, size);
    const int right = width - size;
    for (size_t index : orderedIcons) {
        const ACTIVE_STATUS_ICON& entry = activeIcons[index];
        const qtui::StatusIconCatalogEntry* const catalogEntry = qtui::FindStatusIconCatalogEntry(entry.statusType);
        const int sphereSkill = qtui::SphereSkillId(entry.statusType, entry.value1);
        const int skillId = sphereSkill ? sphereSkill : (catalogEntry ? catalogEntry->skillId : 0);
        const u32 remainingMs = entry.RemainingMs(now);
        const int position = int(icons.size());
        auto& old = cache.icons[position];
        // Archive titles do not change as the timer ticks.
        const QString label = catalogEntry && catalogEntry->archiveSymbol && old.type == entry.statusType
            && old.skill == skillId && !old.label.isEmpty() ? old.label : ResolveStatusIconLabel(entry.statusType, skillId);
        const int x = right - (position / rows) * stride;
        const int y = top + (position % rows) * stride;
        const bool hovered = mouseX >= x && mouseX < x + size && mouseY >= y && mouseY < y + size;
        if (hovered) cache.hoveredIcon = position;
        if (old.values.isEmpty() || old.type != entry.statusType || old.skill != skillId ||
            old.label != label || old.timed != entry.hasTimer || old.x != x || old.y != y ||
            old.size != size || old.hovered != hovered) {
            old = {entry.statusType, skillId, x, y, size, entry.hasTimer, hovered, remainingMs, label, {
                {"sphereSkillId", sphereSkill}, {"statusType", entry.statusType}, {"skillId", skillId}, {"name", label},
                {"shortName", catalogEntry && catalogEntry->effectPath && !label.contains(' ')
                    ? label.left(2).toUpper() : BuildStatusIconShortLabel(label)}, {"timed", entry.hasTimer},
                {"remainingMs", static_cast<int>(remainingMs)}, {"x", x}, {"y", y},
                {"size", size}, {"hovered", hovered}}};
        } else if (old.remaining != remainingMs) {
            old.remaining = remainingMs;
            old.values[QStringLiteral("remainingMs")] = static_cast<int>(remainingMs);
        }
        icons.push_back(old.values);
    }

    state->setStatusIcons(icons);
}

bool IsMonsterLikeHoverActor(const CGameActor* actor)
{
    if (!actor || actor->m_isPc != 0) {
        return false;
    }

    const int job = actor->m_job;
    return job >= 1000 && (job < 6001 || job > 6047);
}

bool ShouldUseServerNameForHoverActor(const CGameActor* actor)
{
    if (!actor) {
        return false;
    }

    if (actor->m_isPc) {
        return true;
    }

    if (IsMonsterLikeHoverActor(actor)) {
        return true;
    }

    return actor->m_objectType == 6;
}

const NamePair* FindCachedHoverActorNameEntry(const CGameMode& mode, const CGameActor* actor)
{
    if (!actor) {
        return nullptr;
    }

    const auto cachedNameIt = mode.m_actorNameListByGID.find(actor->m_gid);
    if (cachedNameIt == mode.m_actorNameListByGID.end()) {
        return nullptr;
    }

    return &cachedNameIt->second;
}

std::string ResolveFallbackPartyNameForHoverActor(const std::string& actorName, const CGameActor* actor)
{
    if (!actor || g_session.m_partyName.empty()) {
        return std::string();
    }

    if (ro::session::IsLocalMapActor(actor->m_gid)) {
        return g_session.m_partyName;
    }

    if (actorName.empty()) {
        return std::string();
    }

    const std::list<FRIEND_INFO>& partyMembers = g_session.GetPartyList();
    for (const FRIEND_INFO& member : partyMembers) {
        if (member.characterName == actorName) {
            return g_session.m_partyName;
        }
    }

    return std::string();
}

QString BuildHoverActorLabel(QtUiRowCache::LabelText& cache, const std::string& actorName,
                             const NamePair* entry, const CGameActor* actor)
{
    if (actorName.empty()) return {};
    // Re-evaluate the live party and guild data even for a stationary cursor.
    const std::string empty;
    const auto fallback = !entry || entry->partyName.empty()
        ? ResolveFallbackPartyNameForHoverActor(actorName, actor) : std::string{};
    const auto& party = entry && !entry->partyName.empty() ? entry->partyName : fallback;
    const bool localGuild = actor && ro::session::IsLocalMapActor(actor->m_gid)
        && g_session.m_localGuild.characterId == g_session.m_gid;
    const auto& guild = localGuild ? g_session.m_localGuild.name : entry ? entry->guildName : empty;
    const auto& title = localGuild ? g_session.m_localGuild.title : entry ? entry->guildTitle : empty;
    if (cache.name == actorName && cache.party == party && cache.guild == guild && cache.title == title)
        return cache.text;

    std::string label = ro::DecodeSourceName(actorName);
    if (!party.empty()) label += " (" + ro::DecodeSourceName(party) + ")";
    if (!guild.empty()) {
        label += "\n" + ro::DecodeSourceName(guild);
        if (!title.empty()) label += " [" + ro::DecodeSourceName(title) + "]";
    }
    cache = {actorName, party, guild, title, ToQString(label)};
    return cache.text;
}

void SendActorNameRequest(CGameMode& mode, u32 gid)
{
    if (gid == 0) {
        return;
    }

    const u32 now = GetTickCount();
    const auto timerIt = mode.m_actorNameByGIDReqTimer.find(gid);
    if (timerIt != mode.m_actorNameByGIDReqTimer.end() && now - timerIt->second < kHoverNameRequestCooldownMs) {
        return;
    }

    bool sent = false;
    if (ro::net::IsLegacyMapGameplaySendProfile()) {
        PACKET_CZ_REQNAME_LEGACY packet{};
        packet.PacketType = ro::net::GetActiveMapGameplaySendProfile().getCharNameRequest;
        packet.GID = gid;
        sent = CRagConnection::instance()->SendPacket(reinterpret_cast<const char*>(&packet), static_cast<int>(sizeof(packet)));
    } else {
        PACKET_CZ_REQNAME2 packet{};
        packet.PacketType = ro::net::GetActiveMapGameplaySendProfile().getCharNameRequest;
        FillPacketPadding(packet.padding, static_cast<int>(sizeof(packet.padding)));
        packet.GID = gid;
        sent = CRagConnection::instance()->SendPacket(reinterpret_cast<const char*>(&packet), static_cast<int>(sizeof(packet)));
    }
    if (sent) {
        mode.m_actorNameByGIDReqTimer[gid] = now;
    }
}

QString ResolveActorLabel(QtUiRowCache::LabelText& cache, const CGameMode& mode, CGameActor* actor)
{
    if (!actor) {
        return {};
    }

    const NamePair* const cachedEntry = FindCachedHoverActorNameEntry(mode, actor);

    if (ro::session::IsLocalMapActor(actor->m_gid)) {
        // The local name is known, but party/guild/rank still need the full
        // server name reply. Self-hover must not bypass that request.
        if(!cachedEntry || cachedEntry->name.empty())SendActorNameRequest(const_cast<CGameMode&>(mode),actor->m_gid);
        const char* playerName = g_session.GetPlayerName();
        if (playerName && *playerName) {
            return BuildHoverActorLabel(cache, playerName, cachedEntry, actor);
        }
    }

    if (cachedEntry && !cachedEntry->name.empty()) {
        return BuildHoverActorLabel(cache, cachedEntry->name, cachedEntry, actor);
    }

    if (ShouldUseServerNameForHoverActor(actor)) {
        SendActorNameRequest(const_cast<CGameMode&>(mode), actor->m_gid);
        if (actor->m_isPc) {
            return "Player";
        }
        if (IsMonsterLikeHoverActor(actor)) {
            return "Monster";
        }
        return "NPC";
    }

    const char* jobName = g_session.GetJobName(actor->m_job);
    if (jobName && *jobName) {
        return QString::fromStdString(jobName);
    }

    return "Entity";
}

QString ResolveGuildEmblem(CGameMode& mode,const CGameActor* actor)
{
    if(!actor)return {};
    const bool self=ro::session::IsLocalMapActor(actor->m_gid)
        && g_session.m_localGuild.characterId==g_session.m_gid;
    const u32 guild=self?g_session.m_localGuild.guildId:static_cast<u32>(actor->m_gdid);
    const u32 version=self?g_session.m_localGuild.emblemVersion:static_cast<u32>(actor->m_emblemVersion);
    if(!guild || !version)return {};
    const auto found=mode.m_guildEmblems.find(guild);
    if(found!=mode.m_guildEmblems.end() && found->second.version==version) {
        auto& cached=found->second;
        if(!cached.decoded) {
            cached.decoded=true;
            QImage image=QImage::fromData(cached.bitmap.data(),static_cast<int>(cached.bitmap.size()),"BMP");
            if(image.width()==24 && image.height()==24) {
                cached.artwork = ro::qtui::Artwork::publish(ro::guild::TransparentEmblemImage(image));
            }
        }
        return cached.artwork ? cached.artwork->url : QString{};
    }
    const u32 now=GetTickCount();
    const auto timer=mode.m_emblemRequestTicks.find(guild);
    if(timer==mode.m_emblemRequestTicks.end() || now-timer->second>=5000) {
        const u8 request[6]={0x51,0x01,static_cast<u8>(guild),static_cast<u8>(guild>>8),static_cast<u8>(guild>>16),static_cast<u8>(guild>>24)};
        if(CRagConnection::instance()->SendPacket(reinterpret_cast<const char*>(request),6))mode.m_emblemRequestTicks[guild]=now;
    }
    return {};
}

std::string ResolveGroundItemLabel(const CItem* item)
{
    return item ? shopui::BuildGroundItemHoverText(item->m_itemName,
                      item->m_itemId,
                      item->m_identified != 0,
                      static_cast<unsigned int>(item->m_amount))
                : std::string();
}

QString ResolveHoverBackground(const CGameActor* actor)
{
    if (!actor) {
        return QStringLiteral("#c05a1620");
    }

    if (IsMonsterLikeHoverActor(actor)) {
        return QStringLiteral("#c0be185d");
    }

    if (actor->m_isPc) {
        return QStringLiteral("#c05c2a86");
    }

    if (actor->m_objectType == 6) {
        return QStringLiteral("#c02d63b6");
    }

    return QStringLiteral("#c05a1620");
}

QString ResolveHoverForeground(const CGameActor* actor)
{
    if (!actor) {
        return QStringLiteral("#ffffff");
    }

    return IsNameYellow(actor->m_gid) ? QStringLiteral("#ffff00") : QStringLiteral("#ffffff");
}

QVariantMap MakeAnchor(const QString& text,
    int screenX,
    int screenY,
    const QString& background,
    const QString& foreground = QStringLiteral("#ffffff"),
    bool showBubble = true,
    int fontPixelSize = 14,
    bool bold = true)
{
    QVariantMap anchor;
    anchor.insert(QStringLiteral("text"), text);
    anchor.insert(QStringLiteral("x"), screenX + 12);
    anchor.insert(QStringLiteral("y"), screenY - 26);
    anchor.insert(QStringLiteral("background"), background);
    anchor.insert(QStringLiteral("foreground"), foreground);
    anchor.insert(QStringLiteral("showBubble"), showBubble);
    anchor.insert(QStringLiteral("fontPixelSize"), fontPixelSize);
    anchor.insert(QStringLiteral("bold"), bold);
    return anchor;
}

QVariantMap MakeCenteredAnchor(const QString& text,
    int centerX,
    int topY,
    const QString& background,
    const QString& foreground = QStringLiteral("#ffffff"),
    bool showBubble = true,
    int fontPixelSize = 14,
    bool bold = true)
{
    QFont font;
    font.setPixelSize(fontPixelSize);
    font.setBold(bold);
    const QFontMetrics metrics(font);
    const int textWidth = (std::max)(1, metrics.horizontalAdvance(text));
    const int textHeight = (std::max)(1, metrics.height());
    const int bubbleWidth = textWidth + (showBubble ? 12 : 0);
    const int bubbleHeight = textHeight + (showBubble ? 8 : 0);

    QVariantMap anchor;
    anchor.insert(QStringLiteral("text"), text);
    anchor.insert(QStringLiteral("x"), centerX - bubbleWidth / 2);
    anchor.insert(QStringLiteral("y"), topY);
    anchor.insert(QStringLiteral("background"), background);
    anchor.insert(QStringLiteral("foreground"), foreground);
    anchor.insert(QStringLiteral("showBubble"), showBubble);
    anchor.insert(QStringLiteral("fontPixelSize"), fontPixelSize);
    anchor.insert(QStringLiteral("bold"), bold);
    return anchor;
}

QVariantMap MakeActorNameplate(QtUiRowCache::Nameplate& cache, CGameMode& mode,
    CGameActor* actor, const QString& label, int x, int y)
{
    const auto background = ResolveHoverBackground(actor);
    const auto foreground = ResolveHoverForeground(actor);
    const auto split = label.indexOf('\n');
    // Keep requests for missing or revised emblems live, even on a stationary hover.
    const bool showEmblem = split >= 0 && g_session.m_emblemState;
    const auto emblem = showEmblem ? ResolveGuildEmblem(mode, actor) : QString();
    const QFont font;
    if (cache.label == label && cache.font == font &&
        cache.background == background && cache.foreground == foreground && cache.emblem == emblem &&
        cache.values.contains(QStringLiteral("emblemSource")) == showEmblem && !cache.values.isEmpty()) {
        if (cache.x != x || cache.y != y) {
            // Moving a label does not change the width measured by Qt.
            cache.values[QStringLiteral("x")] = cache.values.value(QStringLiteral("x")).toInt() + x - cache.x;
            cache.values[QStringLiteral("centerX")] = x;
            cache.values[QStringLiteral("y")] = y;
            cache.x = x;
            cache.y = y;
        }
        return cache.values;
    }

    auto anchor = MakeCenteredAnchor(label.left(split), x, y, background, foreground);
    anchor.insert(QStringLiteral("centerX"), x);
    if (split >= 0) anchor.insert(QStringLiteral("guildText"), label.mid(split + 1));
    if (showEmblem) anchor.insert(QStringLiteral("emblemSource"), emblem);
    cache = {label, background, foreground, emblem, font, x, y, anchor};
    return anchor;
}

QVariantMap MakeSpeechBubbleAnchor(const QString& text,
    int centerX,
    int bottomY)
{
    QVariantMap anchor;
    anchor.insert(QStringLiteral("text"), text);
    anchor.insert(QStringLiteral("centerX"), centerX);
    anchor.insert(QStringLiteral("bottomY"), bottomY);
    anchor.insert(QStringLiteral("background"), QStringLiteral("#de333333"));
    anchor.insert(QStringLiteral("foreground"), QStringLiteral("#ffffff"));
    anchor.insert(QStringLiteral("showBubble"), true);
    anchor.insert(QStringLiteral("fontPixelSize"), 14);
    anchor.insert(QStringLiteral("bold"), false);
    anchor.insert(QStringLiteral("wrap"), true);
    anchor.insert(QStringLiteral("maxTextWidth"), kQtSpeechBubbleMaxTextWidth);
    anchor.insert(QStringLiteral("paddingX"), 16);
    anchor.insert(QStringLiteral("paddingY"), 12);
    anchor.insert(QStringLiteral("radius"), 8);
    anchor.insert(QStringLiteral("borderColor"), QStringLiteral("#80686868"));
    anchor.insert(QStringLiteral("z"), 2100);
    return anchor;
}

QVariantMap MakeSkillTalkboxAnchor(const QString& text, int centerX, int bottomY)
{
    QVariantMap anchor = MakeSpeechBubbleAnchor(text, centerX, bottomY);
    // Keep the trap's pink lettering readable even over bright terrain.
    anchor.insert(QStringLiteral("background"), QStringLiteral("#ed20202c"));
    anchor.insert(QStringLiteral("foreground"), QStringLiteral("#ff8080"));
    anchor.insert(QStringLiteral("maxTextWidth"), 490);
    return anchor;
}

QVariantMap MakePartyHpBarAnchor(int centerX, int topY, long long currentHp, long long maxHp, const PlayerVitalsScreenMetrics& metrics)
{
    QVariantMap anchor;
    anchor.insert(QStringLiteral("kind"), QStringLiteral("partyHpBar"));
    const int width=metrics.barWidth+metrics.border*2;
    anchor.insert(QStringLiteral("x"), centerX - width/2);
    anchor.insert(QStringLiteral("y"), topY);
    anchor.insert(QStringLiteral("width"), width);
    anchor.insert(QStringLiteral("height"), metrics.barHeight+metrics.border*2);
    anchor.insert(QStringLiteral("border"), metrics.border);
    anchor.insert(QStringLiteral("currentHp"), currentHp);
    anchor.insert(QStringLiteral("maxHp"), maxHp);
    anchor.insert(QStringLiteral("z"), -1);
    return anchor;
}

QVariantMap MakeUiItemAnchor(const shopui::ItemHoverInfo& hoverInfo)
{
    const int logicalCenterX = hoverInfo.anchorRect.left + ((hoverInfo.anchorRect.right - hoverInfo.anchorRect.left) / 2);
    const int logicalTopY = hoverInfo.anchorRect.top >= 26
        ? hoverInfo.anchorRect.top - 26 : hoverInfo.anchorRect.bottom + 2;
    QVariantMap anchor = MakeCenteredAnchor(ToQString(hoverInfo.text),
        UiScaleLogicalToRawCoordinate(logicalCenterX),
        UiScaleLogicalToRawCoordinate(logicalTopY),
    QStringLiteral("#f0363b42"),
    QColor::fromRgba(hoverInfo.nameColorArgb).name(QColor::HexArgb));
    anchor.insert(QStringLiteral("kind"), QStringLiteral("uiTooltip"));
    return anchor;
}

bool TryAppendHoveredUiItemAnchor(QVariantList* anchors, int mouseX, int mouseY)
{
    if (!anchors) {
        return false;
    }

    shopui::ItemHoverInfo hoverInfo{};
    if (g_windowMgr.m_basicInfoWnd && g_windowMgr.m_basicInfoWnd->GetHoveredItemForQt(&hoverInfo) && hoverInfo.IsValid()
        && mouseX >= hoverInfo.anchorRect.left && mouseX < hoverInfo.anchorRect.right
        && mouseY >= hoverInfo.anchorRect.top && mouseY < hoverInfo.anchorRect.bottom) {
        anchors->push_back(MakeUiItemAnchor(hoverInfo));
        return true;
    }

    if (g_windowMgr.m_storageWnd && g_windowMgr.m_storageWnd->GetHoveredItemForQt(&hoverInfo) && hoverInfo.IsValid()) {
        anchors->push_back(MakeUiItemAnchor(hoverInfo));
        return true;
    }

    // RoCommerce owns inventory hover, including while its item detail is open.
    // Publishing a second unscaled anchor here changes the tooltip on right-click.
    hoverInfo = shopui::ItemHoverInfo{};
    if (g_windowMgr.m_equipWnd && g_windowMgr.m_equipWnd->GetHoveredItemForQt(&hoverInfo) && hoverInfo.IsValid()) {
        anchors->push_back(MakeUiItemAnchor(hoverInfo));
        return true;
    }

    hoverInfo = shopui::ItemHoverInfo{};
    if (g_windowMgr.m_shortCutWnd && g_windowMgr.m_shortCutWnd->GetHoveredItemForQt(&hoverInfo) && hoverInfo.IsValid()
        && mouseX >= hoverInfo.anchorRect.left && mouseX < hoverInfo.anchorRect.right
        && mouseY >= hoverInfo.anchorRect.top && mouseY < hoverInfo.anchorRect.bottom) {
        anchors->push_back(MakeUiItemAnchor(hoverInfo));
        return true;
    }

    return false;
}

} // namespace

void PopulateGuildMemberPresenceData(QVariantMap& row,const ro::guild::Member& member)
{
    row["online"]=member.online;
    row["gender"]=member.gender;
    row["hairStyle"]=member.hairStyle;
    row["hairColor"]=member.hairColor;
}

static const QVariantList& GuildMemberRows(QtUiRowCache& cache, const ro::guild::WindowState& info,
    const UIGuildWnd& window, u32 guildId, bool canChangeRank)
{
    // One presence change should only rebuild that member's map. Check the
    // resolved names too, since titles and job text can change independently.
    const size_t oldSize = cache.members.size();
    cache.members.resize(info.members.size());
    if (oldSize != info.members.size())
        cache.memberValues.resize(static_cast<qsizetype>(info.members.size()));
    for (size_t i = 0; i < info.members.size(); ++i) {
        const auto& m = info.members[i];
        const u32 rank = canChangeRank ? window.rankEdits.Position(info, guildId, m) : m.position;
        const auto position = info.positions.find(rank);
        const auto* title = position == info.positions.end() ? nullptr : &position->second.name;
        const bool pending = rank != m.position;
        const auto job = ToQString(g_session.GetJobDisplayName(m.job));
        auto& snapshot = cache.members[i];
        const auto& old = snapshot.member;
        if (i < oldSize && old.account == m.account && old.character == m.character && old.name == m.name
            && old.level == m.level && old.exp == m.exp && old.position == m.position
            && old.online == m.online && old.gender == m.gender && old.hairStyle == m.hairStyle
            && old.hairColor == m.hairColor && snapshot.job == job && snapshot.pending == pending
            && (title ? snapshot.rank == *title : snapshot.rank.empty())) continue;

        QVariantMap row{{QStringLiteral("name"), ToQString(m.name)}, {QStringLiteral("character"), m.character},
            {QStringLiteral("account"), m.account}, {QStringLiteral("job"), job}, {QStringLiteral("level"), m.level},
            {QStringLiteral("exp"), m.exp}, {QStringLiteral("position"), m.position},
            {QStringLiteral("rankPending"), pending}, {QStringLiteral("rank"), title ? ToQString(*title) : QString()}};
        PopulateGuildMemberPresenceData(row, m);
        snapshot = {m, job, title ? *title : std::string{}, pending};
        cache.memberValues[i] = std::move(row);
    }
    return cache.memberValues;
}

static void PopulateGuildWindow(QtUiState* state, CGameMode& mode, QtUiRowCache& cache)
{
    if(mode.m_pendingEmblemGuild && (!CRagConnection::instance()->IsOpen() || GetTickCount()-mode.m_pendingEmblemTick>=15000)) {
        PostGuildEmblemNotice("Guild emblem update was not confirmed. Check the server message or reconnect and try again.", 0x00FF4040u);
        DbgLog("[GuildEmblem] unconfirmed guild=%u connected=%d\n",mode.m_pendingEmblemGuild,CRagConnection::instance()->IsOpen());
        mode.m_pendingEmblemGuild=0;mode.m_pendingEmblemData.clear();
    }
    auto* window=g_windowMgr.m_guildWnd;
    auto& data = cache.guildUi;
    const bool visible = window && IsGameplayWindowVisible(state, window);
    data.insert(QStringLiteral("visible"), visible);
    if (!visible) {
        state->setGuildWindow(data.finish());
        return;
    }
    const auto& guild=g_session.m_localGuild;const auto& info=g_session.m_guildWindow;
    data.insert(QStringLiteral("x"), window->m_x);
    data.insert(QStringLiteral("y"), window->m_y);
    data.insert(QStringLiteral("width"), window->m_w);
    data.insert(QStringLiteral("height"), window->m_h);
    data.insert(QStringLiteral("tab"), window->tab);
    data.insert(QStringLiteral("joined"), guild.guildId!=0);
    data.insert(QStringLiteral("guildId"), guild.guildId);
    data.insert(QStringLiteral("name"), ToQString(guild.name));
    data.insert(QStringLiteral("master"), ToQString(info.master));
    data.insert(QStringLiteral("isMaster"), guild.isMaster);
    data.insert(QStringLiteral("menuFlags"), info.menuFlags);
    data.insert(QStringLiteral("permissions"), guild.permissions);
    data.insert(QStringLiteral("loaded"), info.loaded);
    data.insert(QStringLiteral("level"), info.level);
    data.insert(QStringLiteral("online"), info.online);
    data.insert(QStringLiteral("capacity"), info.capacity);
    data.insert(QStringLiteral("averageLevel"), info.averageLevel);
    data.insert(QStringLiteral("exp"), info.exp);
    data.insert(QStringLiteral("nextExp"), info.nextExp);
    data.insert(QStringLiteral("territory"), ToQString(info.territory));
    const bool canChangeRank = ro::guild::MemberRankEdits::CanEdit(info, guild.guildId, guild.isMaster);
    data.insert(QStringLiteral("canChangeMemberRank"), canChangeRank);
    data.insert(QStringLiteral("canApplyMemberRanks"), canChangeRank && !window->rankEdits.BuildPacket(info, guild.guildId, guild.isMaster).empty());
    data.insert(QStringLiteral("rankTransferTarget"), canChangeRank ? window->rankEdits.TransferTarget(info, guild.guildId) : 0);
    if (auto* combo = window->GetRankCombo()) {
        combo->RefreshPlacement();
        data.insert(QStringLiteral("rankChooser"), SourceComboData(combo->Display()));
    }
    if (auto* combo = window->GetEmblemCombo()) {
        combo->RefreshPlacement();
        data.insert(QStringLiteral("emblemChooser"), SourceComboData(combo->Display()));
    }
    data.insert(QStringLiteral("subject"), ToQString(info.noticeTitle));
    data.insert(QStringLiteral("notice"), ToQString(info.notice));
    data.insert(QStringLiteral("skillPoints"), g_session.GetGuildSkillPoint());
    data.insert(QStringLiteral("emblem"), ResolveGuildEmblem(mode,mode.m_world?mode.m_world->m_player:nullptr));
    data.insert(QStringLiteral("members"), GuildMemberRows(cache, info, *window, guild.guildId, canChangeRank));
    auto& positions = cache.positionRows;
    positions.clear();
    for (const auto& entry : info.positions) positions.push_back(entry.second);
    data.insert(QStringLiteral("positions"), cache.positions.get(positions, [](const auto& a, const auto& b) {
        return a.id == b.id && a.name == b.name && a.mode == b.mode && a.tax == b.tax;
    }, [](const auto& p) {
        return QVariantMap{{QStringLiteral("id"), p.id}, {QStringLiteral("name"), ToQString(p.name)},
            {QStringLiteral("tax"), p.tax}, {QStringLiteral("invite"), (p.mode & 1) != 0},
            {QStringLiteral("expel"), (p.mode & 16) != 0}};
    }));
    static const char* const skillNames[]={"Official Guild Approval","Kafra Contract","Guardian Research","Strengthen Guardians","Guild Extension","Guild's Glory","Great Leadership","Glorious Wounds","Cold Heart","Sharp Gaze","Battle Orders","Regeneration","Restoration","Urgent Call","Permanent Development","Item Emergency Call"};
    auto& skills = cache.guildSkillRows;
    skills.clear();
    for (const auto& skill : g_session.GetGuildSkillItems()) {
        if (!skill.m_isValid || (!skill.level && !skill.upgradable)) continue;
        const auto id = skill.SKID;
        skills.push_back({id, skill.level, skill.upgradable != 0,
            id >= 10000 && id < 10016 ? skillNames[id - 10000] : skill.skillName});
    }
    data.insert(QStringLiteral("skills"), cache.guildSkills.get(skills, [](const auto& a, const auto& b) {
        return a.id == b.id && a.name == b.name && a.level == b.level && a.upgrade == b.upgrade;
    }, [](const auto& row) {
        return QVariantMap{{"id", row.id}, {"name", ToQString(row.name)},
            {"level", row.level}, {"upgrade", row.upgrade}};
    }));
    if (cache.relationGuild != guild.guildId) {
        cache.relations = {};
        cache.relationGuild = guild.guildId;
    }
    data.insert(QStringLiteral("relations"), cache.relations.get(info.relations, [](const auto& a, const auto& b) {
        return a.id == b.id && a.hostile == b.hostile && a.name == b.name;
    }, [&](const auto& row) {
        return QVariantMap{{"guildId", guild.guildId}, {"id", row.id},
            {"name", ToQString(row.name)}, {"hostile", row.hostile}};
    }));
    data.insert(QStringLiteral("bans"), cache.bans.get(info.bans, [](const auto& a, const auto& b) {
        return a.name == b.name && a.reason == b.reason;
    }, [](const auto& row) {
        return QVariantMap{{"name", ToQString(row.name)}, {"reason", ToQString(row.reason)}};
    }));
    state->setGuildWindow(data.finish());
}

QtUiStateAdapter::QtUiStateAdapter()
    : m_rows(std::make_unique<QtUiRowCache>()), m_state(new QtUiState())
{
    m_state->setLastInput(QStringLiteral("No routed input yet."));
    BindCommerceUi(m_state);
    QObject::connect(m_state, &QtUiState::guildActionRequested, m_state,
        [](const QString& action, const QVariantMap& args, bool& sent){
        auto* window=g_windowMgr.m_guildWnd;if(!window)return;
        if(action=="close"){window->SetShow(0);window->StoreInfo();return;}
        if(action=="finishMove"){window->StoreInfo();return;}
        if(action=="move"){int x=args.value("x").toInt(),y=args.value("y").toInt();g_windowMgr.ClampWindowToClient(&x,&y,window->m_w,window->m_h);window->Move(x,y);return;}
        if(action=="tab"){
            const int tab=std::clamp(args.value("tab").toInt(),0,5);
            const u32 flags=g_session.m_guildWindow.menuFlags;
            const u32 required=tab==1?0x01u:tab==2?0x02u:tab==3?0x04u:tab==5?0x10u:0u;
            if(required==0 || (flags&required)!=0){
                window->CloseGuildCombo();
                window->tab=tab;
            }
            return;
        }
        if(action=="refresh"){window->Refresh();return;}
        const auto& guild=g_session.m_localGuild;if(!guild.guildId)return;
        if(action=="emblem" && guild.isMaster){RequestGuildEmblemUpload();return;}
        if(action=="openEmblemList"){RequestGuildEmblemList(*window, args.value("x", 12).toInt(), args.value("y", 124).toInt());return;}
        u32 rankTransferTarget = 0;
        std::vector<u8> packet;
        auto put=[&](int at,u32 value){for(int i=0;i<4;++i)packet[at+i]=static_cast<u8>(value>>(8*i));};
        auto begin=[&](u16 op,int size){packet.assign(size,0);packet[0]=static_cast<u8>(op);packet[1]=static_cast<u8>(op>>8);};
        auto text=[&](int at,int max,const QString& value){const auto bytes=value.toUtf8();if(bytes.size()>=max){g_windowMgr.PushChatEvent("Guild text is too long for the server. Please shorten it.",0x00FF4040u,6);return false;}std::memcpy(packet.data()+at,bytes.constData(),bytes.size());return true;};
        if(action=="notice" && guild.isMaster && (g_session.m_guildWindow.menuFlags&0x80u)){begin(0x16e,186);put(2,guild.guildId);if(!text(6,60,args.value("subject").toString())||!text(66,120,args.value("body").toString()))return;}
        else if(action=="position" && guild.isMaster && (g_session.m_guildWindow.menuFlags&0x02u)){
            const int id=args.value("id").toInt(),tax=args.value("tax").toInt();if(id<0||id>=20||tax<0||tax>50)return;
            begin(0x161,44);packet[2]=44;put(4,id);put(8,(args.value("invite").toBool()?1:0)|(args.value("expel").toBool()?16:0));put(12,id);put(16,tax);
            if(!text(20,24,args.value("name").toString()))return;
        } else if(action=="skill" && guild.isMaster && (g_session.m_guildWindow.menuFlags&0x04u) && g_session.GetGuildSkillPoint()>0){
            const int id=args.value("id").toInt();bool allowed=false;for(const auto& skill:g_session.GetGuildSkillItems())if(skill.SKID==id&&skill.upgradable)allowed=true;
            if(!allowed)return;begin(0x112,4);packet[2]=static_cast<u8>(id);packet[3]=static_cast<u8>(id>>8);
        } else if(action=="openMemberRank"){
            window->OpenMemberRank(args.value("character").toUInt(), args.value("x").toInt(), args.value("y").toInt(),
                args.value("width", 150).toInt(), args.value("height", 28).toInt());
            return;
        } else if(action=="closeGuildCombo"){
            window->CloseGuildCombo();
            return;
        } else if(action=="applyMemberRanks"){
            const auto& info = g_session.m_guildWindow;
            rankTransferTarget = window->rankEdits.TransferTarget(info, guild.guildId);
            if (args.value("transferTarget").toUInt() != rankTransferTarget) return;
            packet = window->rankEdits.BuildPacket(info, guild.guildId, guild.isMaster);
            if (packet.empty()) return;
        } else if(action=="disband" && guild.isMaster){
            if (!args.value("confirmed").toBool() || args.value("guildId").toUInt() != guild.guildId
                || guild.name.empty() || args.value("name").toString() != ToQString(guild.name)) return;
            // The server compares the key with the guild's original wire name.
            auto* mode = g_modeMgr.GetCurrentGameMode();
            sent = mode && mode->SendMsg(119, reinterpret_cast<msgparam_t>(guild.name.c_str()), 0, 0) != 0;
            if (!sent) g_windowMgr.PushChatEvent("Unable to send guild request.", 0x00FF4040u, 6);
            return;
        } else if(action=="expel" && (guild.isMaster || (guild.permissions & 0x10u))){
            const auto account = args.value("account").toUInt();
            const auto character = args.value("character").toUInt();
            const auto& info = g_session.m_guildWindow;
            if (!args.value("confirmed").toBool() || args.value("guildId").toUInt() != guild.guildId
                || !account || !character || character == g_session.m_gid) return;
            const auto member = std::find_if(info.members.begin(), info.members.end(), [&](const auto& entry) {
                return entry.account == account && entry.character == character;
            });
            if (member == info.members.end() || member->name == info.master) return;
            begin(0x15b, 54);put(2, guild.guildId);put(6, account);put(10, character);
            if (!text(14, 40, args.value("reason").toString())) return;
        } else if(action=="removeRelation" && guild.isMaster){
            const auto id = args.value("id").toUInt();
            const bool hostile = args.value("hostile").toBool();
            const auto& relations = g_session.m_guildWindow.relations;
            if (args.value("guildId").toUInt() != guild.guildId || !id
                || std::none_of(relations.begin(), relations.end(), [&](const auto& relation) {
                return relation.id == id && relation.hostile == hostile;
            })) return;
            begin(0x183, 10);put(2, id);put(6, hostile ? 1 : 0);
        } else if(action=="leave" && !guild.isMaster && args.value("confirmed").toBool()){
            if (args.value("guildId").toUInt() != guild.guildId) return;
            begin(0x159,54);put(2,guild.guildId);put(6,g_session.m_aid);put(10,g_session.m_gid);if(!text(14,40,args.value("reason").toString()))return;
        } else return;
        sent = CRagConnection::instance()->SendPacket(reinterpret_cast<const char*>(packet.data()), static_cast<int>(packet.size()));
        if (sent && action=="applyMemberRanks") window->rankEdits.ClearSent(rankTransferTarget);
        if (!sent) g_windowMgr.PushChatEvent("Unable to send guild request.", 0x00FF4040u, 6);
    }, Qt::DirectConnection);
    QObject::connect(m_state, &QtUiState::chatFocusRequested, [this](int field) {
        if(auto* chat=g_windowMgr.m_chatWnd)chat->FocusQtInput(field);
        syncChat();
    });
    QObject::connect(m_state, &QtUiState::chatEditRequested, [this](int field,const QString& text) {
        if(auto* chat=g_windowMgr.m_chatWnd)chat->SetQtInputText(field,text.toUtf8().toStdString());
        syncChat();
    });
    QObject::connect(m_state, &QtUiState::chatKeyRequested, [this](int key) {
        const bool combo = g_windowMgr.m_chatWnd && g_windowMgr.m_chatWnd->GetSourceCombo();
        if ((combo || key == VK_UP || key == VK_DOWN || (key == VK_ESCAPE && g_windowMgr.m_battleMsgOptionWnd))
            && g_windowMgr.OnQtKeyDown(key, false, false, false)) {
            syncChat();
            return;
        }
        if(auto* chat=g_windowMgr.m_chatWnd)chat->HandleKeyDown(key);
        syncChat();
    });
    QObject::connect(m_state, &QtUiState::closeCutinRequested, [] {
        if (CGameMode* const mode = g_modeMgr.GetCurrentGameMode()) {
            mode->SendMsg(113, reinterpret_cast<msgparam_t>(""), static_cast<msgparam_t>(-1), 0);
        }
    });
}

QtUiStateAdapter::~QtUiStateAdapter()
{
    delete m_state;
    m_state = nullptr;
}

QObject* QtUiStateAdapter::stateObject() const
{
    return m_state;
}

void QtUiStateAdapter::syncChat()
{
    m_rows->layers.refresh();
    PopulateChatWindowState(m_state, *m_rows);
    if (m_state) {
        m_state->setSayDialogAboveChat(m_state->sayDialogVisible() && g_windowMgr.IsSayDialogAboveChat());
    }
}
void QtUiStateAdapter::syncMessenger()
{
    m_rows->layers.refresh();
    PopulateFriendPartyState(m_state, *m_rows);
}

void QtUiStateAdapter::setLastInput(const QString& value)
{
    if (m_state) {
        m_state->setLastInput(value.isEmpty() ? QStringLiteral("No routed input yet.") : value);
    }
}

bool QtUiStateAdapter::syncMenu(RenderBackendType activeBackend,
    RenderBackendType nativeOverlayBackend)
{
    if (!m_state) {
        return false;
    }

    const QString backendName = BackendToQString(activeBackend);
    const QString modeName = BuildMenuModeText();
    const QString wallpaperRevision = BuildWallpaperRevisionText();
    const QString renderPath = BuildRenderPathText(nativeOverlayBackend);
    const QString loginStatus = ToQString(g_windowMgr.GetLoginStatus());
    const QString chatPreview = BuildChatPreviewText(*m_rows);
    const QString lastInput = m_state->lastInput();

    m_state->setBackendName(backendName);
    m_state->setModeName(modeName);
    m_state->setWallpaperRevision(wallpaperRevision);
    m_state->setCutinInfo(QString(), -1);
    m_state->setRenderPath(renderPath);
    m_state->setArchitectureNote(BuildArchitectureNote(nativeOverlayBackend));
    m_state->setLoginStatus(loginStatus);
    m_state->setChatPreview(chatPreview);
    m_state->setSmoothSprites(GetCachedGraphicsSettings().spriteFilter == SpriteFilterMode::Smooth);
    m_state->setUiScale(static_cast<double>(GetConfiguredUiScaleFactor()));
    const std::array<QString, 6> debugInputs{backendName, modeName, renderPath, loginStatus, chatPreview, lastInput};
    if (m_rows->debugInputs != debugInputs) {
        m_rows->debugInputs = debugInputs;
        m_state->setDebugOverlayData(BuildDebugOverlayData(
            backendName, modeName, renderPath, loginStatus, chatPreview, lastInput));
    }
    PopulateLoginPanelState(m_state);
    PopulateCharSelectState(m_state);
    PopulateMakeCharState(m_state);
    PopulateServerSelectState(m_state);
    PopulateLoadingState(m_state);
    // Build the hidden inventory delegates once during the server settle
    // window. Normal gameplay sync still publishes the latest packet state.
    auto* game = g_modeMgr.GetCurrentGameMode();
    const bool waiting = game && m_state->loadingVisible()
        && game->m_mapLoadingStage == CGameMode::MapLoading_AwaitActors;
    if (!waiting) {
        m_rows->loadingCommercePrepared = false;
        m_rows->loadingChatPrepared = false;
    }
    ClearGameplayUiState(m_state, m_rows->loadingCommercePrepared);
    if (waiting) {
        // Login packets can arrive after the initial warm-up. Refresh when
        // the inventory fills, including split equipment and bag replies.
        const auto count = g_session.GetInventoryItems().size();
        const auto elapsed = GetTickCount() - game->m_mapLoadingAckTick;
        if (elapsed >= 50 && (count || elapsed >= 110)
            && (!m_rows->loadingCommercePrepared || count != m_rows->loadingInventoryCount)) {
            PopulateCommerceUi(m_state, *game, true);
            m_rows->loadingCommercePrepared = true;
            m_rows->loadingInventoryCount = count;
        }
    }
    // Session-owned roster data is reset at zone acceptance. Drop converted
    // rows here as well, even when neither social tab is currently open.
    m_rows->guildUi = {};
    m_rows->guildSkills = {};
    m_rows->guildSkillRows.clear();
    m_rows->relations = {};
    m_rows->bans = {};
    m_rows->friendOptions = {};
    m_rows->messengerUi = {};
    m_rows->messengerRows = {};
    m_rows->messengerActions = {};
    m_rows->lockAnchor = {};
    m_rows->layers.refresh();
    QVariantMap menuDialogs;
    if (g_windowMgr.m_roomMessageBox)
        menuDialogs.insert("roomMessage", RoomMessageData(m_state, true, m_rows->layers));
    // Prepare the retained chat controls on a separate loading frame.
    // Keep input inactive and leave any room dialog in control of the UI.
    if (waiting && menuDialogs.isEmpty()) {
        if (!m_rows->loadingChatPrepared && GetTickCount() - game->m_mapLoadingAckTick >= 140) {
            g_windowMgr.PrepareChatWindow();
            PopulateChatControls(m_state, *m_rows, g_windowMgr.m_chatWnd);
            m_rows->loadingChatPrepared = true;
        }
    } else {
        m_rows->loadingChatPrepared = false;
    }
    if (!m_rows->loadingChatPrepared) m_state->setChatWindowUi(menuDialogs);
    PopulateOptionState(m_state, *m_rows);
    return true;
}

void QtUiStateAdapter::syncMinimap()
{
    PopulateMinimapState(m_state, *m_rows);
}

bool QtUiStateAdapter::syncGameplay(CGameMode& mode,
    RenderBackendType activeBackend,
    RenderBackendType nativeOverlayBackend,
    int mouseX,
    int mouseY)
{
    if (!m_state) {
        return false;
    }

    // Batch the timings to keep file I/O out of individual stage samples.
    using Clock = std::chrono::steady_clock;
    const bool profiling = DebugLogEnabled(DebugLogPerformance);
    static thread_local std::array<double, 34> totals{}, peaks{};
    static thread_local unsigned frames = 0;
    auto last = profiling ? Clock::now() : Clock::time_point{};
    auto detailStart = last;
    auto detail = [&](size_t stage) {
        if (!profiling) return;
        const auto now = Clock::now();
        const double us = std::chrono::duration<double, std::micro>(now - detailStart).count();
        totals[stage] += us;
        peaks[stage] = (std::max)(peaks[stage], us);
        detailStart = now;
    };
    auto mark = [&](size_t stage) {
        if (!profiling) return;
        const auto now = Clock::now();
        const double us = std::chrono::duration<double, std::micro>(now - last).count();
        totals[stage] += us;
        peaks[stage] = (std::max)(peaks[stage], us);
        detailStart = last = now;
    };

    const QString backendName = BackendToQString(activeBackend);
    const QString modeName = QStringLiteral("Gameplay");
    const QString wallpaperRevision = BuildWallpaperRevisionText();
    const QString renderPath = BuildRenderPathText(nativeOverlayBackend);
    const QString loginStatus = ToQString(g_windowMgr.GetLoginStatus());
    const QString chatPreview = BuildChatPreviewText(*m_rows);
    const QString lastInput = m_state->lastInput();

    m_state->setBackendName(backendName);
    m_state->setModeName(modeName);
    m_state->setWallpaperRevision(wallpaperRevision);
    // The image provider uses the original filename bytes. Keep their identity
    // for revision tracking even when the local text codec cannot decode them.
    m_state->setCutinInfo(QString::fromLatin1(mode.m_showImageInfo.name.c_str()), mode.m_showImageInfo.type);
    m_state->setRenderPath(renderPath);
    m_state->setArchitectureNote(BuildArchitectureNote(nativeOverlayBackend));
    m_state->setLoginStatus(loginStatus);
    m_state->setChatPreview(chatPreview);
    m_state->setSmoothSprites(GetCachedGraphicsSettings().spriteFilter == SpriteFilterMode::Smooth);
    m_state->setUiScale(static_cast<double>(GetConfiguredUiScaleFactor()));
    const std::array<QString, 6> debugInputs{backendName, modeName, renderPath, loginStatus, chatPreview, lastInput};
    if (m_rows->debugInputs != debugInputs) {
        m_rows->debugInputs = debugInputs;
        m_state->setDebugOverlayData(BuildDebugOverlayData(
            backendName, modeName, renderPath, loginStatus, chatPreview, lastInput));
    }
    PopulateLoginPanelState(m_state);
    PopulateCharSelectState(m_state);
    PopulateMakeCharState(m_state);
    PopulateServerSelectState(m_state);
    PopulateLoadingState(m_state);
    PopulateNpcMenuState(m_state);
    PopulateSayDialogState(m_state, *m_rows);
    PopulateNpcInputState(m_state);
    PopulateChooseMenuState(m_state);
    g_windowMgr.SyncCommerceWindows(IsGameplayUiSuppressed(m_state));
    m_rows->layers.refresh();
    auto* auction = g_windowMgr.m_auctionWnd;
    QVariantMap auctionData;
    if (IsGameplayWindowVisible(m_state, auction) && !g_windowMgr.HasGameplayInputModal()) {
        auctionData = auction->QtDisplayData();
        auctionData.insert("layer", m_rows->layers.relative(auction));
    }
    m_state->setAuctionData(auctionData);
    QVariantMap historyData;
    auto* history = g_windowMgr.m_prohibitionHistoryWnd;
    if (IsGameplayWindowVisible(m_state, history)) {
        const auto text = [](const std::string& value) {
            return QString::fromStdString(ro::DecodeSourceText(value, ro::SelectedSourceTextCodePage()).value_or(value));
        };
        QVariantList lines, buttons;
        for (const auto& line : history->VisibleLines())
            lines.append(QVariantMap{{"y", line.y}, {"text", text(line.text)}});
        const auto button = [&](RECT rect, QString label, bool pressed, bool close) {
            buttons.append(QVariantMap{{"x", int(rect.left - history->m_x)}, {"y", int(rect.top - history->m_y)},
                {"w", int(rect.right - rect.left)}, {"h", int(rect.bottom - rect.top)},
                {"label", label}, {"pressed", pressed}, {"close", close}});
        };
        for (int i = 0; i < UIProhibitionHistoryWnd::ActionCount; ++i) {
            const auto action = static_cast<UIProhibitionHistoryWnd::Action>(i);
            button(history->ActionRect(action), text(history->Labels()[i]), action == history->PressedAction(), false);
        }
        button(history->CloseRect(), QStringLiteral("×"), history->ClosePressed(), true);
        historyData = {{"x", history->m_x}, {"y", history->m_y}, {"w", history->m_w}, {"h", history->m_h},
                       {"layer", m_rows->layers.relative(history)}, {"lines", lines}, {"buttons", buttons}};
    }
    m_state->setProhibitionData(historyData);
    QVariantList prompts;
    for (auto* prompt : g_windowMgr.m_groundSkillTextWindows) {
        if (!IsGameplayWindowVisible(m_state, prompt)) continue;
        auto data = prompt->QtDisplayData();
        data.insert("layer", m_rows->layers.relative(prompt));
        prompts.append(data);
    }
    m_state->setGroundPrompts(prompts);
    PopulateItemShopState(m_state, m_rows->layers);
    PopulateItemPurchaseState(m_state, m_rows->layers);
    PopulateItemSellState(m_state, m_rows->layers);
    mark(0);
    PopulateShortCutState(m_state, *m_rows);
    mark(1);
    PopulateBasicInfoState(m_state, *m_rows);
    PopulateStatusState(m_state, *m_rows);
    mark(2);
    PopulateChatWindowState(m_state, *m_rows);
    mark(3);
    PopulateRechargeGaugeState(m_state);
    PopulateInventoryState(m_state, *m_rows);
    detail(10);
    PopulateCommerceUi(m_state,mode,IsGameplayUiSuppressed(m_state));
    detail(11);
    PopulateStorageState(m_state, *m_rows);
    detail(12);
    mark(4);
    PopulateFriendPartyState(m_state, *m_rows);
    detail(13);
    PopulateGuildWindow(m_state, mode, *m_rows);
    detail(14);
    PopulatePartySetupState(m_state);
    PopulatePartyInviteState(m_state);
    mark(5);
    PopulateEquipState(m_state, *m_rows);
    detail(21);
    PopulateSkillListState(m_state);
    detail(22);
    PopulateItemInfoState(m_state, m_rows->layers);
    detail(23);
    PopulateSkillDescribeState(m_state, m_rows->layers);
    detail(24);
    PopulateItemIdentifyState(m_state);
    detail(25);
    PopulateSkillSelectState(m_state);
    detail(26);
    PopulateItemCompositionState(m_state);
    detail(27);
    PopulateOptionState(m_state, *m_rows);
    detail(28);
    mark(6);
    syncMinimap();
    detail(15);
    const int uiMouseX = UiScaleRawToLogicalCoordinate(mouseX);
    const int uiMouseY = UiScaleRawToLogicalCoordinate(mouseY);
    PopulateStatusIconsState(m_state, *m_rows, uiMouseX, uiMouseY);
    detail(16);
    PopulateShopChoiceState(m_state);
    PopulateNotificationState(m_state);
    detail(17);

    mark(7);
    QVariant targetMarker;
    QVariantList anchors;
    if (mode.m_world && mode.m_view) {
        const matrix& viewMatrix = mode.m_view->GetViewMatrix();
        const float cameraLongitude = mode.m_view->GetCameraLongitude();
        const u32 now = GetTickCount();

        auto appendPartyHpAnchor = [&](CGameActor* actor) {
            if (!actor || actor->m_isPc == 0 || !actor->m_isVisible) {
                return;
            }
            if (ro::session::IsLocalMapActor(actor->m_gid)) {
                return;
            }
            if (actor->m_stateId == kGameActorDeathStateId) {
                return;
            }

            const NamePair* const cachedEntry = FindCachedHoverActorNameEntry(mode, actor);
            if (!cachedEntry || cachedEntry->name.empty()) {
                SendActorNameRequest(mode, actor->m_gid);
                return;
            }

            const FRIEND_INFO* matchedMember = nullptr;
            for (const FRIEND_INFO& member : g_session.GetPartyList()) {
                if (member.characterName == cachedEntry->name) {
                    matchedMember = &member;
                    break;
                }
            }
            if (!matchedMember || matchedMember->partyMaxHp <= 0
                || !g_session.IsPartyMemberOnMap(*matchedMember, g_session.m_curMap)) {
                return;
            }

            int centerX = 0;
            int labelY = 0;
            if (!mode.m_world->ProjectKnownActorMarker(viewMatrix, cameraLongitude, actor, &centerX, nullptr, &labelY)) {
                return;
            }

            const auto metrics=ResolvePlayerVitalsScreenMetrics(mode.m_view);
            anchors.push_back(MakePartyHpBarAnchor(centerX, labelY + metrics.topDelta, matchedMember->partyHp, matchedMember->partyMaxHp,metrics));
        };

        auto appendChatBubbleAnchor = [&](CGameActor* actor) {
            if (!actor || !actor->m_isVisible || !actor->HasActiveChatBubble(now)) {
                return;
            }

            int bubbleX = 0;
            int bubbleBottomY = 0;
            if (!mode.m_world->GetActorSpeechBubbleAnchor(viewMatrix, actor->m_gid, &bubbleX, &bubbleBottomY)) {
                return;
            }

            anchors.push_back(MakeSpeechBubbleAnchor(ToQString(actor->GetChatBubbleText()),
                bubbleX,
                bubbleBottomY));
        };

        appendChatBubbleAnchor(mode.m_world->m_player);
        for (const auto& runtimeEntry : mode.m_runtimeActors) {
            CGameActor* const actor = runtimeEntry.second;
            if (!actor || actor == mode.m_world->m_player) {
                continue;
            }
            appendPartyHpAnchor(actor);
            appendChatBubbleAnchor(actor);
        }
        auto& reported = m_rows->reportedTalkboxDeadlines;
        for (auto it = reported.begin(); it != reported.end();) {
            if (static_cast<s32>(it->second - now) <= 0) it = reported.erase(it);
            else ++it;
        }
        for (const CSkill* skill : mode.m_world->m_skillList) {
            if (!skill || !skill->HasActiveChatBubble(now)) {
                continue;
            }
            int bubbleX = 0;
            int bubbleBottomY = 0;
            const bool projected = mode.m_world->GetSkillSpeechBubbleAnchor(viewMatrix, skill->m_aid, &bubbleX, &bubbleBottomY);
            auto& deadline = reported[skill->m_aid];
            if (deadline != skill->m_chatTick) {
                deadline = skill->m_chatTick;
                DbgLog("[GameMode] [TalkieBox] overlay unit=%u visible=%d projected=%d pos=(%d,%d)\n",
                    skill->m_aid, int(skill->m_isVisible), int(projected), bubbleX, bubbleBottomY);
            }
            if (projected) {
                anchors.push_back(MakeSkillTalkboxAnchor(ToQString(skill->GetChatBubbleText()), bubbleX, bubbleBottomY));
            }
        }

        const bool hasUiItemHover = TryAppendHoveredUiItemAnchor(&anchors, uiMouseX, uiMouseY);
        const bool hasStatusIconHover = !hasUiItemHover && TryAppendHoveredStatusIconAnchor(m_state, m_rows->hoveredIcon, &anchors);
        detail(18);
        mark(8);
        const auto pickStart = detailStart;
        const bool blocksGameplayHover = hasUiItemHover || hasStatusIconHover ||
            g_windowMgr.HasWindowAtPoint(uiMouseX, uiMouseY);

        int labelX = 0;
        int labelY = 0;
        CGameActor* hoveredActor = nullptr;
        detail(30);
        const bool actorHit = !blocksGameplayHover && mode.m_world->FindHoveredActorScreen(viewMatrix,
                cameraLongitude,
                mouseX,
                mouseY,
                &hoveredActor,
                &labelX,
                &labelY, true);
        detail(31);
        if (actorHit) {
            if (!hoveredActor || hoveredActor->m_gid != mode.MarkerTargetGid()) {
                int anchorX = labelX;
                int anchorY = labelY + kQtActorLabelVerticalOffset;
                if (hoveredActor == mode.m_world->m_player || ro::session::IsLocalMapActor(hoveredActor->m_gid)) {
                    mode.m_world->GetPlayerScreenLabel(viewMatrix, cameraLongitude, &anchorX, &anchorY);
                } else {
                    mode.m_world->ProjectKnownActorMarker(viewMatrix, cameraLongitude, hoveredActor, &anchorX, nullptr, &anchorY);
                }
                // Owned companions draw the same zoom-scaled HP/SP overlay as the
                // local player, so their hover name must clear those bars too.
                if (hoveredActor->m_isPc || ActorHasPlayerStyleVitalsOverlay(hoveredActor)) {
                    anchorY += ResolvePlayerStyleVitalsNameOffsetY(mode.m_view);
                } else {
                    anchorY += kQtActorLabelVerticalOffset;
                }
                anchors.push_back(MakeActorNameplate(m_rows->hoverName, mode, hoveredActor,
                    ResolveActorLabel(m_rows->hoverText, mode, hoveredActor), anchorX, anchorY));
            }
        } else if (!blocksGameplayHover) {
            CItem* hoveredItem = nullptr;
            if (mode.m_world->FindHoveredGroundItemScreen(viewMatrix,
                    mouseX,
                    mouseY,
                    &hoveredItem,
                    &labelX,
                    &labelY)) {
                QVariantMap anchor = MakeAnchor(ToQString(ResolveGroundItemLabel(hoveredItem)),
                    labelX, labelY, QStringLiteral("#c0087f5b"),
                    (hoveredItem && hoveredItem->m_identified != 0) ? QStringLiteral("#ffffff") : QStringLiteral("#b8b8b8"));
                // QML centers using the actual rendered text width and height.
                anchor.insert(QStringLiteral("centerX"), labelX);
                anchor.insert(QStringLiteral("bottomY"), labelY);
                anchors.push_back(anchor);
            }
        }

        detail(32);
        if (mode.MarkerTargetGid() != 0) {
            const auto actorIt = mode.m_runtimeActors.find(mode.MarkerTargetGid());
            if (actorIt != mode.m_runtimeActors.end() && actorIt->second && actorIt->second->m_isVisible) {
                int topY = 0;
                if (mode.m_world->ProjectKnownActorMarker(viewMatrix,
                        cameraLongitude,
                        actorIt->second,
                        &labelX,
                        &topY,
                        &labelY, &m_rows->lockAnchor)) {
                    const QString lockLabel = ResolveActorLabel(m_rows->lockText, mode, actorIt->second);
                    if (mode.m_autoFollow.gid || !lockLabel.isEmpty())
                        targetMarker = QPoint(labelX, topY);
                    if (!lockLabel.isEmpty()) {
                        anchors.push_back(MakeActorNameplate(m_rows->lockName, mode, actorIt->second, lockLabel,
                            labelX, labelY + kQtActorLabelVerticalOffset));
                    }
                }
            }
        }
        detail(33);
        detailStart = pickStart; // Retain the combined pickLabels metric.
    }

    detail(19);
    if (!targetMarker.isValid()) m_rows->lockAnchor = {};
    m_state->setTargetMarker(targetMarker);
    detail(29);
    m_state->setAnchors(anchors);
    detail(20);
    mark(9);
    if (profiling && ++frames == 120) {
        for (auto& value : totals) value /= frames;
        DbgLog("[QtSync] us/frame base=%.1f hotkeys=%.1f basicStatus=%.1f chat=%.1f inventory=%.1f social=%.1f panels=%.1f mapBuffs=%.1f bubbles=%.1f hover=%.1f peakUs=[%.1f,%.1f,%.1f,%.1f,%.1f,%.1f,%.1f,%.1f,%.1f,%.1f]\n",
            totals[0], totals[1], totals[2], totals[3], totals[4], totals[5], totals[6], totals[7], totals[8], totals[9],
            peaks[0], peaks[1], peaks[2], peaks[3], peaks[4], peaks[5], peaks[6], peaks[7], peaks[8], peaks[9]);
        DbgLog("[QtSync] detail avg/peak us bagGauge=%.1f/%.1f commerce=%.1f/%.1f storage=%.1f/%.1f friends=%.1f/%.1f guild=%.1f/%.1f minimap=%.1f/%.1f buffs=%.1f/%.1f noticesShop=%.1f/%.1f anchorsTips=%.1f/%.1f pickLabels=%.1f/%.1f publishLabels=%.1f/%.1f targetMarker=%.1f/%.1f\n",
            totals[10], peaks[10], totals[11], peaks[11], totals[12], peaks[12], totals[13], peaks[13],
            totals[14], peaks[14], totals[15], peaks[15], totals[16], peaks[16], totals[17], peaks[17],
            totals[18], peaks[18], totals[19], peaks[19], totals[20], peaks[20], totals[29], peaks[29]);
        DbgLog("[QtSync] hover avg us window=%.1f actorPick=%.1f hoverLabelAndItems=%.1f lockedTarget=%.1f\n",
            totals[30], totals[31], totals[32], totals[33]);
        if (peaks[19] >= 1000.0) {
            DbgLog("[QtSync] hover peak us window=%.1f actorPick=%.1f hoverLabelAndItems=%.1f lockedTarget=%.1f\n",
                peaks[30], peaks[31], peaks[32], peaks[33]);
        }
        if (*std::max_element(peaks.begin() + 21, peaks.begin() + 29) >= 1000.0) {
            DbgLog("[QtSync] panel peak us equip=%.1f skills=%.1f itemInfo=%.1f skillInfo=%.1f identify=%.1f select=%.1f compose=%.1f options=%.1f\n",
                peaks[21], peaks[22], peaks[23], peaks[24], peaks[25], peaks[26], peaks[27], peaks[28]);
        }
        peaks.fill(0);
        frames = 0;
        totals.fill(0);
    }
    return true;
}
