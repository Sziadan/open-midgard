#include "UISourceCombo.h"
#include "PopupLayout.h"

#include "ChatScrollBarUi.h"
#include "UIWindowMgr.h"
#include "main/WinMain.h"

#include <algorithm>
#include <utility>

namespace {
constexpr int RowHeight = 16;
constexpr int RailWidth = 13;
}

UISourceCombo::UISourceCombo(UIWindow& owner, UISourceCombo*& ownerSlot, int width, std::vector<std::string> rows,
    int selection, SelectRow selectRow, DrawLabel drawLabel, int maxVisibleRows)
    : m_owner(owner), m_ownerSlot(ownerSlot), m_rows(std::move(rows)), m_selectRow(std::move(selectRow)),
      m_drawLabel(drawLabel), m_maxVisibleRows((std::max)(1, maxVisibleRows)),
      m_selection(m_rows.empty() ? -1 : std::clamp(selection, 0, int(m_rows.size()) - 1))
{
    Create(width, RowHeight * PageSize());
    KeepSelectionVisible();
}

UISourceCombo::~UISourceCombo()
{
    CancelPointerCapture();
    m_ownerSlot = nullptr;
    m_owner.Invalidate();
}

void UISourceCombo::AnchorTo(std::function<RECT()> field, bool preferAbove)
{
    m_field = std::move(field);
    m_preferAbove = preferAbove;
    RefreshPlacement();
}

void UISourceCombo::RefreshPlacement()
{
    if (!m_field) return;
    const auto pt = popupLayout::place(m_field(), m_w, m_h, g_windowMgr.GetChatClientRect(), m_preferAbove);
    Move(pt.x, pt.y);
}

SourceComboDisplay UISourceCombo::Display() const
{
    const auto first = m_rows.begin() + m_first;
    SourceComboDisplay display{{m_x, m_y, m_x + m_w, m_y + m_h},
        std::vector<std::string>(first, first + PageSize()), m_selection - m_first};
    const auto bar = GetScrollBar();
    if (bar.maximum > 0) {
        display.track = GetScrollRect();
        const auto layout = ro::chat::ScrollLayout(display.track, bar);
        display.thumb = layout.thumb;
        display.up = layout.up;
        display.down = layout.down;
    }
    return display;
}

msgresult_t UISourceCombo::SendMsg(UIWindow*, int msg, msgparam_t, msgparam_t, msgparam_t)
{
    if ((msg == 18 || msg == 19) && !m_rows.empty()) {
        m_selection = std::clamp(m_selection + (msg == 18 ? -1 : 1), 0, static_cast<int>(m_rows.size()) - 1);
        KeepSelectionVisible();
        Invalidate();
    }
    return 0;
}

void UISourceCombo::OnKeyDown(int key)
{
    switch (key) {
    case VK_UP: SendMsg(nullptr, 18, 0, 0, 0); break;
    case VK_DOWN: SendMsg(nullptr, 19, 0, 0, 0); break;
    case VK_RETURN: Choose(m_selection); break;
    case VK_ESCAPE: g_windowMgr.DeleteWindow(this); break;
    }
}

void UISourceCombo::OnLBtnDown(int x, int y)
{
    const auto rail = GetScrollRect();
    const auto bar = GetScrollBar();
    const auto hit = bar.Hit(x - rail.left, y - rail.top);
    if (hit == ro::chat::ScrollHit::None) return;

    m_scrollGesture = true;
    if (hit == ro::chat::ScrollHit::Thumb) {
        m_scrollDragging = true;
        m_scrollDrag.Begin(y);
        if (g_hMainWnd) SetCapture(g_hMainWnd);
    } else {
        Scroll(bar.Step(hit));
    }
}

void UISourceCombo::OnLBtnUp(int x, int y)
{
    if (m_scrollGesture) {
        CancelPointerCapture();
        return;
    }
    Choose(RowAt(x, y));
}

void UISourceCombo::CancelPointerCapture()
{
    const bool release = m_scrollDragging
        && (!g_windowMgr.m_captureWindow || g_windowMgr.m_captureWindow == this);
    m_scrollDragging = false;
    m_scrollGesture = false;
    if (g_windowMgr.m_captureWindow == this) {
        g_windowMgr.m_captureWindow = nullptr;
    }
    if (release && g_hMainWnd && GetCapture() == g_hMainWnd) {
        ReleaseCapture();
    }
}

void UISourceCombo::OnMouseMove(int x, int y)
{
    if (m_scrollDragging) {
        const int previous = m_first;
        Scroll(m_scrollDrag.Request(y, GetScrollBar()));
        m_scrollDrag.Applied(previous, m_first);
        return;
    }
    if (!m_scrollGesture) {
        if (const int selection = RowAt(x, y); selection != m_selection) {
            m_selection = selection;
            Invalidate();
        }
    }
}

void UISourceCombo::OnMouseHover(int x, int y) { OnMouseMove(x, y); }

void UISourceCombo::OnWheel(int delta)
{
    if (delta) Scroll(delta < 0 ? 1 : -1);
}

void UISourceCombo::OnDraw()
{
    const auto dc = AcquireDrawTarget();
    if (!dc) return;

    const int saved = SaveDC(dc);
    const RECT bounds{m_x, m_y, m_x + m_w, m_y + m_h};
    FillRect(dc, &bounds, static_cast<HBRUSH>(GetStockObject(WHITE_BRUSH)));
    SetBkMode(dc, TRANSPARENT);
    SetTextColor(dc, RGB(0, 0, 0));
    const auto selectedBrush = CreateSolidBrush(RGB(50, 200, 200));
    const auto bar = GetScrollBar();
    const LONG textRight = bar.maximum > 0 ? GetScrollRect().left : bounds.right;
    IntersectClipRect(dc, bounds.left, bounds.top, textRight, bounds.bottom);
    for (int i = 0; i < PageSize(); ++i) {
        RECT row{m_x, m_y + i * RowHeight, textRight, m_y + (i + 1) * RowHeight};
        if (m_first + i == m_selection) FillRect(dc, &row, selectedBrush);
        row.left += 2;
        const auto& label = m_rows[m_first + i];
        if (m_drawLabel) {
            m_drawLabel(dc, row, label);
        } else {
            shopui::DrawWindowTextRect(dc, row, label, RGB(0, 0, 0),
                DT_SINGLELINE | DT_VCENTER | DT_NOPREFIX | DT_END_ELLIPSIS);
        }
    }
    DeleteObject(selectedBrush);
    RestoreDC(dc, saved);
    if (bar.maximum > 0) {
        const RECT rail = GetScrollRect();
        ro::chat::DrawScrollBar(dc, rail, ro::chat::ScrollLayout(rail, bar).thumb, bar.button);
    }
    ReleaseDrawTarget(dc);
}

int UISourceCombo::PageSize() const { return (std::min)(m_maxVisibleRows, static_cast<int>(m_rows.size())); }

ro::chat::ScrollBar UISourceCombo::GetScrollBar() const
{
    const int total = static_cast<int>(m_rows.size());
    return {m_h, RailWidth, total - PageSize(), m_first, PageSize(), total};
}

RECT UISourceCombo::GetScrollRect() const { return {m_x + m_w - RailWidth, m_y, m_x + m_w, m_y + m_h}; }

void UISourceCombo::Scroll(int delta)
{
    const int next = static_cast<int>(std::clamp(static_cast<long long>(m_first) + delta,
        0LL, static_cast<long long>(GetScrollBar().maximum)));
    if (m_first != next) {
        m_first = next;
        Invalidate();
    }
}

void UISourceCombo::KeepSelectionVisible()
{
    if (m_selection < 0) return;
    m_first = std::clamp(m_first, (std::max)(0, m_selection - PageSize() + 1),
        (std::min)(m_selection, GetScrollBar().maximum));
}

int UISourceCombo::RowAt(int x, int y) const
{
    const LONG right = GetScrollBar().maximum > 0 ? GetScrollRect().left : m_x + m_w;
    return x >= m_x && x < right && y >= m_y && y < m_y + m_h ? m_first + (y - m_y) / RowHeight : -1;
}

void UISourceCombo::Choose(int index)
{
    if (index >= 0) m_selectRow(index, m_rows[index]);
    g_windowMgr.DeleteWindow(this);
}
