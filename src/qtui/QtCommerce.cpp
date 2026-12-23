#include "QtCommerce.h"
#include "QtProjectionMap.h"
#include "QtUiState.h"
#include "core/Globals.h"
#include "core/SourceTextCodec.h"
#include "gamemode/Commerce.h"
#include "gamemode/GameMode.h"
#include "session/Session.h"
#include "ui/UIWindowMgr.h"
#include "ui/UIItemWnd.h"
#include "ui/UIStorageWnd.h"
#include "ui/UIEquipWnd.h"
#include "EquipmentLayoutForQt.h"
#include "ui/UIItemInfoWnd.h"
#include "ui/UIPlayerContextMenuWnd.h"
#include "ui/UiScale.h"
#include "world/World.h"
#include "world/GameActor.h"
#include "ui/UIChatRoomEntry.h"
#include "gamemode/View.h"
#include <QVariantMap>
#include <QColor>
#include <QFont>
#include <QFontMetrics>
#include "ui/UiMetrics.h"
#include <algorithm>
#include "ui/UIShopCommon.h"
#include "item/ItemTab.h"

namespace {
QString str(const std::string& s){return QString::fromUtf8(s.data(),int(s.size()));}
QVariantMap row(const ITEM_INFO& item,u32 count=0xffffffffu,u32 price=0){return {{"index",item.m_itemIndex},{"id",item.GetItemId()},{"name",str(shopui::GetItemDisplayName(item))},{"count",count==0xffffffffu?u32(item.m_num):count},{"price",price},{"identified",item.m_isIdentified!=0},{"equipped",item.m_wearLocation!=0},{"wearMask",int(item.m_wearLocation)},{"equip",item.m_location!=0},{"description",str(item.GetDescription())},{"hoverText",str(shopui::BuildItemHoverText(item))},{"nameColor",QColor::fromRgba(item.GetNameColorArgb()).name(QColor::HexArgb)}};}
struct WindowGeometry {
    int x = 0, y = 0, width = 0, height = 0;
    bool visible = false;
    QVariantMap values;

    const QVariantMap& get(const ro::commerce::Window& window, bool suppressed)
    {
        const bool shown = window.visible && !suppressed;
        if (values.isEmpty() || visible != shown || x != window.x || y != window.y
            || width != window.width || height != window.height) {
            visible = shown;
            x = window.x;
            y = window.y;
            width = window.width;
            height = window.height;
            values = {{"visible",visible},{"x",x},{"y",y},{"width",width},{"height",height}};
        }
        return values;
    }
};

// Keep only the current projection of each list. Qt shares the list with
// the published state until an actual edit detaches it.
class ItemRows {
    struct Entry {
        ITEM_INFO item;
        u32 count, price, quote;

        bool matches(const ITEM_INFO& next, u32 amount, u32 cost, u32 shopQuote) const
        {
            // Forged and manufactured names can resolve after the item arrives.
            if (next.m_slot[0] == 254 || next.m_slot[0] == 255) return false;
            return count == amount && price == cost && quote == shopQuote
                && item.m_itemIndex == next.m_itemIndex && item.m_itemName == next.m_itemName
                && item.m_itemType == next.m_itemType && item.m_num == next.m_num
                && item.m_isIdentified == next.m_isIdentified && item.m_isYours == next.m_isYours
                && item.m_wearLocation == next.m_wearLocation && item.m_location == next.m_location
                && item.m_refiningLevel == next.m_refiningLevel
                && std::equal(item.m_slot, item.m_slot + 4, next.m_slot);
        }
    };
    std::vector<Entry> previous;
    QVariantList values;
    size_t cursor = 0;

public:
    void append(const ITEM_INFO& item, u32 count = 0xffffffffu, u32 price = 0, u32 quote = 0)
    {
        const auto i = cursor++;
        if (i < previous.size() && previous[i].matches(item, count, price, quote)) return;
        auto data = row(item, count, price);
        if (quote) data[QStringLiteral("shopQuoteId")] = quote;
        if (i == previous.size()) {
            previous.push_back({item, count, price, quote});
            values.push_back(std::move(data));
        } else {
            previous[i] = {item, count, price, quote};
            if (values.at(i) != data) values[i] = std::move(data);
        }
    }

    const QVariantList& finish()
    {
        if (cursor < previous.size()) {
            previous.resize(cursor);
            values.resize(static_cast<qsizetype>(cursor));
        }
        cursor = 0;
        return values;
    }

    const QVariantList& offers(const std::vector<ro::commerce::Offer>& list, u32 quote = 0)
    {
        for (const auto& offer : list) append(offer.item, offer.amount, offer.price, quote);
        return finish();
    }
};

void DescribeCommerceItem(const QVariantMap& args)
{
    using namespace ro::commerce;
    const QString from = args.value("from").toString();
    const u32 index = args.value("index").toUInt();
    const ITEM_INFO* item = nullptr;
    ItemInfoSource source = ItemInfoSource::Snapshot;
    const auto findOffer = [index](const std::vector<Offer>& entries) -> const ITEM_INFO* {
        const auto found = std::find_if(entries.begin(), entries.end(), [index](const Offer& offer) {
            return offer.item.m_itemIndex == index && offer.amount != 0;
        });
        return found == entries.end() ? nullptr : &found->item;
    };
    if (from == "inventory") {
        item = g_session.GetInventoryItemByIndex(index);
        source = ItemInfoSource::Inventory;
    } else if (from == "cart") {
        const auto found = state.cartItems.find(index);
        if (found != state.cartItems.end()) item = &found->second;
        source = ItemInfoSource::Cart;
    } else if (from == "vending" && state.vending.visible) {
        item = findOffer(state.draft);
    } else if (from == "shop" && state.shop.visible) {
        item = findOffer(state.shopItems);
    } else if (from == "trade-local" && state.trade.visible && state.tradeActive) {
        item = findOffer(state.localOffer);
    } else if (from == "trade-remote" && state.trade.visible && state.tradeActive) {
        // 00E9 has no inventory index. The rendered row identifies an offer;
        // never resolve its default index zero against another item owner.
        bool valid = false;
        const int ordinal = args.value("row").toInt(&valid);
        if (valid && ordinal >= 0 && size_t(ordinal) < state.remoteOffer.size()
            && state.remoteOffer[size_t(ordinal)].amount != 0)
            item = &state.remoteOffer[size_t(ordinal)].item;
    } else if (from == "equipment" && state.equipment.visible) {
        const auto found = std::find_if(state.viewedEquipment.begin(), state.viewedEquipment.end(),
            [index](const ITEM_INFO& entry) { return entry.m_itemIndex == index; });
        if (found != state.viewedEquipment.end()) item = &*found;
    }
    // A queued UI callback must not describe a replacement row of another ID.
    const u32 expectedId = args.value("id").toUInt();
    if (item && expectedId && expectedId == item->GetItemId())
        g_windowMgr.ShowItemInfoWindow(*item, UiScaleRawToLogicalCoordinate(args.value("x").toInt()),
            UiScaleRawToLogicalCoordinate(args.value("y").toInt()), source);
}
}

// Only rebuild cards when the inspection snapshot or available space changes.
struct InspectedGear {
    QVariantList previous;
    QVariantMap panel;
    std::array<int, 8> appearance{};
    equipmentLayout::Layout layout;
    bool compact = false;

    void update(ro::commerce::State& s, const QVariantList& items) {
        auto& window = s.equipment;
        if (!window.visible) return;
        const auto client = g_windowMgr.GetChatClientRect();
        const auto& a = s.equipmentLook;
        const std::array<int,8> look{a.job, a.hair, a.lower, a.middle, a.upper,
                                     a.hairColor, a.clothesColor, a.sex};
        const bool changed = previous != items || appearance != look || panel.isEmpty();
        if (changed) {
            previous = items;
            appearance = look;
            std::vector<const ITEM_INFO*> worn;
            for (const auto& item : s.viewedEquipment) worn.push_back(&item);
            const auto assigned = UIEquipWnd::AssignSlots(worn);
            std::array<int, 11> heights{};
            QVariantList cards;
            for (int i = 0; i < 11; ++i) {
                const auto* item = assigned[i];
                const auto label = item ? str(shopui::BuildItemHoverNameText(*item)) : QString();
                heights[i] = equipmentLayout::NameHeightForQt(label);
                QVariantMap card{{"slotName", QString::fromLatin1(equipmentLayout::labels[i])},
                    {"label", label}, {"occupied", item != nullptr}, {"hovered", false},
                    {"itemId", item ? int(item->GetItemId()) : 0}};
                if (item) card.insert("item", items.at(item - s.viewedEquipment.data()));
                cards.append(card);
            }
            layout = equipmentLayout::Build(heights);
            panel.insert("slots", cards);
        }
        const bool small = client.right < layout.width || client.bottom < layout.height;
        if (changed || compact != small) {
            compact = small;
            const auto frame = small ? equipmentLayout::Build({}, true) : layout;
            auto cards = panel.value("slots").toList();
            for (int i = 0; i < 11; ++i) {
                auto card = cards.at(i).toMap();
                const auto& box = frame.cards[i];
                const auto& icon = frame.icons[i];
                const auto& name = frame.names[i];
                card.insert("cardX",box.x); card.insert("cardY",box.y);
                card.insert("cardWidth",box.width); card.insert("cardHeight",box.height);
                card.insert("x",icon.x); card.insert("y",icon.y);
                card.insert("width",icon.width); card.insert("height",icon.height);
                card.insert("nameX",name.x); card.insert("nameY",name.y);
                card.insert("nameWidth",name.width); card.insert("nameHeight",name.height);
                cards[i] = card;
            }
            const auto preview = QStringLiteral("image://openmidgard/inspectpreview?%1-%2-%3-%4-%5-%6-%7-%8")
                .arg(a.job).arg(a.hair).arg(a.lower).arg(a.middle).arg(a.upper)
                .arg(a.hairColor).arg(a.clothesColor).arg(a.sex);
            panel = {{"slots", cards}, {"compact", small}, {"previewX",frame.preview.x},
                     {"previewY",frame.preview.y}, {"previewWidth",frame.preview.width},
                     {"previewHeight",frame.preview.height + 30}, {"source",preview}};
        }
        const int width = small ? 256 : layout.width;
        const int height = small ? equipmentLayout::Build({}, true).height : layout.height;
        if (window.width != width || window.height != height) {
            window.width = width;
            window.height = height;
            g_windowMgr.ClampWindowToClient(&window.x, &window.y, width, height);
            g_windowMgr.RegisterRemoteEquipmentSnap();
        }
    }
};

struct QtCommerceRows {
    InspectedGear inspection;
    QtProjectionMap data, inventoryWindow;
    WindowGeometry cartWindow, vendingWindow, tradeWindow, shopWindow, mailWindow, equipmentWindow, mailInboxWindow;
    ItemRows inventory, cart, equipment, draft, localOffer, remoteOffer, shop;
};

void PopulateCommerceUi(QtUiState* ui,CGameMode& gameMode,bool suppressed){
    using namespace ro::commerce;
    auto& s = state;
    if (!ui->m_commerceRows) ui->m_commerceRows = std::make_shared<QtCommerceRows>();
    auto& rows = *ui->m_commerceRows;
    auto& data = rows.data;
    // The native inventory owns the selection; both projections share it.
    s.inventoryTab=g_windowMgr.m_itemWnd?g_windowMgr.m_itemWnd->GetCurrentTab():g_windowMgr.GetInventoryTabSelection();
    int inventoryCount=0;
    for(const auto& i:g_session.GetInventoryItems()){
        // Ref moves worn equipment into separate slots. The shared model keeps
        // every row; the bag mirrors native filtering, including its ammo exception.
        if(i.m_wearLocation!=0 && i.m_itemType!=10)continue;
        ++inventoryCount;
        if(ro::item::ItemTypeBelongsToTab(i.m_itemType,s.inventoryTab))rows.inventory.append(i);
    }
    for (const auto& i : s.cartItems) rows.cart.append(i.second);
    for (const auto& i : s.viewedEquipment) rows.equipment.append(i);
    if (const auto* window = g_windowMgr.m_itemWnd) {
        rows.inventoryWindow.insert(QStringLiteral("visible"), window->m_show != 0 && !suppressed);
        rows.inventoryWindow.insert(QStringLiteral("x"), window->m_x);
        rows.inventoryWindow.insert(QStringLiteral("y"), window->m_y);
        rows.inventoryWindow.insert(QStringLiteral("width"), window->m_w);
        rows.inventoryWindow.insert(QStringLiteral("height"), window->m_h);
        rows.inventoryWindow.insert(QStringLiteral("mini"), window->IsMiniMode());
    }
    data.insert(QStringLiteral("inventory"), rows.inventoryWindow.finish());
    data.insert(QStringLiteral("inventoryItems"), rows.inventory.finish());
    data.insert(QStringLiteral("inventoryCount"), inventoryCount);
    data.insert(QStringLiteral("inventoryTab"), s.inventoryTab);
    if (const auto* item = QuantityTransferItem(); item && !suppressed) {
        data.insert(QStringLiteral("quantityTransfer"), QVariantMap{{"item", row(*item)}, {"to", str(s.quantityTransfer->to)}});
    }
    data.insert(QStringLiteral("cart"), rows.cartWindow.get(s.cart, suppressed));
    data.insert(QStringLiteral("wholeStack"), UIStorageWnd::WholeStack());
    data.insert(QStringLiteral("cartItems"), rows.cart.finish());
    data.insert(QStringLiteral("hasCart"), s.hasCart);
    data.insert(QStringLiteral("cartCount"), s.cartCount);
    data.insert(QStringLiteral("cartCapacity"), s.cartCapacity);
    data.insert(QStringLiteral("cartWeight"), s.cartWeight/10);
    data.insert(QStringLiteral("cartMaxWeight"), s.cartMaxWeight/10);
    data.insert(QStringLiteral("vending"), rows.vendingWindow.get(s.vending, suppressed));
    data.insert(QStringLiteral("draft"), rows.draft.offers(s.draft));
    data.insert(QStringLiteral("vendingSlots"), s.vendingSlots);
    data.insert(QStringLiteral("vendingActive"), s.vendingActive);
    data.insert(QStringLiteral("vendingPending"), s.vendingPending);
    data.insert(QStringLiteral("trade"), rows.tradeWindow.get(s.trade, suppressed));
    data.insert(QStringLiteral("tradeIncoming"), s.tradeIncoming);
    data.insert(QStringLiteral("tradeActive"), s.tradeActive);
    data.insert(QStringLiteral("tradeWaiting"), s.tradeWaiting);
    data.insert(QStringLiteral("localLocked"), s.localLocked);
    data.insert(QStringLiteral("remoteLocked"), s.remoteLocked);
    data.insert(QStringLiteral("lockPending"), s.lockPending);
    data.insert(QStringLiteral("commitPending"), s.commitPending);
    data.insert(QStringLiteral("addPending"), s.tradeAddPending);
    data.insert(QStringLiteral("tradeCancelRequired"), s.tradeCancellation == TradeCancellation::CancelRequired);
    data.insert(QStringLiteral("localOffer"), rows.localOffer.offers(s.localOffer));
    data.insert(QStringLiteral("remoteOffer"), rows.remoteOffer.offers(s.remoteOffer));
    data.insert(QStringLiteral("localZeny"), s.localZeny);
    data.insert(QStringLiteral("remoteZeny"), s.remoteZeny);
    data.insert(QStringLiteral("partner"), str(s.partner));
    if (s.tradePartnerLevel) {
        data.insert(QStringLiteral("tradePartnerLevel"), *s.tradePartnerLevel);
        if (g_serviceType != ServiceIndonesia) {
            // The exchange window displays the account ID with one letter per digit.
            constexpr char letters[] = "ROHUTNASEW";
            QString code = QString::number(s.partnerId);
            for (qsizetype i = 0; i < code.size(); ++i) {
                code[i] = QLatin1Char(letters[code.at(i).digitValue()]);
            }
            data.insert(QStringLiteral("tradePartnerCode"), code);
        }
    }
    data.insert(QStringLiteral("shop"), rows.shopWindow.get(s.shop, suppressed));
    data.insert(QStringLiteral("shopItems"), rows.shop.offers(s.shopItems,s.shopQuoteId));
    data.insert(QStringLiteral("mail"), rows.mailWindow.get(s.mail, suppressed));
    data.insert(QStringLiteral("mailTo"), str(s.mailTo));
    data.insert(QStringLiteral("mailRecipientRevision"), s.mailRecipientRevision);
    QVariantList friends;
    if (s.mail.visible && !suppressed) {
        for (const auto& member : g_session.GetFriendList()) {
            if (member.isValid && member.AID && !member.characterName.empty())
                friends.append(QVariantMap{{"name", str(member.characterName)}, {"online", member.state == 0}});
        }
    }
    data.insert(QStringLiteral("mailFriends"), friends);
    data.insert(QStringLiteral("mailPending"), s.mailPending);
    const auto& gear = rows.equipment.finish();
    rows.inspection.update(s, gear);
    data.insert(QStringLiteral("equipment"), rows.equipmentWindow.get(s.equipment, suppressed));
    data.insert(QStringLiteral("equipmentItems"), gear);
    data.insert(QStringLiteral("inspection"), s.equipment.visible ? rows.inspection.panel : QVariantMap{});
    data.insert(QStringLiteral("equipmentOwner"), str(s.equipmentOwner));
    data.insert(QStringLiteral("mailInbox"), rows.mailInboxWindow.get(s.mailInbox, suppressed));
    data.insert(QStringLiteral("mailAttachmentPending"), s.mailAttachment.pending.has_value());
    data.insert(QStringLiteral("mailAttachmentTimedOut"), MailStageTimedOut(GetTickCount()));
    data.insert(QStringLiteral("mailAttachmentNeedsReset"), s.mailAttachment.needsReset);
    if (const auto& attachment = s.mailAttachment.staged) {
        data.insert(QStringLiteral("mailAttachment"), QString::number(attachment->amount) + QStringLiteral(" × ")
            + str(attachment->item.GetDisplayName()));
    }
    data.insert(QStringLiteral("mailSelected"), s.inbox.selectedId);
    data.insert(QStringLiteral("mailReadPending"), s.inbox.pendingReadId != 0);
    data.insert(QStringLiteral("mailClaimPending"), s.inbox.claim.has_value());
    data.insert(QStringLiteral("mailClaimCanCheck"), MailClaimCanCheck(GetTickCount()));
    data.insert(QStringLiteral("mailRemovalPending"), s.inbox.removal.has_value());
    data.insert(QStringLiteral("mailRemovalId"), s.inbox.removal ? s.inbox.removal->id : 0);
    data.insert(QStringLiteral("mailRemovalTimedOut"), MailRemovalTimedOut(GetTickCount()));
    if (s.mailInbox.visible) {
        QVariantList messages;
        for (auto it = s.inbox.headers.rbegin(); it != s.inbox.headers.rend(); ++it) {
            const auto& [id, header] = *it;
            messages.push_back(QVariantMap{{"id", id}, {"title", str(header.title)},
                {"sender", str(header.sender)}, {"read", header.read}});
        }
        data.insert(QStringLiteral("mailMessages"), messages);
        if (const auto it = s.inbox.details.find(s.inbox.selectedId); it != s.inbox.details.end()) {
            const auto& detail = it->second;
            data.insert(QStringLiteral("mailDetail"), QVariantMap{{"title", str(detail.title)}, {"sender", str(detail.sender)},
                {"body", str(detail.body)}, {"zeny", detail.zeny}, {"amount", detail.itemAmount},
                {"item", detail.item.GetItemId() ? str(detail.item.GetDisplayName()) : QString{}}});
        }
        if (s.inbox.notification && s.inbox.notification->id
            && !s.inbox.headers.count(s.inbox.notification->id)) data.insert(QStringLiteral("mailNew"), true);
    }
    data.insert(QStringLiteral("promptKind"), (suppressed || s.promptKind=="friend")?QString():str(s.promptKind));
    data.insert(QStringLiteral("promptName"), str(s.promptName));
    data.insert(QStringLiteral("status"), str(s.status));
    QVariantMap menu;
    data.insert(QStringLiteral("promptId"), s.promptId);
    if(auto* w=g_windowMgr.m_playerContextMenuWnd;w && w->m_show && !suppressed){
        menu={{"visible",true},{"x",w->m_x},{"y",w->m_y},{"width",w->m_w},{"height",w->m_h},
            {"name",str(ro::DecodeSourceName(w->GetTargetName()))},{"target",w->GetTargetAid()}};
        const char* labels[]={"View equipment","Request trade","Invite to party","Invite to guild","Whisper","Add friend","Send mail","Block whispers"};QVariantList actions;
        const auto& entries = w->GetEntries();
        const bool kickOnly = entries.size() == 1 && entries.front().actionId == CGameMode::PlayerContext_DisconnectCharacter;
        if (!kickOnly && !w->IsRosterMenu()) {
            const auto& guild = g_session.m_localGuild;
            for (int id = 0; id < 8; ++id) {
                const bool enabled = id != CGameMode::PlayerContext_InviteJoinGuild
                    || (guild.guildId && (guild.isMaster || (guild.permissions & 1)));
                const bool allow = id == CGameMode::PlayerContext_RejectWhispering && g_session.IsExName(w->GetTargetName().c_str());
                actions.push_back(QVariantMap{{"id", allow ? int(CGameMode::PlayerContext_AllowWhispering) : id},
                    {"label", allow ? QStringLiteral("Allow whispers") : QString::fromUtf8(labels[id])}, {"enabled", enabled}});
            }
        }
        for (const auto& entry : entries) {
            if (w->IsRosterMenu() || entry.actionId == CGameMode::PlayerContext_RequestAdoption
                || entry.actionId == CGameMode::PlayerContext_RequestGuildAlliance
                || entry.actionId == CGameMode::PlayerContext_DeclareGuildOpposition
                || entry.actionId == CGameMode::PlayerContext_DisconnectCharacter
                || entry.actionId == CGameMode::PlayerContext_GivePositiveManner
                || entry.actionId == CGameMode::PlayerContext_GiveNegativeManner
                || entry.actionId == CGameMode::PlayerContext_ViewProhibitionHistory) {
                actions.push_back(QVariantMap{{"id", entry.actionId}, {"label", str(entry.label)}, {"enabled", true}});
            }
        }
        if(auto board=s.shopBoards.find(w->GetTargetAid()); !kickOnly&&!w->IsRosterMenu()&&board!=s.shopBoards.end()&&!board->second.buying){actions.prepend(QVariantMap{{"id",8},{"label","Browse shop"},{"enabled",true}});}
        QFont font(QStringLiteral("Segoe UI"));font.setPixelSize(12);
        QFontMetrics metrics(font);
        int width=180;
        for(const auto& action:actions)width=std::max(width,metrics.horizontalAdvance(action.toMap().value("label").toString())+32);
        menu["width"]=std::min(360,width);
        menu["height"]=uiMetrics::menuRowHeight*(actions.size()+1)+2*uiMetrics::menuPadding;
        menu["actions"]=actions;
    }
    QVariantList boards;
    if (!suppressed && !s.shopBoards.empty() && gameMode.m_world && gameMode.m_view) {
        const auto& view = gameMode.m_view->GetViewMatrix();
        for (const auto* actor : gameMode.m_world->m_actorList) {
            if (!actor || actor->m_gid == g_session.m_aid) continue;
            const auto board = s.shopBoards.find(actor->m_gid);
            if (board == s.shopBoards.end()) continue;
            int x, y;
            if (!worldBubble::ProjectTip(view, *actor, x, y)) continue;
            boards.push_back(QVariantMap{{"target",board->first},{"title",str(board->second.title)},
                {"buying",board->second.buying},{"x",UiScaleRawToLogicalCoordinate(x)},
                {"y",UiScaleRawToLogicalCoordinate(y)}});
        }
    }
    data.insert(QStringLiteral("shopBoards"), boards);
    data.insert(QStringLiteral("playerMenu"), menu);
    ui->setCommerceData(data.finish());
}
void BindCommerceUi(QtUiState* ui){
    QObject::connect(ui,&QtUiState::commerceActionRequested,[](const QString& action,const QVariantMap& args){
        using namespace ro::commerce;
        if (action == "toggleWholeStack") {
            if (state.cart.visible) UIStorageWnd::ToggleWholeStack();
            return;
        }
        if(action=="describeCardSlot"){
            const int x=args.value("x").toInt(),y=args.value("y").toInt();
            g_windowMgr.OnRBtnDown(x,y);g_windowMgr.OnRBtnUp(x,y);return;
        }
        if(action=="hoverCardSlot"){
            g_windowMgr.OnMouseMove(args.value("x").toInt(),args.value("y").toInt());return;
        }
        if(action=="clearCardSlotHover"){
            if(g_windowMgr.m_itemInfoWnd)g_windowMgr.m_itemInfoWnd->OnMouseHover(-1,-1);
            if(g_windowMgr.m_cardInfoWnd)g_windowMgr.m_cardInfoWnd->OnMouseHover(-1,-1);
            return;
        }
        if(action=="closeItemDetail"){
            auto* window=args.value("card").toBool()?g_windowMgr.m_cardInfoWnd:g_windowMgr.m_itemInfoWnd;
            if(window)g_windowMgr.DeleteWindow(window);
            return;
        }
        if(action=="browseShop"){const auto target=args.value("target").toUInt();auto it=state.shopBoards.find(target);if(it!=state.shopBoards.end())PlayerAction(8,target,it->second.title);return;}
        if(action=="contextClose"){g_windowMgr.ClosePlayerContextMenu();return;}
        if(action=="context"){
            auto* menu=g_windowMgr.m_playerContextMenuWnd;if(!menu||!menu->m_show)return;
            if (menu->IsRosterMenu()) {
                menu->SubmitRosterAction(args.value("id", -1).toInt());
                return;
            }
            const auto id=menu->GetTargetAid();const auto name=menu->GetTargetName();const int command=args.value("id").toInt();menu->HideMenu();
            if(command==CGameMode::PlayerContext_AskJoinParty)g_modeMgr.SendMsg(CGameMode::GameMsg_RequestPartyInvite,id,0,0);
            else if(command==CGameMode::PlayerContext_RequestAdoption
                    || command==CGameMode::PlayerContext_RequestGuildAlliance
                    || command==CGameMode::PlayerContext_DeclareGuildOpposition
                    || command==CGameMode::PlayerContext_DisconnectCharacter
                    || command==CGameMode::PlayerContext_GivePositiveManner
                    || command==CGameMode::PlayerContext_GiveNegativeManner
                    || command==CGameMode::PlayerContext_ViewProhibitionHistory)
                g_modeMgr.SendMsg(CGameMode::GameMsg_RequestPlayerContextAction,id,command,0);
            else if(!PlayerAction(command,id,name)&&state.status.empty())g_windowMgr.PushChatEvent("That player action is unavailable right now.",0x00FF8080u,6);return;
        }
        Command c;c.action=action.toStdString();c.from=args.value("from").toString().toStdString();c.to=args.value("to").toString().toStdString();c.index=args.value("index").toUInt();c.amount=args.value("amount").toUInt();c.price=args.value("price").toUInt();c.text=args.value("text").toString().toUtf8().toStdString();c.subject=args.value("subject").toString().toUtf8().toStdString();c.body=args.value("body").toString().toUtf8().toStdString();c.x=args.value("x").toInt();c.y=args.value("y").toInt();c.tab=args.value("tab").toInt();
        if(action=="externalDrop"){
            const auto* item=g_session.GetInventoryItemByIndex(c.index);auto* mode=g_modeMgr.GetCurrentGameMode();
            if(!item||!mode||state.tradeActive||state.vendingActive
                || (args.contains("id") && item->GetItemId()!=args.value("id").toUInt()))return;
            mode->m_dragType=static_cast<int>(DragType::ShortcutItem);mode->m_dragInfo={};mode->m_dragInfo.type=static_cast<int>(DragType::ShortcutItem);mode->m_dragInfo.source=static_cast<int>(DragSource::InventoryWindow);
            mode->m_dragInfo.itemId=item->GetItemId();mode->m_dragInfo.itemIndex=item->m_itemIndex;mode->m_dragInfo.itemCount=item->m_num;mode->m_dragInfo.itemEquipLocation=item->m_location;
            g_windowMgr.OnLBtnUp(UiScaleRawToLogicalCoordinate(c.x),UiScaleRawToLogicalCoordinate(c.y));return;
        }
        if(action=="describe"){DescribeCommerceItem(args);return;}
        if (action == "transfer" || action == "stageMailItem" || action == "quantityStart") c.itemId = args.value("id").toUInt();
        if (action == "buy") c.shopQuoteId = args.value("shopQuoteId").toUInt();
        if (action == "prompt") c.target = args.value("id").toUInt();
        if (action == "readMail" || action == "claimMail" || action == "deleteMail" || action == "returnMail")
            c.target = args.value("id").toUInt();
        if(!Action(c) && state.status.empty())state.status="Action unavailable. Check the quantity and current transaction state.";
    });
}
