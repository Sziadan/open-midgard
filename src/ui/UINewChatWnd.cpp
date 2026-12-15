#include "UINewChatWnd.h"
#include "ChatScrollBarUi.h"
#include "ChatText.h"
#include "ChatWindowState.h"
#include "UIChatRoomEntry.h"
#include "UISourceCombo.h"
#include "UiSkin.h"
#include "core/Globals.h"
#include "core/SourceTextCodec.h"
#include "core/UiMessageStrings.h"
#include "session/Session.h"

#include "UIWindowMgr.h"
#include "UiScale.h"
#include "core/SettingsIni.h"
#include "gamemode/GameMode.h"
#include "gamemode/Mode.h"
#include "main/WinMain.h"
#include "qtui/QtUiRuntime.h"
#include "render/DC.h"

#if RO_ENABLE_QT6_UI
#include <QFont>
#include <QFontMetrics>
#include <QImage>
#include <QPainter>
#include <QString>
#endif

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <iomanip>
#include <sstream>
#include <string>
#include <vector>

#include <windows.h>

#if RO_PLATFORM_WINDOWS
#pragma comment(lib, "msimg32.lib")
#endif

namespace {
constexpr int kWhisperComboButton = 159;
constexpr int kDestinationComboButton = 172;
constexpr char kChatWndSection[] = "ChatWnd";
constexpr char kChatFontSizeValue[] = "FontPixelSize";
constexpr char kChatWindowOpacityValue[] = "OpacityPercent";
constexpr char kChatWindowIdleOpacityValue[] = "OpacityPercentIdle";
constexpr char kChatWindowWidthValue[] = "WindowWidth";
constexpr char kChatWindowHeightValue[] = "WindowHeight";
constexpr char kChatActiveTabValue[] = "ActiveTab";
constexpr char kChatTabMaskPrefix[] = "TabMask";

constexpr size_t kMaxChatLines = 50;
constexpr int kChatWindowMargin = 12;
constexpr int kChatDefaultWindowWidth = 600;
constexpr int kChatLineHeight = 14;
constexpr int kChatPanelPadding = 10;
constexpr int kChatMessageGap = 0;
constexpr int kHeaderHeight = 26;
constexpr int kEditorSize = 30;
constexpr int kEditorInset = 6;
constexpr int kComposerHeight = kEditorSize + 2 * kEditorInset;
// Preserve the source history capacity and resize-message units at each step.
constexpr int kSourceChromeHeight = 44;
constexpr int kExtraChrome = kHeaderHeight + kComposerHeight - kSourceChromeHeight;
constexpr int ChatHeight(int state)
{
    return state == 0 ? kComposerHeight : ro::chat::HeightForState(state) + kExtraChrome;
}
constexpr int kChatDefaultWindowHeight = ChatHeight(7);
constexpr int kChatWindowMinWidth = 360;
constexpr int kChatWindowMinHeight = kComposerHeight;

constexpr int kChatResizeBorder = 6;
constexpr int kChatScrollbarWidth = 8;
constexpr int kChatScrollbarGap = 4;
constexpr int kChatTabGap = 6;
constexpr int kChatConfigPanelWidth = 304;
constexpr int kChatConfigPanelHeight = 238;
constexpr int kChatSliderThumbWidth = 14;
constexpr int kChatFontSizeMin = 11;
constexpr int kChatFontSizeMax = 18;
constexpr int kChatFontSizeDefault = 13;
constexpr int kChatWindowOpacityMin = 20;
constexpr int kChatWindowOpacityMax = 100;
constexpr int kChatWindowOpacityDefault = 84;
constexpr int kChatWindowIdleOpacityDefault = 45;
constexpr size_t kMaxWhisperTargetChars = 24;
constexpr size_t kMaxWhisperTargetUtf8Bytes = kMaxWhisperTargetChars * 4;
constexpr size_t kMaxInputChars = 180;
constexpr size_t kMaxInputHistory = 30;
constexpr int kChatWheelScrollLines = 3;
constexpr int kChatTabCount = 4;
constexpr int kChatFilterCount = 7;

enum ChatFilterId {
    ChatFilter_Normal = 0,
    ChatFilter_Player,
    ChatFilter_Whisper,
    ChatFilter_Party,
    ChatFilter_Broadcast,
    ChatFilter_Battlefield,
    ChatFilter_System,
};

enum ChatChannelId {
    ChatChannel_Normal = 0,
    ChatChannel_Player = 1,
    ChatChannel_Whisper = 2,
    ChatChannel_Party = 3,
    ChatChannel_Broadcast = 4,
    ChatChannel_Battlefield = 5,
    ChatChannel_System = 6,
};

enum ChatResizeEdge {
    ChatResizeEdge_None = 0,
    ChatResizeEdge_Left = 1 << 0,
    ChatResizeEdge_Top = 1 << 1,
    ChatResizeEdge_Right = 1 << 2,
    ChatResizeEdge_Bottom = 1 << 3,
};

struct ChatTabPreset {
    const char* label;
    u32 channelMask;
};

constexpr u32 ChatChannelBit(int channel)
{
    return channel >= 0 && channel < 32 ? (1u << channel) : 0u;
}

constexpr u32 kAllChatChannelsMask =
    ChatChannelBit(ChatChannel_Normal)
    | ChatChannelBit(ChatChannel_Player)
    | ChatChannelBit(ChatChannel_Whisper)
    | ChatChannelBit(ChatChannel_Party)
    | ChatChannelBit(ChatChannel_Broadcast)
    | ChatChannelBit(ChatChannel_Battlefield)
    | ChatChannelBit(ChatChannel_System);

constexpr std::array<ChatTabPreset, kChatTabCount> kChatTabPresets = {{
    { "All", kAllChatChannelsMask },
    { "Chat", ChatChannelBit(ChatChannel_Normal) | ChatChannelBit(ChatChannel_Player) | ChatChannelBit(ChatChannel_Whisper) },
    { "Group", ChatChannelBit(ChatChannel_Party) | ChatChannelBit(ChatChannel_Broadcast) | ChatChannelBit(ChatChannel_Battlefield) },
    { "Info", ChatChannelBit(ChatChannel_System) | ChatChannelBit(ChatChannel_Broadcast) | ChatChannelBit(ChatChannel_Whisper) },
}};

constexpr std::array<const char*, kChatFilterCount> kChatFilterLabels = {{
    "Normal",
    "Player",
    "Whisper",
    "Party",
    "Broadcast",
    "Battle",
    "System",
}};

constexpr std::array<u8, kChatFilterCount> kChatFilterChannels = {{
    ChatChannel_Normal,
    ChatChannel_Player,
    ChatChannel_Whisper,
    ChatChannel_Party,
    ChatChannel_Broadcast,
    ChatChannel_Battlefield,
    ChatChannel_System,
}};

int ClampChatWindowOpacityPercent(int value)
{
    return std::clamp(value, kChatWindowOpacityMin, kChatWindowOpacityMax);
}

struct ChatLayoutRects {
    RECT panel;
    RECT header;
    std::array<RECT, kChatTabCount> tabs;
    RECT gearButton;
    RECT stickButton;
    RECT history;
    RECT whisperInput;
    RECT messageInput;
    RECT whisperComboButton;
    RECT destinationComboButton;
    RECT configPanel;
    ChatSettingsLayout settings;
};

int ClampChatFontPixelSize(int value)
{
    return std::clamp(value, kChatFontSizeMin, kChatFontSizeMax);
}

bool PointInRectXY(const RECT& rc, int x, int y)
{
    return x >= rc.left && x < rc.right && y >= rc.top && y < rc.bottom;
}

bool PointInExpandedRectXY(const RECT& rc, int x, int y, int expand)
{
    RECT expanded = {
        rc.left - expand,
        rc.top - expand,
        rc.right + expand,
        rc.bottom + expand
    };
    return PointInRectXY(expanded, x, y);
}

bool RectIsValid(const RECT& rc)
{
    return rc.right > rc.left && rc.bottom > rc.top;
}

COLORREF ToColorRef(u32 color)
{
    return RGB((color >> 16) & 0xFFu, (color >> 8) & 0xFFu, color & 0xFFu);
}

void DrawBitmapPixelsTransparent(HDC target, const shopui::BitmapPixels& bitmap, int x, int y, int width, int height)
{
    if (!target || !bitmap.IsValid() || width <= 0 || height <= 0) {
        return;
    }
    RECT dst = { x, y, x + width, y + height };
    shopui::DrawBitmapPixelsTransparent(target, bitmap, dst);
}

#if RO_ENABLE_QT6_UI
QFont BuildChatUiFont(int pixelSize)
{
    QFont font;
    font.setFamilies({QStringLiteral("Noto Sans"),QStringLiteral("Noto Sans JP"),QStringLiteral("Segoe UI")});
    font.setPixelSize(ClampChatFontPixelSize(pixelSize));
    font.setStyleStrategy(QFont::PreferAntialias);
    return font;
}

int MeasureWrappedTextHeightQt(const std::string& text, int width, int pixelSize)
{
    if (width <= 0 || text.empty()) {
        return kChatLineHeight;
    }

    const QFont font = BuildChatUiFont(pixelSize);
    const QFontMetrics metrics(font);
    const QString label = QString::fromUtf8(text.c_str());
    const QRect bounds = metrics.boundingRect(QRect(0, 0, width, 4096), Qt::AlignLeft | Qt::AlignTop | Qt::TextWordWrap, label);
    return (std::max)(kChatLineHeight, bounds.height());
}

void DrawChatTextQt(HDC hdc, const RECT& rect, const std::string& text, COLORREF color, bool wrap, int pixelSize, bool elide = true, bool center = false)
{
    if (!hdc || rect.right <= rect.left || rect.bottom <= rect.top) {
        return;
    }

    QString label = QString::fromUtf8(text.c_str());
    const int width = rect.right - rect.left;
    const int height = rect.bottom - rect.top;
    const QFont font = BuildChatUiFont(pixelSize);
    if (!wrap && elide) {
        const QFontMetrics metrics(font);
        label = metrics.elidedText(label, Qt::ElideRight, width);
    }

    std::vector<unsigned int> pixels(static_cast<size_t>(width) * static_cast<size_t>(height), 0u);
    QImage image(reinterpret_cast<uchar*>(pixels.data()), width, height, width * static_cast<int>(sizeof(unsigned int)), QImage::Format_ARGB32_Premultiplied);
    if (image.isNull()) {
        return;
    }

    QPainter painter(&image);
    painter.setRenderHint(QPainter::Antialiasing, false);
    painter.setRenderHint(QPainter::TextAntialiasing, false);
    painter.setFont(font);
    painter.setPen(QColor(GetRValue(color), GetGValue(color), GetBValue(color)));
    const int flags = wrap
        ? (Qt::AlignLeft | Qt::AlignTop | Qt::TextWordWrap)
        : ((center ? Qt::AlignHCenter : Qt::AlignLeft) | Qt::AlignVCenter | Qt::TextSingleLine);
    painter.drawText(QRect(0, 0, width, height), flags, label);
    painter.end();
    AlphaBlendArgbToHdc(hdc, rect.left, rect.top, width, height, pixels.data(), width, height);
}
#endif

int MeasureWrappedTextHeight(const std::string& text, int width, int pixelSize)
{
    if (width <= 0 || text.empty()) {
        return kChatLineHeight;
    }

#if RO_ENABLE_QT6_UI
    return MeasureWrappedTextHeightQt(text, width, pixelSize);
#else
    HDC hdc = AcquireMainWindowDrawTarget();
    if (!hdc) {
        return kChatLineHeight;
    }
    RECT calcRect{ 0, 0, width, 0 };
    const int savedDc = SaveDC(hdc);
    SelectObject(hdc, GetStockObject(DEFAULT_GUI_FONT));
    DrawTextA(hdc, text.c_str(), -1, &calcRect, DT_LEFT | DT_TOP | DT_WORDBREAK | DT_EDITCONTROL | DT_CALCRECT | DT_NOPREFIX);
    RestoreDC(hdc, savedDc);
    ReleaseMainWindowDrawTarget(hdc);
    const int measuredHeight = calcRect.bottom - calcRect.top;
    return (std::max)(kChatLineHeight, measuredHeight);
#endif
}

HFONT GetChatUiFont(int pixelSize)
{
    static std::array<HFONT, kChatFontSizeMax + 1> s_chatUiFonts{};
    const int clampedPixelSize = ClampChatFontPixelSize(pixelSize);
    HFONT& cachedFont = s_chatUiFonts[static_cast<size_t>(clampedPixelSize)];
    if (!cachedFont) {
        cachedFont = CreateFontA(
            -clampedPixelSize,
            0,
            0,
            0,
            FW_NORMAL,
            FALSE,
            FALSE,
            FALSE,
            DEFAULT_CHARSET,
            OUT_DEFAULT_PRECIS,
            CLIP_DEFAULT_PRECIS,
            CLEARTYPE_QUALITY,
            DEFAULT_PITCH | FF_DONTCARE,
            "Segoe UI");
    }
    return cachedFont;
}

const shopui::BitmapPixels& GetHistoryPanelPattern()
{
    static shopui::BitmapPixels s_pattern;
    if (s_pattern.IsValid()) {
        return s_pattern;
    }

    constexpr int kPatternSize = 4;
    s_pattern.width = kPatternSize;
    s_pattern.height = kPatternSize;
    s_pattern.pixels.resize(static_cast<size_t>(kPatternSize) * kPatternSize);

    const u32 darkGrey = 0xFF181818u;
    const u32 transparent = 0x00000000u;
    for (int y = 0; y < kPatternSize; ++y) {
        for (int x = 0; x < kPatternSize; ++x) {
            const bool useTransparentPixel = ((x + y) % 4) == 0;
            s_pattern.pixels[static_cast<size_t>(y) * kPatternSize + x] = useTransparentPixel ? transparent : darkGrey;
        }
    }

    return s_pattern;
}

void FillRectStippled(HDC target, const RECT& rect)
{
    if (!target || rect.right <= rect.left || rect.bottom <= rect.top) {
        return;
    }

    const shopui::BitmapPixels& pattern = GetHistoryPanelPattern();
    if (!pattern.IsValid()) {
        HBRUSH brush = CreateSolidBrush(RGB(24, 24, 24));
        FillRect(target, &rect, brush);
        DeleteObject(brush);
        return;
    }

    constexpr int kPatternSize = 4;
    for (int y = rect.top; y < rect.bottom; y += kPatternSize) {
        for (int x = rect.left; x < rect.right; x += kPatternSize) {
            const int drawWidth = (std::min)(kPatternSize, static_cast<int>(rect.right - x));
            const int drawHeight = (std::min)(kPatternSize, static_cast<int>(rect.bottom - y));
            DrawBitmapPixelsTransparent(target, pattern, x, y, drawWidth, drawHeight);
        }
    }
}

RECT GetChatLogicalClientRect()
{
    return g_windowMgr.GetChatClientRect();
}

void ClampChatWindowPosition(int* x, int* y, int w, int h)
{
    if (!x || !y) {
        return;
    }

    const RECT logicalClientRect = GetChatLogicalClientRect();
    const int minX = static_cast<int>(logicalClientRect.left);
    const int minY = static_cast<int>(logicalClientRect.top);
    const int maxX = (std::max)(minX, static_cast<int>(logicalClientRect.right) - (std::max)(1, w));
    const int maxY = (std::max)(minY, static_cast<int>(logicalClientRect.bottom) - (std::max)(1, h));
    *x = std::clamp(*x, minX, maxX);
    *y = std::clamp(*y, minY, maxY);
}

void GetChatWindowSizeLimits(int* outMinWidth, int* outMinHeight, int* outMaxWidth, int* outMaxHeight)
{
    const RECT logicalClientRect = GetChatLogicalClientRect();
    const int availableWidth = (std::max)(1, static_cast<int>(logicalClientRect.right - logicalClientRect.left));
    const int availableHeight = (std::max)(1, static_cast<int>(logicalClientRect.bottom - logicalClientRect.top));
    if (outMaxWidth) {
        *outMaxWidth = availableWidth;
    }
    if (outMaxHeight) {
        *outMaxHeight = availableHeight;
    }
    if (outMinWidth) {
        *outMinWidth = (std::min)(kChatWindowMinWidth, availableWidth);
    }
    if (outMinHeight) {
        *outMinHeight = (std::min)(kChatWindowMinHeight, availableHeight);
    }
}

int GetChatResizeEdgesForPoint(const ChatLayoutRects& layout, int x, int y)
{
    if (!PointInExpandedRectXY(layout.panel, x, y, kChatResizeBorder)) {
        return ChatResizeEdge_None;
    }

    int resizeEdges = ChatResizeEdge_None;
    if (x < layout.panel.left + kChatResizeBorder) {
        resizeEdges |= ChatResizeEdge_Left;
    } else if (x >= layout.panel.right - kChatResizeBorder) {
        resizeEdges |= ChatResizeEdge_Right;
    }

    if (y < layout.panel.top + kChatResizeBorder) {
        resizeEdges |= ChatResizeEdge_Top;
    } else if (y >= layout.panel.bottom - kChatResizeBorder) {
        resizeEdges |= ChatResizeEdge_Bottom;
    }

    return resizeEdges;
}

ChatLayoutRects BuildChatLayoutRects(int x, int y, int w, int h, int titleWidth, int historyHeight)
{
    ChatLayoutRects rects{};
    rects.panel = { x, y, x + w, y + h };

    const bool expanded = h > kComposerHeight;
    const int top = y + (expanded ? kHeaderHeight : 0);
    rects.header = {x, y, x + w, top};
    if (expanded) {
        rects.gearButton = {x + w - 25, y + 3, x + w - 5, y + 23};
        rects.stickButton = {x + w - 48, y + 3, x + w - 28, y + 23};
        rects.tabs[0] = {x + 5, y + 3, x + titleWidth + 3, top};
        rects.tabs[1] = {x + titleWidth + 6, y + 3, x + 2 * titleWidth + 4, top};
    }
    const int left = x + kEditorInset, right = x + w - kEditorInset;
    const int bottom = y + h - kEditorInset, inputY = bottom - kEditorSize;
    const int targetEnd = left + std::clamp(w / 5, 90, 132);
    const int whisperEnd = targetEnd + 3 + kEditorSize;
    rects.whisperInput = {left, inputY, targetEnd, bottom};
    rects.whisperComboButton = {targetEnd + 3, inputY, whisperEnd, bottom};
    rects.messageInput = {whisperEnd + 7, inputY, right - kEditorSize - 3, bottom};
    rects.destinationComboButton = {right - kEditorSize, inputY, right, bottom};
    rects.history = {x + 5, top, x + w - 3, top + (expanded ? historyHeight : 0)};

    const RECT clientRect = GetChatLogicalClientRect();
    const int maxX = (std::max)(0, static_cast<int>(clientRect.right) - kChatConfigPanelWidth - 6);
    const int maxY = (std::max)(0, static_cast<int>(clientRect.bottom) - kChatConfigPanelHeight - 6);
    int panelX = x + w + 8, panelY = y;
    if (panelX > maxX) {
        if (x >= kChatConfigPanelWidth + 8) panelX = x - kChatConfigPanelWidth - 8;
        else {
            panelX = x + w - kChatConfigPanelWidth;
            if (y >= kChatConfigPanelHeight + 6) panelY = y - kChatConfigPanelHeight - 6;
            else if (y + h + 6 <= maxY) panelY = y + h + 6;
        }
    }
    panelX = std::clamp(panelX, 0, maxX);
    panelY = std::clamp(panelY, 0, maxY);
    rects.configPanel = {panelX, panelY, panelX + kChatConfigPanelWidth, panelY + kChatConfigPanelHeight};
    // Local control rectangles are shared with the passive Qt settings panel.
    auto& settings = rects.settings;
    settings.close = {277, 6, 297, 26};
    settings.tabs[0] = {12, 43, 149, 71};
    settings.tabs[1] = {155, 43, 292, 71};
    settings.smaller = {186, 83, 214, 111};
    settings.larger = {254, 83, 282, 111};
    settings.focused = {22, 151, 282, 175};
    settings.idle = {22, 201, 282, 225};
    return rects;
}

} // namespace

namespace {
void DrawChatComboLabel(HDC dc, const RECT& row, const std::string& label)
{
#if RO_ENABLE_QT6_UI
    DrawChatTextQt(dc, row, label, RGB(0, 0, 0), false, 12);
#else
    RECT bounds = row;
    DrawTextA(dc, label.c_str(), -1, &bounds, DT_SINGLELINE | DT_VCENTER | DT_NOPREFIX);
#endif
}
}

UINewChatWnd::UINewChatWnd()
    : m_lastDrawTick(0),
      m_activeInputField(InputField_None),
      m_historyBrowseIndex(-1),
      m_scrollLineOffset(0),
      m_firstVisibleLineIndex(0),
    m_activeTab(0),
    m_fontPixelSize(kChatFontSizeDefault),
    m_windowOpacityPercent(kChatWindowOpacityDefault),
    m_idleOpacityPercent(kChatWindowIdleOpacityDefault),
    m_windowFocused(0),
    m_configVisible(0),
      m_dragStartGlobalX(0),
      m_dragStartGlobalY(0),
      m_dragStartWindowX(0),
      m_dragStartWindowY(0),
      m_dragStartWindowW(0),
      m_dragStartWindowH(0),
      m_dragArmed(0),
      m_isDragging(0),
      m_resizeEdges(ChatResizeEdge_None),
      m_transparencyDragActive(0),
      m_tabChannelMasks{}
{
    ro::UiMessageStrings sourceLabels;
    if (sourceLabels.Load()) {
        m_sourceTabLabels[0] = sourceLabels.Get(1291, "ST");
        m_sourceTabLabels[1] = sourceLabels.Get(1292, "BT");
    }
    m_sourceTitleWidth = (g_serviceType == ServiceAmerica || g_serviceType == ServicePhilippine
        || g_serviceType == ServiceIndia) ? 110 : g_serviceType == ServiceFrance ? 90 : 71;
    ResetTabDefaults();
    int initialWidth = kChatDefaultWindowWidth;
    int initialHeight = kChatDefaultWindowHeight;
    LoadSettings(&initialWidth, &initialHeight);

    Create(initialWidth, initialHeight);

    RestoreSourcePlacement();
    m_savedExpansionState = LoadSettingsIniInt(kChatWndSection, "ExpandedState", 1);
    if (m_savedExpansionState < 1 || m_savedExpansionState > 15) m_savedExpansionState = 1;
    RefreshSkin(ReadSelectedUiSkin());
}

void UINewChatWnd::RefreshSkin(const std::string& skin)
{
    const auto loadButtonArt = [&skin](const char* name) {
        auto bitmap = LoadUiSkinBitmap(skin, name);
        auto uri = ChatRoomBitmapUri(bitmap);
        return ComboButtonArt{std::move(bitmap), std::move(uri)};
    };
    m_whisperComboArt = {
        loadButtonArt("basic_interface\\dialog_btn0.bmp"),
        loadButtonArt("basic_interface\\dialog_btn1.bmp"),
        loadButtonArt("basic_interface\\dialog_btn2.bmp"),
    };
    m_destinationComboArt = {
        loadButtonArt("basic_interface\\sys_base_off.bmp"),
        loadButtonArt("basic_interface\\sys_base_on.bmp"),
    };
    Invalidate();
}

UINewChatWnd::~UINewChatWnd()
{
    if (m_sourceCombo) {
        g_windowMgr.DeleteWindow(m_sourceCombo);
    }
}

UIWindow* UINewChatWnd::GetSourceCombo() const { return m_sourceCombo; }

SourceComboDisplay UINewChatWnd::GetSourceComboDisplay() const
{
    if (m_sourceCombo) m_sourceCombo->RefreshPlacement();
    return m_sourceCombo ? m_sourceCombo->Display() : SourceComboDisplay{};
}

int UINewChatWnd::ComboButtonAt(int x, int y) const
{
    const auto layout = BuildChatLayoutRects(m_x, m_y, m_w, m_h, m_sourceTitleWidth, m_sourceViewHeights[m_sourceTab]);
    if (PointInRectXY(layout.whisperComboButton, x, y)) return kWhisperComboButton;
    if (PointInRectXY(layout.destinationComboButton, x, y)) return kDestinationComboButton;
    return 0;
}

void UINewChatWnd::SetComboHover(int button)
{
    if (m_comboHovered == button) return;
    m_comboHovered = button;
    Invalidate();
}

const UINewChatWnd::ComboButtonArt& UINewChatWnd::GetComboButtonArt(int button) const
{
    if (button == kDestinationComboButton) {
        return m_destinationComboArt[m_comboHovered == button];
    }
    if (m_comboHovered != button) return m_whisperComboArt[0];
    return m_whisperComboArt[m_comboPressed == button ? 2 : 1];
}

void UINewChatWnd::OpenSourceCombo(int button)
{
    g_windowMgr.CloseSourceCombo();
    ro::UiMessageStrings messages;
    messages.Load();
    if (button == kWhisperComboButton && m_whisperTargets.empty()) {
        const auto notice = messages.Get(192, "No whisper targets.");
        g_windowMgr.SendMsg(3, 0, 0);
        g_windowMgr.SendMsg(1, reinterpret_cast<msgparam_t>(notice.c_str()), 255);
        return;
    }

    std::vector<std::string> rows;
    std::vector<std::string> wireNames;
    int selection;
    if (button == kWhisperComboButton) {
        wireNames = m_whisperTargets;
        wireNames.emplace_back();
        for (const auto& name : wireNames) rows.push_back(ro::DecodeSourceName(name));
        selection = m_whisperTargetHistoryIndex;
    } else {
        rows = {messages.Get(85, "Send to all"), messages.Get(86, "Send to party"),
            messages.Get(437, "Send to guild")};
        selection = g_session.m_talkType;
    }
    const auto select = [this, button, wireNames = std::move(wireNames)](int index, const std::string&) {
        if (button == kWhisperComboButton) {
            SelectWhisperTarget(wireNames[static_cast<size_t>(index)]);
        } else {
            g_session.m_talkType = index;
        }
        Invalidate();
    };
    const auto controls = GetLayoutDisplay();
    const int listWidth = button == kWhisperComboButton
        ? controls.whisperComboButton.right - controls.whisperInput.left : 128;
    m_sourceCombo = new UISourceCombo(*this, m_sourceCombo, listWidth, std::move(rows), selection, select, DrawChatComboLabel);
    m_sourceCombo->AnchorTo([this, button] {
        const auto layout = BuildChatLayoutRects(m_x, m_y, m_w, m_h, m_sourceTitleWidth, m_sourceViewHeights[m_sourceTab]);
        auto field = button == kWhisperComboButton ? layout.whisperComboButton : layout.destinationComboButton;
        field.left = button == kWhisperComboButton ? layout.whisperInput.left : field.right - m_sourceCombo->m_w;
        return field;
    }, true);
    g_windowMgr.m_children.push_back(m_sourceCombo);
    Invalidate();
}

bool UINewChatWnd::WriteChatToFile()
{
    const auto base=GetOpenMidgardIniPath().parent_path();
    std::error_code error;
    std::filesystem::create_directories(base/"Chat",error);
    if(error)return false;
    bool saved=false;
    for(int stream=0;stream<2;++stream){
        const bool battle=stream!=0;
        const auto directory=base/(battle?"Chat_BM":"Chat");
        if(battle){std::filesystem::create_directories(directory,error);if(error)return saved;}
        auto path=directory/(battle?"Chat_BM.txt":"Chat.txt");
        unsigned suffix=0;
        while(std::filesystem::exists(path,error)){
            std::ostringstream name;
            name<<"Chat"<<std::setfill('0')<<std::setw(3)<<++suffix<<(battle?"_BM.txt":".txt");
            path=directory/name.str();
            if(error || !suffix)return saved;
        }
        if(error)return saved;
        std::ofstream file(path,std::ios::binary);
        if(!file)continue; // Original still attempts the second stream after fopen failure.
        for(const auto& row:m_sourceHistory[stream]){
            for(char c:row.text){if(c=='\n')file.put('\r');file.put(c);}
            file.write("\r\n",2);
        }
        file.close(); // Original reports success once fopen succeeds.
        saved=true;
        const auto notice=path.u8string()+" is Saved.";
        g_windowMgr.SendMsg(3,0,0,0);
        g_windowMgr.SendMsg(1,reinterpret_cast<msgparam_t>(notice.c_str()),65280);
    }
    return saved;
}

void UINewChatWnd::LoadSettings(int* outWindowWidth, int* outWindowHeight)
{
    ResetTabDefaults();

    int storedValue = 0;
    if (TryLoadSettingsIniInt(kChatWndSection, kChatFontSizeValue, &storedValue)) {
        m_fontPixelSize = ClampChatFontPixelSize(storedValue);
    }
    if (TryLoadSettingsIniInt(kChatWndSection, kChatWindowOpacityValue, &storedValue)) {
        m_windowOpacityPercent = ClampChatWindowOpacityPercent(storedValue);
    }
    if (TryLoadSettingsIniInt(kChatWndSection, kChatWindowIdleOpacityValue, &storedValue)) {
        m_idleOpacityPercent = ClampChatWindowOpacityPercent(storedValue);
    }
    if (TryLoadSettingsIniInt(kChatWndSection, kChatActiveTabValue, &storedValue)) {
        m_activeTab = std::clamp(storedValue, 0, kChatTabCount - 1);
    }

    char keyName[32] = {};
    for (int index = 0; index < kChatTabCount; ++index) {
        std::snprintf(keyName, sizeof(keyName), "%s%d", kChatTabMaskPrefix, index);
        if (TryLoadSettingsIniInt(kChatWndSection, keyName, &storedValue)) {
            m_tabChannelMasks[static_cast<size_t>(index)] = static_cast<u32>(storedValue) & kAllChatChannelsMask;
        }
        if (m_tabChannelMasks[static_cast<size_t>(index)] == 0u) {
            ResetTabDefault(index);
        }
    }

    int storedWidth = kChatDefaultWindowWidth;
    if (TryLoadSettingsIniInt(kChatWndSection, kChatWindowWidthValue, &storedValue)) {
        storedWidth = storedValue;
    }

    int minWidth = kChatWindowMinWidth;
    int minHeight = kChatWindowMinHeight;
    int maxWidth = kChatDefaultWindowWidth;
    int maxHeight = kChatDefaultWindowHeight;
    GetChatWindowSizeLimits(&minWidth, &minHeight, &maxWidth, &maxHeight);
    storedWidth = std::clamp(storedWidth, minWidth, maxWidth);
    if (outWindowWidth) {
        *outWindowWidth = storedWidth;
    }
    if (outWindowHeight) {
        *outWindowHeight = g_windowMgr.m_chatWndHeight>=1 && g_windowMgr.m_chatWndHeight<=8192
            ? g_windowMgr.m_chatWndHeight : 98;
    }
}

void UINewChatWnd::SaveSettings() const
{
    std::vector<std::pair<std::string,int>> settings{
        {kChatFontSizeValue, m_fontPixelSize}, {kChatWindowOpacityValue, m_windowOpacityPercent},
        {kChatWindowIdleOpacityValue, m_idleOpacityPercent}, {kChatWindowWidthValue, m_w},
        {kChatActiveTabValue, m_activeTab}, {"ExpandedState", m_expansionState ? m_expansionState : m_savedExpansionState}
    };
    for (int index = 0; index < kChatTabCount; ++index) {
        settings.emplace_back(std::string(kChatTabMaskPrefix) + std::to_string(index),
            static_cast<int>(m_tabChannelMasks[static_cast<size_t>(index)]));
    }
    SaveSettingsIniIntValues(kChatWndSection, settings);
}

bool UINewChatWnd::ReceiveSourceNotice(const char* text, u32 uiRgb, ro::chat::NoticeRoute route,
    ro::chat::NoticeType type, const char* speaker)
{
    if (!text || route == ro::chat::NoticeRoute::Unspecified) return false;
    const std::string original(text);
    std::string talker = speaker ? speaker : "";
    const int numericType = static_cast<int>(type);
    if (numericType == 1 || numericType == 3 || numericType == 4) {
        const auto delimiter = original.find(" :");
        if (delimiter != std::string::npos && delimiter > 0) talker = original.substr(0, delimiter);
    }
    if ((g_serviceType == ServiceGermany || g_serviceType == ServiceVietnam) && talker.size() > 24) return false;
    if (talker == g_session.GetPlayerName()) talker.clear();
    const auto segments = ro::chat::SplitNotice(original);
    const bool both = route == ro::chat::NoticeRoute::NormalAndCommand;
    const bool normal = (route == ro::chat::NoticeRoute::Normal || both) && numericType != 8 && numericType != 9;
    const bool command = route == ro::chat::NoticeRoute::Command || both ||
        (numericType >= 1 && numericType <= 13 && g_session.m_battleMsgOnOffSet[numericType - 1]);
    for (const auto& segment : segments) {
        const auto append = [&](int kind, UISubChatHisWnd* detached) {
            auto& rows = m_sourceHistory[kind];
            const int before = static_cast<int>(rows.size());
            if (rows.size() >= 240) rows.erase(rows.begin(), rows.begin() + rows.size() / 2);
            rows.push_back({segment, uiRgb, talker});
            m_sourceViews[kind].AfterAppend(before, static_cast<int>(rows.size()));
            // Original subwindow receives the UNSPLIT argument for every segment.
            if (detached) detached->Append(original.c_str(), uiRgb, talker.c_str());
        };
        if (normal) append(0, g_windowMgr.m_chatWnd == this ? g_windowMgr.m_subChatWndST : nullptr);
        if (command) append(1, g_windowMgr.m_chatWnd == this ? g_windowMgr.m_subChatWndBT : nullptr);
    }
    RefreshVisibleLines(GetTickCount());
    Invalidate();
    return !segments.empty();
}

void UINewChatWnd::AddChatLine(const char* text, u32 color, u8 channel, u32 tick)
{
    if (!text || *text == '\0') {
        return;
    }

    const bool wasPinnedBottom = m_scrollLineOffset == 0;

    if (m_lines.size() >= kMaxChatLines) {
        m_lines.erase(m_lines.begin());
    }

    ChatLine line{};
    line.text = text;
    line.color = color;
    line.channel = channel;
    line.tick = tick;
    m_lines.push_back(std::move(line));

    if (!wasPinnedBottom) {
        ++m_scrollLineOffset;
    }
    ClampScrollOffset();
    RefreshVisibleLines(GetTickCount());
    Invalidate();
}

bool UINewChatWnd::HandleQtMouseDown(int x, int y)
{
    return HandlePointerDown(x, y);
}

bool UINewChatWnd::HandleQtMouseMove(int x, int y)
{
    return HandlePointerMove(x, y);
}

bool UINewChatWnd::HandleQtMouseUp(int x, int y)
{
    return HandlePointerUp(x, y);
}

bool UINewChatWnd::HandleQtWheel(int delta, int x, int y)
{
    return HandlePointerWheel(delta, x, y);
}

bool UINewChatWnd::IsQtInteractionPoint(int x, int y) const
{
    if (m_show == 0) {
        return false;
    }

    const ChatLayoutRects layout = BuildChatLayoutRects(m_x, m_y, m_w, m_h, m_sourceTitleWidth, m_sourceViewHeights[m_sourceTab]);
    if (PointInRectXY(layout.panel, x, y) || GetChatResizeEdgesForPoint(layout, x, y) != ChatResizeEdge_None) {
        return true;
    }
    return m_configVisible != 0 && RectIsValid(layout.configPanel) && PointInRectXY(layout.configPanel, x, y);
}

bool UINewChatWnd::IsQtMainPanelPoint(int x, int y) const
{
    if (m_show == 0) {
        return false;
    }

    const ChatLayoutRects layout = BuildChatLayoutRects(m_x, m_y, m_w, m_h, m_sourceTitleWidth, m_sourceViewHeights[m_sourceTab]);
    return PointInRectXY(layout.panel, x, y);
}

bool UINewChatWnd::IsQtPointerCaptured() const
{
    return m_dragArmed != 0 || m_isDragging != 0 || m_transparencyDragActive != 0
        || m_historyPointerDown || m_sourceScrollDragging || m_comboPressed != 0;
}

void UINewChatWnd::ClearInputFocus()
{
    SetActiveInputField(InputField_None);
}

const std::vector<ChatLine>& UINewChatWnd::GetLines() const
{
    return m_lines;
}

const std::vector<ChatLine>& UINewChatWnd::GetVisibleLines() const
{
    return m_visibleLines;
}

std::vector<ChatLine> UINewChatWnd::GetFilteredLines() const
{
    std::vector<ChatLine> result;
    for (const auto& row : m_sourceHistory[m_sourceTab]) result.push_back({row.text, row.color, 0, 0, row.talker});
    return result;
}

void UINewChatWnd::SelectSourceTab(int tab)
{
    if (tab < 0 || tab > 1 || tab == m_sourceTab) return;
    const int sourceRows = m_sourceViews[m_sourceTab].rows;
    m_sourceViewHeights[tab]=m_sourceViewHeights[m_sourceTab];
    m_sourceTab = tab;
    // ChangeTab calls the newly selected box's virtual Resize, which snaps to bottom.
    m_sourceViews[tab].Resize(sourceRows, static_cast<int>(m_sourceHistory[tab].size()));
    RefreshVisibleLines(GetTickCount());
    Invalidate();
}

void UINewChatWnd::ScrollSourceHistory(int rows)
{
    m_sourceViews[m_sourceTab].Scroll(rows, static_cast<int>(m_sourceHistory[m_sourceTab].size()));
    RefreshVisibleLines(GetTickCount());
    Invalidate();
}

void UINewChatWnd::FocusQtInput(int field)
{
    SetWindowFocused(true);
    SetActiveInputField(field==1?InputField_WhisperTarget:field==2?InputField_Message:InputField_None);
}

void UINewChatWnd::SetQtInputText(int field,const std::string& text)
{
    if (field == InputField_WhisperTarget) {
        auto displayName = ro::chat::CleanInput(text, kMaxWhisperTargetChars, kMaxWhisperTargetUtf8Bytes);
        if (displayName != m_whisperTargetText) m_whisperTargetWireName.clear();
        m_whisperTargetText = std::move(displayName);
    } else if (field == InputField_Message) {
        m_inputText = ro::chat::CleanInput(text, kMaxInputChars, kMaxInputChars);
    } else {
        return;
    }
    Invalidate();
}

const std::string& UINewChatWnd::GetWhisperTargetText() const
{
    return m_whisperTargetText;
}

const std::string& UINewChatWnd::GetInputText() const
{
    return m_inputText;
}

const std::vector<std::string>& UINewChatWnd::GetInputHistory() const
{
    return m_inputHistory;
}

ChatScrollBarState UINewChatWnd::GetScrollBarState() const
{
    if (m_expansionState == 0) return {};
    const auto& view = m_sourceViews[m_sourceTab];
    const int total = static_cast<int>(m_sourceHistory[m_sourceTab].size());
    return {total > view.rows ? 1 : 0, total, view.first, (std::min)(total, view.rows)};
}

ro::chat::ScrollBar UINewChatWnd::GetSourceScrollBar(int tab) const
{
    if(tab<0)tab=m_sourceTab;
    if(tab>1)return {};
    const auto& view=m_sourceViews[tab];
    const int count=static_cast<int>(m_sourceHistory[tab].size());
    return {m_sourceViewHeights[tab],10,view.LastFirst(count),view.scrollPosition,view.rows,count};
}

int UINewChatWnd::GetFontPixelSize() const
{
    return m_fontPixelSize;
}

int UINewChatWnd::GetWindowOpacityPercent() const
{
    return m_windowOpacityPercent;
}

int UINewChatWnd::GetIdleOpacityPercent() const
{
    return m_idleOpacityPercent;
}

bool UINewChatWnd::IsWindowFocused() const
{
    return m_windowFocused != 0;
}

void UINewChatWnd::SetWindowFocused(bool focused)
{
    const int nextFocused = focused ? 1 : 0;
    if (m_windowFocused == nextFocused) {
        return;
    }

    m_windowFocused = nextFocused;
    Invalidate();
}

bool UINewChatWnd::IsConfigVisible() const
{
    return m_configVisible != 0;
}

bool UINewChatWnd::GetConfigRectForQt(int* x, int* y, int* width, int* height) const
{
    if (!x || !y || !width || !height || m_configVisible == 0) {
        return false;
    }

    const ChatLayoutRects layout = BuildChatLayoutRects(m_x, m_y, m_w, m_h, m_sourceTitleWidth, m_sourceViewHeights[m_sourceTab]);
    *x = layout.configPanel.left;
    *y = layout.configPanel.top;
    *width = layout.configPanel.right - layout.configPanel.left;
    *height = layout.configPanel.bottom - layout.configPanel.top;
    return true;
}

int UINewChatWnd::GetTabCount() const { return 2; }

bool UINewChatWnd::GetTabDisplay(int index, ChatTabDisplay* outData) const
{
    if (!outData || index < 0 || index > 1) return false;
    *outData = {index, m_sourceTabLabels[index].c_str(), m_sourceTab == index ? 1 : 0, 0};
    return true;
}

// The old visual-channel masks are retained only as legacy settings/receipt data.
// They cannot control source streams. Source battle options139 are a separate owner.
int UINewChatWnd::GetFilterOptionCount() const { return 0; }
bool UINewChatWnd::GetFilterOptionDisplay(int, ChatFilterOptionDisplay*) const { return false; }

void UINewChatWnd::OnProcess()
{
    Layout();
    const auto& events = g_windowMgr.GetChatEvents();
    std::vector<ChatLine> syncedLines;
    const size_t start = events.size() > kMaxChatLines ? (events.size() - kMaxChatLines) : 0;
    syncedLines.reserve(events.size() - start);
    for (size_t i = start; i < events.size(); ++i) {
        // Typed source receipts belong to the main instance that received them.
        // Absent-window backlog and a destroyed main are never reclassified/replayed.
        if (events[i].source.route != ro::chat::NoticeRoute::Unspecified
            && (events[i].source.mainGeneration == 0
                || events[i].source.mainGeneration != g_windowMgr.GetSourceChatGeneration())) continue;
        ChatLine line{};
        line.text = events[i].text;
        line.color = events[i].color;
        line.channel = events[i].channel;
        line.tick = events[i].tick;
        syncedLines.push_back(std::move(line));
    }
    bool linesChanged = syncedLines.size() != m_lines.size();
    if (!linesChanged) {
        for (size_t i = 0; i < syncedLines.size(); ++i) {
            if (syncedLines[i].text != m_lines[i].text ||
                syncedLines[i].color != m_lines[i].color ||
                syncedLines[i].channel != m_lines[i].channel ||
                syncedLines[i].tick != m_lines[i].tick) {
                linesChanged = true;
                break;
            }
        }
    }
    if (linesChanged) {
        const bool wasPinnedBottom = m_scrollLineOffset == 0;
        const size_t oldCount = m_lines.size();
        m_lines.swap(syncedLines);
        if (!wasPinnedBottom && m_lines.size() > oldCount) {
            m_scrollLineOffset += static_cast<int>(m_lines.size() - oldCount);
        }
        ClampScrollOffset();
        RefreshVisibleLines(GetTickCount());
        Invalidate();
    }
    RefreshVisibleLines(GetTickCount());
}

void UINewChatWnd::OnDraw()
{
    if (IsQtUiRuntimeEnabled()) {
        m_lastDrawTick = GetTickCount();
        m_isDirty = 0;
        return;
    }

    if (!g_hMainWnd || m_show == 0) {
        return;
    }

    HDC hdc = AcquireDrawTarget();
    if (!hdc) {
        return;
    }

    DrawNativeToHdc(hdc);
    ReleaseDrawTarget(hdc);
}

void UINewChatWnd::DrawNativeToHdc(HDC hdc)
{
    if(!hdc||!m_show)return;
    const int savedDc = SaveDC(hdc);
    SelectObject(hdc, GetChatUiFont(m_fontPixelSize));

    const ChatLayoutRects layout = BuildChatLayoutRects(m_x, m_y, m_w, m_h, m_sourceTitleWidth, m_sourceViewHeights[m_sourceTab]);
    RECT panelRc = layout.panel;
    RECT historyRc = layout.history;
    RECT whisperInputRc = layout.whisperInput;
    RECT messageInputRc = layout.messageInput;
    const RECT topStrip = { panelRc.left, panelRc.top, panelRc.right, historyRc.top };
    const RECT leftStrip = { panelRc.left, historyRc.top, historyRc.left, panelRc.bottom };
    const RECT rightStrip = { historyRc.right, historyRc.top, panelRc.right, panelRc.bottom };
    const RECT middleStrip = { panelRc.left, historyRc.bottom, panelRc.right, whisperInputRc.top };
    const RECT bottomStrip = { panelRc.left, whisperInputRc.bottom, panelRc.right, panelRc.bottom };
    FillRectStippled(hdc, topStrip);
    FillRectStippled(hdc, leftStrip);
    FillRectStippled(hdc, rightStrip);
    FillRectStippled(hdc, middleStrip);
    FillRectStippled(hdc, bottomStrip);
    FillRectStippled(hdc, historyRc);
    FrameRect(hdc, &panelRc, static_cast<HBRUSH>(GetStockObject(WHITE_BRUSH)));

    const int historyClipDc = SaveDC(hdc);
    IntersectClipRect(hdc, historyRc.left, historyRc.top, historyRc.right, historyRc.bottom);
    SetBkMode(hdc, TRANSPARENT);
    const ChatScrollBarState scrollState = GetScrollBarState();
    for (size_t index = 0; index < m_visibleLines.size(); ++index) {
        const auto& line = m_visibleLines[index];
        RECT textRc{historyRc.left + 2, historyRc.top + static_cast<int>(index) * 14 + 3,
            historyRc.right - (scrollState.visible ? 13 : 0), historyRc.top + static_cast<int>(index) * 14 + 21};
#if RO_ENABLE_QT6_UI
        DrawChatTextQt(hdc, textRc, line.text, ToColorRef(line.color), false, m_fontPixelSize, false);
#else
        SetTextColor(hdc, ToColorRef(line.color));
        DrawTextA(hdc, line.text.c_str(), -1, &textRc, DT_LEFT | DT_TOP | DT_SINGLELINE | DT_NOPREFIX);
#endif
    }
    RestoreDC(hdc, historyClipDc);
    SetBkMode(hdc, TRANSPARENT);
    const auto display = GetLayoutDisplay();
    const auto comboBrush = CreateSolidBrush(RGB(232, 232, 232));
    const auto drawComboButton = [&](int id, RECT button) {
        const auto& bitmap = GetComboButtonArt(id).bitmap;
        if (bitmap.IsValid()) {
            shopui::DrawBitmapPixelsTransparent(hdc, bitmap, button);
            return;
        }
        FillRect(hdc, &button, comboBrush);
        SetTextColor(hdc, RGB(0, 0, 0));
        DrawTextA(hdc, "v", 1, &button, DT_CENTER | DT_VCENTER | DT_SINGLELINE);
    };
    drawComboButton(kWhisperComboButton, layout.whisperComboButton);
    drawComboButton(kDestinationComboButton, layout.destinationComboButton);
    DeleteObject(comboBrush);
    if (m_expansionState!=0) {
        RECT button=display.battleOptionButton;
        button.left+=m_x;button.right+=m_x;button.top+=m_y;button.bottom+=m_y;
        SetTextColor(hdc,RGB(255,255,255));
        DrawTextA(hdc,"B",1,&button,DT_LEFT|DT_TOP|DT_SINGLELINE);
    }
    if (scrollState.visible) {
        const auto globalRect = [&](RECT rect) { rect.left += m_x; rect.right += m_x; rect.top += m_y; rect.bottom += m_y; return rect; };
        RECT track = globalRect(display.scrollTrack), thumb = globalRect(display.scrollThumb);
        ro::chat::DrawScrollBar(hdc,track,thumb,10);
    }
    if (m_expansionState != 0) {
        for (int tab = 0; tab < 2; ++tab) {
            RECT bounds = layout.tabs[tab];
            HBRUSH brush = CreateSolidBrush(tab == m_sourceTab ? RGB(75, 95, 115) : RGB(92, 92, 92));
            FillRect(hdc, &bounds, brush); DeleteObject(brush);
            SetTextColor(hdc, RGB(255, 255, 255));
#if RO_ENABLE_QT6_UI
            DrawChatTextQt(hdc,bounds,m_sourceTabLabels[tab],RGB(255,255,255),false,m_fontPixelSize,false,true);
#else
            DrawTextA(hdc, m_sourceTabLabels[tab].c_str(), -1, &bounds, DT_CENTER | DT_VCENTER | DT_SINGLELINE);
#endif
        }
    }

    HBRUSH whisperBg = CreateSolidBrush(IsWhisperTargetActive() ? RGB(245, 245, 220) : RGB(210, 210, 210));
    FillRect(hdc, &whisperInputRc, whisperBg);
    DeleteObject(whisperBg);
    FrameRect(hdc, &whisperInputRc, static_cast<HBRUSH>(GetStockObject(BLACK_BRUSH)));

    HBRUSH messageBg = CreateSolidBrush(IsMessageInputActive() ? RGB(245, 245, 220) : RGB(210, 210, 210));
    FillRect(hdc, &messageInputRc, messageBg);
    DeleteObject(messageBg);
    FrameRect(hdc, &messageInputRc, static_cast<HBRUSH>(GetStockObject(BLACK_BRUSH)));

    std::string whisperDrawText = m_whisperTargetText;
    COLORREF whisperTextColor = RGB(16, 16, 16);
    if (whisperDrawText.empty() && !IsWhisperTargetActive()) {
        whisperDrawText = "To";
        whisperTextColor = RGB(96, 96, 96);
    }
    if (IsWhisperTargetActive()) {
        whisperDrawText += '_';
    }

    std::string messageDrawText = m_inputText;
    if (IsMessageInputActive()) {
        messageDrawText += '_';
    }

    RECT whisperTextRc = { whisperInputRc.left + 4, whisperInputRc.top + 2, whisperInputRc.right - 2, whisperInputRc.bottom - 2 };
    SetTextColor(hdc, whisperTextColor);
#if RO_ENABLE_QT6_UI
    DrawChatTextQt(hdc, whisperTextRc, whisperDrawText, whisperTextColor, false, m_fontPixelSize);
#else
    DrawTextA(hdc, whisperDrawText.c_str(), -1, &whisperTextRc, DT_LEFT | DT_VCENTER | DT_SINGLELINE);
#endif

    RECT messageTextRc = { messageInputRc.left + 4, messageInputRc.top + 2, messageInputRc.right - 2, messageInputRc.bottom - 2 };
    const auto messageColor = g_session.m_talkType == 1 ? RGB(128, 0, 128)
        : g_session.m_talkType == 2 ? RGB(0, 128, 128) : RGB(16, 16, 16);
    SetTextColor(hdc, messageColor);
#if RO_ENABLE_QT6_UI
    DrawChatTextQt(hdc, messageTextRc, messageDrawText, messageColor, false, m_fontPixelSize);
#else
    DrawTextA(hdc, messageDrawText.c_str(), -1, &messageTextRc, DT_LEFT | DT_VCENTER | DT_SINGLELINE);
#endif

    if (m_expansionState != 0) {
        RECT stick = layout.stickButton;
        FrameRect(hdc, &stick, static_cast<HBRUSH>(GetStockObject(WHITE_BRUSH)));
        SetTextColor(hdc, RGB(255, 255, 255));
        DrawTextA(hdc, "-", 1, &stick, DT_CENTER | DT_VCENTER | DT_SINGLELINE);
    }
    RestoreDC(hdc, savedDc);

    m_lastDrawTick = GetTickCount();
    m_isDirty = 0;
}

void UINewChatWnd::RefreshVisibleLines(u32 nowTick)
{
    (void)nowTick;
    const auto& rows = m_sourceHistory[m_sourceTab];
    auto& view = m_sourceViews[m_sourceTab];
    m_firstVisibleLineIndex = view.first;
    m_visibleLines.clear();
    if (m_expansionState != 0 && view.first>=0 && view.first<static_cast<int>(rows.size())) {
        const int end = (std::min)(static_cast<int>(rows.size()), view.first + view.rows);
        for (int index = view.first; index < end; ++index) {
            const auto& row = rows[index];
            m_visibleLines.push_back({row.text, row.color, 0, 0, row.talker});
        }
    }
}

void UINewChatWnd::ClearLines()
{
    m_lines.clear();
    for (auto& history : m_sourceHistory) {
        history.clear();
    }
    for (auto& view : m_sourceViews) {
        view.Resize(view.rows, 0);
        view.selected = -1;
    }
    m_visibleLines.clear();
    m_scrollLineOffset = 0;
    m_firstVisibleLineIndex = 0;
    Invalidate();
}

bool UINewChatWnd::HandlePointerDown(int x, int y)
{
    const ChatLayoutRects layout = BuildChatLayoutRects(m_x, m_y, m_w, m_h, m_sourceTitleWidth, m_sourceViewHeights[m_sourceTab]);
    if (IsQtInteractionPoint(x, y)) {
        SetWindowFocused(true);
    }

    if (m_configVisible != 0 && RectIsValid(layout.configPanel) && PointInRectXY(layout.configPanel, x, y)) {
        const int px = x - layout.configPanel.left, py = y - layout.configPanel.top;
        const auto& settings = layout.settings;
        if (PointInRectXY(settings.close, px, py)) {
            SetConfigVisible(false);
            return true;
        }
        for (int index = 0; index < GetTabCount(); ++index) {
            if (PointInRectXY(settings.tabs[index], px, py)) {
                SelectSourceTab(index);
                return true;
            }
        }
        if (PointInRectXY(settings.smaller, px, py)) {
            m_fontPixelSize = ClampChatFontPixelSize(m_fontPixelSize - 1);
            SaveSettings();
            RefreshVisibleLines(GetTickCount());
            Invalidate();
            return true;
        }
        if (PointInRectXY(settings.larger, px, py)) {
            m_fontPixelSize = ClampChatFontPixelSize(m_fontPixelSize + 1);
            SaveSettings();
            RefreshVisibleLines(GetTickCount());
            Invalidate();
            return true;
        }
        const bool idle = PointInRectXY(settings.idle, px, py);
        if (idle || PointInRectXY(settings.focused, px, py)) {
            m_transparencyDragActive = idle ? 2 : 1;
            UpdateWindowOpacityFromPointer(px, idle ? settings.idle : settings.focused, idle);
        }
        return true;
    }

    if (m_expansionState != 0 && !PointInRectXY(layout.history, x, y)) {
        for (int tab = 0; tab < 2; ++tab) if (PointInRectXY(layout.tabs[tab], x, y)) {
            SelectSourceTab(tab);
            return true;
        }
    }
    auto battleButton=GetLayoutDisplay().battleOptionButton;
    battleButton.left+=m_x;battleButton.right+=m_x;battleButton.top+=m_y;battleButton.bottom+=m_y;
    // Source child windows win overlapping frame borders. The port's inline
    // history/edit/button controls must keep the same hit-test precedence.
    const bool childHit=PointInRectXY(layout.history,x,y) || PointInRectXY(layout.whisperInput,x,y)
        || PointInRectXY(layout.messageInput,x,y) || PointInRectXY(layout.gearButton,x,y)
        || PointInRectXY(layout.stickButton,x,y) || PointInRectXY(battleButton,x,y);
    const int resizeEdges = childHit ? ChatResizeEdge_None : GetChatResizeEdgesForPoint(layout,x,y);
    if (resizeEdges != ChatResizeEdge_None) {
        m_dragArmed = 1;
        m_isDragging = 0;
        m_resizeEdges = resizeEdges;
        m_dragStartGlobalX = x;
        m_dragStartGlobalY = y;
        m_dragStartWindowX = m_x;
        m_dragStartWindowY = m_y;
        m_dragStartWindowW = m_w;
        m_dragStartWindowH = m_h;
        return true;
    }

    if (!PointInRectXY(layout.panel, x, y)) {
        return false;
    }

    if (PointInRectXY(layout.stickButton, x, y)) {
        m_stickyControlDispatch = true;
        StickOnOff(false);
        m_stickyControlDispatch = false;
        return true;
    }

    if (PointInRectXY(battleButton,x,y)) {SendMsg(this,6,127,0,0);return true;}
    if (PointInRectXY(layout.gearButton, x, y)) {
        SetConfigVisible(m_configVisible == 0);
        return true;
    }

    if (PointInRectXY(layout.whisperInput, x, y)) {
        SetActiveInputField(InputField_WhisperTarget);
        m_dragArmed = 0;
        m_isDragging = 0;
        return true;
    }

    if (const int button = ComboButtonAt(x, y)) {
        m_comboPressed = button;
        SetComboHover(button);
        Invalidate();
        return true;
    }

    if (PointInRectXY(layout.messageInput, x, y)) {
        SetActiveInputField(InputField_Message);
        m_dragArmed = 0;
        m_isDragging = 0;
        return true;
    }

    if (PointInRectXY(layout.header, x, y)) {
        m_dragArmed = 1;
        m_isDragging = 0;
        m_resizeEdges = ChatResizeEdge_None;
        m_dragStartGlobalX = x;
        m_dragStartGlobalY = y;
        m_dragStartWindowX = m_x;
        m_dragStartWindowY = m_y;
        m_dragStartWindowW = m_w;
        m_dragStartWindowH = m_h;
        return true;
    }

    if (PointInRectXY(layout.history, x, y)) {
        const auto display = GetLayoutDisplay();
        if (GetScrollBarState().visible && x - m_x >= display.scrollTrack.left) {
            const int localY = y - m_y;
            const auto bar=GetSourceScrollBar();
            const auto hit=bar.Hit(x-m_x-display.scrollTrack.left,localY-display.scrollTrack.top);
            if(hit==ro::chat::ScrollHit::Thumb){
                m_sourceScrollDragging=true;m_sourceScrollTab=m_sourceTab;
                m_sourceScrollDrag.Begin(localY-display.scrollTrack.top);
            }else{ScrollSourceHistory(bar.Step(hit));m_historyPointerDown=true;}
            return true;
        }
        auto& view = m_sourceViews[m_sourceTab];
        const int index = view.first + (y - layout.history.top) / 14;
        view.selected = index < static_cast<int>(m_sourceHistory[m_sourceTab].size()) ? index : -1;
        m_historyPointerDown = true;
        return true;
    }

    if (PointInRectXY(layout.panel, x, y) && (y - m_y <= 0 || y - m_y >= 21)) {
        m_dragArmed = 1; m_isDragging = 0; m_resizeEdges = ChatResizeEdge_None;
        m_dragStartGlobalX = x; m_dragStartGlobalY = y;
        m_dragStartWindowX = m_x; m_dragStartWindowY = m_y;
        m_dragStartWindowW = m_w; m_dragStartWindowH = m_h;
        return true;
    }

    return true;
}

bool UINewChatWnd::HandlePointerMove(int x, int y)
{
    SetComboHover(ComboButtonAt(x, y));
    if (m_comboPressed) return true;
    if (m_sourceScrollDragging) {
        const auto bar=GetSourceScrollBar(m_sourceScrollTab);
        auto& view=m_sourceViews[m_sourceScrollTab];
        const int before=view.first;
        // ChangeTab/compact move the captured source child to y=-100. Keep
        // that child owner and its retained pixel height until mouse-up.
        const int childTop=m_expansionState!=0 && m_sourceScrollTab==m_sourceTab ? kHeaderHeight : -100;
        view.Scroll(m_sourceScrollDrag.Request(y-m_y-childTop,bar),static_cast<int>(m_sourceHistory[m_sourceScrollTab].size()));
        m_sourceScrollDrag.Applied(before,view.first);
        RefreshVisibleLines(GetTickCount());Invalidate();
        return true;
    }
    if (m_historyPointerDown) return true;

    if (m_transparencyDragActive != 0) {
        const ChatLayoutRects layout = BuildChatLayoutRects(m_x, m_y, m_w, m_h, m_sourceTitleWidth, m_sourceViewHeights[m_sourceTab]);
        const bool idle = m_transparencyDragActive == 2;
        UpdateWindowOpacityFromPointer(x - layout.configPanel.left, idle ? layout.settings.idle : layout.settings.focused, idle);
        return true;
    }

    if (m_dragArmed == 0 && m_isDragging == 0) {
        return IsQtInteractionPoint(x, y);
    }

    const int dx = x - m_dragStartGlobalX;
    const int dy = y - m_dragStartGlobalY;
    if (m_isDragging == 0 && ((dx * dx) + (dy * dy)) >= 16) {
        m_isDragging = 1;
    }

    if (m_isDragging == 0) {
        return true;
    }

    if (m_resizeEdges != ChatResizeEdge_None) {
        int minWidth = kChatWindowMinWidth;
        int minHeight = kChatWindowMinHeight;
        int maxWidth = kChatDefaultWindowWidth;
        int maxHeight = kChatDefaultWindowHeight;
        GetChatWindowSizeLimits(&minWidth, &minHeight, &maxWidth, &maxHeight);

        const RECT logicalClientRect = GetChatLogicalClientRect();
        int nextX = m_dragStartWindowX;
        int nextY = m_dragStartWindowY;
        int nextW = m_dragStartWindowW;
        int nextH = m_dragStartWindowH;
        const int startRight = m_dragStartWindowX + m_dragStartWindowW;
        const int startBottom = m_dragStartWindowY + m_dragStartWindowH;

        if ((m_resizeEdges & ChatResizeEdge_Left) != 0) {
            const int minLeft = startRight - maxWidth;
            const int maxLeft = startRight - minWidth;
            nextX = std::clamp(m_dragStartWindowX + dx, minLeft, maxLeft);
            nextX = (std::max)(static_cast<int>(logicalClientRect.left), nextX);
            nextW = startRight - nextX;
        } else if ((m_resizeEdges & ChatResizeEdge_Right) != 0) {
            const int maxRight = (std::min)(static_cast<int>(logicalClientRect.right), m_dragStartWindowX + maxWidth);
            const int minRight = m_dragStartWindowX + minWidth;
            const int nextRight = std::clamp(startRight + dx, minRight, maxRight);
            nextW = nextRight - m_dragStartWindowX;
        }

        if ((m_resizeEdges & ChatResizeEdge_Top) != 0) {
            const int minTop = startBottom - maxHeight;
            const int maxTop = startBottom - minHeight;
            nextY = std::clamp(m_dragStartWindowY + dy, minTop, maxTop);
            nextY = (std::max)(static_cast<int>(logicalClientRect.top), nextY);
            nextH = startBottom - nextY;
        } else if ((m_resizeEdges & ChatResizeEdge_Bottom) != 0) {
            const int maxBottom = (std::min)(static_cast<int>(logicalClientRect.bottom), m_dragStartWindowY + maxHeight);
            const int minBottom = m_dragStartWindowY + minHeight;
            const int nextBottom = std::clamp(startBottom + dy, minBottom, maxBottom);
            nextH = nextBottom - m_dragStartWindowY;
        }

        nextW = std::clamp(nextW, minWidth, maxWidth);
        nextH = std::clamp(nextH, minHeight, maxHeight);
        ClampChatWindowPosition(&nextX, &nextY, nextW, nextH);

        const bool sizeChanged = nextW != m_w || nextH != m_h;
        if (nextW != m_w) Resize(nextW, m_h);
        if (nextX != m_x) Move(nextX, m_y);
        if ((m_resizeEdges & (ChatResizeEdge_Top | ChatResizeEdge_Bottom)) != 0)
            SendMsg(this, 14, 2, nextW, nextH - kExtraChrome);
        if (sizeChanged) {
            RefreshVisibleLines(GetTickCount());
        }
        return true;
    }

    int snappedX = m_dragStartWindowX + dx;
    int snappedY = m_dragStartWindowY + dy;
    g_windowMgr.SnapWindowToNearby(this, &snappedX, &snappedY);
    ClampChatWindowPosition(&snappedX, &snappedY, m_w, m_h);
    Move(snappedX, snappedY);
    return true;
}

bool UINewChatWnd::HandlePointerUp(int x, int y)
{
    if (m_comboPressed) {
        const int button = m_comboPressed;
        m_comboPressed = 0;
        SetComboHover(ComboButtonAt(x, y));
        Invalidate();
        if (button == m_comboHovered) {
            SendMsg(this, 6, button, 0, 0);
        }
        return true;
    }
    if (m_historyPointerDown || m_sourceScrollDragging) {
        m_historyPointerDown = m_sourceScrollDragging = false;
        m_sourceScrollTab=-1;
        return true;
    }

    const bool hadCapture = m_dragArmed != 0 || m_isDragging != 0 || m_transparencyDragActive != 0;
    if (m_transparencyDragActive != 0) {
        const ChatLayoutRects layout = BuildChatLayoutRects(m_x, m_y, m_w, m_h, m_sourceTitleWidth, m_sourceViewHeights[m_sourceTab]);
        const bool idle = m_transparencyDragActive == 2;
        UpdateWindowOpacityFromPointer(x - layout.configPanel.left, idle ? layout.settings.idle : layout.settings.focused, idle);
    }
    if (m_isDragging != 0) {
        StoreInfo();
    } else if (m_dragArmed != 0 && m_resizeEdges == ChatResizeEdge_None) {
        const ChatLayoutRects layout = BuildChatLayoutRects(m_x, m_y, m_w, m_h, m_sourceTitleWidth, m_sourceViewHeights[m_sourceTab]);
        if (PointInRectXY(layout.panel, x, y)
            && !PointInRectXY(layout.whisperInput, x, y)
            && !PointInRectXY(layout.messageInput, x, y)) {
            SetActiveInputField(InputField_Message);
        }
    }

    m_dragArmed = 0;
    m_isDragging = 0;
    m_resizeEdges = ChatResizeEdge_None;
    m_transparencyDragActive = 0;
    return hadCapture || IsQtInteractionPoint(x, y);
}

bool UINewChatWnd::HandlePointerWheel(int delta, int x, int y)
{
    if (!m_show || m_expansionState == 0) return false;
    const auto layout = BuildChatLayoutRects(m_x, m_y, m_w, m_h, m_sourceTitleWidth, m_sourceViewHeights[m_sourceTab]);
    if (!PointInRectXY(layout.history, x, y)) return false;
    ScrollSourceHistory(delta >= 0 ? -3 : 3);
    return true;
}

void UINewChatWnd::OnLBtnDown(int x, int y)
{
    HandlePointerDown(x, y);
}

void UINewChatWnd::OnLBtnDblClk(int x, int y)
{
    const auto layout = BuildChatLayoutRects(m_x, m_y, m_w, m_h, m_sourceTitleWidth, m_sourceViewHeights[m_sourceTab]);
    if (!m_show || m_expansionState == 0 || !PointInRectXY(layout.history, x, y)) return;
    if (GetScrollBarState().visible && x >= layout.history.right - 13) return;
    // The source capture belongs to the history child, not its main frame.
    m_historyPointerDown = true;
    const auto& rows = m_sourceHistory[m_sourceTab];
    const int selected = m_sourceViews[m_sourceTab].selected;
    if (selected < 0 || selected >= static_cast<int>(rows.size()) || rows[selected].talker.empty()) return;
    SendMsg(this, 6, 281, reinterpret_cast<msgparam_t>(rows[selected].talker.c_str()), 0);
}

void UINewChatWnd::OnMouseMove(int x, int y)
{
    HandlePointerMove(x, y);
}

void UINewChatWnd::OnMouseHover(int x, int y)
{
    SetComboHover(ComboButtonAt(x, y));
}

void UINewChatWnd::OnLBtnUp(int x, int y)
{
    HandlePointerUp(x, y);
}

void UINewChatWnd::OnWheel(int delta)
{
    if (delta > 0) {
        AdjustScroll(kChatWheelScrollLines);
    } else if (delta < 0) {
        AdjustScroll(-kChatWheelScrollLines);
    }
}

bool UINewChatWnd::HandleKeyDown(int virtualKey)
{
    if (virtualKey == VK_ESCAPE && m_activeInputField == InputField_None && m_configVisible != 0) {
        SetConfigVisible(false);
        return true;
    }

    if (virtualKey == VK_TAB) {
        if (m_activeInputField == InputField_WhisperTarget) {
            SetActiveInputField(InputField_Message);
        } else {
            SetActiveInputField(InputField_WhisperTarget);
        }
        return true;
    }

    if (virtualKey == VK_RETURN) {
        SetWindowFocused(true);
        if (m_activeInputField == InputField_None) {
            SetActiveInputField(InputField_Message);
            return true;
        }
        if (m_activeInputField == InputField_WhisperTarget) {
            SetActiveInputField(InputField_Message);
            return true;
        }
        SubmitInput();
        return true;
    }

    if ((virtualKey == VK_UP || virtualKey == VK_DOWN) && m_activeInputField == InputField_None) {
        SetActiveInputField(InputField_Message);
    }

    if (virtualKey == VK_UP && m_activeInputField == InputField_Message) {
        if (m_inputHistory.empty()) {
            return true;
        }
        if (m_historyBrowseIndex < 0) {
            m_historyDraft = m_inputText;
            m_historyBrowseIndex = 0;
        } else if (m_historyBrowseIndex + 1 < static_cast<int>(m_inputHistory.size())) {
            ++m_historyBrowseIndex;
        }
        m_inputText = m_inputHistory[static_cast<size_t>(m_historyBrowseIndex)];
        Invalidate();
        return true;
    }

    if (virtualKey == VK_DOWN && m_activeInputField == InputField_Message) {
        if (m_historyBrowseIndex < 0) {
            return true;
        }
        --m_historyBrowseIndex;
        if (m_historyBrowseIndex >= 0) {
            m_inputText = m_inputHistory[static_cast<size_t>(m_historyBrowseIndex)];
        } else {
            m_inputText = m_historyDraft;
            m_historyDraft.clear();
        }
        Invalidate();
        return true;
    }

    if (virtualKey == VK_BACK && m_activeInputField != InputField_None) {
        if (std::string* const activeBuffer = GetActiveInputBuffer(); activeBuffer && !activeBuffer->empty()) {
            ro::chat::EraseLastCharacter(*activeBuffer);
            if (m_activeInputField == InputField_WhisperTarget) m_whisperTargetWireName.clear();
            Invalidate();
        }
        return true;
    }

    if (virtualKey == VK_ESCAPE && m_activeInputField != InputField_None) {
        SetActiveInputField(InputField_None);
        return true;
    }

    return false;
}

bool UINewChatWnd::HandleChar(char c)
{
    if (m_activeInputField == InputField_None) {
        return false;
    }

    if (c == '\b' || c == '\r' || c == '\n') {
        return true;
    }

    if (static_cast<unsigned char>(c) < 0x20u) {
        return false;
    }

    std::string* const activeBuffer = GetActiveInputBuffer();
    if (!activeBuffer) {
        return false;
    }

    if (m_activeInputField == InputField_WhisperTarget) {
        if (activeBuffer->size() >= kMaxWhisperTargetUtf8Bytes) return true;
        if ((static_cast<unsigned char>(c) & 0xc0) != 0x80 &&
            std::count_if(activeBuffer->begin(), activeBuffer->end(), [](unsigned char byte) {
                return (byte & 0xc0) != 0x80;
            }) >= static_cast<std::ptrdiff_t>(kMaxWhisperTargetChars)) return true;
        m_whisperTargetWireName.clear();
    } else if (activeBuffer->size() >= kMaxInputChars) {
        return true;
    }

    *activeBuffer += c;
    Invalidate();
    return true;
}

bool UINewChatWnd::IsWhisperTargetActive() const
{
    return m_activeInputField == InputField_WhisperTarget;
}

bool UINewChatWnd::IsMessageInputActive() const
{
    return m_activeInputField == InputField_Message;
}

bool UINewChatWnd::IsInputActive() const
{
    return m_activeInputField != InputField_None;
}

void UINewChatWnd::Layout()
{
    int minWidth = kChatWindowMinWidth;
    int minHeight = kChatWindowMinHeight;
    int maxWidth = kChatDefaultWindowWidth;
    int maxHeight = kChatDefaultWindowHeight;
    GetChatWindowSizeLimits(&minWidth, &minHeight, &maxWidth, &maxHeight);

    const int nextWidth = std::clamp(m_w > 0 ? m_w : kChatDefaultWindowWidth, minWidth, maxWidth);
    const int nextHeight = ChatHeight(m_expansionState);
    const bool sizeChanged = nextWidth != m_w || nextHeight != m_h;
    if (sizeChanged) Resize(nextWidth, nextHeight);
    // SetState preserves the old bottom even when the new top is off-screen.
    // Only actual pointer movement applies the existing viewport drag clamp.
    if (sizeChanged) {
        RefreshVisibleLines(GetTickCount());
    }
}

void UINewChatWnd::AdjustScroll(int delta) { ScrollSourceHistory(-delta); }
void UINewChatWnd::ClampScrollOffset() {}

void UINewChatWnd::ResetTabDefaults()
{
    for (int index = 0; index < kChatTabCount; ++index) {
        ResetTabDefault(index);
    }
}

void UINewChatWnd::ResetTabDefault(int index)
{
    if (index < 0 || index >= kChatTabCount) {
        return;
    }
    m_tabChannelMasks[static_cast<size_t>(index)] = kChatTabPresets[static_cast<size_t>(index)].channelMask;
}

void UINewChatWnd::SetActiveTab(int index)
{
    const int clampedIndex = std::clamp(index, 0, kChatTabCount - 1);
    if (m_activeTab == clampedIndex) {
        return;
    }

    m_activeTab = clampedIndex;
    m_scrollLineOffset = 0;
    SaveSettings();
    RefreshVisibleLines(GetTickCount());
    Invalidate();
}

void UINewChatWnd::SetConfigVisible(bool visible)
{
    const int nextVisible = visible ? 1 : 0;
    if (m_configVisible == nextVisible) {
        return;
    }

    m_configVisible = nextVisible;
    if (m_configVisible == 0) {
        m_transparencyDragActive = 0;
    }
    Invalidate();
}

void UINewChatWnd::SetWindowOpacityPercent(int value)
{
    const int clampedValue = ClampChatWindowOpacityPercent(value);
    if (m_windowOpacityPercent == clampedValue) {
        return;
    }

    m_windowOpacityPercent = clampedValue;
    SaveSettings();
    Invalidate();
}

void UINewChatWnd::SetIdleOpacityPercent(int value)
{
    const int clampedValue = ClampChatWindowOpacityPercent(value);
    if (m_idleOpacityPercent == clampedValue) {
        return;
    }

    m_idleOpacityPercent = clampedValue;
    SaveSettings();
    Invalidate();
}

void UINewChatWnd::UpdateWindowOpacityFromPointer(int x, const RECT& trackRect, bool idle)
{
    const int trackWidth = trackRect.right - trackRect.left - kChatSliderThumbWidth;
    if (trackWidth <= 0) {
        return;
    }

    const int clampedX = std::clamp(x - static_cast<int>(trackRect.left) - kChatSliderThumbWidth / 2, 0, trackWidth);
    const double t = static_cast<double>(clampedX) / static_cast<double>(trackWidth);
    const int value = static_cast<int>(std::lround(kChatWindowOpacityMin + t * (kChatWindowOpacityMax - kChatWindowOpacityMin)));
    if (idle) {
        SetIdleOpacityPercent(value);
    } else {
        SetWindowOpacityPercent(value);
    }
}

void UINewChatWnd::SetActiveInputField(ActiveInputField field)
{
    if (m_activeInputField == field) {
        return;
    }

    m_activeInputField = field;
    Invalidate();
}

std::string* UINewChatWnd::GetActiveInputBuffer()
{
    switch (m_activeInputField) {
    case InputField_WhisperTarget:
        return &m_whisperTargetText;
    case InputField_Message:
        return &m_inputText;
    default:
        return nullptr;
    }
}

bool UINewChatWnd::SubmitInput()
{
    const std::string text(m_inputText.c_str());
    // Source118 copies, stores history/changes editor text, then reasserts
    // common edit focus before empty/English checks and synchronous dispatch.
    AddInputHistory(text);
    SetActiveInputField(InputField_Message);
    SetWindowFocused(true);
    g_windowMgr.m_editWindow=this;
    Invalidate();
    if(text.empty())return true;
    if(g_serviceType==ServiceAmerica && std::any_of(text.begin(),text.end(),[](unsigned char c){return c>=0x80;})){
        ro::UiMessageStrings table;table.Load();const auto notice=table.Get(190,"Only English text is allowed.");
        g_windowMgr.SendMsg(1,reinterpret_cast<msgparam_t>(notice.c_str()),255);return false;
    }
    std::string target;
    if (text.front() != '/') {
        if (!m_whisperTargetWireName.empty()) {
            target = m_whisperTargetWireName;
        } else if (!m_whisperTargetText.empty()) {
            auto encoded = ro::EncodeSourceName(m_whisperTargetText);
            if (!encoded) return false;
            target = std::move(*encoded);
        }
    }
    return g_modeMgr.SendMsg(CGameMode::GameMsg_SubmitChat,reinterpret_cast<msgparam_t>(text.c_str()),
        reinterpret_cast<msgparam_t>(target.c_str()),0)!=0;
}

void UINewChatWnd::AddInputHistory(const std::string& text)
{
    if(text.empty())return;
    // Public port history is newest-first; map the source oldest-first cursor
    // onto m_historyBrowseIndex. Duplicates are retained, not deduplicated.
    if(m_historyBrowseIndex<0 || m_historyBrowseIndex>=static_cast<int>(m_inputHistory.size())){
        if(m_inputHistory.size()>=kMaxInputHistory)m_inputHistory.pop_back();
        m_inputHistory.insert(m_inputHistory.begin(),text);
        m_historyBrowseIndex=-1;m_inputText.clear();
    }else{
        m_inputHistory[static_cast<std::size_t>(m_historyBrowseIndex)]=text;
        --m_historyBrowseIndex;
        m_inputText=m_historyBrowseIndex<0?"":m_inputHistory[static_cast<std::size_t>(m_historyBrowseIndex)];
    }
    if(m_historyBrowseIndex<0)m_historyDraft.clear();
}

void UINewChatWnd::RestorePersistentState(const std::vector<std::string>& inputHistory,
    const std::string& whisperTargetText,
    const std::string& inputText,
    int activeInputField,
    int scrollLineOffset,
    const std::string& whisperTargetWireName)
{
    m_inputHistory = inputHistory;
    if (m_inputHistory.size() > kMaxInputHistory) {
        m_inputHistory.resize(kMaxInputHistory);
    }
    m_whisperTargetText = ro::chat::CleanInput(whisperTargetText, kMaxWhisperTargetChars, kMaxWhisperTargetUtf8Bytes);
    m_whisperTargetWireName = whisperTargetWireName;
    m_inputText = ro::chat::CleanInput(inputText,kMaxInputChars,kMaxInputChars);
    switch (activeInputField) {
    case InputField_WhisperTarget:
        m_activeInputField = InputField_WhisperTarget;
        break;
    case InputField_Message:
        m_activeInputField = InputField_Message;
        break;
    default:
        m_activeInputField = InputField_None;
        break;
    }
    m_historyBrowseIndex = -1;
    m_historyDraft.clear();
    m_scrollLineOffset = scrollLineOffset;
    ClampScrollOffset();
    RefreshVisibleLines(GetTickCount());
    Invalidate();
}

void UINewChatWnd::RestoreSourcePlacement()
{
    const RECT client=GetChatLogicalClientRect();
    // Source message34 validates against the CURRENT physical height before
    // SetState changes height while preserving the bottom anchor.
    int x=g_windowMgr.m_chatWndX,y=g_windowMgr.m_chatWndY;
    if(x<0 || y<0 || static_cast<long long>(x)+m_w>client.right
        || static_cast<long long>(y)+m_h>client.bottom){
        x=0;y=static_cast<int>(client.bottom)-m_h;
        g_windowMgr.m_chatWndX=x;g_windowMgr.m_chatWndY=y;
    }
    Move(x,y);
    SetState(g_windowMgr.m_chatWndStatus);
    g_windowMgr.PlaceRestoredFrame(*this, m_x, m_y);
}

void UINewChatWnd::StoreInfo()
{
    g_windowMgr.m_chatWndStatus = m_expansionState;
    g_windowMgr.m_chatWndHeight = m_h;
    g_windowMgr.m_chatWndX = m_x;
    g_windowMgr.m_chatWndY = m_y;
    SaveSettings();
}

void UINewChatWnd::StickOnOff(bool sticky)
{
    if (g_windowMgr.m_chatWndStickOn != sticky) {
        g_windowMgr.m_chatWndStickOn = sticky;
        if (sticky) {
            if (m_savedExpansionState == 0) m_savedExpansionState = 1;
            m_sourceTab = 0;
            SetState(m_savedExpansionState);
        } else {
            m_savedExpansionState = m_expansionState;
            SetState(0);
        }
    }
    if (g_windowMgr.m_chatWnd == this) g_windowMgr.UpdateChatAuxiliaryVisibility();
    Invalidate();
}

void UINewChatWnd::SetShow(int show)
{
    if (!show && m_sourceCombo) {
        g_windowMgr.DeleteWindow(m_sourceCombo);
    }
    if (!show && (IsQtPointerCaptured() || g_windowMgr.m_captureWindow == this)) {
        CancelPointerCapture();
        if (g_hMainWnd && GetCapture() == g_hMainWnd) ReleaseCapture();
    }
    UIWindow::SetShow(show);
    if (show) g_windowMgr.PublishFrameSnapPeer(this);
    else g_windowMgr.RemoveFrameSnapPeer(this);
    if (g_windowMgr.m_chatWnd == this) StickOnOff(g_windowMgr.m_chatWndStickOn);
}

void UINewChatWnd::Move(int x, int y)
{
    UIWindow::Move(x, y);
    if (m_sourceCombo) m_sourceCombo->RefreshPlacement();
    g_windowMgr.PublishFrameSnapPeer(this);
    if (g_windowMgr.m_chatWnd == this) g_windowMgr.UpdateChatAuxiliaryVisibility();
}

void UINewChatWnd::SetState(int requested)
{
    // Qt stores frame capture locally; native input also has the manager
    // pointer. Inline resizer/slider captures represent source child controls.
    const bool frameCaptured = (g_windowMgr.m_captureWindow == this || m_dragArmed || m_isDragging)
        && m_resizeEdges == ChatResizeEdge_None && m_transparencyDragActive == 0 && !m_stickyControlDispatch && !m_historyPointerDown && !m_sourceScrollDragging;
    if (frameCaptured) return;
    const int bottom = m_y + m_h;
    m_expansionState = ro::chat::NormalizeState(requested);
    const int height = ChatHeight(m_expansionState);
    Resize(m_w, height);
    if (m_expansionState != 0) {
        const int historyHeight = height - kHeaderHeight - kComposerHeight;
        m_sourceViewHeights[m_sourceTab] = historyHeight;
        m_sourceViews[m_sourceTab].Resize(historyHeight / kChatLineHeight, static_cast<int>(m_sourceHistory[m_sourceTab].size()));
    }
    Move(m_x, bottom - height);
    RefreshVisibleLines(GetTickCount());
    Invalidate();
}

void UINewChatWnd::CancelPointerCapture()
{
    if (m_sourceCombo) {
        m_sourceCombo->CancelPointerCapture();
    }
    m_comboPressed = 0;
    SetComboHover(0);
    m_dragArmed = m_isDragging = m_transparencyDragActive = 0;
    m_historyPointerDown = m_sourceScrollDragging = false;
    m_sourceScrollTab=-1;
    m_resizeEdges = ChatResizeEdge_None;
    if (g_windowMgr.m_captureWindow == this) g_windowMgr.m_captureWindow = nullptr;
}

void UINewChatWnd::RememberWhisperTarget(const std::string& target)
{
    if(std::find(m_whisperTargets.begin(),m_whisperTargets.end(),target)!=m_whisperTargets.end())return;
    m_whisperTargets.push_back(target);
    if(m_whisperTargetHistoryIndex>=static_cast<int>(m_whisperTargets.size())-1)m_whisperTargetHistoryIndex=static_cast<int>(m_whisperTargets.size());
}

void UINewChatWnd::SelectWhisperTarget(const std::string& target)
{
    if (!target.empty()) RememberWhisperTarget(target);
    const auto selected = std::find(m_whisperTargets.begin(), m_whisperTargets.end(), target);
    m_whisperTargetHistoryIndex = static_cast<int>(selected - m_whisperTargets.begin());
    SetQtInputText(InputField_WhisperTarget, ro::DecodeSourceName(target));
    m_whisperTargetWireName = target;
    SetActiveInputField(InputField_Message);
    g_windowMgr.m_editWindow = this;
}

msgresult_t UINewChatWnd::SendMsg(UIWindow* sender, int msg, msgparam_t value, msgparam_t detail, msgparam_t extra)
{
    switch (msg) {
    case 34: RestoreSourcePlacement(); return 0;
    case 3: ScrollSourceHistory(1 - m_sourceViews[m_sourceTab].rows); return 0;
    case 4: ScrollSourceHistory(m_sourceViews[m_sourceTab].rows - 1); return 0;
    case 37:
    case 115:
        ReceiveSourceNotice(reinterpret_cast<const char*>(value), ro::chat::ColorRefToUiRgb(static_cast<u32>(detail)),
            msg == 37 ? ro::chat::NoticeRoute::Normal : ro::chat::NoticeRoute::Command,
            static_cast<ro::chat::NoticeType>(extra));
        return 0;
    case 6:
        if (value == kWhisperComboButton || value == kDestinationComboButton) {
            OpenSourceCombo(static_cast<int>(value));
            return 0;
        }
        if (value==127) {g_windowMgr.ToggleWindow(UIWindowMgr::WID_BATTLEMSGOPTION);return 0;}
        if (value == 281 && detail) {
            const std::string target(reinterpret_cast<const char*>(detail));
            SelectWhisperTarget(target);
            FocusQtInput(InputField_Message);
        }
        else if (value == 291) StickOnOff(true);
        else if (value == 292) StickOnOff(false);
        return 0;
    case 2:
        if (g_windowMgr.m_chatWndStickOn) SetState(ro::chat::CycleState(m_expansionState, value != 0));
        return 0;
    case 14:
        if (value == 2 && g_windowMgr.m_chatWndStickOn) {
            const int next = ro::chat::StateFromRequestedHeight(static_cast<int>(extra));
            if (next != m_expansionState) SetState(next);
        }
        return 0;
    case 15: SetState(static_cast<int>(value)); return 0;
    case 16:
        if (g_windowMgr.m_chatWndStickOn && m_expansionState == 0) SetState(1);
        return 0;
    default: return UIWindow::SendMsg(sender, msg, value, detail, extra);
    }
}

ChatWindowLayoutDisplay UINewChatWnd::GetLayoutDisplay() const
{
    const auto rects = BuildChatLayoutRects(0, 0, m_w, m_h, m_sourceTitleWidth, m_sourceViewHeights[m_sourceTab]);
    ChatWindowLayoutDisplay display{rects.header, rects.history, rects.whisperInput, rects.messageInput, rects.gearButton, rects.stickButton, rects.tabs};
    display.settings = rects.settings;
    display.whisperComboButton = rects.whisperComboButton;
    display.destinationComboButton = rects.destinationComboButton;
    display.whisperComboUri = GetComboButtonArt(kWhisperComboButton).uri.c_str();
    display.destinationComboUri = GetComboButtonArt(kDestinationComboButton).uri.c_str();
    display.whisperComboState=m_comboHovered==kWhisperComboButton?(m_comboPressed==kWhisperComboButton?2:1):0;
    display.destinationComboState=m_comboHovered==kDestinationComboButton?(m_comboPressed==kDestinationComboButton?2:1):0;
    if (m_expansionState!=0) display.battleOptionButton={2*m_sourceTitleWidth+9,3,2*m_sourceTitleWidth+29,23};
    const auto state = GetScrollBarState();
    if (state.visible) {
        display.scrollTrack={rects.history.right-13,rects.history.top,rects.history.right,rects.history.bottom};
        const auto bars=ro::chat::ScrollLayout(display.scrollTrack,GetSourceScrollBar());
        display.scrollThumb=bars.thumb;display.scrollUp=bars.up;display.scrollDown=bars.down;
    }
    return display;
}
