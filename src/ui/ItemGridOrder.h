#pragma once

#include <algorithm>
#include <numeric>
#include <vector>

namespace ro::item {

// Keep only the permutation across updates. Rebind every pointer from the
// current session list, including when a packet replaces it with equal IDs.
template<class Item>
class ItemGridOrder {
public:
    template<class List, class Include>
    const std::vector<const Item*>& get(const List& items, Include include)
    {
        source.clear();
        source.reserve(items.size());
        for (const auto& item : items)
            if (include(item)) source.push_back(&item);

        bool changed = indices.size() != source.size() || duplicateIndices;
        if (!changed) {
            for (size_t i = 0; i < source.size(); ++i) {
                if (indices[i] != source[i]->m_itemIndex) {
                    changed = true;
                    break;
                }
            }
        }
        if (changed) {
            indices.resize(source.size());
            order.resize(source.size());
            for (size_t i = 0; i < source.size(); ++i) indices[i] = source[i]->m_itemIndex;
            std::iota(order.begin(), order.end(), size_t{0});
            std::sort(order.begin(), order.end(), [&](size_t a, size_t b) {
                if (indices[a] != indices[b]) return indices[a] < indices[b];
                return source[a]->GetItemId() < source[b]->GetItemId();
            });
            // Duplicate indices need the current item ID as a secondary key.
            duplicateIndices = std::adjacent_find(order.begin(), order.end(),
                [&](size_t a, size_t b) { return indices[a] == indices[b]; }) != order.end();
        }
        sorted.resize(source.size());
        for (size_t i = 0; i < order.size(); ++i) sorted[i] = source[order[i]];
        return sorted;
    }

private:
    std::vector<unsigned int> indices;
    std::vector<size_t> order;
    std::vector<const Item*> source, sorted;
    bool duplicateIndices = false;
};
} // namespace ro::item
