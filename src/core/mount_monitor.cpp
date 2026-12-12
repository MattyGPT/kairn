#include "mount_monitor.h"

namespace kairn {

MountMonitor::MountMonitor(QObject *parent) : QObject(parent) {}
MountMonitor::~MountMonitor() = default;

void MountMonitor::checkMountAsync(const QString &host, int port, const QString &mountPoint,
                                   const QString &expectedSource, const QStringList &, int) {
    MountHealth h;
    h.host = host;
    h.port = port;
    h.mountPoint = mountPoint;
    h.expectedSource = expectedSource;
    emit mountChecked(h);
}

MountHealth MountMonitor::evaluateMount(bool hostReachable, const QByteArray &, const QString &mountPoint,
                                        const QString &expectedSource, const QStringList &) {
    MountHealth h;
    h.hostReachable = hostReachable;
    h.mountPoint = mountPoint;
    h.expectedSource = expectedSource;
    return h;
}

bool MountMonitor::isNetworkOrRemovableFs(const QString &) { return false; }

QString MountMonitor::findMountPointForPath(const QString &, QString *) { return {}; }

} // namespace kairn
