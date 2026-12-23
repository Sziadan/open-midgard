//===========================================================================
// File.cpp  –  File and PAK resource management
// Clean C++17 rewrite.
//===========================================================================
#include "File.h"
#include "AssetReadAhead.h"
#include "WorkerPool.h"
#if RO_PLATFORM_WINDOWS
#include "LooseSpriteCache.h"
#endif
#include <zlib.h>
#include "GPak.h"
#include "Types.h"
#include <string.h>
#include <algorithm>
#include <chrono>
#include <climits>
#include <cstdio>
#include <filesystem>
#include <set>
#include <list>
#include <unordered_map>
#include "../DebugLog.h"

#if !RO_PLATFORM_WINDOWS
#include <optional>
#include <sys/mman.h>
#include <sys/stat.h>
#include <fcntl.h>
#include <unistd.h>
#include "MapDirectoryCache.h"
#endif

namespace {

std::string NormalizeLookupPath(const char* fileName)
{
    if (!fileName) {
        return {};
    }

    std::string normalized(fileName);
    std::replace(normalized.begin(), normalized.end(), '/', '\\');
    return normalized;
}

bool HasPreferredDiskExtension(const char* fileName)
{
    if (!fileName || !*fileName) {
        return false;
    }

    const char* dot = std::strrchr(fileName, '.');
    if (!dot) {
        return false;
    }

    char ext[8] = {};
    size_t index = 0;
    for (const char* cursor = dot + 1; *cursor && index + 1 < sizeof(ext); ++cursor, ++index) {
        const unsigned char value = static_cast<unsigned char>(*cursor);
        ext[index] = static_cast<char>(std::tolower(value));
    }
    ext[index] = '\0';

    return std::strcmp(ext, "spr") == 0
        || std::strcmp(ext, "act") == 0
        || std::strcmp(ext, "imf") == 0
        || std::strcmp(ext, "pal") == 0;
}

bool ShouldTraceDataSource(const char* fileName)
{
    return HasPreferredDiskExtension(fileName);
}

void LogDataSourceOnce(const char* fileName, const char* source, int size)
{
    if (!DebugLogEnabled(DebugLogInfo) || !ShouldTraceDataSource(fileName) || !fileName || !source) {
        return;
    }

    static std::set<std::string> logged;
    std::string key(fileName);
    key.push_back('|');
    key += source;
    if (!logged.insert(key).second) {
        return;
    }

    DbgLog("[FileMgr] data source=%s path='%s' size=%d\n", source, fileName, size);
}

bool ShouldReadDiskFirst(const char* fileName)
{
    return g_readFolderFirst != 0 || HasPreferredDiskExtension(fileName);
}

#if RO_PLATFORM_WINDOWS
bool FileExistsOnDisk(const char* fileName)
{
    if (!fileName || !*fileName) {
        return false;
    }

    const std::string normalized = NormalizeLookupPath(fileName);
    return GetFileAttributesA(normalized.c_str()) != INVALID_FILE_ATTRIBUTES;
}

unsigned char* ReadWholeFileOnDisk(const char* fileName, int* outSize, unsigned limit = ~0u)
{
    if (outSize) {
        *outSize = 0;
    }
    if (!fileName || !*fileName) {
        return nullptr;
    }

    const std::string normalized = NormalizeLookupPath(fileName);
    HANDLE hFile = CreateFileA(normalized.c_str(), GENERIC_READ, FILE_SHARE_READ,
        nullptr, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (hFile == INVALID_HANDLE_VALUE) {
        return nullptr;
    }

    const DWORD fileSize = GetFileSize(hFile, nullptr);
    if (fileSize == INVALID_FILE_SIZE || fileSize > limit) {
        CloseHandle(hFile);
        return nullptr;
    }

    // Validate on the same handle used by ReadFile. Keep all existing
    // path, sharing, size-limit and disk/archive precedence checks.
    ro::LooseSpriteCache::Stamp stamp{};
    const bool cacheable = ro::LooseSpriteCache::identify(normalized, hFile, fileSize, stamp);
    if (cacheable) {
        if (auto* copy = ro::LooseSpriteCache::instance().find(normalized, stamp)) {
            CloseHandle(hFile);
            if (outSize) *outSize = static_cast<int>(fileSize);
            return copy;
        }
    }
    unsigned char* buf = new unsigned char[static_cast<size_t>(fileSize) + 1];
    if (!buf) {
        CloseHandle(hFile);
        return nullptr;
    }

    DWORD bytesRead = 0;
    const BOOL ok = ReadFile(hFile, buf, fileSize, &bytesRead, nullptr);
    CloseHandle(hFile);
    if (!ok || bytesRead != fileSize) {
        delete[] buf;
        return nullptr;
    }

    buf[fileSize] = 0;
    if (cacheable) ro::LooseSpriteCache::instance().store(normalized, stamp, buf);
    if (outSize) {
        *outSize = static_cast<int>(fileSize);
    }
    return buf;
}
#endif

#if !RO_PLATFORM_WINDOWS
// Windows is case-insensitive, so on non-windows platforms we can operate under the same assumption but must deal with possible filename mismatches due to case
namespace fs = std::filesystem;
bool iequals(const std::string& a, const std::string& b) {
    return a.size() == b.size() &&
    std::equal(a.begin(), a.end(), b.begin(),
                [](char a, char b) {
                    return std::tolower(static_cast<unsigned char>(a)) == std::tolower(static_cast<unsigned char>(b));
                });
}

std::optional<fs::path> ResolveCaseInsensitive(const fs::path& relative, const fs::path& base = ".")
{
    fs::path current = base;
    for (const auto& part : relative) {
        if (auto* cache = ro::MapDirectoryCache::active()) {
            const auto match = cache->lookup(current, part);
            if (!match) return std::nullopt;
            current /= *match;
            continue;
        }
        if (!fs::exists(current) || !fs::is_directory(current)) {
            return std::nullopt;
        }
        bool found = false;
        for (const auto& entry : fs::directory_iterator(current)) {
            if (iequals(entry.path().filename().string(), part.string())) {
                current /= entry.path().filename();
                found = true;
                break;
            }
        }
        if (!found) {
            return std::nullopt;
        }
    }
    return current;
}

std::string NormalizePortablePath(const char* fileName)
{
    if (!fileName) {
        return {};
    }

    std::string normalized(fileName);
    std::replace(normalized.begin(), normalized.end(), '\\', '/');

    auto resolved = ResolveCaseInsensitive(std::filesystem::path(normalized.c_str()));

    return resolved.value_or("");
}

bool FileExistsPortable(const char* fileName)
{
    if (!fileName || !*fileName) {
        return false;
    }

    return !NormalizePortablePath(fileName).empty();
}

unsigned char* ReadWholeFilePortable(const char* fileName, int* outSize, unsigned limit = ~0u)
{
    if (outSize) {
        *outSize = 0;
    }
    if (!fileName || !*fileName) {
        return nullptr;
    }

    const std::string normalizedPath = NormalizePortablePath(fileName);
    FILE* file = std::fopen(normalizedPath.c_str(), "rb");
    if (!file) {
        return nullptr;
    }

    if (std::fseek(file, 0, SEEK_END) != 0) {
        std::fclose(file);
        return nullptr;
    }

    const long size = std::ftell(file);
    if (size < 0 || static_cast<unsigned long>(size) > limit || std::fseek(file, 0, SEEK_SET) != 0) {
        std::fclose(file);
        return nullptr;
    }

    unsigned char* buffer = new unsigned char[static_cast<size_t>(size) + 1];
    if (!buffer) {
        std::fclose(file);
        return nullptr;
    }

    const size_t bytesRead = std::fread(buffer, 1, static_cast<size_t>(size), file);
    std::fclose(file);
    if (bytesRead != static_cast<size_t>(size)) {
        delete[] buffer;
        return nullptr;
    }

    buffer[size] = 0;
    if (outSize) {
        *outSize = static_cast<int>(size);
    }
    return buffer;
}
#endif

bool FileExistsOnDiskPortable(const char* fileName)
{
#if RO_PLATFORM_WINDOWS
    return FileExistsOnDisk(fileName);
#else
    return FileExistsPortable(fileName);
#endif
}

unsigned char* ReadWholeFileOnDiskPortable(const char* fileName, int* outSize, unsigned limit = ~0u)
{
#if RO_PLATFORM_WINDOWS
    return ReadWholeFileOnDisk(fileName, outSize, limit);
#else
    return ReadWholeFilePortable(fileName, outSize, limit);
#endif
}

} // namespace

// ---------------------------------------------------------------------------
// CFileMgr
// ---------------------------------------------------------------------------
CFileMgr::CFileMgr() = default;

CFileMgr::~CFileMgr()
{
    for (auto& [memFile, pak] : m_pakList)
    {
        delete memFile;
        delete pak;
    }
    m_pakList.clear();
}

void CFileMgr::AddPak(const char* pakName)
{
    DbgLog("[AddPak] Trying to open: %s\n", pakName ? pakName : "(null)");

    auto* pak     = new CGPak();
    auto* memFile = new CMemMapFile();

    if (!memFile->open(pakName))
    {
        DbgError("[AddPak] FAIL: CMemMapFile::open failed for '%s' (last error: %lu)\n",
               pakName, GetLastError());
        delete pak;
        delete memFile;
        return;
    }
    DbgLog("[AddPak] memFile opened OK (size: %llu bytes)\n", static_cast<unsigned long long>(memFile->size()));

    if (!pak->Open(memFile))
    {
        DbgError("[AddPak] FAIL: CGPak::Open failed for '%s'\n", pakName);
        delete pak;
        delete memFile;
        return;
    }
    DbgLog("[AddPak] SUCCESS: '%s' loaded into pak list\n", pakName);

    m_pakList.emplace_front(memFile, pak);
    const auto path = NormalizeLookupPath(pakName);
    const auto name = path.substr(path.find_last_of('\\') + 1);
    if (name == "data.grf") m_baseArchive = pak;
}

std::vector<unsigned char> CFileMgr::ReadModernBaseTable(const char* fileName)
{
    PakPack entry{};
    if (!m_baseArchive || m_baseArchive->Version() < 0x300 ||
        !m_baseArchive->GetInfo(CHash(fileName), &entry) ||
        !entry.m_size || entry.m_size > 8u * 1024 * 1024) return {};
    std::vector<unsigned char> bytes(entry.m_size);
    if (!m_baseArchive->GetData(entry, bytes.data())) return {};
    return bytes;
}

bool CFileMgr::IsDataExist(const char* fileName)
{
    if (ShouldReadDiskFirst(fileName) && FileExistsOnDiskPortable(fileName)) {
        return true;
    }

    CHash key(fileName);
    for (const auto& [memFile, pak] : m_pakList)
    {
        if (pak->GetInfo(key, nullptr))
            return true;
    }

#if RO_PLATFORM_WINDOWS
    if (!ShouldReadDiskFirst(fileName) && FileExistsOnDiskPortable(fileName))
        return true;
#else
    if (!ShouldReadDiskFirst(fileName) && FileExistsOnDiskPortable(fileName))
        return true;
#endif

    return false;
}

bool CFileMgr::IsExist(const char* fileName)
{
    return IsDataExist(fileName);
}

AssetReadAhead* AssetReadAhead::owner(const char* path)
{
    for (auto* batch = current; batch; batch = batch->previous)
        if (!batch->pending.empty() && batch->pending.count(path)) return batch;
    return nullptr;
}

namespace {
struct SpriteReadStats {
    const char* category;
    unsigned queued = 0, full = 0, ready = 0, waited = 0, retry = 0, direct = 0;
};

SpriteReadStats* ProfileSpriteFile(const char* path)
{
    constexpr char npc[] = "data\\sprite\\NPC\\";
    constexpr char item[] = "data\\sprite\\\xBE\xC6\xC0\xCC\xC5\xDB\\";
    if (!path || !DebugLogEnabled(DebugLogPerformance)) return nullptr;
    constexpr char monster[] = "data\\sprite\\\xB8\xF3\xBD\xBA\xC5\xCD\\";
    constexpr char effect[] = "data\\sprite\\\xC0\xCC\xC6\xD1\xC6\xAE\\";
    static thread_local SpriteReadStats npcs{"NPC"}, items{"item"}, monsters{"monster"}, effects{"effect"};
    if (std::strncmp(path, npc, sizeof(npc) - 1) == 0) return &npcs;
    if (std::strncmp(path, item, sizeof(item) - 1) == 0) return &items;
    if (std::strncmp(path, monster, sizeof(monster) - 1) == 0) return &monsters;
    if (std::strncmp(path, effect, sizeof(effect) - 1) == 0) return &effects;
    return nullptr;
}
}

thread_local AssetReadAhead::MapReads AssetReadAhead::visuals;
static thread_local std::chrono::steady_clock::time_point visualReadStart;

AssetReadAhead::MapReads& AssetReadAhead::visualReads()
{
    if (!visuals.jobs.empty() && std::chrono::steady_clock::now() - visualReadStart >=
        std::chrono::milliseconds(250)) resetVisualReads();
    return visuals;
}

void AssetReadAhead::resetVisualReads()
{
    visuals.clear();
}

void AssetReadAhead::warmSmallNpcActions()
{
    // Isolated spawn packets give the normal pair reader almost no lead
    // time. Warm only the OS file cache. Never retain speculative bytes
    // or change disk/archive precedence, timestamps or the resource manager.
    static bool started = false;
    if (started || !ShouldReadDiskFirst("data\\sprite\\NPC\\probe.act")) return;
    started = true;
    auto& pool = ro::WorkerPool::fileReads();
    if (pool.concurrency() < 3) return;
    auto task = pool.trySubmit([] {
        std::error_code ec;
#if RO_PLATFORM_WINDOWS
        const auto directory = std::filesystem::absolute(L"data\\sprite\\NPC", ec);
        if (ec || GetDriveTypeW(directory.root_path().c_str()) != DRIVE_FIXED) return;
#else
        const auto npc = ResolveCaseInsensitive("data/sprite/NPC");
        if (!npc || !std::filesystem::is_directory(*npc, ec)) return;
        const auto directory = *npc;
#endif
        const auto until = std::chrono::steady_clock::now() + std::chrono::seconds(3);
#if RO_PLATFORM_WINDOWS
        if (!SetThreadPriority(GetCurrentThread(), THREAD_MODE_BACKGROUND_BEGIN)) return;
        struct Restore {
            ~Restore() { SetThreadPriority(GetCurrentThread(), THREAD_MODE_BACKGROUND_END); }
        } restore;
#endif
        unsigned char bytes[16384];
        auto warm = [&](const char* extension, size_t limit, size_t remaining) {
            std::error_code error;
            std::filesystem::directory_iterator it(directory, error), end;
            for (unsigned scanned = 0; remaining && !error && it != end && scanned < 2048 &&
                 std::chrono::steady_clock::now() < until; ++scanned, it.increment(error)) {
                const auto& path = it->path();
#if RO_PLATFORM_WINDOWS
                if (_wcsicmp(path.extension().c_str(), std::filesystem::path(extension).c_str()) != 0) continue;
                const auto attr = GetFileAttributesW(path.c_str());
                if (attr & (FILE_ATTRIBUTE_DIRECTORY | FILE_ATTRIBUTE_REPARSE_POINT | FILE_ATTRIBUTE_OFFLINE)) continue;
#else
                if (!iequals(path.extension().string(), extension)
                    || !std::filesystem::is_regular_file(it->symlink_status(error))) continue;
#endif
                std::error_code sizeError;
                const auto size = it->file_size(sizeError);
                if (sizeError || !size || size > limit || size > remaining) continue;
#if RO_PLATFORM_WINDOWS
                const HANDLE file = CreateFileW(path.c_str(), GENERIC_READ,
                    FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, nullptr, OPEN_EXISTING,
                    FILE_ATTRIBUTE_NORMAL, nullptr);
                if (file == INVALID_HANDLE_VALUE) continue;
                DWORD read = 0;
                ReadFile(file, bytes, static_cast<DWORD>(size), &read, nullptr);
                CloseHandle(file);
                remaining -= read;
#else
                if (auto* file = std::fopen(path.c_str(), "rb")) {
                    remaining -= std::fread(bytes, 1, size, file);
                    std::fclose(file);
                }
#endif
            }
        };
        // Give ACT files first use of the shared time budget.
        warm(".act", 8192, 1u << 20);
        if (std::chrono::steady_clock::now() < until)
            warm(".spr", sizeof(bytes), 4u << 20);
    });
    // If every reader is busy, try once the demand queue is idle.
    started = task.valid();
}

void AssetReadAhead::requestLooseFile(const char* path, bool delayedVisual)
{
    if (!current || !path || !*path || !ShouldReadDiskFirst(path) || owner(path)) return;
    auto* target = current;
    if (delayedVisual) {
        for (auto* batch = current; batch; batch = batch->previous) {
            if (batch->retained == &visuals) {
                target = batch;
                if (target->pending.empty()) visualReadStart = std::chrono::steady_clock::now();
                break;
            }
        }
    }
    if (target->pending.size() >= target->maxPending) {
        if (auto* stats = ProfileSpriteFile(path)) ++stats->full;
        return;
    }
    target->requestDisk(path);
    if (auto* stats = ProfileSpriteFile(path)) ++stats->queued;
}

namespace {
// An archive mapping is short lived. Keep owned bytes and compare the
// complete compressed payload before bypassing zlib. Disk overrides,
// encryption and failed reads always follow the normal resolution path.
class GroundReadCache {
    struct Entry {
        std::string path;
        std::vector<unsigned char> compressed, decoded;
        size_t cost() const { return compressed.size() + decoded.size(); }
    };
    std::list<Entry> recent;
    std::unordered_map<std::string, std::list<Entry>::iterator> index;
    size_t used = 0;
    static constexpr size_t budget = 32u << 20;

    void remove(std::list<Entry>::iterator it) {
        used -= it->cost();
        index.erase(it->path);
        recent.erase(it);
    }
public:
    bool contains(const std::string& path) const { return index.count(path) != 0; }
    std::unique_ptr<unsigned char[]> lookup(const std::string& path, const unsigned char* raw,
                                          size_t bytes, size_t decodedSize) {
        auto found = index.find(path);
        if (found == index.end()) return {};
        auto it = found->second;
        if (it->decoded.size() != decodedSize || it->compressed.size() != bytes ||
            std::memcmp(it->compressed.data(), raw, bytes)) return {};
        recent.splice(recent.begin(), recent, it);
        auto copy = std::make_unique<unsigned char[]>(decodedSize + 1);
        std::memcpy(copy.get(), it->decoded.data(), decodedSize);
        return copy;
    }
    void insert(const char* path, std::vector<unsigned char> compressed,
                const unsigned char* decoded, size_t length) {
        const size_t bytes = compressed.size() + length;
        if (bytes > budget) return;
        auto found = index.find(path);
        if (found != index.end()) remove(found->second);
        while (used + bytes > budget || recent.size() >= 512) remove(std::prev(recent.end()));
        recent.push_front({path, std::move(compressed), {decoded, decoded + length}});
        index.emplace(path, recent.begin());
        used += bytes;
    }
};
thread_local GroundReadCache groundReads;
}

thread_local AssetReadAhead::MapReads AssetReadAhead::waves;

void AssetReadAhead::clearWaves()
{
    // Only owned archive jobs. Abandoning a packaged-task future never waits.
    waves.jobs.clear();
}

void AssetReadAhead::prefetchWave(const std::string& path)
{
    if (waves.jobs.count(path) || waves.jobs.size() >= 16) return;
    AssetReadAhead batch(waves);
    batch.maxPending = 16;
    batch.request(path, 512u << 10, false, true);
}

std::unique_ptr<unsigned char[]> AssetReadAhead::takeWave(const char* path, int& size)
{
    auto it = waves.jobs.find(path);
    if (it == waves.jobs.end()) return {};
    auto job = std::move(it->second);
    waves.jobs.erase(it);
    if (job.wait_for(std::chrono::seconds(0)) != std::future_status::ready ||
        (ShouldReadDiskFirst(path) && FileExistsOnDiskPortable(path))) return {};
    try {
        auto result = job.get();
        size = result.size;
        return std::move(result.data);
    } catch (...) {
        return {}; // Normal resource loading remains authoritative.
    }
}

void AssetReadAhead::request(const std::string& path, unsigned limit, bool groundSample,
                             bool speculativeArchive)
{
    if (path.empty() || pending.size() >= maxPending || owner(path.c_str())) return;
    const char* name = path.c_str();
    if (!ShouldReadDiskFirst(name) || !FileExistsOnDiskPortable(name)) {
        const CHash key(name);
        for (auto& [file, pak] : g_fileMgr.m_pakList) {
            PakPack pack{};
            if (!pak->GetInfo(key, &pack)) continue;
            // Keep encrypted entries on the existing path. The mapping can
            // move on the very next read, so never pass it to a worker.
            if (pack.m_type != 1 || !pack.m_size || pack.m_size > limit ||
                !pack.m_compressSize || pack.m_compressSize > pack.m_dataSize ||
                pack.m_dataSize > limit || pack.m_Offset > file->size() - 46 ||
                pack.m_dataSize > file->size() - 46 - pack.m_Offset) return;
            using Clock = std::chrono::steady_clock;
            const auto start = Clock::now();
            const auto elapsed = [](auto from, auto to) {
                return std::chrono::duration<double, std::milli>(to - from).count();
            };
            Result staged;
            std::vector<unsigned char> bytes;
#if RO_PLATFORM_WINDOWS
            // A duplicate section handle survives remaps and archive closure.
            // Keep the shared view for existing ground cache probes. Even a
            // tiny cold model or bitmap can fault in a new archive page.
            std::shared_ptr<void> section;
            u32 alignment = 0;
            const auto dot = path.rfind('.');
            const auto ext = dot == std::string::npos ? "" : name + dot;
            const bool mapAsset = !_stricmp(ext, ".bmp") || !_stricmp(ext, ".rsm") || !_stricmp(ext, ".rsm2") ||
                                  !_stricmp(ext, ".gat") || !_stricmp(ext, ".rsw") || !_stricmp(ext, ".gnd");
            if (speculativeArchive || (groundSample ? !groundReads.contains(path)
                                                   : mapAsset || pack.m_dataSize >= (64u << 10))) {
                auto* archive = dynamic_cast<CMemMapFile*>(file);
                HANDLE handle = nullptr;
                if (archive && archive->m_dwAllocationGranularity &&
                    DuplicateHandle(GetCurrentProcess(), archive->m_hFileMap, GetCurrentProcess(),
                                    &handle, 0, FALSE, DUPLICATE_SAME_ACCESS)) {
                    section.reset(handle, CloseHandle);
                    alignment = archive->m_dwAllocationGranularity;
                    staged.workerView = true;
                    staged.mapMs = elapsed(start, Clock::now());
                }
            }
#endif
            if (speculativeArchive && !staged.workerView) return;
            if (!staged.workerView) {
                const auto* raw = file->read(pack.m_Offset + 46, pack.m_dataSize);
                if (!raw) return;
                const auto mapped = Clock::now();
                staged.mapMs = elapsed(start, mapped);
                if (groundSample) {
                    staged.data = groundReads.lookup(path, raw, pack.m_compressSize, pack.m_size);
                    staged.probeMs = elapsed(mapped, Clock::now());
                    if (staged.data) {
                        staged.size = int(pack.m_size);
                        staged.source = "grf";
                        staged.groundHit = true;
                        std::promise<Result> ready;
                        pending.emplace(path, ready.get_future());
                        ready.set_value(std::move(staged));
                        return;
                    }
                }
                const auto copying = Clock::now();
                bytes.assign(raw, raw + pack.m_compressSize);
                staged.copyMs = elapsed(copying, Clock::now());
            }
            auto& pool = ro::WorkerPool::archiveReads();
            const auto queued = Clock::now();
            auto load = [=, bytes = std::move(bytes), result = std::move(staged)]() mutable {
                const auto running = Clock::now();
                result.queuedMs = elapsed(queued, running);
                const unsigned char* input = bytes.data();
#if RO_PLATFORM_WINDOWS
                std::unique_ptr<void, decltype(&UnmapViewOfFile)> view(nullptr, UnmapViewOfFile);
                if (section) {
                    const u64 offset = pack.m_Offset + 46;
                    const u32 delta = static_cast<u32>(offset % alignment);
                    const u64 aligned = offset - delta;
                    view.reset(MapViewOfFile(section.get(), FILE_MAP_READ,
                                             static_cast<DWORD>(aligned >> 32), static_cast<DWORD>(aligned),
                                             size_t(delta) + pack.m_compressSize));
                    if (!view) return Result{}; // ordinary synchronous retry
                    input = static_cast<const unsigned char*>(view.get()) + delta;
                    result.mapMs += elapsed(running, Clock::now());
                }
#endif
                const auto inflating = Clock::now();
                uLongf length = pack.m_size;
                result.data.reset(new unsigned char[length + 1]);
                if (uncompress(result.data.get(), &length, input, pack.m_compressSize) != Z_OK ||
                    length != pack.m_size) return Result{};
                result.readMs = elapsed(inflating, Clock::now());
                if (groundSample) {
                    if (result.workerView) result.groundSource.assign(input, input + pack.m_compressSize);
                    else result.groundSource = std::move(bytes);
                }
                result.data[length] = 0;
                result.size = static_cast<int>(length);
                result.source = "grf";
                return std::move(result);
            };
            auto job = speculativeArchive ? pool.trySubmit(std::move(load), 3) : pool.submit(std::move(load));
            if (job.valid()) pending.emplace(path, std::move(job));
            return;
        }
    }
    if (!speculativeArchive) requestDisk(path, limit);
}

void AssetReadAhead::requestDisk(const std::string& path, unsigned limit)
{
    using Clock = std::chrono::steady_clock;
    pending.emplace(path, ro::WorkerPool::fileReads().submit([path, limit, queued = Clock::now()] {
        const auto start = Clock::now();
        Result result;
        result.data.reset(ReadWholeFileOnDiskPortable(path.c_str(), &result.size, limit));
        result.queuedMs = std::chrono::duration<double, std::milli>(start - queued).count();
        result.readMs = std::chrono::duration<double, std::milli>(Clock::now() - start).count();
        return result;
    }));
}

AssetReadAhead::Result AssetReadAhead::take(const char* path)
{
    // A nested sprite batch can consume a read scheduled by the spawn packet.
    auto* batch = owner(path);
    if (!batch) return {};
    auto it = batch->pending.find(path);
    auto job = std::move(it->second);
    batch->pending.erase(it);
    auto* profile = ProfileSpriteFile(path);
    if (profile) {
        if (job.wait_for(std::chrono::seconds(0)) == std::future_status::ready) ++profile->ready;
        else ++profile->waited;
    }
    try {
        const auto waiting = std::chrono::steady_clock::now();
        auto result = job.get();
        const double waitMs = std::chrono::duration<double, std::milli>(
            std::chrono::steady_clock::now() - waiting).count();
        if (result.data && !result.groundSource.empty())
            groundReads.insert(path, std::move(result.groundSource), result.data.get(), result.size);
        if (profile && !result.data) ++profile->retry;
        if (DebugLogEnabled(DebugLogPerformance)) {
            if (result.source[0] == 'g') {
                struct ArchiveStats {
                    unsigned reads = 0, hits = 0, views = 0;
                    double map = 0, probe = 0;
                    double copy = 0, queue = 0, inflate = 0, wait = 0;
                };
                static thread_local ArchiveStats totals;
                ++totals.reads;
                totals.hits += result.groundHit;
                totals.views += result.workerView;
                totals.map += result.mapMs;
                totals.probe += result.probeMs;
                totals.copy += result.copyMs;
                totals.queue += result.queuedMs;
                totals.inflate += result.readMs;
                totals.wait += waitMs;
                if (totals.reads == 1 || totals.reads % 64 == 0)
                    DbgAlways("[GrfReadPerf] requests=%u groundHits=%u copy=%.3fms queue=%.3fms inflate=%.3fms wait=%.3fms views=%u map=%.3fms probe=%.3fms\n",
                        totals.reads, totals.hits, totals.copy, totals.queue, totals.inflate, totals.wait,
                        totals.views, totals.map, totals.probe);
            }
            if (waitMs >= 2 || result.readMs >= 8 || result.queuedMs >= 8 || result.copyMs + result.mapMs + result.probeMs >= 2)
                DbgAlways("[AssetWaitPerf] path='%s' source=%s queued=%.3fms read=%.3fms wait=%.3fms bytes=%d copy=%.3fms workerView=%d map=%.3fms probe=%.3fms\n",
                    path, result.source, result.queuedMs, result.readMs, waitMs, result.size, result.copyMs,
                    int(result.workerView), result.mapMs, result.probeMs);
            struct Stats { unsigned disk = 0, grf = 0, retry = 0; };
            static thread_local Stats stats;
            if (!result.data) ++stats.retry;
            else if (result.source[0] == 'g') ++stats.grf;
            else ++stats.disk;
            const auto count = stats.disk + stats.grf + stats.retry;
            if (count == 1 || count % 64 == 0) {
                DbgLog("[ViewPerfHiRes] readAhead disk=%u grf=%u retry=%u\n",
                    stats.disk, stats.grf, stats.retry);
            }
        }
        return result;
    } catch (...) {
        if (profile) ++profile->retry;
        return {}; // Retry through normal synchronous resolution.
    }
}

unsigned char* CFileMgr::GetData(const char* fileName, int* outSize)
{
    using Clock = std::chrono::steady_clock;
    auto* profile = this == &g_fileMgr ? ProfileSpriteFile(fileName) : nullptr;
    const auto start = profile ? Clock::now() : Clock::time_point{};
    const auto report = [&](const char* route) {
        const double ms = std::chrono::duration<double, std::milli>(Clock::now() - start).count();
        const auto& n = *profile;
        DbgLog("[ViewPerfHiRes] %s read path='%s' route=%s elapsed=%.3fms queued=%u full=%u ready=%u waited=%u retry=%u direct=%u\n",
            n.category, fileName, route, ms, n.queued, n.full, n.ready, n.waited, n.retry, n.direct);
    };
    const unsigned retries = profile ? profile->retry : 0;
    if (AssetReadAhead::current && this == &g_fileMgr && fileName) {
        auto result = AssetReadAhead::take(fileName);
        if (result.data) {
            if (outSize) *outSize = result.size;
            if (profile) report("staged");
            LogDataSourceOnce(fileName, result.source, result.size);
            return result.data.release();
        }
    }
    if (ShouldReadDiskFirst(fileName)) {
        unsigned char* buf = ReadWholeFileOnDiskPortable(fileName, outSize);
        if (profile) {
            if (retries == profile->retry) ++profile->direct;
            report(retries == profile->retry ? "direct" : "retry");
        }
        if (buf) {
            LogDataSourceOnce(fileName, "disk", outSize ? *outSize : 0);
            return buf;
        }
    }

    CHash key(fileName);
    for (auto& [memFile, pak] : m_pakList)
    {
        PakPack pack{};
        if (!pak->GetInfo(key, &pack))
            continue;

        if (pack.m_size > INT_MAX) continue;
        if (outSize) *outSize = (int)pack.m_size;
        unsigned char* buf = new unsigned char[pack.m_size + 1];
        if (!buf) continue;

        if (pak->GetData(pack, buf))
        {
            buf[pack.m_size] = 0;
            LogDataSourceOnce(fileName, "grf", static_cast<int>(pack.m_size));
            return buf;
        }
        delete[] buf;
    }

#if RO_PLATFORM_WINDOWS
    if (!ShouldReadDiskFirst(fileName)) {
        if (unsigned char* buf = ReadWholeFileOnDiskPortable(fileName, outSize)) {
            LogDataSourceOnce(fileName, "disk", outSize ? *outSize : 0);
            return buf;
        }
    }
#else
    if (!ShouldReadDiskFirst(fileName)) {
        if (unsigned char* buf = ReadWholeFileOnDiskPortable(fileName, outSize)) {
            LogDataSourceOnce(fileName, "disk", outSize ? *outSize : 0);
            return buf;
        }
    }
#endif

    return nullptr;
}

void CFileMgr::CollectDataNamesByExtension(const char* ext, std::vector<std::string>& out)
{
    for (const auto& [memFile, pak] : m_pakList)
    {
        (void)memFile;
        if (pak) {
            pak->CollectFileNamesByExtension(ext, out);
        }
    }
}

// ---------------------------------------------------------------------------
// CFile
// ---------------------------------------------------------------------------
CFile::CFile() = default;

CFile::~CFile()
{
    Close();
}

bool CFile::Open(const char* fileName, int mode)
{
    Close();
    if (!fileName) return false;
    std::strncpy(m_fileName, fileName, 127);

    if (mode & modeWrite)
    {
#if RO_PLATFORM_WINDOWS
        m_hFile = CreateFileA(fileName, GENERIC_WRITE, FILE_SHARE_READ,
                              nullptr, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
        if (m_hFile == INVALID_HANDLE_VALUE) return false;
        m_size = GetFileSize(m_hFile, nullptr);
#else
        m_hFile = std::fopen(fileName, "wb");
        if (!m_hFile) return false;
        m_size = 0;
#endif
        return true;
    }

    int dataSize = 0;
    unsigned char* data = g_fileMgr.GetData(fileName, &dataSize);
    if (!data) return false;

    m_buf = (char*)data;
    m_size = (u32)dataSize;
    m_cursor = 0;
    return true;
}

bool CFile::Read(void* buffer, u32 count)
{
    if (m_hFile)
    {
#if RO_PLATFORM_WINDOWS
        DWORD bytesRead = 0;
        return ReadFile(m_hFile, buffer, (DWORD)count, &bytesRead, nullptr) != FALSE;
#else
        return std::fread(buffer, 1, count, static_cast<FILE*>(m_hFile)) == count;
#endif
    }
    if (!m_buf) return false;
    if (m_cursor + count > m_size) return false;

    std::memcpy(buffer, m_buf + m_cursor, count);
    m_cursor += count;
    return true;
}

bool CFile::Write(const void* buffer, u32 count)
{
    if (!m_hFile) return false;
#if RO_PLATFORM_WINDOWS
    DWORD written = 0;
    return WriteFile(m_hFile, buffer, (DWORD)count, &written, nullptr) != FALSE;
#else
    const size_t written = std::fwrite(buffer, 1, count, static_cast<FILE*>(m_hFile));
    m_size += static_cast<u32>(written);
    return written == count;
#endif
}

bool CFile::Seek(int offset, int origin)
{
    if (m_hFile)
    {
#if RO_PLATFORM_WINDOWS
        LARGE_INTEGER move{};
        move.QuadPart = static_cast<LONGLONG>(offset);
        return SetFilePointerEx(m_hFile, move, nullptr, static_cast<DWORD>(origin)) != FALSE;
#else
        return std::fseek(static_cast<FILE*>(m_hFile), offset, origin) == 0;
#endif
    }
    if (!m_buf) return false;

    u32 newPos;
    switch (origin)
    {
    case 0: newPos = (u32)offset; break;
    case 1: newPos = m_cursor + (u32)offset; break;
    case 2: newPos = m_size + (u32)offset; break;
    default: return false;
    }
    if (newPos > m_size) return false;
    m_cursor = newPos;
    return true;
}

void CFile::Close()
{
    if (m_hFile)
    {
#if RO_PLATFORM_WINDOWS
        CloseHandle(m_hFile);
#else
        std::fclose(static_cast<FILE*>(m_hFile));
#endif
        m_hFile = nullptr;
    }
    if (m_buf)
    {
        delete[] m_buf;
        m_buf = nullptr;
    }
    m_size   = 0;
    m_cursor = 0;
}

int CFile::Tell() { return (int)m_cursor; }
int CFile::Size() { return (int)m_size; }

// ---------------------------------------------------------------------------
// CMemMapFile
// ---------------------------------------------------------------------------
CMemMapFile::CMemMapFile()
{
#if RO_PLATFORM_WINDOWS
    SYSTEM_INFO si;
    GetSystemInfo(&si);
    m_dwAllocationGranularity = si.dwAllocationGranularity;
#else
    m_dwAllocationGranularity = 4096;
#endif
    m_hFile = nullptr;
    m_hFileMap = nullptr;
    m_pFile = nullptr;
    m_dwFileSize = 0;
    m_dwOpenOffset = 0;
    m_dwOpenSize = 0;
    m_dwFileMappingSize = 4 * 1024 * 1024;
}

CMemMapFile::~CMemMapFile()
{
    close();
}

u64 CMemMapFile::size()
{
    return m_dwFileSize;
}

const u8* CMemMapFile::read(u64 offset, u64 len)
{
    if (!m_pFile || offset > m_dwFileSize || len > m_dwFileSize - offset) return nullptr;
#if RO_PLATFORM_WINDOWS
    if (offset < m_dwOpenOffset || (offset + len) > (m_dwOpenOffset + m_dwOpenSize))
    {
        const u64 aligned = offset - offset % m_dwAllocationGranularity;
        // A terrain request can exceed the nominal 4 MiB sliding window.
        const u64 required = offset - aligned + len;
        const u64 viewSize = (std::min)(m_dwFileSize - aligned, (std::max<u64>)(m_dwFileMappingSize, required));
        if (viewSize > SIZE_MAX) return nullptr;
        const auto* view = static_cast<const u8*>(MapViewOfFile(m_hFileMap, FILE_MAP_READ,
            static_cast<DWORD>(aligned >> 32), static_cast<DWORD>(aligned), static_cast<size_t>(viewSize)));
        if (!view) return nullptr;
        UnmapViewOfFile(m_pFile);
        m_pFile = view;

        m_dwOpenOffset = aligned;
        m_dwOpenSize   = viewSize;
    }
#endif
    return m_pFile + (offset - m_dwOpenOffset);
}

bool CMemMapFile::open(const char* fileName)
{
    close();
#if RO_PLATFORM_WINDOWS
    m_hFile = CreateFileA(fileName, GENERIC_READ, FILE_SHARE_READ,
                          nullptr, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (m_hFile == INVALID_HANDLE_VALUE) {
        m_hFile = nullptr;
        return false;
    }
    LARGE_INTEGER size{};
    if (!GetFileSizeEx(m_hFile, &size) || size.QuadPart <= 0) {
        close();
        return false;
    }
    m_dwFileSize = static_cast<u64>(size.QuadPart);
    m_hFileMap = CreateFileMappingA(m_hFile, nullptr, PAGE_READONLY, 0, 0, nullptr);
    if (!m_hFileMap)
    {
        close();
        return false;
    }

    const auto viewSize = (std::min<u64>)(m_dwFileSize, m_dwFileMappingSize);
    m_pFile = static_cast<const u8*>(
        MapViewOfFile(m_hFileMap, FILE_MAP_READ, 0, 0, viewSize));

    if (!m_pFile)
    {
        close();
        return false;
    }
    m_dwOpenOffset = 0;
    m_dwOpenSize = viewSize;
    return true;
#else
    // Map the archive on demand rather than loading several GiB into a vector.
    const auto path = NormalizePortablePath(fileName);
    const int fd = ::open(path.c_str(), O_RDONLY);
    if (fd < 0) return false;
    struct stat info{};
    if (fstat(fd, &info) != 0 || info.st_size <= 0 || static_cast<u64>(info.st_size) > SIZE_MAX) {
        ::close(fd);
        return false;
    }
    void* view = mmap(nullptr, static_cast<size_t>(info.st_size), PROT_READ, MAP_PRIVATE, fd, 0);
    ::close(fd);
    if (view == MAP_FAILED) return false;
    m_pFile = static_cast<const u8*>(view);
    m_dwFileSize = static_cast<u64>(info.st_size);
    return true;
#endif
}

void CMemMapFile::close()
{
#if RO_PLATFORM_WINDOWS
    if (m_pFile)    { UnmapViewOfFile(m_pFile); m_pFile = nullptr; }
    if (m_hFileMap) { CloseHandle(m_hFileMap);  m_hFileMap = nullptr; }
    if (m_hFile)
    {
        CloseHandle(m_hFile);
        m_hFile = nullptr;
    }
#else
    if (m_pFile) munmap(const_cast<u8*>(m_pFile), static_cast<size_t>(m_dwFileSize));
    m_pFile = nullptr;
#endif
    m_dwOpenOffset = m_dwOpenSize = 0;
    m_dwFileSize = 0;
}
