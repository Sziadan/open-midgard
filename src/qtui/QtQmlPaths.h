#pragma once
#include <QCoreApplication>
#include <QDir>
#include <QLibraryInfo>
#include <QQmlEngine>

namespace ro::qtui {
inline QString QmlImports()
{
#ifdef Q_OS_MACOS
    // Homebrew Qt may report share/qt/qml even for a relocated app.
    return QDir::cleanPath(QCoreApplication::applicationDirPath() + QStringLiteral("/../Resources/qml"));
#else
    return QLibraryInfo::path(QLibraryInfo::QmlImportsPath);
#endif
}

inline void ConfigureImports(QQmlEngine& engine)
{
#ifdef Q_OS_MACOS
    engine.addImportPath(QmlImports());
#else
    Q_UNUSED(engine);
#endif
}
}
