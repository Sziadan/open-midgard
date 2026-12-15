#pragma once
#include <QQuickItem>
#include <QDebug>

// Audit logical coordinates so the same checks apply at fractional scales.
static void AuditText(QQuickItem* parent, const QString& owner = {}) {
    if (!parent->isVisible() || parent->opacity() == 0) return;
    const auto path = parent->objectName().isEmpty() ? owner : parent->objectName();
    QList<QPair<QRectF,QString>> labels;
    for (auto* item : parent->childItems()) {
        if (!item->isVisible() || item->opacity()==0) continue;
        AuditText(item, path);
        if (!item->property("paintedWidth").isValid()) continue;
        const auto text=item->property("text").toString().simplified().left(42);
        if (text.isEmpty()) continue;
        const double w=item->property("paintedWidth").toDouble();
        const double h=item->property("paintedHeight").toDouble();
        const auto bounds=item->mapRectToItem(parent,item->boundingRect());
        if (w>item->width()+1 || h>item->height()+2 || item->property("truncated").toBool())
            qInfo()<<"fit"<<path<<text<<w<<h<<item->width()<<item->height();
        if (parent->width()>0 && bounds.right()>parent->width()+1 && !parent->clip())
            qInfo()<<"edge"<<path<<text<<bounds.right()<<parent->width();
        if (item->width()<=0 || item->height()<=0 || item->width()>w+6) continue;
        for (const auto& other : labels) {
            const auto overlap=other.first.intersected(bounds);
            if (overlap.width()>2 && overlap.height()>2) qInfo()<<"overlap"<<path<<text<<other.second;
        }
        labels.append({bounds,text});
    }
}
