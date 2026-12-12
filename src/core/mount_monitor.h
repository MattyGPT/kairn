#pragma once

// Non-blocking 3-state NAS/removable mount monitor (TCP port probe + findmnt -J).
// Distinguishes Mounted (green), OfflineSafely (neutral), and PathMissing (red).
// Core-only (no GUI dependencies). Owned by engine-worker in Stage 2B.

#include "types.h"

#include <QByteArray>
#include <QObject>
#include <QString>
#include <QStringList>

namespace kairn {

class MountMonitor : public QObject {
    Q_OBJECT

public:
    explicit MountMonitor(QObject *parent = nullptr);
    ~MountMonitor() override;

    void checkMountAsync(const QString &host, int port, const QString &mountPoint, const QString &expectedSource,
                         const QStringList &expectedSubpaths, int timeoutMs = 2000);

    static MountHealth evaluateMount(bool hostReachable, const QByteArray &findmntJson, const QString &mountPoint,
                                     const QString &expectedSource, const QStringList &expectedSubpaths);
    static bool isNetworkOrRemovableFs(const QString &fsType);
    static QString findMountPointForPath(const QString &path, QString *fsTypeOut = nullptr);

signals:
    void mountChecked(const kairn::MountHealth &health);
};

} // namespace kairn
