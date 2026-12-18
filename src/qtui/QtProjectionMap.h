#pragma once

#include <QVariantMap>
#include <cstddef>
#include <vector>

// Compare fields in producer order before allocating QMap nodes. Optional
// fields may appear/disappear, so a change rebuilds the exact current map.
class QtProjectionMap {
    struct Field { QString key; QVariant value; };
    std::vector<Field> fields;
    QVariantMap published;
    std::size_t cursor = 0;
    bool changed = false;

    // Avoid boxing unchanged lists/maps on every sync. Verify the key and
    // exact metatype before inspecting the existing QVariant storage.
    template<class T>
    void insertContainer(const QString& key, const T& value)
    {
        if (cursor < fields.size()) {
            const auto& field = fields[cursor];
            if (field.key == key && field.value.metaType() == QMetaType::fromType<T>() &&
                *static_cast<const T*>(field.value.constData()) == value) {
                ++cursor;
                return;
            }
        }
        insert(key, QVariant(value));
    }

public:
    void insert(const QString& key, const QVariantMap& value) { insertContainer(key, value); }
    void insert(const QString& key, const QVariantList& value) { insertContainer(key, value); }

    void insert(const QString& key, const QVariant& value)
    {
        const auto i = cursor++;
        if (i == fields.size()) {
            fields.push_back({key, value});
        } else {
            auto& field = fields[i];
            if (field.key == key && field.value.metaType() == value.metaType()
                && field.value == value) return;
            field = {key, value};
        }
        changed = true;
    }

    const QVariantMap& finish()
    {
        if (changed || cursor != fields.size()) {
            fields.resize(cursor);
            QVariantMap next;
            for (const auto& field : fields) next.insert(field.key, field.value);
            published.swap(next);
        }
        changed = false;
        cursor = 0;
        return published;
    }
};
