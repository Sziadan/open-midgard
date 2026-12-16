#pragma once

#include "Dx7Compat.h"
#include <vector>

struct ModernTextureStageState {
    DWORD texCoordIndex;
    DWORD colorArg1;
    DWORD colorOp;
    DWORD colorArg2;
    DWORD alphaArg1;
    DWORD alphaOp;
    DWORD alphaArg2;
    DWORD minFilter;
    DWORD magFilter;
    DWORD mipFilter;
    DWORD address = D3DTADDRESS_WRAP;
};

struct ModernFixedFunctionState {
    unsigned int alphaRef;
    DWORD alphaTestEnable;
    DWORD alphaBlendEnable;
    DWORD depthEnable;
    DWORD depthWriteEnable;
    DWORD fogEnable;
    DWORD fogColor;
    float fogStart;
    float fogEnd;
    D3DCULL cullMode;
    DWORD colorKeyEnable;
    D3DBLEND srcBlend;
    D3DBLEND destBlend;
    ModernTextureStageState textureStages[2];
};

struct ModernDrawConstants {
    float screenWidth;
    float screenHeight;
    float alphaRef;
    float fogStart;
    float fogEnd;
    float fogColorR;
    float fogColorG;
    float fogColorB;
    unsigned int flags;
    float padding[3];
};

enum ModernDrawFlags : unsigned int {
    ModernDrawFlag_Texture0Enabled = 1u << 0,
    ModernDrawFlag_Texture1Enabled = 1u << 1,
    ModernDrawFlag_AlphaTestEnabled = 1u << 2,
    ModernDrawFlag_ColorKeyEnabled = 1u << 3,
    ModernDrawFlag_Stage0AlphaUseTexture = 1u << 4,
    ModernDrawFlag_Stage0AlphaModulate = 1u << 5,
    ModernDrawFlag_Stage1LightmapAlpha = 1u << 6,
    ModernDrawFlag_FogEnabled = 1u << 7,
    ModernDrawFlag_Stage1LightmapAddColor = 1u << 8,
};

constexpr DWORD kModernLightmapFvf = D3DFVF_XYZRHW | D3DFVF_DIFFUSE | D3DFVF_SPECULAR | D3DFVF_TEX2;

void ResetModernFixedFunctionState(ModernFixedFunctionState* state);
void ApplyModernRenderState(ModernFixedFunctionState* state, D3DRENDERSTATETYPE renderState, DWORD value);
void ApplyModernTextureStageState(ModernFixedFunctionState* state, DWORD stage, D3DTEXTURESTAGESTATETYPE type, DWORD value);
void ResetModernTextureStageStates(ModernTextureStageState states[2]);
unsigned int BuildModernDrawFlags(DWORD vertexFormat,
    const ModernFixedFunctionState& state,
    bool hasTexture0,
    bool hasTexture1);
// The returned range lives until the caller next reuses scratch.
const unsigned short* BuildTriangleFanIndices(const unsigned short* indices, DWORD vertexCount, DWORD indexCount,
    std::vector<unsigned short>& scratch, DWORD& drawCount);
