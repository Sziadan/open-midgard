#include "render3d/ModernRenderState.h"
#include <array>
#include <cassert>
#include <iostream>
#include <vector>
using VkFilter=int;
using VkSamplerMipmapMode=int;
using VkSamplerAddressMode=int;
using VkSampler=unsigned long long;
constexpr int VK_FILTER_NEAREST=0,VK_FILTER_LINEAR=1,VK_SAMPLER_MIPMAP_MODE_LINEAR=1,
    VK_SAMPLER_MIPMAP_MODE_NEAREST=0,VK_SAMPLER_ADDRESS_MODE_REPEAT=0,
    VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE=2,VK_STRUCTURE_TYPE_SAMPLER_CREATE_INFO=31,
    VK_FALSE=0,VK_TRUE=1,VK_SUCCESS=0;
constexpr float VK_LOD_CLAMP_NONE=1000.0f;
constexpr VkSampler VK_NULL_HANDLE=0;
struct VkSamplerCreateInfo {
    int sType=0,magFilter=0,minFilter=0,mipmapMode=0,addressModeU=0,addressModeV=0,addressModeW=0;
    float mipLodBias=0,minLod=0,maxLod=0,maxAnisotropy=0;
    int anisotropyEnable=0;
};
std::vector<VkSamplerCreateInfo> created;
int vkCreateSampler(int,const VkSamplerCreateInfo* info,void*,VkSampler* out) {
    created.push_back(*info); *out=created.size(); return VK_SUCCESS;
}
enum class SpriteFilterMode { Sharp,Smooth };
struct Graphics { int mapSharpness=1, anisotropicLevel=4; SpriteFilterMode spriteFilter=SpriteFilterMode::Smooth; } graphics;
const Graphics& GetCachedGraphicsSettings() { return graphics; }
struct Device {
    bool m_samplerAnisotropySupported=true;
    float m_maxSamplerAnisotropy=8.0f;
    ModernFixedFunctionState m_pipelineState{};
    int m_device=1;
    void SetTextureStageState(DWORD stage,D3DTEXTURESTAGESTATETYPE type,DWORD value) {
        ApplyModernTextureStageState(&m_pipelineState,stage,type,value);
    }
    void BindTexture(int,void*) {}
#include "GroundSamplerBody.inc"
};
constexpr int kSpriteTextureMode=4,kClampedGroundTextureMode=5;
struct CRenderer {
    Device* m_renderDevice;
    void SetMultiTextureMode(int);
};
#include "GroundTextureModeBody.inc"
static void CheckTriangleFans() {
    std::vector<unsigned short> scratch;
    const unsigned short order[] = {7, 3, 5, 6, 1, 0, 4, 2};
    for (DWORD count : {0u, 1u, 2u, 3u, 4u, 8u, 5u, 4u}) {
        for (const bool indexed : {false, true}) {
            DWORD size = 123;
            const auto* indices = BuildTriangleFanIndices(indexed ? order : nullptr,
                indexed && count ? 8 : count, indexed ? count : 0, scratch, size);
            assert(size == (count < 3 ? 0 : (count - 2) * 3));
            assert((indices == nullptr) == (size == 0));
            for (DWORD i = 0; i < size; ++i) {
                const DWORD vertex = i % 3 ? i / 3 + i % 3 : 0;
                assert(indices[i] == (indexed ? order[vertex] : vertex));
            }
        }
    }
}

int main() {
    CheckTriangleFans();
    Device device; ResetModernFixedFunctionState(&device.m_pipelineState);
    CRenderer renderer{&device};
    const auto wrapped=device.GetSamplerState(false);
    assert(created.back().addressModeU==VK_SAMPLER_ADDRESS_MODE_REPEAT);
    ApplyModernTextureStageState(&device.m_pipelineState,0,D3DTSS_ADDRESS,D3DTADDRESS_CLAMP);
    const auto clamped=device.GetSamplerState(false);
    assert(clamped!=wrapped && created.size()==2);
    assert(created.back().addressModeU==VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE);
    assert(created.back().addressModeV==VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE);
    assert(device.GetSamplerState(false)==clamped && created.size()==2);
    ApplyModernTextureStageState(&device.m_pipelineState,0,D3DTSS_ADDRESS,D3DTADDRESS_WRAP);
    assert(device.GetSamplerState(false)==wrapped && created.size()==2);
    ResetModernFixedFunctionState(&device.m_pipelineState);
    assert(device.m_pipelineState.textureStages[0].address==D3DTADDRESS_WRAP);
    renderer.SetMultiTextureMode(kClampedGroundTextureMode);
    assert(device.GetSamplerState(false)==clamped);
    assert(device.m_pipelineState.textureStages[0].alphaOp==D3DTOP_MODULATE);
    for (int mode : {0,1,2,3,kSpriteTextureMode}) {
        renderer.SetMultiTextureMode(kClampedGroundTextureMode);
        renderer.SetMultiTextureMode(mode);
        const auto selected=device.GetSamplerState(false);
        assert(created[static_cast<size_t>(selected-1)].addressModeU==VK_SAMPLER_ADDRESS_MODE_REPEAT);
        assert(created[static_cast<size_t>(selected-1)].addressModeV==VK_SAMPLER_ADDRESS_MODE_REPEAT);
    }
    const auto mip=device.GetSamplerState(true);
    assert(mip!=device.GetSamplerState(false) && mip==device.GetSamplerState(true));
    assert(created[mip-1].maxLod==VK_LOD_CLAMP_NONE);
    std::cout << "Production sampler checks passed: ground preset, separate repeat/clamp cache entries and wrap restoration for other presets\n";
}
