#include "QtDesktopDialogs.h"
#include <QApplication>
#include <QFile>
#include <QDir>
#include <QFileDialog>
#include <QPointer>
#include <QScreen>
#include <QWindow>
#ifdef Q_OS_MACOS
#include <CoreGraphics/CoreGraphics.h>
#endif

namespace ro::desktop {
namespace {
bool Ready()
{
    return qobject_cast<QApplication*>(QCoreApplication::instance()) != nullptr;
}

void Attach(QDialog& dialog)
{
    auto* owner = QGuiApplication::focusWindow();
    dialog.setWindowModality(Qt::ApplicationModal);
    if (owner) {
        dialog.winId();
        dialog.windowHandle()->setTransientParent(owner);
    }
}

}

bool BrowseEmblem(const std::string& directory, std::function<void(std::string)> selected)
{
    static QPointer<QFileDialog> active;
    if (!Ready() || active) return false;
    auto* picker = new QFileDialog(nullptr, "Choose guild emblem (24 x 24 pixels)",
        QString::fromStdString(directory), "Guild emblems (*.bmp *.png *.BMP *.PNG)");
    active = picker;
    picker->setAttribute(Qt::WA_DeleteOnClose);
    picker->setFileMode(QFileDialog::ExistingFile);
    QObject::connect(picker, &QFileDialog::fileSelected, picker,
        [selected = std::move(selected)](const QString& file) { selected(file.toStdString()); });
    // The main loop must keep processing network heartbeats during browsing.
    Attach(*picker);
    picker->show();
    return true;
}

std::vector<std::pair<int,int>> ScreenModes(QWindow* owner)
{
    std::vector<std::pair<int,int>> modes;
    if (!qobject_cast<QGuiApplication*>(QCoreApplication::instance())) return modes;
    auto* window = owner ? owner : QGuiApplication::focusWindow();
    auto* screen = window ? window->screen() : QGuiApplication::primaryScreen();
    if (!screen) return modes;
#ifdef Q_OS_LINUX
    QDir drm("/sys/class/drm");
    for (const auto& connector : drm.entryList(QDir::Dirs | QDir::NoDotAndDotDot)) {
        if (!connector.endsWith("-" + screen->name())) continue;
        QFile file(drm.filePath(connector + "/modes"));
        if (!file.open(QIODevice::ReadOnly)) continue;
        for (const auto& line : file.readAll().split('\n')) {
            const auto size = line.split('x');
            if (size.size() == 2) modes.emplace_back(size[0].toInt(), size[1].toInt());
        }
    }
#elif defined(Q_OS_MACOS)
    auto display = CGMainDisplayID();
    CGDirectDisplayID displays[32];
    uint32_t count = 0;
    if (CGGetActiveDisplayList(32, displays, &count) == kCGErrorSuccess) {
        for (uint32_t i = 0; i < count; ++i) {
            const auto origin = CGDisplayBounds(displays[i]).origin;
            if (QPoint(qRound(origin.x), qRound(origin.y)) == screen->geometry().topLeft())
                display = displays[i];
        }
    }
    if (auto list = CGDisplayCopyAllDisplayModes(display, nullptr)) {
        for (CFIndex i = 0; i < CFArrayGetCount(list); ++i) {
            auto mode = static_cast<CGDisplayModeRef>(const_cast<void*>(CFArrayGetValueAtIndex(list, i)));
            modes.emplace_back(CGDisplayModeGetWidth(mode), CGDisplayModeGetHeight(mode));
        }
        CFRelease(list);
    }
#endif
    modes.emplace_back(screen->size().width(), screen->size().height());
    return modes;
}
}
