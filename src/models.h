#pragma once

// Qt list models backing Kairn's QML views (snapshots, directory entries,
// file versions, sources, backup runs, filterable log lines, profiles).

#include "core/types.h"

#include <QAbstractListModel>
#include <QList>
#include <QSet>
#include <QString>
#include <QStringList>
#include <QVariantMap>

namespace kairn {

// Human-readable byte and duration formatting utilities shared across UI & CLI.
QString formatBytes(qint64 bytes);
QString formatDuration(qint64 seconds);
QString formatRelativeTime(const QDateTime &dt, const QDateTime &now = QDateTime::currentDateTime());
QString formatTimestamp(const QDateTime &dt);
QString dateGroupFor(const QDateTime &dt, const QDateTime &now = QDateTime::currentDateTime());

class SnapshotListModel : public QAbstractListModel {
    Q_OBJECT
    Q_PROPERTY(int count READ count NOTIFY countChanged)

public:
    enum Roles {
        IdRole = Qt::UserRole + 1,
        RootObjectIdRole,
        SourcePathRole,
        SourceLabelRole,
        StartTimeRole,
        StartTimeTextRole,
        DateGroupRole,
        DurationSecRole,
        DurationTextRole,
        TotalSizeBytesRole,
        SizeTextRole,
        NewDataBytesRole,
        DeltaTextRole,
        TotalFileCountRole,
        ErrorCountRole,
        IncompleteRole,
        IsLatestRole,
        IsPinnedRole,
        PinsRole,
        RetentionReasonsRole,
    };

    explicit SnapshotListModel(QObject *parent = nullptr);

    int rowCount(const QModelIndex &parent = QModelIndex()) const override;
    QVariant data(const QModelIndex &index, int role = Qt::DisplayRole) const override;
    QHash<int, QByteArray> roleNames() const override;

    int count() const { return m_filtered.size(); }

    void setSnapshots(const QList<SnapshotInfo> &snapshots);
    void setSourceFilter(const QString &sourcePath);
    QString sourceFilter() const { return m_sourceFilter; }

    const QList<SnapshotInfo> &allSnapshots() const { return m_all; }
    const QList<SnapshotInfo> &filteredSnapshots() const { return m_filtered; }

    Q_INVOKABLE QVariantMap get(int index) const;
    int indexOfId(const QString &id) const;

signals:
    void countChanged();

private:
    void rebuildFilter();

    QList<SnapshotInfo> m_all;
    QList<SnapshotInfo> m_filtered;
    QString m_sourceFilter;
};

class DirEntryListModel : public QAbstractListModel {
    Q_OBJECT
    Q_PROPERTY(int count READ count NOTIFY countChanged)
    Q_PROPERTY(int checkedCount READ checkedCount NOTIFY selectionChanged)
    Q_PROPERTY(qint64 checkedBytes READ checkedBytes NOTIFY selectionChanged)
    Q_PROPERTY(QString checkedBytesText READ checkedBytesText NOTIFY selectionChanged)

public:
    enum Roles {
        NameRole = Qt::UserRole + 1,
        FullPathRole,
        ObjectIdRole,
        TypeRole,
        IsDirRole,
        IsSymlinkRole,
        SizeBytesRole,
        SizeTextRole,
        ModTimeRole,
        ModTimeTextRole,
        PermissionsRole,
        CheckedRole,
    };

    explicit DirEntryListModel(QObject *parent = nullptr);

    int rowCount(const QModelIndex &parent = QModelIndex()) const override;
    QVariant data(const QModelIndex &index, int role = Qt::DisplayRole) const override;
    QHash<int, QByteArray> roleNames() const override;

    int count() const { return m_filtered.size(); }
    int checkedCount() const { return m_checkedPaths.size(); }
    qint64 checkedBytes() const;
    QString checkedBytesText() const { return formatBytes(checkedBytes()); }

    void setEntries(const QList<DirEntry> &entries);
    void setFilterText(const QString &filter);
    QString filterText() const { return m_filter; }

    const QList<DirEntry> &entries() const { return m_all; }
    QList<DirEntry> checkedEntries() const;

    Q_INVOKABLE QVariantMap get(int index) const;
    Q_INVOKABLE void toggleChecked(int index);
    Q_INVOKABLE void setChecked(int index, bool checked);
    Q_INVOKABLE void clearSelection();
    Q_INVOKABLE void selectAllVisible();

signals:
    void countChanged();
    void selectionChanged();

private:
    void rebuildFilter();

    QList<DirEntry> m_all;
    QList<DirEntry> m_filtered;
    QSet<QString> m_checkedPaths;
    QString m_filter;
};

using DirEntryModel = DirEntryListModel;

class FileVersionModel : public QAbstractListModel {
    Q_OBJECT
    Q_PROPERTY(int count READ count NOTIFY countChanged)

public:
    enum Roles {
        SnapshotIdRole = Qt::UserRole + 1,
        RootObjectIdRole,
        ObjectIdRole,
        SnapshotTimeRole,
        SnapshotTimeTextRole,
        ModTimeRole,
        ModTimeTextRole,
        SizeBytesRole,
        SizeTextRole,
        ChangedFromPreviousRole,
        PinsRole,
    };

    explicit FileVersionModel(QObject *parent = nullptr);

    int rowCount(const QModelIndex &parent = QModelIndex()) const override;
    QVariant data(const QModelIndex &index, int role = Qt::DisplayRole) const override;
    QHash<int, QByteArray> roleNames() const override;

    int count() const { return m_items.size(); }

    void setVersions(const QList<FileVersion> &versions);
    const QList<FileVersion> &versions() const { return m_items; }

    Q_INVOKABLE QVariantMap get(int index) const;

signals:
    void countChanged();

private:
    QList<FileVersion> m_items;
};

class SourceListModel : public QAbstractListModel {
    Q_OBJECT
    Q_PROPERTY(int count READ count NOTIFY countChanged)

public:
    enum Roles {
        PathRole = Qt::UserRole + 1,
        DisplayNameRole,
        IsNetworkRole,
        SkipWhenOfflineRole,
        MountPointRole,
        HealthStateRole,
        ExistsLocallyRole,
        SnapshotCountRole,
        LatestSizeBytesRole,
        SizeTextRole,
        LatestSnapshotTimeRole,
        LatestSnapshotTextRole,
        LatestSnapshotIdRole,
        StagedStatusRole,
    };

    explicit SourceListModel(QObject *parent = nullptr);

    int rowCount(const QModelIndex &parent = QModelIndex()) const override;
    QVariant data(const QModelIndex &index, int role = Qt::DisplayRole) const override;
    QHash<int, QByteArray> roleNames() const override;

    int count() const { return m_items.size(); }

    void setSources(const QList<SourceEntry> &sources, const QSet<QString> &stagedAdds = {},
                    const QSet<QString> &stagedRemovals = {});
    const QList<SourceEntry> &sources() const { return m_items; }

    Q_INVOKABLE QVariantMap get(int index) const;

signals:
    void countChanged();

private:
    QList<SourceEntry> m_items;
    QSet<QString> m_stagedAdds;
    QSet<QString> m_stagedRemovals;
};

class BackupRunModel : public QAbstractListModel {
    Q_OBJECT
    Q_PROPERTY(int count READ count NOTIFY countChanged)

public:
    enum Roles {
        IdRole = Qt::UserRole + 1,
        StartTimeRole,
        StartTimeTextRole,
        RelativeTimeTextRole,
        DurationSecRole,
        DurationTextRole,
        TriggerRole,
        OutcomeRole,
        SummaryRole,
        BytesUploadedRole,
        BytesTextRole,
        FilesProcessedRole,
        ErrorCountRole,
        LogTextRole,
    };

    explicit BackupRunModel(QObject *parent = nullptr);

    int rowCount(const QModelIndex &parent = QModelIndex()) const override;
    QVariant data(const QModelIndex &index, int role = Qt::DisplayRole) const override;
    QHash<int, QByteArray> roleNames() const override;

    int count() const { return m_items.size(); }

    void setRuns(const QList<BackupRun> &runs, int maxItems = -1);
    const QList<BackupRun> &runs() const { return m_items; }

    Q_INVOKABLE QVariantMap get(int index) const;

signals:
    void countChanged();

private:
    QList<BackupRun> m_items;
};

class LogLineModel : public QAbstractListModel {
    Q_OBJECT
    Q_PROPERTY(int count READ count NOTIFY countChanged)
    Q_PROPERTY(int totalCount READ totalCount NOTIFY countChanged)

public:
    enum Roles {
        LineNumberRole = Qt::UserRole + 1,
        TextRole,
        LevelRole,
    };

    struct Line {
        int number = 0;
        QString text;
        QString level; // "info", "warning", "error"
    };

    explicit LogLineModel(QObject *parent = nullptr);

    int rowCount(const QModelIndex &parent = QModelIndex()) const override;
    QVariant data(const QModelIndex &index, int role = Qt::DisplayRole) const override;
    QHash<int, QByteArray> roleNames() const override;

    int count() const { return m_filtered.size(); }
    int totalCount() const { return m_all.size(); }

    void setLogText(const QString &logText);
    void appendLine(const QString &line);
    void setFilter(const QString &level, const QString &search);
    QString filteredText() const;
    QString fullText() const;

signals:
    void countChanged();

private:
    static QString classifyLine(const QString &line);
    void rebuildFilter();

    QList<Line> m_all;
    QList<Line> m_filtered;
    QString m_levelFilter = QStringLiteral("all");
    QString m_searchFilter;
};

class ProfileListModel : public QAbstractListModel {
    Q_OBJECT
    Q_PROPERTY(int count READ count NOTIFY countChanged)

public:
    enum Roles {
        IdRole = Qt::UserRole + 1,
        NameRole,
        ModeRole,
        ConfigPathRole,
        ServiceNameRole,
        TimerNameRole,
        WrapperScriptPathRole,
        AutoDiscoveredRole,
        ReadOnlyWrapperRole,
        IsActiveRole,
    };

    explicit ProfileListModel(QObject *parent = nullptr);

    int rowCount(const QModelIndex &parent = QModelIndex()) const override;
    QVariant data(const QModelIndex &index, int role = Qt::DisplayRole) const override;
    QHash<int, QByteArray> roleNames() const override;

    int count() const { return m_items.size(); }

    void setProfiles(const QList<Profile> &profiles, const QString &activeId);
    const QList<Profile> &profiles() const { return m_items; }

    Q_INVOKABLE QVariantMap get(int index) const;

signals:
    void countChanged();

private:
    QList<Profile> m_items;
    QString m_activeId;
};

} // namespace kairn
