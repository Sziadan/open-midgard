#include "Audio.h"

#include "AudioBackend.h"
#include "core/File.h"
#include "core/AssetReadAhead.h"
#include "DebugLog.h"
#include <chrono>

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdlib>
#include <cstring>
#include <sstream>

namespace {

constexpr int kMaxVolume = 127;

int ClampMilesVolume(int value)
{
    return (std::max)(0, (std::min)(kMaxVolume, value));
}

float ClampUnit(float value)
{
    return (std::max)(0.0f, (std::min)(1.0f, value));
}

std::unique_ptr<IAudioBackend> CreateDefaultAudioBackend()
{
#if RO_ENABLE_MILES_AUDIO
    return CreateMilesAudioBackend();
#else
    return CreateMiniaudioAudioBackend();
#endif
}

} // namespace

CAudio::CAudio()
    : m_soundVolume(1.0f)
    , m_bgmVolume(kMaxVolume)
    , m_bgmPaused(false)
{
}

CAudio::~CAudio()
{
    Shutdown();
}

CAudio* CAudio::GetInstance()
{
    static CAudio instance;
    return &instance;
}

bool CAudio::Init()
{
    if (!m_backend) {
        m_backend = CreateDefaultAudioBackend();
    }
    return m_backend && m_backend->Init();
}

void CAudio::Shutdown()
{
    if (!m_backend) {
        return;
    }

    m_backend->Shutdown();
    m_backend.reset();
    m_bgmPath.clear();
}

bool CAudio::SoundEffectsMuted()
{
    static const bool muted = [] {
        const char* value = std::getenv("OPEN_MIDGARD_MUTE_SOUND_EFFECTS");
        return value ? std::strcmp(value, "1") == 0
                     : std::getenv("RO_HEAL_PREVIEW_OUT") != nullptr;
    }();
    return muted;
}

bool CAudio::PlaySound(const char* fName, float vol)
{
    if (SoundEffectsMuted() || !fName || !*fName || !g_soundMode || !g_isSoundOn) {
        return false;
    }

    const float clampedVolume = ClampUnit(vol * m_soundVolume);
    if (clampedVolume <= 0.0f || !Init()) {
        return false;
    }

    return m_backend->PlayWave(fName, clampedVolume);
}

bool CAudio::PlaySound3D(const char* fName, const vector3d& soundPos, const vector3d& listenerPos,
    int volumeMaxDist, int volumeMinDist, float vol)
{
    return ::PlayWave(fName, soundPos.x - listenerPos.x, soundPos.y - listenerPos.y,
        soundPos.z - listenerPos.z, volumeMaxDist, volumeMinDist, vol);
}

void CAudio::PlayBGM(const char* fName)
{
    if (!fName || !*fName || !Init()) {
        return;
    }

    const std::string normalizedPath = NormalizeAudioPath(fName);
    if (normalizedPath.empty()) {
        return;
    }

    if (m_backend->PlayBGM(normalizedPath.c_str(), m_bgmVolume, m_bgmPaused)) {
        m_bgmPath = m_backend->GetCurrentBgmPath();
    }
}

void CAudio::StopBGM()
{
    if (m_backend) {
        m_backend->StopBGM();
    }
    m_bgmPath.clear();
}

void CAudio::StopAllSounds()
{
    if (m_backend) {
        m_backend->StopAllSounds();
    }
}

void CAudio::SetVolume(float vol)
{
    m_soundVolume = ClampUnit(vol);
}

float CAudio::GetVolume() const
{
    return m_soundVolume;
}

void CAudio::SetBgmVolume(int vol)
{
    m_bgmVolume = ClampMilesVolume(vol);
    if (m_backend) {
        m_backend->SetBgmVolume(m_bgmVolume);
    }
}

int CAudio::GetBgmVolume() const
{
    return m_bgmVolume;
}

void CAudio::SetBgmPaused(bool paused)
{
    m_bgmPaused = paused;
    if (m_backend) {
        m_backend->SetBgmPaused(paused);
    }
}

bool CAudio::IsBgmPaused() const
{
    return m_bgmPaused;
}

void CAudio::ToggleSourceBgm(const char* selectedFile)
{
    const std::string requested=selectedFile?selectedFile:"";
    m_bgmPaused=!m_bgmPaused;
    // Original /bgm closes the stream and reopens the selected map track on ON.
    // A track preloaded while muted must not turn this into a resume operation.
    StopBGM();
    if(!m_bgmPaused)PlayBGM(requested.c_str());
}

const std::string& CAudio::GetCurrentBgmPath() const
{
    return m_bgmPath;
}

std::string CAudio::CanonicalizeMapName(const char* rswName)
{
    std::string name = rswName ? rswName : "";
    for (char& ch : name) {
        if (ch == '/') {
            ch = '\\';
        }
        ch = static_cast<char>(std::tolower(static_cast<unsigned char>(ch)));
    }
    return name;
}

std::string CAudio::NormalizeAudioPath(const char* path)
{
    std::string normalized = path ? path : "";
    for (char& ch : normalized) {
        if (ch == '/') {
            ch = '\\';
        }
    }
    return normalized;
}

bool CAudio::EnsureMapBgmTableLoaded()
{
    if (!m_mapBgmTable.empty()) {
        return true;
    }

    int size = 0;
    unsigned char* bytes = g_fileMgr.GetData("data\\mp3nametable.txt", &size);
    if (!bytes || size <= 0) {
        delete[] bytes;
        return false;
    }

    std::string content(reinterpret_cast<const char*>(bytes), static_cast<size_t>(size));
    delete[] bytes;

    std::istringstream stream(content);
    std::string line;
    while (std::getline(stream, line)) {
        if (!line.empty() && line.back() == '\r') {
            line.pop_back();
        }
        if (line.empty()) {
            continue;
        }

        const size_t firstHash = line.find('#');
        if (firstHash == std::string::npos) {
            continue;
        }
        const size_t secondHash = line.find('#', firstHash + 1u);
        if (secondHash == std::string::npos || secondHash <= firstHash + 1u) {
            continue;
        }

        MapBgmEntry entry{};
        entry.rswName = CanonicalizeMapName(line.substr(0, firstHash).c_str());
        entry.bgmPath = NormalizeAudioPath(line.substr(firstHash + 1u, secondHash - firstHash - 1u).c_str());
        if (!entry.rswName.empty() && !entry.bgmPath.empty()) {
            m_mapBgmTable.push_back(entry);
        }
    }

    return !m_mapBgmTable.empty();
}

std::string CAudio::ResolveMapBgmPath(const char* rswName)
{
    const std::string canonical = CanonicalizeMapName(rswName);
    if (canonical.empty()) {
        return "bgm\\01.mp3";
    }

    EnsureMapBgmTableLoaded();
    for (const MapBgmEntry& entry : m_mapBgmTable) {
        if (entry.rswName == canonical) {
            return entry.bgmPath;
        }
    }
    return "bgm\\01.mp3";
}

CWave::CWave() : m_fileImage(nullptr), m_isDecompress(0), m_fileSize(0) {}
CWave::~CWave() { Reset(); }

void CAudio::PrefetchMotionWaves(const std::vector<std::string>& events)
{
    if (!g_soundMode || !g_isSoundOn || SoundEffectsMuted()) return;
    constexpr const char* prefix = "data\\wav\\";
    for (const auto& event : events) {
        if (event.size() < 4 || event.compare(event.size()-4, 4, ".wav") != 0) continue;
        const auto path = event.rfind(prefix, 0) == 0 ? event : prefix + event;
        if (path.size() < 260 && !g_resMgr.IsLoaded(path.c_str()))
            AssetReadAhead::prefetchWave(path);
    }
}

bool CWave::Load(const char* fName)
{
    Reset();
    if (!fName) return false;
    const auto start = std::chrono::steady_clock::now();
    int size = 0;
    auto bytes = AssetReadAhead::takeWave(fName, size);
    const bool ready = bool(bytes);
    if (!bytes) bytes.reset(g_fileMgr.GetData(fName, &size));
    if (DebugLogEnabled(DebugLogPerformance))
        DbgAlways("[WaveLoadPerf] path='%s' staged=%d bytes=%d elapsed=%.3fms\n", fName,
            int(ready), size, std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now()-start).count());
    if (!bytes || size <= 0) return false;
    storage = std::move(bytes);
    m_fileImage = storage.get();
    m_fileSize = size;
    return true;
}

CRes* CWave::Clone() { return new CWave(); }
void CWave::Reset()
{
    storage.reset();
    m_fileImage = nullptr;
    m_fileSize = 0;
}
