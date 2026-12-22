#include "UINpcMenuWnd.h"
#include "UIStylist.h"
#include "UIRefine.h"
#include "DebugLog.h"

#include "NpcDialogColoredText.h"
#include "render/DC.h"
#include "UIWindowMgr.h"
#include "gamemode/GameMode.h"
#include "gamemode/Mode.h"
#include "main/WinMain.h"
#include "qtui/QtUiRuntime.h"

#include <windows.h>

#if RO_ENABLE_QT6_UI
#include <QFont>
#include <QFontMetrics>
#include <QImage>
#include <QPainter>
#include <QString>
#endif

namespace {

constexpr int kMenuWidth = 250;
constexpr int kMenuHeight = 164;
constexpr int kBorder = 1;
constexpr int kPadding = 10;
constexpr int kOptionHeight = 18;
constexpr int kOptionsToButtonsGap = 14;
constexpr int kButtonWidth = 68;
constexpr int kButtonHeight = 22;
constexpr int kCornerRadius = 10;

int GetNpcMenuHeightForOptionCount(int optionCount)
{
    const int safeOptionCount = (std::max)(0, optionCount);
    return kPadding + safeOptionCount * kOptionHeight + kOptionsToButtonsGap + kButtonHeight + kPadding;
}

HFONT GetNpcMenuFont()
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
QFont BuildNpcMenuFontFromHdc(HDC hdc)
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

void DrawNpcMenuText(HDC hdc, const RECT& rect, const char* text, COLORREF color, Qt::Alignment alignment)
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
    painter.setFont(BuildNpcMenuFontFromHdc(hdc));
    painter.setPen(QColor(GetRValue(color), GetGValue(color), GetBValue(color)));
    painter.drawText(QRect(0, 0, width, height), alignment | Qt::TextSingleLine, label);
    AlphaBlendArgbToHdc(hdc, rect.left, rect.top, width, height, pixels.data(), width, height);
}
#endif

} // namespace

UINpcMenuWnd::UINpcMenuWnd()
    : m_npcId(0),
      m_selectedIndex(0),
      m_hoverIndex(-1),
      m_pressedTarget(ClickTarget::None)
{
    Create(kMenuWidth, kMenuHeight);
    int defaultX = 195;
    int defaultY = 215;
    LoadUiWindowPlacement("NpcMenuDialog", &defaultX, &defaultY);
    g_windowMgr.ClampWindowToClient(&defaultX, &defaultY, m_w, m_h);
    UIWindow::Move(defaultX, defaultY);
    UIWindow::SetShow(0);
}

UINpcMenuWnd::~UINpcMenuWnd() = default;

void UINpcMenuWnd::SetShow(int show)
{
    UIWindow::SetShow(show);
    if (show == 0) {
        m_isDragging = 0;
        m_hoverIndex = -1;
        m_pressedTarget = ClickTarget::None;
    }
}

void UINpcMenuWnd::Move(int x, int y)
{
    g_windowMgr.ClampWindowToClient(&x, &y, m_w, m_h);
    UIWindow::Move(x, y);
}

void UINpcMenuWnd::StoreInfo()
{
#if RO_ENABLE_QT6_UI
    if (m_refine) {
        SaveUiWindowPlacement("Blacksmith", m_x, m_y);
        return;
    }
    if (m_stylist) {
        SaveUiWindowPlacement("Stylist", m_x, m_y);
        return;
    }
#endif
    SaveUiWindowPlacement("NpcMenuDialog", m_x, m_y);
}

u32 UINpcMenuWnd::GetNpcId() const
{
    return m_npcId;
}

const std::vector<std::string>& UINpcMenuWnd::GetOptions() const
{
    return m_options;
}

int UINpcMenuWnd::GetSelectedIndex() const
{
    return m_selectedIndex;
}

int UINpcMenuWnd::GetHoverIndex() const
{
    return m_hoverIndex;
}

bool UINpcMenuWnd::IsOkPressed() const
{
    return m_pressedTarget == ClickTarget::Ok;
}

bool UINpcMenuWnd::IsCancelPressed() const
{
    return m_pressedTarget == ClickTarget::Cancel;
}

bool UINpcMenuWnd::GetOkRectForQt(RECT* outRect) const
{
    if (!outRect) {
        return false;
    }
    *outRect = GetOkRect();
    return true;
}

bool UINpcMenuWnd::GetCancelRectForQt(RECT* outRect) const
{
    if (!outRect) {
        return false;
    }
    *outRect = GetCancelRect();
    return true;
}

RECT UINpcMenuWnd::GetOptionRect(int index) const
{
    return MakeRect(m_x + kPadding,
        m_y + kPadding + index * kOptionHeight,
        m_w - kPadding * 2,
        kOptionHeight);
}

RECT UINpcMenuWnd::GetOkRect() const
{
    return MakeRect(m_x + m_w - kPadding - kButtonWidth * 2 - 8,
        m_y + m_h - kPadding - kButtonHeight,
        kButtonWidth,
        kButtonHeight);
}

RECT UINpcMenuWnd::GetCancelRect() const
{
    return MakeRect(m_x + m_w - kPadding - kButtonWidth,
        m_y + m_h - kPadding - kButtonHeight,
        kButtonWidth,
        kButtonHeight);
}

bool UINpcMenuWnd::IsPointInRect(const RECT& rect, int x, int y) const
{
    return x >= rect.left && x < rect.right && y >= rect.top && y < rect.bottom;
}

void UINpcMenuWnd::StartDragging(int x, int y)
{
    m_isDragging = 1;
    m_startGlobalX = x;
    m_startGlobalY = y;
    m_orgX = m_x;
    m_orgY = m_y;
}

void UINpcMenuWnd::StopDragging()
{
    if (m_isDragging == 0) {
        return;
    }
    m_isDragging = 0;
    StoreInfo();
}

void UINpcMenuWnd::DrawButton(HDC hdc, const RECT& rect, const char* label, bool hovered, bool pressed) const
{
    FillSolidRect(hdc, rect, pressed ? RGB(196, 196, 196) : (hovered ? RGB(228, 228, 228) : RGB(240, 240, 240)));
    DrawRectOutline(hdc, rect, RGB(110, 110, 110));
    RECT textRect = rect;
    SetBkMode(hdc, TRANSPARENT);
    SetTextColor(hdc, RGB(0, 0, 0));
#if RO_ENABLE_QT6_UI
    DrawNpcMenuText(hdc, textRect, label, RGB(0, 0, 0), Qt::AlignCenter | Qt::AlignVCenter);
#else
    DrawTextA(hdc, label, -1, &textRect, DT_CENTER | DT_VCENTER | DT_SINGLELINE);
#endif
}

void UINpcMenuWnd::OnDraw()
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

    RECT outer = MakeRect(m_x, m_y, m_w, m_h);
    RECT inner = MakeRect(m_x + kBorder, m_y + kBorder, m_w - 2 * kBorder, m_h - 2 * kBorder);
    FillRoundedRect(hdc, outer, RGB(130, 130, 130), RGB(130, 130, 130), kCornerRadius);
    FillRoundedRect(hdc, inner, RGB(248, 248, 248), RGB(224, 224, 224), kCornerRadius - 2);

    HFONT oldFont = static_cast<HFONT>(SelectObject(hdc, GetNpcMenuFont()));
    SetBkMode(hdc, TRANSPARENT);
    for (size_t index = 0; index < m_options.size(); ++index) {
        const RECT rowRect = GetOptionRect(static_cast<int>(index));
        const bool selected = static_cast<int>(index) == m_selectedIndex;
        const bool hovered = static_cast<int>(index) == m_hoverIndex;
        if (selected || hovered) {
            FillSolidRect(hdc, rowRect, selected ? RGB(209, 224, 244) : RGB(232, 239, 248));
            DrawRectOutline(hdc, rowRect, RGB(160, 180, 205));
        }

        RECT textRect = rowRect;
        textRect.left += 4;
        textRect.right -= 4;
        DrawNpcMenuOptionColoredText(hdc, textRect, m_options[index]);
    }

    const bool okPressed = m_pressedTarget == ClickTarget::Ok;
    const bool cancelPressed = m_pressedTarget == ClickTarget::Cancel;
    DrawButton(hdc, GetOkRect(), "OK", false, okPressed);
    DrawButton(hdc, GetCancelRect(), "Cancel", false, cancelPressed);

    SelectObject(hdc, oldFont);
    ReleaseDrawTarget(hdc);
}

void UINpcMenuWnd::SetMenu(u32 npcId, const std::vector<std::string>& options)
{
#if RO_ENABLE_QT6_UI
    if (m_stylist && m_refreshing && m_npcId == npcId && m_options == options) {
        // Only resume the saved appearance for an identical server offer.
        m_refreshing = false;
        m_stylist->waiting = false;
        m_stylist->model["waiting"] = false;
        m_openTick = GetTickCount();
        StyleAction(UIStylist::Apply);
        return;
    }
    if (IsQtUiRuntimeEnabled() && options.size() == 2 && options[1].rfind("OM-Forge-v1 ",0) == 0) {
        auto forge = std::make_unique<UIRefine>();
        const bool same = m_refine && m_npcId == npcId;
        if (forge->load(options, same ? m_refine->selectedSlot() : 0)) {
            if (!same) {
                if (m_stylist || m_refine) HideMenu();
                m_menuX = m_x;
                m_menuY = m_y;
                Resize(UIRefine::width, UIRefine::height);
                const RECT client = g_windowMgr.GetChatClientRect();
                int x = (client.right-m_w)/2, y = (client.bottom-m_h)/2;
                LoadUiWindowPlacement("Blacksmith", &x, &y);
                Move(x,y);
            } else if (m_refine->phase == UIRefine::Reopening) {
                forge->model["message"] = "Prices refreshed. Review before upgrading.";
            }
            m_npcId = npcId;
            m_options = options;
            m_refine = std::move(forge);
            m_openTick = GetTickCount();
            m_hoverIndex = -1;
            SetShow(1);
            Invalidate();
            return;
        }
    }
    if (m_stylist || m_refine) HideMenu();
#endif
    m_npcId = npcId;
    m_options = options;
    m_selectedIndex = m_options.empty() ? -1 : 0;
    m_hoverIndex = -1;
    m_pressedTarget = ClickTarget::None;
#if RO_ENABLE_QT6_UI
    if (IsQtUiRuntimeEnabled() && options.size() == 4 && options.back().rfind("OM-Stylist-v1 ", 0) == 0) {
        auto editor = std::make_unique<UIStylist>();
        if (editor->open(options)) {
            m_menuX = m_x;
            m_menuY = m_y;
            m_stylist = std::move(editor);
            m_openTick = GetTickCount();
            Resize(UIStylist::width, UIStylist::height);
            const RECT client = g_windowMgr.GetChatClientRect();
            int x = (client.right - m_w)/2, y = (client.bottom - m_h)/2;
            LoadUiWindowPlacement("Stylist", &x, &y);
            Move(x,y);
            SetShow(1);
            Invalidate();
            return;
        }
    }
#endif
    Resize(kMenuWidth, GetNpcMenuHeightForOptionCount(static_cast<int>(m_options.size())));
    Move(m_x, m_y);
    SetShow(1);
    Invalidate();
}

void UINpcMenuWnd::HideMenu()
{
#if RO_ENABLE_QT6_UI
    if (m_stylist || m_refine) {
        m_refine.reset();
        m_refreshing = false;
        m_stylist.reset();
        Resize(kMenuWidth, kMenuHeight);
        Move(m_menuX, m_menuY);
    }
#endif
    m_npcId = 0;
    m_options.clear();
    m_selectedIndex = -1;
    m_hoverIndex = -1;
    m_pressedTarget = ClickTarget::None;
    SetShow(0);
}

#if RO_ENABLE_QT6_UI
bool UINpcMenuWnd::WaitingForRefine(u32 npcId) const
{
    return npcId && m_show && m_npcId == npcId && m_refine && m_refine->phase == UIRefine::Prompt;
}

void UINpcMenuWnd::CloseRefine()
{
    if (m_refine->phase == UIRefine::Prompt)
        g_modeMgr.SendMsg(CGameMode::GameMsg_RequestNpcInputNumber,m_npcId,0,0);
    else
        g_modeMgr.SendMsg(CGameMode::GameMsg_RequestNpcSelectMenu,m_npcId,0xff,0);
    if (auto* mode = g_modeMgr.GetCurrentGameMode()) {
        mode->ReleaseNpcConversationLock();
        mode->m_lastNaid = 0;
    }
    g_windowMgr.CloseNpcDialogWindows();
}

void UINpcMenuWnd::RefineAction(int action)
{
    if (m_refine->phase != UIRefine::Ready) return;
    if (action == UIRefine::Close) {
        CloseRefine();
        return;
    }
    const int request = m_refine->activate(action);
    if (request) {
        m_applyTick = GetTickCount();
        // Never replay a paid request after expiry. Obtain a fresh quote.
        if (u32(m_applyTick - m_openTick) >= 50000) {
            if (!g_modeMgr.SendMsg(CGameMode::GameMsg_RequestNpcSelectMenu,m_npcId,0xff,0)) return;
            if (!g_modeMgr.SendMsg(CGameMode::GameMsg_RequestNpcContact,m_npcId,0,0)) {
                g_windowMgr.CloseNpcDialogWindows();
                return;
            }
            m_refine->wait(UIRefine::Reopening);
        } else if (g_modeMgr.SendMsg(CGameMode::GameMsg_RequestNpcSelectMenu,m_npcId,2,0)) {
            m_refine->request = request;
            m_refine->wait(UIRefine::Prompt);
        }
    }
    Invalidate();
}

bool UINpcMenuWnd::SubmitRefineInput(u32 npcId)
{
    if (!WaitingForRefine(npcId)) return false;
    if (g_modeMgr.SendMsg(CGameMode::GameMsg_RequestNpcInputNumber,npcId,m_refine->request,0)) {
        m_refine->wait(UIRefine::Result);
        m_applyTick = GetTickCount();
    } else {
        CloseRefine();
        g_windowMgr.PushChatEvent("Could not send the upgrade request.", 0xFFFFCC00, 0);
    }
    return true;
}

void UINpcMenuWnd::StyleAction(int action)
{
    if (!m_stylist) return;
    if (m_stylist->waiting) {
        if (action == UIStylist::Cancel) FinishStylist(true);
        return;
    }
    if (action == UIStylist::Cancel) {
        SubmitSelection(0xFF);
        return;
    }
    if (action == UIStylist::Apply) {
        if (!m_stylist->changed()) return;
        // rAthena can silently expire a select() without mes after 60s.
        // Renew on demand, leaving the server's idle protection intact.
        m_applyTick = GetTickCount();
        const u32 age = m_applyTick - m_openTick;
        if (age >= 50000) {
            if (!g_modeMgr.SendMsg(CGameMode::GameMsg_RequestNpcSelectMenu, m_npcId, 0xff, 0)) return;
            if (!g_modeMgr.SendMsg(CGameMode::GameMsg_RequestNpcContact, m_npcId, 0, 0)) {
                g_windowMgr.CloseNpcDialogWindows();
                return;
            }
            m_refreshing = true;
        } else if (!g_modeMgr.SendMsg(CGameMode::GameMsg_RequestNpcSelectMenu, m_npcId, 4, 0)) {
            return;
        }
        DbgAlways("[Stylist] apply npc=%u age=%u refresh=%d\n", m_npcId, age, int(m_refreshing));
        m_stylist->waiting = true;
        m_stylist->model["waiting"] = true;
    } else {
        m_stylist->activate(action);
    }
    Invalidate();
}

bool UINpcMenuWnd::WaitingForStylist(u32 npcId) const
{
    return npcId && m_show && m_npcId == npcId && m_stylist && m_stylist->waiting && !m_refreshing;
}

void UINpcMenuWnd::OnProcess()
{
    UIFrameWnd::OnProcess();
    if (m_refine && m_refine->phase != UIRefine::Ready && u32(GetTickCount()-m_applyTick) >= 8000) {
        DbgAlways("[Blacksmith] timeout npc=%u phase=%d request=%d\n", m_npcId, int(m_refine->phase), m_refine->request);
        CloseRefine();
        g_windowMgr.PushChatEvent("No reply from the blacksmith. Check your gear before retrying.", 0xFFFFCC00, 0);
    }
    if (m_stylist && m_stylist->waiting && u32(GetTickCount() - m_applyTick) >= 8000) {
        DbgAlways("[Stylist] reply timed out npc=%u\n", m_npcId);
        FinishStylist(true);
        g_windowMgr.PushChatEvent("The Stylist did not respond. Please talk to the Stylist again.", 0xFFFFCC00, 0);
    }
}

bool UINpcMenuWnd::SubmitStylistInput(u32 npcId)
{
    if (!WaitingForStylist(npcId)) return false;
    FinishStylist(false);
    return true;
}

void UINpcMenuWnd::FinishStylist(bool cancel)
{
    if (m_refreshing) {
        g_modeMgr.SendMsg(CGameMode::GameMsg_RequestNpcSelectMenu, m_npcId, 0xff, 0);
        g_windowMgr.CloseNpcDialogWindows();
        return;
    }
    // Choice 4 has already been sent. The script now expects a number,
    // with zero reserved for ending the edit without any setlook calls.
    const int value = cancel ? 0 : m_stylist->packed();
    const bool sent = g_modeMgr.SendMsg(CGameMode::GameMsg_RequestNpcInputNumber, m_npcId, value, 0) != 0;
    DbgAlways("[Stylist] npc=%u input=%d sent=%d elapsed=%u ms\n",
        m_npcId, value, int(sent), u32(GetTickCount() - m_applyTick));
    if (!sent && !cancel) {
        g_windowMgr.PushChatEvent("Could not send your style. Please talk to the Stylist again.", 0xFFFFCC00, 0);
    }
    // The script ends without a message window. Appearance updates come
    // through the normal server look packets, never from the preview.
    if (auto* mode = g_modeMgr.GetCurrentGameMode()) {
        mode->ReleaseNpcConversationLock();
        mode->m_lastNaid = 0;
    }
    g_windowMgr.CloseNpcDialogWindows();
}
#endif

u8 UINpcMenuWnd::GetSelectedChoice() const
{
    if (m_selectedIndex < 0 || m_selectedIndex >= static_cast<int>(m_options.size())) {
        return 0;
    }

    return static_cast<u8>(m_selectedIndex + 1);
}

void UINpcMenuWnd::SubmitSelection(u8 choice)
{
    if (m_npcId == 0 || choice == 0) {
        return;
    }
    const u32 npcId = m_npcId;
    if (g_modeMgr.SendMsg(CGameMode::GameMsg_RequestNpcSelectMenu, npcId, choice, 0) == 0) {
        return;
    }
    if (choice == 0xFF) {
        g_windowMgr.CloseNpcDialogWindows();
    } else {
        HideMenu();
    }
}

msgresult_t UINpcMenuWnd::SendMsg(UIWindow* sender, int msg, msgparam_t wparam, msgparam_t lparam, msgparam_t extra)
{
    if (msg != 18 && msg != 19) {
        return UIFrameWnd::SendMsg(sender, msg, wparam, lparam, extra);
    }
#if RO_ENABLE_QT6_UI
    if (m_refine) {
        RefineAction(msg == 18 ? UIRefine::Prev : UIRefine::Next);
        return 0;
    }
    if (m_stylist) {
        StyleAction(msg == 18 ? UIStylist::Prev : UIStylist::Next);
        return 0;
    }
#endif
    const int next = msg == 18 ? (std::max)(0, m_selectedIndex - 1)
        : (std::min)(static_cast<int>(m_options.size()) - 1, m_selectedIndex + 1);
    if (!m_options.empty() && (msg == 19 || m_selectedIndex > 0) && next != m_selectedIndex) {
        m_selectedIndex = next;
        Invalidate();
    }
    return 0;
}

bool UINpcMenuWnd::HandleKeyDown(int virtualKey)
{
    if (m_show == 0) {
        return false;
    }

#if RO_ENABLE_QT6_UI
    if (m_refine) {
        if (virtualKey == VK_ESCAPE)
            RefineAction(m_refine->model.value("confirming").toBool() ? UIRefine::Back : UIRefine::Close);
        if (virtualKey == VK_UP) RefineAction(UIRefine::Prev);
        if (virtualKey == VK_DOWN) RefineAction(UIRefine::Next);
        return true;
    }
    if (m_stylist) {
        if (virtualKey == VK_ESCAPE) StyleAction(UIStylist::Cancel);
        if (virtualKey == VK_RETURN) StyleAction(UIStylist::Apply);
        if (virtualKey == VK_UP) StyleAction(UIStylist::Prev);
        if (virtualKey == VK_DOWN) StyleAction(UIStylist::Next);
        return true;
    }
#endif
    switch (virtualKey) {
    case VK_UP:
        if (!m_options.empty()) {
            m_selectedIndex = (m_selectedIndex <= 0) ? static_cast<int>(m_options.size() - 1) : (m_selectedIndex - 1);
            Invalidate();
        }
        break;

    case VK_DOWN:
        if (!m_options.empty()) {
            m_selectedIndex = (m_selectedIndex + 1) % static_cast<int>(m_options.size());
            Invalidate();
        }
        break;

    case VK_RETURN:
        if (m_selectedIndex >= 0 && m_selectedIndex < static_cast<int>(m_options.size())) {
            SubmitSelection(GetSelectedChoice());
        }
        break;

    case VK_ESCAPE:
        SubmitSelection(0xFF);
        break;

    default:
        break;
    }

    return true;
}

void UINpcMenuWnd::OnLBtnDown(int x, int y)
{
    if (m_show == 0) {
        return;
    }

#if RO_ENABLE_QT6_UI
    if (m_stylist || m_refine) {
        int& pressed = m_refine ? m_refine->pressed : m_stylist->pressed;
        pressed = m_refine ? m_refine->hit(x-m_x,y-m_y) : m_stylist->hit(x-m_x,y-m_y);
        if (!pressed && y < m_y+33) StartDragging(x,y);
        Invalidate();
        return;
    }
#endif
    if (IsPointInRect(GetOkRect(), x, y)) {
        m_pressedTarget = ClickTarget::Ok;
        Invalidate();
        return;
    }
    if (IsPointInRect(GetCancelRect(), x, y)) {
        m_pressedTarget = ClickTarget::Cancel;
        Invalidate();
        return;
    }

    for (size_t index = 0; index < m_options.size(); ++index) {
        if (IsPointInRect(GetOptionRect(static_cast<int>(index)), x, y)) {
            m_selectedIndex = static_cast<int>(index);
            m_pressedTarget = ClickTarget::Option;
            Invalidate();
            return;
        }
    }

    if (IsPointInRect(MakeRect(m_x, m_y, m_w, m_h), x, y)) {
        StartDragging(x, y);
    }
}

void UINpcMenuWnd::OnMouseMove(int x, int y)
{
    if (m_isDragging != 0) {
        int snappedX = m_orgX + (x - m_startGlobalX);
        int snappedY = m_orgY + (y - m_startGlobalY);
        g_windowMgr.SnapWindowToNearby(this, &snappedX, &snappedY);
        Move(snappedX, snappedY);
        return;
    }

#if RO_ENABLE_QT6_UI
    if (m_stylist || m_refine) {
        const int hit = m_refine ? m_refine->hit(x-m_x,y-m_y) : m_stylist->hit(x-m_x,y-m_y);
        if (hit != m_hoverIndex) { m_hoverIndex = hit; Invalidate(); }
        return;
    }
#endif
    int hoverIndex = -1;
    for (size_t index = 0; index < m_options.size(); ++index) {
        if (IsPointInRect(GetOptionRect(static_cast<int>(index)), x, y)) {
            hoverIndex = static_cast<int>(index);
            break;
        }
    }
    if (m_hoverIndex != hoverIndex) {
        m_hoverIndex = hoverIndex;
        Invalidate();
    }
}

void UINpcMenuWnd::OnLBtnUp(int x, int y)
{
    if (m_show == 0) {
        return;
    }

    if (m_isDragging != 0) {
        StopDragging();
        return;
    }

#if RO_ENABLE_QT6_UI
    if (m_refine) {
        const int action = m_refine->pressed;
        m_refine->pressed = 0;
        if (action && action == m_refine->hit(x-m_x,y-m_y)) RefineAction(action);
        Invalidate();
        return;
    }
    if (m_stylist) {
        const int action = m_stylist->pressed;
        m_stylist->pressed = 0;
        if (action && action == m_stylist->hit(x-m_x,y-m_y)) StyleAction(action);
        Invalidate();
        return;
    }
#endif
    const ClickTarget pressedTarget = m_pressedTarget;
    m_pressedTarget = ClickTarget::None;
    Invalidate();
    if (pressedTarget == ClickTarget::None) {
        return;
    }

    if (pressedTarget == ClickTarget::Ok && IsPointInRect(GetOkRect(), x, y)) {
        if (m_selectedIndex >= 0 && m_selectedIndex < static_cast<int>(m_options.size())) {
            SubmitSelection(GetSelectedChoice());
        }
        return;
    }

    if (pressedTarget == ClickTarget::Cancel && IsPointInRect(GetCancelRect(), x, y)) {
        SubmitSelection(0xFF);
        return;
    }

    if (pressedTarget == ClickTarget::Option) {
        for (size_t index = 0; index < m_options.size(); ++index) {
            if (IsPointInRect(GetOptionRect(static_cast<int>(index)), x, y)) {
                m_selectedIndex = static_cast<int>(index);
                Invalidate();
                return;
            }
        }
    }
}
