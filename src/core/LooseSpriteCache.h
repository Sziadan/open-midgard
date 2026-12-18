#pragma once

#include <windows.h>
#include <cstring>
#include <list>
#include <mutex>
#include <string>
#include <vector>

namespace ro {
// Loose NPC resources only. Never hold a file open or cache a failed read.
class LooseSpriteCache {
public:
    struct Stamp {
        DWORD volume, high, low, size;
        LONGLONG created, written, changed;
        bool operator==(const Stamp& b) const {
            return volume == b.volume && high == b.high && low == b.low && size == b.size &&
                   created == b.created && written == b.written && changed == b.changed;
        }
    };
    static bool identify(const std::string& path, HANDLE file, DWORD size, Stamp& stamp) {
        constexpr char root[] = "data\\sprite\\NPC\\";
        if (!size || size > (512u << 10) || path.size() < sizeof(root) + 3 ||
            _strnicmp(path.c_str(), root, sizeof(root)-1)) return false;
        const auto* ext = path.c_str() + path.size() - 4;
        if (_stricmp(ext, ".act") && _stricmp(ext, ".spr")) return false;
        BY_HANDLE_FILE_INFORMATION id{};
        FILE_BASIC_INFO info{};
        if (!GetFileInformationByHandle(file, &id) || id.nFileSizeHigh || id.nFileSizeLow != size ||
            !(id.nFileIndexLow || id.nFileIndexHigh) ||
            !GetFileInformationByHandleEx(file, FileBasicInfo, &info, sizeof(info)) ||
            !info.ChangeTime.QuadPart || !info.LastWriteTime.QuadPart) return false;
        // Two same-size writes within one filesystem clock tick can have
        // identical metadata. Read fresh files directly until that tick has
        // passed, allowing for volumes with two-second write granularity.
        FILETIME now{};
        GetSystemTimeAsFileTime(&now);
        ULARGE_INTEGER ticks{};
        ticks.LowPart = now.dwLowDateTime;
        ticks.HighPart = now.dwHighDateTime;
        constexpr LONGLONG settleTicks = 2LL * 10000000;
        const LONGLONG cutoff = static_cast<LONGLONG>(ticks.QuadPart) - settleTicks;
        if (info.ChangeTime.QuadPart >= cutoff || info.LastWriteTime.QuadPart >= cutoff) return false;
        stamp = {id.dwVolumeSerialNumber, id.nFileIndexHigh, id.nFileIndexLow, size,
                 info.CreationTime.QuadPart, info.LastWriteTime.QuadPart, info.ChangeTime.QuadPart};
        return true;
    }
    static LooseSpriteCache& instance() {
        static LooseSpriteCache cache;
        return cache;
    }
    unsigned char* find(const std::string& path, const Stamp& stamp) {
        std::lock_guard<std::mutex> guard(lock);
        for (auto it = entries.begin(); it != entries.end(); ++it) {
            if (it->path != path) continue;
            if (!(it->stamp == stamp)) {
                ++invalidated;
                used -= it->data.size();
                entries.erase(it);
                break;
            }
            auto* copy = new unsigned char[it->data.size()];
            std::memcpy(copy, it->data.data(), it->data.size());
            entries.splice(entries.begin(), entries, it);
            ++hits;
            return copy;
        }
        ++misses;
        return nullptr;
    }
    void store(const std::string& path, const Stamp& stamp, const unsigned char* data) {
        try {
            Entry next{path, stamp, std::vector<unsigned char>(data, data + stamp.size + 1)};
            std::lock_guard<std::mutex> guard(lock);
            for (const auto& entry : entries) if (entry.path == path) return;
            entries.push_front(std::move(next));
            used += entries.front().data.size();
            while (used > (8u << 20) || entries.size() > 256) {
                used -= entries.back().data.size();
                entries.pop_back();
            }
        } catch (const std::bad_alloc&) {
            // A successful resource read does not depend on cache admission.
        }
    }
    template<class Report> void report(Report emitStats) {
        std::lock_guard<std::mutex> guard(lock);
        emitStats(hits, misses, invalidated, entries.size(), used);
    }
private:
    struct Entry { std::string path; Stamp stamp; std::vector<unsigned char> data; };
    std::mutex lock;
    std::list<Entry> entries;
    size_t used = 0;
    unsigned hits = 0, misses = 0, invalidated = 0;
};
} // namespace ro
