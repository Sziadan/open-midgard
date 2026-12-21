#include "WinMain.h"
#include "ClientPreferences.h"
#include "ClientStartup.h"
#include "PosixCrashReport.h"
#include "world/Gr2Monster.h"
#include "qtui/QtDesktopDialogs.h"

#include "DebugLog.h"
#include "audio/Audio.h"
#include "core/ClientInfoLocale.h"
#include "core/DllMgr.h"
#include "core/File.h"
#include "core/SettingsIni.h"
#include "core/Timer.h"
#include "gamemode/CursorRenderer.h"
#include "gamemode/GameMode.h"
#include "gamemode/Mode.h"
#include "lua/LuaBridge.h"
#include "network/Connection.h"
#include "qtui/QtPlatformWindow.h"
#include "qtui/QtPointerMessages.h"
#include "qtui/QtUiRuntime.h"
#include "ui/UiScale.h"
#include "render/Prim.h"
#include "render/Renderer.h"
#include "render3d/GraphicsSettings.h"
#include "render3d/RenderDevice.h"
#include "render3d/QtVulkanShutdown.h"
#include "res/ActRes.h"
#include "res/Bitmap.h"
#include "res/EzEffectRes.h"
#include "res/GndRes.h"
#include "res/ImfRes.h"
#include "res/ModelRes.h"
#include "res/MapScale.h"
#include "res/PaletteRes.h"
#include "res/Sprite.h"
#include "res/WorldRes.h"
#include "ui/UIOptionWnd.h"
#include "ui/UIWindowMgr.h"
#include "world/World.h"

#if RO_PLATFORM_MACOS
#include <QGuiApplication>
#include <QVulkanInstance>
#if !defined(RO_APP_MAIN_LIBRARY)
#include <QImage>
#include <QSvgRenderer>
#endif
#endif

#include <algorithm>
#include <cstdio>
#include <cstring>
#include <cstdlib>
#include <filesystem>
#include <string>
#include <vector>

#if defined(__unix__) || defined(__APPLE__)
#include <unistd.h>
#include <limits.h>
#endif

namespace {

constexpr unsigned int WM_CHAR = 0x0102u;
constexpr unsigned int WM_KEYDOWN = 0x0100u;
constexpr unsigned int WM_SYSKEYDOWN = 0x0104u;
constexpr unsigned int WM_ACTIVATE = 0x0006u;
constexpr unsigned int WM_CLOSE = 0x0010u;

constexpr std::uintptr_t WA_INACTIVE = 0u;

std::vector<std::string> g_launchArguments;

int GetLParamX(LPARAM lParam)
{
    return static_cast<int>(static_cast<short>(lParam & 0xFFFF));
}

int GetLParamY(LPARAM lParam)
{
    return static_cast<int>(static_cast<short>((static_cast<unsigned long>(lParam) >> 16) & 0xFFFF));
}

int GetWheelDeltaWParam(WPARAM wParam)
{
    return static_cast<int>(static_cast<short>((static_cast<unsigned long>(wParam) >> 16) & 0xFFFF));
}

void ApplyConfiguredWindowSize()
{
    const GraphicsSettings& settings = GetCachedGraphicsSettings();
    WINDOW_WIDTH = settings.width;
    WINDOW_HEIGHT = settings.height;
}

std::filesystem::path GetExecutableDirectory()
{
    char modulePath[PATH_MAX] = {};
    if (GetModuleFileNameA(nullptr, modulePath, sizeof(modulePath)) == 0 || modulePath[0] == '\0') {
        return {};
    }

    return std::filesystem::path(modulePath).parent_path();
}

std::filesystem::path NormalizeRuntimeCandidate(std::filesystem::path candidate)
{
    if (candidate.empty()) {
        return {};
    }

#if !defined(_WIN32)
    std::string candidateString = candidate.generic_string();
    if (candidateString.size() >= 3
        && std::isalpha(static_cast<unsigned char>(candidateString[0])) != 0
        && candidateString[1] == ':'
        && candidateString[2] == '/') {
        std::string mountPath = "/mnt/";
        mountPath.push_back(static_cast<char>(std::tolower(static_cast<unsigned char>(candidateString[0]))));
        mountPath.append(candidateString.substr(2));
        candidate = std::filesystem::path(mountPath);
    }
#endif

    return candidate;
}

bool HasAnyRuntimeAsset(const std::filesystem::path& root)
{
    if (root.empty()) {
        return false;
    }

    std::error_code ec;
    return std::filesystem::exists(root / "data.grf", ec)
        || std::filesystem::exists(root / "data_hp.grf", ec)
        || std::filesystem::exists(root / "event.grf", ec)
        || std::filesystem::exists(root / "fdata.grf", ec)
        || std::filesystem::exists(root / "clientinfo.xml", ec)
        || std::filesystem::exists(root / "sclientinfo.xml", ec)
        || std::filesystem::exists(root / "System" / "clientinfo.xml", ec)
        || std::filesystem::exists(root / "System" / "sclientinfo.xml", ec)
        || std::filesystem::is_directory(root / "data", ec)
        || std::filesystem::is_directory(root / "System", ec);
}

void AppendSearchCandidates(std::vector<std::filesystem::path>* outCandidates, const std::filesystem::path& start)
{
    if (!outCandidates || start.empty()) {
        return;
    }

    std::error_code ec;
    std::filesystem::path current = NormalizeRuntimeCandidate(start);
    current = std::filesystem::weakly_canonical(current, ec);
    if (ec) {
        current = NormalizeRuntimeCandidate(start);
    }

    for (;;) {
        if (current.empty()) {
            break;
        }

        if (std::find(outCandidates->begin(), outCandidates->end(), current) == outCandidates->end()) {
            outCandidates->push_back(current);
        }

        const std::filesystem::path parent = current.parent_path();
        if (parent.empty() || parent == current) {
            break;
        }
        current = parent;
    }
}

std::filesystem::path ResolveRuntimeRoot()
{
    std::vector<std::filesystem::path> candidates;

    if (const char* overrideRoot = std::getenv("OPEN_MIDGARD_DATA_DIR")) {
        if (*overrideRoot) {
            AppendSearchCandidates(&candidates, std::filesystem::path(overrideRoot));
        }
    }

#ifdef RO_DEV_DEPLOY_DIR
    AppendSearchCandidates(&candidates, std::filesystem::path(RO_DEV_DEPLOY_DIR));
#endif

    std::error_code ec;
    AppendSearchCandidates(&candidates, std::filesystem::current_path(ec));
    const std::filesystem::path executableDirectory = GetExecutableDirectory();
    AppendSearchCandidates(&candidates, executableDirectory);

    for (const std::filesystem::path& candidate : candidates) {
        if (HasAnyRuntimeAsset(candidate)) {
            return candidate;
        }
    }

    if (!executableDirectory.empty()) {
        return executableDirectory;
    }
    return std::filesystem::current_path(ec);
}

void ApplyRuntimeRoot(const std::filesystem::path& runtimeRoot)
{
    if (runtimeRoot.empty()) {
        return;
    }

    std::error_code ec;
    std::filesystem::current_path(runtimeRoot, ec);
    const std::string runtimeRootString = runtimeRoot.string();
    if (ec) {
        DbgError("[Runtime] Failed to switch runtime root to '%s' (%s).\n",
            runtimeRootString.c_str(),
            ec.message().c_str());
        return;
    }

    DbgLog("[Runtime] Using runtime root '%s'.\n", runtimeRootString.c_str());
}

WindowMode GetStartupWindowMode()
{
    return GetEffectiveWindowModeForBackend(GetRequestedRenderBackend(), GetCachedGraphicsSettings().windowMode);
}

} // namespace

void ErrorMsg(const char* msg)
{
    if (msg && *msg) {
        std::fputs(msg, stderr);
        std::fputc('\n', stderr);
        ro::desktop::Error(msg);
    }
}

void ErrorMsg(int)
{
}

const char* const WINDOW_NAME = "open-midgard";

int WINDOW_WIDTH = 1920;
int WINDOW_HEIGHT = 1080;

HWND g_hMainWnd = nullptr;
HINSTANCE g_hInstance = nullptr;
bool g_isAppActive = false;
bool g_multiSTOP = false;
int g_soundMode = 1;
int g_isSoundOn = 1;
int g_frameskip = 1;
char g_baseDir[MAX_PATH] = {};
char g_baseDir3[MAX_PATH] = {};

CFileMgr g_fileMgr;
int g_readFolderFirst = 0;

bool InitApp(HINSTANCE, int)
{
    ApplyConfiguredWindowSize();
    const bool fullscreen = GetStartupWindowMode() != WindowMode::Windowed;
    if (!RoQtCreateMainWindow(WINDOW_NAME, WINDOW_WIDTH, WINDOW_HEIGHT, fullscreen, WindowProc, &g_hMainWnd)) {
        return false;
    }

    ro::desktop::InitializeLanguage();
    RoQtShowWindow(g_hMainWnd);
    const std::string cwd = std::filesystem::current_path().string();
    std::snprintf(g_baseDir3, sizeof(g_baseDir3), "%s", cwd.c_str());
    std::snprintf(g_baseDir, sizeof(g_baseDir), "%s/", cwd.c_str());
    g_isAppActive = true;
    return true;
}

int ReadRegistry()
{
    EnsureOpenMidgardIniDefaults();
    ConfigureDebugLoggingFromIni();
    ro::LoadClientPreferences();
    ApplyConfiguredWindowSize();
    (void)GetConfiguredRenderBackend();
    return 1;
}

LRESULT CALLBACK WindowProc(HWND, UINT msg, WPARAM wParam, LPARAM lParam)
{
    if (msg == WM_LBUTTONDOWN || msg == WM_LBUTTONDBLCLK) UpdateModeCursorLeftButton(true);
    if (msg == WM_LBUTTONUP || msg == WM_CANCELMODE) UpdateModeCursorLeftButton(false);
    // Native UI uses logical coordinates. The world and Qt scene use raw pixels.
    const int x = GetLParamX(lParam);
    const int y = GetLParamY(lParam);
    switch (msg)
    {
    case WM_MOUSEMOVE:
    case WM_LBUTTONDOWN:
    case WM_LBUTTONUP:
    case WM_LBUTTONDBLCLK:
    case WM_RBUTTONDOWN:
    case WM_RBUTTONUP:
    case WM_MOUSEWHEEL:
        UpdateModeCursorClientPos(x, y);
        break;
    default:
        break;
    }

    if (HandleQtUiRuntimeWindowMessage(msg, wParam, lParam)) {
        return 0;
    }

    switch (msg)
    {
    case WM_ACTIVATE:
        g_isAppActive = (wParam != WA_INACTIVE);
        return 0;

    case WM_CLOSE:
        g_modeMgr.Quit();
        return 0;

    case WM_LBUTTONDOWN:
        ro::DispatchClientPointer(ro::PointerAction::LeftDown, x, y);
        return 0;

    case WM_LBUTTONUP:
        ro::DispatchClientPointer(ro::PointerAction::LeftUp, x, y);
        return 0;

    case WM_LBUTTONDBLCLK:
        ro::DispatchClientPointer(ro::PointerAction::DoubleClick, x, y);
        return 0;

    case WM_RBUTTONDOWN:
        ro::DispatchClientPointer(ro::PointerAction::RightDown, x, y);
        return 0;

    case WM_RBUTTONUP:
        ro::DispatchClientPointer(ro::PointerAction::RightUp, x, y);
        return 0;

    case WM_MOUSEMOVE:
        ro::DispatchClientPointer(ro::PointerAction::Move, x, y);
        return 0;

    case WM_MOUSEWHEEL:
        ro::DispatchClientPointer(ro::PointerAction::Wheel, x, y, GetWheelDeltaWParam(wParam));
        return 0;

    case WM_CHAR:
        g_windowMgr.OnChar(static_cast<char>(wParam));
        return 0;

    case WM_KEYDOWN:
    case WM_SYSKEYDOWN:
        g_windowMgr.OnKeyDown(static_cast<int>(wParam));
        return 0;
    }

    return 0;
}

void ExitApp()
{
    g_modeMgr.Quit();
}

void CheckSystemMessage()
{
    RoQtProcessEvents();
}

void SetWindowActiveMode(int active)
{
    g_isAppActive = active != 0;
}

bool GetWindowActiveMode()
{
    return g_isAppActive;
}

bool RelaunchCurrentApplication()
{
#if defined(__unix__) || defined(__APPLE__)
    char exePath[MAX_PATH] = {};
    if (GetModuleFileNameA(nullptr, exePath, MAX_PATH) == 0 || exePath[0] == '\0') {
        return false;
    }

    std::vector<std::string> launchArguments = g_launchArguments;
    if (launchArguments.empty()) {
        launchArguments.emplace_back(exePath);
    } else {
        launchArguments[0] = exePath;
    }

    std::vector<char*> argv;
    argv.reserve(launchArguments.size() + 1);
    for (std::string& argument : launchArguments) {
        argv.push_back(argument.data());
    }
    argv.push_back(nullptr);

    const pid_t childPid = ::fork();
    if (childPid < 0) {
        return false;
    }

    if (childPid == 0) {
        ::execv(exePath, argv.data());
        _exit(127);
    }

    CRagConnection::instance()->Disconnect();
    g_modeMgr.Quit();
    return true;
#else
    return false;
#endif
}

bool UpdatePatch(const char*, const char*)
{
    return false;
}

void* ExcuteProgram(const char*)
{
    return nullptr;
}

bool SearchProcessIn9X()
{
    return false;
}

bool SearchProcessInNT()
{
    return false;
}

#if !defined(RO_APP_MAIN_LIBRARY)

int main(int argc, char** argv)
{
#if RO_PLATFORM_MACOS
    const auto contents = GetExecutableDirectory().parent_path();
    const auto loader = contents / "Frameworks/libvulkan.1.dylib";
    const auto driver = contents / "Resources/vulkan/icd.d/MoltenVK_icd.json";
    if (std::filesystem::exists(loader) && std::filesystem::exists(driver)) {
        // Qt and the renderer must wrap the same Vulkan loader.
        setenv("QT_VULKAN_LIB", loader.c_str(), 1);
        setenv("VK_DRIVER_FILES", driver.c_str(), 1);
    }
    if (argc == 2 && std::strcmp(argv[1], "--check-macos-bundle") == 0) {
        QGuiApplication app(argc, argv);
        const QByteArray svg("<svg xmlns='http://www.w3.org/2000/svg' width='8' height='8'>"
                             "<circle cx='4' cy='4' r='3'/></svg>");
        if (!QSvgRenderer(svg).isValid() || QImage::fromData(svg, "SVG").isNull()) {
            std::fputs("Missing Qt SVG renderer or image plugin.\n", stderr);
            return 1;
        }
        if (!CheckPackagedQml()) return 1;
        QVulkanInstance instance;
        return instance.supportedExtensions().contains("VK_EXT_metal_surface") ? 0 : 1;
    }
#endif
#if RO_ENABLE_QT6_UI
    if (argc == 2 && std::strcmp(argv[1], "--check-qt-package") == 0)
        return CheckQtPackage();
#endif
    g_launchArguments.clear();
    if (argv) {
        g_launchArguments.reserve((std::max)(0, argc));
        for (int argumentIndex = 0; argumentIndex < argc; ++argumentIndex) {
            g_launchArguments.emplace_back(argv[argumentIndex] ? argv[argumentIndex] : "");
        }
    }

    bool benchmark = false;
#if RO_ENABLE_QT6_UI
    benchmark = argc == 2 && std::strcmp(argv[1], "--benchmark-prontera") == 0;
#endif
    ApplyRuntimeRoot(benchmark ? std::filesystem::current_path() : ResolveRuntimeRoot());

    ro::crash::Install();
    ResetTimer();
    CreateTrigonometricTable();
    DebugLogBatch logBatch;
    ReadRegistry();

    if (!InitApp(nullptr, 1)) {
        return 1;
    }

    if (!CDllMgr::LoadAll()) {
        ErrorMsg(CDllMgr::GetLastLoadReport().c_str());
    } else if (!CDllMgr::GetLastLoadReport().empty()) {
        DbgLog("%s", CDllMgr::GetLastLoadReport().c_str());
    }

    ro::RegisterClientArchives(std::find(g_launchArguments.begin(), g_launchArguments.end(), "/pc") != g_launchArguments.end());

    if (!CConnection::Startup()) {
        ErrorMsg("Network initialization failed.");
        return 1;
    }

    if (!ro::InitClientSystems()) {
        CConnection::Cleanup();
        return 1;
    }

    InitTimer(60);
    RoQtFocusWindow(g_hMainWnd);
    int result = 0;
#if RO_ENABLE_QT6_UI
    if (benchmark) {
        if (!ro::RunPronteraBenchmark()) result = 1;
    } else
#endif
    {
        PreloadGr2Monsters();
        if (std::getenv("RO_HEAL_PREVIEW_OUT")) {
            extern void RunHealRenderPreview();
            RunHealRenderPreview();
        } else {
            g_modeMgr.Run(0, "");
        }
    }

    const auto shutdownStart = GetTickCount();
    auto previous = shutdownStart;
    auto completed = [&](const char* stage) {
        const auto now = GetTickCount();
        DbgAlways("[Shutdown] %s took %u ms, elapsed %u ms\n", stage,
            static_cast<unsigned>(now - previous), static_cast<unsigned>(now - shutdownStart));
        previous = now;
    };
    DbgAlways("[Shutdown] Main loop stopped\n");
    CConnection::Cleanup();
    g_windowMgr.Reset();
    if (!benchmark && !std::getenv("RO_HEAL_PREVIEW_OUT")) ro::SaveClientPreferences();
    ClearGr2Monsters();
    g_buabridge.Shutdown();
    completed("Network, windows and Lua");
    GetRenderDevice().Shutdown();
    completed("Renderer");
    ShutdownQtUiRuntime();
    completed("Qt overlay");
    CAudio::GetInstance()->Shutdown();
    completed("Audio");
    RoQtDestroyMainWindow(g_hMainWnd);
    g_hMainWnd = nullptr;
    completed("Native window");
    FinishQtVulkanShutdown();
    completed("Shared Vulkan device and instance");
    ro::maptex::FinishCache();
    completed("Map cache");
    return result;
}
#endif
