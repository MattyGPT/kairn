#include "models.h"

namespace kairn {

SnapshotListModel::SnapshotListModel(QObject *parent) : QAbstractListModel(parent) {}

int SnapshotListModel::rowCount(const QModelIndex &parent) const {
    return parent.isValid() ? 0 : static_cast<int>(m_items.size());
}

QVariant SnapshotListModel::data(const QModelIndex &index, int role) const {
    if (!index.isValid() || index.row() < 0 || index.row() >= m_items.size())
        return {};
    const auto &s = m_items.at(index.row());
    switch (role) {
    case IdRole:
        return s.id;
    case RootObjectIdRole:
        return s.rootObjectId;
    case SourcePathRole:
        return s.sourcePath;
    case StartTimeRole:
        return s.startTime;
    case TotalSizeBytesRole:
        return s.totalSizeBytes;
    case NewDataBytesRole:
        return s.newDataBytes;
    case IncompleteRole:
        return s.incomplete;
    case IsLatestRole:
        return s.isLatest;
    case PinsRole:
        return s.pins;
    case RetentionReasonsRole:
        return s.retentionReasons;
    default:
        return {};
    }
}

QHash<int, QByteArray> SnapshotListModel::roleNames() const {
    return {
        {IdRole, "snapshotId"},
        {RootObjectIdRole, "rootObjectId"},
        {SourcePathRole, "sourcePath"},
        {StartTimeRole, "startTime"},
        {TotalSizeBytesRole, "totalSizeBytes"},
        {NewDataBytesRole, "newDataBytes"},
        {IncompleteRole, "incomplete"},
        {IsLatestRole, "isLatest"},
        {PinsRole, "pins"},
        {RetentionReasonsRole, "retentionReasons"},
    };
}

void SnapshotListModel::setSnapshots(const QList<SnapshotInfo> &snapshots) {
    beginResetModel();
    m_items = snapshots;
    endResetModel();
}

DirEntryListModel::DirEntryListModel(QObject *parent) : QAbstractListModel(parent) {}

int DirEntryListModel::rowCount(const QModelIndex &parent) const {
    return parent.isValid() ? 0 : static_cast<int>(m_items.size());
}

QVariant DirEntryListModel::data(const QModelIndex &index, int role) const {
    if (!index.isValid() || index.row() < 0 || index.row() >= m_items.size())
        return {};
    const auto &e = m_items.at(index.row());
    switch (role) {
    case NameRole:
        return e.name;
    case FullPathRole:
        return e.fullPath;
    case ObjectIdRole:
        return e.objectId;
    case TypeRole:
        return e.type;
    case IsDirRole:
        return e.isDir();
    case SizeBytesRole:
        return e.sizeBytes;
    case ModTimeRole:
        return e.modTime;
    case PermissionsRole:
        return e.permissions;
    default:
        return {};
    }
}

QHash<int, QByteArray> DirEntryListModel::roleNames() const {
    return {
        {NameRole, "name"},
        {FullPathRole, "fullPath"},
        {ObjectIdRole, "objectId"},
        {TypeRole, "entryType"},
        {IsDirRole, "isDir"},
        {SizeBytesRole, "sizeBytes"},
        {ModTimeRole, "modTime"},
        {PermissionsRole, "permissions"},
    };
}

void DirEntryListModel::setEntries(const QList<DirEntry> &entries) {
    beginResetModel();
    m_items = entries;
    endResetModel();
}

} // namespace kairn
