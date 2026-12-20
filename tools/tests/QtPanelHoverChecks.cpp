#include "qtui/QtPanelHover.h"

#include <QDir>
#include <QGuiApplication>
#include <QQmlComponent>
#include <QQmlContext>
#include <QQmlEngine>
#include <QQuickItem>

static QQuickItem* findItem(QQuickItem* root, const QString& name)
{
    if (root->objectName() == name) return root;
    for (auto* child : root->childItems())
        if (auto* item = findItem(child, name)) return item;
    return nullptr;
}

int main(int argc, char** argv)
{
    QGuiApplication app(argc, argv);
    QQmlEngine engine;
    QQuickWindow window;
    window.resize(1280, 900);
    engine.rootContext()->setContextProperty("uiState", QVariantMap{
        {"smoothSprites", false},
        {"commerceData", QVariantMap{
            {"inventory", QVariantMap{{"visible", true}, {"x", 20}, {"y", 80}}},
            {"cart", QVariantMap{{"visible", true}, {"x", 440}, {"y", 80}}}}},
        {"inventoryRows", QVariantList{QVariantMap{{"index", 1}, {"count", 2}, {"hoverText", "Red Potion (2)"}}}},
        {"cartRows", QVariantList{QVariantMap{{"index", 2}, {"count", 1}, {"name", "Apple"}}}}
    });
    QQmlComponent component(&engine);
    component.setData(R"(
        import QtQuick
        Item {
            width: 1280; height: 900
            RoCommerce { id: hub; windowLayer: layerItem }
            Item {
                id: layerItem
                width: parent.width / scale; height: parent.height / scale
                scale: hub.uiScale; transformOrigin: Item.TopLeft
            }
        })",
        QUrl::fromLocalFile(QDir::current().absoluteFilePath("src/qtui/qml/HoverFixture.qml")));
    QScopedPointer<QObject> object(component.create());
    auto* root = qobject_cast<QQuickItem*>(object.data());
    if (!root) qFatal("%s", qPrintable(component.errorString()));
    root->setParentItem(window.contentItem());
    window.show();
    app.processEvents();
    auto* hub = findItem(root, "commerceOverlay");
    auto* tip = findItem(root, "commerceItemTooltip");
    auto* label = findItem(root, "commerceItemTooltipText");
    if (!hub || !tip || !label || tip->isVisible()) qFatal("Unexpected initial hover state");

    QtPanelHover hover;
    for (double scale : {1.0, 1.5}) {
        hub->setProperty("uiScale", scale);
        app.processEvents();
        auto check = [&](const QString& name, const QString& text) {
            auto* tile = findItem(root, name);
            if (!tile || !tile->isVisible()) qFatal("Missing %s", qPrintable(name));
            const QPointF point = tile->mapToScene(tile->boundingRect().center());
            hover.update(&window, true, point);
            if (!tip->isVisible() || label->property("text").toString() != text)
                qFatal("Wrong tooltip for %s at %g", qPrintable(name), scale);
        };
        check("commerceTile_inventory_1", "Red Potion (2)");
        check("commerceTile_cart_2", "Apple");
        hover.update(&window, false, {});
        if (tip->isVisible()) qFatal("Stale tooltip after leaving panel");
    }
}
