#include <QQmlContext>
#include <QQmlEngine>
#include <QQuickImageProvider>
#include <QQuickItem>
#include <QQuickView>

void OpenReplayOverlay(QQuickView& view, QtUiStateAdapter& adapter)
{
    struct Images final : QQuickImageProvider {
        Images() : QQuickImageProvider(Pixmap) {}
        QPixmap requestPixmap(const QString&, QSize* size, const QSize&) override {
            QPixmap bitmap(32, 32);
            bitmap.fill(Qt::transparent);
            if (size) *size = bitmap.size();
            return bitmap;
        }
    };
    view.resize(1024, 768);
    view.setResizeMode(QQuickView::SizeRootObjectToView);
    view.rootContext()->setContextProperty("uiState", adapter.stateObject());
    view.engine()->addImageProvider("openmidgard", new Images());
    view.setSource(QUrl::fromLocalFile(QString::fromUtf8(RO_PACKET_SOURCE_DIR) + "/src/qtui/qml/GameOverlay.qml"));
    Require(view.status() == QQuickView::Ready, "production game overlay QML failed to load");
    view.show();
}

QQuickItem* FindReplayOverlayItem(QQuickItem* parent,const QString& name)
{
    if (!parent || parent->objectName() == name) return parent;
    for (auto* child : parent->childItems()) {
        if (auto* item = FindReplayOverlayItem(child, name)) return item;
    }
    return nullptr;
}
