#pragma once

#include <algorithm>
#include "MapPixelTypes.h"
#include <condition_variable>
#include <chrono>
#include <atomic>
#include <deque>
#include <thread>
#include <lz4.h>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <list>
#include <memory>
#include <mutex>
#include <shared_mutex>
#include <unordered_map>
#include <vector>
#ifdef _WIN32
#include <share.h>
#include <io.h>
#else
#include <cerrno>
#include <sys/file.h>
#include <unistd.h>
#endif

namespace ro::maptex {
// Both caches use exact source pixels. The hash selects a candidate only.
// Bump the revision for changes to masking, color-key conversion or scaling.
struct Key {
    uint32_t revision = 1, width, height, scale, algorithm, masked;
    // Distinct formats use separate revisions and a separate terrain store.
    // Samples key on the exact byte count, even for the final partial word.
    static constexpr uint32_t sample = 0x10001, lightmap = 0x20001;
    bool valid() const {
        if (revision == sample)
            return width && width <= (1u << 20) && !height && !scale && !algorithm && !masked;
        if (revision == lightmap)
            return width == 256 && height == 256 && scale == 2 && !algorithm && !masked;
        return revision == 1 && scale >= 2 && scale <= 4 && width && height &&
            width <= 512 / scale && height <= 512 / scale && masked <= 1 && algorithm <= 1;
    }
    size_t input() const { return revision == sample ? (size_t(width) + 3) / 4 : size_t(width) * height; }
    size_t output() const { return revision == sample ? 1 : input() * scale * scale; }
};
static_assert(sizeof(Key) == 24 && sizeof(unsigned int) == 4);

inline uint64_t digest(const void* ptr, size_t size, uint64_t h = 14695981039346656037ull)
{
    const auto* p = static_cast<const unsigned char*>(ptr);
    while (size >= 8) {
        uint64_t word;
        std::memcpy(&word, p, 8);
        h = (h ^ word) * 1099511628211ull;
        p += 8;
        size -= 8;
    }
    while (size--) h = (h ^ *p++) * 1099511628211ull;
    return h;
}

// Bounded append-only generations. No per-texture file opens, directory
// sweep or deletion of unrelated files. A second client uses RAM only.
class Cache {
    struct Record {
        Key key;
        uint64_t id, checksum;
        uint32_t stored = 0, reserved = 0;
        size_t raw() const { return 4 * (key.input() + key.output()); }
        size_t bytes() const { return sizeof(Record) + stored; }
    };
    struct File {
        std::FILE* fp = nullptr;
        size_t size = 0, startupEnd = 0, startupCount = 0;
        uint64_t generation = 0;
        unsigned hits = 0;
        std::unordered_map<uint64_t, long> offsets;
        ~File() { if (fp) std::fclose(fp); }
    };
    struct Entry {
        uint64_t id;
        Key key;
        Pixels source;
        Result result;
    };
    std::vector<File> files;
    size_t active = 0;
    std::atomic<bool> writable{false};
    size_t used = 0;
    const size_t diskLimit, ramLimit;
    std::list<Entry> recent;
    std::unordered_map<uint64_t, std::list<Entry>::iterator> byId;
    std::mutex mutex;
    static constexpr uint64_t oldMagic = 0x315845544d524fULL;
    static constexpr uint64_t magic = 0x325845544d524fULL;
    using Bytes = std::vector<unsigned char>;
    struct Job {
        Record record;
        Pixels source;
        Result pixels;
        Bytes packed;
        bool early = false;
        uint64_t promotionTarget = 0;
    };
    // Queue operations must not wait behind disk writes. Only file
    // positions, record offsets and generation statistics need fileMutex.
    std::mutex queueMutex;
    // Linux positional reads do not share the FILE cursor. Keep the index
    // and segment contents stable until each complete record is copied.
#if defined(__linux__)
    using FileMutex = std::shared_timed_mutex;
    using ReadLock = std::shared_lock<FileMutex>;
#else
    using FileMutex = std::timed_mutex;
    using ReadLock = std::unique_lock<FileMutex>;
#endif
    FileMutex fileMutex;
    std::mutex scoreMutex;
    std::condition_variable ready;
    std::deque<Job> pending;
    std::vector<std::thread> writers;
    bool stopping = false, opening = false;
    using Clock = std::chrono::steady_clock;
    const Clock::time_point started = Clock::now();
    double indexMs = 0;
    unsigned earlyComputes = 0, indexTimeouts = 0;
    size_t startupRecords = 0, startupBytes = 0;
    double slowestSegmentMs = 0;
    std::atomic<unsigned> restartHits{0}, diskHits{0};
    size_t queued = 0;
    uint64_t written = 0, packedBytes = 0, rawBytes = 0, skipped = 0, evicted = 0, promoted = 0;


    bool reset(File& f, uint64_t generation) {
        std::clearerr(f.fp);
        const uint64_t header[] = {magic, generation, 3 * sizeof(uint64_t)};
        if (std::fseek(f.fp, 0, SEEK_SET) || std::fwrite(header, sizeof(header), 1, f.fp) != 1) return false;
        f.generation = generation;
        f.hits = 0;
        f.startupEnd = 0;
        f.size = sizeof(header);
        f.offsets.clear();
        return true;
    }

    bool open(File& f, const std::filesystem::path& path) {
        if (std::filesystem::is_symlink(path)) return false;
#ifdef _WIN32
        f.fp = _wfsopen(path.c_str(), std::filesystem::exists(path) ? L"r+b" : L"w+b", _SH_DENYRW);
#else
        f.fp = std::fopen(path.c_str(), std::filesystem::exists(path) ? "r+b" : "w+b");
        // A quick relaunch may overlap the previous client's final writes.
        // Retry only on the background indexer. A concurrent client still
        // falls back to RAM and never reads a partially written segment.
        if (f.fp) {
            for (unsigned attempt = 0; flock(fileno(f.fp), LOCK_EX | LOCK_NB); ++attempt) {
                if (!opening || errno != EWOULDBLOCK || attempt >= 20) return false;
                std::this_thread::sleep_for(std::chrono::milliseconds(25));
            }
        }
#endif
        if (!f.fp || std::fseek(f.fp, 0, SEEK_END)) return false;
        const long length = std::ftell(f.fp);
        if (!length) return reset(f, 0);
        uint64_t header[3]{};
        if (length < 0 || std::fseek(f.fp, 0, SEEK_SET)
            || std::fread(header, sizeof(header), 1, f.fp) != 1) return false;
        if (header[0] != magic && header[0] != oldMagic) return false;
        // An older installation or a smaller configured budget may have
        // larger generations. Preserve the complete prefix of each file.
        const bool shrinking = size_t(length) > diskLimit;
        if (shrinking) {
#ifdef _WIN32
            if (_chsize_s(_fileno(f.fp), diskLimit)) return false;
#else
            if (ftruncate(fileno(f.fp), diskLimit)) return false;
#endif
        }
        if (header[0] == oldMagic) return reset(f, 0);
        if (header[2] < sizeof(header) || header[2] > size_t(length)) return reset(f, 0);
        header[2] = (std::min)(header[2], uint64_t(diskLimit));
        f.generation = header[1];
        f.size = sizeof(header);
        while (f.size < header[2] && f.offsets.size() < 65536) {
            Record r{};
            if (std::fseek(f.fp, long(f.size), SEEK_SET) || std::fread(&r, sizeof(r), 1, f.fp) != 1
                || !r.key.valid() || !r.stored || r.stored > r.raw() || r.bytes() > header[2] - f.size) break;
            f.offsets[r.id] = long(f.size);
            f.size += r.bytes();
        }
        if (shrinking) {
            const uint64_t end = f.size;
            if (std::fseek(f.fp, 16, SEEK_SET) || std::fwrite(&end, 8, 1, f.fp) != 1 || std::fflush(f.fp)) return false;
        }
        return true;
    }

    bool read(File& f, Job& job) {
        const auto it = f.offsets.find(job.record.id);
        if (it == f.offsets.end()) return false;
        Record record{};
#if defined(__linux__)
        off_t offset = it->second;
        auto readBytes = [&](void* dest, size_t remaining) {
            auto* p = static_cast<unsigned char*>(dest);
            while (remaining) {
                const ssize_t n = ::pread(fileno(f.fp), p, remaining, offset);
                if (n < 0 && errno == EINTR) continue;
                if (n <= 0) return false;
                p += n;
                remaining -= n;
                offset += n;
            }
            return true;
        };
#else
        if (std::fseek(f.fp, it->second, SEEK_SET)) return false;
        auto readBytes = [&](void* dest, size_t size) {
            return std::fread(dest, 1, size, f.fp) == size;
        };
#endif
        if (!readBytes(&record, sizeof(record))
            || record.id != job.record.id || std::memcmp(&record.key, &job.record.key, sizeof(Key))
            || !record.stored || record.stored > record.raw()) return false;
        job.packed.resize(record.stored);
        if (!readBytes(job.packed.data(), record.stored)) return false;
        job.record = record;
        return true;
    }

    static Result unpack(const Job& job, const Pixels& src) {
        const auto& r = job.record;
        const auto* data = job.packed.data();
        const auto valid = [&](const unsigned char* raw) {
            const size_t prefix = src.size() * sizeof(unsigned);
            return !std::memcmp(raw, src.data(), prefix)
                && digest(raw + prefix, r.key.output() * sizeof(unsigned), r.id) == r.checksum;
        };
        if (r.stored < r.raw()) {
            // Records are bounded by Key::valid(). Reuse one aligned decode
            // buffer per reader and copy only the verified result into the
            // shared cache. No scratch storage escapes this call.
            thread_local Pixels scratch;
            const size_t words = r.key.input() + r.key.output();
            if (scratch.size() < words) scratch.resize(words);
            const int size = LZ4_decompress_safe(reinterpret_cast<const char*>(data),
                reinterpret_cast<char*>(scratch.data()), int(r.stored), int(r.raw()));
            if (size != int(r.raw()) || !valid(reinterpret_cast<const unsigned char*>(scratch.data()))) return {};
            return std::make_shared<Pixels>(scratch.begin() + src.size(), scratch.begin() + words);
        }
        if (!valid(data)) return {};
        data += src.size() * sizeof(unsigned);
        auto pixels = std::make_shared<Pixels>(r.key.output());
        std::memcpy(pixels->data(), data, pixels->size()*4);
        return pixels;
    }

    static void pack(Job& job) {
        if (!job.packed.empty()) return; // already validated promotion
        auto& r = job.record;
        r.checksum = digest(job.pixels->data(), job.pixels->size()*4, r.id);
        Bytes raw(r.raw());
        std::memcpy(raw.data(), job.source.data(), job.source.size()*4);
        std::memcpy(raw.data()+job.source.size()*4, job.pixels->data(), job.pixels->size()*4);
        // A payload the size of the original is always stored verbatim.
        job.packed.resize(raw.size()-1);
        const int length = LZ4_compress_default(reinterpret_cast<const char*>(raw.data()),
            reinterpret_cast<char*>(job.packed.data()), int(raw.size()), int(job.packed.size()));
        if (length > 0)
            job.packed.resize(length);
        else
            job.packed.swap(raw);
        r.stored = static_cast<uint32_t>(job.packed.size());
    }

    size_t nextVictim() const {
        size_t victim = (active + 1) % files.size();
        const auto score = [&](const File& file) {
            if (file.offsets.empty()) return uint64_t(0);
            // One busy map can touch hundreds of records. A linear cap
            // made five hits indistinguishable from sixty. Give hotter
            // segments a bounded logarithmic bonus, halved hits on rotation.
            unsigned bonus = 0;
            for (unsigned hits = file.hits; hits; hits >>= 1) ++bonus;
            return file.generation + 1 + bonus;
        };
        for (size_t i = 0; i < files.size(); ++i)
            if (i != active && score(files[i]) < score(files[victim])) victim = i;
        return victim;
    }

    bool append(const Job& job) {
        const auto& record = job.record;
        if (record.bytes() + 24 > diskLimit) return true;
        // A hit must never trigger rotation or exhaust space for new maps.
        // Leave the second half of a generation for genuinely new entries.
        if (!job.pixels && (job.promotionTarget != files[active].generation ||
                            files[active].size + record.bytes() > diskLimit / 2 ||
                            files[active].offsets.size() >= 32768 ||
                            files[active].offsets.count(record.id))) return true;
        if (files[active].size + record.bytes() > diskLimit || files[active].offsets.size() >= 65536) {
            // Fill unused files first, then protect frequently reused
            // generations for a bounded number of rotations. Age hits so
            // a single busy map cannot permanently pin a segment.
            const size_t victim = nextVictim();
            for (auto& file : files) file.hits /= 2;
            evicted += files[victim].offsets.size();
            if (!reset(files[victim], files[active].generation + 1)) return false;
            active = victim;
        }
        auto& f = files[active];
        const uint64_t end = f.size + record.bytes();
        // Publish the logical end only after the complete payload. Stale
        // bytes past that point are ignored, including after rotation.
        if (std::fseek(f.fp, long(f.size), SEEK_SET) || std::fwrite(&record, sizeof(record), 1, f.fp) != 1
            || std::fwrite(job.packed.data(), 1, record.stored, f.fp) != record.stored
            || std::fseek(f.fp, 16, SEEK_SET) || std::fwrite(&end, 8, 1, f.fp) != 1 || std::fflush(f.fp)) return false;
        f.offsets[record.id] = long(f.size);
        f.size = end;
        ++written;
        rawBytes += record.raw();
        packedBytes += record.stored;
        if (!job.pixels) ++promoted;
        return true;
    }

    void writeLoop() {
        for (;;) {
            Job job;
            {
                std::unique_lock<std::mutex> lock(queueMutex);
                ready.wait(lock, [&]{ return !opening && (stopping || !pending.empty()); });
                if (pending.empty()) return;
                job = std::move(pending.front());
                pending.pop_front();
                queued -= job.record.raw();
                if (!writable) continue;
            }
            try {
                pack(job);
                std::lock_guard<FileMutex> lock(fileMutex);
                // A slow index scan may have overlapped the scale. Avoid
                // writing a duplicate of an entry already present on disk.
                if (job.early && std::any_of(files.begin(), files.end(), [&](const File& f) {
                        return f.offsets.count(job.record.id) != 0;
                    })) continue;
                if (writable && !append(job)) writable = false;
            } catch (...) {
                std::lock_guard<std::mutex> lock(queueMutex);
                ++skipped;
            }
        }
    }

    void store(Job job) {
        std::unique_lock<std::mutex> lock(queueMutex);
        if (!writable && !opening) return;
        if (writers.empty()) {
            pack(job);
            std::lock_guard<FileMutex> filesLock(fileMutex);
            if (!append(job)) writable = false;
            return;
        }
        // Never hold up a scene for persistence. Only drop optional writes.
        if (queued + job.record.raw() > (64u << 20) || pending.size() >= 512) {
            ++skipped;
            return;
        }
        pending.push_back(std::move(job));
        queued += pending.back().record.raw();
        lock.unlock();
        ready.notify_one();
    }

    void remember(uint64_t id, const Key& key, const Pixels& src, Result pixels) {
        const auto cost = (src.size() + pixels->size()) * 4;
        if (cost > ramLimit) return;
        auto found = byId.find(id);
        if (found != byId.end()) {
            const auto old = found->second;
            used -= (old->source.size() + old->result->size()) * 4;
            recent.erase(old);
            byId.erase(found);
        }
        while (!recent.empty() && (used + cost > ramLimit || recent.size() >= 512)) {
            const auto& old = recent.back();
            used -= (old.source.size() + old.result->size()) * 4;
            byId.erase(old.id);
            recent.pop_back();
        }
        recent.push_front({id,key,src,std::move(pixels)});
        byId.emplace(id, recent.begin());
        used += cost;
    }

    bool openFiles(const std::filesystem::path& directory) {
        try {
            if (std::filesystem::is_symlink(directory.parent_path()) ||
                std::filesystem::is_symlink(directory)) return false;
            std::filesystem::create_directories(directory);
            for (size_t i = 0; i < files.size(); ++i) {
                const auto name = std::string("map-") + char('a' + i) + ".bin";
                const auto before = Clock::now();
                if (!open(files[i], directory/name)) return false;
                const auto ms = std::chrono::duration<double, std::milli>(Clock::now()-before).count();
                slowestSegmentMs = (std::max)(slowestSegmentMs, ms);
                files[i].startupCount = files[i].offsets.size();
                startupRecords += files[i].startupCount;
                startupBytes += files[i].size;
                files[i].startupEnd = files[i].size;
                if (files[i].generation > files[active].generation) active = i;
            }
            return true;
        } catch (...) {
            return false; // Persistence is optional, including on read-only media.
        }
    }

public:
    explicit Cache(const std::filesystem::path& directory, size_t generationBytes = 256u << 20,
                   size_t memoryBytes = 32u << 20, bool async = false, size_t segments = 2)
        : files(std::clamp<size_t>(segments, 2, 8)), diskLimit(generationBytes), ramLimit(memoryBytes) {
        if (directory.empty() || diskLimit < 24) return;
        if (!async) {
            writable = openFiles(directory);
            return;
        }
        // Start indexing on a persistence worker. Publish file state only
        // after every segment is ready. Scale jobs share one startup deadline.
        writers.reserve(2);
        opening = true;
        try {
            writers.emplace_back([this, directory] {
                const bool ok = openFiles(directory);
                {
                    std::lock_guard<std::mutex> lock(queueMutex);
                    indexMs = std::chrono::duration<double, std::milli>(Clock::now()-started).count();
                    writable = ok;
                    opening = false;
                }
                ready.notify_all();
                writeLoop();
            });
            if (std::thread::hardware_concurrency() >= 6)
                writers.emplace_back([this]{ writeLoop(); });
        } catch (const std::system_error&) {
            if (writers.empty()) opening = false;
        }
    }

    unsigned previousRunHits() const { return restartHits.load(); }
    unsigned totalDiskHits() const { return diskHits.load(); }

    template<class Report>
    void reportIndex(Report report) {
        std::lock_guard<std::mutex> lock(queueMutex);
        report(opening, indexMs, earlyComputes);
    }

    ~Cache() { finishWrites(); }

    // Only at shutdown, after all map queues have joined their filter jobs.
    void finishWrites() {
        {
            std::lock_guard<std::mutex> lock(queueMutex);
            stopping = true;
        }
        ready.notify_all();
        for (auto& worker : writers) if (worker.joinable()) worker.join();
    }

    struct Retention {
        size_t initial = 0, surviving = 0, live = 0, initialBytes = 0, liveBytes = 0;
        unsigned indexTimeouts = 0, lockTimeouts = 0;
        double slowestSegmentMs = 0;
    };
    template<class Report>
    void reportRetention(Report emitStats) {
        Retention stats;
        {
            std::lock_guard<std::mutex> lock(queueMutex);
            if (opening || !writable) return;
            std::unique_lock<FileMutex> guard(fileMutex, std::try_to_lock);
            if (!guard) return;
            stats.initial = startupRecords;
            stats.initialBytes = startupBytes;
            stats.indexTimeouts = indexTimeouts;
            stats.lockTimeouts = earlyComputes - indexTimeouts;
            stats.slowestSegmentMs = slowestSegmentMs;
            for (const auto& file : files) {
                if (file.startupEnd) stats.surviving += file.startupCount;
                stats.live += file.offsets.size();
                stats.liveBytes += file.size;
            }
        }
        emitStats(stats);
    }

    template<class Report>
    void report(Report emitStats) {
        std::lock_guard<std::mutex> lock(queueMutex);
        std::unique_lock<FileMutex> filesLock(fileMutex, std::defer_lock);
        if (!filesLock.try_lock_for(std::chrono::milliseconds(1))) return;
        emitStats(writable.load(), written, rawBytes, packedBytes, queued, skipped, promoted, evicted);
    }

    template<class Compute>
    Result get(const Key& key, const Pixels& src, Hit& hit, Compute compute) {
        hit = Hit::Miss;
        if (!key.valid() || src.size() != key.input()) return compute();
        const auto id = digest(src.data(), src.size()*4, digest(&key, sizeof(key)));
        {
            std::lock_guard<std::mutex> lock(mutex);
            const auto it = byId.find(id);
            if (it != byId.end() && !std::memcmp(&it->second->key, &key, sizeof(key)) && it->second->source == src) {
                recent.splice(recent.begin(), recent, it->second);
                hit = Hit::Memory;
                return recent.front().result;
            }
        }
        Job job{{key,id,0}, {}, {}, {}};
        bool found = false, promote = false, fromStartup = false, enabled;
        {
            std::unique_lock<std::mutex> lock(queueMutex);
            if (opening)
                ready.wait_until(lock, started + std::chrono::milliseconds(12), [&]{ return !opening; });
            enabled = writable || opening;
            job.early = opening;
            if (opening) { ++earlyComputes; ++indexTimeouts; }
        }
        if (enabled && !job.early) {
            ReadLock lock(fileMutex, std::defer_lock);
            // Do the ordinary lossless scale if another request is stuck
            // in filesystem I/O. Queue its result for duplicate checking.
            if (!lock.try_lock_for(std::chrono::milliseconds(4))) {
                job.early = true;
                std::lock_guard<std::mutex> countLock(queueMutex);
                ++earlyComputes;
            } else if (writable) {
                // A promoted record can also exist in older segments. Credit
                // the newest copy and only rescue a segment still due to rotate
                // after this hit has raised its retention score.
                File* newest = nullptr;
                for (auto& file : files) {
                    if ((!newest || file.generation > newest->generation) && file.offsets.count(id))
                        newest = &file;
                }
                if (newest && read(*newest, job)) {
                    found = true;
                    fromStartup = size_t(newest->offsets.at(id)) < newest->startupEnd;
                    if (newest != &files[active]) {
                        // Concurrent readers only mutate the retention scores.
                        std::lock_guard<std::mutex> scoreLock(scoreMutex);
                        if (newest->hits < 64) ++newest->hits;
                        job.promotionTarget = files[active].generation;
                        // Rescue hits in the next victim even if a hot older
                        // generation has displaced it in the rotation order.
                        promote = job.promotionTarget - newest->generation >= files.size()/2 &&
                                  newest == &files[nextVictim()] &&
                                  files[active].size + job.record.bytes() <= diskLimit / 2;
                    }
                }
            }
        }
        // Expensive decompression and validation are independent per worker.
        Result pixels = found ? unpack(job, src) : Result{};
        if (pixels) {
            hit = Hit::Disk;
            ++diskHits;
            if (fromStartup) ++restartHits;
            if (promote) store(std::move(job));
        } else {
            pixels = compute();
            if (!pixels || pixels->size() != key.output()) return {};
            if (enabled) store({{key,id,0},src,pixels,{},job.early});
        }
        std::lock_guard<std::mutex> lock(mutex);
        remember(id, key, src, pixels);
        return pixels;
    }
};
} // namespace ro::maptex
