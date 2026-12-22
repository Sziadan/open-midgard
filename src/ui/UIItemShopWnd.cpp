#include "UIItemShopWnd.h"

#include "UINpcInputWnd.h"
#include "core/SettingsIni.h"
#include "UIShopCommon.h"
#include "UIWindowMgr.h"
#include "gamemode/GameMode.h"
#include "gamemode/Mode.h"
#include "main/WinMain.h"
#include "qtui/QtUiRuntime.h"
#include "session/Session.h"

#include <windows.h>

#include <algorithm>
#include <cstdio>
#include <string>

namespace {

using shopui::kWindowWidth;
using shopui::kWindowHeight;
using shopui::kListTop;
using shopui::kListSideMargin;
using shopui::kRowHeight;
constexpr int kListBottomMargin = shopui::kCatalogFooter;
constexpr char kWholeStackKey[] = "ShopWholeStack";
constexpr int kShopDragThresholdSq = 16;
constexpr int kShopUnlimitedStack = 30000;

std::string FormatPrice(unsigned long long value)
{
    char buffer[32];
    std::snprintf(buffer, sizeof(buffer), "%llu", value);
    return std::string(buffer);
}

bool ShopItemUsesCountPrompt(int itemType, int count)
{
    if (count <= 1) {
        return false;
    }

    return NpcShopItemIsStackable(itemType);
}

int DealQuantityForSourceRow(size_t sourceRowIndex)
{
    if (sourceRowIndex >= g_session.m_shopRows.size()) {
        return 0;
    }

    const NPC_SHOP_ROW& row = g_session.m_shopRows[sourceRowIndex];
    for (const NPC_SHOP_DEAL_ROW& dealRow : g_session.m_shopDealRows) {
        if (dealRow.sourceItemIndex == row.sourceItemIndex
            && dealRow.itemInfo.GetItemId() == row.itemInfo.GetItemId()) {
            return dealRow.quantity;
        }
    }
    return 0;
}

int TransferLimitForSourceRow(size_t sourceRowIndex, bool removeFromCart)
{
    if (sourceRowIndex >= g_session.m_shopRows.size()) {
        return 0;
    }

    const NPC_SHOP_ROW& row = g_session.m_shopRows[sourceRowIndex];
    const int alreadyInCart = DealQuantityForSourceRow(sourceRowIndex);
    if (removeFromCart) {
        return (std::max)(0, alreadyInCart);
    }

    int stock = row.availableCount;
    if (g_session.m_shopMode == NpcShopMode::Sell && stock <= 0) return 0;
    if (stock <= 0) {
        if (!ShopItemUsesCountPrompt(row.itemInfo.m_itemType, 2)) {
            stock = 1;
        } else if (row.itemInfo.m_itemType == 0 || row.itemInfo.m_itemType == 10) {
            stock = 1000;
        } else {
            stock = 100;
        }
    } else {
        stock = (std::min)(stock, kShopUnlimitedStack);
    }

    return (std::max)(0, stock - alreadyInCart);
}

} // namespace

void BeginNpcShopItemDrag(int dragSource, int sourceRow, unsigned int itemId, int itemType, int count)
{
    CGameMode* gameMode = g_modeMgr.GetCurrentGameMode();
    if (!gameMode || sourceRow < 0 || count <= 0) {
        return;
    }

    gameMode->m_dragType = static_cast<int>(DragType::ShopItem);
    gameMode->m_dragInfo = DRAG_INFO{};
    gameMode->m_dragInfo.type = static_cast<int>(DragType::ShopItem);
    gameMode->m_dragInfo.source = dragSource;
    gameMode->m_dragInfo.itemId = itemId;
    gameMode->m_dragInfo.itemIndex = static_cast<unsigned int>(sourceRow);
    gameMode->m_dragInfo.itemCount = count;
    gameMode->m_dragInfo.itemEquipLocation = itemType;
}

int FindNpcShopSourceRow(unsigned int sourceItemIndex, unsigned int itemId)
{
    for (size_t index = 0; index < g_session.m_shopRows.size(); ++index) {
        const NPC_SHOP_ROW& row = g_session.m_shopRows[index];
        if (row.sourceItemIndex == sourceItemIndex && row.itemInfo.GetItemId() == itemId) {
            return static_cast<int>(index);
        }
    }
    return -1;
}

void RequestNpcShopQuantityTransfer(int sourceRow, bool removeFromCart)
{
    if (sourceRow < 0 || sourceRow >= static_cast<int>(g_session.m_shopRows.size())) {
        return;
    }

    const NPC_SHOP_ROW& row = g_session.m_shopRows[static_cast<size_t>(sourceRow)];
    const int limit = TransferLimitForSourceRow(static_cast<size_t>(sourceRow), removeFromCart);
    if (limit <= 0) {
        return;
    }

    // Only owned stacks can be moved wholesale. Buy limits can be synthetic.
    const bool wholeStack = g_session.m_shopMode == NpcShopMode::Sell
        && (g_windowMgr.m_isDragAll || (GetKeyState(VK_SHIFT) & 0x8000) != 0);
    if (wholeStack || !ShopItemUsesCountPrompt(row.itemInfo.m_itemType, limit)) {
        g_session.AdjustNpcShopDealBySourceRow(static_cast<size_t>(sourceRow), removeFromCart ? -limit : limit);
        return;
    }

    auto* inputWnd = static_cast<UINpcInputWnd*>(g_windowMgr.MakeWindow(UIWindowMgr::WID_NPCINPUTWND));
    if (!inputWnd) {
        return;
    }

    const std::string itemName = shopui::GetItemDisplayName(row.itemInfo);
    const unsigned int packed = (static_cast<unsigned int>(sourceRow) & 0xFFFFu)
        | (removeFromCart ? 0x10000u : 0u);
    inputWnd->OpenGameNumberPrompt(
        itemName.empty() ? "How many?" : itemName.c_str(),
        CGameMode::GameMsg_RequestShopAdjustDeal,
        static_cast<msgparam_t>(packed),
        g_session.m_shopMode == NpcShopMode::Sell ? static_cast<u32>(limit) : 1u,
        static_cast<u32>(limit),
        "amount");
}

UIItemShopWnd::UIItemShopWnd()
    : m_viewOffset(0),
      m_hoverRow(-1),
      m_dragArmed(false),
      m_dragStartX(0),
      m_dragStartY(0),
      m_dragRow(-1),
      m_lastDrawStateToken(0ull),
      m_hasDrawStateToken(false)
{
    Create(kWindowWidth, kWindowHeight);
    Move(84, 98);
}

UIItemShopWnd::~UIItemShopWnd()
{
    m_iconCache.clear();
}

void UIItemShopWnd::SetShow(int show)
{
    const bool opening = show != 0 && m_show == 0;
    UIWindow::SetShow(show);
    if (opening) m_viewOffset = 0;
    if (show && g_session.m_shopMode == NpcShopMode::Sell) {
        int saved = 0;
        if (TryLoadSettingsIniInt("UIWindows", kWholeStackKey, &saved))
            g_windowMgr.m_isDragAll = saved != 0;
    }
    m_stackPressed = false;
    if (show == 0) {
        m_dragArmed = false;
        m_hoverRow = -1;
        return;
    }

    int savedX = m_x;
    int savedY = m_y;
    if (LoadUiWindowPlacement("ItemShopWnd", &savedX, &savedY)) {
        g_windowMgr.ClampWindowToClient(&savedX, &savedY, m_w, m_h);
        Move(savedX, savedY);
    }
}

bool UIItemShopWnd::IsUpdateNeed()
{
    if (m_show == 0) {
        return false;
    }
    if (m_isDirty != 0 || !m_hasDrawStateToken) {
        return true;
    }
    return BuildDisplayStateToken() != m_lastDrawStateToken;
}

void UIItemShopWnd::StoreInfo()
{
    SaveUiWindowPlacement("ItemShopWnd", m_x, m_y);
}

int UIItemShopWnd::GetVisibleRowCount() const
{
    return (std::max)(1, ((m_h - kListTop - kListBottomMargin) / kRowHeight) - 1);
}

// Keep the server quote intact. Cart entries, drag payloads and amount
// prompts all refer to the original source index, even as visible rows shift.
std::vector<UIItemShopWnd::CatalogRow> UIItemShopWnd::CatalogRows() const
{
    const bool selling = g_session.m_shopMode == NpcShopMode::Sell;
    const auto key = [](const auto& row) {
        return (static_cast<unsigned long long>(row.sourceItemIndex) << 32) | row.itemInfo.GetItemId();
    };
    std::unordered_map<unsigned long long, int> reserved;
    if (selling) {
        for (const auto& deal : g_session.m_shopDealRows)
            reserved[key(deal)] = deal.quantity;
    }

    std::vector<CatalogRow> rows;
    rows.reserve(g_session.m_shopRows.size());
    for (size_t i = 0; i < g_session.m_shopRows.size(); ++i) {
        const auto& row = g_session.m_shopRows[i];
        int left = row.availableCount;
        if (selling) {
            const auto it = reserved.find(key(row));
            if (it != reserved.end()) left -= it->second;
            if (left <= 0) continue;
        }
        rows.push_back({static_cast<int>(i), left});
    }
    return rows;
}

int UIItemShopWnd::ClampOffset(int offset, int count) const
{
    return (std::max)(0, (std::min)(offset, count - GetVisibleRowCount()));
}

std::vector<UIItemShopWnd::CatalogRow> UIItemShopWnd::GetVisibleCatalogRows() const
{
    // Large buy catalogs never need filtering. Only visit the visible page.
    if (g_session.m_shopMode != NpcShopMode::Sell) {
        const int count = static_cast<int>(g_session.m_shopRows.size());
        const int start = ClampOffset(m_viewOffset, count);
        const int end = (std::min)(count, start + GetVisibleRowCount());
        std::vector<CatalogRow> page;
        page.reserve(end - start);
        for (int i = start; i < end; ++i) page.push_back({i, g_session.m_shopRows[i].availableCount});
        return page;
    }
    auto rows = CatalogRows();
    const int start = ClampOffset(m_viewOffset, static_cast<int>(rows.size()));
    rows.erase(rows.begin(), rows.begin() + start);
    if (static_cast<int>(rows.size()) > GetVisibleRowCount()) rows.resize(GetVisibleRowCount());
    return rows;
}

RECT UIItemShopWnd::WholeStackRect() const
{
    return shopui::MakeRect(m_x + 10, m_y + m_h - kListBottomMargin + 2, 112, 24);
}

bool UIItemShopWnd::HitWholeStack(int x, int y) const
{
    const RECT rect = WholeStackRect();
    return g_session.m_shopMode == NpcShopMode::Sell && x >= rect.left && x < rect.right
        && y >= rect.top && y < rect.bottom;
}

RECT UIItemShopWnd::GetListRect() const
{
    return shopui::MakeRect(m_x + kListSideMargin, m_y + kListTop, m_w - kListSideMargin * 2, m_h - kListTop - kListBottomMargin);
}

int UIItemShopWnd::HitTestSourceRow(int x, int y) const
{
    const RECT listRect = GetListRect();
    if (x <= listRect.left || x >= listRect.right - 1 || y <= listRect.top || y >= listRect.bottom - 1)
        return -1;
    // Row zero is the header. Match the one-pixel inset and visible data rows
    // used by both native paint and the passive Qt projection.
    const int localRow = (y - listRect.top - 1) / kRowHeight - 1;
    if (localRow < 0 || localRow >= GetVisibleRowCount()) return -1;
    const auto rows = GetVisibleCatalogRows();
    return localRow < static_cast<int>(rows.size()) ? rows[localRow].sourceIndex : -1;
}

const shopui::BitmapPixels* UIItemShopWnd::GetItemIcon(const ITEM_INFO& item)
{
    const unsigned int itemId = item.GetItemId();
    const auto found = m_iconCache.find(itemId);
    if (found != m_iconCache.end()) {
        return found->second.IsValid() ? &found->second : nullptr;
    }

    shopui::BitmapPixels bitmap;
    shopui::TryLoadItemIconPixels(item, &bitmap);

    auto inserted = m_iconCache.emplace(itemId, std::move(bitmap));
    return inserted.first->second.IsValid() ? &inserted.first->second : nullptr;
}

void UIItemShopWnd::OnDraw()
{
    if (IsQtUiRuntimeEnabled()) {
        m_lastDrawStateToken = BuildDisplayStateToken();
        m_hasDrawStateToken = true;
        return;
    }

    HDC hdc = AcquireDrawTarget();
    if (!hdc || m_show == 0) {
        return;
    }

    const char* title = g_session.m_shopMode == NpcShopMode::Sell ? "Sellable Items" : "Shop Items";
    const RECT bounds = shopui::MakeRect(m_x, m_y, m_w, m_h);
    const RECT listRect = GetListRect();
    shopui::DrawFrameWindow(hdc, bounds, title);
    shopui::FillRectColor(hdc, listRect, RGB(248, 248, 248));
    shopui::FrameRectColor(hdc, listRect, RGB(120, 120, 120));

    const RECT headerRect = shopui::MakeRect(listRect.left + 1, listRect.top + 1, listRect.right - listRect.left - 2, kRowHeight - 1);
    shopui::FillRectColor(hdc, headerRect, RGB(222, 229, 237));
    shopui::DrawWindowTextRect(hdc, shopui::MakeRect(headerRect.left + 26, headerRect.top + 1, 170, headerRect.bottom - headerRect.top - 2), "Item", RGB(30, 30, 30), DT_LEFT | DT_VCENTER | DT_SINGLELINE);
    if (g_session.m_shopMode == NpcShopMode::Sell) {
        shopui::DrawWindowTextRect(hdc, shopui::MakeRect(headerRect.left + 190, headerRect.top + 1, 38, headerRect.bottom - headerRect.top - 2), "Qty", RGB(30, 30, 30), DT_CENTER | DT_VCENTER | DT_SINGLELINE);
    }
    shopui::DrawWindowTextRect(hdc, shopui::MakeRect(headerRect.right - 78, headerRect.top + 1, 70, headerRect.bottom - headerRect.top - 2), "Price", RGB(30, 30, 30), DT_RIGHT | DT_VCENTER | DT_SINGLELINE);

    if (g_session.m_shopMode == NpcShopMode::Sell) {
        shopui::DrawWindowTextRect(hdc, WholeStackRect(), g_windowMgr.m_isDragAll ? "[x] Whole stack" : "[ ] Whole stack",
            RGB(28, 60, 98), DT_LEFT | DT_VCENTER | DT_SINGLELINE);
    }
    const auto rows = GetVisibleCatalogRows();
    for (int local = 0; local < static_cast<int>(rows.size()); ++local) {
        const int rowIndex = rows[local].sourceIndex;
        const NPC_SHOP_ROW& row = g_session.m_shopRows[static_cast<size_t>(rowIndex)];
        RECT rowRect = shopui::MakeRect(listRect.left + 1,
            listRect.top + 1 + (local + 1) * kRowHeight,
            listRect.right - listRect.left - 2,
            kRowHeight);
        const bool selected = g_session.m_shopSelectedSourceRow == rowIndex;
        const bool hot = m_hoverRow == rowIndex;
        if (selected) {
            shopui::FillRectColor(hdc, rowRect, RGB(188, 204, 226));
        } else if (hot) {
            shopui::FillRectColor(hdc, rowRect, RGB(226, 234, 244));
        }

        RECT iconRect = shopui::MakeRect(rowRect.left + 5, rowRect.top + 2, 24, 24);
        if (const shopui::BitmapPixels* icon = GetItemIcon(row.itemInfo)) {
            shopui::DrawBitmapPixelsTransparent(hdc, *icon, iconRect);
        }

        const std::string itemName = shopui::GetItemDisplayName(row.itemInfo);
        shopui::DrawWindowTextRect(hdc,
            shopui::MakeRect(rowRect.left + 34, rowRect.top + 1, 150, rowRect.bottom - rowRect.top - 2),
            itemName,
            RGB(26, 26, 26),
            DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS);

        if (g_session.m_shopMode == NpcShopMode::Sell) {
            shopui::DrawWindowTextRect(hdc,
                shopui::MakeRect(rowRect.left + 188, rowRect.top + 1, 38, rowRect.bottom - rowRect.top - 2),
                FormatPrice(rows[local].quantity),
                RGB(48, 48, 48),
                DT_CENTER | DT_VCENTER | DT_SINGLELINE);
        }

        shopui::DrawWindowTextRect(hdc,
            shopui::MakeRect(rowRect.right - 80, rowRect.top + 1, 74, rowRect.bottom - rowRect.top - 2),
            FormatPrice(g_session.GetNpcShopUnitPrice(row)),
            RGB(28, 60, 98),
            DT_RIGHT | DT_VCENTER | DT_SINGLELINE);
    }

    m_lastDrawStateToken = BuildDisplayStateToken();
    m_hasDrawStateToken = true;
    ReleaseDrawTarget(hdc);
}

void UIItemShopWnd::ArmRowDrag(int rowIndex, int x, int y)
{
    m_dragArmed = true;
    m_dragStartX = x;
    m_dragStartY = y;
    m_dragRow = rowIndex;
}

void UIItemShopWnd::UpdateRowDrag(int x, int y)
{
    if (!m_dragArmed || m_dragRow < 0 || m_dragRow >= static_cast<int>(g_session.m_shopRows.size())) {
        return;
    }

    const int dx = x - m_dragStartX;
    const int dy = y - m_dragStartY;
    if ((dx * dx) + (dy * dy) < kShopDragThresholdSq) {
        return;
    }

    const NPC_SHOP_ROW& row = g_session.m_shopRows[static_cast<size_t>(m_dragRow)];
    const int limit = TransferLimitForSourceRow(static_cast<size_t>(m_dragRow), false);
    BeginNpcShopItemDrag(static_cast<int>(DragSource::ShopList),
        m_dragRow,
        row.itemInfo.GetItemId(),
        row.itemInfo.m_itemType,
        limit > 0 ? limit : 1);
    m_dragArmed = false;
}

void UIItemShopWnd::OnRBtnDown(int x, int y)
{
    if (m_show == 0) return;
    const int rowIndex = HitTestSourceRow(x, y);
    if (rowIndex < 0) return;
    // NPC rows are their own snapshots. Buy catalogs have no inventory index;
    // selected deal rows must not be re-resolved through the catalog or bag.
    const ITEM_INFO& item = g_session.m_shopRows[static_cast<size_t>(rowIndex)].itemInfo;
    if (item.GetItemId())
        g_windowMgr.ShowItemInfoWindow(item, x + 12, y + 12, ItemInfoSource::Snapshot);
}

void UIItemShopWnd::OnLBtnDown(int x, int y)
{
    m_stackPressed = HitWholeStack(x, y);
    if (m_stackPressed) {
        m_dragArmed = false;
        return;
    }
    const int rowIndex = HitTestSourceRow(x, y);
    if (rowIndex >= 0) {
        g_session.m_shopSelectedSourceRow = rowIndex;
        ArmRowDrag(rowIndex, x, y);
        return;
    }
    m_dragArmed = false;
    UIFrameWnd::OnLBtnDown(x, y);
}

void UIItemShopWnd::OnLBtnDblClk(int x, int y)
{
    m_dragArmed = false;
    // The first click may have moved the next sellable item under the cursor.
    if (g_session.m_shopMode == NpcShopMode::Sell) return;
    const int rowIndex = HitTestSourceRow(x, y);
    if (rowIndex >= 0) {
        RequestNpcShopQuantityTransfer(rowIndex, false);
    }
}

void UIItemShopWnd::OnLBtnUp(int x, int y)
{
    if (m_stackPressed) {
        m_stackPressed = false;
        if (HitWholeStack(x, y)) {
            g_windowMgr.m_isDragAll = !g_windowMgr.m_isDragAll;
            SaveSettingsIniInt("UIWindows", kWholeStackKey, g_windowMgr.m_isDragAll);
        }
        return;
    }
    const bool clicked = m_dragArmed && HitTestSourceRow(x, y) == m_dragRow;
    m_dragArmed = false;
    UIFrameWnd::OnLBtnUp(x, y);
    if (clicked) RequestNpcShopQuantityTransfer(m_dragRow, false);
}

void UIItemShopWnd::OnMouseMove(int x, int y)
{
    UpdateRowDrag(x, y);
    m_hoverRow = HitTestSourceRow(x, y);
    UIFrameWnd::OnMouseMove(x, y);
}

void UIItemShopWnd::DragAndDrop(int x, int y, const DRAG_INFO* const info)
{
    (void)x;
    (void)y;
    if (!info || info->type != static_cast<int>(DragType::ShopItem)) {
        return;
    }

    const bool fromPurchase = g_session.m_shopMode == NpcShopMode::Buy
        && info->source == static_cast<int>(DragSource::PurchaseCart);
    const bool fromSell = g_session.m_shopMode == NpcShopMode::Sell
        && info->source == static_cast<int>(DragSource::SellCart);
    if (!fromPurchase && !fromSell) {
        return;
    }

    RequestNpcShopQuantityTransfer(static_cast<int>(info->itemIndex), true);
}

void UIItemShopWnd::OnWheel(int delta)
{
    const int step = delta > 0 ? -1 : 1;
    const int count = static_cast<int>(CatalogRows().size());
    m_viewOffset = ClampOffset(ClampOffset(m_viewOffset, count) + step, count);
}

void UIItemShopWnd::HandleKeyDown(int virtualKey)
{
    const auto rows = CatalogRows();
    if (rows.empty()) return;
    const auto selected = std::lower_bound(rows.begin(), rows.end(), g_session.m_shopSelectedSourceRow,
        [](const CatalogRow& row, int index) { return row.sourceIndex < index; });
    const int count = static_cast<int>(rows.size());
    int pos = static_cast<int>(selected - rows.begin());
    if (virtualKey == VK_UP) {
        pos = (std::max)(0, pos - 1);
    } else if (virtualKey == VK_DOWN) {
        if (selected != rows.end() && selected->sourceIndex == g_session.m_shopSelectedSourceRow) ++pos;
        pos = (std::min)(count - 1, pos);
    } else if (virtualKey == VK_RETURN) {
        if (selected != rows.end() && selected->sourceIndex == g_session.m_shopSelectedSourceRow)
            RequestNpcShopQuantityTransfer(selected->sourceIndex, false);
        return;
    } else {
        return;
    }

    g_session.m_shopSelectedSourceRow = rows[pos].sourceIndex;
    m_viewOffset = ClampOffset(m_viewOffset, count);
    if (pos < m_viewOffset) m_viewOffset = pos;
    if (pos >= m_viewOffset + GetVisibleRowCount()) m_viewOffset = pos - GetVisibleRowCount() + 1;
}

int UIItemShopWnd::GetViewOffset() const
{
    return ClampOffset(m_viewOffset, static_cast<int>(CatalogRows().size()));
}

int UIItemShopWnd::GetHoverRow() const
{
    return m_hoverRow;
}

int UIItemShopWnd::GetVisibleRowCountForQt() const
{
    return GetVisibleRowCount();
}

unsigned long long UIItemShopWnd::BuildDisplayStateToken() const
{
    unsigned long long hash = 1469598103934665603ull;
    shopui::HashTokenValue(&hash, static_cast<unsigned long long>(m_show));
    shopui::HashTokenValue(&hash, static_cast<unsigned long long>(m_x));
    shopui::HashTokenValue(&hash, static_cast<unsigned long long>(m_y));
    shopui::HashTokenValue(&hash, static_cast<unsigned long long>(m_w));
    shopui::HashTokenValue(&hash, static_cast<unsigned long long>(m_h));
    shopui::HashTokenValue(&hash, static_cast<unsigned long long>(m_viewOffset));
    shopui::HashTokenValue(&hash, static_cast<unsigned long long>(static_cast<unsigned int>(m_hoverRow + 1)));
    shopui::HashTokenValue(&hash, static_cast<unsigned long long>(static_cast<int>(g_session.m_shopMode)));
    shopui::HashTokenValue(&hash, static_cast<unsigned long long>(g_session.m_shopSelectedSourceRow + 1));
    shopui::HashTokenValue(&hash, static_cast<unsigned long long>(g_session.m_shopRows.size()));
    for (const NPC_SHOP_ROW& row : g_session.m_shopRows) {
        shopui::HashTokenValue(&hash, static_cast<unsigned long long>(row.itemInfo.GetItemId()));
        shopui::HashTokenValue(&hash, static_cast<unsigned long long>(row.itemInfo.m_itemType));
        shopui::HashTokenValue(&hash, static_cast<unsigned long long>(row.sourceItemIndex));
        shopui::HashTokenValue(&hash, static_cast<unsigned long long>(row.price));
        shopui::HashTokenValue(&hash, static_cast<unsigned long long>(row.secondaryPrice));
        shopui::HashTokenValue(&hash, static_cast<unsigned long long>(row.availableCount));
    }
    if (g_session.m_shopMode == NpcShopMode::Sell) {
        shopui::HashTokenValue(&hash, g_windowMgr.m_isDragAll);
        for (const auto& deal : g_session.m_shopDealRows) {
            shopui::HashTokenValue(&hash, deal.sourceItemIndex);
            shopui::HashTokenValue(&hash, deal.quantity);
        }
    }
    return hash;
}
