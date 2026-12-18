#pragma once
#include "Types.h"
#include "res/Res.h"
#include <memory>
#include <string>
#include <map>
#include <vector>

//===========================================================================
// Miles Sound System SDK Structures (stubs based on decompiler)
//===========================================================================

struct _AILSOUNDINFO {
    int format;
    const void* data_ptr;
    unsigned int data_len;
    unsigned int rate;
    int bits;
    int channels;
    unsigned int samples;
    unsigned int block_size;
    const void* initial_ptr;
};

// Standard Miles handles (void* or u32)
typedef void* HDIGDRIVER;
typedef void* HSAMPLE;
typedef void* HSEQUENCE;

//===========================================================================
// Ragnarok Online Audio Classes
//===========================================================================

struct PLAY_WAVE_INFO {
    std::string wavName;
    unsigned int nAID;
    unsigned int term;
    unsigned int endTick;
    vector3d pos;
    float volumeFactor;
    int volumeMaxDist;
    int volumeMinDist;
};

class CWave : public CRes {
public:
    // Voices can outlive a resource eviction. Each has an independent cursor.
    std::shared_ptr<unsigned char[]> storage;
    unsigned char* m_fileImage;
    int m_isDecompress;
    int m_fileSize;

    CWave();
    virtual ~CWave();
    virtual bool Load(const char* fName) override;
    virtual CRes* Clone() override;
    virtual void Reset() override;
};

class IAudioBackend;

// Ref/Wave.cpp:289. Coordinates are relative to the player.
bool PlayWave(const char* name, float x, float y, float z,
    int volumeMaxDist = 250, int volumeMinDist = 40, float vFactor = 1.0f);

// CAudio is the high-level audio manager used by the client.
class CAudio {
public:
    CAudio();
    ~CAudio();

    struct MapBgmEntry {
        std::string rswName;
        std::string bgmPath;
    };

    static CAudio* GetInstance();
    static void PrefetchMotionWaves(const std::vector<std::string>& events);
    bool Init();
    void Shutdown();
    bool PlaySound(const char* fName, float vol = 1.0f);
    bool PlayWaveRelative(const char* fName, float x, float y, float z,
        int volumeMaxDist, int volumeMinDist, float vFactor);
    bool PlaySound3D(const char* fName, const vector3d& soundPos, const vector3d& listenerPos,
        int volumeMaxDist = 250, int volumeMinDist = 40, float vol = 1.0f);
    void PlayBGM(const char* fName);
    void StopBGM();
    void StopAllSounds();
    void SetVolume(float vol);
    float GetVolume() const;
    void SetBgmVolume(int vol);
    int GetBgmVolume() const;
    void SetBgmPaused(bool paused);
    bool IsBgmPaused() const;
    void ToggleSourceBgm(const char* selectedFile);
    const std::string& GetCurrentBgmPath() const;
    std::string ResolveMapBgmPath(const char* rswName);

private:
    static bool SoundEffectsMuted();
    bool EnsureMapBgmTableLoaded();
    static std::string CanonicalizeMapName(const char* rswName);
    static std::string NormalizeAudioPath(const char* path);

    float m_soundVolume;
    int m_bgmVolume;
    bool m_bgmPaused;
    std::string m_bgmPath;
    std::vector<MapBgmEntry> m_mapBgmTable;
    std::unique_ptr<IAudioBackend> m_backend;
};
