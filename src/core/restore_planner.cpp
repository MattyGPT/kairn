#include "restore_planner.h"

namespace kairn {

QString RestorePlanner::defaultRestoreDestination(const QString &, const QDateTime &, const QString &) { return {}; }

RestorePlan RestorePlanner::buildPlan(const RestoreOptions &, qint64 availableBytes, bool) {
    RestorePlan plan;
    plan.availableBytes = availableBytes;
    return plan;
}

QString RestorePlanner::redactSecrets(const QString &text) { return text; }

} // namespace kairn
