#include "qtui/QtChatInput.h"

#ifdef NDEBUG
#undef NDEBUG
#endif
#include <cassert>
#include <memory>

#include <QGuiApplication>
#include <QFileInfo>
#include <QQmlComponent>
#include <QQmlEngine>
#include <QQuickItem>
#include <QQuickWindow>

class EventWindow : public QQuickWindow {
public:
    int mouseEvents = 0;
    bool event(QEvent* event) override {
        if (event->type() == QEvent::MouseButtonPress || event->type() == QEvent::MouseButtonRelease
            || event->type() == QEvent::MouseMove) ++mouseEvents;
        return QQuickWindow::event(event);
    }
};

int main(int argc, char** argv)
{
    QGuiApplication app(argc, argv);
    EventWindow window;
    auto* root = window.contentItem();
    QQuickItem panel(root);
    panel.setObjectName("chatWindowPanel");
    panel.setWidth(200); panel.setHeight(100);
    QQuickItem field(&panel);
    field.setObjectName("chatMessageField");
    field.setWidth(100); field.setHeight(30);
    QQuickItem editor(&field);
    editor.setObjectName("chatMessageEditor");
    editor.setWidth(100); editor.setHeight(30);
    QtChatInput input;
    input.setScene(&window, root);
    HWND native = CreateWindowExW(0, L"STATIC", L"", WS_OVERLAPPED,
        0, 0, 200, 100, nullptr, nullptr, GetModuleHandleW(nullptr), nullptr);
    assert(native);
    const LPARAM point = MAKELPARAM(10, 10);

    assert(!input.handle(native, WM_LBUTTONDOWN, MK_LBUTTON, point, true, false, false));
    assert(!input.pointerCaptured());
    assert(window.mouseEvents == 0);

    assert(input.handle(native, WM_LBUTTONDOWN, MK_LBUTTON, point, true, false, true));
    assert(input.pointerCaptured());
    assert(input.handle(native, WM_MOUSEMOVE, MK_LBUTTON, MAKELPARAM(300, 300), true, false, false));
    assert(input.handle(native, WM_LBUTTONUP, 0, MAKELPARAM(300, 300), true, false, false));
    assert(!input.pointerCaptured());
    assert(window.mouseEvents == 3);

    QQmlEngine engine;
    QQmlComponent commerce(&engine);
    commerce.setData(R"qml(
        import QtQuick
        Item {
            property bool nativeInteractive: true
            property int activations: 0
            width: 100; height: 60
            MouseArea {
                anchors.fill: parent
                onDoubleClicked: parent.activations += 1
            }
        }
    )qml", QUrl());
    std::unique_ptr<QObject> commercePanel(commerce.create());
    auto* commerceItem = qobject_cast<QQuickItem*>(commercePanel.get());
    assert(commerceItem);
    window.resize(320, 240);
    commerceItem->setParentItem(root);
    commerceItem->setPosition(QPointF(110, 40));

    const LPARAM tile = MAKELPARAM(130, 55);
    assert(input.handle(native, WM_LBUTTONDOWN, MK_LBUTTON, tile, false, true, false));
    assert(input.handle(native, WM_LBUTTONUP, 0, tile, false, true, false));
    assert(commerceItem->property("activations").toInt() == 0);
    assert(input.handle(native, WM_LBUTTONDBLCLK, MK_LBUTTON, tile, false, true, false));
    assert(input.handle(native, WM_LBUTTONUP, 0, tile, false, true, false));
    assert(commerceItem->property("activations").toInt() == 1);

    QQuickItem cutinTitle(root);
    cutinTitle.setProperty("cutinPointerInput", true);
    cutinTitle.setPosition(QPointF(215, 30));
    cutinTitle.setWidth(100);
    cutinTitle.setHeight(24);
    const LPARAM title = MAKELPARAM(230, 40);
    assert(!input.handle(native, WM_LBUTTONDOWN, MK_LBUTTON, title, false, false, false));
    assert(!input.handle(native, WM_LBUTTONDOWN, MK_LBUTTON, MAKELPARAM(250, 80), false, false, false, true));
    const int priorMouseEvents = window.mouseEvents;
    assert(input.handle(native, WM_LBUTTONDOWN, MK_LBUTTON, title, false, false, false, true));
    assert(input.pointerCaptured());
    assert(input.handle(native, WM_MOUSEMOVE, MK_LBUTTON, MAKELPARAM(200, 150), false, false, false, true));
    assert(input.handle(native, WM_LBUTTONUP, 0, MAKELPARAM(200, 150), false, false, false, true));
    assert(!input.pointerCaptured() && window.mouseEvents == priorMouseEvents + 3);
    cutinTitle.setVisible(false);
    assert(!input.handle(native, WM_LBUTTONDOWN, MK_LBUTTON, title, false, false, false, true));

    // GameOverlay uses stable roots with dynamic shop boards and nested cutin controls.
    commerceItem->setParentItem(nullptr);
    QQuickItem layer(root), guild(root), cutin(root);
    layer.setObjectName("commerceInputLayer");
    guild.setObjectName("guildWindowPanel");
    cutin.setObjectName("cutinWindow");
    guild.setProperty("nativeInteractive", true);
    guild.setSize({80, 60});
    guild.setPosition({10, 110});
    cutinTitle.setParentItem(&cutin);
    cutinTitle.setVisible(true);
    input.setScene(&window, root);
    auto move = [&](LPARAM pos, bool panels, bool images) {
        return input.handle(native, WM_MOUSEMOVE, 0, pos, true, panels, false, images);
    };
    assert(move(title, false, true));
    assert(!move(title, false, false));
    cutin.setVisible(false);
    assert(!move(title, false, true));
    assert(move(MAKELPARAM(30, 120), true, false));
    assert(!input.handle(native, WM_LBUTTONDOWN, MK_LBUTTON, MAKELPARAM(30, 120),
        true, true, false, false, false));
    assert(!input.pointerCaptured());
    guild.setVisible(false);
    assert(!move(MAKELPARAM(30, 120), true, false));
    {
        QQuickItem board(&layer);
        board.setProperty("nativeInteractive", true);
        board.setSize({40, 30});
        board.setPosition({110, 40});
        assert(move(tile, true, false));
        layer.setTransformOrigin(QQuickItem::TopLeft);
        layer.setScale(1.5);
        assert(!move(tile, true, false));
        assert(move(MAKELPARAM(195, 82), true, false));
    }
    assert(!move(MAKELPARAM(195, 82), true, false));

    // Production scroll rail inside a scaled viewport, with chat disabled.
    const auto source = QFileInfo(QString::fromUtf8(__FILE__)).absolutePath()
        + "/../../src/qtui/qml/RoFlickable.qml";
    QQmlComponent scroll(&engine, QUrl::fromLocalFile(source));
    std::unique_ptr<QObject> container(scroll.create());
    auto* viewport = qobject_cast<QQuickItem*>(container.get());
    assert(viewport);
    viewport->setParent(root);
    viewport->setParentItem(root);
    viewport->setObjectName("guildScroll");
    viewport->setTransformOrigin(QQuickItem::TopLeft);
    viewport->setScale(1.25);
    viewport->setPosition({20, 108});
    viewport->setSize({180, 80});
    viewport->setProperty("contentHeight", 480);
    app.processEvents();
    POINT screen{80, 140};
    ClientToScreen(native, &screen);
    const auto wheel = MAKELPARAM(screen.x, screen.y);
    for (const char* name : {"guildScroll", "itemInfoDescriptionViewport", "cardInfoDescriptionViewport"}) {
        viewport->setObjectName(name);
        viewport->setProperty("contentY", 0);
        assert(!input.handleScroll(native, WM_MOUSEWHEEL, MAKEWPARAM(0,-120), wheel, nullptr));
        assert(input.handleScroll(native, WM_MOUSEWHEEL, MAKEWPARAM(0,-120), wheel, name));
        assert(viewport->property("contentY").toReal() > 0);
        assert(input.handleScroll(native, WM_MOUSEWHEEL, MAKEWPARAM(0,120), wheel, name));
        assert(viewport->property("contentY").toReal() == 0);
        assert(!input.handleScroll(native, WM_LBUTTONDOWN, MK_LBUTTON, MAKELPARAM(80,140), name));
        assert(input.handleScroll(native, WM_LBUTTONDOWN, MK_LBUTTON, MAKELPARAM(238,115), name));
        assert(input.pointerCaptured());
        assert(input.handleScroll(native, WM_MOUSEMOVE, MK_LBUTTON, MAKELPARAM(300,225), nullptr));
        assert(input.handleScroll(native, WM_LBUTTONUP, 0, MAKELPARAM(300,225), nullptr));
        assert(!input.pointerCaptured() && viewport->property("contentY").toReal() == 400);
    }
    DestroyWindow(native);
}
