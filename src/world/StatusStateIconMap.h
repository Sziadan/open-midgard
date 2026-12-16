#pragma once

#include <vector>

struct StatusStateIconEntry {
    int priority;
    int status;
    const char* standardPath;
    const char* specialPath;
};

#include "StatusStateIconMap.generated.inc"

// Canonical HighPriest.exe CSession::GetStateFileName pairs. Jobs 4046-4049 use
// the special path when the executable provides one (Aspersio / weapon property).
static inline bool StatusStateIconUsesSpecialJob(int job)
{
    return job >= 4046 && job <= 4049;
}

// Keep the generated table's first match, including status-only queries.
// Build once from the source table so additions do not need a second catalog.
static inline const StatusStateIconEntry* FindStatusStateIconByStatus(int status)
{
    static const auto byStatus = [] {
        std::vector<const StatusStateIconEntry*> result;
        for (const auto& entry : kStatusStateIconEntries) {
            if (entry.status < 0) continue;
            const auto id = static_cast<unsigned>(entry.status);
            if (id >= result.size()) result.resize(id + 1);
            if (!result[id]) result[id] = &entry;
        }
        return result;
    }();
    const auto id = static_cast<unsigned>(status);
    return id < byStatus.size() ? byStatus[id] : nullptr;
}

static inline const StatusStateIconEntry* FindStatusStateIcon(int priority, int status)
{
    const auto* entry = FindStatusStateIconByStatus(status);
    return entry && entry->priority == priority ? entry : nullptr;
}

static inline const char* StatusStateIconFilePath(const StatusStateIconEntry* entry, int job)
{
    if (!entry) {
        return nullptr;
    }
    if (StatusStateIconUsesSpecialJob(job) && entry->specialPath && entry->specialPath[0]) {
        return entry->specialPath;
    }
    return entry->standardPath;
}
