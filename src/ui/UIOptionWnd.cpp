#include "qtui/QtDesktopDialogs.h"
#include "UiMetrics.h"
#include "UIOptionWnd.h"
#include "UISourceCombo.h"

#include "audio/Audio.h"
#include "core/File.h"
#include "core/SettingsIni.h"
#include "main/WinMain.h"
#include "qtui/QtPlatformWindow.h"
#include "qtui/QtUiRuntime.h"
#include "render/DC.h"
#include "res/Bitmap.h"
#include "ui/UiScale.h"
#include "ui/UIWindowMgr.h"
#include "gamemode/GameMode.h"
#include "session/Session.h"

#include <windows.h>

#include <algorithm>
#include <array>
#include <cstdio>
#include <cmath>
#include <cstring>
#include <filesystem>
#include <string>
#include <utility>
#include <vector>

#if RO_ENABLE_QT6_UI
#include <QFont>
#include <QFontMetrics>
#include <QImage>
#include <QPainter>
#include <QScreen>
#include <QString>
#include <QWindow>
#endif

namespace {

constexpr char kOptionWndSection[] = "OptionWnd";
constexpr char kOptionWndXValue[] = "X";
constexpr char kOptionWndYValue[] = "Y";
constexpr char kOptionWndWValue[] = "W";
constexpr char kOptionWndHValue[] = "H";
constexpr char kOptionWndOrgHValue[] = "OrgH";
constexpr char kOptionWndShowValue[] = "Show";
constexpr char kOptionWndBgmVolumeValue[] = "BgmVolume";
constexpr char kOptionWndSoundVolumeValue[] = "SoundVolume";
constexpr char kOptionWndBgmOnValue[] = "BgmOn";
constexpr char kOptionWndSoundOnValue[] = "SoundOn";
constexpr char kOptionWndNoCtrlValue[] = "NoCtrl";
constexpr char kOptionWndFogOnValue[] = "FogOn";
constexpr char kOptionWndCollapsedValue[] = "Collapsed";
constexpr char kOptionWndTabValue[] = "Tab";

constexpr int kDefaultWidth = 308;
constexpr int kDefaultHeight = 422;
constexpr int kCollapsedHeight = 17;
constexpr int kTitleBarHeight = uiMetrics::titleHeight;
constexpr int kDefaultX = 185;
constexpr int kDefaultY = 300;
constexpr int kSliderMin = 0;
constexpr int kSliderMax = 127;
constexpr int kTabHeight = 18;
constexpr int kGraphicsRowHeight = 24;

std::vector<std::string> FindGroundPromptSkins()
{
    std::vector<std::string> skins;
    std::error_code error;
    for (std::filesystem::directory_iterator entry("skin", error), end;
         !error && entry != end; entry.increment(error)) {
        std::error_code typeError;
        const auto& path = entry->path();
        if (entry->is_directory(typeError)) {
            skins.push_back(path.filename().string());
        } else if (entry->is_regular_file(typeError) && _stricmp(path.extension().string().c_str(), ".zip") == 0) {
            skins.push_back(path.stem().string());
        }
    }
    const auto compare = [](const auto& a, const auto& b) { return _stricmp(a.c_str(), b.c_str()); };
    std::sort(skins.begin(), skins.end(), [&](const auto& a, const auto& b) {
        const int order = compare(a, b);
        return order == 0 ? a < b : order < 0;
    });
    skins.erase(std::unique(skins.begin(), skins.end(), [&](const auto& a, const auto& b) {
        return compare(a, b) == 0;
    }), skins.end());
    skins.insert(skins.begin(), std::string{});
    return skins;
}
constexpr int kWindowCornerRadius = 10;
constexpr int kToggleSize = 16;

constexpr COLORREF kFallbackTitleBarColor = RGB(98, 114, 158);
constexpr COLORREF kFallbackBodyColor = RGB(244, 247, 252);
constexpr COLORREF kWindowBorderColor = RGB(57, 66, 86);
constexpr COLORREF kContentFillColor = RGB(255, 255, 255);
constexpr COLORREF kContentBorderColor = RGB(160, 171, 194);
constexpr COLORREF kInactiveTabFillColor = RGB(220, 228, 241);
constexpr COLORREF kInactiveTabBorderColor = RGB(122, 136, 167);
constexpr COLORREF kActiveTabFillColor = RGB(255, 255, 255);
constexpr COLORREF kActiveTabBorderColor = RGB(95, 112, 150);
constexpr COLORREF kHeaderButtonFillColor = RGB(248, 250, 255);
constexpr COLORREF kHeaderButtonBorderColor = RGB(96, 112, 150);
constexpr COLORREF kHeaderButtonTextColor = RGB(40, 55, 92);
constexpr COLORREF kSettingRowFillColor = RGB(247, 250, 255);
constexpr COLORREF kSettingRowBorderColor = RGB(176, 186, 208);
constexpr COLORREF kSliderTrackFillColor = RGB(182, 194, 219);
constexpr COLORREF kSliderTrackBorderColor = RGB(111, 125, 160);
constexpr COLORREF kSliderKnobFillColor = RGB(255, 255, 255);
constexpr COLORREF kSliderKnobBorderColor = RGB(87, 101, 136);

constexpr int kCheckIdBgm = 401;
constexpr int kCheckIdSound = 402;
constexpr int kCheckIdNoCtrl = 403;
constexpr int kCheckIdAttack = 404;
constexpr int kCheckIdSkill = 405;
constexpr int kCheckIdItem = 406;
constexpr int kCheckIdFog = 407;
constexpr int kCheckIdNoShift = 408;
constexpr int kNoShiftRow = 4;
constexpr char kNoShiftLabel[] = "No Shift (support skills on enemies)";

void SetNoShiftOption(bool enabled)
{
    g_session.m_isNoShift = enabled;
    for (auto& flag : g_session.m_cmdOnOffSet) {
        if (flag.second == 105) { // /noshift
            flag.first = enabled;
            break;
        }
    }
    if (g_windowMgr.m_commandListWnd) g_windowMgr.m_commandListWnd->Invalidate();
}


constexpr std::array<RenderBackendType, 4> kRendererEntries = {
    RenderBackendType::LegacyDirect3D7,
    RenderBackendType::Direct3D11,
    RenderBackendType::Direct3D12,
    RenderBackendType::Vulkan,
};

constexpr std::array<std::pair<int, int>, 17> kFallbackResolutionEntries = {{
    { 640, 480 },
    { 800, 600 },
    { 960, 540 },
    { 1024, 768 },
    { 1152, 648 },
    { 1280, 720 },
    { 1280, 800 },
    { 1280, 960 },
    { 1280, 1024 },
    { 1366, 768 },
    { 1440, 900 },
    { 1600, 900 },
    { 1680, 1050 },
    { 1920, 1080 },
    { 1920, 1200 },
    { 2560, 1440 },
    { 3840, 2160 },
}};

shopui::BitmapPixels LoadBitmapPixelsFromGameData(const char* path)
{
    return shopui::LoadBitmapPixelsFromGameData(path ? path : "", false);
}

void DrawBitmapPixelsStretched(HDC target, const shopui::BitmapPixels& bmp, const RECT& dst)
{
    if (!target || !bmp.IsValid()) {
        return;
    }

    BITMAPINFO bmi{};
    bmi.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
    bmi.bmiHeader.biWidth = bmp.width;
    bmi.bmiHeader.biHeight = -bmp.height;
    bmi.bmiHeader.biPlanes = 1;
    bmi.bmiHeader.biBitCount = 32;
    bmi.bmiHeader.biCompression = BI_RGB;

    SetStretchBltMode(target, HALFTONE);
    StretchDIBits(target,
        dst.left,
        dst.top,
        dst.right - dst.left,
        dst.bottom - dst.top,
        0,
        0,
        bmp.width,
        bmp.height,
        bmp.pixels.data(),
        &bmi,
        DIB_RGB_COLORS,
        SRCCOPY);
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
        "skin\\default\\interface\\",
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

std::string ResolveUiAssetPath(const std::vector<const char*>& names)
{
    for (const char* name : names) {
        if (!name || !*name) {
            continue;
        }

        const std::vector<std::string> candidates = BuildUiAssetCandidates(name);
        for (const std::string& candidate : candidates) {
            if (g_fileMgr.IsDataExist(candidate.c_str())) {
                return candidate;
            }
        }
    }

    return {};
}

bool PointInRectXY(const RECT& rc, int x, int y)
{
    return x >= rc.left && x < rc.right && y >= rc.top && y < rc.bottom;
}

void FillRectColor(HDC hdc, const RECT& rc, COLORREF color)
{
    HBRUSH brush = CreateSolidBrush(color);
    FillRect(hdc, &rc, brush);
    DeleteObject(brush);
}

void FillRoundedRectColor(HDC hdc, const RECT& rc, COLORREF color, int radius)
{
    if (!hdc) {
        return;
    }

    HBRUSH brush = CreateSolidBrush(color);
    HGDIOBJ oldBrush = SelectObject(hdc, brush);
    HGDIOBJ oldPen = SelectObject(hdc, GetStockObject(NULL_PEN));
    RoundRect(hdc, rc.left, rc.top, rc.right, rc.bottom, radius, radius);
    SelectObject(hdc, oldPen);
    SelectObject(hdc, oldBrush);
    DeleteObject(brush);
}

void DrawRectFrame(HDC hdc, const RECT& rc, COLORREF color)
{
    HBRUSH brush = CreateSolidBrush(color);
    FrameRect(hdc, &rc, brush);
    DeleteObject(brush);
}

void DrawWindowTitleText(HDC hdc, int x, int y, int windowRight, const char* text, COLORREF color)
{
    if (!hdc) {
        return;
    }

#if RO_ENABLE_QT6_UI
    LOGFONTA logFont{};
    if (HGDIOBJ fontObject = GetCurrentObject(hdc, OBJ_FONT)) {
        GetObjectA(fontObject, sizeof(logFont), &logFont);
    }
    const QString label = QString::fromLocal8Bit(text ? text : "");
    if (label.isEmpty()) {
        return;
    }
    const QString family = logFont.lfFaceName[0] != '\0'
        ? QString::fromLocal8Bit(logFont.lfFaceName)
        : QStringLiteral("MS Sans Serif");
    QFont font(family);
    font.setPixelSize(logFont.lfHeight != 0 ? (std::max)(1, static_cast<int>(std::abs(logFont.lfHeight))) : 12);
    font.setBold(logFont.lfWeight >= FW_BOLD);
    font.setStyleStrategy(QFont::NoAntialias);
    const QFontMetrics metrics(font);
    const int width = (std::max)(1, (std::min)(windowRight - x - 4, metrics.horizontalAdvance(label)));
    const int height = (std::max)(1, metrics.height());
    std::vector<unsigned int> pixels(static_cast<size_t>(width) * static_cast<size_t>(height), 0u);
    QImage image(reinterpret_cast<uchar*>(pixels.data()), width, height, width * static_cast<int>(sizeof(unsigned int)), QImage::Format_ARGB32);
    if (!image.isNull()) {
        QPainter painter(&image);
        painter.setRenderHint(QPainter::Antialiasing, false);
        painter.setRenderHint(QPainter::TextAntialiasing, false);
        painter.setFont(font);
        painter.setPen(QColor(GetRValue(color), GetGValue(color), GetBValue(color)));
        painter.drawText(0, metrics.ascent(), label);
        AlphaBlendArgbToHdc(hdc, x, y, width, height, pixels.data(), width, height);
    }
#else
    RECT rect = { x, y, windowRight - 4, y + 16 };
    SetBkMode(hdc, TRANSPARENT);
    SetTextColor(hdc, color);
    HGDIOBJ oldFont = SelectObject(hdc, GetStockObject(DEFAULT_GUI_FONT));
    DrawTextA(hdc, text ? text : "", -1, &rect, DT_LEFT | DT_TOP | DT_SINGLELINE);
    SelectObject(hdc, oldFont);
#endif
}

#if RO_ENABLE_QT6_UI
QFont BuildUiOptionFontFromHdc(HDC hdc)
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
    font.setPixelSize(logFont.lfHeight != 0 ? (std::max)(1, static_cast<int>(std::abs(logFont.lfHeight))) : 12);
    font.setBold(logFont.lfWeight >= FW_BOLD);
    font.setItalic(logFont.lfItalic != 0);
    font.setUnderline(logFont.lfUnderline != 0);
    font.setStrikeOut(logFont.lfStrikeOut != 0);
    font.setStyleStrategy(QFont::NoAntialias);
    return font;
}

int MeasureUiOptionTextWidth(HDC hdc, const char* text)
{
    const QString label = QString::fromLocal8Bit(text ? text : "");
    if (label.isEmpty()) {
        return 0;
    }
    const QFontMetrics metrics(BuildUiOptionFontFromHdc(hdc));
    return (std::max)(1, metrics.horizontalAdvance(label));
}

void DrawUiOptionText(HDC hdc, int x, int y, const char* text, COLORREF color)
{
    if (!hdc) {
        return;
    }

    const QString label = QString::fromLocal8Bit(text ? text : "");
    if (label.isEmpty()) {
        return;
    }

    const QFont font = BuildUiOptionFontFromHdc(hdc);
    const QFontMetrics metrics(font);
    const int width = (std::max)(1, metrics.horizontalAdvance(label));
    const int height = (std::max)(1, metrics.height());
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
    painter.drawText(0, metrics.ascent(), label);
    AlphaBlendArgbToHdc(hdc, x, y, width, height, pixels.data(), width, height);
}
#endif

int ClampSliderValue(int value)
{
    return (std::max)(kSliderMin, (std::min)(kSliderMax, value));
}

RenderBackendType NormalizeSelectableBackend(RenderBackendType backend)
{
    if (IsRenderBackendImplemented(backend) && IsRenderBackendSupported(backend)) {
        return backend;
    }

    for (RenderBackendType candidate : kRendererEntries) {
        if (IsRenderBackendImplemented(candidate) && IsRenderBackendSupported(candidate)) {
            return candidate;
        }
    }

    return RenderBackendType::Direct3D11;
}

const char* GetWindowModeName(WindowMode mode)
{
    switch (mode) {
    case WindowMode::Windowed:
        return "Windowed";
    case WindowMode::Fullscreen:
        return "Fullscreen";
    case WindowMode::BorderlessFullscreen:
        return "Borderless";
    default:
        return "Windowed";
    }
}

const char* GetAntiAliasingName(AntiAliasingMode mode)
{
    switch (mode) {
    case AntiAliasingMode::None:
        return "Off";
    case AntiAliasingMode::FXAA:
        return "FXAA";
    case AntiAliasingMode::SMAA:
        return "SMAA";
    default:
        return "Off";
    }
}

std::string FormatResolutionText(int width, int height)
{
    char buffer[32] = {};
    std::snprintf(buffer, sizeof(buffer), "%dx%d", width, height);
    return std::string(buffer);
}

std::string FormatMultiplierText(int value)
{
    char buffer[16] = {};
    std::snprintf(buffer, sizeof(buffer), "%dx", value);
    return std::string(buffer);
}

std::string FormatAnisotropicText(int level)
{
    if (level <= 1) {
        return "Off";
    }

    return FormatMultiplierText(level);
}

std::string FormatPercentText(int value)
{
    char buffer[16] = {};
    std::snprintf(buffer, sizeof(buffer), "%d%%", value);
    return std::string(buffer);
}

const char* GetVerticalSyncName(bool enabled)
{
    return enabled ? "On" : "Off";
}

const char* GetSpriteFilterName(SpriteFilterMode mode)
{
    return mode == SpriteFilterMode::Sharp ? "Sharp" : "Smooth";
}

std::string FormatFrameLimitText(int frameLimit)
{
    if (frameLimit <= 0) {
        return "Unlimited";
    }

    char buffer[16] = {};
    std::snprintf(buffer, sizeof(buffer), "%d", frameLimit);
    return std::string(buffer);
}

template <typename T>
T CycleListedValue(const std::vector<T>& values, T current, int direction)
{
    if (values.empty()) {
        return current;
    }

    for (size_t index = 0; index < values.size(); ++index) {
        if (values[index] == current) {
            int nextIndex = static_cast<int>(index) + (direction > 0 ? 1 : -1);
            if (nextIndex < 0) {
                nextIndex = static_cast<int>(values.size()) - 1;
            } else if (nextIndex >= static_cast<int>(values.size())) {
                nextIndex = 0;
            }
            return values[static_cast<size_t>(nextIndex)];
        }
    }

    return values.front();
}

void LoadSavedAudioSettingsFromIni(int* bgmVolume, int* soundVolume, int* bgmEnabled, int* soundEnabled)
{
    if (!bgmVolume || !soundVolume || !bgmEnabled || !soundEnabled) {
        return;
    }

    *bgmVolume = LoadSettingsIniInt(kOptionWndSection, kOptionWndBgmVolumeValue, *bgmVolume);
    *soundVolume = LoadSettingsIniInt(kOptionWndSection, kOptionWndSoundVolumeValue, *soundVolume);
    *bgmEnabled = LoadSettingsIniInt(kOptionWndSection, kOptionWndBgmOnValue, *bgmEnabled);
    *soundEnabled = LoadSettingsIniInt(kOptionWndSection, kOptionWndSoundOnValue, *soundEnabled);

    *bgmVolume = ClampSliderValue(*bgmVolume);
    *soundVolume = ClampSliderValue(*soundVolume);
    *bgmEnabled = (*bgmEnabled != 0) ? 1 : 0;
    *soundEnabled = (*soundEnabled != 0) ? 1 : 0;
}

} // namespace

bool IsOptionFogEnabled()
{
    return LoadSettingsIniInt(kOptionWndSection, kOptionWndFogOnValue, 1) != 0;
}

void ApplySavedAudioSettings()
{
    int bgmVolume = 100;
    int soundVolume = 100;
    int bgmEnabled = 1;
    int soundEnabled = 1;
    LoadSavedAudioSettingsFromIni(&bgmVolume, &soundVolume, &bgmEnabled, &soundEnabled);

    CAudio* audio = CAudio::GetInstance();
    if (!audio) {
        return;
    }

    g_isSoundOn = soundEnabled ? 1 : 0;
    audio->SetVolume(static_cast<float>(soundVolume) / 127.0f);
    audio->SetBgmVolume(bgmVolume);
    audio->SetBgmPaused(bgmEnabled == 0);
}

UIOptionWnd::UIOptionWnd()
    : m_controlsCreated(false),
      m_assetsProbed(false),
      m_frameBitmap(),
      m_bodyBitmap(),
      m_bgmOnCheckBox(nullptr),
      m_soundOnCheckBox(nullptr),
      m_noCtrlCheckBox(nullptr),
      m_attackSnapCheckBox(nullptr),
      m_skillSnapCheckBox(nullptr),
      m_itemSnapCheckBox(nullptr),
      m_noShiftCheckBox(nullptr),
      m_fogCheckBox(nullptr),
      m_orgHeight(kDefaultHeight),
      m_bgmVolume(100),
      m_soundVolume(100),
      m_bgmEnabled(1),
      m_soundEnabled(1),
      m_noCtrl(0),
      m_fogEnabled(1),
      m_guiScalePercent(GetConfiguredUiScalePercent()),
      m_appliedGuiScalePercent(GetConfiguredUiScalePercent()),
      m_buffScalePercent(GetConfiguredBuffScalePercent()),
      m_collapsed(0),
      m_activeTab(TabId_Game),
      m_captureShortcutBinding(-1),
      m_dragMode(DragMode_None),
      m_dragAnchorX(0),
      m_dragAnchorY(0),
      m_dragWindowStartX(0),
      m_dragWindowStartY(0),
      m_graphicsSettings(GetCachedGraphicsSettings()),
      m_appliedGraphicsSettings(GetCachedGraphicsSettings()),
      m_selectedRenderBackend(NormalizeSelectableBackend(GetConfiguredRenderBackend())),
      m_appliedRenderBackend(GetActiveRenderBackend())
{
    m_defCancelPushId = 135;
    Create(kDefaultWidth, kDefaultHeight);
    LoadSettings();
    g_windowMgr.PlaceRestoredFrame(*this, m_x, m_y);
}

UIOptionWnd::~UIOptionWnd()
{
    if (m_skinCombo) g_windowMgr.DeleteWindow(m_skinCombo);
    ClearResources();
}

void UIOptionWnd::SetShow(int show)
{
    if (!show && m_skinCombo) g_windowMgr.DeleteWindow(m_skinCombo);
    UIFrameWnd::SetShow(show);
}

void UIOptionWnd::ClearResources()
{
    m_frameBitmap.Clear();
    m_bodyBitmap.Clear();
    m_frameBitmapPath.clear();
    m_bodyBitmapPath.clear();
}

void UIOptionWnd::EnsureResources()
{
    if (m_assetsProbed) {
        return;
    }

    m_assetsProbed = true;
    m_frameBitmapPath = ResolveUiAssetPath({
        "titlebar_fix.bmp",
        "win_option.bmp",
        "optionwin.bmp",
        "win_option2.bmp",
        "win_option_t.bmp",
    });
    if (!m_frameBitmapPath.empty()) {
        m_frameBitmap = LoadBitmapPixelsFromGameData(m_frameBitmapPath.c_str());
    }

    m_bodyBitmapPath = ResolveUiAssetPath({
        "itemwin_mid.bmp",
        "win_option_sub.bmp",
        "win_option_body.bmp",
        "option_sub.bmp",
    });
    if (!m_bodyBitmapPath.empty()) {
        m_bodyBitmap = LoadBitmapPixelsFromGameData(m_bodyBitmapPath.c_str());
    }
}

void UIOptionWnd::RefreshResolutionEntries()
{
    m_resolutionEntries.clear();

    const auto appendResolutionEntry = [this](int width, int height) {
        if (width < 640 || height < 480) {
            return;
        }

        if (FindResolutionIndex(width, height) >= 0) {
            return;
        }

        m_resolutionEntries.push_back(ResolutionEntry{ width, height });
    };

#if RO_PLATFORM_WINDOWS
    DEVMODEA displayMode{};
    displayMode.dmSize = sizeof(displayMode);
    MONITORINFOEXA monitor{};
    monitor.cbSize = sizeof(monitor);
    const auto handle = MonitorFromWindow(g_hMainWnd, MONITOR_DEFAULTTOPRIMARY);
    const auto* device = GetMonitorInfoA(handle, &monitor) ? monitor.szDevice : nullptr;
    for (DWORD modeIndex = 0; EnumDisplaySettingsA(device, modeIndex, &displayMode); ++modeIndex) {
        appendResolutionEntry(static_cast<int>(displayMode.dmPelsWidth), static_cast<int>(displayMode.dmPelsHeight));
    }

#else
    for (const auto& [width, height] : ro::desktop::ScreenModes(RoQtGetQWindow(g_hMainWnd))) appendResolutionEntry(width, height);
#endif
    // Keep smaller window sizes on fixed-mode laptop displays.
    {
        int maxWidth = m_graphicsSettings.width;
        int maxHeight = m_graphicsSettings.height;
#if RO_PLATFORM_WINDOWS
        const auto bounds = monitor.rcWork;
        maxWidth = (std::max)(maxWidth, int(bounds.right - bounds.left));
        maxHeight = (std::max)(maxHeight, int(bounds.bottom - bounds.top));
#endif

        RECT clientRect{};
        if (g_hMainWnd && GetClientRect(g_hMainWnd, &clientRect)) {
            maxWidth = (std::max)(maxWidth, static_cast<int>(clientRect.right - clientRect.left));
            maxHeight = (std::max)(maxHeight, static_cast<int>(clientRect.bottom - clientRect.top));
        }

#if RO_ENABLE_QT6_UI && !RO_PLATFORM_WINDOWS
        if (QWindow* mainWindow = g_hMainWnd ? RoQtGetQWindow(g_hMainWnd) : nullptr) {
            if (QScreen* screen = mainWindow->screen()) {
                const QRect availableGeometry = screen->availableGeometry();
                maxWidth = (std::max)(maxWidth, availableGeometry.width());
                maxHeight = (std::max)(maxHeight, availableGeometry.height());
            }
        }
#endif

        for (const std::pair<int, int>& resolution : kFallbackResolutionEntries) {
            if (resolution.first > maxWidth || resolution.second > maxHeight) {
                continue;
            }

            appendResolutionEntry(resolution.first, resolution.second);
        }
    }

    if (FindResolutionIndex(m_graphicsSettings.width, m_graphicsSettings.height) < 0) {
        m_resolutionEntries.push_back(ResolutionEntry{ m_graphicsSettings.width, m_graphicsSettings.height });
    }

    std::sort(m_resolutionEntries.begin(), m_resolutionEntries.end(), [](const ResolutionEntry& lhs, const ResolutionEntry& rhs) {
        if (lhs.width != rhs.width) {
            return lhs.width < rhs.width;
        }
        return lhs.height < rhs.height;
    });
}

int UIOptionWnd::FindResolutionIndex(int width, int height) const
{
    for (size_t index = 0; index < m_resolutionEntries.size(); ++index) {
        if (m_resolutionEntries[index].width == width && m_resolutionEntries[index].height == height) {
            return static_cast<int>(index);
        }
    }
    return -1;
}

std::vector<UIOptionWnd::GraphicsRowId> UIOptionWnd::GetVisibleGraphicsRows() const
{
    std::vector<GraphicsRowId> rows;
    const RenderBackendType backend = m_selectedRenderBackend;
    if (IsQtUiRuntimeEnabled()) {
        const bool vulkan = backend == RenderBackendType::Vulkan;
        if (m_graphicsPage == 1) {
            if (DoesBackendSupportRenderScale(backend)) rows.push_back(GraphicsRow_RenderScale);
            if (!GetSupportedAntiAliasingModes().empty()) rows.push_back(GraphicsRow_AntiAliasing);
            if (vulkan) rows.push_back(GraphicsRow_Sharpening);
            if (DoesBackendSupportTextureUpscaling(backend)) {
                rows.push_back(GraphicsRow_TextureUpscale);
                rows.push_back(GraphicsRow_TextureUpscaleAlgorithm);
            }
            rows.push_back(GraphicsRow_SpriteFiltering);
            if (DoesBackendSupportTextureUpscaling(backend)) {
                rows.push_back(GraphicsRow_MapUpscale);
                rows.push_back(GraphicsRow_MapAlgorithm);
            }
            if (vulkan) {
                rows.push_back(GraphicsRow_Mipmaps);
                rows.push_back(GraphicsRow_Sharpness);
            }
            if (!GetSupportedAnisotropicLevels().empty()) rows.push_back(GraphicsRow_AnisotropicFiltering);
            return rows;
        }
        if (m_graphicsPage == 2) {
            if (vulkan) {
                rows.push_back(GraphicsRow_Ssao);
                rows.push_back(GraphicsRow_AoQuality);
                rows.push_back(GraphicsRow_AoStrength);
                rows.push_back(GraphicsRow_Bloom);
                rows.push_back(GraphicsRow_ConfusionWaves);
            }
            rows.push_back(GraphicsRow_Shadows);
            rows.push_back(GraphicsRow_Opacity);
            rows.push_back(GraphicsRow_FogStrength);
            rows.push_back(GraphicsRow_DamageNumberTheme);
            return rows;
        }
        if (m_graphicsPage == 3 && vulkan)
            return {GraphicsRow_Gamma, GraphicsRow_Contrast, GraphicsRow_Vibrancy};
    }
    if (DoesBackendSupportResolutionSelection(backend)) {
        rows.push_back(GraphicsRow_Resolution);
    }
    rows.push_back(GraphicsRow_Renderer);
    if (!GetSupportedWindowModes().empty()) {
        rows.push_back(GraphicsRow_WindowMode);
    }
    rows.push_back(GraphicsRow_VerticalSync);
    rows.push_back(GraphicsRow_FrameLimit);
    if (IsQtUiRuntimeEnabled()) {
        if (g_modeMgr.GetCurrentGameMode()) rows.push_back(GraphicsRow_GroundPromptSkin);
        return rows;
    }
    if (!GetSupportedAntiAliasingModes().empty()) {
        rows.push_back(GraphicsRow_AntiAliasing);
    }
    if (DoesBackendSupportTextureUpscaling(backend)) {
        rows.push_back(GraphicsRow_TextureUpscale);
        rows.push_back(GraphicsRow_TextureUpscaleAlgorithm);
    }
    if (!GetSupportedAnisotropicLevels().empty()) {
        rows.push_back(GraphicsRow_AnisotropicFiltering);
    }
    if (DoesBackendSupportRenderScale(backend)) {
        rows.push_back(GraphicsRow_RenderScale);
    }
    if (DoesBackendSupportSsao(backend)) {
        rows.push_back(GraphicsRow_Ssao);
        rows.push_back(GraphicsRow_ConfusionWaves);
    }
    rows.push_back(GraphicsRow_SpriteFiltering);
    if (g_modeMgr.GetCurrentGameMode()) rows.push_back(GraphicsRow_GroundPromptSkin);
    return rows;
}

std::vector<RenderBackendType> UIOptionWnd::GetSupportedRenderBackends() const
{
    std::vector<RenderBackendType> backends;
    for (RenderBackendType backend : kRendererEntries) {
        if (IsRenderBackendImplemented(backend) && IsRenderBackendSupported(backend)) {
            backends.push_back(backend);
        }
    }
    if (backends.empty()) {
        backends.push_back(RenderBackendType::Direct3D11);
    }
    return backends;
}

std::vector<WindowMode> UIOptionWnd::GetSupportedWindowModes() const
{
    std::vector<WindowMode> modes;
    const WindowMode orderedModes[] = {
        WindowMode::Windowed,
        WindowMode::BorderlessFullscreen,
        WindowMode::Fullscreen,
    };
    for (WindowMode mode : orderedModes) {
        if (DoesBackendSupportWindowMode(m_selectedRenderBackend, mode)) {
            modes.push_back(mode);
        }
    }
    return modes;
}

std::vector<int> UIOptionWnd::GetSupportedAnisotropicLevels() const
{
    if (!DoesBackendSupportAnisotropicFiltering(m_selectedRenderBackend)) {
        return {};
    }
    return { 1, 2, 4, 8, 16 };
}

std::vector<AntiAliasingMode> UIOptionWnd::GetSupportedAntiAliasingModes() const
{
    return GetSupportedAntiAliasingModesForBackend(m_selectedRenderBackend);
}

RenderBackendType UIOptionWnd::NormalizeSelectedBackend(RenderBackendType backend) const
{
    return NormalizeSelectableBackend(backend);
}

void UIOptionWnd::LoadSettings()
{
    m_groundPromptSkin = LoadSettingsIniString("Graphics", "SkinName", "");
    m_x = LoadSettingsIniInt(kOptionWndSection, kOptionWndXValue, m_x);
    m_y = LoadSettingsIniInt(kOptionWndSection, kOptionWndYValue, m_y);
    m_w = LoadSettingsIniInt(kOptionWndSection, kOptionWndWValue, m_w);
    m_h = LoadSettingsIniInt(kOptionWndSection, kOptionWndHValue, m_h);
    m_orgHeight = LoadSettingsIniInt(kOptionWndSection, kOptionWndOrgHValue, m_orgHeight);
    m_show = LoadSettingsIniInt(kOptionWndSection, kOptionWndShowValue, m_show);
    m_noCtrl = g_session.m_isNoCtrl != 0;
    m_fogEnabled = g_session.m_fogOn;
    m_collapsed = LoadSettingsIniInt(kOptionWndSection, kOptionWndCollapsedValue, m_collapsed);
    m_activeTab = LoadSettingsIniInt(kOptionWndSection, kOptionWndTabValue, m_activeTab);
    m_guiScalePercent = GetConfiguredUiScalePercent();
    m_appliedGuiScalePercent = m_guiScalePercent;
    m_buffScalePercent = GetConfiguredBuffScalePercent();

    RefreshSourceControls();
    // A login-to-world transition can recreate Options before the client
    // is restarted. Retain the saved choices and compare to active resources.
    m_appliedGraphicsSettings = GetCachedGraphicsSettings();
    m_graphicsSettings = LoadGraphicsSettings();
    m_selectedRenderBackend = NormalizeSelectedBackend(GetConfiguredRenderBackend());
    m_appliedRenderBackend = GetActiveRenderBackend();
    RefreshResolutionEntries();

    if (m_w < kDefaultWidth) {
        m_w = kDefaultWidth;
    }
    if (m_orgHeight < kDefaultHeight) {
        m_orgHeight = kDefaultHeight;
    }
    if (m_h <= 0) {
        m_h = m_collapsed ? kCollapsedHeight : m_orgHeight;
    } else if (!m_collapsed && m_h < kDefaultHeight) {
        m_h = kDefaultHeight;
    }
    if (m_x == 0 && m_y == 0) {
        if (g_hMainWnd) {
            RECT clientRect{};
            GetClientRect(g_hMainWnd, &clientRect);
            const int clientW = clientRect.right - clientRect.left;
            const int clientH = clientRect.bottom - clientRect.top;
            m_x = (kDefaultX * clientW) / 640;
            m_y = (kDefaultY * clientH) / 480;
        } else {
            m_x = kDefaultX;
            m_y = kDefaultY;
        }
    }

    m_noCtrl = (m_noCtrl != 0) ? 1 : 0;
    m_fogEnabled = (m_fogEnabled != 0) ? 1 : 0;
    m_guiScalePercent = ClampUiScalePercent(m_guiScalePercent);
    m_appliedGuiScalePercent = ClampUiScalePercent(m_appliedGuiScalePercent);
    m_guiScalePercent = m_appliedGuiScalePercent;
    SetRuntimeUiScalePercent(m_appliedGuiScalePercent);
    m_collapsed = (m_collapsed != 0) ? 1 : 0;
    if (m_activeTab < 0 || m_activeTab >= TabId_Count) {
        m_activeTab = TabId_Game;
    }
    if (m_collapsed) {
        m_h = kCollapsedHeight;
    }
}

void UIOptionWnd::SaveGraphicsPreferences() const
{
    GraphicsSettings settings = m_graphicsSettings;
    ClampGraphicsSettingsToBackend(m_selectedRenderBackend, &settings);
    SaveGraphicsSettings(settings);
    SetConfiguredRenderBackend(m_selectedRenderBackend);
}

void UIOptionWnd::RefreshSourceControls()
{
    const auto* audio = CAudio::GetInstance();
    m_bgmVolume = audio->GetBgmVolume();
    m_soundVolume = ClampSliderValue(static_cast<int>(std::lround(audio->GetVolume() * 127.0f)));
    m_bgmEnabled = !audio->IsBgmPaused();
    m_soundEnabled = g_isSoundOn != 0;
    m_noCtrl = g_session.m_isNoCtrl != 0;
    m_fogEnabled = g_session.m_fogOn;
}

void UIOptionWnd::SaveSettings() const
{
    SaveSettingsIniInt(kOptionWndSection, kOptionWndXValue, m_x);
    SaveSettingsIniInt(kOptionWndSection, kOptionWndYValue, m_y);
    SaveSettingsIniInt(kOptionWndSection, kOptionWndWValue, m_w);
    SaveSettingsIniInt(kOptionWndSection, kOptionWndHValue, m_h);
    SaveSettingsIniInt(kOptionWndSection, kOptionWndOrgHValue, m_orgHeight);
    SaveSettingsIniInt(kOptionWndSection, kOptionWndShowValue, m_show != 0 ? 1 : 0);
    SaveSettingsIniInt(kOptionWndSection, kOptionWndBgmVolumeValue, m_bgmVolume);
    SaveSettingsIniInt(kOptionWndSection, kOptionWndSoundVolumeValue, m_soundVolume);
    SaveSettingsIniInt(kOptionWndSection, kOptionWndBgmOnValue, m_bgmEnabled != 0 ? 1 : 0);
    SaveSettingsIniInt(kOptionWndSection, kOptionWndSoundOnValue, m_soundEnabled != 0 ? 1 : 0);
    SaveSettingsIniInt(kOptionWndSection, kOptionWndNoCtrlValue, m_noCtrl != 0 ? 1 : 0);
    SaveSettingsIniInt("Option", "m_isNoCtrl", g_session.m_isNoCtrl);
    SaveSettingsIniInt("Option", "m_isNoShift", g_session.m_isNoShift);
    g_session.SaveSourceSnapOptions();
    SaveSettingsIniInt(kOptionWndSection, kOptionWndFogOnValue, m_fogEnabled != 0 ? 1 : 0);
    SaveSettingsIniInt(kOptionWndSection, kOptionWndCollapsedValue, m_collapsed != 0 ? 1 : 0);
    SaveSettingsIniInt(kOptionWndSection, kOptionWndTabValue, m_activeTab);
    SaveConfiguredUiScalePercent(m_appliedGuiScalePercent);

    SaveGraphicsPreferences();
}

bool UIOptionWnd::HasPendingUiScaleApply() const
{
    return ClampUiScalePercent(m_guiScalePercent) != ClampUiScalePercent(m_appliedGuiScalePercent)
        || m_buffScalePercent != GetConfiguredBuffScalePercent();
}

void UIOptionWnd::ApplyPendingUiScale()
{
    const int nextPercent = ClampUiScalePercent(m_guiScalePercent);
    const int previousPercent = ClampUiScalePercent(m_appliedGuiScalePercent);
    if (!HasPendingUiScaleApply()) return;

    // Save even on a UI-only change to pin the original icon size across restarts.
    SaveConfiguredBuffScalePercent(m_buffScalePercent);
    if (nextPercent != previousPercent) {
        m_appliedGuiScalePercent = nextPercent;
        g_windowMgr.RepositionManagedWindowsForUiScale(previousPercent, nextPercent);
        SetRuntimeUiScalePercent(nextPercent);
    }
    LayoutControls();
    Invalidate();
    SaveSettings();
}

void UIOptionWnd::DiscardPendingUiScale()
{
    const int appliedPercent = ClampUiScalePercent(m_appliedGuiScalePercent);
    if (HasPendingUiScaleApply()) {
        m_buffScalePercent = GetConfiguredBuffScalePercent();
        m_guiScalePercent = appliedPercent;
        Invalidate();
    }
}

void UIOptionWnd::ApplyAudioSettings() const
{
    CAudio* audio = CAudio::GetInstance();
    if (!audio) {
        return;
    }

    g_isSoundOn = m_soundEnabled ? 1 : 0;
    audio->SetVolume(static_cast<float>(m_soundVolume) / 127.0f);
    audio->SetBgmVolume(m_bgmVolume);
    audio->SetBgmPaused(m_bgmEnabled == 0);
}

void UIOptionWnd::ApplyFogSetting() const
{
    g_session.m_fogOn = m_fogEnabled != 0;
    if (CGameMode* gameMode = g_modeMgr.GetCurrentGameMode()) {
        gameMode->MakeFog(g_session.m_fogOn ? 1 : 0);
    }
}

void UIOptionWnd::LayoutControls()
{
    const bool showAudio = !m_collapsed && m_activeTab == TabId_Audio;
    const bool showGame = !m_collapsed && m_activeTab == TabId_Game;
    const bool showGraphics = !m_collapsed && m_activeTab == TabId_Graphics;

    if (m_skinCombo) {
        if (showGraphics) m_skinCombo->RefreshPlacement();
        else g_windowMgr.DeleteWindow(m_skinCombo);
    }

    if (m_bgmOnCheckBox) {
        const RECT toggleRect = GetAudioToggleRect(0);
        m_bgmOnCheckBox->Move(toggleRect.left, toggleRect.top);
        m_bgmOnCheckBox->SetShow(showAudio ? 1 : 0);
        m_bgmOnCheckBox->SetCheck(m_bgmEnabled == 0);
    }
    if (m_soundOnCheckBox) {
        const RECT toggleRect = GetAudioToggleRect(1);
        m_soundOnCheckBox->Move(toggleRect.left, toggleRect.top);
        m_soundOnCheckBox->SetShow(showAudio ? 1 : 0);
        m_soundOnCheckBox->SetCheck(m_soundEnabled == 0);
    }
    if (m_noCtrlCheckBox) {
        const RECT toggleRect = GetGameToggleRect(0);
        m_noCtrlCheckBox->Move(toggleRect.left, toggleRect.top);
        m_noCtrlCheckBox->SetShow(showGame ? 1 : 0);
        m_noCtrlCheckBox->SetCheck(m_noCtrl);
    }
    if (m_attackSnapCheckBox) {
        const RECT toggleRect = GetGameToggleRect(1);
        m_attackSnapCheckBox->Move(toggleRect.left, toggleRect.top);
        m_attackSnapCheckBox->SetShow(showGame ? 1 : 0);
        m_attackSnapCheckBox->SetCheck(g_session.m_monsterSnapOnAttack);
    }
    if (m_skillSnapCheckBox) {
        const RECT toggleRect = GetGameToggleRect(2);
        m_skillSnapCheckBox->Move(toggleRect.left, toggleRect.top);
        m_skillSnapCheckBox->SetShow(showGame ? 1 : 0);
        m_skillSnapCheckBox->SetCheck(g_session.m_monsterSnapOnSkill);
    }
    if (m_itemSnapCheckBox) {
        const RECT toggleRect = GetGameToggleRect(3);
        m_itemSnapCheckBox->Move(toggleRect.left, toggleRect.top);
        m_itemSnapCheckBox->SetShow(showGame ? 1 : 0);
        m_itemSnapCheckBox->SetCheck(g_session.m_isItemSnap);
    }
    if (m_noShiftCheckBox) {
        const RECT toggleRect = GetGameToggleRect(kNoShiftRow);
        m_noShiftCheckBox->Move(toggleRect.left, toggleRect.top);
        m_noShiftCheckBox->SetShow(showGame ? 1 : 0);
        m_noShiftCheckBox->SetCheck(g_session.m_isNoShift);
    }
    if (m_fogCheckBox) {
        const RECT toggleRect = GetFogToggleRect();
        m_fogCheckBox->Move(toggleRect.left, toggleRect.top);
        m_fogCheckBox->SetShow(showGraphics && (!IsQtUiRuntimeEnabled() || m_graphicsPage == 2) ? 1 : 0);
        m_fogCheckBox->SetCheck(m_fogEnabled);
    }
}

void UIOptionWnd::SetCollapsed(bool collapsed)
{
    const int previousHeight = m_h;
    if (collapsed && m_skinCombo) g_windowMgr.DeleteWindow(m_skinCombo);
    m_captureShortcutBinding = -1;
    m_collapsed = collapsed ? 1 : 0;
    m_h = m_collapsed ? kCollapsedHeight : m_orgHeight;
    g_windowMgr.MoveSnapNeighborsAfterHeightChange(this, previousHeight);
    LayoutControls();
    Invalidate();
    SaveSettings();
}

void UIOptionWnd::Move(int x, int y)
{
    const int previousX = m_x;
    const int previousY = m_y;
    UIWindow::Move(x, y);
    if (m_x != previousX || m_y != previousY) {
        LayoutControls();
    }
}

void UIOptionWnd::ResetToDefaultPlacement()
{
    if (g_hMainWnd) {
        RECT clientRect{};
        GetClientRect(g_hMainWnd, &clientRect);
        const int clientW = clientRect.right - clientRect.left;
        const int clientH = clientRect.bottom - clientRect.top;
        Move((kDefaultX * clientW) / 640, (kDefaultY * clientH) / 480);
    } else {
        Move(kDefaultX, kDefaultY);
    }

    Resize(kDefaultWidth, m_collapsed ? kCollapsedHeight : kDefaultHeight);
    m_orgHeight = kDefaultHeight;
    LayoutControls();
    Invalidate();
    SaveSettings();
}

int UIOptionWnd::SliderValueFromMouseX(int mouseX) const
{
    RECT sliderRect{};
    int minValue = kSliderMin;
    int maxValue = kSliderMax;
    switch (m_dragMode) {
    case DragMode_SoundSlider:
        sliderRect = GetSoundSliderRect();
        break;
    case DragMode_GuiScaleSlider:
    case DragMode_BuffScaleSlider:
        sliderRect = m_dragMode == DragMode_BuffScaleSlider ? GetBuffScaleSliderRect() : GetGuiScaleSliderRect();
        minValue = kUiScaleMinPercent;
        maxValue = kUiScaleMaxPercent;
        break;
    case DragMode_BgmSlider:
    default:
        sliderRect = GetBgmSliderRect();
        break;
    }

    const int trackStart = sliderRect.left + 4;
    const int sliderWidth = static_cast<int>(sliderRect.right - sliderRect.left);
    const int trackWidth = (std::max)(1, sliderWidth - 8);
    const int relative = (std::max)(0, (std::min)(trackWidth, mouseX - trackStart));
    const int valueRange = (std::max)(1, maxValue - minValue);
    const int nextValue = minValue + ((relative * valueRange + trackWidth / 2) / trackWidth);
    return (std::max)(minValue, (std::min)(maxValue, nextValue));
}

RECT UIOptionWnd::GetTitleBarRect() const
{
    RECT rc = { m_x, m_y, m_x + m_w, m_y + (IsQtUiRuntimeEnabled() && !m_collapsed ? 33 : kTitleBarHeight) };
    return rc;
}

RECT UIOptionWnd::GetBodyRect() const
{
    RECT rc = { m_x, GetTitleBarRect().bottom, m_x + m_w, m_y + m_h };
    return rc;
}

RECT UIOptionWnd::GetBaseButtonRect() const
{
    RECT rc = { m_x + 3, m_y + 3, m_x + 14, m_y + 14 };
    return rc;
}

RECT UIOptionWnd::GetMiniButtonRect() const
{
    if (IsQtUiRuntimeEnabled() && !m_collapsed) return {m_x + m_w - 48, m_y + 6, m_x + m_w - 29, m_y + 26};
    RECT rc = { m_x + m_w - 28, m_y + 3, m_x + m_w - 17, m_y + 14 };
    return rc;
}

RECT UIOptionWnd::GetCloseButtonRect() const
{
    if (IsQtUiRuntimeEnabled() && !m_collapsed) return {m_x + m_w - 25, m_y + 6, m_x + m_w - 6, m_y + 26};
    RECT rc = { m_x + m_w - 14, m_y + 3, m_x + m_w - 3, m_y + 14 };
    return rc;
}

RECT UIOptionWnd::GetTabRect(int tabIndex) const
{
    RECT bodyRect = GetBodyRect();
    const int margin = 10;
    const int tabWidth = (bodyRect.right - bodyRect.left - margin * 2) / TabId_Count;
    RECT rc = {
        bodyRect.left + margin + tabIndex * tabWidth,
        bodyRect.top + 6,
        bodyRect.left + margin + (tabIndex + 1) * tabWidth - 2,
        bodyRect.top + 6 + kTabHeight + 5,
    };
    return rc;
}

RECT UIOptionWnd::GetShortcutBindingRect(int slotIndex) const
{
    const RECT contentRect = GetContentRect();
    const int column = slotIndex % 9;
    const int cellWidth = (contentRect.right - contentRect.left - 32) / 3;
    const int left = contentRect.left + 12 + (column % 3) * (cellWidth + 4);
    const int top = contentRect.top + 90 + (column / 3) * 56;
    return RECT{ left, top, left + cellWidth, top + 48 };
}

RECT UIOptionWnd::GetKeybindingBarRect(int barIndex) const
{
    const RECT contentRect = GetContentRect();
    const int width = (contentRect.right - contentRect.left - 24) / 3;
    const int left = contentRect.left + 12 + barIndex * width;
    return RECT{ left, contentRect.top + 45, left + width, contentRect.top + 77 };
}

RECT UIOptionWnd::GetContentRect() const
{
    RECT bodyRect = GetBodyRect();
    RECT rc = {
        bodyRect.left + 10,
        bodyRect.top + 6 + kTabHeight + 4,
        bodyRect.right - 10,
        bodyRect.bottom - 12,
    };
    return rc;
}

RECT UIOptionWnd::GetRowRect(int rowIndex) const
{
    RECT contentRect = GetContentRect();
    if (IsQtUiRuntimeEnabled()) {
        const int pitch = m_graphicsPage == 1 ? 21 : (m_graphicsPage == 2 ? 23 : 25);
        const int top = contentRect.top + 37 + rowIndex * pitch;
        return {contentRect.left + 6, top, contentRect.right - 6, top + pitch - 1};
    }
    RECT rc = {
        contentRect.left + 4,
        contentRect.top + 6 + rowIndex * kGraphicsRowHeight,
        contentRect.right - 4,
        contentRect.top + 6 + (rowIndex + 1) * kGraphicsRowHeight - 4,
    };
    return rc;
}

RECT UIOptionWnd::GetRowPrevButtonRect(int rowIndex) const
{
    RECT rowRect = GetRowRect(rowIndex);
    if (IsQtUiRuntimeEnabled()) return {rowRect.right - 44, rowRect.top, rowRect.right - 24, rowRect.bottom};
    RECT rc = { rowRect.right - 52, rowRect.top + 3, rowRect.right - 34, rowRect.bottom - 3 };
    return rc;
}

RECT UIOptionWnd::GetRowNextButtonRect(int rowIndex) const
{
    RECT rowRect = GetRowRect(rowIndex);
    if (IsQtUiRuntimeEnabled()) return {rowRect.right - 21, rowRect.top, rowRect.right - 1, rowRect.bottom};
    RECT rc = { rowRect.right - 28, rowRect.top + 3, rowRect.right - 10, rowRect.bottom - 3 };
    return rc;
}

RECT UIOptionWnd::GetRestartButtonRect() const
{
    RECT contentRect = GetContentRect();
    RECT rc = {
        contentRect.right - 92,
        contentRect.bottom - 22,
        contentRect.right - 8,
        contentRect.bottom - 4,
    };
    return rc;
}

RECT UIOptionWnd::GetApplyButtonRect() const
{
    RECT contentRect = GetContentRect();
    if (IsQtUiRuntimeEnabled()) return {contentRect.right - 96, contentRect.top + 276, contentRect.right - 18, contentRect.top + 302};
    RECT rc = {
        contentRect.right - 92,
        contentRect.bottom - 22,
        contentRect.right - 8,
        contentRect.bottom - 4,
    };
    return rc;
}

RECT UIOptionWnd::GetBgmSliderRect() const
{
    RECT contentRect = GetContentRect();
    if (IsQtUiRuntimeEnabled()) return {contentRect.left + 20, contentRect.top + 78, contentRect.right - 62, contentRect.top + 96};
    RECT rc = { contentRect.left + 54, contentRect.top + 22, contentRect.right - 72, contentRect.top + 36 };
    return rc;
}

RECT UIOptionWnd::GetSoundSliderRect() const
{
    RECT contentRect = GetContentRect();
    if (IsQtUiRuntimeEnabled()) return {contentRect.left + 20, contentRect.top + 204, contentRect.right - 62, contentRect.top + 222};
    RECT rc = { contentRect.left + 54, contentRect.top + 58, contentRect.right - 72, contentRect.top + 72 };
    return rc;
}

RECT UIOptionWnd::GetGuiScaleSliderRect() const
{
    RECT contentRect = GetContentRect();
    if (IsQtUiRuntimeEnabled()) return {contentRect.left + 102, contentRect.top + 220, contentRect.right - 62, contentRect.top + 238};
    return {contentRect.left + 88, contentRect.top + 120, contentRect.right - 52, contentRect.top + 134};
}

RECT UIOptionWnd::GetBuffScaleSliderRect() const
{
    RECT rect = GetGuiScaleSliderRect();
    const int offset = IsQtUiRuntimeEnabled() ? 30 : 26;
    rect.top += offset;
    rect.bottom += offset;
    return rect;
}

RECT UIOptionWnd::GetAudioToggleRect(int toggleIndex) const
{
    const RECT sliderRect = toggleIndex == 0 ? GetBgmSliderRect() : GetSoundSliderRect();
    if (IsQtUiRuntimeEnabled()) return {sliderRect.right - 10, sliderRect.top - 24, sliderRect.right + 6, sliderRect.top - 8};
    RECT rc = { sliderRect.right + 10, sliderRect.top - 2, sliderRect.right + 10 + kToggleSize, sliderRect.top - 2 + kToggleSize };
    return rc;
}

RECT UIOptionWnd::GetGameToggleRect(int toggleIndex) const
{
    const RECT contentRect = GetContentRect();
    const int top = contentRect.top + (IsQtUiRuntimeEnabled() ? 44 + toggleIndex * 26 : 12 + toggleIndex * 21);
    RECT rc = { contentRect.left + 16, top, contentRect.left + 16 + kToggleSize, top + kToggleSize };
    return rc;
}

RECT UIOptionWnd::GetFogToggleRect() const
{
    const RECT slot = GetRowRect(static_cast<int>(GetVisibleGraphicsRows().size()));
    const int top = slot.top + (IsQtUiRuntimeEnabled() ? 2 : 4);
    RECT rc = { slot.left + 12, top, slot.left + 12 + kToggleSize, top + kToggleSize };
    return rc;
}

RECT UIOptionWnd::GetSliderKnobRect(const RECT& sliderRect, int value, int minValue, int maxValue) const
{
    const int trackStart = sliderRect.left + 4;
    const int sliderWidth = static_cast<int>(sliderRect.right - sliderRect.left);
    const int trackWidth = (std::max)(1, sliderWidth - 8);
    const int clampedValue = (std::max)(minValue, (std::min)(maxValue, value));
    const int valueRange = (std::max)(1, maxValue - minValue);
    const int knobCenter = trackStart + (trackWidth * (clampedValue - minValue)) / valueRange;
    RECT rc = { knobCenter - 4, sliderRect.top - 2, knobCenter + 4, sliderRect.bottom + 2 };
    return rc;
}

void UIOptionWnd::DrawSlider(HDC hdc,
    const RECT& sliderRect,
    int value,
    int minValue,
    int maxValue,
    const char* label,
    const char* valueText) const
{
    RECT track = sliderRect;
    track.top += 4;
    track.bottom -= 4;
    FillRectColor(hdc, track, kSliderTrackFillColor);
    DrawRectFrame(hdc, track, kSliderTrackBorderColor);

    RECT knob = GetSliderKnobRect(sliderRect, value, minValue, maxValue);
    FillRoundedRectColor(hdc, knob, kSliderKnobFillColor, 6);
    DrawRectFrame(hdc, knob, kSliderKnobBorderColor);

    SetBkMode(hdc, TRANSPARENT);
    SetTextColor(hdc, RGB(0, 0, 0));
#if RO_ENABLE_QT6_UI
    DrawUiOptionText(hdc, m_activeTab == TabId_Game ? GetContentRect().left + 12 : sliderRect.left - 44, sliderRect.top - 1, label, RGB(0, 0, 0));
#else
    TextOutA(hdc, m_activeTab == TabId_Game ? GetContentRect().left + 12 : sliderRect.left - 44, sliderRect.top - 1, label, static_cast<int>(std::strlen(label)));
#endif

    if (valueText && *valueText) {
#if RO_ENABLE_QT6_UI
        DrawUiOptionText(hdc, sliderRect.right + 8, sliderRect.top - 1, valueText, RGB(0, 0, 0));
#else
        TextOutA(hdc, sliderRect.right + 8, sliderRect.top - 1, valueText, static_cast<int>(std::strlen(valueText)));
#endif
    }
}

void UIOptionWnd::DrawHeaderButton(HDC hdc, const RECT& rect, const char* text) const
{
    FillRoundedRectColor(hdc, rect, kHeaderButtonFillColor, 6);
    DrawRectFrame(hdc, rect, kHeaderButtonBorderColor);
    SetBkMode(hdc, TRANSPARENT);
    SetTextColor(hdc, kHeaderButtonTextColor);
#if RO_ENABLE_QT6_UI
    DrawUiOptionText(hdc, rect.left + 3, rect.top - 1, text, kHeaderButtonTextColor);
#else
    TextOutA(hdc, rect.left + 3, rect.top - 1, text, static_cast<int>(std::strlen(text)));
#endif
}

void UIOptionWnd::DrawTabButton(HDC hdc, const RECT& rect, const char* text, bool active) const
{
    FillRoundedRectColor(hdc, rect, active ? kActiveTabFillColor : kInactiveTabFillColor, 8);
    DrawRectFrame(hdc, rect, active ? kActiveTabBorderColor : kInactiveTabBorderColor);
    SetBkMode(hdc, TRANSPARENT);
    SetTextColor(hdc, RGB(0, 0, 0));
#if RO_ENABLE_QT6_UI
    DrawUiOptionText(hdc, rect.left + 10, rect.top + 3, text, RGB(0, 0, 0));
#else
    TextOutA(hdc, rect.left + 10, rect.top + 3, text, static_cast<int>(std::strlen(text)));
#endif
}

void UIOptionWnd::DrawSettingRow(HDC hdc, int rowIndex, const char* label, const std::string& value, bool opensMenu) const
{
    const RECT rowRect = GetRowRect(rowIndex);
    FillRoundedRectColor(hdc, rowRect, kSettingRowFillColor, 8);
    DrawRectFrame(hdc, rowRect, kSettingRowBorderColor);
    SetBkMode(hdc, TRANSPARENT);
    SetTextColor(hdc, RGB(0, 0, 0));
#if RO_ENABLE_QT6_UI
    DrawUiOptionText(hdc, rowRect.left + 8, rowRect.top + 4, label, RGB(0, 0, 0));
    const int valueX = rowRect.right - 60 - MeasureUiOptionTextWidth(hdc, value.c_str());
    DrawUiOptionText(hdc, valueX, rowRect.top + 4, value.c_str(), RGB(0, 0, 0));
#else
    TextOutA(hdc, rowRect.left + 8, rowRect.top + 4, label, static_cast<int>(std::strlen(label)));

    SIZE valueSize{};
    GetTextExtentPoint32A(hdc, value.c_str(), static_cast<int>(value.size()), &valueSize);
    const int valueX = rowRect.right - 60 - valueSize.cx;
    TextOutA(hdc, valueX, rowRect.top + 4, value.c_str(), static_cast<int>(value.size()));
#endif

    if (!opensMenu) DrawHeaderButton(hdc, GetRowPrevButtonRect(rowIndex), "<");
    DrawHeaderButton(hdc, GetRowNextButtonRect(rowIndex), opensMenu ? "v" : ">");
}

bool UIOptionWnd::HasPendingGraphicsRestart() const
{
    return m_selectedRenderBackend != m_appliedRenderBackend
        || GraphicsSettingsRequireRestart(m_appliedGraphicsSettings, m_graphicsSettings);
}

void UIOptionWnd::PromptForGraphicsRestart()
{
    // Persist pending graphics changes before prompting/relaunching so the
    // restarted client actually boots with the selected resolution/backend.
    SaveSettings();

#if RO_PLATFORM_WINDOWS && !RO_ENABLE_QT6_UI
    const int restartNow = MessageBoxA(
        g_hMainWnd,
        "Graphics changes require a client restart. If you are currently in-game, the client will disconnect from the map server before it relaunches. Restart now?",
        "Restart Required",
        MB_ICONQUESTION | MB_YESNO);
#else
    const int restartNow = ro::desktop::Confirm("Restart required",
        "Graphics changes require a restart. Restarting disconnects you from the game. Restart now?") ? IDYES : 0;
#endif
    if (restartNow == IDYES) {
        if (!RelaunchCurrentApplication()) {
#if RO_PLATFORM_WINDOWS && !RO_ENABLE_QT6_UI
            MessageBoxA(
                g_hMainWnd,
                "Failed to relaunch the client. The graphics settings were saved and will apply the next time you start the game.",
                "Restart Failed",
                MB_ICONERROR | MB_OK);
#else
            ro::desktop::Error("Failed to relaunch the client. The graphics settings were saved and will apply the next time you start the game.");
#endif
        }
    }
}

RECT UIOptionWnd::GetSkinFieldRect(int rowIndex) const
{
    const RECT row = GetRowRect(rowIndex);
    return {row.left + 120, row.top, row.right - 1, row.bottom};
}

void UIOptionWnd::OpenSkinCombo(int rowIndex)
{
    g_windowMgr.CloseSourceCombo();
    auto choices = FindGroundPromptSkins();
    const auto current = std::find_if(choices.begin(), choices.end(), [this](const auto& name) {
        return _stricmp(name.c_str(), m_groundPromptSkin.c_str()) == 0;
    });
    const int index = current == choices.end() ? 0 : static_cast<int>(current - choices.begin());
    choices.front() = "Basic Skin";
    const auto select = [this](int row, const std::string& label) {
        const std::string next = row == 0 ? std::string{} : label;
        if (_stricmp(next.c_str(), m_groundPromptSkin.c_str()) != 0
            && SaveSettingsIniString("Graphics", "SkinName", next)) {
            m_groundPromptSkin = next;
            g_windowMgr.RefreshInterfaceSkins();
            Invalidate();
        }
    };
    const RECT field = GetSkinFieldRect(rowIndex);
    m_skinCombo = new UISourceCombo(*this, m_skinCombo, field.right - field.left, std::move(choices), index, select);
    m_skinCombo->AnchorTo([this, rowIndex] { return GetSkinFieldRect(rowIndex); });
    g_windowMgr.m_children.push_back(m_skinCombo);
    Invalidate();
}

void UIOptionWnd::CycleGraphicsSetting(GraphicsRowId rowId, int direction)
{
    if (direction == 0) {
        return;
    }

    if (rowId >= GraphicsRow_MapUpscale) {
        const auto& control = graphicsControls[rowId - GraphicsRow_MapUpscale];
        auto& value = m_graphicsSettings.*control.field;
        value += direction * control.step;
        if (value < control.minimum) value = control.maximum;
        if (value > control.maximum) value = control.minimum;
        SaveGraphicsPreferences();
        if (rowId == GraphicsRow_FogStrength) ApplyFogSetting();
        Invalidate();
        return;
    }
    if (rowId == GraphicsRow_Resolution) {
        if (m_resolutionEntries.empty()) {
            RefreshResolutionEntries();
        }
        if (!m_resolutionEntries.empty()) {
            int index = FindResolutionIndex(m_graphicsSettings.width, m_graphicsSettings.height);
            if (index < 0) {
                index = 0;
            }
            index += direction > 0 ? 1 : -1;
            if (index < 0) {
                index = static_cast<int>(m_resolutionEntries.size()) - 1;
            } else if (index >= static_cast<int>(m_resolutionEntries.size())) {
                index = 0;
            }
            m_graphicsSettings.width = m_resolutionEntries[static_cast<size_t>(index)].width;
            m_graphicsSettings.height = m_resolutionEntries[static_cast<size_t>(index)].height;
        }
    } else if (rowId == GraphicsRow_Renderer) {
        const std::vector<RenderBackendType> backends = GetSupportedRenderBackends();
        for (size_t index = 0; index < backends.size(); ++index) {
            if (backends[index] == m_selectedRenderBackend) {
                int nextIndex = static_cast<int>(index) + (direction > 0 ? 1 : -1);
                if (nextIndex < 0) {
                    nextIndex = static_cast<int>(backends.size()) - 1;
                } else if (nextIndex >= static_cast<int>(backends.size())) {
                    nextIndex = 0;
                }
                m_selectedRenderBackend = backends[static_cast<size_t>(nextIndex)];
                ClampGraphicsSettingsToBackend(m_selectedRenderBackend, &m_graphicsSettings);
                break;
            }
        }
    } else if (rowId == GraphicsRow_WindowMode) {
        const std::vector<WindowMode> modes = GetSupportedWindowModes();
        for (size_t index = 0; index < modes.size(); ++index) {
            if (modes[index] == m_graphicsSettings.windowMode) {
                int nextIndex = static_cast<int>(index) + (direction > 0 ? 1 : -1);
                if (nextIndex < 0) {
                    nextIndex = static_cast<int>(modes.size()) - 1;
                } else if (nextIndex >= static_cast<int>(modes.size())) {
                    nextIndex = 0;
                }
                m_graphicsSettings.windowMode = modes[static_cast<size_t>(nextIndex)];
                break;
            }
        }
    } else if (rowId == GraphicsRow_AntiAliasing) {
        const std::vector<AntiAliasingMode> modes = GetSupportedAntiAliasingModes();
        for (size_t index = 0; index < modes.size(); ++index) {
            if (modes[index] == m_graphicsSettings.antiAliasing) {
                int nextIndex = static_cast<int>(index) + (direction > 0 ? 1 : -1);
                if (nextIndex < 0) {
                    nextIndex = static_cast<int>(modes.size()) - 1;
                } else if (nextIndex >= static_cast<int>(modes.size())) {
                    nextIndex = 0;
                }
                m_graphicsSettings.antiAliasing = modes[static_cast<size_t>(nextIndex)];
                break;
            }
        }
    } else if (rowId == GraphicsRow_TextureUpscale) {
        int nextValue = m_graphicsSettings.textureUpscaleFactor + (direction > 0 ? 1 : -1);
        if (nextValue < 1) {
            nextValue = 4;
        } else if (nextValue > 4) {
            nextValue = 1;
        }
        m_graphicsSettings.textureUpscaleFactor = nextValue;
    } else if (rowId == GraphicsRow_TextureUpscaleAlgorithm) {
        const std::vector<TextureUpscaleAlgorithm> algorithms = {
            TextureUpscaleAlgorithm::Automatic,
            TextureUpscaleAlgorithm::Xbrz,
        };
        m_graphicsSettings.textureUpscaleAlgorithm = CycleListedValue(algorithms, m_graphicsSettings.textureUpscaleAlgorithm, direction);
    } else if (rowId == GraphicsRow_AnisotropicFiltering) {
        const std::vector<int> levels = GetSupportedAnisotropicLevels();
        for (size_t index = 0; index < levels.size(); ++index) {
            if (levels[index] == m_graphicsSettings.anisotropicLevel) {
                int nextIndex = static_cast<int>(index) + (direction > 0 ? 1 : -1);
                if (nextIndex < 0) {
                    nextIndex = static_cast<int>(levels.size()) - 1;
                } else if (nextIndex >= static_cast<int>(levels.size())) {
                    nextIndex = 0;
                }
                m_graphicsSettings.anisotropicLevel = levels[static_cast<size_t>(nextIndex)];
                break;
            }
        }
    } else if (rowId == GraphicsRow_VerticalSync) {
        m_graphicsSettings.verticalSync = !m_graphicsSettings.verticalSync;
    } else if (rowId == GraphicsRow_Ssao) {
        m_graphicsSettings.ssaoEnabled = !m_graphicsSettings.ssaoEnabled;
    } else if (rowId == GraphicsRow_ConfusionWaves) {
        m_graphicsSettings.confusionWaves = !m_graphicsSettings.confusionWaves;
    } else if (rowId == GraphicsRow_FrameLimit) {
        const std::vector<int> limits = { 0, 60, 120 };
        m_graphicsSettings.frameLimit = CycleListedValue(limits, m_graphicsSettings.frameLimit, direction);
    } else if (rowId == GraphicsRow_RenderScale) {
        const std::vector<int> scales = { 75, 100, 125, 150 };
        m_graphicsSettings.renderScalePercent = CycleListedValue(scales, m_graphicsSettings.renderScalePercent, direction);
    } else if (rowId == GraphicsRow_SpriteFiltering) {
        const std::vector<SpriteFilterMode> filters = { SpriteFilterMode::Smooth, SpriteFilterMode::Sharp };
        m_graphicsSettings.spriteFilter = CycleListedValue(filters, m_graphicsSettings.spriteFilter, direction);
    }

    Invalidate();
    SaveSettings();
}

std::string UIOptionWnd::GetGraphicsRowValue(GraphicsRowId rowId) const
{
    if (rowId >= GraphicsRow_MapUpscale) {
        const int value = m_graphicsSettings.*graphicsControls[rowId - GraphicsRow_MapUpscale].field;
        static constexpr const char* strengths[] = {"Off", "Low", "Medium", "High"};
        static constexpr const char* levels[] = {"Low", "Classic", "High", "Ultra"};
        static constexpr const char* shadows[] = {"Classic", "Soft", "Enhanced"};
        static constexpr const char* sharpness[] = {"Soft", "Neutral", "Sharp"};
        switch (rowId) {
        case GraphicsRow_MapUpscale: return value ? FormatMultiplierText(value) : "Match sprites";
        case GraphicsRow_MapAlgorithm: return value == 0 ? "Match sprites" : value == 1 ? "Automatic" : "xBRZ";
        case GraphicsRow_Mipmaps: return value ? "On" : "Off";
        case GraphicsRow_Sharpness: return sharpness[value];
        case GraphicsRow_Sharpening:
        case GraphicsRow_Bloom: return strengths[value];
        case GraphicsRow_AoQuality: return levels[value];
        case GraphicsRow_Shadows: return shadows[value];
        case GraphicsRow_DamageNumberTheme: return value ? "Modern" : "Legacy";
        default: return std::to_string(value) + "%";
        }
    }
    switch (rowId) {
    case GraphicsRow_Resolution:
        return FormatResolutionText(m_graphicsSettings.width, m_graphicsSettings.height);
    case GraphicsRow_Renderer:
        return std::string(GetRenderBackendName(m_selectedRenderBackend));
    case GraphicsRow_WindowMode:
        return std::string(GetWindowModeName(m_graphicsSettings.windowMode));
    case GraphicsRow_AntiAliasing:
        return std::string(GetAntiAliasingName(m_graphicsSettings.antiAliasing));
    case GraphicsRow_TextureUpscale:
        return FormatMultiplierText(m_graphicsSettings.textureUpscaleFactor);
    case GraphicsRow_TextureUpscaleAlgorithm:
        return m_graphicsSettings.textureUpscaleAlgorithm == TextureUpscaleAlgorithm::Xbrz ? "xBRZ" : "Automatic";
    case GraphicsRow_AnisotropicFiltering:
        return FormatAnisotropicText(m_graphicsSettings.anisotropicLevel);
    case GraphicsRow_VerticalSync:
        return std::string(GetVerticalSyncName(m_graphicsSettings.verticalSync));
    case GraphicsRow_FrameLimit:
        return FormatFrameLimitText(m_graphicsSettings.frameLimit);
    case GraphicsRow_RenderScale:
        return FormatPercentText(m_graphicsSettings.renderScalePercent);
    case GraphicsRow_SpriteFiltering:
        return std::string(GetSpriteFilterName(m_graphicsSettings.spriteFilter));
    case GraphicsRow_Ssao:
        return m_graphicsSettings.ssaoEnabled ? "On" : "Off";
    case GraphicsRow_ConfusionWaves:
        return m_graphicsSettings.confusionWaves ? "On" : "Off";
    case GraphicsRow_GroundPromptSkin:
        return m_groundPromptSkin.empty() || m_groundPromptSkin == "<Basic Skin>" ? "Basic Skin" : m_groundPromptSkin;
    default:
        return std::string();
    }
}

void UIOptionWnd::OnCreate(int cx, int cy)
{
    if (m_controlsCreated) {
        return;
    }
    m_controlsCreated = true;

    if (m_x == 0 && m_y == 0) {
        Move((kDefaultX * cx) / 640, (kDefaultY * cy) / 480);
    }

    auto makeCheckBox = [this](int id, int checked) {
        auto* checkBox = new UICheckBox();
        checkBox->SetBitmap(
            ResolveUiAssetPath({ "chk_saveon.bmp", "checkon.bmp", "chk_on.bmp" }).c_str(),
            ResolveUiAssetPath({ "chk_saveoff.bmp", "checkoff.bmp", "chk_off.bmp" }).c_str());
        checkBox->Create(checkBox->m_w > 0 ? checkBox->m_w : kToggleSize, checkBox->m_h > 0 ? checkBox->m_h : kToggleSize);
        checkBox->m_id = id;
        checkBox->SetCheck(checked);
        AddChild(checkBox);
        return checkBox;
    };

    if (!IsQtUiRuntimeEnabled()) {
        m_bgmOnCheckBox = makeCheckBox(kCheckIdBgm, m_bgmEnabled == 0);
        m_soundOnCheckBox = makeCheckBox(kCheckIdSound, m_soundEnabled == 0);
        m_noCtrlCheckBox = makeCheckBox(kCheckIdNoCtrl, m_noCtrl);
        m_attackSnapCheckBox = makeCheckBox(kCheckIdAttack, g_session.m_monsterSnapOnAttack);
        m_skillSnapCheckBox = makeCheckBox(kCheckIdSkill, g_session.m_monsterSnapOnSkill);
        m_itemSnapCheckBox = makeCheckBox(kCheckIdItem, g_session.m_isItemSnap);
        m_noShiftCheckBox = makeCheckBox(kCheckIdNoShift, g_session.m_isNoShift);
        m_fogCheckBox = makeCheckBox(kCheckIdFog, m_fogEnabled);
    }

    LayoutControls();
    ApplyAudioSettings();
}

void UIOptionWnd::OnDraw()
{
    if (!g_hMainWnd || m_show == 0) {
        return;
    }

    EnsureResources();

    HDC hdc = AcquireDrawTarget();
    if (!hdc) {
        return;
    }

    RECT clientRect{};
    GetClientRect(g_hMainWnd, &clientRect);
    const int clientW = clientRect.right - clientRect.left;
    const int clientH = clientRect.bottom - clientRect.top;
    if (!m_controlsCreated && clientW > 0 && clientH > 0) {
        OnCreate(clientW, clientH);
    }

    if (IsQtUiRuntimeEnabled()) {
        ReleaseDrawTarget(hdc);
        m_isDirty = 0;
        return;
    }

    const RECT titleRect = GetTitleBarRect();
    const RECT bodyRect = GetBodyRect();
    RECT windowRect = { m_x, m_y, m_x + m_w, m_y + m_h };
    HRGN clipRegion = CreateRoundRectRgn(windowRect.left, windowRect.top, windowRect.right + 1, windowRect.bottom + 1,
        kWindowCornerRadius, kWindowCornerRadius);
    int savedDc = SaveDC(hdc);
    if (clipRegion) {
        SelectClipRgn(hdc, clipRegion);
    }

    if (m_frameBitmap.IsValid()) {
        DrawBitmapPixelsStretched(hdc, m_frameBitmap, titleRect);
    } else {
        FillRectColor(hdc, titleRect, kFallbackTitleBarColor);
    }

    if (!m_collapsed) {
        if (m_bodyBitmap.IsValid()) {
            DrawBitmapPixelsStretched(hdc, m_bodyBitmap, bodyRect);
        } else {
            FillRectColor(hdc, bodyRect, kFallbackBodyColor);
        }
    }

    RestoreDC(hdc, savedDc);
    if (clipRegion) {
        DeleteObject(clipRegion);
    }

    DrawWindowTitleText(hdc, m_x + 18, m_y + 3, m_x + m_w, "Options", RGB(255, 255, 255));
    DrawWindowTitleText(hdc, m_x + 17, m_y + 2, m_x + m_w, "Options", RGB(0, 0, 0));

    DrawHeaderButton(hdc, GetMiniButtonRect(), "_");
    DrawHeaderButton(hdc, GetCloseButtonRect(), "X");

    if (!m_collapsed) {
        const RECT contentRect = GetContentRect();
        FillRectColor(hdc, contentRect, kContentFillColor);
        DrawRectFrame(hdc, contentRect, kContentBorderColor);

        DrawTabButton(hdc, GetTabRect(TabId_Game), "Game", m_activeTab == TabId_Game);
        DrawTabButton(hdc, GetTabRect(TabId_Graphics), "Graphics", m_activeTab == TabId_Graphics);
        DrawTabButton(hdc, GetTabRect(TabId_Audio), "Audio", m_activeTab == TabId_Audio);
        DrawTabButton(hdc, GetTabRect(TabId_Keybindings), "Keybinding", m_activeTab == TabId_Keybindings);

        if (m_activeTab == TabId_Audio) {
            DrawSlider(hdc, GetBgmSliderRect(), m_bgmVolume, kSliderMin, kSliderMax, "BGM");
            DrawSlider(hdc, GetSoundSliderRect(), m_soundVolume, kSliderMin, kSliderMax, "Sound");
            if (m_bgmOnCheckBox) {
#if RO_ENABLE_QT6_UI
                DrawUiOptionText(hdc, m_bgmOnCheckBox->m_x + 18, m_bgmOnCheckBox->m_y - 1, "Mute", RGB(0, 0, 0));
#else
                TextOutA(hdc, m_bgmOnCheckBox->m_x + 18, m_bgmOnCheckBox->m_y - 1, "Mute", 4);
#endif
            }
            if (m_soundOnCheckBox) {
#if RO_ENABLE_QT6_UI
                DrawUiOptionText(hdc, m_soundOnCheckBox->m_x + 18, m_soundOnCheckBox->m_y - 1, "Mute", RGB(0, 0, 0));
#else
                TextOutA(hdc, m_soundOnCheckBox->m_x + 18, m_soundOnCheckBox->m_y - 1, "Mute", 4);
#endif
            }
        } else if (m_activeTab == TabId_Game) {
            if (m_noCtrlCheckBox) {
#if RO_ENABLE_QT6_UI
                DrawUiOptionText(hdc, m_noCtrlCheckBox->m_x + 18, m_noCtrlCheckBox->m_y - 1, "Auto attack without Ctrl", RGB(0, 0, 0));
#else
                TextOutA(hdc, m_noCtrlCheckBox->m_x + 18, m_noCtrlCheckBox->m_y - 1, "Auto attack without Ctrl", 24);
#endif
            }
            if (m_attackSnapCheckBox) {
#if RO_ENABLE_QT6_UI
                DrawUiOptionText(hdc, m_attackSnapCheckBox->m_x + 18, m_attackSnapCheckBox->m_y - 1, "Attack target snap", RGB(0, 0, 0));
#else
                TextOutA(hdc, m_attackSnapCheckBox->m_x + 18, m_attackSnapCheckBox->m_y - 1, "Attack target snap", 18);
#endif
            }
            if (m_skillSnapCheckBox) {
#if RO_ENABLE_QT6_UI
                DrawUiOptionText(hdc, m_skillSnapCheckBox->m_x + 18, m_skillSnapCheckBox->m_y - 1, "Skill target snap", RGB(0, 0, 0));
#else
                TextOutA(hdc, m_skillSnapCheckBox->m_x + 18, m_skillSnapCheckBox->m_y - 1, "Skill target snap", 17);
#endif
            }
            if (m_itemSnapCheckBox) {
#if RO_ENABLE_QT6_UI
                DrawUiOptionText(hdc, m_itemSnapCheckBox->m_x + 18, m_itemSnapCheckBox->m_y - 1, "Item target snap", RGB(0, 0, 0));
#else
                TextOutA(hdc, m_itemSnapCheckBox->m_x + 18, m_itemSnapCheckBox->m_y - 1, "Item target snap", 16);
#endif
            }

            if (m_noShiftCheckBox) {
#if RO_ENABLE_QT6_UI
                DrawUiOptionText(hdc, m_noShiftCheckBox->m_x + 18, m_noShiftCheckBox->m_y - 1, kNoShiftLabel, RGB(0, 0, 0));
#else
                TextOutA(hdc, m_noShiftCheckBox->m_x + 18, m_noShiftCheckBox->m_y - 1, kNoShiftLabel, sizeof(kNoShiftLabel) - 1);
#endif
            }

            const std::string guiScaleText = FormatPercentText(m_guiScalePercent);
            DrawSlider(hdc,
                GetGuiScaleSliderRect(),
                m_guiScalePercent,
                kUiScaleMinPercent,
                kUiScaleMaxPercent,
                "UI scale",
                guiScaleText.c_str());
            DrawSlider(hdc, GetBuffScaleSliderRect(), m_buffScalePercent,
                kUiScaleMinPercent, kUiScaleMaxPercent, "Buff icons", FormatPercentText(m_buffScalePercent).c_str());

            if (HasPendingUiScaleApply()) {
                DrawHeaderButton(hdc, GetApplyButtonRect(), "Apply");
            }
        } else if (m_activeTab == TabId_Keybindings) {
#if RO_ENABLE_QT6_UI
            DrawUiOptionText(hdc, contentRect.left + 8, contentRect.top + 10,
                "Select a slot, then press a key combination.", RGB(0, 0, 0));
#else
            TextOutA(hdc, contentRect.left + 8, contentRect.top + 10,
                "Select a slot, then press a key combination.", 46);
#endif
            for (int bar = 0; bar < 3; ++bar) {
                DrawTabButton(hdc, GetKeybindingBarRect(bar),
                    ("Bar " + std::to_string(bar + 1)).c_str(), m_keybindingBar == bar);
            }
            for (int slot = m_keybindingBar * 9; slot < (m_keybindingBar + 1) * 9; ++slot) {
                const RECT bindingRect = GetShortcutBindingRect(slot);
                DrawHeaderButton(hdc, bindingRect,
                    m_captureShortcutBinding == slot ? "..." : g_windowMgr.GetShortcutKeyBindingLabel(slot).c_str());
            }
        } else if (m_activeTab == TabId_Graphics) {
            const std::vector<GraphicsRowId> rows = GetVisibleGraphicsRows();
            for (size_t index = 0; index < rows.size(); ++index) {
                const char* label = "";
                switch (rows[index]) {
                case GraphicsRow_Resolution:
                    label = "Resolution";
                    break;
                case GraphicsRow_Renderer:
                    label = "Renderer";
                    break;
                case GraphicsRow_WindowMode:
                    label = "Window mode";
                    break;
                case GraphicsRow_AntiAliasing:
                    label = "3D AA";
                    break;
                case GraphicsRow_TextureUpscale:
                    label = "Texture upscale";
                    break;
                case GraphicsRow_TextureUpscaleAlgorithm:
                    label = "Upscale algorithm";
                    break;
                case GraphicsRow_AnisotropicFiltering:
                    label = "Anisotropic";
                    break;
                case GraphicsRow_VerticalSync:
                    label = "VSync";
                    break;
                case GraphicsRow_FrameLimit:
                    label = "Frame limit";
                    break;
                case GraphicsRow_RenderScale:
                    label = "Render scale";
                    break;
                case GraphicsRow_SpriteFiltering:
                    label = "Sprite filtering";
                    break;
                case GraphicsRow_Ssao:
                    label = "SSAO";
                    break;
                case GraphicsRow_ConfusionWaves:
                    label = "Hallucination waves";
                    break;
                case GraphicsRow_GroundPromptSkin:
                    label = "Ground prompt skin";
                    break;
                }
                DrawSettingRow(hdc, static_cast<int>(index), label, GetGraphicsRowValue(rows[index]),
                    rows[index] == GraphicsRow_GroundPromptSkin);
            }
            if (m_fogCheckBox) {
#if RO_ENABLE_QT6_UI
                DrawUiOptionText(hdc, m_fogCheckBox->m_x + 18, m_fogCheckBox->m_y - 1, "Fog", RGB(0, 0, 0));
#else
                TextOutA(hdc, m_fogCheckBox->m_x + 18, m_fogCheckBox->m_y - 1, "Fog", 3);
#endif
            }
        }

        if (HasPendingGraphicsRestart()) {
            const RECT restartRect = GetRestartButtonRect();
            DrawHeaderButton(hdc, restartRect, "Restart");
        }
    }

    HPEN borderPen = CreatePen(PS_SOLID, 1, kWindowBorderColor);
    HGDIOBJ oldPen = SelectObject(hdc, borderPen);
    HGDIOBJ oldBrush = SelectObject(hdc, GetStockObject(NULL_BRUSH));
    RoundRect(hdc, windowRect.left, windowRect.top, windowRect.right, windowRect.bottom,
        kWindowCornerRadius, kWindowCornerRadius);
    SelectObject(hdc, oldBrush);
    SelectObject(hdc, oldPen);
    DeleteObject(borderPen);

    DrawChildrenToHdc(hdc);
    ReleaseDrawTarget(hdc);
}

bool UIOptionWnd::UsesHandCursor(int x, int y) const
{
    const auto hit = [x, y](RECT r) { return PointInRectXY(r, x, y); };
    if (hit(GetCloseButtonRect()) || hit(GetMiniButtonRect())) return true;
    if (m_collapsed) return false;
    for (int i = 0; i < TabId_Count; ++i)
        if (hit(GetTabRect(i))) return true;
    if (hit(GetRestartButtonRect()) && HasPendingGraphicsRestart()) return true;
    if (m_activeTab == TabId_Game) {
        for (int i = 0; i <= kNoShiftRow; ++i) {
            RECT toggle = GetGameToggleRect(i);
            if (IsQtUiRuntimeEnabled()) toggle.right = GetContentRect().right - 16;
            if (hit(toggle)) return true;
        }
        return hit(GetGuiScaleSliderRect()) || hit(GetBuffScaleSliderRect())
            || (hit(GetApplyButtonRect()) && HasPendingUiScaleApply());
    }
    if (m_activeTab == TabId_Audio) {
        for (int i = 0; i < 2; ++i) {
            RECT toggle = GetAudioToggleRect(i);
            if (IsQtUiRuntimeEnabled()) toggle.right += 42;
            if (hit(toggle)) return true;
        }
        return false;
    }
    if (m_activeTab == TabId_Keybindings) {
        for (int i = 0; i < 3; ++i)
            if (hit(GetKeybindingBarRect(i))) return true;
        for (int i = 0; i < 9; ++i)
            if (hit(GetShortcutBindingRect(9 * m_keybindingBar + i))) return true;
    }
    if (m_activeTab != TabId_Graphics) return false;
    if (!IsQtUiRuntimeEnabled() || m_graphicsPage == 2) {
        RECT toggle = GetFogToggleRect();
        toggle.right += 72;
        if (hit(toggle)) return true;
    }
    if (IsQtUiRuntimeEnabled()) {
        const auto area = GetContentRect();
        if (hit({area.left + 6, area.top + 6, area.right - 6, area.top + 30})) return true;
        if (m_graphicsPage && hit({area.left + 8, area.bottom - 22, area.left + 118, area.bottom - 4})) return true;
    }
    return m_graphicsHover >= 0 && hit(GetRowRect(m_graphicsHover));
}

void UIOptionWnd::OnLBtnDown(int x, int y)
{
    if (m_show == 0) {
        return;
    }

    if (PointInRectXY(GetCloseButtonRect(), x, y)) {
        m_captureShortcutBinding = -1;
        DiscardPendingUiScale();
        SetShow(0);
        SaveSettings();
        return;
    }

    if (PointInRectXY(GetMiniButtonRect(), x, y)) {
        SetCollapsed(!m_collapsed);
        return;
    }

    if (!m_collapsed) {
        for (int tabIndex = 0; tabIndex < TabId_Count; ++tabIndex) {
            if (PointInRectXY(GetTabRect(tabIndex), x, y)) {
                m_captureShortcutBinding = -1;
                m_activeTab = tabIndex;
                m_graphicsHover = -1;
                LayoutControls();
                Invalidate();
                SaveSettings();
                return;
            }
        }

        if (HasPendingGraphicsRestart() && PointInRectXY(GetRestartButtonRect(), x, y)) {
            PromptForGraphicsRestart();
            return;
        }

        if (m_activeTab == TabId_Game
            && HasPendingUiScaleApply()
            && PointInRectXY(GetApplyButtonRect(), x, y)) {
            ApplyPendingUiScale();
            return;
        }

        if (m_activeTab == TabId_Graphics) {
            if (IsQtUiRuntimeEnabled()) {
                const auto area = GetContentRect();
                const int pages = m_selectedRenderBackend == RenderBackendType::Vulkan ? 4 : 3;
                const int cell = (area.right - area.left - 12) / pages;
                const int local = x - area.left - 6;
                const RECT reset{area.left + 8, area.bottom - 22, area.left + 118, area.bottom - 4};
                if (m_graphicsPage && PointInRectXY(reset, x, y)) {
                    const auto defaults = GetDefaultGraphicsSettings();
                    for (auto row : GetVisibleGraphicsRows()) {
                        if (row >= GraphicsRow_MapUpscale) {
                            const auto field = graphicsControls[row - GraphicsRow_MapUpscale].field;
                            m_graphicsSettings.*field = defaults.*field;
                        }
                    }
                    if (m_graphicsPage == 1) {
                        m_graphicsSettings.antiAliasing = defaults.antiAliasing;
                        m_graphicsSettings.renderScalePercent = defaults.renderScalePercent;
                        m_graphicsSettings.textureUpscaleFactor = defaults.textureUpscaleFactor;
                        m_graphicsSettings.textureUpscaleAlgorithm = defaults.textureUpscaleAlgorithm;
                        m_graphicsSettings.anisotropicLevel = defaults.anisotropicLevel;
                        m_graphicsSettings.spriteFilter = defaults.spriteFilter;
                    } else if (m_graphicsPage == 2) {
                        if (DoesBackendSupportSsao(m_selectedRenderBackend)) {
                            m_graphicsSettings.ssaoEnabled = defaults.ssaoEnabled;
                            m_graphicsSettings.confusionWaves = defaults.confusionWaves;
                        }
                        m_fogEnabled = 1;
                        LayoutControls();
                        SaveSettingsIniInt(kOptionWndSection, kOptionWndFogOnValue, m_fogEnabled);
                    }
                    SaveGraphicsPreferences();
                    if (m_graphicsPage == 2) ApplyFogSetting();
                    Invalidate();
                    return;
                }
                if (y >= area.top + 6 && y < area.top + 30 && local >= 0 && local < cell * pages) {
                    if (m_skinCombo) g_windowMgr.DeleteWindow(m_skinCombo);
                    m_graphicsPage = local / cell;
                    m_graphicsHover = -1;
                    LayoutControls();
                    Invalidate();
                    return;
                }
            }
            const std::vector<GraphicsRowId> rows = GetVisibleGraphicsRows();
            for (size_t index = 0; index < rows.size(); ++index) {
                const int rowIndex = static_cast<int>(index);
                if (rows[index] == GraphicsRow_GroundPromptSkin) {
                    if (PointInRectXY(GetRowRect(rowIndex), x, y)) {
                        OpenSkinCombo(rowIndex);
                        return;
                    }
                    continue;
                }
                if (PointInRectXY(GetRowPrevButtonRect(rowIndex), x, y)) {
                    CycleGraphicsSetting(rows[index], -1);
                    return;
                }
                if (PointInRectXY(GetRowNextButtonRect(rowIndex), x, y) || PointInRectXY(GetRowRect(rowIndex), x, y)) {
                    CycleGraphicsSetting(rows[index], 1);
                    return;
                }
            }
        }

        if (m_activeTab == TabId_Audio && PointInRectXY(GetBgmSliderRect(), x, y)) {
            m_dragMode = DragMode_BgmSlider;
            const int nextVolume = SliderValueFromMouseX(x);
            if (m_bgmVolume != nextVolume) {
                m_bgmVolume = nextVolume;
                Invalidate();
                ApplyAudioSettings();
            }
            return;
        }

        if (m_activeTab == TabId_Audio && PointInRectXY(GetSoundSliderRect(), x, y)) {
            m_dragMode = DragMode_SoundSlider;
            const int nextVolume = SliderValueFromMouseX(x);
            if (m_soundVolume != nextVolume) {
                m_soundVolume = nextVolume;
                Invalidate();
                ApplyAudioSettings();
            }
            return;
        }

        if (m_activeTab == TabId_Game) {
            if (PointInRectXY(GetGuiScaleSliderRect(), x, y)) m_dragMode = DragMode_GuiScaleSlider;
            else if (PointInRectXY(GetBuffScaleSliderRect(), x, y)) m_dragMode = DragMode_BuffScaleSlider;
            if (m_dragMode == DragMode_GuiScaleSlider || m_dragMode == DragMode_BuffScaleSlider) {
                OnMouseMove(x, y);
                return;
            }
        }

        if (HandleQtToggleClick(x, y)) {
            return;
        }

        if (m_activeTab == TabId_Keybindings) {
            for (int bar = 0; bar < 3; ++bar) {
                if (PointInRectXY(GetKeybindingBarRect(bar), x, y)) {
                    m_keybindingBar = bar;
                    m_captureShortcutBinding = -1;
                    Invalidate();
                    return;
                }
            }
            for (int slot = m_keybindingBar * 9; slot < (m_keybindingBar + 1) * 9; ++slot) {
                if (PointInRectXY(GetShortcutBindingRect(slot), x, y)) {
                    m_captureShortcutBinding = slot;
                    Invalidate();
                    return;
                }
            }
        }
    }

    if (y < GetTitleBarRect().bottom) {
        m_dragMode = DragMode_Window;
        m_dragAnchorX = x;
        m_dragAnchorY = y;
        m_dragWindowStartX = m_x;
        m_dragWindowStartY = m_y;
    }
}

void UIOptionWnd::OnMouseMove(int x, int y)
{
    if (m_activeTab == TabId_Graphics && !m_collapsed && m_dragMode == DragMode_None && IsQtUiRuntimeEnabled()) {
        int hovered = -1;
        const auto rows = GetVisibleGraphicsRows();
        for (size_t i = 0; i < rows.size(); ++i)
            if (PointInRectXY(GetRowRect(int(i)), x, y)) hovered = int(i);
        if (hovered != m_graphicsHover) {
            m_graphicsHover = hovered;
            Invalidate();
        }
    }
    switch (m_dragMode) {
    case DragMode_Window:
    {
        int snappedX = m_dragWindowStartX + (x - m_dragAnchorX);
        int snappedY = m_dragWindowStartY + (y - m_dragAnchorY);
        g_windowMgr.SnapWindowToNearby(this, &snappedX, &snappedY);
        Move(snappedX, snappedY);
        break;
    }

    case DragMode_BgmSlider:
    {
        const int nextVolume = SliderValueFromMouseX(x);
        if (m_bgmVolume != nextVolume) {
            m_bgmVolume = nextVolume;
            Invalidate();
            ApplyAudioSettings();
        }
        break;
    }

    case DragMode_SoundSlider:
    {
        const int nextVolume = SliderValueFromMouseX(x);
        if (m_soundVolume != nextVolume) {
            m_soundVolume = nextVolume;
            Invalidate();
            ApplyAudioSettings();
        }
        break;
    }

    case DragMode_GuiScaleSlider:
    case DragMode_BuffScaleSlider:
    {
        int& percent = m_dragMode == DragMode_BuffScaleSlider ? m_buffScalePercent : m_guiScalePercent;
        const int nextPercent = SliderValueFromMouseX(x);
        if (percent != nextPercent) {
            percent = nextPercent;
            Invalidate();
        }
        break;
    }

    default:
        break;
    }
}

void UIOptionWnd::OnLBtnUp(int x, int y)
{
    (void)x;
    (void)y;

    if (m_dragMode != DragMode_None) {
        SaveSettings();
    }
    if (m_dragMode == DragMode_Window) g_windowMgr.EndFrameDrag(this);
    m_dragMode = DragMode_None;
}

bool UIOptionWnd::HandleQtToggleClick(int x, int y)
{
    if (m_activeTab == TabId_Graphics) {
        if (IsQtUiRuntimeEnabled() && m_graphicsPage != 2) return false;
        RECT hit = GetFogToggleRect();
        hit.right += 72;
        if (PointInRectXY(hit, x, y)) {
            m_fogEnabled = (m_fogEnabled != 0) ? 0 : 1;
            LayoutControls();
            Invalidate();
            SaveSettings();
            ApplyFogSetting();
            return true;
        }
        return false;
    }

    if (m_activeTab == TabId_Audio) {
        const auto muteHit = [this, x, y](int index) {
            RECT rect = GetAudioToggleRect(index);
            if (IsQtUiRuntimeEnabled()) rect.right += 42;
            return PointInRectXY(rect, x, y);
        };
        if (muteHit(0)) {
            m_bgmEnabled = (m_bgmEnabled != 0) ? 0 : 1;
            LayoutControls();
            Invalidate();
            ApplyAudioSettings();
            SaveSettings();
            return true;
        }
        if (muteHit(1)) {
            m_soundEnabled = (m_soundEnabled != 0) ? 0 : 1;
            LayoutControls();
            Invalidate();
            ApplyAudioSettings();
            SaveSettings();
            return true;
        }
        return false;
    }

    if (m_activeTab != TabId_Game) {
        return false;
    }

    bool* snapToggleValues[] = {
        &g_session.m_monsterSnapOnAttack,
        &g_session.m_monsterSnapOnSkill,
        &g_session.m_isItemSnap,
    };

    static_assert(kNoShiftRow == std::size(snapToggleValues) + 1);
    for (int index = 0; index <= kNoShiftRow; ++index) {
        RECT hit = GetGameToggleRect(index);
        if (IsQtUiRuntimeEnabled()) hit.right = GetContentRect().right - 16;
        if (!PointInRectXY(hit, x, y)) {
            continue;
        }

        if (index == 0) {
            m_noCtrl = !m_noCtrl;
            g_session.m_isNoCtrl = m_noCtrl;
        } else if (index == kNoShiftRow) {
            SetNoShiftOption(!g_session.m_isNoShift);
        } else {
            auto& enabled = *snapToggleValues[index-1];
            enabled = !enabled;
        }
        LayoutControls();
        Invalidate();
        SaveSettings();
        return true;
    }

    return false;
}

void UIOptionWnd::OnLBtnDblClk(int x, int y)
{
    (void)x;
    if (y < GetTitleBarRect().bottom) {
        SetCollapsed(!m_collapsed);
    }
}

msgresult_t UIOptionWnd::SendMsg(UIWindow* sender, int msg, msgparam_t wparam, msgparam_t lparam, msgparam_t extra)
{
    (void)extra;

    if (msg == 6 && wparam == 136) {
        SetCollapsed(!m_collapsed);
        return 1;
    }

    if (msg == 60) {
        RefreshSourceControls();
        LayoutControls();
        Invalidate();
        return 1;
    }

    if (msg != 6 || !sender) {
        return 0;
    }

    bool applyAudio = false;
    if (sender == m_bgmOnCheckBox) {
        m_bgmEnabled = (lparam != 0) ? 0 : 1;
        applyAudio = true;
    } else if (sender == m_soundOnCheckBox) {
        m_soundEnabled = (lparam != 0) ? 0 : 1;
        applyAudio = true;
    } else if (sender == m_noCtrlCheckBox) {
        m_noCtrl = (lparam != 0) ? 1 : 0;
        g_session.m_isNoCtrl = m_noCtrl;
    } else if (sender == m_attackSnapCheckBox) {
        g_session.m_monsterSnapOnAttack = lparam != 0;
    } else if (sender == m_skillSnapCheckBox) {
        g_session.m_monsterSnapOnSkill = lparam != 0;
    } else if (sender == m_itemSnapCheckBox) {
        g_session.m_isItemSnap = lparam != 0;
    } else if (sender == m_noShiftCheckBox) {
        SetNoShiftOption(lparam != 0);
    } else if (sender == m_fogCheckBox) {
        m_fogEnabled = (lparam != 0) ? 1 : 0;
    } else {
        return 0;
    }

    if (applyAudio) {
        Invalidate();
        ApplyAudioSettings();
    } else {
        Invalidate();
        if (sender == m_fogCheckBox) {
            ApplyFogSetting();
        }
    }
    SaveSettings();
    return 1;
}

void UIOptionWnd::OnKeyDown(int virtualKey)
{
    if (IsCapturingShortcutKeyBinding()) {
        CaptureShortcutKey(virtualKey,
            (GetKeyState(VK_MENU) & 0x8000) != 0,
            (GetKeyState(VK_CONTROL) & 0x8000) != 0,
            (GetKeyState(VK_SHIFT) & 0x8000) != 0);
        return;
    }

    if (virtualKey == VK_RETURN && HasPendingUiScaleApply()) {
        ApplyPendingUiScale();
        return;
    }

    if (virtualKey == VK_ESCAPE) {
        DiscardPendingUiScale();
        SetShow(0);
        SaveSettings();
    }
}

bool UIOptionWnd::CaptureShortcutKey(int virtualKey, bool isAltDown, bool isCtrlDown, bool isShiftDown)
{
    if (!IsCapturingShortcutKeyBinding()) {
        return false;
    }
    if (virtualKey == VK_ESCAPE) {
        m_captureShortcutBinding = -1;
        Invalidate();
        return true;
    }
    if (virtualKey == VK_SHIFT || virtualKey == VK_CONTROL || virtualKey == VK_MENU
        || virtualKey == VK_LSHIFT || virtualKey == VK_RSHIFT
        || virtualKey == VK_LCONTROL || virtualKey == VK_RCONTROL
        || virtualKey == VK_LMENU || virtualKey == VK_RMENU) {
        return true;
    }

    ShortcutKeyBinding binding{};
    binding.virtualKey = virtualKey;
    binding.modifiers = static_cast<unsigned char>(
        (isCtrlDown ? kShortcutKeyModifierControl : 0)
        | (isShiftDown ? kShortcutKeyModifierShift : 0)
        | (isAltDown ? kShortcutKeyModifierAlt : 0));
    g_windowMgr.SetShortcutKeyBinding(m_captureShortcutBinding, binding);
    m_captureShortcutBinding = -1;
    Invalidate();
    return true;
}

bool UIOptionWnd::GetDisplayDataForQt(DisplayData* outData) const
{
    if (!outData) {
        return false;
    }

    DisplayData data{};
    data.collapsed = m_collapsed != 0;
    data.activeTab = m_activeTab;
    data.graphicsPage = m_graphicsPage;
    data.vulkan = m_selectedRenderBackend == RenderBackendType::Vulkan;
    data.keybindingBar = m_keybindingBar;
    data.restartButton.visible = false;
    data.applyButton.visible = false;

    const RECT contentRect = GetContentRect();
    data.contentX = contentRect.left;
    data.contentY = contentRect.top;
    data.contentWidth = contentRect.right - contentRect.left;
    data.contentHeight = contentRect.bottom - contentRect.top;

    const RECT miniRect = GetMiniButtonRect();
    const RECT closeRect = GetCloseButtonRect();
    data.systemButtons.reserve(2);

    DisplayButton miniButton{};
    miniButton.x = miniRect.left;
    miniButton.y = miniRect.top;
    miniButton.width = miniRect.right - miniRect.left;
    miniButton.height = miniRect.bottom - miniRect.top;
    miniButton.label = "_";
    data.systemButtons.push_back(std::move(miniButton));

    DisplayButton closeButton{};
    closeButton.x = closeRect.left;
    closeButton.y = closeRect.top;
    closeButton.width = closeRect.right - closeRect.left;
    closeButton.height = closeRect.bottom - closeRect.top;
    closeButton.label = "X";
    data.systemButtons.push_back(std::move(closeButton));

    data.tabs.reserve(TabId_Count);
    static const char* const kTabLabels[TabId_Count] = { "Game", "Graphics", "Audio", "Keybinding" };
    for (int tabIndex = 0; tabIndex < TabId_Count; ++tabIndex) {
        const RECT tabRect = GetTabRect(tabIndex);
        DisplayTab tab{};
        tab.x = tabRect.left;
        tab.y = tabRect.top;
        tab.width = tabRect.right - tabRect.left;
        tab.height = tabRect.bottom - tabRect.top;
        tab.active = m_activeTab == tabIndex;
        tab.label = kTabLabels[tabIndex];
        data.tabs.push_back(std::move(tab));
    }

    if (HasPendingGraphicsRestart()) {
        const RECT restartRect = GetRestartButtonRect();
        data.restartButton.visible = true;
        data.restartButton.x = restartRect.left;
        data.restartButton.y = restartRect.top;
        data.restartButton.width = restartRect.right - restartRect.left;
        data.restartButton.height = restartRect.bottom - restartRect.top;
        data.restartButton.label = "Restart";
    }

    if (!data.collapsed) {
        if (m_activeTab == TabId_Audio) {
            const RECT bgmRect = GetBgmSliderRect();
            DisplaySlider bgm{};
            bgm.x = bgmRect.left;
            bgm.y = bgmRect.top;
            bgm.width = bgmRect.right - bgmRect.left;
            bgm.height = bgmRect.bottom - bgmRect.top;
            bgm.value = m_bgmVolume;
            bgm.minValue = kSliderMin;
            bgm.maxValue = kSliderMax;
            bgm.label = "BGM";
            data.sliders.push_back(std::move(bgm));

            const RECT soundRect = GetSoundSliderRect();
            DisplaySlider sound{};
            sound.x = soundRect.left;
            sound.y = soundRect.top;
            sound.width = soundRect.right - soundRect.left;
            sound.height = soundRect.bottom - soundRect.top;
            sound.value = m_soundVolume;
            sound.minValue = kSliderMin;
            sound.maxValue = kSliderMax;
            sound.label = "Sound";
            data.sliders.push_back(std::move(sound));

            DisplayToggle bgmToggle{};
            const RECT bgmToggleRect = GetAudioToggleRect(0);
            bgmToggle.x = bgmToggleRect.left;
            bgmToggle.y = bgmToggleRect.top;
            bgmToggle.width = bgmToggleRect.right - bgmToggleRect.left;
            bgmToggle.height = bgmToggleRect.bottom - bgmToggleRect.top;
            bgmToggle.checked = m_bgmEnabled == 0;
            bgmToggle.label = "Mute";
            data.toggles.push_back(std::move(bgmToggle));

            DisplayToggle soundToggle{};
            const RECT soundToggleRect = GetAudioToggleRect(1);
            soundToggle.x = soundToggleRect.left;
            soundToggle.y = soundToggleRect.top;
            soundToggle.width = soundToggleRect.right - soundToggleRect.left;
            soundToggle.height = soundToggleRect.bottom - soundToggleRect.top;
            soundToggle.checked = m_soundEnabled == 0;
            soundToggle.label = "Mute";
            data.toggles.push_back(std::move(soundToggle));
        } else if (m_activeTab == TabId_Game) {
            struct ToggleDef {
                int index;
                bool checked;
                const char* label;
            };
            const ToggleDef toggleDefs[] = {
                { 0, m_noCtrl != 0, "Auto attack without Ctrl" },
                { 1, g_session.m_monsterSnapOnAttack, "Attack target snap" },
                { 2, g_session.m_monsterSnapOnSkill, "Skill target snap" },
                { 3, g_session.m_isItemSnap, "Item target snap" },
                { kNoShiftRow, g_session.m_isNoShift != 0, kNoShiftLabel },
            };
            for (const ToggleDef& def : toggleDefs) {
                const RECT toggleRect = GetGameToggleRect(def.index);
                DisplayToggle toggle{};
                toggle.x = toggleRect.left;
                toggle.y = toggleRect.top;
                toggle.width = toggleRect.right - toggleRect.left;
                toggle.height = toggleRect.bottom - toggleRect.top;
                toggle.checked = def.checked;
                toggle.label = def.label;
                data.toggles.push_back(std::move(toggle));
            }

            const auto addScale = [&](RECT rect, int percent, const char* label) {
                DisplaySlider slider{};
                slider.x = rect.left;
                slider.y = rect.top;
                slider.width = rect.right - rect.left;
                slider.height = rect.bottom - rect.top;
                slider.value = percent;
                slider.minValue = kUiScaleMinPercent;
                slider.maxValue = kUiScaleMaxPercent;
                slider.label = label;
                slider.valueText = FormatPercentText(percent);
                data.sliders.push_back(std::move(slider));
            };
            addScale(GetGuiScaleSliderRect(), m_guiScalePercent, "UI scale");
            addScale(GetBuffScaleSliderRect(), m_buffScalePercent, "Buff icons");

            if (HasPendingUiScaleApply()) {
                const RECT applyRect = GetApplyButtonRect();
                data.applyButton.visible = true;
                data.applyButton.x = applyRect.left;
                data.applyButton.y = applyRect.top;
                data.applyButton.width = applyRect.right - applyRect.left;
                data.applyButton.height = applyRect.bottom - applyRect.top;
                data.applyButton.label = "Apply";
            }
        } else if (m_activeTab == TabId_Keybindings) {
            data.keybindings.reserve(9);
            for (int slot = m_keybindingBar * 9; slot < (m_keybindingBar + 1) * 9; ++slot) {
                const RECT bindingRect = GetShortcutBindingRect(slot);
                const ShortcutKeyBinding binding = g_windowMgr.GetShortcutKeyBinding(slot);
                DisplayKeybinding entry{};
                entry.x = bindingRect.left;
                entry.y = bindingRect.top;
                entry.width = bindingRect.right - bindingRect.left;
                entry.height = bindingRect.bottom - bindingRect.top;
                entry.barIndex = slot / 9;
                entry.column = slot % 9;
                entry.capturing = m_captureShortcutBinding == slot;
                if (entry.column == 0) {
                    entry.label = "Bar " + std::to_string(entry.barIndex + 1);
                }
                entry.value = entry.capturing ? "Press..." : g_windowMgr.GetShortcutKeyBindingLabel(slot);
                data.keybindings.push_back(std::move(entry));
            }
        } else if (m_activeTab == TabId_Graphics) {
            const std::vector<GraphicsRowId> rows = GetVisibleGraphicsRows();
            data.graphicsRows.reserve(rows.size());
            for (size_t index = 0; index < rows.size(); ++index) {
                DisplayGraphicsRow row{};
                const RECT rowRect = GetRowRect(static_cast<int>(index));
                const RECT prevRect = GetRowPrevButtonRect(static_cast<int>(index));
                const RECT nextRect = rows[index] == GraphicsRow_GroundPromptSkin
                    ? GetSkinFieldRect(static_cast<int>(index)) : GetRowNextButtonRect(static_cast<int>(index));
                row.x = rowRect.left;
                row.y = rowRect.top;
                row.width = rowRect.right - rowRect.left;
                row.height = rowRect.bottom - rowRect.top;
                row.prevX = prevRect.left;
                row.prevY = prevRect.top;
                row.prevWidth = prevRect.right - prevRect.left;
                row.prevHeight = prevRect.bottom - prevRect.top;
                row.nextX = nextRect.left;
                row.nextY = nextRect.top;
                row.nextWidth = nextRect.right - nextRect.left;
                row.nextHeight = nextRect.bottom - nextRect.top;
                row.prevLabel = "<";
                row.nextLabel = ">";
                switch (rows[index]) {
                case GraphicsRow_Resolution:
                    row.label = "Resolution";
                    break;
                case GraphicsRow_Renderer:
                    row.label = "Renderer";
                    break;
                case GraphicsRow_WindowMode:
                    row.label = "Window mode";
                    break;
                case GraphicsRow_AntiAliasing:
                    row.label = "3D AA";
                    break;
                case GraphicsRow_TextureUpscale:
                    row.label = "Texture upscale";
                    break;
                case GraphicsRow_TextureUpscaleAlgorithm:
                    row.label = "Upscale algorithm";
                    break;
                case GraphicsRow_AnisotropicFiltering:
                    row.label = "Anisotropic";
                    break;
                case GraphicsRow_VerticalSync:
                    row.label = "VSync";
                    break;
                case GraphicsRow_FrameLimit:
                    row.label = "Frame limit";
                    break;
                case GraphicsRow_RenderScale:
                    row.label = "Render scale";
                    break;
                case GraphicsRow_SpriteFiltering:
                    row.label = "Sprite filtering";
                    break;
                case GraphicsRow_Ssao:
                    row.label = "SSAO";
                    break;
                case GraphicsRow_ConfusionWaves:
                    row.label = "Hallucination waves";
                    break;
                case GraphicsRow_GroundPromptSkin:
                    row.label = "Ground prompt skin";
                    row.prevWidth = 0;
                    row.prevHeight = 0;
                    row.nextLabel = "v";
                    break;
                default:
                    break;
                }
                static constexpr const char* labels[] = {
                    "Map upscale", "Map algorithm", "Map mipmaps", "Map sharpness",
                    "Sharpening", "SSAO quality", "SSAO strength", "Fog strength",
                    "Object opacity", "Actor shadows", "Bloom", "Gamma", "Contrast", "Vibrancy",
                    "Damage numbers"
                };
                static constexpr const char* help[] = {
                    "Map textures only. Higher scales use more memory. Restart required.",
                    "Choose how terrain and building textures are enlarged. Restart required.",
                    "Reduces distant shimmer. Uses more GPU memory. Restart required.",
                    "Adjusts distant detail with mipmaps enabled. Restart required.",
                    "Brings out fine edges in the scene. Low GPU cost.",
                    "Classic preserves existing shading. High and Ultra use more GPU time.",
                    "Adjusts contact shading when SSAO is enabled.",
                    "Controls how quickly map fog builds up with distance.",
                    "Opacity of objects covering your character. Lower is clearer.",
                    "Enhanced follows local terrain and lighting. Restart required.",
                    "Adds a soft glow to bright scenery and effects. Moderate GPU cost.",
                    "Lift or darken midtones. 100% preserves the original image.",
                    "Adjust the difference between light and dark areas.",
                    "Boost muted colors while protecting already vivid tones.",
                    "Choose original sprites or smooth, outlined text for damage numbers and Miss."
                };
                static_assert(std::size(labels) == std::size(graphicsControls) &&
                    std::size(help) == std::size(labels) &&
                    GraphicsRow_DamageNumberTheme - GraphicsRow_MapUpscale + 1 == std::size(labels));
                if (int(index) == m_graphicsHover) {
                    switch (rows[index]) {
                    case GraphicsRow_RenderScale: data.graphicsHelp = "Higher scales improve detail at a higher GPU cost."; break;
                    case GraphicsRow_AntiAliasing: data.graphicsHelp = "Smooths jagged edges. SMAA costs more than FXAA. Restart required."; break;
                    case GraphicsRow_TextureUpscale: data.graphicsHelp = "Enlarges sprites and icons. Higher scales use more memory. Restart required."; break;
                    case GraphicsRow_TextureUpscaleAlgorithm: data.graphicsHelp = "xBRZ smooths pixel art with extra processing at load time. Restart required."; break;
                    case GraphicsRow_AnisotropicFiltering: data.graphicsHelp = data.vulkan ?
                        "Use with map mipmaps for sharper surfaces at an angle. Restart required." :
                        "Improves texture detail at an angle. Restart required."; break;
                    case GraphicsRow_SpriteFiltering: data.graphicsHelp = "Sharp preserves hard pixel edges. Smooth softens them."; break;
                    case GraphicsRow_Ssao: data.graphicsHelp = "Adds contact shadows to scenery. Restart required."; break;
                    case GraphicsRow_ConfusionWaves: data.graphicsHelp = "Screen distortion during Hallucination. Restart required."; break;
                    default: break;
                    }
                }
                if (rows[index] >= GraphicsRow_MapUpscale) {
                    const auto id = rows[index] - GraphicsRow_MapUpscale;
                    row.label = labels[id];
                    if (int(index) == m_graphicsHover) data.graphicsHelp = help[id];
                } else if (rows[index] == GraphicsRow_TextureUpscale) row.label = "Sprite upscale";
                else if (rows[index] == GraphicsRow_TextureUpscaleAlgorithm) row.label = "Sprite algorithm";
                row.value = GetGraphicsRowValue(rows[index]);
                data.graphicsRows.push_back(std::move(row));
            }

            const RECT fogRect = GetFogToggleRect();
            DisplayToggle fogToggle{};
            fogToggle.x = fogRect.left;
            fogToggle.y = fogRect.top;
            fogToggle.width = fogRect.right - fogRect.left;
            fogToggle.height = fogRect.bottom - fogRect.top;
            fogToggle.checked = m_fogEnabled != 0;
            fogToggle.label = "Fog";
            if (!IsQtUiRuntimeEnabled() || m_graphicsPage == 2) data.toggles.push_back(std::move(fogToggle));
        }
    }

    *outData = std::move(data);
    return true;
}
