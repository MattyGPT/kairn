#include "mount_monitor.h"

#include <QDir>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QJsonParseError>
#include <QPointer>
#include <QProcess>
#include <QSet>
#include <QStorageInfo>
#include <QTcpSocket>
#include <QTimer>

namespace kairn {

namespace {

struct FindmntEntry {
    bool found = false;
    QString target;
    QString source;
    QString fsType;
};

QString cleanMountPath(const QString &path) {
    QString cleaned = QDir::cleanPath(path.trimmed());
    if (cleaned.size() > 1 && cleaned.endsWith(QLatin1Char('/')))
        cleaned.chop(1);
    return cleaned;
}

void searchFindmntArray(const QJsonArray &arr, const QString &targetMount, FindmntEntry *best) {
    for (const QJsonValue &val : arr) {
        if (!val.isObject())
            continue;
        const QJsonObject obj = val.toObject();
        const QString target = cleanMountPath(obj.value(QStringLiteral("target")).toString());
        const QString fsType = obj.value(QStringLiteral("fstype")).toString();
        const QString source = obj.value(QStringLiteral("source")).toString();

        if (target == targetMount) {
            // Prefer real mounted filesystem over systemd's `autofs` trigger wrapper at the same path.
            const bool isAutofs = (fsType.compare(QStringLiteral("autofs"), Qt::CaseInsensitive) == 0);
            if (!best->found || (!isAutofs && best->fsType.compare(QStringLiteral("autofs"), Qt::CaseInsensitive) == 0)) {
                best->found = true;
                best->target = target;
                best->source = source;
                best->fsType = fsType;
            }
        }

        if (obj.contains(QStringLiteral("children")) && obj.value(QStringLiteral("children")).isArray())
            searchFindmntArray(obj.value(QStringLiteral("children")).toArray(), targetMount, best);
    }
}

} // namespace

MountMonitor::MountMonitor(QObject *parent) : QObject(parent) {}

MountMonitor::~MountMonitor() = default;

void MountMonitor::checkMountAsync(const QString &host, int port, const QString &mountPoint,
                                   const QString &expectedSource, const QStringList &expectedSubpaths, int timeoutMs) {
    const int effectivePort = port > 0 ? port : 2049;
    const int effectiveTimeout = qBound(100, timeoutMs, 15000);

    if (host.trimmed().isEmpty()) {
        MountHealth h = evaluateMount(false, {}, mountPoint, expectedSource, expectedSubpaths);
        h.host = host;
        h.port = effectivePort;
        h.detail = QStringLiteral("No NAS host configured.");
        emit mountChecked(h);
        return;
    }

    auto *socket = new QTcpSocket(this);
    auto *timer = new QTimer(this);
    timer->setSingleShot(true);

    // Guard so exactly one completion fires per probe.
    auto finished = std::make_shared<bool>(false);
    QPointer<MountMonitor> self(this);

    auto completeOffline = [self, socket, timer, finished, host, effectivePort, mountPoint, expectedSource,
                            expectedSubpaths](const QString &reason) {
        if (*finished)
            return;
        *finished = true;
        timer->stop();
        socket->disconnect();
        socket->abort();
        socket->deleteLater();
        timer->deleteLater();

        if (!self)
            return;
        MountHealth h = evaluateMount(false, {}, mountPoint, expectedSource, expectedSubpaths);
        h.host = host;
        h.port = effectivePort;
        if (!reason.isEmpty())
            h.detail = reason;
        emit self->mountChecked(h);
    };

    connect(timer, &QTimer::timeout, this, [completeOffline, host, effectivePort] {
        completeOffline(
            QStringLiteral("NAS (%1:%2) unreachable (timeout); skipping network paths safely.").arg(host).arg(effectivePort));
    });

    connect(socket, &QTcpSocket::errorOccurred, this,
            [completeOffline, host, effectivePort](QAbstractSocket::SocketError) {
                completeOffline(QStringLiteral("NAS (%1:%2) unreachable; skipping network paths safely.")
                                    .arg(host)
                                    .arg(effectivePort));
            });

    connect(socket, &QTcpSocket::connected, this,
            [self, socket, timer, finished, host, effectivePort, mountPoint, expectedSource, expectedSubpaths] {
                if (*finished)
                    return;
                *finished = true;
                timer->stop();
                socket->disconnect();
                socket->abort();
                socket->deleteLater();
                timer->deleteLater();

                if (!self)
                    return;

                auto *proc = new QProcess(self);
                auto *procTimer = new QTimer(self);
                procTimer->setSingleShot(true);
                auto procDone = std::make_shared<bool>(false);

                auto finishFindmnt = [self, proc, procTimer, procDone, host, effectivePort, mountPoint, expectedSource,
                                      expectedSubpaths](const QByteArray &jsonOut) {
                    if (*procDone)
                        return;
                    *procDone = true;
                    procTimer->stop();
                    proc->disconnect();
                    if (proc->state() != QProcess::NotRunning) {
                        proc->kill();
                        proc->waitForFinished(300);
                    }
                    proc->deleteLater();
                    procTimer->deleteLater();

                    if (!self)
                        return;
                    MountHealth h = evaluateMount(true, jsonOut, mountPoint, expectedSource, expectedSubpaths);
                    h.host = host;
                    h.port = effectivePort;
                    emit self->mountChecked(h);
                };

                connect(procTimer, &QTimer::timeout, self, [finishFindmnt] { finishFindmnt({}); });
                connect(proc, &QProcess::finished, self, [proc, finishFindmnt](int, QProcess::ExitStatus) {
                    finishFindmnt(proc->readAllStandardOutput());
                });
                connect(proc, &QProcess::errorOccurred, self,
                        [finishFindmnt](QProcess::ProcessError) { finishFindmnt({}); });

                procTimer->start(4000);
                proc->start(QStringLiteral("/usr/bin/findmnt"), {QStringLiteral("-J")});
            });

    timer->start(effectiveTimeout);
    socket->connectToHost(host.trimmed(), static_cast<quint16>(effectivePort));
}

MountHealth MountMonitor::evaluateMount(bool hostReachable, const QByteArray &findmntJson, const QString &mountPoint,
                                        const QString &expectedSource, const QStringList &expectedSubpaths) {
    MountHealth h;
    h.mountPoint = cleanMountPath(mountPoint);
    h.expectedSource = expectedSource.trimmed();
    h.hostReachable = hostReachable;

    if (!hostReachable) {
        h.mounted = false;
        h.state = MountState::OfflineSafely;
        h.detail = QStringLiteral("Host unreachable; network paths will be skipped safely.");
        return h;
    }

    QJsonParseError err;
    const QJsonDocument doc = QJsonDocument::fromJson(findmntJson.trimmed(), &err);
    FindmntEntry match;
    if (err.error == QJsonParseError::NoError && doc.isObject()) {
        const QJsonArray filesystems = doc.object().value(QStringLiteral("filesystems")).toArray();
        searchFindmntArray(filesystems, h.mountPoint, &match);
    }

    const bool isRealMount =
        match.found && match.fsType.compare(QStringLiteral("autofs"), Qt::CaseInsensitive) != 0;

    if (!isRealMount) {
        h.mounted = false;
        h.fsType = match.fsType;
        h.state = MountState::OfflineSafely;
        h.detail = QStringLiteral("Host reachable, but %1 is not mounted.").arg(h.mountPoint);
        return h;
    }

    h.fsType = match.fsType;

    if (!h.expectedSource.isEmpty() && match.source != h.expectedSource) {
        h.mounted = false;
        h.state = MountState::OfflineSafely;
        h.detail = QStringLiteral("Mount at %1 has source '%2' instead of expected '%3'.")
                       .arg(h.mountPoint, match.source, h.expectedSource);
        return h;
    }

    h.mounted = true;

    // Host is reachable AND expected source is mounted: now safely check configured subpaths.
    for (const QString &subpath : expectedSubpaths) {
        if (subpath.trimmed().isEmpty())
            continue;
        if (!QFileInfo::exists(subpath))
            h.missingPaths.append(subpath);
    }

    if (!h.missingPaths.isEmpty()) {
        h.state = MountState::PathMissing;
        h.detail = QStringLiteral("Mounted (%1), but %2 configured subpath(s) missing.")
                       .arg(h.fsType)
                       .arg(h.missingPaths.size());
    } else {
        h.state = MountState::Mounted;
        h.detail = QStringLiteral("Mounted (%1) and all configured paths are present.").arg(h.fsType);
    }

    return h;
}

bool MountMonitor::isNetworkOrRemovableFs(const QString &fsType) {
    static const QSet<QString> kNetOrRemovable{
        QStringLiteral("nfs"),       QStringLiteral("nfs4"),      QStringLiteral("cifs"),
        QStringLiteral("smb3"),      QStringLiteral("smbfs"),     QStringLiteral("sshfs"),
        QStringLiteral("fuse.sshfs"),QStringLiteral("fuse.rclone"),QStringLiteral("davfs"),
        QStringLiteral("glusterfs"), QStringLiteral("ceph"),      QStringLiteral("lustre"),
        QStringLiteral("autofs"),    QStringLiteral("exfat"),     QStringLiteral("vfat"),
        QStringLiteral("ntfs"),      QStringLiteral("ntfs3"),     QStringLiteral("fuseblk"),
        QStringLiteral("udf"),       QStringLiteral("iso9660"),
    };
    return kNetOrRemovable.contains(fsType.trimmed().toLower());
}

QString MountMonitor::findMountPointForPath(const QString &path, QString *fsTypeOut) {
    if (path.trimmed().isEmpty())
        return {};

    QString probe = QDir::cleanPath(path);
    while (!probe.isEmpty() && !QFileInfo::exists(probe)) {
        const QString parent = QFileInfo(probe).path();
        if (parent == probe)
            break;
        probe = parent;
    }

    const QStorageInfo info(probe);
    if (!info.isValid())
        return {};
    if (fsTypeOut)
        *fsTypeOut = QString::fromUtf8(info.fileSystemType());
    return info.rootPath();
}

} // namespace kairn
