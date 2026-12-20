#include "qtui/QtOverlayRenderControl.h"
#include "qtui/QtChatInput.h"
#include "qtui/QtPointerMessages.h"
#include <QQmlContext>

#if !RO_PLATFORM_WINDOWS
constexpr RoWindowLParam MAKELPARAM(int x, int y)
{
    return (x & 0xffff) | (RoWindowWParam(y & 0xffff) << 16);
}
constexpr RoWindowWParam MAKEWPARAM(int low, int high) { return MAKELPARAM(low, high); }
#endif

#ifdef NDEBUG
#undef NDEBUG
#endif
#include <cassert>
#include <memory>

#include <QGuiApplication>
#include <QInputMethodEvent>
#include <QKeyEvent>
#include <QFileInfo>
#include <QQmlComponent>
#include <QQmlEngine>
#include <QQuickItem>
#include <QQuickWindow>
#include <QQuickRenderControl>

static QQuickItem* findVisualItem(QQuickItem* item, const QString& name)
{
    if (item->objectName() == name) return item;
    for (auto* child : item->childItems())
        if (auto* match = findVisualItem(child, name)) return match;
    return nullptr;
}

class EventWindow : public QQuickWindow {
    using QQuickWindow::QQuickWindow;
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
    // The game window owns OS keyboard focus, the Quick scene only renders offscreen.
#if !RO_PLATFORM_WINDOWS
    QWindow gameWindow;
    gameWindow.resize(1024, 720);
    gameWindow.show();
    gameWindow.requestActivate();
    app.processEvents();
    assert(QGuiApplication::focusWindow() == &gameWindow);
    QtOverlayRenderControl renderControl(&gameWindow);
    for (auto shape : {Qt::ArrowCursor, Qt::IBeamCursor, Qt::SizeFDiagCursor, Qt::PointingHandCursor}) {
        gameWindow.setCursor(shape);
        assert(gameWindow.cursor().shape() == Qt::BlankCursor);
        gameWindow.unsetCursor();
        assert(gameWindow.cursor().shape() == Qt::BlankCursor);
    }
#else
    QQuickRenderControl renderControl;
#endif
    EventWindow window(&renderControl);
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
#if RO_PLATFORM_WINDOWS
    HWND native = CreateWindowExW(0, L"STATIC", L"", WS_OVERLAPPED,
        0, 0, 200, 100, nullptr, nullptr, GetModuleHandleW(nullptr), nullptr);
    assert(native);
#else
    auto* native = &gameWindow;
#endif
    const RoWindowLParam point = MAKELPARAM(10, 10);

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
                hoverEnabled: true
                cursorShape: Qt.PointingHandCursor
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

    const RoWindowLParam tile = MAKELPARAM(130, 55);
    assert(input.handle(native, WM_LBUTTONDOWN, MK_LBUTTON, tile, false, true, false));
    assert(input.handle(native, WM_LBUTTONUP, 0, tile, false, true, false));
    assert(commerceItem->property("activations").toInt() == 0);
    assert(input.handle(native, WM_LBUTTONDBLCLK, MK_LBUTTON, tile, false, true, false));
    assert(input.handle(native, WM_LBUTTONUP, 0, tile, false, true, false));
    assert(commerceItem->property("activations").toInt() == 1);

    // The Qt host sends a press followed by double-click, Win32 sends only
    // double-click for the second press. Deliver a single press in either case.
    const int before = window.mouseEvents;
    assert(input.handle(native, WM_MOUSEMOVE, 0, tile, false, true, false));
    assert(input.handle(native, WM_LBUTTONDOWN, MK_LBUTTON, tile, false, true, false));
    assert(input.handle(native, WM_LBUTTONDBLCLK, MK_LBUTTON, tile, false, true, false));
    assert(input.handle(native, WM_LBUTTONUP, 0, tile, false, true, false));
    assert(window.mouseEvents == before + 3);
    assert(commerceItem->property("activations").toInt() == 2);
#if !RO_PLATFORM_WINDOWS
    assert(gameWindow.cursor().shape() == Qt::BlankCursor);
#endif

    QQuickItem cutinTitle(root);
    cutinTitle.setProperty("cutinPointerInput", true);
    cutinTitle.setPosition(QPointF(215, 30));
    cutinTitle.setWidth(100);
    cutinTitle.setHeight(24);
    const RoWindowLParam title = MAKELPARAM(230, 40);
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
    auto move = [&](RoWindowLParam pos, bool panels, bool images) {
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
#if RO_PLATFORM_WINDOWS
    POINT screen{80, 140};
    ClientToScreen(native, &screen);
    const auto wheel = MAKELPARAM(screen.x, screen.y);
#else
    const auto wheel = MAKELPARAM(80, 140);
#endif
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

    // Exercise the real guild tab delegates at a non-default UI scale.
    viewport->setVisible(false);
    guild.setObjectName("hiddenGuild");
    window.resize(1024, 720);
    QQmlComponent stateComponent(&engine);
    stateComponent.setData(R"(
        import QtQuick
        QtObject {
            property bool smoothSprites: false
            property var chatWindowUi: ({})
            property var chatWindowScrollBar: ({})
            property var chatWindowLines: []
            property int chatField: 0
            property bool chatWindowWhisperInputActive: chatField === 1
            property bool chatWindowMessageInputActive: chatField === 2
            property string chatWindowInputText: ""
            property string chatWindowWhisperTargetText: ""
            function focusChat(field) { chatField = field }
            function editChat(field, text) {
                if (field === 1) chatWindowWhisperTargetText = text
                else chatWindowInputText = text
                return text
            }
            function chatKey(key) { if (key === 27) chatField = 0 }
            property bool guildClosed: false
            property var inventoryRows: []
            property var cartRows: []
            property int inventoryTab: -1
            property string form: ""
            property var listing: ({index:1, name:"Potion", count:2, price:30})
            property bool quantityOpen: false
            property var commerceData: ({inventory:{visible:!form, x:20, y:80}, inventoryTab:inventoryTab,
                vending:{visible:form==="vending", x:0, y:0}, draft:[listing],
                trade:{visible:form==="trade", x:0, y:0, width:540}, tradeActive:true,
                shop:{visible:form==="shop", x:0, y:0}, shopItems:[listing],
                mail:{visible:form==="mail", x:30, y:30, width:540, height:430},
                quantityTransfer:quantityOpen ? {item:{count:99,name:"Potion"}, to:"cart"} : null})
            function commerceAction(action, args) { if (action === "inventoryTab") inventoryTab = args.tab }
            property int permissions: 0
            property int selected: 0
            property int otherTax: 1
            property var guildWindow: ({visible:true, joined:true, x:0, y:0,
                positions:[{id:1, name:"Rank", tax:1}, {id:2, name:"Other", tax:otherTax}], isMaster:true, menuFlags:permissions, tab:selected})
            function guildAction(action, args) { if (action === "tab") selected = args.tab; if (action === "close") guildClosed = true }
        })", QUrl());
    std::unique_ptr<QObject> state(stateComponent.create());
    assert(state);
    engine.rootContext()->setContextProperty("uiState", state.get());
    QQmlComponent guildComponent(&engine, QUrl::fromLocalFile(
        QFileInfo(source).absolutePath() + "/RoGuild.qml"));
    std::unique_ptr<QObject> guildObject(guildComponent.create());
    auto* guildPanel = qobject_cast<QQuickItem*>(guildObject.get());
    if (!guildPanel) qFatal("%s", qPrintable(guildComponent.errorString()));
    guildPanel->setParent(root);
    guildPanel->setParentItem(root);
    guildPanel->setTransformOrigin(QQuickItem::TopLeft);
    guildPanel->setScale(1.25);
    input.setScene(&window, root);
    app.processEvents();
    auto clickItem = [&](QQuickItem* control) {
        renderControl.polishItems();
        assert(control && control->isVisible());
        const auto pos = control->mapToScene({control->width()/2, control->height()/2});
        const auto click = MAKELPARAM(qRound(pos.x()), qRound(pos.y()));
        assert(input.handle(native, WM_LBUTTONDOWN, MK_LBUTTON, click, false, true));
        assert(input.handle(native, WM_LBUTTONUP, 0, click, false, true));
        assert(!input.pointerCaptured());
    };
    auto clickControl = [&](const QString& name) { clickItem(findVisualItem(root, name)); };
    auto clickTab = [&](int index, int expected) {
        clickControl(QStringLiteral("guildTab%1").arg(index));
        assert(state->property("selected").toInt() == expected);
    };
    clickTab(1, 0);
    clickTab(4, 4);
    state->setProperty("permissions", 0x17);
    for (int i = 0; i < 6; ++i) clickTab(i, i);

    auto key = [&](int code, QString text = {}, Qt::KeyboardModifiers mods = {}) {
        QKeyEvent press(QEvent::KeyPress, code, mods, text);
        return input.handlePanelEditorEvent(&press);
    };
    clickTab(0, 0);
    clickControl("guildNoticeSubject");
    assert(!key(Qt::Key_A, "a")); // read-only without notice permission
    state->setProperty("permissions", 0x97);
    clickTab(0, 0);
    app.processEvents();
    clickControl("guildNoticeSubject");
    auto* subject = findVisualItem(root, "guildNoticeSubject");
    assert(window.activeFocusItem() == subject);
    assert(key(Qt::Key_A, "a"));
    assert(key(Qt::Key_B, "B", Qt::ShiftModifier));
    assert(key(Qt::Key_Left));
    assert(key(Qt::Key_Backspace));
    assert(subject->property("text").toString() == "B");
    assert(!key(Qt::Key_G, "g", Qt::AltModifier));
    QInputMethodEvent commit;
    commit.setCommitString(QString::fromUtf8("å"));
    assert(input.handlePanelEditorEvent(&commit));
    assert(subject->property("text").toString() == QString::fromUtf8("åB"));
    QInputMethodQueryEvent query(Qt::ImEnabled | Qt::ImCursorRectangle);
    assert(input.handlePanelEditorEvent(&query));
    assert(query.value(Qt::ImEnabled).toBool());
    assert(query.value(Qt::ImCursorRectangle).toRectF().y() >= subject->mapToScene({0,0}).y());
    clickControl("guildNoticeBody");
    assert(key(Qt::Key_M, "m"));
    assert(key(Qt::Key_Return, "\r"));
    assert(key(Qt::Key_N, "n"));
    assert(findVisualItem(root, "guildNoticeBody")->property("text").toString() == "m\nn");
    clickTab(4, 4);
    assert(!key(Qt::Key_M, "m"));
    assert(key(Qt::Key_Escape));
    assert(state->property("guildClosed").toBool());
    // Rank and commerce rows create their editors dynamically.
    auto checkEditors = [&](QQuickItem* panel, int expected) {
        renderControl.polishItems();
        QList<QQuickItem*> editors;
        const auto visit = [&](auto&& self, QQuickItem* item) -> void {
            if (!item->isVisible() || !item->isEnabled()) return;
            if (item->flags().testFlag(QQuickItem::ItemAcceptsInputMethod))
                editors.append(item);
            for (auto* child : item->childItems()) self(self, child);
        };
        visit(visit, panel);
        assert(editors.size() == expected);
        for (auto* editor : editors) {
            clickItem(editor);
            assert(window.activeFocusItem() == editor);
            assert(key(Qt::Key_A, {}, Qt::ControlModifier));
            assert(key(Qt::Key_5, "5"));
            assert(editor->property("text").toString() == "5");
        }
    };
    clickTab(2, 2);
    checkEditors(guildPanel, 4);
    // Refresh a different position between the click and the next keystroke.
    int tax = 1;
    for (const QString& name : {QStringLiteral("rankName_1"), QStringLiteral("rankTax_1")}) {
        auto* editor = findVisualItem(guildPanel, name);
        clickItem(editor);
        assert(key(Qt::Key_A, {}, Qt::ControlModifier));
        assert(key(Qt::Key_2, "2"));
        state->setProperty("otherTax", ++tax);
        app.processEvents();
        renderControl.polishItems();
        assert(window.activeFocusItem() == editor);
        assert(key(Qt::Key_3, "3"));
        assert(editor->property("text").toString() == "23");
        auto* caret = findVisualItem(editor, name + "Caret");
        assert(caret && caret->isVisible() && caret->height() > 0 && caret->opacity() == 1);
    }
    assert(findVisualItem(guildPanel, "rankTax_2")->property("text").toInt() == tax);
    guildPanel->setProperty("confirmation", "leave");
    clickControl("guildDepartureReason");
    assert(key(Qt::Key_X, "x"));
    assert(findVisualItem(root, "guildDepartureReason")->property("text").toString() == "x");
    guildPanel->setVisible(false);
    layer.setObjectName("hiddenLayer");
    QQmlComponent bags(&engine, QUrl::fromLocalFile(
        QFileInfo(source).absolutePath() + "/RoCommerce.qml"));
    std::unique_ptr<QObject> bagsObject(bags.create());
    auto* overlay = qobject_cast<QQuickItem*>(bagsObject.get());
    if (!overlay) qFatal("%s", qPrintable(bags.errorString()));
    overlay->setParent(root);
    overlay->setParentItem(root);
    overlay->setProperty("uiScale", 1.5);
    input.setScene(&window, root);
    app.processEvents();
    for (int i = 0; i < 3; ++i) {
        clickControl(QStringLiteral("commerceInventoryTab_%1").arg(i));
        assert(state->property("inventoryTab").toInt() == i);
    }
    for (auto form : {"vending", "trade", "shop"}) {
        state->setProperty("form", QString::fromLatin1(form));
        checkEditors(findVisualItem(root, QStringLiteral("commerce_") + form),
            QString::fromLatin1(form) == "vending" ? 3 : 1);
    }
    state->setProperty("form", "mail");
    for (auto name : {"mailRecipient", "mailSubject", "mailBody"}) {
        clickControl(name);
        assert(key(Qt::Key_Q, "q"));
        assert(findVisualItem(root, name)->property("text").toString() == "q");
    }
    state->setProperty("quantityOpen", true);
    app.processEvents();
    clickControl("commerceQuantity");
    assert(key(Qt::Key_A, {}, Qt::ControlModifier));
    assert(key(Qt::Key_5, "5"));
    assert(findVisualItem(root, "commerceQuantity")->property("text").toString() == "5");

    // Chat and whisper use the same editors as Windows. History and its
    // scrollbar stay with the native chat window.
    overlay->setVisible(false);
    panel.setParent(nullptr);
    panel.setParentItem(nullptr);
    QQmlComponent chat(&engine, QUrl::fromLocalFile(
        QFileInfo(source).absolutePath() + "/RoChatContent.qml"));
    std::unique_ptr<QObject> chatObject(chat.create());
    auto* chatItem = qobject_cast<QQuickItem*>(chatObject.get());
    if (!chatItem) qFatal("%s", qPrintable(chat.errorString()));
    chatItem->setParent(root);
    chatItem->setParentItem(root);
    chatItem->setSize({500, 140});
    chatItem->setScale(1.2);
    chatItem->setTransformOrigin(QQuickItem::TopLeft);
    input.setScene(&window, root);
    renderControl.polishItems();
    for (const auto* name : {"chatWhisperEditor", "chatMessageEditor"}) {
        auto* fieldEditor = findVisualItem(chatItem, name);
        assert(fieldEditor);
        auto pos = fieldEditor->mapToScene({20, 10});
        auto click = MAKELPARAM(qRound(pos.x()), qRound(pos.y()));
        assert(input.handle(native, WM_LBUTTONDOWN, MK_LBUTTON, click, true));
        assert(input.handle(native, WM_LBUTTONUP, 0, click, true));
        assert(window.activeFocusItem() == fieldEditor);
        assert(key(Qt::Key_A, "a"));
        assert(key(Qt::Key_B, "b"));
        assert(key(Qt::Key_Left));
        assert(key(Qt::Key_Backspace));
        assert(input.handlePanelEditorEvent(&commit));
        assert(fieldEditor->property("text").toString() == QString::fromUtf8("åb"));
        assert(key(Qt::Key_Escape));
        assert(state->property("chatField").toInt() == 0);
        assert(!key(Qt::Key_A, "a"));
    }
#if RO_PLATFORM_WINDOWS
    DestroyWindow(native);
#endif
}
