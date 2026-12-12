#include "models.h"

#include <QDir>
#include <QFileInfo>
#include <QLocale>
#include <algorithm>
#include <cmath>

namespace kairn {

QString formatBytes(qint64 bytes) {
    if (bytes < 0)
        return QStringLiteral("—");
    if (bytes == 0)
        return QStringLiteral("0 B");
    static const char *kUnits[] = {"B", "KB", "MB", "GB", "TB", "PB"};
    double val = static_cast<double>(bytes);
    int unit = 0;
    while (val >= 1024.0 && unit < 5) {
        val /= 1024.0;
        ++unit;
    }
    const int decimals = (unit == 0) ? 0 : (val >= 100.0 ? 0 : (val >= 10.0 ? 1 : 2));
    return QStringLiteral("%1 %2").arg(QString::number(val, 'f', decimals), QLatin1String(kUnits[unit]));
}

QString formatDuration(qint64 seconds) {
    if (seconds < 0)
        return QStringLiteral("—");
    if (seconds < 60)
        return QStringLiteral("%1s").arg(seconds);
    const qint64 mins = seconds / 60;
    const qint64 secs = seconds % 60;
    if (mins < 60)
        return secs > 0 ? QStringLiteral("%1m %2s").arg(mins).arg(secs) : QStringLiteral("%1m").arg(mins);
    const qint64 hrs = mins / 60;
    const qint64 remMins = mins % 60;
    return remMins > 0 ? QStringLiteral("%1h %2m").arg(hrs).arg(remMins) : QStringLiteral("%1h").arg(hrs);
}

QString formatRelativeTime(const QDateTime &dt, const QDateTime &now) {
    if (!dt.isValid())
        return QStringLiteral("—");
    const qint64 diff = dt.secsTo(now);
    if (diff < 0) {
        const qint64 ahead = -diff;
        if (ahead < 60)
            return QStringLiteral("in <1m");
        if (ahead < 3600)
            return QStringLiteral("in %1m").arg(ahead / 60);
        if (ahead < 86400)
            return QStringLiteral("in %1h %2m").arg(ahead / 3600).arg((ahead % 3600) / 60);
        return QStringLiteral("in %1d").arg(ahead / 86400);
    }
    if (diff < 60)
        return QStringLiteral("just now");
    if (diff < 3600)
        return QStringLiteral("%1m ago").arg(diff / 60);
    if (diff < 86400)
        return QStringLiteral("%1h ago").arg(diff / 3600);
    const qint64 days = diff / 86400;
    if (days == 1)
        return QStringLiteral("Yesterday");
    if (days < 30)
        return QStringLiteral("%1d ago").arg(days);
    return dt.toLocalTime().toString(QStringLiteral("yyyy-MM-dd"));
}

QString formatTimestamp(const QDateTime &dt) {
    if (!dt.isValid())
        return QStringLiteral("—");
    return dt.toLocalTime().toString(QStringLiteral("yyyy-MM-dd HH:mm"));
}

QString dateGroupFor(const QDateTime &dt, const QDateTime &now) {
    if (!dt.isValid())
        return QStringLiteral("Earlier");
    const QDate localDate = dt.toLocalTime().date();
    const QDate today = now.toLocalTime().date();
    if (localDate == today)
        return QStringLiteral("Today");
    if (localDate == today.addDays(-1))
        return QStringLiteral("Yesterday");
    return QStringLiteral("Earlier");
}

// ---------------------------------------------------------------------------
// SnapshotListModel
// ---------------------------------------------------------------------------

SnapshotListModel::SnapshotListModel(QObject *parent) : QAbstractListModel(parent) {}

int SnapshotListModel::rowCount(const QModelIndex &parent) const {
    return parent.isValid() ? 0 : m_filtered.size();
}

QVariant SnapshotListModel::data(const QModelIndex &index, int role) const {
    if (!index.isValid() || index.row() < 0 || index.row() >= m_filtered.size())
        return {};
    const auto &s = m_filtered.at(index.row());
    switch (role) {
    case IdRole:
        return s.id;
    case RootObjectIdRole:
        return s.rootObjectId;
    case SourcePathRole:
        return s.sourcePath;
    case SourceLabelRole: {
        const QString base = QFileInfo(s.sourcePath).fileName();
        return base.isEmpty() ? s.sourcePath : base;
    }
    case StartTimeRole:
        return s.startTime;
    case StartTimeTextRole:
        return formatTimestamp(s.startTime);
    case DateGroupRole:
        return dateGroupFor(s.startTime);
    case DurationSecRole:
        return s.durationSec;
    case DurationTextRole:
        return formatDuration(s.durationSec);
    case TotalSizeBytesRole:
        return s.totalSizeBytes;
    case SizeTextRole:
        return formatBytes(s.totalSizeBytes);
    case NewDataBytesRole:
        return s.newDataBytes;
    case DeltaTextRole:
        return s.newDataBytes > 0 ? QStringLiteral("+%1").arg(formatBytes(s.newDataBytes)) : QStringLiteral("0 B");
    case TotalFileCountRole:
        return s.totalFileCount;
    case ErrorCountRole:
        return s.errorCount;
    case IncompleteRole:
        return s.incomplete;
    case IsLatestRole:
        return s.isLatest;
    case IsPinnedRole:
        return !s.pins.isEmpty();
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
        {IdRole, "id"},
        {RootObjectIdRole, "rootObjectId"},
        {SourcePathRole, "sourcePath"},
        {SourceLabelRole, "sourceLabel"},
        {StartTimeRole, "startTime"},
        {StartTimeTextRole, "startTimeText"},
        {DateGroupRole, "dateGroup"},
        {DurationSecRole, "durationSec"},
        {DurationTextRole, "durationText"},
        {TotalSizeBytesRole, "totalSizeBytes"},
        {SizeTextRole, "sizeText"},
        {NewDataBytesRole, "newDataBytes"},
        {DeltaTextRole, "deltaText"},
        {TotalFileCountRole, "totalFileCount"},
        {ErrorCountRole, "errorCount"},
        {IncompleteRole, "incomplete"},
        {IsLatestRole, "isLatest"},
        {IsPinnedRole, "isPinned"},
        {PinsRole, "pins"},
        {RetentionReasonsRole, "retentionReasons"},
    };
}

void SnapshotListModel::setSnapshots(const QList<SnapshotInfo> &snapshots) {
    m_all = snapshots;
    std::sort(m_all.begin(), m_all.end(), [](const SnapshotInfo &a, const SnapshotInfo &b) {
        return a.startTime > b.startTime;
    });
    rebuildFilter();
}

void SnapshotListModel::setSourceFilter(const QString &sourcePath) {
    if (m_sourceFilter == sourcePath)
        return;
    m_sourceFilter = sourcePath;
    rebuildFilter();
}

void SnapshotListModel::rebuildFilter() {
    beginResetModel();
    m_filtered.clear();
    for (const auto &s : m_all) {
        if (m_sourceFilter.isEmpty() || m_sourceFilter == QStringLiteral("all") || s.sourcePath == m_sourceFilter)
            m_filtered.append(s);
    }
    endResetModel();
    emit countChanged();
}

QVariantMap SnapshotListModel::get(int index) const {
    if (index < 0 || index >= m_filtered.size())
        return {};
    const auto &s = m_filtered.at(index);
    return {
        {"id", s.id},
        {"rootObjectId", s.rootObjectId},
        {"sourcePath", s.sourcePath},
        {"startTimeText", formatTimestamp(s.startTime)},
        {"dateGroup", dateGroupFor(s.startTime)},
        {"sizeText", formatBytes(s.totalSizeBytes)},
        {"deltaText", s.newDataBytes > 0 ? QStringLiteral("+%1").arg(formatBytes(s.newDataBytes)) : QStringLiteral("0 B")},
        {"totalFileCount", s.totalFileCount},
        {"incomplete", s.incomplete},
        {"isLatest", s.isLatest},
        {"isPinned", !s.pins.isEmpty()},
        {"pins", s.pins},
        {"retentionReasons", s.retentionReasons},
    };
}

int SnapshotListModel::indexOfId(const QString &id) const {
    for (int i = 0; i < m_filtered.size(); ++i) {
        if (m_filtered.at(i).id == id)
            return i;
    }
    return -1;
}

// ---------------------------------------------------------------------------
// DirEntryListModel
// ---------------------------------------------------------------------------

DirEntryListModel::DirEntryListModel(QObject *parent) : QAbstractListModel(parent) {}

int DirEntryListModel::rowCount(const QModelIndex &parent) const {
    return parent.isValid() ? 0 : m_filtered.size();
}

QVariant DirEntryListModel::data(const QModelIndex &index, int role) const {
    if (!index.isValid() || index.row() < 0 || index.row() >= m_filtered.size())
        return {};
    const auto &e = m_filtered.at(index.row());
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
    case IsSymlinkRole:
        return e.isSymlink();
    case SizeBytesRole:
        return e.sizeBytes;
    case SizeTextRole:
        return e.isDir() ? QStringLiteral("—") : formatBytes(e.sizeBytes);
    case ModTimeRole:
        return e.modTime;
    case ModTimeTextRole:
        return formatTimestamp(e.modTime);
    case PermissionsRole:
        return e.permissions;
    case CheckedRole:
        return m_checkedPaths.contains(e.fullPath);
    default:
        return {};
    }
}

QHash<int, QByteArray> DirEntryListModel::roleNames() const {
    return {
        {NameRole, "name"},
        {FullPathRole, "fullPath"},
        {ObjectIdRole, "objectId"},
        {TypeRole, "type"},
        {IsDirRole, "isDir"},
        {IsSymlinkRole, "isSymlink"},
        {SizeBytesRole, "sizeBytes"},
        {SizeTextRole, "sizeText"},
        {ModTimeRole, "modTime"},
        {ModTimeTextRole, "modTimeText"},
        {PermissionsRole, "permissions"},
        {CheckedRole, "checked"},
    };
}

qint64 DirEntryListModel::checkedBytes() const {
    qint64 total = 0;
    for (const auto &e : m_all) {
        if (m_checkedPaths.contains(e.fullPath))
            total += std::max<qint64>(0, e.sizeBytes);
    }
    return total;
}

void DirEntryListModel::setEntries(const QList<DirEntry> &entries) {
    m_all = entries;
    std::sort(m_all.begin(), m_all.end(), [](const DirEntry &a, const DirEntry &b) {
        if (a.isDir() != b.isDir())
            return a.isDir();
        return a.name.compare(b.name, Qt::CaseInsensitive) < 0;
    });
    m_checkedPaths.clear();
    rebuildFilter();
    emit selectionChanged();
}

void DirEntryListModel::setFilterText(const QString &filter) {
    if (m_filter == filter)
        return;
    m_filter = filter;
    rebuildFilter();
}

QList<DirEntry> DirEntryListModel::checkedEntries() const {
    QList<DirEntry> res;
    for (const auto &e : m_all) {
        if (m_checkedPaths.contains(e.fullPath))
            res.append(e);
    }
    return res;
}

QVariantMap DirEntryListModel::get(int index) const {
    if (index < 0 || index >= m_filtered.size())
        return {};
    const auto &e = m_filtered.at(index);
    return {
        {"name", e.name},
        {"fullPath", e.fullPath},
        {"objectId", e.objectId},
        {"type", e.type},
        {"isDir", e.isDir()},
        {"isSymlink", e.isSymlink()},
        {"sizeBytes", e.sizeBytes},
        {"sizeText", e.isDir() ? QStringLiteral("—") : formatBytes(e.sizeBytes)},
        {"modTimeText", formatTimestamp(e.modTime)},
        {"permissions", e.permissions},
        {"checked", m_checkedPaths.contains(e.fullPath)},
    };
}

void DirEntryListModel::toggleChecked(int index) {
    if (index < 0 || index >= m_filtered.size())
        return;
    const QString path = m_filtered.at(index).fullPath;
    if (m_checkedPaths.contains(path))
        m_checkedPaths.remove(path);
    else
        m_checkedPaths.insert(path);
    const QModelIndex idx = this->index(index);
    emit dataChanged(idx, idx, {CheckedRole});
    emit selectionChanged();
}

void DirEntryListModel::setChecked(int index, bool checked) {
    if (index < 0 || index >= m_filtered.size())
        return;
    const QString path = m_filtered.at(index).fullPath;
    const bool had = m_checkedPaths.contains(path);
    if (had == checked)
        return;
    if (checked)
        m_checkedPaths.insert(path);
    else
        m_checkedPaths.remove(path);
    const QModelIndex idx = this->index(index);
    emit dataChanged(idx, idx, {CheckedRole});
    emit selectionChanged();
}

void DirEntryListModel::clearSelection() {
    if (m_checkedPaths.isEmpty())
        return;
    m_checkedPaths.clear();
    if (!m_filtered.isEmpty())
        emit dataChanged(index(0), index(m_filtered.size() - 1), {CheckedRole});
    emit selectionChanged();
}

void DirEntryListModel::selectAllVisible() {
    for (const auto &e : m_filtered)
        m_checkedPaths.insert(e.fullPath);
    if (!m_filtered.isEmpty())
        emit dataChanged(index(0), index(m_filtered.size() - 1), {CheckedRole});
    emit selectionChanged();
}

void DirEntryListModel::rebuildFilter() {
    beginResetModel();
    m_filtered.clear();
    const QString q = m_filter.trimmed();
    for (const auto &e : m_all) {
        if (q.isEmpty() || e.name.contains(q, Qt::CaseInsensitive) || e.fullPath.contains(q, Qt::CaseInsensitive))
            m_filtered.append(e);
    }
    endResetModel();
    emit countChanged();
}

// ---------------------------------------------------------------------------
// FileVersionModel
// ---------------------------------------------------------------------------

FileVersionModel::FileVersionModel(QObject *parent) : QAbstractListModel(parent) {}

int FileVersionModel::rowCount(const QModelIndex &parent) const {
    return parent.isValid() ? 0 : m_items.size();
}

QVariant FileVersionModel::data(const QModelIndex &index, int role) const {
    if (!index.isValid() || index.row() < 0 || index.row() >= m_items.size())
        return {};
    const auto &v = m_items.at(index.row());
    switch (role) {
    case SnapshotIdRole:
        return v.snapshotId;
    case RootObjectIdRole:
        return v.rootObjectId;
    case ObjectIdRole:
        return v.objectId;
    case SnapshotTimeRole:
        return v.snapshotTime;
    case SnapshotTimeTextRole:
        return formatTimestamp(v.snapshotTime);
    case ModTimeRole:
        return v.modTime;
    case ModTimeTextRole:
        return formatTimestamp(v.modTime);
    case SizeBytesRole:
        return v.sizeBytes;
    case SizeTextRole:
        return formatBytes(v.sizeBytes);
    case ChangedFromPreviousRole:
        return v.changedFromPrevious;
    case PinsRole:
        return v.pins;
    default:
        return {};
    }
}

QHash<int, QByteArray> FileVersionModel::roleNames() const {
    return {
        {SnapshotIdRole, "snapshotId"},
        {RootObjectIdRole, "rootObjectId"},
        {ObjectIdRole, "objectId"},
        {SnapshotTimeRole, "snapshotTime"},
        {SnapshotTimeTextRole, "snapshotTimeText"},
        {ModTimeRole, "modTime"},
        {ModTimeTextRole, "modTimeText"},
        {SizeBytesRole, "sizeBytes"},
        {SizeTextRole, "sizeText"},
        {ChangedFromPreviousRole, "changedFromPrevious"},
        {PinsRole, "pins"},
    };
}

void FileVersionModel::setVersions(const QList<FileVersion> &versions) {
    beginResetModel();
    m_items = versions;
    endResetModel();
    emit countChanged();
}

QVariantMap FileVersionModel::get(int index) const {
    if (index < 0 || index >= m_items.size())
        return {};
    const auto &v = m_items.at(index);
    return {
        {"snapshotId", v.snapshotId},
        {"rootObjectId", v.rootObjectId},
        {"objectId", v.objectId},
        {"snapshotTimeText", formatTimestamp(v.snapshotTime)},
        {"modTimeText", formatTimestamp(v.modTime)},
        {"sizeBytes", v.sizeBytes},
        {"sizeText", formatBytes(v.sizeBytes)},
        {"changedFromPrevious", v.changedFromPrevious},
        {"pins", v.pins},
    };
}

// ---------------------------------------------------------------------------
// SourceListModel
// ---------------------------------------------------------------------------

SourceListModel::SourceListModel(QObject *parent) : QAbstractListModel(parent) {}

int SourceListModel::rowCount(const QModelIndex &parent) const {
    return parent.isValid() ? 0 : m_items.size();
}

QVariant SourceListModel::data(const QModelIndex &index, int role) const {
    if (!index.isValid() || index.row() < 0 || index.row() >= m_items.size())
        return {};
    const auto &s = m_items.at(index.row());
    switch (role) {
    case PathRole:
        return s.path;
    case DisplayNameRole: {
        const QString base = QFileInfo(s.path).fileName();
        return base.isEmpty() ? s.path : base;
    }
    case IsNetworkRole:
        return s.isNetworkOrRemovable;
    case SkipWhenOfflineRole:
        return s.skipWhenOffline;
    case MountPointRole:
        return s.mountPoint;
    case HealthStateRole:
        return mountStateToString(s.healthState);
    case ExistsLocallyRole:
        return s.existsLocally;
    case SnapshotCountRole:
        return s.snapshotCount;
    case LatestSizeBytesRole:
        return s.latestSizeBytes;
    case SizeTextRole:
        return s.latestSizeBytes > 0 ? formatBytes(s.latestSizeBytes) : QStringLiteral("—");
    case LatestSnapshotTimeRole:
        return s.latestSnapshotTime;
    case LatestSnapshotTextRole:
        return formatRelativeTime(s.latestSnapshotTime);
    case LatestSnapshotIdRole:
        return s.latestSnapshotId;
    case StagedStatusRole:
        if (m_stagedAdds.contains(s.path))
            return QStringLiteral("added");
        if (m_stagedRemovals.contains(s.path))
            return QStringLiteral("removed");
        return QString();
    default:
        return {};
    }
}

QHash<int, QByteArray> SourceListModel::roleNames() const {
    return {
        {PathRole, "path"},
        {DisplayNameRole, "displayName"},
        {IsNetworkRole, "isNetwork"},
        {SkipWhenOfflineRole, "skipWhenOffline"},
        {MountPointRole, "mountPoint"},
        {HealthStateRole, "healthState"},
        {ExistsLocallyRole, "existsLocally"},
        {SnapshotCountRole, "snapshotCount"},
        {LatestSizeBytesRole, "latestSizeBytes"},
        {SizeTextRole, "sizeText"},
        {LatestSnapshotTimeRole, "latestSnapshotTime"},
        {LatestSnapshotTextRole, "latestSnapshotText"},
        {LatestSnapshotIdRole, "latestSnapshotId"},
        {StagedStatusRole, "stagedStatus"},
    };
}

void SourceListModel::setSources(const QList<SourceEntry> &sources, const QSet<QString> &stagedAdds,
                                 const QSet<QString> &stagedRemovals) {
    beginResetModel();
    m_items = sources;
    m_stagedAdds = stagedAdds;
    m_stagedRemovals = stagedRemovals;
    endResetModel();
    emit countChanged();
}

QVariantMap SourceListModel::get(int index) const {
    if (index < 0 || index >= m_items.size())
        return {};
    const auto &s = m_items.at(index);
    return {
        {"path", s.path},
        {"isNetwork", s.isNetworkOrRemovable},
        {"skipWhenOffline", s.skipWhenOffline},
        {"mountPoint", s.mountPoint},
        {"healthState", mountStateToString(s.healthState)},
        {"snapshotCount", s.snapshotCount},
        {"sizeText", s.latestSizeBytes > 0 ? formatBytes(s.latestSizeBytes) : QStringLiteral("—")},
        {"latestSnapshotText", formatRelativeTime(s.latestSnapshotTime)},
    };
}

// ---------------------------------------------------------------------------
// BackupRunModel
// ---------------------------------------------------------------------------

BackupRunModel::BackupRunModel(QObject *parent) : QAbstractListModel(parent) {}

int BackupRunModel::rowCount(const QModelIndex &parent) const {
    return parent.isValid() ? 0 : m_items.size();
}

QVariant BackupRunModel::data(const QModelIndex &index, int role) const {
    if (!index.isValid() || index.row() < 0 || index.row() >= m_items.size())
        return {};
    const auto &r = m_items.at(index.row());
    switch (role) {
    case IdRole:
        return r.id;
    case StartTimeRole:
        return r.startTime;
    case StartTimeTextRole:
        return formatTimestamp(r.startTime);
    case RelativeTimeTextRole:
        return formatRelativeTime(r.startTime);
    case DurationSecRole:
        return r.durationSec;
    case DurationTextRole:
        return formatDuration(r.durationSec);
    case TriggerRole:
        return r.trigger;
    case OutcomeRole:
        return r.outcome;
    case SummaryRole:
        return r.summary;
    case BytesUploadedRole:
        return r.bytesUploaded;
    case BytesTextRole:
        return r.bytesUploaded > 0 ? QStringLiteral("+%1").arg(formatBytes(r.bytesUploaded)) : QStringLiteral("0 B");
    case FilesProcessedRole:
        return r.filesProcessed;
    case ErrorCountRole:
        return r.errorCount;
    case LogTextRole:
        return r.logText;
    default:
        return {};
    }
}

QHash<int, QByteArray> BackupRunModel::roleNames() const {
    return {
        {IdRole, "id"},
        {StartTimeRole, "startTime"},
        {StartTimeTextRole, "startTimeText"},
        {RelativeTimeTextRole, "relativeTimeText"},
        {DurationSecRole, "durationSec"},
        {DurationTextRole, "durationText"},
        {TriggerRole, "trigger"},
        {OutcomeRole, "outcome"},
        {SummaryRole, "summary"},
        {BytesUploadedRole, "bytesUploaded"},
        {BytesTextRole, "bytesText"},
        {FilesProcessedRole, "filesProcessed"},
        {ErrorCountRole, "errorCount"},
        {LogTextRole, "logText"},
    };
}

void BackupRunModel::setRuns(const QList<BackupRun> &runs, int maxItems) {
    beginResetModel();
    if (maxItems > 0 && runs.size() > maxItems)
        m_items = runs.mid(0, maxItems);
    else
        m_items = runs;
    endResetModel();
    emit countChanged();
}

QVariantMap BackupRunModel::get(int index) const {
    if (index < 0 || index >= m_items.size())
        return {};
    const auto &r = m_items.at(index);
    return {
        {"id", r.id},
        {"startTimeText", formatTimestamp(r.startTime)},
        {"relativeTimeText", formatRelativeTime(r.startTime)},
        {"durationText", formatDuration(r.durationSec)},
        {"trigger", r.trigger},
        {"outcome", r.outcome},
        {"summary", r.summary},
        {"bytesText", r.bytesUploaded > 0 ? QStringLiteral("+%1").arg(formatBytes(r.bytesUploaded)) : QStringLiteral("0 B")},
        {"filesProcessed", r.filesProcessed},
        {"errorCount", r.errorCount},
        {"logText", r.logText},
    };
}

// ---------------------------------------------------------------------------
// LogLineModel
// ---------------------------------------------------------------------------

LogLineModel::LogLineModel(QObject *parent) : QAbstractListModel(parent) {}

int LogLineModel::rowCount(const QModelIndex &parent) const {
    return parent.isValid() ? 0 : m_filtered.size();
}

QVariant LogLineModel::data(const QModelIndex &index, int role) const {
    if (!index.isValid() || index.row() < 0 || index.row() >= m_filtered.size())
        return {};
    const auto &l = m_filtered.at(index.row());
    switch (role) {
    case LineNumberRole:
        return l.number;
    case TextRole:
        return l.text;
    case LevelRole:
        return l.level;
    default:
        return {};
    }
}

QHash<int, QByteArray> LogLineModel::roleNames() const {
    return {
        {LineNumberRole, "lineNumber"},
        {TextRole, "text"},
        {LevelRole, "level"},
    };
}

QString LogLineModel::classifyLine(const QString &line) {
    const QString lower = line.toLower();
    // Explicit structured log level tokens take precedence first.
    if (lower.contains(QStringLiteral(" error ")) || lower.startsWith(QStringLiteral("error"))
        || lower.contains(QStringLiteral("[error]")) || lower.contains(QStringLiteral(" fatal "))
        || lower.contains(QStringLiteral("[fatal]"))) {
        return QStringLiteral("error");
    }
    if (lower.contains(QStringLiteral(" warn ")) || lower.contains(QStringLiteral(" warning "))
        || lower.startsWith(QStringLiteral("warn")) || lower.contains(QStringLiteral("[warn]"))) {
        return QStringLiteral("warning");
    }
    // Benign INFO completion lines often mention "0 errors" or "no error" — never flag as red!
    const bool isZeroErrors = lower.contains(QStringLiteral("0 errors")) || lower.contains(QStringLiteral("0 error"))
        || lower.contains(QStringLiteral("no error")) || lower.contains(QStringLiteral("no errors"));
    if (lower.contains(QStringLiteral(" info ")) && (isZeroErrors || lower.contains(QStringLiteral("exit code 0")))) {
        return QStringLiteral("info");
    }
    if ((!isZeroErrors && lower.contains(QStringLiteral("error"))) || lower.contains(QStringLiteral("failed"))
        || lower.contains(QStringLiteral("missing")) || lower.contains(QStringLiteral("fatal"))
        || lower.contains(QStringLiteral("denied"))) {
        return QStringLiteral("error");
    }
    if (lower.contains(QStringLiteral("warn")) || lower.contains(QStringLiteral("skipped"))
        || lower.contains(QStringLiteral("offline")) || lower.contains(QStringLiteral("retry"))) {
        return QStringLiteral("warning");
    }
    return QStringLiteral("info");
}

void LogLineModel::setLogText(const QString &logText) {
    m_all.clear();
    const QStringList lines = logText.split('\n');
    int num = 1;
    for (const QString &raw : lines) {
        if (raw.isEmpty() && num == lines.size())
            continue;
        m_all.append(Line{num++, raw, classifyLine(raw)});
    }
    rebuildFilter();
}

void LogLineModel::appendLine(const QString &line) {
    const Line entry{static_cast<int>(m_all.size() + 1), line, classifyLine(line)};
    m_all.append(entry);
    const bool matchesLevel = (m_levelFilter == QStringLiteral("all"))
        || (m_levelFilter == QStringLiteral("warnings") && (entry.level == QStringLiteral("warning") || entry.level == QStringLiteral("error")))
        || (m_levelFilter == QStringLiteral("errors") && entry.level == QStringLiteral("error"));
    const bool matchesSearch = m_searchFilter.isEmpty() || entry.text.contains(m_searchFilter, Qt::CaseInsensitive);
    if (matchesLevel && matchesSearch) {
        const int row = m_filtered.size();
        beginInsertRows(QModelIndex(), row, row);
        m_filtered.append(entry);
        endInsertRows();
    }
    emit countChanged();
}

void LogLineModel::setFilter(const QString &level, const QString &search) {
    const QString normLevel = level.isEmpty() ? QStringLiteral("all") : level.toLower();
    if (m_levelFilter == normLevel && m_searchFilter == search)
        return;
    m_levelFilter = normLevel;
    m_searchFilter = search;
    rebuildFilter();
}

QString LogLineModel::filteredText() const {
    QStringList out;
    out.reserve(m_filtered.size());
    for (const auto &l : m_filtered)
        out.append(l.text);
    return out.join('\n');
}

QString LogLineModel::fullText() const {
    QStringList out;
    out.reserve(m_all.size());
    for (const auto &l : m_all)
        out.append(l.text);
    return out.join('\n');
}

void LogLineModel::rebuildFilter() {
    beginResetModel();
    m_filtered.clear();
    const QString q = m_searchFilter.trimmed();
    for (const auto &entry : m_all) {
        const bool matchesLevel = (m_levelFilter == QStringLiteral("all"))
            || (m_levelFilter == QStringLiteral("warnings")
                && (entry.level == QStringLiteral("warning") || entry.level == QStringLiteral("error")))
            || (m_levelFilter == QStringLiteral("errors") && entry.level == QStringLiteral("error"));
        if (!matchesLevel)
            continue;
        if (!q.isEmpty() && !entry.text.contains(q, Qt::CaseInsensitive))
            continue;
        m_filtered.append(entry);
    }
    endResetModel();
    emit countChanged();
}

// ---------------------------------------------------------------------------
// ProfileListModel
// ---------------------------------------------------------------------------

ProfileListModel::ProfileListModel(QObject *parent) : QAbstractListModel(parent) {}

int ProfileListModel::rowCount(const QModelIndex &parent) const {
    return parent.isValid() ? 0 : m_items.size();
}

QVariant ProfileListModel::data(const QModelIndex &index, int role) const {
    if (!index.isValid() || index.row() < 0 || index.row() >= m_items.size())
        return {};
    const auto &p = m_items.at(index.row());
    switch (role) {
    case IdRole:
        return p.id;
    case NameRole:
        return p.name;
    case ModeRole:
        return profileModeToString(p.mode);
    case ConfigPathRole:
        return p.configPath;
    case ServiceNameRole:
        return p.serviceName;
    case TimerNameRole:
        return p.timerName;
    case WrapperScriptPathRole:
        return p.wrapperScriptPath;
    case AutoDiscoveredRole:
        return p.autoDiscovered;
    case ReadOnlyWrapperRole:
        return p.readOnlyWrapper;
    case IsActiveRole:
        return p.id == m_activeId;
    default:
        return {};
    }
}

QHash<int, QByteArray> ProfileListModel::roleNames() const {
    return {
        {IdRole, "id"},
        {NameRole, "name"},
        {ModeRole, "mode"},
        {ConfigPathRole, "configPath"},
        {ServiceNameRole, "serviceName"},
        {TimerNameRole, "timerName"},
        {WrapperScriptPathRole, "wrapperScriptPath"},
        {AutoDiscoveredRole, "autoDiscovered"},
        {ReadOnlyWrapperRole, "readOnlyWrapper"},
        {IsActiveRole, "isActive"},
    };
}

void ProfileListModel::setProfiles(const QList<Profile> &profiles, const QString &activeId) {
    beginResetModel();
    m_items = profiles;
    m_activeId = activeId;
    endResetModel();
    emit countChanged();
}

QVariantMap ProfileListModel::get(int index) const {
    if (index < 0 || index >= m_items.size())
        return {};
    const auto &p = m_items.at(index);
    return {
        {"id", p.id},
        {"name", p.name},
        {"mode", profileModeToString(p.mode)},
        {"configPath", p.configPath},
        {"serviceName", p.serviceName},
        {"timerName", p.timerName},
        {"isActive", p.id == m_activeId},
    };
}

} // namespace kairn
