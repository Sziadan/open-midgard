#pragma once

#include <QCoreApplication>
#include <QMouseEvent>
#include <QQuickWindow>

// Send one hover exit when native UI takes over, including after a captured drag.
class QtPanelHover {
public:
    void noteDeliveredMove() { m_inside = true; }

    void update(QQuickWindow* window, bool overPanel, QPointF scenePosition)
    {
        if (!window || (!overPanel && !m_inside)) return;
        m_inside = overPanel;
        const QPointF point = overPanel ? scenePosition : QPointF(-1, -1);
        QMouseEvent move(QEvent::MouseMove, point, point, Qt::NoButton, Qt::NoButton, Qt::NoModifier);
        QCoreApplication::sendEvent(window, &move);
    }

private:
    bool m_inside = false;
};
