#include "QtVulkanShutdown.h"
#include <memory>
#include <type_traits>
#include "RenderDevice.h"
#include "TextureCopy.h"
#include "core/WorkerPool.h"
#include "MapMipmaps.h"
#include "ZoomDetail.h"

#include "Device.h"
#include "D3dutil.h"
#include "DebugLog.h"
#include "GraphicsSettings.h"
#include "ModernRenderState.h"
#include "ScreenEffects.h"
#include "SsaoActorTiles.h"
#include "platform/WindowsCompat.h"
#include "qtui/QtPlatformWindow.h"
#include "render/Renderer.h"
#include "render/SceneBatch.h"
#include "res/Texture.h"
#include "world/World.h"
#include "world/GameActor.h"
#include "session/Session.h"
#include "gamemode/GameMode.h"
#include "gamemode/View.h"
#include "VulkanFxaaShaders.generated.h"
#include "VulkanSmaaShaders.generated.h"
#include "VulkanQuadShaders.generated.h"
#include "VulkanSsaoShaders.generated.h"
#include "VulkanShaders.generated.h"

#if RO_HAS_NATIVE_D3D12
#include <d3d12.h>
#endif
#if RO_HAS_NATIVE_D3D11
#include <d3d11.h>
#include <d3dcompiler.h>
#endif
#if RO_HAS_NATIVE_D3D11 || RO_HAS_NATIVE_D3D12
#include <dxgi1_4.h>
#endif
#include <algorithm>
#include <array>
#include <functional>
#include <list>
#include <unordered_map>
#include <chrono>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <cstdlib>
#include <limits>
#include <type_traits>
#include <vector>

#if RO_PLATFORM_LINUX
#include <unistd.h>
#include <condition_variable>
#include <mutex>
#include <thread>
#if RO_HAS_VULKAN && RO_ENABLE_QT6_UI
#include <QGuiApplication>
#endif
#endif

#if RO_HAS_VULKAN
#if RO_PLATFORM_WINDOWS
#define VK_USE_PLATFORM_WIN32_KHR
#endif
#define VK_NO_PROTOTYPES
#include <vulkan/vulkan.h>
#if !RO_PLATFORM_WINDOWS && RO_ENABLE_QT6_UI
#include <QVulkanInstance>
#include <QWindow>
#endif
#endif

#if RO_HAS_NATIVE_D3D12
#pragma comment(lib, "d3d12.lib")
#endif
#if RO_HAS_NATIVE_D3D11
#pragma comment(lib, "d3d11.lib")
#pragma comment(lib, "d3dcompiler.lib")
#endif
#if RO_HAS_NATIVE_D3D11 || RO_HAS_NATIVE_D3D12
#pragma comment(lib, "dxgi.lib")
#endif

namespace {

double VulkanNowMs()
{
    using Clock = std::chrono::steady_clock;
    const Clock::time_point now = Clock::now();
    return std::chrono::duration<double, std::milli>(now.time_since_epoch()).count();
}

#if RO_HAS_VULKAN
constexpr std::uint64_t kVulkanPerfLogIntervalFrames = 120ull;

enum class GpuPass { Scene, Screen, SmaaEdge, SmaaWeights, Resolve, Overlay, Count };
constexpr size_t kGpuPassCount = static_cast<size_t>(GpuPass::Count);

struct VulkanPerfStats {
    double passMs[kGpuPassCount]{};
    std::uint64_t presentedFrames = 0;
    std::uint64_t gpuSamples = 0, draws = 0, pipelineBinds = 0, descriptorBinds = 0;
    std::uint64_t vertexBytes = 0, indexBytes = 0, vertexBinds = 0, indexBinds = 0;
    struct PassStats { std::uint64_t draws = 0, bytes = 0; };
    PassStats passes[static_cast<size_t>(ro::scene::Pass::Count)]{};
    double gpuMs = 0.0, peakGpuMs = 0.0;
    double peakFenceMs = 0.0, peakAcquireMs = 0.0, peakSubmitMs = 0.0, peakPresentMs = 0.0;
    double frameFenceWaitMs = 0.0;
    double frameReleaseTransferMs = 0.0;
    double frameResetFenceMs = 0.0;
    double frameResetDescriptorPoolMs = 0.0;
    double frameAcquireImageMs = 0.0;
    double frameResetCommandBufferMs = 0.0;
    double frameBeginCommandBufferMs = 0.0;
    double presentSubmitMs = 0.0;
    double presentQueuePresentMs = 0.0;
    double presenterWaitMs = 0.0;
    std::uint64_t backBufferUploads = 0;
    double backBufferUploadMs = 0.0;
    double backBufferStageAllocMs = 0.0;
    double backBufferMapCopyMs = 0.0;
    std::uint64_t textureUploads = 0;
    double textureUploadMs = 0.0;
    double textureStageAllocMs = 0.0;
    double textureMapCopyMs = 0.0;
    std::uint64_t immediateCommandBuffers = 0;
    double immediateFrameFenceWaitMs = 0.0;
    double peakImmediateWaitMs = 0.0;
    unsigned batchedUploads = 0;
    unsigned mapSlices = 0, mapDedicated = 0, mapBatches = 0;
    double immediateSubmitWaitMs = 0.0;
    std::uint64_t immediateDetailedLogs = 0;
};

VulkanPerfStats g_vulkanPerfStats;

void MaybeLogVulkanPerfStats()
{
    if (g_vulkanPerfStats.presentedFrames == 0
        || (g_vulkanPerfStats.presentedFrames % kVulkanPerfLogIntervalFrames) != 0) {
        return;
    }

    // GPU times are sampled only after the normal in-flight fence.
    if (DebugLogEnabled(DebugLogPerformance)) {
        const auto& v = g_vulkanPerfStats;
        const double n = static_cast<double>(v.presentedFrames);
        const auto& p = v.passes;
        DbgLog("[VulkanPassPerf] draws/vertexBytes opaque=%.1f/%.0f ground=%.1f/%.0f actors=%.1f/%.0f alphaEffects=%.1f/%.0f overlay=%.1f/%.0f\n",
            p[0].draws/n, p[0].bytes/n, p[1].draws/n, p[1].bytes/n, p[2].draws/n, p[2].bytes/n,
            p[3].draws/n, p[3].bytes/n, p[4].draws/n, p[4].bytes/n);
        if (v.mapSlices || v.mapDedicated)
            DbgLog("[ViewPerfHiRes] mapUploads pooled=%u dedicated=%u submissions=%u stageAlloc=%.3fms stageCopy=%.3fms\n",
                   v.mapSlices, v.mapDedicated, v.mapBatches, v.textureStageAllocMs, v.textureMapCopyMs);
        DbgLog("[VulkanUploadPerf] bytes/frame vertices=%.1f indices=%.1f binds/frame vertices=%.1f indices=%.1f\n",
            v.vertexBytes / n, v.indexBytes / n, v.vertexBinds / n, v.indexBinds / n);
        DbgLog("[ViewPerfHiRes] GPU samples=%llu avg=%.3fms peak=%.3fms sceneDraws/frame=%.1f pipelineBinds/frame=%.1f descriptorBinds/frame=%.1f\n",
            static_cast<unsigned long long>(v.gpuSamples), v.gpuSamples ? v.gpuMs / v.gpuSamples : 0.0,
            v.peakGpuMs, v.draws / n, v.pipelineBinds / n, v.descriptorBinds / n);
        if (v.gpuSamples) {
            const auto avg = [&](GpuPass pass) { return v.passMs[static_cast<size_t>(pass)] / v.gpuSamples; };
            DbgLog("[ViewPerfHiRes] GpuPass avg ms scene=%.3f screen=%.3f smaaEdge=%.3f smaaWeights=%.3f resolve=%.3f overlay=%.3f\n",
                avg(GpuPass::Scene), avg(GpuPass::Screen), avg(GpuPass::SmaaEdge),
                avg(GpuPass::SmaaWeights), avg(GpuPass::Resolve), avg(GpuPass::Overlay));
        }
        DbgLog("[ViewPerfHiRes] Vulkan avg/peak ms fence=%.3f/%.3f acquire=%.3f/%.3f submit=%.3f/%.3f present=%.3f/%.3f uploads=%llu immediateWaitTotal=%.3fms immediateBuffers=%llu batchedUploads=%u frameWaitTotal=%.3fms submitWaitTotal=%.3fms peakSubmitWait=%.3fms presenterWait=%.3fms\n",
            v.frameFenceWaitMs / n, v.peakFenceMs, v.frameAcquireImageMs / n, v.peakAcquireMs,
            v.presentSubmitMs / n, v.peakSubmitMs, v.presentQueuePresentMs / n, v.peakPresentMs,
            static_cast<unsigned long long>(v.textureUploads),
            v.immediateFrameFenceWaitMs + v.immediateSubmitWaitMs,
            static_cast<unsigned long long>(v.immediateCommandBuffers), v.batchedUploads,
            v.immediateFrameFenceWaitMs, v.immediateSubmitWaitMs, v.peakImmediateWaitMs, v.presenterWaitMs / n);
    }
#if RO_LOG_VULKAN_STATS
    const double frameCount = static_cast<double>((std::max)(std::uint64_t{1}, g_vulkanPerfStats.presentedFrames));
    const double backBufferUploads = static_cast<double>((std::max)(std::uint64_t{1}, g_vulkanPerfStats.backBufferUploads));
    const double textureUploads = static_cast<double>((std::max)(std::uint64_t{1}, g_vulkanPerfStats.textureUploads));
    const double immediateCount = static_cast<double>((std::max)(std::uint64_t{1}, g_vulkanPerfStats.immediateCommandBuffers));

    DbgLog(
        "[Render][VulkanPerf] frames=%llu frameWait=%.3fms release=%.3fms resetFence=%.3fms resetDesc=%.3fms acquire=%.3fms resetCmd=%.3fms beginCmd=%.3fms submit=%.3fms present=%.3fms backUploads=%llu upload=%.3fms stage=%.3fms mapcopy=%.3fms texUploads=%llu upload=%.3fms stage=%.3fms mapcopy=%.3fms immediate=%llu frameWait=%.3fms peakSubmitWait=%.3fms submitWait=%.3fms\n",
        static_cast<unsigned long long>(g_vulkanPerfStats.presentedFrames),
        g_vulkanPerfStats.frameFenceWaitMs / frameCount,
        g_vulkanPerfStats.frameReleaseTransferMs / frameCount,
        g_vulkanPerfStats.frameResetFenceMs / frameCount,
        g_vulkanPerfStats.frameResetDescriptorPoolMs / frameCount,
        g_vulkanPerfStats.frameAcquireImageMs / frameCount,
        g_vulkanPerfStats.frameResetCommandBufferMs / frameCount,
        g_vulkanPerfStats.frameBeginCommandBufferMs / frameCount,
        g_vulkanPerfStats.presentSubmitMs / frameCount,
        g_vulkanPerfStats.presentQueuePresentMs / frameCount,
        static_cast<unsigned long long>(g_vulkanPerfStats.backBufferUploads),
        g_vulkanPerfStats.backBufferUploadMs / backBufferUploads,
        g_vulkanPerfStats.backBufferStageAllocMs / backBufferUploads,
        g_vulkanPerfStats.backBufferMapCopyMs / backBufferUploads,
        static_cast<unsigned long long>(g_vulkanPerfStats.textureUploads),
        g_vulkanPerfStats.textureUploadMs / textureUploads,
        g_vulkanPerfStats.textureStageAllocMs / textureUploads,
        g_vulkanPerfStats.textureMapCopyMs / textureUploads,
        static_cast<unsigned long long>(g_vulkanPerfStats.immediateCommandBuffers),
        g_vulkanPerfStats.immediateFrameFenceWaitMs / immediateCount,
        g_vulkanPerfStats.peakImmediateWaitMs,
        g_vulkanPerfStats.immediateSubmitWaitMs / immediateCount);

#endif
    g_vulkanPerfStats = VulkanPerfStats{};
}
#endif

QtUiRenderTargetInfo MakeUnavailableQtUiRenderTargetInfo(RenderBackendType backend, int width, int height)
{
    QtUiRenderTargetInfo info{};
    info.backend = backend;
    info.width = width > 0 ? static_cast<unsigned int>(width) : 0u;
    info.height = height > 0 ? static_cast<unsigned int>(height) : 0u;
    return info;
}

#if RO_HAS_VULKAN
void* VulkanDispatchHandleToVoidPtr(VkInstance handle)
{
    return reinterpret_cast<void*>(handle);
}

void* VulkanDispatchHandleToVoidPtr(VkPhysicalDevice handle)
{
    return reinterpret_cast<void*>(handle);
}

void* VulkanDispatchHandleToVoidPtr(VkDevice handle)
{
    return reinterpret_cast<void*>(handle);
}

void* VulkanDispatchHandleToVoidPtr(VkQueue handle)
{
    return reinterpret_cast<void*>(handle);
}

template <typename Handle>
void* VulkanNonDispatchHandleToVoidPtr(Handle handle)
{
    if constexpr (std::is_pointer_v<Handle>) {
        return reinterpret_cast<void*>(handle);
    } else {
        return reinterpret_cast<void*>(static_cast<uintptr_t>(handle));
    }
}
#endif

class UnsupportedModernRenderDevice : public IRenderDevice {
public:
    explicit UnsupportedModernRenderDevice(RenderBackendType backend)
        : m_backend(backend), m_hwnd(nullptr), m_renderWidth(0), m_renderHeight(0)
    {
    }

    RenderBackendType GetBackendType() const override { return m_backend; }

    bool Initialize(HWND hwnd, RenderBackendBootstrapResult* outResult) override
    {
        m_hwnd = hwnd;
        RefreshRenderSize();
        if (outResult) {
            outResult->backend = m_backend;
            outResult->initHr = static_cast<int>(E_NOTIMPL);
        }
        return false;
    }

    void Shutdown() override
    {
        m_hwnd = nullptr;
        m_renderWidth = 0;
        m_renderHeight = 0;
    }

    void RefreshRenderSize() override
    {
        if (!m_hwnd) {
            m_renderWidth = 0;
            m_renderHeight = 0;
            return;
        }

        RECT clientRect{};
        GetClientRect(m_hwnd, &clientRect);
        m_renderWidth = (std::max)(1, static_cast<int>(clientRect.right - clientRect.left));
        m_renderHeight = (std::max)(1, static_cast<int>(clientRect.bottom - clientRect.top));
    }

    int GetRenderWidth() const override { return m_renderWidth; }
    int GetRenderHeight() const override { return m_renderHeight; }
    HWND GetWindowHandle() const override { return m_hwnd; }
    IDirect3DDevice7* GetLegacyDevice() const override { return nullptr; }
    int ClearColor(unsigned int color) override { (void)color; return -1; }
    int ClearDepth() override { return -1; }
    int Present(bool vertSync) override { (void)vertSync; return -1; }
    bool UpdateBackBufferFromMemory(const void* bgraPixels, int width, int height, int pitch) override { (void)bgraPixels; (void)width; (void)height; (void)pitch; return false; }
    bool BeginScene() override { return false; }
    bool PrepareOverlayPass() override { return false; }
    void EndScene() override {}
    void SetTransform(D3DTRANSFORMSTATETYPE state, const D3DMATRIX* matrix) override { (void)state; (void)matrix; }
    void SetRenderState(D3DRENDERSTATETYPE state, DWORD value) override { (void)state; (void)value; }
    void SetTextureStageState(DWORD stage, D3DTEXTURESTAGESTATETYPE type, DWORD value) override { (void)stage; (void)type; (void)value; }
    void BindTexture(DWORD stage, CTexture* texture) override { (void)stage; (void)texture; }
    void DrawPrimitive(D3DPRIMITIVETYPE primitiveType, DWORD vertexFormat, const void* vertices, DWORD vertexCount, DWORD flags) override { (void)primitiveType; (void)vertexFormat; (void)vertices; (void)vertexCount; (void)flags; }
    void DrawIndexedPrimitive(D3DPRIMITIVETYPE primitiveType, DWORD vertexFormat, const void* vertices, DWORD vertexCount, const unsigned short* indices, DWORD indexCount, DWORD flags) override { (void)primitiveType; (void)vertexFormat; (void)vertices; (void)vertexCount; (void)indices; (void)indexCount; (void)flags; }
    void AdjustTextureSize(unsigned int* width, unsigned int* height) override { (void)width; (void)height; }
    void ReleaseTextureResource(CTexture* texture) override { (void)texture; }
    bool CreateTextureResource(CTexture* texture, unsigned int requestedWidth, unsigned int requestedHeight, int pixelFormat, unsigned int* outSurfaceWidth, unsigned int* outSurfaceHeight) override { (void)texture; (void)requestedWidth; (void)requestedHeight; (void)pixelFormat; if (outSurfaceWidth) { *outSurfaceWidth = 0; } if (outSurfaceHeight) { *outSurfaceHeight = 0; } return false; }
    bool UpdateTextureResource(CTexture* texture, int x, int y, int w, int h, const unsigned int* data, bool skipColorKey, int pitch) override { (void)texture; (void)x; (void)y; (void)w; (void)h; (void)data; (void)skipColorKey; (void)pitch; return false; }
    bool GetQtUiRenderTargetInfo(QtUiRenderTargetInfo* outInfo) const override { if (outInfo) { *outInfo = MakeUnavailableQtUiRenderTargetInfo(m_backend, m_renderWidth, m_renderHeight); } return false; }
    bool GetQtUiTextureTargetInfo(const CTexture* texture, QtUiRenderTargetInfo* outInfo) const override { (void)texture; if (outInfo) { *outInfo = MakeUnavailableQtUiRenderTargetInfo(m_backend, m_renderWidth, m_renderHeight); } return false; }

private:
    RenderBackendType m_backend;
    HWND m_hwnd;
    int m_renderWidth;
    int m_renderHeight;
};

#if RO_HAS_VULKAN
HMODULE g_vulkanModule = nullptr;

PFN_vkGetInstanceProcAddr vkGetInstanceProcAddr = nullptr;
PFN_vkGetDeviceProcAddr vkGetDeviceProcAddr = nullptr;
PFN_vkCreateInstance vkCreateInstance = nullptr;
PFN_vkEnumerateInstanceExtensionProperties vkEnumerateInstanceExtensionProperties = nullptr;
PFN_vkDestroyInstance vkDestroyInstance = nullptr;
PFN_vkEnumeratePhysicalDevices vkEnumeratePhysicalDevices = nullptr;
PFN_vkGetPhysicalDeviceQueueFamilyProperties vkGetPhysicalDeviceQueueFamilyProperties = nullptr;
PFN_vkGetPhysicalDeviceMemoryProperties vkGetPhysicalDeviceMemoryProperties = nullptr;
PFN_vkGetPhysicalDeviceFeatures vkGetPhysicalDeviceFeatures = nullptr;
PFN_vkGetPhysicalDeviceProperties vkGetPhysicalDeviceProperties = nullptr;
PFN_vkGetPhysicalDeviceFormatProperties vkGetPhysicalDeviceFormatProperties = nullptr;
PFN_vkEnumerateDeviceExtensionProperties vkEnumerateDeviceExtensionProperties = nullptr;
PFN_vkCreateDevice vkCreateDevice = nullptr;
PFN_vkDestroyDevice vkDestroyDevice = nullptr;
PFN_vkGetDeviceQueue vkGetDeviceQueue = nullptr;
PFN_vkQueueSubmit vkQueueSubmit = nullptr;
PFN_vkDeviceWaitIdle vkDeviceWaitIdle = nullptr;
PFN_vkCreateFence vkCreateFence = nullptr;
PFN_vkDestroyFence vkDestroyFence = nullptr;
PFN_vkResetFences vkResetFences = nullptr;
PFN_vkWaitForFences vkWaitForFences = nullptr;
PFN_vkGetFenceStatus vkGetFenceStatus = nullptr;
PFN_vkCreateSemaphore vkCreateSemaphore = nullptr;
PFN_vkDestroySemaphore vkDestroySemaphore = nullptr;
PFN_vkCreateImageView vkCreateImageView = nullptr;
PFN_vkDestroyImageView vkDestroyImageView = nullptr;
PFN_vkCreateCommandPool vkCreateCommandPool = nullptr;
PFN_vkDestroyCommandPool vkDestroyCommandPool = nullptr;
PFN_vkAllocateCommandBuffers vkAllocateCommandBuffers = nullptr;
PFN_vkFreeCommandBuffers vkFreeCommandBuffers = nullptr;
PFN_vkBeginCommandBuffer vkBeginCommandBuffer = nullptr;
PFN_vkEndCommandBuffer vkEndCommandBuffer = nullptr;
PFN_vkResetCommandBuffer vkResetCommandBuffer = nullptr;
PFN_vkCreateFramebuffer vkCreateFramebuffer = nullptr;
PFN_vkDestroyFramebuffer vkDestroyFramebuffer = nullptr;
PFN_vkCreateRenderPass vkCreateRenderPass = nullptr;
PFN_vkDestroyRenderPass vkDestroyRenderPass = nullptr;
PFN_vkCreateShaderModule vkCreateShaderModule = nullptr;
PFN_vkDestroyShaderModule vkDestroyShaderModule = nullptr;
PFN_vkCreatePipelineLayout vkCreatePipelineLayout = nullptr;
PFN_vkDestroyPipelineLayout vkDestroyPipelineLayout = nullptr;
PFN_vkCreateGraphicsPipelines vkCreateGraphicsPipelines = nullptr;
PFN_vkDestroyPipeline vkDestroyPipeline = nullptr;
PFN_vkCreateDescriptorSetLayout vkCreateDescriptorSetLayout = nullptr;
PFN_vkDestroyDescriptorSetLayout vkDestroyDescriptorSetLayout = nullptr;
PFN_vkCreateDescriptorPool vkCreateDescriptorPool = nullptr;
PFN_vkDestroyDescriptorPool vkDestroyDescriptorPool = nullptr;
PFN_vkResetDescriptorPool vkResetDescriptorPool = nullptr;
PFN_vkAllocateDescriptorSets vkAllocateDescriptorSets = nullptr;
PFN_vkUpdateDescriptorSets vkUpdateDescriptorSets = nullptr;
PFN_vkCreateSampler vkCreateSampler = nullptr;
PFN_vkDestroySampler vkDestroySampler = nullptr;
PFN_vkCreateImage vkCreateImage = nullptr;
PFN_vkDestroyImage vkDestroyImage = nullptr;
PFN_vkGetImageMemoryRequirements vkGetImageMemoryRequirements = nullptr;
PFN_vkBindImageMemory vkBindImageMemory = nullptr;
PFN_vkCreateBuffer vkCreateBuffer = nullptr;
PFN_vkDestroyBuffer vkDestroyBuffer = nullptr;
PFN_vkGetBufferMemoryRequirements vkGetBufferMemoryRequirements = nullptr;
PFN_vkAllocateMemory vkAllocateMemory = nullptr;
PFN_vkFreeMemory vkFreeMemory = nullptr;
PFN_vkBindBufferMemory vkBindBufferMemory = nullptr;
PFN_vkMapMemory vkMapMemory = nullptr;
PFN_vkUnmapMemory vkUnmapMemory = nullptr;
PFN_vkCmdSetViewport vkCmdSetViewport = nullptr;
PFN_vkCmdSetScissor vkCmdSetScissor = nullptr;
PFN_vkCmdBeginRenderPass vkCmdBeginRenderPass = nullptr;
PFN_vkCmdEndRenderPass vkCmdEndRenderPass = nullptr;
PFN_vkCmdBindPipeline vkCmdBindPipeline = nullptr;
PFN_vkCmdBindDescriptorSets vkCmdBindDescriptorSets = nullptr;
PFN_vkCmdPushConstants vkCmdPushConstants = nullptr;
PFN_vkCmdBindVertexBuffers vkCmdBindVertexBuffers = nullptr;
PFN_vkCmdBindIndexBuffer vkCmdBindIndexBuffer = nullptr;
PFN_vkCmdDraw vkCmdDraw = nullptr;
PFN_vkCmdDrawIndexed vkCmdDrawIndexed = nullptr;
PFN_vkCmdPipelineBarrier vkCmdPipelineBarrier = nullptr;
PFN_vkCmdCopyImage vkCmdCopyImage = nullptr;
PFN_vkCmdBlitImage vkCmdBlitImage = nullptr;
PFN_vkCmdCopyBufferToImage vkCmdCopyBufferToImage = nullptr;
PFN_vkCmdCopyImageToBuffer vkCmdCopyImageToBuffer = nullptr;
PFN_vkDestroySurfaceKHR vkDestroySurfaceKHR = nullptr;
PFN_vkGetPhysicalDeviceSurfaceSupportKHR vkGetPhysicalDeviceSurfaceSupportKHR = nullptr;
PFN_vkGetPhysicalDeviceSurfaceCapabilitiesKHR vkGetPhysicalDeviceSurfaceCapabilitiesKHR = nullptr;
PFN_vkGetPhysicalDeviceSurfaceFormatsKHR vkGetPhysicalDeviceSurfaceFormatsKHR = nullptr;
PFN_vkGetPhysicalDeviceSurfacePresentModesKHR vkGetPhysicalDeviceSurfacePresentModesKHR = nullptr;
PFN_vkCreateSwapchainKHR vkCreateSwapchainKHR = nullptr;
PFN_vkDestroySwapchainKHR vkDestroySwapchainKHR = nullptr;
PFN_vkGetSwapchainImagesKHR vkGetSwapchainImagesKHR = nullptr;
PFN_vkAcquireNextImageKHR vkAcquireNextImageKHR = nullptr;
PFN_vkQueuePresentKHR vkQueuePresentKHR = nullptr;

bool LoadVulkanLoader()
{
    if (vkGetInstanceProcAddr) {
        return true;
    }

#if RO_PLATFORM_LINUX
    // Prefer the discrete NVIDIA ICD on hybrid laptops unless the user already
    // supplied explicit Vulkan/PRIME environment configuration.
    const bool hasNvidiaDriver = access("/proc/driver/nvidia/version", R_OK) == 0;
    if (hasNvidiaDriver) {
        if (!std::getenv("VK_LOADER_DRIVERS_SELECT")) {
            setenv("VK_LOADER_DRIVERS_SELECT", "*nvidia*", 0);
        }
        if (!std::getenv("__VK_LAYER_NV_optimus")) {
            setenv("__VK_LAYER_NV_optimus", "NVIDIA_only", 0);
        }
        if (!std::getenv("__NV_PRIME_RENDER_OFFLOAD")) {
            setenv("__NV_PRIME_RENDER_OFFLOAD", "1", 0);
        }
        if (!std::getenv("__GLX_VENDOR_LIBRARY_NAME")) {
            setenv("__GLX_VENDOR_LIBRARY_NAME", "nvidia", 0);
        }
    }
#endif

    if (!g_vulkanModule) {
#if RO_PLATFORM_WINDOWS
        g_vulkanModule = LoadLibraryA("vulkan-1.dll");
#elif RO_PLATFORM_MACOS
        g_vulkanModule = LoadLibraryA("@executable_path/../Frameworks/libvulkan.1.dylib");
        if (!g_vulkanModule) g_vulkanModule = LoadLibraryA("libvulkan.1.dylib");
#elif RO_PLATFORM_LINUX
        g_vulkanModule = LoadLibraryA("libvulkan.so.1");
#else
#error "Unknown platform"
#endif
    }
    if (!g_vulkanModule) {
        DbgError("[Render] Vulkan loader not found.\n");
        return false;
    }

    vkGetInstanceProcAddr = reinterpret_cast<PFN_vkGetInstanceProcAddr>(GetProcAddress(g_vulkanModule, "vkGetInstanceProcAddr"));
    if (!vkGetInstanceProcAddr) {
        DbgError("[Render] Vulkan loader missing vkGetInstanceProcAddr.\n");
        return false;
    }

    vkCreateInstance = reinterpret_cast<PFN_vkCreateInstance>(vkGetInstanceProcAddr(nullptr, "vkCreateInstance"));
    vkEnumerateInstanceExtensionProperties = reinterpret_cast<PFN_vkEnumerateInstanceExtensionProperties>(
        vkGetInstanceProcAddr(nullptr, "vkEnumerateInstanceExtensionProperties"));
    return vkCreateInstance != nullptr && vkEnumerateInstanceExtensionProperties != nullptr;
}

bool LoadVulkanInstanceFunctions(VkInstance instance)
{
    if (!vkGetInstanceProcAddr || !instance) {
        return false;
    }

    vkDestroyInstance = reinterpret_cast<PFN_vkDestroyInstance>(vkGetInstanceProcAddr(instance, "vkDestroyInstance"));
    vkEnumeratePhysicalDevices = reinterpret_cast<PFN_vkEnumeratePhysicalDevices>(vkGetInstanceProcAddr(instance, "vkEnumeratePhysicalDevices"));
    vkGetPhysicalDeviceQueueFamilyProperties = reinterpret_cast<PFN_vkGetPhysicalDeviceQueueFamilyProperties>(vkGetInstanceProcAddr(instance, "vkGetPhysicalDeviceQueueFamilyProperties"));
    vkGetPhysicalDeviceMemoryProperties = reinterpret_cast<PFN_vkGetPhysicalDeviceMemoryProperties>(vkGetInstanceProcAddr(instance, "vkGetPhysicalDeviceMemoryProperties"));
    vkGetPhysicalDeviceFeatures = reinterpret_cast<PFN_vkGetPhysicalDeviceFeatures>(vkGetInstanceProcAddr(instance, "vkGetPhysicalDeviceFeatures"));
    vkGetPhysicalDeviceProperties = reinterpret_cast<PFN_vkGetPhysicalDeviceProperties>(vkGetInstanceProcAddr(instance, "vkGetPhysicalDeviceProperties"));
    vkGetPhysicalDeviceFormatProperties = reinterpret_cast<PFN_vkGetPhysicalDeviceFormatProperties>(vkGetInstanceProcAddr(instance, "vkGetPhysicalDeviceFormatProperties"));
    vkEnumerateDeviceExtensionProperties = reinterpret_cast<PFN_vkEnumerateDeviceExtensionProperties>(vkGetInstanceProcAddr(instance, "vkEnumerateDeviceExtensionProperties"));
    vkCreateDevice = reinterpret_cast<PFN_vkCreateDevice>(vkGetInstanceProcAddr(instance, "vkCreateDevice"));
    vkDestroySurfaceKHR = reinterpret_cast<PFN_vkDestroySurfaceKHR>(vkGetInstanceProcAddr(instance, "vkDestroySurfaceKHR"));
    vkGetPhysicalDeviceSurfaceSupportKHR = reinterpret_cast<PFN_vkGetPhysicalDeviceSurfaceSupportKHR>(vkGetInstanceProcAddr(instance, "vkGetPhysicalDeviceSurfaceSupportKHR"));
    vkGetPhysicalDeviceSurfaceCapabilitiesKHR = reinterpret_cast<PFN_vkGetPhysicalDeviceSurfaceCapabilitiesKHR>(vkGetInstanceProcAddr(instance, "vkGetPhysicalDeviceSurfaceCapabilitiesKHR"));
    vkGetPhysicalDeviceSurfaceFormatsKHR = reinterpret_cast<PFN_vkGetPhysicalDeviceSurfaceFormatsKHR>(vkGetInstanceProcAddr(instance, "vkGetPhysicalDeviceSurfaceFormatsKHR"));
    vkGetPhysicalDeviceSurfacePresentModesKHR = reinterpret_cast<PFN_vkGetPhysicalDeviceSurfacePresentModesKHR>(vkGetInstanceProcAddr(instance, "vkGetPhysicalDeviceSurfacePresentModesKHR"));
    vkGetDeviceProcAddr = reinterpret_cast<PFN_vkGetDeviceProcAddr>(vkGetInstanceProcAddr(instance, "vkGetDeviceProcAddr"));

    return vkDestroyInstance
        && vkEnumeratePhysicalDevices
        && vkGetPhysicalDeviceQueueFamilyProperties
        && vkGetPhysicalDeviceMemoryProperties
        && vkGetPhysicalDeviceFeatures
        && vkGetPhysicalDeviceProperties
        && vkGetPhysicalDeviceFormatProperties
        && vkEnumerateDeviceExtensionProperties
        && vkCreateDevice
        && vkDestroySurfaceKHR
        && vkGetPhysicalDeviceSurfaceSupportKHR
        && vkGetPhysicalDeviceSurfaceCapabilitiesKHR
        && vkGetPhysicalDeviceSurfaceFormatsKHR
        && vkGetPhysicalDeviceSurfacePresentModesKHR
        && vkGetDeviceProcAddr;
}

bool HasInstanceExtension(const char* extensionName)
{
    if (!vkEnumerateInstanceExtensionProperties || !extensionName) {
        return false;
    }

    uint32_t extensionCount = 0;
    if (vkEnumerateInstanceExtensionProperties(nullptr, &extensionCount, nullptr) != VK_SUCCESS || extensionCount == 0) {
        return false;
    }

    std::vector<VkExtensionProperties> extensions(extensionCount);
    if (vkEnumerateInstanceExtensionProperties(nullptr, &extensionCount, extensions.data()) != VK_SUCCESS) {
        return false;
    }

    for (const VkExtensionProperties& extension : extensions) {
        if (std::strcmp(extension.extensionName, extensionName) == 0) {
            return true;
        }
    }
    return false;
}

bool LoadVulkanDeviceFunctions(VkDevice device)
{
    if (!vkGetDeviceProcAddr || !device) {
        return false;
    }

    vkDestroyDevice = reinterpret_cast<PFN_vkDestroyDevice>(vkGetDeviceProcAddr(device, "vkDestroyDevice"));
    vkGetDeviceQueue = reinterpret_cast<PFN_vkGetDeviceQueue>(vkGetDeviceProcAddr(device, "vkGetDeviceQueue"));
    vkQueueSubmit = reinterpret_cast<PFN_vkQueueSubmit>(vkGetDeviceProcAddr(device, "vkQueueSubmit"));
    vkDeviceWaitIdle = reinterpret_cast<PFN_vkDeviceWaitIdle>(vkGetDeviceProcAddr(device, "vkDeviceWaitIdle"));
    vkCreateFence = reinterpret_cast<PFN_vkCreateFence>(vkGetDeviceProcAddr(device, "vkCreateFence"));
    vkDestroyFence = reinterpret_cast<PFN_vkDestroyFence>(vkGetDeviceProcAddr(device, "vkDestroyFence"));
    vkResetFences = reinterpret_cast<PFN_vkResetFences>(vkGetDeviceProcAddr(device, "vkResetFences"));
    vkGetFenceStatus = reinterpret_cast<PFN_vkGetFenceStatus>(vkGetDeviceProcAddr(device, "vkGetFenceStatus"));
    vkWaitForFences = reinterpret_cast<PFN_vkWaitForFences>(vkGetDeviceProcAddr(device, "vkWaitForFences"));
    vkCreateSemaphore = reinterpret_cast<PFN_vkCreateSemaphore>(vkGetDeviceProcAddr(device, "vkCreateSemaphore"));
    vkDestroySemaphore = reinterpret_cast<PFN_vkDestroySemaphore>(vkGetDeviceProcAddr(device, "vkDestroySemaphore"));
    vkCreateImageView = reinterpret_cast<PFN_vkCreateImageView>(vkGetDeviceProcAddr(device, "vkCreateImageView"));
    vkDestroyImageView = reinterpret_cast<PFN_vkDestroyImageView>(vkGetDeviceProcAddr(device, "vkDestroyImageView"));
    vkCreateCommandPool = reinterpret_cast<PFN_vkCreateCommandPool>(vkGetDeviceProcAddr(device, "vkCreateCommandPool"));
    vkDestroyCommandPool = reinterpret_cast<PFN_vkDestroyCommandPool>(vkGetDeviceProcAddr(device, "vkDestroyCommandPool"));
    vkAllocateCommandBuffers = reinterpret_cast<PFN_vkAllocateCommandBuffers>(vkGetDeviceProcAddr(device, "vkAllocateCommandBuffers"));
    vkFreeCommandBuffers = reinterpret_cast<PFN_vkFreeCommandBuffers>(vkGetDeviceProcAddr(device, "vkFreeCommandBuffers"));
    vkBeginCommandBuffer = reinterpret_cast<PFN_vkBeginCommandBuffer>(vkGetDeviceProcAddr(device, "vkBeginCommandBuffer"));
    vkEndCommandBuffer = reinterpret_cast<PFN_vkEndCommandBuffer>(vkGetDeviceProcAddr(device, "vkEndCommandBuffer"));
    vkResetCommandBuffer = reinterpret_cast<PFN_vkResetCommandBuffer>(vkGetDeviceProcAddr(device, "vkResetCommandBuffer"));
    vkCreateFramebuffer = reinterpret_cast<PFN_vkCreateFramebuffer>(vkGetDeviceProcAddr(device, "vkCreateFramebuffer"));
    vkDestroyFramebuffer = reinterpret_cast<PFN_vkDestroyFramebuffer>(vkGetDeviceProcAddr(device, "vkDestroyFramebuffer"));
    vkCreateRenderPass = reinterpret_cast<PFN_vkCreateRenderPass>(vkGetDeviceProcAddr(device, "vkCreateRenderPass"));
    vkDestroyRenderPass = reinterpret_cast<PFN_vkDestroyRenderPass>(vkGetDeviceProcAddr(device, "vkDestroyRenderPass"));
    vkCreateShaderModule = reinterpret_cast<PFN_vkCreateShaderModule>(vkGetDeviceProcAddr(device, "vkCreateShaderModule"));
    vkDestroyShaderModule = reinterpret_cast<PFN_vkDestroyShaderModule>(vkGetDeviceProcAddr(device, "vkDestroyShaderModule"));
    vkCreatePipelineLayout = reinterpret_cast<PFN_vkCreatePipelineLayout>(vkGetDeviceProcAddr(device, "vkCreatePipelineLayout"));
    vkDestroyPipelineLayout = reinterpret_cast<PFN_vkDestroyPipelineLayout>(vkGetDeviceProcAddr(device, "vkDestroyPipelineLayout"));
    vkCreateGraphicsPipelines = reinterpret_cast<PFN_vkCreateGraphicsPipelines>(vkGetDeviceProcAddr(device, "vkCreateGraphicsPipelines"));
    vkDestroyPipeline = reinterpret_cast<PFN_vkDestroyPipeline>(vkGetDeviceProcAddr(device, "vkDestroyPipeline"));
    vkCreateDescriptorSetLayout = reinterpret_cast<PFN_vkCreateDescriptorSetLayout>(vkGetDeviceProcAddr(device, "vkCreateDescriptorSetLayout"));
    vkDestroyDescriptorSetLayout = reinterpret_cast<PFN_vkDestroyDescriptorSetLayout>(vkGetDeviceProcAddr(device, "vkDestroyDescriptorSetLayout"));
    vkCreateDescriptorPool = reinterpret_cast<PFN_vkCreateDescriptorPool>(vkGetDeviceProcAddr(device, "vkCreateDescriptorPool"));
    vkDestroyDescriptorPool = reinterpret_cast<PFN_vkDestroyDescriptorPool>(vkGetDeviceProcAddr(device, "vkDestroyDescriptorPool"));
    vkResetDescriptorPool = reinterpret_cast<PFN_vkResetDescriptorPool>(vkGetDeviceProcAddr(device, "vkResetDescriptorPool"));
    vkAllocateDescriptorSets = reinterpret_cast<PFN_vkAllocateDescriptorSets>(vkGetDeviceProcAddr(device, "vkAllocateDescriptorSets"));
    vkUpdateDescriptorSets = reinterpret_cast<PFN_vkUpdateDescriptorSets>(vkGetDeviceProcAddr(device, "vkUpdateDescriptorSets"));
    vkCreateSampler = reinterpret_cast<PFN_vkCreateSampler>(vkGetDeviceProcAddr(device, "vkCreateSampler"));
    vkDestroySampler = reinterpret_cast<PFN_vkDestroySampler>(vkGetDeviceProcAddr(device, "vkDestroySampler"));
    vkCreateImage = reinterpret_cast<PFN_vkCreateImage>(vkGetDeviceProcAddr(device, "vkCreateImage"));
    vkDestroyImage = reinterpret_cast<PFN_vkDestroyImage>(vkGetDeviceProcAddr(device, "vkDestroyImage"));
    vkGetImageMemoryRequirements = reinterpret_cast<PFN_vkGetImageMemoryRequirements>(vkGetDeviceProcAddr(device, "vkGetImageMemoryRequirements"));
    vkBindImageMemory = reinterpret_cast<PFN_vkBindImageMemory>(vkGetDeviceProcAddr(device, "vkBindImageMemory"));
    vkCreateBuffer = reinterpret_cast<PFN_vkCreateBuffer>(vkGetDeviceProcAddr(device, "vkCreateBuffer"));
    vkDestroyBuffer = reinterpret_cast<PFN_vkDestroyBuffer>(vkGetDeviceProcAddr(device, "vkDestroyBuffer"));
    vkGetBufferMemoryRequirements = reinterpret_cast<PFN_vkGetBufferMemoryRequirements>(vkGetDeviceProcAddr(device, "vkGetBufferMemoryRequirements"));
    vkAllocateMemory = reinterpret_cast<PFN_vkAllocateMemory>(vkGetDeviceProcAddr(device, "vkAllocateMemory"));
    vkFreeMemory = reinterpret_cast<PFN_vkFreeMemory>(vkGetDeviceProcAddr(device, "vkFreeMemory"));
    vkBindBufferMemory = reinterpret_cast<PFN_vkBindBufferMemory>(vkGetDeviceProcAddr(device, "vkBindBufferMemory"));
    vkMapMemory = reinterpret_cast<PFN_vkMapMemory>(vkGetDeviceProcAddr(device, "vkMapMemory"));
    vkUnmapMemory = reinterpret_cast<PFN_vkUnmapMemory>(vkGetDeviceProcAddr(device, "vkUnmapMemory"));
    vkCmdSetViewport = reinterpret_cast<PFN_vkCmdSetViewport>(vkGetDeviceProcAddr(device, "vkCmdSetViewport"));
    vkCmdSetScissor = reinterpret_cast<PFN_vkCmdSetScissor>(vkGetDeviceProcAddr(device, "vkCmdSetScissor"));
    vkCmdBeginRenderPass = reinterpret_cast<PFN_vkCmdBeginRenderPass>(vkGetDeviceProcAddr(device, "vkCmdBeginRenderPass"));
    vkCmdEndRenderPass = reinterpret_cast<PFN_vkCmdEndRenderPass>(vkGetDeviceProcAddr(device, "vkCmdEndRenderPass"));
    vkCmdBindPipeline = reinterpret_cast<PFN_vkCmdBindPipeline>(vkGetDeviceProcAddr(device, "vkCmdBindPipeline"));
    vkCmdBindDescriptorSets = reinterpret_cast<PFN_vkCmdBindDescriptorSets>(vkGetDeviceProcAddr(device, "vkCmdBindDescriptorSets"));
    vkCmdPushConstants = reinterpret_cast<PFN_vkCmdPushConstants>(vkGetDeviceProcAddr(device, "vkCmdPushConstants"));
    vkCmdBindVertexBuffers = reinterpret_cast<PFN_vkCmdBindVertexBuffers>(vkGetDeviceProcAddr(device, "vkCmdBindVertexBuffers"));
    vkCmdBindIndexBuffer = reinterpret_cast<PFN_vkCmdBindIndexBuffer>(vkGetDeviceProcAddr(device, "vkCmdBindIndexBuffer"));
    vkCmdDraw = reinterpret_cast<PFN_vkCmdDraw>(vkGetDeviceProcAddr(device, "vkCmdDraw"));
    vkCmdDrawIndexed = reinterpret_cast<PFN_vkCmdDrawIndexed>(vkGetDeviceProcAddr(device, "vkCmdDrawIndexed"));
    vkCmdPipelineBarrier = reinterpret_cast<PFN_vkCmdPipelineBarrier>(vkGetDeviceProcAddr(device, "vkCmdPipelineBarrier"));
    vkCmdCopyImage = reinterpret_cast<PFN_vkCmdCopyImage>(vkGetDeviceProcAddr(device, "vkCmdCopyImage"));
    vkCmdBlitImage = reinterpret_cast<PFN_vkCmdBlitImage>(vkGetDeviceProcAddr(device, "vkCmdBlitImage"));
    vkCmdCopyBufferToImage = reinterpret_cast<PFN_vkCmdCopyBufferToImage>(vkGetDeviceProcAddr(device, "vkCmdCopyBufferToImage"));
    vkCmdCopyImageToBuffer = reinterpret_cast<PFN_vkCmdCopyImageToBuffer>(vkGetDeviceProcAddr(device, "vkCmdCopyImageToBuffer"));
    vkCreateSwapchainKHR = reinterpret_cast<PFN_vkCreateSwapchainKHR>(vkGetDeviceProcAddr(device, "vkCreateSwapchainKHR"));
    vkDestroySwapchainKHR = reinterpret_cast<PFN_vkDestroySwapchainKHR>(vkGetDeviceProcAddr(device, "vkDestroySwapchainKHR"));
    vkGetSwapchainImagesKHR = reinterpret_cast<PFN_vkGetSwapchainImagesKHR>(vkGetDeviceProcAddr(device, "vkGetSwapchainImagesKHR"));
    vkAcquireNextImageKHR = reinterpret_cast<PFN_vkAcquireNextImageKHR>(vkGetDeviceProcAddr(device, "vkAcquireNextImageKHR"));
    vkQueuePresentKHR = reinterpret_cast<PFN_vkQueuePresentKHR>(vkGetDeviceProcAddr(device, "vkQueuePresentKHR"));

    return vkDestroyDevice
        && vkGetDeviceQueue
        && vkQueueSubmit
        && vkDeviceWaitIdle
        && vkCreateFence
        && vkDestroyFence
        && vkResetFences
        && vkWaitForFences
        && vkCreateSemaphore
        && vkDestroySemaphore
        && vkCreateImageView
        && vkDestroyImageView
        && vkCreateCommandPool
        && vkDestroyCommandPool
        && vkAllocateCommandBuffers
        && vkFreeCommandBuffers
        && vkBeginCommandBuffer
        && vkEndCommandBuffer
        && vkResetCommandBuffer
        && vkCreateFramebuffer
        && vkDestroyFramebuffer
        && vkCreateRenderPass
        && vkDestroyRenderPass
        && vkCreateShaderModule
        && vkDestroyShaderModule
        && vkCreatePipelineLayout
        && vkDestroyPipelineLayout
        && vkCreateGraphicsPipelines
        && vkDestroyPipeline
        && vkCreateDescriptorSetLayout
        && vkDestroyDescriptorSetLayout
        && vkCreateDescriptorPool
        && vkDestroyDescriptorPool
        && vkResetDescriptorPool
        && vkAllocateDescriptorSets
        && vkUpdateDescriptorSets
        && vkCreateSampler
        && vkDestroySampler
        && vkCreateImage
        && vkDestroyImage
        && vkGetImageMemoryRequirements
        && vkBindImageMemory
        && vkCreateBuffer
        && vkDestroyBuffer
        && vkGetBufferMemoryRequirements
        && vkAllocateMemory
        && vkFreeMemory
        && vkBindBufferMemory
        && vkMapMemory
        && vkUnmapMemory
        && vkCmdSetViewport
        && vkCmdSetScissor
        && vkCmdBeginRenderPass
        && vkCmdEndRenderPass
        && vkCmdBindPipeline
        && vkCmdBindDescriptorSets
        && vkCmdPushConstants
        && vkCmdBindVertexBuffers
        && vkCmdBindIndexBuffer
        && vkCmdDraw
        && vkCmdDrawIndexed
        && vkCmdPipelineBarrier
        && vkCmdCopyImage
        && vkCmdBlitImage
        && vkCmdCopyBufferToImage
        && vkCreateSwapchainKHR
        && vkDestroySwapchainKHR
        && vkGetSwapchainImagesKHR
        && vkAcquireNextImageKHR
        && vkQueuePresentKHR;
}
#endif

template <typename T>
void SafeRelease(T*& value)
{
    if (value) {
        value->Release();
        value = nullptr;
    }
}

#if RO_HAS_VULKAN
static constexpr UINT kModernTextureSlotCount = 2;

VkPrimitiveTopology ConvertPrimitiveTopologyVk(D3DPRIMITIVETYPE primitiveType);
VkBlendFactor ConvertBlendFactorVk(D3DBLEND blend);
VkCullModeFlags ConvertCullModeVk(D3DCULL cullMode);
#endif

unsigned int CountTrailingZeros(unsigned int mask)
{
    if (mask == 0u) {
        return 0u;
    }

    unsigned int shift = 0u;
    while ((mask & 1u) == 0u) {
        mask >>= 1u;
        ++shift;
    }
    return shift;
}

unsigned int CountBits(unsigned int mask)
{
    unsigned int bits = 0u;
    while (mask != 0u) {
        bits += mask & 1u;
        mask >>= 1u;
    }
    return bits;
}

unsigned int PackChannel(unsigned int value, unsigned int mask)
{
    if (mask == 0u) {
        return 0u;
    }

    const unsigned int shift = CountTrailingZeros(mask);
    const unsigned int bits = CountBits(mask);
    if (bits == 0u) {
        return 0u;
    }

    const unsigned int maxValue = (1u << bits) - 1u;
    const unsigned int scaled = (value * maxValue + 127u) / 255u;
    return (scaled << shift) & mask;
}

unsigned int ConvertArgbToSurfacePixel(unsigned int argb, const DDPIXELFORMAT& pf)
{
    const unsigned int alpha = (argb >> 24) & 0xFFu;
    const unsigned int red = (argb >> 16) & 0xFFu;
    const unsigned int green = (argb >> 8) & 0xFFu;
    const unsigned int blue = argb & 0xFFu;

    if (pf.dwRGBBitCount == 32
        && pf.dwRBitMask == 0x00FF0000u
        && pf.dwGBitMask == 0x0000FF00u
        && pf.dwBBitMask == 0x000000FFu
        && pf.dwRGBAlphaBitMask == 0xFF000000u) {
        return argb;
    }

    return PackChannel(alpha, pf.dwRGBAlphaBitMask)
        | PackChannel(red, pf.dwRBitMask)
        | PackChannel(green, pf.dwGBitMask)
        | PackChannel(blue, pf.dwBBitMask);
}

unsigned int GetSurfaceColorKey(const DDPIXELFORMAT& pf)
{
    return pf.dwRBitMask | pf.dwBBitMask;
}

void ReleaseTextureMembers(CTexture* texture)
{
    if (!texture) {
        return;
    }

    if (texture->m_pddsSurface) {
        texture->m_pddsSurface->Release();
        texture->m_pddsSurface = nullptr;
    }

    if (texture->m_backendTextureView) {
        texture->m_backendTextureView->Release();
        texture->m_backendTextureView = nullptr;
    }

    if (texture->m_backendTextureObject) {
        texture->m_backendTextureObject->Release();
        texture->m_backendTextureObject = nullptr;
    }

    if (texture->m_backendTextureUpload) {
        texture->m_backendTextureUpload->Release();
        texture->m_backendTextureUpload = nullptr;
    }
}

#if RO_HAS_VULKAN
// Only optimal-tiled images of the same lifetime class share pages. Each image
// owns a distinct aligned range until its deferred destruction completes.
struct TextureMemoryPage {
    VkDevice device;
    VkDeviceMemory memory;
    uint32_t type;
    VkDeviceSize next = 0;
    TextureMemoryPage(VkDevice d, uint32_t t) : device(d), memory(VK_NULL_HANDLE), type(t) {}
    ~TextureMemoryPage() {
        if (memory) vkFreeMemory(device, memory, nullptr);
    }
};

class VulkanTextureHandle final : public IUnknown {
public:
    VulkanTextureHandle(VkDevice device, uint32_t width, uint32_t height)
        : m_refCount(1), m_device(device), m_width(width), m_height(height),
          m_image(VK_NULL_HANDLE), m_memory(VK_NULL_HANDLE), m_view(VK_NULL_HANDLE),
          m_layout(VK_IMAGE_LAYOUT_UNDEFINED)
    {
    }

    HRESULT STDMETHODCALLTYPE QueryInterface(REFIID riid, void** outObject) override
    {
        if (!outObject) {
            return E_POINTER;
        }
        *outObject = nullptr;
        if (riid == IID_IUnknown) {
            *outObject = static_cast<IUnknown*>(this);
            AddRef();
            return S_OK;
        }
        return E_NOINTERFACE;
    }

    ULONG STDMETHODCALLTYPE AddRef() override
    {
        return static_cast<ULONG>(InterlockedIncrement(&m_refCount));
    }

    ULONG STDMETHODCALLTYPE Release() override
    {
        const LONG refCount = InterlockedDecrement(&m_refCount);
        if (refCount == 0) {
            if (m_device != VK_NULL_HANDLE) {
                if (m_view != VK_NULL_HANDLE) {
                    vkDestroyImageView(m_device, m_view, nullptr);
                    m_view = VK_NULL_HANDLE;
                }
                if (m_image != VK_NULL_HANDLE) {
                    vkDestroyImage(m_device, m_image, nullptr);
                    m_image = VK_NULL_HANDLE;
                }
                if (m_memory != VK_NULL_HANDLE) {
                    vkFreeMemory(m_device, m_memory, nullptr);
                    m_memory = VK_NULL_HANDLE;
                }
            }
            delete this;
            return 0;
        }
        return static_cast<ULONG>(refCount);
    }

    VkDevice m_device;
    uint32_t levels = 1;
    uint32_t m_width;
    uint32_t m_height;
    VkImage m_image;
    VkDeviceMemory m_memory;
    std::shared_ptr<TextureMemoryPage> m_page;
    VkImageView m_view;
    VkImageLayout m_layout;

private:
    ~VulkanTextureHandle() = default;

    LONG m_refCount;
};

VulkanTextureHandle* GetVulkanTextureHandle(CTexture* texture)
{
    return texture ? static_cast<VulkanTextureHandle*>(texture->m_backendTextureObject) : nullptr;
}

const VulkanTextureHandle* GetVulkanTextureHandle(const CTexture* texture)
{
    return texture ? static_cast<const VulkanTextureHandle*>(texture->m_backendTextureObject) : nullptr;
}
#endif

void WritePackedPixel(unsigned char* dst, unsigned int bytesPerPixel, unsigned int value)
{
    switch (bytesPerPixel) {
    case 4:
        *reinterpret_cast<unsigned int*>(dst) = value;
        break;
    case 3:
        dst[0] = static_cast<unsigned char>(value & 0xFFu);
        dst[1] = static_cast<unsigned char>((value >> 8) & 0xFFu);
        dst[2] = static_cast<unsigned char>((value >> 16) & 0xFFu);
        break;
    case 2:
        *reinterpret_cast<unsigned short*>(dst) = static_cast<unsigned short>(value & 0xFFFFu);
        break;
    case 1:
        *dst = static_cast<unsigned char>(value & 0xFFu);
        break;
    default:
        break;
    }
}

#if RO_HAS_NATIVE_D3D11 || RO_HAS_NATIVE_D3D12
D3D11_BLEND ConvertBlendFactor(D3DBLEND blend)
{
    switch (blend) {
    case D3DBLEND_ZERO:
        return D3D11_BLEND_ZERO;
    case D3DBLEND_ONE:
        return D3D11_BLEND_ONE;
    case D3DBLEND_SRCCOLOR:
        return D3D11_BLEND_SRC_COLOR;
    case D3DBLEND_INVSRCCOLOR:
        return D3D11_BLEND_INV_SRC_COLOR;
    case D3DBLEND_SRCALPHA:
        return D3D11_BLEND_SRC_ALPHA;
    case D3DBLEND_INVSRCALPHA:
        return D3D11_BLEND_INV_SRC_ALPHA;
    case D3DBLEND_DESTALPHA:
        // 16-bit backbuffer: destination alpha is implicitly 1.
        return D3D11_BLEND_ONE;
    case D3DBLEND_INVDESTALPHA:
        return D3D11_BLEND_ZERO;
    case D3DBLEND_DESTCOLOR:
        return D3D11_BLEND_DEST_COLOR;
    case D3DBLEND_INVDESTCOLOR:
        return D3D11_BLEND_INV_DEST_COLOR;
    default:
        return D3D11_BLEND_ONE;
    }
}

D3D12_BLEND ConvertBlendFactor12(D3DBLEND blend)
{
    switch (blend) {
    case D3DBLEND_ZERO:
        return D3D12_BLEND_ZERO;
    case D3DBLEND_ONE:
        return D3D12_BLEND_ONE;
    case D3DBLEND_SRCCOLOR:
        return D3D12_BLEND_SRC_COLOR;
    case D3DBLEND_INVSRCCOLOR:
        return D3D12_BLEND_INV_SRC_COLOR;
    case D3DBLEND_SRCALPHA:
        return D3D12_BLEND_SRC_ALPHA;
    case D3DBLEND_INVSRCALPHA:
        return D3D12_BLEND_INV_SRC_ALPHA;
    case D3DBLEND_DESTALPHA:
        // 16-bit backbuffer: destination alpha is implicitly 1.
        return D3D12_BLEND_ONE;
    case D3DBLEND_INVDESTALPHA:
        return D3D12_BLEND_ZERO;
    case D3DBLEND_DESTCOLOR:
        return D3D12_BLEND_DEST_COLOR;
    case D3DBLEND_INVDESTCOLOR:
        return D3D12_BLEND_INV_DEST_COLOR;
    default:
        return D3D12_BLEND_ONE;
    }
}

bool ShouldEnableD3D12DebugLayer()
{
#if defined(_DEBUG) || !defined(NDEBUG)
    return true;
#else
    return false;
#endif
}

void LogD3D12InitFailure(const char* stage, HRESULT hr, int width, int height)
{
    DbgError("[Render] D3D12 init failed at %s hr=0x%08X size=%dx%d.\n",
        stage ? stage : "(unknown)",
        static_cast<unsigned int>(hr),
        width,
        height);
}

void LogD3D12ResizeFailure(HRESULT hr, int width, int height)
{
    DbgError("[Render] D3D12 swap-chain resize failed hr=0x%08X size=%dx%d.\n",
        static_cast<unsigned int>(hr),
        width,
        height);
}

void LogD3D12PresentFailure(ID3D12Device* device, HRESULT hr, bool vertSync)
{
    const HRESULT removedReason = device ? device->GetDeviceRemovedReason() : S_OK;
    DbgError("[Render] D3D12 present failed hr=0x%08X vsync=%d removedReason=0x%08X.\n",
        static_cast<unsigned int>(hr),
        vertSync ? 1 : 0,
        static_cast<unsigned int>(removedReason));
}

D3D11_PRIMITIVE_TOPOLOGY ConvertPrimitiveTopology(D3DPRIMITIVETYPE primitiveType)
{
    switch (primitiveType) {
    case D3DPT_POINTLIST:
        return D3D11_PRIMITIVE_TOPOLOGY_POINTLIST;
    case D3DPT_LINELIST:
        return D3D11_PRIMITIVE_TOPOLOGY_LINELIST;
    case D3DPT_LINESTRIP:
        return D3D11_PRIMITIVE_TOPOLOGY_LINESTRIP;
    case D3DPT_TRIANGLELIST:
        return D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST;
    case D3DPT_TRIANGLESTRIP:
        return D3D11_PRIMITIVE_TOPOLOGY_TRIANGLESTRIP;
    default:
        return D3D11_PRIMITIVE_TOPOLOGY_UNDEFINED;
    }
}

struct D3D12PrimitiveTopologyInfo {
    D3D_PRIMITIVE_TOPOLOGY topology;
    D3D12_PRIMITIVE_TOPOLOGY_TYPE topologyType;
};

D3D12PrimitiveTopologyInfo ConvertPrimitiveTopology12(D3DPRIMITIVETYPE primitiveType)
{
    switch (primitiveType) {
    case D3DPT_POINTLIST:
        return { D3D_PRIMITIVE_TOPOLOGY_POINTLIST, D3D12_PRIMITIVE_TOPOLOGY_TYPE_POINT };
    case D3DPT_LINELIST:
        return { D3D_PRIMITIVE_TOPOLOGY_LINELIST, D3D12_PRIMITIVE_TOPOLOGY_TYPE_LINE };
    case D3DPT_LINESTRIP:
        return { D3D_PRIMITIVE_TOPOLOGY_LINESTRIP, D3D12_PRIMITIVE_TOPOLOGY_TYPE_LINE };
    case D3DPT_TRIANGLELIST:
        return { D3D_PRIMITIVE_TOPOLOGY_TRIANGLELIST, D3D12_PRIMITIVE_TOPOLOGY_TYPE_TRIANGLE };
    case D3DPT_TRIANGLESTRIP:
        return { D3D_PRIMITIVE_TOPOLOGY_TRIANGLESTRIP, D3D12_PRIMITIVE_TOPOLOGY_TYPE_TRIANGLE };
    default:
        return { D3D_PRIMITIVE_TOPOLOGY_UNDEFINED, D3D12_PRIMITIVE_TOPOLOGY_TYPE_UNDEFINED };
    }
}

UINT AlignTo(UINT value, UINT alignment)
{
    if (alignment == 0u) {
        return value;
    }
    return (value + alignment - 1u) & ~(alignment - 1u);
}

constexpr AntiAliasingMode kCompiledPostProcessAntiAliasingMode = AntiAliasingMode::FXAA;

bool CompileShaderBlob(const char* source, const char* entryPoint, const char* target, ID3DBlob** outBlob);

const char* GetPostProcessPixelShaderEntryPoint(AntiAliasingMode mode)
{
    switch (mode) {
    case AntiAliasingMode::FXAA:
        return "PSMainFXAA";
    case AntiAliasingMode::SMAA:
        return "PSMainSMAAEdge";

    default:
        return nullptr;
    }
}

bool CompilePostProcessShaderBlob(const char* source, AntiAliasingMode mode, const char* target, ID3DBlob** outBlob)
{
    const char* entryPoint = GetPostProcessPixelShaderEntryPoint(mode);
    return entryPoint && CompileShaderBlob(source, entryPoint, target, outBlob);
}
#endif

struct VulkanPostShaderProgram {
    const uint8_t* vertexBytes;
    size_t vertexByteCount;
    const uint8_t* fragmentBytes;
    size_t fragmentByteCount;
    const char* vertexEntryPoint;
    const char* fragmentEntryPoint;
};

bool GetVulkanPostShaderProgram(AntiAliasingMode mode, VulkanPostShaderProgram* outProgram)
{
    if (!outProgram) {
        return false;
    }

    switch (mode) {
    case AntiAliasingMode::FXAA:
        outProgram->vertexBytes = kVulkanPostFxaaVsSpirv;
        outProgram->vertexByteCount = kVulkanPostFxaaVsSpirvSize;
        outProgram->fragmentBytes = kVulkanPostFxaaPsSpirv;
        outProgram->fragmentByteCount = kVulkanPostFxaaPsSpirvSize;
        outProgram->vertexEntryPoint = "VSMainPost";
        outProgram->fragmentEntryPoint = "PSMainFXAA";
        return true;
    case AntiAliasingMode::SMAA:
        outProgram->vertexBytes = kVulkanPostSmaaVsSpirv;
        outProgram->vertexByteCount = kVulkanPostSmaaVsSpirvSize;
        outProgram->fragmentBytes = kVulkanPostSmaaEdgePsSpirv;
        outProgram->fragmentByteCount = kVulkanPostSmaaEdgePsSpirvSize;
        outProgram->vertexEntryPoint = "VSMainPost";
        outProgram->fragmentEntryPoint = "PSMainSMAAEdge";
        return true;

    default:
        outProgram->vertexBytes = nullptr;
        outProgram->vertexByteCount = 0;
        outProgram->fragmentBytes = nullptr;
        outProgram->fragmentByteCount = 0;
        outProgram->vertexEntryPoint = nullptr;
        outProgram->fragmentEntryPoint = nullptr;
        return false;
    }
}

const char* GetModernRenderShaderSource()
{
    return R"(
cbuffer DrawConstants : register(b0)
{
    float g_screenWidth;
    float g_screenHeight;
    float g_alphaRef;
    float g_fogStart;
    float g_fogEnd;
    float g_fogColorR;
    float g_fogColorG;
    float g_fogColorB;
    uint g_flags;
    float g_padding0;
    float g_padding1;
    float g_padding2;
};

Texture2D g_texture0 : register(t0);
Texture2D g_texture1 : register(t1);
SamplerState g_sampler0 : register(s0);

struct VSInputTL {
    float4 pos : POSITION0;
    float4 color : COLOR0;
    float2 uv0 : TEXCOORD0;
};

struct VSInputLM {
    float4 pos : POSITION0;
    float4 color : COLOR0;
    float2 uv0 : TEXCOORD0;
    float2 uv1 : TEXCOORD1;
};

struct VSOutput {
    float4 pos : SV_Position;
    noperspective float4 color : COLOR0;
    noperspective float2 uv0 : TEXCOORD0;
    noperspective float2 uv1 : TEXCOORD1;
    noperspective float fogDepth : TEXCOORD2;
};

VSOutput VSMainTL(VSInputTL input)
{
    VSOutput output;
    float rhw = max(input.pos.w, 1e-6f);
    float clipW = 1.0f / rhw;
    float ndcX = (input.pos.x / max(g_screenWidth, 1.0f)) * 2.0f - 1.0f;
    float ndcY = 1.0f - (input.pos.y / max(g_screenHeight, 1.0f)) * 2.0f;
    output.pos = float4(ndcX * clipW, ndcY * clipW, input.pos.z * clipW, clipW);
    output.color = input.color;
    output.uv0 = input.uv0;
    output.uv1 = float2(0.0f, 0.0f);
    output.fogDepth = clipW;
    return output;
}

VSOutput VSMainLM(VSInputLM input)
{
    VSOutput output;
    float rhw = max(input.pos.w, 1e-6f);
    float clipW = 1.0f / rhw;
    float ndcX = (input.pos.x / max(g_screenWidth, 1.0f)) * 2.0f - 1.0f;
    float ndcY = 1.0f - (input.pos.y / max(g_screenHeight, 1.0f)) * 2.0f;
    output.pos = float4(ndcX * clipW, ndcY * clipW, input.pos.z * clipW, clipW);
    output.color = input.color;
    output.uv0 = input.uv0;
    output.uv1 = input.uv1;
    output.fogDepth = clipW;
    return output;
}

float4 PSMain(VSOutput input) : SV_Target
{
    float4 color = input.color;
    float tex0Alpha = 1.0f;

    if ((g_flags & 1u) != 0u) {
        float4 tex0 = g_texture0.Sample(g_sampler0, input.uv0);
        color.rgb *= tex0.rgb;
        tex0Alpha = tex0.a;
        if ((g_flags & 16u) != 0u) {
            color.a = tex0Alpha;
        } else if ((g_flags & 32u) != 0u) {
            color.a *= tex0Alpha;
        }
    }

    if ((g_flags & 64u) != 0u) {
        float lightmapAlpha = g_texture1.Sample(g_sampler0, input.uv1).a;
        color.rgb *= lightmapAlpha.xxx;
    }
    if ((g_flags & 256u) != 0u) {
        float4 lightmap = g_texture1.Sample(g_sampler0, input.uv1);
        color.rgb = saturate(color.rgb * lightmap.a + lightmap.rgb);
    }

    if ((g_flags & 128u) != 0u) {
        float fogRange = max(g_fogEnd - g_fogStart, 1e-6f);
        float fogVisibility = 1.0f - saturate((input.fogDepth - g_fogStart) / fogRange);
        color.rgb = lerp(float3(g_fogColorR, g_fogColorG, g_fogColorB), color.rgb, fogVisibility);
    }

    if ((g_flags & 8u) != 0u && (g_flags & 1u) != 0u && tex0Alpha <= 0.0f) {
        discard;
    }

    if ((g_flags & 4u) != 0u && color.a <= g_alphaRef) {
        discard;
    }

    return color;
}

struct VSOutputPost {
    float4 pos : SV_Position;
    float2 uv : TEXCOORD0;
};

VSOutputPost VSMainPost(uint vertexId : SV_VertexID)
{
    VSOutputPost output;
    float2 clipPos;
    clipPos.x = (vertexId == 2u) ? 3.0f : -1.0f;
    clipPos.y = (vertexId == 1u) ? 3.0f : -1.0f;
    output.pos = float4(clipPos, 0.0f, 1.0f);
    output.uv = float2((clipPos.x + 1.0f) * 0.5f, 1.0f - ((clipPos.y + 1.0f) * 0.5f));
    return output;
}

float ComputeFxaaLuma(float3 rgb)
{
    return dot(rgb, float3(0.299f, 0.587f, 0.114f));
}

float ComputeSmaaColorDelta(float3 a, float3 b)
{
    const float3 delta = abs(a - b);
    return max(delta.r, max(delta.g, delta.b));
}

float4 PSMainFXAA(VSOutputPost input) : SV_Target
{
    const float2 texel = float2(
        1.0f / max(g_screenWidth, 1.0f),
        1.0f / max(g_screenHeight, 1.0f));

    // Distant silhouettes are low contrast, so the edge test is looser than a
    // close-up preset. The subpixel blend then pulls a fractional edge toward
    // its neighbors, which is what stops it crawling while the camera moves.
    const float edgeThreshold = 1.0f / 16.0f;
    const float edgeThresholdMin = 1.0f / 48.0f;
    const float subpixTrim = 0.70f;

    const float4 centerSample = g_texture0.Sample(g_sampler0, input.uv);
    const float3 rgbM = centerSample.rgb;
    const float lumaM = ComputeFxaaLuma(rgbM);

    const float lumaNW = ComputeFxaaLuma(g_texture0.Sample(g_sampler0, input.uv + float2(-1.0f, -1.0f) * texel).rgb);
    const float lumaNE = ComputeFxaaLuma(g_texture0.Sample(g_sampler0, input.uv + float2(1.0f, -1.0f) * texel).rgb);
    const float lumaSW = ComputeFxaaLuma(g_texture0.Sample(g_sampler0, input.uv + float2(-1.0f, 1.0f) * texel).rgb);
    const float lumaSE = ComputeFxaaLuma(g_texture0.Sample(g_sampler0, input.uv + float2(1.0f, 1.0f) * texel).rgb);

    const float lumaMin = min(lumaM, min(min(lumaNW, lumaNE), min(lumaSW, lumaSE)));
    const float lumaMax = max(lumaM, max(max(lumaNW, lumaNE), max(lumaSW, lumaSE)));
    const float lumaRange = lumaMax - lumaMin;
    if (lumaRange < max(edgeThresholdMin, lumaMax * edgeThreshold)) {
        return centerSample;
    }

    float2 dir;
    dir.x = -((lumaNW + lumaNE) - (lumaSW + lumaSE));
    dir.y = (lumaNW + lumaSW) - (lumaNE + lumaSE);

    const float dirReduce = max(
        (lumaNW + lumaNE + lumaSW + lumaSE) * (0.25f / 8.0f),
        1.0f / 128.0f);
    const float rcpDirMin = 1.0f / (min(abs(dir.x), abs(dir.y)) + dirReduce);
    dir = clamp(dir * rcpDirMin, float2(-8.0f, -8.0f), float2(8.0f, 8.0f)) * texel;

    const float3 rgbA = 0.5f * (
        g_texture0.Sample(g_sampler0, input.uv + dir * (1.0f / 3.0f - 0.5f)).rgb +
        g_texture0.Sample(g_sampler0, input.uv + dir * (2.0f / 3.0f - 0.5f)).rgb);
    const float3 rgbB = rgbA * 0.5f + 0.25f * (
        g_texture0.Sample(g_sampler0, input.uv + dir * -0.5f).rgb +
        g_texture0.Sample(g_sampler0, input.uv + dir * 0.5f).rgb);
    const float lumaB = ComputeFxaaLuma(rgbB);
    const float3 rgbEdge = (lumaB < lumaMin || lumaB > lumaMax) ? rgbA : rgbB;

    const float3 rgbBlur = (rgbM
        + g_texture0.Sample(g_sampler0, input.uv + float2(0.0f, -1.0f) * texel).rgb
        + g_texture0.Sample(g_sampler0, input.uv + float2(0.0f, 1.0f) * texel).rgb
        + g_texture0.Sample(g_sampler0, input.uv + float2(-1.0f, 0.0f) * texel).rgb
        + g_texture0.Sample(g_sampler0, input.uv + float2(1.0f, 0.0f) * texel).rgb) * 0.2f;
    const float subpix = saturate(abs(ComputeFxaaLuma(rgbBlur) - lumaM) / lumaRange);
    const float subpixBlend = subpix * subpix * subpixTrim;

    return float4(lerp(rgbEdge, rgbBlur, subpixBlend), centerSample.a);
}

float4 PSMainSMAAEdge(VSOutputPost input) : SV_Target
{
    const float2 invResolution = float2(
        1.0f / max(g_screenWidth, 1.0f),
        1.0f / max(g_screenHeight, 1.0f));

    const float4 centerSample = g_texture0.Sample(g_sampler0, input.uv);
    const float3 leftSample = g_texture0.Sample(g_sampler0, input.uv + float2(-1.0f, 0.0f) * invResolution).rgb;
    const float3 topSample = g_texture0.Sample(g_sampler0, input.uv + float2(0.0f, -1.0f) * invResolution).rgb;
    const float3 rightSample = g_texture0.Sample(g_sampler0, input.uv + float2(1.0f, 0.0f) * invResolution).rgb;
    const float3 bottomSample = g_texture0.Sample(g_sampler0, input.uv + float2(0.0f, 1.0f) * invResolution).rgb;

    const float lumaCenter = ComputeFxaaLuma(centerSample.rgb);
    const float topDelta = max(abs(lumaCenter - ComputeFxaaLuma(topSample)), ComputeSmaaColorDelta(centerSample.rgb, topSample));
    const float bottomDelta = max(abs(lumaCenter - ComputeFxaaLuma(bottomSample)), ComputeSmaaColorDelta(centerSample.rgb, bottomSample));
    const float leftDelta = max(abs(lumaCenter - ComputeFxaaLuma(leftSample)), ComputeSmaaColorDelta(centerSample.rgb, leftSample));
    const float rightDelta = max(abs(lumaCenter - ComputeFxaaLuma(rightSample)), ComputeSmaaColorDelta(centerSample.rgb, rightSample));

    // Soft ramp so a distant edge fades in instead of popping on and off.
    const float edgeFloor = 0.012f;
    const float edgeCeil = 0.045f;
    const float horizontalEdge = smoothstep(edgeFloor, edgeCeil, max(topDelta, bottomDelta));
    const float verticalEdge = smoothstep(edgeFloor, edgeCeil, max(leftDelta, rightDelta));
    const float towardTop = step(bottomDelta, topDelta);
    const float towardLeft = step(rightDelta, leftDelta);

    return float4(horizontalEdge, verticalEdge, towardTop, towardLeft);
}

float4 PSMainSMAABlendWeight(VSOutputPost input) : SV_Target
{
    const float2 invResolution = float2(
        1.0f / max(g_screenWidth, 1.0f),
        1.0f / max(g_screenHeight, 1.0f));

    const float4 edgeCenter = g_texture0.Sample(g_sampler0, input.uv);
    const float horizontalEdge = edgeCenter.r;
    const float verticalEdge = edgeCenter.g;
    const float edgeStrength = max(horizontalEdge, verticalEdge);
    if (edgeStrength < 0.02f) {
        return float4(0.5f, 0.5f, 0.0f, 0.0f);
    }

    // One blend direction for the whole edge. Mixing both axes is what turned
    // a straight line into a row of triangles.
    float2 offset = float2(0.0f, 0.0f);
    float continued = 0.0f;
    const bool diagonal = horizontalEdge > 0.08f && verticalEdge > 0.08f
        && horizontalEdge < verticalEdge * 1.45f
        && verticalEdge < horizontalEdge * 1.45f;
    if (diagonal) {
        offset = float2(edgeCenter.a > 0.5f ? -0.5f : 0.5f, edgeCenter.b > 0.5f ? -0.5f : 0.5f);
        const float4 edgeBack = g_texture0.Sample(g_sampler0, input.uv - offset * invResolution);
        const float4 edgeForward = g_texture0.Sample(g_sampler0, input.uv + offset * invResolution);
        continued = max(max(edgeBack.r, edgeBack.g), max(edgeForward.r, edgeForward.g));
    } else if (horizontalEdge >= verticalEdge) {
        offset = float2(0.0f, edgeCenter.b > 0.5f ? -0.5f : 0.5f);
        const float left = g_texture0.Sample(g_sampler0, input.uv + float2(-1.0f, 0.0f) * invResolution).r;
        const float right = g_texture0.Sample(g_sampler0, input.uv + float2(1.0f, 0.0f) * invResolution).r;
        continued = max(left, right);
    } else {
        offset = float2(edgeCenter.a > 0.5f ? -0.5f : 0.5f, 0.0f);
        const float above = g_texture0.Sample(g_sampler0, input.uv + float2(0.0f, -1.0f) * invResolution).g;
        const float below = g_texture0.Sample(g_sampler0, input.uv + float2(0.0f, 1.0f) * invResolution).g;
        continued = max(above, below);
    }

    const float amount = edgeStrength * lerp(0.55f, 0.90f, saturate(continued));
    // The weight target is 8-bit unsigned, so pack the signed half-texel offset into 0..1.
    const float2 encodedOffset = offset * 0.5f + 0.5f;
    return float4(encodedOffset, 0.0f, amount);
}

float4 PSMainSMAANeighborhood(VSOutputPost input) : SV_Target
{
    const float2 invResolution = float2(
        1.0f / max(g_screenWidth, 1.0f),
        1.0f / max(g_screenHeight, 1.0f));

    const float4 centerSample = g_texture0.Sample(g_sampler0, input.uv);
    const float4 weights = g_texture1.Sample(g_sampler0, input.uv);
    if (weights.a < 0.02f) {
        return centerSample;
    }

    const float2 offset = weights.xy * 2.0f - 1.0f;
    const float3 otherSample = g_texture0.Sample(g_sampler0, input.uv + offset * invResolution).rgb;
    return float4(lerp(centerSample.rgb, otherSample, saturate(weights.a)), centerSample.a);
}

float4 PSMainCopy(VSOutputPost input) : SV_Target
{
    return g_texture0.Sample(g_sampler0, input.uv);
}
)";
}

#if RO_HAS_NATIVE_D3D11 || RO_HAS_NATIVE_D3D12
bool CompileShaderBlob(const char* source, const char* entryPoint, const char* target, ID3DBlob** outBlob)
{
    if (!source || !entryPoint || !target || !outBlob) {
        return false;
    }

    *outBlob = nullptr;
    ID3DBlob* shaderBlob = nullptr;
    ID3DBlob* errorBlob = nullptr;
    HRESULT hr = D3DCompile(source,
        std::strlen(source),
        nullptr,
        nullptr,
        nullptr,
        entryPoint,
        target,
        0,
        0,
        &shaderBlob,
        &errorBlob);
    if (FAILED(hr) || !shaderBlob) {
        if (errorBlob && errorBlob->GetBufferPointer()) {
            DbgError("[Render] D3D11 shader compile failed (%s/%s): %s\n",
                entryPoint,
                target,
                static_cast<const char*>(errorBlob->GetBufferPointer()));
        } else {
            DbgError("[Render] D3D11 shader compile failed (%s/%s) hr=0x%08X.\n",
                entryPoint,
                target,
                static_cast<unsigned int>(hr));
        }
        SafeRelease(shaderBlob);
        SafeRelease(errorBlob);
        return false;
    }

    SafeRelease(errorBlob);
    *outBlob = shaderBlob;
    return true;
}
#endif

#if RO_PLATFORM_WINDOWS
class LegacyRenderDevice final : public IRenderDevice {
public:
    LegacyRenderDevice()
        : m_hwnd(nullptr), m_renderWidth(0), m_renderHeight(0)
    {
        m_bootstrap.backend = RenderBackendType::LegacyDirect3D7;
        m_bootstrap.initHr = -1;
    }

    RenderBackendType GetBackendType() const override
    {
        return RenderBackendType::LegacyDirect3D7;
    }

    bool GetQtUiRenderTargetInfo(QtUiRenderTargetInfo* outInfo) const override
    {
        if (outInfo) {
            *outInfo = MakeUnavailableQtUiRenderTargetInfo(RenderBackendType::LegacyDirect3D7, m_renderWidth, m_renderHeight);
        }
        return false;
    }

    bool GetQtUiTextureTargetInfo(const CTexture* texture, QtUiRenderTargetInfo* outInfo) const override
    {
        (void)texture;
        if (outInfo) {
            *outInfo = MakeUnavailableQtUiRenderTargetInfo(RenderBackendType::LegacyDirect3D7, m_renderWidth, m_renderHeight);
        }
        return false;
    }

    bool Initialize(HWND hwnd, RenderBackendBootstrapResult* outResult) override
    {
        Shutdown();
        m_hwnd = hwnd;
        const WindowMode windowMode = GetEffectiveWindowModeForBackend(
            RenderBackendType::LegacyDirect3D7,
            GetCachedGraphicsSettings().windowMode);
        const unsigned int initFlags = windowMode == WindowMode::Fullscreen ? 1u : 0u;
        GUID deviceCandidates[] = {
            IID_IDirect3DTnLHalDevice,
            IID_IDirect3DHALDevice,
            IID_IDirect3DRGBDevice
        };

        m_bootstrap.backend = RenderBackendType::LegacyDirect3D7;
        m_bootstrap.initHr = -1;
        for (GUID& deviceGuid : deviceCandidates) {
            m_bootstrap.initHr = g_3dDevice.Init(hwnd, nullptr, &deviceGuid, nullptr, initFlags);
            if (m_bootstrap.initHr >= 0) {
                break;
            }
        }

        RefreshRenderSize();
        if (outResult) {
            *outResult = m_bootstrap;
        }
        if (m_bootstrap.initHr >= 0) {
            DbgLog("[Render] Initialized backend '%s'.\n", GetRenderBackendName(m_bootstrap.backend));
        }
        return m_bootstrap.initHr >= 0;
    }

    void Shutdown() override
    {
        g_3dDevice.DestroyObjects();
        m_renderWidth = 0;
        m_renderHeight = 0;
    }

    void RefreshRenderSize() override
    {
        if (!m_hwnd) {
            m_renderWidth = 0;
            m_renderHeight = 0;
            return;
        }

        RECT clientRect{};
        GetClientRect(m_hwnd, &clientRect);
        m_renderWidth = (std::max)(1, static_cast<int>(clientRect.right - clientRect.left));
        m_renderHeight = (std::max)(1, static_cast<int>(clientRect.bottom - clientRect.top));
    }

    int GetRenderWidth() const override
    {
        return m_renderWidth;
    }

    int GetRenderHeight() const override
    {
        return m_renderHeight;
    }

    HWND GetWindowHandle() const override
    {
        return m_hwnd;
    }

    IDirect3DDevice7* GetLegacyDevice() const override
    {
        return g_3dDevice.m_pd3dDevice;
    }

    int ClearColor(unsigned int color) override
    {
        return g_3dDevice.Clear(color);
    }

    int ClearDepth() override
    {
        return g_3dDevice.ClearZBuffer();
    }

    int Present(bool vertSync) override
    {
        return g_3dDevice.ShowFrame(vertSync);
    }

    bool UpdateBackBufferFromMemory(const void* bgraPixels, int width, int height, int pitch) override
    {
        if (!bgraPixels || width <= 0 || height <= 0 || pitch <= 0) {
            return false;
        }

        IDirectDrawSurface7* backBuffer = g_3dDevice.m_pddsBackBuffer;
        if (!backBuffer) {
            return false;
        }

        HDC dc = nullptr;
        if (FAILED(backBuffer->GetDC(&dc)) || !dc) {
            return false;
        }

        std::vector<unsigned int> packedPixels;
        const void* sourcePixels = bgraPixels;
        const int packedPitch = width * static_cast<int>(sizeof(unsigned int));
        if (pitch != packedPitch) {
            packedPixels.resize(static_cast<size_t>(width) * static_cast<size_t>(height));
            for (int row = 0; row < height; ++row) {
                const unsigned char* srcRow = static_cast<const unsigned char*>(bgraPixels) + static_cast<size_t>(row) * static_cast<size_t>(pitch);
                std::memcpy(packedPixels.data() + static_cast<size_t>(row) * static_cast<size_t>(width), srcRow, static_cast<size_t>(packedPitch));
            }
            sourcePixels = packedPixels.data();
        }

        BITMAPINFO bmi{};
        bmi.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
        bmi.bmiHeader.biWidth = width;
        bmi.bmiHeader.biHeight = -height;
        bmi.bmiHeader.biPlanes = 1;
        bmi.bmiHeader.biBitCount = 32;
        bmi.bmiHeader.biCompression = BI_RGB;

        const int blitResult = StretchDIBits(
            dc,
            0,
            0,
            width,
            height,
            0,
            0,
            width,
            height,
            sourcePixels,
            &bmi,
            DIB_RGB_COLORS,
            SRCCOPY);
        backBuffer->ReleaseDC(dc);
        if (blitResult == GDI_ERROR) {
            return false;
        }
        return true;
    }

    bool BeginScene() override
    {
        IDirect3DDevice7* device = g_3dDevice.m_pd3dDevice;
        return device && SUCCEEDED(device->BeginScene());
    }

    bool PrepareOverlayPass() override { return true; }

    void EndScene() override
    {
        IDirect3DDevice7* device = g_3dDevice.m_pd3dDevice;
        if (device) {
            device->EndScene();
        }
    }

    void SetTransform(D3DTRANSFORMSTATETYPE state, const D3DMATRIX* matrix) override
    {
        IDirect3DDevice7* device = g_3dDevice.m_pd3dDevice;
        if (device && matrix) {
            device->SetTransform(state, const_cast<D3DMATRIX*>(matrix));
        }
    }

    void SetRenderState(D3DRENDERSTATETYPE state, DWORD value) override
    {
        IDirect3DDevice7* device = g_3dDevice.m_pd3dDevice;
        if (device) {
            device->SetRenderState(state, value);
        }
    }

    void SetTextureStageState(DWORD stage, D3DTEXTURESTAGESTATETYPE type, DWORD value) override
    {
        IDirect3DDevice7* device = g_3dDevice.m_pd3dDevice;
        if (device) {
            device->SetTextureStageState(stage, type, value);
        }
    }

    void BindTexture(DWORD stage, CTexture* texture) override
    {
        IDirect3DDevice7* device = g_3dDevice.m_pd3dDevice;
        if (!device) {
            return;
        }

        IDirectDrawSurface7* surface = texture ? texture->m_pddsSurface : nullptr;
        device->SetTexture(stage, surface);
    }

    void DrawPrimitive(D3DPRIMITIVETYPE primitiveType, DWORD vertexFormat,
        const void* vertices, DWORD vertexCount, DWORD flags) override
    {
        IDirect3DDevice7* device = g_3dDevice.m_pd3dDevice;
        if (device && vertices && vertexCount > 0) {
            device->DrawPrimitive(primitiveType, vertexFormat, const_cast<void*>(vertices), vertexCount, flags);
        }
    }

    void DrawIndexedPrimitive(D3DPRIMITIVETYPE primitiveType, DWORD vertexFormat,
        const void* vertices, DWORD vertexCount, const unsigned short* indices,
        DWORD indexCount, DWORD flags) override
    {
        IDirect3DDevice7* device = g_3dDevice.m_pd3dDevice;
        if (device && vertices && vertexCount > 0 && indices && indexCount > 0) {
            device->DrawIndexedPrimitive(primitiveType, vertexFormat, const_cast<void*>(vertices), vertexCount,
                const_cast<unsigned short*>(indices), indexCount, flags);
        }
    }

    void AdjustTextureSize(unsigned int* width, unsigned int* height) override
    {
        if (!width || !height) {
            return;
        }
        g_3dDevice.AdjustTextureSize(width, height);
    }

    void ReleaseTextureResource(CTexture* texture) override
    {
        ReleaseTextureMembers(texture);
    }

    bool CreateTextureResource(CTexture* texture, unsigned int requestedWidth, unsigned int requestedHeight,
        int pixelFormat, unsigned int* outSurfaceWidth, unsigned int* outSurfaceHeight) override
    {
        (void)pixelFormat;
        if (!texture || !g_3dDevice.m_pDD) {
            return false;
        }

        ReleaseTextureMembers(texture);

        unsigned int surfaceWidth = requestedWidth;
        unsigned int surfaceHeight = requestedHeight;
        AdjustTextureSize(&surfaceWidth, &surfaceHeight);

        DDSURFACEDESC2 ddsd{};
        auto initDesc = [&](DWORD caps) {
            std::memset(&ddsd, 0, sizeof(ddsd));
            D3DUtil_InitSurfaceDesc(&ddsd, DDSD_CAPS | DDSD_WIDTH | DDSD_HEIGHT | DDSD_PIXELFORMAT, caps);
            ddsd.dwWidth = surfaceWidth;
            ddsd.dwHeight = surfaceHeight;
            ddsd.ddpfPixelFormat.dwFlags = DDPF_RGB | DDPF_ALPHAPIXELS;
            ddsd.ddpfPixelFormat.dwRGBBitCount = 32;
            ddsd.ddpfPixelFormat.dwRBitMask = 0x00FF0000;
            ddsd.ddpfPixelFormat.dwGBitMask = 0x0000FF00;
            ddsd.ddpfPixelFormat.dwBBitMask = 0x000000FF;
            ddsd.ddpfPixelFormat.dwRGBAlphaBitMask = 0xFF000000;
        };

        IDirectDrawSurface7* surface = nullptr;
        const DWORD preferredCaps = DDSCAPS_TEXTURE | (g_3dDevice.m_dwDeviceMemType ? g_3dDevice.m_dwDeviceMemType : DDSCAPS_SYSTEMMEMORY);
        initDesc(preferredCaps);
        HRESULT createHr = g_3dDevice.m_pDD->CreateSurface(&ddsd, &surface, nullptr);
        if (createHr != DD_OK && (preferredCaps & DDSCAPS_VIDEOMEMORY)) {
            initDesc(DDSCAPS_TEXTURE | DDSCAPS_SYSTEMMEMORY);
            createHr = g_3dDevice.m_pDD->CreateSurface(&ddsd, &surface, nullptr);
        }

        if (createHr != DD_OK || !surface) {
            return false;
        }

        DDCOLORKEY colorKey{};
        colorKey.dwColorSpaceLowValue = GetSurfaceColorKey(ddsd.ddpfPixelFormat);
        colorKey.dwColorSpaceHighValue = colorKey.dwColorSpaceLowValue;
        surface->SetColorKey(DDCKEY_SRCBLT, &colorKey);

        if (outSurfaceWidth) {
            *outSurfaceWidth = surfaceWidth;
        }
        if (outSurfaceHeight) {
            *outSurfaceHeight = surfaceHeight;
        }
        texture->m_pddsSurface = surface;
        return true;
    }

    bool UpdateTextureResource(CTexture* texture, int x, int y, int w, int h,
        const unsigned int* data, bool skipColorKey, int pitch) override
    {
        IDirectDrawSurface7* surface = texture ? texture->m_pddsSurface : nullptr;
        if (!surface || !data || w <= 0 || h <= 0) {
            return false;
        }

        DDSURFACEDESC2 ddsd{};
        ddsd.dwSize = sizeof(ddsd);
        if (surface->Lock(nullptr, &ddsd, DDLOCK_WAIT, nullptr) != DD_OK) {
            return false;
        }

        unsigned char* dstBase = static_cast<unsigned char*>(ddsd.lpSurface);
        const unsigned int bytesPerPixel = (ddsd.ddpfPixelFormat.dwRGBBitCount + 7u) / 8u;
        const int srcPitch = pitch > 0 ? pitch : w * static_cast<int>(sizeof(unsigned int));
        const unsigned int colorKey = GetSurfaceColorKey(ddsd.ddpfPixelFormat);
        for (int row = 0; row < h; ++row) {
            unsigned char* dstRow = dstBase + (y + row) * static_cast<int>(ddsd.lPitch) + x * static_cast<int>(bytesPerPixel);
            const unsigned int* srcRow = reinterpret_cast<const unsigned int*>(reinterpret_cast<const unsigned char*>(data) + static_cast<size_t>(row) * static_cast<size_t>(srcPitch));
            for (int col = 0; col < w; ++col) {
                const unsigned int srcPixel = srcRow[col];
                unsigned int packedPixel = ConvertArgbToSurfacePixel(srcPixel, ddsd.ddpfPixelFormat);
                if (!skipColorKey && (srcPixel & 0x00FFFFFFu) == 0x00FF00FFu) {
                    packedPixel = colorKey;
                }
                WritePackedPixel(dstRow + static_cast<size_t>(col) * bytesPerPixel, bytesPerPixel, packedPixel);
            }
        }

        surface->Unlock(nullptr);
        return true;
    }

private:
    HWND m_hwnd;
    int m_renderWidth;
    int m_renderHeight;
    RenderBackendBootstrapResult m_bootstrap;
};
#else
class LegacyRenderDevice final : public UnsupportedModernRenderDevice {
public:
    LegacyRenderDevice()
        : UnsupportedModernRenderDevice(RenderBackendType::LegacyDirect3D7)
    {
    }
};
#endif

#if RO_HAS_NATIVE_D3D11
class D3D11RenderDevice final : public IRenderDevice {
public:
    D3D11RenderDevice()
        : m_hwnd(nullptr), m_renderWidth(0), m_renderHeight(0),
          m_swapChain(nullptr), m_device(nullptr), m_context(nullptr),
                                                                                m_renderTargetView(nullptr), m_swapChainRenderTargetView(nullptr), m_sceneTexture(nullptr), m_sceneRenderTargetView(nullptr), m_sceneShaderResourceView(nullptr), m_smaaEdgeTexture(nullptr), m_smaaEdgeRenderTargetView(nullptr), m_smaaEdgeShaderResourceView(nullptr), m_smaaBlendWeightTexture(nullptr), m_smaaBlendWeightRenderTargetView(nullptr), m_smaaBlendWeightShaderResourceView(nullptr), m_depthStencilTexture(nullptr), m_depthStencilView(nullptr),
                                                                                m_vertexShaderTl(nullptr), m_vertexShaderLm(nullptr), m_pixelShader(nullptr), m_postVertexShader(nullptr), m_fxaaPixelShader(nullptr), m_smaaEdgePixelShader(nullptr), m_smaaBlendWeightPixelShader(nullptr), m_smaaNeighborhoodPixelShader(nullptr),
          m_inputLayoutTl(nullptr), m_inputLayoutLm(nullptr), m_constantBuffer(nullptr),
          m_vertexBuffer(nullptr), m_vertexBufferSize(0), m_indexBuffer(nullptr), m_indexBufferSize(0),
                                        m_samplerState(nullptr), m_postSamplerState(nullptr), m_postBlendState(nullptr), m_postDepthStencilState(nullptr), m_postRasterizerState(nullptr),
                    m_scenePresentDirty(false)
    {
                ResetModernFixedFunctionState(&m_pipelineState);
        m_boundTextures[0] = nullptr;
        m_boundTextures[1] = nullptr;
    }

    RenderBackendType GetBackendType() const override
    {
        return RenderBackendType::Direct3D11;
    }

    bool GetQtUiRenderTargetInfo(QtUiRenderTargetInfo* outInfo) const override
    {
        if (outInfo) {
            *outInfo = MakeUnavailableQtUiRenderTargetInfo(RenderBackendType::Direct3D11, m_renderWidth, m_renderHeight);
            outInfo->graphicsDevice = m_device;
            outInfo->graphicsQueueOrContext = m_context;
            outInfo->colorTarget = m_sceneTexture;
            outInfo->colorTargetView = m_sceneRenderTargetView;
            outInfo->minimumFeatureLevel = static_cast<uint32_t>(m_device ? m_device->GetFeatureLevel() : 0u);
            if (m_sceneTexture) {
                D3D11_TEXTURE2D_DESC desc{};
                m_sceneTexture->GetDesc(&desc);
                outInfo->width = desc.Width;
                outInfo->height = desc.Height;
                outInfo->colorFormat = static_cast<uint32_t>(desc.Format);
                outInfo->targetSampleCount = desc.SampleDesc.Count > 0 ? desc.SampleDesc.Count : 1u;
                outInfo->available = m_device != nullptr
                    && m_context != nullptr
                    && m_sceneTexture != nullptr
                    && m_sceneRenderTargetView != nullptr;
            }
        }
        return outInfo && outInfo->available;
    }

    bool GetQtUiTextureTargetInfo(const CTexture* texture, QtUiRenderTargetInfo* outInfo) const override
    {
        if (outInfo) {
            *outInfo = MakeUnavailableQtUiRenderTargetInfo(RenderBackendType::Direct3D11, m_renderWidth, m_renderHeight);
            outInfo->graphicsDevice = m_device;
            outInfo->graphicsQueueOrContext = m_context;
            outInfo->minimumFeatureLevel = static_cast<uint32_t>(m_device ? m_device->GetFeatureLevel() : 0u);
            ID3D11Texture2D* textureObject = texture ? static_cast<ID3D11Texture2D*>(texture->m_backendTextureObject) : nullptr;
            if (textureObject) {
                D3D11_TEXTURE2D_DESC desc{};
                textureObject->GetDesc(&desc);
                outInfo->colorTarget = textureObject;
                outInfo->colorTargetView = texture ? texture->m_backendTextureUpload : nullptr;
                outInfo->width = desc.Width;
                outInfo->height = desc.Height;
                outInfo->colorFormat = static_cast<uint32_t>(desc.Format);
                outInfo->targetSampleCount = desc.SampleDesc.Count > 0 ? desc.SampleDesc.Count : 1u;
                outInfo->available = m_device != nullptr
                    && m_context != nullptr
                    && textureObject != nullptr;
            }
        }
        return outInfo && outInfo->available;
    }

    bool Initialize(HWND hwnd, RenderBackendBootstrapResult* outResult) override
    {
        Shutdown();
        m_hwnd = hwnd;

        DXGI_SWAP_CHAIN_DESC swapChainDesc{};
        swapChainDesc.BufferCount = 1;
        swapChainDesc.BufferDesc.Format = DXGI_FORMAT_B8G8R8A8_UNORM;
        swapChainDesc.BufferUsage = DXGI_USAGE_RENDER_TARGET_OUTPUT;
        swapChainDesc.OutputWindow = hwnd;
        swapChainDesc.SampleDesc.Count = 1;
        swapChainDesc.Windowed = TRUE;
        swapChainDesc.SwapEffect = DXGI_SWAP_EFFECT_DISCARD;

        D3D_FEATURE_LEVEL featureLevel = D3D_FEATURE_LEVEL_11_0;
        const D3D_FEATURE_LEVEL featureLevels[] = {
            D3D_FEATURE_LEVEL_11_0,
            D3D_FEATURE_LEVEL_10_1,
            D3D_FEATURE_LEVEL_10_0,
        };

        const UINT createFlags = D3D11_CREATE_DEVICE_BGRA_SUPPORT;
        HRESULT hr = D3D11CreateDeviceAndSwapChain(
            nullptr,
            D3D_DRIVER_TYPE_HARDWARE,
            nullptr,
            createFlags,
            featureLevels,
            static_cast<UINT>(std::size(featureLevels)),
            D3D11_SDK_VERSION,
            &swapChainDesc,
            &m_swapChain,
            &m_device,
            &featureLevel,
            &m_context);
        if (FAILED(hr)) {
            hr = D3D11CreateDeviceAndSwapChain(
                nullptr,
                D3D_DRIVER_TYPE_WARP,
                nullptr,
                createFlags,
                featureLevels,
                static_cast<UINT>(std::size(featureLevels)),
                D3D11_SDK_VERSION,
                &swapChainDesc,
                &m_swapChain,
                &m_device,
                &featureLevel,
                &m_context);
        }

        RenderBackendBootstrapResult result{};
        result.backend = RenderBackendType::Direct3D11;
        result.initHr = static_cast<int>(hr);
        if (FAILED(hr)) {
            Shutdown();
            if (outResult) {
                *outResult = result;
            }
            return false;
        }

        if (!RefreshRenderTarget() || !CreatePipelineResources()) {
            result.initHr = -1;
            Shutdown();
            if (outResult) {
                *outResult = result;
            }
            return false;
        }

        RefreshRenderSize();
        DbgLog("[Render] Initialized backend '%s' with feature level 0x%04X.\n",
            GetRenderBackendName(result.backend),
            static_cast<unsigned int>(featureLevel));

        if (outResult) {
            *outResult = result;
        }
        return true;
    }

    void Shutdown() override
    {
        ReleaseCachedStates();
        ReleaseSceneRenderTargetResources();
        SafeRelease(m_postRasterizerState);
        SafeRelease(m_postDepthStencilState);
        SafeRelease(m_postBlendState);
        SafeRelease(m_postSamplerState);
        SafeRelease(m_samplerState);
        SafeRelease(m_indexBuffer);
        m_indexBufferSize = 0;
        SafeRelease(m_vertexBuffer);
        m_vertexBufferSize = 0;
        SafeRelease(m_constantBuffer);
        SafeRelease(m_inputLayoutLm);
        SafeRelease(m_inputLayoutTl);
        SafeRelease(m_smaaNeighborhoodPixelShader);
        SafeRelease(m_smaaBlendWeightPixelShader);
        SafeRelease(m_smaaEdgePixelShader);
        SafeRelease(m_copyPixelShader);
        SafeRelease(m_fxaaPixelShader);
        SafeRelease(m_postVertexShader);
        SafeRelease(m_pixelShader);
        SafeRelease(m_vertexShaderLm);
        SafeRelease(m_vertexShaderTl);
        SafeRelease(m_depthStencilView);
        SafeRelease(m_depthStencilTexture);
        SafeRelease(m_swapChainRenderTargetView);
        SafeRelease(m_renderTargetView);
        SafeRelease(m_context);
        SafeRelease(m_device);
        SafeRelease(m_swapChain);
        m_renderWidth = 0;
        m_renderHeight = 0;
        m_hwnd = nullptr;
        ResetModernFixedFunctionState(&m_pipelineState);
        m_boundTextures[0] = nullptr;
        m_boundTextures[1] = nullptr;
        m_scenePresentDirty = false;
    }

    void RefreshRenderSize() override
    {
        if (!m_hwnd) {
            m_renderWidth = 0;
            m_renderHeight = 0;
            return;
        }

        RECT clientRect{};
        GetClientRect(m_hwnd, &clientRect);
        const int newWidth = (std::max)(1, static_cast<int>(clientRect.right - clientRect.left));
        const int newHeight = (std::max)(1, static_cast<int>(clientRect.bottom - clientRect.top));
        if (newWidth != m_renderWidth || newHeight != m_renderHeight) {
            m_renderWidth = newWidth;
            m_renderHeight = newHeight;
            ResizeSwapChainBuffers();
        }
    }

    int GetRenderWidth() const override { return m_renderWidth; }
    int GetRenderHeight() const override { return m_renderHeight; }
    HWND GetWindowHandle() const override { return m_hwnd; }
    IDirect3DDevice7* GetLegacyDevice() const override { return nullptr; }

    int ClearColor(unsigned int color) override
    {
        if (!m_context || !m_renderTargetView) {
            return -1;
        }

        const float clearColor[4] = {
            static_cast<float>((color >> 16) & 0xFFu) / 255.0f,
            static_cast<float>((color >> 8) & 0xFFu) / 255.0f,
            static_cast<float>(color & 0xFFu) / 255.0f,
            static_cast<float>((color >> 24) & 0xFFu) / 255.0f,
        };
        m_context->OMSetRenderTargets(1, &m_renderTargetView, m_depthStencilView);
        m_context->ClearRenderTargetView(m_renderTargetView, clearColor);
        m_scenePresentDirty = UsesOffscreenSceneTarget();
        return 0;
    }

    int ClearDepth() override
    {
        if (m_context && m_depthStencilView) {
            m_context->ClearDepthStencilView(m_depthStencilView, D3D11_CLEAR_DEPTH, 1.0f, 0);
            if (UsesOffscreenSceneTarget()) {
                m_scenePresentDirty = true;
            }
        }
        return 0;
    }

    int Present(bool vertSync) override
    {
        if (!m_swapChain) {
            return -1;
        }
        EnsureScenePresentedToBackBuffer();
        return static_cast<int>(m_swapChain->Present(vertSync ? 1 : 0, 0));
    }

    bool UpdateBackBufferFromMemory(const void* bgraPixels, int width, int height, int pitch) override
    {
        if (!bgraPixels || width <= 0 || height <= 0 || pitch <= 0 || !m_context || !m_swapChain) {
            return false;
        }

        if (width != m_renderWidth || height != m_renderHeight) {
            return false;
        }

        ID3D11Texture2D* backBuffer = nullptr;
        HRESULT hr = m_swapChain->GetBuffer(0, __uuidof(ID3D11Texture2D), reinterpret_cast<void**>(&backBuffer));
        if (FAILED(hr) || !backBuffer) {
            SafeRelease(backBuffer);
            return false;
        }

        D3D11_BOX updateBox{};
        updateBox.left = 0;
        updateBox.top = 0;
        updateBox.front = 0;
        updateBox.right = static_cast<UINT>(width);
        updateBox.bottom = static_cast<UINT>(height);
        updateBox.back = 1;
        m_context->UpdateSubresource(backBuffer, 0, &updateBox, bgraPixels, static_cast<UINT>(pitch), 0);
        SafeRelease(backBuffer);

        if (m_renderTargetView) {
            m_context->OMSetRenderTargets(1, &m_renderTargetView, m_depthStencilView);
            ApplyViewport();
        }

        m_scenePresentDirty = false;

        return true;
    }

    bool BeginScene() override
    {
        if (!SceneTargetsAreCurrent() && !RefreshRenderTarget()) {
            return false;
        }
        if (m_context && m_renderTargetView) {
            m_context->OMSetRenderTargets(1, &m_renderTargetView, m_depthStencilView);
            ApplyViewport();
        }
        if (UsesOffscreenSceneTarget()) {
            m_scenePresentDirty = true;
        }
        return m_context != nullptr;
    }

    bool PrepareOverlayPass() override { return true; }

    void EndScene() override {}
    void SetTransform(D3DTRANSFORMSTATETYPE state, const D3DMATRIX* matrix) override { (void)state; (void)matrix; }

    void SetRenderState(D3DRENDERSTATETYPE state, DWORD value) override
    {
        ApplyModernRenderState(&m_pipelineState, state, value);
    }

    void SetTextureStageState(DWORD stage, D3DTEXTURESTAGESTATETYPE type, DWORD value) override
    {
        ApplyModernTextureStageState(&m_pipelineState, stage, type, value);
    }

    void BindTexture(DWORD stage, CTexture* texture) override
    {
        if (stage < 2) {
            m_boundTextures[stage] = texture;
        }
    }

    void DrawPrimitive(D3DPRIMITIVETYPE primitiveType, DWORD vertexFormat,
        const void* vertices, DWORD vertexCount, DWORD flags) override
    {
        (void)flags;
        DrawTransformedPrimitive(primitiveType, vertexFormat, vertices, vertexCount, nullptr, 0);
    }

    void DrawIndexedPrimitive(D3DPRIMITIVETYPE primitiveType, DWORD vertexFormat,
        const void* vertices, DWORD vertexCount, const unsigned short* indices,
        DWORD indexCount, DWORD flags) override
    {
        (void)flags;
        DrawTransformedPrimitive(primitiveType, vertexFormat, vertices, vertexCount, indices, indexCount);
    }

    void AdjustTextureSize(unsigned int* width, unsigned int* height) override
    {
        (void)width;
        (void)height;
    }

    void ReleaseTextureResource(CTexture* texture) override { ReleaseTextureMembers(texture); }

    bool CreateTextureResource(CTexture* texture, unsigned int requestedWidth, unsigned int requestedHeight,
        int pixelFormat, unsigned int* outSurfaceWidth, unsigned int* outSurfaceHeight) override
    {
        (void)pixelFormat;
        if (!texture || !m_device) {
            return false;
        }

        ReleaseTextureMembers(texture);
        unsigned int surfaceWidth = requestedWidth;
        unsigned int surfaceHeight = requestedHeight;
        AdjustTextureSize(&surfaceWidth, &surfaceHeight);

        const bool buildMipChain = texture->m_upscaleFactor > 1u;
        D3D11_TEXTURE2D_DESC desc{};
        desc.Width = (std::max)(1u, surfaceWidth);
        desc.Height = (std::max)(1u, surfaceHeight);
        desc.MipLevels = 1;
        desc.ArraySize = 1;
        desc.Format = DXGI_FORMAT_B8G8R8A8_UNORM;
        desc.SampleDesc.Count = 1;
        desc.Usage = D3D11_USAGE_DEFAULT;
        desc.BindFlags = D3D11_BIND_SHADER_RESOURCE | D3D11_BIND_RENDER_TARGET;
        if (buildMipChain) {
            unsigned int mipEdge = (std::max)(desc.Width, desc.Height);
            while (mipEdge > 1u) {
                mipEdge >>= 1u;
                ++desc.MipLevels;
            }
            desc.MiscFlags = D3D11_RESOURCE_MISC_GENERATE_MIPS;
        }

        ID3D11Texture2D* textureObject = nullptr;
        HRESULT hr = m_device->CreateTexture2D(&desc, nullptr, &textureObject);
        if (FAILED(hr) || !textureObject) {
            SafeRelease(textureObject);
            return false;
        }

        D3D11_RENDER_TARGET_VIEW_DESC mipRenderTargetDesc{};
        mipRenderTargetDesc.Format = desc.Format;
        mipRenderTargetDesc.ViewDimension = D3D11_RTV_DIMENSION_TEXTURE2D;
        mipRenderTargetDesc.Texture2D.MipSlice = 0;
        ID3D11RenderTargetView* renderTargetView = nullptr;
        hr = m_device->CreateRenderTargetView(textureObject, buildMipChain ? &mipRenderTargetDesc : nullptr, &renderTargetView);
        if (FAILED(hr) || !renderTargetView) {
            SafeRelease(renderTargetView);
            SafeRelease(textureObject);
            return false;
        }

        ID3D11ShaderResourceView* textureView = nullptr;
        hr = m_device->CreateShaderResourceView(textureObject, nullptr, &textureView);
        if (FAILED(hr) || !textureView) {
            SafeRelease(renderTargetView);
            SafeRelease(textureView);
            SafeRelease(textureObject);
            return false;
        }

        texture->m_backendTextureObject = textureObject;
        texture->m_backendTextureView = textureView;
        texture->m_backendTextureUpload = renderTargetView;
        if (outSurfaceWidth) {
            *outSurfaceWidth = desc.Width;
        }
        if (outSurfaceHeight) {
            *outSurfaceHeight = desc.Height;
        }
        return true;
    }

    bool UpdateTextureResource(CTexture* texture, int x, int y, int w, int h,
        const unsigned int* data, bool skipColorKey, int pitch) override
    {
        if (!texture || !texture->m_backendTextureObject || !m_context || !data || w <= 0 || h <= 0) {
            return false;
        }

        ID3D11Texture2D* textureObject = static_cast<ID3D11Texture2D*>(texture->m_backendTextureObject);
        const int srcPitch = pitch > 0 ? pitch : w * static_cast<int>(sizeof(unsigned int));
        std::vector<unsigned int> uploadBuffer(static_cast<size_t>(w) * static_cast<size_t>(h));
        for (int row = 0; row < h; ++row) {
            const unsigned int* srcRow = reinterpret_cast<const unsigned int*>(reinterpret_cast<const unsigned char*>(data) + static_cast<size_t>(row) * static_cast<size_t>(srcPitch));
            unsigned int* dstRow = uploadBuffer.data() + static_cast<size_t>(row) * static_cast<size_t>(w);
            for (int col = 0; col < w; ++col) {
                unsigned int pixel = srcRow[col];
                if (!skipColorKey && (pixel & 0x00FFFFFFu) == 0x00FF00FFu) {
                    pixel = 0x00000000u;
                }
                dstRow[col] = pixel;
            }
        }

        D3D11_BOX updateBox{};
        updateBox.left = static_cast<UINT>(x);
        updateBox.top = static_cast<UINT>(y);
        updateBox.front = 0;
        updateBox.right = static_cast<UINT>(x + w);
        updateBox.bottom = static_cast<UINT>(y + h);
        updateBox.back = 1;
        m_context->UpdateSubresource(textureObject, 0, &updateBox, uploadBuffer.data(), static_cast<UINT>(w * sizeof(unsigned int)), 0);
        if (texture->m_upscaleFactor > 1u && texture->m_backendTextureView != nullptr) {
            m_context->GenerateMips(static_cast<ID3D11ShaderResourceView*>(texture->m_backendTextureView));
        }
        return true;
    }

private:
    struct BlendStateEntry { D3D11_BLEND_DESC desc; ID3D11BlendState* state; };
    struct DepthStateEntry { D3D11_DEPTH_STENCIL_DESC desc; ID3D11DepthStencilState* state; };
    struct RasterizerStateEntry { D3D11_RASTERIZER_DESC desc; ID3D11RasterizerState* state; };
    struct SamplerStateEntry { D3D11_SAMPLER_DESC desc; ID3D11SamplerState* state; };

    bool CreateDepthStencilResources()
    {
        SafeRelease(m_depthStencilView);
        SafeRelease(m_depthStencilTexture);
        if (!m_device) {
            return false;
        }

        int targetWidth = m_renderWidth;
        int targetHeight = m_renderHeight;
        if ((targetWidth <= 0 || targetHeight <= 0) && m_hwnd) {
            RECT clientRect{};
            GetClientRect(m_hwnd, &clientRect);
            targetWidth = (std::max)(1, static_cast<int>(clientRect.right - clientRect.left));
            targetHeight = (std::max)(1, static_cast<int>(clientRect.bottom - clientRect.top));
        }
        if (UsesOffscreenSceneTarget()) {
            GetSceneRenderSize(targetWidth, targetHeight, &targetWidth, &targetHeight);
        }
        if (targetWidth <= 0 || targetHeight <= 0) {
            return false;
        }
        m_depthWidth = targetWidth;
        m_depthHeight = targetHeight;

        D3D11_TEXTURE2D_DESC depthDesc{};
        depthDesc.Width = static_cast<UINT>(targetWidth);
        depthDesc.Height = static_cast<UINT>(targetHeight);
        depthDesc.MipLevels = 1;
        depthDesc.ArraySize = 1;
        depthDesc.Format = DXGI_FORMAT_D24_UNORM_S8_UINT;
        depthDesc.SampleDesc.Count = 1;
        depthDesc.Usage = D3D11_USAGE_DEFAULT;
        depthDesc.BindFlags = D3D11_BIND_DEPTH_STENCIL;

        HRESULT hr = m_device->CreateTexture2D(&depthDesc, nullptr, &m_depthStencilTexture);
        if (FAILED(hr) || !m_depthStencilTexture) {
            return false;
        }

        hr = m_device->CreateDepthStencilView(m_depthStencilTexture, nullptr, &m_depthStencilView);
        return SUCCEEDED(hr) && m_depthStencilView != nullptr;
    }

    bool CreatePipelineResources()
    {
        if (!m_device) {
            return false;
        }

        const char* shaderSource = GetModernRenderShaderSource();
        ID3DBlob* vertexShaderTlBlob = nullptr;
        ID3DBlob* vertexShaderLmBlob = nullptr;
        ID3DBlob* pixelShaderBlob = nullptr;
        ID3DBlob* postVertexShaderBlob = nullptr;
        ID3DBlob* fxaaPixelShaderBlob = nullptr;
        ID3DBlob* smaaEdgePixelShaderBlob = nullptr;
        ID3DBlob* smaaBlendWeightPixelShaderBlob = nullptr;
        ID3DBlob* smaaNeighborhoodPixelShaderBlob = nullptr;
        const bool compiled = CompileShaderBlob(shaderSource, "VSMainTL", "vs_4_0", &vertexShaderTlBlob)
            && CompileShaderBlob(shaderSource, "VSMainLM", "vs_4_0", &vertexShaderLmBlob)
            && CompileShaderBlob(shaderSource, "PSMain", "ps_4_0", &pixelShaderBlob)
            && CompileShaderBlob(shaderSource, "VSMainPost", "vs_4_0", &postVertexShaderBlob)
            && CompilePostProcessShaderBlob(shaderSource, kCompiledPostProcessAntiAliasingMode, "ps_4_0", &fxaaPixelShaderBlob)
            && CompilePostProcessShaderBlob(shaderSource, AntiAliasingMode::SMAA, "ps_4_0", &smaaEdgePixelShaderBlob)
            && CompileShaderBlob(shaderSource, "PSMainSMAABlendWeight", "ps_4_0", &smaaBlendWeightPixelShaderBlob)
            && CompileShaderBlob(shaderSource, "PSMainSMAANeighborhood", "ps_4_0", &smaaNeighborhoodPixelShaderBlob);
        if (!compiled) {
            SafeRelease(vertexShaderTlBlob);
            SafeRelease(vertexShaderLmBlob);
            SafeRelease(pixelShaderBlob);
            SafeRelease(postVertexShaderBlob);
            SafeRelease(fxaaPixelShaderBlob);
            SafeRelease(smaaEdgePixelShaderBlob);
            SafeRelease(smaaBlendWeightPixelShaderBlob);
            SafeRelease(smaaNeighborhoodPixelShaderBlob);
            return false;
        }

        HRESULT hr = m_device->CreateVertexShader(vertexShaderTlBlob->GetBufferPointer(), vertexShaderTlBlob->GetBufferSize(), nullptr, &m_vertexShaderTl);
        if (FAILED(hr) || !m_vertexShaderTl) {
            SafeRelease(vertexShaderTlBlob);
            SafeRelease(vertexShaderLmBlob);
            SafeRelease(pixelShaderBlob);
            SafeRelease(postVertexShaderBlob);
            SafeRelease(fxaaPixelShaderBlob);
            SafeRelease(smaaEdgePixelShaderBlob);
            SafeRelease(smaaBlendWeightPixelShaderBlob);
            SafeRelease(smaaNeighborhoodPixelShaderBlob);
            return false;
        }

        hr = m_device->CreateVertexShader(vertexShaderLmBlob->GetBufferPointer(), vertexShaderLmBlob->GetBufferSize(), nullptr, &m_vertexShaderLm);
        if (FAILED(hr) || !m_vertexShaderLm) {
            SafeRelease(vertexShaderTlBlob);
            SafeRelease(vertexShaderLmBlob);
            SafeRelease(pixelShaderBlob);
            SafeRelease(postVertexShaderBlob);
            SafeRelease(fxaaPixelShaderBlob);
            SafeRelease(smaaEdgePixelShaderBlob);
            SafeRelease(smaaBlendWeightPixelShaderBlob);
            SafeRelease(smaaNeighborhoodPixelShaderBlob);
            return false;
        }

        hr = m_device->CreatePixelShader(pixelShaderBlob->GetBufferPointer(), pixelShaderBlob->GetBufferSize(), nullptr, &m_pixelShader);
        if (FAILED(hr) || !m_pixelShader) {
            SafeRelease(vertexShaderTlBlob);
            SafeRelease(vertexShaderLmBlob);
            SafeRelease(pixelShaderBlob);
            SafeRelease(postVertexShaderBlob);
            SafeRelease(fxaaPixelShaderBlob);
            SafeRelease(smaaEdgePixelShaderBlob);
            SafeRelease(smaaBlendWeightPixelShaderBlob);
            SafeRelease(smaaNeighborhoodPixelShaderBlob);
            return false;
        }

        hr = m_device->CreateVertexShader(postVertexShaderBlob->GetBufferPointer(), postVertexShaderBlob->GetBufferSize(), nullptr, &m_postVertexShader);
        if (FAILED(hr) || !m_postVertexShader) {
            SafeRelease(vertexShaderTlBlob);
            SafeRelease(vertexShaderLmBlob);
            SafeRelease(pixelShaderBlob);
            SafeRelease(postVertexShaderBlob);
            SafeRelease(fxaaPixelShaderBlob);
            SafeRelease(smaaEdgePixelShaderBlob);
            SafeRelease(smaaBlendWeightPixelShaderBlob);
            SafeRelease(smaaNeighborhoodPixelShaderBlob);
            return false;
        }

        hr = m_device->CreatePixelShader(fxaaPixelShaderBlob->GetBufferPointer(), fxaaPixelShaderBlob->GetBufferSize(), nullptr, &m_fxaaPixelShader);
        if (FAILED(hr) || !m_fxaaPixelShader) {
            SafeRelease(vertexShaderTlBlob);
            SafeRelease(vertexShaderLmBlob);
            SafeRelease(pixelShaderBlob);
            SafeRelease(postVertexShaderBlob);
            SafeRelease(fxaaPixelShaderBlob);
            SafeRelease(smaaEdgePixelShaderBlob);
            SafeRelease(smaaBlendWeightPixelShaderBlob);
            SafeRelease(smaaNeighborhoodPixelShaderBlob);
            return false;
        }

        hr = m_device->CreatePixelShader(smaaEdgePixelShaderBlob->GetBufferPointer(), smaaEdgePixelShaderBlob->GetBufferSize(), nullptr, &m_smaaEdgePixelShader);
        if (FAILED(hr) || !m_smaaEdgePixelShader) {
            SafeRelease(vertexShaderTlBlob);
            SafeRelease(vertexShaderLmBlob);
            SafeRelease(pixelShaderBlob);
            SafeRelease(postVertexShaderBlob);
            SafeRelease(fxaaPixelShaderBlob);
            SafeRelease(smaaEdgePixelShaderBlob);
            SafeRelease(smaaBlendWeightPixelShaderBlob);
            SafeRelease(smaaNeighborhoodPixelShaderBlob);
            return false;
        }

        hr = m_device->CreatePixelShader(smaaBlendWeightPixelShaderBlob->GetBufferPointer(), smaaBlendWeightPixelShaderBlob->GetBufferSize(), nullptr, &m_smaaBlendWeightPixelShader);
        if (FAILED(hr) || !m_smaaBlendWeightPixelShader) {
            SafeRelease(vertexShaderTlBlob);
            SafeRelease(vertexShaderLmBlob);
            SafeRelease(pixelShaderBlob);
            SafeRelease(postVertexShaderBlob);
            SafeRelease(fxaaPixelShaderBlob);
            SafeRelease(smaaEdgePixelShaderBlob);
            SafeRelease(smaaBlendWeightPixelShaderBlob);
            SafeRelease(smaaNeighborhoodPixelShaderBlob);
            return false;
        }

        hr = m_device->CreatePixelShader(smaaNeighborhoodPixelShaderBlob->GetBufferPointer(), smaaNeighborhoodPixelShaderBlob->GetBufferSize(), nullptr, &m_smaaNeighborhoodPixelShader);
        if (FAILED(hr) || !m_smaaNeighborhoodPixelShader) {
            SafeRelease(vertexShaderTlBlob);
            SafeRelease(vertexShaderLmBlob);
            SafeRelease(pixelShaderBlob);
            SafeRelease(postVertexShaderBlob);
            SafeRelease(fxaaPixelShaderBlob);
            SafeRelease(smaaEdgePixelShaderBlob);
            SafeRelease(smaaBlendWeightPixelShaderBlob);
            SafeRelease(smaaNeighborhoodPixelShaderBlob);
            return false;
        }

        ID3DBlob* copyPixelShaderBlob = nullptr;
        if (!CompileShaderBlob(shaderSource, "PSMainCopy", "ps_4_0", &copyPixelShaderBlob)) {
            SafeRelease(vertexShaderTlBlob);
            SafeRelease(vertexShaderLmBlob);
            SafeRelease(pixelShaderBlob);
            SafeRelease(postVertexShaderBlob);
            SafeRelease(fxaaPixelShaderBlob);
            SafeRelease(smaaEdgePixelShaderBlob);
            SafeRelease(smaaBlendWeightPixelShaderBlob);
            SafeRelease(smaaNeighborhoodPixelShaderBlob);
            return false;
        }
        hr = m_device->CreatePixelShader(copyPixelShaderBlob->GetBufferPointer(), copyPixelShaderBlob->GetBufferSize(), nullptr, &m_copyPixelShader);
        SafeRelease(copyPixelShaderBlob);
        if (FAILED(hr) || !m_copyPixelShader) {
            SafeRelease(vertexShaderTlBlob);
            SafeRelease(vertexShaderLmBlob);
            SafeRelease(pixelShaderBlob);
            SafeRelease(postVertexShaderBlob);
            SafeRelease(fxaaPixelShaderBlob);
            SafeRelease(smaaEdgePixelShaderBlob);
            SafeRelease(smaaBlendWeightPixelShaderBlob);
            SafeRelease(smaaNeighborhoodPixelShaderBlob);
            return false;
        }

        const D3D11_INPUT_ELEMENT_DESC tlLayoutDesc[] = {
            { "POSITION", 0, DXGI_FORMAT_R32G32B32A32_FLOAT, 0, static_cast<UINT>(offsetof(tlvertex3d, x)), D3D11_INPUT_PER_VERTEX_DATA, 0 },
            { "COLOR", 0, DXGI_FORMAT_B8G8R8A8_UNORM, 0, static_cast<UINT>(offsetof(tlvertex3d, color)), D3D11_INPUT_PER_VERTEX_DATA, 0 },
            { "TEXCOORD", 0, DXGI_FORMAT_R32G32_FLOAT, 0, static_cast<UINT>(offsetof(tlvertex3d, tu)), D3D11_INPUT_PER_VERTEX_DATA, 0 },
        };
        hr = m_device->CreateInputLayout(tlLayoutDesc,
            static_cast<UINT>(std::size(tlLayoutDesc)),
            vertexShaderTlBlob->GetBufferPointer(),
            vertexShaderTlBlob->GetBufferSize(),
            &m_inputLayoutTl);
        if (FAILED(hr) || !m_inputLayoutTl) {
            SafeRelease(vertexShaderTlBlob);
            SafeRelease(vertexShaderLmBlob);
            SafeRelease(pixelShaderBlob);
            SafeRelease(postVertexShaderBlob);
            SafeRelease(fxaaPixelShaderBlob);
            SafeRelease(smaaEdgePixelShaderBlob);
            SafeRelease(smaaBlendWeightPixelShaderBlob);
            SafeRelease(smaaNeighborhoodPixelShaderBlob);
            return false;
        }

        const D3D11_INPUT_ELEMENT_DESC lmLayoutDesc[] = {
            { "POSITION", 0, DXGI_FORMAT_R32G32B32A32_FLOAT, 0, static_cast<UINT>(offsetof(lmtlvertex3d, vert) + offsetof(tlvertex3d, x)), D3D11_INPUT_PER_VERTEX_DATA, 0 },
            { "COLOR", 0, DXGI_FORMAT_B8G8R8A8_UNORM, 0, static_cast<UINT>(offsetof(lmtlvertex3d, vert) + offsetof(tlvertex3d, color)), D3D11_INPUT_PER_VERTEX_DATA, 0 },
            { "TEXCOORD", 0, DXGI_FORMAT_R32G32_FLOAT, 0, static_cast<UINT>(offsetof(lmtlvertex3d, vert) + offsetof(tlvertex3d, tu)), D3D11_INPUT_PER_VERTEX_DATA, 0 },
            { "TEXCOORD", 1, DXGI_FORMAT_R32G32_FLOAT, 0, static_cast<UINT>(offsetof(lmtlvertex3d, tu2)), D3D11_INPUT_PER_VERTEX_DATA, 0 },
        };
        hr = m_device->CreateInputLayout(lmLayoutDesc,
            static_cast<UINT>(std::size(lmLayoutDesc)),
            vertexShaderLmBlob->GetBufferPointer(),
            vertexShaderLmBlob->GetBufferSize(),
            &m_inputLayoutLm);
        SafeRelease(vertexShaderTlBlob);
        SafeRelease(vertexShaderLmBlob);
        SafeRelease(pixelShaderBlob);
        SafeRelease(postVertexShaderBlob);
        SafeRelease(fxaaPixelShaderBlob);
        SafeRelease(smaaEdgePixelShaderBlob);
        SafeRelease(smaaBlendWeightPixelShaderBlob);
        SafeRelease(smaaNeighborhoodPixelShaderBlob);
        if (FAILED(hr) || !m_inputLayoutLm) {
            return false;
        }

        D3D11_BUFFER_DESC constantBufferDesc{};
        constantBufferDesc.ByteWidth = static_cast<UINT>(sizeof(ModernDrawConstants));
        constantBufferDesc.Usage = D3D11_USAGE_DYNAMIC;
        constantBufferDesc.BindFlags = D3D11_BIND_CONSTANT_BUFFER;
        constantBufferDesc.CPUAccessFlags = D3D11_CPU_ACCESS_WRITE;
        hr = m_device->CreateBuffer(&constantBufferDesc, nullptr, &m_constantBuffer);
        if (FAILED(hr) || !m_constantBuffer) {
            return false;
        }

        D3D11_SAMPLER_DESC samplerDesc{};
        const int anisotropicLevel = GetCachedGraphicsSettings().anisotropicLevel;
        const bool useAnisotropic = anisotropicLevel > 1;
        samplerDesc.Filter = useAnisotropic ? D3D11_FILTER_ANISOTROPIC : D3D11_FILTER_MIN_MAG_MIP_LINEAR;
        samplerDesc.AddressU = D3D11_TEXTURE_ADDRESS_WRAP;
        samplerDesc.AddressV = D3D11_TEXTURE_ADDRESS_WRAP;
        samplerDesc.AddressW = D3D11_TEXTURE_ADDRESS_WRAP;
        samplerDesc.MaxAnisotropy = static_cast<UINT>(useAnisotropic ? anisotropicLevel : 1);
        samplerDesc.MaxLOD = D3D11_FLOAT32_MAX;
        hr = m_device->CreateSamplerState(&samplerDesc, &m_samplerState);
        if (FAILED(hr) || !m_samplerState) {
            return false;
        }

        D3D11_SAMPLER_DESC postSamplerDesc{};
        postSamplerDesc.Filter = D3D11_FILTER_MIN_MAG_MIP_LINEAR;
        postSamplerDesc.AddressU = D3D11_TEXTURE_ADDRESS_CLAMP;
        postSamplerDesc.AddressV = D3D11_TEXTURE_ADDRESS_CLAMP;
        postSamplerDesc.AddressW = D3D11_TEXTURE_ADDRESS_CLAMP;
        postSamplerDesc.MaxLOD = D3D11_FLOAT32_MAX;
        hr = m_device->CreateSamplerState(&postSamplerDesc, &m_postSamplerState);
        if (FAILED(hr) || !m_postSamplerState) {
            return false;
        }

        D3D11_BLEND_DESC postBlendDesc{};
        postBlendDesc.RenderTarget[0].BlendEnable = FALSE;
        postBlendDesc.RenderTarget[0].RenderTargetWriteMask = D3D11_COLOR_WRITE_ENABLE_ALL;
        hr = m_device->CreateBlendState(&postBlendDesc, &m_postBlendState);
        if (FAILED(hr) || !m_postBlendState) {
            return false;
        }

        D3D11_DEPTH_STENCIL_DESC postDepthDesc{};
        postDepthDesc.DepthEnable = FALSE;
        postDepthDesc.DepthWriteMask = D3D11_DEPTH_WRITE_MASK_ZERO;
        postDepthDesc.DepthFunc = D3D11_COMPARISON_ALWAYS;
        hr = m_device->CreateDepthStencilState(&postDepthDesc, &m_postDepthStencilState);
        if (FAILED(hr) || !m_postDepthStencilState) {
            return false;
        }

        D3D11_RASTERIZER_DESC postRasterizerDesc{};
        postRasterizerDesc.FillMode = D3D11_FILL_SOLID;
        postRasterizerDesc.CullMode = D3D11_CULL_NONE;
        postRasterizerDesc.DepthClipEnable = TRUE;
        hr = m_device->CreateRasterizerState(&postRasterizerDesc, &m_postRasterizerState);
        return SUCCEEDED(hr) && m_postRasterizerState != nullptr;
    }

    void ReleaseCachedStates()
    {
        for (BlendStateEntry& entry : m_blendStates) {
            SafeRelease(entry.state);
        }
        m_blendStates.clear();
        for (DepthStateEntry& entry : m_depthStates) {
            SafeRelease(entry.state);
        }
        m_depthStates.clear();
        for (RasterizerStateEntry& entry : m_rasterizerStates) {
            SafeRelease(entry.state);
        }
        m_rasterizerStates.clear();
        for (SamplerStateEntry& entry : m_samplerStates) {
            SafeRelease(entry.state);
        }
        m_samplerStates.clear();
    }

    void ApplyViewport(int width, int height)
    {
        if (!m_context || width <= 0 || height <= 0) {
            return;
        }
        D3D11_VIEWPORT viewport{};
        viewport.Width = static_cast<float>(width);
        viewport.Height = static_cast<float>(height);
        viewport.MinDepth = 0.0f;
        viewport.MaxDepth = 1.0f;
        m_context->RSSetViewports(1, &viewport);
    }

    void ApplyViewport()
    {
        int width = m_renderWidth;
        int height = m_renderHeight;
        if (UsesOffscreenSceneTarget() && m_sceneWidth > 0 && m_sceneHeight > 0) {
            width = m_sceneWidth;
            height = m_sceneHeight;
        }
        ApplyViewport(width, height);
    }

    ID3D11BlendState* GetBlendState()
    {
        D3D11_BLEND_DESC desc{};
        desc.RenderTarget[0].BlendEnable = m_pipelineState.alphaBlendEnable ? TRUE : FALSE;
        desc.RenderTarget[0].SrcBlend = ConvertBlendFactor(m_pipelineState.srcBlend);
        desc.RenderTarget[0].DestBlend = ConvertBlendFactor(m_pipelineState.destBlend);
        desc.RenderTarget[0].BlendOp = D3D11_BLEND_OP_ADD;
        // D3D7 applies one blend equation to color and alpha. DESTALPHA is
        // mapped to ONE because the 2008 backbuffer has no alpha channel.
        // Using the stored alpha makes Storm Gust replace the scene with black.
        desc.RenderTarget[0].SrcBlendAlpha = desc.RenderTarget[0].SrcBlend;
        desc.RenderTarget[0].DestBlendAlpha = desc.RenderTarget[0].DestBlend;
        desc.RenderTarget[0].BlendOpAlpha = D3D11_BLEND_OP_ADD;
        desc.RenderTarget[0].RenderTargetWriteMask = D3D11_COLOR_WRITE_ENABLE_ALL;

        for (BlendStateEntry& entry : m_blendStates) {
            if (std::memcmp(&entry.desc, &desc, sizeof(desc)) == 0) {
                return entry.state;
            }
        }

        ID3D11BlendState* state = nullptr;
        if (FAILED(m_device->CreateBlendState(&desc, &state)) || !state) {
            return nullptr;
        }
        m_blendStates.push_back({ desc, state });
        return state;
    }

    ID3D11DepthStencilState* GetDepthStencilState()
    {
        D3D11_DEPTH_STENCIL_DESC desc{};
        desc.DepthEnable = m_pipelineState.depthEnable != D3DZB_FALSE ? TRUE : FALSE;
        desc.DepthWriteMask = m_pipelineState.depthWriteEnable ? D3D11_DEPTH_WRITE_MASK_ALL : D3D11_DEPTH_WRITE_MASK_ZERO;
        desc.DepthFunc = D3D11_COMPARISON_LESS_EQUAL;

        for (DepthStateEntry& entry : m_depthStates) {
            if (std::memcmp(&entry.desc, &desc, sizeof(desc)) == 0) {
                return entry.state;
            }
        }

        ID3D11DepthStencilState* state = nullptr;
        if (FAILED(m_device->CreateDepthStencilState(&desc, &state)) || !state) {
            return nullptr;
        }
        m_depthStates.push_back({ desc, state });
        return state;
    }

    ID3D11RasterizerState* GetRasterizerState()
    {
        D3D11_RASTERIZER_DESC desc{};
        desc.FillMode = D3D11_FILL_SOLID;
        desc.FrontCounterClockwise = FALSE;
        desc.DepthClipEnable = TRUE;
        switch (m_pipelineState.cullMode) {
        case D3DCULL_CW: desc.CullMode = D3D11_CULL_FRONT; break;
        case D3DCULL_CCW: desc.CullMode = D3D11_CULL_BACK; break;
        default: desc.CullMode = D3D11_CULL_NONE; break;
        }

        for (RasterizerStateEntry& entry : m_rasterizerStates) {
            if (std::memcmp(&entry.desc, &desc, sizeof(desc)) == 0) {
                return entry.state;
            }
        }

        ID3D11RasterizerState* state = nullptr;
        if (FAILED(m_device->CreateRasterizerState(&desc, &state)) || !state) {
            return nullptr;
        }
        m_rasterizerStates.push_back({ desc, state });
        return state;
    }

    ID3D11SamplerState* GetSamplerState()
    {
        const ModernTextureStageState& stage0 = m_pipelineState.textureStages[0];
        D3D11_SAMPLER_DESC desc{};
        desc.AddressU = stage0.address == D3DTADDRESS_CLAMP ? D3D11_TEXTURE_ADDRESS_CLAMP : D3D11_TEXTURE_ADDRESS_WRAP;
        desc.AddressV = desc.AddressU;
        desc.AddressW = D3D11_TEXTURE_ADDRESS_WRAP;
        desc.MaxLOD = D3D11_FLOAT32_MAX;

        const bool pointSample = stage0.minFilter == D3DTFN_POINT || stage0.magFilter == D3DTFG_POINT;
        const bool linearMip = stage0.mipFilter == D3DTFP_LINEAR;
        if (pointSample) {
            desc.Filter = linearMip ? D3D11_FILTER_MIN_MAG_POINT_MIP_LINEAR : D3D11_FILTER_MIN_MAG_MIP_POINT;
        } else {
            desc.Filter = linearMip ? D3D11_FILTER_MIN_MAG_MIP_LINEAR : D3D11_FILTER_MIN_MAG_LINEAR_MIP_POINT;
        }

        for (SamplerStateEntry& entry : m_samplerStates) {
            if (std::memcmp(&entry.desc, &desc, sizeof(desc)) == 0) {
                return entry.state;
            }
        }

        ID3D11SamplerState* state = nullptr;
        if (FAILED(m_device->CreateSamplerState(&desc, &state)) || !state) {
            return nullptr;
        }
        m_samplerStates.push_back({ desc, state });
        return state;
    }

    bool EnsureDynamicBuffer(ID3D11Buffer** buffer, size_t* currentSize, size_t requiredSize, UINT bindFlags)
    {
        if (!buffer || !currentSize || requiredSize == 0) {
            return false;
        }
        if (*buffer && *currentSize >= requiredSize) {
            return true;
        }

        SafeRelease(*buffer);
        size_t newSize = 4096;
        while (newSize < requiredSize) {
            newSize *= 2;
        }

        D3D11_BUFFER_DESC desc{};
        desc.ByteWidth = static_cast<UINT>(newSize);
        desc.Usage = D3D11_USAGE_DYNAMIC;
        desc.BindFlags = bindFlags;
        desc.CPUAccessFlags = D3D11_CPU_ACCESS_WRITE;
        HRESULT hr = m_device->CreateBuffer(&desc, nullptr, buffer);
        if (FAILED(hr) || !*buffer) {
            *currentSize = 0;
            return false;
        }
        *currentSize = newSize;
        return true;
    }

    bool UploadBuffer(ID3D11Buffer* buffer, const void* data, size_t dataSize)
    {
        if (!buffer || !data || dataSize == 0 || !m_context) {
            return false;
        }
        D3D11_MAPPED_SUBRESOURCE mapped{};
        HRESULT hr = m_context->Map(buffer, 0, D3D11_MAP_WRITE_DISCARD, 0, &mapped);
        if (FAILED(hr) || !mapped.pData) {
            return false;
        }
        std::memcpy(mapped.pData, data, dataSize);
        m_context->Unmap(buffer, 0);
        return true;
    }

    void DrawTransformedPrimitive(D3DPRIMITIVETYPE primitiveType, DWORD vertexFormat,
        const void* vertices, DWORD vertexCount, const unsigned short* indices, DWORD indexCount)
    {
        if (!m_context || !m_renderTargetView || !vertices || vertexCount == 0) {
            return;
        }

        const bool isLightmap = vertexFormat == kModernLightmapFvf;
        if (!isLightmap && vertexFormat != D3DFVF_TLVERTEX) {
            return;
        }

        const size_t vertexStride = isLightmap ? sizeof(lmtlvertex3d) : sizeof(tlvertex3d);
        const size_t vertexBytes = vertexStride * static_cast<size_t>(vertexCount);
        if (!EnsureDynamicBuffer(&m_vertexBuffer, &m_vertexBufferSize, vertexBytes, D3D11_BIND_VERTEX_BUFFER)
            || !UploadBuffer(m_vertexBuffer, vertices, vertexBytes)) {
            return;
        }

        const unsigned short* drawIndices = indices;
        DWORD drawIndexCount = indexCount;
        D3D11_PRIMITIVE_TOPOLOGY topology = ConvertPrimitiveTopology(primitiveType);
        if (primitiveType == D3DPT_TRIANGLEFAN) {
            drawIndices = ::BuildTriangleFanIndices(indices, vertexCount, indexCount, m_fanIndices, drawIndexCount);
            if (!drawIndices) return;
            topology = D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST;
        }
        if (topology == D3D11_PRIMITIVE_TOPOLOGY_UNDEFINED) {
            return;
        }

        if (drawIndices && drawIndexCount > 0) {
            const size_t indexBytes = static_cast<size_t>(drawIndexCount) * sizeof(unsigned short);
            if (!EnsureDynamicBuffer(&m_indexBuffer, &m_indexBufferSize, indexBytes, D3D11_BIND_INDEX_BUFFER)
                || !UploadBuffer(m_indexBuffer, drawIndices, indexBytes)) {
                return;
            }
            m_context->IASetIndexBuffer(m_indexBuffer, DXGI_FORMAT_R16_UINT, 0);
        } else {
            m_context->IASetIndexBuffer(nullptr, DXGI_FORMAT_R16_UINT, 0);
        }

        ID3D11ShaderResourceView* textureViews[2] = {
            m_boundTextures[0] ? static_cast<ID3D11ShaderResourceView*>(m_boundTextures[0]->m_backendTextureView) : nullptr,
            m_boundTextures[1] ? static_cast<ID3D11ShaderResourceView*>(m_boundTextures[1]->m_backendTextureView) : nullptr,
        };

        ModernDrawConstants constants{};
        constants.screenWidth = static_cast<float>((std::max)(1, m_renderWidth));
        constants.screenHeight = static_cast<float>((std::max)(1, m_renderHeight));
        constants.alphaRef = static_cast<float>(m_pipelineState.alphaRef) / 255.0f;
        constants.fogStart = m_pipelineState.fogStart;
        constants.fogEnd = m_pipelineState.fogEnd;
        constants.fogColorR = static_cast<float>((m_pipelineState.fogColor >> 16) & 0xFFu) / 255.0f;
        constants.fogColorG = static_cast<float>((m_pipelineState.fogColor >> 8) & 0xFFu) / 255.0f;
        constants.fogColorB = static_cast<float>(m_pipelineState.fogColor & 0xFFu) / 255.0f;
        constants.flags = BuildModernDrawFlags(
            vertexFormat,
            m_pipelineState,
            textureViews[0] != nullptr,
            textureViews[1] != nullptr);
        if (!UploadBuffer(m_constantBuffer, &constants, sizeof(constants))) {
            return;
        }

        const UINT stride = static_cast<UINT>(vertexStride);
        const UINT offset = 0;
        m_context->IASetVertexBuffers(0, 1, &m_vertexBuffer, &stride, &offset);
        m_context->IASetPrimitiveTopology(topology);
        m_context->IASetInputLayout(isLightmap ? m_inputLayoutLm : m_inputLayoutTl);
        m_context->VSSetShader(isLightmap ? m_vertexShaderLm : m_vertexShaderTl, nullptr, 0);
        m_context->PSSetShader(m_pixelShader, nullptr, 0);
        m_context->VSSetConstantBuffers(0, 1, &m_constantBuffer);
        m_context->PSSetConstantBuffers(0, 1, &m_constantBuffer);
        ID3D11SamplerState* samplerState = GetSamplerState();
        if (!samplerState) {
            return;
        }
        m_context->PSSetSamplers(0, 1, &samplerState);
        m_context->PSSetShaderResources(0, 2, textureViews);

        const float blendFactor[4] = { 0.0f, 0.0f, 0.0f, 0.0f };
        m_context->OMSetRenderTargets(1, &m_renderTargetView, m_depthStencilView);
        m_context->OMSetBlendState(GetBlendState(), blendFactor, 0xFFFFFFFFu);
        m_context->OMSetDepthStencilState(GetDepthStencilState(), 0);
        m_context->RSSetState(GetRasterizerState());
        ApplyViewport();

        if (drawIndices && drawIndexCount > 0) {
            m_context->DrawIndexed(drawIndexCount, 0, 0);
        } else {
            m_context->Draw(vertexCount, 0);
        }

        if (UsesOffscreenSceneTarget()) {
            m_scenePresentDirty = true;
        }
    }

    bool RefreshRenderTarget()
    {
        if (!m_swapChain || !m_device) {
            return false;
        }
        if ((m_renderWidth <= 0 || m_renderHeight <= 0) && m_hwnd) {
            RECT clientRect{};
            GetClientRect(m_hwnd, &clientRect);
            m_renderWidth = (std::max)(1, static_cast<int>(clientRect.right - clientRect.left));
            m_renderHeight = (std::max)(1, static_cast<int>(clientRect.bottom - clientRect.top));
        }
        SafeRelease(m_renderTargetView);
        ReleaseSceneRenderTargetResources();
        SafeRelease(m_swapChainRenderTargetView);
        ID3D11Texture2D* backBuffer = nullptr;
        HRESULT hr = m_swapChain->GetBuffer(0, __uuidof(ID3D11Texture2D), reinterpret_cast<void**>(&backBuffer));
        if (FAILED(hr) || !backBuffer) {
            SafeRelease(backBuffer);
            return false;
        }
        hr = m_device->CreateRenderTargetView(backBuffer, nullptr, &m_swapChainRenderTargetView);
        SafeRelease(backBuffer);
        if (FAILED(hr) || !m_swapChainRenderTargetView) {
            return false;
        }
        if (UsesOffscreenSceneTarget()) {
            if (!CreateSceneRenderTargetResources()) {
                return false;
            }
            m_renderTargetView = m_sceneRenderTargetView;
        } else {
            m_sceneWidth = m_renderWidth;
            m_sceneHeight = m_renderHeight;
            m_renderTargetView = m_swapChainRenderTargetView;
        }
        if (m_renderTargetView) {
            m_renderTargetView->AddRef();
        }
        if (!CreateDepthStencilResources()) {
            return false;
        }
        m_context->OMSetRenderTargets(1, &m_renderTargetView, m_depthStencilView);
        ApplyViewport();
        m_scenePresentDirty = false;
        return true;
    }

    void ResizeSwapChainBuffers()
    {
        if (!m_swapChain || m_renderWidth <= 0 || m_renderHeight <= 0) {
            return;
        }
        SafeRelease(m_depthStencilView);
        SafeRelease(m_depthStencilTexture);
        SafeRelease(m_renderTargetView);
        ReleaseSceneRenderTargetResources();
        SafeRelease(m_swapChainRenderTargetView);
        HRESULT hr = m_swapChain->ResizeBuffers(0,
            static_cast<UINT>(m_renderWidth),
            static_cast<UINT>(m_renderHeight),
            DXGI_FORMAT_UNKNOWN,
            0);
        if (FAILED(hr)) {
            DbgError("[Render] D3D11 swap-chain resize failed hr=0x%08X.\n", static_cast<unsigned int>(hr));
            return;
        }
        RefreshRenderTarget();
    }

    bool IsFxaaEnabled() const
    {
        return GetCachedGraphicsSettings().antiAliasing == AntiAliasingMode::FXAA;
    }

    bool IsSmaaEnabled() const
    {
        return GetCachedGraphicsSettings().antiAliasing == AntiAliasingMode::SMAA;
    }

    bool IsScenePostProcessEnabled() const
    {
        const AntiAliasingMode mode = GetCachedGraphicsSettings().antiAliasing;
        return mode == AntiAliasingMode::FXAA || mode == AntiAliasingMode::SMAA;
    }

    bool UsesOffscreenSceneTarget() const
    {
        return GraphicsSettingsUseOffscreenScene(RenderBackendType::Direct3D11);
    }

    bool SceneTargetsAreCurrent() const
    {
        int desiredWidth = m_renderWidth;
        int desiredHeight = m_renderHeight;
        const bool offscreen = UsesOffscreenSceneTarget();
        if (offscreen) {
            GetSceneRenderSize(m_renderWidth, m_renderHeight, &desiredWidth, &desiredHeight);
        }
        const bool haveScene = m_sceneTexture != nullptr;
        return offscreen == haveScene
            && m_depthWidth == desiredWidth
            && m_depthHeight == desiredHeight
            && (!offscreen || (m_sceneWidth == desiredWidth && m_sceneHeight == desiredHeight));
    }

    bool DrawPostProcessPass(ID3D11RenderTargetView* targetView, ID3D11ShaderResourceView* sourceView0,
        ID3D11ShaderResourceView* sourceView1, ID3D11PixelShader* pixelShader, int viewportWidth, int viewportHeight)
    {
        if (!m_context || !targetView || !sourceView0 || !m_postVertexShader || !pixelShader
            || !m_constantBuffer || !m_postSamplerState || !m_postBlendState
            || !m_postDepthStencilState || !m_postRasterizerState) {
            return false;
        }

        ID3D11ShaderResourceView* postViews[2] = { sourceView0, sourceView1 };
        const float blendFactor[4] = { 0.0f, 0.0f, 0.0f, 0.0f };

        m_context->OMSetRenderTargets(1, &targetView, nullptr);
        m_context->OMSetBlendState(m_postBlendState, blendFactor, 0xFFFFFFFFu);
        m_context->OMSetDepthStencilState(m_postDepthStencilState, 0);
        m_context->RSSetState(m_postRasterizerState);
        ApplyViewport(viewportWidth, viewportHeight);

        m_context->IASetInputLayout(nullptr);
        m_context->IASetVertexBuffers(0, 0, nullptr, nullptr, nullptr);
        m_context->IASetIndexBuffer(nullptr, DXGI_FORMAT_R16_UINT, 0);
        m_context->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
        m_context->VSSetShader(m_postVertexShader, nullptr, 0);
        m_context->PSSetShader(pixelShader, nullptr, 0);
        m_context->VSSetConstantBuffers(0, 1, &m_constantBuffer);
        m_context->PSSetConstantBuffers(0, 1, &m_constantBuffer);
        m_context->PSSetSamplers(0, 1, &m_postSamplerState);
        m_context->PSSetShaderResources(0, 2, postViews);
        m_context->Draw(3, 0);

        ID3D11ShaderResourceView* clearViews[2] = { nullptr, nullptr };
        m_context->PSSetShaderResources(0, 2, clearViews);
        return true;
    }

    void ReleaseSceneRenderTargetResources()
    {
        SafeRelease(m_smaaBlendWeightShaderResourceView);
        SafeRelease(m_smaaBlendWeightRenderTargetView);
        SafeRelease(m_smaaBlendWeightTexture);
        SafeRelease(m_smaaEdgeShaderResourceView);
        SafeRelease(m_smaaEdgeRenderTargetView);
        SafeRelease(m_smaaEdgeTexture);
        SafeRelease(m_sceneShaderResourceView);
        SafeRelease(m_sceneRenderTargetView);
        SafeRelease(m_sceneTexture);
    }

    bool CreateSceneRenderTargetResources()
    {
        if (!m_device) {
            return false;
        }

        int targetWidth = m_renderWidth;
        int targetHeight = m_renderHeight;
        if ((targetWidth <= 0 || targetHeight <= 0) && m_hwnd) {
            RECT clientRect{};
            GetClientRect(m_hwnd, &clientRect);
            targetWidth = (std::max)(1, static_cast<int>(clientRect.right - clientRect.left));
            targetHeight = (std::max)(1, static_cast<int>(clientRect.bottom - clientRect.top));
        }
        GetSceneRenderSize(targetWidth, targetHeight, &targetWidth, &targetHeight);
        if (targetWidth <= 0 || targetHeight <= 0) {
            return false;
        }
        m_sceneWidth = targetWidth;
        m_sceneHeight = targetHeight;

        D3D11_TEXTURE2D_DESC sceneDesc{};
        sceneDesc.Width = static_cast<UINT>(targetWidth);
        sceneDesc.Height = static_cast<UINT>(targetHeight);
        sceneDesc.MipLevels = 1;
        sceneDesc.ArraySize = 1;
        sceneDesc.Format = DXGI_FORMAT_B8G8R8A8_UNORM;
        sceneDesc.SampleDesc.Count = 1;
        sceneDesc.Usage = D3D11_USAGE_DEFAULT;
        sceneDesc.BindFlags = D3D11_BIND_RENDER_TARGET | D3D11_BIND_SHADER_RESOURCE;

        HRESULT hr = m_device->CreateTexture2D(&sceneDesc, nullptr, &m_sceneTexture);
        if (FAILED(hr) || !m_sceneTexture) {
            ReleaseSceneRenderTargetResources();
            return false;
        }

        hr = m_device->CreateRenderTargetView(m_sceneTexture, nullptr, &m_sceneRenderTargetView);
        if (FAILED(hr) || !m_sceneRenderTargetView) {
            ReleaseSceneRenderTargetResources();
            return false;
        }

        hr = m_device->CreateShaderResourceView(m_sceneTexture, nullptr, &m_sceneShaderResourceView);
        if (FAILED(hr) || !m_sceneShaderResourceView) {
            ReleaseSceneRenderTargetResources();
            return false;
        }

        if (IsSmaaEnabled()) {
            hr = m_device->CreateTexture2D(&sceneDesc, nullptr, &m_smaaEdgeTexture);
            if (FAILED(hr) || !m_smaaEdgeTexture) {
                ReleaseSceneRenderTargetResources();
                return false;
            }

            hr = m_device->CreateRenderTargetView(m_smaaEdgeTexture, nullptr, &m_smaaEdgeRenderTargetView);
            if (FAILED(hr) || !m_smaaEdgeRenderTargetView) {
                ReleaseSceneRenderTargetResources();
                return false;
            }

            hr = m_device->CreateShaderResourceView(m_smaaEdgeTexture, nullptr, &m_smaaEdgeShaderResourceView);
            if (FAILED(hr) || !m_smaaEdgeShaderResourceView) {
                ReleaseSceneRenderTargetResources();
                return false;
            }

            hr = m_device->CreateTexture2D(&sceneDesc, nullptr, &m_smaaBlendWeightTexture);
            if (FAILED(hr) || !m_smaaBlendWeightTexture) {
                ReleaseSceneRenderTargetResources();
                return false;
            }

            hr = m_device->CreateRenderTargetView(m_smaaBlendWeightTexture, nullptr, &m_smaaBlendWeightRenderTargetView);
            if (FAILED(hr) || !m_smaaBlendWeightRenderTargetView) {
                ReleaseSceneRenderTargetResources();
                return false;
            }

            hr = m_device->CreateShaderResourceView(m_smaaBlendWeightTexture, nullptr, &m_smaaBlendWeightShaderResourceView);
            if (FAILED(hr) || !m_smaaBlendWeightShaderResourceView) {
                ReleaseSceneRenderTargetResources();
                return false;
            }
        }

        return true;
    }

    bool EnsureScenePresentedToBackBuffer()
    {
        if (!UsesOffscreenSceneTarget() || !m_scenePresentDirty) {
            return true;
        }
        if (!m_context || !m_sceneShaderResourceView || !m_constantBuffer) {
            return false;
        }

        const int sceneWidth = (std::max)(1, m_sceneWidth);
        const int sceneHeight = (std::max)(1, m_sceneHeight);
        ModernDrawConstants constants{};
        constants.screenWidth = static_cast<float>(sceneWidth);
        constants.screenHeight = static_cast<float>(sceneHeight);
        if (!UploadBuffer(m_constantBuffer, &constants, sizeof(constants))) {
            return false;
        }

        if (IsSmaaEnabled()) {
            if (!m_swapChainRenderTargetView || !m_smaaEdgeRenderTargetView || !m_smaaEdgeShaderResourceView
                || !m_smaaBlendWeightRenderTargetView || !m_smaaBlendWeightShaderResourceView
                || !m_smaaEdgePixelShader || !m_smaaBlendWeightPixelShader || !m_smaaNeighborhoodPixelShader) {
                return false;
            }
            if (!DrawPostProcessPass(m_smaaEdgeRenderTargetView, m_sceneShaderResourceView, nullptr, m_smaaEdgePixelShader, sceneWidth, sceneHeight)) {
                return false;
            }
            if (!DrawPostProcessPass(m_smaaBlendWeightRenderTargetView, m_smaaEdgeShaderResourceView, nullptr, m_smaaBlendWeightPixelShader, sceneWidth, sceneHeight)) {
                return false;
            }
            if (!DrawPostProcessPass(m_swapChainRenderTargetView, m_sceneShaderResourceView, m_smaaBlendWeightShaderResourceView, m_smaaNeighborhoodPixelShader, m_renderWidth, m_renderHeight)) {
                return false;
            }
        } else {
            ID3D11PixelShader* presentShader = IsFxaaEnabled() ? m_fxaaPixelShader : m_copyPixelShader;
            if (!m_swapChainRenderTargetView || !presentShader) {
                return false;
            }
            if (!DrawPostProcessPass(m_swapChainRenderTargetView, m_sceneShaderResourceView, nullptr, presentShader, m_renderWidth, m_renderHeight)) {
                return false;
            }
        }

        m_context->OMSetRenderTargets(1, &m_renderTargetView, m_depthStencilView);
        ApplyViewport();
        m_scenePresentDirty = false;
        return true;
    }

    HWND m_hwnd;
    int m_renderWidth;
    int m_renderHeight;
    IDXGISwapChain* m_swapChain;
    ID3D11Device* m_device;
    ID3D11DeviceContext* m_context;
    ID3D11RenderTargetView* m_renderTargetView;
    ID3D11RenderTargetView* m_swapChainRenderTargetView;
    ID3D11Texture2D* m_sceneTexture;
    ID3D11RenderTargetView* m_sceneRenderTargetView;
    ID3D11ShaderResourceView* m_sceneShaderResourceView;
    ID3D11Texture2D* m_smaaEdgeTexture;
    ID3D11RenderTargetView* m_smaaEdgeRenderTargetView;
    ID3D11ShaderResourceView* m_smaaEdgeShaderResourceView;
    ID3D11Texture2D* m_smaaBlendWeightTexture;
    ID3D11RenderTargetView* m_smaaBlendWeightRenderTargetView;
    ID3D11ShaderResourceView* m_smaaBlendWeightShaderResourceView;
    ID3D11Texture2D* m_depthStencilTexture;
    ID3D11DepthStencilView* m_depthStencilView;
    ID3D11VertexShader* m_vertexShaderTl;
    ID3D11VertexShader* m_vertexShaderLm;
    ID3D11PixelShader* m_pixelShader;
    ID3D11VertexShader* m_postVertexShader;
    ID3D11PixelShader* m_fxaaPixelShader;
    ID3D11PixelShader* m_copyPixelShader = nullptr;
    ID3D11PixelShader* m_smaaEdgePixelShader;
    ID3D11PixelShader* m_smaaBlendWeightPixelShader;
    ID3D11PixelShader* m_smaaNeighborhoodPixelShader;
    ID3D11InputLayout* m_inputLayoutTl;
    ID3D11InputLayout* m_inputLayoutLm;
    ID3D11Buffer* m_constantBuffer;
    ID3D11Buffer* m_vertexBuffer;
    size_t m_vertexBufferSize;
    ID3D11Buffer* m_indexBuffer;
    size_t m_indexBufferSize;
    ID3D11SamplerState* m_samplerState;
    ID3D11SamplerState* m_postSamplerState;
    ID3D11BlendState* m_postBlendState;
    ID3D11DepthStencilState* m_postDepthStencilState;
    ID3D11RasterizerState* m_postRasterizerState;
    std::vector<unsigned short> m_fanIndices;
    ModernFixedFunctionState m_pipelineState;
    CTexture* m_boundTextures[2];
    std::vector<BlendStateEntry> m_blendStates;
    std::vector<DepthStateEntry> m_depthStates;
    std::vector<RasterizerStateEntry> m_rasterizerStates;
    std::vector<SamplerStateEntry> m_samplerStates;
    bool m_scenePresentDirty;
    int m_sceneWidth = 0;
    int m_sceneHeight = 0;
    int m_depthWidth = 0;
    int m_depthHeight = 0;
};
#else
class D3D11RenderDevice final : public UnsupportedModernRenderDevice {
public:
    D3D11RenderDevice()
        : UnsupportedModernRenderDevice(RenderBackendType::Direct3D11)
    {
    }
};
#endif

#if RO_HAS_NATIVE_D3D12
class D3D12RenderDevice final : public IRenderDevice {
public:
    static constexpr UINT kFrameCount = 2;
    static constexpr UINT kSrvSlotCount = 2;
    static constexpr UINT kSrvHeapCapacity = 65536;

    D3D12RenderDevice()
        : m_hwnd(nullptr), m_renderWidth(0), m_renderHeight(0),
          m_factory(nullptr), m_device(nullptr), m_commandQueue(nullptr), m_swapChain(nullptr),
                      m_rtvHeap(nullptr), m_dsvHeap(nullptr), m_srvHeap(nullptr), m_depthStencil(nullptr), m_postPipelineState(nullptr), m_smaaEdgePipelineState(nullptr), m_smaaBlendWeightPipelineState(nullptr), m_smaaNeighborhoodPipelineState(nullptr),
          m_commandAllocator(nullptr), m_commandList(nullptr), m_fence(nullptr),
          m_fenceEvent(nullptr), m_fenceValue(0), m_frameIndex(0), m_rtvDescriptorSize(0), m_srvDescriptorSize(0), m_srvHeapCursor(0),
          m_rootSignature(nullptr), m_clampRootSignature(nullptr),
                    m_vertexShaderTlBlob(nullptr), m_vertexShaderLmBlob(nullptr), m_pixelShaderBlob(nullptr), m_postVertexShaderBlob(nullptr), m_fxaaPixelShaderBlob(nullptr), m_smaaEdgePixelShaderBlob(nullptr), m_smaaBlendWeightPixelShaderBlob(nullptr), m_smaaNeighborhoodPixelShaderBlob(nullptr),
                    m_frameCommandsOpen(false), m_loggedSrvHeapExhausted(false), m_scenePresentDirty(false)
    {
        ResetModernFixedFunctionState(&m_pipelineState);
        m_boundTextures[0] = nullptr;
        m_boundTextures[1] = nullptr;
        for (UINT index = 0; index < kFrameCount; ++index) {
            m_renderTargets[index] = nullptr;
            m_sceneRenderTargets[index] = nullptr;
            m_smaaEdgeRenderTargets[index] = nullptr;
            m_smaaBlendWeightRenderTargets[index] = nullptr;
        }
    }

    RenderBackendType GetBackendType() const override
    {
        return RenderBackendType::Direct3D12;
    }

    bool GetQtUiRenderTargetInfo(QtUiRenderTargetInfo* outInfo) const override
    {
        if (outInfo) {
            *outInfo = MakeUnavailableQtUiRenderTargetInfo(RenderBackendType::Direct3D12, m_renderWidth, m_renderHeight);
            outInfo->graphicsDevice = m_device;
            outInfo->graphicsQueueOrContext = m_commandQueue;
            if (m_device) {
                const LUID luid = m_device->GetAdapterLuid();
                outInfo->adapterLuidLow = luid.LowPart;
                outInfo->adapterLuidHigh = luid.HighPart;
            }
            outInfo->minimumFeatureLevel = static_cast<uint32_t>(D3D_FEATURE_LEVEL_11_0);
            ID3D12Resource* colorTarget = UsesOffscreenSceneTarget() && m_frameIndex < kFrameCount
                ? m_sceneRenderTargets[m_frameIndex]
                : GetCurrentBackBuffer();
            outInfo->colorTarget = colorTarget;
            outInfo->colorTargetView = nullptr;
            if (colorTarget) {
                const D3D12_RESOURCE_DESC desc = colorTarget->GetDesc();
                outInfo->width = static_cast<unsigned int>(desc.Width);
                outInfo->height = desc.Height;
                outInfo->colorFormat = static_cast<uint32_t>(desc.Format);
                outInfo->targetSampleCount = desc.SampleDesc.Count > 0 ? desc.SampleDesc.Count : 1u;
                outInfo->colorTargetState = static_cast<uint32_t>(D3D12_RESOURCE_STATE_RENDER_TARGET);
                outInfo->available = m_device != nullptr
                    && m_commandQueue != nullptr
                    && colorTarget != nullptr;
            }
        }
        return outInfo && outInfo->available;
    }

    bool GetQtUiTextureTargetInfo(const CTexture* texture, QtUiRenderTargetInfo* outInfo) const override
    {
        if (outInfo) {
            *outInfo = MakeUnavailableQtUiRenderTargetInfo(RenderBackendType::Direct3D12, m_renderWidth, m_renderHeight);
            outInfo->graphicsDevice = m_device;
            outInfo->graphicsQueueOrContext = m_commandQueue;
            if (m_device) {
                const LUID luid = m_device->GetAdapterLuid();
                outInfo->adapterLuidLow = luid.LowPart;
                outInfo->adapterLuidHigh = luid.HighPart;
            }
            outInfo->minimumFeatureLevel = static_cast<uint32_t>(D3D_FEATURE_LEVEL_11_0);
            ID3D12Resource* textureObject = texture ? static_cast<ID3D12Resource*>(texture->m_backendTextureObject) : nullptr;
            if (textureObject) {
                const D3D12_RESOURCE_DESC desc = textureObject->GetDesc();
                outInfo->colorTarget = textureObject;
                outInfo->width = static_cast<unsigned int>(desc.Width);
                outInfo->height = desc.Height;
                outInfo->colorFormat = static_cast<uint32_t>(desc.Format);
                outInfo->targetSampleCount = desc.SampleDesc.Count > 0 ? desc.SampleDesc.Count : 1u;
                outInfo->colorTargetState = static_cast<uint32_t>(D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE);
                outInfo->available = m_device != nullptr
                    && m_commandQueue != nullptr
                    && textureObject != nullptr;
            }
        }
        return outInfo && outInfo->available;
    }

    bool Initialize(HWND hwnd, RenderBackendBootstrapResult* outResult) override
    {
        Shutdown();
        m_hwnd = hwnd;
        RefreshRenderSize();

        RenderBackendBootstrapResult result{};
        result.backend = RenderBackendType::Direct3D12;
        result.initHr = static_cast<int>(E_FAIL);

        if (!m_hwnd || m_renderWidth <= 0 || m_renderHeight <= 0) {
            result.initHr = static_cast<int>(E_INVALIDARG);
            if (outResult) {
                *outResult = result;
            }
            return false;
        }

        UINT dxgiFactoryFlags = 0;
        if (ShouldEnableD3D12DebugLayer()) {
            ID3D12Debug* debugController = nullptr;
            const HRESULT debugHr = D3D12GetDebugInterface(IID_PPV_ARGS(&debugController));
            if (SUCCEEDED(debugHr) && debugController) {
                debugController->EnableDebugLayer();
                dxgiFactoryFlags |= DXGI_CREATE_FACTORY_DEBUG;
                DbgLog("[Render] D3D12 debug layer enabled for development build.\n");
            } else {
                DbgLog("[Render] D3D12 debug layer unavailable hr=0x%08X.\n", static_cast<unsigned int>(debugHr));
            }
            SafeRelease(debugController);
        }

        HRESULT hr = CreateDXGIFactory2(dxgiFactoryFlags, IID_PPV_ARGS(&m_factory));
        if (FAILED(hr) || !m_factory) {
            result.initHr = static_cast<int>(hr);
            LogD3D12InitFailure("CreateDXGIFactory2", hr, m_renderWidth, m_renderHeight);
            Shutdown();
            if (outResult) {
                *outResult = result;
            }
            return false;
        }

        hr = D3D12CreateDevice(nullptr, D3D_FEATURE_LEVEL_11_0, IID_PPV_ARGS(&m_device));
        if (FAILED(hr) || !m_device) {
            IDXGIAdapter* warpAdapter = nullptr;
            if (SUCCEEDED(m_factory->EnumWarpAdapter(IID_PPV_ARGS(&warpAdapter))) && warpAdapter) {
                hr = D3D12CreateDevice(warpAdapter, D3D_FEATURE_LEVEL_11_0, IID_PPV_ARGS(&m_device));
            }
            SafeRelease(warpAdapter);
        }
        if (FAILED(hr) || !m_device) {
            result.initHr = static_cast<int>(hr);
            LogD3D12InitFailure("D3D12CreateDevice", hr, m_renderWidth, m_renderHeight);
            Shutdown();
            if (outResult) {
                *outResult = result;
            }
            return false;
        }

        D3D12_COMMAND_QUEUE_DESC queueDesc{};
        queueDesc.Type = D3D12_COMMAND_LIST_TYPE_DIRECT;
        hr = m_device->CreateCommandQueue(&queueDesc, IID_PPV_ARGS(&m_commandQueue));
        if (FAILED(hr) || !m_commandQueue) {
            result.initHr = static_cast<int>(hr);
            LogD3D12InitFailure("CreateCommandQueue", hr, m_renderWidth, m_renderHeight);
            Shutdown();
            if (outResult) {
                *outResult = result;
            }
            return false;
        }

        DXGI_SWAP_CHAIN_DESC1 swapChainDesc{};
        swapChainDesc.BufferCount = kFrameCount;
        swapChainDesc.Width = static_cast<UINT>(m_renderWidth);
        swapChainDesc.Height = static_cast<UINT>(m_renderHeight);
        swapChainDesc.Format = DXGI_FORMAT_B8G8R8A8_UNORM;
        swapChainDesc.BufferUsage = DXGI_USAGE_RENDER_TARGET_OUTPUT;
        swapChainDesc.SampleDesc.Count = 1;
        swapChainDesc.SwapEffect = DXGI_SWAP_EFFECT_FLIP_DISCARD;
        swapChainDesc.Scaling = DXGI_SCALING_STRETCH;
        swapChainDesc.AlphaMode = DXGI_ALPHA_MODE_IGNORE;

        IDXGISwapChain1* swapChain = nullptr;
        hr = m_factory->CreateSwapChainForHwnd(m_commandQueue, m_hwnd, &swapChainDesc, nullptr, nullptr, &swapChain);
        if (SUCCEEDED(hr) && swapChain) {
            hr = swapChain->QueryInterface(IID_PPV_ARGS(&m_swapChain));
        }
        SafeRelease(swapChain);
        if (FAILED(hr) || !m_swapChain) {
            result.initHr = static_cast<int>(hr);
            LogD3D12InitFailure("CreateSwapChainForHwnd", hr, m_renderWidth, m_renderHeight);
            Shutdown();
            if (outResult) {
                *outResult = result;
            }
            return false;
        }

        m_factory->MakeWindowAssociation(m_hwnd, DXGI_MWA_NO_ALT_ENTER);
        m_frameIndex = m_swapChain->GetCurrentBackBufferIndex();

        D3D12_DESCRIPTOR_HEAP_DESC rtvHeapDesc{};
        rtvHeapDesc.NumDescriptors = kFrameCount * 4;
        rtvHeapDesc.Type = D3D12_DESCRIPTOR_HEAP_TYPE_RTV;
        hr = m_device->CreateDescriptorHeap(&rtvHeapDesc, IID_PPV_ARGS(&m_rtvHeap));
        if (FAILED(hr) || !m_rtvHeap) {
            result.initHr = static_cast<int>(hr);
            LogD3D12InitFailure("CreateDescriptorHeap(RTV)", hr, m_renderWidth, m_renderHeight);
            Shutdown();
            if (outResult) {
                *outResult = result;
            }
            return false;
        }
        m_rtvDescriptorSize = m_device->GetDescriptorHandleIncrementSize(D3D12_DESCRIPTOR_HEAP_TYPE_RTV);

        D3D12_DESCRIPTOR_HEAP_DESC dsvHeapDesc{};
        dsvHeapDesc.NumDescriptors = 1;
        dsvHeapDesc.Type = D3D12_DESCRIPTOR_HEAP_TYPE_DSV;
        hr = m_device->CreateDescriptorHeap(&dsvHeapDesc, IID_PPV_ARGS(&m_dsvHeap));
        if (FAILED(hr) || !m_dsvHeap) {
            result.initHr = static_cast<int>(hr);
            LogD3D12InitFailure("CreateDescriptorHeap(DSV)", hr, m_renderWidth, m_renderHeight);
            Shutdown();
            if (outResult) {
                *outResult = result;
            }
            return false;
        }

        D3D12_DESCRIPTOR_HEAP_DESC srvHeapDesc{};
        srvHeapDesc.NumDescriptors = kSrvHeapCapacity;
        srvHeapDesc.Type = D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV;
        srvHeapDesc.Flags = D3D12_DESCRIPTOR_HEAP_FLAG_SHADER_VISIBLE;
        hr = m_device->CreateDescriptorHeap(&srvHeapDesc, IID_PPV_ARGS(&m_srvHeap));
        if (FAILED(hr) || !m_srvHeap) {
            result.initHr = static_cast<int>(hr);
            LogD3D12InitFailure("CreateDescriptorHeap(SRV)", hr, m_renderWidth, m_renderHeight);
            Shutdown();
            if (outResult) {
                *outResult = result;
            }
            return false;
        }
        m_srvDescriptorSize = m_device->GetDescriptorHandleIncrementSize(D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV);

        hr = m_device->CreateCommandAllocator(D3D12_COMMAND_LIST_TYPE_DIRECT, IID_PPV_ARGS(&m_commandAllocator));
        if (FAILED(hr) || !m_commandAllocator) {
            result.initHr = static_cast<int>(hr);
            LogD3D12InitFailure("CreateCommandAllocator", hr, m_renderWidth, m_renderHeight);
            Shutdown();
            if (outResult) {
                *outResult = result;
            }
            return false;
        }

        hr = m_device->CreateCommandList(0, D3D12_COMMAND_LIST_TYPE_DIRECT, m_commandAllocator, nullptr, IID_PPV_ARGS(&m_commandList));
        if (FAILED(hr) || !m_commandList) {
            result.initHr = static_cast<int>(hr);
            LogD3D12InitFailure("CreateCommandList", hr, m_renderWidth, m_renderHeight);
            Shutdown();
            if (outResult) {
                *outResult = result;
            }
            return false;
        }
        m_commandList->Close();

        hr = m_device->CreateFence(0, D3D12_FENCE_FLAG_NONE, IID_PPV_ARGS(&m_fence));
        if (FAILED(hr) || !m_fence) {
            result.initHr = static_cast<int>(hr);
            LogD3D12InitFailure("CreateFence", hr, m_renderWidth, m_renderHeight);
            Shutdown();
            if (outResult) {
                *outResult = result;
            }
            return false;
        }

        m_fenceEvent = CreateEventA(nullptr, FALSE, FALSE, nullptr);
        if (!m_fenceEvent) {
            result.initHr = static_cast<int>(HRESULT_FROM_WIN32(GetLastError()));
            LogD3D12InitFailure("CreateEventA", static_cast<HRESULT>(result.initHr), m_renderWidth, m_renderHeight);
            Shutdown();
            if (outResult) {
                *outResult = result;
            }
            return false;
        }

        if (!CreatePipelineResources()) {
            result.initHr = static_cast<int>(E_FAIL);
            LogD3D12InitFailure("CreatePipelineResources", E_FAIL, m_renderWidth, m_renderHeight);
            Shutdown();
            if (outResult) {
                *outResult = result;
            }
            return false;
        }

        if (!RefreshRenderTargets() || !CreateDepthStencilResources()) {
            result.initHr = static_cast<int>(E_FAIL);
            LogD3D12InitFailure("RefreshRenderTargets/CreateDepthStencilResources", E_FAIL, m_renderWidth, m_renderHeight);
            Shutdown();
            if (outResult) {
                *outResult = result;
            }
            return false;
        }

        if (outResult) {
            result.initHr = static_cast<int>(S_OK);
            *outResult = result;
        }

        DbgLog("[Render] Initialized backend '%s' with %ux%u swap-chain buffers.\n",
            GetRenderBackendName(RenderBackendType::Direct3D12),
            static_cast<unsigned int>(m_renderWidth),
            static_cast<unsigned int>(m_renderHeight));
        return true;
    }

    void Shutdown() override
    {
        WaitForGpu();
        ReleaseSwapChainResources();
        ReleasePendingUploadBuffers();
        ReleaseCachedStates();
        ReleaseUploadPages(m_indexUploadPages);
        ReleaseUploadPages(m_vertexUploadPages);
        ReleaseUploadPages(m_constantUploadPages);
        SafeRelease(m_smaaNeighborhoodPipelineState);
        SafeRelease(m_smaaBlendWeightPipelineState);
        SafeRelease(m_smaaEdgePipelineState);
        SafeRelease(m_copyPipelineState);
        SafeRelease(m_postPipelineState);
        SafeRelease(m_copyPixelShaderBlob);
        SafeRelease(m_smaaNeighborhoodPixelShaderBlob);
        SafeRelease(m_smaaBlendWeightPixelShaderBlob);
        SafeRelease(m_smaaEdgePixelShaderBlob);
        SafeRelease(m_fxaaPixelShaderBlob);
        SafeRelease(m_postVertexShaderBlob);
        SafeRelease(m_pixelShaderBlob);
        SafeRelease(m_vertexShaderLmBlob);
        SafeRelease(m_vertexShaderTlBlob);
        SafeRelease(m_clampRootSignature);
        SafeRelease(m_rootSignature);
        SafeRelease(m_commandList);
        SafeRelease(m_commandAllocator);
        SafeRelease(m_fence);
        if (m_fenceEvent) {
            CloseHandle(m_fenceEvent);
            m_fenceEvent = nullptr;
        }
        SafeRelease(m_dsvHeap);
        SafeRelease(m_srvHeap);
        SafeRelease(m_rtvHeap);
        SafeRelease(m_swapChain);
        SafeRelease(m_commandQueue);
        SafeRelease(m_device);
        SafeRelease(m_factory);
        m_hwnd = nullptr;
        m_renderWidth = 0;
        m_renderHeight = 0;
        m_fenceValue = 0;
        m_frameIndex = 0;
        m_rtvDescriptorSize = 0;
        m_srvDescriptorSize = 0;
        m_frameCommandsOpen = false;
        ResetModernFixedFunctionState(&m_pipelineState);
        m_boundTextures[0] = nullptr;
        m_boundTextures[1] = nullptr;
        m_scenePresentDirty = false;
    }

    void RefreshRenderSize() override
    {
        if (!m_hwnd) {
            m_renderWidth = 0;
            m_renderHeight = 0;
            return;
        }

        RECT clientRect{};
        GetClientRect(m_hwnd, &clientRect);
        const int newWidth = (std::max)(1, static_cast<int>(clientRect.right - clientRect.left));
        const int newHeight = (std::max)(1, static_cast<int>(clientRect.bottom - clientRect.top));
        if (newWidth != m_renderWidth || newHeight != m_renderHeight) {
            m_renderWidth = newWidth;
            m_renderHeight = newHeight;
            ResizeSwapChainBuffers();
        }
    }

    int GetRenderWidth() const override { return m_renderWidth; }
    int GetRenderHeight() const override { return m_renderHeight; }
    HWND GetWindowHandle() const override { return m_hwnd; }
    IDirect3DDevice7* GetLegacyDevice() const override { return nullptr; }
    int ClearColor(unsigned int color) override
    {
        if (!EnsureFrameCommandsStarted()) {
            return -1;
        }

        const float clearColor[4] = {
            static_cast<float>((color >> 16) & 0xFFu) / 255.0f,
            static_cast<float>((color >> 8) & 0xFFu) / 255.0f,
            static_cast<float>(color & 0xFFu) / 255.0f,
            static_cast<float>((color >> 24) & 0xFFu) / 255.0f,
        };
        const D3D12_CPU_DESCRIPTOR_HANDLE rtvHandle = UsesOffscreenSceneTarget() ? GetCurrentSceneRtvHandle() : GetCurrentRtvHandle();
        m_commandList->ClearRenderTargetView(rtvHandle, clearColor, 0, nullptr);
        m_scenePresentDirty = UsesOffscreenSceneTarget();
        return 0;
    }
    int ClearDepth() override
    {
        if (!EnsureFrameCommandsStarted() || !m_depthStencil || !m_dsvHeap) {
            return -1;
        }

        m_commandList->ClearDepthStencilView(GetDsvHandle(), D3D12_CLEAR_FLAG_DEPTH, 1.0f, 0, 0, nullptr);
        if (UsesOffscreenSceneTarget()) {
            m_scenePresentDirty = true;
        }
        return 0;
    }
    int Present(bool vertSync) override
    {
        if (!m_swapChain || !m_commandQueue) {
            return -1;
        }

        if (!EnsureScenePresentedToBackBuffer()) {
            return -1;
        }

        if (m_frameCommandsOpen) {
            const D3D12_RESOURCE_BARRIER barrier = TransitionBarrier(
                GetCurrentBackBuffer(),
                D3D12_RESOURCE_STATE_RENDER_TARGET,
                D3D12_RESOURCE_STATE_PRESENT);
            m_commandList->ResourceBarrier(1, &barrier);
            if (FAILED(m_commandList->Close())) {
                return -1;
            }
            ID3D12CommandList* commandLists[] = { m_commandList };
            m_commandQueue->ExecuteCommandLists(1, commandLists);
            m_frameCommandsOpen = false;
        }

        const HRESULT presentHr = m_swapChain->Present(vertSync ? 1 : 0, 0);
        if (FAILED(presentHr)) {
            LogD3D12PresentFailure(m_device, presentHr, vertSync);
            return static_cast<int>(presentHr);
        }

        WaitForGpu();
        m_frameIndex = m_swapChain->GetCurrentBackBufferIndex();
        return static_cast<int>(presentHr);
    }
    bool UpdateBackBufferFromMemory(const void* bgraPixels, int width, int height, int pitch) override
    {
        if (!bgraPixels || width <= 0 || height <= 0 || pitch <= 0 || !m_device || !m_swapChain) {
            return false;
        }
        if (width != m_renderWidth || height != m_renderHeight) {
            return false;
        }
        if (!EnsureFrameCommandsStarted()) {
            return false;
        }

        const UINT uploadRowPitch = AlignTo(static_cast<UINT>(width * static_cast<int>(sizeof(unsigned int))), D3D12_TEXTURE_DATA_PITCH_ALIGNMENT);
        const UINT uploadBufferSize = uploadRowPitch * static_cast<UINT>(height);

        D3D12_HEAP_PROPERTIES heapProps{};
        heapProps.Type = D3D12_HEAP_TYPE_UPLOAD;

        D3D12_RESOURCE_DESC uploadDesc{};
        uploadDesc.Dimension = D3D12_RESOURCE_DIMENSION_BUFFER;
        uploadDesc.Width = uploadBufferSize;
        uploadDesc.Height = 1;
        uploadDesc.DepthOrArraySize = 1;
        uploadDesc.MipLevels = 1;
        uploadDesc.SampleDesc.Count = 1;
        uploadDesc.Layout = D3D12_TEXTURE_LAYOUT_ROW_MAJOR;

        ID3D12Resource* uploadBuffer = nullptr;
        HRESULT hr = m_device->CreateCommittedResource(
            &heapProps,
            D3D12_HEAP_FLAG_NONE,
            &uploadDesc,
            D3D12_RESOURCE_STATE_GENERIC_READ,
            nullptr,
            IID_PPV_ARGS(&uploadBuffer));
        if (FAILED(hr) || !uploadBuffer) {
            SafeRelease(uploadBuffer);
            return false;
        }

        void* mapped = nullptr;
        D3D12_RANGE readRange{};
        hr = uploadBuffer->Map(0, &readRange, &mapped);
        if (FAILED(hr) || !mapped) {
            SafeRelease(uploadBuffer);
            return false;
        }

        unsigned char* dstBytes = static_cast<unsigned char*>(mapped);
        for (int row = 0; row < height; ++row) {
            const unsigned char* srcBytes = static_cast<const unsigned char*>(bgraPixels) + static_cast<size_t>(row) * static_cast<size_t>(pitch);
            std::memcpy(dstBytes + static_cast<size_t>(row) * uploadRowPitch, srcBytes, static_cast<size_t>(width) * sizeof(unsigned int));
        }
        D3D12_RANGE writtenRange{ 0, uploadBufferSize };
        uploadBuffer->Unmap(0, &writtenRange);

        D3D12_TEXTURE_COPY_LOCATION srcLocation{};
        srcLocation.pResource = uploadBuffer;
        srcLocation.Type = D3D12_TEXTURE_COPY_TYPE_PLACED_FOOTPRINT;
        srcLocation.PlacedFootprint.Offset = 0;
        srcLocation.PlacedFootprint.Footprint.Format = DXGI_FORMAT_B8G8R8A8_UNORM;
        srcLocation.PlacedFootprint.Footprint.Width = static_cast<UINT>(width);
        srcLocation.PlacedFootprint.Footprint.Height = static_cast<UINT>(height);
        srcLocation.PlacedFootprint.Footprint.Depth = 1;
        srcLocation.PlacedFootprint.Footprint.RowPitch = uploadRowPitch;

        D3D12_TEXTURE_COPY_LOCATION dstLocation{};
        dstLocation.pResource = GetCurrentBackBuffer();
        dstLocation.Type = D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX;
        dstLocation.SubresourceIndex = 0;

        const D3D12_RESOURCE_BARRIER toCopy = TransitionBarrier(
            GetCurrentBackBuffer(),
            D3D12_RESOURCE_STATE_RENDER_TARGET,
            D3D12_RESOURCE_STATE_COPY_DEST);
        m_commandList->ResourceBarrier(1, &toCopy);
        m_commandList->CopyTextureRegion(&dstLocation, 0, 0, 0, &srcLocation, nullptr);
        const D3D12_RESOURCE_BARRIER toRender = TransitionBarrier(
            GetCurrentBackBuffer(),
            D3D12_RESOURCE_STATE_COPY_DEST,
            D3D12_RESOURCE_STATE_RENDER_TARGET);
        m_commandList->ResourceBarrier(1, &toRender);

        const D3D12_CPU_DESCRIPTOR_HANDLE rtvHandle = GetCurrentRtvHandle();
        const D3D12_CPU_DESCRIPTOR_HANDLE dsvHandle = GetDsvHandle();
        m_commandList->OMSetRenderTargets(1, &rtvHandle, FALSE, m_depthStencil ? &dsvHandle : nullptr);
        ApplyViewportAndScissor();

        m_pendingUploadBuffers.push_back(uploadBuffer);
        m_scenePresentDirty = false;
        return true;
    }
    bool BeginScene() override { return EnsureFrameCommandsStarted(); }
    bool PrepareOverlayPass() override { return true; }
    void EndScene() override {}
    void SetTransform(D3DTRANSFORMSTATETYPE state, const D3DMATRIX* matrix) override { (void)state; (void)matrix; }
    void SetRenderState(D3DRENDERSTATETYPE state, DWORD value) override
    {
        ApplyModernRenderState(&m_pipelineState, state, value);
    }
    void SetTextureStageState(DWORD stage, D3DTEXTURESTAGESTATETYPE type, DWORD value) override
    {
        ApplyModernTextureStageState(&m_pipelineState, stage, type, value);
    }
    void BindTexture(DWORD stage, CTexture* texture) override
    {
        if (stage < kSrvSlotCount) {
            m_boundTextures[stage] = texture;
        }
    }
    void DrawPrimitive(D3DPRIMITIVETYPE primitiveType, DWORD vertexFormat, const void* vertices, DWORD vertexCount, DWORD flags) override
    {
        (void)flags;
        DrawTransformedPrimitive(primitiveType, vertexFormat, vertices, vertexCount, nullptr, 0);
    }
    void DrawIndexedPrimitive(D3DPRIMITIVETYPE primitiveType, DWORD vertexFormat,
        const void* vertices, DWORD vertexCount, const unsigned short* indices,
        DWORD indexCount, DWORD flags) override
    {
        (void)flags;
        DrawTransformedPrimitive(primitiveType, vertexFormat, vertices, vertexCount, indices, indexCount);
    }
    void AdjustTextureSize(unsigned int* width, unsigned int* height) override
    {
        (void)width;
        (void)height;
    }
    void ReleaseTextureResource(CTexture* texture) override { ReleaseTextureMembers(texture); }
    bool CreateTextureResource(CTexture* texture, unsigned int requestedWidth, unsigned int requestedHeight,
        int pixelFormat, unsigned int* outSurfaceWidth, unsigned int* outSurfaceHeight) override
    {
        (void)pixelFormat;
        if (!texture || !m_device) {
            return false;
        }

        ReleaseTextureMembers(texture);
        unsigned int surfaceWidth = requestedWidth;
        unsigned int surfaceHeight = requestedHeight;
        AdjustTextureSize(&surfaceWidth, &surfaceHeight);

        D3D12_RESOURCE_DESC textureDesc{};
        textureDesc.Dimension = D3D12_RESOURCE_DIMENSION_TEXTURE2D;
        textureDesc.Width = static_cast<UINT64>((std::max)(1u, surfaceWidth));
        textureDesc.Height = static_cast<UINT>((std::max)(1u, surfaceHeight));
        textureDesc.DepthOrArraySize = 1;
        textureDesc.MipLevels = 1;
        textureDesc.Format = DXGI_FORMAT_B8G8R8A8_UNORM;
        textureDesc.SampleDesc.Count = 1;
        textureDesc.Layout = D3D12_TEXTURE_LAYOUT_UNKNOWN;
        textureDesc.Flags = D3D12_RESOURCE_FLAG_ALLOW_RENDER_TARGET;

        D3D12_HEAP_PROPERTIES heapProps{};
        heapProps.Type = D3D12_HEAP_TYPE_DEFAULT;

        ID3D12Resource* textureObject = nullptr;
        HRESULT hr = m_device->CreateCommittedResource(
            &heapProps,
            D3D12_HEAP_FLAG_NONE,
            &textureDesc,
            D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE,
            nullptr,
            IID_PPV_ARGS(&textureObject));
        if (FAILED(hr) || !textureObject) {
            SafeRelease(textureObject);
            return false;
        }

        D3D12_DESCRIPTOR_HEAP_DESC descriptorHeapDesc{};
        descriptorHeapDesc.NumDescriptors = 1;
        descriptorHeapDesc.Type = D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV;
        ID3D12DescriptorHeap* descriptorHeap = nullptr;
        hr = m_device->CreateDescriptorHeap(&descriptorHeapDesc, IID_PPV_ARGS(&descriptorHeap));
        if (FAILED(hr) || !descriptorHeap) {
            SafeRelease(descriptorHeap);
            SafeRelease(textureObject);
            return false;
        }

        D3D12_SHADER_RESOURCE_VIEW_DESC srvDesc{};
        srvDesc.Shader4ComponentMapping = D3D12_DEFAULT_SHADER_4_COMPONENT_MAPPING;
        srvDesc.Format = textureDesc.Format;
        srvDesc.ViewDimension = D3D12_SRV_DIMENSION_TEXTURE2D;
        srvDesc.Texture2D.MipLevels = 1;
        m_device->CreateShaderResourceView(textureObject, &srvDesc, descriptorHeap->GetCPUDescriptorHandleForHeapStart());

        texture->m_backendTextureObject = textureObject;
        texture->m_backendTextureView = descriptorHeap;
        if (outSurfaceWidth) {
            *outSurfaceWidth = static_cast<unsigned int>(textureDesc.Width);
        }
        if (outSurfaceHeight) {
            *outSurfaceHeight = textureDesc.Height;
        }
        return true;
    }
    bool UpdateTextureResource(CTexture* texture, int x, int y, int w, int h,
        const unsigned int* data, bool skipColorKey, int pitch) override
    {
        if (!texture || !texture->m_backendTextureObject || !data || w <= 0 || h <= 0 || !m_device) {
            return false;
        }
        if (!EnsureFrameCommandsStarted()) {
            return false;
        }

        ID3D12Resource* textureObject = static_cast<ID3D12Resource*>(texture->m_backendTextureObject);
        const UINT srcPitch = static_cast<UINT>(pitch > 0 ? pitch : w * static_cast<int>(sizeof(unsigned int)));
        const UINT uploadRowPitch = AlignTo(static_cast<UINT>(w * static_cast<int>(sizeof(unsigned int))), D3D12_TEXTURE_DATA_PITCH_ALIGNMENT);
        const UINT uploadBufferSize = uploadRowPitch * static_cast<UINT>(h);

        std::vector<unsigned int> uploadPixels(static_cast<size_t>(w) * static_cast<size_t>(h));
        for (int row = 0; row < h; ++row) {
            const unsigned int* srcRow = reinterpret_cast<const unsigned int*>(reinterpret_cast<const unsigned char*>(data) + static_cast<size_t>(row) * srcPitch);
            unsigned int* dstRow = uploadPixels.data() + static_cast<size_t>(row) * static_cast<size_t>(w);
            for (int col = 0; col < w; ++col) {
                unsigned int pixel = srcRow[col];
                if (!skipColorKey && (pixel & 0x00FFFFFFu) == 0x00FF00FFu) {
                    pixel = 0x00000000u;
                }
                dstRow[col] = pixel;
            }
        }

        D3D12_HEAP_PROPERTIES heapProps{};
        heapProps.Type = D3D12_HEAP_TYPE_UPLOAD;

        D3D12_RESOURCE_DESC uploadDesc{};
        uploadDesc.Dimension = D3D12_RESOURCE_DIMENSION_BUFFER;
        uploadDesc.Width = uploadBufferSize;
        uploadDesc.Height = 1;
        uploadDesc.DepthOrArraySize = 1;
        uploadDesc.MipLevels = 1;
        uploadDesc.SampleDesc.Count = 1;
        uploadDesc.Layout = D3D12_TEXTURE_LAYOUT_ROW_MAJOR;

        ID3D12Resource* uploadBuffer = nullptr;
        HRESULT hr = m_device->CreateCommittedResource(
            &heapProps,
            D3D12_HEAP_FLAG_NONE,
            &uploadDesc,
            D3D12_RESOURCE_STATE_GENERIC_READ,
            nullptr,
            IID_PPV_ARGS(&uploadBuffer));
        if (FAILED(hr) || !uploadBuffer) {
            SafeRelease(uploadBuffer);
            return false;
        }

        void* mapped = nullptr;
        D3D12_RANGE readRange{};
        hr = uploadBuffer->Map(0, &readRange, &mapped);
        if (FAILED(hr) || !mapped) {
            SafeRelease(uploadBuffer);
            return false;
        }

        unsigned char* dstBytes = static_cast<unsigned char*>(mapped);
        for (int row = 0; row < h; ++row) {
            const unsigned char* srcBytes = reinterpret_cast<const unsigned char*>(uploadPixels.data() + static_cast<size_t>(row) * static_cast<size_t>(w));
            std::memcpy(dstBytes + static_cast<size_t>(row) * uploadRowPitch, srcBytes, static_cast<size_t>(w) * sizeof(unsigned int));
        }
        D3D12_RANGE writtenRange{ 0, uploadBufferSize };
        uploadBuffer->Unmap(0, &writtenRange);

        D3D12_TEXTURE_COPY_LOCATION srcLocation{};
        srcLocation.pResource = uploadBuffer;
        srcLocation.Type = D3D12_TEXTURE_COPY_TYPE_PLACED_FOOTPRINT;
        srcLocation.PlacedFootprint.Offset = 0;
        srcLocation.PlacedFootprint.Footprint.Format = DXGI_FORMAT_B8G8R8A8_UNORM;
        srcLocation.PlacedFootprint.Footprint.Width = static_cast<UINT>(w);
        srcLocation.PlacedFootprint.Footprint.Height = static_cast<UINT>(h);
        srcLocation.PlacedFootprint.Footprint.Depth = 1;
        srcLocation.PlacedFootprint.Footprint.RowPitch = uploadRowPitch;

        D3D12_TEXTURE_COPY_LOCATION dstLocation{};
        dstLocation.pResource = textureObject;
        dstLocation.Type = D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX;
        dstLocation.SubresourceIndex = 0;

        const D3D12_RESOURCE_BARRIER toCopy = TransitionBarrier(
            textureObject,
            D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE,
            D3D12_RESOURCE_STATE_COPY_DEST);
        m_commandList->ResourceBarrier(1, &toCopy);
        m_commandList->CopyTextureRegion(&dstLocation, static_cast<UINT>(x), static_cast<UINT>(y), 0, &srcLocation, nullptr);
        const D3D12_RESOURCE_BARRIER toShader = TransitionBarrier(
            textureObject,
            D3D12_RESOURCE_STATE_COPY_DEST,
            D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE);
        m_commandList->ResourceBarrier(1, &toShader);

        if (texture->m_backendTextureUpload) {
            texture->m_backendTextureUpload->Release();
        }
        texture->m_backendTextureUpload = uploadBuffer;
        uploadBuffer->AddRef();
        m_pendingUploadBuffers.push_back(uploadBuffer);
        return true;
    }

private:
    struct PipelineStateEntry {
        bool isLightmap;
        bool clampAddress;
        D3D12_PRIMITIVE_TOPOLOGY_TYPE topologyType;
        D3D12_BLEND_DESC blendDesc;
        D3D12_DEPTH_STENCIL_DESC depthStencilDesc;
        D3D12_RASTERIZER_DESC rasterizerDesc;
        ID3D12PipelineState* state;
    };

    D3D12_RESOURCE_BARRIER TransitionBarrier(ID3D12Resource* resource, D3D12_RESOURCE_STATES beforeState, D3D12_RESOURCE_STATES afterState) const
    {
        D3D12_RESOURCE_BARRIER barrier{};
        barrier.Type = D3D12_RESOURCE_BARRIER_TYPE_TRANSITION;
        barrier.Transition.pResource = resource;
        barrier.Transition.StateBefore = beforeState;
        barrier.Transition.StateAfter = afterState;
        barrier.Transition.Subresource = D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES;
        return barrier;
    }

    D3D12_CPU_DESCRIPTOR_HANDLE GetCurrentRtvHandle() const
    {
        D3D12_CPU_DESCRIPTOR_HANDLE handle = m_rtvHeap->GetCPUDescriptorHandleForHeapStart();
        handle.ptr += static_cast<SIZE_T>(m_frameIndex) * static_cast<SIZE_T>(m_rtvDescriptorSize);
        return handle;
    }

    D3D12_CPU_DESCRIPTOR_HANDLE GetDsvHandle() const
    {
        return m_dsvHeap->GetCPUDescriptorHandleForHeapStart();
    }

    D3D12_CPU_DESCRIPTOR_HANDLE GetSrvCpuHandle(UINT index) const
    {
        D3D12_CPU_DESCRIPTOR_HANDLE handle = m_srvHeap->GetCPUDescriptorHandleForHeapStart();
        handle.ptr += static_cast<SIZE_T>(index) * static_cast<SIZE_T>(m_srvDescriptorSize);
        return handle;
    }

    D3D12_GPU_DESCRIPTOR_HANDLE GetSrvGpuHandle(UINT index) const
    {
        D3D12_GPU_DESCRIPTOR_HANDLE handle = m_srvHeap->GetGPUDescriptorHandleForHeapStart();
        handle.ptr += static_cast<UINT64>(index) * static_cast<UINT64>(m_srvDescriptorSize);
        return handle;
    }

    ID3D12Resource* GetCurrentBackBuffer() const
    {
        return m_frameIndex < kFrameCount ? m_renderTargets[m_frameIndex] : nullptr;
    }

    bool RefreshRenderTargets()
    {
        if (!m_device || !m_swapChain || !m_rtvHeap) {
            return false;
        }

        for (UINT index = 0; index < kFrameCount; ++index) {
            SafeRelease(m_renderTargets[index]);
            SafeRelease(m_sceneRenderTargets[index]);
            SafeRelease(m_smaaEdgeRenderTargets[index]);
            SafeRelease(m_smaaBlendWeightRenderTargets[index]);
        }

        D3D12_CPU_DESCRIPTOR_HANDLE handle = m_rtvHeap->GetCPUDescriptorHandleForHeapStart();
        for (UINT index = 0; index < kFrameCount; ++index) {
            HRESULT hr = m_swapChain->GetBuffer(index, IID_PPV_ARGS(&m_renderTargets[index]));
            if (FAILED(hr) || !m_renderTargets[index]) {
                return false;
            }
            m_device->CreateRenderTargetView(m_renderTargets[index], nullptr, handle);
            handle.ptr += static_cast<SIZE_T>(m_rtvDescriptorSize);
        }

        if (UsesOffscreenSceneTarget()) {
            if (!CreateSceneRenderTargets()) {
                return false;
            }
        } else {
            m_sceneWidth = m_renderWidth;
            m_sceneHeight = m_renderHeight;
        }

        m_frameIndex = m_swapChain->GetCurrentBackBufferIndex();
        m_scenePresentDirty = false;
        return true;
    }

    bool CreatePipelineResources()
    {
        if (!m_device || !m_srvHeap) {
            return false;
        }

        const char* shaderSource = GetModernRenderShaderSource();
        if (!CompileShaderBlob(shaderSource, "VSMainTL", "vs_5_0", &m_vertexShaderTlBlob)
            || !CompileShaderBlob(shaderSource, "VSMainLM", "vs_5_0", &m_vertexShaderLmBlob)
            || !CompileShaderBlob(shaderSource, "PSMain", "ps_5_0", &m_pixelShaderBlob)
            || !CompileShaderBlob(shaderSource, "VSMainPost", "vs_5_0", &m_postVertexShaderBlob)
            || !CompilePostProcessShaderBlob(shaderSource, kCompiledPostProcessAntiAliasingMode, "ps_5_0", &m_fxaaPixelShaderBlob)
            || !CompilePostProcessShaderBlob(shaderSource, AntiAliasingMode::SMAA, "ps_5_0", &m_smaaEdgePixelShaderBlob)
            || !CompileShaderBlob(shaderSource, "PSMainSMAABlendWeight", "ps_5_0", &m_smaaBlendWeightPixelShaderBlob)
            || !CompileShaderBlob(shaderSource, "PSMainSMAANeighborhood", "ps_5_0", &m_smaaNeighborhoodPixelShaderBlob)
            || !CompileShaderBlob(shaderSource, "PSMainCopy", "ps_5_0", &m_copyPixelShaderBlob)) {
            return false;
        }

        D3D12_DESCRIPTOR_RANGE srvRange{};
        srvRange.RangeType = D3D12_DESCRIPTOR_RANGE_TYPE_SRV;
        srvRange.NumDescriptors = kSrvSlotCount;
        srvRange.BaseShaderRegister = 0;
        srvRange.RegisterSpace = 0;
        srvRange.OffsetInDescriptorsFromTableStart = 0;

        D3D12_ROOT_PARAMETER rootParameters[2]{};
        rootParameters[0].ParameterType = D3D12_ROOT_PARAMETER_TYPE_CBV;
        rootParameters[0].Descriptor.ShaderRegister = 0;
        rootParameters[0].Descriptor.RegisterSpace = 0;
        rootParameters[0].ShaderVisibility = D3D12_SHADER_VISIBILITY_ALL;
        rootParameters[1].ParameterType = D3D12_ROOT_PARAMETER_TYPE_DESCRIPTOR_TABLE;
        rootParameters[1].DescriptorTable.NumDescriptorRanges = 1;
        rootParameters[1].DescriptorTable.pDescriptorRanges = &srvRange;
        rootParameters[1].ShaderVisibility = D3D12_SHADER_VISIBILITY_PIXEL;

        D3D12_STATIC_SAMPLER_DESC samplerDesc{};
        const int anisotropicLevel = GetCachedGraphicsSettings().anisotropicLevel;
        const bool useAnisotropic = anisotropicLevel > 1;
        samplerDesc.Filter = useAnisotropic ? D3D12_FILTER_ANISOTROPIC : D3D12_FILTER_MIN_MAG_MIP_LINEAR;
        samplerDesc.AddressU = D3D12_TEXTURE_ADDRESS_MODE_WRAP;
        samplerDesc.AddressV = D3D12_TEXTURE_ADDRESS_MODE_WRAP;
        samplerDesc.AddressW = D3D12_TEXTURE_ADDRESS_MODE_WRAP;
        samplerDesc.ShaderRegister = 0;
        samplerDesc.RegisterSpace = 0;
        samplerDesc.ShaderVisibility = D3D12_SHADER_VISIBILITY_PIXEL;
        samplerDesc.MaxAnisotropy = static_cast<UINT>(useAnisotropic ? anisotropicLevel : 1);
        samplerDesc.MaxLOD = D3D12_FLOAT32_MAX;

        D3D12_ROOT_SIGNATURE_DESC rootSignatureDesc{};
        rootSignatureDesc.NumParameters = static_cast<UINT>(std::size(rootParameters));
        rootSignatureDesc.pParameters = rootParameters;
        rootSignatureDesc.NumStaticSamplers = 1;
        rootSignatureDesc.pStaticSamplers = &samplerDesc;
        rootSignatureDesc.Flags = D3D12_ROOT_SIGNATURE_FLAG_ALLOW_INPUT_ASSEMBLER_INPUT_LAYOUT;

        ID3DBlob* rootSignatureBlob = nullptr;
        ID3DBlob* errorBlob = nullptr;
        HRESULT hr = D3D12SerializeRootSignature(&rootSignatureDesc, D3D_ROOT_SIGNATURE_VERSION_1, &rootSignatureBlob, &errorBlob);
        if (FAILED(hr) || !rootSignatureBlob) {
            if (errorBlob && errorBlob->GetBufferPointer()) {
                DbgError("[Render] D3D12 root-signature serialize failed: %s\n", static_cast<const char*>(errorBlob->GetBufferPointer()));
            }
            SafeRelease(errorBlob);
            SafeRelease(rootSignatureBlob);
            return false;
        }

        hr = m_device->CreateRootSignature(0,
            rootSignatureBlob->GetBufferPointer(),
            rootSignatureBlob->GetBufferSize(),
            IID_PPV_ARGS(&m_rootSignature));
        SafeRelease(errorBlob);
        SafeRelease(rootSignatureBlob);
        if (FAILED(hr) || !m_rootSignature) {
            return false;
        }

        samplerDesc.AddressU = D3D12_TEXTURE_ADDRESS_MODE_CLAMP;
        samplerDesc.AddressV = D3D12_TEXTURE_ADDRESS_MODE_CLAMP;
        rootSignatureBlob = nullptr;
        errorBlob = nullptr;
        hr = D3D12SerializeRootSignature(&rootSignatureDesc, D3D_ROOT_SIGNATURE_VERSION_1, &rootSignatureBlob, &errorBlob);
        if (SUCCEEDED(hr) && rootSignatureBlob) {
            hr = m_device->CreateRootSignature(0, rootSignatureBlob->GetBufferPointer(),
                rootSignatureBlob->GetBufferSize(), IID_PPV_ARGS(&m_clampRootSignature));
        }
        SafeRelease(errorBlob);
        SafeRelease(rootSignatureBlob);
        if (FAILED(hr) || !m_clampRootSignature) return false;

        if (!CreateNullSrvDescriptors()) {
            return false;
        }

        return CreatePostPipelineResources();
    }

    bool CreateSinglePostPipelineState(ID3DBlob* postPixelShaderBlob, ID3D12PipelineState** outPipelineState)
    {
        if (!outPipelineState) {
            return false;
        }
        *outPipelineState = nullptr;
        if (!m_device || !m_rootSignature || !m_postVertexShaderBlob || !postPixelShaderBlob) {
            return false;
        }

        D3D12_GRAPHICS_PIPELINE_STATE_DESC desc{};
        desc.pRootSignature = m_rootSignature;
        desc.VS = { m_postVertexShaderBlob->GetBufferPointer(), m_postVertexShaderBlob->GetBufferSize() };
        desc.PS = { postPixelShaderBlob->GetBufferPointer(), postPixelShaderBlob->GetBufferSize() };
        desc.BlendState.RenderTarget[0].BlendEnable = FALSE;
        desc.BlendState.RenderTarget[0].RenderTargetWriteMask = D3D12_COLOR_WRITE_ENABLE_ALL;
        desc.SampleMask = UINT_MAX;
        desc.RasterizerState.FillMode = D3D12_FILL_MODE_SOLID;
        desc.RasterizerState.CullMode = D3D12_CULL_MODE_NONE;
        desc.RasterizerState.FrontCounterClockwise = FALSE;
        desc.RasterizerState.DepthClipEnable = TRUE;
        desc.DepthStencilState.DepthEnable = FALSE;
        desc.DepthStencilState.DepthWriteMask = D3D12_DEPTH_WRITE_MASK_ZERO;
        desc.DepthStencilState.DepthFunc = D3D12_COMPARISON_FUNC_ALWAYS;
        desc.DepthStencilState.StencilEnable = FALSE;
        desc.PrimitiveTopologyType = D3D12_PRIMITIVE_TOPOLOGY_TYPE_TRIANGLE;
        desc.NumRenderTargets = 1;
        desc.RTVFormats[0] = DXGI_FORMAT_B8G8R8A8_UNORM;
        desc.SampleDesc.Count = 1;

        HRESULT hr = m_device->CreateGraphicsPipelineState(&desc, IID_PPV_ARGS(outPipelineState));
        return SUCCEEDED(hr) && *outPipelineState != nullptr;
    }

    bool CreatePostPipelineResources()
    {
        SafeRelease(m_smaaNeighborhoodPipelineState);
        SafeRelease(m_smaaBlendWeightPipelineState);
        SafeRelease(m_smaaEdgePipelineState);
        SafeRelease(m_copyPipelineState);
        SafeRelease(m_postPipelineState);
        return CreateSinglePostPipelineState(m_fxaaPixelShaderBlob, &m_postPipelineState)
            && CreateSinglePostPipelineState(m_smaaEdgePixelShaderBlob, &m_smaaEdgePipelineState)
            && CreateSinglePostPipelineState(m_smaaBlendWeightPixelShaderBlob, &m_smaaBlendWeightPipelineState)
            && CreateSinglePostPipelineState(m_smaaNeighborhoodPixelShaderBlob, &m_smaaNeighborhoodPipelineState)
            && CreateSinglePostPipelineState(m_copyPixelShaderBlob, &m_copyPipelineState);
    }

    bool UsesOffscreenSceneTarget() const
    {
        return GraphicsSettingsUseOffscreenScene(RenderBackendType::Direct3D12);
    }

    bool SceneTargetsMatch() const
    {
        int desiredWidth = m_renderWidth;
        int desiredHeight = m_renderHeight;
        const bool offscreen = UsesOffscreenSceneTarget();
        if (offscreen) {
            GetSceneRenderSize(m_renderWidth, m_renderHeight, &desiredWidth, &desiredHeight);
        }
        const bool haveScene = m_sceneRenderTargets[0] != nullptr;
        return offscreen == haveScene
            && m_sceneWidth == desiredWidth
            && m_sceneHeight == desiredHeight;
    }

    bool IsFxaaEnabled() const
    {
        return GetCachedGraphicsSettings().antiAliasing == AntiAliasingMode::FXAA;
    }

    bool IsSmaaEnabled() const
    {
        return GetCachedGraphicsSettings().antiAliasing == AntiAliasingMode::SMAA;
    }

    bool IsScenePostProcessEnabled() const
    {
        const AntiAliasingMode mode = GetCachedGraphicsSettings().antiAliasing;
        return mode == AntiAliasingMode::FXAA || mode == AntiAliasingMode::SMAA;
    }

    D3D12_CPU_DESCRIPTOR_HANDLE GetCurrentSceneRtvHandle() const
    {
        D3D12_CPU_DESCRIPTOR_HANDLE handle = m_rtvHeap->GetCPUDescriptorHandleForHeapStart();
        handle.ptr += static_cast<SIZE_T>(kFrameCount + m_frameIndex) * static_cast<SIZE_T>(m_rtvDescriptorSize);
        return handle;
    }

    D3D12_CPU_DESCRIPTOR_HANDLE GetCurrentSmaaEdgeRtvHandle() const
    {
        D3D12_CPU_DESCRIPTOR_HANDLE handle = m_rtvHeap->GetCPUDescriptorHandleForHeapStart();
        handle.ptr += static_cast<SIZE_T>((kFrameCount * 2) + m_frameIndex) * static_cast<SIZE_T>(m_rtvDescriptorSize);
        return handle;
    }

    D3D12_CPU_DESCRIPTOR_HANDLE GetCurrentSmaaBlendWeightRtvHandle() const
    {
        D3D12_CPU_DESCRIPTOR_HANDLE handle = m_rtvHeap->GetCPUDescriptorHandleForHeapStart();
        handle.ptr += static_cast<SIZE_T>((kFrameCount * 3) + m_frameIndex) * static_cast<SIZE_T>(m_rtvDescriptorSize);
        return handle;
    }

    bool CreateSceneRenderTargets()
    {
        if (!m_device || m_renderWidth <= 0 || m_renderHeight <= 0) {
            return false;
        }

        D3D12_HEAP_PROPERTIES heapProps{};
        heapProps.Type = D3D12_HEAP_TYPE_DEFAULT;

        D3D12_RESOURCE_DESC sceneDesc{};
        sceneDesc.Dimension = D3D12_RESOURCE_DIMENSION_TEXTURE2D;
        int sceneWidth = m_renderWidth;
        int sceneHeight = m_renderHeight;
        GetSceneRenderSize(m_renderWidth, m_renderHeight, &sceneWidth, &sceneHeight);
        m_sceneWidth = sceneWidth;
        m_sceneHeight = sceneHeight;
        sceneDesc.Width = static_cast<UINT64>(sceneWidth);
        sceneDesc.Height = static_cast<UINT>(sceneHeight);
        sceneDesc.DepthOrArraySize = 1;
        sceneDesc.MipLevels = 1;
        sceneDesc.Format = DXGI_FORMAT_B8G8R8A8_UNORM;
        sceneDesc.SampleDesc.Count = 1;
        sceneDesc.Layout = D3D12_TEXTURE_LAYOUT_UNKNOWN;
        sceneDesc.Flags = D3D12_RESOURCE_FLAG_ALLOW_RENDER_TARGET;

        D3D12_CLEAR_VALUE clearValue{};
        clearValue.Format = DXGI_FORMAT_B8G8R8A8_UNORM;

        for (UINT index = 0; index < kFrameCount; ++index) {
            HRESULT hr = m_device->CreateCommittedResource(
                &heapProps,
                D3D12_HEAP_FLAG_NONE,
                &sceneDesc,
                D3D12_RESOURCE_STATE_RENDER_TARGET,
                &clearValue,
                IID_PPV_ARGS(&m_sceneRenderTargets[index]));
            if (FAILED(hr) || !m_sceneRenderTargets[index]) {
                return false;
            }

            D3D12_CPU_DESCRIPTOR_HANDLE handle = m_rtvHeap->GetCPUDescriptorHandleForHeapStart();
            handle.ptr += static_cast<SIZE_T>(kFrameCount + index) * static_cast<SIZE_T>(m_rtvDescriptorSize);
            m_device->CreateRenderTargetView(m_sceneRenderTargets[index], nullptr, handle);

            if (IsSmaaEnabled()) {
                hr = m_device->CreateCommittedResource(
                    &heapProps,
                    D3D12_HEAP_FLAG_NONE,
                    &sceneDesc,
                    D3D12_RESOURCE_STATE_RENDER_TARGET,
                    &clearValue,
                    IID_PPV_ARGS(&m_smaaEdgeRenderTargets[index]));
                if (FAILED(hr) || !m_smaaEdgeRenderTargets[index]) {
                    return false;
                }

                handle = m_rtvHeap->GetCPUDescriptorHandleForHeapStart();
                handle.ptr += static_cast<SIZE_T>((kFrameCount * 2) + index) * static_cast<SIZE_T>(m_rtvDescriptorSize);
                m_device->CreateRenderTargetView(m_smaaEdgeRenderTargets[index], nullptr, handle);

                hr = m_device->CreateCommittedResource(
                    &heapProps,
                    D3D12_HEAP_FLAG_NONE,
                    &sceneDesc,
                    D3D12_RESOURCE_STATE_RENDER_TARGET,
                    &clearValue,
                    IID_PPV_ARGS(&m_smaaBlendWeightRenderTargets[index]));
                if (FAILED(hr) || !m_smaaBlendWeightRenderTargets[index]) {
                    return false;
                }

                handle = m_rtvHeap->GetCPUDescriptorHandleForHeapStart();
                handle.ptr += static_cast<SIZE_T>((kFrameCount * 3) + index) * static_cast<SIZE_T>(m_rtvDescriptorSize);
                m_device->CreateRenderTargetView(m_smaaBlendWeightRenderTargets[index], nullptr, handle);
            }
        }

        return true;
    }

    bool WriteSceneSrvDescriptors(UINT baseIndex)
    {
        if (!m_sceneRenderTargets[m_frameIndex]) {
            return false;
        }

        return WriteTextureSrvDescriptors(m_sceneRenderTargets[m_frameIndex], nullptr, baseIndex);
    }

    bool WriteTextureSrvDescriptors(ID3D12Resource* texture0, ID3D12Resource* texture1, UINT baseIndex)
    {
        if (baseIndex + 1 >= kSrvHeapCapacity || !m_device || !texture0) {
            return false;
        }

        D3D12_SHADER_RESOURCE_VIEW_DESC srvDesc{};
        srvDesc.Shader4ComponentMapping = D3D12_DEFAULT_SHADER_4_COMPONENT_MAPPING;
        srvDesc.Format = DXGI_FORMAT_B8G8R8A8_UNORM;
        srvDesc.ViewDimension = D3D12_SRV_DIMENSION_TEXTURE2D;
        srvDesc.Texture2D.MostDetailedMip = 0;
        srvDesc.Texture2D.MipLevels = 1;
        srvDesc.Texture2D.ResourceMinLODClamp = 0.0f;

        m_device->CreateShaderResourceView(texture0, &srvDesc, GetSrvCpuHandle(baseIndex));
        if (texture1) {
            m_device->CreateShaderResourceView(texture1, &srvDesc, GetSrvCpuHandle(baseIndex + 1));
        } else {
            WriteNullSrvDescriptor(baseIndex + 1);
        }
        return true;
    }

    bool DrawPostProcessPass(ID3D12PipelineState* pipelineState, ID3D12Resource* texture0, ID3D12Resource* texture1,
        D3D12_RESOURCE_BARRIER* barriersBefore, UINT barrierCountBefore,
        D3D12_RESOURCE_BARRIER* barriersAfter, UINT barrierCountAfter,
        D3D12_CPU_DESCRIPTOR_HANDLE rtvHandle, UINT64 constantGpuAddress, int viewportWidth, int viewportHeight)
    {
        if (!m_commandList || !pipelineState || !texture0 || !m_srvHeap || !m_rootSignature) {
            return false;
        }

        UINT srvBaseIndex = 0;
        if (!ReserveSrvTable(kSrvSlotCount, &srvBaseIndex) || !WriteTextureSrvDescriptors(texture0, texture1, srvBaseIndex)) {
            return false;
        }

        if (barrierCountBefore > 0) {
            m_commandList->ResourceBarrier(barrierCountBefore, barriersBefore);
        }

        ID3D12DescriptorHeap* descriptorHeaps[] = { m_srvHeap };
        m_commandList->SetDescriptorHeaps(1, descriptorHeaps);
        m_commandList->SetGraphicsRootSignature(m_rootSignature);
        m_commandList->SetPipelineState(pipelineState);
        m_commandList->SetGraphicsRootConstantBufferView(0, constantGpuAddress);
        m_commandList->SetGraphicsRootDescriptorTable(1, GetSrvGpuHandle(srvBaseIndex));
        m_commandList->IASetPrimitiveTopology(D3D_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
        m_commandList->IASetVertexBuffers(0, 0, nullptr);
        m_commandList->IASetIndexBuffer(nullptr);
        m_commandList->OMSetRenderTargets(1, &rtvHandle, FALSE, nullptr);
        ApplyViewportAndScissor(viewportWidth, viewportHeight);
        m_commandList->DrawInstanced(3, 1, 0, 0);

        if (barrierCountAfter > 0) {
            m_commandList->ResourceBarrier(barrierCountAfter, barriersAfter);
        }

        return true;
    }

    bool EnsureScenePresentedToBackBuffer()
    {
        if (!UsesOffscreenSceneTarget() || !m_scenePresentDirty) {
            return true;
        }
        if (!EnsureFrameCommandsStarted() || !m_sceneRenderTargets[m_frameIndex]) {
            return false;
        }

        const int sceneWidth = (std::max)(1, m_sceneWidth);
        const int sceneHeight = (std::max)(1, m_sceneHeight);
        ModernDrawConstants constants{};
        constants.screenWidth = static_cast<float>(sceneWidth);
        constants.screenHeight = static_cast<float>(sceneHeight);
        void* constantUpload = nullptr;
        UINT64 constantGpuAddress = 0;
        const size_t constantBytes = AlignTo(static_cast<UINT>(sizeof(ModernDrawConstants)), D3D12_CONSTANT_BUFFER_DATA_PLACEMENT_ALIGNMENT);
        if (!AllocateConstantBufferSlice(constantBytes, &constantUpload, &constantGpuAddress)) {
            return false;
        }
        std::memset(constantUpload, 0, constantBytes);
        std::memcpy(constantUpload, &constants, sizeof(constants));

        if (IsSmaaEnabled()) {
            if (!m_smaaEdgeRenderTargets[m_frameIndex] || !m_smaaBlendWeightRenderTargets[m_frameIndex]
                || !m_smaaEdgePipelineState || !m_smaaBlendWeightPipelineState || !m_smaaNeighborhoodPipelineState) {
                return false;
            }

            D3D12_RESOURCE_BARRIER edgeBarriersBefore[1] = {
                TransitionBarrier(m_sceneRenderTargets[m_frameIndex], D3D12_RESOURCE_STATE_RENDER_TARGET, D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE)
            };
            D3D12_RESOURCE_BARRIER edgeBarriersAfter[1] = {
                TransitionBarrier(m_smaaEdgeRenderTargets[m_frameIndex], D3D12_RESOURCE_STATE_RENDER_TARGET, D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE)
            };
            if (!DrawPostProcessPass(m_smaaEdgePipelineState, m_sceneRenderTargets[m_frameIndex], nullptr,
                edgeBarriersBefore, 1, edgeBarriersAfter, 1, GetCurrentSmaaEdgeRtvHandle(), constantGpuAddress, sceneWidth, sceneHeight)) {
                return false;
            }

            D3D12_RESOURCE_BARRIER blendBarriersAfter[1] = {
                TransitionBarrier(m_smaaBlendWeightRenderTargets[m_frameIndex], D3D12_RESOURCE_STATE_RENDER_TARGET, D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE)
            };
            if (!DrawPostProcessPass(m_smaaBlendWeightPipelineState, m_smaaEdgeRenderTargets[m_frameIndex], nullptr,
                nullptr, 0, blendBarriersAfter, 1, GetCurrentSmaaBlendWeightRtvHandle(), constantGpuAddress, sceneWidth, sceneHeight)) {
                return false;
            }

            D3D12_RESOURCE_BARRIER neighborhoodBarriersAfter[3] = {
                TransitionBarrier(m_smaaBlendWeightRenderTargets[m_frameIndex], D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE, D3D12_RESOURCE_STATE_RENDER_TARGET),
                TransitionBarrier(m_smaaEdgeRenderTargets[m_frameIndex], D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE, D3D12_RESOURCE_STATE_RENDER_TARGET),
                TransitionBarrier(m_sceneRenderTargets[m_frameIndex], D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE, D3D12_RESOURCE_STATE_RENDER_TARGET)
            };
            if (!DrawPostProcessPass(m_smaaNeighborhoodPipelineState, m_sceneRenderTargets[m_frameIndex], m_smaaBlendWeightRenderTargets[m_frameIndex],
                nullptr, 0, neighborhoodBarriersAfter, 3, GetCurrentRtvHandle(), constantGpuAddress, m_renderWidth, m_renderHeight)) {
                return false;
            }
        } else {
            D3D12_RESOURCE_BARRIER barriersBefore[1] = {
                TransitionBarrier(m_sceneRenderTargets[m_frameIndex], D3D12_RESOURCE_STATE_RENDER_TARGET, D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE)
            };
            D3D12_RESOURCE_BARRIER barriersAfter[1] = {
                TransitionBarrier(m_sceneRenderTargets[m_frameIndex], D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE, D3D12_RESOURCE_STATE_RENDER_TARGET)
            };
            ID3D12PipelineState* presentPipeline = IsFxaaEnabled() ? m_postPipelineState : m_copyPipelineState;
            if (!DrawPostProcessPass(presentPipeline, m_sceneRenderTargets[m_frameIndex], nullptr,
                barriersBefore, 1, barriersAfter, 1, GetCurrentRtvHandle(), constantGpuAddress, m_renderWidth, m_renderHeight)) {
                return false;
            }
        }

        m_scenePresentDirty = false;
        return true;
    }

    struct UploadPage {
        ID3D12Resource* resource;
        void* mapped;
        size_t size;
        size_t cursor;
    };

    bool CreateUploadBuffer(UINT size, ID3D12Resource** outResource, void** outMapped, UINT64* outGpuAddress)
    {
        if ((!outResource || !outMapped) || !m_device || size == 0u) {
            return false;
        }

        *outResource = nullptr;
        *outMapped = nullptr;
        if (outGpuAddress) {
            *outGpuAddress = 0;
        }

        D3D12_HEAP_PROPERTIES heapProps{};
        heapProps.Type = D3D12_HEAP_TYPE_UPLOAD;

        D3D12_RESOURCE_DESC resourceDesc{};
        resourceDesc.Dimension = D3D12_RESOURCE_DIMENSION_BUFFER;
        resourceDesc.Width = size;
        resourceDesc.Height = 1;
        resourceDesc.DepthOrArraySize = 1;
        resourceDesc.MipLevels = 1;
        resourceDesc.SampleDesc.Count = 1;
        resourceDesc.Layout = D3D12_TEXTURE_LAYOUT_ROW_MAJOR;

        HRESULT hr = m_device->CreateCommittedResource(
            &heapProps,
            D3D12_HEAP_FLAG_NONE,
            &resourceDesc,
            D3D12_RESOURCE_STATE_GENERIC_READ,
            nullptr,
            IID_PPV_ARGS(outResource));
        if (FAILED(hr) || !*outResource) {
            return false;
        }

        D3D12_RANGE readRange{};
        hr = (*outResource)->Map(0, &readRange, outMapped);
        if (FAILED(hr) || !*outMapped) {
            SafeRelease(*outResource);
            return false;
        }

        if (outGpuAddress) {
            *outGpuAddress = (*outResource)->GetGPUVirtualAddress();
        }
        return true;
    }

    void ReleaseUploadPages(std::vector<UploadPage>& pages)
    {
        for (UploadPage& page : pages) {
            if (page.resource && page.mapped) {
                D3D12_RANGE writtenRange{};
                page.resource->Unmap(0, &writtenRange);
            }
            SafeRelease(page.resource);
            page.mapped = nullptr;
            page.size = 0;
            page.cursor = 0;
        }
        pages.clear();
    }

    void ResetUploadPageCursors(std::vector<UploadPage>& pages)
    {
        for (UploadPage& page : pages) {
            page.cursor = 0;
        }
    }

    static size_t AlignUploadOffset(size_t value, size_t alignment)
    {
        if (alignment <= 1) {
            return value;
        }
        const size_t mask = alignment - 1;
        return (value + mask) & ~mask;
    }

    bool AllocateUploadSlice(std::vector<UploadPage>& pages,
        size_t requiredSize,
        size_t alignment,
        size_t minimumPageSize,
        void** outMapped,
        UINT64* outGpuAddress)
    {
        if (!outMapped || !outGpuAddress || requiredSize == 0 || !m_device) {
            return false;
        }

        for (UploadPage& page : pages) {
            const size_t alignedOffset = AlignUploadOffset(page.cursor, alignment);
            if (alignedOffset + requiredSize <= page.size) {
                *outMapped = static_cast<unsigned char*>(page.mapped) + alignedOffset;
                *outGpuAddress = page.resource->GetGPUVirtualAddress() + alignedOffset;
                page.cursor = alignedOffset + requiredSize;
                return true;
            }
        }

        const size_t targetSize = (std::max)(minimumPageSize, requiredSize);
        const size_t pageSize = AlignUploadOffset(targetSize, alignment);
        ID3D12Resource* resource = nullptr;
        void* mapped = nullptr;
        if (!CreateUploadBuffer(static_cast<UINT>(pageSize), &resource, &mapped, nullptr)) {
            return false;
        }

        pages.push_back({ resource, mapped, pageSize, 0 });
        UploadPage& page = pages.back();
        *outMapped = page.mapped;
        *outGpuAddress = page.resource->GetGPUVirtualAddress();
        page.cursor = requiredSize;
        return true;
    }

    bool AllocateConstantBufferSlice(size_t requiredSize, void** outMapped, UINT64* outGpuAddress)
    {
        return AllocateUploadSlice(
            m_constantUploadPages,
            AlignUploadOffset(requiredSize, D3D12_CONSTANT_BUFFER_DATA_PLACEMENT_ALIGNMENT),
            D3D12_CONSTANT_BUFFER_DATA_PLACEMENT_ALIGNMENT,
            64u * 1024u,
            outMapped,
            outGpuAddress);
    }

    bool AllocateVertexBufferSlice(size_t requiredSize, void** outMapped, UINT64* outGpuAddress)
    {
        return AllocateUploadSlice(m_vertexUploadPages, requiredSize, 16u, 4u * 1024u * 1024u, outMapped, outGpuAddress);
    }

    bool AllocateIndexBufferSlice(size_t requiredSize, void** outMapped, UINT64* outGpuAddress)
    {
        return AllocateUploadSlice(m_indexUploadPages, requiredSize, 4u, 512u * 1024u, outMapped, outGpuAddress);
    }

    void UnmapUploadBuffer(ID3D12Resource* resource, void** mapped)
    {
        if (resource && mapped && *mapped) {
            D3D12_RANGE writtenRange{};
            resource->Unmap(0, &writtenRange);
            *mapped = nullptr;
        }
    }

    bool CreateNullSrvDescriptors()
    {
        if (!m_device || !m_srvHeap) {
            return false;
        }

        D3D12_SHADER_RESOURCE_VIEW_DESC srvDesc{};
        srvDesc.Shader4ComponentMapping = D3D12_DEFAULT_SHADER_4_COMPONENT_MAPPING;
        srvDesc.Format = DXGI_FORMAT_B8G8R8A8_UNORM;
        srvDesc.ViewDimension = D3D12_SRV_DIMENSION_TEXTURE2D;
        srvDesc.Texture2D.MipLevels = 1;

        for (UINT index = 0; index < kSrvHeapCapacity; ++index) {
            m_device->CreateShaderResourceView(nullptr, &srvDesc, GetSrvCpuHandle(index));
        }
        return true;
    }

    void WriteNullSrvDescriptor(UINT index)
    {
        if (!m_device || !m_srvHeap || index >= kSrvHeapCapacity) {
            return;
        }

        D3D12_SHADER_RESOURCE_VIEW_DESC srvDesc{};
        srvDesc.Shader4ComponentMapping = D3D12_DEFAULT_SHADER_4_COMPONENT_MAPPING;
        srvDesc.Format = DXGI_FORMAT_B8G8R8A8_UNORM;
        srvDesc.ViewDimension = D3D12_SRV_DIMENSION_TEXTURE2D;
        srvDesc.Texture2D.MipLevels = 1;
        m_device->CreateShaderResourceView(nullptr, &srvDesc, GetSrvCpuHandle(index));
    }

    bool CopyTextureDescriptor(UINT index, CTexture* texture)
    {
        if (!m_device || !m_srvHeap || index >= kSrvHeapCapacity || !texture) {
            WriteNullSrvDescriptor(index);
            return false;
        }

        ID3D12Resource* textureObject = static_cast<ID3D12Resource*>(texture->m_backendTextureObject);
        if (!textureObject) {
            WriteNullSrvDescriptor(index);
            return false;
        }

        D3D12_RESOURCE_DESC textureDesc = textureObject->GetDesc();
        D3D12_SHADER_RESOURCE_VIEW_DESC srvDesc{};
        srvDesc.Shader4ComponentMapping = D3D12_DEFAULT_SHADER_4_COMPONENT_MAPPING;
        srvDesc.Format = textureDesc.Format;
        srvDesc.ViewDimension = D3D12_SRV_DIMENSION_TEXTURE2D;
        srvDesc.Texture2D.MostDetailedMip = 0;
        srvDesc.Texture2D.MipLevels = textureDesc.MipLevels;
        srvDesc.Texture2D.ResourceMinLODClamp = 0.0f;
        m_device->CreateShaderResourceView(textureObject, &srvDesc, GetSrvCpuHandle(index));
        return true;
    }

    bool ReserveSrvTable(UINT descriptorCount, UINT* outBaseIndex)
    {
        if (!outBaseIndex || descriptorCount == 0 || descriptorCount > kSrvHeapCapacity) {
            return false;
        }
        if (m_srvHeapCursor + descriptorCount > kSrvHeapCapacity) {
            if (!m_loggedSrvHeapExhausted) {
                m_loggedSrvHeapExhausted = true;
                DbgLog("[Render] D3D12 SRV heap exhausted: cursor=%u need=%u capacity=%u.\n",
                    static_cast<unsigned int>(m_srvHeapCursor),
                    static_cast<unsigned int>(descriptorCount),
                    static_cast<unsigned int>(kSrvHeapCapacity));
            }
            return false;
        }
        *outBaseIndex = m_srvHeapCursor;
        m_srvHeapCursor += descriptorCount;
        return true;
    }

    void ReleasePendingUploadBuffers()
    {
        for (ID3D12Resource* resource : m_pendingUploadBuffers) {
            SafeRelease(resource);
        }
        m_pendingUploadBuffers.clear();
    }

    void ReleaseCachedStates()
    {
        for (PipelineStateEntry& entry : m_pipelineStates) {
            SafeRelease(entry.state);
        }
        m_pipelineStates.clear();
    }

    D3D12_BLEND_DESC BuildBlendDesc() const
    {
        D3D12_BLEND_DESC desc{};
        desc.RenderTarget[0].BlendEnable = m_pipelineState.alphaBlendEnable ? TRUE : FALSE;
        desc.RenderTarget[0].SrcBlend = ConvertBlendFactor12(m_pipelineState.srcBlend);
        desc.RenderTarget[0].DestBlend = ConvertBlendFactor12(m_pipelineState.destBlend);
        desc.RenderTarget[0].BlendOp = D3D12_BLEND_OP_ADD;
        // Same blend equation for alpha as color. See the D3D11 blend state.
        desc.RenderTarget[0].SrcBlendAlpha = desc.RenderTarget[0].SrcBlend;
        desc.RenderTarget[0].DestBlendAlpha = desc.RenderTarget[0].DestBlend;
        desc.RenderTarget[0].BlendOpAlpha = D3D12_BLEND_OP_ADD;
        desc.RenderTarget[0].RenderTargetWriteMask = D3D12_COLOR_WRITE_ENABLE_ALL;
        return desc;
    }

    D3D12_DEPTH_STENCIL_DESC BuildDepthStencilDesc() const
    {
        D3D12_DEPTH_STENCIL_DESC desc{};
        desc.DepthEnable = m_pipelineState.depthEnable != D3DZB_FALSE ? TRUE : FALSE;
        desc.DepthWriteMask = m_pipelineState.depthWriteEnable ? D3D12_DEPTH_WRITE_MASK_ALL : D3D12_DEPTH_WRITE_MASK_ZERO;
        desc.DepthFunc = D3D12_COMPARISON_FUNC_LESS_EQUAL;
        desc.StencilEnable = FALSE;
        return desc;
    }

    D3D12_RASTERIZER_DESC BuildRasterizerDesc() const
    {
        D3D12_RASTERIZER_DESC desc{};
        desc.FillMode = D3D12_FILL_MODE_SOLID;
        switch (m_pipelineState.cullMode) {
        case D3DCULL_CW:
            desc.CullMode = D3D12_CULL_MODE_FRONT;
            break;
        case D3DCULL_CCW:
            desc.CullMode = D3D12_CULL_MODE_BACK;
            break;
        default:
            desc.CullMode = D3D12_CULL_MODE_NONE;
            break;
        }
        desc.FrontCounterClockwise = FALSE;
        desc.DepthClipEnable = TRUE;
        return desc;
    }

    ID3D12PipelineState* GetPipelineState(bool isLightmap, D3D12_PRIMITIVE_TOPOLOGY_TYPE topologyType)
    {
        if (!m_device || !m_rootSignature || !m_vertexShaderTlBlob || !m_vertexShaderLmBlob || !m_pixelShaderBlob) {
            return nullptr;
        }

        const bool clampAddress = m_pipelineState.textureStages[0].address == D3DTADDRESS_CLAMP;
        const D3D12_BLEND_DESC blendDesc = BuildBlendDesc();
        const D3D12_DEPTH_STENCIL_DESC depthStencilDesc = BuildDepthStencilDesc();
        const D3D12_RASTERIZER_DESC rasterizerDesc = BuildRasterizerDesc();
        for (PipelineStateEntry& entry : m_pipelineStates) {
            if (entry.isLightmap == isLightmap
                && entry.clampAddress == clampAddress
                && entry.topologyType == topologyType
                && std::memcmp(&entry.blendDesc, &blendDesc, sizeof(blendDesc)) == 0
                && std::memcmp(&entry.depthStencilDesc, &depthStencilDesc, sizeof(depthStencilDesc)) == 0
                && std::memcmp(&entry.rasterizerDesc, &rasterizerDesc, sizeof(rasterizerDesc)) == 0) {
                return entry.state;
            }
        }

        const D3D12_INPUT_ELEMENT_DESC tlLayoutDesc[] = {
            { "POSITION", 0, DXGI_FORMAT_R32G32B32A32_FLOAT, 0, static_cast<UINT>(offsetof(tlvertex3d, x)), D3D12_INPUT_CLASSIFICATION_PER_VERTEX_DATA, 0 },
            { "COLOR", 0, DXGI_FORMAT_B8G8R8A8_UNORM, 0, static_cast<UINT>(offsetof(tlvertex3d, color)), D3D12_INPUT_CLASSIFICATION_PER_VERTEX_DATA, 0 },
            { "TEXCOORD", 0, DXGI_FORMAT_R32G32_FLOAT, 0, static_cast<UINT>(offsetof(tlvertex3d, tu)), D3D12_INPUT_CLASSIFICATION_PER_VERTEX_DATA, 0 },
        };
        const D3D12_INPUT_ELEMENT_DESC lmLayoutDesc[] = {
            { "POSITION", 0, DXGI_FORMAT_R32G32B32A32_FLOAT, 0, static_cast<UINT>(offsetof(lmtlvertex3d, vert) + offsetof(tlvertex3d, x)), D3D12_INPUT_CLASSIFICATION_PER_VERTEX_DATA, 0 },
            { "COLOR", 0, DXGI_FORMAT_B8G8R8A8_UNORM, 0, static_cast<UINT>(offsetof(lmtlvertex3d, vert) + offsetof(tlvertex3d, color)), D3D12_INPUT_CLASSIFICATION_PER_VERTEX_DATA, 0 },
            { "TEXCOORD", 0, DXGI_FORMAT_R32G32_FLOAT, 0, static_cast<UINT>(offsetof(lmtlvertex3d, vert) + offsetof(tlvertex3d, tu)), D3D12_INPUT_CLASSIFICATION_PER_VERTEX_DATA, 0 },
            { "TEXCOORD", 1, DXGI_FORMAT_R32G32_FLOAT, 0, static_cast<UINT>(offsetof(lmtlvertex3d, tu2)), D3D12_INPUT_CLASSIFICATION_PER_VERTEX_DATA, 0 },
        };

        D3D12_GRAPHICS_PIPELINE_STATE_DESC desc{};
        desc.pRootSignature = clampAddress ? m_clampRootSignature : m_rootSignature;
        desc.VS = { isLightmap ? m_vertexShaderLmBlob->GetBufferPointer() : m_vertexShaderTlBlob->GetBufferPointer(),
            isLightmap ? m_vertexShaderLmBlob->GetBufferSize() : m_vertexShaderTlBlob->GetBufferSize() };
        desc.PS = { m_pixelShaderBlob->GetBufferPointer(), m_pixelShaderBlob->GetBufferSize() };
        desc.BlendState = blendDesc;
        desc.SampleMask = UINT_MAX;
        desc.RasterizerState = rasterizerDesc;
        desc.DepthStencilState = depthStencilDesc;
        desc.InputLayout = {
            isLightmap ? lmLayoutDesc : tlLayoutDesc,
            static_cast<UINT>(isLightmap ? std::size(lmLayoutDesc) : std::size(tlLayoutDesc))
        };
        desc.IBStripCutValue = D3D12_INDEX_BUFFER_STRIP_CUT_VALUE_DISABLED;
        desc.PrimitiveTopologyType = topologyType;
        desc.NumRenderTargets = 1;
        desc.RTVFormats[0] = DXGI_FORMAT_B8G8R8A8_UNORM;
        desc.DSVFormat = DXGI_FORMAT_D24_UNORM_S8_UINT;
        desc.SampleDesc.Count = 1;

        ID3D12PipelineState* state = nullptr;
        if (FAILED(m_device->CreateGraphicsPipelineState(&desc, IID_PPV_ARGS(&state))) || !state) {
            return nullptr;
        }

        m_pipelineStates.push_back({ isLightmap, clampAddress, topologyType, blendDesc, depthStencilDesc, rasterizerDesc, state });
        return state;
    }

    void DrawTransformedPrimitive(D3DPRIMITIVETYPE primitiveType, DWORD vertexFormat,
        const void* vertices, DWORD vertexCount, const unsigned short* indices, DWORD indexCount)
    {
        if (!EnsureFrameCommandsStarted() || !vertices || vertexCount == 0 || !m_commandList) {
            return;
        }

        const bool isLightmap = vertexFormat == kModernLightmapFvf;
        if (!isLightmap && vertexFormat != D3DFVF_TLVERTEX) {
            return;
        }

        const unsigned short* drawIndices = indices;
        DWORD drawIndexCount = indexCount;
        D3D12PrimitiveTopologyInfo topologyInfo = ConvertPrimitiveTopology12(primitiveType);
        if (primitiveType == D3DPT_TRIANGLEFAN) {
            drawIndices = ::BuildTriangleFanIndices(indices, vertexCount, indexCount, m_fanIndices, drawIndexCount);
            if (!drawIndices) return;
            topologyInfo = ConvertPrimitiveTopology12(D3DPT_TRIANGLELIST);
        }
        if (topologyInfo.topology == D3D_PRIMITIVE_TOPOLOGY_UNDEFINED
            || topologyInfo.topologyType == D3D12_PRIMITIVE_TOPOLOGY_TYPE_UNDEFINED) {
            return;
        }

        ID3D12PipelineState* pipelineState = GetPipelineState(isLightmap, topologyInfo.topologyType);
        if (!pipelineState) {
            return;
        }

        const size_t vertexStride = isLightmap ? sizeof(lmtlvertex3d) : sizeof(tlvertex3d);
        const size_t vertexBytes = vertexStride * static_cast<size_t>(vertexCount);
        void* vertexUpload = nullptr;
        UINT64 vertexGpuAddress = 0;
        if (!AllocateVertexBufferSlice(vertexBytes, &vertexUpload, &vertexGpuAddress)) {
            return;
        }
        std::memcpy(vertexUpload, vertices, vertexBytes);

        D3D12_VERTEX_BUFFER_VIEW vertexBufferView{};
        vertexBufferView.BufferLocation = vertexGpuAddress;
        vertexBufferView.SizeInBytes = static_cast<UINT>(vertexBytes);
        vertexBufferView.StrideInBytes = static_cast<UINT>(vertexStride);

        D3D12_INDEX_BUFFER_VIEW indexBufferView{};
        const bool hasIndices = drawIndices && drawIndexCount > 0;
        if (hasIndices) {
            const size_t indexBytes = static_cast<size_t>(drawIndexCount) * sizeof(unsigned short);
            void* indexUpload = nullptr;
            UINT64 indexGpuAddress = 0;
            if (!AllocateIndexBufferSlice(indexBytes, &indexUpload, &indexGpuAddress)) {
                return;
            }
            std::memcpy(indexUpload, drawIndices, indexBytes);
            indexBufferView.BufferLocation = indexGpuAddress;
            indexBufferView.SizeInBytes = static_cast<UINT>(indexBytes);
            indexBufferView.Format = DXGI_FORMAT_R16_UINT;
        }

        UINT srvBaseIndex = 0;
        if (!ReserveSrvTable(kSrvSlotCount, &srvBaseIndex)) {
            return;
        }

        const bool hasTexture0 = CopyTextureDescriptor(srvBaseIndex + 0, m_boundTextures[0]);
        const bool hasTexture1 = CopyTextureDescriptor(srvBaseIndex + 1, m_boundTextures[1]);
        ModernDrawConstants constants{};
        constants.screenWidth = static_cast<float>((std::max)(1, m_renderWidth));
        constants.screenHeight = static_cast<float>((std::max)(1, m_renderHeight));
        constants.alphaRef = static_cast<float>(m_pipelineState.alphaRef) / 255.0f;
        constants.fogStart = m_pipelineState.fogStart;
        constants.fogEnd = m_pipelineState.fogEnd;
        constants.fogColorR = static_cast<float>((m_pipelineState.fogColor >> 16) & 0xFFu) / 255.0f;
        constants.fogColorG = static_cast<float>((m_pipelineState.fogColor >> 8) & 0xFFu) / 255.0f;
        constants.fogColorB = static_cast<float>(m_pipelineState.fogColor & 0xFFu) / 255.0f;
        constants.fogStart = m_pipelineState.fogStart;
        constants.fogEnd = m_pipelineState.fogEnd;
        constants.fogColorR = static_cast<float>((m_pipelineState.fogColor >> 16) & 0xFFu) / 255.0f;
        constants.fogColorG = static_cast<float>((m_pipelineState.fogColor >> 8) & 0xFFu) / 255.0f;
        constants.fogColorB = static_cast<float>(m_pipelineState.fogColor & 0xFFu) / 255.0f;
        constants.flags = BuildModernDrawFlags(vertexFormat, m_pipelineState, hasTexture0, hasTexture1);
        void* constantUpload = nullptr;
        UINT64 constantGpuAddress = 0;
        const size_t constantBytes = AlignTo(static_cast<UINT>(sizeof(ModernDrawConstants)), D3D12_CONSTANT_BUFFER_DATA_PLACEMENT_ALIGNMENT);
        if (!AllocateConstantBufferSlice(constantBytes, &constantUpload, &constantGpuAddress)) {
            return;
        }
        std::memset(constantUpload, 0, constantBytes);
        std::memcpy(constantUpload, &constants, sizeof(constants));

        ID3D12DescriptorHeap* descriptorHeaps[] = { m_srvHeap };
        m_commandList->SetDescriptorHeaps(1, descriptorHeaps);
        m_commandList->SetGraphicsRootSignature(m_pipelineState.textureStages[0].address == D3DTADDRESS_CLAMP
            ? m_clampRootSignature : m_rootSignature);
        m_commandList->SetPipelineState(pipelineState);
        m_commandList->SetGraphicsRootConstantBufferView(0, constantGpuAddress);
        m_commandList->SetGraphicsRootDescriptorTable(1, GetSrvGpuHandle(srvBaseIndex));
        m_commandList->IASetPrimitiveTopology(topologyInfo.topology);
        m_commandList->IASetVertexBuffers(0, 1, &vertexBufferView);
        if (hasIndices) {
            m_commandList->IASetIndexBuffer(&indexBufferView);
            m_commandList->DrawIndexedInstanced(drawIndexCount, 1, 0, 0, 0);
        } else {
            m_commandList->IASetIndexBuffer(nullptr);
            m_commandList->DrawInstanced(vertexCount, 1, 0, 0);
        }

        if (UsesOffscreenSceneTarget()) {
            m_scenePresentDirty = true;
        }
    }

    bool CreateDepthStencilResources()
    {
        SafeRelease(m_depthStencil);
        if (!m_device || !m_dsvHeap || m_renderWidth <= 0 || m_renderHeight <= 0) {
            return false;
        }

        D3D12_HEAP_PROPERTIES heapProps{};
        heapProps.Type = D3D12_HEAP_TYPE_DEFAULT;

        int depthWidth = m_renderWidth;
        int depthHeight = m_renderHeight;
        if (UsesOffscreenSceneTarget()) {
            GetSceneRenderSize(m_renderWidth, m_renderHeight, &depthWidth, &depthHeight);
        }

        D3D12_RESOURCE_DESC depthDesc{};
        depthDesc.Dimension = D3D12_RESOURCE_DIMENSION_TEXTURE2D;
        depthDesc.Width = static_cast<UINT64>(depthWidth);
        depthDesc.Height = static_cast<UINT>(depthHeight);
        depthDesc.DepthOrArraySize = 1;
        depthDesc.MipLevels = 1;
        depthDesc.Format = DXGI_FORMAT_D24_UNORM_S8_UINT;
        depthDesc.SampleDesc.Count = 1;
        depthDesc.Layout = D3D12_TEXTURE_LAYOUT_UNKNOWN;
        depthDesc.Flags = D3D12_RESOURCE_FLAG_ALLOW_DEPTH_STENCIL;

        D3D12_CLEAR_VALUE clearValue{};
        clearValue.Format = DXGI_FORMAT_D24_UNORM_S8_UINT;
        clearValue.DepthStencil.Depth = 1.0f;
        clearValue.DepthStencil.Stencil = 0;

        const HRESULT hr = m_device->CreateCommittedResource(
            &heapProps,
            D3D12_HEAP_FLAG_NONE,
            &depthDesc,
            D3D12_RESOURCE_STATE_DEPTH_WRITE,
            &clearValue,
            IID_PPV_ARGS(&m_depthStencil));
        if (FAILED(hr) || !m_depthStencil) {
            return false;
        }

        m_device->CreateDepthStencilView(m_depthStencil, nullptr, GetDsvHandle());
        return true;
    }

    void ReleaseSwapChainResources()
    {
        SafeRelease(m_depthStencil);
        for (UINT index = 0; index < kFrameCount; ++index) {
            SafeRelease(m_renderTargets[index]);
            SafeRelease(m_sceneRenderTargets[index]);
            SafeRelease(m_smaaEdgeRenderTargets[index]);
            SafeRelease(m_smaaBlendWeightRenderTargets[index]);
        }
    }

    void WaitForGpu()
    {
        if (!m_commandQueue || !m_fence || !m_fenceEvent) {
            return;
        }

        const UINT64 fenceValue = ++m_fenceValue;
        if (FAILED(m_commandQueue->Signal(m_fence, fenceValue))) {
            return;
        }
        if (m_fence->GetCompletedValue() < fenceValue) {
            if (SUCCEEDED(m_fence->SetEventOnCompletion(fenceValue, m_fenceEvent))) {
                WaitForSingleObject(m_fenceEvent, INFINITE);
            }
        }
        ReleasePendingUploadBuffers();
    }

    void ApplyViewportAndScissor(int width, int height)
    {
        if (!m_commandList || width <= 0 || height <= 0) {
            return;
        }

        D3D12_VIEWPORT viewport{};
        viewport.Width = static_cast<float>(width);
        viewport.Height = static_cast<float>(height);
        viewport.MaxDepth = 1.0f;
        D3D12_RECT scissor{ 0, 0, width, height };
        m_commandList->RSSetViewports(1, &viewport);
        m_commandList->RSSetScissorRects(1, &scissor);
    }

    void ApplyViewportAndScissor()
    {
        int width = m_renderWidth;
        int height = m_renderHeight;
        if (UsesOffscreenSceneTarget() && m_sceneWidth > 0 && m_sceneHeight > 0) {
            width = m_sceneWidth;
            height = m_sceneHeight;
        }
        ApplyViewportAndScissor(width, height);
    }

    bool EnsureFrameCommandsStarted()
    {
        if (m_frameCommandsOpen) {
            return true;
        }
        if (m_swapChain && !SceneTargetsMatch()) {
            WaitForGpu();
            if (!RefreshRenderTargets() || !CreateDepthStencilResources()) {
                return false;
            }
        }
        if (!m_commandAllocator || !m_commandList || !GetCurrentBackBuffer()) {
            return false;
        }

        HRESULT hr = m_commandAllocator->Reset();
        if (FAILED(hr)) {
            return false;
        }
        hr = m_commandList->Reset(m_commandAllocator, nullptr);
        if (FAILED(hr)) {
            return false;
        }

        const D3D12_RESOURCE_BARRIER barrier = TransitionBarrier(
            GetCurrentBackBuffer(),
            D3D12_RESOURCE_STATE_PRESENT,
            D3D12_RESOURCE_STATE_RENDER_TARGET);
        m_commandList->ResourceBarrier(1, &barrier);
        const D3D12_CPU_DESCRIPTOR_HANDLE rtvHandle = UsesOffscreenSceneTarget() ? GetCurrentSceneRtvHandle() : GetCurrentRtvHandle();
        const D3D12_CPU_DESCRIPTOR_HANDLE dsvHandle = GetDsvHandle();
        m_commandList->OMSetRenderTargets(1, &rtvHandle, FALSE, m_depthStencil ? &dsvHandle : nullptr);
        ApplyViewportAndScissor();
        m_srvHeapCursor = 0;
        m_loggedSrvHeapExhausted = false;
        ResetUploadPageCursors(m_constantUploadPages);
        ResetUploadPageCursors(m_vertexUploadPages);
        ResetUploadPageCursors(m_indexUploadPages);
        m_frameCommandsOpen = true;
        return true;
    }

    void ResizeSwapChainBuffers()
    {
        if (!m_swapChain || m_renderWidth <= 0 || m_renderHeight <= 0) {
            return;
        }

        WaitForGpu();
        m_frameCommandsOpen = false;
        ReleaseSwapChainResources();
        const HRESULT hr = m_swapChain->ResizeBuffers(
            kFrameCount,
            static_cast<UINT>(m_renderWidth),
            static_cast<UINT>(m_renderHeight),
            DXGI_FORMAT_B8G8R8A8_UNORM,
            0);
        if (FAILED(hr)) {
            LogD3D12ResizeFailure(hr, m_renderWidth, m_renderHeight);
            return;
        }

        RefreshRenderTargets();
        CreateDepthStencilResources();
    }

    HWND m_hwnd;
    int m_renderWidth;
    int m_renderHeight;
    IDXGIFactory4* m_factory;
    ID3D12Device* m_device;
    ID3D12CommandQueue* m_commandQueue;
    IDXGISwapChain3* m_swapChain;
    ID3D12DescriptorHeap* m_rtvHeap;
    ID3D12DescriptorHeap* m_dsvHeap;
    ID3D12DescriptorHeap* m_srvHeap;
    ID3D12Resource* m_renderTargets[kFrameCount];
    ID3D12Resource* m_sceneRenderTargets[kFrameCount];
    ID3D12Resource* m_smaaEdgeRenderTargets[kFrameCount];
    ID3D12Resource* m_smaaBlendWeightRenderTargets[kFrameCount];
    ID3D12Resource* m_depthStencil;
    ID3D12PipelineState* m_postPipelineState;
    ID3D12PipelineState* m_copyPipelineState = nullptr;
    ID3D12PipelineState* m_smaaEdgePipelineState;
    ID3D12PipelineState* m_smaaBlendWeightPipelineState;
    ID3D12PipelineState* m_smaaNeighborhoodPipelineState;
    ID3D12CommandAllocator* m_commandAllocator;
    ID3D12GraphicsCommandList* m_commandList;
    ID3D12Fence* m_fence;
    HANDLE m_fenceEvent;
    UINT64 m_fenceValue;
    UINT m_frameIndex;
    UINT m_rtvDescriptorSize;
    UINT m_srvDescriptorSize;
    UINT m_srvHeapCursor;
    ID3D12RootSignature* m_rootSignature;
    ID3D12RootSignature* m_clampRootSignature;
    ID3DBlob* m_vertexShaderTlBlob;
    ID3DBlob* m_vertexShaderLmBlob;
    ID3DBlob* m_pixelShaderBlob;
    ID3DBlob* m_postVertexShaderBlob;
    ID3DBlob* m_fxaaPixelShaderBlob;
    ID3DBlob* m_copyPixelShaderBlob = nullptr;
    ID3DBlob* m_smaaEdgePixelShaderBlob;
    ID3DBlob* m_smaaBlendWeightPixelShaderBlob;
    ID3DBlob* m_smaaNeighborhoodPixelShaderBlob;
    std::vector<UploadPage> m_constantUploadPages;
    std::vector<UploadPage> m_vertexUploadPages;
    std::vector<UploadPage> m_indexUploadPages;
    std::vector<unsigned short> m_fanIndices;
    ModernFixedFunctionState m_pipelineState;
    CTexture* m_boundTextures[kSrvSlotCount];
    std::vector<PipelineStateEntry> m_pipelineStates;
    std::vector<ID3D12Resource*> m_pendingUploadBuffers;
    bool m_frameCommandsOpen;
    bool m_loggedSrvHeapExhausted;
    bool m_scenePresentDirty;
    int m_sceneWidth = 0;
    int m_sceneHeight = 0;
};
#else
class D3D12RenderDevice final : public UnsupportedModernRenderDevice {
public:
    D3D12RenderDevice()
        : UnsupportedModernRenderDevice(RenderBackendType::Direct3D12)
    {
    }
};
#endif

#if RO_PLATFORM_LINUX
#include <dlfcn.h>
#include <X11/Xlib.h>
#include <X11/Xutil.h>

struct X11SoftwarePresentApi {
    bool probed = false;
    bool dri3 = true;
    Display* display = nullptr;
    Display* (*openDisplay)(const char*) = nullptr;
    int (*queryExtension)(Display*, const char*, int*, int*, int*) = nullptr;
    int (*getWindowAttributes)(Display*, Window, XWindowAttributes*) = nullptr;
    XImage* (*createImage)(Display*, Visual*, unsigned int, int, int, char*, unsigned int, unsigned int, int, int) = nullptr;
    int (*putImage)(Display*, Drawable, GC, XImage*, int, int, int, int, unsigned int, unsigned int) = nullptr;
    GC (*createGC)(Display*, Drawable, unsigned long, XGCValues*) = nullptr;
    int (*freeGC)(Display*, GC) = nullptr;
    int (*flush)(Display*) = nullptr;
};

X11SoftwarePresentApi& GetX11SoftwarePresentApi()
{
    static X11SoftwarePresentApi api;
    if (api.probed) {
        return api;
    }
    api.probed = true;
    void* library = dlopen("libX11.so.6", RTLD_LAZY | RTLD_GLOBAL);
    if (!library) {
        return api;
    }
    api.openDisplay = reinterpret_cast<Display* (*)(const char*)>(dlsym(library, "XOpenDisplay"));
    api.queryExtension = reinterpret_cast<int (*)(Display*, const char*, int*, int*, int*)>(dlsym(library, "XQueryExtension"));
    api.getWindowAttributes = reinterpret_cast<int (*)(Display*, Window, XWindowAttributes*)>(dlsym(library, "XGetWindowAttributes"));
    api.createImage = reinterpret_cast<XImage* (*)(Display*, Visual*, unsigned int, int, int, char*, unsigned int, unsigned int, int, int)>(dlsym(library, "XCreateImage"));
    api.putImage = reinterpret_cast<int (*)(Display*, Drawable, GC, XImage*, int, int, int, int, unsigned int, unsigned int)>(dlsym(library, "XPutImage"));
    api.createGC = reinterpret_cast<GC (*)(Display*, Drawable, unsigned long, XGCValues*)>(dlsym(library, "XCreateGC"));
    api.freeGC = reinterpret_cast<int (*)(Display*, GC)>(dlsym(library, "XFreeGC"));
    api.flush = reinterpret_cast<int (*)(Display*)>(dlsym(library, "XFlush"));
    if (!api.openDisplay || !api.queryExtension || !api.getWindowAttributes || !api.createImage || !api.putImage || !api.createGC || !api.freeGC || !api.flush) {
        return api;
    }
    api.display = api.openDisplay(nullptr);
    if (!api.display) {
        return api;
    }
    int opcode = 0;
    int eventBase = 0;
    int errorBase = 0;
    api.dri3 = api.queryExtension(api.display, "DRI3", &opcode, &eventBase, &errorBase) != 0;
    return api;
}
#endif

#if RO_HAS_VULKAN && RO_PLATFORM_LINUX
// The NVIDIA Wayland driver can serialize a cross-GPU display copy with
// rendering when a pending semaphore is presented directly. Wait for the
// rendering fence off the game thread, then present on a separate queue.
// Keep the semaphore wait as required for device-side synchronization.
class WaylandPresenter {
public:
    struct Job {
        VkDevice device;
        VkQueue queue;
        VkSwapchainKHR chain;
        uint32_t image;
        VkSemaphore ready;
        VkFence fence;
    };

    ~WaylandPresenter() { Stop(); }

    bool Start()
    {
        if (m_thread.joinable()) return true;
        m_stopping = false;
        try {
            m_thread = std::thread(&WaylandPresenter::Run, this);
        } catch (const std::system_error&) {
            return false;
        }
        return true;
    }

    void Stop()
    {
        if (!m_thread.joinable()) return;
        Drain();
        {
            std::lock_guard<std::mutex> lock(m_mutex);
            m_stopping = true;
        }
        m_changed.notify_one();
        m_thread.join();
    }

    // Only the render thread submits. It consumes the previous result before
    // publishing the next job, so there is never a backlog of stale frames.
    VkResult Submit(Job job, double& queueMs)
    {
        std::unique_lock<std::mutex> lock(m_mutex);
        m_changed.wait(lock, [this] { return !m_pending; });
        queueMs = m_queueMs;
        m_queueMs = 0;
        const VkResult result = m_result;
        m_result = VK_SUCCESS;
        if (result == VK_SUCCESS || result == VK_SUBOPTIMAL_KHR) {
            m_job = job;
            m_pending = true;
            m_changed.notify_one();
        }
        return result;
    }

    void Drain()
    {
        std::unique_lock<std::mutex> lock(m_mutex);
        m_changed.wait(lock, [this] { return !m_pending; });
        m_result = VK_SUCCESS;
        m_queueMs = 0;
    }

    // Acquire and present require external synchronization on the swapchain.
    // The fence wait must not hold this mutex or acquisition would serialize.
    VkResult Acquire(VkDevice device, VkSwapchainKHR chain, VkSemaphore available, uint32_t* index)
    {
        std::lock_guard<std::mutex> lock(m_mutex);
        return vkAcquireNextImageKHR(device, chain, UINT64_MAX, available, VK_NULL_HANDLE, index);
    }

private:
    void Run()
    {
        std::unique_lock<std::mutex> lock(m_mutex);
        for (;;) {
            m_changed.wait(lock, [this] { return m_pending || m_stopping; });
            if (m_stopping) return;
            const Job job = m_job;
            lock.unlock();
            VkResult result = vkWaitForFences(job.device, 1, &job.fence, VK_TRUE, UINT64_MAX);
            lock.lock();
            if (result == VK_SUCCESS) {
                VkPresentInfoKHR info{};
                info.sType = VK_STRUCTURE_TYPE_PRESENT_INFO_KHR;
                info.waitSemaphoreCount = 1;
                info.pWaitSemaphores = &job.ready;
                info.swapchainCount = 1;
                info.pSwapchains = &job.chain;
                info.pImageIndices = &job.image;
                const double start = VulkanNowMs();
                result = vkQueuePresentKHR(job.queue, &info);
                m_queueMs = VulkanNowMs() - start;
            }
            m_result = result;
            m_pending = false;
            m_changed.notify_one();
        }
    }

    std::mutex m_mutex;
    std::condition_variable m_changed;
    Job m_job{};
    VkResult m_result = VK_SUCCESS;
    double m_queueMs = 0;
    bool m_pending = false;
    bool m_stopping = false;
    std::thread m_thread;
};
#endif

class VulkanRenderDevice final : public IRenderDevice {
public:
    void FinishQtShutdown()
    {
#if RO_HAS_VULKAN && !RO_PLATFORM_WINDOWS && RO_ENABLE_QT6_UI
        // Qt created the surface and already destroyed it with the window.
        // setVkInstance and fromDeviceObjects wrap application-owned handles.
        m_surface = VK_NULL_HANDLE;
        if (m_device && vkDestroyDevice) {
            vkDestroyDevice(m_device, nullptr);
            m_device = VK_NULL_HANDLE;
        }
        delete m_qtVulkanInstance;
        m_qtVulkanInstance = nullptr;
        if (m_instance && vkDestroyInstance) {
            vkDestroyInstance(m_instance, nullptr);
            m_instance = VK_NULL_HANDLE;
        }
#endif
    }

    bool BeginPendingTransfers() {
#if RO_HAS_VULKAN
        return !m_transferPending || EnsureTransferFrameStarted();
#else
        return true;
#endif
    }

    bool PrepareExternalWrite() {
        if (!BeginPendingTransfers()) return false;
#if RO_HAS_VULKAN
        // Qt submits independently and can rewrite a retained texture that
        // the previous scene still samples. Only dirty overlays need this wait.
        if (kFramesInFlight > 1 && m_device) {
            const auto& prior = m_frameBegun ? m_frames[NextFrameIndex()] : Frame();
            if (prior.fence && vkWaitForFences(m_device, 1, &prior.fence, VK_TRUE, UINT64_MAX) != VK_SUCCESS)
                return false;
        }
#endif
        return true;
    }

    bool PriorFrameBusy() const {
#if RO_HAS_VULKAN
        return m_device && !m_frameBegun && Frame().fence && vkGetFenceStatus &&
            vkGetFenceStatus(m_device, Frame().fence) == VK_NOT_READY;
#else
        return false;
#endif
    }
#if RO_HAS_VULKAN
    VulkanRenderDevice()
        : m_hwnd(nullptr), m_renderWidth(0), m_renderHeight(0),
          m_instance(VK_NULL_HANDLE), m_surface(VK_NULL_HANDLE), m_physicalDevice(VK_NULL_HANDLE),
          m_device(VK_NULL_HANDLE), m_graphicsQueue(VK_NULL_HANDLE), m_presentQueue(VK_NULL_HANDLE),
          m_swapChain(VK_NULL_HANDLE), m_swapChainFormat(VK_FORMAT_UNDEFINED),
                    m_renderPass(VK_NULL_HANDLE), m_overlayRenderPass(VK_NULL_HANDLE), m_depthFormat(VK_FORMAT_D16_UNORM),
                                        m_sceneImage(VK_NULL_HANDLE), m_sceneMemory(VK_NULL_HANDLE), m_sceneImageView(VK_NULL_HANDLE), m_sceneFramebuffer(VK_NULL_HANDLE), m_ssaoImage(VK_NULL_HANDLE), m_ssaoMemory(VK_NULL_HANDLE), m_ssaoImageView(VK_NULL_HANDLE), m_ssaoFramebuffer(VK_NULL_HANDLE), m_ssaoReady(false), m_smaaEdgeImage(VK_NULL_HANDLE), m_smaaEdgeMemory(VK_NULL_HANDLE), m_smaaEdgeImageView(VK_NULL_HANDLE), m_smaaEdgeFramebuffer(VK_NULL_HANDLE), m_smaaBlendWeightImage(VK_NULL_HANDLE), m_smaaBlendWeightMemory(VK_NULL_HANDLE), m_smaaBlendWeightImageView(VK_NULL_HANDLE), m_smaaBlendWeightFramebuffer(VK_NULL_HANDLE),
          m_depthImage(VK_NULL_HANDLE), m_depthMemory(VK_NULL_HANDLE), m_depthImageView(VK_NULL_HANDLE),
                    m_descriptorSetLayout(VK_NULL_HANDLE), m_postDescriptorSetLayout(VK_NULL_HANDLE),
                                        m_sampler(VK_NULL_HANDLE), m_postSampler(VK_NULL_HANDLE),
                                        m_pipelineLayout(VK_NULL_HANDLE), m_postPipelineLayout(VK_NULL_HANDLE), m_postPipeline(VK_NULL_HANDLE), m_postSmaaEdgePipeline(VK_NULL_HANDLE), m_postSmaaBlendWeightPipeline(VK_NULL_HANDLE), m_postSmaaNeighborhoodPipeline(VK_NULL_HANDLE), m_vertexShaderTlModule(VK_NULL_HANDLE),
                                                                                m_vertexShaderLmModule(VK_NULL_HANDLE), m_fragmentShaderModule(VK_NULL_HANDLE), m_postVertexShaderModule(VK_NULL_HANDLE), m_postFxaaFragmentShaderModule(VK_NULL_HANDLE), m_postSmaaEdgeFragmentShaderModule(VK_NULL_HANDLE), m_postSmaaBlendWeightFragmentShaderModule(VK_NULL_HANDLE), m_postSmaaNeighborhoodFragmentShaderModule(VK_NULL_HANDLE), m_postSsaoFragmentShaderModule(VK_NULL_HANDLE),
                    m_commandPool(VK_NULL_HANDLE), m_immediateCommandPool(VK_NULL_HANDLE), m_pendingImmediateUploadCommandBuffer(VK_NULL_HANDLE),
          m_immediateFence(VK_NULL_HANDLE), m_graphicsQueueFamilyIndex(kInvalidQueueFamilyIndex),
          m_presentQueueFamilyIndex(kInvalidQueueFamilyIndex), m_currentImageIndex(0),
                    m_frameBegun(false), m_renderPassActive(false), m_pendingDepthClear(false), m_verticalSyncEnabled(false), m_overlayPassPrepared(false),
                    m_defaultTexture(nullptr), m_samplerAnisotropySupported(false), m_maxSamplerAnisotropy(1.0f)
#if !RO_PLATFORM_WINDOWS && RO_ENABLE_QT6_UI
                  , m_qtVulkanInstance(nullptr)
#endif
    {
        m_bootstrap.backend = RenderBackendType::Vulkan;
        m_bootstrap.initHr = static_cast<int>(E_NOTIMPL);
        std::memset(&m_pendingClearColor, 0, sizeof(m_pendingClearColor));
                ResetModernFixedFunctionState(&m_pipelineState);
                m_boundTextures[0] = nullptr;
                m_boundTextures[1] = nullptr;
    }

    RenderBackendType GetBackendType() const override
    {
        return RenderBackendType::Vulkan;
    }

    bool GetQtUiRenderTargetInfo(QtUiRenderTargetInfo* outInfo) const override
    {
        if (outInfo) {
            *outInfo = MakeUnavailableQtUiRenderTargetInfo(RenderBackendType::Vulkan, m_renderWidth, m_renderHeight);
#if RO_HAS_VULKAN
            outInfo->graphicsInstance = VulkanDispatchHandleToVoidPtr(m_instance);
            outInfo->graphicsPhysicalDevice = VulkanDispatchHandleToVoidPtr(m_physicalDevice);
            outInfo->graphicsDevice = VulkanDispatchHandleToVoidPtr(m_device);
            outInfo->graphicsQueueOrContext = VulkanDispatchHandleToVoidPtr(m_graphicsQueue);
            outInfo->colorTarget = VulkanNonDispatchHandleToVoidPtr(m_sceneImage);
            outInfo->colorTargetView = VulkanNonDispatchHandleToVoidPtr(m_sceneImageView);
            outInfo->queueFamilyIndex = m_graphicsQueueFamilyIndex;
            outInfo->colorFormat = static_cast<uint32_t>(VK_FORMAT_B8G8R8A8_UNORM);
            outInfo->colorImageLayout = static_cast<uint32_t>(VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL);
            outInfo->available = m_instance != VK_NULL_HANDLE
                && m_physicalDevice != VK_NULL_HANDLE
                && m_device != VK_NULL_HANDLE
                && m_graphicsQueue != VK_NULL_HANDLE
                && m_sceneImage != VK_NULL_HANDLE
                && m_sceneImageView != VK_NULL_HANDLE
                && m_renderWidth > 0
                && m_renderHeight > 0
                && m_graphicsQueueFamilyIndex != kInvalidQueueFamilyIndex;
#endif
        }
        return outInfo && outInfo->available;
    }

    bool GetQtUiTextureTargetInfo(const CTexture* texture, QtUiRenderTargetInfo* outInfo) const override
    {
        if (outInfo) {
            *outInfo = MakeUnavailableQtUiRenderTargetInfo(RenderBackendType::Vulkan, m_renderWidth, m_renderHeight);
#if RO_HAS_VULKAN
            const VulkanTextureHandle* textureHandle = GetVulkanTextureHandle(texture);
            outInfo->graphicsInstance = VulkanDispatchHandleToVoidPtr(m_instance);
            outInfo->graphicsPhysicalDevice = VulkanDispatchHandleToVoidPtr(m_physicalDevice);
            outInfo->graphicsDevice = VulkanDispatchHandleToVoidPtr(m_device);
            outInfo->graphicsQueueOrContext = VulkanDispatchHandleToVoidPtr(m_graphicsQueue);
            outInfo->queueFamilyIndex = m_graphicsQueueFamilyIndex;
            outInfo->colorFormat = static_cast<uint32_t>(VK_FORMAT_B8G8R8A8_UNORM);
            if (textureHandle) {
                if (textureHandle->m_layout == VK_IMAGE_LAYOUT_UNDEFINED) {
                    VulkanRenderDevice* mutableThis = const_cast<VulkanRenderDevice*>(this);
                    VulkanTextureHandle* mutableTextureHandle = const_cast<VulkanTextureHandle*>(textureHandle);
                    if (!mutableThis->InitializeTextureHandleLayout(mutableTextureHandle, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL)) {
                        return false;
                    }
                }
                outInfo->colorTarget = VulkanNonDispatchHandleToVoidPtr(textureHandle->m_image);
                outInfo->colorTargetView = VulkanNonDispatchHandleToVoidPtr(textureHandle->m_view);
                outInfo->width = textureHandle->m_width;
                outInfo->height = textureHandle->m_height;
                outInfo->colorImageLayout = static_cast<uint32_t>(textureHandle->m_layout);
                outInfo->available = m_instance != VK_NULL_HANDLE
                    && m_physicalDevice != VK_NULL_HANDLE
                    && m_device != VK_NULL_HANDLE
                    && m_graphicsQueue != VK_NULL_HANDLE
                    && textureHandle->m_image != VK_NULL_HANDLE
                    && textureHandle->m_view != VK_NULL_HANDLE
                    && textureHandle->m_layout != VK_IMAGE_LAYOUT_UNDEFINED
                    && textureHandle->m_width > 0
                    && textureHandle->m_height > 0
                    && m_graphicsQueueFamilyIndex != kInvalidQueueFamilyIndex;
            }
#endif
        }
        return outInfo && outInfo->available;
    }

    bool Initialize(HWND hwnd, RenderBackendBootstrapResult* outResult) override
    {
        Shutdown();
        m_hwnd = hwnd;
        RefreshRenderSize();

        m_bootstrap.backend = RenderBackendType::Vulkan;
        m_bootstrap.initHr = static_cast<int>(VK_ERROR_INITIALIZATION_FAILED);

        if (!m_hwnd || m_renderWidth <= 0 || m_renderHeight <= 0) {
            m_bootstrap.initHr = static_cast<int>(VK_ERROR_INITIALIZATION_FAILED);
            if (outResult) {
                *outResult = m_bootstrap;
            }
            return false;
        }

        if (!LoadVulkanLoader()) {
            m_bootstrap.initHr = static_cast<int>(E_NOINTERFACE);
            if (outResult) {
                *outResult = m_bootstrap;
            }
            return false;
        }

        if (!CreateInstance()) {
            if (outResult) {
                *outResult = m_bootstrap;
            }
            Shutdown();
            return false;
        }
        if (!CreateSurface()) {
            if (outResult) {
                *outResult = m_bootstrap;
            }
            Shutdown();
            return false;
        }
        if (!PickPhysicalDevice()) {
            if (outResult) {
                *outResult = m_bootstrap;
            }
            Shutdown();
            return false;
        }
        if (!CreateLogicalDevice()) {
            if (outResult) {
                *outResult = m_bootstrap;
            }
            Shutdown();
            return false;
        }
        if (!CreateCommandPool()) {
            if (outResult) {
                *outResult = m_bootstrap;
            }
            Shutdown();
            return false;
        }
        if (!CreateSyncObjects()) {
            if (outResult) {
                *outResult = m_bootstrap;
            }
            Shutdown();
            return false;
        }
        if (!CreatePipelineResources()) {
            if (outResult) {
                *outResult = m_bootstrap;
            }
            Shutdown();
            return false;
        }
        if (!CreateSwapChainResources(VK_NULL_HANDLE)) {
            if (outResult) {
                *outResult = m_bootstrap;
            }
            Shutdown();
            return false;
        }

        m_bootstrap.initHr = static_cast<int>(VK_SUCCESS);
        DbgLog("[Render] Initialized backend '%s' with %ux%u swapchain.\n",
            GetRenderBackendName(RenderBackendType::Vulkan),
            static_cast<unsigned int>(m_swapChainExtent.width),
            static_cast<unsigned int>(m_swapChainExtent.height));

        if (outResult) {
            *outResult = m_bootstrap;
        }
        return true;
    }

    void Shutdown() override
    {
#if RO_PLATFORM_LINUX
        m_presenter.Stop();
        m_usePresenter = false;
#endif
        if (m_device != VK_NULL_HANDLE) {
            vkDeviceWaitIdle(m_device);
        }
        DiscardPendingImmediateUploadBatch();
        for (auto& frame : m_frames) {
            if (frame.timer.pool) frame.timer.destroy(m_device, frame.timer.pool, nullptr);
            frame.timer = {};
            ReleaseUploadPages(frame.texturePages);
            ReleaseUploadPages(frame.vertexPages);
            ReleaseUploadPages(frame.indexPages);
            if (frame.available) vkDestroySemaphore(m_device, frame.available, nullptr);
            if (frame.fence) vkDestroyFence(m_device, frame.fence, nullptr);
            frame.available = VK_NULL_HANDLE;
            frame.fence = VK_NULL_HANDLE;
        }
        m_frameIndex = 0;
        ReleaseUploadPages(m_recordingMapPages);
        ReleaseUploadPages(m_submittedMapPages);
        ReleaseAllTrackedTextures();
        DestroySwapChainResources();
        DestroyPipelineResources();

        if (m_device != VK_NULL_HANDLE && m_immediateFence != VK_NULL_HANDLE) {
            vkDestroyFence(m_device, m_immediateFence, nullptr);
            m_immediateFence = VK_NULL_HANDLE;
        }
        if (m_device != VK_NULL_HANDLE && m_immediateCommandPool != VK_NULL_HANDLE) {
            vkDestroyCommandPool(m_device, m_immediateCommandPool, nullptr);
            m_immediateCommandPool = VK_NULL_HANDLE;
        }
        if (m_device != VK_NULL_HANDLE && m_commandPool != VK_NULL_HANDLE) {
            vkDestroyCommandPool(m_device, m_commandPool, nullptr);
            m_commandPool = VK_NULL_HANDLE;
        }
        if (m_device != VK_NULL_HANDLE && m_x11BlitBuffer != VK_NULL_HANDLE) {
            vkDestroyBuffer(m_device, m_x11BlitBuffer, nullptr);
            vkFreeMemory(m_device, m_x11BlitMemory, nullptr);
            m_x11BlitBuffer = VK_NULL_HANDLE;
            m_x11BlitMemory = VK_NULL_HANDLE;
            m_x11BlitBytes = 0;
        }

        m_billboards = {};
        m_mapTextures = {};
        // Qt still uses the shared device and instance until FinishQtShutdown.
#if RO_PLATFORM_WINDOWS || !RO_ENABLE_QT6_UI
        if (m_device != VK_NULL_HANDLE) {
            vkDestroyDevice(m_device, nullptr);
            m_device = VK_NULL_HANDLE;
        }
        if (m_surface != VK_NULL_HANDLE && m_instance != VK_NULL_HANDLE) {
            vkDestroySurfaceKHR(m_instance, m_surface, nullptr);
            m_surface = VK_NULL_HANDLE;
        }
        if (m_instance != VK_NULL_HANDLE) {
            vkDestroyInstance(m_instance, nullptr);
            m_instance = VK_NULL_HANDLE;
        }
#endif

        m_hwnd = nullptr;
        m_renderWidth = 0;
        m_renderHeight = 0;
        m_swapChainFormat = VK_FORMAT_UNDEFINED;
        m_swapChainExtent = {};
        m_bootstrap.backend = RenderBackendType::Vulkan;
        m_bootstrap.initHr = static_cast<int>(E_NOTIMPL);
        m_physicalDevice = VK_NULL_HANDLE;
        m_graphicsQueue = VK_NULL_HANDLE;
        m_presentQueue = VK_NULL_HANDLE;
        m_graphicsQueueFamilyIndex = kInvalidQueueFamilyIndex;
        m_presentQueueFamilyIndex = kInvalidQueueFamilyIndex;
        m_currentImageIndex = 0;
        m_transferPending = false;
        m_frameBegun = false;
        m_renderPassActive = false;
        m_pendingDepthClear = false;
        m_overlayPassPrepared = false;
        std::memset(&m_pendingClearColor, 0, sizeof(m_pendingClearColor));
        ResetModernFixedFunctionState(&m_pipelineState);
        m_boundTextures[0] = nullptr;
        m_boundTextures[1] = nullptr;
        m_defaultTexture = nullptr;
        m_texturePositions.clear();
        m_liveTextures.clear();
        m_samplerAnisotropySupported = false;
        m_maxSamplerAnisotropy = 1.0f;
    }

    void RefreshRenderSize() override
    {
        if (!m_hwnd) {
            m_renderWidth = 0;
            m_renderHeight = 0;
            return;
        }

        RECT clientRect{};
        GetClientRect(m_hwnd, &clientRect);
        const int newWidth = (std::max)(1, static_cast<int>(clientRect.right - clientRect.left));
        const int newHeight = (std::max)(1, static_cast<int>(clientRect.bottom - clientRect.top));
        if (newWidth != m_renderWidth || newHeight != m_renderHeight) {
            m_renderWidth = newWidth;
            m_renderHeight = newHeight;
            if (m_device != VK_NULL_HANDLE && m_swapChain != VK_NULL_HANDLE) {
                ResizeSwapChain();
            }
        }
    }

    int GetRenderWidth() const override { return m_renderWidth; }
    int GetRenderHeight() const override { return m_renderHeight; }
    HWND GetWindowHandle() const override { return m_hwnd; }
    IDirect3DDevice7* GetLegacyDevice() const override { return nullptr; }

    int ClearColor(unsigned int color) override
    {
        m_pendingClearColor.float32[0] = static_cast<float>((color >> 16) & 0xFFu) / 255.0f;
        m_pendingClearColor.float32[1] = static_cast<float>((color >> 8) & 0xFFu) / 255.0f;
        m_pendingClearColor.float32[2] = static_cast<float>(color & 0xFFu) / 255.0f;
        m_pendingClearColor.float32[3] = static_cast<float>((color >> 24) & 0xFFu) / 255.0f;
        // CPU render-list construction and retained Qt overlays do not use
        // the command buffer. Defer acquisition until the first transfer,
        // external writer, draw or present.
        if (PriorFrameBusy() && VulkanSceneResourcesMatch()) {
            m_transferPending = true;
            return 0;
        }
        return EnsureTransferFrameStarted() ? 0 : -1;
    }

    int ClearDepth() override
    {
        m_pendingDepthClear = true;
        return 0;
    }

    bool IsFxaaEnabled() const
    {
        return GetCachedGraphicsSettings().antiAliasing == AntiAliasingMode::FXAA;
    }

    // Specialization constant 0 in vulkan_post_smaa.hlsl. Upscaling a
    // smaller scene reuses weights, so keep its lower resolution pass.
    static uint32_t SmaaResolveMode(VkExtent2D scene, VkExtent2D output)
    {
        if (scene.width == output.width && scene.height == output.height) return 1;
        if (scene.width >= output.width && scene.height >= output.height) return 2;
        return 0;
    }

    bool IsSmaaEnabled() const
    {
        return GetCachedGraphicsSettings().antiAliasing == AntiAliasingMode::SMAA;
    }

    bool IsScenePostProcessEnabled() const
    {
        const AntiAliasingMode mode = GetCachedGraphicsSettings().antiAliasing;
        return mode == AntiAliasingMode::FXAA || mode == AntiAliasingMode::SMAA;
    }

    bool ShouldUseVulkanFxaaPostProcess() const
    {
        return IsFxaaEnabled();
    }

    int Present(bool vertSync) override
    {
        if (!BeginPendingTransfers() || !m_device || !m_swapChain || !m_frameBegun) {
            DbgLog("[Render][Vulkan] Present skipped device=%p swapChain=%p frameBegun=%d\n",
                m_device,
                m_swapChain,
                m_frameBegun ? 1 : 0);
            return -1;
        }

        const bool presentModeChanged = m_verticalSyncEnabled != vertSync;
        if (presentModeChanged) {
            m_verticalSyncEnabled = vertSync;
        }

        if (m_sceneImage != VK_NULL_HANDLE && !m_overlayPassPrepared && !m_backBufferUploaded) {
            if (!PrepareOverlayPass()) {
                m_frameBegun = false;
                return -1;
            }
        }

        if (m_renderPassActive) {
            vkCmdEndRenderPass(GetCurrentCommandBuffer());
            m_renderPassActive = false;
            if (m_currentImageIndex < m_swapChainImageLayouts.size()) {
                m_swapChainImageLayouts[m_currentImageIndex] = VK_IMAGE_LAYOUT_PRESENT_SRC_KHR;
            }
        }

        // Opt-in GPU fixture capture. WSL's X server has no DRI3, so Vulkan present
        // never reaches the window and the same readback is copied in with XPutImage.
        VkBuffer captureBuffer=VK_NULL_HANDLE;VkDeviceMemory captureMemory=VK_NULL_HANDLE;
        const char* capturePath = std::getenv(ro::scene::referenceCapture
            ? "RO_HEAL_PREVIEW_REFERENCE_OUT" : "RO_HEAL_PREVIEW_OUT");
        const bool wantCapture = capturePath && m_fixtureCaptureSupported && !std::getenv("RO_HEAL_PREVIEW_BENCH");
        const auto releaseCapture=[&] {
            if(captureBuffer!=VK_NULL_HANDLE)vkDestroyBuffer(m_device,captureBuffer,nullptr);
            if(captureMemory!=VK_NULL_HANDLE)vkFreeMemory(m_device,captureMemory,nullptr);
            captureBuffer=VK_NULL_HANDLE;captureMemory=VK_NULL_HANDLE;
        };
        const VkDeviceSize captureBytes=static_cast<VkDeviceSize>(m_swapChainExtent.width)*m_swapChainExtent.height*4;
        VkBuffer readbackBuffer = VK_NULL_HANDLE;
        VkDeviceMemory readbackMemory = VK_NULL_HANDLE;
        if (vkCmdCopyImageToBuffer && (wantCapture || m_x11SoftwarePresent)) {
            if (m_x11SoftwarePresent && EnsureX11Readback(captureBytes)) {
                readbackBuffer = m_x11BlitBuffer;
                readbackMemory = m_x11BlitMemory;
            } else if (wantCapture && CreateHostVisibleBuffer(captureBytes,VK_BUFFER_USAGE_TRANSFER_DST_BIT,&captureBuffer,&captureMemory)) {
                readbackBuffer = captureBuffer;
                readbackMemory = captureMemory;
            }
        }
        if (readbackBuffer != VK_NULL_HANDLE) {
            TransitionCurrentSwapChainImage(VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL,VK_ACCESS_TRANSFER_READ_BIT,VK_PIPELINE_STAGE_TRANSFER_BIT);
            VkBufferImageCopy copy{};copy.imageSubresource.aspectMask=VK_IMAGE_ASPECT_COLOR_BIT;copy.imageSubresource.layerCount=1;
            copy.imageExtent={m_swapChainExtent.width,m_swapChainExtent.height,1};
            vkCmdCopyImageToBuffer(GetCurrentCommandBuffer(),m_swapChainImages[m_currentImageIndex],VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL,readbackBuffer,1,&copy);
            TransitionCurrentSwapChainImage(VK_IMAGE_LAYOUT_PRESENT_SRC_KHR,0,VK_PIPELINE_STAGE_BOTTOM_OF_PIPE_BIT);
        }
        EndGpuPass(m_overlayPassPrepared ? GpuPass::Overlay : GpuPass::Scene);
        const VkResult endResult = vkEndCommandBuffer(GetCurrentCommandBuffer());
        if (endResult != VK_SUCCESS) {
            releaseCapture();
            DbgError("[Render][Vulkan] vkEndCommandBuffer failed: %d\n", static_cast<int>(endResult));
            m_bootstrap.initHr = static_cast<int>(endResult);
            m_frameBegun = false;
            return -1;
        }

        // Reacquiring this image orders reuse of its previous presentation wait.
        const VkSemaphore renderFinished = m_renderFinishedSemaphores[m_currentImageIndex];
        // The first swapchain use can also be the scaled scene blit.
        const VkPipelineStageFlags waitStage = VK_PIPELINE_STAGE_TRANSFER_BIT | VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT;
        VkSubmitInfo submitInfo{};
        submitInfo.sType = VK_STRUCTURE_TYPE_SUBMIT_INFO;
        submitInfo.waitSemaphoreCount = 1;
        submitInfo.pWaitSemaphores = &Frame().available;
        submitInfo.pWaitDstStageMask = &waitStage;
        const VkCommandBuffer commandBuffer = GetCurrentCommandBuffer();
        submitInfo.commandBufferCount = 1;
        submitInfo.pCommandBuffers = &commandBuffer;
        submitInfo.signalSemaphoreCount = 1;
        submitInfo.pSignalSemaphores = &renderFinished;

        // Acquire can return OUT_OF_DATE without ever submitting a frame.
        // Leave the fence signalled until there is work ready to signal it again.
        const double resetFenceStartMs = VulkanNowMs();
        VkResult result = vkResetFences(m_device, 1, &Frame().fence);
        g_vulkanPerfStats.frameResetFenceMs += VulkanNowMs() - resetFenceStartMs;
        if (result != VK_SUCCESS) {
            DbgError("[Render][Vulkan] vkResetFences(frame) failed: %d\n", static_cast<int>(result));
            m_bootstrap.initHr = static_cast<int>(result);
            releaseCapture();
            m_frameBegun = false;
            return -1;
        }
        const double submitStartMs = VulkanNowMs();
        result = vkQueueSubmit(m_graphicsQueue, 1, &submitInfo, Frame().fence);
        const double elapsedSubmitMs = VulkanNowMs() - submitStartMs;
        g_vulkanPerfStats.presentSubmitMs += elapsedSubmitMs;
        g_vulkanPerfStats.peakSubmitMs = (std::max)(g_vulkanPerfStats.peakSubmitMs, elapsedSubmitMs);
        if (result != VK_SUCCESS) {
            releaseCapture();
            DbgError("[Render][Vulkan] vkQueueSubmit failed: %d\n", static_cast<int>(result));
            m_bootstrap.initHr = static_cast<int>(result);
            m_frameBegun = false;
            return -1;
        }

        Frame().timer.pending = Frame().timer.recording;
        if (readbackBuffer != VK_NULL_HANDLE) {
            vkWaitForFences(m_device,1,&Frame().fence,VK_TRUE,UINT64_MAX);void* pixels=nullptr;
            if (vkMapMemory(m_device,readbackMemory,0,captureBytes,0,&pixels)==VK_SUCCESS) {
                if (wantCapture) {
                    FILE* file=std::fopen(capturePath,"wb");
                    if (file) {
                        BITMAPFILEHEADER header{};header.bfType=0x4D42;header.bfOffBits=54;header.bfSize=54+static_cast<DWORD>(captureBytes);
                        BITMAPINFOHEADER info{};info.biSize=40;info.biWidth=m_swapChainExtent.width;info.biHeight=-static_cast<LONG>(m_swapChainExtent.height);info.biPlanes=1;info.biBitCount=32;
                        std::vector<unsigned int> colors(static_cast<size_t>(captureBytes/4));std::memcpy(colors.data(),pixels,static_cast<size_t>(captureBytes));
                        if (m_swapChainFormat==VK_FORMAT_R8G8B8A8_UNORM||m_swapChainFormat==VK_FORMAT_R8G8B8A8_SRGB)
                            for(auto& color:colors)color=(color&0xFF00FF00u)|((color&255u)<<16)|((color>>16)&255u);
                        std::fwrite(&header,sizeof(header),1,file);std::fwrite(&info,sizeof(info),1,file);std::fwrite(colors.data(),static_cast<size_t>(captureBytes),1,file);std::fclose(file);
                        DbgLog("[HealPreview] captured GPU frame '%s'\n",capturePath);
                    }
                }
                BlitSwapChainReadbackToX11(pixels, static_cast<int>(captureBytes));
                vkUnmapMemory(m_device,readbackMemory);
            }
            releaseCapture();
        }
        const double presentStartMs = VulkanNowMs();
        double elapsedPresentMs = 0;
#if RO_PLATFORM_LINUX
        if (m_usePresenter) {
            // The previous job completes before its frame slot is recycled.
            // Report the actual driver call separately from producer waiting.
            result = m_presenter.Submit({m_device, m_presentQueue, m_swapChain,
                m_currentImageIndex, renderFinished, Frame().fence}, elapsedPresentMs);
            g_vulkanPerfStats.presenterWaitMs += VulkanNowMs() - presentStartMs;
        } else
#endif
        {
            VkPresentInfoKHR presentInfo{};
            presentInfo.sType = VK_STRUCTURE_TYPE_PRESENT_INFO_KHR;
            presentInfo.waitSemaphoreCount = 1;
            presentInfo.pWaitSemaphores = &renderFinished;
            presentInfo.swapchainCount = 1;
            presentInfo.pSwapchains = &m_swapChain;
            presentInfo.pImageIndices = &m_currentImageIndex;
            result = vkQueuePresentKHR(m_presentQueue, &presentInfo);
            elapsedPresentMs = VulkanNowMs() - presentStartMs;
        }
        g_vulkanPerfStats.presentQueuePresentMs += elapsedPresentMs;
        g_vulkanPerfStats.peakPresentMs = (std::max)(g_vulkanPerfStats.peakPresentMs, elapsedPresentMs);

        m_frameBegun = false;
        m_pendingDepthClear = false;
        m_overlayPassPrepared = false;

        if (result == VK_ERROR_OUT_OF_DATE_KHR || result == VK_SUBOPTIMAL_KHR) {
            g_vulkanPerfStats.presentedFrames += 1;
            MaybeLogVulkanPerfStats();
            ResizeSwapChain();
            return 0;
        }
        if (result != VK_SUCCESS) {
            DbgError("[Render][Vulkan] vkQueuePresentKHR failed: %d\n", static_cast<int>(result));
            m_bootstrap.initHr = static_cast<int>(result);
            return -1;
        }

        if (presentModeChanged) {
            ResizeSwapChain();
        }

        // Throttle before the next input poll. Otherwise simulation could start
        // a third frame while both GPU slots are still occupied.
        if (kFramesInFlight > 1) {
            const double start = VulkanNowMs();
            result = vkWaitForFences(m_device, 1, &m_frames[NextFrameIndex()].fence, VK_TRUE, UINT64_MAX);
            const double elapsed = VulkanNowMs() - start;
            g_vulkanPerfStats.frameFenceWaitMs += elapsed;
            g_vulkanPerfStats.peakFenceMs = (std::max)(g_vulkanPerfStats.peakFenceMs, elapsed);
            if (result != VK_SUCCESS) {
                m_bootstrap.initHr = static_cast<int>(result);
                return -1;
            }
        }

        g_vulkanPerfStats.presentedFrames += 1;
        MaybeLogVulkanPerfStats();
        return vertSync ? 1 : 0;
    }

    bool UpdateBackBufferFromMemory(const void* bgraPixels, int width, int height, int pitch) override
    {
        const double uploadStartMs = VulkanNowMs();
        if (!bgraPixels || width <= 0 || height <= 0 || pitch <= 0) {
            return false;
        }
        if (width != m_renderWidth || height != m_renderHeight) {
            return false;
        }
        if (!EnsureTransferFrameStarted()) {
            return false;
        }

        const VkDeviceSize uploadSize = static_cast<VkDeviceSize>(width) * static_cast<VkDeviceSize>(height) * sizeof(unsigned int);
        VkBuffer stagingBuffer = VK_NULL_HANDLE;
        VkDeviceMemory stagingMemory = VK_NULL_HANDLE;
        const double stageAllocStartMs = VulkanNowMs();
        if (!CreateStagingBuffer(uploadSize, &stagingBuffer, &stagingMemory)) {
            return false;
        }
        g_vulkanPerfStats.backBufferStageAllocMs += VulkanNowMs() - stageAllocStartMs;

        const double mapCopyStartMs = VulkanNowMs();
        void* mapped = nullptr;
        VkResult result = vkMapMemory(m_device, stagingMemory, 0, uploadSize, 0, &mapped);
        if (result != VK_SUCCESS || !mapped) {
            if (mapped) {
                vkUnmapMemory(m_device, stagingMemory);
            }
            vkDestroyBuffer(m_device, stagingBuffer, nullptr);
            vkFreeMemory(m_device, stagingMemory, nullptr);
            m_bootstrap.initHr = static_cast<int>(result);
            return false;
        }

        unsigned char* dstBytes = static_cast<unsigned char*>(mapped);
        const size_t dstPitch = static_cast<size_t>(width) * sizeof(unsigned int);
        for (int row = 0; row < height; ++row) {
            const unsigned char* srcRow = static_cast<const unsigned char*>(bgraPixels) + static_cast<size_t>(row) * static_cast<size_t>(pitch);
            std::memcpy(dstBytes + static_cast<size_t>(row) * dstPitch, srcRow, dstPitch);
        }
        vkUnmapMemory(m_device, stagingMemory);
        g_vulkanPerfStats.backBufferMapCopyMs += VulkanNowMs() - mapCopyStartMs;

        if (!TransitionCurrentSwapChainImage(
                VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL,
                VK_ACCESS_TRANSFER_WRITE_BIT,
                VK_PIPELINE_STAGE_TRANSFER_BIT)) {
            vkDestroyBuffer(m_device, stagingBuffer, nullptr);
            vkFreeMemory(m_device, stagingMemory, nullptr);
            return false;
        }

        VkBufferImageCopy copyRegion{};
        copyRegion.bufferOffset = 0;
        copyRegion.bufferRowLength = static_cast<uint32_t>(width);
        copyRegion.bufferImageHeight = static_cast<uint32_t>(height);
        copyRegion.imageSubresource.aspectMask = VK_IMAGE_ASPECT_COLOR_BIT;
        copyRegion.imageSubresource.mipLevel = 0;
        copyRegion.imageSubresource.baseArrayLayer = 0;
        copyRegion.imageSubresource.layerCount = 1;
        copyRegion.imageOffset = { 0, 0, 0 };
        copyRegion.imageExtent.width = static_cast<uint32_t>(width);
        copyRegion.imageExtent.height = static_cast<uint32_t>(height);
        copyRegion.imageExtent.depth = 1;
        vkCmdCopyBufferToImage(
            GetCurrentCommandBuffer(),
            stagingBuffer,
            m_swapChainImages[m_currentImageIndex],
            VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL,
            1,
            &copyRegion);

        if (!TransitionCurrentSwapChainImage(
                VK_IMAGE_LAYOUT_PRESENT_SRC_KHR,
                0,
                VK_PIPELINE_STAGE_BOTTOM_OF_PIPE_BIT)) {
            vkDestroyBuffer(m_device, stagingBuffer, nullptr);
            vkFreeMemory(m_device, stagingMemory, nullptr);
            return false;
        }

        Frame().releaseBuffers.push_back(stagingBuffer);
        Frame().releaseMemory.push_back(stagingMemory);
        // The CPU-composed frame was copied directly to the acquired image.
        // It has no scene render pass for Present to finish.
        m_backBufferUploaded = true;
        g_vulkanPerfStats.backBufferUploads += 1;
        g_vulkanPerfStats.backBufferUploadMs += VulkanNowMs() - uploadStartMs;
        return true;
    }

    bool BeginScene() override { return EnsureFrameStarted(); }
    bool PrepareOverlayPass() override
    {
        if (m_sceneImage == VK_NULL_HANDLE) {
            return true;
        }
        if (!m_frameBegun || m_overlayPassPrepared) {
            return m_overlayPassPrepared;
        }
        if (!m_renderPassActive || m_sceneImage == VK_NULL_HANDLE || m_overlayRenderPass == VK_NULL_HANDLE
            || m_currentImageIndex >= m_framebuffers.size() || m_currentImageIndex >= m_swapChainImages.size()) {
            return false;
        }

        VkCommandBuffer commandBuffer = GetCurrentCommandBuffer();
        if (commandBuffer == VK_NULL_HANDLE) {
            return false;
        }

        vkCmdEndRenderPass(commandBuffer);
        m_renderPassActive = false;

        EndGpuPass(GpuPass::Scene);
        VkImage postSourceImage = m_sceneImage;
        VkImageView postSourceView = m_sceneImageView;
        const GraphicsSettings& screenSettings = GetCachedGraphicsSettings();
        unsigned int screenFlags = ResolveScreenEffectFlags(m_ssaoMaskActive,
            screenSettings.confusionWaves, g_session.m_isEffectOn, g_world.m_player ? g_world.m_player->m_healthState : 0,
            g_world.m_player && g_session.IsStatusIconActive(34));
        // The low three bits are reserved for SSAO and status effects.
        // Leave the entire pass bypassed when all effects are disabled.
        if (screenSettings.needsColorPass())
            screenFlags |= 8u | (screenSettings.sharpening << 4) | (screenSettings.bloom << 6);

        const bool useScreenPass = m_ssaoReady && screenFlags != 0;
        if (useScreenPass) {
            if (!TransitionImage(
                    m_sceneImage,
                    VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL,
                    VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL,
                    VK_ACCESS_SHADER_READ_BIT,
                    VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT)) {
                return false;
            }
            VkDescriptorSet ssaoDescriptorSet = AllocatePostDescriptorSet(m_sceneImageView, m_depthImageView, true);
            if (ssaoDescriptorSet == VK_NULL_HANDLE
                || !BeginFullscreenPostRenderPass(m_intermediatePass, m_ssaoFramebuffer, m_sceneExtent)) {
                return false;
            }
            ModernDrawConstants ssaoConstants{};
            ssaoConstants.screenWidth = static_cast<float>((std::max)(1u, m_sceneExtent.width));
            ssaoConstants.screenHeight = static_cast<float>((std::max)(1u, m_sceneExtent.height));
            // Bit 8 keeps actor coverage in scene alpha until the SMAA edge pass.
            ssaoConstants.flags = screenFlags | (IsSmaaEnabled() ? 0x100u : 0u);
            ssaoConstants.alphaRef = static_cast<float>(timeGetTime() % 8640u) * (7.0f / 24.0f) * (3.14159265f / 180.0f);
            ssaoConstants.fogStart = 0.5f; // Blindness center, normalized to the world viewport.
            ssaoConstants.fogEnd = 0.5f;
            ssaoConstants.fogColorR = (std::min)(ssaoConstants.screenWidth, ssaoConstants.screenHeight) * 0.25f;
            // Menu frames also run this pass, even after the world has been torn down.
            CGameMode* gameMode = g_modeMgr.GetCurrentGameMode();
            // The screen shader shares the world push-constant layout.
            ssaoConstants.fogColorG = screenSettings.aoStrength / 100.0f;
            const float distance = gameMode && gameMode->m_view ? gameMode->m_view->GetCameraDistance() : 500.0f;
            ssaoConstants.fogColorB = std::clamp(ssaoConstants.screenHeight / 1080.0f *
                500.0f / (std::max)(distance, 1.0f), 0.5f, 4.0f);
            ssaoConstants.padding[0] = 100.0f / screenSettings.gammaPercent;
            ssaoConstants.padding[1] = screenSettings.contrast / 100.0f;
            ssaoConstants.padding[2] = screenSettings.vibrancy / 100.0f;
            if ((screenFlags & 4u) && g_world.m_player && gameMode && gameMode->m_view) {
                const matrix& view = gameMode->m_view->GetViewMatrix();
                const auto project = [&](const vector3d& pos, float* x, float* y) {
                    const float z = pos.x*view.m[0][2]+pos.y*view.m[1][2]+pos.z*view.m[2][2]+view.m[3][2];
                    if (!std::isfinite(z) || z <= 10.0f) return false;
                    *x = g_renderer.m_xoffset + (pos.x*view.m[0][0]+pos.y*view.m[1][0]+pos.z*view.m[2][0]+view.m[3][0])*g_renderer.m_hpc/z;
                    *y = g_renderer.m_yoffset + (pos.x*view.m[0][1]+pos.y*view.m[1][1]+pos.z*view.m[2][1]+view.m[3][1])*g_renderer.m_vpc/z;
                    return std::isfinite(*x) && std::isfinite(*y);
                };
                const vector3d pos = g_world.m_player->m_pos;
                float cx=0, cy=0;
                if (project(pos, &cx, &cy)) {
                    const float width = static_cast<float>((std::max)(1, m_renderWidth));
                    const float height = static_cast<float>((std::max)(1, m_renderHeight));
                    ssaoConstants.fogStart = cx / width;
                    ssaoConstants.fogEnd = cy / height;
                    const float cell = g_world.m_attr ? static_cast<float>(g_world.m_attr->m_zoom) : 5.0f;
                    float cellPixels = 0.0f;
                    for (const vector3d offset : { vector3d{pos.x+cell,pos.y,pos.z}, vector3d{pos.x,pos.y,pos.z+cell} }) {
                        float x=0, y=0;
                        if (project(offset, &x, &y)) cellPixels = (std::max)(cellPixels, std::hypot(x-cx,y-cy));
                    }
                    if (cellPixels > 0) ssaoConstants.fogColorR = 5.0f * cellPixels * ssaoConstants.screenWidth / width;
                }
            }
            const bool colorOnly = (screenFlags & 15u) == 8u && screenSettings.bloom == 0;
            if (!colorOnly) {
                vkCmdPushConstants(commandBuffer, m_postPipelineLayout, VK_SHADER_STAGE_FRAGMENT_BIT,
                    sizeof(ModernDrawConstants), sizeof(m_actorTiles), &m_actorTiles);
            }
            DrawFullscreenPostPass(m_screenPipelines[colorOnly ? kColorOnly : screenSettings.aoQuality],
                ssaoDescriptorSet, ssaoConstants);
            vkCmdEndRenderPass(commandBuffer);
            EndGpuPass(GpuPass::Screen);
            if (!TransitionImage(
                    m_ssaoImage,
                    VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL,
                    VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL,
                    VK_ACCESS_SHADER_READ_BIT,
                    VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT)) {
                return false;
            }
            postSourceImage = m_ssaoImage;
            postSourceView = m_ssaoImageView;
        }

        if (!IsFxaaEnabled() && !IsSmaaEnabled()) {
            if (vkCmdBlitImage == nullptr
                || !TransitionImage(
                    postSourceImage,
                    useScreenPass ? VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL : VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL,
                    VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL,
                    VK_ACCESS_TRANSFER_READ_BIT,
                    VK_PIPELINE_STAGE_TRANSFER_BIT)
                || !TransitionCurrentSwapChainImage(
                    VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL,
                    VK_ACCESS_TRANSFER_WRITE_BIT,
                    VK_PIPELINE_STAGE_TRANSFER_BIT)) {
                return false;
            }

            VkImageBlit blitRegion{};
            blitRegion.srcSubresource.aspectMask = VK_IMAGE_ASPECT_COLOR_BIT;
            blitRegion.srcSubresource.layerCount = 1;
            blitRegion.srcOffsets[1].x = static_cast<int32_t>(m_sceneExtent.width);
            blitRegion.srcOffsets[1].y = static_cast<int32_t>(m_sceneExtent.height);
            blitRegion.srcOffsets[1].z = 1;
            blitRegion.dstSubresource.aspectMask = VK_IMAGE_ASPECT_COLOR_BIT;
            blitRegion.dstSubresource.layerCount = 1;
            blitRegion.dstOffsets[1].x = static_cast<int32_t>(m_swapChainExtent.width);
            blitRegion.dstOffsets[1].y = static_cast<int32_t>(m_swapChainExtent.height);
            blitRegion.dstOffsets[1].z = 1;
            vkCmdBlitImage(
                commandBuffer,
                postSourceImage,
                VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL,
                m_swapChainImages[m_currentImageIndex],
                VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL,
                1,
                &blitRegion,
                VK_FILTER_LINEAR);
            if (!TransitionCurrentSwapChainImage(
                    VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL,
                    VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT,
                    VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT)
                || !BeginFullscreenPostRenderPass(m_overlayRenderPass, m_framebuffers[m_currentImageIndex], m_swapChainExtent)) {
                return false;
            }
            EndGpuPass(GpuPass::Resolve);
            m_renderPassActive = true;
            m_overlayPassPrepared = true;
            return true;
        }

        if (!useScreenPass && !TransitionImage(
                m_sceneImage,
                VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL,
                VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL,
                VK_ACCESS_SHADER_READ_BIT,
                VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT)) {
            return false;
        }

        if (!TransitionCurrentSwapChainImage(
                VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL,
                VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT,
                VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT)) {
            return false;
        }

        const VkExtent2D sourceExtent = m_sceneExtent.width > 0 ? m_sceneExtent : m_swapChainExtent;
        ModernDrawConstants constants{};
        constants.screenWidth = static_cast<float>((std::max)(1u, sourceExtent.width));
        constants.screenHeight = static_cast<float>((std::max)(1u, sourceExtent.height));

        if (IsSmaaEnabled()) {
            const bool fusedResolve = SmaaResolveMode(sourceExtent, m_swapChainExtent) != 0;
            if (!m_smaaEdgeImage || !m_smaaEdgeImageView || !m_smaaEdgeFramebuffer
                || !m_postSmaaEdgePipeline || !m_postSmaaNeighborhoodPipeline) {
                return false;
            }

            VkDescriptorSet edgeDescriptorSet = AllocatePostDescriptorSet(postSourceView, VK_NULL_HANDLE);
            if (edgeDescriptorSet == VK_NULL_HANDLE || !BeginFullscreenPostRenderPass(m_intermediatePass, m_smaaEdgeFramebuffer, m_sceneExtent)) {
                return false;
            }
            constants.alphaRef = m_zoomDetail;
            DrawFullscreenPostPass(m_postSmaaEdgePipeline, edgeDescriptorSet, constants);
            vkCmdEndRenderPass(commandBuffer);
            EndGpuPass(GpuPass::SmaaEdge);

            if (!TransitionImage(
                    m_smaaEdgeImage,
                    VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL,
                    VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL,
                    VK_ACCESS_SHADER_READ_BIT,
                    VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT)) {
                return false;
            }

            // Scaled output must still interpolate the precomputed weights.
            if (!fusedResolve) {
                if (!m_smaaBlendWeightImage || !m_smaaBlendWeightImageView || !m_smaaBlendWeightFramebuffer
                    || !m_postSmaaBlendWeightPipeline) return false;
                VkDescriptorSet blendDescriptorSet = AllocatePostDescriptorSet(m_smaaEdgeImageView, VK_NULL_HANDLE);
                if (blendDescriptorSet == VK_NULL_HANDLE || !BeginFullscreenPostRenderPass(m_intermediatePass, m_smaaBlendWeightFramebuffer, m_sceneExtent)) {
                    return false;
                }
                DrawFullscreenPostPass(m_postSmaaBlendWeightPipeline, blendDescriptorSet, constants);
                vkCmdEndRenderPass(commandBuffer);

                if (!TransitionImage(
                        m_smaaBlendWeightImage,
                        VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL,
                        VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL,
                        VK_ACCESS_SHADER_READ_BIT,
                        VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT)) {
                    return false;
                }
            }
            EndGpuPass(GpuPass::SmaaWeights);
            VkDescriptorSet neighborhoodDescriptorSet = AllocatePostDescriptorSet(postSourceView,
                fusedResolve ? m_smaaEdgeImageView : m_smaaBlendWeightImageView);
            if (neighborhoodDescriptorSet == VK_NULL_HANDLE || !BeginFullscreenPostRenderPass(m_overlayRenderPass, m_framebuffers[m_currentImageIndex], m_swapChainExtent)) {
                return false;
            }
            DrawFullscreenPostPass(m_postSmaaNeighborhoodPipeline, neighborhoodDescriptorSet, constants);
        } else {
            VkDescriptorSet postDescriptorSet = AllocatePostDescriptorSet(postSourceView, VK_NULL_HANDLE);
            if (postDescriptorSet == VK_NULL_HANDLE || m_postPipeline == VK_NULL_HANDLE || !BeginFullscreenPostRenderPass(m_overlayRenderPass, m_framebuffers[m_currentImageIndex], m_swapChainExtent)) {
                return false;
            }
            DrawFullscreenPostPass(m_postPipeline, postDescriptorSet, constants);
        }

        EndGpuPass(GpuPass::Resolve);
        m_renderPassActive = true;
        m_overlayPassPrepared = true;
        return true;
    }
    void EndScene() override {}

    void SetTransform(D3DTRANSFORMSTATETYPE state, const D3DMATRIX* matrix) override
    {
        (void)state;
        (void)matrix;
    }

    void SetRenderState(D3DRENDERSTATETYPE state, DWORD value) override
    {
        ApplyModernRenderState(&m_pipelineState, state, value);
    }

    void SetTextureStageState(DWORD stage, D3DTEXTURESTAGESTATETYPE type, DWORD value) override
    {
        ApplyModernTextureStageState(&m_pipelineState, stage, type, value);
    }

    void BindTexture(DWORD stage, CTexture* texture) override
    {
        if (stage < kModernTextureSlotCount) {
            m_boundTextures[stage] = texture;
        }
    }

    void DrawPrimitive(D3DPRIMITIVETYPE primitiveType, DWORD vertexFormat,
        const void* vertices, DWORD vertexCount, DWORD flags) override
    {
        (void)flags;
        DrawTransformedPrimitive(primitiveType, vertexFormat, vertices, vertexCount, nullptr, 0);
    }

    void DrawIndexedPrimitive(D3DPRIMITIVETYPE primitiveType, DWORD vertexFormat,
        const void* vertices, DWORD vertexCount, const unsigned short* indices,
        DWORD indexCount, DWORD flags) override
    {
        (void)flags;
        DrawTransformedPrimitive(primitiveType, vertexFormat, vertices, vertexCount, indices, indexCount);
    }

    void AdjustTextureSize(unsigned int* width, unsigned int* height) override
    {
        (void)width;
        (void)height;
    }

    void ReleaseTextureResource(CTexture* texture) override
    {
        UntrackTexture(texture);
        DeferTextureMembersRelease(texture);
    }

    bool CreateTextureResource(CTexture* texture, unsigned int requestedWidth, unsigned int requestedHeight,
        int pixelFormat, unsigned int* outSurfaceWidth, unsigned int* outSurfaceHeight) override
    {
        (void)pixelFormat;
        if (!texture || m_device == VK_NULL_HANDLE) {
            return false;
        }

        DeferTextureMembersRelease(texture);
        unsigned int surfaceWidth = requestedWidth;
        unsigned int surfaceHeight = requestedHeight;
        AdjustTextureSize(&surfaceWidth, &surfaceHeight);

        VulkanTextureHandle* textureHandle = CreateTextureHandle(
            static_cast<uint32_t>((std::max)(1u, surfaceWidth)),
            static_cast<uint32_t>((std::max)(1u, surfaceHeight)), texture->m_cachedBillboard,
            texture->m_mapSurface && GetCachedGraphicsSettings().mapMipmaps);
        if (!textureHandle) {
            return false;
        }

        texture->m_backendTextureObject = textureHandle;
        texture->m_backendTextureView = nullptr;
        texture->m_backendTextureUpload = nullptr;
        TrackTexture(texture);

        if (outSurfaceWidth) {
            *outSurfaceWidth = textureHandle->m_width;
        }
        if (outSurfaceHeight) {
            *outSurfaceHeight = textureHandle->m_height;
        }
        return true;
    }

    bool UpdateTextureResource(CTexture* texture, int x, int y, int w, int h,
        const unsigned int* data, bool skipColorKey, int pitch) override
    {
        return UpdateRegion(texture, x, y, w, h, data, skipColorKey, pitch, nullptr);
    }

    bool UpdateMapTextureResource(CTexture* texture, int w, int h, const unsigned* data,
        bool skipColorKey, const std::vector<unsigned>& mips) override
    {
        return UpdateRegion(texture, 0, 0, w, h, data, skipColorKey, w * sizeof(unsigned), &mips);
    }

    bool UpdateRegion(CTexture* texture, int x, int y, int w, int h, const unsigned* data,
        bool skipColorKey, int pitch, const std::vector<unsigned>* prepared)
    {
        VulkanTextureHandle* textureHandle = GetVulkanTextureHandle(texture);
        if (!textureHandle || !data || x < 0 || y < 0 || w <= 0 || h <= 0) {
            return false;
        }
        if (static_cast<uint32_t>(x + w) > textureHandle->m_width || static_cast<uint32_t>(y + h) > textureHandle->m_height) {
            DbgLog("[Render][Vulkan] UpdateTextureResource out of bounds tex=%p size=%ux%u update=%d,%d %dx%d\n",
                static_cast<void*>(texture),
                textureHandle->m_width,
                textureHandle->m_height,
                x,
                y,
                w,
                h);
            return false;
        }

        if (!BeginPendingTransfers()) return false;
        const bool immediate = !m_frameBegun || m_renderPassActive;
        if (immediate && g_vulkanPerfStats.immediateDetailedLogs < 16) {
            const char* textureName = (texture && texture->m_texName[0] != '\0') ? texture->m_texName : "(unnamed)";
#if RO_LOG_VULKAN_STATS
            DbgLog("[Render][VulkanPerf][ImmediateUpload] name='%s' tex=%p update=%d,%d %dx%d frameBegun=%d renderPass=%d\n",
                textureName,
                static_cast<void*>(texture),
                x,
                y,
                w,
                h,
                m_frameBegun ? 1 : 0,
                m_renderPassActive ? 1 : 0);
#endif
            g_vulkanPerfStats.immediateDetailedLogs += 1;
        }

        const char* textureName = (texture && texture->m_texName[0] != '\0') ? texture->m_texName : nullptr;
        if (!UploadTextureRegion(textureHandle, x, y, w, h, data, skipColorKey, pitch, immediate, textureName, prepared)) {
#if RO_LOG_VULKAN_STATS
            DbgError("[Render][Vulkan] UploadTextureRegion failed tex=%p update=%d,%d %dx%d immediate=%d frameBegun=%d renderPass=%d hr=%d\n",
                static_cast<void*>(texture),
                x,
                y,
                w,
                h,
                immediate ? 1 : 0,
                m_frameBegun ? 1 : 0,
                m_renderPassActive ? 1 : 0,
                m_bootstrap.initHr);
#endif
            return false;
        }

        return true;
    }

private:
    static VkAccessFlags AccessMaskForImageLayout(VkImageLayout layout)
    {
        switch (layout) {
        case VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL:
            return VK_ACCESS_TRANSFER_READ_BIT;
        case VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL:
            return VK_ACCESS_TRANSFER_WRITE_BIT;

        case VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL:
            return VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT;

        case VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL:
            return VK_ACCESS_DEPTH_STENCIL_ATTACHMENT_WRITE_BIT;

        case VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL:
        case VK_IMAGE_LAYOUT_DEPTH_STENCIL_READ_ONLY_OPTIMAL:
            return VK_ACCESS_SHADER_READ_BIT;

        default:
            return 0;
        }
    }

    static VkPipelineStageFlags PipelineStageForImageLayout(VkImageLayout layout)
    {
        switch (layout) {
        case VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL:
        case VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL:
            return VK_PIPELINE_STAGE_TRANSFER_BIT;

        case VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL:
            return VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT;

        case VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL:
            return VK_PIPELINE_STAGE_EARLY_FRAGMENT_TESTS_BIT;

        case VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL:
        case VK_IMAGE_LAYOUT_DEPTH_STENCIL_READ_ONLY_OPTIMAL:
            return VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT;

        case VK_IMAGE_LAYOUT_PRESENT_SRC_KHR:
            return VK_PIPELINE_STAGE_BOTTOM_OF_PIPE_BIT;

        default:
            return VK_PIPELINE_STAGE_TOP_OF_PIPE_BIT;
        }
    }

    bool TransitionCurrentSwapChainImage(VkImageLayout newLayout, VkAccessFlags dstAccessMask, VkPipelineStageFlags dstStageMask)
    {
        if (m_currentImageIndex >= m_swapChainImages.size() || m_currentImageIndex >= m_swapChainImageLayouts.size()) {
            return false;
        }

        const VkImageLayout oldLayout = m_swapChainImageLayouts[m_currentImageIndex];
        if (oldLayout == newLayout) {
            return true;
        }

        VkImageMemoryBarrier barrier{};
        barrier.sType = VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER;
        barrier.srcAccessMask = AccessMaskForImageLayout(oldLayout);
        barrier.dstAccessMask = dstAccessMask;
        if (newLayout == VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL)
            barrier.dstAccessMask |= VK_ACCESS_COLOR_ATTACHMENT_READ_BIT;
        barrier.oldLayout = oldLayout;
        barrier.newLayout = newLayout;
        barrier.srcQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
        barrier.dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
        barrier.image = m_swapChainImages[m_currentImageIndex];
        barrier.subresourceRange.aspectMask = VK_IMAGE_ASPECT_COLOR_BIT;
        barrier.subresourceRange.baseMipLevel = 0;
        barrier.subresourceRange.levelCount = 1;
        barrier.subresourceRange.baseArrayLayer = 0;
        barrier.subresourceRange.layerCount = 1;
        vkCmdPipelineBarrier(
            GetCurrentCommandBuffer(),
            // Chain the acquire semaphore wait into the first layout
            // transition. Captures read the stored color before presentation.
            oldLayout == VK_IMAGE_LAYOUT_UNDEFINED || oldLayout == VK_IMAGE_LAYOUT_PRESENT_SRC_KHR
                ? VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT | VK_PIPELINE_STAGE_TRANSFER_BIT
                : PipelineStageForImageLayout(oldLayout),
            dstStageMask,
            0,
            0, nullptr,
            0, nullptr,
            1, &barrier);

        m_swapChainImageLayouts[m_currentImageIndex] = newLayout;
        return true;
    }

    bool TransitionImage(VkImage image, VkImageLayout oldLayout, VkImageLayout newLayout,
        VkAccessFlags dstAccessMask, VkPipelineStageFlags dstStageMask)
    {
        if (image == VK_NULL_HANDLE) {
            return false;
        }

        VkImageMemoryBarrier barrier{};
        barrier.sType = VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER;
        barrier.srcAccessMask = AccessMaskForImageLayout(oldLayout);
        barrier.dstAccessMask = dstAccessMask;
        barrier.oldLayout = oldLayout;
        barrier.newLayout = newLayout;
        barrier.srcQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
        barrier.dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
        barrier.image = image;
        barrier.subresourceRange.aspectMask = VK_IMAGE_ASPECT_COLOR_BIT;
        barrier.subresourceRange.baseMipLevel = 0;
        barrier.subresourceRange.levelCount = 1;
        barrier.subresourceRange.baseArrayLayer = 0;
        barrier.subresourceRange.layerCount = 1;
        vkCmdPipelineBarrier(
            GetCurrentCommandBuffer(),
            PipelineStageForImageLayout(oldLayout),
            dstStageMask,
            0,
            0, nullptr,
            0, nullptr,
            1, &barrier);
        return true;
    }

    bool BeginFullscreenPostRenderPass(VkRenderPass renderPass, VkFramebuffer framebuffer, const VkExtent2D& extent)
    {
        VkCommandBuffer commandBuffer = GetCurrentCommandBuffer();
        if (commandBuffer == VK_NULL_HANDLE || renderPass == VK_NULL_HANDLE || framebuffer == VK_NULL_HANDLE) {
            return false;
        }

        VkClearValue clearValues[2]{};
        clearValues[1].depthStencil.depth = 1.0f;
        clearValues[1].depthStencil.stencil = 0;

        VkRenderPassBeginInfo renderPassInfo{};
        renderPassInfo.sType = VK_STRUCTURE_TYPE_RENDER_PASS_BEGIN_INFO;
        renderPassInfo.renderPass = renderPass;
        renderPassInfo.framebuffer = framebuffer;
        renderPassInfo.renderArea.offset = { 0, 0 };
        renderPassInfo.renderArea.extent = extent;
        renderPassInfo.clearValueCount = static_cast<uint32_t>(std::size(clearValues));
        renderPassInfo.pClearValues = clearValues;
        vkCmdBeginRenderPass(commandBuffer, &renderPassInfo, VK_SUBPASS_CONTENTS_INLINE);

        VkViewport viewport{};
        viewport.x = 0.0f;
        viewport.y = 0.0f;
        viewport.width = static_cast<float>(extent.width);
        viewport.height = static_cast<float>(extent.height);
        viewport.minDepth = 0.0f;
        viewport.maxDepth = 1.0f;
        vkCmdSetViewport(commandBuffer, 0, 1, &viewport);

        VkRect2D scissor{};
        scissor.offset = { 0, 0 };
        scissor.extent = extent;
        vkCmdSetScissor(commandBuffer, 0, 1, &scissor);
        return true;
    }

    void DrawFullscreenPostPass(VkPipeline pipeline, VkDescriptorSet descriptorSet, const ModernDrawConstants& constants)
    {
        VkCommandBuffer commandBuffer = GetCurrentCommandBuffer();
        // Post-processing uses another pipeline layout on this command buffer.
        m_lastDrawPipeline = VK_NULL_HANDLE;
        m_lastDrawSet = VK_NULL_HANDLE;
        m_drawConstantsValid = false;
        vkCmdBindPipeline(commandBuffer, VK_PIPELINE_BIND_POINT_GRAPHICS, pipeline);
        vkCmdBindDescriptorSets(commandBuffer, VK_PIPELINE_BIND_POINT_GRAPHICS, m_postPipelineLayout, 0, 1, &descriptorSet, 0, nullptr);
        vkCmdPushConstants(commandBuffer, m_postPipelineLayout, VK_SHADER_STAGE_FRAGMENT_BIT,
            0, static_cast<uint32_t>(sizeof(constants)), &constants);
        vkCmdDraw(commandBuffer, 3, 1, 0, 0);
    }

    static constexpr uint32_t kInvalidQueueFamilyIndex = std::numeric_limits<uint32_t>::max();

    struct SwapChainSupportDetails {
        VkSurfaceCapabilitiesKHR capabilities;
        std::vector<VkSurfaceFormatKHR> formats;
        std::vector<VkPresentModeKHR> presentModes;
    };

    // Destination alpha is implicit one in this backend. During SSAO the
    // offscreen scene can use it for visibility without changing RGB blending.
    enum class SceneAlpha { Normal, Preserve, MarkActor };
    struct PipelineEntry {
        bool isLightmap;
        SceneAlpha sceneAlpha;
        VkPrimitiveTopology topology;
        VkBool32 blendEnable;
        VkBlendFactor srcBlend;
        VkBlendFactor dstBlend;
        VkBool32 depthEnable;
        VkBool32 depthWriteEnable;
        VkCullModeFlags cullMode;
        VkPipeline pipeline;
    };

    bool SupportsFragmentQuads() const
    {
        if (!m_instanceSupportsSubgroups) return false;
        const auto getProperties = reinterpret_cast<PFN_vkGetPhysicalDeviceProperties2>(
            vkGetInstanceProcAddr(m_instance, "vkGetPhysicalDeviceProperties2"));
        if (!getProperties) return false;
        VkPhysicalDeviceSubgroupProperties subgroup{};
        subgroup.sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_SUBGROUP_PROPERTIES;
        VkPhysicalDeviceProperties2 props{};
        props.sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_PROPERTIES_2;
        props.pNext = &subgroup;
        getProperties(m_physicalDevice, &props);
        return props.properties.apiVersion >= VK_API_VERSION_1_1 &&
            (subgroup.supportedStages & VK_SHADER_STAGE_FRAGMENT_BIT) &&
            (subgroup.supportedOperations & VK_SUBGROUP_FEATURE_QUAD_BIT);
    }

    bool CreatePipelineResources()
    {
        if (m_device == VK_NULL_HANDLE) {
            return false;
        }

        VkDescriptorSetLayoutBinding layoutBindings[3]{};
        layoutBindings[0].binding = 0;
        layoutBindings[0].descriptorType = VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE;
        layoutBindings[0].descriptorCount = 1;
        layoutBindings[0].stageFlags = VK_SHADER_STAGE_FRAGMENT_BIT;
        layoutBindings[1].binding = 1;
        layoutBindings[1].descriptorType = VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE;
        layoutBindings[1].descriptorCount = 1;
        layoutBindings[1].stageFlags = VK_SHADER_STAGE_FRAGMENT_BIT;
        layoutBindings[2].binding = 2;
        layoutBindings[2].descriptorType = VK_DESCRIPTOR_TYPE_SAMPLER;
        layoutBindings[2].descriptorCount = 1;
        layoutBindings[2].stageFlags = VK_SHADER_STAGE_FRAGMENT_BIT;

        VkDescriptorSetLayoutCreateInfo descriptorLayoutInfo{};
        descriptorLayoutInfo.sType = VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO;
        descriptorLayoutInfo.bindingCount = static_cast<uint32_t>(std::size(layoutBindings));
        descriptorLayoutInfo.pBindings = layoutBindings;
        VkResult result = vkCreateDescriptorSetLayout(m_device, &descriptorLayoutInfo, nullptr, &m_descriptorSetLayout);
        if (result != VK_SUCCESS) {
            m_bootstrap.initHr = static_cast<int>(result);
            DestroyPipelineResources();
            return false;
        }

        VkDescriptorPoolSize poolSizes[2]{};
        poolSizes[0].type = VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE;
        poolSizes[0].descriptorCount = 16384;
        poolSizes[1].type = VK_DESCRIPTOR_TYPE_SAMPLER;
        poolSizes[1].descriptorCount = 8192;

        VkDescriptorPoolCreateInfo descriptorPoolInfo{};
        descriptorPoolInfo.sType = VK_STRUCTURE_TYPE_DESCRIPTOR_POOL_CREATE_INFO;
        descriptorPoolInfo.poolSizeCount = static_cast<uint32_t>(std::size(poolSizes));
        descriptorPoolInfo.pPoolSizes = poolSizes;
        descriptorPoolInfo.maxSets = 8192;
        for (auto& frame : m_frames) {
            result = vkCreateDescriptorPool(m_device, &descriptorPoolInfo, nullptr, &frame.descriptors);
            if (result != VK_SUCCESS) {
                m_bootstrap.initHr = static_cast<int>(result);
                DestroyPipelineResources();
                return false;
            }
        }

        VkSamplerCreateInfo samplerInfo{};
        samplerInfo.sType = VK_STRUCTURE_TYPE_SAMPLER_CREATE_INFO;
        samplerInfo.magFilter = VK_FILTER_LINEAR;
        samplerInfo.minFilter = VK_FILTER_LINEAR;
        samplerInfo.mipmapMode = VK_SAMPLER_MIPMAP_MODE_LINEAR;
        samplerInfo.addressModeU = VK_SAMPLER_ADDRESS_MODE_REPEAT;
        samplerInfo.addressModeV = VK_SAMPLER_ADDRESS_MODE_REPEAT;
        samplerInfo.addressModeW = VK_SAMPLER_ADDRESS_MODE_REPEAT;
        samplerInfo.minLod = 0.0f;
        samplerInfo.maxLod = 0.0f;
        const int anisotropicLevel = GetCachedGraphicsSettings().anisotropicLevel;
        const bool useAnisotropic = m_samplerAnisotropySupported && anisotropicLevel > 1;
        samplerInfo.anisotropyEnable = useAnisotropic ? VK_TRUE : VK_FALSE;
        samplerInfo.maxAnisotropy = useAnisotropic
            ? (std::min)(m_maxSamplerAnisotropy, static_cast<float>(anisotropicLevel))
            : 1.0f;
        result = vkCreateSampler(m_device, &samplerInfo, nullptr, &m_sampler);
        if (result != VK_SUCCESS) {
            m_bootstrap.initHr = static_cast<int>(result);
            DestroyPipelineResources();
            return false;
        }

        if (!CreateShaderModuleFromBytes(kVulkanVsTlSpirv, kVulkanVsTlSpirvSize, &m_vertexShaderTlModule)
            || !CreateShaderModuleFromBytes(kVulkanVsLmSpirv, kVulkanVsLmSpirvSize, &m_vertexShaderLmModule)
            || !CreateShaderModuleFromBytes(kVulkanPsSpirv, kVulkanPsSpirvSize, &m_fragmentShaderModule)) {
            DestroyPipelineResources();
            return false;
        }

        VkDescriptorSetLayoutBinding postLayoutBindings[3]{};
        postLayoutBindings[0].binding = 0;
        postLayoutBindings[0].descriptorType = VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE;
        postLayoutBindings[0].descriptorCount = 1;
        postLayoutBindings[0].stageFlags = VK_SHADER_STAGE_FRAGMENT_BIT;
        postLayoutBindings[1].binding = 1;
        postLayoutBindings[1].descriptorType = VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE;
        postLayoutBindings[1].descriptorCount = 1;
        postLayoutBindings[1].stageFlags = VK_SHADER_STAGE_FRAGMENT_BIT;
        postLayoutBindings[2].binding = 2;
        postLayoutBindings[2].descriptorType = VK_DESCRIPTOR_TYPE_SAMPLER;
        postLayoutBindings[2].descriptorCount = 1;
        postLayoutBindings[2].stageFlags = VK_SHADER_STAGE_FRAGMENT_BIT;

        VkDescriptorSetLayoutCreateInfo postDescriptorLayoutInfo{};
        postDescriptorLayoutInfo.sType = VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO;
        postDescriptorLayoutInfo.bindingCount = static_cast<uint32_t>(std::size(postLayoutBindings));
        postDescriptorLayoutInfo.pBindings = postLayoutBindings;
        result = vkCreateDescriptorSetLayout(m_device, &postDescriptorLayoutInfo, nullptr, &m_postDescriptorSetLayout);
        if (result != VK_SUCCESS) {
            m_bootstrap.initHr = static_cast<int>(result);
            DestroyPipelineResources();
            return false;
        }

        VkSamplerCreateInfo postSamplerInfo{};
        postSamplerInfo.sType = VK_STRUCTURE_TYPE_SAMPLER_CREATE_INFO;
        postSamplerInfo.magFilter = VK_FILTER_LINEAR;
        postSamplerInfo.minFilter = VK_FILTER_LINEAR;
        postSamplerInfo.mipmapMode = VK_SAMPLER_MIPMAP_MODE_LINEAR;
        postSamplerInfo.addressModeU = VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE;
        postSamplerInfo.addressModeV = VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE;
        postSamplerInfo.addressModeW = VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE;
        postSamplerInfo.minLod = 0.0f;
        postSamplerInfo.maxLod = 0.0f;
        postSamplerInfo.anisotropyEnable = VK_FALSE;
        result = vkCreateSampler(m_device, &postSamplerInfo, nullptr, &m_postSampler);
        if (result != VK_SUCCESS) {
            m_bootstrap.initHr = static_cast<int>(result);
            DestroyPipelineResources();
            return false;
        }

        VulkanPostShaderProgram postFxaaProgram{};
        VulkanPostShaderProgram postSmaaProgram{};
        if (!GetVulkanPostShaderProgram(AntiAliasingMode::FXAA, &postFxaaProgram)
            || !GetVulkanPostShaderProgram(AntiAliasingMode::SMAA, &postSmaaProgram)) {
            DestroyPipelineResources();
            return false;
        }
        const uint8_t* screenBytes = kVulkanPostSsaoPsSpirv;
        size_t screenSize = kVulkanPostSsaoPsSpirvSize;
        if (SupportsFragmentQuads()) {
            postSmaaProgram.fragmentBytes = kQuadEdge;
            postSmaaProgram.fragmentByteCount = sizeof(kQuadEdge);
            screenBytes = kQuadScreen;
            screenSize = sizeof(kQuadScreen);
            DbgLog("[Render] Vulkan fullscreen quad sampling enabled.\n");
        }
        if (!CreateShaderModuleFromBytes(postFxaaProgram.vertexBytes, postFxaaProgram.vertexByteCount, &m_postVertexShaderModule)
            || !CreateShaderModuleFromBytes(postFxaaProgram.fragmentBytes, postFxaaProgram.fragmentByteCount, &m_postFxaaFragmentShaderModule)
            || !CreateShaderModuleFromBytes(screenBytes, screenSize, &m_postSsaoFragmentShaderModule)
            || !CreateShaderModuleFromBytes(postSmaaProgram.fragmentBytes, postSmaaProgram.fragmentByteCount, &m_postSmaaEdgeFragmentShaderModule)
            || !CreateShaderModuleFromBytes(kVulkanPostSmaaBlendWeightPsSpirv, kVulkanPostSmaaBlendWeightPsSpirvSize, &m_postSmaaBlendWeightFragmentShaderModule)
            || !CreateShaderModuleFromBytes(kVulkanPostSmaaNeighborhoodPsSpirv, kVulkanPostSmaaNeighborhoodPsSpirvSize, &m_postSmaaNeighborhoodFragmentShaderModule)) {
            DestroyPipelineResources();
            return false;
        }

        VkPushConstantRange pushConstantRange{};
        pushConstantRange.stageFlags = VK_SHADER_STAGE_VERTEX_BIT | VK_SHADER_STAGE_FRAGMENT_BIT;
        pushConstantRange.offset = 0;
        pushConstantRange.size = static_cast<uint32_t>(sizeof(ModernDrawConstants));

        VkPipelineLayoutCreateInfo layoutInfo{};
        layoutInfo.sType = VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO;
        layoutInfo.setLayoutCount = 1;
        layoutInfo.pSetLayouts = &m_descriptorSetLayout;
        layoutInfo.pushConstantRangeCount = 1;
        layoutInfo.pPushConstantRanges = &pushConstantRange;

        result = vkCreatePipelineLayout(m_device, &layoutInfo, nullptr, &m_pipelineLayout);
        if (result != VK_SUCCESS) {
            m_bootstrap.initHr = static_cast<int>(result);
            DestroyPipelineResources();
            return false;
        }

        VkPushConstantRange postPushConstantRange{};
        postPushConstantRange.stageFlags = VK_SHADER_STAGE_FRAGMENT_BIT;
        postPushConstantRange.offset = 0;
        static_assert(sizeof(ModernDrawConstants) == 48 && sizeof(m_actorTiles) == 64,
            "Match the Vulkan screen shader layout within the 128-byte push constant guarantee");
        postPushConstantRange.size = sizeof(ModernDrawConstants) + sizeof(m_actorTiles);

        VkPipelineLayoutCreateInfo postLayoutInfo{};
        postLayoutInfo.sType = VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO;
        postLayoutInfo.setLayoutCount = 1;
        postLayoutInfo.pSetLayouts = &m_postDescriptorSetLayout;
        postLayoutInfo.pushConstantRangeCount = 1;
        postLayoutInfo.pPushConstantRanges = &postPushConstantRange;

        result = vkCreatePipelineLayout(m_device, &postLayoutInfo, nullptr, &m_postPipelineLayout);
        if (result != VK_SUCCESS) {
            m_bootstrap.initHr = static_cast<int>(result);
            DestroyPipelineResources();
            return false;
        }

        m_defaultTexture = CreateTextureHandle(1, 1);
        if (!m_defaultTexture) {
            DestroyPipelineResources();
            return false;
        }

        const unsigned int whitePixel = 0xFFFFFFFFu;
        if (!UploadTextureRegion(m_defaultTexture, 0, 0, 1, 1, &whitePixel, true, sizeof(unsigned int), true, "__default_white__")) {
            DestroyPipelineResources();
            return false;
        }

        return true;
    }

    void DestroyPipelineResources()
    {
        ReleaseCachedPipelines();

        if (m_device != VK_NULL_HANDLE && m_postSmaaNeighborhoodPipeline != VK_NULL_HANDLE) {
            vkDestroyPipeline(m_device, m_postSmaaNeighborhoodPipeline, nullptr);
            m_postSmaaNeighborhoodPipeline = VK_NULL_HANDLE;
        }
        if (m_device != VK_NULL_HANDLE && m_postSmaaBlendWeightPipeline != VK_NULL_HANDLE) {
            vkDestroyPipeline(m_device, m_postSmaaBlendWeightPipeline, nullptr);
            m_postSmaaBlendWeightPipeline = VK_NULL_HANDLE;
        }
        if (m_device != VK_NULL_HANDLE && m_postSmaaEdgePipeline != VK_NULL_HANDLE) {
            vkDestroyPipeline(m_device, m_postSmaaEdgePipeline, nullptr);
            m_postSmaaEdgePipeline = VK_NULL_HANDLE;
        }
        if (m_device != VK_NULL_HANDLE && m_postPipeline != VK_NULL_HANDLE) {
            vkDestroyPipeline(m_device, m_postPipeline, nullptr);
            m_postPipeline = VK_NULL_HANDLE;
        }

        if (m_defaultTexture) {
            m_defaultTexture->Release();
            m_defaultTexture = nullptr;
        }
        if (m_device != VK_NULL_HANDLE && m_postPipelineLayout != VK_NULL_HANDLE) {
            vkDestroyPipelineLayout(m_device, m_postPipelineLayout, nullptr);
            m_postPipelineLayout = VK_NULL_HANDLE;
        }
        if (m_device != VK_NULL_HANDLE) {
            for (auto& sampler : m_samplerCache) {
                if (sampler != VK_NULL_HANDLE) vkDestroySampler(m_device, sampler, nullptr);
                sampler = VK_NULL_HANDLE;
            }
        }
        if (m_device != VK_NULL_HANDLE && m_sampler != VK_NULL_HANDLE) {
            vkDestroySampler(m_device, m_sampler, nullptr);
            m_sampler = VK_NULL_HANDLE;
        }
        if (m_device != VK_NULL_HANDLE && m_postSampler != VK_NULL_HANDLE) {
            vkDestroySampler(m_device, m_postSampler, nullptr);
            m_postSampler = VK_NULL_HANDLE;
        }
        for (auto& frame : m_frames) {
            if (frame.descriptors) vkDestroyDescriptorPool(m_device, frame.descriptors, nullptr);
            frame.descriptors = VK_NULL_HANDLE;
        }
        if (m_device != VK_NULL_HANDLE && m_postDescriptorSetLayout != VK_NULL_HANDLE) {
            vkDestroyDescriptorSetLayout(m_device, m_postDescriptorSetLayout, nullptr);
            m_postDescriptorSetLayout = VK_NULL_HANDLE;
        }
        if (m_device != VK_NULL_HANDLE && m_descriptorSetLayout != VK_NULL_HANDLE) {
            vkDestroyDescriptorSetLayout(m_device, m_descriptorSetLayout, nullptr);
            m_descriptorSetLayout = VK_NULL_HANDLE;
        }

        if (m_device != VK_NULL_HANDLE && m_pipelineLayout != VK_NULL_HANDLE) {
            vkDestroyPipelineLayout(m_device, m_pipelineLayout, nullptr);
            m_pipelineLayout = VK_NULL_HANDLE;
        }
        if (m_device != VK_NULL_HANDLE && m_fragmentShaderModule != VK_NULL_HANDLE) {
            vkDestroyShaderModule(m_device, m_fragmentShaderModule, nullptr);
            m_fragmentShaderModule = VK_NULL_HANDLE;
        }
        if (m_device != VK_NULL_HANDLE && m_postFxaaFragmentShaderModule != VK_NULL_HANDLE) {
            vkDestroyShaderModule(m_device, m_postFxaaFragmentShaderModule, nullptr);
            m_postFxaaFragmentShaderModule = VK_NULL_HANDLE;
        }
        if (m_device != VK_NULL_HANDLE && m_postSsaoFragmentShaderModule != VK_NULL_HANDLE) {
            vkDestroyShaderModule(m_device, m_postSsaoFragmentShaderModule, nullptr);
            m_postSsaoFragmentShaderModule = VK_NULL_HANDLE;
        }
        if (m_device != VK_NULL_HANDLE && m_postSmaaNeighborhoodFragmentShaderModule != VK_NULL_HANDLE) {
            vkDestroyShaderModule(m_device, m_postSmaaNeighborhoodFragmentShaderModule, nullptr);
            m_postSmaaNeighborhoodFragmentShaderModule = VK_NULL_HANDLE;
        }
        if (m_device != VK_NULL_HANDLE && m_postSmaaBlendWeightFragmentShaderModule != VK_NULL_HANDLE) {
            vkDestroyShaderModule(m_device, m_postSmaaBlendWeightFragmentShaderModule, nullptr);
            m_postSmaaBlendWeightFragmentShaderModule = VK_NULL_HANDLE;
        }
        if (m_device != VK_NULL_HANDLE && m_postSmaaEdgeFragmentShaderModule != VK_NULL_HANDLE) {
            vkDestroyShaderModule(m_device, m_postSmaaEdgeFragmentShaderModule, nullptr);
            m_postSmaaEdgeFragmentShaderModule = VK_NULL_HANDLE;
        }
        if (m_device != VK_NULL_HANDLE && m_vertexShaderLmModule != VK_NULL_HANDLE) {
            vkDestroyShaderModule(m_device, m_vertexShaderLmModule, nullptr);
            m_vertexShaderLmModule = VK_NULL_HANDLE;
        }
        if (m_device != VK_NULL_HANDLE && m_postVertexShaderModule != VK_NULL_HANDLE) {
            vkDestroyShaderModule(m_device, m_postVertexShaderModule, nullptr);
            m_postVertexShaderModule = VK_NULL_HANDLE;
        }
        if (m_device != VK_NULL_HANDLE && m_vertexShaderTlModule != VK_NULL_HANDLE) {
            vkDestroyShaderModule(m_device, m_vertexShaderTlModule, nullptr);
            m_vertexShaderTlModule = VK_NULL_HANDLE;
        }
    }

    bool CreatePostPipeline(VkRenderPass renderPass, VkShaderModule fragmentShaderModule,
        const char* fragmentEntryPoint, VkPipeline* outPipeline, const uint32_t* specializationValue = nullptr)
    {
        if (!fragmentEntryPoint || !outPipeline || renderPass == VK_NULL_HANDLE || m_device == VK_NULL_HANDLE || m_postPipelineLayout == VK_NULL_HANDLE
            || m_postVertexShaderModule == VK_NULL_HANDLE || fragmentShaderModule == VK_NULL_HANDLE) {
            return false;
        }

        *outPipeline = VK_NULL_HANDLE;

        VkPipelineVertexInputStateCreateInfo vertexInputInfo{};
        vertexInputInfo.sType = VK_STRUCTURE_TYPE_PIPELINE_VERTEX_INPUT_STATE_CREATE_INFO;

        VkPipelineInputAssemblyStateCreateInfo inputAssembly{};
        inputAssembly.sType = VK_STRUCTURE_TYPE_PIPELINE_INPUT_ASSEMBLY_STATE_CREATE_INFO;
        inputAssembly.topology = VK_PRIMITIVE_TOPOLOGY_TRIANGLE_LIST;
        inputAssembly.primitiveRestartEnable = VK_FALSE;

        VkPipelineViewportStateCreateInfo viewportState{};
        viewportState.sType = VK_STRUCTURE_TYPE_PIPELINE_VIEWPORT_STATE_CREATE_INFO;
        VkViewport viewport{};
        viewport.width = 1.0f;
        viewport.height = 1.0f;
        viewport.maxDepth = 1.0f;
        VkRect2D scissor{};
        scissor.extent.width = 1;
        scissor.extent.height = 1;
        viewportState.viewportCount = 1;
        viewportState.pViewports = &viewport;
        viewportState.scissorCount = 1;
        viewportState.pScissors = &scissor;

        VkPipelineRasterizationStateCreateInfo rasterizer{};
        rasterizer.sType = VK_STRUCTURE_TYPE_PIPELINE_RASTERIZATION_STATE_CREATE_INFO;
        rasterizer.depthClampEnable = VK_FALSE;
        rasterizer.rasterizerDiscardEnable = VK_FALSE;
        rasterizer.polygonMode = VK_POLYGON_MODE_FILL;
        rasterizer.cullMode = VK_CULL_MODE_NONE;
        rasterizer.frontFace = VK_FRONT_FACE_CLOCKWISE;
        rasterizer.depthBiasEnable = VK_FALSE;
        rasterizer.lineWidth = 1.0f;

        VkPipelineMultisampleStateCreateInfo multisampling{};
        multisampling.sType = VK_STRUCTURE_TYPE_PIPELINE_MULTISAMPLE_STATE_CREATE_INFO;
        multisampling.rasterizationSamples = VK_SAMPLE_COUNT_1_BIT;

        VkPipelineDepthStencilStateCreateInfo depthStencil{};
        depthStencil.sType = VK_STRUCTURE_TYPE_PIPELINE_DEPTH_STENCIL_STATE_CREATE_INFO;
        depthStencil.depthTestEnable = VK_FALSE;
        depthStencil.depthWriteEnable = VK_FALSE;
        depthStencil.depthCompareOp = VK_COMPARE_OP_ALWAYS;
        depthStencil.stencilTestEnable = VK_FALSE;

        VkPipelineColorBlendAttachmentState colorBlendAttachment{};
        colorBlendAttachment.blendEnable = VK_FALSE;
        colorBlendAttachment.colorWriteMask = VK_COLOR_COMPONENT_R_BIT | VK_COLOR_COMPONENT_G_BIT
            | VK_COLOR_COMPONENT_B_BIT | VK_COLOR_COMPONENT_A_BIT;

        VkPipelineColorBlendStateCreateInfo colorBlending{};
        colorBlending.sType = VK_STRUCTURE_TYPE_PIPELINE_COLOR_BLEND_STATE_CREATE_INFO;
        colorBlending.logicOpEnable = VK_FALSE;
        colorBlending.attachmentCount = 1;
        colorBlending.pAttachments = &colorBlendAttachment;

        const VkDynamicState dynamicStates[] = {
            VK_DYNAMIC_STATE_VIEWPORT,
            VK_DYNAMIC_STATE_SCISSOR,
        };
        VkPipelineDynamicStateCreateInfo dynamicState{};
        dynamicState.sType = VK_STRUCTURE_TYPE_PIPELINE_DYNAMIC_STATE_CREATE_INFO;
        dynamicState.dynamicStateCount = static_cast<uint32_t>(std::size(dynamicStates));
        dynamicState.pDynamicStates = dynamicStates;

        VkPipelineShaderStageCreateInfo shaderStages[2]{};
        shaderStages[0].sType = VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO;
        shaderStages[0].stage = VK_SHADER_STAGE_VERTEX_BIT;
        shaderStages[0].module = m_postVertexShaderModule;
        shaderStages[0].pName = "VSMainPost";
        shaderStages[1].sType = VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO;
        shaderStages[1].stage = VK_SHADER_STAGE_FRAGMENT_BIT;
        shaderStages[1].module = fragmentShaderModule;
        shaderStages[1].pName = fragmentEntryPoint;
        const VkSpecializationMapEntry entry{0, 0, sizeof(uint32_t)};
        const VkSpecializationInfo specialization{1, &entry, sizeof(uint32_t), specializationValue};
        if (specializationValue) shaderStages[1].pSpecializationInfo = &specialization;

        VkGraphicsPipelineCreateInfo pipelineInfo{};
        pipelineInfo.sType = VK_STRUCTURE_TYPE_GRAPHICS_PIPELINE_CREATE_INFO;
        pipelineInfo.stageCount = static_cast<uint32_t>(std::size(shaderStages));
        pipelineInfo.pStages = shaderStages;
        pipelineInfo.pVertexInputState = &vertexInputInfo;
        pipelineInfo.pInputAssemblyState = &inputAssembly;
        pipelineInfo.pViewportState = &viewportState;
        pipelineInfo.pRasterizationState = &rasterizer;
        pipelineInfo.pMultisampleState = &multisampling;
        pipelineInfo.pDepthStencilState = &depthStencil;
        pipelineInfo.pColorBlendState = &colorBlending;
        pipelineInfo.pDynamicState = &dynamicState;
        pipelineInfo.layout = m_postPipelineLayout;
        pipelineInfo.renderPass = renderPass;
        pipelineInfo.subpass = 0;

        const VkResult result = vkCreateGraphicsPipelines(m_device, VK_NULL_HANDLE, 1, &pipelineInfo, nullptr, outPipeline);
        if (result != VK_SUCCESS) {
            m_bootstrap.initHr = static_cast<int>(result);
            *outPipeline = VK_NULL_HANDLE;
            return false;
        }

        return true;
    }

    bool CreateShaderModuleFromBytes(const uint8_t* bytes, size_t byteCount, VkShaderModule* outShaderModule)
    {
        if (!bytes || byteCount == 0 || !outShaderModule) {
            return false;
        }

        *outShaderModule = VK_NULL_HANDLE;
        std::vector<uint32_t> codeWords((byteCount + sizeof(uint32_t) - 1) / sizeof(uint32_t), 0);
        std::memcpy(codeWords.data(), bytes, byteCount);

        VkShaderModuleCreateInfo moduleInfo{};
        moduleInfo.sType = VK_STRUCTURE_TYPE_SHADER_MODULE_CREATE_INFO;
        moduleInfo.codeSize = codeWords.size() * sizeof(uint32_t);
        moduleInfo.pCode = codeWords.data();

        const VkResult result = vkCreateShaderModule(m_device, &moduleInfo, nullptr, outShaderModule);
        if (result != VK_SUCCESS) {
            m_bootstrap.initHr = static_cast<int>(result);
            return false;
        }

        return true;
    }

    void ReleaseCachedPipelines()
    {
        for (PipelineEntry& entry : m_pipelines) {
            if (entry.pipeline != VK_NULL_HANDLE) {
                vkDestroyPipeline(m_device, entry.pipeline, nullptr);
            }
        }
        m_pipelines.clear();
        m_recentPipeline = 0;
    }

    VkPipeline GetPipelineState(bool isLightmap, VkPrimitiveTopology topology, SceneAlpha sceneAlpha)
    {
        if (m_device == VK_NULL_HANDLE || m_renderPass == VK_NULL_HANDLE || m_pipelineLayout == VK_NULL_HANDLE) {
            return VK_NULL_HANDLE;
        }

        const VkBool32 blendEnable = m_pipelineState.alphaBlendEnable ? VK_TRUE : VK_FALSE;
        const VkBlendFactor srcBlend = ConvertBlendFactorVk(m_pipelineState.srcBlend);
        const VkBlendFactor dstBlend = ConvertBlendFactorVk(m_pipelineState.destBlend);
        const VkBool32 depthEnable = m_pipelineState.depthEnable != D3DZB_FALSE ? VK_TRUE : VK_FALSE;
        const VkBool32 depthWriteEnable = m_pipelineState.depthWriteEnable ? VK_TRUE : VK_FALSE;
        const VkCullModeFlags cullMode = ConvertCullModeVk(m_pipelineState.cullMode);

        const auto matches = [&](const PipelineEntry& entry) {
            return entry.isLightmap == isLightmap
                && entry.sceneAlpha == sceneAlpha
                && entry.topology == topology
                && entry.blendEnable == blendEnable
                && entry.srcBlend == srcBlend
                && entry.dstBlend == dstBlend
                && entry.depthEnable == depthEnable
                && entry.depthWriteEnable == depthWriteEnable
                && entry.cullMode == cullMode;
        };
        // Most consecutive draws share a pipeline. Use an index so vector
        // growth cannot invalidate the fast path.
        if (!m_pipelines.empty() && matches(m_pipelines[m_recentPipeline]))
            return m_pipelines[m_recentPipeline].pipeline;
        for (size_t i = 0; i < m_pipelines.size(); ++i) {
            if (matches(m_pipelines[i])) {
                m_recentPipeline = i;
                return m_pipelines[i].pipeline;
            }
        }

        const VkVertexInputBindingDescription bindingDesc = {
            0,
            static_cast<uint32_t>(isLightmap ? sizeof(lmtlvertex3d) : sizeof(tlvertex3d)),
            VK_VERTEX_INPUT_RATE_VERTEX,
        };

        const VkVertexInputAttributeDescription tlAttributes[] = {
            { 0, 0, VK_FORMAT_R32G32B32A32_SFLOAT, static_cast<uint32_t>(offsetof(tlvertex3d, x)) },
            { 1, 0, VK_FORMAT_B8G8R8A8_UNORM, static_cast<uint32_t>(offsetof(tlvertex3d, color)) },
            { 2, 0, VK_FORMAT_R32G32_SFLOAT, static_cast<uint32_t>(offsetof(tlvertex3d, tu)) },
        };
        const VkVertexInputAttributeDescription lmAttributes[] = {
            { 0, 0, VK_FORMAT_R32G32B32A32_SFLOAT, static_cast<uint32_t>(offsetof(lmtlvertex3d, vert) + offsetof(tlvertex3d, x)) },
            { 1, 0, VK_FORMAT_B8G8R8A8_UNORM, static_cast<uint32_t>(offsetof(lmtlvertex3d, vert) + offsetof(tlvertex3d, color)) },
            { 2, 0, VK_FORMAT_R32G32_SFLOAT, static_cast<uint32_t>(offsetof(lmtlvertex3d, vert) + offsetof(tlvertex3d, tu)) },
            { 3, 0, VK_FORMAT_R32G32_SFLOAT, static_cast<uint32_t>(offsetof(lmtlvertex3d, tu2)) },
        };

        VkPipelineVertexInputStateCreateInfo vertexInputInfo{};
        vertexInputInfo.sType = VK_STRUCTURE_TYPE_PIPELINE_VERTEX_INPUT_STATE_CREATE_INFO;
        vertexInputInfo.vertexBindingDescriptionCount = 1;
        vertexInputInfo.pVertexBindingDescriptions = &bindingDesc;
        vertexInputInfo.vertexAttributeDescriptionCount = isLightmap ? static_cast<uint32_t>(std::size(lmAttributes)) : static_cast<uint32_t>(std::size(tlAttributes));
        vertexInputInfo.pVertexAttributeDescriptions = isLightmap ? lmAttributes : tlAttributes;

        VkPipelineInputAssemblyStateCreateInfo inputAssembly{};
        inputAssembly.sType = VK_STRUCTURE_TYPE_PIPELINE_INPUT_ASSEMBLY_STATE_CREATE_INFO;
        inputAssembly.topology = topology;
        inputAssembly.primitiveRestartEnable = VK_FALSE;

        VkPipelineViewportStateCreateInfo viewportState{};
        viewportState.sType = VK_STRUCTURE_TYPE_PIPELINE_VIEWPORT_STATE_CREATE_INFO;
        VkViewport viewport{};
        viewport.width = 1.0f;
        viewport.height = 1.0f;
        viewport.maxDepth = 1.0f;
        VkRect2D scissor{};
        scissor.extent.width = 1;
        scissor.extent.height = 1;
        viewportState.viewportCount = 1;
        viewportState.pViewports = &viewport;
        viewportState.scissorCount = 1;
        viewportState.pScissors = &scissor;

        VkPipelineRasterizationStateCreateInfo rasterizer{};
        rasterizer.sType = VK_STRUCTURE_TYPE_PIPELINE_RASTERIZATION_STATE_CREATE_INFO;
        rasterizer.depthClampEnable = VK_FALSE;
        rasterizer.rasterizerDiscardEnable = VK_FALSE;
        rasterizer.polygonMode = VK_POLYGON_MODE_FILL;
        rasterizer.cullMode = cullMode;
        rasterizer.frontFace = VK_FRONT_FACE_CLOCKWISE;
        rasterizer.depthBiasEnable = VK_FALSE;
        rasterizer.lineWidth = 1.0f;

        VkPipelineMultisampleStateCreateInfo multisampling{};
        multisampling.sType = VK_STRUCTURE_TYPE_PIPELINE_MULTISAMPLE_STATE_CREATE_INFO;
        multisampling.rasterizationSamples = VK_SAMPLE_COUNT_1_BIT;

        VkPipelineDepthStencilStateCreateInfo depthStencil{};
        depthStencil.sType = VK_STRUCTURE_TYPE_PIPELINE_DEPTH_STENCIL_STATE_CREATE_INFO;
        depthStencil.depthTestEnable = depthEnable;
        depthStencil.depthWriteEnable = depthWriteEnable;
        depthStencil.depthCompareOp = VK_COMPARE_OP_LESS_OR_EQUAL;
        depthStencil.stencilTestEnable = VK_FALSE;

        VkPipelineColorBlendAttachmentState colorBlendAttachment{};
        colorBlendAttachment.blendEnable = blendEnable;
        colorBlendAttachment.srcColorBlendFactor = srcBlend;
        colorBlendAttachment.dstColorBlendFactor = dstBlend;
        colorBlendAttachment.colorBlendOp = VK_BLEND_OP_ADD;
        // Actor fragments surviving alpha and depth tests write zero.
        // Subsequent translucent effects leave the visibility mask alone.
        colorBlendAttachment.srcAlphaBlendFactor = sceneAlpha == SceneAlpha::MarkActor ? VK_BLEND_FACTOR_ZERO : srcBlend;
        colorBlendAttachment.dstAlphaBlendFactor = sceneAlpha == SceneAlpha::MarkActor ? VK_BLEND_FACTOR_ZERO : dstBlend;
        colorBlendAttachment.alphaBlendOp = VK_BLEND_OP_ADD;
        colorBlendAttachment.colorWriteMask = VK_COLOR_COMPONENT_R_BIT | VK_COLOR_COMPONENT_G_BIT
            | VK_COLOR_COMPONENT_B_BIT | VK_COLOR_COMPONENT_A_BIT;

        if (sceneAlpha == SceneAlpha::Preserve)
            colorBlendAttachment.colorWriteMask &= ~VK_COLOR_COMPONENT_A_BIT;

        VkPipelineColorBlendStateCreateInfo colorBlending{};
        colorBlending.sType = VK_STRUCTURE_TYPE_PIPELINE_COLOR_BLEND_STATE_CREATE_INFO;
        colorBlending.logicOpEnable = VK_FALSE;
        colorBlending.attachmentCount = 1;
        colorBlending.pAttachments = &colorBlendAttachment;

        const VkDynamicState dynamicStates[] = {
            VK_DYNAMIC_STATE_VIEWPORT,
            VK_DYNAMIC_STATE_SCISSOR,
        };
        VkPipelineDynamicStateCreateInfo dynamicState{};
        dynamicState.sType = VK_STRUCTURE_TYPE_PIPELINE_DYNAMIC_STATE_CREATE_INFO;
        dynamicState.dynamicStateCount = static_cast<uint32_t>(std::size(dynamicStates));
        dynamicState.pDynamicStates = dynamicStates;

        VkPipelineShaderStageCreateInfo shaderStages[2]{};
        shaderStages[0].sType = VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO;
        shaderStages[0].stage = VK_SHADER_STAGE_VERTEX_BIT;
        shaderStages[0].module = isLightmap ? m_vertexShaderLmModule : m_vertexShaderTlModule;
        shaderStages[0].pName = isLightmap ? "VSMainLM" : "VSMainTL";
        shaderStages[1].sType = VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO;
        shaderStages[1].stage = VK_SHADER_STAGE_FRAGMENT_BIT;
        shaderStages[1].module = m_fragmentShaderModule;
        shaderStages[1].pName = "PSMain";

        VkGraphicsPipelineCreateInfo pipelineInfo{};
        pipelineInfo.sType = VK_STRUCTURE_TYPE_GRAPHICS_PIPELINE_CREATE_INFO;
        pipelineInfo.stageCount = static_cast<uint32_t>(std::size(shaderStages));
        pipelineInfo.pStages = shaderStages;
        pipelineInfo.pVertexInputState = &vertexInputInfo;
        pipelineInfo.pInputAssemblyState = &inputAssembly;
        pipelineInfo.pViewportState = &viewportState;
        pipelineInfo.pRasterizationState = &rasterizer;
        pipelineInfo.pMultisampleState = &multisampling;
        pipelineInfo.pDepthStencilState = &depthStencil;
        pipelineInfo.pColorBlendState = &colorBlending;
        pipelineInfo.pDynamicState = &dynamicState;
        pipelineInfo.layout = m_pipelineLayout;
        pipelineInfo.renderPass = m_renderPass;
        pipelineInfo.subpass = 0;

        VkPipeline pipeline = VK_NULL_HANDLE;
        const VkResult result = vkCreateGraphicsPipelines(m_device, VK_NULL_HANDLE, 1, &pipelineInfo, nullptr, &pipeline);
        if (result != VK_SUCCESS) {
            m_bootstrap.initHr = static_cast<int>(result);
            return VK_NULL_HANDLE;
        }

        m_recentPipeline = m_pipelines.size();
        m_pipelines.push_back({ isLightmap, sceneAlpha, topology, blendEnable, srcBlend, dstBlend, depthEnable, depthWriteEnable, cullMode, pipeline });
        return pipeline;
    }

    bool CreateDepthResources(const VkExtent2D& extent, VkImage* outImage, VkDeviceMemory* outMemory, VkImageView* outImageView, bool sampled = false)
    {
        if (!outImage || !outMemory || !outImageView || m_device == VK_NULL_HANDLE || extent.width == 0 || extent.height == 0) {
            return false;
        }

        *outImage = VK_NULL_HANDLE;
        *outMemory = VK_NULL_HANDLE;
        *outImageView = VK_NULL_HANDLE;

        VkImageCreateInfo imageInfo{};
        imageInfo.sType = VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO;
        imageInfo.imageType = VK_IMAGE_TYPE_2D;
        imageInfo.format = m_depthFormat;
        imageInfo.extent.width = extent.width;
        imageInfo.extent.height = extent.height;
        imageInfo.extent.depth = 1;
        imageInfo.mipLevels = 1;
        imageInfo.arrayLayers = 1;
        imageInfo.samples = VK_SAMPLE_COUNT_1_BIT;
        imageInfo.tiling = VK_IMAGE_TILING_OPTIMAL;
        imageInfo.usage = VK_IMAGE_USAGE_DEPTH_STENCIL_ATTACHMENT_BIT
            | (sampled ? VK_IMAGE_USAGE_SAMPLED_BIT : 0u);
        imageInfo.sharingMode = VK_SHARING_MODE_EXCLUSIVE;
        imageInfo.initialLayout = VK_IMAGE_LAYOUT_UNDEFINED;

        VkResult result = vkCreateImage(m_device, &imageInfo, nullptr, outImage);
        if (result != VK_SUCCESS) {
            m_bootstrap.initHr = static_cast<int>(result);
            return false;
        }

        VkMemoryRequirements memoryRequirements{};
        vkGetImageMemoryRequirements(m_device, *outImage, &memoryRequirements);

        VkMemoryAllocateInfo allocInfo{};
        allocInfo.sType = VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO;
        allocInfo.allocationSize = memoryRequirements.size;
        allocInfo.memoryTypeIndex = FindMemoryType(memoryRequirements.memoryTypeBits, VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT);
        if (allocInfo.memoryTypeIndex == kInvalidQueueFamilyIndex) {
            m_bootstrap.initHr = static_cast<int>(VK_ERROR_MEMORY_MAP_FAILED);
            vkDestroyImage(m_device, *outImage, nullptr);
            *outImage = VK_NULL_HANDLE;
            return false;
        }

        result = vkAllocateMemory(m_device, &allocInfo, nullptr, outMemory);
        if (result != VK_SUCCESS) {
            m_bootstrap.initHr = static_cast<int>(result);
            vkDestroyImage(m_device, *outImage, nullptr);
            *outImage = VK_NULL_HANDLE;
            return false;
        }

        result = vkBindImageMemory(m_device, *outImage, *outMemory, 0);
        if (result != VK_SUCCESS) {
            m_bootstrap.initHr = static_cast<int>(result);
            vkFreeMemory(m_device, *outMemory, nullptr);
            vkDestroyImage(m_device, *outImage, nullptr);
            *outMemory = VK_NULL_HANDLE;
            *outImage = VK_NULL_HANDLE;
            return false;
        }

        VkImageViewCreateInfo viewInfo{};
        viewInfo.sType = VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO;
        viewInfo.image = *outImage;
        viewInfo.viewType = VK_IMAGE_VIEW_TYPE_2D;
        viewInfo.format = m_depthFormat;
        viewInfo.subresourceRange.aspectMask = VK_IMAGE_ASPECT_DEPTH_BIT;
        viewInfo.subresourceRange.baseMipLevel = 0;
        viewInfo.subresourceRange.levelCount = 1;
        viewInfo.subresourceRange.baseArrayLayer = 0;
        viewInfo.subresourceRange.layerCount = 1;

        result = vkCreateImageView(m_device, &viewInfo, nullptr, outImageView);
        if (result != VK_SUCCESS) {
            m_bootstrap.initHr = static_cast<int>(result);
            vkFreeMemory(m_device, *outMemory, nullptr);
            vkDestroyImage(m_device, *outImage, nullptr);
            *outImageView = VK_NULL_HANDLE;
            *outMemory = VK_NULL_HANDLE;
            *outImage = VK_NULL_HANDLE;
            return false;
        }

        return true;
    }

    bool CreateSceneColorResources(const VkExtent2D& extent, VkImage* outImage, VkDeviceMemory* outMemory, VkImageView* outImageView)
    {
        if (!outImage || !outMemory || !outImageView || m_device == VK_NULL_HANDLE || extent.width == 0 || extent.height == 0) {
            return false;
        }

        *outImage = VK_NULL_HANDLE;
        *outMemory = VK_NULL_HANDLE;
        *outImageView = VK_NULL_HANDLE;

        VkImageCreateInfo imageInfo{};
        imageInfo.sType = VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO;
        imageInfo.imageType = VK_IMAGE_TYPE_2D;
        imageInfo.format = VK_FORMAT_B8G8R8A8_UNORM;
        imageInfo.extent.width = extent.width;
        imageInfo.extent.height = extent.height;
        imageInfo.extent.depth = 1;
        imageInfo.mipLevels = 1;
        imageInfo.arrayLayers = 1;
        imageInfo.samples = VK_SAMPLE_COUNT_1_BIT;
        imageInfo.tiling = VK_IMAGE_TILING_OPTIMAL;
        imageInfo.usage = VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT | VK_IMAGE_USAGE_TRANSFER_SRC_BIT | VK_IMAGE_USAGE_SAMPLED_BIT;
        imageInfo.sharingMode = VK_SHARING_MODE_EXCLUSIVE;
        imageInfo.initialLayout = VK_IMAGE_LAYOUT_UNDEFINED;

        VkResult result = vkCreateImage(m_device, &imageInfo, nullptr, outImage);
        if (result != VK_SUCCESS) {
            m_bootstrap.initHr = static_cast<int>(result);
            return false;
        }

        VkMemoryRequirements memoryRequirements{};
        vkGetImageMemoryRequirements(m_device, *outImage, &memoryRequirements);

        VkMemoryAllocateInfo allocInfo{};
        allocInfo.sType = VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO;
        allocInfo.allocationSize = memoryRequirements.size;
        allocInfo.memoryTypeIndex = FindMemoryType(memoryRequirements.memoryTypeBits, VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT);
        if (allocInfo.memoryTypeIndex == kInvalidQueueFamilyIndex) {
            m_bootstrap.initHr = static_cast<int>(VK_ERROR_MEMORY_MAP_FAILED);
            vkDestroyImage(m_device, *outImage, nullptr);
            *outImage = VK_NULL_HANDLE;
            return false;
        }

        result = vkAllocateMemory(m_device, &allocInfo, nullptr, outMemory);
        if (result != VK_SUCCESS) {
            m_bootstrap.initHr = static_cast<int>(result);
            vkDestroyImage(m_device, *outImage, nullptr);
            *outImage = VK_NULL_HANDLE;
            return false;
        }

        result = vkBindImageMemory(m_device, *outImage, *outMemory, 0);
        if (result != VK_SUCCESS) {
            m_bootstrap.initHr = static_cast<int>(result);
            vkFreeMemory(m_device, *outMemory, nullptr);
            vkDestroyImage(m_device, *outImage, nullptr);
            *outMemory = VK_NULL_HANDLE;
            *outImage = VK_NULL_HANDLE;
            return false;
        }

        VkImageViewCreateInfo viewInfo{};
        viewInfo.sType = VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO;
        viewInfo.image = *outImage;
        viewInfo.viewType = VK_IMAGE_VIEW_TYPE_2D;
        viewInfo.format = VK_FORMAT_B8G8R8A8_UNORM;
        viewInfo.subresourceRange.aspectMask = VK_IMAGE_ASPECT_COLOR_BIT;
        viewInfo.subresourceRange.baseMipLevel = 0;
        viewInfo.subresourceRange.levelCount = 1;
        viewInfo.subresourceRange.baseArrayLayer = 0;
        viewInfo.subresourceRange.layerCount = 1;

        result = vkCreateImageView(m_device, &viewInfo, nullptr, outImageView);
        if (result != VK_SUCCESS) {
            m_bootstrap.initHr = static_cast<int>(result);
            vkFreeMemory(m_device, *outMemory, nullptr);
            vkDestroyImage(m_device, *outImage, nullptr);
            *outImageView = VK_NULL_HANDLE;
            *outMemory = VK_NULL_HANDLE;
            *outImage = VK_NULL_HANDLE;
            return false;
        }

        return true;
    }

    // A weak cursor keeps an empty cache from retaining device memory.
    struct TexturePool {
        std::weak_ptr<TextureMemoryPage> current;
        unsigned pages = 0, images = 0;
    };
    TexturePool m_billboards, m_mapTextures;

    bool BindTexturePage(bool map, VulkanTextureHandle& texture, const VkMemoryRequirements& req,
                             VkMemoryAllocateInfo alloc)
    {
        // Map mip chains are larger and live across map transitions. Keep
        // their ranges separate from evictable animation frames.
        auto& pool = map ? m_mapTextures : m_billboards;
        const VkDeviceSize pageSize = (map ? 8u : 2u) << 20;
        if (!req.alignment || !req.size || req.size > pageSize / 2) return false;
        auto page = pool.current.lock();
        VkDeviceSize offset = 0;
        if (page && page->device == m_device && page->type == alloc.memoryTypeIndex) {
            offset = (page->next + req.alignment - 1) & ~(req.alignment - 1);
            if (offset > pageSize - req.size) page.reset();
        } else {
            page.reset();
        }
        if (!page) {
            try {
                page = std::make_shared<TextureMemoryPage>(m_device, alloc.memoryTypeIndex);
            } catch (const std::bad_alloc&) {
                return false;
            }
            alloc.allocationSize = pageSize;
            VkDeviceMemory memory = VK_NULL_HANDLE;
            if (vkAllocateMemory(m_device, &alloc, nullptr, &memory) != VK_SUCCESS) return false;
            page->memory = memory;
            offset = 0;
            ++pool.pages;
        }
        if (vkBindImageMemory(m_device, texture.m_image, page->memory, offset) != VK_SUCCESS)
            return false;
        page->next = offset + req.size;
        texture.m_page = page;
        pool.current = page;
        ++pool.images;
        if ((pool.images == 1 || pool.images % 64 == 0) && DebugLogEnabled(DebugLogPerformance))
            DbgAlways("[%sMemoryPerf] images=%u pages=%u\n", map ? "Map" : "Billboard", pool.images, pool.pages);
        return true;
    }

    VulkanTextureHandle* CreateTextureHandle(uint32_t width, uint32_t height, bool billboard = false, bool mipmaps = false)
    {
        VulkanTextureHandle* textureHandle = new VulkanTextureHandle(m_device, width, height);

        VkImageCreateInfo imageInfo{};
        imageInfo.sType = VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO;
        imageInfo.imageType = VK_IMAGE_TYPE_2D;
        imageInfo.format = VK_FORMAT_B8G8R8A8_UNORM;
        imageInfo.extent.width = width;
        imageInfo.extent.height = height;
        imageInfo.extent.depth = 1;
        textureHandle->levels = mipmaps ? ro::mips::levels(width, height) : 1;
        imageInfo.mipLevels = textureHandle->levels;
        imageInfo.arrayLayers = 1;
        imageInfo.samples = VK_SAMPLE_COUNT_1_BIT;
        imageInfo.tiling = VK_IMAGE_TILING_OPTIMAL;
        imageInfo.usage = VK_IMAGE_USAGE_TRANSFER_DST_BIT | VK_IMAGE_USAGE_SAMPLED_BIT | VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT;
        imageInfo.sharingMode = VK_SHARING_MODE_EXCLUSIVE;
        imageInfo.initialLayout = VK_IMAGE_LAYOUT_UNDEFINED;

        VkResult result = vkCreateImage(m_device, &imageInfo, nullptr, &textureHandle->m_image);
        if (result != VK_SUCCESS) {
            m_bootstrap.initHr = static_cast<int>(result);
            textureHandle->Release();
            return nullptr;
        }

        VkMemoryRequirements memoryRequirements{};
        vkGetImageMemoryRequirements(m_device, textureHandle->m_image, &memoryRequirements);

        VkMemoryAllocateInfo allocInfo{};
        allocInfo.sType = VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO;
        allocInfo.allocationSize = memoryRequirements.size;
        allocInfo.memoryTypeIndex = FindMemoryType(memoryRequirements.memoryTypeBits, VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT);
        if (allocInfo.memoryTypeIndex == kInvalidQueueFamilyIndex) {
            m_bootstrap.initHr = static_cast<int>(VK_ERROR_MEMORY_MAP_FAILED);
            textureHandle->Release();
            return nullptr;
        }

        if (!(billboard || mipmaps) || !BindTexturePage(mipmaps, *textureHandle, memoryRequirements, allocInfo)) {
            result = vkAllocateMemory(m_device, &allocInfo, nullptr, &textureHandle->m_memory);
            if (result != VK_SUCCESS) {
                m_bootstrap.initHr = static_cast<int>(result);
                textureHandle->Release();
                return nullptr;
            }

            result = vkBindImageMemory(m_device, textureHandle->m_image, textureHandle->m_memory, 0);
            if (result != VK_SUCCESS) {
                m_bootstrap.initHr = static_cast<int>(result);
                textureHandle->Release();
                return nullptr;
            }
        }

        VkImageViewCreateInfo viewInfo{};
        viewInfo.sType = VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO;
        viewInfo.image = textureHandle->m_image;
        viewInfo.viewType = VK_IMAGE_VIEW_TYPE_2D;
        viewInfo.format = VK_FORMAT_B8G8R8A8_UNORM;
        viewInfo.subresourceRange.aspectMask = VK_IMAGE_ASPECT_COLOR_BIT;
        viewInfo.subresourceRange.baseMipLevel = 0;
        viewInfo.subresourceRange.levelCount = textureHandle->levels;
        viewInfo.subresourceRange.baseArrayLayer = 0;
        viewInfo.subresourceRange.layerCount = 1;
        result = vkCreateImageView(m_device, &viewInfo, nullptr, &textureHandle->m_view);
        if (result != VK_SUCCESS) {
            m_bootstrap.initHr = static_cast<int>(result);
            textureHandle->Release();
            return nullptr;
        }

        return textureHandle;
    }

    bool BeginImmediateCommandBuffer(VkCommandBuffer* outCommandBuffer)
    {
        if (!outCommandBuffer || m_device == VK_NULL_HANDLE || m_immediateCommandPool == VK_NULL_HANDLE || m_immediateFence == VK_NULL_HANDLE) {
            return false;
        }

        if (m_pendingImmediateUploadCommandBuffer != VK_NULL_HANDLE || m_submittedUploads != VK_NULL_HANDLE) {
            if (!FlushPendingImmediateUploadBatch()) {
                return false;
            }
        }

        *outCommandBuffer = VK_NULL_HANDLE;
        g_vulkanPerfStats.immediateCommandBuffers += 1;
        if (!m_frameBegun && Frame().fence != VK_NULL_HANDLE) {
            const double frameFenceWaitStartMs = VulkanNowMs();
            VkResult result = vkWaitForFences(m_device, 1, &Frame().fence, VK_TRUE, UINT64_MAX);
            g_vulkanPerfStats.immediateFrameFenceWaitMs += VulkanNowMs() - frameFenceWaitStartMs;
            if (result != VK_SUCCESS) {
                m_bootstrap.initHr = static_cast<int>(result);
                return false;
            }
            ReleasePendingTransferResources(Frame());
        }

        return AllocateImmediateCommands(outCommandBuffer);
    }

    bool AllocateImmediateCommands(VkCommandBuffer* outCommandBuffer)
    {
        VkCommandBufferAllocateInfo allocInfo{};
        allocInfo.sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO;
        allocInfo.commandPool = m_immediateCommandPool;
        allocInfo.level = VK_COMMAND_BUFFER_LEVEL_PRIMARY;
        allocInfo.commandBufferCount = 1;
        VkResult result = vkAllocateCommandBuffers(m_device, &allocInfo, outCommandBuffer);
        if (result != VK_SUCCESS) {
            m_bootstrap.initHr = static_cast<int>(result);
            return false;
        }

        VkCommandBufferBeginInfo beginInfo{};
        beginInfo.sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO;
        beginInfo.flags = VK_COMMAND_BUFFER_USAGE_ONE_TIME_SUBMIT_BIT;
        result = vkBeginCommandBuffer(*outCommandBuffer, &beginInfo);
        if (result != VK_SUCCESS) {
            m_bootstrap.initHr = static_cast<int>(result);
            vkFreeCommandBuffers(m_device, m_immediateCommandPool, 1, outCommandBuffer);
            *outCommandBuffer = VK_NULL_HANDLE;
            return false;
        }

        return true;
    }

    bool EndImmediateCommandBuffer(VkCommandBuffer commandBuffer, bool deferWait = false)
    {
        if (commandBuffer == VK_NULL_HANDLE) {
            return false;
        }

        VkResult result = vkEndCommandBuffer(commandBuffer);
        if (result == VK_SUCCESS) result = vkResetFences(m_device, 1, &m_immediateFence);
        if (result == VK_SUCCESS) {
            VkSubmitInfo submitInfo{};
            submitInfo.sType = VK_STRUCTURE_TYPE_SUBMIT_INFO;
            submitInfo.commandBufferCount = 1;
            submitInfo.pCommandBuffers = &commandBuffer;
            result = vkQueueSubmit(m_graphicsQueue, 1, &submitInfo, m_immediateFence);
        }
        if (result == VK_SUCCESS && deferWait) {
            m_submittedUploads = commandBuffer;
            return true;
        }
        return FinishImmediateCommands(commandBuffer, result);
    }

    bool FinishImmediateCommands(VkCommandBuffer commandBuffer, VkResult result)
    {
        if (result == VK_SUCCESS) {
            const double immediateSubmitWaitStartMs = VulkanNowMs();
            result = vkWaitForFences(m_device, 1, &m_immediateFence, VK_TRUE, UINT64_MAX);
            const double waitMs = VulkanNowMs() - immediateSubmitWaitStartMs;
            g_vulkanPerfStats.immediateSubmitWaitMs += waitMs;
            g_vulkanPerfStats.peakImmediateWaitMs = (std::max)(g_vulkanPerfStats.peakImmediateWaitMs, waitMs);
        }
        vkFreeCommandBuffers(m_device, m_immediateCommandPool, 1, &commandBuffer);
        if (result != VK_SUCCESS) {
            m_bootstrap.initHr = static_cast<int>(result);
            return false;
        }

        return true;
    }

    bool FlushPendingImmediateUploadBatch(bool deferWait = false)
    {
        // Only one submission may own the immediate fence. While it runs,
        // new copies use disjoint upload slices and a separate command buffer.
        if (m_submittedUploads != VK_NULL_HANDLE) {
            const auto submitted = m_submittedUploads;
            m_submittedUploads = VK_NULL_HANDLE;
            if (!FinishImmediateCommands(submitted, VK_SUCCESS)) return false;
            ResetUploadPageCursors(m_submittedMapPages);
        }
        if (!deferWait) m_newMapUploads = false;
        if (m_mapUploadCount) ++g_vulkanPerfStats.mapBatches;
        m_mapBatchBytes = 0;
        m_mapUploadCount = 0;
        if (m_pendingImmediateUploadCommandBuffer == VK_NULL_HANDLE) {
            return true;
        }

        const VkCommandBuffer commandBuffer = m_pendingImmediateUploadCommandBuffer;
        m_pendingImmediateUploadCommandBuffer = VK_NULL_HANDLE;
        if (!EndImmediateCommandBuffer(commandBuffer, deferWait)) return false;
        // Transfer ownership only after successful submission. With a deferred
        // wait, the next batch records into the other, already retired bank.
        if (deferWait) m_recordingMapPages.swap(m_submittedMapPages);
        else ResetUploadPageCursors(m_recordingMapPages);
        return true;
    }

    void DiscardPendingImmediateUploadBatch()
    {
        // Shutdown has already waited for the device to become idle.
        m_newMapUploads = false;
        m_mapBatchBytes = 0;
        if (m_submittedUploads != VK_NULL_HANDLE) {
            vkFreeCommandBuffers(m_device, m_immediateCommandPool, 1, &m_submittedUploads);
            m_submittedUploads = VK_NULL_HANDLE;
        }
        m_mapUploadCount = 0;
        if (m_pendingImmediateUploadCommandBuffer == VK_NULL_HANDLE) {
            return;
        }

        if (m_device != VK_NULL_HANDLE && m_immediateCommandPool != VK_NULL_HANDLE) {
            vkFreeCommandBuffers(m_device, m_immediateCommandPool, 1, &m_pendingImmediateUploadCommandBuffer);
        }
        m_pendingImmediateUploadCommandBuffer = VK_NULL_HANDLE;
    }

    bool BeginOrReuseImmediateUploadBatch(VkCommandBuffer* outCommandBuffer, bool newMapImage)
    {
        if (!outCommandBuffer) {
            return false;
        }

        if (m_pendingImmediateUploadCommandBuffer != VK_NULL_HANDLE) {
            *outCommandBuffer = m_pendingImmediateUploadCommandBuffer;
            return true;
        }

        // New images and the two map staging banks are independent of
        // the in-flight frame. Preserve its deferred releases until the
        // normal frame fence. The transfer fence still protects bank reuse.
        if (m_submittedUploads != VK_NULL_HANDLE || newMapImage) {
            if (!m_submittedUploads) m_newMapUploads = newMapImage;
            ++g_vulkanPerfStats.immediateCommandBuffers;
            if (!AllocateImmediateCommands(&m_pendingImmediateUploadCommandBuffer)) return false;
        } else if (!BeginImmediateCommandBuffer(&m_pendingImmediateUploadCommandBuffer)) {
            return false;
        }

        *outCommandBuffer = m_pendingImmediateUploadCommandBuffer;
        return true;
    }

    bool InitializeTextureHandleLayout(VulkanTextureHandle* textureHandle, VkImageLayout newLayout)
    {
        if (!textureHandle || textureHandle->m_image == VK_NULL_HANDLE || newLayout == VK_IMAGE_LAYOUT_UNDEFINED) {
            return false;
        }
        if (textureHandle->m_layout == newLayout) {
            return true;
        }

        VkCommandBuffer commandBuffer = VK_NULL_HANDLE;
        if (!BeginImmediateCommandBuffer(&commandBuffer)) {
            return false;
        }

        VkImageMemoryBarrier barrier{};
        barrier.sType = VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER;
        barrier.srcAccessMask = AccessMaskForImageLayout(textureHandle->m_layout);
        barrier.dstAccessMask = AccessMaskForImageLayout(newLayout);
        barrier.oldLayout = textureHandle->m_layout;
        barrier.newLayout = newLayout;
        barrier.srcQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
        barrier.dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
        barrier.image = textureHandle->m_image;
        barrier.subresourceRange.aspectMask = VK_IMAGE_ASPECT_COLOR_BIT;
        barrier.subresourceRange.baseMipLevel = 0;
        barrier.subresourceRange.levelCount = 1;
        barrier.subresourceRange.baseArrayLayer = 0;
        barrier.subresourceRange.layerCount = 1;

        vkCmdPipelineBarrier(
            commandBuffer,
            PipelineStageForImageLayout(textureHandle->m_layout),
            PipelineStageForImageLayout(newLayout),
            0,
            0,
            nullptr,
            0,
            nullptr,
            1,
            &barrier);

        if (!EndImmediateCommandBuffer(commandBuffer)) {
            return false;
        }

        textureHandle->m_layout = newLayout;
        return true;
    }

    bool UploadTextureRegion(VulkanTextureHandle* textureHandle, int x, int y, int w, int h,
        const unsigned int* data, bool skipColorKey, int pitch, bool immediate, const char* textureName,
        const std::vector<unsigned>* prepared = nullptr)
    {
        const double uploadStartMs = VulkanNowMs();
        if (!textureHandle || !data || w <= 0 || h <= 0) {
            return false;
        }

        const UINT srcPitch = static_cast<UINT>(pitch > 0 ? pitch : w * static_cast<int>(sizeof(unsigned int)));

        const VkDeviceSize baseSize = VkDeviceSize(w) * h * sizeof(unsigned);
        std::vector<unsigned> generated;
        if (textureHandle->levels > 1) {
            if (x || y || unsigned(w) != textureHandle->m_width || unsigned(h) != textureHandle->m_height)
                return false;
            if (!prepared || prepared->size() != ro::mips::pixelCount(w, h)) {
                generated = ro::mips::build(data, w, h, srcPitch / sizeof(unsigned), !skipColorKey);
                prepared = &generated;
            }
        }
        const auto& mips = textureHandle->levels > 1 ? *prepared : generated;
        const VkDeviceSize uploadSize = baseSize + mips.size() * sizeof(unsigned);
        VkBuffer stagingBuffer = VK_NULL_HANDLE;
        VkDeviceMemory stagingMemory = VK_NULL_HANDLE;
        const double stageAllocStartMs = VulkanNowMs();
        const bool isLightmapAtlasUpload = textureHandle != nullptr
            && textureName != nullptr
            && std::strncmp(textureName, "__lightmap_atlas_", 17) == 0;
        const bool isCachedFileTextureUpload = textureHandle != nullptr
            && textureName != nullptr
            && (std::strncmp(textureName, "@ck:", 4) == 0 || std::strncmp(textureName, "@bk:", 4) == 0
                || std::strncmp(textureName, "@mk:", 4) == 0);
        const bool isBillboardUpload = textureHandle != nullptr
            && textureName != nullptr
            && (std::strncmp(textureName, "__actor_billboard__", 19) == 0
                || std::strncmp(textureName, "__item_billboard__", 18) == 0);
        // Generated world textures are consumed only by the scene draw,
        // after BeginFrame flushes the batch. Keep Qt/external targets immediate.
        constexpr char worldPrefix[] = "__world_sprite__";
        const bool isGeneratedWorldUpload = textureName
            && std::strncmp(textureName, worldPrefix, sizeof(worldPrefix) - 1) == 0;
        const bool batchedImmediate = immediate
            && !m_frameBegun
            && !m_renderPassActive
            && (isLightmapAtlasUpload || isCachedFileTextureUpload || isBillboardUpload || isGeneratedWorldUpload);
        const bool mapBatch = batchedImmediate && (isCachedFileTextureUpload || isLightmapAtlasUpload);
        const bool newMapImage = mapBatch && textureHandle->m_layout == VK_IMAGE_LAYOUT_UNDEFINED;
        // An update to a live texture must take the original frame wait.
        // Drain independent uploads before allocating its staging slice.
        if (m_newMapUploads && !newMapImage && !FlushPendingImmediateUploadBatch()) return false;
        // Keep two bounded banks. Submit by bytes as well as by texture count
        // so a few upscaled images cannot exhaust staging for an entire map.
        constexpr VkDeviceSize MiB = 1024 * 1024;
        constexpr unsigned batchLimit = 64;
        constexpr VkDeviceSize mapAlignment = 64;
        constexpr VkDeviceSize batchBytes = 8 * MiB;
        if (mapBatch && m_mapBatchBytes && m_mapBatchBytes + uploadSize > batchBytes &&
            !FlushPendingImmediateUploadBatch(true)) return false;
        // A whole batch fits in one page, including alignment between mip
        // chains. Otherwise the last chain can spill into a dedicated buffer.
        const VkDeviceSize pageSize = mapBatch ? batchBytes + batchLimit * mapAlignment : 2 * MiB;
        VkDeviceSize offset = 0;
        void* mapped = nullptr;
        const bool pooled = uploadSize <= pageSize &&
            AllocateUploadSlice(mapBatch ? m_recordingMapPages : Frame().texturePages,
                uploadSize, mapBatch ? mapAlignment : 4, pageSize, VK_BUFFER_USAGE_TRANSFER_SRC_BIT, &mapped,
                &stagingBuffer, &offset, mapBatch ? 1 : 4);
        if (mapBatch) {
            if (pooled) ++g_vulkanPerfStats.mapSlices;
            else ++g_vulkanPerfStats.mapDedicated;
        }
        if (!pooled && !CreateStagingBuffer(uploadSize, &stagingBuffer, &stagingMemory)) {
            return false;
        }
        g_vulkanPerfStats.textureStageAllocMs += VulkanNowMs() - stageAllocStartMs;

        const double mapCopyStartMs = VulkanNowMs();
        const VkResult result = pooled ? VK_SUCCESS : vkMapMemory(m_device, stagingMemory, 0, uploadSize, 0, &mapped);
        if (result != VK_SUCCESS || !mapped) {
            if (mapped) {
                vkUnmapMemory(m_device, stagingMemory);
            }
            if (!pooled) {
                vkDestroyBuffer(m_device, stagingBuffer, nullptr);
                vkFreeMemory(m_device, stagingMemory, nullptr);
            }
            m_bootstrap.initHr = static_cast<int>(result);
            return false;
        }

        // A map upload owns an exclusive, coherent staging slice. Copy
        // disjoint ranges directly, then join before recording GPU commands.
        if (mapBatch && pooled && uploadSize >= 512 * 1024 && srcPitch == size_t(w) * sizeof(unsigned)) {
            auto* dst = static_cast<unsigned*>(mapped);
            const int count = int(baseSize / sizeof(unsigned));
            ro::WorkerPool::instance().rows(count + int(mips.size()), 32768, [&](int first, int last) {
                ro::texture::copyMapRange(dst, data, count, mips.data(), skipColorKey, first, last);
            });
        } else {
            // Tightly packed, already keyed pixels can be copied in one operation.
            if (srcPitch == size_t(w) * sizeof(unsigned int)) {
                if (skipColorKey) std::memcpy(mapped, data, static_cast<size_t>(baseSize));
                else ro::texture::copyKeyed(static_cast<unsigned*>(mapped), data, size_t(w) * h);
            } else for (int row = 0; row < h; ++row) {
                const auto* srcRow = reinterpret_cast<const unsigned int*>(reinterpret_cast<const unsigned char*>(data) + static_cast<size_t>(row) * srcPitch);
                auto* dstRow = static_cast<unsigned int*>(mapped) + static_cast<size_t>(row) * w;
                if (skipColorKey) {
                    std::memcpy(dstRow, srcRow, static_cast<size_t>(w) * sizeof(unsigned int));
                } else {
                    ro::texture::copyKeyed(dstRow, srcRow, w);
                }
            }
            if (!mips.empty())
                std::memcpy(static_cast<unsigned char*>(mapped) + baseSize, mips.data(), uploadSize - baseSize);
        }
        if (!pooled) vkUnmapMemory(m_device, stagingMemory);
        g_vulkanPerfStats.textureMapCopyMs += VulkanNowMs() - mapCopyStartMs;

        VkCommandBuffer commandBuffer = immediate ? VK_NULL_HANDLE : GetCurrentCommandBuffer();
        if (immediate) {
            const bool beganImmediate = batchedImmediate
                ? BeginOrReuseImmediateUploadBatch(&commandBuffer, newMapImage)
                : BeginImmediateCommandBuffer(&commandBuffer);
            if (!beganImmediate) {
                if (!pooled) {
                    vkDestroyBuffer(m_device, stagingBuffer, nullptr);
                    vkFreeMemory(m_device, stagingMemory, nullptr);
                }
                return false;
            }
        }

        VkImageMemoryBarrier toTransfer{};
        toTransfer.sType = VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER;
        toTransfer.srcAccessMask = textureHandle->m_layout == VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL ? VK_ACCESS_SHADER_READ_BIT : 0;
        toTransfer.dstAccessMask = VK_ACCESS_TRANSFER_WRITE_BIT;
        toTransfer.oldLayout = textureHandle->m_layout;
        toTransfer.newLayout = VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL;
        toTransfer.srcQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
        toTransfer.dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
        toTransfer.image = textureHandle->m_image;
        toTransfer.subresourceRange.aspectMask = VK_IMAGE_ASPECT_COLOR_BIT;
        toTransfer.subresourceRange.baseMipLevel = 0;
        toTransfer.subresourceRange.levelCount = textureHandle->levels;
        toTransfer.subresourceRange.baseArrayLayer = 0;
        toTransfer.subresourceRange.layerCount = 1;
        vkCmdPipelineBarrier(
            commandBuffer,
            textureHandle->m_layout == VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL ? VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT : VK_PIPELINE_STAGE_TOP_OF_PIPE_BIT,
            VK_PIPELINE_STAGE_TRANSFER_BIT,
            0,
            0, nullptr,
            0, nullptr,
            1, &toTransfer);

        VkBufferImageCopy regions[32];
        auto& copyRegion = regions[0];
        copyRegion = {};
        copyRegion.bufferOffset = offset;
        copyRegion.bufferRowLength = static_cast<uint32_t>(w);
        copyRegion.bufferImageHeight = static_cast<uint32_t>(h);
        copyRegion.imageSubresource.aspectMask = VK_IMAGE_ASPECT_COLOR_BIT;
        copyRegion.imageSubresource.mipLevel = 0;
        copyRegion.imageSubresource.baseArrayLayer = 0;
        copyRegion.imageSubresource.layerCount = 1;
        copyRegion.imageOffset = { x, y, 0 };
        copyRegion.imageExtent.width = static_cast<uint32_t>(w);
        copyRegion.imageExtent.height = static_cast<uint32_t>(h);
        copyRegion.imageExtent.depth = 1;
        for (unsigned i = 1; i < textureHandle->levels; ++i) {
            auto& level = regions[i];
            level = regions[i-1];
            auto& extent = level.imageExtent;
            level.bufferOffset += VkDeviceSize(extent.width) * extent.height * sizeof(unsigned);
            level.imageSubresource.mipLevel = i;
            level.bufferRowLength = level.bufferImageHeight = 0;
            extent.width = (std::max)(1u, extent.width / 2);
            extent.height = (std::max)(1u, extent.height / 2);
        }
        vkCmdCopyBufferToImage(commandBuffer, stagingBuffer, textureHandle->m_image,
            VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, textureHandle->levels, regions);

        VkImageMemoryBarrier toShaderRead{};
        toShaderRead.sType = VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER;
        toShaderRead.srcAccessMask = VK_ACCESS_TRANSFER_WRITE_BIT;
        toShaderRead.dstAccessMask = VK_ACCESS_SHADER_READ_BIT;
        toShaderRead.oldLayout = VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL;
        toShaderRead.newLayout = VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL;
        toShaderRead.srcQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
        toShaderRead.dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
        toShaderRead.image = textureHandle->m_image;
        toShaderRead.subresourceRange = toTransfer.subresourceRange;
        vkCmdPipelineBarrier(
            commandBuffer,
            VK_PIPELINE_STAGE_TRANSFER_BIT,
            VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT,
            0,
            0, nullptr,
            0, nullptr,
            1, &toShaderRead);

        textureHandle->m_layout = VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL;

        if (batchedImmediate) ++g_vulkanPerfStats.batchedUploads;
        if (immediate && !batchedImmediate) {
            const bool submitted = EndImmediateCommandBuffer(commandBuffer);
            if (!pooled) {
                vkDestroyBuffer(m_device, stagingBuffer, nullptr);
                vkFreeMemory(m_device, stagingMemory, nullptr);
            }
            if (submitted) {
                g_vulkanPerfStats.textureUploads += 1;
                g_vulkanPerfStats.textureUploadMs += VulkanNowMs() - uploadStartMs;
            }
            return submitted;
        }

        if (!pooled) {
            Frame().releaseBuffers.push_back(stagingBuffer);
            Frame().releaseMemory.push_back(stagingMemory);
        }
        // Start large map bursts while the CPU decodes subsequent textures.
        // Leave small batches and sprite-only uploads on the original path.
        if (mapBatch) {
            m_mapBatchBytes += uploadSize;
            // The loading frame already flushes the tail. Keep the rest
            // of the page available until the next image would overflow it.
            if (++m_mapUploadCount >= batchLimit && !FlushPendingImmediateUploadBatch(true)) return false;
        }
        g_vulkanPerfStats.textureUploads += 1;
        g_vulkanPerfStats.textureUploadMs += VulkanNowMs() - uploadStartMs;
        return true;
    }

    struct TextureDescriptorCacheEntry {
        VkImageView texture0View;
        VkImageView texture1View;
        VkSampler sampler;
        VkDescriptorSet descriptorSet;
        size_t next;
    };

    VkSampler GetSamplerState(bool mipmapped)
    {
        const ModernTextureStageState& stage0 = m_pipelineState.textureStages[0];
        const bool pointSample = stage0.minFilter == D3DTFN_POINT || stage0.magFilter == D3DTFG_POINT;
        const VkFilter filter = pointSample ? VK_FILTER_NEAREST : VK_FILTER_LINEAR;
        const VkSamplerMipmapMode mipmapMode = stage0.mipFilter == D3DTFP_LINEAR
            ? VK_SAMPLER_MIPMAP_MODE_LINEAR
            : VK_SAMPLER_MIPMAP_MODE_NEAREST;

        const VkSamplerAddressMode address = stage0.address == D3DTADDRESS_CLAMP
            ? VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE : VK_SAMPLER_ADDRESS_MODE_REPEAT;
        // Min/mag share a filter. Each of the three effective choices is binary.
        const unsigned step = mipmapped ? ro::zoom::bucket(m_zoomDetail) : 0;
        const unsigned key = (step << 4) | (mipmapped ? 8u : 0u) | (pointSample ? 1u : 0u)
            | (mipmapMode == VK_SAMPLER_MIPMAP_MODE_LINEAR ? 2u : 0u)
            | (address == VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE ? 4u : 0u);
        if (m_samplerCache[key] != VK_NULL_HANDLE) return m_samplerCache[key];

        VkSamplerCreateInfo samplerInfo{};
        samplerInfo.sType = VK_STRUCTURE_TYPE_SAMPLER_CREATE_INFO;
        samplerInfo.magFilter = filter;
        samplerInfo.minFilter = filter;
        samplerInfo.mipmapMode = mipmapMode;
        samplerInfo.addressModeU = address;
        samplerInfo.addressModeV = address;
        samplerInfo.addressModeW = VK_SAMPLER_ADDRESS_MODE_REPEAT;
        samplerInfo.minLod = 0.0f;
        samplerInfo.maxLod = 0.0f;
        samplerInfo.anisotropyEnable = VK_FALSE;
        samplerInfo.maxAnisotropy = 1.0f;
        if (mipmapped) {
            const auto& prefs = GetCachedGraphicsSettings();
            samplerInfo.maxLod = VK_LOD_CLAMP_NONE;
            samplerInfo.mipmapMode = VK_SAMPLER_MIPMAP_MODE_LINEAR;
            samplerInfo.mipLodBias = ro::zoom::bias(prefs.mapSharpness, step);
            if (!pointSample && m_samplerAnisotropySupported && prefs.anisotropicLevel > 1) {
                samplerInfo.anisotropyEnable = VK_TRUE;
                samplerInfo.maxAnisotropy = (std::min)(m_maxSamplerAnisotropy, float(prefs.anisotropicLevel));
            }
        }

        VkSampler sampler = VK_NULL_HANDLE;
        if (vkCreateSampler(m_device, &samplerInfo, nullptr, &sampler) != VK_SUCCESS) {
            return VK_NULL_HANDLE;
        }

        m_samplerCache[key] = sampler;
        return sampler;
    }

    VkDescriptorSet AllocateTextureDescriptorSet()
    {
        if (m_device == VK_NULL_HANDLE || Frame().descriptors == VK_NULL_HANDLE || m_descriptorSetLayout == VK_NULL_HANDLE) {
            return VK_NULL_HANDLE;
        }

        VkDescriptorSetAllocateInfo allocInfo{};
        allocInfo.sType = VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO;
        allocInfo.descriptorPool = Frame().descriptors;
        allocInfo.descriptorSetCount = 1;
        allocInfo.pSetLayouts = &m_descriptorSetLayout;

        VkDescriptorSet descriptorSet = VK_NULL_HANDLE;
        const VkResult result = vkAllocateDescriptorSets(m_device, &allocInfo, &descriptorSet);
        if (result != VK_SUCCESS) {
            DbgError("[Render][Vulkan] vkAllocateDescriptorSets failed: %d\n", static_cast<int>(result));
            m_bootstrap.initHr = static_cast<int>(result);
            return VK_NULL_HANDLE;
        }
        return descriptorSet;
    }

    VkDescriptorSet GetOrCreateTextureDescriptorSet(VkImageView texture0View, VkImageView texture1View)
    {
        const auto* base = GetVulkanTextureHandle(m_boundTextures[0]);
        const VkSampler sampler = GetSamplerState(base && base->levels > 1);
        if (texture0View == VK_NULL_HANDLE || texture1View == VK_NULL_HANDLE || sampler == VK_NULL_HANDLE) {
            return VK_NULL_HANDLE;
        }

        if (!m_descriptorSetCache.empty()) {
            const auto& recent = m_descriptorSetCache[m_recentDescriptor];
            if (recent.texture0View == texture0View && recent.texture1View == texture1View &&
                recent.sampler == sampler) return recent.descriptorSet;
        }
        // One-based chains keep allocations in the existing reusable vector.
        // Compare all handles on a hit, even when their hashes collide.
        size_t hash = std::hash<VkImageView>{}(texture0View);
        const auto combine = [&](size_t value) {
            hash ^= value + 0x9e3779b9u + (hash << 6) + (hash >> 2);
        };
        combine(std::hash<VkImageView>{}(texture1View));
        combine(std::hash<VkSampler>{}(sampler));
        auto& head = m_descriptorBuckets[(hash ^ (hash >> 16)) % m_descriptorBuckets.size()];
        for (size_t i = head; i; ) {
            const auto& entry = m_descriptorSetCache[i - 1];
            i = entry.next;
            if (entry.texture0View == texture0View
                && entry.texture1View == texture1View
                && entry.sampler == sampler) {
                m_recentDescriptor = size_t(&entry - m_descriptorSetCache.data());
                return entry.descriptorSet;
            }
        }

        VkDescriptorSet descriptorSet = AllocateTextureDescriptorSet();
        if (descriptorSet == VK_NULL_HANDLE) {
            return VK_NULL_HANDLE;
        }

        VkDescriptorImageInfo imageInfos[2]{};
        imageInfos[0].imageLayout = VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL;
        imageInfos[0].imageView = texture0View;
        imageInfos[1].imageLayout = VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL;
        imageInfos[1].imageView = texture1View;
        VkDescriptorImageInfo samplerInfo{};
        samplerInfo.sampler = sampler;

        VkWriteDescriptorSet descriptorWrites[3]{};
        descriptorWrites[0].sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET;
        descriptorWrites[0].dstSet = descriptorSet;
        descriptorWrites[0].dstBinding = 0;
        descriptorWrites[0].descriptorCount = 1;
        descriptorWrites[0].descriptorType = VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE;
        descriptorWrites[0].pImageInfo = &imageInfos[0];
        descriptorWrites[1].sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET;
        descriptorWrites[1].dstSet = descriptorSet;
        descriptorWrites[1].dstBinding = 1;
        descriptorWrites[1].descriptorCount = 1;
        descriptorWrites[1].descriptorType = VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE;
        descriptorWrites[1].pImageInfo = &imageInfos[1];
        descriptorWrites[2].sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET;
        descriptorWrites[2].dstSet = descriptorSet;
        descriptorWrites[2].dstBinding = 2;
        descriptorWrites[2].descriptorCount = 1;
        descriptorWrites[2].descriptorType = VK_DESCRIPTOR_TYPE_SAMPLER;
        descriptorWrites[2].pImageInfo = &samplerInfo;
        vkUpdateDescriptorSets(m_device, static_cast<uint32_t>(std::size(descriptorWrites)), descriptorWrites, 0, nullptr);

        m_recentDescriptor = m_descriptorSetCache.size();
        m_descriptorSetCache.push_back({ texture0View, texture1View, sampler, descriptorSet, head });
        head = m_descriptorSetCache.size();
        return descriptorSet;
    }

    VkDescriptorSet AllocatePostDescriptorSet(VkImageView texture0View, VkImageView texture1View, bool texture1IsDepth = false)
    {
        if (texture0View == VK_NULL_HANDLE || m_device == VK_NULL_HANDLE || Frame().descriptors == VK_NULL_HANDLE
            || m_postDescriptorSetLayout == VK_NULL_HANDLE || m_postSampler == VK_NULL_HANDLE) {
            return VK_NULL_HANDLE;
        }
        if (texture1View == VK_NULL_HANDLE) {
            texture1View = texture0View;
        }

        VkDescriptorSetAllocateInfo allocInfo{};
        allocInfo.sType = VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO;
        allocInfo.descriptorPool = Frame().descriptors;
        allocInfo.descriptorSetCount = 1;
        allocInfo.pSetLayouts = &m_postDescriptorSetLayout;

        VkDescriptorSet descriptorSet = VK_NULL_HANDLE;
        const VkResult result = vkAllocateDescriptorSets(m_device, &allocInfo, &descriptorSet);
        if (result != VK_SUCCESS) {
            m_bootstrap.initHr = static_cast<int>(result);
            return VK_NULL_HANDLE;
        }

        VkDescriptorImageInfo imageInfos[2]{};
        imageInfos[0].imageLayout = VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL;
        imageInfos[0].imageView = texture0View;
        imageInfos[1].imageLayout = texture1IsDepth
            ? VK_IMAGE_LAYOUT_DEPTH_STENCIL_READ_ONLY_OPTIMAL
            : VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL;
        imageInfos[1].imageView = texture1View;

        VkDescriptorImageInfo samplerInfo{};
        samplerInfo.sampler = m_postSampler;

        VkWriteDescriptorSet descriptorWrites[3]{};
        descriptorWrites[0].sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET;
        descriptorWrites[0].dstSet = descriptorSet;
        descriptorWrites[0].dstBinding = 0;
        descriptorWrites[0].descriptorCount = 1;
        descriptorWrites[0].descriptorType = VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE;
        descriptorWrites[0].pImageInfo = &imageInfos[0];
        descriptorWrites[1].sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET;
        descriptorWrites[1].dstSet = descriptorSet;
        descriptorWrites[1].dstBinding = 1;
        descriptorWrites[1].descriptorCount = 1;
        descriptorWrites[1].descriptorType = VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE;
        descriptorWrites[1].pImageInfo = &imageInfos[1];
        descriptorWrites[2].sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET;
        descriptorWrites[2].dstSet = descriptorSet;
        descriptorWrites[2].dstBinding = 2;
        descriptorWrites[2].descriptorCount = 1;
        descriptorWrites[2].descriptorType = VK_DESCRIPTOR_TYPE_SAMPLER;
        descriptorWrites[2].pImageInfo = &samplerInfo;
        vkUpdateDescriptorSets(m_device, static_cast<uint32_t>(std::size(descriptorWrites)), descriptorWrites, 0, nullptr);

        return descriptorSet;
    }

    void TrackTexture(CTexture* texture)
    {
        if (!texture) {
            return;
        }
        if (m_texturePositions.find(texture) != m_texturePositions.end()) return;
        auto position = m_liveTextures.insert(m_liveTextures.end(), texture);
        m_texturePositions.emplace(texture, position);
    }

    void UntrackTexture(CTexture* texture)
    {
        const auto it = m_texturePositions.find(texture);
        if (it == m_texturePositions.end()) return;
        m_liveTextures.erase(it->second);
        m_texturePositions.erase(it);
    }

    void ReleaseAllTrackedTextures()
    {
        for (CTexture* texture : m_liveTextures) {
            ReleaseTextureMembers(texture);
        }
        m_texturePositions.clear();
        m_liveTextures.clear();
    }

    void DeferTextureMembersRelease(CTexture* texture)
    {
        if (!texture) {
            return;
        }

        if (texture->m_pddsSurface) {
            texture->m_pddsSurface->Release();
            texture->m_pddsSurface = nullptr;
        }

        if (texture->m_backendTextureView) {
            texture->m_backendTextureView->Release();
            texture->m_backendTextureView = nullptr;
        }

        if (texture->m_backendTextureObject) {
            Frame().releaseTextures.push_back(static_cast<VulkanTextureHandle*>(texture->m_backendTextureObject));
            texture->m_backendTextureObject = nullptr;
        }

        if (texture->m_backendTextureUpload) {
            texture->m_backendTextureUpload->Release();
            texture->m_backendTextureUpload = nullptr;
        }
    }

    struct UploadPage {
        VkBuffer buffer;
        VkDeviceMemory memory;
        void* mapped;
        VkDeviceSize size;
        VkDeviceSize cursor;
    };

    bool EnsureX11Readback(VkDeviceSize bytes)
    {
        if (bytes == 0) {
            return false;
        }
        if (m_x11BlitBuffer != VK_NULL_HANDLE && m_x11BlitBytes == bytes) {
            return true;
        }
        if (m_x11BlitBuffer != VK_NULL_HANDLE) {
            vkDestroyBuffer(m_device, m_x11BlitBuffer, nullptr);
            vkFreeMemory(m_device, m_x11BlitMemory, nullptr);
            m_x11BlitBuffer = VK_NULL_HANDLE;
            m_x11BlitMemory = VK_NULL_HANDLE;
            m_x11BlitBytes = 0;
        }
        if (!CreateHostVisibleBuffer(bytes, VK_BUFFER_USAGE_TRANSFER_DST_BIT, &m_x11BlitBuffer, &m_x11BlitMemory)) {
            return false;
        }
        m_x11BlitBytes = bytes;
        return true;
    }

    void BlitSwapChainReadbackToX11(void* pixels, int byteCount)
    {
#if RO_PLATFORM_LINUX
        if (!m_x11SoftwarePresent || !pixels || byteCount <= 0) {
            return;
        }
        X11SoftwarePresentApi& x11 = GetX11SoftwarePresentApi();
        QWindow* window = RoQtGetQWindow(m_hwnd);
        if (!x11.display || !window || !x11.putImage || !x11.createImage || !x11.createGC || !x11.getWindowAttributes) {
            return;
        }
        const Window drawable = static_cast<Window>(window->winId());
        const unsigned int width = m_swapChainExtent.width;
        const unsigned int height = m_swapChainExtent.height;
        if (width == 0 || height == 0 || byteCount < static_cast<int>(width * height * 4u)) {
            return;
        }
        if (m_swapChainFormat == VK_FORMAT_R8G8B8A8_UNORM || m_swapChainFormat == VK_FORMAT_R8G8B8A8_SRGB) {
            auto* colors = static_cast<unsigned int*>(pixels);
            const size_t count = static_cast<size_t>(width) * static_cast<size_t>(height);
            for (size_t index = 0; index < count; ++index) {
                const unsigned int color = colors[index];
                colors[index] = (color & 0xFF00FF00u) | ((color & 255u) << 16) | ((color >> 16) & 255u);
            }
        }
        XWindowAttributes attributes{};
        if (x11.getWindowAttributes(x11.display, drawable, &attributes) == 0 || !attributes.visual) {
            return;
        }
        XImage* image = x11.createImage(
            x11.display,
            attributes.visual,
            static_cast<unsigned int>(attributes.depth),
            ZPixmap,
            0,
            static_cast<char*>(pixels),
            width,
            height,
            32,
            static_cast<int>(width * 4u));
        if (!image) {
            return;
        }
        GC gc = x11.createGC(x11.display, drawable, 0, nullptr);
        x11.putImage(x11.display, drawable, gc, image, 0, 0, 0, 0, width, height);
        x11.freeGC(x11.display, gc);
        image->data = nullptr;
        if (image->f.destroy_image) {
            image->f.destroy_image(image);
        }
        x11.flush(x11.display);
#else
        (void)pixels;
        (void)byteCount;
#endif
    }

    bool CreateHostVisibleBuffer(VkDeviceSize size, VkBufferUsageFlags usage, VkBuffer* outBuffer, VkDeviceMemory* outMemory)
    {
        if (!outBuffer || !outMemory || size == 0) {
            return false;
        }

        *outBuffer = VK_NULL_HANDLE;
        *outMemory = VK_NULL_HANDLE;

        VkBufferCreateInfo bufferInfo{};
        bufferInfo.sType = VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO;
        bufferInfo.size = size;
        bufferInfo.usage = usage;
        bufferInfo.sharingMode = VK_SHARING_MODE_EXCLUSIVE;

        VkResult result = vkCreateBuffer(m_device, &bufferInfo, nullptr, outBuffer);
        if (result != VK_SUCCESS) {
            m_bootstrap.initHr = static_cast<int>(result);
            return false;
        }

        VkMemoryRequirements memoryRequirements{};
        vkGetBufferMemoryRequirements(m_device, *outBuffer, &memoryRequirements);

        VkMemoryAllocateInfo allocInfo{};
        allocInfo.sType = VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO;
        allocInfo.allocationSize = memoryRequirements.size;
        constexpr auto host = VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT | VK_MEMORY_PROPERTY_HOST_COHERENT_BIT;
        // The large, reused transfer buffers receive both mip chains and
        // keyed pixels. Prefer normal CPU memory when the driver offers it.
        allocInfo.memoryTypeIndex = usage == VK_BUFFER_USAGE_TRANSFER_SRC_BIT
            ? FindMemoryType(memoryRequirements.memoryTypeBits, host | VK_MEMORY_PROPERTY_HOST_CACHED_BIT)
            : kInvalidQueueFamilyIndex;
        if (allocInfo.memoryTypeIndex == kInvalidQueueFamilyIndex)
            allocInfo.memoryTypeIndex = FindMemoryType(memoryRequirements.memoryTypeBits, host);
        if (allocInfo.memoryTypeIndex == kInvalidQueueFamilyIndex) {
            vkDestroyBuffer(m_device, *outBuffer, nullptr);
            *outBuffer = VK_NULL_HANDLE;
            m_bootstrap.initHr = static_cast<int>(VK_ERROR_MEMORY_MAP_FAILED);
            return false;
        }

        result = vkAllocateMemory(m_device, &allocInfo, nullptr, outMemory);
        if (result != VK_SUCCESS) {
            vkDestroyBuffer(m_device, *outBuffer, nullptr);
            *outBuffer = VK_NULL_HANDLE;
            m_bootstrap.initHr = static_cast<int>(result);
            return false;
        }

        result = vkBindBufferMemory(m_device, *outBuffer, *outMemory, 0);
        if (result != VK_SUCCESS) {
            vkDestroyBuffer(m_device, *outBuffer, nullptr);
            vkFreeMemory(m_device, *outMemory, nullptr);
            *outBuffer = VK_NULL_HANDLE;
            *outMemory = VK_NULL_HANDLE;
            m_bootstrap.initHr = static_cast<int>(result);
            return false;
        }

        return true;
    }

    void ReleaseUploadPages(std::vector<UploadPage>& pages)
    {
        for (UploadPage& page : pages) {
            if (page.mapped) {
                vkUnmapMemory(m_device, page.memory);
                page.mapped = nullptr;
            }
            if (page.buffer != VK_NULL_HANDLE) {
                vkDestroyBuffer(m_device, page.buffer, nullptr);
                page.buffer = VK_NULL_HANDLE;
            }
            if (page.memory != VK_NULL_HANDLE) {
                vkFreeMemory(m_device, page.memory, nullptr);
                page.memory = VK_NULL_HANDLE;
            }
            page.size = 0;
            page.cursor = 0;
        }
        pages.clear();
    }

    void ResetUploadPageCursors(std::vector<UploadPage>& pages)
    {
        for (UploadPage& page : pages) {
            page.cursor = 0;
        }
    }

    static VkDeviceSize AlignUploadOffset(VkDeviceSize value, VkDeviceSize alignment)
    {
        if (alignment <= 1) {
            return value;
        }
        const VkDeviceSize mask = alignment - 1;
        return (value + mask) & ~mask;
    }

    bool AllocateUploadSlice(std::vector<UploadPage>& pages,
        VkDeviceSize requiredSize,
        VkDeviceSize alignment,
        VkDeviceSize minimumPageSize,
        VkBufferUsageFlags usage,
        void** outMapped,
        VkBuffer* outBuffer,
        VkDeviceSize* outOffset,
        size_t maxPages = 0)
    {
        if (!outMapped || !outBuffer || !outOffset || requiredSize == 0 || m_device == VK_NULL_HANDLE) {
            return false;
        }

        for (UploadPage& page : pages) {
            const VkDeviceSize alignedOffset = AlignUploadOffset(page.cursor, alignment);
            if (alignedOffset + requiredSize <= page.size) {
                *outMapped = static_cast<unsigned char*>(page.mapped) + static_cast<size_t>(alignedOffset);
                *outBuffer = page.buffer;
                *outOffset = alignedOffset;
                page.cursor = alignedOffset + requiredSize;
                return true;
            }
        }

        if (maxPages && pages.size() >= maxPages) return false;
        const VkDeviceSize pageSize = AlignUploadOffset((std::max)(minimumPageSize, requiredSize), alignment);
        VkBuffer buffer = VK_NULL_HANDLE;
        VkDeviceMemory memory = VK_NULL_HANDLE;
        if (!CreateHostVisibleBuffer(pageSize, usage, &buffer, &memory)) {
            return false;
        }

        void* mapped = nullptr;
        const VkResult result = vkMapMemory(m_device, memory, 0, pageSize, 0, &mapped);
        if (result != VK_SUCCESS || !mapped) {
            if (mapped) {
                vkUnmapMemory(m_device, memory);
            }
            vkDestroyBuffer(m_device, buffer, nullptr);
            vkFreeMemory(m_device, memory, nullptr);
            m_bootstrap.initHr = static_cast<int>(result);
            return false;
        }

        pages.push_back({ buffer, memory, mapped, pageSize, requiredSize });
        *outMapped = mapped;
        *outBuffer = buffer;
        *outOffset = 0;
        return true;
    }

    bool AllocateVertexBufferSlice(VkDeviceSize requiredSize, void** outMapped, VkBuffer* outBuffer, VkDeviceSize* outOffset)
    {
        return AllocateUploadSlice(
            Frame().vertexPages,
            requiredSize,
            16,
            4u * 1024u * 1024u,
            VK_BUFFER_USAGE_VERTEX_BUFFER_BIT,
            outMapped,
            outBuffer,
            outOffset);
    }

    bool AllocateIndexBufferSlice(VkDeviceSize requiredSize, void** outMapped, VkBuffer* outBuffer, VkDeviceSize* outOffset)
    {
        return AllocateUploadSlice(
            Frame().indexPages,
            requiredSize,
            4,
            512u * 1024u,
            VK_BUFFER_USAGE_INDEX_BUFFER_BIT,
            outMapped,
            outBuffer,
            outOffset);
    }

    void DrawTransformedPrimitive(D3DPRIMITIVETYPE primitiveType, DWORD vertexFormat,
        const void* vertices, DWORD vertexCount, const unsigned short* indices, DWORD indexCount)
    {
        if (!EnsureFrameStarted() || !vertices || vertexCount == 0) {
            return;
        }

        const bool isLightmap = vertexFormat == kModernLightmapFvf;
        if (!isLightmap && vertexFormat != D3DFVF_TLVERTEX) {
            return;
        }

        const unsigned short* drawIndices = indices;
        DWORD drawIndexCount = indexCount;
        VkPrimitiveTopology topology = ConvertPrimitiveTopologyVk(primitiveType);
        if (primitiveType == D3DPT_TRIANGLEFAN) {
            drawIndices = ::BuildTriangleFanIndices(indices, vertexCount, indexCount, m_fanIndices, drawIndexCount);
            if (!drawIndices) return;
            topology = ConvertPrimitiveTopologyVk(D3DPT_TRIANGLELIST);
        }
        if (topology == VK_PRIMITIVE_TOPOLOGY_MAX_ENUM) {
            return;
        }

        auto pass = ro::scene::pass;
        if (pass == ro::scene::Pass::Effects && m_boundTextures[0] &&
            std::strncmp(m_boundTextures[0]->m_texName, "__actor_billboard__:", 20) == 0)
            pass = ro::scene::Pass::Actor;
        SceneAlpha sceneAlpha = SceneAlpha::Normal;
        if (m_actorMaskActive && !m_overlayPassPrepared) {
            sceneAlpha = pass == ro::scene::Pass::Actor && m_pipelineState.depthWriteEnable
                && m_pipelineState.alphaBlendEnable ? SceneAlpha::MarkActor : SceneAlpha::Preserve;
        }
        VkPipeline pipeline = GetPipelineState(isLightmap, topology, sceneAlpha);
        if (pipeline == VK_NULL_HANDLE) {
            return;
        }

        if (sceneAlpha == SceneAlpha::MarkActor && m_ssaoMaskActive) {
            // Transformed coordinates are in logical render pixels before the
            // upload and vertex shader Y flips cancel each other.
            if (isLightmap) {
                m_actorTiles.rows.fill(0xffffffffu);
            } else {
                const auto* v = static_cast<const tlvertex3d*>(vertices);
                float left = v[0].x, right = left, top = v[0].y, bottom = top;
                for (DWORD i = 1; i < vertexCount; ++i) {
                    left = (std::min)(left, v[i].x);
                    right = (std::max)(right, v[i].x);
                    top = (std::min)(top, v[i].y);
                    bottom = (std::max)(bottom, v[i].y);
                }
                m_actorTiles.include(left, top, right, bottom, m_renderWidth, m_renderHeight,
                    m_sceneExtent.width, m_sceneExtent.height);
            }
        }

        const size_t vertexStride = isLightmap ? sizeof(lmtlvertex3d) : sizeof(tlvertex3d);
        const VkDeviceSize vertexBytes = static_cast<VkDeviceSize>(vertexStride) * static_cast<VkDeviceSize>(vertexCount);
        VkBuffer vertexBuffer = VK_NULL_HANDLE;
        VkDeviceSize vertexOffset = 0;
        void* vertexMapped = nullptr;
        if (!AllocateVertexBufferSlice(vertexBytes, &vertexMapped, &vertexBuffer, &vertexOffset)) {
            return;
        }
        // Upload heaps may be write-combined. Flip Y from the CPU source
        // instead of reading back each just-written mapped vertex.
        const auto upload = [&](const auto* src) {
            using Vertex = std::remove_cv_t<std::remove_pointer_t<decltype(src)>>;
            auto* dst = static_cast<Vertex*>(vertexMapped);
            for (DWORD i = 0; i < vertexCount; ++i) {
                Vertex v = src[i];
                if constexpr (std::is_same_v<Vertex, lmtlvertex3d>)
                    v.vert.y = static_cast<float>(m_renderHeight) - v.vert.y;
                else
                    v.y = static_cast<float>(m_renderHeight) - v.y;
                dst[i] = v;
            }
        };
        if (isLightmap) upload(static_cast<const lmtlvertex3d*>(vertices));
        else upload(static_cast<const tlvertex3d*>(vertices));

        VkBuffer indexBuffer = VK_NULL_HANDLE;
        VkDeviceSize indexOffset = 0;
        const bool hasIndices = drawIndices && drawIndexCount > 0;
        if (hasIndices) {
            const bool sharedQuads = drawIndices == ro::scene::quadIndices.data();
            if (sharedQuads && m_quadIndexPage) {
                indexBuffer = m_quadIndexPage;
                indexOffset = m_quadIndexOffset;
            } else {
                const VkDeviceSize indexBytes = (sharedQuads ? ro::scene::quadIndices.size() :
                    drawIndexCount) * sizeof(unsigned short);
                void* indexMapped = nullptr;
                if (!AllocateIndexBufferSlice(indexBytes, &indexMapped, &indexBuffer, &indexOffset)) return;
                std::memcpy(indexMapped, drawIndices, static_cast<size_t>(indexBytes));
                g_vulkanPerfStats.indexBytes += indexBytes;
                if (sharedQuads) {
                    m_quadIndexPage = indexBuffer;
                    m_quadIndexOffset = indexOffset;
                }
            }
        }

        ModernDrawConstants constants{};
        constants.screenWidth = static_cast<float>((std::max)(1, m_renderWidth));
        constants.screenHeight = static_cast<float>((std::max)(1, m_renderHeight));
        constants.alphaRef = static_cast<float>(m_pipelineState.alphaRef) / 255.0f;
        constants.fogStart = m_pipelineState.fogStart;
        constants.fogEnd = m_pipelineState.fogEnd;
        constants.fogColorR = static_cast<float>((m_pipelineState.fogColor >> 16) & 0xFFu) / 255.0f;
        constants.fogColorG = static_cast<float>((m_pipelineState.fogColor >> 8) & 0xFFu) / 255.0f;
        constants.fogColorB = static_cast<float>(m_pipelineState.fogColor & 0xFFu) / 255.0f;
        const VulkanTextureHandle* texture0 = GetVulkanTextureHandle(m_boundTextures[0]);
        const VulkanTextureHandle* texture1 = GetVulkanTextureHandle(m_boundTextures[1]);
        const bool hasTexture0 = texture0 && texture0->m_view != VK_NULL_HANDLE && texture0->m_layout == VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL;
        const bool hasTexture1 = texture1 && texture1->m_view != VK_NULL_HANDLE && texture1->m_layout == VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL;
        constants.flags = BuildModernDrawFlags(vertexFormat, m_pipelineState, hasTexture0, hasTexture1);

        // Bounded live diagnostic for the Heal ring's actual Vulkan draw state.
        static unsigned healDrawLogs = 0;
        if (healDrawLogs < 4 && !isLightmap && m_boundTextures[0]
            && std::strstr(m_boundTextures[0]->m_texName, "alpha_down")
            && (static_cast<const tlvertex3d*>(vertices)[0].color >> 24) >= 40u) {
            ++healDrawLogs;
            const auto& vertex = static_cast<const tlvertex3d*>(vertices)[0];
            DbgLog("[HealDraw] flags=%u src=%u dst=%u depth=%u write=%u alphaTest=%u texture=%d vertex=(%.2f,%.2f,%.6f) color=%08X\n",
                constants.flags,static_cast<unsigned>(m_pipelineState.srcBlend),static_cast<unsigned>(m_pipelineState.destBlend),
                static_cast<unsigned>(m_pipelineState.depthEnable),static_cast<unsigned>(m_pipelineState.depthWriteEnable),
                static_cast<unsigned>(m_pipelineState.alphaTestEnable),hasTexture0?1:0,vertex.x,vertex.y,vertex.z,vertex.color);
        }

        VkCommandBuffer commandBuffer = GetCurrentCommandBuffer();
        const VkImageView texture0View = hasTexture0 ? texture0->m_view : m_defaultTexture->m_view;
        const VkImageView texture1View = hasTexture1 ? texture1->m_view : m_defaultTexture->m_view;
        VkDescriptorSet descriptorSet = GetOrCreateTextureDescriptorSet(texture0View, texture1View);
        if (descriptorSet == VK_NULL_HANDLE) {
            return;
        }

        ++g_vulkanPerfStats.draws;
        g_vulkanPerfStats.vertexBytes += vertexBytes;
        auto& counters = g_vulkanPerfStats.passes[static_cast<size_t>(pass)];
        ++counters.draws;
        counters.bytes += vertexBytes;
        if (m_lastDrawPipeline != pipeline) {
            ++g_vulkanPerfStats.pipelineBinds;
            vkCmdBindPipeline(commandBuffer, VK_PIPELINE_BIND_POINT_GRAPHICS, pipeline);
            m_lastDrawPipeline = pipeline;
        }
        if (m_lastDrawSet != descriptorSet) {
            ++g_vulkanPerfStats.descriptorBinds;
            vkCmdBindDescriptorSets(commandBuffer, VK_PIPELINE_BIND_POINT_GRAPHICS, m_pipelineLayout, 0, 1, &descriptorSet, 0, nullptr);
            m_lastDrawSet = descriptorSet;
        }
        // All world pipelines use m_pipelineLayout. Retain the exact bytes
        // until a different draw, a post pass, or a new command buffer.
        if (!m_drawConstantsValid || std::memcmp(&constants, &m_lastDrawConstants, sizeof(constants)) != 0) {
            vkCmdPushConstants(commandBuffer, m_pipelineLayout, VK_SHADER_STAGE_VERTEX_BIT | VK_SHADER_STAGE_FRAGMENT_BIT,
                0, static_cast<uint32_t>(sizeof(constants)), &constants);
            m_lastDrawConstants = constants;
            m_drawConstantsValid = true;
        }
        // Encode the slice in firstVertex/baseVertex. Keep the byte
        // remainder in the binding for mixed 32- and 40-byte strides.
        const VkDeviceSize base = vertexOffset % vertexStride;
        if (vertexBuffer != m_boundVertexPage || base != m_vertexBase) {
            vkCmdBindVertexBuffers(commandBuffer, 0, 1, &vertexBuffer, &base);
            m_boundVertexPage = vertexBuffer;
            m_vertexBase = base;
            ++g_vulkanPerfStats.vertexBinds;
        }
        const uint32_t first = static_cast<uint32_t>(vertexOffset / vertexStride);
        if (hasIndices) {
            if (indexBuffer != m_boundIndexPage) {
                vkCmdBindIndexBuffer(commandBuffer, indexBuffer, 0, VK_INDEX_TYPE_UINT16);
                m_boundIndexPage = indexBuffer;
                ++g_vulkanPerfStats.indexBinds;
            }
            vkCmdDrawIndexed(commandBuffer, drawIndexCount, 1,
                static_cast<uint32_t>(indexOffset / sizeof(unsigned short)), static_cast<int32_t>(first), 0);
        } else {
            vkCmdDraw(commandBuffer, vertexCount, 1, first, 0);
        }
    }

    bool CreateInstance()
    {
        if (!vkCreateInstance) {
            m_bootstrap.initHr = static_cast<int>(E_NOINTERFACE);
            return false;
        }

        std::vector<const char*> extensions;
        extensions.push_back(VK_KHR_SURFACE_EXTENSION_NAME);
#if RO_PLATFORM_WINDOWS
        extensions.push_back(VK_KHR_WIN32_SURFACE_EXTENSION_NAME);
#else
// TODO: If vulkan & qt become more tightly coupled, we can just use QVulkanInstance::supportedExtensions()
#if RO_PLATFORM_MACOS
        if (HasInstanceExtension("VK_KHR_portability_enumeration")) {
            extensions.push_back("VK_KHR_portability_enumeration");
        }
        else {
            DbgLog("[Render] Vulkan on macOS requires VK_KHR_portability_enumeration\n");
            return false;
        }
        if (!HasInstanceExtension("VK_KHR_surface")) {
            DbgLog("[Render] Vulkan on macOS requires VK_KHR_surface\n");
            return false;
        }
        if (HasInstanceExtension("VK_EXT_metal_surface")) {
            extensions.push_back("VK_EXT_metal_surface");
        }
        else {
            DbgLog("[Render] Vulkan on macOS requires VK_EXT_metal_surface\n");
            return false;
        }
#endif
        if (HasInstanceExtension("VK_KHR_xcb_surface")) {
            extensions.push_back("VK_KHR_xcb_surface");
        }
        if (HasInstanceExtension("VK_KHR_xlib_surface")) {
            extensions.push_back("VK_KHR_xlib_surface");
        }
        if (HasInstanceExtension("VK_KHR_wayland_surface")) {
            extensions.push_back("VK_KHR_wayland_surface");
        }
#endif

        VkApplicationInfo appInfo{};
        appInfo.sType = VK_STRUCTURE_TYPE_APPLICATION_INFO;
        appInfo.pApplicationName = "open-midgard";
        appInfo.applicationVersion = VK_MAKE_API_VERSION(0, 1, 0, 0);
        appInfo.pEngineName = "OpenMidgard";
        appInfo.engineVersion = VK_MAKE_API_VERSION(0, 1, 0, 0);
        appInfo.apiVersion = VK_API_VERSION_1_0;
        // Quad operations require Vulkan 1.1 at both loader and device level.
        const auto enumerate = reinterpret_cast<PFN_vkEnumerateInstanceVersion>(
            vkGetInstanceProcAddr(nullptr, "vkEnumerateInstanceVersion"));
        uint32_t version = 0;
        if (enumerate && enumerate(&version) == VK_SUCCESS && version >= VK_API_VERSION_1_1)
            appInfo.apiVersion = VK_API_VERSION_1_1;
        m_instanceSupportsSubgroups = appInfo.apiVersion >= VK_API_VERSION_1_1;

        VkInstanceCreateInfo createInfo{};
        createInfo.sType = VK_STRUCTURE_TYPE_INSTANCE_CREATE_INFO;
        createInfo.pApplicationInfo = &appInfo;
        createInfo.enabledExtensionCount = static_cast<uint32_t>(extensions.size());
        createInfo.ppEnabledExtensionNames = extensions.data();

#if RO_PLATFORM_MACOS
        createInfo.flags |= VK_INSTANCE_CREATE_ENUMERATE_PORTABILITY_BIT_KHR;
#endif

        const VkResult result = vkCreateInstance(&createInfo, nullptr, &m_instance);
        if (result != VK_SUCCESS) {
            m_bootstrap.initHr = static_cast<int>(result);
            DbgError("[Render] Vulkan vkCreateInstance failed (vk=%d).\n", static_cast<int>(result));
            return false;
        }

        if (!LoadVulkanInstanceFunctions(m_instance)) {
            m_bootstrap.initHr = static_cast<int>(E_NOINTERFACE);
            DbgError("[Render] Vulkan instance function resolution failed.\n");
            return false;
        }
        return true;
    }

    bool CreateSurface()
    {
#if RO_PLATFORM_WINDOWS
        VkWin32SurfaceCreateInfoKHR createInfo{};
        createInfo.sType = VK_STRUCTURE_TYPE_WIN32_SURFACE_CREATE_INFO_KHR;
        createInfo.hinstance = GetModuleHandleA(nullptr);
        createInfo.hwnd = m_hwnd;

        const PFN_vkCreateWin32SurfaceKHR vkCreateWin32SurfaceKHR = reinterpret_cast<PFN_vkCreateWin32SurfaceKHR>(
            vkGetInstanceProcAddr(m_instance, "vkCreateWin32SurfaceKHR"));
        if (!vkCreateWin32SurfaceKHR) {
            m_bootstrap.initHr = static_cast<int>(E_NOINTERFACE);
            return false;
        }

        const VkResult result = vkCreateWin32SurfaceKHR(m_instance, &createInfo, nullptr, &m_surface);
        if (result != VK_SUCCESS) {
            m_bootstrap.initHr = static_cast<int>(result);
            DbgError("[Render] Vulkan vkCreateWin32SurfaceKHR failed (vk=%d).\n", static_cast<int>(result));
            return false;
        }
        return true;
#else
        QWindow* window = RoQtGetQWindow(m_hwnd);
        if (!window) {
            m_bootstrap.initHr = static_cast<int>(VK_ERROR_INITIALIZATION_FAILED);
            return false;
        }

        m_qtVulkanInstance = new QVulkanInstance();
        m_qtVulkanInstance->setVkInstance(m_instance);
        if (!m_qtVulkanInstance->create()) {
            m_bootstrap.initHr = static_cast<int>(VK_ERROR_INITIALIZATION_FAILED);
            DbgError("[Render] Qt failed to wrap the Vulkan instance for the host window.\n");
            return false;
        }

        window->setVulkanInstance(m_qtVulkanInstance);
        m_surface = m_qtVulkanInstance->surfaceForWindow(window);
        if (m_surface == VK_NULL_HANDLE) {
            m_bootstrap.initHr = static_cast<int>(VK_ERROR_INITIALIZATION_FAILED);
            DbgError("[Render] Qt failed to create a Vulkan surface for the host window.\n");
            return false;
        }
        return true;
#endif
    }

    bool PickPhysicalDevice()
    {
        uint32_t deviceCount = 0;
        VkResult result = vkEnumeratePhysicalDevices(m_instance, &deviceCount, nullptr);
        if (result != VK_SUCCESS || deviceCount == 0) {
            m_bootstrap.initHr = static_cast<int>(result != VK_SUCCESS ? result : VK_ERROR_INITIALIZATION_FAILED);
            DbgError("[Render] Vulkan physical device enumeration failed (vk=%d, count=%u).\n",
                static_cast<int>(result), static_cast<unsigned int>(deviceCount));
            return false;
        }

        std::vector<VkPhysicalDevice> devices(deviceCount);
        result = vkEnumeratePhysicalDevices(m_instance, &deviceCount, devices.data());
        if (result != VK_SUCCESS) {
            m_bootstrap.initHr = static_cast<int>(result);
            return false;
        }

        int bestScore = -1;
        VkPhysicalDevice bestDevice = VK_NULL_HANDLE;
        uint32_t bestGraphicsIndex = kInvalidQueueFamilyIndex;
        uint32_t bestPresentIndex = kInvalidQueueFamilyIndex;
        VkPhysicalDeviceProperties bestProperties{};

        for (VkPhysicalDevice device : devices) {
            uint32_t graphicsIndex = kInvalidQueueFamilyIndex;
            uint32_t presentIndex = kInvalidQueueFamilyIndex;
            bool portabilitySubset = false;
            bool relaxedLayout = false;
            if (IsPhysicalDeviceSuitable(device, &graphicsIndex, &presentIndex, portabilitySubset, relaxedLayout)) {
                VkPhysicalDeviceProperties properties{};
                vkGetPhysicalDeviceProperties(device, &properties);

                int score = 0;
                switch (properties.deviceType) {
                case VK_PHYSICAL_DEVICE_TYPE_DISCRETE_GPU:
                    score = 300;
                    break;
                case VK_PHYSICAL_DEVICE_TYPE_INTEGRATED_GPU:
                    score = 200;
                    break;
                case VK_PHYSICAL_DEVICE_TYPE_VIRTUAL_GPU:
                    score = 100;
                    break;
                case VK_PHYSICAL_DEVICE_TYPE_CPU:
                    score = 10;
                    break;
                default:
                    score = 50;
                    break;
                }

                if (score > bestScore) {
                    bestScore = score;
                    bestDevice = device;
                    m_portabilitySubset = portabilitySubset;
                    m_relaxedLayout = relaxedLayout;
                    bestGraphicsIndex = graphicsIndex;
                    bestPresentIndex = presentIndex;
                    bestProperties = properties;
                }
            }
        }

        if (bestDevice != VK_NULL_HANDLE) {
            m_physicalDevice = bestDevice;
            // D16 can round intersecting roof and wall depths to the same value
            // across several pixels. The screen pass also samples depth linearly.
            constexpr VkFormatFeatureFlags requiredDepthFeatures =
                VK_FORMAT_FEATURE_DEPTH_STENCIL_ATTACHMENT_BIT |
                VK_FORMAT_FEATURE_SAMPLED_IMAGE_BIT |
                VK_FORMAT_FEATURE_SAMPLED_IMAGE_FILTER_LINEAR_BIT;
            m_depthFormat = VK_FORMAT_D16_UNORM;
            for (VkFormat format : {VK_FORMAT_D32_SFLOAT, VK_FORMAT_X8_D24_UNORM_PACK32}) {
                VkFormatProperties props{};
                vkGetPhysicalDeviceFormatProperties(bestDevice, format, &props);
                if ((props.optimalTilingFeatures & requiredDepthFeatures) == requiredDepthFeatures) {
                    m_depthFormat = format;
                    break;
                }
            }
            DbgLog("[Render] Vulkan depth format: %s.\n",
                m_depthFormat == VK_FORMAT_D32_SFLOAT ? "D32_SFLOAT" :
                m_depthFormat == VK_FORMAT_X8_D24_UNORM_PACK32 ? "X8_D24_UNORM_PACK32" : "D16_UNORM");
            m_graphicsQueueFamilyIndex = bestGraphicsIndex;
            m_presentQueueFamilyIndex = bestPresentIndex;
            DbgLog("[Render] Vulkan selected GPU: '%s' (vendor=0x%04x, device=0x%04x, type=%u).\n",
                bestProperties.deviceName,
                static_cast<unsigned int>(bestProperties.vendorID),
                static_cast<unsigned int>(bestProperties.deviceID),
                static_cast<unsigned int>(bestProperties.deviceType));
            return true;
        }

        m_bootstrap.initHr = static_cast<int>(VK_ERROR_FEATURE_NOT_PRESENT);
        DbgLog("[Render] Vulkan did not find a suitable physical device.\n");
        return false;
    }

    bool IsPhysicalDeviceSuitable(VkPhysicalDevice device, uint32_t* outGraphicsIndex, uint32_t* outPresentIndex, bool& portabilitySubset, bool& relaxedLayout)
    {
        if (!outGraphicsIndex || !outPresentIndex) {
            return false;
        }

        *outGraphicsIndex = kInvalidQueueFamilyIndex;
        *outPresentIndex = kInvalidQueueFamilyIndex;

        uint32_t queueFamilyCount = 0;
        vkGetPhysicalDeviceQueueFamilyProperties(device, &queueFamilyCount, nullptr);
        if (queueFamilyCount == 0) {
            return false;
        }

        std::vector<VkQueueFamilyProperties> queueFamilies(queueFamilyCount);
        vkGetPhysicalDeviceQueueFamilyProperties(device, &queueFamilyCount, queueFamilies.data());
        for (uint32_t index = 0; index < queueFamilyCount; ++index) {
            if ((queueFamilies[index].queueFlags & VK_QUEUE_GRAPHICS_BIT) != 0) {
                *outGraphicsIndex = index;
            }

            VkBool32 presentSupported = VK_FALSE;
            const VkResult presentResult = vkGetPhysicalDeviceSurfaceSupportKHR(device, index, m_surface, &presentSupported);
            if (presentResult == VK_SUCCESS && presentSupported == VK_TRUE) {
                *outPresentIndex = index;
            }
        }

        if (*outGraphicsIndex == kInvalidQueueFamilyIndex || *outPresentIndex == kInvalidQueueFamilyIndex) {
            return false;
        }

        uint32_t extensionCount = 0;
        const VkResult extResult = vkEnumerateDeviceExtensionProperties(device, nullptr, &extensionCount, nullptr);
        if (extResult != VK_SUCCESS || extensionCount == 0) {
            return false;
        }

        std::vector<VkExtensionProperties> extensions(extensionCount);
        if (vkEnumerateDeviceExtensionProperties(device, nullptr, &extensionCount, extensions.data()) != VK_SUCCESS) {
            return false;
        }

        bool hasSwapchainExtension = false;
        for (const VkExtensionProperties& extension : extensions) {
            if (std::strcmp(extension.extensionName, VK_KHR_SWAPCHAIN_EXTENSION_NAME) == 0) {
                hasSwapchainExtension = true;
            } else if (std::strcmp(extension.extensionName, "VK_KHR_portability_subset") == 0) {
                portabilitySubset = true;
            } else if (std::strcmp(extension.extensionName, "VK_KHR_relaxed_block_layout") == 0) {
                relaxedLayout = true;
            }
        }
        if (!hasSwapchainExtension) {
            return false;
        }

        const SwapChainSupportDetails support = QuerySwapChainSupport(device);
        if (support.formats.empty() || support.presentModes.empty()) {
            return false;
        }

        VkPhysicalDeviceFeatures features{};
        vkGetPhysicalDeviceFeatures(device, &features);
        VkPhysicalDeviceProperties properties{};
        vkGetPhysicalDeviceProperties(device, &properties);
        m_samplerAnisotropySupported = features.samplerAnisotropy == VK_TRUE;
        m_maxSamplerAnisotropy = properties.limits.maxSamplerAnisotropy > 1.0f ? properties.limits.maxSamplerAnisotropy : 1.0f;
        return true;
    }

    bool CreateLogicalDevice()
    {
        uint32_t presentIndex = 0;
#if RO_PLATFORM_LINUX && RO_ENABLE_QT6_UI
        if (m_graphicsQueueFamilyIndex == m_presentQueueFamilyIndex &&
            QGuiApplication::platformName().startsWith(QStringLiteral("wayland"))) {
            VkPhysicalDeviceProperties props{};
            vkGetPhysicalDeviceProperties(m_physicalDevice, &props);
            if (props.vendorID == 0x10de && props.deviceType == VK_PHYSICAL_DEVICE_TYPE_DISCRETE_GPU) {
                uint32_t count = 0;
                vkGetPhysicalDeviceQueueFamilyProperties(m_physicalDevice, &count, nullptr);
                std::vector<VkQueueFamilyProperties> families(count);
                vkGetPhysicalDeviceQueueFamilyProperties(m_physicalDevice, &count, families.data());
                if (m_graphicsQueueFamilyIndex < count && families[m_graphicsQueueFamilyIndex].queueCount >= 2)
                    presentIndex = 1;
            }
        }
#endif
        const float queuePriorities[] = {1.0f, 1.0f};
        std::vector<VkDeviceQueueCreateInfo> queueCreateInfos;

        VkDeviceQueueCreateInfo graphicsQueueInfo{};
        graphicsQueueInfo.sType = VK_STRUCTURE_TYPE_DEVICE_QUEUE_CREATE_INFO;
        graphicsQueueInfo.queueFamilyIndex = m_graphicsQueueFamilyIndex;
        graphicsQueueInfo.queueCount = 1 + presentIndex;
        graphicsQueueInfo.pQueuePriorities = queuePriorities;
        queueCreateInfos.push_back(graphicsQueueInfo);

        if (m_presentQueueFamilyIndex != m_graphicsQueueFamilyIndex) {
            VkDeviceQueueCreateInfo presentQueueInfo{};
            presentQueueInfo.sType = VK_STRUCTURE_TYPE_DEVICE_QUEUE_CREATE_INFO;
            presentQueueInfo.queueFamilyIndex = m_presentQueueFamilyIndex;
            presentQueueInfo.queueCount = 1;
            presentQueueInfo.pQueuePriorities = queuePriorities;
            queueCreateInfos.push_back(presentQueueInfo);
        }

        std::vector<const char*> extensions{VK_KHR_SWAPCHAIN_EXTENSION_NAME};
        if (m_portabilitySubset) extensions.push_back("VK_KHR_portability_subset");
        // The existing HLSL push constants use scalar-aligned vectors. With
        // a Vulkan 1.0 instance this layout needs explicit device opt-in.
        if (m_relaxedLayout) extensions.push_back("VK_KHR_relaxed_block_layout");
        VkPhysicalDeviceFeatures deviceFeatures{};
        if (m_samplerAnisotropySupported) {
            deviceFeatures.samplerAnisotropy = VK_TRUE;
        }

        VkDeviceCreateInfo createInfo{};
        createInfo.sType = VK_STRUCTURE_TYPE_DEVICE_CREATE_INFO;
        createInfo.queueCreateInfoCount = static_cast<uint32_t>(queueCreateInfos.size());
        createInfo.pQueueCreateInfos = queueCreateInfos.data();
        createInfo.enabledExtensionCount = static_cast<uint32_t>(extensions.size());
        createInfo.ppEnabledExtensionNames = extensions.data();
        createInfo.pEnabledFeatures = &deviceFeatures;

        VkResult result = vkCreateDevice(m_physicalDevice, &createInfo, nullptr, &m_device);
        if (result != VK_SUCCESS && presentIndex != 0) {
            presentIndex = 0;
            queueCreateInfos.front().queueCount = 1;
            result = vkCreateDevice(m_physicalDevice, &createInfo, nullptr, &m_device);
        }
        if (result != VK_SUCCESS) {
            m_bootstrap.initHr = static_cast<int>(result);
            DbgError("[Render] Vulkan vkCreateDevice failed (vk=%d).\n", static_cast<int>(result));
            return false;
        }

        if (!LoadVulkanDeviceFunctions(m_device)) {
            m_bootstrap.initHr = static_cast<int>(E_NOINTERFACE);
            DbgError("[Render] Vulkan device function resolution failed.\n");
            return false;
        }

        vkGetDeviceQueue(m_device, m_graphicsQueueFamilyIndex, 0, &m_graphicsQueue);
        vkGetDeviceQueue(m_device, m_presentQueueFamilyIndex, presentIndex, &m_presentQueue);
        return m_graphicsQueue != VK_NULL_HANDLE && m_presentQueue != VK_NULL_HANDLE;
    }

    bool CreateCommandPool()
    {
        VkCommandPoolCreateInfo poolInfo{};
        poolInfo.sType = VK_STRUCTURE_TYPE_COMMAND_POOL_CREATE_INFO;
        poolInfo.flags = VK_COMMAND_POOL_CREATE_RESET_COMMAND_BUFFER_BIT;
        poolInfo.queueFamilyIndex = m_graphicsQueueFamilyIndex;

        VkResult result = vkCreateCommandPool(m_device, &poolInfo, nullptr, &m_commandPool);
        if (result != VK_SUCCESS) {
            m_bootstrap.initHr = static_cast<int>(result);
            DbgError("[Render] Vulkan vkCreateCommandPool failed (vk=%d).\n", static_cast<int>(result));
            return false;
        }

        poolInfo.flags = VK_COMMAND_POOL_CREATE_RESET_COMMAND_BUFFER_BIT | VK_COMMAND_POOL_CREATE_TRANSIENT_BIT;
        result = vkCreateCommandPool(m_device, &poolInfo, nullptr, &m_immediateCommandPool);
        if (result != VK_SUCCESS) {
            m_bootstrap.initHr = static_cast<int>(result);
            DbgError("[Render] Vulkan vkCreateCommandPool(immediate) failed (vk=%d).\n", static_cast<int>(result));
            return false;
        }
        return true;
    }

    bool CreateSyncObjects()
    {
        VkSemaphoreCreateInfo semaphoreInfo{};
        semaphoreInfo.sType = VK_STRUCTURE_TYPE_SEMAPHORE_CREATE_INFO;

        VkFenceCreateInfo fenceInfo{};
        fenceInfo.sType = VK_STRUCTURE_TYPE_FENCE_CREATE_INFO;
        fenceInfo.flags = VK_FENCE_CREATE_SIGNALED_BIT;

        VkResult result = VK_SUCCESS;
        for (auto& frame : m_frames) {
            result = vkCreateSemaphore(m_device, &semaphoreInfo, nullptr, &frame.available);
            if (result != VK_SUCCESS) break;
            result = vkCreateFence(m_device, &fenceInfo, nullptr, &frame.fence);
            if (result != VK_SUCCESS) break;
        }
        if (result == VK_SUCCESS) {
            result = vkCreateFence(m_device, &fenceInfo, nullptr, &m_immediateFence);
        }
        if (result != VK_SUCCESS) {
            m_bootstrap.initHr = static_cast<int>(result);
            DbgError("[Render] Vulkan sync object creation failed (vk=%d).\n", static_cast<int>(result));
            return false;
        }
        return true;
    }

    SwapChainSupportDetails QuerySwapChainSupport(VkPhysicalDevice device) const
    {
        SwapChainSupportDetails details{};
        vkGetPhysicalDeviceSurfaceCapabilitiesKHR(device, m_surface, &details.capabilities);

        uint32_t formatCount = 0;
        vkGetPhysicalDeviceSurfaceFormatsKHR(device, m_surface, &formatCount, nullptr);
        if (formatCount > 0) {
            details.formats.resize(formatCount);
            vkGetPhysicalDeviceSurfaceFormatsKHR(device, m_surface, &formatCount, details.formats.data());
        }

        uint32_t presentModeCount = 0;
        vkGetPhysicalDeviceSurfacePresentModesKHR(device, m_surface, &presentModeCount, nullptr);
        if (presentModeCount > 0) {
            details.presentModes.resize(presentModeCount);
            vkGetPhysicalDeviceSurfacePresentModesKHR(device, m_surface, &presentModeCount, details.presentModes.data());
        }

        return details;
    }

    VkSurfaceFormatKHR ChooseSwapSurfaceFormat(const std::vector<VkSurfaceFormatKHR>& formats) const
    {
        for (const VkSurfaceFormatKHR& format : formats) {
            if (format.format == VK_FORMAT_B8G8R8A8_UNORM && format.colorSpace == VK_COLOR_SPACE_SRGB_NONLINEAR_KHR) {
                return format;
            }
        }
        return formats.front();
    }

    VkPresentModeKHR ChooseSwapPresentMode(const std::vector<VkPresentModeKHR>& presentModes) const
    {
        if (m_verticalSyncEnabled) {
            for (VkPresentModeKHR presentMode : presentModes) {
                if (presentMode == VK_PRESENT_MODE_FIFO_KHR) {
                    return presentMode;
                }
            }
            return presentModes.empty() ? VK_PRESENT_MODE_FIFO_KHR : presentModes.front();
        }

        for (VkPresentModeKHR presentMode : presentModes) {
            if (presentMode == VK_PRESENT_MODE_MAILBOX_KHR) {
                return presentMode;
            }
        }
        for (VkPresentModeKHR presentMode : presentModes) {
            if (presentMode == VK_PRESENT_MODE_IMMEDIATE_KHR) {
                return presentMode;
            }
        }
        return presentModes.empty() ? VK_PRESENT_MODE_FIFO_KHR : presentModes.front();
    }

    VkExtent2D ChooseSwapExtent(const VkSurfaceCapabilitiesKHR& capabilities) const
    {
        if (capabilities.currentExtent.width != std::numeric_limits<uint32_t>::max()) {
            return capabilities.currentExtent;
        }

        const uint32_t width = static_cast<uint32_t>((std::max)(1, m_renderWidth));
        const uint32_t height = static_cast<uint32_t>((std::max)(1, m_renderHeight));
        VkExtent2D extent{};
        extent.width = (std::max)(capabilities.minImageExtent.width, (std::min)(capabilities.maxImageExtent.width, width));
        extent.height = (std::max)(capabilities.minImageExtent.height, (std::min)(capabilities.maxImageExtent.height, height));
        return extent;
    }

    bool CreateSwapChainResources(VkSwapchainKHR oldSwapChain)
    {
        const SwapChainSupportDetails support = QuerySwapChainSupport(m_physicalDevice);
        if (support.formats.empty() || support.presentModes.empty()) {
            m_bootstrap.initHr = static_cast<int>(VK_ERROR_INITIALIZATION_FAILED);
            return false;
        }

        const VkSurfaceFormatKHR surfaceFormat = ChooseSwapSurfaceFormat(support.formats);
        const VkPresentModeKHR presentMode = ChooseSwapPresentMode(support.presentModes);
        const VkExtent2D extent = ChooseSwapExtent(support.capabilities);
        const bool offscreenScene = GraphicsSettingsUseOffscreenScene(RenderBackendType::Vulkan);
        int scenePixelWidth = static_cast<int>(extent.width);
        int scenePixelHeight = static_cast<int>(extent.height);
        if (offscreenScene) {
            GetSceneRenderSize(scenePixelWidth, scenePixelHeight, &scenePixelWidth, &scenePixelHeight);
        }
        const VkExtent2D sceneExtent{
            static_cast<uint32_t>((std::max)(1, scenePixelWidth)),
            static_cast<uint32_t>((std::max)(1, scenePixelHeight))
        };
        const uint32_t resolveMode = SmaaResolveMode(sceneExtent, extent);
        const VkExtent2D depthExtent = offscreenScene ? sceneExtent : extent;
        // Leave the presentation engine its minimum while recording/submitting
        // up to two frames. Surface limits still take precedence.
        uint32_t imageCount = support.capabilities.minImageCount + kFramesInFlight;
        if (support.capabilities.maxImageCount > 0 && imageCount > support.capabilities.maxImageCount) {
            imageCount = support.capabilities.maxImageCount;
        }

        uint32_t queueFamilyIndices[] = { m_graphicsQueueFamilyIndex, m_presentQueueFamilyIndex };

        VkSwapchainCreateInfoKHR createInfo{};
        createInfo.sType = VK_STRUCTURE_TYPE_SWAPCHAIN_CREATE_INFO_KHR;
        createInfo.surface = m_surface;
        createInfo.minImageCount = imageCount;
        createInfo.imageFormat = surfaceFormat.format;
        createInfo.imageColorSpace = surfaceFormat.colorSpace;
        createInfo.imageExtent = extent;
        createInfo.imageArrayLayers = 1;
        createInfo.imageUsage = VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT | VK_IMAGE_USAGE_TRANSFER_DST_BIT;
#if RO_PLATFORM_LINUX
        {
            X11SoftwarePresentApi& x11 = GetX11SoftwarePresentApi();
            m_x11SoftwarePresent = !x11.dri3 && x11.display != nullptr && x11.putImage != nullptr;
            if (m_x11SoftwarePresent) {
                DbgLog("[Render][Vulkan] X11 has no DRI3; copying presented frames into the window.\n");
            }
        }
#else
        m_x11SoftwarePresent = false;
#endif
        const bool swapChainReadback = (support.capabilities.supportedUsageFlags & VK_IMAGE_USAGE_TRANSFER_SRC_BIT) != 0
            && (std::getenv("RO_HEAL_PREVIEW_OUT") != nullptr || m_x11SoftwarePresent);
        m_fixtureCaptureSupported = swapChainReadback && std::getenv("RO_HEAL_PREVIEW_OUT") != nullptr;
        if (!swapChainReadback) {
            m_x11SoftwarePresent = false;
        }
        if (swapChainReadback)
            createInfo.imageUsage |= VK_IMAGE_USAGE_TRANSFER_SRC_BIT;
        if (m_graphicsQueueFamilyIndex != m_presentQueueFamilyIndex) {
            createInfo.imageSharingMode = VK_SHARING_MODE_CONCURRENT;
            createInfo.queueFamilyIndexCount = 2;
            createInfo.pQueueFamilyIndices = queueFamilyIndices;
        } else {
            createInfo.imageSharingMode = VK_SHARING_MODE_EXCLUSIVE;
        }
        createInfo.preTransform = support.capabilities.currentTransform;
        createInfo.compositeAlpha = VK_COMPOSITE_ALPHA_OPAQUE_BIT_KHR;
        createInfo.presentMode = presentMode;
        createInfo.clipped = VK_TRUE;
        createInfo.oldSwapchain = oldSwapChain;

        VkSwapchainKHR newSwapChain = VK_NULL_HANDLE;
        VkResult result = vkCreateSwapchainKHR(m_device, &createInfo, nullptr, &newSwapChain);
        if (result != VK_SUCCESS) {
            m_bootstrap.initHr = static_cast<int>(result);
            DbgError("[Render] Vulkan vkCreateSwapchainKHR failed (vk=%d).\n", static_cast<int>(result));
            return false;
        }

        uint32_t actualImageCount = 0;
        result = vkGetSwapchainImagesKHR(m_device, newSwapChain, &actualImageCount, nullptr);
        if (result != VK_SUCCESS || actualImageCount == 0) {
            m_bootstrap.initHr = static_cast<int>(result != VK_SUCCESS ? result : VK_ERROR_INITIALIZATION_FAILED);
            vkDestroySwapchainKHR(m_device, newSwapChain, nullptr);
            return false;
        }

        std::vector<VkImage> newImages(actualImageCount);
        result = vkGetSwapchainImagesKHR(m_device, newSwapChain, &actualImageCount, newImages.data());
        if (result != VK_SUCCESS) {
            m_bootstrap.initHr = static_cast<int>(result);
            vkDestroySwapchainKHR(m_device, newSwapChain, nullptr);
            return false;
        }

        VkImage newDepthImage = VK_NULL_HANDLE;
        VkDeviceMemory newDepthMemory = VK_NULL_HANDLE;
        VkImageView newDepthImageView = VK_NULL_HANDLE;
        const bool needsScreenResources = true; // Blindness must work regardless of cosmetic options.
        if (!CreateDepthResources(depthExtent, &newDepthImage, &newDepthMemory, &newDepthImageView, needsScreenResources)) {
            vkDestroySwapchainKHR(m_device, newSwapChain, nullptr);
            return false;
        }

        // Intermediate fullscreen passes overwrite the whole target and never
        // use depth. Keep the scene resolution and all four color channels.
        struct PendingPass {
            VkDevice device;
            VkRenderPass handle = VK_NULL_HANDLE;
            ~PendingPass() { if (handle) vkDestroyRenderPass(device, handle, nullptr); }
        } postPass{m_device};

        VkRenderPass newRenderPass = VK_NULL_HANDLE;
        VkRenderPass newOverlayRenderPass = VK_NULL_HANDLE;
        VkImage newSceneImage = VK_NULL_HANDLE;
        VkDeviceMemory newSceneMemory = VK_NULL_HANDLE;
        VkImageView newSceneImageView = VK_NULL_HANDLE;
        VkFramebuffer newSceneFramebuffer = VK_NULL_HANDLE;
        VkPipeline newPostPipeline = VK_NULL_HANDLE;
        VkImage newSmaaEdgeImage = VK_NULL_HANDLE;
        VkDeviceMemory newSmaaEdgeMemory = VK_NULL_HANDLE;
        VkImageView newSmaaEdgeImageView = VK_NULL_HANDLE;
        VkFramebuffer newSmaaEdgeFramebuffer = VK_NULL_HANDLE;
        VkImage newSmaaBlendWeightImage = VK_NULL_HANDLE;
        VkDeviceMemory newSmaaBlendWeightMemory = VK_NULL_HANDLE;
        VkImageView newSmaaBlendWeightImageView = VK_NULL_HANDLE;
        VkFramebuffer newSmaaBlendWeightFramebuffer = VK_NULL_HANDLE;
        VkPipeline newPostSmaaEdgePipeline = VK_NULL_HANDLE;
        VkPipeline newPostSmaaBlendWeightPipeline = VK_NULL_HANDLE;
        VkPipeline newPostSmaaNeighborhoodPipeline = VK_NULL_HANDLE;

        if (offscreenScene) {
            const VkAttachmentLoadOp overlayLoadOp = IsScenePostProcessEnabled()
                ? VK_ATTACHMENT_LOAD_OP_DONT_CARE
                : VK_ATTACHMENT_LOAD_OP_LOAD;
            if (!CreateRenderPass(surfaceFormat.format,
                    VK_ATTACHMENT_LOAD_OP_CLEAR,
                    VK_IMAGE_LAYOUT_UNDEFINED,
                    VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL,
                    &newRenderPass)
                || !CreateRenderPass(surfaceFormat.format,
                    overlayLoadOp,
                    VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL,
                    VK_IMAGE_LAYOUT_PRESENT_SRC_KHR,
                    &newOverlayRenderPass)
                || !CreateRenderPass(VK_FORMAT_B8G8R8A8_UNORM, VK_ATTACHMENT_LOAD_OP_DONT_CARE,
                    VK_IMAGE_LAYOUT_UNDEFINED, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL, &postPass.handle, true)) {
                if (newOverlayRenderPass != VK_NULL_HANDLE) {
                    vkDestroyRenderPass(m_device, newOverlayRenderPass, nullptr);
                }
                if (newRenderPass != VK_NULL_HANDLE) {
                    vkDestroyRenderPass(m_device, newRenderPass, nullptr);
                }
                vkDestroyImageView(m_device, newDepthImageView, nullptr);
                vkFreeMemory(m_device, newDepthMemory, nullptr);
                vkDestroyImage(m_device, newDepthImage, nullptr);
                vkDestroySwapchainKHR(m_device, newSwapChain, nullptr);
                return false;
            }
            if (IsFxaaEnabled()) {
                if (!CreatePostPipeline(newOverlayRenderPass, m_postFxaaFragmentShaderModule, "PSMainFXAA", &newPostPipeline)) {
                    vkDestroyRenderPass(m_device, newOverlayRenderPass, nullptr);
                    vkDestroyRenderPass(m_device, newRenderPass, nullptr);
                    vkDestroyImageView(m_device, newDepthImageView, nullptr);
                    vkFreeMemory(m_device, newDepthMemory, nullptr);
                    vkDestroyImage(m_device, newDepthImage, nullptr);
                    vkDestroySwapchainKHR(m_device, newSwapChain, nullptr);
                    return false;
                }
            } else if (IsSmaaEnabled()
                && (!CreatePostPipeline(postPass.handle, m_postSmaaEdgeFragmentShaderModule, "PSMainSMAAEdge", &newPostSmaaEdgePipeline)
                || (resolveMode == 0 && !CreatePostPipeline(postPass.handle, m_postSmaaBlendWeightFragmentShaderModule, "PSMainSMAABlendWeight", &newPostSmaaBlendWeightPipeline))
                || !CreatePostPipeline(newOverlayRenderPass, m_postSmaaNeighborhoodFragmentShaderModule, "PSMainSMAANeighborhood", &newPostSmaaNeighborhoodPipeline, &resolveMode))) {
                if (newPostSmaaNeighborhoodPipeline != VK_NULL_HANDLE) {
                    vkDestroyPipeline(m_device, newPostSmaaNeighborhoodPipeline, nullptr);
                }
                if (newPostSmaaBlendWeightPipeline != VK_NULL_HANDLE) {
                    vkDestroyPipeline(m_device, newPostSmaaBlendWeightPipeline, nullptr);
                }
                if (newPostSmaaEdgePipeline != VK_NULL_HANDLE) {
                    vkDestroyPipeline(m_device, newPostSmaaEdgePipeline, nullptr);
                }
                vkDestroyRenderPass(m_device, newOverlayRenderPass, nullptr);
                vkDestroyRenderPass(m_device, newRenderPass, nullptr);
                vkDestroyImageView(m_device, newDepthImageView, nullptr);
                vkFreeMemory(m_device, newDepthMemory, nullptr);
                vkDestroyImage(m_device, newDepthImage, nullptr);
                vkDestroySwapchainKHR(m_device, newSwapChain, nullptr);
                return false;
            }
        } else if (!CreateRenderPass(surfaceFormat.format,
                VK_ATTACHMENT_LOAD_OP_CLEAR,
                VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL,
                VK_IMAGE_LAYOUT_PRESENT_SRC_KHR,
                &newRenderPass)) {
            vkDestroyImageView(m_device, newDepthImageView, nullptr);
            vkFreeMemory(m_device, newDepthMemory, nullptr);
            vkDestroyImage(m_device, newDepthImage, nullptr);
            vkDestroySwapchainKHR(m_device, newSwapChain, nullptr);
            return false;
        }

        std::vector<VkImageView> newImageViews;
        if (!CreateImageViews(newImages, surfaceFormat.format, &newImageViews)) {
            if (newPostPipeline != VK_NULL_HANDLE) {
                vkDestroyPipeline(m_device, newPostPipeline, nullptr);
            }
            if (newOverlayRenderPass != VK_NULL_HANDLE) {
                vkDestroyRenderPass(m_device, newOverlayRenderPass, nullptr);
            }
            vkDestroyRenderPass(m_device, newRenderPass, nullptr);
            vkDestroyImageView(m_device, newDepthImageView, nullptr);
            vkFreeMemory(m_device, newDepthMemory, nullptr);
            vkDestroyImage(m_device, newDepthImage, nullptr);
            vkDestroySwapchainKHR(m_device, newSwapChain, nullptr);
            return false;
        }

        VkImage newOverlayDepthImage = VK_NULL_HANDLE;
        VkDeviceMemory newOverlayDepthMemory = VK_NULL_HANDLE;
        VkImageView newOverlayDepthImageView = VK_NULL_HANDLE;
        struct OverlayDepthGuard {
            VkDevice device = VK_NULL_HANDLE;
            VkImage* image = nullptr;
            VkDeviceMemory* memory = nullptr;
            VkImageView* view = nullptr;
            bool active = true;
            OverlayDepthGuard(VkDevice deviceIn, VkImage* imageIn, VkDeviceMemory* memoryIn, VkImageView* viewIn)
                : device(deviceIn), image(imageIn), memory(memoryIn), view(viewIn), active(true)
            {
            }
            ~OverlayDepthGuard()
            {
                if (!active || device == VK_NULL_HANDLE) {
                    return;
                }
                if (view && *view != VK_NULL_HANDLE) {
                    vkDestroyImageView(device, *view, nullptr);
                }
                if (memory && *memory != VK_NULL_HANDLE) {
                    vkFreeMemory(device, *memory, nullptr);
                }
                if (image && *image != VK_NULL_HANDLE) {
                    vkDestroyImage(device, *image, nullptr);
                }
            }
        } overlayDepthGuard(m_device, &newOverlayDepthImage, &newOverlayDepthMemory, &newOverlayDepthImageView);
        VkImageView framebufferDepthView = newDepthImageView;
        if (offscreenScene && (sceneExtent.width != extent.width || sceneExtent.height != extent.height
            || needsScreenResources)) {
            // Intermediate post passes are color-only. Only the final overlay needs depth.
            if (!CreateDepthResources(extent, &newOverlayDepthImage, &newOverlayDepthMemory, &newOverlayDepthImageView)) {
                DestroyImageViews(newImageViews);
                if (newPostPipeline != VK_NULL_HANDLE) {
                    vkDestroyPipeline(m_device, newPostPipeline, nullptr);
                }
                if (newOverlayRenderPass != VK_NULL_HANDLE) {
                    vkDestroyRenderPass(m_device, newOverlayRenderPass, nullptr);
                }
                vkDestroyRenderPass(m_device, newRenderPass, nullptr);
                vkDestroyImageView(m_device, newDepthImageView, nullptr);
                vkFreeMemory(m_device, newDepthMemory, nullptr);
                vkDestroyImage(m_device, newDepthImage, nullptr);
                vkDestroySwapchainKHR(m_device, newSwapChain, nullptr);
                return false;
            }
            framebufferDepthView = newOverlayDepthImageView;
        }

        std::vector<VkFramebuffer> newFramebuffers;
        const VkRenderPass framebufferRenderPass = newOverlayRenderPass != VK_NULL_HANDLE ? newOverlayRenderPass : newRenderPass;
        if (!CreateFramebuffers(framebufferRenderPass, newImageViews, framebufferDepthView, extent, &newFramebuffers)) {
            DestroyImageViews(newImageViews);
            if (newPostPipeline != VK_NULL_HANDLE) {
                vkDestroyPipeline(m_device, newPostPipeline, nullptr);
            }
            if (newOverlayRenderPass != VK_NULL_HANDLE) {
                vkDestroyRenderPass(m_device, newOverlayRenderPass, nullptr);
            }
            vkDestroyRenderPass(m_device, newRenderPass, nullptr);
            vkDestroyImageView(m_device, newDepthImageView, nullptr);
            vkFreeMemory(m_device, newDepthMemory, nullptr);
            vkDestroyImage(m_device, newDepthImage, nullptr);
            vkDestroySwapchainKHR(m_device, newSwapChain, nullptr);
            return false;
        }

        if (offscreenScene) {
            if (!CreateSceneColorResources(sceneExtent, &newSceneImage, &newSceneMemory, &newSceneImageView)
                || !CreateSceneFramebuffer(newRenderPass, newSceneImageView, newDepthImageView, sceneExtent, &newSceneFramebuffer)) {
                if (newSceneFramebuffer != VK_NULL_HANDLE) {
                    vkDestroyFramebuffer(m_device, newSceneFramebuffer, nullptr);
                }
                if (newSceneImageView != VK_NULL_HANDLE) {
                    vkDestroyImageView(m_device, newSceneImageView, nullptr);
                }
                if (newSceneMemory != VK_NULL_HANDLE) {
                    vkFreeMemory(m_device, newSceneMemory, nullptr);
                }
                if (newSceneImage != VK_NULL_HANDLE) {
                    vkDestroyImage(m_device, newSceneImage, nullptr);
                }
                DestroyFramebuffers(newFramebuffers);
                DestroyImageViews(newImageViews);
                if (newPostPipeline != VK_NULL_HANDLE) {
                    vkDestroyPipeline(m_device, newPostPipeline, nullptr);
                }
                vkDestroyRenderPass(m_device, newOverlayRenderPass, nullptr);
                vkDestroyRenderPass(m_device, newRenderPass, nullptr);
                vkDestroyImageView(m_device, newDepthImageView, nullptr);
                vkFreeMemory(m_device, newDepthMemory, nullptr);
                vkDestroyImage(m_device, newDepthImage, nullptr);
                vkDestroySwapchainKHR(m_device, newSwapChain, nullptr);
                return false;
            }

            if (IsSmaaEnabled()) {
                if (!CreateSceneColorResources(sceneExtent, &newSmaaEdgeImage, &newSmaaEdgeMemory, &newSmaaEdgeImageView)
                    || !CreateSceneFramebuffer(postPass.handle, newSmaaEdgeImageView, VK_NULL_HANDLE, sceneExtent, &newSmaaEdgeFramebuffer)
                    || (resolveMode == 0 && (!CreateSceneColorResources(sceneExtent, &newSmaaBlendWeightImage,
                            &newSmaaBlendWeightMemory, &newSmaaBlendWeightImageView)
                        || !CreateSceneFramebuffer(postPass.handle, newSmaaBlendWeightImageView, VK_NULL_HANDLE,
                            sceneExtent, &newSmaaBlendWeightFramebuffer)))) {
                    if (newSmaaBlendWeightFramebuffer != VK_NULL_HANDLE) {
                        vkDestroyFramebuffer(m_device, newSmaaBlendWeightFramebuffer, nullptr);
                    }
                    if (newSmaaBlendWeightImageView != VK_NULL_HANDLE) {
                        vkDestroyImageView(m_device, newSmaaBlendWeightImageView, nullptr);
                    }
                    if (newSmaaBlendWeightMemory != VK_NULL_HANDLE) {
                        vkFreeMemory(m_device, newSmaaBlendWeightMemory, nullptr);
                    }
                    if (newSmaaBlendWeightImage != VK_NULL_HANDLE) {
                        vkDestroyImage(m_device, newSmaaBlendWeightImage, nullptr);
                    }
                    if (newSmaaEdgeFramebuffer != VK_NULL_HANDLE) {
                        vkDestroyFramebuffer(m_device, newSmaaEdgeFramebuffer, nullptr);
                    }
                    if (newSmaaEdgeImageView != VK_NULL_HANDLE) {
                        vkDestroyImageView(m_device, newSmaaEdgeImageView, nullptr);
                    }
                    if (newSmaaEdgeMemory != VK_NULL_HANDLE) {
                        vkFreeMemory(m_device, newSmaaEdgeMemory, nullptr);
                    }
                    if (newSmaaEdgeImage != VK_NULL_HANDLE) {
                        vkDestroyImage(m_device, newSmaaEdgeImage, nullptr);
                    }
                    if (newSceneFramebuffer != VK_NULL_HANDLE) {
                        vkDestroyFramebuffer(m_device, newSceneFramebuffer, nullptr);
                    }
                    if (newSceneImageView != VK_NULL_HANDLE) {
                        vkDestroyImageView(m_device, newSceneImageView, nullptr);
                    }
                    if (newSceneMemory != VK_NULL_HANDLE) {
                        vkFreeMemory(m_device, newSceneMemory, nullptr);
                    }
                    if (newSceneImage != VK_NULL_HANDLE) {
                        vkDestroyImage(m_device, newSceneImage, nullptr);
                    }
                    DestroyFramebuffers(newFramebuffers);
                    DestroyImageViews(newImageViews);
                    if (newPostSmaaNeighborhoodPipeline != VK_NULL_HANDLE) {
                        vkDestroyPipeline(m_device, newPostSmaaNeighborhoodPipeline, nullptr);
                    }
                    if (newPostSmaaBlendWeightPipeline != VK_NULL_HANDLE) {
                        vkDestroyPipeline(m_device, newPostSmaaBlendWeightPipeline, nullptr);
                    }
                    if (newPostSmaaEdgePipeline != VK_NULL_HANDLE) {
                        vkDestroyPipeline(m_device, newPostSmaaEdgePipeline, nullptr);
                    }
                    if (newPostPipeline != VK_NULL_HANDLE) {
                        vkDestroyPipeline(m_device, newPostPipeline, nullptr);
                    }
                    vkDestroyRenderPass(m_device, newOverlayRenderPass, nullptr);
                    vkDestroyRenderPass(m_device, newRenderPass, nullptr);
                    vkDestroyImageView(m_device, newDepthImageView, nullptr);
                    vkFreeMemory(m_device, newDepthMemory, nullptr);
                    vkDestroyImage(m_device, newDepthImage, nullptr);
                    vkDestroySwapchainKHR(m_device, newSwapChain, nullptr);
                    return false;
                }
            }
        }

        VkSemaphoreCreateInfo semaphoreInfo{};
        semaphoreInfo.sType = VK_STRUCTURE_TYPE_SEMAPHORE_CREATE_INFO;
        std::vector<VkSemaphore> newRenderFinishedSemaphores;
        newRenderFinishedSemaphores.reserve(newImages.size());
        for (size_t i = 0; i < newImages.size(); ++i) {
            VkSemaphore semaphore = VK_NULL_HANDLE;
            result = vkCreateSemaphore(m_device, &semaphoreInfo, nullptr, &semaphore);
            if (result != VK_SUCCESS) {
                m_bootstrap.initHr = static_cast<int>(result);
                DbgError("[Render] Vulkan present semaphore creation failed (vk=%d).\n", static_cast<int>(result));
                break;
            }
            newRenderFinishedSemaphores.push_back(semaphore);
        }

        std::vector<VkCommandBuffer> newCommandBuffers;
        if (result != VK_SUCCESS
            || !AllocateCommandBuffers(kFramesInFlight, &newCommandBuffers)) {
            for (VkSemaphore semaphore : newRenderFinishedSemaphores) {
                vkDestroySemaphore(m_device, semaphore, nullptr);
            }
            if (newSceneFramebuffer != VK_NULL_HANDLE) {
                vkDestroyFramebuffer(m_device, newSceneFramebuffer, nullptr);
            }
            if (newSceneImageView != VK_NULL_HANDLE) {
                vkDestroyImageView(m_device, newSceneImageView, nullptr);
            }
            if (newSceneMemory != VK_NULL_HANDLE) {
                vkFreeMemory(m_device, newSceneMemory, nullptr);
            }
            if (newSceneImage != VK_NULL_HANDLE) {
                vkDestroyImage(m_device, newSceneImage, nullptr);
            }
            DestroyFramebuffers(newFramebuffers);
            DestroyImageViews(newImageViews);
            if (newPostPipeline != VK_NULL_HANDLE) {
                vkDestroyPipeline(m_device, newPostPipeline, nullptr);
            }
            if (newOverlayRenderPass != VK_NULL_HANDLE) {
                vkDestroyRenderPass(m_device, newOverlayRenderPass, nullptr);
            }
            vkDestroyRenderPass(m_device, newRenderPass, nullptr);
            vkDestroyImageView(m_device, newDepthImageView, nullptr);
            vkFreeMemory(m_device, newDepthMemory, nullptr);
            vkDestroyImage(m_device, newDepthImage, nullptr);
            vkDestroySwapchainKHR(m_device, newSwapChain, nullptr);
            return false;
        }

        overlayDepthGuard.active = false;
        DestroySwapChainResources();
        m_swapChain = newSwapChain;
        m_swapChainImages = std::move(newImages);
#if RO_PLATFORM_LINUX
        // One acquired image may still be awaiting presentation when the next
        // frame acquires its own. Leave at least the surface minimum available.
        m_usePresenter = m_presentQueueFamilyIndex == m_graphicsQueueFamilyIndex &&
            m_presentQueue != m_graphicsQueue && presentMode == VK_PRESENT_MODE_MAILBOX_KHR &&
            m_swapChainImages.size() >= support.capabilities.minImageCount + 2 &&
            !m_x11SoftwarePresent && m_presenter.Start();
        if (m_usePresenter) DbgLog("[Render] Wayland asynchronous mailbox presentation enabled.\n");
        else m_presenter.Stop();
#endif
        m_renderFinishedSemaphores = std::move(newRenderFinishedSemaphores);
        m_swapChainImageLayouts.assign(m_swapChainImages.size(), VK_IMAGE_LAYOUT_UNDEFINED);
        m_swapChainImageViews = std::move(newImageViews);
        m_swapChainFormat = surfaceFormat.format;
        m_swapChainExtent = extent;
        m_sceneExtent = offscreenScene ? sceneExtent : extent;
        m_storeSceneDepth = offscreenScene && GetCachedGraphicsSettings().ssaoEnabled;
        m_intermediatePass = postPass.handle;
        postPass.handle = VK_NULL_HANDLE;
        m_renderPass = newRenderPass;
        m_overlayRenderPass = newOverlayRenderPass;
        m_postPipeline = newPostPipeline;
        m_postSmaaEdgePipeline = newPostSmaaEdgePipeline;
        m_postSmaaBlendWeightPipeline = newPostSmaaBlendWeightPipeline;
        m_postSmaaNeighborhoodPipeline = newPostSmaaNeighborhoodPipeline;
        m_sceneImage = newSceneImage;
        m_sceneMemory = newSceneMemory;
        m_sceneImageView = newSceneImageView;
        m_sceneFramebuffer = newSceneFramebuffer;
        m_smaaEdgeImage = newSmaaEdgeImage;
        m_smaaEdgeMemory = newSmaaEdgeMemory;
        m_smaaEdgeImageView = newSmaaEdgeImageView;
        m_smaaEdgeFramebuffer = newSmaaEdgeFramebuffer;
        m_smaaBlendWeightImage = newSmaaBlendWeightImage;
        m_smaaBlendWeightMemory = newSmaaBlendWeightMemory;
        m_smaaBlendWeightImageView = newSmaaBlendWeightImageView;
        m_smaaBlendWeightFramebuffer = newSmaaBlendWeightFramebuffer;
        m_depthImage = newDepthImage;
        m_depthMemory = newDepthMemory;
        m_depthImageView = newDepthImageView;
        m_overlayDepthImage = newOverlayDepthImage;
        m_overlayDepthMemory = newOverlayDepthMemory;
        m_overlayDepthImageView = newOverlayDepthImageView;
        m_framebuffers = std::move(newFramebuffers);
        m_commandBuffers = std::move(newCommandBuffers);
        m_currentImageIndex = 0;
        m_overlayPassPrepared = false;
        if (needsScreenResources && !CreateSsaoSceneResources()) {
            DbgLog("[Render][Vulkan] Screen effect resources unavailable; continuing without SSAO/distortion.\n");
            m_bootstrap.initHr = static_cast<int>(VK_SUCCESS);
        }
        return true;
    }

    bool CreateRenderPass(VkFormat format, VkAttachmentLoadOp colorLoadOp, VkImageLayout colorInitialLayout, VkImageLayout colorFinalLayout, VkRenderPass* outRenderPass, bool colorOnly = false)
    {
        if (!outRenderPass) {
            return false;
        }

        *outRenderPass = VK_NULL_HANDLE;
        VkAttachmentDescription colorAttachment{};
        colorAttachment.format = format;
        colorAttachment.samples = VK_SAMPLE_COUNT_1_BIT;
        colorAttachment.loadOp = colorLoadOp;
        colorAttachment.storeOp = VK_ATTACHMENT_STORE_OP_STORE;
        colorAttachment.stencilLoadOp = VK_ATTACHMENT_LOAD_OP_DONT_CARE;
        colorAttachment.stencilStoreOp = VK_ATTACHMENT_STORE_OP_DONT_CARE;
        colorAttachment.initialLayout = colorInitialLayout;
        colorAttachment.finalLayout = colorFinalLayout;

        VkAttachmentReference colorRef{};
        colorRef.attachment = 0;
        colorRef.layout = VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL;

        VkAttachmentDescription depthAttachment{};
        depthAttachment.format = m_depthFormat;
        depthAttachment.samples = VK_SAMPLE_COUNT_1_BIT;
        depthAttachment.loadOp = VK_ATTACHMENT_LOAD_OP_CLEAR;
        // Only the offscreen SSAO pass consumes depth after rasterization.
        depthAttachment.storeOp = colorFinalLayout == VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL
            && GetCachedGraphicsSettings().ssaoEnabled ? VK_ATTACHMENT_STORE_OP_STORE : VK_ATTACHMENT_STORE_OP_DONT_CARE;
        depthAttachment.stencilLoadOp = VK_ATTACHMENT_LOAD_OP_DONT_CARE;
        depthAttachment.stencilStoreOp = VK_ATTACHMENT_STORE_OP_DONT_CARE;
        depthAttachment.initialLayout = VK_IMAGE_LAYOUT_UNDEFINED;
        depthAttachment.finalLayout = VK_IMAGE_LAYOUT_DEPTH_STENCIL_READ_ONLY_OPTIMAL;

        VkAttachmentReference depthRef{};
        depthRef.attachment = 1;
        depthRef.layout = VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL;

        VkSubpassDescription subpass{};
        subpass.pipelineBindPoint = VK_PIPELINE_BIND_POINT_GRAPHICS;
        subpass.colorAttachmentCount = 1;
        subpass.pColorAttachments = &colorRef;
        subpass.pDepthStencilAttachment = colorOnly ? nullptr : &depthRef;

        VkSubpassDependency dependency{};
        dependency.srcSubpass = VK_SUBPASS_EXTERNAL;
        dependency.dstSubpass = 0;
        dependency.srcStageMask = VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT | VK_PIPELINE_STAGE_EARLY_FRAGMENT_TESTS_BIT;
        dependency.dstStageMask = VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT | VK_PIPELINE_STAGE_EARLY_FRAGMENT_TESTS_BIT;
        dependency.dstAccessMask = VK_ACCESS_COLOR_ATTACHMENT_READ_BIT | VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT
            | VK_ACCESS_DEPTH_STENCIL_ATTACHMENT_WRITE_BIT;

        VkSubpassDependency depthReadDependency{};
        depthReadDependency.srcSubpass = 0;
        depthReadDependency.dstSubpass = VK_SUBPASS_EXTERNAL;
        // The external dependency also covers color stores before the
        // final layout transition and subsequent sampling or readback.
        depthReadDependency.srcStageMask = VK_PIPELINE_STAGE_EARLY_FRAGMENT_TESTS_BIT | VK_PIPELINE_STAGE_LATE_FRAGMENT_TESTS_BIT
            | VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT;
        depthReadDependency.dstStageMask = VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT | VK_PIPELINE_STAGE_TRANSFER_BIT;
        depthReadDependency.srcAccessMask = VK_ACCESS_DEPTH_STENCIL_ATTACHMENT_WRITE_BIT | VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT;
        depthReadDependency.dstAccessMask = VK_ACCESS_SHADER_READ_BIT | VK_ACCESS_TRANSFER_READ_BIT;

        const VkAttachmentDescription attachments[] = {
            colorAttachment,
            depthAttachment,
        };

        VkRenderPassCreateInfo renderPassInfo{};
        renderPassInfo.sType = VK_STRUCTURE_TYPE_RENDER_PASS_CREATE_INFO;
        renderPassInfo.attachmentCount = colorOnly ? 1u : 2u;
        renderPassInfo.pAttachments = attachments;
        renderPassInfo.subpassCount = 1;
        renderPassInfo.pSubpasses = &subpass;
        const VkSubpassDependency dependencies[] = { dependency, depthReadDependency };
        renderPassInfo.dependencyCount = static_cast<uint32_t>(std::size(dependencies));
        renderPassInfo.pDependencies = dependencies;

        const VkResult result = vkCreateRenderPass(m_device, &renderPassInfo, nullptr, outRenderPass);
        if (result != VK_SUCCESS) {
            m_bootstrap.initHr = static_cast<int>(result);
            DbgError("[Render] Vulkan vkCreateRenderPass failed (vk=%d).\n", static_cast<int>(result));
            return false;
        }
        return true;
    }

    bool CreateSceneFramebuffer(VkRenderPass renderPass, VkImageView colorImageView, VkImageView depthImageView,
        const VkExtent2D& extent, VkFramebuffer* outFramebuffer)
    {
        if (!outFramebuffer || renderPass == VK_NULL_HANDLE || colorImageView == VK_NULL_HANDLE) {
            return false;
        }

        *outFramebuffer = VK_NULL_HANDLE;
        const VkImageView attachments[] = {
            colorImageView,
            depthImageView,
        };

        VkFramebufferCreateInfo framebufferInfo{};
        framebufferInfo.sType = VK_STRUCTURE_TYPE_FRAMEBUFFER_CREATE_INFO;
        framebufferInfo.renderPass = renderPass;
        framebufferInfo.attachmentCount = depthImageView ? 2u : 1u;
        framebufferInfo.pAttachments = attachments;
        framebufferInfo.width = extent.width;
        framebufferInfo.height = extent.height;
        framebufferInfo.layers = 1;

        const VkResult result = vkCreateFramebuffer(m_device, &framebufferInfo, nullptr, outFramebuffer);
        if (result != VK_SUCCESS) {
            m_bootstrap.initHr = static_cast<int>(result);
            return false;
        }
        return true;
    }

    bool CreateSsaoSceneResources()
    {
        if (m_sceneImage == VK_NULL_HANDLE || m_depthImageView == VK_NULL_HANDLE
            || m_overlayDepthImageView == VK_NULL_HANDLE || m_sceneExtent.width == 0 || m_sceneExtent.height == 0) {
            return false;
        }
        if (!CreateSceneColorResources(m_sceneExtent, &m_ssaoImage, &m_ssaoMemory, &m_ssaoImageView)
            || !CreateSceneFramebuffer(m_intermediatePass, m_ssaoImageView, VK_NULL_HANDLE, m_sceneExtent, &m_ssaoFramebuffer)) {
            DestroySsaoSceneResources();
            return false;
        }
        // Quality can change while playing without recreating the swapchain.
        for (uint32_t quality = 0; quality < std::size(m_screenPipelines); ++quality) {
            if (!CreatePostPipeline(m_intermediatePass, m_postSsaoFragmentShaderModule, "main",
                    &m_screenPipelines[quality], &quality)) {
                DestroySsaoSceneResources();
                return false;
            }
        }
        m_ssaoReady = true;
        return true;
    }

    void DestroySsaoSceneResources()
    {
        m_ssaoReady = false;
        if (m_device != VK_NULL_HANDLE && m_ssaoFramebuffer != VK_NULL_HANDLE) {
            vkDestroyFramebuffer(m_device, m_ssaoFramebuffer, nullptr);
            m_ssaoFramebuffer = VK_NULL_HANDLE;
        }
        for (auto& pipeline : m_screenPipelines) {
            if (pipeline) vkDestroyPipeline(m_device, pipeline, nullptr);
            pipeline = VK_NULL_HANDLE;
        }
        if (m_device != VK_NULL_HANDLE && m_ssaoImageView != VK_NULL_HANDLE) {
            vkDestroyImageView(m_device, m_ssaoImageView, nullptr);
            m_ssaoImageView = VK_NULL_HANDLE;
        }
        if (m_device != VK_NULL_HANDLE && m_ssaoMemory != VK_NULL_HANDLE) {
            vkFreeMemory(m_device, m_ssaoMemory, nullptr);
            m_ssaoMemory = VK_NULL_HANDLE;
        }
        if (m_device != VK_NULL_HANDLE && m_ssaoImage != VK_NULL_HANDLE) {
            vkDestroyImage(m_device, m_ssaoImage, nullptr);
            m_ssaoImage = VK_NULL_HANDLE;
        }
    }

    bool CreateImageViews(const std::vector<VkImage>& images, VkFormat format, std::vector<VkImageView>* outViews)
    {
        if (!outViews) {
            return false;
        }

        outViews->clear();
        outViews->reserve(images.size());
        for (VkImage image : images) {
            VkImageViewCreateInfo viewInfo{};
            viewInfo.sType = VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO;
            viewInfo.image = image;
            viewInfo.viewType = VK_IMAGE_VIEW_TYPE_2D;
            viewInfo.format = format;
            viewInfo.subresourceRange.aspectMask = VK_IMAGE_ASPECT_COLOR_BIT;
            viewInfo.subresourceRange.baseMipLevel = 0;
            viewInfo.subresourceRange.levelCount = 1;
            viewInfo.subresourceRange.baseArrayLayer = 0;
            viewInfo.subresourceRange.layerCount = 1;

            VkImageView imageView = VK_NULL_HANDLE;
            const VkResult result = vkCreateImageView(m_device, &viewInfo, nullptr, &imageView);
            if (result != VK_SUCCESS) {
                m_bootstrap.initHr = static_cast<int>(result);
                DbgError("[Render] Vulkan vkCreateImageView failed (vk=%d).\n", static_cast<int>(result));
                DestroyImageViews(*outViews);
                return false;
            }
            outViews->push_back(imageView);
        }
        return true;
    }

    bool CreateFramebuffers(VkRenderPass renderPass, const std::vector<VkImageView>& imageViews,
        VkImageView depthImageView,
        const VkExtent2D& extent, std::vector<VkFramebuffer>* outFramebuffers)
    {
        if (!outFramebuffers || depthImageView == VK_NULL_HANDLE) {
            return false;
        }

        outFramebuffers->clear();
        outFramebuffers->reserve(imageViews.size());
        for (VkImageView imageView : imageViews) {
            const VkImageView attachments[] = {
                imageView,
                depthImageView,
            };
            VkFramebufferCreateInfo framebufferInfo{};
            framebufferInfo.sType = VK_STRUCTURE_TYPE_FRAMEBUFFER_CREATE_INFO;
            framebufferInfo.renderPass = renderPass;
            framebufferInfo.attachmentCount = static_cast<uint32_t>(std::size(attachments));
            framebufferInfo.pAttachments = attachments;
            framebufferInfo.width = extent.width;
            framebufferInfo.height = extent.height;
            framebufferInfo.layers = 1;

            VkFramebuffer framebuffer = VK_NULL_HANDLE;
            const VkResult result = vkCreateFramebuffer(m_device, &framebufferInfo, nullptr, &framebuffer);
            if (result != VK_SUCCESS) {
                m_bootstrap.initHr = static_cast<int>(result);
                DbgError("[Render] Vulkan vkCreateFramebuffer failed (vk=%d).\n", static_cast<int>(result));
                DestroyFramebuffers(*outFramebuffers);
                return false;
            }
            outFramebuffers->push_back(framebuffer);
        }
        return true;
    }

    bool AllocateCommandBuffers(uint32_t count, std::vector<VkCommandBuffer>* outCommandBuffers)
    {
        if (!outCommandBuffers) {
            return false;
        }

        outCommandBuffers->assign(count, VK_NULL_HANDLE);
        VkCommandBufferAllocateInfo allocInfo{};
        allocInfo.sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO;
        allocInfo.commandPool = m_commandPool;
        allocInfo.level = VK_COMMAND_BUFFER_LEVEL_PRIMARY;
        allocInfo.commandBufferCount = count;

        const VkResult result = vkAllocateCommandBuffers(m_device, &allocInfo, outCommandBuffers->data());
        if (result != VK_SUCCESS) {
            m_bootstrap.initHr = static_cast<int>(result);
            DbgError("[Render] Vulkan vkAllocateCommandBuffers failed (vk=%d).\n", static_cast<int>(result));
            outCommandBuffers->clear();
            return false;
        }
        return true;
    }

    void DestroyFramebuffers(std::vector<VkFramebuffer>& framebuffers)
    {
        for (VkFramebuffer framebuffer : framebuffers) {
            vkDestroyFramebuffer(m_device, framebuffer, nullptr);
        }
        framebuffers.clear();
    }

    void DestroyImageViews(std::vector<VkImageView>& imageViews)
    {
        for (VkImageView imageView : imageViews) {
            vkDestroyImageView(m_device, imageView, nullptr);
        }
        imageViews.clear();
    }

    void DestroySwapChainResources()
    {
        if (m_device == VK_NULL_HANDLE) {
            return;
        }

        for (auto& frame : m_frames) ReleasePendingTransferResources(frame);
        ReleaseCachedPipelines();

        if (!m_commandBuffers.empty()) {
            vkFreeCommandBuffers(m_device, m_commandPool, static_cast<uint32_t>(m_commandBuffers.size()), m_commandBuffers.data());
            m_commandBuffers.clear();
        }
        if (m_postPipeline != VK_NULL_HANDLE) {
            vkDestroyPipeline(m_device, m_postPipeline, nullptr);
            m_postPipeline = VK_NULL_HANDLE;
        }
        if (m_postSmaaEdgePipeline != VK_NULL_HANDLE) {
            vkDestroyPipeline(m_device, m_postSmaaEdgePipeline, nullptr);
            m_postSmaaEdgePipeline = VK_NULL_HANDLE;
        }
        if (m_postSmaaBlendWeightPipeline != VK_NULL_HANDLE) {
            vkDestroyPipeline(m_device, m_postSmaaBlendWeightPipeline, nullptr);
            m_postSmaaBlendWeightPipeline = VK_NULL_HANDLE;
        }
        if (m_postSmaaNeighborhoodPipeline != VK_NULL_HANDLE) {
            vkDestroyPipeline(m_device, m_postSmaaNeighborhoodPipeline, nullptr);
            m_postSmaaNeighborhoodPipeline = VK_NULL_HANDLE;
        }
        DestroyFramebuffers(m_framebuffers);
        DestroySsaoSceneResources();
        DestroyImageViews(m_swapChainImageViews);
        if (m_smaaBlendWeightFramebuffer != VK_NULL_HANDLE) {
            vkDestroyFramebuffer(m_device, m_smaaBlendWeightFramebuffer, nullptr);
            m_smaaBlendWeightFramebuffer = VK_NULL_HANDLE;
        }
        if (m_smaaBlendWeightImageView != VK_NULL_HANDLE) {
            vkDestroyImageView(m_device, m_smaaBlendWeightImageView, nullptr);
            m_smaaBlendWeightImageView = VK_NULL_HANDLE;
        }
        if (m_smaaBlendWeightMemory != VK_NULL_HANDLE) {
            vkFreeMemory(m_device, m_smaaBlendWeightMemory, nullptr);
            m_smaaBlendWeightMemory = VK_NULL_HANDLE;
        }
        if (m_smaaBlendWeightImage != VK_NULL_HANDLE) {
            vkDestroyImage(m_device, m_smaaBlendWeightImage, nullptr);
            m_smaaBlendWeightImage = VK_NULL_HANDLE;
        }
        if (m_smaaEdgeFramebuffer != VK_NULL_HANDLE) {
            vkDestroyFramebuffer(m_device, m_smaaEdgeFramebuffer, nullptr);
            m_smaaEdgeFramebuffer = VK_NULL_HANDLE;
        }
        if (m_smaaEdgeImageView != VK_NULL_HANDLE) {
            vkDestroyImageView(m_device, m_smaaEdgeImageView, nullptr);
            m_smaaEdgeImageView = VK_NULL_HANDLE;
        }
        if (m_smaaEdgeMemory != VK_NULL_HANDLE) {
            vkFreeMemory(m_device, m_smaaEdgeMemory, nullptr);
            m_smaaEdgeMemory = VK_NULL_HANDLE;
        }
        if (m_smaaEdgeImage != VK_NULL_HANDLE) {
            vkDestroyImage(m_device, m_smaaEdgeImage, nullptr);
            m_smaaEdgeImage = VK_NULL_HANDLE;
        }
        if (m_sceneFramebuffer != VK_NULL_HANDLE) {
            vkDestroyFramebuffer(m_device, m_sceneFramebuffer, nullptr);
            m_sceneFramebuffer = VK_NULL_HANDLE;
        }
        if (m_sceneImageView != VK_NULL_HANDLE) {
            vkDestroyImageView(m_device, m_sceneImageView, nullptr);
            m_sceneImageView = VK_NULL_HANDLE;
        }
        if (m_sceneMemory != VK_NULL_HANDLE) {
            vkFreeMemory(m_device, m_sceneMemory, nullptr);
            m_sceneMemory = VK_NULL_HANDLE;
        }
        if (m_sceneImage != VK_NULL_HANDLE) {
            vkDestroyImage(m_device, m_sceneImage, nullptr);
            m_sceneImage = VK_NULL_HANDLE;
        }
        if (m_overlayDepthImageView != VK_NULL_HANDLE) {
            vkDestroyImageView(m_device, m_overlayDepthImageView, nullptr);
            m_overlayDepthImageView = VK_NULL_HANDLE;
        }
        if (m_overlayDepthMemory != VK_NULL_HANDLE) {
            vkFreeMemory(m_device, m_overlayDepthMemory, nullptr);
            m_overlayDepthMemory = VK_NULL_HANDLE;
        }
        if (m_overlayDepthImage != VK_NULL_HANDLE) {
            vkDestroyImage(m_device, m_overlayDepthImage, nullptr);
            m_overlayDepthImage = VK_NULL_HANDLE;
        }
        if (m_depthImageView != VK_NULL_HANDLE) {
            vkDestroyImageView(m_device, m_depthImageView, nullptr);
            m_depthImageView = VK_NULL_HANDLE;
        }
        if (m_depthMemory != VK_NULL_HANDLE) {
            vkFreeMemory(m_device, m_depthMemory, nullptr);
            m_depthMemory = VK_NULL_HANDLE;
        }
        if (m_depthImage != VK_NULL_HANDLE) {
            vkDestroyImage(m_device, m_depthImage, nullptr);
            m_depthImage = VK_NULL_HANDLE;
        }
        if (m_intermediatePass != VK_NULL_HANDLE) {
            vkDestroyRenderPass(m_device, m_intermediatePass, nullptr);
            m_intermediatePass = VK_NULL_HANDLE;
        }
        if (m_renderPass != VK_NULL_HANDLE) {
            vkDestroyRenderPass(m_device, m_renderPass, nullptr);
            m_renderPass = VK_NULL_HANDLE;
        }
        if (m_overlayRenderPass != VK_NULL_HANDLE) {
            vkDestroyRenderPass(m_device, m_overlayRenderPass, nullptr);
            m_overlayRenderPass = VK_NULL_HANDLE;
        }
        if (m_swapChain != VK_NULL_HANDLE) {
            vkDestroySwapchainKHR(m_device, m_swapChain, nullptr);
            m_swapChain = VK_NULL_HANDLE;
        }
        for (VkSemaphore semaphore : m_renderFinishedSemaphores) {
            vkDestroySemaphore(m_device, semaphore, nullptr);
        }
        m_renderFinishedSemaphores.clear();
        m_swapChainImages.clear();
        m_swapChainImageLayouts.clear();
        m_overlayPassPrepared = false;
    }

    void RecreateVulkanSceneIfNeeded()
    {
        if (m_swapChain == VK_NULL_HANDLE || m_frameBegun || VulkanSceneResourcesMatch()) {
            return;
        }

        const GraphicsSettings& graphicsSettings = GetCachedGraphicsSettings();
        const int recreateKey = m_renderWidth * 100000 + m_renderHeight * 10 + graphicsSettings.renderScalePercent + (graphicsSettings.ssaoEnabled ? 4 : 0)
            + (graphicsSettings.antiAliasing == AntiAliasingMode::FXAA ? 1 : 0)
            + (graphicsSettings.antiAliasing == AntiAliasingMode::SMAA ? 2 : 0);
        if (recreateKey == m_failedSceneRecreateKey) {
            return;
        }

        ResizeSwapChain();
        m_failedSceneRecreateKey = VulkanSceneResourcesMatch() ? -1 : recreateKey;
    }

    bool VulkanSceneResourcesMatch() const
    {
        const int windowWidth = m_swapChainExtent.width > 0 ? static_cast<int>(m_swapChainExtent.width) : m_renderWidth;
        const int windowHeight = m_swapChainExtent.height > 0 ? static_cast<int>(m_swapChainExtent.height) : m_renderHeight;
        int desiredWidth = windowWidth;
        int desiredHeight = windowHeight;
        const bool wantOffscreen = GraphicsSettingsUseOffscreenScene(RenderBackendType::Vulkan);
        if (wantOffscreen) {
            GetSceneRenderSize(windowWidth, windowHeight, &desiredWidth, &desiredHeight);
        }
        const bool haveOffscreen = m_sceneImage != VK_NULL_HANDLE;
        return wantOffscreen == haveOffscreen
            && m_storeSceneDepth == (wantOffscreen && GetCachedGraphicsSettings().ssaoEnabled)
            && static_cast<int>(m_sceneExtent.width) == desiredWidth
            && static_cast<int>(m_sceneExtent.height) == desiredHeight;
    }

    VkClearColorValue SceneClearColor()
    {
        const auto* mode = g_modeMgr.GetCurrentGameMode();
        m_zoomDetail = ro::zoom::detail(mode && mode->m_view
            ? mode->m_view->GetCameraDistance() : ro::zoom::previewDistance);
        m_actorTiles = {};
        // SMAA only needs coverage, not a stored depth attachment or SSAO tiles.
        m_ssaoMaskActive = m_ssaoReady && m_storeSceneDepth && GetCachedGraphicsSettings().ssaoEnabled;
        m_actorMaskActive = IsSmaaEnabled() || m_ssaoMaskActive;
        auto color = m_pendingClearColor;
        if (m_actorMaskActive) color.float32[3] = 1.0f;
        return color;
    }

    bool EnsureFrameStarted()
    {
        if (m_frameBegun) {
            if (m_renderPassActive) {
                return true;
            }

            VkCommandBuffer commandBuffer = GetCurrentCommandBuffer();
            if (commandBuffer == VK_NULL_HANDLE || m_renderPass == VK_NULL_HANDLE || m_currentImageIndex >= m_framebuffers.size()) {
                return false;
            }

            if (m_sceneImage == VK_NULL_HANDLE) {
                if (!TransitionCurrentSwapChainImage(
                        VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL,
                        VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT,
                        VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT)) {
                    return false;
                }
            }

            VkClearValue clearValues[2]{};
            clearValues[0].color = SceneClearColor();
            clearValues[1].depthStencil.depth = 1.0f;
            clearValues[1].depthStencil.stencil = 0;
            VkRenderPassBeginInfo renderPassInfo{};
            renderPassInfo.sType = VK_STRUCTURE_TYPE_RENDER_PASS_BEGIN_INFO;
            renderPassInfo.renderPass = m_renderPass;
            renderPassInfo.framebuffer = (m_sceneImage != VK_NULL_HANDLE ? m_sceneFramebuffer : m_framebuffers[m_currentImageIndex]);
            renderPassInfo.renderArea.offset = { 0, 0 };
            renderPassInfo.renderArea.extent = (m_sceneImage != VK_NULL_HANDLE && m_sceneExtent.width > 0) ? m_sceneExtent : m_swapChainExtent;
            renderPassInfo.clearValueCount = static_cast<uint32_t>(std::size(clearValues));
            renderPassInfo.pClearValues = clearValues;
            vkCmdBeginRenderPass(commandBuffer, &renderPassInfo, VK_SUBPASS_CONTENTS_INLINE);

            VkViewport viewport{};
            viewport.x = 0.0f;
            viewport.y = 0.0f;
            viewport.width = static_cast<float>((m_sceneImage != VK_NULL_HANDLE && m_sceneExtent.width > 0) ? m_sceneExtent.width : m_swapChainExtent.width);
            viewport.height = static_cast<float>((m_sceneImage != VK_NULL_HANDLE && m_sceneExtent.height > 0) ? m_sceneExtent.height : m_swapChainExtent.height);
            viewport.minDepth = 0.0f;
            viewport.maxDepth = 1.0f;
            vkCmdSetViewport(commandBuffer, 0, 1, &viewport);

            VkRect2D scissor{};
            scissor.offset = { 0, 0 };
            scissor.extent = (m_sceneImage != VK_NULL_HANDLE && m_sceneExtent.width > 0) ? m_sceneExtent : m_swapChainExtent;
            vkCmdSetScissor(commandBuffer, 0, 1, &scissor);

            m_renderPassActive = true;
            return true;
        }
        RecreateVulkanSceneIfNeeded();
        if (m_device == VK_NULL_HANDLE || m_swapChain == VK_NULL_HANDLE || m_commandBuffers.empty()) {
            return false;
        }

        VkResult result = BeginFrame();
        if (result != VK_SUCCESS) {
            return false;
        }

        VkCommandBuffer commandBuffer = GetCurrentCommandBuffer();

        if (m_sceneImage == VK_NULL_HANDLE) {
            if (!TransitionCurrentSwapChainImage(
                    VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL,
                    VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT,
                    VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT)) {
                return false;
            }
        }

        VkClearValue clearValues[2]{};
        clearValues[0].color = SceneClearColor();
        clearValues[1].depthStencil.depth = 1.0f;
        clearValues[1].depthStencil.stencil = 0;
        VkRenderPassBeginInfo renderPassInfo{};
        renderPassInfo.sType = VK_STRUCTURE_TYPE_RENDER_PASS_BEGIN_INFO;
        renderPassInfo.renderPass = m_renderPass;
        renderPassInfo.framebuffer = (m_sceneImage != VK_NULL_HANDLE ? m_sceneFramebuffer : m_framebuffers[m_currentImageIndex]);
        renderPassInfo.renderArea.offset = { 0, 0 };
        renderPassInfo.renderArea.extent = (m_sceneImage != VK_NULL_HANDLE && m_sceneExtent.width > 0) ? m_sceneExtent : m_swapChainExtent;
        renderPassInfo.clearValueCount = static_cast<uint32_t>(std::size(clearValues));
        renderPassInfo.pClearValues = clearValues;
        vkCmdBeginRenderPass(commandBuffer, &renderPassInfo, VK_SUBPASS_CONTENTS_INLINE);

        VkViewport viewport{};
        viewport.x = 0.0f;
        viewport.y = 0.0f;
        viewport.width = static_cast<float>((m_sceneImage != VK_NULL_HANDLE && m_sceneExtent.width > 0) ? m_sceneExtent.width : m_swapChainExtent.width);
        viewport.height = static_cast<float>((m_sceneImage != VK_NULL_HANDLE && m_sceneExtent.height > 0) ? m_sceneExtent.height : m_swapChainExtent.height);
        viewport.minDepth = 0.0f;
        viewport.maxDepth = 1.0f;
        vkCmdSetViewport(commandBuffer, 0, 1, &viewport);

        VkRect2D scissor{};
        scissor.offset = { 0, 0 };
        scissor.extent = (m_sceneImage != VK_NULL_HANDLE && m_sceneExtent.width > 0) ? m_sceneExtent : m_swapChainExtent;
        vkCmdSetScissor(commandBuffer, 0, 1, &scissor);

        m_frameBegun = true;
        m_renderPassActive = true;
        m_overlayPassPrepared = false;
        m_backBufferUploaded = false;
        return true;
    }

    bool EnsureTransferFrameStarted()
    {
        if (m_frameBegun) {
            return !m_renderPassActive;
        }

        RecreateVulkanSceneIfNeeded();

        const VkResult result = BeginFrame();
        if (result != VK_SUCCESS) {
            return false;
        }

        m_frameBegun = true;
        m_renderPassActive = false;
        m_overlayPassPrepared = false;
        return true;
    }

    VkResult BeginFrame()
    {
        m_transferPending = false;
        m_backBufferUploaded = false;
        if (!FlushPendingImmediateUploadBatch()) {
            return static_cast<VkResult>(m_bootstrap.initHr);
        }

        auto& next = m_frames[NextFrameIndex()];
        const double frameFenceWaitStartMs = VulkanNowMs();
        VkResult result = vkWaitForFences(m_device, 1, &next.fence, VK_TRUE, UINT64_MAX);
        const double elapsedFenceMs = VulkanNowMs() - frameFenceWaitStartMs;
        g_vulkanPerfStats.frameFenceWaitMs += elapsedFenceMs;
        g_vulkanPerfStats.peakFenceMs = (std::max)(g_vulkanPerfStats.peakFenceMs, elapsedFenceMs);
        if (result != VK_SUCCESS) {
            DbgError("[Render][Vulkan] vkWaitForFences(frame) failed: %d\n", static_cast<int>(result));
            m_bootstrap.initHr = static_cast<int>(result);
            return result;
        }
        if (next.timer.pending) {
            next.timer.pending = false;
            uint64_t ticks[kGpuPassCount + 1]{};
            if (next.timer.read(m_device, next.timer.pool, 0, next.timer.count + 1, sizeof(ticks), ticks,
                    sizeof(uint64_t), VK_QUERY_RESULT_64_BIT) == VK_SUCCESS) {
                for (uint32_t i = 0; i < next.timer.count; ++i) {
                    const auto pass = static_cast<size_t>(next.timer.passes[i]);
                    g_vulkanPerfStats.passMs[pass] += ((ticks[i + 1] - ticks[i]) & next.timer.mask) * next.timer.tickMs;
                }
                const double ms = ((ticks[next.timer.count] - ticks[0]) & next.timer.mask) * next.timer.tickMs;
                ++g_vulkanPerfStats.gpuSamples;
                g_vulkanPerfStats.gpuMs += ms;
                g_vulkanPerfStats.peakGpuMs = (std::max)(g_vulkanPerfStats.peakGpuMs, ms);
            }
        }
        const double releaseStartMs = VulkanNowMs();
        ReleasePendingTransferResources(next);
        g_vulkanPerfStats.frameReleaseTransferMs += VulkanNowMs() - releaseStartMs;
        if (next.descriptors != VK_NULL_HANDLE) {
            const double resetDescriptorPoolStartMs = VulkanNowMs();
            result = vkResetDescriptorPool(m_device, next.descriptors, 0);
            g_vulkanPerfStats.frameResetDescriptorPoolMs += VulkanNowMs() - resetDescriptorPoolStartMs;
            if (result != VK_SUCCESS) {
                DbgError("[Render][Vulkan] vkResetDescriptorPool failed: %d\n", static_cast<int>(result));
                m_bootstrap.initHr = static_cast<int>(result);
                return result;
            }
        }
        m_descriptorSetCache.clear();
        m_recentDescriptor = 0;
        m_boundVertexPage = m_boundIndexPage = m_quadIndexPage = VK_NULL_HANDLE;
        m_descriptorBuckets.fill(0);
        m_lastDrawPipeline = VK_NULL_HANDLE;
        m_lastDrawSet = VK_NULL_HANDLE;
        m_drawConstantsValid = false;
        // Both the immediate batch and this slot's previous submission have completed here.
        // Earlier transfer cleanup can run mid-upload, before the copy is recorded.
        ResetUploadPageCursors(next.texturePages);
        ResetUploadPageCursors(next.vertexPages);
        ResetUploadPageCursors(next.indexPages);
        m_overlayPassPrepared = false;

        const double acquireImageStartMs = VulkanNowMs();
#if RO_PLATFORM_LINUX
        if (m_usePresenter) {
            result = m_presenter.Acquire(m_device, m_swapChain, next.available, &m_currentImageIndex);
        } else
#endif
        {
            result = vkAcquireNextImageKHR(m_device, m_swapChain, UINT64_MAX, next.available, VK_NULL_HANDLE, &m_currentImageIndex);
        }
        const double elapsedAcquireMs = VulkanNowMs() - acquireImageStartMs;
        g_vulkanPerfStats.frameAcquireImageMs += elapsedAcquireMs;
        g_vulkanPerfStats.peakAcquireMs = (std::max)(g_vulkanPerfStats.peakAcquireMs, elapsedAcquireMs);
        if (result == VK_ERROR_OUT_OF_DATE_KHR) {
            ResizeSwapChain();
            return result;
        }
        if (result != VK_SUCCESS && result != VK_SUBOPTIMAL_KHR) {
            DbgError("[Render][Vulkan] vkAcquireNextImageKHR failed: %d\n", static_cast<int>(result));
            m_bootstrap.initHr = static_cast<int>(result);
            return result;
        }

        m_frameIndex = NextFrameIndex();
        VkCommandBuffer commandBuffer = GetCurrentCommandBuffer();
        const double resetCommandBufferStartMs = VulkanNowMs();
        result = vkResetCommandBuffer(commandBuffer, 0);
        g_vulkanPerfStats.frameResetCommandBufferMs += VulkanNowMs() - resetCommandBufferStartMs;
        if (result != VK_SUCCESS) {
            DbgError("[Render][Vulkan] vkResetCommandBuffer failed: %d\n", static_cast<int>(result));
            m_bootstrap.initHr = static_cast<int>(result);
            return result;
        }

        VkCommandBufferBeginInfo beginInfo{};
        beginInfo.sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO;
        const double beginCommandBufferStartMs = VulkanNowMs();
        result = vkBeginCommandBuffer(commandBuffer, &beginInfo);
        g_vulkanPerfStats.frameBeginCommandBufferMs += VulkanNowMs() - beginCommandBufferStartMs;
        if (result != VK_SUCCESS) {
            DbgError("[Render][Vulkan] vkBeginCommandBuffer failed: %d\n", static_cast<int>(result));
            m_bootstrap.initHr = static_cast<int>(result);
            return result;
        }
        // Shared offscreen color/depth and postprocess targets are overwritten
        // every frame. Order their reuse on the graphics queue without making
        // CPU command recording wait for the preceding GPU submission.
        if (kFramesInFlight > 1) {
            VkMemoryBarrier reuse{};
            reuse.sType = VK_STRUCTURE_TYPE_MEMORY_BARRIER;
            reuse.srcAccessMask = VK_ACCESS_MEMORY_WRITE_BIT;
            reuse.dstAccessMask = VK_ACCESS_MEMORY_READ_BIT | VK_ACCESS_MEMORY_WRITE_BIT;
            vkCmdPipelineBarrier(commandBuffer, VK_PIPELINE_STAGE_ALL_COMMANDS_BIT,
                VK_PIPELINE_STAGE_ALL_COMMANDS_BIT, 0, 1, &reuse, 0, nullptr, 0, nullptr);
        }
        Frame().timer.recording = false;
        if (DebugLogEnabled(DebugLogPerformance)) {
            if (!Frame().timer.initialized) InitializeGpuTimer();
            if (Frame().timer.pool) {
                Frame().timer.count = 0;
                Frame().timer.reset(commandBuffer, Frame().timer.pool, 0, kGpuPassCount + 1);
                Frame().timer.write(commandBuffer, VK_PIPELINE_STAGE_TOP_OF_PIPE_BIT, Frame().timer.pool, 0);
                Frame().timer.recording = true;
            }
        }
        return VK_SUCCESS;
    }

    // Record only the passes that ran. Read the contiguous query range after
    // the existing frame fence, without introducing any GPU waits.
    void EndGpuPass(GpuPass pass)
    {
        auto& timer = Frame().timer;
        if (!timer.recording || timer.count >= kGpuPassCount) return;
        timer.passes[timer.count++] = pass;
        timer.write(GetCurrentCommandBuffer(), VK_PIPELINE_STAGE_BOTTOM_OF_PIPE_BIT, timer.pool, timer.count);
    }

    struct GpuTimer {
        GpuPass passes[kGpuPassCount]{};
        uint32_t count = 0;
        bool initialized = false, recording = false, pending = false;
        VkQueryPool pool = VK_NULL_HANDLE;
        PFN_vkDestroyQueryPool destroy = nullptr;
        PFN_vkCmdResetQueryPool reset = nullptr;
        PFN_vkCmdWriteTimestamp write = nullptr;
        PFN_vkGetQueryPoolResults read = nullptr;
        uint64_t mask = 0;
        double tickMs = 0;
    };

    // Slot ownership follows submission order, independent of swapchain image order.
    // Between frames Frame() still names the latest submission so texture releases
    // and immediate uploads remain ordered after their last possible use.
    struct FrameResources {
        VkFence fence = VK_NULL_HANDLE;
        VkSemaphore available = VK_NULL_HANDLE;
        VkDescriptorPool descriptors = VK_NULL_HANDLE;
        GpuTimer timer;
        std::vector<UploadPage> texturePages, vertexPages, indexPages;
        std::vector<VkBuffer> releaseBuffers;
        std::vector<VkDeviceMemory> releaseMemory;
        std::vector<VulkanTextureHandle*> releaseTextures;
    };
    // All Vulkan backends recycle the same per-frame fences and upload pools.
    static constexpr uint32_t kFramesInFlight = 2;
    std::array<FrameResources, kFramesInFlight> m_frames{};
    uint32_t m_frameIndex = 0;
    uint32_t NextFrameIndex() const { return (m_frameIndex + 1) % kFramesInFlight; }
    FrameResources& Frame() { return m_frames[m_frameIndex]; }
    const FrameResources& Frame() const { return m_frames[m_frameIndex]; }

    void InitializeGpuTimer()
    {
        auto& timer = Frame().timer;
        timer.initialized = true;
        uint32_t count = 0;
        vkGetPhysicalDeviceQueueFamilyProperties(m_physicalDevice, &count, nullptr);
        std::vector<VkQueueFamilyProperties> families(count);
        vkGetPhysicalDeviceQueueFamilyProperties(m_physicalDevice, &count, families.data());
        if (m_graphicsQueueFamilyIndex >= count) return;
        const auto bits = families[m_graphicsQueueFamilyIndex].timestampValidBits;
        if (!bits || bits > 64) return;
        VkPhysicalDeviceProperties properties{};
        vkGetPhysicalDeviceProperties(m_physicalDevice, &properties);
        timer.tickMs = properties.limits.timestampPeriod / 1000000.0;
        timer.mask = UINT64_MAX >> (64 - bits);
        const auto create = reinterpret_cast<PFN_vkCreateQueryPool>(vkGetDeviceProcAddr(m_device, "vkCreateQueryPool"));
        timer.destroy = reinterpret_cast<PFN_vkDestroyQueryPool>(vkGetDeviceProcAddr(m_device, "vkDestroyQueryPool"));
        timer.reset = reinterpret_cast<PFN_vkCmdResetQueryPool>(vkGetDeviceProcAddr(m_device, "vkCmdResetQueryPool"));
        timer.write = reinterpret_cast<PFN_vkCmdWriteTimestamp>(vkGetDeviceProcAddr(m_device, "vkCmdWriteTimestamp"));
        timer.read = reinterpret_cast<PFN_vkGetQueryPoolResults>(vkGetDeviceProcAddr(m_device, "vkGetQueryPoolResults"));
        if (!create || !timer.destroy || !timer.reset || !timer.write || !timer.read) return;
        VkQueryPoolCreateInfo info{};
        info.sType = VK_STRUCTURE_TYPE_QUERY_POOL_CREATE_INFO;
        info.queryType = VK_QUERY_TYPE_TIMESTAMP;
        info.queryCount = kGpuPassCount + 1;
        if (create(m_device, &info, nullptr, &timer.pool) != VK_SUCCESS) timer.pool = VK_NULL_HANDLE;
    }

    uint32_t FindMemoryType(uint32_t typeFilter, VkMemoryPropertyFlags properties) const
    {
        VkPhysicalDeviceMemoryProperties memoryProperties{};
        vkGetPhysicalDeviceMemoryProperties(m_physicalDevice, &memoryProperties);
        for (uint32_t index = 0; index < memoryProperties.memoryTypeCount; ++index) {
            if ((typeFilter & (1u << index)) != 0
                && (memoryProperties.memoryTypes[index].propertyFlags & properties) == properties) {
                return index;
            }
        }
        return kInvalidQueueFamilyIndex;
    }

    bool CreateStagingBuffer(VkDeviceSize size, VkBuffer* outBuffer, VkDeviceMemory* outMemory)
    {
        if (!outBuffer || !outMemory || size == 0) {
            return false;
        }

        *outBuffer = VK_NULL_HANDLE;
        *outMemory = VK_NULL_HANDLE;

        VkBufferCreateInfo bufferInfo{};
        bufferInfo.sType = VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO;
        bufferInfo.size = size;
        bufferInfo.usage = VK_BUFFER_USAGE_TRANSFER_SRC_BIT;
        bufferInfo.sharingMode = VK_SHARING_MODE_EXCLUSIVE;

        VkResult result = vkCreateBuffer(m_device, &bufferInfo, nullptr, outBuffer);
        if (result != VK_SUCCESS) {
            m_bootstrap.initHr = static_cast<int>(result);
            return false;
        }

        VkMemoryRequirements memoryRequirements{};
        vkGetBufferMemoryRequirements(m_device, *outBuffer, &memoryRequirements);

        VkMemoryAllocateInfo allocInfo{};
        allocInfo.sType = VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO;
        allocInfo.allocationSize = memoryRequirements.size;
        allocInfo.memoryTypeIndex = FindMemoryType(
            memoryRequirements.memoryTypeBits,
            VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT | VK_MEMORY_PROPERTY_HOST_COHERENT_BIT);
        if (allocInfo.memoryTypeIndex == kInvalidQueueFamilyIndex) {
            vkDestroyBuffer(m_device, *outBuffer, nullptr);
            *outBuffer = VK_NULL_HANDLE;
            m_bootstrap.initHr = static_cast<int>(VK_ERROR_MEMORY_MAP_FAILED);
            return false;
        }

        result = vkAllocateMemory(m_device, &allocInfo, nullptr, outMemory);
        if (result != VK_SUCCESS) {
            vkDestroyBuffer(m_device, *outBuffer, nullptr);
            *outBuffer = VK_NULL_HANDLE;
            m_bootstrap.initHr = static_cast<int>(result);
            return false;
        }

        result = vkBindBufferMemory(m_device, *outBuffer, *outMemory, 0);
        if (result != VK_SUCCESS) {
            vkDestroyBuffer(m_device, *outBuffer, nullptr);
            vkFreeMemory(m_device, *outMemory, nullptr);
            *outBuffer = VK_NULL_HANDLE;
            *outMemory = VK_NULL_HANDLE;
            m_bootstrap.initHr = static_cast<int>(result);
            return false;
        }

        return true;
    }

    void ReleasePendingTransferResources(FrameResources& frame)
    {
        for (VkBuffer buffer : frame.releaseBuffers) {
            vkDestroyBuffer(m_device, buffer, nullptr);
        }
        frame.releaseBuffers.clear();

        for (VkDeviceMemory memory : frame.releaseMemory) {
            vkFreeMemory(m_device, memory, nullptr);
        }
        frame.releaseMemory.clear();

        for (VulkanTextureHandle* textureHandle : frame.releaseTextures) {
            if (textureHandle) {
                textureHandle->Release();
            }
        }
        frame.releaseTextures.clear();
    }

    void ResizeSwapChain()
    {
        if (m_device == VK_NULL_HANDLE || m_renderWidth <= 0 || m_renderHeight <= 0) {
            return;
        }

        // Swapchain teardown also releases deferred images and staging buffers.
        if (!FlushPendingImmediateUploadBatch()) return;
#if RO_PLATFORM_LINUX
        if (m_usePresenter) m_presenter.Drain();
#endif
        vkDeviceWaitIdle(m_device);
        m_transferPending = false;
        m_frameBegun = false;
        m_renderPassActive = false;
        m_overlayPassPrepared = false;
        CreateSwapChainResources(m_swapChain);
    }

    VkCommandBuffer GetCurrentCommandBuffer() const
    {
        return m_frameIndex < m_commandBuffers.size() ? m_commandBuffers[m_frameIndex] : VK_NULL_HANDLE;
    }

    HWND m_hwnd;
    int m_renderWidth;
    int m_renderHeight;
    RenderBackendBootstrapResult m_bootstrap;
    VkInstance m_instance;
    VkSurfaceKHR m_surface;
    VkPhysicalDevice m_physicalDevice;
    VkDevice m_device;
    VkQueue m_graphicsQueue;
    VkQueue m_presentQueue;
#if RO_PLATFORM_LINUX
    WaylandPresenter m_presenter;
    bool m_usePresenter = false;
#endif
    VkSwapchainKHR m_swapChain;
    VkFormat m_swapChainFormat;
    bool m_fixtureCaptureSupported=false;
    bool m_x11SoftwarePresent = false;
    VkBuffer m_x11BlitBuffer = VK_NULL_HANDLE;
    VkDeviceMemory m_x11BlitMemory = VK_NULL_HANDLE;
    VkDeviceSize m_x11BlitBytes = 0;
    VkExtent2D m_swapChainExtent;
    VkExtent2D m_sceneExtent{};
    int m_failedSceneRecreateKey = -1;
    VkRenderPass m_renderPass;
    VkRenderPass m_intermediatePass = VK_NULL_HANDLE;
    VkRenderPass m_overlayRenderPass;
    VkFormat m_depthFormat;
    VkImage m_sceneImage;
    VkDeviceMemory m_sceneMemory;
    VkImageView m_sceneImageView;
    VkFramebuffer m_sceneFramebuffer;
    VkImage m_ssaoImage;
    VkDeviceMemory m_ssaoMemory;
    VkImageView m_ssaoImageView;
    VkFramebuffer m_ssaoFramebuffer;
    bool m_ssaoReady;
    VkImage m_smaaEdgeImage;
    VkDeviceMemory m_smaaEdgeMemory;
    VkImageView m_smaaEdgeImageView;
    VkFramebuffer m_smaaEdgeFramebuffer;
    VkImage m_smaaBlendWeightImage;
    VkDeviceMemory m_smaaBlendWeightMemory;
    VkImageView m_smaaBlendWeightImageView;
    VkFramebuffer m_smaaBlendWeightFramebuffer;
    VkImage m_depthImage;
    VkDeviceMemory m_depthMemory;
    VkImageView m_depthImageView;
    VkImage m_overlayDepthImage = VK_NULL_HANDLE;
    VkDeviceMemory m_overlayDepthMemory = VK_NULL_HANDLE;
    VkImageView m_overlayDepthImageView = VK_NULL_HANDLE;
    VkDescriptorSetLayout m_descriptorSetLayout;
    VkDescriptorSetLayout m_postDescriptorSetLayout;
    VkSampler m_sampler;
    VkSampler m_postSampler;
    VkPipelineLayout m_pipelineLayout;
    VkPipelineLayout m_postPipelineLayout;
    VkPipeline m_postPipeline;
    static constexpr unsigned kColorOnly = 4;
    VkPipeline m_screenPipelines[kColorOnly + 1]{};
    VkPipeline m_postSmaaEdgePipeline;
    VkPipeline m_postSmaaBlendWeightPipeline;
    VkPipeline m_postSmaaNeighborhoodPipeline;
    VkShaderModule m_vertexShaderTlModule;
    VkShaderModule m_vertexShaderLmModule;
    VkShaderModule m_fragmentShaderModule;
    VkShaderModule m_postVertexShaderModule;
    VkShaderModule m_postFxaaFragmentShaderModule;
    VkShaderModule m_postSmaaEdgeFragmentShaderModule;
    VkShaderModule m_postSmaaBlendWeightFragmentShaderModule;
    VkShaderModule m_postSmaaNeighborhoodFragmentShaderModule;
    VkShaderModule m_postSsaoFragmentShaderModule;
    VkCommandPool m_commandPool;
    VkCommandPool m_immediateCommandPool;
    VkCommandBuffer m_pendingImmediateUploadCommandBuffer;
    VkCommandBuffer m_submittedUploads = VK_NULL_HANDLE;
    bool m_newMapUploads = false;
    unsigned m_mapUploadCount = 0;
    VkFence m_immediateFence;
    uint32_t m_graphicsQueueFamilyIndex;
    uint32_t m_presentQueueFamilyIndex;
    uint32_t m_currentImageIndex;
    bool m_transferPending = false;
    bool m_frameBegun;
    bool m_renderPassActive;
    bool m_pendingDepthClear;
    bool m_verticalSyncEnabled;
    bool m_overlayPassPrepared;
    ro::ssao::ActorTiles m_actorTiles;
    bool m_storeSceneDepth = false;
    bool m_actorMaskActive = false;
    bool m_ssaoMaskActive = false;
    bool m_backBufferUploaded = false;
    VkClearColorValue m_pendingClearColor;
    std::vector<unsigned short> m_fanIndices;
    ModernFixedFunctionState m_pipelineState;
    CTexture* m_boundTextures[kModernTextureSlotCount];
    VulkanTextureHandle* m_defaultTexture;
    bool m_instanceSupportsSubgroups = false;
    bool m_portabilitySubset = false;
    bool m_relaxedLayout = false;
    bool m_samplerAnisotropySupported;
    float m_maxSamplerAnisotropy;
#if !RO_PLATFORM_WINDOWS && RO_ENABLE_QT6_UI
    QVulkanInstance* m_qtVulkanInstance;
#endif
    // Retain creation order for device teardown and stable iterators for removal.
    std::list<CTexture*> m_liveTextures;
    std::unordered_map<CTexture*, std::list<CTexture*>::iterator> m_texturePositions;
    std::vector<VkImage> m_swapChainImages;
    std::vector<VkSemaphore> m_renderFinishedSemaphores;
    std::vector<VkImageLayout> m_swapChainImageLayouts;
    std::vector<VkImageView> m_swapChainImageViews;
    std::vector<VkFramebuffer> m_framebuffers;
    std::vector<VkCommandBuffer> m_commandBuffers;
    std::vector<TextureDescriptorCacheEntry> m_descriptorSetCache;
    std::array<size_t, 256> m_descriptorBuckets{};
    VkPipeline m_lastDrawPipeline = VK_NULL_HANDLE;
    VkDescriptorSet m_lastDrawSet = VK_NULL_HANDLE;
    size_t m_recentDescriptor = 0;
    VkBuffer m_boundVertexPage = VK_NULL_HANDLE, m_boundIndexPage = VK_NULL_HANDLE;
    VkDeviceSize m_vertexBase = 0;
    VkBuffer m_quadIndexPage = VK_NULL_HANDLE;
    VkDeviceSize m_quadIndexOffset = 0;
    ModernDrawConstants m_lastDrawConstants{};
    bool m_drawConstantsValid = false;
    float m_zoomDetail = 0.0f;
    std::array<VkSampler, 16 * (ro::zoom::steps + 1)> m_samplerCache{};
    size_t m_recentPipeline = 0;
    std::vector<PipelineEntry> m_pipelines;
    // Dedicated to immediate map batches. Frame uploads have a different fence.
    std::vector<UploadPage> m_recordingMapPages, m_submittedMapPages;
    VkDeviceSize m_mapBatchBytes = 0;

#else
    VulkanRenderDevice()
        : m_hwnd(nullptr), m_renderWidth(0), m_renderHeight(0)
    {
        m_bootstrap.backend = RenderBackendType::Vulkan;
        m_bootstrap.initHr = static_cast<int>(E_NOTIMPL);
    }

    RenderBackendType GetBackendType() const override
    {
        return RenderBackendType::Vulkan;
    }

    bool Initialize(HWND hwnd, RenderBackendBootstrapResult* outResult) override
    {
        Shutdown();
        m_hwnd = hwnd;
        RefreshRenderSize();

        m_bootstrap.backend = RenderBackendType::Vulkan;
        m_bootstrap.initHr = static_cast<int>(E_NOTIMPL);
        DbgLog("[Render] Vulkan SDK unavailable at build time; Vulkan backend is disabled.\n");

        if (outResult) {
            *outResult = m_bootstrap;
        }
        return false;
    }

    void Shutdown() override
    {
        m_hwnd = nullptr;
        m_renderWidth = 0;
        m_renderHeight = 0;
        m_bootstrap.backend = RenderBackendType::Vulkan;
        m_bootstrap.initHr = static_cast<int>(E_NOTIMPL);
    }

    void RefreshRenderSize() override
    {
        if (!m_hwnd) {
            m_renderWidth = 0;
            m_renderHeight = 0;
            return;
        }

        RECT clientRect{};
        GetClientRect(m_hwnd, &clientRect);
        m_renderWidth = (std::max)(1, static_cast<int>(clientRect.right - clientRect.left));
        m_renderHeight = (std::max)(1, static_cast<int>(clientRect.bottom - clientRect.top));
    }

    int GetRenderWidth() const override { return m_renderWidth; }
    int GetRenderHeight() const override { return m_renderHeight; }
    HWND GetWindowHandle() const override { return m_hwnd; }
    IDirect3DDevice7* GetLegacyDevice() const override { return nullptr; }
    int ClearColor(unsigned int color) override { (void)color; return -1; }
    int ClearDepth() override { return -1; }
    int Present(bool vertSync) override { (void)vertSync; return -1; }
    bool UpdateBackBufferFromMemory(const void* bgraPixels, int width, int height, int pitch) override { (void)bgraPixels; (void)width; (void)height; (void)pitch; return false; }
    bool BeginScene() override { return false; }
    bool PrepareOverlayPass() override { return false; }
    void EndScene() override {}
    void SetTransform(D3DTRANSFORMSTATETYPE state, const D3DMATRIX* matrix) override { (void)state; (void)matrix; }
    void SetRenderState(D3DRENDERSTATETYPE state, DWORD value) override { (void)state; (void)value; }
    void SetTextureStageState(DWORD stage, D3DTEXTURESTAGESTATETYPE type, DWORD value) override { (void)stage; (void)type; (void)value; }
    void BindTexture(DWORD stage, CTexture* texture) override { (void)stage; (void)texture; }
    void DrawPrimitive(D3DPRIMITIVETYPE primitiveType, DWORD vertexFormat, const void* vertices, DWORD vertexCount, DWORD flags) override { (void)primitiveType; (void)vertexFormat; (void)vertices; (void)vertexCount; (void)flags; }
    void DrawIndexedPrimitive(D3DPRIMITIVETYPE primitiveType, DWORD vertexFormat, const void* vertices, DWORD vertexCount, const unsigned short* indices, DWORD indexCount, DWORD flags) override { (void)primitiveType; (void)vertexFormat; (void)vertices; (void)vertexCount; (void)indices; (void)indexCount; (void)flags; }
    void AdjustTextureSize(unsigned int* width, unsigned int* height) override { (void)width; (void)height; }
    void ReleaseTextureResource(CTexture* texture) override { (void)texture; }
    bool CreateTextureResource(CTexture* texture, unsigned int requestedWidth, unsigned int requestedHeight, int pixelFormat, unsigned int* outSurfaceWidth, unsigned int* outSurfaceHeight) override { (void)texture; (void)requestedWidth; (void)requestedHeight; (void)pixelFormat; if (outSurfaceWidth) { *outSurfaceWidth = 0; } if (outSurfaceHeight) { *outSurfaceHeight = 0; } return false; }
    bool UpdateTextureResource(CTexture* texture, int x, int y, int w, int h, const unsigned int* data, bool skipColorKey, int pitch) override { (void)texture; (void)x; (void)y; (void)w; (void)h; (void)data; (void)skipColorKey; (void)pitch; return false; }
    bool GetQtUiRenderTargetInfo(QtUiRenderTargetInfo* outInfo) const override { if (outInfo) { *outInfo = MakeUnavailableQtUiRenderTargetInfo(RenderBackendType::Vulkan, m_renderWidth, m_renderHeight); } return false; }
    bool GetQtUiTextureTargetInfo(const CTexture* texture, QtUiRenderTargetInfo* outInfo) const override { (void)texture; if (outInfo) { *outInfo = MakeUnavailableQtUiRenderTargetInfo(RenderBackendType::Vulkan, m_renderWidth, m_renderHeight); } return false; }

private:
    HWND m_hwnd;
    int m_renderWidth;
    int m_renderHeight;
    RenderBackendBootstrapResult m_bootstrap;
#endif
};

class RoutedRenderDevice final : public IRenderDevice {
public:
    RoutedRenderDevice()
        : m_active(&m_legacy)
    {
    }

    RenderBackendType GetBackendType() const override
    {
        return m_active->GetBackendType();
    }

    bool Initialize(HWND hwnd, RenderBackendBootstrapResult* outResult) override
    {
        Shutdown();

        const RenderBackendType requestedBackend = GetRequestedRenderBackend();
        RenderBackendBootstrapResult result{};
        result.backend = requestedBackend;
        result.initHr = -1;

        switch (requestedBackend) {
        case RenderBackendType::Direct3D11:
            if (m_d3d11.Initialize(hwnd, &result)) {
                m_active = &m_d3d11;
            } else {
                DbgError("[Render] Failed to initialize backend '%s' (hr=0x%08X). Falling back to Direct3D7.\n",
                    GetRenderBackendName(requestedBackend),
                    static_cast<unsigned int>(result.initHr));
                m_active = &m_legacy;
                if (!m_legacy.Initialize(hwnd, &result)) {
                    if (outResult) {
                        *outResult = result;
                    }
                    return false;
                }
            }
            break;

        case RenderBackendType::Direct3D12:
            if (m_d3d12.Initialize(hwnd, &result)) {
                m_active = &m_d3d12;
            } else {
                DbgError("[Render] Failed to initialize backend '%s' (hr=0x%08X). Falling back to Direct3D11.\n",
                    GetRenderBackendName(requestedBackend),
                    static_cast<unsigned int>(result.initHr));
                m_active = &m_d3d11;
                if (!m_d3d11.Initialize(hwnd, &result)) {
                    DbgError("[Render] Failed to initialize backend '%s' (hr=0x%08X). Falling back to Direct3D7.\n",
                        GetRenderBackendName(RenderBackendType::Direct3D11),
                        static_cast<unsigned int>(result.initHr));
                    m_active = &m_legacy;
                    if (!m_legacy.Initialize(hwnd, &result)) {
                        if (outResult) {
                            *outResult = result;
                        }
                        return false;
                    }
                }
            }
            break;

        case RenderBackendType::Vulkan:
            if (m_vulkan.Initialize(hwnd, &result)) {
                m_active = &m_vulkan;
            } else {
                DbgError("[Render] Failed to initialize backend '%s' (hr=0x%08X). Falling back to Direct3D11.\n",
                    GetRenderBackendName(requestedBackend),
                    static_cast<unsigned int>(result.initHr));
                m_active = &m_d3d11;
                if (!m_d3d11.Initialize(hwnd, &result)) {
                    DbgError("[Render] Failed to initialize backend '%s' (hr=0x%08X). Falling back to Direct3D7.\n",
                        GetRenderBackendName(RenderBackendType::Direct3D11),
                        static_cast<unsigned int>(result.initHr));
                    m_active = &m_legacy;
                    if (!m_legacy.Initialize(hwnd, &result)) {
                        if (outResult) {
                            *outResult = result;
                        }
                        return false;
                    }
                }
            }
            break;

        case RenderBackendType::LegacyDirect3D7:
        default:
            m_active = &m_legacy;
            if (!m_legacy.Initialize(hwnd, &result)) {
                if (outResult) {
                    *outResult = result;
                }
                return false;
            }
            break;
        }

        if (outResult) {
            *outResult = result;
        }
        return true;
    }

    void Shutdown() override
    {
        m_vulkan.Shutdown();
        m_d3d12.Shutdown();
        m_d3d11.Shutdown();
        m_legacy.Shutdown();
        m_active = &m_legacy;
    }

    void FinishQtShutdown() { m_vulkan.FinishQtShutdown(); }
    bool BeginPendingTransfers() { return m_active != &m_vulkan || m_vulkan.PrepareExternalWrite(); }
    bool PriorFrameBusy() const { return m_active == &m_vulkan && m_vulkan.PriorFrameBusy(); }
    void RefreshRenderSize() override { m_active->RefreshRenderSize(); }
    int GetRenderWidth() const override { return m_active->GetRenderWidth(); }
    int GetRenderHeight() const override { return m_active->GetRenderHeight(); }
    HWND GetWindowHandle() const override { return m_active->GetWindowHandle(); }
    IDirect3DDevice7* GetLegacyDevice() const override { return m_active->GetLegacyDevice(); }
    int ClearColor(unsigned int color) override { return m_active->ClearColor(color); }
    int ClearDepth() override { return m_active->ClearDepth(); }
    int Present(bool vertSync) override { return m_active->Present(vertSync); }
    bool UpdateBackBufferFromMemory(const void* bgraPixels, int width, int height, int pitch) override { return m_active->UpdateBackBufferFromMemory(bgraPixels, width, height, pitch); }
    bool BeginScene() override { return m_active->BeginScene(); }
    bool PrepareOverlayPass() override { return m_active->PrepareOverlayPass(); }
    void EndScene() override { m_active->EndScene(); }
    void SetTransform(D3DTRANSFORMSTATETYPE state, const D3DMATRIX* matrix) override { m_active->SetTransform(state, matrix); }
    void SetRenderState(D3DRENDERSTATETYPE state, DWORD value) override { m_active->SetRenderState(state, value); }
    void SetTextureStageState(DWORD stage, D3DTEXTURESTAGESTATETYPE type, DWORD value) override { m_active->SetTextureStageState(stage, type, value); }
    void BindTexture(DWORD stage, CTexture* texture) override { m_active->BindTexture(stage, texture); }
    void DrawPrimitive(D3DPRIMITIVETYPE primitiveType, DWORD vertexFormat, const void* vertices, DWORD vertexCount, DWORD flags) override { m_active->DrawPrimitive(primitiveType, vertexFormat, vertices, vertexCount, flags); }
    void DrawIndexedPrimitive(D3DPRIMITIVETYPE primitiveType, DWORD vertexFormat, const void* vertices, DWORD vertexCount, const unsigned short* indices, DWORD indexCount, DWORD flags) override { m_active->DrawIndexedPrimitive(primitiveType, vertexFormat, vertices, vertexCount, indices, indexCount, flags); }
    void AdjustTextureSize(unsigned int* width, unsigned int* height) override { m_active->AdjustTextureSize(width, height); }
    void ReleaseTextureResource(CTexture* texture) override { m_active->ReleaseTextureResource(texture); }
    bool CreateTextureResource(CTexture* texture, unsigned int requestedWidth, unsigned int requestedHeight, int pixelFormat, unsigned int* outSurfaceWidth, unsigned int* outSurfaceHeight) override { return m_active->CreateTextureResource(texture, requestedWidth, requestedHeight, pixelFormat, outSurfaceWidth, outSurfaceHeight); }
    bool UpdateMapTextureResource(CTexture* texture, int w, int h, const unsigned* data,
        bool skipColorKey, const std::vector<unsigned>& mips) override {
        return m_active->UpdateMapTextureResource(texture, w, h, data, skipColorKey, mips);
    }
    bool UpdateTextureResource(CTexture* texture, int x, int y, int w, int h, const unsigned int* data, bool skipColorKey, int pitch) override { return m_active->UpdateTextureResource(texture, x, y, w, h, data, skipColorKey, pitch); }
    bool GetQtUiRenderTargetInfo(QtUiRenderTargetInfo* outInfo) const override { return m_active->GetQtUiRenderTargetInfo(outInfo); }
    bool GetQtUiTextureTargetInfo(const CTexture* texture, QtUiRenderTargetInfo* outInfo) const override { return m_active->GetQtUiTextureTargetInfo(texture, outInfo); }

private:
    LegacyRenderDevice m_legacy;
    D3D11RenderDevice m_d3d11;
    D3D12RenderDevice m_d3d12;
    VulkanRenderDevice m_vulkan;
    IRenderDevice* m_active;
};

} // namespace

void FinishQtVulkanShutdown()
{
    static_cast<RoutedRenderDevice&>(GetRenderDevice()).FinishQtShutdown();
}

bool ro::scene::BeginPendingTransfers()
{
    return static_cast<RoutedRenderDevice&>(GetRenderDevice()).BeginPendingTransfers();
}

bool ro::scene::PriorFrameBusy()
{
    return static_cast<RoutedRenderDevice&>(GetRenderDevice()).PriorFrameBusy();
}

IRenderDevice& GetRenderDevice()
{
    // This singleton is shut down explicitly from WinMain. Keep the storage alive
    // until process termination to avoid static-destruction ordering hazards.
    static RoutedRenderDevice* s_renderDevice = new RoutedRenderDevice();
    return *s_renderDevice;
}

#if RO_HAS_VULKAN
namespace {

VkPrimitiveTopology ConvertPrimitiveTopologyVk(D3DPRIMITIVETYPE primitiveType)
{
    switch (primitiveType) {
    case D3DPT_POINTLIST:
        return VK_PRIMITIVE_TOPOLOGY_POINT_LIST;
    case D3DPT_LINELIST:
        return VK_PRIMITIVE_TOPOLOGY_LINE_LIST;
    case D3DPT_LINESTRIP:
        return VK_PRIMITIVE_TOPOLOGY_LINE_STRIP;
    case D3DPT_TRIANGLELIST:
        return VK_PRIMITIVE_TOPOLOGY_TRIANGLE_LIST;
    case D3DPT_TRIANGLESTRIP:
        return VK_PRIMITIVE_TOPOLOGY_TRIANGLE_STRIP;
    default:
        return VK_PRIMITIVE_TOPOLOGY_MAX_ENUM;
    }
}

VkBlendFactor ConvertBlendFactorVk(D3DBLEND blend)
{
    switch (blend) {
    case D3DBLEND_ZERO:
        return VK_BLEND_FACTOR_ZERO;
    case D3DBLEND_ONE:
        return VK_BLEND_FACTOR_ONE;
    case D3DBLEND_SRCCOLOR:
        return VK_BLEND_FACTOR_SRC_COLOR;
    case D3DBLEND_INVSRCCOLOR:
        return VK_BLEND_FACTOR_ONE_MINUS_SRC_COLOR;
    case D3DBLEND_SRCALPHA:
        return VK_BLEND_FACTOR_SRC_ALPHA;
    case D3DBLEND_INVSRCALPHA:
        return VK_BLEND_FACTOR_ONE_MINUS_SRC_ALPHA;
    case D3DBLEND_DESTALPHA:
        // 16-bit backbuffer: destination alpha is implicitly 1. STR lights
        // such as Storm Gust add color instead of punching black holes.
        return VK_BLEND_FACTOR_ONE;
    case D3DBLEND_INVDESTALPHA:
        return VK_BLEND_FACTOR_ZERO;
    case D3DBLEND_DESTCOLOR:
        return VK_BLEND_FACTOR_DST_COLOR;
    case D3DBLEND_INVDESTCOLOR:
        return VK_BLEND_FACTOR_ONE_MINUS_DST_COLOR;
    default:
        return VK_BLEND_FACTOR_ONE;
    }
}

VkCullModeFlags ConvertCullModeVk(D3DCULL cullMode)
{
    switch (cullMode) {
    case D3DCULL_CW:
        return VK_CULL_MODE_FRONT_BIT;
    case D3DCULL_CCW:
        return VK_CULL_MODE_BACK_BIT;
    default:
        return VK_CULL_MODE_NONE;
    }
}

} // namespace
#endif
