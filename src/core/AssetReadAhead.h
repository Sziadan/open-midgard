#pragma once
#include <future>
#include <map>
#include <memory>
#include <string>
#include <vector>

// Short-lived batch. Only reads on the requesting thread consume the staged
// bytes. Parsing, resource ownership and graphics work stay on that thread.
class AssetReadAhead {
    struct Result {
        std::unique_ptr<unsigned char[]> data;
        int size = 0;
        double queuedMs = 0, readMs = 0, copyMs = 0, mapMs = 0, probeMs = 0;
        bool workerView = false;
        std::vector<unsigned char> groundSource;
        bool groundHit = false;
        const char* source = "disk";
    };
    using Jobs = std::map<std::string, std::future<Result>, std::less<>>;
public:
    static constexpr size_t capacity = 6;
    // A map can span several update slices. Keep only the futures between
    // slices, never the thread-local scope or borrowed archive mappings.
    class MapReads {
        friend class AssetReadAhead;
        Jobs jobs;
    public:
        void clear() {
            for (auto& entry : jobs) entry.second.wait();
            jobs.clear();
        }
        void swap(MapReads& other) { jobs.swap(other.jobs); }
        ~MapReads() { clear(); }
    };
    explicit AssetReadAhead(size_t limit = capacity) : previous(current), maxPending(limit) { current = this; }
    explicit AssetReadAhead(MapReads& reads) : AssetReadAhead() {
        retained = &reads;
        pending.swap(reads.jobs);
    }
    ~AssetReadAhead() {
        current = previous;
        if (retained) {
            pending.swap(retained->jobs);
            return;
        }
        // A cache hit or an early return may leave an unused disk job.
        // Finish it before the caller can change the working directory.
        for (auto& entry : pending) entry.second.wait();
    }
    AssetReadAhead(const AssetReadAhead&) = delete;
    void request(const std::string& path, unsigned limit = 4u << 20, bool groundSample = false,
                 bool speculativeArchive = false);
    static void prefetchWave(const std::string& path);
    static std::unique_ptr<unsigned char[]> takeWave(const char* path, int& size);
    static void clearWaves();
    // Speculative reads are confined to the active frame. Never probe or
    // remap an archive on the packet path.
    static void warmSmallNpcActions();
    static void requestLooseFile(const char* path, bool delayedVisual = false);
    // A skill can emit its first particle several updates after the packet.
    // Attach this batch outside the frame batch so nested reads can consume it.
    static MapReads& visualReads();
    static void resetVisualReads();
    static bool hasPairCapacity() {
        return current && current->pending.size() + 2 <= current->maxPending;
    }

private:
    friend class CFileMgr;
    static thread_local MapReads waves, visuals;
    static AssetReadAhead* owner(const char* path);
    void requestDisk(const std::string& path, unsigned limit = 4u << 20);
    static Result take(const char* path);
    inline static thread_local AssetReadAhead* current = nullptr;
    AssetReadAhead* previous;
    size_t maxPending;
    MapReads* retained = nullptr;
    Jobs pending;
};
