#include "QtQmlPaths.h"
#include "QtUiRuntime.h"

#include "QtUiStateAdapter.h"
#include "QtNativeTarget.h"

#include "QtUiStatusIconCatalog.h"
#include "skill/SkillInfoz.h"
#include "world/StatusStateIconMap.h"

#include "DebugLog.h"
#include "gamemode/GameMode.h"
#include "gamemode/Commerce.h"
#include "gamemode/View.h"
#include "render3d/RenderBackend.h"
#include "render/SceneBatch.h"
#include "render3d/GraphicsSettings.h"
#include "render3d/RenderDevice.h"
#include "res/Bitmap.h"
#include "session/Session.h"
#include "skill/Skill.h"
#include "ui/UiScale.h"
#include "ui/UIEquipWnd.h"
#include "ui/UINpcMenuWnd.h"
#include "ui/UIStylist.h"
#include "ui/UILoginWnd.h"
#include "ui/UIMakeCharWnd.h"
#include "ui/UIMinimapWnd.h"
#include "ui/UINewChatWnd.h"
#include "ui/UISubChatWnd.h"
#include "ui/UINotifyLevelUpWnd.h"
#include "ui/UISelectCharWnd.h"
#include "ui/UISelectServerWnd.h"
#include "ui/UIShopCommon.h"
#include "ui/UIWindowMgr.h"
#include "ui/UISayDialogWnd.h"
#include "ui/UISkillSelectWnd.h"
#include "ui/UIGuildWnd.h"
#include "ui/UIItemInfoWnd.h"
#include "ui/UIOptionWnd.h"
#include "world/GameActor.h"
#include "world/World.h"

#include <algorithm>
#include <array>
#include <chrono>
#include <cstdlib>
#include <unordered_map>
#include <unordered_set>
#include <string>
#include <vector>

#if RO_ENABLE_QT6_UI

#include <QByteArray>
#include "SpriteImage.h"
#include <QCache>
#include "QtChatInput.h"
#include "QtPanelHover.h"
#include "QtOverlayRenderControl.h"
#include "QtPlatformWindow.h"
#include "QtPointerMessages.h"
#include <QFontDatabase>
#include <QChar>
#include <QCoreApplication>
#include <QEventLoop>
#include <QKeyEvent>
#include <QGuiApplication>
#include <QClipboard>
#include <QQmlComponent>
#include <QLibraryInfo>
#include <QDir>
#include <QDebug>
#include <QQmlContext>
#include "ui/UIPetInfoWnd.h"
#include "ui/UIPetTamingDeceiveWnd.h"
#include "ui/UIChatRoomWnd.h"
#include "ui/ContextMenuInput.h"
#include <QQmlEngine>
#include <QQmlError>
#include <QImage>
#include <QPainter>
#include <QPainterPath>
#include <QQuickImageProvider>
#include "QtUiArtwork.h"
#include <QQuickGraphicsDevice>
#include <QQuickItem>
#include <QQuickRenderControl>
#include <QQuickRenderTarget>
#include <QQuickWindow>
#include <QResource>
#include <QUrlQuery>
#include <QSGRendererInterface>
#include <QVulkanInstance>

#if RO_PLATFORM_WINDOWS && RO_HAS_NATIVE_D3D12
#include <rhi/qrhi.h>
#include <rhi/qrhi_platform.h>
#endif

void EnsureQtUiResourcesInitialized()
{
    static bool initialized = false;
    if (!initialized) {
        Q_INIT_RESOURCE(QtUiSpikeAssets);
        QFontDatabase::addApplicationFont(QStringLiteral(":/qtui/fonts/NotoSans.ttf"));
        QFontDatabase::addApplicationFont(QStringLiteral(":/qtui/fonts/NotoSansJP.ttf"));
#if QT_VERSION >= QT_VERSION_CHECK(6, 8, 0)
        for(auto script:{QChar::Script_Han,QChar::Script_Hiragana,QChar::Script_Katakana})
            QFontDatabase::addApplicationFallbackFontFamily(script,QStringLiteral("Noto Sans JP"));
#endif
        initialized = true;
    }
}

// Compile the actual client UI without loading game data or connecting to a server.
// Exclude the build machine's QML paths so missing deployment files fail CI.
bool CheckPackagedQml()
{
    EnsureQtUiResourcesInitialized();
    QQmlEngine engine;
    engine.setImportPathList({ro::qtui::QmlImports(), QStringLiteral("qrc:/qt-project.org/imports"),
                              QStringLiteral("qrc:/qt/qml")});
    for (const auto& file : {QStringLiteral("GameOverlay.qml"), QStringLiteral("RoGameDialog.qml")}) {
        QQmlComponent component(&engine, QUrl(QStringLiteral("qrc:/qtui/qml/") + file));
        if (!component.isReady()) {
            qCritical() << "QML search paths:" << engine.importPathList();
            qCritical().noquote() << component.errorString();
            return false;
        }
    }
    return true;
}

int CheckQtPackage()
{
    int argc = 1;
    char name[] = "open-midgard";
    char* argv[] = {name, nullptr};
    QGuiApplication app(argc, argv);
    return CheckPackagedQml() ? 0 : 1;
}


namespace {

constexpr bool kLogQtUiStatusIcon = false;

#define LOG_QTUI_STATUS_ICON(...) do { if constexpr (kLogQtUiStatusIcon) { DbgLog(__VA_ARGS__); } } while (0)

#if !RO_PLATFORM_WINDOWS
constexpr RoWindowMessage WM_CHAR = 0x0102u;
constexpr RoWindowMessage WM_KEYDOWN = 0x0100u;
constexpr RoWindowMessage WM_SYSKEYDOWN = 0x0104u;
#endif

int GetLParamX(RoWindowLParam lParam)
{
    return static_cast<int>(static_cast<short>(static_cast<unsigned long>(lParam) & 0xFFFFu));
}

int GetLParamY(RoWindowLParam lParam)
{
    return static_cast<int>(static_cast<short>((static_cast<unsigned long>(lParam) >> 16) & 0xFFFFu));
}

int GetUiLogicalX(RoWindowLParam lParam)
{
    return UiScaleRawToLogicalCoordinate(GetLParamX(lParam));
}

int GetUiLogicalY(RoWindowLParam lParam)
{
    return UiScaleRawToLogicalCoordinate(GetLParamY(lParam));
}

int GetWheelDelta(RoWindowWParam wParam)
{
    return static_cast<int>(static_cast<short>((static_cast<unsigned long>(wParam) >> 16) & 0xFFFFu));
}

RenderBackendType GetCurrentUiRenderBackend()
{
    return GetRenderDevice().GetBackendType();
}

constexpr std::uint64_t kQtUiPerfLogIntervalFrames = 120ull;

double QtUiNowMs()
{
    if (!DebugLogEnabled(DebugLogPerformance)) return 0.0;
    using Clock = std::chrono::steady_clock;
    const Clock::time_point now = Clock::now();
    return std::chrono::duration<double, std::milli>(now.time_since_epoch()).count();
}

enum class QtUiImageRequestKind {
    Minimap = 0,
    Wallpaper,
    Item,
    Collection,
    Illust,
    Skill,
    Status,
    Panel,
    EquipPreview,
    Other,
    Count,
};

struct QtUiPerfStats {
    std::uint64_t totalFrames = 0;
    std::uint64_t menuCpuFrames = 0;
    std::uint64_t menuNativeFrames = 0;
    std::uint64_t gameplayCpuFrames = 0;
    std::uint64_t gameplayNativeFrames = 0;
    std::uint64_t reusedFrames = 0;
    double menuCpuUpdateMs = 0.0;
    double menuCpuRenderMs = 0.0;
    double menuCpuBlendMs = 0.0;
    double menuNativeUpdateMs = 0.0;
    double menuNativeRenderMs = 0.0;
    double gameplayCpuUpdateMs = 0.0;
    double gameplayCpuRenderMs = 0.0;
    double gameplayCpuBlendMs = 0.0;
    double gameplayNativeUpdateMs = 0.0;
    double gameplayNativeRenderMs = 0.0;
    double peakNativeMs = 0, peakEventsMs = 0, peakPolishMs = 0, peakSubmitMs = 0;
    bool peakSkillTree = false;
    std::uint64_t imageRequestTotal = 0;
    double imageRequestTotalMs = 0.0;
    std::array<std::uint64_t, static_cast<size_t>(QtUiImageRequestKind::Count)> imageRequestCounts{};
    std::array<double, static_cast<size_t>(QtUiImageRequestKind::Count)> imageRequestMs{};
};

QtUiPerfStats g_qtUiPerfStats;

QtUiImageRequestKind CategorizeQtUiImageRequest(const QString& baseId)
{
    if (baseId == QStringLiteral("minimap")) {
        return QtUiImageRequestKind::Minimap;
    }
    if (baseId == QStringLiteral("wallpaper")) {
        return QtUiImageRequestKind::Wallpaper;
    }
    if (baseId.startsWith(QStringLiteral("item/"))) {
        return QtUiImageRequestKind::Item;
    }
    if (baseId.startsWith(QStringLiteral("collection/"))) {
        return QtUiImageRequestKind::Collection;
    }
    if (baseId.startsWith(QStringLiteral("illust/"))) {
        return QtUiImageRequestKind::Illust;
    }
    if (baseId == QStringLiteral("cutin")) {
        return QtUiImageRequestKind::Illust;
    }
    if (baseId.startsWith(QStringLiteral("skill/"))) {
        return QtUiImageRequestKind::Skill;
    }
    if (baseId.startsWith(QStringLiteral("status/"))) {
        return QtUiImageRequestKind::Status;
    }
    if (baseId == QStringLiteral("equippreview") || baseId == QStringLiteral("inspectpreview")) {
        return QtUiImageRequestKind::EquipPreview;
    }
    if (baseId == QStringLiteral("makecharpanel")
        || baseId == QStringLiteral("charselectpanel")
        || baseId == QStringLiteral("charselectslotselected")
        || baseId.startsWith(QStringLiteral("charselectpage/"))
        || baseId == QStringLiteral("loginpanel")
        || baseId.startsWith(QStringLiteral("makecharbutton/"))) {
        return QtUiImageRequestKind::Panel;
    }
    return QtUiImageRequestKind::Other;
}

const char* GetQtUiImageRequestKindName(QtUiImageRequestKind kind)
{
    switch (kind) {
    case QtUiImageRequestKind::Minimap:
        return "minimap";
    case QtUiImageRequestKind::Wallpaper:
        return "wallpaper";
    case QtUiImageRequestKind::Item:
        return "item";
    case QtUiImageRequestKind::Collection:
        return "collection";
    case QtUiImageRequestKind::Illust:
        return "illust";
    case QtUiImageRequestKind::Skill:
        return "skill";
    case QtUiImageRequestKind::Status:
        return "status";
    case QtUiImageRequestKind::Panel:
        return "panel";
    case QtUiImageRequestKind::EquipPreview:
        return "equip";
    case QtUiImageRequestKind::Other:
    case QtUiImageRequestKind::Count:
    default:
        return "other";
    }
}

const char* GetStatusIconDebugLabel(int statusType)
{
    const qtui::StatusIconCatalogEntry* const entry = qtui::FindStatusIconCatalogEntry(statusType);
    return (entry && entry->fallbackLabel) ? entry->fallbackLabel : "unknown";
}

void RecordQtUiImageRequest(QtUiImageRequestKind kind, double elapsedMs)
{
    if (!DebugLogEnabled(DebugLogPerformance)) return;
    const size_t index = static_cast<size_t>(kind);
    if (index >= g_qtUiPerfStats.imageRequestCounts.size()) {
        return;
    }

    g_qtUiPerfStats.imageRequestTotal += 1;
    g_qtUiPerfStats.imageRequestTotalMs += elapsedMs;
    g_qtUiPerfStats.imageRequestCounts[index] += 1;
    g_qtUiPerfStats.imageRequestMs[index] += elapsedMs;
}

void MaybeLogQtUiPerfStats()
{
    if (g_qtUiPerfStats.totalFrames == 0 || (g_qtUiPerfStats.totalFrames % kQtUiPerfLogIntervalFrames) != 0) {
        return;
    }

    const double menuCpuFrames = static_cast<double>((std::max)(std::uint64_t{1}, g_qtUiPerfStats.menuCpuFrames));
    const double menuNativeFrames = static_cast<double>((std::max)(std::uint64_t{1}, g_qtUiPerfStats.menuNativeFrames));
    const double gameplayCpuFrames = static_cast<double>((std::max)(std::uint64_t{1}, g_qtUiPerfStats.gameplayCpuFrames));
    const double gameplayNativeFrames = static_cast<double>((std::max)(std::uint64_t{1}, g_qtUiPerfStats.gameplayNativeFrames));
    const double imageRequestTotal = static_cast<double>((std::max)(std::uint64_t{1}, g_qtUiPerfStats.imageRequestTotal));

    DbgLog(
        "[QtUiPerf] frames=%llu menuCpu=%llu update=%.3fms render=%.3fms blend=%.3fms menuNative=%llu update=%.3fms render=%.3fms gameplayCpu=%llu update=%.3fms render=%.3fms blend=%.3fms gameplayNative=%llu update=%.3fms render=%.3fms imgReq=%llu avg=%.3fms %s=%llu/%.3fms %s=%llu/%.3fms %s=%llu/%.3fms %s=%llu/%.3fms %s=%llu/%.3fms %s=%llu/%.3fms %s=%llu/%.3fms %s=%llu/%.3fms %s=%llu/%.3fms %s=%llu/%.3fms\n",
        static_cast<unsigned long long>(g_qtUiPerfStats.totalFrames),
        static_cast<unsigned long long>(g_qtUiPerfStats.menuCpuFrames),
        g_qtUiPerfStats.menuCpuUpdateMs / menuCpuFrames,
        g_qtUiPerfStats.menuCpuRenderMs / menuCpuFrames,
        g_qtUiPerfStats.menuCpuBlendMs / menuCpuFrames,
        static_cast<unsigned long long>(g_qtUiPerfStats.menuNativeFrames),
        g_qtUiPerfStats.menuNativeUpdateMs / menuNativeFrames,
        g_qtUiPerfStats.menuNativeRenderMs / menuNativeFrames,
        static_cast<unsigned long long>(g_qtUiPerfStats.gameplayCpuFrames),
        g_qtUiPerfStats.gameplayCpuUpdateMs / gameplayCpuFrames,
        g_qtUiPerfStats.gameplayCpuRenderMs / gameplayCpuFrames,
        g_qtUiPerfStats.gameplayCpuBlendMs / gameplayCpuFrames,
        static_cast<unsigned long long>(g_qtUiPerfStats.gameplayNativeFrames),
        g_qtUiPerfStats.gameplayNativeUpdateMs / gameplayNativeFrames,
        g_qtUiPerfStats.gameplayNativeRenderMs / gameplayNativeFrames,
        static_cast<unsigned long long>(g_qtUiPerfStats.imageRequestTotal),
        g_qtUiPerfStats.imageRequestTotalMs / imageRequestTotal,
        GetQtUiImageRequestKindName(QtUiImageRequestKind::Minimap),
        static_cast<unsigned long long>(g_qtUiPerfStats.imageRequestCounts[static_cast<size_t>(QtUiImageRequestKind::Minimap)]),
        g_qtUiPerfStats.imageRequestMs[static_cast<size_t>(QtUiImageRequestKind::Minimap)],
        GetQtUiImageRequestKindName(QtUiImageRequestKind::Wallpaper),
        static_cast<unsigned long long>(g_qtUiPerfStats.imageRequestCounts[static_cast<size_t>(QtUiImageRequestKind::Wallpaper)]),
        g_qtUiPerfStats.imageRequestMs[static_cast<size_t>(QtUiImageRequestKind::Wallpaper)],
        GetQtUiImageRequestKindName(QtUiImageRequestKind::Item),
        static_cast<unsigned long long>(g_qtUiPerfStats.imageRequestCounts[static_cast<size_t>(QtUiImageRequestKind::Item)]),
        g_qtUiPerfStats.imageRequestMs[static_cast<size_t>(QtUiImageRequestKind::Item)],
        GetQtUiImageRequestKindName(QtUiImageRequestKind::Collection),
        static_cast<unsigned long long>(g_qtUiPerfStats.imageRequestCounts[static_cast<size_t>(QtUiImageRequestKind::Collection)]),
        g_qtUiPerfStats.imageRequestMs[static_cast<size_t>(QtUiImageRequestKind::Collection)],
        GetQtUiImageRequestKindName(QtUiImageRequestKind::Illust),
        static_cast<unsigned long long>(g_qtUiPerfStats.imageRequestCounts[static_cast<size_t>(QtUiImageRequestKind::Illust)]),
        g_qtUiPerfStats.imageRequestMs[static_cast<size_t>(QtUiImageRequestKind::Illust)],
        GetQtUiImageRequestKindName(QtUiImageRequestKind::Skill),
        static_cast<unsigned long long>(g_qtUiPerfStats.imageRequestCounts[static_cast<size_t>(QtUiImageRequestKind::Skill)]),
        g_qtUiPerfStats.imageRequestMs[static_cast<size_t>(QtUiImageRequestKind::Skill)],
        GetQtUiImageRequestKindName(QtUiImageRequestKind::Status),
        static_cast<unsigned long long>(g_qtUiPerfStats.imageRequestCounts[static_cast<size_t>(QtUiImageRequestKind::Status)]),
        g_qtUiPerfStats.imageRequestMs[static_cast<size_t>(QtUiImageRequestKind::Status)],
        GetQtUiImageRequestKindName(QtUiImageRequestKind::Panel),
        static_cast<unsigned long long>(g_qtUiPerfStats.imageRequestCounts[static_cast<size_t>(QtUiImageRequestKind::Panel)]),
        g_qtUiPerfStats.imageRequestMs[static_cast<size_t>(QtUiImageRequestKind::Panel)],
        GetQtUiImageRequestKindName(QtUiImageRequestKind::EquipPreview),
        static_cast<unsigned long long>(g_qtUiPerfStats.imageRequestCounts[static_cast<size_t>(QtUiImageRequestKind::EquipPreview)]),
        g_qtUiPerfStats.imageRequestMs[static_cast<size_t>(QtUiImageRequestKind::EquipPreview)],
        GetQtUiImageRequestKindName(QtUiImageRequestKind::Other),
        static_cast<unsigned long long>(g_qtUiPerfStats.imageRequestCounts[static_cast<size_t>(QtUiImageRequestKind::Other)]),
        g_qtUiPerfStats.imageRequestMs[static_cast<size_t>(QtUiImageRequestKind::Other)]);

    if (g_qtUiPerfStats.gameplayNativeFrames)
        DbgLog("[QtUiPerf] retained=%llu/%llu native gameplay frames\n",
            static_cast<unsigned long long>(g_qtUiPerfStats.reusedFrames),
            static_cast<unsigned long long>(g_qtUiPerfStats.gameplayNativeFrames));
    if (g_qtUiPerfStats.peakNativeMs >= 4.0)
        DbgLog("[QtUiPerf] slowest native frame=%.3fms events=%.3fms polish=%.3fms submit=%.3fms skillTree=%d\n",
            g_qtUiPerfStats.peakNativeMs, g_qtUiPerfStats.peakEventsMs, g_qtUiPerfStats.peakPolishMs,
            g_qtUiPerfStats.peakSubmitMs, int(g_qtUiPerfStats.peakSkillTree));
    g_qtUiPerfStats = QtUiPerfStats{};
}

void RecordQtUiOverlayPerf(bool gameplay, bool nativePath, double updateMs, double renderMs, double blendMs)
{
    if (!DebugLogEnabled(DebugLogPerformance)) return;
    g_qtUiPerfStats.totalFrames += 1;
    if (gameplay) {
        if (nativePath) {
            g_qtUiPerfStats.gameplayNativeFrames += 1;
            g_qtUiPerfStats.gameplayNativeUpdateMs += updateMs;
            g_qtUiPerfStats.gameplayNativeRenderMs += renderMs;
        } else {
            g_qtUiPerfStats.gameplayCpuFrames += 1;
            g_qtUiPerfStats.gameplayCpuUpdateMs += updateMs;
            g_qtUiPerfStats.gameplayCpuRenderMs += renderMs;
            g_qtUiPerfStats.gameplayCpuBlendMs += blendMs;
        }
    } else {
        if (nativePath) {
            g_qtUiPerfStats.menuNativeFrames += 1;
            g_qtUiPerfStats.menuNativeUpdateMs += updateMs;
            g_qtUiPerfStats.menuNativeRenderMs += renderMs;
        } else {
            g_qtUiPerfStats.menuCpuFrames += 1;
            g_qtUiPerfStats.menuCpuUpdateMs += updateMs;
            g_qtUiPerfStats.menuCpuRenderMs += renderMs;
            g_qtUiPerfStats.menuCpuBlendMs += blendMs;
        }
    }

    MaybeLogQtUiPerfStats();
}

bool TryBuildItemIconImage(unsigned int itemId, bool identified, QImage* outImage)
{
    if (!outImage || itemId == 0) {
        return false;
    }

    // At 4x each icon uses 16x the memory. Bound the cache by image bytes.
    static QCache<quint64, QImage> s_itemIconCache(16 * 1024 * 1024);
    const auto& graphics = GetCachedGraphicsSettings();
    const quint64 cacheKey = (quint64(itemId) << 16) | (quint64(graphics.textureUpscaleAlgorithm) << 8)
        | (quint64(graphics.textureUpscaleFactor) << 1) | quint64(identified);
    if (const auto* cached = s_itemIconCache.object(cacheKey)) {
        *outImage = *cached;
        return !outImage->isNull();
    }

    const ITEM_INFO* item = g_session.GetInventoryItemByItemId(itemId);
    ITEM_INFO requestedItem;
    if (item) {
        requestedItem = *item;
    } else {
        requestedItem.SetItemId(itemId);
    }
    requestedItem.m_isIdentified = identified ? 1 : 0;

    shopui::BitmapPixels bitmap;
    if (!shopui::TryLoadItemIconPixels(requestedItem, &bitmap) || !bitmap.IsValid()) {
        return false;
    }

    const QImage source(
        reinterpret_cast<const uchar*>(bitmap.pixels.data()),
        bitmap.width,
        bitmap.height,
        bitmap.width * static_cast<int>(sizeof(unsigned int)),
        QImage::Format_ARGB32);
    *outImage = ro::qtui::upscaleSpriteImage(source.copy(), graphics.textureUpscaleFactor);
    if (!outImage->isNull()) {
        s_itemIconCache.insert(cacheKey, new QImage(*outImage), outImage->sizeInBytes());
    }
    return !outImage->isNull();
}

bool TryBuildItemCollectionImage(unsigned int itemId, bool identified, QImage* outImage)
{
    if (!outImage || itemId == 0) {
        return false;
    }

    static std::unordered_map<std::uint64_t, QImage> s_itemCollectionCache;
    const std::uint64_t cacheKey = (static_cast<std::uint64_t>(itemId) << 1) | (identified ? 1ull : 0ull);
    const auto cached = s_itemCollectionCache.find(cacheKey);
    if (cached != s_itemCollectionCache.end()) {
        *outImage = cached->second;
        return !outImage->isNull();
    }

    const ITEM_INFO* item = g_session.GetInventoryItemByItemId(itemId);
    ITEM_INFO requestedItem;
    if (item) {
        requestedItem = *item;
    } else {
        requestedItem.SetItemId(itemId);
    }
    requestedItem.m_isIdentified = identified ? 1 : 0;

    shopui::BitmapPixels bitmap;
    if (!shopui::TryLoadItemCollectionPixels(requestedItem, &bitmap) || !bitmap.IsValid()) {
        return false;
    }

    const QImage source(
        reinterpret_cast<const uchar*>(bitmap.pixels.data()),
        bitmap.width,
        bitmap.height,
        bitmap.width * static_cast<int>(sizeof(unsigned int)),
        QImage::Format_ARGB32);
    *outImage = source.copy();
    if (!outImage->isNull()) {
        s_itemCollectionCache[cacheKey] = *outImage;
    }
    return !outImage->isNull();
}

bool TryBuildItemIllustImage(unsigned int itemId, QImage* outImage)
{
    if (!outImage || itemId == 0) {
        return false;
    }

    static std::unordered_map<unsigned int, QImage> s_itemIllustCache;
    const auto cached = s_itemIllustCache.find(itemId);
    if (cached != s_itemIllustCache.end()) {
        *outImage = cached->second;
        return !outImage->isNull();
    }

    const ITEM_INFO* item = g_session.GetInventoryItemByItemId(itemId);
    ITEM_INFO fallbackItem;
    if (!item) {
        fallbackItem.SetItemId(itemId);
        fallbackItem.m_isIdentified = 1;
        item = &fallbackItem;
    }

    shopui::BitmapPixels bitmap;
    if (!shopui::TryLoadCardIllustPixels(*item, &bitmap) || !bitmap.IsValid()) {
        return false;
    }

    const QImage source(
        reinterpret_cast<const uchar*>(bitmap.pixels.data()),
        bitmap.width,
        bitmap.height,
        bitmap.width * static_cast<int>(sizeof(unsigned int)),
        QImage::Format_ARGB32);
    *outImage = source.copy();
    if (!outImage->isNull()) {
        s_itemIllustCache[itemId] = *outImage;
    }
    return !outImage->isNull();
}

std::string ResolveQtSkillIconPath(int skillId)
{
    g_skillMgr.EnsureLoaded();
    const SkillMetadata* metadata = g_skillMgr.GetSkillMetadata(skillId);
    if (metadata && !metadata->skillIdName.empty()) {
        const std::string lowered = shopui::ToLowerAscii(metadata->skillIdName);
        const std::string direct = "texture\\\xC0\xAF\xC0\xFA\xC0\xCE\xC5\xCD\xC6\xE4\xC0\xCC\xBD\xBA\\item\\" + lowered + ".bmp";
        const std::string dataPath = "data\\" + direct;
        if (g_fileMgr.IsDataExist(direct.c_str())) {
            return direct;
        }
        if (g_fileMgr.IsDataExist(dataPath.c_str())) {
            return dataPath;
        }
        return direct;
    }
    return g_skillMgr.GetSkillIconPath(skillId);
}

bool TryBuildSkillIconImage(int skillId, QImage* outImage)
{
    if (!outImage || skillId == 0) {
        return false;
    }

    static std::unordered_map<int, QImage> s_skillIconCache;
    const auto cached = s_skillIconCache.find(skillId);
    if (cached != s_skillIconCache.end()) {
        *outImage = cached->second;
        return !outImage->isNull();
    }

    const std::string path = ResolveQtSkillIconPath(skillId);
    if (path.empty()) {
        return false;
    }

    shopui::BitmapPixels bitmap = shopui::LoadBitmapPixelsFromGameData(path, true);
    if (!bitmap.IsValid()) {
        return false;
    }

    const QImage source(
        reinterpret_cast<const uchar*>(bitmap.pixels.data()),
        bitmap.width,
        bitmap.height,
        bitmap.width * static_cast<int>(sizeof(unsigned int)),
        QImage::Format_ARGB32);
    *outImage = source.copy();
    if (!outImage->isNull()) {
        s_skillIconCache[skillId] = *outImage;
    }
    return !outImage->isNull();
}

// Some cutins (notably prt_soldier.bmp) have a one-pixel fringe of
// darkened key color. Test the original bitmap so removal cannot spread
// into the artwork as the output rows are written.
bool IsCutinKeyEdge(const QImage& source, int x, int y, QRgb pixel)
{
    if (qGreen(pixel) != 0 || qRed(pixel) != qBlue(pixel) || qRed(pixel) < 96)
        return false;
    for (int j = (std::max)(0, y - 1); j <= (std::min)(source.height() - 1, y + 1); ++j) {
        const auto* row = reinterpret_cast<const QRgb*>(source.constScanLine(j));
        for (int i = (std::max)(0, x - 1); i <= (std::min)(source.width() - 1, x + 1); ++i) {
            if ((row[i] & 0x00FFFFFFu) == 0x00FF00FFu) return true;
        }
    }
    return false;
}

bool TryBuildGameImageWithBitmapRes(const std::string& path, bool applyTransparentKey, QImage* outImage,
                                    bool cleanCutinEdges = false)
{
    if (!outImage || path.empty()) {
        return false;
    }

    int size = 0;
    unsigned char* bytes = g_fileMgr.GetData(path.c_str(), &size);
    if (!bytes || size <= 0) {
        delete[] bytes;
        return false;
    }

    CBitmapRes bitmapRes;
    const bool loaded = bitmapRes.LoadFromBuffer(path.c_str(), bytes, size);
    delete[] bytes;
    if (!loaded || !bitmapRes.m_data || bitmapRes.m_width <= 0 || bitmapRes.m_height <= 0) {
        return false;
    }

    const QImage source(
        reinterpret_cast<const uchar*>(bitmapRes.m_data),
        bitmapRes.m_width,
        bitmapRes.m_height,
        bitmapRes.m_width * static_cast<int>(sizeof(unsigned int)),
        QImage::Format_ARGB32);
    *outImage = source.copy();
    if (outImage->isNull()) {
        return false;
    }

    if (applyTransparentKey) {
        for (int y = 0; y < outImage->height(); ++y) {
            QRgb* row = reinterpret_cast<QRgb*>(outImage->scanLine(y));
            for (int x = 0; x < outImage->width(); ++x) {
                if ((row[x] & 0x00FFFFFFu) == 0x00FF00FFu
                    || (cleanCutinEdges && IsCutinKeyEdge(source, x, y, row[x]))) {
                    row[x] = 0u;
                }
            }
        }
    }

    return true;
}

bool TryBuildCutinImage(const std::string& imageName, QImage* outImage)
{
    if (!outImage || imageName.empty()) {
        return false;
    }

    static std::unordered_map<std::string, QImage> cache;
    const auto cached = cache.find(imageName);
    if (cached != cache.end()) {
        *outImage = cached->second;
        return !outImage->isNull();
    }

    // Ref/GameMode.cpp: DrawIllustImage uses UIIllustWnd::SendMsg(78),
    // which checks texture/<locale>/Illust first, then texture/<locale>/cardbmp.
    const std::string localeTexture = "data\\texture\\\xC0\xAF\xC0\xFA\xC0\xCE\xC5\xCD\xC6\xE4\xC0\xCC\xBD\xBA\\";
    for (const char* directory : {"Illust\\", "cardbmp\\"}) {
        const std::string path = localeTexture + directory + imageName;
        if (TryBuildGameImageWithBitmapRes(path, true, outImage, true)) {
            DbgLog("[QtUiCutin] image loaded name='%s' path='%s' size=%dx%d\n",
                imageName.c_str(), path.c_str(), outImage->width(), outImage->height());
            cache.emplace(imageName, *outImage);
            return true;
        }
    }
    DbgError("[QtUiCutin] no decodable Illust or cardbmp asset for '%s'\n", imageName.c_str());
    return false;
}

void AddUniqueStatusPathCandidate(std::vector<std::string>* out, const std::string& raw)
{
    if (!out || raw.empty()) {
        return;
    }

    const std::string normalized = shopui::NormalizeSlash(raw);
    const std::string lowered = shopui::ToLowerAscii(normalized);
    for (const std::string& existing : *out) {
        if (shopui::ToLowerAscii(existing) == lowered) {
            return;
        }
    }
    out->push_back(normalized);
}

int CurrentStatusIconJob()
{
    return (g_world.m_player != nullptr) ? g_world.m_player->m_job : 0;
}

int StatusIconImageCacheKey(int statusType, int job)
{
    return statusType | (StatusStateIconUsesSpecialJob(job) ? 0x10000 : 0);
}

std::string ResolveQtStatusIconPath(int statusType)
{
    const StatusStateIconEntry* const entry = FindStatusStateIconByStatus(statusType);
    const char* canonicalPath = StatusStateIconFilePath(entry, CurrentStatusIconJob());
    if (!entry) {
        const auto* extra = qtui::FindStatusIconCatalogEntry(statusType);
        if (extra && extra->effectPath) {
            const auto* icon = skillinfoz::FindStateIcon(extra->archiveSymbol);
            canonicalPath = icon && !icon->path.empty() ? icon->path.c_str() : extra->effectPath;
        }
    }
    if (!canonicalPath || !canonicalPath[0]) {
        LOG_QTUI_STATUS_ICON("[QtUiStatusIcon] no canonical filename for statusType=%d label='%s'\n",
            statusType,
            GetStatusIconDebugLabel(statusType));
        return std::string();
    }

    const std::string fullPath(canonicalPath);
    std::string fileName = shopui::NormalizeSlash(fullPath);
    const size_t slashPos = fileName.find_last_of('\\');
    if (slashPos != std::string::npos && slashPos + 1 < fileName.size()) {
        fileName = fileName.substr(slashPos + 1);
    }

    std::vector<std::string> candidates;
    AddUniqueStatusPathCandidate(&candidates, fullPath);
    AddUniqueStatusPathCandidate(&candidates, std::string("data\\texture\\") + fullPath);
    AddUniqueStatusPathCandidate(&candidates, std::string("texture\\") + fullPath);
    AddUniqueStatusPathCandidate(&candidates, std::string("data\\") + fullPath);
    AddUniqueStatusPathCandidate(&candidates, fileName);
    AddUniqueStatusPathCandidate(&candidates, std::string("effect\\") + fileName);
    AddUniqueStatusPathCandidate(&candidates, std::string("texture\\effect\\") + fileName);
    AddUniqueStatusPathCandidate(&candidates, std::string("data\\texture\\effect\\") + fileName);
    AddUniqueStatusPathCandidate(&candidates, std::string("data\\effect\\") + fileName);

    for (const std::string& candidate : candidates) {
        if (g_fileMgr.IsDataExist(candidate.c_str())) {
            return candidate;
        }
    }

    LOG_QTUI_STATUS_ICON("[QtUiStatusIcon] missing statusType=%d label='%s' filename='%s'\n",
        statusType,
        GetStatusIconDebugLabel(statusType),
        canonicalPath);

    return std::string();
}

bool TryBuildStatusIconImage(int statusType, QImage* outImage)
{
    if (!outImage || statusType < 0) {
        return false;
    }

    static std::unordered_map<int, QImage> s_statusIconCache;
    static std::unordered_set<int> s_statusIconFailures;
    const int cacheKey = StatusIconImageCacheKey(statusType, CurrentStatusIconJob());
    const auto cached = s_statusIconCache.find(cacheKey);
    if (cached != s_statusIconCache.end()) {
        *outImage = cached->second;
        return !outImage->isNull();
    }

    if (s_statusIconFailures.find(cacheKey) != s_statusIconFailures.end()) {
        return false;
    }

    const std::string path = ResolveQtStatusIconPath(statusType);
    QImage decodedImage;
    if (path.empty() || !TryBuildGameImageWithBitmapRes(path, true, &decodedImage)) {
        const auto* extra = qtui::FindStatusIconCatalogEntry(statusType);
        // Prefer native status and skill images. Earlier archives have Lux
        // Anima itself and the four Kagerou/Oboro elemental charm skills.
        if ((extra && extra->effectPath && TryBuildSkillIconImage(extra->skillId, outImage))
            || (statusType == 1159 && TryBuildStatusIconImage(1154, outImage))
            || (statusType >= 1667 && statusType <= 1670 &&
                TryBuildSkillIconImage(3015 + (statusType - 1667), outImage))) {
            s_statusIconCache[cacheKey] = *outImage;
            return true;
        }
        LOG_QTUI_STATUS_ICON("[QtUiStatusIcon] decode failed: statusType=%d label='%s' path='%s'\n",
            statusType,
            GetStatusIconDebugLabel(statusType),
            path.c_str());
        s_statusIconFailures.insert(cacheKey);
        return false;
    }

    *outImage = decodedImage;
    if (outImage->isNull()) {
        LOG_QTUI_STATUS_ICON("[QtUiStatusIcon] Qt copy failed: statusType=%d label='%s' path='%s'\n",
            statusType,
            GetStatusIconDebugLabel(statusType),
            path.c_str());
        s_statusIconFailures.insert(cacheKey);
        return false;
    }

    s_statusIconCache[cacheKey] = *outImage;
    return true;
}

enum class MenuPointerCaptureTarget {
    None,
    Login,
    ServerSelect,
    CharSelect,
    MakeChar,
    NotifyLevelUp,
    NotifyJobLevelUp,
};

bool HasFrontMenuUiVisible()
{
    return (g_windowMgr.m_loginWnd && g_windowMgr.m_loginWnd->m_show != 0)
        || (g_windowMgr.m_selectServerWnd && g_windowMgr.m_selectServerWnd->m_show != 0)
        || (g_windowMgr.m_selectCharWnd && g_windowMgr.m_selectCharWnd->m_show != 0)
        || (g_windowMgr.m_makeCharWnd && g_windowMgr.m_makeCharWnd->m_show != 0);
}

bool IsEnabledInEnvironment()
{
    static bool logged = false;
    if (!logged) {
        DbgLog("[QtUi] Runtime force-enabled in code; environment variables are ignored for this test build.\n");
        logged = true;
    }
    return true;
}

class QtUiImageProvider final : public QQuickImageProvider {
public:
    QtUiImageProvider()
        : QQuickImageProvider(QQuickImageProvider::Image)
    {
    }

    QImage requestImage(const QString& id, QSize* size, const QSize& requestedSize) override
    {
        const double requestStartMs = QtUiNowMs();
        QString baseId = id;
        const int queryPos = baseId.indexOf(QLatin1Char('?'));
        if (queryPos >= 0) {
            baseId.truncate(queryPos);
        }
        const QtUiImageRequestKind requestKind = DebugLogEnabled(DebugLogPerformance)
            ? CategorizeQtUiImageRequest(baseId) : QtUiImageRequestKind::Other;

        QImage image;
        if (baseId.startsWith(QStringLiteral("art/"))) {
            image = ro::qtui::Artwork::lookup(baseId);
        } else if (baseId == QStringLiteral("pettaming") || baseId == QStringLiteral("petportrait")) {
            // Both pet views request synchronously on the game thread. Snapshot
            // the prepared pixels because Qt can outlive the window or pose.
            const shopui::BitmapPixels* art = nullptr;
            if (baseId == QStringLiteral("petportrait")) {
                if (const auto* pet = g_windowMgr.m_petInfoWnd) art = &pet->GetPreparedPortrait();
            } else if (const auto* wheel = g_windowMgr.m_petTamingDeceiveWnd) {
                art = &wheel->GetArtwork();
            }
            if (art && art->IsValid()) {
                image = QImage(reinterpret_cast<const uchar*>(art->pixels.data()),
                               art->width, art->height, QImage::Format_ARGB32).copy();
            }
        } else if (baseId.startsWith(QStringLiteral("glyph/"))) {
            // Match RoButtonIcon's canvas. Qt Quick shares the result across
            // all skill cards with the same symbol and theme color.
            const auto symbol = baseId.section('/', 1, 1);
            const QColor ink(QStringLiteral("#") + baseId.section('/', 2, 2));
            image = QImage(32, 32, QImage::Format_ARGB32_Premultiplied);
            image.fill(Qt::transparent);
            QPainter painter(&image);
            painter.setRenderHint(QPainter::Antialiasing);
            painter.setPen(QPen(ink, 3.5, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
            QPainterPath path;
            if (symbol == QStringLiteral("plus")) {
                path.moveTo(8, 16); path.lineTo(24, 16);
                path.moveTo(16, 8); path.lineTo(16, 24);
            } else if (symbol == QStringLiteral("cross")) {
                path.moveTo(8, 8); path.lineTo(24, 24);
                path.moveTo(24, 8); path.lineTo(8, 24);
            } else {
                const int dx = symbol == QStringLiteral("left") ? -4 : 4;
                path.moveTo(16 - dx, 8); path.lineTo(16 + dx, 16); path.lineTo(16 - dx, 24);
            }
            painter.drawPath(path);
        } else if (baseId == QStringLiteral("cutin")) {
            if (CGameMode* const mode = g_modeMgr.GetCurrentGameMode()) {
                if (mode->m_showImageInfo.type >= 0) {
                    TryBuildCutinImage(mode->m_showImageInfo.name, &image);
                }
            }
        } else if (baseId == QStringLiteral("minimap")) {
            const UIRoMapWnd* const minimapWnd = g_windowMgr.m_roMapWnd;
            if (minimapWnd && minimapWnd->m_show != 0) {
                minimapWnd->BuildQtMinimapImage(&image);
            }
        } else if (baseId.startsWith(QStringLiteral("makecharbutton/"))) {
            if (g_windowMgr.m_makeCharWnd) {
                bool ok = false;
                const int buttonIndex = baseId.mid(QStringLiteral("makecharbutton/").size()).toInt(&ok);
                if (ok) {
                    const unsigned int* pixels = nullptr;
                    int width = 0;
                    int height = 0;
                    if (g_windowMgr.m_makeCharWnd->GetQtButtonBitmap(buttonIndex, &pixels, &width, &height)
                        && pixels && width > 0 && height > 0) {
                        const QImage source(
                            reinterpret_cast<const uchar*>(pixels),
                            width,
                            height,
                            width * static_cast<int>(sizeof(unsigned int)),
                            QImage::Format_ARGB32);
                        image = source.copy();
                    }
                }
            }
        } else if (baseId == QStringLiteral("makecharpanel")) {
            if (auto* window=g_windowMgr.m_makeCharWnd; window && window->m_show) {
                window->EnsureQtLayout();
                image=QImage(window->m_w,window->m_h,QImage::Format_ARGB32_Premultiplied);
                image.fill(Qt::transparent);
                window->DrawQtPreview(&image);
            }
        } else if (baseId == QStringLiteral("charselectpanel")) {
            if (auto* window=g_windowMgr.m_selectCharWnd; window && window->m_show) {
                window->EnsureQtLayout();
                image=QImage(window->m_w,window->m_h,QImage::Format_ARGB32_Premultiplied);
                image.fill(Qt::transparent);
                window->DrawQtPreviews(&image);
            }
        } else if (baseId == QStringLiteral("charselectslotselected")) {
            if (g_windowMgr.m_selectCharWnd && g_windowMgr.m_selectCharWnd->m_show != 0) {
                const unsigned int* pixels = nullptr;
                int width = 0;
                int height = 0;
                if (g_windowMgr.m_selectCharWnd->GetQtSelectedSlotBitmap(&pixels, &width, &height)
                    && pixels && width > 0 && height > 0) {
                    const QImage source(
                        reinterpret_cast<const uchar*>(pixels),
                        width,
                        height,
                        width * static_cast<int>(sizeof(unsigned int)),
                        QImage::Format_ARGB32);
                    image = source.copy();
                }
            }
        } else if (baseId.startsWith(QStringLiteral("charselectpage/"))) {
            if (g_windowMgr.m_selectCharWnd && g_windowMgr.m_selectCharWnd->m_show != 0) {
                const int pageIndex = baseId.endsWith(QStringLiteral("next")) ? 1 : 0;
                const unsigned int* pixels = nullptr;
                int width = 0;
                int height = 0;
                if (g_windowMgr.m_selectCharWnd->GetQtPageButtonBitmap(pageIndex, &pixels, &width, &height)
                    && pixels && width > 0 && height > 0) {
                    const QImage source(
                        reinterpret_cast<const uchar*>(pixels),
                        width,
                        height,
                        width * static_cast<int>(sizeof(unsigned int)),
                        QImage::Format_ARGB32);
                    image = source.copy();
                }
            }
        } else if (baseId.startsWith(QStringLiteral("item/"))) {
            bool ok = false;
            const unsigned int itemId = baseId.mid(QStringLiteral("item/").size()).toUInt(&ok);
            if (ok) {
                const bool identified = !id.contains(QStringLiteral("identified=0"));
                TryBuildItemIconImage(itemId, identified, &image);
            }
        } else if (baseId.startsWith(QStringLiteral("collection/"))) {
            bool ok = false;
            const unsigned int itemId = baseId.mid(QStringLiteral("collection/").size()).toUInt(&ok);
            if (ok) {
                const bool identified = !id.contains(QStringLiteral("identified=0"));
                TryBuildItemCollectionImage(itemId, identified, &image);
            }
        } else if (baseId.startsWith(QStringLiteral("illust/"))) {
            bool ok = false;
            const unsigned int itemId = baseId.mid(QStringLiteral("illust/").size()).toUInt(&ok);
            if (ok) {
                TryBuildItemIllustImage(itemId, &image);
            }
        } else if (baseId.startsWith(QStringLiteral("skill/"))) {
            bool ok = false;
            const int skillId = baseId.mid(QStringLiteral("skill/").size()).toInt(&ok);
            if (ok) {
                TryBuildSkillIconImage(skillId, &image);
                const QUrlQuery query(queryPos >= 0 ? id.mid(queryPos + 1) : QString());
                const QString symbol = query.queryItemValue(QStringLiteral("symbol"));
                if (image.isNull() && !symbol.isEmpty() && std::all_of(symbol.begin(), symbol.end(), [](QChar c) {
                    return (c.isLetterOrNumber() && c.unicode() < 128) || c == QLatin1Char('_');
                })) {
                    const std::string file = "texture\\\xC0\xAF\xC0\xFA\xC0\xCE\xC5\xCD\xC6\xE4\xC0\xCC\xBD\xBA\\item\\"
                        + symbol.toLower().toStdString() + ".bmp";
                    TryBuildGameImageWithBitmapRes(file, true, &image);
                    if (image.isNull()) TryBuildGameImageWithBitmapRes("data\\" + file, true, &image);
                }
                if (image.isNull() && !symbol.isEmpty()) {
                    image = QImage(32,32,QImage::Format_ARGB32); image.fill(Qt::transparent);
                    QPainter painter(&image); painter.setPen(QColor(120,130,140));
                    painter.drawRoundedRect(2,2,27,27,4,4); painter.drawText(image.rect(),Qt::AlignCenter,QStringLiteral("?"));
                }
                if (!image.isNull() && query.queryItemValue(QStringLiteral("grey")) == QStringLiteral("1")) {
                    image = image.convertToFormat(QImage::Format_ARGB32);
                    for (int y = 0; y < image.height(); ++y) {
                        auto* row = reinterpret_cast<QRgb*>(image.scanLine(y));
                        for (int x = 0; x < image.width(); ++x) {
                            const int grey = qGray(row[x]); row[x] = qRgba(grey,grey,grey,qAlpha(row[x]));
                        }
                    }
                }
            }
        } else if (baseId.startsWith(QStringLiteral("status/"))) {
            bool ok = false;
            const int statusType = baseId.mid(QStringLiteral("status/").size()).toInt(&ok);
            if (ok) {
                TryBuildStatusIconImage(statusType, &image);
            }
        } else if (baseId == QStringLiteral("stylistpreview")) {
            if (const auto* menu = g_windowMgr.m_npcMenuWnd; menu && menu->Stylist())
                image = menu->Stylist()->preview;
        } else if (baseId == QStringLiteral("inspectpreview")) {
            const auto& inspection = ro::commerce::state;
            if (inspection.equipment.visible && inspection.equipmentLook.sex <= 1)
                UIEquipWnd::BuildQtPreviewImage(&image, inspection.equipmentLook);
        } else if (baseId == QStringLiteral("equippreview")) {
            const UIEquipWnd* const equipWnd = g_windowMgr.m_equipWnd;
            if (equipWnd && equipWnd->m_show != 0 && !equipWnd->IsMiniMode()) {
                equipWnd->BuildQtPreviewImage(&image);
            }
        } else if (baseId == QStringLiteral("wallpaper")) {
            if (g_windowMgr.m_wallpaperSurface && g_windowMgr.m_wallpaperSurface->HasSoftwarePixels()) {
                const unsigned int width = g_windowMgr.m_wallpaperSurface->m_w;
                const unsigned int height = g_windowMgr.m_wallpaperSurface->m_h;
                const unsigned int* pixels = g_windowMgr.m_wallpaperSurface->GetSoftwarePixels();
                if (pixels && width > 0 && height > 0) {
                    const QImage source(
                        reinterpret_cast<const uchar*>(pixels),
                        static_cast<int>(width),
                        static_cast<int>(height),
                        static_cast<int>(width * sizeof(unsigned int)),
                        QImage::Format_ARGB32);
                    image = source.copy();
                }
            }

            if (image.isNull()) {
                const int fallbackWidth = requestedSize.isValid() && requestedSize.width() > 0 ? requestedSize.width() : 2;
                const int fallbackHeight = requestedSize.isValid() && requestedSize.height() > 0 ? requestedSize.height() : 2;
                image = QImage(fallbackWidth, fallbackHeight, QImage::Format_ARGB32_Premultiplied);
                image.fill(QColor(22, 26, 34));
            }
        }

        int previewRegions = 0;
        const bool character = baseId == QStringLiteral("stylistpreview") || baseId == QStringLiteral("charselectpanel")
            || baseId == QStringLiteral("makecharpanel") || baseId == QStringLiteral("equippreview") || baseId == QStringLiteral("inspectpreview");
        const double composed = requestStartMs ? QtUiNowMs() : 0;
        bool previewHit = false;
        ro::qtui::PreviewTiming timing;
        if (character) {
            const auto& settings = GetCachedGraphicsSettings();
            static thread_local std::array<ro::qtui::PreviewImageCache, 5> previews;
            const size_t slot = baseId == QStringLiteral("stylistpreview") ? 4 : baseId == QStringLiteral("charselectpanel") ? 0 :
                                baseId == QStringLiteral("makecharpanel") ? 1 : baseId == QStringLiteral("inspectpreview") ? 3 : 2;
            image = previews[slot].render(image, requestedSize, settings.textureUpscaleFactor,
                static_cast<unsigned>(settings.textureUpscaleAlgorithm),
                settings.spriteFilter == SpriteFilterMode::Smooth ? Qt::SmoothTransformation : Qt::FastTransformation,
                previewHit, slot == 0, &previewRegions, requestStartMs ? &timing : nullptr);
        } else if (!image.isNull() && requestedSize.isValid() && !requestedSize.isEmpty()) {
            const bool smooth = baseId.startsWith(QStringLiteral("item/"))
                && GetCachedGraphicsSettings().spriteFilter == SpriteFilterMode::Smooth;
            image = image.scaled(requestedSize, Qt::IgnoreAspectRatio, smooth ? Qt::SmoothTransformation : Qt::FastTransformation);
        }
        if (requestStartMs && (character || requestKind == QtUiImageRequestKind::Panel)) {
            const double end = QtUiNowMs();
            static thread_local unsigned requests = 0, hits = 0;
            hits += previewHit;
            if (++requests % 64 == 1 || end - requestStartMs >= 1.0)
                DbgAlways("[QtPreviewPerf] panel=%s requests=%u hits=%u hit=%d compose=%.3fms scale=%.3fms regions=%d prepare=%.3fms filter=%.3fms paint=%.3fms resize=%.3fms\n",
                    baseId.toUtf8().constData(), requests, hits, int(previewHit),
                    composed - requestStartMs, end - composed, previewRegions,
                    timing.prepare, timing.filter, timing.paint, timing.resize);
        }

        if (size) {
            *size = image.size();
        }
        RecordQtUiImageRequest(requestKind, QtUiNowMs() - requestStartMs);
        return image;
    }
};

void BlendQtImageOntoBgraBuffer(const QImage& source, void* bgraPixels, int width, int height, int pitch)
{
    if (!bgraPixels || width <= 0 || height <= 0 || pitch < width * static_cast<int>(sizeof(unsigned int))) {
        return;
    }

    const QImage straightSource = source.convertToFormat(QImage::Format_ARGB32);
    const int copyWidth = (std::min)(width, straightSource.width());
    const int copyHeight = (std::min)(height, straightSource.height());
    if (copyWidth <= 0 || copyHeight <= 0) {
        return;
    }

    unsigned char* dstBytes = static_cast<unsigned char*>(bgraPixels);
    for (int y = 0; y < copyHeight; ++y) {
        const QRgb* srcRow = reinterpret_cast<const QRgb*>(straightSource.constScanLine(y));
        unsigned int* dstRow = reinterpret_cast<unsigned int*>(dstBytes + static_cast<size_t>(y) * static_cast<size_t>(pitch));
        for (int x = 0; x < copyWidth; ++x) {
            const unsigned int src = srcRow[x];
            const unsigned int srcA = (src >> 24) & 0xFFu;
            if (srcA == 0u) {
                continue;
            }

            const unsigned int dst = dstRow[x];
            const unsigned int dstA = (dst >> 24) & 0xFFu;

            const unsigned int srcR = (src >> 16) & 0xFFu;
            const unsigned int srcG = (src >> 8) & 0xFFu;
            const unsigned int srcB = src & 0xFFu;

            const unsigned int dstR = (dst >> 16) & 0xFFu;
            const unsigned int dstG = (dst >> 8) & 0xFFu;
            const unsigned int dstB = dst & 0xFFu;

            const unsigned int invSrcA = 255u - srcA;
            const unsigned int outA = srcA + (dstA * invSrcA + 127u) / 255u;
            if (outA == 0u) {
                dstRow[x] = 0u;
                continue;
            }

            const unsigned int outPremulR = srcR * srcA + (dstR * dstA * invSrcA + 127u) / 255u;
            const unsigned int outPremulG = srcG * srcA + (dstG * dstA * invSrcA + 127u) / 255u;
            const unsigned int outPremulB = srcB * srcA + (dstB * dstA * invSrcA + 127u) / 255u;

            const unsigned int outR = (outPremulR + outA / 2u) / outA;
            const unsigned int outG = (outPremulG + outA / 2u) / outA;
            const unsigned int outB = (outPremulB + outA / 2u) / outA;

            dstRow[x] = (outA << 24)
                | ((outR & 0xFFu) << 16)
                | ((outG & 0xFFu) << 8)
                | (outB & 0xFFu);
        }
    }
}

class QtUiRuntimeHost {
public:
    bool needsRender() const { return m_active && m_sceneDirty; }
    bool initialize(RoNativeWindowHandle mainWindow)
    {
        if (m_active) {
            return true;
        }
        if (!IsEnabledInEnvironment()) {
            return false;
        }

        m_mainWindow = mainWindow;
        if (!ensureApplication()) {
            return false;
        }
        if (!ensureScene()) {
            shutdown();
            return false;
        }

        m_active = true;
        DbgLog("[QtUi] Enabled offscreen Qt Quick runtime.\n");
        return true;
    }

    void shutdown()
    {
        m_active = false;
        m_eventsPumped = false;
        m_chatInput.setScene(nullptr,nullptr);
        m_nativeGraphicsInitialized = false;
        m_nativeTargetMirrorVertically = false;
        m_nativeGraphicsBackend = RenderBackendType::LegacyDirect3D7;
        m_nativeOverlayBackend = RenderBackendType::LegacyDirect3D7;

        if (m_renderControl) {
            m_renderControl->invalidate();
        }
        if (m_quickWindow) {
            m_quickWindow->setGraphicsDevice(QQuickGraphicsDevice());
            m_quickWindow->setRenderTarget(QQuickRenderTarget());
        }

        delete m_rootItem;
        m_rootItem = nullptr;

        delete m_engine;
        m_engine = nullptr;

        delete m_quickWindow;
        m_quickWindow = nullptr;
        m_nativeTarget = {};

        delete m_renderControl;
        m_renderControl = nullptr;

    #if RO_PLATFORM_WINDOWS && RO_HAS_NATIVE_D3D12
        delete m_qtRhi;
        m_qtRhi = nullptr;
    #endif

        delete m_vulkanInstance;
        m_vulkanInstance = nullptr;

        delete m_stateAdapter;
        m_stateAdapter = nullptr;

        if (m_ownedApplication) {
            delete m_application;
            m_application = nullptr;
            m_ownedApplication = false;
        } else {
            m_application = nullptr;
        }

        m_renderImage = QImage();
    }

    void pumpFrameEvents()
    {
        const double start = QtUiNowMs();
        processEvents();
        m_eventsPumped = m_active && m_application;
        if (start) {
            const double ms = QtUiNowMs() - start;
            if (ms > 4.0) DbgLog("[QtUiPerf] pre-update event dispatch=%.3fms\n", ms);
        }
    }

    void processEvents()
    {
        if (!m_active || !m_application) {
            return;
        }
        QCoreApplication::sendPostedEvents(nullptr, 0);
        QCoreApplication::processEvents(QEventLoop::AllEvents, 0);
    }

    void notifyWindowMessage(RoWindowMessage msg, RoWindowWParam wParam, RoWindowLParam lParam)
    {
#if !RO_PLATFORM_WINDOWS
        if (msg == WM_MOUSELEAVE || msg == WM_CANCELMODE) {
            m_mouseX = m_mouseY = -1;
            m_panelHover.update(m_quickWindow, false, {});
        }
#endif
        switch (msg) {
        case WM_CAPTURECHANGED:
        case WM_CANCELMODE:
#if !RO_PLATFORM_WINDOWS
            // WinMain already cancels native grabs before dispatching to Qt.
            g_windowMgr.CancelPointerCapture();
#endif
            break;
        case WM_MOUSEMOVE:
            m_mouseX = GetLParamX(lParam);
            m_mouseY = GetLParamY(lParam);
            m_lastInput = QStringLiteral("Mouse move %1,%2").arg(m_mouseX).arg(m_mouseY);
            break;
        case WM_LBUTTONDOWN:
            m_lastInput = QStringLiteral("Left click %1,%2")
                .arg(GetLParamX(lParam))
                .arg(GetLParamY(lParam));
            break;
        case WM_RBUTTONDOWN:
            m_lastInput = QStringLiteral("Right click %1,%2")
                .arg(GetLParamX(lParam))
                .arg(GetLParamY(lParam));
            break;
        case WM_MOUSEWHEEL:
            m_lastInput = QStringLiteral("Mouse wheel %1").arg(GetWheelDelta(wParam));
            break;
        case WM_KEYDOWN:
            m_lastInput = QStringLiteral("Key down VK %1").arg(static_cast<unsigned int>(wParam));
            break;
        case WM_CHAR:
            m_lastInput = QStringLiteral("Char '%1'").arg(QChar(static_cast<unsigned short>(wParam)));
            break;
        default:
            break;
        }
        if (m_stateAdapter && !m_lastInput.isEmpty()) {
            m_stateAdapter->setLastInput(m_lastInput);
        }
    }

    void beginChatSelection(int kind, RoWindowLParam point)
    {
        if (!m_rootItem) return;
        QVariant started;
        QMetaObject::invokeMethod(m_rootItem, "beginChatSelection", Q_RETURN_ARG(QVariant, started),
            Q_ARG(QVariant, kind), Q_ARG(QVariant, GetLParamX(point)), Q_ARG(QVariant, GetLParamY(point)));
        m_selectingChat = started.toBool();
    }

    bool handlePanelEditorEvent(QEvent* event)
    {
        if (!m_active || HasFrontMenuUiVisible() || g_windowMgr.HasGameplayInputModal()
            || !g_windowMgr.CanRouteQtChatInput()
            || (g_windowMgr.m_guildWnd && g_windowMgr.m_guildWnd->GetGuildCombo()))
            return false;
        // Preserve the history selection shortcut before the active chat editor
        // can consume Copy. The normal window message path copies the transcript.
        if (event->type() == QEvent::KeyPress && static_cast<QKeyEvent*>(event)->matches(QKeySequence::Copy)
            && m_rootItem && !m_rootItem->property("selectedChatText").toString().isEmpty())
            return false;
        return m_chatInput.handlePanelEditorEvent(event);
    }

    bool handleWindowMessage(RoWindowMessage msg, RoWindowWParam wParam, RoWindowLParam lParam)
    {
        notifyWindowMessage(msg, wParam, lParam);
        if (!m_active) {
            return false;
        }

        const bool chatEnabled=!HasFrontMenuUiVisible() && !g_windowMgr.HasGameplayInputModal() && g_windowMgr.CanRouteQtChatInput() && g_windowMgr.m_chatWnd && g_windowMgr.m_chatWnd->m_show!=0;
        // Observe native history gestures without taking capture from either
        // chat window. QML maps raw scene coordinates through the UI scale.
        if (m_rootItem) {
            if (msg == WM_LBUTTONDOWN || msg == WM_LBUTTONDBLCLK || msg == WM_RBUTTONDOWN
                || (msg == WM_KEYDOWN && wParam == VK_ESCAPE)) {
                m_selectingChat = false;
                QMetaObject::invokeMethod(m_rootItem, "clearChatSelection");
            }
            if (m_selectingChat && (msg == WM_MOUSEMOVE || msg == WM_LBUTTONUP)) {
                QMetaObject::invokeMethod(m_rootItem, "extendChatSelection",
                    Q_ARG(QVariant, GetLParamX(lParam)), Q_ARG(QVariant, GetLParamY(lParam)));
            }
            if (msg == WM_LBUTTONUP || msg == WM_CAPTURECHANGED || msg == WM_CANCELMODE)
                m_selectingChat = false;
            if (chatEnabled && msg == WM_KEYDOWN && wParam == 'C') {
                const auto text = m_rootItem->property("selectedChatText").toString();
                const auto modifiers = QGuiApplication::queryKeyboardModifiers();
                if (!text.isEmpty() && modifiers.testFlag(Qt::ControlModifier)
                    && !modifiers.testFlag(Qt::AltModifier)) {
                    QGuiApplication::clipboard()->setText(text);
                    return true;
                }
            }
        }
        const auto* skillChoice = g_windowMgr.m_skillSelectWnd;
        const bool productionConfirmation = skillChoice && skillChoice->m_show && skillChoice->IsProductionConfirmation();
        const bool pointerMessage=msg==WM_MOUSEMOVE || msg==WM_LBUTTONDOWN || msg==WM_LBUTTONUP || msg==WM_LBUTTONDBLCLK || msg==WM_RBUTTONDOWN || msg==WM_RBUTTONUP || msg==WM_MOUSEWHEEL;
        int pointerX = GetUiLogicalX(lParam), pointerY = GetUiLogicalY(lParam);
#if RO_PLATFORM_WINDOWS
        if (msg == WM_MOUSEWHEEL) {
            POINT point{GetLParamX(lParam), GetLParamY(lParam)};
            if (!ScreenToClient(reinterpret_cast<HWND>(m_mainWindow), &point)) {
                DbgError("[QtUi] cannot convert wheel coordinates (error %lu)\n", GetLastError());
                return false;
            }
            pointerX = UiScaleRawToLogicalCoordinate(point.x);
            pointerY = UiScaleRawToLogicalCoordinate(point.y);
        }
#endif
        if (msg == WM_LBUTTONDOWN || msg == WM_LBUTTONDBLCLK) {
            g_windowMgr.DismissSourceComboOutside(pointerX, pointerY);
        }
        // The native modal owns capture and keys, including clicks over
        // credentials, server rows and character cards.
        if (HasFrontMenuUiVisible() && g_windowMgr.m_modalWindow) {
            m_menuPointerCaptureTarget = MenuPointerCaptureTarget::None;
            return false;
        }
        // Options uses native window input. Do not let the front menu hit-test
        // server rows or credentials behind the dialog.
        if (pointerMessage && g_windowMgr.m_loginWnd && g_windowMgr.m_loginWnd->m_show
            && g_windowMgr.m_optionWnd && g_windowMgr.m_optionWnd->m_show) {
            return false;
        }
        // A popup dismissal consumes the whole click, including the release over the world.
        if((msg==WM_LBUTTONUP || msg==WM_RBUTTONUP || msg==WM_CANCELMODE || msg==WM_CAPTURECHANGED)
            && contextMenuInput::ConsumeRelease())return true;
        UIWindow* contextPopup=g_windowMgr.m_chatRoomMenuWnd;
        if(!contextPopup)contextPopup=dynamic_cast<UIPetCommandMenu*>(g_windowMgr.m_editWindow);
        if(contextPopup && contextPopup->m_show && !HasFrontMenuUiVisible() && !g_windowMgr.HasGameplayInputModal()){
            if((msg==WM_KEYDOWN || msg==WM_SYSKEYDOWN) && (wParam==VK_UP || wParam==VK_DOWN || wParam==VK_RETURN || wParam==VK_ESCAPE)){
                contextPopup->OnKeyDown(static_cast<int>(wParam));
                if(m_stateAdapter)m_stateAdapter->syncChat();return true;
            }
            if((msg==WM_LBUTTONDOWN || msg==WM_RBUTTONDOWN || msg==WM_LBUTTONDBLCLK)
                && contextMenuInput::DismissOutside(pointerX,pointerY)){
                if(m_stateAdapter)m_stateAdapter->syncChat();return true;
            }
        }
        // Level badges render above gameplay windows, including chat. Own the
        // full gesture so releasing outside a badge cannot trigger a world click.
        const bool baseBadge = m_menuPointerCaptureTarget == MenuPointerCaptureTarget::NotifyLevelUp;
        if (baseBadge || m_menuPointerCaptureTarget == MenuPointerCaptureTarget::NotifyJobLevelUp) {
            if (msg == WM_LBUTTONUP || msg == WM_CANCELMODE || msg == WM_CAPTURECHANGED) {
                m_menuPointerCaptureTarget = MenuPointerCaptureTarget::None;
                if (msg == WM_LBUTTONUP) {
                    ReleaseCapture();
                    auto* badge = baseBadge ? g_windowMgr.m_notifyLevelUpWnd : g_windowMgr.m_notifyJobLevelUpWnd;
                    if (badge && !HasFrontMenuUiVisible() && !g_windowMgr.HasGameplayInputModal())
                        badge->HandleQtMouseUp(pointerX, pointerY);
                    return true;
                }
            } else if (pointerMessage) return true;
        }
        if ((msg == WM_LBUTTONDOWN || msg == WM_LBUTTONDBLCLK)
            && !HasFrontMenuUiVisible() && !g_windowMgr.HasGameplayInputModal()
            && !g_windowMgr.m_captureWindow && !m_chatInput.pointerCaptured()
            && (!g_windowMgr.m_chatWnd || !g_windowMgr.m_chatWnd->IsQtPointerCaptured())
            && !g_windowMgr.HasNativePopupAtPoint(pointerX, pointerY)) {
            auto* base = g_windowMgr.m_notifyLevelUpWnd;
            auto* job = g_windowMgr.m_notifyJobLevelUpWnd;
            if (base && base->HandleQtMouseDown(pointerX, pointerY))
                m_menuPointerCaptureTarget = MenuPointerCaptureTarget::NotifyLevelUp;
            else if (job && job->HandleQtMouseDown(pointerX, pointerY))
                m_menuPointerCaptureTarget = MenuPointerCaptureTarget::NotifyJobLevelUp;
            if (m_menuPointerCaptureTarget == MenuPointerCaptureTarget::NotifyLevelUp
                || m_menuPointerCaptureTarget == MenuPointerCaptureTarget::NotifyJobLevelUp) {
                SetCapture(reinterpret_cast<HWND>(m_mainWindow));
                return true;
            }
        }
        // Resolve the front native owner independently of chat keyboard focus.
        // Its description child and scrollbar share one scaled Qt viewport.
        if (pointerMessage && !g_windowMgr.m_captureWindow
            && (!g_windowMgr.m_chatWnd || !g_windowMgr.m_chatWnd->IsQtPointerCaptured())) {
            const char* scrollTarget = nullptr;
            UIWindow* scrollOwner = nullptr;
            if ((msg == WM_MOUSEWHEEL || msg == WM_LBUTTONDOWN || msg == WM_LBUTTONDBLCLK)
                && !HasFrontMenuUiVisible() && !g_windowMgr.HasGameplayInputModal(false, true)) {
                for (auto it = g_windowMgr.m_children.rbegin(); it != g_windowMgr.m_children.rend(); ++it) {
                    auto* owner = *it;
                    if (!owner || !owner->HitTestDeep(pointerX, pointerY)) continue;
                    scrollOwner = owner;
                    if (owner == g_windowMgr.m_itemInfoWnd) scrollTarget = "itemInfoDescriptionViewport";
                    else if (owner == g_windowMgr.m_cardInfoWnd) scrollTarget = "cardInfoDescriptionViewport";
                    else if (owner == g_windowMgr.m_guildWnd && !g_windowMgr.HasGameplayInputModal())
                        scrollTarget = "guildScroll";
                    break;
                }
            }
            if (m_chatInput.handleScroll(m_mainWindow, msg, wParam, lParam, scrollTarget)) {
                if (scrollOwner && (msg == WM_LBUTTONDOWN || msg == WM_LBUTTONDBLCLK))
                    g_windowMgr.RaiseWindow(scrollOwner);
                return true;
            }
        }
        auto* qtPanel = pointerMessage ? g_windowMgr.QtPanelAt(pointerX, pointerY) : nullptr;
        const bool chatTarget = pointerMessage && g_windowMgr.IsQtChatPointerTarget(pointerX, pointerY);
        const bool chatCaptured = g_windowMgr.m_chatWnd && g_windowMgr.m_chatWnd->IsQtPointerCaptured();
        const bool chatPointerEnabled = !g_windowMgr.m_captureWindow && chatTarget;
        if (chatPointerEnabled && !HasFrontMenuUiVisible() && (msg == WM_LBUTTONDOWN || msg == WM_LBUTTONDBLCLK)) {
            g_windowMgr.RaiseWindow(g_windowMgr.m_chatWnd);
        }
        const bool commerceEnabled=!HasFrontMenuUiVisible() && !g_windowMgr.HasGameplayInputModal(pointerMessage) && ro::commerce::HasInput();
        const bool guildEnabled=commerceEnabled || (!HasFrontMenuUiVisible() && !g_windowMgr.HasGameplayInputModal() && g_windowMgr.CanRouteQtChatInput() && g_windowMgr.m_guildWnd && g_windowMgr.m_guildWnd->m_show!=0);
        if(g_windowMgr.m_guildWnd && guildEnabled && (msg==WM_LBUTTONDOWN || msg==WM_LBUTTONDBLCLK) && g_windowMgr.m_chatWnd) {
            const auto* guild=g_windowMgr.m_guildWnd;
            const int x=GetUiLogicalX(lParam),y=GetUiLogicalY(lParam);
            if(x>=guild->m_x && x<guild->m_x+guild->m_w && y>=guild->m_y && y<guild->m_y+guild->m_h)
                g_windowMgr.m_chatWnd->ClearInputFocus();
        }
        if(!chatEnabled && g_windowMgr.m_chatWnd && g_windowMgr.m_chatWnd->IsInputActive()) {
            g_windowMgr.m_chatWnd->ClearInputFocus();
            if(m_stateAdapter)m_stateAdapter->syncChat();
        }
        const bool auxiliaryEnabled = !HasFrontMenuUiVisible() && !g_windowMgr.HasGameplayInputModal() && g_windowMgr.CanRouteQtChatInput();
        if (auxiliaryEnabled && (msg == WM_LBUTTONDOWN || msg == WM_MOUSEMOVE || msg == WM_LBUTTONUP)) {
            const auto isAuxiliary = [](const UIWindow* window) {
                return window && (window == g_windowMgr.m_subChatWndST || window == g_windowMgr.m_subChatWndBT
                    || window == g_windowMgr.m_subChatMiniWnd || window == g_windowMgr.m_battleMsgOptionWnd);
            };
            const int x = GetUiLogicalX(lParam), y = GetUiLogicalY(lParam);
            const bool captured = isAuxiliary(g_windowMgr.m_captureWindow);
            if (captured || (!m_chatInput.pointerCaptured() && !g_windowMgr.m_captureWindow && (!g_windowMgr.m_chatWnd || !g_windowMgr.m_chatWnd->IsQtPointerCaptured())
                && g_windowMgr.IsChatAuxiliaryAtPoint(x, y))) {
                if (msg == WM_LBUTTONDOWN) {
                    g_windowMgr.OnLBtnDown(x, y);
                    if (auto* history = dynamic_cast<UISubChatHisWnd*>(g_windowMgr.m_captureWindow))
                        beginChatSelection(history->GetKind(), lParam);
                    // A close button may delete its owner during mouse-down.
                    if (g_windowMgr.m_captureWindow) SetCapture(reinterpret_cast<HWND>(m_mainWindow));
                } else if (msg == WM_LBUTTONUP) {
                    g_windowMgr.OnLBtnUp(x, y);
                    if (GetCapture() == reinterpret_cast<HWND>(m_mainWindow)) ReleaseCapture();
                } else {
                    g_windowMgr.OnMouseMove(x, y);
                    // syncGameplay publishes the latest history geometry once per rendered frame.
                    // Avoid rebuilding every chat-related panel at the mouse polling rate.
                    if (captured && (g_windowMgr.m_captureWindow == g_windowMgr.m_subChatWndST
                        || g_windowMgr.m_captureWindow == g_windowMgr.m_subChatWndBT)) return true;
                }
                if (m_stateAdapter) m_stateAdapter->syncChat();
                return true;
            }
        }
        const bool nativePointerCapture=chatCaptured || g_windowMgr.m_captureWindow;
        const bool nativePopup=pointerMessage && g_windowMgr.HasNativePopupAtPoint(pointerX,pointerY);
        if (g_windowMgr.m_loginWnd && g_windowMgr.m_loginWnd->GetProviderCombo() && pointerMessage
            && (nativePopup || nativePointerCapture)) {
            return false;
        }
        if (((g_windowMgr.m_loginWnd && g_windowMgr.m_loginWnd->GetProviderCombo())
                || (guildEnabled && g_windowMgr.m_guildWnd && g_windowMgr.m_guildWnd->GetGuildCombo()))
            && (msg == WM_KEYDOWN || msg == WM_SYSKEYDOWN)
            && (wParam == VK_UP || wParam == VK_DOWN || wParam == VK_RETURN || wParam == VK_ESCAPE)) {
            g_windowMgr.OnKeyDown(static_cast<int>(wParam));
            return true;
        }
        const bool cutinPointerEnabled = !HasFrontMenuUiVisible()
            && !g_windowMgr.HasGameplayInputModal(false, true);
        const bool handledInput = !(nativePopup && !m_chatInput.pointerCaptured()) && !(nativePointerCapture && pointerMessage)
            && m_chatInput.handle(m_mainWindow, msg, wParam, lParam, chatEnabled, guildEnabled,
                chatPointerEnabled, cutinPointerEnabled, qtPanel != nullptr);
        if (msg == WM_LBUTTONUP && qtPanel && qtPanel == g_windowMgr.m_guildWnd
            && g_windowMgr.m_guildWnd->tab == 2 && DebugLogEnabled(DebugLogPerformance)) {
            const auto* focus = m_quickWindow->activeFocusItem();
            DbgLog("[GuildPositions] click handled=%d focus=%s editable=%d caret=%d\n",
                handledInput, focus ? qPrintable(focus->objectName()) : "none",
                focus && focus->flags().testFlag(QQuickItem::ItemAcceptsInputMethod)
                    && !focus->property("readOnly").toBool(),
                focus && focus->property("cursorVisible").toBool());
        }
#if !RO_PLATFORM_WINDOWS
        if (msg == WM_MOUSEMOVE) {
            const bool overPanel = qtPanel && !nativePointerCapture && !nativePopup
                && !HasFrontMenuUiVisible() && !g_windowMgr.HasGameplayInputModal(true);
            if (handledInput) m_panelHover.noteDeliveredMove();
            else m_panelHover.update(m_quickWindow, overPanel, QPointF(m_mouseX, m_mouseY));
        }
#endif
        if (handledInput) {
            if (qtPanel && (msg == WM_LBUTTONDOWN || msg == WM_LBUTTONDBLCLK))
                g_windowMgr.RaiseWindow(qtPanel);
            if (m_stateAdapter && msg != WM_MOUSEMOVE) m_stateAdapter->syncChat();
            return true;
        }

        switch (msg) {
        case WM_MOUSEMOVE:
            if (g_windowMgr.m_selectServerWnd && g_windowMgr.m_selectServerWnd->m_show != 0) {
                g_windowMgr.m_selectServerWnd->OnMouseMove(
                    GetUiLogicalX(lParam),
                    GetUiLogicalY(lParam));
                return true;
            }
            if (!HasFrontMenuUiVisible() && (!nativePopup || chatCaptured)
                && g_windowMgr.m_chatWnd
                && g_windowMgr.m_chatWnd->m_show != 0
                && (chatCaptured || chatPointerEnabled)) {
                return g_windowMgr.m_chatWnd->HandleQtMouseMove(
                    GetUiLogicalX(lParam),
                    GetUiLogicalY(lParam));
            }
            return false;

        case WM_LBUTTONDBLCLK:
            if (g_windowMgr.m_selectCharWnd
                && g_windowMgr.m_selectCharWnd->m_show != 0
                && g_windowMgr.m_selectCharWnd->HandleQtDoubleClick(
                    GetUiLogicalX(lParam),
                    GetUiLogicalY(lParam))) {
                m_menuPointerCaptureTarget = MenuPointerCaptureTarget::None;
                return true;
            }
            if (!HasFrontMenuUiVisible()) {
                g_windowMgr.OnLBtnDblClk(
                    GetUiLogicalX(lParam),
                    GetUiLogicalY(lParam));
                return true;
            }
            [[fallthrough]];

        case WM_LBUTTONDOWN:
            if (g_windowMgr.m_makeCharWnd
                && g_windowMgr.m_makeCharWnd->m_show != 0
                && g_windowMgr.m_makeCharWnd->HandleQtMouseDown(
                    GetUiLogicalX(lParam),
                    GetUiLogicalY(lParam))) {
                m_menuPointerCaptureTarget = MenuPointerCaptureTarget::MakeChar;
                return true;
            }
            if (g_windowMgr.m_selectServerWnd
                && g_windowMgr.m_selectServerWnd->m_show != 0
                && g_windowMgr.m_selectServerWnd->HandleQtMouseDown(
                    GetUiLogicalX(lParam),
                    GetUiLogicalY(lParam))) {
                m_menuPointerCaptureTarget = MenuPointerCaptureTarget::ServerSelect;
                return true;
            }
            if (g_windowMgr.m_selectCharWnd
                && g_windowMgr.m_selectCharWnd->m_show != 0
                && g_windowMgr.m_selectCharWnd->HandleQtMouseDown(
                    GetUiLogicalX(lParam),
                    GetUiLogicalY(lParam))) {
                m_menuPointerCaptureTarget = MenuPointerCaptureTarget::CharSelect;
                return true;
            }
            if (g_windowMgr.m_loginWnd
                && g_windowMgr.m_loginWnd->m_show != 0
                && g_windowMgr.m_loginWnd->HandleQtMouseDown(
                    GetUiLogicalX(lParam),
                    GetUiLogicalY(lParam))) {
                m_menuPointerCaptureTarget = MenuPointerCaptureTarget::Login;
                return true;
            }
            if (!HasFrontMenuUiVisible() && !(productionConfirmation && nativePopup)
                && g_windowMgr.m_chatWnd
                && g_windowMgr.m_chatWnd->m_show != 0) {
                const int logicalX = GetUiLogicalX(lParam);
                const int logicalY = GetUiLogicalY(lParam);
                if (!chatPointerEnabled) {
                    g_windowMgr.m_chatWnd->SetWindowFocused(false);
                }
                if (g_windowMgr.m_chatWnd->IsInputActive()
                    && (!chatPointerEnabled || !g_windowMgr.m_chatWnd->IsQtMainPanelPoint(logicalX, logicalY))) {
                    g_windowMgr.m_chatWnd->ClearInputFocus();
                }
                if (chatPointerEnabled && g_windowMgr.m_chatWnd->HandleQtMouseDown(logicalX, logicalY)) {
                    if (msg == WM_LBUTTONDOWN) beginChatSelection(-1, lParam);
                    if (g_windowMgr.m_chatWnd->IsQtPointerCaptured()) SetCapture(reinterpret_cast<HWND>(m_mainWindow));
                    return true;
                }
            }
            return false;

        case WM_LBUTTONUP:
            if (m_menuPointerCaptureTarget == MenuPointerCaptureTarget::MakeChar) {
                if (g_windowMgr.m_makeCharWnd
                    && g_windowMgr.m_makeCharWnd->m_show != 0) {
                    g_windowMgr.m_makeCharWnd->HandleQtMouseUp(
                        GetUiLogicalX(lParam),
                        GetUiLogicalY(lParam));
                }
                m_menuPointerCaptureTarget = MenuPointerCaptureTarget::None;
                return true;
            }
            if (m_menuPointerCaptureTarget == MenuPointerCaptureTarget::CharSelect) {
                if (g_windowMgr.m_selectCharWnd
                    && g_windowMgr.m_selectCharWnd->m_show != 0
                    && g_windowMgr.m_selectCharWnd->HandleQtMouseUp(
                        GetUiLogicalX(lParam),
                        GetUiLogicalY(lParam))) {
                }
                m_menuPointerCaptureTarget = MenuPointerCaptureTarget::None;
                return true;
            }
            if (m_menuPointerCaptureTarget != MenuPointerCaptureTarget::None) {
                m_menuPointerCaptureTarget = MenuPointerCaptureTarget::None;
                return true;
            }
            if (!HasFrontMenuUiVisible() && (!nativePopup || chatCaptured)
                && g_windowMgr.m_chatWnd
                && g_windowMgr.m_chatWnd->m_show != 0
                && (chatCaptured || chatPointerEnabled)
                && g_windowMgr.m_chatWnd->HandleQtMouseUp(
                    GetUiLogicalX(lParam),
                    GetUiLogicalY(lParam))) {
                if (GetCapture() == reinterpret_cast<HWND>(m_mainWindow)) ReleaseCapture();
                return true;
            }
            return false;

        case WM_MOUSEWHEEL:
            if (!HasFrontMenuUiVisible() && !nativePopup && chatPointerEnabled
                && g_windowMgr.m_chatWnd
                && g_windowMgr.m_chatWnd->m_show != 0
                && g_windowMgr.m_chatWnd->HandleQtWheel(
                    GetWheelDelta(wParam),
                    pointerX,
                    pointerY)) {
                return true;
            }
            return false;

        case WM_CHAR:
            if (HasFrontMenuUiVisible()) {
#if defined(_WIN32)
                const QChar unit(static_cast<ushort>(wParam));
                if (unit.isHighSurrogate()) {
                    m_frontHighSurrogate = unit;
                    return true;
                }
                QString text;
                if (unit.isLowSurrogate() && m_frontHighSurrogate.isHighSurrogate())
                    text.append(m_frontHighSurrogate);
                m_frontHighSurrogate = QChar();
                text.append(unit);
                const auto bytes = text.toUtf8();
                for(char byte:bytes)g_windowMgr.OnChar(byte);
#else
                // QtPlatformWindow already delivers UTF-8 bytes to the client.
                g_windowMgr.OnChar(static_cast<char>(wParam));
#endif
                return true;
            }
            return false;

        case WM_KEYDOWN:
        case WM_SYSKEYDOWN:
            if (HasFrontMenuUiVisible()) {
                g_windowMgr.OnKeyDown(static_cast<int>(wParam));
                return true;
            }
            return false;

        default:
            return false;
        }
    }

    bool compositeMenuOverlay(void* bgraPixels, int width, int height, int pitch)
    {
        if (!m_active || !bgraPixels || width <= 0 || height <= 0) {
            return false;
        }
        QtUiRenderTargetInfo targetInfo{};
        if (GetRenderDevice().GetQtUiRenderTargetInfo(&targetInfo) && targetInfo.available) {
            switch (targetInfo.backend) {
            case RenderBackendType::Direct3D11:
            case RenderBackendType::Direct3D12:
            case RenderBackendType::Vulkan:
                return false;
            default:
                break;
            }
        }
        const double updateStartMs = QtUiNowMs();
        if (!updateMenuState()) {
            return false;
        }
        const double updateMs = QtUiNowMs() - updateStartMs;

        const double renderStartMs = QtUiNowMs();
        if (!renderToImage(width, height)) {
            return false;
        }
        const double renderMs = QtUiNowMs() - renderStartMs;

        if (!m_loggedMenuCpuBridge) {
            DbgLog("[QtUi] Menu overlay using CPU bridge fallback (%dx%d).\n", width, height);
            m_loggedMenuCpuBridge = true;
        }
        const double blendStartMs = QtUiNowMs();
        BlendQtImageOntoBgraBuffer(m_renderImage, bgraPixels, width, height, pitch);
        RecordQtUiOverlayPerf(false, false, updateMs, renderMs, QtUiNowMs() - blendStartMs);
        return true;
    }

    bool renderMenuOverlayTexture(CTexture* texture, int width, int height)
    {
        if (!m_active || !texture || width <= 0 || height <= 0) {
            return false;
        }
        const double updateStartMs = QtUiNowMs();
        if (!updateMenuState()) {
            return false;
        }
        const double updateMs = QtUiNowMs() - updateStartMs;

        QtUiRenderTargetInfo targetInfo{};
        if (!GetRenderDevice().GetQtUiTextureTargetInfo(texture, &targetInfo) || !targetInfo.available) {
            if (!m_loggedMenuTextureUnavailable) {
                DbgLog("[QtUi] Menu overlay native texture target unavailable on backend '%s'.\n",
                    GetRenderBackendName(GetRenderDevice().GetBackendType()));
                m_loggedMenuTextureUnavailable = true;
            }
            m_nativeOverlayBackend = RenderBackendType::LegacyDirect3D7;
            return false;
        }

        const int targetWidth = targetInfo.width > 0 ? static_cast<int>(targetInfo.width) : width;
        const int targetHeight = targetInfo.height > 0 ? static_cast<int>(targetInfo.height) : height;
        bool rendered = false;
        const double renderStartMs = QtUiNowMs();
        switch (targetInfo.backend) {
        case RenderBackendType::Direct3D11:
#if RO_HAS_NATIVE_D3D11
            rendered = renderToD3D11Texture(targetInfo, targetWidth, targetHeight);
#endif
            break;
        case RenderBackendType::Direct3D12:
#if RO_HAS_NATIVE_D3D12
            rendered = renderToD3D12Texture(targetInfo, targetWidth, targetHeight);
#endif
            break;
        case RenderBackendType::Vulkan:
            rendered = renderToVulkanTexture(targetInfo, targetWidth, targetHeight);
            break;
        default:
            rendered = false;
            break;
        }
        const double renderMs = QtUiNowMs() - renderStartMs;

        if (!rendered) {
            if (!m_loggedNativeOverlayFailure) {
                DbgError("[QtUi] Failed to render to native %s overlay texture target.\n",
                    GetRenderBackendName(targetInfo.backend));
                m_loggedNativeOverlayFailure = true;
            }
            m_nativeOverlayBackend = RenderBackendType::LegacyDirect3D7;
            return false;
        }

        if (!m_loggedNativeOverlaySuccess || m_nativeOverlayBackend != targetInfo.backend) {
            DbgLog("[QtUi] Rendering to %s overlay texture target.\n",
                GetRenderBackendName(targetInfo.backend));
            m_loggedNativeOverlaySuccess = true;
        }
        m_nativeOverlayBackend = targetInfo.backend;
        RecordQtUiOverlayPerf(false, true, updateMs, renderMs, 0.0);
        return true;
    }

    bool compositeGameplayOverlay(CGameMode& mode, void* bgraPixels, int width, int height, int pitch)
    {
        if (!m_active || !bgraPixels || width <= 0 || height <= 0) {
            return false;
        }
        QtUiRenderTargetInfo targetInfo{};
        if (GetRenderDevice().GetQtUiRenderTargetInfo(&targetInfo) && targetInfo.available) {
            switch (targetInfo.backend) {
            case RenderBackendType::Direct3D11:
            case RenderBackendType::Direct3D12:
            case RenderBackendType::Vulkan:
                return false;
            default:
                break;
            }
        }
        const double updateStartMs = QtUiNowMs();
        if (!updateState(mode)) {
            return false;
        }
        const double updateMs = QtUiNowMs() - updateStartMs;

        const double renderStartMs = QtUiNowMs();
        if (!renderToImage(width, height)) {
            return false;
        }
        const double renderMs = QtUiNowMs() - renderStartMs;

        if (!m_loggedGameplayCpuBridge) {
            DbgLog("[QtUi] Gameplay overlay using CPU bridge fallback (%dx%d).\n", width, height);
            m_loggedGameplayCpuBridge = true;
        }
        const double blendStartMs = QtUiNowMs();
        BlendQtImageOntoBgraBuffer(m_renderImage, bgraPixels, width, height, pitch);
        RecordQtUiOverlayPerf(true, false, updateMs, renderMs, QtUiNowMs() - blendStartMs);
        return true;
    }

    bool renderGameplayOverlayTexture(CGameMode& mode, CTexture* texture, int width, int height, bool retained)
    {
        if (!m_active || !texture || width <= 0 || height <= 0) {
            return false;
        }
        const double updateStartMs = QtUiNowMs();
        if (!updateState(mode)) {
            return false;
        }
        const double updateMs = QtUiNowMs() - updateStartMs;

        QtUiRenderTargetInfo targetInfo{};
        if (!GetRenderDevice().GetQtUiTextureTargetInfo(texture, &targetInfo) || !targetInfo.available) {
            if (!m_loggedGameplayTextureUnavailable) {
                DbgLog("[QtUi] Gameplay overlay native texture target unavailable on backend '%s'.\n",
                    GetRenderBackendName(GetRenderDevice().GetBackendType()));
                m_loggedGameplayTextureUnavailable = true;
            }
            m_nativeOverlayBackend = RenderBackendType::LegacyDirect3D7;
            return false;
        }

        const int targetWidth = targetInfo.width > 0 ? static_cast<int>(targetInfo.width) : width;
        const int targetHeight = targetInfo.height > 0 ? static_cast<int>(targetInfo.height) : height;
        bool rendered = false;
        const double renderStartMs = QtUiNowMs();
        switch (targetInfo.backend) {
        case RenderBackendType::Direct3D11:
#if RO_HAS_NATIVE_D3D11
            rendered = renderToD3D11Texture(targetInfo, targetWidth, targetHeight, retained);
#endif
            break;
        case RenderBackendType::Direct3D12:
#if RO_HAS_NATIVE_D3D12
            rendered = renderToD3D12Texture(targetInfo, targetWidth, targetHeight, retained);
#endif
            break;
        case RenderBackendType::Vulkan:
            rendered = renderToVulkanTexture(targetInfo, targetWidth, targetHeight, retained);
            break;
        default:
            rendered = false;
            break;
        }
        const double renderMs = QtUiNowMs() - renderStartMs;
        if (updateMs + renderMs >= 4.0)
            DbgLog("[QtUiPerf] slow gameplay overlay ms update=%.3f render=%.3f retained=%d\n",
                updateMs, renderMs, int(retained));

        if (!rendered) {
            if (!m_loggedNativeOverlayFailure) {
                DbgError("[QtUi] Failed to render to native %s overlay texture target.\n",
                    GetRenderBackendName(targetInfo.backend));
                m_loggedNativeOverlayFailure = true;
            }
            m_nativeOverlayBackend = RenderBackendType::LegacyDirect3D7;
            return false;
        }

        if (!m_loggedNativeOverlaySuccess || m_nativeOverlayBackend != targetInfo.backend) {
            DbgLog("[QtUi] Rendering to %s overlay texture target.\n",
                GetRenderBackendName(targetInfo.backend));
            m_loggedNativeOverlaySuccess = true;
        }
        m_nativeOverlayBackend = targetInfo.backend;
        RecordQtUiOverlayPerf(true, true, updateMs, renderMs, 0.0);
        return true;
    }

private:
    bool ensureApplication()
    {
        if (!QCoreApplication::instance()) {
#if !RO_PLATFORM_WINDOWS
            const char* qtQpaPlatform = std::getenv("QT_QPA_PLATFORM");
            const bool hasExplicitPlatform = qtQpaPlatform && *qtQpaPlatform;
            const bool isWsl = (std::getenv("WSL_DISTRO_NAME") && *std::getenv("WSL_DISTRO_NAME"))
                || (std::getenv("WSL_INTEROP") && *std::getenv("WSL_INTEROP"));
            if (isWsl && !hasExplicitPlatform) {
                qputenv("QT_QPA_PLATFORM", QByteArrayLiteral("xcb"));
                DbgLog("[QtUi] WSL detected; defaulting QT_QPA_PLATFORM=xcb.\n");
            }
#endif
        }

        const RenderBackendType backend = GetCurrentUiRenderBackend();
        if (backend == RenderBackendType::Vulkan) {
            QQuickWindow::setGraphicsApi(QSGRendererInterface::Vulkan);
        }
#if RO_HAS_NATIVE_D3D11
        else if (backend == RenderBackendType::Direct3D11) {
            QQuickWindow::setGraphicsApi(QSGRendererInterface::Direct3D11);
        }
#endif
#if RO_HAS_NATIVE_D3D12
        else if (backend == RenderBackendType::Direct3D12) {
            QQuickWindow::setGraphicsApi(QSGRendererInterface::Direct3D12);
        }
#endif
        else {
            QQuickWindow::setGraphicsApi(QSGRendererInterface::Software);
        }

        if (QCoreApplication::instance()) {
            m_application = qobject_cast<QGuiApplication*>(QCoreApplication::instance());
            return m_application != nullptr;
        }

        m_application = new QGuiApplication(m_argc, m_argv);
        m_ownedApplication = true;
        return true;
    }

    bool ensureScene()
    {
        if (m_renderControl && m_quickWindow && m_engine && m_rootItem && m_stateAdapter) {
            return true;
        }

        EnsureQtUiResourcesInitialized();

        m_stateAdapter = new QtUiStateAdapter();
#if RO_PLATFORM_WINDOWS
        m_renderControl = new QQuickRenderControl();
#else
        m_renderControl = new QtOverlayRenderControl(RoQtGetQWindow(m_mainWindow));
#endif
        QObject::connect(m_renderControl,&QQuickRenderControl::renderRequested,m_renderControl,[this] {m_sceneDirty=true;});
        QObject::connect(m_renderControl,&QQuickRenderControl::sceneChanged,m_renderControl,[this] {m_sceneDirty=true;});
        m_quickWindow = new QQuickWindow(m_renderControl);
        m_quickWindow->setColor(Qt::transparent);
        m_quickWindow->setTitle(QStringLiteral("open-midgard-qt-ui"));

        m_engine = new QQmlEngine();
        ro::qtui::ConfigureImports(*m_engine);
        m_engine->addImageProvider(QStringLiteral("openmidgard"), CreateQtUiImageProvider());
        m_engine->rootContext()->setContextProperty(QStringLiteral("uiState"), m_stateAdapter->stateObject());

        QQmlComponent component(m_engine, QUrl(QStringLiteral("qrc:/qtui/qml/GameOverlay.qml")));
        if (component.isError()) {
            const QList<QQmlError> errors = component.errors();
            for (const QQmlError& error : errors) {
                DbgError("[QtUi] QML error: %s\n", error.toString().toLocal8Bit().constData());
            }
            return false;
        }

        QObject* createdObject = component.create();
        m_rootItem = qobject_cast<QQuickItem*>(createdObject);
        if (!m_rootItem) {
            delete createdObject;
            DbgError("[QtUi] Failed to create QML root item.\n");
            return false;
        }

        m_rootItem->setParent(m_quickWindow);
        m_rootItem->setParentItem(m_quickWindow->contentItem());
        m_rootItem->setVisible(true);
        m_chatInput.setScene(m_quickWindow,m_rootItem);
        return true;
    }

    bool updateState(CGameMode& mode)
    {
        if (!m_stateAdapter) {
            return false;
        }
        return m_stateAdapter->syncGameplay(
            mode,
            GetCurrentUiRenderBackend(),
            m_nativeOverlayBackend,
            m_mouseX,
            m_mouseY);
    }

    bool updateMenuState()
    {
        if (!m_stateAdapter) {
            return false;
        }
        return m_stateAdapter->syncMenu(
            GetCurrentUiRenderBackend(),
            m_nativeOverlayBackend);
    }

    bool renderToImage(int width, int height)
    {
        if (!m_renderControl || !m_quickWindow || !m_rootItem || width <= 0 || height <= 0) {
            return false;
        }

        if (m_renderImage.size() != QSize(width, height) || m_renderImage.format() != QImage::Format_ARGB32_Premultiplied) {
            m_renderImage = QImage(width, height, QImage::Format_ARGB32_Premultiplied);
        }
        m_renderImage.fill(Qt::transparent);
        m_nativeTarget = {};

        m_quickWindow->setGeometry(0, 0, width, height);
        m_quickWindow->setRenderTarget(QQuickRenderTarget::fromPaintDevice(&m_renderImage));
        if (m_quickWindow->contentItem()) {
            m_quickWindow->contentItem()->setSize(QSizeF(static_cast<qreal>(width), static_cast<qreal>(height)));
        }
        m_rootItem->setSize(QSizeF(static_cast<qreal>(width), static_cast<qreal>(height)));

        processEvents();
        m_eventsPumped = false;
        m_sceneDirty=false;
        m_renderControl->polishItems();
        m_renderControl->sync();
        m_renderControl->render();
        return true;
    }

    bool ensureVulkanRenderer(const QtUiRenderTargetInfo& targetInfo)
    {
        if (m_nativeGraphicsInitialized) {
            return m_nativeGraphicsBackend == RenderBackendType::Vulkan;
        }
        if (!m_renderControl || !m_quickWindow || !m_rootItem || !targetInfo.graphicsInstance
                || !targetInfo.graphicsPhysicalDevice || !targetInfo.graphicsDevice
                || targetInfo.queueFamilyIndex == 0xFFFFFFFFu) {
            return false;
        }

        m_vulkanInstance = new QVulkanInstance();
        m_vulkanInstance->setVkInstance(reinterpret_cast<VkInstance>(targetInfo.graphicsInstance));
        if (!m_vulkanInstance->create()) {
            DbgError("[QtUi] QVulkanInstance::create failed for imported renderer instance.\n");
            delete m_vulkanInstance;
            m_vulkanInstance = nullptr;
            return false;
        }

        m_quickWindow->setVulkanInstance(m_vulkanInstance);
        m_quickWindow->setGraphicsDevice(QQuickGraphicsDevice::fromDeviceObjects(
            reinterpret_cast<VkPhysicalDevice>(targetInfo.graphicsPhysicalDevice),
            reinterpret_cast<VkDevice>(targetInfo.graphicsDevice),
            static_cast<int>(targetInfo.queueFamilyIndex),
            0));
        if (!m_renderControl->initialize()) {
            DbgError("[QtUi] QQuickRenderControl::initialize failed for Vulkan.\n");
            return false;
        }

        m_nativeTargetMirrorVertically = false;
        DbgLog("[QtUi] Vulkan native overlay target does not use vertical mirroring.\n");
        m_nativeGraphicsInitialized = true;
        m_nativeGraphicsBackend = RenderBackendType::Vulkan;
        return true;
    }

#if RO_HAS_NATIVE_D3D11
    bool ensureD3D11Renderer(const QtUiRenderTargetInfo& targetInfo)
    {
        if (m_nativeGraphicsInitialized) {
            return m_nativeGraphicsBackend == RenderBackendType::Direct3D11;
        }
        if (!m_renderControl || !m_quickWindow || !m_rootItem
                || !targetInfo.graphicsDevice || !targetInfo.graphicsQueueOrContext) {
            return false;
        }

        m_quickWindow->setGraphicsDevice(QQuickGraphicsDevice::fromDeviceAndContext(
            targetInfo.graphicsDevice,
            targetInfo.graphicsQueueOrContext));
        if (!m_renderControl->initialize()) {
            DbgError("[QtUi] QQuickRenderControl::initialize failed for D3D11.\n");
            return false;
        }

        m_nativeTargetMirrorVertically = false;
        m_nativeGraphicsInitialized = true;
        m_nativeGraphicsBackend = RenderBackendType::Direct3D11;
        return true;
    }
#endif

#if RO_PLATFORM_WINDOWS && RO_HAS_NATIVE_D3D12
    bool ensureD3D12Renderer(const QtUiRenderTargetInfo& targetInfo)
    {
        if (m_nativeGraphicsInitialized) {
            return m_nativeGraphicsBackend == RenderBackendType::Direct3D12;
        }
        if (!m_renderControl || !m_quickWindow || !m_rootItem
                || !targetInfo.graphicsDevice || !targetInfo.graphicsQueueOrContext) {
            return false;
        }

        QRhiD3D12InitParams params{};
        QRhiD3D12NativeHandles importDevice{};
        importDevice.dev = targetInfo.graphicsDevice;
        importDevice.commandQueue = targetInfo.graphicsQueueOrContext;
        importDevice.minimumFeatureLevel = static_cast<int>(targetInfo.minimumFeatureLevel);
        importDevice.adapterLuidLow = targetInfo.adapterLuidLow;
        importDevice.adapterLuidHigh = targetInfo.adapterLuidHigh;
        m_qtRhi = QRhi::create(QRhi::D3D12, &params, {}, &importDevice);
        if (!m_qtRhi) {
            DbgError("[QtUi] QRhi::create failed for imported D3D12 device.\n");
            return false;
        }

        m_quickWindow->setGraphicsDevice(QQuickGraphicsDevice::fromRhi(m_qtRhi));
        if (!m_renderControl->initialize()) {
            DbgError("[QtUi] QQuickRenderControl::initialize failed for D3D12.\n");
            return false;
        }

        m_nativeTargetMirrorVertically = false;
        m_nativeGraphicsInitialized = true;
        m_nativeGraphicsBackend = RenderBackendType::Direct3D12;
        return true;
    }
#endif

    template<class CreateTarget>
    bool renderNativeFrame(const QtNativeTarget& target, bool retained, CreateTarget createTarget)
    {
        const QSize size(target.width, target.height);
        auto* content = m_quickWindow->contentItem();
        const bool reuse = retained && m_nativeTarget.matches(target)
            && m_quickWindow->geometry() == QRect(QPoint(), size)
            && (!content || content->size() == QSizeF(size)) && m_rootItem->size() == QSizeF(size);
        // A new target can retire the previous image. Retained frames only
        // need the fence if Qt actually writes the texture again.
        if (!reuse) {
            if (target.info.backend == RenderBackendType::Vulkan && !ro::scene::BeginPendingTransfers())
                return false;
            auto quickTarget = createTarget();
            quickTarget.setMirrorVertically(target.mirrored);
            m_quickWindow->setGeometry(0, 0, target.width, target.height);
            m_quickWindow->setRenderTarget(quickTarget);
            if (content) content->setSize(QSizeF(size));
            m_rootItem->setSize(QSizeF(size));
            m_nativeTarget = target;
        }

        const double start = QtUiNowMs();
        // Mode already ran the native dispatcher before OnRun. Deliver work
        // posted by the UI update without re-entering the game's Win32 input
        // handlers mid-draw. First frames and standalone renders still pump.
        if (reuse && m_eventsPumped) QCoreApplication::sendPostedEvents(nullptr, 0);
        else processEvents();
        m_eventsPumped = false;
        const double events = QtUiNowMs();
        m_renderControl->polishItems();
        const double polish = QtUiNowMs();
        // sceneChanged and renderRequested both invalidate the retained image.
        // Check after dispatching events and polishing, before opening a frame.
        // Opening a new render-control frame itself can request a full redraw.
        if (reuse && !m_sceneDirty) {
            ++g_qtUiPerfStats.reusedFrames;
        } else {
            if (reuse && target.info.backend == RenderBackendType::Vulkan && !ro::scene::BeginPendingTransfers())
                return false;
            m_sceneDirty = false;
            m_renderControl->beginFrame();
            m_renderControl->sync();
            m_renderControl->render();
            m_renderControl->endFrame();
        }
        const double end = QtUiNowMs();
        if (start && end - start > g_qtUiPerfStats.peakNativeMs) {
            g_qtUiPerfStats.peakNativeMs = end - start;
            g_qtUiPerfStats.peakEventsMs = events - start;
            g_qtUiPerfStats.peakPolishMs = polish - events;
            g_qtUiPerfStats.peakSubmitMs = end - polish;
            g_qtUiPerfStats.peakSkillTree = g_windowMgr.m_skillListWnd != nullptr;
        }
        return true;
    }

    bool renderToVulkanTexture(const QtUiRenderTargetInfo& targetInfo, int width, int height, bool retained = false)
    {
        if (!m_renderControl || !m_quickWindow || !m_rootItem || width <= 0 || height <= 0
                || !targetInfo.colorTarget || targetInfo.colorImageLayout == 0u || targetInfo.colorFormat == 0u) {
            return false;
        }
        if (!ensureVulkanRenderer(targetInfo)) {
            return false;
        }

        return renderNativeFrame({targetInfo, width, height, m_nativeTargetMirrorVertically}, retained, [&] {
            return QQuickRenderTarget::fromVulkanImage(
                reinterpret_cast<VkImage>(targetInfo.colorTarget),
                static_cast<VkImageLayout>(targetInfo.colorImageLayout),
                static_cast<VkFormat>(targetInfo.colorFormat),
                QSize(width, height),
                1);
        });
    }

#if RO_HAS_NATIVE_D3D11
    bool renderToD3D11Texture(const QtUiRenderTargetInfo& targetInfo, int width, int height, bool retained = false)
    {
        if (!m_renderControl || !m_quickWindow || !m_rootItem || width <= 0 || height <= 0
                || !targetInfo.colorTarget || targetInfo.colorFormat == 0u) {
            return false;
        }
        if (!ensureD3D11Renderer(targetInfo)) {
            return false;
        }

        return renderNativeFrame({targetInfo, width, height, false}, retained, [&] {
            return QQuickRenderTarget::fromD3D11Texture(
                targetInfo.colorTarget,
                targetInfo.colorFormat,
                QSize(width, height),
                static_cast<int>((std::max)(1u, targetInfo.targetSampleCount)));
        });
    }
#endif

#if RO_PLATFORM_WINDOWS && RO_HAS_NATIVE_D3D12
    bool renderToD3D12Texture(const QtUiRenderTargetInfo& targetInfo, int width, int height, bool retained = false)
    {
        if (!m_renderControl || !m_quickWindow || !m_rootItem || width <= 0 || height <= 0
                || !targetInfo.colorTarget || targetInfo.colorFormat == 0u || targetInfo.colorTargetState == 0u) {
            return false;
        }
        if (!ensureD3D12Renderer(targetInfo)) {
            return false;
        }

        return renderNativeFrame({targetInfo, width, height, false}, retained, [&] {
            return QQuickRenderTarget::fromD3D12Texture(
                targetInfo.colorTarget,
                static_cast<int>(targetInfo.colorTargetState),
                targetInfo.colorFormat,
                QSize(width, height),
                static_cast<int>((std::max)(1u, targetInfo.targetSampleCount)));
        });
    }
#endif

    bool m_active = false;
    bool m_sceneDirty = true;
    bool m_eventsPumped = false;
    QtNativeTarget m_nativeTarget;
    bool m_ownedApplication = false;
    bool m_nativeGraphicsInitialized = false;
    bool m_nativeTargetMirrorVertically = false;
    bool m_loggedNativeOverlaySuccess = false;
    bool m_loggedNativeOverlayFailure = false;
    bool m_loggedMenuCpuBridge = false;
    bool m_loggedGameplayCpuBridge = false;
    bool m_loggedMenuTextureUnavailable = false;
    bool m_loggedGameplayTextureUnavailable = false;
    RoNativeWindowHandle m_mainWindow = nullptr;
#if !RO_PLATFORM_WINDOWS
    QtPanelHover m_panelHover;
#endif
    int m_mouseX = 0;
    int m_mouseY = 0;
    MenuPointerCaptureTarget m_menuPointerCaptureTarget = MenuPointerCaptureTarget::None;
    QChar m_frontHighSurrogate;
    QString m_lastInput;
    bool m_selectingChat = false;
    QtChatInput m_chatInput;

    int m_argc = 1;
    char m_arg0[32] = "open-midgard";
    char* m_argv[2] = { m_arg0, nullptr };

    QGuiApplication* m_application = nullptr;
    QtUiStateAdapter* m_stateAdapter = nullptr;
    QQuickRenderControl* m_renderControl = nullptr;
    QQuickWindow* m_quickWindow = nullptr;
    QQmlEngine* m_engine = nullptr;
    QQuickItem* m_rootItem = nullptr;
#if RO_PLATFORM_WINDOWS && RO_HAS_NATIVE_D3D12
    QRhi* m_qtRhi = nullptr;
#endif
    QVulkanInstance* m_vulkanInstance = nullptr;
    QImage m_renderImage;
    RenderBackendType m_nativeGraphicsBackend = RenderBackendType::LegacyDirect3D7;
    RenderBackendType m_nativeOverlayBackend = RenderBackendType::LegacyDirect3D7;
};

QtUiRuntimeHost& Runtime()
{
    // The runtime is shut down explicitly during app teardown. Intentionally keep
    // the host storage alive to avoid late singleton destruction after WinMain returns.
    static QtUiRuntimeHost* runtime = new QtUiRuntimeHost();
    return *runtime;
}

} // namespace

QQuickImageProvider* CreateQtUiImageProvider()
{
    return new QtUiImageProvider();
}

#endif

bool IsQtUiRuntimeCompiled()
{
#if RO_ENABLE_QT6_UI
    return true;
#else
    return false;
#endif
}

bool IsQtUiRuntimeEnabled()
{
#if RO_ENABLE_QT6_UI
    return IsEnabledInEnvironment();
#else
    return false;
#endif
}

bool QtUiRuntimeNeedsRender() {
#if RO_ENABLE_QT6_UI
    return Runtime().needsRender();
#else
    return false;
#endif
}

#if RO_ENABLE_QT6_UI
void qtui::CheckJobStatusIcons()
{
    int checked = 0, invalid = 0, artwork = 0;
    for (const auto& entry : kStatusIconCatalog) {
        if (!entry.archiveSymbol) continue;
        ++checked;
        if (FindStatusIconCatalogEntry(entry.statusType) != &entry ||
            FindStatusStateIconByStatus(entry.statusType) || !entry.fallbackLabel[0]) ++invalid;
        QImage icon;
        if (TryBuildStatusIconImage(entry.statusType,&icon) && !icon.isNull()) ++artwork;
        else DbgLog("[StateIcons] badge %d %s\n",entry.statusType,entry.archiveSymbol);
    }
    int spheres = 0;
    for (int type = 363; type <= 367; ++type) {
        if (SphereSkillId(type, 0) || SphereSkillId(type, 0x48)) ++invalid;
        for (unsigned element = 0x44; element <= 0x47; ++element) {
            QImage icon;
            if (TryBuildSkillIconImage(SphereSkillId(type, element), &icon) && !icon.isNull()) ++spheres;
        }
    }
    DbgAlways("[StateIcons] sphere images=%d/20\n", spheres);
    DbgAlways("[StateIcons] checked=%d invalid=%d images=%d badges=%d\n",
        checked,invalid,artwork,checked-artwork);
}
#endif

void InitializeQtUiRuntime(RoNativeWindowHandle mainWindow)
{
#if RO_ENABLE_QT6_UI
    Runtime().initialize(mainWindow);
#else
    (void)mainWindow;
#endif
}

void ShutdownQtUiRuntime()
{
#if RO_ENABLE_QT6_UI
    Runtime().shutdown();
#endif
}

void ProcessQtUiRuntimeEvents()
{
#if RO_ENABLE_QT6_UI
    Runtime().pumpFrameEvents();
#endif
}

void NotifyQtUiRuntimeWindowMessage(RoWindowMessage msg, RoWindowWParam wParam, RoWindowLParam lParam)
{
#if RO_ENABLE_QT6_UI
    Runtime().notifyWindowMessage(msg, wParam, lParam);
#else
    (void)msg;
    (void)wParam;
    (void)lParam;
#endif
}

#if RO_ENABLE_QT6_UI
bool HandleQtUiPanelEditorEvent(QEvent* event)
{
    return Runtime().handlePanelEditorEvent(event);
}
#endif

bool HandleQtUiRuntimeWindowMessage(RoWindowMessage msg, RoWindowWParam wParam, RoWindowLParam lParam)
{
#if RO_ENABLE_QT6_UI
    return Runtime().handleWindowMessage(msg, wParam, lParam);
#else
    (void)msg;
    (void)wParam;
    (void)lParam;
    return false;
#endif
}

bool CompositeQtUiMenuOverlay(void* bgraPixels, int width, int height, int pitch)
{
#if RO_ENABLE_QT6_UI
    return Runtime().compositeMenuOverlay(bgraPixels, width, height, pitch);
#else
    (void)bgraPixels;
    (void)width;
    (void)height;
    (void)pitch;
    return false;
#endif
}

bool RenderQtUiMenuOverlayTexture(CTexture* texture, int width, int height)
{
#if RO_ENABLE_QT6_UI
    return Runtime().renderMenuOverlayTexture(texture, width, height);
#else
    (void)texture;
    (void)width;
    (void)height;
    return false;
#endif
}

bool CompositeQtUiGameplayOverlay(CGameMode& mode, void* bgraPixels, int width, int height, int pitch)
{
#if RO_ENABLE_QT6_UI
    return Runtime().compositeGameplayOverlay(mode, bgraPixels, width, height, pitch);
#else
    (void)mode;
    (void)bgraPixels;
    (void)width;
    (void)height;
    (void)pitch;
    return false;
#endif
}

bool RenderQtUiGameplayOverlayTexture(CGameMode& mode, CTexture* texture, int width, int height, bool retained)
{
#if RO_ENABLE_QT6_UI
    return Runtime().renderGameplayOverlayTexture(mode, texture, width, height, retained);
#else
    (void)mode;
    (void)texture;
    (void)width;
    (void)height;
    return false;
#endif
}
