#include "res/CharacterReadAhead.h"
#include "UISelectCharWnd.h"

#include "core/File.h"
#include "core/SettingsIni.h"
#include "DebugLog.h"
#include "gamemode/LoginMode.h"
#include "gamemode/Mode.h"
#include "main/WinMain.h"
#include "qtui/QtUiRuntime.h"
#include "render/DC.h"
#include "render3d/Device.h"
#include "res/ActRes.h"
#include "res/Bitmap.h"
#include "res/ImfRes.h"
#include "res/PaletteRes.h"
#include "res/Sprite.h"
#include "session/Session.h"
#include "ui/UiScale.h"
#include "ui/UIWindowMgr.h"

#include <windows.h>

#if RO_ENABLE_QT6_UI
#include <QFont>
#include <QImage>
#include <QPainter>
#include <QString>
#endif

#include <algorithm>
#include <array>
#include <cctype>
#include <cstdio>
#include <cstring>
#include <vector>

namespace {

int GetMenuLayoutClientExtent(int rawExtent)
{
#if RO_ENABLE_QT6_UI
    if (IsQtUiRuntimeEnabled()) {
        return UiScaleRawToLogicalCoordinate(rawExtent);
    }
#endif
    return rawExtent;
}

constexpr int kWindowWidth = 576;
constexpr int kWindowHeight = 342;
constexpr int kVisibleSlotsPerPage = 3;
constexpr int kSlotWidth = 163;
constexpr int kSlotHeight = 166;
constexpr int kSlotGap = 0;
constexpr int kSlotLeft = 56;
constexpr int kSlotTop = 40;
constexpr int kPreviewBaseX = 124;
constexpr int kPreviewBaseY = 157;
constexpr int kPageButtonXPrev = 44;
constexpr int kPageButtonXNext = 520;
constexpr int kPageButtonY = 110;
constexpr int kPageButtonWidth = 13;
constexpr int kPageButtonHeight = 13;
constexpr int kExtendedSlotCount = 9;
constexpr int kSelectCharButtonY = 318;
constexpr int kSelectCharButtonHeight = 24;
constexpr int kSelectCharCancelX = 484;
constexpr int kSelectCharCancelW = 90;
constexpr int kSelectCharPrimaryX = 404;
constexpr int kSelectCharPrimaryW = 80;
constexpr int kSelectCharDeleteX = 5;
constexpr int kSelectCharDeleteW = 80;
constexpr int kSelectCharChargeX = 314;
constexpr int kSelectCharChargeW = 85;
constexpr char kSelectCharSection[] = "SelectChar";
constexpr char kCurSlotValue[] = "CurrentSlot";
constexpr bool kLogSelectChar = false;

#define LOG_SELECT_CHAR(...) do { if constexpr (kLogSelectChar) { DbgLog(__VA_ARGS__); } } while (0)

shopui::BitmapPixels LoadBitmapPixelsFromGameData(const char* path)
{
    return shopui::LoadBitmapPixelsFromGameData(path ? path : "", true);
}

void DrawBitmapPixelsStretched(HDC target, const shopui::BitmapPixels& bmp, const RECT& dst)
{
    if (!target || !bmp.IsValid() || dst.right <= dst.left || dst.bottom <= dst.top) {
        return;
    }

    BITMAPINFO bmi{};
    bmi.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
    bmi.bmiHeader.biWidth = bmp.width;
    bmi.bmiHeader.biHeight = -bmp.height;
    bmi.bmiHeader.biPlanes = 1;
    bmi.bmiHeader.biBitCount = 32;
    bmi.bmiHeader.biCompression = BI_RGB;

    const int oldStretchMode = SetStretchBltMode(target, HALFTONE);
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
    SetStretchBltMode(target, oldStretchMode);
}

void DrawBitmapPixelsOverlay(HDC target, const shopui::BitmapPixels& bmp, const RECT& dst)
{
    if (!target || !bmp.IsValid() || dst.right <= dst.left || dst.bottom <= dst.top) {
        return;
    }
    shopui::DrawBitmapPixelsTransparent(target, bmp, dst);
}

#if RO_ENABLE_QT6_UI
QFont BuildSelectCharFontFromHdc(HDC hdc)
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

Qt::Alignment ToQtSelectCharAlignment(UINT format)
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

void DrawSelectCharText(HDC hdc, const RECT& rect, const char* text, COLORREF color, UINT format)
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
    painter.setFont(BuildSelectCharFontFromHdc(hdc));
    painter.setPen(QColor(GetRValue(color), GetGValue(color), GetBValue(color)));
    painter.drawText(QRect(0, 0, width, height), ToQtSelectCharAlignment(format) | Qt::TextSingleLine, label);
    AlphaBlendArgbToHdc(hdc, rect.left, rect.top, width, height, pixels.data(), width, height);
}
#endif

int PageButtonWidthFor(const shopui::BitmapPixels& bmp)
{
    return bmp.IsValid() ? bmp.width : kPageButtonWidth;
}

int PageButtonHeightFor(const shopui::BitmapPixels& bmp)
{
    return bmp.IsValid() ? bmp.height : kPageButtonHeight;
}

RECT MakeBitmapRectAtSlotOrigin(const shopui::BitmapPixels& bmp, const RECT& outerRect)
{
    RECT result = outerRect;
    if (!bmp.IsValid()) {
        return result;
    }

    result.left = outerRect.left;
    result.top = outerRect.top;
    result.right = result.left + bmp.width;
    result.bottom = result.top + bmp.height;
    return result;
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
        "skin\\default\\login_interface\\",
        "skin\\default\\interface\\",
        "texture\\",
        "texture\\interface\\",
        "texture\\interface\\basic_interface\\",
        "texture\\login_interface\\",
        "data\\",
        "data\\texture\\",
        "data\\texture\\interface\\",
        "data\\texture\\interface\\basic_interface\\",
        "data\\texture\\login_interface\\",
        kUiKor,
        "texture\\\xC0\xAF\xC0\xFA\xC0\xCE\xC5\xCD\xC6\xE4\xC0\xCC\xBD\xBA\\basic_interface\\",
        "texture\\\xC0\xAF\xC0\xFA\xC0\xCE\xC5\xCD\xC6\xE4\xC0\xCC\xBD\xBA\\login_interface\\",
        "data\\texture\\\xC0\xAF\xC0\xFA\xC0\xCE\xC5\xCD\xC6\xE4\xC0\xCC\xBD\xBA\\",
        "data\\texture\\\xC0\xAF\xC0\xFA\xC0\xCE\xC5\xCD\xC6\xE4\xC0\xCC\xBD\xBA\\basic_interface\\",
        "data\\texture\\\xC0\xAF\xC0\xFA\xC0\xCE\xC5\xCD\xC6\xE4\xC0\xCC\xBD\xBA\\login_interface\\",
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

    static const char* uiPrefixCandidates[] = {
        "texture\\interface\\",
        "texture\\interface\\basic_interface\\",
        "texture\\login_interface\\",
        "data\\texture\\interface\\",
        "data\\texture\\interface\\basic_interface\\",
        "data\\texture\\login_interface\\",
        "texture\\\xC0\xAF\xC0\xFA\xC0\xCE\xC5\xCD\xC6\xE4\xC0\xCC\xBD\xBA\\",
        "texture\\\xC0\xAF\xC0\xFA\xC0\xCE\xC5\xCD\xC6\xE4\xC0\xCC\xBD\xBA\\basic_interface\\",
        "texture\\\xC0\xAF\xC0\xFA\xC0\xCE\xC5\xCD\xC6\xE4\xC0\xCC\xBD\xBA\\login_interface\\",
        "data\\texture\\\xC0\xAF\xC0\xFA\xC0\xCE\xC5\xCD\xC6\xE4\xC0\xCC\xBD\xBA\\",
        "data\\texture\\\xC0\xAF\xC0\xFA\xC0\xCE\xC5\xCD\xC6\xE4\xC0\xCC\xBD\xBA\\basic_interface\\",
        "data\\texture\\\xC0\xAF\xC0\xFA\xC0\xCE\xC5\xCD\xC6\xE4\xC0\xCC\xBD\xBA\\login_interface\\",
        nullptr
    };

    for (int i = 0; uiPrefixCandidates[i]; ++i) {
        const std::string prefix = uiPrefixCandidates[i];
        if (base.size() > prefix.size() && ToLowerAscii(base.substr(0, prefix.size())) == ToLowerAscii(prefix)) {
            const std::string suffix = base.substr(prefix.size());
            AddUniqueCandidate(out, std::string("skin\\default\\") + suffix);
            AddUniqueCandidate(out, std::string("skin\\default\\basic_interface\\") + suffix);
            AddUniqueCandidate(out, std::string("skin\\default\\login_interface\\") + suffix);
        }
    }

    return out;
}

shopui::BitmapPixels LoadFirstBitmapPixelsFromCandidates(const std::vector<std::string>& candidates, std::string* outPath)
{
    for (const std::string& candidate : candidates) {
        shopui::BitmapPixels bmp = LoadBitmapPixelsFromGameData(candidate.c_str());
        if (bmp.IsValid()) {
            if (outPath) {
                *outPath = candidate;
            }
            return bmp;
        }
    }
    return {};
}

std::string ResolveUiAssetPath(const char* fileName)
{
    if (!fileName || !*fileName) {
        return {};
    }

    const std::vector<std::string> candidates = BuildUiAssetCandidates(fileName);
    for (const std::string& candidate : candidates) {
        if (g_fileMgr.IsDataExist(candidate.c_str())) {
            return candidate;
        }
    }
    return {};
}

RECT MakeRect(int x, int y, int w, int h)
{
    RECT rc = { x, y, x + w, y + h };
    return rc;
}

// Keep Qt navigation clear of the character frames and use the same
// rectangle for the projected control and native pointer handling.
RECT QtPageRect(int x, int y, bool next)
{
    return MakeRect(x + (next ? 531 : 19), y + 104, 26, 30);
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

void DrawRectFrame(HDC hdc, const RECT& rc, COLORREF color)
{
    HBRUSH brush = CreateSolidBrush(color);
    FrameRect(hdc, &rc, brush);
    DeleteObject(brush);
}

void DrawSlotInset(HDC hdc, const RECT& rc, COLORREF color)
{
    RECT inset = rc;
    InflateRect(&inset, -1, -1);
    DrawRectFrame(hdc, inset, color);
}

bool BuildPaletteOverride(const std::string& paletteName, std::array<unsigned int, 256>& outPalette)
{
    CPaletteRes* palRes = g_resMgr.GetAs<CPaletteRes>(paletteName.c_str());
    if (!palRes) {
        return false;
    }
    g_3dDevice.ConvertPalette(outPalette.data(), palRes->m_pal, 256);
    return true;
}

bool ApplyAttachPointDelta(const CMotion* baseMotion, const CMotion* attachedMotion, POINT* inOutPoint)
{
    if (!baseMotion || !attachedMotion || !inOutPoint || baseMotion->attachInfo.empty() || attachedMotion->attachInfo.empty()) {
        return false;
    }

    const CAttachPointInfo& attached = attachedMotion->attachInfo.front();
    const CAttachPointInfo& base = baseMotion->attachInfo.front();
    if (attached.attr != base.attr) {
        return false;
    }

    inOutPoint->x += base.x - attached.x;
    inOutPoint->y += base.y - attached.y;
    return true;
}

POINT GetPreviewLayerPoint(const UISelectCharWnd::PreviewState& preview,
    int layerPriority,
    int resolvedLayer,
    CImfRes* imfRes,
    const CMotion* motion,
    int bodyMotionIndex,
    int curMotion,
    int headMotionIndex)
{
    POINT point = imfRes->GetPoint(resolvedLayer, preview.curAction, curMotion);
    if (layerPriority != 1 || !motion || motion->attachInfo.empty()) {
        if (layerPriority < 2 || !motion || motion->attachInfo.empty()) {
            return point;
        }
    }

    CActRes* bodyActRes = g_resMgr.GetAs<CActRes>(preview.actName[0].c_str());
    if (!bodyActRes) {
        return point;
    }

    const CMotion* bodyMotion = bodyActRes->GetMotion(preview.curAction, bodyMotionIndex);
    if (!bodyMotion || bodyMotion->attachInfo.empty()) {
        return point;
    }

    if (layerPriority == 1) {
        ApplyAttachPointDelta(bodyMotion, motion, &point);
        return point;
    }

    CActRes* headActRes = g_resMgr.GetAs<CActRes>(preview.actName[1].c_str());
    if (!headActRes) {
        return point;
    }

    const CMotion* headMotion = headActRes->GetMotion(preview.curAction, headMotionIndex);
    if (!headMotion) {
        return point;
    }

    POINT headOffset{};
    ApplyAttachPointDelta(bodyMotion, headMotion, &headOffset);
    point.x += headOffset.x;
    point.y += headOffset.y;
    ApplyAttachPointDelta(headMotion, motion, &point);
    return point;
}

bool DrawPreviewAccessoryMotion(HDC hdc,
    const UISelectCharWnd::PreviewState& preview,
    const std::string& accessoryActName,
    const std::string& accessorySprName)
{
    if (accessoryActName.empty() || accessorySprName.empty()) {
        return false;
    }

    CActRes* bodyActRes = g_resMgr.GetAs<CActRes>(preview.actName[0].c_str());
    CActRes* headActRes = g_resMgr.GetAs<CActRes>(preview.actName[1].c_str());
    CActRes* accessoryActRes = g_resMgr.GetAs<CActRes>(accessoryActName.c_str());
    CSprRes* accessorySprRes = g_resMgr.GetAs<CSprRes>(accessorySprName.c_str());
    if (!bodyActRes || !headActRes || !accessoryActRes || !accessorySprRes) {
        return false;
    }

    const CMotion* bodyMotion = bodyActRes->GetMotion(preview.curAction, preview.curMotion);
    const CMotion* headMotion = headActRes->GetMotion(preview.curAction, preview.curMotion);
    const CMotion* accessoryMotion = accessoryActRes->GetMotion(preview.curAction, preview.curMotion);
    if (!accessoryMotion) {
        accessoryMotion = accessoryActRes->GetMotion(preview.curAction, 0);
    }
    if (!bodyMotion || !headMotion || !accessoryMotion) {
        return false;
    }

    POINT point{};
    ApplyAttachPointDelta(bodyMotion, headMotion, &point);
    ApplyAttachPointDelta(headMotion, accessoryMotion, &point);
    return DrawActMotionToHdc(hdc, preview.x + point.x, preview.y + point.y, accessorySprRes, accessoryMotion, accessorySprRes->m_pal);
}

bool DrawPreviewLayer(HDC hdc, const UISelectCharWnd::PreviewState& preview, int layerIndex)
{
    if (layerIndex < 0 || layerIndex > 4) {
        return false;
    }

    CActRes* actRes = g_resMgr.GetAs<CActRes>(preview.actName[layerIndex].c_str());
    CSprRes* sprRes = g_resMgr.GetAs<CSprRes>(preview.sprName[layerIndex].c_str());
    CImfRes* imfRes = g_resMgr.GetAs<CImfRes>(preview.imfName.c_str());
    if (!actRes || !sprRes || !imfRes) {
        return false;
    }

    const int layerMotion = (layerIndex == 0) ? preview.curMotion : preview.curMotion;
    int resolvedLayer = imfRes->GetLayer(layerIndex, preview.curAction, layerMotion);
    if (resolvedLayer < 0) {
        resolvedLayer = layerIndex;
    }

    const CMotion* motion = actRes->GetMotion(preview.curAction, layerMotion);
    if (!motion || resolvedLayer >= static_cast<int>(motion->sprClips.size())) {
        return false;
    }

    const POINT point = GetPreviewLayerPoint(preview, layerIndex, resolvedLayer, imfRes, motion, preview.curMotion, layerMotion, preview.curMotion);

    std::array<unsigned int, 256> paletteOverride{};
    unsigned int* palette = sprRes->m_pal;
    if (layerIndex == 0 && preview.bodyPalette > 0 && !preview.bodyPaletteName.empty()) {
        if (BuildPaletteOverride(preview.bodyPaletteName, paletteOverride)) {
            palette = paletteOverride.data();
        }
    }
    if (layerIndex == 1 && preview.headPalette > 0 && !preview.headPaletteName.empty()) {
        if (BuildPaletteOverride(preview.headPaletteName, paletteOverride)) {
            palette = paletteOverride.data();
        }
    }

    CMotion singleLayerMotion{};
    singleLayerMotion.sprClips.push_back(motion->sprClips[resolvedLayer]);
    return DrawActMotionToHdc(hdc, preview.x + point.x, preview.y + point.y, sprRes, &singleLayerMotion, palette);
}

#if RO_ENABLE_QT6_UI
bool DrawPreviewAccessoryMotionToArgb(unsigned int* pixels,
    int width,
    int height,
    const UISelectCharWnd::PreviewState& preview,
    const std::string& accessoryActName,
    const std::string& accessorySprName)
{
    if (!pixels || width <= 0 || height <= 0 || accessoryActName.empty() || accessorySprName.empty()) {
        return false;
    }

    CActRes* bodyActRes = g_resMgr.GetAs<CActRes>(preview.actName[0].c_str());
    CActRes* headActRes = g_resMgr.GetAs<CActRes>(preview.actName[1].c_str());
    CActRes* accessoryActRes = g_resMgr.GetAs<CActRes>(accessoryActName.c_str());
    CSprRes* accessorySprRes = g_resMgr.GetAs<CSprRes>(accessorySprName.c_str());
    if (!bodyActRes || !headActRes || !accessoryActRes || !accessorySprRes) {
        return false;
    }

    const CMotion* bodyMotion = bodyActRes->GetMotion(preview.curAction, preview.curMotion);
    const CMotion* headMotion = headActRes->GetMotion(preview.curAction, preview.curMotion);
    const CMotion* accessoryMotion = accessoryActRes->GetMotion(preview.curAction, preview.curMotion);
    if (!accessoryMotion) {
        accessoryMotion = accessoryActRes->GetMotion(preview.curAction, 0);
    }
    if (!bodyMotion || !headMotion || !accessoryMotion) {
        return false;
    }

    POINT point{};
    ApplyAttachPointDelta(bodyMotion, headMotion, &point);
    ApplyAttachPointDelta(headMotion, accessoryMotion, &point);
    return DrawActMotionToArgb(
        pixels,
        width,
        height,
        preview.x - preview.ownerX + point.x,
        preview.y - preview.ownerY + point.y,
        accessorySprRes,
        accessoryMotion,
        accessorySprRes->m_pal);
}

bool DrawPreviewLayerToArgb(unsigned int* pixels, int width, int height, const UISelectCharWnd::PreviewState& preview, int layerIndex)
{
    if (!pixels || width <= 0 || height <= 0 || layerIndex < 0 || layerIndex > 4) {
        return false;
    }

    CActRes* actRes = g_resMgr.GetAs<CActRes>(preview.actName[layerIndex].c_str());
    CSprRes* sprRes = g_resMgr.GetAs<CSprRes>(preview.sprName[layerIndex].c_str());
    CImfRes* imfRes = g_resMgr.GetAs<CImfRes>(preview.imfName.c_str());
    if (!actRes || !sprRes || !imfRes) {
        return false;
    }

    const int layerMotion = preview.curMotion;
    int resolvedLayer = imfRes->GetLayer(layerIndex, preview.curAction, layerMotion);
    if (resolvedLayer < 0) {
        resolvedLayer = layerIndex;
    }

    const CMotion* motion = actRes->GetMotion(preview.curAction, layerMotion);
    if (!motion || resolvedLayer >= static_cast<int>(motion->sprClips.size())) {
        return false;
    }

    const POINT point = GetPreviewLayerPoint(preview, layerIndex, resolvedLayer, imfRes, motion, preview.curMotion, layerMotion, preview.curMotion);

    std::array<unsigned int, 256> paletteOverride{};
    unsigned int* palette = sprRes->m_pal;
    if (layerIndex == 0 && preview.bodyPalette > 0 && !preview.bodyPaletteName.empty()) {
        if (BuildPaletteOverride(preview.bodyPaletteName, paletteOverride)) {
            palette = paletteOverride.data();
        }
    }
    if (layerIndex == 1 && preview.headPalette > 0 && !preview.headPaletteName.empty()) {
        if (BuildPaletteOverride(preview.headPaletteName, paletteOverride)) {
            palette = paletteOverride.data();
        }
    }

    CMotion singleLayerMotion{};
    singleLayerMotion.sprClips.push_back(motion->sprClips[resolvedLayer]);
    return DrawActMotionToArgb(
        pixels,
        width,
        height,
        preview.x - preview.ownerX + point.x,
        preview.y - preview.ownerY + point.y,
        sprRes,
        &singleLayerMotion,
        palette);
}
#endif

void CopyCharacterName(const CHARACTER_INFO& info, char (&out)[25])
{
    std::memcpy(out, info.name, 24);
    out[24] = 0;
}

const char* ResolveJobName(int job)
{
    const char* jobName = g_session.GetJobDisplayName(job);
    return (jobName && *jobName) ? jobName : "Unknown";
}

} // namespace

UISelectCharWnd::UISelectCharWnd()
    : m_controlsCreated(false), m_assetsProbed(false), m_backgroundBmp(),
      m_slotBmp(), m_slotSelectedBmp(),
      m_composeSurface(),
      m_okButton(nullptr), m_cancelButton(nullptr), m_makeButton(nullptr),
      m_deleteButton(nullptr), m_chargeButton(nullptr), m_selectedSlot(0), m_page(0),
      m_lastAnimTick(0), m_animAction(0)
{
    m_defPushId = 118;
    m_defCancelPushId = 119;
    LOG_SELECT_CHAR("[SelectChar] ctor this=%p selectedSlot=%d page=%d\n", this, m_selectedSlot, m_page);
}

UISelectCharWnd::~UISelectCharWnd()
{
    ReleaseComposeSurface();
    ClearAssets();
}

void UISelectCharWnd::EnsureQtLayout()
{
    LOG_SELECT_CHAR("[SelectChar] EnsureQtLayout this=%p show=%d\n", this, m_show);
    if (!g_hMainWnd) {
        return;
    }

    RECT clientRect{};
    if (!GetClientRect(g_hMainWnd, &clientRect)) {
        return;
    }

    OnCreate(clientRect.right - clientRect.left, clientRect.bottom - clientRect.top);
}

bool UISelectCharWnd::GetQtBackgroundBitmap(const unsigned int** pixels, int* width, int* height)
{
    LOG_SELECT_CHAR("[SelectChar] GetQtBackgroundBitmap this=%p\n", this);
    if (!pixels || !width || !height) {
        return false;
    }

    *pixels = nullptr;
    *width = 0;
    *height = 0;

    EnsureResourceCache();
    if (!m_backgroundBmp.IsValid() || m_backgroundBmp.pixels.empty()) {
        LOG_SELECT_CHAR("[SelectChar] GetQtBackgroundBitmap missing background valid=%d pixels=%zu\n",
            m_backgroundBmp.IsValid() ? 1 : 0,
            m_backgroundBmp.pixels.size());
        return false;
    }

    *pixels = m_backgroundBmp.pixels.data();
    *width = m_backgroundBmp.width;
    *height = m_backgroundBmp.height;
    LOG_SELECT_CHAR("[SelectChar] GetQtBackgroundBitmap ready width=%d height=%d path='%s'\n",
        *width,
        *height,
        m_backgroundPath.c_str());
    return true;
}

bool UISelectCharWnd::GetQtSelectedSlotBitmap(const unsigned int** pixels, int* width, int* height)
{
    if (!pixels || !width || !height) {
        return false;
    }

    *pixels = nullptr;
    *width = 0;
    *height = 0;

    EnsureResourceCache();
    if (!m_slotSelectedBmp.IsValid() || m_slotSelectedBmp.pixels.empty()) {
        return false;
    }

    *pixels = m_slotSelectedBmp.pixels.data();
    *width = m_slotSelectedBmp.width;
    *height = m_slotSelectedBmp.height;
    return true;
}

int UISelectCharWnd::GetCurrentPageCount() const
{
    return GetPageCount();
}

bool UISelectCharWnd::GetVisibleSlotDisplay(int visibleIndex, VisibleSlotDisplay* out) const
{
    LOG_SELECT_CHAR("[SelectChar] GetVisibleSlotDisplay this=%p visibleIndex=%d selectedSlot=%d page=%d\n",
        this,
        visibleIndex,
        m_selectedSlot,
        m_page);
    if (!out || visibleIndex < 0 || visibleIndex >= kVisibleSlotsPerPage) {
        return false;
    }

    *out = VisibleSlotDisplay{};
    const int slotNumber = GetVisibleSlotStart() + visibleIndex;
    out->slotNumber = slotNumber;
    out->selected = (slotNumber == m_selectedSlot);
    out->x = m_x + kSlotLeft + visibleIndex * (kSlotWidth + kSlotGap);
    out->y = m_y + kSlotTop;
    out->width = kSlotWidth;
    out->height = kSlotHeight;

    const int charIndex = FindCharacterIndexForSlot(slotNumber);
    CHARACTER_INFO* chars = GetCharacters();
    if (charIndex < 0 || !chars) {
        LOG_SELECT_CHAR("[SelectChar] GetVisibleSlotDisplay empty slot=%d charIndex=%d chars=%p\n",
            slotNumber,
            charIndex,
            chars);
        return true;
    }

    const CHARACTER_INFO& info = chars[charIndex];
    char nameBuf[25]{};
    CopyCharacterName(info, nameBuf);
    out->occupied = true;
    out->deletionQueued = *GetScheduledDeletionText(info.GID) != 0;
    out->name = nameBuf;
    out->job = ResolveJobName(info.job);
    out->level = info.level;
    LOG_SELECT_CHAR("[SelectChar] GetVisibleSlotDisplay filled slot=%d charIndex=%d job=%d name='%s' jobName='%s' level=%d\n",
        slotNumber,
        charIndex,
        static_cast<int>(info.job),
        out->name.c_str(),
        out->job.c_str(),
        out->level);
    return true;
}

bool UISelectCharWnd::GetSelectedCharacterDisplay(SelectedCharacterDisplay* out) const
{
    LOG_SELECT_CHAR("[SelectChar] GetSelectedCharacterDisplay this=%p selectedSlot=%d page=%d\n",
        this,
        m_selectedSlot,
        m_page);
    if (!out) {
        return false;
    }

    *out = SelectedCharacterDisplay{};
    CHARACTER_INFO* chars = GetCharacters();
    const int selectedIndex = FindCharacterIndexForSlot(m_selectedSlot);
    if (selectedIndex < 0 || !chars) {
        LOG_SELECT_CHAR("[SelectChar] GetSelectedCharacterDisplay empty selectedIndex=%d chars=%p\n",
            selectedIndex,
            chars);
        return true;
    }

    const CHARACTER_INFO& info = chars[selectedIndex];
    char nameBuf[25]{};
    CopyCharacterName(info, nameBuf);
    out->valid = true;
    out->name = nameBuf;
    out->job = ResolveJobName(info.job);
    out->level = info.level;
    out->exp = info.exp;
    out->hp = static_cast<u16>(info.hp);
    out->sp = static_cast<u16>(info.sp);
    out->str = info.Str;
    out->agi = info.Agi;
    out->vit = info.Vit;
    out->intStat = info.Int;
    out->dex = info.Dex;
    out->luk = info.Luk;
    LOG_SELECT_CHAR("[SelectChar] GetSelectedCharacterDisplay filled index=%d slot=%d job=%d name='%s' jobName='%s'\n",
        selectedIndex,
        m_selectedSlot,
        static_cast<int>(info.job),
        out->name.c_str(),
        out->job.c_str());
    return true;
}

int UISelectCharWnd::GetQtActionButtonCount() const
{
    return 4;
}

bool UISelectCharWnd::GetQtActionButtonDisplayForQt(int index, QtButtonDisplay* out) const
{
    if (!out || index < 0 || index >= GetQtActionButtonCount()) {
        return false;
    }

    const bool selectedEmpty = (FindCharacterIndexForSlot(m_selectedSlot) < 0);
    switch (index) {
    case 0:
        out->id = 145;
        out->x = m_x + kSelectCharDeleteX;
        out->y = m_y + kSelectCharButtonY;
        out->width = kSelectCharDeleteW;
        out->height = kSelectCharButtonHeight;
        out->label = "Delete";
        out->visible = !selectedEmpty;
        return true;
    case 1:
        out->id = 218;
        out->x = m_x + kSelectCharChargeX;
        out->y = m_y + kSelectCharButtonY;
        out->width = kSelectCharChargeW;
        out->height = kSelectCharButtonHeight;
        out->label = "Charge";
        out->visible = true;
        return true;
    case 2:
        out->id = selectedEmpty ? 137 : 118;
        out->x = m_x + kSelectCharPrimaryX;
        out->y = m_y + kSelectCharButtonY;
        out->width = kSelectCharPrimaryW;
        out->height = kSelectCharButtonHeight;
        out->label = selectedEmpty ? "Make" : "OK";
        out->visible = true;
        return true;
    case 3:
        out->id = 119;
        out->x = m_x + kSelectCharCancelX;
        out->y = m_y + kSelectCharButtonY;
        out->width = kSelectCharCancelW;
        out->height = kSelectCharButtonHeight;
        out->label = "Cancel";
        out->visible = true;
        return true;
    default:
        return false;
    }
}

int UISelectCharWnd::GetQtPageButtonCount() const
{
    return 2;
}

bool UISelectCharWnd::GetQtPageButtonDisplayForQt(int index, QtButtonDisplay* out) const
{
    if (!out || index < 0 || index >= GetQtPageButtonCount()) {
        return false;
    }

    const bool next = index != 0;
    const RECT rect = QtPageRect(m_x, m_y, next);
    out->id = next ? 1 : -1;
    out->x = rect.left;
    out->y = rect.top;
    out->width = rect.right - rect.left;
    out->height = rect.bottom - rect.top;
    out->label = next ? ">" : "<";
    out->visible = GetPageCount() > 1;
    return true;
}

bool UISelectCharWnd::GetQtPageButtonBitmap(int index, const unsigned int** pixels, int* width, int* height) const
{
    if (!pixels || !width || !height || index < 0 || index >= GetQtPageButtonCount()) {
        return false;
    }

    const shopui::BitmapPixels& bmp = index == 0 ? m_pagePrevBmp : m_pageNextBmp;
    if (!bmp.IsValid() || bmp.pixels.empty()) {
        return false;
    }

    *pixels = bmp.pixels.data();
    *width = bmp.width;
    *height = bmp.height;
    return true;
}

int UISelectCharWnd::GetQtSelectedDetailFieldCount() const
{
    return 13;
}

const char* UISelectCharWnd::GetScheduledDeletionText(u32 gid) const
{
    const auto* login = g_modeMgr.GetCurrentLoginMode();
    return login && login->GetScheduledDeletions().count(gid) ? "Deletion queued" : "";
}

bool UISelectCharWnd::GetQtSelectedDetailFieldDisplayForQt(int index, QtDetailFieldDisplay* out) const
{
    if (!out || index < 0 || index >= GetQtSelectedDetailFieldCount()) {
        return false;
    }

    SelectedCharacterDisplay selected{};
    if (!GetSelectedCharacterDisplay(&selected) || !selected.valid) {
        return false;
    }

    *out = QtDetailFieldDisplay{};
    out->width = 140;
    out->height = 14;

    char value[64]{};
    switch (index) {
    case 0:
        out->x = m_x + 69;
        out->y = m_y + 206;
        out->text = selected.name;
        return true;
    case 1:
        out->x = m_x + 69;
        out->y = m_y + 222;
        out->text = selected.job;
        return true;
    case 2:
        out->x = m_x + 69;
        out->y = m_y + 238;
        std::snprintf(value, sizeof(value), "%d", selected.level);
        out->text = value;
        return true;
    case 3:
        out->x = m_x + 69;
        out->y = m_y + 254;
        std::snprintf(value, sizeof(value), "%u", selected.exp);
        out->text = value;
        return true;
    case 4:
        out->x = m_x + 69;
        out->y = m_y + 270;
        std::snprintf(value, sizeof(value), "%d", selected.hp);
        out->text = value;
        return true;
    case 5:
        out->x = m_x + 69;
        out->y = m_y + 286;
        std::snprintf(value, sizeof(value), "%d", selected.sp);
        out->text = value;
        return true;
    case 6:
        out->x = m_x + 213;
        out->y = m_y + 206;
        std::snprintf(value, sizeof(value), "%d", selected.str);
        out->text = value;
        return true;
    case 7:
        out->x = m_x + 213;
        out->y = m_y + 222;
        std::snprintf(value, sizeof(value), "%d", selected.agi);
        out->text = value;
        return true;
    case 8:
        out->x = m_x + 213;
        out->y = m_y + 238;
        std::snprintf(value, sizeof(value), "%d", selected.vit);
        out->text = value;
        return true;
    case 9:
        out->x = m_x + 213;
        out->y = m_y + 254;
        std::snprintf(value, sizeof(value), "%d", selected.intStat);
        out->text = value;
        return true;
    case 10:
        out->x = m_x + 213;
        out->y = m_y + 270;
        std::snprintf(value, sizeof(value), "%d", selected.dex);
        out->text = value;
        return true;
    case 11:
        out->x = m_x + 213;
        out->y = m_y + 286;
        std::snprintf(value, sizeof(value), "%d", selected.luk);
        out->text = value;
        return true;
    case 12: {
        const int slotIndex = FindCharacterIndexForSlot(m_selectedSlot);
        const auto* characters = GetCharacters();
        if (slotIndex < 0 || !characters) return false;
        const char* message = GetScheduledDeletionText(characters[slotIndex].GID);
        if (!*message) return false;
        out->x = m_x + 69;
        out->y = m_y + 302;
        out->text = message;
        return true;
    }
    default:
        return false;
    }
}

bool UISelectCharWnd::HandleQtMouseDown(int x, int y)
{
    if (!g_hMainWnd || m_show == 0) {
        return false;
    }

    RECT rcClient{};
    GetClientRect(g_hMainWnd, &rcClient);
    const int clientW = rcClient.right - rcClient.left;
    const int clientH = rcClient.bottom - rcClient.top;
    if (clientW > 0 && clientH > 0) {
        OnCreate(clientW, clientH);
    }

    ClampSelection();
    UpdateActionButtons();
    if (x < m_x || y < m_y || x >= m_x + m_w || y >= m_y + m_h) {
        return false;
    }
    return true;
}

bool UISelectCharWnd::UsesHandCursor(int x, int y) const
{
    if (HitSlot(x, y) >= 0 || (GetPageCount() > 1 && (HitPrevPageButton(x, y) || HitNextPageButton(x, y))))
        return true;
    for (int i = 0; i < GetQtActionButtonCount(); ++i) {
        QtButtonDisplay button{};
        if (GetQtActionButtonDisplayForQt(i, &button) && button.visible
            && x >= button.x && x < button.x + button.width && y >= button.y && y < button.y + button.height)
            return true;
    }
    return false;
}

bool UISelectCharWnd::HandleQtDoubleClick(int x, int y)
{
    if (!HandleQtMouseDown(x, y)) {
        return false;
    }

    if (HitPrevPageButton(x, y) || HitNextPageButton(x, y)) {
        return true;
    }

    const int slot = HitSlot(x, y);
    if (slot < 0) {
        return false;
    }

    SetSelectedSlot(slot);
    if (FindCharacterIndexForSlot(slot) < 0) {
        return true;
    }

    SendMsg(nullptr, 6, 118, 0, 0);
    return true;
}

bool UISelectCharWnd::HandleQtMouseUp(int x, int y)
{
    if (!HandleQtMouseDown(x, y)) {
        return false;
    }

    const bool selectedEmpty = (FindCharacterIndexForSlot(m_selectedSlot) < 0);
    const auto hitRect = [this, x, y](int left, int top, int width, int height) {
        return x >= m_x + left && x < m_x + left + width
            && y >= m_y + top && y < m_y + top + height;
    };

    if (hitRect(kSelectCharCancelX, kSelectCharButtonY, kSelectCharCancelW, kSelectCharButtonHeight)) {
        SendMsg(nullptr, 6, 119, 0, 0);
        return true;
    }
    if (hitRect(kSelectCharPrimaryX, kSelectCharButtonY, kSelectCharPrimaryW, kSelectCharButtonHeight)) {
        SendMsg(nullptr, 6, selectedEmpty ? 137 : 118, 0, 0);
        return true;
    }
    if (!selectedEmpty && hitRect(kSelectCharDeleteX, kSelectCharButtonY, kSelectCharDeleteW, kSelectCharButtonHeight)) {
        SendMsg(nullptr, 6, 145, 0, 0);
        return true;
    }
    if (hitRect(kSelectCharChargeX, kSelectCharButtonY, kSelectCharChargeW, kSelectCharButtonHeight)) {
        SendMsg(nullptr, 6, 218, 0, 0);
        return true;
    }

    // The circular Create control is relative to the native slot, not the page.
    const int slot = HitSlot(x, y);
    if (slot >= 0 && !m_moveSourceGid && FindCharacterIndexForSlot(slot) < 0) {
        const int dx = x - (m_x + kSlotLeft + (slot - GetVisibleSlotStart()) * (kSlotWidth + kSlotGap) + 68);
        const int dy = y - (m_y + kSlotTop + 68);
        if (dx * dx + dy * dy <= 17 * 17) {
            SetSelectedSlot(slot);
            SendMsg(nullptr, 6, 137, 0, 0);
            return true;
        }
    }
    OnLBtnUp(x, y);
    return true;
}

void UISelectCharWnd::ClearAssets()
{
    m_backgroundBmp.Clear();
    m_backgroundPath.clear();
    m_slotBmp.Clear();
    m_slotSelectedBmp.Clear();
    m_pagePrevBmp.Clear();
    m_pageNextBmp.Clear();
}

void UISelectCharWnd::ReleaseComposeSurface()
{
    m_composeSurface.Release();
}

bool UISelectCharWnd::EnsureComposeSurface(int width, int height)
{
    return m_composeSurface.EnsureSize(width, height);
}

void UISelectCharWnd::EnsureResourceCache()
{
    LOG_SELECT_CHAR("[SelectChar] EnsureResourceCache this=%p assetsProbed=%d\n", this, m_assetsProbed ? 1 : 0);
    if (m_assetsProbed) {
        return;
    }
    m_assetsProbed = true;

    const char* panelNames[] = {
        "win_select.bmp",
        "win_selectchar.bmp",
        "win_selchar.bmp",
        "selwin.bmp",
        nullptr
    };

    for (int i = 0; panelNames[i] && !m_backgroundBmp.IsValid(); ++i) {
        m_backgroundBmp = LoadFirstBitmapPixelsFromCandidates(BuildUiAssetCandidates(panelNames[i]), &m_backgroundPath);
        LOG_SELECT_CHAR("[SelectChar] EnsureResourceCache panel candidate='%s' valid=%d path='%s'\n",
            panelNames[i],
            m_backgroundBmp.IsValid() ? 1 : 0,
            m_backgroundPath.c_str());
    }

    const char* selSlotBmpNames[] = {
        "box_select.bmp",
        "client_select_cs.bmp",
        "selectslot_select.bmp",
        "selslot_on.bmp",
        nullptr
    };
    for (int i = 0; selSlotBmpNames[i] && !m_slotSelectedBmp.IsValid(); ++i) {
        m_slotSelectedBmp = LoadFirstBitmapPixelsFromCandidates(BuildUiAssetCandidates(selSlotBmpNames[i]), nullptr);
        LOG_SELECT_CHAR("[SelectChar] EnsureResourceCache selected-slot candidate='%s' valid=%d\n",
            selSlotBmpNames[i],
            m_slotSelectedBmp.IsValid() ? 1 : 0);
    }

    m_pagePrevBmp = LoadFirstBitmapPixelsFromCandidates(BuildUiAssetCandidates("scroll1left.bmp"), nullptr);
    m_pageNextBmp = LoadFirstBitmapPixelsFromCandidates(BuildUiAssetCandidates("scroll1right.bmp"), nullptr);
    LOG_SELECT_CHAR("[SelectChar] EnsureResourceCache page arrows prev=%d next=%d\n",
        m_pagePrevBmp.IsValid() ? 1 : 0,
        m_pageNextBmp.IsValid() ? 1 : 0);

    LOG_SELECT_CHAR("[SelectChar] EnsureResourceCache finished backgroundValid=%d selectedSlotValid=%d\n",
        m_backgroundBmp.IsValid() ? 1 : 0,
        m_slotSelectedBmp.IsValid() ? 1 : 0);
}

void UISelectCharWnd::EnsureButtons()
{
    auto createButton = [this](UIBitmapButton*& button,
        int id,
        const char* normal,
        const char* hover,
        const char* pressed,
        int x,
        int y,
        int fallbackW,
        int fallbackH) {
            if (button) {
                button->Move(x, y);
                return;
            }

            button = new UIBitmapButton();
            button->SetBitmapName(ResolveUiAssetPath(normal).c_str(), 0);
            button->SetBitmapName(ResolveUiAssetPath(hover).c_str(), 1);
            button->SetBitmapName(ResolveUiAssetPath(pressed).c_str(), 2);
            button->Create(button->m_bitmapWidth > 0 ? button->m_bitmapWidth : fallbackW,
                button->m_bitmapHeight > 0 ? button->m_bitmapHeight : fallbackH);
            button->Move(x, y);
            button->m_id = id;
            AddChild(button);
        };

    createButton(m_cancelButton, 119,
        "btn_cancel.bmp", "btn_cancel_a.bmp", "btn_cancel_b.bmp",
        m_x + 484, m_y + 318, 90, 24);
    createButton(m_okButton, 118,
        "btn_ok.bmp", "btn_ok_a.bmp", "btn_ok_b.bmp",
        m_x + 404, m_y + 318, 80, 24);
    createButton(m_makeButton, 137,
        "btn_make.bmp", "btn_make_a.bmp", "btn_make_b.bmp",
        m_x + 404, m_y + 318, 80, 24);
    createButton(m_deleteButton, 145,
        "btn_del.bmp", "btn_del_a.bmp", "btn_del_b.bmp",
        m_x + 5, m_y + 318, 80, 24);
    createButton(m_chargeButton, 218,
        "btn_charge.bmp", "btn_charge_a.bmp", "btn_charge_b.bmp",
        m_x + 314, m_y + 318, 85, 24);
}

void UISelectCharWnd::UpdateActionButtons()
{
    const bool selectedEmpty = (FindCharacterIndexForSlot(m_selectedSlot) < 0);
    if (IsQtUiRuntimeEnabled()) {
        m_defPushId = selectedEmpty ? 137 : 118;
        return;
    }

    EnsureButtons();
    if (m_okButton) {
        m_okButton->SetShow(selectedEmpty ? 0 : 1);
    }
    if (m_makeButton) {
        m_makeButton->SetShow(selectedEmpty ? 1 : 0);
    }
    if (m_deleteButton) {
        m_deleteButton->SetShow(selectedEmpty ? 0 : 1);
    }
    if (m_cancelButton) {
        m_cancelButton->SetShow(1);
    }
    if (m_chargeButton) {
        m_chargeButton->SetShow(1);
    }

    m_defPushId = selectedEmpty ? 137 : 118;
}

void UISelectCharWnd::OnCreate(int cx, int cy)
{
    LOG_SELECT_CHAR("[SelectChar] OnCreate this=%p cx=%d cy=%d controlsCreated=%d\n", this, cx, cy, m_controlsCreated ? 1 : 0);
    if (!m_controlsCreated) {
        Create(kWindowWidth, kWindowHeight);
        if (!m_hasInitialSelection) LoadSelectionFromSettings();
        m_controlsCreated = true;
        LOG_SELECT_CHAR("[SelectChar] OnCreate initialized controls selectedSlot=%d page=%d\n", m_selectedSlot, m_page);
    }

    const int logicalCx = GetMenuLayoutClientExtent(cx);
    const int logicalCy = GetMenuLayoutClientExtent(cy);
    Move((logicalCx - 640) / 2 + 33, (logicalCy - 480) / 2 + 65);
    EnsureResourceCache();
    ClampSelection();
    UpdateActionButtons();
    RebuildVisiblePreviews();
    LOG_SELECT_CHAR("[SelectChar] OnCreate finished x=%d y=%d w=%d h=%d selectedSlot=%d page=%d\n", m_x, m_y, m_w, m_h, m_selectedSlot, m_page);
}

void UISelectCharWnd::OnProcess()
{
}

int UISelectCharWnd::GetCharacterCount() const
{
    const CLoginMode* loginMode = g_modeMgr.GetCurrentLoginMode();
    return loginMode ? loginMode->GetCharCount() : 0;
}

CHARACTER_INFO* UISelectCharWnd::GetCharacters() const
{
    CLoginMode* loginMode = g_modeMgr.GetCurrentLoginMode();
    return loginMode ? loginMode->GetCharInfo() : nullptr;
}

int UISelectCharWnd::GetPageCount() const
{
    // Ref/UIFrameWnd.cpp UISelectCharWnd ctor: g_extended_slot (Korea client)
    // keeps 3 pages of 3 slots, and the first 9 slots are available. A
    // character already stored past that still gets a page, up to 12 slots.
    const int count = GetCharacterCount();
    CHARACTER_INFO* chars = GetCharacters();
    int maxSlot = kExtendedSlotCount - 1;
    if (chars) {
        for (int index = 0; index < count; ++index) {
            maxSlot = std::max(maxSlot, static_cast<int>(chars[index].CharNum));
        }
    }
    return std::clamp((maxSlot / kVisibleSlotsPerPage) + 1, 1, 4);
}

int UISelectCharWnd::GetSlotCount() const
{
    return GetPageCount() * kVisibleSlotsPerPage;
}

int UISelectCharWnd::FindCharacterIndexForSlot(int slotNumber) const
{
    const int count = GetCharacterCount();
    CHARACTER_INFO* chars = GetCharacters();
    if (!chars) {
        return -1;
    }

    for (int index = 0; index < count; ++index) {
        if (static_cast<int>(chars[index].CharNum) == slotNumber) {
            return index;
        }
    }
    return -1;
}

int UISelectCharWnd::GetVisibleSlotStart() const
{
    return m_page * kVisibleSlotsPerPage;
}

void UISelectCharWnd::ClampSelection()
{
    const int pageCount = GetPageCount();
    if (m_page < 0) {
        m_page = pageCount - 1;
    }
    if (m_page >= pageCount) {
        m_page = 0;
    }

    const int slotCount = GetSlotCount();
    if (m_selectedSlot < 0) {
        m_selectedSlot = 0;
    }
    if (m_selectedSlot >= slotCount) {
        m_selectedSlot = slotCount - 1;
    }

    m_page = m_selectedSlot / kVisibleSlotsPerPage;
}

void UISelectCharWnd::SaveSelectionToSettings() const
{
    SaveSettingsIniInt(kSelectCharSection, kCurSlotValue, m_selectedSlot);
}

void UISelectCharWnd::LoadSelectionFromSettings()
{
    m_selectedSlot = LoadSettingsIniInt(kSelectCharSection, kCurSlotValue, 0);
    m_page = m_selectedSlot / kVisibleSlotsPerPage;
    LOG_SELECT_CHAR("[SelectChar] LoadSelectionFromSettings selectedSlot=%d page=%d\n", m_selectedSlot, m_page);
}

void UISelectCharWnd::SetSelectedSlot(int slotNumber)
{
    m_selectedSlot = slotNumber;
    ClampSelection();
    SaveSelectionToSettings();
    UpdateActionButtons();
    RebuildVisiblePreviews();
    Invalidate();
}

void UISelectCharWnd::SetInitialSelection(int slotNumber)
{
    m_hasInitialSelection = true;
    m_selectedSlot = slotNumber;
    m_page = slotNumber / kVisibleSlotsPerPage;
    if (m_controlsCreated) {
        ClampSelection();
        UpdateActionButtons();
        RebuildVisiblePreviews();
        Invalidate();
    }
}

void UISelectCharWnd::MoveSelection(int delta)
{
    const int slotCount = GetSlotCount();
    if (slotCount <= 0) {
        return;
    }

    int slot = m_selectedSlot + delta;
    while (slot < 0) {
        slot += slotCount;
    }
    while (slot >= slotCount) {
        slot -= slotCount;
    }

    SetSelectedSlot(slot);
}

void UISelectCharWnd::ChangePage(int delta)
{
    const int pageCount = GetPageCount();
    if (pageCount <= 1) {
        return;
    }

    const int slotOffset = m_selectedSlot % kVisibleSlotsPerPage;
    int page = m_page + delta;
    while (page < 0) {
        page += pageCount;
    }
    while (page >= pageCount) {
        page -= pageCount;
    }

    SetSelectedSlot(page * kVisibleSlotsPerPage + slotOffset);
}

void UISelectCharWnd::ActivateSelectedSlot()
{
    ClampSelection();
    const int charIndex = FindCharacterIndexForSlot(m_selectedSlot);
    if (charIndex >= 0) {
        g_modeMgr.SendMsg(CLoginMode::LoginMsg_SelectCharacter, charIndex, 0, 0);
        return;
    }

    ActivateCreate();
}

void UISelectCharWnd::ActivateCreate()
{
    g_modeMgr.SendMsg(CLoginMode::LoginMsg_RequestMakeCharacter, m_selectedSlot, 0, 0);
}

void UISelectCharWnd::ActivateDelete()
{
    const int charIndex = FindCharacterIndexForSlot(m_selectedSlot);
    if (charIndex < 0) {
        return;
    }
    g_modeMgr.SendMsg(CLoginMode::LoginMsg_RequestDeleteCharacter, m_selectedSlot, charIndex, 0);
}

void UISelectCharWnd::BeginSlotMove()
{
    if (m_moveSourceGid) return;
    auto* login = g_modeMgr.GetCurrentLoginMode();
    if (!login || !login->CanChangeCharacterSlots()) return;
    const int index = FindCharacterIndexForSlot(m_selectedSlot);
    if (index < 0 || m_selectedSlot >= kExtendedSlotCount) {
        g_windowMgr.SetLoginStatus("Select an occupied character slot before pressing M.");
        return;
    }
    m_moveSourceGid = login->GetCharInfo()[index].GID;
    m_moveSourceSlot = m_selectedSlot;
    g_windowMgr.SetLoginStatus("Choose a destination for the move or swap. Press Enter to confirm or Esc to cancel.");
}

void UISelectCharWnd::ConfirmSlotMove()
{
    if (m_selectedSlot == m_moveSourceSlot || m_selectedSlot >= kExtendedSlotCount) {
        g_windowMgr.SetLoginStatus("Choose a different destination within the first nine slots.");
        return;
    }
    if (!g_modeMgr.SendMsg(CLoginMode::LoginMsg_MoveCharacterSlot, m_moveSourceSlot,
            m_selectedSlot, m_moveSourceGid)) {
        g_windowMgr.SetLoginStatus("The character slot move is unavailable.");
    }
    m_moveSourceGid = 0;
    m_moveSourceSlot = -1;
}

void UISelectCharWnd::BuildPreviewForSlot(int visibleIndex, const CHARACTER_INFO& info)
{
    LOG_SELECT_CHAR("[SelectChar] BuildPreviewForSlot start visibleIndex=%d job=%d head=%d bodyPal=%d headPal=%d weapon=%d shield=%d accBottom=%d accMid=%d accTop=%d\n",
        visibleIndex,
        static_cast<int>(info.job),
        static_cast<int>(info.head),
        static_cast<int>(info.bodypalette),
        static_cast<int>(info.headpalette),
        static_cast<int>(info.weapon),
        static_cast<int>(info.shield),
        static_cast<int>(info.accessory),
        static_cast<int>(info.accessory3),
        static_cast<int>(info.accessory2));
    if (visibleIndex < 0 || visibleIndex >= static_cast<int>(m_visiblePreviews.size())) {
        return;
    }

    PreviewState& preview = m_visiblePreviews[visibleIndex];
    preview = PreviewState{};
    preview.valid = true;
    preview.ownerX = m_x;
    preview.ownerY = m_y;
    preview.x = m_x + kPreviewBaseX + visibleIndex * kSlotWidth;
    preview.y = m_y + kPreviewBaseY;
    preview.baseAction = 0;
    preview.curAction = preview.baseAction;
    preview.curMotion = 0;
    preview.bodyPalette = info.bodypalette;
    preview.headPalette = info.headpalette;
    preview.accessoryBottom = info.accessory;
    preview.accessoryMid = info.accessory3;
    preview.accessoryTop = info.accessory2;

    char path[260] = {};
    int head = info.head;
    const int sex = g_session.GetSex();

    preview.actName[0] = g_session.GetJobActName(info.job, sex, path);
    preview.sprName[0] = g_session.GetJobSprName(info.job, sex, path);
    LOG_SELECT_CHAR("[SelectChar] BuildPreviewForSlot body visibleIndex=%d act='%s' spr='%s'\n",
        visibleIndex,
        preview.actName[0].c_str(),
        preview.sprName[0].c_str());
    preview.actName[1] = g_session.GetHeadActName(info.job, &head, sex, path);
    preview.sprName[1] = g_session.GetHeadSprName(info.job, &head, sex, path);
    LOG_SELECT_CHAR("[SelectChar] BuildPreviewForSlot head visibleIndex=%d resolvedHead=%d act='%s' spr='%s'\n",
        visibleIndex,
        head,
        preview.actName[1].c_str(),
        preview.sprName[1].c_str());
    preview.actName[2] = g_session.GetAccessoryActName(info.job, &head, sex, preview.accessoryBottom, path);
    preview.sprName[2] = g_session.GetAccessorySprName(info.job, &head, sex, preview.accessoryBottom, path);
    preview.actName[3] = g_session.GetAccessoryActName(info.job, &head, sex, preview.accessoryMid, path);
    preview.sprName[3] = g_session.GetAccessorySprName(info.job, &head, sex, preview.accessoryMid, path);
    preview.actName[4] = g_session.GetAccessoryActName(info.job, &head, sex, preview.accessoryTop, path);
    preview.sprName[4] = g_session.GetAccessorySprName(info.job, &head, sex, preview.accessoryTop, path);
    LOG_SELECT_CHAR("[SelectChar] BuildPreviewForSlot accessories visibleIndex=%d bottomAct='%s' midAct='%s' topAct='%s'\n",
        visibleIndex,
        preview.actName[2].c_str(),
        preview.actName[3].c_str(),
        preview.actName[4].c_str());
    preview.imfName = g_session.GetImfName(info.job, head, sex, path);
    LOG_SELECT_CHAR("[SelectChar] BuildPreviewForSlot imf visibleIndex=%d imf='%s'\n",
        visibleIndex,
        preview.imfName.c_str());

    if (preview.bodyPalette > 0) {
        preview.bodyPaletteName = g_session.GetBodyPaletteName(info.job, sex, preview.bodyPalette, path);
    }
    if (preview.headPalette > 0) {
        preview.headPaletteName = g_session.GetHeadPaletteName(head, info.job, sex, preview.headPalette, path);
    }
    LOG_SELECT_CHAR("[SelectChar] BuildPreviewForSlot palettes visibleIndex=%d bodyPal='%s' headPal='%s'\n",
        visibleIndex,
        preview.bodyPaletteName.c_str(),
        preview.headPaletteName.c_str());

    LOG_SELECT_CHAR("[SelectChar] preview slot=%d job=%d sex=%d head=%d act='%s' spr='%s' headAct='%s' headSpr='%s' imf='%s' bodyPal='%s' headPal='%s' accBtmAct='%s' accMidAct='%s' accTopAct='%s'\n",
        visibleIndex,
        info.job,
        sex,
        head,
        preview.actName[0].c_str(),
        preview.sprName[0].c_str(),
        preview.actName[1].c_str(),
        preview.sprName[1].c_str(),
        preview.imfName.c_str(),
        preview.bodyPaletteName.c_str(),
        preview.headPaletteName.c_str(),
        preview.actName[2].c_str(),
        preview.actName[3].c_str(),
        preview.actName[4].c_str());
}

void UISelectCharWnd::RebuildVisiblePreviews()
{
    std::lock_guard<std::mutex> lock(m_previewMutex);
    LOG_SELECT_CHAR("[SelectChar] RebuildVisiblePreviews start selectedSlot=%d page=%d\n", m_selectedSlot, m_page);
    for (PreviewState& preview : m_visiblePreviews) {
        preview = PreviewState{};
    }

    CHARACTER_INFO* chars = GetCharacters();
    if (!chars) {
        LOG_SELECT_CHAR("[SelectChar] RebuildVisiblePreviews no character array\n");
        return;
    }

    const int baseSlot = GetVisibleSlotStart();
    LOG_SELECT_CHAR("[SelectChar] RebuildVisiblePreviews baseSlot=%d\n", baseSlot);
    for (int visibleIndex = 0; visibleIndex < kVisibleSlotsPerPage; ++visibleIndex) {
        const int slotNumber = baseSlot + visibleIndex;
        const int charIndex = FindCharacterIndexForSlot(slotNumber);
        LOG_SELECT_CHAR("[SelectChar] RebuildVisiblePreviews visibleIndex=%d slot=%d charIndex=%d\n",
            visibleIndex,
            slotNumber,
            charIndex);
        if (charIndex >= 0) {
            BuildPreviewForSlot(visibleIndex, chars[charIndex]);
        }
    }
    LOG_SELECT_CHAR("[SelectChar] RebuildVisiblePreviews finished\n");
}

void UISelectCharWnd::DrawPreview(HDC hdc, const PreviewState& preview) const
{
    if (!preview.valid) {
        return;
    }

    CharacterReadAhead layers{&preview.sprName[0], &preview.sprName[1], &preview.sprName[2], &preview.sprName[3], &preview.sprName[4]};
    DrawPreviewLayer(hdc, preview, 0);
    DrawPreviewLayer(hdc, preview, 1);
    DrawPreviewAccessoryMotion(hdc, preview, preview.actName[2], preview.sprName[2]);
    DrawPreviewAccessoryMotion(hdc, preview, preview.actName[3], preview.sprName[3]);
    DrawPreviewAccessoryMotion(hdc, preview, preview.actName[4], preview.sprName[4]);
}

#if RO_ENABLE_QT6_UI
void UISelectCharWnd::DrawQtPreviews(QImage* image)
{
    LOG_SELECT_CHAR("[SelectChar] DrawQtPreviews this=%p image=%p\n", this, image);
    if (!image || image->isNull()) {
        return;
    }

    std::array<PreviewState, kVisibleSlotsPerPage> previews;
    {
        std::lock_guard<std::mutex> lock(m_previewMutex);
        previews = m_visiblePreviews;
    }
    LOG_SELECT_CHAR("[SelectChar] DrawQtPreviews using cached previews width=%d height=%d selectedSlot=%d page=%d\n",
        image->width(),
        image->height(),
        m_selectedSlot,
        m_page);

    // Overlap cold layers across slots. Duplicate paths share one read.
    AssetReadAhead batch(18);
    const auto stage = [&](const std::string& path) {
        if (!path.empty() && !g_resMgr.IsLoaded(path.c_str())) batch.request(path);
    };
    // Stage in consumption order so accessory sprites cannot crowd the
    // body actions out of the queue. Overlap reads with clearing the canvas.
    for (const PreviewState& preview : previews) {
        for (size_t i = 0; i < std::size(preview.sprName); ++i) {
            stage(preview.actName[i]);
            stage(preview.sprName[i]);
            if (i == 0) stage(preview.imfName);
        }
    }
    std::vector<unsigned int> overlayPixels(
        static_cast<size_t>(image->width()) * static_cast<size_t>(image->height()),
        0u);
    if (overlayPixels.empty()) {
        return;
    }

    for (const PreviewState& preview : previews) {
        DrawPreviewLayerToArgb(overlayPixels.data(), image->width(), image->height(), preview, 0);
        DrawPreviewLayerToArgb(overlayPixels.data(), image->width(), image->height(), preview, 1);
        DrawPreviewAccessoryMotionToArgb(overlayPixels.data(), image->width(), image->height(), preview, preview.actName[2], preview.sprName[2]);
        DrawPreviewAccessoryMotionToArgb(overlayPixels.data(), image->width(), image->height(), preview, preview.actName[3], preview.sprName[3]);
        DrawPreviewAccessoryMotionToArgb(overlayPixels.data(), image->width(), image->height(), preview, preview.actName[4], preview.sprName[4]);
    }

    const QImage overlay(
        reinterpret_cast<const uchar*>(overlayPixels.data()),
        image->width(),
        image->height(),
        image->width() * static_cast<int>(sizeof(unsigned int)),
        QImage::Format_ARGB32);
    QPainter painter(image);
    painter.drawImage(0, 0, overlay);
    LOG_SELECT_CHAR("[SelectChar] DrawQtPreviews finished\n");
}
#endif

int UISelectCharWnd::HitSlot(int x, int y) const
{
    for (int offset = 0; offset < kVisibleSlotsPerPage; ++offset) {
        const RECT rc = MakeRect(
            m_x + kSlotLeft + offset * (kSlotWidth + kSlotGap),
            m_y + kSlotTop,
            kSlotWidth,
            kSlotHeight);
        if (PointInRectXY(rc, x, y)) {
            return GetVisibleSlotStart() + offset;
        }
    }
    return -1;
}

bool UISelectCharWnd::HitPrevPageButton(int x, int y) const
{
    if (IsQtUiRuntimeEnabled()) return PointInRectXY(QtPageRect(m_x, m_y, false), x, y);
    const RECT rc = MakeRect(
        m_x + kPageButtonXPrev,
        m_y + kPageButtonY,
        PageButtonWidthFor(m_pagePrevBmp),
        PageButtonHeightFor(m_pagePrevBmp));
    return PointInRectXY(rc, x, y);
}

bool UISelectCharWnd::HitNextPageButton(int x, int y) const
{
    if (IsQtUiRuntimeEnabled()) return PointInRectXY(QtPageRect(m_x, m_y, true), x, y);
    const RECT rc = MakeRect(
        m_x + kPageButtonXNext,
        m_y + kPageButtonY,
        PageButtonWidthFor(m_pageNextBmp),
        PageButtonHeightFor(m_pageNextBmp));
    return PointInRectXY(rc, x, y);
}

void UISelectCharWnd::OnLBtnUp(int x, int y)
{
    // The right arrow sits on the third slot. Ref gives the child button the
    // click, so the page control is tested before the slot.
    if (GetPageCount() > 1 && HitPrevPageButton(x, y)) {
        PlayUiButtonSound();
        ChangePage(-1);
        return;
    }
    if (GetPageCount() > 1 && HitNextPageButton(x, y)) {
        PlayUiButtonSound();
        ChangePage(1);
        return;
    }

    const int slot = HitSlot(x, y);
    if (slot >= 0) {
        SetSelectedSlot(slot);
    }
}

msgresult_t UISelectCharWnd::SendMsg(UIWindow* sender, int msg, msgparam_t wparam, msgparam_t lparam, msgparam_t extra)
{
    (void)sender;
    (void)lparam;
    (void)extra;

    if (msg != 6) {
        return 0;
    }
    if (m_moveSourceGid) {
        switch (wparam) {
        case 119:
            m_moveSourceGid = 0;
            m_moveSourceSlot = -1;
            g_windowMgr.SetLoginStatus("Character slot move canceled.");
            return 1;
        case 118: case 137: case 145: case 218:
            return 1;
        }
    }

    switch (wparam) {
    case 118:
        PlayUiButtonSound();
        ActivateSelectedSlot();
        return 1;

    case 119:
        PlayUiButtonSound();
        return g_modeMgr.SendMsg(CLoginMode::LoginMsg_ReturnToLogin, 0, 0, 0);

    case 137:
        PlayUiButtonSound();
        ActivateCreate();
        return 1;

    case 145:
        PlayUiButtonSound();
        ActivateDelete();
        return 1;

    case 218:
        PlayUiButtonSound();
        g_windowMgr.SetLoginStatus("Character service billing is not implemented in this rebuild.");
        return 1;

    default:
        return 0;
    }
}

void UISelectCharWnd::OnKeyDown(int virtualKey)
{
    switch (virtualKey) {
    case VK_F5:
        if (!m_moveSourceGid) g_modeMgr.SendMsg(CLoginMode::LoginMsg_RefreshCharacterRoster, 0, 0, 0);
        break;
    case 'M':
        BeginSlotMove();
        break;
    case 'R':
        if (!m_moveSourceGid) {
            g_modeMgr.SendMsg(CLoginMode::LoginMsg_RenameCharacter, FindCharacterIndexForSlot(m_selectedSlot), 0, 0);
        }
        break;
    case VK_LEFT:
        MoveSelection(-1);
        break;
    case VK_RIGHT:
        MoveSelection(1);
        break;
    case VK_PRIOR:
        ChangePage(-1);
        break;
    case VK_NEXT:
        ChangePage(1);
        break;
    case VK_RETURN:
        if (m_moveSourceGid) ConfirmSlotMove();
        else SendMsg(nullptr, 6, 118, 0, 0);
        break;
    case VK_DELETE:
        SendMsg(nullptr, 6, 145, 0, 0);
        break;
    case VK_ESCAPE:
        SendMsg(nullptr, 6, 119, 0, 0);
        break;
    default:
        break;
    }
}

void UISelectCharWnd::OnDraw()
{
    if (!g_hMainWnd || m_show == 0) {
        return;
    }

    EnsureResourceCache();

    RECT rcClient{};
    GetClientRect(g_hMainWnd, &rcClient);
    const int clientW = rcClient.right - rcClient.left;
    const int clientH = rcClient.bottom - rcClient.top;
    if (clientW > 0 && clientH > 0) {
        OnCreate(clientW, clientH);
    }

    ClampSelection();
    UpdateActionButtons();
    RebuildVisiblePreviews();

    std::array<PreviewState, kVisibleSlotsPerPage> previews;
    {
        std::lock_guard<std::mutex> lock(m_previewMutex);
        previews = m_visiblePreviews;
    }

    if (IsQtUiRuntimeEnabled()) {
        return;
    }

    const bool useCompose = EnsureComposeSurface(clientW, clientH);
    HDC targetDC = nullptr;
    HDC hdc = nullptr;
    if (useCompose) {
        PatBlt(m_composeSurface.GetDC(), 0, 0, clientW, clientH, BLACKNESS);
        g_windowMgr.DrawWallpaperToDC(m_composeSurface.GetDC(), clientW, clientH);
        hdc = m_composeSurface.GetDC();
    } else {
        targetDC = AcquireDrawTarget();
        if (!targetDC) {
            return;
        }
        hdc = targetDC;
        g_windowMgr.DrawWallpaperToDC(hdc, clientW, clientH);
    }

    const RECT panel = MakeRect(m_x, m_y, m_w, m_h);
    if (m_backgroundBmp.IsValid()) {
        DrawBitmapPixelsStretched(hdc, m_backgroundBmp, panel);
    } else {
        FillRectColor(hdc, panel, RGB(255, 255, 255));
        DrawRectFrame(hdc, panel, RGB(78, 58, 41));
    }

    SetBkMode(hdc, TRANSPARENT);
    SetTextColor(hdc, RGB(94, 56, 38));

    if (GetPageCount() > 1) {
        const RECT prevRc = MakeRect(
            m_x + kPageButtonXPrev,
            m_y + kPageButtonY,
            PageButtonWidthFor(m_pagePrevBmp),
            PageButtonHeightFor(m_pagePrevBmp));
        const RECT nextRc = MakeRect(
            m_x + kPageButtonXNext,
            m_y + kPageButtonY,
            PageButtonWidthFor(m_pageNextBmp),
            PageButtonHeightFor(m_pageNextBmp));
        if (m_pagePrevBmp.IsValid()) {
            DrawBitmapPixelsOverlay(hdc, m_pagePrevBmp, prevRc);
        }
        if (m_pageNextBmp.IsValid()) {
            DrawBitmapPixelsOverlay(hdc, m_pageNextBmp, nextRc);
        }
    }

    CHARACTER_INFO* chars = GetCharacters();
    const int baseSlot = GetVisibleSlotStart();

    for (int offset = 0; offset < kVisibleSlotsPerPage; ++offset) {
        const int slotNumber = baseSlot + offset;
        const RECT slotRect = MakeRect(
            m_x + kSlotLeft + offset * (kSlotWidth + kSlotGap),
            m_y + kSlotTop,
            kSlotWidth,
            kSlotHeight);
        if (slotNumber == m_selectedSlot && m_slotSelectedBmp.IsValid()) {
            DrawBitmapPixelsOverlay(hdc, m_slotSelectedBmp, MakeBitmapRectAtSlotOrigin(m_slotSelectedBmp, slotRect));
        }
    }

    for (int offset = 0; offset < kVisibleSlotsPerPage; ++offset) {
        DrawPreview(hdc, previews[offset]);
    }

    const int selectedIndex = FindCharacterIndexForSlot(m_selectedSlot);
    if (selectedIndex >= 0 && chars) {
        const CHARACTER_INFO& info = chars[selectedIndex];
        char nameBuf[25];
        CopyCharacterName(info, nameBuf);
        char line[64];
        auto drawLabel = [&](int rx, int ry, const char* text) {
            RECT rc = MakeRect(m_x + rx, m_y + ry, 140, 14);
#if RO_ENABLE_QT6_UI
            DrawSelectCharText(hdc, rc, text, RGB(80, 50, 30), DT_LEFT | DT_VCENTER | DT_SINGLELINE);
#else
            DrawTextA(hdc, text, -1, &rc, DT_LEFT | DT_VCENTER | DT_SINGLELINE);
#endif
        };

        SetTextColor(hdc, RGB(80, 50, 30));
        drawLabel(69, 206, nameBuf);
        drawLabel(69, 222, ResolveJobName(info.job));
        std::snprintf(line, sizeof(line), "%d", info.level);
        drawLabel(69, 238, line);
        std::snprintf(line, sizeof(line), "%u", info.exp);
        drawLabel(69, 254, line);
        std::snprintf(line, sizeof(line), "%d", info.hp);
        drawLabel(69, 270, line);
        std::snprintf(line, sizeof(line), "%d", info.sp);
        drawLabel(69, 286, line);

        std::snprintf(line, sizeof(line), "%d", info.Str); drawLabel(213, 206, line);
        std::snprintf(line, sizeof(line), "%d", info.Agi); drawLabel(213, 222, line);
        std::snprintf(line, sizeof(line), "%d", info.Vit); drawLabel(213, 238, line);
        std::snprintf(line, sizeof(line), "%d", info.Int); drawLabel(213, 254, line);
        std::snprintf(line, sizeof(line), "%d", info.Dex); drawLabel(213, 270, line);
        std::snprintf(line, sizeof(line), "%d", info.Luk); drawLabel(213, 286, line);
        if (const char* message = GetScheduledDeletionText(info.GID); *message) {
            drawLabel(69, 302, message);
        }
    }

    DrawChildrenToHdc(hdc);

    if (useCompose) {
        if (!BlitArgbBitsToDrawTarget(m_composeSurface.GetBits(), clientW, clientH)) {
            return;
        }
    } else {
        ReleaseDrawTarget(targetDC);
    }
}
