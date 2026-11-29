#include "UISayDialogWnd.h"

#include "NpcDialogColoredText.h"
#include "ChatScrollBarUi.h"
#include "render/DC.h"
#include "UIWindowMgr.h"
#include "gamemode/GameMode.h"
#include "gamemode/Mode.h"
#include "main/WinMain.h"
#include "qtui/QtUiRuntime.h"

#include <algorithm>
#include <windows.h>

#if RO_ENABLE_QT6_UI
#include <QFont>
#include <QFontMetrics>
#include <QImage>
#include <QPainter>
#include <QString>
#endif

namespace {

constexpr int kDialogWidth = 360;
constexpr int kDialogHeight = 160;
constexpr int kBorder = 1;
constexpr int kPadding = 10;
constexpr int kButtonWidth = 68;
constexpr int kButtonHeight = 22;
constexpr int kViewerBottomInset = 30;
constexpr int kViewerRowHeight = 14;
constexpr int kScrollWidth = 13;
constexpr int kCornerRadius = 10;

HFONT GetNpcDialogFont()
{
    static HFONT s_font = nullptr;
    if (!s_font) {
        s_font = CreateFontA(-13, 0, 0, 0, FW_NORMAL, FALSE, FALSE, FALSE,
            DEFAULT_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS,
            NONANTIALIASED_QUALITY, DEFAULT_PITCH | FF_DONTCARE, "MS Sans Serif");
    }
    return s_font;
}

void FillSolidRect(HDC hdc, const RECT& rect, COLORREF color)
{
    HBRUSH brush = CreateSolidBrush(color);
    FillRect(hdc, &rect, brush);
    DeleteObject(brush);
}

void DrawRectOutline(HDC hdc, const RECT& rect, COLORREF color)
{
    HBRUSH brush = CreateSolidBrush(color);
    FrameRect(hdc, &rect, brush);
    DeleteObject(brush);
}

void FillRoundedRect(HDC hdc, const RECT& rect, COLORREF fillColor, COLORREF borderColor, int radius)
{
    HBRUSH brush = CreateSolidBrush(fillColor);
    HPEN pen = CreatePen(PS_SOLID, 1, borderColor);
    HGDIOBJ oldBrush = SelectObject(hdc, brush);
    HGDIOBJ oldPen = SelectObject(hdc, pen);
    RoundRect(hdc, rect.left, rect.top, rect.right, rect.bottom, radius, radius);
    SelectObject(hdc, oldPen);
    SelectObject(hdc, oldBrush);
    DeleteObject(pen);
    DeleteObject(brush);
}

RECT MakeRect(int left, int top, int width, int height)
{
    RECT rect{ left, top, left + width, top + height };
    return rect;
}

#if RO_ENABLE_QT6_UI
QFont BuildDialogUiFontFromHdc(HDC hdc)
{
    LOGFONTA logFont{};
    if (hdc) {
        if (HGDIOBJ fontObject = GetCurrentObject(hdc, OBJ_FONT)) {
            GetObjectA(fontObject, sizeof(logFont), &logFont);
        }
    }

    const QString family = logFont.lfFaceName[0] != '\0'
        ? QString::fromLocal8Bit(logFont.lfFaceName)
        : QStringLiteral("MS Sans Serif");
    QFont font(family);
    font.setPixelSize(logFont.lfHeight != 0 ? (std::max)(1, static_cast<int>(std::abs(logFont.lfHeight))) : 13);
    font.setBold(logFont.lfWeight >= FW_BOLD);
    font.setStyleStrategy(QFont::NoAntialias);
    return font;
}

void DrawDialogUiText(HDC hdc, const RECT& rect, const char* text, COLORREF color, Qt::Alignment alignment)
{
    if (!hdc || !text || rect.right <= rect.left || rect.bottom <= rect.top) {
        return;
    }

    const QString label = QString::fromLocal8Bit(text);
    if (label.isEmpty()) {
        return;
    }

    const int width = rect.right - rect.left;
    const int height = rect.bottom - rect.top;
    std::vector<unsigned int> pixels(static_cast<size_t>(width) * static_cast<size_t>(height), 0u);
    QImage image(reinterpret_cast<uchar*>(pixels.data()), width, height, width * static_cast<int>(sizeof(unsigned int)), QImage::Format_ARGB32);
    if (image.isNull()) {
        return;
    }

    QPainter painter(&image);
    painter.setRenderHint(QPainter::Antialiasing, false);
    painter.setRenderHint(QPainter::TextAntialiasing, false);
    painter.setFont(BuildDialogUiFontFromHdc(hdc));
    painter.setPen(QColor(GetRValue(color), GetGValue(color), GetBValue(color)));
    painter.drawText(QRect(0, 0, width, height), alignment | Qt::TextSingleLine, label);
    AlphaBlendArgbToHdc(hdc, rect.left, rect.top, width, height, pixels.data(), width, height);
}
#endif

} // namespace

UISayDialogWnd::UISayDialogWnd()
    : m_npcId(0),
      m_actionButton(ActionButton::None),
      m_clearOnNextText(false),
      m_hoverAction(false),
      m_pressAction(false)
{
    Create(kDialogWidth, kDialogHeight);
    int defaultX = 140;
    int defaultY = 280;
    LoadUiWindowPlacement("NpcSayDialog", &defaultX, &defaultY);
    if (g_hMainWnd) {
        RECT clientRect{};
        GetClientRect(g_hMainWnd, &clientRect);
        if (defaultX == 140 && defaultY == 280) {
            defaultX = (clientRect.right - clientRect.left - m_w) / 2;
            defaultY = (clientRect.bottom - clientRect.top) - m_h - 26;
        }
    }
    g_windowMgr.ClampWindowToClient(&defaultX, &defaultY, m_w, m_h);
    UIWindow::Move(defaultX, defaultY);
    UIWindow::SetShow(0);
}

UISayDialogWnd::~UISayDialogWnd()
{
    CancelPointerCapture();
}

void UISayDialogWnd::SetShow(int show)
{
    UIWindow::SetShow(show);
    if (show == 0) {
        CancelPointerCapture();
    }
}

void UISayDialogWnd::CancelPointerCapture()
{
    const bool releaseScroll = m_scrollDragging &&
        (!g_windowMgr.m_captureWindow || g_windowMgr.m_captureWindow == this);
    m_scrollDragging = false;
    m_isDragging = 0;
    m_hoverAction = false;
    m_pressAction = false;
    if (g_windowMgr.m_captureWindow == this) {
        g_windowMgr.m_captureWindow = nullptr;
    }
    if (releaseScroll && g_hMainWnd && GetCapture() == g_hMainWnd) {
        ReleaseCapture();
    }
}

void UISayDialogWnd::Move(int x, int y)
{
    g_windowMgr.ClampWindowToClient(&x, &y, m_w, m_h);
    UIWindow::Move(x, y);
}

void UISayDialogWnd::StoreInfo()
{
    SaveUiWindowPlacement("NpcSayDialog", m_x, m_y);
}

u32 UISayDialogWnd::GetNpcId() const
{
    return m_npcId;
}

std::string UISayDialogWnd::GetDisplayText() const
{
    return BuildDisplayText(0, m_textLines.size());
}

std::string UISayDialogWnd::GetVisibleText() const
{
    return BuildDisplayText(m_textOffset, GetViewerRowCount());
}

bool UISayDialogWnd::HasActionButton() const
{
    return m_actionButton != ActionButton::None;
}

bool UISayDialogWnd::IsNextAction() const
{
    return m_actionButton == ActionButton::Next;
}

bool UISayDialogWnd::IsHoveringAction() const
{
    return m_hoverAction;
}

bool UISayDialogWnd::IsPressingAction() const
{
    return m_pressAction;
}

bool UISayDialogWnd::GetActionRectForQt(RECT* outRect) const
{
    if (!outRect || m_actionButton == ActionButton::None) {
        return false;
    }
    *outRect = GetActionRect();
    return true;
}

RECT UISayDialogWnd::GetActionRect() const
{
    return MakeRect(m_x + m_w - kPadding - kButtonWidth,
        m_y + m_h - kPadding - kButtonHeight,
        kButtonWidth,
        kButtonHeight);
}

RECT UISayDialogWnd::GetTextRect() const
{
    return MakeRect(m_x + kPadding,
        m_y + kPadding,
        m_w - kPadding * 2,
        (std::max)(0, m_h - kPadding - kViewerBottomInset));
}

bool UISayDialogWnd::IsPointInRect(const RECT& rect, int x, int y) const
{
    return x >= rect.left && x < rect.right && y >= rect.top && y < rect.bottom;
}

void UISayDialogWnd::StartDragging(int x, int y)
{
    m_isDragging = 1;
    m_startGlobalX = x;
    m_startGlobalY = y;
    m_orgX = m_x;
    m_orgY = m_y;
}

void UISayDialogWnd::StopDragging()
{
    if (m_isDragging == 0) {
        return;
    }
    m_isDragging = 0;
    StoreInfo();
}

void UISayDialogWnd::DrawActionButton(HDC hdc, const RECT& rect) const
{
    const bool active = m_hoverAction || m_pressAction;
    FillSolidRect(hdc, rect, m_pressAction ? RGB(196, 196, 196) : (active ? RGB(228, 228, 228) : RGB(240, 240, 240)));
    DrawRectOutline(hdc, rect, RGB(110, 110, 110));

    RECT textRect = rect;
    const char* label = (m_actionButton == ActionButton::Next) ? "Next" : "Close";
    SetBkMode(hdc, TRANSPARENT);
    SetTextColor(hdc, RGB(0, 0, 0));
#if RO_ENABLE_QT6_UI
    DrawDialogUiText(hdc, textRect, label, RGB(0, 0, 0), Qt::AlignCenter | Qt::AlignVCenter);
#else
    DrawTextA(hdc, label, -1, &textRect, DT_CENTER | DT_VCENTER | DT_SINGLELINE);
#endif
}

void UISayDialogWnd::OnDraw()
{
    if (IsQtUiRuntimeEnabled()) {
        return;
    }

    if (!g_hMainWnd || m_show == 0) {
        return;
    }

    HDC hdc = AcquireDrawTarget();
    if (!hdc) {
        return;
    }
    DrawNativeFrame(hdc);
    ReleaseDrawTarget(hdc);
}

void UISayDialogWnd::DrawNativeFrame(HDC hdc) const
{
    if (!hdc || !m_show) {
        return;
    }
    RECT outer = MakeRect(m_x, m_y, m_w, m_h);
    RECT inner = MakeRect(m_x + kBorder, m_y + kBorder, m_w - 2 * kBorder, m_h - 2 * kBorder);
    FillRoundedRect(hdc, outer, RGB(130, 130, 130), RGB(130, 130, 130), kCornerRadius);
    FillRoundedRect(hdc, inner, RGB(248, 248, 248), RGB(224, 224, 224), kCornerRadius - 2);

    HFONT oldFont = static_cast<HFONT>(SelectObject(hdc, GetNpcDialogFont()));
    RECT textRect = GetTextRect();
    SetBkMode(hdc, TRANSPARENT);
    const auto bar = GetScrollBar();
    if (bar.maximum > 0) {
        const RECT rail = GetScrollRect();
        textRect.right = rail.left;
        ro::chat::DrawScrollBar(hdc, rail, ro::chat::ScrollLayout(rail, bar).thumb, bar.button);
    }
    const size_t end = (std::min)(m_textLines.size(), m_textOffset + GetViewerRowCount());
    for (size_t index = m_textOffset; index < end; ++index) {
        const int top = textRect.top + static_cast<int>(index - m_textOffset) * kViewerRowHeight;
        DrawNpcMenuOptionColoredText(hdc, {textRect.left, top, textRect.right, top + kViewerRowHeight}, m_textLines[index], true);
    }

    if (m_actionButton != ActionButton::None) {
        DrawActionButton(hdc, GetActionRect());
    }

    SelectObject(hdc, oldFont);
}

void UISayDialogWnd::AppendText(u32 npcId, const std::string& text)
{
    m_npcId = npcId;
    if (m_clearOnNextText) {
        ClearViewer();
        m_clearOnNextText = false;
    }
    auto rows = SplitNpcSayDialogRows(text, m_textColor);
    for (auto& row : rows) {
        m_textLines.push_back(std::move(row));
    }
    SetShow(1);
    Invalidate();
}

void UISayDialogWnd::ShowNext(u32 npcId)
{
    m_npcId = npcId;
    m_actionButton = ActionButton::Next;
    m_hoverAction = false;
    m_pressAction = false;
    SetShow(1);
    Invalidate();
}

void UISayDialogWnd::ShowClose(u32 npcId)
{
    m_npcId = npcId;
    m_actionButton = ActionButton::Close;
    m_hoverAction = false;
    m_pressAction = false;
    SetShow(1);
    Invalidate();
}

void UISayDialogWnd::ClearAction()
{
    if (m_actionButton == ActionButton::None && !m_hoverAction && !m_pressAction) {
        return;
    }
    m_actionButton = ActionButton::None;
    m_hoverAction = false;
    m_pressAction = false;
    Invalidate();
}

void UISayDialogWnd::ClearText()
{
    ClearViewer();
    m_clearOnNextText = false;
    ClearAction();
    Invalidate();
}

void UISayDialogWnd::HideConversation()
{
    m_npcId = 0;
    ClearViewer();
    m_actionButton = ActionButton::None;
    m_clearOnNextText = false;
    m_hoverAction = false;
    m_pressAction = false;
    SetShow(0);
}

void UISayDialogWnd::ClearViewer()
{
    if (m_scrollDragging) {
        CancelPointerCapture();
    }
    m_textLines.clear();
    m_textColor.clear();
    m_textOffset = 0;
}

size_t UISayDialogWnd::GetViewerRowCount() const
{
    return static_cast<size_t>((std::max)(0, m_h - kPadding - kViewerBottomInset) / kViewerRowHeight);
}

ro::chat::ScrollBar UISayDialogWnd::GetScrollBar() const
{
    ro::chat::ScrollBar bar;
    bar.axis = (std::max)(0, m_h - kPadding - kViewerBottomInset);
    bar.page = static_cast<int>(GetViewerRowCount());
    bar.total = static_cast<int>(m_textLines.size());
    bar.maximum = (std::max)(0, bar.total - bar.page);
    bar.position = static_cast<int>(m_textOffset);
    return bar;
}

RECT UISayDialogWnd::GetScrollRect() const
{
    const RECT text = GetTextRect();
    return {text.right - kScrollWidth, text.top, text.right, text.bottom};
}

void UISayDialogWnd::Resize(int w, int h)
{
    UIFrameWnd::Resize(w, h);
    if (m_scrollDragging) {
        CancelPointerCapture();
    }
    ScrollText(0);
}

void UISayDialogWnd::ScrollText(int rows)
{
    const size_t page = GetViewerRowCount();
    const size_t maximum = m_textLines.size() > page ? m_textLines.size() - page : 0;
    const auto next = static_cast<long long>(m_textOffset) + rows;
    const size_t offset = static_cast<size_t>(std::clamp(next, 0LL, static_cast<long long>(maximum)));
    if (offset != m_textOffset) {
        m_textOffset = offset;
        Invalidate();
    }
}

void UISayDialogWnd::OnWheel(int delta)
{
    if (m_show && delta != 0) {
        ScrollText(delta > 0 ? -1 : 1);
    }
}

msgresult_t UISayDialogWnd::SendMsg(UIWindow* sender, int msg, msgparam_t wparam, msgparam_t lparam, msgparam_t extra)
{
    if (msg == 18 || msg == 19) {
        ScrollText(msg == 18 ? -1 : 1);
        return 0;
    }
    return UIFrameWnd::SendMsg(sender, msg, wparam, lparam, extra);
}

std::string UISayDialogWnd::BuildDisplayText(size_t first, size_t count) const
{
    std::string combined;
    const size_t end = (std::min)(m_textLines.size(), first + count);
    for (size_t i = first; i < end; ++i) {
        if (i != first) {
            combined += "\r\n";
        }
        combined += m_textLines[i];
    }
    return combined;
}

bool UISayDialogWnd::HandleKeyDown(int virtualKey)
{
    if (m_show == 0) {
        return false;
    }

    if (virtualKey == VK_UP || virtualKey == VK_DOWN) {
        SendMsg(nullptr, virtualKey == VK_UP ? 18 : 19, 0, 0, 0);
        return true;
    }

    if (virtualKey == VK_RETURN && m_actionButton == ActionButton::Next && m_npcId != 0) {
        SubmitAction();
        return true;
    }

    if ((virtualKey == VK_RETURN || virtualKey == VK_ESCAPE)
        && m_actionButton == ActionButton::Close
        && m_npcId != 0) {
        SubmitAction();
        return true;
    }

    return true;
}

void UISayDialogWnd::OnLBtnDown(int x, int y)
{
    if (m_show == 0) {
        return;
    }

    const auto bar = GetScrollBar();
    const auto rail = GetScrollRect();
    const auto hit = bar.Hit(x - rail.left, y - rail.top);
    if (hit != ro::chat::ScrollHit::None) {
        if (hit == ro::chat::ScrollHit::Thumb && bar.Travel() > 0) {
            m_scrollDragging = true;
            m_scrollDrag.Begin(y);
            g_windowMgr.m_captureWindow = this;
            if (g_hMainWnd) SetCapture(g_hMainWnd);
        } else {
            ScrollText(bar.Step(hit));
        }
        return;
    }

    if (m_actionButton != ActionButton::None && IsPointInRect(GetActionRect(), x, y)) {
        m_pressAction = true;
        Invalidate();
        return;
    }

    if (IsPointInRect(MakeRect(m_x, m_y, m_w, m_h), x, y)) {
        StartDragging(x, y);
    }
}

void UISayDialogWnd::OnMouseMove(int x, int y)
{
    if (m_scrollDragging) {
        const auto bar = GetScrollBar();
        ScrollText(m_scrollDrag.Request(y, bar));
        m_scrollDrag.Applied(bar.position, static_cast<int>(m_textOffset));
        return;
    }
    if (m_isDragging != 0) {
        int snappedX = m_orgX + (x - m_startGlobalX);
        int snappedY = m_orgY + (y - m_startGlobalY);
        g_windowMgr.SnapWindowToNearby(this, &snappedX, &snappedY);
        Move(snappedX, snappedY);
        return;
    }

    const bool hover = (m_actionButton != ActionButton::None) && IsPointInRect(GetActionRect(), x, y);
    if (m_hoverAction != hover) {
        m_hoverAction = hover;
        Invalidate();
    }
}

void UISayDialogWnd::OnLBtnUp(int x, int y)
{
    if (m_show == 0) {
        return;
    }

    if (m_scrollDragging) {
        CancelPointerCapture();
        return;
    }

    if (m_isDragging != 0) {
        StopDragging();
        return;
    }

    if (!m_pressAction) {
        return;
    }

    const bool clicked = (m_actionButton != ActionButton::None) && IsPointInRect(GetActionRect(), x, y);
    m_pressAction = false;
    m_hoverAction = clicked;
    Invalidate();
    if (!clicked || m_npcId == 0) {
        return;
    }

    SubmitAction();
}

void UISayDialogWnd::SubmitAction()
{
    if (m_actionButton == ActionButton::Next) {
        if (g_modeMgr.SendMsg(CGameMode::GameMsg_RequestNpcNext, m_npcId, 0, 0) != 0) {
            m_clearOnNextText = true;
            ClearAction();
            PlayUiButtonSound();
        }
        return;
    }

    if (g_modeMgr.SendMsg(CGameMode::GameMsg_RequestNpcCloseDialog, m_npcId, 0, 0) != 0) {
        PlayUiButtonSound();
        g_windowMgr.CloseNpcDialogWindows();
    }
}
