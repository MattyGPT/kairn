#include "chart_item.h"

#include <QPainter>

namespace kairn {

StorageChartItem::StorageChartItem(QQuickItem *parent) : QQuickPaintedItem(parent) {
    setAntialiasing(true);
}

void StorageChartItem::setChartType(const QString &type) {
    if (m_chartType == type)
        return;
    m_chartType = type;
    emit changed();
    update();
}

void StorageChartItem::setSeries(const QVariantList &series) {
    m_series = series;
    emit changed();
    update();
}

void StorageChartItem::setAccentColor(const QColor &color) {
    if (m_accentColor == color)
        return;
    m_accentColor = color;
    emit changed();
    update();
}

void StorageChartItem::setForegroundColor(const QColor &color) {
    if (m_foregroundColor == color)
        return;
    m_foregroundColor = color;
    emit changed();
    update();
}

void StorageChartItem::setMutedColor(const QColor &color) {
    if (m_mutedColor == color)
        return;
    m_mutedColor = color;
    emit changed();
    update();
}

void StorageChartItem::setTrackColor(const QColor &color) {
    if (m_trackColor == color)
        return;
    m_trackColor = color;
    emit changed();
    update();
}

void StorageChartItem::paint(QPainter *painter) {
    if (!painter)
        return;
    painter->setRenderHint(QPainter::Antialiasing, true);
    painter->fillRect(boundingRect(), Qt::transparent);
}

} // namespace kairn
