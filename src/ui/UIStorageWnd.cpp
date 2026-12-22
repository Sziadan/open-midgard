#include "UiMetrics.h"
#include "UIStorageWnd.h"
#include "core/SettingsIni.h"

#include "gamemode/GameMode.h"
#include "UIEquipWnd.h"
#include "UIItemWnd.h"
#include "UINpcInputWnd.h"
#include "UIShortCutWnd.h"
#include "UIWindowMgr.h"
#include "core/File.h"
#include "item/Item.h"
#include "item/ItemTab.h"
#include "main/WinMain.h"
#include "qtui/QtUiRuntime.h"
#include "render/DC.h"
#include "res/Bitmap.h"
#include "render/DrawUtil.h"
#include "session/Session.h"
#include "ui/UIWindow.h"

#include <windows.h>

#if RO_ENABLE_QT6_UI
#include <QFont>
#include <QFontMetrics>
#include <QImage>
#include <QPainter>
#include <QString>
#endif

#include <algorithm>
#include <array>
#include <cctype>
#include <cstdio>
#include <cstring>
#include <list>
#include <string>
#include <vector>

#if RO_PLATFORM_WINDOWS
#pragma comment(lib, "msimg32.lib")
#endif

namespace {

constexpr int kWindowWidth = 360;
constexpr int kWindowHeight = 318;
constexpr int kMiniHeight = 34;
constexpr int kTitleBarHeight = uiMetrics::titleHeight;
constexpr int kGridLeft = 36;
constexpr int kGridTop = 17;
constexpr int kGridCell = 26;
constexpr int kGridRightMargin = 20;
constexpr int kGridBottomMargin = 21;
constexpr char kWholeStackKey[] = "StorageCartWholeStack";

bool& WholeStackSetting()
{
    static bool checked = LoadSettingsIniInt("UIWindows", kWholeStackKey, 0) != 0;
    return checked;
}
constexpr int kListHeaderHeight = 18;
constexpr int kListIconSize = 20;
constexpr int kListIconInset = 4;
constexpr int kListTextInset = 8;
constexpr int kListQuantityWidth = 52;
constexpr int kTabWidth = 32;
constexpr int kTabHeight = 82;
constexpr int kTabCount = 3;
constexpr int kDefaultStorageSlotCapacity = 100;
constexpr int kQtButtonWidth = 12;
constexpr int kQtButtonHeight = 11;
constexpr int kButtonIdBase = 134;
constexpr int kButtonIdClose = 135;
constexpr int kButtonIdMini = 136;
constexpr const char* kUiKorPrefix =
    "texture\\"
    "\xC0\xAF\xC0\xFA\xC0\xCE\xC5\xCD\xC6\xE4\xC0\xCC\xBD\xBA"
    "\\";

std::string ToLowerAscii(std::string value)
{
    std::transform(value.begin(), value.end(), value.begin(), [](unsigned char ch) {
        if (ch >= 'A' && ch <= 'Z') {
            return static_cast<char>(ch - 'A' + 'a');
        }
        return static_cast<char>(ch);
    });
    return value;
}

std::string NormalizeSlash(std::string value)
{
    std::replace(value.begin(), value.end(), '/', '\\');
    return value;
}

void HashTokenValue(unsigned long long* hash, unsigned long long value)
{
    if (!hash) {
        return;
    }
    *hash ^= value;
    *hash *= 1099511628211ull;
}

void HashTokenString(unsigned long long* hash, const std::string& value)
{
    if (!hash) {
        return;
    }
    for (unsigned char ch : value) {
        HashTokenValue(hash, static_cast<unsigned long long>(ch));
    }
    HashTokenValue(hash, 0xFFull);
}

RECT MakeItemRect(int x, int y, int left, int top, int width, int height)
{
    RECT rect{ x + left, y + top, x + left + width, y + top + height };
    return rect;
}

bool IsPointInRect(const RECT& rect, int x, int y)
{
    return x >= rect.left && x < rect.right && y >= rect.top && y < rect.bottom;
}

void AddUniqueCandidate(std::vector<std::string>& out, const std::string& raw)
{
    if (raw.empty()) {
        return;
    }

    const std::string normalized = NormalizeSlash(raw);
    const std::string lowered = ToLowerAscii(normalized);
    for (const std::string& existing : out) {
        if (ToLowerAscii(existing) == lowered) {
            return;
        }
    }
    out.push_back(normalized);
}

std::vector<std::string> BuildUiAssetCandidates(const char* fileName)
{
    std::vector<std::string> out;
    if (!fileName || !*fileName) {
        return out;
    }

    const char* prefixes[] = {
        "",
        "skin\\default\\",
        "skin\\default\\basic_interface\\",
        "texture\\",
        "texture\\interface\\",
        "texture\\interface\\basic_interface\\",
        "data\\",
        "data\\texture\\",
        "data\\texture\\interface\\",
        "data\\texture\\interface\\basic_interface\\",
        nullptr
    };

    std::string base = NormalizeSlash(fileName);
    AddUniqueCandidate(out, base);

    std::string filenameOnly = base;
    const size_t slashPos = filenameOnly.find_last_of('\\');
    if (slashPos != std::string::npos && slashPos + 1 < filenameOnly.size()) {
        filenameOnly = filenameOnly.substr(slashPos + 1);
    }

    for (int index = 0; prefixes[index]; ++index) {
        AddUniqueCandidate(out, std::string(prefixes[index]) + filenameOnly);
    }

    return out;
}

std::string ResolveUiAssetPath(const char* fileName)
{
    for (const std::string& candidate : BuildUiAssetCandidates(fileName)) {
        if (g_fileMgr.IsDataExist(candidate.c_str())) {
            return candidate;
        }
    }
    return NormalizeSlash(fileName ? fileName : "");
}

shopui::BitmapPixels LoadBitmapPixelsFromGameData(const std::string& path)
{
    return shopui::LoadBitmapPixelsFromGameData(path, true);
}

void DrawBitmapPixelsStretched(HDC target, const shopui::BitmapPixels& bitmap, const RECT& dst)
{
    if (!target || !bitmap.IsValid() || dst.right <= dst.left || dst.bottom <= dst.top) {
        return;
    }
    AlphaBlendArgbToHdc(target,
                        dst.left,
                        dst.top,
                        dst.right - dst.left,
                        dst.bottom - dst.top,
                        bitmap.pixels.data(),
                        bitmap.width,
                        bitmap.height);
}

void FillRectColor(HDC hdc, const RECT& rect, COLORREF color)
{
    HBRUSH brush = CreateSolidBrush(color);
    FillRect(hdc, &rect, brush);
    DeleteObject(brush);
}

void FrameRectColor(HDC hdc, const RECT& rect, COLORREF color)
{
    HBRUSH brush = CreateSolidBrush(color);
    FrameRect(hdc, &rect, brush);
    DeleteObject(brush);
}

void FillRectAlpha(HDC target, const RECT& rect, COLORREF color, BYTE alpha)
{
    if (!target || rect.right <= rect.left || rect.bottom <= rect.top) {
        return;
    }

    const int width = rect.right - rect.left;
    const int height = rect.bottom - rect.top;
    if (width <= 0 || height <= 0) {
        return;
    }

    const unsigned int red = GetRValue(color);
    const unsigned int green = GetGValue(color);
    const unsigned int blue = GetBValue(color);
    const unsigned int premultipliedPixel =
        (static_cast<unsigned int>(alpha) << 24)
        | ((red * alpha / 255u) << 16)
        | ((green * alpha / 255u) << 8)
        | (blue * alpha / 255u);
    std::vector<unsigned int> pixels(static_cast<size_t>(width) * static_cast<size_t>(height), premultipliedPixel);

    AlphaBlendArgbToHdc(target,
        rect.left,
        rect.top,
        width,
        height,
        pixels.data(),
        width,
        height);
}

#if RO_ENABLE_QT6_UI
QFont BuildItemWindowFontFromHdc(HDC hdc, const char* fallbackFamily = "MS Sans Serif", int fallbackPixelSize = 13)
{
    LOGFONTA logFont{};
    if (hdc) {
        if (HGDIOBJ fontObject = GetCurrentObject(hdc, OBJ_FONT)) {
            GetObjectA(fontObject, sizeof(logFont), &logFont);
        }
    }

    const QString family = logFont.lfFaceName[0] != '\0'
        ? QString::fromLocal8Bit(logFont.lfFaceName)
        : QString::fromLocal8Bit(fallbackFamily);
    QFont font(family);
    font.setPixelSize(logFont.lfHeight != 0 ? (std::max)(1, static_cast<int>(std::abs(logFont.lfHeight))) : fallbackPixelSize);
    font.setBold(logFont.lfWeight >= FW_BOLD);
    font.setStyleStrategy(QFont::NoAntialias);
    return font;
}

Qt::Alignment ToQtItemTextAlignment(UINT format)
{
    Qt::Alignment alignment = Qt::AlignLeft | Qt::AlignTop;
    if (format & DT_CENTER) {
        alignment &= ~Qt::AlignLeft;
        alignment |= Qt::AlignHCenter;
    } else if (format & DT_RIGHT) {
        alignment &= ~Qt::AlignLeft;
        alignment |= Qt::AlignRight;
    }

    if (format & DT_VCENTER) {
        alignment &= ~Qt::AlignTop;
        alignment |= Qt::AlignVCenter;
    } else if (format & DT_BOTTOM) {
        alignment &= ~Qt::AlignTop;
        alignment |= Qt::AlignBottom;
    }

    return alignment;
}

void DrawItemWindowTextQt(HDC hdc, const RECT& rect, const std::string& text, COLORREF color, UINT format)
{
    if (!hdc || text.empty() || rect.right <= rect.left || rect.bottom <= rect.top) {
        return;
    }

    QString label = QString::fromLocal8Bit(text.c_str());
    if (label.isEmpty()) {
        return;
    }

    const int width = rect.right - rect.left;
    const int height = rect.bottom - rect.top;
    const QFont font = BuildItemWindowFontFromHdc(hdc);
    if (format & DT_END_ELLIPSIS) {
        const QFontMetrics metrics(font);
        label = metrics.elidedText(label, Qt::ElideRight, width);
    }

    std::vector<unsigned int> pixels(static_cast<size_t>(width) * static_cast<size_t>(height), 0u);
    QImage image(reinterpret_cast<uchar*>(pixels.data()), width, height, width * static_cast<int>(sizeof(unsigned int)), QImage::Format_ARGB32);
    if (image.isNull()) {
        return;
    }

    QPainter painter(&image);
    painter.setRenderHint(QPainter::Antialiasing, false);
    painter.setRenderHint(QPainter::TextAntialiasing, false);
    painter.setFont(font);
    painter.setPen(QColor(GetRValue(color), GetGValue(color), GetBValue(color)));
    painter.drawText(QRect(0, 0, width, height), ToQtItemTextAlignment(format) | Qt::TextSingleLine, label);
    AlphaBlendArgbToHdc(hdc, rect.left, rect.top, width, height, pixels.data(), width, height);
}

QFont BuildItemTooltipFont()
{
    QFont font(QStringLiteral("MS Sans Serif"));
    font.setPixelSize(14);
    font.setStyleStrategy(QFont::NoAntialias);
    return font;
}
#endif

void DrawWindowText(HDC hdc, int x, int y, const std::string& text, COLORREF color, UINT format = DT_LEFT | DT_TOP | DT_SINGLELINE)
{
    if (!hdc || text.empty()) {
        return;
    }

    SetBkMode(hdc, TRANSPARENT);
    SetTextColor(hdc, color);
    RECT rect{ x, y, x + 240, y + 24 };
    HGDIOBJ oldFont = SelectObject(hdc, GetStockObject(DEFAULT_GUI_FONT));
#if RO_ENABLE_QT6_UI
    DrawItemWindowTextQt(hdc, rect, text, color, format);
#else
    DrawTextA(hdc, text.c_str(), -1, &rect, format);
#endif
    SelectObject(hdc, oldFont);
}

void DrawWindowTextRect(HDC hdc, const RECT& rect, const std::string& text, COLORREF color, UINT format)
{
    if (!hdc || text.empty() || rect.right <= rect.left || rect.bottom <= rect.top) {
        return;
    }

    static HFONT s_sharpUiFont = nullptr;
    if (!s_sharpUiFont) {
        s_sharpUiFont = CreateFontA(
            -11,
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
            NONANTIALIASED_QUALITY,
            DEFAULT_PITCH | FF_DONTCARE,
            "MS Sans Serif");
    }

    RECT drawRect = rect;
    SetBkMode(hdc, TRANSPARENT);
    SetTextColor(hdc, color);
    HGDIOBJ oldFont = SelectObject(hdc, s_sharpUiFont ? s_sharpUiFont : GetStockObject(DEFAULT_GUI_FONT));
#if RO_ENABLE_QT6_UI
    DrawItemWindowTextQt(hdc, drawRect, text, color, format);
#else
    DrawTextA(hdc, text.c_str(), -1, &drawRect, format);
#endif
    SelectObject(hdc, oldFont);
}

bool ItemBelongsToTab(const ITEM_INFO& item, int tabIndex)
{
    return ro::item::ItemTypeBelongsToTab(item.m_itemType, tabIndex);
}


std::string BuildShortItemLabel(const ITEM_INFO& item)
{
    std::string shortName = item.GetDisplayName();
    if (shortName.size() > 6) {
        shortName.resize(6);
    }
    return shortName;
}

void DrawItemSlot(HDC hdc,
    const shopui::BitmapPixels& slotBitmap,
    const shopui::BitmapPixels& hoverBitmap,
    const shopui::BitmapPixels* iconBitmap,
    const RECT& cellRect,
    const ITEM_INFO* item,
    bool hovered)
{
    (void)slotBitmap;

    FillRectColor(hdc, cellRect, hovered ? RGB(228, 221, 206) : RGB(246, 239, 228));
    FrameRectColor(hdc, cellRect, hovered ? RGB(155, 127, 86) : RGB(171, 156, 134));

    if (!item) {
        return;
    }

    (void)hoverBitmap;

    const int iconTop = cellRect.top + ((cellRect.bottom - cellRect.top - kListIconSize) / 2);
    RECT iconBoxRect{ cellRect.left + kListIconInset, iconTop, cellRect.left + kListIconInset + kListIconSize, iconTop + kListIconSize };
    FillRectColor(hdc, iconBoxRect, RGB(235, 228, 214));
    FrameRectColor(hdc, iconBoxRect, RGB(165, 152, 130));

    if (iconBitmap && iconBitmap->IsValid()) {
        RECT iconRect{ iconBoxRect.left + 1, iconBoxRect.top + 1, iconBoxRect.right - 1, iconBoxRect.bottom - 1 };
        shopui::DrawBitmapPixelsTransparent(hdc, *iconBitmap, iconRect);
    } else {
        std::string shortName = BuildShortItemLabel(*item);
        RECT iconTextRect{ iconBoxRect.left + 1, iconBoxRect.top + 1, iconBoxRect.right - 1, iconBoxRect.bottom - 1 };
        DrawWindowTextRect(hdc, iconTextRect, shortName, RGB(0, 0, 0), DT_CENTER | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX | DT_END_ELLIPSIS);
    }

    const RECT nameRect{
        iconBoxRect.right + kListTextInset,
        cellRect.top + 4,
        cellRect.right - kListQuantityWidth - 8,
        cellRect.bottom - 4
    };
    DrawWindowTextRect(
        hdc,
        nameRect,
        shopui::GetItemDisplayName(*item),
        RGB(32, 28, 22),
        DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX | DT_END_ELLIPSIS);

    const std::string countText = std::to_string((std::max)(1, item->m_num));
    const RECT countRect{ cellRect.right - kListQuantityWidth, cellRect.top + 4, cellRect.right - 6, cellRect.bottom - 4 };
    DrawWindowTextRect(hdc, countRect, countText, RGB(90, 64, 32), DT_RIGHT | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX);

}

void DrawItemHoverTooltip(HDC hdc, const RECT& clientRect, const RECT& itemRect, const ITEM_INFO& item)
{
    const std::string tooltipText = shopui::BuildItemHoverText(item);
#if RO_ENABLE_QT6_UI
    const QFont font = BuildItemTooltipFont();
    const QString label = QString::fromLocal8Bit(tooltipText.c_str());
    const QFontMetrics metrics(font);
    const int textWidth = metrics.horizontalAdvance(label);
    const int textHeight = metrics.height();
#else
    DrawDC drawDc(hdc);
    drawDc.SetFont(FONT_DEFAULT, 14, 0);
    SetBkMode(hdc, TRANSPARENT);

    SIZE textSize{};
    drawDc.GetTextExtentPoint32A(tooltipText.c_str(), static_cast<int>(tooltipText.size()), &textSize);
#endif

    const int tooltipPaddingX = 8;
    const int tooltipPaddingY = 6;
#if RO_ENABLE_QT6_UI
    const int tooltipHeight = textHeight + tooltipPaddingY * 2;
    const int tooltipWidth = textWidth + tooltipPaddingX * 2;
#else
    const int tooltipHeight = textSize.cy + tooltipPaddingY * 2;
    const int tooltipWidth = textSize.cx + tooltipPaddingX * 2;
#endif
    int tooltipLeft = itemRect.left + ((itemRect.right - itemRect.left) - tooltipWidth) / 2;
    int tooltipTop = itemRect.top - tooltipHeight + 2;
    const int minTooltipLeft = static_cast<int>(clientRect.left) + 2;
    const int maxTooltipLeft = static_cast<int>(clientRect.right) - tooltipWidth - 2;
    const int minTooltipTop = static_cast<int>(clientRect.top) + 2;
    tooltipLeft = (std::max)(minTooltipLeft, tooltipLeft);
    tooltipLeft = (std::min)(maxTooltipLeft, tooltipLeft);
    tooltipTop = (std::max)(minTooltipTop, tooltipTop);

    RECT tooltipRect{ tooltipLeft, tooltipTop, tooltipLeft + tooltipWidth, tooltipTop + tooltipHeight };
    FillRectAlpha(hdc, tooltipRect, RGB(48, 48, 48), 180);
    FrameRectColor(hdc, tooltipRect, RGB(96, 96, 96));
#if RO_ENABLE_QT6_UI
    const int width = tooltipRect.right - tooltipRect.left;
    const int height = tooltipRect.bottom - tooltipRect.top;
    std::vector<unsigned int> pixels(static_cast<size_t>(width) * static_cast<size_t>(height), 0u);
    QImage image(reinterpret_cast<uchar*>(pixels.data()), width, height, width * static_cast<int>(sizeof(unsigned int)), QImage::Format_ARGB32);
    if (image.isNull()) {
        return;
    }

    QPainter painter(&image);
    painter.setRenderHint(QPainter::Antialiasing, false);
    painter.setRenderHint(QPainter::TextAntialiasing, false);
    painter.setFont(font);
    painter.setPen(QColor::fromRgba(item.GetNameColorArgb()));
    painter.drawText(tooltipPaddingX, tooltipPaddingY + metrics.ascent(), label);
    AlphaBlendArgbToHdc(hdc, tooltipRect.left, tooltipRect.top, width, height, pixels.data(), width, height);
#else
    const unsigned int nameColor = item.GetNameColorArgb();
    drawDc.SetTextColor(RGB((nameColor >> 16) & 0xff, (nameColor >> 8) & 0xff, nameColor & 0xff));
    drawDc.TextOutA(tooltipRect.left + tooltipPaddingX,
        tooltipRect.top + tooltipPaddingY,
        tooltipText.c_str(),
        static_cast<int>(tooltipText.size()));
#endif
}

std::vector<std::string> BuildItemIconCandidates(const ITEM_INFO& item)
{
    std::vector<std::string> out;
    const std::string resource = item.GetResourceName();
    if (resource.empty()) {
        return out;
    }

    std::string stem = NormalizeSlash(resource);
    std::string filenameOnly = stem;
    const size_t slashPos = filenameOnly.find_last_of('\\');
    if (slashPos != std::string::npos && slashPos + 1 < filenameOnly.size()) {
        filenameOnly = filenameOnly.substr(slashPos + 1);
    }

    AddUniqueCandidate(out, stem);
    AddUniqueCandidate(out, stem + ".bmp");
    AddUniqueCandidate(out, filenameOnly);
    AddUniqueCandidate(out, filenameOnly + ".bmp");

    const char* prefixes[] = {
        kUiKorPrefix,
        "texture\\\xC0\xAF\xC0\xFA\xC0\xCE\xC5\xCD\xC6\xE4\xC0\xCC\xBD\xBA\\item\\",
        "data\\texture\\\xC0\xAF\xC0\xFA\xC0\xCE\xC5\xCD\xC6\xE4\xC0\xCC\xBD\xBA\\",
        "data\\texture\\\xC0\xAF\xC0\xFA\xC0\xCE\xC5\xCD\xC6\xE4\xC0\xCC\xBD\xBA\\item\\",
        "item\\",
        "texture\\item\\",
        "texture\\interface\\item\\",
        "data\\item\\",
        "data\\texture\\item\\",
        "data\\texture\\interface\\item\\",
        nullptr
    };

    for (int index = 0; prefixes[index]; ++index) {
        AddUniqueCandidate(out, std::string(prefixes[index]) + stem);
        AddUniqueCandidate(out, std::string(prefixes[index]) + stem + ".bmp");
        AddUniqueCandidate(out, std::string(prefixes[index]) + filenameOnly);
        AddUniqueCandidate(out, std::string(prefixes[index]) + filenameOnly + ".bmp");
    }

    return out;
}

} // namespace

UIStorageWnd::UIStorageWnd()
    : m_controlsCreated(false),
      m_currentTab(0),
      m_viewOffset(0),
      m_hoveredItemIndex(-1),
      m_fullHeight(kWindowHeight),
      m_hoverOverlayItem(nullptr),
      m_hoverOverlayRect{},
      m_systemButtons{ nullptr, nullptr, nullptr },
      m_backgroundLeft(),
      m_backgroundMid(),
      m_backgroundRight(),
      m_titleBarBitmap(),
      m_tabBitmaps{},
      m_hoverBitmap(),
      m_dragArmed(false),
      m_dragStartPoint{},
      m_dragItemId(0),
      m_dragItemIndex(0),
            m_dragItemCount(0),
      m_dragItemEquipLocation(0),
            m_isDraggingScrollThumb(false),
            m_scrollDragOffsetY(0),
      m_lastVisualStateToken(0ull),
      m_hasVisualStateToken(false)
{
    Create(kWindowWidth, LoadSettingsIniInt("UIWindows", "StorageWndMini", 0) == 1 ? kMiniHeight : kWindowHeight);
    Move(kWindowWidth + 8, 121);
    int savedX = m_x;
    int savedY = m_y;
    if (LoadUiWindowPlacement("StorageWnd", &savedX, &savedY)) {
        g_windowMgr.ClampWindowToClient(&savedX, &savedY, m_w, m_h);
        Move(savedX, savedY);
    }
}

UIStorageWnd::~UIStorageWnd()
{
    ReleaseAssets();
}

bool UIStorageWnd::WholeStack()
{
    return WholeStackSetting();
}

void UIStorageWnd::ToggleWholeStack()
{
    bool& checked = WholeStackSetting();
    checked = !checked;
    SaveSettingsIniInt("UIWindows", kWholeStackKey, checked);
    if (g_windowMgr.m_storageWnd) g_windowMgr.m_storageWnd->Invalidate();
}

bool UIStorageWnd::IsWholeStackPoint(int x, int y) const
{
    return !IsMiniMode() && x >= m_x + 8 && x < m_x + 120
        && y >= m_y + m_h - kGridBottomMargin && y < m_y + m_h;
}

bool UIStorageWnd::TransferItem(int message, unsigned index, int count, unsigned itemId)
{
    if (count <= 0) return false;
    if (count > 1 && !WholeStack() && !(GetKeyState(VK_SHIFT) & 0x8000)) {
        auto* input = static_cast<UINpcInputWnd*>(g_windowMgr.MakeWindow(UIWindowMgr::WID_NPCINPUTWND));
        if (!input) return false;
        const bool toCart = message == CGameMode::GameMsg_RequestStorageToCart;
        const char* label = toCart ? "Enter amount to move to cart"
            : message == CGameMode::GameMsg_RequestStorageStoreItem ? "Enter amount to store"
            : "Enter amount to retrieve";
        input->OpenGameNumberPrompt(label, message, index, toCart ? 1 : count, count, nullptr, itemId);
        return true;
    }
    return g_modeMgr.SendMsg(message, index, count, itemId) != 0;
}

void UIStorageWnd::SetShow(int show)
{
    m_stackPressed = false;
    UIWindow::SetShow(show);
    if (show != 0) {
        EnsureCreated();
        LayoutChildren();
    }
}

void UIStorageWnd::Move(int x, int y)
{
    UIWindow::Move(x, y);
    if (m_controlsCreated) {
        LayoutChildren();
    }
}

bool UIStorageWnd::IsUpdateNeed()
{
    if (m_show == 0) {
        return false;
    }
    if (m_isDirty != 0 || !m_hasVisualStateToken) {
        return true;
    }
    return BuildVisualStateToken() != m_lastVisualStateToken;
}

msgresult_t UIStorageWnd::SendMsg(UIWindow* sender, int msg, msgparam_t wparam, msgparam_t lparam, msgparam_t extra)
{
    (void)sender;
    (void)lparam;
    (void)extra;

    if (msg != 6) {
        return 0;
    }

    switch (wparam) {
    case kButtonIdBase:
        SetMiniMode(false);
        return 1;
    case kButtonIdMini:
        SetMiniMode(true);
        return 1;
    case kButtonIdClose:
        return g_modeMgr.SendMsg(CGameMode::GameMsg_RequestStorageClose, 0, 0, 0) != 0 ? 1 : 0;
    default:
        return 1;
    }
}

void UIStorageWnd::OnCreate(int x, int y)
{
    (void)x;
    (void)y;
    if (m_controlsCreated) {
        return;
    }

    m_controlsCreated = true;
    LoadAssets();

    struct ButtonSpec {
        const char* offName;
        const char* onName;
        int id;
        const char* tooltip;
    };

    const std::array<ButtonSpec, 3> specs = {{
        { "sys_base_off.bmp", "sys_base_on.bmp", kButtonIdBase, "Base" },
        { "sys_mini_off.bmp", "sys_mini_on.bmp", kButtonIdMini, "Mini" },
        { "sys_close_off.bmp", "sys_close_on.bmp", kButtonIdClose, "Close" },
    }};

    for (size_t index = 0; index < specs.size(); ++index) {
        auto* button = new UIBitmapButton();
        button->SetBitmapName(ResolveUiAssetPath(specs[index].offName).c_str(), 0);
        button->SetBitmapName(ResolveUiAssetPath(specs[index].onName).c_str(), 1);
        button->SetBitmapName(ResolveUiAssetPath(specs[index].onName).c_str(), 2);
        button->Create(button->m_bitmapWidth, button->m_bitmapHeight);
        button->m_id = specs[index].id;
        button->SetToolTip(specs[index].tooltip);
        AddChild(button);
        m_systemButtons[index] = button;
    }

    LayoutChildren();
}

void UIStorageWnd::OnDestroy()
{
}

void UIStorageWnd::OnDraw()
{
    if (m_show == 0) {
        return;
    }
    HDC hdc = AcquireDrawTarget();
    if (!hdc) {
        return;
    }
    DrawNativeToHdc(hdc);
    ReleaseDrawTarget(hdc);
}

void UIStorageWnd::DrawNativeToHdc(HDC hdc)
{
    if (!hdc || m_show == 0) {
        return;
    }
    EnsureCreated();
    RefreshVisibleItemsForInteractionState();
    if (m_h > kMiniHeight) {
        for (const VisibleItem& visibleItem : m_visibleItems) {
            if (visibleItem.item) {
                GetItemIcon(*visibleItem.item);
            }
        }
    }

    RECT windowRect{ m_x, m_y, m_x + m_w, m_y + m_h };
    FillRectColor(hdc, windowRect, RGB(255, 255, 255));

    const int bodyTop = m_y + kTitleBarHeight;
    RECT bodyRect{ m_x, bodyTop, m_x + m_w, m_y + m_h };
    FillRectColor(hdc, bodyRect, RGB(255, 255, 255));

    for (int yPos = bodyTop; yPos < m_y + m_h; yPos += 8) {
        RECT leftRect{ m_x, yPos, m_x + 20, std::min(yPos + 8, m_y + m_h) };
        RECT rightRect{ m_x + m_w - 20, yPos, m_x + m_w, std::min(yPos + 8, m_y + m_h) };
        DrawBitmapPixelsStretched(hdc, m_backgroundLeft, leftRect);
        DrawBitmapPixelsStretched(hdc, m_backgroundRight, rightRect);
    }

    const std::string titleText = GetTitleText();
    RECT titleStrip{ m_x, m_y, m_x + m_w, m_y + kTitleBarHeight };
    DrawBitmapPixelsStretched(hdc, m_titleBarBitmap, titleStrip);
    DrawWindowText(hdc, m_x + 18, m_y + 3, titleText, RGB(255, 255, 255));
    DrawWindowText(hdc, m_x + 17, m_y + 2, titleText, RGB(0, 0, 0));

    RECT activeTabStrip{ m_x, m_y + kGridTop, m_x + kTabWidth, m_y + kGridTop + kTabHeight };
    DrawBitmapPixelsStretched(hdc, m_tabBitmaps[m_currentTab], activeTabStrip);

    if (m_h > kMiniHeight) {
        RECT headerRect{ m_x + kGridLeft, m_y + kGridTop, m_x + m_w - kGridRightMargin, m_y + kGridTop + kListHeaderHeight };
        FillRectColor(hdc, headerRect, RGB(223, 214, 198));
        FrameRectColor(hdc, headerRect, RGB(182, 168, 145));

        RECT itemHeaderRect{ headerRect.left + 8, headerRect.top + 2, headerRect.right - kListQuantityWidth - 8, headerRect.bottom - 2 };
        RECT qtyHeaderRect{ headerRect.right - kListQuantityWidth, headerRect.top + 2, headerRect.right - 6, headerRect.bottom - 2 };
        DrawWindowTextRect(hdc, itemHeaderRect, "Item", RGB(74, 58, 36), DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX);
        DrawWindowTextRect(hdc, qtyHeaderRect, "Qty", RGB(74, 58, 36), DT_RIGHT | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX);

        const int columns = GetItemColumns();
        const int filteredItemCount = static_cast<int>(GetFilteredItems().size());

        for (size_t drawIndex = 0; drawIndex < m_visibleItems.size(); ++drawIndex) {
            const int itemIndex = m_viewOffset * columns + static_cast<int>(drawIndex);
            const RECT& cellRect = m_visibleItems[drawIndex].rect;
            const ITEM_INFO* const drawItem = m_visibleItems[drawIndex].item;
            const bool hovered = drawItem && itemIndex == m_hoveredItemIndex;
            DrawItemSlot(hdc,
                m_backgroundMid,
                m_hoverBitmap,
                drawItem ? GetItemIcon(*drawItem) : nullptr,
                cellRect,
                drawItem,
                hovered);

            if (hovered) {
                m_hoverOverlayItem = drawItem;
                m_hoverOverlayRect = cellRect;
            }
        }

        const int totalSlotCount = GetInventorySlotCapacity();
        RECT scrollbarRect{ m_x + m_w - 14, m_y + kGridTop + kListHeaderHeight, m_x + m_w - 4, m_y + m_h - kGridBottomMargin };
        FillRectColor(hdc, scrollbarRect, RGB(227, 231, 238));
        FrameRectColor(hdc, scrollbarRect, RGB(164, 173, 189));

        const int maxOffset = std::max(1, GetMaxViewOffset(filteredItemCount) + 1);
        const int trackHeight = scrollbarRect.bottom - scrollbarRect.top - 8;
        const int thumbHeight = std::max(14, trackHeight / maxOffset);
        const int thumbTop = scrollbarRect.top + 4 + ((trackHeight - thumbHeight) * m_viewOffset) / maxOffset;
        RECT thumbRect{ scrollbarRect.left + 2, thumbTop, scrollbarRect.right - 2, thumbTop + thumbHeight };
        FillRectColor(hdc, thumbRect, RGB(129, 146, 199));
        FrameRectColor(hdc, thumbRect, RGB(63, 86, 132));

        RECT footerRect{ m_x, m_y + m_h - kGridBottomMargin, m_x + m_w, m_y + m_h };
        FillRectColor(hdc, footerRect, RGB(221, 215, 202));
        FrameRectColor(hdc, footerRect, RGB(188, 180, 167));

        const int itemCount = GetInventoryItemCount();
        char footerText[32]{};
        std::snprintf(footerText, sizeof(footerText), "%d / %d", itemCount, totalSlotCount);
        DrawWindowText(hdc, m_x + 8, footerRect.top + 5, WholeStack() ? "[x] Whole stack" : "[ ] Whole stack", RGB(74, 74, 74));
        DrawWindowText(hdc, m_x + m_w - 50, footerRect.top + 5, footerText, RGB(74, 74, 74));
    }

    DrawChildrenToHdc(hdc);

    m_lastVisualStateToken = BuildVisualStateToken();
    m_hasVisualStateToken = true;
    m_isDirty = 0;
}

void UIStorageWnd::DrawHoverOverlay(HDC hdc, const RECT& clientRect) const
{
    if (IsQtUiRuntimeEnabled()) {
        return;
    }
    DrawNativeHoverOverlay(hdc, clientRect);
}

void UIStorageWnd::DrawNativeHoverOverlay(HDC hdc, const RECT& clientRect) const
{
    if (!hdc || m_show == 0 || !m_hoverOverlayItem) {
        return;
    }
    DrawItemHoverTooltip(hdc, clientRect, m_hoverOverlayRect, *m_hoverOverlayItem);
}

void UIStorageWnd::OnLBtnDblClk(int x, int y)
{
    if (y >= m_y && y < m_y + kTitleBarHeight) {
        SetMiniMode(m_h != kMiniHeight);
        return;
    }

    if (IsWholeStackPoint(x, y)) return;
    UpdateHoveredItem(x, y);
    if (m_hoveredItemIndex >= 0) {
        const std::vector<const ITEM_INFO*> filteredItems = GetFilteredItems();
        if (m_hoveredItemIndex < static_cast<int>(filteredItems.size())) {
            const ITEM_INFO* item = filteredItems[m_hoveredItemIndex];
            if (item && TransferItem(
                    CGameMode::GameMsg_RequestStorageWithdrawItem,
                    static_cast<int>(item->m_itemIndex),
                    (std::max)(1, item->m_num),
                    item->GetItemId()) != 0) {
                return;
            }
        }
    }

    UIFrameWnd::OnLBtnDblClk(x, y);
}

void UIStorageWnd::OnLBtnDown(int x, int y)
{
    m_dragArmed = false;
    m_stackPressed = IsWholeStackPoint(x, y);
    if (m_stackPressed) return;
    m_isDraggingScrollThumb = false;
    m_scrollDragOffsetY = 0;
    m_dragItemId = 0;
    m_dragItemIndex = 0;
    m_dragItemCount = 0;
    m_dragItemEquipLocation = 0;

    if (IsQtUiRuntimeEnabled()) {
        const RECT baseRect = MakeItemRect(m_x, m_y, m_w - 33, 3, kQtButtonWidth, kQtButtonHeight);
        const RECT miniRect = MakeItemRect(m_x, m_y, m_w - 33, 3, kQtButtonWidth, kQtButtonHeight);
        const RECT closeRect = MakeItemRect(m_x, m_y, m_w - 15, 3, kQtButtonWidth, kQtButtonHeight);
        if (IsPointInRect(baseRect, x, y) || IsPointInRect(miniRect, x, y) || IsPointInRect(closeRect, x, y)) {
            UIWindow::OnLBtnDown(x, y);
            return;
        }
    }

    if (y >= m_y && y < m_y + kTitleBarHeight) {
        UIFrameWnd::OnLBtnDown(x, y);
        return;
    }

    if (IsTabPoint(x, y)) {
        SetCurrentTab(GetTabAtPoint(x, y));
        return;
    }

    const int filteredItemCount = static_cast<int>(GetFilteredItems().size());
    if (IsScrollBarVisible(filteredItemCount)) {
        const RECT scrollThumbRect = GetScrollThumbRect(filteredItemCount);
        const RECT scrollTrackRect = GetScrollTrackRect();
        if (IsPointInRect(scrollThumbRect, x, y)) {
            m_isDraggingScrollThumb = true;
            m_scrollDragOffsetY = y - scrollThumbRect.top;
            return;
        }
        if (IsPointInRect(scrollTrackRect, x, y)) {
            UpdateScrollFromThumbPosition(y - ((scrollThumbRect.bottom - scrollThumbRect.top) / 2), filteredItemCount);
            RefreshVisibleItemsForInteractionState();
            UpdateHoveredItem(x, y);
            Invalidate();
            return;
        }
    }

    if (m_h > kMiniHeight
        && x >= m_x + m_w - 14
        && x < m_x + m_w - 4
        && y >= m_y + kGridTop + kListHeaderHeight
        && y < m_y + m_h - kGridBottomMargin) {
        return;
    }

    UpdateHoveredItem(x, y);
    if (m_hoveredItemIndex >= 0) {
        const std::vector<const ITEM_INFO*> filteredItems = GetFilteredItems();
        if (m_hoveredItemIndex < static_cast<int>(filteredItems.size())) {
            const ITEM_INFO* item = filteredItems[m_hoveredItemIndex];
            if (item) {
                m_dragArmed = true;
                m_dragStartPoint = POINT{ x, y };
                m_dragItemId = item->GetItemId();
                m_dragItemIndex = item->m_itemIndex;
                m_dragItemCount = item->m_num;
                m_dragItemEquipLocation = item->m_location;
            }
        }
    }
}

void UIStorageWnd::OnLBtnUp(int x, int y)
{
    if (m_stackPressed) {
        m_stackPressed = false;
        if (IsWholeStackPoint(x, y)) ToggleWholeStack();
        return;
    }
    if (m_isDraggingScrollThumb) {
        m_isDraggingScrollThumb = false;
        RefreshVisibleItemsForInteractionState();
        UpdateHoveredItem(x, y);
        Invalidate();
        return;
    }

    m_dragArmed = false;
    m_dragItemId = 0;
    m_dragItemIndex = 0;
    m_dragItemCount = 0;
    m_dragItemEquipLocation = 0;

    if (IsQtUiRuntimeEnabled()) {
        const bool wasDragging = m_isDragging != 0;
        UIFrameWnd::OnLBtnUp(x, y);
        if (wasDragging) {
            return;
        }

        const RECT baseRect = MakeItemRect(m_x, m_y, m_w - 33, 3, kQtButtonWidth, kQtButtonHeight);
        const RECT miniRect = MakeItemRect(m_x, m_y, m_w - 33, 3, kQtButtonWidth, kQtButtonHeight);
        const RECT closeRect = MakeItemRect(m_x, m_y, m_w - 15, 3, kQtButtonWidth, kQtButtonHeight);

        if (m_h == kMiniHeight && IsPointInRect(baseRect, x, y)) {
            SendMsg(this, 6, kButtonIdBase, 0, 0);
            return;
        }
        if (m_h > kMiniHeight && IsPointInRect(miniRect, x, y)) {
            SendMsg(this, 6, kButtonIdMini, 0, 0);
            return;
        }
        if (IsPointInRect(closeRect, x, y)) {
            SendMsg(this, 6, kButtonIdClose, 0, 0);
            return;
        }

        return;
    }

    UIFrameWnd::OnLBtnUp(x, y);
}

void UIStorageWnd::OnRBtnDown(int x, int y)
{
    if (m_show == 0 || m_h <= kMiniHeight) {
        return;
    }

    RefreshVisibleItemsForInteractionState();
    UpdateHoveredItem(x, y);
    if (m_hoveredItemIndex < 0) {
        return;
    }

    const std::vector<const ITEM_INFO*> filteredItems = GetFilteredItems();
    if (m_hoveredItemIndex >= static_cast<int>(filteredItems.size())) {
        return;
    }

    const ITEM_INFO* const item = filteredItems[m_hoveredItemIndex];
    if (!item) {
        return;
    }

    g_windowMgr.ShowItemInfoWindow(*item, x + 12, y + 12, ItemInfoSource::Storage);
}

void UIStorageWnd::OnMouseMove(int x, int y)
{
    if (m_isDraggingScrollThumb) {
        UpdateScrollFromThumbPosition(y - m_scrollDragOffsetY, static_cast<int>(GetFilteredItems().size()));
        RefreshVisibleItemsForInteractionState();
        UpdateHoveredItem(x, y);
        Invalidate();
        return;
    }

    UIFrameWnd::OnMouseMove(x, y);
    if (m_dragArmed) {
        const int dx = x - m_dragStartPoint.x;
        const int dy = y - m_dragStartPoint.y;
        if ((dx * dx) + (dy * dy) >= 16) {
            if (CGameMode* gameMode = g_modeMgr.GetCurrentGameMode()) {
                gameMode->m_dragType = static_cast<int>(DragType::ShortcutItem);
                gameMode->m_dragInfo = DRAG_INFO{};
                gameMode->m_dragInfo.type = static_cast<int>(DragType::ShortcutItem);
                gameMode->m_dragInfo.source = static_cast<int>(DragSource::StorageWindow);
                gameMode->m_dragInfo.itemId = m_dragItemId;
                gameMode->m_dragInfo.itemIndex = m_dragItemIndex;
                gameMode->m_dragInfo.itemCount = m_dragItemCount;
                gameMode->m_dragInfo.itemEquipLocation = m_dragItemEquipLocation;
                Invalidate();
                if (g_windowMgr.m_itemWnd) {
                    g_windowMgr.m_itemWnd->Invalidate();
                }
            }
            m_dragArmed = false;
        }
    }
    const int oldHoveredItemIndex = m_hoveredItemIndex;
    RefreshVisibleItemsForInteractionState();
    UpdateHoveredItem(x, y);
    if (m_hoveredItemIndex != oldHoveredItemIndex) {
        Invalidate();
    }
}

void UIStorageWnd::OnMouseHover(int x, int y)
{
    const int oldHoveredItemIndex = m_hoveredItemIndex;
    RefreshVisibleItemsForInteractionState();
    UpdateHoveredItem(x, y);
    if (m_hoveredItemIndex != oldHoveredItemIndex) {
        Invalidate();
    }
}

void UIStorageWnd::OnWheel(int delta)
{
    const int itemCount = static_cast<int>(GetFilteredItems().size());
    const int maxOffset = GetMaxViewOffset(itemCount);
    const int oldViewOffset = m_viewOffset;
    if (delta > 0) {
        m_viewOffset = std::max(0, m_viewOffset - 1);
    } else if (delta < 0) {
        m_viewOffset = std::min(maxOffset, m_viewOffset + 1);
    }

    if (m_viewOffset != oldViewOffset) {
        RefreshVisibleItemsForInteractionState();
        Invalidate();
    }
}

void UIStorageWnd::DragAndDrop(int x, int y, const DRAG_INFO* const dragInfo)
{
    if (m_show == 0 || m_h <= kMiniHeight || !dragInfo) {
        return;
    }
    if (dragInfo->type != static_cast<int>(DragType::ShortcutItem)
        || dragInfo->source != static_cast<int>(DragSource::InventoryWindow)
        || dragInfo->itemIndex == 0) {
        return;
    }

    if (x < m_x || x >= m_x + m_w || y < m_y + kTitleBarHeight || y >= m_y + m_h) {
        return;
    }

    if (TransferItem(CGameMode::GameMsg_RequestStorageStoreItem,
            dragInfo->itemIndex, dragInfo->itemCount, dragInfo->itemId)) {
        Invalidate();
        if (g_windowMgr.m_itemWnd) {
            g_windowMgr.m_itemWnd->Invalidate();
        }
    }
}

void UIStorageWnd::StoreInfo()
{
    SaveSettingsIniIntValues("UIWindows", {
        {"StorageWndX", m_x}, {"StorageWndY", m_y}, {"StorageWndMini", IsMiniMode()}
    });
}

bool UIStorageWnd::IsMiniMode() const
{
    return m_h == kMiniHeight;
}

bool UIStorageWnd::GetDisplayDataForQt(DisplayData* outData) const
{
    if (!outData) {
        return false;
    }

    DisplayData data{};
    data.title = GetTitleText();
    data.currentTab = m_currentTab;
    data.currentItemCount = GetInventoryItemCount();
    data.maxItemCount = GetInventorySlotCapacity();
    data.viewOffset = m_viewOffset;

    const auto& filteredItems = GetFilteredItems();
    data.maxViewOffset = GetMaxViewOffset(static_cast<int>(filteredItems.size()));

    if (m_h > kMiniHeight) {
        const int columns = GetItemColumns();
        const int rows = GetItemRows();
        const int firstIndex = m_viewOffset * columns;
        const int slotCount = columns * rows;

        m_slotText.resize(static_cast<size_t>(slotCount));
        data.displaySlots.reserve(static_cast<size_t>(slotCount));
        for (int drawIndex = 0; drawIndex < slotCount; ++drawIndex) {
            const int itemIndex = firstIndex + drawIndex;
            const int column = drawIndex % columns;
            const int row = drawIndex / columns;

            DisplaySlot slot{};
            slot.x = m_x + kGridLeft + column * kGridCell;
            slot.y = m_y + kGridTop + kListHeaderHeight + row * kGridCell;
            slot.width = m_w - kGridLeft - kGridRightMargin;
            slot.height = kGridCell;

            const ITEM_INFO* item = itemIndex < static_cast<int>(filteredItems.size())
                ? filteredItems[itemIndex]
                : nullptr;
            const ITEM_INFO* drawItem = item;
            if (drawItem) {
                slot.occupied = true;
                slot.hovered = itemIndex == m_hoveredItemIndex;
                slot.count = drawItem->m_num;
                slot.itemId = drawItem->GetItemId();
                auto& text = m_slotText[drawIndex];
                text.update(*drawItem, shopui::SlotText::Style::Storage);
                slot.label = text.label;
                slot.tooltip = text.tooltip;
            }
            data.displaySlots.push_back(slot);
        }

        data.scrollBarVisible = data.maxViewOffset > 0;
        data.scrollTrackX = m_x + m_w - 14;
        data.scrollTrackY = m_y + kGridTop + kListHeaderHeight;
        data.scrollTrackWidth = 10;
        data.scrollTrackHeight = m_h - kGridTop - kListHeaderHeight - kGridBottomMargin;

        if (data.scrollBarVisible && data.scrollTrackHeight > 8) {
            const int offsetRange = std::max(1, data.maxViewOffset + 1);
            const int trackHeight = data.scrollTrackHeight - 8;
            const int thumbHeight = std::max(14, trackHeight / offsetRange);
            const int thumbTop = data.scrollTrackY + 4
                + ((trackHeight - thumbHeight) * data.viewOffset) / offsetRange;
            data.scrollThumbX = data.scrollTrackX + 2;
            data.scrollThumbY = thumbTop;
            data.scrollThumbWidth = std::max(0, data.scrollTrackWidth - 4);
            data.scrollThumbHeight = thumbHeight;
        }
    }

    *outData = std::move(data);
    return true;
}

bool UIStorageWnd::GetHoveredItemForQt(shopui::ItemHoverInfo* outData) const
{
    if (!outData || m_show == 0 || IsMiniMode() || m_hoveredItemIndex < 0) {
        return false;
    }

    const std::vector<const ITEM_INFO*> filteredItems = GetFilteredItems();
    if (m_hoveredItemIndex >= static_cast<int>(filteredItems.size())) {
        return false;
    }

    const ITEM_INFO* item = filteredItems[static_cast<size_t>(m_hoveredItemIndex)];
    if (!item) {
        return false;
    }

    const int columns = GetItemColumns();
    if (columns <= 0) {
        return false;
    }

    const int firstIndex = m_viewOffset * columns;
    const int visibleIndex = m_hoveredItemIndex - firstIndex;
    if (visibleIndex < 0) {
        return false;
    }

    const int rows = GetItemRows();
    const int slotCount = columns * rows;
    if (visibleIndex >= slotCount) {
        return false;
    }

    const int column = visibleIndex % columns;
    const int row = visibleIndex / columns;

    outData->anchorRect = RECT{
        m_x + kGridLeft + column * kGridCell,
        m_y + kGridTop + kListHeaderHeight + row * kGridCell,
        m_x + m_w - kGridRightMargin,
        m_y + kGridTop + kListHeaderHeight + (row + 1) * kGridCell,
    };
    outData->text = shopui::BuildItemHoverText(*item);
    outData->itemId = item->GetItemId();
    outData->identified = item->m_isIdentified != 0;
    outData->nameColorArgb = item->GetNameColorArgb();
    return outData->IsValid();
}

int UIStorageWnd::GetQtSystemButtonCount() const
{
    return 3;
}

bool UIStorageWnd::GetQtSystemButtonDisplayForQt(int index, QtButtonDisplay* outData) const
{
    if (!outData || index < 0 || index >= GetQtSystemButtonCount()) {
        return false;
    }

    switch (index) {
    case 0:
        outData->id = kButtonIdBase;
        outData->x = m_x + m_w - 33;
        outData->y = m_y + 3;
        outData->width = kQtButtonWidth;
        outData->height = kQtButtonHeight;
        outData->label = "B";
        outData->visible = IsMiniMode();
        outData->active = false;
        return true;
    case 1:
        outData->id = kButtonIdMini;
        outData->x = m_x + m_w - 33;
        outData->y = m_y + 3;
        outData->width = kQtButtonWidth;
        outData->height = kQtButtonHeight;
        outData->label = "_";
        outData->visible = !IsMiniMode();
        outData->active = false;
        return true;
    case 2:
        outData->id = kButtonIdClose;
        outData->x = m_x + m_w - 15;
        outData->y = m_y + 3;
        outData->width = kQtButtonWidth;
        outData->height = kQtButtonHeight;
        outData->label = "X";
        outData->visible = true;
        outData->active = false;
        return true;
    default:
        return false;
    }
}

int UIStorageWnd::GetQtTabCount() const
{
    return kTabCount;
}

bool UIStorageWnd::GetQtTabDisplayForQt(int index, QtButtonDisplay* outData) const
{
    if (!outData || index < 0 || index >= GetQtTabCount()) {
        return false;
    }

    static const std::array<const char*, kTabCount> kTabLabels = { "Use", "Eqp", "Etc" };

    outData->id = index;
    outData->x = m_x;
    outData->y = m_y + kGridTop + index * 27;
    outData->width = kTabWidth;
    outData->height = 27;
    outData->label = kTabLabels[static_cast<size_t>(index)];
    outData->visible = !IsMiniMode();
    outData->active = index == m_currentTab;
    return true;
}

void UIStorageWnd::EnsureCreated()
{
    if (!m_controlsCreated) {
        OnCreate(0, 0);
    }
}

void UIStorageWnd::LayoutChildren()
{
    if (!m_controlsCreated) {
        return;
    }

    if (m_systemButtons[0]) {
        m_systemButtons[0]->Move(m_x + m_w - 33, m_y + 3);
        m_systemButtons[0]->SetShow(m_h == kMiniHeight ? 1 : 0);
    }
    if (m_systemButtons[1]) {
        m_systemButtons[1]->Move(m_x + m_w - 33, m_y + 3);
        m_systemButtons[1]->SetShow(m_h != kMiniHeight ? 1 : 0);
    }
    if (m_systemButtons[2]) {
        m_systemButtons[2]->Move(m_x + m_w - 15, m_y + 3);
        m_systemButtons[2]->SetShow(1);
    }
}

void UIStorageWnd::LoadAssets()
{
    m_backgroundLeft = LoadBitmapPixelsFromGameData(ResolveUiAssetPath("itemwin_left.bmp"));
    m_backgroundMid = LoadBitmapPixelsFromGameData(ResolveUiAssetPath("itemwin_mid.bmp"));
    m_backgroundRight = LoadBitmapPixelsFromGameData(ResolveUiAssetPath("itemwin_right.bmp"));
    m_titleBarBitmap = LoadBitmapPixelsFromGameData(ResolveUiAssetPath("titlebar_fix.bmp"));
    m_tabBitmaps[0] = LoadBitmapPixelsFromGameData(ResolveUiAssetPath("tab_itm_01.bmp"));
    m_tabBitmaps[1] = LoadBitmapPixelsFromGameData(ResolveUiAssetPath("tab_itm_02.bmp"));
    m_tabBitmaps[2] = LoadBitmapPixelsFromGameData(ResolveUiAssetPath("tab_itm_03.bmp"));
    m_hoverBitmap = LoadBitmapPixelsFromGameData(ResolveUiAssetPath("item_invert.bmp"));
}

void UIStorageWnd::ReleaseAssets()
{
    m_backgroundLeft.Clear();
    m_backgroundMid.Clear();
    m_backgroundRight.Clear();
    m_titleBarBitmap.Clear();
    for (shopui::BitmapPixels& bitmap : m_tabBitmaps) {
        bitmap.Clear();
    }
    m_hoverBitmap.Clear();
    m_iconCache.clear();
}

void UIStorageWnd::SetMiniMode(bool miniMode)
{
    Resize(kWindowWidth, miniMode ? kMiniHeight : m_fullHeight);
    LayoutChildren();
    StoreInfo();
}

void UIStorageWnd::SetCurrentTab(int tabIndex)
{
    const int clamped = std::max(0, std::min(tabIndex, kTabCount - 1));
    if (m_currentTab != clamped) {
        m_currentTab = clamped;
        m_viewOffset = 0;
        m_hoveredItemIndex = -1;
    }
}

void UIStorageWnd::RefreshVisibleItemsForInteractionState()
{
    const std::vector<const ITEM_INFO*> filteredItems = GetFilteredItems();
    if (filteredItems.empty()) {
        m_hoveredItemIndex = -1;
    } else {
        m_hoveredItemIndex = std::min(m_hoveredItemIndex, static_cast<int>(filteredItems.size()) - 1);
    }
    m_viewOffset = std::min(m_viewOffset, GetMaxViewOffset(static_cast<int>(filteredItems.size())));
    m_viewOffset = std::max(m_viewOffset, 0);
    m_visibleItems.clear();
    m_hoverOverlayItem = nullptr;
    m_hoverOverlayRect = RECT{};

    if (m_h <= kMiniHeight) {
        return;
    }

    const int columns = GetItemColumns();
    const int rows = GetItemRows();
    const int firstIndex = m_viewOffset * columns;
    const int slotCount = columns * rows;
    m_visibleItems.reserve(static_cast<size_t>(slotCount));

    for (int drawIndex = 0; drawIndex < slotCount; ++drawIndex) {
        const int itemIndex = firstIndex + drawIndex;
        const int column = drawIndex % columns;
        const int row = drawIndex / columns;
        RECT cellRect{
            m_x + kGridLeft + column * kGridCell,
            m_y + kGridTop + kListHeaderHeight + row * kGridCell,
            m_x + m_w - kGridRightMargin,
            m_y + kGridTop + kListHeaderHeight + (row + 1) * kGridCell,
        };

        const ITEM_INFO* item = itemIndex < static_cast<int>(filteredItems.size())
            ? filteredItems[itemIndex]
            : nullptr;
        m_visibleItems.push_back({ item, cellRect });
    }
}

void UIStorageWnd::UpdateHoveredItem(int globalX, int globalY)
{
    m_hoveredItemIndex = -1;
    const int columns = GetItemColumns();
    for (size_t index = 0; index < m_visibleItems.size(); ++index) {
        const RECT& rect = m_visibleItems[index].rect;
        if (globalX >= rect.left && globalX < rect.right && globalY >= rect.top && globalY < rect.bottom) {
            if (m_visibleItems[index].item) {
                m_hoveredItemIndex = m_viewOffset * columns + static_cast<int>(index);
            }
            return;
        }
    }
}

bool UIStorageWnd::IsTabPoint(int x, int y) const
{
    return x >= m_x && x < m_x + kTabWidth && y >= m_y + kGridTop && y < m_y + kGridTop + kTabHeight;
}

int UIStorageWnd::GetTabAtPoint(int globalX, int globalY) const
{
    if (globalX < m_x || globalX >= m_x + kTabWidth) {
        return m_currentTab;
    }

    const int localY = globalY - (m_y + kGridTop);
    if (localY < 0 || localY >= kTabHeight) {
        return m_currentTab;
    }
    return std::min((localY * kTabCount) / kTabHeight, kTabCount - 1);
}

int UIStorageWnd::GetItemColumns() const
{
    return 1;
}

int UIStorageWnd::GetItemRows() const
{
    if (m_h <= kMiniHeight) {
        return 0;
    }
    return std::max(1, (m_h - kGridTop - kListHeaderHeight - kGridBottomMargin) / kGridCell);
}

int UIStorageWnd::GetInventoryItemCount() const
{
    return g_session.GetStorageCurrentCount();
}

int UIStorageWnd::GetInventorySlotCapacity() const
{
    return g_session.GetStorageMaxCount() > 0 ? g_session.GetStorageMaxCount() : kDefaultStorageSlotCapacity;
}

int UIStorageWnd::GetMaxViewOffset(int itemCount) const
{
    const int columns = GetItemColumns();
    const int rows = GetItemRows();
    if (columns <= 0 || rows <= 0 || itemCount <= columns * rows) {
        return 0;
    }

    const int usedRows = (itemCount + columns - 1) / columns;
    return std::max(0, usedRows - rows);
}

RECT UIStorageWnd::GetScrollTrackRect() const
{
    return RECT{
        m_x + m_w - 14,
        m_y + kGridTop + kListHeaderHeight,
        m_x + m_w - 4,
        m_y + m_h - kGridBottomMargin
    };
}

RECT UIStorageWnd::GetScrollThumbRect(int itemCount) const
{
    RECT trackRect = GetScrollTrackRect();
    const int maxOffset = GetMaxViewOffset(itemCount);
    const int offsetRange = std::max(1, maxOffset + 1);
    const int trackHeight = std::max(0, static_cast<int>(trackRect.bottom - trackRect.top - 8));
    const int thumbHeight = std::max(14, trackHeight / offsetRange);
    const int thumbTop = trackRect.top + 4 + ((trackHeight - thumbHeight) * m_viewOffset) / offsetRange;
    return RECT{ trackRect.left + 2, thumbTop, trackRect.right - 2, thumbTop + thumbHeight };
}

bool UIStorageWnd::IsScrollBarVisible(int itemCount) const
{
    return m_h > kMiniHeight && GetMaxViewOffset(itemCount) > 0;
}

void UIStorageWnd::UpdateScrollFromThumbPosition(int globalY, int itemCount)
{
    const int maxOffset = GetMaxViewOffset(itemCount);
    if (maxOffset <= 0) {
        m_viewOffset = 0;
        return;
    }

    const RECT trackRect = GetScrollTrackRect();
    const RECT thumbRect = GetScrollThumbRect(itemCount);
    const int thumbHeight = static_cast<int>(thumbRect.bottom - thumbRect.top);
    const int minTop = trackRect.top + 4;
    const int maxTop = trackRect.bottom - 4 - thumbHeight;
    const int clampedTop = std::max(minTop, std::min(globalY, maxTop));
    const int denominator = std::max(1, maxTop - minTop);
    m_viewOffset = ((clampedTop - minTop) * maxOffset) / denominator;
}

const std::vector<const ITEM_INFO*>& UIStorageWnd::GetFilteredItems() const
{
    return m_gridOrder.get(g_session.GetStorageItems(), [this](const ITEM_INFO& item) {
        return ItemBelongsToTab(item, m_currentTab);
    });
}

const shopui::BitmapPixels* UIStorageWnd::GetItemIcon(const ITEM_INFO& item)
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

std::string UIStorageWnd::GetTitleText() const
{
    return "Kafra Storage";
}

unsigned long long UIStorageWnd::BuildVisualStateToken() const
{
    unsigned long long hash = 1469598103934665603ull;
    HashTokenValue(&hash, static_cast<unsigned long long>(m_show));
    HashTokenValue(&hash, static_cast<unsigned long long>(m_x));
    HashTokenValue(&hash, static_cast<unsigned long long>(m_y));
    HashTokenValue(&hash, static_cast<unsigned long long>(m_w));
    HashTokenValue(&hash, static_cast<unsigned long long>(m_h));
    HashTokenValue(&hash, static_cast<unsigned long long>(m_currentTab));
    HashTokenValue(&hash, static_cast<unsigned long long>(m_viewOffset));
    HashTokenValue(&hash, static_cast<unsigned long long>(static_cast<unsigned int>(m_hoveredItemIndex)));
    HashTokenValue(&hash, static_cast<unsigned long long>(g_session.IsStorageOpen() ? 1u : 0u));
    HashTokenValue(&hash, static_cast<unsigned long long>(g_session.GetStorageCurrentCount()));
    HashTokenValue(&hash, static_cast<unsigned long long>(g_session.GetStorageMaxCount()));

    const std::list<ITEM_INFO>& items = g_session.GetStorageItems();
    HashTokenValue(&hash, static_cast<unsigned long long>(items.size()));
    for (const ITEM_INFO& item : items) {
        HashTokenValue(&hash, static_cast<unsigned long long>(item.m_itemType));
        HashTokenValue(&hash, static_cast<unsigned long long>(item.m_location));
        HashTokenValue(&hash, static_cast<unsigned long long>(item.m_itemIndex));
        HashTokenValue(&hash, static_cast<unsigned long long>(item.m_wearLocation));
        HashTokenValue(&hash, static_cast<unsigned long long>(item.m_num));
        HashTokenValue(&hash, static_cast<unsigned long long>(item.m_price));
        HashTokenValue(&hash, static_cast<unsigned long long>(item.m_realPrice));
        HashTokenValue(&hash, static_cast<unsigned long long>(item.m_isIdentified));
        HashTokenValue(&hash, static_cast<unsigned long long>(item.m_isDamaged));
        HashTokenValue(&hash, static_cast<unsigned long long>(item.m_refiningLevel));
        HashTokenValue(&hash, static_cast<unsigned long long>(item.m_isYours));
        HashTokenValue(&hash, static_cast<unsigned long long>(item.m_deleteTime));
        for (int slotValue : item.m_slot) {
            HashTokenValue(&hash, static_cast<unsigned long long>(slotValue));
        }
        HashTokenString(&hash, item.m_itemName);
    }

    return hash;
}
