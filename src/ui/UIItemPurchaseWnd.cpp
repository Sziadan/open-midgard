#include "UIItemPurchaseWnd.h"

#include "UIShopCommon.h"
#include "UIItemShopWnd.h"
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

constexpr int kWindowWidth = 240;
constexpr int kWindowHeight = 274;
constexpr int kListTop = 22;
constexpr int kListBottomMargin = 58;
constexpr int kListSideMargin = 8;
constexpr int kRowHeight = 18;
constexpr int kButtonWidth = 68;
constexpr int kButtonHeight = 20;

std::string FormatNumber(unsigned long long value)
{
    char buffer[32];
    std::snprintf(buffer, sizeof(buffer), "%llu", value);
    return std::string(buffer);
}

void DrawButton(HDC hdc, const RECT& rect, const char* label, bool hot, bool pressed)
{
    COLORREF fill = RGB(220, 220, 220);
    if (pressed) {
        fill = RGB(170, 185, 205);
    } else if (hot) {
        fill = RGB(196, 210, 228);
    }

    shopui::FillRectColor(hdc, rect, fill);
    shopui::FrameRectColor(hdc, rect, RGB(88, 88, 88));
    shopui::DrawWindowTextRect(hdc, rect, label ? label : "", RGB(24, 24, 24), DT_CENTER | DT_VCENTER | DT_SINGLELINE);
}

} // namespace

UIItemPurchaseWnd::UIItemPurchaseWnd()
    : m_viewOffset(0),
      m_hoverRow(-1),
      m_dragArmed(false),
      m_dragStartX(0),
      m_dragStartY(0),
      m_dragRow(-1),
      m_hoverButton(ButtonNone),
      m_pressedButton(ButtonNone),
      m_lastDrawStateToken(0ull),
      m_hasDrawStateToken(false)
{
    Create(kWindowWidth, kWindowHeight);
    Move(412, 98);
}

UIItemPurchaseWnd::~UIItemPurchaseWnd() = default;

void UIItemPurchaseWnd::SetShow(int show)
{
    const bool opening = show != 0 && m_show == 0;
    UIWindow::SetShow(show);
    if (opening) m_viewOffset = 0;
    if (show == 0) {
        g_windowMgr.RemoveFrameSnapPeer(this);
        m_dragArmed = false;
        m_hoverRow = -1;
        m_hoverButton = ButtonNone;
        m_pressedButton = ButtonNone;
        return;
    }

    int savedX = m_x;
    int savedY = m_y;
    if (LoadUiWindowPlacement("ItemPurchaseWnd", &savedX, &savedY)) {
        g_windowMgr.ClampWindowToClient(&savedX, &savedY, m_w, m_h);
        Move(savedX, savedY);
    }
    g_windowMgr.PublishFrameSnapPeer(this);
}

bool UIItemPurchaseWnd::IsUpdateNeed()
{
    if (m_show == 0) {
        return false;
    }
    if (m_isDirty != 0 || !m_hasDrawStateToken) {
        return true;
    }
    return BuildDisplayStateToken() != m_lastDrawStateToken;
}

void UIItemPurchaseWnd::StoreInfo()
{
    SaveUiWindowPlacement("ItemPurchaseWnd", m_x, m_y);
}

RECT UIItemPurchaseWnd::GetListRect() const
{
    return shopui::MakeRect(m_x + kListSideMargin, m_y + kListTop, m_w - kListSideMargin * 2,
        m_h - kListTop - GetFooterLayout().listBottomMargin);
}

int UIItemPurchaseWnd::GetVisibleRowCount() const
{
    return (std::max)(1, ((m_h - kListTop - GetFooterLayout().listBottomMargin) / kRowHeight) - 1);
}

UIItemPurchaseWnd::FooterLayout UIItemPurchaseWnd::GetFooterLayout() const
{
    if (g_session.m_shopUsesCash) return {94, m_h - 92, m_h - 74};
    return {kListBottomMargin, m_h - 75, 0};
}

int UIItemPurchaseWnd::GetMaxViewOffset() const
{
    const int visibleRows = GetVisibleRowCount();
    if (static_cast<int>(g_session.m_shopDealRows.size()) <= visibleRows) {
        return 0;
    }
    return static_cast<int>(g_session.m_shopDealRows.size()) - visibleRows;
}

int UIItemPurchaseWnd::HitTestDealRow(int x, int y) const
{
    const RECT listRect = GetListRect();
    if (x <= listRect.left || x >= listRect.right - 1 || y <= listRect.top || y >= listRect.bottom - 1)
        return -1;
    // Row zero is the header. Match the one-pixel inset and visible data rows
    // used by both native paint and the passive Qt projection.
    const int localRow = (y - listRect.top - 1) / kRowHeight - 1;
    if (localRow < 0 || localRow >= GetVisibleRowCount()) return -1;
    const int rowIndex = GetViewOffset() + localRow;
    if (rowIndex < 0 || rowIndex >= static_cast<int>(g_session.m_shopDealRows.size())) return -1;
    return rowIndex;
}

RECT UIItemPurchaseWnd::GetButtonRect(ButtonId buttonId) const
{
    switch (buttonId) {
    case ButtonAdd:
        return shopui::MakeRect(m_x + 10, m_y + m_h - 52, kButtonWidth, kButtonHeight);
    case ButtonRemove:
        return shopui::MakeRect(m_x + 84, m_y + m_h - 52, kButtonWidth, kButtonHeight);
    case ButtonConfirm:
        return shopui::MakeRect(m_x + 10, m_y + m_h - 28, 104, kButtonHeight);
    case ButtonCancel:
        return shopui::MakeRect(m_x + 124, m_y + m_h - 28, 104, kButtonHeight);
    default:
        return shopui::MakeRect(0, 0, 0, 0);
    }
}

UIItemPurchaseWnd::ButtonId UIItemPurchaseWnd::HitTestButton(int x, int y) const
{
    for (int id = ButtonAdd; id <= ButtonCancel; ++id) {
        const RECT rect = GetButtonRect(static_cast<ButtonId>(id));
        if (x >= rect.left && x < rect.right && y >= rect.top && y < rect.bottom) {
            return static_cast<ButtonId>(id);
        }
    }
    return ButtonNone;
}

void UIItemPurchaseWnd::ActivateButton(ButtonId buttonId)
{
    switch (buttonId) {
    case ButtonAdd:
        if (g_session.m_shopSelectedSourceRow >= 0) {
            g_session.AdjustNpcShopDealBySourceRow(static_cast<size_t>(g_session.m_shopSelectedSourceRow), 1);
        }
        break;
    case ButtonRemove:
        if (g_session.m_shopSelectedDealRow >= 0) {
            g_session.AdjustNpcShopDealByDealRow(static_cast<size_t>(g_session.m_shopSelectedDealRow), -1);
        } else if (g_session.m_shopSelectedSourceRow >= 0) {
            g_session.AdjustNpcShopDealBySourceRow(static_cast<size_t>(g_session.m_shopSelectedSourceRow), -1);
        }
        break;
    case ButtonConfirm:
        g_modeMgr.SendMsg(CGameMode::GameMsg_RequestShopBuyList, 0, 0, 0);
        break;
    case ButtonCancel:
        g_modeMgr.SendMsg(CGameMode::GameMsg_RequestShopCancel, 0, 0, 0);
        return;
    default:
        break;
    }
}

void UIItemPurchaseWnd::OnDraw()
{
    if (IsQtUiRuntimeEnabled()) {
        m_lastDrawStateToken = BuildDisplayStateToken();
        m_hasDrawStateToken = true;
        return;
    }

    HDC hdc = AcquireDrawTarget();
    if (!hdc) return;
    DrawNativeToHdc(hdc);
    ReleaseDrawTarget(hdc);
}

void UIItemPurchaseWnd::DrawNativeToHdc(HDC hdc)
{
    if (!hdc || m_show == 0) return;

    const RECT bounds = shopui::MakeRect(m_x, m_y, m_w, m_h);
    const RECT listRect = GetListRect();
    shopui::DrawFrameWindow(hdc, bounds, "Purchase");
    shopui::FillRectColor(hdc, listRect, RGB(248, 248, 248));
    shopui::FrameRectColor(hdc, listRect, RGB(120, 120, 120));

    const RECT headerRect = shopui::MakeRect(listRect.left + 1, listRect.top + 1, listRect.right - listRect.left - 2, kRowHeight - 1);
    shopui::FillRectColor(hdc, headerRect, RGB(222, 229, 237));
    shopui::DrawWindowTextRect(hdc, shopui::MakeRect(headerRect.left + 4, headerRect.top + 1, 70, headerRect.bottom - headerRect.top - 2), "Item", RGB(30, 30, 30), DT_LEFT | DT_VCENTER | DT_SINGLELINE);
    shopui::DrawWindowTextRect(hdc, shopui::MakeRect(headerRect.left + 78, headerRect.top + 1, 32, headerRect.bottom - headerRect.top - 2), "Qty", RGB(30, 30, 30), DT_CENTER | DT_VCENTER | DT_SINGLELINE);
    shopui::DrawWindowTextRect(hdc, shopui::MakeRect(headerRect.right - 108, headerRect.top + 1, 100, headerRect.bottom - headerRect.top - 2), "Cost", RGB(30, 30, 30), DT_RIGHT | DT_VCENTER | DT_SINGLELINE);

    const int visibleRows = GetVisibleRowCount();
    const int startRow = GetViewOffset();
    const int endRow = (std::min)(static_cast<int>(g_session.m_shopDealRows.size()), startRow + visibleRows);
    for (int rowIndex = startRow; rowIndex < endRow; ++rowIndex) {
        const NPC_SHOP_DEAL_ROW& row = g_session.m_shopDealRows[static_cast<size_t>(rowIndex)];
        RECT rowRect = shopui::MakeRect(listRect.left + 1,
            listRect.top + 1 + (rowIndex - startRow + 1) * kRowHeight,
            listRect.right - listRect.left - 2,
            kRowHeight);
        const bool selected = g_session.m_shopSelectedDealRow == rowIndex;
        const bool hot = m_hoverRow == rowIndex;
        if (selected) {
            shopui::FillRectColor(hdc, rowRect, RGB(188, 204, 226));
        } else if (hot) {
            shopui::FillRectColor(hdc, rowRect, RGB(226, 234, 244));
        }

        shopui::DrawWindowTextRect(hdc,
            shopui::MakeRect(rowRect.left + 4, rowRect.top + 1, 70, rowRect.bottom - rowRect.top - 2),
            shopui::GetItemDisplayName(row.itemInfo),
            RGB(26, 26, 26),
            DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS);
        shopui::DrawWindowTextRect(hdc,
            shopui::MakeRect(rowRect.left + 78, rowRect.top + 1, 32, rowRect.bottom - rowRect.top - 2),
            FormatNumber(row.quantity),
            RGB(48, 48, 48),
            DT_CENTER | DT_VCENTER | DT_SINGLELINE);
        shopui::DrawWindowTextRect(hdc,
            shopui::MakeRect(rowRect.right - 108, rowRect.top + 1, 100, rowRect.bottom - rowRect.top - 2),
            FormatNumber(static_cast<unsigned long long>(row.unitPrice) * row.quantity),
            RGB(28, 60, 98),
            DT_RIGHT | DT_VCENTER | DT_SINGLELINE);
    }

    const auto footer = GetFooterLayout();
    const RECT totalLabelRect = shopui::MakeRect(m_x + 10, m_y + footer.totalTop, 80, 16);
    const RECT totalValueRect = shopui::MakeRect(m_x + 90, m_y + footer.totalTop, 138, 16);
    shopui::DrawWindowTextRect(hdc, totalLabelRect, "Total", RGB(36, 36, 36), DT_LEFT | DT_VCENTER | DT_SINGLELINE);
    shopui::DrawWindowTextRect(hdc, totalValueRect, FormatNumber(g_session.m_shopDealTotal), RGB(28, 60, 98), DT_RIGHT | DT_VCENTER | DT_SINGLELINE);
    if (g_session.m_shopUsesCash) {
        const RECT balanceRect = shopui::MakeRect(m_x + 10, m_y + footer.balanceTop, m_w - 20, 16);
        const auto balance = "Cash " + FormatNumber(g_session.m_cashShopPoints)
            + "   Kafra " + FormatNumber(g_session.m_kafraShopPoints);
        shopui::DrawWindowTextRect(hdc, balanceRect, balance, RGB(28, 60, 98), DT_LEFT | DT_VCENTER | DT_SINGLELINE);
    }

    DrawButton(hdc, GetButtonRect(ButtonAdd), "Add", m_hoverButton == ButtonAdd, m_pressedButton == ButtonAdd);
    DrawButton(hdc, GetButtonRect(ButtonRemove), "Remove", m_hoverButton == ButtonRemove, m_pressedButton == ButtonRemove);
    DrawButton(hdc, GetButtonRect(ButtonConfirm), "Buy", m_hoverButton == ButtonConfirm, m_pressedButton == ButtonConfirm);
    DrawButton(hdc, GetButtonRect(ButtonCancel), "Cancel", m_hoverButton == ButtonCancel, m_pressedButton == ButtonCancel);

    m_lastDrawStateToken = BuildDisplayStateToken();
    m_hasDrawStateToken = true;
}

void UIItemPurchaseWnd::ArmRowDrag(int rowIndex, int x, int y)
{
    m_dragArmed = true;
    m_dragStartX = x;
    m_dragStartY = y;
    m_dragRow = rowIndex;
}

void UIItemPurchaseWnd::UpdateRowDrag(int x, int y)
{
    if (!m_dragArmed || m_dragRow < 0 || m_dragRow >= static_cast<int>(g_session.m_shopDealRows.size())) {
        return;
    }

    const int dx = x - m_dragStartX;
    const int dy = y - m_dragStartY;
    if ((dx * dx) + (dy * dy) < 16) {
        return;
    }

    const NPC_SHOP_DEAL_ROW& row = g_session.m_shopDealRows[static_cast<size_t>(m_dragRow)];
    const int sourceRow = FindNpcShopSourceRow(row.sourceItemIndex, row.itemInfo.GetItemId());
    BeginNpcShopItemDrag(static_cast<int>(DragSource::PurchaseCart),
        sourceRow,
        row.itemInfo.GetItemId(),
        row.itemInfo.m_itemType,
        row.quantity);
    m_dragArmed = false;
}

void UIItemPurchaseWnd::OnRBtnDown(int x, int y)
{
    if (m_show == 0) return;
    const int rowIndex = HitTestDealRow(x, y);
    if (rowIndex < 0) return;
    // NPC rows are their own snapshots. Buy catalogs have no inventory index;
    // selected deal rows must not be re-resolved through the catalog or bag.
    const ITEM_INFO& item = g_session.m_shopDealRows[static_cast<size_t>(rowIndex)].itemInfo;
    if (item.GetItemId())
        g_windowMgr.ShowItemInfoWindow(item, x + 12, y + 12, ItemInfoSource::Snapshot);
}

void UIItemPurchaseWnd::OnLBtnDown(int x, int y)
{
    m_pressedButton = HitTestButton(x, y);
    if (m_pressedButton != ButtonNone) {
        m_dragArmed = false;
        return;
    }

    const int rowIndex = HitTestDealRow(x, y);
    if (rowIndex >= 0) {
        g_session.m_shopSelectedDealRow = rowIndex;
        ArmRowDrag(rowIndex, x, y);
        return;
    }

    m_dragArmed = false;
    UIFrameWnd::OnLBtnDown(x, y);
}

void UIItemPurchaseWnd::OnLBtnDblClk(int x, int y)
{
    m_dragArmed = false;
    const int rowIndex = HitTestDealRow(x, y);
    if (rowIndex < 0) {
        return;
    }

    g_session.m_shopSelectedDealRow = rowIndex;
    const NPC_SHOP_DEAL_ROW& row = g_session.m_shopDealRows[static_cast<size_t>(rowIndex)];
    RequestNpcShopQuantityTransfer(FindNpcShopSourceRow(row.sourceItemIndex, row.itemInfo.GetItemId()), true);
}

void UIItemPurchaseWnd::OnLBtnUp(int x, int y)
{
    m_dragArmed = false;
    const ButtonId releasedButton = HitTestButton(x, y);
    const ButtonId pressedButton = m_pressedButton;
    m_pressedButton = ButtonNone;
    UIFrameWnd::OnLBtnUp(x, y);
    if (pressedButton != ButtonNone && releasedButton == pressedButton) {
        ActivateButton(pressedButton);
    }
}

void UIItemPurchaseWnd::OnMouseMove(int x, int y)
{
    UpdateRowDrag(x, y);
    m_hoverButton = HitTestButton(x, y);
    m_hoverRow = HitTestDealRow(x, y);
    UIFrameWnd::OnMouseMove(x, y);
}

void UIItemPurchaseWnd::DragAndDrop(int x, int y, const DRAG_INFO* const info)
{
    (void)x;
    (void)y;
    if (!info
        || info->type != static_cast<int>(DragType::ShopItem)
        || info->source != static_cast<int>(DragSource::ShopList)
        || g_session.m_shopMode != NpcShopMode::Buy) {
        return;
    }

    RequestNpcShopQuantityTransfer(static_cast<int>(info->itemIndex), false);
}

void UIItemPurchaseWnd::OnWheel(int delta)
{
    const int step = delta > 0 ? -1 : 1;
    m_viewOffset = (std::max)(0, (std::min)(GetMaxViewOffset(), GetViewOffset() + step));
}

void UIItemPurchaseWnd::HandleKeyDown(int virtualKey)
{
    if (virtualKey == VK_ESCAPE) {
        ActivateButton(ButtonCancel);
        return;
    }
    if (virtualKey == VK_RETURN) {
        ActivateButton(ButtonConfirm);
        return;
    }
    if (virtualKey == VK_ADD || virtualKey == VK_OEM_PLUS) {
        ActivateButton(ButtonAdd);
        return;
    }
    if (virtualKey == VK_SUBTRACT || virtualKey == VK_OEM_MINUS) {
        ActivateButton(ButtonRemove);
        return;
    }

    if (g_session.m_shopDealRows.empty()) {
        return;
    }

    int selectedRow = g_session.m_shopSelectedDealRow;
    if (selectedRow < 0) {
        selectedRow = 0;
    }
    if (virtualKey == VK_UP) {
        selectedRow = (std::max)(0, selectedRow - 1);
    } else if (virtualKey == VK_DOWN) {
        selectedRow = (std::min)(static_cast<int>(g_session.m_shopDealRows.size()) - 1, selectedRow + 1);
    } else {
        return;
    }

    g_session.m_shopSelectedDealRow = selectedRow;
    if (selectedRow < GetViewOffset()) {
        m_viewOffset = selectedRow;
    } else if (selectedRow >= GetViewOffset() + GetVisibleRowCount()) {
        m_viewOffset = selectedRow - GetVisibleRowCount() + 1;
    }
    m_viewOffset = (std::max)(0, (std::min)(GetMaxViewOffset(), m_viewOffset));
}

int UIItemPurchaseWnd::GetViewOffset() const
{
    return (std::max)(0, (std::min)(GetMaxViewOffset(), m_viewOffset));
}

int UIItemPurchaseWnd::GetHoverRow() const
{
    return m_hoverRow;
}

int UIItemPurchaseWnd::GetVisibleRowCountForQt() const
{
    return GetVisibleRowCount();
}

int UIItemPurchaseWnd::GetHoverButton() const
{
    return static_cast<int>(m_hoverButton);
}

int UIItemPurchaseWnd::GetPressedButton() const
{
    return static_cast<int>(m_pressedButton);
}

bool UIItemPurchaseWnd::GetButtonRectForQt(int buttonId, RECT* outRect) const
{
    if (!outRect || buttonId < ButtonAdd || buttonId > ButtonCancel) {
        return false;
    }

    *outRect = GetButtonRect(static_cast<ButtonId>(buttonId));
    return true;
}

unsigned long long UIItemPurchaseWnd::BuildDisplayStateToken() const
{
    unsigned long long hash = 1469598103934665603ull;
    shopui::HashTokenValue(&hash, static_cast<unsigned long long>(m_show));
    shopui::HashTokenValue(&hash, static_cast<unsigned long long>(m_x));
    shopui::HashTokenValue(&hash, static_cast<unsigned long long>(m_y));
    shopui::HashTokenValue(&hash, static_cast<unsigned long long>(m_w));
    shopui::HashTokenValue(&hash, static_cast<unsigned long long>(m_h));
    shopui::HashTokenValue(&hash, static_cast<unsigned long long>(m_viewOffset));
    shopui::HashTokenValue(&hash, static_cast<unsigned long long>(static_cast<unsigned int>(m_hoverRow + 1)));
    shopui::HashTokenValue(&hash, static_cast<unsigned long long>(static_cast<int>(m_hoverButton) + 1));
    shopui::HashTokenValue(&hash, static_cast<unsigned long long>(static_cast<int>(m_pressedButton) + 1));
    shopui::HashTokenValue(&hash, static_cast<unsigned long long>(g_session.m_shopSelectedDealRow + 1));
    shopui::HashTokenValue(&hash, static_cast<unsigned long long>(g_session.m_shopSelectedSourceRow + 1));
    shopui::HashTokenValue(&hash, static_cast<unsigned long long>(g_session.m_shopDealTotal));
    shopui::HashTokenValue(&hash, g_session.m_shopUsesCash);
    shopui::HashTokenValue(&hash, g_session.m_cashShopPoints);
    shopui::HashTokenValue(&hash, g_session.m_kafraShopPoints);
    shopui::HashTokenValue(&hash, static_cast<unsigned long long>(g_session.m_shopDealRows.size()));
    for (const NPC_SHOP_DEAL_ROW& row : g_session.m_shopDealRows) {
        shopui::HashTokenValue(&hash, static_cast<unsigned long long>(row.itemInfo.GetItemId()));
        shopui::HashTokenValue(&hash, static_cast<unsigned long long>(row.sourceItemIndex));
        shopui::HashTokenValue(&hash, static_cast<unsigned long long>(row.unitPrice));
        shopui::HashTokenValue(&hash, static_cast<unsigned long long>(row.quantity));
    }
    return hash;
}
