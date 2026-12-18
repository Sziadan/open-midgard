#include "core/SettingsIni.h"
#include "UiMetrics.h"
#include "UIBasicInfoWnd.h"
#include "gamemode/Commerce.h"
#include "BasicInfoLayout.h"

#include "UIWindowMgr.h"
#include "core/File.h"
#include "render/DC.h"
#include "res/Bitmap.h"
#include "qtui/QtUiRuntime.h"
#include "session/Session.h"
#include "world/GameActor.h"
#include "world/World.h"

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
#include <string>
#include <vector>

namespace {

int BasicFullWidth() { return IsQtUiRuntimeEnabled() ? basicInfoLayout::width : 280; }
int BasicFullHeight() { return IsQtUiRuntimeEnabled() ? basicInfoLayout::height : 120; }
int BasicMiniHeight() { return IsQtUiRuntimeEnabled() ? basicInfoLayout::miniHeight : 34; }
constexpr int kTitleBarHeight = uiMetrics::titleHeight;
constexpr int kBarWidth = 85;
constexpr int kBarHeight = 9;
constexpr int kExpBarWidth = 102;
constexpr int kExpBarHeight = 6;
constexpr int kQtMenuButtonWidth = basicInfoLayout::menuWidth;
constexpr int kQtMenuButtonHeight = basicInfoLayout::menuHeight;
constexpr int kQtTopButtonWidth = 11;
constexpr int kQtTopButtonHeight = 11;
constexpr int kTopButtonY = 3;
constexpr int kBaseButtonX = 3;
int MiniButtonX() { return IsQtUiRuntimeEnabled() ? 306 : 266; }
constexpr int kButtonIdStatus = 126;
constexpr int kButtonIdOption = 127;
constexpr int kButtonIdItems = 128;
constexpr int kButtonIdEquip = 129;
constexpr int kButtonIdSkill = 130;
constexpr int kButtonIdFriend = 133;
constexpr int kButtonIdBase = 134;
constexpr int kButtonIdMini = 136;
constexpr int kButtonIdComm = 148;
constexpr int kButtonIdMap = 153;
constexpr int kButtonIdQuest = 154;
constexpr int kButtonIdMail = 155;

constexpr std::array<int, 10> kMenuButtonIds = {
    kButtonIdStatus,
    kButtonIdOption,
    kButtonIdItems,
    kButtonIdEquip,
    kButtonIdSkill,
    kButtonIdMap,
    kButtonIdComm,
    kButtonIdFriend,
    kButtonIdQuest,
    kButtonIdMail,
};

constexpr std::array<const char*, 10> kMenuButtonNames = {
    "status",
    "option",
    "items",
    "equip",
    "skill",
    "map",
    "comm",
    "friend",
    "quest",
    "mail",
};

constexpr std::array<const char*, 10> kMenuButtonTooltips = {
    "Alt+A",
    "Alt+O",
    "Alt+E",
    "Alt+Q",
    "Alt+S",
    "Ctrl+Tab",
    "Alt+C",
    "Alt+Z",
    "Quest Journal (Q)",
    "Write mail",
};

class DrawnMenuButton final : public UIBitmapButton {
public:
    void OnDraw() override
    {
        HDC dc = AcquireDrawTarget();
        if (!dc) return;
        const RECT bounds{m_x, m_y, m_x + m_w, m_y + m_h};
        shopui::FillRectColor(dc, bounds, m_state == 1 ? RGB(192, 208, 225) : RGB(222, 230, 241));
        const int left = m_x + (m_w - 9) / 2;
        const int top = m_y + (m_h - 11) / 2;
        HPEN pen = CreatePen(PS_SOLID, 1, RGB(28, 35, 46));
        HGDIOBJ oldPen = SelectObject(dc, pen);
        HGDIOBJ oldBrush = SelectObject(dc, GetStockObject(NULL_BRUSH));
        if (m_id == kButtonIdMail) {
            Rectangle(dc, left - 2, top + 1, left + 12, top + 11);
            MoveToEx(dc, left - 2, top + 1, nullptr);
            LineTo(dc, left + 5, top + 7);
            LineTo(dc, left + 11, top + 1);
        } else {
            Rectangle(dc, left, top + 2, left + 10, top + 12);
            Rectangle(dc, left + 2, top, left + 8, top + 3);
            MoveToEx(dc, left + 2, top + 5, nullptr);
            LineTo(dc, left + 8, top + 5);
            MoveToEx(dc, left + 2, top + 7, nullptr);
            LineTo(dc, left + 8, top + 7);
            MoveToEx(dc, left + 2, top + 9, nullptr);
            LineTo(dc, left + 6, top + 9);
        }
        SelectObject(dc, oldBrush);
        SelectObject(dc, oldPen);
        DeleteObject(pen);
        ReleaseDrawTarget(dc);
    }
};

#if RO_ENABLE_QT6_UI
QFont BuildBasicInfoFontFromHdc(HDC hdc, const char* fallbackFamily = "MS Sans Serif", int fallbackPixelSize = 13)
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

Qt::Alignment ToQtBasicInfoAlignment(UINT format)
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

void DrawBasicInfoTextQt(HDC hdc, const RECT& rect, const char* text, COLORREF color, UINT format)
{
    if (!hdc || !text || rect.right <= rect.left || rect.bottom <= rect.top) {
        return;
    }

    QString label = QString::fromLocal8Bit(text);
    if (label.isEmpty()) {
        return;
    }

    const int width = rect.right - rect.left;
    const int height = rect.bottom - rect.top;
    const QFont font = BuildBasicInfoFontFromHdc(hdc);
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
    painter.drawText(QRect(0, 0, width, height), ToQtBasicInfoAlignment(format) | Qt::TextSingleLine, label);
    AlphaBlendArgbToHdc(hdc, rect.left, rect.top, width, height, pixels.data(), width, height);
}
#endif

RECT MakeBasicInfoRect(int x, int y, int left, int top, int width, int height)
{
    RECT rect{ x + left, y + top, x + left + width, y + top + height };
    return rect;
}

bool IsPointInRect(const RECT& rect, int x, int y)
{
    return x >= rect.left && x < rect.right && y >= rect.top && y < rect.bottom;
}

std::string ToLowerAscii(std::string value)
{
    std::transform(value.begin(), value.end(), value.begin(), [](unsigned char ch) {
        return static_cast<char>(std::tolower(ch));
    });
    return value;
}

std::string NormalizeSlash(std::string value)
{
    std::replace(value.begin(), value.end(), '/', '\\');
    return value;
}

std::string NormalizeJobDisplayName(const std::string& raw)
{
    std::string out;
    out.reserve(raw.size());

    bool startOfWord = true;
    bool previousWasSpace = false;
    for (unsigned char ch : raw) {
        if (ch == '_') {
            if (!out.empty() && !previousWasSpace) {
                out.push_back(' ');
            }
            startOfWord = true;
            previousWasSpace = true;
            continue;
        }

        if (std::isspace(ch)) {
            if (!out.empty() && !previousWasSpace) {
                out.push_back(' ');
            }
            startOfWord = true;
            previousWasSpace = true;
            continue;
        }

        if (std::isalpha(ch)) {
            out.push_back(static_cast<char>(startOfWord ? std::toupper(ch) : std::tolower(ch)));
        } else {
            out.push_back(static_cast<char>(ch));
        }

        startOfWord = false;
        previousWasSpace = false;
    }

    while (!out.empty() && out.back() == ' ') {
        out.pop_back();
    }
    return out;
}

HFONT GetBasicInfoSmallFont()
{
    static HFONT s_font = nullptr;
    if (s_font) {
        return s_font;
    }
    s_font = CreateFontA(-10, 0, 0, 0, FW_NORMAL, FALSE, FALSE, FALSE,
        DEFAULT_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS,
        CLEARTYPE_QUALITY, DEFAULT_PITCH | FF_DONTCARE, "Tahoma");
    return s_font;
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

    static const char* kUiKor =
        "texture\\"
        "\xC0\xAF\xC0\xFA\xC0\xCE\xC5\xCD\xC6\xE4\xC0\xCC\xBD\xBA"
        "\\";

    const char* pathPrefixes[] = {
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
        kUiKor,
        "texture\\\xC0\xAF\xC0\xFA\xC0\xCE\xC5\xCD\xC6\xE4\xC0\xCC\xBD\xBA\\basic_interface\\",
        "data\\texture\\\xC0\xAF\xC0\xFA\xC0\xCE\xC5\xCD\xC6\xE4\xC0\xCC\xBD\xBA\\basic_interface\\",
        nullptr
    };

    std::string base = NormalizeSlash(fileName);
    AddUniqueCandidate(out, base);

    std::string filenameOnly = base;
    const size_t slashPos = filenameOnly.find_last_of('\\');
    if (slashPos != std::string::npos && slashPos + 1 < filenameOnly.size()) {
        filenameOnly = filenameOnly.substr(slashPos + 1);
    }

    for (int i = 0; pathPrefixes[i]; ++i) {
        AddUniqueCandidate(out, std::string(pathPrefixes[i]) + filenameOnly);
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

void DrawBitmapPixelsTransparent(HDC target, const shopui::BitmapPixels& bitmap, int x, int y, int width = -1, int height = -1)
{
    if (!target || !bitmap.IsValid()) {
        return;
    }

    const int drawWidth = width > 0 ? width : bitmap.width;
    const int drawHeight = height > 0 ? height : bitmap.height;
    AlphaBlendArgbToHdc(target,
                        x,
                        y,
                        drawWidth,
                        drawHeight,
                        bitmap.pixels.data(),
                        bitmap.width,
                        bitmap.height);
}

std::string CopyCharacterName(const CHARACTER_INFO& info)
{
    char buffer[25] = {};
    std::memcpy(buffer, info.name, sizeof(info.name));
    buffer[sizeof(info.name)] = '\0';
    return buffer;
}

std::string FormatNumber(int value)
{
    char source[32] = {};
    std::snprintf(source, sizeof(source), "%d", value);

    std::string out;
    const bool negative = value < 0;
    const char* digits = negative ? source + 1 : source;
    const size_t digitCount = std::strlen(digits);
    for (size_t index = 0; index < digitCount; ++index) {
        if (index != 0 && (digitCount - index) % 3 == 0) {
            out += ',';
        }
        out += digits[index];
    }
    if (negative) {
        out.insert(out.begin(), '-');
    }
    return out;
}

int ClampPercent(int value)
{
    return (std::max)(0, (std::min)(100, value));
}

} // namespace

UIBasicInfoWnd::UIBasicInfoWnd()
    : m_controlsCreated(false),
      m_menuButtons{},
      m_baseButton(nullptr),
      m_miniButton(nullptr),
      m_backgroundFull(),
      m_backgroundMini(),
    m_titleBarBitmap(),
      m_barBackground(),
      m_redLeft(),
      m_redMid(),
      m_redRight(),
      m_blueLeft(),
      m_blueMid(),
      m_blueRight(),
      m_lastDrawStateToken(0ull),
      m_hasDrawStateToken(false),
      m_hotButtonId(0),
      m_armedButtonId(0),
      m_pressedButtonId(0)
{
    Create(BasicFullWidth(), LoadSettingsIniInt("UIWindows", "BasicInfoWndMini", 0) == 1 ? BasicMiniHeight() : BasicFullHeight());
    int savedX = 0;
    int savedY = 0;
    if (LoadUiWindowPlacement("BasicInfoWnd", &savedX, &savedY)) {
        g_windowMgr.ClampWindowToClient(&savedX, &savedY, m_w, m_h);
    }
    g_windowMgr.PlaceRestoredFrame(*this, savedX, savedY);
}

UIBasicInfoWnd::~UIBasicInfoWnd()
{
    ReleaseAssets();
}

void UIBasicInfoWnd::SetShow(int show)
{
    UIWindow::SetShow(show);
    if (show != 0) {
        EnsureCreated();
        LayoutChildren();
    }
}

void UIBasicInfoWnd::Move(int x, int y)
{
    UIWindow::Move(x, y);
    if (m_controlsCreated) {
        LayoutChildren();
    }
}

bool UIBasicInfoWnd::IsUpdateNeed()
{
    if (m_show == 0) {
        return false;
    }
    if (m_isDirty != 0 || !m_hasDrawStateToken) {
        return true;
    }
    return BuildDisplayStateToken() != m_lastDrawStateToken;
}

msgresult_t UIBasicInfoWnd::SendMsg(UIWindow* sender, int msg, msgparam_t wparam, msgparam_t lparam, msgparam_t extra)
{
    (void)sender;
    (void)lparam;
    (void)extra;

    if (msg != 6) {
        return 0;
    }

    switch (wparam) {
    case kButtonIdStatus:
        g_windowMgr.ToggleWindow(UIWindowMgr::WID_STATUSWND);
        return 1;
    case kButtonIdBase:
        SetMiniMode(false);
        return 1;
    case kButtonIdMini:
        SetMiniMode(!IsMiniMode());
        return 1;
    case kButtonIdItems:
        g_windowMgr.ToggleWindow(UIWindowMgr::WID_ITEMWND);
        return 1;
    case kButtonIdEquip:
        g_windowMgr.ToggleWindow(UIWindowMgr::WID_EQUIPWND);
        return 1;
    case kButtonIdSkill:
        g_windowMgr.ToggleWindow(UIWindowMgr::WID_SKILLLISTWND);
        return 1;
    case kButtonIdOption:
        g_windowMgr.ToggleWindow(UIWindowMgr::WID_OPTIONWND);
        return 1;
    case kButtonIdMap:
        g_windowMgr.ToggleWindow(UIWindowMgr::WID_ROMAPWND);
        return 1;
    case kButtonIdComm:
        g_windowMgr.OpenChatRoomMake(true);
        return 1;
    case kButtonIdFriend:
        g_windowMgr.ToggleWindow(UIWindowMgr::WID_MESSENGERGROUPWND);
        return 1;
    case kButtonIdMail:
        if (ro::commerce::state.mail.visible) {
            ro::commerce::Command close;
            close.action = "close";
            close.to = "mail";
            ro::commerce::Action(close);
        } else {
            ro::commerce::OpenMailComposer();
        }
        return 1;
    case kButtonIdQuest:
        g_windowMgr.ToggleWindow(UIWindowMgr::WID_QUESTWND);
        return 1;
    default:
        return 1;
    }
}

void UIBasicInfoWnd::OnCreate(int x, int y)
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
        return;
    }

    for (size_t index = 0; index < kMenuButtonNames.size(); ++index) {
        if (kMenuButtonIds[index] == kButtonIdQuest || kMenuButtonIds[index] == kButtonIdMail) {
            auto* button = new DrawnMenuButton();
            button->Create(kMenuButtonIds[index] == kButtonIdQuest ? 42 : 18, 14);
            button->m_id = kMenuButtonIds[index];
            button->SetToolTip(kMenuButtonTooltips[index]);
            AddChild(button);
            m_menuButtons[index] = button;
            continue;
        }
        auto* button = new UIBitmapButton();
        const std::string offName = std::string("btn_") + kMenuButtonNames[index] + "_off.bmp";
        const std::string onName = std::string("btn_") + kMenuButtonNames[index] + "_on.bmp";
        const std::string offPath = ResolveUiAssetPath(offName.c_str());
        const std::string onPath = ResolveUiAssetPath(onName.c_str());
        button->SetBitmapName(offPath.c_str(), 0);
        button->SetBitmapName(onPath.c_str(), 1);
        button->SetBitmapName(onPath.c_str(), 2);
        button->Create(button->m_bitmapWidth, button->m_bitmapHeight);
        button->m_id = kMenuButtonIds[index];
        button->SetToolTip(kMenuButtonTooltips[index]);
        AddChild(button);
        m_menuButtons[index] = button;
    }

    m_baseButton = new UIBitmapButton();
    m_baseButton->SetBitmapName(ResolveUiAssetPath("sys_base_off.bmp").c_str(), 0);
    m_baseButton->SetBitmapName(ResolveUiAssetPath("sys_base_on.bmp").c_str(), 1);
    m_baseButton->SetBitmapName(ResolveUiAssetPath("sys_base_on.bmp").c_str(), 2);
    m_baseButton->Create(m_baseButton->m_bitmapWidth, m_baseButton->m_bitmapHeight);
    m_baseButton->m_id = kButtonIdBase;
    m_baseButton->SetToolTip("Base");
    AddChild(m_baseButton);

    m_miniButton = new UIBitmapButton();
    m_miniButton->SetBitmapName(ResolveUiAssetPath("sys_mini_off.bmp").c_str(), 0);
    m_miniButton->SetBitmapName(ResolveUiAssetPath("sys_mini_on.bmp").c_str(), 1);
    m_miniButton->SetBitmapName(ResolveUiAssetPath("sys_mini_on.bmp").c_str(), 2);
    m_miniButton->Create(m_miniButton->m_bitmapWidth, m_miniButton->m_bitmapHeight);
    m_miniButton->m_id = kButtonIdMini;
    m_miniButton->SetToolTip("Mini");
    AddChild(m_miniButton);

    LayoutChildren();
}

void UIBasicInfoWnd::OnDraw()
{
    if (IsQtUiRuntimeEnabled()) {
        m_lastDrawStateToken = BuildDisplayStateToken();
        m_hasDrawStateToken = true;
        m_isDirty = 0;
        return;
    }

    if (!g_hMainWnd || m_show == 0) {
        return;
    }

    EnsureCreated();

    HDC hdc = AcquireDrawTarget();
    if (!hdc) {
        return;
    }

    DrawNativeToHdc(hdc);
    ReleaseDrawTarget(hdc);
}

void UIBasicInfoWnd::DrawNativeToHdc(HDC hdc)
{
    if(!hdc||!m_show)return;
    EnsureCreated();
    const DisplayData data = BuildDisplayData();
    if (m_h == BasicMiniHeight()) {
        DrawCachedBitmap(hdc, m_backgroundMini, m_x, m_y);

        if (m_titleBarBitmap.IsValid()) {
            DrawBitmapPixelsTransparent(hdc, m_titleBarBitmap, m_x, m_y, m_w, kTitleBarHeight);
        }

        DrawWindowText(hdc, m_x + 18, m_y + 3, data.name.c_str(), RGB(255, 255, 255));
        DrawWindowText(hdc, m_x + 17, m_y + 2, data.name.c_str(), RGB(0, 0, 0));

        char topLine[128] = {};
        std::snprintf(topLine, sizeof(topLine), "Lv. %2d / %s / Exp. %d %%", data.level, data.jobName.c_str(), data.expPercent);
        DrawWindowText(hdc, m_x + 265, m_y + 3, topLine, RGB(255, 255, 255), DT_RIGHT | DT_TOP | DT_SINGLELINE);
        DrawWindowText(hdc, m_x + 264, m_y + 2, topLine, RGB(0, 0, 0), DT_RIGHT | DT_TOP | DT_SINGLELINE);

        const std::string zenyText = FormatNumber(data.money);
        char bottomLine[160] = {};
        std::snprintf(bottomLine,
            sizeof(bottomLine),
            "HP %3lld / %3lld  |  SP %3lld / %3lld  |  %s Z",
            data.hp,
            data.maxHp,
            data.sp,
            data.maxSp,
            zenyText.c_str());
        DrawWindowText(hdc, m_x + 275, m_y + 18, bottomLine, RGB(0, 0, 0), DT_RIGHT | DT_TOP | DT_SINGLELINE);
    } else {
        DrawCachedBitmap(hdc, m_backgroundFull, m_x, m_y);

        if (m_titleBarBitmap.IsValid()) {
            DrawBitmapPixelsTransparent(hdc, m_titleBarBitmap, m_x, m_y, m_w, kTitleBarHeight);
        }

        DrawWindowText(hdc, m_x + 18, m_y + 3, "Basic Info", RGB(255, 255, 255));
        DrawWindowText(hdc, m_x + 17, m_y + 2, "Basic Info", RGB(0, 0, 0));
        DrawWindowText(hdc, m_x + 9, m_y + 23, data.name.c_str(), RGB(0, 0, 0));
        DrawWindowText(hdc, m_x + 9, m_y + 36, data.jobName.c_str(), RGB(0, 0, 0));

        const int hpPercent = VitalBarFill(data.hp, data.maxHp, 100);
        DrawBar(hdc, m_x + 110, m_y + 22, hpPercent, hpPercent < 25);
        DrawBar(hdc, m_x + 110, m_y + 43, VitalBarFill(data.sp, data.maxSp, 100), false);

        char text[128] = {};
        std::snprintf(text, sizeof(text), "HP      %3lld  /  %3lld", data.hp, data.maxHp);
        DrawWindowText(hdc, m_x + 95, m_y + 30, text, RGB(0, 0, 0), DT_LEFT | DT_TOP | DT_SINGLELINE, GetBasicInfoSmallFont(), 15);

        std::snprintf(text, sizeof(text), "SP      %3lld  /  %3lld", data.sp, data.maxSp);
        DrawWindowText(hdc, m_x + 95, m_y + 51, text, RGB(0, 0, 0), DT_LEFT | DT_TOP | DT_SINGLELINE, GetBasicInfoSmallFont(), 15);

        std::snprintf(text, sizeof(text), "Base Lv. %d", data.level);
        DrawWindowText(hdc, m_x + 17, m_y + 72, text, RGB(0, 0, 0));
        DrawExpBar(hdc, m_x + 84, m_y + 77, data.expPercent);

        std::snprintf(text, sizeof(text), "Job Lv. %d", data.jobLevel);
        DrawWindowText(hdc, m_x + 17, m_y + 82, text, RGB(0, 0, 0));
        DrawExpBar(hdc, m_x + 84, m_y + 87, data.jobExpPercent);

        std::snprintf(text, sizeof(text), "Weight : %3d / %3d", data.weight, data.maxWeight);
        const COLORREF weightColor = (data.maxWeight > 0 && data.weight * 100 >= data.maxWeight * 50) ? RGB(255, 0, 0) : RGB(0, 0, 0);
        DrawWindowText(hdc, m_x + 5, m_y + 103, text, weightColor);

        const std::string zenyText = FormatNumber(data.money);
        std::snprintf(text, sizeof(text), "Zeny : %s", zenyText.c_str());
        DrawWindowText(hdc, m_x + 107, m_y + 103, text, RGB(0, 0, 0));
    }

    DrawChildrenToHdc(hdc);
    m_lastDrawStateToken = BuildDisplayStateToken();
    m_hasDrawStateToken = true;
    m_isDirty = 0;
}

void UIBasicInfoWnd::OnLBtnDown(int x, int y)
{
    if (IsQtUiRuntimeEnabled()) {
        const int hitButton = HitQtButton(x, y);
        if (hitButton != 0) {
            m_armedButtonId = hitButton;
            m_hotButtonId = hitButton;
            m_pressedButtonId = hitButton;
            Invalidate();
            UIWindow::OnLBtnDown(x, y);
            return;
        }
    }

    UIFrameWnd::OnLBtnDown(x, y);
}

void UIBasicInfoWnd::OnLBtnUp(int x, int y)
{
    if (IsQtUiRuntimeEnabled()) {
        const bool wasDragging = m_isDragging != 0;
        const int armedButton = m_armedButtonId;
        m_armedButtonId = 0;
        m_pressedButtonId = 0;
        UIFrameWnd::OnLBtnUp(x, y);
        UpdateQtButtonInteraction(x, y);
        if (!wasDragging && armedButton != 0 && HitQtButton(x, y) == armedButton) {
            SendMsg(this, 6, armedButton, 0, 0);
        }
        return;
    }

    UIFrameWnd::OnLBtnUp(x, y);
}

void UIBasicInfoWnd::OnLBtnDblClk(int x, int y)
{
    if (y >= m_y && y < m_y + kTitleBarHeight) {
        SetMiniMode(m_h != BasicMiniHeight());
        return;
    }
    UIFrameWnd::OnLBtnDblClk(x, y);
}

void UIBasicInfoWnd::OnMouseMove(int x, int y)
{
    UIFrameWnd::OnMouseMove(x, y);
    if (IsQtUiRuntimeEnabled()) {
        UpdateQtButtonInteraction(x, y);
    }
}

void UIBasicInfoWnd::OnMouseHover(int x, int y)
{
    if (IsQtUiRuntimeEnabled()) {
        UpdateQtButtonInteraction(x, y);
        return;
    }
    UIWindow::OnMouseHover(x, y);
}

int UIBasicInfoWnd::HitQtButton(int x, int y) const
{
    if (m_show == 0 || m_isDragging != 0) {
        return 0;
    }

    if (m_h == BasicMiniHeight()) {
        const RECT baseRect = MakeBasicInfoRect(m_x, m_y, kBaseButtonX, kTopButtonY, kQtTopButtonWidth, kQtTopButtonHeight);
        return IsPointInRect(baseRect, x, y) ? kButtonIdBase : 0;
    }

    const RECT miniRect = MakeBasicInfoRect(m_x, m_y, MiniButtonX(), kTopButtonY, kQtTopButtonWidth, kQtTopButtonHeight);
    if (IsPointInRect(miniRect, x, y)) {
        return kButtonIdMini;
    }

    for (size_t index = 0; index < kMenuButtonIds.size(); ++index) {
        const auto layout = basicInfoLayout::menuButton(static_cast<int>(index));
        const RECT buttonRect = MakeBasicInfoRect(m_x, m_y, layout.x, layout.y, layout.width, layout.height);
        if (IsPointInRect(buttonRect, x, y)) {
            return kMenuButtonIds[index];
        }
    }
    return 0;
}

void UIBasicInfoWnd::UpdateQtButtonInteraction(int x, int y)
{
    const int hotButton = (m_isDragging != 0 || x < 0 || y < 0) ? 0 : HitQtButton(x, y);
    const int pressedButton = (m_armedButtonId != 0 && hotButton == m_armedButtonId) ? m_armedButtonId : 0;
    const bool hoverIdentity = x >= m_x + 12 && x < m_x + 220 && y >= m_y + 24 && y < m_y + 61;
    if (m_hoverIdentity != hoverIdentity || m_hotButtonId != hotButton || m_pressedButtonId != pressedButton) {
        Invalidate();
    }
    m_hoverIdentity = hoverIdentity;
    m_hotButtonId = hotButton;
    m_pressedButtonId = pressedButton;
}

bool UIBasicInfoWnd::GetHoveredItemForQt(shopui::ItemHoverInfo* info) const
{
    if (!info || !m_show || m_isDragging) return false;
    if (m_hoverIdentity && !IsMiniMode()) {
        const DisplayData display = BuildDisplayData();
        info->text = display.name + " - " + display.jobName;
        info->anchorRect = RECT{m_x + 12, m_y + 25, m_x + 220, m_y + 60};
        return info->IsValid();
    }
    static const std::array<const char*, kMenuButtonIds.size()> labels = {
        "Character status - Alt+A", "Options - Alt+O", "Inventory - Alt+E", "Equipment - Alt+Q",
        "Skills - Alt+S", "World map - Ctrl+Tab", "Chat - Alt+C", "Friends / messenger - Alt+Z",
        "Quest Journal - Q", "Write mail"
    };
    for (int index = 0; index < GetQtMenuButtonCount(); ++index) {
        QtButtonDisplay button{};
        if (GetQtMenuButtonDisplayForQt(index, &button) && button.visible && button.hovered) {
            info->text = labels[index];
            info->anchorRect = RECT{button.x, button.y, button.x + button.width, button.y + button.height};
            return true;
        }
    }
    return false;
}

void UIBasicInfoWnd::StoreInfo()
{
    SaveSettingsIniIntValues("UIWindows", {
        {"BasicInfoWndX", m_x}, {"BasicInfoWndY", m_y}, {"BasicInfoWndMini", IsMiniMode()}
    });
}

void UIBasicInfoWnd::NewHeight(int height)
{
    const int previousHeight = m_h;
    Resize(BasicFullWidth(), height == BasicMiniHeight() ? BasicMiniHeight() : BasicFullHeight());
    g_windowMgr.MoveSnapNeighborsAfterHeightChange(this, previousHeight);
    int x = m_x, y = m_y;
    g_windowMgr.ClampWindowToClient(&x, &y, m_w, m_h);
    Move(x, y);
    LayoutChildren();
}

bool UIBasicInfoWnd::IsMiniMode() const
{
    return m_h == BasicMiniHeight();
}

bool UIBasicInfoWnd::GetDisplayDataForQt(DisplayData* outData) const
{
    if (!outData) {
        return false;
    }

    *outData = BuildDisplayData();
    return true;
}

int UIBasicInfoWnd::GetQtSystemButtonCount() const
{
    return 2;
}

bool UIBasicInfoWnd::GetQtSystemButtonDisplayForQt(int index, QtButtonDisplay* out) const
{
    if (!out || index < 0 || index >= GetQtSystemButtonCount()) {
        return false;
    }

    switch (index) {
    case 0:
        out->id = kButtonIdBase;
        out->x = m_x + kBaseButtonX;
        out->y = m_y + kTopButtonY;
        out->width = kQtTopButtonWidth;
        out->height = kQtTopButtonHeight;
        out->label = "B";
        out->visible = IsMiniMode();
        out->hovered = out->visible && m_hotButtonId == out->id;
        out->pressed = out->visible && m_pressedButtonId == out->id;
        return true;
    case 1:
        out->id = kButtonIdMini;
        out->x = m_x + MiniButtonX();
        out->y = m_y + kTopButtonY;
        out->width = kQtTopButtonWidth;
        out->height = kQtTopButtonHeight;
        out->label = "_";
        out->visible = !IsMiniMode();
        out->hovered = out->visible && m_hotButtonId == out->id;
        out->pressed = out->visible && m_pressedButtonId == out->id;
        return true;
    default:
        return false;
    }
}

int UIBasicInfoWnd::GetQtMenuButtonCount() const
{
    return static_cast<int>(kMenuButtonIds.size());
}

bool UIBasicInfoWnd::GetQtMenuButtonDisplayForQt(int index, QtButtonDisplay* out) const
{
    if (!out || index < 0 || index >= GetQtMenuButtonCount()) {
        return false;
    }

    static const std::array<const char*, 10> kMenuLabels = {
        "ST", "OP", "IT", "EQ", "SK", "MP", "CM", "FR", "Quest", "Mail"
    };

    out->id = kMenuButtonIds[static_cast<size_t>(index)];
    const auto layout = basicInfoLayout::menuButton(index);
    out->x = m_x + layout.x;
    out->y = m_y + layout.y;
    out->width = kQtMenuButtonWidth;
    out->height = kQtMenuButtonHeight;
    out->label = kMenuLabels[static_cast<size_t>(index)];
    out->icon = kMenuButtonNames[static_cast<size_t>(index)];
    out->visible = !IsMiniMode();
    out->hovered = out->visible && m_hotButtonId == out->id;
    out->pressed = out->visible && m_pressedButtonId == out->id;
    return true;
}

void UIBasicInfoWnd::EnsureCreated()
{
    if (!m_controlsCreated) {
        OnCreate(0, 0);
    }
}

void UIBasicInfoWnd::LayoutChildren()
{
    if (!m_controlsCreated) {
        return;
    }

    for (size_t index = 0; index < m_menuButtons.size(); ++index) {
        if (!m_menuButtons[index]) {
            continue;
        }
        if (kMenuButtonIds[index] == kButtonIdQuest) {
            m_menuButtons[index]->Move(m_x + 210, m_y + 2);
        } else if (kMenuButtonIds[index] == kButtonIdMail) {
            m_menuButtons[index]->Move(m_x + 190, m_y + 2);
        } else {
            m_menuButtons[index]->Move(m_x + 207 + static_cast<int>(36 * (index % 2)), m_y + 22 + static_cast<int>(24 * (index / 2)));
        }
        m_menuButtons[index]->SetShow(m_h == BasicFullHeight() ? 1 : 0);
    }

    if (m_baseButton) {
        m_baseButton->Move(m_x + kBaseButtonX, m_y + kTopButtonY);
        m_baseButton->SetShow(m_h == BasicMiniHeight() ? 1 : 0);
    }
    if (m_miniButton) {
        m_miniButton->Move(m_x + MiniButtonX(), m_y + kTopButtonY);
        m_miniButton->SetShow(m_h == BasicFullHeight() ? 1 : 0);
    }
}

void UIBasicInfoWnd::SetMiniMode(bool miniMode)
{
    NewHeight(miniMode ? BasicMiniHeight() : BasicFullHeight());
    StoreInfo();
}

UIBasicInfoWnd::DisplayData UIBasicInfoWnd::BuildDisplayData() const
{
    DisplayData data{};
    if (const char* name = g_session.GetPlayerName()) data.name = name;
    if (const char* job = g_session.GetJobDisplayName(g_session.m_playerJob)) data.jobName = job;

    if (const CHARACTER_INFO* info = g_session.GetSelectedCharacterInfo()) {
        if (data.name.empty()) {
            data.name = CopyCharacterName(*info);
        }
        if (const char* job = g_session.GetJobDisplayName(info->job)) data.jobName = job;
        data.level = info->level;
        data.jobLevel = info->joblevel;
        data.hp = g_session.GetCharacterVitals().hp;
        data.maxHp = g_session.GetCharacterVitals().maxHp;
        data.sp = g_session.GetCharacterVitals().sp;
        data.maxSp = g_session.GetCharacterVitals().maxSp;
        data.money = info->money;
        data.expPercent = ClampPercent(info->exp);
        data.jobExpPercent = ClampPercent(info->jobexp);
    }

    if (g_world.m_player) {
        data.hp = g_world.m_player->m_Hp;
        data.maxHp = g_world.m_player->m_MaxHp;
        data.sp = g_world.m_player->m_Sp;
        data.maxSp = g_world.m_player->m_MaxSp;
        if (data.level <= 0) {
            data.level = static_cast<int>(g_world.m_player->m_clevel);
        }
        if (data.jobName.empty()) {
            if (const char* job = g_session.GetJobDisplayName(g_world.m_player->m_job)) data.jobName = job;
        }
    }

    int liveBaseExpPercent = 0;
    if (g_session.TryGetBaseExpPercent(&liveBaseExpPercent)) {
        data.expPercent = liveBaseExpPercent;
    }

    int liveJobExpPercent = 0;
    if (g_session.TryGetJobExpPercent(&liveJobExpPercent)) {
        data.jobExpPercent = liveJobExpPercent;
    }

    data.level = (std::max)(data.level, 0);
    data.jobLevel = (std::max)(data.jobLevel, 0);
    data.hp = (std::max)(data.hp, 0LL);
    data.maxHp = (std::max)(data.maxHp, 0LL);
    data.sp = (std::max)(data.sp, 0LL);
    data.maxSp = (std::max)(data.maxSp, 0LL);
    data.jobName = NormalizeJobDisplayName(data.jobName);
    data.weight = (std::max)(0, g_session.m_weight);
    data.maxWeight = (std::max)(0, g_session.m_maxWeight);
    return data;
}

unsigned long long UIBasicInfoWnd::BuildDisplayStateToken() const
{
    const DisplayData data = BuildDisplayData();

    unsigned long long hash = 1469598103934665603ull;
    const auto mixValue = [&hash](unsigned long long value) {
        hash ^= value;
        hash *= 1099511628211ull;
    };
    const auto mixString = [&mixValue](const std::string& value) {
        for (unsigned char ch : value) {
            mixValue(static_cast<unsigned long long>(ch));
        }
        mixValue(0xFFull);
    };

    mixValue(static_cast<unsigned long long>(m_show));
    mixValue(static_cast<unsigned long long>(m_x));
    mixValue(static_cast<unsigned long long>(m_y));
    mixValue(static_cast<unsigned long long>(m_w));
    mixValue(static_cast<unsigned long long>(m_h));
    mixValue(static_cast<unsigned long long>(m_hoverIdentity));
    mixValue(static_cast<unsigned long long>(m_hotButtonId));
    mixValue(static_cast<unsigned long long>(m_pressedButtonId));
    mixString(data.name);
    mixString(data.jobName);
    mixValue(static_cast<unsigned long long>(data.level));
    mixValue(static_cast<unsigned long long>(data.jobLevel));
    mixValue(static_cast<unsigned long long>(data.hp));
    mixValue(static_cast<unsigned long long>(data.maxHp));
    mixValue(static_cast<unsigned long long>(data.sp));
    mixValue(static_cast<unsigned long long>(data.maxSp));
    mixValue(static_cast<unsigned long long>(data.money));
    mixValue(static_cast<unsigned long long>(data.weight));
    mixValue(static_cast<unsigned long long>(data.maxWeight));
    mixValue(static_cast<unsigned long long>(data.expPercent));
    mixValue(static_cast<unsigned long long>(data.jobExpPercent));
    return hash;
}

void UIBasicInfoWnd::DrawCachedBitmap(HDC hdc, const shopui::BitmapPixels& bitmap, int x, int y) const
{
    DrawBitmapPixelsTransparent(hdc, bitmap, x, y);
}

void UIBasicInfoWnd::DrawBar(HDC hdc, int x, int y, int percent, bool redBar) const
{
    DrawBitmapPixelsTransparent(hdc, m_barBackground, x, y, kBarWidth, kBarHeight);

    const shopui::BitmapPixels& left = redBar ? m_redLeft : m_blueLeft;
    const shopui::BitmapPixels& mid = redBar ? m_redMid : m_blueMid;
    const shopui::BitmapPixels& right = redBar ? m_redRight : m_blueRight;
    if (!left.IsValid() || !mid.IsValid() || !right.IsValid()) {
        return;
    }

    const int fillWidth = kBarWidth * ClampPercent(percent) / 100;
    if (fillWidth <= 0) {
        return;
    }

    if (fillWidth <= left.width) {
        DrawBitmapPixelsTransparent(hdc, left, x, y, fillWidth, left.height);
        return;
    }

    DrawBitmapPixelsTransparent(hdc, left, x, y, left.width, left.height);
    int remainingWidth = fillWidth - left.width;
    int cursorX = x + left.width;

    const int rightWidth = remainingWidth > right.width ? right.width : 0;
    const int midWidth = (std::max)(0, remainingWidth - rightWidth);
    if (midWidth > 0) {
        DrawBitmapPixelsTransparent(hdc, mid, cursorX, y, midWidth, mid.height);
        cursorX += midWidth;
    }
    if (rightWidth > 0) {
        DrawBitmapPixelsTransparent(hdc, right, cursorX, y, rightWidth, right.height);
    }
}

void UIBasicInfoWnd::DrawExpBar(HDC hdc, int x, int y, int percent) const
{
    RECT outerRect = { x, y, x + kExpBarWidth, y + kExpBarHeight };
    HBRUSH backgroundBrush = CreateSolidBrush(RGB(255, 255, 255));
    FillRect(hdc, &outerRect, backgroundBrush);
    DeleteObject(backgroundBrush);

    HBRUSH borderBrush = CreateSolidBrush(RGB(56, 64, 88));
    FrameRect(hdc, &outerRect, borderBrush);
    DeleteObject(borderBrush);

    const int clampedPercent = ClampPercent(percent);
    const int innerWidth = (outerRect.right - outerRect.left - 2) * clampedPercent / 100;
    if (innerWidth <= 0) {
        return;
    }

    RECT fillRect = { x + 1, y + 1, x + 1 + innerWidth, y + kExpBarHeight - 1 };
    HBRUSH fillBrush = CreateSolidBrush(RGB(129, 146, 199));
    FillRect(hdc, &fillRect, fillBrush);
    DeleteObject(fillBrush);
}

void UIBasicInfoWnd::DrawWindowText(HDC hdc, int x, int y, const char* text, COLORREF color, UINT format, HFONT font, int height) const
{
    RECT rect = { x, y, m_x + m_w - 4, y + height };
    SetBkMode(hdc, TRANSPARENT);
    SetTextColor(hdc, color);
    HGDIOBJ oldFont = SelectObject(hdc, font ? font : GetStockObject(DEFAULT_GUI_FONT));
#if RO_ENABLE_QT6_UI
    DrawBasicInfoTextQt(hdc, rect, text ? text : "", color, format);
#else
    DrawTextA(hdc, text ? text : "", -1, &rect, format);
#endif
    SelectObject(hdc, oldFont);
}

void UIBasicInfoWnd::LoadAssets()
{
    if (!m_backgroundFull.IsValid()) {
        m_backgroundFull = LoadBitmapPixelsFromGameData(ResolveUiAssetPath("basewin_bg.bmp"));
    }
    if (!m_backgroundMini.IsValid()) {
        m_backgroundMini = LoadBitmapPixelsFromGameData(ResolveUiAssetPath("basewin_mini.bmp"));
    }
    if (!m_titleBarBitmap.IsValid()) {
        m_titleBarBitmap = LoadBitmapPixelsFromGameData(ResolveUiAssetPath("titlebar_fix.bmp"));
    }
    if (!m_barBackground.IsValid()) {
        m_barBackground = LoadBitmapPixelsFromGameData(ResolveUiAssetPath("GZE_BG.BMP"));
    }
    if (!m_redLeft.IsValid()) {
        m_redLeft = LoadBitmapPixelsFromGameData(ResolveUiAssetPath("gzered_left.bmp"));
    }
    if (!m_redMid.IsValid()) {
        m_redMid = LoadBitmapPixelsFromGameData(ResolveUiAssetPath("gzered_mid.bmp"));
    }
    if (!m_redRight.IsValid()) {
        m_redRight = LoadBitmapPixelsFromGameData(ResolveUiAssetPath("gzered_right.bmp"));
    }
    if (!m_blueLeft.IsValid()) {
        m_blueLeft = LoadBitmapPixelsFromGameData(ResolveUiAssetPath("gzeblue_left.bmp"));
    }
    if (!m_blueMid.IsValid()) {
        m_blueMid = LoadBitmapPixelsFromGameData(ResolveUiAssetPath("gzeblue_mid.bmp"));
    }
    if (!m_blueRight.IsValid()) {
        m_blueRight = LoadBitmapPixelsFromGameData(ResolveUiAssetPath("gzeblue_right.bmp"));
    }
}

void UIBasicInfoWnd::ReleaseAssets()
{
    m_backgroundFull.Clear();
    m_backgroundMini.Clear();
    m_titleBarBitmap.Clear();
    m_barBackground.Clear();
    m_redLeft.Clear();
    m_redMid.Clear();
    m_redRight.Clear();
    m_blueLeft.Clear();
    m_blueMid.Clear();
    m_blueRight.Clear();
}
