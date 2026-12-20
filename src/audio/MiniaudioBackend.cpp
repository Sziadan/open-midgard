#include "AudioBackend.h"

#include "Audio.h"
#include "WaveMath.h"
#include "core/File.h"
#include "DebugLog.h"
#include <chrono>
#include <cstring>

#if defined(_MSC_VER)
#pragma warning(push)
#pragma warning(disable: 4244)
#endif
#define MINIAUDIO_IMPLEMENTATION
#include "third_party/miniaudio.h"
#if defined(_MSC_VER)
#pragma warning(pop)
#endif

#include <algorithm>
#include <memory>
#include <string>
#include <vector>

namespace {

constexpr int kMaxVolume = 127;

int ClampMilesVolume(int value)
{
    return (std::max)(0, (std::min)(kMaxVolume, value));
}

float MilesVolumeToUnit(int value)
{
    return static_cast<float>(ClampMilesVolume(value)) / static_cast<float>(kMaxVolume);
}

struct MiniaudioOneShot {
    std::shared_ptr<unsigned char[]> source;
    ma_decoder decoder{};
    ma_sound sound{};
    bool reusable = false;
    bool decoderInitialized = false;
    bool soundInitialized = false;
};

void CleanupOneShot(MiniaudioOneShot* instance)
{
    if (!instance) {
        return;
    }

    if (instance->soundInitialized) {
        ma_sound_uninit(&instance->sound);
        instance->soundInitialized = false;
    }

    if (instance->decoderInitialized) {
        ma_decoder_uninit(&instance->decoder);
        instance->decoderInitialized = false;
    }
}

class MiniaudioAudioBackend final : public IAudioBackend {
public:
    MiniaudioAudioBackend() = default;
    ~MiniaudioAudioBackend() override
    {
        Shutdown();
    }

    bool Init() override
    {
        if (m_initialized) {
            return true;
        }

        // Retry on a later playback request without probing devices on every effect.
        if (std::chrono::steady_clock::now() < m_retryAfter) return false;
        ma_engine_config engineConfig = ma_engine_config_init();
        const ma_result result = ma_engine_init(&engineConfig, &m_engine);
        if (result != MA_SUCCESS) {
            m_retryAfter = std::chrono::steady_clock::now() + std::chrono::seconds(5);
            return false;
        }

        m_initialized = true;
        return true;
    }

    void Shutdown() override
    {
        m_retryAfter = {};
        StopAllSounds();
        StopBGM();

        if (m_initialized) {
            ma_engine_uninit(&m_engine);
            m_initialized = false;
        }
    }

    // No Miles 3D provider is open in this backend. Use the original
    // no-provider branch instead of substituting a different rolloff curve.
    bool Has3DProvider() const override { return false; }

    bool PlayWave3D(const char* fName, float x, float y, float z,
        int, int, float volume) override
    {
        const int attenuated = ro::audio::DigitalWaveVolume(x, y, z, 250, 40,
            static_cast<int>(volume * 127.0f), 1.0f);
        return PlayWave(fName, static_cast<float>(attenuated) / 127.0f);
    }

    bool PlayWave(const char* fName, float volume) override
    {
        if (!fName || !*fName || volume <= 0.0f || !Init()) {
            return false;
        }

        return PlayLoadedWave(fName, volume, g_resMgr.GetAs<CWave>(fName));
    }

    bool PlayLoadedWave(const char* name, float volume, CWave* wave) override
    {
        if (volume <= 0.0f) return false;
        if (!wave || !wave->m_fileImage || wave->m_fileSize <= 0) {
            return false;
        }

        using Clock = std::chrono::steady_clock;
        const auto start = Clock::now();
        TrimFinishedSounds();
        const auto trimmed = Clock::now();
        // Reuse only a detached PCM WAV decoder for this exact live buffer.
        // Overlapping voices always keep independent decoders and sounds.
        std::unique_ptr<MiniaudioOneShot> instance;
        for (auto it = m_idle.begin(); it != m_idle.end(); ++it) {
            if ((*it)->source.get() != wave->m_fileImage) continue;
            instance = std::move(*it);
            m_idle.erase(it);
            if (ma_decoder_seek_to_pcm_frame(&instance->decoder, 0) != MA_SUCCESS) {
                CleanupOneShot(instance.get());
                instance.reset();
            }
            break;
        }
        const bool reused = bool(instance);
        if (!instance) {
            instance = std::make_unique<MiniaudioOneShot>();
            instance->source = wave->storage;
            ma_decoder_config decoderConfig = ma_decoder_config_init_default();
            if (ma_decoder_init_memory(wave->m_fileImage, static_cast<size_t>(wave->m_fileSize),
                                       &decoderConfig, &instance->decoder) != MA_SUCCESS) return false;
            instance->decoderInitialized = true;
            const auto* data = wave->m_fileImage;
            instance->reusable = wave->m_fileSize >= 44 && wave->m_fileSize <= (512 << 10) &&
                !std::memcmp(data, "RIFF", 4) && !std::memcmp(data + 8, "WAVEfmt ", 8) &&
                data[20] == 1 && data[21] == 0;
        }
        const auto decoded = Clock::now();

        if (ma_sound_init_from_data_source(
                &m_engine,
                &instance->decoder,
                MA_SOUND_FLAG_NO_SPATIALIZATION,
                nullptr,
                &instance->sound) != MA_SUCCESS) {
            CleanupOneShot(instance.get());
            return false;
        }
        instance->soundInitialized = true;

        ma_sound_set_volume(&instance->sound, volume);
        if (ma_sound_start(&instance->sound) != MA_SUCCESS) {
            CleanupOneShot(instance.get());
            return false;
        }

        m_activeSounds.push_back(std::move(instance));
        if (DebugLogEnabled(DebugLogPerformance)) {
            const auto end = Clock::now();
            const auto ms = [](auto d) { return std::chrono::duration<double, std::milli>(d).count(); };
            static unsigned calls = 0, hits = 0;
            hits += reused;
            if (++calls % 64 == 1 || ms(end - start) >= 0.5)
                DbgAlways("[WavePlaybackPerf] name='%s' calls=%u reused=%u trim=%.3fms decoder=%.3fms playback=%.3fms\n",
                          name, calls, hits, ms(trimmed-start), ms(decoded-trimmed), ms(end-decoded));
        }
        return true;
    }

    bool PlayBGM(const char* normalizedPath, int volume, bool paused) override
    {
        if (!normalizedPath || !*normalizedPath || !Init()) {
            return false;
        }

        const std::string requestedPath = normalizedPath;
        if (m_bgmSoundInitialized && requestedPath == m_bgmPath) {
            SetBgmVolume(volume);
            SetBgmPaused(paused);
            return true;
        }

        std::unique_ptr<unsigned char[]> bgmBytes;
        int bgmSize = 0;
        if (!LoadFileBytes(requestedPath.c_str(), &bgmBytes, &bgmSize)) {
            return false;
        }

        StopBGM();

        m_bgmData = std::move(bgmBytes);
        m_bgmDataSize = bgmSize;

        ma_decoder_config decoderConfig = ma_decoder_config_init_default();
        if (ma_decoder_init_memory(
                m_bgmData.get(),
                static_cast<size_t>(m_bgmDataSize),
                &decoderConfig,
                &m_bgmDecoder) != MA_SUCCESS) {
            ClearBgmState();
            return false;
        }
        m_bgmDecoderInitialized = true;

        if (ma_sound_init_from_data_source(
                &m_engine,
                &m_bgmDecoder,
                0,
                nullptr,
                &m_bgmSound) != MA_SUCCESS) {
            StopBGM();
            return false;
        }
        m_bgmSoundInitialized = true;
        m_bgmPath = requestedPath;
        ma_sound_set_looping(&m_bgmSound, MA_TRUE);

        SetBgmVolume(volume);
        m_bgmPaused = paused;
        if (!paused && ma_sound_start(&m_bgmSound) != MA_SUCCESS) {
            StopBGM();
            return false;
        }

        return true;
    }

    void StopBGM() override
    {
        if (m_bgmSoundInitialized) {
            ma_sound_stop(&m_bgmSound);
            ma_sound_uninit(&m_bgmSound);
            m_bgmSoundInitialized = false;
        }

        if (m_bgmDecoderInitialized) {
            ma_decoder_uninit(&m_bgmDecoder);
            m_bgmDecoderInitialized = false;
        }

        ClearBgmState();
    }

    void StopAllSounds() override
    {
        for (const std::unique_ptr<MiniaudioOneShot>& instance : m_activeSounds) {
            CleanupOneShot(instance.get());
        }
        m_activeSounds.clear();
        for (auto& instance : m_idle) CleanupOneShot(instance.get());
        m_idle.clear();
    }

    void SetBgmVolume(int volume) override
    {
        m_bgmVolume = ClampMilesVolume(volume);
        if (m_bgmSoundInitialized) {
            ma_sound_set_volume(&m_bgmSound, MilesVolumeToUnit(m_bgmVolume));
        }
    }

    void SetBgmPaused(bool paused) override
    {
        m_bgmPaused = paused;
        if (!m_bgmSoundInitialized) {
            return;
        }

        if (paused) {
            if (ma_sound_is_playing(&m_bgmSound)) {
                ma_sound_stop(&m_bgmSound);
            }
            return;
        }

        if (!ma_sound_is_playing(&m_bgmSound)) {
            ma_sound_start(&m_bgmSound);
        }
    }

    const std::string& GetCurrentBgmPath() const override
    {
        return m_bgmPath;
    }

private:
    bool LoadFileBytes(const char* path, std::unique_ptr<unsigned char[]>* outBytes, int* outSize)
    {
        if (!path || !*path || !outBytes || !outSize) {
            return false;
        }

        int size = 0;
        unsigned char* bytes = g_fileMgr.GetData(path, &size);
        if (!bytes || size <= 0) {
            delete[] bytes;
            return false;
        }

        outBytes->reset(bytes);
        *outSize = size;
        return true;
    }

    void TrimFinishedSounds()
    {
        for (auto& instance : m_activeSounds) {
            if (ma_sound_is_playing(&instance->sound)) continue;
            if (instance->reusable && instance->source && ma_sound_at_end(&instance->sound)) {
                ma_sound_uninit(&instance->sound);
                instance->soundInitialized = false;
                if (m_idle.size() == 16) {
                    CleanupOneShot(m_idle.front().get());
                    m_idle.erase(m_idle.begin());
                }
                m_idle.push_back(std::move(instance));
            } else {
                CleanupOneShot(instance.get());
                instance.reset();
            }
        }
        m_activeSounds.erase(std::remove(m_activeSounds.begin(), m_activeSounds.end(), nullptr),
                             m_activeSounds.end());
    }

    void ClearBgmState()
    {
        m_bgmData.reset();
        m_bgmDataSize = 0;
        m_bgmPaused = false;
        m_bgmPath.clear();
    }

    std::chrono::steady_clock::time_point m_retryAfter{};
    ma_engine m_engine{};
    bool m_initialized = false;
    std::vector<std::unique_ptr<MiniaudioOneShot>> m_activeSounds, m_idle;

    ma_decoder m_bgmDecoder{};
    ma_sound m_bgmSound{};
    bool m_bgmDecoderInitialized = false;
    bool m_bgmSoundInitialized = false;
    std::unique_ptr<unsigned char[]> m_bgmData;
    int m_bgmDataSize = 0;
    int m_bgmVolume = kMaxVolume;
    bool m_bgmPaused = false;
    std::string m_bgmPath;
};

} // namespace

std::unique_ptr<IAudioBackend> CreateMiniaudioAudioBackend()
{
    return std::make_unique<MiniaudioAudioBackend>();
}
