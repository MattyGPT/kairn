#pragma once

// Qt list models backing Kairn's QML views (snapshots, directory entries,
// sources, runs, file versions). Owned by ui-worker in Stage 2B.

#include "core/types.h"

#include <QAbstractListModel>
#include <QList>

namespace kairn {

class SnapshotListModel : public QAbstractListModel {
    Q_OBJECT

public:
    enum Roles {
        IdRole = Qt::UserRole + 1,
        RootObjectIdRole,
        SourcePathRole,
        StartTimeRole,
        TotalSizeBytesRole,
        NewDataBytesRole,
        IncompleteRole,
        IsLatestRole,
        PinsRole,
        RetentionReasonsRole,
    };

    explicit SnapshotListModel(QObject *parent = nullptr);

    int rowCount(const QModelIndex &parent = QModelIndex()) const override;
    QVariant data(const QModelIndex &index, int role = Qt::DisplayRole) const override;
    QHash<int, QByteArray> roleNames() const override;

    void setSnapshots(const QList<SnapshotInfo> &snapshots);
    const QList<SnapshotInfo> &snapshots() const { return m_items; }

private:
    QList<SnapshotInfo> m_items;
};

class DirEntryListModel : public QAbstractListModel {
    Q_OBJECT

public:
    enum Roles {
        NameRole = Qt::UserRole + 1,
        FullPathRole,
        ObjectIdRole,
        TypeRole,
        IsDirRole,
        SizeBytesRole,
        ModTimeRole,
        PermissionsRole,
    };

    explicit DirEntryListModel(QObject *parent = nullptr);

    int rowCount(const QModelIndex &parent = QModelIndex()) const override;
    QVariant data(const QModelIndex &index, int role = Qt::DisplayRole) const override;
    QHash<int, QByteArray> roleNames() const override;

    void setEntries(const QList<DirEntry> &entries);
    const QList<DirEntry> &entries() const { return m_items; }

private:
    QList<DirEntry> m_items;
};

} // namespace kairn
