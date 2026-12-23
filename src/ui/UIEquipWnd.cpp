#include "res/CharacterReadAhead.h"
#include "core/SettingsIni.h"
#include "UiMetrics.h"
#include "UIEquipWnd.h"

#include "DebugLog.h"
#include "gamemode/GameMode.h"
#include "gamemode/GameModePacket.h"
#include "gamemode/Mode.h"
#include "UIItemWnd.h"
#include "UIShortCutWnd.h"
#include "UIWindowMgr.h"
#include "core/File.h"
#include "item/Item.h"
#include "main/WinMain.h"
#include "qtui/QtUiRuntime.h"
#include "render/DC.h"
#include "render3d/Device.h"
#include "res/ActRes.h"
#include "res/Bitmap.h"
#include "res/ImfRes.h"
#include "res/PaletteRes.h"
#include "res/GameMasterPalette.h"
#include "res/Sprite.h"
#include "res/Texture.h"
#include "session/Session.h"
#include "world/GameActor.h"
#include "world/World.h"

#include <windows.h>

#if RO_ENABLE_QT6_UI
#include "qtui/EquipmentLayoutForQt.h"
#include <QFont>
#include <QFontMetrics>
#include <QTextLayout>
#include <QTextOption>
#include <QImage>
#include <QPainter>
#include <QString>
#endif

#include <algorithm>
#include <array>
#include <cctype>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <list>
#include <string>
#include <vector>

#if RO_PLATFORM_WINDOWS
#pragma comment(lib, "msimg32.lib")
#endif

namespace {

constexpr int kWindowWidth = equipmentLayout::width;
const int kWindowHeight = equipmentLayout::Build().height;
constexpr int kMiniHeight = equipmentLayout::miniHeight;
constexpr int kTitleBarHeight = uiMetrics::titleHeight;
constexpr int kButtonIdBase = 134;
constexpr int kButtonIdClose = 135;
constexpr int kButtonIdMini = 136;
constexpr int kButtonIdRemoveOption = 138;
constexpr int kButtonIdCompact = 145;
constexpr int kButtonIdVisibility = 146;

const char* EquipmentVisibilityLabel()
{
    return g_session.m_showEquipmentToOthers ? "Public gear" : "Private gear";
}
constexpr const char* kUiKorPrefix =
    "texture\\"
    "\xC0\xAF\xC0\xFA\xC0\xCE\xC5\xCD\xC6\xE4\xC0\xCC\xBD\xBA"
    "\\";

constexpr int kSlotIconSize = equipmentLayout::iconSize;

struct EquipSlotDefLocal {
    int wearMask;
    int iconX;
    int iconY;
};

constexpr int kWeaponMask = 0x02;
constexpr int kOffHandMask = 0x20;
constexpr std::array<EquipSlotDefLocal, 11> kEquipSlots = {{
    { 256, 8, 19 },    // head upper
    { 1, 8, 51 },      // head lower
    { 4, 8, 115 },     // garment
    { 8, 8, 147 },     // accessory left
    { 512, 240, 19 },  // head mid
    { 16, 240, 51 },   // armor
    { kOffHandMask, 240, 83 },   // shield
    { 64, 240, 115 },  // shoes
    { 128, 240, 147 }, // accessory right
    { kWeaponMask, 8, 83 },      // weapon
    { 0x8000, 240, 179 }, // ammunition
}};

bool IsLeftEquipSlot(const EquipSlotDefLocal& slot)
{
    return slot.iconX == 8;
}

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

RECT MakeEquipRect(int x, int y, int left, int top, int width, int height)
{
    RECT rect{ x + left, y + top, x + left + width, y + top + height };
    return rect;
}

RECT EquipTitleButton(const UIEquipWnd& panel, int index)
{
    const auto button = equipmentLayout::TitleButton(panel.m_w, panel.IsMiniMode() || panel.IsCompactMode(), index);
    return MakeEquipRect(panel.m_x, panel.m_y, button.x, button.y, button.width, button.height);
}

bool IsPointInRect(const RECT& rect, int x, int y)
{
    return x >= rect.left && x < rect.right && y >= rect.top && y < rect.bottom;
}

bool IsLocalPlayerPushCartEquipped()
{
    const CGameMode* gameMode = g_modeMgr.GetCurrentGameMode();
    constexpr int kPushCartMask = 0x0008 | 0x0080 | 0x0100 | 0x0200 | 0x0400;
    if (gameMode && gameMode->m_world && gameMode->m_world->m_player) {
        if ((gameMode->m_world->m_player->m_effectState & kPushCartMask) != 0) {
            return true;
        }
    }

    return IsKnownLocalCartActive();
}

const char* GetLocalPlayerRemoveOptionLabel()
{
    constexpr int kFalconOption = 0x0010;
    constexpr int kRidingOption = 0x0020;
    const CGameMode* gameMode = g_modeMgr.GetCurrentGameMode();
    const CGameActor* player = gameMode && gameMode->m_world ? gameMode->m_world->m_player : nullptr;
    // CZ_REQ_CARTOFF removes riding/falcon before a cart, matching the server.
    if (player && (player->m_effectState & kRidingOption) != 0) return "Unmount";
    if (player && (player->m_effectState & kFalconOption) != 0) return "Release Falcon";
    if (IsLocalPlayerPushCartEquipped()) return "Remove cart";
    return nullptr;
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

void DrawBitmapPixelsSegmentTransparent(HDC target, const shopui::BitmapPixels& bitmap, const RECT& dst, int srcX, int srcY, int srcW, int srcH)
{
    if (!target || !bitmap.IsValid() || srcW <= 0 || srcH <= 0 || dst.right <= dst.left || dst.bottom <= dst.top) {
        return;
    }
    if (srcX < 0 || srcY < 0 || srcX + srcW > bitmap.width || srcY + srcH > bitmap.height) {
        return;
    }

    std::vector<unsigned int> cropped(static_cast<size_t>(srcW) * static_cast<size_t>(srcH));
    for (int row = 0; row < srcH; ++row) {
        const unsigned int* srcRow = bitmap.pixels.data() + static_cast<size_t>(srcY + row) * static_cast<size_t>(bitmap.width) + static_cast<size_t>(srcX);
        unsigned int* dstRow = cropped.data() + static_cast<size_t>(row) * static_cast<size_t>(srcW);
        std::copy(srcRow, srcRow + srcW, dstRow);
    }

    AlphaBlendArgbToHdc(target,
                        dst.left,
                        dst.top,
                        dst.right - dst.left,
                        dst.bottom - dst.top,
                        cropped.data(),
                        srcW,
                        srcH);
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

#if RO_ENABLE_QT6_UI
QFont BuildEquipWindowFontFromHdc(HDC hdc, const char* fallbackFamily = "MS Sans Serif", int fallbackPixelSize = 13)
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

Qt::Alignment ToQtEquipTextAlignment(UINT format)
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

void DrawEquipWindowTextQt(HDC hdc, const RECT& rect, const std::string& text, COLORREF color, UINT format)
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
    const QFont font = BuildEquipWindowFontFromHdc(hdc);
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
    painter.drawText(QRect(0, 0, width, height), ToQtEquipTextAlignment(format) | Qt::TextSingleLine, label);
    AlphaBlendArgbToHdc(hdc, rect.left, rect.top, width, height, pixels.data(), width, height);
}
#endif

void DrawWindowText(HDC hdc, int x, int y, const std::string& text, COLORREF color, UINT format = DT_LEFT | DT_TOP | DT_SINGLELINE)
{
    if (!hdc || text.empty()) {
        return;
    }

    SetBkMode(hdc, TRANSPARENT);
    SetTextColor(hdc, color);
    RECT rect{ x, y, x + 260, y + 18 };
    HGDIOBJ oldFont = SelectObject(hdc, GetStockObject(DEFAULT_GUI_FONT));
#if RO_ENABLE_QT6_UI
    DrawEquipWindowTextQt(hdc, rect, text, color, format);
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
    DrawEquipWindowTextQt(hdc, drawRect, text, color, format);
#else
    DrawTextA(hdc, text.c_str(), -1, &drawRect, format);
#endif
    SelectObject(hdc, oldFont);
}

bool IsEquipTabType(int itemType)
{
    switch (itemType) {
    case 4:
    case 5:
    case 8:
    case 9:
    case 10:
    case 11:
    case 12:
    case 13:
    case 14:
    case 15:
    case 16:
    case 17:
        return true;
    default:
        return false;
    }
}

bool BuildEquipPreviewPaletteOverride(const std::string& paletteName, std::array<unsigned int, 256>& outPalette)
{
    if (paletteName.empty()) {
        return false;
    }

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

POINT GetEquipPreviewLayerPoint(int layerPriority,
    int resolvedLayer,
    CImfRes* imfRes,
    const CMotion* motion,
    const std::string& bodyActName,
    const std::string& headActName,
    int curAction,
    int bodyMotionIndex,
    int curMotion,
    int headMotionIndex)
{
    POINT point = imfRes->GetPoint(resolvedLayer, curAction, curMotion);
    if (layerPriority != 1 || !motion || motion->attachInfo.empty()) {
        if (layerPriority < 2 || !motion || motion->attachInfo.empty()) {
            return point;
        }
    }

    CActRes* bodyActRes = g_resMgr.GetAs<CActRes>(bodyActName.c_str());
    if (!bodyActRes) {
        return point;
    }

    const CMotion* bodyMotion = bodyActRes->GetMotion(curAction, bodyMotionIndex);
    if (!bodyMotion || bodyMotion->attachInfo.empty()) {
        return point;
    }

    if (layerPriority == 1) {
        ApplyAttachPointDelta(bodyMotion, motion, &point);
        return point;
    }

    CActRes* headActRes = g_resMgr.GetAs<CActRes>(headActName.c_str());
    if (!headActRes) {
        return point;
    }

    const CMotion* headMotion = headActRes->GetMotion(curAction, headMotionIndex);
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

bool DrawEquipPreviewAccessoryMotion(HDC hdc,
    int drawX,
    int drawY,
    int curAction,
    int bodyMotionIndex,
    int headMotionIndex,
    const std::string& bodyActName,
    const std::string& headActName,
    const std::string& accessoryActName,
    const std::string& accessorySprName)
{
    if (accessoryActName.empty() || accessorySprName.empty()) {
        return false;
    }

    CActRes* bodyActRes = g_resMgr.GetAs<CActRes>(bodyActName.c_str());
    CActRes* headActRes = g_resMgr.GetAs<CActRes>(headActName.c_str());
    CActRes* accessoryActRes = g_resMgr.GetAs<CActRes>(accessoryActName.c_str());
    CSprRes* accessorySprRes = g_resMgr.GetAs<CSprRes>(accessorySprName.c_str());
    if (!bodyActRes || !headActRes || !accessoryActRes || !accessorySprRes) {
        return false;
    }

    const CMotion* bodyMotion = bodyActRes->GetMotion(curAction, bodyMotionIndex);
    const CMotion* headMotion = headActRes->GetMotion(curAction, headMotionIndex);
    const CMotion* accessoryMotion = accessoryActRes->GetMotion(curAction, headMotionIndex);
    if (!accessoryMotion) {
        accessoryMotion = accessoryActRes->GetMotion(curAction, 0);
    }
    if (!bodyMotion || !headMotion || !accessoryMotion) {
        return false;
    }

    POINT point{};
    ApplyAttachPointDelta(bodyMotion, headMotion, &point);
    ApplyAttachPointDelta(headMotion, accessoryMotion, &point);
    return DrawActMotionToHdc(hdc, drawX + point.x, drawY + point.y, accessorySprRes, accessoryMotion, accessorySprRes->m_pal);
}

bool DrawEquipPreviewLayer(HDC hdc,
    int drawX,
    int drawY,
    int layerIndex,
    int curAction,
    int curMotion,
    const std::string& actName,
    const std::string& sprName,
    const std::string& imfName,
    const std::string& bodyActName,
    const std::string& headActName,
    int bodyMotionIndex,
    int headMotionIndex,
    const std::string& paletteName)
{
    CActRes* actRes = g_resMgr.GetAs<CActRes>(actName.c_str());
    CSprRes* sprRes = g_resMgr.GetAs<CSprRes>(sprName.c_str());
    CImfRes* imfRes = g_resMgr.GetAs<CImfRes>(imfName.c_str());
    if (!actRes || !sprRes || !imfRes) {
        return false;
    }

    int resolvedLayer = imfRes->GetLayer(layerIndex, curAction, curMotion);
    if (resolvedLayer < 0) {
        resolvedLayer = layerIndex;
    }

    const CMotion* motion = actRes->GetMotion(curAction, curMotion);
    if (!motion || resolvedLayer >= static_cast<int>(motion->sprClips.size())) {
        return false;
    }

    const POINT point = GetEquipPreviewLayerPoint(layerIndex,
        resolvedLayer,
        imfRes,
        motion,
        bodyActName,
        headActName,
        curAction,
        bodyMotionIndex,
        curMotion,
        headMotionIndex);

    std::array<unsigned int, 256> paletteOverride{};
    unsigned int* palette = sprRes->m_pal;
    if (!paletteName.empty() && BuildEquipPreviewPaletteOverride(paletteName, paletteOverride)) {
        palette = paletteOverride.data();
    }

    CMotion singleLayerMotion{};
    singleLayerMotion.sprClips.push_back(motion->sprClips[resolvedLayer]);
    return DrawActMotionToHdc(hdc, drawX + point.x, drawY + point.y, sprRes, &singleLayerMotion, palette);
}

#if RO_ENABLE_QT6_UI
bool DrawEquipPreviewAccessoryMotionToArgb(unsigned int* pixels,
    int width,
    int height,
    int drawX,
    int drawY,
    int curAction,
    int bodyMotionIndex,
    int headMotionIndex,
    const std::string& bodyActName,
    const std::string& headActName,
    const std::string& accessoryActName,
    const std::string& accessorySprName)
{
    if (!pixels || width <= 0 || height <= 0 || accessoryActName.empty() || accessorySprName.empty()) {
        return false;
    }

    CActRes* bodyActRes = g_resMgr.GetAs<CActRes>(bodyActName.c_str());
    CActRes* headActRes = g_resMgr.GetAs<CActRes>(headActName.c_str());
    CActRes* accessoryActRes = g_resMgr.GetAs<CActRes>(accessoryActName.c_str());
    CSprRes* accessorySprRes = g_resMgr.GetAs<CSprRes>(accessorySprName.c_str());
    if (!bodyActRes || !headActRes || !accessoryActRes || !accessorySprRes) {
        return false;
    }

    const CMotion* bodyMotion = bodyActRes->GetMotion(curAction, bodyMotionIndex);
    const CMotion* headMotion = headActRes->GetMotion(curAction, headMotionIndex);
    const CMotion* accessoryMotion = accessoryActRes->GetMotion(curAction, headMotionIndex);
    if (!accessoryMotion) {
        accessoryMotion = accessoryActRes->GetMotion(curAction, 0);
    }
    if (!bodyMotion || !headMotion || !accessoryMotion) {
        return false;
    }

    POINT point{};
    ApplyAttachPointDelta(bodyMotion, headMotion, &point);
    ApplyAttachPointDelta(headMotion, accessoryMotion, &point);
    return DrawActMotionToArgb(pixels, width, height, drawX + point.x, drawY + point.y, accessorySprRes, accessoryMotion, accessorySprRes->m_pal);
}

bool DrawEquipPreviewLayerToArgb(unsigned int* pixels,
    int width,
    int height,
    int drawX,
    int drawY,
    int layerIndex,
    int curAction,
    int curMotion,
    const std::string& actName,
    const std::string& sprName,
    const std::string& imfName,
    const std::string& bodyActName,
    const std::string& headActName,
    int bodyMotionIndex,
    int headMotionIndex,
    const std::string& paletteName,
    bool gameMasterBody = false)
{
    if (!pixels || width <= 0 || height <= 0) {
        return false;
    }

    CActRes* actRes = g_resMgr.GetAs<CActRes>(actName.c_str());
    CSprRes* sprRes = g_resMgr.GetAs<CSprRes>(sprName.c_str());
    CImfRes* imfRes = g_resMgr.GetAs<CImfRes>(imfName.c_str());
    if (!actRes || !sprRes || !imfRes) {
        return false;
    }

    int resolvedLayer = imfRes->GetLayer(layerIndex, curAction, curMotion);
    if (resolvedLayer < 0) {
        resolvedLayer = layerIndex;
    }

    const CMotion* motion = actRes->GetMotion(curAction, curMotion);
    if (!motion || resolvedLayer >= static_cast<int>(motion->sprClips.size())) {
        return false;
    }

    const POINT point = GetEquipPreviewLayerPoint(layerIndex,
        resolvedLayer,
        imfRes,
        motion,
        bodyActName,
        headActName,
        curAction,
        bodyMotionIndex,
        curMotion,
        headMotionIndex);

    std::array<unsigned int, 256> paletteOverride{};
    unsigned int* palette = sprRes->m_pal;
    if (!paletteName.empty() && BuildEquipPreviewPaletteOverride(paletteName, paletteOverride)) {
        if (gameMasterBody) AdaptGameMasterPalette(sprRes->m_pal, paletteOverride);
        palette = paletteOverride.data();
    }

    CMotion singleLayerMotion{};
    singleLayerMotion.sprClips.push_back(motion->sprClips[resolvedLayer]);
    return DrawActMotionToArgb(pixels, width, height, drawX + point.x, drawY + point.y, sprRes, &singleLayerMotion, palette);
}

bool FindOpaqueBounds(const unsigned int* pixels, int width, int height, RECT* outBounds);

bool DrawEquipPreviewPlayerSpriteToArgb(unsigned int* pixels, int width, int height, int drawX, int drawY, const equipmentLayout::Appearance& look, RECT& stance,
                                        int direction, bool headOnly)
{
    if (!pixels || width <= 0 || height <= 0) {
        return false;
    }

    char bodyAct[260] = {};
    char bodySpr[260] = {};
    char headAct[260] = {};
    char headSpr[260] = {};
    char accessoryBottomAct[260] = {};
    char accessoryBottomSpr[260] = {};
    char accessoryMidAct[260] = {};
    char accessoryMidSpr[260] = {};
    char accessoryTopAct[260] = {};
    char accessoryTopSpr[260] = {};
    char imfName[260] = {};
    char bodyPalette[260] = {};
    char headPalette[260] = {};

    const int sex = look.sex;
    int head = look.hair;
    const int curAction = direction;
    const int curMotion = 0;

    const std::string bodyActName = g_session.GetJobActName(look.job, sex, bodyAct);
    const std::string bodySprName = g_session.GetJobSprName(look.job, sex, bodySpr);
    const std::string headActName = g_session.GetHeadActName(look.job, &head, sex, headAct);
    const std::string headSprName = g_session.GetHeadSprName(look.job, &head, sex, headSpr);
    const std::string accessoryBottomActName = g_session.GetAccessoryActName(look.job, &head, sex, look.lower, accessoryBottomAct);
    const std::string accessoryBottomSprName = g_session.GetAccessorySprName(look.job, &head, sex, look.lower, accessoryBottomSpr);
    const std::string accessoryMidActName = g_session.GetAccessoryActName(look.job, &head, sex, look.middle, accessoryMidAct);
    const std::string accessoryMidSprName = g_session.GetAccessorySprName(look.job, &head, sex, look.middle, accessoryMidSpr);
    const std::string accessoryTopActName = g_session.GetAccessoryActName(look.job, &head, sex, look.upper, accessoryTopAct);
    const std::string accessoryTopSprName = g_session.GetAccessorySprName(look.job, &head, sex, look.upper, accessoryTopSpr);
    CharacterReadAhead layers{&bodySprName, &headSprName, &accessoryBottomSprName,
        &accessoryMidSprName, &accessoryTopSprName};
    const std::string imfPath = g_session.GetImfName(look.job, head, sex, imfName);
    const std::string bodyPaletteName = look.clothesColor > 0
        ? g_session.GetBodyPaletteName(look.job, sex, look.clothesColor, bodyPalette)
        : std::string();
    const std::string headPaletteName = look.hairColor > 0
        ? g_session.GetHeadPaletteName(head, look.job, sex, look.hairColor, headPalette)
        : std::string();

    bool drew = false;
    if (!headOnly) drew |= DrawEquipPreviewLayerToArgb(pixels, width, height, drawX, drawY, 0, curAction, curMotion, bodyActName, bodySprName, imfPath, bodyActName, headActName, curMotion, curMotion, bodyPaletteName, look.job == JT_G_MASTER);
    drew |= DrawEquipPreviewLayerToArgb(pixels, width, height, drawX, drawY, 1, curAction, curMotion, headActName, headSprName, imfPath, bodyActName, headActName, curMotion, curMotion, headPaletteName);
    // Measure the pose before adding any headgear. Even dangling or
    // asymmetric accessories must not move the boots on the platform.
    RECT pose{};
    if (drew && FindOpaqueBounds(pixels, width, height, &pose)) {
        const int band = (std::min)(int(pose.bottom), 16);
        FindOpaqueBounds(pixels + (pose.bottom - band) * width, width, band, &stance);
        stance.bottom = pose.bottom;
    }
    if (!accessoryBottomActName.empty() && !accessoryBottomSprName.empty()) {
        drew |= DrawEquipPreviewAccessoryMotionToArgb(pixels, width, height, drawX, drawY, curAction, curMotion, curMotion, bodyActName, headActName, accessoryBottomActName, accessoryBottomSprName);
    }
    if (!accessoryMidActName.empty() && !accessoryMidSprName.empty()) {
        drew |= DrawEquipPreviewAccessoryMotionToArgb(pixels, width, height, drawX, drawY, curAction, curMotion, curMotion, bodyActName, headActName, accessoryMidActName, accessoryMidSprName);
    }
    if (!accessoryTopActName.empty() && !accessoryTopSprName.empty()) {
        drew |= DrawEquipPreviewAccessoryMotionToArgb(pixels, width, height, drawX, drawY, curAction, curMotion, curMotion, bodyActName, headActName, accessoryTopActName, accessoryTopSprName);
    }
    return drew;
}
#endif

bool DrawEquipPreviewPlayerSprite(HDC hdc, int drawX, int drawY)
{
    char bodyAct[260] = {};
    char bodySpr[260] = {};
    char headAct[260] = {};
    char headSpr[260] = {};
    char accessoryBottomAct[260] = {};
    char accessoryBottomSpr[260] = {};
    char accessoryMidAct[260] = {};
    char accessoryMidSpr[260] = {};
    char accessoryTopAct[260] = {};
    char accessoryTopSpr[260] = {};
    char imfName[260] = {};
    char bodyPalette[260] = {};
    char headPalette[260] = {};

    const int sex = g_session.GetSex();
    int head = g_session.m_playerHead;
    const int curAction = 0;
    const int curMotion = 0;

    const std::string bodyActName = g_session.GetJobActName(g_session.m_playerJob, sex, bodyAct);
    const std::string bodySprName = g_session.GetJobSprName(g_session.m_playerJob, sex, bodySpr);
    const std::string headActName = g_session.GetHeadActName(g_session.m_playerJob, &head, sex, headAct);
    const std::string headSprName = g_session.GetHeadSprName(g_session.m_playerJob, &head, sex, headSpr);
    const std::string accessoryBottomActName = g_session.GetAccessoryActName(g_session.m_playerJob, &head, sex, g_session.m_playerAccessory, accessoryBottomAct);
    const std::string accessoryBottomSprName = g_session.GetAccessorySprName(g_session.m_playerJob, &head, sex, g_session.m_playerAccessory, accessoryBottomSpr);
    const std::string accessoryMidActName = g_session.GetAccessoryActName(g_session.m_playerJob, &head, sex, g_session.m_playerAccessory3, accessoryMidAct);
    const std::string accessoryMidSprName = g_session.GetAccessorySprName(g_session.m_playerJob, &head, sex, g_session.m_playerAccessory3, accessoryMidSpr);
    const std::string accessoryTopActName = g_session.GetAccessoryActName(g_session.m_playerJob, &head, sex, g_session.m_playerAccessory2, accessoryTopAct);
    const std::string accessoryTopSprName = g_session.GetAccessorySprName(g_session.m_playerJob, &head, sex, g_session.m_playerAccessory2, accessoryTopSpr);
    CharacterReadAhead layers{&bodySprName, &headSprName, &accessoryBottomSprName,
        &accessoryMidSprName, &accessoryTopSprName};
    const std::string imfPath = g_session.GetImfName(g_session.m_playerJob, head, sex, imfName);
    const std::string bodyPaletteName = g_session.m_playerBodyPalette > 0
        ? g_session.GetBodyPaletteName(g_session.m_playerJob, sex, g_session.m_playerBodyPalette, bodyPalette)
        : std::string();
    const std::string headPaletteName = g_session.m_playerHeadPalette > 0
        ? g_session.GetHeadPaletteName(head, g_session.m_playerJob, sex, g_session.m_playerHeadPalette, headPalette)
        : std::string();

    bool drew = false;
    drew |= DrawEquipPreviewLayer(hdc, drawX, drawY, 0, curAction, curMotion, bodyActName, bodySprName, imfPath, bodyActName, headActName, curMotion, curMotion, bodyPaletteName);
    drew |= DrawEquipPreviewLayer(hdc, drawX, drawY, 1, curAction, curMotion, headActName, headSprName, imfPath, bodyActName, headActName, curMotion, curMotion, headPaletteName);
    if (!accessoryBottomActName.empty() && !accessoryBottomSprName.empty()) {
        drew |= DrawEquipPreviewAccessoryMotion(hdc, drawX, drawY, curAction, curMotion, curMotion, bodyActName, headActName, accessoryBottomActName, accessoryBottomSprName);
    }
    if (!accessoryMidActName.empty() && !accessoryMidSprName.empty()) {
        drew |= DrawEquipPreviewAccessoryMotion(hdc, drawX, drawY, curAction, curMotion, curMotion, bodyActName, headActName, accessoryMidActName, accessoryMidSprName);
    }
    if (!accessoryTopActName.empty() && !accessoryTopSprName.empty()) {
        drew |= DrawEquipPreviewAccessoryMotion(hdc, drawX, drawY, curAction, curMotion, curMotion, bodyActName, headActName, accessoryTopActName, accessoryTopSprName);
    }
    return drew;
}

bool FindOpaqueBounds(const unsigned int* pixels, int width, int height, RECT* outBounds)
{
    if (!pixels || width <= 0 || height <= 0 || !outBounds) {
        return false;
    }

    int minX = width;
    int minY = height;
    int maxX = -1;
    int maxY = -1;
    // Only the two outside opaque pixels of each row affect the crop.
    for (int y = 0; y < height; ++y) {
        const auto* row = pixels + static_cast<size_t>(y) * width;
        int left = 0;
        while (left < width && !(row[left] & 0xff000000u)) ++left;
        if (left == width) continue;
        int right = width - 1;
        while (right > left && !(row[right] & 0xff000000u)) --right;
        minX = (std::min)(minX, left);
        maxX = (std::max)(maxX, right);
        if (maxY < 0) minY = y;
        maxY = y;
    }

    if (maxX < minX || maxY < minY) {
        return false;
    }

    outBounds->left = minX;
    outBounds->top = minY;
    outBounds->right = maxX + 1;
    outBounds->bottom = maxY + 1;
    return true;
}

bool DrawEquipPreviewPlayerSpriteFitted(HDC hdc, const RECT& previewArea)
{
    if (!hdc || previewArea.right <= previewArea.left || previewArea.bottom <= previewArea.top) {
        return false;
    }

    constexpr int kComposeWidth = 160;
    constexpr int kComposeHeight = 260;
    constexpr int kComposeAnchorBottomPadding = 84;
    constexpr float kPreviewScaleBoost = 1.02f;
    constexpr int kPreviewSidePadding = 2;
    constexpr int kPreviewTopPadding = 4;
    constexpr int kPreviewBottomPadding = 14;

    ArgbDibSurface composeSurface;
    if (!composeSurface.EnsureSize(kComposeWidth, kComposeHeight)) {
        return false;
    }

    std::memset(composeSurface.GetBits(), 0, static_cast<size_t>(kComposeWidth) * static_cast<size_t>(kComposeHeight) * sizeof(unsigned int));

    const bool drew = DrawEquipPreviewPlayerSprite(
        composeSurface.GetDC(),
        kComposeWidth / 2,
        kComposeHeight - kComposeAnchorBottomPadding);
    RECT srcBounds{};
    const bool hasBounds = FindOpaqueBounds(static_cast<const unsigned int*>(composeSurface.GetBits()), kComposeWidth, kComposeHeight, &srcBounds);

    if (drew && hasBounds) {
        const int srcW = srcBounds.right - srcBounds.left;
        const int srcH = srcBounds.bottom - srcBounds.top;
        const int areaW = previewArea.right - previewArea.left;
        const int areaH = previewArea.bottom - previewArea.top;
        const int fitAreaLeft = previewArea.left + kPreviewSidePadding;
        const int fitAreaTop = previewArea.top + kPreviewTopPadding;
        const int fitAreaRight = previewArea.right - kPreviewSidePadding;
        const int fitAreaBottom = previewArea.bottom - kPreviewBottomPadding;
        const int fitAreaW = (std::max)(1, fitAreaRight - fitAreaLeft);
        const int fitAreaH = (std::max)(1, fitAreaBottom - fitAreaTop);

        int drawW = srcW;
        int drawH = srcH;
        if (drawW > fitAreaW || drawH > fitAreaH) {
            const float scaleX = static_cast<float>(fitAreaW) / static_cast<float>((std::max)(1, srcW));
            const float scaleY = static_cast<float>(fitAreaH) / static_cast<float>((std::max)(1, srcH));
            const float scale = (std::min)(scaleX, scaleY);
            drawW = (std::max)(1, static_cast<int>(static_cast<float>(srcW) * scale));
            drawH = (std::max)(1, static_cast<int>(static_cast<float>(srcH) * scale));
        }

        drawW = (std::min)(fitAreaW, (std::max)(1, static_cast<int>(static_cast<float>(drawW) * kPreviewScaleBoost)));
        drawH = (std::min)(fitAreaH, (std::max)(1, static_cast<int>(static_cast<float>(drawH) * kPreviewScaleBoost)));

        const int dstX = fitAreaLeft + (fitAreaW - drawW) / 2;
        const int dstY = fitAreaTop;

        if (drawW == srcW && drawH == srcH) {
            AlphaBlendArgbToHdc(hdc,
                dstX,
                dstY,
                drawW,
                drawH,
                static_cast<const unsigned int*>(composeSurface.GetBits()),
                kComposeWidth,
                kComposeHeight,
                srcBounds.left,
                srcBounds.top,
                srcW,
                srcH);
        } else {
            ArgbDibSurface scaledSurface;
            if (!scaledSurface.EnsureSize(drawW, drawH)) {
                return false;
            }

            std::memset(
                scaledSurface.GetBits(),
                0,
                static_cast<size_t>(drawW) * static_cast<size_t>(drawH) * sizeof(unsigned int));

            StretchArgbToHdc(scaledSurface.GetDC(),
                0,
                0,
                drawW,
                drawH,
                static_cast<const unsigned int*>(composeSurface.GetBits()),
                kComposeWidth,
                kComposeHeight,
                srcBounds.left,
                srcBounds.top,
                srcW,
                srcH);

            AlphaBlendArgbToHdc(hdc,
                dstX,
                dstY,
                drawW,
                drawH,
                static_cast<const unsigned int*>(scaledSurface.GetBits()),
                drawW,
                drawH,
                0,
                0,
                drawW,
                drawH);
        }
    }

    return drew && hasBounds;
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
        "skin\\default\\",
        "skin\\default\\item\\",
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

UIEquipWnd::UIEquipWnd()
    : m_controlsCreated(false),
      m_fullHeight(kWindowHeight),
      m_systemButtons{ nullptr, nullptr, nullptr },
      m_backgroundLeft(),
      m_backgroundMid(),
      m_backgroundRight(),
      m_backgroundFull(),
      m_titleBarLeft(),
      m_titleBarMid(),
      m_titleBarRight(),
    m_hoveredSlot(-1),
      m_dragArmed(false),
      m_dragStartPoint{},
      m_dragItemId(0),
      m_dragItemIndex(0),
      m_dragItemEquipLocation(0),
      m_lastVisualStateToken(0ull),
      m_hasVisualStateToken(false)
{
    Create(kWindowWidth, LoadSettingsIniInt("UIWindows", "EquipWndMini", 0) == 1 ? kMiniHeight : kWindowHeight);
    m_compactMode = LoadSettingsIniInt("UIWindows", "EquipWndCompact", 0) == 1;
    int savedX = 281;
    int savedY = 121;
    if (LoadUiWindowPlacement("EquipWnd", &savedX, &savedY)) {
        g_windowMgr.ClampWindowToClient(&savedX, &savedY, m_w, m_h);
    }
    g_windowMgr.PlaceRestoredFrame(*this, savedX, savedY);
}

UIEquipWnd::~UIEquipWnd()
{
    ReleaseAssets();
}

void UIEquipWnd::SetShow(int show)
{
    UIWindow::SetShow(show);
    if (show == 0) {
        m_hoveredSlot = -1;
        m_visibilityPressed = false;
    }
    if (show != 0) {
        EnsureCreated();
        RefreshLayout();
        LayoutChildren();
    }
}

void UIEquipWnd::Move(int x, int y)
{
    UIWindow::Move(x, y);
    if (m_controlsCreated) {
        LayoutChildren();
    }
}

bool UIEquipWnd::IsUpdateNeed()
{
    if (m_show == 0) {
        return false;
    }
    if (m_isDirty != 0 || !m_hasVisualStateToken) {
        return true;
    }
    return BuildVisualStateToken() != m_lastVisualStateToken;
}

msgresult_t UIEquipWnd::SendMsg(UIWindow* sender, int msg, msgparam_t wparam, msgparam_t lparam, msgparam_t extra)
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
    case kButtonIdCompact:
        m_compactMode = !m_compactMode;
        RefreshLayout();
        StoreInfo();
        Invalidate();
        return 1;
    case kButtonIdRemoveOption:
        return g_modeMgr.SendMsg(CGameMode::GameMsg_RequestCartOff, 0, 0, 0);
    case kButtonIdVisibility:
        return g_modeMgr.SendMsg(270, !g_session.m_showEquipmentToOthers, 0, 0);
    case kButtonIdClose:
        SetShow(0);
        return 1;
    default:
        return 1;
    }
}

void UIEquipWnd::OnCreate(int x, int y)
{
    (void)x;
    (void)y;
    if (m_controlsCreated) {
        return;
    }

    m_controlsCreated = true;
    LoadAssets();

    if (IsQtUiRuntimeEnabled()) {
        m_fullHeight = kWindowHeight;
        Resize(kWindowWidth, IsMiniMode() ? kMiniHeight : m_fullHeight);
        LayoutChildren();
        return;
    }

    if (m_backgroundFull.IsValid()) {
        m_fullHeight = kTitleBarHeight + m_backgroundFull.height;
        Resize(m_backgroundFull.width, m_fullHeight);
    }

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

void UIEquipWnd::OnDestroy()
{
}

void UIEquipWnd::OnDraw()
{
    if (m_show == 0) {
        return;
    }

    EnsureCreated();
    RefreshLayout();
    const std::vector<const ITEM_INFO*> slotItems = BuildSlotAssignments();
    if (m_h > kMiniHeight) {
        for (const ITEM_INFO* item : slotItems) {
            if (!item) {
                continue;
            }
            GetItemIcon(*item);
        }
    }

    if (IsQtUiRuntimeEnabled()) {
        m_lastVisualStateToken = BuildVisualStateToken();
        m_hasVisualStateToken = true;
        m_isDirty = 0;
        return;
    }

    HDC hdc = AcquireDrawTarget();
    if (!hdc) {
        return;
    }

    RECT windowRect{ m_x, m_y, m_x + m_w, m_y + m_h };
    FillRectColor(hdc, windowRect, RGB(255, 255, 255));

    const int bodyTop = m_y + kTitleBarHeight;
    if (m_backgroundFull.IsValid()) {
        RECT bgRect{
            m_x,
            bodyTop,
            m_x + m_backgroundFull.width,
            bodyTop + m_backgroundFull.height
        };
        DrawBitmapPixelsStretched(hdc, m_backgroundFull, bgRect);
    } else {
        RECT bodyRect{ m_x, bodyTop, m_x + m_w, m_y + m_h };
        FillRectColor(hdc, bodyRect, RGB(255, 255, 255));

        for (int yPos = bodyTop; yPos < m_y + m_h; yPos += 8) {
            RECT leftRect{ m_x, yPos, m_x + 20, std::min(yPos + 8, m_y + m_h) };
            RECT rightRect{ m_x + m_w - 20, yPos, m_x + m_w, std::min(yPos + 8, m_y + m_h) };
            DrawBitmapPixelsStretched(hdc, m_backgroundLeft, leftRect);
            DrawBitmapPixelsStretched(hdc, m_backgroundRight, rightRect);
        }
    }

    const RECT titleStrip{ m_x, m_y, m_x + m_w, m_y + kTitleBarHeight };
    if (m_titleBarLeft.IsValid() && m_titleBarMid.IsValid() && m_titleBarRight.IsValid()) {
        const int leftW = (std::max)(0, m_titleBarLeft.width);
        const int rightW = (std::max)(0, m_titleBarRight.width);
        const int midW = (std::max)(0, static_cast<int>(titleStrip.right - titleStrip.left - leftW - rightW));
        if (leftW > 0) {
            RECT dst{ titleStrip.left, titleStrip.top, titleStrip.left + leftW, titleStrip.bottom };
            DrawBitmapPixelsSegmentTransparent(hdc, m_titleBarLeft, dst, 0, 0, leftW, (std::max)(1, m_titleBarLeft.height));
        }
        if (midW > 0) {
            RECT dst{ titleStrip.left + leftW, titleStrip.top, titleStrip.left + leftW + midW, titleStrip.bottom };
            DrawBitmapPixelsSegmentTransparent(hdc, m_titleBarMid, dst, 0, 0, (std::max)(1, m_titleBarMid.width), (std::max)(1, m_titleBarMid.height));
        }
        if (rightW > 0) {
            RECT dst{ titleStrip.right - rightW, titleStrip.top, titleStrip.right, titleStrip.bottom };
            DrawBitmapPixelsSegmentTransparent(hdc, m_titleBarRight, dst, 0, 0, rightW, (std::max)(1, m_titleBarRight.height));
        }
    } else if (m_backgroundMid.IsValid()) {
        DrawBitmapPixelsStretched(hdc, m_backgroundMid, titleStrip);
    }
    DrawWindowText(hdc, m_x + 18, m_y + 3, "Equipment", RGB(255, 255, 255));
    DrawWindowText(hdc, m_x + 17, m_y + 2, "Equipment", RGB(0, 0, 0));

    if (m_h > kMiniHeight) {
        const CGameMode* gameMode = g_modeMgr.GetCurrentGameMode();
        const bool hideDraggedItem = gameMode
            && gameMode->m_dragType == static_cast<int>(DragType::ShortcutItem)
            && gameMode->m_dragInfo.source == static_cast<int>(DragSource::EquipmentWindow)
            && gameMode->m_dragInfo.itemIndex != 0;
        RECT centerPanel{
            m_x + m_layout.preview.x,
            m_y + m_layout.preview.y,
            m_x + m_layout.preview.x + m_layout.preview.width,
            m_y + m_layout.preview.y + m_layout.preview.height
        };

        if (!DrawEquipPreviewPlayerSpriteFitted(hdc, centerPanel)) {
            DrawWindowText(hdc, centerPanel.left + 14, centerPanel.top + 68, "No Preview", RGB(90, 90, 90));
        }

        const auto& visibility = m_layout.visibility;
        const RECT visibilityRect = MakeEquipRect(m_x, m_y, visibility.x, visibility.y, visibility.width, visibility.height);
        FillRectColor(hdc, visibilityRect, RGB(230, 230, 230));
        FrameRectColor(hdc, visibilityRect, RGB(120, 120, 120));
        DrawWindowTextRect(hdc, visibilityRect, EquipmentVisibilityLabel(), RGB(0, 0, 0), DT_CENTER | DT_VCENTER | DT_SINGLELINE);
        if (GetLocalPlayerRemoveOptionLabel()) {
            const RECT removeOptionRect = MakeEquipRect(m_x, m_y, m_layout.removeOption.x, m_layout.removeOption.y, m_layout.removeOption.width, m_layout.removeOption.height);
            FillRectColor(hdc, removeOptionRect, RGB(170, 76, 58));
            FrameRectColor(hdc, removeOptionRect, RGB(88, 34, 26));
            DrawWindowTextRect(hdc, removeOptionRect, GetLocalPlayerRemoveOptionLabel(), RGB(255, 250, 236), DT_CENTER | DT_VCENTER | DT_SINGLELINE);
        }

        for (size_t i = 0; i < kEquipSlots.size(); ++i) {
            const int slotX = m_layout.icons[i].x;
            const int slotY = m_layout.icons[i].y;
            RECT slotRect{
                m_x + slotX,
                m_y + slotY,
                m_x + slotX + kSlotIconSize,
                m_y + slotY + kSlotIconSize
            };
            const ITEM_INFO* drawItem = slotItems[i];
            if (drawItem
                && hideDraggedItem
                && drawItem->m_itemIndex == gameMode->m_dragInfo.itemIndex) {
                drawItem = nullptr;
            }
            if (drawItem) {
                if (const shopui::BitmapPixels* icon = GetItemIcon(*drawItem)) {
                    shopui::DrawBitmapPixelsTransparent(hdc, *icon, slotRect);
                }

                if (!m_compactMode) {
                    const auto& name = m_layout.names[i];
                    const RECT textRect = MakeEquipRect(m_x,m_y,name.x,name.y,name.width,name.height);
                    const std::string itemText = shopui::BuildItemHoverNameText(*drawItem);
                    const UINT textFormat = DT_LEFT | DT_WORDBREAK;
                    DrawWindowTextRect(hdc, textRect, itemText, RGB(0, 0, 0), textFormat);
                }
            }
        }
    }

    DrawChildrenToHdc(hdc);
    ReleaseDrawTarget(hdc);

    m_lastVisualStateToken = BuildVisualStateToken();
    m_hasVisualStateToken = true;
    m_isDirty = 0;
}

void UIEquipWnd::OnLBtnDown(int x, int y)
{
    m_visibilityPressed = false;
    const auto& visibility = m_layout.visibility;
    if (!IsMiniMode() && IsPointInRect(MakeEquipRect(m_x, m_y, visibility.x, visibility.y, visibility.width, visibility.height), x, y)) {
        m_visibilityPressed = true;
        return;
    }
    m_dragArmed = false;
    m_dragItemId = 0;
    m_dragItemIndex = 0;
    m_dragItemEquipLocation = 0;

    if (IsQtUiRuntimeEnabled()) {
        const RECT miniRect = EquipTitleButton(*this, 1);
        const RECT removeOptionRect = MakeEquipRect(m_x, m_y, m_layout.removeOption.x, m_layout.removeOption.y, m_layout.removeOption.width, m_layout.removeOption.height);
        const RECT closeRect = EquipTitleButton(*this, 0);
        const RECT compactRect = EquipTitleButton(*this, 2);
        if (IsPointInRect(miniRect, x, y)
            || (GetLocalPlayerRemoveOptionLabel() && IsPointInRect(removeOptionRect, x, y))
            || (!IsMiniMode() && IsPointInRect(compactRect, x, y))
            || IsPointInRect(closeRect, x, y)) {
            UIWindow::OnLBtnDown(x, y);
            return;
        }
    }

    if (m_h > kMiniHeight && GetLocalPlayerRemoveOptionLabel()
        && IsPointInRect(MakeEquipRect(m_x, m_y, m_layout.removeOption.x, m_layout.removeOption.y, m_layout.removeOption.width, m_layout.removeOption.height), x, y)) {
        return;
    }

    const int titleHeight = IsQtUiRuntimeEnabled() && !IsMiniMode() && !IsCompactMode() ? equipmentLayout::headerHeight : kTitleBarHeight;
    if (y >= m_y && y < m_y + titleHeight) {
        BeginTitleDrag(x, y, titleHeight);
        return;
    }

    if (m_h <= kMiniHeight) {
        return;
    }

    const std::vector<const ITEM_INFO*> slotItems = BuildSlotAssignments();
    for (size_t i = 0; i < kEquipSlots.size(); ++i) {
        const ITEM_INFO* item = slotItems[i];
        if (!item) {
            continue;
        }

        RECT slotRect{
            m_x + m_layout.cards[i].x,
            m_y + m_layout.cards[i].y,
            m_x + m_layout.cards[i].x + m_layout.cards[i].width,
            m_y + m_layout.cards[i].y + m_layout.cards[i].height
        };
        if (x >= slotRect.left && x < slotRect.right && y >= slotRect.top && y < slotRect.bottom) {
            m_dragArmed = true;
            m_dragStartPoint = POINT{ x, y };
            m_dragItemId = item->GetItemId();
            m_dragItemIndex = item->m_itemIndex;
            m_dragItemEquipLocation = item->m_location;
            return;
        }
    }
}

void UIEquipWnd::OnLBtnUp(int x, int y)
{
    if (m_visibilityPressed) {
        m_visibilityPressed = false;
        const auto& visibility = m_layout.visibility;
        if (!IsMiniMode() && IsPointInRect(MakeEquipRect(m_x, m_y, visibility.x, visibility.y, visibility.width, visibility.height), x, y)) {
            SendMsg(this, 6, kButtonIdVisibility, 0, 0);
        }
        return;
    }
    m_dragArmed = false;
    m_dragItemId = 0;
    m_dragItemIndex = 0;
    m_dragItemEquipLocation = 0;

    if (IsQtUiRuntimeEnabled()) {
        const bool wasDragging = m_isDragging != 0;
        UIFrameWnd::OnLBtnUp(x, y);
        if (wasDragging) {
            return;
        }

        const RECT miniRect = EquipTitleButton(*this, 1);
        const RECT removeOptionRect = MakeEquipRect(m_x, m_y, m_layout.removeOption.x, m_layout.removeOption.y, m_layout.removeOption.width, m_layout.removeOption.height);
        const RECT closeRect = EquipTitleButton(*this, 0);
        const RECT compactRect = EquipTitleButton(*this, 2);

        if (!IsMiniMode() && IsPointInRect(compactRect, x, y)) {
            SendMsg(this, 6, kButtonIdCompact, 0, 0);
            return;
        }
        if (m_h == kMiniHeight && IsPointInRect(miniRect, x, y)) {
            SendMsg(this, 6, kButtonIdBase, 0, 0);
            return;
        }
        if (m_h > kMiniHeight && IsPointInRect(miniRect, x, y)) {
            SendMsg(this, 6, kButtonIdMini, 0, 0);
            return;
        }
        if (m_h > kMiniHeight && GetLocalPlayerRemoveOptionLabel() && IsPointInRect(removeOptionRect, x, y)) {
            SendMsg(this, 6, kButtonIdRemoveOption, 0, 0);
            return;
        }
        if (IsPointInRect(closeRect, x, y)) {
            SendMsg(this, 6, kButtonIdClose, 0, 0);
            return;
        }

        return;
    }

    const bool wasDragging = m_isDragging != 0;
    UIFrameWnd::OnLBtnUp(x, y);
    if (!wasDragging && m_h > kMiniHeight && GetLocalPlayerRemoveOptionLabel()
        && IsPointInRect(MakeEquipRect(m_x, m_y, m_layout.removeOption.x, m_layout.removeOption.y, m_layout.removeOption.width, m_layout.removeOption.height), x, y)) {
        SendMsg(this, 6, kButtonIdRemoveOption, 0, 0);
    }
}

void UIEquipWnd::OnRBtnDown(int x, int y)
{
    if (m_show == 0 || m_h <= kMiniHeight) {
        return;
    }

    const std::vector<const ITEM_INFO*> slotItems = BuildSlotAssignments();
    for (size_t i = 0; i < kEquipSlots.size(); ++i) {
        const ITEM_INFO* const item = slotItems[i];
        if (!item) {
            continue;
        }

        const RECT slotRect{
            m_x + m_layout.cards[i].x,
            m_y + m_layout.cards[i].y,
            m_x + m_layout.cards[i].x + m_layout.cards[i].width,
            m_y + m_layout.cards[i].y + m_layout.cards[i].height
        };
        if (x >= slotRect.left && x < slotRect.right && y >= slotRect.top && y < slotRect.bottom) {
            const auto source = g_session.GetInventoryItemByIndex(item->m_itemIndex) == item ? ItemInfoSource::Inventory : ItemInfoSource::Snapshot;
            g_windowMgr.ShowItemInfoWindow(*item, x + 12, y + 12, source);
            return;
        }
    }
}

void UIEquipWnd::OnMouseMove(int x, int y)
{
    UIFrameWnd::OnMouseMove(x, y);
    UpdateHoveredSlot(x, y);
    if (!m_dragArmed) {
        return;
    }

    const int dx = x - m_dragStartPoint.x;
    const int dy = y - m_dragStartPoint.y;
    if ((dx * dx) + (dy * dy) < 16) {
        return;
    }

    if (CGameMode* gameMode = g_modeMgr.GetCurrentGameMode()) {
        gameMode->m_dragType = static_cast<int>(DragType::ShortcutItem);
        gameMode->m_dragInfo = DRAG_INFO{};
        gameMode->m_dragInfo.type = static_cast<int>(DragType::ShortcutItem);
        gameMode->m_dragInfo.source = static_cast<int>(DragSource::EquipmentWindow);
        gameMode->m_dragInfo.itemId = m_dragItemId;
        gameMode->m_dragInfo.itemIndex = m_dragItemIndex;
        gameMode->m_dragInfo.itemEquipLocation = m_dragItemEquipLocation;
        Invalidate();
        if (g_windowMgr.m_itemWnd) {
            g_windowMgr.m_itemWnd->Invalidate();
        }
        if (g_windowMgr.m_shortCutWnd) {
            g_windowMgr.m_shortCutWnd->Invalidate();
        }
    }

    m_dragArmed = false;
}

void UIEquipWnd::OnMouseHover(int x, int y)
{
    UpdateHoveredSlot(x, y);
}

void UIEquipWnd::OnLBtnDblClk(int x, int y)
{
    if (y >= m_y && y < m_y + (IsQtUiRuntimeEnabled() && !IsMiniMode() && !IsCompactMode() ? equipmentLayout::headerHeight : kTitleBarHeight)) {
        SetMiniMode(m_h != kMiniHeight);
        return;
    }

    if (m_h > kMiniHeight) {
        const std::vector<const ITEM_INFO*> slotItems = BuildSlotAssignments();
        for (size_t i = 0; i < kEquipSlots.size(); ++i) {
            if (!slotItems[i]) {
                continue;
            }

            const int slotX = m_layout.cards[i].x;
            const int slotY = m_layout.cards[i].y;
            RECT slotRect{
                m_x + slotX,
                m_y + slotY,
                m_x + slotX + m_layout.cards[i].width,
                m_y + slotY + m_layout.cards[i].height
            };
            if (x >= slotRect.left && x < slotRect.right && y >= slotRect.top && y < slotRect.bottom) {
                if (g_modeMgr.SendMsg(
                        CGameMode::GameMsg_RequestUnequipInventoryItem,
                        static_cast<int>(slotItems[i]->m_itemIndex),
                        0,
                        0) != 0) {
                    return;
                }
            }
        }
    }

    UIFrameWnd::OnLBtnDblClk(x, y);
}

void UIEquipWnd::DragAndDrop(int x, int y, const DRAG_INFO* const dragInfo)
{
    if (m_show == 0 || m_h <= kMiniHeight || !dragInfo) {
        return;
    }
    if (dragInfo->type != static_cast<int>(DragType::ShortcutItem)
        || dragInfo->source != static_cast<int>(DragSource::InventoryWindow)
        || dragInfo->itemIndex == 0
        || dragInfo->itemEquipLocation == 0) {
        return;
    }

    if (x < m_x || x >= m_x + m_w || y < m_y + kTitleBarHeight || y >= m_y + m_h) {
        return;
    }

    if (g_modeMgr.SendMsg(
            CGameMode::GameMsg_RequestEquipInventoryItem,
            static_cast<int>(dragInfo->itemIndex),
            dragInfo->itemEquipLocation,
            dragInfo->itemId) != 0) {
        Invalidate();
        if (g_windowMgr.m_itemWnd) {
            g_windowMgr.m_itemWnd->Invalidate();
        }
    }
}

void UIEquipWnd::StoreInfo()
{
    SaveSettingsIniIntValues("UIWindows", {
        {"EquipWndX", m_x}, {"EquipWndY", m_y}, {"EquipWndMini", IsMiniMode()}, {"EquipWndCompact", m_compactMode}
    });
}

bool UIEquipWnd::IsMiniMode() const
{
    return m_h == kMiniHeight;
}

bool UIEquipWnd::GetDisplayDataForQt(DisplayData* outData) const
{
    if (!outData) {
        return false;
    }

    DisplayData data{};
    data.preview = m_layout.preview;
    if (m_h > kMiniHeight) {
        const CGameMode* gameMode = g_modeMgr.GetCurrentGameMode();
        const bool hideDraggedItem = gameMode
            && gameMode->m_dragType == static_cast<int>(DragType::ShortcutItem)
            && gameMode->m_dragInfo.source == static_cast<int>(DragSource::EquipmentWindow)
            && gameMode->m_dragInfo.itemIndex != 0;
        const std::vector<const ITEM_INFO*> slotItems = BuildSlotAssignments();
        m_slotText.resize(kEquipSlots.size());
        data.displaySlots.reserve(kEquipSlots.size());
        for (size_t i = 0; i < kEquipSlots.size(); ++i) {
            const int slotX = m_layout.icons[i].x;
            const int slotY = m_layout.icons[i].y;
            DisplaySlot slot{};
            slot.x = m_x + slotX;
            slot.y = m_y + slotY;
            slot.width = kSlotIconSize;
            slot.height = kSlotIconSize;
            slot.leftColumn = IsLeftEquipSlot(kEquipSlots[i]);
            slot.slotName = equipmentLayout::labels[i];
            slot.hovered = static_cast<int>(i) == m_hoveredSlot;
            slot.card = m_layout.cards[i];
            slot.name = m_layout.names[i];

            const ITEM_INFO* drawItem = slotItems[i];
            if (drawItem
                && hideDraggedItem
                && drawItem->m_itemIndex == gameMode->m_dragInfo.itemIndex) {
                drawItem = nullptr;
            }
            if (drawItem) {
                slot.occupied = true;
                slot.itemId = drawItem->GetItemId();
                auto& text = m_slotText[i];
                text.update(*drawItem, shopui::SlotText::Style::Equipment);
                slot.label = text.label;
            }
            data.displaySlots.push_back(slot);
        }
    }

    *outData = std::move(data);
    return true;
}

bool UIEquipWnd::GetHoveredItemForQt(shopui::ItemHoverInfo* outData) const
{
    if (!outData || m_show == 0 || IsMiniMode() || m_hoveredSlot < 0 || m_hoveredSlot >= static_cast<int>(kEquipSlots.size())) {
        return false;
    }

    const std::vector<const ITEM_INFO*> slotItems = BuildSlotAssignments();
    const ITEM_INFO* item = slotItems[static_cast<size_t>(m_hoveredSlot)];
    if (!item) {
        return false;
    }

    outData->anchorRect = RECT{
        m_x + m_layout.icons[static_cast<size_t>(m_hoveredSlot)].x,
        m_y + m_layout.icons[static_cast<size_t>(m_hoveredSlot)].y,
        m_x + m_layout.icons[static_cast<size_t>(m_hoveredSlot)].x + kSlotIconSize,
        m_y + m_layout.icons[static_cast<size_t>(m_hoveredSlot)].y + kSlotIconSize,
    };
    outData->text = shopui::BuildItemHoverText(*item);
    outData->itemId = item->GetItemId();
    outData->identified = item->m_isIdentified != 0;
    outData->nameColorArgb = item->GetNameColorArgb();
    return outData->IsValid();
}

int UIEquipWnd::GetQtSystemButtonCount() const
{
    return 6;
}

bool UIEquipWnd::GetQtSystemButtonDisplayForQt(int index, QtButtonDisplay* outData) const
{
    if (!outData || index < 0 || index >= GetQtSystemButtonCount()) {
        return false;
    }

    const auto setTitleButton = [&](int position) {
        const auto button = equipmentLayout::TitleButton(m_w, IsMiniMode() || IsCompactMode(), position);
        outData->x = m_x + button.x;
        outData->y = m_y + button.y;
        outData->width = button.width;
        outData->height = button.height;
    };
    switch (index) {
    case 0:
        outData->id = kButtonIdBase;
        setTitleButton(1);
        outData->label = "B";
        outData->visible = IsMiniMode();
        return true;
    case 1:
        outData->id = kButtonIdMini;
        setTitleButton(1);
        outData->label = "_";
        outData->visible = !IsMiniMode();
        return true;
    case 2:
        outData->id = kButtonIdClose;
        setTitleButton(0);
        outData->label = "X";
        outData->visible = true;
        return true;
    case 3:
    {
        const RECT rect = MakeEquipRect(m_x, m_y, m_layout.removeOption.x, m_layout.removeOption.y, m_layout.removeOption.width, m_layout.removeOption.height);
        outData->id = kButtonIdRemoveOption;
        outData->x = rect.left;
        outData->y = rect.top;
        outData->width = rect.right - rect.left;
        outData->height = rect.bottom - rect.top;
        const char* label = GetLocalPlayerRemoveOptionLabel();
        outData->label = label ? label : "";
        outData->visible = m_h > kMiniHeight && label;
        return true;
    }
    case 5:
        outData->id = kButtonIdVisibility;
        outData->x = m_x + m_layout.visibility.x;
        outData->y = m_y + m_layout.visibility.y;
        outData->width = m_layout.visibility.width;
        outData->height = m_layout.visibility.height;
        outData->label = EquipmentVisibilityLabel();
        outData->visible = !IsMiniMode();
        return true;
    case 4:
        outData->id = kButtonIdCompact;
        setTitleButton(2);
        outData->label = "C";
        outData->icon = m_compactMode ? "details" : "compact";
        outData->visible = !IsMiniMode();
        return true;
    default:
        return false;
    }
}

bool UIEquipWnd::BuildQtPreviewImage(QImage* outImage) const
{
    return BuildQtPreviewImage(outImage, {g_session.m_playerJob, g_session.m_playerHead,
        g_session.m_playerAccessory, g_session.m_playerAccessory3, g_session.m_playerAccessory2,
        g_session.m_playerHeadPalette, g_session.m_playerBodyPalette, g_session.GetSex()});
}

bool UIEquipWnd::BuildQtPreviewImage(QImage* outImage, const equipmentLayout::Appearance& look,
                                    int direction, bool headOnly)
{
#if RO_ENABLE_QT6_UI
    if (!outImage) {
        return false;
    }

    constexpr int kQtComposeWidth = 160;
    constexpr int kQtComposeHeight = 260;
    constexpr int kQtComposeAnchorBottomPadding = 90;
    RECT stance{};

    std::vector<unsigned int> previewPixels(
        static_cast<size_t>(kQtComposeWidth) * static_cast<size_t>(kQtComposeHeight),
        0u);
    const bool drew = DrawEquipPreviewPlayerSpriteToArgb(
        previewPixels.data(),
        kQtComposeWidth,
        kQtComposeHeight,
        kQtComposeWidth / 2,
        kQtComposeHeight - kQtComposeAnchorBottomPadding, look, stance, direction, headOnly);

    const bool hasOpaqueBounds = stance.bottom > 0 ||
        (drew && FindOpaqueBounds(previewPixels.data(), kQtComposeWidth, kQtComposeHeight, &stance));

    if (!drew || !hasOpaqueBounds) {
        static int s_logCount = 0;
        if (s_logCount < 8) {
            ++s_logCount;
            DbgLog("[QtPreview] equip drew=%d bounds=%d job=%d head=%d sex=%d bodyPal=%d headPal=%d acc=%d/%d/%d\n",
                drew ? 1 : 0,
                hasOpaqueBounds ? 1 : 0,
                look.job,
                look.hair,
                look.sex,
                look.clothesColor,
                look.hairColor,
                look.lower,
                look.upper,
                look.middle);
        }
    }

    const QImage source(
        reinterpret_cast<const uchar*>(previewPixels.data()),
        kQtComposeWidth,
        kQtComposeHeight,
        kQtComposeWidth * static_cast<int>(sizeof(unsigned int)),
        QImage::Format_ARGB32);

    if (!hasOpaqueBounds) {
        *outImage = source.copy();
        return !outImage->isNull();
    }

    if (headOnly) {
        RECT bounds{};
        if (!drew || !FindOpaqueBounds(previewPixels.data(), kQtComposeWidth, kQtComposeHeight, &bounds))
            return false;
        *outImage = source.copy(bounds.left, bounds.top, bounds.right - bounds.left, bounds.bottom - bounds.top);
        return !outImage->isNull();
    }

    // Fixed source canvas for both equipment windows. The platform is
    // always at 7/8 height, regardless of the visible accessory extents.
    constexpr int canvasWidth = 160, canvasHeight = 192;
    const int center = (stance.left + stance.right) / 2;
    const int ground = stance.bottom - 6;
    *outImage = source.copy(center - canvasWidth / 2, ground - canvasHeight * 7 / 8,
                            canvasWidth, canvasHeight);
    return !outImage->isNull();
#else
    (void)outImage;
    return false;
#endif
}

unsigned long long UIEquipWnd::RefreshLayout()
{
    const auto token = BuildVisualStateToken();
    if (m_hasLayoutStateToken && token == m_layoutStateToken) return token;
    std::array<int,11> heights{};
#if RO_ENABLE_QT6_UI
    const auto items = BuildSlotAssignments();
    for (int i=0; i<11; ++i) {
        if (m_compactMode || !items[i]) continue;
        const std::string name = shopui::BuildItemHoverNameText(*items[i]);
        // Dragging or hovering changes the layout token but not text metrics.
        if (m_measuredHeights[i] == 0 || m_measuredNames[i] != name) {
            m_measuredNames[i] = name;
            m_measuredHeights[i] = equipmentLayout::NameHeightForQt(QString::fromStdString(name));
        }
        heights[i] = m_measuredHeights[i];
    }
#endif
    m_layout = equipmentLayout::Build(heights,m_compactMode);
    m_fullHeight = m_layout.height;
    if (m_w != m_layout.width || (!IsMiniMode() && m_h != m_fullHeight))
        Resize(m_layout.width,IsMiniMode()?kMiniHeight:m_fullHeight);
    int clampedX=m_x, clampedY=m_y;
    g_windowMgr.ClampWindowToClient(&clampedX,&clampedY,m_w,m_h);
    if (clampedX != m_x || clampedY != m_y) Move(clampedX,clampedY);
    LayoutChildren();
    m_layoutStateToken = BuildVisualStateToken();
    m_hasLayoutStateToken = true;
    return m_layoutStateToken;
}

void UIEquipWnd::EnsureCreated()
{
    if (!m_controlsCreated) {
        OnCreate(0, 0);
    }
}

void UIEquipWnd::LayoutChildren()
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
        m_systemButtons[1]->SetShow(m_h != kMiniHeight ? 1 : 0);
    }
    if (m_systemButtons[2]) {
        m_systemButtons[2]->Move(m_x + m_w - 14, m_y + 3);
        m_systemButtons[2]->SetShow(1);
    }
}

void UIEquipWnd::LoadAssets()
{
    m_backgroundLeft = LoadBitmapPixelsFromGameData(ResolveUiAssetPath("itemwin_left.bmp"));
    m_backgroundMid = LoadBitmapPixelsFromGameData(ResolveUiAssetPath("itemwin_mid.bmp"));
    m_backgroundRight = LoadBitmapPixelsFromGameData(ResolveUiAssetPath("itemwin_right.bmp"));
    m_backgroundFull = LoadBitmapPixelsFromGameData(ResolveUiAssetPath("equipwin_bg.bmp"));
    m_titleBarLeft = LoadBitmapPixelsFromGameData(ResolveUiAssetPath("titlebar_left.bmp"));
    m_titleBarMid = LoadBitmapPixelsFromGameData(ResolveUiAssetPath("titlebar_mid.bmp"));
    m_titleBarRight = LoadBitmapPixelsFromGameData(ResolveUiAssetPath("titlebar_right.bmp"));
}

void UIEquipWnd::ReleaseAssets()
{
    m_backgroundLeft.Clear();
    m_backgroundMid.Clear();
    m_backgroundRight.Clear();
    m_backgroundFull.Clear();
    m_titleBarLeft.Clear();
    m_titleBarMid.Clear();
    m_titleBarRight.Clear();
    m_iconCache.clear();
}

void UIEquipWnd::SetMiniMode(bool miniMode)
{
    const int previousHeight = m_h;
    Resize(m_layout.width, miniMode ? kMiniHeight : m_fullHeight);
    g_windowMgr.MoveSnapNeighborsAfterHeightChange(this, previousHeight);
    LayoutChildren();
    StoreInfo();
}

void UIEquipWnd::UpdateHoveredSlot(int globalX, int globalY)
{
    const int oldHoveredSlot = m_hoveredSlot;
    m_hoveredSlot = -1;
    if (IsMiniMode()) {
        if (oldHoveredSlot != m_hoveredSlot) {
            Invalidate();
        }
        return;
    }

    for (size_t i = 0; i < kEquipSlots.size(); ++i) {
        const int slotX = m_layout.cards[i].x;
        const int slotY = m_layout.cards[i].y;
        const RECT slotRect{
            m_x + slotX,
            m_y + slotY,
            m_x + slotX + m_layout.cards[i].width,
            m_y + slotY + m_layout.cards[i].height
        };
        if (globalX >= slotRect.left && globalX < slotRect.right && globalY >= slotRect.top && globalY < slotRect.bottom) {
            m_hoveredSlot = static_cast<int>(i);
            if (oldHoveredSlot != m_hoveredSlot) {
                Invalidate();
            }
            return;
        }
    }

    if (oldHoveredSlot != m_hoveredSlot) {
        Invalidate();
    }
}

std::vector<const ITEM_INFO*> UIEquipWnd::BuildSlotAssignments() const
{
    std::vector<const ITEM_INFO*> equipped;
    const std::list<ITEM_INFO>& items = g_session.GetInventoryItems();
    for (const ITEM_INFO& item : items) {
        if (item.m_wearLocation == 0 || !IsEquipTabType(item.m_itemType)) {
            continue;
        }
        equipped.push_back(&item);
    }

    return AssignSlots(equipped);
}

std::vector<const ITEM_INFO*> UIEquipWnd::AssignSlots(const std::vector<const ITEM_INFO*>& equipped)
{
    std::vector<const ITEM_INFO*> out(kEquipSlots.size(), nullptr);
    // Only the two hand slots share an item. Use the actual worn mask,
    // since an item eligible for either hand may only occupy one.
    const auto assignByMask = [&](int slotMask) {
        for (const ITEM_INFO* item : equipped) {
            if (!item) {
                continue;
            }
            if ((item->m_wearLocation & slotMask) == 0) {
                continue;
            }
            const bool secondHand = slotMask == kOffHandMask && (item->m_wearLocation & kWeaponMask);
            if (!secondHand && std::find(out.begin(), out.end(), item) != out.end()) {
                return;
            }
            for (size_t i = 0; i < kEquipSlots.size(); ++i) {
                if (kEquipSlots[i].wearMask == slotMask && !out[i]) {
                    out[i] = item;
                    return;
                }
            }
        }
    };

    // Ref-like priority order.
    assignByMask(256);
    assignByMask(512);
    assignByMask(1);
    assignByMask(4);
    assignByMask(8);
    assignByMask(kWeaponMask);
    assignByMask(kOffHandMask);
    assignByMask(16);
    assignByMask(64);
    assignByMask(128);
    assignByMask(0x8000);

    // Fallback fill for uncommon masks that still overlap known slots.
    for (const ITEM_INFO* item : equipped) {
        bool alreadyPlaced = false;
        for (const ITEM_INFO* existing : out) {
            if (existing == item) {
                alreadyPlaced = true;
                break;
            }
        }
        if (alreadyPlaced) {
            continue;
        }
        for (size_t i = 0; i < kEquipSlots.size(); ++i) {
            if (out[i]) {
                continue;
            }
            if ((item->m_wearLocation & kEquipSlots[i].wearMask) != 0) {
                out[i] = item;
                break;
            }
        }
    }
    return out;
}


const shopui::BitmapPixels* UIEquipWnd::GetItemIcon(const ITEM_INFO& item)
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

unsigned long long UIEquipWnd::BuildVisualStateToken() const
{
    unsigned long long hash = 1469598103934665603ull;
    HashTokenValue(&hash, static_cast<unsigned long long>(m_show));
    HashTokenValue(&hash, static_cast<unsigned long long>(m_x));
    HashTokenValue(&hash, static_cast<unsigned long long>(m_y));
    HashTokenValue(&hash, static_cast<unsigned long long>(m_w));
    HashTokenValue(&hash, static_cast<unsigned long long>(m_h));
    HashTokenValue(&hash, static_cast<unsigned long long>(m_compactMode));
    HashTokenValue(&hash, static_cast<unsigned long long>(static_cast<unsigned int>(m_hoveredSlot + 1)));
    if (const CGameMode* gameMode = g_modeMgr.GetCurrentGameMode()) {
        HashTokenValue(&hash, static_cast<unsigned long long>(gameMode->m_dragType));
        HashTokenValue(&hash, static_cast<unsigned long long>(gameMode->m_dragInfo.source));
        HashTokenValue(&hash, static_cast<unsigned long long>(gameMode->m_dragInfo.itemIndex));
        HashTokenValue(&hash, static_cast<unsigned long long>(gameMode->m_dragInfo.itemId));
        if (gameMode->m_world && gameMode->m_world->m_player) {
            HashTokenValue(&hash, static_cast<unsigned long long>(gameMode->m_world->m_player->m_effectState));
        }
    }

    const std::list<ITEM_INFO>& items = g_session.GetInventoryItems();
    HashTokenValue(&hash, static_cast<unsigned long long>(items.size()));
    for (const ITEM_INFO& item : items) {
        HashTokenValue(&hash, static_cast<unsigned long long>(item.m_itemType));
        HashTokenValue(&hash, static_cast<unsigned long long>(item.m_location));
        HashTokenValue(&hash, static_cast<unsigned long long>(item.m_itemIndex));
        HashTokenValue(&hash, static_cast<unsigned long long>(item.m_wearLocation));
        HashTokenValue(&hash, static_cast<unsigned long long>(item.m_num));
        HashTokenValue(&hash, static_cast<unsigned long long>(item.m_isIdentified));
        HashTokenValue(&hash, static_cast<unsigned long long>(item.m_isYours));
        HashTokenValue(&hash, static_cast<unsigned long long>(item.m_isDamaged));
        HashTokenValue(&hash, static_cast<unsigned long long>(item.m_refiningLevel));
        for (int slotValue : item.m_slot) {
            HashTokenValue(&hash, static_cast<unsigned long long>(slotValue));
        }
        HashTokenString(&hash, item.m_itemName);
    }

    return hash;
}

