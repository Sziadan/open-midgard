#pragma once

#include <QCursor>
#include <QEvent>
#include <QPointer>
#include <QQuickRenderControl>
#include <QWindow>

// Quick renders to a texture, but input focus belongs to the game window
// displaying that texture. Both use the same client origin.
class QtOverlayRenderControl final : public QQuickRenderControl {
public:
    explicit QtOverlayRenderControl(QWindow* host) : m_host(host)
    {
        if (host) {
            host->setCursor(Qt::BlankCursor);
            host->installEventFilter(this);
        }
    }

    QWindow* renderWindow(QPoint* offset) override
    {
        if (offset) *offset = {};
        return m_host.data();
    }

private:
    // Quick applies its hover cursor to renderWindow(), including an arrow
    // when leaving a control. Only the game draws a pointer in this window.
    bool eventFilter(QObject* object, QEvent* event) override
    {
        if (event->type() == QEvent::CursorChange && object == m_host
            && m_host->cursor().shape() != Qt::BlankCursor)
            m_host->setCursor(Qt::BlankCursor);
        return false;
    }

    QPointer<QWindow> m_host;
};
