#include "chart_item.h"

#include "models.h"

#include <QFontMetricsF>
#include <QLinearGradient>
#include <QPainter>
#include <QPainterPath>
#include <QVariantMap>
#include <algorithm>
#include <cmath>

namespace kairn {

StorageChartItem::StorageChartItem(QQuickItem *parent) : QQuickPaintedItem(parent) {
    setAntialiasing(true);
    setRenderTarget(QQuickPaintedItem::Image);
}

void StorageChartItem::setChartType(const QString &type) {
    if (m_chartType == type)
        return;
    m_chartType = type;
    emit changed();
    update();
}

void StorageChartItem::setSeries(const QVariantList &series) {
    if (m_series == series)
        return;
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

void StorageChartItem::setSecondaryColor(const QColor &color) {
    if (m_secondaryColor == color)
        return;
    m_secondaryColor = color;
    emit changed();
    update();
}

void StorageChartItem::setSuccessColor(const QColor &color) {
    if (m_successColor == color)
        return;
    m_successColor = color;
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

void StorageChartItem::setEmptyLabel(const QString &label) {
    if (m_emptyLabel == label)
        return;
    m_emptyLabel = label;
    emit changed();
    update();
}

void StorageChartItem::paint(QPainter *painter) {
    if (!painter || width() <= 4 || height() <= 4)
        return;
    painter->save();
    painter->setRenderHint(QPainter::Antialiasing, true);
    painter->setRenderHint(QPainter::TextAntialiasing, true);

    const QRectF area(4, 4, width() - 8, height() - 8);
    if (m_series.isEmpty()) {
        QFont f = painter->font();
        f.setPixelSize(12);
        painter->setFont(f);
        painter->setPen(m_mutedColor);
        painter->drawText(area, Qt::AlignCenter, m_emptyLabel);
        painter->restore();
        return;
    }

    if (m_chartType == QStringLiteral("sources"))
        paintSources(painter, area);
    else if (m_chartType == QStringLiteral("trend"))
        paintTrend(painter, area);
    else
        paintFunnel(painter, area);

    painter->restore();
}

void StorageChartItem::paintFunnel(QPainter *p, const QRectF &area) const {
    const int n = m_series.size();
    double maxVal = 1.0;
    for (const QVariant &v : m_series) {
        const double val = v.toMap().value(QStringLiteral("value")).toDouble();
        maxVal = std::max(maxVal, val);
    }

    const qreal rowHeight = std::max<qreal>(28.0, area.height() / std::max(1, n));
    const qreal labelWidth = std::min<qreal>(120.0, area.width() * 0.28);
    const qreal valueWidth = std::min<qreal>(120.0, area.width() * 0.28);
    const qreal barLeft = area.left() + labelWidth + 8.0;
    const qreal barWidth = std::max<qreal>(40.0, area.width() - labelWidth - valueWidth - 16.0);

    QFont labelFont = p->font();
    labelFont.setPixelSize(12);
    QFont valueFont = labelFont;
    valueFont.setBold(true);

    const QList<QColor> stageColors = {
        m_mutedColor,
        m_secondaryColor,
        m_accentColor,
        m_successColor,
    };

    for (int i = 0; i < n; ++i) {
        const QVariantMap item = m_series.at(i).toMap();
        const QString label = item.value(QStringLiteral("label")).toString();
        const double value = std::max(0.0, item.value(QStringLiteral("value")).toDouble());
        const QString display = item.value(QStringLiteral("display")).toString();
        const QString badge = item.value(QStringLiteral("badge")).toString();

        const qreal y = area.top() + i * rowHeight;
        const qreal barH = std::min<qreal>(16.0, rowHeight - 12.0);
        const qreal barY = y + (rowHeight - barH) * 0.5;

        // Left label
        p->setFont(labelFont);
        p->setPen(m_foregroundColor);
        const QRectF lblRect(area.left(), y, labelWidth, rowHeight);
        p->drawText(lblRect, Qt::AlignVCenter | Qt::AlignLeft,
                    QFontMetricsF(labelFont).elidedText(label, Qt::ElideRight, labelWidth));

        // Track
        const QRectF trackRect(barLeft, barY, barWidth, barH);
        p->setPen(Qt::NoPen);
        p->setBrush(m_trackColor);
        p->drawRoundedRect(trackRect, 4.0, 4.0);

        // Filled bar
        const qreal frac = std::clamp(value / maxVal, 0.0, 1.0);
        const qreal fillW = std::max<qreal>(frac > 0.0 ? 6.0 : 0.0, barWidth * frac);
        QColor barColor = stageColors.at(i % stageColors.size());
        if (i == 0) {
            barColor = m_mutedColor;
            barColor.setAlphaF(0.65);
        }
        p->setBrush(barColor);
        if (fillW > 0.0)
            p->drawRoundedRect(QRectF(barLeft, barY, fillW, barH), 4.0, 4.0);

        // Right value + optional savings badge
        p->setFont(valueFont);
        p->setPen(i == n - 1 ? m_successColor : m_foregroundColor);
        const QString rightText = badge.isEmpty() ? display : QStringLiteral("%1 (%2)").arg(display, badge);
        const QRectF valRect(barLeft + barWidth + 8.0, y, valueWidth, rowHeight);
        p->drawText(valRect, Qt::AlignVCenter | Qt::AlignRight,
                    QFontMetricsF(valueFont).elidedText(rightText, Qt::ElideLeft, valueWidth));
    }
}

void StorageChartItem::paintSources(QPainter *p, const QRectF &area) const {
    const int n = m_series.size();
    double maxVal = 1.0;
    for (const QVariant &v : m_series) {
        const QVariantMap m = v.toMap();
        maxVal = std::max(maxVal, std::max(m.value(QStringLiteral("logical")).toDouble(),
                                           m.value(QStringLiteral("stored")).toDouble()));
    }

    const qreal rowHeight = std::max<qreal>(30.0, area.height() / std::max(1, n));
    const qreal labelWidth = std::min<qreal>(170.0, area.width() * 0.36);
    const qreal valueWidth = std::min<qreal>(105.0, area.width() * 0.24);
    const qreal barLeft = area.left() + labelWidth + 8.0;
    const qreal barWidth = std::max<qreal>(40.0, area.width() - labelWidth - valueWidth - 16.0);

    QFont labelFont = p->font();
    labelFont.setPixelSize(12);
    QFont valFont = labelFont;
    valFont.setBold(true);

    for (int i = 0; i < n; ++i) {
        const QVariantMap m = m_series.at(i).toMap();
        const QString label = m.value(QStringLiteral("label")).toString();
        const double logical = std::max(0.0, m.value(QStringLiteral("logical")).toDouble());
        const double stored = std::max(0.0, m.value(QStringLiteral("stored")).toDouble());
        const QString display = m.value(QStringLiteral("display")).toString();

        const qreal y = area.top() + i * rowHeight;
        const qreal barH = std::min<qreal>(14.0, rowHeight - 14.0);
        const qreal barY = y + (rowHeight - barH) * 0.5;

        p->setFont(labelFont);
        p->setPen(m_foregroundColor);
        p->drawText(QRectF(area.left(), y, labelWidth, rowHeight), Qt::AlignVCenter | Qt::AlignLeft,
                    QFontMetricsF(labelFont).elidedText(label, Qt::ElideMiddle, labelWidth));

        p->setPen(Qt::NoPen);
        p->setBrush(m_trackColor);
        p->drawRoundedRect(QRectF(barLeft, barY, barWidth, barH), 4.0, 4.0);

        // Logical bar (subtle secondary)
        if (logical > 0.0) {
            QColor logicalColor = m_secondaryColor;
            logicalColor.setAlphaF(0.35);
            p->setBrush(logicalColor);
            const qreal w = std::max<qreal>(4.0, barWidth * std::clamp(logical / maxVal, 0.0, 1.0));
            p->drawRoundedRect(QRectF(barLeft, barY, w, barH), 4.0, 4.0);
        }

        // Stored bar (foreground accent)
        if (stored > 0.0) {
            p->setBrush(m_accentColor);
            const qreal w = std::max<qreal>(4.0, barWidth * std::clamp(stored / maxVal, 0.0, 1.0));
            p->drawRoundedRect(QRectF(barLeft, barY, w, barH), 4.0, 4.0);
        }

        p->setFont(valFont);
        p->setPen(m_mutedColor);
        p->drawText(QRectF(barLeft + barWidth + 8.0, y, valueWidth, rowHeight), Qt::AlignVCenter | Qt::AlignRight,
                    QFontMetricsF(valFont).elidedText(display, Qt::ElideLeft, valueWidth));
    }
}

void StorageChartItem::paintTrend(QPainter *p, const QRectF &area) const {
    const int n = m_series.size();
    const qreal leftPad = 56.0;
    const qreal rightPad = 12.0;
    const qreal topPad = 12.0;
    const qreal bottomPad = 24.0;
    const QRectF plot(area.left() + leftPad, area.top() + topPad,
                      std::max<qreal>(40.0, area.width() - leftPad - rightPad),
                      std::max<qreal>(40.0, area.height() - topPad - bottomPad));

    double maxVal = 1.0;
    for (const QVariant &v : m_series) {
        const QVariantMap m = v.toMap();
        maxVal = std::max(maxVal, std::max(m.value(QStringLiteral("stored")).toDouble(),
                                           m.value(QStringLiteral("logical")).toDouble()));
    }
    maxVal *= 1.12; // headroom

    QFont axisFont = p->font();
    axisFont.setPixelSize(10);
    p->setFont(axisFont);

    // Subtle horizontal gridlines (3 ticks: 0, 50%, 100%)
    QColor gridColor = m_trackColor;
    gridColor.setAlphaF(0.9);
    for (int step = 0; step <= 2; ++step) {
        const qreal frac = step / 2.0;
        const qreal y = plot.bottom() - frac * plot.height();
        p->setPen(QPen(gridColor, 1.0, Qt::DashLine));
        p->drawLine(QPointF(plot.left(), y), QPointF(plot.right(), y));

        p->setPen(m_mutedColor);
        const QString tickLabel = formatBytes(static_cast<qint64>(maxVal * frac));
        p->drawText(QRectF(area.left(), y - 8.0, leftPad - 6.0, 16.0), Qt::AlignVCenter | Qt::AlignRight, tickLabel);
    }

    auto xFor = [&](int i) -> qreal {
        if (n <= 1)
            return plot.left() + plot.width() * 0.5;
        return plot.left() + (plot.width() * i) / (n - 1);
    };
    auto yFor = [&](double val) -> qreal {
        const qreal frac = std::clamp(val / maxVal, 0.0, 1.0);
        return plot.bottom() - frac * plot.height();
    };

    // Optional logical line (subtle dashed)
    QPainterPath logicalPath;
    bool hasLogical = false;
    for (int i = 0; i < n; ++i) {
        const double val = m_series.at(i).toMap().value(QStringLiteral("logical")).toDouble();
        if (val > 0.0)
            hasLogical = true;
        const QPointF pt(xFor(i), yFor(val));
        if (i == 0)
            logicalPath.moveTo(pt);
        else
            logicalPath.lineTo(pt);
    }
    if (hasLogical) {
        QColor logicalStroke = m_secondaryColor;
        logicalStroke.setAlphaF(0.6);
        p->setPen(QPen(logicalStroke, 1.5, Qt::DashLine));
        p->setBrush(Qt::NoBrush);
        p->drawPath(logicalPath);
    }

    // Stored area + solid line
    QPainterPath storedLine;
    QPainterPath storedFill;
    for (int i = 0; i < n; ++i) {
        const double val = m_series.at(i).toMap().value(QStringLiteral("stored")).toDouble();
        const QPointF pt(xFor(i), yFor(val));
        if (i == 0) {
            storedLine.moveTo(pt);
            storedFill.moveTo(QPointF(pt.x(), plot.bottom()));
            storedFill.lineTo(pt);
        } else {
            storedLine.lineTo(pt);
            storedFill.lineTo(pt);
        }
    }
    storedFill.lineTo(QPointF(xFor(n - 1), plot.bottom()));
    storedFill.closeSubpath();

    QLinearGradient grad(plot.topLeft(), plot.bottomLeft());
    QColor topFill = m_accentColor;
    topFill.setAlphaF(0.32);
    QColor botFill = m_accentColor;
    botFill.setAlphaF(0.02);
    grad.setColorAt(0.0, topFill);
    grad.setColorAt(1.0, botFill);

    p->setPen(Qt::NoPen);
    p->setBrush(grad);
    p->drawPath(storedFill);

    p->setPen(QPen(m_accentColor, 2.2, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
    p->setBrush(Qt::NoBrush);
    p->drawPath(storedLine);

    // Endpoint dot
    if (n > 0) {
        const double lastVal = m_series.last().toMap().value(QStringLiteral("stored")).toDouble();
        const QPointF endPt(xFor(n - 1), yFor(lastVal));
        p->setPen(Qt::NoPen);
        p->setBrush(m_accentColor);
        p->drawEllipse(endPt, 3.5, 3.5);
    }

    // X-axis start / mid / end labels
    p->setPen(m_mutedColor);
    const QString firstLabel = m_series.first().toMap().value(QStringLiteral("label")).toString();
    const QString midLabel = m_series.at(n / 2).toMap().value(QStringLiteral("label")).toString();
    const QString lastLabel = m_series.last().toMap().value(QStringLiteral("label")).toString();
    p->drawText(QRectF(plot.left(), plot.bottom() + 4.0, 80.0, 16.0), Qt::AlignLeft | Qt::AlignVCenter, firstLabel);
    if (n >= 3) {
        p->drawText(QRectF(plot.center().x() - 40.0, plot.bottom() + 4.0, 80.0, 16.0),
                    Qt::AlignHCenter | Qt::AlignVCenter, midLabel);
    }
    if (n >= 2) {
        p->drawText(QRectF(plot.right() - 80.0, plot.bottom() + 4.0, 80.0, 16.0), Qt::AlignRight | Qt::AlignVCenter,
                    lastLabel);
    }
}

} // namespace kairn
