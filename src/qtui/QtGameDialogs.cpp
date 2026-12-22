#include "QtDesktopDialogs.h"
#include "QtQmlPaths.h"
#include <QEventLoop>
#include <QGuiApplication>
#include <QQuickItem>
#include <QQuickView>
#include <QScreen>
#ifdef Q_OS_WIN
#include <qt_windows.h>
#endif

namespace ro::desktop {
namespace {
// The game loop is paused at these decision points. Use a separate Qt Quick
// surface so editing, painting and IME continue while the caller waits.
int RunDialog(const QString& title, const QString& body, const QStringList& actions,
              QString* input = nullptr, bool deletion = false)
{
    if (!qobject_cast<QGuiApplication*>(QCoreApplication::instance())) return 0;
    QQuickView view;
    ro::qtui::ConfigureImports(*view.engine());
    view.setFlags(Qt::Dialog | Qt::FramelessWindowHint);
    view.setModality(Qt::ApplicationModal);
    view.setTitle(title);
    view.setColor(Qt::transparent);
    auto* owner = QGuiApplication::focusWindow();
    if (owner) view.setTransientParent(owner);
    view.setInitialProperties({{"heading", title}, {"message", body}, {"actions", actions},
                               {"editing", input != nullptr}, {"deletion", deletion}});
    view.setSource(QUrl(QStringLiteral("qrc:/qtui/qml/RoGameDialog.qml")));
    auto* root = view.rootObject();
    if (!root) return 0;
    const auto area = owner ? owner->geometry() : view.screen()->availableGeometry();
    view.setPosition(area.center() - QPoint(view.width()/2, view.height()/2));
    QEventLoop loop;
    QObject::connect(root, SIGNAL(choiceChanged()), &loop, SLOT(quit()));
    QObject::connect(&view, &QWindow::visibleChanged, &loop, [&](bool visible) {
        if (!visible) loop.quit();
    });
#ifdef Q_OS_WIN
    // WinMain owns a native HWND outside Qt's modal-window stack.
    const HWND native = GetActiveWindow();
    const bool disable = native && IsWindowEnabled(native);
    if (disable) EnableWindow(native, FALSE);
#endif
    view.show();
    view.requestActivate();
    auto* editor = root->findChild<QQuickItem*>("decisionInput");
    (input && editor ? editor : root)->forceActiveFocus(Qt::OtherFocusReason);
    int result = 0;
    while (view.isVisible()) {
        loop.exec();
        const int choice = root->property("choice").toInt();
        if (choice < 0 || !view.isVisible()) break;
        const QString value = root->property("entry").toString();
        if (deletion && choice == int(DeleteChoice::Confirm) &&
            !ro::IsCompactDeleteBirthDate(value.toStdString())) {
            root->setProperty("warning", "Enter six digits for the birth date.");
            root->setProperty("choice", -1);
            continue;
        }
        if (input) *input = value;
        result = choice;
        break;
    }
#ifdef Q_OS_WIN
    if (disable && IsWindow(native)) {
        EnableWindow(native, TRUE);
        SetActiveWindow(native);
    }
#endif
    return result;
}
}

bool Confirm(const char* title, const std::string& message)
{
    return RunDialog(QString::fromUtf8(title), QString::fromStdString(message), {"No", "Yes"}) == 1;
}

void Error(const char* message)
{
    RunDialog("Open Midgard", QString::fromUtf8(message), {"OK"});
}

std::string AskName()
{
    QString value;
    return RunDialog("Rename character", "New character name", {"Cancel", "Continue"}, &value) == 1
        ? value.toStdString() : std::string{};
}

DeleteChoice ChooseDeletion(const std::string& name, const std::string& status, std::string& key)
{
    key.clear();
    QString input;
    QStringList labels;
    labels.resize(5);
    labels[int(DeleteChoice::Close)] = "Close";
    labels[int(DeleteChoice::Immediate)] = "Delete with email";
    labels[int(DeleteChoice::Reserve)] = "Schedule deletion";
    labels[int(DeleteChoice::Cancel)] = "Cancel reservation";
    labels[int(DeleteChoice::Confirm)] = "Confirm with birth date";
    const auto choice = DeleteChoice(RunDialog("Delete character",
        QString::fromStdString(name + "\n" + status) +
        "\n\nEmail verification: enter your registered email.\nBirth date confirmation: enter YYMMDD.", labels, &input, true));
    if (choice == DeleteChoice::Confirm || choice == DeleteChoice::Immediate)
        key = input.toStdString();
    return choice;
}
}
