#include "UINpcInputWnd.h"

#include "render/DC.h"
#include "UIWindow.h"
#include "UIWindowMgr.h"
#include "gamemode/GameMode.h"
#include "gamemode/Mode.h"
#include "main/WinMain.h"
#include "qtui/QtUiRuntime.h"
#include "session/Session.h"

#include <windows.h>

#if RO_ENABLE_QT6_UI
#include <QFont>
#include <QFontMetrics>
#include <QImage>
#include <QPainter>
#include <QString>
#endif

#include <cstdlib>
#include <cstring>

namespace {

class NpcPromptEditor final : public UIEditCtrl {
public:
    explicit NpcPromptEditor(UINpcInputWnd& owner) : m_owner(owner) {}

    void Invalidate() override
    {
        UIEditCtrl::Invalidate();
        // Qt draws the field itself, so its native editor is outside the window
        // tree and cannot propagate edits to the cached overlay via m_parent.
        if (!m_parent) {
            m_owner.Invalidate();
        }
    }

    void ResetDraft(bool numberPrompt, bool utf8Text)
    {
        SetText(numberPrompt ? "0" : "");
        m_defaultSelected = numberPrompt;
        m_utf8Text = utf8Text;
        m_highSurrogate = 0;
    }

    void SetShopDefault(const char* value)
    {
        SetText(value);
        m_defaultSelected = true;
    }

    void OnUtf16Character(char16_t character)
    {
        if (character >= 0xd800 && character <= 0xdbff) {
            m_highSurrogate = character;
            return;
        }
        const char16_t highSurrogate = m_highSurrogate;
        m_highSurrogate = 0;
        if (character == '\b') {
            OnChar('\b');
            return;
        }
        if (character < 0x20 || character == 0x7f) return;

        const bool isLowSurrogate = character >= 0xdc00 && character <= 0xdfff;
        if (isLowSurrogate && highSurrogate == 0) return;
        const char32_t codePoint = isLowSurrogate
            ? 0x10000u + ((static_cast<char32_t>(highSurrogate) - 0xd800u) << 10)
                + (static_cast<char32_t>(character) - 0xdc00u)
            : character;
        char bytes[4];
        const int count = codePoint < 0x80 ? 1 : codePoint < 0x800 ? 2 : codePoint < 0x10000 ? 3 : 4;
        if (count == 1) {
            bytes[0] = static_cast<char>(codePoint);
        } else {
            constexpr unsigned prefixes[]{0, 0, 0xc0, 0xe0, 0xf0};
            bytes[0] = static_cast<char>(prefixes[count] | (codePoint >> (6 * (count - 1))));
            for (int shift = 6 * (count - 2), index = 1; shift >= 0; shift -= 6, ++index)
                bytes[index] = static_cast<char>(0x80 | ((codePoint >> shift) & 0x3f));
        }
        InsertText(std::string_view(bytes, static_cast<std::size_t>(count)));
    }

    void OnChar(char c) override
    {
        if (c == '\b' || static_cast<unsigned char>(c) >= 0x20u) {
            ReplaceDefault();
        }
        UIEditCtrl::OnChar(c);
    }

    void OnKeyDown(int virtualKey) override
    {
        if (virtualKey == VK_BACK) {
            OnChar('\b');
            return;
        }
        if (virtualKey == VK_DELETE) {
            ReplaceDefault();
        } else if (virtualKey == VK_LEFT || virtualKey == VK_RIGHT || virtualKey == VK_HOME || virtualKey == VK_END) {
            m_defaultSelected = false;
        }
        UIEditCtrl::OnKeyDown(virtualKey);
    }

    void OnLBtnDown(int x, int y) override
    {
        if (!m_owner.IsGameNumberPromptFor(CGameMode::GameMsg_RequestShopAdjustDeal))
            m_defaultSelected = false;
        UIEditCtrl::OnLBtnDown(x, y);
    }

private:
    void ReplaceDefault()
    {
        if (m_defaultSelected) SetText("");
        m_defaultSelected = false;
    }

    UINpcInputWnd& m_owner;
    bool m_defaultSelected = false;
    char16_t m_highSurrogate = 0;
};

constexpr int kInputWidth = 250;
constexpr int kInputHeight = 96;
constexpr int kBorder = 1;
constexpr int kPadding = 10;
constexpr int kEditHeight = 22;
constexpr int kButtonWidth = 68;
constexpr int kButtonHeight = 22;
constexpr int kCornerRadius = 10;

HFONT GetNpcInputFont()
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
QFont BuildNpcInputFontFromHdc(HDC hdc)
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

void DrawNpcInputText(HDC hdc, const RECT& rect, const char* text, COLORREF color, Qt::Alignment alignment)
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
    painter.setFont(BuildNpcInputFontFromHdc(hdc));
    painter.setPen(QColor(GetRValue(color), GetGValue(color), GetBValue(color)));
    painter.drawText(QRect(0, 0, width, height), alignment | Qt::TextSingleLine, label);
    AlphaBlendArgbToHdc(hdc, rect.left, rect.top, width, height, pixels.data(), width, height);
}
#endif

} // namespace

UINpcInputWnd::UINpcInputWnd()
    : m_npcId(0),
      m_mode(InputMode::String),
      m_editCtrl(new NpcPromptEditor(*this)),
    m_pressedTarget(ClickTarget::None),
    m_submitAction(SubmitAction::None),
    m_submitGameMessage(0),
    m_submitWparam(0),
    m_maxNumberValue(0),
    m_dialogLabel("Enter text")
{
    Create(kInputWidth, kInputHeight);
    m_editCtrl->Create(m_w - kPadding * 2, kEditHeight);
    m_editCtrl->m_id = 1;
    if (!IsQtUiRuntimeEnabled()) {
        AddChild(m_editCtrl);
    }

    int defaultX = 195;
    int defaultY = 250;
    LoadUiWindowPlacement("NpcInputDialog", &defaultX, &defaultY);
    g_windowMgr.ClampWindowToClient(&defaultX, &defaultY, m_w, m_h);
    UIWindow::Move(defaultX, defaultY);
    LayoutControls();
    UIWindow::SetShow(0);
}

UINpcInputWnd::~UINpcInputWnd()
{
    if (g_windowMgr.m_editWindow == m_editCtrl) {
        g_windowMgr.m_editWindow = nullptr;
    }
    if (m_editCtrl && m_editCtrl->m_parent != this) {
        delete m_editCtrl;
        m_editCtrl = nullptr;
    }
}

void UINpcInputWnd::SetShow(int show)
{
    UIWindow::SetShow(show);
    m_editCtrl->SetShow(show);
    if (show == 0) {
        m_isDragging = 0;
        m_pressedTarget = ClickTarget::None;
    }
}

void UINpcInputWnd::Move(int x, int y)
{
    g_windowMgr.ClampWindowToClient(&x, &y, m_w, m_h);
    UIWindow::Move(x, y);
    LayoutControls();
}

void UINpcInputWnd::StoreInfo()
{
    SaveUiWindowPlacement("NpcInputDialog", m_x, m_y);
}

UIEditCtrl* UINpcInputWnd::GetEditCtrl() const
{
    return m_editCtrl;
}

u32 UINpcInputWnd::GetNpcId() const
{
    return m_npcId;
}

UINpcInputWnd::InputMode UINpcInputWnd::GetInputMode() const
{
    return m_mode;
}

const char* UINpcInputWnd::GetInputText() const
{
    return m_editCtrl ? m_editCtrl->GetText() : "";
}

const char* UINpcInputWnd::GetDialogLabel() const
{
    return m_dialogLabel.empty() ? "" : m_dialogLabel.c_str();
}

const char* UINpcInputWnd::GetInputPlaceholder() const
{
    return m_inputPlaceholder.empty() ? "" : m_inputPlaceholder.c_str();
}

bool UINpcInputWnd::IsOkPressed() const
{
    return m_pressedTarget == ClickTarget::Ok;
}

bool UINpcInputWnd::IsCancelPressed() const
{
    return m_pressedTarget == ClickTarget::Cancel;
}

bool UINpcInputWnd::GetOkRectForQt(RECT* outRect) const
{
    if (!outRect) {
        return false;
    }
    *outRect = GetOkRect();
    return true;
}

bool UINpcInputWnd::GetCancelRectForQt(RECT* outRect) const
{
    if (!outRect) {
        return false;
    }
    *outRect = GetCancelRect();
    return true;
}

void UINpcInputWnd::LayoutControls()
{
    if (!m_editCtrl) {
        return;
    }
    m_editCtrl->Move(m_x + kPadding, m_y + kPadding + 16);
    m_editCtrl->Resize(m_w - kPadding * 2, kEditHeight);
}

RECT UINpcInputWnd::GetOkRect() const
{
    return MakeRect(m_x + m_w - kPadding - kButtonWidth * 2 - 8,
        m_y + m_h - kPadding - kButtonHeight,
        kButtonWidth,
        kButtonHeight);
}

RECT UINpcInputWnd::GetCancelRect() const
{
    return MakeRect(m_x + m_w - kPadding - kButtonWidth,
        m_y + m_h - kPadding - kButtonHeight,
        kButtonWidth,
        kButtonHeight);
}

bool UINpcInputWnd::IsPointInRect(const RECT& rect, int x, int y) const
{
    return x >= rect.left && x < rect.right && y >= rect.top && y < rect.bottom;
}

void UINpcInputWnd::StartDragging(int x, int y)
{
    m_isDragging = 1;
    m_startGlobalX = x;
    m_startGlobalY = y;
    m_orgX = m_x;
    m_orgY = m_y;
}

void UINpcInputWnd::StopDragging()
{
    if (m_isDragging == 0) {
        return;
    }
    m_isDragging = 0;
    StoreInfo();
}

void UINpcInputWnd::DrawButton(HDC hdc, const RECT& rect, const char* label, bool pressed) const
{
    FillSolidRect(hdc, rect, pressed ? RGB(196, 196, 196) : RGB(240, 240, 240));
    DrawRectOutline(hdc, rect, RGB(110, 110, 110));
    RECT textRect = rect;
    SetBkMode(hdc, TRANSPARENT);
    SetTextColor(hdc, RGB(0, 0, 0));
#if RO_ENABLE_QT6_UI
    DrawNpcInputText(hdc, textRect, label, RGB(0, 0, 0), Qt::AlignCenter | Qt::AlignVCenter);
#else
    DrawTextA(hdc, label, -1, &textRect, DT_CENTER | DT_VCENTER | DT_SINGLELINE);
#endif
}

void UINpcInputWnd::OnDraw()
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

    HFONT oldFont = static_cast<HFONT>(SelectObject(hdc, GetNpcInputFont()));
    RECT labelRect = MakeRect(m_x + kPadding, m_y + kPadding - 1, m_w - kPadding * 2, 16);
    const char* label = GetDialogLabel();
    SetBkMode(hdc, TRANSPARENT);
    SetTextColor(hdc, RGB(0, 0, 0));
#if RO_ENABLE_QT6_UI
    DrawNpcInputText(hdc, labelRect, label, RGB(0, 0, 0), Qt::AlignLeft | Qt::AlignTop);
#else
    DrawTextA(hdc, label, -1, &labelRect, DT_LEFT | DT_TOP | DT_SINGLELINE);
#endif

    DrawChildrenToHdc(hdc);

    DrawButton(hdc, GetOkRect(), "OK", m_pressedTarget == ClickTarget::Ok);
    DrawButton(hdc, GetCancelRect(), "Cancel", m_pressedTarget == ClickTarget::Cancel);

    SelectObject(hdc, oldFont);
    ReleaseDrawTarget(hdc);
}

void UINpcInputWnd::OpenForMode(u32 npcId, InputMode mode, SubmitAction action, const char* label)
{
    m_npcId = npcId;
    m_mode = mode;
    m_submitAction = action;
    m_submitGameMessage = 0;
    m_submitWparam = 0;
    m_submitExtra = 0;
    m_maxNumberValue = 0;
    m_dialogLabel = label ? label : ((mode == InputMode::Number) ? "Enter a number" : "Enter text");
    m_inputPlaceholder.clear();
    const bool npcNumber = action == SubmitAction::NpcNumber;
    const bool gameAmount = mode == InputMode::Number && !npcNumber;
    m_editCtrl->m_type = gameAmount ? 1 : 0;
    m_editCtrl->m_maxchar = npcNumber ? 12 : gameAmount ? 10 : 0;
    static_cast<NpcPromptEditor*>(m_editCtrl)->ResetDraft(npcNumber, mode == InputMode::String);
    m_editCtrl->m_hasFocus = true;
    m_pressedTarget = ClickTarget::None;
    SetShow(1);
    g_windowMgr.m_editWindow = m_editCtrl;
    Invalidate();
}

void UINpcInputWnd::OpenNumber(u32 npcId)
{
    OpenForMode(npcId, InputMode::Number, SubmitAction::NpcNumber, "Enter a number");
}

void UINpcInputWnd::OpenString(u32 npcId)
{
    OpenForMode(npcId, InputMode::String, SubmitAction::NpcString, "Enter text");
}

void UINpcInputWnd::OnUtf16Character(char16_t character)
{
    if (m_show && m_mode == InputMode::String) {
        static_cast<NpcPromptEditor*>(m_editCtrl)->OnUtf16Character(character);
    }
}

void UINpcInputWnd::OpenGameNumberPrompt(const char* label, int gameMessage, msgparam_t wparam, u32 initialValue,
    u32 maxValue, const char* placeholder, msgparam_t extra, bool allowZero)
{
    OpenForMode(0, InputMode::Number, SubmitAction::GameMessage, label && *label ? label : "Enter amount");
    m_submitGameMessage = gameMessage;
    m_submitWparam = wparam;
    m_submitExtra = extra;
    m_maxNumberValue = maxValue;
    m_allowZero = allowZero;
    m_inputPlaceholder = placeholder ? placeholder : "";

    const bool shopAmount = gameMessage == CGameMode::GameMsg_RequestShopAdjustDeal;
    if (!shopAmount && !m_inputPlaceholder.empty()) {
        m_editCtrl->SetText("");
        return;
    }

    char valueText[32]{};
    const u32 clampedInitialValue = maxValue > 0 ? (std::max)(allowZero ? 0u : 1u, (std::min)(initialValue, maxValue)) : initialValue;
    std::snprintf(valueText, sizeof(valueText), "%u", static_cast<unsigned int>(clampedInitialValue));
    if (shopAmount) static_cast<NpcPromptEditor*>(m_editCtrl)->SetShopDefault(valueText);
    else m_editCtrl->SetText(valueText);
}

void UINpcInputWnd::HideInput()
{
    m_npcId = 0;
    m_submitAction = SubmitAction::None;
    m_submitGameMessage = 0;
    m_submitWparam = 0;
    m_submitExtra = 0;
    m_maxNumberValue = 0;
    m_allowZero = false;
    m_dialogLabel = "Enter text";
    m_inputPlaceholder.clear();
    m_editCtrl->SetText("");
    m_editCtrl->m_hasFocus = false;
    if (g_windowMgr.m_editWindow == m_editCtrl) {
        g_windowMgr.m_editWindow = nullptr;
    }
    SetShow(0);
}

bool UINpcInputWnd::SubmitCurrentText()
{
    const char* text = m_editCtrl->GetText();
    if (!text || *text == '\0') {
        return false;
    }

    if (m_submitAction == SubmitAction::None) {
        return false;
    }

    u32 numericValue = 0;
    if (m_submitAction == SubmitAction::GameMessage) {
        numericValue = std::strtoul(text, nullptr, 10);
        if (numericValue == 0 && !m_allowZero) {
            return false;
        }
        if (m_maxNumberValue > 0) {
            numericValue = (std::min)(numericValue, m_maxNumberValue);
        }
    }

    const u32 npcId = m_npcId;
    const SubmitAction submitAction = m_submitAction;
    const int submitGameMessage = m_submitGameMessage;
    const msgparam_t submitWparam = m_submitWparam;
    const msgparam_t submitExtra = m_submitExtra;
    const std::string textCopy = text;

    bool sent = false;
    if (submitAction == SubmitAction::NpcNumber) {
        // The original atoi accumulates in a 32-bit register. The editor's
        // twelve-byte limit fits in a wide parse, then the wire keeps the low 32 bits.
        const u32 bits = static_cast<u32>(std::strtoll(textCopy.c_str(), nullptr, 10));
        s32 value;
        std::memcpy(&value, &bits, sizeof(value));
        sent = g_modeMgr.SendMsg(CGameMode::GameMsg_RequestNpcInputNumber, npcId, value, 0) != 0;
    } else if (submitAction == SubmitAction::NpcString) {
        sent = g_modeMgr.SendMsg(CGameMode::GameMsg_RequestNpcInputString, npcId, reinterpret_cast<msgparam_t>(textCopy.c_str()), 0) != 0;
    } else if (submitAction == SubmitAction::GameMessage) {
        HideInput();
        PlayUiButtonSound();
        return g_modeMgr.SendMsg(submitGameMessage, submitWparam, static_cast<msgparam_t>(numericValue), submitExtra) != 0;
    }

    if (sent) {
        HideInput();
    }
    return sent;
}

bool UINpcInputWnd::IsGameNumberPromptFor(int gameMessage) const
{
    return m_submitAction == SubmitAction::GameMessage && m_submitGameMessage == gameMessage;
}

void UINpcInputWnd::RefreshInventoryTransferPrompt()
{
    if (!IsGameNumberPromptFor(CGameMode::GameMsg_RequestDropInventoryItem)
        && !IsGameNumberPromptFor(CGameMode::GameMsg_RequestStorageStoreItem)) {
        return;
    }

    const auto* item = g_session.GetInventoryItemByIndex(static_cast<unsigned>(m_submitWparam));
    if (!item || item->GetItemId() != static_cast<u32>(m_submitExtra)) {
        HideInput();
    }
}

void UINpcInputWnd::RefreshStorageTransferPrompt()
{
    if (!IsGameNumberPromptFor(CGameMode::GameMsg_RequestStorageWithdrawItem)
        && !IsGameNumberPromptFor(CGameMode::GameMsg_RequestStorageToCart)) {
        return;
    }

    const auto* item = g_session.GetStorageItemByIndex(static_cast<unsigned>(m_submitWparam));
    if (!g_session.IsStorageOpen() || !item || item->GetItemId() != static_cast<u32>(m_submitExtra)) {
        HideInput();
    }
}

void UINpcInputWnd::CancelInput()
{
    if (m_submitAction == SubmitAction::GameMessage || m_npcId == 0) {
        HideInput();
        PlayUiButtonSound();
        return;
    }

    const u32 npcId = m_npcId;
    if (g_modeMgr.SendMsg(CGameMode::GameMsg_RequestNpcCloseDialog, npcId, 0, 0) != 0) {
        g_windowMgr.CloseNpcDialogWindows();
    }
}

bool UINpcInputWnd::HandleKeyDown(int virtualKey)
{
    if (m_show == 0) {
        return false;
    }

    if (virtualKey == VK_RETURN) {
        SubmitCurrentText();
        return true;
    }
    if (virtualKey == VK_ESCAPE) {
        CancelInput();
        return true;
    }

    // Fall back onto the UIEditCtrl OnKeyDown event
    if (m_editCtrl->m_hasFocus) {
        m_editCtrl->OnKeyDown(virtualKey);
    }

    return true;
}

void UINpcInputWnd::OnLBtnDown(int x, int y)
{
    if (m_show == 0) {
        return;
    }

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

    const RECT editRect = MakeRect(m_x + kPadding, m_y + kPadding + 16, m_w - kPadding * 2, kEditHeight);
    if (IsPointInRect(editRect, x, y)) {
        if (m_editCtrl) {
            m_editCtrl->OnLBtnDown(x, y);
            g_windowMgr.m_editWindow = m_editCtrl;
        }
        return;
    }

    if (IsPointInRect(MakeRect(m_x, m_y, m_w, m_h), x, y)) {
        StartDragging(x, y);
    }
}

void UINpcInputWnd::OnMouseMove(int x, int y)
{
    if (m_isDragging != 0) {
        int snappedX = m_orgX + (x - m_startGlobalX);
        int snappedY = m_orgY + (y - m_startGlobalY);
        g_windowMgr.SnapWindowToNearby(this, &snappedX, &snappedY);
        Move(snappedX, snappedY);
    }
}

void UINpcInputWnd::OnLBtnUp(int x, int y)
{
    if (m_show == 0) {
        return;
    }

    if (m_isDragging != 0) {
        StopDragging();
        return;
    }

    const ClickTarget pressedTarget = m_pressedTarget;
    m_pressedTarget = ClickTarget::None;
    Invalidate();
    if (pressedTarget == ClickTarget::Ok && IsPointInRect(GetOkRect(), x, y)) {
        SubmitCurrentText();
        return;
    }
    if (pressedTarget == ClickTarget::Cancel && IsPointInRect(GetCancelRect(), x, y)) {
        CancelInput();
    }
}
