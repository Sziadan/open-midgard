#include "qtui/QtDesktopDialogs.h"
#include <cstdio>
#include <cstdlib>
#include <QApplication>
#include <QDialog>
#include <QFileDialog>
#include <QQuickView>
#include <QQuickItem>
#include <QKeyEvent>
#include <QLineEdit>
#include <QMouseEvent>
#include <QTemporaryDir>
#include <QTimer>
#include <QImage>

namespace {
void require(bool ok, int line = __builtin_LINE())
{
    if (!ok) { std::fprintf(stderr, "Desktop dialog regression at line %d\n", line); std::exit(1); }
}
template<class Dialog> Dialog* active()
{
    auto* dialog = qobject_cast<Dialog*>(QApplication::activeModalWidget());
    require(dialog != nullptr);
    return dialog;
}
QQuickItem* decision()
{
    auto* view = qobject_cast<QQuickView*>(QGuiApplication::modalWindow());
    require(view && view->rootObject());
    return view->rootObject();
}
void press(int key, const QString& text = {})
{
    QKeyEvent event(QEvent::KeyPress, key, Qt::NoModifier, text);
    QCoreApplication::sendEvent(decision()->window(), &event);
}
QQuickItem* findItem(QQuickItem* root, const QString& name)
{
    if (root->objectName() == name) return root;
    for (auto* child : root->childItems())
        if (auto* item = findItem(child, name)) return item;
    return nullptr;
}
void click(int index)
{
    auto* root = decision();
    auto* button = findItem(root, "decisionAction" + QString::number(index));
    require(button && button->isVisible());
    const auto point = button->mapToScene(button->boundingRect().center());
    require(root->boundingRect().contains(point));
    for (auto type : {QEvent::MouseButtonPress, QEvent::MouseButtonRelease}) {
        QMouseEvent event(type, point, root->window()->mapToGlobal(point), Qt::LeftButton,
                          type == QEvent::MouseButtonPress ? Qt::LeftButton : Qt::NoButton, Qt::NoModifier);
        QCoreApplication::sendEvent(root->window(), &event);
    }
}
}

int main(int argc, char** argv)
{
    using namespace ro::desktop;
    QApplication::setAttribute(Qt::AA_DontUseNativeDialogs);
    QApplication app(argc, argv);
    app.setQuitOnLastWindowClosed(false);
    QTimer::singleShot(40, [] {
        press(Qt::Key_T, "TesterX");
        press(Qt::Key_Backspace);
        press(Qt::Key_Return);
    });
    require(AskName() == "Tester");
    QTimer::singleShot(0, [] { decision()->window()->close(); });
    require(!Confirm("Delete character", "Cancel this test"));
    QTimer::singleShot(40, [] { click(1); });
    require(Confirm("Restart", "Test"));
    QTimer::singleShot(40, [] { press(Qt::Key_Return); });
    require(!Confirm("Deletion", "The default action must be safe"));
    std::string key;
    QTimer::singleShot(0, [] {
        auto* dialog = decision();
        dialog->setProperty("entry", "abcdef");
        dialog->setProperty("choice", int(DeleteChoice::Confirm));
        QTimer::singleShot(0, [] {
            require(!decision()->property("warning").toString().isEmpty());
            decision()->setProperty("entry", "010203");
            decision()->setProperty("choice", int(DeleteChoice::Confirm));
        });
    });
    require(ChooseDeletion("Tester", "Test", key) == DeleteChoice::Confirm && key == "010203");
    QTimer::singleShot(40, [] { press(Qt::Key_Escape); });
    require(ChooseDeletion("Tester", "Test", key) == DeleteChoice::Close && key.empty());

    QTemporaryDir directory;
    require(directory.isValid());
    const auto path = directory.filePath("test emblem.png");
    QImage emblem(24,24,QImage::Format_ARGB32);
    emblem.fill(Qt::green);
    require(emblem.save(path));
    std::string selection;
    require(BrowseEmblem(directory.path().toStdString(), [&](auto file) { selection = file; }));
    require(!BrowseEmblem({}, {}));
    app.processEvents();
    auto* picker = active<QFileDialog>();
    auto* filename = picker->findChild<QLineEdit*>("fileNameEdit");
    require(filename != nullptr);
    filename->setText(path);
    static_cast<QDialog*>(picker)->accept();
    require(selection == path.toStdString());
    require(!ScreenModes().empty());
}
