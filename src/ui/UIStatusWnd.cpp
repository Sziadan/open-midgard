#include "core/SettingsIni.h"
#include "UiMetrics.h"
#include "StatusLayout.h"
#include "UIStatusWnd.h"

#include "render/DC.h"
#include "UIWindowMgr.h"
#include "core/File.h"
#include "gamemode/GameMode.h"
#include "gamemode/Mode.h"
#include "main/WinMain.h"
#include "qtui/QtUiRuntime.h"
#include "res/Bitmap.h"
#include "session/Session.h"
#include "world/GameActor.h"
#include "world/World.h"

#include <windows.h>

#if RO_ENABLE_QT6_UI
#include <QFont>
#include <QImage>
#include <QPainter>
#include <QString>
#endif

#include <algorithm>
#include <array>
#include <cstdio>
#include <cstring>
#include <string>
#include <vector>

#if RO_PLATFORM_WINDOWS
#pragma comment(lib, "msimg32.lib")
#endif

namespace {

constexpr int kWindowWidth = statusLayout::width;
constexpr int kWindowHeight = statusLayout::height;
constexpr int kMiniHeight = statusLayout::miniHeight;
constexpr int kTitleBarHeight = uiMetrics::titleHeight;
constexpr int kButtonIdBase = 134;
constexpr int kButtonIdClose = 135;
constexpr int kButtonIdMini = 136;
constexpr int kButtonIdIncStr = 139;
constexpr int kButtonIdIncAgi = 140;
constexpr int kButtonIdIncVit = 141;
constexpr int kButtonIdIncInt = 142;
constexpr int kButtonIdIncDex = 143;
constexpr int kButtonIdIncLuk = 144;

constexpr std::array<int, 6> kIncrementButtonIds = {
    kButtonIdIncStr,
    kButtonIdIncAgi,
    kButtonIdIncVit,
    kButtonIdIncInt,
    kButtonIdIncDex,
    kButtonIdIncLuk,
};

constexpr std::array<u16, 6> kStatusIds = {
    13,
    14,
    15,
    16,
    17,
    18,
};

constexpr const char* kExternalSkinDir = "D:\\Spel\\OldRO\\skin\\default\\basic_interface\\";
constexpr int kQtButtonWidth = 12;
constexpr int kQtButtonHeight = 11;

bool CanAffordStatIncrease(const UIStatusWnd::DisplayData& data, size_t index)
{
    // At the configured cap the server publishes zero as the next increase cost.
    const int cost = data.statCosts[index];
    return cost > 0 && cost <= data.statusPoint;
}

RECT MakeStatusRect(int x, int y, int left, int top, int width, int height)
{
    RECT rect{ x + left, y + top, x + left + width, y + top + height };
    return rect;
}

bool IsPointInRect(const RECT& rect, int x, int y)
{
    return x >= rect.left && x < rect.right && y >= rect.top && y < rect.bottom;
}

#if RO_ENABLE_QT6_UI
QFont BuildStatusFontFromHdc(HDC hdc)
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

Qt::Alignment ToQtAlignment(UINT format)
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

void DrawStatusTextQt(HDC hdc, const RECT& rect, const char* text, COLORREF color, UINT format)
{
    if (!hdc || !text || rect.right <= rect.left || rect.bottom <= rect.top) {
        return;
    }

    const QString label = QString::fromLocal8Bit(text);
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
    painter.setFont(BuildStatusFontFromHdc(hdc));
    painter.setPen(QColor(GetRValue(color), GetGValue(color), GetBValue(color)));
    painter.drawText(QRect(0, 0, width, height), ToQtAlignment(format) | Qt::TextSingleLine, label);
    AlphaBlendArgbToHdc(hdc, rect.left, rect.top, width, height, pixels.data(), width, height);
}
#endif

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
        kExternalSkinDir,
        nullptr
    };

    std::string base = NormalizeSlash(fileName);
    AddUniqueCandidate(out, base);

    std::string fileNameOnly = base;
    const size_t slashPos = fileNameOnly.find_last_of('\\');
    if (slashPos != std::string::npos && slashPos + 1 < fileNameOnly.size()) {
        fileNameOnly = fileNameOnly.substr(slashPos + 1);
    }

    for (int index = 0; prefixes[index]; ++index) {
        AddUniqueCandidate(out, std::string(prefixes[index]) + fileNameOnly);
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

void HashValue(unsigned long long* hash, unsigned long long value)
{
    if (!hash) {
        return;
    }
    *hash ^= value;
    *hash *= 1099511628211ull;
}

void HashString(unsigned long long* hash, const std::string& value)
{
    if (!hash) {
        return;
    }
    for (unsigned char ch : value) {
        HashValue(hash, static_cast<unsigned long long>(ch));
    }
    HashValue(hash, 0xFFull);
}

HFONT GetStatusFont()
{
    static HFONT s_font = nullptr;
    if (s_font) {
        return s_font;
    }

    s_font = CreateFontA(-11, 0, 0, 0, FW_NORMAL, FALSE, FALSE, FALSE,
        DEFAULT_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS,
        CLEARTYPE_QUALITY, DEFAULT_PITCH | FF_DONTCARE, "Tahoma");
    return s_font;
}

std::string FormatCompositeValue(int primary, int secondary)
{
    char text[64] = {};
    if (secondary > 0) {
        std::snprintf(text, sizeof(text), "%d + %d", primary, secondary);
    } else {
        std::snprintf(text, sizeof(text), "%d", primary);
    }
    return text;
}

std::string FormatMatkValue(int minValue, int maxValue)
{
    char text[64] = {};
    if (minValue == maxValue) {
        std::snprintf(text, sizeof(text), "%d", maxValue);
    } else {
        std::snprintf(text, sizeof(text), "%d~%d", minValue, maxValue);
    }
    return text;
}

} // namespace

UIStatusWnd::UIStatusWnd()
    : m_controlsCreated(false),
      m_systemButtons{ nullptr, nullptr, nullptr },
      m_incrementButtons{ nullptr, nullptr, nullptr, nullptr, nullptr, nullptr },
      m_titleBarBitmap(),
      m_lastDrawStateToken(0ull),
      m_hasDrawStateToken(false)
{
    Create(kWindowWidth, LoadSettingsIniInt("UIWindows", "StatusWndMini", 0) == 1 ? kMiniHeight : kWindowHeight);
    int savedX = 185;
    int savedY = 300;
    if (LoadUiWindowPlacement("StatusWnd", &savedX, &savedY)) {
        g_windowMgr.ClampWindowToClient(&savedX, &savedY, m_w, m_h);
    }
    g_windowMgr.PlaceRestoredFrame(*this, savedX, savedY);
}

UIStatusWnd::~UIStatusWnd()
{
    ReleaseAssets();
}

void UIStatusWnd::SetShow(int show)
{
    UIWindow::SetShow(show);
    if (show != 0) {
        EnsureCreated();
        LayoutChildren();
        RefreshIncrementButtons();
    }
}

void UIStatusWnd::Move(int x, int y)
{
    UIWindow::Move(x, y);
    if (m_controlsCreated) {
        LayoutChildren();
    }
}

bool UIStatusWnd::IsUpdateNeed()
{
    if (m_show == 0) {
        return false;
    }
    if (m_isDirty != 0 || !m_hasDrawStateToken) {
        return true;
    }
    return BuildDisplayStateToken() != m_lastDrawStateToken;
}

msgresult_t UIStatusWnd::SendMsg(UIWindow* sender, int msg, msgparam_t wparam, msgparam_t lparam, msgparam_t extra)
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
        SetMiniMode(!IsMiniMode());
        return 1;
    case kButtonIdClose:
        SetShow(0);
        return 1;
    case kButtonIdIncStr:
    case kButtonIdIncAgi:
    case kButtonIdIncVit:
    case kButtonIdIncInt:
    case kButtonIdIncDex:
    case kButtonIdIncLuk: {
        const int index = static_cast<int>(wparam) - kButtonIdIncStr;
        if (index >= 0 && index < static_cast<int>(kStatusIds.size())) {
            g_modeMgr.SendMsg(CGameMode::GameMsg_RequestIncreaseStatus, kStatusIds[static_cast<size_t>(index)], 1, 0);
        }
        return 1;
    }
    default:
        return 1;
    }
}

void UIStatusWnd::OnCreate(int x, int y)
{
    (void)x;
    (void)y;
    if (m_controlsCreated) {
        return;
    }

    m_controlsCreated = true;
    LoadAssets();

    if (IsQtUiRuntimeEnabled()) {
        LayoutChildren();
        RefreshIncrementButtons();
        return;
    }

    struct ButtonSpec {
        const char* offName;
        const char* onName;
        int id;
        const char* tooltip;
    };

    const std::array<ButtonSpec, 3> topButtons = {{
        { "sys_base_off.bmp", "sys_base_on.bmp", kButtonIdBase, "Base" },
        { "sys_mini_off.bmp", "sys_mini_on.bmp", kButtonIdMini, "Mini" },
        { "sys_close_off.bmp", "sys_close_on.bmp", kButtonIdClose, "Close" },
    }};

    for (size_t index = 0; index < topButtons.size(); ++index) {
        auto* button = new UIBitmapButton();
        button->SetBitmapName(ResolveUiAssetPath(topButtons[index].offName).c_str(), 0);
        button->SetBitmapName(ResolveUiAssetPath(topButtons[index].onName).c_str(), 1);
        button->SetBitmapName(ResolveUiAssetPath(topButtons[index].onName).c_str(), 2);
        button->Create(button->m_bitmapWidth, button->m_bitmapHeight);
        button->m_id = topButtons[index].id;
        button->SetToolTip(topButtons[index].tooltip);
        AddChild(button);
        m_systemButtons[index] = button;
    }

    const std::string arrowOff = ResolveUiAssetPath("arw_right.bmp");
    const std::string arrowOn = ResolveUiAssetPath("arw_right_on.bmp");
    for (size_t index = 0; index < m_incrementButtons.size(); ++index) {
        auto* button = new UIBitmapButton();
        button->SetBitmapName(arrowOff.c_str(), 0);
        button->SetBitmapName(arrowOn.c_str(), 1);
        button->SetBitmapName(arrowOn.c_str(), 2);
        button->Create(button->m_bitmapWidth, button->m_bitmapHeight);
        button->m_id = kIncrementButtonIds[index];
        AddChild(button);
        m_incrementButtons[index] = button;
    }

    LayoutChildren();
    RefreshIncrementButtons();
}

void UIStatusWnd::OnDraw()
{
    if (m_show == 0) return;
    EnsureCreated();
    RefreshIncrementButtons();
    if (!IsQtUiRuntimeEnabled()) {
        HDC hdc = AcquireDrawTarget();
        if (!hdc) return;
        RECT titleRect{m_x, m_y, m_x + m_w, m_y + kTitleBarHeight};
        shopui::DrawBitmapPixelsTransparent(hdc, m_titleBarBitmap, titleRect);
        DrawWindowText(hdc, m_x + 12, m_y + 2, "Status", RGB(255,255,255));
        if (!IsMiniMode()) {
            RECT body{m_x, m_y + kTitleBarHeight, m_x + m_w, m_y + m_h};
            HBRUSH brush = CreateSolidBrush(RGB(247,246,242));
            FillRect(hdc, &body, brush);
            DeleteObject(brush);
            const DisplayData data = BuildDisplayData();
            constexpr const char* names[] = {"STR", "AGI", "VIT", "INT", "DEX", "LUK"};
            for (int index=0; index<6; ++index) {
                const int y = m_y + statusLayout::rowY(index) + 4;
                DrawWindowText(hdc, m_x + 12, y, names[index], RGB(37,49,60));
                DrawRightAlignedValue(hdc, m_x + 78, y, std::to_string(data.baseStats[index]));
                const auto bonus = static_cast<std::int64_t>(data.plusStats[index]);
                DrawWindowText(hdc, m_x + 82, y, bonus < 0 ? "-" : "+", RGB(98,110,120));
                DrawRightAlignedValue(hdc, m_x + 132, y, std::to_string(bonus < 0 ? -bonus : bonus));
                DrawRightAlignedValue(hdc, m_x + 204, y, std::to_string(data.statCosts[index]));
            }
            const char* labels[] = {"Atk", "Def", "Matk", "Mdef", "Hit", "Flee", "Crit", "Aspd"};
            const std::array<std::string,8> values{{FormatCompositeValue(data.attack,data.refineAttack),
                FormatCompositeValue(data.itemDef,data.plusDef), FormatMatkValue(data.matkMin,data.matkMax),
                FormatCompositeValue(data.itemMdef,data.plusMdef), std::to_string(data.hit),
                FormatCompositeValue(data.flee,data.plusFlee),std::to_string(data.critical),
                FormatCompositeValue(data.aspd,data.plusAspd)}};
            for (int index=0;index<8;++index) {
                const int x=m_x+238+(index%2)*99, y=m_y+54+(index/2)*42;
                DrawWindowText(hdc,x,y,labels[index],RGB(98,110,120));
                DrawWindowText(hdc,x,y+16,values[index].c_str(),RGB(37,49,60));
            }
            DrawWindowText(hdc,m_x+12,m_y+230,"Status points",RGB(98,110,120));
            DrawRightAlignedValue(hdc,m_x+m_w-12,m_y+230,std::to_string(data.statusPoint));
        }
        DrawChildrenToHdc(hdc);
        ReleaseDrawTarget(hdc);
    }
    m_lastDrawStateToken = BuildDisplayStateToken();
    m_hasDrawStateToken = true;
    m_isDirty = 0;
}

void UIStatusWnd::OnLBtnDblClk(int x, int y)
{
    if (y >= m_y && y < m_y + kTitleBarHeight) {
        SetMiniMode(m_h != kMiniHeight);
        return;
    }
    UIFrameWnd::OnLBtnDblClk(x, y);
}

void UIStatusWnd::OnLBtnDown(int x, int y)
{
    if (IsQtUiRuntimeEnabled()) {
        const RECT baseRect = MakeStatusRect(m_x, m_y, m_w - 28, 3, kQtButtonWidth, kQtButtonHeight);
        const RECT miniRect = MakeStatusRect(m_x, m_y, m_w - 28, 3, kQtButtonWidth, kQtButtonHeight);
        const RECT closeRect = MakeStatusRect(m_x, m_y, m_w - 14, 3, kQtButtonWidth, kQtButtonHeight);
        if (IsPointInRect(baseRect, x, y) || IsPointInRect(miniRect, x, y) || IsPointInRect(closeRect, x, y)) {
            UIWindow::OnLBtnDown(x, y);
            return;
        }
    }

    if (y < m_y + kTitleBarHeight) {
        UIFrameWnd::OnLBtnDown(x, y);
    } else {
        UIWindow::OnLBtnDown(x, y);
    }
}

void UIStatusWnd::OnLBtnUp(int x, int y)
{
    if (IsQtUiRuntimeEnabled()) {
        const bool wasDragging = m_isDragging != 0;
        UIFrameWnd::OnLBtnUp(x, y);
        if (wasDragging) {
            return;
        }

        const RECT baseRect = MakeStatusRect(m_x, m_y, m_w - 28, 3, kQtButtonWidth, kQtButtonHeight);
        const RECT miniRect = MakeStatusRect(m_x, m_y, m_w - 28, 3, kQtButtonWidth, kQtButtonHeight);
        const RECT closeRect = MakeStatusRect(m_x, m_y, m_w - 14, 3, kQtButtonWidth, kQtButtonHeight);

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

        if (m_h > kMiniHeight) {
            const DisplayData data = BuildDisplayData();
            for (size_t index = 0; index < kIncrementButtonIds.size(); ++index) {
                if (!CanAffordStatIncrease(data, index)) {
                    continue;
                }

                const RECT incrementRect = MakeStatusRect(
                    m_x,
                    m_y,
                    statusLayout::increaseX,
                    statusLayout::rowY(static_cast<int>(index)) + 1,
                    statusLayout::increaseSize,
                    statusLayout::increaseSize);
                if (IsPointInRect(incrementRect, x, y)) {
                    SendMsg(this, 6, kIncrementButtonIds[index], 0, 0);
                    return;
                }
            }
        }
        return;
    }

    UIFrameWnd::OnLBtnUp(x, y);
}

void UIStatusWnd::OnMouseHover(int x, int y)
{
    UIFrameWnd::OnMouseHover(x, y);
}

void UIStatusWnd::StoreInfo()
{
    SaveSettingsIniIntValues("UIWindows", {
        {"StatusWndX", m_x}, {"StatusWndY", m_y}, {"StatusWndMini", IsMiniMode()}
    });
}

bool UIStatusWnd::IsMiniMode() const
{
    return m_h == kMiniHeight;
}

bool UIStatusWnd::GetDisplayDataForQt(DisplayData* outData) const
{
    if (!outData) {
        return false;
    }

    *outData = BuildDisplayData();
    return true;
}

int UIStatusWnd::GetQtSystemButtonCount() const
{
    return 3;
}

bool UIStatusWnd::GetQtSystemButtonDisplayForQt(int index, QtButtonDisplay* out) const
{
    if (!out || index < 0 || index >= GetQtSystemButtonCount()) {
        return false;
    }

    switch (index) {
    case 0:
        out->id = kButtonIdBase;
        out->x = m_x + m_w - 28;
        out->y = m_y + 3;
        out->width = kQtButtonWidth;
        out->height = kQtButtonHeight;
        out->label = "B";
        out->visible = IsMiniMode();
        out->active = false;
        return true;
    case 1:
        out->id = kButtonIdMini;
        out->x = m_x + m_w - 28;
        out->y = m_y + 3;
        out->width = kQtButtonWidth;
        out->height = kQtButtonHeight;
        out->label = "_";
        out->visible = !IsMiniMode();
        out->active = false;
        return true;
    case 2:
        out->id = kButtonIdClose;
        out->x = m_x + m_w - 14;
        out->y = m_y + 3;
        out->width = kQtButtonWidth;
        out->height = kQtButtonHeight;
        out->label = "X";
        out->visible = true;
        out->active = false;
        return true;
    default:
        return false;
    }
}

int UIStatusWnd::GetQtIncrementButtonCount() const
{
    return static_cast<int>(kIncrementButtonIds.size());
}

bool UIStatusWnd::GetQtIncrementButtonDisplayForQt(int index, QtButtonDisplay* out) const
{
    if (!out || index < 0 || index >= GetQtIncrementButtonCount()) return false;
    return GetQtIncrementButtonDisplayForQt(index, out, BuildDisplayData());
}

bool UIStatusWnd::GetQtIncrementButtonDisplayForQt(int index, QtButtonDisplay* out, const DisplayData& data) const
{
    if (!out || index < 0 || index >= GetQtIncrementButtonCount()) {
        return false;
    }
    out->id = kIncrementButtonIds[static_cast<size_t>(index)];
    out->x = m_x + statusLayout::increaseX;
    out->y = m_y + statusLayout::rowY(index) + 1;
    out->width = statusLayout::increaseSize;
    out->height = statusLayout::increaseSize;
    out->label = "+";
    out->visible = !IsMiniMode();
    out->active = out->visible && CanAffordStatIncrease(data, static_cast<size_t>(index));
    return true;
}

void UIStatusWnd::EnsureCreated()
{
    if (!m_controlsCreated) {
        OnCreate(0, 0);
    }
}

void UIStatusWnd::LayoutChildren()
{
    if (!m_controlsCreated) {
        return;
    }

    if (m_systemButtons[0]) {
        m_systemButtons[0]->Move(m_x + m_w - 28, m_y + 3);
        m_systemButtons[0]->SetShow(m_h == kMiniHeight ? 1 : 0);
    }
    if (m_systemButtons[1]) {
        m_systemButtons[1]->Move(m_x + m_w - 28, m_y + 3);
        m_systemButtons[1]->SetShow(m_h == kMiniHeight ? 0 : 1);
    }
    if (m_systemButtons[2]) {
        m_systemButtons[2]->Move(m_x + m_w - 14, m_y + 3);
        m_systemButtons[2]->SetShow(1);
    }

    for (size_t index = 0; index < m_incrementButtons.size(); ++index) {
        if (!m_incrementButtons[index]) {
            continue;
        }
        m_incrementButtons[index]->Move(m_x + statusLayout::increaseX, m_y + statusLayout::rowY(static_cast<int>(index)) + 1);
    }
}

void UIStatusWnd::RefreshIncrementButtons()
{
    if (!m_controlsCreated) {
        return;
    }

    const DisplayData data = BuildDisplayData();
    for (size_t index = 0; index < m_incrementButtons.size(); ++index) {
        UIBitmapButton* const button = m_incrementButtons[index];
        if (!button) {
            continue;
        }

        const bool canIncrease = m_show != 0 && !IsMiniMode() && CanAffordStatIncrease(data, index);
        button->SetShow(canIncrease ? 1 : 0);
    }
}

void UIStatusWnd::SetMiniMode(bool miniMode)
{
    const int previousHeight = m_h;
    Resize(kWindowWidth, miniMode ? kMiniHeight : kWindowHeight);
    g_windowMgr.MoveSnapNeighborsAfterHeightChange(this, previousHeight);
    LayoutChildren();
    RefreshIncrementButtons();
    Invalidate();
    StoreInfo();
}

UIStatusWnd::DisplayData UIStatusWnd::BuildDisplayData() const
{
    DisplayData data{};

    if (const CHARACTER_INFO* info = g_session.GetSelectedCharacterInfo()) {
        data.baseStats[0] = static_cast<int>(info->Str);
        data.baseStats[1] = static_cast<int>(info->Agi);
        data.baseStats[2] = static_cast<int>(info->Vit);
        data.baseStats[3] = static_cast<int>(info->Int);
        data.baseStats[4] = static_cast<int>(info->Dex);
        data.baseStats[5] = static_cast<int>(info->Luk);
    }
    data.statusPoint = g_session.GetStatusPoints();

    data.plusStats = {g_session.m_plusStr, g_session.m_plusAgi, g_session.m_plusVit,
        g_session.m_plusInt, g_session.m_plusDex, g_session.m_plusLuk};

    data.statCosts[0] = (std::max)(0, g_session.m_standardStr);
    data.statCosts[1] = (std::max)(0, g_session.m_standardAgi);
    data.statCosts[2] = (std::max)(0, g_session.m_standardVit);
    data.statCosts[3] = (std::max)(0, g_session.m_standardInt);
    data.statCosts[4] = (std::max)(0, g_session.m_standardDex);
    data.statCosts[5] = (std::max)(0, g_session.m_standardLuk);

    data.attack = (std::max)(0, g_session.m_attPower);
    data.refineAttack = (std::max)(0, g_session.m_refiningPower);
    data.matkMax = (std::max)(0, g_session.m_maxMatkPower);
    data.matkMin = (std::max)(0, g_session.m_minMatkPower);
    data.itemDef = (std::max)(0, g_session.m_itemDefPower);
    data.plusDef = (std::max)(0, g_session.m_plusDefPower);
    data.itemMdef = (std::max)(0, g_session.m_mdefPower);
    data.plusMdef = (std::max)(0, g_session.m_plusMdefPower);
    data.hit = (std::max)(0, g_session.m_hitSuccessValue);
    data.flee = (std::max)(0, g_session.m_avoidSuccessValue);
    data.plusFlee = (std::max)(0, g_session.m_plusAvoidSuccessValue);
    data.critical = (std::max)(0, g_session.m_criticalSuccessValue);
    data.aspd = (std::max)(0, g_session.m_aspd);
    data.plusAspd = (std::max)(0, g_session.m_plusAspd);

    if (g_world.m_player) {
        if (data.baseStats[0] <= 0) {
            data.baseStats[0] = static_cast<int>(g_world.m_player->m_Str);
        }
        if (data.baseStats[1] <= 0) {
            data.baseStats[1] = static_cast<int>(g_world.m_player->m_Agi);
        }
        if (data.baseStats[2] <= 0) {
            data.baseStats[2] = static_cast<int>(g_world.m_player->m_Vit);
        }
        if (data.baseStats[3] <= 0) {
            data.baseStats[3] = static_cast<int>(g_world.m_player->m_Int);
        }
        if (data.baseStats[4] <= 0) {
            data.baseStats[4] = static_cast<int>(g_world.m_player->m_Dex);
        }
        if (data.baseStats[5] <= 0) {
            data.baseStats[5] = static_cast<int>(g_world.m_player->m_Luk);
        }
    }

    for (std::size_t index = 0; index < data.baseStats.size(); ++index) {
        data.baseStats[index] = g_session.m_mapPrimaryStatBases[index].value_or(data.baseStats[index]);
    }
    return data;
}

unsigned long long UIStatusWnd::BuildDisplayStateToken() const
{
    const DisplayData data = BuildDisplayData();

    unsigned long long hash = 1469598103934665603ull;
    HashValue(&hash, static_cast<unsigned long long>(m_show));
    HashValue(&hash, static_cast<unsigned long long>(m_x));
    HashValue(&hash, static_cast<unsigned long long>(m_y));
    HashValue(&hash, static_cast<unsigned long long>(m_w));
    HashValue(&hash, static_cast<unsigned long long>(m_h));

    for (int value : data.baseStats) {
        HashValue(&hash, static_cast<unsigned long long>(value));
    }
    for (int value : data.plusStats) {
        HashValue(&hash, static_cast<unsigned long long>(value));
    }
    for (int value : data.statCosts) {
        HashValue(&hash, static_cast<unsigned long long>(value));
    }

    HashValue(&hash, static_cast<unsigned long long>(data.attack));
    HashValue(&hash, static_cast<unsigned long long>(data.refineAttack));
    HashValue(&hash, static_cast<unsigned long long>(data.matkMin));
    HashValue(&hash, static_cast<unsigned long long>(data.matkMax));
    HashValue(&hash, static_cast<unsigned long long>(data.itemDef));
    HashValue(&hash, static_cast<unsigned long long>(data.plusDef));
    HashValue(&hash, static_cast<unsigned long long>(data.itemMdef));
    HashValue(&hash, static_cast<unsigned long long>(data.plusMdef));
    HashValue(&hash, static_cast<unsigned long long>(data.hit));
    HashValue(&hash, static_cast<unsigned long long>(data.flee));
    HashValue(&hash, static_cast<unsigned long long>(data.plusFlee));
    HashValue(&hash, static_cast<unsigned long long>(data.critical));
    HashValue(&hash, static_cast<unsigned long long>(data.aspd));
    HashValue(&hash, static_cast<unsigned long long>(data.plusAspd));
    HashValue(&hash, static_cast<unsigned long long>(data.statusPoint));
    return hash;
}

void UIStatusWnd::DrawWindowText(HDC hdc, int x, int y, const char* text, COLORREF color, UINT format) const
{
    RECT rect = { x, y, m_x + m_w - 4, y + 16 };
    SetBkMode(hdc, TRANSPARENT);
    SetTextColor(hdc, color);
    HGDIOBJ oldFont = SelectObject(hdc, GetStatusFont());
#if RO_ENABLE_QT6_UI
    DrawStatusTextQt(hdc, rect, text ? text : "", color, format);
#else
    DrawTextA(hdc, text ? text : "", -1, &rect, format);
#endif
    SelectObject(hdc, oldFont);
}

void UIStatusWnd::DrawRightAlignedValue(HDC hdc, int right, int y, const std::string& text) const
{
    RECT rect = { m_x, y, right, y + 16 };
    SetBkMode(hdc, TRANSPARENT);
    SetTextColor(hdc, RGB(0, 0, 0));
    HGDIOBJ oldFont = SelectObject(hdc, GetStatusFont());
#if RO_ENABLE_QT6_UI
    DrawStatusTextQt(hdc, rect, text.c_str(), RGB(0, 0, 0), DT_RIGHT | DT_TOP | DT_SINGLELINE);
#else
    DrawTextA(hdc, text.c_str(), -1, &rect, DT_RIGHT | DT_TOP | DT_SINGLELINE);
#endif
    SelectObject(hdc, oldFont);
}

void UIStatusWnd::LoadAssets()
{
    if (!m_titleBarBitmap.IsValid()) {
        m_titleBarBitmap = LoadBitmapPixelsFromGameData(ResolveUiAssetPath("titlebar_fix.bmp"));
    }
}

void UIStatusWnd::ReleaseAssets()
{
    m_titleBarBitmap.Clear();
}
