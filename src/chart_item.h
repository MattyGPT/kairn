#pragma once

// Lightweight HiDPI QQuickPaintedItem chart component for Storage Analytics
// (dedup funnel, per-source bars, 30-run trend) styled live with Theme colors.

#include <QColor>
#include <QQuickPaintedItem>
#include <QVariantList>

namespace kairn {

class StorageChartItem : public QQuickPaintedItem {
    Q_OBJECT
    Q_PROPERTY(QString chartType READ chartType WRITE setChartType NOTIFY changed)
    Q_PROPERTY(QVariantList series READ series WRITE setSeries NOTIFY changed)
    Q_PROPERTY(QColor accentColor READ accentColor WRITE setAccentColor NOTIFY changed)
    Q_PROPERTY(QColor secondaryColor READ secondaryColor WRITE setSecondaryColor NOTIFY changed)
    Q_PROPERTY(QColor successColor READ successColor WRITE setSuccessColor NOTIFY changed)
    Q_PROPERTY(QColor foregroundColor READ foregroundColor WRITE setForegroundColor NOTIFY changed)
    Q_PROPERTY(QColor mutedColor READ mutedColor WRITE setMutedColor NOTIFY changed)
    Q_PROPERTY(QColor trackColor READ trackColor WRITE setTrackColor NOTIFY changed)
    Q_PROPERTY(QString emptyLabel READ emptyLabel WRITE setEmptyLabel NOTIFY changed)

public:
    explicit StorageChartItem(QQuickItem *parent = nullptr);

    QString chartType() const { return m_chartType; }
    void setChartType(const QString &type);

    QVariantList series() const { return m_series; }
    void setSeries(const QVariantList &series);

    QColor accentColor() const { return m_accentColor; }
    void setAccentColor(const QColor &color);

    QColor secondaryColor() const { return m_secondaryColor; }
    void setSecondaryColor(const QColor &color);

    QColor successColor() const { return m_successColor; }
    void setSuccessColor(const QColor &color);

    QColor foregroundColor() const { return m_foregroundColor; }
    void setForegroundColor(const QColor &color);

    QColor mutedColor() const { return m_mutedColor; }
    void setMutedColor(const QColor &color);

    QColor trackColor() const { return m_trackColor; }
    void setTrackColor(const QColor &color);

    QString emptyLabel() const { return m_emptyLabel; }
    void setEmptyLabel(const QString &label);

    void paint(QPainter *painter) override;

signals:
    void changed();

private:
    void paintFunnel(QPainter *p, const QRectF &area) const;
    void paintSources(QPainter *p, const QRectF &area) const;
    void paintTrend(QPainter *p, const QRectF &area) const;

    QString m_chartType = QStringLiteral("funnel");
    QVariantList m_series;
    QColor m_accentColor = QColor("#FFD60A");
    QColor m_secondaryColor = QColor("#7aa2f7");
    QColor m_successColor = QColor("#9ece6a");
    QColor m_foregroundColor = QColor("#e6e6e9");
    QColor m_mutedColor = QColor("#71717a");
    QColor m_trackColor = QColor("#27272a");
    QString m_emptyLabel = QStringLiteral("No storage analytics available");
};

} // namespace kairn
