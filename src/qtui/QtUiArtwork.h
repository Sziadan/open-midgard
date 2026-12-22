#pragma once

#include <QCryptographicHash>
#include <QHash>
#include <QImage>
#include <QString>
#include <memory>
#include <mutex>

namespace ro::qtui {

// Source objects own their artwork. The provider only indexes live images, and
// Qt can keep its own implicitly shared copy after the source window closes.
class Artwork {
public:
    using Handle = std::shared_ptr<const Artwork>;

    static Handle publish(QImage image)
    {
        if (image.isNull()) return {};
        // Identical skin pieces share a URL, even after switching away and back.
        // Include dimensions and normalize the pixel layout before hashing.
        image = image.convertToFormat(QImage::Format_ARGB32);
        const auto bytes = QByteArray::fromRawData(reinterpret_cast<const char*>(image.constBits()), image.sizeInBytes());
        const auto digest = QCryptographicHash::hash(bytes, QCryptographicHash::Sha256).toHex();
        const QString key = QStringLiteral("art/%1x%2/").arg(image.width()).arg(image.height())
            + QString::fromLatin1(digest);
        auto& store = registry();
        std::lock_guard lock(store.mutex);
        if (auto existing = store.entries.value(key).lock()) return existing;
        if (++store.insertions == 64) {
            store.insertions = 0;
            for (auto it = store.entries.begin(); it != store.entries.end(); ) {
                if (it.value().expired()) it = store.entries.erase(it);
                else ++it;
            }
        }
        Handle result(new Artwork(key, std::move(image)));
        store.entries.insert(key, result);
        return result;
    }

    static QImage lookup(const QString& key)
    {
        auto& store = registry();
        std::lock_guard lock(store.mutex);
        const auto art = store.entries.value(key).lock();
        return art ? art->pixels : QImage{};
    }

    const QString url;

private:
    Artwork(const QString& key, QImage image)
        : url(QStringLiteral("image://openmidgard/") + key), pixels(std::move(image)) {}
    const QImage pixels;
    struct Registry {
        std::mutex mutex;
        QHash<QString, std::weak_ptr<const Artwork>> entries;
        unsigned insertions = 0;
    };
    static Registry& registry()
    {
        static Registry store;
        return store;
    }
};
}
