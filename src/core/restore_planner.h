#pragma once

// Safe restore planner (non-destructive defaults, disk-space precheck, overwrite
// gating, atomic write flags) and secret redactor for logs/diagnostic exports.
// Core-only (no GUI dependencies). Owned by engine-worker in Stage 2B.

#include "types.h"

#include <QDateTime>
#include <QString>

namespace kairn {

class RestorePlanner {
public:
    static QString defaultRestoreDestination(const QString &sourcePath,
                                             const QDateTime &now = QDateTime::currentDateTime(),
                                             const QString &baseDir = {});

    static RestorePlan buildPlan(const RestoreOptions &options, qint64 availableBytes = -1,
                                 bool runningAsRoot = false);

    static QString redactSecrets(const QString &text);
};

} // namespace kairn
