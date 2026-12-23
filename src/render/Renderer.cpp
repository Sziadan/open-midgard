#include "res/MapScale.h"
#include "render3d/TextureCopy.h"
#include "render3d/MapMipmaps.h"
#include "core/WorkerPool.h"
#include <chrono>
#include <deque>
#include "world/MapAssets.h"
#include "Renderer.h"
#include "SceneBatch.h"
#include <type_traits>
#include "FogRange.h"
#include "render3d/GraphicsSettings.h"
#include "render3d/RenderDevice.h"
#include "render3d/Device.h"
#include "render3d/D3dutil.h"
#include "res/Bitmap.h"
#include "res/Texture.h"
#include "core/Globals.h"
#include "core/File.h"
#include "res/Res.h"
#include "DebugLog.h"
#include <cstdio>
#include <cmath>
#include <algorithm>
#include <cctype>
#include <string>

namespace {

constexpr DWORD kLmFvf = D3DFVF_XYZRHW | D3DFVF_DIFFUSE | D3DFVF_SPECULAR | D3DFVF_TEX2;
constexpr bool kLogTexture = false;
constexpr unsigned int kEffectBlackKeyThreshold = 9u;
constexpr unsigned int kMagentaMaskMinChannel = 0xF8u;
constexpr unsigned int kMagentaMaskMaxGreen = 0x18u;

enum class TextureLoadMode {
    ColorKey,
    BlackKey,
    MagentaMask,
};

DWORD FloatToRenderStateBits(float value)
{
    union {
        float asFloat;
        DWORD asDword;
    } bits = { value };
    return bits.asDword;
}

float ComputeFogVisibility(const FogPara& fog, float oow)
{
    if (!(oow > 0.0f)) {
        return 0.0f;
    }

    const float fogStart = ro::fog::PlaneDistance(fog.start, fog.zoomOffset);
    const float fogEnd = ro::fog::PlaneDistance(fog.end, fog.zoomOffset);
    const float range = fogEnd - fogStart;
    if (std::fabs(range) <= 1.0e-6f) {
        return 1.0f;
    }

    const float depth = 1.0f / oow;
    const float fogAmount = (depth - fogStart) / range;
    return 1.0f - (std::min)(1.0f, (std::max)(0.0f, fogAmount));
}

DWORD ComputeFogSpecular(const FogPara& fog, float oow)
{
    const float visibility = ComputeFogVisibility(fog, oow);
    const unsigned int alpha = static_cast<unsigned int>(visibility * 255.0f + 0.5f);
    return (std::min)(255u, alpha) << 24;
}

void ApplyFogToVertices(tlvertex3d* verts, int numVerts, bool fogEnabled, const FogPara& fog)
{
    if (!verts || numVerts <= 0) {
        return;
    }

    for (int index = 0; index < numVerts; ++index) {
        verts[index].specular = fogEnabled ? ComputeFogSpecular(fog, verts[index].oow) : 0xFF000000u;
    }
}

void ApplyFogToLightmapVertices(lmtlvertex3d* verts, int numVerts, bool fogEnabled, const FogPara& fog)
{
    if (!verts || numVerts <= 0) {
        return;
    }

    for (int index = 0; index < numVerts; ++index) {
        verts[index].vert.specular = fogEnabled ? ComputeFogSpecular(fog, verts[index].vert.oow) : 0xFF000000u;
    }
}

bool ShouldLogGroundTextureName(const char* name)
{
    if (!name || !*name) {
        return false;
    }

    std::string lowerName(name);
    std::transform(lowerName.begin(), lowerName.end(), lowerName.begin(), [](unsigned char ch) {
        return static_cast<char>(std::tolower(ch));
    });

    return lowerName.find("pron-dun") != std::string::npos
        || lowerName.find("backside.bmp") != std::string::npos;
}

void LogUploadedTerrainSurfaceSamples(CTexture* tex, const char* name)
{
#if !RO_PLATFORM_WINDOWS
    (void)tex;
    (void)name;
    return;
#else
    if (!tex || !tex->m_pddsSurface) {
        return;
    }

    DDSURFACEDESC2 desc{};
    desc.dwSize = sizeof(desc);
    if (FAILED(tex->m_pddsSurface->Lock(nullptr, &desc, DDLOCK_WAIT | DDLOCK_READONLY, nullptr))) {
        if constexpr (kLogTexture) {
            DbgError("[Texture] readback failed name='%s'\n", name ? name : "(null)");
        }
        return;
    }

    if (desc.ddpfPixelFormat.dwRGBBitCount == 32 && desc.lpSurface && desc.lPitch >= 4) {
        const int width = static_cast<int>(tex->m_updateWidth > 0 ? tex->m_updateWidth : tex->m_w);
        const int height = static_cast<int>(tex->m_updateHeight > 0 ? tex->m_updateHeight : tex->m_h);
        if (width > 0 && height > 0) {
            const unsigned char* base = static_cast<const unsigned char*>(desc.lpSurface);
            const int maxX = width - 1;
            const int maxY = height - 1;
            const int centerX = width / 2;
            const int centerY = height / 2;

            auto readPixel = [&](int x, int y) -> u32 {
                const u32* row = reinterpret_cast<const u32*>(base + static_cast<size_t>(y) * static_cast<size_t>(desc.lPitch));
                return row[x];
            };

            if constexpr (kLogTexture) {
                DbgLog("[Texture] terrain-readback name='%s' size=%dx%d samples=(tl:%08X tr:%08X bl:%08X br:%08X c:%08X)\n",
                    name ? name : "(null)",
                    width,
                    height,
                    readPixel(0, 0),
                    readPixel(maxX, 0),
                    readPixel(0, maxY),
                    readPixel(maxX, maxY),
                    readPixel(centerX, centerY));
            }
        }
    } else {
        if constexpr (kLogTexture) {
            DbgError("[Texture] terrain-readback unsupported name='%s' bits=%lu pitch=%ld\n",
                name ? name : "(null)",
                desc.ddpfPixelFormat.dwRGBBitCount,
                desc.lPitch);
        }
    }

    tex->m_pddsSurface->Unlock(nullptr);
#endif
}

std::string ToLowerAsciiTexture(std::string value)
{
    std::transform(value.begin(), value.end(), value.begin(), [](unsigned char ch) {
        if (ch >= 0x80u) {
            return static_cast<char>(ch);
        }
        return static_cast<char>(std::tolower(ch));
    });
    return value;
}

std::string CollapseUtf8Latin1ToBytes(const std::string& value)
{
    std::string out;
    out.reserve(value.size());
    bool changed = false;
    for (size_t i = 0; i < value.size(); ++i) {
        const unsigned char ch = static_cast<unsigned char>(value[i]);
        if (ch < 0x80u) {
            out.push_back(static_cast<char>(ch));
            continue;
        }
        if ((ch == 0xC2 || ch == 0xC3) && i + 1 < value.size()) {
            const unsigned char next = static_cast<unsigned char>(value[i + 1]);
            if (next >= 0x80u && next <= 0xBFu) {
                out.push_back(ch == 0xC2
                    ? static_cast<char>(next)
                    : static_cast<char>(static_cast<unsigned char>(next + 0x40u)));
                ++i;
                changed = true;
                continue;
            }
        }

        return value;
    }
    return changed ? out : value;
}

std::string NormalizeTexturePath(std::string value)
{
    std::replace(value.begin(), value.end(), '/', '\\');
    return value;
}

std::string BaseNameOfTexturePath(const std::string& path)
{
    const std::string normalized = NormalizeTexturePath(path);
    const size_t slash = normalized.find_last_of('\\');
    if (slash == std::string::npos) {
        return normalized;
    }
    return normalized.substr(slash + 1);
}

bool HasTextureDirectoryComponent(const std::string& path)
{
    return NormalizeTexturePath(path).find('\\') != std::string::npos;
}

const std::map<std::string, std::string>& GetTextureAliases()
{
    static bool s_loaded = false;
    static std::map<std::string, std::string> s_aliases;
    if (s_loaded) {
        return s_aliases;
    }

    s_loaded = true;

    int size = 0;
    unsigned char* bytes = g_fileMgr.GetData("data\\resnametable.txt", &size);
    if (!bytes || size <= 0) {
        delete[] bytes;
        return s_aliases;
    }

    std::string text(reinterpret_cast<const char*>(bytes), static_cast<size_t>(size));
    delete[] bytes;

    size_t lineStart = 0;
    while (lineStart < text.size()) {
        size_t lineEnd = text.find_first_of("\r\n", lineStart);
        if (lineEnd == std::string::npos) {
            lineEnd = text.size();
        }

        std::string line = text.substr(lineStart, lineEnd - lineStart);
        lineStart = text.find_first_not_of("\r\n", lineEnd);
        if (lineStart == std::string::npos) {
            lineStart = text.size();
        }

        if (line.empty() || (line.size() >= 2 && line[0] == '/' && line[1] == '/')) {
            continue;
        }

        const size_t firstHash = line.find('#');
        const size_t secondHash = firstHash == std::string::npos ? std::string::npos : line.find('#', firstHash + 1);
        if (firstHash == std::string::npos || secondHash == std::string::npos || firstHash == 0 || secondHash <= firstHash + 1) {
            continue;
        }

        std::string key = NormalizeTexturePath(line.substr(0, firstHash));
        std::string value = NormalizeTexturePath(line.substr(firstHash + 1, secondHash - firstHash - 1));
        if (!key.empty() && !value.empty()) {
            s_aliases[ToLowerAsciiTexture(key)] = value;
        }
    }

    return s_aliases;
}

std::string ResolveTextureAlias(const std::string& candidate)
{
    if (candidate.empty()) {
        return std::string();
    }

    const auto& aliases = GetTextureAliases();
    const std::string normalized = ToLowerAsciiTexture(NormalizeTexturePath(candidate));
    const auto it = aliases.find(normalized);
    if (it != aliases.end()) {
        return it->second;
    }

    return std::string();
}

std::string ResolveExistingTexturePath(const std::string& candidate, const std::vector<std::string>& directPrefixes)
{
    if (candidate.empty()) {
        return std::string();
    }

    const std::string normalized = NormalizeTexturePath(candidate);
    if (g_fileMgr.IsDataExist(normalized.c_str())) {
        return normalized;
    }

    for (const std::string& prefix : directPrefixes) {
        const std::string prefixed = NormalizeTexturePath(prefix + normalized);
        if (g_fileMgr.IsDataExist(prefixed.c_str())) {
            return prefixed;
        }
    }

    return std::string();
}

const std::vector<std::string>& GetTextureDataNamesByExtension(const char* ext)
{
    static std::map<std::string, std::vector<std::string>> s_byExt;
    const std::string key = ToLowerAsciiTexture(ext ? ext : "");
    auto it = s_byExt.find(key);
    if (it != s_byExt.end()) {
        return it->second;
    }

    std::vector<std::string> names;
    g_fileMgr.CollectDataNamesByExtension(key.c_str(), names);
    auto inserted = s_byExt.emplace(key, std::move(names));
    return inserted.first->second;
}

std::string ResolveTextureDataPath(const std::string& fileName, const char* ext, const std::vector<std::string>& directPrefixes)
{
    if (fileName.empty()) {
        return std::string();
    }

    const std::string normalizedName = NormalizeTexturePath(fileName);
    for (const std::string& prefix : directPrefixes) {
        const std::string candidate = NormalizeTexturePath(prefix + normalizedName);
        if (g_fileMgr.IsDataExist(candidate.c_str())) {
            return candidate;
        }

        const std::string alias = ResolveTextureAlias(candidate);
        if (!alias.empty()) {
            const std::string resolvedAlias = ResolveExistingTexturePath(alias, directPrefixes);
            if (!resolvedAlias.empty()) {
                return resolvedAlias;
            }
        }
    }

    const std::string directAlias = ResolveTextureAlias(normalizedName);
    if (!directAlias.empty()) {
        const std::string resolvedDirectAlias = ResolveExistingTexturePath(directAlias, directPrefixes);
        if (!resolvedDirectAlias.empty()) {
            return resolvedDirectAlias;
        }
    }

    const auto& knownNames = GetTextureDataNamesByExtension(ext);
    const std::string wantedLower = ToLowerAsciiTexture(normalizedName);
    if (HasTextureDirectoryComponent(normalizedName)) {
        for (const std::string& known : knownNames) {
            const std::string knownLower = ToLowerAsciiTexture(NormalizeTexturePath(known));
            if (knownLower == wantedLower) {
                return known;
            }

            if (knownLower.size() > wantedLower.size()
                && knownLower.compare(knownLower.size() - wantedLower.size(), wantedLower.size(), wantedLower) == 0
                && knownLower[knownLower.size() - wantedLower.size() - 1] == '\\') {
                return known;
            }
        }
        return std::string();
    }

    const std::string wantedBase = ToLowerAsciiTexture(BaseNameOfTexturePath(normalizedName));
    for (const std::string& known : knownNames) {
        if (ToLowerAsciiTexture(BaseNameOfTexturePath(known)) == wantedBase) {
            return known;
        }
    }

    return std::string();
}

std::string ResolveTexturePathImpl(const char* name)
{
    if (!name || !*name) {
        return std::string();
    }

    const std::vector<std::string> prefixes = {
        "",
        "data\\",
        "texture\\",
        "data\\texture\\"
    };

    const auto tryResolve = [&](const std::string& candidateName) -> std::string {
        const char* dot = std::strrchr(candidateName.c_str(), '.');
        if (dot) {
            const std::string resolvedWithExistingExt = ResolveTextureDataPath(candidateName, dot, prefixes);
            if (!resolvedWithExistingExt.empty()) {
                return resolvedWithExistingExt;
            }
        }

        static const char* const kTextureExts[] = { ".bmp", ".jpg", ".jpeg", ".tga", ".png" };
        for (const char* ext : kTextureExts) {
            const std::string candidate = dot ? candidateName : candidateName + ext;
            const std::string resolved = ResolveTextureDataPath(candidate, ext, prefixes);
            if (!resolved.empty()) {
                return resolved;
            }
        }

        return std::string();
    };

    const std::string normalizedName = NormalizeTexturePath(name);
    if (const std::string resolved = tryResolve(normalizedName); !resolved.empty()) {
        return resolved;
    }

    const std::string collapsedName = NormalizeTexturePath(CollapseUtf8Latin1ToBytes(normalizedName));
    if (collapsedName != normalizedName) {
        if (const std::string resolved = tryResolve(collapsedName); !resolved.empty()) {
            return resolved;
        }
    }

    return std::string();
}

bool IsMaskedMagentaPixel(unsigned int pixel)
{
    if ((pixel & 0x00FFFFFFu) == 0x00FF00FFu) {
        return true;
    }

    const unsigned int red = (pixel >> 16) & 0xFFu;
    const unsigned int green = (pixel >> 8) & 0xFFu;
    const unsigned int blue = pixel & 0xFFu;
    return red >= kMagentaMaskMinChannel
        && blue >= kMagentaMaskMinChannel
        && green <= kMagentaMaskMaxGreen;
}

vector3d SubtractVec3(const vector3d& a, const vector3d& b)
{
    return vector3d{ a.x - b.x, a.y - b.y, a.z - b.z };
}

float DotVec3(const vector3d& a, const vector3d& b)
{
    return a.x * b.x + a.y * b.y + a.z * b.z;
}

vector3d CrossVec3(const vector3d& a, const vector3d& b)
{
    return vector3d{
        a.y * b.z - a.z * b.y,
        a.z * b.x - a.x * b.z,
        a.x * b.y - a.y * b.x
    };
}

vector3d NormalizeVec3(const vector3d& value)
{
    const float lengthSq = DotVec3(value, value);
    if (lengthSq <= 1.0e-12f) {
        return vector3d{ 0.0f, 1.0f, 0.0f };
    }

    const float invLength = 1.0f / std::sqrt(lengthSq);
    return vector3d{ value.x * invLength, value.y * invLength, value.z * invLength };
}

DWORD PackRenderColor(const vector3d& color)
{
    const auto toByte = [](float value) -> DWORD {
        const float clamped = (std::max)(0.0f, (std::min)(1.0f, value));
        return static_cast<DWORD>(clamped * 255.0f + 0.5f);
    };

    const DWORD r = toByte(color.x);
    const DWORD g = toByte(color.y);
    const DWORD b = toByte(color.z);
    return 0xFF000000u | (r << 16) | (g << 8) | b;
}

void BuildLookAtMatrix(const vector3d& eye, const vector3d& at, const vector3d& up, D3DMATRIX* outMatrix)
{
    if (!outMatrix) {
        return;
    }

    const vector3d zaxis = NormalizeVec3(SubtractVec3(at, eye));
    const vector3d xaxis = NormalizeVec3(CrossVec3(up, zaxis));
    const vector3d yaxis = CrossVec3(zaxis, xaxis);

    std::memset(outMatrix, 0, sizeof(D3DMATRIX));
    outMatrix->_11 = xaxis.x;
    outMatrix->_12 = yaxis.x;
    outMatrix->_13 = zaxis.x;
    outMatrix->_21 = xaxis.y;
    outMatrix->_22 = yaxis.y;
    outMatrix->_23 = zaxis.y;
    outMatrix->_31 = xaxis.z;
    outMatrix->_32 = yaxis.z;
    outMatrix->_33 = zaxis.z;
    outMatrix->_41 = -DotVec3(xaxis, eye);
    outMatrix->_42 = -DotVec3(yaxis, eye);
    outMatrix->_43 = -DotVec3(zaxis, eye);
    outMatrix->_44 = 1.0f;
}

} // namespace

std::string ResolveTexturePath(const char* name)
{
    return ResolveTexturePathImpl(name);
}

CRenderer g_renderer;
CTexMgr g_texMgr;

CacheSurface::~CacheSurface() = default;

// --- CTexMgr Implementation ---

CTexMgr::CTexMgr() {
}

CTexMgr::~CTexMgr() {
    DestroyAllTexture();
}

static unsigned long long textureGeneration = 1;

unsigned long long MapTextureGeneration() { return textureGeneration; }

void CTexMgr::DestroyAllTexture() {
    ++textureGeneration;
    for (auto& pair : m_texTable) {
        if (pair.second) {
            delete pair.second;
        }
    }
    m_texTable.clear();
    m_missingTexTable.clear();
    skyFacesMissing = false;
}

CTexture* LoadManagedTexture(CTexMgr& texMgr, const char* name, TextureLoadMode mode,
    const std::string* preparedPath = nullptr, ro::maptex::Prepared* prepared = nullptr,
    CBitmapRes* decoded = nullptr) {
    const std::string baseName = name ? name : "";
    const char* cachePrefix = mode == TextureLoadMode::BlackKey
        ? "@bk:"
        : (mode == TextureLoadMode::MagentaMask ? "@mk:" : "@ck:");
    const char* modeName = mode == TextureLoadMode::BlackKey
        ? "blackkey"
        : (mode == TextureLoadMode::MagentaMask ? "masked" : "colorkey");
    const std::string cacheKey = std::string(cachePrefix) + baseName;
    auto it = texMgr.m_texTable.find(cacheKey.c_str());
    if (it != texMgr.m_texTable.end()) {
        it->second->m_timeStamp = GetTickCount();
        return it->second;
    }
    if (texMgr.m_missingTexTable.find(cacheKey) != texMgr.m_missingTexTable.end()) {
        return &CTexMgr::s_dummy_texture;
    }

    const std::string texturePath = preparedPath ? *preparedPath : ResolveTexturePath(name);
    if (texturePath.empty()) {
        static std::map<std::string, bool> loggedMissingTextures;
        const std::string logKey = std::string(modeName) + ":" + baseName;
        if (loggedMissingTextures.size() < 24 && loggedMissingTextures.emplace(logKey, true).second) {
            DbgError("[Texture] unresolved name='%s' mode=%s\n", name ? name : "(null)", modeName);
        }
        texMgr.m_missingTexTable.insert(cacheKey);
        return &CTexMgr::s_dummy_texture;
    }

    CBitmapRes* bitmap = preparedPath ? decoded : g_resMgr.GetAs<CBitmapRes>(texturePath.c_str());
    if (!bitmap || !bitmap->m_data || bitmap->m_width <= 0 || bitmap->m_height <= 0) {
        static int failedTextureLoadLogCount = 0;
        if (failedTextureLoadLogCount < 16) {
            ++failedTextureLoadLogCount;
            if constexpr (kLogTexture) {
                DbgError("[Texture] load failed name='%s' resolved='%s' mode=%s\n",
                    name ? name : "(null)",
                    texturePath.c_str(),
                    modeName);
            }
        }
        texMgr.m_missingTexTable.insert(cacheKey);
        return &CTexMgr::s_dummy_texture;
    }

    const unsigned int* textureData = reinterpret_cast<const unsigned int*>(bitmap->m_data);
    std::vector<unsigned int> transformedPixels;
    bool skipColorKey = false;
    if (prepared) {
        textureData = prepared->source.data();
        skipColorKey = mode == TextureLoadMode::MagentaMask;
    } else if (mode == TextureLoadMode::BlackKey) {
        const size_t pixelCount = static_cast<size_t>(bitmap->m_width) * static_cast<size_t>(bitmap->m_height);
        transformedPixels.assign(textureData, textureData + pixelCount);
        for (unsigned int& pixel : transformedPixels) {
            if ((pixel & 0x00FFFFFFu) == 0x00FF00FFu) {
                pixel = 0x00000000u;
                continue;
            }
            const unsigned int red = (pixel >> 16) & 0xFFu;
            const unsigned int green = (pixel >> 8) & 0xFFu;
            const unsigned int blue = pixel & 0xFFu;
            if (bitmap->m_isAlpha == 0) {
                const unsigned int alpha = (std::max)(red, (std::max)(green, blue));
                if (alpha <= kEffectBlackKeyThreshold) {
                    pixel = 0x00000000u;
                } else {
                    pixel = (alpha << 24) | (pixel & 0x00FFFFFFu);
                }
            } else if ((pixel & 0x00FFFFFFu) == 0x00000000u) {
                pixel = 0x00000000u;
            }
        }
        textureData = transformedPixels.data();
        skipColorKey = true;
    } else if (mode == TextureLoadMode::MagentaMask) {
        const size_t pixelCount = static_cast<size_t>(bitmap->m_width) * static_cast<size_t>(bitmap->m_height);
        transformedPixels.assign(textureData, textureData + pixelCount);
        for (unsigned int& pixel : transformedPixels) {
            if (IsMaskedMagentaPixel(pixel)) {
                pixel = 0x00000000u;
            }
        }
        textureData = transformedPixels.data();
        skipColorKey = true;
    }

    CTexture* tex = new CTexture();
    if (tex) {
        tex->m_mapSurface = preparedPath != nullptr;
        std::strncpy(tex->m_texName, cacheKey.c_str(), sizeof(tex->m_texName) - 1);
        tex->m_texName[sizeof(tex->m_texName) - 1] = '\0';
        if (!tex->Create(static_cast<unsigned int>(bitmap->m_width), static_cast<unsigned int>(bitmap->m_height), PF_A8R8G8B8)) {
            delete tex;
            tex = nullptr;
        } else {
            if (mode == TextureLoadMode::MagentaMask) {
                if (prepared && !prepared->coverage.empty()) {
                    tex->m_maskWidth = bitmap->m_width;
                    tex->m_maskHeight = bitmap->m_height;
                    tex->m_coverageMask = std::move(prepared->coverage);
                } else {
                    tex->SetCoverageMask(textureData, bitmap->m_width, bitmap->m_height, 208);
                }
            }
            if (!prepared || !ro::maptex::Upload(*tex, *prepared, bitmap->m_width, bitmap->m_height, skipColorKey))
                tex->Update(0, 0, bitmap->m_width, bitmap->m_height,
                    const_cast<unsigned int*>(reinterpret_cast<const unsigned int*>(textureData)),
                    skipColorKey, bitmap->m_width * static_cast<int>(sizeof(unsigned int)));
        }
    }
    if (!tex) {
        static int failedTextureCreateLogCount = 0;
        if (failedTextureCreateLogCount < 16) {
            ++failedTextureCreateLogCount;
            if constexpr (kLogTexture) {
                DbgError("[Texture] create failed name='%s' resolved='%s' size=%dx%d mode=%s\n",
                    name ? name : "(null)",
                    texturePath.c_str(),
                    bitmap->m_width,
                    bitmap->m_height,
                    modeName);
            }
        }
        texMgr.m_missingTexTable.insert(cacheKey);
        return &CTexMgr::s_dummy_texture;
    }

    static int loadedTextureLogCount = 0;
    if (loadedTextureLogCount < 16) {
        ++loadedTextureLogCount;
        if constexpr (kLogTexture) {
            DbgLog("[Texture] loaded name='%s' resolved='%s' size=%dx%d mode=%s surface=%p\n",
                name ? name : "(null)",
                texturePath.c_str(),
                bitmap->m_width,
                bitmap->m_height,
                modeName,
                static_cast<void*>(tex->m_pddsSurface));
        }
    }

    if (ShouldLogGroundTextureName(name)) {
        LogUploadedTerrainSurfaceSamples(tex, name);
    }

    tex->m_timeStamp = GetTickCount();
    texMgr.m_texTable[tex->m_texName] = tex;
    return tex;
}

struct MapTextureQueue::State {
    using Clock = std::chrono::steady_clock;
    static double elapsed(Clock::time_point start) {
        return std::chrono::duration<double, std::milli>(Clock::now() - start).count();
    }
    struct Pending {
        std::string name, path;
        CBitmapRes* bitmap;
        std::vector<CTexture**> targets;
        std::future<ro::maptex::Prepared> work;
    };
    std::deque<Pending> pending;
    const bool masked;
    const TextureLoadMode mode;
    unsigned workers = 0, overlapped = 0;
    unsigned submitted = 0, cached = 0, shared = 0, memory = 0, disk = 0, fallback = 0;
    double decodeMs = 0, waitMs = 0, maskMs = 0, filterMs = 0, cacheMs = 0, uploadMs = 0;

    explicit State(bool mask) : masked(mask), mode(mask ? TextureLoadMode::MagentaMask : TextureLoadMode::ColorKey) {}
    void complete() {
        auto& next = pending.front();
        auto start = Clock::now();
        ro::maptex::Prepared job;
        try { job = next.work.get(); } catch (...) { /* Retry synchronously below. */ }
        waitMs += elapsed(start);
        maskMs += job.maskMs;
        filterMs += job.filterMs;
        cacheMs += job.cacheMs;
        memory += job.hit == ro::maptex::Hit::Memory;
        disk += job.hit == ro::maptex::Hit::Disk;
        const bool prepared = job.scaled || (job.factor == 1 && !job.source.empty());
        if (!prepared) ++fallback;
        start = Clock::now();
        auto* texture = LoadManagedTexture(g_texMgr, next.name.c_str(), mode, &next.path,
            prepared ? &job : nullptr, next.bitmap);
        for (auto** dest : next.targets) *dest = texture;
        uploadMs += elapsed(start);
        pending.pop_front();
    }
};

MapTextureQueue::MapTextureQueue(bool masked) : state(std::make_unique<State>(masked)) {
    ro::maptex::StartCache();
}
MapTextureQueue::~MapTextureQueue() {
    // An aborted build may already have destroyed the destination vectors.
    for (auto& entry : state->pending) if (entry.work.valid()) entry.work.wait();
}

void MapTextureQueue::enqueue(const std::string& name, const std::string& path, CTexture*& destination)
{
    auto& q = *state;
    for (auto& entry : q.pending) {
        if (entry.name == name) {
            entry.targets.push_back(&destination);
            ++q.shared;
            return;
        }
    }
    const auto key = (q.masked ? "@mk:" : "@ck:") + name;
    if (g_texMgr.m_texTable.count(key.c_str()) || g_texMgr.m_missingTexTable.count(key)) {
        ++q.cached;
        destination = LoadManagedTexture(g_texMgr, name.c_str(), q.mode);
        return;
    }
    // Resource lookup, sidecar alpha decoding and all renderer calls stay
    // on the owning thread. Jobs receive private, tightly packed images.
    auto& filters = ro::WorkerPool::mapFilters();
    const auto window = (std::max)(6u, 2 * filters.concurrency());
    // Feed the next CPU job before waiting for the oldest upload. Limit
    // the extra in-flight allocation to ordinary map textures.
    const bool full = q.pending.size() >= window;
    const auto start = State::Clock::now();
    auto* bitmap = path.empty() ? nullptr : g_resMgr.GetAs<CBitmapRes>(path.c_str());
    q.decodeMs += State::elapsed(start);
    if (!bitmap || !bitmap->m_data || bitmap->m_width <= 0 || bitmap->m_height <= 0) {
        while (!q.pending.empty()) q.complete();
        destination = LoadManagedTexture(g_texMgr, name.c_str(), q.mode, &path, nullptr, bitmap);
        return;
    }
    const int width = bitmap->m_width, height = bitmap->m_height;
    const auto factor = ro::maptex::Factor(width, height, true);
    const bool prepareMips = GetCachedGraphicsSettings().mapMipmaps
        && GetRenderDevice().GetBackendType() == RenderBackendType::Vulkan;
    // Native-size textures still need masking, coverage and/or mip levels.
    // Avoid copying tiny or very large images into the worker queue.
    const size_t pixels = size_t(width) * height;
    if (factor <= 1 && ((!q.masked && !prepareMips) || pixels < 4096 || pixels > (1u << 20))) {
        while (!q.pending.empty()) q.complete();
        const auto upload = State::Clock::now();
        destination = LoadManagedTexture(g_texMgr, name.c_str(), q.mode, &path, nullptr, bitmap);
        q.uploadMs += State::elapsed(upload);
        return;
    }
    const bool overlap = full && size_t(width) * height <= (1u << 20) / factor / factor;
    if (full && !overlap) q.complete();
    ro::maptex::Prepared job;
    job.factor = factor;
    job.algorithm = GetCachedGraphicsSettings().mapFilter();
    job.source.assign(bitmap->m_data, bitmap->m_data + size_t(width) * height);
    q.workers = filters.concurrency();
    auto work = filters.submit([job = std::move(job), width, height, masked = q.masked, prepareMips]() mutable {
        if (masked) {
            const auto start = State::Clock::now();
            for (auto& pixel : job.source) if (IsMaskedMagentaPixel(pixel)) pixel = 0;
            ro::texture::buildCoverage(job.coverage, job.source.data(), job.source.size(), 208);
            job.maskMs = State::elapsed(start);
        }
        if (job.factor > 1) ro::maptex::Scale(job, width, height, masked);
        if (prepareMips && (job.scaled || job.factor == 1)) {
            const unsigned pitch = width * job.factor;
            job.mips = ro::mips::build(job.scaled ? job.scaled->data() : job.source.data(), pitch, height * job.factor, pitch, !masked);
        }
        return std::move(job);
    });
    q.pending.push_back({name, path, bitmap, {&destination}, std::move(work)});
    ++q.submitted;
    if (overlap) {
        ++q.overlapped;
        q.complete();
    }
}

void MapTextureQueue::finish()
{
    auto& q = *state;
    while (!q.pending.empty()) q.complete();
    if (q.submitted && DebugLogEnabled(DebugLogPerformance)) ro::maptex::ReportCache();
    if (DebugLogEnabled(DebugLogPerformance))
        DbgAlways("[MapTexturePerf] masked=%d jobs=%u resident=%u shared=%u ram=%u disk=%u fallback=%u decode=%.3fms wait=%.3fms upload=%.3fms workerMask=%.3fms workerFilter=%.3fms workerCache=%.3fms workers=%u overlapped=%u\n",
            int(q.masked), q.submitted, q.cached, q.shared, q.memory, q.disk, q.fallback,
            q.decodeMs, q.waitMs, q.uploadMs, q.maskMs, q.filterMs, q.cacheMs, q.workers, q.overlapped);
}

CTexture* CTexMgr::GetTexture(const char* name, bool b) {
    return LoadManagedTexture(*this, name, b ? TextureLoadMode::BlackKey : TextureLoadMode::ColorKey);
}

CTexture* CTexMgr::GetMaskedTexture(const char* name) {
    return LoadManagedTexture(*this, name, TextureLoadMode::MagentaMask);
}

CTexture* CTexMgr::CreateTexture(int w, int h, unsigned int* data, PixelFormat format, bool b) {
    CTexture* tex = new CTexture();
    if (!tex) {
        return nullptr;
    }
    if (!tex->Create(static_cast<unsigned int>(w), static_cast<unsigned int>(h), format)) {
        delete tex;
        return nullptr;
    }
    // This overload builds generated world sprites, never a Qt render target.
    std::memcpy(tex->m_texName, "__world_sprite__", sizeof("__world_sprite__"));
    tex->Update(0, 0, w, h, reinterpret_cast<unsigned int*>(data), b,
        w * static_cast<int>(sizeof(unsigned int)));
    return tex;
}

CTexture* CTexMgr::CreateTexture(unsigned long w, unsigned long h, PixelFormat format, IDirectDrawSurface7* pSurface) {
    CTexture* tex = new CTexture();
    if (!tex) {
        return nullptr;
    }
    tex->m_w = w;
    tex->m_h = h;
    tex->m_pf = format;
    tex->m_pddsSurface = pSurface;
    tex->m_backendTextureObject = nullptr;
    tex->m_backendTextureView = nullptr;
    tex->m_backendTextureUpload = nullptr;
    if (pSurface) {
#if RO_PLATFORM_WINDOWS
        pSurface->AddRef();
#endif
    }
    return tex;
}

CTexture CTexMgr::s_dummy_texture;

// --- CRenderer Implementation ---

CRenderer::CRenderer() {
    m_renderDevice = nullptr;
    m_oldTexture = nullptr;
    m_oldLmapTexture = nullptr;
    m_curFrame = 0;
    m_fpsFrameCount = 0;
    m_fpsStartTick = 0;
    m_isVertexFog = false;
    m_isFoggy = false;
    m_fogChanged = false;
    m_fogPara = FogPara{ 0.0f, 1.0f, 0u, 0.0f, 1, 3 };
    m_nClearColor = 0;
    m_lpSurfacePtr = nullptr;
    m_lPitch = 0;
    m_bRGBBitCount = 0;
    m_eyePos = vector3d{ 0.0f, 0.0f, 0.0f };
    m_eyeAt = vector3d{ 0.0f, 0.0f, 1.0f };
    m_eyeUp = vector3d{ 0.0f, 1.0f, 0.0f };
    m_eyeRight = vector3d{ 1.0f, 0.0f, 0.0f };
    m_eyeForward = vector3d{ 0.0f, 0.0f, 1.0f };
}

CRenderer::~CRenderer() {
}

void CRenderer::Init() {
    m_renderDevice = &GetRenderDevice();
    m_rpNullFaceListIter = m_rpNullFaceList.begin();
    m_rpQuadFaceListIter = m_rpQuadFaceList.begin();
    m_rpLmQuadFaceListIter = m_rpLmQuadFaceList.begin();
}

void CRenderer::SetSize(int cx, int cy) {
    m_width = cx;
    m_height = cy;
    m_halfWidth = cx / 2;
    m_halfHeight = cy / 2;
    m_aspectRatio = (float)cy / (float)cx;
    
    float fFOV = 15.0f * 0.017453292f; // 15 degrees in radians
    m_hpc = (float)m_halfWidth / tanf(fFOV * 0.5f);
    m_vpc = (float)m_halfHeight / tanf(fFOV * 0.5f);
    
    // Adjusted based on aspect ratio as seen in ref
    m_hpc = m_aspectRatio * m_hpc;
    
    m_xoffset = m_halfWidth;
    m_yoffset = m_halfHeight;
    m_hratio = 1.0f;
    m_vratio = 1.0f;
    
    m_screenXFactor = (float)cx * 0.0015625f; // cx / 640
    m_screenYFactor = (float)cy * 0.0020833334f; // cy / 480

    if (m_renderDevice) {
        D3DMATRIX projection{};
        if (D3DUtil_SetProjectionMatrix(&projection, 15.0f * 0.017453292f, m_aspectRatio, 10.0f, 5000.0f) == 0) {
            m_renderDevice->SetTransform(D3DTRANSFORMSTATE_PROJECTION, &projection);
        }
    }
}

void CRenderer::SetPixelFormat(PixelFormat pf) {
    m_pf = pf;
}

void CRenderer::Clear(int color) {
    if (color != 0) {
        GetRenderDevice().ClearColor(0xFF000000 | color);
    } else {
        GetRenderDevice().ClearDepth();
    }
}

void CRenderer::ClearBackground() {
    GetRenderDevice().ClearColor(m_nClearColor);
}

// TEST_BODY_BEGIN draw_scene_frame
bool CRenderer::DrawScene() {
    if (!m_renderDevice) {
        DiscardRenderList();
        return false;
    }
    // Occlusion and sorting only touch CPU data. Let the previous frame
    // finish while we prepare these lists, before BeginScene waits on it.
    const auto prepared = PrepareRenderList();
    if (!m_renderDevice->BeginScene()) {
        // A failed frame must not accumulate additive faces into the next
        // frame (which doubles auras without changing the actor's pose).
        DiscardRenderList();
        return false;
    }

    ApplyFogState();

    FlushRenderList(prepared);

    m_renderDevice->EndScene();
    return true;
}
// TEST_BODY_END draw_scene_frame

// TEST_BODY_BEGIN discard_render_frame
void CRenderer::DiscardRenderList()
{
    m_actorSprites.clear();
    m_mapFaces.clear();
    m_rpFaceList.clear();
    m_groundDecals.clear();
    m_rpLMGroundList.clear();
    m_rpLMLightList.clear();
    m_rpRawList.clear();
    m_rpAlphaDepthList.clear();
    m_waterFaces = m_shadowFaces = 0;
    m_rpAlphaList.clear();
    m_rpAlphaNoDepthList.clear();
    m_rpEmissiveDepthList.clear();
    m_rpEmissiveList.clear();
    m_rpEmissiveNoDepthList.clear();
    m_rpAlphaOPSortedList.clear();
    m_rpRawAlphaList.clear();
    m_rpRawEmissiveList.clear();
    m_rpLmList.clear();
    m_rpAlphaOPList.clear();
    m_rpAlphaOPNoDepthList.clear();
    m_vertBuffer.clear();
    m_rpNullFaceListIter = m_rpNullFaceList.begin();
    m_rpQuadFaceListIter = m_rpQuadFaceList.begin();
    m_rpLmQuadFaceListIter = m_rpLmQuadFaceList.begin();
}
// TEST_BODY_END discard_render_frame

void WaitForFrameLimit(int frameLimit)
{
    if (frameLimit <= 0) {
        return;
    }

    static LARGE_INTEGER frequency{};
    static LARGE_INTEGER lastTimestamp{};
    static bool initialized = false;
    if (!initialized) {
        QueryPerformanceFrequency(&frequency);
        QueryPerformanceCounter(&lastTimestamp);
        initialized = frequency.QuadPart > 0;
        return;
    }
    if (frequency.QuadPart <= 0) {
        return;
    }

    const LONGLONG targetTicks = frequency.QuadPart / static_cast<LONGLONG>(frameLimit);
    LARGE_INTEGER now{};
    QueryPerformanceCounter(&now);
    const LONGLONG elapsed = now.QuadPart - lastTimestamp.QuadPart;
    if (elapsed < targetTicks) {
        const LONGLONG remainingTicks = targetTicks - elapsed;
        const DWORD sleepMs = static_cast<DWORD>((remainingTicks * 1000) / frequency.QuadPart);
        if (sleepMs > 1) {
            Sleep(sleepMs - 1);
        }
        do {
            QueryPerformanceCounter(&now);
        } while ((now.QuadPart - lastTimestamp.QuadPart) < targetTicks);
    }
    lastTimestamp = now;
}

void CRenderer::Flip(bool vertSync) {
    m_curFrame++;
    m_fpsFrameCount++;

    const GraphicsSettings& settings = GetCachedGraphicsSettings();
    const bool useVerticalSync = vertSync || settings.verticalSync;
    GetRenderDevice().Present(useVerticalSync);
    if (!useVerticalSync) {
        WaitForFrameLimit(settings.frameLimit);
    }
}

void CRenderer::AddRP(RPFace* face, int renderFlag) {
    if (face) {
        ApplyFogToVertices(face->verts, face->numVerts, m_isFoggy, m_fogPara);
    }
    if (face && (renderFlag & kGroundDecalFlag)) {
        m_groundDecals.push_back({0.0f, face, face->srcAlphaMode, face->destAlphaMode});
        return;
    }
    if (renderFlag & 1) { // Alpha
        float sortKey = face->alphaSortKey;
        if (sortKey <= 0.0f && face->verts && face->numVerts > 0) {
            sortKey = face->verts[0].oow;
            for (int index = 1; index < face->numVerts; ++index) {
                sortKey = (std::min)(sortKey, face->verts[index].oow);
            }
        }

        // Ref/Renderer.cpp AddRP (0x412520). RF_DEPTHWRITE (0x100) is drawn
        // before AlphaOP with the depth buffer updated, so a later RF_EFFECT
        // ring can fail the depth test where it passes behind a sprite.
        const float depthKey = (face->verts && face->numVerts >= 2)
            ? static_cast<float>((static_cast<double>(face->verts[0].oow) - face->verts[1].oow) * 0.5
                + face->verts[1].oow)
            : sortKey;
        if ((renderFlag & 8) && (renderFlag & 4)) {
            m_rpAlphaOPNoDepthList.push_back({sortKey, face});
        } else if ((renderFlag & 4) && (renderFlag & 0x10)) {
            m_rpAlphaOPSortedList.push_back({sortKey, face});
        } else if (renderFlag & 4) {
            m_rpAlphaOPList.push_back(face);
        } else if (renderFlag & 2) { // Emissive
            if ((renderFlag & 0x100) != 0) {
                m_rpEmissiveDepthList.push_back({depthKey, face});
            } else if ((renderFlag & 0x200) != 0) {
                m_rpEmissiveNoDepthList.push_back({depthKey, face});
            } else {
                m_rpEmissiveList.push_back({sortKey, face});
            }
        } else if ((renderFlag & 0x100) != 0) {
            m_rpAlphaDepthList.push_back({depthKey, face});
        } else if ((renderFlag & 0x200) != 0 || (renderFlag & 8) != 0) {
            m_rpAlphaNoDepthList.push_back({sortKey, face});
        } else {
            m_rpAlphaList.push_back({sortKey, face});
        }
    } else {
        if (renderFlag & 0x800) {
            m_rpLMGroundList.push_back(face);
        } else if (renderFlag & 0x1000) {
            m_rpLMLightList.push_back(face);
        } else {
            m_rpFaceList.push_back(face);
        }
    }
}

// Ref/Renderer.cpp:5813-5925 (0x412520), original RPTriFace overload.
// Keep its sort keys and 0x100/0x200 depth modes separate from legacy AddRP.
// TEST_BODY_BEGIN reference_triangle_queue
void CRenderer::AddReferenceEffectTriangle(RPFace* face, int renderFlag)
{
    if (!face || !face->verts || face->numVerts < 2) return;
    ApplyFogToVertices(face->verts, face->numVerts, m_isFoggy, m_fogPara);
    const float average = static_cast<float>((static_cast<double>(face->verts[0].oow)
        - face->verts[1].oow) * 0.5 + face->verts[1].oow);
    if ((renderFlag & 1) != 0) {
        if ((renderFlag & 4) != 0) {
            m_rpAlphaOPList.push_back(face);
        } else if ((renderFlag & 2) != 0) {
            if ((renderFlag & 0x100) != 0) m_rpEmissiveDepthList.push_back({average, face});
            else if ((renderFlag & 0x200) != 0) m_rpEmissiveNoDepthList.push_back({average, face});
            else m_rpEmissiveList.push_back({average, face});
        } else if ((renderFlag & 0x100) != 0) {
            m_rpAlphaDepthList.push_back({average, face});
        } else if ((renderFlag & 0x200) != 0) {
            m_rpAlphaNoDepthList.push_back({average, face});
        } else {
            m_rpAlphaList.push_back({face->verts[0].oow, face});
        }
    } else if ((renderFlag & 0x800) != 0) {
        m_rpLMGroundList.push_back(face);
    } else if ((renderFlag & 0x1000) != 0) {
        m_rpLMLightList.push_back(face);
    } else {
        m_rpFaceList.push_back(face);
    }
}

// Ref/Renderer.cpp:6978-6993: depth-writing alpha then emissive passes.
void CRenderer::FlushEffectDepthLists()
{
    // Ref flush sets ALPHAREF to 1 while the depth-writing alpha pass runs,
    // so transparent sprite pixels do not fill a rectangle in the depth buffer.
    m_renderDevice->SetRenderState(D3DRENDERSTATE_ZWRITEENABLE, TRUE);
    m_renderDevice->SetRenderState(D3DRENDERSTATE_ALPHATESTENABLE, TRUE);
    m_renderDevice->SetRenderState(D3DRENDERSTATE_ALPHAREF, 1);
    m_renderDevice->SetRenderState(D3DRENDERSTATE_SRCBLEND, D3DBLEND_SRCALPHA);
    m_renderDevice->SetRenderState(D3DRENDERSTATE_DESTBLEND, D3DBLEND_INVSRCALPHA);
    std::sort(m_rpAlphaDepthList.begin(), m_rpAlphaDepthList.end());
    int activeMtPreset = 0;
    for (const auto& entry : m_rpAlphaDepthList) {
        RPFace* face = entry.second;
        if (face && face->mtPreset != activeMtPreset) {
            SetMultiTextureMode(face->mtPreset);
            activeMtPreset = face->mtPreset;
        }
        SetTexture(entry.second->tex);
        RPFace::DrawPri(entry.second, *m_renderDevice);
    }
    if (activeMtPreset != 0) {
        SetMultiTextureMode(0);
        activeMtPreset = 0;
    }
    m_renderDevice->SetRenderState(D3DRENDERSTATE_SRCBLEND, D3DBLEND_ONE);
    m_renderDevice->SetRenderState(D3DRENDERSTATE_DESTBLEND, D3DBLEND_ONE);
    // With additive blending the destination already contains the map fog.
    // Fade emitted light toward black so each layer cannot add fog again.
    const bool fogEmissive = m_isFoggy && !m_rpEmissiveDepthList.empty();
    if (fogEmissive) m_renderDevice->SetRenderState(D3DRENDERSTATE_FOGCOLOR, 0u);
    std::sort(m_rpEmissiveDepthList.begin(), m_rpEmissiveDepthList.end());
    for (const auto& entry : m_rpEmissiveDepthList) {
        RPFace* face = entry.second;
        if (face && face->mtPreset != activeMtPreset) {
            SetMultiTextureMode(face->mtPreset);
            activeMtPreset = face->mtPreset;
        }
        SetTexture(entry.second->tex);
        RPFace::DrawPri(entry.second, *m_renderDevice);
    }
    if (activeMtPreset != 0) {
        SetMultiTextureMode(0);
    }
    if (fogEmissive) m_renderDevice->SetRenderState(D3DRENDERSTATE_FOGCOLOR, m_fogPara.color);
    m_rpAlphaDepthList.clear();
    m_rpEmissiveDepthList.clear();
    m_renderDevice->SetRenderState(D3DRENDERSTATE_ALPHATESTENABLE, FALSE);
    m_renderDevice->SetRenderState(D3DRENDERSTATE_ALPHAREF, 207);
    m_renderDevice->SetRenderState(D3DRENDERSTATE_SRCBLEND, D3DBLEND_SRCALPHA);
    m_renderDevice->SetRenderState(D3DRENDERSTATE_DESTBLEND, D3DBLEND_INVSRCALPHA);
}

// Ref's no-depth alpha/emissive passes sort independently, with depth test
// disabled. Original 0x200 means this pass, including Blessing's flag 0x201.
void CRenderer::FlushEffectNoDepthLists()
{
    m_renderDevice->SetRenderState(D3DRENDERSTATE_ZENABLE, D3DZB_FALSE);
    m_renderDevice->SetRenderState(D3DRENDERSTATE_ZWRITEENABLE, FALSE);
    m_renderDevice->SetRenderState(D3DRENDERSTATE_SRCBLEND, D3DBLEND_SRCALPHA);
    m_renderDevice->SetRenderState(D3DRENDERSTATE_DESTBLEND, D3DBLEND_INVSRCALPHA);
    std::sort(m_rpAlphaNoDepthList.begin(), m_rpAlphaNoDepthList.end());
    int activeMtPreset = 0;
    for (const auto& entry : m_rpAlphaNoDepthList) {
        RPFace* face = entry.second;
        if (face && face->mtPreset != activeMtPreset) {
            SetMultiTextureMode(face->mtPreset);
            activeMtPreset = face->mtPreset;
        }
        SetTexture(entry.second->tex);
        RPFace::DrawPri(entry.second, *m_renderDevice);
    }
    if (activeMtPreset != 0) {
        SetMultiTextureMode(0);
        activeMtPreset = 0;
    }
    m_renderDevice->SetRenderState(D3DRENDERSTATE_SRCBLEND, D3DBLEND_ONE);
    m_renderDevice->SetRenderState(D3DRENDERSTATE_DESTBLEND, D3DBLEND_ONE);
    std::sort(m_rpEmissiveNoDepthList.begin(), m_rpEmissiveNoDepthList.end());
    for (const auto& entry : m_rpEmissiveNoDepthList) {
        RPFace* face = entry.second;
        if (face && face->mtPreset != activeMtPreset) {
            SetMultiTextureMode(face->mtPreset);
            activeMtPreset = face->mtPreset;
        }
        SetTexture(entry.second->tex);
        RPFace::DrawPri(entry.second, *m_renderDevice);
    }
    if (activeMtPreset != 0) {
        SetMultiTextureMode(0);
    }
    m_rpAlphaNoDepthList.clear();
    m_rpEmissiveNoDepthList.clear();
    m_renderDevice->SetRenderState(D3DRENDERSTATE_SRCBLEND, D3DBLEND_SRCALPHA);
    m_renderDevice->SetRenderState(D3DRENDERSTATE_DESTBLEND, D3DBLEND_INVSRCALPHA);
    m_renderDevice->SetRenderState(D3DRENDERSTATE_ZENABLE, D3DZB_TRUE);
}

// TEST_BODY_END reference_triangle_queue
void CRenderer::AddLmRP(RPLmFace* face, int renderFlag) {
    if (face) {
        ApplyFogToLightmapVertices(face->lmverts, face->numVerts, m_isFoggy, m_fogPara);
    }
    m_rpLmList.push_back(face);
}

void CRenderer::AddRawRP(RPRaw* face, int renderFlag) {
    if (face) {
        ApplyFogToVertices(face->verts, face->numVerts, m_isFoggy, m_fogPara);
    }
    if (renderFlag & 1) {
        m_rpRawAlphaList.push_back(face);
    } else {
        m_rpRawList.push_back(face);
    }
}

void CRenderer::SetFogParameters(float start, float end, DWORD color, float density)
{
    m_fogPara.zoomOffset = 0.0f;
    const auto range = ro::fog::AdaptRange(start, end);
    m_fogPara.start = range.start;
    const int strength = GetCachedGraphicsSettings().fogStrength;
    m_fogPara.end = strength == 100 ? range.end :
        range.start + (range.end - range.start) * (100.0f / (std::max)(1, strength));
    m_fogPara.color = color;
    m_fogPara.density = density;
    m_fogPara.useRange = 1;
    m_fogPara.mode = 3;
    m_fogChanged = true;
}

void CRenderer::FogSwitch(int sw)
{
    m_isVertexFog = true;
    m_isFoggy = sw != 0 && GetCachedGraphicsSettings().fogStrength != 0;
    m_fogPara.useRange = 1;
    m_fogPara.mode = 3;
    m_fogChanged = true;
}

void CRenderer::UpdateFogCameraDistance(float distance)
{
    if (!m_isFoggy) return;
    const float offset = ro::fog::ZoomOffset(distance);
    if (m_fogPara.zoomOffset == offset) return;
    m_fogPara.zoomOffset = offset;
    m_fogChanged = true;
}

void CRenderer::ApplyFogState()
{
    if (!m_renderDevice || !m_fogChanged) {
        return;
    }

    m_renderDevice->SetRenderState(D3DRENDERSTATE_FOGENABLE, m_isFoggy ? TRUE : FALSE);
    if (m_isFoggy) {
        const float fogStart = ro::fog::PlaneDistance(m_fogPara.start, m_fogPara.zoomOffset);
        const float fogEnd = ro::fog::PlaneDistance(m_fogPara.end, m_fogPara.zoomOffset);
        m_renderDevice->SetRenderState(D3DRENDERSTATE_FOGCOLOR, m_fogPara.color);
        m_renderDevice->SetRenderState(D3DRENDERSTATE_FOGSTART, FloatToRenderStateBits(fogStart));
        m_renderDevice->SetRenderState(D3DRENDERSTATE_FOGEND, FloatToRenderStateBits(fogEnd));
        m_renderDevice->SetRenderState(D3DRENDERSTATE_FOGDENSITY, FloatToRenderStateBits(m_fogPara.density));
        m_renderDevice->SetRenderState(D3DRENDERSTATE_FOGTABLEMODE, 0u);
        m_renderDevice->SetRenderState(D3DRENDERSTATE_FOGVERTEXMODE, static_cast<DWORD>(m_fogPara.mode));
        m_renderDevice->SetRenderState(D3DRENDERSTATE_RANGEFOGENABLE, m_fogPara.useRange ? TRUE : FALSE);
    }

    m_fogChanged = false;
}

void CRenderer::SetLmapTexture(CTexture* tex) {
    if (m_oldLmapTexture != tex) {
        if (m_renderDevice) {
            m_renderDevice->BindTexture(1, tex);
        }
        m_oldLmapTexture = tex;
    }
}

void CRenderer::SetMultiTextureMode(int nMode) {
    if (!m_renderDevice) {
        return;
    }

    // Ref Device.cpp:1272 uses clamp for projected ground overlays. Restore
    // wrap on every other preset so this state cannot leak into tiled effects.
    m_renderDevice->SetTextureStageState(0, D3DTSS_ADDRESS,
        nMode == kClampedGroundTextureMode ? D3DTADDRESS_CLAMP : D3DTADDRESS_WRAP);

    switch (nMode) {
    case kClampedGroundTextureMode:
    case 0:
        m_renderDevice->SetTextureStageState(0, D3DTSS_TEXCOORDINDEX, 0);
        m_renderDevice->SetTextureStageState(0, D3DTSS_COLORARG1, D3DTA_TEXTURE);
        m_renderDevice->SetTextureStageState(0, D3DTSS_COLOROP, D3DTOP_MODULATE);
        m_renderDevice->SetTextureStageState(0, D3DTSS_COLORARG2, D3DTA_DIFFUSE);
        m_renderDevice->SetTextureStageState(0, D3DTSS_ALPHAARG1, D3DTA_TEXTURE);
        m_renderDevice->SetTextureStageState(0, D3DTSS_ALPHAOP, D3DTOP_MODULATE);
        m_renderDevice->SetTextureStageState(0, D3DTSS_ALPHAARG2, D3DTA_DIFFUSE);
        m_renderDevice->SetTextureStageState(0, D3DTSS_MINFILTER, D3DTFN_LINEAR);
        m_renderDevice->SetTextureStageState(0, D3DTSS_MAGFILTER, D3DTFG_LINEAR);
        m_renderDevice->SetTextureStageState(1, D3DTSS_COLOROP, D3DTOP_DISABLE);
        m_renderDevice->SetTextureStageState(1, D3DTSS_ALPHAOP, D3DTOP_DISABLE);
        m_renderDevice->BindTexture(1, nullptr);
        break;
    case 1:
    case 2:
        m_renderDevice->SetTextureStageState(0, D3DTSS_TEXCOORDINDEX, 0);
        m_renderDevice->SetTextureStageState(0, D3DTSS_COLORARG1, D3DTA_TEXTURE);
        m_renderDevice->SetTextureStageState(0, D3DTSS_COLOROP, D3DTOP_MODULATE);
        m_renderDevice->SetTextureStageState(0, D3DTSS_COLORARG2, D3DTA_DIFFUSE);
        m_renderDevice->SetTextureStageState(0, D3DTSS_ALPHAARG1, D3DTA_TEXTURE);
        m_renderDevice->SetTextureStageState(0, D3DTSS_ALPHAOP, D3DTOP_SELECTARG1);
        m_renderDevice->SetTextureStageState(1, D3DTSS_COLOROP, D3DTOP_DISABLE);
        m_renderDevice->SetTextureStageState(1, D3DTSS_ALPHAOP, D3DTOP_DISABLE);
        m_renderDevice->BindTexture(1, nullptr);
        break;
    case kSpriteTextureMode: {
        const bool sharpSprites = GetCachedGraphicsSettings().spriteFilter == SpriteFilterMode::Sharp;
        const DWORD minFilter = sharpSprites ? D3DTFN_POINT : D3DTFN_LINEAR;
        const DWORD magFilter = sharpSprites ? D3DTFG_POINT : D3DTFG_LINEAR;
        m_renderDevice->SetTextureStageState(0, D3DTSS_TEXCOORDINDEX, 0);
        m_renderDevice->SetTextureStageState(0, D3DTSS_COLORARG1, D3DTA_TEXTURE);
        m_renderDevice->SetTextureStageState(0, D3DTSS_COLOROP, D3DTOP_MODULATE);
        m_renderDevice->SetTextureStageState(0, D3DTSS_COLORARG2, D3DTA_DIFFUSE);
        m_renderDevice->SetTextureStageState(0, D3DTSS_ALPHAARG1, D3DTA_TEXTURE);
        m_renderDevice->SetTextureStageState(0, D3DTSS_ALPHAOP, D3DTOP_MODULATE);
        m_renderDevice->SetTextureStageState(0, D3DTSS_ALPHAARG2, D3DTA_DIFFUSE);
        m_renderDevice->SetTextureStageState(0, D3DTSS_MINFILTER, minFilter);
        m_renderDevice->SetTextureStageState(0, D3DTSS_MAGFILTER, magFilter);
        m_renderDevice->SetTextureStageState(1, D3DTSS_COLOROP, D3DTOP_DISABLE);
        m_renderDevice->SetTextureStageState(1, D3DTSS_ALPHAOP, D3DTOP_DISABLE);
        m_renderDevice->BindTexture(1, nullptr);
        break;
    }
    case 3:
        m_renderDevice->SetTextureStageState(0, D3DTSS_TEXCOORDINDEX, 0);
        m_renderDevice->SetTextureStageState(0, D3DTSS_COLORARG1, D3DTA_TEXTURE);
        m_renderDevice->SetTextureStageState(0, D3DTSS_COLOROP, D3DTOP_MODULATE);
        m_renderDevice->SetTextureStageState(0, D3DTSS_COLORARG2, D3DTA_DIFFUSE);
        m_renderDevice->SetTextureStageState(0, D3DTSS_ALPHAARG1, D3DTA_TEXTURE);
        m_renderDevice->SetTextureStageState(0, D3DTSS_ALPHAARG2, D3DTA_DIFFUSE);
        m_renderDevice->SetTextureStageState(0, D3DTSS_ALPHAOP, D3DTOP_MODULATE);
        m_renderDevice->SetTextureStageState(0, D3DTSS_MINFILTER, D3DTFN_POINT);
        m_renderDevice->SetTextureStageState(0, D3DTSS_MAGFILTER, D3DTFG_POINT);
        m_renderDevice->SetTextureStageState(1, D3DTSS_COLOROP, D3DTOP_DISABLE);
        m_renderDevice->SetTextureStageState(1, D3DTSS_ALPHAOP, D3DTOP_DISABLE);
        m_renderDevice->BindTexture(1, nullptr);
        break;
    default:
        m_renderDevice->SetTextureStageState(0, D3DTSS_TEXCOORDINDEX, 0);
        m_renderDevice->SetTextureStageState(0, D3DTSS_COLORARG1, D3DTA_TEXTURE);
        m_renderDevice->SetTextureStageState(0, D3DTSS_COLOROP, D3DTOP_MODULATE);
        m_renderDevice->SetTextureStageState(0, D3DTSS_COLORARG2, D3DTA_DIFFUSE);
        m_renderDevice->SetTextureStageState(0, D3DTSS_ALPHAARG1, D3DTA_TEXTURE);
        m_renderDevice->SetTextureStageState(0, D3DTSS_ALPHAOP, D3DTOP_MODULATE);
        m_renderDevice->SetTextureStageState(0, D3DTSS_ALPHAARG2, D3DTA_DIFFUSE);
        m_renderDevice->SetTextureStageState(0, D3DTSS_MINFILTER, D3DTFN_LINEAR);
        m_renderDevice->SetTextureStageState(0, D3DTSS_MAGFILTER, D3DTFG_LINEAR);
        m_renderDevice->SetTextureStageState(1, D3DTSS_COLOROP, D3DTOP_DISABLE);
        m_renderDevice->SetTextureStageState(1, D3DTSS_ALPHAOP, D3DTOP_DISABLE);
        m_renderDevice->BindTexture(1, nullptr);
        break;
    }
}

void CRenderer::AddActorSprite(RPFace* face, float baseY, bool localPlayer) {
    m_actorSprites.push_back({face, baseY, localPlayer});
    AddRP(face, 1 | 0x100);
}

void CRenderer::AddMapFace(RPFace* face, int renderFlag) {
    m_mapFaces.push_back({face, renderFlag});
}

void CRenderer::EndMapObject(size_t firstFace) {
    if (firstFace < m_mapFaces.size())
        m_mapFaces[firstFace].objectSize = m_mapFaces.size() - firstFace;
}

void CRenderer::ResolveSpriteOverhangs() {
    if (m_actorSprites.empty() || m_mapFaces.empty()) return;

    // Both passes have submitted their geometry. Search only head samples
    // within each map triangle's horizontal span.
    auto& samples = m_headSamples;
    samples.clear();
    float playerLeft = 0, playerRight = 0;
    bool hasPlayer = false;
    samples.reserve(3 * m_actorSprites.size());
    for (auto& sprite : m_actorSprites) {
        const auto* v = sprite.face->verts;
        if (!hasPlayer && sprite.localPlayer) {
            hasPlayer = true;
            playerLeft = v[0].x;
            playerRight = v[1].x;
        }
        if (sprite.baseY <= v[0].y || v[2].y <= v[0].y) continue;
        const float headEnd = v[0].y + 0.4f * (sprite.baseY - v[0].y);
        for (float t : {0.3f, 0.5f, 0.7f})
            samples.push_back({v[0].x + t * (v[1].x - v[0].x), v[0].z, headEnd, &sprite});
    }
    if (samples.empty()) return;
    std::sort(samples.begin(), samples.end(), [](auto a, auto b) { return a.x < b.x; });
    float minHeadY = samples.front().sprite->face->verts[0].y;
    float maxHeadY = samples.front().headEnd;
    for (const auto& sample : samples) {
        minHeadY = (std::min)(minHeadY, sample.sprite->face->verts[0].y);
        maxHeadY = (std::max)(maxHeadY, sample.headEnd);
    }
    MapFace* object = nullptr;
    for (auto& mapFace : m_mapFaces) {
        if (mapFace.objectSize && hasPlayer) {
            object = &mapFace;
            object->mayCoverPlayer = false;
        }
        if (mapFace.flags) continue;
        const auto* face = mapFace.face;
        for (int i = 0; i + 2 < face->numVerts; ++i) {
            const auto* p = face->verts + i;
            const float left = (std::min)({p[0].x, p[1].x, p[2].x});
            const float right = (std::max)({p[0].x, p[1].x, p[2].x});
            // Reuse the triangle span from this pass to skip whole objects
            // outside the player billboard in the more expensive coverage pass.
            if (object && right >= playerLeft && left <= playerRight) object->mayCoverPlayer = true;
            if (right < samples.front().x || left > samples.back().x) continue;
            const float top = (std::min)({p[0].y,p[1].y,p[2].y});
            const float bottom = (std::max)({p[0].y,p[1].y,p[2].y});
            if (top > maxHeadY || bottom < minHeadY) continue;
            auto it = std::lower_bound(samples.begin(), samples.end(), left,
                [](const HeadSample& s, float x) { return s.x < x; });
            for (; it != samples.end() && it->x <= right; ++it) {
                auto* v = it->sprite->face->verts;
                const float base = it->sprite->baseY;
                const float headEnd = it->headEnd;
                if (top > headEnd || bottom < v[0].y) continue;

                // Intersect a vertical screen line with the projected triangle.
                // Hardware depth interpolates linearly along this segment.
                float y[2], z[2];
                int n = 0;
                for (int k = 0; k < 3; ++k) {
                    const auto& a = p[k];
                    const auto& b = p[(k+1)%3];
                    if ((a.x > it->x) == (b.x > it->x)) continue;
                    const float t = (it->x - a.x) / (b.x - a.x);
                    y[n] = a.y + t * (b.y - a.y);
                    z[n++] = a.z + t * (b.z - a.z);
                }
                if (n != 2 || std::fabs(y[1]-y[0]) < 0.5f) continue;
                const float top = (std::max)(v[0].y, (std::min)(y[0], y[1]));
                if (top > headEnd || top > (std::max)(y[0], y[1])) continue;
                const float slope = (z[1]-z[0]) / (y[1]-y[0]);
                const float mapZ = z[0] + (top-y[0]) * slope;
                const float t = (top-v[0].y) / (v[2].y-v[0].y);
                const float delta = it->originalZ + t * (v[2].z-it->originalZ) - mapZ;
                // Convert world distances using the projection's depth derivative.
                const float unit = (1500.0f / 1490.0f) * 10.0f * v[0].oow * v[0].oow;
                float shift;
                if (delta > 0 && mapZ + (base-top)*slope > v[2].z + unit) {
                    // A forward-leaning surface recedes behind the feet.
                    shift = (delta + 0.1f * unit) / (1.0f-t);
                } else {
                    // A hanging valance can cross in the opposite direction:
                    // behind the crown, then just in front of the face. Test
                    // its lower edge, without extending the plane to the feet.
                    const float edge = (std::max)(y[0], y[1]);
                    if (slope <= 0 || delta >= 0 || edge > headEnd) continue;
                    const float edgeT = (edge-v[0].y) / (v[2].y-v[0].y);
                    const float edgeZ = mapZ + (edge-top)*slope;
                    const float overlap = it->originalZ + edgeT * (v[2].z-it->originalZ) - edgeZ;
                    if (overlap <= 0 || overlap > unit) continue;
                    // Leave room between the horizontal samples for the
                    // slanted edge and the alpha-tested fabric fringe.
                    shift = (overlap + 0.5f * unit) / (1.0f-edgeT);
                }
                // Bound total clearance even when several triangles overlap.
                if (shift <= 2.2f * unit)
                    v[0].z = v[1].z = (std::min)(v[0].z, it->originalZ - shift);
            }
        }
    }
}

namespace {
// Rasterize only the small part of each map triangle over the local sprite.
// The grid follows the cropped artwork, keeping cost independent of zoom.
struct PlayerCoverage {
    static constexpr int cols = 40, rows = 64;
    float left, top, dx, dy;
    float depths[rows];
    u64 solid[rows]{};
    int total = 0;

    void prepare(const RPFace& player) {
        const auto* v = player.verts;
        left = v[0].x;
        top = v[0].y;
        dx = (v[1].x - left) / cols;
        dy = (v[2].y - top) / rows;
        if (dx <= 0 || dy <= 0 || !player.tex || player.tex->m_coverageMask.empty()) return;
        for (int y = 0; y < rows; ++y) {
            const float t = (y + 0.5f) / rows;
            depths[y] = v[0].z + t * (v[2].z - v[0].z);
            const float tv = v[0].tv + t * (v[2].tv - v[0].tv);
            for (int x = 0; x < cols; ++x) {
                const float tu = v[0].tu + (x + 0.5f) / cols * (v[1].tu - v[0].tu);
                if (player.tex->CoversUV(tu, tv)) {
                    solid[y] |= u64{1} << x;
                    ++total;
                }
            }
        }
    }

    bool occluded(const CRenderer::MapFace* faces, size_t count) const {
        u64 hit[rows]{};
        int covered = 0;
        for (size_t f = 0; f < count; ++f) {
            const auto& face = *faces[f].face;
            if (faces[f].flags) continue; // Already blended, no depth write.
            for (int i = 0; i + 2 < face.numVerts; ++i) {
                const auto& a = face.verts[i];
                const auto& b = face.verts[i+1];
                const auto& c = face.verts[i+2];
                const float x0 = (std::min)({a.x,b.x,c.x}), x1 = (std::max)({a.x,b.x,c.x});
                const float y0 = (std::min)({a.y,b.y,c.y}), y1 = (std::max)({a.y,b.y,c.y});
                if (x1 < left || x0 > left + cols*dx || y1 < top || y0 > top + rows*dy ||
                    (std::min)({a.z,b.z,c.z}) >= depths[rows-1]) continue;
                const float bx = b.x-a.x, by = b.y-a.y, cx = c.x-a.x, cy = c.y-a.y;
                const float det = bx*cy - by*cx;
                if (std::fabs(det) < 0.0001f) continue;
                const int startX = static_cast<int>((std::max)(0.f, (x0-left)/dx));
                const int endX = static_cast<int>((std::min)(cols-1.f, (x1-left)/dx));
                const int startY = static_cast<int>((std::max)(0.f, (y0-top)/dy));
                const int endY = static_cast<int>((std::min)(rows-1.f, (y1-top)/dy));
                if (startX > endX) continue;
                const u64 span = ((u64{1} << (endX + 1)) - 1) & (~u64{0} << startX);
                for (int y = startY; y <= endY; ++y) {
                    const u64 pending = solid[y] & ~hit[y] & span;
                    if (!pending) continue;
                    const float py = top + (y+0.5f)*dy - a.y;
                    for (int x = startX; x <= endX; ++x) {
                        if (!(pending & (u64{1} << x))) continue;
                        const float px = left + (x+0.5f)*dx - a.x;
                        const float wb = (px*cy-py*cx)/det, wc = (py*bx-px*by)/det;
                        const float wa = 1.f-wb-wc;
                        if (wa < 0 || wb < 0 || wc < 0 || wa*a.z+wb*b.z+wc*c.z >= depths[y]) continue;
                        if (face.tex && !face.tex->m_coverageMask.empty()) {
                            const float ra = wa*a.oow, rb = wb*b.oow, rc = wc*c.oow;
                            const float r = ra+rb+rc;
                            if (r <= 0 || !face.tex->CoversUV((ra*a.tu+rb*b.tu+rc*c.tu)/r,
                                                             (ra*a.tv+rb*b.tv+rc*c.tv)/r)) continue;
                        }
                        hit[y] |= u64{1} << x;
                        if (++covered * 100 > total * 15) return true;
                    }
                }
            }
        }
        return false;
    }
};
}

void CRenderer::SubmitMapObjects() {
    if (m_mapFaces.empty()) return;
    PlayerCoverage player;
    for (const auto& actor : m_actorSprites) {
        if (actor.localPlayer) {
            player.prepare(*actor.face);
            break;
        }
    }
    const unsigned opacityPercent = GetCachedGraphicsSettings().objectOpacity;
    for (size_t first = 0; first < m_mapFaces.size();) {
        const size_t count = m_mapFaces[first].objectSize;
        const bool fade = opacityPercent < 100 && count && player.total && m_mapFaces[first].mayCoverPlayer
            && player.occluded(&m_mapFaces[first], count);
        const size_t end = first + (count ? count : 1);
        for (; first < end; ++first) {
            auto& part = m_mapFaces[first];
            // Only modify this frame's projected vertices, never the model.
            if (fade) {
                for (int i = 0; i < part.face->numVerts; ++i) {
                    auto& color = part.face->verts[i].color;
                    const unsigned alpha = (color >> 24) * opacityPercent / 100u;
                    color = (color & 0x00ffffffu) | (alpha << 24);
                }
            }
            AddRP(part.face, fade ? 1 : part.flags);
        }
    }
}

namespace {
// TEST_BODY_BEGIN opaque_runs
bool SameMaterial(const RPLmFace& a, const RPLmFace& b)
{
    return a.tex == b.tex && a.tex2 == b.tex2;
}

bool SameMaterial(const RPFace& a, const RPFace& b)
{
    return a.tex == b.tex && a.mtPreset == b.mtPreset && a.cullMode == b.cullMode;
}

// Keep the exact sorted order, including equal-depth ties. Both the
// material and the active blend (which also selects fog color) must match.
template<class Entry>
size_t DrawSceneRun(IRenderDevice& device, const std::vector<Entry>& faces,
                    size_t first, bool batch)
{
    const auto faceAt = [&](size_t i) {
        if constexpr (std::is_pointer_v<Entry>) return faces[i];
        else return faces[i].face;
    };
    using Face = std::remove_pointer_t<decltype(faceAt(first))>;
    constexpr bool lightmap = std::is_same_v<Face, RPLmFace>;
    using Vertex = std::conditional_t<lightmap, lmtlvertex3d, tlvertex3d>;
    constexpr DWORD format = lightmap ? kLmFvf : D3DFVF_TLVERTEX;
    const auto vertices = [](const Face& f) {
        if constexpr (lightmap) return f.lmverts;
        else return f.verts;
    };
    Face& head = *faceAt(first);
    const bool quad = head.primType == D3DPT_TRIANGLESTRIP && head.numVerts == 4;
    const bool triangle = head.primType == D3DPT_TRIANGLELIST && head.numVerts == 3;
    size_t end = first + 1;
    if (batch && (quad || triangle) && !head.indices && vertices(head)) {
        const size_t limit = (std::min)(faces.size(), first + ro::scene::maxFaces);
        while (end < limit) {
            if constexpr (!std::is_pointer_v<Entry>) {
                if (faces[first].srcBlend != faces[end].srcBlend ||
                    faces[first].destBlend != faces[end].destBlend) break;
            }
            if (!faceAt(end)) break;
            const Face& next = *faceAt(end);
            if (next.primType != head.primType || next.numVerts != head.numVerts ||
                next.indices || !vertices(next) || !SameMaterial(head, next)) break;
            ++end;
        }
    }
    const size_t count = end - first;
    if (count == 1) {
        Face::DrawPri(&head, device);
        return end;
    }

    // Render-thread scratch; the device consumes the data before returning.
    static std::array<Vertex, ro::scene::maxFaces * 4> packed;
    if (quad) {
        for (size_t i = 0; i < count; ++i)
            std::memcpy(&packed[i*4], vertices(*faceAt(first+i)), 4 * sizeof(Vertex));
        device.DrawIndexedPrimitive(D3DPT_TRIANGLELIST, format, packed.data(), DWORD(count*4),
            ro::scene::quadIndices.data(), DWORD(count*6), 0);
    } else {
        for (size_t i = 0; i < count; ++i)
            std::memcpy(&packed[i*3], vertices(*faceAt(first+i)), 3 * sizeof(Vertex));
        device.DrawPrimitive(D3DPT_TRIANGLELIST, format, packed.data(), DWORD(count*3), 0);
    }
    return end;
}
// TEST_BODY_END opaque_runs
}

CRenderer::PreparedRenderList CRenderer::PrepareRenderList() {
    using Clock = std::chrono::steady_clock;
    const bool profile = DebugLogEnabled(DebugLogPerformance);
    const auto start = profile ? Clock::now() : Clock::time_point{};
    const auto actorCount = m_actorSprites.size(), mapCount = m_mapFaces.size();
    ResolveSpriteOverhangs();
    const size_t beforeMap = m_rpAlphaList.size();
    SubmitMapObjects();
    const size_t alphaMap = m_rpAlphaList.size() - beforeMap;
    m_actorSprites.clear();
    m_mapFaces.clear();
    // 1. Sort lists
    std::sort(m_rpFaceList.begin(), m_rpFaceList.end(), [](RPFace* a, RPFace* b) {
        return a->tex < b->tex;
    });
    std::sort(m_rpLMGroundList.begin(), m_rpLMGroundList.end(), [](RPFace* a, RPFace* b) {
        return a->tex < b->tex;
    });
    const double ms = profile ? std::chrono::duration<double, std::milli>(Clock::now() - start).count() : 0;
    return {actorCount, mapCount, beforeMap, alphaMap, ms};
}

void CRenderer::FlushRenderList(const PreparedRenderList& lists) {
    using Clock = std::chrono::steady_clock;
    const bool profile = DebugLogEnabled(DebugLogPerformance);
    const auto& [actorCount, mapCount, beforeMap, alphaMap, prepareMs] = lists;
    size_t opaqueDraws = 0, groundDraws = 0, blendedDraws = 0, lateDraws = 0;
    const bool batch = m_renderDevice->GetBackendType() == RenderBackendType::Vulkan &&
        !ro::scene::referenceCapture;
    ro::scene::PassScope restorePass;
    ro::scene::pass = ro::scene::Pass::Opaque;
    const auto prepared = profile ? Clock::now() : Clock::time_point{};
    // 2. Opaque faces
    SetMultiTextureMode(0);
    m_renderDevice->SetRenderState(D3DRENDERSTATE_ALPHAREF, 207);
    m_renderDevice->SetRenderState(D3DRENDERSTATE_ALPHATESTENABLE, TRUE);
    m_renderDevice->SetRenderState(D3DRENDERSTATE_ALPHABLENDENABLE, FALSE);
    m_renderDevice->SetRenderState(D3DRENDERSTATE_ZENABLE, D3DZB_TRUE);
    m_renderDevice->SetRenderState(D3DRENDERSTATE_ZWRITEENABLE, TRUE);
    m_renderDevice->SetRenderState(D3DRENDERSTATE_CULLMODE, D3DCULL_CW);
    m_oldTexture = nullptr;
    m_oldLmapTexture = nullptr;
    int colorKeyEnabled = TRUE;
    int activeMtPreset = 0;
    D3DCULL activeCullMode = D3DCULL_CW;
    for (size_t i = 0; i < m_rpFaceList.size();) {
        auto* face = m_rpFaceList[i];
        if (face->mtPreset != activeMtPreset) {
            SetMultiTextureMode(face->mtPreset);
            activeMtPreset = face->mtPreset;
        }

        const D3DCULL wantCullMode = face->cullMode == 0 ? D3DCULL_CW : face->cullMode;
        if (wantCullMode != activeCullMode) {
            m_renderDevice->SetRenderState(D3DRENDERSTATE_CULLMODE, wantCullMode);
            activeCullMode = wantCullMode;
        }

        const int wantColorKey = (face->mtPreset == 1 || face->mtPreset == 2) ? FALSE : TRUE;
        if (wantColorKey != colorKeyEnabled) {
            m_renderDevice->SetRenderState(D3DRENDERSTATE_COLORKEYENABLE, wantColorKey);
            colorKeyEnabled = wantColorKey;
        }
        SetTexture(face->tex);
        ++opaqueDraws;
        i = DrawSceneRun(*m_renderDevice, m_rpFaceList, i, batch);
    }
    SetMultiTextureMode(0);
    if (!colorKeyEnabled) {
        m_renderDevice->SetRenderState(D3DRENDERSTATE_COLORKEYENABLE, TRUE);
    }
    if (activeCullMode != D3DCULL_CW) {
        m_renderDevice->SetRenderState(D3DRENDERSTATE_CULLMODE, D3DCULL_CW);
    }
    
    // 3. Raw primitives
    for (auto face : m_rpRawList) {
        SetTexture(face->tex);
        RPRaw::DrawPri(face, *m_renderDevice);
    }

    ro::scene::pass = ro::scene::Pass::Ground;
    const auto objectsDone = profile ? Clock::now() : Clock::time_point{};
    // 4. Ground list (reference client routes terrain here)
    activeMtPreset = 0;
    SetMultiTextureMode(0);
    m_renderDevice->SetRenderState(D3DRENDERSTATE_ALPHABLENDENABLE, FALSE);
    m_renderDevice->SetRenderState(D3DRENDERSTATE_SRCBLEND, D3DBLEND_ONE);
    m_renderDevice->SetRenderState(D3DRENDERSTATE_DESTBLEND, D3DBLEND_ZERO);
    m_renderDevice->SetRenderState(D3DRENDERSTATE_ALPHATESTENABLE, FALSE);
    m_renderDevice->SetRenderState(D3DRENDERSTATE_COLORKEYENABLE, FALSE);
    colorKeyEnabled = FALSE;
    static bool loggedGroundDraw = false;
    for (size_t i = 0; i < m_rpLMGroundList.size();) {
        auto* face = m_rpLMGroundList[i];
        if (face->mtPreset != activeMtPreset) {
            SetMultiTextureMode(face->mtPreset);
            activeMtPreset = face->mtPreset;
        }
        SetTexture(face->tex);
        if (!loggedGroundDraw) {
            loggedGroundDraw = true;
            DbgLog("[Renderer] ground-draw tex=%p pdds=%p name='%s' verts=%d prim=%d mtPreset=%d\n",
                static_cast<void*>(face->tex),
                face->tex ? static_cast<void*>(face->tex->m_pddsSurface) : nullptr,
                face->tex ? face->tex->m_texName : "(null)",
                face->numVerts,
                static_cast<int>(face->primType),
                face->mtPreset);
        }
        ++groundDraws;
        i = DrawSceneRun(*m_renderDevice, m_rpLMGroundList, i, batch);
    }
    SetMultiTextureMode(0);
    m_renderDevice->SetRenderState(D3DRENDERSTATE_COLORKEYENABLE, TRUE);
    m_renderDevice->SetRenderState(D3DRENDERSTATE_ALPHATESTENABLE, TRUE);
    colorKeyEnabled = TRUE;

    if (!m_rpLmList.empty()) {
        std::sort(m_rpLmList.begin(), m_rpLmList.end(), [](RPLmFace* a, RPLmFace* b) {
            if (a->tex != b->tex) {
                return a->tex < b->tex;
            }
            return a->tex2 < b->tex2;
        });

        m_renderDevice->SetRenderState(D3DRENDERSTATE_COLORKEYENABLE, FALSE);
        m_renderDevice->SetRenderState(D3DRENDERSTATE_ALPHATESTENABLE, FALSE);
        m_renderDevice->SetTextureStageState(0, D3DTSS_TEXCOORDINDEX, 0);
        m_renderDevice->SetTextureStageState(0, D3DTSS_COLORARG1, D3DTA_TEXTURE);
        m_renderDevice->SetTextureStageState(0, D3DTSS_COLOROP, D3DTOP_MODULATE);
        m_renderDevice->SetTextureStageState(0, D3DTSS_COLORARG2, D3DTA_DIFFUSE);
        m_renderDevice->SetTextureStageState(0, D3DTSS_ALPHAARG1, D3DTA_DIFFUSE);
        m_renderDevice->SetTextureStageState(0, D3DTSS_ALPHAOP, D3DTOP_SELECTARG1);
        m_renderDevice->SetTextureStageState(1, D3DTSS_TEXCOORDINDEX, 1);
        // Ref/Renderer.cpp uses MODULATEALPHA_ADDCOLOR (18): baked shadow
        // alpha multiplies the base, while RGB adds authored colored lights.
        m_renderDevice->SetTextureStageState(1, D3DTSS_COLORARG1, D3DTA_TEXTURE);
        m_renderDevice->SetTextureStageState(1, D3DTSS_COLOROP, D3DTOP_MODULATEALPHA_ADDCOLOR);
        m_renderDevice->SetTextureStageState(1, D3DTSS_COLORARG2, D3DTA_CURRENT);
        m_renderDevice->SetTextureStageState(1, D3DTSS_ALPHAOP, D3DTOP_DISABLE);
        m_oldTexture = nullptr;
        m_oldLmapTexture = nullptr;
        for (size_t i = 0; i < m_rpLmList.size();) {
            auto* face = m_rpLmList[i];
            SetTexture(face->tex);
            SetLmapTexture(face->tex2);
            ++groundDraws;
            i = DrawSceneRun(*m_renderDevice, m_rpLmList, i, batch);
        }
        SetMultiTextureMode(0);
        m_renderDevice->SetRenderState(D3DRENDERSTATE_COLORKEYENABLE, TRUE);
        m_renderDevice->SetRenderState(D3DRENDERSTATE_ALPHATESTENABLE, TRUE);
        m_oldLmapTexture = nullptr;
    }
    
    ro::scene::pass = ro::scene::Pass::Effects;
    const auto groundDone = profile ? Clock::now() : Clock::time_point{};
    // 5. Alpha blended (sorted by depth)
    m_renderDevice->SetRenderState(D3DRENDERSTATE_CULLMODE, D3DCULL_NONE);
    m_renderDevice->SetRenderState(D3DRENDERSTATE_ALPHABLENDENABLE, TRUE);
    m_renderDevice->SetRenderState(D3DRENDERSTATE_SRCBLEND, D3DBLEND_SRCALPHA);
    m_renderDevice->SetRenderState(D3DRENDERSTATE_DESTBLEND, D3DBLEND_INVSRCALPHA);
    m_renderDevice->SetRenderState(D3DRENDERSTATE_ALPHATESTENABLE, FALSE);
    m_renderDevice->SetRenderState(D3DRENDERSTATE_COLORKEYENABLE, FALSE);
    // Keep floor clearance over biased model floors, but never let that
    // clearance put a decal over the feet of a sprite. Test against the map
    // without writing depth, then let the actor pass draw over the result.
    if (!m_groundDecals.empty()) {
        m_renderDevice->SetRenderState(D3DRENDERSTATE_ZENABLE, D3DZB_TRUE);
        m_renderDevice->SetRenderState(D3DRENDERSTATE_ZWRITEENABLE, FALSE);
        m_renderDevice->SetRenderState(D3DRENDERSTATE_ZFUNC, D3DCMP_LESSEQUAL);
        for (size_t i = 0; i < m_groundDecals.size();) {
            const auto& decal = m_groundDecals[i];
            SetMultiTextureMode(decal.face->mtPreset);
            m_renderDevice->SetRenderState(D3DRENDERSTATE_DESTBLEND, decal.destBlend);
            if (m_isFoggy) m_renderDevice->SetRenderState(D3DRENDERSTATE_FOGCOLOR,
                decal.destBlend == D3DBLEND_ONE ? 0u : m_fogPara.color);
            SetTexture(decal.face->tex);
            i = DrawSceneRun(*m_renderDevice, m_groundDecals, i, batch);
            ++blendedDraws;
        }
        SetMultiTextureMode(0);
        if (m_isFoggy) m_renderDevice->SetRenderState(D3DRENDERSTATE_FOGCOLOR, m_fogPara.color);
    }
    FlushEffectDepthLists();
    const auto depthDone = profile ? Clock::now() : Clock::time_point{};
    // The actor-bound Assumptio AlphaOP faces share this depth-sorted scene
    // pass. Establish depth state here rather than relying on the preceding
    // opaque/depth-writing pass to leave it enabled.
    m_renderDevice->SetRenderState(D3DRENDERSTATE_ZENABLE, D3DZB_TRUE);
    m_renderDevice->SetRenderState(D3DRENDERSTATE_ZWRITEENABLE, FALSE);
    m_renderDevice->SetRenderState(D3DRENDERSTATE_ZFUNC, D3DCMP_LESSEQUAL);

    
    auto& blendedFaces = m_blendedFaces;
    blendedFaces.clear();
    blendedFaces.reserve(m_rpAlphaList.size() + m_rpEmissiveList.size() + m_rpAlphaOPSortedList.size());
    for (auto& pair : m_rpAlphaList) {
        blendedFaces.push_back({ pair.first, pair.second, D3DBLEND_SRCALPHA, D3DBLEND_INVSRCALPHA });
    }
    for (auto& pair : m_rpEmissiveList) {
        blendedFaces.push_back({ pair.first, pair.second, D3DBLEND_ONE, D3DBLEND_ONE });
    }
    for (auto& pair : m_rpAlphaOPSortedList) {
        blendedFaces.push_back({ pair.first, pair.second, D3DBLEND_SRCALPHA, D3DBLEND_ONE });
    }
    std::stable_sort(blendedFaces.begin(), blendedFaces.end(), [](const BlendedFaceEntry& a, const BlendedFaceEntry& b) {
        return a.sortKey < b.sortKey; // Sort back-to-front using oow: smaller is farther.
    });

    D3DBLEND activeSrcBlend = D3DBLEND_SRCALPHA;
    D3DBLEND activeDestBlend = D3DBLEND_INVSRCALPHA;
    int activeBlendedMtPreset = 0;
    for (size_t i = 0; i < blendedFaces.size();) {
        const auto& entry = blendedFaces[i];
        if (entry.face && entry.face->mtPreset != activeBlendedMtPreset) {
            SetMultiTextureMode(entry.face->mtPreset);
            activeBlendedMtPreset = entry.face->mtPreset;
        }
        if (entry.srcBlend != activeSrcBlend) {
            m_renderDevice->SetRenderState(D3DRENDERSTATE_SRCBLEND, entry.srcBlend);
            activeSrcBlend = entry.srcBlend;
        }
        if (entry.destBlend != activeDestBlend) {
            // Sorted emissive sprites and Assumptio share the normal alpha pass.
            if (m_isFoggy) {
                m_renderDevice->SetRenderState(D3DRENDERSTATE_FOGCOLOR,
                    entry.destBlend == D3DBLEND_ONE ? 0u : m_fogPara.color);
            }
            m_renderDevice->SetRenderState(D3DRENDERSTATE_DESTBLEND, entry.destBlend);
            activeDestBlend = entry.destBlend;
        }
        SetTexture(entry.face->tex);
        i = DrawSceneRun(*m_renderDevice, blendedFaces, i, batch);
        ++blendedDraws;
    }
    if (activeBlendedMtPreset != 0) {
        SetMultiTextureMode(0);
    }

    // AlphaOP below shares this cache. Restoring only the device state can
    // suppress a required blend change on its first additive face (e.g. Heal).
    if (activeSrcBlend != D3DBLEND_SRCALPHA) {
        m_renderDevice->SetRenderState(D3DRENDERSTATE_SRCBLEND, D3DBLEND_SRCALPHA);
        activeSrcBlend = D3DBLEND_SRCALPHA;
    }
    if (activeDestBlend != D3DBLEND_INVSRCALPHA) {
        if (m_isFoggy) m_renderDevice->SetRenderState(D3DRENDERSTATE_FOGCOLOR, m_fogPara.color);
        m_renderDevice->SetRenderState(D3DRENDERSTATE_DESTBLEND, D3DBLEND_INVSRCALPHA);
        activeDestBlend = D3DBLEND_INVSRCALPHA;
    }

    auto resolveAlphaSortKey = [](RPFace* face) {
        if (!face) {
            return 0.0f;
        }

        float sortKey = face->alphaSortKey;
        if (sortKey <= 0.0f && face->verts && face->numVerts > 0) {
            sortKey = face->verts[0].oow;
            for (int index = 1; index < face->numVerts; ++index) {
                sortKey = (std::min)(sortKey, face->verts[index].oow);
            }
        }
        return sortKey;
    };

    // Ref flush disables fog before the emissive and AlphaOP passes. Additive
    // layers treat black texels as transparent; leaving fog on replaces those
    // texels with the fog color and the blend adds them onto the scene.
    m_renderDevice->SetRenderState(D3DRENDERSTATE_FOGENABLE, FALSE);

    // STR AlphaOP layers still need colorkeying here, but alpha test can
    // reject the whole layer for textures that do not carry usable alpha.
    m_renderDevice->SetRenderState(D3DRENDERSTATE_COLORKEYENABLE, TRUE);

    auto& alphaOpFaces = m_alphaOpFaces;
    alphaOpFaces.clear();
    alphaOpFaces.reserve(m_rpAlphaOPList.size());
    for (RPFace* face : m_rpAlphaOPList) {
        if (face) alphaOpFaces.push_back({resolveAlphaSortKey(face), face, face->srcAlphaMode, face->destAlphaMode});
    }
    std::stable_sort(alphaOpFaces.begin(), alphaOpFaces.end(), [](const BlendedFaceEntry& a, const BlendedFaceEntry& b) {
        return a.sortKey < b.sortKey;
    });

    // AlphaOP is a late color pass, but it must still test against the scene
    // depth written by opaque geometry and the actor's own sprite.
    m_renderDevice->SetRenderState(D3DRENDERSTATE_ZENABLE, D3DZB_TRUE);
    m_renderDevice->SetRenderState(D3DRENDERSTATE_ZWRITEENABLE, FALSE);
    m_renderDevice->SetRenderState(D3DRENDERSTATE_ZFUNC, D3DCMP_LESSEQUAL);

    int activeAlphaOpMtPreset = 0;
    for (size_t i = 0; i < alphaOpFaces.size();) {
        RPFace* face = alphaOpFaces[i].face;
        if (face->mtPreset != activeAlphaOpMtPreset) {
            SetMultiTextureMode(face->mtPreset);
            activeAlphaOpMtPreset = face->mtPreset;
        }
        SetTexture(face->tex);
        if (face->srcAlphaMode != activeSrcBlend) {
            m_renderDevice->SetRenderState(D3DRENDERSTATE_SRCBLEND, face->srcAlphaMode);
            activeSrcBlend = face->srcAlphaMode;
        }
        if (face->destAlphaMode != activeDestBlend) {
            m_renderDevice->SetRenderState(D3DRENDERSTATE_DESTBLEND, face->destAlphaMode);
            activeDestBlend = face->destAlphaMode;
        }
        i = DrawSceneRun(*m_renderDevice, alphaOpFaces, i, batch);
        ++lateDraws;
    }
    SetMultiTextureMode(0);

    // Reference parity: no-depth alpha draws run with the standard alpha blend
    // state, not whatever blend the last AlphaOP face happened to use.
    m_renderDevice->SetRenderState(D3DRENDERSTATE_SRCBLEND, D3DBLEND_SRCALPHA);
    m_renderDevice->SetRenderState(D3DRENDERSTATE_DESTBLEND, D3DBLEND_INVSRCALPHA);

    std::stable_sort(m_rpAlphaNoDepthList.begin(), m_rpAlphaNoDepthList.end(), [](const std::pair<float, RPFace*>& a, const std::pair<float, RPFace*>& b) {
        return a.first < b.first;
    });

    const auto alphaDone = profile ? Clock::now() : Clock::time_point{};
    ro::scene::pass = ro::scene::Pass::Overlay;
    if (!m_rpAlphaNoDepthList.empty() && !m_renderDevice->PrepareOverlayPass()) {
        if (m_isFoggy) {
            m_renderDevice->SetRenderState(D3DRENDERSTATE_FOGENABLE, TRUE);
        }
        m_rpFaceList.clear();
        m_groundDecals.clear();
        m_rpLMGroundList.clear();
        m_rpLMLightList.clear();
        m_rpRawList.clear();
        m_waterFaces = m_shadowFaces = 0;
        m_rpAlphaList.clear();
        m_rpAlphaNoDepthList.clear();
        m_rpEmissiveList.clear();
        m_rpAlphaOPSortedList.clear();
        m_rpEmissiveNoDepthList.clear();
        m_rpRawAlphaList.clear();
        m_rpLmList.clear();
        m_rpAlphaOPList.clear();
        m_rpAlphaOPNoDepthList.clear();
        m_vertBuffer.clear();
        m_rpNullFaceListIter = m_rpNullFaceList.begin();
        m_rpQuadFaceListIter = m_rpQuadFaceList.begin();
        m_rpLmQuadFaceListIter = m_rpLmQuadFaceList.begin();
        return;
    }

    m_renderDevice->SetRenderState(D3DRENDERSTATE_ZENABLE, D3DZB_FALSE);
    if (!m_rpAlphaOPNoDepthList.empty()) {
        m_renderDevice->SetRenderState(D3DRENDERSTATE_COLORKEYENABLE, TRUE);
        std::stable_sort(m_rpAlphaOPNoDepthList.begin(), m_rpAlphaOPNoDepthList.end(), [](const std::pair<float, RPFace*>& a, const std::pair<float, RPFace*>& b) {
            return a.first < b.first;
        });

        D3DBLEND activeSrcBlend = D3DBLEND_SRCALPHA;
        D3DBLEND activeDestBlend = D3DBLEND_INVSRCALPHA;
        int activeAlphaOpMtPreset = 0;
        for (auto& pair : m_rpAlphaOPNoDepthList) {
            RPFace* face = pair.second;
            if (!face) {
                continue;
            }

            if (face->mtPreset != activeAlphaOpMtPreset) {
                SetMultiTextureMode(face->mtPreset);
                activeAlphaOpMtPreset = face->mtPreset;
            }

            if (face->srcAlphaMode != activeSrcBlend) {
                m_renderDevice->SetRenderState(D3DRENDERSTATE_SRCBLEND, face->srcAlphaMode);
                activeSrcBlend = face->srcAlphaMode;
            }
            if (face->destAlphaMode != activeDestBlend) {
                m_renderDevice->SetRenderState(D3DRENDERSTATE_DESTBLEND, face->destAlphaMode);
                activeDestBlend = face->destAlphaMode;
            }
            SetTexture(face->tex);
            RPFace::DrawPri(face, *m_renderDevice);
        }

        if (activeSrcBlend != D3DBLEND_SRCALPHA) {
            m_renderDevice->SetRenderState(D3DRENDERSTATE_SRCBLEND, D3DBLEND_SRCALPHA);
        }
        if (activeDestBlend != D3DBLEND_INVSRCALPHA) {
            m_renderDevice->SetRenderState(D3DRENDERSTATE_DESTBLEND, D3DBLEND_INVSRCALPHA);
        }
        SetMultiTextureMode(0);
    }

    m_renderDevice->SetRenderState(D3DRENDERSTATE_COLORKEYENABLE, FALSE);

    FlushEffectNoDepthLists();
    
    m_renderDevice->SetRenderState(D3DRENDERSTATE_ALPHABLENDENABLE, FALSE);
    m_renderDevice->SetRenderState(D3DRENDERSTATE_ALPHATESTENABLE, TRUE);
    m_renderDevice->SetRenderState(D3DRENDERSTATE_COLORKEYENABLE, TRUE);
    m_renderDevice->SetRenderState(D3DRENDERSTATE_ZWRITEENABLE, TRUE);
    if (m_isFoggy) {
        m_renderDevice->SetRenderState(D3DRENDERSTATE_FOGENABLE, TRUE);
    }
    
    if (profile) {
        struct Stats {
            unsigned frames = 0;
            double prep = 0, opaque = 0, ground = 0, depth = 0, effects = 0, overlay = 0;
            size_t water = 0, shadows = 0, scenery = 0, other = 0, additive = 0;
            size_t blended = 0, runs = 0, late = 0, lateRuns = 0;
            size_t faces = 0, draws = 0, tiles = 0, tileDraws = 0, actors = 0, map = 0;
        };
        static Stats s;
        using Ms = std::chrono::duration<double, std::milli>;
        s.prep += prepareMs;
        s.opaque += Ms(objectsDone - prepared).count();
        s.ground += Ms(groundDone - objectsDone).count();
        s.depth += Ms(depthDone - groundDone).count();
        s.effects += Ms(alphaDone - depthDone).count();
        s.overlay += Ms(Clock::now() - alphaDone).count();
        s.water += m_waterFaces;
        s.shadows += m_shadowFaces;
        s.scenery += alphaMap;
        s.other += beforeMap - (std::min)(beforeMap, m_waterFaces + m_shadowFaces);
        s.additive += m_rpEmissiveList.size() + m_rpAlphaOPSortedList.size();
        s.blended += blendedFaces.size();
        s.runs += blendedDraws;
        s.late += alphaOpFaces.size();
        s.lateRuns += lateDraws;
        s.map += mapCount;
        s.actors += actorCount;
        s.faces += m_rpFaceList.size();
        s.draws += opaqueDraws;
        s.tiles += m_rpLMGroundList.size() + m_rpLmList.size();
        s.tileDraws += groundDraws;
        if (++s.frames == 120) {
            const double n = s.frames;
            DbgLog("[TransparentPerf] faces/draws sorted=%.1f/%.1f lateEffects=%.1f/%.1f sortedFaces map=%.1f water=%.1f shadows=%.1f additive=%.1f other=%.1f\n",
                s.blended/n, s.runs/n, s.late/n, s.lateRuns/n, s.scenery/n, s.water/n, s.shadows/n, s.additive/n, s.other/n);
            DbgLog("[SceneBatchPerf] faces/draws opaque=%.1f/%.1f ground=%.1f/%.1f mapFaces=%.1f actors=%.1f cpuMs prepare=%.3f opaqueRaw=%.3f ground=%.3f actorDepth=%.3f alphaEffects=%.3f overlay=%.3f\n",
                s.faces/n, s.draws/n, s.tiles/n, s.tileDraws/n, s.map/n, s.actors/n,
                s.prep/n, s.opaque/n, s.ground/n, s.depth/n, s.effects/n, s.overlay/n);
            s = {};
        }
    }
    // 6. Clear lists for next frame
    m_rpFaceList.clear();
    m_groundDecals.clear();
    m_rpLMGroundList.clear();
    m_rpLMLightList.clear();
    m_rpRawList.clear();
    m_waterFaces = m_shadowFaces = 0;
    m_rpAlphaList.clear();
    m_rpAlphaNoDepthList.clear();
    m_rpEmissiveList.clear();
    m_rpAlphaOPSortedList.clear();
    m_rpRawAlphaList.clear();
    m_rpLmList.clear();
    m_rpAlphaOPList.clear();
    m_rpAlphaOPNoDepthList.clear();
    m_vertBuffer.clear();
    
    m_rpNullFaceListIter = m_rpNullFaceList.begin();
    m_rpQuadFaceListIter = m_rpQuadFaceList.begin();
    m_rpLmQuadFaceListIter = m_rpLmQuadFaceList.begin();
}

void CRenderer::SetTexture(CTexture* tex) {
    if (m_oldTexture != tex) {
        if (m_renderDevice) {
            m_renderDevice->BindTexture(0, tex);
        }
        m_oldTexture = tex;
    }
}

void CRenderer::SetLookAt(vector3d& eye, vector3d& at, vector3d& up) {
    if (!m_renderDevice) {
        return;
    }

    m_eyePos = eye;
    m_eyeAt = at;
    m_eyeUp = NormalizeVec3(up);
    m_eyeForward = NormalizeVec3(SubtractVec3(at, eye));
    m_eyeRight = NormalizeVec3(CrossVec3(m_eyeUp, m_eyeForward));
    m_eyeUp = CrossVec3(m_eyeForward, m_eyeRight);

    D3DMATRIX view{};
    BuildLookAtMatrix(eye, at, up, &view);
    m_renderDevice->SetTransform(D3DTRANSFORMSTATE_VIEW, &view);
}

void CRenderer::SetLight(vector3d* dir, vector3d* diffuse, vector3d* ambient) {
    if (!dir || !diffuse || !ambient || !m_renderDevice) {
        return;
    }

    m_renderDevice->SetRenderState(D3DRENDERSTATE_AMBIENT, PackRenderColor(*ambient));
    m_renderDevice->SetRenderState(D3DRENDERSTATE_LIGHTING, TRUE);

    IDirect3DDevice7* legacyDevice = m_renderDevice->GetLegacyDevice();
    if (!legacyDevice) {
        return;
    }

    D3DLIGHT7 light{};
    light.dltType = D3DLIGHT_DIRECTIONAL;
    light.dcvDiffuse.a = 255.0f;
    light.dcvAmbient.a = 255.0f;
    light.dvDirection.x = -dir->x;
    light.dvDirection.y = -dir->y;
    light.dvDirection.z = -dir->z;
    light.dcvDiffuse.r = diffuse->x;
    light.dcvDiffuse.g = diffuse->y;
    light.dcvDiffuse.b = diffuse->z;
    light.dcvAmbient.r = ambient->x;
    light.dcvAmbient.g = ambient->y;
    light.dcvAmbient.b = ambient->z;
    legacyDevice->SetLight(0, &light);
    legacyDevice->LightEnable(0, TRUE);
}

tlvertex3d* CRenderer::BorrowVerts(unsigned int vertCount) {
    size_t oldSize = m_vertBuffer.size();
    m_vertBuffer.resize(oldSize + vertCount);
    return &m_vertBuffer[oldSize];
}

RPFace* CRenderer::BorrowNullRP() {
    if (m_rpNullFaceListIter == m_rpNullFaceList.end()) {
        m_rpNullFaceList.push_back({});
        m_rpNullFaceListIter = m_rpNullFaceList.begin();
        // Move to the newly created element
        m_rpNullFaceListIter = prev(m_rpNullFaceList.end());
        return &(*m_rpNullFaceListIter++);
    }
    return &(*m_rpNullFaceListIter++);
}

RPQuadFace* CRenderer::BorrowQuadRP() {
    if (m_rpQuadFaceListIter == m_rpQuadFaceList.end()) {
        m_rpQuadFaceList.push_back({});
        m_rpQuadFaceListIter = prev(m_rpQuadFaceList.end());
        return &(*m_rpQuadFaceListIter++);
    }
    return &(*m_rpQuadFaceListIter++);
}

RPLmQuadFace* CRenderer::BorrowLmQuadRP() {
    if (m_rpLmQuadFaceListIter == m_rpLmQuadFaceList.end()) {
        m_rpLmQuadFaceList.push_back({});
        m_rpLmQuadFaceListIter = prev(m_rpLmQuadFaceList.end());
        return &(*m_rpLmQuadFaceListIter++);
    }
    return &(*m_rpLmQuadFaceListIter++);
}

void RPFace::DrawPri(RPFace* face, IRenderDevice& renderDevice) {
    if (face->indices && face->numIndices > 0) {
        renderDevice.DrawIndexedPrimitive(face->primType, D3DFVF_TLVERTEX, face->verts, face->numVerts, face->indices, face->numIndices, 0);
    } else {
        renderDevice.DrawPrimitive(face->primType, D3DFVF_TLVERTEX, face->verts, face->numVerts, 0);
    }
}

void RPLmFace::DrawPri(RPLmFace* face, IRenderDevice& renderDevice) {
    if (face->indices && face->numIndices > 0) {
        renderDevice.DrawIndexedPrimitive(face->primType, kLmFvf, face->lmverts, face->numVerts, face->indices, face->numIndices, 0);
    } else {
        renderDevice.DrawPrimitive(face->primType, kLmFvf, face->lmverts, face->numVerts, 0);
    }
}

void RPRaw::DrawPri(RPRaw* face, IRenderDevice& renderDevice) {
    if (face->indices && face->numIndices > 0) {
        renderDevice.DrawIndexedPrimitive(face->primType, D3DFVF_TLVERTEX, face->verts, face->numVerts, face->indices, face->numIndices, 0);
    } else {
        renderDevice.DrawPrimitive(face->primType, D3DFVF_TLVERTEX, face->verts, face->numVerts, 0);
    }
}
