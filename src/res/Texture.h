#pragma once

#include "render3d/Dx7Compat.h"
#include <vector>

enum PixelFormat {
    PF_DEFAULT = 0,
    PF_A1R5G5B5 = 1,
    PF_R5G6B5 = 2,
    PF_A4R4G4B4 = 3,
    PF_A8R8G8B8 = 4,
    PF_BUMP = 5
};

class CSurface {
public:
    CSurface(unsigned int w = 0, unsigned int h = 0);
    CSurface(unsigned int w, unsigned int h, IDirectDrawSurface7* pSurface);
    virtual ~CSurface();

    bool Create(unsigned int w, unsigned int h);
    virtual void ClearSurface(RECT* rect, unsigned int color);
    virtual void DrawSurface(int x, int y, int w, int h, unsigned int color);
    virtual void DrawSurfaceStretch(int x, int y, int w, int h);
    virtual void Update(int x, int y, int w, int h, unsigned int* data, bool skipColorKey, int lPitch);
    bool HasSoftwarePixels() const { return !m_softwarePixels.empty() && m_w > 0 && m_h > 0; }
    const unsigned int* GetSoftwarePixels() const { return m_softwarePixels.empty() ? nullptr : m_softwarePixels.data(); }

public:
    IDirectDrawSurface7* m_pddsSurface;
    unsigned int m_w, m_h;
    std::vector<unsigned int> m_softwarePixels;
};

class CTexture : public CSurface {
public:
    // One bit per source texel for CPU-side sprite/map visibility tests.
    void SetCoverageMask(const unsigned int* pixels, int width, int height, unsigned threshold);
    bool CoversUV(float u, float v) const;
    std::vector<unsigned int> m_coverageMask;
    int m_maskWidth = 0, m_maskHeight = 0;
    CTexture(unsigned int w = 0, unsigned int h = 0, PixelFormat pf = PF_DEFAULT);
    CTexture(unsigned int w, unsigned int h, PixelFormat pf, IDirectDrawSurface7* pSurface);
    virtual ~CTexture();

    bool Create(unsigned int w, unsigned int h, PixelFormat pf, bool allowUpscale = true, unsigned int minUpscaleFactor = 1u);
    bool CreateBump(unsigned int w, unsigned int h, bool allowUpscale = true, unsigned int minUpscaleFactor = 1u);
    bool CreateBump(unsigned int w, unsigned int h, IDirectDrawSurface7* pSurface, bool allowUpscale = true, unsigned int minUpscaleFactor = 1u);
    
    void SetUVAdjust(unsigned int w, unsigned int h);
    void UpdateMipmap(RECT* rect);
    bool CopyTexture(CTexture* src, int sx, int sy, int sw, int sh, int dx, int dy, int dw, int dh);
    
    int Lock();
    int Unlock();

    virtual void ClearSurface(RECT* rect, unsigned int color) override;
    virtual void DrawSurface(int x, int y, int w, int h, unsigned int color) override;
    virtual void DrawSurfaceStretch(int x, int y, int w, int h) override;
    virtual void Update(int x, int y, int w, int h, unsigned int* data, bool skipColorKey, int lPitch) override;
    void UpdateSprite(int x, int y, int w, int h, struct SprImg& img, unsigned int* pal);

public:
    PixelFormat m_pf;
    int m_lockCnt;
    unsigned int m_timeStamp;
    char m_texName[128];
    unsigned int m_updateWidth, m_updateHeight;
    unsigned int m_surfaceUpdateWidth, m_surfaceUpdateHeight;
    unsigned int m_upscaleFactor;
    bool m_cachedBillboard = false;
    bool m_mapSurface = false;
    IUnknown* m_backendTextureObject;
    IUnknown* m_backendTextureView;
    IUnknown* m_backendTextureUpload;

    static float m_uOffset;
    static float m_vOffset;
};

class CSurfaceWallpaper : public CSurface {
public:
    CSurfaceWallpaper(unsigned int w = 0, unsigned int h = 0);
    virtual ~CSurfaceWallpaper();
    virtual void Update(int x, int y, int w, int h, unsigned int* data, bool skipColorKey, int lPitch) override;
};
