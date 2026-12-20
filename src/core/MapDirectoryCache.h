#pragma once

#include <cctype>
#include <filesystem>
#include <optional>
#include <string>
#include <unordered_map>

namespace ro {
// Loose files can override archive assets. Keep the same first matching
// spelling as a directory walk, but only scan each directory once during
// a map build. Never share snapshots with other loader threads.
class MapDirectoryCache {
    using Entries = std::unordered_map<std::string, std::filesystem::path>;
public:
    using Snapshot = std::unordered_map<std::filesystem::path, Entries>;
private:
    Snapshot local;
    Snapshot& directories;
    inline static thread_local MapDirectoryCache* current = nullptr;
    MapDirectoryCache* previous = current;

    static std::string folded(std::string name) {
        for (char& c : name) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
        return name;
    }

public:
    explicit MapDirectoryCache(Snapshot* retained = nullptr)
        : directories(retained ? *retained : local) { current = this; }
    ~MapDirectoryCache() { current = previous; }
    MapDirectoryCache(const MapDirectoryCache&) = delete;
    MapDirectoryCache& operator=(const MapDirectoryCache&) = delete;

    static MapDirectoryCache* active() { return current; }

    std::optional<std::filesystem::path> lookup(const std::filesystem::path& directory,
                                                const std::filesystem::path& part) {
        auto it = directories.find(directory);
        if (it == directories.end()) {
            Entries entries;
            if (std::filesystem::is_directory(directory)) {
                for (const auto& entry : std::filesystem::directory_iterator(directory)) {
                    const auto name = entry.path().filename();
                    entries.try_emplace(folded(name.string()), name);
                }
            }
            it = directories.emplace(directory, std::move(entries)).first;
        }
        const auto match = it->second.find(folded(part.string()));
        if (match == it->second.end()) return std::nullopt;
        return match->second;
    }
};
}
